#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include "core/hash.h"
// Item ids ("equipment_weapon_...") in equipment_data.bin, by the hash the game uses for them.
inline std::unordered_map<uint32_t, std::string> hx_equipment_names(const std::string& bin) {
    std::unordered_map<uint32_t, std::string> out;
    const std::string pre = "equipment_";
    auto ok = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; };
    for (size_t k = bin.find(pre); k != std::string::npos;) {
        size_t e = k;
        while (e < bin.size() && ok(bin[e])) ++e;
        std::string id = bin.substr(k, e - k);
        for (const char* suf : {"_name", "_description", "_desc", "_icon"}) {
            size_t n = std::string(suf).size();
            if (id.size() > n && id.compare(id.size() - n, n, suf) == 0) { id.resize(id.size() - n); break; }
        }
        out.emplace(hx_hashlittle(id.c_str()), id);
        k = bin.find(pre, e);
    }
    return out;
}
