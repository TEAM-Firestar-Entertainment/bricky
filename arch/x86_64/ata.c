#include "ata.h"
#include "hal.h"

#define BUSY 0x80
#define DATA_REQUEST 0x08
#define FAILED 0x21

static uint16_t base;
static uint8_t unit;
static uint64_t total;
static char model[41];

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

static int wait_status(uint8_t mask, uint8_t want)
{
    uint64_t start = hal_micros();

    for (int i = 0; i < 4; i++)
        inb((uint16_t)(base + 7));
    for (;;) {
        uint8_t status = inb((uint16_t)(base + 7));

        if (!(status & BUSY)) {
            if (status & FAILED)
                return 0;
            if ((status & mask) == want)
                return 1;
        }
        if (hal_micros() - start > 1000000)
            return 0;
    }
}

static int command(uint32_t lba, uint8_t code)
{
    outb((uint16_t)(base + 6), (uint8_t)(0xe0 | (unit << 4) | ((lba >> 24) & 0x0f)));
    for (int i = 0; i < 4; i++)
        inb((uint16_t)(base + 7));
    outb((uint16_t)(base + 2), 1);
    outb((uint16_t)(base + 3), (uint8_t)lba);
    outb((uint16_t)(base + 4), (uint8_t)(lba >> 8));
    outb((uint16_t)(base + 5), (uint8_t)(lba >> 16));
    outb((uint16_t)(base + 7), code);
    return lba < 0x10000000u;
}

int ata_select(int drive)
{
    base = drive < 2 ? 0x1f0 : 0x170;
    unit = (uint8_t)(drive & 1);
    if (inb((uint16_t)(base + 7)) == 0xff)
        return 0;
    command(0, 0xec);
    if (!inb((uint16_t)(base + 7)) || !wait_status(DATA_REQUEST, DATA_REQUEST))
        return 0;
    total = 0;
    for (int i = 0; i < 256; i++) {
        uint16_t word = inw(base);

        if (i >= 27 && i <= 46) {
            model[(i - 27) * 2] = (char)(word >> 8);
            model[(i - 27) * 2 + 1] = (char)word;
        } else if (i == 60 || i == 61) {
            total |= (uint64_t)word << ((i - 60) * 16);
        }
    }
    return 1;
}

uint64_t ata_sectors(void)
{
    return total;
}

const char *ata_model(void)
{
    return model;
}

int ata_flush(void)
{
    outb((uint16_t)(base + 7), 0xe7);
    return wait_status(DATA_REQUEST, 0);
}

int ata_read(uint32_t lba, uint8_t *sector)
{
    if (lba >= 0x10000000u)
        return 0;
    command(lba, 0x20);
    if (!wait_status(DATA_REQUEST, DATA_REQUEST))
        return 0;
    for (int i = 0; i < 256; i++) {
        uint16_t word = inw(base);
        sector[i * 2] = (uint8_t)word;
        sector[i * 2 + 1] = (uint8_t)(word >> 8);
    }
    return 1;
}

int ata_write(uint32_t lba, const uint8_t *sector)
{
    if (lba >= 0x10000000u)
        return 0;
    command(lba, 0x30);
    if (!wait_status(DATA_REQUEST, DATA_REQUEST))
        return 0;
    for (int i = 0; i < 256; i++)
        outw(base, (uint16_t)(sector[i * 2] | (sector[i * 2 + 1] << 8)));
    return wait_status(DATA_REQUEST, 0);
}
