#include "arena.h"
#include "disk.h"
#include "fat.h"
#include "hal.h"
#include "library.h"
#include "mmio.h"

#define PIT_HZ 1193182u
#define SAVE_CAPACITY 8192

typedef struct {
    uint32_t type;
    uint32_t size;
} Tag;

typedef struct {
    Tag tag;
    uint32_t start;
    uint32_t end;
} ModuleTag;

typedef struct {
    Tag tag;
    uint64_t address;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint8_t bpp;
    uint8_t type;
    uint16_t reserved;
    uint8_t red_pos, red_size, green_pos, green_size, blue_pos, blue_size;
} FramebufferTag;

typedef struct {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
} MemoryEntry;

static volatile uint8_t *framebuffer;
static int fb_pages = 1, draw_page;
static FramebufferTag screen;
extern char __bss_end[];
static HalBlob install;
static int current_disk;
static uint64_t tsc_start, tsc_per_us;
static uint32_t current_tone;
#define SAVE_FILES 2

typedef struct {
    const char *name;
    HalBlob module;
    size_t size;
    uint8_t known[SAVE_CAPACITY];
} Saved;

static Saved saved[SAVE_FILES] = {{.name = "favorites.txt"}, {.name = "account.dat"}};
static uint8_t on_disk[SAVE_CAPACITY];

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline uint64_t rdtsc(void)
{
    uint32_t low, high;
    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    return ((uint64_t)high << 32) | low;
}

static void timer_init(void)
{
    uint16_t count = PIT_HZ / 100;
    uint64_t begin;

    outb(0x61, (inb(0x61) & 0xfc) | 1);
    outb(0x43, 0xb0);
    outb(0x42, count & 0xff);
    outb(0x42, count >> 8);
    begin = rdtsc();
    for (uint32_t i = 0; i < 100000000u && !(inb(0x61) & 0x20); i++)
        ;
    tsc_per_us = (rdtsc() - begin) / 10000;
    if (tsc_per_us < 100)
        tsc_per_us = 2000;
    outb(0x61, inb(0x61) & 0xfc);
    tsc_start = rdtsc();
}

static inline void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t value;
    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint16_t vbe_read(uint16_t index)
{
    outw(0x1ce, index);
    return inw(0x1cf);
}

static void vbe_write(uint16_t index, uint16_t value)
{
    outw(0x1ce, index);
    outw(0x1cf, value);
}

static uint32_t pci_word(int slot, int offset)
{
    uint32_t value;

    __asm__ volatile("outl %0, %1" : : "a"(0x80000000u | ((uint32_t)slot << 11) | (uint32_t)offset), "Nd"((uint16_t)0xcf8));
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"((uint16_t)0xcfc));
    return value;
}

static int owns_framebuffer(void)
{
    for (int slot = 0; slot < 32; slot++) {
        uint32_t id = pci_word(slot, 0);

        if ((id == 0x11111234u || id == 0xbeef80eeu) && (pci_word(slot, 0x10) & ~0xfu) == screen.address)
            return 1;
    }
    return 0;
}

static void pages_init(void)
{
    uint32_t bytes = (screen.bpp + 7) / 8;

    if (screen.address >= 0x100000000ull || !owns_framebuffer())
        return;
    if ((vbe_read(0) & 0xfff0) != 0xb0c0 || vbe_read(1) != screen.width || vbe_read(2) != screen.height)
        return;
    if (vbe_read(6) * bytes != screen.pitch || (uint64_t)vbe_read(10) * 65536u < (uint64_t)screen.pitch * screen.height * 2)
        return;
    vbe_write(9, (uint16_t)screen.height);
    if (vbe_read(9) == screen.height)
        fb_pages = 2;
    vbe_write(9, 0);
}

static void write_combine(uint64_t address, uint64_t size)
{
    uint32_t low, high;
    uint64_t cr3, at, *table;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0x277));
    low = (low & ~0xff00u) | 0x0100u;
    __asm__ volatile("wbinvd\n wrmsr" : : "c"(0x277), "a"(low), "d"(high) : "memory");
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    for (at = address & ~0x1fffffull; at < address + size; at += 0x200000) {
        table = (uint64_t *)(uintptr_t)(cr3 & ~0xfffull);
        table = (uint64_t *)(uintptr_t)(table[(at >> 39) & 511] & 0x000ffffffffff000ull);
        table = (uint64_t *)(uintptr_t)(table[(at >> 30) & 511] & 0x000ffffffffff000ull);
        table[(at >> 21) & 511] = (table[(at >> 21) & 511] & ~0x18ull) | 0x08ull;
    }
    __asm__ volatile("wbinvd\n mov %0, %%cr3" : : "r"(cr3) : "memory");
}

