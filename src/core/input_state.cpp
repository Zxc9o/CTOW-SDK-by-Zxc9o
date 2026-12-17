#include "core/input_state.h"
#include <algorithm>

int HxInputState::add_hotkey(int mod, int vk, Fn fn, void* user) {
    if (vk < 1 || vk > 254 || !fn) return -1;
    std::lock_guard<std::mutex> l(mu_);
    keys_.push_back({mod, vk, fn, user});
    return 0;
}

int HxInputState::remove_hotkey(int mod, int vk, Fn fn, void* user) {
    std::lock_guard<std::mutex> l(mu_);
    for (auto it = keys_.begin(); it != keys_.end(); ++it)
        if (it->mod == mod && it->vk == vk && it->fn == fn && it->user == user) {
            keys_.erase(it);
            return 0;
        }
    return -1;
}

std::vector<std::pair<HxInputState::Fn, void*>> HxInputState::on_key(int vk) {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::pair<Fn, void*>> out;
    for (auto& k : keys_)
        if (k.vk == vk) out.push_back({k.fn, k.user});
    return out;
}

bool HxInputState::shared(int vk) const {
    std::lock_guard<std::mutex> l(mu_);
    std::set<int> mods;
    for (auto& k : keys_)
        if (k.vk == vk) mods.insert(k.mod);
    return mods.size() > 1;
}

void HxInputState::set_capture(int mod, bool on) {
    std::lock_guard<std::mutex> l(mu_);
    if (on) capturing_.insert(mod);
    else capturing_.erase(mod);
}

bool HxInputState::captured() const {
    std::lock_guard<std::mutex> l(mu_);
    return !capturing_.empty();
}

void HxInputState::drop_mod(int mod) {
    std::lock_guard<std::mutex> l(mu_);
    keys_.erase(std::remove_if(keys_.begin(), keys_.end(), [&](const Key& k) { return k.mod == mod; }), keys_.end());
    capturing_.erase(mod);
}

std::vector<int> HxInputState::capturing() const {
    std::lock_guard<std::mutex> l(mu_);
    return std::vector<int>(capturing_.begin(), capturing_.end());
}

void HxInputState::clear_capture() {
    std::lock_guard<std::mutex> l(mu_);
    capturing_.clear();
}
