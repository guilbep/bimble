/* The native app's scripted driver (ticket NUI1; spike NAT2's orbit-zoom preset): a script of steps,
 * one a line, run against the real app (offscreen): events are pushed into SDL's queue at their time
 * and go through the same path as a user's (the UI backend, then the view).
 *
 *   bimble --offscreen --script <file> --out <dir> [file]      (or --preset orbit-zoom)
 *
 * Steps (positions are fractions of the 3D view, 0..1; world points in mm):
 *   wait complete | wait <ms> | frames <n>        open done and every link drawn / a pause / n frames
 *   press fx fy | moveto fx fy ms | release         a held left drag (3 px events at 60 Hz)
 *   drag fx0 fy0 fx1 fy1 ms | rdrag ...             a drag (left: orbit; right: pan)
 *   click fx fy | rclick fx fy | wheel fx fy n      a left click (pick), right click, n wheel steps
 *   click_world x y z                               a click where that world point is on screen
 *   key <name> [ctrl] [shift] | action <name>       a key of the key table / an action (as the ribbon)
 *   open <path> | link_folder <path> | lang en|fr   File > Open, Link this folder, the language button
 *   eye <link name> on|off                          a link's eye
 *   shot <file.png> | report <file.txt>             the window's picture / the Performance report
 *   copy_report                                     Performance › Copy (the clipboard, and a file: its path checked)
 *   box_handle <face> <dx> <dy> <ms>                a drag of the section box's handle on that face (0 -x .. 5 +z), found where it is
 *                                                   drawn, by (dx, dy) logical px
 *   expect_box_moved <face> <mm>                    that face moved by at least mm since the last box_handle
 *   ctrl_click_world x y z | expect_nselected <n>     a Ctrl-click (the selection grows) / how many are selected
 *   expect_selected <GlobalId> | expect_link <name> | expect_none
 *   expect_measure <mm> <tol> | expect_hidden <n> | expect_parts <n> | expect_text <key> <text>
 *   swheel fx fy dx dy [ctrl] | pinch scale        NUI3: a touchpad's smooth scroll (pans; with Ctrl zooms), its pinch
 *   drop <path> | expect_title <text>               NUI3: a file or folder dropped on the window; the window's title
 *   expect_cam zoomed|panned                        NUI3: since the last swheel or pinch
 *   box_numbers x0 y0 z0 x1 y1 z1 | expect_box_top m   NUI3: the section box by numbers (metres, the project's frame)
 *   ids_ref | tiles_reset                           NUI3: the elements a frame shows kept; every tile released, then each
 *                                                   frame until they all show again ("drive: correct: ... ms")
 *   cube face|home|fit                              NUI4: a click on the view cube (the face nearest the eye), Home, Fit all
 *   NAVCUBE (the view cube and the navigation, test/native_viewcube_test.mjs):
 *   cam yaw pitch                                   the camera's angles (radians; yaw: the cube's, project north added)
 *   cube_click dx dy dz | hover_cube dx dy dz        a click on / the pointer over that target's cell (its centre where drawn)
 *   cube_drag dx dy dz ddx ddy ms | ring_drag N|E|S|W ddx ddy ms   a drag from that cell / that compass letter (logical px)
 *   cube_button home|fit|fit_selection | hover fx fy | dblclick fx fy   a button under the cube; the pointer there; a double-click
 *   wait_anim | expect_cube_view dx dy dz | expect_cam_delta dyaw dpitch tol | expect_home | expect_fitted
 *   expect_no_pick | expect_some_selected | expect_cube_hover dx dy dz|none | expect_cube | expect_no_cube
 *   cube_cell dx dy dz | cube_rect                  "drive: cube_cell d x y" / "drive: cube_rect x y w h" (device px of a shot)
 *   key left|right|up|down|pageup|pagedown|home|plus|minus [shift]   the navigation's keys (the key table's effects)
 *   walk_hold <key> ms | walk_look dx dy | expect_walk on|off | cam_mark | expect_walk_suspended n   walk mode (G)
 *   expect_through | zoom_sky fx fy                 the last zoom_flick went through its surface / a notch over nothing stays finite
 *   zoom_flick fx fy n dy ms lo hi                  n scrolls of dy over ms: distance to the pointer's point after / before in [lo, hi]
 *   wheel_keep fx fy n | pinch_keep fx fy scale     n wheel steps / a pinch there: the world point under the pointer stays (+-1 px)
 *   expect_fit_selection | expect_orbit_from geometry|selection|target   the camera fitted to the selection / the last orbit's pivot
 *   orbit_keep fx0 fy0 fx1 fy1 ms | pan_keep ...    a left drag (its pivot keeps its pixel) / a right drag (the grabbed point
 *                                                   follows the cursor), +-1 px every frame
 *   theme <id> | flat on|off                        a theme of themes.json; the plan's navigation without a plan (pictures)
 *   fit_far | expect_fit_left n                     NUI4: the far link left out of the fit fitted alone / links left out
 *   expect_origin_near <link>                         WINAPP: that link within 1 km of the scene origin (its f32 steps fine)
 *   log_pick                                        NUI4: "drive: pick <id> <link> quick <n>" (the quick picks so far)
 *   NAVFEEL (test/native_feel_test.mjs; with --display-hz, timeline.csv):
 *   feel_drag cube dx dy dz | ring N | orbit fx fy | pan fx fy, then ddx ddy ms hz [run_ms rest_ms]   a drag whose events come
 *                                                   at a device's rate and own times (pushed when due, also during the display's
 *                                                   wait); with run_ms rest_ms the hand rests (button held) after each run
 *   feel_wheel fx fy n every_ms [dy] | wait_gen     n wheel events there / until every scheduled event is pushed
 *   print_cam [tag]                                 "drive: cam tag tx ty tz yaw pitch dist ortho_h" (17 digits)
 *   quit
 * Out: <dir>/frames.csv (t_ms, kind, frame_ms, ui_ms, triangles, draws), inputs.csv (t_ms, what,
 * app_ms: event -> the frame's UI and core work done, frame_ms: event -> that frame's GPU fence),
 * memory.csv, summary.md, and each expectation's line on stderr ("drive: ok ..." / "drive: FAIL ..."). */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "ui.h"
#include "viewcube.h"

static const char PRESET_ORBIT_ZOOM[] = /* the spike's gesture: the numbers compare with NAT2's table */
    "wait complete\nwait 300\nshot first.png\npress 0.35 0.5\nmoveto 0.60 0.5 3000\nwheel 0.5 0.5 1\nwait 100\nwheel 0.5 0.5 1\nwait 100\n"
    "wheel 0.5 0.5 1\nwait 100\nwheel 0.5 0.5 1\nwait 100\nwheel 0.5 0.5 1\nwait 100\nwheel 0.5 0.5 -1\nwait 100\nwheel 0.5 0.5 -1\nwait 100\n"
    "wheel 0.5 0.5 -1\nwait 100\nwheel 0.5 0.5 -1\nwait 100\nwheel 0.5 0.5 -1\nwait 100\nrelease\nwait 1000\nshot still.png\nclick 0.5 0.5\n"
    "frames 3\nshot picked.png\ndrag 0.4 0.5 0.55 0.5 1000\nwait 300\nreport report.txt\nquit\n";

static int fails;
static double step_t0 = -1, last_ev, press_x, press_y, cur_x, cur_y;
static int frames_left, held;
static double t_first_input;
static double box_before[2];
static nv_camera cam_before;

static void outpath(App *a, char *o, size_t n, const char *name) {
    if (name[0] == '/') snprintf(o, n, "%s", name);
    else snprintf(o, n, "%s/%s", a->out_dir ? a->out_dir : ".", name);
}

static int parse(App *a, const char *text) {
    const char *p = text;
    int cap = 64;
    a->steps = calloc((size_t)cap, sizeof *a->steps);
    while (*p && a->steps) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char line[600];
        snprintf(line, sizeof line, "%.*s", (int)(n < 599 ? n : 599), p);
        p = e ? e + 1 : p + n;
        char *h = strchr(line, '#');
        if (h && (h == line || h[-1] == ' ')) *h = 0;
        char *c = line;
        while (*c == ' ' || *c == '\t') c++;
        if (!*c) continue;
        if (a->nsteps == cap) {
            Step *ns = realloc(a->steps, (size_t)(cap *= 2) * sizeof *ns);
            if (!ns) return -1;
            a->steps = ns;
        }
        Step *s = &a->steps[a->nsteps++];
        memset(s, 0, sizeof *s);
        sscanf(c, "%23s", s->op);
        const char *rest = c + strlen(s->op);
        while (*rest == ' ') rest++;
        snprintf(s->arg, sizeof s->arg, "%s", rest);
    }
    return a->steps ? 0 : -1;
}

int drive_setup(App *a) {
    if (a->out_dir) {
        char dir[1100];
        snprintf(dir, sizeof dir, "%s", a->out_dir);
        for (char *q = dir + 1; *q; q++) if (*q == '/') *q = 0, mkdir(dir, 0755), *q = '/';
        mkdir(dir, 0755);
    }
    char pth[1200];
    outpath(a, pth, sizeof pth, "frames.csv");
    a->flog = fopen(pth, "w");
    outpath(a, pth, sizeof pth, "inputs.csv");
    a->ilog = fopen(pth, "w");
    outpath(a, pth, sizeof pth, "memory.csv");
    a->mlog = fopen(pth, "w");
    if (!a->flog || !a->ilog || !a->mlog) { fprintf(stderr, "bimble: cannot write in %s\n", a->out_dir ? a->out_dir : "."); return -1; }
    fprintf(a->flog, "t_ms,kind,frame_ms,ui_ms,triangles,draws,tiles,logic_ms,acquire_ms,uibuild_ms,rec3d_ms,recui_ms,gpu_ms,missing,ties,missing_small,interval_ms\n");
    fprintf(a->ilog, "t_ms,what,app_ms,frame_ms," INPUT_SPLIT_HEAD "\n");
    fprintf(a->mlog, "t_ms,rss_mb,gpu_mb,anon_mb,file_mb\n");
    if (a->preset) {
        if (strcmp(a->preset, "orbit-zoom")) { fprintf(stderr, "bimble: preset %s unknown (orbit-zoom)\n", a->preset); return -1; }
        return parse(a, PRESET_ORBIT_ZOOM);
    }
    FILE *f = fopen(a->script, "rb");
    if (!f) { fprintf(stderr, "bimble: cannot read %s\n", a->script); return -1; }
    char *buf = malloc(1 << 20);
    size_t n = buf ? fread(buf, 1, (1 << 20) - 1, f) : 0;
    fclose(f);
    if (!buf) return -1;
    buf[n] = 0;
    int rc = parse(a, buf);
    free(buf);
    return rc;
}

static void vxy(App *a, float fx, float fy, float *x, float *y) { *x = a->vx + fx * a->vw, *y = a->vy + fy * a->vh; }

