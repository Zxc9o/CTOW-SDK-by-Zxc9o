#include <cassert>
#include <cstdio>
#include <string>
#include "core/toast.h"

int main() {
    HxToasts t;
    t.push("a", "hello", 3.0f, 100.0);
    assert(t.visible(101.0).size() == 1);
    assert(t.visible(103.5).empty());               // expired
    t.push("a", "x", 0.1f, 200.0);                   // clamped to 1 s
    assert(t.visible(200.9).size() == 1 && t.visible(201.1).empty());
    t.push("a", "x", 99.0f, 300.0);                  // clamped to 15 s
    assert(t.visible(314.0).size() == 1 && t.visible(315.5).empty());
    for (int i = 0; i < 7; ++i) t.push("m", "t" + std::to_string(i), 5.0f, 400.0 + i * 0.01);
    auto v = t.visible(400.1);
    assert(v.size() == 5 && v.front().text == "t2" && v.back().text == "t6");  // oldest dropped
    t.push("m", std::string(500, 'x'), 5.0f, 500.0);
    assert(t.visible(500.0).back().text.size() == 200);
    // cut at 200 bytes never splits a UTF-8 character (here: 2-byte chars, 'a' + 100 x "ø" = 201 bytes)
    std::string u = "a";
    for (int i = 0; i < 100; ++i) u += "\xC3\xB8";
    t.push("m", u, 5.0f, 600.0);
    std::string got = t.visible(600.0).back().text;
    assert(got.size() == 199 && (unsigned char)got.back() == 0xB8);
    std::puts("all tests passed");
    return 0;
}
