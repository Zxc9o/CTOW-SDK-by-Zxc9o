#pragma once
#include <cmath>
// A game float that a switch holds at 0 while it is on (perk multipliers on the player).
// keep(cur): what to write this tick while on - always 0; a value that isn't our 0 is the game's own and is remembered.
// release(cur): what to write when the switch goes off - the remembered value if the field still holds our 0,
// otherwise the game's own newer value.
struct HxZeroHold {
    float saved = 1.0f;  // the game's default for these multipliers
    float keep(float cur) {
        if (std::isfinite(cur) && cur > 0.0f && cur <= 100.0f) saved = cur;
        return 0.0f;
    }
    float release(float cur) const { return cur == 0.0f ? saved : cur; }
};
