#pragma once
#include <cstdint>
// The zero of a weapon as the game picks it (0x78e3e0). rd(address, out, bytes) reads game memory.
// Weapon tuning: +0x24 u8 0xFF = no zero, +0x28 settings (0x30 each), +0x30 count. Setting: +0 distance, +4 pitch,
// +8 yaw, +0x10/+0x18 replacements per ammo, +0x20/+0x28 additions per scope: {u32 id, f32 pitch, f32 yaw}.
struct WeaponZero { float distance = 0, pitch = 0, yaw = 0; int index = 0, count = 0; };
template <class Rd>
bool hx_weapon_zero(Rd rd, uint64_t tuning, int index, uint32_t ammo, uint32_t scope, bool through_scope, WeaponZero* z) {
    struct Entry { uint32_t id; float pitch, yaw; } e;
    uint8_t set[0x30];
    uint64_t list = 0;
    uint32_t count = 0;
    uint8_t none = 0xFF;
    *z = WeaponZero{};
    if (!rd(tuning + 0x24, &none, 1) || !rd(tuning + 0x28, &list, 8) || !rd(tuning + 0x30, &count, 4)) return false;
    if (none == 0xFF || !list || count == 0 || count > 64) return true;
    if (index < 0 || (uint32_t)index >= count) index = (int)(count >> 1);
    if (!rd(list + (uint64_t)index * 0x30, set, sizeof set)) return false;
    auto f = [&](int o) { float v; __builtin_memcpy(&v, set + o, 4); return v; };
    auto find = [&](int o, uint32_t id) {
        uint64_t p; uint32_t n;
        __builtin_memcpy(&p, set + o, 8); __builtin_memcpy(&n, set + o + 8, 4);
        for (uint32_t i = 0; p && i < n && i < 256; ++i)
            if (rd(p + i * 12, &e, 12) && e.id == id) return true;
        return false;
    };
    z->distance = f(0); z->pitch = f(4); z->yaw = f(8); z->index = index; z->count = (int)count;
    if (ammo && find(0x10, ammo)) { z->pitch = e.pitch; z->yaw = e.yaw; }
    if (through_scope && scope && find(0x20, scope)) { z->pitch += e.pitch; z->yaw += e.yaw; }
    return true;
}
