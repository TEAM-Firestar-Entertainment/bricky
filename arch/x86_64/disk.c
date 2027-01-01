#include "ata.h"
#include "disk.h"
#include "hal.h"
#include "mmio.h"

#define DISKS 12
#define PORTS 8
#define DRIVES 4
#define DEPTH 16
#define SECOND 1000000u

enum { KIND_IDE, KIND_AHCI, KIND_NVME };

typedef struct {
    int kind, unit;
    uint64_t sectors;
    char name[41];
} Disk;

typedef struct {
    uint8_t list[1024];
    uint8_t received[256];
    uint8_t table[256];
} __attribute__((aligned(1024))) AhciPort;

typedef struct {
    uint32_t submit[DEPTH][16];
} __attribute__((aligned(4096))) SubmitQueue;

typedef struct {
    volatile uint32_t done[DEPTH][4];
} __attribute__((aligned(4096))) DoneQueue;

typedef struct {
    volatile uint8_t *regs;
    uint32_t stride;
    int tail[2], head[2], phase[2];
} Nvme;

static Disk disks[DISKS];
static int total;
static AhciPort ports[PORTS];
static volatile uint32_t *port_regs[PORTS];
static int port_count;
static Nvme drives[DRIVES];
static SubmitQueue submit_queues[DRIVES][2];
static DoneQueue done_queues[DRIVES][2];
static int drive_count;
static uint8_t bounce[DISK_CHUNK * DISK_SECTOR] __attribute__((aligned(4096)));

static inline void outl(uint16_t port, uint32_t value)
{
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void barrier(void)
{
    __asm__ volatile("mfence" : : : "memory");
}

static uint32_t pci_read(int bus, int slot, int function, int offset)
{
    outl(0xcf8, 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) | ((uint32_t)function << 8) | (uint32_t)offset);
    return inl(0xcfc);
}

static void pci_write(int bus, int slot, int function, int offset, uint32_t value)
{
    outl(0xcf8, 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) | ((uint32_t)function << 8) | (uint32_t)offset);
    outl(0xcfc, value);
}

static void clear(void *data, size_t size)
{
    uint8_t *p = data;
    for (size_t i = 0; i < size; i++)
        p[i] = 0;
}

static void trim(char *name)
{
    int end = 0;

    for (int i = 0; i < 40 && name[i]; i++)
        if (name[i] != ' ')
            end = i + 1;
    name[end] = 0;
}

static void add_disk(int kind, int unit, uint64_t sectors, const char *name)
{
    Disk *d;

    if (total >= DISKS || !sectors)
        return;
    d = &disks[total++];
    d->kind = kind;
    d->unit = unit;
    d->sectors = sectors;
    for (int i = 0; i < 40; i++)
        d->name[i] = name[i];
    d->name[40] = 0;
    trim(d->name);
}

static int wait_bits(volatile uint32_t *reg, uint32_t mask, uint32_t want, uint32_t limit)
{
    uint64_t start = hal_micros();

    while ((*reg & mask) != want)
        if (hal_micros() - start > limit)
            return 0;
    return 1;
}

static int ahci_command(int unit, uint8_t code, uint64_t lba, int count, int write)
{
    volatile uint32_t *port = port_regs[unit];
    AhciPort *p = &ports[unit];
    uint32_t *header = (uint32_t *)p->list;
    uint8_t *fis = p->table;
    uint32_t *region = (uint32_t *)(p->table + 128);
    uint32_t bytes = (uint32_t)count * DISK_SECTOR;
    uint64_t start;

    if (!wait_bits(port + 8, 0x88, 0, SECOND))
        return 0;
    clear(p->table, sizeof(p->table));
    header[0] = 5u | (write ? 0x40u : 0) | (bytes ? 0x10000u : 0);
    header[1] = 0;
    header[2] = (uint32_t)(uintptr_t)p->table;
    header[3] = 0;
    fis[0] = 0x27;
    fis[1] = 0x80;
    fis[2] = code;
    fis[7] = 0x40;
    for (int i = 0; i < 3; i++) {
        fis[4 + i] = (uint8_t)(lba >> (i * 8));
        fis[8 + i] = (uint8_t)(lba >> (24 + i * 8));
    }
    fis[12] = (uint8_t)count;
    fis[13] = (uint8_t)(count >> 8);
    if (bytes) {
        region[0] = (uint32_t)(uintptr_t)bounce;
        region[3] = bytes - 1;
    }
    port[4] = 0xffffffffu;
    barrier();
    port[14] = 1;
    start = hal_micros();
    while (port[14] & 1)
        if ((port[4] & 0x40000000u) || hal_micros() - start > 10 * SECOND)
            return 0;
    barrier();
    return !(port[8] & 0x21) && !(port[4] & 0x40000000u);
}

