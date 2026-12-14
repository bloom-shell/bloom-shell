// The Material 3 Expressive bar (barStyle "m3e", docs/design.md), modelled on bloom-shell's QML bar. Islands (one per zone) as full pills
// on `surface`; each widget in a pill of its own inside them (32 tall, full corners, 4 px from the island's edge and from each other),
// colored by what it is: primary-container by default, secondary-container for media and tray, tertiary-container for resources, and the
// status icons (network, volume, bluetooth, notifications) together in one bright primary pill. Inside a pill the accents sit 4 px in
// (24 tall), so every corner is concentric. Workspaces, avatar, launcher, tools and the active window have no pill. The widgets rebuilt
// for it (workspaces, clock, power, status icons, agents) are drawn here; the others keep upstream's frameless look inside their pills.
// Part of main.cpp: included at the end, inside its anonymous namespace.

bool bloomM3eBar(const App& app) { return g_bloomM3eBar && app.cfg.barStyle == "island" && !sideBar(app); }

constexpr double kM3ePillH = m3e::size::buttonXs;             // 32
constexpr double kM3eAccentInset = m3e::space::x1;              // accents sit 4 px inside their pill
constexpr double kM3eAccentH = kM3ePillH - 2 * kM3eAccentInset;  // 24
constexpr double kM3ePillPad = kM3eAccentInset;                 // from a pill's side to its content
constexpr double kM3ePillGap = 4;                               // between pills, and from the island's edge
constexpr double kM3eInnerGap = 4;                              // between widgets sharing a pill
constexpr double kM3eIcon = m3e::size::iconXs;                 // 20
constexpr double kM3eStatusPad = 12, kM3eStatusIcon = 18;       // the status pill: more air at its ends, smaller icons
constexpr double kM3eControl = m3e::size::buttonXs;            // controls of cards and popups

double bloomIslandRadius(const App& app, double height, double fallback) { return bloomM3eBar(app) ? m3e::corner::full(height) : fallback; }
constexpr double kM3eIslandMargin = 4;                          // from the bar's ends to the side islands

// The bar is the lowest tier in every style: its pills and controls sit on brighter ones.
const char* bloomBarSurface(const App&) { return "surface"; }

m3e::Rgb role(const App& app, const char* name) { return m3e::rgb(app.color(name)); }
Color toColor(const m3e::Rgb& c) { return {c.r, c.g, c.b}; }

// Seconds on the steady clock, for the springs.
double bloomSeconds(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); }

// ---------------------------------------------------------------------------------------------------------------------------------------
// Pills

std::string baseModule(const std::string& key) { return key.substr(0, key.find('#')); }

// The pill a module sits in: "" for none, "status" for the status icons that share one, else the module's own.
std::string pillGroup(const std::string& key) {
    const std::string m = baseModule(key);
    static const std::vector<std::string> bare = {"workspaces", "avatar", "activewindow", "launcher", "tools", "settings", "island", "docktopanel", "divider", "visualizer"};
    if (std::find(bare.begin(), bare.end(), m) != bare.end()) return "";
    if (m == "network" || m == "volume" || m == "bluetooth" || m == "notifications") return "status";
    return m;
}
const char* pillRole(const std::string& group) {
    if (group == "status") return "primary";
    if (group == "media" || group == "systray") return "secondary_container";
    if (group == "resources") return "tertiary_container";
    return "primary_container";
}
const char* pillInk(const std::string& group) {
    if (group == "status") return "on_primary";
    if (group == "media" || group == "systray") return "on_secondary_container";
    if (group == "resources") return "on_tertiary_container";
    return "on_primary_container";
}

double pillPad(const std::string& group) { return group == "status" ? kM3eStatusPad : kM3ePillPad; }

struct Pill {
    m3e::Box box;
    std::string group;
};

