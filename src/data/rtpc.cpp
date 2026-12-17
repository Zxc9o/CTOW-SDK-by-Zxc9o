#include "data/rtpc.h"
#include <cstring>
#include <set>

namespace {
struct Walk {
    const uint8_t* d;
    size_t n;
    HxRtpcVisit fn;
    void* user;
    int count = 0;
    std::set<uint32_t> seen;  // data offsets already walked: a damaged file can't loop back
};
const char* str_at(const uint8_t* d, size_t n, uint32_t off) {
    if (off >= n) return nullptr;
    const void* z = std::memchr(d + off, 0, n - off);
    return z ? (const char*)d + off : nullptr;
}
void node(Walk& w, size_t at, uint32_t parent, int depth) {
    if (depth > 32 || w.count >= 100000 || at > w.n || w.n - at < 12) return;
    uint32_t hash, data;
    uint16_t pc, cc;
    std::memcpy(&hash, w.d + at, 4);
    std::memcpy(&data, w.d + at + 4, 4);
    std::memcpy(&pc, w.d + at + 8, 2);
    std::memcpy(&cc, w.d + at + 10, 2);
    if (data > w.n || (size_t)pc * 9 > w.n - data) return;
    if (!w.seen.insert(data).second) return;
    size_t kids = (data + (size_t)pc * 9 + 3) & ~(size_t)3;
    if (kids > w.n || (size_t)cc * 12 > w.n - kids) return;
    ++w.count;
    HxRtpcNode nd;
    nd.hash = hash;
    nd.parent = parent;
    nd.depth = depth;
    nd.props.reserve(pc);
    for (uint16_t i = 0; i < pc; ++i) {
        HxRtpcProp p;
        std::memcpy(&p.hash, w.d + data + i * 9, 4);
        std::memcpy(&p.value, w.d + data + i * 9 + 4, 4);
        p.type = w.d[data + i * 9 + 8];
        p.str = p.type == 3 ? str_at(w.d, w.n, p.value) : nullptr;
        nd.props.push_back(p);
    }
    w.fn(nd, w.user);
    for (uint16_t i = 0; i < cc; ++i) node(w, kids + (size_t)i * 12, hash, depth + 1);
}
}  // namespace

bool hx_rtpc_walk(const uint8_t* d, size_t n, HxRtpcVisit fn, void* user) {
    if (!d || !fn || n < 20 || std::memcmp(d, "RTPC", 4) != 0) return false;
    uint32_t ver;
    std::memcpy(&ver, d + 4, 4);
    if (ver != 1) return false;
    Walk w{d, n, fn, user};
    node(w, 8, 0, 0);
    return w.count > 0;
}
const char* hx_rtpc_string(const HxRtpcNode& nd, uint32_t h) {
    for (auto& p : nd.props)
        if (p.hash == h && p.type == 3) return p.str;
    return nullptr;
}
bool hx_rtpc_u32(const HxRtpcNode& nd, uint32_t h, uint32_t& out) {
    for (auto& p : nd.props)
        if (p.hash == h) { out = p.value; return true; }
    return false;
}
