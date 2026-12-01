/* The native cc_platform on Windows (ticket WIN1; platform_native.c is the POSIX one, the same
 * cc_platform_native()): files through the wide-character API (paths are UTF-8, as everywhere in
 * the core), binary mode, a write that replaces its target (MoveFileExW: rename() does not
 * replace on Windows), QueryPerformanceCounter, rand_s (RtlGenRandom), stderr. Also the few POSIX
 * file calls of session.c (cc_win_*, session/platform.h) and the UTF-8 <-> UTF-16 helpers the
 * host uses (main.c, static.c). Empty on every other system: build.sh and test/run.sh compile it
 * everywhere. Built with clang for x86_64-w64-mingw32 (MSYS2 CLANG64, UCRT). */
#ifdef _WIN32
#ifndef _CRT_RAND_S
#define _CRT_RAND_S /* rand_s, before the first stdlib.h */
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include "host.h"

wchar_t *cc_win_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) != n) {
        free(w);
        return NULL;
    }
    return w;
}

/* WC_ERR_INVALID_CHARS (FIXDOC): an unpaired surrogate fails (NULL) instead of becoming U+FFFD,
 * which would name another file. */
char *cc_win_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = malloc((size_t)n);
    if (s && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, s, n, NULL, NULL) != n) {
        free(s);
        return NULL;
    }
    return s;
}

static wchar_t *wp_full(const wchar_t *w);

/* WINAPP: a UTF-8 path as the wide string the file API takes, with the long-path prefix when it is near MAX_PATH (260):
 * "\\?\D:\..." or "\\?\UNC\server\share\...", made from the full path (GetFullPathNameW: '/' to '\\', '.' and '..'
 * folded, as "\\?\" turns off that parsing). So a 255-byte name in a deep folder opens without the system's
 * LongPathsEnabled policy. The path rule (fs_rule.h) refuses a "\\?\" typed by a user before this; this prefix is the
 * carrier's own. NULL on an invalid string or out of memory. */
wchar_t *cc_win_wpath(const char *path) {
    wchar_t *w = cc_win_wide(path);
    if (!w || wcslen(w) < 240 || !wcsncmp(w, L"\\\\?\\", 4)) return w;
    wchar_t *f = wp_full(w);
    if (!f) return w;
    size_t n = wcslen(f) + 8;
    wchar_t *r = malloc(n * sizeof *r);
    if (r && f[0] == L'\\' && f[1] == L'\\') swprintf(r, n, L"\\\\?\\UNC\\%ls", f + 2);
    else if (r && f[0] && f[1] == L':') swprintf(r, n, L"\\\\?\\%ls", f);
    else free(r), r = NULL;
    free(f);
    if (!r) return w;
    free(w);
    return r;
}

#define WIN_ENV_MAX 32
static struct {
    char *name, *value;
} win_env[WIN_ENV_MAX];

const char *cc_win_getenv(const char *name) {
    for (int i = 0; i < WIN_ENV_MAX && win_env[i].name; i++)
        if (!strcmp(win_env[i].name, name)) return win_env[i].value;
    wchar_t *wn = cc_win_wide(name);
    const wchar_t *wv = wn ? _wgetenv(wn) : NULL;
    char *v = wv ? cc_win_utf8(wv) : NULL;
    free(wn);
    for (int i = 0; i < WIN_ENV_MAX; i++)
        if (!win_env[i].name) {
            char *c = malloc(strlen(name) + 1);
            if (!c) break;
            strcpy(c, name);
            win_env[i].name = c, win_env[i].value = v;
            return v;
        }
    return v; /* the table is full: a new copy each call (never more than 32 names here) */
}

FILE *cc_win_fopen(const char *path, const char *mode) {
    wchar_t *w = cc_win_wpath(path), wm[8];
    size_t i = 0;
    for (; mode[i] && i < 7; i++) wm[i] = (wchar_t)(unsigned char)mode[i];
    wm[i] = 0;
    FILE *f = w ? _wfopen(w, wm) : NULL;
    free(w);
    return f;
}