static void ahci_port(volatile uint32_t *port)
{
    AhciPort *p;
    uint16_t id[256];
    char name[41];
    uint64_t sectors = 0;
    int unit = port_count;

    if (unit >= PORTS || (port[10] & 0x0f) != 3 || port[9] != 0x00000101u)
        return;
    p = &ports[unit];
    port[6] &= ~1u;
    if (!wait_bits(port + 6, 0x8000, 0, SECOND))
        return;
    port[6] &= ~0x10u;
    if (!wait_bits(port + 6, 0x4000, 0, SECOND))
        return;
    clear(p, sizeof(*p));
    port[0] = (uint32_t)(uintptr_t)p->list;
    port[1] = 0;
    port[2] = (uint32_t)(uintptr_t)p->received;
    port[3] = 0;
    port[12] = 0xffffffffu;
    port[5] = 0;
    port[6] |= 0x10;
    if (!wait_bits(port + 8, 0x88, 0, 5 * SECOND))
        return;
    port[6] |= 1;
    port_regs[unit] = port;
    if (!ahci_command(unit, 0xec, 0, 1, 0))
        return;
    for (int i = 0; i < 256; i++)
        id[i] = (uint16_t)(bounce[i * 2] | (bounce[i * 2 + 1] << 8));
    if ((id[106] & 0xd000) == 0x5000 && (id[117] | ((uint32_t)id[118] << 16)) != 256)
        return;
    for (int i = 0; i < 4; i++)
        sectors |= (uint64_t)id[100 + i] << (i * 16);
    if (!(id[83] & 0x400))
        return;
    for (int i = 0; i < 20; i++) {
        name[i * 2] = (char)(id[27 + i] >> 8);
        name[i * 2 + 1] = (char)id[27 + i];
    }
    name[40] = 0;
    port_count++;
    add_disk(KIND_AHCI, unit, sectors, name);
}

static void ahci_init(uint64_t address)
{
    volatile uint32_t *hba = (volatile uint32_t *)(uintptr_t)address;

    if (!address || !mmio_map(address, 0x1100, 1))
        return;
    hba[1] |= 0x80000000u;
    if (hba[9] & 1) {
        hba[10] |= 2;
        wait_bits(hba + 10, 1, 0, 2 * SECOND);
    }
    for (int i = 0; i < 32; i++)
        if (hba[3] & (1u << i))
            ahci_port(hba + (0x100 + 0x80 * i) / 4);
}

static uint32_t nvme_get(const Nvme *n, uint32_t offset)
{
    return *(volatile uint32_t *)(n->regs + offset);
}

static void nvme_put(const Nvme *n, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(n->regs + offset) = value;
}

static int nvme_command(int unit, int queue, const uint32_t command[16])
{
    Nvme *n = &drives[unit];
    uint32_t *slot = submit_queues[unit][queue].submit[n->tail[queue]];
    volatile uint32_t *done = done_queues[unit][queue].done[n->head[queue]];
    uint64_t start;
    uint32_t status;

    for (int i = 0; i < 16; i++)
        slot[i] = command[i];
    n->tail[queue] = (n->tail[queue] + 1) % DEPTH;
    barrier();
    nvme_put(n, 0x1000 + (uint32_t)(queue * 2) * n->stride, (uint32_t)n->tail[queue]);
    start = hal_micros();
    while ((int)((done[3] >> 16) & 1) != n->phase[queue])
        if (hal_micros() - start > 10 * SECOND)
            return 0;
    status = done[3] >> 17;
    n->head[queue] = (n->head[queue] + 1) % DEPTH;
    if (!n->head[queue])
        n->phase[queue] ^= 1;
    nvme_put(n, 0x1000 + (uint32_t)(queue * 2 + 1) * n->stride, (uint32_t)n->head[queue]);
    barrier();
    return !status;
}

