#include "overlay/dx11_hook.h"
#include <windows.h>
#include <d3d11.h>
#include "MinHook.h"
#include "core/log.h"
#include "overlay/overlay.h"

typedef HRESULT(STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* ResizeFn)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN hx_d3d11_create_fn();

static PresentFn o_present = nullptr;
static ResizeFn o_resize = nullptr;

static HRESULT STDMETHODCALLTYPE hk_present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (!(flags & DXGI_PRESENT_TEST)) hx_overlay_frame(sc);  // test presents show nothing
    return o_present(sc, sync, flags);
}

static HRESULT STDMETHODCALLTYPE hk_resize(IDXGISwapChain* sc, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl) {
    hx_overlay_before_resize();
    HRESULT hr = o_resize(sc, n, w, h, f, fl);
    hx_log("COTWSDK: ResizeBuffers %ux%u -> 0x%08lx", w, h, (unsigned long)hr);
    return hr;
}

static bool starts_with_jump(void* p) {
    const unsigned char* b = (const unsigned char*)p;
    return b[0] == 0xE9 || (b[0] == 0xFF && b[1] == 0x25) || (b[0] == 0x48 && b[1] == 0xFF && b[2] == 0x25);
}

static bool hook(void* target, void* detour, void** orig, const char* name) {
    if (starts_with_jump(target)) hx_log("COTWSDK: %s already hooked by another overlay (chaining)", name);
    MH_STATUS s = MH_CreateHook(target, detour, orig);
    if (s == MH_OK) s = MH_EnableHook(target);
    hx_log("COTWSDK: hook %s at %p -> %s", name, target, s == MH_OK ? "ok" : MH_StatusToString(s));
    return s == MH_OK;
}

bool hx_dx11_hook_install() {
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) {
        hx_log("COTWSDK: MinHook init failed: %s", MH_StatusToString(s));
        return false;
    }

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"COTWSDK_dummy";
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                             wc.hInstance, nullptr);
    if (!w) { hx_log("COTWSDK: dummy window failed (%lu)", GetLastError()); return false; }

    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount = 1;
    d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferDesc.Width = 64;
    d.BufferDesc.Height = 64;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = w;
    d.SampleDesc.Count = 1;
    d.Windowed = TRUE;
    d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN create = hx_d3d11_create_fn();
    if (!create) {
        hx_log("COTWSDK: d3d11.dll not available - overlay off");
        DestroyWindow(w);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }
    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                               D3D11_SDK_VERSION, &d, &sc, &dev, &fl, &ctx);
    if (FAILED(hr))
        hr = create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, &d, &sc, &dev, &fl, &ctx);
    if (FAILED(hr)) {
        hx_log("COTWSDK: dummy swap chain failed 0x%08lx", (unsigned long)hr);
        DestroyWindow(w);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }
    void** vt = *(void***)sc;
    void* present = vt[8];
    void* resize = vt[13];
    sc->Release(); ctx->Release(); dev->Release();
    DestroyWindow(w);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    // ResizeBuffers first: Present is only hooked when resizes are also seen (back-buffer views must be released).
    bool ok = hook(resize, (void*)&hk_resize, (void**)&o_resize, "ResizeBuffers") &&
              hook(present, (void*)&hk_present, (void**)&o_present, "Present");
    if (ok) hx_log("COTWSDK: Present hooked");
    return ok;
}
