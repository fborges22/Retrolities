/* Retrolities Setup - shared definitions.
 *
 * The program is split in three layers:
 *
 *   core.c, inf.c, fsys.c   the install engine: reads the SETUP.INF manifest
 *                           and the SETUP.LOG of an existing installation,
 *                           plans which files are new, changed, unchanged or
 *                           obsolete, copies and verifies them (CRC-32) and
 *                           writes the log used by updates and uninstall;
 *   wizard.c                the dialogs (welcome, directory, components,
 *                           options, summary, progress, finish), described
 *                           once as pages of controls in character cells;
 *   tui.c / gui.c           a front end that shows those pages: a text mode
 *                           UI for DOS, native windows for Windows 3.x/9x/
 *                           NT/2000/x64;
 *   sysdos.c / syswin.c     system services: program groups and shortcuts,
 *                           Add/Remove Programs entry, PATH, hand-off to the
 *                           best Setup for the running Windows version.
 */
#ifndef SETUP_H
#define SETUP_H

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "retro.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;      /* 32 bits on every target (LLP64 on x64) */

#if RETRO_BITS == 16
#define PATHLEN 128
#else
#define PATHLEN 260
#endif

#define MAXCOMP  12
#define MAXFILE  128
#define MAXLINK  24
#define DSTLEN   24             /* relative name in the target, "DOS\X.EXE" */
#define SRCLEN   40             /* relative name on the setup media */
#define NAMELEN  40

#define INF_NAME "SETUP.INF"
#define LOG_NAME "SETUP.LOG"

/* Hosts: the system the files are installed for. */
#define HOST_DOS   'D'
#define HOST_WIN3  '3'          /* Windows 3.x */
#define HOST_WIN9X '9'          /* Windows 95/98/ME */
#define HOST_NT    'N'          /* Windows NT 4.0/2000/XP, 32-bit */
#define HOST_X64   'X'          /* 64-bit Windows (Vista to 11) */

/* File flags (manifest column 7) */
#define FF_LINK  1              /* S: program group / Start menu item */
#define FF_DESK  2              /* D: desktop shortcut candidate */

/* Planned actions */
enum { A_SKIP = 0, A_NEW, A_UPDATE, A_SAME, A_REMOVE, A_KEEP };

typedef struct {
    char id[12];
    char name[NAMELEN];
    char desc[64];
    u8   required;              /* always installed */
    u8   avail;                 /* has files for this host */
    u8   sel;                   /* selected by the user */
    u8   inst;                  /* present in the existing installation */
    u32  size;                  /* bytes for this host */
} COMP;

typedef struct {
    u8   comp;
    u8   flags;
    u8   act;
    u8   done;                  /* copied (or already current) */
    char src[SRCLEN];
    char dst[DSTLEN];
    char link[NAMELEN];
    u32  size, crc;
} FENT;

typedef struct {                /* a file listed in SETUP.LOG */
    char dst[DSTLEN];
    char comp[12];
    u32  size, crc;
    u8   act;                   /* A_KEEP or A_REMOVE */
    u8   gone;                  /* deleted */
} OLDF;

typedef struct {
    /* product (SETUP.INF [Setup]) */
    char product[NAMELEN], version[16], publisher[NAMELEN];
    char group[NAMELEN], readme[DSTLEN];
    char dir_dos[PATHLEN], dir_win[PATHLEN];

    char srcdir[PATHLEN];       /* the setup media, with a trailing '\' */
    char self[PATHLEN];         /* full path of this program */
    char dir[PATHLEN];          /* destination */
    char host;
    char hostname[48];

    int  ncomp, nfile, nold, nlink;
    COMP comp[MAXCOMP];
    FENT file[MAXFILE];
    OLDF old[MAXFILE];
    char oldlink[MAXLINK][PATHLEN];

    /* existing installation (SETUP.LOG) */
    int  have_old;
    char oldver[16], oldgroup[NAMELEN];
    int  old_group, old_desk, old_path;
    char old_pathline[PATHLEN + 24];

    /* options */
    int  opt_group, opt_desk, opt_path, opt_readme, repair;

    /* modes */
    int  maint;                 /* no manifest: uninstall only */
    int  silent;
    int  uninstall;
    int  handoff;               /* /H: started by another Setup */
    unsigned long wait_pid;     /* /W=pid: wait for that process to end */

    /* plan */
    int  n_new, n_upd, n_same, n_del;
    u32  bytes_copy;            /* bytes to copy */
    u32  kb_need;               /* additional space needed */

    char err[PATHLEN + 80];     /* last error message */
} SETUP;

