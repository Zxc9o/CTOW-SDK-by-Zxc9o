#include <cstddef>
#include <cstring>
#include <string>
#include <algorithm>
#include <vector>
// COTW SDK API test mod: F6 opens a window that shows the game state and has a button for every game function.
// Every call logs "[apitest] <function> -> <result>" to cotwsdk.log.
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include "cotwsdk.h"
#include "imgui.h"

static const CotwHost* H = nullptr;
static CotwMod* M = nullptr;
static std::atomic<bool> g_open{false};
static std::atomic<int> g_imgui{-1};
static bool g_ammo = false, g_breath = false;
#include <thread>
static std::mutex g_data_mu;
static char g_data_txt[200] = "not run yet";
static std::atomic<bool> g_data_busy{false};
static std::atomic<int> g_loads{0};
static bool g_god = false, g_fly = false, g_nofall = false, g_norecoil = false, g_nosway = false;
static std::mutex g_ray_mu;  // written on the game thread, read on the render thread
static char g_raycast[96] = "not run yet";

static const char* rs(int r) {
    switch (r) {
        case COTW_OK: return "ok";
        case COTW_QUEUED: return "queued";
        case COTW_ERR_ARGS: return "bad args";
        case COTW_ERR_UNAVAILABLE: return "UNAVAILABLE";
        case COTW_ERR_NOT_IN_RESERVE: return "not in reserve";
        case COTW_ERR_THREAD: return "wrong thread";
    }
    return "?";
}
static int logr(const char* what, int r) {
    char b[160];
    snprintf(b, sizeof b, "%s -> %s (%d)", what, rs(r), r);
    H->log(M, b);
    if (r < 0) H->toast(M, b, 3.0f);
    return r;
}


