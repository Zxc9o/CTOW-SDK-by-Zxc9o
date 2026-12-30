#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "core/animal_parse.h"

// fake process memory
static std::map<uint64_t, std::vector<uint8_t>> mem;
static bool rd(uint64_t a, void* out, size_t n) {
    for (auto& kv : mem)
        if (a >= kv.first && a + n <= kv.first + kv.second.size()) { std::memcpy(out, kv.second.data() + (a - kv.first), n); return true; }
    return false;
}
template <class T> static void put(std::vector<uint8_t>& b, size_t off, T v) { std::memcpy(b.data() + off, &v, sizeof(T)); }

static std::vector<uint8_t> make_record(uint64_t species, uint32_t sexbits, uint8_t state) {
    std::vector<uint8_t> r(HX_RECORD_SIZE, 0);
    put<uint64_t>(r, 0x28, species);
    put<uint32_t>(r, 0x118, 7);
    put<uint32_t>(r, 0x120, 8);
    put<uint32_t>(r, 0xCC, 4242);
    put<uint32_t>(r, 0xD4, sexbits);
    r[0xE0] = state;
    put<float>(r, 0x148, 100.f); put<float>(r, 0x14C, 200.f); put<float>(r, 0x150, 300.f);
    put<float>(r, 0x178, 150.f); put<float>(r, 0x17C, 120.f);
    put<float>(r, 0x19C, 85.5f); put<float>(r, 0x1A0, 210.f);
    put<int32_t>(r, 0x1B4, 3);
    return r;
}

static void test_record() {
    HxAnimalRaw a;
    auto r = make_record(0x50000, 0x88 | 2, 1);  // female, not spawned
    assert(hx_parse_record(r.data(), r.size(), a));
    assert(a.species == 0x50000 && a.id == 4242 && a.female && !a.spawned && a.fur == 3);
    assert(a.pos[1] == 200.f && a.kg == 85.5f && a.score == 210.f && a.hp == 120.f && a.hpmax == 150.f);
    auto m = make_record(0x50000, 0x88 | 1 | 4, 1);  // male, spawned
    put<uint64_t>(m, 0x00, 0x90000);
    assert(hx_parse_record(m.data(), m.size(), a) && !a.female && a.spawned && a.character == 0x90000);
    auto c = make_record(0x50000, 0x88 | 1, 1);  // character set but flag bit 2 clear: still spawned (bit unreliable)
    put<uint64_t>(c, 0x00, 0x90000);
    assert(hx_parse_record(c.data(), c.size(), a) && a.spawned);
    auto nc = make_record(0x50000, 0x88 | 1 | 4, 1);  // bit 2 set, no character: not spawned
    assert(hx_parse_record(nc.data(), nc.size(), a) && !a.spawned);
    auto bird = make_record(0x50000, 1, 1); put<uint64_t>(bird, 0x20, 0x1234);
    assert(!hx_parse_record(bird.data(), bird.size(), a));            // decorative flock bird: no group
    put<uint64_t>(bird, 0x38, 0x5678);
    assert(hx_parse_record(bird.data(), bird.size(), a));             // huntable duck/goose (log 2026-12-31: 796 mallards)
    put<float>(bird, 0x17C, 0.f);
    assert(!hx_parse_record(bird.data(), bird.size(), a));            // no health
    for (uint8_t st : {7, 8, 9}) { auto d = make_record(0x50000, 1, st); assert(!hx_parse_record(d.data(), d.size(), a)); }
    auto gone = make_record(0x50000, 1 | 0x200, 1);
    assert(!hx_parse_record(gone.data(), gone.size(), a));            // removal pending
    auto nosp = make_record(0, 1, 1);
    assert(!hx_parse_record(nosp.data(), nosp.size(), a));
    auto bad = make_record(0x50000, 1, 1); put<uint32_t>(bad, 0x118, 0);
    assert(!hx_parse_record(bad.data(), bad.size(), a));              // empty slot (markers)
    auto nan = make_record(0x50000, 1, 1); put<float>(nan, 0x14C, 0.0f / 0.0f);
    assert(!hx_parse_record(nan.data(), nan.size(), a));
    assert(!hx_parse_record(r.data(), 0x100, a));                     // short buffer
}

