#ifndef ESP32P4_JD9165_PROFILE_H
#define ESP32P4_JD9165_PROFILE_H
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Select a JD9165 command table and its scanout timing together.
*/

struct P4JD9165Profile
{
    const struct P4JD9165Cmd *commands;
    const unsigned int *count;
    unsigned int hbp;
    const char *name;
};

static const struct P4JD9165Profile jd9165_old = {
    krnP4JD9165InitOld, &krnP4JD9165InitOldCount, P4_BOARD_HBP_OLD, "v1"
};
static const struct P4JD9165Profile jd9165_new = {
    krnP4JD9165InitNew, &krnP4JD9165InitNewCount, P4_BOARD_HBP_NEW, "v2"
};

#ifdef P4_JD9165_AUTO
/*
 * Factory defaults observed on Guition Y boards (ESP32_P4_Launcher
 * issue 119). Read after the hardware reset, before either table writes
 * page 0x0a register 2. Restore the command page even on a failed read.
 */
static int jd9165_register(unsigned char page, unsigned char reg,
                           unsigned char *value)
{
    static const unsigned char unlock[] = { 0x49, 0x61, 0x02, 0x00 };
    const unsigned char zero = 0;
    int ok = krnP4DsiDcsWrite(0x30, &zero, 1) == P4_DSI_OK
          && krnP4DsiDcsWrite(0xf7, unlock, sizeof(unlock)) == P4_DSI_OK
          && krnP4DsiDcsWrite(0x30, &page, 1) == P4_DSI_OK
          && krnP4DsiDcsRead(reg, value, 1) == 1;

    return krnP4DsiDcsWrite(0x30, &zero, 1) == P4_DSI_OK && ok;
}

static const struct P4JD9165Profile *jd9165_probe(void)
{
    unsigned char first, second;

    if (!jd9165_register(0x01, 0x0d, &first)
        || !jd9165_register(0x0a, 0x02, &second))
        return 0;

    krnP4PutStr("[display] JD9165 factory ");
    krnP4PutHex32(first);
    krnP4PutStr(" ");
    krnP4PutHex32(second);
    krnP4PutStr("\n");

    if (first == 0xd8 && second == 0x6f)
        return &jd9165_old;
    if (first == 0x99 && second == 0x4f)
        return &jd9165_new;
    return 0;
}
#endif

static const struct P4JD9165Profile *jd9165_select(void)
{
#ifdef P4_JD9165_AUTO
    const struct P4JD9165Profile *profile = jd9165_probe();

    if (!profile || jd9165_probe() != profile)
        return 0;
    return profile;
#elif defined(P4_JC1060_PANEL_V1)
    return &jd9165_old;
#else
    return &jd9165_new;
#endif
}

static void jd9165_report(const struct P4JD9165Profile *profile)
{
    krnP4PutStr("[display] JD9165 panel ");
    krnP4PutStr(profile->name);
    krnP4PutStr(" HBP ");
    krnP4PutHex32(profile->hbp);
    krnP4PutStr("\n");
}

static const struct P4JD9165Cmd *jd9165_command(
    const struct P4JD9165Profile *profile, unsigned int index)
{
    if (index >= *profile->count)
        return 0;
    return &profile->commands[index];
}
#endif
