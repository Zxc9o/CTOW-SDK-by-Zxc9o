// While the menu is open the game reads an empty mouse and keyboard from DirectInput (it uses c_dfDIMouse2 and
// c_dfDIKeyboard). We hook the device methods inside System32's dinput8.dll, which every device object uses -
// also the ones the game gets through TheHunterSDK's dinput8.dll proxy. Gamepads/joysticks are left alone.
#include <windows.h>
#include <cstring>
#include "MinHook.h"
#include "core/log.h"
#include "overlay/dinput_filter.h"
#include "overlay/overlay.h"

HMODULE hx_load_sys(const wchar_t* name);  // d3d_runtime.cpp

// Local GUIDs: no link dependency on dinput8/dxguid (winmm.dll must not statically import anything optional).
static const GUID kIID_DI8A = {0xBF798030, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};
static const GUID kIID_DI8W = {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};
static const GUID kGUID_SysMouse = {0x6F1D2B60, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

typedef HRESULT(WINAPI* DI8CreateFn)(HINSTANCE, DWORD, REFIID, void**, IUnknown*);
typedef HRESULT(STDMETHODCALLTYPE* CreateDeviceFn)(void* self, REFGUID, void** dev, IUnknown*);
typedef HRESULT(STDMETHODCALLTYPE* GetStateFn)(void* self, DWORD cb, void* data);
typedef HRESULT(STDMETHODCALLTYPE* GetDataFn)(void* self, DWORD cbObj, void* rgdod, DWORD* inout, DWORD flags);
typedef HRESULT(STDMETHODCALLTYPE* GetCapsFn)(void* self, void* caps);

// vtable slots of IDirectInputDevice8: 3 GetCapabilities, 9 GetDeviceState, 10 GetDeviceData
static GetStateFn o_state[2] = {};
static GetDataFn o_data[2] = {};

struct DevCaps { DWORD dwSize, dwFlags, dwDevType, dwAxes, dwButtons, dwPOVs, dwFFSamplePeriod, dwFFMinTimeResolution,
                 dwFirmwareRevision, dwHardwareRevision, dwFFDriverVersion; };

static HxDiKind kind_of(void* dev) {
    DevCaps c{};
    c.dwSize = sizeof(c);
    auto caps = (GetCapsFn)((*(void***)dev)[3]);
    if (FAILED(caps(dev, &c))) return HX_DI_OTHER;
    BYTE t = (BYTE)(c.dwDevType & 0xFF);
    if (t == 0x12) return HX_DI_MOUSE;     // DI8DEVTYPE_MOUSE
    if (t == 0x13) return HX_DI_KEYBOARD;  // DI8DEVTYPE_KEYBOARD
    return HX_DI_OTHER;
}

template <int I>
static HRESULT STDMETHODCALLTYPE hk_state(void* self, DWORD cb, void* data) {
    HRESULT hr = o_state[I](self, cb, data);
    if (SUCCEEDED(hr) && data && g_menu_open.load() && hx_di_blank_state(cb)) std::memset(data, 0, cb);
    return hr;
}

template <int I>
static HRESULT STDMETHODCALLTYPE hk_data(void* self, DWORD cbObj, void* rgdod, DWORD* inout, DWORD flags) {
    HRESULT hr = o_data[I](self, cbObj, rgdod, inout, flags);
    if (FAILED(hr) || !rgdod || !inout || !*inout || !g_menu_open.load() || cbObj < 8) return hr;
    HxDiKind k = kind_of(self);
    if (k == HX_DI_OTHER) return hr;
    // Each DIDEVICEOBJECTDATA starts with dwOfs, dwData; keep only releases, in place, same stride.
    auto* base = (unsigned char*)rgdod;
    DWORD kept = 0;
    for (DWORD i = 0; i < *inout; ++i) {
        unsigned char* e = base + (size_t)i * cbObj;
        DWORD ofs, val;
        std::memcpy(&ofs, e, 4);
        std::memcpy(&val, e + 4, 4);
        if (!hx_di_keep_event(k, ofs, val)) continue;
        if (kept != i) std::memmove(base + (size_t)kept * cbObj, e, cbObj);
        ++kept;
    }
    *inout = kept;
    return hr;
}

static bool hook_one(void* target, void* detour, void** orig, const char* name) {
    MH_STATUS s = MH_CreateHook(target, detour, orig);
    if (s == MH_ERROR_ALREADY_CREATED) { hx_log("COTWSDK: %s shared with an earlier one (skip)", name); return true; }
    if (s == MH_OK) s = MH_EnableHook(target);
    hx_log("COTWSDK: hook %s at %p -> %s", name, target, s == MH_OK ? "ok" : MH_StatusToString(s));
    return s == MH_OK;
}

void hx_dinput_block_install() {
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { hx_log("COTWSDK: MinHook init failed"); return; }
    HMODULE di = hx_load_sys(L"dinput8.dll");
    auto create = di ? (DI8CreateFn)GetProcAddress(di, "DirectInput8Create") : nullptr;
    if (!create) { hx_log("COTWSDK: System32 dinput8 not available - game mouse not blocked"); return; }
    const GUID* iids[2] = {&kIID_DI8A, &kIID_DI8W};
    void* seen_state = nullptr;
    void* seen_data = nullptr;
    for (int i = 0; i < 2; ++i) {
        void* dinput = nullptr;
        HRESULT hr = create(GetModuleHandleW(nullptr), 0x0800, *iids[i], &dinput, nullptr);
        if (FAILED(hr) || !dinput) { hx_log("COTWSDK: DirectInput8Create(%c) failed 0x%08lx", i ? 'W' : 'A', (unsigned long)hr); continue; }
        void* dev = nullptr;
        auto createdev = (CreateDeviceFn)((*(void***)dinput)[3]);  // IDirectInput8::CreateDevice
        hr = createdev(dinput, kGUID_SysMouse, &dev, nullptr);
        if (SUCCEEDED(hr) && dev) {
            void** vt = *(void***)dev;
            void* st = vt[9];
            void* da = vt[10];
            if (i == 0) {
                hook_one(st, (void*)&hk_state<0>, (void**)&o_state[0], "DirectInput A GetDeviceState");
                hook_one(da, (void*)&hk_data<0>, (void**)&o_data[0], "DirectInput A GetDeviceData");
            } else {
                if (st != seen_state) hook_one(st, (void*)&hk_state<1>, (void**)&o_state[1], "DirectInput W GetDeviceState");
                if (da != seen_data) hook_one(da, (void*)&hk_data<1>, (void**)&o_data[1], "DirectInput W GetDeviceData");
            }
            seen_state = st;
            seen_data = da;
            ((IUnknown*)dev)->Release();
        } else {
            hx_log("COTWSDK: CreateDevice(SysMouse) failed 0x%08lx", (unsigned long)hr);
        }
        ((IUnknown*)dinput)->Release();
    }
}