static void push_mouse(App *a, Uint32 type, float x, float y, float wheel, int button) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    SDL_WindowID wid = SDL_GetWindowID(a->win);
    if (type == SDL_EVENT_MOUSE_MOTION) {
        e.motion.windowID = wid, e.motion.x = x, e.motion.y = y, e.motion.state = held ? SDL_BUTTON_LMASK : 0;
        e.motion.xrel = (float)(x - cur_x), e.motion.yrel = (float)(y - cur_y);
    } else if (type == SDL_EVENT_MOUSE_WHEEL) e.wheel.windowID = wid, e.wheel.y = wheel, e.wheel.mouse_x = x, e.wheel.mouse_y = y, e.wheel.integer_y = (int)wheel;
    else e.button.windowID = wid, e.button.button = (Uint8)button, e.button.x = x, e.button.y = y, e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.clicks = 1;
    cur_x = x, cur_y = y;
    SDL_PushEvent(&e);
}

static void push_key(App *a, SDL_Keycode k, SDL_Keymod mod) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(a->win), e.key.key = k, e.key.mod = mod, e.key.down = true;
    e.key.scancode = SDL_GetScancodeFromKey(k, NULL); /* NAVCUBE: walk mode reads scancodes (W A S D where they are) */
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP, e.key.down = false;
    SDL_PushEvent(&e);
}

/* a key's name as the key step spells it: a letter, escape, delete; NAVCUBE: left right up down pageup pagedown home plus minus */
static SDL_Keycode key_code(const char *k) {
    static const struct { const char *n; SDL_Keycode c; } N[] = {{"escape", SDLK_ESCAPE}, {"delete", SDLK_DELETE}, {"left", SDLK_LEFT}, {"right", SDLK_RIGHT},
        {"up", SDLK_UP}, {"down", SDLK_DOWN}, {"pageup", SDLK_PAGEUP}, {"pagedown", SDLK_PAGEDOWN}, {"home", SDLK_HOME}, {"plus", SDLK_PLUS}, {"minus", SDLK_MINUS}};
    for (size_t i = 0; i < sizeof N / sizeof *N; i++) if (!strcmp(k, N[i].n)) return N[i].c;
    return (SDL_Keycode)(unsigned char)k[0];
}

