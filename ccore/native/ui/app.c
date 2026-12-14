/* bimble, the native Linux app (ticket NUI1, ADR 0084). One process: the C session (cc_call
 * in-process, no HTTP), the native renderer (../render.h) with its loader threads (../loader.h), and a
 * Dear ImGui shell (cimgui, C) drawn in the SAME command buffer: the 3D frame into its target, then the
 * UI's render pass over the window's picture, the 3D target drawn by the UI as an image.
 *
 *   bimble [--en|--fr] [--dark] [file.bimble|file.ifc|file.bimbleview|file.json]
 *   bimble --offscreen [--size WxH] [--scale k] [--script file | --preset orbit-zoom] [--out dir]
 *          [--shot file.png] [--quit-after n] [file]
 *   options: --edges lines|screen|none, --no-hlod, --loaders n, --config-dir dir, --link-folder dir
 *
 * The window: left drag orbits, right or middle drag pans, the wheel zooms about the cursor, a click
 * picks (Properties, the core's selection), the keys of the key table (data/keys.json). No file: the
 * Home screen (recent files, New, Open). */
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ui.h"
#include "backend.h"
#include "calls.h"
#include "fs.h"
#include "host.h"
#include "links.h"
#include "settings_file.h"
#include "tiles.h"
#ifdef __APPLE__
#include "mac.h"
#endif
#ifdef _WIN32
#include "win.h" /* WINAPP (ADR 0089) */
#endif

#ifdef __APPLE__
#define NV_KMOD_ADD (SDL_KMOD_CTRL | SDL_KMOD_GUI) /* MACAPP: Cmd-click adds to the selection, as Ctrl-click */
#else
#define NV_KMOD_ADD SDL_KMOD_CTRL
#endif
#define BIMBLE_SDL_MIN_MAJOR 3
#define BIMBLE_SDL_MIN_MINOR 4 /* the GPU API (3.2) and SDL_SavePNG (3.4) */

double app_now(void) { return nv_now_ms(); }
static double sdl_base; /* app_now() - SDL ticks: an event's own time on our clock */
double app_sdl_base(void) { return sdl_base; }

/* NUI4: the main thread's blocked intervals (a fence, the swapchain, asleep waiting for events), the last 32: an input's wait
 * before its frame is split by them (InQueue) */
enum { BLK_FENCE, BLK_ACQUIRE, BLK_SLEEP };
static struct { double t0, t1; int kind; } blk[32];
static unsigned nblk;
static void blk_add(int kind, double t0, double t1) {
    if (t1 - t0 < 0.05) return;
    blk[nblk % 32].t0 = t0, blk[nblk % 32].t1 = t1, blk[nblk % 32].kind = kind, nblk++;
}
static double blk_overlap(int kind, double a, double b) {
    double s = 0;
    for (unsigned i = 0; i < 32 && i < nblk; i++)
        if (blk[i].kind == kind) {
            double lo = blk[i].t0 > a ? blk[i].t0 : a, hi = blk[i].t1 < b ? blk[i].t1 : b;
            if (hi > lo) s += hi - lo;
        }
    return s;
}
/* a fence waited for by the main thread, the wait logged as blocked */
static void wait_fence(App *a, SDL_GPUFence *f) {
    double t = app_now();
    SDL_WaitForGPUFences(a->dev, true, &f, 1);
    blk_add(BLK_FENCE, t, app_now());
}

uint64_t app_rss(uint64_t *peak) {
#ifdef __APPLE__
    return mac_rss(peak); /* MACAPP: no /proc on macOS */
#endif
#ifdef _WIN32
    return win_rss(peak); /* WINAPP: the working set */
#endif
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    uint64_t rss = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long long v;
        if (sscanf(line, "VmRSS: %llu kB", &v) == 1) rss = v << 10;
        if (peak && sscanf(line, "VmHWM: %llu kB", &v) == 1) *peak = v << 10;
    }
    fclose(f);
    return rss;
}

/* NUI4: the resident memory split: anonymous (the heap: what grows) and file-backed (the link caches read in place: the
 * system's page cache, given back under pressure). 0 when unknown (macOS). */
void app_rss_split(uint64_t *anon, uint64_t *file) {
    *anon = *file = 0;
#ifdef __linux__
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        unsigned long long v;
        if (sscanf(line, "RssAnon: %llu kB", &v) == 1) *anon = v << 10;
        if (sscanf(line, "RssFile: %llu kB", &v) == 1) *file = v << 10;
    }
    fclose(f);
#endif
}

