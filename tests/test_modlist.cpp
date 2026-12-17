#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "core/modlist.h"

namespace fs = std::filesystem;

static void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}

static void test_parse() {
    HxModInfo m;
    std::string err;
    assert(hx_parse_mod_json(R"({"id":"hello","name":"Hello","version":"1.0.0","author":"Zxc9o","dll":"hello.dll","api":1})", m, err));
    assert(m.id == "hello" && m.name == "Hello" && m.version == "1.0.0" && m.author == "Zxc9o" && m.dll == "hello.dll" && m.api == 1);
    // BOM, CRLF, unknown + nested fields, escapes
    HxModInfo b;
    assert(hx_parse_mod_json("\xEF\xBB\xBF{\r\n \"id\": \"b\",\r\n \"extra\": {\"x\": [1, {\"y\": 2}]},\r\n \"name\": \"Say \\\"hi\\\"\",\r\n \"dll\": \"b.dll\"\r\n}", b, err));
    assert(b.id == "b" && b.name == "Say \"hi\"" && b.dll == "b.dll" && b.api == 1);
    HxModInfo c;
    assert(!hx_parse_mod_json(R"({"name":"x","dll":"x.dll"})", c, err) && err.find("id") != std::string::npos);
    assert(!hx_parse_mod_json(R"({"id":"x"})", c, err) && err.find("dll") != std::string::npos);
    assert(!hx_parse_mod_json("not json", c, err));
    assert(!hx_parse_mod_json(R"({"id":"../evil","dll":"x.dll"})", c, err));  // id = folder-safe name only
    assert(!hx_parse_mod_json(R"({"id":"x","dll":"..\\..\\x.dll"})", c, err));  // dll must be inside the mod folder
}

static void test_scan() {
    fs::path root = fs::temp_directory_path() / "cotwsdk_mods_test";
    fs::remove_all(root);
    assert(hx_scan_mods(root, 1).ok.empty());  // missing root: no throw
    write(root / "zeta" / "mod.json", R"({"id":"zeta","dll":"z.dll"})");
    write(root / "zeta" / "z.dll", "MZ");
    write(root / "alpha" / "mod.json", R"({"id":"alpha","dll":"a.dll"})");
    write(root / "alpha" / "a.dll", "MZ");
    write(root / "copy" / "mod.json", R"({"id":"alpha","dll":"a.dll"})");
    write(root / "copy" / "a.dll", "MZ");
    write(root / "upper" / "mod.json", R"({"id":"ALPHA","dll":"a.dll"})");
    write(root / "upper" / "a.dll", "MZ");
    write(root / "newer" / "mod.json", R"({"id":"newer","dll":"n.dll","api":2})");
    write(root / "newer" / "n.dll", "MZ");
    write(root / "nodll" / "mod.json", R"({"id":"nodll","dll":"missing.dll"})");
    write(root / "nojson" / "x.dll", "MZ");
    HxModScan s = hx_scan_mods(root, 1);
    assert(s.ok.size() == 2 && s.ok[0].id == "alpha" && s.ok[1].id == "zeta");
    assert(s.ok[0].dir == root / "alpha");
    auto reason = [&](const std::string& folder) {
        for (auto& k : s.skipped) if (k.first == folder) return k.second;
        return std::string();
    };
    assert(reason("copy").find("duplicate id") != std::string::npos);
    assert(reason("upper").find("duplicate id") != std::string::npos);  // ids are case-insensitive (Windows folders)
    assert(reason("newer").find("needs COTW SDK API 2") != std::string::npos);
    assert(reason("nodll").find("dll not found") != std::string::npos);
    assert(reason("nojson").find("no mod.json") != std::string::npos);
    fs::remove_all(root);
}

int main() {
    test_parse();
    test_scan();
    std::puts("all tests passed");
    return 0;
}
