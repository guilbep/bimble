/* The native cc_platform's hooks on this system (ticket WINAPP): platform_native.c on POSIX, platform_win.c on
 * Windows, each checked against the same contract (session/platform.h), not through a session:
 *   - mem_available: above 0 here, and BIMBLE_MEM_AVAILABLE (bytes, or "@<file>" read at each call) overrides it;
 *   - read_range: bytes at an offset, fewer at the end, NOT_FOUND for a missing file, and a file another handle
 *     holds open for writing still read (Windows: every share mode);
 *   - cache_dir: BIMBLE_CACHE_DIR, made when missing;
 *   - spawn: the function runs on another thread;
 *   - map_file: the bytes and a zero after them; a size that is a multiple of the page is refused (CC_PF_IO), over
 *     `max` CC_PF_TOO_LARGE;
 *   - write_file over a file this process has mapped (the link cache's re-index, link_cache.c index_run): the write
 *     succeeds, the old view still reads the old bytes, the file the new ones, and after unmap_file no set-aside file
 *     is left in the folder (Windows refuses to replace a mapped file: platform_win.c wp_set_aside);
 *   - read_file and stat_path of a file while it is mapped; trim; path_allowed with no rule; real_path absolute
 *     with '/' separators and no "\\?\" prefix; make_dir twice.
 * Folder: out/test-platform (relative to ccore/, where test/run.sh runs the suites). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define setenv(k, v, o) _putenv_s(k, v)
#define unsetenv(k) _putenv_s(k, "")
#else
int setenv(const char *name, const char *value, int overwrite); /* POSIX */
int unsetenv(const char *name);
#endif
#include "../host/host.h"
#include "../src/jobs.h"
#include "check.h"

#define DIR "out/test-platform"

static const cc_platform *pf;

static int put(const char *path, const char *p, size_t n) { return pf->write_file(pf->ctx, path, p, n); }

/* The names of DIR holding `part`. */
static int count_names(const char *part) {
    char *names = NULL;
    size_t n = 0;
    if (pf->list_dir(pf->ctx, DIR, 1 << 20, &names, &n) != CC_PF_OK) return -1;
    int k = 0;
    for (size_t i = 0; i < n; i += strlen(names + i) + 1)
        if (strstr(names + i + 1, part)) k++;
    free(names);
    return k;
}

static int flag;
static void on_thread(void *arg) { cc_atomic_store((int *)arg, 1); }

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    pf = cc_platform_native();
    check_true("make_dir out", pf->make_dir(pf->ctx, "out") == 0);
    check_true("make_dir " DIR, pf->make_dir(pf->ctx, DIR) == 0);
    check_true("make_dir " DIR " again: 0 (already a folder)", pf->make_dir(pf->ctx, DIR) == 0);
    check_true("every hook of this carrier is set", pf->mem_available && pf->read_range && pf->cache_dir && pf->spawn &&
                                                        pf->path_allowed && pf->map_file && pf->unmap_file && pf->trim);
    if (!pf->mem_available || !pf->read_range || !pf->cache_dir || !pf->spawn || !pf->map_file || !pf->unmap_file)
        return report("platform");

    /* mem_available */
    unsetenv("BIMBLE_MEM_AVAILABLE");
    uint64_t avail = pf->mem_available(pf->ctx);
    printf("mem_available: %.0f MB\n", (double)avail / 1e6);
#if defined(__linux__) || defined(_WIN32)
    check_true("mem_available > 64 MB here", avail > ((uint64_t)64 << 20));
#else
    /* macOS: unknown (0) by contract (platform.h: Linux's MemAvailable, Windows' GlobalMemoryStatusEx; elsewhere 0) */
    check_true("mem_available: 0 (unknown here) or > 64 MB", avail == 0 || avail > ((uint64_t)64 << 20));
