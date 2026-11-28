/* Retrolities Setup - the install engine.
 *
 * SETUP.INF (on the setup media) lists the components and, per host, the
 * files with their size and CRC-32.  SETUP.LOG (in the destination) records
 * what was installed.  Planning compares the two and the files on disk:
 *
 *   new       not in the destination yet              copied
 *   update    present but different (CRC or size)      replaced
 *   same      present and identical                    left alone
 *   remove    in the log but no longer wanted          deleted
 *
 * Files are copied to NAME.$$$, verified against the manifest CRC, and only
 * then replace the old file, so an interrupted update never leaves a
 * half-written program behind.
 */
#include "setup.h"

#if RETRO_BITS == 16
SETUP __far *setup_state;
#else
SETUP S;
#endif

static const char *const host_names[] = {
    "D", "MS-DOS",
    "3", "Windows 3.x",
    "9", "Windows 95/98/ME",
    "N", "Windows NT/2000/XP",
    "X", "64-bit Windows",
};

const char *host_label(char host)
{
    unsigned i;
    for (i = 0; i < sizeof host_names / sizeof host_names[0]; i += 2)
        if (host_names[i][0] == host) return host_names[i + 1];
    return "?";
}

int host_match(const char *hosts)
{
    return strchr(hosts, S.host) != NULL;
}

void setup_init(void)
{
#if RETRO_BITS == 16
    if (!setup_state) setup_state = (SETUP __far *)malloc(sizeof(SETUP));
    if (!setup_state) { out_line("Not enough memory to run Setup."); exit(1); }
#endif
    memset(&S, 0, sizeof S);
    strcpy(S.product, "Retrolities");
    strcpy(S.version, "1.0");
    strcpy(S.group, "Retrolities");
    strcpy(S.dir_dos, "C:\\RETRO");
    strcpy(S.dir_win, "C:\\RETRO");
    S.opt_group = S.opt_desk = 1;
    S.host = sys_host();
    sys_hostname(S.hostname, sizeof S.hostname);
}

/* ---- SETUP.INF ------------------------------------------------------------ */

static int find_comp(const char *id)
{
    int i;
    for (i = 0; i < S.ncomp; i++)
        if (streqi(S.comp[i].id, id)) return i;
    return -1;
}

static void inf_line(const char *sec, char *line, void *ctx)
{
    char *f[8], *k, *v;
    (void)ctx;
    if (streqi(sec, "Setup")) {
        if (!ini_kv(line, &k, &v)) return;
        if (streqi(k, "Product")) strlcpy0(S.product, v, sizeof S.product);
        else if (streqi(k, "Version")) strlcpy0(S.version, v, sizeof S.version);
        else if (streqi(k, "Publisher")) strlcpy0(S.publisher, v, sizeof S.publisher);
        else if (streqi(k, "Group")) strlcpy0(S.group, v, sizeof S.group);
        else if (streqi(k, "Readme")) strlcpy0(S.readme, v, sizeof S.readme);
        else if (streqi(k, "DirDOS")) strlcpy0(S.dir_dos, v, sizeof S.dir_dos);
        else if (streqi(k, "DirWin")) strlcpy0(S.dir_win, v, sizeof S.dir_win);
    } else if (streqi(sec, "Components")) {
        COMP *c;
        if (S.ncomp >= MAXCOMP) return;
        split(line, '|', f, 4);
        c = &S.comp[S.ncomp++];
        strlcpy0(c->id, f[0], sizeof c->id);
        strlcpy0(c->name, f[1][0] ? f[1] : f[0], sizeof c->name);
        strlcpy0(c->desc, f[2], sizeof c->desc);
        c->required = strchr(f[3], 'R') != NULL;
    } else if (streqi(sec, "Files")) {
        FENT *e;
        int ci;
        split(line, '|', f, 8);
        if (!host_match(f[1]) || S.nfile >= MAXFILE) return;
        if ((ci = find_comp(f[0])) < 0) return;
        e = &S.file[S.nfile++];
        memset(e, 0, sizeof *e);
        e->comp = (u8)ci;
        strlcpy0(e->src, f[2], sizeof e->src);
        strlcpy0(e->dst, f[3][0] ? f[3] : f[2], sizeof e->dst);
        e->size = (u32)strtoul(f[4], NULL, 10);
        e->crc = hex32(f[5]);
        if (strchr(f[6], 'S')) e->flags |= FF_LINK;
        if (strchr(f[6], 'D')) e->flags |= FF_DESK;
        strlcpy0(e->link, f[7], sizeof e->link);
        S.comp[ci].avail = 1;
        S.comp[ci].size += e->size;
    }
}

