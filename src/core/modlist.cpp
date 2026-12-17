#include "core/modlist.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace {
struct Reader {
    const std::string& s;
    size_t i = 0;
    void ws() { while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool str(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\') {
                if (i >= s.size()) return false;
                char e = s[i++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': out += '?'; i = std::min(s.size(), i + 4); break;  // not needed in mod.json
                    default: out += e;
                }
            } else {
                out += c;
            }
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    // Any value; strings/integers returned as text, others skipped (balanced).
    bool value(std::string& out, bool& is_text) {
        ws();
        is_text = false;
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '"') { is_text = true; return str(out); }
        if (c == '{' || c == '[') {
            int depth = 0;
            while (i < s.size()) {
                char d = s[i];
                if (d == '"') { std::string tmp; if (!str(tmp)) return false; continue; }
                if (d == '{' || d == '[') ++depth;
                if (d == '}' || d == ']') { --depth; if (depth == 0) { ++i; return true; } }
                ++i;
            }
            return false;
        }
        size_t b = i;
        while (i < s.size() && s[i] != ',' && s[i] != '}' && !std::isspace((unsigned char)s[i])) ++i;
        out = s.substr(b, i - b);
        is_text = !out.empty() && (std::isdigit((unsigned char)out[0]) || out[0] == '-');
        return !out.empty();
    }
};

bool safe_name(const std::string& n) {
    if (n.empty() || n.size() > 64) return false;
    for (char c : n)
        if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) return false;
    return n != "." && n != "..";
}
}  // namespace

bool hx_parse_mod_json(const std::string& text_in, HxModInfo& out, std::string& err) {
    std::string text = text_in;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text.erase(0, 3);
    Reader r{text};
    std::map<std::string, std::string> f;
    if (!r.eat('{')) { err = "not a JSON object"; return false; }
    if (!r.eat('}')) {
        do {
            std::string k, v;
            bool is_text;
            if (!r.str(k) || !r.eat(':') || !r.value(v, is_text)) { err = "bad JSON"; return false; }
            if (is_text) f[k] = v;
        } while (r.eat(','));
        if (!r.eat('}')) { err = "bad JSON"; return false; }
    }
    HxModInfo m;
    m.id = f["id"];
    m.dll = f["dll"];
    m.name = f.count("name") ? f["name"] : m.id;
    m.version = f["version"];
    m.author = f["author"];
    if (f.count("api")) {
        try { m.api = std::stoi(f["api"]); } catch (...) { err = "\"api\" is not a number"; return false; }
    }
    if (m.id.empty()) { err = "missing \"id\""; return false; }
    if (!safe_name(m.id)) { err = "\"id\" may only use letters, digits, _ - ."; return false; }
    if (m.dll.empty()) { err = "missing \"dll\""; return false; }
    if (!safe_name(m.dll)) { err = "\"dll\" must be a file name inside the mod folder"; return false; }
    m.dir = out.dir;
    out = m;
    return true;
}

HxModScan hx_scan_mods(const fs::path& root, int sdk_api) {
    HxModScan res;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return res;
    std::vector<fs::path> dirs;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    std::vector<HxModInfo> found;
    for (auto& d : dirs) {
        std::string folder = d.filename().u8string();  // never throws on odd names (string() can)
        fs::path mj = d / "mod.json";
        if (!fs::is_regular_file(mj, ec)) { res.skipped.push_back({folder, "no mod.json"}); continue; }
        std::ifstream f(mj, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        HxModInfo m;
        std::string err;
        if (!hx_parse_mod_json(ss.str(), m, err)) { res.skipped.push_back({folder, "mod.json: " + err}); continue; }
        m.dir = d;
        if (m.api > sdk_api) {
            res.skipped.push_back({folder, "needs COTW SDK API " + std::to_string(m.api) + " (this SDK has " +
                                               std::to_string(sdk_api) + ") - update the COTW SDK"});
            continue;
        }
        if (!fs::is_regular_file(d / m.dll, ec)) { res.skipped.push_back({folder, "dll not found: " + m.dll}); continue; }
        found.push_back(m);
    }
    // duplicate ids: the first folder (alphabetical) wins
    std::set<std::string> seen;  // case-insensitive: Windows folders and DLL names are
    for (auto& m : found) {
        std::string key = m.id;
        for (auto& c : key) c = (char)std::tolower((unsigned char)c);
        if (!seen.insert(key).second) {
            res.skipped.push_back({m.dir.filename().u8string(), "duplicate id \"" + m.id + "\""});
            continue;
        }
        res.ok.push_back(m);
    }
    std::sort(res.ok.begin(), res.ok.end(), [](const HxModInfo& a, const HxModInfo& b) { return a.id < b.id; });
    return res;
}
