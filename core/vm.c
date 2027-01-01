#include "vm.h"
#include "gfx.h"
#include "sound.h"

int cart_open(Cart *cart, const void *blob, size_t size)
{
    const uint8_t *p = blob;
    const BrickHeader *h = blob;
    uint64_t need;

    if (size < sizeof(*h) || ((uintptr_t)blob & 3))
        return 0;
    if (h->magic[0] != 'B' || h->magic[1] != 'R' || h->magic[2] != 'C' || h->magic[3] != 'K')
        return 0;
    if (h->version != BRICK_VERSION || h->title[15] != 0)
        return 0;
    if (h->code_count == 0 || h->code_count > 65535 || h->data_count > BRICK_RAM)
        return 0;
    if (h->track_count > 64 || h->note_count > 65535 || h->sprite_count > 256)
        return 0;
    if (h->map_w > 64 || h->map_h > 64 || h->str_size > 65535)
        return 0;

    need = sizeof(*h);
    need += (uint64_t)h->code_count * sizeof(BrickInsn);
    need += (uint64_t)h->data_count * sizeof(int32_t);
    need += (uint64_t)h->track_count * sizeof(BrickTrack);
    need += (uint64_t)h->note_count * sizeof(BrickNote);
    need += (uint64_t)h->sprite_count * BRICK_SPRITE_BYTES;
    need += (uint64_t)h->map_w * h->map_h;
    need += h->str_size;
    if (need != size)
        return 0;

    cart->head = h;
    p += sizeof(*h);
    cart->code = (const BrickInsn *)p;
    p += h->code_count * sizeof(BrickInsn);
    cart->data = (const int32_t *)p;
    p += h->data_count * sizeof(int32_t);
    cart->tracks = (const BrickTrack *)p;
    p += h->track_count * sizeof(BrickTrack);
    cart->notes = (const BrickNote *)p;
    p += h->note_count * sizeof(BrickNote);
    cart->sprites = p;
    p += h->sprite_count * BRICK_SPRITE_BYTES;
    cart->map = p;
    p += h->map_w * h->map_h;
    cart->strings = (const char *)p;

    if (h->str_size && cart->strings[h->str_size - 1] != 0)
        return 0;
    for (uint32_t i = 0; i < h->track_count; i++)
        if ((uint32_t)cart->tracks[i].first + cart->tracks[i].count > h->note_count)
            return 0;
    return 1;
}

void vm_reset(Vm *vm, const Cart *cart, uint32_t seed)
{
    vm->cart = *cart;
    for (int i = 0; i < BRICK_REGS; i++)
        vm->reg[i] = 0;
    for (uint32_t i = 0; i < BRICK_RAM; i++)
        vm->ram[i] = i < cart->head->data_count ? cart->data[i] : 0;
    vm->sp = 0;
    vm->pc = 0;
    vm->seed = seed ? seed : 1;
    vm->held = 0;
    vm->pressed = 0;
    vm->score = 0;
}

static uint32_t next_random(Vm *vm)
{
    uint32_t x = vm->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    vm->seed = x;
    return x;
}

