#ifndef ATA_H
#define ATA_H

#include <stdint.h>

int ata_select(int drive);
uint64_t ata_sectors(void);
const char *ata_model(void);
int ata_read(uint32_t lba, uint8_t *sector);
int ata_write(uint32_t lba, const uint8_t *sector);
int ata_flush(void);

#endif
