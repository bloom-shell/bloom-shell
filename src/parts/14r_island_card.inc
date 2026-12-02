
bool anyPopupOpen(const App& app);
void islandPowerActivate(App& app, int i);
void islandToggleView(App& app, int direction);
void islandRegion(App& app);
void retractIslandCard(App& app);

constexpr double kIcW = 380, kIcH = 180, kIcPad = 22, kIcMPad = 16, kIcRoom = 20, kIcOver = 56;
constexpr double kIcImg = kIcH - 2 * kIcMPad, kIcImgRadius = 22;
constexpr double kIcPlayerTextW = kIcW - 2 * kIcMPad - kIcImg - 12;
constexpr double kIcPlay = 52, kIcSide = 44, kIcGap = 6, kIcBarH = 4;
constexpr int kIcLeaveMs = 250;

struct IcItem { int id; Rect r; };
constexpr double kIcSideContentW = 160, kIcSideMusicH = 236, kIcSideIdleH = 208;
constexpr double kIcSideActionGap = 6;
constexpr double kIcSideNotifW = 184, kIcSideRecW = 72, kIcSideRecH = 144;
std::vector<IcItem> icItems(bool side) {
    if (side) {
        constexpr double cy = 195, cx = kIcSideContentW / 2, gap = 48;
        return {{0, {cx - gap - kIcSide / 2, cy - kIcSide / 2, kIcSide, kIcSide}},
                {1, {cx - kIcPlay / 2, cy - kIcPlay / 2, kIcPlay, kIcPlay}},
                {2, {cx + gap - kIcSide / 2, cy - kIcSide / 2, kIcSide, kIcSide}}};
    }
    const double cy = kIcH - kIcMPad - kIcPlay / 2;
    const double cx = kIcMPad + kIcPlayerTextW / 2;
    const double step = (kIcPlay + kIcSide) / 2 + kIcGap;
    return {{0, {cx - step - kIcSide / 2, cy - kIcSide / 2, kIcSide, kIcSide}},
            {1, {cx - kIcPlay / 2, cy - kIcPlay / 2, kIcPlay, kIcPlay}},
            {2, {cx + step - kIcSide / 2, cy - kIcSide / 2, kIcSide, kIcSide}}};
}
constexpr int kIcNClose = 20, kIcNCard = 21, kIcNAct = 30;
constexpr double kIcNIcon = 52, kIcNClosePx = 26, kIcNBtnH = 32;
constexpr double kIcNAppCy = kIcPad + 7, kIcNTitleCy = kIcNAppCy + 7 + 4 + 10, kIcNBodyTop = kIcNTitleCy + 10 + 4;
uint32_t g_icNotif = 0;
std::chrono::steady_clock::time_point g_icNotifUntil{};
std::vector<IcItem> g_icNotifItems;
std::vector<std::string> g_icNotifKeys;
double g_icNotifH = 120;
const Notif* icNotifOf(const App& app) {
    if (!g_icNotif) return nullptr;
    for (const Notif& n : app.notifs) if (n.id == g_icNotif) return &n;
    return nullptr;
}
bool islandNotifShown(const App& app) { return icNotifOf(app) != nullptr; }
constexpr double kIcSideNotifAppCy = 86, kIcSideNotifTitleCy = 107, kIcSideNotifBodyTop = 124;
void icNotifBuild(const Notif& n, bool side) {
    g_icNotifItems.clear();
    g_icNotifKeys.clear();
    std::vector<std::pair<std::string, std::string>> acts;
    for (const auto& a : n.actions) if (!a.second.empty() && acts.size() < 3) acts.push_back(a);
    const double width = side ? kIcSideNotifW : kIcW;
    const double textWidth = width - (side ? 2 * kIcPad : 2 * kIcPad + kIcNIcon + 14);
    g_icNotifItems.push_back({kIcNClose, {width - kIcPad - kIcNClosePx, 16, kIcNClosePx, kIcNClosePx}});
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = mkcr(surf);
    PangoLayout* L = pango_cairo_create_layout(cr);
    double bodyH = 0;
    if (!n.body.empty()) {
        PangoFontDescription* fd = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(fd, 13 * PANGO_SCALE);
        pango_layout_set_font_description(L, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(L, static_cast<int>(textWidth * PANGO_SCALE));
        pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        pango_layout_set_height(L, -2);
        setNotifBody(L, n.body);
        int bw = 0, bh = 0;
        pango_layout_get_pixel_size(L, &bw, &bh);
        bodyH = bh;
        pango_layout_set_attributes(L, nullptr);
        pango_layout_set_height(L, -1);
        pango_layout_set_width(L, -1);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    }
    const double textBottom = (side ? kIcSideNotifBodyTop : kIcNBodyTop) + (bodyH > 0 ? bodyH : -4);
    if (side) {
        const double actionTop = textBottom + 10;
        for (size_t i = 0; i < acts.size(); i++) {
            g_icNotifItems.push_back({kIcNAct + static_cast<int>(i),
                {kIcPad, actionTop + i * (kIcNBtnH + kIcSideActionGap), textWidth, kIcNBtnH}});
            g_icNotifKeys.push_back(acts[i].first);
        }
        const double contentBottom = acts.empty() ? textBottom : actionTop + acts.size() * (kIcNBtnH + kIcSideActionGap) - kIcSideActionGap;
        g_icNotifH = std::max(width + 12, contentBottom + kIcPad);
        g_icNotifItems.push_back({kIcNCard, {0, 0, width, g_icNotifH}});
        g_object_unref(L);
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
        return;
    }
    g_icNotifH = std::max<double>(kIcPad + kIcNIcon, textBottom) + kIcPad + (acts.empty() ? 0 : 10 + kIcNBtnH);
    std::vector<double> widths;
    double row = 0;
    for (size_t i = 0; i < acts.size(); i++) {
        widths.push_back(clkTextWidth(L, acts[i].second, 13, false) + 28.0);
        row += widths.back() + (i ? 6 : 0);
    }
    g_object_unref(L);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    double bx = std::max<double>(kIcPad + kIcNIcon + 14, kIcW - kIcPad - row);
    for (size_t i = 0; i < acts.size(); i++) {
        if (bx + widths[i] > kIcW - kIcPad + 0.5) break;
        g_icNotifItems.push_back({kIcNAct + static_cast<int>(i), {bx, g_icNotifH - kIcPad - kIcNBtnH, widths[i], kIcNBtnH}});
        g_icNotifKeys.push_back(acts[i].first);
        bx += widths[i] + 6;
    }
    g_icNotifItems.push_back({kIcNCard, {0, 0, kIcW, g_icNotifH}});
}

struct IcLive { bool active = false, dot = false; std::string key, icon, label, value, iconRole = "on_surface", valueRole = "on_surface"; bool track = false; };
IcLive g_icLive;
std::chrono::steady_clock::time_point g_icLiveUntil{};
double g_icLiveW = 200;
constexpr double kIcLiveMinW = 200, kIcLiveMaxW = 380, kIcLiveIcon = 22, kIcLivePadL = 9, kIcLivePadR = 14, kIcLiveGap = 8;

constexpr int kIcRecStop = 50;
constexpr double kIcRecH = 64, kIcRecBtn = 44, kIcRecPad = 10;
IcItem icRecItem(bool side) {
    const double x = side ? (kIcSideRecW - kIcRecBtn) / 2 : kIcW - kIcRecPad - kIcRecBtn;
    const double y = side ? kIcSideRecH - 14 - kIcRecBtn : (kIcRecH - kIcRecBtn) / 2;
    return {kIcRecStop, {x, y, kIcRecBtn, kIcRecBtn}};
}

constexpr double kIcPMax = 540, kIcPPad = 12, kIcPAir = 11, kIcPLabelPx = 10, kIcPSlotH = 76, kIcPH = kIcPSlotH + 2 * kIcPPad;
constexpr double kIcPIconCy = 29, kIcPLabelCy = 59;
constexpr int kIcPSlot = 40;
bool g_icPowerMode = false;
int g_icPSel = -1, g_icPArmed = -1;
double g_icPPos = 0, g_icPVel = 0, g_icPLit = 0;
bool g_icPMoving = false;
std::chrono::steady_clock::time_point g_icPLast{};
struct IcPowerGeom { double w = 0; std::vector<double> left, width; std::string key; };
const IcPowerGeom& icPowerGeom() {
    static IcPowerGeom g;
    std::string key;
    for (const PowerAction& a : kPowerActions) key += std::string(i18n::tr(a.label)) + "|";
    key += i18n::tr("Confirm");
    if (g.key == key) return g;
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = mkcr(surf);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double confirmW = clkTextWidth(L, i18n::tr("Confirm"), kIcPLabelPx, false);
    std::vector<double> nat;
    double sum = 0;
    for (const PowerAction& a : kPowerActions) {
        nat.push_back(std::max({static_cast<double>(clkTextWidth(L, i18n::tr(a.label), kIcPLabelPx, false)), confirmW, 40.0}) + 2 * kIcPAir);
        sum += nat.back();
    }
    g_object_unref(L);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    g.w = std::clamp(sum + 2 * kIcPPad, 400.0, kIcPMax);
    const double extra = (g.w - 2 * kIcPPad - sum) / kPowerCount;
    g.left.clear();
    g.width.clear();
    double x = kIcPPad;
    for (double n : nat) { g.left.push_back(x); g.width.push_back(n + extra); x += n + extra; }
    g.key = key;
    return g;
}
bool islandVerticalMeter(const App& app) {
    return sideBar(app) && g_icLive.active && (g_icLive.key == "volume" || g_icLive.key == "brightness");
}

constexpr double kIcMeterH = 132, kIcSideLiveH = 132, kIcSideLiveW = 104;
constexpr double kIcSideTrackW = 132, kIcSideTrackH = 144;
constexpr double kIcSidePowerW = 148, kIcSidePowerStep = 48;
constexpr double kIcSidePowerH = 2 * kIcPPad + kPowerCount * kIcSidePowerStep;
constexpr int kIcImage = 10, kIcLock = 11, kIcSettings = 12, kIcPower = 13, kIcPick = 14, kIcReset = 15;
constexpr int kIcBell = 102, kIcControls = 103, kIcBackground = 104, kIcRow = 110;
constexpr int kIcClearNotifications = 105;
constexpr double kIcRadius = 28;
constexpr int kIcBackgroundMenu = island_panels::Count;
constexpr double kIcMenuW = 304, kIcMenuGap = 8;
int g_icPanel = -1, g_icMenu = -1;
int g_icTrayPage = 0, g_icNotifPage = 0, g_icMixScroll = 0;
struct IcMixerDrag { int id = -1, stream = -1, pct = 0, sent = -1; Rect track; std::chrono::steady_clock::time_point last; };
IcMixerDrag g_icMixerDrag;
bool islandMixerDragging() { return g_icMixerDrag.id >= 0; }
constexpr int kIcTrayItems = 6;
int icMixerLimit(const App& app) { return sideBar(app) ? 2 : 3; }
int icMixerRows(const App& app) { return std::min(1 + static_cast<int>(app.amenu.apps.size()), 1 + icMixerLimit(app)); }
int icTrayCount(const App& app) { return std::min(kIcTrayItems, static_cast<int>(app.tray.size())); }

double icPanelWidth(const App& app) {
    const bool side = sideBar(app);
    if (g_icPanel == island_panels::Tray) return side ? 42 : std::max(72, 12 + icTrayCount(app) * 32);
    if (g_icPanel == island_panels::Volume) return side ? 20 + icMixerRows(app) * 43 : 170;
    if (g_icPanel == island_panels::Weather) return side ? 50 : app.barWeather.ok ? app.weatherBarW + 12 : 48;
    return side ? 46 : (app.batPresent || lowPeripheral(app)) ? batteryW(app) + 12 : 48;
}

double icPanelHeight(const App& app) {
    if (g_icPanel == island_panels::Volume) return sideBar(app) ? 126 : 10 + 29 * icMixerRows(app);
    if (g_icPanel == island_panels::Tray) return sideBar(app) ? 12 + std::max(1, icTrayCount(app)) * 29 : 42;
    if (!sideBar(app)) return kQuickBox + 10;
    if (g_icPanel == island_panels::Weather) return 58;
    return app.cfg.batteryPercent ? 53 : 38;
}

std::vector<int> icPanelLoop(const App& app) {
    std::vector<int> loop{-1};
    for (int i : island_panels::order(app.cfg.islandPanelOrder)) {
        if (islandPanelReady(app, i)) loop.push_back(i);
    }
    return loop;
}

void icSelectPanel(App& app, int panel) {
    g_icMixerDrag = {};
    g_icPanel = panel;
    g_icMenu = -1;
    if (panel == island_panels::Player) pollMedia(app);
    if (panel == island_panels::Volume) { g_icMixScroll = 0; startAudioDevicesJob(app); }
    if (panel == island_panels::Tray) g_icTrayPage = 0;
}

void icCyclePanel(App& app, int direction) {
    const auto loop = icPanelLoop(app);
    const auto at = std::find(loop.begin(), loop.end(), app.ic.open() ? g_icPanel : islandSelectedPanel(app));
    const int count = static_cast<int>(loop.size()), index = at == loop.end() ? 0 : at - loop.begin();
    const int selected = loop[(index + direction + count) % count];
    app.islandSelectedPanel = selected;
    if (app.ic.open()) icSelectPanel(app, selected);
    syncCava(app);
    drawAll(app);
}

std::vector<IcItem> icPanelItems(const App& app) {
    const bool side = sideBar(app);
    const double w = icPanelWidth(app);
    std::vector<IcItem> items;
    if (g_icPanel == island_panels::Volume) {
        const int first = std::clamp(g_icMixScroll, 0, std::max(0, static_cast<int>(app.amenu.apps.size()) - icMixerLimit(app)));
        for (int row = 0; row < icMixerRows(app); ++row) {
            const int id = kIcRow + (row ? first + row : 0) * 2;
            const double x = 10 + 43 * row;
            const double y = 5 + 29 * row;
            items.push_back({id, side ? Rect{x + 8, 11, 27, 25} : Rect{8, y + 2, 24, 24}});
            items.push_back({id + 1, side ? Rect{x + 8, 43, 27, 58} : Rect{38, y, w - 48, 29}});
        }
    } else if (g_icPanel == island_panels::Tray) {
        const int first = std::min(g_icTrayPage * 6, std::max(0, (static_cast<int>(app.tray.size()) - 1) / 6) * 6);
        const int count = std::min(6, static_cast<int>(app.tray.size()) - first);
        const int cols = side ? 1 : std::max(1, count);
        for (int i = 0; i < count; ++i)
            items.push_back({kIcRow + first + i, {6 + (i % cols) * (w - 12) / cols, 6 + (i / cols) * 29., (w - 12) / cols, 29}});
    }
    return items;
}

Rect icMenuRect(const App& app) {
    if (g_icMenu < 0) return {};
    const IslandCard& c = app.ic;
    const double w = g_icMenu == island_panels::Controls ? kIcMenuW : g_icMenu == kIcBackgroundMenu ? 180 : 246;
    const double h = g_icMenu == island_panels::Controls ? 170 : g_icMenu == kIcBackgroundMenu ?
        (app.userW.customImage.empty() ? 50 : 90) : app.notifs.empty() ? 61 : 44 + 42 * std::min(3, static_cast<int>(app.notifs.size()));
    const bool left = c.vertical ? c.flip : c.exp.x + c.exp.w + w + kIcMenuGap > c.surfW;
    const double x = left ? c.exp.x - w - kIcMenuGap : c.exp.x + c.exp.w + kIcMenuGap;
    const double y = c.vertical ? c.exp.y : c.flip ? c.exp.y + c.exp.h - h : c.exp.y;
    return {x, y, w, h};
}

std::vector<IcItem> icMenuItems(const App& app) {
    const Rect menu = icMenuRect(app);
    std::vector<IcItem> items;
    if (g_icMenu == island_panels::Controls) {
        for (int i = 0; i < 6; ++i)
            items.push_back({kIcRow + i, {menu.x + 9 + (i % 2) * 145., menu.y + 10 + (i / 2) * 51., 141, 46}});
    } else if (g_icMenu == kIcBackgroundMenu) {
        items.push_back({kIcPick, {menu.x + 7, menu.y + 5, menu.w - 14, 40}});
        if (!app.userW.customImage.empty()) items.push_back({kIcReset, {menu.x + 7, menu.y + 45, menu.w - 14, 40}});
    } else if (g_icMenu == island_panels::Notifications) {
        if (!app.notifs.empty()) items.push_back({kIcClearNotifications, {menu.x + menu.w - 73, menu.y + 6, 65, 29}});
        const int first = std::clamp(g_icNotifPage, 0, std::max(0, static_cast<int>(app.notifs.size()) - 3));
        for (int i = 0; i < 3 && first + i < static_cast<int>(app.notifs.size()); ++i)
            items.push_back({kIcRow + first + i, {menu.x + 8, menu.y + 38 + i * 42., menu.w - 16, 40}});
    }
    return items;
}

double islandCardW(const App& app) {
    const bool side = sideBar(app);
    if (g_icPowerMode) return side ? kIcSidePowerW : icPowerGeom().w;
    if (islandNotifShown(app)) return side ? kIcSideNotifW : kIcW;
    if (g_icLive.active && g_icLive.key == "workspace") return side ? 64 : g_icLiveW;
    if (g_icLive.active) return side ? (islandVerticalMeter(app) ? kSideBarW : g_icLive.track ? kIcSideTrackW : kIcSideLiveW) : g_icLiveW;
    if (g_icPanel >= 0 && g_icPanel != island_panels::Player) return icPanelWidth(app);
    if (g_icPanel == island_panels::Player) return side ? kIcSideContentW : kIcW;
    if (islandShowsRec(app)) return side ? kIcSideRecW : kIcW;
    return side ? kIcSideContentW : kIcW;
}
double icHomeHeight(const App& app) {
    if (!sideBar(app)) return kIcH;
    return kIcSideIdleH - (!islandPanelAvailable(app, island_panels::Notifications) &&
                           !islandPanelAvailable(app, island_panels::Controls) ? 26 : 0);
}

double islandCardH(const App& app) {
    const bool side = sideBar(app);
    if (g_icPowerMode) return side ? kIcSidePowerH : kIcPH;
    if (islandNotifShown(app)) return g_icNotifH;
    if (g_icLive.active && g_icLive.key == "workspace" && side) return std::min(342., 18. + wsShown(app) * 16 +
        (app.ic.bar ? wsPlacement(*app.ic.bar, 0, true).total : 0));
    if (g_icLive.active) return side ? (islandVerticalMeter(app) ? kIcMeterH : g_icLive.track ? kIcSideTrackH : kIcSideLiveH) : kBarHeight;
    if (g_icPanel >= 0 && g_icPanel != island_panels::Player) return icPanelHeight(app);
    if (g_icPanel == island_panels::Player) return app.musicStatus.empty() ? 106 : side ? kIcSideMusicH : kIcH;
    if (islandShowsRec(app)) return side ? kIcSideRecH : kIcRecH;
    return icHomeHeight(app);
}
std::vector<IcItem> icPowerItems(bool side) {
    std::vector<IcItem> v;
    if (side) {
        for (int i = 0; i < kPowerCount; i++)
            v.push_back({kIcPSlot + i, {kIcPPad, kIcPPad + i * kIcSidePowerStep,
                                      kIcSidePowerW - 2 * kIcPPad, kIcSidePowerStep}});
        return v;
    }
    const IcPowerGeom& g = icPowerGeom();
    for (int i = 0; i < kPowerCount; i++) v.push_back({kIcPSlot + i, {g.left[static_cast<size_t>(i)], kIcPPad, g.width[static_cast<size_t>(i)], kIcPSlotH}});
    return v;
}

constexpr double kIcPowerW = 50, kIcSettingsW = 30;
constexpr double kIcBanner = 112, kIcAv = 44, kIcEdge = 14, kIcRound = 36, kIcRoundGap = 6;
int islandBaseMode(const App& app) { return islandShowsRec(app) ? 2 : 0; }
std::vector<IcItem> icIdleItems(const App& app) {
    if (sideBar(app)) {
        std::vector<IcItem> items{{kIcBackground, {kIcSideContentW - 39, 10, 29, 29}},
                                  {kIcImage, {0, 0, kIcSideContentW, kIcBanner}}};
        for (int i = 0; i < 3; ++i)
            items.push_back({i == 0 ? kIcSettings : i == 1 ? kIcLock : kIcPower,
                             {20. + i * 42, icHomeHeight(app) - 42, 36, 32}});
        return items;
    }
    const double y = kIcH - kIcEdge - kIcRound;
    const double power = kIcW - kIcEdge - kIcPowerW, lock = power - kIcRoundGap - kIcRound;
    return {{kIcBackground, {kIcW - 42, 12, 30, 30}}, {kIcImage, {0, 0, kIcW, kIcBanner}},
            {kIcPower, {power, y, kIcPowerW, kIcRound}}, {kIcLock, {lock, y, kIcRound, kIcRound}},
            {kIcSettings, {lock - kIcRoundGap - kIcSettingsW, y, kIcSettingsW, kIcRound}}};
}
std::vector<IcItem> icCurrentItems(const App& app) {
    const bool side = sideBar(app);
    if (g_icPowerMode) return icPowerItems(side);
    if (islandNotifShown(app)) return g_icNotifItems;
    if (g_icLive.active) return {};
    if (g_icPanel >= 0 && g_icPanel != island_panels::Player) return icPanelItems(app);
    if (g_icPanel == island_panels::Player) return icItems(side);
    if (islandShowsRec(app)) return {icRecItem(side)};
    std::vector<IcItem> items;
    const double y = side ? 134 : 12;
    const bool bell = islandPanelAvailable(app, island_panels::Notifications);
    const bool controls = islandPanelAvailable(app, island_panels::Controls);
    const double x = side ? (bell && controls ? 45 : 64) : kIcW - (bell && controls ? 120 : 82);
    if (bell) items.push_back({kIcBell, {x, y, 32, 32}});
    if (controls) items.push_back({kIcControls, {x + (bell ? 38 : 0), y, 32, 32}});
    const auto home = icIdleItems(app);
    items.insert(items.end(), home.begin(), home.end());
    return items;
}
int icItemAt(const std::vector<IcItem>& items, double x, double y) {
    for (const IcItem& it : items) if (it.r.contains(x, y)) return it.id;
    return -1;
}

void islandBodyPath(cairo_t* cr, const IslandCard& C, double r) {
    const double t = std::clamp(r, 0.0, 1.0);
    double x0 = C.col.x + (C.exp.x - C.col.x) * r, x1 = C.col.x + C.col.w + (C.exp.x + C.exp.w - C.col.x - C.col.w) * r;
    double y0 = C.col.y + (C.exp.y - C.col.y) * r, y1 = C.col.y + C.col.h + (C.exp.y + C.exp.h - C.col.y - C.col.h) * r;
    const double thickness = C.vertical ? C.col.w : C.col.h;
    const double expandedRadius = kIcRadius;
    if (!C.notch) {
        const double rad = thickness / 2.0 + (expandedRadius - thickness / 2.0) * t;
        roundedRect(cr, x0, y0, x1 - x0, y1 - y0, rad);
        return;
    }
    cairo_save(cr);
    if (C.vertical) {
        // Draw the split hug ears along the screen edge.
        const cairo_matrix_t swap{0, 1, 1, 0, 0, 0};
        cairo_transform(cr, &swap);
        std::swap(x0, y0);
        std::swap(x1, y1);
    }
    const double e = kNotchEar, r0 = std::min(kFloatRadius + 2, thickness / 2.0 - 1);
    const double rad = std::min(r0 + (expandedRadius - r0) * t, std::min(x1 - x0, y1 - y0) / 2.0);
    if (C.flip) { cairo_translate(cr, 0, y0 + y1); cairo_scale(cr, 1, -1); }
    cairo_new_sub_path(cr);
    cairo_move_to(cr, x0 - e, y0);
    cairo_arc(cr, x0 - e, y0 + e, e, -M_PI / 2, 0);
    cairo_line_to(cr, x0, y1 - rad);
    cairo_arc_negative(cr, x0 + rad, y1 - rad, rad, M_PI, M_PI / 2);
    cairo_line_to(cr, x1 - rad, y1);
    cairo_arc_negative(cr, x1 - rad, y1 - rad, rad, M_PI / 2, 0);
    cairo_line_to(cr, x1, y0 + e);
    cairo_arc(cr, x1 + e, y0 + e, e, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
    cairo_restore(cr);
}

bool g_icTicking = false;
std::chrono::steady_clock::time_point g_icTickSince{}, g_icMenuTickSince{};
std::string g_icTickKey;
void icText(cairo_t* cr, PangoLayout* L, const std::string& s, double px, bool bold, double x, double cy, const Color& c, double alpha, double maxW, bool centered = false,
            std::chrono::steady_clock::time_point since = g_icTickSince) {
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_width(L, -1);
    const int fw = clkTextWidth(L, s, px, bold);
    if (fw <= maxW) {
        clkText(cr, L, s, px, bold, centered ? x + (maxW - fw) / 2 : x, cy, c, alpha);
        return;
    }
    int th = 0;
    pango_layout_get_pixel_size(L, nullptr, &th);
    constexpr double kGap = 36, kWait = 0.8, kSpeed = 42;
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count() - kWait;
    const double off = secs > 0 ? std::fmod(secs * kSpeed, fw + kGap) : 0;
    cairo_save(cr);
    cairo_rectangle(cr, x, cy - th / 2.0 - 1, maxW, th + 2);
    cairo_clip(cr);
    setSource(cr, c, alpha);
    if (off < fw) {
        cairo_move_to(cr, x - off, cy - th / 2.0);
        pango_cairo_show_layout(cr, L);
    }
    const double wrapX = fw + kGap - off;
    if (wrapX < maxW) {
        cairo_move_to(cr, x + wrapX, cy - th / 2.0);
        pango_cairo_show_layout(cr, L);
    }
    cairo_restore(cr);
    g_icTicking = true;
}

// The progress bar of the track card: where it is (also what a click or a drag on it seeks).
struct IcSeekGeom { double sx, sw, pad, mid; };
IcSeekGeom icSeekGeom(bool side) {
    if (side) return {kIcSideMusicH - 96, 80, 4, 30};
    const double imgX = kIcW - kIcMPad - kIcImg, tw = imgX - kIcMPad - 12;
    const double artistCy = kIcMPad + 14 + 14 + 6 + 9;
    return {kIcMPad, tw - 8, 4, (artistCy + 9 + (kIcH - kIcMPad - kIcPlay)) / 2.0};
}

void islandContentPaint(App& app, cairo_t* cr) {
    PangoLayout* L = pango_cairo_create_layout(cr);
    const IslandCard& C = app.ic;
    const MediaColors& K = app.media.col;
    const bool playing = app.musicStatus == "Playing";
    const bool side = C.vertical;
    const double artSize = side ? 86 : kIcImg;
    const double imgX = side ? kIcSideContentW - kIcMPad - artSize : kIcW - kIcMPad - kIcImg;
    const double imgY = side ? kIcMPad : kIcH - kIcMPad - kIcImg;
    cairo_surface_t* art = C.art ? C.art : app.musicArt;
    if (art) {
        cairo_save(cr);
        roundedRect(cr, imgX, imgY, artSize, artSize, kIcImgRadius);
        cairo_clip(cr);
        cairo_translate(cr, imgX, imgY);
        const double sc = artSize / cairo_image_surface_get_width(art);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, art, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        roundedRect(cr, imgX, imgY, artSize, artSize, kIcImgRadius);
        setSource(cr, app.color("surface_container_high"));
        cairo_fill(cr);
        drawIcon(cr, "music_note", imgX + (artSize - 48) / 2.0, imgY + (artSize - 48) / 2.0, 48, app.color("on_surface_variant"));
    }
    const double tw = side ? kIcSideContentW - 2 * kIcMPad : kIcPlayerTextW;
    const double titleCy = side ? 123 : kIcMPad + 14, artistCy = side ? 145 : titleCy + 14 + 6 + 9;
    icText(cr, L, musicTitleShown(app), side ? 15 : 22, true, kIcMPad, titleCy, app.color("on_surface"), 1, tw, true);
    icText(cr, L, app.musicArtist, side ? 12 : 14, false, kIcMPad, artistCy, app.color("on_surface_variant"), 1, tw, true);
    const double pos = mediaPositionNow(app.media), len = app.media.length;
    const IcSeekGeom SG = icSeekGeom(side);
    cairo_save(cr);
    if (side) {
        cairo_translate(cr, 0, kIcSideMusicH);
        cairo_rotate(cr, -M_PI / 2);
    }
    const double sx = SG.sx, sw = SG.sw, pad = SG.pad, eff = sw - 2 * pad, mid = SG.mid;
    const double v = len > 0 ? std::clamp(pos / len, 0.0, 1.0) : 0, hx = sx + pad + v * eff, handleW = 3;
    const double phase = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() * 1000.0 / 400.0;
    setSource(cr, K.primary);
    if (hx - handleW / 2 - 4 > sx + pad) wavyLine(cr, sx + pad, hx - handleW / 2 - 4, mid, 4, playing ? 0.5 : 0, 5, sw, phase);
    roundedRect(cr, hx - handleW / 2, mid - 12, handleW, 24, handleW / 2);
    cairo_fill(cr);
    const double tx0 = hx + handleW / 2 + 4, tx1 = sx + sw - pad;
    if (tx1 > tx0) {
        roundedRect(cr, tx0, mid - 2, tx1 - tx0, 4, 2);
        setSource(cr, K.secondaryContainer);
        cairo_fill(cr);
        cairo_new_path(cr);
        cairo_arc(cr, tx1 - 1.5, mid, 1.5, 0, 2 * M_PI);
        setSource(cr, K.primary);
        cairo_fill(cr);
    }
    cairo_restore(cr);
    for (const IcItem& it : icItems(side)) {
        const bool hot = C.hover == it.id, down = C.pressed == it.id;
        const Rect r = it.r;
        cairo_new_path(cr);
        cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
        if (it.id == 1) {
            setSource(cr, down ? K.primaryActive : hot ? K.primaryHover : K.primary);
            cairo_fill(cr);
            drawIcon(cr, playing ? "pause" : "play_arrow", r.x + (r.w - 26) / 2, r.y + (r.h - 26) / 2, 26, K.onPrimary, true);
        } else {
            if (hot || down) {
                setSource(cr, down ? K.secondaryContainerActive : K.secondaryContainer);
                cairo_fill(cr);
            }
            drawIcon(cr, it.id == 0 ? "skip_previous" : "skip_next", r.x + (r.w - 24) / 2, r.y + (r.h - 24) / 2, 24, hot || down ? K.onSecondaryContainer : K.primary, true);
        }
    }
    g_object_unref(L);
}

void islandNotifPaint(App& app, cairo_t* cr) {
    const Notif* np = icNotifOf(app);
    if (!np) return;
    const Notif& n = *np;
    const IslandCard& C = app.ic;
    const bool side = C.vertical;
    const double x0 = side ? kIcPad : kIcPad + kIcNIcon + 14;
    const double tw = (side ? kIcSideNotifW : kIcW) - x0 - kIcPad;
    const double iconX = side ? (kIcSideNotifW - kIcNIcon) / 2 : kIcPad;
    const bool crit = n.urgency >= 2;
    const std::string shape = crit ? "SoftBurst" : app.cfg.notificationShape;
    shapePath(cr, shape, iconX, kIcPad, kIcNIcon);
    setSource(cr, app.color(crit ? "primary_container" : "secondary_container"));
    cairo_fill(cr);
    if (cairo_surface_t* pic = notifPicture(app, n)) {
        cairo_save(cr);
        shapePath(cr, shape, iconX, kIcPad, kIcNIcon);
        cairo_clip(cr);
        cairo_translate(cr, iconX, kIcPad);
        cairo_scale(cr, kIcNIcon / static_cast<double>(cairo_image_surface_get_width(pic)), kIcNIcon / static_cast<double>(cairo_image_surface_get_height(pic)));
        cairo_set_source_surface(cr, pic, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else if (cairo_surface_t* appIcon = app.cfg.notificationAppIcons ? notifAppIcon(app, n) : nullptr) {
        paintNotifAppIcon(cr, appIcon, shape, iconX, kIcPad, kIcNIcon, 32);
    } else {
        drawIcon(cr, notifSolarIcon(n), iconX + (kIcNIcon - 26) / 2.0, kIcPad + (kIcNIcon - 26) / 2.0, 26, app.color(crit ? "on_primary_container" : "on_secondary_container"), true);
    }
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double bodyTop = side ? kIcSideNotifBodyTop : kIcNBodyTop;
    if (side) {
        pango_layout_set_width(L, static_cast<int>(tw * PANGO_SCALE));
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        clkText(cr, L, notifAppLabel(n), 11, false, x0, kIcSideNotifAppCy, app.color("on_surface_variant"), 1, tw, 1);
        clkText(cr, L, n.summary, 15, true, x0, kIcSideNotifTitleCy, app.color("on_surface"), 1, tw, 1);
    } else {
        icText(cr, L, notifAppLabel(n), 11, false, x0, kIcNAppCy, app.color("on_surface_variant"), 1, tw - kIcNClosePx - 8);
        icText(cr, L, n.summary, 16, true, x0, kIcNTitleCy, app.color("on_surface"), 1, tw);
    }
    if (!n.body.empty()) {
        PangoFontDescription* fd = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(fd, 13 * PANGO_SCALE);
        pango_layout_set_font_description(L, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(L, static_cast<int>(tw * PANGO_SCALE));
        pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        pango_layout_set_height(L, -2);
        setNotifBody(L, n.body);
        setSource(cr, app.color("on_surface_variant"));
        cairo_move_to(cr, x0, bodyTop);
        pango_cairo_show_layout(cr, L);
        pango_layout_set_attributes(L, nullptr);
        pango_layout_set_height(L, -1);
        pango_layout_set_width(L, -1);
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    }
    for (const IcItem& it : g_icNotifItems) {
        const bool hot = C.hover == it.id, down = C.pressed == it.id;
        if (it.id == kIcNClose) {
            cairo_new_path(cr);
            cairo_arc(cr, it.r.x + it.r.w / 2, it.r.y + it.r.h / 2, it.r.w / 2, 0, 2 * M_PI);
            setSource(cr, app.color("on_surface"), hot || down ? 0.16 : 0.08);
            cairo_fill(cr);
            drawIcon(cr, "close", it.r.x + (it.r.w - 16) / 2, it.r.y + (it.r.h - 16) / 2, 16, app.color("on_surface_variant"), hot);
        } else if (it.id >= kIcNAct) {
            roundedRect(cr, it.r.x, it.r.y, it.r.w, it.r.h, it.r.h / 2);
            setSource(cr, app.color(crit ? "primary" : "secondary_container"));
            cairo_fill(cr);
            if (hot || down) {
                roundedRect(cr, it.r.x, it.r.y, it.r.w, it.r.h, it.r.h / 2);
                setSource(cr, app.color("on_surface"), down ? 0.16 : 0.1);
                cairo_fill(cr);
            }
            std::string label;
            for (const auto& a : n.actions) if (a.first == g_icNotifKeys[static_cast<size_t>(it.id - kIcNAct)]) { label = a.second; break; }
            if (side) {
                pango_layout_set_width(L, static_cast<int>((it.r.w - 16) * PANGO_SCALE));
                pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
            }
            clkText(cr, L, label, 13, false, it.r.x, it.r.y + it.r.h / 2, app.color(crit ? "on_primary" : "on_secondary_container"), 1, it.r.w, 1);
        }
    }
    g_object_unref(L);
}

// The pill's spring: boing is underdamped (it passes the entry and settles), the other animation styles are critically damped. The icon sizes
// follow the pill, so they swell and shrink with it.
int icPowerTarget(const App&, const IslandCard& C) { return C.hover >= kIcPSlot ? C.hover - kIcPSlot : g_icPSel; }
void icPowerStep(App& app, std::chrono::steady_clock::time_point now) {
    const IslandCard& C = app.ic;
    const int target = icPowerTarget(app, C);
    const double dt = g_icPLast.time_since_epoch().count() == 0 ? 0.016 : std::min(0.05, std::chrono::duration<double>(now - g_icPLast).count());
    g_icPLast = now;
    const double litTarget = target >= 0 ? 1.0 : 0.0;
    if (target >= 0 && g_icPLit < 0.02) { g_icPPos = target; g_icPVel = 0; }
    if (!g_animEnabled) { g_icPLit = litTarget; if (target >= 0) { g_icPPos = target; g_icPVel = 0; } }
    else {
        const double speed = g_animSpeed / 100.0, k = 380 * speed * speed, zeta = g_animStyle == "boing" ? 0.42 : 1.0, c = 2 * zeta * std::sqrt(k);
        if (target >= 0)
            for (int step = 0; step < 4; step++) {
                const double h = dt / 4;
                g_icPVel += (k * (target - g_icPPos) - c * g_icPVel) * h;
                g_icPPos += g_icPVel * h;
            }
        g_icPLit += std::clamp(litTarget - g_icPLit, -1.0, 1.0) * std::min(1.0, dt * 14 * speed);
        if (std::fabs(litTarget - g_icPLit) < 0.01) g_icPLit = litTarget;
    }
    g_icPMoving = std::fabs(litTarget - g_icPLit) > 0.001 || (target >= 0 && (std::fabs(target - g_icPPos) > 0.002 || std::fabs(g_icPVel) > 0.01));
}

void islandPowerPaint(App& app, cairo_t* cr) {
    const bool side = app.ic.vertical;
    const auto items = icPowerItems(side);
    if (g_icPLit > 0.004) {
        const int i0 = std::clamp(static_cast<int>(std::floor(g_icPPos)), 0, kPowerCount - 2);
        const double f = g_icPPos - i0;
        const size_t a = static_cast<size_t>(i0), b = a + 1;
        const Rect& from = items[a].r;
        const Rect& to = items[b].r;
        const double x = from.x + (to.x - from.x) * f, y = from.y + (to.y - from.y) * f;
        const double width = from.w + (to.w - from.w) * f;
        const double danger = std::clamp(g_icPPos - (kPowerCount - 2), 0.0, 1.0);
        roundedRect(cr, x + 2, y, width - 4, from.h, side ? from.h / 2 : 26);
        setSource(cr, mixColor(app.color("error_container"), app.color("primary_container"), danger), g_icPLit);
        cairo_fill(cr);
    }
    PangoLayout* L = pango_cairo_create_layout(cr);
    for (int i = 0; i < kPowerCount; i++) {
        const bool dangerSlot = i == kPowerCount - 1, armed = g_icPArmed == i;
        const double prox = std::clamp(1 - std::fabs(i - g_icPPos), 0.0, 1.0) * g_icPLit;
        const Color rest = app.color(dangerSlot ? "error" : "on_surface"), lit = app.color(dangerSlot ? "on_error_container" : "on_primary_container");
        const Color ink = mixColor(lit, rest, prox);
        const Rect& r = items[static_cast<size_t>(i)].r;
        const double isz = side ? 20 + 4 * prox : 26 + 12 * prox;
        const double cx = r.x + (side ? 22 : r.w / 2), cy = r.y + (side ? r.h / 2 : kIcPIconCy);
        drawIcon(cr, armed ? "check-circle" : kPowerActions[i].icon, cx - isz / 2, cy - isz / 2, isz, ink, prox > 0.5);
        const double tx = side ? 42 : 0, tw = r.w - tx - (side ? 8 : 0);
        if (side) {
            pango_layout_set_width(L, static_cast<int>(tw * PANGO_SCALE));
            pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        }
        clkText(cr, L, armed ? i18n::tr("Confirm") : i18n::tr(kPowerActions[i].label), side ? 12 : kIcPLabelPx, false,
                r.x + tx, side ? cy : r.y + kIcPLabelCy, ink, 1, tw, side ? 0 : 1);
    }
    g_object_unref(L);
}

constexpr double kIcTrackCover = 28, kIcTrackPad = 6, kIcTrackGap = 10;
void islandTrackPaint(App& app, cairo_t* cr) {
    const double W = app.ic.exp.w, cy = app.ic.exp.h / 2.0, tx = kIcTrackPad + kIcTrackCover + kIcTrackGap;
    const double tw = W - tx - kIcTrackGap - kIcTrackCover - kIcTrackPad;
    cairo_save(cr);
    cairo_new_path(cr);
    cairo_arc(cr, kIcTrackPad + kIcTrackCover / 2, cy, kIcTrackCover / 2, 0, 2 * M_PI);
    if (app.musicArt) {
        cairo_clip(cr);
        cairo_translate(cr, kIcTrackPad, cy - kIcTrackCover / 2);
        const double sc = kIcTrackCover / cairo_image_surface_get_width(app.musicArt);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, app.musicArt, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
        cairo_paint(cr);
    } else {
        setSource(cr, app.color("surface_container_high"));
        cairo_fill(cr);
    }
    cairo_restore(cr);
    if (!app.musicArt) drawIcon(cr, "music_note", kIcTrackPad + (kIcTrackCover - 16) / 2.0, cy - 8, 16, app.color("on_surface_variant"));
    PangoLayout* L = pango_cairo_create_layout(cr);
    icText(cr, L, g_icLive.label, 13, true, tx, cy - 5, app.color("on_surface"), 1, tw);
    icText(cr, L, g_icLive.value, 11, false, tx, cy + 6, app.color("on_surface_variant"), 1, tw);
    g_object_unref(L);
    drawIcon(cr, "music_note", W - kIcTrackPad - kIcTrackCover + (kIcTrackCover - 18) / 2.0, cy - 9, 18, app.color("primary"));
}

void islandMeterPaint(const App& app, cairo_t* cr) {
    constexpr double top = 40, bottom = kIcMeterH - 34, trackW = 8;
    const double cx = app.ic.exp.w / 2.0;
    const bool brightness = g_icLive.key == "brightness";
    const double level = osdLevel(app, brightness ? OsdBrightness : OsdVolume);
    const Color fill = app.color(!brightness && !app.muted && volLoud(app.volume) ? "tertiary" : "primary");
    drawIcon(cr, g_icLive.icon.c_str(), cx - kIcLiveIcon / 2, 12, kIcLiveIcon, app.color("on_surface"), true);

    const double x = cx - trackW / 2;
    roundedRect(cr, x, top, trackW, bottom - top, trackW / 2);
    setSource(cr, app.color("secondary_container"));
    cairo_fill(cr);
    if (level > 0) {
        const double h = std::max(trackW, (bottom - top) * level);
        roundedRect(cr, x, bottom - h, trackW, h, trackW / 2);
        setSource(cr, fill);
        cairo_fill(cr);
    }

    PangoLayout* layout = pango_cairo_create_layout(cr);
    clkText(cr, layout, g_icLive.value + "%", 12, true, 0, kIcMeterH - 18,
            app.color("on_surface"), 1, app.ic.exp.w, 1);
    g_object_unref(layout);
}

void islandSideLivePaint(const App& app, cairo_t* cr) {
    const double w = islandCardW(app), cx = w / 2;
    const bool track = g_icLive.track;
    const double iconY = track ? 18 : 16, artSize = track ? 52 : 40;
    constexpr double textPad = 8;
    if (track && app.musicArt) {
        cairo_save(cr);
        roundedRect(cr, cx - artSize / 2, iconY, artSize, artSize, artSize / 2);
        cairo_clip(cr);
        drawWsAppIcon(cr, app.musicArt, cx, iconY + artSize / 2, artSize);
        cairo_restore(cr);
    } else if (g_icLive.dot) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, iconY + artSize / 2, 6, 0, 2 * M_PI);
        setSource(cr, app.color("error"));
        cairo_fill(cr);
    } else {
        drawIcon(cr, track ? "music_note" : g_icLive.icon.c_str(),
                 cx - kIcLiveIcon / 2, iconY + (artSize - kIcLiveIcon) / 2, kIcLiveIcon,
                 app.color(g_icLive.iconRole.c_str()), true);
    }
    PangoLayout* layout = pango_cairo_create_layout(cr);
    pango_layout_set_width(layout, static_cast<int>((w - 2 * textPad) * PANGO_SCALE));
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    if (!track) {
        pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_height(layout, -2);
    }
    clkText(cr, layout, g_icLive.label, 12, track, textPad, track ? 90 : 76,
            app.color(track ? "on_surface" : "on_surface_variant"), 1, w - 2 * textPad, track ? 1 : 0);
    pango_layout_set_height(layout, -1);
    pango_layout_set_alignment(layout, PANGO_ALIGN_LEFT);
    clkText(cr, layout, g_icLive.value, track ? 11 : 14, !track, textPad, track ? 114 : 108,
            app.color(track ? "on_surface_variant" : g_icLive.valueRole.c_str()), 1, w - 2 * textPad, 1);
    g_object_unref(layout);
}

void islandLivePaint(App& app, cairo_t* cr) {
    if (islandVerticalMeter(app)) { islandMeterPaint(app, cr); return; }
    if (g_icLive.key == "workspace" && app.ic.bar) {
        const Bar& bar = *app.ic.bar;
        const bool side = app.ic.vertical;
        const double w = app.ic.exp.w, h = app.ic.exp.h;
        const int count = wsShown(app);
        const bool ticks = barStyleWs(app);
        const double pitch = ticks ? (side ? 16 : 12) : (side ? 16 : 22);
        const auto placement = wsPlacement(bar, count * pitch, side);
        const double begin = std::max(0.0, ((side ? h : w) - placement.total) / 2);
        auto* layout = pango_cairo_create_layout(cr);
        for (int slot = 1; slot <= count; ++slot) {
            const int id = wsIdOf(bar, slot);
            const bool active = wsIsActive(bar, slot), busy = app.occupied.count(id) > 0;
            const double at = begin + placement.regular + (slot - 0.5) * pitch;
            const double cx = side ? w / 2 : at, cy = side ? at : h / 2;
            const Color ink = app.color(active ? "primary" : busy ? "on_surface_variant" : "outline_variant");
            if (ticks) {
                const double length = wsTickLen(bar, slot), tw = side ? length : kWsTickW, th = side ? kWsTickW : length;
                roundedRect(cr, cx - tw / 2, cy - th / 2, tw, th, kWsTickW / 2);
                setSource(cr, wsTickColor(bar, slot));
                cairo_fill(cr);
            } else if (iconStyleWs(app)) {
                if (auto* icon = wsAppIcon(app, id)) drawWsAppIcon(cr, icon, cx, cy, 15);
                else if (id >= 1 && id <= static_cast<int>(std::size(kSideWsIcons)))
                    drawIcon(cr, kSideWsIcons[id - 1], cx - 7.5, cy - 7.5, 15, ink, active);
                else clkText(cr, layout, wsNumberText(app, id), 9, true, cx - 8, cy, ink, 1, 16, 1);
            } else if (numberedStyle(app) || ringStyleWs(app) || pillStyle(app) || m3Ws(app)) {
                roundedRect(cr, cx - 8, cy - 7, 16, 14, numberedStyle(app) ? 4 : 7);
                setSource(cr, app.color(active ? "primary_container" : "surface_container_high"));
                if (!active && ringStyleWs(app)) { cairo_set_line_width(cr, 1); cairo_stroke(cr); }
                else cairo_fill(cr);
                if (auto* icon = wsAppIcon(app, id)) drawWsAppIcon(cr, icon, cx, cy, 12);
                else clkText(cr, layout, wsNumberText(app, id), 8, true, cx - 8, cy,
                             active ? app.color("on_primary_container") : ink, 1, 16, 1);
            } else {
                roundedRect(cr, cx - (active ? 5 : 3), cy - 3, active ? 10 : 6, 6, 3);
                setSource(cr, ink);
                cairo_fill(cr);
            }
        }
        const auto badge = [&](Hit id, double at, double length) {
            at += begin;
            const Rect rect = side ? Rect{10, at, w - 20, length} : Rect{at, (h - 24) / 2, length, 24};
            drawSpecialWorkspace(cr, pango_layout_get_context(layout), bar, rect, side, id);
        };
        if (const auto* name = wsSpecialName(bar))
            badge(HitSpecialWs, placement.overlay, side ? kSpecialWsInitialHeight : wsSpecialLength(app, *name));
        if (placement.showCompact)
            badge(HitSpecialWsCompact, placement.compact, side ? kSpecialWsInitialHeight : wsSpecialCompactWidth(bar, app.monitorWorkspaces.special.size()));
        if (placement.showClosed)
            badge(HitSpecialWsClosed, placement.closed, side ? kSpecialWsInitialHeight : wsSpecialCompactWidth(bar, app.closedSpecial));
        g_object_unref(layout);
        return;
    }
    if (app.ic.vertical) { islandSideLivePaint(app, cr); return; }
    if (g_icLive.track) { islandTrackPaint(app, cr); return; }
    const double W = app.ic.exp.w, cy = app.ic.exp.h / 2.0;
    PangoLayout* L = pango_cairo_create_layout(cr);
    if (g_icLive.dot) {
        cairo_new_path(cr);
        cairo_arc(cr, kIcLivePadL + kIcLiveIcon / 2, cy, 6, 0, 2 * M_PI);
        setSource(cr, app.color("error"));
        cairo_fill(cr);
    } else {
        drawIcon(cr, g_icLive.icon.c_str(), kIcLivePadL, cy - kIcLiveIcon / 2, kIcLiveIcon, app.color(g_icLive.iconRole.c_str()), true);
    }
    if (!g_icLive.label.empty()) clkText(cr, L, g_icLive.label, 13, false, kIcLivePadL + kIcLiveIcon + kIcLiveGap, cy, app.color("on_surface"));
    if (!g_icLive.value.empty()) clkText(cr, L, g_icLive.value, 14, true, 0, cy, app.color(g_icLive.valueRole.c_str()), 1, W - kIcLivePadR, 2);
    g_object_unref(L);
}

void islandRecPaint(App& app, cairo_t* cr) {
    const IslandCard& C = app.ic;
    const bool side = C.vertical;
    const double cy = side ? 24 : kIcRecH / 2;
    const long sec = static_cast<long>(std::chrono::duration<double>(std::chrono::steady_clock::now() - g_recStartAt).count());
    cairo_new_path(cr);
    cairo_arc(cr, side ? kIcSideRecW / 2 : 30, cy, 7, 0, 2 * M_PI);
    setSource(cr, app.color("error"), sec % 2 == 0 ? 1.0 : 0.55);
    cairo_fill(cr);
    PangoLayout* L = pango_cairo_create_layout(cr);
    if (side) {
        clkText(cr, L, "REC", 11, true, 0, 48, app.color("on_surface_variant"), 1, kIcSideRecW, 1);
        clkText(cr, L, recElapsed(), 14, true, 4, 69, app.color("on_surface"), 1, kIcSideRecW - 8, 1);
    } else clkText(cr, L, recElapsed(), 24, true, 48, cy, app.color("on_surface"));
    const IcItem b = icRecItem(side);
    const bool hot = C.hover == kIcRecStop, down = C.pressed == kIcRecStop;
    cairo_new_path(cr);
    cairo_arc(cr, b.r.x + b.r.w / 2, b.r.y + b.r.h / 2, b.r.w / 2, 0, 2 * M_PI);
    setSource(cr, app.color("error"), down ? 1.0 : hot ? 0.9 : 0.75);
    cairo_fill(cr);
    roundedRect(cr, b.r.x + b.r.w / 2 - 8, b.r.y + b.r.h / 2 - 8, 16, 16, 4);
    setSource(cr, app.color("on_error"));
    cairo_fill(cr);
    g_object_unref(L);
}

std::string islandUptime() {
    std::ifstream f("/proc/uptime");
    double secs = 0;
    f >> secs;
    const long m = static_cast<long>(secs) / 60, d = m / 1440, h = (m % 1440) / 60;
    return std::string(i18n::tr("Uptime")) + " \u2022 " + (d > 0 ? std::to_string(d) + "d " : "") + (d > 0 || h > 0 ? std::to_string(h) + "h " : "") + std::to_string(m % 60) + "m";
}
Color icUtilityColor(const App& app, bool hot);

void islandIdlePaint(App& app, cairo_t* cr) {
    UserW& X = app.userW;
    const IslandCard& C = app.ic;
    const bool side = C.vertical;
    const double ear = C.notch && !side ? kNotchEar : 0;
    const double hx0 = -ear, hw = (side ? kIcSideContentW : kIcW) + 2 * ear;
    cairo_save(cr);
    cairo_push_group(cr);
    if (X.hero) {
        cairo_save(cr);
        const double pw = cairo_image_surface_get_width(X.hero), ph = cairo_image_surface_get_height(X.hero), sc = std::max(hw / pw, kIcBanner / ph);
        cairo_translate(cr, hx0 + (hw - pw * sc) / 2, (kIcBanner - ph * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, X.hero, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        cairo_rectangle(cr, hx0, 0, hw, kIcBanner);
        setSource(cr, app.color("primary_container"));
        cairo_fill(cr);
    }
    cairo_pop_group_to_source(cr);
    cairo_pattern_t* fade = cairo_pattern_create_linear(0, 0, 0, kIcBanner);
    const double imageAlpha = app.cfg.islandTransparent ? 0.55 : 1.0;
    cairo_pattern_add_color_stop_rgba(fade, 0, 0, 0, 0, imageAlpha);
    cairo_pattern_add_color_stop_rgba(fade, 0.45, 0, 0, 0, imageAlpha);
    cairo_pattern_add_color_stop_rgba(fade, 1, 0, 0, 0, 0);
    cairo_mask(cr, fade);
    cairo_pattern_destroy(fade);
    cairo_restore(cr);
    const double upCy = side ? 126 : kIcH - kIcEdge - 7;
    const double nameCy = upCy - 7 - 1 - 8, ay = nameCy - 8 - 2 - kIcAv;
    const double ax = side ? (kIcSideContentW - kIcAv) / 2 : kIcEdge;
    cairo_new_path(cr);
    cairo_arc(cr, ax + kIcAv / 2, ay + kIcAv / 2, kIcAv / 2 + 3, 0, 2 * M_PI);
    setSource(cr, app.color("surface"));
    cairo_fill(cr);
    cairo_save(cr);
    cairo_new_path(cr);
    cairo_arc(cr, ax + kIcAv / 2, ay + kIcAv / 2, kIcAv / 2, 0, 2 * M_PI);
    cairo_clip(cr);
    if (X.face) {
        const double pw = cairo_image_surface_get_width(X.face), ph = cairo_image_surface_get_height(X.face), sc = std::max(kIcAv / pw, kIcAv / ph);
        cairo_translate(cr, ax + (kIcAv - pw * sc) / 2, ay + (kIcAv - ph * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, X.face, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
    } else {
        setSource(cr, app.color("primary_container"));
        cairo_paint(cr);
    }
    cairo_restore(cr);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double tw = side ? kIcSideContentW - 2 * kIcEdge
                           : kIcW - 2 * kIcEdge - (kIcSettingsW + kIcRound + kIcPowerW + 2 * kIcRoundGap) - 10;
    pango_layout_set_width(L, static_cast<int>(tw * PANGO_SCALE));
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
    if (side) clkText(cr, L, X.name + "@" + X.host, 13, true, kIcEdge, nameCy, app.color("on_surface"), 1, tw, 1);
    else icText(cr, L, X.name + "@" + X.host, 13, true, kIcEdge, nameCy, app.color("on_surface"), 1, tw);
    clkText(cr, L, islandUptime(), 11, false, kIcEdge, upCy, app.color("on_surface_variant"), 0.8, tw, side ? 1 : 0);
    g_object_unref(L);
    for (const IcItem& it : icIdleItems(app)) {
        if (it.id != kIcSettings && it.id != kIcLock && it.id != kIcPower) continue;
        const bool hot = C.hover == it.id, down = C.pressed == it.id;
        const Rect r = it.r;
        roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        if (it.id == kIcSettings) {
            if (hot || down) { setSource(cr, app.color("on_surface"), down ? 0.14 : 0.08); cairo_fill_preserve(cr); }
            setSource(cr, app.color("outline"));
            cairo_set_line_width(cr, 1.5);
            cairo_stroke(cr);
            drawIcon(cr, "settings", r.x + (r.w - 18) / 2, r.y + (r.h - 18) / 2, 18, app.color("on_surface"), hot);
        } else if (it.id == kIcLock) {
            setSource(cr, app.color("secondary_container"));
            cairo_fill_preserve(cr);
            if (hot || down) { setSource(cr, app.color("on_secondary_container"), down ? 0.16 : 0.08); cairo_fill_preserve(cr); }
            cairo_new_path(cr);
            drawIcon(cr, "lock", r.x + (r.w - 18) / 2, r.y + (r.h - 18) / 2, 18, app.color("on_secondary_container"), hot);
        } else {
            setSource(cr, app.color("primary"));
            cairo_fill_preserve(cr);
            if (hot || down) { setSource(cr, app.color("on_primary"), down ? 0.16 : 0.1); cairo_fill_preserve(cr); }
            cairo_new_path(cr);
            drawIcon(cr, "power", r.x + (r.w - 18) / 2, r.y + (r.h - 18) / 2, 18, app.color("on_primary"), hot);
        }
        cairo_new_path(cr);
    }
}

std::string g_icArtKey;
bool g_icSizeMoving = false;
std::chrono::steady_clock::time_point g_icSizeLast{};
int g_icModeAtOpen = 0;
void islandSyncCover(App& app) {
    IslandCard& C = app.ic;
    if (g_icPowerMode || islandNotifShown(app) || g_icLive.active || islandShowsRec(app)) return;
    if (g_icPanel < 0) {
        UserW& X = app.userW;
        if (X.name.empty() || X.name != shownName(app) || X.heroPath != userHeroSource(app, X)) userRefresh(app, X);
        return;
    }
    if (g_icPanel != island_panels::Player) return;
    const std::string path = mediaCoverPath(app);
    if (g_icArtKey != app.musicArtUrl || (!C.art && !path.empty())) {
        if (C.art) { cairo_surface_destroy(C.art); C.art = nullptr; }
        if (!path.empty()) C.art = loadSquare(path, static_cast<int>(kIcImg * 2));
        g_icArtKey = app.musicArtUrl;
    }
    refreshMediaCoverIfNeeded(app);
}

void islandRegion(App& app) {
    IslandCard& C = app.ic;
    if (!C.open()) return;
    const double ear = C.notch ? kNotchEar : 0;
    wl_region* region = wl_compositor_create_region(app.compositor);
    const double earX = C.vertical ? 0 : ear, earY = C.vertical ? ear : 0;
    wl_region_add(region, static_cast<int>(C.exp.x - earX), static_cast<int>(C.exp.y - earY),
                  static_cast<int>(C.exp.w + 2 * earX), static_cast<int>(C.exp.h + 2 * earY));
    if (g_icMenu >= 0) {
        const Rect menu = icMenuRect(app);
        const int x = static_cast<int>(std::floor(std::min(C.exp.x, menu.x)));
        const int y = static_cast<int>(std::floor(menu.y));
        const int right = static_cast<int>(std::ceil(std::max(C.exp.x + C.exp.w, menu.x + menu.w)));
        wl_region_add(region, x, y, right - x, static_cast<int>(std::ceil(menu.h)));
    }
    wl_surface_set_input_region(C.surface, region);
    wl_region_destroy(region);
}

Color icUtilityColor(const App& app, bool hot) {
    const Color surface = app.color(hot ? "surface_container_highest" : "surface_container");
    const double dim = hot ? 0.70 : 0.43;
    return {surface.r * dim, surface.g * dim, surface.b * dim};
}

void icPanelButton(App& app, cairo_t* cr, const IcItem& item, const char* icon) {
    const Rect& r = item.r;
    const bool hot = app.ic.hover == item.id;
    roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
    setSource(cr, icUtilityColor(app, hot), 0.94);
    cairo_fill(cr);
    const double cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    if (item.id == kIcBackground && app.ic.vertical) cairo_rotate(cr, M_PI / 2);
    drawIcon(cr, icon, -9, -9, 18, app.color("on_surface"), hot);
    cairo_restore(cr);
    if (item.id == kIcBell && app.notifCount > 0) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx + 7, cy - 7, 3, 0, 2 * M_PI);
        setSource(cr, app.color("error"));
        cairo_fill(cr);
    }
}

void icPaintMenu(App& app, cairo_t* cr) {
    const Rect menu = icMenuRect(app);
    roundedRect(cr, menu.x, menu.y, menu.w, menu.h, 20);
    setSource(cr, icUtilityColor(app, false));
    cairo_fill(cr);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    const Color ink = app.color("on_surface"), subtle = app.color("on_surface_variant");
    const auto items = icMenuItems(app);
    if (g_icMenu == island_panels::Controls) {
        const char* icons[] = {"bell", "moon", "camera", "settings", "wi-fi-router", "bluetooth"};
        const char* labels[] = {"Do not disturb", "Night light", "Screenshot", "Settings", "Wi-Fi", "Bluetooth"};
        const bool active[] = {app.cfg.doNotDisturb != 0, app.cc.night == "on", false, false,
                               ccPowerState(app.cc, true) == "on", ccPowerState(app.cc, false) == "on"};
        for (const auto& item : items) {
            const int i = item.id - kIcRow;
            const Rect& r = item.r;
            const bool hot = app.ic.hover == item.id;
            roundedRect(cr, r.x, r.y, r.w, r.h, active[i] ? 15 : 23);
            setSource(cr, active[i] ? app.color("primary_container") : app.color("surface_container_highest"), hot ? 1 : 0.82);
            cairo_fill(cr);
            const Color label = active[i] ? app.color("on_primary_container") : ink;
            drawIcon(cr, icons[i], r.x + 10, r.y + 14, 18, label, active[i]);
            clkText(cr, layout, i18n::tr(labels[i]), 11, true, r.x + 35, r.y + r.h / 2, label, 1, r.w - 43);
        }
    } else if (g_icMenu == kIcBackgroundMenu) {
        for (const auto& item : items) {
            const auto& r = item.r;
            const bool reset = item.id == kIcReset;
            if (app.ic.hover == item.id) {
                roundedRect(cr, r.x, r.y, r.w, r.h, 8);
                setSource(cr, ink, 0.10);
                cairo_fill(cr);
            }
            drawIcon(cr, reset ? "restart" : "gallery", r.x + 8, r.y + 11, 18, ink);
            clkText(cr, layout, i18n::tr(reset ? "Reset background" : "Pick background"), 12, false,
                    r.x + 34, r.y + r.h / 2, ink, 1, r.w - 42);
        }
    } else {
        if (items.empty()) clkText(cr, layout, i18n::tr("No notifications"), 13, false, menu.x + 8, menu.y + menu.h / 2, subtle, 1, menu.w - 16, 1);
        else clkText(cr, layout, i18n::tr("Notifications"), 12, true, menu.x + 12, menu.y + 20, ink, 1, menu.w - 100);
        for (const auto& item : items) {
            if (item.id == kIcClearNotifications) {
                const Rect& r = item.r;
                roundedRect(cr, r.x, r.y, r.w, r.h, r.h / 2);
                setSource(cr, ink, app.ic.hover == item.id ? 0.20 : 0.10);
                cairo_fill(cr);
                drawIcon(cr, "trash-bin-minimalistic", r.x + 9, r.y + 7, 15, ink);
                clkText(cr, layout, i18n::tr("Clear"), 11, true, r.x + 28, r.y + r.h / 2, ink, 1, r.w - 32);
                continue;
            }
            const auto& n = app.notifs[item.id - kIcRow];
            const Rect& r = item.r;
            roundedRect(cr, r.x, r.y, r.w, r.h, 10);
            setSource(cr, ink, app.ic.hover == item.id ? 0.18 : 0.08);
            cairo_fill(cr);
            std::string message = n.summary;
            if (!n.body.empty()) {
                setNotifBody(layout, n.body);
                if (!message.empty()) message += " · ";
                message += pango_layout_get_text(layout);
                pango_layout_set_attributes(layout, nullptr);
            }
            std::replace_if(message.begin(), message.end(),
                            [](char ch) { return ch == '\n' || ch == '\r' || ch == '\t'; }, ' ');
            pango_layout_set_single_paragraph_mode(layout, true);
            icText(cr, layout, notifAppLabel(n), 10, false, r.x + 10, r.y + 10, subtle, 1, r.w - 20, false, g_icMenuTickSince);
            icText(cr, layout, message, 13, true, r.x + 10, r.y + 27, ink, 1, r.w - 20, false, g_icMenuTickSince);
        }
    }
    g_object_unref(layout);
}

void icPaintPanel(App& app, cairo_t* cr) {
    using namespace island_panels;
    if (g_icPanel == Player) { islandContentPaint(app, cr); return; }
    const bool side = app.ic.vertical;
    const double w = icPanelWidth(app);
    const Color ink = app.color("on_surface"), subtle = app.color("on_surface_variant");
    PangoLayout* layout = pango_cairo_create_layout(cr);
    const auto items = icPanelItems(app);
    if (g_icPanel == Volume) {
        for (size_t i = 0; i < items.size(); i += 2) {
            const int index = (items[i].id - kIcRow) / 2 - 1;
            const AudioApp* stream = index >= 0 ? &app.amenu.apps[index] : nullptr;
            const int pct = g_icMixerDrag.id == items[i + 1].id ? g_icMixerDrag.pct : stream ? stream->vol : app.volume;
            const bool muted = stream ? stream->muted : app.muted;
            icPanelButton(app, cr, items[i], muted ? "volume-cross" : stream ? "music-note" : "volume-loud");
            const Rect& r = items[i + 1].r;
            const double fraction = muted ? 0 : volFrac(app, pct);
            const std::string label = stream ? stream->name : i18n::tr("Output");
            if (side) {
                const double x = r.x + (r.w - 9) / 2;
                roundedRect(cr, x, r.y, 9, r.h, 4.5);
                setSource(cr, subtle, 0.24);
                cairo_fill(cr);
                if (fraction > 0) {
                    const double fill = r.h * fraction;
                    roundedRect(cr, x, r.y + r.h - fill, 9, fill, std::min(4.5, fill / 2));
                    setSource(cr, app.color("primary"));
                    cairo_fill(cr);
                }
                const double labelWidth = r.w + 12;
                pango_layout_set_width(layout, labelWidth * PANGO_SCALE);
                pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
                clkText(cr, layout, label, 9, true, r.x - 6, r.y + r.h + 12, ink, 1, labelWidth, 1);
            } else {
                clkText(cr, layout, label, 10, true, r.x, r.y + 7, ink, 1, r.w - 34);
                clkText(cr, layout, std::to_string(pct) + "%", 9, false, r.x, r.y + 7, subtle, 1, r.w, 2);
                roundedRect(cr, r.x, r.y + 17, r.w, 5, 2.5);
                setSource(cr, subtle, 0.25);
                cairo_fill(cr);
                const double filled = r.w * fraction;
                if (filled > 0) {
                    roundedRect(cr, r.x, r.y + 17, filled, 5, std::min(2.5, filled / 2));
                    setSource(cr, app.color("primary"));
                    cairo_fill(cr);
                }
            }
        }
    } else if (g_icPanel == Tray) {
        if (items.empty()) drawIcon(cr, "box", (w - 18) / 2, 12, 18, subtle);
        for (const auto& item : items) {
            if (auto* icon = app.tray[item.id - kIcRow].surf)
                drawTrayGlyph(cr, app, icon, item.r.x + (item.r.w - kTrayIcon) / 2,
                              item.r.y + (item.r.h - kTrayIcon) / 2, app.ic.hover == item.id ? 1 : 0.82);
            else icPanelButton(app, cr, item, "box");
        }
    } else if (g_icPanel == Weather) {
        if (!app.barWeather.ok) drawIcon(cr, "sun", (w - 20) / 2, (icPanelHeight(app) - 20) / 2, 20, subtle);
        else if (side) weatherSidePaint(cr, app, layout, {5, 3, w - 10, icPanelHeight(app) - 6}, false);
        else weatherBarPaint(cr, app, layout, 6, icPanelHeight(app) / 2.0);
    } else if (app.batPresent || lowPeripheral(app)) {
        if (!side) batteryBarPaint(cr, app, layout, 6, icPanelHeight(app) / 2.0, false);
        else {
            const auto* peripheral = app.batPresent ? nullptr : lowPeripheral(app);
            const int pct = peripheral ? peripheral->pct : app.batPct;
            const Color tone = app.color(peripheral || (!app.batCharging && pct <= app.cfg.batteryLow)
                ? "error" : app.batCharging ? "primary" : "on_surface");
            const double y = app.cfg.batteryPercent ? 8 : (icPanelHeight(app) - 22) / 2.0;
            drawIcon(cr, batteryIconName(app), (w - 22) / 2, y, 22, tone);
            if (app.cfg.batteryPercent)
                clkText(cr, layout, std::to_string(pct) + "%", 12, true, 0, y + 31, tone, 1, w, 1);
        }
    } else drawIcon(cr, "battery-full", (w - 20) / 2, (icPanelHeight(app) - 20) / 2, 20, subtle);

    g_object_unref(layout);
}

void icPaintHomeLinks(App& app, cairo_t* cr) {
    for (const auto& item : icCurrentItems(app)) {
        if (item.id == kIcBell) icPanelButton(app, cr, item, "bell");
        if (item.id == kIcControls) icPanelButton(app, cr, item, "tuning-2");
        if (item.id == kIcBackground) icPanelButton(app, cr, item, "menu-dots");
    }
}

void icPaintBase(App& app, cairo_t* cr, int mode) {
    if (mode == 2) islandRecPaint(app, cr);
    else { islandIdlePaint(app, cr); icPaintHomeLinks(app, cr); }
}

bool islandBarBody(const Bar& bar, double& x0, double& x1);

double icHorizontalLeft(double center, double width, double screenWidth, double inset) {
    return std::clamp(center - width / 2, inset, std::max(inset, screenWidth - inset - width));
}

void drawIslandCard(App& app) {
    IslandCard& C = app.ic;
    if (!C.open() || !C.configured || !C.bar) return;
    {
        const double th = islandCardH(app), tw = islandCardW(app);
        const auto nowT = std::chrono::steady_clock::now();
        const double dt = g_icSizeLast.time_since_epoch().count() == 0 ? 0.016 : std::min(0.05, std::chrono::duration<double>(nowT - g_icSizeLast).count());
        g_icSizeLast = nowT;
        const double k = g_animEnabled ? 1 - std::exp(-dt * 17 * g_animSpeed / 100.0) : 1.0;
        double nw = C.exp.w + (tw - C.exp.w) * k, nh = C.exp.h + (th - C.exp.h) * k;
        if (std::fabs(tw - nw) < 0.4) nw = tw;
        if (std::fabs(th - nh) < 0.4) nh = th;
        bool changed = false;
        if (nw != C.exp.w) {
            if (C.vertical) {
                if (C.flip) C.exp.x += C.exp.w - nw;
            } else {
                const double margin = app.cfg.frame + (C.notch ? 0 : kBarGap);
                const double surfaceLeft = margin - C.barOx;
                const double center = C.col.x + C.col.w / 2 + surfaceLeft;
                const double inset = app.cfg.frame + 12 + (C.notch ? kNotchEar : 0);
                C.exp.x = icHorizontalLeft(center, nw, C.bar->width + 2 * margin, inset) - surfaceLeft;
            }
            C.exp.w = nw;
            changed = true;
        }
        if (nh != C.exp.h) {
            C.exp.y += (C.exp.h - nh) * (C.vertical ? 0.5 : (C.flip ? 1.0 : 0.0));
            C.exp.h = nh;
            changed = true;
        }
        g_icSizeMoving = C.exp.w != tw || C.exp.h != th;
        if (changed) islandRegion(app);
        if (!g_icSizeMoving) g_icSizeLast = {};
    }
    if (g_icPowerMode) icPowerStep(app, std::chrono::steady_clock::now());
    islandSyncCover(app);
    if (const std::string key = app.musicTitle + "\n" + app.musicArtist; key != g_icTickKey) { g_icTickKey = key; g_icTickSince = std::chrono::steady_clock::now(); }
    g_icTicking = false;
    const int W = C.surfW, H = C.surfH;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, W, H, C.scale.factor(), "end4pC-island")) return;
    cairo_surface_t* surf = hf.surface;
    cairo_t* cr = mkcr(surf);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    const double r = std::max(0.0, C.anim.reveal), t = std::min(1.0, r);
    const Bar& bar = *C.bar;
    if (C.vertical && hasSlot(bar, "island")) {
        double start = 0, end = 0;
        if (islandBarBody(bar, start, end)) {
            C.col.y = C.barOy + start;
            C.col.h = end - start;
        }
    }
    BarInkScope inkScope(app);
    // Everything is drawn into one group and the body's curve cuts it ONCE at the end: a body filled first and a picture clipped to the same curve
    // after it would add their antialiased edges, and a dark fringe (dots on the notch's ears) would show round the picture.
    cairo_push_group(cr);
    const bool home = g_icPanel < 0 && !g_icPowerMode && !g_icLive.active && !islandNotifShown(app) && islandBaseMode(app) == 0;
    if (app.cfg.islandTransparent) setSource(cr, app.color("surface"), home ? 1.0 : kIslandTransparentAlpha);
    else if (bar.app->cfg.barFollowsFrame) setSource(cr, frameColorOf(*bar.app));
    else setSource(cr, app.color("surface"), app.cfg.barOpacity / 100.0);
    cairo_paint(cr);
    const double outA = 1 - std::clamp(t / 0.35, 0.0, 1.0);
    if (outA > 0.01 && hasSlot(bar, "island")) {
        PangoLayout* L = pango_cairo_create_layout(cr);
        cairo_save(cr);
        cairo_translate(cr, C.barOx, C.barOy);
        cairo_push_group(cr);
        islandPaint(cr, app, L, bar);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, outA);
        cairo_restore(cr);
        g_object_unref(L);
    }
    const double lin = std::clamp((t - 0.4) / 0.6, 0.0, 1.0), soft = lin * lin * (3 - 2 * lin);
    const bool banner = g_icPanel < 0 && !g_icPowerMode && !islandNotifShown(app) && !g_icLive.active && islandBaseMode(app) == 0;
    const double inA = g_icLive.active && g_icLive.track && !g_icPowerMode && !islandNotifShown(app) ? 1.0 : banner ? soft * soft : soft;
    if (inA > 0.01) {
        cairo_save(cr);
        cairo_translate(cr, C.exp.x, C.exp.y);
        if (g_animStyle == "slide") {
            const double shift = (C.flip ? 1 : -1) * 14 * (1 - inA);
            cairo_translate(cr, C.vertical ? shift : 0, C.vertical ? 0 : shift);
        }
        else if (g_animStyle == "zoom") {
            const double s = 0.9 + 0.1 * inA;
            cairo_translate(cr, C.exp.w / 2 * (1 - s), C.exp.h / 2 * (1 - s));
            cairo_scale(cr, s, s);
        }
        if (inA < 1.0) cairo_push_group(cr);
        if (g_icPowerMode) islandPowerPaint(app, cr);
        else if (islandNotifShown(app)) islandNotifPaint(app, cr);
        else if (g_icLive.active) islandLivePaint(app, cr);
        else if (g_icPanel >= 0) icPaintPanel(app, cr);
        else icPaintBase(app, cr, islandBaseMode(app));
        if (inA < 1.0) {
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, inA);
        }
        cairo_restore(cr);
    }
    cairo_pop_group_to_source(cr);
    cairo_new_path(cr);
    islandBodyPath(cr, C, r);
    cairo_fill(cr);
    if (g_icMenu >= 0 && !g_icPowerMode && !islandNotifShown(app) && !g_icLive.active && !popIsOut(C.anim)) icPaintMenu(app, cr);
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
    if (app.cfg.islandTransparent && r >= 0.999 && home) {
        C.stableBlurBounds = {};
        if (!C.blur.sent.empty()) sendBlurRegion(app, C.surface, C.blur, {});
    } else if (blurAvailable(app)) {
        const std::array<double, 6> bounds{C.exp.x, C.exp.y, C.exp.w, C.exp.h, double(W), double(H)};
        if (r != 1.0 || bounds != C.stableBlurBounds) {
            updateBlurRegion(app, C.surface, C.blur, W, H, [&](cairo_t* m) { islandBodyPath(m, C, r); cairo_fill(m); });
            C.stableBlurBounds = r == 1.0 ? bounds : decltype(bounds){};
        }
    } else C.stableBlurBounds = {};
    hidpi::present(C.surface, buffer, hf, C.scale);
}

void closeIslandCard(App& app, bool redraw) {
    IslandCard& C = app.ic;
    if (!C.open()) return;
    if (C.layer) zwlr_layer_surface_v1_destroy(C.layer);
    releaseBlurSurface(C.blur);
    hidpi::detach(C.scale);
    wl_surface_destroy(C.surface);
    C.surface = nullptr;
    C.layer = nullptr;
    C.configured = false;
    C.bar = nullptr;
    C.hover = C.pressed = -1;
    C.leaveAt = C.nextFrame = {};
    C.stableBlurBounds = {};
    g_icSizeMoving = false;
    g_icSizeLast = {};
    g_icNotif = 0;
    g_icLive.active = false;
    g_icPowerMode = false;
    g_icPanel = -1;
    g_icMenu = -1;
    g_icMixerDrag = {};
    g_icPSel = g_icPArmed = -1;
    g_icPLit = 0;
    g_icPLast = {};
    if (C.art) { cairo_surface_destroy(C.art); C.art = nullptr; }
    if (!app.userW.open() && app.userW.hero) { cairo_surface_destroy(app.userW.hero); app.userW.hero = nullptr; app.userW.heroPath.clear(); }
    C.anim = PopAnim{};
    app.onIsland = false;
    if (redraw) {
        drawAll(app);
        updateCursor(app);
    }
    malloc_trim(0);
}

void onIcConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    auto* app = static_cast<App*>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    const bool first = !app->ic.configured;
    if (first) app->ic.anim.animStart = std::chrono::steady_clock::now();
    app->ic.configured = true;
    drawIslandCard(*app);
    if (first) drawAll(*app);
}
void onIcClosed(void* d, zwlr_layer_surface_v1*) { closeIslandCard(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kIcListener = {onIcConfigure, onIcClosed};

bool islandBarBody(const Bar& bar, double& x0, double& x1) {
    const App& app = *bar.app;
    const double ix = slotX(bar, "island"), iw = islandExtent(app);
    if (app.cfg.barStyle == "split") {
        for (const auto& [a, b] : bar.segs) if (a <= ix + 0.5 && ix + iw <= b + 0.5) { x0 = a; x1 = b; return true; }
        return false;
    }
    for (const Rect& r : islandRects(bar)) if (r.x <= ix + 0.5 && ix + iw <= r.x + r.w + 0.5) { x0 = r.x; x1 = r.x + r.w; return true; }
    return false;
}

double placeSideIslandCard(IslandCard& C, const Bar& bar, double start, double end) {
    const App& app = *bar.app;
    const double margin = app.cfg.frame + (app.cfg.barStyle == "float" || app.cfg.barStyle == "island" ? kBarGap : 0);
    const double center = margin + (start + end) / 2.0;
    C.surfW = static_cast<int>(kIcSideNotifW + 2 * kIcRoom + kIcMenuW + kIcMenuGap);
    // Leave room for a notification with three actions to replace any open card.
    C.surfH = static_cast<int>(360 + 2 * (kIcRoom + kNotchEar));
    const double surfaceTop = center - C.surfH / 2.0;
    const double edge = C.flip ? C.surfW - kIcRoom : kIcRoom;
    const double cardW = islandCardW(app), cardH = islandCardH(app);
    C.exp = {edge - (C.flip ? cardW : 0), (C.surfH - cardH) / 2.0, cardW, cardH};
    C.col = {edge - (C.flip ? bar.height : 0), margin + start - surfaceTop, double(bar.height), end - start};
    C.barOx = C.col.x;
    C.barOy = margin - surfaceTop;
    return surfaceTop;
}

void openIslandCard(App& app, Bar* bar) {
    if (!bar || !bar->configured || !hasSlot(*bar, "island") || !app.layerShell || !app.compositor || !app.shm) return;
    IslandCard& C = app.ic;
    if (C.open()) return;
    double bx0 = 0, bx1 = 0;
    if (!islandBarBody(*bar, bx0, bx1)) return;
    if (!g_icPowerMode && !g_icLive.active && !islandNotifShown(app) && !islandShowsRec(app))
        icSelectPanel(app, islandSelectedPanel(app));
    C.vertical = sideBar(app);
    C.notch = app.cfg.barStyle == "split";
    C.flip = barAtEnd(app);
    const bool split = C.notch, atBottom = C.flip;
    double surfaceTop = 0, surfLeft = 0;
    if (C.vertical) {
        surfaceTop = placeSideIslandCard(C, *bar, bx0, bx1);
    } else {
        const double sideMargin = app.cfg.frame + (app.cfg.barStyle == "float" || app.cfg.barStyle == "island" ? kBarGap : 0);
        const double barH = bar->height, screenW = bar->width + 2.0 * sideMargin;
        const double cx = sideMargin + (bx0 + bx1) / 2.0;
        const double ear = split ? kNotchEar : 0;
        const double inset = app.cfg.frame + 12 + ear;
        const double maxCardW = std::max(kIcW, kIcPMax);
        const double expW = islandCardW(app), expLeft = icHorizontalLeft(cx, expW, screenW, inset);
        // A small panel can switch to Home, Player, or Power on the same surface.
        surfLeft = std::floor(icHorizontalLeft(cx, maxCardW, screenW, inset) - kIcOver - ear - kIcRoom);
        C.surfW = static_cast<int>(maxCardW + kIcMenuW + kIcMenuGap + 2 * (kIcOver + ear + kIcRoom));
        C.surfH = static_cast<int>(kIcH + kIcOver + 2 * kIcRoom);
        const double cardH = islandCardH(app);
        C.exp = {expLeft - surfLeft, 0, expW, cardH};
        C.col = {sideMargin + bx0 - surfLeft, 0, bx1 - bx0, barH};
        if (!atBottom) { C.col.y = kIcRoom; C.exp.y = kIcRoom; }
        else { C.col.y = C.surfH - kIcRoom - barH; C.exp.y = C.surfH - kIcRoom - cardH; }
        C.barOx = C.col.x - bx0;
        C.barOy = C.col.y;
    }
    C.bar = bar;
    C.hover = C.pressed = -1;
    C.configured = false;
    C.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, C.scale, C.surface, [&app] { drawIslandCard(app); });
    C.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, C.surface, bar->output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "end4pC-island-card");
    constexpr uint32_t kB = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM, kT = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP,
                       kL = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT, kR = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    const int edgeM = static_cast<int>(app.cfg.frame + (app.cfg.barStyle == "float" || app.cfg.barStyle == "island" ? kBarGap : 0) - kIcRoom);
    if (C.vertical) {
        zwlr_layer_surface_v1_set_anchor(C.layer, kT | (C.flip ? kR : kL));
        zwlr_layer_surface_v1_set_margin(C.layer, static_cast<int>(surfaceTop), C.flip ? edgeM : 0, 0, C.flip ? 0 : edgeM);
    } else {
        zwlr_layer_surface_v1_set_anchor(C.layer, (atBottom ? kB : kT) | kL);
        zwlr_layer_surface_v1_set_margin(C.layer, atBottom ? 0 : edgeM, 0, atBottom ? edgeM : 0, static_cast<int>(surfLeft));
    }
    zwlr_layer_surface_v1_set_size(C.layer, C.surfW, C.surfH);
    zwlr_layer_surface_v1_set_exclusive_zone(C.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(C.layer, g_icPowerMode ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    islandRegion(app);
    popStart(C.anim);
    zwlr_layer_surface_v1_add_listener(C.layer, &kIcListener, &app);
    wl_surface_commit(C.surface);
    if (C.art) { cairo_surface_destroy(C.art); C.art = nullptr; }
    g_icArtKey.clear();
    g_icTickKey.clear();
    g_icModeAtOpen = islandBaseMode(app);
    if (g_icPanel == island_panels::Player) pollMedia(app);
}

void retractIslandCard(App& app) {
    IslandCard& C = app.ic;
    if (!C.open() || popIsOut(C.anim)) return;
    if (!C.configured) { closeIslandCard(app); return; }
    popRetract(C.anim, std::chrono::steady_clock::now());
    C.hover = C.pressed = -1;
    drawIslandCard(app);
}

bool pointerOnIsland(const App& app) {
    return app.onIsland || (app.hoverBar && hitTest(*app.hoverBar, app.pointerX, app.pointerY) == HitIsland);
}

void islandHoverCheck(App& app) {
    if (!app.hoverBar || app.ic.open() || !islandActive(app) || app.cfg.islandClick) return;
    if (hitTest(*app.hoverBar, app.pointerX, app.pointerY) != HitIsland) return;
    if (anyPopupOpen(app)) return;
    openIslandCard(app, app.hoverBar);
}

std::chrono::milliseconds icFrameInterval(const App& app) {
    if (!app.ic.configured || g_icPowerMode) return std::chrono::milliseconds(0);
    if (g_icTicking) return std::chrono::milliseconds(16);
    return std::chrono::milliseconds(g_icPanel == island_panels::Player && app.musicStatus == "Playing" ? 33 : 0);
}

void tickIslandCard(App& app, std::chrono::steady_clock::time_point now) {
    IslandCard& C = app.ic;
    if (!C.open() || !C.configured) return;
    bool moving = false;
    if (popTick(C.anim, now, moving)) { closeIslandCard(app); return; }
    if (!popIsOut(C.anim)) {
        if (!islandActive(app)) { g_icNotif = 0; g_icLive.active = false; retractIslandCard(app); return; }
        if (g_icMenu >= 0 && g_icMenu != kIcBackgroundMenu && !islandPanelAvailable(app, static_cast<island_panels::Id>(g_icMenu))) {
            g_icMenu = -1;
            islandRegion(app);
            drawIslandCard(app);
        }
        if (g_icPanel >= 0 && (!islandPanelAvailable(app, static_cast<island_panels::Id>(g_icPanel)) ||
            (g_icPanel == island_panels::Player && app.musicStatus.empty()))) {
            g_icPanel = -1;
            drawIslandCard(app);
        }
        if (g_icPowerMode) C.leaveAt = {};
        else if (islandNotifShown(app)) {
            const Notif* n = icNotifOf(app);
            const bool held = pointerOnIsland(app);
            if (held && !n->sticky) g_icNotifUntil = now + std::chrono::milliseconds(app.cfg.notificationTimeout);
            C.leaveAt = {};
            if (!held && now >= g_icNotifUntil) { retractIslandCard(app); return; }
        } else if (g_icLive.active) {
            C.leaveAt = {};
            if (now >= g_icLiveUntil) { retractIslandCard(app); return; }
        } else {
            if (pointerOnIsland(app)) C.leaveAt = {};
            else if (C.leaveAt == std::chrono::steady_clock::time_point{}) C.leaveAt = now + std::chrono::milliseconds(kIcLeaveMs);
            else if (now >= C.leaveAt) { retractIslandCard(app); return; }
            if (g_icPanel < 0 && islandBaseMode(app) != g_icModeAtOpen) { retractIslandCard(app); return; }
        }
    }
    static long recSec = -1;
    const long nowSec = static_cast<long>(std::chrono::duration<double>(now - g_recStartAt).count());
    if (islandShowsRec(app) && !g_icPowerMode && !g_icLive.active && !islandNotifShown(app) && nowSec != recSec) { recSec = nowSec; drawIslandCard(app); }
    if (moving || (g_icPowerMode && g_icPMoving) || g_icSizeMoving) drawIslandCard(app);
    else if (const auto frame = icFrameInterval(app); frame.count() > 0 && now >= C.nextFrame) {
        C.nextFrame = now + frame;
        drawIslandCard(app);
    }
}
std::chrono::steady_clock::time_point islandCardWake(const App& app) {
    const IslandCard& C = app.ic;
    if (!C.open()) return std::chrono::steady_clock::time_point::max();
    const auto now = std::chrono::steady_clock::now();
    auto when = now + std::chrono::milliseconds(g_icSizeMoving || (g_icPowerMode && g_icPMoving) ? 16 : 100);
    if (const auto frame = icFrameInterval(app); frame.count() > 0)
        when = std::min(when, std::min(C.nextFrame, now + frame));
    if (C.configured) when = std::min(when, popWake(C.anim.phase, C.anim.settleAt, now));
    return when;
}

// A click or a drag on the progress bar of the track card seeks the player (the same message the Player panel sends).
bool g_icSeeking = false;
bool icSeekable(const App& app) {
    return app.ic.open() && !g_icPowerMode && !islandNotifShown(app) && !g_icLive.active && g_icPanel == island_panels::Player && !app.musicStatus.empty() && app.media.length > 0;
}
bool icOnSeekBar(const App& app) {
    const bool side = app.ic.vertical;
    const IcSeekGeom G = icSeekGeom(side);
    const double x = app.pointerX - app.ic.exp.x, y = app.pointerY - app.ic.exp.y;
    const double along = side ? kIcSideMusicH - y : x, cross = side ? x : y;
    return icSeekable(app) && along >= G.sx - 6 && along <= G.sx + G.sw + 6
           && cross >= G.mid - 14 && cross <= G.mid + 14;
}
void icSeekTo(App& app, bool final) {
    MediaPanel& M = app.media;
    const bool side = app.ic.vertical;
    const IcSeekGeom G = icSeekGeom(side);
    const double eff = G.sw - 2 * G.pad;
    const double x = side ? kIcSideMusicH - (app.pointerY - app.ic.exp.y) : app.pointerX - app.ic.exp.x;
    M.position = (eff > 0 ? std::clamp((x - G.sx - G.pad) / eff, 0.0, 1.0) : 0.0) * M.length;
    const auto now = std::chrono::steady_clock::now();
    M.polledAt = now;
    if (final) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.2f", M.position);
        mediaSend(app, {"position", buf});
    }
    drawIslandCard(app);
}

int islandItemUnder(const App& app) {
    if (g_icMenu >= 0 && icMenuRect(app).contains(app.pointerX, app.pointerY))
        return icItemAt(icMenuItems(app), app.pointerX, app.pointerY);
    return icItemAt(icCurrentItems(app), app.pointerX - app.ic.exp.x, app.pointerY - app.ic.exp.y);
}

void icMixerUpdate(App& app, bool final) {
    auto& drag = g_icMixerDrag;
    const Rect& r = drag.track;
    const double p = sideBar(app) ? 1 - (app.pointerY - app.ic.exp.y - r.y) / r.h
                                  : (app.pointerX - app.ic.exp.x - r.x) / r.w;
    drag.pct = std::lround(std::clamp(p, 0.0, 1.0) * app.cfg.volumeMax);
    const auto now = std::chrono::steady_clock::now();
    if (drag.pct != drag.sent && (final || now - drag.last >= std::chrono::milliseconds(75))) {
        const std::string value = std::to_string(drag.pct) + "%";
        if (drag.stream < 0)
            runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", value.c_str()});
        else {
            const auto stream = std::find_if(app.amenu.apps.begin(), app.amenu.apps.end(),
                [&](const AudioApp& item) { return item.index == drag.stream; });
            if (stream != app.amenu.apps.end())
                runDetached({"pactl", "set-sink-input-volume", std::to_string(drag.stream).c_str(), value.c_str()});
        }
        drag.sent = drag.pct;
        drag.last = now;
    }
    if (final) { drag = {}; startAudioDevicesJob(app); }
    drawIslandCard(app);
}

void islandCardMotion(App& app) {
    IslandCard& C = app.ic;
    if (!C.open() || popIsOut(C.anim) || C.anim.reveal < 0.9) return;
    if (g_icMixerDrag.id >= 0) { icMixerUpdate(app, false); return; }
    if (g_icSeeking) { icSeekTo(app, false); return; }
    const int hover = islandItemUnder(app);
    if (hover == C.hover) return;
    C.hover = hover;
    if (g_icPowerMode && g_icPArmed != hover - kIcPSlot) g_icPArmed = -1;
    drawIslandCard(app);
    updateCursor(app);
}

void islandCardButton(App& app, uint32_t button, bool pressed) {
    IslandCard& C = app.ic;
    if (popIsOut(C.anim) || C.anim.reveal < 0.9) return;
    if (button == 0x111) {
        if (pressed && g_icPanel == island_panels::Tray && !g_icPowerMode && !islandNotifShown(app) && !g_icLive.active) {
            const int id = islandItemUnder(app) - kIcRow;
            if (id >= 0 && id < static_cast<int>(app.tray.size()) && app.ic.bar) {
                trayClick(app, id, true);
            }
            return;
        }
        return;
    }
    if (button != 0x110) return;
    if (g_icSeeking && !pressed) { g_icSeeking = false; icSeekTo(app, true); return; }
    if (g_icMixerDrag.id >= 0 && !pressed) { icMixerUpdate(app, true); return; }
    const int k = islandItemUnder(app);
    if (pressed && g_icPanel == island_panels::Volume && !g_icPowerMode && !g_icLive.active && !islandNotifShown(app) && k >= kIcRow && (k - kIcRow) % 2) {
        const auto items = icPanelItems(app);
        const auto hit = std::find_if(items.begin(), items.end(), [k](const IcItem& item) { return item.id == k; });
        if (hit != items.end()) {
            const int index = (k - kIcRow) / 2 - 1;
            g_icMixerDrag.id = k;
            g_icMixerDrag.stream = index < 0 ? -1 : app.amenu.apps[index].index;
            g_icMixerDrag.track = hit->r;
            icMixerUpdate(app, false);
            return;
        }
    }
    if (pressed && k < 0 && icOnSeekBar(app)) { g_icSeeking = true; icSeekTo(app, false); return; }
    if (pressed) { C.pressed = k; drawIslandCard(app); return; }
    const int held = C.pressed;
    C.pressed = -1;
    if (held >= 0 && held == k && held == kIcRecStop && islandShowsRec(app) && !g_icPowerMode && !islandNotifShown(app) && !g_icLive.active) { stopRecording(app); retractIslandCard(app); return; }
    if (held >= 0 && held == k && g_icPowerMode) { islandPowerActivate(app, held - kIcPSlot); return; }
    if (held >= 0 && held == k && islandNotifShown(app)) {
        const uint32_t id = g_icNotif;
        if (held >= kIcNAct) notifInvoke(app, id, g_icNotifKeys[static_cast<size_t>(held - kIcNAct)]);
        else if (held == kIcNCard)
            for (const Notif& n : app.notifs)
                if (n.id == id) for (const auto& a : n.actions) if (a.first == "default") notifInvoke(app, id, "default");
        if (Notif* n = findNotif(app, id); n && app.bus && !n->closedSent) { notifyd_emit_closed(app.bus, id, 2); n->closedSent = true; }
        retractIslandCard(app);
        return;
    }
    if (g_icMenu == kIcBackgroundMenu && held == k && (held == kIcPick || held == kIcReset)) {
        if (held == kIcPick) { retractIslandCard(app); userPickImage(); }
        else { userSetImage(app, ""); islandRegion(app); drawIslandCard(app); }
        return;
    }
    if (held >= kIcBell && held == k) {
        if (held == kIcBell || held == kIcControls || held == kIcBackground) {
            const int menu = held == kIcBell ? island_panels::Notifications :
                             held == kIcControls ? island_panels::Controls : kIcBackgroundMenu;
            g_icMenu = g_icMenu == menu ? -1 : menu;
            if (g_icMenu == island_panels::Notifications) {
                g_icMenuTickSince = std::chrono::steady_clock::now();
                g_icNotifPage = 0;
                app.notifCount = 0;
                drawAll(app);
            }
            if (g_icMenu == island_panels::Controls) ccRunScript("status");
            islandRegion(app);
        } else if (g_icMenu == island_panels::Controls) {
            if (held == kIcRow) setDoNotDisturb(app, !app.cfg.doNotDisturb);
            if (held == kIcRow + 1) ccRunScript("toggle", "night");
            if (held == kIcRow + 2) { retractIslandCard(app); quickAction(app, 2); return; }
            if (held == kIcRow + 3) { retractIslandCard(app); toggleSettings(); return; }
            if (held == kIcRow + 4) ccToggleRadio(app, true);
            if (held == kIcRow + 5) ccToggleRadio(app, false);
        } else if (g_icMenu == island_panels::Notifications) {
            if (held == kIcClearNotifications) {
                while (!app.notifs.empty()) deleteNotif(app, app.notifs.back().id);
                app.notifCount = 0;
                g_icNotifPage = 0;
                islandRegion(app);
                drawAll(app);
                drawIslandCard(app);
                return;
            }
            const size_t i = held - kIcRow;
            if (i < app.notifs.size()) {
                notifInvoke(app, app.notifs[i].id, "default");
                retractIslandCard(app);
                return;
            }
        } else if (g_icPanel == island_panels::Volume) {
            const int offset = held - kIcRow, index = offset / 2 - 1;
            if (index >= static_cast<int>(app.amenu.apps.size())) return;
            AudioApp* stream = index >= 0 ? &app.amenu.apps[index] : nullptr;
            const std::string target = stream ? std::to_string(stream->index) : "@DEFAULT_AUDIO_SINK@";
            if (offset % 2 == 0) {
                if (stream) {
                    stream->muted = !stream->muted;
                    runDetached({"pactl", "set-sink-input-mute", target.c_str(), stream->muted ? "1" : "0"});
                } else runDetached({"wpctl", "set-mute", target.c_str(), "toggle"});
            }
        } else if (g_icPanel == island_panels::Tray) trayClick(app, held - kIcRow, false);
        drawIslandCard(app);
        return;
    }
    if (held >= 0 && held == k && g_icPanel < 0) {
        retractIslandCard(app);
        if (held == kIcLock) startLock();
        else if (held == kIcSettings) toggleSettings();
        else if (held == kIcPower) openPowerMenu(app);
        return;
    }
    if (held >= 0 && held <= 2 && held == k) {
        const char* verb = held == 0 ? "previous" : held == 1 ? "play-pause" : "next";
        mediaSend(app, {verb});
    }
    drawIslandCard(app);
}

void islandNotify(App& app, uint32_t id) {
    const Notif* n = nullptr;
    for (const Notif& x : app.notifs) if (x.id == id) { n = &x; break; }
    if (!n) return;
    const auto now = std::chrono::steady_clock::now();
    if (g_icMenu == island_panels::Notifications && app.ic.open() && !popIsOut(app.ic.anim)) {
        drawIslandCard(app);
        return;
    }
    g_icMenu = -1;
    islandRegion(app);
    g_icLive.active = false;
    g_icNotif = id;
    icNotifBuild(*n, sideBar(app));
    g_icNotifUntil = n->sticky ? std::chrono::steady_clock::time_point::max() : now + std::chrono::milliseconds(app.cfg.notificationTimeout);
    IslandCard& C = app.ic;
    if (!C.open()) {
        openIslandCard(app, mainBar(app));
        if (!C.open()) g_icNotif = 0;
        return;
    }
    if (popIsOut(C.anim)) popReverse(C.anim, now);
    C.hover = C.pressed = -1;
    drawIslandCard(app);
}

void islandPowerActivate(App& app, int i) {
    if (i < 0 || i >= kPowerCount) return;
    if (i != 0 && g_icPArmed != i) {
        g_icPArmed = i;
        g_icPSel = i;
        drawIslandCard(app);
        return;
    }
    retractIslandCard(app);
    powerRunAction(i);
}

void islandPowerKey(App& app, uint32_t key) {
    IslandCard& C = app.ic;
    if (!app.xkbState || popIsOut(C.anim)) return;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(app.xkbState, key + 8);
    const int lit = C.hover >= kIcPSlot ? C.hover - kIcPSlot : g_icPSel;
    switch (sym) {
        case XKB_KEY_Escape: retractIslandCard(app); return;
        case XKB_KEY_Left: case XKB_KEY_Up: g_icPSel = lit < 0 ? kPowerCount - 1 : (lit + kPowerCount - 1) % kPowerCount; break;
        case XKB_KEY_Right: case XKB_KEY_Down: case XKB_KEY_Tab: g_icPSel = lit < 0 ? 0 : (lit + 1) % kPowerCount; break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: if (lit >= 0) islandPowerActivate(app, lit); return;
        default: return;
    }
    C.hover = -1;
    g_icPArmed = -1;
    drawIslandCard(app);
}

bool islandOpenPower(App& app) {
    if (!islandActive(app)) return false;
    Bar* bar = mainBar(app);
    if (!bar || !hasSlot(*bar, "island")) return false;
    closeSelector(app);
    closeLauncher(app);
    closeNotifPanel(app);
    closeMediaPanel(app);
    closeClockPanel(app);
    IslandCard& C = app.ic;
    g_icNotif = 0;
    g_icLive.active = false;
    g_icPowerMode = true;
    g_icPSel = g_icPArmed = -1;
    g_icPLit = 0;
    g_icPLast = {};
    if (!C.open()) {
        openIslandCard(app, bar);
        if (!C.open()) g_icPowerMode = false;
        return C.open();
    }
    if (popIsOut(C.anim)) popReverse(C.anim, std::chrono::steady_clock::now());
    C.hover = C.pressed = -1;
    zwlr_layer_surface_v1_set_keyboard_interactivity(C.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    drawIslandCard(app);
    return true;
}

bool islandTogglePower(App& app) {
    if (!islandActive(app)) return false;
    IslandCard& C = app.ic;
    if (C.open() && g_icPowerMode) {
        if (popIsOut(C.anim)) { popReverse(C.anim, std::chrono::steady_clock::now()); drawIslandCard(app); }
        else retractIslandCard(app);
        return true;
    }
    return islandOpenPower(app);
}

void islandToggleView(App& app, int direction) {
    if (g_icPowerMode || islandNotifShown(app) || g_icLive.active || !islandActive(app)) return;
    static std::chrono::steady_clock::time_point last{};
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::milliseconds(150)) return;
    last = now;
    if (app.ic.open()) {
        if (g_icMixerDrag.id >= 0) return;
        if (g_icMenu == island_panels::Notifications && icMenuRect(app).contains(app.pointerX, app.pointerY)) {
            const int page = std::clamp(g_icNotifPage + direction, 0, std::max(0, static_cast<int>(app.notifs.size()) - 3));
            if (page != g_icNotifPage) g_icMenuTickSince = now;
            g_icNotifPage = page;
        } else if (g_icMenu >= 0 && icMenuRect(app).contains(app.pointerX, app.pointerY)) return;
        else if (g_icPanel == island_panels::Volume &&
                 g_icMixScroll + direction >= 0 && g_icMixScroll + direction <= static_cast<int>(app.amenu.apps.size()) - icMixerLimit(app))
            g_icMixScroll += direction;
        else if (g_icPanel == island_panels::Tray &&
                 g_icTrayPage + direction >= 0 && (g_icTrayPage + direction) * 6 < static_cast<int>(app.tray.size()))
            g_icTrayPage += direction;
        else icCyclePanel(app, direction);
        islandRegion(app);
        drawIslandCard(app);
        return;
    }
    icCyclePanel(app, direction);
}

void islandLive(App& app, const std::string& key, const std::string& icon, const std::string& label, const std::string& value,
                const char* iconRole, const char* valueRole, double seconds, bool dot = false) {
    if (!islandActive(app) || g_icPowerMode || islandNotifShown(app) || g_icMenu >= 0) return;
    Bar* bar = mainBar(app);
    if (!bar || !hasSlot(*bar, "island")) return;
    g_icLive = IcLive{true, dot, key, icon, label, value, iconRole, valueRole};
    g_icLiveUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long>(seconds * 1000));
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = mkcr(surf);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double left = kIcLivePadL + kIcLiveIcon + (label.empty() ? 0 : kIcLiveGap + clkTextWidth(L, label, 13, false));
    const double right = value.empty() ? 0 : clkTextWidth(L, value, 14, true) + kIcLivePadR;
    g_object_unref(L);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    g_icLiveW = key == "workspace" ? std::min(kIcPMax, wsPlacement(*bar,
        wsShown(app) * (barStyleWs(app) ? 12. : 22.), false).total + 22) :
        std::clamp(left + 24 + right, kIcLiveMinW, kIcLiveMaxW);
    IslandCard& C = app.ic;
    if (!C.open()) {
        openIslandCard(app, bar);
        if (!C.open()) g_icLive.active = false;
        return;
    }
    if (popIsOut(C.anim)) popReverse(C.anim, std::chrono::steady_clock::now());
    C.hover = C.pressed = -1;
    drawIslandCard(app);
}

