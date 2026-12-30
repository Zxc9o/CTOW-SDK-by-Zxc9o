#include "overlay/overlay.h"
#include <windows.h>
#include <atomic>
#include <d3d11.h>
#include <mutex>
#include "overlay/lock.h"
#include "overlay/game_input.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "core/log.h"
#include "host/host.h"
#include "game/resolve.h"

// Threads: WndProc runs on the window thread, hx_overlay_frame on the render thread. Our ImGui copy is private to
// this DLL and has exactly one context, made current once and never switched; g_mu serialises every ImGui access.
// g_menu_open = "game input blocked" (SDK window open or a mod captures input); set only by hx_update_block().

std::atomic<bool> g_menu_open{false};
static std::atomic<bool> g_ready{false};

static HxOverlayInfo g_info;
static hx_overlay_mutex g_mu;
static bool g_init = false;
static int g_init_fails = 0;
static std::atomic<HWND> g_hwnd{nullptr};
static IDXGISwapChain* g_sc = nullptr;  // identity only (not AddRef'd)
static std::atomic<WNDPROC> g_orig_wndproc{nullptr};
static bool g_rtv_fail_logged = false;
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static ImGuiContext* g_imgui = nullptr;
static ImGuiIO* g_io = nullptr;  // g_imgui's IO (ImGuiContext is opaque outside imgui_internal.h)
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandlerEx(HWND, UINT, WPARAM, LPARAM, ImGuiIO&);
static bool g_shown_open = false;  // last state applied on the render thread

void hx_overlay_lock() { g_mu.lock(); }
void hx_overlay_unlock() { g_mu.unlock(); }
void* hx_overlay_imgui_context() { return g_imgui; }
bool hx_overlay_ready() { return g_ready.load(); }

void hx_overlay_set_info(const HxOverlayInfo& info) { g_info = info; }
HWND hx_overlay_hwnd() { return g_hwnd.load(); }

static LRESULT call_next(HWND h, UINT m, WPARAM w, LPARAM l) {
    WNDPROC n = g_orig_wndproc.load();
    return n ? CallWindowProcW(n, h, m, w, l) : DefWindowProcW(h, m, w, l);
}
static bool is_up_msg(UINT m) {
    return m == WM_KEYUP || m == WM_SYSKEYUP || m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP ||
           m == WM_XBUTTONUP;
}

static bool is_mouse_msg(UINT m) {
    return (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_MOUSEHOVER || m == WM_MOUSELEAVE ||
           m == WM_NCMOUSEMOVE;
}
static bool is_key_msg(UINT m) { return m >= WM_KEYFIRST && m <= WM_KEYLAST; }

static LRESULT CALLBACK hk_wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // Key down (not auto-repeat): F7 = SDK window, then every mod hotkey for this key. Callbacks run here on the window
    // thread WITHOUT the overlay lock. The key itself then goes on as usual (other menus, the game).
    // The game may end with TerminateProcess (no DLL detach): log when its window goes, so the log shows the exit.
    if (m == WM_CLOSE || m == WM_DESTROY) {
        // WM_CLOSE is only a request (the game may ask "really quit?"): a plain line. The window being destroyed is
        // the end; the game's own exit call (game_input.cpp) usually writes the closing line before that.
        if (m == WM_CLOSE) hx_log("COTWSDK: the game window was asked to close");
        else hx_log_closing("window destroyed", true);
    }
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && !(l & (1 << 30))) {
        if (w == VK_F7) {
            bool open = !hx_sdk_window_open();
            hx_log("COTWSDK: SDK window %s", open ? "open" : "closed");
            hx_set_sdk_window(open);
        }
        auto cbs = g_input.on_key((int)w);
        static std::atomic<bool> s_key_logged[256];
        if (!cbs.empty() && w < 256 && !s_key_logged[w].exchange(true))
            hx_log("COTWSDK: key 0x%02X pressed (%zu mod hotkey%s)", (unsigned)w, cbs.size(), cbs.size() == 1 ? "" : "s");
        for (auto& cb : cbs) cb.first(cb.second);
    }

    if (m == WM_ACTIVATE || m == WM_SETFOCUS || m == WM_KILLFOCUS) hx_game_input_focus();

    if (g_menu_open.load() && g_io) {
        {
            std::lock_guard<hx_overlay_mutex> lk(g_mu);  // recursive: the handler can re-enter us (capture changes)
            ImGui_ImplWin32_WndProcHandlerEx(h, m, w, l, *g_io);
        }
        // While input is blocked the menus own mouse and keyboard. Releases still reach the game, so nothing it saw
        // pressed before stays stuck (walking, aiming).
        if (is_up_msg(m)) return call_next(h, m, w, l);
        if (m == WM_INPUT) return DefWindowProcW(h, m, w, l);
        if (is_mouse_msg(m) || is_key_msg(m)) return 0;
    }
    return call_next(h, m, w, l);
}

