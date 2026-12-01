/* The native app's Windows pieces (win.h; ticket WINAPP, ADR 0089). Built with clang for x86_64-w64-mingw32 (MSYS2
 * CLANG64, UCRT), into the Windows build only. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

#include <fcntl.h>
#include <io.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "win.h"

static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) free(w), w = NULL;
    return w;
}

static int utf8(const wchar_t *w, char *out, size_t n) {
    int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL);
    if (k <= 0) return -1;
    for (char *p = out; *p; p++)
        if (*p == '\\') *p = '/';
    return 0;
}

void win_console(void) {
    HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE), e = GetStdHandle(STD_ERROR_HANDLE);
    int have_o = o && o != INVALID_HANDLE_VALUE && GetFileType(o) != FILE_TYPE_UNKNOWN;
    int have_e = e && e != INVALID_HANDLE_VALUE && GetFileType(e) != FILE_TYPE_UNKNOWN;
    if ((!have_o || !have_e) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (!have_o) freopen("CONOUT$", "w", stdout);
        if (!have_e) freopen("CONOUT$", "w", stderr);
    }
    /* "\n" one byte, as on Linux and macOS (the tests read the summaries, logs and the printed lines): the standard
     * streams and every file fopen opens (the C runtime's default mode) */
    _set_fmode(_O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
}

uint64_t win_rss(uint64_t *peak) {
    PROCESS_MEMORY_COUNTERS c;
    memset(&c, 0, sizeof c);
    c.cb = sizeof c;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c)) return 0;
    if (peak) *peak = c.PeakWorkingSetSize;
    return c.WorkingSetSize;
}

int win_exe_path(char *buf, size_t n) {
    wchar_t w[32768];
    DWORD k = GetModuleFileNameW(NULL, w, sizeof w / sizeof w[0]);
    if (k == 0 || k >= sizeof w / sizeof w[0]) return -1;
    return utf8(w, buf, n);
}

void win_trim(void) { HeapCompact(GetProcessHeap(), 0); }

uintptr_t win_exe_base(char *id, size_t n) {
    const unsigned char *base = (const unsigned char *)GetModuleHandleW(NULL);
    if (n) id[0] = 0;
    if (!base) return 0;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const IMAGE_DEBUG_DIRECTORY *d = (const IMAGE_DEBUG_DIRECTORY *)(base + dd->VirtualAddress);
    for (DWORD i = 0; dd->VirtualAddress && i < dd->Size / sizeof *d; i++) {
        if (d[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW || !d[i].AddressOfRawData) continue;
        const unsigned char *cv = base + d[i].AddressOfRawData;
        if (memcmp(cv, "RSDS", 4)) continue;
        GUID g;
        DWORD age;
        memcpy(&g, cv + 4, sizeof g), memcpy(&age, cv + 20, 4);
        snprintf(id, n, "%08lX%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X%lX", (unsigned long)g.Data1, g.Data2, g.Data3, g.Data4[0],
                 g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7], (unsigned long)age);
        break;
    }
    return (uintptr_t)base;
}

int win_local_appdata(char *out, size_t n, const char *sub) {
    const wchar_t *e = _wgetenv(L"LOCALAPPDATA");
    char b[4096];
    if (!e || !*e || utf8(e, b, sizeof b)) return 0;
    int w = snprintf(out, n, "%s/%s", b, sub);
    return w > 0 && (size_t)w < n;
}

int win_mkdir(const char *path) {
    wchar_t *w = wide(path);
    int ok = w && (CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    free(w);
    return ok ? 0 : -1;
}

int win_rename(const char *from, const char *to) {
    wchar_t *a = wide(from), *b = wide(to);
    int ok = 0;
    for (int i = 0; a && b && i < 10 && !ok; i++) {
        ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok && GetLastError() != ERROR_SHARING_VIOLATION && GetLastError() != ERROR_ACCESS_DENIED) break;
        if (!ok) Sleep(20);
    }
    free(a), free(b);
    return ok ? 0 : -1;
}

