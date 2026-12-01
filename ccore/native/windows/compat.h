/* Force-included in the Windows build of the native app's own C files (native/build.sh: -include, ticket WINAPP, ADR
 * 0089), as macos/imgui_msl.h is on macOS: the few POSIX calls the shared files make, mapped to native/windows/win.c,
 * so they stay free of #ifdef for them: mkdir(path, mode) (Windows' takes no mode), realpath (no link resolved there:
 * GetFullPathNameW), rename (one that replaces) and glibc's malloc_trim (HeapCompact). UTF-8 paths: the manifest sets the process's code page to
 * UTF-8 (bimble.manifest activeCodePage), so the C runtime's own file calls take them as well. */
#ifndef BIMBLE_NATIVE_WIN_COMPAT_H
#define BIMBLE_NATIVE_WIN_COMPAT_H
#ifndef _POSIX_THREAD_SAFE_FUNCTIONS
#define _POSIX_THREAD_SAFE_FUNCTIONS 200112L /* gmtime_r, localtime_r */
#endif
#include <direct.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include "win.h"
#define mkdir(path, mode) win_mkdir(path)
#define realpath(path, out) win_realpath(path, out)
#define malloc_trim(pad) win_trim()
/* rename that replaces its target, as POSIX's (the C runtime's refuses when the target exists: native.json was never
 * rewritten, round 12) */
#define rename(from, to) win_rename(from, to)
#endif
