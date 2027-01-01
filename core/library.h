#ifndef LIBRARY_H
#define LIBRARY_H

#include "hal.h"

int library_build(const HalBlob *files, int count, HalBlob **out);

#endif