void app_fit(App *a) {
    double lo[3], hi[3];
    if (!scene_box(a, lo, hi)) return;
    { /* WINAPP: a group far from the scene origin (links alone): the origin goes there first (f32 near it, view3d.c) */
        double c[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
        if (a->origin_links && a->have_origin && !a->model_part && !a->model_ts && (fabs(c[0]) > 1e6 || fabs(c[1]) > 1e6 || fabs(c[2]) > 1e6)) {
            for (int k = 0; k < 3; k++) c[k] = floor(c[k] + 0.5), lo[k] -= c[k], hi[k] -= c[k];
            scene_origin_move(a, c);
            anim_shift(c);
        }
    }
    a->fit_t = app_now(); /* NUI4: a link left out is said in the status line */
    if (a->fit_left) slog("fit: %d link%s far away not in the fit (%.0f km)", a->fit_left, a->fit_left > 1 ? "s" : "", a->fit_far_mm / 1e6);
    int ortho = a->cam.ortho;
    double yaw = a->cam.yaw, pitch = a->cam.pitch;
    nv_cam_fit_box(&a->cam, lo, hi);
    a->cam.ortho = ortho, a->cam.yaw = yaw, a->cam.pitch = pitch;
    a->dirty = 1;
}

/* NUI4 pick_quick: the id target answers a pick only when it holds what a full frame drawn now would: the last 3D frame is
 * done (none on the GPU), was a complete still frame (no moving budget, no tile stood in for by an ancestor, none wanted),
 * drawn at this camera and size, and nothing changed since (no 3D frame asked: hide, isolate, the section box, a colour) */
static int quick_pick_ok(App *a) {
    return nset_num("pick_quick", 1) != 0 && a->drew_once && a->qpick_ok && !a->dirty && !a->moving && !a->anim_on && !a->truth &&
           !(a->pend.f && a->pend.drew3d) && !memcmp(&a->qpick_cam, &a->cam, sizeof a->cam);
}

void app_pick_at(App *a, float x, float y) {
    a->pick_pending = 1, a->npick_asked++;
    a->pick_x = (int)((x - a->vx) / a->vw * a->vpw), a->pick_y = (int)((y - a->vy) / a->vh * a->vph);
    /* NUI4: no 3D frame drawn again for it: the id target of the last frame answers (pick_quick, on) */
    if (!quick_pick_ok(a)) a->dirty = 1;
}

static void input_start(App *a, const SDL_Event *ev, const char *what) {
    if (a->input_t) return;
    double t = ev->common.timestamp ? sdl_base + ev->common.timestamp / 1e6 : app_now();
    double now = app_now();
    a->input_t = t > now || t < now - 1000 ? now : t;
    a->last_input_t = now;
    snprintf(a->input_what, sizeof a->input_what, "%s", what);
    InQueue *q = &a->in_q; /* NUI4: where the main thread was between the event and now */
    memset(q, 0, sizeof *q);
    q->t_poll = now;
    q->q_fence = blk_overlap(BLK_FENCE, a->input_t, now), q->q_acquire = blk_overlap(BLK_ACQUIRE, a->input_t, now), q->q_sleep = blk_overlap(BLK_SLEEP, a->input_t, now);
}

/* ---- the 3D view's input ---- */
static int in_view(App *a, float x, float y) { return x >= a->vx && y >= a->vy && x < a->vx + a->vw && y < a->vy + a->vh; }

static void view_input(App *a, const SDL_Event *ev, int ui_wants_mouse) {
    if (a->screen_kind != SCR_MAIN || a->show != SHOW_VIEW) {
        if (ev->type == SDL_EVENT_KEY_DOWN && !ev->key.repeat) input_start(a, ev, SDL_GetKeyName(ev->key.key)), core_key(a, ev->key.key, ev->key.mod, igGetIO_Nil()->WantTextInput), a->dirty = 1;
        return;
    }
    switch (ev->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        float x = ev->button.x, y = ev->button.y;
        if (getenv("BIMBLE_DEBUG_TOOLS")) fprintf(stderr, "press at %.0f %.0f: ui %d, in view %d, box %d, measure %d\n", x, y, ui_wants_mouse, in_view(a, x, y), a->box_on, a->measure_on);
        if (ui_wants_mouse || !in_view(a, x, y)) break;
        a->ctx_menu = 0;
        feel_stop(a), feel_zoom_flush(a); /* NAVFEEL: a press stops a throw and ends an eased zoom (at its exact end) */
        /* NAVCUBE: the view cube, Home and Fit all take their presses (the lab's own canvas over the view: no pick, no orbit) */
        if (nav_press(a, x, y, ev->button.button)) { input_start(a, ev, "view cube"); break; }
        if (a->box_on && ev->button.button == SDL_BUTTON_LEFT && !a->measure_on && tool_box_input(a, "box_press", x, y)) {
            a->box_drag = 1; /* a handle of the section box is held: no orbit */
            slog("section box: a handle held at (%.0f, %.0f) px in the view", x - a->vx, y - a->vy);
            input_start(a, ev, "box handle");
            break;
        }
        /* NAVCUBE (lib.rs handle_view_input, glviewport.ts): a double-click fits all (a plan: the plan's box), except while
         * measuring; the second press starts no drag (its release picks nothing) */
        if (ev->button.button == SDL_BUTTON_LEFT && ev->button.clicks >= 2 && !a->measure_on) {
            input_start(a, ev, "double-click");
            app_fit_anim(a);
            break;
        }
        a->drag = ev->button.button == SDL_BUTTON_LEFT ? 1 : ev->button.button == SDL_BUTTON_RIGHT ? 3 : 2;
        /* NAVCUBE: Shift + left drag pans, as the lab's and the Rust viewer's (a Shift-click still picks) */
        a->drag_pan = a->drag != 1 || (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        a->lx = a->dx0 = x, a->ly = a->dy0 = y, a->drag_moved = 0;
        a->orbit_pivot_set = 0, a->pan_grab = 0;
        input_start(a, ev, "press");
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int cube_moved = a->cube_drag && a->cube_moved;
        if (nav_release(a, ev->button.x, ev->button.y)) {
            input_start(a, ev, "view cube");
            if (cube_moved) feel_release(a), a->last_move = a->moving ? app_now() : a->last_move; /* NAVFEEL: the hold counts from the release */
            break;
        }
        if (a->box_drag) {
            tool_box_input(a, "box_release", ev->button.x, ev->button.y);
            a->box_drag = 0, a->vis_dirty = 1;
            slog("section box: released, min (%.0f, %.0f, %.0f) max (%.0f, %.0f, %.0f) mm", a->box_min[0], a->box_min[1], a->box_min[2], a->box_max[0], a->box_max[1], a->box_max[2]);
            break;
        }
        if (a->drag == 1 && !a->drag_moved) {
            input_start(a, ev, a->measure_on ? "measure click" : "pick");
            if (a->measure_on) tool_measure_input(a, ev->button.x, ev->button.y, 1);
            else app_pick_at(a, ev->button.x, ev->button.y), a->pick_add = (SDL_GetModState() & NV_KMOD_ADD) != 0 || a->drive_ctrl, a->drive_ctrl = 0;
            if (a->measure_on) a->dirty = 1; /* NUI4: a pick decides itself (app_pick_at: the id target may answer it) */
        } else if (a->drag == 3 && !a->drag_moved) { /* a right click: the context menu (the element under it picked first) */
            input_start(a, ev, "context menu");
            app_pick_at(a, ev->button.x, ev->button.y);
            a->ctx_menu = 1, a->ctx_x = ev->button.x, a->ctx_y = ev->button.y;
        }
        if (a->drag && a->drag_moved) {
            a->dirty = 1; /* the pivot's marker goes */
            if (!a->walk_on) feel_release(a); /* NAVFEEL: inertia (nav_inertia_ms, off by default) */
            if (a->moving) a->last_move = app_now(); /* NAVFEEL: the gesture ends at the release + nav_hold_ms */
        }
        a->drag = 0;
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        a->mouse_x = ev->motion.x, a->mouse_y = ev->motion.y;
        if (nav_motion(a, ev->motion.x, ev->motion.y)) {
            input_start(a, ev, "view cube drag");
            if (a->cube_drag && a->cube_moved) feel_move(a, FG_CUBE);
            break;
        }
        if (a->box_drag) {
            input_start(a, ev, "box drag");
            tool_box_input(a, "box_move", ev->motion.x, ev->motion.y);
            a->moving = 1, a->last_move = app_now(), feel_move(a, FG_BOX);
            break;
        }
        if (!a->drag) {
            if (a->measure_on && in_view(a, ev->motion.x, ev->motion.y) && !ui_wants_mouse) {
                input_start(a, ev, "measure move");
                tool_measure_input(a, ev->motion.x, ev->motion.y, 0);
                a->dirty = 1;
            }
            break;
        }
        /* NAVCUBE: a press that moves more than 4 px is a drag (the lab's CLICK_PX) */
        if (hypotf(ev->motion.x - a->dx0, ev->motion.y - a->dy0) > 4 * (a->scale > 0 ? a->scale : 1)) a->drag_moved = 1;
        if (!a->drag_moved) break;
        input_start(a, ev, a->drag == 1 && !a->drag_pan ? (a->walk_on ? "walk look" : "orbit") : "pan");
        if (a->walk_on && a->drag == 1 && !a->drag_pan && !a->view_name[0]) { /* NAVCUBE: walk mode looks from the eye */
            nav_walk_look(a, ev->motion.x - a->lx, ev->motion.y - a->ly);
            a->lx = ev->motion.x, a->ly = ev->motion.y;
            feel_move(a, FG_LOOK);
            break;
        }
        /* a plan or a section has no orbit: any drag pans (ADR 0021); an orthographic 3D view orbits, as the lab's */
        nav_drag(a, ev->motion.x - a->lx, ev->motion.y - a->ly, a->drag_pan || a->view_name[0]);
        feel_drag_sample(a, ev->motion.x - a->lx, ev->motion.y - a->ly, a->drag_pan || a->view_name[0] ? 2 : 1);
        feel_move(a, a->drag_pan || a->view_name[0] ? FG_PAN : FG_ORBIT);
        a->lx = ev->motion.x, a->ly = ev->motion.y;
        a->moving = 1, a->last_move = app_now(), a->dirty = 1;
        break;
    case SDL_EVENT_MOUSE_WHEEL: { /* NUI3: a mouse's wheel and Ctrl + wheel zoom, a touchpad's two fingers pan (desktop.c) */
        float mx = ev->wheel.mouse_x, my = ev->wheel.mouse_y;
        if (ui_wants_mouse || !in_view(a, mx, my)) break;
        input_start(a, ev, "wheel");
        feel_stop(a);
        desk_wheel(a, &ev->wheel, mx, my);
        a->moving = 1, a->last_move = app_now(), a->dirty = 1, feel_move(a, FG_ZOOM);
        break;
    }
    case SDL_EVENT_PINCH_UPDATE: /* NUI3: a touchpad's pinch zooms */
        if (ui_wants_mouse) break;
        input_start(a, ev, "pinch");
        feel_stop(a);
        desk_pinch(a, ev->pinch.scale);
        a->moving = 1, a->last_move = app_now(), a->dirty = 1, feel_move(a, FG_ZOOM);
        break;
    case SDL_EVENT_DROP_FILE: /* NUI3: a file or folder dropped on the window */
        desk_drop(a, ev->drop.data);
        break;
    case SDL_EVENT_KEY_UP:
        if (nav_walk_key(a, ev->key.scancode, 0)) a->dirty = 1; /* NAVCUBE: a walk key let go */
        break;
    case SDL_EVENT_KEY_DOWN: /* the key table, data/keys.json (keys.ts KEYS) */
        if (a->walk_on && !igGetIO_Nil()->WantTextInput) { /* NAVCUBE: walk mode takes W A S D Q E, G and Esc; the other letters are
                                                             * suspended (Ctrl keys still work) */
            if (!ev->key.repeat && nav_walk_key(a, ev->key.scancode, 1)) { input_start(a, ev, "walk key"); a->dirty = 1; break; }
            if (ev->key.repeat) break;
            if (!(ev->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && ev->key.key >= 'a' && ev->key.key <= 'z') { a->walk_suspended++; break; }
        }
        if (!ev->key.repeat) {
            char kw[48];
            snprintf(kw, sizeof kw, "key %s%s", (ev->key.mod & SDL_KMOD_CTRL) ? "Ctrl " : "", SDL_GetKeyName(ev->key.key)); /* which key (the session log's slow inputs) */
            input_start(a, ev, kw);
            core_key(a, ev->key.key, ev->key.mod, igGetIO_Nil()->WantTextInput);
        }
        a->dirty = 1;
        break;
    default: break;
    }
}

/* NUI3: the UI's clipboard calls logged (desktop.c's neighbours; the Copy report logs its own) */
static void (*clip_set0)(ImGuiContext *, const char *);
static const char *(*clip_get0)(ImGuiContext *);
static void clip_set(ImGuiContext *c, const char *t) {
    SDL_ClearError();
    if (clip_set0) clip_set0(c, t);
    const char *e = SDL_GetError();
    slog("clipboard: write of %zu bytes%s%s", t ? strlen(t) : 0, e && *e ? ": " : " ok", e && *e ? e : "");
}
static const char *clip_get(ImGuiContext *c) {
    SDL_ClearError();
    const char *t = clip_get0 ? clip_get0(c) : NULL;
    const char *e = SDL_GetError();
    slog("clipboard: read %zu bytes%s%s", t ? strlen(t) : 0, e && *e ? ": " : "", e && *e ? e : "");
    return t;
}

/* ---- the open, on a thread of its own (an IFC read for display takes seconds): the UI shows its
 * progress and makes no call meanwhile ---- */
typedef struct {
    App *a;
    char path[1024];
    atomic_int done;
    int rc;
    char err[512];
} Opener;
static Opener opener;
static pthread_t opener_th;
static int opener_on;

static void *open_run(void *arg) {
    Opener *o = arg;
    App *a = o->a;
    Buf out, body;
    buf_init(&out), buf_init(&body);
    nv_ses_wr(a->loader);
    if (!strcmp(o->path, ":new")) o->rc = cc_call(a->ses, "action", "new", "{\"discard\":true}", 16, &out);
    else {
        buf_puts(&body, "{\"discard\":true,\"path\":"), json_str(&body, o->path), buf_puts(&body, "}");
        o->rc = cc_call(a->ses, "action", "open", body.p, body.len, &out);
    }
    nv_ses_unwr(a->loader);
    if (o->rc != CC_OK) snprintf(o->err, sizeof o->err, "%.*s", (int)(out.len < 500 ? out.len : 500), out.p ? out.p : "");
    buf_free(&out), buf_free(&body);
    atomic_store_explicit(&o->done, 1, memory_order_release);
    return NULL;
}

static void opening_tick(App *a) {
    if (!opener_on) {
        scene_reset(a);
        slog("opening %s", a->model_path);
        memset(&opener, 0, sizeof opener);
        opener.a = a;
        snprintf(opener.path, sizeof opener.path, "%s", a->model_path);
        if (pthread_create(&opener_th, NULL, open_run, &opener) == 0) opener_on = 1;
        else open_run(&opener), opener_on = 1;
        return;
    }
    if (!atomic_load_explicit(&opener.done, memory_order_acquire)) return;
    pthread_join(opener_th, NULL);
    opener_on = 0;
    if (opener.rc != CC_OK) {
        snprintf(a->open_err, sizeof a->open_err, "%s: %s", a->model_path, opener.err);
        fprintf(stderr, "bimble: %s\n", a->open_err);
        slog("open failed after %.0f ms: %s", app_now() - a->t_open, a->open_err);
        a->screen_kind = SCR_HOME;
        core_query(a, "recent_files", NULL, &a->recent);
        a->fails++;
        return;
    }
    a->screen_kind = SCR_MAIN;
    a->show = SHOW_VIEW;
    a->core_rev++;
    slog("opened %s in %.0f ms", a->model_path, app_now() - a->t_open);
    if (core_query(a, "settings", NULL, &a->settings) == 0) optimisations_apply(a); /* the same keys as the lab's */
    {
        Buf sb;
        buf_init(&sb);
        if (core_call(a, "query", "settings", "", &sb) == CC_OK) slog("settings in force: %.*s", (int)(sb.len < 1500 ? sb.len : 1500), sb.p ? sb.p : "");
        settings_differ_log(); /* NUI4 */
        buf_free(&sb);
    }
    a->view_name[0] = 0, a->cam.ortho = 0, a->view_clip = 0;
    a->cam.yaw = -55 * NV_PI / 180, a->cam.pitch = 28 * NV_PI / 180;
    json_free(&a->measure), json_free(&a->sel_el);
    a->dirty = 1;
}

/* ---- the window's picture at the size acquired this frame (w x h pixels): the composed picture made again when it
 * changes; the logical size the window's (offscreen: the pixels). 0 ok. ---- */
static int app_target(App *a, uint32_t w, uint32_t h) {
    int lw = (int)w, lh = (int)h;
    if (!a->offscreen) {
        SDL_GetWindowSize(a->win, &lw, &lh);
        if (lw < 1 || lh < 1) lw = (int)w, lh = (int)h;
    }
    if (a->screen && w == a->pw && h == a->ph && (uint32_t)lw == a->lw && (uint32_t)lh == a->lh) return 0;
    int pw = 0, ph = 0;
    if (!a->offscreen) SDL_GetWindowSizeInPixels(a->win, &pw, &ph);
    slog("sizes: swapchain %ux%u px, window %dx%d (logical), SDL's pixels %dx%d, display scale %.2f, pixel density %.2f", w, h, lw, lh, pw, ph,
         a->offscreen ? 1.0 : (double)SDL_GetWindowDisplayScale(a->win), a->offscreen ? 1.0 : (double)SDL_GetWindowPixelDensity(a->win));
    if (!a->screen || w != a->pw || h != a->ph) {
        if (a->screen) SDL_WaitForGPUIdle(a->dev), SDL_ReleaseGPUTexture(a->dev, a->screen), a->screen = NULL;
        SDL_GPUTextureCreateInfo ci = {.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                                       .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = w, .height = h,
                                       .layer_count_or_depth = 1, .num_levels = 1};
        a->screen = SDL_CreateGPUTexture(a->dev, &ci);
        if (!a->screen) { fprintf(stderr, "bimble: no picture of %ux%u: %s\n", w, h, SDL_GetError()); slog("no picture of %ux%u: %s", w, h, SDL_GetError()); return -1; }
    }
    a->pw = w, a->ph = h, a->lw = (uint32_t)lw, a->lh = (uint32_t)lh;
    a->dirty = 1;
    return 0;
}

/* offscreen --resize-script: the next size, the window now and the target a frame later (a compositor's order) */
static void app_resize_step(App *a) {
    const char *p = a->resize_script;
    for (int i = 0; i < a->resize_i && p; i++) p = strchr(p, ','), p = p ? p + 1 : NULL;
    unsigned w, h;
    if (!p || sscanf(p, "%ux%u", &w, &h) != 2 || w < 1 || h < 1 || w > 8192 || h > 8192) return;
    a->resize_i++;
    SDL_SetWindowSize(a->win, (int)w, (int)h);
    a->resize_w = w, a->resize_h = h, a->resize_wait = 2;
}

static void frame_done(App *a, Pend *p, double t1);

/* NUI4: the power state read off the main thread, taken by the frame when it is there */
static char power_buf[96];
static atomic_int power_ready;
static void *power_run(void *arg) {
    (void)arg;
    app_power(power_buf, sizeof power_buf);
    atomic_store_explicit(&power_ready, 1, memory_order_release);
    return NULL;
}
static void power_start(App *a) {
    snprintf(a->power, sizeof a->power, "unknown (being read)");
    pthread_t th;
    if (pthread_create(&th, NULL, power_run, NULL) == 0) pthread_detach(th);
    else power_run(NULL);
}
void power_take(App *a) {
    if (atomic_load_explicit(&power_ready, memory_order_acquire) != 1) return;
    atomic_store_explicit(&power_ready, 2, memory_order_relaxed);
    snprintf(a->power, sizeof a->power, "%s", power_buf);
    slog("power: %s (compare runs in one power state only)", a->power);
}

/* ---- NUI2's truth test: the frame's id target drawn without occlusion (0) and with it (1), read back; an element in the
 * first and not in the second is missing (occlusion dropped something visible) ---- */
static SDL_GPUTransferBuffer *truth_tb[2], *truth_db[2]; /* ids, depths */
static uint32_t truth_cap;
static void truth_grab(App *a, SDL_GPUCommandBuffer *cmd, int which) {
    uint32_t w = a->vpw, h = a->vph, need = w * h * 4;
    if (!need) return;
    if (truth_cap < need) {
        for (int k = 0; k < 2; k++) {
            if (truth_tb[k]) SDL_ReleaseGPUTransferBuffer(a->dev, truth_tb[k]);
            if (truth_db[k]) SDL_ReleaseGPUTransferBuffer(a->dev, truth_db[k]);
            SDL_GPUTransferBufferCreateInfo tci = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = need};
            truth_tb[k] = SDL_CreateGPUTransferBuffer(a->dev, &tci);
            truth_db[k] = SDL_CreateGPUTransferBuffer(a->dev, &tci);
        }
        truth_cap = need;
    }
    if (!truth_tb[which]) return;
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src = {.texture = nv_render_ids(a->r), .w = w, .h = h, .d = 1};
    SDL_GPUTextureTransferInfo dst = {.transfer_buffer = truth_tb[which]};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    if (truth_db[which]) {
        SDL_GPUTextureRegion ds = {.texture = nv_render_depth(a->r), .w = w, .h = h, .d = 1};
        SDL_GPUTextureTransferInfo dd = {.transfer_buffer = truth_db[which]};
        SDL_DownloadFromGPUTexture(cp, &ds, &dd);
    }
    SDL_EndGPUCopyPass(cp);
}
/* NUI3, the first correct picture after a jump (driver: ids_ref, tiles_reset, wait_correct): the elements a complete frame
 * shows kept (mode 1); then (mode 2) each frame's ids read back until every one of them is shown again */
static void correct_check(App *a, double t1) {
    uint32_t n = a->vpw * a->vph, ne = a->next_elem + 1;
    if (!truth_tb[0] || !n) return;
    const uint32_t *x = SDL_MapGPUTransferBuffer(a->dev, truth_tb[0], false);
    if (!x) return;
    if (a->correct_cap < ne) {
        uint8_t *r2 = realloc(a->correct_ref, ne);
        if (!r2) { SDL_UnmapGPUTransferBuffer(a->dev, truth_tb[0]); return; }
        memset(r2 + a->correct_cap, 0, ne - a->correct_cap), a->correct_ref = r2, a->correct_cap = ne;
    }
    if (a->correct_mode == 1) {
        memset(a->correct_ref, 0, a->correct_cap), a->correct_nref = 0;
        for (uint32_t i = 0; i < n; i++)
            if (x[i] > NV_ELEM0 && x[i] < ne && !a->correct_ref[x[i]]) a->correct_ref[x[i]] = 1, a->correct_nref++;
        a->correct_mode = 0;
        fprintf(stderr, "drive: correct: %u elements shown kept\n", a->correct_nref);
    } else {
        uint8_t *seen = calloc(ne, 1);
        uint32_t got = 0;
        for (uint32_t i = 0; seen && i < n; i++)
            if (x[i] > NV_ELEM0 && x[i] < ne && a->correct_ref[x[i]] == 1 && !seen[x[i]]) seen[x[i]] = 1, got++;
        free(seen);
        static const double STEP[4] = {0.9, 0.99, 0.999, 1.0};
        while (a->correct_step < 4 && got >= STEP[a->correct_step] * a->correct_nref) {
            fprintf(stderr, "drive: correct: %.1f %% of the complete picture's elements shown %.0f ms after the reset (%u of %u)\n", STEP[a->correct_step] * 100,
                    t1 - a->correct_t0, got, a->correct_nref);
            a->correct_step++;
        }
        if (got >= a->correct_nref) a->correct_ms = t1 - a->correct_t0, a->correct_mode = 0;
    }
    SDL_UnmapGPUTransferBuffer(a->dev, truth_tb[0]);
}
/* An element in the reference only is MISSING when one of its pixels shows something farther with occlusion (its surface
 * was not drawn there). Otherwise another element at the same depth won the pixel (coplanar faces: the order of the
 * draws, pass 1 or 2, decides): a tie, counted apart (truth_ties), not a loss. */
static int truth_compare(App *a) {
    uint32_t n = a->vpw * a->vph, ne = a->next_elem + 1;
    if (!truth_tb[0] || !truth_tb[1] || !n) return -1;
    const uint32_t *x = SDL_MapGPUTransferBuffer(a->dev, truth_tb[0], false), *y = SDL_MapGPUTransferBuffer(a->dev, truth_tb[1], false);
    const float *dx = truth_db[0] ? SDL_MapGPUTransferBuffer(a->dev, truth_db[0], false) : NULL, *dy = truth_db[1] ? SDL_MapGPUTransferBuffer(a->dev, truth_db[1], false) : NULL;
    uint8_t *seen = calloc(ne, 1);
    uint16_t *px = calloc(ne, 2); /* the reference's pixels an element (to 65535) */
    int missing = -1, ties = 0, small = 0;
    if (x && y && seen && px) {
        for (uint32_t i = 0; i < n; i++) if (x[i] > NV_ELEM0 && x[i] < ne) seen[x[i]] |= 1, px[x[i]] += px[x[i]] < 65535;
        for (uint32_t i = 0; i < n; i++) if (y[i] > NV_ELEM0 && y[i] < ne) seen[y[i]] |= 2;
        for (uint32_t i = 0; dx && dy && i < n; i++)
            if (x[i] > NV_ELEM0 && x[i] < ne && seen[x[i]] == 1 && dy[i] < dx[i] * (1 - 1e-5f)) seen[x[i]] |= 4;
        missing = 0;
        for (uint32_t e = 0; e < ne; e++) {
            if ((seen[e] & 3) != 1) continue;
            if (seen[e] & 4 || !(dx && dy)) missing++, small += px[e] <= 8;
            else ties++;
        }
        if (missing) {
            static int said;
            uint32_t first = 0;
            for (uint32_t e = 0; e < ne && !first; e++) if ((seen[e] & 7) == 5) first = e;
            if (said++ < 10) {
                char id[23] = "", link[256] = "";
                if (first) scene_elem(a, first - 1, id, link, sizeof link), nv_tiles_debug_elem(a->r, first - 1);
                fprintf(stderr, "bimble: truth: %d elements missing with occlusion at frame %llu (first: %s)\n", missing, (unsigned long long)a->frames, id);
                for (uint32_t i = 0, c = 0; dx && dy && i < n && c < 3; i++)
                    if (x[i] == first) fprintf(stderr, "truth px (%u, %u): reference %u depth %g, with occlusion %u depth %g\n", i % a->vpw, i / a->vpw, x[i], dx[i], y[i], dy[i]), c++;
            }
        }
    }
    if (x) SDL_UnmapGPUTransferBuffer(a->dev, truth_tb[0]);
    if (y) SDL_UnmapGPUTransferBuffer(a->dev, truth_tb[1]);
    if (dx) SDL_UnmapGPUTransferBuffer(a->dev, truth_db[0]);
    if (dy) SDL_UnmapGPUTransferBuffer(a->dev, truth_db[1]);
    free(seen), free(px);
    a->truth_ties = ties, a->truth_small = small;
    return missing;
}

/* ---- one frame: the 3D (when dirty), then the UI over the whole window, one command buffer ---- */
/* ---- NAVCUBE: the depth under the pointer (the navigation's pivots: nav_zoom, nav_drag): one pixel of the last 3D frame's
 * depth target read back in the frame being recorded (a copy, no draw), its answer at that frame's fence; the point it gives
 * is computed with the camera that frame was drawn with. A press asks for the press's pixel; else the pointer's, again after
 * a 3D frame. One read on its way at a time. Direct3D 12 copies a depth texture whole only (CopyTextureRegion): there the
 * whole target is read, and only at a press. ---- */
static SDL_GPUTransferBuffer *probe_tb;
static uint32_t probe_cap;
static SDL_GPUDevice *probe_dev;
static struct { float x, y; uint32_t px, py, w, h, whole; nv_camera cam; float vx, vy, vw, vh; } probe_rec;
static uint64_t n3d, probe_n3d; /* 3D frames recorded; the one the last probe read */
static int probe_record(App *a, SDL_GPUCommandBuffer *cmd, int drew3d) {
    if (drew3d) a->last3d_cam = a->cam, n3d++;
    if (!a->r || !a->drew_once || a->show != SHOW_VIEW || a->screen_kind != SCR_MAIN || a->probe_pending || !a->vpw || !a->vph) return 0;
    float tx = a->drag ? a->dx0 : a->mouse_x, ty = a->drag ? a->dy0 : a->mouse_y;
    if (!in_view(a, tx, ty)) return 0;
    int want = a->drag ? (a->drag == 1 && !a->drag_pan ? !a->orbit_pivot_set : !a->pan_grab) : !a->cube_drag && !a->nav_btn;
    if (!want || (a->probe_ok && tx == a->probe_x && ty == a->probe_y && probe_n3d == n3d)) return 0;
#ifdef _WIN32
    int whole = 1;
    if (!a->drag) return 0;
#else
    int whole = 0;
#endif
    uint32_t need = whole ? a->vpw * a->vph * 4 : 4;
    if (probe_tb && (probe_cap < need || probe_dev != a->dev)) SDL_ReleaseGPUTransferBuffer(probe_dev, probe_tb), probe_tb = NULL;
    if (!probe_tb) {
        SDL_GPUTransferBufferCreateInfo tci = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = need};
        probe_tb = SDL_CreateGPUTransferBuffer(a->dev, &tci), probe_cap = need, probe_dev = a->dev;
        if (!probe_tb) return 0;
    }
    float fx = (tx - a->vx) / a->vw * (float)a->vpw, fy = (ty - a->vy) / a->vh * (float)a->vph;
    uint32_t px = fx < 0 ? 0 : (uint32_t)fx >= a->vpw ? a->vpw - 1 : (uint32_t)fx, py = fy < 0 ? 0 : (uint32_t)fy >= a->vph ? a->vph - 1 : (uint32_t)fy;
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src = {.texture = nv_render_depth(a->r), .x = whole ? 0 : px, .y = whole ? 0 : py, .w = whole ? a->vpw : 1, .h = whole ? a->vph : 1, .d = 1};
    SDL_GPUTextureTransferInfo dst = {.transfer_buffer = probe_tb};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    probe_rec.x = tx, probe_rec.y = ty, probe_rec.px = px, probe_rec.py = py, probe_rec.w = a->vpw, probe_rec.h = a->vph, probe_rec.whole = (uint32_t)whole;
    probe_rec.cam = a->last3d_cam, probe_rec.vx = a->vx, probe_rec.vy = a->vy, probe_rec.vw = a->vw, probe_rec.vh = a->vh;
    a->probe_pending = 1, a->probe_wx = tx, a->probe_wy = ty, probe_n3d = n3d;
    return 1;
}
static void probe_read(App *a) {
    a->probe_pending = 0;
    if (!probe_tb) return;
    const float *m = SDL_MapGPUTransferBuffer(a->dev, probe_tb, false);
    if (!m) return;
    float depth = probe_rec.whole ? m[probe_rec.py * probe_rec.w + probe_rec.px] : m[0];
    SDL_UnmapGPUTransferBuffer(a->dev, probe_tb);
    a->probe_x = probe_rec.x, a->probe_y = probe_rec.y, a->probe_cam = probe_rec.cam;
    if (getenv("BIMBLE_DEBUG_NAV")) fprintf(stderr, "probe (%.0f, %.0f) px (%u, %u) of %ux%u%s: depth %g\n", probe_rec.x, probe_rec.y, probe_rec.px, probe_rec.py, probe_rec.w, probe_rec.h, probe_rec.whole ? " (whole)" : "", depth);
    if (!(depth > 0) || !(depth <= 1)) { a->probe_ok = 2; return; } /* the ground: nothing there (reverse Z clears to 0) */
    const nv_camera *c = &probe_rec.cam;
    double o[3], d[3], e[3], f[3];
    nv_cam_ray(c, probe_rec.x - probe_rec.vx, probe_rec.y - probe_rec.vy, probe_rec.vw, probe_rec.vh, o, d);
    nv_cam_eye(c, e);
    for (int i = 0; i < 3; i++) f[i] = c->target[i] - e[i];
    double fl = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 1e-12) { a->probe_ok = 2; return; }
    for (int i = 0; i < 3; i++) f[i] /= fl;
    if (c->ortho) { /* render.c nv_cam_vp: depth 1 at 1 mm, 0 at 2 distances + 100 m */
        double fa = 2 * c->dist + 1e5, dv = fa - depth * (fa - 1);
        for (int i = 0; i < 3; i++) a->probe_p[i] = o[i] + f[i] * dv;
    } else { /* reverse Z, an infinite far plane: depth = NEAR_MM (10 mm) / the distance along the view */
        double dv = 10.0 / depth, df = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
        if (df < 1e-9) { a->probe_ok = 2; return; }
        for (int i = 0; i < 3; i++) a->probe_p[i] = o[i] + d[i] * dv / df;
    }
    a->probe_ok = 1;
}

