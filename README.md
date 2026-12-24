# COTW SDK by Zxc9o

A mod loader and modding API for **theHunter: Call of the Wild** (PC, 64-bit, DirectX 11).
It loads C/C++ mods (DLLs) from their own folder and gives them a shared in-game overlay (Dear ImGui) plus game
functions: player, camera, weapon and ballistics, world, time, waypoint, animals (the whole reserve), dogs and the game's own data files.

Mods built on it, like **HunterX** (https://www.nexusmods.com/thehuntercallofthewild/mods/1288), need it installed.

## Install (players)
1. Open the game folder: Steam → right-click theHunter: Call of the Wild → Manage → Browse local files.
2. Copy everything from the zip into that folder: `winmm.dll` and the `cotwsdk_mods` folder.
3. Put mods into `cotwsdk_mods`, one folder each (for example `cotwsdk_mods\hunterx\`).
4. Start the game. Press **F7** in game to see the SDK window: loaded mods and the game check (plus a "Release input"
   button while a mod has the mouse).

If the game folder already has a `winmm.dll`, it belongs to another tool. Don't overwrite it: ask on the mod page.

The log is `cotwsdk.log` in the game folder (the one from the last session is `cotwsdk.prev.log`). Please send it with
any bug report.

## Uninstall
Delete `winmm.dll`, the `cotwsdk_mods` folder and the COTW SDK text files (README, LICENSE, notices) from the game
folder. The game itself is not changed.

## Next to TheHunterSDK
The COTW SDK uses `winmm.dll` and its own `cotwsdk_mods` folder, so it can be installed next to TheHunterSDK
(`dinput8.dll` and `mods`). Both overlays work side by side. Don't install the same mod for both SDKs: for HunterX, keep only
`cotwsdk_mods\hunterx` and delete `mods\hunterx`.

## After a game update
Every game feature finds its game code by byte pattern when the game starts. If an update moves or changes that code,
the feature turns itself off (the F7 "Game check" shows which) and the game keeps running. An SDK update fixes it.

## Multiplayer
Mods get a solo / host / client check from the SDK. Please keep advantage features off in other people's sessions.

## For modders
Get the **COTW SDK DevKit** (header, ImGui, three example mods, build files) and read `docs/MODDING.md`.
Source: https://github.com/Zxc9o/CTOW-SDK-by-Zxc9o. License: MIT (see `LICENSE`); third-party code: `THIRD_PARTY_NOTICES.txt`.

Tested game build: 3413561.
