// The Material 3 Expressive bar (barStyle "m3e", docs/design.md), modelled on bloom-shell's QML bar. A full-width bar on `surface`; each
// widget in a pill of its own (32 tall, full corners, 4 px from the bar's edges), colored by what it is: primary-container by default,
// secondary-container for media and tray, tertiary-container for resources, and the status icons (network, volume, bluetooth,
// notifications) together in one bright primary pill. Inside a pill the accents sit 4 px in (24 tall), so every corner is concentric.
// Workspaces, avatar, launcher, tools and the active window have no pill. The widgets rebuilt for it (clock, power, status icons, agents)
// are drawn here; the others keep upstream's frameless look inside their pills until they are rebuilt.
// Part of main.cpp: included at the end, inside its anonymous namespace.

bool bloomM3eBar(const App& app) { return g_bloomM3eBar && app.cfg.barStyle == "panel" && !sideBar(app); }

constexpr double kM3ePillH = m3e::size::buttonXs;             // 32
constexpr double kM3eAccentInset = m3e::space::x1;              // accents sit 4 px inside their pill
constexpr double kM3eAccentH = kM3ePillH - 2 * kM3eAccentInset;  // 24
constexpr double kM3ePillPad = kM3eAccentInset;                 // from a pill's side to its content
constexpr double kM3ePillGap = 10;                              // between pills
constexpr double kM3eInnerGap = 2;                              // between widgets sharing a pill
constexpr double kM3eIcon = m3e::size::iconXs;                 // 20
constexpr double kM3eControl = m3e::size::buttonXs;            // controls of cards and popups

double bloomIslandRadius(const App&, double, double fallback) { return fallback; }
double bloomIslandPad(const App&, double fallback) { return fallback; }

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

struct Pill {
    m3e::Box box;
    std::string group;
};

double bloomModuleGap(const App& app, const std::string& a, const std::string& b) {
    if (!bloomM3eBar(app) || isDivider(a) || isDivider(b)) return -1;
    const std::string ga = pillGroup(a), gb = pillGroup(b);
    if (!ga.empty() && ga == gb) return kM3eInnerGap;
    return kM3ePillGap + (ga.empty() ? 0 : kM3ePillPad) + (gb.empty() ? 0 : kM3ePillPad);
}

// The pills of a bar, from its laid out modules: neighbours of one group share a pill.
std::vector<Pill> barPills(const Bar& bar) {
    const App& app = *bar.app;
    struct Mod {
        double x0, x1;
        std::string group;
    };
    std::vector<Mod> mods;
    for (const auto& [key, x] : bar.slot) {
        const double w = moduleWidth(app, bar, key);
        const std::string group = pillGroup(key);
        if (w <= 0 || group.empty()) continue;
        const std::string m = baseModule(key);
        mods.push_back({x - cellInsetL(app, m) - kM3ePillPad, x + w + cellInsetR(app, m) + kM3ePillPad, group});
    }
    std::sort(mods.begin(), mods.end(), [](const Mod& a, const Mod& b) { return a.x0 < b.x0; });
    std::vector<Pill> out;
    const double y = (bar.height - kM3ePillH) / 2.0;
    for (const Mod& m : mods) {
        if (!out.empty() && out.back().group == m.group && m.x0 - (out.back().box.x + out.back().box.w) < kM3ePillGap)
            out.back().box.w = m.x1 - out.back().box.x;
        else
            out.push_back({{m.x0, y, m.x1 - m.x0, kM3ePillH}, m.group});
    }
    return out;
}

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
    m3e::Box box;       // the widget's whole pill when the pill is its alone, else its own icon button inside the shared pill
    std::string group;  // its pill's group
    const Bar* bar = nullptr;
    bool pressed = false;

    bool hovered(const App& app) const { return bar && app.hoverBar == bar && box.contains(app.pointerX, app.pointerY); }
};

