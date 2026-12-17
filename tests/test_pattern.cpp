#include <cassert>
#include <cstdio>
#include <vector>
#include "core/pattern.h"

int main() {
    std::vector<int> p;
    assert(hx_parse_pattern("48 8B ?? 05", p) && p == (std::vector<int>{0x48, 0x8B, -1, 0x05}));
    assert(hx_parse_pattern("  48   8b ?  05 ", p) && p == (std::vector<int>{0x48, 0x8B, -1, 0x05}));
    assert(!hx_parse_pattern("4G", p));
    assert(!hx_parse_pattern("", p));
    assert(!hx_parse_pattern("   ", p));
    assert(!hx_parse_pattern("488B", p));  // bytes must be separated
    const unsigned char d[] = {0x00, 0x48, 0x8B, 0x11, 0x05, 0x90, 0x48, 0x8B, 0x22, 0x06};
    hx_parse_pattern("48 8B ?? 05", p);
    assert(hx_find_unique(d, sizeof(d), p) == d + 1);
    hx_parse_pattern("48 8B", p);
    assert(hx_find_unique(d, sizeof(d), p) == nullptr);  // two matches = ambiguous
    hx_parse_pattern("?? 48 8B ?? 05", p);
    assert(hx_find_unique(d, sizeof(d), p) == d);  // wildcard first
    hx_parse_pattern("22 06 ??", p);
    assert(hx_find_unique(d, sizeof(d), p) == nullptr);  // would run past the end
    hx_parse_pattern("8B 22 ??", p);
    assert(hx_find_unique(d, sizeof(d), p) == d + 7);  // wildcard last, fits
    std::vector<int> big(20, 0x00);
    assert(hx_find_unique(d, sizeof(d), big) == nullptr);  // longer than buffer
    // counting (used across several exe sections): stops at the limit
    hx_parse_pattern("48 8B", p);
    assert(hx_count_matches(d, sizeof(d), p, 5) == 2);
    assert(hx_count_matches(d, sizeof(d), p, 1) == 1);
    hx_parse_pattern("FF FF", p);
    assert(hx_count_matches(d, sizeof(d), p, 5) == 0);
    std::puts("all tests passed");
    return 0;
}
