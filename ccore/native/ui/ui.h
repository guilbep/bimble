/* bimble, the native Linux app (ticket NUI1, ADR 0084; spike NAT2's prototype I): the C session
 * in-process (cc_call, as the host's POST /<op>/<name>), the native renderer (../render.h) and a Dear
 * ImGui shell (cimgui, C) drawn in the SAME GPU command buffer. Its declarative parts come from the web
 * UI's own data (data/ JSON files, written by web-ui/scripts/export-shell-data.mjs, embedded at build time):
 * the tabs, the ribbon, the key table, the strings, the shell machine's shape. */
#ifndef BIMBLE_NATIVE_UI_H
#define BIMBLE_NATIVE_UI_H
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include "../render.h"
#include "../loader.h"
#include "arena.h"
#include "buf.h"
#include "json_r.h"
#include "session.h"

/* ---- colours: web-ui/src/brand/tokens.css (ImU32 is ABGR) ---- */
typedef struct {
    ImU32 cream, sheet, sunk, ink, stone, line, clay, pink, ochre, slate, moss, muted, view_bg;
} Theme;
extern Theme TH;
#define C_CREAM TH.cream
#define C_SHEET TH.sheet
#define C_SUNK TH.sunk
#define C_INK TH.ink
#define C_STONE TH.stone
#define C_LINE TH.line
#define C_CLAY TH.clay
#define C_PINK TH.pink
#define C_OCHRE TH.ochre
#define C_SLATE TH.slate
#define C_MOSS TH.moss
#define C_MUTED TH.muted

/* A JSON answer kept with its arena. */
typedef struct {
    Arena arena;
    JrVal *root; /* NULL: none (or an error, in `err`) */
    char err[200];
} Json;

/* The ribbon from data/ribbon.json. */
typedef struct {
    const char *key, *action, *page, *dialog, *panel;
    int icon; /* index in the icon atlas, -1 none */
} RTool;
typedef struct {
    const char *key;
    RTool *tools;
    int ntools;
    int has_box;
} RGroup;
typedef struct {
    const char *id, *group;
    RGroup *groups;
    int ngroups;
} RTab;

enum { SCR_HOME, SCR_OPENING, SCR_MAIN };
enum { SHOW_VIEW, SHOW_PAGE };
enum { DLG_NONE, DLG_OPEN, DLG_LINK, DLG_SAVEAS, DLG_SETTINGS, DLG_PERF, DLG_KEYS, DLG_DISCARD };

/* A link as the scene draws it (view3d.c). */
typedef struct {
    uint32_t uid;
    const void *ident;   /* its data (loader.h nv_link_ident) */
    double c, s, off[3]; /* its placement in the scene */
    int colour, visible;
    unsigned proxies_gen;
    nv_part *proxy, *detail;
    int proxy_state, detail_state; /* 0 none, 1 queued, 2 drawn, 3 failed, 4 left as proxies (the GPU budget) */
    uint32_t elem0, nelem, gen;
    char name[256];
    double lo[3], hi[3];
    int has_box;
    uint64_t tris;
    double t_ready, t_proxy, t_detail, load_ms;
    nv_tileset *ts;      /* NUI2: drawn by tiles (its cache's section TILE); NULL: as parts */
    char (*ids)[22];     /* its elements' GlobalIds (tiles: no part holds them) */
    int tiles_inflight;
    const uint8_t *xmarks;  /* NUI3: the cross-link shell's marks attached to its tiles (the session's pointer, compared) */
} SLink;

typedef struct App App;

/* The scripted driver (drive.c): one step a line. */
typedef struct {
    double t_ms;   /* when (since the script started) */
    char op[24];
    char arg[512];
    float x, y;
} Step;

