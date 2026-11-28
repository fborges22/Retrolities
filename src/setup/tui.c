/* Retrolities Setup - text mode front end for DOS.
 *
 * The screen imitates a classic Windows installer in 80x25 text mode: a
 * blue backdrop fading to black, the product name in large slanted letters
 * with a drop shadow, and grey dialog boxes with a blue title bar, 3-D
 * border and shadow.  Drawing goes to an off-screen copy that is copied to
 * video memory in one go.  Keyboard (Tab, arrows, Space, Enter, Esc, Alt or
 * plain hot keys) and mouse (INT 33h) are supported.
 */
#include <ctype.h>
#include <dos.h>
#include <bios.h>
#include <i86.h>
#include "setup.h"
#include "ui.h"

#define SW 80
#define SH 25
#define A(fg, bg) ((u8)(((bg) << 4) | (fg)))

/* colours (blinking is switched off: 16 backgrounds) */
#define C_DLG    A(0, 7)
#define C_DIS    A(8, 7)
#define C_HEAD   A(1, 7)
#define C_TITLE  A(15, 1)
#define C_TITLE_ERR A(15, 4)
#define C_BTN    A(0, 2)
#define C_BTN_F  A(15, 2)
#define C_BTN_K  A(14, 2)
#define C_BTN_D  A(8, 2)
#define C_FOCUS  A(15, 1)
#define C_EDIT   A(15, 1)
#define C_EDIT_U A(0, 3)
#define C_LIST   A(0, 3)
#define C_LIST_S A(15, 1)
#define C_LIST_U A(15, 8)
#define C_BAR    A(15, 1)
#define C_BAR_E  A(15, 8)

static u16 scr[SH * SW];
static u16 front[SH * SW];
static int front_ok;
static u16 vseg = 0xB800;
static int mono, mouse, mouse_shown;
static int cur_x = -1, cur_y;
static u8  title_attr = C_TITLE;

static u16 (*save)[SH * SW];      /* screens under open dialogs */
static int depth;

/* ---- low level ------------------------------------------------------------ */

static void int10(u16 ax, u16 bx, u16 cx, u16 dx)
{
    union REGS r;
    r.w.ax = ax; r.w.bx = bx; r.w.cx = cx; r.w.dx = dx;
    int86(0x10, &r, &r);
}

static u16 int33(u16 ax, u16 *bx, u16 *cx, u16 *dx)
{
    union REGS r;
    r.w.ax = ax; r.w.bx = bx ? *bx : 0; r.w.cx = cx ? *cx : 0; r.w.dx = dx ? *dx : 0;
    int86(0x33, &r, &r);
    if (bx) *bx = r.w.bx;
    if (cx) *cx = r.w.cx;
    if (dx) *dx = r.w.dx;
    return r.w.ax;
}

static void flush(void)
{
    u16 __far *v = (u16 __far *)MK_FP(vseg, 0);
    int i, hid = 0;
    for (i = 0; i < SH * SW; i++) {
        if (front_ok && front[i] == scr[i]) continue;
        if (mouse && mouse_shown && !hid) { int33(2, NULL, NULL, NULL); hid = 1; }
        v[i] = front[i] = scr[i];
    }
    front_ok = 1;
    if (hid) int33(1, NULL, NULL, NULL);
    if (cur_x >= 0) {
        int10(0x0200, 0, 0, (u16)((cur_y << 8) | cur_x));
        int10(0x0100, 0, 0x0607, 0);
    } else
        int10(0x0100, 0, 0x2000, 0);
}

static u32 ticks(void)
{
    return *(u32 __far *)MK_FP(0x40, 0x6C);
}

static void put(int x, int y, u8 ch, u8 attr)
{
    if (x >= 0 && x < SW && y >= 0 && y < SH) scr[y * SW + x] = (u16)((attr << 8) | ch);
}

static void recolor(int x, int y, u8 attr)
{
    if (x >= 0 && x < SW && y >= 0 && y < SH)
        scr[y * SW + x] = (u16)((attr << 8) | (scr[y * SW + x] & 0xFF));
}

static void fill(int x, int y, int w, int h, u8 ch, u8 attr)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) put(x + i, y + j, ch, attr);
}

static int puts_n(int x, int y, const char *s, u8 attr, int w)
{
    int n = 0;
    while (*s && n < w) put(x + n++, y, (u8)*s++, attr);
    return n;
}

/* Text with a '&' hot key: the next letter is drawn in hot. */
static int puts_hot(int x, int y, const char *s, u8 attr, u8 hot, int w)
{
    int n = 0;
    for (; *s && n < w; s++) {
        if (*s == '&' && s[1]) { s++; put(x + n++, y, (u8)*s, hot); continue; }
        put(x + n++, y, (u8)*s, attr);
    }
    return n;
}

static int hot_len(const char *s)
{
    int n = 0;
    for (; *s; s++) if (!(*s == '&' && s[1])) n++;
    return n;
}

