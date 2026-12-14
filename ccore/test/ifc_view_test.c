/* IFC text to a .bimbleview (src/ifc_view.h, ticket CONVERT). For the synthetic IFC fixtures of
 * golden/ifc and golden/ifc_c: the view file read back by the C reader holds the elements, GlobalIds,
 * classes, names and triangles of cc_ifc_read on the same text; its stream is the writer's
 * (cc_viewfile_write_meta) plus one section of property sets whose entries are cc_ifc_psets's; two
 * conversions give the same bytes; what the readers do with the appended section, gzipped and raw;
 * openings with and without the kernel; cut and damaged input (no crash, an error or a file that
 * reads back). */
#include "check.h"
#include "boolean.h"
#include "ifc_psets.h"
#include "ifc_read.h"
#include "ifc_view.h"
#include "inflate.h"
#include "viewfile.h"

static const char *const FIXTURES[][2] = {
    {"golden/ifc", "frame.ifc"},
    {"golden/ifc", "frame2.ifc"},
    {"golden/ifc", "frame.ifc2x3.ifc"},
    {"golden/ifc/fixtures", "opening.ifc"},
    {"golden/ifc/fixtures", "mapped_item.ifc"},
    {"golden/ifc/fixtures", "faceted_brep.ifc"},
    {"golden/ifc/fixtures", "triangulated.ifc"},
    {"golden/ifc/fixtures", "ishape_beam.ifc"},
    {"golden/ifc_c/fixtures", "opening_beside.ifc"},
    {"golden/ifc_c/fixtures", "deep_nesting.ifc"},
    {"golden/ifc_c/fixtures", "revolved.ifc"},
};
#define NFIX (sizeof FIXTURES / sizeof FIXTURES[0])

static char label[256];
static const char *L(const char *name, const char *what) {
    snprintf(label, sizeof label, "%s: %s", name, what);
    return label;
}

static int str_eq(cc_str a, cc_str b) { return a.n == b.n && (!a.n || !memcmp(a.p, b.p, a.n)); }

/* The sections of a raw stream, as "HEAD META ELEM PRPZ " (kinds in file order); "?" when they do not
 * fill the stream exactly. */
static void kinds(const char *p, size_t n, char *out, size_t cap) {
    size_t at = 12, o = 0;
    out[0] = 0;
    while (at + 12 <= n && o + 6 < cap) {
        uint64_t len = 0;
        for (int i = 0; i < 8; i++) len |= (uint64_t)(uint8_t)p[at + 4 + i] << (8 * i);
        if (len > n - at - 12) break;
        memcpy(out + o, p + at, 4), out[o + 4] = ' ', out[o + 5] = 0, o += 5;
        at += 12 + (size_t)len;
    }
    if (at != n) snprintf(out, cap, "?");
}

typedef struct {
    const uint8_t *p;
    uint64_t n;
} Mem;
static int mem_rd(void *ctx, uint64_t off, size_t n, void *dst) {
    Mem *m = ctx;
    if (off > m->n || n > m->n - off) return -1;
    memcpy(dst, m->p + off, n);
    return 0;
}

static uint64_t drawn(const cc_viewfile *v) {
    uint64_t t = 0;
    for (size_t k = 0; k < v->nelements; k++) t += cc_viewfile_local_mesh(v, k)->ni / 3;
    return t;
}

