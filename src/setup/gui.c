/* Retrolities Setup - native Windows front end (Windows 3.x, 9x, NT, x64).
 *
 * Like the classic Total Commander installer, Setup covers the screen with
 * a window whose background fades from blue to black, with the product
 * name in large white italic letters and a drop shadow.  Each wizard page
 * is a small dialog window centred on it, built from the page description:
 * one cell is the average character width of the dialog font by 7/4 of its
 * height.  Tab, Enter, Esc and Alt hot keys come from IsDialogMessage.
 */
#include <windows.h>
#include "setup.h"
#include "ui.h"
#ifdef RETRO_WIN32
#include <shlobj.h>
#endif

#ifdef RETRO_WIN32
#define __export
#define CMD_ID(wp, lp)    LOWORD(wp)
#define CMD_CODE(wp, lp)  HIWORD(wp)
#else
#define CMD_ID(wp, lp)    (wp)
#define CMD_CODE(wp, lp)  HIWORD(lp)
#endif
#ifndef DC_HASDEFID
#define DC_HASDEFID 0x534B
#endif
#ifndef DM_GETDEFID
#define DM_GETDEFID (WM_USER + 0)
#endif

#define IDC_BASE  1000
#define MAXCTL    32
#define MAXDEPTH  4

HINSTANCE hInst;
static HWND hBack;
static HFONT fDlg, fBold, fTitle, fSub, fFoot;
static int cx = 7, cy = 22, fh = 13;
static char title_text[80], sub_text[100], foot_text[100];

typedef struct {
    PAGE *pg;
    HWND hwnd;
    HWND ctl[MAXCTL];
    const char *const *items[MAXCTL];
    int  nitems[MAXCTL];
    int  result;
    int  updating;
    HWND prev;
} GS;

static GS gstack[MAXDEPTH];
static int gdepth;

LRESULT CALLBACK __export BackProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK __export PageProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK __export BarProc(HWND, UINT, WPARAM, LPARAM);

/* Silent mode messages: the debugger and, when Setup's output is
 * redirected (SETUP32 /S > LOG.TXT), standard output. */
void out_line(const char *s)
{
#ifdef RETRO_WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD n;
    if (h && h != INVALID_HANDLE_VALUE) {
        WriteFile(h, s, (DWORD)strlen(s), &n, NULL);
        WriteFile(h, "\r\n", 2, &n, NULL);
    }
#endif
    OutputDebugString(s);
    OutputDebugString("\r\n");
}

static GS *gs_of(HWND hwnd)
{
    int i;
    for (i = 0; i < gdepth; i++)
        if (gstack[i].hwnd == hwnd) return &gstack[i];
    return NULL;
}

static HWND top_window(void)
{
    return gdepth ? gstack[gdepth - 1].hwnd : hBack;
}

/* ---- fonts and metrics ------------------------------------------------------- */

static HFONT make_font(HDC dc, int points, int weight, int italic, const char *face)
{
    int h = -MulDiv(points, GetDeviceCaps(dc, LOGPIXELSY), 72);
    return CreateFont(h, 0, 0, 0, weight, (BYTE)italic, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, PROOF_QUALITY, VARIABLE_PITCH | FF_SWISS, face);
}