static int nvme_ready(const Nvme *n, uint32_t want, uint32_t limit)
{
    uint64_t start = hal_micros();

    while ((nvme_get(n, 0x1c) & 1) != want)
        if (hal_micros() - start > limit)
            return 0;
    return 1;
}

static void nvme_init(uint64_t address)
{
    Nvme *n;
    uint32_t command[16], cap_high, limit;
    char name[41];
    uint64_t sectors = 0;
    int unit = drive_count, format;

    if (unit >= DRIVES || !address || !mmio_map(address, 0x4000, 1))
        return;
    n = &drives[unit];
    n->regs = (volatile uint8_t *)(uintptr_t)address;
    limit = ((nvme_get(n, 0) >> 24) & 0xff) * (SECOND / 2) + SECOND;
    cap_high = nvme_get(n, 4);
    n->stride = 4u << (cap_high & 0x0f);
    if ((cap_high >> 16) & 0x0f || !mmio_map(address, 0x1000 + 8ull * n->stride, 1))
        return;
    nvme_put(n, 0x14, 0);
    if (!nvme_ready(n, 0, limit))
        return;
    for (int q = 0; q < 2; q++) {
        clear(&submit_queues[unit][q], sizeof(SubmitQueue));
        clear((void *)&done_queues[unit][q], sizeof(DoneQueue));
        n->tail[q] = n->head[q] = 0;
        n->phase[q] = 1;
    }
    nvme_put(n, 0x24, (DEPTH - 1) | ((DEPTH - 1) << 16));
    nvme_put(n, 0x28, (uint32_t)(uintptr_t)&submit_queues[unit][0]);
    nvme_put(n, 0x2c, 0);
    nvme_put(n, 0x30, (uint32_t)(uintptr_t)&done_queues[unit][0]);
    nvme_put(n, 0x34, 0);
    nvme_put(n, 0x14, 1u | (6u << 16) | (4u << 20));
    if (!nvme_ready(n, 1, limit))
        return;

    clear(command, sizeof(command));
    command[0] = 0x06;
    command[6] = (uint32_t)(uintptr_t)bounce;
    command[10] = 1;
    if (!nvme_command(unit, 0, command))
        return;
    for (int i = 0; i < 40; i++)
        name[i] = (char)bounce[24 + i];
    name[40] = 0;

    command[1] = 1;
    command[10] = 0;
    if (!nvme_command(unit, 0, command))
        return;
    for (int i = 0; i < 8; i++)
        sectors |= (uint64_t)bounce[i] << (i * 8);
    format = bounce[26] & 0x0f;
    if (bounce[128 + format * 4 + 2] != 9 || bounce[128 + format * 4] || bounce[128 + format * 4 + 1])
        return;

    clear(command, sizeof(command));
    command[0] = 0x05;
    command[6] = (uint32_t)(uintptr_t)&done_queues[unit][1];
    command[10] = ((DEPTH - 1u) << 16) | 1;
    command[11] = 1;
    if (!nvme_command(unit, 0, command))
        return;
    command[0] = 0x01;
    command[6] = (uint32_t)(uintptr_t)&submit_queues[unit][1];
    command[11] = (1u << 16) | 1;
    if (!nvme_command(unit, 0, command))
        return;
    drive_count++;
    add_disk(KIND_NVME, unit, sectors, name);
}

static int nvme_transfer(int unit, uint8_t code, uint64_t lba, int count)
{
    uint32_t command[16];

    clear(command, sizeof(command));
    command[0] = code;
    command[1] = 1;
    if (count) {
        command[6] = (uint32_t)(uintptr_t)bounce;
        command[10] = (uint32_t)lba;
        command[11] = (uint32_t)(lba >> 32);
        command[12] = (uint32_t)count - 1;
    }
    return nvme_command(unit, 1, command);
}

