/* Freestanding wasm32 support for build.sh wasm: the few libc functions src/ uses and an
 * allocator on memory.grow. The exported API is in wasm_api.c.
 *
 * Allocator: segregated free lists of size classes. Block sizes (16-byte header included) are
 * 32, 48, then 4 steps per power of two: 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, …
 * (at most 25 % waste), up to 2^31. malloc pops the class's free list, or carves a new block
 * from the top of the heap (growing memory by whole 64 KiB pages as needed); free pushes the
 * block back on its class's list. Blocks are never split or merged: a workload that repeats
 * (open a model, close it, again) reuses the same blocks and memory stops growing after the
 * first round (test/wasm_run.mjs measures it). Single-threaded, like the wasm module. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buf.h"

__attribute__((no_builtin)) void *memcpy(void *restrict d, const void *restrict s, size_t n) {
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}
__attribute__((no_builtin)) void *memmove(void *d, const void *s, size_t n) {
    unsigned char *p = d;
    const unsigned char *q = s;
    if (p < q) while (n--) *p++ = *q++;
    else while (n--) p[n] = q[n];
    return d;
}
__attribute__((no_builtin)) void *memset(void *d, int c, size_t n) {
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q) return *p < *q ? -1 : 1;
    return 0;
}
size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

/* ---- allocator ---- */

#define HDR 16u
#define NCLASS 104
extern unsigned char __heap_base;
static uintptr_t heap_base, heap_top, heap_end;
static size_t class_size[NCLASS]; /* block bytes, header included; 0 past the last class */
static void *free_list[NCLASS];

static void classes_init(void) {
    int c = 0;
    class_size[c++] = 32;
    class_size[c++] = 48;
    for (int k = 4; k <= 28; k++)
        for (int j = 0; j < 4; j++) class_size[c++] = (size_t)(4 + j) << k; /* up to 1.75 GiB */
    class_size[c++] = (size_t)1 << 31;
    heap_base = heap_top = heap_end = ((uintptr_t)&__heap_base + 15) & ~(uintptr_t)15;
}

static int class_of(size_t total) {
    for (int c = 0; c < NCLASS && class_size[c]; c++)
        if (class_size[c] >= total) return c;
    return -1;
}

/* The header holds the class index; the payload follows at +16 (16-aligned). */
void *malloc(size_t n) {
    if (!heap_top) classes_init();
    if (n > 0x7ff00000u) return NULL;
    int c = class_of(n + HDR);
    if (c < 0) return NULL;
    unsigned char *b;
    if (free_list[c]) {
        b = (unsigned char *)free_list[c] - HDR;
        free_list[c] = *(void **)free_list[c];
    } else {
        size_t need = class_size[c];
        if (heap_end - heap_top < need) {
            size_t pages = (need - (heap_end - heap_top) + 65535) >> 16;
            if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) return NULL;
            heap_end = __builtin_wasm_memory_size(0) << 16;
        }
        b = (unsigned char *)heap_top;
        heap_top += need;
    }
    *(uint32_t *)b = (uint32_t)c;
    return b + HDR;
}

void free(void *p) {
    if (!p) return;
    uint32_t c = *(uint32_t *)((unsigned char *)p - HDR);
    *(void **)p = free_list[c];
    free_list[c] = p;
}

void *realloc(void *p, size_t n) {
    if (!p) return malloc(n);
    uint32_t c = *(uint32_t *)((unsigned char *)p - HDR);
    size_t cap = class_size[c] - HDR;
    if (n <= cap) return p;
    void *q = malloc(n);
    if (q) {
        memcpy(q, p, cap);
        free(p);
    }
    return q;
}

void *calloc(size_t k, size_t n) {
    if (n && k > (size_t)-1 / n) return NULL;
    void *p = malloc(k * n);
    if (p) memset(p, 0, k * n);
    return p;
}

/* Bytes of the heap carved so far (blocks in use or on a free list); wasm_api.c exports it. */
size_t cc_wasm_heap_used(void) { return heap_top - heap_base; }

