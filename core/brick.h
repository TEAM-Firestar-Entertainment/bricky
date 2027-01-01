#ifndef BRICK_H
#define BRICK_H

#include <stdint.h>

#define BRICK_VERSION 1
#define BRICK_REGS 64
#define BRICK_RAM 1024
#define BRICK_STACK 16
#define BRICK_BUDGET 100000
#define BRICK_SPRITE_BYTES 64

enum {
    OP_HALT, OP_MOV, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR,
    OP_LOAD, OP_STORE, OP_JMP, OP_JEQ, OP_JNE, OP_JLT, OP_JGE, OP_JGT, OP_JLE, OP_CALL, OP_RET,
    OP_RND, OP_KEY, OP_PRESS, OP_FRAME, OP_CLS, OP_BOARD, OP_CELL, OP_SHAPE, OP_RECT, OP_SPR,
    OP_MAP, OP_MGET, OP_TEXT, OP_NUM, OP_BEEP, OP_MUSIC, OP_OVER, OP_COUNT
};

typedef struct {
    uint8_t op;
    uint8_t imm;
    uint16_t pad;
    int32_t arg[5];
} BrickInsn;

typedef struct {
    char magic[4];
    uint16_t version;
    uint16_t flags;
    char title[16];
    uint32_t code_count;
    uint32_t data_count;
    uint32_t track_count;
    uint32_t note_count;
    uint32_t sprite_count;
    uint32_t map_w;
    uint32_t map_h;
    uint32_t str_size;
} BrickHeader;

typedef struct {
    uint16_t first;
    uint16_t count;
} BrickTrack;

typedef struct {
    uint16_t freq;
    uint16_t ms;
} BrickNote;

#endif
