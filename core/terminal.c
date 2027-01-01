#include "account.h"
#include "favorites.h"
#include "gfx.h"
#include "terminal.h"

#define COLUMNS 50
#define ROWS 19
#define INPUT_LIMIT 47
#define HISTORY 8
#define PAGE 16

static const Cart *carts;
static const char **files;
static int count;
static char screen[ROWS][COLUMNS + 1];
static uint8_t colors[ROWS];
static int used;
static char input[INPUT_LIMIT + 1];
static int length;
static char history[HISTORY][INPUT_LIMIT + 1];
static int stored, recall;
static int list_at, list_all, listing;
static char list_word[INPUT_LIMIT + 1];

static char fold(char c)
{
    if (c >= 'a' && c <= 'z')
        return (char)(c - 32);
    return c == '_' ? '-' : c;
}

static int starts(const char *text, const char *word)
{
    while (*word)
        if (fold(*text++) != fold(*word++))
            return 0;
    return 1;
}

static int same(const char *a, const char *b)
{
    while (*a && fold(*a) == fold(*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

static int contains(const char *text, const char *word)
{
    for (; *text; text++)
        if (starts(text, word))
            return 1;
    return !*word;
}

static int length_of(const char *text)
{
    int i = 0;

    while (text[i])
        i++;
    return i;
}

static void copy(char *to, const char *from, int limit)
{
    int i = 0;

    while (i < limit && from[i]) {
        to[i] = from[i];
        i++;
    }
    to[i] = 0;
}

int terminal_hidden(const char *file)
{
    return starts(file, "SECRET-");
}

static void print(const char *text, uint8_t color)
{
    if (used == ROWS) {
        for (int i = 1; i < ROWS; i++) {
            copy(screen[i - 1], screen[i], COLUMNS);
            colors[i - 1] = colors[i];
        }
        used--;
    }
    copy(screen[used], text, COLUMNS);
    colors[used++] = color;
}

static int append(char *line, int at, const char *text)
{
    while (*text && at < COLUMNS)
        line[at++] = *text++;
    line[at] = 0;
    return at;
}

static int append_number(char *line, int at, uint32_t value)
{
    char digits[11];
    int i = 10;

    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    return append(line, at, digits + i);
}

static void fact(const char *label, uint32_t value)
{
    char line[COLUMNS + 1];

    append_number(line, append(line, 0, label), value);
    print(line, C_WHITE);
}

static void more(void)
{
    int shown = 0;
    char line[COLUMNS + 1];

    for (; list_at < count; list_at++) {
        int at;

        if ((!list_all && terminal_hidden(files[list_at])) || !contains(files[list_at], list_word))
            continue;
        if (shown == PAGE) {
            print("TYPE MORE FOR THE NEXT PAGE", C_DIM);
            return;
        }
        at = append(line, 0, files[list_at]);
        if (favorites_has(files[list_at]))
            append(line, at, " *");
        print(line, terminal_hidden(files[list_at]) ? C_PURPLE : C_WHITE);
        shown++;
        listing++;
    }
    if (!listing)
        print("NOTHING FOUND", C_RED);
    else {
        append(line, append_number(line, 0, (uint32_t)listing), listing == 1 ? " FILE" : " FILES");
        print(line, C_DIM);
    }
    list_at = count;
}

static int find(const char *name)
{
    int found = -1, matches = 0;

    for (int i = 0; i < count; i++) {
        const char *file = files[i];

        if (same(file, name) || (starts(file, name) && same(file + length_of(name), ".BRICK")))
            return i;
    }
    for (int i = 0; i < count; i++)
        if (same(carts[i].head->title, name))
            return i;
    for (int i = 0; i < count; i++)
        if (!terminal_hidden(files[i]) && contains(files[i], name)) {
            found = i;
            matches++;
        }
    if (matches == 1)
        return found;
    print(matches ? "SEVERAL MATCHES. USE THE FULL NAME" : "NO SUCH FILE", C_RED);
    return -1;
}

static void help(void)
{
    print("LS [WORD]      LIST GAMES", C_WHITE);
    print("LS -A [WORD]   LIST EVERYTHING", C_WHITE);
    print("MORE           NEXT PAGE OF THE LIST", C_WHITE);
    print("RUN NAME       START AN APP", C_WHITE);
    print("INFO NAME      DETAILS OF AN APP", C_WHITE);
    print("FAV NAME       ADD OR REMOVE A FAVORITE", C_WHITE);
    print("WHOAMI  VER    WHO AND WHAT", C_WHITE);
    print("CLEAR          EMPTY THE SCREEN", C_WHITE);
    print("EXIT           BACK TO THE HOME SCREEN", C_WHITE);
}

static void info(int i)
{
    char line[COLUMNS + 1];

    append(line, append(line, 0, "TITLE    "), carts[i].head->title);
    print(line, C_YELLOW);
    fact("CODE     ", carts[i].head->code_count);
    fact("SPRITES  ", carts[i].head->sprite_count);
    fact("TRACKS   ", carts[i].head->track_count);
}

static int command(const char *verb, const char *rest, int *cart)
{
    static const char *const favorite[] = {
        "FAVORITES SAVED", "CANNOT WRITE THIS DISK", "NO FAVORITES.TXT", "FAVORITES.TXT IS FULL"
    };
    int i;

    if (same(verb, "HELP")) {
        help();
    } else if (same(verb, "LS") || same(verb, "DIR")) {
        list_all = starts(rest, "-A") && (!rest[2] || rest[2] == ' ');
        if (list_all)
            for (rest += 2; *rest == ' '; rest++)
                ;
        copy(list_word, rest, INPUT_LIMIT);
        list_at = 0;
        listing = 0;
        more();
    } else if (same(verb, "MORE")) {
        if (list_at < count)
            more();
        else
            print("END OF THE LIST", C_DIM);
    } else if (same(verb, "CLEAR") || same(verb, "CLS")) {
        used = 0;
    } else if (same(verb, "EXIT")) {
        return TERMINAL_EXIT;
    } else if (same(verb, "WHOAMI")) {
        print(account_name(), C_WHITE);
    } else if (same(verb, "VER")) {
        print("BRICKY OS 1.5", C_WHITE);
    } else if (same(verb, "RUN") || same(verb, "INFO") || same(verb, "CAT") || same(verb, "FAV")) {
        if (!*rest) {
            print("WHICH FILE?", C_RED);
        } else if ((i = find(rest)) >= 0) {
            if (same(verb, "RUN")) {
                *cart = i;
                return TERMINAL_RUN;
            }
            if (same(verb, "FAV")) {
                print(favorite[favorites_toggle(files[i])], C_GREEN);
                return TERMINAL_SORT;
            }
            info(i);
        }
    } else {
        print("UNKNOWN COMMAND. TYPE HELP", C_RED);
    }
    return TERMINAL_STAY;
}

void terminal_init(const Cart *loaded, const char **names, int total)
{
    carts = loaded;
    files = names;
    count = total;
    list_at = total;
}

void terminal_open(void)
{
    used = 0;
    length = 0;
    input[0] = 0;
    recall = stored;
    list_at = count;
    print("BRICKY OS TERMINAL", C_GREEN);
    print("TYPE HELP FOR COMMANDS", C_DIM);
    terminal_draw();
}

void terminal_draw(void)
{
    gfx_clear(C_BG);
    for (int i = 0; i < used; i++)
        gfx_text(8, 8 + i * 11, screen[i], colors[i], 1);
    gfx_text(8, 222, ">", C_GREEN, 1);
    gfx_text(20, 222, input, C_WHITE, 1);
    gfx_rect(20 + length * 6, 229, 5, 1, C_GREEN);
}

void terminal_type(char c)
{
    if (c == '\b') {
        if (length)
            input[--length] = 0;
    } else if (length < INPUT_LIMIT) {
        input[length++] = c;
        input[length] = 0;
    }
}

void terminal_history(int step)
{
    int next = recall + step;

    if (next < 0 || next > stored)
        return;
    recall = next;
    copy(input, next < stored ? history[next] : "", INPUT_LIMIT);
    length = length_of(input);
}

int terminal_enter(int *cart)
{
    char line[COLUMNS + 1], verb[INPUT_LIMIT + 1];
    const char *at = input;
    int used_verb = 0, result;

    while (length && input[length - 1] == ' ')
        input[--length] = 0;
    append(line, append(line, 0, "> "), input);
    print(line, C_GREEN);
    while (*at == ' ')
        at++;
    while (*at && *at != ' ')
        verb[used_verb++] = *at++;
    verb[used_verb] = 0;
    while (*at == ' ')
        at++;
    if (used_verb) {
        if (stored == HISTORY) {
            for (int i = 1; i < HISTORY; i++)
                copy(history[i - 1], history[i], INPUT_LIMIT);
            stored--;
        }
        copy(history[stored++], input, INPUT_LIMIT);
    }
    recall = stored;
    result = used_verb ? command(verb, at, cart) : TERMINAL_STAY;

    length = 0;
    input[0] = 0;
    return result;
}