// Called with g_mu held.
static bool init(IDXGISwapChain* sc) {
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev)) || !g_dev) {
        g_dev = nullptr;
        return false;
    }
    g_dev->GetImmediateContext(&g_ctx);
    DXGI_SWAP_CHAIN_DESC d{};
    sc->GetDesc(&d);

    g_imgui = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_imgui);
    ImGuiIO& io = ImGui::GetIO();
    g_io = &io;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    bool win_ok = ImGui_ImplWin32_Init(d.OutputWindow);
    bool dx_ok = win_ok && ImGui_ImplDX11_Init(g_dev, g_ctx);
    // Shaders are built here, not lazily: with -DNDEBUG a failed lazy build would crash in RenderDrawData.
    bool obj_ok = dx_ok && ImGui_ImplDX11_CreateDeviceObjects();
    if (!obj_ok) {
        hx_log("COTWSDK: ImGui backend init failed (win32 %d, dx11 %d, shaders %d) - overlay off", win_ok, dx_ok,
               obj_ok);
        if (dx_ok) ImGui_ImplDX11_Shutdown();
        if (win_ok) ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(g_imgui);
        g_imgui = nullptr;
        g_io = nullptr;
        g_ctx->Release(); g_ctx = nullptr;
        g_dev->Release(); g_dev = nullptr;
        return false;
    }
    g_hwnd.store(d.OutputWindow);
    g_sc = sc;
    // Next proc stored BEFORE we go live, so a message arriving in between still reaches the game.
    g_orig_wndproc.store((WNDPROC)GetWindowLongPtrW(d.OutputWindow, GWLP_WNDPROC));
    WNDPROC prev = (WNDPROC)SetWindowLongPtrW(d.OutputWindow, GWLP_WNDPROC, (LONG_PTR)&hk_wndproc);
    if (prev) g_orig_wndproc.store(prev);
    hx_log("COTWSDK: overlay ready (window %p, %ux%u, format %d, %u buffers)", (void*)d.OutputWindow, d.BufferDesc.Width,
           d.BufferDesc.Height, (int)d.BufferDesc.Format, d.BufferCount);
    return true;
}

void hx_overlay_before_resize() {
    // Nothing to release: the back-buffer view only lives inside one hx_overlay_frame call.
}

// Is this swap chain the game's? Same object as at init, or a new one for the same window and device
// (the game can recreate its swap chain on a fullscreen toggle).
static bool is_game_chain(IDXGISwapChain* sc) {
    if (sc == g_sc) return true;
    DXGI_SWAP_CHAIN_DESC d{};
    if (FAILED(sc->GetDesc(&d)) || d.OutputWindow != g_hwnd.load()) return false;
    ID3D11Device* dev = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&dev)) || !dev) return false;
    bool same = dev == g_dev;
    dev->Release();
    if (same) { g_sc = sc; hx_log("COTWSDK: game swap chain changed (%p)", (void*)sc); }
    return same;
}

static bool release_clicked = false;  // set inside the frame, acted on after it (no capture changes mid-frame)