static char hot_key(const char *s)
{
    const char *p = s ? strchr(s, '&') : NULL;
    return p && p[1] ? (char)toupper((u8)p[1]) : 0;
}

static void shadow(int x, int y, int w, int h)
{
    int i;
    for (i = 0; i < h; i++) { recolor(x + w, y + 1 + i, A(8, 0)); recolor(x + w + 1, y + 1 + i, A(8, 0)); }
    for (i = 0; i < w; i++) recolor(x + 2 + i, y + h, A(8, 0));
}

/* ---- backdrop --------------------------------------------------------------- */

/* 5x7 capitals and digits, one byte per row, bit 4 = leftmost column */
static const u8 font57[][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
    {14, 4, 4, 4, 4, 4,14}, { 7, 2, 2, 2, 2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,17,25,21,19,17,17}, {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, {15,16,16,14, 1, 1,30}, {31, 4, 4, 4, 4, 4, 4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10, 4}, {17,17,17,21,21,21,10}, {17,17,10, 4,10,17,17},
    {17,17,17,10, 4, 4, 4}, {31, 1, 2, 4, 8,16,31},
    {14,17,19,21,25,17,14}, { 4,12, 4, 4, 4, 4,14}, {14,17, 1, 2, 4, 8,31}, {31, 2, 4, 2, 1,17,14},
    { 2, 6,10,18,31, 2, 2}, {31,16,30, 1, 1,17,14}, { 6, 8,16,30,17,17,14}, {31, 1, 2, 4, 8, 8, 8},
    {14,17,17,14,17,17,14}, {14,17,17,15, 1, 2,12},
};

static const u8 *glyph(char c)
{
    c = (char)toupper((u8)c);
    if (c >= 'A' && c <= 'Z') return font57[c - 'A'];
    if (c >= '0' && c <= '9') return font57[26 + c - '0'];
    return NULL;
}

/* Background of each text row: bright blue, blue, black, with shaded
 * rows (dark, medium, light shade characters) in between. */
static void row_style(int y, u8 *ch, u8 *attr)
{
    static const u8 bg[SH] = { 9,9,9,9,9,9, 1,1,1, 1,1,1,1,1,1, 0,0,0, 0,0,0,0,0,0,0 };
    static const u8 sh[SH] = { 0,0,0,0,0,0, 0xB2,0xB1,0xB0, 0,0,0,0,0,0, 0xB2,0xB1,0xB0, 0,0,0,0,0,0,0 };
    if (sh[y]) { *ch = sh[y]; *attr = y < 12 ? A(9, 1) : A(1, 0); }
    else { *ch = ' '; *attr = A(7, bg[y]); }
}

#define TPX 76
#define TPY 12
static u8 px[TPY][TPX];         /* title pixels: 0 background, 1 shadow, 2 text */

static int big_title(const char *s, int x0)
{
    int n = (int)strlen(s), i, r, c, w = n * 6 + 3;
    if (w > TPX || w + x0 > SW) return 0;
    memset(px, 0, sizeof px);
    for (i = 0; i < n; i++) {
        const u8 *g = glyph(s[i]);
        if (!g) continue;
        for (r = 0; r < 7; r++)
            for (c = 0; c < 5; c++)
                if (g[r] & (16 >> c)) {
                    int x = i * 6 + c, y = r + 2;
                    if (px[y + 1][x + 1] == 0) px[y + 1][x + 1] = 1;
                    px[y][x] = 2;
                    if (px[y][x + 1] == 1) px[y][x + 1] = 0;
                }
    }
    for (r = 0; r < TPY; r++)            /* shadows never cover the text */
        for (c = 0; c < TPX; c++)
            if (px[r][c] == 2 && r + 1 < TPY && c + 1 < TPX && px[r + 1][c + 1] == 0) px[r + 1][c + 1] = 1;
    for (r = 0; r < TPY / 2; r++)
        for (c = 0; c < w; c++) {
            static const u8 col[3] = { 9, 0, 15 };
            u8 t = col[px[2 * r][c]], b = col[px[2 * r + 1][c]];
            if (t == b) put(x0 + c, r, t == 9 ? ' ' : 0xDB, A(t, 9));
            else put(x0 + c, r, 0xDF, A(t, b));
        }
    return 1;
}

void ui_backdrop(const char *title, const char *subtitle, const char *footer)
{
    int y;
    char up[NAMELEN];
    for (y = 0; y < SH; y++) {
        u8 ch, at;
        row_style(y, &ch, &at);
        fill(0, y, SW, 1, ch, at);
    }
    strlcpy0(up, title, sizeof up);
    if (!big_title(up, 3)) puts_n(3, 2, title, A(15, 9), 74);
    puts_n(4, 5, subtitle, A(14, 9), 74);
    fill(0, SH - 1, SW, 1, ' ', A(7, 0));
    puts_n(1, SH - 1, "Tab:Field Space:Toggle Enter:OK Esc:Cancel", A(7, 0), 42);
    if (footer && *footer) {
        int n = (int)strlen(footer);
        if (n > 36) n = 36;
        puts_n(SW - 1 - n, SH - 1, footer, A(8, 0), n);
    }
    flush();
}

/* ---- init ------------------------------------------------------------------- */

int ui_init(void)
{
    union REGS r;
    if (!save) save = (u16 (*)[SH * SW])malloc(4 * sizeof save[0]);
    if (!save) return -1;
    r.h.ah = 0x0F;
    int86(0x10, &r, &r);
    if (r.h.al == 7) { mono = 1; vseg = 0xB000; }
    else if (r.h.al != 3 || r.h.ah != 80) int10(0x0003, 0, 0, 0);
    int10(0x1003, 0, 0, 0);             /* bright backgrounds instead of blinking */
    {
        union REGS q;
        q.w.ax = 0;
        int86(0x33, &q, &q);
        mouse = q.w.ax == 0xFFFF;
    }
    front_ok = 0;
    cur_x = -1;
    if (mouse) { int33(1, NULL, NULL, NULL); mouse_shown = 1; }
    return 0;
}

void ui_done(void)
{
    if (mouse) int33(2, NULL, NULL, NULL);
    int10(0x1003, 1, 0, 0);
    int10(0x0003, 0, 0, 0);
}

void out_line(const char *s)
{
    puts(s);
}

/* ---- dialog geometry and drawing ------------------------------------------------ */

typedef struct {
    int x, y;                   /* interior origin on screen */
    int focus;                  /* control index */
    int top[24];                /* list scroll / edit scroll per control */
    int pos[24];                /* edit cursor */
    int done;
} TS;

static TS tstate[4];

static int focusable(CTRL *c)
{
    if (c->flags & (CF_HIDDEN | CF_DISABLED)) return 0;
    return c->kind == K_BUTTON || c->kind == K_CHECK || c->kind == K_RADIO
        || c->kind == K_EDIT || c->kind == K_LIST;
}

static void draw_box(PAGE *pg, TS *t)
{
    int w = pg->w + 2, h = pg->h + 2, x = t->x - 1, y = t->y - 1, i;
    char cap[70];
    fill(x, y + 1, w, h - 1, ' ', C_DLG);
    fill(x, y, w, 1, ' ', title_attr);
    put(x + 1, y, '[', title_attr); put(x + 2, y, 0xFE, title_attr); put(x + 3, y, ']', title_attr);
    strlcpy0(cap, pg->title, sizeof cap);
    puts_n(x + (w - (int)strlen(cap)) / 2, y, cap, title_attr, w - 6);
    for (i = 1; i < h - 1; i++) { put(x, y + i, 0xB3, A(15, 7)); put(x + w - 1, y + i, 0xB3, A(8, 7)); }
    put(x, y + h - 1, 0xC0, A(15, 7));
    for (i = 1; i < w - 1; i++) put(x + i, y + h - 1, 0xC4, A(8, 7));
    put(x + w - 1, y + h - 1, 0xD9, A(8, 7));
    shadow(x, y, w, h);
}

/* A floppy disk: blue body, metal shutter, white label. */
static void draw_icon(int x, int y)
{
    fill(x, y, 6, 3, ' ', A(0, 1));
    fill(x + 1, y, 3, 1, ' ', A(8, 7));
    put(x + 3, y, 0xDD, A(8, 7));
    put(x + 5, y, 0xDC, A(1, 7));
    fill(x + 1, y + 2, 4, 1, 0xC4, A(8, 15));
}

static void draw_text(CTRL *c, int x, int y)
{
    static char buf[800];
    const char *p;
    int row = 0;
    u8 at = (c->flags & CF_DISABLED) ? C_DIS : (c->flags & CF_HEAD) ? C_HEAD : C_DLG;
    if (!c->text) return;
    {   /* drop '&' */
        const char *s = c->text;
        char tmp[800], *d = tmp;
        while (*s && d < tmp + sizeof tmp - 1) { if (*s == '&' && s[1]) s++; *d++ = *s++; }
        *d = 0;
        wrap_text(tmp, buf, (unsigned)c->w);
    }
    p = buf;
    while (*p && row < c->h) {
        const char *e = strchr(p, '\n');
        int n = e ? (int)(e - p) : (int)strlen(p), off = 0, i;
        if (c->flags & CF_CENTER) off = (c->w - n) / 2;
        for (i = 0; i < c->w; i++) put(x + i, y + row, ' ', C_DLG);
        for (i = 0; i < n && i < c->w; i++) put(x + off + i, y + row, (u8)p[i], at);
        row++;
        p = e ? e + 1 : p + n;
    }
    for (; row < c->h; row++) fill(x, y + row, c->w, 1, ' ', C_DLG);
}

static void draw_ctrl(PAGE *pg, TS *t, int i)
{
    CTRL *c = &pg->c[i];
    int x = t->x + c->x, y = t->y + c->y, f = (i == t->focus);
    char tmp[16];
    if (c->flags & CF_HIDDEN) return;
    switch (c->kind) {
    case K_ICON:
        draw_icon(x, y);
        break;
    case K_TEXT:
        draw_text(c, x, y);
        break;
    case K_FRAME:
        fill(x, y, c->w, 1, 0xC4, C_DLG);
        if (c->text) puts_n(x + 1, y, c->text, C_HEAD, c->w - 2);
        break;
    case K_BUTTON: {
        u8 at = (c->flags & CF_DISABLED) ? C_BTN_D : f ? C_BTN_F : C_BTN;
        int n = hot_len(c->text), off = (c->w - n) / 2, k;
        fill(x, y, c->w, 1, ' ', at);
        puts_hot(x + off, y, c->text, at, (c->flags & CF_DISABLED) ? at : (u8)(f ? C_BTN_F : C_BTN_K), c->w);
        if (f) { put(x, y, 0x10, at); put(x + c->w - 1, y, 0x11, at); }
        else if (c->flags & CF_DEFAULT) { put(x, y, 0xAF, at); }
        put(x + c->w, y, 0xDC, A(0, 7));
        for (k = 1; k <= c->w; k++) put(x + k, y + 1, 0xDF, A(0, 7));
        break;
    }
    case K_CHECK:
    case K_RADIO: {
        u8 at = (c->flags & CF_DISABLED) ? C_DIS : C_DLG;
        int on = c->kind == K_CHECK ? (c->val && *c->val) : (c->val && *c->val == c->rv);
        fill(x, y, c->w, 1, ' ', C_DLG);
        if (c->kind == K_CHECK) {
            put(x, y, '[', at); put(x + 1, y, on ? 'X' : ' ', at); put(x + 2, y, ']', at);
        } else {
            put(x, y, '(', at); put(x + 1, y, on ? 0x07 : ' ', at); put(x + 2, y, ')', at);
        }
        if (f) {
            int n = hot_len(c->text);
            fill(x + 4, y, n + 2 < c->w - 3 ? n + 2 : c->w - 3, 1, ' ', C_FOCUS);
            puts_hot(x + 5, y, c->text, C_FOCUS, A(14, 1), c->w - 6);
        } else
            puts_hot(x + 5, y, c->text, at, (c->flags & CF_DISABLED) ? at : A(4, 7), c->w - 6);
        break;
    }
    case K_EDIT: {
        int len = (int)strlen(c->buf), top = t->top[i], k;
        u8 at = f ? C_EDIT : C_EDIT_U;
        if (c->flags & CF_DISABLED) at = A(8, 7);
        if (t->pos[i] > len) t->pos[i] = len;
        if (t->pos[i] < top) top = t->pos[i];
        if (t->pos[i] > top + c->w - 1) top = t->pos[i] - c->w + 1;
        t->top[i] = top;
        for (k = 0; k < c->w; k++)
            put(x + k, y, (u8)(top + k < len ? c->buf[top + k] : ' '), at);
        if (f) { cur_x = x + t->pos[i] - top; cur_y = y; }
        break;
    }
    case K_LIST: {
        int sel = c->val ? *c->val : 0, top = t->top[i], k, rows = c->h;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        if (top < 0) top = 0;
        t->top[i] = top;
        for (k = 0; k < rows; k++) {
            int it = top + k;
            u8 at = it == sel ? (f ? C_LIST_S : C_LIST_U) : C_LIST;
            fill(x, y + k, c->w - 1, 1, ' ', at);
            if (it < c->nitems) puts_n(x + 1, y + k, c->items[it], at, c->w - 3);
        }
        /* scroll bar */
        for (k = 0; k < rows; k++) put(x + c->w - 1, y + k, 0xB1, A(1, 3));
        put(x + c->w - 1, y, 0x18, A(15, 1));
        put(x + c->w - 1, y + rows - 1, 0x19, A(15, 1));
        if (c->nitems > rows && rows > 2) {
            int th = 1 + (int)((long)sel * (rows - 3) / (c->nitems - 1));
            put(x + c->w - 1, y + th, 0xFE, A(1, 3));
        }
        break;
    }
    case K_BAR: {
        int filled = c->den ? (int)((u32)c->w * (c->num > c->den ? c->den : c->num) / c->den) : 0, k, n, off;
        u32 pct = c->den ? c->num * 100 / c->den : 0;
        sprintf(tmp, "%lu%%", (unsigned long)pct);
        n = (int)strlen(tmp);
        off = (c->w - n) / 2;
        for (k = 0; k < c->w; k++) {
            u8 at = k < filled ? C_BAR : C_BAR_E;
            u8 ch = (u8)(k >= off && k < off + n ? tmp[k - off] : ' ');
            put(x + k, y, ch, at);
        }
        break;
    }
    }
}

static void draw_page(PAGE *pg)
{
    TS *t = (TS *)pg->ui;
    int i;
    cur_x = -1;
    draw_box(pg, t);
    for (i = 0; i < pg->n; i++) draw_ctrl(pg, t, i);
    flush();
}

void ui_refresh(PAGE *pg)
{
    if (pg->ui) draw_page(pg);
}

/* ---- input ---------------------------------------------------------------------- */

#define EV_CLICK  0xFFF0u
#define EV_DCLICK 0xFFF1u

#define KEY_TAB    0x0F09u
#define KEY_STAB   0x0F00u
#define KEY_ENTER  0x1C0Du
#define KEY_KENTER 0xE00Du
#define KEY_ESC    0x011Bu
#define KEY_SPACE  0x3920u
#define KEY_BS     0x0E08u
#define KEY_UP     0x4800u
#define KEY_DOWN   0x5000u
#define KEY_LEFT   0x4B00u
#define KEY_RIGHT  0x4D00u
#define KEY_HOME   0x4700u
#define KEY_END    0x4F00u
#define KEY_PGUP   0x4900u
#define KEY_PGDN   0x5100u
#define KEY_DEL    0x5300u

static int mx, my, mbtn;
static u32 last_click;
static int last_cx = -1, last_cy;

static unsigned norm_key(unsigned k)
{
    if ((k & 0xFF) == 0xE0 && (k >> 8)) k &= 0xFF00;   /* grey keys */
    return k;
}

/* Waits for (or polls) a key or a mouse click. Returns 0 if none. */
static unsigned get_event(int wait)
{
    for (;;) {
        if (_bios_keybrd(_KEYBRD_READY)) return norm_key(_bios_keybrd(_KEYBRD_READ));
        if (mouse) {
            u16 b = 0, cx = 0, dx = 0;
            int33(3, &b, &cx, &dx);
            if ((b & 1) && !(mbtn & 1)) {
                u32 now = ticks();
                mbtn = b;
                mx = cx / 8; my = dx / 8;
                if (mx == last_cx && my == last_cy && now - last_click < 8) {
                    last_cx = -1;
                    return EV_DCLICK;
                }
                last_click = now; last_cx = mx; last_cy = my;
                return EV_CLICK;
            }
            mbtn = b;
        }
        if (!wait) return 0;
        {   /* give the time slice away (DOS idle / multitasker friendly) */
            union REGS r;
            r.w.ax = 0x1680;
            int86(0x2F, &r, &r);
        }
    }
}

static char alt_letter(unsigned k)
{
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    unsigned sc = k >> 8;
    if (k & 0xFF) return 0;
    if (sc >= 0x10 && sc <= 0x19) return row1[sc - 0x10];
    if (sc >= 0x1E && sc <= 0x26) return row2[sc - 0x1E];
    if (sc >= 0x2C && sc <= 0x32) return row3[sc - 0x2C];
    return 0;
}

static void move_focus(PAGE *pg, TS *t, int dir)
{
    int i, n = pg->n, k = t->focus;
    for (i = 0; i < n; i++) {
        k = (k + dir + n) % n;
        if (focusable(&pg->c[k])) { t->focus = k; return; }
    }
}

static int find_id(PAGE *pg, int id)
{
    int i;
    for (i = 0; i < pg->n; i++) if (pg->c[i].id == id) return i;
    return -1;
}

static int flag_button(PAGE *pg, u8 flag)
{
    int i;
    for (i = 0; i < pg->n; i++) {
        CTRL *c = &pg->c[i];
        if (c->kind == K_BUTTON && (c->flags & flag) && !(c->flags & (CF_HIDDEN | CF_DISABLED)))
            return i;
    }
    return -1;
}

/* Activates control i; returns the page result or 0. */
static int activate(PAGE *pg, TS *t, int i)
{
    CTRL *c = &pg->c[i];
    if (i < 0 || !focusable(c)) return 0;
    switch (c->kind) {
    case K_BUTTON:
        t->focus = i;
        if (!pg->event || pg->event(pg, c->id)) return c->id;
        return 0;
    case K_CHECK:
        t->focus = i;
        if (c->val) *c->val = !*c->val;
        break;
    case K_RADIO:
        t->focus = i;
        if (c->val) *c->val = c->rv;
        break;
    case K_LIST:
        t->focus = i;
        if (pg->event && pg->event(pg, c->id)) return c->id;
        return 0;
    default:
        t->focus = i;
        return 0;
    }
    if (pg->event && pg->event(pg, c->id)) return c->id;
    return 0;
}

/* Radio buttons: arrows move inside the group. */
static int radio_move(PAGE *pg, TS *t, int dir)
{
    int i = t->focus, k;
    CTRL *c = &pg->c[i];
    for (k = i + dir; k >= 0 && k < pg->n; k += dir) {
        CTRL *d = &pg->c[k];
        if (d->kind != K_RADIO || d->val != c->val) break;
        if (focusable(d)) return activate(pg, t, k);
        if (dir < 0 && (d->flags & CF_GROUP)) break;
    }
    return 0;
}

static int edit_key(PAGE *pg, TS *t, unsigned k)
{
    int i = t->focus;
    CTRL *c = &pg->c[i];
    int len = (int)strlen(c->buf), p = t->pos[i];
    u8 ch = (u8)(k & 0xFF);
    switch (k) {
    case KEY_LEFT:  if (p) t->pos[i]--; return 1;
    case KEY_RIGHT: if (p < len) t->pos[i]++; return 1;
    case KEY_HOME:  t->pos[i] = 0; return 1;
    case KEY_END:   t->pos[i] = len; return 1;
    case KEY_BS:
        if (!p) return 1;
        memmove(c->buf + p - 1, c->buf + p, (unsigned)(len - p + 1));
        t->pos[i]--;
        break;
    case KEY_DEL:
        if (p >= len) return 1;
        memmove(c->buf + p, c->buf + p + 1, (unsigned)(len - p));
        break;
    default:
        if (ch < 32 || ch == 127 || !(k & 0xFF)) return 0;
        if (len + 1 >= c->max) return 1;
        memmove(c->buf + p + 1, c->buf + p, (unsigned)(len - p + 1));
        c->buf[p] = (char)ch;
        t->pos[i]++;
        break;
    }
    if (pg->event) pg->event(pg, c->id);
    return 1;
}

static int list_key(PAGE *pg, TS *t, unsigned k)
{
    CTRL *c = &pg->c[t->focus];
    int sel = *c->val, old = sel;
    switch (k) {
    case KEY_UP:   sel--; break;
    case KEY_DOWN: sel++; break;
    case KEY_PGUP: sel -= c->h - 1; break;
    case KEY_PGDN: sel += c->h - 1; break;
    case KEY_HOME: sel = 0; break;
    case KEY_END:  sel = c->nitems - 1; break;
    default: {
        u8 ch = (u8)toupper(k & 0xFF);
        int j;
        if (ch < 'A' || ch > 'Z') return 0;
        for (j = 1; j <= c->nitems; j++) {     /* first letter search */
            int it = (sel + j) % c->nitems;
            const char *s = c->items[it];
            while (*s == '[' || *s == '-') s++;
            if (toupper((u8)*s) == ch) { sel = it; break; }
        }
    }
    }
    if (sel >= c->nitems) sel = c->nitems - 1;
    if (sel < 0) sel = 0;
    *c->val = sel;
    (void)old;
    return 1;
}

/* Which control is at the mouse position; -1 if none. */
static int hit(PAGE *pg, TS *t, int x, int y)
{
    int i;
    for (i = 0; i < pg->n; i++) {
        CTRL *c = &pg->c[i];
        int cx = t->x + c->x, cy = t->y + c->y, w = c->w, h = c->h ? c->h : 1;
        if (c->flags & CF_HIDDEN) continue;
        if (c->kind == K_CHECK || c->kind == K_RADIO) w = hot_len(c->text) + 6;
        if (x >= cx && x < cx + w && y >= cy && y < cy + h) return i;
    }
    return -1;
}

static int handle_click(PAGE *pg, TS *t, unsigned ev)
{
    int i;
    CTRL *c;
    if (my == t->y - 1 && mx >= t->x && mx <= t->x + 2) {     /* [■] close box */
        int k = flag_button(pg, CF_CANCEL);
        return k >= 0 ? activate(pg, t, k) : 0;
    }
    i = hit(pg, t, mx, my);
    if (i < 0) return 0;
    c = &pg->c[i];
    if (!focusable(c)) return 0;
    if (c->kind == K_LIST) {
        int row = my - (t->y + c->y), sel;
        t->focus = i;
        if (mx == t->x + c->x + c->w - 1) {                     /* scroll bar */
            sel = *c->val + (row < c->h / 2 ? -(c->h - 1) : c->h - 1);
            if (row == 0) sel = *c->val - 1;
            if (row == c->h - 1) sel = *c->val + 1;
        } else {
            sel = t->top[i] + row;
            if (sel >= c->nitems) return 0;
            if (ev == EV_DCLICK && sel == *c->val && (c->flags & CF_ACTIVATE)) {
                if (pg->event && pg->event(pg, c->id)) return c->id;
                return 0;
            }
        }
        if (sel < 0) sel = 0;
        if (sel >= c->nitems) sel = c->nitems - 1;
        *c->val = sel;
        return 0;
    }
    if (c->kind == K_EDIT) {
        t->focus = i;
        t->pos[i] = t->top[i] + mx - (t->x + c->x);
        return 0;
    }
    return activate(pg, t, i);
}

static int handle_key(PAGE *pg, TS *t, unsigned k)
{
    CTRL *c = t->focus >= 0 ? &pg->c[t->focus] : NULL;
    char letter;
    int i;

    if (c && c->kind == K_EDIT && edit_key(pg, t, k)) return 0;
    if (c && c->kind == K_LIST) {
        if ((k == KEY_ENTER || k == KEY_KENTER) && (c->flags & CF_ACTIVATE)) {
            if (pg->event && pg->event(pg, c->id)) return c->id;
            return 0;
        }
        if (list_key(pg, t, k)) return 0;
    }
    switch (k) {
    case KEY_TAB:  move_focus(pg, t, 1); return 0;
    case KEY_STAB: move_focus(pg, t, -1); return 0;
    case KEY_ESC:
        i = flag_button(pg, CF_CANCEL);
        return i >= 0 ? activate(pg, t, i) : 0;
    case KEY_ENTER:
    case KEY_KENTER:
        if (c && c->kind == K_BUTTON) return activate(pg, t, t->focus);
        i = flag_button(pg, CF_DEFAULT);
        return i >= 0 ? activate(pg, t, i) : 0;
    case KEY_SPACE:
        if (c && (c->kind == K_BUTTON || c->kind == K_CHECK || c->kind == K_RADIO))
            return activate(pg, t, t->focus);
        return 0;
    case KEY_UP: case KEY_LEFT:
        if (c && c->kind == K_RADIO) return radio_move(pg, t, -1);
        move_focus(pg, t, -1);
        return 0;
    case KEY_DOWN: case KEY_RIGHT:
        if (c && c->kind == K_RADIO) return radio_move(pg, t, 1);
        move_focus(pg, t, 1);
        return 0;
    }
    /* hot keys: Alt+letter anywhere, the plain letter outside edit fields */
    letter = alt_letter(k);
    if (!letter && (!c || c->kind != K_EDIT)) letter = (char)toupper(k & 0xFF);
    if (letter >= 'A' && letter <= 'Z') {
        for (i = 0; i < pg->n; i++) {
            CTRL *d = &pg->c[i];
            if (d->flags & CF_HIDDEN || hot_key(d->text) != letter) continue;
            if (d->kind == K_TEXT) {            /* label: focus the next control */
                int j;
                for (j = i + 1; j < pg->n; j++)
                    if (focusable(&pg->c[j])) { t->focus = j; break; }
                return 0;
            }
            if (focusable(d)) return activate(pg, t, i);
        }
    }
    return 0;
}

/* ---- pages ------------------------------------------------------------------------- */

void ui_open(PAGE *pg)
{
    TS *t;
    int i;
    if (depth >= 4) return;
    memcpy(save[depth], scr, sizeof scr);
    t = &tstate[depth++];
    memset(t, 0, sizeof *t);
    pg->ui = t;
    t->x = (SW - (pg->w + 2)) / 2 + 1;
    if (pg->h + 2 <= 17) t->y = 6 + (17 - (pg->h + 2)) / 2 + 1;    /* below the title */
    else t->y = (SH - (pg->h + 2)) / 2 + 1;
    t->focus = -1;
    if (pg->focus) {
        i = find_id(pg, pg->focus);
        if (i >= 0 && focusable(&pg->c[i])) t->focus = i;
    }
    if (t->focus < 0) { t->focus = pg->n - 1; move_focus(pg, t, 1); }
    for (i = 0; i < pg->n && i < 24; i++)
        if (pg->c[i].kind == K_EDIT) t->pos[i] = (int)strlen(pg->c[i].buf);
    draw_page(pg);
}

void ui_close(PAGE *pg)
{
    if (!pg->ui || !depth) return;
    depth--;
    memcpy(scr, save[depth], sizeof scr);
    pg->ui = NULL;
    cur_x = -1;
    title_attr = C_TITLE;
    flush();
}

int ui_pump(PAGE *pg)
{
    TS *t = (TS *)pg->ui;
    unsigned ev;
    int r = 0;
    if (!t) return 0;
    while ((ev = get_event(0)) != 0) {
        r = (ev == EV_CLICK || ev == EV_DCLICK) ? handle_click(pg, t, ev) : handle_key(pg, t, ev);
        draw_page(pg);
        if (r) break;
    }
    return r;
}

int ui_run(PAGE *pg)
{
    TS *t;
    int r = 0;
    ui_open(pg);
    t = (TS *)pg->ui;
    while (!r) {
        unsigned ev = get_event(1);
        r = (ev == EV_CLICK || ev == EV_DCLICK) ? handle_click(pg, t, ev) : handle_key(pg, t, ev);
        if (pg->ui) draw_page(pg);
    }
    ui_close(pg);
    return r;
}

/* ---- message boxes -------------------------------------------------------------------- */

static int msg_event(PAGE *pg, int id)
{
    (void)pg; (void)id;
    return 1;
}

int ui_msg(const char *title, const char *text, int type)
{
    static char wrapped[900];
    static CTRL mc[4];
    PAGE pg;
    int lines = 1, maxw = 0, cur = 0, nb = 0, i, bw = 11, w;
    const char *p;
    static const char *const cap[4][3] = {
        { "OK", NULL, NULL }, { "&Yes", "&No", NULL },
        { "&Retry", "&Skip", "&Abort" }, { "OK", "Cancel", NULL } };
    static const int ids[4][3] = {
        { ID_OK }, { ID_YES, ID_NO }, { ID_RETRY, ID_SKIP, ID_ABORT }, { ID_OK, ID_CANCEL } };
    int kind = type & 0x0F;

    if (kind > 3) kind = 0;
    wrap_text(text, wrapped, 54);
    for (p = wrapped; *p; p++) {
        if (*p == '\n') { lines++; cur = 0; }
        else if (++cur > maxw) maxw = cur;
    }
    while (nb < 3 && cap[kind][nb]) nb++;
    w = maxw + 4;
    if (w < nb * (bw + 2) + 2) w = nb * (bw + 2) + 2;
    if (w < 30) w = 30;
    memset(mc, 0, sizeof mc);
    mc[0].kind = K_TEXT; mc[0].x = 2; mc[0].y = 1; mc[0].w = (u8)(w - 4); mc[0].h = (u8)lines;
    mc[0].text = wrapped;
    for (i = 0; i < nb; i++) {
        CTRL *b = &mc[1 + i];
        b->kind = K_BUTTON;
        b->x = (u8)((w - nb * (bw + 2) + 2) / 2 + i * (bw + 2));
        b->y = (u8)(lines + 2);
        b->w = (u8)bw; b->h = 1;
        b->id = ids[kind][i];
        b->text = cap[kind][i];
        if (i == 0) b->flags |= CF_DEFAULT;
        if (b->id == ID_NO || b->id == ID_CANCEL || b->id == ID_ABORT || nb == 1) b->flags |= CF_CANCEL;
    }
    memset(&pg, 0, sizeof pg);
    pg.title = title;
    pg.w = (u8)w;
    pg.h = (u8)(lines + 4);
    pg.c = mc;
    pg.n = nb + 1;
    pg.event = msg_event;
    title_attr = (type & MSG_ERROR) ? C_TITLE_ERR : C_TITLE;
    {
        int r;
        int save_cx = cur_x, save_cy = cur_y;
        r = ui_run(&pg);
        cur_x = save_cx; cur_y = save_cy;
        return r;
    }
}

int ui_browse(char *dir)
{
    (void)dir;
    return -1;                  /* the wizard's own browser is used */
}

/* ---- text viewer ------------------------------------------------------------------------ */

void ui_view(const char *title, const char *path)
{
    FILE *f = fopen(path, "rb");
    char __far *text;
    static unsigned *off;
    unsigned len = 0, nl = 0, top = 0, i;
    int vis = SH - 4, run = 1;
    long size;

    if (!f) return;
    if (!off) off = (unsigned *)malloc(1500 * sizeof *off);
    if (!off) { fclose(f); return; }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 60000L) size = 60000L;
    text = (char __far *)malloc((unsigned)size + 1);
    if (!text) { fclose(f); return; }
    len = (unsigned)fread(text, 1, (unsigned)size, f);
    fclose(f);
    text[len] = 0;
    off[nl++] = 0;
    for (i = 0; i < len && nl < 1500; i++)
        if (text[i] == '\n') off[nl++] = i + 1;

    memcpy(save[depth], scr, sizeof scr);
    while (run) {
        unsigned ev;
        int r;
        fill(0, 0, SW, 1, ' ', C_TITLE);
        puts_n(2, 0, title, C_TITLE, 60);
        fill(0, 1, SW, SH - 2, ' ', A(0, 7));
        for (r = 0; r < vis + 1 && top + (unsigned)r < nl; r++) {
            unsigned p = off[top + r];
            int col = 0;
            while (p < len && text[p] != '\n' && text[p] != '\r' && col < SW - 2) {
                char ch = text[p++];
                if (ch == '\t') { do put(1 + col++, 1 + r, ' ', A(0, 7)); while (col & 7); continue; }
                put(1 + col++, 1 + r, (u8)ch, A(0, 7));
            }
        }
        fill(0, SH - 1, SW, 1, ' ', A(0, 3));
        {
            char st[80];
            sprintf(st, " Line %u of %u    Up/Down PgUp/PgDn Home/End: scroll    Esc: close", top + 1, nl);
            puts_n(0, SH - 1, st, A(0, 3), SW);
        }
        cur_x = -1;
        flush();
        ev = get_event(1);
        switch (ev) {
        case KEY_UP: if (top) top--; break;
        case KEY_DOWN: if (top + vis < nl) top++; break;
        case KEY_PGUP: top = top > (unsigned)vis ? top - vis : 0; break;
        case KEY_PGDN: top += vis; if (top + vis > nl) top = nl > (unsigned)vis ? nl - vis : 0; break;
        case KEY_HOME: top = 0; break;
        case KEY_END: top = nl > (unsigned)vis ? nl - vis : 0; break;
        case KEY_ESC: case KEY_ENTER: case KEY_KENTER: run = 0; break;
        case EV_CLICK: case EV_DCLICK:
            if (my < SH / 2) top = top > (unsigned)vis ? top - vis : 0;
            else { top += vis; if (top + vis > nl) top = nl > (unsigned)vis ? nl - vis : 0; }
            break;
        }
    }
    free(text);
    memcpy(scr, save[depth], sizeof scr);
    flush();
}

/* ---- entry ------------------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    return setup_main(argc, argv);
}
