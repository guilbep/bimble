// The camera's public types: the same shapes as the lab's (web-ui/src/gl/nav.ts V3, OrbitCam), stated
// here so the package's declarations stand alone.
export type V3 = [number, number, number];

/** The orbit camera: yaw and pitch in radians (z up), the distance to the target and the target, mm. */
export interface OrbitCam {
  yaw: number;
  pitch: number;
  distance: number;
  target: V3;
}
