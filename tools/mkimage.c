#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR 512
#define BIOS_START 2048
#define ESP_START 4096
#define ENTRIES 128

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xffffffffu;

    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long length;

    if (!f || fseek(f, 0, SEEK_END) || (length = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET)) {
        fprintf(stderr, "mkimage: cannot read %s\n", path);
        exit(1);
    }
    data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, f) != (size_t)length) {
        fprintf(stderr, "mkimage: cannot read %s\n", path);
        exit(1);
    }
    fclose(f);
    *size = (size_t)length;
    return data;
}

static void entry(uint8_t *e, const uint8_t type[16], uint8_t id, uint64_t first, uint64_t last)
{
    memcpy(e, type, 16);
    memset(e + 16, id, 16);
    put64(e + 32, first);
    put64(e + 40, last);
}

int main(int argc, char **argv)
{
    static const uint8_t bios_type[16] = {0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6f, 0x6e,
                                          0x74, 0x4e, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49};
    static const uint8_t esp_type[16] = {0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
                                         0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b};
    size_t boot_size, core_size, esp_size, total, sectors, last;
    uint8_t *boot, *core, *esp, *image, *header, *entries;
    FILE *out;

    if (argc != 5) {
        fprintf(stderr, "usage: mkimage boot.img core.img esp.img out.img\n");
        return 1;
    }
    boot = load(argv[1], &boot_size);
    core = load(argv[2], &core_size);
    esp = load(argv[3], &esp_size);
    if (boot_size != SECTOR || core_size <= SECTOR || core_size > (ESP_START - BIOS_START) * SECTOR
        || esp_size % SECTOR) {
        fprintf(stderr, "mkimage: unexpected input sizes\n");
        return 1;
    }
    sectors = ESP_START + esp_size / SECTOR + 33;
    total = sectors * SECTOR;
    last = sectors - 1;
    image = calloc(1, total);
    if (!image)
        return 1;

    memcpy(image, boot, 440);
    put64(image + 0x5c, BIOS_START);
    image[0x66] = 0x90;
    image[0x67] = 0x90;
    image[446 + 4] = 0xee;
    put32(image + 446 + 8, 1);
    put32(image + 446 + 12, (uint32_t)last);
    put16(image + 510, 0xaa55);

    memcpy(image + BIOS_START * SECTOR, core, core_size);
    put64(image + BIOS_START * SECTOR + 0x1f4, BIOS_START + 1);
    memcpy(image + ESP_START * SECTOR, esp, esp_size);

    entries = image + 2 * SECTOR;
    entry(entries, bios_type, 0xb1, BIOS_START, ESP_START - 1);
    entry(entries + 128, esp_type, 0xb2, ESP_START, ESP_START + esp_size / SECTOR - 1);

    header = image + SECTOR;
    memcpy(header, "EFI PART", 8);
    put32(header + 8, 0x00010000);
    put32(header + 12, 92);
    put64(header + 24, 1);
    put64(header + 32, last);
    put64(header + 40, 34);
    put64(header + 48, last - 33);
    memset(header + 56, 0xb0, 16);
    put64(header + 72, 2);
    put32(header + 80, ENTRIES);
    put32(header + 84, 128);
    put32(header + 88, crc32(entries, ENTRIES * 128));
    put32(header + 16, crc32(header, 92));

    memcpy(image + (last - 32) * SECTOR, entries, 32 * SECTOR);
    memcpy(image + last * SECTOR, header, SECTOR);
    put32(image + last * SECTOR + 16, 0);
    put64(image + last * SECTOR + 24, last);
    put64(image + last * SECTOR + 32, 1);
    put64(image + last * SECTOR + 72, last - 32);
    put32(image + last * SECTOR + 16, crc32(image + last * SECTOR, 92));

    out = fopen(argv[4], "wb");
    if (!out || fwrite(image, 1, total, out) != total || fclose(out)) {
        fprintf(stderr, "mkimage: cannot write %s\n", argv[4]);
        return 1;
    }
    free(boot);
    free(core);
    free(esp);
    free(image);
    return 0;
}
