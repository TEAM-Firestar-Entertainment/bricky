#define _DEFAULT_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "brick.h"

#ifdef __MINGW32__
int _dowildcard = -1;
#endif

#define VERSION "1.4"
#define MAX_CODE 65535
#define MAX_SYMS 4096
#define MAX_TRACKS 64
#define MAX_NOTES 65535
#define MAX_SPRITES 256
#define MAX_STR 65535
#define MAX_TOK 256
#define MAX_LINE 4096
#define MAX_NAME 63
#define MAX_PACK_GAMES 0x7fffffffu

typedef struct {
    const char *name;
    int op;
    const char *args;
} Def;

static const Def defs[] = {
    {"halt", OP_HALT, ""}, {"mov", OP_MOV, "rv"}, {"add", OP_ADD, "rv"}, {"sub", OP_SUB, "rv"},
    {"mul", OP_MUL, "rv"}, {"div", OP_DIV, "rv"}, {"mod", OP_MOD, "rv"}, {"and", OP_AND, "rv"},
    {"or", OP_OR, "rv"}, {"xor", OP_XOR, "rv"}, {"shl", OP_SHL, "rv"}, {"shr", OP_SHR, "rv"},
    {"load", OP_LOAD, "rv"}, {"store", OP_STORE, "vv"}, {"jmp", OP_JMP, "l"},
    {"jeq", OP_JEQ, "vvl"}, {"jne", OP_JNE, "vvl"}, {"jlt", OP_JLT, "vvl"}, {"jge", OP_JGE, "vvl"},
    {"jgt", OP_JGT, "vvl"}, {"jle", OP_JLE, "vvl"}, {"call", OP_CALL, "l"}, {"ret", OP_RET, ""},
    {"rnd", OP_RND, "rv"}, {"key", OP_KEY, "rv"}, {"press", OP_PRESS, "rv"}, {"frame", OP_FRAME, ""},
    {"cls", OP_CLS, "v"}, {"board", OP_BOARD, ""}, {"cell", OP_CELL, "vvv"},
    {"shape", OP_SHAPE, "vvvvv"}, {"rect", OP_RECT, "vvvvv"}, {"spr", OP_SPR, "vvv"},
    {"map", OP_MAP, ""}, {"mget", OP_MGET, "rvv"}, {"text", OP_TEXT, "vvsv"},
    {"num", OP_NUM, "vvvv"}, {"beep", OP_BEEP, "vv"}, {"music", OP_MUSIC, "v"}, {"over", OP_OVER, "v"}
};

typedef struct {
    char name[32];
    int32_t value;
    int kind;
} Sym;

enum { S_CONST, S_REG, S_LABEL };

typedef struct {
    uint8_t *data;
    size_t size;
} Blob;

typedef struct {
    char name[MAX_NAME + 1];
    Blob blob;
} Entry;

static Sym syms[MAX_SYMS];
static int sym_count, reg_count, line_no, pass;
static const char *source_name;
static BrickHeader head;
static BrickInsn code[MAX_CODE];
static int32_t data[BRICK_RAM];
static BrickTrack tracks[MAX_TRACKS];
static BrickNote notes[MAX_NOTES];
static uint8_t sprites[MAX_SPRITES][BRICK_SPRITE_BYTES];
static uint8_t tilemap[64 * 64];
static char strings[MAX_STR];

static void die(const char *format, ...)
{
    va_list args;

    fputs("brickc: ", stderr);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}

static void report(const char *kind, const char *format, va_list args)
{
    if (line_no)
        fprintf(stderr, "%s:%d: %s: ", source_name, line_no, kind);
    else
        fprintf(stderr, "%s: %s: ", source_name, kind);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
}

static void fail(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    report("error", format, args);
    va_end(args);
    exit(1);
}

static void warn(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    report("warning", format, args);
    va_end(args);
}

static void *reserve(void *old, size_t size)
{
    void *p = realloc(old, size ? size : 1);

    if (!p)
        die("out of memory");
    return p;
}

static Sym *find(const char *name)
{
    for (int i = 0; i < sym_count; i++)
        if (!strcmp(syms[i].name, name))
            return &syms[i];
    return NULL;
}

