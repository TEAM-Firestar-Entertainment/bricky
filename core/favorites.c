#include "favorites.h"
#include "hal.h"

#define CAPACITY 8192
#define FILE_NAME "favorites.txt"

static char text[CAPACITY];
static size_t size;
static int present;

void favorites_load(void)
{
    size = hal_file_read(FILE_NAME, text, CAPACITY);
    present = size != 0;
    if (!present) {
        size = CAPACITY;
        for (size_t i = 0; i < size; i++)
            text[i] = '\n';
    }
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int next_line(size_t *at, size_t *start, size_t *length)
{
    size_t i = *at;

    if (i == 0 && size >= 3 && (uint8_t)text[0] == 0xef && (uint8_t)text[1] == 0xbb && (uint8_t)text[2] == 0xbf)
        i = 3;
    while (i < size && (text[i] == '\n' || text[i] == '\r' || text[i] == ' ' || !text[i]))
        i++;
    if (i >= size)
        return 0;
    *start = i;
    while (i < size && text[i] != '\n' && text[i] != '\r' && text[i])
        i++;
    *at = i;
    while (text[i - 1] == ' ')
        i--;
    *length = i - *start;
    return 1;
}

static int matches(size_t start, size_t length, const char *name)
{
    size_t i = 0;

    while (i < length && name[i] && lower(text[start + i]) == lower(name[i]))
        i++;
    return i == length && !name[i];
}

int favorites_has(const char *name)
{
    size_t at = 0, start, length;

    while (next_line(&at, &start, &length))
        if (matches(start, length, name))
            return 1;
    return 0;
}

static int append(char *out, size_t *used, const char *line, size_t length)
{
    if (length + 1 > size - *used)
        return 0;
    for (size_t i = 0; i < length; i++)
        out[(*used)++] = line[i];
    out[(*used)++] = '\n';
    return 1;
}

int favorites_toggle(const char *name)
{
    static char out[CAPACITY];
    size_t at = 0, start, length, used = 0, name_length = 0;
    int removed = 0;

    while (name[name_length])
        name_length++;
    while (next_line(&at, &start, &length)) {
        if (matches(start, length, name))
            removed = 1;
        else if (!append(out, &used, text + start, length))
            return FAVORITE_FULL;
    }
    if (!removed && !append(out, &used, name, name_length))
        return FAVORITE_FULL;
    while (used < size)
        out[used++] = '\n';
    for (size_t i = 0; i < size; i++)
        text[i] = out[i];
    if (!present)
        return FAVORITE_NO_FILE;
    return hal_file_write(FILE_NAME, text, size) ? FAVORITE_SAVED : FAVORITE_UNSAVED;
}
