#pragma once
#include <cstddef>
#include <deque>
#include <mutex>
// Jobs for the game thread. Thread-safe. Each job carries the reserve generation it was posted for; jobs from an older
// generation are dropped (the objects they meant are gone).
class HxJobQueue {
public:
    using Fn = void (*)(void*);
    // drop (optional) is called instead of fn when the job is dropped as stale (to free user data).
    void post(Fn fn, void* user, unsigned gen, Fn drop = nullptr);
    // A job that throws is caught (counted as run). Runs up to max_jobs, stopping once budget_ms have passed (checked after each job). Returns jobs run.
    unsigned drain(unsigned cur_gen, unsigned max_jobs, double budget_ms, double (*now_ms)());
    size_t size() const;
    unsigned long long dropped() const;
private:
    struct Job { Fn fn; void* user; unsigned gen; Fn drop; };
    mutable std::mutex mu_;
    std::deque<Job> q_;
    unsigned long long dropped_ = 0;
};
