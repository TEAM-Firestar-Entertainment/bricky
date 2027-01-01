#include "arena.h"
#include "fat.h"
#include "hal.h"
#include "io.h"
#include "library.h"

#define POOL_ADDRESS 0x01000000u
#define BUTTONS 12
#define QUEUE 32
#define SERIAL_HOLD_US 120000u

static const uint8_t button_pin[BUTTONS] = {5, 6, 13, 19, 26, 21, 20, 16, 12, 23, 24, 25};

static uint32_t mail[48] __attribute__((aligned(64)));
static uint32_t *framebuffer;
static uint32_t fb_pitch, fb_width, fb_height;
static int swap_colors;
static int fb_pages = 1, draw_page;
typedef struct Node {
    HalBlob blob;
    struct Node *next;
} Node;

static Node *found_list;
static int found_total;
static uint32_t ram_megabytes = 256;
static HalEvent queue[QUEUE];
static unsigned queue_head, queue_tail;
static uint32_t release_at[KEY_NONE];
static uint32_t serial_down, button_down, button_stuck, button_time[BUTTONS];
static int escape_state;
static uint32_t escape_time;
static uint32_t current_tone;
static int has_sound;
static int has_card;
static int volume_level;
#ifdef __aarch64__
uint32_t peripheral_base = 0x3f000000u;
#endif
extern volatile uint32_t abort_count;

void gpio_function(int pin, int function)
{
    uint32_t address = GPIO_BASE + (uint32_t)(pin / 10) * 4;
    uint32_t shift = (uint32_t)(pin % 10) * 3;
    write32(address, (read32(address) & ~(7u << shift)) | ((uint32_t)function << shift));
}

static void gpio_pull_up(int pin)
{
    if (IS_PI4) {
        uint32_t address = GPIO_BASE + 0xe4 + (uint32_t)(pin / 16) * 4;
        uint32_t shift = (uint32_t)(pin % 16) * 2;
        write32(address, (read32(address) & ~(3u << shift)) | (1u << shift));
        return;
    }
    write32(GPIO_BASE + 0x94, 2);
    delay_us(5);
    write32(GPIO_BASE + 0x98 + (uint32_t)(pin / 32) * 4, 1u << (pin % 32));
    delay_us(5);
    write32(GPIO_BASE + 0x94, 0);
    write32(GPIO_BASE + 0x98 + (uint32_t)(pin / 32) * 4, 0);
}

static int mailbox_call(void)
{
    uint32_t message = ((uint32_t)(uintptr_t)mail | 0xc0000000u) | 8;
    uint32_t start = read32(TIMER_LOW);

    while (read32(MAILBOX + 0x38) & 0x80000000u)
        if (read32(TIMER_LOW) - start > 1000000)
            return 0;
    cache_flush(mail, sizeof(mail));
    write32(MAILBOX + 0x20, message);
    for (;;) {
        if (!(read32(MAILBOX + 0x18) & 0x40000000u) && read32(MAILBOX) == message)
            break;
        if (read32(TIMER_LOW) - start > 1000000)
            return 0;
    }
    cache_flush(mail, sizeof(mail));
    return *(volatile uint32_t *)&mail[1] == 0x80000000u;
}

uint32_t mailbox_clock(uint32_t id)
{
    const uint32_t request[] = {32, 0, 0x30002, 8, 4, id, 0, 0};
    for (int i = 0; i < 8; i++)
        mail[i] = request[i];
    return mailbox_call() ? mail[6] : 0;
}

static uint32_t memory_end(void)
{
    const uint32_t request[] = {32, 0, 0x10005, 8, 0, 0, 0, 0};
    for (int i = 0; i < 8; i++)
        mail[i] = request[i];
    if (!mailbox_call() || !mail[6])
        return 0x08000000u;
    return mail[5] + mail[6];
}