/* open(2) for session.c: O_WRONLY | O_CREAT | O_TRUNC or O_WRONLY | O_APPEND, always binary.
 * CreateFileW with FILE_SHARE_DELETE, so the session file stays replaceable (cc_win_rename) while
 * its append handle is open, as on POSIX. */
int cc_win_open(const char *path, int flags) {
    wchar_t *w = cc_win_wpath(path);
    if (!w) {
        errno = ENOENT;
        return -1;
    }
    DWORD disp = (flags & O_CREAT) ? ((flags & O_TRUNC) ? CREATE_ALWAYS : OPEN_ALWAYS)
                                   : ((flags & O_TRUNC) ? TRUNCATE_EXISTING : OPEN_EXISTING);
    HANDLE h = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, disp,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        errno = EACCES;
        return -1;
    }
    int fd = _open_osfhandle((intptr_t)h, _O_BINARY | (flags & O_APPEND ? _O_APPEND : 0));
    if (fd < 0) CloseHandle(h);
    return fd;
}

/* ---- WINAPP: the files this process has mapped (map_file), so a write over one can set it aside ----
 * Windows refuses to replace or delete a file while a view of it is mapped (ERROR_USER_MAPPED_FILE or
 * ERROR_ACCESS_DENIED), where POSIX lets the old inode live on until munmap. The link cache maps a
 * cache (links.c, SIZE3) and the indexing job then rewrites the same file (link_cache.c index_run).
 * A replace tries the POSIX rename first (one step: the name is never missing); when that fails and
 * this process maps the target, the target is renamed aside (a mapped file may be renamed: it was
 * opened with FILE_SHARE_DELETE), "<path>.old-<pid>-<n>", and the last unmap of it deletes that
 * name. The views stay valid on the old bytes, as on POSIX. */
typedef struct wp_map {
    void *base;
    size_t len;
    HANDLE section;
    wchar_t *path; /* the file's name now: the original, or its set-aside name */
    int aside;     /* 1: `path` is a set-aside name, deleted at the last unmap */
    struct wp_map *next;
} wp_map;
static SRWLOCK maps_lock = SRWLOCK_INIT;
static wp_map *maps;
static LONG aside_n;

/* The full path of `w` (GetFullPathNameW), malloc'd, for comparing names; NULL on a failure. */
static wchar_t *wp_full(const wchar_t *w) {
    DWORD k = GetFullPathNameW(w, 0, NULL, NULL);
    wchar_t *f = k ? malloc((size_t)k * sizeof *f) : NULL;
    if (f && (GetFullPathNameW(w, k, f, NULL) == 0)) free(f), f = NULL;
    return f;
}

/* Sets `to` aside when this process has it mapped. 1 when it did (or nothing was needed), 0 when
 * the rename failed. Called with no lock held. */
static int wp_set_aside(const wchar_t *to) {
    wchar_t *full = wp_full(to);
    if (!full) return 1;
    AcquireSRWLockExclusive(&maps_lock);
    int mapped = 0, ok = 1;
    for (wp_map *m = maps; m; m = m->next)
        if (!m->aside && CompareStringOrdinal(m->path, -1, full, -1, TRUE) == CSTR_EQUAL) mapped = 1;
    if (mapped) {
        size_t k = wcslen(full) + 48;
        wchar_t *old = malloc(k * sizeof *old);
        ok = 0;
        if (old) {
            swprintf(old, k, L"%ls.old-%lu-%ld", full, (unsigned long)GetCurrentProcessId(), (long)InterlockedIncrement(&aside_n));
            if (MoveFileExW(full, old, 0)) {
                ok = 1;
                for (wp_map *m = maps; m; m = m->next)
                    if (!m->aside && CompareStringOrdinal(m->path, -1, full, -1, TRUE) == CSTR_EQUAL) {
                        size_t on = wcslen(old) + 1;
                        wchar_t *c = malloc(on * sizeof *c);
                        if (c) memcpy(c, old, on * sizeof *c), free(m->path), m->path = c, m->aside = 1;
                    }
            }
            free(old);
        }
    }
    ReleaseSRWLockExclusive(&maps_lock);
    free(full);
    return ok;
}

/* rename(2) that replaces `to`. A scanner (Windows Defender) or an indexer may hold the target a
 * moment: a sharing or access error is tried again, 10 times 20 ms at most. WINAPP: a target this
 * process has mapped is set aside first (wp_set_aside). */