/* ---- the libc of the host call layer (wasm_api.h); here, not in wasm_api.c, since the converter wasm
 * (build.sh wasm-convert) links this file without the session ---- */

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) return 0;
    }
    return 0;
}
char *strrchr(const char *s, int c) {
    const char *r = NULL;
    for (;; s++) {
        if (*s == (char)c) r = s;
        if (!*s) return (char *)r;
    }
}
char *strcpy(char *d, const char *s) {
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

/* Stable merge sort (glibc's qsort is a merge sort too when it can allocate; the host's
 * comparators never tie anyway). Falls back to insertion sort without memory. */
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {
    unsigned char *a = base;
    if (n < 2 || !size) return;
    unsigned char *t = malloc(n * size);
    if (!t) {
        unsigned char tmp[64];
        for (size_t i = 1; i < n; i++)
            for (size_t j = i; j > 0 && cmp(a + (j - 1) * size, a + j * size) > 0; j--)
                for (size_t k = 0; k < size; k += sizeof tmp) {
                    size_t m = size - k < sizeof tmp ? size - k : sizeof tmp;
                    memcpy(tmp, a + (j - 1) * size + k, m);
                    memcpy(a + (j - 1) * size + k, a + j * size + k, m);
                    memcpy(a + j * size + k, tmp, m);
                }
        return;
    }
    for (size_t w = 1; w < n; w *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * w) {
            size_t mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            size_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                if (cmp(a + j * size, a + i * size) < 0) memcpy(t + k++ * size, a + j++ * size, size);
                else memcpy(t + k++ * size, a + i++ * size, size);
            }
            while (i < mid) memcpy(t + k++ * size, a + i++ * size, size);
            while (j < hi) memcpy(t + k++ * size, a + j++ * size, size);
        }
        memcpy(a, t, n * size);
    }
    free(t);
}

/* %.<p>f of x as glibc prints it for the host's values (sizes, |x| < 2^63): the decimal digits
 * of x * 10^p rounded half to even. */
static void put_fixed(Buf *b, double x, int prec) {
    if (x != x) return buf_puts(b, "nan");
    if (x < 0) buf_putc(b, '-'), x = -x;
    if (x > 9.2e18) return buf_puts(b, "inf");
    double sc = 1;
    for (int i = 0; i < prec; i++) sc *= 10;
    double v = x * sc, f = __builtin_floor(v), d = v - f;
    uint64_t q = (uint64_t)f;
    if (d > 0.5 || (d == 0.5 && (q & 1))) q++;
    uint64_t ip = q, fp = 0, m = 1;
    for (int i = 0; i < prec; i++) m *= 10;
    ip = q / m, fp = q % m;
    buf_u64(b, ip);
    if (prec > 0) {
        buf_putc(b, '.');
        char dig[24];
        for (int i = prec - 1; i >= 0; i--) dig[i] = (char)('0' + fp % 10), fp /= 10;
        buf_append(b, dig, (size_t)prec);
    }
}

static void vformat(Buf *b, const char *f, va_list ap) {
    for (; *f; f++) {
        if (*f != '%') {
            buf_putc(b, *f);
            continue;
        }
        f++;
        int prec = -1;
        if (*f == '.') {
            f++;
            if (*f == '*') prec = va_arg(ap, int), f++;
            else for (prec = 0; *f >= '0' && *f <= '9'; f++) prec = prec * 10 + (*f - '0');
        }
        if (*f == 's') {
            const char *s = va_arg(ap, const char *);
            size_t n = strlen(s);
            if (prec >= 0 && (size_t)prec < n) n = (size_t)prec;
            buf_append(b, s, n);
        } else if (*f == 'd') {
            int v = va_arg(ap, int);
            if (v < 0) buf_putc(b, '-'), buf_u64(b, (uint64_t)0 - (uint64_t)(int64_t)v);
            else buf_u64(b, (uint64_t)v);
        } else if (*f == 'u') buf_u64(b, va_arg(ap, unsigned));
        else if (f[0] == 'z' && f[1] == 'u') buf_u64(b, va_arg(ap, size_t)), f++;
        else if (f[0] == 'l' && f[1] == 'l' && f[2] == 'u') buf_u64(b, va_arg(ap, unsigned long long)), f += 2;
        else if (*f == 'f') put_fixed(b, va_arg(ap, double), prec < 0 ? 6 : prec);
        else if (*f == '%') buf_putc(b, '%');
        else return; /* not used by the host: stop */
    }
}

