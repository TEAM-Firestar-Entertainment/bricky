#ifndef HAL_H
#define HAL_H

#include <stddef.h>
#include <stdint.h>

enum {
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_A, KEY_B, KEY_START, KEY_BACK, KEY_PAUSE, KEY_VOLUME_DOWN, KEY_VOLUME_UP, KEY_FAVORITE, KEY_NONE
};

typedef struct {
    int key;
    int down;
    char text;
} HalEvent;

typedef struct {
    const void *data;
    size_t size;
    const char *name;
} HalBlob;

int hal_width(void);
int hal_height(void);
void hal_pixel_run(int x, int y, int length, uint32_t rgb);
int hal_pages(void);
void hal_draw_page(int page);
void hal_show_page(int page);
int hal_poll(HalEvent *event);
uint64_t hal_micros(void);
void hal_tone(uint32_t freq);
void hal_volume(int level);
void hal_idle(void);
void *hal_alloc(size_t size);
size_t hal_file_read(const char *name, void *buffer, size_t capacity);
int hal_file_write(const char *name, const void *data, size_t size);

int hal_disk_count(void);
const char *hal_disk_name(int disk);
uint64_t hal_disk_sectors(int disk);
int hal_disk_read(int disk, uint64_t lba, void *data, int count);
int hal_disk_write(int disk, uint64_t lba, const void *data, int count);
int hal_disk_flush(int disk);
const uint8_t *hal_install_image(size_t *size);
void core_main(const HalBlob *blobs, int count);

#endif
