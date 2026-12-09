#pragma once
// The close button of the windows of the shell and its programs. Material 3 Expressive draws it as a plain cross ("close") in the same
// icon button as its neighbours, with no red: closing is an ordinary action, not a dangerous one. Settings > Interface > "Hide close
// buttons" (hideCloseButtons in config.json) leaves it out everywhere: a window then closes with the compositor's key, Esc, or a click
// outside it. The programs read the setting here, from config.json, which they look at again only when it changes.

#include <sys/stat.h>

#include <fstream>
#include <sstream>
#include <string>

namespace closebutton {

constexpr const char* kIcon = "close";

// The setting as config.json holds it ("hideCloseButtons": "1").
inline bool hiddenIn(const std::string& text) {
    const size_t k = text.find("\"hideCloseButtons\"");
    if (k == std::string::npos) return false;
    size_t i = text.find(':', k);
    if (i == std::string::npos) return false;
    i++;
    while (i < text.size() && (text[i] == ' ' || text[i] == '"')) i++;
    return i < text.size() && (text[i] == '1' || text[i] == 't');
}

// Whether the close buttons are hidden, for a program: config.json is read again only when it changed.
inline bool hidden(const std::string& configPath) {
    static std::string path;
    static time_t mtime = -1;
    static off_t size = -1;
    static bool value = false;
    struct stat st{};
    if (stat(configPath.c_str(), &st) != 0) return false;
    if (path == configPath && st.st_mtime == mtime && st.st_size == size) return value;
    path = configPath;
    mtime = st.st_mtime;
    size = st.st_size;
    std::ifstream f(configPath);
    std::stringstream ss;
    ss << f.rdbuf();
    value = hiddenIn(ss.str());
    return value;
}
inline bool shown(const std::string& configPath) { return !hidden(configPath); }

}  // namespace closebutton
