// The game's own input calls, redirected in theHunterCotW_F.exe's import table only (like TheHunterSDK's
// overlay_input). ImGui, Windows and other mods keep the real functions. If TheHunterSDK already redirected an
// entry, we call whatever was there (its function), so both menus work in any install order.
#include "overlay/game_input.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "core/log.h"
#include "overlay/overlay.h"

HxCursorGate g_cursor_gate;

typedef BOOL(WINAPI* GetCursorPosFn)(LPPOINT);
typedef BOOL(WINAPI* SetCursorPosFn)(int, int);
typedef BOOL(WINAPI* ClipCursorFn)(const RECT*);
typedef SHORT(WINAPI* GetKeyStateFn)(int);
static GetCursorPosFn n_getcursorpos = nullptr;  // next in chain (TheHunterSDK's or the real one)
static SetCursorPosFn n_setcursorpos = nullptr;
static ClipCursorFn n_clipcursor = nullptr;
static GetKeyStateFn n_getkeystate = nullptr;
static SetCursorPosFn real_setcursorpos = nullptr;  // user32 itself (never swallowed by another menu)
static ClipCursorFn real_clipcursor = nullptr;

// While open the cursor stays inside the game window (a click on another monitor would minimise the game).
static void clip_to_game_window() {
    if (!real_clipcursor) return;
    HWND h = hx_overlay_hwnd();
    RECT r;
    if (!h || !GetClientRect(h, &r)) { real_clipcursor(nullptr); return; }
    POINT a{r.left, r.top}, b{r.right, r.bottom};
    ClientToScreen(h, &a);
    ClientToScreen(h, &b);
    RECT s{a.x, a.y, b.x, b.y};
    real_clipcursor(&s);
}

static bool game_in_front() {
    HWND h = hx_overlay_hwnd();
    return h && GetForegroundWindow() == GetAncestor(h, GA_ROOT);
}
static HxMouseLock g_lock;
static void apply_lock(bool menu, bool game_asked) {
    if (!real_clipcursor) return;
    switch (g_lock.update(menu, game_in_front(), game_asked)) {
        case HxMouseLock::LOCK: clip_to_game_window(); break;
        case HxMouseLock::RELEASE: real_clipcursor(nullptr); break;
        default: break;
    }
}
void hx_game_input_focus() { apply_lock(g_menu_open.load(), false); }

static BOOL WINAPI g_GetCursorPos(LPPOINT p) {
    HxPt f;
    if (p && g_cursor_gate.game_get(f)) { p->x = f.x; p->y = f.y; return TRUE; }
    return n_getcursorpos(p);
}
static BOOL WINAPI g_SetCursorPos(int x, int y) {
    if (g_cursor_gate.game_set(x, y)) return TRUE;
    return n_setcursorpos(x, y);
}
static BOOL WINAPI g_ClipCursor(const RECT* r) {
    if (g_menu_open.load()) { apply_lock(true, true); return TRUE; }
    return n_clipcursor(r);
}
// The game can poll keys/buttons: while open it sees nothing held (F10 stays visible so menus can close).
static SHORT WINAPI g_GetKeyState(int vk) {
    if (g_menu_open.load() && vk != VK_F10) return 0;
    return n_getkeystate(vk);
}

// The game's own exit calls (quitting from its menu ends the process without closing the window): write the
// "game closing" line first, while the other threads are still running, then go on to the real function.
typedef VOID(WINAPI* ExitProcessFn)(UINT);
typedef BOOL(WINAPI* TerminateProcessFn)(HANDLE, UINT);
typedef void(__cdecl* CrtExitFn)(int);
static ExitProcessFn n_exitprocess = nullptr;
static TerminateProcessFn n_terminateprocess = nullptr;
static CrtExitFn n_exit = nullptr, n_exit2 = nullptr;
static void closing(const char* fn, unsigned code) {
    char b[64];
    if (code > 0xFFFF) std::snprintf(b, sizeof b, "%s 0x%X", fn, code);  // a crash code reads better in hex
    else std::snprintf(b, sizeof b, "%s %u", fn, code);
    hx_log_closing(b, true);
}
static VOID WINAPI g_ExitProcess(UINT code) {
    closing("ExitProcess", code);
    n_exitprocess(code);
}
static BOOL WINAPI g_TerminateProcess(HANDLE h, UINT code) {
    if (h == GetCurrentProcess() || GetProcessId(h) == GetCurrentProcessId()) closing("TerminateProcess", code);
    return n_terminateprocess(h, code);
}
static void __cdecl g_crt_exit(int code) {
    closing("exit", (unsigned)code);
    n_exit(code);
}
static void __cdecl g_crt_exit2(int code) {
    closing("_exit", (unsigned)code);
    n_exit2(code);
}

