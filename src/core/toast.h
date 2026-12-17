#pragma once
#include <deque>
#include <mutex>
#include <string>
#include <vector>
struct HxToast { std::string mod, text; double until; };
// Corner messages. Seconds clamped to 1..15, text cut to 200 chars, at most 5 kept (oldest dropped). Thread-safe.
class HxToasts {
public:
    void push(const std::string& mod, const std::string& text, float seconds, double now);
    std::vector<HxToast> visible(double now);
private:
    std::mutex mu_;
    std::deque<HxToast> q_;
};