bool islandLiveOsd(App& app, int kind) {
    if (app.ic.open() && !popIsOut(app.ic.anim) && g_icPanel == island_panels::Volume && kind == OsdVolume) {
        drawIslandCard(app);
        return true;
    }
    if (!islandActive(app) || (kind != OsdBrightness && !islandPanelAvailable(app, island_panels::Volume))) return false;
    if (kind == OsdBrightness) {
        islandLive(app, "brightness", "sun", "", std::to_string(std::clamp(app.brightness, 0, 100)), "on_surface", "on_surface", app.cfg.osdTimeout / 1000.0);
    } else {
        const int v = app.muted ? 0 : std::max(0, app.volume);
        islandLive(app, "volume", v == 0 ? "volume-cross" : v < 40 ? "volume-small" : "volume-loud", "", std::to_string(v), "on_surface", "on_surface", app.cfg.osdTimeout / 1000.0);
    }
    return true;
}

void islandLiveBattery(App& app, int pct, int what) {
    if (!islandPanelAvailable(app, island_panels::Battery)) return;
    if (app.ic.open() && !popIsOut(app.ic.anim) && g_icPanel == island_panels::Battery) {
        drawIslandCard(app);
        return;
    }
    const std::string v = std::to_string(pct) + "%";
    if (what == 1) islandLive(app, "battery", "battery-charge", i18n::tr("Charging"), v, "primary", "primary", 3.5);
    else if (what == 4) islandLive(app, "battery", "battery-full", i18n::tr("Fully charged"), v, "primary", "primary", 3.5);
    else islandLive(app, "battery", "battery-low", i18n::tr(what == 3 ? "Battery critical" : "Low Battery"), v, "error", "error", 5.0);
}