static void test_string() {
    // inline (<16 chars): bytes at +0, size +0x10, capacity +0x18 = 15
    std::vector<uint8_t> s(32, 0);
    std::memcpy(s.data(), "wild_boar", 9); put<uint64_t>(s, 16, 9); put<uint64_t>(s, 24, 15);
    mem[0x7000] = s;
    assert(hx_read_msvc_string(0x7000, rd) == "wild_boar");
    // heap: pointer at +0
    std::vector<uint8_t> h(32, 0), txt(64, 0);
    std::memcpy(txt.data(), "red_deer_great_one_x", 20);
    mem[0x71000] = txt;
    put<uint64_t>(h, 0, 0x71000); put<uint64_t>(h, 16, 20); put<uint64_t>(h, 24, 31);
    mem[0x7200] = h;
    assert(hx_read_msvc_string(0x7200, rd) == "red_deer_great_one_x");
    std::vector<uint8_t> g(32, 0); put<uint64_t>(g, 16, 5000); put<uint64_t>(g, 24, 6000);
    mem[0x7300] = g;
    assert(hx_read_msvc_string(0x7300, rd).empty());                 // garbage size
    assert(hx_read_msvc_string(0xDEAD0000, rd).empty());             // unreadable
}

static void test_find_array() {
    // records block of 40 slots, first one valid
    std::vector<uint8_t> block(40 * HX_RECORD_SIZE, 0);
    auto r0 = make_record(0x50000, 1, 1);
    std::memcpy(block.data(), r0.data(), r0.size());
    mem[0x100000] = block;
    // manager: some noise pairs first, then begin/end at +0x1B0/+0x1B8
    std::vector<uint8_t> mgr(0x400, 0);
    put<uint64_t>(mgr, 0x40, 0x100000); put<uint64_t>(mgr, 0x48, 0x100000 + 7);   // not a multiple of 0x310
    put<uint64_t>(mgr, 0x1B0, 0x100000); put<uint64_t>(mgr, 0x1B8, 0x100000 + 40 * HX_RECORD_SIZE);
    mem[0x200000] = mgr;
    HxRecordArray arr;
    assert(hx_find_record_array(0x200000, rd, arr) && arr.begin == 0x100000 && arr.count == 40 && arr.at == 0x1B0);
    // second holder kind: pointer to {begin, end}
    std::vector<uint8_t> mgr2(0x400, 0), holder(16, 0);
    put<uint64_t>(holder, 0, 0x100000); put<uint64_t>(holder, 8, 0x100000 + 40 * HX_RECORD_SIZE);
    mem[0x300000] = holder;
    put<uint64_t>(mgr2, 0x38, 0x300000);
    mem[0x400000] = mgr2;
    assert(hx_find_record_array(0x400000, rd, arr) && arr.begin == 0x100000 && arr.count == 40);
    // nothing valid
    std::vector<uint8_t> empty(0x400, 0);
    mem[0x5000000] = empty;
    assert(!hx_find_record_array(0x5000000, rd, arr));
    // slot 0 empty (animal removed), slot 5 valid: still found
    std::vector<uint8_t> block2(40 * HX_RECORD_SIZE, 0);
    std::memcpy(block2.data() + 5 * HX_RECORD_SIZE, r0.data(), r0.size());
    mem[0x6000000] = block2;
    std::vector<uint8_t> mgr3(0x400, 0);
    put<uint64_t>(mgr3, 0x1B0, 0x6000000); put<uint64_t>(mgr3, 0x1B8, 0x6000000 + 40 * HX_RECORD_SIZE);
    mem[0x7000000] = mgr3;
    assert(hx_find_record_array(0x7000000, rd, arr) && arr.begin == 0x6000000 && arr.count == 40);

    // the game's own pool: holder {begin, end, count}, end = start of a pointer array (one pointer per slot);
    // all slots still empty, two pointers away: root+0x18 -> A, A+0x38 -> holder
    const uint64_t RB = 0x8000000, N = 50;
    mem[RB] = std::vector<uint8_t>(N * HX_RECORD_SIZE, 0);
    std::vector<uint8_t> ptrs(N * 8);
    for (uint64_t i = 0; i < N; ++i) put<uint64_t>(ptrs, i * 8, RB + i * HX_RECORD_SIZE);
    mem[RB + N * HX_RECORD_SIZE] = ptrs;
    std::vector<uint8_t> holder3(0x400, 0);
    put<uint64_t>(holder3, 0, RB); put<uint64_t>(holder3, 8, RB + N * HX_RECORD_SIZE); put<uint64_t>(holder3, 0x10, N);
    mem[0x9000000] = holder3;
    std::vector<uint8_t> mid(0x400, 0);
    put<uint64_t>(mid, 0x38, 0x9000000);
    mem[0xA000000] = mid;
    std::vector<uint8_t> root(0x400, 0);
    put<uint64_t>(root, 0x18, 0xA000000);
    mem[0xB000000] = root;
    assert(hx_find_record_array(0xB000000, rd, arr) && arr.begin == RB && arr.count == N);
    assert(arr.path[0] == 0x18 && arr.path[1] == 0x38 && arr.path[2] == 0);  // root+0x18 -> A, A+0x38 -> holder, holder+0
    // following the learned path again finds it; a broken path does not
    HxRecordArray again = arr;
    assert(hx_follow_record_array(0xB000000, rd, again) && again.begin == RB && again.count == N);
    put<uint64_t>(mem[0xA000000], 0x38, 0);
    assert(!hx_follow_record_array(0xB000000, rd, again));
}

