#include "library.h"

static int compare(const HalBlob *a, const HalBlob *b)
{
    const char *x = a->name, *y = b->name;
    const uint8_t *p = a->data, *q = b->data;

    while (*x && *x == *y) {
        x++;
        y++;
    }
    if (*x != *y)
        return (unsigned char)*x - (unsigned char)*y;
    if (a->size != b->size)
        return a->size < b->size ? -1 : 1;
    for (size_t i = 0; i < a->size; i++)
        if (p[i] != q[i])
            return p[i] - q[i];
    return 0;
}

static void sift(HalBlob *blobs, int root, int count)
{
    while (2 * root + 1 < count) {
        int child = 2 * root + 1;
        HalBlob swap;

        if (child + 1 < count && compare(&blobs[child], &blobs[child + 1]) < 0)
            child++;
        if (compare(&blobs[root], &blobs[child]) >= 0)
            return;
        swap = blobs[root];
        blobs[root] = blobs[child];
        blobs[child] = swap;
        root = child;
    }
}

static int finish(HalBlob *blobs, int count)
{
    int kept = 0;

    for (int i = count / 2 - 1; i >= 0; i--)
        sift(blobs, i, count);
    for (int end = count - 1; end > 0; end--) {
        HalBlob swap = blobs[0];
        blobs[0] = blobs[end];
        blobs[end] = swap;
        sift(blobs, 0, end);
    }
    for (int i = 0; i < count; i++)
        if (!kept || compare(&blobs[kept - 1], &blobs[i]))
            blobs[kept++] = blobs[i];
    return kept;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int is_pack(const HalBlob *file)
{
    const uint8_t *p = file->data;

    return file->size >= 12 && p[0] == 'B' && p[1] == 'R' && p[2] == 'P' && p[3] == 'K' && get32(p + 4) == 1;
}

static int unpack(const HalBlob *file, HalBlob *out, int room)
{
    const uint8_t *data = file->data;
    size_t at = 12;
    uint32_t count = get32(data + 8);
    int found = 0;

    for (uint32_t i = 0; i < count && found < room && file->size - at >= 8; i++) {
        size_t size = get32(data + at), length = get32(data + at + 4), name, body;

        at += 8;
        name = (length + 3) & ~(size_t)3;
        if (!length || length > 64 || name > file->size - at || data[at + length - 1])
            break;
        body = (size + 3) & ~(size_t)3;
        if (size > file->size - at - name || body > file->size - at - name)
            break;
        if (out) {
            out[found].name = (const char *)data + at;
            out[found].data = data + at + name;
            out[found].size = size;
        }
        found++;
        at += name + body;
    }
    return found;
}

int library_build(const HalBlob *files, int count, HalBlob **out)
{
    HalBlob *blobs = 0;
    int total = 0, used = 0;

    for (int i = 0; i < count; i++)
        total += is_pack(&files[i]) ? unpack(&files[i], 0, 0x1000000 - total) : total < 0x1000000;
    while (total > 0 && !(blobs = hal_alloc((size_t)total * sizeof(*blobs))))
        total /= 2;
    for (int i = 0; i < count && used < total; i++) {
        if (is_pack(&files[i]))
            used += unpack(&files[i], blobs + used, total - used);
        else
            blobs[used++] = files[i];
    }
    *out = blobs;
    return finish(blobs, used);
}
