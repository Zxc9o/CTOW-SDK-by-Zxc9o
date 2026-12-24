// The CotwHost table given to mods, and the mod loader.
#include "host/host.h"
#include <cstring>
#include <windows.h>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include "MinHook.h"
#include "cotwsdk.h"
#include "core/log.h"
#include "core/modlist.h"
#include "core/pattern.h"
#include "game/resolve.h"
#include "game/game_api.h"
#include "game/animals.h"
#include "data/archive.h"
#include "data/formats.h"
#include "game/game_thread.h"
#include "imgui.h"
#include "imgui_internal.h"  // ImGuiErrorRecoveryState: one mod's ImGui mistakes don't leak into the next
#include "overlay/game_input.h"
#include "overlay/overlay.h"

#include "version.h"

HxInputState g_input;
HxToasts g_toasts;

struct CotwMod {
    int index;
    HxModInfo info;
    std::string dir_utf8;
    HMODULE dll = nullptr;
};

struct HxOverlayLockGuard {
    void lock() { hx_overlay_lock(); }
    void unlock() { hx_overlay_unlock(); }
};
static HxOverlayLockGuard g_overlay_lock_guard;

static std::vector<std::unique_ptr<CotwMod>> g_mods;  // only grows; pointers stay valid
static std::mutex g_rows_mu;
static std::vector<HxModRow> g_rows;
static std::map<int, std::string> g_ids;  // mod index -> id (guarded by g_rows_mu; read from any thread)

struct FrameCb { CotwMod* mod; CotwFrameFn fn; void* user; };
static std::mutex g_frame_mu;
static std::vector<FrameCb> g_frames;

static std::mutex g_hook_mu;
struct HookEntry { CotwMod* mod; void* trampoline; bool enabled; };
static std::map<void*, HookEntry> g_hooks;  // target -> owner (never removed: see hook_remove)

static std::atomic<bool> g_sdk_window{false};
static std::mutex g_block_mu;
static std::string g_game_build;

std::vector<HxModRow> hx_mod_rows() {
    std::lock_guard<std::mutex> l(g_rows_mu);
    return g_rows;
}

static void add_row(const HxModRow& r) {
    std::lock_guard<std::mutex> l(g_rows_mu);
    g_rows.push_back(r);
}

// ---- input blocking ----
void hx_update_block() {
    bool release_capture = false;
    {
        std::lock_guard<std::mutex> l(g_block_mu);
        bool want = g_sdk_window.load() || g_input.captured();
        bool now = g_menu_open.load();
        if (want == now) return;
        hx_game_input_menu(want);  // before the flag: on unblock the cursor is put back first
        g_menu_open.store(want);
        HWND h = hx_overlay_hwnd();
        release_capture = !want && h && GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId() && GetCapture() == h;
        hx_log("COTWSDK: game input %s", want ? "blocked (menu open)" : "back to the game");
    }
    // Outside g_block_mu: ReleaseCapture sends WM_CAPTURECHANGED to our WndProc right away, which may take the overlay
    // lock - while the render thread may hold the overlay lock and wait for g_block_mu (a mod calling capture_input).
    if (release_capture) ReleaseCapture();
}
void hx_set_sdk_window(bool open) {
    g_sdk_window.store(open);
    hx_update_block();
}
bool hx_sdk_window_open() { return g_sdk_window.load(); }

