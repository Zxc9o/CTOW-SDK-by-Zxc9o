// Native test of the game-data readers on real samples from the user's game (tests/data, not in the public repo).
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "data/formats.h"
#include "miniz.h"

static std::vector<uint8_t> load(const char* name) {
    std::string p = std::string("tests/data/") + name;
    std::vector<uint8_t> v;
    if (FILE* f = std::fopen(p.c_str(), "rb")) {
        uint8_t b[65536];
        size_t n;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
        std::fclose(f);
    }
    return v;
}

static std::vector<uint8_t> ammotunec(const std::vector<uint8_t>& ee, const char* inner) {
    std::vector<uint8_t> sarc;
    assert(hx_aaf_unpack(ee.data(), ee.size(), sarc));
    size_t off = 0, len = 0;
    assert(hx_sarc_find(sarc.data(), sarc.size(), inner, off, len));
    return std::vector<uint8_t>(sarc.begin() + off, sarc.begin() + off + len);
}

static void classes(const std::vector<uint8_t>& a, std::vector<int> want, double range) {
    double v = 0;
    uint32_t n = 0;
    assert(hx_adf_query(a.data(), a.size(), "ammunition_class", nullptr, &n) == 1 && n == want.size());
    for (uint32_t i = 0; i < n; ++i) {
        char q[64];
        std::snprintf(q, sizeof q, "ammunition_class[%u].level", i);
        assert(hx_adf_query(a.data(), a.size(), q, &v, nullptr) == 0 && (int)v == want[i]);
    }
    assert(hx_adf_query(a.data(), a.size(), "max_range", &v, nullptr) == 0 && v == range);
    assert(hx_adf_query(a.data(), a.size(), "no_such_field", &v, nullptr) < 0);
    assert(hx_adf_query(a.data(), a.size(), "ammunition_class[99].level", &v, nullptr) < 0);
    assert(hx_adf_query(a.data(), a.size(), "tracer_settings.color.green", &v, nullptr) == 0);
}

