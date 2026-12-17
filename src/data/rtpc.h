#pragma once
// RTPC v1 (the game's property containers, e.g. global_animal_types.blo). Pure, bounds-checked.
#include <cstddef>
#include <cstdint>
#include <vector>
struct HxRtpcProp {
    uint32_t hash;
    uint8_t type;      // 1 u32, 2 f32, 3 string, others: raw u32 (offset)
    uint32_t value;
    const char* str;   // type 3: the NUL-terminated string inside the file (null if out of range)
};
struct HxRtpcNode {
    uint32_t hash, parent;
    int depth;
    std::vector<HxRtpcProp> props;
};
typedef void (*HxRtpcVisit)(const HxRtpcNode& node, void* user);
// Depth-first walk. Depth limit 32, node limit 100000. false = not RTPC v1 or damaged at the root.
bool hx_rtpc_walk(const uint8_t* d, size_t n, HxRtpcVisit fn, void* user);
const char* hx_rtpc_string(const HxRtpcNode& node, uint32_t prop_hash);
bool hx_rtpc_u32(const HxRtpcNode& node, uint32_t prop_hash, uint32_t& out);
