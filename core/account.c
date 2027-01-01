#include "account.h"
#include "hal.h"
#include "sha256.h"

#define FILE_SIZE 512
#define FILE_NAME "account.dat"
#define ROUNDS 5000
#define SALT_TEXT 8
#define HASH_TEXT 64

static char name[NAME_LIMIT + 1];
static char salt[SALT_TEXT];
static char hash[HASH_TEXT];
static int exists;

static void to_hex(char *out, const uint8_t *data, int count)
{
    static const char digits[] = "0123456789abcdef";

    for (int i = 0; i < count; i++) {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 15];
    }
}

static void derive(const char *password, char *out)
{
    uint8_t input[32 + SALT_TEXT + PASSWORD_LIMIT];
    uint8_t digest[32];
    size_t length = 0;

    while (password[length] && length < PASSWORD_LIMIT)
        length++;
    for (int i = 0; i < 32; i++)
        digest[i] = 0;
    for (int round = 0; round < ROUNDS; round++) {
        for (int i = 0; i < 32; i++)
            input[i] = digest[i];
        for (int i = 0; i < SALT_TEXT; i++)
            input[32 + i] = (uint8_t)salt[i];
        for (size_t i = 0; i < length; i++)
            input[32 + SALT_TEXT + i] = (uint8_t)password[i];
        sha256(input, 32 + SALT_TEXT + length, digest);
    }
    to_hex(out, digest, 32);
}

static size_t field(const char *text, size_t size, size_t at, char *out, size_t limit)
{
    size_t length = 0;

    while (at < size && text[at] != '\n' && text[at] != '\r') {
        if (length >= limit)
            return 0;
        out[length++] = text[at++];
    }
    if (at < size && text[at] == '\r')
        at++;
    if (!length || at >= size || text[at] != '\n')
        return 0;
    if (length < limit)
        out[length] = 0;
    return at + 1;
}

int account_load(void)
{
    char text[FILE_SIZE], magic[8] = {0};
    size_t size = hal_file_read(FILE_NAME, text, FILE_SIZE), at;

    exists = 0;
    at = field(text, size, 0, magic, 7);
    if (!at || magic[0] != 'B' || magic[1] != 'R' || magic[2] != 'K' || magic[3] != '1' || magic[4])
        return 0;
    at = field(text, size, at, name, NAME_LIMIT);
    name[NAME_LIMIT] = 0;
    if (!at)
        return 0;
    salt[SALT_TEXT - 1] = 0;
    at = field(text, size, at, salt, SALT_TEXT);
    if (!at || !salt[SALT_TEXT - 1])
        return 0;
    hash[HASH_TEXT - 1] = 0;
    at = field(text, size, at, hash, HASH_TEXT);
    if (!at || !hash[HASH_TEXT - 1])
        return 0;
    exists = 1;
    return 1;
}

const char *account_name(void)
{
    return exists ? name : "GUEST";
}

int account_check(const char *password)
{
    char attempt[HASH_TEXT];
    int different = 0;

    derive(password, attempt);
    for (int i = 0; i < HASH_TEXT; i++)
        different |= attempt[i] ^ hash[i];
    return !different;
}

static size_t line(char *out, size_t at, const char *value, size_t limit)
{
    for (size_t i = 0; i < limit && value[i]; i++)
        out[at++] = value[i];
    out[at++] = '\n';
    return at;
}

int account_create(const char *new_name, const char *password, uint32_t seed)
{
    char text[FILE_SIZE];
    uint8_t bytes[4] = {(uint8_t)(seed >> 24), (uint8_t)(seed >> 16), (uint8_t)(seed >> 8), (uint8_t)seed};
    size_t at = 0, i;

    for (i = 0; i < NAME_LIMIT && new_name[i]; i++)
        name[i] = new_name[i];
    name[i] = 0;
    to_hex(salt, bytes, 4);
    derive(password, hash);
    exists = 1;
    at = line(text, at, "BRK1", 4);
    at = line(text, at, name, NAME_LIMIT);
    at = line(text, at, salt, SALT_TEXT);
    at = line(text, at, hash, HASH_TEXT);
    while (at < FILE_SIZE)
        text[at++] = '\n';
    return hal_file_write(FILE_NAME, text, FILE_SIZE);
}
