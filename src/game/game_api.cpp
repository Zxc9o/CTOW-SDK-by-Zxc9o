// COTW SDK game API. Facts confirmed by disassembly of theHunterCotW_F.exe build 3413561
// (tools/sigtools.py disas); see the comment above each part.
#include "game/game_api.h"
#include "core/hash.h"
#include "core/switch.h"
#include "core/zero_hold.h"
#include <vector>
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include "core/log.h"
#include "game/game_thread.h"
#include "game/resolve.h"
#include "MinHook.h"
#include "game/camera_math.h"
#include "overlay/overlay.h"

namespace {

// ---------- safe memory access (no SEH in mingw: never dereference a game pointer directly) ----------
template <class T>
bool rd(uintptr_t a, T& out) {
    if (a < 0x10000) return false;
    SIZE_T n = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void*)a, &out, sizeof(T), &n) && n == sizeof(T);
}
bool rd_bytes(uintptr_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void*)a, out, n, &got) && got == n;
}
template <class T>
T rdv(uintptr_t a) {
    T v{};
    rd(a, v);
    return v;
}
template <class T>
bool wr(uintptr_t a, const T& v) {  // never faults: a stale pointer just fails
    if (a < 0x10000) return false;
    SIZE_T n = 0;
    return WriteProcessMemory(GetCurrentProcess(), (void*)a, &v, sizeof(T), &n) && n == sizeof(T);
}
uintptr_t gaddr(HxSigId id) { return (uintptr_t)hx_game_addr(id); }
uintptr_t gptr(HxSigId id) {  // value of a pointer global
    uintptr_t g = gaddr(id);
    return g ? rdv<uintptr_t>(g) : 0;
}

// Profile: *ProfileGlobal. PD = profile+0x28 (AddMoney callers: "add rsi,0x28"). PD+0x378 money (GrantReward
// "add [rbx+0x378]"), PD+0x2EC skill points / PD+0x2F0 perk points (AddXp level-up adds). Skill manager profile+0xF068
// (ResetSkillTree caller "lea rdi,[rax+0xf068]"), map fog object profile+0xF0F0 (6 uses of that offset in this build).
uintptr_t profile() { return gptr(SIG_ProfileGlobal); }
uintptr_t pd() { uintptr_t p = profile(); return p ? p + 0x28 : 0; }

// Player manager (CNetworkPlayerManager): list of player controllers at +0x40/+0x48 (8-byte pointers, loop "add r14,8"),
// local controller at +0x60, its character at controller+0x170 (69 game uses of "[PM+0x60]" then "+0x170").
uintptr_t player_mgr() { return gptr(SIG_PlayerControllerGlobal); }
uintptr_t local_ctrl() { uintptr_t pm = player_mgr(); return pm ? rdv<uintptr_t>(pm + 0x60) : 0; }
uintptr_t player_char() { uintptr_t c = local_ctrl(); return c ? rdv<uintptr_t>(c + 0x170) : 0; }

bool reserve_loaded() { return gptr(SIG_ReserveWorld) != 0 && player_char() != 0; }

// ---------- running on the game thread ----------
struct Job {
    void (*run)(Job*);
    float f[4];
    int32_t i[2];
};
void job_entry(void* p) {
    Job* j = (Job*)p;
    if (reserve_loaded()) j->run(j);
    delete j;
}
void job_drop(void* p) { delete (Job*)p; }
// Runs now on the game thread, else queues it. Returns COTW_OK / COTW_QUEUED.
int run_game(void (*fn)(Job*), float a = 0, float b = 0, float c = 0, float d = 0, int32_t i0 = 0, int32_t i1 = 0) {
    if (!hx_on_game_thread() && !hx_game_pump_running()) return COTW_ERR_NOT_IN_RESERVE;  // menu / loading
    Job* j = new (std::nothrow) Job{fn, {a, b, c, d}, {i0, i1}};
    if (!j) return COTW_ERR_ARGS;
    if (hx_on_game_thread()) {
        job_entry(j);
        return COTW_OK;
    }
    hx_game_post(job_entry, j, job_drop);
    return COTW_QUEUED;
}

#define NEED_SIG(id) \
    if (!gaddr(id)) return COTW_ERR_UNAVAILABLE
#define NEED_RESERVE() \
    if (!reserve_loaded()) return COTW_ERR_NOT_IN_RESERVE

// ---------- camera ----------
// Camera layout (DevKit notes, confirmed in game by HunterX for +0x194): +0x84 interpolated position, +0x194 view-proj.
// The global is only referenced with LEA, so it is either the camera itself or a holder whose first qword points to it:
// both are tried and the one whose matrix puts the camera position (or the origin, for a camera-relative matrix) on
// the w = 0 plane is used.
uintptr_t g_cam = 0;
bool cam_valid(uintptr_t cam) {
    float pos[3], m[16];
    if (!rd(cam + 0x84, pos) || !rd(cam + 0x194, m)) return false;
    for (float v : pos)
        if (!std::isfinite(v) || std::fabs(v) > 1e6f) return false;
    if (std::fabs(pos[0]) + std::fabs(pos[1]) + std::fabs(pos[2]) < 1.0f) return false;
    for (float v : m)
        if (!std::isfinite(v)) return false;
    auto w_row = [&](float x, float y, float z) { return x * m[3] + y * m[7] + z * m[11] + m[15]; };
    auto w_col = [&](float x, float y, float z) { return x * m[12] + y * m[13] + z * m[14] + m[15]; };
    float s = std::fabs(m[3]) + std::fabs(m[7]) + std::fabs(m[11]) + std::fabs(m[12]) + std::fabs(m[13]) + std::fabs(m[14]);
    if (s < 1e-6f) return false;
    const float eps = 0.05f;
    return std::fabs(w_row(pos[0], pos[1], pos[2])) < eps || std::fabs(w_col(pos[0], pos[1], pos[2])) < eps ||
           std::fabs(w_row(0, 0, 0)) < eps || std::fabs(w_col(0, 0, 0)) < eps;
}
uintptr_t camera() {
    uintptr_t g = gaddr(SIG_CameraObject);
    if (!g) return 0;
    if (g_cam && cam_valid(g_cam)) return g_cam;
    uintptr_t cand[2] = {g, rdv<uintptr_t>(g)};
    for (uintptr_t c : cand) {
        if (c && cam_valid(c)) {
            if (g_cam != c) hx_log("COTWSDK: camera object = %s", c == g ? "the global itself" : "pointer in the global");
            g_cam = c;
            return c;
        }
    }
    return 0;
}

