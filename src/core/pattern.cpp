#include "core/pattern.h"
#include <cctype>
#include <cstring>
#include <string>

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)std::tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool hx_parse_pattern(const char* text, std::vector<int>& bytes) {
    bytes.clear();
    if (!text) return false;
    const char* p = text;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        const char* b = p;
        while (*p && *p != ' ') ++p;
        std::string tok(b, p - b);
        if (tok == "?" || tok == "??") { bytes.push_back(-1); continue; }
        if (tok.size() != 2 || hexval(tok[0]) < 0 || hexval(tok[1]) < 0) { bytes.clear(); return false; }
        bytes.push_back(hexval(tok[0]) * 16 + hexval(tok[1]));
    }
    return !bytes.empty();
}

size_t hx_count_matches(const unsigned char* data, size_t n, const std::vector<int>& pat, size_t limit,
                        const unsigned char** first) {
    size_t m = pat.size(), count = 0;
    if (first) *first = nullptr;
    if (!data || m == 0 || m > n) return 0;
    for (size_t i = 0; i + m <= n && count < limit; ++i) {
        size_t k = 0;
        while (k < m && (pat[k] < 0 || data[i + k] == (unsigned char)pat[k])) ++k;
        if (k == m) {
            if (count == 0 && first) *first = data + i;
            ++count;
        }
    }
    return count;
}

const unsigned char* hx_find_unique(const unsigned char* data, size_t n, const std::vector<int>& pat) {
    const unsigned char* f = nullptr;
    return hx_count_matches(data, n, pat, 2, &f) == 1 ? f : nullptr;
}
