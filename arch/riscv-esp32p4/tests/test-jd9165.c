/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Exercise the production JD9165 selector with a scripted DSI bus.
*/
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define P4_DSI_OK 0
#if !defined(P4_JC1060_PANEL_V1) && !defined(P4_JC1060_PANEL_V2)
#define P4_JD9165_AUTO 1
#define P4_JC1060_PANEL_V2 1
#endif
#include "../board/jc1060p470c.h"

struct P4JD9165Cmd
{
    unsigned char cmd;
};
static const struct P4JD9165Cmd krnP4JD9165InitOld[51] = {{1}};
static const struct P4JD9165Cmd krnP4JD9165InitNew[60] = {{2}};
static const unsigned int krnP4JD9165InitOldCount = 51;
static const unsigned int krnP4JD9165InitNewCount = 60;

static void krnP4PutStr(const char *text)
{
    (void)text;
}
static void krnP4PutHex32(unsigned int value)
{
    (void)value;
}

#ifdef P4_JD9165_AUTO
static unsigned int page, reads, transfers, fail_at, last_page_zero;
static unsigned int values[4];
static int read_result;

static int krnP4DsiDcsWrite(unsigned char cmd, const unsigned char *data,
                            unsigned int count)
{
    static const unsigned char key[] = {0x49, 0x61, 0x02, 0x00};

    last_page_zero = cmd == 0x30 && count == 1 && data[0] == 0;
    if (++transfers == fail_at)
        return -1;
    if (cmd == 0x30)
    {
        assert(count == 1);
        page = data[0];
    }
    else
    {
        assert(cmd == 0xf7 && page == 0 && count == sizeof(key));
        assert(memcmp(data, key, sizeof(key)) == 0);
    }
    return P4_DSI_OK;
}

static int krnP4DsiDcsRead(unsigned char reg, unsigned char *out, unsigned int want)
{
    assert(reads < 4 && want == 1);
    assert(page == (reads % 2 ? 10 : 1));
    assert(reg == (reads % 2 ? 2 : 13));
    last_page_zero = 0;
    if (++transfers == fail_at)
        return read_result;
    *out = values[reads++];
    return 1;
}

#endif

#include "../kernel/jd9165_profile.h"

static void check_profile(const struct P4JD9165Profile *p, unsigned int old)
{
    assert(p);
    jd9165_report(p);
    assert(p->hbp == (old ? 160 : 136));
    assert(strcmp(p->name, old ? "v1" : "v2") == 0);
    const struct P4JD9165Cmd *commands = old ? krnP4JD9165InitOld : krnP4JD9165InitNew;
    unsigned int length = old ? 51 : 60;

    assert(commands[0].cmd == (old ? 1 : 2));
    for (unsigned int i = 0; i < length; ++i)
        assert(jd9165_command(p, i) == &commands[i]);
    assert(!jd9165_command(p, length));
}

#ifdef P4_JD9165_AUTO

static const struct P4JD9165Profile *run(unsigned int fail, int result)
{
    reads = transfers = last_page_zero = 0;
    page = 0;
    fail_at = fail;
    read_result = result;
    const struct P4JD9165Profile *p = jd9165_select();
    assert(last_page_zero);
    if (p)
        assert(transfers == 20 && reads == 4 && page == 0);
    return p;
}

int main(void)
{
    for (unsigned int pair = 0; pair <= 0xffff; ++pair)
    {
        values[0] = values[2] = pair >> 8;
        values[1] = values[3] = pair & 255;
        const struct P4JD9165Profile *p = run(0, 0);
        if (pair == 0xd86f)
            check_profile(p, 1);
        else if (pair == 0x994f)
            check_profile(p, 0);
        else
            assert(!p);
    }
    values[0] = 0x99;
    values[1] = 0x4f;
    values[2] = 0xd8;
    values[3] = 0x6f;
    const struct P4JD9165Profile *result = run(0, 0);
    assert(!result);
    values[2] = values[0];
    values[3] = values[1];
    for (unsigned int i = 1; i <= 20; ++i)
    {
        result = run(i, -4);
        assert(!result);
        result = run(i, 0);
        assert(!result);
    }
    puts("PASS 65536 signatures, inconsistent pair, transfer faults and page cleanup");
    return 0;
}
#else
int main(void)
{
    const struct P4JD9165Profile *p = jd9165_select();
#ifdef P4_JC1060_PANEL_V1
    check_profile(p, 1);
#else
    check_profile(p, 0);
#endif
    puts("PASS fixed panel without DSI reads");
    return 0;
}
#endif