// ---------- raycast ----------
// WorldRaycast(scene = *WorldScene, seg {origin, unit dir}, t0 /*xmm2*/, t1 /*xmm3*/, Result*, Collector* = null,
//              group, layer) - layer 0x14 = static / terrain. Result: zeroed, base vtable, Reset, final vtable,
//              +0x38 = 0; +0x14 = hit fraction of t1 (1.0 = miss). Game thread only.
typedef bool (*RaycastFn)(void*, const void*, float, float, void*, void*, uint32_t, uint32_t);
typedef void (*ResetFn)(void*);
bool raycast(const float from[3], const float to[3], float hit[3]) {
    uintptr_t scene = gptr(SIG_WorldScene);
    auto fn = (RaycastFn)gaddr(SIG_WorldRaycast);
    auto reset = (ResetFn)gaddr(SIG_RaycastResultReset);
    uintptr_t vt = gaddr(SIG_RaycastResultVtable), vt0 = gaddr(SIG_RaycastResultBaseVtable);
    if (!scene || !fn || !reset || !vt || !vt0) return false;
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(len > 1e-3f)) return false;
    alignas(16) float seg[8] = {from[0], from[1], from[2], d[0] / len, d[1] / len, d[2] / len, 0, 0};
    alignas(16) unsigned char res[0x100];
    std::memset(res, 0, sizeof(res));
    // Same order as the game's own caller: Reset ends with a virtual call through res+0, so the base vtable must be
    // there first; then the final vtable and +0x38 = 0.
    std::memcpy(res, &vt0, sizeof(vt0));
    reset(res);
    std::memcpy(res, &vt, sizeof(vt));
    std::memset(res + 0x38, 0, 8);
    bool any = fn((void*)scene, seg, 0.0f, len, res, nullptr, 0, 0x14);
    float frac;
    std::memcpy(&frac, res + 0x14, 4);
    if (!any || !(frac >= 0.0f && frac < 1.0f)) return false;
    for (int k = 0; k < 3; ++k) hit[k] = from[k] + seg[3 + k] * frac * len;
    return true;
}

// ---------- perk multipliers (float globals, writable data): 0 = no fall damage / recoil / sway ----------
// Every switch below works the same way (core/switch.h): the API call only records what the mod wants - "off" is
// accepted anywhere, also in the main menu - and the game tick holds it on or undoes it.
struct Mult { HxSigId id; float saved; HxSwitch sw; };
Mult g_mult[3] = {{SIG_PerkFallDamageMult, 0, {}}, {SIG_PerkRecoilMult, 0, {}}, {SIG_PerkWobbleMult, 0, {}}};
// Game thread only (the game rewrites these when skills are applied, on the game thread). false = not written.
bool apply_mult(Mult& m, bool on) {
    float* p = (float*)gaddr(m.id);
    if (!p) return false;
    DWORD old;
    if (!VirtualProtect(p, 4, PAGE_READWRITE, &old)) return false;
    if (on) {
        if (*p != 0.0f) m.saved = *p;  // first time, or the game rewrote it (skill change): remember its value
        *p = 0.0f;
    } else if (*p == 0.0f) {           // still our 0: put the game's value back (a newer game value is left alone)
        *p = m.saved;
    }
    VirtualProtect(p, 4, old, &old);
    return true;
}
int set_mult(int k, int on) {
    if (!gaddr(g_mult[k].id)) return COTW_ERR_UNAVAILABLE;
    if (on && !reserve_loaded()) return COTW_ERR_NOT_IN_RESERVE;
    g_mult[k].sw.want = on != 0;
    return COTW_OK;
}

// ---------- unlimited ammo: the game's own setter (leaf "mov [rcx+0x1AF8],dl; ret", used by ply.unlimitedammo) ----------
typedef void (*AmmoLeafFn)(void*, uint8_t);
HxSwitch g_ammo;

// The flag alone breaks the double-barrel: "use ammo" (0x792740) returns at once, so the count stays 2/2 while the
// barrels empty (won't fire or reload). So each "use ammo" runs with the flag off and its inventory removal (0x766530
// from 0x7927aa) is skipped; the flag stays on otherwise, so a reload always fills the gun.
typedef void (*ConsumeAmmoFn)(void*, int);
typedef uint64_t (*RemoveItemFn)(uint32_t, int);
ConsumeAmmoFn o_consume = nullptr;
RemoveItemFn o_remove = nullptr;
thread_local int t_in_consume = 0;
void hk_consume(void* weapon, int n) {
    uintptr_t ch = g_ammo.applied ? player_char() : 0;
    bool flip = ch && rdv<uint8_t>(ch + 0x1AF8) != 0;
    if (flip) *(volatile uint8_t*)(ch + 0x1AF8) = 0;
    t_in_consume++;
    o_consume(weapon, n);
    t_in_consume--;
    if (flip) *(volatile uint8_t*)(ch + 0x1AF8) = 1;
}
uint64_t hk_remove(uint32_t item, int n) {
    if (t_in_consume && g_ammo.applied) return 0;  // a shot while unlimited ammo is on: the inventory keeps it
    return o_remove(item, n);
}
// Installed the first time a mod turns unlimited ammo on (the SDK hooks nothing no mod asked for).
// 0 not tried, 1 hooked, -1 failed: unlimited ammo then works as in 0.9.0 (the flag alone).
std::atomic<int> g_ammo_hooks{0};
void ammo_hooks_install() {
    int z = 0;
    if (!g_ammo_hooks.compare_exchange_strong(z, -1)) return;
    void* c = hx_game_addr(SIG_WeaponConsumeAmmo);
    void* r = hx_game_addr(SIG_InventoryRemoveItem);
    MH_STATUS s = c && r ? MH_CreateHook(r, (void*)&hk_remove, (void**)&o_remove) : MH_ERROR_FUNCTION_NOT_FOUND;
    if (s == MH_OK) s = MH_CreateHook(c, (void*)&hk_consume, (void**)&o_consume);
    if (s == MH_OK) s = MH_EnableHook(r);
    if (s == MH_OK) s = MH_EnableHook(c);
    if (s != MH_OK) { if (r) { MH_DisableHook(r); MH_RemoveHook(r); } if (c) MH_RemoveHook(c); }
    else g_ammo_hooks = 1;
    hx_log("COTWSDK: unlimited ammo per shot (double-barrel fix) -> %s", s == MH_OK ? "ok" : MH_StatusToString(s));
}

