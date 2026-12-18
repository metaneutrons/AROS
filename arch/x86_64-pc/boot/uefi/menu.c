/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    PC boot menu using the UEFI text console and a periodic timer.
*/
#include "config.h"
#include "efi.h"
#include <string.h>

struct Key
{
    uint16_t scan, ch;
};

struct Input
{
    void *reset;
    Status (*readKey)(struct Input *, struct Key *);
    void *ready;
};

struct Output
{
    void *reset;
    Status (*write)(struct Output *, const uint16_t *);
    void *test, *query, *mode;
    Status (*color)(struct Output *, uint64_t);
    Status (*clear)(struct Output *);
    Status (*position)(struct Output *, uint64_t, uint64_t);
    Status (*cursor)(struct Output *, uint8_t);
};

_Static_assert(offsetof(struct Input, reset) == 0, "Input.reset");
_Static_assert(offsetof(struct Input, readKey) == 8, "Input.readKey");
_Static_assert(offsetof(struct Input, ready) == 16, "Input.ready");

_Static_assert(offsetof(struct Output, reset) == 0, "Output.reset");
_Static_assert(offsetof(struct Output, write) == 8, "Output.write");
_Static_assert(offsetof(struct Output, test) == 16, "Output.test");
_Static_assert(offsetof(struct Output, query) == 24, "Output.query");
_Static_assert(offsetof(struct Output, mode) == 32, "Output.mode");
_Static_assert(offsetof(struct Output, color) == 40, "Output.color");
_Static_assert(offsetof(struct Output, clear) == 48, "Output.clear");
_Static_assert(offsetof(struct Output, position) == 56, "Output.position");
_Static_assert(offsetof(struct Output, cursor) == 64, "Output.cursor");

enum
{
    UP = 1,
    DOWN,
    RIGHT,
    LEFT,
    HOME,
    END,
    INSERT,
    DELETE_KEY,
    ESCAPE = 23
};

#define WIDTH 68
#define NORMAL 0x07
#define TITLE 0x0b
#define SELECTED 0x70
#define SECOND 10000000ULL

static uint8_t edited[CONFIG_LIMIT + 1];

static void writeText(struct Output *out, const char *text, unsigned padding)
{
    uint16_t line[WIDTH + 1];
    unsigned n = 0;
    while (*text && n < WIDTH)
    {
        line[n++] = *text == '\t' ? ' ' : (uint8_t)*text;
        text++;
    }
    while (n < padding && n < WIDTH)
        line[n++] = ' ';
    line[n] = 0;
    out->write(out, line);
}

static void print(struct Output *out, const char *text)
{
    writeText(out, text, 0);
}

static void countdown(struct Output *out, unsigned seconds)
{
    uint16_t digits[] = {'0' + seconds / 100, '0' + seconds / 10 % 10, '0' + seconds % 10, 0};
    print(out, "\r      Starting in ");
    out->write(out, digits + (seconds < 10 ? 2 : seconds < 100 ? 1 : 0));
    print(out, " s   ");
}

static void draw(struct Output *out, const struct BootMenu *menu, unsigned seconds)
{
    out->color(out, NORMAL);
    out->clear(out);
    out->color(out, TITLE);
    print(out, "\r\n\r\n");
    print(out, "      AROS  /  Boot menu                               x86-64 UEFI");
    print(out, "\r\n\r\n");
    for (unsigned i = 0; i < menu->count; i++)
    {
        int active = i == menu->selected;
        print(out, "      ");
        out->color(out, active ? SELECTED : NORMAL);
        print(out, active ? " > " : "   ");
        writeText(out, menu->entries[i].title, 61);
        out->color(out, NORMAL);
        print(out, "\r\n");
    }
    print(out, "\r\n      ");
    print(out, menu->entries[menu->selected].args);
    out->color(out, TITLE);
    print(out, "\r\n\r\n      Up/Down  Select     Enter  Boot     E  Edit arguments\r\n\r\n");
    if (seconds)
        countdown(out, seconds);
}

