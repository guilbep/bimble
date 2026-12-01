/* The native app's 3D tools (ticket NUI1): Measure end to end (the core holds the tool, session/
 * measure.h: snapping to corners, edges, faces of the shown scene and its links; the app sends the
 * pointer's ray and draws what the core answers, as glviewport.ts does on its overlay), the section
 * box's handles (session/visibility.h), the view cube, and the views of `query views` (a plan or a
 * section: an orthographic camera and the view's box as the clip; the cut drawn as on paper is the web
 * lab's for now). The core's rays and boxes are in the open scene's frame (its origin, core_origin);
 * the renderer's in the app's scene frame (origin0): the two differ when the open model is empty. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "calls.h"
#include "viewcube.h"


static void ray_json(App *a, float mx, float my, float tol_px, char *body, size_t n) {
    double o[3], d[3], o2[3], d2[3];
    float lx = mx - a->vx, ly = my - a->vy;
    nv_cam_ray(&a->cam, lx, ly, a->vw, a->vh, o, d);
    nv_cam_ray(&a->cam, lx + tol_px * a->scale, ly, a->vw, a->vh, o2, d2); /* the ray beside: the snap's tolerance */
    for (int i = 0; i < 3; i++) { /* to the core's frame */
        double k = a->origin0[i] - a->core_origin[i];
        o[i] += k, o2[i] += k;
    }
    snprintf(body, n, "{\"ray\":[%.3f,%.3f,%.3f,%.9f,%.9f,%.9f],\"ray_tol\":[%.3f,%.3f,%.3f,%.9f,%.9f,%.9f],\"tol_px\":%.1f}", o[0], o[1], o[2], d[0], d[1], d[2],
             o2[0], o2[1], o2[2], d2[0], d2[1], d2[2], tol_px);
}

void tool_measure_input(App *a, float mx, float my, int click) {
    char body[512];
    ray_json(a, mx, my, 12, body, sizeof body);
    Buf out;
    buf_init(&out);
    core_call(a, "tool", click ? "measure_click" : "measure_pointer", body, &out);
    if (getenv("BIMBLE_DEBUG_TOOLS")) fprintf(stderr, "tool %s %s -> %.*s\n", click ? "measure_click" : "measure_pointer", body, (int)(out.len < 600 ? out.len : 600), out.p ? out.p : "");
    json_parse(&a->measure, out.p ? out.p : "null", out.len ? out.len : 4);
    buf_free(&out);
}

/* A world point (an array of 3 numbers, mm) to screen px; 0 when behind the eye. */
static int to_screen(App *a, const JrVal *p, ImVec2 *out) {
    if (!p || p->type != JR_ARR || p->n != 3) return 0;
    double w[3], s[2];
    for (int i = 0; i < 3; i++) w[i] = p->items[i].num - a->origin0[i];
    if (!nv_cam_project(&a->cam, w, a->vw, a->vh, s)) return 0;
    out->x = a->vx + (float)s[0], out->y = a->vy + (float)s[1];
    return 1;
}

static void tag(App *a, ImDrawList *dl, ImVec2 p, const char *text) {
    float s = a->scale;
    igPushFont(a->f_mono, 13);
    ImVec2 ts = igCalcTextSize(text, NULL, false, -1);
    igPopFont();
    ts.x *= s, ts.y *= s;
    ImVec2 q = V2(p.x - ts.x / 2 - 6 * s, p.y - ts.y / 2 - 3 * s);
    ImDrawList_AddRectFilled(dl, q, V2(q.x + ts.x + 12 * s, q.y + ts.y + 6 * s), C_INK, 6 * s, 0);
    ImDrawList_AddText_FontPtr(dl, a->f_mono, 13 * s, V2(q.x + 6 * s, q.y + 3 * s), C_CREAM, text, NULL, 0, NULL);
}

void tool_measure_draw(App *a, ImDrawList *dl) {
    const JrVal *m = a->measure.root;
    if (!m || m->type != JR_OBJ || !a->measure_on) return;
    float s = a->scale;
    ImDrawList_PushClipRect(dl, V2(a->vx, a->vy), V2(a->vx + a->vw, a->vy + a->vh), true);
    const JrVal *items = jr_get(m, "items");
    for (size_t k = 0; items && items->type == JR_ARR && k < items->n; k++) {
        ImVec2 pa, pb;
        if (!to_screen(a, jr_get(&items->items[k], "a"), &pa) || !to_screen(a, jr_get(&items->items[k], "b"), &pb)) continue;
        ImDrawList_AddLine(dl, pa, pb, C_CLAY, 2 * s, 0);
        ImDrawList_AddCircleFilled(dl, pa, 3 * s, C_CLAY, 0), ImDrawList_AddCircleFilled(dl, pb, 3 * s, C_CLAY, 0);
        tag(a, dl, V2((pa.x + pb.x) / 2, (pa.y + pb.y) / 2), js(&items->items[k], "text"));
    }
    const JrVal *hover = jr_get(m, "hover");
    ImVec2 ph, pf;
    int has_h = hover && hover->type == JR_OBJ && to_screen(a, jr_get(hover, "at"), &ph);
    int has_f = to_screen(a, jr_get(m, "first"), &pf);
    if (has_f && has_h) {
        ImDrawList_AddLine(dl, pf, ph, C_INK, 1.5f * s, 0);
        const JrVal *pv = jr_get(m, "preview");
        if (pv && pv->type == JR_OBJ) tag(a, dl, V2((pf.x + ph.x) / 2, (pf.y + ph.y) / 2), js(pv, "text"));
    }
    if (has_h) {
        const char *snap = js(hover, "snap");
        if (!strcmp(snap, "corner")) ImDrawList_AddRect(dl, V2(ph.x - 5 * s, ph.y - 5 * s), V2(ph.x + 5 * s, ph.y + 5 * s), C_CLAY, 0, 2 * s, 0);
        else if (!strcmp(snap, "edge")) ImDrawList_AddTriangle(dl, V2(ph.x, ph.y - 6 * s), V2(ph.x - 6 * s, ph.y + 5 * s), V2(ph.x + 6 * s, ph.y + 5 * s), C_CLAY, 2 * s, 0);
        else ImDrawList_AddCircle(dl, ph, 5 * s, C_CLAY, 0, 2 * s, 0);
    }
    ImDrawList_PopClipRect(dl);
}

/* ---- the section box's handles: the core finds the face under the pointer (box_press), follows it
 * (box_move: a preview), keeps it (box_release) ---- */
