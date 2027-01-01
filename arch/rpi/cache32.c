#include "io.h"

static uint32_t page_table[4096] __attribute__((aligned(16384)));

void cache_barrier(void)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(0) : "memory");
}

void cache_flush(const void *start, size_t size)
{
    for (uintptr_t at = (uintptr_t)start; at < (uintptr_t)start + size; at += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" : : "r"(at) : "memory");
    cache_barrier();
}

static void invalidate_data_cache(void)
{
#if __ARM_ARCH >= 7
    uint32_t info, line, ways, sets, shift;

    __asm__ volatile("mcr p15, 2, %0, c0, c0, 0" : : "r"(0));
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" : : "r"(0) : "memory");
    __asm__ volatile("mrc p15, 1, %0, c0, c0, 0" : "=r"(info));
    line = (info & 7) + 4;
    ways = (info >> 3) & 0x3ff;
    sets = (info >> 13) & 0x7fff;
    shift = ways ? (uint32_t)__builtin_clz(ways) : 0;
    for (uint32_t way = 0; way <= ways; way++)
        for (uint32_t set = 0; set <= sets; set++) {
            uint32_t value = (ways ? way << shift : 0) | (set << line);
            __asm__ volatile("mcr p15, 0, %0, c7, c6, 2" : : "r"(value) : "memory");
        }
#else
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 0" : : "r"(0) : "memory");
#endif
    cache_barrier();
}

void caches_enable(uint32_t framebuffer, uint32_t framebuffer_size, uint32_t ram_megabytes)
{
    uint32_t first = framebuffer >> 20;
    uint32_t last = (framebuffer + framebuffer_size - 1) >> 20;
    uint32_t control, zero = 0;

    for (uint32_t i = 0; i < 4096; i++)
        page_table[i] = (i << 20) | (i < ram_megabytes ? 0x1c0e : 0x0c16);
    for (uint32_t i = first; i <= last; i++)
        page_table[i] = (i << 20) | 0x1c12;

    invalidate_data_cache();
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" : : "r"(zero));
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" : : "r"(zero));
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" : : "r"(zero));
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" : : "r"((uint32_t)(uintptr_t)page_table));
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(1u));
    cache_barrier();
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(control));
    control |= (1u << 0) | (1u << 2) | (1u << 11) | (1u << 12) | (1u << 23);
    control &= ~(1u << 1);
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" : : "r"(control) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" : : "r"(zero) : "memory");
}
