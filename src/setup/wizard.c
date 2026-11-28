/* Retrolities Setup - the wizard: command line, pages and their flow.
 *
 *   Welcome -> Directory -> Components -> Options -> Ready -> Copying -> Done
 *
 * When an installation is found the welcome page offers to update it (the
 * directory page is skipped), to install elsewhere or to remove it.  A Setup
 * started from the installation directory (no SETUP.INF next to it) is the
 * uninstaller.
 *
 * Command line:  SETUP [/S] [/U] [/D=dir] [/C=comp,...] [/PATH] [/NOLINKS]
 */
#include <ctype.h>
#include "setup.h"
#include "ui.h"

#define W 62                    /* page interior */
#define H 15
#define BY (H - 2)              /* button row */

static char tbuf[700];          /* texts built for the current page */
static char tbuf2[200];
static char headbuf[80];
static int  only_comps;         /* /C given */
static char comp_list[120];

CTRL *ui_ctrl(PAGE *pg, int id)
{
    int i;
    for (i = 0; i < pg->n; i++)
        if (pg->c[i].id == id) return &pg->c[i];
    return NULL;
}

static void show(PAGE *pg, int id, int on)
{
    CTRL *c = ui_ctrl(pg, id);
    if (!c) return;
    if (on) c->flags &= (u8)~CF_HIDDEN; else c->flags |= CF_HIDDEN;
}

static void enable(PAGE *pg, int id, int on)
{
    CTRL *c = ui_ctrl(pg, id);
    if (!c) return;
    if (on) c->flags &= (u8)~CF_DISABLED; else c->flags |= CF_DISABLED;
}

static int msg(const char *text, int type)
{
    if (S.silent) {
        out_line(text);
        switch (type & 0x0F) {
        case MSG_YESNO: return ID_YES;
        case MSG_RSA:   return ID_ABORT;
        case MSG_OKCANCEL: return ID_CANCEL;
        }
        return ID_OK;
    }
    return ui_msg("Setup", text, type);
}

static int confirm_quit(void)
{
    sprintf(tbuf2, "Setup is not complete. If you quit now, %s will not be installed "
            "or updated.\n\nDo you want to quit Setup?", S.product);
    return ui_msg("Exit Setup", tbuf2, MSG_YESNO | MSG_QUEST) == ID_YES;
}

/* ---- progress hooks (called by the engine) ------------------------------- */

enum { P_HEAD = 100, P_VERB, P_FILE, P_BAR, P_COUNT };
static char p_verb[40], p_file[DSTLEN + 4], p_count[48], p_head[80];
static CTRL prog_c[] = {
    { K_ICON,   1, 1,  6, 3, 0, 0 },
    { K_TEXT,   9, 1, 52, 1, CF_HEAD, P_HEAD, p_head },
    { K_TEXT,   9, 4, 52, 1, 0, P_VERB, p_verb },
    { K_TEXT,   9, 5, 52, 1, CF_HEAD, P_FILE, p_file },
    { K_BAR,    9, 7, 52, 1, 0, P_BAR },
    { K_TEXT,   9, 9, 52, 1, 0, P_COUNT, p_count },
    { K_BUTTON, 50, BY, 12, 1, CF_CANCEL | CF_DEFAULT, ID_CANCEL, "Cancel" },
};
static PAGE prog_pg = { "Setup", W, H, prog_c, sizeof prog_c / sizeof prog_c[0] };
static u32  prog_total, prog_done;
static int  prog_pct, prog_open, prog_uninst;

void prog_begin(const char *title, u32 total)
{
    prog_total = total ? total : 1;
    prog_done = 0;
    prog_pct = -1;
    prog_uninst = streqi(title, "Removing");
    if (S.silent) { sprintf(tbuf2, "%s %s...", title, S.product); out_line(tbuf2); return; }
    sprintf(p_head, prog_uninst ? "Removing %s" : "Installing %s %s", S.product, S.version);
    p_verb[0] = p_file[0] = p_count[0] = 0;
    prog_c[4].num = 0;
    prog_c[4].den = 100;
    ui_ctrl(&prog_pg, ID_CANCEL)->flags &= (u8)~CF_DISABLED;
    if (prog_uninst) ui_ctrl(&prog_pg, ID_CANCEL)->flags |= CF_DISABLED;
    ui_open(&prog_pg);
    prog_open = 1;
}

static int prog_cancel_check(void)
{
    if (S.silent || !prog_open) return 0;
    if (ui_pump(&prog_pg) == ID_CANCEL) {
        if (ui_msg("Setup", "Do you want to stop copying files?\n\nFiles that were already "
                   "copied stay installed.", MSG_YESNO | MSG_QUEST) == ID_YES)
            return 1;
    }
    return 0;
}

int prog_file(const char *verb, const char *name)
{
    if (S.silent) { sprintf(tbuf2, "  %-9s %s", verb, name); out_line(tbuf2); return 0; }
    sprintf(p_verb, "%s:", verb);
    strlcpy0(p_file, name, sizeof p_file);
    ui_refresh(&prog_pg);
    return prog_cancel_check();
}

