/* The converter wasm (build.sh wasm-convert -> out/wasm/bimble-convert.wasm, ticket CONVERT): IFC
 * bytes in, .bimbleview bytes out (ifc_view.h), and nothing else: no session, no model, no calls.
 * Compiled only for __wasm__ with -DCC_WASM_CONVERT: every other build sees an empty file (the
 * editor and viewer modules have their own cc_alloc and cc_free, wasm_api.c). No imports: Node or a
 * browser instantiates it with an empty import object (tools/convert_wasm.mjs).
 *
 * Exports (all integers wasm i32; pointers and sizes are byte offsets in the module's memory):
 *   cc_alloc(n) -> ptr        malloc; 0 when out of memory
 *   cc_free(ptr)              free (0 is fine)
 *   convert(ptr, len, flags, res) -> status
 *                             the IFC text at ptr[0..len) (the caller's, freed by the caller);
 *                             flags bit 0: raw (not gzipped), bit 1: no property sets;
 *                             res: 32 bytes the caller owns, little-endian:
 *                               0 u32 ptr, 4 u32 len   the answer (malloc'd here; the caller frees it;
 *                                                      ptr 0 when empty)
 *                               8 u32 elements, 12 u32 shared shapes, 16 u64 triangles drawn,
 *                               24 u32 warnings, 28 u32 property sets bytes
 *                             status 200: the answer is the view file; 400: the answer is the error
 *                             text (UTF-8, the core's); 500: out of memory (the answer may be empty).
 * The module has no boolean kernel (manifold is C++, native only): openings and boolean results are
 * drawn uncut, with the reader's warning in the file. The memory grows during a call: read
 * memory.buffer again after it. */
#if defined(__wasm__) && defined(CC_WASM_CONVERT)
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "buf.h"
#include "ifc_view.h"

#define EXPORT(name) __attribute__((export_name(name)))

typedef struct {
    uint32_t ptr, len, elements, shapes;
    uint64_t triangles;
    uint32_t warnings, psets_bytes;
} cc_convert_res;

EXPORT("cc_alloc") void *wc_alloc(size_t n) { return malloc(n ? n : 1); }
EXPORT("cc_free") void wc_free(void *p) { free(p); }

EXPORT("convert") int wc_convert(const char *p, size_t n, int flags, cc_convert_res *r) {
    cc_ifc_view_opts o = {flags & 1, (flags >> 1) & 1};
    cc_ifc_view_stats st;
    cc_error err;
    Buf b;
    buf_init(&b);
    memset(r, 0, sizeof *r);
    int status = 200;
    if (cc_ifc_to_view(p, n, &o, &b, &st, &err)) {
        status = strcmp(err.msg, "out of memory") ? 400 : 500;
        buf_free(&b), buf_init(&b);
        buf_puts(&b, err.msg);
        if (b.oom) buf_free(&b), buf_init(&b), status = 500;
    } else {
        r->elements = (uint32_t)st.elements, r->shapes = (uint32_t)st.shapes, r->triangles = st.triangles;
        r->warnings = (uint32_t)st.warnings, r->psets_bytes = (uint32_t)st.psets_bytes;
    }
    r->ptr = b.len ? (uint32_t)(uintptr_t)b.p : 0;
    r->len = (uint32_t)b.len;
    if (!b.len) buf_free(&b);
    return status;
}
#endif