void win_mkdirs(const char *p) {
    char d[4200];
    snprintf(d, sizeof d, "%s", p);
    for (char *q = d + 1; *q; q++)
        if ((*q == '/' || *q == '\\') && q[-1] != ':') {
            char c = *q;
            *q = 0, win_mkdir(d), *q = c;
        }
    win_mkdir(d);
}

char *win_realpath(const char *path, char *out) {
    wchar_t *w = wide(path), f[32768];
    DWORD k = w ? GetFullPathNameW(w, sizeof f / sizeof f[0], f, NULL) : 0;
    free(w);
    if (!k || k >= sizeof f / sizeof f[0] || utf8(f, out, 4096)) return NULL;
    return out;
}

/* ---- the crash handler ---- */
static HANDLE crash_h = INVALID_HANDLE_VALUE;

static void wr(const char *s) {
    DWORD k;
    size_t n = strlen(s);
    if (crash_h != INVALID_HANDLE_VALUE) WriteFile(crash_h, s, (DWORD)n, &k, NULL);
    HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
    if (e && e != INVALID_HANDLE_VALUE) WriteFile(e, s, (DWORD)n, &k, NULL);
}

/* The stack from `ctx` by the x64 unwind tables (RtlLookupFunctionEntry + RtlVirtualUnwind: no frame pointers needed), as
 * "bimble(+0x<offset>)" for the executable's frames and "<module>(+0x<offset>)" for a DLL's: at most 64 frames. Only
 * stack buffers and system calls that take no lock of the heap. */
static void walk(CONTEXT *c) {
    uintptr_t exe = (uintptr_t)GetModuleHandleW(NULL);
    for (int i = 0; i < 64 && c->Rip; i++) {
        DWORD64 img = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c->Rip, &img, NULL);
        char line[400];
        if (img == exe) snprintf(line, sizeof line, "%d bimble(+0x%llx) [0x%llx]\n", i, (unsigned long long)(c->Rip - img), (unsigned long long)c->Rip);
        else if (img) {
            char m[MAX_PATH] = "?";
            GetModuleFileNameA((HMODULE)img, m, sizeof m);
            const char *b = strrchr(m, '\\');
            snprintf(line, sizeof line, "%d %s(+0x%llx) [0x%llx]\n", i, b ? b + 1 : m, (unsigned long long)(c->Rip - img), (unsigned long long)c->Rip);
        } else snprintf(line, sizeof line, "%d ?? [0x%llx]\n", i, (unsigned long long)c->Rip);
        wr(line);
        if (!fn) { /* a leaf function: its return address is at the top of the stack */
            c->Rip = *(DWORD64 *)c->Rsp;
            c->Rsp += 8;
        } else {
            void *hd = NULL;
            DWORD64 est = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, c->Rip, fn, c, &hd, &est, NULL);
        }
    }
}

static volatile LONG in_crash;

static LONG WINAPI on_exception(EXCEPTION_POINTERS *x) {
    if (InterlockedExchange(&in_crash, 1)) return EXCEPTION_CONTINUE_SEARCH;
    DWORD code = x->ExceptionRecord->ExceptionCode;
    const char *name = code == EXCEPTION_ACCESS_VIOLATION ? "access violation" : code == EXCEPTION_ILLEGAL_INSTRUCTION ? "illegal instruction"
                       : code == EXCEPTION_INT_DIVIDE_BY_ZERO                ? "integer divide by zero"
                       : code == EXCEPTION_STACK_OVERFLOW                     ? "stack overflow"
                                                                              : "exception";
    char m[200];
    snprintf(m, sizeof m, "bimble: crash: exception 0x%08lx (%s) at 0x%llx; the stack's raw addresses:\n", (unsigned long)code, name,
             (unsigned long long)(uintptr_t)x->ExceptionRecord->ExceptionAddress);
    wr(m);
    CONTEXT c = *x->ContextRecord;
    walk(&c);
    TerminateProcess(GetCurrentProcess(), code);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void on_abort(int sig) {
    (void)sig;
    if (InterlockedExchange(&in_crash, 1)) _exit(3);
    wr("bimble: crash: abort (SIGABRT); the stack's raw addresses:\n");
    CONTEXT c;
    RtlCaptureContext(&c);
    walk(&c);
    TerminateProcess(GetCurrentProcess(), 3);
}

void win_crash_install(int fd) {
    if (fd >= 0) crash_h = (HANDLE)_get_osfhandle(fd);
    ULONG guarantee = 32768; /* stack left for the handler after a stack overflow */
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(on_exception);
    signal(SIGABRT, on_abort);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT); /* no Windows Error Reporting dialog: the log has it */
}

