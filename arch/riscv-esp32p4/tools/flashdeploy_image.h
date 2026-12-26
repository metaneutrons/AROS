/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Checks of ESP application images, free of AROS calls.
*/

#ifndef P4_FLASHDEPLOY_IMAGE_H
#define P4_FLASHDEPLOY_IMAGE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "flashdeploy_protocol.h"

#define P4FD_IMAGE_HASH_BYTES 32u

/* esp_app_desc_t is the start of the first segment. */
#define P4FD_APP_DESC_OFFSET \
    (P4FD_ESP_IMAGE_HEADER_BYTES + P4FD_ESP_IMAGE_SEGMENT_HEADER_BYTES)
#define P4FD_APP_DESC_BYTES 256u
#define P4FD_APP_DESC_MAGIC UINT32_C(0xabcd5432)
#define P4FD_APP_DESC_TEXT_BYTES 32u

/* Returns nonzero when the SHA-256 of bytes equals expected. */
typedef int (*p4fd_hash_check)(const uint8_t *bytes, size_t size,
                               const uint8_t *expected);

static uint32_t p4fd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* One complete image for chip_id with a valid checksum and SHA-256 trailer. */
static int p4fd_valid_image(const uint8_t *image, size_t size, size_t limit,
                            uint16_t chip_id, p4fd_hash_check hash_check)
{
    size_t cursor = P4FD_ESP_IMAGE_HEADER_BYTES;
    size_t end;
    uint8_t checksum = 0xef;
    unsigned segment;

    if (!image || size < P4FD_ESP_IMAGE_HEADER_BYTES +
            P4FD_ESP_IMAGE_SEGMENT_HEADER_BYTES + 1u + P4FD_IMAGE_HASH_BYTES ||
        size > limit || image[0] != 0xe9u || !image[1] ||
        image[1] > P4FD_ESP_IMAGE_MAX_SEGMENTS ||
        image[12] != (chip_id & 0xffu) || image[13] != chip_id >> 8 ||
        image[23] != 1u)
        return 0;

    for (segment = 0u; segment < image[1]; ++segment)
    {
        size_t length, i;

        if (cursor > size || size - cursor < P4FD_ESP_IMAGE_SEGMENT_HEADER_BYTES)
            return 0;
        length = p4fd_le32(image + cursor + 4u);
        if (!length ||
            length > size - cursor - P4FD_ESP_IMAGE_SEGMENT_HEADER_BYTES)
            return 0;
        cursor += P4FD_ESP_IMAGE_SEGMENT_HEADER_BYTES;
        for (i = 0u; i < length; ++i)
            checksum ^= image[cursor + i];
        cursor += length;
    }

    /* cursor is at most limit, so the padding cannot wrap. */
    end = (cursor + 1u + 15u) & ~(size_t)15u;
    return end <= size && image[end - 1u] == checksum &&
           size - end == P4FD_IMAGE_HASH_BYTES &&
           hash_check(image, end, image + end);
}

/* Copies a text field of the application description. Refuses fields that
 * are empty, unterminated or not printable. */
static int p4fd_app_text(const uint8_t *field, char *text)
{
    unsigned i;

    for (i = 0u; i < P4FD_APP_DESC_TEXT_BYTES && field[i]; ++i)
    {
        if (field[i] < 0x21u || field[i] > 0x7eu)
            return 0;
        text[i] = (char)field[i];
    }
    if (!i || i == P4FD_APP_DESC_TEXT_BYTES)
        return 0;
    text[i] = 0;
    return 1;
}

/* The C6 serves the radio over SDIO, and an update needs that link. Any other
 * application would leave a board that only a serial adapter can restore.
 * ESP-Hosted 3 names its coprocessor builds eh_cp_*, 2.x network_adapter.
 * Call after p4fd_valid_image. */
static int p4fd_hosted_firmware(const uint8_t *image, size_t size,
                                char *project, char *version)
{
    const uint8_t *desc = image + P4FD_APP_DESC_OFFSET;

    return size >= P4FD_APP_DESC_OFFSET + P4FD_APP_DESC_BYTES &&
           p4fd_le32(image + P4FD_ESP_IMAGE_HEADER_BYTES + 4u) >=
               P4FD_APP_DESC_BYTES &&
           p4fd_le32(desc) == P4FD_APP_DESC_MAGIC &&
           p4fd_app_text(desc + 16u, version) &&
           p4fd_app_text(desc + 48u, project) &&
           (!strncmp(project, "eh_cp_", 6u) ||
            !strcmp(project, "network_adapter"));
}

#endif
