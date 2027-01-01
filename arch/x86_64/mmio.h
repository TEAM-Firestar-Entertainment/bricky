#ifndef MMIO_H
#define MMIO_H

#include <stdint.h>

int mmio_map(uint64_t address, uint64_t size, int uncached);

#endif
