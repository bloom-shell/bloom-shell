// The Material 3 Expressive bar (barStyle "m3e", docs/design.md). Geometry: upstream's island layout, the islands full pills on `surface`
// (the lowest tier), the widgets grouped into connected pills on secondary-container (32 tall, 4 px from the island, outer corners full,
// inner 8, 6 px apart), and inside a group the accents: 24 tall pills and discs 4 px in, so every corner is concentric. The widgets rebuilt for it (clock, power, agents) are
// drawn here; the others keep upstream's look inside the groups until they are rebuilt.
// Part of main.cpp: included at the end, inside its anonymous namespace.

bool bloomM3eBar(const App& app) { return g_bloomM3eBar && app.cfg.barStyle == "island"; }

constexpr double kM3eCellH = m3e::size::buttonXs;               // a group's height (32)
constexpr double kM3eAccentInset = m3e::space::x1;                // accents sit 4 px inside their group
constexpr double kM3eAccentH = kM3eCellH - 2 * kM3eAccentInset;  // 24
constexpr double kM3eControl = m3e::size::buttonXs;    // controls of cards and popups (the bar's are its groups)

double bloomIslandRadius(const App& app, double height, double fallback) { return bloomM3eBar(app) ? m3e::corner::full(height) : fallback; }
// From the island's side to the first widget: the group sits as far from the side as from the top (4), plus the group's own pad.
double bloomIslandPad(const App& app, double fallback) { return bloomM3eBar(app) ? (kBarHeight - kM3eCellH) / 2 + kGroupPad : fallback; }
double bloomCellMidRadius(const App& app, double fallback) { return bloomM3eBar(app) ? m3e::corner::s : fallback; }
double bloomCellHeight(const App& app, double fallback) { return bloomM3eBar(app) ? kM3eCellH : fallback; }
double bloomGroupSpacing(const App& app, double fallback) { return bloomM3eBar(app) ? 6 : fallback; }
const char* bloomCellColor(const App& app) { return bloomM3eBar(app) ? "secondary_container" : nullptr; }

// The bar is the lowest tier in every style: its groups and controls sit on brighter ones.
const char* bloomBarSurface(const App&) { return "surface"; }

bool bloomPaints(const App& app, const char* module) {
    if (!bloomM3eBar(app)) return false;
    const std::string m = module;
    return m == "clock" || m == "power";
}

m3e::Rgb role(const App& app, const char* name) { return m3e::rgb(app.color(name)); }
Color toColor(const m3e::Rgb& c) { return {c.r, c.g, c.b}; }

// Seconds on the steady clock, for the springs.
double bloomSeconds(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); }

// A widget of the M3E bar: its segment of a group (box and corners) and how it feels. Its owner sets the box when it paints and steps
// `ia` every frame.
struct BarControl {
    m3e::Interaction ia;
    m3e::Box box;
    double rl = 0, rr = 0;     // the segment's corners on the left and on the right (full at the ends of its group, 4 inside it)
    const Bar* bar = nullptr;  // the bar it was painted on last
    bool pressed = false;

    bool hovered(const App& app) const { return bar && app.hoverBar == bar && box.contains(app.pointerX, app.pointerY); }
};

// The segment of `slot`..`slot + width` in its group (the cell upstream laid out for the module).
void placeControl(BarControl& c, const Bar& bar, double slot, double width) {
    c.bar = &bar;
    c.box = {slot - kGroupPad, (bar.height - kM3eCellH) / 2.0, width + 2 * kGroupPad, kM3eCellH};
    c.rl = c.rr = kM3eCellH / 2;
    for (const GroupSpan& g : bar.groups)
        if (g.x0 <= c.box.x + 1 && c.box.x + c.box.w <= g.x1 + 1) {
            c.rl = std::abs(g.x0 - c.box.x) < 1 ? g.rl : m3e::corner::s;
            c.rr = std::abs(g.x1 - c.box.x - c.box.w) < 1 ? g.rr : m3e::corner::s;
        }
}

// A segment's feedback: when selected it goes fully round and `secondary` (the selected segment of a connected group, one step brighter
// than the group),
// the state layer in its content color on top; the corners squeeze a little while pressed. Returns the content color.
m3e::Rgb paintSegment(cairo_t* cr, const App& app, const BarControl& c) {
    const double on = std::clamp(c.ia.select.value, 0.0, 1.0), full = c.box.h / 2;
    const double squeeze = std::clamp(c.ia.morph.value, 0.0, 1.2) * 4;
    const double rl = std::max(2.0, c.rl + (full - c.rl) * c.ia.select.value - squeeze), rr = std::max(2.0, c.rr + (full - c.rr) * c.ia.select.value - squeeze);
    const m3e::Rgb content = m3e::mix(role(app, "on_secondary_container"), role(app, "on_secondary"), on);
    if (on > 0) {
        m3e::path(cr, c.box, rl, rr, rr, rl);
        m3e::source(cr, role(app, "secondary"), on);
        cairo_fill(cr);
    }
    if (c.ia.layer() > 0) {
        m3e::path(cr, c.box, rl, rr, rr, rl);
        m3e::source(cr, content, c.ia.layer());
        cairo_fill(cr);
    }
    return content;
}

