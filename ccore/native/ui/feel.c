/* NAVFEEL (ADR 0084 amendment, decisions 40-46): how the 3D view feels while it moves. The owner, 30 Nov 2026, after
 * the new cube: "the view cube doesn't feel very responsive?". His session on a 120 Hz panel: an irregular 3D rate while
 * he dragged the cube, the other presents frames of the UI alone, tens of ms from an event to its frame.
 *
 * Here, each one a setting (native.json; Settings › Navigation and Optimisations) with a good default and an off value:
 *   nav_cadence (1)        a gesture (a drag held, a wheel's or a turn's move, walking) ends at its release + nav_hold_ms,
 *                          not when one event interval passes without motion; while it runs, nothing is drawn unless the
 *                          camera or the UI changed (no frame of the UI alone with the same picture taking a vblank), and
 *                          no full-detail still frame starts in its middle. 0: NUI4's loop (frames back to back while
 *                          moving, still after 150 ms without motion even with the button held).
 *   nav_late_input (1)     the events are read again after the swapchain's wait, just before the frame is built (the
 *                          camera sampled as late as possible). 0: before the wait only.
 *   nav_hold_ms (150)      the gesture's end after the last move (the still frame then).
 *   nav_smoothing_ms (100) a wheel notch or a zoom key eased toward its exact end about the same pivot (frame-rate
 *                          independent: k = 1 - e^(-dt / tau), tau = ms / 3; the end snapped exactly). 0: at once.
 *   nav_inertia_ms (0)     a drag's speed at release goes on and decays (e^(-t / tau)). 0: off (CAD practice: precise).
 *   budget_window (6)      the moving budget decides every N moving frames on the GPU's time (no vsync wait in it), cuts
 *                          above 85 % of its target, gives back below 50 % twice in a row (hysteresis). 1: NUI2's
 *                          per-frame controller on the frame's time to its fence (vsync waits included).
 * And the instruments: per gesture one line in the session log (kind, duration, frames presented, the cadence, vblanks
 * missed, input -> present, the detail's changes) and a Navigation block in the Performance report; offscreen,
 * `--display-hz 120|60 [--display-images 3] [--display-mailbox]` simulates the display (vblanks, a FIFO swapchain's
 * acquire) and `timeline.csv` holds one row a frame. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "viewcube.h"

int feel_cadence(void) { return nset_num("nav_cadence", 1) != 0; }
int feel_late(void) { return nset_num("nav_late_input", 1) != 0; }
double feel_hold_ms(void) {
    double h = nset_num("nav_hold_ms", 150);
    return h >= 0 && h <= 2000 ? h : 150;
}

/* ---------------------------------------------------------------- the zoom's smoothing ---------------------------------------------------------------- */
static struct {
    int on, dolly;
    nv_camera to;       /* the exact end */
    double pivot[3];    /* a scale about it (pivot kept: the point stays under the pointer every frame) */
    float x, y;
    double t;           /* the last step applied */
    nv_camera last;     /* the camera as the last step left it (another move since: the easing gives way) */
} zs;
static void zs_snap(App *a) {
    if (!zs.on) return;
    a->cam = zs.to, zs.on = 0;
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
}
void feel_zoom_flush(App *a) { zs_snap(a); }
/* another move takes the camera (a turn, a drag, a key, walking, a view): an eased zoom first ends where it was going, exactly */
void feel_cam_taken(App *a) { zs_snap(a); }
/* a zoom step of log factor lf at (x, y): 1 when taken (eased); 0: the caller applies it at once */
int feel_zoom(App *a, double lf, int kind, float x, float y) {
    double ms = nset_num("nav_smoothing_ms", 100);
    if (!(ms > 0) || ms > 1000 || kind == 3 || kind == 4) return 0; /* a touchpad's and a pinch's streams are fine already */
    if (zs.on && (zs.x != x || zs.y != y || zs.dolly)) zs_snap(a);    /* the pointer moved: the rest at once, then this one */
    nv_camera cur = a->cam;
    int dollies = a->zoom_dollies;
    if (zs.on) a->cam = zs.to; /* the next end from the last end (the pivot kept: nav_zoom's zoom_cam is that camera) */
    nav_zoom(a, exp(lf), x, y);
    zs.to = a->cam, zs.dolly = a->zoom_dollies != dollies, zs.x = x, zs.y = y;
    memcpy(zs.pivot, a->zoom_pivot, sizeof zs.pivot);
    a->zoom_cam = zs.to; /* (nav_zoom's kept pivot is the end's) */
    a->cam = cur;
    if (!zs.on) zs.t = app_now();
    zs.on = 1, zs.last = a->cam;
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
    return 1;
}
static void zs_tick(App *a, double now) {
    if (!zs.on) return;
    if (memcmp(&zs.last, &a->cam, sizeof a->cam)) { zs.on = 0; return; } /* moved by something that did not ask feel_cam_taken: it owns it */
    double ms = nset_num("nav_smoothing_ms", 100), tau = (ms > 0 ? ms : 1) / 3, dt = now - zs.t;
    zs.t = now;
    if (dt <= 0) return;
    double k = 1 - exp(-dt / tau);
    if (zs.dolly) {
        double rest = 0;
        for (int i = 0; i < 3; i++) a->cam.target[i] += (zs.to.target[i] - a->cam.target[i]) * k, rest = fmax(rest, fabs(zs.to.target[i] - a->cam.target[i]));
        if (rest < 0.5) zs_snap(a); /* within half a mm: the end, exactly */
    } else {
        double lr = log(zs.to.dist / (a->cam.dist > 0 ? a->cam.dist : 1)), f = exp(lr * k);
        for (int i = 0; i < 3; i++) a->cam.target[i] = zs.pivot[i] + (a->cam.target[i] - zs.pivot[i]) * f;
        a->cam.dist *= f;
        if (a->cam.ortho) a->cam.ortho_h *= f;
        if (fabs(lr * (1 - k)) < 2e-4) zs_snap(a); /* 0.02 % of the distance left: the end, exactly */
    }
    a->moving = 1, a->last_move = now, a->dirty = 1;
    if (zs.on) a->zoom_cam = zs.to, zs.last = a->cam; /* the next notch keeps the pivot */
}
int feel_smoothing(void) { return zs.on; }

