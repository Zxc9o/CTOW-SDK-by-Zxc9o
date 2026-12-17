#include <cassert>
#include <cstdio>
#include "core/reserve_watch.h"
// The pump never ticks in menus, so the watch only ever sees: (gen, world, player character).
int main() {
    HxReserveWatch w;
    int A = 1, B = 2, c1 = 0, c2 = 0, c3 = 0;
    assert(!w.update(1, &A, nullptr));     // world up, player not yet
    assert(w.update(1, &A, &c1));          // fires once
    assert(!w.update(1, &A, &c1));
    assert(!w.update(1, &A, &c2));         // respawn (new character, no tick gap): no fire
    assert(!w.update(2, &A, &c2));         // pause gap in the same reserve: gen bumps, same player: no fire
    assert(w.update(3, &A, &c3));          // menu -> same reserve, same world address, new player: fires
    assert(w.update(3, &B, &c3));          // new world object: fires
    assert(!w.update(4, &B, nullptr));     // loading, no player yet
    assert(w.update(4, &B, &c1));          // gen changed and player differs from last fire: fires
    std::puts("all tests passed");
}