int tool_box_input(App *a, const char *what, float mx, float my) {
    char body[512];
    ray_json(a, mx, my, 14, body, sizeof body);
    /* NUI2: the box tool takes the rays only (session/visibility.c box_args): "tol_px" made every press a 400, so no handle
     * ever moved (the owner: "can't seem to redimension the section box") */
    char *tp = strstr(body, ",\"tol_px\"");
    if (tp) tp[0] = '}', tp[1] = 0;
    Buf out;
    buf_init(&out);
    int st = core_call(a, "tool", what, body, &out);
    int active = 0;
    if (st != CC_OK) slog("section box: %s refused (%d): %.*s", what, st, (int)(out.len < 200 ? out.len : 200), out.p ? out.p : "");
    if (getenv("BIMBLE_DEBUG_TOOLS")) fprintf(stderr, "tool %s %s -> %d %.*s\n", what, body, st, (int)(out.len < 400 ? out.len : 400), out.p ? out.p : "");
    if (st == CC_OK) {
        Json j = {0};
        json_parse(&j, out.p ? out.p : "null", out.len ? out.len : 4);
        active = jb(j.root, "active");
        const JrVal *box = j.root ? jr_get(j.root, "box") : NULL;
        const JrVal *mn = box && box->type == JR_OBJ ? jr_get(box, "min") : NULL, *mxv = box && box->type == JR_OBJ ? jr_get(box, "max") : NULL;
        if (mn && mxv && mn->type == JR_ARR && mxv->type == JR_ARR && mn->n == 3 && mxv->n == 3) { /* the preview while held */
            for (int i = 0; i < 3; i++) {
                double k = a->core_origin[i] - a->origin0[i];
                a->box_min[i] = mn->items[i].num + k, a->box_max[i] = mxv->items[i].num + k;
            }
            nv_render_set_clip(a->r, 1, a->box_min, a->box_max);
        }
        json_free(&j);
    }
    buf_free(&out);
    a->dirty = 1;
    return active;
}

void tool_box_draw(App *a, ImDrawList *dl) {
    if (!a->box_on || a->show != SHOW_VIEW || a->view_name[0]) return;
    float s = a->scale;
    const double *lo = a->box_min, *hi = a->box_max;
    ImDrawList_PushClipRect(dl, V2(a->vx, a->vy), V2(a->vx + a->vw, a->vy + a->vh), true);
    ImVec2 p[8];
    int ok[8];
    for (int k = 0; k < 8; k++) {
        double c[3] = {k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]}, q[2];
        ok[k] = nv_cam_project(&a->cam, c, a->vw, a->vh, q);
        p[k] = V2(a->vx + (float)q[0], a->vy + (float)q[1]);
    }
    for (int k = 0; k < 8; k++) /* the 12 edges, in the reference colour */
        for (int b = 1; b < 8; b <<= 1)
            if (!(k & b) && ok[k] && ok[k | b]) ImDrawList_AddLine(dl, p[k], p[k | b], C_SLATE, 1.5f * s, 0);
    for (int f = 0; f < 6; f++) { /* a handle on each face's centre */
        double m[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2}, q[2];
        m[f / 2] = f % 2 ? hi[f / 2] : lo[f / 2];
        if (!nv_cam_project(&a->cam, m, a->vw, a->vh, q)) continue;
        ImVec2 h = V2(a->vx + (float)q[0], a->vy + (float)q[1]);
        ImDrawList_AddCircleFilled(dl, h, 7 * s, C_SHEET, 0);
        ImDrawList_AddCircle(dl, h, 7 * s, C_INK, 0, 1.5f * s, 0);
    }
    ImDrawList_PopClipRect(dl);
}

/* ---- NUI4: the camera's moves of the view cube, Home, Fit all and Top animated (anim_ms, 300 ms since NAVCUBE; 0 jumps): the first frame
 * after the click is a moving frame (the moving budget), never a full-detail still frame of the new view (100-165 ms on the
 * owner's project before its picture moved at all); the still frame comes when the move ends. ---- */
static nv_camera anim_from, anim_to;
static double anim_t0, anim_dur;
static void anim_begin(App *a) { feel_cam_taken(a); if (!a->anim_on) anim_from = a->cam; } /* NAVFEEL: an eased zoom ends first */
/* WINAPP: the scene origin moved by c while a camera move starts: its start in the new frame (scene_origin_move) */
void anim_shift(const double c[3]) {
    for (int k = 0; k < 3; k++) anim_from.target[k] -= c[k];
}
static void anim_commit(App *a) {
    double ms = nset_num("anim_ms", 300); /* NAVCUBE: lib.rs TURN_SECONDS (0.3 s) */
    if (ms <= 0 || ms > 2000) { a->anim_on = 0, a->dirty = 1; return; }
    anim_to = a->cam, a->cam = anim_from;
    anim_t0 = app_now(), anim_dur = ms, a->anim_on = 1;
    a->moving = 1, a->last_move = anim_t0, a->dirty = 1;
}
void anim_tick(App *a) {
    if (!a->anim_on) return;
    double k = (app_now() - anim_t0) / anim_dur;
    if (k >= 1) {
        a->cam = anim_to, a->anim_on = 0;
        a->moving = 1, a->last_move = app_now(), a->dirty = 1; /* still after the usual 150 ms */
        return;
    }
    double e = k * k * (3 - 2 * k); /* NAVCUBE: smoothstep, as lib.rs `animate` */
    nv_camera c = anim_to;
    double dy = remainder(anim_to.yaw - anim_from.yaw, 2 * NV_PI); /* the short way round */
    c.yaw = anim_from.yaw + dy * e;
    c.pitch = anim_from.pitch + (anim_to.pitch - anim_from.pitch) * e;
    double d0 = anim_from.dist > 1 ? anim_from.dist : 1, d1 = anim_to.dist > 1 ? anim_to.dist : 1;
    c.dist = exp(log(d0) + (log(d1) - log(d0)) * e);
    double h0 = anim_from.ortho_h > 1 ? anim_from.ortho_h : 1, h1 = anim_to.ortho_h > 1 ? anim_to.ortho_h : 1;
    c.ortho_h = exp(log(h0) + (log(h1) - log(h0)) * e);
    for (int i = 0; i < 3; i++) c.target[i] = anim_from.target[i] + (anim_to.target[i] - anim_from.target[i]) * e;
    c.ortho = anim_from.ortho && anim_to.ortho; /* perspective while it turns; orthographic at the end */
    a->cam = c;
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
}
void app_fit_anim(App *a) { anim_begin(a), app_fit(a), anim_commit(a); }
void view_top_anim(App *a) { anim_begin(a), view_top(a), anim_commit(a); }
void view_home_anim(App *a) { anim_begin(a), view_home(a), anim_commit(a); }

/* ---- NAVCUBE: the view cube, a port of the lab's (web-ui/src/viewcube.ts, itself the Rust viewer's viewcube.rs): its
 * geometry is viewcube.c's (the same functions, tested against viewcube.ts on one table), drawn here with ImGui's draw list
 * as the lab draws its 2D canvas (no shader): a 120 px square 8 px from the view's top right (display scale applied), the
 * cube turned with the camera (yaw less project north: ADR 0045, FRONT is the building's south), its 26 targets, the hovered
 * one filled with the control accent (ink; pink is selection only, ADR 0049), the compass ring under it (N red, the far half
 * behind the cube, the near half in front), Home and Fit all under it (the lab's buttons: 64 x 22, a stone border, sheet,
 * 13 px text). A plan or a section (ADR 0021): no cube, no Home; Fit all stays, at the top. A press on any of it never
 * reaches the 3D view (no pick, no orbit): a click on a target turns there (nav_look), a drag on the cube orbits (0.008
 * rad/px), a drag beside it (the ring) turns about the vertical (0.01 rad/px). ---- */
/* A CSS font size (the em) as ImGui's (the line's height, ascender to descender: Source Sans 3's hhea 1024 + 400 a 1000 em) */
#define CSS_EM 1.424f
#ifndef TEXT_MID
#define TEXT_MID 0.5f /* the line's middle at y (canvas: the em box's) */
#endif
typedef struct {
    float x, y, s;  /* the square's top left, the display scale */
    int cube;       /* the cube is shown (a 3D view) */
    ImVec2 b0[4], b1[4]; /* Home, Fit all, Fit selection, Walk (b0[k].x < 0: not shown) */
} Nav;