/* ---------------------------------------------------------------- inertia ---------------------------------------------------------------- */
static struct { double t[16]; float dx[16], dy[16]; unsigned n; int kind; } dr; /* the last moves of the drag */
static struct { int on, kind; double vx, vy, t; } in;                          /* px per ms after the release */
void feel_drag_sample(App *a, float dx, float dy, int kind) {
    (void)a;
    in.on = 0;
    dr.t[dr.n % 16] = app_now(), dr.dx[dr.n % 16] = dx, dr.dy[dr.n % 16] = dy, dr.n++, dr.kind = kind;
}
void feel_release(App *a) {
    double ms = nset_num("nav_inertia_ms", 0), now = app_now();
    if (!(ms > 0) || !dr.n) { dr.n = 0; return; }
    double sx = 0, sy = 0, t0 = now;
    for (unsigned i = 0; i < 16 && i < dr.n; i++)
        if (now - dr.t[i] < 60) sx += dr.dx[i], sy += dr.dy[i], t0 = fmin(t0, dr.t[i]);
    double span = fmax(now - t0, 1000.0 / 120);
    dr.n = 0;
    if (sx == 0 && sy == 0) return; /* stopped before the release: no throw */
    in.on = 1, in.kind = dr.kind, in.vx = sx / span, in.vy = sy / span, in.t = now;
    a->moving = 1, a->last_move = now, a->dirty = 1;
}
void feel_stop(App *a) { (void)a, in.on = 0, dr.n = 0; }
static void in_tick(App *a, double now) {
    if (!in.on) return;
    double ms = nset_num("nav_inertia_ms", 0), dt = now - in.t;
    in.t = now;
    if (!(ms > 0) || dt <= 0) { in.on = ms > 0 && in.on; return; }
    double decay = exp(-dt / ms);
    /* the distance covered over dt with the speed decaying: v tau (1 - e^(-dt / tau)) */
    float dx = (float)(in.vx * ms * (1 - decay)), dy = (float)(in.vy * ms * (1 - decay));
    in.vx *= decay, in.vy *= decay;
    float sc = a->scale > 0 ? a->scale : 1;
    if (in.kind == 3) vc_orbit_about(a->cam.target, &a->cam.yaw, &a->cam.pitch, dx / sc * VC_ORBIT_RAD_PX, dy / sc * VC_ORBIT_RAD_PX, NULL);
    else if (in.kind == 4) vc_orbit_about(a->cam.target, &a->cam.yaw, &a->cam.pitch, dx / sc * VC_RING_RAD_PX, 0, NULL);
    else nav_drag(a, dx, dy, in.kind == 2);
    if (hypot(in.vx, in.vy) < 0.01) in.on = 0; /* under 10 px a second */
    a->moving = 1, a->last_move = now, a->dirty = 1;
}
int feel_inertia(void) { return in.on; }

