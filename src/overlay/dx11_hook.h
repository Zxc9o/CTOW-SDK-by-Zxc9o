#pragma once
// Hooks IDXGISwapChain::Present (vtable slot 8) and ResizeBuffers (slot 13) with MinHook.
// The function addresses come from a throw-away device + swap chain on a hidden window.
// Detours always call the original (chains with TheHunterSDK / Steam / Discord overlays).
bool hx_dx11_hook_install();