static void define(const char *name, int32_t value, int kind)
{
    if (!*name || isdigit((unsigned char)name[0]) || name[0] == '-' || strchr(name, '"') || strchr(name, ':'))
        fail("'%s' is not a valid name", name);
    if (find(name))
        fail("'%s' is already defined", name);
    if (sym_count >= MAX_SYMS)
        fail("too many names");
    if (strlen(name) >= sizeof(syms[0].name))
        fail("'%s' is longer than 31 characters", name);
    strcpy(syms[sym_count].name, name);
    syms[sym_count].value = value;
    syms[sym_count].kind = kind;
    sym_count++;
}

static int32_t number(const char *text)
{
    char *end;
    long long value;
    Sym *s;

    errno = 0;
    value = strtoll(text, &end, 0);
    if (*text && !*end) {
        if (errno || value < -2147483648LL || value > 4294967295LL)
            fail("number '%s' does not fit in 32 bits", text);
        return (int32_t)(uint32_t)value;
    }
    s = find(text);
    if (!s || s->kind != S_CONST)
        fail("'%s' is not a number or constant", text);
    return s->value;
}

static int tokenize(char *line, char **tok)
{
    int n = 0;
    char *p = line;

    for (;;) {
        while (*p && (isspace((unsigned char)*p) || *p == ','))
            p++;
        if (!*p)
            return n;
        if (n >= MAX_TOK)
            fail("too many words on one line");
        tok[n++] = p;
        if (*p == '"') {
            p++;
            while (*p && *p != '"')
                p++;
            if (!*p)
                fail("unterminated string");
            p++;
        } else {
            while (*p && !isspace((unsigned char)*p) && *p != ',')
                p++;
        }
        if (*p)
            *p++ = 0;
    }
}

static uint16_t note_freq(const char *name)
{
    static const int semitone[7] = {9, 11, 0, 2, 4, 5, 7};
    static const uint32_t base[12] = {
        26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388
    };
    int i = 1, step, octave;
    uint32_t f;

    if (!strcmp(name, "-"))
        return 0;
    if (name[0] < 'A' || name[0] > 'G')
        fail("bad note '%s'", name);
    step = semitone[name[0] - 'A'];
    if (name[i] == '#') {
        step++;
        i++;
    }
    if (!isdigit((unsigned char)name[i]) || name[i + 1] || step > 11)
        fail("bad note '%s'", name);
    octave = name[i] - '0';
    f = base[step];
    for (; octave > 4; octave--)
        f *= 2;
    for (; octave < 4; octave++)
        f /= 2;
    return (uint16_t)((f + 50) / 100);
}

static int next_line(FILE *f, char *buf, size_t size)
{
    size_t length;

    if (!fgets(buf, (int)size, f))
        return 0;
    line_no++;
    length = strlen(buf);
    if (length == size - 1 && buf[length - 1] != '\n')
        fail("line is longer than %d characters", MAX_LINE - 2);
    if (line_no == 1 && length >= 3 && !memcmp(buf, "\xef\xbb\xbf", 3))
        memmove(buf, buf + 3, length - 2);
    buf[strcspn(buf, "\r\n")] = 0;
    return 1;
}

static void read_rows(FILE *f, uint8_t *out, int w, int h, uint8_t empty)
{
    char row[MAX_LINE];

    for (int y = 0; y < h; y++) {
        size_t length;

        if (!next_line(f, row, sizeof(row)))
            fail("the file ends inside a picture");
        length = strlen(row);
        while (length && isspace((unsigned char)row[length - 1]))
            row[--length] = 0;
        if ((int)length != w)
            fail("expected a row of %d characters, found %d", w, (int)length);
        for (int x = 0; x < w; x++) {
            char c = row[x];
            if (c == '.')
                out[y * w + x] = empty;
            else if (isxdigit((unsigned char)c))
                out[y * w + x] = (uint8_t)(isdigit((unsigned char)c) ? c - '0' : tolower((unsigned char)c) - 'a' + 10);
            else
                fail("bad pixel '%c'", c);
        }
    }
}

static void check_text(const char *text, size_t length)
{
    for (size_t i = 0; pass == 2 && i < length; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c < 32 || c > 'z' || (c > 'Z' && c < 'a')) {
            warn("the screen font cannot draw every character here, some show as '?'");
            return;
        }
    }
}

