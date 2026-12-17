#pragma once
#include <mutex>
#include <set>
#include <utility>
#include <vector>
// Per-mod hotkeys and input capture. Thread-safe.
class HxInputState {
public:
    using Fn = void (*)(void*);
    // 0 ok, -1 bad key (vk must be 1..254) or no callback.
    int add_hotkey(int mod, int vk, Fn fn, void* user);
    // Removes this mod's hotkey with the same key, callback and user pointer. 0 ok, -1 not found.
    int remove_hotkey(int mod, int vk, Fn fn, void* user);
    // Callbacks for this key (copied: call them without holding any lock).
    std::vector<std::pair<Fn, void*>> on_key(int vk);
    bool shared(int vk) const;  // more than one mod uses this key
    // Capture is on/off per mod (not counted per call); captured() = any mod has it on.
    void set_capture(int mod, bool on);
    bool captured() const;
    std::vector<int> capturing() const;  // mods with capture on, ascending
    void clear_capture();                // everyone off (SDK window "Release input")
    void drop_mod(int mod);
private:
    struct Key { int mod, vk; Fn fn; void* user; };
    mutable std::mutex mu_;
    std::vector<Key> keys_;
    std::set<int> capturing_;
};