static void expect(App *a, int ok, const char *what) {
    fprintf(stderr, "drive: %s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) fails++, a->fails++;
}

static int world_xy(App *a, const char *arg, float *x, float *y) {
    double w[3], q[2];
    if (sscanf(arg, "%lf %lf %lf", &w[0], &w[1], &w[2]) != 3) return 0;
    for (int i = 0; i < 3; i++) w[i] -= a->origin0[i];
    if (!nv_cam_project(&a->cam, w, a->vw, a->vh, q)) return 0;
    *x = a->vx + (float)q[0], *y = a->vy + (float)q[1];
    return 1;
}

/* ---- NAVCUBE's steps ---- */
static uint32_t sel_before;
static int picks_before, nav_done, nav_phase;
static double nav_world[3], nav_dev, nav_t;
static float nav_x0, nav_y0, nav_x1, nav_y1;
static int dirs3(const char *arg, int d[3]) { return sscanf(arg, "%d %d %d", &d[0], &d[1], &d[2]) == 3; }
static double ang_diff(double a, double b) { return fabs(remainder(a - b, 2 * NV_PI)); }
/* the world point (scene mm) on screen (window px); 0 behind the eye */
static int scr(App *a, const double p[3], double *x, double *y) {
    double q[2];
    if (!nv_cam_project(&a->cam, p, a->vw, a->vh, q)) return 0;
    *x = a->vx + q[0], *y = a->vy + q[1];
    return 1;
}
static int fitted_now(App *a) { /* the camera is where Fit all puts it (target and distance) */
    nv_camera keep = a->cam;
    int anim = a->anim_on;
    app_fit(a);
    nv_camera fit = a->cam;
    a->cam = keep, a->anim_on = anim;
    double dt = 0;
    for (int i = 0; i < 3; i++) dt = fmax(dt, fabs(fit.target[i] - keep.target[i]));
    return dt <= 1e-3 * fmax(1, fit.dist) && fabs(fit.dist - keep.dist) <= 1e-6 * fit.dist;
}
/* NAVFEEL: a device's events scheduled at their own times (feel.c's generator: pushed when due, even during the simulated
 * display's wait, stamped with their time) */
static void gen_mouse(App *a, double t, Uint32 type, float x, float y, int button, float wheel) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    SDL_WindowID wid = SDL_GetWindowID(a->win);
    if (type == SDL_EVENT_MOUSE_MOTION) e.motion.windowID = wid, e.motion.x = x, e.motion.y = y, e.motion.state = SDL_BUTTON_LMASK;
    else if (type == SDL_EVENT_MOUSE_WHEEL) e.wheel.windowID = wid, e.wheel.y = wheel, e.wheel.mouse_x = x, e.wheel.mouse_y = y, e.wheel.integer_y = (int)wheel;
    else e.button.windowID = wid, e.button.button = (Uint8)button, e.button.x = x, e.button.y = y, e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.clicks = 1;
    feel_gen_add(t, &e);
}
static int feel_step(App *a, const char *op, const char *arg, double now) {
    char what[300];
    if (!strcmp(op, "feel_drag")) { /* feel_drag cube dx dy dz | ring N | orbit fx fy | pan fx fy, then ddx ddy ms hz: a held drag by
                                     * (ddx, ddy) logical px over ms, a motion event every 1000/hz ms (a device's rate) */
        char kind[16] = "";
        float x = 0, y = 0, ddx = 0, ddy = 0, fx = 0, fy = 0;
        double ms = 1000, hz = 125, run_ms = 0, rest_ms = 0; /* run_ms rest_ms: the hand rests rest_ms after each run_ms of motion */
        int d[3] = {0, 0, 0}, ok = 0;
        sscanf(arg, "%15s", kind);
        const char *r = arg + strlen(kind);
        if (!strcmp(kind, "cube")) ok = sscanf(r, "%d %d %d %f %f %lf %lf %lf %lf", &d[0], &d[1], &d[2], &ddx, &ddy, &ms, &hz, &run_ms, &rest_ms) >= 6 && nav_cube_cell(a, d, &x, &y);
        else if (!strcmp(kind, "ring")) {
            char L = 0;
            const char *c = NULL;
            ok = sscanf(r, " %c %f %f %lf %lf %lf %lf", &L, &ddx, &ddy, &ms, &hz, &run_ms, &rest_ms) >= 4 && (c = strchr("NESW", L)) && nav_letter_at(a, (int)(c - "NESW"), &x, &y);
        } else if (!strcmp(kind, "orbit") || !strcmp(kind, "pan")) ok = sscanf(r, "%f %f %f %f %lf %lf %lf %lf", &fx, &fy, &ddx, &ddy, &ms, &hz, &run_ms, &rest_ms) >= 5, vxy(a, fx, fy, &x, &y);
        if (!ok || !(hz > 0) || !(ms > 0)) { snprintf(what, sizeof what, "feel_drag %s: not understood or not shown", arg); expect(a, 0, what); return 1; }
        int btn = !strcmp(kind, "pan") ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        double t = now + 5, every = 1000.0 / hz;
        cam_before = a->cam, sel_before = a->selected, picks_before = a->npick_asked;
        feel_gen_reset();
        gen_mouse(a, t, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        gen_mouse(a, t + 0.5, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, btn, 0);
        int n = (int)ceil(ms / every);
        double shift = 0; /* the rests so far: the hand holds the button still */
        for (int i = 1; i <= n; i++) {
            double k = (double)i / n;
            if (run_ms > 0 && rest_ms > 0 && i > 1 && fmod((i - 1) * every, run_ms) + every > run_ms && fmod((i - 1) * every, run_ms) <= run_ms) shift += rest_ms;
            gen_mouse(a, t + 0.5 + i * every + shift, SDL_EVENT_MOUSE_MOTION, x + (float)(ddx * a->scale * k), y + (float)(ddy * a->scale * k), 0, 0);
        }
        gen_mouse(a, t + 1 + n * every + shift, SDL_EVENT_MOUSE_BUTTON_UP, x + ddx * a->scale, y + ddy * a->scale, btn, 0);
        fprintf(stderr, "drive: feel_drag %s from (%.1f, %.1f): %d moves at %.0f Hz over %.0f ms\n", kind, x, y, n, hz, ms);
        return 1;
    }
    if (!strcmp(op, "feel_wheel")) { /* feel_wheel fx fy n every_ms [dy]: n wheel events there */
        float fx = 0.5f, fy = 0.5f, x, y, dy = 1;
        int n = 1;
        double every = 100;
        sscanf(arg, "%f %f %d %lf %f", &fx, &fy, &n, &every, &dy);
        vxy(a, fx, fy, &x, &y);
        feel_gen_reset();
        gen_mouse(a, now + 1, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        for (int i = 0; i < n && i < 4000; i++) gen_mouse(a, now + 5 + i * every, SDL_EVENT_MOUSE_WHEEL, x, y, 0, dy);
        return 1;
    }
    if (!strcmp(op, "wait_gen")) return feel_gen_left() == 0 ? 1 : 0;
    if (!strcmp(op, "print_cam")) { /* the camera's exact numbers (two runs compared by the test) */
        fprintf(stderr, "drive: cam %s %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n", arg[0] ? arg : "-", a->cam.target[0], a->cam.target[1], a->cam.target[2], a->cam.yaw, a->cam.pitch,
                a->cam.dist, a->cam.ortho_h);
        return 1;
    }
    return -1;
}

/* 1 when op is one of these steps; nav_done: the step is done */
static int nav_step(App *a, const char *op, const char *arg, double now) {
    char what[400];
    int d[3];
    float x, y, fx, fy, fx1, fy1, ddx = 0, ddy = 0;
    double ms = 0;
    nav_done = 1;
    { int r = feel_step(a, op, arg, now); if (r >= 0) { nav_done = r; return 1; } }
    if (!strcmp(op, "cam")) {
        double yaw, pitch;
        feel_cam_taken(a);
        if (sscanf(arg, "%lf %lf", &yaw, &pitch) == 2) a->cam.yaw = yaw + a->north, a->cam.pitch = pitch, a->anim_on = 0, a->dirty = 1;
        return 1;
    }
    if (!strcmp(op, "theme")) {
        static const char *const ID[] = {"grey", "dark", "light", "solarized-dark", "solarized-light", "high-contrast"};
        for (int k = 0; k < 6; k++) if (!strcmp(arg, ID[k])) theme_set(a, k);
        a->dirty = 1;
        return 1;
    }
    if (!strcmp(op, "flat")) { a->nav_flat = !strcmp(arg, "on"); return 1; }
    if (!strcmp(op, "wait_anim")) { nav_done = !a->anim_on && now - step_t0 > 20; return 1; }
    if (!strcmp(op, "hover")) {
        sscanf(arg, "%f %f", &fx, &fy), vxy(a, fx, fy, &x, &y);
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        return 1;
    }
    if (!strcmp(op, "cube_rect")) {
        float r[4], k = a->lw > 0 ? (float)a->pw / (float)a->lw : 1;
        if (!nav_cube_rect(a, r)) { expect(a, 0, "cube_rect: no navigation shown"); return 1; }
        fprintf(stderr, "drive: cube_rect %d %d %d %d\n", (int)lroundf(r[0] * k), (int)lroundf(r[1] * k), (int)lroundf(r[2] * k), (int)lroundf(r[3] * k));
        return 1;
    }
    if (!strcmp(op, "cube_cell") || !strcmp(op, "cube_click") || !strcmp(op, "hover_cube") || !strcmp(op, "cube_drag")) {
        if (!dirs3(arg, d) || !nav_cube_cell(a, d, &x, &y)) {
            snprintf(what, sizeof what, "%s %s: that target is not on the cube now", op, arg);
            expect(a, 0, what);
            return 1;
        }
        if (!strcmp(op, "cube_cell")) {
            float k = a->lw > 0 ? (float)a->pw / (float)a->lw : 1;
            fprintf(stderr, "drive: cube_cell %d %d %d %.1f %.1f\n", d[0], d[1], d[2], x * k, y * k);
            return 1;
        }
        if (!strcmp(op, "hover_cube")) { push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0); return 1; }
        if (!strcmp(op, "cube_click")) {
            cam_before = a->cam, sel_before = a->selected, picks_before = a->npick_asked;
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, SDL_BUTTON_LEFT);
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, x, y, 0, SDL_BUTTON_LEFT);
            return 1;
        }
        sscanf(arg, "%*d %*d %*d %f %f %lf", &ddx, &ddy, &ms);
    } else if (!strcmp(op, "ring_drag")) {
        const char *L = "NESW", *c = strchr(L, arg[0]);
        if (!arg[0] || !c || !nav_letter_at(a, (int)(c - L), &x, &y)) { expect(a, 0, "ring_drag: no compass letter there"); return 1; }
        sscanf(arg + 1, "%f %f %lf", &ddx, &ddy, &ms);
    }
    if (!strcmp(op, "cube_drag") || !strcmp(op, "ring_drag")) { /* a held drag from (x, y) by (ddx, ddy) logical px, 60 Hz */
        if (step_t0 == now) {
            cam_before = a->cam, sel_before = a->selected, picks_before = a->npick_asked;
            nav_x0 = x, nav_y0 = y;
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
            held = 1;
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, SDL_BUTTON_LEFT);
            last_ev = now, nav_done = 0;
            return 1;
        }
        nav_done = 0;
        if (now - last_ev >= 1000.0 / 60) {
            double k = ms > 0 ? (now - step_t0) / ms : 1;
            if (k > 1) k = 1;
            float px = nav_x0 + (float)(ddx * a->scale * k), py = nav_y0 + (float)(ddy * a->scale * k);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, px, py, 0, 0);
            last_ev = now;
            if (k >= 1) push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, px, py, 0, SDL_BUTTON_LEFT), held = 0, nav_done = 1;
        }
        return 1;
    }
    if (!strcmp(op, "dblclick")) {
        sscanf(arg, "%f %f", &fx, &fy), vxy(a, fx, fy, &x, &y);
        SDL_Event e;
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        for (int c = 1; c <= 2; c++)
            for (int up = 0; up < 2; up++) {
                memset(&e, 0, sizeof e);
                e.type = up ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.button.windowID = SDL_GetWindowID(a->win), e.button.button = SDL_BUTTON_LEFT, e.button.x = x, e.button.y = y, e.button.down = !up, e.button.clicks = (Uint8)c;
                SDL_PushEvent(&e);
            }
        return 1;
    }
    if (!strcmp(op, "expect_cube_view")) {
        double yaw, pitch;
        if (!dirs3(arg, d)) return 1;
        vc_orientation(d, &yaw, &pitch);
        yaw += a->north;
        snprintf(what, sizeof what, "the cube's target %d %d %d turned the camera to its view (yaw %.4f, pitch %.4f; got %.4f, %.4f)", d[0], d[1], d[2], yaw, pitch, a->cam.yaw, a->cam.pitch);
        expect(a, (fabs(pitch) > 1.5 || ang_diff(a->cam.yaw, yaw) < 1e-6) && fabs(a->cam.pitch - pitch) < 1e-6 && ang_diff(a->cam.yaw, yaw) < 1e-6, what);
        return 1;
    }
    if (!strcmp(op, "expect_no_pick")) {
        snprintf(what, sizeof what, "a press on the cube picked nothing (picks asked %d -> %d, selection %u -> %u)", picks_before, a->npick_asked, sel_before, a->selected);
        expect(a, a->npick_asked == picks_before && a->selected == sel_before && !a->pick_pending, what);
        return 1;
    }
    if (!strcmp(op, "expect_some_selected")) { expect(a, a->selected != 0, "an element is selected (the properties panel open)"); return 1; }
    if (!strcmp(op, "expect_cam_delta")) {
        double dy0 = 0, dp0 = 0, tol = 1e-3;
        sscanf(arg, "%lf %lf %lf", &dy0, &dp0, &tol);
        double dyaw = remainder(a->cam.yaw - cam_before.yaw, 2 * NV_PI), dp = a->cam.pitch - cam_before.pitch;
        snprintf(what, sizeof what, "the drag turned the camera by yaw %.4f, pitch %.4f (expected %.4f, %.4f +- %.4f; picks %d -> %d)", dyaw, dp, dy0, dp0, tol, picks_before, a->npick_asked);
        expect(a, fabs(dyaw - dy0) <= tol && fabs(dp - dp0) <= tol && a->npick_asked == picks_before, what);
        return 1;
    }
    if (!strcmp(op, "expect_cube_hover")) {
        int none = !strcmp(arg, "none");
        if (!none && !dirs3(arg, d)) return 1;
        snprintf(what, sizeof what, "the target under the pointer: %s (got %s %d %d %d)", arg, a->cube_hovered ? "" : "none", a->cube_hover[0], a->cube_hover[1], a->cube_hover[2]);
        expect(a, none ? !a->cube_hovered : a->cube_hovered && !memcmp(a->cube_hover, d, sizeof d), what);
        return 1;
    }
    if (!strcmp(op, "expect_cube") || !strcmp(op, "expect_no_cube")) {
        int st = nav_state(a), want = !strcmp(op, "expect_cube");
        snprintf(what, sizeof what, "%s (navigation state %d: 0 none, 1 Fit all alone, 2 the cube)", want ? "the view cube is shown (3D)" : "no view cube in a plan, Fit all there", st);
        expect(a, want ? st == 2 : st == 1, what);
        return 1;
    }
    if (!strcmp(op, "expect_home")) {
        snprintf(what, sizeof what, "Home: yaw -55 deg + north, pitch 28 deg, fitted (got %.4f, %.4f)", a->cam.yaw, a->cam.pitch);
        expect(a, ang_diff(a->cam.yaw, VC_HOME_YAW + a->north) < 1e-6 && fabs(a->cam.pitch - VC_HOME_PITCH) < 1e-6 && fitted_now(a), what);
        return 1;
    }
    if (!strcmp(op, "expect_fitted")) { expect(a, fitted_now(a), "the camera is fitted (Fit all's target and distance)"); return 1; }
    if (!strcmp(op, "expect_orbit_from")) {
        static const char *const K[3] = {"target", "geometry", "selection"};
        snprintf(what, sizeof what, "the last orbit turned about %s (got %s)", arg, K[a->orbit_from < 0 || a->orbit_from > 2 ? 0 : a->orbit_from]);
        expect(a, !strcmp(arg, K[a->orbit_from < 0 || a->orbit_from > 2 ? 0 : a->orbit_from]), what);
        return 1;
    }
    if (!strcmp(op, "expect_fit_selection")) {
        double lo[3], hi[3], c[3];
        int ok = nav_selection_box(a, lo, hi);
        for (int i = 0; ok && i < 3; i++) c[i] = (lo[i] + hi[i]) / 2, ok = fabs(c[i] - a->cam.target[i]) < 1;
        snprintf(what, sizeof what, "Fit selection: the camera's target at the selection's centre (%s: box %.0f %.0f %.0f .. %.0f %.0f %.0f scene mm, target %.0f %.0f %.0f, distance %.0f mm)",
                 a->sel_id, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], a->cam.target[0], a->cam.target[1], a->cam.target[2], a->cam.dist);
        expect(a, ok, what);
        return 1;
    }
    if (!strcmp(op, "expect_walk")) {
        int want = !strcmp(arg, "on");
        snprintf(what, sizeof what, "walk mode %s (got %s; %.1f m/s)", arg, a->walk_on ? "on" : "off", a->walk_speed / 1000);
        expect(a, a->walk_on == want, what);
        return 1;
    }
    if (!strcmp(op, "expect_walk_suspended")) { /* expect_walk_suspended n: letter shortcuts not run while walking, at least n */
        snprintf(what, sizeof what, "letter shortcuts suspended while walking: %d (at least %s); the camera kept (%s)", a->walk_suspended, arg,
                 memcmp(&a->cam, &cam_before, sizeof a->cam) ? "moved" : "kept");
        expect(a, a->walk_suspended >= atoi(arg) && !memcmp(&a->cam, &cam_before, sizeof a->cam), what);
        return 1;
    }
    if (!strcmp(op, "cam_mark")) { cam_before = a->cam; return 1; }
    if (!strcmp(op, "walk_hold")) { /* walk_hold <key> ms: hold that key, let go; the eye's move along the view's horizontal
                                     * direction, its right and up against the walk speed x ms (+-5 %) */
        static double e0[3], sp0, ms0;
        static SDL_Keycode kc;
        char k[16] = "";
        sscanf(arg, "%15s %lf", k, &ms);
        nav_done = 0;
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.key.windowID = SDL_GetWindowID(a->win);
        if (step_t0 == now) {
            kc = key_code(k), ms0 = ms, sp0 = a->walk_speed;
            nv_cam_eye(&a->cam, e0), cam_before = a->cam;
            e.type = SDL_EVENT_KEY_DOWN, e.key.key = kc, e.key.scancode = SDL_GetScancodeFromKey(kc, NULL), e.key.down = true;
            SDL_PushEvent(&e);
            nav_phase = 0;
            return 1;
        }
        if (nav_phase == 0 && now - step_t0 >= ms0) {
            e.type = SDL_EVENT_KEY_UP, e.key.key = kc, e.key.scancode = SDL_GetScancodeFromKey(kc, NULL), e.key.down = false;
            SDL_PushEvent(&e);
            nav_phase = 1;
        }
        if (nav_phase == 0 || now - step_t0 < ms0 + 400) return 1;
        double e1[3], d[3];
        nv_cam_eye(&a->cam, e1);
        for (int i = 0; i < 3; i++) d[i] = e1[i] - e0[i];
        double cy = cos(cam_before.yaw), sy = sin(cam_before.yaw);
        double fwd = -cy * d[0] - sy * d[1], right = -sy * d[0] + cy * d[1], up = d[2], want = sp0 * ms0 / 1000;
        double ax = kc == 'w' ? fwd : kc == 's' ? -fwd : kc == 'd' ? right : kc == 'a' ? -right : kc == 'e' ? up : -up;
        double other = kc == 'w' || kc == 's' ? hypot(right, up) : kc == 'a' || kc == 'd' ? hypot(fwd, up) : hypot(fwd, right);
        snprintf(what, sizeof what, "walk: %s held %.0f ms moved the eye %.0f mm its way (speed %.2f m/s x %.2f s = %.0f mm +- 5 %%; across it %.0f mm)", k, ms0, ax, sp0 / 1000, ms0 / 1000, want, other);
        expect(a, fabs(ax - want) <= 0.05 * want && other <= 0.02 * want, what);
        nav_done = 1;
        return 1;
    }
    if (!strcmp(op, "walk_look")) { /* walk_look dx dy: a left drag in walk mode: the eye stays, the yaw and pitch turn by 0.004 rad/px */
        static double e0[3];
        float ddx = 0, ddy = 0;
        sscanf(arg, "%f %f", &ddx, &ddy);
        nav_done = 0;
        if (step_t0 == now) {
            nv_cam_eye(&a->cam, e0), cam_before = a->cam;
            vxy(a, 0.5f, 0.5f, &nav_x0, &nav_y0);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0, nav_y0, 0, 0);
            held = 1;
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, nav_x0, nav_y0, 0, SDL_BUTTON_LEFT);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0 + ddx * a->scale, nav_y0 + ddy * a->scale, 0, 0);
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, nav_x0 + ddx * a->scale, nav_y0 + ddy * a->scale, 0, SDL_BUTTON_LEFT), held = 0;
            return 1;
        }
        if (now - step_t0 < 100) return 1;
        double e1[3];
        nv_cam_eye(&a->cam, e1);
        double moved = sqrt((e1[0] - e0[0]) * (e1[0] - e0[0]) + (e1[1] - e0[1]) * (e1[1] - e0[1]) + (e1[2] - e0[2]) * (e1[2] - e0[2]));
        double dyaw = remainder(a->cam.yaw - cam_before.yaw, 2 * NV_PI), dp = a->cam.pitch - cam_before.pitch;
        snprintf(what, sizeof what, "walk look: the eye stayed (moved %.3f mm), yaw %.4f (expected %.4f), pitch %.4f (expected %.4f)", moved, dyaw, -ddx * 0.004, dp, ddy * 0.004);
        expect(a, moved < 1 && fabs(dyaw + ddx * 0.004) < 1e-6 && fabs(dp - ddy * 0.004) < 1e-6, what);
        nav_done = 1;
        return 1;
    }
    if (!strcmp(op, "expect_through")) { /* the last zoom_flick's point is behind the eye now: the camera went through that surface */
        double e[3], f[3];
        nv_cam_eye(&a->cam, e);
        for (int i = 0; i < 3; i++) f[i] = a->cam.target[i] - e[i];
        double along = (nav_world[0] - e[0]) * f[0] + (nav_world[1] - e[1]) * f[1] + (nav_world[2] - e[2]) * f[2];
        snprintf(what, sizeof what, "the zoom went through the surface under the pointer (dolly steps %d; the point now %s the eye)", a->zoom_dollies, along < 0 ? "behind" : "in front of");
        expect(a, along < 0 && a->zoom_dollies > 0, what);
        return 1;
    }
    if (!strcmp(op, "zoom_sky")) { /* zoom_sky fx fy: one notch in over nothing (the sky): the camera moves at most 12 % of the last
                                     * pivot's depth, never towards infinity */
        static double e0[3], dep;
        double e[3];
        sscanf(arg, "%f %f", &fx, &fy);
        nav_done = 0;
        if (step_t0 == now) {
            vxy(a, fx, fy, &nav_x0, &nav_y0);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0, nav_y0, 0, 0);
            nav_phase = 0, nav_t = now;
            return 1;
        }
        if (nav_phase == 0) {
            if (!(a->probe_ok == 2 && a->probe_x == nav_x0 && a->probe_y == nav_y0)) {
                if (now - nav_t > 2000) expect(a, 0, "zoom_sky: something under the pointer (not the sky)"), nav_done = 1;
                return 1;
            }
            nv_cam_eye(&a->cam, e0), dep = a->zoom_depth;
            push_mouse(a, SDL_EVENT_MOUSE_WHEEL, nav_x0, nav_y0, 1, 0);
            nav_phase = 1, nav_t = now;
            return 1;
        }
        if (now - nav_t < 100 || feel_smoothing()) return 1; /* NAVFEEL: an eased zoom at its end */
        nv_cam_eye(&a->cam, e);
        double m = sqrt((e[0] - e0[0]) * (e[0] - e0[0]) + (e[1] - e0[1]) * (e[1] - e0[1]) + (e[2] - e0[2]) * (e[2] - e0[2]));
        snprintf(what, sizeof what, "a notch over the sky moved the camera %.0f mm (the last pivot's depth %.0f mm: at most 12 %% of its ray's length)", m, dep);
        expect(a, dep > 0 && m > 0 && m <= 0.125 * dep * 1.6, what);
        nav_done = 1;
        return 1;
    }
    if (!strcmp(op, "zoom_flick")) { /* zoom_flick fx fy n dy ms lo hi: n scroll events of dy (fractional: a touchpad's) over ms
                                       * there; the distance to the point under the pointer after / before within [lo, hi] */
        static int sent, nn;
        static double d0, every;
        float dy = 0;
        double lo = 0, hi = 1e9;
        sscanf(arg, "%f %f %d %f %lf %lf %lf", &fx, &fy, &nn, &dy, &ms, &lo, &hi);
        nav_done = 0;
        double e[3];
        if (step_t0 == now) {
            vxy(a, fx, fy, &nav_x0, &nav_y0);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0, nav_y0, 0, 0);
            nav_phase = 0, nav_t = now, sent = 0, every = nn > 1 ? ms / (nn - 1) : 0;
            return 1;
        }
        if (nav_phase == 0) {
            if (!nav_point_at(a, nav_x0, nav_y0, nav_world) || memcmp(&a->probe_cam, &a->cam, sizeof a->cam)) {
                if (now - nav_t > 2000) expect(a, 0, "zoom_flick: no geometry read under the pointer within 2 s"), nav_done = 1;
                return 1;
            }
            nv_cam_eye(&a->cam, e);
            d0 = sqrt((e[0] - nav_world[0]) * (e[0] - nav_world[0]) + (e[1] - nav_world[1]) * (e[1] - nav_world[1]) + (e[2] - nav_world[2]) * (e[2] - nav_world[2]));
            nav_phase = 1, nav_t = now, last_ev = -1e9, a->zoom_events = a->zoom_clamped = 0;
        }
        if (nav_phase == 1) {
            while (sent < nn && now - nav_t >= sent * every) {
                SDL_Event ev;
                memset(&ev, 0, sizeof ev);
                ev.type = SDL_EVENT_MOUSE_WHEEL, ev.wheel.windowID = SDL_GetWindowID(a->win), ev.wheel.y = dy, ev.wheel.mouse_x = nav_x0, ev.wheel.mouse_y = nav_y0;
                ev.wheel.integer_y = (int)dy;
                SDL_PushEvent(&ev);
                sent++;
            }
            if (sent >= nn) nav_phase = 2, nav_t = now;
            return 1;
        }
        if (now - nav_t < 100 || feel_smoothing()) return 1; /* NAVFEEL: an eased zoom at its end */
        nv_cam_eye(&a->cam, e);
        double d1 = sqrt((e[0] - nav_world[0]) * (e[0] - nav_world[0]) + (e[1] - nav_world[1]) * (e[1] - nav_world[1]) + (e[2] - nav_world[2]) * (e[2] - nav_world[2]));
        snprintf(what, sizeof what, "zoom_flick %d x %.2f in %.0f ms: the distance to the point under the pointer %.0f -> %.0f mm, x%.3f (bounds %.3f .. %.3f; %d events, %d clamped or rate-limited)",
                 nn, dy, ms, d0, d1, d1 / d0, lo, hi, a->zoom_events, a->zoom_clamped);
        expect(a, d1 / d0 >= lo && d1 / d0 <= hi, what);
        nav_done = 1;
        return 1;
    }
    if (!strcmp(op, "wheel_keep") || !strcmp(op, "orbit_keep") || !strcmp(op, "pan_keep") || !strcmp(op, "pinch_keep")) {
        int pinch = op[1] == 'i', wheel = op[0] == 'w' || pinch, orbit = op[0] == 'o', n = 1;
        float psc = 1;
        if (pinch) sscanf(arg, "%f %f %f", &fx, &fy, &psc), fx1 = fx, fy1 = fy;
        else if (wheel) sscanf(arg, "%f %f %d", &fx, &fy, &n), fx1 = fx, fy1 = fy;
        else sscanf(arg, "%f %f %f %f %lf", &fx, &fy, &fx1, &fy1, &ms);
        nav_done = 0;
        if (step_t0 == now) { /* the pointer there, at rest: its depth read */
            vxy(a, fx, fy, &nav_x0, &nav_y0), vxy(a, fx1, fy1, &nav_x1, &nav_y1);
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0, nav_y0, 0, 0);
            nav_phase = 0, nav_dev = 0, nav_t = now;
            return 1;
        }
        if (nav_phase == 0) {
            if (!nav_point_at(a, nav_x0, nav_y0, nav_world) || memcmp(&a->probe_cam, &a->cam, sizeof a->cam)) {
                if (now - nav_t > 2000) {
                    snprintf(what, sizeof what, "%s: no geometry read under (%.0f, %.0f) within 2 s (the last read: %s at (%.0f, %.0f), %s camera%s)", op, nav_x0, nav_y0,
                             a->probe_ok == 1 ? "a point" : a->probe_ok == 2 ? "nothing" : "none", a->probe_x, a->probe_y,
                             memcmp(&a->probe_cam, &a->cam, sizeof a->cam) ? "another" : "this", a->probe_pending ? ", one on its way" : "");
                    expect(a, 0, what), nav_done = 1;
                }
                return 1;
            }
            nav_phase = 1, nav_t = now, last_ev = now;
            if (pinch) {
                SDL_Event e;
                memset(&e, 0, sizeof e);
                e.type = SDL_EVENT_PINCH_UPDATE, e.pinch.scale = psc, e.pinch.windowID = SDL_GetWindowID(a->win);
                SDL_PushEvent(&e);
            } else if (wheel) push_mouse(a, SDL_EVENT_MOUSE_WHEEL, nav_x0, nav_y0, (float)n, 0);
            else {
                held = 1;
                if (orbit) push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, nav_x0, nav_y0, 0, SDL_BUTTON_LEFT);
                else push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, nav_x0, nav_y0, 0, SDL_BUTTON_RIGHT);
                cam_before = a->cam;
            }
            return 1;
        }
        /* every frame: where the point is against where it should be (the wheel and the orbit: where it was; the pan: the
         * pointer's last position handled) */
        double sx, sy;
        float tx = wheel || orbit ? nav_x0 : a->lx, ty = wheel || orbit ? nav_y0 : a->ly;
        if (!wheel && !a->drag_moved) tx = nav_x0, ty = nav_y0;
        if (scr(a, nav_world, &sx, &sy)) nav_dev = fmax(nav_dev, hypot(sx - tx, sy - ty));
        else nav_dev = 1e9;
        double k = ms > 0 ? (now - nav_t) / ms : 1;
        if (!wheel && now - last_ev >= 1000.0 / 60 && nav_phase == 1) {
            if (k > 1) k = 1;
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, nav_x0 + (nav_x1 - nav_x0) * (float)k, nav_y0 + (nav_y1 - nav_y0) * (float)k, 0, 0);
            last_ev = now;
            if (k >= 1) push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, nav_x1, nav_y1, 0, orbit ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT), held = 0, nav_phase = 2, nav_t = now;
            return 1;
        }
        if (wheel && nav_phase == 1) nav_phase = 2, nav_t = now;
        if (nav_phase == 2 && now - nav_t > 60 && !feel_smoothing()) { /* NAVFEEL: every eased frame measured, to the end */
            double turned = fabs(remainder(a->cam.yaw - cam_before.yaw, 2 * NV_PI)) + fabs(a->cam.pitch - cam_before.pitch);
            if (pinch) snprintf(what, sizeof what, "pinch x%.2f at (%.0f, %.0f): the world point under the pointer stayed under it (at most %.2f px off; distance %.0f mm)", psc, nav_x0, nav_y0, nav_dev, a->cam.dist);
            else if (wheel) snprintf(what, sizeof what, "wheel %d at (%.0f, %.0f): the world point under the cursor stayed under it (at most %.2f px off; distance %.0f mm)", n, nav_x0, nav_y0, nav_dev, a->cam.dist);
            else if (orbit) snprintf(what, sizeof what, "orbit from (%.0f, %.0f): its pivot (the point under the press) kept its pixel (at most %.2f px off; turned %.3f rad)", nav_x0, nav_y0, nav_dev, turned);
            else snprintf(what, sizeof what, "pan from (%.0f, %.0f): the grabbed point followed the cursor (at most %.2f px off)", nav_x0, nav_y0, nav_dev);
            expect(a, nav_dev <= 1.0 && (!orbit || turned > 0.05), what);
            nav_done = 1;
        }
        return 1;
    }
    return 0;
}

