#pragma once
#include <cstdint>
#include <string>
#include <vector>
// Lower case, "/" separators.
std::string hx_data_normalize(const char* path);
// "a.ee::inner.file" (any depth). 0 ok, -1 bad path, -2 not found, -3 damaged container.
int hx_data_read(const char* path, std::vector<uint8_t>& out);
