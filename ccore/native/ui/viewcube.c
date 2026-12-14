/* The view cube's geometry (ticket NAVCUBE): viewcube.ts's functions in C, line for line (see viewcube.h). */
#include <math.h>
#include <stddef.h>
#include "viewcube.h"

/* the same rounding as JavaScript's: no fused multiply-add (aarch64 fuses a * b + c by default: the depths of two cells
 * then differ in the last bit where the lab's are equal, and the sort puts them in another order) */
#pragma STDC FP_CONTRACT OFF

#define VC_PI 3.14159265358979323846

const int VC_DIRS[26][3] = {
    {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, 1, 0}, {1, 0, 0}, {-1, 0, 0},                                   /* faces */
    {0, -1, 1}, {0, 1, 1}, {1, 0, 1}, {-1, 0, 1}, {0, -1, -1}, {0, 1, -1}, {1, 0, -1}, {-1, 0, -1},          /* edges */
    {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}, {-1, -1, 0},                                                        /* (vertical) */
    {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}, {-1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}, {-1, -1, -1}};   /* corners */

static double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const double a[3], const double b[3], double o[3]) {
    double t[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    o[0] = t[0], o[1] = t[1], o[2] = t[2];
}
static double sign(double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

void vc_orientation(const int d[3], double *yaw, double *pitch) {
    double l = sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]);
    if (l == 0) l = 1;
    double v[3] = {d[0] / l, d[1] / l, d[2] / l};
    if (hypot(v[0], v[1]) < 1e-6) { /* straight above or below: keep north up (yaw -90 degrees: looking towards +Y) */
        *yaw = -VC_PI / 2, *pitch = sign(v[2]) * VC_PITCH_LIMIT;
        return;
    }
    *yaw = atan2(v[1], v[0]), *pitch = asin(v[2]);
}

const char *vc_label(const int d[3]) {
    if (d[0] == 0 && d[1] == 0 && d[2] == 1) return "TOP";
    if (d[0] == 0 && d[1] == 0 && d[2] == -1) return "BOTTOM";
    if (d[0] == 0 && d[1] == -1 && d[2] == 0) return "FRONT";
    if (d[0] == 0 && d[1] == 1 && d[2] == 0) return "BACK";
    if (d[0] == 1 && d[1] == 0 && d[2] == 0) return "RIGHT";
    if (d[0] == -1 && d[1] == 0 && d[2] == 0) return "LEFT";
    return NULL;
}

void vc_axes(double yaw, double pitch, double right[3], double up[3], double back[3]) {
    double cp = cos(pitch), sp = sin(pitch);
    back[0] = cp * cos(yaw), back[1] = cp * sin(yaw), back[2] = sp;
    double wup[3] = {0, 0, 1}; /* the viewport camera's "up" near the poles */
    if (fabs(pitch) > 1.55) wup[0] = -cos(yaw), wup[1] = -sin(yaw), wup[2] = 0;
    cross(wup, back, right);
    double n = sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
    if (n > 1e-9) right[0] /= n, right[1] /= n, right[2] /= n;
    else right[0] = 1, right[1] = 0, right[2] = 0;
    cross(back, right, up);
}

vc_p2 vc_to_screen(const double p[3], const double right[3], const double up[3], double cx, double cy, double r) {
    vc_p2 q = {cx + dot(p, right) * r, cy - dot(p, up) * r};
    return q;
}