// ---------- infinite breath ----------
// The heart rate / breath update (0x6e6b00 in build 3413561) raises the heart rate while the breath is held, by
// HoldBreathHeartRatePenalty * HoldBreathDurationPenaltyScale * dt, and ends the hold when the heart rate passes
// HoldBreathHeartRateThreshold; after a hold it adds a "breath out" penalty of up to MaxBreathOutPenalty. Its caller
// (0x6fcf12) first multiplies two of those settings with per-player perk multipliers:
//   Player+0x24FC  hold-breath duration penalty scale      Player+0x24EC  breath-out heart-rate gain
// Held at 0, holding the breath costs no heart rate, so it never runs out. Player = *(*(Char+0x2AD0)+0x10).
// All of these offsets are in the two perk setters whose signatures must match (BreathDurationScaleSet,
// BreathOutGainSet). The game resets both to 1.0 for a new player and rewrites them on skill changes: kept at 0 from
// the game tick, and the game's own value is put back when the switch goes off.
uintptr_t player_obj() {
    uintptr_t ch = player_char();
    uintptr_t c = ch ? rdv<uintptr_t>(ch + 0x2AD0) : 0;
    return c ? rdv<uintptr_t>(c + 0x10) : 0;
}
HxSwitch g_breath;
const uint32_t kBreathField[2] = {0x24FC, 0x24EC};
HxZeroHold g_breath_hold[2];
bool breath_apply(bool on) {  // game thread
    uintptr_t p = player_obj();
    if (!p) return false;
    bool ok = true;
    for (int k = 0; k < 2; ++k) {
        float cur = 0;
        if (!rd(p + kBreathField[k], cur)) { ok = false; continue; }
        float v = on ? g_breath_hold[k].keep(cur) : g_breath_hold[k].release(cur);
        if (std::memcmp(&v, &cur, 4) != 0 && !wr(p + kBreathField[k], v)) ok = false;
    }
    return ok;
}
// ---------- dogs: profile dog block X = profile + 0xEBF8 ----------
// X+0x18 u16 max level, X+0x218 u8 dogs unlocked, X+0x1F8/+0x200 owned dogs (0xD8 each: +0 id, +4 main job,
// +0xC u16 level, +0x14 breed, +0x24 f32 xp, +0xB8 name), X+0x220 the active dog (same layout; copied into its list entry by DogSync 0x91d6d0).
uintptr_t dog_block() {
    uintptr_t p = profile();
    if (!p) return 0;
    uintptr_t X = p + 0xEBF8;
    uint8_t unlocked = 0xFF;
    uint16_t max_lvl = 0;
    if (!rd(X + 0x218, unlocked) || unlocked > 1 || !rd(X + 0x18, max_lvl) || max_lvl == 0 || max_lvl > 200) return 0;
    return X;
}
typedef void (*DogXpFn)(uintptr_t, float);
typedef void (*DogFn)(uintptr_t);
typedef void (*UiEventFn)(uint32_t);
void j_dog_xp(Job* j) {
    uintptr_t X = dog_block();
    auto xp = (DogXpFn)gaddr(SIG_DogAddXp);
    auto sync = (DogFn)gaddr(SIG_DogSync);
    auto ev = (UiEventFn)gaddr(SIG_UiPostEvent);
    if (!X || !xp || !sync || !rdv<uint8_t>(X + 0x220)) return;
    // AddDogXp indexes the level table X+0x20..X+0x28 (0x70 each) with no check: make sure it is there.
    uintptr_t lb = rdv<uintptr_t>(X + 0x20), le = rdv<uintptr_t>(X + 0x28);
    if (!lb || le <= lb || (le - lb) % 0x70) { hx_log("COTWSDK: dog level table not ready - no xp added"); return; }
    if (rdv<uint16_t>(X + 0x22C) >= rdv<uint16_t>(X + 0x18)) return;  // max level (changed since the call)
    uint16_t l0 = rdv<uint16_t>(X + 0x22C);
    xp(X, j->f[0]);
    sync(X);                   // active dog -> owned list, like the game after an award
    if (ev) ev(0x30F1ED76u);   // dog UI refresh (the event KennelDog posts)
    hx_log("COTWSDK: dog %u +%.0f xp: level %u -> %u", rdv<uint8_t>(X + 0x220), j->f[0], l0, rdv<uint16_t>(X + 0x22C));
}
void j_dog_home(Job* j) {
    uintptr_t X = dog_block();
    auto kennel = (DogFn)gaddr(SIG_DogKennel);
    if (!X || !kennel) return;
    uint8_t id = rdv<uint8_t>(X + 0x220);
    if (!id || id != (uint8_t)j->i[0]) return;  // changed since the call
    kennel(X);                                  // the game's send-home: saves, removes, resets the active dog, UI
    hx_log("COTWSDK: dog %u sent to the kennel", id);
}

