// Full animal list: World = *ReserveWorld (= AnimalRoot+0x98), AnimalMgr = *(World+0xA8) (104 game reads), then the
// record array found next to it at runtime (hx_find_record_array: begin/end spanning whole 0x310-byte records with the
// validity markers - HunterX found it at +0x1B0/+0x1B8 in one reserve and behind a pointer in another).
#include "game/animals.h"
#include <windows.h>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "core/animal_parse.h"
#include "data/archive.h"
#include "data/furs.h"
#include "core/log.h"
#include "game/game_thread.h"
#include "game/resolve.h"

namespace {
bool rd(uint64_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void*)a, out, n, &got) && got == n;
}
template <class T>
T rdv(uint64_t a) {
    T v{};
    rd(a, &v, sizeof(T));
    return v;
}

std::mutex g_mu;
uint64_t g_mgr = 0;
unsigned g_gen = 0;
HxRecordArray g_arr;
uint64_t g_root = 0;
ULONGLONG g_last_search = 0;
bool g_logged = false;
struct Species { std::string name; int cls; };
std::map<uint64_t, Species> g_species;
std::vector<uint8_t> g_buf;

const Species& species(uint64_t sp) {
    auto it = g_species.find(sp);
    if (it != g_species.end()) return it->second;
    Species s;
    s.name = hx_read_msvc_string(sp + 0x68, rd);  // species data +0x68: std::string name
    s.cls = (int)rdv<uint8_t>(sp + 0x61);         // species data +0x61: class 1..9
    return g_species.emplace(sp, s).first->second;
}
}  // namespace

int hx_api_animals_enum(CotwAnimalFn fn, void* user) {
    if (!fn) return COTW_ERR_ARGS;
    void* wg = hx_game_addr(SIG_ReserveWorld);
    if (!wg) return COTW_ERR_UNAVAILABLE;
    uint64_t world = rdv<uint64_t>((uint64_t)wg);
    if (!world) return COTW_ERR_NOT_IN_RESERVE;
    uint64_t mgr = rdv<uint64_t>(world + 0xA8);
    if (!mgr) return COTW_ERR_NOT_IN_RESERVE;

    std::vector<CotwAnimal> out;
    {
        std::lock_guard<std::mutex> l(g_mu);
        unsigned gen = hx_reserve_gen();
        if (mgr != g_mgr || gen != g_gen) {
            g_mgr = mgr;
            g_gen = gen;
            g_species.clear();
            g_logged = false;
            g_arr = HxRecordArray{};
            g_last_search = 0;
        }
        // Every call reads the array again through the learned path (it can be reallocated); the search (up to two
        // pointers away from the animal manager, then from the world) runs only when that fails, at most once a second.
        bool ok = (g_arr.holder || g_arr.path[0] >= 0) && hx_follow_record_array(g_root, rd, g_arr);
        if (!ok) {
            ULONGLONG now = GetTickCount64();
            if (now - g_last_search < (g_logged ? 5000u : 1000u)) return COTW_ERR_UNAVAILABLE;  // slower after a miss
            g_last_search = now;
            uint64_t roots[2] = {mgr, world};
            const char* names[2] = {"animal manager", "world"};
            for (int r = 0; r < 2 && !ok; ++r) {
                HxRecordArray found;
                // only a block that leads to the game's whole table counts (record -> pool -> table): blocks that only
                // look like animal records (seen while a reserve loads) are skipped, and the search runs again later
                auto whole = [](HxRecordArray& a, void*) { return hx_widen_to_whole_table(rd, a); };
                if (hx_find_record_array(roots[r], rd, found, whole, nullptr)) {
                    g_arr = found;
                    g_root = roots[r];
                    ok = true;
                    hx_log("COTWSDK: animal table found from the %s, path +0x%x / %d / %d, %u slots (%llu ms)", names[r],
                           found.path[0], found.path[1], found.path[2], found.count,
                           (unsigned long long)(GetTickCount64() - now));
                }
            }
            if (!ok) {
                g_arr = HxRecordArray{};
                if (!g_logged) { hx_log("COTWSDK: animal table not found (searched the animal manager and the world)"); g_logged = true; }
                return COTW_ERR_UNAVAILABLE;
            }
        }
        size_t bytes = (size_t)g_arr.count * HX_RECORD_SIZE;
        g_buf.resize(bytes);
        if (!rd(g_arr.begin, g_buf.data(), bytes)) return COTW_ERR_UNAVAILABLE;
        out.reserve(g_arr.count);
        for (uint32_t i = 0; i < g_arr.count; ++i) {
            HxAnimalRaw r;
            if (!hx_parse_record(g_buf.data() + (size_t)i * HX_RECORD_SIZE, HX_RECORD_SIZE, r)) continue;
            const Species& s = species(r.species);
            if (s.name.empty()) continue;
            CotwAnimal a{};
            a.record = g_arr.begin + (uint64_t)i * HX_RECORD_SIZE;
            a.character = r.spawned ? r.character : 0;
            a.id = r.id;
            std::strncpy(a.species, s.name.c_str(), sizeof(a.species) - 1);
            a.cls = s.cls;
            a.female = r.female;
            a.pos = {r.pos[0], r.pos[1], r.pos[2]};
            if (a.character) {  // the record's height can be ~6 m off; the character's position is exact
                float p[3];
                if (rd(a.character + 0x2294, p, sizeof(p))) a.pos = {p[0], p[1], p[2]};
            }
            a.weight_kg = r.kg;
            a.trophy_score = r.score;
            a.health = r.hp;
            a.health_max = r.hpmax;
            a.state = r.state;
            a.fur = r.fur;
            out.push_back(a);
        }
        static unsigned s_logged_gen = 0;
        if (s_logged_gen != gen) {
            s_logged_gen = gen;
            hx_log("COTWSDK: animals: %zu living of %u slots", out.size(), g_arr.count);
        }
    }
    for (auto& a : out)
        if (!fn(&a, user)) break;
    return COTW_OK;
}

