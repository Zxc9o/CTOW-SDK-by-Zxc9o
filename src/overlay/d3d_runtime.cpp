// Runtime-loaded system DLLs for the overlay. winmm.dll must only statically import DLLs that can never fail to load:
// if a static import fails, winmm.dll fails and the game won't start. So d3dcompiler_47 and dwmapi are loaded on
// first use instead (always on the worker/render thread, never in DllMain).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwmapi.h>

HMODULE hx_load_sys(const wchar_t* name) {
    wchar_t p[MAX_PATH];
    UINT n = GetSystemDirectoryW(p, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 32) return nullptr;
    lstrcatW(p, L"\\");
    lstrcatW(p, name);
    return LoadLibraryW(p);
}

// imgui_impl_dx11 calls D3DCompile (declared without dllimport): this definition replaces the import.
extern "C" HRESULT WINAPI D3DCompile(const void* data, SIZE_T size, const char* file, const D3D_SHADER_MACRO* defs,
                                     ID3DInclude* inc, const char* entry, const char* target, UINT f1, UINT f2,
                                     ID3DBlob** code, ID3DBlob** errors) {
    static pD3DCompile real = nullptr;
    if (!real) {
        HMODULE m = hx_load_sys(L"d3dcompiler_47.dll");
        if (m) real = (pD3DCompile)GetProcAddress(m, "D3DCompile");
    }
    if (!real) return E_NOTIMPL;  // shader build fails in init() -> overlay off, game unaffected
    return real(data, size, file, defs, inc, entry, target, f1, f2, code, errors);
}

// imgui_impl_win32's alpha-compositing helper (unused by us) references dwmapi through __imp_ pointers.
static FARPROC dwm(const char* fn) {
    static HMODULE m = hx_load_sys(L"dwmapi.dll");
    return m ? GetProcAddress(m, fn) : nullptr;
}
static HRESULT WINAPI s_DwmIsCompositionEnabled(BOOL* e) {
    auto f = (HRESULT(WINAPI*)(BOOL*))dwm("DwmIsCompositionEnabled");
    return f ? f(e) : E_NOTIMPL;
}
static HRESULT WINAPI s_DwmGetColorizationColor(DWORD* c, BOOL* o) {
    auto f = (HRESULT(WINAPI*)(DWORD*, BOOL*))dwm("DwmGetColorizationColor");
    return f ? f(c, o) : E_NOTIMPL;
}
static HRESULT WINAPI s_DwmEnableBlurBehindWindow(HWND h, const DWM_BLURBEHIND* b) {
    auto f = (HRESULT(WINAPI*)(HWND, const DWM_BLURBEHIND*))dwm("DwmEnableBlurBehindWindow");
    return f ? f(h, b) : E_NOTIMPL;
}
extern "C" {
void* __imp_DwmIsCompositionEnabled = (void*)&s_DwmIsCompositionEnabled;
void* __imp_DwmGetColorizationColor = (void*)&s_DwmGetColorizationColor;
void* __imp_DwmEnableBlurBehindWindow = (void*)&s_DwmEnableBlurBehindWindow;
}

// For the dummy swap chain in dx11_hook.cpp. d3d11.dll is already loaded by the game; LoadLibrary just adds a ref.
PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN hx_d3d11_create_fn() {
    HMODULE m = hx_load_sys(L"d3d11.dll");
    return m ? (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(m, "D3D11CreateDeviceAndSwapChain") : nullptr;
}

// Load the DLLs the overlay needs up front (worker thread, no locks held), so nothing is loaded under the overlay
// lock later. Each is optional: if one is missing that part just stays off.
void hx_preload_runtime_dlls() {
    hx_load_sys(L"d3dcompiler_47.dll");
    hx_load_sys(L"dwmapi.dll");
    if (!hx_load_sys(L"xinput1_4.dll")) hx_load_sys(L"xinput9_1_0.dll");
}