static uint32_t add_string(const char *quoted)
{
    size_t n = strlen(quoted);
    uint32_t at = head.str_size;

    if (n < 2 || quoted[0] != '"' || quoted[n - 1] != '"')
        fail("expected a quoted string");
    if (at + n - 1 > MAX_STR)
        fail("too much text");
    check_text(quoted + 1, n - 2);
    memcpy(strings + at, quoted + 1, n - 2);
    strings[at + n - 2] = 0;
    head.str_size += (uint32_t)(n - 1);
    return at;
}

static void instruction(const Def *def, char **tok, int n)
{
    BrickInsn *in;
    int want = (int)strlen(def->args);

    if (n - 1 != want)
        fail("'%s' takes %d arguments, found %d", def->name, want, n - 1);
    if (head.code_count >= MAX_CODE)
        fail("program is too big");
    in = &code[head.code_count++];
    if (pass == 1)
        return;
    in->op = (uint8_t)def->op;
    for (int i = 0; i < want; i++) {
        const char *t = tok[i + 1];
        Sym *s = find(t);

        if (def->args[i] == 'r') {
            if (!s || s->kind != S_REG)
                fail("'%s' is not a register", t);
            in->arg[i] = s->value;
        } else if (def->args[i] == 'l') {
            if (!s || s->kind != S_LABEL)
                fail("unknown label '%s'", t);
            in->arg[i] = s->value;
            in->imm |= (uint8_t)(1 << i);
        } else if (def->args[i] == 's') {
            in->arg[i] = (int32_t)add_string(t);
            in->imm |= (uint8_t)(1 << i);
        } else if (s && s->kind == S_REG) {
            in->arg[i] = s->value;
        } else {
            in->arg[i] = number(t);
            in->imm |= (uint8_t)(1 << i);
        }
    }
}

static void set_title(char **tok, int n)
{
    char title[64] = "";
    size_t used = 0;

    for (int i = 1; i < n; i++) {
        size_t length = strlen(tok[i]);

        if (used + length + (i > 1) >= sizeof(head.title))
            fail("the title is longer than 15 characters");
        if (i > 1)
            title[used++] = ' ';
        memcpy(title + used, tok[i], length);
        used += length;
    }
    check_text(title, used);
    memset(head.title, 0, sizeof(head.title));
    memcpy(head.title, title, used);
}

static void add_track(char **tok, int n)
{
    if (head.track_count >= MAX_TRACKS)
        fail("more than %d tracks", MAX_TRACKS);
    tracks[head.track_count].first = (uint16_t)head.note_count;
    tracks[head.track_count].count = (uint16_t)(n - 1);
    for (int i = 1; i < n; i++) {
        char *colon = strchr(tok[i], ':');
        int32_t ms;

        if (!colon)
            fail("note '%s' needs a length, like C4:200", tok[i]);
        if (head.note_count >= MAX_NOTES)
            fail("too many notes");
        *colon = 0;
        ms = number(colon + 1);
        if (ms < 1 || ms > 65535)
            fail("note length must be 1 to 65535 milliseconds");
        notes[head.note_count].freq = note_freq(tok[i]);
        notes[head.note_count].ms = (uint16_t)ms;
        head.note_count++;
    }
    head.track_count++;
}

