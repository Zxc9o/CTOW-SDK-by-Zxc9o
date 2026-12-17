// COTW SDK by Zxc9o - startup thread: log, game build, input hooks, DX11 overlay, then mods.
#include <windows.h>
#include <filesystem>
#include "core/build_id.h"
#include "core/log.h"
#include "overlay/dx11_hook.h"
#include "overlay/game_input.h"
#include "host/host.h"
#include "game/resolve.h"
#include "game/game_thread.h"
#include "overlay/overlay.h"
#include "proxy/proxy.h"

#include "version.h"
void hx_preload_runtime_dlls();
void hx_dinput_block_install();

static std::filesystem::path hx_game_dir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

struct FindWin { DWORD pid; HWND found; };
static BOOL CALLBACK enum_cb(HWND h, LPARAM lp) {
    auto* f = (FindWin*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    RECT r;
    if (pid == f->pid && IsWindowVisible(h) && GetClientRect(h, &r) && r.right > 200 && r.bottom > 200) {
        f->found = h;
        return FALSE;
    }
    return TRUE;
}

DWORD WINAPI hx_main_thread(void*) {
    std::filesystem::path dir = hx_game_dir();
    hx_log_open(dir);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    hx_log("COTWSDK: COTW SDK by Zxc9o, loader %s in %ls, proxy winmm.dll (real winmm %s, %d exports not in it)",
           COTWSDK_VERSION, exe, hx_proxy_loaded() ? "loaded" : "NOT LOADED", hx_proxy_missing_count());
    std::string build = hx_read_game_build(dir);
    hx_log("COTWSDK: game build %s", build.empty() ? "unknown" : build.c_str());
    hx_overlay_set_info({COTWSDK_VERSION, "winmm.dll", build});

    FindWin f{GetCurrentProcessId(), nullptr};
    for (int i = 0; i < 240 && !f.found; ++i) {
        EnumWindows(enum_cb, (LPARAM)&f);
        if (!f.found) Sleep(500);
    }
    if (!f.found) { hx_log("COTWSDK: no game window after 120 s - overlay off"); return 0; }
    hx_log("COTWSDK: game window %p found", (void*)f.found);
    Sleep(2000);
    hx_preload_runtime_dlls();
    hx_game_resolve();
    hx_game_input_install();
    hx_game_exit_watch_install();
    hx_dinput_block_install();
    hx_game_thread_install();
    if (!hx_dx11_hook_install()) { hx_log("COTWSDK: overlay off (hook failed) - mods not loaded"); return 0; }
    // Mods load once the overlay (ImGui) exists, so they can use it from their first frame.
    for (int i = 0; i < 1200 && !hx_overlay_ready(); ++i) Sleep(250);
    if (!hx_overlay_ready()) { hx_log("COTWSDK: overlay not ready after 5 min - mods not loaded"); return 0; }
    try {
        hx_load_mods(dir);
    } catch (...) {
        hx_log("COTWSDK: error while loading mods - the rest of the game keeps running");
    }
    return 0;
}
