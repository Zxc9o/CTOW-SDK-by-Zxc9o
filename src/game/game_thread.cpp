#include "game/game_thread.h"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <vector>
#include "MinHook.h"
#include "core/job_queue.h"
#include "core/log.h"
#include "core/reserve_watch.h"
#include "game/resolve.h"
#include "game/game_api.h"

namespace {
typedef void(__fastcall* PumpFn)(void*, void*, void*, void*);
PumpFn o_pump = nullptr;
HxJobQueue g_jobs;
thread_local bool t_game_thread = false;
std::atomic<unsigned> g_gen{1};
std::atomic<void*> g_last_world{nullptr};
std::atomic<unsigned long long> g_last_tick_ms{0};
std::mutex g_tick_mu;
struct Tick { const void* owner; void (*fn)(void*); void* user; };
std::vector<Tick> g_ticks;
std::vector<Tick> g_loaded;
HxReserveWatch g_watch;

double now_ms() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

void track_reserve() {
    void** g = (void**)hx_game_addr(SIG_ReserveWorld);
    void* w = g ? *g : nullptr;
    if (w != g_last_world.load()) {
        g_last_world.store(w);
        unsigned gen = ++g_gen;
        hx_log("COTWSDK: reserve %s (gen %u)", w ? "loaded" : "unloaded", gen);
    }
}

void __fastcall hk_pump(void* a, void* b, void* c, void* d) {
    o_pump(a, b, c, d);  // the game's own work first, unchanged
    t_game_thread = true;
    unsigned long long now = GetTickCount64();
    // This function only runs while a world runs. A gap means the game was in a menu or loading: count it as a new
    // reserve even if the next world object happens to sit at the same address, so old jobs are dropped.
    if (g_last_tick_ms.load() && now - g_last_tick_ms.load() > 1000) {
        unsigned gen = ++g_gen;
        hx_log("COTWSDK: game ticks resumed after a pause (gen %u)", gen);
    }
    g_last_tick_ms.store(now);
    track_reserve();
    g_jobs.drain(g_gen.load(), 64, 2.0, now_ms);
    hx_api_game_tick();
    std::vector<Tick> ticks;
    bool loaded = g_watch.update(g_gen.load(), g_last_world.load(), (const void*)hx_api_player_char());
    {
        std::lock_guard<std::mutex> l(g_tick_mu);
        ticks = g_ticks;
        if (loaded) {
            hx_log("COTWSDK: reserve ready (%zu callbacks)", g_loaded.size());
            ticks.insert(ticks.begin(), g_loaded.begin(), g_loaded.end());
        }
    }
    for (auto& t : ticks) {
        try {
            t.fn(t.user);
        } catch (...) {
        }
    }
}
}  // namespace

bool hx_game_thread_install() {
    void* target = hx_game_addr(SIG_GameThreadPump);
    if (!target) {
        hx_log("COTWSDK: game thread pump not found - game functions that need it are off");
        return false;
    }
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) return false;
    s = MH_CreateHook(target, (void*)&hk_pump, (void**)&o_pump);
    if (s == MH_OK) s = MH_EnableHook(target);
    hx_log("COTWSDK: game thread pump at %p -> %s", target, s == MH_OK ? "ok" : MH_StatusToString(s));
    return s == MH_OK;
}

bool hx_on_game_thread() { return t_game_thread; }
void hx_game_post(void (*fn)(void*), void* user, void (*drop)(void*)) { g_jobs.post(fn, user, g_gen.load(), drop); }
void hx_game_on_tick(const void* owner, void (*fn)(void*), void* user) {
    if (!fn) return;
    std::lock_guard<std::mutex> l(g_tick_mu);
    g_ticks.push_back({owner, fn, user});
}
void hx_game_drop_owner(const void* owner) {
    std::lock_guard<std::mutex> l(g_tick_mu);
    std::vector<Tick> keep;
    for (auto& t : g_ticks) if (t.owner != owner) keep.push_back(t);
    g_ticks.swap(keep);
    keep.clear();
    for (auto& t : g_loaded) if (t.owner != owner) keep.push_back(t);
    g_loaded.swap(keep);
}
unsigned hx_reserve_gen() { return g_gen.load(); }
bool hx_game_pump_running() { return GetTickCount64() - g_last_tick_ms.load() < 2000; }
void hx_game_on_reserve_loaded(const void* owner, void (*fn)(void*), void* user) {
    if (!fn) return;
    std::lock_guard<std::mutex> l(g_tick_mu);
    g_loaded.push_back({owner, fn, user});
}