static void fixture(const char *dir, const char *name) {
    size_t n;
    char *text = slurp(dir, name, &n);
    cc_error err;
    /* the reference: the display reader itself, and its property sets */
    cc_ifc_scene s;
    int rc = cc_ifc_read(text, n, &s, &err);
    check_true(L(name, "the fixture reads"), rc == 0 && s.scene.nelements > 0);
    Buf table;
    buf_init(&table);
    check_true(L(name, "its property sets read"), rc == 0 && cc_ifc_psets(text, n, &s, &table, &err) == 0);
    uint64_t want_tris = 0;
    for (size_t k = 0; rc == 0 && k < s.scene.nelements; k++) {
        const cc_scene_element *e = &s.scene.elements[k];
        want_tris += (e->shape >= 0 ? s.scene.shapes[e->shape].ni : e->mesh.ni) / 3;
    }

    /* the default: gzipped, with the sets */
    Buf gz, gz2, raw, bare, inflated;
    buf_init(&gz), buf_init(&gz2), buf_init(&raw), buf_init(&bare), buf_init(&inflated);
    cc_ifc_view_stats st, st2;
    check_true(L(name, "converts"), cc_ifc_to_view(text, n, NULL, &gz, &st, &err) == 0);
    check_true(L(name, "gzipped by default"), gz.len > 2 && (uint8_t)gz.p[0] == 0x1f && (uint8_t)gz.p[1] == 0x8b);
    check_true(L(name, "stats: the reader's elements and triangles"), st.elements == s.scene.nelements && st.triangles == want_tris &&
                                                                         st.warnings == s.scene.nwarnings);
    check_true(L(name, "converts again"), cc_ifc_to_view(text, n, NULL, &gz2, &st2, &err) == 0);
    check_eq(L(name, "twice: the same bytes"), gz2.p, gz2.len, gz.p, gz.len);
    check_true(L(name, "twice: the same stats"), !memcmp(&st, &st2, sizeof st));

    cc_viewfile v;
    rc = cc_viewfile_read((const uint8_t *)gz.p, gz.len, &v, &err);
    check_true(L(name, "the C reader opens it"), rc == 0);
    if (rc == 0) {
        check_true(L(name, "elements = cc_ifc_read's"), v.nelements == s.scene.nelements);
        check_true(L(name, "shapes = the stats'"), v.nshapes == st.shapes && v.nshapes <= s.scene.nshapes);
        check_true(L(name, "triangles drawn = cc_ifc_read's"), drawn(&v) == want_tris);
        int ids = 1, text_ok = 1;
        for (size_t k = 0; k < v.nelements && k < s.scene.nelements; k++) {
            ids = ids && str_eq(v.elements[k].global_id, s.info[k].global_id) && v.elements[k].global_id.n > 0;
            text_ok = text_ok && str_eq(v.elements[k].name, s.info[k].name) && str_eq(v.elements[k].class_name, s.info[k].class_name) &&
                      str_eq(v.elements[k].storey, s.info[k].storey) && str_eq(v.elements[k].material, s.info[k].material);
        }
        check_true(L(name, "GlobalIds = cc_ifc_read's, in order"), ids);
        check_true(L(name, "names, classes, storeys, materials = cc_ifc_read's"), text_ok);
        check_true(L(name, "storeys and warnings = cc_ifc_read's"), v.nstoreys == s.nstoreys && v.nwarnings == s.scene.nwarnings);
        check_true(L(name, "gzipped: the sets are not served (has_psets 0), no source, no proxies, no tiles"),
                   !v.has_psets && !v.has_source && !v.has_hlod && !v.has_tiles);
    }
    cc_viewfile_free(&v);

    /* raw: the stream the gzip holds; the writer's bytes then one section */
    cc_ifc_view_opts o_raw = {1, 0}, o_bare = {1, 1}, o_gz_bare = {0, 1};
    check_true(L(name, "converts raw"), cc_ifc_to_view(text, n, &o_raw, &raw, &st2, &err) == 0);
    const char *why = NULL;
    check_true(L(name, "the gzip inflates"), cc_gunzip((const unsigned char *)gz.p, gz.len, (size_t)1 << 28, &inflated, &why) == 0);
    check_eq(L(name, "the gzip holds the raw stream"), inflated.p, inflated.len, raw.p, raw.len);
    check_true(L(name, "converts raw without the sets"), cc_ifc_to_view(text, n, &o_bare, &bare, &st2, &err) == 0);
    check_true(L(name, "without the sets: stats say none"), st2.psets_bytes == 0 && !st2.psets_packed && st2.elements == st.elements);
    cc_viewfile_meta mt;
    Buf direct;
    buf_init(&direct);
    check_true(L(name, "the writer alone"), cc_ifc_scene_meta(&s, &mt) == 0 && cc_viewfile_write_meta(&mt, &s.scene, 0, &direct) == 0);
    cc_viewfile_meta_free(&mt);
    check_eq(L(name, "without the sets: the writer's bytes"), bare.p, bare.len, direct.p, direct.len);
    check_true(L(name, "with the sets: the same bytes, then one section"),
               raw.len == bare.len + 12 + st.psets_bytes && !memcmp(raw.p, bare.p, bare.len) && st.psets_packed &&
                   !memcmp(raw.p + bare.len, "PRPZ", 4));
    char ks[512];
    kinds(raw.p, raw.len, ks, sizeof ks);
    check_true(L(name, "sections: HEAD, META, (GEOR), ELEM..., PRPZ; no SRCE, HLOD, TILE"),
               !strncmp(ks, "HEAD META ", 10) && strlen(ks) >= 20 && !strcmp(ks + strlen(ks) - 10, "ELEM PRPZ ") && !strstr(ks, "SRCE") &&
                   !strstr(ks, "HLOD") && !strstr(ks, "TILE") && !strstr(ks, "PROP"));
    kinds(bare.p, bare.len, ks, sizeof ks);
    check_true(L(name, "without the sets: no PRPZ, ELEM last"), !strstr(ks, "PRPZ") && strlen(ks) >= 15 && !strcmp(ks + strlen(ks) - 5, "ELEM "));
    buf_clear(&gz2);
    check_true(L(name, "gzipped without the sets: smaller, reads"),
               cc_ifc_to_view(text, n, &o_gz_bare, &gz2, &st2, &err) == 0 && gz2.len < gz.len &&
                   cc_viewfile_read((const uint8_t *)gz2.p, gz2.len, &v, &err) == 0 && v.nelements == s.scene.nelements);
    cc_viewfile_free(&v);

    /* raw: the reader keeps the section's place, and each element's entry is cc_ifc_psets's */
    rc = cc_viewfile_read((const uint8_t *)raw.p, raw.len, &v, &err);
    check_true(L(name, "raw: opens, the sets' place kept (has_psets, packed)"),
               rc == 0 && v.has_psets && v.psets_packed && v.psets_off == bare.len + 12 && v.psets_len == st.psets_bytes &&
                   v.nelements == s.scene.nelements);
    if (rc == 0 && v.has_psets) {
        Mem m = {(const uint8_t *)raw.p + v.psets_off, v.psets_len};
        int same = 1, any = 0;
        for (size_t k = 0; k < v.nelements; k++) {
            Buf e;
            buf_init(&e);
            const uint8_t *wp;
            size_t wn;
            if (cc_psets_packed_entry(mem_rd, &m, m.n, k, &e) || cc_psets_entry((const uint8_t *)table.p, table.len, k, &wp, &wn) ||
                e.len != wn || (wn && memcmp(e.p, wp, wn)))
                same = 0;
            any = any || e.len > 2;
            buf_free(&e);
        }
        check_true(L(name, "raw: every element's sets = cc_ifc_psets's"), same);
        if (strstr(text, "IFCPROPERTYSET(")) check_true(L(name, "an element has sets"), any);
    }
    cc_viewfile_free(&v);
    rc = cc_viewfile_read_mapped((const uint8_t *)raw.p, raw.len, &v, &err);
    check_true(L(name, "raw: the mapped reader opens it too"), rc == 0 && v.lazy && v.has_psets && v.nelements == s.scene.nelements);
    cc_viewfile_free(&v);

    buf_free(&gz), buf_free(&gz2), buf_free(&raw), buf_free(&bare), buf_free(&inflated), buf_free(&direct), buf_free(&table);
    cc_ifc_scene_free(&s);
    free(text);
}

