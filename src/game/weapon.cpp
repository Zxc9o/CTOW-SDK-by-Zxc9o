// The gun in the player's hands and where its bullet goes. Offsets from build 3413561.
// Weapon: +0x194 id, +0x178 its world object (position +0x1C0), +0x250 aim point, +0x26D bit 0 zero counts the
// scope (set while the gun is out). Player: *(character + 0x2400) - 0x10; +0x68 character, +0x330 u8 looking through a scope. Ammo item / scope: +0x194 id; scope +0x238 zoom steps (5 floats).
// Weapon tuning: +0 bullet tuning (+0x88 gravity), +0x10 energy, zero: weapon_zero.h.
// Ammo tuning: +0x10 range, +0x14 diameter, +0x1C drag, +0x24 mass, +0x3C u8 projectiles.
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/log.h"
#include "data/archive.h"
#include "data/equip_names.h"
#include "game/ballistics.h"
#include "game/game_api.h"
#include "game/game_thread.h"
#include "game/resolve.h"
#include "game/weapon_zero.h"

namespace {
bool rd(uint64_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void*)a, out, n, &got) && got == n;
}
template <class T>
T rdv(uint64_t a) {
    T v{};
    rd(a, &v, sizeof(T));
    return v;
}

// The game's shared_ptr, as its getters return it: +1 reference that has to be given back.
struct Ref {
    uintptr_t obj = 0, ctrl = 0;
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() {
        if (!ctrl) return;
        auto drop = [this](int off, int slot) {
            if (InterlockedExchangeAdd((volatile LONG*)(ctrl + off), -1) != 1) return false;
            (*(void (***)(void*))ctrl)[slot]((void*)ctrl);
            return true;
        };
        if (drop(8, 1)) drop(0xC, 2);
    }
};
typedef void* (*GetRefFn)(void* obj, Ref* out);
typedef uintptr_t (*GetPtrFn)(void* obj);
typedef float (*EnergyFn)(void* weapon, void* ammo_tuning);
typedef int (*IndexFn)();
typedef bool (*AimingFn)(void* character, uint8_t only_when_there);

const HxSigId kNeed[] = {SIG_GetEquippedItem, SIG_GetWeaponTuning, SIG_GetCurrentAmmoItem, SIG_GetAmmoTuning, SIG_GetScope,
                         SIG_WeaponZeroIndex, SIG_MuzzleEnergy, SIG_WeaponConsumeAmmo, SIG_CharIsAiming};
bool have_sigs() {
    for (HxSigId s : kNeed)
        if (!hx_game_addr(s)) return false;
    return true;
}
template <class F>
F fn(HxSigId id) { return (F)hx_game_addr(id); }

std::atomic<bool> g_wanted{false};
std::mutex g_mu;
CotwWeapon g_weapon{};
bool g_ready = false;
float g_base_fov = 0;  // vertical field of view while not aiming
ULONGLONG g_aim_ms = 0;  // last time the player aimed, moved the gun up or down or had no gun