// Bring a dog out = the game's own "pick this dog at the kennel" (0x91f5e0 in build 3413561, (X, u8 id)): it copies
// the owned dog into the active block X+0x220, saves, removes the dog that is out and makes a new local dog slot that
// the dog manager spawns next to the player on its next update. It has the game's own checks (multiplayer state,
// breed data, DLC). The kennel screen calls it from its UI event handler (0x8ffaf1) when X+0x390 (dog system ready)
// is set, and then posts UI event 0x3527B110: the same is done here.
typedef void (*DogSetActiveFn)(uintptr_t, uint8_t);
uintptr_t dog_owned(uintptr_t X, uint8_t id) {
    uintptr_t b = rdv<uintptr_t>(X + 0x1F8), e = rdv<uintptr_t>(X + 0x200);
    if (!id || e < b || (e - b) % 0xD8 || (e - b) / 0xD8 > 64) return 0;
    for (uintptr_t a = b; a < e; a += 0xD8)
        if (rdv<uint8_t>(a) == id) return a;
    return 0;
}
void j_dog_out(Job* j) {
    uintptr_t X = dog_block();
    auto set = (DogSetActiveFn)gaddr(SIG_DogSetActive);
    auto sync = (DogFn)gaddr(SIG_DogSync);
    auto ev = (UiEventFn)gaddr(SIG_UiPostEvent);
    uint8_t id = (uint8_t)j->i[0];
    if (!X || !set || !sync) return;
    // checked again here: the list can have changed between the call and this game tick
    if (!rdv<uint8_t>(X + 0x218) || !rdv<uint8_t>(X + 0x390)) { hx_log("COTWSDK: dog %u not brought out: the dog system isn't ready", id); return; }
    if (!dog_owned(X, id)) { hx_log("COTWSDK: dog %u not brought out: not one of your dogs", id); return; }
    // Tables the game function needs: with an empty breed table (X+0x160) it would send the current dog home, and it
    // reads the first entry of the two level tables X+0x3D8 / X+0x3F8 without a check (0x91f893, 0x91f8ed).
    for (uint32_t t : {0x160u, 0x3D8u, 0x3F8u}) {
        uintptr_t b = rdv<uintptr_t>(X + t), e = rdv<uintptr_t>(X + t + 8);
        if (!b || e <= b) { hx_log("COTWSDK: dog %u not brought out: the game's dog data isn't loaded (+0x%x)", id, t); return; }
    }
    uint8_t before = rdv<uint8_t>(X + 0x220);
    if (before && before != id) sync(X);  // the dog that is out: its live values go to its kennel entry first
    set(X, id);
    if (ev) ev(0x3527B110u);
    uint8_t after = rdv<uint8_t>(X + 0x220);
    if (after != id) hx_log("COTWSDK: the game did not bring dog %u out (active dog is now %u): not allowed here or its DLC is missing", id, after);
    else if (before == id) hx_log("COTWSDK: dog %u was the active dog already (the game brings it out again only if it wasn't out)", id);
    else hx_log("COTWSDK: dog %u is the active dog now (was %u) - it appears next to you", id, before);
}

// ---------- jobs (run on the game thread with a reserve loaded) ----------
typedef void (*TeleportFn)(void*, const float*, uint64_t);   // TeleportPlayerImmediate(unused, xform[16], 0)
typedef void (*SetActiveFn)(void*, uint8_t, uint8_t);          // PlayerSetActive(Player*, on, tell the character)
typedef void (*CharBoolFn)(void*, uint8_t);                    // SetGodMode / CharSetFlyMode (Char*, bool)
typedef void (*CharSetHealthFn)(void*, uint16_t, void*);       // +0x220 health, clamped to +0x1BA..+0x1B8 (max); r8 used when <= 0
typedef void (*AddMoneyFn)(void*, uint32_t, uint8_t, uint8_t); // (PD, amount, reason 6 = console give, notify)
typedef void (*SetTimeFn)(void*, float);                       // SetTimeOfDay(TOD, hours /*xmm1*/)
typedef void (*MapUiFn)(void*);                                // ClearUserWaypoint(MapUi)
typedef void (*SetWaypointFn)(void*, const float*);            // SetUserWaypoint(MapUi, float3)
typedef void (*ResetTreeFn)(void*, int32_t);                   // ResetSkillTree(SkillMgr, tree) - no bounds check!
typedef void (*FogRevealFn)(void*, const float*, int32_t, uint8_t);  // FogRevealCircle(F, pos, radiusCells, save)

