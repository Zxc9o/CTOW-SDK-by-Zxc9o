// COTW SDK by Zxc9o - winmm.dll proxy.
// Every winmm export jumps through hx_real_ptrs[i] (stubs in winmm_stubs.S, generated).
// hx_proxy_init() loads the REAL winmm.dll from the system folder and fills the table.
// A function the system DLL doesn't have points at hx_missing_stub (returns 0, ERROR_PROC_NOT_FOUND),
// so the game never jumps to null.
#include <windows.h>
#include "proxy.h"

static const char* const kNames[] = {
#include "winmm_names.inc"
};
static const size_t kCount = sizeof(kNames) / sizeof(kNames[0]);

extern "C" __attribute__((used)) unsigned long long hx_missing_stub() {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return 0;
}

// Statically filled with hx_missing_stub so no slot is ever null, even before DllMain runs.
#define HX_MISSING ((void*)&hx_missing_stub)
extern "C" {
void* hx_real_ptrs[] = {
#include "winmm_init.inc"
};
}
#undef HX_MISSING
static_assert(sizeof(hx_real_ptrs) / sizeof(hx_real_ptrs[0]) == sizeof(kNames) / sizeof(kNames[0]), "table size");

static HMODULE g_real = nullptr;
static int g_missing = 0;

bool hx_proxy_init() {
    for (size_t i = 0; i < kCount; ++i) hx_real_ptrs[i] = (void*)&hx_missing_stub;
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 12) return false;
    lstrcatW(path, L"\\winmm.dll");
    g_real = LoadLibraryW(path);
    if (!g_real) return false;
    g_missing = 0;
    for (size_t i = 0; i < kCount; ++i) {
        FARPROC p = GetProcAddress(g_real, kNames[i]);
        if (p) hx_real_ptrs[i] = (void*)p;
        else ++g_missing;
    }
    return true;
}

int hx_proxy_missing_count() { return g_missing; }
bool hx_proxy_loaded() { return g_real != nullptr; }
