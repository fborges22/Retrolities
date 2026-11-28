/* Retrolities Setup - file system helpers.
 *
 * DOS and Windows 3.x use DOS handles through the Open Watcom C library
 * (so file dates can be kept with _dos_getftime/_dos_setftime); the Win32
 * builds use the Win32 API.  Copies keep the source's date and time and
 * compute the CRC-32 of the data written.
 */
#include "setup.h"
#ifdef RETRO_WIN32
#include <windows.h>
#else
#include <dos.h>
#include <io.h>
#include <fcntl.h>
#include <direct.h>
#include <sys/stat.h>
#endif

static u32 crctab[256];

u32 crc32_update(u32 crc, const u8 *p, unsigned n)
{
    if (!crctab[1]) {
        u32 i, j, c;
        for (i = 0; i < 256; i++) {
            for (c = i, j = 0; j < 8; j++) c = (c & 1) ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
            crctab[i] = c;
        }
    }
    crc = ~crc;
    while (n--) crc = crctab[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

#if RETRO_BITS == 16
#define BUFSZ 8192
#else
#define BUFSZ 32768
#endif
static u8 *iobuf;

static int io_alloc(void)
{
    if (!iobuf) iobuf = (u8 *)malloc(BUFSZ);
    return iobuf != NULL;
}

/* ---- paths ---------------------------------------------------------------- */

void path_slash(char *dir)
{
    unsigned n = (unsigned)strlen(dir);
    if (n && dir[n - 1] != '\\' && dir[n - 1] != '/' && dir[n - 1] != ':')
        strlcat0(dir, "\\", PATHLEN);
}

void path_join(char *out, const char *dir, const char *name)
{
    char tmp[PATHLEN];
    strlcpy0(tmp, dir, sizeof tmp);
    path_slash(tmp);
    strlcat0(tmp, name, sizeof tmp);
    strlcpy0(out, tmp, PATHLEN);
}

void path_dir(char *out, const char *path)
{
    const char *p = path + strlen(path);
    while (p > path && p[-1] != '\\' && p[-1] != '/' && p[-1] != ':') p--;
    memmove(out, path, (unsigned)(p - path));
    out[p - path] = 0;
}

/* An absolute path: "C:\dir" (or a UNC path on Win32), without characters
 * that are not allowed in file names. */
int path_valid(const char *path)
{
    const char *p;
    unsigned n = (unsigned)strlen(path);
    if (n < 3 || n > PATHLEN - DSTLEN - 8) return 0;
#ifdef RETRO_WIN32
    if (path[0] == '\\' && path[1] == '\\') p = path + 2;
    else
#endif
    {
        if (!((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))
            || path[1] != ':' || path[2] != '\\')
            return 0;
        p = path + 3;
    }
    for (; *p; p++) {
        if (strchr("*?\"<>|:/", *p) || (u8)*p < 32) return 0;
#if RETRO_BITS == 16
        if (*p == ' ') return 0;            /* short names only */
#endif
        if (*p == '\\' && p[1] == '\\') return 0;
    }
#if RETRO_BITS == 16
    {   /* 8.3 components */
        const char *c = path + 3;
        while (*c) {
            unsigned base = 0, ext = 0, dot = 0;
            while (*c && *c != '\\') {
                if (*c == '.') { if (dot++) return 0; }
                else if (dot) ext++;
                else base++;
                c++;
            }
            if (base == 0 || base > 8 || ext > 3) return 0;
            if (*c) c++;
        }
    }
#endif
    return 1;
}

int path_same(const char *a, const char *b)
{
    char x[PATHLEN], y[PATHLEN];
    strlcpy0(x, a, sizeof x); path_slash(x);
    strlcpy0(y, b, sizeof y); path_slash(y);
    return streqi(x, y);
}

/* ---- Win32 ----------------------------------------------------------------- */
#ifdef RETRO_WIN32

int fs_exists(const char *path)
{
    return GetFileAttributes(path) != (DWORD)0xFFFFFFFF;
}

int fs_isdir(const char *path)
{
    DWORD a = GetFileAttributes(path);
    return a != (DWORD)0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int mkdir1(const char *p)
{
    return CreateDirectory(p, NULL) || fs_isdir(p) ? 0 : -1;
}

int fs_rmdir(const char *path)
{
    return RemoveDirectory(path) ? 0 : -1;
}

int fs_delete(const char *path)
{
    DWORD a = GetFileAttributes(path);
    if (a == (DWORD)0xFFFFFFFF) return 0;
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributes(path, a & ~FILE_ATTRIBUTE_READONLY);
    return DeleteFile(path) ? 0 : -1;
}

int fs_rename(const char *from, const char *to)
{
    return MoveFile(from, to) ? 0 : -1;
}

int fs_crc(const char *path, u32 *crc, u32 *size)
{
    DWORD got;
    HANDLE h;
    if (!io_alloc()) return -1;
    h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                   OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    *crc = 0; *size = 0;
    while (ReadFile(h, iobuf, BUFSZ, &got, NULL) && got) {
        *crc = crc32_update(*crc, iobuf, (unsigned)got);
        *size += got;
    }
    CloseHandle(h);
    return 0;
}

int fs_copy(const char *src, const char *dst, u32 *crc, FS_TICK tick)
{
    HANDLE in, out;
    FILETIME ct, at, wt;
    DWORD got, put;
    int rc = FS_OK;

    if (!io_alloc()) return FS_ESRC;
    in = CreateFile(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (in == INVALID_HANDLE_VALUE) return FS_ESRC;
    out = CreateFile(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) { CloseHandle(in); return FS_EDST; }
    *crc = 0;
    for (;;) {
        if (!ReadFile(in, iobuf, BUFSZ, &got, NULL)) { rc = FS_ESRC; break; }
        if (!got) break;
        if (!WriteFile(out, iobuf, got, &put, NULL) || put != got) { rc = FS_EWRITE; break; }
        *crc = crc32_update(*crc, iobuf, (unsigned)got);
        if (tick && tick(got)) { rc = FS_ABORT; break; }
    }
    if (rc == FS_OK && GetFileTime(in, &ct, &at, &wt)) SetFileTime(out, &ct, &at, &wt);
    CloseHandle(in);
    if (!CloseHandle(out) && rc == FS_OK) rc = FS_EWRITE;
    if (rc != FS_OK) DeleteFile(dst);
    return rc;
}

u32 fs_free_kb(const char *path)
{
    typedef BOOL (WINAPI *GDFSE)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);
    char root[PATHLEN];
    GDFSE fn;
    DWORD spc, bps, fc, tc;

    strlcpy0(root, path, sizeof root);
    if (root[0] == '\\' && root[1] == '\\') {      /* \\server\share\ */
        char *p = strchr(root + 2, '\\');
        if (p) p = strchr(p + 1, '\\');
        if (p) p[1] = 0; else path_slash(root);
    } else
        root[3] = 0;
    fn = (GDFSE)GetProcAddress(GetModuleHandle("KERNEL32.DLL"), "GetDiskFreeSpaceExA");
    if (fn) {
        ULARGE_INTEGER avail, total, freeb;
        if (fn(root, &avail, &total, &freeb)) {
            if (avail.u.HighPart >= 1024) return 0xFFFFFFFFUL;
            return (u32)(avail.u.HighPart << 22) | (u32)(avail.u.LowPart >> 10);
        }
    }
    if (GetDiskFreeSpace(root, &spc, &bps, &fc, &tc)) {
        u32 kbc = (u32)spc * bps / 1024;
        if (!kbc) return fc * spc * bps / 1024;
        if (fc > 0xFFFFFFFFUL / kbc) return 0xFFFFFFFFUL;
        return fc * kbc;
    }
    return 0xFFFFFFFFUL;          /* unknown: do not block the install */
}

int fs_dir_empty(const char *dir)
{
    char pat[PATHLEN];
    WIN32_FIND_DATA fd;
    HANDLE h;
    int empty = 1;
    path_join(pat, dir, "*.*");
    h = FindFirstFile(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 1;
    do {
        if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, "..")) { empty = 0; break; }
    } while (FindNextFile(h, &fd));
    FindClose(h);
    return empty;
}

int fs_dirs(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx)
{
    char pat[PATHLEN];
    WIN32_FIND_DATA fd;
    HANDLE h;
    path_join(pat, dir, "*.*");
    h = FindFirstFile(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && strcmp(fd.cFileName, ".")
            && strcmp(fd.cFileName, ".."))
            cb(fd.cFileName, ctx);
    } while (FindNextFile(h, &fd));
    FindClose(h);
    return 0;
}

u32 fs_drives(void)
{
    return (u32)GetLogicalDrives();
}

/* ---- DOS and Windows 3.x ------------------------------------------------------ */
#else

int fs_exists(const char *path)
{
    unsigned attr;
    return _dos_getfileattr(path, &attr) == 0 || fs_isdir(path);
}

int fs_isdir(const char *path)
{
    unsigned attr;
    unsigned n = (unsigned)strlen(path);
    if (n == 3 && path[1] == ':') {             /* root directory */
        char pat[8];
        struct find_t ft;
        sprintf(pat, "%c:\\*.*", path[0]);
        return _dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM | _A_VOLID, &ft) == 0
               || fs_free_kb(path) != 0;
    }
    return _dos_getfileattr(path, &attr) == 0 && (attr & _A_SUBDIR);
}

