// Native test of the RTPC reader on the game's global_animal_types.blo (tests/data, not in the public repo).
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "data/rtpc.h"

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
struct Count { int nodes = 0, vv = 0; std::string melan; };
static void visit(const HxRtpcNode& n, void* u) {
    Count* c = (Count*)u;
    c->nodes++;
    const char* cls = hx_rtpc_string(n, 0x1473b179u);
    if (cls && std::strcmp(cls, "SAnimalTypeVisualVariation") == 0) c->vv++;
    if (n.hash == 0x56f73b17u) { const char* k = hx_rtpc_string(n, 0xf336b29fu); c->melan = k ? k : ""; }
}
int main() {
    auto d = load("gat.blo");
    if (d.empty()) { std::puts("SKIP test_rtpc: tests/data/gat.blo missing"); return 0; }
    Count c;
    assert(hx_rtpc_walk(d.data(), d.size(), visit, &c));
    assert(c.nodes == 6570 && c.vv == 1141 && c.melan == "animal_visual_variation_melanistic");
    for (int k = 1; k <= 64; ++k) { Count x; hx_rtpc_walk(d.data(), d.size() * k / 65, visit, &x); }
    // a child pointing back at the root: bounded, no hang
    auto b = d;
    uint32_t rootData;
    std::memcpy(&rootData, &b[12], 4);
    uint16_t pc, cc;
    std::memcpy(&pc, &b[16], 2);
    std::memcpy(&cc, &b[18], 2);
    size_t child0 = (rootData + pc * 9 + 3) & ~3u;
    uint32_t back = rootData;  // make child 0 use the root's data again (a cycle)
    std::memcpy(&b[child0 + 4], &back, 4);
    Count y;
    hx_rtpc_walk(b.data(), b.size(), visit, &y);
    assert(y.nodes <= 100000);
    std::puts("all tests passed");
}
