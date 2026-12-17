#pragma once
// Decides when "a reserve finished loading" fires. The game-thread pump never runs in menus or while loading, so a
// trip through the menu is seen only as a reserve generation bump (tick gap). Fires once on the first tick that has a
// player character, and re-arms when the world object changes, or when the generation changed AND the player
// character differs from the one seen at the last tick before the gap (a menu trip; a plain pause keeps the same
// character, and a respawn changes it without a gap).
struct HxReserveWatch {
    unsigned last_gen = 0;
    const void* last_world = nullptr;
    const void* seen_char = nullptr;
    bool armed = true;
    bool update(unsigned gen, const void* world, const void* player_char) {
        if (world != last_world) armed = true;
        if (gen != last_gen && player_char && player_char != seen_char) armed = true;
        last_world = world;
        if (player_char) {  // remember gen and character only on ticks that have a player
            last_gen = gen;
            seen_char = player_char;
        }
        if (armed && world && player_char) {
            armed = false;
            return true;
        }
        return false;
    }
};