int setup_load_inf(const char *path)
{
    if (ini_read(path, inf_line, NULL)) return -1;
    if (!S.nfile) return -2;            /* nothing for this host */
    return 0;
}

/* ---- SETUP.LOG ------------------------------------------------------------ */

static char log_product[NAMELEN];

static void log_line(const char *sec, char *line, void *ctx)
{
    char *f[4], *k, *v;
    (void)ctx;
    if (streqi(sec, "Install")) {
        if (!ini_kv(line, &k, &v)) return;
        if (streqi(k, "Product")) strlcpy0(log_product, v, sizeof log_product);
        else if (streqi(k, "Version")) strlcpy0(S.oldver, v, sizeof S.oldver);
        else if (streqi(k, "Group")) strlcpy0(S.oldgroup, v, sizeof S.oldgroup);
        else if (streqi(k, "Links")) S.old_group = atoi(v);
        else if (streqi(k, "Desktop")) S.old_desk = atoi(v);
        else if (streqi(k, "Path")) S.old_path = atoi(v);
        else if (streqi(k, "PathLine")) strlcpy0(S.old_pathline, v, sizeof S.old_pathline);
        else if (streqi(k, "Components")) {
            char *c = v;
            while (*c) {
                char *e = strchr(c, ','), id[12];
                int i;
                if (e) *e = 0;
                strlcpy0(id, c, sizeof id);
                if ((i = find_comp(id)) >= 0) S.comp[i].inst = 1;
                if (!e) break;
                c = e + 1;
            }
        }
    } else if (streqi(sec, "Files")) {
        OLDF *o;
        if (S.nold >= MAXFILE) return;
        split(line, '|', f, 4);
        o = &S.old[S.nold++];
        memset(o, 0, sizeof *o);
        strlcpy0(o->dst, f[0], sizeof o->dst);
        o->size = (u32)strtoul(f[1], NULL, 10);
        o->crc = hex32(f[2]);
        strlcpy0(o->comp, f[3], sizeof o->comp);
        o->act = A_KEEP;
    } else if (streqi(sec, "Links")) {
        if (S.nlink < MAXLINK) strlcpy0(S.oldlink[S.nlink++], line, PATHLEN);
    }
}

void setup_forget_old(void)
{
    int i;
    S.have_old = 0;
    S.nold = S.nlink = 0;
    S.oldver[0] = S.oldgroup[0] = S.old_pathline[0] = 0;
    S.old_group = S.old_desk = S.old_path = 0;
    for (i = 0; i < S.ncomp; i++) S.comp[i].inst = 0;
}

/* Reads dir\SETUP.LOG.  Returns 0 if an installation of this product was
 * found, -1 if there is none, -2 if it belongs to another product. */
int setup_read_log(const char *dir)
{
    char path[PATHLEN];
    setup_forget_old();
    path_join(path, dir, LOG_NAME);
    log_product[0] = 0;
    if (ini_read(path, log_line, NULL)) return -1;
    if (S.maint) {
        strlcpy0(S.product, log_product, sizeof S.product);
        strlcpy0(S.version, S.oldver, sizeof S.version);
        strlcpy0(S.group, S.oldgroup, sizeof S.group);
    } else if (!streqi(log_product, S.product)) {
        setup_forget_old();
        return -2;
    }
    S.have_old = 1;
    return 0;
}

void setup_select_defaults(void)
{
    int i;
    for (i = 0; i < S.ncomp; i++) {
        COMP *c = &S.comp[i];
        if (!c->avail) c->sel = 0;
        else if (c->required) c->sel = 1;
        else c->sel = S.have_old ? c->inst : 1;
    }
    if (S.have_old) {
        S.opt_group = S.old_group;
        S.opt_desk = S.old_desk;
        S.opt_path = S.old_path;
        if (S.oldgroup[0]) strlcpy0(S.group, S.oldgroup, sizeof S.group);
    }
}

/* ---- planning --------------------------------------------------------------- */

