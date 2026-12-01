/* The native app's Windows pieces (ticket WINAPP, ADR 0089): what Linux reads from /proc, glibc or POSIX, the Win32 way.
 * Only compiled on Windows (native/build.sh adds windows/win.c there); the shared files call these under _WIN32. This
 * header pulls in no <windows.h> (its near/far/min/max macros would reach the renderer). Paths are UTF-8 with '/'. */
#ifndef BIMBLE_NATIVE_WIN_H
#define BIMBLE_NATIVE_WIN_H
#include <stddef.h>
#include <stdint.h>

/* the console of the program that started this one, for --version, --offscreen, --last-log and the errors: bimble.exe is
 * a GUI program (no console window of its own); standard streams a parent passed (a pipe, a file) are kept as they are */
void win_console(void);
/* the working set now (bytes) and, when peak, the highest so far (GetProcessMemoryInfo) */
uint64_t win_rss(uint64_t *peak);
/* this executable's path (GetModuleFileNameW, UTF-8, '/' separators): 0 ok */
int win_exe_path(char *buf, size_t n);
/* freed memory given back to the system (HeapCompact: glibc's malloc_trim) */
void win_trim(void);
/* this executable's load address and its build id: the CodeView record's GUID and age as the symbol servers name a .pdb
 * (32 hex digits then the age in hex; n >= 42): native/build.sh keeps out/app/debug/<id>/ (bimble.exe, bimble.pdb) */
uintptr_t win_exe_base(char *id, size_t n);
/* %LOCALAPPDATA%/<sub> ("bimble/Logs/sessions"), from the environment, as UTF-8: 0 when there is none */
int win_local_appdata(char *out, size_t n, const char *sub);
/* a folder, its parents too (UTF-8; '/' or '\\') */
void win_mkdirs(const char *path);
int win_mkdir(const char *path);
/* rename(2): replaces `to` (MoveFileExW REPLACE_EXISTING, retried a moment on a sharing error): 0, -1 */
int win_rename(const char *from, const char *to);
/* the absolute form of a path (GetFullPathNameW, '/' separators): realpath's stand-in (no link resolved); NULL on failure */
char *win_realpath(const char *path, char *out);
/* the crash handler: an unhandled exception (access violation, illegal instruction, divide by zero, stack overflow) or
 * abort() writes one line and the stack as "bimble(+0x<offset>)" lines to fd (the session log) and to stderr; then the
 * process ends with the exception's code (native/symbolize.sh reads the lines against the build's .pdb) */
void win_crash_install(int fd);
/* the power source as app_power says it (NUI4): "mains", "battery 62 %", "mains (no battery)" or "unknown"
 * (GetSystemPowerStatus); ", battery saver" when Windows' saver is on */
void win_power(char *o, size_t n);
/* runs exe with argv (argv[0] first, NULL-terminated; each quoted as CommandLineToArgvW reads it) and waits: its exit code,
 * -1 when it cannot start */
int win_run_wait(const char *exe, char *const *argv);
/* starts `bimble-ccore.exe open <file>` (dir: the folder holding it, with its '/'; file may be NULL) without a console
 * window and without waiting: 0 started, -1 not (no such program) */
int win_open_lab(const char *dir, const char *file);
#endif