// ---- animals: refreshed once a second while the window is open (render thread) ----
struct Near { CotwAnimal a; float d; };
static std::vector<Near> g_near;
static int g_animal_total = 0, g_animal_spawned = 0, g_animal_r = 0;
static double g_animal_ms = 0, g_animal_at = -10;
static CotwVec3 g_me{};
static int count_animal(const CotwAnimal* a, void*) {
    ++g_animal_total;
    if (a->character) ++g_animal_spawned;
    float dx = a->pos.x - g_me.x, dz = a->pos.z - g_me.z;
    g_near.push_back({*a, std::sqrt(dx * dx + dz * dz)});
    return 1;
}
static void refresh_animals() {
    double now = ImGui::GetTime();
    if (now - g_animal_at < 1.0) return;
    g_animal_at = now;
    g_near.clear();
    g_animal_total = g_animal_spawned = 0;
    H->player_get_pos(&g_me);
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    g_animal_r = H->animals_enum(count_animal, nullptr);
    QueryPerformanceCounter(&b);
    g_animal_ms = (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
    std::sort(g_near.begin(), g_near.end(), [](const Near& x, const Near& y) { return x.d < y.d; });
    if (g_near.size() > 5) g_near.resize(5);
    static int logged = 0;
    if (logged++ < 3) {
        char t[160];
        snprintf(t, sizeof t, "animals_enum -> %s: %d animals (%d spawned) in %.2f ms", rs(g_animal_r), g_animal_total,
                 g_animal_spawned, g_animal_ms);
        H->log(M, t);
    }
}
static void on_loaded(void*) {
    int n = ++g_loads;
    char t[96];
    snprintf(t, sizeof t, "on_reserve_loaded fired (%d)", n);
    H->log(M, t);
    H->toast(M, t, 3.0f);
}

// ---- game data: read on a worker thread (data_read reads from disk) ----
static void set_data(const char* t) {
    std::lock_guard<std::mutex> l(g_data_mu);
    snprintf(g_data_txt, sizeof g_data_txt, "%s", t);
    H->log(M, t);
}
static void data_243() {
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    const char* p = "editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_243_pt_01.ee::"
                    "editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_243_pt_01.ammotunec";
    uint32_t n = 0;
    char t[200];
    if (H->data_read(p, nullptr, 0, &n) != COTW_ERR_ARGS || !n) { set_data(".243 PT: not found"); g_data_busy = false; return; }
    std::vector<unsigned char> buf(n);
    if (H->data_read(p, buf.data(), n, &n) != COTW_OK) { set_data(".243 PT: read failed"); g_data_busy = false; return; }
    uint32_t c = 0;
    H->adf_count(buf.data(), n, "ammunition_class", &c);
    std::string cls;
    for (uint32_t i = 0; i < c; ++i) {
        char q[64];
        double v = 0;
        snprintf(q, sizeof q, "ammunition_class[%u].level", i);
        if (H->adf_number(buf.data(), n, q, &v) == COTW_OK) cls += (cls.empty() ? "" : ",") + std::to_string((int)v);
    }
    QueryPerformanceCounter(&b);
    snprintf(t, sizeof t, ".243 PT classes: %s (%u bytes, %.1f ms)", cls.c_str(), n, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
    set_data(t);
    g_data_busy = false;
}
static void data_equipment() {
    uint32_t n = 0;
    H->data_read("settings/hp_settings/equipment_data.bin", nullptr, 0, &n);
    std::vector<unsigned char> buf(n);
    char t[200];
    if (!n || H->data_read("settings/hp_settings/equipment_data.bin", buf.data(), n, &n) != COTW_OK) {
        set_data("equipment_data.bin: not found");
    } else {
        std::string s(buf.begin(), buf.end());
        int ids = 0;
        std::vector<std::string> seen;
        for (size_t k = s.find("equipment_ammo_"); k != std::string::npos; k = s.find("equipment_ammo_", k + 1)) {
            size_t e = k;
            while (e < s.size() && (isalnum((unsigned char)s[e]) || s[e] == '_')) ++e;
            std::string id = s.substr(k, e - k);
            if (std::find(seen.begin(), seen.end(), id) == seen.end()) { seen.push_back(id); ++ids; }
        }
        snprintf(t, sizeof t, "equipment_data.bin: %u bytes, %d different equipment_ammo_ ids", n, ids);
        set_data(t);
    }
    g_data_busy = false;
}

// ---- fur of the 6 nearest animals (animal_fur) ----
static std::vector<CotwAnimal> g_fur_near;
static int fur_collect(const CotwAnimal* a, void*) { if (a->character) g_fur_near.push_back(*a); return 1; }
static void fur_nearest() {
    try {
        g_fur_near.clear();
        H->animals_enum(fur_collect, nullptr);
        CotwVec3 me{};
        H->player_get_pos(&me);
        auto d2 = [&](const CotwAnimal& a) { return (a.pos.x - me.x) * (a.pos.x - me.x) + (a.pos.z - me.z) * (a.pos.z - me.z); };
        std::sort(g_fur_near.begin(), g_fur_near.end(), [&](const CotwAnimal& a, const CotwAnimal& b) { return d2(a) < d2(b); });
        if (g_fur_near.size() > 6) g_fur_near.resize(6);
        char t[300];
        for (auto& a : g_fur_near) {
            char fn[64] = "", fk[96] = "";
            int rr = -1;
            int r = H->animal_fur(a.record, fn, sizeof fn, fk, sizeof fk, &rr);
            snprintf(t, sizeof t, "animal_fur %s id %u -> %s: \"%s\" (%s, rarity %d)", a.species, a.id, rs(r), fn, fk, rr);
            H->log(M, t);
        }
        snprintf(t, sizeof t, "fur of %zu nearest animals logged", g_fur_near.size());
        set_data(t);
    } catch (...) { set_data("fur check failed (out of memory?)"); }
    g_data_busy = false;
}

static void on_f6(void*) {
    if (g_imgui != 1) return;
    bool open = !g_open.load();
    g_open.store(open);
    H->capture_input(M, open ? 1 : 0);
}

// raycast must run on the game thread
static void job_raycast(void*) {
    char t[96];
    CotwVec3 p;
    if (H->player_get_pos(&p) != COTW_OK) {
        snprintf(t, sizeof t, "no player");
    } else {
        CotwVec3 from{p.x, p.y + 50.0f, p.z}, to{p.x, p.y - 200.0f, p.z}, hit{};
        int did = 0;
        int r = H->world_raycast(&from, &to, &hit, &did);
        if (r == COTW_OK && did) snprintf(t, sizeof t, "hit ground at y %.2f (you: %.2f)", hit.y, p.y);
        else snprintf(t, sizeof t, "%s, hit %d", rs(r), did);
    }
    {
        std::lock_guard<std::mutex> l(g_ray_mu);
        snprintf(g_raycast, sizeof g_raycast, "%s", t);
    }
    char b[140];
    snprintf(b, sizeof b, "world_raycast down: %s", t);
    H->log(M, b);
}

static const char* session_name(CotwSession s) {
    return s == COTW_SESSION_SOLO ? "solo" : s == COTW_SESSION_HOST ? "host" : s == COTW_SESSION_CLIENT ? "client" : "unknown";
}

static void on_frame(void*) {
    if (g_imgui < 0) {
        g_imgui = COTWSDK_IMGUI_CHECK(H, M);
        if (g_imgui == 1) {
            void *a, *f, *u;
            H->imgui_allocators(&a, &f, &u);
            ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)a, (ImGuiMemFreeFunc)f, u);
        }
    }
    if (g_imgui != 1 || !g_open.load()) return;
    ImGui::SetCurrentContext((ImGuiContext*)H->imgui_context());
    ImGui::SetNextWindowPos(ImVec2(700, 80), ImGuiCond_FirstUseEver);
    bool open = true;
    if (ImGui::Begin("COTW SDK API test (F6)", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        CotwVec3 p{}, c{}, wp{};
        float t = -1, sp = -1;
        int has = 0;
        int rp = H->player_get_pos(&p), rc = H->camera_get(&c, nullptr);
        int rt = H->world_get_time(&t), rsp = H->world_get_time_speed(&sp), rw = H->world_get_waypoint(&wp, &has);
        ImGui::Text("Session: %s   In reserve: %s", session_name(H->session_kind()), H->in_reserve() ? "yes" : "no");
        ImGui::Text("Player:  %s  %.1f %.1f %.1f", rs(rp), p.x, p.y, p.z);
        ImGui::Text("Camera:  %s  %.1f %.1f %.1f", rs(rc), c.x, c.y, c.z);
        ImGui::Text("Time:    %s  %.2f h, speed %.2f", rs(rt), t, sp);
        ImGui::Text("Waypoint:%s  %s %.1f %.1f %.1f", rs(rw), has ? "set" : "none", wp.x, wp.y, wp.z);
        {
            std::lock_guard<std::mutex> l(g_ray_mu);
            ImGui::Text("Raycast: %s", g_raycast);
        }
        ImGui::Separator();
        bool have_pos = rp == COTW_OK;
        if (ImGui::Button("Teleport 50 m north") && have_pos) { CotwVec3 n{p.x, p.y + 1.0f, p.z + 50.0f}; logr("player_teleport +50 m", H->player_teleport(&n)); }
        ImGui::SameLine();
        if (ImGui::Button("Teleport to waypoint (ground)")) {
            if (has) logr("player_teleport_ground waypoint", H->player_teleport_ground(wp.x, wp.z));
            else H->toast(M, "Set a waypoint first", 2.0f);
        }
        if (ImGui::Button("Waypoint 100 m ahead") && have_pos) {
            float vp[16];
            float fx = 0, fz = 1;
            if (H->camera_get(nullptr, vp) == COTW_OK) {  // just a direction hint; north if unknown
                float l = std::sqrt(vp[2] * vp[2] + vp[10] * vp[10]);
                if (l > 1e-4f) { fx = -vp[2] / l; fz = -vp[10] / l; }
            }
            logr("world_set_waypoint", H->world_set_waypoint(p.x + fx * 100.0f, p.z + fz * 100.0f));
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear waypoint")) logr("world_clear_waypoint", H->world_clear_waypoint());
        if (ImGui::Button("Raycast down")) logr("game_thread_post raycast", H->game_thread_post(M, job_raycast, nullptr));
        ImGui::SameLine();
        if (ImGui::Button("Reveal map")) logr("world_reveal_map", H->world_reveal_map());
        ImGui::Separator();
        if (ImGui::Checkbox("God mode", &g_god)) logr("player_set_god_mode", H->player_set_god_mode(g_god));
        ImGui::SameLine();
        if (ImGui::Checkbox("Fly (noclip)", &g_fly)) logr("player_set_fly_mode", H->player_set_fly_mode(g_fly));
        if (ImGui::Checkbox("No fall damage", &g_nofall)) logr("player_set_no_fall_damage", H->player_set_no_fall_damage(g_nofall));
        ImGui::SameLine();
        if (ImGui::Checkbox("No recoil", &g_norecoil)) logr("player_set_no_recoil", H->player_set_no_recoil(g_norecoil));
        ImGui::SameLine();
        if (ImGui::Checkbox("No sway", &g_nosway)) logr("player_set_no_sway", H->player_set_no_sway(g_nosway));
        if (ImGui::Button("Heal")) logr("player_heal", H->player_heal());
        ImGui::SameLine();
        if (ImGui::Button("+1000 money")) logr("player_add_money +1000", H->player_add_money(1000));
        ImGui::SameLine();
        if (ImGui::Button("-1000 money")) logr("player_add_money -1000", H->player_add_money(-1000));
        if (ImGui::Button("+1 skill point")) logr("player_add_skill_points", H->player_add_skill_points(1));
        ImGui::SameLine();
        if (ImGui::Button("+1 perk point")) logr("player_add_perk_points", H->player_add_perk_points(1));
        ImGui::SameLine();
        if (ImGui::Button("Reset skills")) logr("player_reset_skills", H->player_reset_skills());
        if (ImGui::Button("Time 12:00")) logr("world_set_time 12", H->world_set_time(12.0f));
        ImGui::SameLine();
        if (ImGui::Button("Time 22:00")) logr("world_set_time 22", H->world_set_time(22.0f));
        ImGui::SameLine();
        if (ImGui::Button("Freeze time")) logr("world_set_time_speed 0", H->world_set_time_speed(0.0f));
        ImGui::SameLine();
        if (ImGui::Button("Normal time")) logr("world_set_time_speed 1", H->world_set_time_speed(1.0f));
        if (ImGui::Checkbox("Unlimited ammo", &g_ammo)) logr("player_set_unlimited_ammo", H->player_set_unlimited_ammo(g_ammo));
        ImGui::SameLine();
        if (ImGui::Checkbox("Infinite breath", &g_breath)) logr("player_set_infinite_breath", H->player_set_infinite_breath(g_breath));
        ImGui::Text("Screens: map %d, hud %d, dog_kennel %d   (reserve loads seen: %d)", H->ui_screen_open("map"),
                    H->ui_screen_open("hud"), H->ui_screen_open("dog_kennel"), g_loads.load());
        ImGui::Separator();
        refresh_animals();
        ImGui::Text("Animals: %d (%d spawned) - %s, %.2f ms", g_animal_total, g_animal_spawned, rs(g_animal_r), g_animal_ms);
        for (auto& n : g_near)
            ImGui::Text("  %4.0f m  %-22s %s  %5.1f kg  score %5.1f  hp %.0f/%.0f  id %u", n.d, n.a.species,
                        n.a.female ? "F" : "M", n.a.weight_kg, n.a.trophy_score, n.a.health, n.a.health_max, n.a.id);
        ImGui::Separator();
        CotwDog dogs[16];
        int nd = 0, dr = H->dog_list(dogs, 16, &nd);
        ImGui::Text("Dogs: %s, %d", rs(dr), nd);
        for (int i = 0; i < nd; ++i) {
            ImGui::Text("  dog %u \"%s\"%s  level %d/%d  xp %.0f  job %08x", dogs[i].id, dogs[i].name, dogs[i].active ? " (active)" : "",
                        dogs[i].level, dogs[i].max_level, dogs[i].xp, dogs[i].job);
            if (!dogs[i].active && H->size > offsetof(CotwHost, dog_bring_out)) {  // added in SDK 0.9.0
                ImGui::SameLine();
                ImGui::PushID((int)dogs[i].id);
                if (ImGui::SmallButton("Bring out")) logr("dog_bring_out", H->dog_bring_out(dogs[i].id));
                ImGui::PopID();
            }
        }
        {
            std::lock_guard<std::mutex> l(g_data_mu);
            ImGui::Text("Game data: %s", g_data_txt);
        }
        if (ImGui::Button("Read .243 classes") && !g_data_busy.exchange(true)) std::thread(data_243).detach();
        ImGui::SameLine();
        if (ImGui::Button("Read equipment list") && !g_data_busy.exchange(true)) std::thread(data_equipment).detach();
        ImGui::SameLine();
        if (ImGui::Button("Fur of 6 nearest animals") && !g_data_busy.exchange(true)) std::thread(fur_nearest).detach();
        ImGui::Separator();
        if (ImGui::Button("+1000 dog XP")) logr("dog_add_xp 1000", H->dog_add_xp(1000));
        ImGui::SameLine();
        if (ImGui::Button("Send dog home")) logr("dog_send_home", H->dog_send_home());
        ImGui::TextDisabled("F6 or the X to close");
    }
    ImGui::End();
    if (!open) {
        g_open.store(false);
        H->capture_input(M, 0);
    }
}

COTWSDK_EXPORT int cotwsdk_mod_init(const CotwHost* host, CotwMod* mod) {
    if (!host || host->api_version < 1 || host->size < sizeof(CotwHost)) return 1;
    H = host;
    M = mod;
    H->on_frame(M, on_frame, nullptr);
    if (H->add_hotkey(M, VK_F6, on_f6, nullptr) != 0) return 2;
    H->on_reserve_loaded(M, on_loaded, nullptr);
    char b[128];
    snprintf(b, sizeof b, "apitest loaded - press F6 (game base %llx, camera ok %d)",
             (unsigned long long)H->game_base(), H->game_ok("CameraObject"));
    H->log(M, b);
    return 0;
}
