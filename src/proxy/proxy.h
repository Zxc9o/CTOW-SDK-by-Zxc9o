#pragma once
// Loads System32\winmm.dll and fills the export jump table. Safe to call from DllMain (LoadLibrary only).
bool hx_proxy_init();
// Number of proxy exports the real DLL didn't have (they return 0).
int hx_proxy_missing_count();
bool hx_proxy_loaded();
