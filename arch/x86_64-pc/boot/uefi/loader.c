/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    x86-64 EFI entry for the AROS PC kernel.
*/
#include "efi.h"
#include "config.h"
#include <string.h>
#include <aros/kernel.h>
#include <hardware/vbe.h>
#include <elfloader.h>

#define PAGE 4096u
#define ARENA (16u << 20)
#define MAP_BYTES (128u << 10)
#define ERROR(n) ((1ULL << 63) | (n))

static const Guid loaded = {
    0x5b1b31a1, 0x9562, 0x11d2, {0x8e, 0x3f, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static const Guid volume = {
    0x964e5b22, 0x6459, 0x11d2, {0x8e, 0x39, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static const Guid gop = {
    0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
static struct BootMenu menu;
static struct BootConfig *config;
static uint8_t configText[CONFIG_LIMIT + 1];
static uint8_t defaults[] = {
#include "default.inc"
};
static Descriptor memory[MAP_BYTES / sizeof(Descriptor)];

void trace(const char *s)
{
    while (*s)
    {
        for (unsigned i = 0; i < 100000; i++)
        {
            uint8_t ready;
            __asm__ volatile("inb %1,%0" : "=a"(ready) : "d"((uint16_t)0x3fd));
            if (ready & 32)
                break;
        }
        __asm__ volatile("outb %0,%1" ::"a"(*s++), "d"((uint16_t)0x3f8));
    }
}

static Status openModule(File *root, const char *name, File **file, int *compressed)
{
    uint16_t path[PATH_LIMIT + 4];
    size_t n = 0;
    while (name[n])
    {
        if (n == PATH_LIMIT)
            return ERROR(2);
        path[n] = name[n] == '/' ? '\\' : (uint8_t)name[n];
        n++;
    }
    if (n >= 3 && !strcmp(name + n - 3, ".xz"))
    {
        path[n] = 0;
        *compressed = 1;
        return root->openFile(root, file, path, 1, 0);
    }
    path[n] = '.';
    path[n + 1] = 'x';
    path[n + 2] = 'z';
    path[n + 3] = 0;

    Status s = root->openFile(root, file, path, 1, 0);
    *compressed = s != ERROR(14);
    if (!*compressed)
    {
        /* Fall back to the original filename only on EFI_NOT_FOUND. */
        path[n] = 0;
        s = root->openFile(root, file, path, 1, 0);
    }
    return s;
}

static Status fileSize(File *file, uint64_t *len)
{
    Status s = file->seek(file, UINT64_MAX);
    if (!s)
        s = file->position(file, len);
    if (!s)
        s = file->seek(file, 0);
    return s;
}

static const char *readConfig(File *root)
{
    static const uint16_t path[] = {'a', 'r', 'o', 's', '.', 'c', 'f', 'g', 0};
    File *file;
    Status s = root->openFile(root, &file, path, 1, 0);
    if (s == ERROR(14))
    {
        trace("AROS EFI: built-in configuration\r\n");
        _Static_assert(sizeof(defaults) - 1 <= CONFIG_LIMIT, "default configuration size");
        return parseConfig(&menu, (char *)defaults, sizeof(defaults) - 1);
    }
    if (s)
        return "open failed";

    uint64_t size = 0;
    s = fileSize(file, &size);
    uint64_t bytes = size;
    if (!s && size && size <= CONFIG_LIMIT)
        s = file->readFile(file, &bytes, configText);
    file->close(file);
    if (s || bytes != size)
        return "read failed";
    return parseConfig(&menu, (char *)configText, bytes);
}

static Status readFile(const Services *bs, File *root, const char *name, uint8_t *dest,
                       uint64_t room, uint64_t *size)
{
    File *file;
    int compressed;
    Status s = openModule(root, name, &file, &compressed);
    if (s)
        return s;

    uint64_t len = 0;
    void *input = dest;
    s = fileSize(file, &len);
    if (!s && (!len || len > (compressed ? ARENA : room)))
        s = ERROR(4);
    if (!s && compressed)
        s = bs->allocatePool(2, len, &input);
    if (s)
    {
        file->close(file);
        return s;
    }

    *size = len;
    s = file->readFile(file, size, input);
    file->close(file);
    if (!s && *size != len)
        s = ERROR(7);
    if (compressed)
    {
        if (!s)
        {
            *size = unpackXZ(bs, input, len, dest, room);
            if (!*size)
            {
                trace("AROS EFI: invalid XZ\r\n");
                s = ERROR(1);
            }
            else
                trace("XZ ready\r\n");
        }
        bs->freePool(input);
    }
    return s;
}

#define MAX_ADDRESS 0x7fffffffULL
#define PAGES(n) (((n) + PAGE - 1) / PAGE)
struct Transition
{
    uint64_t pml4[512], pdp[512], pde[512][512];
    uint64_t gdt[3], top;
    uint64_t stack[8192];
    uint8_t mirror[1 << 20];
};
/* KRN_MMAPAddress uses a 20-byte payload prefixed by its length. */
struct Range
{
    uint32_t size, low, high, length, upper, type;
};
static struct Range ranges[MAP_BYTES / sizeof(Descriptor) + 2];
static struct vbe_mode mode;
_Static_assert(sizeof(struct TagItem) == 16 && sizeof(uint64_t) == 8, "AROS64 tags");
_Static_assert(offsetof(struct vbe_mode, phys_base) == 40, "VBE layout");
_Static_assert(AROS_BOOT_MAGIC == 0x41524f53, "entry magic");
extern _Noreturn void handoff(kernel_entry_fun_t entry, struct TagItem *tags, uint64_t *root,
                              uint64_t *gdt);

/* Same 512 GiB identity map as the PC bootstrap, in 2 MiB pages. */
static void setup(struct Transition *t)
{
    memset(t, 0, sizeof(*t));
    t->pml4[0] = (uintptr_t)t->pdp | 7;
    for (unsigned i = 0; i < 512; i++)
    {
        t->pdp[i] = (uintptr_t)t->pde[i] | 7;
        for (unsigned j = 0; j < 512; j++)
            t->pde[i][j] = ((uint64_t)i << 30) | ((uint64_t)j << 21) | 0x87;
    }
    t->gdt[1] = 0x00af9a000000ffffULL;
    t->gdt[2] = 0x00cf92000000ffffULL;
    t->top = (uintptr_t)t->mirror;
}

static uint64_t video(const Services *bs)
{
    Graphics *graphics;
    if (bs->locate(&gop, NULL, (void **)&graphics) || !graphics || !graphics->mode)
        return 0;
    const Mode *m = graphics->mode;
    const ModeInfo *i = m->info;
    if (!i || i->format > 1 || !i->width || !i->height || i->height > 65535 ||
        i->stride < i->width || i->stride > 16383 ||
        (uint64_t)i->stride * i->height * 4 > m->bytes || !m->address ||
        m->address >= 1ULL << 39)
        return 0;
    mode.mode_attributes =
        VM_SUPPORTED | VM_COLOR | VM_GRAPHICS | VM_NO_VGA_HW | VM_NO_VGA_MEM | VM_LINEAR_FB;
    mode.bytes_per_scanline = mode.linear_bytes_per_scanline = i->stride * 4;
    mode.x_resolution = i->width;
    mode.y_resolution = i->height;
    mode.bits_per_pixel = 32;
    mode.memory_model = VMEM_RGB;
    mode.red_mask_size = mode.linear_red_mask_size = 8;
    mode.blue_mask_size = mode.linear_blue_mask_size = 8;
    mode.green_mask_size = mode.linear_green_mask_size = 8;
    mode.reserved_mask_size = mode.linear_reserved_mask_size = 8;
    mode.red_field_position = mode.linear_red_field_position = i->format ? 16 : 0;
    mode.blue_field_position = mode.linear_blue_field_position = i->format ? 0 : 16;
    mode.green_field_position = mode.linear_green_field_position = 8;
    mode.reserved_field_position = mode.linear_reserved_field_position = 24;
    mode.phys_base = m->address;
    trace("GOP ready\r\n");
    return m->address;
}

static void region(unsigned *count, uint64_t start, uint64_t end, unsigned type)
{
    if (end <= start)
        return;
    uint64_t length = end - start;
    ranges[(*count)++] = (struct Range){20, start, start >> 32, length, length >> 32, type};
}

static unsigned translateMap(uint64_t bytes, uint64_t stride, uint64_t low, uint64_t high)
{
    unsigned count = 0;
    int found = 0;
    for (uint64_t off = 0; off < bytes; off += stride)
    {
        const Descriptor *d = (const Descriptor *)((uint8_t *)memory + off);
        uint64_t start = d->start, end = start + d->pages * PAGE;
        /* The kernel finds its early allocator in RAM following Kickstart.
           Keep any neighbouring EFI loader pages reserved. */
        if (d->type == 2 && start <= low && end >= high)
        {
            region(&count, start, low, 2);
            region(&count, low, high, 1);
            found = 1;
            region(&count, high, end, 2);
        }
        else
        {
            unsigned type = 2;
            switch (d->type)
            {
            case 3:
            case 4:
            case 7:
                type = 1;
                break;
            case 9:
                type = 3;
                break;
            case 10:
                type = 4;
                break;
            }
            region(&count, start, end, type);
        }
    }
    return found ? count : 0;
}

static _Noreturn void stopped(void)
{
    trace("AROS EFI: exit failed\r\n");
    for (;;)
        __asm__ volatile("cli; hlt");
}

static Status finish(void *handle, const Services *bs, struct Transition *t,
                     kernel_entry_fun_t entry, struct TagItem *tags, uint64_t low,
                     uint64_t high)
{
    for (unsigned retry = 0; retry < 3; retry++)
    {
        uint64_t bytes = sizeof(memory), key, stride;
        uint32_t version;
        Status s = bs->map(&bytes, memory, &key, &stride, &version);
        if (s || stride < sizeof(Descriptor) || bytes % stride)
        {
            if (retry)
                stopped();
            return s ? s : ERROR(2);
        }
        unsigned count = translateMap(bytes, stride, low, high);
        if (!count)
        {
            if (retry)
                stopped();
            return ERROR(1);
        }
        tags[0].ti_Data = count * sizeof(*ranges);
        s = bs->exitBoot(handle, key);
        if (!s)
        {
            trace("AROS EFI: direct x64 entry\r\n");
            handoff(entry, tags, t->pml4, t->gdt);
        }
        if (s != ERROR(2))
            stopped();
    }
    stopped();
}

static Status launch(void *handle, const System *table, struct ELFNode *first,
                     uint64_t *arena)
{
    const Services *bs = table->boot;
    unsigned long ro, rw, bss;
    if (!GetKernelSize(first, &ro, &rw, &bss) || !ro || ro > ARENA * 4 || rw > ARENA * 4 ||
        bss > ARENA)
        return ERROR(1);
    uint64_t low = MAX_ADDRESS, base = MAX_ADDRESS;
    /* Allow for debug record alignment and 4 MiB of early kernel allocations. */
    uint64_t pages = PAGES(rw) + PAGES(ro) + 1 + PAGES(4u << 20);
    uint64_t temporary = PAGES(sizeof(struct Transition) + bss);
    Status s = bs->allocate(1, 2, temporary, &base);
    if (s)
        return s;
    struct Transition *t = (struct Transition *)base;
    setup(t);
    s = bs->allocate(1, 2, pages, &low);
    if (!s)
    {
        void *code = (void *)(low + PAGES(rw) * PAGE);
        void *end = NULL;
        char *tracker = (char *)(t + 1);
        kernel_entry_fun_t entry = NULL;
        struct ELF_ModuleInfo *debug = NULL;
        uint64_t fb = video(bs);
        s = ERROR(1);
        if (fb && LoadKernel(first, code, (void *)low, tracker, 8, &end, &entry, &debug) &&
            entry)
        {
            struct TagItem tags[] = {{KRN_MMAPLength, 0},
                                     {KRN_MMAPAddress, (IPTR)ranges},
                                     {KRN_KernelBase, (IPTR)code},
                                     {KRN_KernelLowest, low},
                                     {KRN_KernelHighest, (IPTR)end},
                                     {KRN_KernelBss, (IPTR)tracker},
                                     {KRN_DebugInfo, (IPTR)debug},
                                     {KRN_GDT, (IPTR)t->gdt},
                                     {KRN_PL4, base},
                                     {KRN_ProtAreaStart, base},
                                     {KRN_ProtAreaEnd, (IPTR)t->mirror},
                                     {KRN_BootLoader, (IPTR) "AROS EFI"},
                                     {KRN_CmdLine, (IPTR)config->args},
                                     {KRN_EFISystemTable, (IPTR)table},
                                     {KRN_VBEModeInfo, (IPTR)&mode},
                                     {KRN_FBAddr, fb},
                                     {TAG_DONE, 0}};
            /* LoadKernel copied the sections and debug records. */
            if (!bs->release(*arena, ARENA / PAGE))
                *arena = 0;
            s = finish(handle, bs, t, entry, tags, low, low + pages * PAGE);
        }
        bs->release(low, pages);
    }
    bs->release(base, temporary);
    return s;
}

Status efi_main(void *handle, const System *table)
{
    const Services *bs = table->boot;
    Image *img;
    FS *fs;
    File *root;
    uint64_t arena = MAX_ADDRESS;
    struct ELFNode *first = NULL;
    trace("AROS EFI x64\r\n");
    Status s = bs->protocol(handle, &loaded, (void **)&img);
    if (s || (s = bs->protocol(img->device, &volume, (void **)&fs)) ||
        (s = fs->root(fs, &root)))
        return s;
#ifdef AROS_SHARED_ESP
    /* Never use a different installation's configuration on a shared ESP. */
    static const uint16_t dir[] = {'E', 'F', 'I', '\\', 'A', 'R', 'O', 'S', 0};
    File *vendor;
    s = root->openFile(root, &vendor, dir, 1, 0);
    root->close(root);
    if (s)
        return s;
    root = vendor;
    trace("AROS EFI: shared ESP\r\n");
#endif
    const char *error = readConfig(root);
    if (error)
    {
        root->close(root);
        trace("AROS EFI: aros.cfg: ");
        trace(error);
        trace("\r\nAROS EFI: load failed\r\n");
        return ERROR(1);
    }
    if (!bootMenuReady(&menu))
    {
        root->close(root);
        return ERROR(2);
    }
    config = selectBoot(table, &menu);
    s = bs->allocate(1, 2, ARENA / PAGE, &arena);
    if (s)
    {
        root->close(root);
        return s;
    }
    uint64_t pos = arena;
    for (unsigned i = 0; i < config->count; i++)
    {
        const char *name = config->files[i];
        trace(name);
        trace("\r\n");
        uint64_t len;
        s = readFile(bs, root, name, (uint8_t *)pos, arena + ARENA - pos, &len);
        if (s)
            break;
        first = addFile(config->files[i], (uint8_t *)pos, len);
        if (!first)
        {
            s = ERROR(1);
            break;
        }
        pos = (pos + len + PAGE - 1) & ~(uint64_t)(PAGE - 1);
    }
    root->close(root);
    if (!s)
    {
        s = launch(handle, table, first, &arena);
    }
    if (arena)
        bs->release(arena, ARENA / PAGE);
    trace("AROS EFI: load failed\r\n");
    return s;
}
