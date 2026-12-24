// Example COTW SDK mod for the camera and ballistics API (0.10.0): field of view and zoom, the gun in your hands with its
// ammo, scope and zero, and marks on the reticle where the bullet goes at 100-400 m.
// F6 drops a marker 50 m ahead of you; it should stay on that spot when you turn, walk or zoom in.
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include "cotwsdk.h"
#include "imgui.h"

static const CotwHost* H = nullptr;
static CotwMod* M = nullptr;
static std::atomic<int> g_imgui{-1};
static CotwVec3 g_mark{};
static std::atomic<bool> g_hasMark{false}, g_dropMark{false};
static double g_logAt = 0;

// Item names come from a game file, so they are looked up on a thread of our own.
static std::mutex g_nameMu;
static std::unordered_map<uint32_t, std::string> g_names;
static DWORD WINAPI name_thread(void* p) {
    uint32_t id = (uint32_t)(uintptr_t)p;
    char n[128] = "";
    H->equipment_name(id, n, sizeof n);
    std::lock_guard<std::mutex> l(g_nameMu);
    if (n[0]) g_names[id] = std::strncmp(n, "equipment_", 10) == 0 ? n + 10 : n;
    return 0;
}
static std::string name_of(uint32_t id) {
    if (!id) return "-";
    std::lock_guard<std::mutex> l(g_nameMu);
    auto r = g_names.insert({id, ""});
    if (r.second) {
        char t[16];
        std::snprintf(t, sizeof t, "0x%08X", id);
        r.first->second = t;
        if (HANDLE h = CreateThread(nullptr, 0, name_thread, (void*)(uintptr_t)id, 0, nullptr)) CloseHandle(h);
    }
    return r.first->second;
}

// Self test: the game has its own shot prediction for the HUD (build 3413561). Its answer must lie on our path.
typedef void* (*PredictFn)(void* scratch, CotwVec3* out, void* character);
static PredictFn g_predict = nullptr;
static void compare_with_game(void*) {
    CotwWeapon w{};
    void* ch = H->game_global("player_character");
    if (!g_predict || !ch || H->weapon_get(&w) != COTW_OK || !w.ammo_id || w.fire_pos.y == 0) return;
    alignas(16) static unsigned char scratch[0x400];
    static CotwShotPoint path[600];
    CotwVec3 g{};
    int n = 0;
    g_predict(scratch, &g, ch);
    if (H->shot_path(&w, nullptr, nullptr, path, 600, &n) != COTW_OK || n < 2) { H->log(M, "aimtest: no path"); return; }
    float best = 1e9f, at = 0;
    for (int i = 0; i + 1 < n; ++i) {
        CotwVec3 a = path[i].pos, b = path[i + 1].pos, d{b.x - a.x, b.y - a.y, b.z - a.z}, q{g.x - a.x, g.y - a.y, g.z - a.z};
        float k = (q.x * d.x + q.y * d.y + q.z * d.z) / (d.x * d.x + d.y * d.y + d.z * d.z);
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        float x = q.x - d.x * k, y = q.y - d.y * k, z = q.z - d.z * k, e = std::sqrt(x * x + y * y + z * z);
        if (e < best) { best = e; at = path[i].distance + (path[i + 1].distance - path[i].distance) * k; }
    }
    char t[200];
    std::snprintf(t, sizeof t, "aimtest: SDK vs the game's own prediction: %.1f cm apart at %.0f m (game %.2f %.2f %.2f)", best * 100, at, g.x, g.y, g.z);
    H->log(M, t);
}

static void on_f6(void*) { g_dropMark = true; }