static void assemble(FILE *f)
{
    char line[MAX_LINE];
    char *tok[MAX_TOK];

    while (next_line(f, line, sizeof(line))) {
        int n = tokenize(line, tok);
        size_t len;

        if (!n)
            continue;
        len = strlen(tok[0]);
        if (tok[0][len - 1] == ':') {
            tok[0][len - 1] = 0;
            if (n != 1)
                fail("a label goes on its own line");
            if (pass == 1)
                define(tok[0], (int32_t)head.code_count, S_LABEL);
        } else if (!strcmp(tok[0], "title")) {
            if (n < 2)
                fail("'title' needs a name");
            set_title(tok, n);
        } else if (!strcmp(tok[0], "const")) {
            if (n != 3)
                fail("write 'const NAME value'");
            if (pass == 1)
                define(tok[1], number(tok[2]), S_CONST);
        } else if (!strcmp(tok[0], "reg")) {
            for (int i = 1; pass == 1 && i < n; i++) {
                if (reg_count >= BRICK_REGS)
                    fail("more than %d registers", BRICK_REGS);
                define(tok[i], reg_count++, S_REG);
            }
        } else if (!strcmp(tok[0], "data")) {
            int64_t at;

            if (n < 3)
                fail("write 'data address value ...'");
            at = number(tok[1]);
            for (int i = 2; i < n; i++, at++) {
                if (at < 0 || at >= BRICK_RAM)
                    fail("data goes past RAM address %d", BRICK_RAM - 1);
                data[at] = number(tok[i]);
                if ((uint32_t)at + 1 > head.data_count)
                    head.data_count = (uint32_t)at + 1;
            }
        } else if (!strcmp(tok[0], "track")) {
            add_track(tok, n);
        } else if (!strcmp(tok[0], "sprite")) {
            if (n != 2)
                fail("write 'sprite NAME' and then 8 rows");
            if (head.sprite_count >= MAX_SPRITES)
                fail("more than %d sprites", MAX_SPRITES);
            if (pass == 1)
                define(tok[1], (int32_t)head.sprite_count, S_CONST);
            read_rows(f, sprites[head.sprite_count++], 8, 8, 0xff);
        } else if (!strcmp(tok[0], "tilemap")) {
            int32_t w, h;

            if (n != 3)
                fail("write 'tilemap width height' and then the rows");
            if (head.map_w)
                fail("only one tilemap is allowed");
            w = number(tok[1]);
            h = number(tok[2]);
            if (w < 1 || w > 64 || h < 1 || h > 64)
                fail("tilemap size must be 1 to 64");
            head.map_w = (uint32_t)w;
            head.map_h = (uint32_t)h;
            read_rows(f, tilemap, w, h, 0);
        } else {
            const Def *def = NULL;

            for (size_t i = 0; i < sizeof(defs) / sizeof(defs[0]); i++)
                if (!strcmp(defs[i].name, tok[0]))
                    def = &defs[i];
            if (!def)
                fail("unknown instruction '%s'", tok[0]);
            instruction(def, tok, n);
        }
    }
}

static void check_program(void)
{
    int last, frames = 0;

    line_no = 0;
    if (!head.title[0])
        fail("the game needs a 'title' line");
    if (!head.code_count)
        fail("the game has no instructions");
    last = code[head.code_count - 1].op;
    if (last != OP_JMP && last != OP_RET && last != OP_HALT && last != OP_OVER)
        fail("the program can run past its last line, end it with jmp, ret, halt or over");
    for (int i = 0; i < sym_count; i++)
        if (syms[i].kind == S_LABEL && (uint32_t)syms[i].value >= head.code_count)
            fail("label '%s' has no instruction after it", syms[i].name);
    for (uint32_t i = 0; i < head.code_count; i++)
        frames += code[i].op == OP_FRAME;
    if (!frames)
        warn("there is no 'frame', the game will not run at a steady speed");
}

static void append(Blob *out, const void *from, size_t size)
{
    if (!size)
        return;
    out->data = reserve(out->data, out->size + size);
    memcpy(out->data + out->size, from, size);
    out->size += size;
}

static Blob compile(const char *path)
{
    Blob out = {NULL, 0};
    FILE *in = fopen(path, "r");

    if (!in)
        die("cannot open %s: %s", path, strerror(errno));
    source_name = path;
    sym_count = reg_count = 0;
    memset(code, 0, sizeof(code));
    memset(data, 0, sizeof(data));
    memset(sprites, 0, sizeof(sprites));
    memset(tilemap, 0, sizeof(tilemap));
    for (pass = 1; pass <= 2; pass++) {
        rewind(in);
        line_no = 0;
        memset(&head, 0, sizeof(head));
        assemble(in);
    }
    if (ferror(in))
        die("cannot read %s", path);
    fclose(in);
    check_program();

    memcpy(head.magic, "BRCK", 4);
    head.version = BRICK_VERSION;
    append(&out, &head, sizeof(head));
    append(&out, code, sizeof(code[0]) * head.code_count);
    append(&out, data, sizeof(data[0]) * head.data_count);
    append(&out, tracks, sizeof(tracks[0]) * head.track_count);
    append(&out, notes, sizeof(notes[0]) * head.note_count);
    append(&out, sprites, (size_t)BRICK_SPRITE_BYTES * head.sprite_count);
    append(&out, tilemap, (size_t)head.map_w * head.map_h);
    append(&out, strings, head.str_size);
    return out;
}