static int nav_flat(App *a) { return a->view_name[0] != 0 || a->nav_flat; }
static int nav_layout(App *a, Nav *n) {
    if (a->screen_kind != SCR_MAIN || a->show != SHOW_VIEW) return 0;
    float s = a->scale;
    if (a->vw < (VC_SIZE + 2 * VC_MARGIN) * s || a->vh < (VC_SIZE + 2 * VC_MARGIN) * s) return 0; /* lib.rs `navigation`: smaller than it, none */
    n->s = s, n->x = a->vx + a->vw - (float)(VC_MARGIN + VC_SIZE) * s, n->y = a->vy + (float)VC_MARGIN * s;
    n->cube = !nav_flat(a);
    float bw = (float)VC_BTN_W; /* wider when a language's words need it (French: "Tout afficher") */
    static const char *const BK[4] = {"native.nav.home", "native.fit", "native.nav.fitSel", "native.nav.walk"};
    for (int b = 0; b < 4; b++) {
        float w = ImFont_CalcTextSizeA(a->f_text, 13 * CSS_EM, 1e9f, 0, T(a, BK[b]), NULL, NULL).x + 12;
        if (w > bw) bw = w > (float)VC_SIZE ? (float)VC_SIZE : w;
    }
    float bx = n->x + ((float)VC_SIZE - bw) / 2 * s, by = n->cube ? n->y + (float)(VC_SIZE + VC_GAP) * s : n->y;
    if (n->cube) {
        n->b0[0] = V2(bx, by), n->b1[0] = V2(bx + bw * s, by + (float)VC_BTN_H * s);
        by += (float)(VC_BTN_H + VC_GAP) * s;
    } else n->b0[0] = n->b1[0] = V2(-1, -1);
    n->b0[1] = V2(bx, by), n->b1[1] = V2(bx + bw * s, by + (float)VC_BTN_H * s);
    /* NAVCUBE: Walk (G) in 3D; Rust's "Fit sel." under them while something is selected (lib.rs `navigation`; the lab has none) */
    by += (float)(VC_BTN_H + VC_GAP) * s;
    if (n->cube) n->b0[3] = V2(bx, by), n->b1[3] = V2(bx + bw * s, by + (float)VC_BTN_H * s), by += (float)(VC_BTN_H + VC_GAP) * s;
    else n->b0[3] = n->b1[3] = V2(-1, -1);
    if (a->selected) n->b0[2] = V2(bx, by), n->b1[2] = V2(bx + bw * s, by + (float)VC_BTN_H * s);
    else n->b0[2] = n->b1[2] = V2(-1, -1);
    return 1;
}
int nav_cube_rect(App *a, float r[4]) {
    Nav n;
    if (!nav_layout(a, &n)) return 0;
    r[0] = n.x, r[1] = n.y, r[2] = (float)VC_SIZE * n.s, r[3] = n.b1[1].y - n.y;
    return 1;
}
/* the cube's cells now, window px */
static int nav_cells(App *a, const Nav *n, vc_cell cs[27]) {
    double cx, cy, r;
    vc_geom(VC_SIZE * n->s, &cx, &cy, &r);
    return vc_cells(a->cam.yaw - a->north, a->cam.pitch, n->x + cx, n->y + cy, r, cs);
}
int nav_cube_cell(App *a, const int d[3], float *x, float *y) {
    Nav n;
    vc_cell cs[27];
    if (!nav_layout(a, &n) || !n.cube) return 0;
    int k = nav_cells(a, &n, cs);
    for (int i = 0; i < k; i++)
        if (cs[i].dir[0] == d[0] && cs[i].dir[1] == d[1] && cs[i].dir[2] == d[2]) { /* viewcube.ts cellAt: the first such cell */
            double sx = 0, sy = 0;
            for (int q = 0; q < 4; q++) sx += cs[i].poly[q].x, sy += cs[i].poly[q].y;
            *x = (float)(sx / 4), *y = (float)(sy / 4);
            return 1;
        }
    return 0;
}
static int in_rect(float x, float y, ImVec2 p0, ImVec2 p1) { return p0.x >= 0 && x >= p0.x && y >= p0.y && x < p1.x && y < p1.y; }
static int on_square(const Nav *n, float x, float y) { return n->cube && x >= n->x && y >= n->y && x < n->x + VC_SIZE * n->s && y < n->y + VC_SIZE * n->s; }
static int nav_hit(App *a, const Nav *n, float x, float y, int d[3]) {
    vc_cell cs[27];
    int k = nav_cells(a, n, cs);
    return vc_hit(cs, k, x, y, d);
}

void nav_look(App *a, double yaw, double pitch) { /* lib.rs turn_to: the camera turns about its target, the shortest way */
    anim_begin(a);
    a->cam.yaw = vc_turn_end_yaw(a->cam.yaw, yaw), a->cam.pitch = pitch;
    anim_commit(a);
}
void nav_home(App *a) { /* lib.rs `navigation` Home: the default view (project north), then fit all */
    if (nav_flat(a)) return;
    anim_begin(a);
    a->cam.yaw = vc_turn_end_yaw(a->cam.yaw, VC_HOME_YAW + a->north), a->cam.pitch = VC_HOME_PITCH;
    app_fit(a);
    anim_commit(a);
}

