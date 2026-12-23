// World -> screen for the overlay (ported from V1's overlay/projection.hpp). Pure.
#pragma once
#include <cmath>

namespace kt {

struct Vec3 { double x = 0, y = 0, z = 0; };
struct Camera {
    Vec3 pos, dir;   // Z up
    double fov = 0;  // vertical; radians, or degrees when above pi
};

// False when the point is behind the camera (or there is no usable camera).
inline bool project(const Camera& cam, const Vec3& p, double width, double height, double& sx, double& sy) {
    double fov = cam.fov > 0 ? cam.fov : 1.0;
    if (fov > 3.2) fov = fov * 3.14159265358979 / 180.0;
    const double fl = std::sqrt(cam.dir.x * cam.dir.x + cam.dir.y * cam.dir.y + cam.dir.z * cam.dir.z);
    if (!(fl > 0) || width <= 0 || height <= 0) return false;
    const Vec3 f{cam.dir.x / fl, cam.dir.y / fl, cam.dir.z / fl};
    Vec3 r{f.y, -f.x, 0};  // f x up
    const double rl = std::sqrt(r.x * r.x + r.y * r.y);
    r = rl < 1e-6 ? Vec3{1, 0, 0} : Vec3{r.x / rl, r.y / rl, 0};
    const Vec3 u{r.y * f.z, -r.x * f.z, r.x * f.y - r.y * f.x};  // r x f
    const Vec3 v{p.x - cam.pos.x, p.y - cam.pos.y, p.z - cam.pos.z};
    const double zc = v.x * f.x + v.y * f.y + v.z * f.z;
    if (!(zc >= 0.1)) return false;
    const double t = std::tan(fov / 2);
    sx = ((v.x * r.x + v.y * r.y) / (zc * t * (width / height)) + 1) * 0.5 * width;
    sy = (1 - (v.x * u.x + v.y * u.y + v.z * u.z) / (zc * t)) * 0.5 * height;
    return true;
}

}  // namespace kt
