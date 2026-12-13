/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
/* Source-bound portable dispatch tests; no AROS libraries or USB device. */
#include "service_fake.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    struct rd_screen screen = {0};
    struct rd_files files = {0};
    struct rd_service s = {.screen = &screen, .files = &files};
    uint8_t in[1024] = {0}, out[RD_DATA_MAX];
    size_t n;
    const char *bad[] = {"/",      "/a",    "a/",  "a//b", ".",  "..",
                         "a/../b", "SYS:x", "a:b", "a\\b", "a\n"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i)
    {
        assert(!rd_valid_relative(bad[i]));
    }
    assert(rd_valid_relative("") && rd_valid_relative("prefs/net/file") &&
           rd_valid_relative("x..y"));
    char large[RD_PATH_MAX + 1];
    memset(large, 'a', sizeof(large));
    large[sizeof(large) - 1] = 0;
    assert(!rd_valid_relative(large));
    out[0] = 0xa5;
    assert(rd_service_execute(&s, RD_STATUS, NULL, 0, out, 8, NULL) == RD_BAD_REQUEST);
    assert(rd_service_execute(&s, RD_STATUS, NULL, 0, out, 7, &n) == RD_LIMIT &&
           n == 0 && out[0] == 0xa5);
    assert(rd_service_execute(&s, RD_STAT, (const uint8_t *)"file", 5, out, 211, &n) ==
           RD_LIMIT && n == 0 && out[0] == 0xa5);
    assert(rd_service_execute(&s, RD_STATUS, NULL, 0, out, 8, &n) == RD_OK && n == 8 &&
           rd_u32(out) == 5);
    assert(rd_service_execute(&s, RD_CLICK, in, 12, out, sizeof(out), &n) == RD_DENIED &&
           screen.clicks == 0);
    s.mouse = true;
    assert(rd_service_execute(&s, RD_CLICK, in, 12, out, sizeof(out), &n) == RD_BAD_REQUEST &&
           screen.clicks == 0);
    rd_put32(in + 8, 1);
    assert(rd_service_execute(&s, RD_CLICK, in, 12, out, sizeof(out), &n) == RD_OK &&
           screen.clicks == 1);
    memset(in, 0, sizeof(in));
    assert(rd_service_execute(&s, RD_CAPTURE, in, 16, out, sizeof(out), &n) ==
           RD_OK && n == 20);
    uint32_t id = rd_u32(out);
    assert(id && rd_u32(out + 4) == 6 &&
           rd_u32(out + 16) == rd_crc((const uint8_t *)"RGBRGB", 6));
    rd_put32(in, id);
    rd_put32(in + 4, 1);
    rd_put32(in + 8, 4);
    assert(rd_service_execute(&s, RD_CAPTURE, in, 16, out, 19, &n) == RD_LIMIT &&
           n == 0 && s.snapshot_id == id);
    assert(rd_service_execute(&s, RD_CHUNK, in, 12, out, 3, &n) == RD_LIMIT && n == 0);
    assert(rd_service_execute(&s, RD_CHUNK, in, 12, out, 4, &n) == RD_OK && n == 4 &&
           !memcmp(out, "GBRG", 4));
    rd_put32(in + 4, UINT32_MAX);
    assert(rd_service_execute(&s, RD_CHUNK, in, 12, out, sizeof(out), &n) == RD_LIMIT);
    rd_put32(in, id + 1);
    assert(rd_service_execute(&s, RD_RELEASE, in, 4, out, sizeof(out), &n) == RD_CHANGED);
    screen.status = RD_IO;
    memset(in, 0, 16);
    assert(rd_service_execute(&s, RD_CAPTURE, in, 16, out, sizeof(out), &n) == RD_IO &&
           s.snapshot_id == id && s.snapshot.data);
    assert(rd_service_execute(&s, RD_STAT, (const uint8_t *)"file", 5, out, sizeof(out), &n) ==
               RD_OK &&
           n == 212);
    assert(rd_u32(out) == 0xfacebeefu && (int32_t)rd_u32(out + 8) == -3 &&
           (int32_t)rd_u32(out + 12) == -20);
    assert(!strcmp((char *)out + 132, "comment"));
    assert(rd_service_execute(&s, RD_STAT, (const uint8_t *)"file", 4, out, sizeof(out), &n) ==
           RD_BAD_REQUEST);
    assert(rd_service_execute(&s, RD_STAT, (const uint8_t *)"a\0b\0", 4, out, sizeof(out), &n) ==
           RD_BAD_REQUEST);
    static const uint8_t invalid[] = "\0\0\0\0\0\0\0\0SYS:file";
    assert(rd_service_execute(&s, RD_READ, invalid, sizeof(invalid), out, sizeof(out), &n) ==
           RD_BAD_REQUEST &&
           files.reads == 0);
    static const uint8_t valid[] = "\0\0\0\0\0\0\0\0file";
    assert(rd_service_execute(&s, RD_READ, valid, sizeof(valid), out, sizeof(out), &n) ==
           RD_OK &&
           files.reads == 1 && rd_u32(out + 4) == 0 && rd_u32(out + 16) == 0);
    assert(rd_u32(out) != id);
    rd_put32(in, rd_u32(out));
    assert(rd_service_execute(&s, RD_RELEASE, in, 4, out, sizeof(out), &n) == RD_OK &&
           !s.snapshot.data);
    s.files = NULL;
    assert(rd_service_execute(&s, RD_STAT, (const uint8_t *)"file", 5, out, sizeof(out), &n) ==
           RD_DENIED);
    assert(rd_service_execute(&s, 100, NULL, 0, out, sizeof(out), &n) == RD_BAD_REQUEST);
    rd_service_clear(&s);
    puts("ARemOteS dispatch/path tests pass (fake backends)");
    return 0;
}
