#include <cassert>
#include <cstdio>
#include "core/hash.h"
int main() {
    assert(hx_hashlittle("hud") == 0x97B511F1u);   // known values from the game's layer table (DevKit notes)
    assert(hx_hashlittle("map") == 0xFFB0A08Bu);
    assert(hx_hashlittle("dog_kennel") == 0x887E22D5u);
    assert(hx_hashlittle("photocamera") == 0x56CF446Fu);
    std::puts("all tests passed");
    return 0;
}