#endif
    setenv("BIMBLE_MEM_AVAILABLE", "123456789", 1);
    check_true("BIMBLE_MEM_AVAILABLE overrides it", pf->mem_available(pf->ctx) == 123456789u);
    check_true("write the @file", put(DIR "/mem.txt", "4242", 4) == 0);
    setenv("BIMBLE_MEM_AVAILABLE", "@" DIR "/mem.txt", 1);
    check_true("BIMBLE_MEM_AVAILABLE=@file: its number", pf->mem_available(pf->ctx) == 4242u);
    check_true("write the @file again", put(DIR "/mem.txt", "77", 2) == 0);
    check_true("BIMBLE_MEM_AVAILABLE=@file: read again at each call", pf->mem_available(pf->ctx) == 77u);
    unsetenv("BIMBLE_MEM_AVAILABLE");

    /* read_range */
    char data[10000];
    for (size_t i = 0; i < sizeof data; i++) data[i] = (char)('a' + i % 26);
    check_true("write range.bin", put(DIR "/range.bin", data, sizeof data) == 0);
    char buf[256];
    size_t got = 0;
    check_true("read_range at 5000", pf->read_range(pf->ctx, DIR "/range.bin", 5000, 100, buf, &got) == CC_PF_OK && got == 100 &&
                                         !memcmp(buf, data + 5000, 100));
    check_true("read_range over the end: fewer", pf->read_range(pf->ctx, DIR "/range.bin", 9950, 100, buf, &got) == CC_PF_OK &&
                                                     got == 50 && !memcmp(buf, data + 9950, 50));
    check_true("read_range past the end: 0 bytes", pf->read_range(pf->ctx, DIR "/range.bin", 20000, 10, buf, &got) == CC_PF_OK && got == 0);
    check_true("read_range of a missing file: NOT_FOUND", pf->read_range(pf->ctx, DIR "/none.bin", 0, 10, buf, &got) == CC_PF_NOT_FOUND);
    {
#ifdef _WIN32
        FILE *w = cc_win_fopen(DIR "/growing.ifc", "wb");
#else
        FILE *w = fopen(DIR "/growing.ifc", "wb");
#endif
        check_true("open growing.ifc for writing", w != NULL);
        if (w) {
            fwrite("ISO-10303-21;\n", 1, 14, w), fflush(w);
            check_true("read_range of a file being written (held open by a writer)",
                       pf->read_range(pf->ctx, DIR "/growing.ifc", 0, 14, buf, &got) == CC_PF_OK && got == 14 && !memcmp(buf, "ISO-10303-21;", 13));
            char *rp = NULL;
            size_t rn = 0;
            check_true("read_file of it too", pf->read_file(pf->ctx, DIR "/growing.ifc", 1 << 20, &rp, &rn) == CC_PF_OK && rn == 14);
            free(rp);
            fclose(w);
        }
    }

    /* cache_dir */
    char cd[4096];
    setenv("BIMBLE_CACHE_DIR", DIR "/cache", 1);
    check_true("cache_dir: BIMBLE_CACHE_DIR", pf->cache_dir(pf->ctx, cd, sizeof cd) == 0 && !strcmp(cd, DIR "/cache"));
    cc_pf_stat st;
    check_true("cache_dir made it", pf->stat_path(pf->ctx, DIR "/cache", 1, &st) == CC_PF_OK && st.kind == CC_PF_DIR);
    unsetenv("BIMBLE_CACHE_DIR");
    if (pf->cache_dir(pf->ctx, cd, sizeof cd) == 0) printf("cache_dir without BIMBLE_CACHE_DIR: %s\n", cd);
#ifdef _WIN32
    check_true("cache_dir on Windows: under %LOCALAPPDATA%, bimble/Cache", pf->cache_dir(pf->ctx, cd, sizeof cd) == 0 &&
                                                                         strlen(cd) > 13 && !strcmp(cd + strlen(cd) - 13, "/bimble/Cache"));