bool finite3(const CotwVec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

void read_weapon(CotwWeapon& w) {
    Ref weapon, ammo, scope;
    uintptr_t ch = hx_api_player_char();
    if (!ch) return;
    fn<GetRefFn>(SIG_GetEquippedItem)((void*)ch, &weapon);
    // Guns and bows only (not a caller or the binoculars): their class has this "use ammo" function at +0x1D0.
    if (!weapon.obj || rdv<uintptr_t>(rdv<uintptr_t>(weapon.obj) + 0x1D0) != (uintptr_t)hx_game_addr(SIG_WeaponConsumeAmmo)) return;
    void* wp = (void*)weapon.obj;
    uint32_t id = rdv<uint32_t>(weapon.obj + 0x194);
    if (id == 0x6704AFE4) return;  // empty hands
    w.weapon_id = id;
    uint8_t flags = rdv<uint8_t>(weapon.obj + 0x26D);
    uintptr_t player = rdv<uintptr_t>(ch + 0x2400) - 0x10;  // as 0x67d030 does
    if (rdv<uintptr_t>(player + 0x68) != ch) player = rdv<uintptr_t>(rdv<uintptr_t>(ch + 0x2AD0) + 0x10);
    bool view = player && rdv<uintptr_t>(player + 0x68) == ch && rdv<uint8_t>(player + 0x330) == 1;
    w.aiming = view ? 2 : fn<AimingFn>(SIG_CharIsAiming)((void*)ch, 1) ? 1 : 0;
    if (view || fn<AimingFn>(SIG_CharIsAiming)((void*)ch, 0)) g_aim_ms = GetTickCount64();
    w.aim_point = rdv<CotwVec3>(weapon.obj + 0x250);
    if (uintptr_t o = rdv<uintptr_t>(weapon.obj + 0x178)) w.fire_pos = rdv<CotwVec3>(o + 0x1C0);

    fn<GetRefFn>(SIG_GetScope)(wp, &scope);
    if (scope.obj) {
        w.scope_id = rdv<uint32_t>(scope.obj + 0x194);
        float z[5];
        if (rd(rdv<uintptr_t>(scope.obj + 0x238), z, sizeof z))
            for (int i = 0; i < 5; ++i) w.zoom_levels[i] = z[i] > 0.001f && z[i] < 1000.f ? z[i] : 0;
    }
    uintptr_t tuning = fn<GetPtrFn>(SIG_GetWeaponTuning)(wp);
    if (tuning) w.gravity = rdv<float>(rdv<uintptr_t>(tuning) + 0x88);
    uintptr_t env = rdv<uintptr_t>((uintptr_t)hx_game_addr(SIG_EnvironmentGlobal));
    w.air_density = env ? rdv<float>(rdv<uintptr_t>(rdv<uintptr_t>(env + 0x128) + 0x5D8) + 0x1B4) : 0;
    if (!(w.air_density > 0.1f && w.air_density < 10.f)) w.air_density = 1.2f;

    fn<GetRefFn>(SIG_GetCurrentAmmoItem)(wp, &ammo);
    if (ammo.obj) {
        w.ammo_id = rdv<uint32_t>(ammo.obj + 0x194);
        uintptr_t a = fn<GetPtrFn>(SIG_GetAmmoTuning)((void*)ammo.obj);
        if (a) {
            w.max_range = rdv<float>(a + 0x10);
            w.diameter = rdv<float>(a + 0x14);
            w.drag = rdv<float>(a + 0x1C);
            w.mass = rdv<float>(a + 0x24);
            w.projectiles = rdv<uint8_t>(a + 0x3C);
            w.energy = fn<EnergyFn>(SIG_MuzzleEnergy)(wp, (void*)a);
            if (w.mass > 0 && w.energy > 0) w.muzzle_speed = std::sqrt(2.f * w.energy / w.mass);
        }
    }
    if (tuning) {
        WeaponZero z;
        hx_weapon_zero(rd, tuning, fn<IndexFn>(SIG_WeaponZeroIndex)(), w.ammo_id, w.scope_id, (flags & 1) != 0, &z);
        w.zero_distance = z.distance; w.zero_pitch = z.pitch; w.zero_yaw = z.yaw;
        w.zero_index = z.index; w.zero_count = z.count;
    }
}

void read_zoom(CotwWeapon& w) {
    CotwCameraView v{};
    if (!w.weapon_id) g_aim_ms = GetTickCount64();  // binoculars zoom too
    if (hx_api_camera_get_view(&v) != COTW_OK || !(v.vfov > 0.001f)) return;
    if (GetTickCount64() - g_aim_ms > 500) g_base_fov = v.vfov;  // the zoom-out animation is over by then
    if (g_base_fov > 0) {
        w.zoom = std::tan(g_base_fov / 2) / std::tan(v.vfov / 2);
        if (w.zoom < 1.01f) w.zoom = 1.f;
    }
}

bool to_shot(const CotwWeapon* w, BlShot* s) {
    *s = {w->mass, w->diameter, w->drag, w->energy, w->gravity, w->air_density, w->max_range, w->zero_pitch, w->zero_yaw};
    return bl_valid(*s);
}
// Start and direction of aim: the caller's, or the gun as it is pointed now.
int aim_line(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, float o[3], float f[3]) {
    if ((from == nullptr) != (dir == nullptr)) return COTW_ERR_ARGS;
    CotwVec3 a, d;
    if (from) {
        a = *from; d = *dir;
    } else {
        a = w->fire_pos;
        CotwVec3 t = w->aim_point;
        if (t.x == 0 && t.y == 0 && t.z == 0) return COTW_ERR_UNAVAILABLE;  // the gun is on its way up
        d = {w->aim_point.x - a.x, w->aim_point.y - a.y, w->aim_point.z - a.z};
    }
    if (!finite3(a) || !finite3(d)) return COTW_ERR_ARGS;
    o[0] = a.x; o[1] = a.y; o[2] = a.z;
    f[0] = d.x; f[1] = d.y; f[2] = d.z;
    return bl_norm(f) ? COTW_OK : COTW_ERR_UNAVAILABLE;
}
CotwShotPoint to_point(const BlShot& s, const BlState& b, const float o[3], const float f[3]) {
    CotwShotPoint p{};
    float r[3], u[3], d[3] = {b.pos[0] - o[0], b.pos[1] - o[1], b.pos[2] - o[2]};
    bl_axes(f, r, u);
    p.pos = {b.pos[0], b.pos[1], b.pos[2]};
    p.velocity = {b.dir[0] * b.speed, b.dir[1] * b.speed, b.dir[2] * b.speed};
    p.distance = bl_dot(d, f);
    p.drop = -bl_dot(d, u);
    p.drift = bl_dot(d, r);
    p.time = b.time;
    p.speed = b.speed;
    p.energy = 0.5f * s.mass * b.speed * b.speed;
    return p;
}

std::mutex g_names_mu;
int g_names_state = 0;  // 0 not loaded, 1 ok, -1 failed
std::unordered_map<uint32_t, std::string> g_names;
}  // namespace

