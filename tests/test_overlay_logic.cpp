// Native tests for overlay/startup logic that doesn't need Windows.
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "core/game_exe.h"
#include "overlay/lock.h"
#include "overlay/cursor_gate.h"

// Freeze bug 2026-12-15: ImGui's WndProc handler calls SetCapture/ReleaseCapture, Windows sends WM_CAPTURECHANGED
// synchronously, our WndProc is re-entered on the SAME thread and locks the overlay mutex again.
// The overlay lock must allow that (same-thread re-entry), or the game's window thread hangs forever.
static void test_overlay_lock_reentry() {
    std::atomic<bool> done{false};
    std::thread t([&] {
        hx_overlay_mutex m;
        std::lock_guard<hx_overlay_mutex> a(m);
        std::lock_guard<hx_overlay_mutex> b(m);  // re-entered WndProc
        done = true;
    });
    for (int i = 0; i < 20 && !done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (!done) {
        std::puts("FAIL: overlay lock deadlocks on same-thread re-entry");
        std::fflush(stdout);
        std::_Exit(1);  // the stuck thread can't be joined
    }
    t.join();
}

// The proxy is loaded by every exe in the game folder that imports winmm (CrashSender1403.exe overwrote the game's
// log). Only the game itself may start the SDK.
static void test_game_exe() {
    assert(hx_is_game_exe(L"D:\\SteamLibrary\\steamapps\\common\\theHunterCotW\\theHunterCotW_F.exe"));
    assert(hx_is_game_exe(L"C:\\games\\THEHUNTERCOTW_F.EXE"));
    assert(!hx_is_game_exe(L"D:\\SteamLibrary\\steamapps\\common\\theHunterCotW\\CrashSender1403.exe"));
    assert(!hx_is_game_exe(L"D:\\x\\THSDK_Manager.exe"));
    assert(!hx_is_game_exe(L""));
    assert(!hx_is_game_exe(L"theHunterCotW_F.exe.bak"));
}

// The game turns the camera from (GetCursorPos - where it last put the cursor with SetCursorPos).
// While our menu is open the game must see a cursor that never moves, and must not move the real cursor.
static void test_cursor_gate() {
    // Mouse lock: held only while a menu is open AND the game window is in front; released exactly once.
    {
        HxMouseLock k;
        assert(k.update(false, true) == HxMouseLock::NONE);       // no menu: never touched
        assert(k.update(true, true) == HxMouseLock::LOCK);        // menu opens
        assert(k.update(true, true) == HxMouseLock::NONE);        // every frame after: nothing to do
        assert(k.update(true, true, true) == HxMouseLock::LOCK);  // the game asked for its own lock: ours again
        assert(k.update(true, false, true) == HxMouseLock::RELEASE);  // alt-tab
        assert(k.update(true, false, true) == HxMouseLock::NONE);     // the game keeps asking: other programs keep theirs
        assert(k.update(true, true) == HxMouseLock::LOCK);        // back in the game
        assert(k.update(true, false) == HxMouseLock::RELEASE);
        assert(k.update(false, false) == HxMouseLock::NONE);      // menu closed while away
        assert(k.update(true, true) == HxMouseLock::LOCK);
        assert(k.update(false, true) == HxMouseLock::NONE);       // closed in the game: the game sets its own again
        assert(k.update(true, true) == HxMouseLock::LOCK);
    }
    HxCursorGate g;
    HxPt p;
    // closed: everything goes to the real functions
    assert(!g.game_set(960, 540));
    assert(!g.game_get(p));
    // open: the game's last recentre point is what it reads back, whatever the real cursor does
    g.set_open(true, HxPt{100, 200});
    assert(g.game_get(p) && p.x == 960 && p.y == 540);
    assert(g.game_set(960, 540));  // swallowed, real cursor not moved
    assert(g.game_get(p) && p.x == 960 && p.y == 540);
    assert(g.game_set(10, 20));
    assert(g.game_get(p) && p.x == 10 && p.y == 20);
    // on close we put the real cursor back on the frozen point first (no camera snap)
    HxPt fz = g.frozen();
    assert(fz.x == 10 && fz.y == 20);
    // closed again: real functions
    g.set_open(false, HxPt{0, 0});
    assert(!g.game_get(p));
    // opened before the game ever set the cursor: freeze where the real cursor was at open time
    HxCursorGate g2;
    g2.set_open(true, HxPt{300, 400});
    assert(g2.game_get(p) && p.x == 300 && p.y == 400);
    // negative coordinates (monitor left of / above the main one)
    assert(g2.game_set(-1920, -5));
    assert(g2.game_get(p) && p.x == -1920 && p.y == -5);
}

int main() {
    test_cursor_gate();
    test_game_exe();
    test_overlay_lock_reentry();
    std::puts("all tests passed");
    return 0;
}
