#pragma once
#include <string>
// True only for the game itself (theHunterCotW_F.exe, any folder, any letter case).
bool hx_is_game_exe(const std::wstring& exe_path);
