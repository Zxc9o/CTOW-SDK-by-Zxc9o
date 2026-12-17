#include "core/game_exe.h"
#include <cwctype>

bool hx_is_game_exe(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    std::wstring name = s == std::wstring::npos ? p : p.substr(s + 1);
    for (auto& c : name) c = (wchar_t)std::towlower(c);
    return name == L"thehuntercotw_f.exe";
}
