#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fat.h"

static unsigned char *disk;
static size_t sectors;
static int found_count, quiet;
static uint32_t state = 99, damage;

static uint32_t roll(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static int read_sector(uint32_t lba, uint8_t *out)
{
    if (lba >= sectors)
        return 0;
    memcpy(out, disk + (size_t)lba * 512, 512);
    if (damage && roll() % damage == 0)
        for (int i = 0; i < 16; i++)
            out[roll() % 512] = (uint8_t)roll();
    return 1;
}

static uint8_t pool[1 << 20];
static size_t used;

static void *take(size_t size)
{
    size_t start = (used + 7) & ~(size_t)7;
    if (start > sizeof(pool) || size > sizeof(pool) - start)
        return 0;
    used = start + size;
    return pool + start;
}

static void found(const char *name, const uint8_t *data, size_t size)
{
    unsigned sum = 0;
    for (size_t i = 0; i < size; i++)
        sum += data[i];
    if (!quiet)
        printf("  %s %zu %u\n", name, size, sum);
    found_count++;
}

int main(int argc, char **argv)
{
    FILE *f;
    long size;

    if (argc != 2 || !(f = fopen(argv[1], "rb")))
        return 1;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    disk = malloc((size_t)size);
    if (!disk || fread(disk, 1, (size_t)size, f) != (size_t)size)
        return 1;
    fclose(f);
    sectors = (size_t)size / 512;
    if (!fat_load_bricks(read_sector, take, found) || !found_count)
        return 1;
    printf("%s: %d cartridges\n", argv[1], found_count);
    quiet = 1;
    for (int i = 0; i < 3000; i++) {
        damage = 1 + roll() % 8;
        used = 0;
        fat_load_bricks(read_sector, take, found);
    }
    printf("%s: damaged reads handled safely\n", argv[1]);
    free(disk);
    return 0;
}