// Replaces one import of `mod` (by name, case-insensitive DLL match). *next = the entry's previous value.
static bool iat_hook(HMODULE mod, const char* dll, const char* fn, void* repl, void** next) {
    auto* base = (unsigned char*)mod;
    auto* dos = (IMAGE_DOS_HEADER*)base;
    auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp((const char*)(base + imp->Name), dll) != 0) continue;
        if (!imp->OriginalFirstThunk) continue;
        auto* names = (IMAGE_THUNK_DATA*)(base + imp->OriginalFirstThunk);
        auto* slots = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto* by = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)by->Name, fn) != 0) continue;
            void** slot = (void**)&slots->u1.Function;
            DWORD old;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
            void* prev;
            do {  // another mod could write the same slot at the same moment
                prev = *slot;
                *next = prev;
            } while (InterlockedCompareExchangePointer(slot, repl, prev) != prev);
            VirtualProtect(slot, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

void hx_game_input_install() {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    real_setcursorpos = (SetCursorPosFn)GetProcAddress(u32, "SetCursorPos");
    real_clipcursor = (ClipCursorFn)GetProcAddress(u32, "ClipCursor");
    HMODULE game = GetModuleHandleW(nullptr);
    struct { const char* fn; void* repl; void** next; } list[] = {
        {"GetCursorPos", (void*)&g_GetCursorPos, (void**)&n_getcursorpos},
        {"SetCursorPos", (void*)&g_SetCursorPos, (void**)&n_setcursorpos},
        {"ClipCursor", (void*)&g_ClipCursor, (void**)&n_clipcursor},
        {"GetKeyState", (void*)&g_GetKeyState, (void**)&n_getkeystate},
    };
    for (auto& e : list) {
        // Fallback first, so a hook is never called with a null "next".
        *e.next = (void*)GetProcAddress(u32, e.fn);
        bool ok = iat_hook(game, "user32.dll", e.fn, e.repl, e.next);
        hx_log("COTWSDK: game import %s -> %s", e.fn, ok ? "redirected" : "NOT FOUND (left alone)");
    }
}

void hx_game_exit_watch_install() {
    HMODULE game = GetModuleHandleW(nullptr);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll"), crt = GetModuleHandleW(L"ucrtbase.dll");
    struct { const char* dll; HMODULE from; const char* fn; void* repl; void** next; } list[] = {
        {"kernel32.dll", k32, "ExitProcess", (void*)&g_ExitProcess, (void**)&n_exitprocess},
        {"kernel32.dll", k32, "TerminateProcess", (void*)&g_TerminateProcess, (void**)&n_terminateprocess},
        {"api-ms-win-crt-runtime-l1-1-0.dll", crt, "exit", (void*)&g_crt_exit, (void**)&n_exit},
        {"api-ms-win-crt-runtime-l1-1-0.dll", crt, "_exit", (void*)&g_crt_exit2, (void**)&n_exit2},
    };
    int n = 0;
    for (auto& e : list) {
        // Fallback first, so a hook is never called with a null "next"; no fallback = leave that import alone.
        *e.next = e.from ? (void*)GetProcAddress(e.from, e.fn) : nullptr;
        if (*e.next && iat_hook(game, e.dll, e.fn, e.repl, e.next)) ++n;
    }
    hx_log("COTWSDK: watching the game's exit calls (%d of 4)", n);
}

void hx_game_input_menu(bool open) {
    if (!real_setcursorpos || !real_clipcursor) return;  // not installed
    if (open) {
        POINT p{0, 0};
        GetCursorPos(&p);  // our own import: the real cursor
        g_cursor_gate.set_open(true, HxPt{p.x, p.y});
        apply_lock(true, false);
    } else {
        // Put the real cursor back where the game thinks it is, THEN let the game read it: no camera snap.
        HxPt f = g_cursor_gate.frozen();
        if (game_in_front()) real_setcursorpos((int)f.x, (int)f.y);
        apply_lock(false, false);
        g_cursor_gate.set_open(false, f);
    }
}
