/* Picasso - a Windows 95 style paint program for Windows 3.x. */
#ifndef PICASSO_H
#define PICASSO_H

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include "retro.h"
#include "imgio.h"
#include "resource.h"

#ifdef RETRO_WIN64
typedef INT_PTR PICASSO_DLGRESULT;
#else
typedef BOOL PICASSO_DLGRESULT;
#endif

#define MAXDIM      IMG_MAXDIM  /* largest picture width / height */
#define MAXUNDO     3

/* ---- Win16 / Win32 differences ---- */
#ifdef RETRO_WIN32
#define __export
#define MoveTo(hdc, x, y)       MoveToEx(hdc, x, y, NULL)
#define VIEWPORT_ORG(hdc, x, y) SetViewportOrgEx(hdc, x, y, NULL)
#define CMD_ID(wp)              LOWORD(wp)
#define SCROLL_CODE(wp)         LOWORD(wp)
#define SCROLL_POS(wp, lp)      HIWORD(wp)
#define MENUSEL_ITEM(wp)        LOWORD(wp)
#define MENUSEL_FLAGS(wp, lp)   HIWORD(wp)
#define MENUSEL_CLOSED(wp, lp)  (HIWORD(wp) == 0xFFFF && (lp) == 0)
#define IS_CTLCOLOR(msg)        ((msg) == WM_CTLCOLORDLG || (msg) == WM_CTLCOLORSTATIC || (msg) == WM_CTLCOLORBTN)
#define FILE_EXISTS(path)       (GetFileAttributes(path) != 0xFFFFFFFFUL)
#define FILE_DELETE(path)       DeleteFile(path)
#else
#define VIEWPORT_ORG(hdc, x, y) SetViewportOrg(hdc, x, y)
#define CMD_ID(wp)              (wp)
#define SCROLL_CODE(wp)         (wp)
#define SCROLL_POS(wp, lp)      LOWORD(lp)
#define MENUSEL_ITEM(wp)        (wp)
#define MENUSEL_FLAGS(wp, lp)   LOWORD(lp)
#define MENUSEL_CLOSED(wp, lp)  (LOWORD(lp) == 0xFFFF && HIWORD(lp) == 0)
#define IS_CTLCOLOR(msg)        ((msg) == WM_CTLCOLOR && HIWORD(lParam) != CTLCOLOR_EDIT \
                                 && HIWORD(lParam) != CTLCOLOR_LISTBOX && HIWORD(lParam) != CTLCOLOR_SCROLLBAR)
#define FILE_EXISTS(path)       FileOp(path, OF_EXIST)
#define FILE_DELETE(path)       FileOp(path, OF_DELETE)
#endif
#define MOUSE_X(lp)             ((int)(short)LOWORD(lp))
#define MOUSE_Y(lp)             ((int)(short)HIWORD(lp))

#define SAMECOLOR(a, b) ((((a) ^ (b)) & 0x00FFFFFFL) == 0)

#define ROP_PSDPxax 0x00B8074AL /* source 0 -> pattern, source 1 -> dest */
#define ROP_DSPDxax 0x00E20746L /* source 1 -> pattern, source 0 -> dest */

enum {
    T_LASSO, T_SELECT, T_ERASER, T_FILL, T_PICKER, T_ZOOM, T_PENCIL, T_BRUSH,
    T_SPRAY, T_TEXT, T_LINE, T_CURVE, T_RECT, T_POLYGON, T_ELLIPSE, T_RRECT,
    T_COUNT
};

enum { X_FLIPH, X_FLIPV, X_ROT90, X_ROT180, X_ROT270, X_INVERT };

typedef struct { HBITMAP hbm; int w, h; } SNAP;

/* The selection: a rectangle (optionally masked to a free-form shape) that
 * becomes "floating" once it is moved, pasted or transformed.  While it
 * floats, the picture holds base + selection and hbmBase the picture alone. */
typedef struct {
    BOOL active, floating;
    RECT rc;
    HBITMAP hbm, hbmMask, hbmBase;
} SEL;

/* ---- main.c ---- */
extern HINSTANCE hInst;
extern HWND hFrame, hCanvas;
extern COLORREF fgColor, bgColor;
extern int curTool, prevTool;
extern int optOpaque, eraserIdx, brushIdx, sprayIdx, lineIdx, fillIdx;
extern BOOL showGrid, dirty;
extern char fileName[260];
extern int saveFmt, saveBpp;      /* IMG_xxx and BMP colour depth for File > Save */
extern BOOL batchMode;
extern LOGFONT textFont;

void SetTool(int tool);
void SetFgColor(COLORREF c);
void SetBgColor(COLORREF c);
void SetStatusPos(int x, int y);        /* x < 0 clears */
void SetStatusSize(int w, int h);       /* w < 0 clears */
void UpdateUI(void);
void ErrorBox(const char *text);
BOOL FileOp(const char *path, UINT op);

/* ---- image.c ---- */
extern HDC hdcImg;
extern HBITMAP hbmImg;
extern int imgW, imgH;
extern int nUndo, nRedo;
extern SEL sel;

BOOL ImageInit(void);
void ImageDone(void);
HBITMAP MakeBitmap(int w, int h);
HBITMAP GrabBitmap(HDC src, int x, int y, int w, int h);
void FillColor(HDC hdc, int x, int y, int w, int h, COLORREF c);
BOOL NewImage(int w, int h);
void SetImage(HBITMAP hbm, int w, int h);
BOOL ResizeImage(int w, int h);
void ClearUndo(void);
BOOL PushUndo(void);
void UndoDiscard(void);
void BaseBlt(const RECT *rc);
void DoUndo(void);
void DoRedo(void);
void SelFree(void);
void SelCommit(void);
BOOL SelLift(BOOL copy);
void SelStamp(void);
void SelCompose(const RECT *old);
void SelDelete(void);
void DoCopy(void);
void DoPaste(void);
void Transform(int kind);
void ClearImage(void);

/* ---- palette.c ---- */
extern HPALETTE hPal;

void PalInit(void);
void PalDone(void);
BOOL PalDevice(void);
void PalSet(const BYTE pal[][3], int n);
void PalRealize(void);
int PalEntries(BYTE pal[][3]);
HPALETTE PalCopy(void);
void PalSelect(HDC hdc);
void PalUnselect(HDC hdc);
COLORREF PalColor(COLORREF c);
COLORREF Near(COLORREF c);
HDC MemDC(void);
void FreeDC(HDC dc);
HDC ScreenDC(void);
void ReleaseScreenDC(HDC hdc);
HDC BufBegin(HDC hdcWin, const RECT *rc);
void BufEnd(HDC hdcWin, HDC dc, const RECT *rc);
void BufDone(void);

/* ---- file.c ---- */
BOOL LoadImageFile(const char *path, BOOL *reset);
BOOL SaveImageFile(const char *path, int format, int bpp);
void PrintImage(void);

/* ---- canvas.c ---- */
extern int zoom, scrollX, scrollY;
extern const int brushSize[4][3];
extern const int eraserSize[4];
extern const int sprayRadius[3];

BOOL CanvasRegister(void);
void InvalidateImg(const RECT *rc, int inflate);
void CanvasImageChanged(void);
void SetZoom(int z, int cx, int cy);
void ZoomCenter(int z);
void OpsFinish(void);
BOOL OpsCancel(void);
void TextRefresh(void);

#endif