int vc_cells(double yaw, double pitch, double cx, double cy, double r, vc_cell out[27]) {
    double right[3], up[3], back[3];
    vc_axes(yaw, pitch, right, up, back);
    const double bands[3][2] = {{-1, -1 + VC_BAND}, {-1 + VC_BAND, 1 - VC_BAND}, {1 - VC_BAND, 1}};
    int n = 0;
    for (int axis = 0; axis < 3; axis++)
        for (int si = 0; si < 2; si++) {
            int side = si ? 1 : -1;
            double nn[3] = {0, 0, 0};
            nn[axis] = side;
            if (dot(nn, back) <= 1e-4) continue;
            int ua = (axis + 1) % 3, wa = (axis + 2) % 3;
            for (int bi = 0; bi < 3; bi++)
                for (int bj = 0; bj < 3; bj++) {
                    if (n >= 27) return n; /* (never: three faces at most) */
                    double u0 = bands[bi][0], u1 = bands[bi][1], w0 = bands[bj][0], w1 = bands[bj][1];
                    const double uw[4][2] = {{u0, w0}, {u1, w0}, {u1, w1}, {u0, w1}};
                    vc_cell *c = &out[n];
                    for (int k = 0; k < 4; k++) {
                        double p[3] = {nn[0], nn[1], nn[2]};
                        p[ua] = uw[k][0], p[wa] = uw[k][1];
                        c->poly[k] = vc_to_screen(p, right, up, cx, cy, r);
                    }
                    c->dir[0] = c->dir[1] = c->dir[2] = 0;
                    c->dir[axis] = side, c->dir[ua] = bi - 1, c->dir[wa] = bj - 1;
                    double centre[3] = {nn[0], nn[1], nn[2]};
                    centre[ua] = (u0 + u1) / 2, centre[wa] = (w0 + w1) / 2;
                    c->depth = dot(centre, back);
                    n++;
                }
        }
    for (int i = 1; i < n; i++) { /* stable, as Array.prototype.sort((a, b) => a.depth - b.depth) */
        vc_cell t = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].depth - t.depth > 0) out[j + 1] = out[j], j--;
        out[j + 1] = t;
    }
    return n;
}

static int inside(const vc_p2 poly[4], double x, double y) {
    double sg = 0; /* convex quad, either winding: the point is on the same side of every edge */
    for (int k = 0; k < 4; k++) {
        vc_p2 a = poly[k], b = poly[(k + 1) % 4];
        double c = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
        if (fabs(c) < 1e-6) continue;
        if (sg == 0) sg = sign(c);
        else if (sign(c) != sg) return 0;
    }
    return 1;
}

int vc_hit(const vc_cell *cs, int n, double x, double y, int dir[3]) {
    for (int i = n - 1; i >= 0; i--)
        if (inside(cs[i].poly, x, y)) {
            dir[0] = cs[i].dir[0], dir[1] = cs[i].dir[1], dir[2] = cs[i].dir[2];
            return 1;
        }
    return 0;
}

void vc_geom(double size, double *cx, double *cy, double *r) { *cx = size / 2, *cy = size / 2 - size * 0.08, *r = size * 0.19; }

void vc_ring_point(double a, double p[3]) { p[0] = VC_RING_R * cos(a), p[1] = VC_RING_R * sin(a), p[2] = VC_RING_Z; }

void vc_letter_point(int k, double p[3]) {
    static const double D[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}}; /* N E S W */
    p[0] = D[k & 3][0] * VC_RING_R, p[1] = D[k & 3][1] * VC_RING_R, p[2] = VC_RING_Z;
}

double vc_turn_end_yaw(double yaw, double to_yaw) {
    double tau = 2 * VC_PI, dy = fmod(to_yaw - yaw, tau); /* JS % keeps the dividend's sign, as fmod */
    if (dy > VC_PI) dy -= tau;
    else if (dy < -VC_PI) dy += tau;
    return yaw + dy;
}

int vc_turn_at(const double from[2], const double to[2], double k, double out[2]) {
    if (k < 0) k = 0;
    if (k > 1) k = 1;
    double e = k * k * (3 - 2 * k); /* smoothstep */
    out[0] = from[0] + (to[0] - from[0]) * e, out[1] = from[1] + (to[1] - from[1]) * e;
    return k >= 1;
}

/* ---- 3D navigation (nav.ts) ---- */
static void rotate(const double v[3], const double k[3], double angle, double out[3]) { /* Rodrigues */
    double c = cos(angle), s = sin(angle), kv[3], d = dot(k, v);
    cross(k, v, kv);
    double t[3];
    for (int i = 0; i < 3; i++) t[i] = v[i] * c + kv[i] * s + k[i] * d * (1 - c);
    out[0] = t[0], out[1] = t[1], out[2] = t[2];
}