// ---- host functions ----
static void h_log(CotwMod* m, const char* text) {
    if (!m || !text) return;
    hx_log("[%s] %s", m->info.id.c_str(), text);
}
static void h_toast(CotwMod* m, const char* text, float seconds) {
    if (!m || !text) return;
    g_toasts.push(m->info.id, text, seconds, GetTickCount64() / 1000.0);
}
static void* h_imgui_context() { return hx_overlay_imgui_context(); }
static int h_imgui_check(CotwMod* m, int v, uint32_t io, uint32_t style, uint32_t v2, uint32_t v4, uint32_t dv,
                         uint32_t di) {
    const char* id = m ? m->info.id.c_str() : "?";
    if (v != IMGUI_VERSION_NUM) {
        hx_log("COTWSDK: [%s] built with ImGui %d, the SDK has %d (" IMGUI_VERSION ") - its ImGui is off", id, v,
               IMGUI_VERSION_NUM);
        return 0;
    }
    if (io != sizeof(ImGuiIO) || style != sizeof(ImGuiStyle) || v2 != sizeof(ImVec2) || v4 != sizeof(ImVec4) ||
        dv != sizeof(ImDrawVert) || di != sizeof(ImDrawIdx)) {
        hx_log("COTWSDK: [%s] ImGui built with different settings (imconfig.h) than the SDK - its ImGui is off", id);
        return 0;
    }
    return 1;
}
static void h_imgui_allocators(void** a, void** f, void** u) {
    ImGuiMemAllocFunc af;
    ImGuiMemFreeFunc ff;
    void* ud;
    ImGui::GetAllocatorFunctions(&af, &ff, &ud);
    if (a) *a = (void*)af;
    if (f) *f = (void*)ff;
    if (u) *u = ud;
}
static void h_on_frame(CotwMod* m, CotwFrameFn fn, void* user) {
    if (!m || !fn) return;
    std::lock_guard<std::mutex> l(g_frame_mu);
    g_frames.push_back({m, fn, user});
}
static int h_add_hotkey(CotwMod* m, int vk, CotwKeyFn fn, void* user) {
    if (!m) return -1;
    int r = g_input.add_hotkey(m->index, vk, fn, user);
    if (r == 0 && g_input.shared(vk)) hx_log("COTWSDK: [%s] key 0x%02X is shared with another mod", m->info.id.c_str(), vk);
    return r;
}
static int h_remove_hotkey(CotwMod* m, int vk, CotwKeyFn fn, void* user) {
    if (!m) return -1;
    return g_input.remove_hotkey(m->index, vk, fn, user);
}
static void h_capture_input(CotwMod* m, int on) {
    if (!m) return;
    bool was = false;
    for (int i : g_input.capturing()) if (i == m->index) was = true;
    g_input.set_capture(m->index, on != 0);
    if (on && !was) {
        hx_log("COTWSDK: [%s] took mouse and keyboard", m->info.id.c_str());
        g_toasts.push(m->info.id, "Took mouse and keyboard (F7 = COTW SDK window to release)", 3.0f,
                      GetTickCount64() / 1000.0);
    }
    hx_update_block();
}
static const char* h_mod_dir(CotwMod* m) { return m ? m->dir_utf8.c_str() : ""; }

static void* h_pattern_scan(const char* text) { return hx_scan_exe(text); }

static int h_hook_install(CotwMod* m, void* target, void* detour, void** original) {
    if (!m || !target || !detour || !original) return -1;
    *original = nullptr;
    std::lock_guard<std::mutex> l(g_hook_mu);
    auto it = g_hooks.find(target);
    if (it != g_hooks.end()) {
        if (it->second.mod == m && !it->second.enabled) {  // same mod turning its own hook back on
            if (MH_EnableHook(target) != MH_OK) return -3;
            it->second.enabled = true;
            *original = it->second.trampoline;
            return 0;
        }
        hx_log("COTWSDK: [%s] hook %p refused: already hooked by [%s]", m->info.id.c_str(), target,
               it->second.mod->info.id.c_str());
        return -2;
    }
    void* tramp = nullptr;
    MH_STATUS s = MH_CreateHook(target, detour, &tramp);
    if (s == MH_ERROR_ALREADY_CREATED) {
        hx_log("COTWSDK: [%s] hook %p refused: the SDK itself hooks it", m->info.id.c_str(), target);
        return -2;
    }
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s != MH_OK) {
        MH_RemoveHook(target);
        hx_log("COTWSDK: [%s] hook %p failed: %s", m->info.id.c_str(), target, MH_StatusToString(s));
        return -3;
    }
    g_hooks[target] = {m, tramp, true};
    *original = tramp;
    hx_log("COTWSDK: [%s] hook %p ok", m->info.id.c_str(), target);
    return 0;
}
// Only disables: freeing the trampoline could pull code out from under a thread that is running it right now.
static int h_hook_remove(CotwMod* m, void* target) {
    if (!m || !target) return -1;
    std::lock_guard<std::mutex> l(g_hook_mu);
    auto it = g_hooks.find(target);
    if (it == g_hooks.end() || it->second.mod != m) return -1;
    if (it->second.enabled && MH_DisableHook(target) != MH_OK) return -3;
    it->second.enabled = false;
    return 0;
}

