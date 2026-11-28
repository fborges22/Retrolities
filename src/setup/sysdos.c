/* Retrolities Setup - system services for DOS.
 *
 * DOS has no program groups or registry: the PATH goes to AUTOEXEC.BAT on
 * the boot drive (core.c) and an earlier installation is found through its
 * SETUP.LOG in the default directory.
 */
#include <dos.h>
#include <i86.h>
#include "setup.h"

char sys_host(void)
{
    return HOST_DOS;
}

void sys_hostname(char *buf, unsigned size)
{
    retro_host(buf, size);
}

char sys_bootdrive(void)
{
    union REGS r;
    r.w.ax = 0x3305;                    /* DOS 4.0+: boot drive in DL */
    r.h.dl = 0;
    intdos(&r, &r);
    if (r.h.dl >= 1 && r.h.dl <= 26) return (char)('A' + r.h.dl - 1);
    return 'C';
}

int sys_default_dir(char *dir)
{
    (void)dir;
    return 0;
}

int sys_find_existing(char *dir)
{
    char path[PATHLEN];
    path_join(path, S.dir_dos, LOG_NAME);
    if (!fs_exists(path)) return 0;
    strlcpy0(dir, S.dir_dos, PATHLEN);
    return 1;
}

int sys_links_create(void) { return 0; }
void sys_links_remove(void) { }
void sys_register(void) { }
void sys_unregister(void) { }
int sys_path_add(const char *dir) { (void)dir; return -1; }
void sys_path_remove(const char *dir) { (void)dir; }
int sys_path_registry(void) { return 0; }
void sys_readme(const char *path) { (void)path; }

/* DOS lets a running program delete its own file. */
int sys_uninstall_relaunch(void) { return 0; }
void sys_wait_process(unsigned long pid) { (void)pid; }
void sys_sleep(unsigned ms) { delay(ms); }