void placeControl(BarControl& c, const Bar& bar, double slot, double width, const std::string& module) {
    c.bar = &bar;
    c.group = pillGroup(module);
    if (c.group == "status") c.box = {slot, (bar.height - kM3eAccentH) / 2.0, width, kM3eAccentH};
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

// The bar's text: body text at 15 (the QML bar's size), its weight the shell's setting; the time a step heavier.
const m3e::TextStyle kM3eBarText{{15, 20, 0, 400, 500}};
const m3e::TextStyle kM3eBarStrong{{15, 20, 0, 500, 600}, false, true};

// ---------------------------------------------------------------------------------------------------------------------------------------
// Clock: the date as text, the time in a primary pill inside the clock's pill.

constexpr double kM3eClockLead = 6, kM3eClockGap = 8, kM3eTimePad = 10;
BarControl g_clockBtn;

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
    BarControl& c = g_clockBtn;
    placeControl(c, bar, clockX(bar), m3eClockWidth(app), "clock");
    const m3e::Rgb content = paintControl(cr, app, c);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const double cy = c.box.y + c.box.h / 2;
    const std::string date = m3eDateText(app);
    if (!date.empty()) m3e::text(cr, L, date, kM3eBarText, c.box.x + kM3ePillPad + kM3eClockLead, cy, content);
    const double pw = m3eTimePillW(), on = std::clamp(c.ia.select.value, 0.0, 1.0);
    const m3e::Box pill{c.box.x + c.box.w - kM3eAccentInset - pw, c.box.y + kM3eAccentInset, pw, kM3eAccentH};
    m3e::fill(cr, pill, m3e::corner::full(kM3eAccentH), m3e::mix(role(app, "primary"), role(app, "primary_container"), on));
    const std::string time = m3eTimeText(app);
    const double tw = m3e::textWidth(L, time, kM3eBarStrong);
    m3e::text(cr, L, time, kM3eBarStrong, pill.x + (pill.w - tw) / 2, cy, m3e::mix(role(app, "on_primary"), role(app, "on_primary_container"), on));
    g_object_unref(L);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Power: a round pill of its own with the icon; pressed, it squeezes toward a squircle.

BarControl g_powerBtn;
constexpr double kM3ePowerW = kM3eAccentH;

void m3ePaintPower(cairo_t* cr, const App& app, Bar& bar) {
    BarControl& c = g_powerBtn;
    placeControl(c, bar, slotX(bar, "power"), kM3ePowerW, "power");
    const m3e::Rgb content = paintControl(cr, app, c);
    drawIcon(cr, "power", c.box.x + (c.box.w - kM3eIcon) / 2, c.box.y + (c.box.h - kM3eIcon) / 2, static_cast<int>(kM3eIcon), toColor(content), c.ia.select.value > 0.5);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The status icons: network, volume, bluetooth and notifications as icon buttons in one bright pill.

constexpr double kM3eStatusW = kM3eAccentH;
std::map<std::string, BarControl> g_statusBtns;

bool statusShown(const App& app, const std::string& m) { return m != "bluetooth" || app.btBar.bt != "absent"; }

const char* statusIcon(const App& app, const std::string& m) {
    if (m == "network") return app.netKind == "wifi" ? "wifi" : app.netKind == "ethernet" ? "lan" : app.netKind == "vpn" ? "vpn_lock" : "link_broken";
    if (m == "volume") return app.muted || app.volume == 0 ? "volume_off" : app.volume < 50 ? "volume_down" : "volume_up";
    if (m == "bluetooth") return app.btBar.bt == "off" ? "bluetooth_disabled" : !app.btBar.name.empty() ? "bluetooth_connected" : "bluetooth";
    return app.cfg.doNotDisturb ? "notifications_off" : app.notifCount > 0 ? "notifications_active" : "notifications";
}

void m3ePaintStatus(cairo_t* cr, const App& app, Bar& bar, const std::string& m) {
    BarControl& c = g_statusBtns[m];
    placeControl(c, bar, slotX(bar, m.c_str()), kM3eStatusW, m);
    const m3e::Rgb content = paintControl(cr, app, c);
    const bool dim = (m == "network" && app.netKind == "none") || (m == "volume" && app.muted) || (m == "bluetooth" && app.btBar.bt == "off");
    const double ix = c.box.x + (c.box.w - kM3eIcon) / 2, iy = c.box.y + (c.box.h - kM3eIcon) / 2;
    drawIcon(cr, statusIcon(app, m), ix, iy, static_cast<int>(kM3eIcon), toColor(dim ? m3e::mix(content, role(app, "primary"), 0.45) : content), false);
    if (m == "notifications" && app.notifCount > 0 && !app.cfg.doNotDisturb) {  // (the small badge, on the icon's top-trailing corner)
        cairo_new_sub_path(cr);
        cairo_arc(cr, ix + kM3eIcon - 2, iy + 3, m3e::size::badgeDot / 2 + 1, 0, 2 * M_PI);
        m3e::source(cr, role(app, "primary"));
        cairo_fill(cr);
        cairo_new_sub_path(cr);
        cairo_arc(cr, ix + kM3eIcon - 2, iy + 3, m3e::size::badgeDot / 2, 0, 2 * M_PI);
        m3e::source(cr, role(app, "error"));
        cairo_fill(cr);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The upstream modules our bar draws: which, their widths and hits, paint and animated states.

const std::vector<std::string>& m3eOwnModules() {
    static const std::vector<std::string> mods = {"clock", "power", "network", "volume", "bluetooth", "notifications"};
    return mods;
}

bool bloomPaints(const App& app, const char* module) {
    if (!bloomM3eBar(app)) return false;
    const auto& mods = m3eOwnModules();
    return std::find(mods.begin(), mods.end(), module) != mods.end();
}

double m3eModuleWidth(const App& app, const std::string& m) {
    if (!bloomPaints(app, m.c_str())) return -1;
    if (m == "clock") return m3eClockWidth(app);
    if (m == "power") return kM3ePowerW;
    return statusShown(app, m) ? kM3eStatusW : 0;
}

Hit m3eHitTest(const Bar& bar, double x) {
    const App& app = *bar.app;
    if (!bloomM3eBar(app)) return HitNone;
    for (const std::string& m : m3eOwnModules()) {
        if (!hasSlot(bar, m.c_str())) continue;
        const double sx = slotX(bar, m.c_str()), w = m3eModuleWidth(app, m), pad = m == "clock" || m == "power" ? kM3ePillPad : 0;
        if (w <= 0 || x < sx - pad || x >= sx + w + pad) continue;
        return m == "clock" ? HitClock : m == "power" ? HitPower : m == "network" ? HitNetwork : m == "volume" ? HitVolume : m == "bluetooth" ? HitBluetooth : HitNotif;
    }
    return HitNone;
}

void m3eBarPaint(cairo_t* cr, App& app, Bar& bar) {
    if (!bloomM3eBar(app)) return;
    if (hasSlot(bar, "clock")) m3ePaintClock(cr, app, bar);
    if (hasSlot(bar, "power")) m3ePaintPower(cr, app, bar);
    for (const char* m : {"network", "volume", "bluetooth", "notifications"})
        if (hasSlot(bar, m) && statusShown(app, m)) m3ePaintStatus(cr, app, bar, m);
}

// Hover, press and selection of the rebuilt upstream modules (their clicks stay upstream's: the hit test answers with upstream's hits).
bool m3eControlsStep(App& app, double dt, bool pressedLeft) {
    std::vector<std::pair<BarControl*, bool>> all = {{&g_clockBtn, app.clockP.open() && app.clockP.kind == 0}, {&g_powerBtn, app.power.open()}};
    for (auto& [m, c] : g_statusBtns)
        all.push_back({&c, m == "notifications" ? app.panel.open() : m == "volume" ? app.amenu.open() : m == "bluetooth" ? app.btMenu.open() : false});
    bool moving = false;
    for (auto& [c, selected] : all) {
        const bool over = bloomM3eBar(app) && c->hovered(app);
        c->ia.update(over, over && pressedLeft, selected);
        if (c->ia.step(dt) && c->bar) {
            moving = true;
            draw(*const_cast<Bar*>(c->bar));
        }
    }
    return moving;
}
