#include "data/furs.h"
#include <cctype>
#include <cstring>
#include "data/rtpc.h"

namespace {
struct Build {
    HxFurTable* t;
    std::map<int, std::string> type_at;  // depth -> CAnimalType name on the current path (preorder walk)
};
void visit(const HxRtpcNode& n, void* u) {
    Build* b = (Build*)u;
    b->type_at.erase(b->type_at.lower_bound(n.depth), b->type_at.end());  // leave the branches we are no longer in
    const char* cls = hx_rtpc_string(n, 0x1473b179u);
    if (!cls) return;
    if (std::strcmp(cls, "CAnimalType") == 0) {
        const char* name = hx_rtpc_string(n, 0xd31ab684u);
        if (name) b->type_at[n.depth] = name;
        return;
    }
    if (std::strcmp(cls, "SAnimalTypeVisualVariation") != 0 || b->type_at.empty()) return;
    const std::string& species = b->type_at.rbegin()->second;  // nearest CAnimalType above this node
    uint32_t idx;
    if (!hx_rtpc_u32(n, 0x73ead679u, idx)) return;
    HxFur f;
    const char* k = hx_rtpc_string(n, 0xf336b29fu);
    f.key = k ? k : "";
    uint32_t r;
    if (hx_rtpc_u32(n, 0xc82af7b4u, r)) f.rarity = (int)r;
    b->t->m_[species][idx] = f;
}
}  // namespace

bool HxFurTable::find(const std::string& species, uint32_t code, HxFur& out) const {
    auto s = m_.find(species);
    if (s == m_.end()) return false;
    auto c = s->second.find(code);
    if (c == s->second.end()) return false;
    out = c->second;
    return true;
}

bool hx_fur_table_build(const uint8_t* blo, size_t n, HxFurTable& out) {
    out.m_.clear();
    Build b{&out, {}};
    return hx_rtpc_walk(blo, n, visit, &b) && !out.m_.empty();
}

std::string hx_fur_display_name(const std::string& key, const std::string& species) {
    static const char* kPrefix = "animal_visual_variation_";
    std::string k = key.compare(0, std::strlen(kPrefix), kPrefix) == 0 ? key.substr(std::strlen(kPrefix)) : key;
    if (k.empty()) return "";
    bool great = k.compare(0, 10, "great_one_") == 0;
    if (great) k = k.substr(10);
    // drop the species from the key ("black_bear_fabled_glacier", "nz_moose_mocha", "red_deer")
    if (!species.empty()) {
        size_t at = k.find(species);
        if (at != std::string::npos && (at == 0 || k[at - 1] == '_')) {
            size_t end = at + species.size();
            if (end == k.size()) k = at == 0 ? std::string() : k.substr(0, at - 1);  // "fiery_tahr" -> "fiery"
            else if (k[end] == '_') k = k.substr(end + 1);                          // "nz_moose_mocha" -> "mocha"
        }
    }
    // words the data runs together
    static const struct { const char* from; const char* to; } joined[] = {
        {"melanisticcharcoal", "melanistic_charcoal"}, {"giltdusk", "gilt_dusk"}, {"ivorybark", "ivory_bark"},
        {"umbrafade", "umbra_fade"}, {"rosewash", "rose_wash"}, {"oldscar", "old_scar"}, {"blackgold", "black_gold"},
        {"honeytones", "honey_tones"}};
    for (auto& j : joined)
        if (k == j.from) k = j.to;
    std::string out = great ? "Great One" : "";
    bool up = true;
    if (great && !k.empty()) out += ' ';
    for (char c : k) {
        if (c == '_') { out += ' '; up = true; continue; }
        out += up ? (char)std::toupper((unsigned char)c) : c;
        up = false;
    }
    return out;
}