static int mkdir1(const char *p)
{
    return mkdir(p) == 0 || fs_isdir(p) ? 0 : -1;
}

int fs_rmdir(const char *path)
{
    return rmdir(path);
}

int fs_delete(const char *path)
{
    unsigned attr;
    if (_dos_getfileattr(path, &attr)) return 0;
    if (attr & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM)) _dos_setfileattr(path, _A_NORMAL);
    return remove(path) == 0 ? 0 : -1;
}

int fs_rename(const char *from, const char *to)
{
    return rename(from, to);
}

int fs_crc(const char *path, u32 *crc, u32 *size)
{
    int h, got;
    if (!io_alloc()) return -1;
    h = open(path, O_RDONLY | O_BINARY);
    if (h < 0) return -1;
    *crc = 0; *size = 0;
    while ((got = read(h, iobuf, BUFSZ)) > 0) {
        *crc = crc32_update(*crc, iobuf, (unsigned)got);
        *size += (unsigned)got;
    }
    close(h);
    return 0;
}

int fs_copy(const char *src, const char *dst, u32 *crc, FS_TICK tick)
{
    int in, out, got, rc = FS_OK;
    unsigned date, time;

    if (!io_alloc()) return FS_ESRC;
    in = open(src, O_RDONLY | O_BINARY);
    if (in < 0) return FS_ESRC;
    out = open(dst, O_WRONLY | O_BINARY | O_CREAT | O_TRUNC, S_IREAD | S_IWRITE);
    if (out < 0) { close(in); return FS_EDST; }
    *crc = 0;
    for (;;) {
        got = read(in, iobuf, BUFSZ);
        if (got < 0) { rc = FS_ESRC; break; }
        if (!got) break;
        if (write(out, iobuf, (unsigned)got) != got) { rc = FS_EWRITE; break; }
        *crc = crc32_update(*crc, iobuf, (unsigned)got);
        if (tick && tick((u32)got)) { rc = FS_ABORT; break; }
    }
    if (rc == FS_OK && _dos_getftime(in, &date, &time) == 0) _dos_setftime(out, date, time);
    close(in);
    if (close(out) != 0 && rc == FS_OK) rc = FS_EWRITE;
    if (rc != FS_OK) remove(dst);
    return rc;
}

