#include "core/log.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <atomic>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;

static std::mutex g_mu;
static FILE* g_f = nullptr;
static std::atomic<bool> g_closing{false};

void hx_log_open(const fs::path& dir) {
    std::lock_guard<std::mutex> l(g_mu);
    if (g_f) { std::fclose(g_f); g_f = nullptr; }
    fs::path cur = dir / "cotwsdk.log", prev = dir / "cotwsdk.prev.log";
    std::error_code ec;
    if (fs::exists(cur, ec)) {
        fs::remove(prev, ec);
        fs::rename(cur, prev, ec);
    }
#ifdef _WIN32
    g_f = _wfopen(cur.wstring().c_str(), L"wb");
#else
    g_f = std::fopen(cur.string().c_str(), "wb");
#endif
    g_closing = false;
}

void hx_log(const char* fmt, ...) {
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_f) return;
    using namespace std::chrono;
    auto now = system_clock::now();
    std::time_t t = system_clock::to_time_t(now);
    int ms = (int)(duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::fprintf(g_f, "%02d:%02d:%02d.%03d ", tm.tm_hour, tm.tm_min, tm.tm_sec, ms);
    va_list a;
    va_start(a, fmt);
    std::vfprintf(g_f, fmt, a);
    va_end(a);
    std::fputs("\r\n", g_f);
    std::fflush(g_f);
}

void hx_log_close() {
    std::lock_guard<std::mutex> l(g_mu);
    if (g_f) { std::fclose(g_f); g_f = nullptr; }
}

bool hx_log_closing(const char* why, bool may_wait) {
    if (g_closing.exchange(true)) return false;
    bool got = g_mu.try_lock();
    if (!got && may_wait) {
        auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
        while (!(got = g_mu.try_lock()) && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!got) return false;
    bool wrote = false;
    if (g_f) {
        using namespace std::chrono;
        auto now = system_clock::now();
        std::time_t t = system_clock::to_time_t(now);
        int ms = (int)(duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        std::fprintf(g_f, "%02d:%02d:%02d.%03d COTWSDK: game closing (%s)\r\n", tm.tm_hour, tm.tm_min, tm.tm_sec, ms, why ? why : "");
        std::fflush(g_f);
        wrote = true;
    }
    g_mu.unlock();
    return wrote;
}