/* One step, or part of one; 1 when it is done. */
static int run_step(App *a, Step *s, double now) {
    const char *op = s->op, *arg = s->arg;
    float fx = 0, fy = 0, fx1 = 0, fy1 = 0, x, y;
    double ms = 0;
    if (a->anim_on && (strstr(op, "click") || !strcmp(op, "box_handle") || !strncmp(op, "expect", 6) || !strcmp(op, "shot"))) return 0; /* NUI4: after a camera's move */
    if (!strcmp(op, "wait")) {
        if (!strcmp(arg, "complete")) return a->screen_kind == SCR_MAIN && a->t_complete > 0;
        return now - step_t0 >= atof(arg);
    }
    if (!strcmp(op, "frames")) {
        if (step_t0 == now) frames_left = atoi(arg);
        return frames_left <= 0;
    }
    if (!strcmp(op, "press")) {
        sscanf(arg, "%f %f", &fx, &fy), vxy(a, fx, fy, &x, &y);
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        held = 1, press_x = x, press_y = y;
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, SDL_BUTTON_LEFT);
        return 1;
    }
    if (!strcmp(op, "moveto") || !strcmp(op, "drag") || !strcmp(op, "rdrag")) {
        int full = strcmp(op, "moveto") != 0;
        double sx = press_x, sy = press_y;
        if (full) {
            sscanf(arg, "%f %f %f %f %lf", &fx, &fy, &fx1, &fy1, &ms);
            float x0, y0;
            vxy(a, fx, fy, &x0, &y0);
            sx = x0, sy = y0;
            if (step_t0 == now) {
                push_mouse(a, SDL_EVENT_MOUSE_MOTION, x0, y0, 0, 0);
                held = 1;
                push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x0, y0, 0, !strcmp(op, "rdrag") ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT);
                last_ev = now;
                return 0;
            }
        } else sscanf(arg, "%f %f %lf", &fx1, &fy1, &ms);
        float tx, ty;
        vxy(a, fx1, fy1, &tx, &ty);
        if (now - last_ev >= 1000.0 / 60) { /* 60 Hz */
            double k = ms > 0 ? (now - step_t0) / ms : 1;
            if (k > 1) k = 1;
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, (float)(sx + (tx - sx) * k), (float)(sy + (ty - sy) * k), 0, 0);
            last_ev = now;
            if (k >= 1) {
                if (full) push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, tx, ty, 0, !strcmp(op, "rdrag") ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT), held = 0;
                else press_x = tx, press_y = ty;
                return 1;
            }
        }
        return 0;
    }
    if (!strcmp(op, "fit_far")) { fit_far_alone(a); return 1; } /* NUI4: the status line's click */
    if (!strcmp(op, "expect_origin_near")) { /* WINAPP: expect_origin_near <link>: drawn within 1 km of the scene origin (f32) */
        char w2[400];
        double d = -1;
        for (int i = 0; i < a->nlinks; i++)
            if (!strcmp(a->links_s[i].name, arg)) d = sqrt(a->links_s[i].off[0] * a->links_s[i].off[0] + a->links_s[i].off[1] * a->links_s[i].off[1] + a->links_s[i].off[2] * a->links_s[i].off[2]);
        snprintf(w2, sizeof w2, "link %s drawn within 1 km of the scene origin (got %.0f km: f32 steps of %.0f mm)", arg, d / 1e6, d / 16777216.0);
        expect(a, d >= 0 && d < 1e6, w2);
        return 1;
    }
    if (!strcmp(op, "expect_fit_left")) { /* NUI4: expect_fit_left n: links left out of the last fit */
        char w2[400];
        const char *nm = "-";
        for (int i = 0; i < a->nlinks; i++) if (a->links_s[i].uid + 1 == a->fit_far_uid) nm = a->links_s[i].name;
        snprintf(w2, sizeof w2, "%d links left out of the fit (got %d, the farthest %.0f km; left out: %s)", atoi(arg), a->fit_left, a->fit_far_mm / 1e6, nm);
        expect(a, a->fit_left == atoi(arg), w2);
        return 1;
    }
    if (!strcmp(op, "log_pick")) { /* NUI4: the selection and the quick picks so far (native_pick_test compares runs) */
        fprintf(stderr, "drive: pick %s %s quick %d%s%s\n", a->selected ? a->sel_id : "none", a->sel_link[0] ? a->sel_link : "-", a->nqpick, *arg ? " " : "", arg);
        return 1;
    }
    if (!strcmp(op, "cube") || !strcmp(op, "cube_button")) { /* NUI4: cube face|home|fit: a click on the view cube (the cell at its centre: the face
                                                                * nearest the eye) or the button under it (NAVCUBE: found where drawn) */
        float r[4], bx = 0, by = 0;
        int btn = !strcmp(arg, "home") ? 0 : !strcmp(arg, "fit") ? 1 : !strcmp(arg, "fit_selection") ? 2 : !strcmp(arg, "walk") ? 3 : -1;
        int ok = btn >= 0 ? nav_button_at(a, btn, &bx, &by) : 0;
        if (!ok && btn < 0 && nav_cube_rect(a, r)) ok = 1, bx = r[0] + r[2] / 2, by = r[1] + (float)(VC_SIZE / 2 - VC_SIZE * 0.08) * a->scale;
        if (!ok) { expect(a, 0, "cube: the view cube or its button is not shown"); return 1; }
        cam_before = a->cam, sel_before = a->selected, picks_before = a->npick_asked;
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, bx, by, 0, 0);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, bx, by, 0, SDL_BUTTON_LEFT);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, bx, by, 0, SDL_BUTTON_LEFT);
        return 1;
    }
    if (nav_step(a, op, arg, now)) return nav_done;
    if (!strcmp(op, "box_handle")) { /* box_handle <face 0..5> <dx px> <dy px> <ms>: a held drag of that face's handle, found where it is drawn */
        int f = 0;
        float dx = 0, dy = 0;
        sscanf(arg, "%d %f %f %lf", &f, &dx, &dy, &ms);
        if (f < 0 || f > 5) f = 0;
        double m[3] = {(a->box_min[0] + a->box_max[0]) / 2, (a->box_min[1] + a->box_max[1]) / 2, (a->box_min[2] + a->box_max[2]) / 2}, q[2];
        m[f / 2] = f % 2 ? a->box_max[f / 2] : a->box_min[f / 2];
        if (step_t0 == now) {
            if (!a->box_on || !nv_cam_project(&a->cam, m, a->vw, a->vh, q)) { expect(a, 0, "box_handle: no section box, or its handle behind the eye"); return 1; }
            box_before[0] = a->box_min[f / 2], box_before[1] = a->box_max[f / 2];
            x = a->vx + (float)q[0], y = a->vy + (float)q[1];
            if (q[0] < 0 || q[1] < 0 || q[0] >= a->vw || q[1] >= a->vh) {
                char what[160]; snprintf(what, sizeof what, "box_handle: the handle of face %d is off the view (%.0f, %.0f)", f, q[0], q[1]);
                expect(a, 0, what);
                return 1;
            }
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
            held = 1, press_x = x, press_y = y;
            push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, SDL_BUTTON_LEFT);
            last_ev = now;
            return 0;
        }
        if (now - last_ev >= 1000.0 / 60) {
            double k = ms > 0 ? (now - step_t0) / ms : 1;
            if (k > 1) k = 1;
            push_mouse(a, SDL_EVENT_MOUSE_MOTION, (float)(press_x + dx * a->scale * k), (float)(press_y + dy * a->scale * k), 0, 0);
            last_ev = now;
            if (k >= 1) { push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, (float)(press_x + dx * a->scale), (float)(press_y + dy * a->scale), 0, SDL_BUTTON_LEFT), held = 0; return 1; }
        }
        return 0;
    }
    if (!strcmp(op, "release")) {
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, (float)cur_x, (float)cur_y, 0, SDL_BUTTON_LEFT);
        held = 0;
        return 1;
    }
    if (!strcmp(op, "ctrl_click_world")) a->drive_ctrl = 1, op = "click_world"; /* a Ctrl-click: the selection grows */
    if (!strcmp(op, "click") || !strcmp(op, "rclick") || !strcmp(op, "click_world")) {
        if (!strcmp(op, "click_world")) {
            if (!world_xy(a, arg, &x, &y)) { expect(a, 0, "click_world: the point is not in front of the camera"); return 1; }
        } else sscanf(arg, "%f %f", &fx, &fy), vxy(a, fx, fy, &x, &y);
        int b = !strcmp(op, "rclick") ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, b);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, x, y, 0, b);
        return 1;
    }
    if (!strcmp(op, "wheel")) {
        int n = 1;
        sscanf(arg, "%f %f %d", &fx, &fy, &n), vxy(a, fx, fy, &x, &y);
        push_mouse(a, SDL_EVENT_MOUSE_WHEEL, x, y, (float)n, 0);
        return 1;
    }
    /* NUI3: the desktop's inputs */
    if (!strcmp(op, "swheel")) { /* swheel fx fy dx dy [ctrl]: a touchpad's smooth scroll (fractional steps) */
        float dx = 0, dy = 0;
        sscanf(arg, "%f %f %f %f", &fx, &fy, &dx, &dy), vxy(a, fx, fy, &x, &y);
        SDL_SetModState((strstr(arg, "ctrl") ? SDL_KMOD_LCTRL : 0) | (strstr(arg, "shift") ? SDL_KMOD_LSHIFT : 0)); /* NAVCUBE: shift (pans) */
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_EVENT_MOUSE_WHEEL, e.wheel.windowID = SDL_GetWindowID(a->win), e.wheel.x = dx, e.wheel.y = dy, e.wheel.mouse_x = x, e.wheel.mouse_y = y;
        SDL_PushEvent(&e);
        cam_before = a->cam;
        return 1;
    }
    if (!strcmp(op, "pinch")) { /* pinch scale: a touchpad's pinch (the pointer where it is) */
        float sc = 1;
        sscanf(arg, "%f", &sc);
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_EVENT_PINCH_UPDATE, e.pinch.scale = sc, e.pinch.windowID = SDL_GetWindowID(a->win);
        SDL_PushEvent(&e);
        cam_before = a->cam;
        return 1;
    }
    if (!strcmp(op, "drop")) { /* drop <path>: a file or folder dropped on the window */
        static char dropped[1024];
        snprintf(dropped, sizeof dropped, "%s", arg);
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_EVENT_DROP_FILE, e.drop.windowID = SDL_GetWindowID(a->win), e.drop.data = dropped;
        SDL_PushEvent(&e);
        a->t_complete = 0;
        return 1;
    }
    if (!strcmp(op, "box_numbers")) { /* box_numbers xmin ymin zmin xmax ymax zmax (m, the project's frame): the panel's fields */
        double v[6] = {0};
        sscanf(arg, "%lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]);
        desk_box_set(a, v);
        return 1;
    }
    if (!strcmp(op, "expect_box_top")) { /* expect_box_top <m>: the box's top face, the project's frame, to the mm */
        char what[300];
        double want = atof(arg), got = (a->box_max[2] + a->origin0[2]) / 1000.0;
        snprintf(what, sizeof what, "the section box's top at %.3f m (got %.4f m, box %s)", want, got, a->box_on ? "on" : "off");
        expect(a, a->box_on && fabs(got - want) < 0.0015, what);
        return 1;
    }
    if (!strcmp(op, "ids_ref")) { a->correct_mode = 1, a->dirty = 1; return 1; } /* NUI3: the next frame's elements kept */
    if (!strcmp(op, "tiles_reset")) { /* NUI3: every tile released, then (wait_correct) the time to every kept element shown */
        nv_render_tiles_drop_all(a->r);
        a->correct_mode = 2, a->correct_step = 0, a->correct_t0 = app_now(), a->correct_ms = -1, a->dirty = 1, a->t_complete = 0;
        return 1;
    }
    if (!strcmp(op, "expect_title")) {
        char what[700];
        const char *t = a->win ? SDL_GetWindowTitle(a->win) : "";
        snprintf(what, sizeof what, "the window's title holds \"%s\" (got \"%s\")", arg, t ? t : "");
        expect(a, t && strstr(t, arg) != NULL, what);
        return 1;
    }
    if (!strcmp(op, "expect_cam")) { /* expect_cam zoomed|panned: since the last swheel or pinch */
        char what[700];
        double d0 = cam_before.dist, d1 = a->cam.dist, mv = 0;
        for (int i = 0; i < 3; i++) mv += fabs(a->cam.target[i] - cam_before.target[i]);
        int zoomed = fabs(d1 - d0) > d0 * 1e-4, panned = mv > 1e-3 && !zoomed;
        snprintf(what, sizeof what, "the camera %s (distance %.0f -> %.0f mm, target moved %.1f mm)", arg, d0, d1, mv);
        expect(a, !strcmp(arg, "zoomed") ? zoomed : panned, what);
        return 1;
    }
    if (!strcmp(op, "key")) {
        char k[32] = "";
        sscanf(arg, "%31s", k);
        SDL_Keymod mod = (strstr(arg, "ctrl") ? SDL_KMOD_CTRL : 0) | (strstr(arg, "shift") ? SDL_KMOD_SHIFT : 0);
        push_key(a, key_code(k), mod);
        return 1;
    }
    if (!strcmp(op, "action")) { a->input_t = app_now(), snprintf(a->input_what, sizeof a->input_what, "action %.30s", arg); tool_run_action(a, arg); return 1; }
    if (!strcmp(op, "open")) { app_open(a, arg); return 1; }
    if (!strcmp(op, "view")) { a->input_t = app_now(), snprintf(a->input_what, sizeof a->input_what, "view"); view_set(a, *arg ? arg : NULL); return 1; }
    if (!strcmp(op, "show")) { /* show perf|keys|settings|file_menu|links|none: a panel or dialog as its control opens it */
        a->input_t = app_now(), snprintf(a->input_what, sizeof a->input_what, "show %.20s", arg);
        if (!strcmp(arg, "perf")) a->dialog = DLG_PERF;
        else if (!strcmp(arg, "keys")) a->dialog = DLG_KEYS;
        else if (!strcmp(arg, "settings")) tool_run_action(a, "settings");
        else if (!strcmp(arg, "file_menu")) a->file_menu = 1;
        else if (!strcmp(arg, "links")) a->links_panel = 1;
        else if (!strcmp(arg, "link_dialog")) tool_run_action(a, "link_folder");
        else a->dialog = DLG_NONE, a->file_menu = 0, a->links_panel = 0;
        return 1;
    }
    if (!strcmp(op, "call")) { /* call <op> <name> <json>: a core call as the page makes it (a test's setup) */
        char cop[24] = "", cname[64] = "";
        int used = 0;
        sscanf(arg, "%23s %63s %n", cop, cname, &used);
        Buf o;
        buf_init(&o);
        int st = core_call(a, cop, cname, arg + used, &o);
        if (st != 200) fprintf(stderr, "drive: call %s %s: %d %.*s\n", cop, cname, st, (int)(o.len < 300 ? o.len : 300), o.p ? o.p : "");
        buf_free(&o);
        a->links_synced = -1;
        return 1;
    }
    if (!strcmp(op, "link_folder")) {
        Buf b;
        buf_init(&b);
        buf_puts(&b, "{\"path\":"), json_str(&b, arg), buf_puts(&b, "}");
        core_action(a, "link_folder", buf_cstr(&b));
        a->t_complete = 0;
        buf_free(&b);
        return 1;
    }
    if (!strcmp(op, "lang")) {
        a->input_t = app_now(), snprintf(a->input_what, sizeof a->input_what, "language");
        a->lang_en = !strcmp(arg, "en"), a->strings = a->lang_en ? a->strings_en : a->strings_fr;
        return 1;
    }
    if (!strcmp(op, "eye")) {
        char name[256] = "", on[8] = "";
        const char *sp = strrchr(arg, ' ');
        if (sp) snprintf(name, sizeof name, "%.*s", (int)(sp - arg), arg), snprintf(on, sizeof on, "%s", sp + 1);
        Buf b;
        buf_init(&b);
        buf_puts(&b, "{\"op\":"), json_str(&b, strcmp(on, "off") ? "show" : "hide"), buf_puts(&b, ",\"name\":"), json_str(&b, name), buf_puts(&b, "}");
        a->input_t = app_now(), snprintf(a->input_what, sizeof a->input_what, "eye");
        core_action(a, "manage_links", buf_cstr(&b));
        buf_free(&b);
        return 1;
    }
    if (!strcmp(op, "shot")) {
        char p[1200];
        outpath(a, p, sizeof p, arg);
        app_shot(a, p);
        nv_render_stats st = nv_render_get_stats(a->r); /* NUI2: what that picture drew (per view: the A/B against what is visible) */
        fprintf(stderr, "drive: shot %s: %llu triangles, %u tiles, %u draws, %u commands\n", arg, (unsigned long long)st.tris, st.tiles, st.draws, st.commands);
        double sp[8];
        nv_tiles_surplus(sp);
        if (sp[7] > 0)
            fprintf(stderr, "drive: shot %s: leaves %.2f M triangles: of elements shown %.2f M; pass 1 %.2f M, pass 2 %.2f M; of elements not shown: same group as a shown one %.2f M, a group passing the box test alone %.2f M, drawn in pass 1 (shown before) %.2f M\n",
                    arg, sp[6] / 1e6, sp[0] / 1e6, sp[1] / 1e6, sp[2] / 1e6, sp[3] / 1e6, sp[4] / 1e6, sp[5] / 1e6);
        if (sp[7] > 0) nv_tiles_surplus_top();
        return 1;
    }
    if (!strcmp(op, "copy_report")) { /* Performance › Copy, as the button does: the clipboard and a file; stderr says where */
        a->notice_path[0] = 0;
        perf_copy(a);
        fprintf(stderr, "drive: copy_report: %s\n", a->notice);
        expect(a, a->notice_path[0] != 0, "copy_report: the report also written to a file");
        return 1;
    }
    if (!strcmp(op, "report")) {
        char p[1200];
        outpath(a, p, sizeof p, arg);
        Buf b;
        buf_init(&b);
        perf_report(a, &b);
        FILE *f = fopen(p, "w");
        if (f) fwrite(b.p, 1, b.len, f), fclose(f);
        buf_free(&b);
        return 1;
    }
    char what[700];
    if (!strcmp(op, "expect_selected")) {
        snprintf(what, sizeof what, "selected %s (got %s%s%s)", arg, a->sel_id[0] ? a->sel_id : "none", a->sel_link[0] ? " in " : "", a->sel_link);
        expect(a, a->selected && !strcmp(a->sel_id, arg), what);
        return 1;
    }
    if (!strcmp(op, "expect_link")) {
        snprintf(what, sizeof what, "selection in link %s (got %s)", arg, a->sel_link[0] ? a->sel_link : "the open model");
        expect(a, a->selected && !strcmp(a->sel_link, arg), what);
        return 1;
    }
    if (!strcmp(op, "expect_box_moved")) { /* expect_box_moved <face> <at least mm>: that face moved since the last box_handle */
        int f = 0;
        double mm = 1;
        sscanf(arg, "%d %lf", &f, &mm);
        if (f < 0 || f > 5) f = 0;
        double now_v = f % 2 ? a->box_max[f / 2] : a->box_min[f / 2], was = box_before[f % 2];
        snprintf(what, sizeof what, "the section box's face %d moved by at least %.0f mm (from %.1f to %.1f: %.1f mm; box on %d)", f, mm, was, now_v, fabs(now_v - was), a->box_on);
        expect(a, a->box_on && fabs(now_v - was) >= mm, what);
        return 1;
    }
    if (!strcmp(op, "click_cube")) { /* a click on the view cube's centre (its face toward the eye) */
        cam_before = a->cam;
        float r[4];
        if (!nav_cube_rect(a, r)) { expect(a, 0, "click_cube: no view cube"); return 1; }
        x = r[0] + r[2] / 2, y = r[1] + (float)(VC_SIZE / 2 - VC_SIZE * 0.08) * a->scale;
        push_mouse(a, SDL_EVENT_MOUSE_MOTION, x, y, 0, 0);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 0, SDL_BUTTON_LEFT);
        push_mouse(a, SDL_EVENT_MOUSE_BUTTON_UP, x, y, 0, SDL_BUTTON_LEFT);
        return 1;
    }
    if (!strcmp(op, "expect_view_changed")) {
        int ch = fabs(a->cam.yaw - cam_before.yaw) > 1e-6 || fabs(a->cam.pitch - cam_before.pitch) > 1e-6 || a->cam.ortho != cam_before.ortho;
        snprintf(what, sizeof what, "the view cube turned the view (yaw %.3f -> %.3f, pitch %.3f -> %.3f)", cam_before.yaw, a->cam.yaw, cam_before.pitch, a->cam.pitch);
        expect(a, ch, what);
        return 1;
    }
    if (!strcmp(op, "expect_box")) { /* expect_box on|off */
        int want = !strcmp(arg, "on");
        snprintf(what, sizeof what, "the section box %s (got %s; min %.0f %.0f %.0f max %.0f %.0f %.0f)", arg, a->box_on ? "on" : "off", a->box_min[0], a->box_min[1], a->box_min[2],
                 a->box_max[0], a->box_max[1], a->box_max[2]);
        expect(a, a->box_on == want, what);
        return 1;
    }
    if (!strcmp(op, "look_box")) { /* look_box fx fy fz tx ty tz: the eye and the point looked at, fractions of the scene's box */
        double f[6] = {0.5, 0.5, 0.5, 0.9, 0.5, 0.5}, lo[3], hi[3];
        sscanf(arg, "%lf %lf %lf %lf %lf %lf", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5]);
        if (scene_box(a, lo, hi)) {
            double e[3], t[3];
            for (int i = 0; i < 3; i++) e[i] = lo[i] + f[i] * (hi[i] - lo[i]), t[i] = lo[i] + f[3 + i] * (hi[i] - lo[i]);
            double d[3] = {e[0] - t[0], e[1] - t[1], e[2] - t[2]}, l = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (l > 1) {
                memcpy(a->cam.target, t, sizeof t);
                a->cam.dist = l, a->cam.yaw = atan2(d[1], d[0]), a->cam.pitch = asin(d[2] / l), a->cam.ortho = 0;
                a->dirty = 1;
            }
        }
        return 1;
    }
    if (!strcmp(op, "check_tiles")) { /* every leaf of every tile set: its elements' vertices inside the tile's box (the boxes the walker and
                                       * the occlusion trust); stderr: per set, the leaves and elements outside */
        tiles_check(a);
        return 1;
    }
    if (!strcmp(op, "expect_nselected")) {
        int want = atoi(arg), got = (a->selected != 0) + a->nmsel;
        snprintf(what, sizeof what, "%d elements selected (got %d)", want, got);
        expect(a, got == want, what);
        return 1;
    }
    if (!strcmp(op, "expect_none")) { expect(a, !a->selected, "nothing selected"); return 1; }
    if (!strcmp(op, "expect_measure")) {
        double mm = 0, tol = 1;
        sscanf(arg, "%lf %lf", &mm, &tol);
        const JrVal *it = a->measure.root ? jr_get(a->measure.root, "items") : NULL;
        double got = it && it->type == JR_ARR && it->n ? jnum(&it->items[it->n - 1], "value_mm", -1) : -1;
        snprintf(what, sizeof what, "measure %.1f mm +- %.1f (got %.3f: %s; tool %s)", mm, tol, got, it && it->n ? js(&it->items[it->n - 1], "text") : "none",
                 a->measure.root ? "answered" : a->measure.err[0] ? a->measure.err : "silent");
        expect(a, fabs(got - mm) <= tol, what);
        return 1;
    }
    if (!strcmp(op, "expect_hidden")) {
        int want = atoi(arg), hidden = 0; /* elements drawn hidden (their colour's alpha 0) are counted from the core's sets */
        Json v = {0};
        if (core_query(a, "visibility_sets", NULL, &v) == 0) {
            const JrVal *now = jr_get(v.root, "now"), *ids = now && now->type == JR_OBJ ? jr_get(now, "ids") : NULL;
            hidden = ids && ids->type == JR_ARR ? (int)ids->n : 0;
            if (jb(now, "isolate")) hidden = -hidden;
        }
        json_free(&v);
        snprintf(what, sizeof what, "hidden-for-now set %d (got %d; negative: isolated)", want, hidden);
        expect(a, hidden == want, what);
        return 1;
    }
    if (!strcmp(op, "expect_parts")) {
        int want = atoi(arg), det = 0;
        for (int i = 0; i < a->nlinks; i++) det += a->links_s[i].detail != NULL || (a->links_s[i].ts && nv_tileset_resident(a->links_s[i].ts) > 0);
        snprintf(what, sizeof what, "%d links drawn in detail (got %d of %d)", want, det, a->nlinks);
        expect(a, det == want, what);
        return 1;
    }
    if (!strcmp(op, "expect_text")) {
        char key[128] = "";
        sscanf(arg, "%127s", key);
        const char *want = arg + strlen(key);
        while (*want == ' ') want++;
        snprintf(what, sizeof what, "text %s = \"%s\" (got \"%s\")", key, want, T(a, key));
        expect(a, !strcmp(T(a, key), want), what);
        return 1;
    }
    if (!strcmp(op, "expect_report")) {
        Buf b;
        buf_init(&b);
        perf_report(a, &b);
        snprintf(what, sizeof what, "the report holds \"%s\"", arg);
        expect(a, strstr(buf_cstr(&b), arg) != NULL, what);
        buf_free(&b);
        return 1;
    }
    if (!strcmp(op, "quit")) { a->quit = 1; return 1; }
    if (!strcmp(op, "crash") && getenv("BIMBLE_TEST_CRASH")) { /* the crash handler's test (native_app_test, symbolize.sh): a fault on purpose */
        volatile int *volatile nowhere = NULL;
        return *nowhere;
    }
    snprintf(what, sizeof what, "unknown step \"%s\"", op);
    expect(a, 0, what);
    return 1;
}

