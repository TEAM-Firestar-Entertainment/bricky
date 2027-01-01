#ifndef BRICKY_GFX_GUARD
#define BRICKY_GFX_GUARD

#include <stdint.h>

#define GFX_W 320
#define GFX_H 240
#define BOARD_W 10
#define BOARD_H 20
#define CELL 11
#define BOARD_X 40
#define BOARD_Y 10

enum { C_BG, C_GHOST, C_WHITE, C_RED, C_ORANGE, C_YELLOW, C_GREEN, C_CYAN, C_BLUE, C_PURPLE, C_GRAY, C_DIM };

void gfx_init(void);
void gfx_present(void);
void gfx_clear(uint8_t color);
void gfx_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);
void gfx_cell(int32_t x, int32_t y, uint8_t color);
void gfx_board(void);
void gfx_sprite(int32_t x, int32_t y, const uint8_t *pixels);
void gfx_text(int32_t x, int32_t y, const char *text, uint8_t color, int scale);
void gfx_number(int32_t x, int32_t y, int32_t value, uint8_t color);
void gfx_save(void);
void gfx_restore(void);

#endif