static void scan_function(int bus, int slot, int function)
{
    uint32_t class = pci_read(bus, slot, function, 0x08) >> 8;
    int ahci = class == 0x010601, nvme = class == 0x010802;
    int bar = ahci ? 0x24 : 0x10;
    uint32_t low;
    uint64_t address;

    if (!ahci && !nvme)
        return;
    low = pci_read(bus, slot, function, bar);
    if (low & 1)
        return;
    address = low & ~0x0full;
    if (nvme && (low & 6) == 4)
        address |= (uint64_t)pci_read(bus, slot, function, bar + 4) << 32;
    pci_write(bus, slot, function, 0x04, (pci_read(bus, slot, function, 0x04) & 0xffff) | 0x06);
    if (ahci)
        ahci_init(address);
    else
        nvme_init(address);
}

void disk_init(void)
{
    for (int bus = 0; bus < 256; bus++)
        for (int slot = 0; slot < 32; slot++) {
            int functions;

            if ((pci_read(bus, slot, 0, 0) & 0xffff) == 0xffff)
                continue;
            functions = (pci_read(bus, slot, 0, 0x0c) & 0x800000u) ? 8 : 1;
            for (int function = 0; function < functions; function++)
                if ((pci_read(bus, slot, function, 0) & 0xffff) != 0xffff)
                    scan_function(bus, slot, function);
        }
    for (int drive = 0; drive < 4; drive++)
        if (ata_select(drive))
            add_disk(KIND_IDE, drive, ata_sectors(), ata_model());
}

int disk_count(void)
{
    return total;
}

const char *disk_name(int disk)
{
    return disk >= 0 && disk < total ? disks[disk].name : "";
}

uint64_t disk_sectors(int disk)
{
    return disk >= 0 && disk < total ? disks[disk].sectors : 0;
}

static int transfer(const Disk *d, uint64_t lba, int count, int write)
{
    if (d->kind == KIND_AHCI)
        return ahci_command(d->unit, write ? 0x35 : 0x25, lba, count, write);
    if (d->kind == KIND_NVME)
        return nvme_transfer(d->unit, write ? 0x01 : 0x02, lba, count);
    if (!ata_select(d->unit) || lba + (uint64_t)count > 0x10000000u)
        return 0;
    for (int i = 0; i < count; i++) {
        uint8_t *at = bounce + i * DISK_SECTOR;
        if (!(write ? ata_write((uint32_t)lba + (uint32_t)i, at) : ata_read((uint32_t)lba + (uint32_t)i, at)))
            return 0;
    }
    return 1;
}

static int valid(int disk, uint64_t lba, int count)
{
    return disk >= 0 && disk < total && count > 0 && count <= DISK_CHUNK
        && lba < disks[disk].sectors && (uint64_t)count <= disks[disk].sectors - lba;
}

int disk_read(int disk, uint64_t lba, void *data, int count)
{
    uint8_t *out = data;

    if (!valid(disk, lba, count) || !transfer(&disks[disk], lba, count, 0))
        return 0;
    for (int i = 0; i < count * DISK_SECTOR; i++)
        out[i] = bounce[i];
    return 1;
}

int disk_write(int disk, uint64_t lba, const void *data, int count)
{
    const uint8_t *in = data;

    if (!valid(disk, lba, count))
        return 0;
    for (int i = 0; i < count * DISK_SECTOR; i++)
        bounce[i] = in[i];
    return transfer(&disks[disk], lba, count, 1);
}

int disk_flush(int disk)
{
    const Disk *d;

    if (disk < 0 || disk >= total)
        return 0;
    d = &disks[disk];
    if (d->kind == KIND_AHCI)
        return ahci_command(d->unit, 0xea, 0, 0, 0);
    if (d->kind == KIND_NVME)
        return nvme_transfer(d->unit, 0x00, 0, 0);
    return ata_select(d->unit) && ata_flush();
}
