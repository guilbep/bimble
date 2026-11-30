/* The user's settings (ticket SET1): the eleven fields of the Rust viewer's `Settings`
 * (crates/bimble-viewer/src/settings.rs:7-35), read as its `from_json` reads them, written as its
 * `to_json` writes them, in the SAME file (settings_file.h: the folder the carrier picks, or the
 * session's memory when there is none: the wasm module, whose page keeps the text in the
 * browser's localStorage under Rust's key `bimble.settings`, settings.rs:246).
 *
 *   query settings          {applies, file, fonts, needs, note, text_sizes, themes, values}
 *                           values: the 11 fields, Rust's JSON names and defaults (to_json), and
 *                           the lab's `renderer` (GPU1: auto, webgl2, webgpu);
 *                           applies: whether this build uses each field; needs: what a field that
 *                           does not apply would need; note: why the file did not read (or null)
 *   query settings_text     the file's text as it is stored now, as a JSON string (null: none);
 *                           the wasm page keeps it
 *   action set_settings {field: value, ...}
 *                           validated as a whole first (Rust's ranges and ids; an unknown field,
 *                           `recent` included, refused), then written: every field Rust writes,
 *                           any other member of the file kept as it is. Session state: no history
 *                           step, rev unchanged.
 *   action settings_load {"text": "..."}
 *                           the text the page kept (wasm): the session's settings, in memory
 *   state.user              calls.rs:253: {email, name, trigram} from user_name / user_email,
 *                           null when no name is set
 *
 * L5: files only through cc_platform (settings_file.c). Not in the viewer-only wasm (stubs). */
#ifndef CCORE_SESSION_SETTINGS_H
#define CCORE_SESSION_SETTINGS_H
#include <stddef.h>
#include "buf.h"
#include "json_r.h"
#include "json_w.h"
#include "ifc_read.h" /* TESS1: cc_ifc_read_opts */

typedef struct cc_session cc_session;

#define CC_SETTINGS_LINE 120                           /* settings.rs short_line: 120 characters */
#define CC_SETTINGS_LINE_BYTES (CC_SETTINGS_LINE * 4 + 1)