int prog_tick(u32 bytes)
{
    int pct;
    prog_done += bytes;
    if (S.silent) return 0;
    if (prog_done > prog_total) prog_done = prog_total;
    pct = (int)(prog_total >= 0x1000000UL ? prog_done / (prog_total / 100)
                                           : prog_done * 100 / prog_total);
    if (pct != prog_pct) {
        char a[16], b[16];
        prog_pct = pct;
        prog_c[4].num = (u32)pct;
        if (prog_uninst) sprintf(p_count, "%lu of %lu", (unsigned long)prog_done, (unsigned long)prog_total);
        else sprintf(p_count, "%s of %s", fmt_size(a, prog_done), fmt_size(b, prog_total));
        ui_refresh(&prog_pg);
    }
    return prog_cancel_check();
}

void prog_end(void)
{
    if (prog_open) ui_close(&prog_pg);
    prog_open = 0;
}

int prog_error(const char *text)
{
    int r = msg(text, MSG_RSA | MSG_ERROR);
    if (prog_open) ui_refresh(&prog_pg);
    return r == ID_RETRY ? R_RETRY : r == ID_SKIP ? R_SKIP : R_ABORT;
}

/* ---- directory browser (DOS and Windows 3.x) ------------------------------- */

#define BMAX 96
static char  b_name[BMAX][16];
static const char *b_item[BMAX];
static int   b_n, b_sel, b_ndirs;
static char  b_dir[PATHLEN];

static void b_add(const char *name, void *ctx)
{
    (void)ctx;
    if (b_n >= BMAX - 26) return;
    sprintf(b_name[b_n], "[%s]", name);
    b_n++;
}