// The layout: each zone is a row of units, a pill (one widget, or neighbours sharing one, like the status icons) or a bare widget (it sits
// as if in a pill of kM3ePillPad, without the fill). A pill is its content plus its own padding; units are kM3ePillGap apart and as far
// from the island's edge, so the island is its units plus that gap, whatever they are and in whatever order. The side islands keep
// kM3eIslandMargin from the bar's ends, the centre one is centred.
struct M3eLayout {
    std::vector<Pill> pills;
    std::vector<Rect> islands;
};
std::map<const Bar*, M3eLayout> g_m3eLayouts;

// Keep motion across layout passes, but never share pointer state between outputs.
struct BarMotion {
    struct Pin {
        m3e::Spring offset{m3e::springs::defaultSpatial}, alpha{m3e::springs::defaultEffects};
    };
    std::map<std::string, Pin> pins;
    m3e::Spring pinWidth{m3e::springs::defaultSpatial};
    bool pinsReady = false;
    std::map<std::string, m3e::Spring> widths;
    std::map<Hit, m3e::Interaction> layers;
    m3e::Spring workspace{m3e::springs::defaultSpatial};
    std::vector<m3e::Spring> occupied;
    m3e::Spring avatar{m3e::springs::fastSpatial};
    bool wsReady = false;
};
std::map<const Bar*, BarMotion> g_barMotion;

std::string pinKey(const TrayIcon& icon) { return icon.bus + "|" + icon.path; }

// Indices change when an application exits. Keep the remaining icons' velocity
// by tracking the notifier itself instead of its place in the row.
void syncBarPins(const Bar& bar) {
    const App& app = *bar.app;
    auto& motion = g_barMotion[&bar];
    std::set<std::string> present;
    double x = 0;
    for (const TrayIcon& icon : app.tray) {
        if (!trayPinned(app, icon)) continue;
        const auto key = pinKey(icon);
        present.insert(key);
        auto [it, added] = motion.pins.try_emplace(key);
        auto& pin = it->second;
        if (added) {
            pin.offset.snap(x);
            pin.alpha.snap(motion.pinsReady ? 0 : 1);
        }
        pin.offset.to(x);
        pin.alpha.to(1);
        x += kTrayItem;
    }
    for (auto it = motion.pins.begin(); it != motion.pins.end();)
        if (!present.count(it->first)) it = motion.pins.erase(it); else ++it;
    if (!motion.pinsReady) motion.pinWidth.snap(x);
    motion.pinWidth.to(x);
    motion.pinsReady = true;
}

double bloomPinWidth(const Bar& bar, size_t count) {
    if (bloomM3eBar(*bar.app) && g_barMotion[&bar].pinsReady)
        return std::max(0.0, g_barMotion[&bar].pinWidth.value);
    return count * kTrayItem;
}

BloomPin bloomPin(const Bar& bar, int index, size_t position) {
    if (bloomM3eBar(*bar.app)) {
        const auto& pins = g_barMotion[&bar].pins;
        auto it = pins.find(pinKey(bar.app->tray[index]));
        if (it != pins.end()) {
            const auto& pin = it->second;
            const double room = (bloomPinWidth(bar, pins.size()) - pin.offset.value) / kTrayItem;
            return {pin.offset.value, pin.alpha.value * std::clamp(room, 0.0, 1.0)};
        }
    }
    return {position * kTrayItem, 1};
}

double bloomBarWidth(const Bar& bar, const char* module, double natural) {
    if (!bloomM3eBar(*bar.app)) return natural;
    const auto& widths = g_barMotion[&bar].widths;
    auto it = widths.find(module);
    return it == widths.end() ? natural : std::max(0.0, it->second.value);
}

// Only the text column flexes. Move the controls and their hit boxes by the same amount.
double bloomMediaDelta(const Bar& bar) {
    if (!bloomM3eBar(*bar.app)) return 0;
    const double w = musicW(*bar.app);
    return bloomBarWidth(bar, "media", w) - w;
}

double bloomTrayProgress(const App& app) {
    return bloomM3eBar(app) ? app.trayT : 1 - std::pow(1 - app.trayT, 3);
}