int nav_press(App *a, float x, float y, int button) {
    Nav n;
    if (!nav_layout(a, &n)) return 0;
    for (int b = 0; b < 4; b++)
        if (in_rect(x, y, n.b0[b], n.b1[b])) {
            if (button == SDL_BUTTON_LEFT) a->nav_btn = b + 1;
            return 1;
        }
    if (!on_square(&n, x, y)) return 0;
    if (button == SDL_BUTTON_LEFT) {
        int d[3];
        a->cube_drag = 1, a->cube_moved = 0, a->cube_x0 = a->cube_lx = x, a->cube_y0 = a->cube_ly = y;
        a->cube_ring = !nav_hit(a, &n, x, y, d); /* NAVFEEL2 cube_drag_mode press: the press decides orbit or turn for the drag */
        for (int k = 0; k < 4; k++) { /* a compass letter is the ring's, also where its disc (7.5 px) lies over the cube */
            float lx, ly;
            if (nav_letter_at(a, k, &lx, &ly) && hypotf(x - lx, y - ly) <= 7.5f * n.s) a->cube_ring = 1;
        }
    }
    return 1; /* the cube's square takes every press (the lab's canvas over the view) */
}
int nav_motion(App *a, float x, float y) {
    if (a->nav_btn) return 1;
    if (!a->cube_drag) return 0;
    Nav n;
    if (!nav_layout(a, &n) || !n.cube) { a->cube_drag = 0; return 1; }
    if (hypotf(x - a->cube_x0, y - a->cube_y0) > VC_CLICK_PX * n.s) a->cube_moved = 1;
    float dx = (x - a->cube_lx) / n.s, dy = (y - a->cube_ly) / n.s; /* logical px, as the lab's CSS px */
    if (!a->cube_moved || (dx == 0 && dy == 0)) return 1;
    a->cube_lx = x, a->cube_ly = y;
    a->anim_on = 0; /* the hand takes over from a turn */
    int d[3];
    /* on the ring (beside the cube): turn about the vertical; on the cube: orbit. NAVFEEL2 cube_drag_mode: "press" (the
     * default) keeps what the press was on for the whole drag; "pointer" decides at each event where the pointer is now
     * (viewcube.rs `show`, the lab's): a drag that started on the cube switched to a yaw-only turn, 25 % faster, whenever the
     * pointer crossed the cube's outline (the cube turns under it), and back */
    const char *cm = nset_get("cube_drag_mode");
    int pointer = cm && !strcmp(cm, "\"pointer\"");
    int ring = vc_cube_drag_ring(pointer, !a->cube_ring, pointer ? nav_hit(a, &n, x, y, d) : 0);
    double tx, ty;
    vc_cube_drag_turn(ring, dx, dy, &tx, &ty);
    vc_orbit_about(a->cam.target, &a->cam.yaw, &a->cam.pitch, tx, ty, NULL), feel_drag_sample(a, dx * n.s, ring ? 0 : dy * n.s, ring ? 4 : 3);
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
    return 1;
}
int nav_release(App *a, float x, float y) {
    Nav n;
    int had = a->cube_drag || a->nav_btn;
    if (!had) return 0;
    int lay = nav_layout(a, &n), btn = a->nav_btn, moved = a->cube_moved, cube = a->cube_drag;
    a->cube_drag = a->nav_btn = a->cube_moved = 0;
    if (!lay) return 1;
    if (btn && in_rect(x, y, n.b0[btn - 1], n.b1[btn - 1])) {
        if (btn == 1) nav_home(a);
        else if (btn == 2) app_fit_anim(a);
        else if (btn == 3) nav_fit_selection(a);
        else nav_walk(a, !a->walk_on);
        return 1;
    }
    int d[3];
    if (cube && !moved && n.cube && nav_hit(a, &n, x, y, d)) {
        double yaw, pitch;
        vc_orientation(d, &yaw, &pitch);
        nav_look(a, yaw + a->north, pitch);
    }
    return 1;
}

/* French capitals with their accents (UTF-8, Latin-1 letters): "Arrière" -> "ARRIÈRE" */
static void upper(const char *in, char *out, size_t n) {
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && k + 2 < n; p++) {
        if (*p == 0xC3 && p[1] >= 0xA0 && p[1] <= 0xBE && p[1] != 0xB7) out[k++] = (char)0xC3, out[k++] = (char)(p[1] - 0x20), p++;
        else out[k++] = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
    }
    out[k] = 0;
}
static void text_mid(ImDrawList *dl, ImFont *f, float css_px, float x, float y, ImU32 col, const char *t) { /* textAlign center, textBaseline middle */
    float size = css_px * CSS_EM;
    ImVec2 ts = ImFont_CalcTextSizeA(f, size, 1e9f, 0, t, NULL, NULL);
    ImDrawList_AddText_FontPtr(dl, f, size, V2(x - ts.x / 2, y - size * TEXT_MID), col, t, NULL, 0, NULL);
}
#define RGB(r, g, b) (0xFF000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))

