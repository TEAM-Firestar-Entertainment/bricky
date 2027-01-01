#ifndef IO_H
#define IO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __aarch64__
extern uint32_t peripheral_base;
#define PERIPHERAL peripheral_base
#endif

#define IS_PI4 (PERIPHERAL == 0xfe000000u)

#define GPIO_BASE (PERIPHERAL + 0x200000u)
#define TIMER_LOW (PERIPHERAL + 0x3004u)
#define MAILBOX (PERIPHERAL + 0xb880u)
#define UART (PERIPHERAL + 0x201000u)

static inline void write32(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static inline uint32_t read32(uint32_t address)
{
    return *(volatile uint32_t *)(uintptr_t)address;
}

static inline void delay_us(uint32_t us)
{
    uint32_t start = read32(TIMER_LOW);
    while (read32(TIMER_LOW) - start < us)
        ;
}

void cache_flush(const void *start, size_t size);
void cache_barrier(void);
void caches_enable(uint32_t framebuffer, uint32_t framebuffer_size, uint32_t ram_megabytes);
void gpio_function(int pin, int function);
uint32_t mailbox_clock(uint32_t id);
int sd_init(uint32_t base_clock);
int sd_read(uint32_t lba, uint8_t *sector);
int sd_write(uint32_t lba, const uint8_t *sector);

#endif
