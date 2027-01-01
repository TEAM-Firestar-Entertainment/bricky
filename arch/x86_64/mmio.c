#include "mmio.h"

#define POOL 16
#define PRESENT 3
#define HUGE 0x80
#define UNCACHED 0x18

static uint64_t pool[POOL][512] __attribute__((aligned(4096)));
static int used;

static uint64_t *child(uint64_t *table, int index)
{
    if (!(table[index] & 1)) {
        if (used >= POOL)
            return 0;
        table[index] = (uint64_t)(uintptr_t)pool[used++] | PRESENT;
    }
    return (uint64_t *)(uintptr_t)(table[index] & 0x000ffffffffff000ull);
}

int mmio_map(uint64_t address, uint64_t size, int uncached)
{
    uint64_t cr3, at, *pml4;

    if (address + size <= 0x100000000ull)
        return 1;
    if (address + size > (1ull << 48))
        return 0;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    pml4 = (uint64_t *)(uintptr_t)(cr3 & ~0xfffull);
    for (at = address & ~0x1fffffull; at < address + size; at += 0x200000) {
        uint64_t *pdpt = child(pml4, (int)((at >> 39) & 511)), *pd;

        if (!pdpt || !(pd = child(pdpt, (int)((at >> 30) & 511))))
            return 0;
        pd[(at >> 21) & 511] = at | HUGE | PRESENT | (uncached ? UNCACHED : 0);
    }
    __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
    return 1;
}