void setup_plan(void)
{
    int i, j;
    u32 need = 0, biggest = 0;

    S.n_new = S.n_upd = S.n_same = S.n_del = 0;
    S.bytes_copy = 0;
    for (i = 0; i < S.nfile; i++) {
        FENT *f = &S.file[i];
        char path[PATHLEN];
        u32 crc, size;
        f->done = 0;
        if (!S.comp[f->comp].sel) { f->act = A_SKIP; continue; }
        path_join(path, S.dir, f->dst);
        if (fs_crc(path, &crc, &size)) {
            f->act = A_NEW;
            need += f->size;
        } else if (crc != f->crc || size != f->size || S.repair) {
            f->act = A_UPDATE;
            if (f->size > size) need += f->size - size;
            if (f->size > biggest) biggest = f->size;
        } else
            f->act = A_SAME;
        if (f->act == A_NEW) S.n_new++;
        else if (f->act == A_UPDATE) S.n_upd++;
        else S.n_same++;
        if (f->act != A_SAME) {
            S.bytes_copy += f->size;
            need += 4096;               /* directory entry and cluster slack */
        }
    }
    for (j = 0; j < S.nold; j++) {
        OLDF *o = &S.old[j];
        o->act = A_REMOVE;
        o->gone = 0;
        for (i = 0; i < S.nfile; i++)
            if (S.file[i].act != A_SKIP && streqi(S.file[i].dst, o->dst)) {
                o->act = A_KEEP;
                break;
            }
        if (o->act == A_REMOVE) S.n_del++;
    }
    S.kb_need = (need + biggest + 1023) / 1024;
}

/* ---- PATH in AUTOEXEC.BAT (DOS, Windows 3.x and 9x) -------------------------- */

static void autoexec_name(char *path)
{
    sprintf(path, "%c:\\AUTOEXEC.BAT", sys_bootdrive());
}

static int path_add_autoexec(const char *dir)
{
    char file[20], bak[20], line[300];
    int last = '\n', found = 0;
    FILE *f;

    autoexec_name(file);
    if ((f = fopen(file, "rb")) != NULL) {
        while (fgets(line, sizeof line, f)) {
            const char *p = line;
            unsigned n = (unsigned)strlen(line);
            if (n) last = line[n - 1];
            while (*p == ' ' || *p == '\t' || *p == '@') p++;
            if ((strnieq(p, "PATH", 4) || strnieq(p, "SET PATH", 8)) && stristr(p, dir)) {
                const char *q = stristr(p, dir) + strlen(dir);
                if (*q == ';' || *q == '\\' || *q == '\r' || *q == '\n' || !*q) found = 1;
            }
        }
        fclose(f);
        if (found) return 0;            /* already on the PATH */
        strcpy(bak, file);
        strcpy(bak + strlen(bak) - 3, "RTX");
        {
            u32 crc;
            fs_copy(file, bak, &crc, NULL);
        }
    }
    sprintf(S.old_pathline, "SET PATH=%%PATH%%;%s", dir);
    if ((f = fopen(file, "ab")) == NULL) { S.old_pathline[0] = 0; return -1; }
    if (last != '\n') fputs("\r\n", f);
    fputs(S.old_pathline, f);
    fputs("\r\n", f);
    fclose(f);
    return 1;
}

static void path_remove_autoexec(const char *text)
{
    char file[20], tmp[20], line[300];
    FILE *in, *out;
    int removed = 0;
    if (!text[0]) return;
    autoexec_name(file);
    strcpy(tmp, file);
    strcpy(tmp + strlen(tmp) - 3, "$$$");
    if ((in = fopen(file, "rb")) == NULL) return;
    if ((out = fopen(tmp, "wb")) == NULL) { fclose(in); return; }
    while (fgets(line, sizeof line, in)) {
        char cmp[300];
        unsigned n;
        strlcpy0(cmp, line, sizeof cmp);
        n = (unsigned)strlen(cmp);
        while (n && (cmp[n - 1] == '\r' || cmp[n - 1] == '\n' || cmp[n - 1] == ' ')) cmp[--n] = 0;
        if (!removed && streqi(cmp, text)) { removed = 1; continue; }
        fputs(line, out);
    }
    fclose(in);
    fclose(out);
    if (removed && fs_delete(file) == 0) fs_rename(tmp, file);
    else fs_delete(tmp);
}

int setup_path_supported(void)
{
    return 1;
}

