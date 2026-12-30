# Changelog

## 0.10.1
- Fixed: with a menu open, the mouse stayed locked to the game window after alt-tabbing. It is now free as soon as
  another window is in front, and locked again when you come back.
- Fixed: ducks and geese were missing from the animal list.
- Fixed: teleporting while jumping could leave you frozen in the air until you fast travelled.

## 0.10.0
Everything here is read only. Mods built for 0.9.x keep working.
- Added: camera view for aiming mods: `camera_get_view` (position, directions, field of view with scope zoom, window
  size) and `world_to_screen`.
- Added: `weapon_get`: the gun in your hands, its ammo and scope ids, current zero, zoom, and all bullet values.
- Added: ballistics with the game's own flight model: `shot_at` (drop, time, speed, energy at a distance), `shot_path`
  (the whole flight), `shot_to_screen` (drop marks on a reticle).
- Added: `equipment_name`: item id to the game's item name.
- Added: `aimtest` example.

## 0.9.1
- Fixed: Unlimited Ammo on a double-barrel (and other guns that track loaded barrels): after a few shots the gun
  showed 2 shells but would not fire or reload. Now every shot works as normal and you reload, but the shells never
  leave your inventory, and a reload always fills the gun. The API is unchanged.

## 0.9.0 (first release)
- Loader (`winmm.dll`) that loads C/C++ mods from `cotwsdk_mods`, with a shared Dear ImGui 1.93.1 overlay, hotkeys,
  input capture, toasts, byte-pattern scan and hooks (MinHook).
- Game API 1: game thread, session check, camera, player, world, time, waypoint, raycast, the whole animal list, animal
  fur names and rarity, dogs (list with names and jobs, XP, send home, bring out), infinite breath, UI screens, and reading the game's data files (archives, containers, ADF values).
- F7 window: loaded mods, game check, "Release input".
- The log gets a "game closing" line when the game exits normally (window, menu or exit call). No such line at the
  end means a crash or a kill.
- Works next to TheHunterSDK.
- Tested on game build 3413561.
