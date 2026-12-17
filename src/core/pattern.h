#pragma once
#include <cstddef>
#include <vector>
// "48 8B ?? 05" -> {0x48, 0x8B, -1, 0x05}. Bytes are two hex digits separated by spaces; ? or ?? = any byte.
bool hx_parse_pattern(const char* text, std::vector<int>& bytes);
// Address of the only match in data[0..n), or nullptr if there is none or more than one.
const unsigned char* hx_find_unique(const unsigned char* data, size_t n, const std::vector<int>& pat);
// Number of matches in data[0..n), counting stops at limit. The first match goes to *first (if given).
size_t hx_count_matches(const unsigned char* data, size_t n, const std::vector<int>& pat, size_t limit,
                        const unsigned char** first = nullptr);