void vc_orbit_about(double target[3], double *yaw, double *pitch, double dx, double dy, const double *pivot) {
    double y0 = *yaw, p0 = *pitch;
    double y1 = y0 - dx, p1 = p0 + dy;
    if (p1 > VC_PITCH_LIMIT) p1 = VC_PITCH_LIMIT;
    if (p1 < -VC_PITCH_LIMIT) p1 = -VC_PITCH_LIMIT;
    *yaw = y1, *pitch = p1;
    if (!pivot) return;
    double h[3] = {-sin(y0), cos(y0), 0}, z[3] = {0, 0, 1}, v[3] = {target[0] - pivot[0], target[1] - pivot[1], target[2] - pivot[2]};
    rotate(v, h, -(p1 - p0), v);
    rotate(v, z, y1 - y0, v);
    for (int i = 0; i < 3; i++) target[i] = pivot[i] + v[i];
}

double vc_zoom_at(double target[3], double *dist, double factor, const double pivot[3]) {
    double d = *dist * factor;
    if (d < VC_DISTANCE_MIN) d = VC_DISTANCE_MIN;
    if (d > VC_DISTANCE_MAX) d = VC_DISTANCE_MAX;
    double f = *dist > 0 ? d / *dist : 1;
    for (int i = 0; i < 3; i++) target[i] = pivot[i] + (target[i] - pivot[i]) * f;
    *dist = d;
    return f;
}

void vc_on_target_plane(const double target[3], double yaw, double pitch, double dist, const double o[3], const double d[3], double out[3]) {
    double cp = cos(pitch), f[3] = {-cp * cos(yaw) * dist, -cp * sin(yaw) * dist, -sin(pitch) * dist}; /* target - eye */
    double l = sqrt(dot(f, f));
    if (l == 0) l = 1;
    double n[3] = {f[0] / l, f[1] / l, f[2] / l}, den = dot(d, n);
    if (fabs(den) < 1e-6) { out[0] = target[0], out[1] = target[1], out[2] = target[2]; return; }
    double to[3] = {target[0] - o[0], target[1] - o[1], target[2] - o[2]}, t = dot(to, n) / den;
    for (int i = 0; i < 3; i++) out[i] = o[i] + d[i] * t;
}

double vc_wheel_factor(double px) { return exp(px * 0.001); }

vc_zoom_out vc_zoom_step(vc_zoom_state *s, double steps, int kind, double zoom_speed, double step_max, double rate_max, double now_ms) {
    (void)kind;
    vc_zoom_out o = {0, 0};
    double sp = zoom_speed, mx = step_max, rate = rate_max;
    if (!(sp >= 0.25)) sp = 0.25;
    if (sp > 4) sp = 4;
    if (!(mx > 0.01 && mx < 0.9)) mx = 0.12;
    if (!(rate > 1.01)) rate = 3;
    double lf = -steps * VC_WHEEL_NOTCH_PX * 0.001 * sp; /* < 0 zooms in */
    double cap = -log(1 - mx);                           /* 12 % of the distance a step, either way */
    if (lf > cap) lf = cap, o.clamped = 1;
    if (lf < -cap) lf = -cap, o.clamped = 1;
    double used = 0; /* the same direction's zoom in the last second */
    for (unsigned i = 0; i < 256 && i < s->n; i++)
        if (now_ms - s->t[i] < 1000 && (s->lf[i] < 0) == (lf < 0)) used += fabs(s->lf[i]);
    double room = log(rate) - used;
    if (room <= 0) lf = 0, o.clamped = 2;
    else if (fabs(lf) > room) lf = lf < 0 ? -room : room, o.clamped = 2;
    s->t[s->n % 256] = now_ms, s->lf[s->n % 256] = lf, s->n++;
    o.lf = lf;
    return o;
}

double vc_zoom_dolly(double dist_pivot, double factor, double dolly_mm, double dolly_step_mm) {
    if (!(factor < 1) || !(dolly_mm > 0) || !(dist_pivot < dolly_mm)) return 0;
    double st = dist_pivot * (1 - factor);
    return st > dolly_step_mm ? st : dolly_step_mm;
}

int vc_cube_drag_ring(int mode_pointer, int pressed_on_cube, int now_on_cube) { return mode_pointer ? !now_on_cube : !pressed_on_cube; }
void vc_cube_drag_turn(int ring, double dx_px, double dy_px, double *dx_rad, double *dy_rad) {
    *dx_rad = dx_px * (ring ? VC_RING_RAD_PX : VC_ORBIT_RAD_PX), *dy_rad = ring ? 0 : dy_px * VC_ORBIT_RAD_PX;
}
