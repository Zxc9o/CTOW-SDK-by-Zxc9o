#include "core/job_queue.h"

void HxJobQueue::post(Fn fn, void* user, unsigned gen, Fn drop) {
    if (!fn) return;
    std::lock_guard<std::mutex> l(mu_);
    q_.push_back({fn, user, gen, drop});
}

unsigned HxJobQueue::drain(unsigned cur_gen, unsigned max_jobs, double budget_ms, double (*now_ms)()) {
    double start = now_ms();
    unsigned ran = 0;
    while (ran < max_jobs) {
        Job j;
        {
            std::lock_guard<std::mutex> l(mu_);
            if (q_.empty()) break;
            j = q_.front();
            q_.pop_front();
            if (j.gen != cur_gen) ++dropped_;
        }
        if (j.gen != cur_gen) {
            if (j.drop) j.drop(j.user);
            continue;
        }
        try {
            j.fn(j.user);  // outside the lock: a job may post more jobs
        } catch (...) {
        }
        ++ran;
        if (now_ms() - start >= budget_ms) break;
    }
    return ran;
}

size_t HxJobQueue::size() const {
    std::lock_guard<std::mutex> l(mu_);
    return q_.size();
}

unsigned long long HxJobQueue::dropped() const {
    std::lock_guard<std::mutex> l(mu_);
    return dropped_;
}
