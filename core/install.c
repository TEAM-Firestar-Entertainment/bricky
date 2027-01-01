#include "hal.h"
#include "install.h"

#define SECTOR 512
#define CHUNK 8
#define ENTRY_SECTORS 32
#define ENTRY_BYTES (ENTRY_SECTORS * SECTOR)

static uint32_t crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xffffffffu;

    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static void put32(uint8_t *p, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(value >> (i * 8));
}

static void put64(uint8_t *p, uint64_t value)
{
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static void seal(uint8_t *header, uint64_t self, uint64_t other, uint64_t entries, uint64_t sectors)
{
    put64(header + 24, self);
    put64(header + 32, other);
    put64(header + 48, sectors - ENTRY_SECTORS - 2);
    put64(header + 72, entries);
    put32(header + 16, 0);
    put32(header + 16, crc32(header, 92));
}

int install_fits(int disk, size_t image_size)
{
    return image_size >= 4096 * SECTOR && image_size % SECTOR == 0
        && hal_disk_sectors(disk) >= image_size / SECTOR + ENTRY_SECTORS + 1;
}

static int write_checked(int disk, uint64_t lba, const uint8_t *data, int count)
{
    uint8_t back[CHUNK * SECTOR];

    if (!hal_disk_write(disk, lba, data, count) || !hal_disk_read(disk, lba, back, count))
        return 0;
    for (int i = 0; i < count * SECTOR; i++)
        if (back[i] != data[i])
            return 0;
    return 1;
}

int install_run(int disk, const uint8_t *image, size_t image_size, InstallProgress progress)
{
    static uint8_t entries[ENTRY_BYTES];
    uint8_t zero[CHUNK * SECTOR], first[SECTOR], header[SECTOR];
    uint64_t sectors = hal_disk_sectors(disk), count = image_size / SECTOR, last = sectors - 1;
    int shown = -1;

    if (!install_fits(disk, image_size))
        return 0;
    for (int i = 0; i < SECTOR; i++) {
        first[i] = image[i];
        header[i] = image[SECTOR + i];
    }
    if (header[0] != 'E' || header[1] != 'F' || header[2] != 'I' || header[3] != ' ' || header[4] != 'P')
        return 0;
    for (int i = 0; i < ENTRY_BYTES; i++)
        entries[i] = image[2 * SECTOR + i];
    put32(first + 446 + 12, last > 0xffffffffu ? 0xffffffffu : (uint32_t)last);
    for (int i = 0; i < CHUNK * SECTOR; i++)
        zero[i] = 0;
    if (!hal_disk_write(disk, 0, zero, 2))
        return 0;

    for (uint64_t at = 2; at < count;) {
        int step = count - at < CHUNK ? (int)(count - at) : CHUNK;
        int percent = (int)(at * 100 / count);

        if (percent != shown && progress)
            progress(shown = percent);
        if (!write_checked(disk, at, image + at * SECTOR, step))
            return 0;
        at += (uint64_t)step;
    }
    for (int i = 0; i < ENTRY_SECTORS; i += CHUNK)
        if (!write_checked(disk, last - ENTRY_SECTORS + (uint64_t)i, entries + i * SECTOR, CHUNK))
            return 0;
    put32(header + 88, crc32(entries, ENTRY_BYTES));
    seal(header, last, 1, last - ENTRY_SECTORS, sectors);
    if (!write_checked(disk, last, header, 1))
        return 0;
    seal(header, 1, last, 2, sectors);
    if (!write_checked(disk, 1, header, 1) || !write_checked(disk, 0, first, 1) || !hal_disk_flush(disk))
        return 0;
    if (progress)
        progress(100);
    return 1;
}
