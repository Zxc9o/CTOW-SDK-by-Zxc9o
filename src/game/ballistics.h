#pragma once
// The game's own bullet flight (integrator 0x76af10, HUD shot predictor 0xc2b480 in build 3413561), without wind and
// water: explicit steps of 1/30 s, air drag 0.5 * rho * Cd * area * v^2, gravity from the weapon tuning.
// tests/test_ballistics_emu.py runs the game's code in an emulator and compares it with this.
#include <cmath>

constexpr float BL_DT = 1.f / 30.f;
constexpr int BL_MAX_STEPS = 600;  // 20 s

struct BlShot {
    float mass, diameter, drag, energy;  // kg, m, Cd, J (weapon + ammo)
    float gravity, air_density, max_range;
    float zero_pitch, zero_yaw;          // degrees; + pitch raises the shot, + yaw moves it right
};
struct BlState {
    float pos[3], dir[3];  // dir: unit
    float speed, time, path;
};

inline float bl_dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline bool bl_norm(float v[3])
{
    float l = std::sqrt(bl_dot(v, v));
    if (!(l > 1e-6f) || !std::isfinite(l)) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
}
inline bool bl_valid(const BlShot& s)
{
    return s.mass > 1e-6f && s.mass < 100.f && s.energy > 0 && s.energy < 1e6f && s.diameter > 0 && s.diameter < 1.f &&
           s.drag >= 0 && s.drag < 100.f && s.gravity >= 0 && s.gravity < 100.f && s.air_density >= 0 && s.air_density < 100.f &&
           std::isfinite(s.zero_pitch) && std::isfinite(s.zero_yaw);
}
inline float bl_muzzle_speed(const BlShot& s) { return std::sqrt(2.f * s.energy / s.mass); }

// Right and up of an aim direction (y is up in the world, right-handed). False when aiming straight up or down.
inline bool bl_axes(const float f[3], float right[3], float up[3])
{
    right[0] = -f[2]; right[1] = 0; right[2] = f[0];
    if (!bl_norm(right)) return false;
    up[0] = right[1] * f[2] - right[2] * f[1];
    up[1] = right[2] * f[0] - right[0] * f[2];
    up[2] = right[0] * f[1] - right[1] * f[0];
    return true;
}

// The game's fast sine (0xdafd0): small angles come out about 1.3 % smaller, which it uses for the zero.
inline float bl_game_sin(float x)
{
    float y = (1.2732395f - 0.40528473f * std::fabs(x)) * x;
    return 0.225f * (y * std::fabs(y) - y) + y;
}

// Aim direction -> launch direction (the zero of the weapon).
inline bool bl_launch_dir(const BlShot& s, const float aim[3], float out[3])
{
    float f[3] = {aim[0], aim[1], aim[2]}, r[3], u[3];
    if (!bl_norm(f) || !bl_axes(f, r, u)) return false;
    const float k = 0.01745329251994f;
    const float hp = 1.5707964f;
    float sp = bl_game_sin(s.zero_pitch * k), cp = bl_game_sin(hp - std::fabs(s.zero_pitch * k));
    float sy = bl_game_sin(s.zero_yaw * k), cy = bl_game_sin(hp - std::fabs(s.zero_yaw * k));
    for (int i = 0; i < 3; i++) out[i] = (f[i] * cy + r[i] * sy) * cp + u[i] * sp;
    return bl_norm(out);
}

inline void bl_step(const BlShot& s, BlState& b)
{
    float area = 0.7853981852531433f * s.diameter * s.diameter;
    float k = -0.5f * s.air_density * s.drag * area * b.speed * b.speed / s.mass;
    float v[3];
    for (int i = 0; i < 3; i++) {
        float a = b.dir[i] * k - (i == 1 ? s.gravity : 0.f);
        v[i] = b.dir[i] * b.speed + a * BL_DT;
        b.pos[i] += v[i] * BL_DT + 0.5f * a * BL_DT * BL_DT;
    }
    b.speed = std::sqrt(bl_dot(v, v));
    b.time += BL_DT;
    b.path += b.speed * BL_DT;
    if (b.speed > 1e-6f) for (int i = 0; i < 3; i++) b.dir[i] = v[i] / b.speed;
}

// Flies the bullet and calls fn(before, after) for every step until fn returns false, the range ends or 20 s passed.
template <class F>
bool bl_fly(const BlShot& s, const float origin[3], const float aim[3], F fn)
{
    BlState b{};
    if (!bl_valid(s) || !bl_launch_dir(s, aim, b.dir)) return false;
    for (int i = 0; i < 3; i++) b.pos[i] = origin[i];
    b.speed = bl_muzzle_speed(s);
    for (int n = 0; n < BL_MAX_STEPS && (s.max_range <= 0 || b.path < s.max_range); n++) {
        BlState a = b;
        bl_step(s, b);
        if (!fn(a, b)) break;
    }
    return true;
}

// The bullet when it is `distance` metres out along the aim line. False when it never gets there.
inline bool bl_at(const BlShot& s, const float origin[3], const float aim[3], float distance, BlState* out)
{
    float f[3] = {aim[0], aim[1], aim[2]};
    if (!bl_norm(f) || !(distance >= 0)) return false;
    bool hit = false;
    float o = bl_dot(origin, f);
    bl_fly(s, origin, aim, [&](const BlState& a, const BlState& b) {
        float da = bl_dot(a.pos, f) - o, db = bl_dot(b.pos, f) - o;
        if (db <= da) return false;  // no longer moving away
        if (db < distance) return true;
        float t = (distance - da) / (db - da);
        *out = b;
        for (int i = 0; i < 3; i++) out->pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * t;
        out->speed = a.speed + (b.speed - a.speed) * t;
        out->time = a.time + (b.time - a.time) * t;
        out->path = a.path + (b.path - a.path) * t;
        hit = true;
        return false;
    });
    return hit;
}
