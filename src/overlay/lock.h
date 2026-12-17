#pragma once
#include <mutex>
// Lock around every use of the overlay's ImGui context (window thread + render thread).
// RECURSIVE on purpose: ImGui's WndProc handler calls SetCapture/ReleaseCapture, Windows sends WM_CAPTURECHANGED
// synchronously and our WndProc runs again on the same thread while the lock is held (0.0.1 froze the game here).
using hx_overlay_mutex = std::recursive_mutex;