// the whole table: every record +0x30 -> its pool, pool +0x38 -> holder {begin, end} of all records
static void test_whole_table() {
    const uint64_t TB = 0xC000000, N = 100;
    std::vector<uint8_t> tbl(N * HX_RECORD_SIZE, 0);
    auto r = make_record(0x50000, 1, 1);
    put<uint64_t>(r, 0x30, 0xD000000);
    std::memcpy(tbl.data() + 60 * HX_RECORD_SIZE, r.data(), r.size());  // a live record in the middle
    mem[TB] = tbl;
    std::vector<uint8_t> pool(0x100, 0);
    put<uint64_t>(pool, 0x38, 0xE000000);
    mem[0xD000000] = pool;
    std::vector<uint8_t> holder(0x10, 0);
    put<uint64_t>(holder, 0, TB); put<uint64_t>(holder, 8, TB + N * HX_RECORD_SIZE);
    mem[0xE000000] = holder;
    // a chunk found by the search: 20 slots starting at slot 50 of the same table
    HxRecordArray a;
    a.begin = TB + 50 * HX_RECORD_SIZE; a.count = 20;
    assert(hx_widen_to_whole_table(rd, a) && a.begin == TB && a.count == N && a.holder == 0xE000000);
    HxRecordArray b; b.holder = 0xE000000;
    assert(hx_follow_record_array(0, rd, b) && b.begin == TB && b.count == N);
    // a pool pointer that leads somewhere else: not widened
    HxRecordArray c; c.begin = 0x100000; c.count = 40;  // the earlier block, records have no pool pointer
    assert(!hx_widen_to_whole_table(rd, c) && c.count == 40);

    // the search meets a look-alike block first (records with the markers but no pool link, e.g. while a reserve
    // loads): with the "must widen to the whole table" check it skips it and finds the real one
    std::vector<uint8_t> root(0x400, 0);
    put<uint64_t>(root, 0x10, 0x100000); put<uint64_t>(root, 0x18, 0x100000 + 40 * HX_RECORD_SIZE);  // look-alike
    put<uint64_t>(root, 0x40, TB + 50 * HX_RECORD_SIZE); put<uint64_t>(root, 0x48, TB + 70 * HX_RECORD_SIZE);  // real chunk
    mem[0xF000000] = root;
    HxRecordArray f;
    assert(hx_find_record_array(0xF000000, rd, f) && f.begin == 0x100000);  // without the check: the look-alike
    auto widen = [](HxRecordArray& a, void*) { return hx_widen_to_whole_table(rd, a); };
    assert(hx_find_record_array(0xF000000, rd, f, widen, nullptr) && f.begin == TB && f.count == N && f.holder == 0xE000000);
    // nothing real at all: not found
    std::vector<uint8_t> root2(0x400, 0);
    put<uint64_t>(root2, 0x10, 0x100000); put<uint64_t>(root2, 0x18, 0x100000 + 40 * HX_RECORD_SIZE);
    mem[0xF100000] = root2;
    assert(!hx_find_record_array(0xF100000, rd, f, widen, nullptr));
}

int main() {
    test_record();
    test_string();
    test_find_array();
    test_whole_table();
    std::puts("all tests passed");
    return 0;
}
