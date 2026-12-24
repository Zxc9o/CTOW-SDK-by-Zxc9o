# Making mods for the COTW SDK

A mod is a 64-bit Windows DLL in its own folder, `<game>\cotwsdk_mods\<id>\`, next to a `mod.json`. The SDK loads it
when the game starts and hands it a table of functions, `CotwHost`, declared in `include/cotwsdk.h` (plain C, API 1).

## mod.json
```json
{ "id": "hello", "name": "Hello", "version": "1.0.0", "author": "you", "dll": "hello.dll", "api": 1 }
```
- `id`: letters, digits, `_ - .`; unique (if two folders use the same id, the first folder alphabetically wins).
  Name the folder after it.
- `dll`: a file name inside the mod folder.
- `api`: the API version your mod needs. A mod that needs a newer API than the installed SDK is skipped, with a log
  line telling the player to update.

## The entry point
```cpp
#include "cotwsdk.h"
COTWSDK_EXPORT int cotwsdk_mod_init(const CotwHost* host, CotwMod* mod) {
    if (!host || host->api_version < 1) return 1;   // any non-zero = failed (logged, mod skipped)
    // keep host and mod; register callbacks and hotkeys here
    return 0;
}
```
API 1 never unloads a mod. Keep `host` and `mod` for the whole game session.

## Rules
- The game kills itself after about 10 s without a new frame. `cotwsdk_mod_init`, frame callbacks and hotkey
  callbacks must return quickly: no waiting on other threads, no `SendMessage` to the game window, no long loops.
- Don't let C++ exceptions leave your callbacks.
- A hotkey can fire before `cotwsdk_mod_init` returns: set your state up before `add_hotkey`.
- The `CotwHost` table only grows at the end. Before using a function added after API 1, check `host->size` (or
  `host->api_version`).
- Use `pattern_scan` instead of fixed addresses: game updates move code. Scan once and keep the result.

## Threads
| Thread | What runs there |
| --- | --- |
| Render thread | `on_frame` callbacks, inside the SDK's ImGui frame |
| Window thread | hotkey callbacks |
| Game thread | `game_thread_post` jobs, `on_game_tick`, `on_reserve_loaded` |
| Your threads | anything marked "any thread" below (animals, dogs, data files) |

Functions that must run on the game thread return `COTW_QUEUED` when called elsewhere (they run at the next game tick)
or `COTW_ERR_THREAD` (`world_raycast`: use `game_thread_post`).

## Results
`COTW_OK` 0 · `COTW_QUEUED` 1 · `COTW_ERR_ARGS` -1 · `COTW_ERR_UNAVAILABLE` -2 (game code not found, e.g. after a game
update; see the F7 Game check) · `COTW_ERR_NOT_IN_RESERVE` -3 · `COTW_ERR_THREAD` -4.

## The overlay (Dear ImGui 1.93.1)
The SDK owns one ImGui context and draws every mod into it. Build your mod against the ImGui copy in this DevKit
(same version, default `imconfig.h`). On the first frame:
```cpp
static int ok = -1;
static void on_frame(void*) {
    if (ok < 0) {
        ok = COTWSDK_IMGUI_CHECK(H, M);              // 1 = same version and data layout
        if (ok == 1) { void *a, *f, *u; H->imgui_allocators(&a, &f, &u);
                       ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)a, (ImGuiMemFreeFunc)f, u); }
    }
    if (ok != 1) return;
    ImGui::SetCurrentContext((ImGuiContext*)H->imgui_context());
    // ImGui::Begin(...) ... ImGui::End();
}
```
- Mouse clicks reach ImGui only while some mod has `capture_input(mod, 1)` on (or the F7 window is open). Turn it on when your window opens and off
  when it closes; the game then gets no mouse or keyboard and the SDK draws the cursor.
- Textures are sampled with WRAP (UVs past 1 repeat the image).
- `toast(mod, text, seconds)` shows a short message in the corner.

## Functions
**Basics:** `log`, `toast`, `mod_dir` (UTF-8 folder of your mod), `add_hotkey(mod, VK_*, fn, user)`, `remove_hotkey` (same arguments; to move an action to another key, remove then
add), `capture_input`,
`on_frame`.

**Game code:** `pattern_scan("48 8B 05 ?? ?? ?? ??")` (address of the only match, else 0), `hook_install` /
`hook_remove` (MinHook; -2 = that target is already hooked by another COTW SDK mod or by the SDK itself), `game_base`, `game_global(name)` (engine objects:
`profile`, `tod`, `map_ui`, `player_manager`, `player_controller`, `player_character`, `camera`, `world_scene`,
`reserve_world`, `net_mgr`, `animal_manager`, `ui_manager`), `game_ok(feature)`.

**Game thread:** `game_thread_post`, `on_game_thread`, `on_game_tick`, `on_reserve_loaded`. Posted jobs are dropped
when the reserve changes.

**Session:** `session_kind` (solo / host / client), `in_reserve`, `host->game_build`.

**Camera and player:** `camera_get` (position and row-vector view-projection), `player_get_pos`, `player_teleport`,
`player_teleport_ground`, `player_set_god_mode`, `player_heal`, `player_set_no_fall_damage`, `player_set_no_recoil`,
`player_set_no_sway`, `player_set_fly_mode`, `player_set_unlimited_ammo`, `player_add_money`,
`player_add_skill_points`, `player_add_perk_points`, `player_reset_skills`, `player_set_infinite_breath` (holding your
breath no longer raises the heart rate, so it never runs out).

**Aiming and ballistics (0.10.0, read only, any thread):** `camera_get_view` (directions, field of view with scope zoom,
window size), `world_to_screen`, `weapon_get` (ids of the gun, ammo and scope, zero distance, zoom, muzzle speed, mass,
drag, gravity ...), `shot_at` (the bullet at a distance: position, drop, drift, time, speed, energy), `shot_path` (one
point every 1/30 s), `shot_to_screen` (the pixel for a drop mark), `equipment_name(id, buf, cap)`. The flight is the
game's own: same steps, drag, gravity and zero, without wind and random spread. Check `host->size` before you use them:
```c
if (host->size < offsetof(CotwHost, equipment_name) + sizeof(void*)) return 1;  /* needs COTW SDK 0.10.0 */