int vm_run(Vm *vm)
{
    const BrickHeader *h = vm->cart.head;

    for (int budget = 0; budget < BRICK_BUDGET; budget++) {
        const BrickInsn *in;
        int32_t v[5];
        int32_t *dst;

        if (vm->pc >= h->code_count)
            return VM_FAULT;
        in = &vm->cart.code[vm->pc++];
        for (int i = 0; i < 5; i++)
            v[i] = (in->imm >> i) & 1 ? in->arg[i] : vm->reg[(uint32_t)in->arg[i] % BRICK_REGS];
        dst = &vm->reg[(uint32_t)in->arg[0] % BRICK_REGS];

        switch (in->op) {
        case OP_HALT:
            return VM_QUIT;
        case OP_MOV:
            *dst = v[1];
            break;
        case OP_ADD:
            *dst = (int32_t)((uint32_t)*dst + (uint32_t)v[1]);
            break;
        case OP_SUB:
            *dst = (int32_t)((uint32_t)*dst - (uint32_t)v[1]);
            break;
        case OP_MUL:
            *dst = (int32_t)((uint32_t)*dst * (uint32_t)v[1]);
            break;
        case OP_DIV:
            if (v[1] == 0)
                *dst = 0;
            else if (v[1] == -1)
                *dst = (int32_t)(0u - (uint32_t)*dst);
            else
                *dst /= v[1];
            break;
        case OP_MOD:
            *dst = (v[1] == 0 || v[1] == -1) ? 0 : *dst % v[1];
            break;
        case OP_AND:
            *dst &= v[1];
            break;
        case OP_OR:
            *dst |= v[1];
            break;
        case OP_XOR:
            *dst ^= v[1];
            break;
        case OP_SHL:
            *dst = (int32_t)((uint32_t)*dst << (v[1] & 31));
            break;
        case OP_SHR:
            *dst = (int32_t)((uint32_t)*dst >> (v[1] & 31));
            break;
        case OP_LOAD:
            *dst = vm->ram[(uint32_t)v[1] % BRICK_RAM];
            break;
        case OP_STORE:
            vm->ram[(uint32_t)v[0] % BRICK_RAM] = v[1];
            break;
        case OP_JMP:
            vm->pc = (uint32_t)v[0];
            break;
        case OP_JEQ:
            if (v[0] == v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_JNE:
            if (v[0] != v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_JLT:
            if (v[0] < v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_JGE:
            if (v[0] >= v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_JGT:
            if (v[0] > v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_JLE:
            if (v[0] <= v[1])
                vm->pc = (uint32_t)v[2];
            break;
        case OP_CALL:
            if (vm->sp >= BRICK_STACK)
                return VM_FAULT;
            vm->stack[vm->sp++] = vm->pc;
            vm->pc = (uint32_t)v[0];
            break;
        case OP_RET:
            if (vm->sp == 0)
                return VM_FAULT;
            vm->pc = vm->stack[--vm->sp];
            break;
        case OP_RND:
            *dst = v[1] > 0 ? (int32_t)(next_random(vm) % (uint32_t)v[1]) : 0;
            break;
        case OP_KEY:
            *dst = (vm->held >> (v[1] & 31)) & 1;
            break;
        case OP_PRESS:
            *dst = (vm->pressed >> (v[1] & 31)) & 1;
            break;
        case OP_FRAME:
            return VM_FRAME;
        case OP_CLS:
            gfx_clear((uint8_t)v[0]);
            break;
        case OP_BOARD:
            gfx_board();
            break;
        case OP_CELL:
            gfx_cell(v[0], v[1], (uint8_t)v[2]);
            break;
        case OP_SHAPE: {
            int32_t w = v[3];
            if (w < 1 || w > 8)
                break;
            for (int i = 0; i < 32; i++)
                if (((uint32_t)v[2] >> i) & 1)
                    gfx_cell((int32_t)((uint32_t)v[0] + (uint32_t)(i % w)),
                             (int32_t)((uint32_t)v[1] + (uint32_t)(i / w)), (uint8_t)v[4]);
            break;
        }
        case OP_RECT:
            gfx_rect(v[0], v[1], v[2], v[3], (uint8_t)v[4]);
            break;
        case OP_SPR:
            if ((uint32_t)v[2] < h->sprite_count)
                gfx_sprite(v[0], v[1], vm->cart.sprites + (uint32_t)v[2] * BRICK_SPRITE_BYTES);
            break;
        case OP_MAP:
            for (uint32_t y = 0; y < h->map_h; y++)
                for (uint32_t x = 0; x < h->map_w; x++)
                    if (vm->cart.map[y * h->map_w + x])
                        gfx_cell((int32_t)x, (int32_t)y, vm->cart.map[y * h->map_w + x]);
            break;
        case OP_MGET:
            if ((uint32_t)v[1] < h->map_w && (uint32_t)v[2] < h->map_h)
                *dst = vm->cart.map[(uint32_t)v[2] * h->map_w + (uint32_t)v[1]];
            else
                *dst = 0;
            break;
        case OP_TEXT:
            if ((uint32_t)v[2] < h->str_size)
                gfx_text(v[0], v[1], vm->cart.strings + (uint32_t)v[2], (uint8_t)v[3], 1);
            break;
        case OP_NUM:
            gfx_number(v[0], v[1], v[2], (uint8_t)v[3]);
            break;
        case OP_BEEP:
            sound_beep((uint32_t)v[0], (uint32_t)v[1]);
            break;
        case OP_MUSIC:
            if ((uint32_t)v[0] < h->track_count)
                sound_music(vm->cart.notes + vm->cart.tracks[v[0]].first, vm->cart.tracks[v[0]].count);
            else
                sound_music(0, 0);
            break;
        case OP_OVER:
            vm->score = v[0];
            return VM_OVER;
        default:
            return VM_FAULT;
        }
    }
    return VM_FRAME;
}