void j_teleport(Job* j) {
    if (!rdv<uintptr_t>(local_ctrl() + 0x160)) return;  // the game reads ctrl+0x160 (+0x168) unchecked
    uintptr_t ch = player_char();
    float m[16];
    if (!rd(ch + 0x2264, m)) return;  // current body transform; translation row = +0x2294 (= player position)
    m[12] = j->f[0]; m[13] = j->f[1]; m[14] = j->f[2];
    // A teleport in the middle of a jump leaves the player frozen in the air: the jump never ends and nothing moves the
    // body any more. Fast travel switches the player off first, which ends the jump; the teleport switches them on again.
    uintptr_t phys = rdv<uintptr_t>(ch + 0x1AD0), ctx = phys ? rdv<uintptr_t>(phys + 0xC8) : 0;
    int state = ctx ? rdv<int32_t>(ctx + 0x20) : 0;   // 0 on the ground
    uintptr_t off = gaddr(SIG_PlayerSetActive);
    if (state != 0 && off) {
        hx_log("COTWSDK: teleport in the air (state %d): character reset first", state);
        ((SetActiveFn)off)((void*)(rdv<uintptr_t>(local_ctrl() + 0x160) - 0x10), 0, 1);
    }
    ((TeleportFn)gaddr(SIG_TeleportPlayerImmediate))(nullptr, m, 0);
}
void j_teleport_ground(Job* j) {
    float from[3] = {j->f[0], 2000.0f, j->f[1]}, to[3] = {j->f[0], -500.0f, j->f[1]}, hit[3];
    if (!raycast(from, to, hit)) { hx_log("COTWSDK: teleport_ground: no ground found at %.0f, %.0f", j->f[0], j->f[1]); return; }
    j->f[0] = hit[0]; j->f[1] = hit[1] + 0.5f; j->f[2] = hit[2];
    j_teleport(j);
}
void j_god(Job* j) {
    // the game's console command sets this flag byte (0xa842b7) before calling SetGodMode
    if (uint8_t* g = (uint8_t*)gaddr(SIG_GodModeGlobal)) *g = (uint8_t)(j->i[0] != 0);
    ((CharBoolFn)gaddr(SIG_SetGodMode))((void*)player_char(), (uint8_t)(j->i[0] != 0));
}
void j_fly(Job* j) { ((CharBoolFn)gaddr(SIG_CharSetFlyMode))((void*)player_char(), (uint8_t)(j->i[0] != 0)); }
void j_heal(Job*) {
    uintptr_t ch = player_char();
    uint16_t mx = rdv<uint16_t>(ch + 0x1B8);
    if (mx) ((CharSetHealthFn)gaddr(SIG_CharSetHealth))((void*)ch, mx, nullptr);
}
// AddMoney sets PD+0xEAB9 (save dirty) and only changes values when PD+0xEAB0 (profile loaded) is set: same rules here.
bool pd_ready(uintptr_t p) { return p && rdv<uint8_t>(p + 0xEAB0) != 0; }
void pd_dirty(uintptr_t p) { *(volatile uint8_t*)(p + 0xEAB9) = 1; }
void j_money(Job* j) {
    uintptr_t p = pd();
    if (!pd_ready(p)) return;
    int64_t a = j->i[0];
    uint32_t cur = rdv<uint32_t>(p + 0x378);
    if (a > 0) {
        if (a > (int64_t)INT32_MAX - (int64_t)cur) a = (int64_t)INT32_MAX - (int64_t)cur;  // AddMoney just adds: no wrap
        if (a > 0) ((AddMoneyFn)gaddr(SIG_AddMoney))((void*)p, (uint32_t)a, 6, 1);
    } else if (a < 0) {  // the game has no "take money" for this: lower the balance directly, never below 0
        pd_dirty(p);
        *(volatile uint32_t*)(p + 0x378) = (uint64_t)(-a) >= cur ? 0 : cur - (uint32_t)(-a);
    }
}
void j_points(Job* j) {
    uintptr_t p = pd();
    if (!pd_ready(p)) return;
    pd_dirty(p);
    int32_t* f = (int32_t*)(p + (j->i[1] ? 0x2F0 : 0x2EC));
    int64_t v = (int64_t)rdv<int32_t>((uintptr_t)f) + j->i[0];
    *f = (int32_t)(v < 0 ? 0 : v > 100000 ? 100000 : v);
}
void j_reset_skills(Job*) {
    if (!profile()) return;
    uintptr_t sm = profile() + 0xF068;
    uintptr_t b = rdv<uintptr_t>(sm + 0x58), e = rdv<uintptr_t>(sm + 0x60);
    if (!b || e < b || (e - b) % 8 || (e - b) / 8 > 16) { hx_log("COTWSDK: reset_skills: skill tree list not as expected - skipped"); return; }
    for (int32_t t = 0; t < (int32_t)((e - b) / 8); ++t) ((ResetTreeFn)gaddr(SIG_ResetSkillTree))((void*)sm, t);
}
void j_set_time(Job* j) {
    uintptr_t t = gptr(SIG_TodGlobal);
    if (t) ((SetTimeFn)gaddr(SIG_SetTimeOfDay))((void*)t, j->f[0]);
}
void j_set_speed(Job* j) {
    uintptr_t t = gptr(SIG_TodGlobal);
    if (t) *(volatile float*)(t + 0xF0) = j->f[0];
}
void j_set_waypoint(Job* j) {
    uintptr_t m = gptr(SIG_MapUiGlobal);
    if (!m) return;
    alignas(16) float p[4] = {j->f[0], 0.0f, j->f[1], 0.0f};
    ((SetWaypointFn)gaddr(SIG_SetUserWaypoint))((void*)m, p);
}
void j_clear_waypoint(Job*) {
    uintptr_t m = gptr(SIG_MapUiGlobal);
    if (m && rdv<uint8_t>(m + 0x3D3)) ((MapUiFn)gaddr(SIG_ClearUserWaypoint))((void*)m);  // only when one is set
}
void j_reveal(Job*) {
    if (!profile()) return;
    float pos[3];
    if (!rd(player_char() + 0x2294, pos)) return;
    // radius in fog cells (32 m each): 1024 cells covers any reserve from wherever the player stands
    ((FogRevealFn)gaddr(SIG_FogRevealCircle))((void*)(profile() + 0xF0F0), pos, 1024, 1);
}

}  // namespace

// ================= public (host table) =================
uint64_t hx_api_game_base() { return (uint64_t)GetModuleHandleW(nullptr); }

void* hx_api_game_global(const char* n) {
    if (!n) return nullptr;
    struct { const char* name; uintptr_t (*get)(); } t[] = {
        {"profile", profile},
        {"tod", [] { return gptr(SIG_TodGlobal); }},
        {"map_ui", [] { return gptr(SIG_MapUiGlobal); }},
        {"player_manager", player_mgr},
        {"player_controller", local_ctrl},
        {"player_character", player_char},
        {"camera", camera},
        {"world_scene", [] { return gptr(SIG_WorldScene); }},
        {"reserve_world", [] { return gptr(SIG_ReserveWorld); }},
        {"net_mgr", [] { return gptr(SIG_NetMgr); }},
        {"animal_manager", [] { uintptr_t w = gptr(SIG_ReserveWorld); return w ? rdv<uintptr_t>(w + 0xA8) : (uintptr_t)0; }},
        {"ui_manager", [] { return gptr(SIG_UiManagerGlobal); }},
    };
    for (auto& e : t)
        if (std::strcmp(e.name, n) == 0) return (void*)e.get();
    return nullptr;
}

int hx_api_game_ok(const char* name) {
    int i = hx_game_sig_by_name(name);
    return i >= 0 && hx_game_addr((HxSigId)i) ? 1 : 0;
}

int hx_api_in_reserve() { return reserve_loaded() ? 1 : 0; }

