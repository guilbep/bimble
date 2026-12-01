/* The view cube's geometry (ticket NAVCUBE): a port, function for function, of the lab's web-ui/src/viewcube.ts,
 * itself a port of the Rust viewer's crates/bimble-viewer/src/viewcube.rs. Pure functions on the camera's angles (yaw,
 * pitch as nv_camera's: the eye at target + dist (cos p cos y, cos p sin y, sin p), z up); no ImGui, no SDL, so that
 * test/native_viewcube_test.mjs builds this file alone and compares every function with viewcube.ts's on one table of
 * inputs (the two ports cannot drift). tools.c draws the cube from these and app.c sends it the pointer.
 *   - 26 targets: 6 faces, 12 edges, 8 corners (bands of 0.35 of the half size); a direction d (each component -1, 0,
 *     1) points from the model towards the camera; orientation(d) is where the camera looks from;
 *   - the cube drawn orthographically, faces turned to the viewer only, back to front (cells), the nearest cell under a
 *     point wins (hit);
 *   - the compass ring under the cube (radius 1.6, z -1.15 in cube units), N E S W on it;
 *   - a turn to a direction: the shortest way round, smoothstep over its duration (lib.rs turn_to, animate). */
#ifndef NV_VIEWCUBE_H
#define NV_VIEWCUBE_H

#define VC_HOME_YAW (-55.0 * 3.14159265358979323846 / 180.0) /* bimble-render Camera::default (plus project north) */
#define VC_HOME_PITCH (28.0 * 3.14159265358979323846 / 180.0)
#define VC_PITCH_LIMIT 1.57  /* Camera::orbit */
#define VC_TURN_MS 300.0     /* lib.rs TURN_SECONDS */
#define VC_SIZE 120.0        /* the cube's square, logical px (lib.rs `navigation`) */
#define VC_MARGIN 8.0        /* from the view's top and right edges */
#define VC_CLICK_PX 4.0      /* a press that moves more is a drag */
#define VC_ORBIT_RAD_PX 0.008 /* a drag on the cube orbits */
#define VC_RING_RAD_PX 0.01  /* a drag on the ring turns about the vertical */
#define VC_BAND 0.35
#define VC_RING_R 1.6
#define VC_RING_Z (-1.15)
#define VC_BTN_W 64.0        /* Home and Fit all under the cube (viewcube.ts `button`) */
#define VC_BTN_H 22.0
#define VC_GAP 4.0

typedef struct { double x, y; } vc_p2;
typedef struct {
    vc_p2 poly[4];
    int dir[3];
    double depth; /* larger is nearer the viewer */
} vc_cell;

/* Camera yaw and pitch (radians) looking at the model from d (viewcube.ts orientation). */
void vc_orientation(const int d[3], double *yaw, double *pitch);
/* "TOP", "BOTTOM", "FRONT", "BACK", "RIGHT", "LEFT" for a face, else NULL. */
const char *vc_label(const int d[3]);
/* The screen axes of the camera: right, up, towards the viewer (unit, world space). */
void vc_axes(double yaw, double pitch, double right[3], double up[3], double back[3]);
/* The visible cells of a cube of half size r px centred on (cx, cy), back to front (a stable sort by depth, as
 * Array.prototype.sort); returns their number (at most 27). */
int vc_cells(double yaw, double pitch, double cx, double cy, double r, vc_cell out[27]);
/* The direction under (x, y), the nearest cell first: 1 and dir set, else 0. */
int vc_hit(const vc_cell *cs, int n, double x, double y, int dir[3]);
/* The cube's centre and half size in its square (viewcube.ts geom), px for a square of `size` px. */
void vc_geom(double size, double *cx, double *cy, double *r);
/* A point of the compass ring (angle a, radians) and a letter's place ("NESW"[k]), cube units. */
void vc_ring_point(double a, double p[3]);
void vc_letter_point(int k, double p[3]);
/* p (cube units) on screen. */
vc_p2 vc_to_screen(const double p[3], const double right[3], const double up[3], double cx, double cy, double r);
/* A turn from (yaw, pitch) to (to_yaw, to_pitch) the shortest way round: its end yaw (startTurn). */
double vc_turn_end_yaw(double yaw, double to_yaw);
/* The turn's angles at k = elapsed / duration (turnAt: smoothstep); 1 when it has arrived. */
int vc_turn_at(const double from[2], const double to[2], double k, double out[2]);
/* The 26 directions in a fixed order (faces, edges, corners). */
extern const int VC_DIRS[26][3];