void win_power(char *o, size_t n) {
    SYSTEM_POWER_STATUS ps;
    if (!GetSystemPowerStatus(&ps)) {
        snprintf(o, n, "unknown");
        return;
    }
    int nobat = (ps.BatteryFlag & 128) != 0, pct = ps.BatteryLifePercent <= 100 ? ps.BatteryLifePercent : -1;
    if (ps.ACLineStatus == 1) snprintf(o, n, nobat ? "mains (no battery)" : "mains");
    else if (ps.ACLineStatus == 0 && pct >= 0) snprintf(o, n, "battery %d %%", pct);
    else if (ps.ACLineStatus == 0) snprintf(o, n, "battery");
    else snprintf(o, n, "unknown");
    size_t k = strlen(o);
    if (ps.SystemStatusFlag == 1 && k + 20 < n) snprintf(o + k, n - k, ", battery saver");
}

/* ---- processes ---- */
/* one argument quoted as CommandLineToArgvW reads it (backslashes before a quote doubled) */
static void quote(wchar_t *out, size_t *o, size_t cap, const wchar_t *a) {
    int q = !*a || wcspbrk(a, L" \t\"") != NULL;
    if (q && *o < cap) out[(*o)++] = L'"';
    for (const wchar_t *p = a;; p++) {
        size_t bs = 0;
        while (*p == L'\\') p++, bs++;
        if (!*p) {
            for (size_t i = 0; i < (q ? 2 * bs : bs) && *o < cap; i++) out[(*o)++] = L'\\';
            break;
        }
        if (*p == L'"') {
            for (size_t i = 0; i < 2 * bs + 1 && *o < cap; i++) out[(*o)++] = L'\\';
        } else
            for (size_t i = 0; i < bs && *o < cap; i++) out[(*o)++] = L'\\';
        if (*o < cap) out[(*o)++] = *p;
    }
    if (q && *o < cap) out[(*o)++] = L'"';
}

static int start(const char *exe, char *const *argv, DWORD flags, int wait) {
    size_t cap = 32767, o = 0;
    wchar_t *cmd = malloc((cap + 1) * sizeof *cmd), *wexe = wide(exe);
    if (!cmd || !wexe) return free(cmd), free(wexe), -1;
    for (int i = 0; argv[i]; i++) {
        wchar_t *a = wide(argv[i]);
        if (!a) continue;
        if (i && o < cap) cmd[o++] = L' ';
        quote(cmd, &o, cap, a);
        free(a);
    }
    cmd[o] = 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    int rc = -1;
    if (CreateProcessW(wexe, cmd, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi)) {
        rc = 0;
        if (wait) {
            DWORD ec = 0;
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &ec);
            rc = (int)ec;
        }
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    }
    free(cmd), free(wexe);
    return rc;
}

int win_run_wait(const char *exe, char *const *argv) { return start(exe, argv, 0, 1); }

int win_open_lab(const char *dir, const char *file) {
    char exe[4200];
    snprintf(exe, sizeof exe, "%sbimble-ccore.exe", dir);
    wchar_t *w = wide(exe);
    DWORD at = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    if (at == INVALID_FILE_ATTRIBUTES) return -1;
    char *argv[4] = {exe, "open", (char *)file, NULL};
    return start(exe, argv, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, 0);
}
