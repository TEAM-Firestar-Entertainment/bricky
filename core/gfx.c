#include "gfx.h"
#include "hal.h"

static const uint32_t palette[16] = {
    0x0d1020, 0x1c2138, 0xf4f4f0, 0xe8475f, 0xf29b38, 0xf6d743, 0x5ccb5f, 0x3fd0d4,
    0x4a7ef0, 0xb065e0, 0x8a90a8, 0x565d7c, 0x000000, 0xffffff, 0x2a3150, 0x7a4b2a
};

static const uint8_t font[59][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5f,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7f,0x14,0x7f,0x14}, {0x24,0x2a,0x7f,0x2a,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1c,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1c,0x00}, {0x14,0x08,0x3e,0x08,0x14}, {0x08,0x08,0x3e,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02}, {0x3e,0x51,0x49,0x45,0x3e}, {0x00,0x42,0x7f,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31}, {0x18,0x14,0x12,0x7f,0x10},
    {0x27,0x45,0x45,0x45,0x39}, {0x3c,0x4a,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1e}, {0x00,0x36,0x36,0x00,0x00},
    {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3e},
    {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36}, {0x3e,0x41,0x41,0x41,0x22},
    {0x7f,0x41,0x41,0x22,0x1c}, {0x7f,0x49,0x49,0x49,0x41}, {0x7f,0x09,0x09,0x09,0x01},
    {0x3e,0x41,0x49,0x49,0x7a}, {0x7f,0x08,0x08,0x08,0x7f}, {0x00,0x41,0x7f,0x41,0x00},
    {0x20,0x40,0x41,0x3f,0x01}, {0x7f,0x08,0x14,0x22,0x41}, {0x7f,0x40,0x40,0x40,0x40},
    {0x7f,0x02,0x0c,0x02,0x7f}, {0x7f,0x04,0x08,0x10,0x7f}, {0x3e,0x41,0x41,0x41,0x3e},
    {0x7f,0x09,0x09,0x09,0x06}, {0x3e,0x41,0x51,0x21,0x5e}, {0x7f,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7f,0x01,0x01}, {0x3f,0x40,0x40,0x40,0x3f},
    {0x1f,0x20,0x40,0x20,0x1f}, {0x3f,0x40,0x38,0x40,0x3f}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
};

static uint8_t canvas[GFX_H][GFX_W];
static uint8_t saved[GFX_H][GFX_W];
static uint8_t shown[2][GFX_H][GFX_W];
static int pages, front;
static int scale, origin_x, origin_y;

void gfx_init(void)
{
    int sx = hal_width() / GFX_W;
    int sy = hal_height() / GFX_H;
    scale = sx < sy ? sx : sy;
    if (scale < 1)
        scale = 1;
    origin_x = (hal_width() - GFX_W * scale) / 2;
    origin_y = (hal_height() - GFX_H * scale) / 2;
    pages = hal_pages() > 1 ? 2 : 1;
    for (int page = pages - 1; page >= 0; page--) {
        hal_draw_page(page);
        for (int y = 0; y < hal_height(); y++)
            hal_pixel_run(0, y, hal_width(), 0);
        for (int y = 0; y < GFX_H; y++)
            for (int x = 0; x < GFX_W; x++)
                shown[page][y][x] = 0xff;
    }
    front = 0;
    hal_show_page(0);
}

static int changed(void)
{
    for (int y = 0; y < GFX_H; y++)
        for (int x = 0; x < GFX_W; x++)
            if (shown[front][y][x] != canvas[y][x])
                return 1;
    return 0;
}

void gfx_present(void)
{
    int page = pages == 2 ? !front : 0;

    if (!changed())
        return;
    hal_draw_page(page);
    for (int y = 0; y < GFX_H; y++) {
        int x = 0;
        while (x < GFX_W) {
            uint8_t color = canvas[y][x];
            int end = x;
            if (shown[page][y][x] == color) {
                x++;
                continue;
            }
            while (end < GFX_W && canvas[y][end] == color && shown[page][y][end] != color) {
                shown[page][y][end] = color;
                end++;
            }
            for (int row = 0; row < scale; row++)
                hal_pixel_run(origin_x + x * scale, origin_y + y * scale + row,
                              (end - x) * scale, palette[color & 15]);
            x = end;
        }
    }
    hal_show_page(page);
    front = page;
}

