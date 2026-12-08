// The XDG data folders (src/xdgdirs.h): order, defaults, duplicates and invalid entries.
#include "../../src/xdgdirs.h"

#include <cstdio>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using V = std::vector<std::string>;

int main() {
    CHECK(xdg::dataDirs("/h", "", "") == (V{"/h/.local/share", "/usr/local/share", "/usr/share"}));          // the spec's defaults
    CHECK(xdg::dataDirs("/h", "/d", "/a:/b") == (V{"/d", "/a", "/b"}));                                        // data home first
    CHECK(xdg::dataDirs("/h", "", "/a/:/a::rel/dir:/b") == (V{"/h/.local/share", "/a", "/b"}));               // trailing slash, empty, relative, duplicate
    CHECK(xdg::dataDirs("/h", "", "/h/.local/share:/run/current-system/sw/share") == (V{"/h/.local/share", "/run/current-system/sw/share"}));
    CHECK(xdg::dataDirs("/h", "rel", "/a") == (V{"/a"}));                                                     // a relative data home is ignored too

    setenv("XDG_DATA_HOME", "/d", 1);
    setenv("XDG_DATA_DIRS", "/a:/var/lib/flatpak/exports/share", 1);
    CHECK(xdg::applicationDirs("/h") == (V{"/d/applications", "/a/applications", "/var/lib/flatpak/exports/share/applications",
                                           "/h/.local/share/flatpak/exports/share/applications"}));          // Flatpak kept in place, the missing one appended
    CHECK(xdg::iconDirs("/h").front() == "/h/.icons" && xdg::iconDirs("/h")[1] == "/d/icons");
    CHECK(xdg::pixmapDirs("/h").back() == "/usr/share/pixmaps");                                              // the spec's fixed folder, always
    setenv("XDG_DATA_DIRS", "/usr/share", 1);
    CHECK(xdg::pixmapDirs("/h") == (V{"/d/pixmaps", "/usr/share/pixmaps", "/h/.local/share/flatpak/exports/share/pixmaps",
                                      "/var/lib/flatpak/exports/share/pixmaps"}));                           // not twice
    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