/* WINAPP: the POSIX rename of Windows 10 1709 and newer (NTFS): SetFileInformationByHandle(FileRenameInfoEx) with
 * REPLACE_IF_EXISTS | POSIX_SEMANTICS replaces a target that another handle holds open with FILE_SHARE_DELETE (the
 * session file's append handle, session.c), which MoveFileExW refuses (ERROR_ACCESS_DENIED: a classic delete leaves the
 * name taken until that handle closes). 1 done; 0 not supported here (an older system, FAT, a network share) or failed. */
typedef struct {
    DWORD Flags; /* the union of BOOLEAN ReplaceIfExists and ULONG Flags in FILE_RENAME_INFO (FileRenameInfoEx) */
    HANDLE RootDirectory;
    DWORD FileNameLength;
    WCHAR FileName[1];
} wp_rename_info;
static int wp_rename_posix(const wchar_t *from, const wchar_t *to) {
    wchar_t *full = wp_full(to);
    if (!full) return 0;
    size_t tn = wcslen(full) + 8; /* "\\?\" (or "\\?\UNC\") + the full path: the NT form */
    size_t sz = sizeof(wp_rename_info) + tn * sizeof(WCHAR);
    wp_rename_info *ri = calloc(1, sz);
    int ok = 0;
    if (ri) {
        if (!wcsncmp(full, L"\\\\?\\", 4)) wcscpy(ri->FileName, full);
        else if (full[0] == L'\\' && full[1] == L'\\') swprintf(ri->FileName, tn + 1, L"\\\\?\\UNC\\%ls", full + 2);
        else swprintf(ri->FileName, tn + 1, L"\\\\?\\%ls", full);
        ri->Flags = 0x1 | 0x2; /* FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS */
        ri->FileNameLength = (DWORD)(wcslen(ri->FileName) * sizeof(WCHAR));
        HANDLE h = CreateFileW(from, DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            ok = SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)22 /* FileRenameInfoEx */, ri, (DWORD)sz) != 0;
            CloseHandle(h);
        }
        free(ri);
    }
    free(full);
    return ok;
}

/* The maps of `w` (its full name) forget that name: a POSIX rename replaced the file under them (it lives on unnamed). */
static void wp_forget_name(const wchar_t *w) {
    wchar_t *full = wp_full(w);
    if (!full) return;
    AcquireSRWLockExclusive(&maps_lock);
    for (wp_map *m = maps; m; m = m->next)
        if (!m->aside && CompareStringOrdinal(m->path, -1, full, -1, TRUE) == CSTR_EQUAL) m->path[0] = 0;
    ReleaseSRWLockExclusive(&maps_lock);
    free(full);
}

int cc_win_rename(const char *from, const char *to) {
    wchar_t *a = cc_win_wpath(from), *b = cc_win_wpath(to);
    int ok = 0;
    /* WINAPP: the POSIX rename first: one step, so the name is never missing (a reader saw a cache gone for a moment
     * while it was set aside, link_folder_test on Windows); a target this process maps is set aside only when it fails */
    if (a && b && wp_rename_posix(a, b)) {
        wp_forget_name(b);
        free(a), free(b);
        return 0;
    }
    if (a && b && !wp_set_aside(b)) {
        free(a), free(b);
        return -1;
    }
    for (int i = 0; a && b && i < 10; i++) {
        if ((ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0)) break;
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) break;
        Sleep(20);
    }
    free(a), free(b);
    return ok ? 0 : -1;
}

int cc_win_unlink(const char *path) {
    wchar_t *w = cc_win_wpath(path);
    int ok = w && DeleteFileW(w);
    free(w);
    return ok ? 0 : -1;
}

int cc_win_exists(const char *path) {
    wchar_t *w = cc_win_wpath(path);
    int ok = w && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
    free(w);
    return ok;
}