/* NAVFEEL: the scheduled events due by now (a device's own times), from anywhere (the simulated display's wait too) */
void drive_pump(App *a, double now) {
    if (a->steps) feel_gen_pump(a, now, app_sdl_base());
}

void drive_step(App *a, double now) {
    drive_pump(a, now);
    while (a->steps && a->step_i < a->nsteps && !a->quit) {
        Step *s = &a->steps[a->step_i];
        if (step_t0 < 0) step_t0 = now, last_ev = 0;
        if (!t_first_input) t_first_input = now;
        if (!run_step(a, s, now)) return;
        a->step_i++, step_t0 = -1;
        if (strncmp(s->op, "expect", 6) && strcmp(s->op, "shot") && strcmp(s->op, "report")) return; /* one input step a frame */
    }
    if (a->steps && a->step_i >= a->nsteps) a->quit = 1;
}

/* The frame's log; the inputs answered by it (app_input_done). */
void drive_frame(App *a, double now, int drew3d) {
    if (frames_left > 0) frames_left--;
    if (a->rec_until && now >= a->rec_until) a->rec_until = 0, a->rec_done = 1;
    if (!a->flog) return;
    nv_render_stats st = nv_render_get_stats(a->r);
    fprintf(a->flog, "%.1f,%s,%.3f,%.3f,%llu,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%.3f\n", now - a->t_start, drew3d ? (a->moving ? "moving" : "still") : "ui",
            drew3d ? a->frame_ms : a->gpu_ms, a->ui_ms, (unsigned long long)st.tris, st.draws, st.tiles, a->st_logic, a->st_acquire, a->st_ui, a->st_rec3d,
            a->st_recui, a->st_gpu, a->truth_missing, a->truth_missing >= 0 ? a->truth_ties : -1, a->truth_missing >= 0 ? a->truth_small : -1, drew3d ? a->interval_ms : 0.0);
    if (now >= a->next_mem) {
        uint64_t peak = 0, rss = app_rss(&peak);
        uint64_t an, fl;
        app_rss_split(&an, &fl);
        fprintf(a->mlog, "%.0f,%.1f,%.1f,%.1f,%.1f\n", now - a->t_start, rss / 1e6, st.gpu_bytes / 1e6, an / 1e6, fl / 1e6);
        a->next_mem = now + 250;
    }
}

