#include "data/formats.h"
#include <cstring>
#include <string>
#include "miniz.h"

namespace {
template <class T>
bool get(const uint8_t* d, size_t n, size_t off, T& v) {
    if (off > n || n - off < sizeof(T)) return false;
    std::memcpy(&v, d + off, sizeof(T));
    return true;
}
}  // namespace

// ---------- TAB ----------
bool hx_tab_parse(const uint8_t* d, size_t n, std::vector<HxTabEntry>& out) {
    out.clear();
    if (n < 12 || std::memcmp(d, "TAB\0", 4) != 0) return false;
    uint16_t major = 0;
    get(d, n, 4, major);
    if (major != 2) return false;
    size_t count = (n - 12) / 12;
    out.resize(count);
    for (size_t i = 0; i < count; ++i) std::memcpy(&out[i], d + 12 + i * 12, 12);
    return true;
}

// ---------- AAF ----------
bool hx_is_aaf(const uint8_t* d, size_t n) { return n >= 0x30 && std::memcmp(d, "AAF\0", 4) == 0; }

bool hx_aaf_unpack(const uint8_t* d, size_t n, std::vector<uint8_t>& out) {
    out.clear();
    if (!hx_is_aaf(d, n) || std::memcmp(d + 8, "AVALANCHEARCHIVEFORMATISCOOL", 28) != 0) return false;
    uint32_t total = 0, count = 0;
    get(d, n, 0x24, total);
    get(d, n, 0x2C, count);
    if (total > (64u << 20) || count == 0 || count > 4096) return false;
    out.resize(total);
    size_t at = 0x30, done = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t csize, usize, next;
        if (!get(d, n, at, csize) || !get(d, n, at + 4, usize) || !get(d, n, at + 8, next)) return false;
        if (at + 16 > n || std::memcmp(d + at + 12, "EWAM", 4) != 0) return false;
        if (csize > n - (at + 16) || usize > total - done || next < 16 + csize) return false;
        if (csize == usize) {  // stored chunk: the bytes as they are
            std::memcpy(out.data() + done, d + at + 16, usize);
        } else {
            size_t got = tinfl_decompress_mem_to_mem(out.data() + done, usize, d + at + 16, csize, 0);  // raw deflate
            if (got != usize) return false;
        }
        done += usize;
        if (i + 1 < count) {
            if (next > n - at) return false;
            at += next;
        }
    }
    if (done != total) return false;
    return true;
}

// ---------- SARC v2 ----------
bool hx_is_sarc(const uint8_t* d, size_t n) { return n >= 16 && std::memcmp(d + 4, "SARC", 4) == 0; }

// entry lookup: found = the name is listed; fo/fs as stored (fo == 0: the file is kept outside the container)
static bool sarc_entry(const uint8_t* d, size_t n, const char* name, uint32_t& fo_out, uint32_t& fs_out);
bool hx_sarc_find(const uint8_t* d, size_t n, const char* name, size_t& off, size_t& len) {
    uint32_t fo = 0, fs = 0;
    if (!sarc_entry(d, n, name, fo, fs) || fo == 0) return false;
    if (fo > n || fs > n - fo) return false;
    off = fo;
    len = fs;
    return true;
}
bool hx_sarc_has_external(const uint8_t* d, size_t n, const char* name, bool& external) {
    uint32_t fo = 0, fs = 0;
    if (!sarc_entry(d, n, name, fo, fs)) return false;
    external = fo == 0;
    return true;
}
static bool sarc_entry(const uint8_t* d, size_t n, const char* name, uint32_t& fo_out, uint32_t& fs_out) {
    uint32_t hl = 0, ver = 0, tsize = 0;
    if (!name || !hx_is_sarc(d, n) || !get(d, n, 0, hl) || hl != 4 || !get(d, n, 8, ver) || ver != 2 ||
        !get(d, n, 12, tsize))
        return false;
    size_t end = 16 + (size_t)tsize, p = 16, want = std::strlen(name);
    if (end > n) return false;
    while (p + 4 <= end) {
        uint32_t nl = 0;
        get(d, n, p, nl);
        if (nl == 0) break;
        if (nl > end - p - 4) return false;
        const char* nm = (const char*)d + p + 4;
        size_t real = strnlen(nm, nl);
        p += 4 + nl;
        uint32_t fo = 0, fs = 0;
        if (!get(d, n, p, fo) || !get(d, n, p + 4, fs)) return false;
        p += 8;
        if (real == want && std::memcmp(nm, name, want) == 0) {
            fo_out = fo;
            fs_out = fs;
            return true;
        }
    }
    return false;
}

