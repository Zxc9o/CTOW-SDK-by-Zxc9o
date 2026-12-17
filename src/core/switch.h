#pragma once
#include <atomic>
// A switch a mod flips from any thread and the game thread carries out (unlimited ammo, infinite breath, ...).
// want: what the mod asked for - it can be turned off at any time, also from the main menu.
// step(): once per game tick - KEEP (hold it on), RELEASE (undo what was changed) or NONE.
// done(): tell it whether that worked. A release that could not be done yet is tried again on the next tick, and
// nothing is undone that was never changed.
struct HxSwitch {
    enum Act { NONE, KEEP, RELEASE };
    std::atomic<bool> want{false};
    bool applied = false;  // game thread only
    Act step() const { return want.load() ? KEEP : applied ? RELEASE : NONE; }
    void done(Act a, bool ok) {
        if (!ok) return;
        if (a == KEEP) applied = true;
        else if (a == RELEASE) applied = false;
    }
};