static int b_cmp(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static void b_fill(void)
{
    u32 drives = fs_drives();
    int d;
    b_n = 0;
    if (strlen(b_dir) > 3) strcpy(b_name[b_n++], "[..]");
    fs_dirs(b_dir, b_add, NULL);
    if (b_n > 1) qsort(b_name[1], (size_t)(b_n - 1), sizeof b_name[0], b_cmp);
    if (b_n && strcmp(b_name[0], "[..]")) qsort(b_name[0], (size_t)b_n, sizeof b_name[0], b_cmp);
    b_ndirs = b_n;
    for (d = 0; d < 26 && b_n < BMAX; d++)
        if (drives & (1UL << d)) sprintf(b_name[b_n++], "[-%c-]", 'A' + d);
    for (d = 0; d < b_n; d++) b_item[d] = b_name[d];
    b_sel = 0;
}

enum { B_PATH = 100, B_LIST };
static CTRL b_c[] = {
    { K_TEXT,   1, 0, 44, 1, 0, 0, "Directory:" },
    { K_TEXT,   1, 1, 44, 1, CF_HEAD, B_PATH, b_dir },
    { K_LIST,   1, 3, 28, 10, CF_ACTIVATE, B_LIST, NULL, &b_sel },
    { K_BUTTON, 32, 3, 13, 1, CF_DEFAULT, ID_OK, "OK" },
    { K_BUTTON, 32, 5, 13, 1, CF_CANCEL, ID_CANCEL, "Cancel" },
    { K_TEXT,   32, 8, 13, 5, 0, 0, "Enter opens the selected directory or drive." },
};

static int b_event(PAGE *pg, int id)
{
    if (id == B_LIST) {
        const char *it = b_item[b_sel];
        CTRL *l = ui_ctrl(pg, B_LIST);
        if (!strcmp(it, "[..]")) {
            char *s;
            unsigned n = (unsigned)strlen(b_dir);
            if (n > 3 && b_dir[n - 1] == '\\') b_dir[n - 1] = 0;
            s = strrchr(b_dir, '\\');
            if (s) { if (s - b_dir == 2) s[1] = 0; else *s = 0; }
        } else if (it[1] == '-') {
            sprintf(b_dir, "%c:\\", it[2]);
            if (!fs_isdir(b_dir)) {
                ui_msg("Browse", "The drive is not ready.", MSG_OK | MSG_WARN);
                return 0;
            }
        } else {
            char name[16];
            strlcpy0(name, it + 1, sizeof name);
            name[strlen(name) - 1] = 0;
            path_join(b_dir, b_dir, name);
        }
        b_fill();
        l->items = b_item;
        l->nitems = b_n;
        return 0;
    }
    return 1;
}

static int browse(char *dir)
{
    PAGE pg;
    int r = ui_browse(dir);
    char *s;
    if (r >= 0) return r;
    strlcpy0(b_dir, dir, sizeof b_dir);
    while (!fs_isdir(b_dir)) {            /* nearest existing parent */
        s = strrchr(b_dir, '\\');
        if (!s || s - b_dir <= 2) { b_dir[3] = 0; break; }
        *s = 0;
    }
    if (!fs_isdir(b_dir)) strcpy(b_dir, "C:\\");
    b_fill();
    memset(&pg, 0, sizeof pg);
    pg.title = "Choose Directory";
    pg.w = 46; pg.h = 13;
    pg.c = b_c;
    pg.n = sizeof b_c / sizeof b_c[0];
    pg.focus = B_LIST;
    pg.event = b_event;
    b_c[2].items = b_item;
    b_c[2].nitems = b_n;
    if (ui_run(&pg) != ID_OK) return 0;
    strlcpy0(dir, b_dir, PATHLEN);
    if (strlen(dir) > 3 && dir[strlen(dir) - 1] == '\\') dir[strlen(dir) - 1] = 0;
    return 1;
}

/* ---- pages ------------------------------------------------------------------ */

static void head(const char *s)
{
    strlcpy0(headbuf, s, sizeof headbuf);
}

#define NAV(next) \
    { K_BUTTON, 24, BY, 12, 1, 0, ID_BACK, "<< &Back" }, \
    { K_BUTTON, 37, BY, 12, 1, CF_DEFAULT, ID_OK, next }, \
    { K_BUTTON, 50, BY, 12, 1, CF_CANCEL, ID_CANCEL, "Cancel" }

static int simple_event(PAGE *pg, int id)
{
    (void)pg;
    return id == ID_OK || id == ID_BACK || id == ID_CANCEL;
}

/* Welcome ------------------------------------------------------------------------ */
enum { W_TEXT = 100, W_R0, W_R1, W_R2 };
static int w_choice;
static CTRL w_c[] = {
    { K_ICON,  1, 1, 6, 3, 0, 0 },
    { K_TEXT,  9, 1, 52, 1, CF_HEAD, 0, headbuf },
    { K_TEXT,  9, 3, 52, 9, 0, W_TEXT, tbuf },
    { K_RADIO, 11, 10, 48, 1, CF_GROUP, W_R0, "&Update the existing installation", &w_choice, 0 },
    { K_RADIO, 11, 11, 48, 1, 0, W_R1, "&Install to a different directory", &w_choice, 1 },
    { K_RADIO, 11, 12, 48, 1, 0, W_R2, "&Remove it from this computer", &w_choice, 2 },
    NAV("&Next >>"),
};

static int page_welcome(void)
{
    PAGE pg;
    int r;
    memset(&pg, 0, sizeof pg);
    pg.title = "Setup"; pg.w = W; pg.h = H;
    pg.c = w_c; pg.n = sizeof w_c / sizeof w_c[0];
    pg.event = simple_event;
    sprintf(headbuf, "Welcome to %s %s Setup", S.product, S.version);
    if (S.have_old) {
        int cmp = vercmp(S.oldver, S.version);
        sprintf(tbuf, "%s %s is installed in %s.\n\n%s\n\nWhat do you want to do?",
                S.product, S.oldver, S.dir,
                cmp < 0 ? "Setup can update it to the new version, keeping your settings. "
                          "Only changed files are copied."
                : cmp == 0 ? "This is the same version. Setup can check the installed files "
                             "and add or remove components."
                : "WARNING: the installed version is newer than the one on this setup disk.");
        pg.focus = W_R0;
    } else {
        sprintf(tbuf, "This program installs %s %s for %s on your computer.\n\n"
                "It is recommended that you close all other programs before continuing.\n\n"
                "Press Next to continue, or Cancel to quit Setup.",
                S.product, S.version, host_label(S.host));
        pg.focus = ID_OK;
    }
    w_c[2].h = (u8)(S.have_old ? 7 : 9);
    show(&pg, W_R0, S.have_old);
    show(&pg, W_R1, S.have_old);
    show(&pg, W_R2, S.have_old);
    show(&pg, ID_BACK, 0);
    r = ui_run(&pg);
    return r;
}

/* Directory ---------------------------------------------------------------------- */
enum { D_EDIT = 100, D_BROWSE, D_INFO };
static char d_edit[PATHLEN];
static CTRL d_c[] = {
    { K_ICON,   1, 1, 6, 3, 0, 0 },
    { K_TEXT,   9, 1, 52, 1, CF_HEAD, 0, "Choose the destination directory" },
    { K_TEXT,   9, 3, 52, 3, 0, 0, tbuf },
    { K_TEXT,   9, 6, 52, 1, 0, 0, "&Destination directory:" },
    { K_EDIT,   9, 7, 38, 1, 0, D_EDIT, NULL, NULL, 0, d_edit, PATHLEN },
    { K_BUTTON, 49, 7, 13, 1, 0, D_BROWSE, "B&rowse..." },
    { K_TEXT,   9, 10, 52, 3, 0, D_INFO, tbuf2 },
    NAV("&Next >>"),
};

static void dir_info(void)
{
    char a[16], b[16];
    u32 need = 0, kb;
    int i;
    for (i = 0; i < S.ncomp; i++)
        if (S.comp[i].avail && (S.comp[i].sel || S.comp[i].required)) need += S.comp[i].size;
    kb = path_valid(d_edit) ? fs_free_kb(d_edit) : 0;
    sprintf(tbuf2, "Space required:  %s\n", fmt_size(a, need));
    if (path_valid(d_edit) && kb)
        sprintf(tbuf2 + strlen(tbuf2), "Space available: %s on drive %c:",
                fmt_kb(b, kb), toupper((u8)d_edit[0]));
    else if (d_edit[0] && !path_valid(d_edit))
        strcat(tbuf2, "This is not a valid directory name.");
}

static int d_event(PAGE *pg, int id)
{
    if (id == D_BROWSE) {
        if (browse(d_edit)) { dir_info(); ui_refresh(pg); }
        return 0;
    }
    if (id == D_EDIT) { dir_info(); return 0; }
    return simple_event(pg, id);
}

static int page_dir(void)
{
    PAGE pg;
    int r;
    memset(&pg, 0, sizeof pg);
    pg.title = "Setup"; pg.w = W; pg.h = H;
    pg.c = d_c; pg.n = sizeof d_c / sizeof d_c[0];
    pg.event = d_event;
    pg.focus = D_EDIT;
    sprintf(tbuf, "Setup will install %s in the directory below. To install in a different "
            "directory, type its name or press Browse.", S.product);
    strlcpy0(d_edit, S.dir, sizeof d_edit);
    for (;;) {
        unsigned n;
        dir_info();
        r = ui_run(&pg);
        if (r != ID_OK) return r;
        n = (unsigned)strlen(d_edit);
        while (n > 3 && (d_edit[n - 1] == '\\' || d_edit[n - 1] == ' ')) d_edit[--n] = 0;
        if (d_edit[0] >= 'a' && d_edit[0] <= 'z' && d_edit[1] == ':') d_edit[0] -= 32;
        if (!path_valid(d_edit)) {
            msg(RETRO_BITS == 16
                ? "Please enter a full path such as C:\\RETRO.\n\nEach directory name can have up "
                  "to 8 characters plus a 3 character extension, without spaces."
                : "Please enter a full path such as C:\\Program Files\\Retrolities.",
                MSG_OK | MSG_WARN);
            continue;
        }
        if (path_same(d_edit, S.srcdir)) {
            msg("Setup cannot install into the directory it is running from. Please choose "
                "another directory.", MSG_OK | MSG_WARN);
            continue;
        }
        if (!fs_isdir(d_edit)) {
            sprintf(tbuf2, "The directory %s does not exist.\n\nDo you want Setup to create it?", d_edit);
            if (msg(tbuf2, MSG_YESNO | MSG_QUEST) != ID_YES) continue;
        }
        strlcpy0(S.dir, d_edit, sizeof S.dir);
        if (setup_read_log(S.dir) == -2) {
            sprintf(tbuf2, "The directory %s contains another product's installation. "
                    "Please choose another directory.", S.dir);
            msg(tbuf2, MSG_OK | MSG_WARN);
            continue;
        }
        if (S.have_old) {
            sprintf(tbuf2, "%s %s is already installed in this directory. Setup will update it.",
                    S.product, S.oldver);
            msg(tbuf2, MSG_OK | MSG_INFO);
        }
        setup_select_defaults();
        return ID_OK;
    }
}

/* Components ----------------------------------------------------------------------- */
#define C_FIRST 100
#define C_INFO  99
static CTRL c_c[4 + MAXCOMP + 3];
static int  c_val[MAXCOMP];
static int  c_map[MAXCOMP];
static char c_label[MAXCOMP][96];

static u32 comp_total(void)
{
    u32 t = 0;
    int i;
    for (i = 0; i < S.ncomp; i++)
        if (S.comp[i].avail && S.comp[i].sel) t += S.comp[i].size;
    return t;
}

static void comp_info(void)
{
    char a[16], b[16];
    u32 kb = fs_free_kb(S.dir);
    sprintf(tbuf2, "Space required: %s", fmt_size(a, comp_total()));
    if (kb)
        sprintf(tbuf2 + strlen(tbuf2), "     Available: %s", fmt_kb(b, kb));
}

static int c_event(PAGE *pg, int id)
{
    if (id >= C_FIRST && id < C_FIRST + MAXCOMP) {
        int k = c_map[id - C_FIRST];
        S.comp[k].sel = (u8)c_val[id - C_FIRST];
        comp_info();
        return 0;
    }
    (void)pg;
    return id == ID_OK || id == ID_BACK || id == ID_CANCEL;
}

static int page_comps(void)
{
    PAGE pg;
    int i, n = 0, k = 0, rows, cols, cw;
    char sz[16];
    static const CTRL nav[3] = { NAV("&Next >>") };

    memset(c_c, 0, sizeof c_c);
    c_c[n].kind = K_ICON; c_c[n].x = 1; c_c[n].y = 1; c_c[n].w = 6; c_c[n].h = 3; n++;
    c_c[n].kind = K_TEXT; c_c[n].x = 9; c_c[n].y = 1; c_c[n].w = 52; c_c[n].h = 1;
    c_c[n].flags = CF_HEAD; c_c[n].text = "Select components"; n++;
    c_c[n].kind = K_TEXT; c_c[n].x = 9; c_c[n].y = 2; c_c[n].w = 52; c_c[n].h = 1;
    c_c[n].text = S.have_old ? "Clear a component to remove it. Select one to add it:"
                             : "Select the components you want to install:"; n++;
    for (i = 0; i < S.ncomp; i++) if (S.comp[i].avail) k++;
    cols = k > 7 ? 2 : 1;
    rows = (k + cols - 1) / cols;
    cw = cols == 1 ? 52 : 26;
    for (i = 0, k = 0; i < S.ncomp; i++) {
        COMP *c = &S.comp[i];
        CTRL *x;
        if (!c->avail) continue;
        if (cols == 1) {
            char desc[64];
#ifdef RETRO_DOS
            int line = 45;              /* text mode: one cell per character */
#else
            int line = 70;              /* proportional font: more fits */
#endif
            int room = line - (int)strlen(c->name) - 3 - (int)strlen(fmt_size(sz, c->size)) - 4;
            strlcpy0(desc, c->desc, sizeof desc);
            if (room < 4) desc[0] = 0;
            else if ((int)strlen(desc) > room) strcpy(desc + room - 3, "...");
            sprintf(c_label[k], "%s%s%s  (%s)", c->name, desc[0] ? " - " : "", desc, sz);
        } else
            strlcpy0(c_label[k], c->name, sizeof c_label[k]);
        x = &c_c[n++];
        x->kind = K_CHECK;
        x->x = (u8)(9 + (k / rows) * cw);
        x->y = (u8)(4 + k % rows);
        x->w = (u8)cw;
        x->h = 1;
        x->id = C_FIRST + k;
        x->text = c_label[k];
        x->val = &c_val[k];
        x->flags = c->required ? CF_DISABLED : 0;
        c_val[k] = c->sel;
        c_map[k] = i;
        k++;
    }
    c_c[n].kind = K_TEXT; c_c[n].x = 9; c_c[n].y = (u8)(5 + rows); c_c[n].w = 52; c_c[n].h = 1;
    c_c[n].id = C_INFO; c_c[n].text = tbuf2; n++;
    memcpy(&c_c[n], nav, sizeof nav);
    n += 3;

    memset(&pg, 0, sizeof pg);
    pg.title = "Setup"; pg.w = W; pg.h = H;
    pg.c = c_c; pg.n = n;
    pg.event = c_event;
    pg.focus = C_FIRST + (S.comp[c_map[0]].required && k > 1 ? 1 : 0);
    comp_info();
    return ui_run(&pg);
}

/* Options ------------------------------------------------------------------------- */
enum { O_GROUP = 100, O_GLABEL, O_GEDIT, O_DESK, O_PATH, O_PNOTE, O_REPAIR };
static int o_group, o_desk, o_path, o_repair;
static char o_gname[NAMELEN];
static CTRL o_c[] = {
    { K_ICON,  1, 1, 6, 3, 0, 0 },
    { K_TEXT,  9, 1, 52, 1, CF_HEAD, 0, "Options" },
    { K_CHECK, 9, 3, 52, 1, 0, O_GROUP, NULL, &o_group },
    { K_TEXT,  13, 4, 13, 1, 0, O_GLABEL, "&Group name:" },
    { K_EDIT,  27, 4, 32, 1, 0, O_GEDIT, NULL, NULL, 0, o_gname, NAMELEN },
    { K_CHECK, 9, 6, 52, 1, 0, O_DESK, "Create &desktop shortcuts", &o_desk },
    { K_CHECK, 9, 8, 52, 1, 0, O_PATH, "Add the directory to the &PATH", &o_path },
    { K_TEXT,  13, 9, 48, 1, 0, O_PNOTE, tbuf2 },
    { K_CHECK, 9, 11, 52, 1, 0, O_REPAIR, "&Replace all files, including unchanged ones", &o_repair },
    NAV("&Next >>"),
};

static int o_event(PAGE *pg, int id)
{
    if (id == O_GROUP) {
        enable(pg, O_GEDIT, o_group);
        enable(pg, O_GLABEL, o_group);
        return 0;
    }
    return simple_event(pg, id);
}

static int page_options(void)
{
    PAGE pg;
    int r, links = setup_has_links();
    memset(&pg, 0, sizeof pg);
    pg.title = "Setup"; pg.w = W; pg.h = H;
    pg.c = o_c; pg.n = sizeof o_c / sizeof o_c[0];
    pg.event = o_event;
    o_c[2].text = S.host == HOST_WIN3 ? "Create a Program Manager &group"
                                      : "Create &Start menu shortcuts";
    o_group = S.opt_group; o_desk = S.opt_desk; o_path = S.opt_path; o_repair = S.repair;
    strlcpy0(o_gname, S.group, sizeof o_gname);
    if (sys_path_registry())
        sprintf(tbuf2, "(user environment; programs started later see it)");
    else
        sprintf(tbuf2, "(a SET PATH line is added to %c:\\AUTOEXEC.BAT)", sys_bootdrive());
    {   /* without shortcut options the PATH option moves up */
        int y = links ? 8 : 3;
        ui_ctrl(&pg, O_PATH)->y = (u8)y;
        ui_ctrl(&pg, O_PNOTE)->y = (u8)(y + 1);
        ui_ctrl(&pg, O_REPAIR)->y = (u8)(y + 3);
    }
    show(&pg, O_GROUP, links);
    show(&pg, O_GLABEL, links);
    show(&pg, O_GEDIT, links);
    show(&pg, O_DESK, setup_has_desk());
    show(&pg, O_REPAIR, S.have_old);
    enable(&pg, O_GEDIT, o_group);
    enable(&pg, O_GLABEL, o_group);
    pg.focus = links ? O_GROUP : O_PATH;
    for (;;) {
        r = ui_run(&pg);
        if (r != ID_OK) break;
        if (links && o_group && !o_gname[0]) {
            msg("Please enter a name for the program group.", MSG_OK | MSG_WARN);
            continue;
        }
        if (strpbrk(o_gname, "\\/:*?\"<>|()[],")) {
            msg("The group name cannot contain any of these characters:\n\\ / : * ? \" < > | ( ) [ ] ,",
                MSG_OK | MSG_WARN);
            continue;
        }
        break;
    }
    S.opt_group = o_group; S.opt_desk = o_desk; S.opt_path = o_path; S.repair = o_repair;
    strlcpy0(S.group, o_gname, sizeof S.group);
    return r;
}

/* Ready ---------------------------------------------------------------------------- */
static CTRL r_c[] = {
    { K_ICON,  1, 1, 6, 3, 0, 0 },
    { K_TEXT,  9, 1, 52, 1, CF_HEAD, 0, headbuf },
    { K_TEXT,  9, 3, 52, 10, 0, 0, tbuf },
    NAV("&Install"),
};

static int page_ready(void)
{
    PAGE pg;
    char a[16];
    int i, first, r;

    for (;;) {
        first = 1;
        setup_plan();
        head(S.have_old ? "Ready to update" : "Ready to install");
        {
            char list[400], wrapped[480], *d, *q;
            list[0] = 0;
            for (i = 0; i < S.ncomp; i++)
                if (S.comp[i].sel && S.comp[i].avail) {
                    if (strlen(list) > sizeof list - NAMELEN - 8) { strcat(list, ", ..."); break; }
                    sprintf(list + strlen(list), "%s%s", first ? "" : ", ", S.comp[i].name);
                    first = 0;
                }
            if (first) strcpy(list, "(none)");
            wrap_text(list, wrapped, 49);
            sprintf(tbuf, "Destination directory:\n   %s\nComponents:\n   ", S.dir);
            for (d = tbuf + strlen(tbuf), q = wrapped; *q; q++) {   /* indent */
                *d++ = *q;
                if (*q == '\n') { strcpy(d, "   "); d += 3; }
            }
            *d = 0;
        }
        if (S.have_old)
            sprintf(tbuf + strlen(tbuf), "\n\nFiles: %d new, %d to update, %d unchanged, %d to remove",
                    S.n_new, S.n_upd, S.n_same, S.n_del);
        else
            sprintf(tbuf + strlen(tbuf), "\n\nFiles: %d", S.n_new);
        sprintf(tbuf + strlen(tbuf), "\nData to copy: %s\n\n", fmt_size(a, S.bytes_copy));
        if (!S.n_new && !S.n_upd && !S.n_del)
            strcat(tbuf, "All files are up to date. ");
        strcat(tbuf, "Press Install to continue.");

        memset(&pg, 0, sizeof pg);
        pg.title = "Setup"; pg.w = W; pg.h = H;
        pg.c = r_c; pg.n = sizeof r_c / sizeof r_c[0];
        pg.event = simple_event;
        pg.focus = ID_OK;
        r = ui_run(&pg);
        if (r != ID_OK) return r;
        if (S.kb_need > fs_free_kb(S.dir)) {
            sprintf(tbuf2, "There is not enough free space on drive %c:.\n\n%lu KB are needed. "
                    "Free some space and press Retry.", toupper((u8)S.dir[0]),
                    (unsigned long)S.kb_need);
            r = msg(tbuf2, MSG_RSA | MSG_ERROR);
            if (r == ID_RETRY) continue;
            if (r == ID_ABORT) return ID_CANCEL;
        }
        return ID_OK;
    }
}

/* Done -------------------------------------------------------------------------------- */
enum { F_README = 100 };
static int f_readme = 1;
static CTRL f_c[] = {
    { K_ICON,   1, 1, 6, 3, 0, 0 },
    { K_TEXT,   9, 1, 52, 1, CF_HEAD, 0, headbuf },
    { K_TEXT,   9, 3, 52, 7, 0, 0, tbuf },
    { K_CHECK,  9, 11, 52, 1, 0, F_README, "&View the README file now", &f_readme },
    { K_BUTTON, 50, BY, 12, 1, CF_DEFAULT | CF_CANCEL, ID_OK, "&Finish" },
};

static void page_done(int ok, int removed)
{
    PAGE pg;
    char path[PATHLEN];
    int readme;
    memset(&pg, 0, sizeof pg);
    pg.title = "Setup"; pg.w = W; pg.h = H;
    pg.c = f_c; pg.n = sizeof f_c / sizeof f_c[0];
    pg.event = simple_event;
    pg.focus = ID_OK;
    path_join(path, S.dir, S.readme[0] ? S.readme : "README.TXT");
    readme = ok && !removed && fs_exists(path);
    if (removed) {
        head(ok ? "Uninstall complete" : "Uninstall incomplete");
        if (ok) sprintf(tbuf, "%s has been removed from your computer.", S.product);
        else sprintf(tbuf, "%s has been removed, but some files could not be deleted. "
                     "You can delete them yourself from %s.", S.product, S.dir);
    } else if (ok) {
        head("Setup complete");
        sprintf(tbuf, "%s %s has been %s in\n%s\n\n", S.product, S.version,
                S.have_old ? "updated" : "installed", S.dir);
        if (S.opt_group && setup_has_links())
            sprintf(tbuf + strlen(tbuf), "The programs are in the \"%s\" %s.\n\n", S.group,
                    S.host == HOST_WIN3 ? "program group" : "Start menu folder");
        if (S.host == HOST_DOS && S.opt_path)
            strcat(tbuf, "Restart the computer to use the new PATH.\n\n");
        strcat(tbuf, "Press Finish to close Setup.");
    } else {
        head("Setup was interrupted");
        sprintf(tbuf, "%s was not completely installed. Files that were copied are recorded, "
                "so you can run Setup again later to finish the installation or to remove it.",
                S.product);
    }
    show(&pg, F_README, readme);
    f_readme = 1;
    ui_run(&pg);
    if (readme && f_readme) {
        if (S.host == HOST_DOS) ui_view(S.readme[0] ? S.readme : "README.TXT", path);
        else sys_readme(path);
    }
}

/* ---- flows ------------------------------------------------------------------------ */

static int do_uninstall(void)
{
    int ok;
    if (!S.silent) {
        sprintf(tbuf2, "Do you want to remove %s %s and all of its components from %s?",
                S.product, S.version[0] ? S.version : "", S.dir);
        if (ui_msg("Uninstall", tbuf2, MSG_YESNO | MSG_QUEST) != ID_YES) return 1;
    }
    ok = setup_uninstall() == 0;
    if (!S.silent) page_done(ok, 1);
    return ok ? 0 : 1;
}

static void apply_comp_list(void)
{
    int i;
    if (!only_comps) return;
    for (i = 0; i < S.ncomp; i++) {
        char *p = comp_list;
        S.comp[i].sel = S.comp[i].required && S.comp[i].avail;
        while (*p) {
            char id[16], *e = strchr(p, ',');
            unsigned n = e ? (unsigned)(e - p) : (unsigned)strlen(p);
            if (n >= sizeof id) n = sizeof id - 1;
            memcpy(id, p, n); id[n] = 0;
            if (streqi(id, S.comp[i].id) && S.comp[i].avail) S.comp[i].sel = 1;
            p += n;
            if (*p) p++;
        }
    }
}

static int install_flow(void)
{
    enum { ST_WELCOME, ST_DIR, ST_COMPS, ST_OPTS, ST_READY, ST_GO };
    int st = ST_WELCOME, r, ok;
    int from_dir = 0;

    while (st != ST_GO) {
        switch (st) {
        case ST_WELCOME:
            w_choice = 0;
            r = page_welcome();
            if (r == ID_CANCEL) { if (confirm_quit()) return 1; break; }
            if (S.have_old && w_choice == 2) return do_uninstall();
            if (S.have_old && w_choice == 0) { setup_select_defaults(); from_dir = 0; st = ST_COMPS; }
            else {
                if (S.have_old) {
                    setup_forget_old();
                    if (!sys_default_dir(S.dir))
                        strlcpy0(S.dir, S.host == HOST_DOS ? S.dir_dos : S.dir_win, sizeof S.dir);
                }
                setup_select_defaults();
                from_dir = 1;
                st = ST_DIR;
            }
            break;
        case ST_DIR:
            r = page_dir();
            if (r == ID_CANCEL) { if (confirm_quit()) return 1; break; }
            st = r == ID_BACK ? ST_WELCOME : ST_COMPS;
            if (r == ID_BACK && S.have_old) { setup_forget_old(); }
            break;
        case ST_COMPS:
            r = page_comps();
            if (r == ID_CANCEL) { if (confirm_quit()) return 1; break; }
            st = r == ID_BACK ? (from_dir ? ST_DIR : ST_WELCOME) : ST_OPTS;
            break;
        case ST_OPTS:
            r = page_options();
            if (r == ID_CANCEL) { if (confirm_quit()) return 1; break; }
            st = r == ID_BACK ? ST_COMPS : ST_READY;
            break;
        case ST_READY:
            r = page_ready();
            if (r == ID_CANCEL) { if (confirm_quit()) return 1; break; }
            st = r == ID_BACK ? ST_OPTS : ST_GO;
            break;
        }
    }
    ok = setup_install() == 0;
    page_done(ok, 0);
    return ok ? 0 : 1;
}

static int silent_install(void)
{
    char a[16];
    setup_select_defaults();
    if (!S.have_old) S.opt_desk = 0;
    apply_comp_list();
    setup_plan();
    sprintf(tbuf2, "%s %s -> %s: %d new, %d updated, %d unchanged, %d removed (%s)",
            S.product, S.version, S.dir, S.n_new, S.n_upd, S.n_same, S.n_del,
            fmt_size(a, S.bytes_copy));
    out_line(tbuf2);
    if (S.kb_need > fs_free_kb(S.dir) && fs_isdir(S.dir)) {
        out_line("Not enough disk space.");
        return 1;
    }
    if (setup_install()) return 1;
    out_line("Done.");
    return 0;
}

static void usage(void)
{
    const char *text =
        "SETUP [/S] [/U] [/D=dir] [/C=comp,...] [/PATH] [/NOLINKS] [/REPAIR]\n\n"
        "/S        silent: install or update without questions\n"
        "/U        remove the installation\n"
        "/D=dir    destination directory\n"
        "/C=list   components to install (silent mode)\n"
        "/PATH     add the directory to the PATH\n"
        "/NOLINKS  no program group or shortcuts\n"
        "/REPAIR   copy all files, even unchanged ones";
    if (S.silent || S.host == HOST_DOS) out_line(text);
    else ui_msg("Setup", text, MSG_OK | MSG_INFO);
}

int setup_main(int argc, char **argv)
{
    char path[PATHLEN], dir[PATHLEN];
    int i, rc, help = 0, nolinks = 0, addpath = 0, found;

    setup_init();
    dir[0] = 0;
    strlcpy0(S.self, argv[0], sizeof S.self);
    path_dir(S.srcdir, S.self);
    if (!S.srcdir[0]) strcpy(S.srcdir, ".\\");
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if (*a != '/' && *a != '-') { help = 1; continue; }
        a++;
        if (streqi(a, "S")) S.silent = 1;
        else if (streqi(a, "U")) S.uninstall = 1;
        else if (streqi(a, "H")) S.handoff = 1;
        else if (streqi(a, "PATH")) addpath = 1;
        else if (streqi(a, "NOLINKS")) nolinks = 1;
        else if (streqi(a, "REPAIR")) S.repair = 1;
        else if (toupper((u8)a[0]) == 'D' && (a[1] == '=' || a[1] == ':'))
            strlcpy0(dir, a + 2, sizeof dir);
        else if (toupper((u8)a[0]) == 'W' && a[1] == '=')
            S.wait_pid = strtoul(a + 2, NULL, 10);
        else if (toupper((u8)a[0]) == 'C' && (a[1] == '=' || a[1] == ':')) {
            strlcpy0(comp_list, a + 2, sizeof comp_list);
            only_comps = 1;
        } else help = 1;
    }
    if (help) { usage(); return 2; }
    {
        unsigned n = (unsigned)strlen(dir);
        while (n > 3 && dir[n - 1] == '\\') dir[--n] = 0;
    }

    path_join(path, S.srcdir, INF_NAME);
    rc = setup_load_inf(path);
    if (rc == -1) {
        /* no manifest: this is the installed copy, i.e. the uninstaller */
        S.maint = 1;
        strlcpy0(S.dir, dir[0] ? dir : S.srcdir, sizeof S.dir);
        {
            unsigned n = (unsigned)strlen(S.dir);
            if (n > 3 && S.dir[n - 1] == '\\') S.dir[n - 1] = 0;
        }
        if (setup_read_log(S.dir)) {
            sprintf(S.err, "%s was not found in %s, and %s is not on the setup disk.",
                    LOG_NAME, S.dir, INF_NAME);
            if (!S.silent && ui_init() == 0) {
                ui_msg("Setup", S.err, MSG_OK | MSG_ERROR);
                ui_done();
            } else out_line(S.err);
            return 1;
        }
        S.uninstall = 1;
    } else if (rc == -2) {
        sprintf(S.err, "This setup disk has no files for %s.", host_label(S.host));
        if (!S.silent && ui_init() == 0) { ui_msg("Setup", S.err, MSG_OK | MSG_ERROR); ui_done(); }
        else out_line(S.err);
        return 1;
    } else {
        found = 0;
        if (dir[0]) strlcpy0(S.dir, dir, sizeof S.dir);
        else if ((found = sys_find_existing(S.dir)) == 0) {
            if (!sys_default_dir(S.dir))
                strlcpy0(S.dir, S.host == HOST_DOS ? S.dir_dos : S.dir_win, sizeof S.dir);
        }
        if (setup_read_log(S.dir) && found) {
            if (!sys_default_dir(S.dir))
                strlcpy0(S.dir, S.host == HOST_DOS ? S.dir_dos : S.dir_win, sizeof S.dir);
            setup_read_log(S.dir);
        }
        if (S.uninstall && !S.have_old) {
            sprintf(S.err, "%s is not installed in %s.", S.product, S.dir);
            if (!S.silent && ui_init() == 0) { ui_msg("Setup", S.err, MSG_OK | MSG_ERROR); ui_done(); }
            else out_line(S.err);
            return 1;
        }
    }
    setup_select_defaults();
    if (nolinks) S.opt_group = S.opt_desk = 0;
    if (addpath) S.opt_path = 1;

    if (S.uninstall && sys_uninstall_relaunch()) return 0;
    if (S.wait_pid) sys_wait_process(S.wait_pid);
    if (S.silent) {
        if (S.uninstall) return do_uninstall();
        if (!path_valid(S.dir)) { out_line("Invalid destination directory."); return 1; }
        return silent_install();
    }

    if (ui_init()) { out_line("Setup cannot start its user interface."); return 1; }
    {
        char title[80], sub[100], foot[100];
        sprintf(title, "%s", S.product);
        sprintf(sub, S.uninstall ? "Uninstall" : "Setup %s for %s", S.version, host_label(S.host));
        sprintf(foot, "%s%s%s", S.publisher[0] ? "(c) " : "", S.publisher,
                S.hostname[0] ? "" : "");
        ui_backdrop(title, sub, foot);
    }
    rc = S.uninstall ? do_uninstall() : install_flow();
    ui_done();
    return rc;
}