/* Size and last write time (ns since 1970-01-01 UTC, 100 ns steps) of a file. */
int cc_win_stamp(const char *path, uint64_t *size, uint64_t *mtime_ns) {
    wchar_t *w = cc_win_wpath(path);
    WIN32_FILE_ATTRIBUTE_DATA a;
    int ok = w && GetFileAttributesExW(w, GetFileExInfoStandard, &a);
    free(w);
    if (!ok) return -1;
    *size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    uint64_t t = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    const uint64_t EPOCH = 116444736000000000ull; /* 1601 to 1970 in 100 ns */
    *mtime_ns = t > EPOCH ? (t - EPOCH) * 100 : 0;
    return 0;
}

int cc_win_random(void *p, size_t n) {
    unsigned char *b = p;
    for (size_t i = 0; i < n; i += 4) {
        unsigned int r;
        if (rand_s(&r) != 0) return -1;
        for (size_t j = 0; j < 4 && i + j < n; j++) b[i + j] = (unsigned char)(r >> (8 * j));
    }
    return 0;
}

/* WINAPP: a file opened for reading as POSIX would: every share mode, so another program writing it,
 * or this one replacing or deleting it (FILE_SHARE_DELETE), is not refused while it is read.
 * FILE_FLAG_SEQUENTIAL_SCAN when the whole file is read. INVALID_HANDLE_VALUE, with *notfound set. */
static HANDLE wp_open_read(const char *path, DWORD flags, int *notfound) {
    wchar_t *w = cc_win_wpath(path);
    *notfound = 1;
    if (!w) return INVALID_HANDLE_VALUE;
    HANDLE h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | flags, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        *notfound = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND || e == ERROR_INVALID_NAME;
    }
    free(w);
    return h;
}

/* ReadFile of n bytes at `off` (an OVERLAPPED offset on a synchronous handle: no seek shared with
 * another thread), in pieces of at most 1 GiB. Bytes read, fewer at the file's end; -1 on an error. */
static int64_t wp_pread(HANDLE h, char *p, size_t n, uint64_t off) {
    size_t got = 0;
    while (got < n) {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof ov);
        uint64_t at = off + got;
        ov.Offset = (DWORD)at, ov.OffsetHigh = (DWORD)(at >> 32);
        DWORD want = n - got > (1u << 30) ? (1u << 30) : (DWORD)(n - got), k = 0;
        if (!ReadFile(h, p + got, want, &k, &ov)) {
            if (GetLastError() == ERROR_HANDLE_EOF) break;
            return -1;
        }
        if (k == 0) break;
        got += k;
    }
    return (int64_t)got;
}

int cc_win_abs(const char *path, char *out, size_t n) {
    wchar_t *w = cc_win_wide(path);
    wchar_t *f = w ? wp_full(w) : NULL;
    char *u = f ? cc_win_utf8(f) : NULL;
    free(w), free(f);
    int rc = u && strlen(u) < n ? 0 : -1;
    if (!rc)
        for (size_t i = 0; i <= strlen(u); i++) out[i] = u[i] == '\\' ? '/' : u[i];
    free(u);
    return rc;
}

void cc_win_chdir_exe(void) {
    wchar_t exe[32768];
    DWORD k = GetModuleFileNameW(NULL, exe, sizeof exe / sizeof exe[0]);
    if (k == 0 || k >= sizeof exe / sizeof exe[0]) return;
    wchar_t *sl = wcsrchr(exe, L'\\');
    if (!sl) return;
    *sl = 0;
    SetCurrentDirectoryW(exe);
}

