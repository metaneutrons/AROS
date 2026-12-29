/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Freestanding x64 firmware interfaces for the standalone PC loader.
*/
#ifndef AROS_PC_EFI_H
#define AROS_PC_EFI_H
#include <stdint.h>
#include <stddef.h>

typedef uint64_t Status;
typedef struct
{
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
} Guid;
typedef struct
{
    uint32_t type, pad;
    uint64_t start, virt, pages, attrs;
} Descriptor;
typedef struct File File;
struct File
{
    uint64_t revision;
    Status (*openFile)(File *, File **, const uint16_t *, uint64_t, uint64_t);
    Status (*close)(File *);
    void *remove;
    Status (*readFile)(File *, uint64_t *, void *);
    void *write;
    Status (*position)(File *, uint64_t *);
    Status (*seek)(File *, uint64_t);
};
typedef struct FS
{
    uint64_t revision;
    Status (*root)(struct FS *, File **);
} FS;
typedef struct
{
    uint32_t revision;
    void *parent, *systemTable, *device;
} Image;
typedef struct
{
    uint32_t version, width, height, format, masks[4], stride;
} ModeInfo;
typedef struct
{
    uint32_t count, current;
    ModeInfo *info;
    uint64_t length, address, bytes;
} Mode;
typedef struct
{
    void *query, *set, *blt;
    Mode *mode;
} Graphics;
typedef struct
{
    uint64_t header[3];
    void *tpl[2];
    Status (*allocate)(uint32_t, uint32_t, uint64_t, uint64_t *);
    Status (*release)(uint64_t, uint64_t);
    Status (*map)(uint64_t *, Descriptor *, uint64_t *, uint64_t *, uint32_t *);
    Status (*allocatePool)(uint32_t, uint64_t, void **);
    Status (*freePool)(void *);
    Status (*createEvent)(uint32_t, uint64_t, void *, void *, void **);
    Status (*setTimer)(void *, uint32_t, uint64_t);
    Status (*wait)(uint64_t, void **, uint64_t *);
    void *signal;
    Status (*closeEvent)(void *);
    void *other[4];
    Status (*protocol)(void *, const Guid *, void **);
    void *imageServices[9];
    Status (*exitBoot)(void *, uint64_t);
    void *misc[10];
    Status (*locate)(const Guid *, void *, void **);
} Services;
typedef struct
{
    uint64_t before[6];
    struct Input *input;
    void *outputHandle;
    struct Output *output;
    uint64_t after[3];
    Services *boot;
} System;

/* The x64 firmware tables are positional. Check reserved slots as well
 * as the methods that the loader calls. */
_Static_assert(sizeof(Guid) == 16, "EFI GUID");
_Static_assert(sizeof(Descriptor) == 40, "EFI memory descriptor prefix");

_Static_assert(offsetof(File, revision) == 0, "File.revision");
_Static_assert(offsetof(File, openFile) == 8, "File.openFile");
_Static_assert(offsetof(File, close) == 16, "File.close");
_Static_assert(offsetof(File, remove) == 24, "File.remove");
_Static_assert(offsetof(File, readFile) == 32, "File.readFile");
_Static_assert(offsetof(File, write) == 40, "File.write");
_Static_assert(offsetof(File, position) == 48, "File.position");
_Static_assert(offsetof(File, seek) == 56, "File.seek");

_Static_assert(offsetof(FS, revision) == 0, "FS.revision");
_Static_assert(offsetof(FS, root) == 8, "FS.root");

_Static_assert(offsetof(Image, revision) == 0, "Image.revision");
_Static_assert(offsetof(Image, parent) == 8, "Image.parent");
_Static_assert(offsetof(Image, systemTable) == 16, "Image.systemTable");
_Static_assert(offsetof(Image, device) == 24, "Image.device");

_Static_assert(offsetof(ModeInfo, version) == 0, "ModeInfo.version");
_Static_assert(offsetof(ModeInfo, width) == 4, "ModeInfo.width");
_Static_assert(offsetof(ModeInfo, height) == 8, "ModeInfo.height");
_Static_assert(offsetof(ModeInfo, format) == 12, "ModeInfo.format");
_Static_assert(offsetof(ModeInfo, masks) == 16, "ModeInfo.masks");
_Static_assert(offsetof(ModeInfo, stride) == 32, "ModeInfo.stride");

_Static_assert(offsetof(Mode, count) == 0, "Mode.count");
_Static_assert(offsetof(Mode, current) == 4, "Mode.current");
_Static_assert(offsetof(Mode, info) == 8, "Mode.info");
_Static_assert(offsetof(Mode, length) == 16, "Mode.length");
_Static_assert(offsetof(Mode, address) == 24, "Mode.address");
_Static_assert(offsetof(Mode, bytes) == 32, "Mode.bytes");

_Static_assert(offsetof(Graphics, query) == 0, "Graphics.query");
_Static_assert(offsetof(Graphics, set) == 8, "Graphics.set");
_Static_assert(offsetof(Graphics, blt) == 16, "Graphics.blt");
_Static_assert(offsetof(Graphics, mode) == 24, "Graphics.mode");

_Static_assert(offsetof(Services, header) == 0, "Services.header");
_Static_assert(offsetof(Services, tpl) == 24, "Services.tpl");
_Static_assert(offsetof(Services, allocate) == 40, "Services.allocate");
_Static_assert(offsetof(Services, release) == 48, "Services.release");
_Static_assert(offsetof(Services, map) == 56, "Services.map");
_Static_assert(offsetof(Services, allocatePool) == 64, "Services.allocatePool");
_Static_assert(offsetof(Services, freePool) == 72, "Services.freePool");
_Static_assert(offsetof(Services, createEvent) == 80, "Services.createEvent");
_Static_assert(offsetof(Services, setTimer) == 88, "Services.setTimer");
_Static_assert(offsetof(Services, wait) == 96, "Services.wait");
_Static_assert(offsetof(Services, signal) == 104, "Services.signal");
_Static_assert(offsetof(Services, closeEvent) == 112, "Services.closeEvent");
_Static_assert(offsetof(Services, other) == 120, "Services.other");
_Static_assert(offsetof(Services, protocol) == 152, "Services.protocol");
_Static_assert(offsetof(Services, imageServices) == 160, "Services.imageServices");
_Static_assert(offsetof(Services, exitBoot) == 232, "Services.exitBoot");
_Static_assert(offsetof(Services, misc) == 240, "Services.misc");
_Static_assert(offsetof(Services, locate) == 320, "Services.locate");

_Static_assert(offsetof(System, before) == 0, "System.before");
_Static_assert(offsetof(System, input) == 48, "System.input");
_Static_assert(offsetof(System, outputHandle) == 56, "System.outputHandle");
_Static_assert(offsetof(System, output) == 64, "System.output");
_Static_assert(offsetof(System, after) == 72, "System.after");
_Static_assert(offsetof(System, boot) == 96, "System.boot");

struct BootMenu;
struct BootConfig *selectBoot(const System *table, struct BootMenu *menu);
size_t unpackXZ(const Services *bs, const uint8_t *src, size_t bytes, uint8_t *dst,
                size_t room);
void trace(const char *s);
struct ELFNode *addFile(char *name, uint8_t *p, size_t bytes);
#endif