void nav_draw(App *a, ImDrawList *dl) {
    Nav n;
    a->cube_hovered = 0;
    if (!nav_layout(a, &n)) { a->cube_drag = a->nav_btn = 0; return; }
    float s = n.s, mx = a->mouse_x, my = a->mouse_y;
    if (n.cube) {
        double cx, cy, r, right[3], up[3], back[3];
        vc_geom(VC_SIZE * s, &cx, &cy, &r);
        cx += n.x, cy += n.y;
        double yaw = a->cam.yaw - a->north, pitch = a->cam.pitch;
        vc_axes(yaw, pitch, right, up, back);
        vc_cell cs[27];
        int k = vc_cells(yaw, pitch, cx, cy, r, cs);
        if (!a->drag && !a->cube_drag && on_square(&n, mx, my) && !igGetIO_Nil()->WantCaptureMouse) a->cube_hovered = vc_hit(cs, k, mx, my, a->cube_hover);
        else if (a->cube_drag && !a->cube_moved) a->cube_hovered = vc_hit(cs, k, mx, my, a->cube_hover);
        if (a->cube_hovered) igSetMouseCursor(ImGuiMouseCursor_Hand);
        for (int near = 0; near < 2; near++) {
            if (near) { /* the cells, back to front, between the ring's halves */
                for (int i = 0; i < k; i++) {
                    int face = (cs[i].dir[0] != 0) + (cs[i].dir[1] != 0) + (cs[i].dir[2] != 0) == 1;
                    int hov = a->cube_hovered && !memcmp(a->cube_hover, cs[i].dir, sizeof cs[i].dir);
                    ImVec2 q[4];
                    for (int c = 0; c < 4; c++) q[c] = V2((float)cs[i].poly[c].x, (float)cs[i].poly[c].y);
                    ImDrawList_AddConvexPolyFilled(dl, q, 4, hov ? C_INK : face ? RGB(214, 214, 214) : RGB(196, 196, 196), 0);
                    ImDrawList_AddPolyline(dl, q, 4, RGB(150, 150, 150), 0.6f * s, ImDrawFlags_Closed);
                }
            }
            /* the compass ring under the cube, in the horizontal plane: 48 segments 5 px wide, round caps */
            for (int seg = 0; seg < 48; seg++) {
                double a0 = seg / 48.0 * 2 * NV_PI, a1 = (seg + 1) / 48.0 * 2 * NV_PI, pm[3], p0[3], p1[3];
                vc_ring_point((a0 + a1) / 2, pm);
                if ((pm[0] * back[0] + pm[1] * back[1] + pm[2] * back[2] >= 0) != near) continue;
                vc_ring_point(a0, p0), vc_ring_point(a1, p1);
                vc_p2 q0 = vc_to_screen(p0, right, up, cx, cy, r), q1 = vc_to_screen(p1, right, up, cx, cy, r);
                ImDrawList_AddLine(dl, V2((float)q0.x, (float)q0.y), V2((float)q1.x, (float)q1.y), RGB(90, 90, 90), 5 * s, 0);
                ImDrawList_AddCircleFilled(dl, V2((float)q0.x, (float)q0.y), 2.5f * s, RGB(90, 90, 90), 12);
                ImDrawList_AddCircleFilled(dl, V2((float)q1.x, (float)q1.y), 2.5f * s, RGB(90, 90, 90), 12);
            }
            for (int l = 0; l < 4; l++) {
                double wp[3];
                vc_letter_point(l, wp);
                if ((wp[0] * back[0] + wp[1] * back[1] + wp[2] * back[2] >= 0) != near) continue;
                vc_p2 p = vc_to_screen(wp, right, up, cx, cy, r);
                ImDrawList_AddCircleFilled(dl, V2((float)p.x, (float)p.y), 7.5f * s, RGB(70, 70, 70), 0);
                static const char *const LT[4] = {"N", "E", "S", "W"};
                text_mid(dl, a->f_text, 10 * s, (float)p.x, (float)p.y, l == 0 ? RGB(255, 90, 90) : RGB(255, 255, 255), LT[l]);
            }
        }
        /* the faces' labels, centred on the faces turned to the viewer (the UI's language, in capitals) */
        static const int F[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        static const char *const FK[6] = {"native.cube.right", "native.cube.left", "native.cube.back", "native.cube.front", "native.cube.top", "native.cube.bottom"};
        for (int f = 0; f < 6; f++) {
            if (F[f][0] * back[0] + F[f][1] * back[1] + F[f][2] * back[2] <= 0.25) continue;
            double p3[3] = {F[f][0], F[f][1], F[f][2]};
            vc_p2 p = vc_to_screen(p3, right, up, cx, cy, r);
            char lab[64];
            upper(T(a, FK[f]), lab, sizeof lab);
            text_mid(dl, a->f_text, 9 * s, (float)p.x, (float)p.y, RGB(60, 60, 60), lab);
        }
    }
    /* Home and Fit all (viewcube.ts `button`: 64 x 22, a 1 px stone border, radius 8, the sheet, 13 px ink text) */
    static const char *const BK[4] = {"native.nav.home", "native.fit", "native.nav.fitSel", "native.nav.walk"},
                             *const TK[4] = {"native.nav.homeTip", "native.nav.fitTip", "native.nav.fitSelTip", "native.nav.walkTip"};
    for (int b = 0; b < 4; b++) {
        if (n.b0[b].x < 0) continue;
        ImDrawList_AddRectFilled(dl, n.b0[b], n.b1[b], b == 3 && a->walk_on ? C_SUNK : C_SHEET, 8 * s, 0); /* Walk: pressed while on */
        ImDrawList_AddRect(dl, n.b0[b], n.b1[b], C_STONE, 8 * s, 1 * s, 0); /* (ImGui puts the line on the pixels inside) */
        text_mid(dl, a->f_text, 13 * s, (n.b0[b].x + n.b1[b].x) / 2, (n.b0[b].y + n.b1[b].y) / 2, C_INK, T(a, BK[b]));
        if (in_rect(mx, my, n.b0[b], n.b1[b]) && !a->drag && !a->cube_drag && !igGetIO_Nil()->WantCaptureMouse) igSetMouseCursor(ImGuiMouseCursor_Hand), igSetTooltip("%s", T(a, TK[b]));
    }
}

/* NAVCUBE: Top as the lab's (glviewport.ts viewActions.top, ribbon.rs): from above at pitch 1.5, north up (project north),
 * the projection and the framing kept (it was orthographic and fitted: the ribbon's Orthographic switch then said
 * perspective while the camera was orthographic) */
void view_top(App *a) {
    if (a->view_name[0]) return; /* a plan or a section: already square on */
    feel_cam_taken(a);
    a->cam.yaw = vc_turn_end_yaw(a->cam.yaw, -NV_PI / 2 + a->north), a->cam.pitch = 1.5;
    a->dirty = 1;
}
void view_home(App *a) {
    feel_cam_taken(a);
    a->cam.yaw = VC_HOME_YAW + a->north, a->cam.pitch = VC_HOME_PITCH, a->cam.ortho = 0;
    app_fit(a);
}

/* A view of `query views` shown: the core opens its tab (calls.rs: tab open), its box comes from
 * query view_clip (a plan: from the level's floor to its top, a section: its depth); here an
 * orthographic camera looks along it and the box clips the 3D (the cut is not yet drawn as on paper).
 * NULL: the 3D view again. */
void view_set(App *a, const char *name) {
    feel_cam_taken(a);
    const JrVal *v = a->views.root;
    if (v && v->type == JR_OBJ) v = jr_get(v, "views");
    const JrVal *row = NULL;
    for (size_t k = 0; v && v->type == JR_ARR && k < v->n; k++)
        if (name ? !strcmp(js(&v->items[k], "name"), name) : !strcmp(js(&v->items[k], "type"), "three_d")) row = &v->items[k];
    Buf b, o;
    buf_init(&b), buf_init(&o);
    if (!name || !row) { /* the 3D view: its tab active again in the core (a plan's clip off) */
        if (row) {
            buf_puts(&b, "{\"op\":\"open\",\"tab\":{\"type\":\"view\",\"id\":"), json_str(&b, js(row, "id")), buf_puts(&b, "}}");
            core_call(a, "tab", NULL, buf_cstr(&b), &o);
        }
        nv_render_set_clip(a->r, 0, NULL, NULL);
        a->view_name[0] = 0;
        view_home(a);
        core_visibility(a); /* the section box (if on) again */
        buf_free(&b), buf_free(&o);
        return;
    }
    buf_puts(&b, "{\"op\":\"open\",\"tab\":{\"type\":\"view\",\"id\":"), json_str(&b, js(row, "id")), buf_puts(&b, "}}");
    int st = core_call(a, "tab", NULL, buf_cstr(&b), &o);
    if (st != CC_OK) {
        snprintf(a->notice, sizeof a->notice, "%.*s", (int)(o.len < 300 ? o.len : 300), o.p ? o.p : ""), a->notice_t = app_now();
        buf_free(&b), buf_free(&o);
        return;
    }
    snprintf(a->view_name, sizeof a->view_name, "%s", name);
    a->view_clip = 0;
    Json c = {0};
    core_query(a, "view_clip", NULL, &c);
    const JrVal *clip = c.root ? jr_get(c.root, "clip") : NULL, *mn = clip ? jr_get(clip, "min") : NULL, *mx = clip ? jr_get(clip, "max") : NULL;
    const char *type = js(c.root, "type");
    if (mn && mx && mn->type == JR_ARR && mx->type == JR_ARR && mn->n == 3 && mx->n == 3) {
        double lo[3], hi[3];
        for (int i = 0; i < 3; i++) {
            double k = a->core_origin[i] - a->origin0[i];
            lo[i] = mn->items[i].num + k, hi[i] = mx->items[i].num + k;
        }
        const JrVal *cut = jr_get(c.root, "cut"); /* a plan: what is below its cut height (the cut itself as on paper: not yet) */
        if (cut && cut->type == JR_NUM) {
            double z = cut->num + a->core_origin[2] - a->origin0[2];
            if (z > lo[2] && z < hi[2]) hi[2] = z;
        }
        nv_render_set_clip(a->r, 1, lo, hi);
        memcpy(a->view_lo, lo, sizeof lo), memcpy(a->view_hi, hi, sizeof hi), a->view_clip = 1;
        double slo[3], shi[3];
        int any = scene_box(a, slo, shi);
        for (int i = 0; i < 2 && any; i++) lo[i] = fmax(lo[i], slo[i]), hi[i] = fmin(hi[i], shi[i]); /* the fit: what the box holds */
        if (lo[0] < hi[0] && lo[1] < hi[1]) nv_cam_fit_box(&a->cam, lo, hi);
    }
    if (!strcmp(type, "section")) {
        const JrVal *d = jr_get(c.root, "dir");
        double dx = d && d->type == JR_ARR && d->n == 2 ? d->items[0].num : 0, dy = d && d->type == JR_ARR && d->n == 2 ? d->items[1].num : 1;
        a->cam.yaw = atan2(-dy, -dx), a->cam.pitch = 0; /* looking along the section's direction */
    } else a->cam.yaw = -NV_PI / 2, a->cam.pitch = 1.5707; /* a plan: from above */
    a->cam.ortho = 1;
    json_free(&c);
    buf_free(&b), buf_free(&o);
    a->dirty = 1;
}

/* ---- NAVCUBE: 3D navigation at the lab's and the Rust viewer's level (glviewport.ts NAV1, gl/nav.ts; lib.rs wheel_pivot,
 * orbit_pivot_at, handle_view_input): the point under the pointer is the depth the last 3D frame left there (app.c's probe,
 * one pixel read back, no CPU pick), else the plane through the target facing the viewer ---- */
/* the point under (x, y) (window px) in the last picture: 1 a point of the geometry, 0 none known (nothing there, or not read) */
int nav_point_at(App *a, float x, float y, double p[3]) {
    if (a->probe_ok != 1 || fabsf(a->probe_x - x) > 0.5f || fabsf(a->probe_y - y) > 0.5f) return 0;
    memcpy(p, a->probe_p, sizeof a->probe_p);
    return 1;
}
/* the plane through the target facing the viewer, under (x, y) (Camera::on_target_plane) */
static void target_plane_at(App *a, float x, float y, double p[3]) {
    double o[3], d[3];
    nv_cam_ray(&a->cam, x - a->vx, y - a->vy, a->vw, a->vh, o, d);
    vc_on_target_plane(a->cam.target, a->cam.yaw, a->cam.pitch, a->cam.dist, o, d, p);
}
/* the selection's box (scene mm; lo = its centre when hi is NULL): the core's (cc_session_selection_bounds: the open model's
 * selected elements, or the linked element) */
int nav_selection_box(App *a, double lo[3], double *hi) {
    if (!a->selected || !a->ses) return 0;
    double l[3], h[3];
    nv_ses_wr(a->loader);
    int any = cc_session_selection_bounds(a->ses, l, h);
    nv_ses_unwr(a->loader);
    if (!any || !(l[0] <= h[0])) return 0;
    for (int i = 0; i < 3; i++) {
        double k = a->core_origin[i] - a->origin0[i]; /* the open scene's frame to the app's */
        l[i] += k, h[i] += k;
    }
    if (hi) memcpy(lo, l, sizeof l), memcpy(hi, h, sizeof h);
    else for (int i = 0; i < 3; i++) lo[i] = (l[i] + h[i]) / 2;
    return 1;
}
/* Rust's "Fit sel." (lib.rs fit_selection): the camera fitted to the selection's box, its angles kept, animated */
void nav_fit_selection(App *a) {
    double lo[3], hi[3];
    if (!nav_selection_box(a, lo, hi)) return;
    anim_begin(a);
    int ortho = a->cam.ortho;
    double yaw = a->cam.yaw, pitch = a->cam.pitch;
    nv_cam_fit_box(&a->cam, lo, hi);
    a->cam.ortho = ortho, a->cam.yaw = yaw, a->cam.pitch = pitch;
    anim_commit(a);
}
/* lib.rs handle_view_input, the wheel: zoom about the geometry under the cursor (in a plan: the plane, depth changes nothing on
 * screen), kept while only the wheel moves the camera (the same pointer, the camera of the last zoom); factor < 1 zooms in. An
 * orthographic camera's half height follows the distance (the framed size kept by the switch, as the lab's h = d tan(fov/2)). */
void nav_zoom(App *a, double factor, float x, float y) {
    double p[3], o[3], d[3], e[3], fw[3];
    nv_cam_ray(&a->cam, x - a->vx, y - a->vy, a->vw, a->vh, o, d);
    nv_cam_eye(&a->cam, e);
    for (int i = 0; i < 3; i++) fw[i] = a->cam.target[i] - e[i];
    double fl = sqrt(fw[0] * fw[0] + fw[1] * fw[1] + fw[2] * fw[2]);
    for (int i = 0; i < 3 && fl > 0; i++) fw[i] /= fl;
    double df = d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2];
    int kept = a->zoom_kept && a->zoom_px == x && a->zoom_py == y && !memcmp(&a->zoom_cam, &a->cam, sizeof a->cam), geo = 0;
    if (kept) memcpy(p, a->zoom_pivot, sizeof p);
    else if (!a->view_name[0] && nav_point_at(a, x, y, p) && !memcmp(&a->probe_cam, &a->cam, sizeof a->cam)) geo = 1;
    else if (!a->view_name[0] && !a->cam.ortho && a->zoom_depth > 0 && df > 1e-6) /* nothing under the cursor (the sky): the last
                                                                                     * pivot's depth along the view, never infinity */
        for (int i = 0; i < 3; i++) p[i] = o[i] + d[i] * a->zoom_depth / df;
    else target_plane_at(a, x, y, p);
    if (geo) a->zoom_depth = (p[0] - e[0]) * fw[0] + (p[1] - e[1]) * fw[1] + (p[2] - e[2]) * fw[2];
    a->anim_on = 0;
    double dp = sqrt((p[0] - e[0]) * (p[0] - e[0]) + (p[1] - e[1]) * (p[1] - e[1]) + (p[2] - e[2]) * (p[2] - e[2]));
    double dolly = nset_num("zoom_dolly_mm", 400), step_min = nset_num("zoom_dolly_step_mm", 100) * nset_num("zoom_speed", 1);
    double st = !a->cam.ortho && !a->view_name[0] ? vc_zoom_dolly(dp, factor, dolly, step_min) : 0; /* NAVFEEL: viewcube.c, pure */
    if (st > 0) {
        /* very close to the pivot: dolly through by a minimum step along the cursor's ray (into the building), the pivot read
         * again at each step (not kept: the next surface comes from the next frame) */
        for (int i = 0; i < 3; i++) a->cam.target[i] += d[i] * st;
        a->zoom_kept = 0, a->zoom_dollies++;
    } else {
        double f = vc_zoom_at(a->cam.target, &a->cam.dist, factor, p); /* about the pivot: never through it (f > 0) */
        if (a->cam.ortho) a->cam.ortho_h *= f;
        memcpy(a->zoom_pivot, p, sizeof p), a->zoom_px = x, a->zoom_py = y, a->zoom_cam = a->cam, a->zoom_kept = 1;
    }
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
}
/* NAVCUBE (the owner: "zoom speed is like light speed, it should feel a bit relative to the distance"): `steps` notches (a
 * touchpad's fractions of one) as one zoom about the point under the cursor. A notch is the lab's 100 px (e^(0.001 px), x0.905),
 * times zoom_speed (0.25 .. 4); each event moves the camera at most zoom_step_max (12 %) of its distance to the pivot; the
 * zoom over the last second is at most zoom_rate_max (x3 a second) either way, so a touchpad's kinetic stream (SDL does not flag
 * momentum) cannot fly; kind: 1 2 a mouse wheel, 3 a touchpad, 4 a pinch, 5 a key. The session log says each second's zoom. */