/* golden/ifc/fixtures/opening.ifc: one wall with one opening. With the kernel the wall is cut (more
 * triangles, no warning); without it (wasm, CC_NO_KERNEL=1) it is drawn uncut and the file says so.
 * The same element either way. */
static void openings(void) {
    size_t n;
    char *text = slurp("golden/ifc/fixtures", "opening.ifc", &n);
    cc_ifc_view_opts o = {1, 1};
    cc_error err;
    const cc_boolean *k = cc_boolean_kernel();
    Buf cut, uncut;
    buf_init(&cut), buf_init(&uncut);
    cc_ifc_view_stats sc, su;
    memset(&sc, 0, sizeof sc);
    if (k) check_true("opening: converts with the kernel", cc_ifc_to_view(text, n, &o, &cut, &sc, &err) == 0 && sc.kernel);
    cc_boolean_set(NULL);
    check_true("opening: converts without the kernel", cc_ifc_to_view(text, n, &o, &uncut, &su, &err) == 0 && !su.kernel);
    cc_boolean_set(k);
    check_true("opening, no kernel: 1 element, 12 triangles (the box), a warning", su.elements == 1 && su.triangles == 12 && su.warnings >= 1);
    cc_viewfile v;
    int rc = cc_viewfile_read((const uint8_t *)uncut.p, uncut.len, &v, &err);
    int said = 0;
    for (size_t i = 0; rc == 0 && i < v.nwarnings; i++) said = said || (v.warnings[i].n > 0);
    check_true("opening, no kernel: the file holds the warning", rc == 0 && said);
    cc_viewfile_free(&v);
    if (k) {
        check_true("opening, kernel: the same element, cut (32 triangles), no warning", sc.elements == 1 && sc.triangles == 32 && sc.warnings == 0);
        check_true("opening: the two files differ", cut.len != uncut.len || memcmp(cut.p, uncut.p, cut.len));
    } else {
        printf("note: this build has no boolean kernel: the cut opening is not checked\n");
    }
    buf_free(&cut), buf_free(&uncut);
    free(text);
}

/* What a converted file must be after any input: an error with its text and nothing appended, or a
 * view file the reader opens. Returns 1 ok (and *ok = converted), 0 a broken promise. */