static int ends_with(const char *path, const char *suffix)
{
    size_t n = strlen(path), m = strlen(suffix);

    if (n < m)
        return 0;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)path[n - m + i]) != suffix[i])
            return 0;
    return 1;
}

static const char *base_name(const char *path)
{
    const char *base = path;

    for (; *path; path++)
        if (*path == '/' || *path == '\\')
            base = path + 1;
    return base;
}

static char *with_extension(const char *path, const char *extension)
{
    const char *base = base_name(path), *dot = strrchr(base, '.');
    size_t keep = dot && dot != base ? (size_t)(dot - path) : strlen(path);
    char *out = reserve(NULL, keep + strlen(extension) + 1);

    memcpy(out, path, keep);
    strcpy(out + keep, extension);
    return out;
}

static void save(const char *path, const void *bytes, size_t size)
{
    FILE *out = fopen(path, "wb");

    if (!out)
        die("cannot write %s: %s", path, strerror(errno));
    if (fwrite(bytes, 1, size, out) != size || fclose(out))
        die("cannot write %s", path);
}

static Blob load(const char *path)
{
    Blob out = {NULL, 0};
    uint8_t chunk[65536];
    size_t got;
    FILE *in = fopen(path, "rb");

    if (!in)
        die("cannot open %s: %s", path, strerror(errno));
    while ((got = fread(chunk, 1, sizeof(chunk), in)) > 0)
        append(&out, chunk, got);
    if (ferror(in))
        die("cannot read %s", path);
    fclose(in);
    return out;
}

static int read_header(const uint8_t *bytes, size_t size, BrickHeader *h)
{
    uint64_t need = sizeof(*h);

    if (size < sizeof(*h))
        return 0;
    memcpy(h, bytes, sizeof(*h));
    if (memcmp(h->magic, "BRCK", 4) || h->version != BRICK_VERSION || h->title[15])
        return 0;
    if (!h->code_count || h->code_count > MAX_CODE || h->data_count > BRICK_RAM || h->track_count > MAX_TRACKS
        || h->note_count > MAX_NOTES || h->sprite_count > MAX_SPRITES || h->map_w > 64 || h->map_h > 64
        || h->str_size > MAX_STR)
        return 0;
    need += (uint64_t)h->code_count * sizeof(BrickInsn) + (uint64_t)h->data_count * sizeof(int32_t);
    need += (uint64_t)h->track_count * sizeof(BrickTrack) + (uint64_t)h->note_count * sizeof(BrickNote);
    need += (uint64_t)h->sprite_count * BRICK_SPRITE_BYTES + (uint64_t)h->map_w * h->map_h + h->str_size;
    return need == size;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write32(FILE *out, uint32_t value)
{
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};

    fwrite(bytes, 1, 4, out);
}

static void write_padded(FILE *out, const void *bytes, size_t size)
{
    static const uint8_t zero[4];

    fwrite(bytes, 1, size, out);
    fwrite(zero, 1, (4 - size % 4) % 4, out);
}

static size_t padded(size_t size)
{
    return (size + 3) & ~(size_t)3;
}

static int compare_names(const void *a, const void *b)
{
    const char *x = ((const Entry *)a)->name, *y = ((const Entry *)b)->name;

    while (*x && tolower((unsigned char)*x) == tolower((unsigned char)*y)) {
        x++;
        y++;
    }
    return tolower((unsigned char)*x) - tolower((unsigned char)*y);
}

typedef struct {
    Entry *items;
    size_t count, room;
} List;

static void add_entry(List *list, const char *name, Blob blob)
{
    Entry *e;

    if (strlen(name) > MAX_NAME)
        die("the file name %s is longer than %d characters", name, MAX_NAME);
    if (list->count >= MAX_PACK_GAMES)
        die("too many games for one pack");
    if (list->count == list->room) {
        list->room = list->room ? list->room * 2 : 64;
        list->items = reserve(list->items, list->room * sizeof(*list->items));
    }
    e = &list->items[list->count++];
    strcpy(e->name, name);
    e->blob = blob;
}