/* ---------------------------------------------------------------- the gesture ---------------------------------------------------------------- */
static const char *const GK[FG_N] = {"", "view cube drag", "ring drag", "orbit", "pan", "zoom", "walk", "camera move", "walk look", "keys", "box drag", "inertia"};
static struct {
    int id, kinds, ended;
    double t0, t_end;
    int n3d, nui, nstill, nstale, missed, changes;
    int nhitch, npause;   /* NAVFEEL2: gaps with an input waiting (hitches: `missed` their refreshes) / without (pauses) */
    double long_pause;
    float lat[4096], ivl[4096];
    int nlat, nivl;
    double last_present;
    float cut0, cut1;
} g;
static int gid;
static int gkinds[64]; /* the kinds (bits of FG_*) of the last gestures, by id (the timeline's column) */
static char glog[8][360]; /* the last gestures' lines (the report) */
static int nglog;
static struct { int n; double lat_sum, worst_ivl; int missed, stale, still, hitches, pauses; } gtot;
static int budget_changed; /* the moving budget changed at the frame being done */
static int nframe_lines; /* NAVFEEL2: the slow frames' lines in the session log (at most FRAME_LINES) */
#define FRAME_LINES 200

static void g_finish(App *a);
void feel_move(App *a, int kind) {
    if (kind <= 0 || kind >= FG_N) return;
    if (!a->g_kind) {
        if (g.ended) g_finish(a); /* the last one's line first (its last frame may still be on the GPU: not counted) */
        memset(&g, 0, sizeof g);
        g.id = ++gid, g.t0 = app_now(), g.cut0 = g.cut1 = a->cut_live;
    }
    a->g_kind = g.id, g.kinds |= 1 << kind, g.ended = 0, gkinds[g.id % 64] = g.kinds;
}
int feel_held(App *a) {
    if (!feel_cadence()) return 0;
    return (a->drag && a->drag_moved) || (a->cube_drag && a->cube_moved) || a->box_drag || zs.on || in.on || a->anim_on;
}
static int cmpf(const void *x, const void *y) { float a = *(const float *)x, b = *(const float *)y; return a < b ? -1 : a > b; }
static double pctf(float *v, int n, double q) {
    if (!n) return 0;
    qsort(v, (size_t)n, sizeof *v, cmpf);
    int i = (int)(n * q);
    return v[i < n ? i : n - 1];
}
static void g_finish(App *a) {
    if (!g.id) return;
    char kinds[96] = "";
    for (int k = 1; k < FG_N; k++)
        if (g.kinds & 1 << k) snprintf(kinds + strlen(kinds), sizeof kinds - strlen(kinds), "%s%s", kinds[0] ? " + " : "", GK[k]);
    double lm = pctf(g.lat, g.nlat, 0.5), lp = pctf(g.lat, g.nlat, 0.95), im = pctf(g.ivl, g.nivl, 0.5), iw = g.nivl ? pctf(g.ivl, g.nivl, 1.0) : 0;
    char line[360];
    /* NAVFEEL2: the cadence is over the gaps with an input waiting only; a gap without one is the hand's pause (nothing to draw:
     * nav_cadence), counted apart, not a hitch */
    snprintf(line, sizeof line, "%s, %.0f ms: %d frames (%d 3D, %d UI alone, %d with a stale 3D), cadence %.1f / worst %.1f ms, %d hitches (%d vblanks missed), %d pauses (longest %.0f ms), input -> present %.1f / p95 %.1f ms%s, detail changes %d (cut %.1f -> %.1f px), still frames inside %d",
             kinds[0] ? kinds : "?", g.t_end - g.t0, g.n3d + g.nui, g.n3d, g.nui, g.nstale, im, iw, g.nhitch, g.missed, g.npause, g.long_pause, lm, lp,
             a->sim_hz > 0 ? " (simulated display)" : a->refresh_hz > 1 ? " (estimated)" : " (to the GPU's end)", g.changes, g.cut0, g.cut1, g.nstill);
    slog("gesture: %s", line);
    if (getenv("BIMBLE_DEBUG_FEEL") || a->flog) fprintf(stderr, "feel: gesture: %s\n", line);
    snprintf(glog[nglog % 8], sizeof glog[0], "%s", line), nglog++;
    gtot.n++, gtot.hitches += g.nhitch, gtot.pauses += g.npause, gtot.missed += g.missed, gtot.stale += g.nstale, gtot.still += g.nstill, gtot.lat_sum += lp, gtot.worst_ivl = fmax(gtot.worst_ivl, iw);
    memset(&g, 0, sizeof g);
}
/* each frame, after the input: the eased zoom, inertia, the gesture's end */
void feel_tick(App *a) {
    double now = app_now();
    zs_tick(a, now);
    in_tick(a, now);
    if (a->moving && !a->g_kind) feel_move(a, in.on ? FG_INERTIA : a->anim_on ? FG_ANIM : a->walk_on ? FG_WALK : FG_KEYS); /* a move by no drag: its gesture */
    if (a->g_kind && !g.ended && !feel_held(a) && !a->moving) g.ended = 1, g.t_end = a->last_move, a->g_kind = 0;
    if (g.ended && !a->pend.f) g_finish(a);
}
/* the moving state ends (the still frame) */
int feel_still_due(App *a, double now) { return a->moving && !feel_held(a) && now - a->last_move > (feel_cadence() ? feel_hold_ms() : 150); }
/* during a gesture: something to draw now (else the loop waits for an event or the gesture's end) */
int feel_need_frame(App *a, double now) {
    return a->dirty || a->anim_on || zs.on || in.on || a->pick_pending || feel_still_due(a, now) ||
           (a->walk_on && (a->walk_held || a->walk_v[0] || a->walk_v[1] || a->walk_v[2]));
}
/* ms until the gesture's end (its still frame), at most 50 */
double feel_wake_ms(App *a, double now) {
    if (feel_held(a)) return 50;
    double left = a->last_move + feel_hold_ms() - now;
    return left < 0.5 ? 0.5 : left > 50 ? 50 : left;
}

