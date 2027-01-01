#ifndef VM_H
#define VM_H

#include <stddef.h>
#include "brick.h"

typedef struct {
    const BrickHeader *head;
    const BrickInsn *code;
    const int32_t *data;
    const BrickTrack *tracks;
    const BrickNote *notes;
    const uint8_t *sprites;
    const uint8_t *map;
    const char *strings;
} Cart;

typedef struct {
    Cart cart;
    int32_t reg[BRICK_REGS];
    int32_t ram[BRICK_RAM];
    uint32_t stack[BRICK_STACK];
    uint32_t sp;
    uint32_t pc;
    uint32_t seed;
    uint32_t held;
    uint32_t pressed;
    int32_t score;
} Vm;

enum { VM_FRAME, VM_OVER, VM_QUIT, VM_FAULT };

int cart_open(Cart *cart, const void *blob, size_t size);
void vm_reset(Vm *vm, const Cart *cart, uint32_t seed);
int vm_run(Vm *vm);

#endif