static int unpack(const Blob *file, List *list)
{
    size_t at = 12;
    uint32_t count;

    if (file->size < 12 || memcmp(file->data, "BRPK", 4) || get32(file->data + 4) != 1)
        return 0;
    count = get32(file->data + 8);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t size, length;
        const char *name;
        Blob blob = {NULL, 0};

        if (file->size - at < 8)
            return 0;
        size = get32(file->data + at);
        length = get32(file->data + at + 4);
        at += 8;
        if (!length || length > MAX_NAME + 1 || padded(length) > file->size - at)
            return 0;
        name = (const char *)file->data + at;
        if (name[length - 1])
            return 0;
        at += padded(length);
        if (size > file->size - at || padded(size) > file->size - at)
            return 0;
        append(&blob, file->data + at, size);
        at += padded(size);
        add_entry(list, name, blob);
    }
    return at == file->size;
}

static void add_file(List *list, const char *path, const char *output)
{
    if (!strcmp(path, output))
        die("%s cannot be both the pack and an input", path);
    if (ends_with(path, ".brickpack")) {
        Blob file = load(path);

        if (!unpack(&file, list))
            die("%s is not a valid pack", path);
        free(file.data);
    } else {
        BrickHeader h;
        Blob blob;
        char *name = with_extension(base_name(path), ".brick");

        if (ends_with(path, ".brick")) {
            blob = load(path);
            if (!read_header(blob.data, blob.size, &h))
                die("%s is not a valid game", path);
        } else {
            blob = compile(path);
        }
        add_entry(list, name, blob);
        free(name);
    }
}

static int exists(const char *path)
{
    struct stat info;

    return !stat(path, &info);
}

static void add_folder(List *list, const char *folder, const char *output)
{
    DIR *dir = opendir(folder);
    struct dirent *entry;
    size_t before = list->count;

    if (!dir)
        die("cannot open %s: %s", folder, strerror(errno));
    while ((entry = readdir(dir)) != NULL) {
        size_t length = strlen(folder) + strlen(entry->d_name) + 2;
        char *path;
        int wanted;

        if (entry->d_name[0] == '.')
            continue;
        path = reserve(NULL, length);
        snprintf(path, length, "%s/%s", folder, entry->d_name);
        wanted = ends_with(path, ".basm");
        if (ends_with(path, ".brick")) {
            char *source = with_extension(path, ".basm");

            wanted = !exists(source);
            free(source);
        }
        if (wanted)
            add_file(list, path, output);
        free(path);
    }
    closedir(dir);
    if (list->count == before)
        die("%s has no .basm or .brick files", folder);
}

static void pack(const char *output, char **inputs, int count)
{
    List list = {NULL, 0, 0};
    FILE *out;
    long long total = 12;

    if (!ends_with(output, ".brickpack"))
        die("the pack name must end in .brickpack, and it comes before the games");
    if (count < 1)
        die("name at least one game or folder to put in the pack");
    for (int i = 0; i < count; i++) {
        struct stat info;

        if (!stat(inputs[i], &info) && S_ISDIR(info.st_mode))
            add_folder(&list, inputs[i], output);
        else
            add_file(&list, inputs[i], output);
    }
    qsort(list.items, list.count, sizeof(*list.items), compare_names);
    for (size_t i = 1; i < list.count; i++)
        if (!compare_names(&list.items[i - 1], &list.items[i]))
            die("two games are both named %s", list.items[i].name);
    for (size_t i = 0; i < list.count; i++)
        total += 8 + (long long)padded(strlen(list.items[i].name) + 1) + (long long)padded(list.items[i].blob.size);
    if (total > 0x20000000LL)
        die("the pack would be larger than 512 MB, split it into several packs");
    out = fopen(output, "wb");
    if (!out)
        die("cannot write %s: %s", output, strerror(errno));
    fwrite("BRPK", 1, 4, out);
    write32(out, 1);
    write32(out, (uint32_t)list.count);
    for (size_t i = 0; i < list.count; i++) {
        Entry *e = &list.items[i];
        size_t length = strlen(e->name) + 1;

        write32(out, (uint32_t)e->blob.size);
        write32(out, (uint32_t)length);
        write_padded(out, e->name, length);
        write_padded(out, e->blob.data, e->blob.size);
        free(e->blob.data);
    }
    if (ferror(out) || fclose(out))
        die("cannot write %s", output);
    printf("%s: %lu %s\n", output, (unsigned long)list.count, list.count == 1 ? "game" : "games");
    free(list.items);
}

