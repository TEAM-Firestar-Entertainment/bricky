#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "hal.h"
#include "vm.h"

int hal_width(void) { return 640; }
int hal_height(void) { return 480; }
void hal_pixel_run(int x, int y, int length, uint32_t rgb) { (void)x; (void)y; (void)length; (void)rgb; }
int hal_pages(void) { return 2; }
void hal_draw_page(int page) { (void)page; }
void hal_show_page(int page) { (void)page; }
void hal_volume(int level)
{
    (void)level;
}

void hal_tone(uint32_t freq) { (void)freq; }

static Vm vm;
static uint32_t state = 12345;

static uint32_t roll(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static int play(const Cart *cart, int frames)
{
    int games = 0;
    vm_reset(&vm, cart, roll());
    for (int i = 0; i < frames; i++) {
        int result;
        vm.held = roll() & roll() & 63;
        vm.pressed = roll() & roll() & roll() & 63;
        result = vm_run(&vm);
        if (result == VM_OVER) {
            games++;
            vm_reset(&vm, cart, roll());
        } else if (result != VM_FRAME) {
            return -1;
        }
    }
    return games;
}

int main(int argc, char **argv)
{
    gfx_init();
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        unsigned char *blob, *copy;
        long size;
        Cart cart;
        int games, accepted = 0;

        if (!f)
            return 1;
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        rewind(f);
        blob = malloc((size_t)size);
        copy = malloc((size_t)size);
        if (!blob || !copy || fread(blob, 1, (size_t)size, f) != (size_t)size)
            return 1;
        fclose(f);
        if (!cart_open(&cart, blob, (size_t)size))
            return 1;
        games = play(&cart, 20000);
        if (games < 0) {
            printf("%s: FAULT\n", argv[a]);
            return 1;
        }
        for (int i = 0; i < 1000; i++) {
            memcpy(copy, blob, (size_t)size);
            for (int k = 0; k < 8; k++)
                copy[roll() % (uint32_t)size] = (unsigned char)roll();
            if (!cart_open(&cart, copy, (size_t)size))
                continue;
            accepted++;
            vm_reset(&vm, &cart, roll());
            for (int frame = 0; frame < 3; frame++) {
                vm.held = roll() & 63;
                vm.pressed = roll() & 63;
                if (vm_run(&vm) != VM_FRAME)
                    break;
            }
        }
        printf("%s: %ld bytes, %d games finished, %d damaged copies ran safely\n",
               argv[a], size, games, accepted);
        free(blob);
        free(copy);
    }
    return 0;
}