// ---------- ADF v4 ----------
namespace {
struct Adf {
    const uint8_t* d;
    size_t n;
    uint32_t ntd = 0, otd = 0;
};
struct Td {
    uint32_t kind, size, align, hash, elem_hash, elem_len, count;
    size_t members;  // file offset of the first member (structs)
};
// primitive type hashes (seen as member types in the game's ADF files and the exe)
enum Prim { P_NONE, P_U8, P_S8, P_U16, P_S16, P_U32, P_S32, P_U64, P_F32 };
Prim prim(uint32_t h) {
    switch (h) {
        case 0x0ca2821du: return P_U8;
        case 0x580d0a62u: return P_S8;
        case 0x86d152bdu: return P_U16;
        case 0xd13fcf93u: return P_S16;
        case 0x075e4e4fu: return P_U32;
        case 0x192fe633u: return P_S32;
        case 0xa139e01fu: return P_U64;
        case 0x7515a207u: return P_F32;
        default: return P_NONE;
    }
}
bool find_td(const Adf& a, uint32_t hash, Td& t) {
    size_t p = a.otd;
    for (uint32_t i = 0; i < a.ntd && i < 4096; ++i) {
        uint32_t f[4];
        uint32_t eh, el, cnt;
        if (!get(a.d, a.n, p, f) || !get(a.d, a.n, p + 0x1C, eh) || !get(a.d, a.n, p + 0x20, el) ||
            !get(a.d, a.n, p + 0x24, cnt))
            return false;
        size_t q = p + 0x28;
        if (f[3] == hash) {
            t = {f[0], f[1], f[2], f[3], eh, el, cnt, q};
            return true;
        }
        if (f[0] == 1) q += (size_t)cnt * 0x20;       // structure: members
        else if (f[0] == 8) q += (size_t)cnt * 0x0C;  // enumeration: values
        if (q > a.n) return false;
        p = q;
    }
    return false;
}
// name of a name-table index
bool name_at(const Adf& a, uint32_t nnames, uint32_t onames, uint64_t idx, std::string& s) {
    if (idx >= nnames || onames > a.n || nnames > a.n - onames) return false;
    size_t p = onames + nnames;
    for (uint64_t i = 0; i < idx; ++i) {
        uint8_t l = a.d[onames + i];
        p += (size_t)l + 1;
    }
    uint8_t l = a.d[onames + idx];
    if (p > a.n || l > a.n - p) return false;
    s.assign((const char*)a.d + p, l);
    return true;
}
}  // namespace

int hx_adf_query(const uint8_t* d, size_t n, const char* query, double* out, uint32_t* count) {
    if (!d || !query) return -1;
    uint32_t h[11];
    if (n < 0x40 || std::memcmp(d, " FDA", 4) != 0 || !get(d, n, 0, h) || h[1] != 4) return -2;
    Adf a{d, n, h[4], h[5]};
    uint32_t ninst = h[2], oinst = h[3], nnames = h[8], onames = h[9];
    if (ninst == 0) return -1;
    uint32_t ih[4];
    if (!get(d, n, oinst, ih)) return -2;
    uint32_t type = ih[1];
    size_t base = ih[2], psize = ih[3];
    if (base > n || psize > n - base) return -2;
    size_t at = base;   // where the current value sits (file offset)
    size_t root = base; // offsets inside arrays are relative to the payload start
    const char* q = query;
    for (int depth = 0;; ++depth) {
        if (depth > 16) return -2;
        if (*q == 0) {  // the value itself
            Prim p = prim(type);
            double v = 0;
            switch (p) {
                case P_U8: { uint8_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_S8: { int8_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_U16: { uint16_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_S16: { int16_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_U32: { uint32_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_S32: { int32_t x; if (!get(d, n, at, x)) return -2; v = x; break; }
                case P_U64: { uint64_t x; if (!get(d, n, at, x)) return -2; v = (double)x; break; }
                case P_F32: { float x; if (!get(d, n, at, x)) return -2; v = x; break; }
                default: break;
            }
            if (p != P_NONE) {
                if (out) *out = v;
                return 0;
            }
            Td t;
            if (!find_td(a, type, t)) return -3;
            if (t.kind == 1) { if (count) *count = t.count; return 1; }
            if (t.kind == 3) {
                uint64_t c;
                if (!get(d, n, at + 8, c)) return -2;
                if (count) *count = (uint32_t)c;
                return 1;
            }
            if (t.kind == 4) { if (count) *count = t.elem_len; return 1; }
            if (t.kind == 8 || t.kind == 9) {  // enumeration / string hash: the u32 value
                uint32_t x;
                if (!get(d, n, at, x)) return -2;
                if (out) *out = x;
                return 0;
            }
            return -3;
        }
        if (*q == '.') ++q;
        // next part: name, optional [index]
        const char* e = q;
        while (*e && *e != '.' && *e != '[') ++e;
        std::string part(q, e - q);
        if (!part.empty()) {
            Td t;
            if (!find_td(a, type, t) || t.kind != 1) return -1;
            bool hit = false;
            for (uint32_t m = 0; m < t.count && m < 4096; ++m) {
                size_t mp = t.members + (size_t)m * 0x20;
                uint64_t ni;
                uint32_t mt, off;
                if (!get(d, n, mp, ni) || !get(d, n, mp + 8, mt) || !get(d, n, mp + 16, off)) return -2;
                std::string nm;
                if (!name_at(a, nnames, onames, ni, nm)) return -2;
                if (nm == part) {
                    off &= 0x00FFFFFF;
                    if (off > n - at) return -2;
                    at += off;
                    type = mt;
                    hit = true;
                    break;
                }
            }
            if (!hit) return -1;
        }
        q = e;
        if (*q == '[') {
            char* end = nullptr;
            unsigned long idx = std::strtoul(q + 1, &end, 10);
            if (!end || *end != ']') return -1;
            q = end + 1;
            Td t;
            if (!find_td(a, type, t)) return -3;
            Td et;
            uint32_t esize;
            if (prim(t.elem_hash) != P_NONE) {
                static const uint32_t sz[] = {0, 1, 1, 2, 2, 4, 4, 8, 4};
                esize = sz[prim(t.elem_hash)];
            } else {
                if (!find_td(a, t.elem_hash, et)) return -3;
                esize = et.size;
            }
            if (t.kind == 3) {
                uint64_t aoff, cnt;
                if (!get(d, n, at, aoff) || !get(d, n, at + 8, cnt)) return -2;
                if (idx >= cnt) return -1;
                if (aoff > n - root || (uint64_t)idx * esize > n - root - aoff) return -2;
                at = root + (size_t)aoff + (size_t)idx * esize;
            } else if (t.kind == 4) {
                if (idx >= t.elem_len) return -1;
                if ((uint64_t)idx * esize > n - at) return -2;
                at += (size_t)idx * esize;
            } else {
                return -1;
            }
            type = t.elem_hash;
        }
    }
}