/* ---- 3D navigation (web-ui/src/gl/nav.ts, the Rust viewer's bimble-render Camera and lib.rs handle_view_input), on the
 * camera's numbers: target (scene mm), yaw, pitch, distance (and an orthographic camera's half height, kept as
 * distance x tan(fov / 2) as the lab's: the framed size kept by the orthographic switch) ---- */
#define VC_DISTANCE_MIN 10.0  /* Camera::zoom_at: 10 mm .. 1e8 mm */
#define VC_DISTANCE_MAX 1e8
/* Camera::orbit, then (pivot not NULL) Camera::orbit_about: the camera turns rigidly about the pivot by the turn made (the
 * pitch clamped to +-1.57): about Z, then about the horizontal axis of the view (nav.ts orbitAbout). */
void vc_orbit_about(double target[3], double *yaw, double *pitch, double dx, double dy, const double *pivot);
/* Camera::zoom_at: the camera scaled about the pivot (it stays where it is on screen); the factor applied is the clamped
 * one, returned (nav.ts zoomAt). */
double vc_zoom_at(double target[3], double *dist, double factor, const double pivot[3]);
/* Camera::on_target_plane: where the ray meets the plane through the target facing the viewer (nav.ts onTargetPlane). */
void vc_on_target_plane(const double target[3], double yaw, double pitch, double dist, const double o[3], const double d[3], double out[3]);
/* The wheel's factor for `px` pixels of scroll (nav.ts wheelFactor: e^(0.001 px); < 1 zooms in). */
double vc_wheel_factor(double px);

/* ---- The zoom step (docs/spec/navigation.md "Zoom step"; NAVFEEL: pure, so the C <-> TS parity table calls it as
 * gl/nav.ts zoomStep). One event of `steps` notches (a touchpad's fractions count by their share; > 0 zooms in) of
 * device `kind` (1 a wheel, 2 a high-resolution wheel, 3 a touchpad, 4 a pinch, 5 keys: logged, the arithmetic is the
 * same for all) at time now_ms: the log of the factor e^(-steps x 0.1 x zoom_speed) (zoom_speed within 0.25 .. 4), at most
 * step_max (0.12) of the distance to the pivot an event either way, at most rate_max (x3) over the last second in each
 * direction (the caller's state: a ring of the last events). ---- */
#define VC_WHEEL_NOTCH_PX 100.0 /* a wheel's notch in the lab's px (Chromium: 100 px a notch at 100 %) */
typedef struct {
    double t[256], lf[256];
    unsigned n;
} vc_zoom_state;
typedef struct {
    double lf;   /* the log of the factor to apply (< 0 zooms in); 0: none */
    int clamped; /* 0 no, 1 the step's cap, 2 the rate */
} vc_zoom_out;
vc_zoom_out vc_zoom_step(vc_zoom_state *s, double steps, int kind, double zoom_speed, double step_max, double rate_max, double now_ms);
/* Within dolly_mm of the pivot (dist_pivot, mm), a zoom in (factor < 1) moves the camera along the cursor's ray instead: by
 * max(the step, dolly_step_mm) mm (the step: dist_pivot x (1 - factor)). Returns that move, 0 when the zoom scales about
 * the pivot (out, or farther, or off: dolly_mm 0). */
double vc_zoom_dolly(double dist_pivot, double factor, double dolly_mm, double dolly_step_mm);

/* ---- NAVFEEL2: a drag on the view cube (docs/spec/navigation.md "The view cube"). Which turn a move of the drag makes: the
 * ring's (about the vertical, VC_RING_RAD_PX a px, x only) or the cube's orbit (VC_ORBIT_RAD_PX a px, x and y). mode_pointer 0
 * ("press", the default): what the press was on decides for the whole drag; 1 ("pointer", viewcube.ts and viewcube.rs `show`):
 * where the pointer is now decides at each move. Returns 1 for the ring. ---- */
int vc_cube_drag_ring(int mode_pointer, int pressed_on_cube, int now_on_cube);
/* the turn of one move (dx, dy logical px): yaw and pitch increments as vc_orbit_about takes them (dx, dy radians) */
void vc_cube_drag_turn(int ring, double dx_px, double dy_px, double *dx_rad, double *dy_rad);

#endif
