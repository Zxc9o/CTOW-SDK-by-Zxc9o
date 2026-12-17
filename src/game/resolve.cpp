#include "game/resolve.h"
#include <windows.h>
#include <cstring>
#include "core/log.h"
#include "core/pattern.h"

namespace {
struct Row { const char* name; bool rip; const char* pat; int doff, ilen; };
const Row kRows[SIG_COUNT] = {
#define HX_SIG(name, kind, pat, doff, ilen, rva) {#name, std::strcmp(#kind, "RIP") == 0, pat, doff, ilen},
#include "game/sigs.inc"
#undef HX_SIG
};
void* g_addr[SIG_COUNT] = {};
bool g_done = false;
}  // namespace

// The game's exe as it is on disk, mapped as an image (read only, loaded lazily by Windows): its code is the original
// code, before other mods (TheHunterSDK, ...) put hooks (jumps) at the start of functions.
static unsigned char* original_image() {
    static unsigned char* s_img = nullptr;
    static bool s_tried = false;
    if (s_tried) return s_img;
    s_tried = true;
    wchar_t path[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, path, (DWORD)(sizeof(path) / sizeof(path[0])));
    if (!n || n >= sizeof(path) / sizeof(path[0])) return nullptr;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    CloseHandle(f);
    if (!m) return nullptr;
    s_img = (unsigned char*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m);
    if (s_img) hx_log("COTWSDK: original game code mapped for pattern checks");
    return s_img;
}

// Unique match in the executable sections of an image laid out like the game module (same RVAs). Returns its RVA.
static bool scan_image(const unsigned char* img, const std::vector<int>& pat, size_t& rva) {
    auto* nt = (const IMAGE_NT_HEADERS*)(img + ((const IMAGE_DOS_HEADER*)img)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    size_t total = 0;
    const unsigned char* found = nullptr;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections && total < 2; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t len = sec->SizeOfRawData < sec->Misc.VirtualSize || !sec->Misc.VirtualSize ? sec->SizeOfRawData : sec->Misc.VirtualSize;
        const unsigned char* f = nullptr;
        size_t c = hx_count_matches(img + sec->VirtualAddress, len, pat, 2 - total, &f);
        if (c && !found) found = f;
        total += c;
    }
    if (total != 1) return false;
    rva = (size_t)(found - img);
    return true;
}

static void* scan_live(const std::vector<int>& pat, size_t& total_out);

void* hx_scan_exe(const char* text) {
    std::vector<int> pat;
    if (!hx_parse_pattern(text, pat)) return nullptr;
    size_t total = 0;
    void* live = scan_live(pat, total);
    if (total) return live;  // found (or found twice) in the running code
    // Not in the running code: another mod may have hooked that spot. Look in the original code; the address is
    // the same in the running game.
    const unsigned char* img = original_image();
    size_t rva = 0;
    if (img && scan_image(img, pat, rva)) {
        hx_log("COTWSDK: pattern found in the original game code at +0x%zx (that spot is hooked by another mod)", rva);
        return (unsigned char*)GetModuleHandleW(nullptr) + rva;
    }
    return nullptr;
}

static void* scan_live(const std::vector<int>& pat, size_t& total_out) {
    auto* base = (unsigned char*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    const unsigned char* found = nullptr;
    size_t total = 0;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections && total < 2; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t len = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        unsigned char* p = base + sec->VirtualAddress;
        unsigned char* end = p + len;
        while (p < end && total < 2) {
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery(p, &mbi, sizeof(mbi))) break;
            unsigned char* rend = (unsigned char*)mbi.BaseAddress + mbi.RegionSize;
            if (rend > end) rend = end;
            DWORD prot = mbi.Protect & 0xFF;
            bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & PAGE_GUARD) && prot != PAGE_NOACCESS &&
                            prot != PAGE_EXECUTE;
            if (readable) {
                const unsigned char* f = nullptr;
                size_t c = hx_count_matches(p, (size_t)(rend - p), pat, 2 - total, &f);
                if (c && !found) found = f;
                total += c;
            }
            p = rend;
        }
    }
    total_out = total;
    return total == 1 ? (void*)found : nullptr;
}

void hx_game_resolve() {
    if (g_done) return;
    int ok = 0;
    std::string missing;
    for (int i = 0; i < SIG_COUNT; ++i) {
        const Row& r = kRows[i];
        unsigned char* m = (unsigned char*)hx_scan_exe(r.pat);
        if (m && r.rip) {
            int32_t disp;
            std::memcpy(&disp, m + r.doff, 4);
            m = m + r.ilen + disp;
        }
        g_addr[i] = m;
        if (m) ++ok;
        else missing += std::string(missing.empty() ? "" : ", ") + r.name;
    }
    g_done = true;
    hx_log("COTWSDK: game check (tested on build " COTWSDK_TESTED_BUILD "): %d/%d ok%s%s", ok, (int)SIG_COUNT,
           missing.empty() ? "" : ", missing: ", missing.c_str());
}

void* hx_game_addr(HxSigId id) { return (id >= 0 && id < SIG_COUNT) ? g_addr[id] : nullptr; }

std::vector<std::pair<std::string, bool>> hx_game_check() {
    std::vector<std::pair<std::string, bool>> v;
    for (int i = 0; i < SIG_COUNT; ++i) v.push_back({kRows[i].name, g_addr[i] != nullptr});
    return v;
}

int hx_game_sig_by_name(const char* name) {
    if (!name) return -1;
    for (int i = 0; i < SIG_COUNT; ++i)
        if (std::strcmp(kRows[i].name, name) == 0) return i;
    return -1;
}
