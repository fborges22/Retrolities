/* Retrolities Setup - user interface contract.
 *
 * A page is a dialog box described in character cells: on DOS one cell is
 * one text mode character, on Windows cells are scaled to the dialog font.
 * The wizard builds pages; tui.c and gui.c show them.
 */
#ifndef UI_H
#define UI_H

/* control kinds */
enum { K_TEXT = 1, K_BUTTON, K_CHECK, K_RADIO, K_EDIT, K_LIST, K_BAR, K_FRAME, K_ICON };

/* control flags */
#define CF_DEFAULT  0x01        /* default button (Enter) */
#define CF_CANCEL   0x02        /* Esc / close box */
#define CF_DISABLED 0x04
#define CF_HIDDEN   0x08
#define CF_CENTER   0x10        /* centred text */
#define CF_HEAD     0x20        /* heading (bold / highlighted) */
#define CF_GROUP    0x40        /* first radio button of a group */
#define CF_ACTIVATE 0x80        /* list: Enter / double click ends with its id */

typedef struct {
    u8   kind, x, y, w, h;
    u8   flags;
    int  id;
    const char *text;           /* label, button caption or static text */
    int *val;                   /* check: 0/1, radio: group value, list: index */
    int  rv;                    /* radio: value of this button */
    char *buf;                  /* edit buffer */
    int  max;                   /* edit: buffer size */
    const char *const *items;   /* list */
    int  nitems;
    u32  num, den;              /* bar */
} CTRL;

typedef struct PAGE PAGE;
struct PAGE {
    const char *title;
    u8   w, h;                  /* interior size in cells */
    CTRL *c;
    int  n;
    int  focus;                 /* id of the control focused first (0: first) */
    /* Called after a control changed (check, radio, list, edit) or a button
     * was pressed.  Return 1 to close the page with that id, 0 to continue. */
    int (*event)(PAGE *pg, int id);
    void *ui;                   /* front end state */
};

/* standard ids */
#define ID_OK      1
#define ID_CANCEL  2
#define ID_BACK    3
#define ID_YES     4
#define ID_NO      5
#define ID_RETRY   6
#define ID_SKIP    7
#define ID_ABORT   8

/* message box types */
#define MSG_OK      0
#define MSG_YESNO   1
#define MSG_RSA     2           /* Retry, Skip, Abort */
#define MSG_OKCANCEL 3
#define MSG_ERROR   0x10        /* icon */
#define MSG_WARN    0x20
#define MSG_INFO    0x40
#define MSG_QUEST   0x80

int  ui_init(void);
void ui_done(void);
void ui_backdrop(const char *title, const char *subtitle, const char *footer);
int  ui_run(PAGE *pg);          /* modal; returns the id that closed it */
void ui_open(PAGE *pg);         /* modeless (progress) */
int  ui_pump(PAGE *pg);         /* returns the id of a pressed button, or 0 */
void ui_refresh(PAGE *pg);      /* show changed texts, values and flags */
void ui_close(PAGE *pg);
int  ui_msg(const char *title, const char *text, int type);
int  ui_browse(char *dir);      /* 1: chosen, 0: cancelled, -1: not available */
void ui_view(const char *title, const char *path);   /* text viewer */

CTRL *ui_ctrl(PAGE *pg, int id);

#endif
