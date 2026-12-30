#include "core/animal_parse.h"
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
template <class T>
T at(const uint8_t* p, size_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}
bool markers_ok(const uint8_t* r) { return at<uint32_t>(r, 0x118) == 7 && at<uint32_t>(r, 0x120) == 8; }
}  // namespace

bool hx_parse_record(const uint8_t* r, size_t n, HxAnimalRaw& o) {
    if (!r || n < HX_RECORD_SIZE) return false;
    if (!markers_ok(r)) return false;                  // empty slot
    // birds that fly in flocks (+0x20 set): huntable ones have a herd and health, decorative ones don't
    if (at<uint64_t>(r, 0x20) != 0 && (at<uint64_t>(r, 0x38) == 0 || !(at<float>(r, 0x17C) > 0))) return false;
    uint8_t state = r[0xE0];
    if (state >= 7 && state <= 9) return false;        // dead / harvested / removed
    uint32_t flags = at<uint32_t>(r, 0xD4);
    if (flags & 0x200) return false;                   // removal pending
    uint64_t sp = at<uint64_t>(r, 0x28);
    if (sp < 0x10000) return false;
    HxAnimalRaw a;
    a.character = at<uint64_t>(r, 0x00);
    a.species = sp;
    a.id = at<uint32_t>(r, 0xCC);
    a.female = (flags & 3) == 2;                       // bits 0-1: 1 male, 2 female
    a.spawned = a.character >= 0x10000;  // HunterX: the +0xD4 bit 2 "spawned" flag is unreliable in this build
    a.state = state;
    for (int k = 0; k < 3; ++k) {
        a.pos[k] = at<float>(r, 0x148 + 4 * k);
        if (!std::isfinite(a.pos[k]) || std::fabs(a.pos[k]) > 1e6f) return false;
    }
    a.hpmax = at<float>(r, 0x178);
    a.hp = at<float>(r, 0x17C);
    a.kg = at<float>(r, 0x19C);
    a.score = at<float>(r, 0x1A0);
    a.fur = at<uint32_t>(r, 0x1B4);
    o = a;
    return true;
}

std::string hx_read_msvc_string(uint64_t addr, HxReadFn rd) {
    uint8_t s[32];
    if (!rd || !rd(addr, s, sizeof(s))) return "";
    uint64_t size = at<uint64_t>(s, 16), cap = at<uint64_t>(s, 24);
    if (size == 0 || size > 255 || cap < size || cap > (1u << 20)) return "";
    if (cap < 16) return std::string((const char*)s, (size_t)size);
    uint64_t p = at<uint64_t>(s, 0);
    char buf[256];
    if (p < 0x10000 || !rd(p, buf, (size_t)size)) return "";
    return std::string(buf, (size_t)size);
}

static bool span_ok(uint64_t b, uint64_t e, HxReadFn rd, uint32_t& count) {
    if (b < 0x10000 || e <= b) return false;
    uint64_t bytes = e - b;
    if (bytes % HX_RECORD_SIZE) return false;
    uint64_t n = bytes / HX_RECORD_SIZE;
    if (n < 16 || n > 20000) return false;
    // Any of the first 32 slots must carry the record markers (slots can be empty after an animal is removed).
    uint64_t k = n < 32 ? n : 32;
    std::vector<uint8_t> head((size_t)(k * HX_RECORD_SIZE));
    if (!rd(b, head.data(), head.size())) return false;
    for (uint64_t i = 0; i < k; ++i)
        if (markers_ok(head.data() + i * HX_RECORD_SIZE)) {
            count = (uint32_t)n;
            return true;
        }
    return false;
}

// The game's pool (built at 0x87c650): +0 records, +8 = records + count*0x310 = pointer array, +0x10 count.
static bool pool_ok(const uint64_t* h, HxReadFn rd, uint32_t& count) {
    uint64_t b = h[0], e = h[1], n = h[2];
    if (b < 0x10000 || e <= b || n < 16 || n > 50000 || e - b != n * HX_RECORD_SIZE) return false;
    uint64_t p0 = 0, pl = 0;
    if (!rd(e, &p0, 8) || !rd(e + (n - 1) * 8, &pl, 8)) return false;
    if (p0 != b || pl != b + (n - 1) * HX_RECORD_SIZE) return false;
    count = (uint32_t)n;
    return true;
}
static bool pair_ok(const uint8_t* blk, size_t len, size_t off, HxReadFn rd, uint32_t& n) {
    if (off + 16 > len) return false;
    uint64_t h[3] = {at<uint64_t>(blk, off), at<uint64_t>(blk, off + 8), off + 24 <= len ? at<uint64_t>(blk, off + 16) : 0};
    return pool_ok(h, rd, n) || span_ok(h[0], h[1], rd, n);
}
// Reads up to L bytes at p (less near the end of readable memory). Returns the length read, 0 if nothing.
static size_t rd_block(uint64_t p, HxReadFn rd, uint8_t* buf, size_t L) {
    for (size_t n : {L, (size_t)0x100, (size_t)0x18, (size_t)0x10})
        if (n <= L && rd(p, buf, n)) return n;
    return 0;
}
static bool ptr_ok(uint64_t p) { return p >= 0x10000 && p < 0x800000000000ull && (p & 7) == 0; }