typedef struct { double t; double ms; char what[48]; } InputTime;
/* NUI2: a frame submitted, finished at the next frame (frames in flight) */
/* NUI4: where an input's time went, from its event to its frame's GPU fence (inputs.csv; the Performance report): before its
 * frame started, the main thread blocked on a previous frame's fence (q_fence), on the swapchain (q_acquire: vsync), asleep
 * (q_sleep), else busy (q_other: the previous frame's CPU work, other events); then its handler (the core calls made by the
 * event itself), its frame's own CPU (logic + UI build), the acquire, the recording, that frame's wait for the frame before
 * it (fence_wait) and the GPU (submit -> fence, as seen by the main thread). */
typedef struct { double t_poll, q_fence, q_acquire, q_sleep, handler, t_frame; } InQueue; /* t_frame: the first frame started after it */
typedef struct { SDL_GPUFence *f; int drew3d, pick, moving; double t_ui, t_recui, input_t; char input_what[48]; int pick_add; double st[5];
                 double t0, t_submit, fence_wait; InQueue iq; uint64_t tris; int qpick, full; nv_camera cam; int probe;
                 uint64_t seq; int gest, camchg, stale; double acq_wait; float mx, my; double yaw, pitch, dist; float cut; uint64_t tri_live; double t_seen; double t_late; uint64_t up_n, up_b; uint32_t tiles_res; } Pend; /* t_seen: its fence first seen passed (app_fence_peek) */ /* NAVFEEL: seq..tri_live (feel.c) */ /* qpick: a pick from the last frame's ids (NUI4) */ /* st: that frame's logic, acquire, UI build, 3D record, UI record */