int hal_pages(void)
{
    return fb_pages;
}

void hal_draw_page(int page)
{
    draw_page = page;
}

void hal_show_page(int page)
{
    __asm__ volatile("sfence" : : : "memory");
    if (fb_pages > 1)
        vbe_write(9, (uint16_t)((uint32_t)page * screen.height));
}

int hal_width(void)
{
    return (int)screen.width;
}

int hal_height(void)
{
    return (int)screen.height;
}

static uint32_t channel(uint32_t value, int pos, int size)
{
    return size >= 8 ? value << pos : (value >> (8 - size)) << pos;
}

void hal_pixel_run(int x, int y, int length, uint32_t rgb)
{
    uint32_t bytes = (screen.bpp + 7) / 8;
    uint32_t pixel;

    if (y < 0 || y >= (int)screen.height || x < 0 || x >= (int)screen.width)
        return;
    if (length > (int)screen.width - x)
        length = (int)screen.width - x;
    pixel = channel((rgb >> 16) & 0xff, screen.red_pos, screen.red_size)
          | channel((rgb >> 8) & 0xff, screen.green_pos, screen.green_size)
          | channel(rgb & 0xff, screen.blue_pos, screen.blue_size);

    volatile uint8_t *out = framebuffer + ((uint64_t)draw_page * screen.height + (uint64_t)y) * screen.pitch + (uint64_t)x * bytes;
    for (int i = 0; i < length; i++, out += bytes) {
        if (bytes == 4) {
            *(volatile uint32_t *)out = pixel;
        } else {
            for (uint32_t b = 0; b < bytes; b++)
                out[b] = (uint8_t)(pixel >> (b * 8));
        }
    }
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (; *path; path++)
        if (*path == '/')
            name = path + 1;
    return name;
}

static int translate(uint8_t code)
{
    switch (code) {
    case 0x48: case 0x11: return KEY_UP;
    case 0x50: case 0x1f: return KEY_DOWN;
    case 0x4b: case 0x1e: return KEY_LEFT;
    case 0x4d: case 0x20: return KEY_RIGHT;
    case 0x39: case 0x2c: return KEY_A;
    case 0x2d: return KEY_B;
    case 0x1c: return KEY_START;
    case 0x01: case 0x0e: return KEY_BACK;
    case 0x19: return KEY_PAUSE;
    case 0x21: return KEY_FAVORITE;
    case 0x0c: case 0x4a: return KEY_VOLUME_DOWN;
    case 0x0d: case 0x4e: return KEY_VOLUME_UP;
    default: return KEY_NONE;
    }
}

static char typed(uint8_t code)
{
    static const char digits[] = "1234567890", top[] = "QWERTYUIOP", home[] = "ASDFGHJKL", bottom[] = "ZXCVBNM";

    if (code >= 0x02 && code <= 0x0b)
        return digits[code - 0x02];
    if (code >= 0x10 && code <= 0x19)
        return top[code - 0x10];
    if (code >= 0x1e && code <= 0x26)
        return home[code - 0x1e];
    if (code >= 0x2c && code <= 0x32)
        return bottom[code - 0x2c];
    switch (code) {
    case 0x0e: return '\b';
    case 0x39: return ' ';
    case 0x34: return '.';
    case 0x0c: case 0x4a: return '-';
    default: return 0;
    }
}

int hal_poll(HalEvent *event)
{
    for (int i = 0; i < 64; i++) {
        uint8_t status = inb(0x64);
        uint8_t code;

        if (status == 0xff || !(status & 1))
            return 0;
        code = inb(0x60);
        if ((status & 0x20) || code == 0xe0 || code == 0xe1)
            continue;
        event->key = translate(code & 0x7f);
        event->down = !(code & 0x80);
        event->text = typed(code & 0x7f);
        return 1;
    }
    return 0;
}

