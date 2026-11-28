/* Test-only DOS TSR: KEYPLAY plus a scripted mouse. It replaces INT 33h with
   a minimal driver (reset, show/hide, status, CuteMouse wheel query) and,
   from the timer tick, performs each step once its screen cue is visible:
     attr|visible text|absent text|ACTION
   ACTION is K:hex (BIOS key), C:x,y (left click), D:x,y (double click),
   R:x,y (right click), M:x,y (move), W:+n / W:-n (wheel) or S:0,0
   (snapshot the text screen; MOUSPLAY /DUMP FILE saves it later). Cells are
   0-based text columns and rows. A press is held until the program has
   polled it, so slow screens cannot miss a click. The handlers never call
   DOS, allocate memory or write a disk. */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STEPS 96

typedef struct {
    char present[64], absent[40];
    unsigned char attr, kind, x, y;
    int value;
} Step;

static Step steps[MAX_STEPS];
static volatile unsigned current, count;
static volatile unsigned buttons, mx, my, reads, phase, ticks;
static volatile int wheel;
static unsigned short snapshot[2000];
static void(__interrupt __far *previous_timer)(void);

static int visible(const char *text, unsigned attr)
{
    volatile unsigned short __far *screen = MK_FP(0xb800, 0);
    unsigned cell, i;

    for (cell = 0; cell < 2000; cell++) {
        for (i = 0; text[i]; i++) {
            if (cell % 80 + i >= 80 || (screen[cell + i] & 255) != (unsigned char)text[i] ||
                (attr && (screen[cell + i] >> 8) != attr))
                break;
        }
        if (!text[i])
            return 1;
    }
    return 0;
}

static void __interrupt __far mouse(union INTPACK r)
{
    switch (r.w.ax) {
    case 0:
        r.w.ax = 0xffff;
        r.w.bx = 2;
        break;
    case 3:
        r.w.bx = buttons | ((unsigned)(wheel & 255) << 8);
        r.w.cx = mx * 8;
        r.w.dx = my * 8;
        wheel = 0;
        reads++;
        break;
    case 0x11:
        r.w.ax = 0x574d;
        r.w.cx = 1;
        break;
    case 0x4d50: /* private: where is the snapshot? */
        r.w.ax = 0x504d;
        r.w.es = FP_SEG(snapshot);
        r.w.dx = FP_OFF(snapshot);
        break;
    }
}

/* Press/release phases: each waits for at least two ticks and one status
   read; the final pause keeps separate clicks from forming a double click. */
static void __interrupt __far timer(void)
{
    volatile unsigned short __far *head = MK_FP(0x40, 0x1a);
    volatile unsigned short __far *tail = MK_FP(0x40, 0x1c);
    volatile unsigned char __far *mode = MK_FP(0x40, 0x49);
    Step *step = &steps[current];

    ticks++;
    if (current >= count || *mode != 3) {
        _chain_intr(previous_timer);
    }
    if (phase) {
        unsigned presses = step->kind == 'D' ? 2 : 1;

        if (ticks < 2 || !reads)
            _chain_intr(previous_timer);
        if (phase < presses * 2) {
            /* odd phases hold a press, even phases a release */
            phase++;
            buttons = phase % 2 ? (step->kind == 'R' ? 2 : 1) : 0;
            ticks = reads = 0;
        } else if (ticks >= 10) {
            phase = 0;
            current++;
        }
        _chain_intr(previous_timer);
    }
    if (*head != *tail || !visible(step->present, step->attr) ||
        (step->absent[0] && visible(step->absent, 0)))
        _chain_intr(previous_timer);
    if (step->kind == 'K') {
        unsigned next = *tail + 2;

        if (next >= 0x3e)
            next = 0x1e;
        *(volatile unsigned short __far *)MK_FP(0x40, *tail) = (unsigned)step->value;
        *tail = next;
        current++;
    } else if (step->kind == 'W') {
        wheel = step->value;
        current++;
    } else if (step->kind == 'S') {
        _fmemcpy(snapshot, MK_FP(0xb800, 0), sizeof(snapshot));
        current++;
    } else if (step->kind == 'M') {
        mx = step->x;
        my = step->y;
        current++;
    } else {
        mx = step->x;
        my = step->y;
        buttons = step->kind == 'R' ? 2 : 1;
        phase = 1;
        ticks = reads = 0;
    }
    _chain_intr(previous_timer);
}

int main(int argc, char **argv)
{
    FILE *file;
    char line[256], *present, *absent, *action, *end;
    unsigned paragraphs, x, y;
    int value;

    if (argc == 3 && !stricmp(argv[1], "/DUMP")) {
        union REGS r;
        struct SREGS sr;
        static unsigned short copy[2000];

        segread(&sr);
        r.x.ax = 0x4d50;
        int86x(0x33, &r, &r, &sr);
        if (r.x.ax != 0x504d || !(file = fopen(argv[2], "wb")))
            return 1;
        _fmemcpy(copy, MK_FP(sr.es, r.x.dx), sizeof(copy));
        fwrite(copy, sizeof(copy), 1, file);
        return fclose(file) != 0;
    }
    if (argc != 2 || !(file = fopen(argv[1], "r"))) {
        puts("Usage: MOUSPLAY script (attr|visible text|absent text|action)");
        return 1;
    }
    while (fgets(line, sizeof(line), file)) {
        Step *step = &steps[count];

        line[strcspn(line, "\r\n")] = 0;
        if (count == MAX_STEPS || !(present = strchr(line, '|')) ||
            !(absent = strchr(present + 1, '|')) || !(action = strchr(absent + 1, '|')))
            goto invalid;
        *present++ = *absent++ = *action++ = 0;
        step->attr = (unsigned char)strtoul(line, &end, 16);
        if (*end || !*present || strlen(present) >= sizeof(step->present) ||
            strlen(absent) >= sizeof(step->absent) || action[1] != ':')
            goto invalid;
        strcpy(step->present, present);
        strcpy(step->absent, absent);
        step->kind = (unsigned char)action[0];
        if (step->kind == 'K') {
            step->value = (int)strtoul(action + 2, &end, 16);
            if (*end || !step->value)
                goto invalid;
        } else if (step->kind == 'W') {
            value = atoi(action + 2);
            if (!value || value < -8 || value > 8)
                goto invalid;
            step->value = value;
        } else if (strchr("CDRMS", step->kind) && sscanf(action + 2, "%u,%u", &x, &y) == 2 &&
                   x < 80 && y < 25) {
            step->x = (unsigned char)x;
            step->y = (unsigned char)y;
        } else {
            goto invalid;
        }
        count++;
    }
    if (ferror(file) || !count)
        goto invalid;
    fclose(file);
    paragraphs = *(unsigned short __far *)MK_FP(_psp - 1, 3);
    if (paragraphs > 8192) {
        puts("MOUSPLAY resident allocation is unexpectedly large");
        return 1;
    }
    _dos_setvect(0x33, mouse);
    previous_timer = _dos_getvect(0x1c);
    _dos_setvect(0x1c, timer);
    _dos_keep(0, paragraphs);
invalid:
    fclose(file);
    puts("Invalid MOUSPLAY script");
    return 1;
}
