#include "io.h"

#define EMMC (PERIPHERAL + (IS_PI4 ? 0x340000u : 0x300000u))

#define BLKSIZECNT (EMMC + 0x04)
#define ARG1 (EMMC + 0x08)
#define CMDTM (EMMC + 0x0c)
#define RESP0 (EMMC + 0x10)
#define DATA (EMMC + 0x20)
#define STATUS (EMMC + 0x24)
#define CONTROL0 (EMMC + 0x28)
#define CONTROL1 (EMMC + 0x2c)
#define INTERRUPT (EMMC + 0x30)
#define IRPT_MASK (EMMC + 0x34)
#define IRPT_EN (EMMC + 0x38)
#define SLOTISR_VER (EMMC + 0xfc)

static uint32_t clock_base, card_address;
static int high_capacity;

static int wait_bits(uint32_t address, uint32_t mask, uint32_t want, uint32_t us)
{
    uint32_t start = read32(TIMER_LOW);
    while ((read32(address) & mask) != want)
        if (read32(TIMER_LOW) - start > us)
            return 0;
    return 1;
}

static void reset_line(uint32_t bit)
{
    write32(CONTROL1, read32(CONTROL1) | bit);
    wait_bits(CONTROL1, bit, 0, 100000);
}

static int set_clock(uint32_t target)
{
    uint32_t divisor = (clock_base + 2 * target - 1) / (2 * target);
    uint32_t version = (read32(SLOTISR_VER) >> 16) & 0xff;
    uint32_t value;

    if (version >= 2) {
        if (divisor > 0x3ff)
            divisor = 0x3ff;
    } else {
        uint32_t power = 1;
        while (power < divisor && power < 0x80)
            power <<= 1;
        divisor = power;
    }
    wait_bits(STATUS, 3, 0, 100000);
    write32(CONTROL1, read32(CONTROL1) & ~4u);
    delay_us(10);
    value = read32(CONTROL1) & ~0xffffu;
    value |= (0xeu << 16) | ((divisor & 0xff) << 8) | (((divisor >> 8) & 3) << 6) | 1;
    write32(CONTROL1, value);
    if (!wait_bits(CONTROL1, 2, 2, 100000))
        return 0;
    write32(CONTROL1, value | 4);
    delay_us(2000);
    return 1;
}

static int finish(uint32_t bit)
{
    uint32_t start = read32(TIMER_LOW);
    for (;;) {
        uint32_t status = read32(INTERRUPT);
        if (status & 0x8000) {
            write32(INTERRUPT, status);
            reset_line(1u << 25);
            reset_line(1u << 26);
            return 0;
        }
        if (status & bit) {
            write32(INTERRUPT, bit);
            return 1;
        }
        if (read32(TIMER_LOW) - start > 500000)
            return 0;
    }
}

static int command(uint32_t code, uint32_t argument)
{
    if (!wait_bits(STATUS, 1, 0, 500000))
        return 0;
    write32(INTERRUPT, 0xffffffffu);
    write32(ARG1, argument);
    write32(CMDTM, code);
    return finish(1);
}

int sd_init(uint32_t base_clock)
{
    uint32_t start;
    int modern;

    clock_base = base_clock ? base_clock : 100000000u;
    if (!IS_PI4) {
        for (int pin = 34; pin <= 39; pin++)
            gpio_function(pin, 0);
        for (int pin = 48; pin <= 53; pin++)
            gpio_function(pin, 7);
    }
    write32(CONTROL0, 0);
    write32(CONTROL1, read32(CONTROL1) | (1u << 24));
    if (!wait_bits(CONTROL1, 1u << 24, 0, 100000))
        return 0;
    write32(CONTROL0, 0xf00);
    delay_us(5000);
    if (!set_clock(400000))
        return 0;
    write32(IRPT_EN, 0);
    write32(IRPT_MASK, 0xffffffffu);

    command(0x00000000, 0);
    modern = command(0x08020000, 0x1aa);
    start = read32(TIMER_LOW);
    for (;;) {
        if (command(0x37020000, 0) && command(0x29020000, modern ? 0x51ff8000u : 0x00ff8000u)
            && (read32(RESP0) & 0x80000000u))
            break;
        if (read32(TIMER_LOW) - start > 2000000)
            return 0;
        delay_us(10000);
    }
    high_capacity = (read32(RESP0) >> 30) & 1;
    if (!command(0x02010000, 0) || !command(0x03020000, 0))
        return 0;
    card_address = read32(RESP0) & 0xffff0000u;
    if (!set_clock(25000000))
        return 0;
    if (!command(0x07030000, card_address))
        return 0;
    return command(0x10020000, 512);
}

int sd_read(uint32_t lba, uint8_t *sector)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!wait_bits(STATUS, 2, 0, 500000))
            return 0;
        write32(BLKSIZECNT, (1u << 16) | 512);
        if (!command(0x11220010, high_capacity ? lba : lba * 512) || !finish(0x20))
            continue;
        for (int i = 0; i < 128; i++) {
            uint32_t word = read32(DATA);
            sector[i * 4] = (uint8_t)word;
            sector[i * 4 + 1] = (uint8_t)(word >> 8);
            sector[i * 4 + 2] = (uint8_t)(word >> 16);
            sector[i * 4 + 3] = (uint8_t)(word >> 24);
        }
        if (finish(2))
            return 1;
    }
    return 0;
}

int sd_write(uint32_t lba, const uint8_t *sector)
{
    if (!wait_bits(STATUS, 2, 0, 500000))
        return 0;
    write32(BLKSIZECNT, (1u << 16) | 512);
    if (!command(0x18220000, high_capacity ? lba : lba * 512) || !finish(0x10))
        return 0;
    for (int i = 0; i < 128; i++)
        write32(DATA, (uint32_t)sector[i * 4] | ((uint32_t)sector[i * 4 + 1] << 8)
                      | ((uint32_t)sector[i * 4 + 2] << 16) | ((uint32_t)sector[i * 4 + 3] << 24));
    return finish(2);
}
