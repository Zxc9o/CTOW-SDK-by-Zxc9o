#pragma once
#include <cstdint>
// Bob Jenkins lookup3 hashlittle(key, len, 0) - the game hashes names (UI layers, items, jobs) with it.
uint32_t hx_hashlittle(const char* s);