// Solo = at most one player in the session's player list (also when hosting alone). With more players: host when the
// local controller is player 0 (+0x148 player index), client otherwise. Best effort; mods should treat HOST and
// CLIENT both as "multiplayer".
CotwSession hx_api_session_kind() {
    uintptr_t pm = player_mgr();
    if (!pm || !reserve_loaded()) return COTW_SESSION_UNKNOWN;
    uintptr_t b = rdv<uintptr_t>(pm + 0x40), e = rdv<uintptr_t>(pm + 0x48);
    if (e < b || (e - b) % 8 || (e - b) / 8 > 64) return COTW_SESSION_UNKNOWN;
    size_t n = (e - b) / 8;
    if (n <= 1) return COTW_SESSION_SOLO;
    uint8_t idx = rdv<uint8_t>(local_ctrl() + 0x148);
    return idx == 0 ? COTW_SESSION_HOST : COTW_SESSION_CLIENT;
}

int hx_api_camera_get(CotwVec3* pos, float vp[16]) {
    NEED_SIG(SIG_CameraObject);
    uintptr_t c = camera();
    if (!c) return reserve_loaded() ? COTW_ERR_UNAVAILABLE : COTW_ERR_NOT_IN_RESERVE;
    if (pos && !rd(c + 0x84, *pos)) return COTW_ERR_UNAVAILABLE;
    if (vp) {
        float m[16];
        if (!rd(c + 0x194, m)) return COTW_ERR_UNAVAILABLE;
        std::memcpy(vp, m, sizeof(m));
    }
    return COTW_OK;
}

namespace {
bool client_size(uint32_t* w, uint32_t* h) {
    RECT r{};
    HWND hw = hx_overlay_hwnd();
    if (!hw || !GetClientRect(hw, &r) || r.right <= 0 || r.bottom <= 0) return false;
    *w = (uint32_t)r.right; *h = (uint32_t)r.bottom;
    return true;
}
}

int hx_api_camera_get_view(CotwCameraView* out) {
    if (!out) return COTW_ERR_ARGS;
    NEED_SIG(SIG_CameraObject);
    uintptr_t c = camera();
    if (!c) return reserve_loaded() ? COTW_ERR_UNAVAILABLE : COTW_ERR_NOT_IN_RESERVE;
    float pos[3], m[16];
    CamDerived d{};
    if (!rd(c + 0x84, pos) || !rd(c + 0x194, m) || !cm_derive(m, &d)) return COTW_ERR_UNAVAILABLE;
    CotwCameraView v{};
    v.pos = {pos[0], pos[1], pos[2]};
    v.forward = {d.forward[0], d.forward[1], d.forward[2]};
    v.right = {d.right[0], d.right[1], d.right[2]};
    v.up = {d.up[0], d.up[1], d.up[2]};
    v.vfov = d.vfov; v.hfov = d.hfov;
    client_size(&v.screen_w, &v.screen_h);
    *out = v;
    return COTW_OK;
}

int hx_api_world_to_screen(const CotwVec3* world, float* x, float* y) {
    if (!world || !x || !y) return COTW_ERR_ARGS;
    NEED_SIG(SIG_CameraObject);
    uintptr_t c = camera();
    if (!c) return reserve_loaded() ? COTW_ERR_UNAVAILABLE : COTW_ERR_NOT_IN_RESERVE;
    float pos[3], m[16];
    uint32_t w = 0, h = 0;
    if (!rd(c + 0x84, pos) || !rd(c + 0x194, m) || !client_size(&w, &h)) return COTW_ERR_UNAVAILABLE;
    float p[3] = {world->x, world->y, world->z};
    return cm_world_to_screen(m, pos, cm_relative(m, pos), p, (float)w, (float)h, x, y) ? COTW_OK : COTW_ERR_UNAVAILABLE;
}

int hx_api_player_get_pos(CotwVec3* pos) {
    if (!pos) return COTW_ERR_ARGS;
    NEED_RESERVE();
    return rd(player_char() + 0x2294, *pos) ? COTW_OK : COTW_ERR_UNAVAILABLE;
}
int hx_api_player_teleport(const CotwVec3* p) {
    if (!p || !std::isfinite(p->x) || !std::isfinite(p->y) || !std::isfinite(p->z)) return COTW_ERR_ARGS;
    NEED_SIG(SIG_TeleportPlayerImmediate);
    NEED_RESERVE();
    return run_game(j_teleport, p->x, p->y, p->z);
}
int hx_api_player_teleport_ground(float x, float z) {
    if (!std::isfinite(x) || !std::isfinite(z)) return COTW_ERR_ARGS;
    NEED_SIG(SIG_TeleportPlayerImmediate);
    NEED_SIG(SIG_WorldRaycast);
    NEED_SIG(SIG_RaycastResultVtable);
    NEED_RESERVE();
    return run_game(j_teleport_ground, x, z);
}
int hx_api_player_set_god_mode(int on) { NEED_SIG(SIG_SetGodMode); NEED_RESERVE(); return run_game(j_god, 0, 0, 0, 0, on); }
int hx_api_player_set_fly_mode(int on) { NEED_SIG(SIG_CharSetFlyMode); NEED_RESERVE(); return run_game(j_fly, 0, 0, 0, 0, on); }
int hx_api_player_heal() { NEED_SIG(SIG_CharSetHealth); NEED_RESERVE(); return run_game(j_heal); }
int hx_api_player_set_no_fall_damage(int on) { return set_mult(0, on); }
int hx_api_player_set_no_recoil(int on) { return set_mult(1, on); }
int hx_api_player_set_no_sway(int on) { return set_mult(2, on); }
int hx_api_player_add_money(int32_t a) { NEED_SIG(SIG_AddMoney); NEED_SIG(SIG_ProfileGlobal); NEED_RESERVE(); return run_game(j_money, 0, 0, 0, 0, a); }
int hx_api_player_add_skill_points(int32_t a) { NEED_SIG(SIG_ProfileGlobal); NEED_RESERVE(); return run_game(j_points, 0, 0, 0, 0, a, 0); }
int hx_api_player_add_perk_points(int32_t a) { NEED_SIG(SIG_ProfileGlobal); NEED_RESERVE(); return run_game(j_points, 0, 0, 0, 0, a, 1); }
int hx_api_player_reset_skills() { NEED_SIG(SIG_ResetSkillTree); NEED_SIG(SIG_ProfileGlobal); NEED_RESERVE(); return run_game(j_reset_skills); }