/* ---------------------------------------------------------------- the display: simulated (offscreen) or estimated ---------------------------------------------------------------- */
static struct { double ready, disp; int known, shown; } sq[512];
static double sim_t0, sim_P, last_disp, vbl_phase;
static int sim_K, sim_mb;
static uint64_t sim_first;
void feel_sim_init(App *a, double hz, int images, int mailbox) {
    a->sim_hz = hz, a->refresh_hz = hz;
    sim_P = 1000.0 / hz, sim_K = images < 2 ? 2 : images > 8 ? 8 : images, sim_mb = mailbox, sim_t0 = app_now(), sim_first = a->frames;
}
static double vbl_ceil(double t) { return sim_t0 + ceil((t - sim_t0) / sim_P - 1e-9) * sim_P; }
#define SIM_COMP_MS 1.0 /* the compositor's share: a buffer must be there 1 ms before the vblank */
static void sim_ready(uint64_t seq, double t) {
    if (seq < sim_first) return;
    double d = vbl_ceil(t + SIM_COMP_MS);
    uint64_t pv = seq - 1;
    if (seq > sim_first && sq[pv % 512].known) {
        if (sim_mb) { if (sq[pv % 512].disp >= d) sq[pv % 512].shown = 0, d = sq[pv % 512].disp; } /* mailbox: the newer replaces it */
        else if (d < sq[pv % 512].disp + sim_P) d = sq[pv % 512].disp + sim_P;               /* FIFO: one image a vblank */
    }
    sq[seq % 512].ready = t, sq[seq % 512].disp = d, sq[seq % 512].known = 1, sq[seq % 512].shown = 1;
}
/* the swapchain's acquire for the frame being started (seq = a->frames): FIFO with K images frees frame seq-K's image when
 * frame seq-K+1 is shown; mailbox never waits. Returns the ms waited. */