void nav_zoom_step(App *a, double steps, int kind, float x, float y) {
    static vc_zoom_state zst; /* NAVFEEL: the arithmetic is viewcube.c's vc_zoom_step (pure: the parity table calls it) */
    double sp = nset_num("zoom_speed", 1), now = app_now();
    vc_zoom_out z = vc_zoom_step(&zst, steps, kind, sp, nset_num("zoom_step_max", 0.12), nset_num("zoom_rate_max", 3), now);
    double lf = z.lf;
    int clamped = z.clamped;
    if (!(sp >= 0.25)) sp = 0.25;
    if (sp > 4) sp = 4;
    /* the session log: each second's zoom, by device */
    static double t0, sum;
    static int n, nclamp, last_kind;
    if (now - t0 > 1000 || kind != last_kind) {
        static const char *const K[6] = {"", "a mouse wheel", "a mouse wheel (high-resolution)", "a touchpad", "a pinch", "keys"};
        if (n) slog("zoom: %s, %d events in %.0f ms: x%.3f (%d clamped or rate-limited), zoom_speed %.2f", K[last_kind < 0 || last_kind > 5 ? 0 : last_kind], n, now - t0 < 1000 ? now - t0 : 1000.0, exp(sum), nclamp, sp);
        t0 = now, sum = 0, n = 0, nclamp = 0, last_kind = kind;
    }
    n++, sum += lf, nclamp += clamped != 0;
    a->zoom_events++, a->zoom_clamped += clamped != 0;
    /* NAVFEEL nav_smoothing_ms: the step eased toward its exact end about the same pivot (feel.c); 0: applied at once */
    if (lf != 0 && !feel_zoom(a, lf, kind, x, y)) nav_zoom(a, exp(lf), x, y);
}
/* a drag's move (dx, dy window px since the last): an orbit about the pivot picked under the press (else the target: the
 * selection's centre is not known here), or a pan that keeps the grabbed point under the pointer */