typedef struct {
    double memory_share;  /* 0.2..=1.0, 0.8 */
    unsigned moving_fps;  /* 0..=240, 30 */
    int moving_proxies;   /* true */
    int gpu_cull;         /* false */
    /* VIS1 (ADR 0078 amendment 7): the lab's 3D view leaves out what the last picture hides ("Draw only what can be
     * seen", false: exact on the synthetic sweep, not yet on a real project of links). Not one of Rust's fields: not in to_json, written to the file only once set (as renderer). */
    int draw_visible;
    /* VIS1 (the owner: every optimisation a setting, a good default and an exact value): the 3D view's edges
     * ("screen": found on screen, "lines": every element's edge lines, "none"); back faces culled (false: a shape
     * may be open or wound either way); a still frame leaves out what is under still_px pixels (0..8, 0: off); the
     * fill after a stop drawn offscreen and shown when complete (refill_offscreen, true). Not Rust's: written once set. */
    char edge_mode[8];
    int cull_back;
    double still_px;
    int refill_offscreen;
    char theme[24];       /* ui_theme.rs THEMES ids, "grey" */
    char ui_font[12];     /* "roboto" | "ubuntu" */
    float text_size;      /* f32, 10..=16, 12 */
    char user_name[CC_SETTINGS_LINE_BYTES];
    char user_email[CC_SETTINGS_LINE_BYTES];
    char coordinates[16]; /* "survey" | "wgs84" | "utm" | "epsg:<n>" */
    /* GPU1 (ADR 0083): the lab's 3D renderer, "auto" | "webgl2" | "webgpu" ("auto"). Not one of Rust's
     * fields (its viewer chose wgpu's backend itself): not in to_json, written to the file only once
     * set (a file without it keeps its bytes); query settings lists it in `values`. */
    char renderer[8];
    /* SIZE3 (ADR 0078 amendment 5): the GPU memory the links' detail may take in the lab's 3D view, MB
     * (64..=65536, 768). Not Rust's (its viewer had no budget across links): as `renderer`, written to the
     * file only once set, listed in query settings' `values`. */
    unsigned link_gpu_mb;
    /* TESS1 (ADR 0085): the detail a link's IFC is converted at (ifc_read.h cc_ifc_detail): "exact" (as
     * Rust read it: chords within 0.5 mm, no boolean shortcut), "standard" (the default: 2 mm, 18
     * degrees), "light" (10 mm, 30 degrees), "custom" (link_chord_mm, 0.01..1000, 2; link_max_deg,
     * 1..90, 18). Not Rust's: as `renderer`, each written to the file only once set, listed in query
     * settings' `values`; a link whose cache has another detail is converted again on its next load or
     * Reload (link_cache.h, the SRCE's "detail"). A link's Reload may name its own (manage_links). */
    char link_detail[10];
    double link_chord_mm, link_max_deg;
    /* GPU2: `bimble-ccore open` starts a Chromium-family browser in an app window with its own profile and
     * the flags that give WebGPU (host/main.c, as `open --app`). A lab field as `renderer`: not in
     * to_json, written only once set; false by default. */
    int open_app;
    /* SHELL1 (ADR 0078 amendment 8): the links' baked exterior shell, "priority" (the default: the same tiles, those seen from
     * outside fetched and drawn first, tiles.h CC_TILES_SEL_PRIORITY) | "off" (plain order) | "filter" (EXPERIMENTAL: the outside
     * walk leaves out what the shell says is inside; can hide visible elements, measured 0 to 1.2 % of the seen elements per
     * frame on a real project). Not Rust's: as `renderer`, written once set. */
    char shell_mode[12]; /* "priority" needs 9 bytes: 8 let its NUL spill into the next field */
    /* VIS2: the web page's session log with the native host (host/server.c POST /session_log: the page's frames, inputs,
     * errors and report under $XDG_STATE_HOME/bimble/web-sessions/<UTC>-<pid>/), true by default; false: nothing written.
     * Not Rust's: as `renderer`, written once set off. */
    int session_log;
    /* VIS2 (28 Nov): a click's pick from the element attachment's copy, read back while idle (the page's memory: 4 MB at
     * 1280 x 800, 33 MB at 4K): true; false, the pick as before (a pixel read, the ray, or the scan). Written once set off. */
    int pick_copy;
    /* WEBNAV (docs/spec/navigation.md, the owner's rules of 30 Nov 2026), shared by the lab and the native app: what a scroll
     * does, "zoom" (every scroll zooms: the default) | "pan" (a fractional, touchpad scroll pans) | "auto" (a touchpad pans,
     * a wheel zooms: NUI3's rule); the zoom's speed, x0.25 to x4 (1). Not Rust's: as `renderer`, written once set (sorted
     * after user_name: wheel_mode, zoom_speed). */
    char wheel_mode[6];
    double zoom_speed;
    /* WEBNAV (docs/spec/navigation.md "Motion", ticket NAVFEEL), shared by the lab and the app, whole ms: a wheel notch's easing
     * (nav_smoothing_ms, 0..1000, 100; 0: at once), inertia after a drag (nav_inertia_ms, 0..2000, 0: off), the turns' time
     * (anim_ms, 0..2000, 300; 0: a jump), a gesture's hold after its last move (nav_hold_ms, 0..2000, 150). Written once set. */
    unsigned nav_smoothing_ms, nav_inertia_ms, anim_ms, nav_hold_ms;
    /* WEBNAV (the spec's view cube, from the app's side): a drag on the cube or its ring keeps what the press was on ("press",
     * the default) or is decided again at every event ("pointer": the old rule, which lost most of a pull that left the
     * cube's outline). Written once set (sorted before cull_back). */
    char cube_drag_mode[8];
} cc_settings;
#define CC_LINK_GPU_MB_DEFAULT 768u

/* TESS1: the links' detail of the settings now (the file's, else memory's). */
void cc_settings_link_opts(cc_session *s, cc_ifc_read_opts *o);
/* VIS2: the setting session_log now (the file's, else memory's): the native host's web session log. */
int cc_settings_session_log(cc_session *s);

/* Settings::default(). */
void cc_settings_default(cc_settings *s);
/* Settings::from_json on a parsed value (NULL, or not an object: the defaults). */
void cc_settings_of(const JrVal *v, cc_settings *s);
/* Settings::from_json on a text (a text that does not parse: the defaults, and -1). */
int cc_settings_parse(const char *text, size_t n, cc_settings *s);
/* `{field: value, ...}` checked against Rust's ranges and ids, then applied to `s` (all or
 * nothing). 0, or -1 with the reason in `why`. */
int cc_settings_set(cc_settings *s, const JrVal *body, Buf *why);
/* Settings::to_json (recent: `recent[0..n)`): compact, keys sorted, as serde_json writes it. */
void cc_settings_to_json(const cc_settings *s, char *const *recent, size_t nrecent, Buf *out);
/* ribbon.rs trigram: the first three letters of one word, else the initials of the first three
 * words, upper case; 0 when the name is blank. */
int cc_settings_trigram(const char *name, char *out, size_t cap);

/* ---- the session's settings ---- */
int cc_settings_query(cc_session *s, Buf *out);
int cc_settings_text_query(cc_session *s, Buf *out);
int cc_settings_action(cc_session *s, const char *name, const char *body, size_t n, Buf *out);
/* state.user (calls.rs:253). */
void cc_settings_user_json(cc_session *s, JsonW *w);
void cc_settings_free(cc_session *s);

/* query about {graphics?, commit?} (lib.rs:4081): {build, commit, graphics, platform, text,
 * version}; graphics and commit are the page's (the WebGL renderer, the page's build), text is
 * what "Copy for a bug report" copies (lib.rs:4089). In the viewer-only build too. */
int cc_about_json(const char *version, const char *body, size_t n, Buf *out);
#endif