#if RETRO_BITS == 16
/* allocated at start-up so the zero-filled state is not stored in the EXE */
extern SETUP __far *setup_state;
#define S (*setup_state)
#else
extern SETUP S;
#endif

/* ---- inf.c: text files ----------------------------------------------- */
typedef void (*INI_CB)(const char *section, char *line, void *ctx);
int  ini_read(const char *path, INI_CB cb, void *ctx);
int  ini_kv(char *line, char **key, char **val);
int  split(char *s, char sep, char **field, int max);
int  streqi(const char *a, const char *b);
int  strnieq(const char *a, const char *b, unsigned n);
const char *stristr(const char *hay, const char *needle);
void strlcpy0(char *dst, const char *src, unsigned size);
void strlcat0(char *dst, const char *src, unsigned size);
u32  hex32(const char *s);
int  vercmp(const char *a, const char *b);
char *fmt_size(char *buf, u32 bytes);
char *fmt_kb(char *buf, u32 kb);
void wrap_text(const char *src, char *dst, unsigned width);

/* ---- fsys.c: files ---------------------------------------------------- */
enum { FS_OK = 0, FS_ESRC, FS_EDST, FS_EWRITE, FS_ECRC, FS_ABORT };
typedef int (*FS_TICK)(u32 bytes);  /* nonzero aborts the copy */

int  fs_exists(const char *path);
int  fs_isdir(const char *path);
int  fs_mkdirs(const char *path);
int  fs_rmdir(const char *path);
int  fs_delete(const char *path);
int  fs_rename(const char *from, const char *to);
int  fs_crc(const char *path, u32 *crc, u32 *size);
int  fs_copy(const char *src, const char *dst, u32 *crc, FS_TICK tick);
u32  fs_free_kb(const char *path);
int  fs_dir_empty(const char *dir);
int  fs_dirs(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx);
u32  fs_drives(void);
void path_join(char *out, const char *dir, const char *name);
void path_dir(char *out, const char *path);
void path_slash(char *dir);
int  path_valid(const char *path);
int  path_same(const char *a, const char *b);
u32  crc32_update(u32 crc, const u8 *p, unsigned n);

/* ---- core.c: the engine ----------------------------------------------- */
void setup_init(void);
int  setup_load_inf(const char *path);
int  setup_read_log(const char *dir);
void setup_forget_old(void);
void setup_select_defaults(void);
void setup_plan(void);
int  setup_install(void);
int  setup_uninstall(void);
int  setup_write_log(void);
int  setup_has_links(void);
int  setup_has_desk(void);
int  setup_path_supported(void);
const char *host_label(char host);
int  host_match(const char *hosts);

/* progress hooks, provided by wizard.c */
void prog_begin(const char *title, u32 total);
int  prog_file(const char *verb, const char *name);   /* nonzero: cancel */
int  prog_tick(u32 bytes);                            /* nonzero: cancel */
void prog_end(void);
enum { R_ABORT = 0, R_RETRY, R_SKIP };
int  prog_error(const char *msg);       /* R_RETRY, R_SKIP or R_ABORT */

/* ---- sysdos.c / syswin.c ----------------------------------------------- */
char sys_host(void);
void sys_hostname(char *buf, unsigned size);
char sys_bootdrive(void);
int  sys_default_dir(char *dir);        /* nonzero if filled */
int  sys_find_existing(char *dir);      /* nonzero if an install was found */
int  sys_links_create(void);            /* group / Start menu / desktop */
void sys_links_remove(void);
void sys_register(void);                /* Add/Remove Programs, remembered dir */
void sys_unregister(void);
int  sys_path_add(const char *dir);     /* registry based PATH (NT) */
void sys_path_remove(const char *dir);
int  sys_path_registry(void);           /* PATH lives in the registry */
void sys_readme(const char *path);
int  sys_uninstall_relaunch(void);      /* nonzero: a temporary copy took over */
void sys_wait_process(unsigned long pid);
void sys_sleep(unsigned ms);
int  sys_handoff(const char *self, const char *cmdline);   /* Windows: exit code, -1 none */

/* ---- wizard.c ---------------------------------------------------------- */
int  setup_main(int argc, char **argv);
void out_line(const char *s);           /* silent mode console output */

#endif