CotwWeapon w; CotwShotPoint p; float x, y;
if (H->weapon_get(&w) == COTW_OK && w.ammo_id) {
    H->shot_at(&w, 0, 0, 200.0f, &p);             /* 200 m out, as the gun is pointed now: p.drop metres low */
    H->shot_to_screen(&w, 200.0f, &x, &y);        /* where the 200 m mark goes on the reticle */
}
```
The first `weapon_get` only starts the updates (`COTW_ERR_UNAVAILABLE`): ask again next frame. See `examples/aimtest`.

**World:** `world_get_time` / `world_set_time` (0..24), `world_get_time_speed` / `world_set_time_speed` (0 frozen,
1 normal), `world_get_waypoint`, `world_set_waypoint`, `world_clear_waypoint`, `world_reveal_map`, `world_raycast`
(game thread only).

**Animals (any thread):** `animals_enum(fn, user)` hands you a copy of every living animal in the reserve (no limit):
id, species, class, sex, position, weight, trophy score, health, and `record`. `animal_fur(record, name, cap, key,
cap, &rarity)` gives the fur name ("Dark Brown"), the game's text key and the rarity (0 common, 1 uncommon, 2 rare,
3 very rare). The first `animal_fur` call reads about 14 MB of game data: make it from your own thread.

**Dogs (any thread):** `dog_list` (id, name, main job, breed, level, xp, which one is active), `dog_add_xp` (active
dog), `dog_send_home`, `dog_bring_out(id)` (the game's own "pick this dog at the kennel": it replaces the dog that is
out; the game can refuse, for example in multiplayer, and the log says so).

**UI:** `ui_screen_open("map")` → 1 open, 0 closed.

**Game data files (read only, any thread):** `data_read(path, buf, cap, &size)` reads a file from the game's archives,
like `settings/hp_settings/equipment_data.bin`, or a file inside a container with `container.ee::inner.file`. Loose
files in the game folder win, as in the game. Paths are archive paths: no leading `/`, no drive, no `..`. Call it from
your own thread. `adf_number(adf, size, "a.b[2].c", &out)` and `adf_count` read values from ADF files.

## Building
- **mingw-w64** (Linux, WSL or MSYS2), from the DevKit folder (`hello` here, same for the others):
  ```
  x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -shared -o hello.dll examples/hello/hello.cpp \
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp \
    third_party/imgui/imgui_widgets.cpp -Iinclude -Ithird_party/imgui -static -static-libgcc -static-libstdc++ -s
  ```
  The GitHub source also has `examples/build_examples.sh`, which builds them into `out/mods/<id>/`.
- **Visual Studio 2019+ (x64)**: `cmake -S examples -B build -A x64` then `cmake --build build --config Release` →
  `build/<id>/`. Build Release (a Debug build turns on ImGui asserts inside the game). The SDK itself is built with
  mingw-w64; MSVC-built mods compile, but have not been tried in game yet: please report how it goes.

Copy the DLL and its `mod.json` to `<game>\cotwsdk_mods\<id>\`. The examples: `hello` (F8, a window with a toast
button), `apitest` (F6, a button for the game functions; each call logs its result) and `aimtest` (weapon, zoom and bullet
drop on screen, with drop marks on the reticle; it also compares the SDK's bullet math with the game's own in the log).

## Debugging
Everything goes to `cotwsdk.log` in the game folder: mod loading, your `log` lines, the game check, hooks and errors.
F7 shows the loaded and skipped mods and which game features were found.