// Air upstream keeps around a widget in a cell (text widgets); none for the widgets drawn here.
double m3eInsetL(const App& app, const std::string& m) { return bloomPaints(app, m.c_str()) ? 0 : cellInsetL(app, m); }
double m3eInsetR(const App& app, const std::string& m) { return bloomPaints(app, m.c_str()) ? 0 : cellInsetR(app, m); }

bool bloomLayoutBar(Bar& bar) {
    const App& app = *bar.app;
    if (!bloomM3eBar(app)) return false;
    M3eLayout& out = g_m3eLayouts[&bar];
    out = {};
    bar.vizMirror.clear();
    std::map<std::string, int> copies;
    const double y = (bar.height - kM3ePillH) / 2.0;

    struct Unit {
        std::string group;  // "" for a bare widget
        std::vector<std::string> mods;
        double w = 0;
    };
    // Measure once. Reflow from the current widths rather than springing every neighbour
    // independently: the centre anchor, pill padding and island margins stay exact.
    auto& widths = g_barMotion[&bar].widths;
    std::map<std::string, double> measured;
    auto width = [&](const std::string& m) {
        auto [it, fresh] = measured.try_emplace(m);
        if (!fresh) return it->second;
        if (m == "systray") syncBarPins(bar);
        const double w = moduleWidth(app, bar, m);
        if (w > 0 && (m == "activewindow" || m == "clock" || m == "aiusage" ||
                      m == "keyboard" || m == "weather" || m == "updates" ||
                      (m == "media" && !mediaHorizontalCompact(app) && musicHasText(app)))) {
            auto& spring = widths.try_emplace(m, m3e::springs::defaultSpatial, w).first->second;
            if (m == "activewindow" && spring.target != w) {
                // Critical damping keeps the edge outside the final text bounds on
                // shrink. Bound inherited velocity when retargeted near the end.
                spring.spec = {1.0, m3e::springs::fastSpatial.stiffness};
                const double limit = std::sqrt(spring.spec.stiffness) * std::abs(w - spring.value);
                spring.velocity = std::clamp(spring.velocity, -limit, limit);
            }
            spring.to(w);
            it->second = std::max(0.0, spring.value);
        } else {
            widths.erase(m);
            it->second = w;
        }
        return it->second;
    };
    auto footprint = [&](const std::string& m) { return m3eInsetL(app, m) + width(m) + m3eInsetR(app, m); };
    auto padOf = [](const std::string& group) { return group.empty() ? kM3ePillPad : pillPad(group); };
    // barCenterAnchor: the centre island moves so that this widget, not the island, sits in the middle of the screen (kept on screen).
    auto anchoredCenter = [&](const std::vector<Unit>& units, double w, double centred) {
        const std::string& anchor = bloomGet("barCenterAnchor");
        if (anchor.empty()) return centred;
        double x = kM3ePillGap;
        for (const Unit& u : units) {
            double cx = x + padOf(u.group);
            for (const std::string& m : u.mods) {
                if (m == anchor) {
                    const double mid = cx + m3eInsetL(app, m) + width(m) / 2.0;
                    return std::clamp(bar.width / 2.0 - mid, double(kM3eIslandMargin), std::max(double(kM3eIslandMargin), bar.width - kM3eIslandMargin - w));
                }
                cx += footprint(m) + kM3eInnerGap;
            }
            x += u.w + kM3ePillGap;
        }
        return centred;  // (not in the centre, or hidden right now)
    };
    auto zone = [&](const std::vector<std::string>& mods, int side) {  // side: -1 left, 0 centre, 1 right
        std::vector<Unit> units;
        for (const std::string& m : mods) {
            if (width(m) <= 0) continue;
            const std::string group = isDivider(m) ? "" : pillGroup(m);
            if (!group.empty() && !units.empty() && units.back().group == group) {
                units.back().mods.push_back(m);
                units.back().w += kM3eInnerGap + footprint(m);
            } else {
                units.push_back({group, {m}, footprint(m) + 2 * padOf(group)});
            }
        }
        if (units.empty()) return;
        double w = kM3ePillGap;
        for (const Unit& u : units) w += u.w + kM3ePillGap;
        double x0 = side < 0 ? kM3eIslandMargin : side > 0 ? bar.width - kM3eIslandMargin - w : (bar.width - w) / 2.0;
        if (side == 0) x0 = anchoredCenter(units, w, x0);
        out.islands.push_back({x0, 0, w, double(bar.height)});
        double x = x0 + kM3ePillGap;
        int viz = 0;
        for (const Unit& u : units) {
            if (!u.group.empty()) out.pills.push_back({{x, y, u.w, kM3ePillH}, u.group});
            double cx = x + padOf(u.group);
            for (const std::string& m : u.mods) {
                bar.slot[repeatable(m) ? m + "#" + std::to_string(copies[m]++) : m] = cx + m3eInsetL(app, m);
                if (m == "visualizer") bar.vizMirror.push_back(viz++ % 2 == 1);
                cx += footprint(m) + kM3eInnerGap;
            }
            x += u.w + kM3ePillGap;
        }
    };
    int dividerN = 0;
    const auto left = numberDividers(app.cfg.layoutLeft, dividerN), center = numberDividers(centerModules(app), dividerN), right = numberDividers(app.cfg.layoutRight, dividerN);
    zone(left, -1);  // (upstream's order, which numbers the repeated widgets)
    zone(right, 1);
    zone(center, 0);
    for (auto i = widths.begin(); i != widths.end();)
        if (!measured.count(i->first)) i = widths.erase(i); else ++i;
    return true;
}

