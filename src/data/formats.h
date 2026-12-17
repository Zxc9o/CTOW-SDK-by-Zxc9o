#pragma once
// Readers for the game's data formats. Pure functions on memory: no file access, every size and offset checked.
// Facts from the user's game files (build 3413561), see docs/superpowers/plans/2026-12-16-cotwsdk-phase4-game-data.md.
#include <cstddef>
#include <cstdint>
#include <vector>
#include "core/hash.h"

struct HxTabEntry {
    uint32_t hash, offset, size;
};
// archives_win64\gameN.tab: "TAB\0", u16 2, u16 1, u32 alignment, then {hashlittle(path), offset, size} entries.
bool hx_tab_parse(const uint8_t* d, size_t n, std::vector<HxTabEntry>& out);

// "AAF" container (zlib chunks). out = the unpacked data (at most 64 MB).
bool hx_aaf_unpack(const uint8_t* d, size_t n, std::vector<uint8_t>& out);
bool hx_is_aaf(const uint8_t* d, size_t n);

// SARC v2 container: finds a file by its full name (exact match). off/len are inside d. An entry with offset 0 is
// kept outside the container (a normal archive file with the same name): not found here, see hx_sarc_has_external.
bool hx_sarc_find(const uint8_t* d, size_t n, const char* name, size_t& off, size_t& len);
bool hx_sarc_has_external(const uint8_t* d, size_t n, const char* name, bool& external);
bool hx_is_sarc(const uint8_t* d, size_t n);

// ADF v4: value at "a.b[2].c" in the first instance.
//  0 = number (*out), 1 = array / struct (*count = elements / members),
// -1 = not found, -2 = damaged or too deep, -3 = a type this reader doesn't know.
int hx_adf_query(const uint8_t* d, size_t n, const char* query, double* out, uint32_t* count);