void islandLiveRecording(App& app, bool started) {
    if (started) { g_icRecShown = true; g_recStartAt = std::chrono::steady_clock::now(); }
    else g_icRecShown = false;
    if (started) islandLive(app, "recording", "", i18n::tr("Recording"), i18n::tr("Started"), "error", "on_surface_variant", 2.5, true);
    else islandLive(app, "recording", "check-circle", i18n::tr("Recording"), i18n::tr("Saved"), "primary", "primary", 3.0);
}

void islandLiveDnd(App& app, bool on) {
    islandLive(app, "dnd", "moon", i18n::tr("Do Not Disturb"), i18n::tr(on ? "On" : "Off"), on ? "primary" : "on_surface_variant", on ? "primary" : "on_surface_variant", 2.5);
}

void islandLiveTrack(App& app) {
    const bool again = app.ic.open() && g_icLive.active && g_icLive.track;
    if (!islandPanelAvailable(app, island_panels::Player) || (app.ic.open() && !again) || app.musicTitle.empty()) return;
    if (g_icPowerMode || islandNotifShown(app)) return;
    Bar* bar = mainBar(app);
    if (!bar || !hasSlot(*bar, "island")) return;
    g_icLive = IcLive{true, false, "track", "", app.musicTitle, app.musicArtist, "on_surface", "on_surface", true};
    g_icLiveUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(4500);
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = mkcr(surf);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double text = std::max(clkTextWidth(L, app.musicTitle, 13, true), clkTextWidth(L, app.musicArtist, 11, false));
    g_object_unref(L);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    g_icLiveW = std::clamp(kIcTrackPad + kIcTrackCover + kIcTrackGap + text + kIcTrackGap + kIcTrackCover + kIcTrackPad, kIcLiveMinW, kIcLiveMaxW);
    g_icTickKey.clear();
    g_icTickSince = std::chrono::steady_clock::now();
    if (again) {
        if (popIsOut(app.ic.anim)) popReverse(app.ic.anim, std::chrono::steady_clock::now());
        drawIslandCard(app);
        return;
    }
    openIslandCard(app, bar);
    if (!app.ic.open()) g_icLive.active = false;
}

