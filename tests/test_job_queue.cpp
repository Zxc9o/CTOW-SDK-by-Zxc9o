#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include "core/job_queue.h"

static std::vector<int> order;
static void rec(void* u) { order.push_back((int)(intptr_t)u); }
static double fake_ms = 0;
static double clock_fn() { return fake_ms; }
static void slow(void* u) { fake_ms += 1.0; rec(u); }
static std::atomic<int> hits{0};
static void hit(void*) { hits++; }

int main() {
    HxJobQueue q;
    for (int i = 0; i < 5; ++i) q.post(rec, (void*)(intptr_t)i, 1);
    assert(q.drain(1, 3, 100.0, clock_fn) == 3);           // max_jobs
    assert(order == (std::vector<int>{0, 1, 2}) && q.size() == 2);
    assert(q.drain(1, 64, 100.0, clock_fn) == 2);
    assert(order == (std::vector<int>{0, 1, 2, 3, 4}));      // FIFO
    order.clear();
    for (int i = 0; i < 5; ++i) q.post(slow, (void*)(intptr_t)i, 1);
    assert(q.drain(1, 64, 2.0, clock_fn) == 2);             // budget: stops once 2 ms are used
    assert(q.size() == 3);
    q.drain(1, 64, 100.0, clock_fn);
    order.clear();
    q.post(rec, (void*)7, 1);                                // posted for reserve generation 1
    q.post(rec, (void*)8, 2);
    assert(q.drain(2, 64, 100.0, clock_fn) == 1);           // gen 1 job dropped, not run
    assert(order == (std::vector<int>{8}) && q.dropped() == 1 && q.size() == 0);
    std::vector<std::thread> ts;
    for (int t = 0; t < 4; ++t) ts.emplace_back([&] { for (int i = 0; i < 1000; ++i) q.post(hit, nullptr, 3); });
    for (auto& t : ts) t.join();
    while (q.size()) q.drain(3, 64, 100.0, clock_fn);
    assert(hits == 4000);
    // a dropped (stale) job gets its cleanup call, so the SDK's own job data never leaks
    static int freed = 0;
    q.post(rec, (void*)9, 4, [](void*) { freed++; });
    q.drain(5, 64, 100.0, clock_fn);
    assert(freed == 1);
    // a job that throws doesn't take the game thread down; the next job still runs
    order.clear();
    q.post([](void*) { throw 1; }, nullptr, 5);
    q.post(rec, (void*)3, 5);
    assert(q.drain(5, 64, 100.0, clock_fn) == 2 && order == (std::vector<int>{3}));
    std::puts("all tests passed");
    return 0;
}