double feel_sim_acquire(App *a) {
    if (!(a->sim_hz > 0)) return 0;
    if (sim_mb) return feel_pace(a);
    uint64_t j = a->frames;
    if (j < sim_first + (uint64_t)(sim_K - 1)) return 0;
    uint64_t need = j - (uint64_t)(sim_K - 1);
    if (!sq[need % 512].known && a->pend.f) app_finish_frame(a); /* (K 2: the frame before, still on the GPU) */
    if (!sq[need % 512].known) return 0;
    double t0 = app_now(), until = sq[need % 512].disp;
    for (double now = t0; now < until; now = app_now()) {
        drive_pump(a, now), app_fence_peek(a); /* the driver's scheduled events reach SDL's queue at their time, as a device's would */
        double left = until - now;
        if (left > 1.2) SDL_Delay(1);
        else SDL_DelayPrecise((Uint64)(left * 1e6));
    }
    return app_now() - t0;
}
/* NAVFEEL present_mode mailbox: no swapchain wait, so the frames are paced here: a frame with input starts at most every
 * min(P / 2, 4 ms) (the newest finished frame shows at each vblank; a cap of one a period, not in phase with the vblanks, added
 * 4.7 ms of median latency on the simulated 120 Hz display: 13.9 against 9.2 ms; P / 2 at 60 Hz made an event wait up to
 * 8.3 ms); a frame of time alone (an eased zoom, a turn) one a period. Returns the ms waited. */
static double last_start;
double feel_pace(App *a) {
    double P = a->refresh_hz > 1 ? 1000.0 / a->refresh_hz : 0, t0 = app_now();
    double until = last_start + (a->input_t ? fmin(P / 2, 4.0) : P) - 0.25;
    if (P > 0)
        for (double now = t0; now < until; now = app_now()) {
            drive_pump(a, now), app_fence_peek(a);
            double left = until - now;
            if (left > 1.2) SDL_Delay(1);
            else SDL_DelayPrecise((Uint64)(left * 1e6));
        }
    last_start = app_now();
    return last_start - t0;
}
/* a window: a swapchain acquire that waited returned near a vblank (the compositor released an image) */
void feel_acquired(App *a, double t_before, double t_after) {
    if (a->sim_hz > 0) return;
    if (t_after - t_before > 1.0) vbl_phase = t_after;
}
/* when the frame done at t1 shows: simulated, else estimated on the vblank grid the acquires showed (FIFO) */
static double present_at(App *a, uint64_t seq, double t1) {
    if (a->sim_hz > 0) {
        sim_ready(seq, t1);
        return sq[seq % 512].disp;
    }
    if (!(a->refresh_hz > 1) || !vbl_phase) return t1;
    double P = 1000.0 / a->refresh_hz, d = vbl_phase + ceil((t1 + 0.5 - vbl_phase) / P) * P;
    if (d < last_disp + P * 0.5) d = last_disp + P;
    last_disp = d;
    return d;
}

/* ---------------------------------------------------------------- NAVFEEL2: just in time ---------------------------------------------------------------- */
static double gpu_ema, cpu_ema, gpu_last, gpu_prev_done;
/* nav_jit (on): while the view moves and the GPU is the bound, the next frame's input is read when the frame on the GPU is
 * about to end (its expected end less the CPU's own time and 1 ms), not as soon as it was submitted: the frame waited for it
 * anyway (frames in flight), and the camera it draws is that much newer. Returns the ms waited. */
