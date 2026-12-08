// The launcher's size and place (Settings > Services > Search): Normal or Large (wider, a taller field, bigger rows with the apps'
// descriptions, a longer list: the QML shell's standalone launcher), at the top (upstream's), in the middle of the screen, or at the
// bottom. At the bottom the field sits at the bottom of the pill and the list grows up above it: the pill is painted with the field and
// list sections swapped, and the pointer is mapped back, so upstream's layout and hit tests (field on top) stay as they are.
// Part of main.cpp: included at the end, inside its anonymous namespace.

enum class BloomLaunchPos { Top, Center, Bottom };

BloomLaunchPos bloomLauncherPos(const App& app) {
    if (app.ov.surface) return BloomLaunchPos::Top;  // (with the overview it sits under the overview's strip)
    const std::string& p = bloomGet("launcherPosition");
    return p == "center" ? BloomLaunchPos::Center : p == "bottom" ? BloomLaunchPos::Bottom : BloomLaunchPos::Top;
}
bool bloomLauncherLarge() { return bloomGet("launcherSize") == "large"; }

void bloomLauncherMetrics(App&) {
    const bool big = bloomLauncherLarge();
    kLaunExpandedW = big ? 640 : 500;
    kLaunCollapsedW = big ? 470 : 370;
    kLaunW = static_cast<int>(kLaunExpandedW) + 2 * 20;
    kLaunBarH = big ? 64 : 56;
    kLaunRadius = big ? 32 : 28;
    kLaunPreviewH = big ? 500 : 420;
    kLaunItemH = big ? 60 : 48;
    kLaunListMax = big ? 720 : 600;
    kLaunIcon = big ? 40 : 32;
    kLaunH = static_cast<int>(kLaunPadTop + kLaunBarH + 1 + kLaunListMax) + 27;
    kLaunFieldFont = big ? "Sans 12.5" : "Sans 11";
    kLaunNameFont = big ? "Sans 12.5" : "Sans 11";
    kLaunSmallFont = big ? "Sans 9.5" : "Sans 9";
}

// Anchors the launcher's surface for the middle and the bottom; false: the top, upstream's anchor and margin stay.
bool bloomLauncherPlace(App& app, zwlr_layer_surface_v1* layer) {
    switch (bloomLauncherPos(app)) {
        case BloomLaunchPos::Top: return false;
        case BloomLaunchPos::Center:
            zwlr_layer_surface_v1_set_anchor(layer, 0);
            zwlr_layer_surface_v1_set_margin(layer, 0, 0, 0, 0);
            return true;
        case BloomLaunchPos::Bottom: {
            const double margin = app.cfg.frame + (app.cfg.barPosition == "bottom" ? kBarHeight : 0) + 30 - kLaunPadTop;
            zwlr_layer_surface_v1_set_anchor(layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
            zwlr_layer_surface_v1_set_margin(layer, 0, 0, static_cast<int>(margin), 0);
            return true;
        }
    }
    return false;
}

bool bloomLauncherBottom(const App& app) { return bloomLauncherPos(app) == BloomLaunchPos::Bottom; }
// The pill's top in the surface: under the top edge, or resting on the bottom one (it grows up).
double bloomLauncherPillTop(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? kLaunH - kLaunPadTop - g.ph : kLaunPadTop; }
double bloomLauncherFieldShift(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? g.ph - kLaunBarH : 0; }
double bloomLauncherListShift(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? -(kLaunBarH + 1) : 0; }
double bloomLauncherDividerY(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? g.ph - kLaunBarH - 1 : kLaunBarH; }
double bloomLauncherOriginY(const App& app, const LaunLayout& g) { return bloomLauncherBottom(app) ? kLaunH - kLaunPadTop - 24.0 : kLaunPadTop + 24.0; }

// The pointer's y in the pill, as if the field were on top (what upstream's hit tests expect). Outside the pill it stays outside.
double bloomLauncherPy(const App& app) {
    if (!bloomLauncherBottom(app)) return app.pointerY - kLaunPadTop;
    const LaunLayout g = launcherLayout(app);
    const double y = app.pointerY - bloomLauncherPillTop(app, g);
    if (y < 0 || y > g.ph) return y < 0 ? y : g.ph + 1 + y;
    return y >= g.ph - kLaunBarH ? y - (g.ph - kLaunBarH) : y + kLaunBarH + 1;
}

std::string bloomLauncherDescription(const LauncherResult& r) { return bloomLauncherLarge() && r.kind == ResApp ? r.comment : std::string(); }