static int h_game_thread_post(CotwMod* m, CotwJobFn fn, void* user) {
    if (!m || !fn) return COTW_ERR_ARGS;
    if (!hx_game_addr(SIG_GameThreadPump)) return COTW_ERR_UNAVAILABLE;
    if (!hx_api_in_reserve() || !hx_game_pump_running()) return COTW_ERR_NOT_IN_RESERVE;
    hx_game_post(fn, user);
    return COTW_QUEUED;
}
static int h_on_game_thread() { return hx_on_game_thread() ? 1 : 0; }
static int h_data_read(const char* path, void* buf, uint32_t cap, uint32_t* size) {
    if (size) *size = 0;
    if (!path || !size) return COTW_ERR_ARGS;
    std::vector<uint8_t> d;
    try {  // a failed allocation (game short on memory) must not leave through the C API
        if (hx_data_read(path, d) != 0) return COTW_ERR_UNAVAILABLE;
    } catch (...) {
        return COTW_ERR_UNAVAILABLE;
    }
    if (d.size() > 0xFFFFFFFFu) return COTW_ERR_UNAVAILABLE;
    *size = (uint32_t)d.size();
    if (!buf || cap < d.size()) return COTW_ERR_ARGS;
    if (!d.empty()) std::memcpy(buf, d.data(), d.size());
    return COTW_OK;
}
static int h_adf_number(const void* adf, uint32_t size, const char* q, double* out) {
    if (!adf || !q || !out) return COTW_ERR_ARGS;
    try {
        return hx_adf_query((const uint8_t*)adf, size, q, out, nullptr) == 0 ? COTW_OK : COTW_ERR_UNAVAILABLE;
    } catch (...) {
        return COTW_ERR_UNAVAILABLE;
    }
}
static int h_adf_count(const void* adf, uint32_t size, const char* q, uint32_t* count) {
    if (!adf || !q || !count) return COTW_ERR_ARGS;
    try {
        return hx_adf_query((const uint8_t*)adf, size, q, nullptr, count) == 1 ? COTW_OK : COTW_ERR_UNAVAILABLE;
    } catch (...) {
        return COTW_ERR_UNAVAILABLE;
    }
}
static void h_on_reserve_loaded(CotwMod* m, CotwJobFn fn, void* user) {
    if (m && fn) hx_game_on_reserve_loaded(m, fn, user);
}
static void h_on_game_tick(CotwMod* m, CotwJobFn fn, void* user) {
    if (m && fn) hx_game_on_tick(m, fn, user);
}

static CotwHost g_host;