static void uart_init(void)
{
    const uint32_t request[] = {36, 0, 0x38002, 12, 8, 2, 3000000, 0, 0};
    for (int i = 0; i < 9; i++)
        mail[i] = request[i];
    write32(UART + 0x30, 0);
    mailbox_call();
    gpio_function(32, 0);
    gpio_function(33, 0);
    gpio_function(14, 4);
    gpio_function(15, 4);
    gpio_pull_up(15);
    write32(UART + 0x44, 0x7ff);
    write32(UART + 0x24, 1);
    write32(UART + 0x28, 40);
    write32(UART + 0x2c, 0x70);
    write32(UART + 0x30, 0x301);
}

static void uart_print(const char *text)
{
    for (; *text; text++) {
        uint32_t start = read32(TIMER_LOW);
        while (read32(UART + 0x18) & 0x20)
            if (read32(TIMER_LOW) - start > 10000)
                return;
        write32(UART, (uint32_t)*text);
    }
}

static int framebuffer_init(void)
{
    const uint32_t request[] = {
        35 * 4, 0,
        0x48003, 8, 8, 640, 480,
        0x48004, 8, 8, 656, 960,
        0x48009, 8, 8, 0, 0,
        0x48005, 4, 4, 32,
        0x48006, 4, 4, 0,
        0x40001, 8, 4, 4096, 0,
        0x40008, 4, 0, 0,
        0
    };
    for (unsigned i = 0; i < sizeof(request) / 4; i++)
        mail[i] = request[i];
    if (!mailbox_call() || !mail[28])
        return 0;
    fb_width = mail[5];
    fb_height = mail[6];
    swap_colors = mail[24] == 1;
    framebuffer = (uint32_t *)(uintptr_t)(mail[28] & 0x3fffffffu);
    fb_pitch = mail[33];
    if (mail[10] > fb_width && mail[11] >= fb_height * 2 && mail[29] >= fb_pitch * fb_height * 2)
        fb_pages = 2;
    return fb_width >= 320 && fb_height >= 240;
}

static void sound_init(void)
{
    uint32_t divisor = IS_PI4 ? 54 : 19;

    if (!IS_PI4) {
        gpio_function(45, 4);
        gpio_function(18, 2);
    }
    gpio_function(40, 4);
    gpio_function(41, 4);
    write32(PERIPHERAL + 0x1010a0, 0x5a000000u | 1);
    delay_us(200);
    write32(PERIPHERAL + 0x1010a4, 0x5a000000u | (divisor << 12));
    write32(PERIPHERAL + 0x1010a0, 0x5a000000u | 0x11);
    delay_us(200);
    uint32_t before = abort_count;
    write32(PERIPHERAL + 0x20c000u, 0);
    cache_barrier();
    has_sound = abort_count == before;
}

static void pwm_set(uint32_t base, uint32_t range, uint32_t high)
{
    write32(base, 0);
    if (!range)
        return;
    write32(base + 0x10, range);
    write32(base + 0x14, high);
    write32(base + 0x20, range);
    write32(base + 0x24, high);
    write32(base, 0x8181);
}

void hal_volume(int level)
{
    if (level == volume_level)
        return;
    volume_level = level;
    current_tone = 0xffffffffu;
}

void hal_tone(uint32_t freq)
{
    uint32_t range, high;

    if (freq < 40 || freq > 20000)
        freq = 0;
    if (!has_sound || freq == current_tone)
        return;
    current_tone = freq;
    range = freq ? 1000000u / freq : 0;
    high = range * (uint32_t)volume_level / 100;
    pwm_set(PERIPHERAL + 0x20c000u, range, high);
    if (IS_PI4)
        pwm_set(PERIPHERAL + 0x20c800u, range, high);
}

static char typed;

static void push(int key, int down)
{
    if (queue_head - queue_tail < QUEUE) {
        queue[queue_head % QUEUE].key = key;
        queue[queue_head % QUEUE].down = down;
        queue[queue_head % QUEUE].text = down ? typed : 0;
        if (down)
            typed = 0;
        queue_head++;
    }
}

static void serial_tap(int key)
{
    uint32_t now = read32(TIMER_LOW);
    if (serial_down & (1u << key))
        push(key, 0);
    push(key, 1);
    serial_down |= 1u << key;
    release_at[key] = now + SERIAL_HOLD_US;
}