/* NUI4: the input's split (InQueue, ui.h) as CSV columns (INPUT_SPLIT_HEAD) */
void input_split_row(App *a, char *o, size_t n) {
    const double *x = a->in_split;
    static const char *const K[3] = {"ui", "still", "moving"};
    snprintf(o, n, "%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%s,%.0f", x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7], x[8], x[9], x[10],
             K[a->in_kind < 0 || a->in_kind > 2 ? 0 : a->in_kind], x[11]);
}

/* An input answered: event -> the frame's fence; the slowest kept for the Performance panel. */
void app_input_done(App *a, double now) {
    double ms = now - a->input_t, app_ms = a->t_ui_done - a->input_t;
    if (app_ms < 0) app_ms = 0;
    char sp[300];
    input_split_row(a, sp, sizeof sp);
    if (a->ilog) fprintf(a->ilog, "%.1f,%s,%.3f,%.3f,%s\n", a->input_t - a->t_start, a->input_what, app_ms, ms, sp);
    slog_input(a, a->input_what, app_ms, ms);
    if (a->in_split[0] > a->in_worst[0]) memcpy(a->in_worst, a->in_split, sizeof a->in_worst), snprintf(a->in_worst_what, sizeof a->in_worst_what, "%s", a->input_what);
    a->start_ms[a->nstart++ % 2048] = (float)a->in_split[0];
    a->ninputs++;
    if (a->rec_until && ms > a->rec_slowest) a->rec_slowest = ms;
    int at = a->nslow;
    while (at > 0 && a->slow[at - 1].ms < ms) at--;
    if (at < 8) {
        int last = a->nslow < 8 ? a->nslow : 7;
        memmove(&a->slow[at + 1], &a->slow[at], (size_t)(last - at) * sizeof *a->slow);
        a->slow[at].ms = ms, a->slow[at].t = a->input_t;
        snprintf(a->slow[at].what, sizeof a->slow[at].what, "%s", a->input_what);
        if (a->nslow < 8) a->nslow++;
    }
    a->input_t = 0;
}