double feel_jit(App *a) {
    if (!a->moving || !a->pend.f || a->pend.t_seen || !(gpu_ema > 0) || nset_num("nav_jit", 1) == 0) return 0;
    double t0 = app_now(), until = a->pend.t_submit + gpu_ema - cpu_ema - 1.0;
    if (until - t0 > 50) until = t0 + 50;
    for (double now = t0; now < until && !a->pend.t_seen; now = app_now()) {
        drive_pump(a, now), app_fence_peek(a);
        double left = until - now;
        if (left > 1.2) SDL_Delay(1);
        else SDL_DelayPrecise((Uint64)(left * 1e6));
    }
    return app_now() - t0;
}
/* NAVFEEL2: a slow frame inside a gesture (more than 2 refreshes from its start to its end, or a hitch), one line in the session
 * log (at most FRAME_LINES): where its time went */
static void frame_line(App *a, const Pend *p, double t1, double pres, int hitch) {
    if (nframe_lines >= FRAME_LINES) return;
    nframe_lines++;
    int kb = p->gest ? gkinds[p->gest % 64] : 0, k = 1;
    while (k < FG_N - 1 && !(kb & 1 << k)) k++;
    uint64_t un, ub;
    nv_tiles_upload_totals(&un, &ub);
    nv_render_stats rs = nv_render_get_stats(a->r);
    slog("frame %llu (%s%s): input -> present %.1f ms; before its start %.1f ms; display wait / pace / just in time %.1f, logic %.1f, UI %.1f, 3D record %.1f, "
         "UI record %.1f, the previous frame's fence %.1f, GPU %.1f ms (submit -> end); %llu triangles; tiles resident %+d; %llu uploads (%.1f MB) while on the GPU; "
         "cut %.1f px, budget %llu triangles; 3D %ux%u px%s",
         (unsigned long long)p->seq, kb ? GK[k] : "?", hitch ? ", a hitch" : ", slow", p->input_t > 0 ? pres - p->input_t : -1.0,
         p->input_t > 0 ? p->t0 - p->input_t : 0.0, p->st[1], p->st[0], p->st[2], p->st[3], p->st[4], p->fence_wait, t1 - p->t_submit,
         (unsigned long long)p->tris, (int)rs.tiles_resident - (int)p->tiles_res, (unsigned long long)(un - p->up_n), (ub - p->up_b) / 1048576.0, p->cut,
         (unsigned long long)p->tri_live, a->vpw, a->vph, budget_changed ? "; the budget changed at it" : "");
}