uint64_t hal_micros(void)
{
    return (rdtsc() - tsc_start) / tsc_per_us;
}

void hal_volume(int level)
{
    (void)level;
}

void hal_tone(uint32_t freq)
{
    if (freq < 40 || freq > 20000)
        freq = 0;
    if (freq == current_tone)
        return;
    current_tone = freq;
    if (!freq) {
        outb(0x61, inb(0x61) & 0xfc);
        return;
    }
    uint32_t divisor = PIT_HZ / freq;
    outb(0x43, 0xb6);
    outb(0x42, divisor & 0xff);
    outb(0x42, (divisor >> 8) & 0xff);
    outb(0x61, inb(0x61) | 3);
}

void hal_idle(void)
{
    __asm__ volatile("pause");
}

static int same_name(const char *a, const char *b)
{
    while (*a && (*a | 32) == (*b | 32)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

static Saved *find_saved(const char *name)
{
    for (int i = 0; i < SAVE_FILES; i++)
        if (same_name(saved[i].name, name))
            return &saved[i];
    return 0;
}

static int sector_read(uint32_t lba, uint8_t *sector)
{
    return disk_read(current_disk, lba, sector, 1);
}

static int sector_write(uint32_t lba, const uint8_t *sector)
{
    return disk_write(current_disk, lba, sector, 1);
}

size_t hal_file_read(const char *name, void *buffer, size_t capacity)
{
    Saved *file = find_saved(name);
    const uint8_t *from;
    size_t size = 0;

    if (!file)
        return 0;
    from = file->module.data;
    if (from && file->module.size <= SAVE_CAPACITY) {
        size = file->module.size;
        for (size_t i = 0; i < size; i++)
            file->known[i] = from[i];
    }
    for (current_disk = 0; !size && current_disk < disk_count(); current_disk++)
        size = fat_read_file(sector_read, name, file->known, SAVE_CAPACITY);
    if (size > capacity)
        return 0;
    file->size = size;
    for (size_t i = 0; i < size; i++)
        ((uint8_t *)buffer)[i] = file->known[i];
    return size;
}

int hal_file_write(const char *name, const void *data, size_t size)
{
    Saved *file = find_saved(name);

    if (!file || size != file->size)
        return 0;
    for (current_disk = 0; current_disk < disk_count(); current_disk++) {
        size_t i = 0;

        if (fat_read_file(sector_read, name, on_disk, SAVE_CAPACITY) != size)
            continue;
        while (i < size && on_disk[i] == file->known[i])
            i++;
        if (i != size || !fat_write_file(sector_read, sector_write, name, data, size))
            continue;
        if (!disk_flush(current_disk))
            continue;
        for (i = 0; i < size; i++)
            file->known[i] = ((const uint8_t *)data)[i];
        file->module.data = 0;
        return 1;
    }
    return 0;
}

int hal_disk_count(void)
{
    return disk_count();
}

const char *hal_disk_name(int disk)
{
    return disk_name(disk);
}

uint64_t hal_disk_sectors(int disk)
{
    return disk_sectors(disk);
}

int hal_disk_read(int disk, uint64_t lba, void *data, int count)
{
    return disk_read(disk, lba, data, count);
}

int hal_disk_write(int disk, uint64_t lba, const void *data, int count)
{
    return disk_write(disk, lba, data, count);
}

int hal_disk_flush(int disk)
{
    return disk_flush(disk);
}

const uint8_t *hal_install_image(size_t *size)
{
    *size = install.size;
    return install.data;
}

static const Tag *next_tag(const Tag *tag)
{
    return (const Tag *)((const uint8_t *)tag + ((tag->size + 7) & ~7u));
}

static uintptr_t skip_used(const uint8_t *info, uintptr_t at, uintptr_t *end)
{
    const Tag *first = (const Tag *)(info + 8);
    uintptr_t info_start = (uintptr_t)info, info_end = info_start + *(const uint32_t *)info;

    if (info_end > at && info_start <= at)
        at = info_end;
    else if (info_start > at && info_start < *end)
        *end = info_start;
    for (const Tag *tag = first; tag->type; tag = next_tag(tag))
        if (tag->type == 3) {
            const ModuleTag *module = (const ModuleTag *)tag;
            if (module->end > at && module->start <= at)
                at = module->end;
            else if (module->start > at && module->start < *end)
                *end = module->start;
        }
    return at;
}

static void use_gap(const uint8_t *info, uintptr_t from, uintptr_t region_start,
                    uintptr_t region_end, uintptr_t *best_start, uintptr_t *best_end)
{
    uintptr_t end = region_end, at;

    if (from < region_start || from >= region_end)
        return;
    for (;;) {
        end = region_end;
        at = skip_used(info, from, &end);
        if (at == from)
            break;
        from = at;
    }
    if (end > from && end - from > *best_end - *best_start) {
        *best_start = from;
        *best_end = end;
    }
}

static void memory_init(const uint8_t *info)
{
    const Tag *first = (const Tag *)(info + 8), *map = 0;
    const uint8_t *entry, *entries_end;
    uintptr_t best_start = 0, best_end = 0;
    uint32_t entry_size;

    for (const Tag *tag = first; tag->type; tag = next_tag(tag))
        if (tag->type == 6)
            map = tag;
    if (!map)
        return;
    entry_size = ((const uint32_t *)map)[2];
    entry = (const uint8_t *)map + 16;
    entries_end = (const uint8_t *)map + map->size;
    for (; entry_size && entry < entries_end; entry += entry_size) {
        const MemoryEntry *region = (const MemoryEntry *)entry;
        uint64_t start = region->base, end = region->base + region->length;

        if (region->type != 1)
            continue;
        if (start < 0x100000)
            start = 0x100000;
        if (end > 0x100000000ull)
            end = 0x100000000ull;
        if (start < (uintptr_t)__bss_end && end > 0x100000)
            start = (uintptr_t)__bss_end;
        if (end <= start)
            continue;
        use_gap(info, start, start, end, &best_start, &best_end);
        use_gap(info, (uintptr_t)__bss_end, start, end, &best_start, &best_end);
        use_gap(info, (uintptr_t)info + *(const uint32_t *)info, start, end, &best_start, &best_end);
        for (const Tag *tag = first; tag->type; tag = next_tag(tag))
            if (tag->type == 3)
                use_gap(info, ((const ModuleTag *)tag)->end, start, end, &best_start, &best_end);
    }
    arena_init(best_start, best_end);
}

static int load_modules(const uint8_t *info, HalBlob **out)
{
    const Tag *first = (const Tag *)(info + 8);
    HalBlob *blobs = 0;
    int total = 0, count = 0;

    for (const Tag *tag = first; tag->type; tag = next_tag(tag))
        if (tag->type == 3)
            total++;
    while (total > 0 && !(blobs = hal_alloc((size_t)total * sizeof(*blobs))))
        total /= 2;
    for (const Tag *tag = first; tag->type && count < total; tag = next_tag(tag))
        if (tag->type == 3) {
            const ModuleTag *module = (const ModuleTag *)tag;
            blobs[count].data = (const void *)(uintptr_t)module->start;
            blobs[count].size = module->end - module->start;
            blobs[count].name = base_name((const char *)(module + 1));
            Saved *file = find_saved(blobs[count].name);
            if (same_name(blobs[count].name, "install.img.gz") || same_name(blobs[count].name, "install.img"))
                install = blobs[count];
            else if (file)
                file->module = blobs[count];
            else
                count++;
        }
    return library_build(blobs, count, out);
}

void kmain(uint32_t magic, const uint8_t *info)
{
    HalBlob *blobs = 0;
    int count;

    if (magic != 0x36d76289)
        return;
    for (const Tag *tag = (const Tag *)(info + 8); tag->type; tag = next_tag(tag))
        if (tag->type == 8)
            screen = *(const FramebufferTag *)tag;
    if (screen.type != 1 || screen.bpp < 15 || screen.width < 320 || screen.height < 240)
        return;

    pages_init();
    if (!mmio_map(screen.address, (uint64_t)screen.pitch * screen.height * (uint64_t)fb_pages, 0))
        return;
    write_combine(screen.address, (uint64_t)screen.pitch * screen.height * (uint64_t)fb_pages);
    framebuffer = (volatile uint8_t *)(uintptr_t)screen.address;
    timer_init();
    for (int i = 0; i < 32 && (inb(0x64) & 1); i++)
        inb(0x60);
    memory_init(info);
    disk_init();
    count = load_modules(info, &blobs);
    core_main(blobs, count);
}
