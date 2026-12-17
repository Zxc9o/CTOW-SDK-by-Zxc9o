#pragma once
#include <filesystem>
// Opens <dir>/cotwsdk.log fresh; an existing one is first renamed to cotwsdk.prev.log (replacing the old prev).
void hx_log_open(const std::filesystem::path& dir);
// Thread-safe, one line per call, "HH:MM:SS.mmm " prefix, flushed immediately. No-op before hx_log_open.
void hx_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void hx_log_close();
// The "COTWSDK: game closing (<why>)" line. Only the first call per log writes it (true); later calls do nothing
// (false). It never blocks on the log lock: with may_wait it keeps trying for about 200 ms (another thread is in the
// middle of a line), without it (process detach: a killed thread may hold the lock for ever) it tries once.
bool hx_log_closing(const char* why, bool may_wait);