/* ---------------------------------------------------------------- frames: recorded, done ---------------------------------------------------------------- */
static nv_camera prev3d;
static int have_prev3d;
static FILE *tl;
/* the frame about to be submitted: what the timeline and the gesture need of it */
void feel_pend(App *a, Pend *p, int drew3d, double acq_wait) {
    p->seq = a->frames, p->gest = a->moving ? a->g_kind : 0, p->acq_wait = acq_wait; /* (the still frame after it is not the gesture's) */
    p->camchg = drew3d && (!have_prev3d || memcmp(&prev3d, &a->cam, sizeof a->cam));
    p->stale = !drew3d && a->screen_kind == SCR_MAIN && a->show == SHOW_VIEW && a->r && have_prev3d && memcmp(&prev3d, &a->cam, sizeof a->cam);
    p->mx = a->mouse_x, p->my = a->mouse_y, p->yaw = a->cam.yaw, p->pitch = a->cam.pitch, p->dist = a->cam.dist;
    p->cut = a->cut_live, p->tri_live = a->tri_live, p->t_late = a->t_late;
    nv_tiles_upload_totals(&p->up_n, &p->up_b);
    p->tiles_res = a->r ? nv_render_get_stats(a->r).tiles_resident : 0;
    if (drew3d) prev3d = a->cam, have_prev3d = 1;
}
static void frame_line(App *a, const Pend *p, double t1, double pres, int hitch);
void feel_frame_done(App *a, const Pend *p, double t1) {
    double pres = present_at(a, p->seq, t1);
    int hitch = 0;
    double P = a->refresh_hz > 1 ? 1000.0 / a->refresh_hz : 0;
    double lat = p->input_t > 0 ? pres - p->input_t : -1;
    if (g.ended && p->gest != g.id) g_finish(a);
    if (p->gest && p->gest == g.id) {
        if (p->drew3d) {
            g.n3d++, g.nstill += !p->moving;
            if (p->camchg && g.last_present > 0) {
                double iv = pres - g.last_present;
                /* NAVFEEL2: a gap of more than a refresh and a half is a hitch when this frame's input was there before the last
                 * frame showed (it waited across the gap), else a pause (no input: nothing to draw) */
                if (P > 0 && iv > 1.5 * P && !(p->input_t > 0 && p->input_t <= g.last_present)) g.npause++, g.long_pause = fmax(g.long_pause, iv);
                else {
                    if (g.nivl < 4096) g.ivl[g.nivl++] = (float)iv;
                    if (P > 0 && iv > 1.5 * P) {
                        int m = (int)floor(iv / P + 0.5) - 1;
                        g.nhitch++, g.missed += m > 0 ? m : 0, hitch = 1;
                    }
                }
            }
            if (p->camchg) g.last_present = pres;
            if (p->cut != g.cut1 && p->moving) g.cut1 = p->cut;
        } else g.nui++, g.nstale += p->stale;
        if (lat >= 0 && g.nlat < 4096) g.lat[g.nlat++] = (float)lat;
        if (P > 0 && p->drew3d && (hitch || t1 - p->t0 > 2 * P)) frame_line(a, p, t1, pres, hitch);
    }
    budget_changed = 0;
    gpu_last = t1 - (p->t_submit > gpu_prev_done ? p->t_submit : gpu_prev_done), gpu_prev_done = t1;
    if (p->drew3d && p->moving && p->t_late > 0) { /* NAVFEEL2 nav_jit's estimates: the GPU's own time, the CPU from the input to the submit */
        double c = p->t_submit - p->t_late;
        gpu_ema = gpu_ema > 0 ? gpu_ema * 0.8 + gpu_last * 0.2 : gpu_last, cpu_ema = cpu_ema > 0 ? cpu_ema * 0.8 + c * 0.2 : c;
    }
    if (a->flog && a->out_dir) { /* the driver's run: the timeline, one row a frame */
        if (!tl) {
            char path[1200];
            snprintf(path, sizeof path, "%s/timeline.csv", a->out_dir);
            tl = fopen(path, "w");
            if (tl) fprintf(tl, "seq,t_start,kind,gesture,gkinds,camchg,stale,input_t,acq_wait,cpu_ms,record_ms,gpu_ms,t_submit,t_ready,t_present,vblank,latency_ms,triangles,cut,tri_live,mx,my,yaw,pitch,dist\n");
        }
        if (tl) {
            double base = a->t_start;
            fprintf(tl, "%llu,%.3f,%s,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%lld,%.3f,%llu,%.2f,%llu,%.2f,%.2f,%.9f,%.9f,%.3f\n", (unsigned long long)p->seq, p->t0 - base,
                    p->drew3d ? (p->moving ? "moving" : "still") : "ui", p->gest, p->gest ? gkinds[p->gest % 64] : 0, p->camchg, p->stale, p->input_t > 0 ? p->input_t - base : -1.0, p->acq_wait,
                    p->t_submit - p->t0, p->st[3] + p->st[4], t1 - p->t_submit, p->t_submit - base, t1 - base, pres - base,
                    P > 0 && a->sim_hz > 0 ? (long long)floor((pres - sim_t0) / P + 0.5) : -1LL, lat, (unsigned long long)p->tris, p->cut, (unsigned long long)p->tri_live, p->mx, p->my,
                    p->yaw, p->pitch, p->dist);
        }
    }
}
void feel_close(void) {
    if (tl) fclose(tl), tl = NULL;
}