// TOD (CWorldTime): +0xE8 hour, +0xF0 speed (the TodGlobal pattern itself writes 1.0 to +0xF0).
int hx_api_world_get_time(float* h) {
    if (!h) return COTW_ERR_ARGS;
    NEED_SIG(SIG_TodGlobal);
    uintptr_t t = gptr(SIG_TodGlobal);
    if (!t) return COTW_ERR_NOT_IN_RESERVE;
    return rd(t + 0xE8, *h) ? COTW_OK : COTW_ERR_UNAVAILABLE;
}
int hx_api_world_set_time(float h) {
    if (!std::isfinite(h)) return COTW_ERR_ARGS;
    h = std::fmod(h, 24.0f);
    if (h < 0) h += 24.0f;
    NEED_SIG(SIG_SetTimeOfDay);
    NEED_SIG(SIG_TodGlobal);
    NEED_RESERVE();
    return run_game(j_set_time, h);
}
int hx_api_world_get_time_speed(float* s) {
    if (!s) return COTW_ERR_ARGS;
    NEED_SIG(SIG_TodGlobal);
    uintptr_t t = gptr(SIG_TodGlobal);
    if (!t) return COTW_ERR_NOT_IN_RESERVE;
    return rd(t + 0xF0, *s) ? COTW_OK : COTW_ERR_UNAVAILABLE;
}
int hx_api_world_set_time_speed(float s) {
    if (!std::isfinite(s) || s < 0.0f || s > 1000.0f) return COTW_ERR_ARGS;
    NEED_SIG(SIG_TodGlobal);
    NEED_RESERVE();
    return run_game(j_set_speed, s);
}
// MapUi: waypoint x/y/z at +0x390/+0x394/+0x398 (SetUserWaypoint stores them there), has-waypoint byte +0x3D3.
int hx_api_world_get_waypoint(CotwVec3* p, int* has) {
    if (!p && !has) return COTW_ERR_ARGS;
    NEED_SIG(SIG_MapUiGlobal);
    uintptr_t m = gptr(SIG_MapUiGlobal);
    if (!m) return COTW_ERR_NOT_IN_RESERVE;
    uint8_t h = 0;
    if (!rd(m + 0x3D3, h)) return COTW_ERR_UNAVAILABLE;
    if (has) *has = h ? 1 : 0;
    if (p && !rd(m + 0x390, *p)) return COTW_ERR_UNAVAILABLE;
    return COTW_OK;
}
int hx_api_world_set_waypoint(float x, float z) {
    if (!std::isfinite(x) || !std::isfinite(z)) return COTW_ERR_ARGS;
    NEED_SIG(SIG_SetUserWaypoint);
    NEED_SIG(SIG_MapUiGlobal);
    NEED_RESERVE();
    return run_game(j_set_waypoint, x, z);
}
int hx_api_world_clear_waypoint() { NEED_SIG(SIG_ClearUserWaypoint); NEED_SIG(SIG_MapUiGlobal); NEED_RESERVE(); return run_game(j_clear_waypoint); }
int hx_api_world_reveal_map() { NEED_SIG(SIG_FogRevealCircle); NEED_SIG(SIG_ProfileGlobal); NEED_RESERVE(); return run_game(j_reveal); }
int hx_api_world_raycast(const CotwVec3* from, const CotwVec3* to, CotwVec3* hit, int* did_hit) {
    if (!from || !to) return COTW_ERR_ARGS;
    NEED_SIG(SIG_WorldRaycast);
    NEED_SIG(SIG_RaycastResultVtable);
    if (!hx_on_game_thread()) return COTW_ERR_THREAD;
    NEED_RESERVE();
    float h[3];
    bool ok = raycast(&from->x, &to->x, h);
    if (did_hit) *did_hit = ok ? 1 : 0;
    if (ok && hit) { hit->x = h[0]; hit->y = h[1]; hit->z = h[2]; }
    return COTW_OK;
}

// Every game tick: keep the perk multipliers at 0 while their switch is on (the game rewrites them on skill changes).
void hx_api_game_tick() {
    hx_weapon_tick();
    if (HxSwitch::Act a = g_ammo.step()) {  // KEEP: also a new character after a reserve load or respawn
        uintptr_t ch = player_char();
        auto fn = (AmmoLeafFn)gaddr(SIG_UnlimitedAmmoLeaf);
        bool ok = ch && fn;
        if (ok && a == HxSwitch::KEEP && rdv<uint8_t>(ch + 0x1AF8) == 0) fn((void*)ch, 1);
        if (ok && a == HxSwitch::RELEASE) fn((void*)ch, 0);
        g_ammo.done(a, ok);
    }
    if (HxSwitch::Act a = g_breath.step()) {  // KEEP: also a new player object, or the game rewrote its multipliers
        bool was = g_breath.applied;
        g_breath.done(a, breath_apply(a == HxSwitch::KEEP));
        if (was != g_breath.applied) hx_log("COTWSDK: infinite breath %s", g_breath.applied ? "on" : "off");
    }
    for (auto& m : g_mult)
        if (HxSwitch::Act a = m.sw.step()) {
            float* p = (float*)gaddr(m.id);
            bool ok = p != nullptr;
            if (ok && a == HxSwitch::KEEP && (!m.sw.applied || *p != 0.0f)) ok = apply_mult(m, true);
            if (ok && a == HxSwitch::RELEASE) ok = apply_mult(m, false);
            m.sw.done(a, ok);
        }
}