static void path_apply(void)
{
    int want = S.opt_path && S.comp[0].sel;
    if (want && !S.old_path) {
        if (sys_path_registry()) S.old_path = sys_path_add(S.dir) >= 0;
        else S.old_path = path_add_autoexec(S.dir) >= 0;
    } else if (!want && S.old_path) {
        if (sys_path_registry()) sys_path_remove(S.dir);
        else path_remove_autoexec(S.old_pathline);
        S.old_path = 0;
        S.old_pathline[0] = 0;
    }
}

/* ---- install ------------------------------------------------------------------ */

int setup_has_links(void)
{
    int i;
    if (S.host == HOST_DOS) return 0;
    for (i = 0; i < S.nfile; i++)
        if (S.file[i].flags & FF_LINK) return 1;
    return 0;
}

int setup_has_desk(void)
{
    int i;
#if defined(RETRO_DOS) || defined(RETRO_WIN16)
    return 0;                   /* Program Manager has no desktop shortcuts */
#endif
    if (S.host == HOST_DOS || S.host == HOST_WIN3) return 0;
    for (i = 0; i < S.nfile; i++)
        if (S.file[i].flags & FF_DESK) return 1;
    return 0;
}

static void temp_name(char *tmp, const char *path)
{
    char *dot, *slash;
    strlcpy0(tmp, path, PATHLEN);
    dot = strrchr(tmp, '.');
    slash = strrchr(tmp, '\\');
    if (dot && (!slash || dot > slash)) *dot = 0;
    strlcat0(tmp, ".$$$", PATHLEN);
}

/* Removes dir\sub\ folders that became empty after deleting dst. */
static void prune_dirs(const char *dst)
{
    char rel[DSTLEN], path[PATHLEN];
    char *s;
    strlcpy0(rel, dst, sizeof rel);
    while ((s = strrchr(rel, '\\')) != NULL) {
        *s = 0;
        path_join(path, S.dir, rel);
        if (!fs_dir_empty(path) || fs_rmdir(path)) break;
    }
}

static const char *fs_msg(int rc)
{
    switch (rc) {
    case FS_ESRC:   return "The file cannot be read from the setup disk.";
    case FS_EDST:   return "The file cannot be created. The disk may be write-protected.";
    case FS_EWRITE: return "The file cannot be written. The disk may be full.";
    case FS_ECRC:   return "The copied file is damaged (CRC error). The setup disk may be bad.";
    }
    return "The old file cannot be replaced. Close any program that is using it.";
}

int setup_install(void)
{
    int i, aborted = 0;

    prog_begin("Installing", S.bytes_copy);
    while (fs_mkdirs(S.dir)) {
        sprintf(S.err, "The directory %s cannot be created.", S.dir);
        if (prog_error(S.err) != R_RETRY) { prog_end(); return -1; }
    }

    for (i = 0; i < S.nfile && !aborted; i++) {
        FENT *f = &S.file[i];
        char src[PATHLEN], dst[PATHLEN], tmp[PATHLEN], parent[PATHLEN];
        u32 crc;
        int rc;

        if (f->act == A_SAME) { f->done = 1; continue; }
        if (f->act != A_NEW && f->act != A_UPDATE) continue;
        path_join(src, S.srcdir, f->src);
        path_join(dst, S.dir, f->dst);
        path_dir(parent, dst);
        fs_mkdirs(parent);
        temp_name(tmp, dst);
        for (;;) {
            if (prog_file(f->act == A_NEW ? "Copying" : "Updating", f->dst)) { aborted = 1; break; }
            rc = fs_copy(src, tmp, &crc, prog_tick);
            if (rc == FS_ABORT) { aborted = 1; break; }
            if (rc == FS_OK && crc != f->crc) { fs_delete(tmp); rc = FS_ECRC; }
            if (rc == FS_OK) {
                if (fs_delete(dst) == 0 && fs_rename(tmp, dst) == 0) { f->done = 1; break; }
                fs_delete(tmp);
                rc = -1;
            }
            sprintf(S.err, "%s\n\n%s", f->dst, fs_msg(rc));
            rc = prog_error(S.err);
            if (rc == R_RETRY) continue;
            if (rc == R_SKIP) break;
            aborted = 1;
            break;
        }
    }

    if (!aborted) {
        for (i = 0; i < S.nold; i++) {
            OLDF *o = &S.old[i];
            char path[PATHLEN];
            if (o->act != A_REMOVE) continue;
            prog_file("Removing", o->dst);
            path_join(path, S.dir, o->dst);
            if (fs_delete(path) == 0) { o->gone = 1; prune_dirs(o->dst); }
        }
        if (S.host != HOST_DOS)
            prog_file("Creating", S.host == HOST_WIN3 ? "program group" : "shortcuts");
        sys_links_remove();
        S.nlink = 0;
        if (S.opt_group || S.opt_desk) sys_links_create();
        path_apply();
    }
    if (setup_write_log() == 0 && !aborted) sys_register();
    prog_end();
    return aborted ? -1 : 0;
}

