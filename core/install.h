#ifndef INSTALL_H
#define INSTALL_H

#include <stddef.h>
#include <stdint.h>

typedef void (*InstallProgress)(int percent);

int install_fits(int disk, size_t image_size);
int install_run(int disk, const uint8_t *image, size_t image_size, InstallProgress progress);

#endif
