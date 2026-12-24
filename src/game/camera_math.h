#pragma once
// Camera math on the game's view-projection matrix (row-vector: clip = [x y z 1] * M, m[row*4 + col]).
// The view part is a rotation, so the length of each 3x3 column is the projection's scale for that axis:
// |col0| = 1 / tan(hfov/2), |col1| = 1 / tan(vfov/2); col3 (w) points along the view direction.
#include <cmath>

struct CamDerived {
    float forward[3], right[3], up[3];
    float vfov, hfov;  // radians
};

inline float cm_w(const float m[16], float x, float y, float z) { return x * m[3] + y * m[7] + z * m[11] + m[15]; }

// The matrix is either absolute (the camera position is on the w = 0 plane) or relative to the camera.
inline bool cm_relative(const float m[16], const float pos[3])
{
    const float eps = 0.05f;
    if (std::fabs(cm_w(m, pos[0], pos[1], pos[2])) < eps) return false;
    return std::fabs(cm_w(m, 0, 0, 0)) < eps;
}

inline bool cm_derive(const float m[16], CamDerived* out)
{
    float c[3][3];
    for (int k = 0; k < 3; k++) {
        int col = k == 2 ? 3 : k;
        c[k][0] = m[col]; c[k][1] = m[4 + col]; c[k][2] = m[8 + col];
    }
    float s[3];
    for (int k = 0; k < 3; k++) {
        s[k] = std::sqrt(c[k][0] * c[k][0] + c[k][1] * c[k][1] + c[k][2] * c[k][2]);
        if (!(s[k] > 1e-6f) || !std::isfinite(s[k])) return false;
    }
    for (int i = 0; i < 3; i++) {
        out->right[i] = c[0][i] / s[0];
        out->up[i] = c[1][i] / s[1];
        out->forward[i] = c[2][i] / s[2];
    }
    out->hfov = 2.f * std::atan(1.f / s[0]);
    out->vfov = 2.f * std::atan(1.f / s[1]);
    return true;
}

// World point to window pixels (0,0 top left). False when the point is behind the camera.
inline bool cm_world_to_screen(const float m[16], const float cam[3], bool relative, const float p[3], float w, float h,
                               float* sx, float* sy)
{
    float x = p[0], y = p[1], z = p[2];
    if (relative) { x -= cam[0]; y -= cam[1]; z -= cam[2]; }
    float cx = x * m[0] + y * m[4] + z * m[8] + m[12];
    float cy = x * m[1] + y * m[5] + z * m[9] + m[13];
    float cw = x * m[3] + y * m[7] + z * m[11] + m[15];
    if (!(cw > 1e-4f)) return false;
    *sx = (cx / cw * 0.5f + 0.5f) * w;
    *sy = (0.5f - cy / cw * 0.5f) * h;
    return std::isfinite(*sx) && std::isfinite(*sy);
}
