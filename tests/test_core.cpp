// Native (Linux) tests for the platform-neutral core: log rotation and game build parsing.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "core/build_id.h"
#include "core/log.h"
#include "core/zero_hold.h"
#include "core/switch.h"
#include <cmath>

namespace fs = std::filesystem;

static std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static void test_parse_code_final() {
    assert(parse_code_final("{\n  \"code_final\": \"3413561\", \n  \"archives\": \"3412188\"\n}") == "3413561");
    assert(parse_code_final("") == "");
    assert(parse_code_final("{\"code_final\": \"abc\"}") == "");
    assert(parse_code_final("{\"archives\": \"3412188\"}") == "");
    assert(parse_code_final("{\"code_final\": 3413561}") == "3413561");  // tolerate a number without quotes
}

static void test_log_rotation() {
    fs::path dir = fs::temp_directory_path() / "cotwsdk_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    { std::ofstream(dir / "cotwsdk.log") << "old run\n"; }
    hx_log_open(dir);
    assert(slurp(dir / "cotwsdk.prev.log") == "old run\n");
    hx_log("hello %d", 42);
    hx_log_close();
    std::string now = slurp(dir / "cotwsdk.log");
    assert(now.find("hello 42") != std::string::npos);
    assert(now.find("old run") == std::string::npos);
    // first run ever: no old log, no prev created
    fs::remove_all(dir);
    fs::create_directories(dir);
    hx_log_open(dir);
    hx_log_close();
    assert(!fs::exists(dir / "cotwsdk.prev.log"));
    assert(fs::exists(dir / "cotwsdk.log"));

    // the "game closing" line: written once per run, whoever notices the exit first (window, exit call, DLL unload)
    hx_log_open(dir);
    assert(hx_log_closing("ExitProcess 0", true));
    assert(!hx_log_closing("exit 0", true));
    assert(!hx_log_closing("unload", false));
    hx_log_close();
    std::string c = slurp(dir / "cotwsdk.log");
    assert(c.find("COTWSDK: game closing (ExitProcess 0)\r\n") != std::string::npos);
    assert(c.find("(exit 0)") == std::string::npos && c.find("(unload)") == std::string::npos);
    hx_log_open(dir);  // a new log (new run): the line can be written again
    assert(hx_log_closing("unload", false));
    hx_log_close();
    assert(slurp(dir / "cotwsdk.log").find("COTWSDK: game closing (unload)") != std::string::npos);
    fs::remove_all(dir);
}

static void test_zero_hold() {
    HxZeroHold h;
    assert(h.release(0.0f) == 1.0f);                 // never saw a game value: the game's default
    assert(h.keep(0.8f) == 0.0f && h.release(0.0f) == 0.8f);   // remembers what the game had
    assert(h.keep(0.0f) == 0.0f && h.release(0.0f) == 0.8f);   // our own 0 isn't a game value
    assert(h.keep(0.5f) == 0.0f && h.release(0.0f) == 0.5f);   // the game rewrote it (skill change)
    assert(h.release(0.7f) == 0.7f);                 // the game rewrote it after our last tick: leave its value
    assert(h.keep(std::nanf("")) == 0.0f && h.release(0.0f) == 0.5f);  // junk is never remembered
    assert(h.keep(-3.0f) == 0.0f && h.keep(1e9f) == 0.0f && h.release(0.0f) == 0.5f);
}

static void test_switch() {
    HxSwitch s;
    assert(s.step() == HxSwitch::NONE);              // never asked for: the game is left alone
    s.want = true;
    assert(s.step() == HxSwitch::KEEP);
    s.done(HxSwitch::KEEP, false);                   // player not there yet: nothing was changed
    s.want = false;
    assert(s.step() == HxSwitch::NONE);              // so there is nothing to undo
    s.want = true;
    s.done(s.step(), true);
    assert(s.step() == HxSwitch::KEEP);              // kept on every tick
    s.want = false;                                  // switched off (also possible from the main menu)
    assert(s.step() == HxSwitch::RELEASE);
    s.done(HxSwitch::RELEASE, false);                // could not undo yet (no player): try again next tick
    assert(s.step() == HxSwitch::RELEASE);
    s.done(HxSwitch::RELEASE, true);
    assert(s.step() == HxSwitch::NONE);
    // the "game closing" wait never runs past its limit and a busy log lock makes it give up
}

int main() {
    test_switch();
    test_zero_hold();
    test_parse_code_final();
    test_log_rotation();
    std::puts("all tests passed");
    return 0;
}