void nav_drag(App *a, float dx, float dy, int pan) {
    float s = a->scale > 0 ? a->scale : 1;
    feel_cam_taken(a);
    a->anim_on = 0; /* the hand takes over from a turn */
    if (pan) {
        double e[3], q[3], f[3], sv[3], u[3];
        nv_cam_eye(&a->cam, e);
        if (!a->pan_grab) { /* the grabbed point's distance along the view (the target's when nothing is under the press) */
            a->pan_grab = 1, a->pan_depth = 0;
            if (nav_point_at(a, a->dx0, a->dy0, q) && !a->cam.ortho) {
                double fw[3] = {a->cam.target[0] - e[0], a->cam.target[1] - e[1], a->cam.target[2] - e[2]}, l = sqrt(fw[0] * fw[0] + fw[1] * fw[1] + fw[2] * fw[2]);
                double dd = l > 0 ? ((q[0] - e[0]) * fw[0] + (q[1] - e[1]) * fw[1] + (q[2] - e[2]) * fw[2]) / l : 0;
                if (dd > 1) a->pan_depth = dd;
            }
        }
        for (int i = 0; i < 3; i++) f[i] = a->cam.target[i] - e[i];
        double fl = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        if (fl < 1e-12) return;
        for (int i = 0; i < 3; i++) f[i] /= fl;
        sv[0] = f[1], sv[1] = -f[0], sv[2] = 0; /* render.c cam_axes */
        double sl = sqrt(sv[0] * sv[0] + sv[1] * sv[1]);
        if (sl < 1e-9) sv[0] = -sin(a->cam.yaw), sv[1] = cos(a->cam.yaw), sl = 1;
        for (int i = 0; i < 3; i++) sv[i] /= sl;
        u[0] = sv[1] * f[2] - sv[2] * f[1], u[1] = sv[2] * f[0] - sv[0] * f[2], u[2] = sv[0] * f[1] - sv[1] * f[0];
        double half = a->cam.ortho ? a->cam.ortho_h : (a->pan_depth > 0 ? a->pan_depth : a->cam.dist) * tan(NV_FOV_Y / 2);
        double k = 2 * half / (a->vh > 0 ? a->vh : 1);
        for (int i = 0; i < 3; i++) a->cam.target[i] += -dx * k * sv[i] + dy * k * u[i];
    } else {
        /* the pivot, picked when the drag starts (lib.rs orbit_pivot_at): the geometry under the press (the depth the last 3D
         * frame left there, read back while the pointer rested or by the press's own frame), else the selection's centre,
         * else none (the target). Never waited for: a read not back yet is no point. */
        if (!a->orbit_pivot_set) {
            a->orbit_pivot_set = 1, a->orbit_has_pivot = 1;
            const char *from = "the geometry under the press";
            if (!nav_point_at(a, a->dx0, a->dy0, a->orbit_pivot)) {
                from = "the selection's centre";
                if (!nav_selection_box(a, a->orbit_pivot, NULL)) a->orbit_has_pivot = 0, from = "the target";
            }
            a->orbit_from = a->orbit_has_pivot ? (from[4] == 'g' ? 1 : 2) : 0;
            if (getenv("BIMBLE_DEBUG_NAV")) slog("orbit: about %s", from);
        }
        vc_orbit_about(a->cam.target, &a->cam.yaw, &a->cam.pitch, dx / s * VC_ORBIT_RAD_PX, dy / s * VC_ORBIT_RAD_PX, a->orbit_has_pivot ? a->orbit_pivot : NULL);
    }
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
}
/* where the orbit turns about, while it does (lib.rs handle_view_input: a 4 px disc in the selection's blue, a white ring) */
void nav_pivot_draw(App *a, ImDrawList *dl) {
    if (a->drag != 1 || !a->drag_moved || !a->orbit_pivot_set || !a->orbit_has_pivot || a->view_name[0]) return;
    double q[2];
    if (!nv_cam_project(&a->cam, a->orbit_pivot, a->vw, a->vh, q)) return;
    float s = a->scale;
    ImVec2 c = V2(a->vx + (float)q[0], a->vy + (float)q[1]);
    ImDrawList_AddCircleFilled(dl, c, 4 * s, RGB(31, 78, 140), 0);
    ImDrawList_AddCircle(dl, c, 4 * s, RGB(255, 255, 255), 0, 1.5f * s, 0);
}

/* ---- NAVCUBE: for the driver (drive.c): what is shown, where a compass letter and a button are ---- */
int nav_state(App *a) { /* 0 nothing, 1 Fit all alone (a plan), 2 the cube, Home and Fit all */
    Nav n;
    return !nav_layout(a, &n) ? 0 : n.cube ? 2 : 1;
}
int nav_letter_at(App *a, int k, float *x, float *y) {
    Nav n;
    if (!nav_layout(a, &n) || !n.cube) return 0;
    double cx, cy, r, right[3], up[3], back[3], wp[3];
    vc_geom(VC_SIZE * n.s, &cx, &cy, &r);
    vc_axes(a->cam.yaw - a->north, a->cam.pitch, right, up, back);
    vc_letter_point(k, wp);
    vc_p2 p = vc_to_screen(wp, right, up, n.x + cx, n.y + cy, r);
    *x = (float)p.x, *y = (float)p.y;
    return 1;
}
int nav_button_at(App *a, int b, float *x, float *y) { /* 0 Home, 1 Fit all, 2 Fit selection: its centre */
    Nav n;
    if (!nav_layout(a, &n) || n.b0[b].x < 0) return 0;
    *x = (n.b0[b].x + n.b1[b].x) / 2, *y = (n.b0[b].y + n.b1[b].y) / 2;
    return 1;
}

/* ---- NAVCUBE: the navigation's keys (the key table's effects, docs/spec/navigation.md): arrows orbit by 15 degrees about the
 * target, Shift + arrows pan by 10 % of the view's height, + - Page Up / Down zoom one notch about the view's centre, Home the
 * Home view, G walk mode ---- */