struct App {
    /* the process */
    double t_start, t_first_picture, t_complete, t_open;
    int offscreen;
    float scale;         /* UI scale (offscreen: --scale; a window: its framebuffer's density) */
    uint32_t lw, lh;     /* window size, logical px */
    uint32_t pw, ph;     /* pixels */
    SDL_Window *win;
    SDL_GPUDevice *dev;
    SDL_GPUTexture *screen; /* the composed picture: 3D + UI (RGBA8, pw x ph) */
    const char *gpu_name, *gpu_driver;
    int quit;
    /* the core */
    cc_session *ses;
    nv_loader *loader;
    char model_path[1024];
    char config_dir[1024];
    Json actions, caps, state, views, links, sel_el, status, recent, settings, notes, mesh_key;
    int core_rev;        /* bumped after each call that may change the model: queries are asked again */
    int asked_rev;
    int links_rev, links_synced, links_busy;
    int mesh_draw_key;
    double links_polled;
    /* data shared with the web UI */
    Arena data;
    RTab *tabs;
    int ntabs, tab;
    JrVal *strings;      /* object key -> text (current language) */
    JrVal *strings_fr, *strings_en;
    int lang_en;
    JrVal *keys;         /* array of KeyRow */
    JrVal *action_cap;   /* object action -> capability */
    JrVal *machine;      /* the shell machine's shape (machine.json) */
    /* icons (icons.c) */
    SDL_GPUTexture *icon_tex;
    int icon_n, icon_cols, icon_px;
    const char **icon_src;
    /* fonts */
    ImFont *f_text, *f_semi, *f_disp, *f_mono;
    int theme;           /* 0 light, 1 dark */
    /* the 3D view */
    nv_render *r;
    nv_render_opts ro;
    nv_camera cam;
    int hlod;            /* links' proxies for far cells (default on) */
    uint64_t gpu_budget; /* the links' detail on the GPU, bytes (settings link_gpu_mb; 0: off, no limit) */
    int moving_fps;      /* settings moving_fps: the moving budget's target (0: off, every frame whole) */
    nv_part *model_part;
    SLink links_s[64];
    int nlinks;
    uint32_t link_gen, next_elem;
    double origin0[3];
    double core_origin[3];     /* the open scene's origin (world mm): the core's rays and boxes are relative to it */
    int correct_mode;          /* NUI3, the first correct picture: 1 the next 3D frame's elements kept, 2 waiting for them all */
    uint8_t *correct_ref;
    uint32_t correct_cap, correct_nref;
    int correct_step;
    double correct_t0, correct_ms;
    double xshell_t;           /* NUI3: the cross-link shell polled (every 500 ms) */
    int xshell_state;
    int have_origin, origin_links, draw_key, fitted, ids_dirty, vis_dirty;
    int origin_fit; /* WINAPP: a fit moved the scene origin to its group: the "most triangles" rule no longer moves it back */
    uint32_t *id_slot;
    size_t id_cap;
    double load_ms_total;
    uint64_t load_peak_bytes;
    float vx, vy, vw, vh;      /* the viewport rect (logical px) */
    uint32_t vpw, vph;         /* its pixels */
    int dirty;                 /* the 3D picture must be drawn again */
    int dirty_tiles;           /* NUI3: tiles arrived or are wanted: drawn again when the GPU has no 3D frame left (pace_tiles) */
    int pace_tiles;            /* NUI3 (native.json pace_tiles, on): frames for tiles only when the last 3D frame is done */
    int moving;                /* a drag or a wheel in the last 150 ms */
    double last_move;
    float moving_cut, still_cut, cut_live; /* cut_live: the moving budget's cut now */
    int adaptive;
    int drag;                  /* 0, 1 left, 2 right/middle */
    float lx, ly, dx0, dy0;
    int drag_moved;
    int drag_pan;              /* NAVCUBE: the drag pans (right, middle, Shift + left, a plan) */
    int pick_pending, pick_x, pick_y, pick_add;
    uint32_t msel[256];        /* NUI2, Ctrl-click: the other selected elements (global + 1), the last picked is `selected` */
    int nmsel;
    int drive_ctrl;            /* the driver's Ctrl held for the next click */
    uint32_t selected;         /* global element + 1, 0 none */
    char sel_id[23], sel_link[256];
    int box_on, box_drag;      /* the section box (scene mm) and its handle held */
    double box_min[3], box_max[3];
    double box_org[3];         /* NUI3: the core's frame of the box (its origin_mm, world mm) */
    char view_name[128];       /* the view shown ("" the 3D view) */
    /* NAVCUBE: the view cube and the navigation (tools.c nav_*, viewcube.c) */
    double north;              /* project north (query north plan_turn_project, radians): the cube's and Home's turn (ADR 0045) */
    int cube_hover[3], cube_hovered; /* the cube's target under the pointer */
    int cube_drag, cube_moved, nav_btn; /* a press held on the cube (1) / on Home (1) or Fit all (2) */
    float cube_x0, cube_y0, cube_lx, cube_ly;
    int nav_flat;              /* the driver's plan look without a plan (pictures: Fit all alone) */
    int orbit_from;            /* the last orbit's pivot: 1 the geometry under the press, 2 the selection's centre, 0 the target */
    double orbit_pivot[3];
    int orbit_has_pivot, orbit_pivot_set, pan_grab;
    double pan_depth;          /* the grabbed point's distance along the view (a pan follows it), 0: the target's */
    double zoom_pivot[3];      /* the wheel's pivot, kept while only the wheel moves the camera (lib.rs zoom_pivot) */
    float zoom_px, zoom_py;
    nv_camera zoom_cam;
    int zoom_kept;
    double zoom_depth;         /* the last geometry pivot's depth along the view (mm): a zoom over nothing uses it */
    int zoom_events, zoom_clamped, zoom_dollies; /* the driver's counts */
    /* NAVCUBE walk mode (G; Esc leaves): first person, W A S D Q E held, drag looks from the eye */
    int walk_on;
    unsigned walk_held;        /* bits: 1 W, 2 S, 4 A, 8 D, 16 Q, 32 E */
    double walk_speed;         /* mm/s (the wheel changes it) */
    double walk_v[3], walk_t;  /* the velocity now (mm/s, a 150 ms ramp), the last tick */
    int walk_suspended;        /* letter shortcuts not run while walking (the driver's count) */
    /* the depth under the pointer, read back from the last 3D frame (app.c probe_*): the point there (scene mm) */
    int probe_ok;              /* 1: probe_p is the point under (probe_x, probe_y); 2: nothing there (the ground) */
    float probe_x, probe_y;
    double probe_p[3];
    nv_camera probe_cam;       /* the camera of the frame the depth came from */
    int probe_pending;         /* a read on its way for (probe_wx, probe_wy) */
    float probe_wx, probe_wy;
    nv_camera last3d_cam;      /* the camera of the last 3D frame recorded (its depth is in the target) */
    float mouse_x, mouse_y;    /* the pointer (logical px), -1 when outside the window */
    int npick_asked;           /* picks asked (app_pick_at), the driver's count */
    double view_lo[3], view_hi[3]; /* the view's clip (scene mm) while a plan or section is shown */
    int view_clip;
    /* the shell */
    int screen_kind;           /* SCR_* */
    int show;                  /* SHOW_VIEW / SHOW_PAGE */
    char page[64];
    int dialog;
    int file_menu;
    int links_panel;
    int ctx_menu;
    float ctx_x, ctx_y;
    char fs_dir[1024];
    char fs_purpose[24];
    Json fs;
    uint8_t fs_sel[5000];
    char fs_name[256];
    int measure_on;
    Json measure;
    char notice[512];
    double notice_t;
    char pending_open[1024];   /* the file to open after the unsaved question */
    char open_err[512];
    /* numbers */
    double frame_ms, ui_ms, gpu_ms;     /* the last frame: 3D record->fence, UI build, whole frame */
    double last3d_ms;
    int last3d_moving;         /* NUI4: the last 3D frame was a moving one */
    uint64_t frames;
    double t_ui_done;          /* the last frame's UI and core work done (before the GPU) */
    double input_t;            /* time of the oldest input not yet answered by a frame (ms), 0 none */
    InQueue in_q;              /* NUI4: that input's wait before its frame (above) */
    double in_split[12];       /* NUI4: the input being answered: start, q_fence, q_acquire, q_sleep, q_other, handler, cpu, acquire, record,
                                * fence_wait, gpu (ms) and its frame's triangles */
    int in_kind;               /* its frame: 0 the UI alone, 1 a 3D still frame, 2 a 3D moving frame */
    double in_worst[12];       /* NUI4: the input whose frame started latest (the report) */
    char in_worst_what[48];
    float start_ms[2048];      /* NUI4: event -> its frame started, the last 2048 inputs (a ring: the report) */
    int nstart;
    char power[96];            /* NUI4: the power source and profile (app_power) at start */
    double refresh_hz;         /* NUI4: the display's refresh rate (0 unknown; offscreen none) */
    uint64_t missed_vbl, presents_moving; /* NUI4: vblanks missed while moving / swapchain images acquired while moving */
    int anim_on;               /* NUI4: a camera animation running (the view cube, Fit, Home) */
    int drew_once;             /* NUI4: a 3D frame recorded since the targets were made (its ids answer a pick) */
    int rec_full;              /* NUI4: the 3D frame being recorded is drawn whole */
    int qpick_ok;              /* NUI4: the last 3D frame done was complete (still, no budget, no tile stood in for, none wanted) */
    nv_camera qpick_cam;       /* its camera */
    int fit_left;              /* NUI4: links left out of the last fit (far from the group holding most of the geometry) */
    double fit_far_mm, fit_t;  /* the largest gap to one of them; when the fit was asked */
    uint32_t fit_far_uid;      /* one of them (uid + 1): "fit it alone" */
    uint32_t fit_only;         /* while set (uid + 1): a fit takes that link alone */
    int nqpick;                /* NUI4: picks answered from the id target (pick_quick) */
    double last_input_t;       /* NUI4: the last input event polled (input_quiet_ms) */
    char input_what[48];
    float ring_move[2048], ring_still[2048], ring_ui[2048];
    int nui;
    int rec_move0, rec_still0, rec_inputs0, ninputs;
    double rec_seconds, rec_slowest;
    int rec_done;
    int nmove, nstill;
    InputTime slow[8];
    int nslow;
    double rec_until;          /* Performance: Record 10 s */
    FILE *rec;
    char rec_path[1024];
    uint64_t peak_rss, rss;
    /* the driver (drive.c) */
    const char *script, *preset, *out_dir;
    Step *steps;
    int nsteps, step_i;
    double script_t0;
    int script_wait;           /* waiting for: 1 complete, 2 a frame */
    FILE *flog, *ilog, *mlog;
    double next_mem;
    int quit_after;            /* --quit-after N frames once complete */
    int fails;
    /* NUI2: the window's sizes as acquired, the session log, SDL's assertions */
    uint32_t swap_w, swap_h;     /* the target acquired this frame (the swapchain's; offscreen: the virtual one) */
    int session_log;             /* native.json session_log (default on in a window) */
    unsigned sdl_asserts;
    char *resize_script;         /* offscreen: "WxH,WxH,..." one every 3 frames, the swapchain a frame after the window */
    int resize_i, resize_wait;
    uint32_t resize_w, resize_h; /* the virtual swapchain's next size (applied a frame after the window's) */
    char notice_path[1200];      /* the last report saved (Performance) */
    /* NUI2: the last frame's time by stage (ms): the app's logic (core, loader results, the walk), the swapchain's
     * wait, the UI's build, the 3D frame's recording (CPU), the UI's recording, the GPU (submit -> fence) */
    double st_logic, st_acquire, st_ui, st_rec3d, st_recui, st_gpu;
    unsigned bench_skip;
    /* NUI2: the tile path (renderer_path=tiles), its options, the tile jobs on their way */
    int use_tiles;
    nv_tiles_opts topts;
    int tile_jobs;
    nv_tileset *model_ts;        /* the open model's pyramid (built by a loader job after the open) */
    int model_tiles;             /* 0 none, 1 building, 2 drawn by tiles, 3 failed (drawn as a part) */
    const void *model_ident;     /* the session's scene the pyramid was asked for */
    double model_off[3];
    char (*model_ids)[22];       /* a view file opened (no mesh answer): its elements' ids for the tiles */
    uint32_t model_elem0, model_nE;
    uint64_t tri_live;           /* the moving budget's triangles for the walker (0: none) */
    uint64_t ramp_budget;        /* NUI3 still_ramp: the next still frame's budget (0: none) */
    int still_ramp;
    double tiles_checked;
    Pend pend;
    int in_flight;               /* frames_in_flight: 2 (the next frame recorded while the GPU draws this one) or 1 */
    double interval_ms;          /* the time between the last two 3D frames done */
    int truth;                   /* --truth: each 3D frame drawn with and without occlusion, the id buffers compared */
    char settings_line[600];     /* the optimisations in force (the report's line, for the summary) */
    int g_kind;                  /* NAVFEEL: the gesture running (feel.c's id), 0 none */
    double sim_hz;               /* NAVFEEL: offscreen --display-hz: a simulated display (0: none) */
    int mailbox;                 /* NAVFEEL: the window presents by mailbox (present_mode; else vsync, FIFO) */
    double t_late;               /* NAVFEEL2: when the frame being built read its input (the late pump) */
    int cube_ring;               /* NAVFEEL2: the cube's drag turns about the vertical (pressed beside the cube, cube_drag_mode press) */
    int truth_missing, truth_ties, truth_small; /* truth_small: of the missing, those with 8 pixels or fewer (edge-on slivers) */           /* the truth test: element ids missing from this frame with occlusion (-1: not tested) */
};