static void describe(const char *name, const Blob *blob)
{
    BrickHeader h;

    if (!read_header(blob->data, blob->size, &h))
        die("%s is not a valid game", name);
    printf("%-24s %-15s %6u instructions %3u sprites %2u tracks %8lu bytes\n", name, h.title,
           (unsigned)h.code_count, (unsigned)h.sprite_count, (unsigned)h.track_count, (unsigned long)blob->size);
}

static void info(const char *path)
{
    Blob file = load(path);

    if (ends_with(path, ".brickpack")) {
        List list = {NULL, 0, 0};

        if (!unpack(&file, &list))
            die("%s is not a valid pack", path);
        for (size_t i = 0; i < list.count; i++) {
            describe(list.items[i].name, &list.items[i].blob);
            free(list.items[i].blob.data);
        }
        printf("%lu %s\n", (unsigned long)list.count, list.count == 1 ? "game" : "games");
        free(list.items);
    } else {
        describe(base_name(path), &file);
    }
    free(file.data);
}

static void build(const char *input, const char *output)
{
    Blob blob;
    char *named = NULL;

    if (!output)
        output = named = with_extension(input, ".brick");
    if (!strcmp(input, output))
        die("%s would overwrite its own source", input);
    blob = compile(input);
    save(output, blob.data, blob.size);
    free(blob.data);
    free(named);
}

static void usage(FILE *to)
{
    fputs("brickc " VERSION ", the compiler for Bricky OS games\n"
          "\n"
          "  brickc game.basm                    make game.brick\n"
          "  brickc game.basm -o other.brick     choose the output name\n"
          "  brickc one.basm two.basm            make several games\n"
          "  brickc check game.basm              look for mistakes, write nothing\n"
          "  brickc pack all.brickpack games...  put many games in one file\n"
          "  brickc pack all.brickpack folder    pack every game in a folder\n"
          "  brickc info file                    show what is in a game or pack\n"
          "  brickc --version\n", to);
}

int main(int argc, char **argv)
{
    const char *output = NULL;
    int inputs = 0;

    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    if (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
        usage(stdout);
        return 0;
    }
    if (!strcmp(argv[1], "--version")) {
        puts("brickc " VERSION);
        return 0;
    }
    if (!strcmp(argv[1], "pack")) {
        if (argc < 3)
            die("write 'brickc pack all.brickpack games...'");
        pack(argv[2], argv + 3, argc - 3);
        return 0;
    }
    if (!strcmp(argv[1], "check") || !strcmp(argv[1], "info")) {
        if (argc < 3)
            die("name at least one file");
        for (int i = 2; i < argc; i++) {
            if (argv[1][0] == 'i') {
                info(argv[i]);
            } else {
                Blob blob = compile(argv[i]);
                printf("%s: ok\n", argv[i]);
                free(blob.data);
            }
        }
        return 0;
    }
    if (argc == 3 && ends_with(argv[2], ".brick") && !ends_with(argv[1], ".brick")) {
        build(argv[1], argv[2]);
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc || output)
                die("'-o' needs one output name");
            output = argv[i];
        } else if (argv[i][0] == '-' && argv[i][1]) {
            die("unknown option %s", argv[i]);
        } else if (ends_with(argv[i], ".brick") || ends_with(argv[i], ".brickpack")) {
            die("%s is already compiled", argv[i]);
        } else {
            argv[++inputs] = argv[i];
        }
    }
    if (!inputs)
        die("name a .basm file");
    if (output && inputs != 1)
        die("'-o' works with one input only");
    for (int i = 1; i <= inputs; i++)
        build(argv[i], output);
    return 0;
}