static void fill_host(const std::string& build) {
    g_game_build = build;
    g_host = CotwHost{};
    g_host.size = sizeof(CotwHost);
    g_host.api_version = COTWSDK_API_VERSION;
    g_host.sdk_version = COTWSDK_VERSION;
    g_host.game_build = g_game_build.c_str();
    g_host.log = h_log;
    g_host.toast = h_toast;
    g_host.imgui_context = h_imgui_context;
    g_host.imgui_check = h_imgui_check;
    g_host.imgui_allocators = h_imgui_allocators;
    g_host.on_frame = h_on_frame;
    g_host.add_hotkey = h_add_hotkey;
    g_host.capture_input = h_capture_input;
    g_host.mod_dir = h_mod_dir;
    g_host.pattern_scan = h_pattern_scan;
    g_host.hook_install = h_hook_install;
    g_host.hook_remove = h_hook_remove;
    g_host.game_thread_post = h_game_thread_post;
    g_host.on_game_thread = h_on_game_thread;
    g_host.on_game_tick = h_on_game_tick;
    g_host.game_base = hx_api_game_base;
    g_host.game_global = hx_api_game_global;
    g_host.game_ok = hx_api_game_ok;
    g_host.session_kind = hx_api_session_kind;
    g_host.in_reserve = hx_api_in_reserve;
    g_host.camera_get = hx_api_camera_get;
    g_host.player_get_pos = hx_api_player_get_pos;
    g_host.player_teleport = hx_api_player_teleport;
    g_host.player_teleport_ground = hx_api_player_teleport_ground;
    g_host.player_set_god_mode = hx_api_player_set_god_mode;
    g_host.player_heal = hx_api_player_heal;
    g_host.player_set_no_fall_damage = hx_api_player_set_no_fall_damage;
    g_host.player_set_no_recoil = hx_api_player_set_no_recoil;
    g_host.player_set_no_sway = hx_api_player_set_no_sway;
    g_host.player_set_fly_mode = hx_api_player_set_fly_mode;
    g_host.player_add_money = hx_api_player_add_money;
    g_host.player_add_skill_points = hx_api_player_add_skill_points;
    g_host.player_add_perk_points = hx_api_player_add_perk_points;
    g_host.player_reset_skills = hx_api_player_reset_skills;
    g_host.world_get_time = hx_api_world_get_time;
    g_host.world_set_time = hx_api_world_set_time;
    g_host.world_get_time_speed = hx_api_world_get_time_speed;
    g_host.world_set_time_speed = hx_api_world_set_time_speed;
    g_host.world_get_waypoint = hx_api_world_get_waypoint;
    g_host.world_set_waypoint = hx_api_world_set_waypoint;
    g_host.world_clear_waypoint = hx_api_world_clear_waypoint;
    g_host.world_reveal_map = hx_api_world_reveal_map;
    g_host.world_raycast = hx_api_world_raycast;
    g_host.animals_enum = hx_api_animals_enum;
    g_host.player_set_unlimited_ammo = hx_api_player_set_unlimited_ammo;
    g_host.player_set_infinite_breath = hx_api_player_set_infinite_breath;
    g_host.ui_screen_open = hx_api_ui_screen_open;
    g_host.dog_list = hx_api_dog_list;
    g_host.dog_add_xp = hx_api_dog_add_xp;
    g_host.dog_send_home = hx_api_dog_send_home;
    g_host.dog_bring_out = hx_api_dog_bring_out;
    g_host.camera_get_view = hx_api_camera_get_view;
    g_host.world_to_screen = hx_api_world_to_screen;
    g_host.weapon_get = hx_api_weapon_get;
    g_host.shot_at = hx_api_shot_at;
    g_host.shot_path = hx_api_shot_path;
    g_host.shot_to_screen = hx_api_shot_to_screen;
    g_host.equipment_name = hx_api_equipment_name;
    g_host.remove_hotkey = h_remove_hotkey;
    g_host.on_reserve_loaded = h_on_reserve_loaded;
    g_host.data_read = h_data_read;
    g_host.adf_number = h_adf_number;
    g_host.adf_count = h_adf_count;
    g_host.animal_fur = hx_api_animal_fur;
}

static std::string to_utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string hx_read_game_build(const std::filesystem::path& game_dir);  // core/build_id.h