bool bloomIslandRects(const Bar& bar, std::vector<Rect>& islands) {
    if (!bloomM3eBar(*bar.app)) return false;
    islands = g_m3eLayouts[&bar].islands;
    return true;
}

const std::vector<Pill>& barPills(const Bar& bar) { return g_m3eLayouts[&bar].pills; }

bool bloomDrawCells(cairo_t* cr, const Bar& bar) {
    if (!bloomM3eBar(*bar.app)) return false;
    for (const Pill& p : barPills(bar)) m3e::fill(cr, p.box, m3e::corner::full(p.box.h), role(*bar.app, pillRole(p.group)));
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Controls

// A widget of the M3E bar: its box, the pill it sits in, and how it feels. Its owner places it when it paints and steps `ia` every frame.
struct BarControl {
    m3e::Interaction ia;
    BarControl() { ia.select.spec = m3e::springs::defaultEffects; } // selection here changes ink, not geometry
    m3e::Box box;       // the widget's whole pill when the pill is its alone, else its own icon button inside the shared pill
    std::string group;  // its pill's group
    const Bar* bar = nullptr;
    bool pressed = false;

    bool hovered(const App& app) const { return bar && app.hoverBar == bar && box.contains(app.pointerX, app.pointerY); }
};

void placeControl(BarControl& c, const Bar& bar, double slot, double width, const std::string& module) {
    c.bar = &bar;
    c.group = pillGroup(module);
    if (c.group == "status") c.box = {slot - (kM3eAccentH - width) / 2, (bar.height - kM3eAccentH) / 2.0, kM3eAccentH, kM3eAccentH};
    else c.box = {slot - kM3ePillPad, (bar.height - kM3ePillH) / 2.0, width + 2 * kM3ePillPad, kM3ePillH};
}

// A control's feedback: selected, its pill turns `primary` (its content on-primary); the state layer in the content color on top, with
// the corners squeezing a little while pressed. Returns the content color.
m3e::Rgb paintControl(cairo_t* cr, const App& app, const BarControl& c) {
    const bool shared = c.group == "status";
    const double on = shared ? 0 : std::clamp(c.ia.select.value, 0.0, 1.0);
    const double r = std::max(m3e::corner::s, c.box.h / 2 - std::clamp(c.ia.morph.value, 0.0, 1.2) * 6);
    const m3e::Rgb content = m3e::mix(role(app, pillInk(c.group)), role(app, "on_primary"), on);
    if (on > 0) m3e::fill(cr, c.box, r, role(app, "primary"), on);
    m3e::fill(cr, c.box, r, content, std::max(c.ia.layer(), shared ? c.ia.select.value * m3e::state::dragged : 0));
    return content;
}

// A measuring layout, for widths outside of a paint.
PangoLayout* measureLayout() {
    static cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    static cairo_t* cr = cairo_create(s);
    static PangoLayout* layout = pango_cairo_create_layout(cr);
    return layout;
}

// The bar's text as in the QML bar: 15 px at the shell's text weight; the time in tightened tabular figures, sized and weighted to match
// what Qt draws for its 13 px bold.
const m3e::TextStyle kM3eBarText{{15, 18, 0, 450, 550}};
const m3e::TextStyle kM3eBarStrong{{14, 18, -1, 600, 600}, false, true};

// ---------------------------------------------------------------------------------------------------------------------------------------
// Clock: the date as text, the time in a primary pill inside the clock's pill.

constexpr double kM3eClockLead = 7, kM3eClockGap = 8, kM3eTimePad = 8;
std::map<const Bar*, std::map<std::string, BarControl>> g_barControls;

std::string m3eTimeText(const App& app) {
    char buf[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(buf, sizeof buf, app.cfg.clock24 ? "%H:%M" : "%I:%M", std::localtime(&now));
    return buf[0] == '0' && !app.cfg.clock24 ? buf + 1 : buf;
}
std::string m3eDateText(const App& app) {
    if (!app.cfg.clockDate) return "";
    char buf[64];
    const std::time_t now = std::time(nullptr);
    std::strftime(buf, sizeof buf, "%a, %d/%m", std::localtime(&now));
    return buf;
}
double m3eTimePillW() { return m3e::textWidth(measureLayout(), "00:00", kM3eBarStrong) + 2 * kM3eTimePad; }  // (tabular figures)

double m3eClockWidth(const App& app) {
    const std::string date = m3eDateText(app);
    const double dw = date.empty() ? 0 : kM3eClockLead + m3e::textWidth(measureLayout(), date, kM3eBarText) + kM3eClockGap;
    return dw + m3eTimePillW();
}

void m3ePaintClock(cairo_t* cr, const App& app, Bar& bar) {
    BarControl& c = g_barControls[&bar]["clock"];
    placeControl(c, bar, clockX(bar), bloomBarWidth(bar, "clock", m3eClockWidth(app)), "clock");
    const m3e::Rgb content = paintControl(cr, app, c);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double cy = c.box.y + c.box.h / 2;
    const std::string date = m3eDateText(app);
    const double pw = m3eTimePillW(), on = std::clamp(c.ia.select.value, 0.0, 1.0);
    const m3e::Box pill{c.box.x + c.box.w - kM3eAccentInset - pw, c.box.y + kM3eAccentInset, pw, kM3eAccentH};
    if (!date.empty()) {
        cairo_save(cr);
        cairo_rectangle(cr, c.box.x, c.box.y, std::max(0.0, pill.x - c.box.x - kM3eClockGap), c.box.h);
        cairo_clip(cr);
        m3e::text(cr, L, date, kM3eBarText, c.box.x + kM3ePillPad + kM3eClockLead, cy, content);
        cairo_restore(cr);
    }
    m3e::fill(cr, pill, m3e::corner::full(kM3eAccentH), m3e::mix(role(app, "primary"), role(app, "primary_container"), on));
    const std::string time = m3eTimeText(app);
    const double tw = m3e::textWidth(L, time, kM3eBarStrong);
    m3e::text(cr, L, time, kM3eBarStrong, pill.x + (pill.w - tw) / 2, cy, m3e::mix(role(app, "on_primary"), role(app, "on_primary_container"), on));
    g_object_unref(L);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Power: a round pill of its own with the icon; pressed, it squeezes toward a squircle.

constexpr double kM3ePowerW = kM3eAccentH;

void m3ePaintPower(cairo_t* cr, const App& app, Bar& bar) {
    BarControl& c = g_barControls[&bar]["power"];
    placeControl(c, bar, slotX(bar, "power"), kM3ePowerW, "power");
    const m3e::Rgb content = paintControl(cr, app, c);
    drawIcon(cr, "power", c.box.x + (c.box.w - kM3eIcon) / 2, c.box.y + (c.box.h - kM3eIcon) / 2, static_cast<int>(kM3eIcon), toColor(content), c.ia.select.value > 0.5);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The status icons: network, volume, bluetooth and notifications as icon buttons in one bright pill.

constexpr double kM3eStatusW = kM3eStatusIcon;

bool statusShown(const App& app, const std::string& m) { return m != "bluetooth" || app.btBar.bt != "absent"; }

const char* statusIcon(const App& app, const std::string& m) {
    if (m == "network") return app.netKind == "wifi" ? "wifi" : app.netKind == "ethernet" ? "lan" : app.netKind == "vpn" ? "vpn_lock" : "link_broken";
    if (m == "volume") return app.muted || app.volume == 0 ? "volume_off" : app.volume < 50 ? "volume_down" : "volume_up";
    if (m == "bluetooth") return app.btBar.bt == "off" ? "bluetooth_disabled" : !app.btBar.name.empty() ? "bluetooth_connected" : "bluetooth";
    return app.cfg.doNotDisturb ? "notifications_off" : app.notifCount > 0 ? "notifications_active" : "notifications";
}

void m3ePaintStatus(cairo_t* cr, const App& app, Bar& bar, const std::string& m) {
    BarControl& c = g_barControls[&bar][m];
    placeControl(c, bar, slotX(bar, m.c_str()), kM3eStatusW, m);
    const m3e::Rgb content = paintControl(cr, app, c);
    const bool dim = (m == "network" && app.netKind == "none") || (m == "volume" && app.muted) || (m == "bluetooth" && app.btBar.bt == "off");
    const double is = kM3eStatusIcon, ix = c.box.x + (c.box.w - is) / 2, iy = c.box.y + (c.box.h - is) / 2;
    drawIcon(cr, statusIcon(app, m), ix, iy, static_cast<int>(is), toColor(dim ? m3e::mix(content, role(app, "primary"), 0.45) : content), false);
    if (m == "notifications" && app.notifCount > 0 && !app.cfg.doNotDisturb) {  // (the small badge, on the icon's top-trailing corner)
        cairo_new_sub_path(cr);
        cairo_arc(cr, ix + is - 2, iy + 3, m3e::size::badgeDot / 2 + 1, 0, 2 * M_PI);
        m3e::source(cr, role(app, "primary"));
        cairo_fill(cr);
        cairo_new_sub_path(cr);
        cairo_arc(cr, ix + is - 2, iy + 3, m3e::size::badgeDot / 2, 0, 2 * M_PI);
        m3e::source(cr, role(app, "error"));
        cairo_fill(cr);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Workspaces: 30 px cells; the occupied ones joined in a surface-container-highest pill, the active one a primary circle that glides to the
// next, the app's icon in a cell when the workspace has one, else its number.

constexpr double kM3eWsCell = 30, kM3eWsDot = 26;
const m3e::TextStyle kM3eWsNumber{{15, 18, 0, 450, 550}};

double m3eWsWidth(const App& app) { return wsShown(app) * kM3eWsCell; }

void m3ePaintWorkspaces(cairo_t* cr, const App& app, Bar& bar) {
    const int n = wsShown(app);
    const double x0 = slotX(bar, "workspaces"), cy = bar.height / 2.0, W = kM3eWsCell;
    auto cellX = [&](int slot) { return x0 + (slot - 1) * W; };
    auto& motion = g_barMotion[&bar];
    auto& occupancy = motion.occupied;
    while (int(occupancy.size()) < n)
        occupancy.emplace_back(m3e::springs::defaultEffects, app.occupied.count(wsIdOf(bar, int(occupancy.size()) + 1)) ? 1 : 0);
    occupancy.resize(n);
    // Extend the inside corners as neighbours become occupied. The ends of a
    // run stay fully round, including when a window moves between workspaces.
    auto level = [&](int slot) { return slot < 1 || slot > n ? 0.0 : std::clamp(occupancy[slot - 1].value, 0.0, 1.0); };
    for (int s = 1; s <= n; ++s) {
        if (level(s) == 0) continue;
        const double l = W / 2 * (1 - level(s - 1)), r = W / 2 * (1 - level(s + 1));
        roundedRectCorners(cr, cellX(s), cy - W / 2, W, W, l, r, r, l);
        m3e::source(cr, role(app, "surface_container_highest"), level(s));
        cairo_fill(cr);
    }
    const int activeSlot = wsSlotOf(bar, wsActiveId(bar));
    const int target = std::clamp(activeSlot, 1, std::max(n, 1));
    if (!motion.wsReady) motion.workspace.snap(target);
    motion.wsReady = true;
    const double pos = std::clamp(motion.workspace.value, 1.0, double(std::max(n, 1)));
    const m3e::Box dot{cellX(1) + (pos - 1) * W + (W - kM3eWsDot) / 2, cy - kM3eWsDot / 2, kM3eWsDot, kM3eWsDot};
    if (activeSlot >= 1 && activeSlot <= n) m3e::fill(cr, dot, kM3eWsDot / 2, role(app, "primary"));
    PangoLayout* L = pango_cairo_create_layout(cr);
    const m3e::Rgb onPrimary = role(app, "on_primary"), onHigh = role(app, "on_surface"), dim = m3e::mix(role(app, "on_surface_variant"), role(app, "surface"), 0.45);
    for (int s = 1; s <= n; s++) {
        const double cx = cellX(s) + W / 2;
        if (cairo_surface_t* icon = wsAppIcon(app, wsIdOf(bar, s))) { drawWsAppIcon(cr, icon, cx, cy, 18); continue; }
        const std::string num = wsNumberText(app, wsIdOf(bar, s));
        const bool intersects = activeSlot >= 1 && activeSlot <= n && std::abs(pos - s) < 1;
        const bool covered = intersects && std::abs(pos - s) < 0.1;
        m3e::textInkCentered(cr, L, num, kM3eWsNumber, cx, cy, covered ? onPrimary : m3e::mix(dim, onHigh, level(s)));
        if (intersects && !covered) {
            cairo_save(cr);
            cairo_new_path(cr);
            cairo_arc(cr, dot.x + dot.w / 2, cy, dot.w / 2, 0, 2 * M_PI);
            cairo_clip(cr);
            m3e::textInkCentered(cr, L, num, kM3eWsNumber, cx, cy, onPrimary);
            cairo_restore(cr);
        }
    }
    g_object_unref(L);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The upstream modules our bar draws: which, their widths and hits, paint and animated states.

const std::vector<std::string>& m3eOwnModules() {
    static const std::vector<std::string> mods = {"workspaces", "clock", "power", "network", "volume", "bluetooth", "notifications"};
    return mods;
}

bool bloomPaints(const App& app, const char* module) {
    if (!bloomM3eBar(app)) return false;
    const auto& mods = m3eOwnModules();
    return std::find(mods.begin(), mods.end(), module) != mods.end() || std::strcmp(module, "aiusage") == 0;  // (bloom_agents.inc's)
}

double m3eModuleWidth(const App& app, const std::string& m) {
    if (!bloomPaints(app, m.c_str())) return -1;
    if (m == "workspaces") return m3eWsWidth(app);
    if (m == "clock") return m3eClockWidth(app);
    if (m == "power") return kM3ePowerW;
    return statusShown(app, m) ? kM3eStatusW : 0;
}

Hit m3eHitTest(const Bar& bar, double x) {
    const App& app = *bar.app;
    if (!bloomM3eBar(app)) return HitNone;
    if (hasSlot(bar, "workspaces")) {
        const double sx = slotX(bar, "workspaces");
        if (x >= sx && x < sx + m3eWsWidth(app)) return kHitWs + 1 + static_cast<int>((x - sx) / kM3eWsCell);
    }
    for (const std::string& m : m3eOwnModules()) {
        if (m == "workspaces" || !hasSlot(bar, m.c_str())) continue;
        const double sx = slotX(bar, m.c_str()), w = bloomBarWidth(bar, m.c_str(), m3eModuleWidth(app, m)), pad = m == "clock" || m == "power" ? kM3ePillPad : 0;
        if (w <= 0 || x < sx - pad || x >= sx + w + pad) continue;
        return m == "clock" ? HitClock : m == "power" ? HitPower : m == "network" ? HitNetwork : m == "volume" ? HitVolume : m == "bluetooth" ? HitBluetooth : HitNotif;
    }
    return HitNone;
}

void m3eBarPaint(cairo_t* cr, App& app, Bar& bar) {
    if (!bloomM3eBar(app)) return;
    if (hasSlot(bar, "workspaces")) m3ePaintWorkspaces(cr, app, bar);
    if (hasSlot(bar, "clock")) m3ePaintClock(cr, app, bar);
    if (hasSlot(bar, "power")) m3ePaintPower(cr, app, bar);
    for (const char* m : {"network", "volume", "bluetooth", "notifications"})
        if (hasSlot(bar, m) && statusShown(app, m)) m3ePaintStatus(cr, app, bar, m);
}

#include "bloom_bar_motion.inc"

void bloomTraySnap(cairo_t* cr, double& x, double& y) {
    cairo_user_to_device(cr, &x, &y);
    x = std::round(x);
    y = std::round(y);
    cairo_device_to_user(cr, &x, &y);
}

// Qt's Desaturate (0.8) and ColorOverlay (on_surface at 10%), on premultiplied pixels: both are linear in the alpha, so no unpremultiply.
bool bloomTrayTint(cairo_t* cr, const App& app, cairo_surface_t* surf, double x, double y, double alpha) {
    cairo_surface_flush(surf);
    const int w = cairo_image_surface_get_width(surf), h = cairo_image_surface_get_height(surf);
    if (cairo_image_surface_get_format(surf) != CAIRO_FORMAT_ARGB32 || w <= 0 || h <= 0) return false;
    cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(out) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(out); return false; }
    const Color c = app.color("on_surface");
    constexpr double kDesaturate = 0.8, kOverlay = 0.1;
    const unsigned char* src = cairo_image_surface_get_data(surf);
    unsigned char* dst = cairo_image_surface_get_data(out);
    const int ss = cairo_image_surface_get_stride(surf), ds = cairo_image_surface_get_stride(out);
    for (int py = 0; py < h; py++)
        for (int px = 0; px < w; px++) {
            const uint32_t v = reinterpret_cast<const uint32_t*>(src + py * ss)[px];
            const double a = (v >> 24) / 255.0, r = ((v >> 16) & 255) / 255.0, g = ((v >> 8) & 255) / 255.0, b = (v & 255) / 255.0;
            const double gray = 0.299 * r + 0.587 * g + 0.114 * b;
            auto channel = [&](double ch, double over) {
                const double d = ch + (gray - ch) * kDesaturate;
                return static_cast<uint32_t>(std::lround(std::clamp(d + (over * a - d) * kOverlay, 0.0, a) * 255));
            };
            reinterpret_cast<uint32_t*>(dst + py * ds)[px] = (v & 0xff000000u) | channel(r, c.r) << 16 | channel(g, c.g) << 8 | channel(b, c.b);
        }
    cairo_surface_mark_dirty(out);
    double sx = 1, sy = 1;
    cairo_surface_get_device_scale(surf, &sx, &sy);
    cairo_surface_set_device_scale(out, sx, sy);
    cairo_set_source_surface(cr, out, x, y);
    cairo_paint_with_alpha(cr, alpha);
    cairo_surface_destroy(out);
    return true;
}
