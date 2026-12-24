#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "game/camera_math.h"

// row-vector D3D view-projection for a camera at pos looking along f (right r, up u)
static void make_vp(const float pos[3], const float r[3], const float u[3], const float f[3], float vfov, float aspect,
                    bool relative, float m[16])
{
    float V[16] = { r[0], u[0], f[0], 0, r[1], u[1], f[1], 0, r[2], u[2], f[2], 0, 0, 0, 0, 1 };
    if (!relative) {
        V[12] = -(pos[0] * r[0] + pos[1] * r[1] + pos[2] * r[2]);
        V[13] = -(pos[0] * u[0] + pos[1] * u[1] + pos[2] * u[2]);
        V[14] = -(pos[0] * f[0] + pos[1] * f[1] + pos[2] * f[2]);
    }
    float ys = 1.f / std::tan(vfov / 2), xs = ys / aspect, zn = 0.1f, zf = 5000.f;
    float P[16] = { xs, 0, 0, 0, 0, ys, 0, 0, 0, 0, zf / (zf - zn), 1, 0, 0, -zn * zf / (zf - zn), 0 };
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            m[i * 4 + j] = 0;
            for (int k = 0; k < 4; k++) m[i * 4 + j] += V[i * 4 + k] * P[k * 4 + j];
        }
}
static bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) < e; }

int main()
{
    const float pi = 3.14159265f;
    float pos[3] = { 1200.f, 150.f, -830.f };
    float yaw = 0.6f, pitch = -0.2f;
    float f[3] = { std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch) };
    float r[3] = { std::cos(yaw), 0, -std::sin(yaw) };
    float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };  // f x r
    for (int rel = 0; rel < 2; rel++) {
        for (float vfov : { 65.f * pi / 180.f, 65.f * pi / 180.f / 8.f }) {  // normal view and an 8x scope
            float m[16]; make_vp(pos, r, u, f, vfov, 16.f / 9.f, rel != 0, m);
            assert(cm_relative(m, pos) == (rel != 0));
            CamDerived d{};
            assert(cm_derive(m, &d));
            assert(near(d.vfov, vfov, 1e-4f));
            assert(near(std::tan(d.hfov / 2), std::tan(vfov / 2) * 16.f / 9.f, 1e-4f));
            for (int i = 0; i < 3; i++) { assert(near(d.forward[i], f[i])); assert(near(d.right[i], r[i])); assert(near(d.up[i], u[i])); }
            float sx, sy, ahead[3] = { pos[0] + f[0] * 300, pos[1] + f[1] * 300, pos[2] + f[2] * 300 };
            assert(cm_world_to_screen(m, pos, rel != 0, ahead, 1920, 1080, &sx, &sy));
            assert(near(sx, 960, 0.05f) && near(sy, 540, 0.05f));
            // a point on the top edge of the view: up by tan(vfov/2) per metre ahead
            float t = std::tan(vfov / 2) * 300, top[3] = { ahead[0] + u[0] * t, ahead[1] + u[1] * t, ahead[2] + u[2] * t };
            assert(cm_world_to_screen(m, pos, rel != 0, top, 1920, 1080, &sx, &sy));
            assert(near(sx, 960, 0.05f) && near(sy, 0, 0.05f));
            float behind[3] = { pos[0] - f[0] * 50, pos[1] - f[1] * 50, pos[2] - f[2] * 50 };
            assert(!cm_world_to_screen(m, pos, rel != 0, behind, 1920, 1080, &sx, &sy));
        }
    }
    float zero[16] = {};
    CamDerived d{};
    assert(!cm_derive(zero, &d));
    std::puts("camera math OK");
}