int main() {
    auto tab = load("game35.tab"), ee = load("ammo243.ee");
    if (tab.empty() || ee.empty()) {
        std::puts("SKIP test_formats: tests/data samples missing (they come from the game, not from the repo)");
        return 0;
    }
    // TAB
    std::vector<HxTabEntry> t;
    assert(hx_tab_parse(tab.data(), tab.size(), t) && t.size() == (tab.size() - 12) / 12);
    uint32_t h243 = hx_hashlittle("editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_243_pt_01.ee");
    bool hit = false;
    for (auto& e : t)
        if (e.hash == h243) { hit = true; assert(e.offset == 823230464u && e.size == 1728u); }
    assert(hit);
    assert(!hx_tab_parse(tab.data(), 11, t));
    // AAF + SARC
    std::vector<uint8_t> sarc;
    assert(hx_aaf_unpack(ee.data(), ee.size(), sarc) && sarc.size() == 4072);
    assert(sarc[0] == 4 && std::memcmp(&sarc[4], "SARC", 4) == 0);
    size_t off = 0, len = 0;
    const char* in243 = "editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_243_pt_01.ammotunec";
    assert(hx_sarc_find(sarc.data(), sarc.size(), in243, off, len) && off == 296 && len == 2346);
    assert(!hx_sarc_find(sarc.data(), sarc.size(), "nope.bin", off, len));
    // ADF
    classes(ammotunec(ee, in243), {2, 3, 4, 5, 6}, 1000);
    classes(ammotunec(load("bow600.ee"), "editor/entities/hp_weapons/ammunition/bows/equipment_ammo_bh_bow_arrow_600gr_01.ammotunec"), {7, 8, 9}, 250);
    classes(ammotunec(load("ammo300wby.ee"), "editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_300wby_pt_01.ammotunec"), {7, 8, 9}, 1000);
    classes(ammotunec(load("ammo93x74r.ee"), "editor/entities/hp_weapons/ammunition/rifles/equipment_ammo_93x74r_sp_01.ammotunec"), {5, 6, 7, 8, 9}, 1000);

    // multi-chunk AAF (built here: the samples all have one chunk)
    {
        std::vector<uint8_t> src(100000);
        for (size_t i = 0; i < src.size(); ++i) src[i] = (uint8_t)(i * 7 + i / 300);
        const size_t CH = 65536;
        std::vector<uint8_t> aaf(0x30, 0);
        std::memcpy(aaf.data(), "AAF\0", 4);
        aaf[4] = 1;
        std::memcpy(aaf.data() + 8, "AVALANCHEARCHIVEFORMATISCOOL", 28);
        uint32_t total = (uint32_t)src.size(), chunk = CH, count = 2;
        std::memcpy(&aaf[0x24], &total, 4); std::memcpy(&aaf[0x28], &chunk, 4); std::memcpy(&aaf[0x2C], &count, 4);
        for (size_t at = 0; at < src.size(); at += CH) {
            size_t n = std::min(CH, src.size() - at), cl = 0;
            void* c = tdefl_compress_mem_to_heap(&src[at], n, &cl, 0);  // raw deflate
            uint32_t hdr[3] = {(uint32_t)cl, (uint32_t)n, (uint32_t)(16 + cl)};
            size_t p = aaf.size();
            aaf.resize(p + 16 + cl);
            std::memcpy(&aaf[p], hdr, 12); std::memcpy(&aaf[p + 12], "EWAM", 4); std::memcpy(&aaf[p + 16], c, cl);
            mz_free(c);
        }
        std::vector<uint8_t> out;
        assert(hx_aaf_unpack(aaf.data(), aaf.size(), out) && out == src);
        std::vector<uint8_t> bad = aaf;
        std::memcpy(&bad[0x30 + 12], "XXXX", 4);
        assert(!hx_aaf_unpack(bad.data(), bad.size(), out));
    }
    // a stored chunk (compressed size == uncompressed size: raw bytes, not deflate)
    {
        std::vector<uint8_t> raw(5000);
        for (size_t i = 0; i < raw.size(); ++i) raw[i] = (uint8_t)(i * 131 + 7);
        std::vector<uint8_t> aaf(0x30, 0);
        std::memcpy(aaf.data(), "AAF\0", 4);
        aaf[4] = 1;
        std::memcpy(aaf.data() + 8, "AVALANCHEARCHIVEFORMATISCOOL", 28);
        uint32_t total = 5000, chunk = 65536, count = 1, hdr[3] = {5000, 5000, 16 + 5000};
        std::memcpy(&aaf[0x24], &total, 4); std::memcpy(&aaf[0x28], &chunk, 4); std::memcpy(&aaf[0x2C], &count, 4);
        aaf.resize(0x30 + 16 + 5000);
        std::memcpy(&aaf[0x30], hdr, 12); std::memcpy(&aaf[0x3C], "EWAM", 4); std::memcpy(&aaf[0x40], raw.data(), 5000);
        std::vector<uint8_t> out;
        assert(hx_aaf_unpack(aaf.data(), aaf.size(), out) && out == raw);
    }
    // a SARC entry with offset 0 lives outside the container: not returned as this container's bytes
    {
        auto s2 = sarc;
        size_t o2 = 0, l2 = 0;
        // the .ammotunec entry's offset field sits right after its name; set it to 0
        const char* nm = in243;
        size_t pos = 0;
        for (size_t i = 0; i + std::strlen(nm) < s2.size(); ++i)
            if (std::memcmp(&s2[i], nm, std::strlen(nm)) == 0) { pos = i; break; }
        uint32_t nl;
        std::memcpy(&nl, &s2[pos - 4], 4);
        uint32_t zero = 0;
        std::memcpy(&s2[pos + nl], &zero, 4);
        assert(!hx_sarc_find(s2.data(), s2.size(), in243, o2, l2));
        bool ext = false;
        assert(hx_sarc_has_external(s2.data(), s2.size(), in243, ext) && ext);
    }
    // every cut of every sample: no crash, and a cut AAF never unpacks
    for (const char* n : {"ammo243.ee", "bow600.ee", "ammo300wby.ee", "ammo93x74r.ee"}) {
        auto full = load(n);
        for (int k = 1; k <= 64; ++k) {
            size_t cut = full.size() * k / 65;
            std::vector<uint8_t> o;
            assert(!hx_aaf_unpack(full.data(), cut, o));
        }
    }
    {
        auto a = ammotunec(ee, in243);
        double v;
        uint32_t c;
        for (int k = 1; k <= 64; ++k) {
            size_t cut = a.size() * k / 65;
            hx_adf_query(a.data(), cut, "ammunition_class[3].level", &v, &c);  // any result, no crash
            hx_adf_query(a.data(), cut, "tracer_settings.color.blue", &v, &c);
        }
        auto s = sarc;
        for (int k = 1; k <= 64; ++k) hx_sarc_find(s.data(), s.size() * k / 65, in243, off, len);
        // self-referencing struct member: depth limit, not a hang
        auto b = a;
        // typedef 2 (AmmunitionClass) member "level" type -> AmmunitionClass itself
        uint32_t self = 4052417230u, u8h = 0x0ca2821d;
        for (size_t i = 0; i + 4 <= b.size(); ++i)
            if (std::memcmp(&b[i], &u8h, 4) == 0 && i > 320 && i < 0x678) { std::memcpy(&b[i], &self, 4); }
        int r = hx_adf_query(b.data(), b.size(), "ammunition_class[0].level.level.level.level.level.level.level.level.level.level.level.level.level.level.level.level.level.level", &v, &c);
        assert(r < 0);
    }
    std::puts("all tests passed");
    return 0;
}
