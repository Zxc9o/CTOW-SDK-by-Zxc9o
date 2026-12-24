#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include "data/equip_names.h"
#include "game/ballistics.h"
#include "game/weapon_zero.h"
static bool rd(uint64_t a, void* o, size_t n) { if (a < 0x10000) return false; std::memcpy(o, (void*)a, n); return true; }
template <class T> static void put(uint8_t* p, T v) { std::memcpy(p, &v, sizeof v); }
static bool near(float a, float b, float e = 1e-5f) { return std::fabs(a - b) < e; }
int main() {
    // zero: middle setting for index -1, ammo replaces, scope adds only through the scope
    uint8_t tun[0x40] = {}, sets[3 * 0x30] = {}, ammo[24] = {}, scope[12] = {};
    put(tun + 0x28, (uint64_t)sets); put(tun + 0x30, 3u);
    for (int i = 0; i < 3; i++) { put(sets + i * 0x30, 100.f * (i + 1)); put(sets + i * 0x30 + 4, 0.1f * (i + 1)); put(sets + i * 0x30 + 8, 0.01f); }
    put(ammo, 1u); put(ammo + 12, 7u); put(ammo + 16, 0.5f); put(ammo + 20, -0.02f);
    put(scope, 9u); put(scope + 4, 0.05f); put(scope + 8, 0.03f);
    put(sets + 0x30 + 0x10, (uint64_t)ammo); put(sets + 0x30 + 0x18, 2u);
    put(sets + 0x30 + 0x20, (uint64_t)scope); put(sets + 0x30 + 0x28, 1u);
    WeaponZero z;
    uint64_t t = (uint64_t)tun;
    assert(hx_weapon_zero(rd, t, -1, 0, 0, false, &z) && z.index == 1 && z.count == 3 && near(z.distance, 200) && near(z.pitch, .2f));
    assert(hx_weapon_zero(rd, t, 2, 7, 9, true, &z) && near(z.distance, 300) && near(z.pitch, .3f));
    assert(hx_weapon_zero(rd, t, 1, 7, 9, false, &z) && near(z.pitch, .5f) && near(z.yaw, -.02f));
    assert(hx_weapon_zero(rd, t, 1, 7, 9, true, &z) && near(z.pitch, .55f) && near(z.yaw, .01f));
    assert(hx_weapon_zero(rd, t, 1, 8, 8, true, &z) && near(z.pitch, .2f));
    tun[0x24] = 0xFF;
    assert(hx_weapon_zero(rd, t, 1, 7, 9, true, &z) && z.count == 0 && z.distance == 0);
    assert(!hx_weapon_zero(rd, 0, 1, 7, 9, true, &z));

    // flight: signs and edges
    BlShot s{0.0065f, 0.00617f, 0.3f, 2600.f, 9.81f, 1.2f, 1000.f, 0.f, 0.f};
    float o[3] = {10, 20, 30}, f[3] = {0, 0, -1}, r[3], u[3];
    BlState b;
    assert(bl_axes(f, r, u) && near(r[0], 1) && near(u[1], 1));
    assert(bl_at(s, o, f, 200, &b) && b.pos[1] < 20 && near(b.pos[0], 10) && near(b.pos[2], -170, 1e-2f) && b.speed < bl_muzzle_speed(s));
    float flat = b.pos[1];
    s.zero_pitch = 0.2f; s.zero_yaw = 0.1f;
    assert(bl_at(s, o, f, 200, &b) && b.pos[1] > flat + 0.5f && b.pos[0] > 10.3f);
    assert(bl_at(s, o, f, 0, &b) && near(b.pos[1], 20));
    assert(!bl_at(s, o, f, 5000, &b));
    float upv[3] = {0, 1, 0};
    assert(!bl_at(s, o, upv, 10, &b));
    BlShot bad = s; bad.mass = 0;
    assert(!bl_at(bad, o, f, 10, &b));

    std::ifstream in("tests/data/equipment_data.bin", std::ios::binary);
    std::string bin((std::istreambuf_iterator<char>(in)), {});
    if (bin.empty()) { std::puts("weapon OK (item names skipped: no tests/data/equipment_data.bin)"); return 0; }
    auto n = hx_equipment_names(bin);
    int w = 0;
    for (auto& e : n) { assert(hx_hashlittle(e.second.c_str()) == e.first); w += e.second.find("equipment_weapon_") == 0; }
    assert(w > 50);
    assert(n[0xE0D86BBF] == "equipment_sight_rifle_scope_8-16x_50mm_01" && n.count(0xC5CDF7F3));  // seen in the game
    std::printf("weapon OK (%zu item names, %d weapons)\n", n.size(), w);
}
