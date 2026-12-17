#pragma once
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct HxModInfo {
    std::string id, name, version, author, dll;
    int api = 1;
    std::filesystem::path dir;
};
struct HxModScan {
    std::vector<HxModInfo> ok;                                   // sorted by id
    std::vector<std::pair<std::string, std::string>> skipped;    // folder name, reason
};
// Flat mod.json object (strings + integers; other values skipped). Needs "id" (letters, digits, _ - .) and "dll"
// (a file name inside the mod folder). err names what's wrong.
bool hx_parse_mod_json(const std::string& text, HxModInfo& out, std::string& err);
// Every <mods_root>/<folder>/mod.json. Never throws.
HxModScan hx_scan_mods(const std::filesystem::path& mods_root, int sdk_api);
