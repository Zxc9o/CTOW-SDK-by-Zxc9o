// COTW SDK by Zxc9o - DLL entry. Keep DllMain tiny: proxy table only, everything else on a thread.
#include <windows.h>
#include "proxy/proxy.h"
#include "core/game_exe.h"

#include "version.h"
#ifdef HX_WITH_MAIN
DWORD WINAPI hx_main_thread(void*);
bool hx_log_closing(const char* why, bool may_wait);
static bool g_started = false;
#endif

// Lets other code (HunterX's TheHunterSDK build) see that the COTW loader is in this process.
extern "C" const char* cotwsdk_loader_version() { return COTWSDK_VERSION; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        hx_proxy_init();
#ifdef HX_WITH_MAIN
        // Other exes in the game folder (CrashSender1403.exe, ...) load us too: there we are only a winmm proxy.
        wchar_t exe[MAX_PATH * 2];
        DWORD n = GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof(exe) / sizeof(exe[0])));
        if (!hx_is_game_exe(std::wstring(exe, n))) return TRUE;
        HANDLE t = CreateThread(nullptr, 0, hx_main_thread, inst, 0, nullptr);
        if (t) CloseHandle(t);
        g_started = true;
#endif
    }
#ifdef HX_WITH_MAIN
    else if (reason == DLL_PROCESS_DETACH && g_started) {
        hx_log_closing("unload", false);  // only if nothing logged the exit before; one try for the lock, no waiting
    }
#endif
    return TRUE;
}