/* ---------------------------------------------------------------- the moving budget (budget_window) ---------------------------------------------------------------- */
static float bw[64];
static int nbw, nlow;
static double last_done;
/* 1 when it decided (the caller's per-frame controller is not run) */
int feel_budget(App *a, const Pend *p, double t1, uint64_t drawn) {
    int win = (int)nset_num("budget_window", 6);
    double gpu = t1 - (p->t_submit > last_done ? p->t_submit : last_done);
    last_done = t1;
    if (win <= 1) return 0;
    if (win > 64) win = 64;
    if (!(p->drew3d && p->moving && a->adaptive && a->moving_fps > 0)) {
        if (!a->moving) nbw = 0, nlow = 0;
        return 1;
    }
    double cpu = p->st[0] + p->st[2] + p->st[3] + p->st[4]; /* the frame's own CPU (no swapchain wait) */
    bw[nbw++] = (float)(gpu > cpu ? gpu : cpu);
    if (nbw < win) return 1;
    double c = pctf(bw, nbw, 0.75), target = 1000.0 / a->moving_fps;
    nbw = 0;
    int changed = 0;
    if (c > target * 0.85) {
        nlow = 0;
        if (a->cut_live < 16) a->cut_live = a->cut_live < 1 ? 1 : a->cut_live * 1.5f, changed = 1;
        if (a->use_tiles) {
            uint64_t t = drawn * 7 / 10 > 500000 ? drawn * 7 / 10 : 500000;
            if (t != a->tri_live) a->tri_live = t, changed = 1;
        }
    } else if (c < target * 0.5) {
        if (++nlow >= 2) {
            nlow = 0;
            if (a->cut_live > a->moving_cut) a->cut_live = a->cut_live / 1.5f < a->moving_cut ? a->moving_cut : a->cut_live / 1.5f, changed = 1;
            if (a->use_tiles && a->tri_live) a->tri_live = a->tri_live * 3 / 2 > drawn * 4 ? 0 : a->tri_live * 3 / 2, changed = 1;
        }
    } else nlow = 0;
    if (changed && p->gest == g.id) g.changes++;
    budget_changed |= changed;
    return 1;
}

/* ---------------------------------------------------------------- the report's block ---------------------------------------------------------------- */
void feel_report(App *a, Buf *b) {
    char t[400];
    snprintf(t, sizeof t, "navigation: nav_cadence %s, nav_jit %s, cube_drag_mode %s, nav_late_input %s, nav_hold_ms %.0f, nav_smoothing_ms %.0f, nav_inertia_ms %.0f, budget_window %.0f, frames_in_flight %d, anim_ms %.0f\n",
             feel_cadence() ? "on" : "off", nset_num("nav_jit", 1) ? "on" : "off", nset_get("cube_drag_mode") && !strcmp(nset_get("cube_drag_mode"), "\"pointer\"") ? "pointer" : "press",
             feel_late() ? "on" : "off", feel_hold_ms(), nset_num("nav_smoothing_ms", 100), nset_num("nav_inertia_ms", 0),
             nset_num("budget_window", 6), a->in_flight, nset_num("anim_ms", 300));
    buf_puts(b, t);
    snprintf(t, sizeof t, "  gestures: %d; hitches %d (vblanks missed %d), pauses %d, frames with a stale 3D %d, still frames inside %d, worst cadence with input waiting %.1f ms; slow frames logged %d\n",
             gtot.n, gtot.hitches, gtot.missed, gtot.pauses, gtot.stale, gtot.still, gtot.worst_ivl, nframe_lines);
    buf_puts(b, t);
    for (int i = nglog > 8 ? nglog - 8 : 0; i < nglog; i++) buf_puts(b, "  "), buf_puts(b, glog[i % 8]), buf_puts(b, "\n");
}

/* ---------------------------------------------------------------- the driver's device: events at their own times ---------------------------------------------------------------- */
static struct { double t; SDL_Event e; } gq[8192];
static int gq_n, gq_i;
void feel_gen_add(double t, const SDL_Event *e) {
    if (gq_n < 8192) gq[gq_n].t = t, gq[gq_n].e = *e, gq_n++;
}
int feel_gen_left(void) { return gq_n - gq_i; }
void feel_gen_reset(void) { gq_n = gq_i = 0; }
/* the events due by now pushed, each stamped with its own time (SDL's clock: the input's latency counts from it) */
void feel_gen_pump(App *a, double now, double sdl_base) {
    (void)a;
    while (gq_i < gq_n && gq[gq_i].t <= now) {
        SDL_Event e = gq[gq_i].e;
        double ts = gq[gq_i].t - sdl_base;
        e.common.timestamp = ts > 0 ? (Uint64)(ts * 1e6) : 0;
        SDL_PushEvent(&e);
        gq_i++;
    }
}
