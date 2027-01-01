#include "arena.h"
#include "hal.h"

static uintptr_t next, limit;

void arena_init(uintptr_t start, uintptr_t end)
{
    next = start;
    limit = end;
}

void *hal_alloc(size_t size)
{
    uintptr_t at = (next + 15) & ~(uintptr_t)15;

    if (at < next || at > limit || size > limit - at)
        return 0;
    next = at + size;
    return (void *)at;
}
