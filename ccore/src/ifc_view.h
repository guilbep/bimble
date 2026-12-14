/* IFC text to a `.bimbleview` (ticket CONVERT, 14 Dec 2026): the view file a web page shows without
 * the core. One call, pure: the IFC display reader (ifc_read.h, its default detail: what an open of
 * the same IFC draws, openings cut by the boolean kernel when the build has one), the scene's META
 * (cc_ifc_scene_meta), the view file writer (viewfile.h) and, unless asked not to, the elements'
 * property sets (ifc_psets.h) packed in a last section PRPZ (cc_psets_pack; PROP when the packer
 * refuses the table). The chain is a link cache's (session/link_cache.c), without the session:
 *   - no section SRCE: it holds the IFC file's size and time, which a pure function does not know
 *     (and which would make two conversions of the same text differ);
 *   - no sections HLOD and TILE: no proxies, no tile pyramid (format version 1 of the plain file).
 * The sections are written raw, then the whole stream is one gzip member (inflate.h: bytes after
 * a gzip member are an error, so nothing is appended to a gzipped file).
 *
 * What the readers do with the result (viewfile.c, checked by test/ifc_view_test.c): a gzipped file
 * opens as any view file; its PRPZ section's head is checked and the sets are then not served
 * (cc_viewfile_read: has_psets is cleared for a gzipped file, the offsets being the stream's, not
 * the file's). A raw file (opts.raw) opens the same and keeps the section's place in the file
 * (has_psets, psets_packed): a link of it serves each element's sets (session/m1links.c;
 * test/convert_test.mjs links both files in the native host).
 *
 * The same text gives the same bytes on any thread count (ifc_read.h) and in every build with the
 * same kernel; a build without the kernel (wasm) draws openings uncut and says so in the scene's
 * warnings (META), so its bytes differ where the IFC has openings or boolean results. */
#ifndef CCORE_IFC_VIEW_H
#define CCORE_IFC_VIEW_H
#include <stddef.h>
#include <stdint.h>
#include "buf.h"
#include "model.h"

typedef struct { /* all zero: the defaults */
    int raw;      /* 1: the stream itself, not gzipped */
    int no_psets; /* 1: no property sets section */
} cc_ifc_view_opts;

typedef struct {
    size_t elements;    /* HEAD's elements */
    size_t shapes;      /* HEAD's shared shapes: those an element uses */
    uint64_t triangles; /* drawn: every element's triangles, a shared shape counted once per element */
    size_t warnings;    /* the reader's warnings (META) */
    size_t psets_bytes; /* the property sets section's payload, 0 when none */
    int psets_packed;   /* 1: PRPZ, 0: PROP (or none) */
    int kernel;         /* 1: this build cuts openings (boolean.h) */
} cc_ifc_view_stats;

/* Appends the view file of IFC `text` to `out` (opts NULL: the defaults). `st` (optional) is always
 * set. 0 ok; -1 with `err`: the reader's text ("parse: line N: …", "not an IFC file (schema \"…\")"),
 * "property sets: …" or "out of memory"; nothing is appended then. */
int cc_ifc_to_view(const char *text, size_t n, const cc_ifc_view_opts *opts, Buf *out, cc_ifc_view_stats *st,
                   cc_error *err);
#endif
