// The Material 3 Expressive bar (barStyle "m3e", docs/design.md): the island layout of upstream, with islands that are full pills on
// surface-container, 4 px of padding around 32 px controls (so the controls' full corners are concentric with the island), and the
// helpers our bar widgets draw with: a control's animated state and the colors and shapes of the M3E icon buttons.
// Part of main.cpp: included at the end, inside its anonymous namespace.

bool bloomM3eBar(const App& app) { return g_bloomM3eBar && app.cfg.barStyle == "island"; }

// The controls of an M3E bar are XS: 32 tall, in a 40 tall island.
constexpr double kM3eControl = m3e::size::buttonXs;

double bloomIslandRadius(const App& app, double height, double fallback) { return bloomM3eBar(app) ? m3e::corner::full(height) : fallback; }
double bloomIslandPad(const App& app, double fallback) { return bloomM3eBar(app) ? (kBarHeight - kM3eControl) / 2 : fallback; }
const char* bloomBarSurface(const App& app) { return bloomM3eBar(app) ? "surface_container" : "surface"; }

m3e::Rgb role(const App& app, const char* name) { return m3e::rgb(app.color(name)); }

// Seconds on the steady clock, for the springs.
double bloomSeconds(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); }

// A bar control: where it is and how it feels. Its owner sets `box` when it paints and steps it every frame.
struct BarControl {
    m3e::Interaction ia;
    m3e::Box box;
    const Bar* bar = nullptr;  // the bar it was painted on last
    bool pressed = false;

    bool hovered(const App& app) const {
        return bar && app.hoverBar == bar && box.contains(app.pointerX, app.pointerY);
    }
};

// The look of a standard icon button that toggles (M3E): no container at rest, a secondary-container fill and the square "selected"
// corners when on; the state layer in the content color. Returns the content color.
m3e::Rgb paintStandardToggle(cairo_t* cr, const App& app, const BarControl& c) {
    const double on = std::clamp(c.ia.select.value, 0.0, 1.0);
    const m3e::Rgb idle = role(app, "on_surface_variant"), sel = role(app, "on_secondary_container");
    const m3e::Rgb content = m3e::mix(idle, sel, on);
    const double r = c.ia.corner(c.box.h);
    m3e::fill(cr, c.box, r, role(app, "secondary_container"), on);
    m3e::fill(cr, c.box, r, content, c.ia.layer());
    return content;
}
