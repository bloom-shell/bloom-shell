#pragma once
// The XDG base data folders (XDG Base Directory spec), most important first: $XDG_DATA_HOME (or ~/.local/share), then each entry
// of $XDG_DATA_DIRS (or /usr/local/share:/usr/share). Programs, icons and the like are looked up in "<dir>/applications",
// "<dir>/icons" and so on, in this order, and the first folder that has an entry wins.

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace xdg {

inline std::string envOr(const char* var, const std::string& fallback) {
    const char* v = std::getenv(var);
    return v && *v ? std::string(v) : fallback;
}

// The data folders without duplicates and without relative entries (the spec says to ignore those), trailing slashes removed.
inline std::vector<std::string> dataDirs(const std::string& home, const std::string& dataHome, const std::string& dataDirsList) {
    std::vector<std::string> out;
    auto add = [&](std::string d) {
        while (d.size() > 1 && d.back() == '/') d.pop_back();
        if (d.empty() || d[0] != '/') return;
        for (const auto& o : out)
            if (o == d) return;
        out.push_back(d);
    };
    add(dataHome.empty() ? home + "/.local/share" : dataHome);
    std::istringstream in(dataDirsList.empty() ? std::string("/usr/local/share:/usr/share") : dataDirsList);
    for (std::string d; std::getline(in, d, ':');) add(d);
    return out;
}
inline std::vector<std::string> dataDirs(const std::string& home) {
    return dataDirs(home, envOr("XDG_DATA_HOME", ""), envOr("XDG_DATA_DIRS", ""));
}

// "<dir>/<sub>" for every data folder. The Flatpak exports follow at the end when $XDG_DATA_DIRS lacks them (a session started
// without Flatpak's profile script), so installed Flatpaks still show up.
inline std::vector<std::string> dataSubdirs(const std::string& home, const std::string& sub) {
    std::vector<std::string> dirs = dataDirs(home);
    for (const std::string& extra : {home + "/.local/share/flatpak/exports/share", std::string("/var/lib/flatpak/exports/share")}) {
        bool have = false;
        for (const auto& d : dirs) have = have || d == extra;
        if (!have) dirs.push_back(extra);
    }
    for (auto& d : dirs) d += "/" + sub;
    return dirs;
}

inline std::vector<std::string> applicationDirs(const std::string& home) { return dataSubdirs(home, "applications"); }

// The icon theme folders (Icon Theme spec): ~/.icons, then "<dir>/icons" of every data folder.
inline std::vector<std::string> iconDirs(const std::string& home) {
    std::vector<std::string> dirs = dataSubdirs(home, "icons");
    dirs.insert(dirs.begin(), home + "/.icons");
    return dirs;
}

// The folders of unthemed icons: "<dir>/pixmaps" of every data folder, and /usr/share/pixmaps (the spec's fixed one) last.
inline std::vector<std::string> pixmapDirs(const std::string& home) {
    std::vector<std::string> dirs = dataSubdirs(home, "pixmaps");
    bool have = false;
    for (const auto& d : dirs) have = have || d == "/usr/share/pixmaps";
    if (!have) dirs.push_back("/usr/share/pixmaps");
    return dirs;
}

}  // namespace xdg