// A measuring layout, for widths outside of a paint.
PangoLayout* measureLayout() {
    static cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    static cairo_t* cr = cairo_create(s);
    static PangoLayout* layout = pango_cairo_create_layout(cr);
    return layout;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Clock: the date as a label, the time in a primary pill (the one bright thing of its group).

const m3e::TextStyle kM3eClockDate{m3e::type::labelLarge};
const m3e::TextStyle kM3eClockTime{m3e::type::titleMedium, true, true};
constexpr double kM3eClockLead = 12, kM3eClockGap = 8, kM3eTimePad = 10;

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
    std::strftime(buf, sizeof buf, "%a %d %b", std::localtime(&now));
    return buf;
}

double m3eClockWidth(const App& app) {
    PangoLayout* L = measureLayout();
    const std::string date = m3eDateText(app);
    const double dw = date.empty() ? 0 : m3e::textWidth(L, date, kM3eClockDate) + kM3eClockGap;
    const double pill = m3e::textWidth(L, "00:00", kM3eClockTime) + 2 * kM3eTimePad;  // (tabular figures: every time is this wide)
    return (date.empty() ? kM3eAccentInset : kM3eClockLead) + dw + pill + kM3eAccentInset - 2 * kGroupPad;
}

void m3ePaintClock(cairo_t* cr, const App& app, Bar& bar) {
    BarControl& c = g_clockBtn;
    placeControl(c, bar, clockX(bar), m3eClockWidth(app));
    const m3e::Rgb content = paintSegment(cr, app, c);
    PangoLayout* L = pango_cairo_create_layout(cr);
    const std::string date = m3eDateText(app);
    const double cy = c.box.y + c.box.h / 2;
    double x = c.box.x + (date.empty() ? kM3eAccentInset : kM3eClockLead);
    if (!date.empty()) x += m3e::text(cr, L, date, kM3eClockDate, x, cy, content) + kM3eClockGap;
    const m3e::Box pill{x, c.box.y + kM3eAccentInset, c.box.x + c.box.w - kM3eAccentInset - x, kM3eAccentH};
    m3e::fill(cr, pill, m3e::corner::full(kM3eAccentH), role(app, "primary"));
    const std::string time = m3eTimeText(app);
    const double tw = m3e::textWidth(L, time, kM3eClockTime);
    m3e::text(cr, L, time, kM3eClockTime, pill.x + (pill.w - tw) / 2, cy, role(app, "on_primary"));
    g_object_unref(L);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Power: a tertiary disc at the end of its group; pressed, the disc squeezes toward a squircle.

BarControl g_powerBtn;
constexpr double kM3ePowerW = kM3eAccentH + 2 * kM3eAccentInset - 2 * kGroupPad;  // (the segment is as wide as it is tall)

void m3ePaintPower(cairo_t* cr, const App& app, Bar& bar) {
    BarControl& c = g_powerBtn;
    placeControl(c, bar, slotX(bar, "power"), kM3ePowerW);
    paintSegment(cr, app, c);
    const m3e::Box disc{c.box.x + kM3eAccentInset, c.box.y + kM3eAccentInset, kM3eAccentH, kM3eAccentH};
    const double r = std::max(m3e::corner::s * 0.75, kM3eAccentH / 2 - std::clamp(c.ia.morph.value, 0.0, 1.2) * 5 - c.ia.select.value * 3);
    m3e::fill(cr, disc, r, role(app, "tertiary"));
    m3e::fill(cr, disc, r, role(app, "on_tertiary"), c.ia.layer());
    drawIcon(cr, "power", disc.x + (kM3eAccentH - 16) / 2, disc.y + (kM3eAccentH - 16) / 2, 16, toColor(role(app, "on_tertiary")), c.ia.select.value > 0.5);
}

// The upstream modules our bar draws: their widths and hits, and their animated states.
double m3eModuleWidth(const App& app, const std::string& m) {
    if (!bloomPaints(app, m.c_str())) return -1;
    return m == "clock" ? m3eClockWidth(app) : kM3ePowerW;
}

Hit m3eHitTest(const Bar& bar, double x) {
    const App& app = *bar.app;
    if (bloomPaints(app, "clock") && hasSlot(bar, "clock") && x >= clockX(bar) && x < clockX(bar) + m3eClockWidth(app)) return HitClock;
    if (bloomPaints(app, "power") && hasSlot(bar, "power") && x >= slotX(bar, "power") && x < slotX(bar, "power") + kM3ePowerW) return HitPower;
    return HitNone;
}

void m3eBarPaint(cairo_t* cr, App& app, Bar& bar) {
    if (!bloomM3eBar(app)) return;
    if (hasSlot(bar, "clock")) m3ePaintClock(cr, app, bar);
    if (hasSlot(bar, "power")) m3ePaintPower(cr, app, bar);
}

// Hover and press of the rebuilt upstream modules (their clicks stay upstream's: the hit test answers with upstream's hits).
bool m3eControlsStep(App& app, double dt, bool pressedLeft) {
    bool moving = false;
    for (BarControl* c : {&g_clockBtn, &g_powerBtn}) {
        const bool over = c->hovered(app);
        const bool selected = c == &g_clockBtn ? app.clockP.open() && app.clockP.kind == 0 : app.power.open();
        c->ia.update(over, over && pressedLeft, selected);
        if (c->ia.step(dt) && c->bar) {
            moving = true;
            draw(*const_cast<Bar*>(c->bar));
        }
    }
    return moving;
}