static int clean(const char *p, size_t n, int *ok, size_t *elements) {
    Buf b;
    buf_init(&b);
    buf_puts(&b, "kept");
    cc_error err;
    cc_ifc_view_stats st;
    err.msg[0] = 0;
    int rc = cc_ifc_to_view(p, n, NULL, &b, &st, &err), good;
    *ok = rc == 0;
    *elements = st.elements;
    if (rc) {
        good = rc == -1 && err.msg[0] && b.len == 4 && !memcmp(b.p, "kept", 4);
    } else {
        cc_viewfile v;
        good = b.len > 4 && !memcmp(b.p, "kept", 4) && cc_viewfile_read((const uint8_t *)b.p + 4, b.len - 4, &v, &err) == 0 &&
               v.nelements == st.elements;
        cc_viewfile_free(&v);
    }
    buf_free(&b);
    return good;
}

static void hostile(void) {
    size_t n, ne;
    int ok;
    cc_error err;
    Buf b;
    buf_init(&b);
    /* not an IFC at all */
    check_true("empty input: an error", cc_ifc_to_view("", 0, NULL, &b, NULL, &err) == -1 && !strncmp(err.msg, "parse: ", 7) && b.len == 0);
    check_true("text that is not STEP: an error", cc_ifc_to_view("hello", 5, NULL, &b, NULL, &err) == -1 && !strncmp(err.msg, "parse: ", 7) && b.len == 0);
    static const char other[] = "ISO-10303-21;\nHEADER;\nFILE_SCHEMA(('AUTOMOTIVE_DESIGN'));\nENDSEC;\nDATA;\nENDSEC;\nEND-ISO-10303-21;\n";
    check_true("STEP of another schema: not an IFC file",
               cc_ifc_to_view(other, sizeof other - 1, NULL, &b, NULL, &err) == -1 && !strncmp(err.msg, "not an IFC file", 15) && b.len == 0);
    static const uint8_t bin[] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0xff, 0, 1, 2, 3};
    check_true("binary bytes (a gzip): an error", cc_ifc_to_view((const char *)bin, sizeof bin, NULL, &b, NULL, &err) == -1 && err.msg[0] && b.len == 0);
    buf_free(&b);

    /* every prefix of a fixture with an opening and property sets. The reader is the host's: a text cut
     * inside its header is refused; cut later it reads what is whole (as an open of that file does), so
     * the conversion succeeds with at most the full file's elements. Measured: the first prefix that
     * converts ends inside the DATA section. */
    char *text = slurp("golden/ifc/fixtures", "opening.ifc", &n);
    const char *data = strstr(text, "DATA;");
    size_t header = data ? (size_t)(data - text) : 0, refused = 0, converted = 0, with_element = 0;
    int all = 1, head_refused = 1, never_more = 1;
    for (size_t k = 0; k < n; k++) {
        char *c = malloc(k ? k : 1); /* a block of exactly the bytes, no terminator (the wasm's caller gives none): ASan sees any read past the cut */
        memcpy(c, text, k);
        all = clean(c, k, &ok, &ne) && all;
        if (ok) converted++, with_element += ne > 0;
        else refused++;
        if (k < header && ok) head_refused = 0;
        if (ok && ne > 1) never_more = 0;
        free(c);
    }
    check_true("every prefix: an error with its text, or a file that reads back", all);
    check_true("a text cut inside its header: refused", header > 100 && head_refused && refused >= header);
    check_true("a cut never adds an element", never_more);
    check_true("a text cut in its data converts with what is whole (the reader's rule, as an open)", converted > 0 && with_element > 0);
    printf("note: opening.ifc, %zu bytes: %zu prefixes refused, %zu converted (%zu of them with the wall)\n", n, refused, converted, with_element);

    /* damage: one byte changed at a time (three values), through the whole text */
    all = 1;
    size_t bad = 0;
    for (size_t k = 0; k < n; k++) {
        static const char with[3] = {0, '(', '\''};
        char *c = malloc(n); /* no terminator here either */
        memcpy(c, text, n);
        c[k] = with[k % 3];
        all = clean(c, n, &ok, &ne) && all;
        bad += !ok;
        free(c);
    }
    check_true("every damaged byte: an error with its text, or a file that reads back", all);
    check_true("some damage is refused", bad > 0);
    printf("note: opening.ifc: %zu of %zu one-byte changes refused\n", bad, n);
    free(text);
}

int main(void) {
    for (size_t i = 0; i < NFIX; i++) fixture(FIXTURES[i][0], FIXTURES[i][1]);
    openings();
    hostile();
    return report("ifc_view");
}