int nav_key(App *a, const char *e) {
    if (a->screen_kind != SCR_MAIN || a->show != SHOW_VIEW) return 0;
    if (strcmp(e, "zoom_in") && strcmp(e, "zoom_out")) feel_cam_taken(a); /* NAVFEEL: (a zoom key adds to the easing) */
    int flat = nav_flat(a);
    double st = 15 * NV_PI / 180;
    a->anim_on = 0;
    if (!strncmp(e, "orbit_", 6)) {
        if (flat) return 0;
        double dx = !strcmp(e + 6, "left") ? -st : !strcmp(e + 6, "right") ? st : 0, dy = !strcmp(e + 6, "up") ? st : !strcmp(e + 6, "down") ? -st : 0;
        anim_begin(a);
        vc_orbit_about(a->cam.target, &a->cam.yaw, &a->cam.pitch, dx, dy, NULL);
        anim_commit(a);
        return 1;
    }
    if (!strncmp(e, "pan_", 4)) {
        float k = a->vh * 0.1f;
        float dx = !strcmp(e + 4, "left") ? k : !strcmp(e + 4, "right") ? -k : 0, dy = !strcmp(e + 4, "up") ? k : !strcmp(e + 4, "down") ? -k : 0;
        a->dx0 = a->vx + a->vw / 2, a->dy0 = a->vy + a->vh / 2, a->pan_grab = 0;
        nav_drag(a, dx, dy, 1);
        a->pan_grab = 0;
        return 1;
    }
    if (!strcmp(e, "zoom_in") || !strcmp(e, "zoom_out")) {
        nav_zoom_step(a, !strcmp(e, "zoom_in") ? 1 : -1, 5, a->vx + a->vw / 2, a->vy + a->vh / 2);
        return 1;
    }
    if (!strcmp(e, "home_view")) { if (flat) return 0; nav_home(a); return 1; }
    if (!strcmp(e, "walk")) { if (flat) return 0; nav_walk(a, !a->walk_on); return 1; }
    return 0;
}

/* ---- NAVCUBE walk mode (the owner, 30 Nov: "maybe an 'edit mode' like vim with asdw like video games"; docs/spec/navigation.md):
 * first person, the eye is the pivot. W S along the view's horizontal direction (walk_fly: the true view direction), A D strafe,
 * Q E down and up (the only change of the eye's height), Shift x4, Ctrl x1/4; a drag looks from the eye; the wheel changes
 * the speed. Time-based with a 150 ms linear ramp (a 1 s hold moves exactly speed x 1 s: the ramp up and down cancel). No
 * collision: walls are walked through. While on, the letter shortcuts are suspended (app.c) and the status bar says so. ---- */
void nav_walk(App *a, int on) {
    if (on == a->walk_on) return;
    feel_cam_taken(a);
    a->walk_on = on, a->walk_held = 0, a->walk_v[0] = a->walk_v[1] = a->walk_v[2] = 0, a->walk_t = app_now();
    if (on) {
        a->anim_on = 0, a->cam.ortho = 0; /* first person is perspective */
        if (!(a->walk_speed > 0)) {
            double lo[3], hi[3], dg = 84000; /* a building's scale: 1.4 m/s */
            if (scene_box(a, lo, hi)) dg = sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
            a->walk_speed = fmin(20000, fmax(500, dg / 60));
        }
        slog("walk mode on: %.1f m/s", a->walk_speed / 1000);
    } else slog("walk mode off: orbiting about the point %.1f m in front of the eye", a->cam.dist / 1000);
    a->dirty = 1;
}
int nav_walk_key(App *a, SDL_Scancode sc, int down) {
    if (!a->walk_on) return 0;
    unsigned bit = sc == SDL_SCANCODE_W ? 1 : sc == SDL_SCANCODE_S ? 2 : sc == SDL_SCANCODE_A ? 4 : sc == SDL_SCANCODE_D ? 8 : sc == SDL_SCANCODE_Q ? 16 : sc == SDL_SCANCODE_E ? 32 : 0;
    if (bit) {
        if (down) a->walk_held |= bit;
        else a->walk_held &= ~bit;
        if (down && !a->walk_held) a->walk_t = app_now();
        return 1;
    }
    if (down && (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_G)) { nav_walk(a, 0); return 1; }
    return 0;
}
void nav_walk_tick(App *a) {
    if (!a->walk_on) return;
    double now = app_now(), dt = (now - a->walk_t) / 1000;
    a->walk_t = now;
    if (dt > 0.1) dt = 0.1; /* a stall (a long frame) is not a jump */
    if (dt <= 0) return;
    SDL_Keymod mod = SDL_GetModState();
    double sp = a->walk_speed * ((mod & SDL_KMOD_SHIFT) ? 4 : 1) * ((mod & SDL_KMOD_CTRL) ? 0.25 : 1);
    double cy = cos(a->cam.yaw), sy = sin(a->cam.yaw), cp = cos(a->cam.pitch), spt = sin(a->cam.pitch);
    int fly = nset_num("walk_fly", 0) != 0;
    double fw[3] = {-cy * (fly ? cp : 1), -sy * (fly ? cp : 1), fly ? -spt : 0}, rt[3] = {-sy, cy, 0}, up[3] = {0, 0, 1};
    unsigned h = a->walk_held;
    if (h || a->walk_v[0] || a->walk_v[1] || a->walk_v[2]) feel_cam_taken(a);
    double kf = (h & 1 ? 1 : 0) - (h & 2 ? 1 : 0), kr = (h & 8 ? 1 : 0) - (h & 4 ? 1 : 0), ku = (h & 32 ? 1 : 0) - (h & 16 ? 1 : 0);
    double want[3], dv[3], n = 0;
    for (int i = 0; i < 3; i++) want[i] = (fw[i] * kf + rt[i] * kr + up[i] * ku) * sp, dv[i] = want[i] - a->walk_v[i], n += dv[i] * dv[i];
    n = sqrt(n);
    double acc = a->walk_speed * ((mod & SDL_KMOD_SHIFT) ? 4 : 1) / 0.15 * dt; /* 150 ms to full speed, or to a stop */
    double k = n > acc ? acc / n : 1;
    double moved = 0;
    for (int i = 0; i < 3; i++) {
        double v0 = a->walk_v[i];
        a->walk_v[i] += dv[i] * k;
        a->cam.target[i] += (v0 + a->walk_v[i]) / 2 * dt; /* the eye moves with the target: the angles and distance kept */
        moved += fabs(a->walk_v[i]) + fabs(v0);
    }
    if (moved > 0) a->moving = 1, a->last_move = now, a->dirty = 1;
}
/* a drag in walk mode looks around from the eye (first person): the eye stays, the target turns about it */
void nav_walk_look(App *a, float dx, float dy) {
    float s = a->scale > 0 ? a->scale : 1;
    feel_cam_taken(a);
    double e[3];
    nv_cam_eye(&a->cam, e);
    a->cam.yaw -= dx / s * 0.004, a->cam.pitch += dy / s * 0.004; /* the look follows the pointer (right: looks right; up: looks up) */
    if (a->cam.pitch > VC_PITCH_LIMIT) a->cam.pitch = VC_PITCH_LIMIT;
    if (a->cam.pitch < -VC_PITCH_LIMIT) a->cam.pitch = -VC_PITCH_LIMIT;
    double cp = cos(a->cam.pitch);
    a->cam.target[0] = e[0] - a->cam.dist * cp * cos(a->cam.yaw), a->cam.target[1] = e[1] - a->cam.dist * cp * sin(a->cam.yaw),
    a->cam.target[2] = e[2] - a->cam.dist * sin(a->cam.pitch);
    a->moving = 1, a->last_move = app_now(), a->dirty = 1;
}
