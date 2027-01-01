#include "io.h"

#define TABLE 3u
#define BLOCK 1u
#define ACCESSED (1u << 10)
#define SHARED (3u << 8)
#define NO_EXECUTE (3ull << 53)
#define NORMAL (0u << 2)
#define DEVICE (1u << 2)
#define UNCACHED (2u << 2)

static uint64_t level1[512] __attribute__((aligned(4096)));
static uint64_t level2[4][512] __attribute__((aligned(4096)));

void cache_barrier(void)
{
    __asm__ volatile("dsb sy" : : : "memory");
}

void cache_flush(const void *start, size_t size)
{
    for (uintptr_t at = (uintptr_t)start & ~(uintptr_t)63; at < (uintptr_t)start + size; at += 64)
        __asm__ volatile("dc civac, %0" : : "r"(at) : "memory");
    cache_barrier();
}

static void invalidate_data_cache(void)
{
    uint64_t info;
    uint32_t line, ways, sets, shift;

    __asm__ volatile("msr csselr_el1, %0" : : "r"(0ull));
    __asm__ volatile("isb");
    __asm__ volatile("mrs %0, ccsidr_el1" : "=r"(info));
    line = (uint32_t)(info & 7) + 4;
    ways = (uint32_t)(info >> 3) & 0x3ff;
    sets = (uint32_t)(info >> 13) & 0x7fff;
    shift = ways ? (uint32_t)__builtin_clz(ways) : 0;
    for (uint32_t way = 0; way <= ways; way++)
        for (uint32_t set = 0; set <= sets; set++) {
            uint64_t value = (ways ? way << shift : 0) | (set << line);
            __asm__ volatile("dc isw, %0" : : "r"(value) : "memory");
        }
    cache_barrier();
}

void caches_enable(uint32_t framebuffer, uint32_t framebuffer_size, uint32_t ram_megabytes)
{
    uint32_t first = framebuffer >> 21;
    uint32_t last = (framebuffer + framebuffer_size - 1) >> 21;
    uint64_t control;

    for (uint32_t i = 0; i < 4; i++)
        level1[i] = (uint64_t)(uintptr_t)level2[i] | TABLE;
    for (uint32_t i = 0; i < 2048; i++) {
        uint64_t entry = ((uint64_t)i << 21) | BLOCK | ACCESSED;

        if (i >= first && i <= last)
            entry |= UNCACHED | SHARED | NO_EXECUTE;
        else if (i * 2 < ram_megabytes)
            entry |= NORMAL | SHARED;
        else
            entry |= DEVICE | NO_EXECUTE;
        level2[i / 512][i % 512] = entry;
    }

    invalidate_data_cache();
    __asm__ volatile("msr mair_el1, %0" : : "r"(0x4400ffull));
    __asm__ volatile("msr tcr_el1, %0" : : "r"(32ull | (1ull << 8) | (1ull << 10) | (3ull << 12) | (1ull << 23)));
    __asm__ volatile("msr ttbr0_el1, %0" : : "r"((uint64_t)(uintptr_t)level1));
    __asm__ volatile("tlbi vmalle1\n ic iallu\n dsb sy\n isb" : : : "memory");
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(control));
    control |= (1u << 0) | (1u << 2) | (1u << 12);
    control &= ~(1ull << 1);
    __asm__ volatile("msr sctlr_el1, %0\n isb" : : "r"(control) : "memory");
}