void hx_load_mods(const std::filesystem::path& game_dir) {
    fill_host(hx_read_game_build(game_dir));
    std::filesystem::path root = game_dir / "cotwsdk_mods";
    HxModScan scan = hx_scan_mods(root, COTWSDK_API_VERSION);
    hx_log("COTWSDK: %zu mod(s) in cotwsdk_mods, %zu skipped", scan.ok.size(), scan.skipped.size());
    for (auto& s : scan.skipped) {
        hx_log("COTWSDK: skipped %s: %s", s.first.c_str(), s.second.c_str());
        add_row({s.first, "", "", "skipped: " + s.second, false});
    }
    for (auto& info : scan.ok) {
        auto mod = std::make_unique<CotwMod>();
        mod->index = (int)g_mods.size() + 1;
        mod->info = info;
        mod->dir_utf8 = to_utf8(info.dir.wstring());
        CotwMod* m = mod.get();
        g_mods.push_back(std::move(mod));  // only the worker thread touches g_mods
        {
            std::lock_guard<std::mutex> l(g_rows_mu);
            g_ids[m->index] = info.id;
        }
        hx_log("COTWSDK: loading %s %s (%s)", info.id.c_str(), info.version.c_str(), info.dll.c_str());
        std::wstring dll = (info.dir / info.dll).wstring();
        std::string status;
        bool init_called = false;
        // Loading (DllMain, virus scan of a new file) happens OUTSIDE the overlay lock: frames keep coming meanwhile.
        m->dll = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        CotwModInitFn init = m->dll ? (CotwModInitFn)GetProcAddress(m->dll, "cotwsdk_mod_init") : nullptr;
        if (!m->dll) status = "could not load the dll (error " + std::to_string(GetLastError()) + ")";
        else if (!init) status = "no cotwsdk_mod_init export";
        else {
            std::lock_guard<HxOverlayLockGuard> lk(g_overlay_lock_guard);  // init never overlaps a frame
            init_called = true;
            try {
                int r = init(&g_host, m);
                if (r != 0) status = "cotwsdk_mod_init returned " + std::to_string(r);
            } catch (...) {
                status = "cotwsdk_mod_init threw an exception";
            }
            if (!status.empty()) {
                // Undo what it registered while still holding the lock, so no frame can call into it after this.
                std::lock_guard<std::mutex> l(g_frame_mu);
                std::vector<FrameCb> keep;
                for (auto& f : g_frames) if (f.mod != m) keep.push_back(f);
                g_frames.swap(keep);
                g_input.drop_mod(m->index);
                hx_game_drop_owner(m);
            }
        }
        if (!status.empty()) {
            hx_update_block();
            // A dll whose init ran stays loaded: a hotkey callback copied a moment ago could still be running in it.
            if (m->dll && !init_called) { FreeLibrary(m->dll); m->dll = nullptr; }
            hx_log("COTWSDK: %s NOT loaded: %s", info.id.c_str(), status.c_str());
            add_row({info.id, info.version, info.author, "failed: " + status, false});
        } else {
            hx_log("COTWSDK: %s loaded", info.id.c_str());
            add_row({info.id, info.version, info.author, "ok", true});
        }
    }
}

bool hx_mods_have_frame_callbacks() {
    std::lock_guard<std::mutex> l(g_frame_mu);
    return !g_frames.empty();
}

void hx_mods_frame() {
    std::vector<FrameCb> list;
    {
        std::lock_guard<std::mutex> l(g_frame_mu);
        list = g_frames;
    }
    for (auto& f : list) {
        ImGuiErrorRecoveryState st;
        ImGui::ErrorRecoveryStoreState(&st);
        try {
            f.fn(f.user);
        } catch (...) {
            hx_log("COTWSDK: [%s] frame callback threw an exception", f.mod->info.id.c_str());
        }
        ImGui::ErrorRecoveryTryToRecoverState(&st);  // a missing End()/Pop() stays inside that mod
    }
}

std::vector<std::string> hx_capturing_mods() {
    std::vector<std::string> out;
    std::lock_guard<std::mutex> l(g_rows_mu);
    for (int i : g_input.capturing()) {
        auto it = g_ids.find(i);
        out.push_back(it != g_ids.end() ? it->second : "?");
    }
    return out;
}

void hx_release_all_input() {
    g_input.clear_capture();
    hx_set_sdk_window(false);  // also runs hx_update_block
    hx_log("COTWSDK: input released for all mods (SDK window)");
}
