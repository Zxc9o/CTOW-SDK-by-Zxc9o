#include <cassert>
#include <cstdio>
#include "core/input_state.h"

static int hits = 0;
static void f1(void*) { hits += 1; }
static void f2(void*) { hits += 10; }

int main() {
    HxInputState s;
    assert(s.add_hotkey(1, 0x77, f1, nullptr) == 0);  // F8
    assert(!s.shared(0x77));
    assert(s.add_hotkey(2, 0x77, f2, nullptr) == 0);
    assert(s.shared(0x77));
    assert(s.add_hotkey(1, 0, f1, nullptr) == -1);
    assert(s.add_hotkey(1, 255, f1, nullptr) == -1);
    assert(s.add_hotkey(1, 0x41, nullptr, nullptr) == -1);
    auto cbs = s.on_key(0x77);
    assert(cbs.size() == 2);
    for (auto& c : cbs) c.first(c.second);
    assert(hits == 11);
    assert(s.on_key(0x78).empty());
    // capture: counted per mod, never negative
    assert(!s.captured());
    s.set_capture(1, true);
    s.set_capture(2, true);
    s.set_capture(1, false);
    assert(s.captured());
    s.set_capture(2, false);
    assert(!s.captured());
    s.set_capture(2, false);
    s.set_capture(3, false);
    assert(!s.captured());
    s.set_capture(1, true);
    s.set_capture(1, true);   // twice on = still one capture for mod 1
    s.set_capture(1, false);
    assert(!s.captured());
    // remove_hotkey: only this mod's entry with the same key, callback and user pointer
    {
        HxInputState r;
        int u1 = 0, u2 = 0;
        assert(r.add_hotkey(1, 0x79, f1, &u1) == 0 && r.add_hotkey(1, 0x79, f1, &u2) == 0 && r.add_hotkey(2, 0x79, f1, &u1) == 0);
        assert(r.remove_hotkey(1, 0x78, f1, &u1) == -1);  // other key
        assert(r.remove_hotkey(1, 0x79, f2, &u1) == -1);  // other callback
        assert(r.remove_hotkey(3, 0x79, f1, &u1) == -1);  // other mod
        assert(r.remove_hotkey(1, 0x79, f1, &u1) == 0);
        assert(r.on_key(0x79).size() == 2);
        assert(r.remove_hotkey(1, 0x79, f1, &u1) == -1);  // already gone
        assert(r.remove_hotkey(1, 0x79, f1, &u2) == 0 && r.on_key(0x79).size() == 1);
    }
    // drop_mod removes its hotkeys and capture
    s.set_capture(2, true);
    s.drop_mod(2);
    assert(!s.captured());
    assert(s.on_key(0x77).size() == 1 && !s.shared(0x77));
    // SDK window "Release input": who captures, and clearing everyone
    s.set_capture(4, true);
    s.set_capture(7, true);
    auto who = s.capturing();
    assert(who.size() == 2 && who[0] == 4 && who[1] == 7);
    s.clear_capture();
    assert(!s.captured() && s.capturing().empty());
    std::puts("all tests passed");
    return 0;
}