/* summary.md: the numbers of the run, from the logs. */
static int cmpd(const void *x, const void *y) { double a = *(const double *)x, b = *(const double *)y; return a < b ? -1 : a > b; }
static void pct(double *v, int n, double *med, double *p95, double *mx) {
    *med = *p95 = *mx = NAN;
    if (!n) return;
    qsort(v, (size_t)n, sizeof *v, cmpd);
    *med = v[n / 2], *p95 = v[(int)(n * 0.95) < n ? (int)(n * 0.95) : n - 1], *mx = v[n - 1];
}

void drive_finish(App *a) {
    if (!a->flog) return;
    for (int i = 0; i < 200 && !strncmp(a->power, "unknown (being", 14); i++) power_take(a), SDL_Delay(5); /* NUI4: its thread's answer */
    if (a->sdl_asserts) expect(a, 0, "no SDL assertion during the run (see stderr)");
    { Buf rb; buf_init(&rb); perf_report(a, &rb); buf_free(&rb); } /* the settings' line, as the report says it */
    fclose(a->flog), fclose(a->ilog), fclose(a->mlog);
    a->flog = a->ilog = a->mlog = NULL;
    char p[1200];
    double *mv = malloc(sizeof(double) * 200000), *st = malloc(sizeof(double) * 200000), *in = malloc(sizeof(double) * 200000),
           *ap = malloc(sizeof(double) * 200000);
    int nm = 0, ns = 0, ni = 0;
    if (!mv || !st || !in || !ap) { free(mv), free(st), free(in), free(ap); return; }
    /* NUI2: the moving frames' stages, triangles and tiles; the still frames' triangles; the truth test's missing ids */
    enum { NSTAGE = 6 };
    double *stg[NSTAGE], *tri_m = malloc(sizeof(double) * 200000), *tri_s = malloc(sizeof(double) * 200000), *til = malloc(sizeof(double) * 200000);
    for (int k = 0; k < NSTAGE; k++) stg[k] = malloc(sizeof(double) * 200000);
    double *sstg[NSTAGE]; /* NUI4: the still frames' stages too */
    for (int k = 0; k < NSTAGE; k++) sstg[k] = malloc(sizeof(double) * 200000);
    long miss_total = 0, ties_total = 0, small_total = 0;
    double *ivl = malloc(sizeof(double) * 200000);
    int niv = 0;
    int miss_frames = 0, truth_frames = 0, nst = 0;
    outpath(a, p, sizeof p, "frames.csv");
    FILE *f = fopen(p, "r");
    char line[400];
    while (f && fgets(line, sizeof line, f)) {
        double t, fm;
        char kind[16];
        double um, tr, dr, ti, sv[NSTAGE];
        int miss = -1, tie = -1, smallm = -1;
        double iv = 0;
        if (sscanf(line, "%lf,%15[^,],%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%d,%d,%d,%lf", &t, kind, &fm, &um, &tr, &dr, &ti, &sv[0], &sv[1], &sv[2], &sv[3], &sv[4], &sv[5],
                   &miss, &tie, &smallm, &iv) < 3) continue;
        if (!strcmp(kind, "moving") && iv > 0 && iv < 1000 && niv < 200000 && ivl) ivl[niv++] = iv;
        if (tie > 0) ties_total += tie;
        if (smallm > 0) small_total += smallm;
        if (!strcmp(kind, "moving") && nm < 200000) {
            for (int k = 0; k < NSTAGE && stg[k]; k++) stg[k][nm] = sv[k];
            if (tri_m) tri_m[nm] = tr;
            if (til) til[nm] = ti;
            mv[nm++] = fm, nst = nm;
        }
        if (!strcmp(kind, "still") && ns < 200000) {
            for (int k = 0; k < NSTAGE && sstg[k]; k++) sstg[k][ns] = sv[k];
            if (tri_s) tri_s[ns] = tr;
            st[ns++] = fm;
        }
        if (miss >= 0) truth_frames++, miss_total += miss, miss_frames += miss > 0;
    }
    if (f) fclose(f);
    outpath(a, p, sizeof p, "inputs.csv");
    f = fopen(p, "r");
    double *sta = malloc(sizeof(double) * 200000);
    int nsta = 0;
    while (f && fgets(line, sizeof line, f)) {
        double t, am, fm, sm = -1;
        char what[64];
        int got = sscanf(line, "%lf,%63[^,],%lf,%lf,%lf", &t, what, &am, &fm, &sm);
        if (got < 4) continue;
        if (ni < 200000) in[ni] = fm, ap[ni] = am, ni++;
        if (got == 5 && sta && nsta < 200000) sta[nsta++] = sm; /* NUI4: event -> its frame started */
    }
    if (f) fclose(f);
    double m1, p1, x1, m2, p2, x2, m3, p3, x3, m4, p4, x4;
    pct(mv, nm, &m1, &p1, &x1), pct(st, ns, &m2, &p2, &x2), pct(in, ni, &m3, &p3, &x3), pct(ap, ni, &m4, &p4, &x4);
    uint64_t peak = 0, rss = app_rss(&peak);
    nv_render_stats rs = nv_render_get_stats(a->r);
    char load[128] = "?";
#ifdef _WIN32
    snprintf(load, sizeof load, "n/a (Windows has no load average)"); /* WINAPP */
#elif defined(__APPLE__)
    { /* MACAPP: no /proc: the same three averages */
        double la[3];
        if (getloadavg(la, 3) == 3) snprintf(load, sizeof load, "%.2f %.2f %.2f", la[0], la[1], la[2]);
    }
#else
    f = fopen("/proc/loadavg", "r");
    if (f) { if (fgets(load, sizeof load, f)) load[strcspn(load, "\n")] = 0; fclose(f); }
#endif
    outpath(a, p, sizeof p, "summary.md");
    f = fopen(p, "w");
    if (f) {
        fprintf(f, "# bimble (native) run\n\n");
        fprintf(f, "| | |\n|---|---|\n");
        fprintf(f, "| adapter | %s |\n| view | %u x %u px |\n", a->gpu_name ? a->gpu_name : "?", a->vpw, a->vph);
        fprintf(f, "| first picture (process start) | %.0f ms |\n| complete | %.0f ms |\n", a->t_first_picture ? a->t_first_picture - a->t_start : -1.0,
                a->t_complete ? a->t_complete - a->t_start : -1.0);
        fprintf(f, "| moving frame median / p95 | %.1f / %.1f ms (n %d) |\n| still frame median / p95 | %.1f / %.1f ms (n %d) |\n", m1, p1, nm, m2, p2, ns);
        fprintf(f, "| input -> frame median / p95 / max | %.1f / %.1f / %.1f ms (n %d) |\n", m3, p3, x3, ni);
        fprintf(f, "| input -> app work done median / p95 / max | %.1f / %.1f / %.1f ms |\n", m4, p4, x4);
        { /* NUI4 */
            double m9, p9, x9;
            pct(sta, sta ? nsta : 0, &m9, &p9, &x9);
            fprintf(f, "| input -> its frame started median / p95 / max | %.1f / %.1f / %.1f ms |\n", m9, p9, x9);
            fprintf(f, "| power | %s |\n", a->power[0] ? a->power : "unknown");
        }
        fprintf(f, "| memory peak / now | %.0f / %.0f MB |\n| GPU | %.0f MB |\n", peak / 1e6, rss / 1e6, rs.gpu_bytes / 1e6);
#ifdef __APPLE__
        const char *load_label = "load average (getloadavg)"; /* MACAPP: no /proc */
#elif defined(_WIN32)
        const char *load_label = "load average"; /* WINAPP: none on Windows */
#else
        const char *load_label = "/proc/loadavg";
#endif
        fprintf(f, "| triangles / draws (last frame) | %llu / %u |\n| links drawn | %d |\n| %s | %s |\n", (unsigned long long)rs.tris, rs.draws, a->nlinks, load_label, load);
        fprintf(f, "| expectations failed | %d |\n| SDL assertions | %u |\n", fails, a->sdl_asserts);
        { /* NUI2 */
            double m5, p5, x5, m6, p6, x6, m7, p7, x7, sm[NSTAGE], sp[NSTAGE], sx[NSTAGE];
            pct(tri_m, tri_m ? nm : 0, &m5, &p5, &x5), pct(tri_s, tri_s ? ns : 0, &m6, &p6, &x6), pct(til, til ? nm : 0, &m7, &p7, &x7);
            for (int k = 0; k < NSTAGE; k++) pct(stg[k], stg[k] ? nst : 0, &sm[k], &sp[k], &sx[k]);
            double gmax = 0;
            outpath(a, p, sizeof p, "memory.csv");
            FILE *mf = fopen(p, "r");
            while (mf && fgets(line, sizeof line, mf)) {
                double t, r, g;
                if (sscanf(line, "%lf,%lf,%lf", &t, &r, &g) == 3 && g > gmax) gmax = g;
            }
            if (mf) fclose(mf);
            double m8, p8, x8;
            pct(ivl, ivl ? niv : 0, &m8, &p8, &x8);
            fprintf(f, "| moving: time between two frames shown, median / p95 (the rate; frames in flight %d) | %.1f / %.1f ms (n %d) |\n", a->in_flight, m8, p8, niv);
            fprintf(f, "| triangles moving / still (median) | %.0f / %.0f |\n| tiles drawn moving (median) | %.0f |\n| GPU peak | %.0f MB |\n", m5, m6, m7, gmax);
            fprintf(f, "| moving frame by stage, median ms: logic / acquire / UI build / 3D record / UI record / GPU | %.2f / %.2f / %.2f / %.2f / %.2f / %.2f |\n", sm[0], sm[1], sm[2], sm[3],
                    sm[4], sm[5]);
            { /* NUI4 */
                double qm[NSTAGE], qp[NSTAGE], qx[NSTAGE];
                for (int k = 0; k < NSTAGE; k++) pct(sstg[k], sstg[k] ? ns : 0, &qm[k], &qp[k], &qx[k]);
                fprintf(f, "| still frame by stage, median / p95 ms: logic / acquire / UI build / 3D record / UI record / GPU | %.2f/%.2f / %.2f/%.2f / %.2f/%.2f / %.2f/%.2f / %.2f/%.2f / %.2f/%.2f |\n",
                        qm[0], qp[0], qm[1], qp[1], qm[2], qp[2], qm[3], qp[3], qm[4], qp[4], qm[5], qp[5]);
            }
            fprintf(f, "| truth test: frames, with ids missing, ids missing | %d / %d / %ld |\n| truth test: coplanar ties (another element at the same depth won the pixel) | %ld |\n| truth test: of the missing, 8 pixels or fewer in the reference (edge-on) | %ld |\n", truth_frames, miss_frames, miss_total, ties_total, small_total);
            fprintf(f, "| settings | %s |\n", a->settings_line);
            if (truth_frames && miss_total) expect(a, 0, "the truth test: no element missing with occlusion");
        }
        fclose(f);
    }
    fprintf(stderr, "drive: summary: first %.0f ms, complete %.0f ms, moving %.1f/%.1f ms, still %.1f/%.1f ms, input->frame %.1f/%.1f/%.1f ms, app %.1f/%.1f/%.1f ms, peak %.0f MB, %d failed\n",
            a->t_first_picture ? a->t_first_picture - a->t_start : -1.0, a->t_complete ? a->t_complete - a->t_start : -1.0, m1, p1, m2, p2, m3, p3, x3, m4, p4, x4,
            peak / 1e6, fails);
    free(mv), free(st), free(in), free(ap), free(tri_m), free(tri_s), free(til), free(ivl), free(sta);
    for (int k = 0; k < NSTAGE; k++) free(stg[k]), free(sstg[k]);
}