static void make_fonts(void)
{
    HDC dc = GetDC(NULL);
    TEXTMETRIC tm;
    HFONT old;
    int sh = GetSystemMetrics(SM_CYSCREEN);
    fDlg = make_font(dc, 8, FW_NORMAL, 0, "MS Sans Serif");
    fBold = make_font(dc, 8, FW_BOLD, 0, "MS Sans Serif");
    fFoot = make_font(dc, 8, FW_NORMAL, 0, "Arial");
    fTitle = CreateFont(-(sh / 11), 0, 0, 0, FW_BOLD, 1, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS,
                        CLIP_DEFAULT_PRECIS, PROOF_QUALITY, VARIABLE_PITCH | FF_ROMAN,
                        "Times New Roman");
    fSub = CreateFont(-(sh / 30), 0, 0, 0, FW_BOLD, 1, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS,
                      CLIP_DEFAULT_PRECIS, PROOF_QUALITY, VARIABLE_PITCH | FF_SWISS, "Arial");
    old = (HFONT)SelectObject(dc, fDlg);
    GetTextMetrics(dc, &tm);
    {
        static const char abc[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
#ifdef RETRO_WIN32
        SIZE sz;
        GetTextExtentPoint32(dc, abc, 52, &sz);
        cx = (int)((sz.cx / 26 + 1) / 2) + 1;
#else
        DWORD e = GetTextExtent(dc, abc, 52);
        cx = (int)((LOWORD(e) / 26 + 1) / 2) + 1;
#endif
    }
    fh = tm.tmHeight;
    cy = tm.tmHeight * 7 / 4;
    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
}

/* ---- backdrop ------------------------------------------------------------------ */

static void paint_back(HWND hwnd, HDC dc)
{
    RECT rc, band;
    int i, h, n = 64;
    HFONT old;
    GetClientRect(hwnd, &rc);
    h = rc.bottom - rc.top;
    for (i = 0; i < n; i++) {
        HBRUSH br = CreateSolidBrush(RGB(0, 0, 255 - i * 255 / (n - 1)));
        band.left = 0; band.right = rc.right;
        band.top = (int)((long)h * i / n);          /* long: 16-bit ints overflow */
        band.bottom = (int)((long)h * (i + 1) / n);
        FillRect(dc, &band, br);
        DeleteObject(br);
    }
    SetBkMode(dc, TRANSPARENT);
    old = (HFONT)SelectObject(dc, fTitle);
    {
        int off = GetSystemMetrics(SM_CYSCREEN) / 150 + 2;
        int x = GetSystemMetrics(SM_CXSCREEN) / 40 + 4, y = GetSystemMetrics(SM_CYSCREEN) / 60;
        TEXTMETRIC tm;
        SetTextColor(dc, RGB(0, 0, 0));
        TextOut(dc, x + off, y + off, title_text, (int)strlen(title_text));
        SetTextColor(dc, RGB(255, 255, 255));
        TextOut(dc, x, y, title_text, (int)strlen(title_text));
        GetTextMetrics(dc, &tm);
        y += tm.tmHeight;
        SelectObject(dc, fSub);
        SetTextColor(dc, RGB(0, 0, 0));
        TextOut(dc, x + off / 2 + 1, y + off / 2 + 1, sub_text, (int)strlen(sub_text));
        SetTextColor(dc, RGB(255, 255, 0));
        TextOut(dc, x, y, sub_text, (int)strlen(sub_text));
    }
    SelectObject(dc, fFoot);
    SetTextColor(dc, RGB(160, 160, 192));
    TextOut(dc, 8, rc.bottom - fh - 8, foot_text, (int)strlen(foot_text));
    SelectObject(dc, old);
}

LRESULT CALLBACK __export BackProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        paint_back(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    case WM_ACTIVATE:                   /* keep the page in front */
        if (LOWORD(wp) != WA_INACTIVE && gdepth) {
            SetActiveWindow(gstack[gdepth - 1].hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (gdepth) {
            PostMessage(gstack[gdepth - 1].hwnd, WM_COMMAND, IDCANCEL, 0);
            return 0;
        }
        break;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

void ui_backdrop(const char *title, const char *subtitle, const char *footer)
{
    strlcpy0(title_text, title, sizeof title_text);
    strlcpy0(sub_text, subtitle, sizeof sub_text);
    strlcpy0(foot_text, footer ? footer : "", sizeof foot_text);
    if (hBack) {
        char cap[120];
        sprintf(cap, "%s Setup", title);
        SetWindowText(hBack, cap);
        InvalidateRect(hBack, NULL, FALSE);
        UpdateWindow(hBack);
    }
}

/* ---- progress bar -------------------------------------------------------------- */

static CTRL *ctrl_of(HWND hwnd, GS **gsp)
{
    GS *g = gs_of(GetParent(hwnd));
    int i = GetDlgCtrlID(hwnd) - IDC_BASE;
    if (!g || i < 0 || i >= g->pg->n) return NULL;
    if (gsp) *gsp = g;
    return &g->pg->c[i];
}

LRESULT CALLBACK __export BarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        CTRL *c = ctrl_of(hwnd, NULL);
        RECT rc, fill;
        HBRUSH br;
        char pct[8];
        u32 num = c ? c->num : 0, den = c && c->den ? c->den : 1;
        HFONT old;
        if (num > den) num = den;
        GetClientRect(hwnd, &rc);
        /* sunken frame */
        br = CreateSolidBrush(GetSysColor(COLOR_BTNSHADOW));
        fill = rc; fill.bottom = 1; FillRect(dc, &fill, br);
        fill = rc; fill.right = 1; FillRect(dc, &fill, br);
        DeleteObject(br);
        br = CreateSolidBrush(RGB(255, 255, 255));
        fill = rc; fill.top = rc.bottom - 1; FillRect(dc, &fill, br);
        fill = rc; fill.left = rc.right - 1; FillRect(dc, &fill, br);
        DeleteObject(br);
        InflateRect(&rc, -1, -1);
        fill = rc;
        fill.right = rc.left + (int)((u32)(rc.right - rc.left) * num / den);
        br = CreateSolidBrush(RGB(0, 0, 128));
        FillRect(dc, &fill, br);
        DeleteObject(br);
        fill.left = fill.right; fill.right = rc.right;
        br = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &fill, br);
        DeleteObject(br);
        sprintf(pct, "%lu%%", (unsigned long)(num * 100 / den));
        SetBkMode(dc, TRANSPARENT);
        old = (HFONT)SelectObject(dc, fBold);
        {   /* text inverted over the filled part */
            HRGN rgn;
            int split = rc.left + (int)((u32)(rc.right - rc.left) * num / den);
            rgn = CreateRectRgn(rc.left, rc.top, split, rc.bottom);
            SelectClipRgn(dc, rgn);
            SetTextColor(dc, RGB(255, 255, 255));
            DrawText(dc, pct, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            DeleteObject(rgn);
            rgn = CreateRectRgn(split, rc.top, rc.right, rc.bottom);
            SelectClipRgn(dc, rgn);
            SetTextColor(dc, RGB(0, 0, 128));
            DrawText(dc, pct, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectClipRgn(dc, NULL);
            DeleteObject(rgn);
        }
        SelectObject(dc, old);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* ---- init ------------------------------------------------------------------------ */

int ui_init(void)
{
    WNDCLASS wc;
    char cap[120];
    if (hBack) return 0;
    make_fonts();
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = BackProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIcon(hInst, "SETUP");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "RSetupBack";
    RegisterClass(&wc);
    wc.lpfnWndProc = PageProc;
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "RSetupPage";
    RegisterClass(&wc);
    wc.lpfnWndProc = BarProc;
    wc.hIcon = NULL;
    wc.hbrBackground = NULL;
    wc.lpszClassName = "RSetupBar";
    RegisterClass(&wc);
    sprintf(cap, "%s Setup", S.product);
    {   /* cover the screen (the work area on Win32), maximized */
        RECT wa;
        wa.left = wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
#ifdef RETRO_WIN32
        SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
#endif
        hBack = CreateWindow("RSetupBack", cap, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top,
                             NULL, NULL, hInst, NULL);
    }
    if (!hBack) return -1;
    ShowWindow(hBack, SW_SHOWMAXIMIZED);
    UpdateWindow(hBack);
    return 0;
}

void ui_done(void)
{
    if (hBack) DestroyWindow(hBack);
    hBack = NULL;
    if (fDlg) DeleteObject(fDlg);
    if (fBold) DeleteObject(fBold);
    if (fTitle) DeleteObject(fTitle);
    if (fSub) DeleteObject(fSub);
    if (fFoot) DeleteObject(fFoot);
    fDlg = fBold = fTitle = fSub = fFoot = NULL;
}

/* ---- pages ------------------------------------------------------------------------ */

static void ctl_rect(CTRL *c, int *x, int *y, int *w, int *h)
{
    int m = cx + 2;
    *x = m + c->x * cx;
    *y = m + c->y * cy;
    *w = c->w * cx;
    *h = (c->h ? c->h : 1) * cy;
    switch (c->kind) {
    case K_BUTTON: *h = fh + 10; *y -= 1; break;
    case K_EDIT:   *h = fh + 8; *y += (cy - *h) / 2 - 1; break;
    case K_CHECK:
    case K_RADIO:  *h = fh + 4; *y += (cy - *h) / 2; break;
    case K_BAR:    *h = cy - 2; *y += 1; break;
    case K_ICON:   *w = *h = 32; break;
    case K_TEXT:   if (c->h == 1) { *h = fh + 2; *y += (cy - *h) / 2; } break;
    }
}

static void strip_amp(char *dst, const char *src, unsigned size)
{
    unsigned n = 0;
    while (*src && n + 1 < size) {
        if (*src == '&' && src[1]) src++;
        dst[n++] = *src++;
    }
    dst[n] = 0;
}

static void fill_list(GS *g, int i)
{
    CTRL *c = &g->pg->c[i];
    int k;
    SendMessage(g->ctl[i], WM_SETREDRAW, FALSE, 0);
    SendMessage(g->ctl[i], LB_RESETCONTENT, 0, 0);
    for (k = 0; k < c->nitems; k++)
        SendMessage(g->ctl[i], LB_ADDSTRING, 0, (LPARAM)(LPSTR)c->items[k]);
    SendMessage(g->ctl[i], WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g->ctl[i], NULL, TRUE);
    g->items[i] = c->items;
    g->nitems[i] = c->nitems;
}

static void create_controls(GS *g)
{
    PAGE *pg = g->pg;
    int i;
    for (i = 0; i < pg->n && i < MAXCTL; i++) {
        CTRL *c = &pg->c[i];
        const char *cls = "STATIC", *text = c->text ? c->text : "";
        DWORD st = WS_CHILD, ex = 0;
        int x, y, w, h;
        char buf[16];
        ctl_rect(c, &x, &y, &w, &h);
        switch (c->kind) {
        case K_TEXT:
            st |= (c->flags & CF_CENTER) ? SS_CENTER : SS_LEFT;
            /* only one-line labels carry '&' hot keys */
            if (!strchr(text, '&') || c->h != 1 || (c->flags & CF_HEAD)) st |= SS_NOPREFIX;
            break;
        case K_ICON:
            st |= SS_ICON;
            strcpy(buf, "SETUP");
            text = buf;
            break;
        case K_BUTTON:
            cls = "BUTTON";
            st |= WS_TABSTOP | WS_GROUP | ((c->flags & CF_DEFAULT) ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
            break;
        case K_CHECK:
            cls = "BUTTON";
            st |= WS_TABSTOP | WS_GROUP | BS_AUTOCHECKBOX;
            break;
        case K_RADIO:
            cls = "BUTTON";
            st |= WS_TABSTOP | BS_AUTORADIOBUTTON | ((c->flags & CF_GROUP) ? WS_GROUP : 0);
            break;
        case K_FRAME:
            cls = "BUTTON";
            st |= BS_GROUPBOX;
            break;
        case K_EDIT:
            cls = "EDIT";
            text = c->buf;
            st |= WS_TABSTOP | WS_GROUP | ES_AUTOHSCROLL;
#ifdef RETRO_WIN32
            ex = WS_EX_CLIENTEDGE;
#else
            st |= WS_BORDER;
#endif
            break;
        case K_LIST:
            cls = "LISTBOX";
            text = "";
            st |= WS_TABSTOP | WS_GROUP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT;
#ifdef RETRO_WIN32
            ex = WS_EX_CLIENTEDGE;
#else
            st |= WS_BORDER;
#endif
            break;
        case K_BAR:
            cls = "RSetupBar";
            text = "";
            break;
        }
        if (!(c->flags & CF_HIDDEN)) st |= WS_VISIBLE;
        if (c->flags & CF_DISABLED) st |= WS_DISABLED;
#ifdef RETRO_WIN32
        g->ctl[i] = CreateWindowEx(ex, cls, text, st, x, y, w, h, g->hwnd,
                                   (HMENU)(INT_PTR)(IDC_BASE + i), hInst, NULL);
#else
        (void)ex;
        g->ctl[i] = CreateWindow(cls, text, st, x, y, w, h, g->hwnd,
                                 (HMENU)(IDC_BASE + i), hInst, NULL);
#endif
        SendMessage(g->ctl[i], WM_SETFONT,
                    (WPARAM)((c->kind == K_TEXT && (c->flags & CF_HEAD)) ? fBold : fDlg), 0);
        if (c->kind == K_EDIT) {
            SendMessage(g->ctl[i], EM_LIMITTEXT, (WPARAM)(c->max - 1), 0);
        } else if (c->kind == K_LIST) {
            fill_list(g, i);
            if (c->val) SendMessage(g->ctl[i], LB_SETCURSEL, (WPARAM)*c->val, 0);
        } else if (c->kind == K_CHECK && c->val) {
            SendMessage(g->ctl[i], BM_SETCHECK, *c->val ? 1 : 0, 0);
        } else if (c->kind == K_RADIO && c->val) {
            SendMessage(g->ctl[i], BM_SETCHECK, *c->val == c->rv ? 1 : 0, 0);
        }
    }
}

void ui_refresh(PAGE *pg)
{
    GS *g = (GS *)pg->ui;
    int i;
    static char cur[800], want[800];
    if (!g) return;
    g->updating++;
    for (i = 0; i < pg->n && i < MAXCTL; i++) {
        CTRL *c = &pg->c[i];
        HWND h = g->ctl[i];
        int vis = !(c->flags & CF_HIDDEN);
        if (!h) continue;
        if ((IsWindowVisible(h) != 0) != vis) ShowWindow(h, vis ? SW_SHOW : SW_HIDE);
        if ((IsWindowEnabled(h) != 0) == ((c->flags & CF_DISABLED) != 0))
            EnableWindow(h, !(c->flags & CF_DISABLED));
        switch (c->kind) {
        case K_TEXT:
        case K_BUTTON:
        case K_CHECK:
        case K_RADIO:
            if (c->text) {
                GetWindowText(h, cur, sizeof cur);
                strlcpy0(want, c->text, sizeof want);
                if (strcmp(cur, want)) SetWindowText(h, want);
            }
            if (c->kind == K_CHECK && c->val)
                SendMessage(h, BM_SETCHECK, *c->val ? 1 : 0, 0);
            if (c->kind == K_RADIO && c->val)
                SendMessage(h, BM_SETCHECK, *c->val == c->rv ? 1 : 0, 0);
            break;
        case K_EDIT:
            GetWindowText(h, cur, sizeof cur);
            if (strcmp(cur, c->buf)) {
                SetWindowText(h, c->buf);
                SendMessage(h, EM_SETSEL, 0, MAKELONG(0, 0x7FFF));
            }
            break;
        case K_LIST:
            if (g->items[i] != c->items || g->nitems[i] != c->nitems) fill_list(g, i);
            if (c->items == NULL || c->val == NULL) break;
            if ((int)SendMessage(h, LB_GETCURSEL, 0, 0) != *c->val)
                SendMessage(h, LB_SETCURSEL, (WPARAM)*c->val, 0);
            break;
        case K_BAR:
            InvalidateRect(h, NULL, FALSE);
            break;
        }
    }
    g->updating--;
    UpdateWindow(g->hwnd);
}

static int flag_index(PAGE *pg, u8 flag)
{
    int i;
    for (i = 0; i < pg->n; i++) {
        CTRL *c = &pg->c[i];
        if (c->kind == K_BUTTON && (c->flags & flag) && !(c->flags & (CF_HIDDEN | CF_DISABLED)))
            return i;
    }
    return -1;
}

static void notify(GS *g, int i, int code)
{
    PAGE *pg = g->pg;
    CTRL *c = &pg->c[i];
    HWND h = g->ctl[i];
    int fire = 0, end = 0;
    switch (c->kind) {
    case K_BUTTON:
        if (code != BN_CLICKED) return;
        if (!pg->event || pg->event(pg, c->id)) g->result = c->id;
        if (g->pg->ui) ui_refresh(pg);
        return;
    case K_CHECK:
        if (code != BN_CLICKED) return;
        if (c->val) *c->val = SendMessage(h, BM_GETCHECK, 0, 0) != 0;
        fire = 1;
        break;
    case K_RADIO:
        if (code != BN_CLICKED) return;
        if (c->val && SendMessage(h, BM_GETCHECK, 0, 0)) *c->val = c->rv;
        fire = 1;
        break;
    case K_EDIT:
        if (code != EN_CHANGE || g->updating) return;
        GetWindowText(h, c->buf, c->max);
        fire = 1;
        break;
    case K_LIST:
        if (code == LBN_SELCHANGE) {
            if (c->val) *c->val = (int)SendMessage(h, LB_GETCURSEL, 0, 0);
            fire = 1;
            if (!(c->flags & CF_ACTIVATE)) break;
            return;                     /* activated by Enter / double click */
        }
        if (code == LBN_DBLCLK && (c->flags & CF_ACTIVATE)) { fire = 1; end = 1; break; }
        return;
    default:
        return;
    }
    if (fire && pg->event && pg->event(pg, c->id) && (end || c->kind != K_LIST))
        g->result = c->id;
    if (g->pg->ui) ui_refresh(pg);
}

LRESULT CALLBACK __export PageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    GS *g = gs_of(hwnd);
    switch (msg) {
    case DM_GETDEFID:
        if (g) {
            int i = flag_index(g->pg, CF_DEFAULT);
            HWND f = GetFocus();
            int k;
            for (k = 0; k < g->pg->n; k++)      /* a focused button is the default */
                if (g->ctl[k] == f && g->pg->c[k].kind == K_BUTTON) i = k;
            if (i >= 0) return MAKELONG(IDC_BASE + i, DC_HASDEFID);
        }
        return 0;
    case WM_COMMAND:
        if (!g) break;
        {
            int id = (int)CMD_ID(wp, lp), code = (int)CMD_CODE(wp, lp), i;
            if (id == IDOK || id == IDCANCEL) {
                HWND f = GetFocus();
                if (id == IDOK) {               /* Enter in a list activates it */
                    for (i = 0; i < g->pg->n; i++)
                        if (g->ctl[i] == f && g->pg->c[i].kind == K_LIST
                            && (g->pg->c[i].flags & CF_ACTIVATE)) {
                            notify(g, i, LBN_DBLCLK);
                            return 0;
                        }
                }
                i = flag_index(g->pg, id == IDOK ? CF_DEFAULT : CF_CANCEL);
                if (i >= 0) notify(g, i, BN_CLICKED);
                return 0;
            }
            i = id - IDC_BASE;
            if (i >= 0 && i < g->pg->n) {
                if (g->pg->c[i].kind == K_BUTTON && code != BN_CLICKED) return 0;
                notify(g, i, code);
            }
        }
        return 0;
    case WM_CLOSE:
        PostMessage(hwnd, WM_COMMAND, IDCANCEL, 0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void enable_below(int on)
{
    int i;
    if (hBack) EnableWindow(hBack, on);
    for (i = 0; i < gdepth - 1; i++) EnableWindow(gstack[i].hwnd, on);
}

void ui_open(PAGE *pg)
{
    GS *g;
    RECT rc, br;
    int w, h, i;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME;
    char title[100];

    if (gdepth >= MAXDEPTH) return;
    g = &gstack[gdepth++];
    memset(g, 0, sizeof *g);
    g->pg = pg;
    pg->ui = g;
    g->prev = GetFocus();
    rc.left = rc.top = 0;
    rc.right = pg->w * cx + 2 * (cx + 2);
    rc.bottom = pg->h * cy + 2 * (cx + 2) - cy / 4;
    AdjustWindowRect(&rc, style, FALSE);
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    if (hBack && !IsIconic(hBack)) GetWindowRect(hBack, &br);
    else { br.left = br.top = 0; br.right = GetSystemMetrics(SM_CXSCREEN); br.bottom = GetSystemMetrics(SM_CYSCREEN); }
    strip_amp(title, pg->title, sizeof title);
    g->hwnd = CreateWindow("RSetupPage", title, style,
                           br.left + (br.right - br.left - w) / 2,
                           br.top + (br.bottom - br.top - h) / 2 + (gdepth == 1 ? (br.bottom - br.top) / 16 : 0),
                           w, h, gdepth > 1 ? gstack[gdepth - 2].hwnd : hBack,
                           NULL, hInst, NULL);
    create_controls(g);
    enable_below(FALSE);
    ShowWindow(g->hwnd, SW_SHOW);
    UpdateWindow(g->hwnd);
    /* initial focus */
    {
        int f = -1;
        for (i = 0; i < pg->n && i < MAXCTL; i++)
            if (pg->focus && pg->c[i].id == pg->focus) f = i;
        if (f < 0 || (pg->c[f].flags & (CF_HIDDEN | CF_DISABLED))) {
            f = -1;
            for (i = 0; i < pg->n && f < 0; i++)
                if (GetWindowLong(g->ctl[i], GWL_STYLE) & WS_TABSTOP
                    && !(pg->c[i].flags & (CF_HIDDEN | CF_DISABLED))) f = i;
        }
        if (f >= 0) {
            SetFocus(g->ctl[f]);
            if (pg->c[f].kind == K_EDIT) SendMessage(g->ctl[f], EM_SETSEL, 0, MAKELONG(0, 0x7FFF));
        }
    }
}

void ui_close(PAGE *pg)
{
    GS *g = (GS *)pg->ui;
    HWND prev;
    if (!g) return;
    enable_below(TRUE);
    prev = gdepth > 1 ? gstack[gdepth - 2].hwnd : hBack;
    if (prev) SetActiveWindow(prev);
    DestroyWindow(g->hwnd);
    pg->ui = NULL;
    gdepth--;
    if (prev) {
        if (gdepth) EnableWindow(hBack, FALSE);
        UpdateWindow(prev);
    }
}

static int pump_one(GS *g, int wait)
{
    MSG m;
    if (wait) {
        if (!GetMessage(&m, NULL, 0, 0)) { PostQuitMessage((int)m.wParam); g->result = ID_CANCEL; return 0; }
    } else if (!PeekMessage(&m, NULL, 0, 0, PM_REMOVE))
        return 0;
    if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); g->result = ID_CANCEL; return 0; }
    if (!IsDialogMessage(g->hwnd, &m)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    return 1;
}

int ui_pump(PAGE *pg)
{
    GS *g = (GS *)pg->ui;
    int r;
    if (!g) return 0;
    while (!g->result && pump_one(g, 0)) ;
    r = g->result;
    g->result = 0;
    return r;
}

int ui_run(PAGE *pg)
{
    GS *g;
    int r;
    ui_open(pg);
    g = (GS *)pg->ui;
    if (!g) return ID_CANCEL;
    while (!g->result) pump_one(g, 1);
    r = g->result;
    ui_close(pg);
    return r;
}

/* ---- message boxes and dialogs --------------------------------------------------- */

int ui_msg(const char *title, const char *text, int type)
{
    static char buf[900];
    UINT f = MB_OK;
    int r;
    HWND owner = top_window();
    switch (type & 0x0F) {
    case MSG_YESNO:    f = MB_YESNO; break;
    case MSG_RSA:      f = MB_ABORTRETRYIGNORE; break;
    case MSG_OKCANCEL: f = MB_OKCANCEL; break;
    }
    if (type & MSG_ERROR) f |= MB_ICONSTOP;
    else if (type & MSG_WARN) f |= MB_ICONEXCLAMATION;
    else if (type & MSG_QUEST) f |= MB_ICONQUESTION;
    else if (type & MSG_INFO) f |= MB_ICONINFORMATION;
    strlcpy0(buf, text, sizeof buf);
    if ((type & 0x0F) == MSG_RSA) strlcat0(buf, "\n\nPress Ignore to skip this file.", sizeof buf);
    if (!owner) f |= MB_TASKMODAL;
    r = MessageBox(owner, buf, title, f);
    switch (r) {
    case IDYES:    return ID_YES;
    case IDNO:     return ID_NO;
    case IDRETRY:  return ID_RETRY;
    case IDIGNORE: return ID_SKIP;
    case IDABORT:  return ID_ABORT;
    case IDCANCEL: return ID_CANCEL;
    }
    return ID_OK;
}

#ifdef RETRO_WIN32
static int CALLBACK browse_cb(HWND hwnd, UINT msg, LPARAM lp, LPARAM data)
{
    (void)lp;
    if (msg == BFFM_INITIALIZED && data) SendMessage(hwnd, BFFM_SETSELECTION, TRUE, data);
    return 0;
}
#endif

int ui_browse(char *dir)
{
#ifdef RETRO_WIN32
    BROWSEINFOA bi;
    char name[MAX_PATH], start[PATHLEN];
    LPITEMIDLIST pidl;
    IMalloc *mal;
    int ok = 0;
    char *s;

    strlcpy0(start, dir, sizeof start);
    while (start[0] && !fs_isdir(start)) {          /* nearest existing parent */
        s = strrchr(start, '\\');
        if (!s) { start[0] = 0; break; }
        *s = 0;
    }
    memset(&bi, 0, sizeof bi);
    bi.hwndOwner = top_window();
    bi.pszDisplayName = name;
    bi.lpszTitle = "Choose the destination directory:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS;
    bi.lpfn = browse_cb;
    bi.lParam = (LPARAM)start;
    pidl = SHBrowseForFolderA(&bi);
    if (!pidl) return 0;
    if (SHGetPathFromIDListA(pidl, name)) {
        /* keep the product folder name the user had typed */
        const char *leaf = strrchr(dir, '\\');
        if (leaf && !path_same(start, dir) && !fs_isdir(dir)) path_join(dir, name, leaf + 1);
        else strlcpy0(dir, name, PATHLEN);
        ok = 1;
    }
    if (SHGetMalloc(&mal) == NOERROR) {
        mal->lpVtbl->Free(mal, pidl);
        mal->lpVtbl->Release(mal);
    }
    return ok;
#else
    (void)dir;
    return -1;
#endif
}

void ui_view(const char *title, const char *path)
{
    (void)title;
    sys_readme(path);
}

/* ---- entry --------------------------------------------------------------------- */

static char *argv_buf[24];
static char cmd_copy[400];
static char self_path[PATHLEN];

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    int argc = 0;
    char *p;
    (void)prev; (void)show;
    hInst = inst;
    GetModuleFileName(inst, self_path, sizeof self_path);
    {
        int rc = sys_handoff(self_path, cmdline);
        if (rc >= 0) return rc;
    }
    argv_buf[argc++] = self_path;
    strlcpy0(cmd_copy, cmdline, sizeof cmd_copy);
    p = cmd_copy;
    while (*p && argc < 23) {
        char *start;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        start = p;
        if (*p == '"') {                        /* "quoted argument" */
            start = ++p;
            while (*p && *p != '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t') {
                if (*p == '"') {                /* /D="C:\Program Files\X" */
                    memmove(p, p + 1, strlen(p));
                    while (*p && *p != '"') p++;
                    if (*p == '"') memmove(p, p + 1, strlen(p));
                    continue;
                }
                p++;
            }
        }
        if (*p) *p++ = 0;
        argv_buf[argc++] = start;
    }
    argv_buf[argc] = NULL;
    return setup_main(argc, argv_buf);
}
