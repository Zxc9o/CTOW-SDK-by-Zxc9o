// Reading the game's files: loose files in the game folder first (as the game does), then archives_win64\gameN.tab/.arc.
// Read only. The index of every archive is built once, on first use.
#include "data/archive.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/log.h"
#include "data/formats.h"

namespace {
struct Loc {
    uint16_t arc;
    uint32_t off, size;
};
std::mutex g_mu;
bool g_indexed = false;
std::wstring g_root;  // game folder, with trailing backslash
std::unordered_map<uint32_t, Loc> g_index;
struct Handle { uint16_t arc; HANDLE h; };
std::vector<Handle> g_handles;  // small cache of open .arc files (most recent last)

std::wstring game_root() {
    wchar_t p[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, p, (DWORD)(sizeof(p) / sizeof(p[0])));
    std::wstring s(p, n);
    size_t k = s.find_last_of(L"\\/");
    return k == std::wstring::npos ? L"" : s.substr(0, k + 1);
}

bool read_whole(const std::wstring& path, std::vector<uint8_t>& out, size_t limit) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart >= 0 && (uint64_t)sz.QuadPart <= limit;
    if (ok) {
        out.resize((size_t)sz.QuadPart);
        DWORD got = 0;
        ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
    }
    CloseHandle(h);
    return ok;
}

void build_index() {  // g_mu held
    if (g_indexed) return;
    g_indexed = true;
    g_root = game_root();
    std::vector<std::pair<int, std::wstring>> tabs;
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((g_root + L"archives_win64\\game*.tab").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            int num = _wtoi(fd.cFileName + 4);
            if (num >= 0 && num < 65535) tabs.push_back({num, fd.cFileName});
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    std::sort(tabs.begin(), tabs.end());
    size_t dups = 0, files = 0;
    std::vector<uint8_t> buf;
    std::vector<HxTabEntry> ents;
    for (auto& t : tabs) {
        if (!read_whole(g_root + L"archives_win64\\" + t.second, buf, 64u << 20) || !hx_tab_parse(buf.data(), buf.size(), ents))
            continue;
        for (auto& e : ents) {
            auto r = g_index.insert({e.hash, {(uint16_t)t.first, e.offset, e.size}});
            if (!r.second) {  // in two archives: the higher game number wins (newer data)
                r.first->second = {(uint16_t)t.first, e.offset, e.size};
                ++dups;
            }
            ++files;
        }
    }
    hx_log("COTWSDK: game data: %zu archives, %zu files indexed (%zu paths in two archives: the newer one is used)",
           tabs.size(), g_index.size(), dups);
    (void)files;
}

HANDLE arc_handle(uint16_t arc) {  // g_mu held
    for (size_t i = 0; i < g_handles.size(); ++i)
        if (g_handles[i].arc == arc) {
            Handle h = g_handles[i];
            g_handles.erase(g_handles.begin() + i);
            g_handles.push_back(h);
            return h.h;
        }
    std::wstring p = g_root + L"archives_win64\\game" + std::to_wstring(arc) + L".arc";
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    if (g_handles.size() >= 8) {
        CloseHandle(g_handles.front().h);
        g_handles.erase(g_handles.begin());
    }
    g_handles.push_back({arc, h});
    return h;
}

// One stored file (archive or loose), as stored.
bool read_stored(const std::string& path, std::vector<uint8_t>& out) {
    std::lock_guard<std::mutex> l(g_mu);
    build_index();
    std::wstring loose = g_root;
    for (char c : path) loose += (wchar_t)(c == '/' ? L'\\' : (unsigned char)c);
    if (GetFileAttributesW(loose.c_str()) != INVALID_FILE_ATTRIBUTES && read_whole(loose, out, 256u << 20)) return true;
    auto it = g_index.find(hx_hashlittle(path.c_str()));
    if (it == g_index.end()) return false;
    HANDLE h = arc_handle(it->second.arc);
    if (!h) return false;
    out.resize(it->second.size);
    OVERLAPPED ov{};
    ov.Offset = it->second.off;
    DWORD got = 0;
    return out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, &ov) && got == out.size());
}
}  // namespace

std::string hx_data_normalize(const char* path) {
    std::string s(path ? path : "");
    for (char& c : s) c = c == '\\' ? '/' : (char)std::tolower((unsigned char)c);
    return s;
}

int hx_data_read(const char* path, std::vector<uint8_t>& out) {
    std::string p = hx_data_normalize(path);
    if (p.empty() || p[0] == '/' || (p.size() > 1 && p[1] == ':') || p.find(':') != std::string::npos && p.find("::") == std::string::npos ||
        p.find("../") != std::string::npos || p.find("/..") != std::string::npos)
        return -1;  // archive paths only (relative, no drive, no ..)
    std::vector<std::string> parts;
    for (size_t at = 0;;) {
        size_t k = p.find("::", at);
        parts.push_back(p.substr(at, k == std::string::npos ? std::string::npos : k - at));
        if (k == std::string::npos) break;
        at = k + 2;
    }
    if (!read_stored(parts[0], out)) return -2;
    for (size_t i = 1; i < parts.size(); ++i) {
        if (hx_is_aaf(out.data(), out.size())) {
            std::vector<uint8_t> un;
            if (!hx_aaf_unpack(out.data(), out.size(), un)) return -3;
            out.swap(un);
        }
        size_t off = 0, len = 0;
        if (!hx_sarc_find(out.data(), out.size(), parts[i].c_str(), off, len)) {
            bool external = false;  // listed but kept outside: the inner name is a full archive path
            if (hx_sarc_has_external(out.data(), out.size(), parts[i].c_str(), external) && external &&
                read_stored(parts[i], out))
                continue;
            return -2;
        }
        std::vector<uint8_t> inner(out.begin() + off, out.begin() + off + len);
        out.swap(inner);
    }
    return 0;
}