// "On" needs a reserve (there is no player to change otherwise). "Off" always works: it is carried out on the next
// game tick, which can be the first tick of the next reserve.
int hx_api_player_set_unlimited_ammo(int on) {
    NEED_SIG(SIG_UnlimitedAmmoLeaf);
    if (on) NEED_RESERVE();
    if (on) ammo_hooks_install();
    g_ammo.want = on != 0;
    return COTW_OK;
}
int hx_api_player_set_infinite_breath(int on) {
    NEED_SIG(SIG_BreathDurationScaleSet);
    NEED_SIG(SIG_BreathOutGainSet);
    if (on) NEED_RESERVE();
    g_breath.want = on != 0;
    return COTW_OK;
}

// UiIsLayerActive's table, read without calling the game: UiManager+0x688/+0x690 = {u32 hashlittle(name), u8 on},
// 8 bytes each (offsets pinned by the UiIsLayerActive signature).
int hx_api_ui_screen_open(const char* name) {
    if (!name || !*name) return COTW_ERR_ARGS;
    NEED_SIG(SIG_UiIsLayerActive);
    uintptr_t ui = gptr(SIG_UiManagerGlobal);
    if (!ui) return COTW_ERR_UNAVAILABLE;
    uintptr_t b = rdv<uintptr_t>(ui + 0x688), e = rdv<uintptr_t>(ui + 0x690);
    if (!b || e < b || (e - b) % 8 || (e - b) > 8 * 4096) return COTW_ERR_UNAVAILABLE;
    uint32_t h = hx_hashlittle(name);
    std::vector<uint8_t> t(e - b);
    if (!t.empty() && !rd_bytes(b, t.data(), t.size())) return COTW_ERR_UNAVAILABLE;
    for (size_t i = 0; i < t.size(); i += 8) {
        uint32_t k;
        std::memcpy(&k, &t[i], 4);
        if (k == h && t[i + 4]) return 1;
    }
    return 0;
}

int hx_api_dog_list(CotwDog* out, int max, int* count) {
    if (count) *count = 0;
    if (!count || max < 0 || (max > 0 && !out)) return COTW_ERR_ARGS;
    uintptr_t X = dog_block();
    if (!X) return COTW_ERR_NOT_IN_RESERVE;
    uintptr_t b = rdv<uintptr_t>(X + 0x1F8), e = rdv<uintptr_t>(X + 0x200);
    if (e < b || (e - b) % 0xD8 || (e - b) / 0xD8 > 64) return COTW_ERR_UNAVAILABLE;
    uint8_t active = rdv<uint8_t>(X + 0x220);
    int32_t max_lvl = rdv<uint16_t>(X + 0x18);
    int n = 0;
    for (uintptr_t a = b; a < e && n < max; a += 0xD8) {
        uint8_t id = rdv<uint8_t>(a);
        if (!id) continue;
        bool act = id == active;
        uintptr_t src = act ? X + 0x220 : a;  // the active dog's live values (its list entry is only synced on awards)
        CotwDog d{};
        d.id = id;
        d.active = act ? 1 : 0;
        d.level = rdv<uint16_t>(src + 0xC);
        d.max_level = max_lvl;
        d.xp = rdv<float>(src + 0x24);
        d.job = rdv<uint32_t>(src + 0x4);     // X+0x224 is compared with the job hashes (0x8fafe0, 0x8fb4a0, 0x8fb720)
        d.breed = rdv<uint32_t>(src + 0x14);  // matched against the breed table when a dog is picked (0x91f716)
        // name: a 0-terminated text inside the entry at +0xB8 (the kennel pick reads X+0x2D8 with strlen, 0x91f7ce)
        // The entry copy (0x3b3791) moves +0xB8..+0xCC as plain bytes and the next field starts at +0xD0: read at most
        // the 24 bytes before it.
        if (rd_bytes(src + 0xB8, d.name, 24)) {
            d.name[23] = 0;
            for (char* c = d.name; *c; ++c)
                if ((unsigned char)*c < 0x20) *c = ' ';
        } else {
            d.name[0] = 0;
        }
        out[n++] = d;
    }
    *count = n;
    return COTW_OK;
}
int hx_api_dog_add_xp(int32_t xp) {
    if (xp <= 0 || xp > 10000000) return COTW_ERR_ARGS;
    NEED_SIG(SIG_DogAddXp);
    NEED_SIG(SIG_DogSync);
    NEED_RESERVE();
    uintptr_t X = dog_block();
    if (!X) { hx_log("COTWSDK: dog_add_xp: dog data not found"); return COTW_ERR_UNAVAILABLE; }
    uint8_t id = rdv<uint8_t>(X + 0x220);
    uint16_t lvl = rdv<uint16_t>(X + 0x22C), max_lvl = rdv<uint16_t>(X + 0x18);
    if (!id) { hx_log("COTWSDK: dog_add_xp: no active dog"); return COTW_ERR_UNAVAILABLE; }
    if (lvl >= max_lvl) { hx_log("COTWSDK: dog_add_xp: dog %u is max level (%u/%u)", id, lvl, max_lvl); return COTW_ERR_UNAVAILABLE; }
    return run_game(j_dog_xp, (float)xp);
}
int hx_api_dog_send_home() {
    NEED_SIG(SIG_DogKennel);
    NEED_RESERVE();
    uintptr_t X = dog_block();
    uint8_t id = X ? rdv<uint8_t>(X + 0x220) : 0;
    if (!id) return COTW_ERR_UNAVAILABLE;
    return run_game(j_dog_home, 0, 0, 0, 0, id);
}
int hx_api_dog_bring_out(uint32_t id) {
    NEED_SIG(SIG_DogSetActive);
    NEED_SIG(SIG_DogSystemReady);
    NEED_SIG(SIG_DogSync);
    NEED_RESERVE();
    uintptr_t X = dog_block();
    if (!X || !rdv<uint8_t>(X + 0x218) || !rdv<uint8_t>(X + 0x390)) return COTW_ERR_UNAVAILABLE;
    if (id == 0 || id > 255 || !dog_owned(X, (uint8_t)id)) return COTW_ERR_ARGS;
    return run_game(j_dog_out, 0, 0, 0, 0, (int32_t)id);
}
uintptr_t hx_api_player_char() { return reserve_loaded() ? player_char() : 0; }