// ---- Running a notification's action ----
// The action is sent to the app (ActionInvoked). For the default one ("Show", a click on the card) the app is also brought forward from here:
// an app that asks the compositor for focus by itself (Discord, Telegram...) is refused when the compositor does not focus on activation
// (Hyprland's misc:focus_on_activate off) and nothing would seem to happen. The window is found by the desktop entry or the app name.
void focusNotifApp(App& app, uint32_t id) {
    const Notif* n = nullptr;
    for (const Notif& x : app.notifs) if (x.id == id) { n = &x; break; }
    if (!n) return;
    auto stem = [](std::string v) {
        v = lowerCopy(v);
        if (v.size() > 8 && v.compare(v.size() - 8, 8, ".desktop") == 0) v.resize(v.size() - 8);
        return v;
    };
    const std::string de = stem(n->desktopEntry), an = stem(n->app);
    std::string best;
    int bestRank = 1 << 30;
    std::istringstream in(wmWindowsTsv());
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> f;
        std::stringstream ss(line);
        for (std::string part; std::getline(ss, part, '\t');) f.push_back(part);
        if (f.size() < 3) continue;
        const std::string cls = lowerCopy(f[1]);
        const bool match = !cls.empty() && ((!de.empty() && (cls == de || cls.find(de) != std::string::npos)) || (!an.empty() && an.size() >= 3 && (cls == an || cls.find(an) != std::string::npos)));
        const int rank = std::atoi(f[2].c_str());
        if (match && rank < bestRank) { best = f[0]; bestRank = rank; }
    }
    if (!best.empty()) wmFocusWindow(best);
}

void alarmAction(App& app, const Notif& n, const std::string& key);  // (14u_timers.inc)
void notifInvoke(App& app, uint32_t id, const std::string& key) {
    if (const Notif* n = findNotif(app, id); n && n->desktopEntry == "end4pC-alarm") { alarmAction(app, *n, key); return; }  // (the alarm of a timer or a reminder is ours)
    if (app.bus) notifyd_emit_action(app.bus, id, key.c_str());
    if (key == "default") focusNotifApp(app, id);
}
