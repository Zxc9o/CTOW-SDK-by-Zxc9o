#include "core/toast.h"
#include <algorithm>

void HxToasts::push(const std::string& mod, const std::string& text, float seconds, double now) {
    float s = std::min(15.0f, std::max(1.0f, seconds));
    std::lock_guard<std::mutex> l(mu_);
    std::string t = text;
    if (t.size() > 200) {
        size_t cut = 200;
        while (cut > 0 && ((unsigned char)t[cut] & 0xC0) == 0x80) --cut;  // don't split a UTF-8 character
        t.resize(cut);
    }
    q_.push_back({mod, t, now + s});
    while (q_.size() > 5) q_.pop_front();
}

std::vector<HxToast> HxToasts::visible(double now) {
    std::lock_guard<std::mutex> l(mu_);
    while (!q_.empty() && q_.front().until <= now) q_.pop_front();
    std::vector<HxToast> out;
    for (auto& t : q_)
        if (t.until > now) out.push_back(t);
    return out;
}