// ---------- fur ----------
namespace {
std::mutex g_fur_mu;
int g_fur_state = 0;  // 0 not loaded, 1 ok, -1 failed
HxFurTable g_furs;
void copy_out(char* dst, uint32_t cap, const std::string& s) {
    if (!dst || !cap) return;
    size_t n = s.size() < cap - 1 ? s.size() : cap - 1;
    std::memcpy(dst, s.data(), n);
    dst[n] = 0;
}
}  // namespace

int hx_api_animal_fur(uint64_t record, char* name, uint32_t name_cap, char* key, uint32_t key_cap, int* rarity) {
    copy_out(name, name_cap, "");
    copy_out(key, key_cap, "");
    if (rarity) *rarity = -1;
    {
        // The first call loads the table (~14 MB read). Other threads don't wait for it: they get "unavailable".
        std::unique_lock<std::mutex> l(g_fur_mu, std::try_to_lock);
        if (!l.owns_lock()) return COTW_ERR_UNAVAILABLE;
        if (g_fur_state == 0) {
            try {
                std::vector<uint8_t> blo;
                g_fur_state = hx_data_read("global/global_animal_types.bl::global/global_animal_types.blo", blo) == 0 &&
                                      hx_fur_table_build(blo.data(), blo.size(), g_furs)
                                  ? 1 : -1;
            } catch (...) {
                g_fur_state = -1;  // never retried: no repeated 14 MB reads
            }
            hx_log("COTWSDK: fur names: %s (%zu animal types)", g_fur_state > 0 ? "loaded" : "NOT found in the game data", g_furs.species());
        }
        if (g_fur_state < 0) return COTW_ERR_UNAVAILABLE;
    }
    if (record < 0x10000) return COTW_ERR_ARGS;
    try {
        uint32_t code = 0;
        uint64_t sp = 0;
        if (!rd(record + 0x1B4, &code, 4) || !rd(record + 0x28, &sp, 8) || sp < 0x10000) return COTW_ERR_UNAVAILABLE;
        std::string species = hx_read_msvc_string(sp + 0x68, rd);
        HxFur f;
        if (species.empty() || !g_furs.find(species, code, f)) return COTW_ERR_UNAVAILABLE;
        copy_out(name, name_cap, hx_fur_display_name(f.key, species));
        copy_out(key, key_cap, f.key);
        if (rarity) *rarity = f.rarity;
        return COTW_OK;
    } catch (...) {
        return COTW_ERR_UNAVAILABLE;
    }
}