static bool holder_span(uint64_t h, HxReadFn rd, uint64_t& b, uint32_t& n) {
    uint64_t be[2];
    if (!ptr_ok(h) || !rd(h, be, sizeof(be))) return false;
    if (be[0] < 0x10000 || be[1] <= be[0] || (be[1] - be[0]) % HX_RECORD_SIZE) return false;
    uint64_t c = (be[1] - be[0]) / HX_RECORD_SIZE;
    if (c < 16 || c > 50000) return false;
    b = be[0];
    n = (uint32_t)c;
    return true;
}

bool hx_widen_to_whole_table(HxReadFn rd, HxRecordArray& arr) {
    if (!rd || !arr.begin || !arr.count) return false;
    uint32_t k = arr.count < 64 ? arr.count : 64;
    std::vector<uint8_t> rec(HX_RECORD_SIZE);
    for (uint32_t i = 0; i < k; ++i) {
        uint64_t r = arr.begin + (uint64_t)i * HX_RECORD_SIZE;
        if (!rd(r, rec.data(), rec.size()) || !markers_ok(rec.data())) continue;
        uint64_t pool = at<uint64_t>(rec.data(), 0x30), h = 0, b = 0;
        uint32_t n = 0;
        if (!ptr_ok(pool) || !rd(pool + 0x38, &h, 8) || !holder_span(h, rd, b, n)) return false;
        uint64_t end = b + (uint64_t)n * HX_RECORD_SIZE, ce = arr.begin + (uint64_t)arr.count * HX_RECORD_SIZE;
        if (arr.begin < b || ce > end || (arr.begin - b) % HX_RECORD_SIZE) return false;  // must contain the chunk, same grid
        arr.begin = b;
        arr.count = n;
        arr.holder = h;
        return true;
    }
    return false;
}

bool hx_follow_record_array(uint64_t root, HxReadFn rd, HxRecordArray& arr) {
    if (rd && arr.holder) return holder_span(arr.holder, rd, arr.begin, arr.count);
    if (!rd || arr.path[0] < 0) return false;
    uint64_t a = root + (uint64_t)arr.path[0];
    for (int k = 1; k < 3 && arr.path[k] >= 0; ++k) {
        uint64_t p = 0;
        if (!rd(a, &p, 8) || !ptr_ok(p)) return false;
        a = p + (uint64_t)arr.path[k];
    }
    uint8_t h[24] = {};
    if (!rd(a, h, 16)) return false;
    rd(a + 16, h + 16, 8);
    uint32_t n;
    if (!pair_ok(h, sizeof(h), 0, rd, n)) return false;
    arr.begin = at<uint64_t>(h, 0);
    arr.count = n;
    return true;
}

bool hx_find_record_array(uint64_t root, HxReadFn rd, HxRecordArray& out, HxAcceptFn accept, void* user) {
    const size_t L = 0x400;
    std::vector<uint8_t> m(L);
    if (!rd) return false;
    size_t lm = rd_block(root, rd, m.data(), L);
    if (!lm) return false;
    std::fill(m.begin() + lm, m.end(), 0);
    auto done = [&](int o0, int o1, int o2) {
        HxRecordArray r;
        r.path[0] = o0; r.path[1] = o1; r.path[2] = o2;
        r.at = o0;
        r.via_holder = o1 >= 0;
        if (!hx_follow_record_array(root, rd, r)) return false;
        if (accept && !accept(r, user)) return false;
        out = r;
        return true;
    };
    uint32_t n;
    for (size_t o = 0; o + 16 <= lm; o += 8)  // 1) in the root itself
        if (pair_ok(m.data(), lm, o, rd, n) && done((int)o, -1, -1)) return true;
    std::vector<uint8_t> b1(L), b2(L);
    for (size_t o = 0; o + 8 <= lm; o += 8) {  // 2) one pointer away
        uint64_t p = at<uint64_t>(m.data(), o);
        size_t l1 = ptr_ok(p) ? rd_block(p, rd, b1.data(), L) : 0;
        for (size_t o1 = 0; o1 + 16 <= l1; o1 += 8)
            if (pair_ok(b1.data(), l1, o1, rd, n) && done((int)o, (int)o1, -1)) return true;
    }
    for (size_t o = 0; o + 8 <= lm; o += 8) {  // 3) two pointers away
        uint64_t p = at<uint64_t>(m.data(), o);
        size_t l1 = ptr_ok(p) ? rd_block(p, rd, b1.data(), L) : 0;
        for (size_t o1 = 0; o1 + 8 <= l1; o1 += 8) {
            uint64_t q = at<uint64_t>(b1.data(), o1);
            if (!ptr_ok(q) || q == root || q == p) continue;
            size_t l2 = rd_block(q, rd, b2.data(), L);
            for (size_t o2 = 0; o2 + 16 <= l2; o2 += 8)
                if (pair_ok(b2.data(), l2, o2, rd, n) && done((int)o, (int)o1, (int)o2)) return true;
        }
    }
    return false;
}
