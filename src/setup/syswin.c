/* Retrolities Setup - system services for Windows.
 *
 *   Windows 3.x      Program Manager group through DDE; the installation
 *                    directory is remembered in WIN.INI.
 *   Windows 9x/NT/x64 Start menu folder and desktop shortcuts (IShellLink,
 *                    with Program Manager DDE as a fallback), an entry in
 *                    Add/Remove Programs, PATH in the user environment
 *                    (NT family) or AUTOEXEC.BAT (9x).
 *
 * Each Setup also hands over to the best build for the running system:
 * the Windows 3.x SETUP.EXE starts SETUP32.EXE on Windows 9x and
 * SETUPNT.EXE on NT; the 32-bit builds start SETUP64.EXE on 64-bit Windows.
 */
#include <windows.h>
#include <ddeml.h>
#include "setup.h"
#ifdef RETRO_WIN32
#include <shlobj.h>
#endif

#ifdef RETRO_WIN32
#define __export
#endif

extern HINSTANCE hInst;

/* ---- host ------------------------------------------------------------------ */

#if defined(RETRO_WIN32) && !defined(RETRO_WIN64)
static int is_wow64(void)
{
    typedef BOOL (WINAPI *ISWOW64)(HANDLE, PBOOL);
    ISWOW64 fn = (ISWOW64)GetProcAddress(GetModuleHandle("KERNEL32.DLL"), "IsWow64Process");
    BOOL w = FALSE;
    return fn && fn(GetCurrentProcess(), &w) && w;
}
#endif

char sys_host(void)
{
#if defined(RETRO_WIN64)
    return HOST_X64;
#elif defined(RETRO_WIN32)
    if (GetVersion() & 0x80000000UL) return HOST_WIN9X;
    return is_wow64() ? HOST_X64 : HOST_NT;
#else
    DWORD v = GetVersion();
    if (GetWinFlags() & 0x4000) return HOST_NT;          /* WF_WINNT: WOW */
    if (LOBYTE(LOWORD(v)) > 3 || (LOBYTE(LOWORD(v)) == 3 && HIBYTE(LOWORD(v)) >= 95))
        return HOST_WIN9X;
    return HOST_WIN3;
#endif
}

void sys_hostname(char *buf, unsigned size)
{
    retro_host(buf, size);
}

char sys_bootdrive(void)
{
    char win[PATHLEN];
    GetWindowsDirectory(win, sizeof win);
    return (win[0] >= 'A' && win[0] <= 'Z') || (win[0] >= 'a' && win[0] <= 'z')
           ? (char)(win[0] & ~0x20) : 'C';
}

/* Starts a program.  With wait (Win32 only) it returns the exit code
 * after the program ended; otherwise 0.  -1 if it could not be started. */