static void serial_byte(uint8_t c)
{
    static const uint8_t arrows[4] = {KEY_UP, KEY_DOWN, KEY_RIGHT, KEY_LEFT};

    if (escape_state == 1) {
        if (c == '[' || c == 'O') {
            escape_state = 2;
            return;
        }
        escape_state = 0;
        serial_tap(KEY_BACK);
    } else if (escape_state == 2) {
        escape_state = 0;
        if (c >= 'A' && c <= 'D')
            serial_tap(arrows[c - 'A']);
        return;
    }
    if (c >= 'a' && c <= 'z')
        typed = (char)(c - 32);
    else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
        typed = (char)c;
    else if (c == 8 || c == 127)
        typed = '\b';
    else if (c == ' ' || c == '.' || c == '-' || c == '_')
        typed = (char)c;
    switch (c) {
    case 27:
        escape_state = 1;
        escape_time = read32(TIMER_LOW);
        break;
    case 'w': case 'W': serial_tap(KEY_UP); break;
    case 's': case 'S': serial_tap(KEY_DOWN); break;
    case 'a': case 'A': serial_tap(KEY_LEFT); break;
    case 'd': case 'D': serial_tap(KEY_RIGHT); break;
    case ' ': case 'z': case 'Z': serial_tap(KEY_A); break;
    case 'x': case 'X': serial_tap(KEY_B); break;
    case '\r': case '\n': serial_tap(KEY_START); break;
    case 'q': case 'Q': case 8: case 127: serial_tap(KEY_BACK); break;
    case 'p': case 'P': serial_tap(KEY_PAUSE); break;
    case 'f': case 'F': serial_tap(KEY_FAVORITE); break;
    case '-': case '_': serial_tap(KEY_VOLUME_DOWN); break;
    case '=': case '+': serial_tap(KEY_VOLUME_UP); break;
    }
    if (typed)
        push(KEY_NONE, 1);
}

static void scan_inputs(void)
{
    uint32_t now = read32(TIMER_LOW);
    uint32_t levels = read32(GPIO_BASE + 0x34);

    for (int i = 0; i < 64 && !(read32(UART + 0x18) & 0x10); i++)
        serial_byte((uint8_t)read32(UART));
    if (escape_state && now - escape_time > 30000) {
        if (escape_state == 1)
            serial_tap(KEY_BACK);
        escape_state = 0;
    }
    for (int key = 0; key < KEY_NONE; key++)
        if ((serial_down & (1u << key)) && (int32_t)(now - release_at[key]) >= 0) {
            serial_down &= ~(1u << key);
            push(key, 0);
        }
    for (int i = 0; i < BUTTONS; i++) {
        uint32_t bit = 1u << i;
        int pressed = !((levels >> button_pin[i]) & 1);

        if (button_stuck & bit) {
            if (!pressed)
                button_stuck &= ~bit;
            continue;
        }
        if (pressed != !!(button_down & bit) && now - button_time[i] > 10000) {
            button_down ^= bit;
            button_time[i] = now;
            push(i, pressed);
        }
    }
}

static void buttons_init(void)
{
    for (int i = 0; i < BUTTONS; i++) {
        gpio_function(button_pin[i], 0);
        gpio_pull_up(button_pin[i]);
    }
    delay_us(1000);
    for (int i = 0; i < BUTTONS; i++)
        if (!((read32(GPIO_BASE + 0x34) >> button_pin[i]) & 1))
            button_stuck |= 1u << i;
}

int hal_poll(HalEvent *event)
{
    if (queue_head == queue_tail)
        scan_inputs();
    if (queue_head == queue_tail)
        return 0;
    *event = queue[queue_tail % QUEUE];
    queue_tail++;
    return 1;
}

uint64_t hal_micros(void)
{
    uint32_t high, low;
    do {
        high = read32(TIMER_LOW + 4);
        low = read32(TIMER_LOW);
    } while (high != read32(TIMER_LOW + 4));
    return ((uint64_t)high << 32) | low;
}

void hal_idle(void)
{
}

int hal_width(void)
{
    return (int)fb_width;
}

int hal_height(void)
{
    return (int)fb_height;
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
    const uint32_t request[] = {32, 0, 0x48009, 8, 8, 0, (uint32_t)page * fb_height, 0};

    cache_barrier();
    if (fb_pages < 2)
        return;
    for (int i = 0; i < 8; i++)
        mail[i] = request[i];
    mailbox_call();
}