/* core.c */
int core_call(App *a, const char *op, const char *name, const char *body, Buf *out);
int core_query(App *a, const char *name, const char *body, Json *j);
int json_parse(Json *j, const char *text, size_t n);
void json_free(Json *j);
const char *js(const JrVal *v, const char *key);             /* a string member, or "" */
double jnum(const JrVal *v, const char *key, double dflt);
int jb(const JrVal *v, const char *key);
const JrVal *action_row(App *a, const char *name);
int cap_has(App *a, const char *name);
int action_not_yet(App *a, const char *name);
int native_not_yet(const char *what);                         /* a page or dialog the native shell has not built */
void core_refresh(App *a);                                    /* the queries, when the model changed */
void core_poll(App *a);                                       /* links' conversions, the session's tick */
int core_action(App *a, const char *name, const char *body);
const char *T(App *a, const char *key);                       /* the string for `key` (the key itself if none) */
const char *Tf(App *a, char *out, size_t n, const char *key, const char *var, const char *val);
int data_load(App *a);
void core_select(App *a, uint32_t elem1);
void core_select_add(App *a, uint32_t elem1); /* Ctrl-click: added, or removed when it was selected */
void core_visibility(App *a);
int core_key(App *a, SDL_Keycode k, SDL_Keymod mod, int typing);
void json_str(Buf *b, const char *s);                         /* a JSON string literal */
void app_open(App *a, const char *path);                      /* File > Open (asks about unsaved changes) */
void app_new(App *a);
void app_close(App *a);
/* view3d.c */
void scene_reset(App *a);
void scene_tick(App *a);
int scene_complete(App *a);
int scene_box(App *a, double lo[3], double hi[3]);
void scene_origin_move(App *a, const double c[3]); /* WINAPP: the origin to a far group a fit takes */
void anim_shift(const double c[3]);                /* WINAPP: a camera move's start, the origin moved by c */
void scene_ids(App *a);
uint32_t scene_find(App *a, const char *id, size_t n);
void tiles_check(App *a);
int scene_elem(App *a, uint32_t elem, char id[23], char *link, size_t nlink);
/* icons.c */
int icons_build(App *a);
void icon_draw(App *a, ImDrawList *dl, int icon, float x, float y, float size, ImU32 tint);
int icon_for(App *a, const char *action);
/* theme.c */
int theme_apply(App *a);
void theme_set(App *a, int which);
int theme_count(void);
const char *theme_id(int k);
/* shell.c */
void shell_top(App *a);
void shell_status(App *a);
void shell_context_menu(App *a);
int text_button(App *a, const char *id, const char *label, int primary, int on);
void tool_run_action(App *a, const char *action);
/* panels.c */
void panel_navigator(App *a, float x, float y, float w, float h);
void panel_properties(App *a, float x, float y, float w, float h);
void panel_links(App *a);
/* home.c */
void home_screen(App *a);
void dialogs(App *a);
void fs_open(App *a, const char *dir, const char *purpose);
void perf_report(App *a, Buf *b);
void perf_copy(App *a);              /* Performance › Copy (also to a file) */
void perf_save_as(App *a);           /* Performance › Save report… */
void optimisations_apply(App *a);   /* the settings' optimisations into the renderer (at open) */
void optimisations_ui(App *a);      /* the "Optimisations" group (Settings, Performance) */
/* tools.c */
void tool_measure_input(App *a, float mx, float my, int click);
void tool_measure_draw(App *a, ImDrawList *dl);
int tool_box_input(App *a, const char *what, float mx, float my);
void tool_box_draw(App *a, ImDrawList *dl);
void nav_draw(App *a, ImDrawList *dl);                       /* NAVCUBE: the view cube, Home and Fit all (tools.c) */
int nav_press(App *a, float x, float y, int button);         /* a press on them: 1 taken (never reaches the 3D view) */
int nav_motion(App *a, float x, float y);                    /* 1 while a press on them is held */
int nav_release(App *a, float x, float y);
int nav_cube_rect(App *a, float r[4]);                       /* the navigation column (cube, Home, Fit all): x, y, w, h; 0 not shown */
int nav_cube_cell(App *a, const int d[3], float *x, float *y); /* where a target's cell is (its centroid), 0 when not shown */
void nav_look(App *a, double yaw, double pitch);             /* a turn to these angles (anim_ms, smoothstep) */
void nav_home(App *a);
int nav_key(App *a, const char *effect);
void nav_walk(App *a, int on);                               /* walk mode on / off */
void nav_walk_tick(App *a);
void nav_walk_look(App *a, float dx, float dy);             /* a drag in walk mode: look from the eye */                                  /* each frame: the held keys move the eye (dt) */
int nav_walk_key(App *a, SDL_Scancode sc, int down);         /* 1 when walk mode took the key */                     /* NAVCUBE: a navigation key of the key table; 1 handled */
int nav_point_at(App *a, float x, float y, double p[3]);    /* the geometry's point under (x, y) in the last picture (the probe) */
void nav_zoom(App *a, double factor, float x, float y);      /* a zoom about the point under the pointer (no clamp) */
void nav_zoom_step(App *a, double steps, int kind, float x, float y); /* the wheel, a touchpad, a pinch, keys: clamped, rate-limited */
void nav_drag(App *a, float dx, float dy, int pan);          /* an orbit about the pivot under the press, or a pan that keeps it */
void nav_pivot_draw(App *a, ImDrawList *dl);
int nav_selection_box(App *a, double lo[3], double *hi);    /* the selection's box (scene mm), or its centre (hi NULL) */
void nav_fit_selection(App *a);                              /* Rust's "Fit sel.": the camera fitted to the selection */
int nav_state(App *a);                                       /* 0 none, 1 Fit all alone (a plan), 2 the cube */
int nav_letter_at(App *a, int k, float *x, float *y);        /* the compass's N E S W (k 0..3) on screen */
int nav_button_at(App *a, int b, float *x, float *y);        /* Home (0), Fit all (1): its centre */
void view_set(App *a, const char *name);                     /* a view of `query views` (plans, sections, 3D) */
void view_top(App *a);
void view_home(App *a);
/* page_quantities.c */
void page_quantities(App *a, float x, float y, float w, float h);
/* drive.c */
int drive_setup(App *a);
void drive_step(App *a, double now);
void drive_frame(App *a, double now, int drew3d);
void drive_finish(App *a);
void app_shot(App *a, const char *path);
void app_input_done(App *a, double now);
#define INPUT_SPLIT_HEAD "start_ms,q_fence_ms,q_acquire_ms,q_sleep_ms,q_other_ms,handler_ms,cpu_ms,acquire_ms,record_ms,fence_wait_ms,gpu_ms,frame_kind,triangles"
void input_split_row(App *a, char *o, size_t n); /* NUI4: an input's split, INPUT_SPLIT_HEAD's columns */
void slog_present(App *a, double now);           /* NUI4: a swapchain texture acquired (the missed vblanks) */
void app_power(char *o, size_t n);              /* NUI4: "mains" / "battery 62 %", the power profile */
void power_take(App *a);                        /* NUI4: the power state read off the main thread, when there */
void app_finish_frame(App *a);
void app_fence_peek(App *a);                    /* NAVFEEL: the frame in flight's fence looked at (when it passed, to the ms) */
/* slog.c: the local session log */
int slog_open(App *a);
void slog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void slog_sdl_hooks(App *a);
void slog_frame(App *a, double now, int drew3d, double frame_ms);
void slog_input(App *a, const char *what, double app_ms, double ms);
void slog_report(App *a, const char *name);
void slog_close(App *a);
const char *slog_dir(void);
int slog_last(void);
int slog_save_report(App *a, char *path, size_t n);
/* nset.c: the native app's own settings (native.json) */
void nset_load(App *a);
/* NUI3 (desktop.c): the system's file dialogs, drops, the title, the touchpad, the box by numbers, the palette */
void desk_dialog(App *a, const char *purpose);
void desk_tick(App *a);
void desk_drop(App *a, const char *path);
int desk_wheel(App *a, const SDL_MouseWheelEvent *w, float mx, float my);
void desk_pinch(App *a, float scale);
void panel_section_box(App *a);
int desk_box_set(App *a, const double v[6]); /* min x y z, max x y z: metres, the project's frame */
void palette_toggle(App *a);
int palette_shown(void);
void palette_ui(App *a);
const char *nset_get(const char *key);
double nset_num(const char *key, double dflt);
void nset_set(const char *key, const char *json, int run);
void nset_del(const char *key);                          /* NUI4: back to the default */
int nset_user(int i, const char **key, const char **val); /* NUI4: the keys the user set */
void nset_migrate(void);
void settings_differ_log(void); /* NUI4: the session log's line of what the user set */                                 /* NUI4: an older build's file, once (settings_version) */
/* feel.c (NAVFEEL): gestures, the cadence, the eased zoom, inertia, the display's clock, the timeline */
enum { FG_NONE, FG_CUBE, FG_RING, FG_ORBIT, FG_PAN, FG_ZOOM, FG_WALK, FG_ANIM, FG_LOOK, FG_KEYS, FG_BOX, FG_INERTIA, FG_N };
int feel_cadence(void);
int feel_late(void);
double feel_hold_ms(void);
void feel_move(App *a, int kind);                 /* an input moved the camera: its gesture starts or goes on */
int feel_held(App *a);                            /* the gesture holds (a drag held after moving, an eased zoom, inertia, a turn) */
void feel_tick(App *a);                           /* each frame after the input: the eased zoom, inertia, the gesture's end */
int feel_still_due(App *a, double now);           /* the moving state ends now (its still frame) */
int feel_need_frame(App *a, double now);          /* during a gesture: something to draw */
double feel_wake_ms(App *a, double now);
int feel_zoom(App *a, double lf, int kind, float x, float y); /* a zoom step eased (nav_smoothing_ms): 1 taken */
void feel_zoom_flush(App *a);
void feel_cam_taken(App *a);                      /* another move takes the camera: an eased zoom ends first */
int feel_smoothing(void);
void feel_drag_sample(App *a, float dx, float dy, int kind);  /* kind: 1 orbit, 2 pan, 3 the cube */
void feel_release(App *a);
void feel_stop(App *a);
int feel_inertia(void);
void feel_sim_init(App *a, double hz, int images, int mailbox);
double feel_sim_acquire(App *a);
double feel_pace(App *a);
double feel_jit(App *a);                          /* NAVFEEL2 nav_jit: the input read when the GPU's frame is about to end */                         /* mailbox: one frame start a display period */
int feel_mailbox(App *a);                          /* the window presents by mailbox (present_mode) */
void feel_acquired(App *a, double t_before, double t_after);
void feel_pend(App *a, Pend *p, int drew3d, double acq_wait);
void feel_frame_done(App *a, const Pend *p, double t1);
int feel_budget(App *a, const Pend *p, double t1, uint64_t drawn);
void feel_report(App *a, Buf *b);
void feel_close(void);
void feel_gen_add(double t, const SDL_Event *e);
int feel_gen_left(void);
void feel_gen_reset(void);
void feel_gen_pump(App *a, double now, double sdl_base);
void drive_pump(App *a, double now);              /* drive.c: the scheduled events due (no step run) */
double app_sdl_base(void);
/* compare.c */
int compare_main(int argc, char **argv);
/* app.c */
void app_fit(App *a);
void app_rss_split(uint64_t *anon, uint64_t *file); /* NUI4 */
void app_fit_anim(App *a);  /* NUI4: Fit all, Top, Home as a camera move (anim_ms) */
void fit_far_alone(App *a); /* NUI4: the link left out of the last fit, fitted alone */
void view_top_anim(App *a);
void view_home_anim(App *a);
void anim_tick(App *a);     /* each frame: the camera's move, when one runs */
double app_now(void);
uint64_t app_rss(uint64_t *peak);
void app_pick_at(App *a, float x, float y);
static inline ImVec2 V2(float x, float y) { ImVec2 v = {x, y}; return v; }
static inline ImVec4 col4(ImU32 c) { ImVec4 v = {(c & 255) / 255.f, ((c >> 8) & 255) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 24) & 255) / 255.f}; return v; }
static inline ImVec4 V4(float x, float y, float z, float w) { ImVec4 v = {x, y, z, w}; return v; }
#endif
