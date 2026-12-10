/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

/* flash.resource synchronous A/B update and NVS ABI for ESP32-P4. */
#ifndef RESOURCES_FLASH_H
#define RESOURCES_FLASH_H

#include <exec/types.h>

#define FLASH_BOOT_API_VERSION 2
#define FLASH_NVS_API_VERSION 3
#define FLASH_NVS_PROGRAM_ALIGNMENT 4UL
#define FLASH_NVS_ERASE_SIZE 4096UL

/* NVS reads, programs and erases return the byte count; failures return -1.
 * Program offsets and lengths are four-byte aligned; erase offsets and lengths
 * are aligned to FLASH_NVS_ERASE_SIZE. A read-only open stays read-only even
 * when the partition itself permits writes. Only one handle per region may be
 * open at a time. */

#define P4EF_HEADER_BYTES 128
#define P4EF_ID_BYTES 32
#define P4EF_KERNEL_LIMIT 0x80000UL
#define P4EF_BSP_LIMIT 0x400000UL

#define P4EF_NEW       0
#define P4EF_PENDING   1
#define P4EF_VALID     2
#define P4EF_INVALID   3
#define P4EF_ABORTED   4

struct P4ESPflashStatus
{
    ULONG slot;
    ULONG state;
    UBYTE id[P4EF_ID_BYTES];
};

struct P4ESPflashImage
{
    const UBYTE *core;
    ULONG core_bytes;
    const UBYTE *bsp;
    ULONG bsp_bytes;
};

#endif
