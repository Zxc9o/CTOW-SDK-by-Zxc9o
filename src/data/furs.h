#pragma once
// Fur variations from the game's animal type data (global/global_animal_types.blo, RTPC).
// An animal's fur code (record +0x1B4) is the index (property 0x73ead679) of a SAnimalTypeVisualVariation under the
// CAnimalType whose name (property 0xd31ab684) is the species name (confirmed in game, Phase 4b Task 1).
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
struct HxFur {
    std::string key;  // "animal_visual_variation_dark_brown"
    int rarity = -1;  // property 0xc82af7b4: 0 common, 2 rare, 3 very rare (as seen in the data)
};
class HxFurTable {
public:
    bool find(const std::string& species, uint32_t code, HxFur& out) const;
    size_t species() const { return m_.size(); }
    std::map<std::string, std::map<uint32_t, HxFur>> m_;
};
bool hx_fur_table_build(const uint8_t* blo, size_t n, HxFurTable& out);
// "animal_visual_variation_great_one_black_bear_fabled_glacier" + "black_bear" -> "Great One Fabled Glacier"
std::string hx_fur_display_name(const std::string& key, const std::string& species);