static void put(int64_t x, int64_t y, uint8_t color)
{
    if (x >= 0 && x < GFX_W && y >= 0 && y < GFX_H)
        canvas[y][x] = color & 15;
}

void gfx_clear(uint8_t color)
{
    for (int y = 0; y < GFX_H; y++)
        for (int x = 0; x < GFX_W; x++)
            canvas[y][x] = color & 15;
}

void gfx_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color)
{
    int64_t x0 = x < 0 ? 0 : x;
    int64_t y0 = y < 0 ? 0 : y;
    int64_t x1 = (int64_t)x + w;
    int64_t y1 = (int64_t)y + h;
    if (x1 > GFX_W)
        x1 = GFX_W;
    if (y1 > GFX_H)
        y1 = GFX_H;
    for (int64_t j = y0; j < y1; j++)
        for (int64_t i = x0; i < x1; i++)
            put(i, j, color);
}

static void brick(int x, int y, uint8_t color)
{
    gfx_rect(x, y, CELL - 1, CELL - 1, color);
    gfx_rect(x + 1, y + 1, CELL - 3, CELL - 3, C_BG);
    gfx_rect(x + 3, y + 3, CELL - 7, CELL - 7, color);
}

void gfx_cell(int32_t x, int32_t y, uint8_t color)
{
    if (x >= 0 && x < BOARD_W && y >= 0 && y < BOARD_H)
        brick(BOARD_X + x * CELL, BOARD_Y + y * CELL, color);
}

void gfx_board(void)
{
    gfx_rect(BOARD_X - 4, BOARD_Y - 4, BOARD_W * CELL + 7, BOARD_H * CELL + 7, C_GRAY);
    gfx_rect(BOARD_X - 2, BOARD_Y - 2, BOARD_W * CELL + 3, BOARD_H * CELL + 3, C_BG);
    for (int y = 0; y < BOARD_H; y++)
        for (int x = 0; x < BOARD_W; x++)
            gfx_cell(x, y, C_GHOST);
}

void gfx_sprite(int32_t x, int32_t y, const uint8_t *pixels)
{
    for (int j = 0; j < 8; j++)
        for (int i = 0; i < 8; i++)
            if (pixels[j * 8 + i] != 0xff)
                put((int64_t)x + i, (int64_t)y + j, pixels[j * 8 + i]);
}

void gfx_text(int32_t x, int32_t y, const char *text, uint8_t color, int size)
{
    int64_t pen = x;
    for (; *text && pen < GFX_W; text++, pen += 6 * size) {
        int c = (unsigned char)*text;
        if (c >= 'a' && c <= 'z')
            c -= 32;
        if (c != '_' && (c < 32 || c > 90))
            c = '?';
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 7; j++)
                if (((c == '_' ? 0x40 : font[c - 32][i]) >> j) & 1)
                    for (int a = 0; a < size; a++)
                        for (int b = 0; b < size; b++)
                            put(pen + i * size + a, (int64_t)y + j * size + b, color);
    }
}

void gfx_number(int32_t x, int32_t y, int32_t value, uint8_t color)
{
    char buf[12];
    int i = 11;
    uint32_t v = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    buf[i] = 0;
    do {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    if (value < 0)
        buf[--i] = '-';
    gfx_text(x, y, buf + i, color, 1);
}

void gfx_save(void)
{
    for (int y = 0; y < GFX_H; y++)
        for (int x = 0; x < GFX_W; x++)
            saved[y][x] = canvas[y][x];
}

void gfx_restore(void)
{
    for (int y = 0; y < GFX_H; y++)
        for (int x = 0; x < GFX_W; x++)
            canvas[y][x] = saved[y][x];
}
