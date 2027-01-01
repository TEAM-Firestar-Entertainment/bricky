#include "fat.h"

#define SECTOR 512
#define NAME_MAX_LEN 64
#define WALK_LIMIT 0x100000u
#define FILE_LIMIT 0x20000000u

typedef struct {
    FatRead read;
    uint32_t fat_start, data_start, root_start, root_sectors, root_cluster, clusters;
    uint32_t per_cluster;
    int fat32;
    FatAlloc alloc;
    FatFound found;
    uint32_t cached;
    const char *target;
    uint32_t target_first, target_size;
    uint8_t table[SECTOR];
} Volume;

typedef struct {
    uint32_t cluster, sector, index, visited;
    int fixed;
} Chain;

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)le16(p) | ((uint32_t)le16(p + 2) << 16);
}

static int valid_cluster(const Volume *v, uint32_t cluster)
{
    return cluster >= 2 && cluster - 2 < v->clusters;
}

static uint32_t next_cluster(Volume *v, uint32_t cluster)
{
    uint32_t width = v->fat32 ? 4 : 2;
    uint32_t lba = v->fat_start + cluster * width / SECTOR;
    uint32_t at = cluster * width % SECTOR;

    if (v->cached != lba) {
        if (!v->read(lba, v->table)) {
            v->cached = 0xffffffffu;
            return 0;
        }
        v->cached = lba;
    }
    return v->fat32 ? le32(v->table + at) & 0x0fffffffu : le16(v->table + at);
}

static int chain_read(Volume *v, Chain *c, uint8_t *sector)
{
    if (c->fixed) {
        if (c->index >= v->root_sectors)
            return 0;
        return v->read(v->root_start + c->index++, sector);
    }
    if (c->index == v->per_cluster) {
        c->cluster = next_cluster(v, c->cluster);
        c->index = 0;
    }
    if (!valid_cluster(v, c->cluster) || c->visited++ >= WALK_LIMIT)
        return 0;
    return v->read(v->data_start + (c->cluster - 2) * v->per_cluster + c->index++, sector);
}

static Chain chain_open(const Volume *v, uint32_t cluster)
{
    Chain c = {cluster, 0, 0, 0, 0};
    if (cluster == 0) {
        if (v->fat32)
            c.cluster = v->root_cluster;
        else
            c.fixed = 1;
    }
    return c;
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int same_text(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return lower(*a) == lower(*b);
}

static int is_brick(const char *name)
{
    int n = 0;
    while (name[n])
        n++;
    if (name[0] == '.')
        return 0;
    return (n > 6 && same_text(name + n - 6, ".brick")) || (n > 10 && same_text(name + n - 10, ".brickpack"));
}

static void load_file(Volume *v, const char *name, uint32_t cluster, uint32_t size)
{
    Chain c = chain_open(v, cluster);
    uint8_t sector[SECTOR];
    uint8_t *data;
    uint32_t done = 0;

    if (!valid_cluster(v, cluster) || size == 0 || size > FILE_LIMIT || !(data = v->alloc(size)))
        return;
    while (done < size) {
        if (!chain_read(v, &c, sector))
            return;
        for (int i = 0; i < SECTOR && done < size; i++)
            data[done++] = sector[i];
    }
    v->found(name, data, size);
}

static uint8_t checksum(const uint8_t *short_name)
{
    uint8_t sum = 0;

    for (int i = 0; i < 11; i++)
        sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + short_name[i]);
    return sum;
}

