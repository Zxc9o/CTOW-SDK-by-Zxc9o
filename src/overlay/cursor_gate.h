#pragma once
#include <atomic>
// What the GAME sees of the cursor (only the game's imports are redirected here, not ImGui's or other mods').
// The game turns the camera from GetCursorPos minus the point it last set with SetCursorPos. While our menu is
// open: the game reads back its own last point (no movement) and its SetCursorPos doesn't move the real cursor.
// Thread-safe: the game can call from any thread; positions are packed into one 64-bit atomic.
struct HxPt { long x, y; };
class HxCursorGate {
public:
    // real_now = where the real cursor is when the menu opens (used if the game never set a point yet)
    void set_open(bool open, HxPt real_now) {
        if (open && !has_set_.load()) frozen_.store(pack(real_now.x, real_now.y));
        open_.store(open);
    }
    // true = answered (use out), false = call the real function
    bool game_get(HxPt& out) {
        if (!open_.load()) return false;
        unpack(frozen_.load(), out);
        return true;
    }
    // Always remembers the game's point. true = swallowed (menu open), false = call the real function
    bool game_set(long x, long y) {
        frozen_.store(pack(x, y));
        has_set_.store(true);
        return open_.load();
    }
    // The point the game currently believes the cursor is at.
    HxPt frozen() const { HxPt p; unpack(frozen_.load(), p); return p; }
private:
    static long long pack(long x, long y) { return ((long long)(int)x << 32) | (unsigned int)(int)y; }
    static void unpack(long long v, HxPt& p) { p.x = (int)(v >> 32); p.y = (int)(v & 0xffffffff); }
    std::atomic<bool> open_{false}, has_set_{false};
    std::atomic<long long> frozen_{0};
};

// When to lock the real mouse to the game window: while a menu is open and the game is in front.
class HxMouseLock {
public:
    enum Act { NONE, LOCK, RELEASE };
    // game_asked = the game just called ClipCursor itself (it does so often): lock again when it is our turn.
    Act update(bool menu, bool in_front, bool game_asked = false) {
        if (menu && in_front) return (!locked_.exchange(true) || game_asked) ? LOCK : NONE;
        bool was = locked_.exchange(false);
        return was && !in_front ? RELEASE : NONE;
    }
private:
    std::atomic<bool> locked_{false};
};
