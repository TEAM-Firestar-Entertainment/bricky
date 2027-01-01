#ifndef DISK_H
#define DISK_H

#include <stdint.h>

#define DISK_SECTOR 512
#define DISK_CHUNK 8

void disk_init(void);
int disk_count(void);
const char *disk_name(int disk);
uint64_t disk_sectors(int disk);
int disk_read(int disk, uint64_t lba, void *data, int count);
int disk_write(int disk, uint64_t lba, const void *data, int count);
int disk_flush(int disk);

#endif