static uint32_t scan(Volume *v, uint32_t directory, const char *wanted)
{
    static const int places[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    Chain c = chain_open(v, directory);
    uint8_t sector[SECTOR];
    char long_name[NAME_MAX_LEN];
    int have_long = 0;
    uint8_t long_sum = 0;
    uint32_t subdirectory = 0;

    for (int i = 0; i < NAME_MAX_LEN; i++)
        long_name[i] = 0;
    for (int blocks = 0; blocks < 0x100000 && chain_read(v, &c, sector); blocks++) {
        for (int offset = 0; offset < SECTOR; offset += 32) {
            const uint8_t *e = sector + offset;
            char short_name[13];
            const char *name;
            uint32_t first;
            int n = 0;

            if (e[0] == 0)
                return subdirectory;
            if (e[0] == 0xe5) {
                have_long = 0;
                continue;
            }
            if (e[11] == 0x0f) {
                int order = e[0] & 0x1f;
                if (e[0] & 0x40) {
                    for (int i = 0; i < NAME_MAX_LEN; i++)
                        long_name[i] = 0;
                    have_long = 1;
                    long_sum = e[13];
                }
                for (int i = 0; order > 0 && i < 13; i++) {
                    int at = (order - 1) * 13 + i;
                    uint16_t ch = le16(e + places[i]);
                    if (ch == 0 || ch == 0xffff)
                        break;
                    if (at >= NAME_MAX_LEN - 1) {
                        have_long = 0;
                        break;
                    }
                    long_name[at] = ch < 128 ? (char)ch : '_';
                }
                continue;
            }
            for (int i = 0; i < 8 && e[i] != ' '; i++)
                short_name[n++] = (char)e[i];
            if (e[8] != ' ') {
                short_name[n++] = '.';
                for (int i = 8; i < 11 && e[i] != ' '; i++)
                    short_name[n++] = (char)e[i];
            }
            short_name[n] = 0;
            name = have_long && long_sum == checksum(e) ? long_name : short_name;
            have_long = 0;
            first = le16(e + 26) | (v->fat32 ? (uint32_t)le16(e + 20) << 16 : 0);
            if (e[11] & 0x08)
                continue;
            if (e[11] & 0x10) {
                if (wanted && same_text(name, wanted))
                    subdirectory = first;
            } else if (!(e[11] & 0x06)) {
                if (v->target && same_text(name, v->target)) {
                    v->target_first = first;
                    v->target_size = le32(e + 28);
                } else if (v->found && is_brick(name)) {
                    load_file(v, name, first, le32(e + 28));
                }
            }
        }
    }
    return subdirectory;
}

static int is_boot_sector(const uint8_t *s)
{
    uint8_t per = s[13];
    return s[510] == 0x55 && s[511] == 0xaa && (s[0] == 0xeb || s[0] == 0xe9)
        && le16(s + 11) == SECTOR && per && !(per & (per - 1)) && le16(s + 14) && s[16];
}

static uint32_t gpt_volume(Volume *v, uint8_t *s)
{
    uint32_t entries, count;

    if (!v->read(1, s) || s[0] != 'E' || s[1] != 'F' || s[2] != 'I' || le32(s + 76))
        return 0;
    entries = le32(s + 72);
    count = le32(s + 80);
    for (uint32_t i = 0; i < count && i < 16; i++) {
        uint32_t start;

        if (!v->read(entries + i / 4, s))
            return 0;
        start = le32(s + (i % 4) * 128 + 32);
        if (!start || le32(s + (i % 4) * 128 + 36))
            continue;
        if (v->read(start, s) && is_boot_sector(s))
            return start;
    }
    return 0;
}

static int mount(Volume *v)
{
    uint8_t s[SECTOR];
    uint32_t base = 0, fat_size, total, reserved, root_entries, data_offset;

    if (!v->read(0, s))
        return 0;
    if (!is_boot_sector(s)) {
        if (s[510] != 0x55 || s[511] != 0xaa)
            return 0;
        for (int i = 0; i < 4 && !base; i++) {
            uint8_t type = s[446 + i * 16 + 4];
            if (type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0b || type == 0x0c || type == 0x0e)
                base = le32(s + 446 + i * 16 + 8);
        }
        if (!base && s[446 + 4] == 0xee)
            base = gpt_volume(v, s);
        if (!base || !v->read(base, s) || !is_boot_sector(s))
            return 0;
    }
    reserved = le16(s + 14);
    root_entries = le16(s + 17);
    total = le16(s + 19) ? le16(s + 19) : le32(s + 32);
    fat_size = le16(s + 22) ? le16(s + 22) : le32(s + 36);
    if (!fat_size || fat_size > 0x200000u)
        return 0;
    v->per_cluster = s[13];
    v->fat_start = base + reserved;
    v->root_start = v->fat_start + s[16] * fat_size;
    v->root_sectors = (root_entries * 32 + SECTOR - 1) / SECTOR;
    v->data_start = v->root_start + v->root_sectors;
    data_offset = reserved + s[16] * fat_size + v->root_sectors;
    if (total <= data_offset)
        return 0;
    v->clusters = (total - data_offset) / v->per_cluster;
    if (v->clusters < 4085)
        return 0;
    v->fat32 = v->clusters >= 65525;
    v->root_cluster = v->fat32 ? le32(s + 44) : 0;
    return 1;
}

int fat_load_bricks(FatRead read, FatAlloc alloc, FatFound found)
{
    static Volume v;
    uint32_t games;

    v.read = read;
    v.alloc = alloc;
    v.found = found;
    v.target = 0;
    v.cached = 0xffffffffu;
    if (!mount(&v))
        return 0;
    games = scan(&v, 0, "games");
    if (games)
        scan(&v, games, 0);
    return 1;
}

#define FILE_SECTORS 16

static size_t locate(FatRead read, const char *name, uint32_t *sectors)
{
    static Volume v;
    uint32_t games, cluster, count;

    v.read = read;
    v.found = 0;
    v.target = name;
    v.target_first = 0;
    v.target_size = 0;
    v.cached = 0xffffffffu;
    if (!mount(&v))
        return 0;
    games = scan(&v, 0, "games");
    if (games)
        scan(&v, games, 0);
    if (!v.target_size || v.target_size > FILE_SECTORS * SECTOR)
        return 0;
    count = (v.target_size + SECTOR - 1) / SECTOR;
    cluster = v.target_first;
    for (uint32_t i = 0; i < count; i++) {
        if (i && i % v.per_cluster == 0)
            cluster = next_cluster(&v, cluster);
        if (!valid_cluster(&v, cluster))
            return 0;
        sectors[i] = v.data_start + (cluster - 2) * v.per_cluster + i % v.per_cluster;
    }
    return v.target_size;
}

size_t fat_read_file(FatRead read, const char *name, void *buffer, size_t capacity)
{
    uint32_t sectors[FILE_SECTORS];
    uint8_t sector[SECTOR];
    uint8_t *out = buffer;
    size_t size = locate(read, name, sectors);

    if (size > capacity)
        return 0;
    for (size_t done = 0; done < size; done++) {
        if (done % SECTOR == 0 && !read(sectors[done / SECTOR], sector))
            return 0;
        out[done] = sector[done % SECTOR];
    }
    return size;
}

int fat_write_file(FatRead read, FatWrite write, const char *name, const void *data, size_t size)
{
    uint32_t sectors[FILE_SECTORS];
    uint8_t sector[SECTOR];
    const uint8_t *in = data;

    if (!size || locate(read, name, sectors) != size)
        return 0;
    for (size_t start = 0; start < size; start += SECTOR) {
        if (!read(sectors[start / SECTOR], sector))
            return 0;
        for (size_t i = 0; i < SECTOR && start + i < size; i++)
            sector[i] = in[start + i];
        if (!write(sectors[start / SECTOR], sector))
            return 0;
    }
    return 1;
}