/* the events waiting: the UI's backend, then the view; 1 when there were some. NAVFEEL nav_late_input: called again by the
 * frame after the swapchain's wait, so the camera is the latest input's, not the one before the wait */
static int app_pump(App *a) {
    SDL_Event ev;
    int had = 0;
    while (SDL_PollEvent(&ev)) {
        had = 1;
        if (ev.type == SDL_EVENT_QUIT) a->quit = 1;
        double th = app_now();
        nui_backend_event(&ev);
        ImGuiIO *io = igGetIO_Nil();
        view_input(a, &ev, io->WantCaptureMouse && !a->drag && ev.type != SDL_EVENT_MOUSE_BUTTON_UP);
        if (a->input_t && a->in_q.t_poll >= th) a->in_q.handler += app_now() - th; /* NUI4: the event's own handler */
        if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type == SDL_EVENT_WINDOW_RESIZED || ev.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            /* the sizes come from the next swapchain texture (app_target), not from the event */
            slog("window event %u: %d x %d", (unsigned)ev.type, (int)ev.window.data1, (int)ev.window.data2);
            a->dirty = 1;
        }
    }
    return had;
}

static void frame(App *a) {
    double t0 = app_now();
    if (a->input_t && !a->in_q.t_frame) a->in_q.t_frame = t0; /* NUI4: the input's frame started */
    power_take(a);
    if (a->screen_kind == SCR_OPENING) opening_tick(a);
    desk_tick(a); /* NUI3: the system dialog's answer, the title */
    core_poll(a);
    core_refresh(a);
    if (a->screen_kind == SCR_MAIN) {
        a->measure_on = jb(action_row(a, "measure"), "pressed");
        if (!feel_late()) anim_tick(a), nav_walk_tick(a), feel_tick(a); /* NUI4, NAVCUBE (walk mode's held keys); NAVFEEL: after the wait */
        scene_tick(a);
    }
    /* NUI2: the target of THIS frame first (the swapchain's texture: on Wayland with fractional scaling or a tiling
     * compositor its size differs from SDL_GetWindowSizeInPixels and changes a frame after the resize event); every
     * size below (the picture, ImGui's display and framebuffer scale, the 3D view's targets) comes from it */
    double t_logic = app_now();
    a->st_logic = t_logic - t0;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(a->dev);
    if (!cmd) { fprintf(stderr, "bimble: no command buffer: %s\n", SDL_GetError()); slog("no command buffer: %s", SDL_GetError()); a->quit = 1; return; }
    SDL_GPUTexture *sw = NULL;
    Uint32 sw_w = 0, sw_h = 0;
    double acq_wait = 0;
    if (!a->offscreen) {
        double ta = app_now();
        if (a->mailbox) feel_pace(a); /* NAVFEEL: mailbox never waits for the display: one frame a period */
        int got = SDL_WaitAndAcquireGPUSwapchainTexture(cmd, a->win, &sw, &sw_w, &sw_h);
        blk_add(BLK_ACQUIRE, ta, app_now());
        acq_wait = app_now() - ta, feel_acquired(a, ta, app_now());
        if (sw) slog_present(a, app_now()); /* NUI4: missed vblanks */
        if (!got) {
            static int said;
            if (said++ < 20) slog("no swapchain texture: %s", SDL_GetError());
        }
        if (!sw || sw_w < 1 || sw_h < 1) { /* minimised, occluded, or lost: nothing drawn this frame */
            SDL_SubmitGPUCommandBuffer(cmd);
            a->dirty = 1;
            SDL_Delay(16);
            return;
        }
    } else {
        if (a->sim_hz > 0) { /* NAVFEEL --display-hz: the simulated swapchain's acquire (vsync) */
            double ta = app_now();
            acq_wait = feel_sim_acquire(a);
            blk_add(BLK_ACQUIRE, ta, app_now());
            slog_present(a, app_now());
        }
        if (a->resize_wait && !--a->resize_wait) a->swap_w = a->resize_w, a->swap_h = a->resize_h; /* the window first, the target a frame later */
        sw_w = a->swap_w ? a->swap_w : a->pw, sw_h = a->swap_h ? a->swap_h : a->ph;
    }
    if (app_target(a, sw_w, sw_h) != 0) { SDL_SubmitGPUCommandBuffer(cmd); a->quit = 1; return; }
    feel_jit(a); /* NAVFEEL2 nav_jit: GPU-bound while moving, the input is read when the frame on the GPU is about to end */
    if (feel_late()) { /* NAVFEEL: the input that came during the wait, then the camera's moves sampled now (late latching) */
        app_pump(a);
        if (a->screen_kind == SCR_MAIN) anim_tick(a), nav_walk_tick(a), feel_tick(a);
    }
    a->t_late = app_now();
    app_fence_peek(a);
    double t_acq = app_now();
    a->st_acquire = t_acq - t_logic;
    float s = a->scale, W = (float)a->lw, H = (float)a->lh;
    float top = 178 * s, bottom = 32 * s, left = 296 * s, right = 0; /* LeftPanel.vue: Properties under the navigator */
    a->vx = left, a->vy = top + 38 * s, a->vw = W - left - right, a->vh = H - top - bottom - 38 * s;
    if (a->vw < 8) a->vw = 8; /* a window smaller than the panels: a sliver of view, never a negative size */
    if (a->vh < 8) a->vh = 8;
    float px = (float)a->pw / (float)a->lw;
    uint32_t vpw = (uint32_t)(a->vw * px), vph = (uint32_t)(a->vh * px);
    if (vpw != a->vpw || vph != a->vph) a->vpw = vpw, a->vph = vph, nv_render_targets(a->r, vpw, vph), a->dirty = 1, a->drew_once = 0;
    nui_backend_new_frame();
    { /* ImGui's display from the same numbers (its backend reads the window, which may be a frame ahead) */
        ImGuiIO *io = igGetIO_Nil();
        io->DisplaySize = V2((float)a->lw, (float)a->lh);
        io->DisplayFramebufferScale = V2((float)a->pw / (float)a->lw, (float)a->ph / (float)a->lh);
    }
    igNewFrame();
    if (a->screen_kind != SCR_MAIN) home_screen(a);
    else {
        shell_top(a);
        float side = H - top - bottom, nav = a->selected ? (float)floor(side * 0.45) : side;
        panel_navigator(a, 0, top, left, nav);
        if (a->selected) panel_properties(a, 0, top + nav, left, side - nav);
        igSetNextWindowPos(V2(left, top), 0, V2(0, 0)); /* the view tabs */
        igSetNextWindowSize(V2(W - left - right, 38 * s), 0);
        igBegin("##viewtabs", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImDrawList *dl = igGetWindowDrawList();
        char key[96];
        const char *label = a->show == SHOW_PAGE ? (snprintf(key, sizeof key, "na.screen.%s", a->page), T(a, key)) : a->view_name[0] ? a->view_name : "3D";
        ImVec2 ls = igCalcTextSize(label, NULL, false, -1);
        ImDrawList_AddRectFilled(dl, V2(left + 10 * s, top + 6 * s), V2(left + 34 * s + ls.x, top + 32 * s), C_SHEET, 13 * s, 0);
        ImDrawList_AddRect(dl, V2(left + 10 * s, top + 6 * s), V2(left + 34 * s + ls.x, top + 32 * s), C_LINE, 13 * s, 1 * s, 0);
        ImDrawList_AddText_Vec2(dl, V2(left + 22 * s, top + 10 * s), C_INK, label, NULL);
        igEnd();
        if (a->show == SHOW_PAGE && !strcmp(a->page, "quantities")) page_quantities(a, a->vx, a->vy, a->vw, a->vh);
        else if (a->show == SHOW_PAGE) {
            igSetNextWindowPos(V2(a->vx, a->vy), 0, V2(0, 0));
            igSetNextWindowSize(V2(a->vw, a->vh), 0);
            igBegin("##page", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            igPushFont(a->f_disp, 20), igTextUnformatted(label, NULL), igPopFont();
            igTextWrapped("%s", T(a, "native.notYet"));
            if (text_button(a, "weblab", T(a, "native.openInLab"), 1, 0)) tool_run_action(a, ":weblab");
            igEnd();
        } else {
            ImDrawList *bg = igGetBackgroundDrawList_Nil();
            SDL_GPUTexture *t3d = a->r ? nv_render_color(a->r) : NULL; /* none yet: nothing drawn (a NULL texture crashes the backend) */
            ImTextureRef_c ref = {NULL, (ImTextureID)(uintptr_t)t3d};
            if (t3d) ImDrawList_AddImage(bg, ref, V2(a->vx, a->vy), V2(a->vx + a->vw, a->vy + a->vh), V2(0, 0), V2(1, 1), 0xFFFFFFFFu);
            ImDrawList *fg = bg; /* the overlays under every window (a dialog or a menu covers them) */
            tool_box_draw(a, fg);
            tool_measure_draw(a, fg);
            nav_pivot_draw(a, fg); /* NAVCUBE: the orbit's pivot, the view cube, Home and Fit all */
            nav_draw(a, fg);
        }
        panel_links(a);
        panel_section_box(a); /* NUI3 */
        palette_ui(a);        /* NUI3 */
        shell_context_menu(a);
        shell_status(a);
    }
    dialogs(a);
    if (feel_still_due(a, app_now())) a->moving = 0, a->dirty = 1; /* still: the whole picture again (NAVFEEL: not while the gesture holds) */
    app_fence_peek(a);
    double t_ui = app_now();
    a->st_ui = t_ui - t_acq;
    a->ui_ms = t_ui - t0;
    a->t_ui_done = t_ui;
    int drew3d = 0, pick = a->pick_pending, qpick = 0;
    /* NUI3: tiles arriving (or wanted) draw again only when no 3D frame is left on the GPU (pace_tiles): such frames never
     * queue behind each other (a still frame's time is its own, not two frames'), and an input finds the GPU free */
    /* NUI4 (input_quiet_ms, 200): tiles arriving draw no full still frame within that time of an input, so the next input
     * (a click after a click) finds the GPU free instead of behind a frame drawn only because a tile came */
    int quiet = a->last_input_t && app_now() - a->last_input_t < nset_num("input_quiet_ms", 200);
    if (a->dirty_tiles && !a->dirty && !quiet) {
        if (a->pend.f && SDL_QueryGPUFence(a->dev, a->pend.f)) app_finish_frame(a);
        if (!a->pace_tiles || !a->pend.f) a->dirty = 1, a->dirty_tiles = 0;
    } else if (a->dirty) a->dirty_tiles = 0;
    if (pick && quick_pick_ok(a) && a->show == SHOW_VIEW && a->screen_kind == SCR_MAIN && a->r)
        qpick = nv_render_pick_now(a->r, cmd, a->pick_x, a->pick_y); /* NUI4: the ids as the last frame left them */
    if ((a->dirty || (pick && !qpick)) && a->show == SHOW_VIEW && a->screen_kind == SCR_MAIN && a->r) {
        int mv = a->moving && a->adaptive && a->moving_fps > 0;
        float cut = mv ? (a->cut_live > a->still_cut ? a->cut_live : a->still_cut) : a->still_cut;
        nv_render_set_cut(a->r, cut);
        nv_render_set_skip(a->r, a->bench_skip);
        nv_tiles_opts to = a->topts;
        to.tri_budget = mv ? a->tri_live : 0;
        /* NUI3 still_ramp: the still frames after a move start from the last moving frame's budget and double it each
         * frame until there is none (the full detail in a few frames, no single frame drawing it all at once) */
        if (!mv && a->still_ramp && a->ramp_budget) {
            to.tri_budget = a->ramp_budget;
            a->ramp_budget = a->ramp_budget > (UINT64_MAX >> 2) || a->ramp_budget * 2 > 64000000ull ? 0 : a->ramp_budget * 2;
        }
        if (mv) a->ramp_budget = a->tri_live ? a->tri_live : 0;
        if (a->truth && a->use_tiles) { /* the truth test: the same frame without occlusion first, its ids kept */
            to.reference = 1;
            nv_render_tiles_opts(a->r, &to);
            nv_render_record(a->r, cmd, &a->cam, 0, 0, 0);
            truth_grab(a, cmd, 0);
            to.reference = 0;
        }
        nv_render_tiles_opts(a->r, &to);
        a->rec_full = !mv && !to.tri_budget; /* NUI4: drawn whole (no moving cut, no budget): its ids may answer a pick */
        nv_render_record(a->r, cmd, &a->cam, pick, a->pick_x, a->pick_y);
        if (a->truth && a->use_tiles) truth_grab(a, cmd, 1);
        else if (a->correct_mode) truth_grab(a, cmd, 0); /* NUI3: the elements this frame shows (the first correct picture) */
        drew3d = 1, a->dirty = 0, a->drew_once = 1;
    }
    uint64_t tris3d = drew3d ? nv_render_get_stats(a->r).tris : 0;
    /* NAVCUBE: the depth under the pointer (not in a frame of the UI alone that is submitted without its fence below) */
    int probe = !(a->pend.f && !drew3d && a->pace_tiles && !SDL_QueryGPUFence(a->dev, a->pend.f)) ? probe_record(a, cmd, drew3d) : (drew3d ? (a->last3d_cam = a->cam, n3d++, 0) : 0);
    app_fence_peek(a);
    double t_rec = app_now();
    a->st_rec3d = t_rec - t_ui;
    ImVec4 bgc = col4(C_CREAM);
    float clear[4] = {bgc.x, bgc.y, bgc.z, 1};
    if (a->bench_skip & NV_SKIP_UI) { igRender(); /* the UI built, not drawn: the picture is the 3D view's, blitted */
        SDL_GPUBlitInfo vb = {.source = {.texture = nv_render_color(a->r), .w = a->vpw, .h = a->vph}, .destination = {.texture = a->screen, .w = a->pw, .h = a->ph}, .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_NEAREST};
        if (nv_render_color(a->r) && a->vpw && a->vph) SDL_BlitGPUTexture(cmd, &vb);
    } else nui_backend_render(cmd, a->screen, 1, clear);
    app_fence_peek(a);
    double t_recui = app_now();
    a->st_recui = t_recui - t_rec;
    if (sw) { /* the picture and the swapchain have one size (app_target) */
        SDL_GPUBlitInfo bi = {.source = {.texture = a->screen, .w = a->pw, .h = a->ph}, .destination = {.texture = sw, .w = sw_w, .h = sw_h},
                              .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_NEAREST};
        SDL_BlitGPUTexture(cmd, &bi);
    }
    /* NUI2, frames in flight (frames_in_flight, 2 by default): this frame was recorded while the GPU drew the previous one;
     * the previous one is finished here (its fence: its read-backs, the pick, the numbers), then this one submitted and
     * finished at the next frame. 1: each frame waits for its own fence (the truth test always: it compares this frame). */
    if (a->pend.f && !drew3d && a->pace_tiles && !SDL_QueryGPUFence(a->dev, a->pend.f)) { /* NUI3: a frame of the UI alone does not wait */
        SDL_SubmitGPUCommandBuffer(cmd);                                                    /* for the 3D frame on the GPU */
        { Pend ui = {0}; ui.t0 = t0, ui.t_submit = app_now(), ui.input_t = a->input_t; feel_pend(a, &ui, 0, acq_wait); feel_frame_done(a, &ui, app_now()); }
        if (a->offscreen && a->resize_script && a->frames % 3 == 2) app_resize_step(a);
        a->frames++;
        return;
    }
    /* NUI4: this frame's stages kept before the previous frame's numbers overwrite them (frame_done): every frame logged
     * the stages of the frame before it, so a frame skipping a stage repeated stale values (MACAPP's finding) */
    double st_now[5] = {a->st_logic, a->st_acquire, a->st_ui, a->st_rec3d, a->st_recui};
    double fw = 0;
    if (a->pend.f) {
        double tw = app_now();
        app_fence_peek(a);
        wait_fence(a, a->pend.f), SDL_ReleaseGPUFence(a->dev, a->pend.f), a->pend.f = NULL;
        fw = app_now() - tw;
        frame_done(a, &a->pend, a->pend.t_seen ? a->pend.t_seen : app_now());
    }
    double t_sub = app_now();
    Pend cur = {SDL_SubmitGPUCommandBufferAndAcquireFence(cmd), drew3d, pick && drew3d, a->moving, t_ui, t_recui, a->input_t, "", a->pick_add};
    if (pick && (drew3d || qpick)) a->pick_pending = 0, a->pick_add = 0; /* the pick is this frame's (answered when it is done) */
    cur.qpick = qpick, cur.pick = pick && (drew3d || qpick);
    cur.cam = a->cam, cur.full = drew3d && a->rec_full, cur.probe = probe;
    snprintf(cur.input_what, sizeof cur.input_what, "%s", a->input_what);
    memcpy(cur.st, st_now, sizeof cur.st);
    cur.t0 = a->in_q.t_frame ? a->in_q.t_frame : t0, cur.t_submit = t_sub, cur.fence_wait = fw, cur.iq = a->in_q, cur.tris = tris3d;
    feel_pend(a, &cur, drew3d, acq_wait); /* NAVFEEL */
    a->input_t = 0;
    memset(&a->in_q, 0, sizeof a->in_q);
    if (a->in_flight > 1 && !a->truth && cur.f && !a->quit) a->pend = cur;
    else {
        if (cur.f) wait_fence(a, cur.f), SDL_ReleaseGPUFence(a->dev, cur.f);
        cur.f = NULL;
        frame_done(a, &cur, app_now());
    }
    if (a->offscreen && a->resize_script && a->frames % 3 == 2) app_resize_step(a);
    a->frames++;
}

/* A frame's fence passed: its numbers, the moving budget, its read-backs (the pick), the logs. */
static void frame_done(App *a, Pend *p, double t1) {
    int drew3d = p->drew3d, pick = p->pick;
    a->st_logic = p->st[0], a->st_acquire = p->st[1], a->st_ui = p->st[2], a->st_rec3d = p->st[3], a->st_recui = p->st[4]; /* that frame's stages */
    a->st_gpu = t1 - p->t_recui;
    a->gpu_ms = t1 - p->t_ui;
    a->frame_ms = drew3d ? t1 - p->t_ui : 0;
    static double last3d_done;
    a->interval_ms = drew3d && last3d_done ? t1 - last3d_done : 0; /* the time between two 3D frames shown (the rate) */
    if (drew3d) last3d_done = t1;
    if (!drew3d) a->ring_ui[a->nui++ % 2048] = (float)a->gpu_ms; /* NUI4: frames of the UI alone (idle redraws among them), apart */
    if (drew3d) {
        a->last3d_ms = a->frame_ms, a->last3d_moving = p->moving;
        if (p->moving) a->ring_move[a->nmove++ % 2048] = (float)a->frame_ms;
        else a->ring_still[a->nstill++ % 2048] = (float)a->frame_ms;
    }
    /* the moving budget (the page's idea, ADR 0078): while moving, the screen-size cut grows until a
     * frame fits, and shrinks back when there is room; still frames are always whole. The rate with frames in flight. */
    double cost = a->frame_ms; /* the frame's own time (with frames in flight it includes the next frame's recording: the safe side);
                                * not the interval between frames, which waits for the input */
    /* NAVFEEL budget_window (6): decided every N moving frames on the GPU's own time, with hysteresis (feel.c); 1: below */
    int fb = feel_budget(a, p, t1, drew3d ? nv_render_get_stats(a->r).tris : 0);
    if (!fb && drew3d && p->moving && a->adaptive && a->moving_fps > 0) {
        double target = 1000.0 / a->moving_fps;
        if (cost > target * 0.75 && a->cut_live < 16) a->cut_live = a->cut_live < 1 ? 1 : a->cut_live * 1.5f; /* NUI2: 0.6 -> 0.75 and 0.25 -> 0.45: nearer the target, more detail while moving */
        else if (cost < target * 0.45 && a->cut_live > a->moving_cut) a->cut_live = a->cut_live / 1.5f < a->moving_cut ? a->moving_cut : a->cut_live / 1.5f;
    }
    if (drew3d) {
        uint32_t picked = 0;
        nv_render_collect(a->r, pick ? &picked : NULL);
        { /* NUI4: may its ids answer a pick later (quick_pick_ok)? */
            nv_render_stats rs = nv_render_get_stats(a->r);
            a->qpick_ok = p->full && nv_tiles_standins_done() == 0 && rs.wanted == 0 && !rs.budget_full && rs.proxies == 0, a->qpick_cam = p->cam;
        }
        a->truth_missing = a->truth && a->use_tiles ? truth_compare(a) : -1;
        if (a->correct_mode && !a->truth) correct_check(a, t1);
        if (!fb && p->moving && a->adaptive && a->moving_fps > 0 && a->use_tiles) { /* the moving budget's triangles (the walker's) */
            double target = 1000.0 / a->moving_fps;
            uint64_t drawn = nv_render_get_stats(a->r).tris;
            if (cost > target * 0.75) a->tri_live = drawn * 7 / 10 > 500000 ? drawn * 7 / 10 : 500000;
            else if (cost < target * 0.45 && a->tri_live) a->tri_live = a->tri_live * 3 / 2 > drawn * 4 ? 0 : a->tri_live * 3 / 2;
        } else if (!a->moving) a->tri_live = 0;
        if (pick && !p->qpick) {
            if (p->pick_add) { if (picked > NV_ELEM0) core_select_add(a, picked); } /* Ctrl-click (on nothing: the selection kept) */
            else core_select(a, picked > NV_ELEM0 ? picked : 0);
        }
        /* the first picture: something drawn, or nothing left to draw (an empty model) */
        if (!a->t_first_picture && (nv_render_nparts(a->r) > 0 || nv_render_get_stats(a->r).tiles > 0 || scene_complete(a))) a->t_first_picture = t1; /* NUI2: a tile drawn counts */
    }
    if (p->probe) probe_read(a); /* NAVCUBE: the depth under the pointer */
    if (pick && p->qpick) { /* NUI4: the quick pick's answer */
        uint32_t picked = nv_render_pick_read(a->r);
        a->nqpick++;
        if (p->pick_add) { if (picked > NV_ELEM0) core_select_add(a, picked); }
        else core_select(a, picked > NV_ELEM0 ? picked : 0);
    }
    if (a->screen_kind == SCR_MAIN && !a->t_complete && a->t_first_picture && scene_complete(a)) a->t_complete = t1;
    if (p->input_t) {
        double keep = a->input_t, keep_ui = a->t_ui_done;
        char kw[48];
        snprintf(kw, sizeof kw, "%s", a->input_what);
        a->input_t = p->input_t, snprintf(a->input_what, sizeof a->input_what, "%s", p->input_what);
        /* NUI4: the input's own frame's UI built (t_ui_done was the frame being recorded now: with two frames in flight that
         * one's acquire and the GPU's wait counted as the app's work) and its split */
        a->t_ui_done = p->t_ui;
        const InQueue *q = &p->iq;
        double tp = q->t_poll ? q->t_poll : p->input_t, before = tp - p->input_t;
        double *x = a->in_split;
        x[0] = p->t0 - p->input_t;
        x[1] = q->q_fence, x[2] = q->q_acquire, x[3] = q->q_sleep;
        x[4] = before - q->q_fence - q->q_acquire - q->q_sleep;
        if (x[4] < 0) x[4] = 0;
        x[5] = p->t0 - tp > 0 ? p->t0 - tp : 0; /* the handler and the other events polled with it */
        x[6] = p->st[0] + p->st[2], x[7] = p->st[1], x[8] = p->st[3] + p->st[4], x[9] = p->fence_wait, x[10] = t1 - p->t_submit, x[11] = (double)p->tris;
        a->in_kind = drew3d ? (p->moving ? 2 : 1) : 0;
        app_input_done(a, t1);
        a->input_t = keep, a->t_ui_done = keep_ui, snprintf(a->input_what, sizeof a->input_what, "%s", kw);
    }
    feel_frame_done(a, p, t1); /* NAVFEEL: the gesture's numbers, the timeline */
    drive_frame(a, t1, drew3d);
    slog_frame(a, t1, drew3d, drew3d ? a->frame_ms : a->gpu_ms);
    { /* the notices (warnings, errors) and the first picture and completion, in the session log */
        static char logged[512];
        if (a->notice[0] && strcmp(logged, a->notice)) snprintf(logged, sizeof logged, "%s", a->notice), slog("notice: %s", a->notice);
        static double first_logged, complete_logged;
        if (a->t_first_picture && a->t_first_picture != first_logged) first_logged = a->t_first_picture, slog("first picture %.0f ms after the open", a->t_first_picture - a->t_open);
        if (a->t_complete && a->t_complete != complete_logged)
            complete_logged = a->t_complete, slog("complete %.0f ms after the open: %d links, GPU %.0f MB", a->t_complete - a->t_open, a->nlinks, nv_render_get_stats(a->r).gpu_bytes / 1048576.0);
    }
}

/* NAVFEEL: the frame in flight's fence looked at, without waiting, at the frame's stages: the time it is first seen passed is its
 * end (it was the time the main thread next waited for it: a frame later with frames in flight; the moving budget and the
 * input -> present counted that wait as the GPU's) */
void app_fence_peek(App *a) {
    if (a->pend.f && !a->pend.t_seen && SDL_QueryGPUFence(a->dev, a->pend.f)) a->pend.t_seen = app_now();
}
/* the frame in flight finished (before a shot, a script's expectation, the exit) */
void app_finish_frame(App *a) {
    if (!a->pend.f) return;
    wait_fence(a, a->pend.f), SDL_ReleaseGPUFence(a->dev, a->pend.f), a->pend.f = NULL;
    frame_done(a, &a->pend, a->pend.t_seen ? a->pend.t_seen : app_now());
}

void app_shot(App *a, const char *path) {
    app_finish_frame(a);
    uint32_t bytes = a->pw * a->ph * 4;
    SDL_GPUTransferBufferCreateInfo tci = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = bytes};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(a->dev, &tci);
    if (!tb) return;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(a->dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src = {.texture = a->screen, .w = a->pw, .h = a->ph, .d = 1};
    SDL_GPUTextureTransferInfo dst = {.transfer_buffer = tb};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (f) SDL_WaitForGPUFences(a->dev, true, &f, 1), SDL_ReleaseGPUFence(a->dev, f);
    const uint8_t *m = SDL_MapGPUTransferBuffer(a->dev, tb, false);
    if (m) {
        if (nv_write_image(path, m, a->pw, a->ph)) fprintf(stderr, "bimble: cannot write %s\n", path);
        SDL_UnmapGPUTransferBuffer(a->dev, tb);
    }
    SDL_ReleaseGPUTransferBuffer(a->dev, tb);
}

static int config_dir(char *buf, size_t n, const char *given) {
    if (given && *given) return snprintf(buf, n, "%s", given) > 0;
    const char *e = getenv("BIMBLE_CONFIG_DIR");
    if (e && *e) return snprintf(buf, n, "%s", e) > 0;
#ifdef __APPLE__
    return mac_library(buf, n, "Application Support/Bimble"); /* MACAPP: bimble-ccore's own (host/main.c cc_host_config_dir) */
#endif
    const char *x = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (x && *x) return snprintf(buf, n, "%s/bimble", x) > 0;
    if (home && *home) return snprintf(buf, n, "%s/.config/bimble", home) > 0;
    return 0;
}

/* --selftest-window (NUI2): the window path checked without showing anything: a HIDDEN window (on Wayland a hidden window
 * has no shell surface, so nothing is mapped) claimed by the GPU device, its scale, density, sizes and present modes
 * printed; no swapchain texture is acquired (that needs a shown window). Exit 0 when every step works. */
static int selftest_window(void) {
    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("selftest-window: no video: %s\n", SDL_GetError()); return 3; }
    printf("selftest-window: video driver %s\n", SDL_GetCurrentVideoDriver());
    SDL_GPUDevice *dev = nv_gpu_device(NULL, NULL);
    if (!dev) { printf("selftest-window: no GPU device: %s\n", SDL_GetError()); SDL_Quit(); return 3; }
    SDL_Window *w = SDL_CreateWindow("Bimble selftest", 640, 400, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    int ok = w != NULL;
    printf("selftest-window: hidden window %s\n", ok ? "made" : SDL_GetError());
    if (ok) {
        ok = SDL_ClaimWindowForGPUDevice(dev, w);
        printf("selftest-window: claimed by the GPU device: %s\n", ok ? "yes" : SDL_GetError());
        int lw, lh, pw, ph;
        SDL_GetWindowSize(w, &lw, &lh), SDL_GetWindowSizeInPixels(w, &pw, &ph);
        printf("selftest-window: size %dx%d logical, %dx%d pixels, display scale %.2f, pixel density %.2f\n", lw, lh, pw, ph, SDL_GetWindowDisplayScale(w),
               SDL_GetWindowPixelDensity(w));
        if (ok) {
            static const char *const PM[3] = {"vsync", "immediate", "mailbox"};
            for (int m = 0; m < 3; m++) printf("selftest-window: present mode %s: %s\n", PM[m], SDL_WindowSupportsGPUPresentMode(dev, w, (SDL_GPUPresentMode)m) ? "yes" : "no");
            printf("selftest-window: swapchain format %d\n", (int)SDL_GetGPUSwapchainTextureFormat(dev, w));
            SDL_ReleaseWindowFromGPUDevice(dev, w);
        }
        SDL_DestroyWindow(w);
    }
    SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    printf("selftest-window: %s\n", ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}

static void usage(void) {
    fprintf(stderr, "usage: bimble [--en|--fr] [--dark] [file]\n"
                    "       bimble --offscreen [--size WxH|laptop-tiled|laptop-half] [--scale k] [--script file | --preset orbit-zoom] [--out dir]\n"
                    "              [--shot file.png] [--quit-after n] [file]\n"
                    "              [--resize-script WxH,WxH,...]\n"
                    "       options: --edges lines|screen|none, --no-hlod, --loaders n, --config-dir dir, --link-folder dir,\n"
                    "                --set key=value (an optimisation for this run), --last-log (the newest session log's folder), --version,\n"
                    "                --truth (each frame with and without occlusion, the id buffers compared), --compare k=v,... (repeatable),\n"
                    "                --selftest-window (a hidden window's checks)\n");
    exit(2);
}

static void no_gpu(const char *what, const char *file) {
    fprintf(stderr,
            "bimble: %s: %s\n"
#ifdef __APPLE__
            "bimble: the native app needs SDL %d.%d or newer with a Metal device (macOS 11 or newer).\n"
#elif defined(_WIN32)
            "bimble: the native app needs SDL %d.%d or newer with a Direct3D 12 device (Windows 10 or newer) or a Vulkan driver.\n"
#else
            "bimble: the native app needs SDL %d.%d or newer with a Vulkan device (Mesa, or the GPU's own driver).\n"
#endif
            "bimble: the web lab runs without it: bimble-ccore open%s%s\n",
            what, SDL_GetError(), BIMBLE_SDL_MIN_MAJOR, BIMBLE_SDL_MIN_MINOR, file ? " " : "", file ? file : "");
}

int main(int argc, char **argv) {
#ifdef _WIN32
    win_console(); /* WINAPP: a GUI program: the parent's console for what it prints */
#endif
    for (int i = 1; i < argc; i++) /* --selftest-window: the window path's checks on a window never shown */
        if (!strcmp(argv[i], "--selftest-window")) return selftest_window();
    for (int i = 1; i < argc; i++) /* --compare: this binary again per settings set, the summaries side by side (compare.c) */
        if (!strcmp(argv[i], "--compare")) return compare_main(argc, argv);
    static App app;
    App *a = &app;
    a->t_start = app_now();
    a->scale = 1, a->lw = 1492, a->lh = 790;
    a->ro = (nv_render_opts){.edges = NV_EDGES_SCREEN, .hlod = 1, .hlod_px = 1};
    a->hlod = 1;
    a->moving_cut = 2, a->still_cut = 0, a->adaptive = 1, a->moving_fps = 30, a->gpu_budget = (uint64_t)768 << 20;
    a->draw_key = -1, a->links_synced = -1, a->truth_missing = -1;
    const char *model = NULL, *shot = NULL, *link_folder = NULL, *conf = NULL;
    double sim_hz = 0;
    float size_scale = 0;
    int scale_given = 0;
    int sim_images = 3, sim_mailbox = 0;
    int loaders = 4, loaders_given = 0, dark = 0, lang = -1; /* NUI3: 4 (2 before): a large project complete in about half the time (the A/B: the ticket's report) */
    for (int i = 1; i < argc; i++) {
        const char *x = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(x, "--version")) { printf("bimble %s (native)\n", CC_RELEASE_VERSION); return 0; }
        else if (!strcmp(x, "--last-log")) return slog_last();
        else if (!strcmp(x, "--resize-script") && v) a->resize_script = (char *)v, i++;
        else if (!strcmp(x, "--set") && v) i++; /* after the settings are read (below) */
        else if (!strcmp(x, "--truth")) a->truth = 1;
        else if (!strcmp(x, "--display-hz") && v) sim_hz = atof(v), i++; /* NAVFEEL: offscreen, a simulated display */
        else if (!strcmp(x, "--display-images") && v) sim_images = atoi(v), i++;
        else if (!strcmp(x, "--display-mailbox")) sim_mailbox = 1;
        else if (!strcmp(x, "--compare") && v) i++; /* compare.c */
        else if (!strcmp(x, "--size") && v) {
            /* NAVFEEL2: named sizes, so offscreen numbers match a real window: laptop-tiled is a 14-inch laptop's screen (1512 x 982
             * logical at scale 2) with the window tiled across it: 1488 x 926, a 3D view of 2384 x 1356 px; laptop-half the
             * window NAVFEEL measured (968 x 668, a 3D view of 1344 x 840 px) */
            if (!strcmp(v, "laptop-tiled")) a->lw = 1488, a->lh = 926, size_scale = 2;
            else if (!strcmp(v, "laptop-half")) a->lw = 968, a->lh = 668, size_scale = 2;
            else if (sscanf(v, "%ux%u", &a->lw, &a->lh) != 2) usage();
            i++;
        }
        else if (!strcmp(x, "--scale") && v) a->scale = (float)atof(v), scale_given = 1, i++;
        else if (!strcmp(x, "--offscreen")) a->offscreen = 1;
        else if (!strcmp(x, "--en")) lang = 1;
        else if (!strcmp(x, "--fr")) lang = 0;
        else if (!strcmp(x, "--dark")) dark = 1;
        else if (!strcmp(x, "--edges") && v) a->ro.edges = !strcmp(v, "lines") ? NV_EDGES_LINES : !strcmp(v, "none") ? NV_EDGES_NONE : NV_EDGES_SCREEN, i++;
        else if (!strcmp(x, "--no-hlod")) a->hlod = 0, a->ro.hlod = 0;
        else if (!strcmp(x, "--no-budget")) a->adaptive = 0;
        else if (!strcmp(x, "--loaders") && v) loaders = atoi(v), loaders_given = 1, i++;
        else if (!strcmp(x, "--link-folder") && v) link_folder = v, i++;
        else if (!strcmp(x, "--config-dir") && v) conf = v, i++;
        else if (!strcmp(x, "--shot") && v) shot = v, i++;
        else if (!strcmp(x, "--quit-after") && v) a->quit_after = atoi(v), i++;
        else if (!strcmp(x, "--script") && v) a->script = v, i++;
        else if (!strcmp(x, "--preset") && v) a->preset = v, i++;
        else if (!strcmp(x, "--out") && v) a->out_dir = v, i++;
#ifdef __APPLE__
        else if (!strncmp(x, "-psn_", 5)) continue; /* MACAPP: the process serial number an older Finder passes */
#endif
        else if (x[0] == '-') usage();
        else model = x;
    }
    if (size_scale && !scale_given) a->scale = size_scale; /* a named size's scale unless --scale said */
    if (a->scale < 0.5f || a->scale > 4) { fprintf(stderr, "bimble: --scale %.2f: from 0.5 to 4\n", a->scale); return 2; }
    if (a->lw < 64 || a->lh < 64 || a->lw > 8192 || a->lh > 8192) { /* a small window still works: the view keeps a sliver */
        fprintf(stderr, "bimble: --size %ux%u: each side from 64 to 8192 logical px\n", a->lw, a->lh);
        return 2;
    }
    if (a->offscreen) a->pw = (uint32_t)(a->lw * a->scale), a->ph = (uint32_t)(a->lh * a->scale), a->lw = a->pw, a->lh = a->ph;
    { /* French by default, as the lab; LANG=en_* gives English */
        const char *l = getenv("LANG");
        a->lang_en = lang >= 0 ? lang : (l && !strncmp(l, "en", 2));
#ifdef __APPLE__
        if (lang < 0 && !(l && *l)) { /* MACAPP: Finder passes no LANG: the system's first preferred language */
            int nl = 0;
            SDL_Locale **loc = SDL_GetPreferredLocales(&nl);
            if (loc && nl > 0 && loc[0]->language) a->lang_en = !strcmp(loc[0]->language, "en");
            SDL_free(loc);
        }
#endif
    }
    int sv = SDL_GetVersion();
    if (SDL_VERSIONNUM_MAJOR(sv) < BIMBLE_SDL_MIN_MAJOR || (SDL_VERSIONNUM_MAJOR(sv) == BIMBLE_SDL_MIN_MAJOR && SDL_VERSIONNUM_MINOR(sv) < BIMBLE_SDL_MIN_MINOR)) {
        fprintf(stderr, "bimble: SDL %d.%d.%d found, %d.%d or newer needed\n", SDL_VERSIONNUM_MAJOR(sv), SDL_VERSIONNUM_MINOR(sv),
                SDL_VERSIONNUM_MICRO(sv), BIMBLE_SDL_MIN_MAJOR, BIMBLE_SDL_MIN_MINOR);
        no_gpu("SDL too old", model);
        return 3;
    }

    /* the core: one session, as bimble-ccore's (host/main.c) */
    a->ses = cc_session_new(cc_platform_native());
    if (!a->ses) return 1;
    {
        const char *cm = getenv("BIMBLE_LINK_CACHE_MIN"), *cb = getenv("BIMBLE_LINK_CACHE_BESIDE"), *mb = getenv("BIMBLE_LINK_MESH_BUDGET_MB");
        if (cm && *cm) a->ses->link_cache_min = strtoull(cm, NULL, 10);
        a->ses->link_no_beside = cb && !strcmp(cb, "0");
        if (mb && *mb) a->ses->link_mesh_budget = strtoull(mb, NULL, 10) << 20;
        const char *nl = getenv("BIMBLE_NATIVE_LOADERS");
        if (nl && *nl) loaders = atoi(nl);
        const char *tl = getenv("BIMBLE_TILES"); /* NUI4: the pyramids' bake settings, as bimble-ccore's (host/main.c): "shell=0" */
        if (tl && *tl) cc_tiles_opts_parse(&a->ses->tiles_opts, tl);
    }
    cc_host_fs_init();
    if (config_dir(a->config_dir, sizeof a->config_dir, conf)) {
        char f[1200];
        snprintf(f, sizeof f, "%s/settings.json", a->config_dir);
        cc_recent_setup(a->ses, f);
    }
    if (model) { /* the model's folder is one of the dialog's roots (host/main.c files_setup) */
        char abs[4096];
        if (realpath(model, abs)) {
            char *sl = strrchr(abs, '/');
            if (sl && sl != abs) *sl = 0, cc_host_fs_add_root(abs);
        }
    }
    if (data_load(a) != 0) { fprintf(stderr, "bimble: the shell's data is not in this build\n"); return 1; }
    nset_load(a); /* the native app's own settings (native.json), then the run's --set */
    a->bench_skip = 0;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--set") && i + 1 < argc) {
            char k[40] = "", v[64] = "";
            if (sscanf(argv[i + 1], "%39[^=]=%63s", k, v) == 2) {
                char j[70];
                int num = (v[0] >= '0' && v[0] <= '9') || v[0] == '-' || v[0] == '.' || !strcmp(v, "true") || !strcmp(v, "false");
                snprintf(j, sizeof j, num ? "%s" : "\"%s\"", v);
                nset_set(k, j, 1);
            }
        }
    a->bench_skip = (unsigned)nset_num("bench_skip", 0);
    a->in_flight = (int)nset_num("frames_in_flight", 2) > 1 ? 2 : 1; /* NUI2 */
    a->pace_tiles = nset_num("pace_tiles", 0) != 0;
    a->still_ramp = nset_num("still_ramp", 1) != 0; /* NUI4: on (still p95 16.7-17.0 against 20.4-20.8 ms on the owner's project, both orders; NUI3 had it off) */
    { /* the local session log: on in a window unless session_log is false; offscreen only when BIMBLE_LOG_DIR is set */
        const char *ld = getenv("BIMBLE_LOG_DIR");
        a->session_log = (int)nset_num("session_log", a->offscreen ? (ld && *ld) : 1);
        power_start(a); /* NUI4: on a thread (powerprofilesctl takes ~100 ms: not before the first picture) */
        slog_open(a);
    }
    slog_sdl_hooks(a);
    nset_migrate(); /* NUI4: an older build's native.json, once (logged) */
    if (model) slog("asked to open %s", model);

    /* the window and the GPU */
#ifdef __APPLE__
    /* MACAPP: SDL's Metal backend needs a video driver with Metal views (Cocoa): SDL's offscreen driver has none ("No
     * supported SDL_GPU backend found!", measured on GitHub's runners). Offscreen on macOS is Cocoa with a hidden window
     * never claimed (the frames go to the app's own textures, as everywhere offscreen), no Dock icon, density 1. */
    if (a->offscreen) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    SDL_WindowFlags wflags = a->offscreen ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#elif defined(_WIN32)
    /* WINAPP (ADR 0089): Direct3D 12 presents to a window's HWND, which SDL's offscreen driver has not: offscreen on Windows
     * is the Win32 driver with a hidden window never claimed (the frames go to the app's own textures), as on macOS */
    SDL_WindowFlags wflags = a->offscreen ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#else
    if (a->offscreen) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_WindowFlags wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    /* NUI3: the app id (Wayland's app_id, X11's class: a compositor's window rules; the .desktop file's name) */
    SDL_SetHint(SDL_HINT_APP_ID, "ch.bimble.bimble");
    SDL_SetAppMetadata("Bimble", CC_RELEASE_VERSION, "ch.bimble.bimble");
    if (!SDL_Init(SDL_INIT_VIDEO)) { no_gpu("no video", model); return 3; }
    sdl_base = app_now() - SDL_GetTicksNS() / 1e6;
    a->dev = nv_gpu_device(&a->gpu_name, &a->gpu_driver);
    if (!a->dev) { no_gpu("no GPU device", model); slog("no GPU device: %s", SDL_GetError()); slog_close(a); return 3; }
    slog("GPU %s, driver %s; video driver %s; %s", a->gpu_name, a->gpu_driver, SDL_GetCurrentVideoDriver(), a->offscreen ? "offscreen" : "a window");
    a->win = SDL_CreateWindow("Bimble", (int)a->lw, (int)a->lh, wflags);
#ifdef __APPLE__
    /* MACAPP: offscreen's hidden window is not claimed: no swapchain, the frames go to the app's own textures */
    int claim = !a->offscreen;
#elif defined(_WIN32)
    int claim = !a->offscreen; /* WINAPP: the same on Windows */
#else
    int claim = 1;
#endif
    if (!a->win || (claim && !SDL_ClaimWindowForGPUDevice(a->dev, a->win))) { no_gpu("no window", model); return 3; }
    if (!a->offscreen) {
        int pw, ph, lw, lh;
        SDL_GetWindowSizeInPixels(a->win, &pw, &ph);
        SDL_GetWindowSize(a->win, &lw, &lh);
        a->pw = (uint32_t)pw, a->ph = (uint32_t)ph, a->lw = (uint32_t)lw, a->lh = (uint32_t)lh;
        a->scale = 1; /* ImGui works in the window's logical px; the pixel density scales the frame (app_target) */
        /* NAVFEEL present_mode (mailbox, the default when the window has it; vsync): FIFO keeps up to the swapchain's depth of
         * finished frames waiting for the display (two refreshes of latency while the view moves, measured on the simulated
         * display); mailbox shows the newest finished frame at the next vblank, without tearing; the frames are paced to the
         * display's rate here (feel_pace) */
        {
            const char *pm = nset_get("present_mode");
            int want_mb = !(pm && !strcmp(pm, "\"vsync\""));
            if (want_mb && SDL_WindowSupportsGPUPresentMode(a->dev, a->win, SDL_GPU_PRESENTMODE_MAILBOX) &&
                SDL_SetGPUSwapchainParameters(a->dev, a->win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_MAILBOX))
                a->mailbox = 1;
            slog("present_mode: %s%s", a->mailbox ? "mailbox" : "vsync", want_mb && !a->mailbox ? " (mailbox not offered by this window: vsync)" : "");
        }
        if (!a->mailbox && !SDL_SetGPUSwapchainParameters(a->dev, a->win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC)) { /* VSYNC is always there; else what is */
            slog("vsync refused: %s", SDL_GetError());
            if (!SDL_SetGPUSwapchainParameters(a->dev, a->win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_MAILBOX))
                slog("mailbox refused too: %s (the default present mode)", SDL_GetError());
        }
        SDL_SetGPUAllowedFramesInFlight(a->dev, (Uint32)a->in_flight); /* NAVFEEL: frames_in_flight 1 is SDL's too */
        { /* NUI4: the display's rate (vsync presents at it: frames are counted in vblanks missed, not only in ms) */
            const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(a->win));
            a->refresh_hz = dm ? dm->refresh_rate : 0;
            slog("display: %s, %dx%d at %.2f Hz", SDL_GetDisplayName(SDL_GetDisplayForWindow(a->win)) ? SDL_GetDisplayName(SDL_GetDisplayForWindow(a->win)) : "?", dm ? dm->w : 0, dm ? dm->h : 0, a->refresh_hz);
        }
        slog("present: %s", a->mailbox ? "mailbox (the newest finished frame at each vblank; paced to the display's rate)"
                                        : SDL_WindowSupportsGPUPresentMode(a->dev, a->win, SDL_GPU_PRESENTMODE_VSYNC) ? "vsync (the swapchain's acquire waits for the display; the acquire is its own stage in frames.csv)" : "the driver's default");
    }
    if (a->offscreen && sim_hz > 0) feel_sim_init(a, sim_hz < 10 ? 10 : sim_hz > 500 ? 500 : sim_hz, sim_images, sim_mailbox), slog("display: simulated, %.0f Hz, %s, %d images", sim_hz, sim_mailbox ? "mailbox" : "FIFO (vsync)", sim_images);
    a->screen = NULL; /* app_target makes it at the first frame's size */
    char err[256];
    a->r = nv_render_new(a->dev, &a->ro, err, sizeof err);
    if (!a->r) { no_gpu(err, model); return 3; }
    { /* NUI3: native.json loaders (a run's --set too) unless --loaders or BIMBLE_NATIVE_LOADERS said */
        const char *nl = getenv("BIMBLE_NATIVE_LOADERS");
        if (!loaders_given && !(nl && *nl)) loaders = (int)nset_num("loaders", loaders);
        if (loaders < 1) loaders = 1;
        if (loaders > 16) loaders = 16;
    }
    a->loader = nv_loader_new(a->dev, loaders);
    igCreateContext(NULL);
    igGetIO_Nil()->IniFilename = NULL;
    theme_set(a, dark);
    if (theme_apply(a) != 0) fprintf(stderr, "bimble: the lab's fonts did not load: the default font\n");
    if (nui_backend_init(a->win, a->dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) != 0) { no_gpu("the UI's renderer", model); return 3; }
    { /* NUI3: every clipboard write and read of the UI (Ctrl+C / Ctrl+V in a field) in the session log, with SDL's answer:
       * Wayland's clipboard needs a focused window and the data device; an offscreen run logs what SDL says */
        ImGuiPlatformIO *pio = igGetPlatformIO_Nil();
        clip_set0 = pio->Platform_SetClipboardTextFn, clip_get0 = pio->Platform_GetClipboardTextFn;
        pio->Platform_SetClipboardTextFn = clip_set, pio->Platform_GetClipboardTextFn = clip_get;
    }
    if (icons_build(a) != 0) fprintf(stderr, "bimble: no icons\n");
    a->cut_live = a->moving_cut;
    a->cam.yaw = -55 * NV_PI / 180, a->cam.pitch = 28 * NV_PI / 180, a->cam.dist = 20000;
    if (model) app_open(a, model);
    else {
        a->screen_kind = SCR_HOME;
        core_query(a, "recent_files", NULL, &a->recent);
    }
    if ((a->script || a->preset) && drive_setup(a) != 0) return 1;
    if (link_folder) { /* a folder linked through the core, as the Links panel does (once open) */
        while (a->screen_kind == SCR_OPENING) frame(a);
        Buf b;
        buf_init(&b);
        buf_puts(&b, "{\"path\":"), json_str(&b, link_folder), buf_puts(&b, "}");
        core_action(a, "link_folder", buf_cstr(&b));
        buf_free(&b);
    }

    uint64_t n = 0;
    double complete_frame = 0;
    while (!a->quit) {
        app_fence_peek(a);
        if (a->pend.f && a->pend.t_seen) app_finish_frame(a); /* NUI3: a frame done is seen done at once */
        drive_step(a, app_now());
        int had = app_pump(a);
        /* NAVFEEL nav_cadence: while the camera's gesture runs, a frame only when something changed (the camera, the UI's
         * input, a turn, the eased zoom, a throw) or the gesture ends (its still frame): no frame of the UI alone with the
         * same picture taking a vblank between two moving frames (the owner's irregular 3D rate, ADR 0084 decision 40) */
        if (feel_cadence() && a->moving && !had && !feel_need_frame(a, app_now())) {
            double ts = app_now(), w = feel_wake_ms(a, ts);
            if (a->pend.f && w > 2) w = 2;
            if (!a->offscreen) SDL_WaitEventTimeout(NULL, (Sint32)ceil(w));
            else drive_pump(a, ts), SDL_Delay(1);
            blk_add(BLK_SLEEP, ts, app_now());
            continue;
        }
        /* idle: wait for an event; loading (the open, a conversion, the loader): poll every few ms */
        int cad = feel_cadence(); /* NAVFEEL: a held drag without motion is no reason to draw */
        int busy = a->dirty || (a->moving && !cad) || a->anim_on || a->pick_pending || (a->drag && !cad) || (a->box_drag && !cad) || (a->dirty_tiles && !a->pend.f) || a->probe_pending ||
                   (a->walk_on && (a->walk_held || a->walk_v[0] || a->walk_v[1] || a->walk_v[2])) || feel_smoothing() || feel_inertia(); /* NAVCUBE: a depth read; walking */
        int loading = a->screen_kind == SCR_OPENING || nv_loader_busy(a->loader) || a->links_busy;
        if (!had && !busy && n > 2) {
            /* NUI4: a frame still on the GPU is looked at every 2 ms (its fence seen when it passes: its time, its pick), not
             * after a 100 ms sleep (the still frames' "frame ms" was the idle tick's) */
            double ts = app_now();
            if (!a->offscreen) SDL_WaitEventTimeout(NULL, a->pend.f || a->dirty_tiles ? 2 : loading ? 8 : 100);
            else drive_pump(a, ts), SDL_Delay(a->steps ? 1 : 4);
            blk_add(BLK_SLEEP, ts, app_now());
        }
        /* NUI3: nothing new while a 3D frame is on the GPU: no frame of the UI alone queued behind it (they flooded the
         * GPU's queue: a still frame waited behind them) */
        if (a->pace_tiles && !had && !a->dirty && !a->pick_pending && a->pend.f && a->pend.drew3d && !SDL_QueryGPUFence(a->dev, a->pend.f)) {
            double tz = app_now();
            SDL_Delay(1);
            blk_add(BLK_FENCE, tz, app_now());
            continue;
        }
        frame(a);
        n++;
        if (a->quit_after && a->t_complete) {
            if (!complete_frame) complete_frame = (double)n;
            if ((double)n - complete_frame >= a->quit_after) a->quit = 1;
        }
        if (a->quit_after && a->screen_kind == SCR_HOME && n > (uint64_t)a->quit_after + 2 && !a->steps) a->quit = 1;
        if (a->offscreen && a->quit_after && app_now() - a->t_start > 120000) {
            fprintf(stderr, "bimble: not complete after 120 s\n");
            a->fails++, a->quit = 1;
        }
    }
    if (shot) frame(a), frame(a), app_shot(a, shot);
    app_finish_frame(a);
    feel_tick(a), feel_close();
    drive_finish(a);
    uint64_t peak = 0, rss = app_rss(&peak);
    fprintf(stderr, "bimble: first picture %.0f ms, complete %.0f ms, %llu frames, memory %.0f MB (peak %.0f MB)\n",
            a->t_first_picture ? a->t_first_picture - a->t_start : -1.0, a->t_complete ? a->t_complete - a->t_start : -1.0,
            (unsigned long long)n, rss / 1e6, peak / 1e6);
    slog_close(a); /* its last report reads the renderer */
    nv_loader_free(a->loader);
    nui_backend_shutdown();
    igDestroyContext(NULL);
    nv_render_free(a->r);
    if (a->icon_tex) SDL_ReleaseGPUTexture(a->dev, a->icon_tex);
    if (a->screen) SDL_ReleaseGPUTexture(a->dev, a->screen);
    if (claim) SDL_ReleaseWindowFromGPUDevice(a->dev, a->win);
    SDL_DestroyWindow(a->win);
    SDL_DestroyGPUDevice(a->dev);
    SDL_Quit();
    cc_session_free(a->ses);
    free(a->id_slot);
    return a->fails ? 1 : 0;
}
