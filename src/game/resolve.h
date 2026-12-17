#pragma once
#include <string>
#include <utility>
#include <vector>

enum HxSigId {
#define HX_SIG(name, kind, pat, doff, ilen, rva) SIG_##name,
#include "game/sigs.inc"
#undef HX_SIG
    SIG_COUNT
};

#define COTWSDK_TESTED_BUILD "3413561"

// Unique match of a byte pattern in the game exe's readable executable pages, or nullptr.
void* hx_scan_exe(const char* pattern);
// Resolves every row of sigs.inc once (worker thread, before any hook). Logs one summary line.
void hx_game_resolve();
// Address of a resolved function / global (FN: code, RIP: address of the global). nullptr = unavailable.
void* hx_game_addr(HxSigId id);
// For the F7 window: name + ok, in table order.
std::vector<std::pair<std::string, bool>> hx_game_check();
int hx_game_sig_by_name(const char* name);  // -1 if unknown