#endif

    /* spawn */
    check_true("spawn starts", pf->spawn(pf->ctx, on_thread, &flag) == 0);
    double t0 = pf->now_ms(pf->ctx);
    while (!cc_atomic_load(&flag) && pf->now_ms(pf->ctx) - t0 < 5000) {}
    check_true("spawn: the function ran on its thread within 5 s", cc_atomic_load(&flag) == 1);

    /* map_file */
    const char *mp = NULL;
    size_t mn = 0;
    void *mh = NULL;
    check_true("write cache.bin (10000 bytes)", put(DIR "/cache.bin", data, sizeof data) == 0);
    check_true("map_file", pf->map_file(pf->ctx, DIR "/cache.bin", 1 << 20, &mp, &mn, &mh) == CC_PF_OK && mh && mn == sizeof data &&
                               !memcmp(mp, data, sizeof data) && mp[mn] == 0);
    {
        const char *p2 = NULL;
        size_t n2 = 0;
        void *h2 = NULL;
        check_true("map_file over max: TOO_LARGE", pf->map_file(pf->ctx, DIR "/cache.bin", 100, &p2, &n2, &h2) == CC_PF_TOO_LARGE && !h2);
        check_true("map_file of a missing file: NOT_FOUND", pf->map_file(pf->ctx, DIR "/none.bin", 1 << 20, &p2, &n2, &h2) == CC_PF_NOT_FOUND);
        static char page[65536]; /* a multiple of 4, 16 and 64 KiB pages */
        check_true("write page.bin (65536 bytes)", put(DIR "/page.bin", page, sizeof page) == 0);
        check_true("map_file of a multiple of the page: CC_PF_IO (read it instead)", pf->map_file(pf->ctx, DIR "/page.bin", 1 << 20, &p2, &n2, &h2) == CC_PF_IO && !h2);
    }
    if (mh) {
        /* the re-index: the same file rewritten while mapped */
        char data2[7000];
        memset(data2, 'Z', sizeof data2);
        check_true("write_file over the mapped file succeeds", put(DIR "/cache.bin", data2, sizeof data2) == 0);
        /* WINAPP: on Windows, how: the POSIX rename replaced the mapped file in one step (no set-aside name), or not */
        printf("replace of a mapped file: %s\n", count_names(".old-") ? "the mapped file set aside, then replaced (two steps)" : "in one step");
        check_true("the old view still reads the old bytes", !memcmp(mp, data, sizeof data));
        char *rp = NULL;
        size_t rn = 0;
        check_true("the file reads the new bytes", pf->read_file(pf->ctx, DIR "/cache.bin", 1 << 20, &rp, &rn) == CC_PF_OK && rn == sizeof data2 &&
                                                       !memcmp(rp, data2, sizeof data2));
        free(rp);
        check_true("stat_path: the new size", pf->stat_path(pf->ctx, DIR "/cache.bin", 1, &st) == CC_PF_OK && st.size == sizeof data2);
        check_true("a second write over it while the first view lives", put(DIR "/cache.bin", data, 5000) == 0);
        const char *mp2 = NULL;
        size_t mn2 = 0;
        void *mh2 = NULL;
        check_true("map the new file", pf->map_file(pf->ctx, DIR "/cache.bin", 1 << 20, &mp2, &mn2, &mh2) == CC_PF_OK && mn2 == 5000 && !memcmp(mp2, data, 5000));
        pf->unmap_file(pf->ctx, mh);
        check_true("after unmap: no set-aside file left (.old-)", count_names(".old-") == 0);
        check_true("no .tmp left", count_names(".tmp") == 0);
        if (mh2) {
            check_true("write over the second mapping", put(DIR "/cache.bin", data2, 100) == 0);
            pf->unmap_file(pf->ctx, mh2);
        }
        check_true("after the last unmap: no set-aside file left", count_names(".old-") == 0);
#ifdef _WIN32
        check_true("the file can be deleted after unmap", cc_win_unlink(DIR "/cache.bin") == 0);
#else
        check_true("the file can be deleted after unmap", remove(DIR "/cache.bin") == 0);
#endif
    }
    pf->trim(pf->ctx);
    check_true("trim returns", 1);
    cc_host_path_rule = NULL;
    check_true("path_allowed with no rule: every path", pf->path_allowed(pf->ctx, DIR "/range.bin") == 1);

    /* real_path */
    char rp[4096];
    check_true("real_path of a file", pf->real_path(pf->ctx, DIR "/range.bin", rp, sizeof rp) == 0);
    printf("real_path: %s\n", rp);
    check_true("real_path: no backslash", !strchr(rp, '\\'));
    check_true("real_path: no \\\\?\\ prefix", strncmp(rp, "//?/", 4) != 0);
    check_true("real_path ends with the name", strlen(rp) > 23 && !strcmp(rp + strlen(rp) - 23, "test-platform/range.bin"));
#ifdef _WIN32
    check_true("real_path: a drive letter (X:/)", rp[1] == ':' && rp[2] == '/');
#else
    check_true("real_path: absolute", rp[0] == '/');
#endif
    check_true("real_path of a missing file: -1", pf->real_path(pf->ctx, DIR "/none.bin", rp, sizeof rp) == -1);
    return report("platform");
}