void hx_weapon_tick() {
    if (!g_wanted.load() || !have_sigs()) return;
    CotwWeapon w{};
    if (hx_api_in_reserve()) {
        read_weapon(w);
        read_zoom(w);
    } else {
        g_base_fov = 0;
    }
    std::lock_guard<std::mutex> l(g_mu);
    g_weapon = w;
    g_ready = true;
}

int hx_api_weapon_get(CotwWeapon* out) {
    if (!out) return COTW_ERR_ARGS;
    if (!have_sigs()) return COTW_ERR_UNAVAILABLE;
    if (!hx_api_in_reserve()) return COTW_ERR_NOT_IN_RESERVE;
    g_wanted.store(true);
    if (hx_on_game_thread()) hx_weapon_tick();  // as it is right now
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_ready) return COTW_ERR_UNAVAILABLE;
    *out = g_weapon;
    return COTW_OK;
}

int hx_api_shot_at(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, float distance, CotwShotPoint* out) {
    if (!w || !out || !(distance >= 0) || !std::isfinite(distance)) return COTW_ERR_ARGS;
    BlShot s;
    float o[3], f[3];
    if (!to_shot(w, &s)) return COTW_ERR_UNAVAILABLE;
    if (int e = aim_line(w, from, dir, o, f)) return e;
    BlState b{};
    if (!bl_at(s, o, f, distance, &b)) return COTW_ERR_UNAVAILABLE;
    *out = to_point(s, b, o, f);
    return COTW_OK;
}

int hx_api_shot_path(const CotwWeapon* w, const CotwVec3* from, const CotwVec3* dir, CotwShotPoint* out, int max, int* count) {
    if (count) *count = 0;
    if (!w || !out || !count || max < 1) return COTW_ERR_ARGS;
    BlShot s;
    float o[3], f[3];
    if (!to_shot(w, &s)) return COTW_ERR_UNAVAILABLE;
    if (int e = aim_line(w, from, dir, o, f)) return e;
    int n = 0;
    bool ok = bl_fly(s, o, f, [&](const BlState& a, const BlState& b) {
        if (n == 0) out[n++] = to_point(s, a, o, f);
        if (n < max) out[n++] = to_point(s, b, o, f);
        return n < max;
    });
    *count = n;
    return ok ? COTW_OK : COTW_ERR_UNAVAILABLE;
}

int hx_api_shot_to_screen(const CotwWeapon* w, float distance, float* x, float* y) {
    if (!w || !x || !y || !(distance > 0) || !std::isfinite(distance)) return COTW_ERR_ARGS;
    CotwCameraView v{};
    if (int e = hx_api_camera_get_view(&v)) return e;
    CotwVec3 t{v.pos.x + v.forward.x * distance, v.pos.y + v.forward.y * distance, v.pos.z + v.forward.z * distance};
    CotwVec3 d{t.x - w->fire_pos.x, t.y - w->fire_pos.y, t.z - w->fire_pos.z};
    CotwShotPoint p;
    if (int e = hx_api_shot_at(w, &w->fire_pos, &d, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), &p)) return e;
    return hx_api_world_to_screen(&p.pos, x, y);
}

int hx_api_equipment_name(uint32_t id, char* name, uint32_t cap) {
    if (!name || !cap) return COTW_ERR_ARGS;
    name[0] = 0;
    std::unique_lock<std::mutex> l(g_names_mu, std::try_to_lock);
    if (!l.owns_lock()) return COTW_ERR_UNAVAILABLE;
    if (g_names_state == 0) {
        g_names_state = -1;
        try {
            std::vector<uint8_t> b;
            if (hx_data_read("settings/hp_settings/equipment_data.bin", b) == 0) {
                g_names = hx_equipment_names(std::string(b.begin(), b.end()));
                if (!g_names.empty()) g_names_state = 1;
            }
        } catch (...) {
        }
        hx_log("COTWSDK: equipment names: %zu", g_names.size());
    }
    auto it = g_names.find(id);
    if (it == g_names.end()) return COTW_ERR_UNAVAILABLE;
    size_t n = it->second.size() < cap - 1 ? it->second.size() : cap - 1;
    std::memcpy(name, it->second.data(), n);
    name[n] = 0;
    return COTW_OK;
}
