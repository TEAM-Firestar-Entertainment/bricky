#ifndef FAT_H
#define FAT_H

#include <stddef.h>
#include <stdint.h>

typedef int (*FatRead)(uint32_t lba, uint8_t *sector);
typedef int (*FatWrite)(uint32_t lba, const uint8_t *sector);
typedef void *(*FatAlloc)(size_t size);
typedef void (*FatFound)(const char *name, const uint8_t *data, size_t size);

int fat_load_bricks(FatRead read, FatAlloc alloc, FatFound found);
size_t fat_read_file(FatRead read, const char *name, void *buffer, size_t capacity);
int fat_write_file(FatRead read, FatWrite write, const char *name, const void *data, size_t size);

#endif