static void on_frame(void*) {
    if (g_imgui < 0) {
        g_imgui = COTWSDK_IMGUI_CHECK(H, M);
        if (g_imgui == 1) {
            void *a, *f, *u;
            H->imgui_allocators(&a, &f, &u);
            ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)a, (ImGuiMemFreeFunc)f, u);
        }
    }
    if (g_imgui != 1) return;
    CotwCameraView v{};
    if (H->size < sizeof(CotwHost) || H->camera_get_view(&v) != COTW_OK) return;
    ImGui::SetCurrentContext((ImGuiContext*)H->imgui_context());
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float deg = 57.29578f;
    float ty = 8;
    auto line = [&](const char* text) {
        dl->AddRectFilled(ImVec2(8, ty), ImVec2(16 + ImGui::CalcTextSize(text).x, ty + 20), IM_COL32(0, 0, 0, 170));
        dl->AddText(ImVec2(12, ty + 3), IM_COL32(255, 200, 80, 255), text);
        ty += 20;
    };
    CotwWeapon w{};
    bool gun = H->weapon_get(&w) == COTW_OK && w.weapon_id;
    char t[400];
    std::snprintf(t, sizeof t, "aimtest  vfov %.2f deg  hfov %.2f deg  zoom %.2fx  window %ux%u  (F6 = marker 50 m ahead)",
                  v.vfov * deg, v.hfov * deg, w.zoom, v.screen_w, v.screen_h);
    line(t);
    if (gun) {
        std::string wn = name_of(w.weapon_id), an = name_of(w.ammo_id), sn = name_of(w.scope_id);
        std::snprintf(t, sizeof t, "weapon %s   ammo %s   scope %s", wn.c_str(), an.c_str(), sn.c_str());
        line(t);
        std::snprintf(t, sizeof t, "scope zoom steps: %g  %g  %g  %g  %g", w.zoom_levels[0], w.zoom_levels[1], w.zoom_levels[2],
                      w.zoom_levels[3], w.zoom_levels[4]);
        line(t);
        std::snprintf(t, sizeof t, "zero %.0f m (%d of %d)   %.0f m/s   %.0f J   %.2f g   %s", w.zero_distance, w.zero_index + 1,
                      w.zero_count, w.muzzle_speed, w.energy, w.mass * 1000,
                      w.aiming == 2 ? "aiming through the scope" : w.aiming ? "aiming" : "not aiming");
        line(t);
        std::string drops = "drop";
        for (float d : {50.f, 100.f, 150.f, 200.f, 300.f, 400.f}) {
            CotwVec3 from{0, 0, 0}, level{0, 0, 1};
            CotwShotPoint p{};
            if (H->shot_at(&w, &from, &level, d, &p) != COTW_OK) continue;
            std::snprintf(t, sizeof t, "   %.0f m: %.0f cm", d, p.drop * 100);
            drops += t;
            float sx, sy;
            if (w.aiming && d >= 100 && H->shot_to_screen(&w, d, &sx, &sy) == COTW_OK) {
                dl->AddLine(ImVec2(sx - 14, sy), ImVec2(sx + 14, sy), IM_COL32(255, 230, 60, 255), 1.5f);
                std::snprintf(t, sizeof t, "%.0f", d);
                dl->AddText(ImVec2(sx + 18, sy - 7), IM_COL32(255, 230, 60, 255), t);
            }
        }
        line(drops.c_str());
    }
    // 100 m straight ahead must land in the middle of the window
    CotwVec3 ahead{v.pos.x + v.forward.x * 100, v.pos.y + v.forward.y * 100, v.pos.z + v.forward.z * 100};
    float cx = -1, cy = -1, x, y;
    if (H->world_to_screen(&ahead, &cx, &cy) == COTW_OK) {
        dl->AddLine(ImVec2(cx - 9, cy), ImVec2(cx + 9, cy), IM_COL32(80, 255, 80, 255), 1.5f);
        dl->AddLine(ImVec2(cx, cy - 9), ImVec2(cx, cy + 9), IM_COL32(80, 255, 80, 255), 1.5f);
    }
    if (g_dropMark.exchange(false)) {
        g_mark = {v.pos.x + v.forward.x * 50, v.pos.y + v.forward.y * 50, v.pos.z + v.forward.z * 50};
        g_hasMark = true;
        H->log(M, "aimtest: marker dropped");
    }
    if (g_hasMark && H->world_to_screen(&g_mark, &x, &y) == COTW_OK) {
        dl->AddCircle(ImVec2(x, y), 10, IM_COL32(255, 80, 60, 255), 24, 2.f);
        float dx = g_mark.x - v.pos.x, dy = g_mark.y - v.pos.y, dz = g_mark.z - v.pos.z;
        std::snprintf(t, sizeof t, "%.0f m", std::sqrt(dx * dx + dy * dy + dz * dz));
        dl->AddText(ImVec2(x + 13, y - 7), IM_COL32(255, 80, 60, 255), t);
    }
    double now = ImGui::GetTime();
    if (now - g_logAt > 2.0) {
        g_logAt = now;
        std::snprintf(t, sizeof t, "aimtest: vfov %.3f deg, zoom %.2fx, cross at %.1f,%.1f of %ux%u", v.vfov * deg, w.zoom, cx,
                      cy, v.screen_w, v.screen_h);
        if (gun) {
            H->log(M, t);
            std::snprintf(t, sizeof t, "aimtest: %s | %s | %s | aiming %d, zero %.0f m %d/%d (%.3f, %.3f deg), %.1f m/s, %.0f J, drag %.3f, "
                          "gravity %.2f, air %.2f, range %.0f, zoom steps %g %g %g %g %g",
                          name_of(w.weapon_id).c_str(), name_of(w.ammo_id).c_str(), name_of(w.scope_id).c_str(), w.aiming, w.zero_distance,
                          w.zero_index + 1, w.zero_count, w.zero_pitch, w.zero_yaw, w.muzzle_speed, w.energy, w.drag, w.gravity,
                          w.air_density, w.max_range, w.zoom_levels[0], w.zoom_levels[1], w.zoom_levels[2], w.zoom_levels[3], w.zoom_levels[4]);
            H->log(M, t);
            std::snprintf(t, sizeof t, "aimtest: camera %.2f %.2f %.2f looks %.3f %.3f %.3f, gun at %.2f %.2f %.2f aims at %.2f %.2f %.2f",
                          v.pos.x, v.pos.y, v.pos.z, v.forward.x, v.forward.y, v.forward.z, w.fire_pos.x, w.fire_pos.y, w.fire_pos.z,
                          w.aim_point.x, w.aim_point.y, w.aim_point.z);
            H->game_thread_post(M, compare_with_game, nullptr);
        }
        H->log(M, t);
    }
}

COTWSDK_EXPORT int cotwsdk_mod_init(const CotwHost* host, CotwMod* mod) {
    if (!host || host->api_version < 1) return 1;
    H = host;
    M = mod;
    if (host->size < sizeof(CotwHost)) { H->log(M, "aimtest needs COTW SDK 0.10.0 or newer"); return 3; }
    if (std::strcmp(H->game_build, "3413561") == 0)
        g_predict = (PredictFn)H->pattern_scan("48 8B C4 55 57 41 54 41 56 41 57 48 8D A8 A8 FE FF FF 48 81 EC 30 02 00 00");
    H->on_frame(M, on_frame, nullptr);
    if (H->add_hotkey(M, VK_F6, on_f6, nullptr) != 0) return 2;
    H->log(M, "aimtest loaded - F6 drops a marker");
    return 0;
}