static void editKey(struct Key key, size_t *pos, size_t *length)
{
    size_t i = *pos;
    size_t n = *length;
    switch (key.scan)
    {
    case LEFT:
        if (i)
            i--;
        break;
    case RIGHT:
        if (i < n)
            i++;
        break;
    case HOME:
        i = 0;
        break;
    case END:
        i = n;
        break;
    case DELETE_KEY:
        if (i < n)
        {
            memmove(edited + i, edited + i + 1, n - i);
            n--;
        }
        break;
    default:
        if (key.ch == 8 && i)
        {
            memmove(edited + i - 1, edited + i, n - i + 1);
            i--;
            n--;
        }
        else if (key.ch >= 32 && key.ch <= 126 && n < CONFIG_LIMIT)
        {
            memmove(edited + i + 1, edited + i, n - i + 1);
            edited[i++] = key.ch;
            n++;
        }
    }
    *pos = i;
    *length = n;
}

static int edit(const System *table, struct BootConfig *entry)
{
    struct Output *out = table->output;
    struct Input *input = table->input;
    size_t length = 0;
    while (entry->args[length])
    {
        edited[length] = entry->args[length];
        length++;
    }
    edited[length] = 0;
    size_t pos = length;
    out->clear(out);
    print(out, "\r\n   Kernel arguments  /  this boot only\r\n\r\n");
    print(out, "   Enter  Boot     Esc  Cancel     Left/Right  Move     Home/End");
    out->color(out, NORMAL);
    out->cursor(out, 1);
    trace("AROS EFI: editor\r\n");
    for (;;)
    {
        size_t start = pos < WIDTH ? 0 : pos - WIDTH + 1;
        out->position(out, 3, 5);
        writeText(out, (const char *)edited + start, WIDTH);
        out->position(out, 3 + pos - start, 5);
        struct Key key;
        uint64_t index;
        if (table->boot->wait(1, &input->ready, &index))
            return 0;
        if (input->readKey(input, &key))
            continue;
        if (key.scan == ESCAPE || key.ch == 27)
            return 0;
        if (key.ch == '\r')
        {
            entry->args = (const char *)edited;
            return 1;
        }
        editKey(key, &pos, &length);
    }
}

static void choose(const System *table, struct BootMenu *menu, void *timer)
{
    struct Input *input = table->input;
    struct Output *out = table->output;
    void *events[] = {input->ready, timer};
    unsigned seconds = menu->timeout;
    out->cursor(out, 0);
    draw(out, menu, seconds);
    trace("AROS EFI: menu ready\r\n");
    for (;;)
    {
        uint64_t index;
        if (table->boot->wait(seconds ? 2 : 1, events, &index))
            break;
        if (index == 1)
        {
            if (!--seconds)
            {
                trace("AROS EFI: timeout\r\n");
                break;
            }
            countdown(out, seconds);
            continue;
        }
        struct Key key;
        if (input->readKey(input, &key))
            continue;
        /* Stop waiting for timer events after the first keystroke. */
        seconds = 0;
        if (key.ch == '\r')
            break;
        if (key.scan == UP)
            menu->selected = (menu->selected + menu->count - 1) % menu->count;
        if (key.scan == DOWN)
            menu->selected = (menu->selected + 1) % menu->count;
        if (key.ch == 'e' || key.ch == 'E')
        {
            if (edit(table, &menu->entries[menu->selected]))
                break;
            out->cursor(out, 0);
            trace("AROS EFI: edit cancelled\r\n");
        }
        draw(out, menu, seconds);
    }
    out->color(out, NORMAL);
    out->clear(out);
    out->cursor(out, 1);
}

struct BootConfig *selectBoot(const System *table, struct BootMenu *menu)
{
    const Services *bs = table->boot;
    void *timer;
    /* EVT_TIMER, TPL_APPLICATION. Without a usable console or timer the
       default must still boot unattended. */
    if (menu->timeout && table->input && table->input->ready && table->output &&
        !bs->createEvent(0x80000000u, 4, NULL, NULL, &timer))
    {
        if (!bs->setTimer(timer, 1, SECOND))
            choose(table, menu, timer);
        bs->closeEvent(timer);
    }
    return &menu->entries[menu->selected];
}
