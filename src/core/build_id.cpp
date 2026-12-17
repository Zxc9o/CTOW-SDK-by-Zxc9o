#include "core/build_id.h"
#include <cctype>
#include <fstream>
#include <sstream>

std::string parse_code_final(const std::string& t) {
    size_t k = t.find("\"code_final\"");
    if (k == std::string::npos) return "";
    size_t i = t.find(':', k);
    if (i == std::string::npos) return "";
    ++i;
    while (i < t.size() && (std::isspace((unsigned char)t[i]) || t[i] == '"')) ++i;
    std::string out;
    while (i < t.size() && std::isdigit((unsigned char)t[i])) out += t[i++];
    if (out.empty()) return "";
    if (i < t.size() && !(t[i] == '"' || t[i] == ',' || t[i] == '}' || std::isspace((unsigned char)t[i]))) return "";
    return out;
}

std::string hx_read_game_build(const std::filesystem::path& game_dir) {
    std::ifstream f(game_dir / "versions.518791.txt");
    if (!f) return "";
    std::stringstream s;
    s << f.rdbuf();
    return parse_code_final(s.str());
}