static void draw_sdk_window() {
    ImGui::SetNextWindowPos(ImVec2(60, 60), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("COTW SDK by Zxc9o")) {
        ImGui::Text("COTW SDK %s  -  game build %s", g_info.version.c_str(),
                    g_info.game_build.empty() ? "unknown" : g_info.game_build.c_str());
        ImGui::Separator();
        auto rows = hx_mod_rows();
        if (rows.empty()) ImGui::TextDisabled("No mods in cotwsdk_mods");
        for (auto& r : rows) {
            ImGui::TextColored(r.ok ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s",
                               r.id.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s %s%s", r.version.c_str(), r.author.empty() ? "" : "by ", r.author.c_str());
            ImGui::TextWrapped("   %s", r.status.c_str());
        }
        ImGui::Separator();
        {
            auto chk = hx_game_check();
            int ok = 0;
            for (auto& c : chk) ok += c.second;
            bool other_build = !g_info.game_build.empty() && g_info.game_build != COTWSDK_TESTED_BUILD;
            char hdr[128];
            snprintf(hdr, sizeof(hdr), "Game check: %d/%d ok%s###gamecheck", ok, (int)chk.size(),
                     other_build ? "  (game updated since the SDK was tested)" : "");
            if (ImGui::CollapsingHeader(hdr)) {
                for (auto& c : chk)
                    ImGui::TextColored(c.second ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.5f, 0.4f, 1.0f),
                                       "%s %s", c.second ? "ok " : "off", c.first.c_str());
            }
        }
        ImGui::Separator();
        auto cap = hx_capturing_mods();
        if (!cap.empty()) {
            std::string who;
            for (auto& c : cap) who += (who.empty() ? "" : ", ") + c;
            ImGui::TextWrapped("Mouse and keyboard taken by: %s", who.c_str());
            if (ImGui::Button("Release input (give mouse and keyboard back to the game)")) release_clicked = true;
        }
        ImGui::TextDisabled("F7 to close");
    }
    ImGui::End();
}

static void draw_toasts(const std::vector<HxToast>& toasts) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    float y = vp->WorkPos.y + vp->WorkSize.y - 20.0f;
    int i = 0;
    for (auto it = toasts.rbegin(); it != toasts.rend(); ++it, ++i) {
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 20.0f, y), ImGuiCond_Always, ImVec2(1, 1));
        ImGui::SetNextWindowBgAlpha(0.85f);
        char name[32];
        snprintf(name, sizeof(name), "##cotwsdk_toast%d", i);
        ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                              ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin(name, nullptr, fl)) {
            ImGui::TextDisabled("%s", it->mod.c_str());
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextUnformatted(it->text.c_str());
            ImGui::PopTextWrapPos();
            y -= ImGui::GetWindowHeight() + 8.0f;
        }
        ImGui::End();
    }
}

void hx_overlay_frame(IDXGISwapChain* sc) {
    std::lock_guard<hx_overlay_mutex> lk(g_mu);
    if (!g_init) {
        if (g_init_fails >= 300) return;
        if (!init(sc)) {
            if (++g_init_fails == 300) hx_log("COTWSDK: no D3D11 swap chain after 300 frames - overlay off");
            return;
        }
        g_init = true;
        g_ready.store(true);
    }
    if (!is_game_chain(sc)) return;

    hx_game_input_focus();
    bool open = g_menu_open.load();
    if (open != g_shown_open) {
        g_shown_open = open;
        g_io->MouseDrawCursor = open;  // the game hides the system cursor; ImGui draws one
        // Forget input from the last time it was open (releases that happened while closed never reached ImGui).
        g_io->ClearEventsQueue();
        g_io->ClearInputKeys();
        g_io->ClearInputMouse();
    }
    double now = GetTickCount64() / 1000.0;
    std::vector<HxToast> toasts = g_toasts.visible(now);
    bool sdk_win = hx_sdk_window_open();
    if (!open && !sdk_win && toasts.empty() && !hx_mods_have_frame_callbacks()) return;

    ID3D11Texture2D* bb = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) || !bb) return;
    HRESULT hr = g_dev->CreateRenderTargetView(bb, nullptr, &rtv);
    bb->Release();
    if (FAILED(hr) || !rtv) {
        if (!g_rtv_fail_logged) {
            DXGI_SWAP_CHAIN_DESC d{};
            sc->GetDesc(&d);
            hx_log("COTWSDK: can't draw on back buffer (format %d, hr 0x%08lx)", (int)d.BufferDesc.Format,
                   (unsigned long)hr);
            g_rtv_fail_logged = true;
        }
        return;
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    hx_mods_frame();
    if (sdk_win) draw_sdk_window();
    draw_toasts(toasts);
    ImGui::Render();

    ID3D11RenderTargetView* old_rtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* old_dsv = nullptr;
    g_ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, old_rtv, &old_dsv);
    g_ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, old_rtv, old_dsv);
    for (auto* r : old_rtv) if (r) r->Release();
    if (old_dsv) old_dsv->Release();
    rtv->Release();  // never held across frames: a resize can't be blocked by us
    if (release_clicked) {
        release_clicked = false;
        hx_release_all_input();
    }
}
