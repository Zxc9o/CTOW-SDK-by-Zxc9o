#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
// Animal record parsing (pure: memory comes through a reader, so it is tested natively with fake memory).
// Layout of build 3413561 (HunterX, confirmed in game; DevKit notes): records 0x310 bytes back to back.
constexpr size_t HX_RECORD_SIZE = 0x310;
using HxReadFn = bool (*)(uint64_t addr, void* out, size_t n);

struct HxAnimalRaw {
    uint64_t character = 0, species = 0;
    uint32_t id = 0, fur = 0;
    bool female = false, spawned = false;
    int state = 0;
    float pos[3] = {0, 0, 0};
    float kg = 0, score = 0, hp = 0, hpmax = 0;
};
// false for empty slots (+0x118/+0x120 not 7/8), flock birds (+0x20 set) without herd or health, dead/harvested/removed (+0xE0 7/8/9),
// removal pending (+0xD4 bit 0x200), no species, bad position.
bool hx_parse_record(const uint8_t* rec, size_t n, HxAnimalRaw& out);
// MSVC std::string (32 bytes: inline buffer or pointer, size +0x10, capacity +0x18). "" if unreadable/garbage.
std::string hx_read_msvc_string(uint64_t at, HxReadFn rd);

struct HxRecordArray {
    uint64_t begin = 0;
    uint32_t count = 0;
    int at = -1;              // first offset of the path (kept for logs/tests)
    bool via_holder = false;  // begin/end found behind at least one pointer
    int path[3] = {-1, -1, -1};  // root+path[0] (-> +path[1] (-> +path[2])) is the {begin, end} pair
    uint64_t holder = 0;         // when set: the game's whole-table holder {begin, end} (followed instead of path)
};
// Looks in the first 0x400 bytes of the animal manager for a begin/end pair (directly, or behind one pointer) that
// spans whole 0x310-byte records (16..20000) whose first record has the validity markers.
// Searches up to two pointers away from root for the animal record array: either the game's own pool holder
// {begin, end, count} (end = start of a pointer array, one pointer per slot) or a {begin, end} pair whose first
// slots carry the record markers. Remembers the path in out.path.
// accept (optional): every candidate is offered to it (it may change it, e.g. widen it); false = keep searching.
using HxAcceptFn = bool (*)(HxRecordArray& candidate, void* user);
bool hx_find_record_array(uint64_t root, HxReadFn rd, HxRecordArray& out, HxAcceptFn accept = nullptr, void* user = nullptr);
// The search can land on one chunk; every record points to its pool (+0x30) and every pool to the holder of the
// whole table (+0x38, {begin, end}). Widens arr to that table when it is consistent (arr's slots on its grid).
bool hx_widen_to_whole_table(HxReadFn rd, HxRecordArray& arr);
// Reads the array again through arr.holder or arr.path (cheap; use every refresh, search again only when it fails).
bool hx_follow_record_array(uint64_t root, HxReadFn rd, HxRecordArray& arr);