static int wp_read_file(void *ctx, const char *path, size_t max, char **out, size_t *n) {
    (void)ctx;
    *out = NULL;
    int nf;
    HANDLE h = wp_open_read(path, FILE_FLAG_SEQUENTIAL_SCAN, &nf);
    if (h == INVALID_HANDLE_VALUE) return nf ? CC_PF_NOT_FOUND : CC_PF_IO;
    /* LINKF (as platform_native.c): a regular file's size first, refused before a byte is read when too
     * large, else one buffer of its size; a file that grows while read is read in doubling steps */
    size_t cap = 1 << 16, len = 0;
    LARGE_INTEGER sz;
    if (GetFileType(h) == FILE_TYPE_DISK && GetFileSizeEx(h, &sz)) {
        if ((uint64_t)sz.QuadPart > (uint64_t)max) return CloseHandle(h), CC_PF_TOO_LARGE;
        if ((uint64_t)sz.QuadPart + 1 > (uint64_t)cap) cap = (size_t)sz.QuadPart + 1;
    }
    char *p = malloc(cap + 1);
    int bad = 0;
    while (p) {
        if (len == cap) {
            if (cap >= max) {
                free(p);
                CloseHandle(h);
                return CC_PF_TOO_LARGE;
            }
            char *q = realloc(p, 2 * cap + 1);
            if (!q) break;
            p = q, cap *= 2;
        }
        int64_t k = wp_pread(h, p + len, cap - len, len);
        if (k < 0) {
            bad = 1;
            break;
        }
        len += (size_t)k;
        if (k == 0 || len < cap) break;
    }
    CloseHandle(h);
    if (!p || bad) {
        free(p);
        return bad ? CC_PF_IO : CC_PF_NO_MEMORY;
    }
    p[len] = 0;
    *out = p, *n = len;
    return CC_PF_OK;
}

static int wp_exists(void *ctx, const char *path) { return (void)ctx, cc_win_exists(path); }

