/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef P4_ESPFLASH_PROTOCOL_H
#define P4_ESPFLASH_PROTOCOL_H

#include <resources/flash.h>

/* Device commands used by ESPflash with pre-v2 firmware. */
#define P4EF_STATUS   0x7f30
#define P4EF_INSTALL  0x7f31
#define P4EF_CONFIRM  0x7f32

/* One complete ESP32-P4 app image, including the BSP linked into it. */
#define P4EF_APP_LIMIT 0x500000UL
#define P4EF_ESP_IMAGE_HEADER_BYTES 24
#define P4EF_ESP_IMAGE_SEGMENT_HEADER_BYTES 8
#define P4EF_ESP_IMAGE_MAX_SEGMENTS 16
#define P4EF_ESP_CHIP_ID 18

/* One application slot of the ESP32-C6 radio coprocessor. */
#define P4EF_C6_LIMIT 0x180000UL
#define P4EF_C6_CHIP_ID 13

#endif
