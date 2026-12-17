// Example COTW SDK mod: F8 opens a small window with a button that shows a toast.
// Build: examples/build_examples.sh (mingw-w64) or examples/CMakeLists.txt (Visual Studio)
#include <windows.h>
#include <atomic>
#include "cotwsdk.h"
#include "imgui.h"

static const CotwHost* H = nullptr;
static CotwMod* M = nullptr;
static std::atomic<bool> g_open{false};
static std::atomic<int> g_imgui{-1};  // -1 not checked yet, 0 no, 1 yes
static int g_clicks = 0;

// Window thread: just flip the flag and ask the SDK for the mouse (or give it back).
static void on_f8(void*) {
    if (g_imgui != 1) return;  // no window to show (ImGui not usable yet / mismatch): don't take the mouse
    bool open = !g_open.load();
    g_open.store(open);
    H->capture_input(M, open ? 1 : 0);
}

// Render thread, inside the SDK's ImGui frame.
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
    ImGui::SetNextWindowPos(ImVec2(120, 160), ImGuiCond_FirstUseEver);
    bool open = true;
    if (ImGui::Begin("Hello from a COTW SDK mod", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("COTW SDK %s, game build %s", H->sdk_version, H->game_build);
        if (ImGui::Button("Toast")) {
            ++g_clicks;
            H->toast(M, g_clicks == 1 ? "Hello! The toast works." : "Hello again!", 3.0f);
        }
        ImGui::TextDisabled("F8 or the X to close");
    }
    ImGui::End();
    if (!open) {  // closed with the X
        g_open.store(false);
        H->capture_input(M, 0);
    }
}

COTWSDK_EXPORT int cotwsdk_mod_init(const CotwHost* host, CotwMod* mod) {
    if (!host || host->api_version < 1) return 1;
    H = host;
    M = mod;
    H->on_frame(M, on_frame, nullptr);
    if (H->add_hotkey(M, VK_F8, on_f8, nullptr) != 0) return 2;
    H->log(M, "hello loaded - press F8");
    return 0;
}
