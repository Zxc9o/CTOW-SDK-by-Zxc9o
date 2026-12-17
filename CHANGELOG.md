# Changelog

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
