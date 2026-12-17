#pragma once
#include "cotwsdk.h"
int hx_api_animals_enum(CotwAnimalFn fn, void* user);
int hx_api_animal_fur(uint64_t record, char* name, uint32_t name_cap, char* key, uint32_t key_cap, int* rarity);
