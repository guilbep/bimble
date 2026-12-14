/* IFC text to a .bimbleview, see ifc_view.h. The chain of session/link_cache.c (cc_link_job_run: the
 * read, the META, the view file, the packed property sets) without the session, the cache and SRCE. */
#include "ifc_view.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "boolean.h"
#include "ifc_psets.h"
#include "ifc_read.h"
#include "inflate.h"
#include "viewfile.h"

static int fail(cc_error *err, const char *what, const char *why) {
    snprintf(err->msg, sizeof err->msg, "%s%s", what, why);
    err->offset = CC_NO_OFFSET;
    return -1;
}

int cc_ifc_to_view(const char *text, size_t n, const cc_ifc_view_opts *opts, Buf *out, cc_ifc_view_stats *st,
                   cc_error *err) {
    cc_ifc_view_opts none = {0, 0};
    cc_ifc_view_stats local;
    if (!opts) opts = &none;
    if (!st) st = &local;
    memset(st, 0, sizeof *st);
    st->kernel = cc_boolean_kernel() != NULL;
    err->msg[0] = 0, err->offset = CC_NO_OFFSET;

    cc_ifc_scene s;
    if (cc_ifc_read(text, n, &s, err)) { /* the default detail: an open's (session.c cc_session_open_file) */
        cc_ifc_scene_free(&s);
        return -1;
    }
    int rc = -1;
    cc_viewfile_meta mt;
    Buf raw, ps, pk;
    buf_init(&raw), buf_init(&ps), buf_init(&pk);
    unsigned char *used = calloc(s.scene.nshapes + 1, 1); /* the shapes an element uses */
    if (cc_ifc_scene_meta(&s, &mt) || cc_viewfile_write_meta(&mt, &s.scene, 0, &raw) || raw.oom || !used) {
        fail(err, "out of memory", "");
        goto done;
    }
    if (!opts->no_psets) {
        cc_error pe;
        pe.msg[0] = 0;
        if (cc_ifc_psets(text, n, &s, &ps, &pe) || ps.oom) {
            fail(err, ps.oom || !pe.msg[0] ? "out of memory" : "property sets: ", ps.oom || !pe.msg[0] ? "" : pe.msg);
            goto done;
        }
        /* packed (each distinct set once, in gzip blocks); a table the packer refuses goes as it is (link_cache.c) */
        int packed = cc_psets_pack((const uint8_t *)ps.p, ps.len, &pk) == 0 && !pk.oom;
        if (packed ? cc_viewfile_append_psets_packed(&raw, pk.p, pk.len) : cc_viewfile_append_psets(&raw, ps.p, ps.len)) {
            fail(err, "out of memory", "");
            goto done;
        }
        st->psets_packed = packed;
        st->psets_bytes = packed ? pk.len : ps.len;
    }
    {
        size_t before = out->len;
        if (opts->raw) buf_append(out, raw.p, raw.len);
        else if (cc_gzip((const unsigned char *)raw.p, raw.len, out)) out->oom = 1;
        if (out->oom) {
            if (out->len > before) out->len = before;
            fail(err, "out of memory", "");
            goto done;
        }
    }
    /* HEAD's counts: the shapes an element uses (viewfile.c write_raw numbers only those) */
    st->elements = s.scene.nelements;
    st->warnings = s.scene.nwarnings;
    for (size_t k = 0; k < s.scene.nelements; k++) {
        const cc_scene_element *e = &s.scene.elements[k];
        if (e->shape < 0) {
            st->triangles += e->mesh.ni / 3;
            continue;
        }
        st->triangles += s.scene.shapes[e->shape].ni / 3; /* in range: write_raw refused it otherwise */
        if (!used[e->shape]) used[e->shape] = 1, st->shapes++;
    }
    rc = 0;
done:
    free(used);
    buf_free(&raw), buf_free(&ps), buf_free(&pk);
    cc_viewfile_meta_free(&mt);
    cc_ifc_scene_free(&s);
    return rc;
}