static int run(const char *cmd, int wait)
{
#ifdef RETRO_WIN32
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    DWORD code = 0;
    char buf[PATHLEN * 2 + 64];
    strlcpy0(buf, cmd, sizeof buf);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcess(NULL, buf, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return -1;
    if (wait) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
#else
    (void)wait;
    return WinExec(cmd, SW_SHOWNORMAL) >= 32 ? 0 : -1;
#endif
}

int sys_handoff(const char *self, const char *cmdline)
{
    static const char *const order[] = {
#if defined(RETRO_WIN16)
        "9SETUP32.EXE", "NSETUPNT.EXE", "NSETUP32.EXE",
#elif defined(RETRO_WIN9X)
        "XSETUP64.EXE", "NSETUPNT.EXE",
#elif defined(RETRO_WINNT)
        "XSETUP64.EXE",
#endif
        NULL
    };
    char dir[PATHLEN], exe[PATHLEN], cmd[PATHLEN * 2 + 64];
    char host = sys_host();
    int i, rc;
    if (stristr(cmdline, "/H")) return -1;
    path_dir(dir, self);
    for (i = 0; order[i]; i++) {
        if (order[i][0] != host) continue;
        path_join(exe, dir, order[i] + 1);
        if (path_same(exe, self) || !fs_exists(exe)) continue;
        sprintf(cmd, "\"%s\" %s /H", exe, cmdline);
#ifndef RETRO_WIN32
        sprintf(cmd, "%s %s /H", exe, cmdline);   /* Win16 WinExec: no quotes */
#endif
        if ((rc = run(cmd, stristr(cmdline, "/S") != NULL)) >= 0) return rc;
    }
    return -1;
}

/* ---- remembered installation ----------------------------------------------------- */

#ifdef RETRO_WIN32
static const char uninst_root[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\";

static int reg_get(HKEY root, const char *key, const char *name, char *out, DWORD size)
{
    HKEY k;
    DWORD type, n = size;
    LONG rc;
    if (RegOpenKeyEx(root, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    rc = RegQueryValueEx(k, name, NULL, &type, (LPBYTE)out, &n);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return 0;
    out[size - 1] = 0;
    return 1;
}
#endif

int sys_default_dir(char *dir)
{
#ifdef RETRO_WIN32
    char pf[PATHLEN];
    pf[0] = 0;
    if (S.host == HOST_X64 && GetEnvironmentVariable("ProgramW6432", pf, sizeof pf) == 0) pf[0] = 0;
    if (!pf[0] && GetEnvironmentVariable("ProgramFiles", pf, sizeof pf) == 0) pf[0] = 0;
    if (!pf[0] && !reg_get(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion",
                           "ProgramFilesDir", pf, sizeof pf))
        strcpy(pf, "C:\\Program Files");
    path_join(dir, pf, S.product);
    return 1;
#else
    (void)dir;
    return 0;
#endif
}

int sys_find_existing(char *dir)
{
    char path[PATHLEN], found[PATHLEN];
    found[0] = 0;
#ifdef RETRO_WIN32
    {
        char key[160];
        sprintf(key, "%s%s", uninst_root, S.product);
        if (!reg_get(HKEY_LOCAL_MACHINE, key, "InstallLocation", found, sizeof found)
            && !reg_get(HKEY_CURRENT_USER, key, "InstallLocation", found, sizeof found))
            found[0] = 0;
    }
#else
    GetProfileString(S.product, "InstallDir", "", found, sizeof found);
#endif
    if (!found[0]) {                    /* the default directory */
        if (!sys_default_dir(found))
            strlcpy0(found, S.host == HOST_DOS ? S.dir_dos : S.dir_win, sizeof found);
    }
    path_join(path, found, LOG_NAME);
    if (!fs_exists(path)) return 0;
    strlcpy0(dir, found, PATHLEN);
    return 1;
}

/* ---- Program Manager DDE ---------------------------------------------------------- */

HDDEDATA CALLBACK __export DdeCb(UINT type, UINT fmt, HCONV conv, HSZ h1, HSZ h2,
                                 HDDEDATA data, DWORD d1, DWORD d2)
{
    (void)type; (void)fmt; (void)conv; (void)h1; (void)h2; (void)data; (void)d1; (void)d2;
    return (HDDEDATA)0;
}

static int dde_exec(const char *cmd)
{
    DWORD inst = 0;
    HSZ hsz;
    HCONV conv;
    int ok = 0;
#ifdef RETRO_WIN32
    if (DdeInitialize(&inst, (PFNCALLBACK)DdeCb, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR) return 0;
#else
    FARPROC thunk = MakeProcInstance((FARPROC)DdeCb, hInst);
    if (DdeInitialize(&inst, (PFNCALLBACK)thunk, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR) {
        FreeProcInstance(thunk);
        return 0;
    }
#endif
    hsz = DdeCreateStringHandle(inst, "PROGMAN", CP_WINANSI);
    conv = DdeConnect(inst, hsz, hsz, NULL);
    if (conv) {
        ok = DdeClientTransaction((LPBYTE)cmd, (DWORD)strlen(cmd) + 1, conv, 0, 0,
                                  XTYP_EXECUTE, 15000, NULL) != 0;
        DdeDisconnect(conv);
    }
    DdeFreeStringHandle(inst, hsz);
    DdeUninitialize(inst);
#ifndef RETRO_WIN32
    FreeProcInstance(thunk);
#endif
    return ok;
}

static int dde_group(void)
{
    static char cmd[MAXFILE * 8 + 2048];
    int i, n = 0;
    sprintf(cmd, "[CreateGroup(%s)][ShowGroup(%s,1)]", S.group, S.group);
    for (i = 0; i < S.nfile; i++) {
        FENT *f = &S.file[i];
        char path[PATHLEN];
        if (!(f->flags & FF_LINK) || !f->done || !f->link[0]) continue;
        if (strlen(cmd) > sizeof cmd - PATHLEN - 80) break;
        path_join(path, S.dir, f->dst);
        sprintf(cmd + strlen(cmd), "[AddItem(\"%s\",\"%s\")]", path, f->link);
        n++;
    }
    if (!n || !dde_exec(cmd)) return 0;
    sprintf(S.oldlink[S.nlink++], "DDE:%s", S.group);
    return 1;
}

/* ---- shell links (Windows 9x and later) -------------------------------------------- */

#ifdef RETRO_WIN32
static const GUID clsid_link = { 0x00021401L, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID iid_link = { 0x000214EEL, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID iid_pfile = { 0x0000010BL, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static int special_dir(int csidl, char *out)
{
    LPITEMIDLIST pidl;
    IMalloc *mal;
    int ok = 0;
    if (SHGetSpecialFolderLocation(NULL, csidl, &pidl) != NOERROR) return 0;
    ok = SHGetPathFromIDListA(pidl, out) != 0;
    if (SHGetMalloc(&mal) == NOERROR) {
        mal->lpVtbl->Free(mal, pidl);
        mal->lpVtbl->Release(mal);
    }
    return ok;
}

static int make_link(const char *lnk, const char *target, const char *desc)
{
    IShellLinkA *sl;
    IPersistFile *pf;
    WCHAR wide[MAX_PATH];
    char wd[PATHLEN];
    HRESULT hr;
    hr = CoCreateInstance(&clsid_link, NULL, CLSCTX_INPROC_SERVER, &iid_link, (void **)&sl);
    if (FAILED(hr)) return 0;
    path_dir(wd, target);
    if (strlen(wd) > 3) wd[strlen(wd) - 1] = 0;
    sl->lpVtbl->SetPath(sl, target);
    sl->lpVtbl->SetWorkingDirectory(sl, wd);
    sl->lpVtbl->SetDescription(sl, desc);
    hr = sl->lpVtbl->QueryInterface(sl, &iid_pfile, (void **)&pf);
    if (SUCCEEDED(hr)) {
        MultiByteToWideChar(CP_ACP, 0, lnk, -1, wide, MAX_PATH);
        hr = pf->lpVtbl->Save(pf, wide, TRUE);
        pf->lpVtbl->Release(pf);
    }
    sl->lpVtbl->Release(sl);
    return SUCCEEDED(hr);
}

static void add_link(const char *path)
{
    if (S.nlink < MAXLINK) strlcpy0(S.oldlink[S.nlink++], path, PATHLEN);
}

static int shell_links(void)
{
    char base[PATHLEN], folder[PATHLEN], lnk[PATHLEN], target[PATHLEN], name[NAMELEN + 8];
    int i, made = 0, com;
    com = SUCCEEDED(CoInitialize(NULL));
    if (S.opt_group && special_dir(CSIDL_PROGRAMS, base)) {
        path_join(folder, base, S.group);
        fs_mkdirs(folder);
        for (i = 0; i < S.nfile; i++) {
            FENT *f = &S.file[i];
            if (!(f->flags & FF_LINK) || !f->done || !f->link[0]) continue;
            sprintf(name, "%s.lnk", f->link);
            path_join(lnk, folder, name);
            path_join(target, S.dir, f->dst);
            if (make_link(lnk, target, f->link)) { add_link(lnk); made++; }
        }
        if (!made) fs_rmdir(folder);
    }
    if (S.opt_desk && special_dir(CSIDL_DESKTOPDIRECTORY, base)) {
        for (i = 0; i < S.nfile; i++) {
            FENT *f = &S.file[i];
            if (!(f->flags & FF_DESK) || !f->done || !f->link[0]) continue;
            sprintf(name, "%s.lnk", f->link);
            path_join(lnk, base, name);
            path_join(target, S.dir, f->dst);
            if (make_link(lnk, target, f->link)) add_link(lnk);
        }
    }
    if (com) CoUninitialize();
    return made;
}
#endif

int sys_links_create(void)
{
#ifdef RETRO_WIN32
    if (shell_links()) return 1;
    return S.opt_group ? dde_group() : 0;
#else
    return S.opt_group ? dde_group() : 0;
#endif
}

void sys_links_remove(void)
{
    int i;
    for (i = 0; i < S.nlink; i++) {
        const char *l = S.oldlink[i];
        if (strnieq(l, "DDE:", 4)) {
            char cmd[NAMELEN + 24];
            sprintf(cmd, "[DeleteGroup(%s)]", l + 4);
            dde_exec(cmd);
        } else {
            char dir[PATHLEN];
            fs_delete(l);
            path_dir(dir, l);
            if (strlen(dir) > 3) dir[strlen(dir) - 1] = 0;
            if (fs_dir_empty(dir) && !stristr(dir, "Desktop")) fs_rmdir(dir);
        }
    }
}

/* ---- Add/Remove Programs ----------------------------------------------------------- */

#ifdef RETRO_WIN32
static const char *setup_exe(void)
{
    int i;
    for (i = 0; i < S.nfile; i++)
        if (S.file[i].done && strnieq(S.file[i].dst, "SETUP", 5) && !strchr(S.file[i].dst, '\\')
            && stristr(S.file[i].dst, ".EXE"))
            return S.file[i].dst;
    return "SETUP.EXE";
}

static void reg_str(HKEY k, const char *name, const char *val)
{
    RegSetValueEx(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)strlen(val) + 1);
}

static void reg_dword(HKEY k, const char *name, DWORD val)
{
    RegSetValueEx(k, name, 0, REG_DWORD, (const BYTE *)&val, sizeof val);
}
#endif

void sys_register(void)
{
#ifdef RETRO_WIN32
    char key[160], exe[PATHLEN], buf[PATHLEN + 40];
    HKEY k;
    DWORD disp;
    u32 kb = 0;
    int i;
    sprintf(key, "%s%s", uninst_root, S.product);
    if (RegCreateKeyEx(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) != ERROR_SUCCESS
        && RegCreateKeyEx(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) != ERROR_SUCCESS)
        return;
    path_join(exe, S.dir, setup_exe());
    sprintf(buf, "%s %s", S.product, S.version);
    reg_str(k, "DisplayName", buf);
    reg_str(k, "DisplayVersion", S.version);
    if (S.publisher[0]) reg_str(k, "Publisher", S.publisher);
    reg_str(k, "InstallLocation", S.dir);
    sprintf(buf, "\"%s\" /U", exe);
    reg_str(k, "UninstallString", buf);
    sprintf(buf, "\"%s\"", exe);
    reg_str(k, "DisplayIcon", exe);
    reg_dword(k, "NoModify", 1);
    reg_dword(k, "NoRepair", 1);
    for (i = 0; i < S.nfile; i++) if (S.file[i].done) kb += (S.file[i].size + 1023) / 1024;
    reg_dword(k, "EstimatedSize", kb);
    RegCloseKey(k);
#else
    WriteProfileString(S.product, "InstallDir", S.dir);
    WriteProfileString(S.product, "Version", S.version);
#endif
}

void sys_unregister(void)
{
#ifdef RETRO_WIN32
    char key[160];
    sprintf(key, "%s%s", uninst_root, S.product);
    RegDeleteKey(HKEY_LOCAL_MACHINE, key);
    RegDeleteKey(HKEY_CURRENT_USER, key);
#else
    WriteProfileString(S.product, NULL, NULL);
#endif
}

/* ---- PATH (NT family: user environment) --------------------------------------------- */

int sys_path_registry(void)
{
#ifdef RETRO_WIN32
    return S.host == HOST_NT || S.host == HOST_X64;
#else
    return 0;
#endif
}

#ifdef RETRO_WIN32
static void env_changed(void)
{
    DWORD_PTR res;
    SendMessageTimeout(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)"Environment",
                       SMTO_ABORTIFHUNG, 3000, &res);
}

static int env_path(char *buf, DWORD size, DWORD *type)
{
    HKEY k;
    DWORD n = size;
    buf[0] = 0;
    *type = REG_EXPAND_SZ;
    if (RegOpenKeyEx(HKEY_CURRENT_USER, "Environment", 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueEx(k, "Path", NULL, type, (LPBYTE)buf, &n) != ERROR_SUCCESS) buf[0] = 0;
    RegCloseKey(k);
    buf[size - 1] = 0;
    return 1;
}

static int env_set(const char *val, DWORD type)
{
    HKEY k;
    DWORD disp;
    if (RegCreateKeyEx(HKEY_CURRENT_USER, "Environment", 0, NULL, 0, KEY_WRITE, NULL, &k, &disp)
        != ERROR_SUCCESS) return -1;
    if (val[0]) RegSetValueEx(k, "Path", 0, type, (const BYTE *)val, (DWORD)strlen(val) + 1);
    else RegDeleteValue(k, "Path");
    RegCloseKey(k);
    env_changed();
    return 0;
}

/* finds dir as a whole ';' separated element */
static char *path_elem(char *list, const char *dir)
{
    unsigned n = (unsigned)strlen(dir);
    char *p = list;
    while (*p) {
        char *e = strchr(p, ';');
        unsigned len = e ? (unsigned)(e - p) : (unsigned)strlen(p);
        if ((len == n && strnieq(p, dir, n)) || (len == n + 1 && strnieq(p, dir, n) && p[n] == '\\'))
            return p;
        if (!e) break;
        p = e + 1;
    }
    return NULL;
}
#endif

int sys_path_add(const char *dir)
{
#ifdef RETRO_WIN32
    static char buf[4096];
    DWORD type;
    env_path(buf, sizeof buf, &type);
    if (path_elem(buf, dir)) return 0;
    if (strlen(buf) + strlen(dir) + 2 >= sizeof buf) return -1;
    if (buf[0] && buf[strlen(buf) - 1] != ';') strcat(buf, ";");
    strcat(buf, dir);
    return env_set(buf, type == REG_SZ ? REG_SZ : REG_EXPAND_SZ) ? -1 : 1;
#else
    (void)dir;
    return -1;
#endif
}

void sys_path_remove(const char *dir)
{
#ifdef RETRO_WIN32
    static char buf[4096];
    DWORD type;
    char *p;
    env_path(buf, sizeof buf, &type);
    if ((p = path_elem(buf, dir)) == NULL) return;
    {
        char *e = strchr(p, ';');
        if (e) memmove(p, e + 1, strlen(e + 1) + 1);
        else if (p > buf) p[-1] = 0;
        else *p = 0;
    }
    env_set(buf, type);
#else
    (void)dir;
#endif
}

void sys_readme(const char *path)
{
#ifdef RETRO_WIN32
    if ((INT_PTR)ShellExecute(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL) > 32) return;
    {
        char cmd[PATHLEN + 20];
        sprintf(cmd, "notepad.exe \"%s\"", path);
        run(cmd, 0);
    }
#else
    char cmd[PATHLEN + 20];
    sprintf(cmd, "NOTEPAD.EXE %s", path);
    run(cmd, 0);
#endif
}

/* ---- uninstall from the installation directory -------------------------------------- */

/* Windows cannot delete a running program: copy Setup to the temporary
 * directory, start the copy and let it remove the installation.  The copy
 * is deleted at the next restart where the system allows it. */
int sys_uninstall_relaunch(void)
{
    char dir[PATHLEN], tmp[PATHLEN], exe[PATHLEN], cmd[PATHLEN * 2 + 64];
    u32 crc;
    if (S.handoff) return 0;
    path_dir(dir, S.self);
    if (!path_same(dir, S.dir)) return 0;
#ifdef RETRO_WIN32
    if (!GetTempPath(sizeof tmp, tmp)) return 0;
#else
    {
        char *t = getenv("TEMP");
        if (t && *t) strlcpy0(tmp, t, sizeof tmp);
        else GetWindowsDirectory(tmp, sizeof tmp);
    }
#endif
    path_join(exe, tmp, "RSUNINST.EXE");
    if (fs_copy(S.self, exe, &crc, NULL) != FS_OK) return 0;
#ifdef RETRO_WIN32
    if (S.host == HOST_WIN9X) {
        char sh[PATHLEN], ini[PATHLEN];
        if (GetShortPathName(exe, sh, sizeof sh)) {
            GetWindowsDirectory(ini, sizeof ini);
            path_join(ini, ini, "WININIT.INI");
            WritePrivateProfileString("rename", "NUL", sh, ini);
        }
    } else
        MoveFileEx(exe, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    sprintf(cmd, "\"%s\" /U /H \"/D=%s\" /W=%lu%s", exe, S.dir,
            (unsigned long)GetCurrentProcessId(), S.silent ? " /S" : "");
#else
    sprintf(cmd, "%s /U /H /D=%s%s", exe, S.dir, S.silent ? " /S" : "");
#endif
    return run(cmd, 0) >= 0;
}

void sys_sleep(unsigned ms)
{
#ifdef RETRO_WIN32
    Sleep(ms);
#else
    DWORD end = GetTickCount() + ms;
    MSG m;
    while (GetTickCount() < end) {          /* let the other task run */
        if (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessage(&m); }
        else Yield();
    }
#endif
}

/* The uninstaller copy waits until the Setup that started it has ended,
 * so that Setup's file can be deleted.  Windows 3.x cannot wait for a
 * task; deleting is retried there instead (core.c). */
void sys_wait_process(unsigned long pid)
{
#ifdef RETRO_WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (h) {
        WaitForSingleObject(h, 30000);
        CloseHandle(h);
    }
#else
    (void)pid;
#endif
}
