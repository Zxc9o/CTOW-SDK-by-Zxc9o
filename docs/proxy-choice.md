# Why winmm.dll

The COTW SDK loads as a proxy `winmm.dll` in the game folder.

- theHunterCotW_F.exe (build 3413561) imports `WINMM.dll` directly (not delay-loaded), so the game loads it at start.
- `winmm.dll` is not a KnownDLL, so a copy in the game folder is loaded instead of the one in System32. The proxy
  forwards every export to the System32 copy.
- `VERSION.dll` is not imported by the game exe, so a proxy with that name would not load reliably.
- `DINPUT8.dll` is imported too, but TheHunterSDK uses that name, and both SDKs must be able to run side by side.
- The game build is read from `versions.*.txt` ("code_final"), not from Steam's build id.
