#pragma once
#include <filesystem>
#include <string>
// Digits of "code_final" in the game's versions.518791.txt (e.g. "3413561"), or "" if missing/garbled.
std::string parse_code_final(const std::string& json_text);
// Reads <game_dir>/versions.518791.txt; "" if unreadable.
std::string hx_read_game_build(const std::filesystem::path& game_dir);