static int wp_write_file(void *ctx, const char *path, const char *p, size_t n) {
    (void)ctx;
    size_t k = strlen(path);
    char *tmp = malloc(k + 5);
    if (!tmp) return -1;
    snprintf(tmp, k + 5, "%s.tmp", path);
    FILE *f = cc_win_fopen(tmp, "wb");
    int ok = f && fwrite(p, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    if (ok) ok = cc_win_rename(tmp, path) == 0;
    if (!ok) cc_win_unlink(tmp);
    free(tmp);
    return ok ? 0 : -1;
}

static double wp_now_ms(void *ctx) {
    (void)ctx;
    LARGE_INTEGER f, c;
    if (!QueryPerformanceFrequency(&f) || !QueryPerformanceCounter(&c) || f.QuadPart <= 0) return 0;
    return (double)c.QuadPart * 1e3 / (double)f.QuadPart;
}

static int64_t wp_unix_s(void *ctx) { return (void)ctx, (int64_t)time(NULL); }

static int wp_random(void *ctx, void *p, size_t n) { return (void)ctx, cc_win_random(p, n); }

static void wp_log(void *ctx, const char *line, size_t n) {
    (void)ctx;
    fwrite(line, 1, n, stderr);
    fputc('\n', stderr);
}

/* platform.h list_dir (ticket H1): FindFirstFileW / FindNextFileW, "d" for a folder, "f" for
 * anything else; a reparse point (symbolic link, junction) is an "f", as lstat's link on POSIX:
 * a history walk never follows one. Names as UTF-8, in the system's order (no sort, as readdir). */
static int wp_list_dir(void *ctx, const char *path, size_t max, char **names, size_t *n) {
    (void)ctx;
    *names = NULL, *n = 0;
    size_t pn = strlen(path);
    char *pat = malloc(pn + 3);
    if (!pat) return CC_PF_NO_MEMORY;
    snprintf(pat, pn + 3, "%s%s", path, pn && (path[pn - 1] == '/' || path[pn - 1] == '\\') ? "*" : "/*");
    wchar_t *w = cc_win_wpath(pat);
    free(pat);
    if (!w) return CC_PF_NOT_FOUND;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    free(w);
    if (h == INVALID_HANDLE_VALUE) return CC_PF_NOT_FOUND; /* a folder always holds "." and ".." */
    size_t cap = 256, len = 0;
    char *p = malloc(cap);
    if (!p) return FindClose(h), CC_PF_NO_MEMORY;
    int st = CC_PF_OK;
    do {
        char *nm = cc_win_utf8(fd.cFileName);
        if (!nm) continue; /* not valid UTF-16: no name the core could ask for */
        if (!strcmp(nm, ".") || !strcmp(nm, "..")) {
            free(nm);
            continue;
        }
        size_t k = strlen(nm);
        int dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
        if (len + k + 2 > max) st = CC_PF_TOO_LARGE;
        else if (len + k + 2 > cap) {
            while (len + k + 2 > cap) cap *= 2;
            char *q = realloc(p, cap);
            if (!q) st = CC_PF_NO_MEMORY;
            else p = q;
        }
        if (st == CC_PF_OK) {
            p[len++] = dir ? 'd' : 'f';
            memcpy(p + len, nm, k + 1);
            len += k + 1;
        }
        free(nm);
    } while (st == CC_PF_OK && FindNextFileW(h, &fd));
    FindClose(h);
    if (st != CC_PF_OK) return free(p), st;
    *names = p, *n = len;
    return CC_PF_OK;
}

/* ---- FS1: stat, the final path, mkdir (platform.h), over the wide-character API ---- */
static int64_t wp_unix_of(FILETIME ft) {
    uint64_t t = (uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
    const uint64_t EPOCH = 116444736000000000ull; /* 1601 to 1970 in 100 ns */
    return t > EPOCH ? (int64_t)((t - EPOCH) / 10000000ull) : 0;
}

/* A reparse point (symbolic link, junction) is CC_PF_LINK when not following, as lstat. */
static int wp_stat_path(void *ctx, const char *path, int follow, cc_pf_stat *st) {
    (void)ctx;
    wchar_t *w = cc_win_wpath(path);
    if (!w) return CC_PF_NOT_FOUND;
    WIN32_FILE_ATTRIBUTE_DATA a;
    int ok = GetFileAttributesExW(w, GetFileExInfoStandard, &a) != 0;
    if (ok && follow && (a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        /* the target's attributes: open it (links followed) and ask the handle */
        HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, NULL);
        BY_HANDLE_FILE_INFORMATION bi;
        ok = h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &bi);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (ok) {
            a.dwFileAttributes = bi.dwFileAttributes & ~(DWORD)FILE_ATTRIBUTE_REPARSE_POINT;
            a.nFileSizeHigh = bi.nFileSizeHigh, a.nFileSizeLow = bi.nFileSizeLow;
            a.ftLastWriteTime = bi.ftLastWriteTime;
        }
    }
    free(w);
    if (!ok) return CC_PF_NOT_FOUND;
    DWORD at = a.dwFileAttributes;
    st->kind = (at & FILE_ATTRIBUTE_REPARSE_POINT) ? CC_PF_LINK : (at & FILE_ATTRIBUTE_DIRECTORY) ? CC_PF_DIR : CC_PF_FILE;
    st->size = st->kind == CC_PF_FILE ? (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow : 0;
    st->mtime_s = wp_unix_of(a.ftLastWriteTime);
    return CC_PF_OK;
}

/* GetFinalPathNameByHandleW: links resolved, "\\?\" dropped, '/' separators. */
static int wp_real_path(void *ctx, const char *path, char *out, size_t n) {
    (void)ctx;
    wchar_t *w = cc_win_wpath(path);
    if (!w) return -1;
    HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) return -1;
    wchar_t fin[32768];
    DWORD k = GetFinalPathNameByHandleW(h, fin, sizeof fin / sizeof fin[0], FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    if (k == 0 || k >= sizeof fin / sizeof fin[0]) return -1;
    const wchar_t *f = fin;
    if (!wcsncmp(f, L"\\\\?\\UNC\\", 8)) f += 6, fin[6] = L'\\'; /* \\?\UNC\srv -> \\srv */
    else if (!wcsncmp(f, L"\\\\?\\", 4)) f += 4;
    char *u = cc_win_utf8(f);
    if (!u) return -1;
    size_t un = strlen(u);
    int rc = un < n ? 0 : -1;
    if (!rc) {
        for (size_t i = 0; i <= un; i++) out[i] = u[i] == '\\' ? '/' : u[i];
    }
    free(u);
    return rc;
}

static int wp_make_dir(void *ctx, const char *path) {
    (void)ctx;
    wchar_t *w = cc_win_wpath(path);
    if (!w) return -1;
    int ok = CreateDirectoryW(w, NULL) != 0;
    if (!ok && GetLastError() == ERROR_ALREADY_EXISTS) {
        DWORD at = GetFileAttributesW(w);
        ok = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY);
    }
    free(w);
    return ok ? 0 : -1;
}
/* ---- end FS1 ---- */

/* ---- LINKF, SIZE2, SIZE3 (platform.h; WINAPP: the POSIX ones of platform_native.c, ported) ---- */
/* An environment variable as UTF-8 into out[0..n), read at each call (not cc_win_getenv's table: a
 * test changes BIMBLE_MEM_AVAILABLE or BIMBLE_CACHE_DIR while the process runs). 1 when set. */
static int wp_env(const char *name, char *out, size_t n) {
    wchar_t *wn = cc_win_wide(name);
    const wchar_t *wv = wn ? _wgetenv(wn) : NULL;
    free(wn);
    char *v = wv ? cc_win_utf8(wv) : NULL;
    int ok = v && *v && strlen(v) < n;
    if (ok) strcpy(out, v);
    free(v);
    return ok;
}

/* The physical memory available now (GlobalMemoryStatusEx ullAvailPhys: free, standby and zeroed
 * pages, the analogue of Linux's MemAvailable). BIMBLE_MEM_AVAILABLE overrides it as on POSIX ("@<file>":
 * the bytes read from that file at each call). */
static uint64_t wp_mem_available(void *ctx) {
    (void)ctx;
    char e[4096];
    if (wp_env("BIMBLE_MEM_AVAILABLE", e, sizeof e)) {
        if (*e != '@') return strtoull(e, NULL, 10);
        char t[32] = "";
        FILE *f = cc_win_fopen(e + 1, "rb");
        if (f) {
            size_t k = fread(t, 1, sizeof t - 1, f);
            t[k] = 0;
            fclose(f);
        }
        return strtoull(t, NULL, 10);
    }
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof ms;
    return GlobalMemoryStatusEx(&ms) ? (uint64_t)ms.ullAvailPhys : 0;
}

static int wp_read_range(void *ctx, const char *path, uint64_t off, size_t n, char *p, size_t *got) {
    (void)ctx;
    *got = 0;
    int nf;
    HANDLE h = wp_open_read(path, FILE_FLAG_RANDOM_ACCESS, &nf);
    if (h == INVALID_HANDLE_VALUE) return nf ? CC_PF_NOT_FOUND : CC_PF_IO;
    int64_t k = wp_pread(h, p, n, off);
    CloseHandle(h);
    if (k < 0) return CC_PF_IO;
    *got = (size_t)k;
    return CC_PF_OK;
}

/* BIMBLE_CACHE_DIR, else %LOCALAPPDATA%/bimble/Cache (both made when missing). No XDG_CACHE_HOME here:
 * Windows has no such convention, and an MSYS2 shell's value is a POSIX path. */
static int wp_cache_dir(void *ctx, char *out, size_t n) {
    char e[4096];
    int w;
    if (wp_env("BIMBLE_CACHE_DIR", e, sizeof e)) w = snprintf(out, n, "%s", e);
    else if (wp_env("LOCALAPPDATA", e, sizeof e)) {
        char c[4200];
        if ((size_t)snprintf(c, sizeof c, "%s/bimble", e) < sizeof c) wp_make_dir(ctx, c);
        w = snprintf(out, n, "%s/bimble/Cache", e);
    } else return -1;
    if (w < 0 || (size_t)w >= n) return -1;
    return wp_make_dir(ctx, out);
}

typedef struct {
    void (*fn)(void *);
    void *arg;
} wp_thread_arg;

static DWORD WINAPI wp_thread(LPVOID a) {
    wp_thread_arg t = *(wp_thread_arg *)a;
    free(a);
    t.fn(t.arg);
    return 0;
}

/* A detached thread with 8 MiB of stack reserved (as the POSIX one: the IFC reader recurses). */
static int wp_spawn(void *ctx, void (*fn)(void *), void *arg) {
    (void)ctx;
    wp_thread_arg *a = malloc(sizeof *a);
    if (!a) return -1;
    a->fn = fn, a->arg = arg;
    HANDLE t = CreateThread(NULL, (SIZE_T)8 << 20, wp_thread, a, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return free(a), -1;
    CloseHandle(t);
    return 0;
}

/* SIZE2: CreateFileMappingW + MapViewOfFile (read-only). As on POSIX, a file whose size is a multiple of
 * the page is not mapped (no zero byte after its end within the view): CC_PF_IO, the caller reads it.
 * The file handle is closed once the section exists (the section keeps the file); it was opened with
 * every share mode, so the file stays renamable (wp_set_aside). */
static int wp_map_file(void *ctx, const char *path, size_t max, const char **p, size_t *n, void **handle) {
    (void)ctx;
    *p = NULL, *n = 0, *handle = NULL;
    wchar_t *w = cc_win_wpath(path);
    if (!w) return CC_PF_NOT_FOUND;
    HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        free(w);
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? CC_PF_NOT_FOUND : CC_PF_IO;
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    LARGE_INTEGER sz;
    uint64_t pg = si.dwPageSize ? si.dwPageSize : 4096;
    if (GetFileType(f) != FILE_TYPE_DISK || !GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || (uint64_t)sz.QuadPart % pg == 0 ||
        (uint64_t)sz.QuadPart > (uint64_t)SIZE_MAX) {
        CloseHandle(f), free(w);
        return CC_PF_IO;
    }
    if ((uint64_t)sz.QuadPart > (uint64_t)max) return CloseHandle(f), free(w), CC_PF_TOO_LARGE;
    HANDLE s = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(f);
    void *m = s ? MapViewOfFile(s, FILE_MAP_READ, 0, 0, 0) : NULL;
    wp_map *h = m ? calloc(1, sizeof *h) : NULL;
    wchar_t *full = h ? wp_full(w) : NULL;
    free(w);
    if (!full) {
        free(h);
        if (m) UnmapViewOfFile(m);
        if (s) CloseHandle(s);
        return m ? CC_PF_NO_MEMORY : CC_PF_IO;
    }
    h->base = m, h->len = (size_t)sz.QuadPart, h->section = s, h->path = full;
    AcquireSRWLockExclusive(&maps_lock);
    h->next = maps, maps = h;
    ReleaseSRWLockExclusive(&maps_lock);
    *p = m, *n = h->len, *handle = h; /* the rest of the last page is zeros */
    return CC_PF_OK;
}

static void wp_unmap_file(void *ctx, void *handle) {
    (void)ctx;
    wp_map *h = handle;
    if (!h) return;
    AcquireSRWLockExclusive(&maps_lock);
    for (wp_map **q = &maps; *q; q = &(*q)->next)
        if (*q == h) {
            *q = h->next;
            break;
        }
    int last = 1; /* another view of the same set-aside file keeps it */
    for (wp_map *m = maps; m && h->aside; m = m->next)
        if (m->aside && CompareStringOrdinal(m->path, -1, h->path, -1, TRUE) == CSTR_EQUAL) last = 0;
    ReleaseSRWLockExclusive(&maps_lock);
    UnmapViewOfFile(h->base);
    CloseHandle(h->section);
    if (h->aside && last) DeleteFileW(h->path);
    free(h->path);
    free(h);
}

/* SIZE3: the C runtime's heap (UCRT's malloc is the process heap) coalesced and its large free blocks
 * decommitted: the analogue of glibc's malloc_trim. The working set is not trimmed (that would page
 * out memory in use). */
static void wp_trim(void *ctx) {
    (void)ctx;
    HeapCompact(GetProcessHeap(), 0);
}

/* The dialog's path rule, set by fs.c when the host lists folders (cc_host_fs_init); none: all. */
int (*cc_host_path_rule)(const char *path);
static int wp_path_allowed(void *ctx, const char *path) { return (void)ctx, cc_host_path_rule ? cc_host_path_rule(path) : 1; }
/* ---- end LINKF, SIZE2, SIZE3 ---- */

static const cc_platform NATIVE = {
    NULL, 1, wp_read_file, wp_exists, wp_write_file, wp_now_ms, wp_unix_s, wp_random, wp_log, wp_list_dir,
    wp_stat_path, wp_real_path, wp_make_dir, /* FS1 */
    wp_mem_available, wp_read_range, wp_cache_dir, wp_spawn, wp_path_allowed, /* LINKF */
    wp_map_file, wp_unmap_file, /* SIZE2 */
    wp_trim, /* SIZE3 */
};

const cc_platform *cc_platform_native(void) { return &NATIVE; }
#else
typedef int cc_platform_win_empty; /* ISO C wants a declaration in every translation unit */
#endif