void hal_pixel_run(int x, int y, int length, uint32_t rgb)
{
    volatile uint32_t *out;

    if (y < 0 || y >= (int)fb_height || x < 0 || x >= (int)fb_width)
        return;
    if (length > (int)fb_width - x)
        length = (int)fb_width - x;
    if (swap_colors)
        rgb = ((rgb & 0xff) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 0xff);
    out = (volatile uint32_t *)((uint8_t *)framebuffer + ((uint32_t)draw_page * fb_height + (uint32_t)y) * fb_pitch) + x;
    for (int i = 0; i < length; i++)
        out[i] = rgb;
}

static void found_cart(const char *name, const uint8_t *data, size_t size)
{
    size_t length = 0;
    Node *node;
    char *copy;

    while (name[length])
        length++;
    node = hal_alloc(sizeof(*node));
    copy = hal_alloc(length + 1);
    if (!node || !copy)
        return;
    for (size_t i = 0; i <= length; i++)
        copy[i] = name[i];
    node->blob.data = data;
    node->blob.size = size;
    node->blob.name = copy;
    node->next = found_list;
    found_list = node;
    found_total++;
}

static int collect(HalBlob **out)
{
    HalBlob *blobs = 0;
    int total = found_total, count = 0;

    while (total > 0 && !(blobs = hal_alloc((size_t)total * sizeof(*blobs))))
        total /= 2;
    for (Node *node = found_list; node && count < total; node = node->next)
        blobs[count++] = node->blob;
    return library_build(blobs, count, out);
}

size_t hal_file_read(const char *name, void *buffer, size_t capacity)
{
    return has_card ? fat_read_file(sd_read, name, buffer, capacity) : 0;
}

int hal_file_write(const char *name, const void *data, size_t size)
{
    return has_card && fat_write_file(sd_read, sd_write, name, data, size);
}

void kmain(void)
{
    uint32_t emmc_clock, ram_end;
    HalBlob *blobs = 0;
    int count;

#ifdef __aarch64__
    uint64_t id;

    __asm__ volatile("mrs %0, midr_el1" : "=r"(id));
    if (((id >> 4) & 0xfff) == 0xd08)
        peripheral_base = 0xfe000000u;
#endif
    uart_init();
    uart_print("Bricky OS\r\n");
    if (!framebuffer_init()) {
        uart_print("no display\r\n");
        return;
    }
    emmc_clock = mailbox_clock(IS_PI4 ? 12 : 1);
    ram_end = memory_end();
    if (ram_end > PERIPHERAL)
        ram_end = PERIPHERAL;
    ram_end &= ~0x1fffffu;
    ram_megabytes = ram_end >> 20;
    arena_init(POOL_ADDRESS, ram_end);
    caches_enable((uint32_t)(uintptr_t)framebuffer, fb_pitch * fb_height * (uint32_t)fb_pages, ram_megabytes);
    sound_init();
    buttons_init();
    has_card = sd_init(emmc_clock);
    if (!has_card)
        uart_print("no SD card\r\n");
    else if (!fat_load_bricks(sd_read, hal_alloc, found_cart))
        uart_print("no FAT16 or FAT32 volume\r\n");
    count = collect(&blobs);
    core_main(blobs, count);
}

int hal_disk_count(void)
{
    return 0;
}

const char *hal_disk_name(int disk)
{
    (void)disk;
    return "";
}

uint64_t hal_disk_sectors(int disk)
{
    (void)disk;
    return 0;
}

int hal_disk_read(int disk, uint64_t lba, void *data, int count)
{
    (void)disk;
    (void)lba;
    (void)data;
    (void)count;
    return 0;
}

int hal_disk_write(int disk, uint64_t lba, const void *data, int count)
{
    (void)disk;
    (void)lba;
    (void)data;
    (void)count;
    return 0;
}

int hal_disk_flush(int disk)
{
    (void)disk;
    return 0;
}

const uint8_t *hal_install_image(size_t *size)
{
    *size = 0;
    return 0;
}