u32 fs_free_kb(const char *path)
{
    struct diskfree_t df;
    int c = path[0];
    u32 kbc;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 'A' || c > 'Z' || path[1] != ':') return 0;
    if (_dos_getdiskfree((unsigned)(c - 'A' + 1), &df)) return 0;
    kbc = (u32)df.sectors_per_cluster * df.bytes_per_sector;
    return kbc >= 1024 ? (u32)df.avail_clusters * (kbc / 1024)
                       : (u32)df.avail_clusters * kbc / 1024;
}

int fs_dir_empty(const char *dir)
{
    char pat[PATHLEN];
    struct find_t ft;
    unsigned rc;
    path_join(pat, dir, "*.*");
    for (rc = _dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM | _A_RDONLY, &ft); rc == 0;
         rc = _dos_findnext(&ft))
        if (strcmp(ft.name, ".") && strcmp(ft.name, "..")) return 0;
    return 1;
}

int fs_dirs(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx)
{
    char pat[PATHLEN];
    struct find_t ft;
    unsigned rc;
    path_join(pat, dir, "*.*");
    rc = _dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM | _A_RDONLY, &ft);
    if (rc) return -1;
    for (; rc == 0; rc = _dos_findnext(&ft))
        if ((ft.attrib & _A_SUBDIR) && strcmp(ft.name, ".") && strcmp(ft.name, ".."))
            cb(ft.name, ctx);
    return 0;
}

/* Drives that DOS knows about (asks no "insert disk" questions). */
u32 fs_drives(void)
{
    unsigned cur, n, d, got;
    u32 mask = 0;
    _dos_getdrive(&cur);
    for (d = 1; d <= 26; d++) {
        _dos_setdrive(d, &n);
        _dos_getdrive(&got);
        if (got == d) mask |= 1UL << (d - 1);
    }
    _dos_setdrive(cur, &n);
    return mask;
}

#endif

int fs_mkdirs(const char *path)
{
    char tmp[PATHLEN];
    char *p;
    strlcpy0(tmp, path, sizeof tmp);
    p = tmp + strlen(tmp);
    if (p > tmp && (p[-1] == '\\' || p[-1] == '/')) *--p = 0;
    if (fs_isdir(tmp)) return 0;
    p = tmp;
    if (p[0] == '\\' && p[1] == '\\') {             /* skip \\server\share */
        p = strchr(p + 2, '\\');
        if (p) p = strchr(p + 1, '\\');
        if (!p) return -1;
    } else if (p[1] == ':')
        p += 2;
    for (p++; *p; p++) {
        if (*p == '\\') {
            *p = 0;
            if (mkdir1(tmp)) return -1;
            *p = '\\';
        }
    }
    return mkdir1(tmp);
}
