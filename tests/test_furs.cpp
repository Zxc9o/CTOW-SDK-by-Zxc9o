// Fur table from global_animal_types.blo + display names.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "data/furs.h"

static std::vector<uint8_t> load(const char* n) {
    std::vector<uint8_t> v;
    if (FILE* f = std::fopen((std::string("tests/data/") + n).c_str(), "rb")) {
        uint8_t b[65536];
        size_t k;
        while ((k = std::fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + k);
        std::fclose(f);
    }
    return v;
}
int main() {
    assert(hx_fur_display_name("animal_visual_variation_dark_brown", "moose") == "Dark Brown");
    assert(hx_fur_display_name("animal_visual_variation_albino", "") == "Albino");
    assert(hx_fur_display_name("animal_visual_variation_melanisticcharcoal", "") == "Melanistic Charcoal");
    assert(hx_fur_display_name("animal_visual_variation_great_one_black_bear_fabled_glacier", "black_bear") == "Great One Fabled Glacier");
    assert(hx_fur_display_name("animal_visual_variation_great_one_red_deer", "red_deer") == "Great One");
    assert(hx_fur_display_name("animal_visual_variation_nz_moose_mocha", "moose") == "Mocha");
    assert(hx_fur_display_name("animal_visual_variation_giltdusk", "") == "Gilt Dusk");
    assert(hx_fur_display_name("", "") == "");
    assert(hx_fur_display_name("animal_visual_variation_fiery_feral_goat", "feral_goat") == "Fiery");
    assert(hx_fur_display_name("animal_visual_variation_sweetheart_red_deer", "red_deer") == "Sweetheart");
    assert(hx_fur_display_name("animal_visual_variation_fiery_tahr", "tahr") == "Fiery");
    assert(hx_fur_display_name("something_else", "") == "Something Else");
    auto d = load("gat.blo");
    if (d.empty()) { std::puts("SKIP fur table part: tests/data/gat.blo missing"); std::puts("all tests passed"); return 0; }
    HxFurTable t;
    assert(hx_fur_table_build(d.data(), d.size(), t) && t.species() == 135);
    HxFur f;
    assert(t.find("black_bear", 4, f) && f.key == "animal_visual_variation_cinnamon" && f.rarity == 2);
    assert(t.find("black_bear", 0, f) && f.key == "animal_visual_variation_black" && f.rarity == 0);
    assert(t.find("blacktail_deer", 8, f) && f.key == "animal_visual_variation_dark_grey");
    assert(t.find("blacktail_deer", 3, f) && f.key == "animal_visual_variation_albino" && f.rarity == 3);
    assert(!t.find("blacktail_deer", 99, f));
    assert(!t.find("no_such_animal", 0, f));
    {  // a cyclic file (a child that points back at the root's data) finishes fast
        auto b = d;
        uint32_t rootData; uint16_t pc;
        std::memcpy(&rootData, &b[12], 4); std::memcpy(&pc, &b[16], 2);
        size_t child0 = (rootData + pc * 9 + 3) & ~3u;
        std::memcpy(&b[child0 + 4], &rootData, 4);
        auto t0 = std::chrono::steady_clock::now();
        HxFurTable t2;
        hx_fur_table_build(b.data(), b.size(), t2);
        assert(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2));
    }
    std::puts("all tests passed");
}