int setup_write_log(void)
{
    char path[PATHLEN];
    FILE *f;
    int i, j, first = 1;

    path_join(path, S.dir, LOG_NAME);
    if ((f = fopen(path, "w")) == NULL) return -1;
    fprintf(f, "; %s installation log, written by Setup. Do not edit.\n", S.product);
    fprintf(f, "[Install]\nProduct=%s\nVersion=%s\nHost=%c\nGroup=%s\n",
            S.product, S.version, S.host, S.group);
    fprintf(f, "Links=%d\nDesktop=%d\nPath=%d\n", S.opt_group && setup_has_links(),
            S.opt_desk && setup_has_desk(), S.old_path);
    if (S.old_pathline[0]) fprintf(f, "PathLine=%s\n", S.old_pathline);
    fputs("Components=", f);
    for (i = 0; i < S.ncomp; i++) {
        int any = S.comp[i].sel;
        for (j = 0; j < S.nfile; j++)
            if (S.file[j].comp == i && S.file[j].done) any = 1;
        if (any) { fprintf(f, "%s%s", first ? "" : ",", S.comp[i].id); first = 0; }
    }
    fputs("\n[Files]\n", f);
    for (i = 0; i < S.nfile; i++)
        if (S.file[i].done)
            fprintf(f, "%s|%lu|%08lX|%s\n", S.file[i].dst, (unsigned long)S.file[i].size,
                    (unsigned long)S.file[i].crc, S.comp[S.file[i].comp].id);
    for (i = 0; i < S.nold; i++) {      /* old files that are still there */
        OLDF *o = &S.old[i];
        int dup = 0;
        if (o->gone) continue;
        for (j = 0; j < S.nfile; j++)
            if (S.file[j].done && streqi(S.file[j].dst, o->dst)) dup = 1;
        if (!dup)
            fprintf(f, "%s|%lu|%08lX|%s\n", o->dst, (unsigned long)o->size,
                    (unsigned long)o->crc, o->comp);
    }
    if (S.nlink) {
        fputs("[Links]\n", f);
        for (i = 0; i < S.nlink; i++) fprintf(f, "%s\n", S.oldlink[i]);
    }
    return fclose(f) == 0 ? 0 : -1;
}

/* ---- uninstall ------------------------------------------------------------------- */

int setup_uninstall(void)
{
    char path[PATHLEN];
    int i, j, left = 0;

    prog_begin("Removing", (u32)S.nold + 2);
    for (i = 0; i < S.nold; i++) {
        OLDF *o = &S.old[i];
        prog_file("Deleting", o->dst);
        path_join(path, S.dir, o->dst);
        if (fs_delete(path) == 0) { o->gone = 1; prune_dirs(o->dst); }
        else left++;
        prog_tick(1);
    }
    /* files still in use (the Setup that started this copy may be ending) */
    for (j = 0; left && j < 10; j++) {
        sys_sleep(500);
        for (i = 0; i < S.nold; i++) {
            OLDF *o = &S.old[i];
            if (o->gone) continue;
            path_join(path, S.dir, o->dst);
            if (fs_delete(path) == 0) { o->gone = 1; prune_dirs(o->dst); left--; }
        }
    }
    if (S.nlink) prog_file("Removing", S.host == HOST_WIN3 ? "program group" : "shortcuts");
    sys_links_remove();
    S.nlink = 0;
    S.opt_path = 0;
    S.comp[0].sel = 0;
    path_apply();
    sys_unregister();
    prog_tick(1);
    path_join(path, S.dir, LOG_NAME);
    if (left) {                         /* keep a log of what is left */
        for (i = 0; i < S.ncomp; i++) S.comp[i].sel = 0;
        S.nfile = 0;
        setup_write_log();
    } else {
        fs_delete(path);
        fs_rmdir(S.dir);
    }
    prog_tick(1);
    prog_end();
    return left ? -1 : 0;
}
