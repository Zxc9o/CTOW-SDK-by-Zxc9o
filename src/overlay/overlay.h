#pragma once
#include <windows.h>
#include <dxgi.h>
#include <atomic>
#include <string>

struct HxOverlayInfo {
    std::string version;    // loader version, e.g. "0.0.1"
    std::string proxy;      // "winmm.dll"
    std::string game_build; // "3413561" or "" (unknown)
};
void hx_overlay_set_info(const HxOverlayInfo& info);

// Called from the Present detour every frame (render thread), before the original Present.
void hx_overlay_frame(IDXGISwapChain* sc);
// Called from the ResizeBuffers detour before the original (no-op: views are per-frame).
void hx_overlay_before_resize();
extern std::atomic<bool> g_menu_open;
HWND hx_overlay_hwnd();  // the game window (null before the first frame)  // written on the window thread, read everywhere