int vsnprintf(char *out, size_t cap, const char *fmt, va_list ap) {
    Buf b;
    buf_init(&b);
    vformat(&b, fmt, ap);
    if (b.oom) {
        buf_free(&b);
        if (cap) out[0] = 0;
        return -1;
    }
    if (cap) {
        size_t k = b.len < cap - 1 ? b.len : cap - 1;
        if (k) memcpy(out, b.p, k);
        out[k] = 0;
    }
    int n = (int)b.len;
    buf_free(&b);
    return n;
}

int snprintf(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return n;
}

/* ---- compiler support ----
 * __multi3: the 128-bit multiply clang calls for __builtin_mul_overflow on 64-bit values and
 * 64x64->128 products (viewfile.c, meshcodec.c), which the freestanding link has no runtime for.
 * Schoolbook on 32-bit halves: only 64-bit multiplies, shifts and adds (no recursion into
 * itself). */
typedef unsigned __int128 cc_u128;
cc_u128 __multi3(cc_u128 a, cc_u128 b);
cc_u128 __multi3(cc_u128 a, cc_u128 b) {
    uint64_t al = (uint64_t)a, ah = (uint64_t)(a >> 64), bl = (uint64_t)b, bh = (uint64_t)(b >> 64);
    uint64_t a0 = al & 0xffffffffu, a1 = al >> 32, b0 = bl & 0xffffffffu, b1 = bl >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffu) + (p10 & 0xffffffffu);
    uint64_t lo = (mid << 32) | (p00 & 0xffffffffu);
    uint64_t hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32) + al * bh + ah * bl;
    return ((cc_u128)hi << 64) | lo;
}

#ifdef CC_VIEW_ONLY
/* ---- the viewer-only build (build.sh wasm-view, ticket W1) ----
 * build.sh VIEW_DENY leaves out verbs.c, verb_table.c, ifc_in.c and ifc_out.c. Their symbols that
 * the kept files still reference are defined here: an empty verb table (the `verbs` query answers
 * [], `describe` "no verb with this name") and refusals. The calls that reach them (verb, the place
 * tool, import, export) are refused before, by session/view_only.c and wasm_api.c's VIEW_ONLY. */
#include "ifc_in.h"
#include "ifc_out.h"
#include "verb_table.h"
#include "verbs.h"
#include "view_only.h"

static const cc_verb_def no_verb = {"", "", "{}", NULL, 1};
const cc_verb_def cc_verb_table[] = {no_verb};
const size_t cc_verb_count = 0;
const cc_verb_def cc_verb_c_additions[] = {no_verb};
const size_t cc_verb_c_addition_count = 0;
void cc_verbs_list_json(Buf *out) { buf_puts(out, "[]"); }

int cc_verb_run_ex(const cc_model *m, const char *name, const char *args, size_t n, int dry_run, int64_t if_rev,
                   uint64_t current_rev, cc_cmds *out, Buf *err) {
    (void)m, (void)name, (void)args, (void)n, (void)dry_run, (void)if_rev, (void)current_rev, (void)out;
    buf_puts(err, CC_VIEW_ONLY_TEXT);
    return -1;
}

/* SLAB1: the place tool's polygon slab (calls.c), refused as every verb. */
int cc_verb_new_slab(const cc_model *m, const cc_gid *storey, const double (*pts)[2], size_t n, const double sizes[5],
                     const char *material_name, cc_cmds *out, Buf *err) {
    (void)m, (void)storey, (void)pts, (void)n, (void)sizes, (void)material_name, (void)out;
    buf_puts(err, CC_VIEW_ONLY_TEXT);
    return -1;
}

int cc_ifc_import(cc_model *m, cc_ifc_report *rep, const char *text, size_t n, cc_error *err) {
    (void)text, (void)n;
    cc_model_init(m);
    memset(rep, 0, sizeof *rep);
    memcpy(err->msg, CC_VIEW_ONLY_TEXT, sizeof CC_VIEW_ONLY_TEXT);
    err->offset = CC_NO_OFFSET;
    return -1;
}
void cc_ifc_report_free(cc_ifc_report *rep) { buf_free(&rep->lines); }

int cc_ifc_export(const cc_model *m, const char *file_name, const char *timestamp, cc_ifc_schema schema, Buf *out) {
    (void)m, (void)file_name, (void)timestamp, (void)schema, (void)out;
    return -1;
}
void cc_iso_utc(int64_t secs, char *out) { (void)secs, out[0] = 0; }
#endif
