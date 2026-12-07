// Agent limits: how much of their plan the AI coding agents have used (Claude Code, Codex, Antigravity). The bar widget shows one number,
// the weekly window (or the 5 hour one, Settings) of the first agent in the chosen order that has data; hovering it opens a card with
// every window of every agent installed on this PC. scripts/agent-limits.py asks the agents' own accounts.
// The first widget written on the M3E foundation (src/m3e/m3e.h, docs/design.md). Part of main.cpp: included at the end.

// ---------------------------------------------------------------------------------------------------------------------------------------
// Data

struct AgentWindow {
    std::string kind, label;  // kind: session | weekly | other
    int used = 0;
    long long resetsAt = 0;
};
struct Agent {
    std::string id, name, state, plan, message;
    bool installed = false, stale = false;
    long long capturedAt = 0;
    std::vector<AgentWindow> windows;
};

std::mutex g_agentsMx;
std::string g_agentsText;                // the script's last answer (under g_agentsMx)
std::atomic<uint64_t> g_agentsVersion{0};
std::atomic<bool> g_agentsWanted{false}, g_agentsForce{false}, g_agentsStarted{false};
ServiceWake& g_agentsWake = *new ServiceWake;

void agentsLoop(std::string script) {
    using Clock = std::chrono::steady_clock;
    auto next = Clock::time_point{};
    for (;;) {
        const auto seen = g_agentsWake.snapshot();
        const bool force = g_agentsForce.exchange(false);
        if (g_agentsWanted.load() && (force || Clock::now() >= next)) {
            std::string out;
            if (FILE* p = popen(("python3 '" + script + "' --tsv" + (force ? " --force" : "") + " 2>/dev/null").c_str(), "r")) {
                char buf[1024];
                for (size_t n; (n = fread(buf, 1, sizeof buf, p)) > 0;) out.append(buf, n);
                pclose(p);
            }
            next = Clock::now() + std::chrono::minutes(1);
            if (!out.empty()) {
                { std::lock_guard<std::mutex> lk(g_agentsMx); g_agentsText = out; }
                g_agentsVersion++;
                if (g_weatherWrite >= 0) { const char b = 'g'; (void)!write(g_weatherWrite, &b, 1); }  // (wakes the main loop)
            }
        }
        g_agentsWake.wait(seen, g_agentsWanted.load() ? next : Clock::time_point::max());
    }
}

void agentsWant(bool want, bool force = false) {
    if (force) g_agentsForce = true;
    if (g_agentsWanted.exchange(want) != want || force) g_agentsWake.signal();
    if (want && !g_agentsStarted.exchange(true)) std::thread(agentsLoop, assetsDir() + "/../scripts/agent-limits.py").detach();
}

// Lines of tab-separated fields: `P id name state installed stale capturedAt plan message`, `W id kind label usedPct resetsAt`.
std::vector<Agent> agentsParse(const std::string& text) {
    std::vector<Agent> out;
    std::stringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        std::vector<std::string> f;
        std::stringstream fields(line);
        for (std::string v; std::getline(fields, v, '\t');) f.push_back(v);
        if (f.size() >= 7 && f[0] == "P") {
            Agent a;
            a.id = f[1], a.name = f[2], a.state = f[3], a.installed = f[4] == "1", a.stale = f[5] == "1";
            a.capturedAt = std::atoll(f[6].c_str());
            if (f.size() > 7) a.plan = f[7];
            if (f.size() > 8) a.message = f[8];
            out.push_back(a);
        } else if (f.size() >= 6 && f[0] == "W") {
            for (Agent& a : out)
                if (a.id == f[1]) a.windows.push_back({f[2], f[3], std::clamp(std::atoi(f[4].c_str()), 0, 100), std::atoll(f[5].c_str())});
        }
    }
    return out;
}

struct AgentsView {
    std::vector<Agent> agents;
    bool ready = false;
    uint64_t version = 0;
};
AgentsView g_agents;

std::vector<std::string> agentsOrder() {
    std::vector<std::string> out;
    std::stringstream ss(bloomGet("agentsOrder"));
    for (std::string id; std::getline(ss, id, ',');) out.push_back(id);
    return out;
}

const Agent* agentById(const std::string& id) {
    for (const Agent& a : g_agents.agents)
        if (a.id == id) return &a;
    return nullptr;
}

// The window the bar shows for `a`: the kind chosen in Settings, else the agent's longest one (Codex's free plan has only a monthly window).
const AgentWindow* agentWindow(const Agent& a) {
    const std::string& want = bloomGet("agentsWindow");
    for (const AgentWindow& w : a.windows)
        if (w.kind == want) return &w;
    for (const char* kind : {"weekly", "other", "session"})
        for (const AgentWindow& w : a.windows)
            if (w.kind == kind) return &w;
    return nullptr;
}

// The agent of the bar: the first one in the chosen order that has a number to show.
const Agent* barAgent() {
    for (const std::string& id : agentsOrder())
        if (const Agent* a = agentById(id); a && agentWindow(*a)) return a;
    return nullptr;
}

const char* agentIcon(const std::string& id) { return id == "claude" ? "stars" : id == "codex" ? "terminal" : id == "antigravity" ? "rocket_launch" : "openai"; }
const char* agentShape(const std::string& id) { return id == "claude" ? "Clover4Leaf" : id == "codex" ? "Cookie7Sided" : id == "antigravity" ? "Gem" : "Circle"; }

// How close to the limit: the accent while there is room, tertiary from 75 %, error from 90 %.
const char* usageRole(int used) { return used >= 90 ? "error" : used >= 75 ? "tertiary" : "primary"; }

std::string untilText(long long at) {
    if (at <= 0) return "";
    const long long s = std::max<long long>(0, at - std::time(nullptr));
    if (s < 60) return i18n::tr("now");
    const long long m = s / 60, h = m / 60, d = h / 24;
    if (m < 60) return std::to_string(m) + "m";
    if (h < 24) return std::to_string(h) + "h " + std::to_string(m % 60) + "m";
    return std::to_string(d) + "d " + std::to_string(h % 24) + "h";
}
std::string agoText(long long at) {
    if (at <= 0) return i18n::tr("earlier");
    const long long m = std::max<long long>(1, (std::time(nullptr) - at) / 60), h = m / 60;
    return m < 60 ? std::to_string(m) + "m" : h < 24 ? std::to_string(h) + "h" : std::to_string(h / 24) + "d";
}


// ---------------------------------------------------------------------------------------------------------------------------------------
// The bar widget, a segment of its group: the agent's icon inside a ring that fills as the limit is used, and the number. It stays
// selected while its card is open.

constexpr double kRingD = kM3eAccentH, kRingStroke = 2.5, kAgentsGap = 6, kAgentsTrail = 10;
const m3e::TextStyle kAgentsLabel{m3e::type::labelLarge, true, true};

BarControl g_agentsBtn;

std::string agentsBarText() {
    const Agent* a = barAgent();
    const AgentWindow* w = a ? agentWindow(*a) : nullptr;
    return w ? std::to_string(w->used) + "%" : "—";
}

double agentsBarWidth() {
    return kM3eAccentInset + kRingD + kAgentsGap + m3e::textWidth(measureLayout(), agentsBarText(), kAgentsLabel) + kAgentsTrail - 2 * kGroupPad;
}

// A circular progress indicator (M3): the active arc from the top, clockwise, a gap, then the track.
void usageRing(cairo_t* cr, double cx, double cy, double d, double fraction, const m3e::Rgb& active, const m3e::Rgb& track) {
    const double r = (d - kRingStroke) / 2, start = -M_PI / 2, gap = fraction > 0 && fraction < 1 ? 0.35 : 0;
    const double end = start + 2 * M_PI * std::clamp(fraction, 0.0, 1.0);
    cairo_set_line_width(cr, kRingStroke);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    if (fraction < 1) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, r, end + gap, start + 2 * M_PI - gap);
        m3e::source(cr, track);
        cairo_stroke(cr);
    }
    if (fraction > 0) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, r, start, std::max(start + 0.05, end));
        m3e::source(cr, active);
        cairo_stroke(cr);
    }
}

void agentsBarPaint(cairo_t* cr, App& app, Bar& bar) {
    BarControl& c = g_agentsBtn;
    placeControl(c, bar, slotX(bar, "agents"), agentsBarWidth());
    const m3e::Rgb content = paintSegment(cr, app, c);
    const Agent* a = barAgent();
    const AgentWindow* w = a ? agentWindow(*a) : nullptr;
    const double cy = c.box.y + c.box.h / 2, rx = c.box.x + kM3eAccentInset + kRingD / 2;
    const int used = w ? w->used : 0;
    usageRing(cr, rx, cy, kRingD, used / 100.0, role(app, usageRole(used)), role(app, "outline_variant"));
    drawIcon(cr, agentIcon(a ? a->id : ""), rx - 7, cy - 7, 14, toColor(content), c.ia.select.value > 0.5);
    const m3e::Rgb ink = used >= 75 ? m3e::mix(role(app, usageRole(used)), content, c.ia.select.value) : content;
    PangoLayout* layout = pango_cairo_create_layout(cr);
    m3e::text(cr, layout, agentsBarText(), kAgentsLabel, c.box.x + kM3eAccentInset + kRingD + kAgentsGap, cy, ink);
    g_object_unref(layout);
}

double bloomModuleWidth(const App& app, const std::string& module) {
    if (module == "agents") return sideBar(app) ? 0 : agentsBarWidth();
    return m3eModuleWidth(app, module);
}

Hit bloomHitTest(const Bar& bar, double x) {
    constexpr Hit kHitAgents = 5000;
    if (hasSlot(bar, "agents")) {
        const double sx = slotX(bar, "agents");
        if (x >= sx && x < sx + agentsBarWidth()) return kHitAgents;
    }
    return m3eHitTest(bar, x);
}

void bloomBarPaint(cairo_t* cr, App& app, Bar& bar) {
    m3eBarPaint(cr, app, bar);
    if (hasSlot(bar, "agents")) agentsBarPaint(cr, app, bar);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The card: a surface-container card under the widget, grown out of it on a fast spatial spring, its content fading in on an effects one.

constexpr double kCardW = 400, kCardPad = 16, kCardRadius = m3e::corner::xl, kCardShadow = 16, kCardGapFromBar = 8;
constexpr double kBlockPad = 12, kBlockShape = 40, kRowH = 24, kHeaderH = 48;
constexpr double kBlockOuter = kCardRadius - kCardPad, kBlockInner = m3e::corner::xs;  // (segmented: concentric outside, tight inside)

struct AgentsCard {
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    bool configured = false, onCard = false, wanted = false;
    bool pinned = false;        // opened by `bloom agents open`: stays until closed the same way or by a click on the widget
    bool suppressed = false;    // closed by a click: the hover does not open it again until the pointer has left the widget
    bool up = false;            // the bar is at the bottom: the card grows upwards
    int surfW = 0, surfH = 0;
    double cardH = 0;
    m3e::Spring reveal{m3e::springs::fastSpatial}, fade{m3e::springs::fastEffects};
    BarControl refresh;         // the refresh button of the header (its box is in card coordinates)
    double hoverSince = -1, leftAt = -1, lastDraw = 0;
};
AgentsCard g_card;

std::vector<const Agent*> cardAgents() {
    std::vector<const Agent*> out;
    for (const std::string& id : agentsOrder())
        if (const Agent* a = agentById(id); a && a->installed) out.push_back(a);
    return out;
}

double blockHeight(const Agent& a) {
    double h = 20;  // the name
    if (a.state != "ok" || a.stale) h += 20;
    h += a.windows.size() * kRowH;
    return kBlockPad + std::max(kBlockShape, h) + kBlockPad;
}

double cardHeight() {
    double h = kCardPad + kHeaderH + m3e::space::x2;
    const auto list = cardAgents();
    if (!g_agents.ready || list.empty()) h += 56;
    for (size_t i = 0; i < list.size(); i++) h += blockHeight(*list[i]) + (i ? 2 : 0);
    return h + kCardPad;
}

void agentsCardBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kAgentsCardBuffer = {agentsCardBufferRelease};

void paintAgentBlock(cairo_t* cr, PangoLayout* L, const App& app, const Agent& a, const m3e::Box& b, bool first, bool last) {
    const double top = first ? kBlockOuter : kBlockInner, bottom = last ? kBlockOuter : kBlockInner;
    m3e::path(cr, b, top, top, bottom, bottom);
    m3e::source(cr, role(app, "surface_container_high"));
    cairo_fill(cr);
    const bool ok = !a.windows.empty();
    int worst = 0;
    for (const AgentWindow& w : a.windows) worst = std::max(worst, w.used);
    // The agent's mark: its icon cut into its own library shape.
    const double sx = b.x + kBlockPad, sy = b.y + kBlockPad;
    shapePath(cr, agentShape(a.id), sx, sy, kBlockShape);
    m3e::source(cr, role(app, ok ? "primary_container" : "surface_container_highest"));
    cairo_fill(cr);
    drawIcon(cr, agentIcon(a.id), sx + (kBlockShape - 24) / 2, sy + (kBlockShape - 24) / 2, 24,
             toColor(role(app, ok ? (worst >= 75 ? usageRole(worst) : "on_primary_container") : "on_surface_variant")), true);
    const double tx = sx + kBlockShape + kBlockPad, tw = b.x + b.w - kBlockPad - tx;
    double y = b.y + kBlockPad + 10;
    const double nameW = m3e::text(cr, L, a.name, {m3e::type::titleSmall, true}, tx, y, role(app, "on_surface"));
    if (!a.plan.empty()) {
        std::string plan = a.plan;
        plan[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(plan[0])));
        m3e::text(cr, L, plan, {m3e::type::labelMedium}, tx + nameW + 8, y, role(app, "on_surface_variant"));
    }
    y += 10;
    if (a.state != "ok" || a.stale) {
        std::string why = a.message.empty() ? i18n::tr("No data") : a.message;
        if (a.stale) why = std::string(i18n::tr("Last known")) + " · " + agoText(a.capturedAt) + (a.message.empty() ? "" : " · " + a.message);
        m3e::text(cr, L, why, {m3e::type::bodySmall}, tx, y + 10, role(app, a.state == "error" && !a.stale ? "error" : "on_surface_variant"));
        y += 20;
    }
    constexpr double labelW = 92, pctW = 40, resetW = 58;
    for (const AgentWindow& w : a.windows) {
        const double cy = y + kRowH / 2;
        cairo_save(cr);
        cairo_rectangle(cr, tx, y, labelW - 8, kRowH);
        cairo_clip(cr);
        m3e::text(cr, L, w.label, {m3e::type::bodySmall}, tx, cy, role(app, "on_surface"));
        cairo_restore(cr);
        const double px = tx + labelW, pw = tw - labelW - pctW - resetW - 8;
        m3e::linearProgress(cr, {px, cy - 2, pw, 4}, w.used / 100.0, role(app, usageRole(w.used)), role(app, "secondary_container"));
        const std::string pct = std::to_string(w.used) + "%";
        const m3e::TextStyle pctStyle{m3e::type::labelMedium, true, true};
        m3e::text(cr, L, pct, pctStyle, px + pw + pctW - m3e::textWidth(L, pct, pctStyle), cy, role(app, w.used >= 75 ? usageRole(w.used) : "on_surface"));
        if (w.resetsAt > 0) m3e::text(cr, L, untilText(w.resetsAt), {m3e::type::labelSmall, false, true}, px + pw + pctW + 8, cy, role(app, "on_surface_variant"));
        y += kRowH;
    }
}

void drawAgentsCard(App& app) {
    AgentsCard& C = g_card;
    if (!C.surface || !C.configured) return;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, C.surfW, C.surfH, C.scale.factor(), "bloom-agents")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    const double reveal = std::max(0.0, C.reveal.value), fade = std::clamp(C.fade.value, 0.0, 1.0);
    const double fullH = C.cardH, shownH = std::min(fullH * reveal, fullH + kCardShadow / 2);
    const m3e::Box card{kCardShadow, C.up ? kCardShadow + fullH - shownH : kCardShadow, kCardW, shownH};
    if (shownH > 1) {
        // Elevation level 2: a soft shadow, only because the card floats over the desktop.
        for (int i = 6; i >= 1; i--) m3e::fill(cr, {card.x - i, card.y - i + 2, card.w + 2 * i, card.h + 2 * i}, kCardRadius + i, {0, 0, 0}, 0.025 * fade);
        m3e::fill(cr, card, kCardRadius, role(app, "surface_container"), 0.98 * fade + 0.02);
        cairo_save(cr);
        m3e::path(cr, card, kCardRadius);
        cairo_clip(cr);
        cairo_translate(cr, card.x, card.y);
        if (C.up) cairo_translate(cr, 0, shownH - fullH);
        cairo_push_group(cr);
        PangoLayout* L = pango_cairo_create_layout(cr);
        // Header: what this is, whose number the bar shows, the number, and a refresh button.
        const Agent* top = barAgent();
        const AgentWindow* tw = top ? agentWindow(*top) : nullptr;
        const double hy = kCardPad + kHeaderH / 2;
        m3e::text(cr, L, i18n::tr("Agent limits"), {m3e::type::titleLarge, true}, kCardPad, hy - 8, role(app, "on_surface"));
        if (tw) m3e::text(cr, L, top->name + " · " + tw->label, {m3e::type::bodySmall}, kCardPad, hy + 14, role(app, "on_surface_variant"));
        C.refresh.box = {kCardW - kCardPad - kM3eControl, hy - kM3eControl / 2, kM3eControl, kM3eControl};
        const m3e::Rgb onVar = role(app, "on_surface_variant");
        m3e::fill(cr, C.refresh.box, C.refresh.ia.corner(kM3eControl), onVar, C.refresh.ia.layer());
        drawIcon(cr, "refresh", C.refresh.box.x + 6, C.refresh.box.y + 6, 20, toColor(onVar));
        if (tw) {
            const std::string pct = std::to_string(tw->used) + "%";
            const m3e::TextStyle big{m3e::type::headlineSmall, true, true};
            const double pw = m3e::textWidth(L, pct, big);
            m3e::text(cr, L, pct, big, C.refresh.box.x - m3e::space::x2 - pw, hy, role(app, usageRole(tw->used)));
        }
        double y = kCardPad + kHeaderH + m3e::space::x2;
        const auto list = cardAgents();
        if (!g_agents.ready || list.empty()) {
            m3e::fill(cr, {kCardPad, y, kCardW - 2 * kCardPad, 56}, kBlockOuter, role(app, "surface_container_high"));
            m3e::text(cr, L, g_agents.ready ? i18n::tr("No agents on this PC") : i18n::tr("Loading…"), {m3e::type::bodyMedium}, kCardPad + kBlockPad, y + 28, role(app, "on_surface_variant"));
        }
        for (size_t i = 0; i < list.size(); i++) {
            const double h = blockHeight(*list[i]);
            paintAgentBlock(cr, L, app, *list[i], {kCardPad, y, kCardW - 2 * kCardPad, h}, i == 0, i + 1 == list.size());
            y += h + 2;
        }
        g_object_unref(L);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, std::clamp((fade - 0.3) / 0.7, 0.0, 1.0));  // (the content follows the container in)
        cairo_restore(cr);
    }
    cairo_destroy(cr);
    // Only the card takes the pointer.
    wl_region* region = wl_compositor_create_region(app.compositor);
    if (shownH > 1) wl_region_add(region, static_cast<int>(card.x), static_cast<int>(card.y), static_cast<int>(card.w), static_cast<int>(card.h));
    wl_surface_set_input_region(C.surface, region);
    wl_region_destroy(region);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kAgentsCardBuffer, nullptr);
    hidpi::present(C.surface, buffer, hf, C.scale);
}

void destroyAgentsCard(App& app) {
    AgentsCard& C = g_card;
    if (!C.surface) return;
    inputSurfaceDestroyed(app, C.surface);
    if (C.layer) zwlr_layer_surface_v1_destroy(C.layer);
    hidpi::detach(C.scale);
    wl_surface_destroy(C.surface);
    C.surface = nullptr;
    C.layer = nullptr;
    C.configured = C.onCard = false;
    C.reveal.snap(0);
    C.fade.snap(0);
}

void onAgentsCardConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    g_card.configured = true;
    drawAgentsCard(*static_cast<App*>(d));
}
void onAgentsCardClosed(void* d, zwlr_layer_surface_v1*) { destroyAgentsCard(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kAgentsCardListener = {onAgentsCardConfigure, onAgentsCardClosed};

void openAgentsCard(App& app) {
    AgentsCard& C = g_card;
    C.wanted = true;
    C.reveal.spec = m3e::springs::fastSpatial;
    C.reveal.to(1);
    C.fade.to(1);
    if (C.surface || !app.compositor || !app.layerShell || !g_agentsBtn.bar) return;
    Bar* bar = const_cast<Bar*>(g_agentsBtn.bar);
    const BarPopupAnchor anchor = barPopupAnchor(app, bar, "widget", [](const Bar& b, bool) { return slotX(b, "agents") + agentsBarWidth() / 2; });
    C.up = barAtEnd(app);
    C.cardH = cardHeight();
    C.surfW = static_cast<int>(kCardW + 2 * kCardShadow);
    C.surfH = static_cast<int>(std::ceil(C.cardH + 2 * kCardShadow));
    const double left = std::clamp(anchor.position - C.surfW / 2.0, 0.0, std::max(0.0, anchor.length - C.surfW));
    const int edge = static_cast<int>(app.cfg.frame + anchor.gap + kBarHeight + kCardGapFromBar - kCardShadow);
    C.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, C.scale, C.surface, [&app] { drawAgentsCard(app); });
    C.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, C.surface, bar->output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "bloom-agents");
    zwlr_layer_surface_v1_set_anchor(C.layer, (C.up ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_margin(C.layer, C.up ? 0 : edge, 0, C.up ? edge : 0, static_cast<int>(left));
    zwlr_layer_surface_v1_set_size(C.layer, C.surfW, C.surfH);
    zwlr_layer_surface_v1_set_exclusive_zone(C.layer, -1);
    zwlr_layer_surface_v1_add_listener(C.layer, &kAgentsCardListener, &app);
    wl_surface_commit(C.surface);
}

void closeAgentsCard() {
    AgentsCard& C = g_card;
    C.wanted = C.pinned = false;
    C.reveal.spec = m3e::springs::fastEffects;  // (leaving: quick, and no bounce)
    C.reveal.to(0);
    C.fade.to(0);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Input and frames

void bloomPointerEnter(App&, wl_surface* surface) { g_card.onCard = g_card.surface && surface == g_card.surface; }
void bloomPointerLeave(App& app, wl_surface* surface) {
    if (g_card.surface && surface == g_card.surface) {
        g_card.onCard = false;
        g_card.refresh.ia.update(false, false);
        drawAgentsCard(app);
    }
}

bool bloomPointerMotion(App& app, double x, double y) {
    if (!g_card.onCard) return false;
    app.pointerX = x;
    app.pointerY = y;
    const double cx = x - kCardShadow, cy = y - kCardShadow - (g_card.up ? g_card.cardH * (1 - g_card.reveal.value) : 0);
    g_card.refresh.ia.update(g_card.refresh.box.contains(cx, cy), g_card.refresh.pressed);
    return true;
}

bool bloomPointerButton(App& app, uint32_t button, bool pressed) {
    constexpr uint32_t kLeft = 0x110, kMiddle = 0x112;
    if (g_card.onCard) {
        BarControl& r = g_card.refresh;
        if (button == kLeft) {
            const bool over = r.ia.hover.target > 0.5;
            if (pressed && over) r.pressed = true;
            if (!pressed && r.pressed && over) agentsWant(true, true);
            if (!pressed) r.pressed = false;
            r.ia.update(over, r.pressed);
        }
        return true;
    }
    BarControl& b = g_agentsBtn;
    if (!b.hovered(app)) return false;
    if (button == kMiddle) {
        if (pressed) agentsWant(true, true);
        return true;
    }
    if (button != kLeft) return false;
    if (pressed) b.pressed = true;
    else if (b.pressed) {  // (an action fires on release)
        b.pressed = false;
        if (g_card.wanted) { closeAgentsCard(); g_card.suppressed = true; }
        else { g_card.suppressed = false; openAgentsCard(app); }
    }
    return true;
}

void bloomTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    static m3e::FrameClock clock;
    const double t = bloomSeconds(now);
    m3e::reducedMotion() = !g_animEnabled;
    auto soon = [&](int ms) { timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms); };

    const bool inLayout = inBarLayout(app, "agents") && !sideBar(app);
    agentsWant(inLayout || g_card.surface);
    if (const uint64_t v = g_agentsVersion.load(); v != g_agents.version) {
        std::string text;
        { std::lock_guard<std::mutex> lk(g_agentsMx); text = g_agentsText; }
        g_agents.agents = agentsParse(text);
        g_agents.ready = true;
        g_agents.version = v;
        drawAll(app);  // (the widget's width may have changed)
        if (g_card.surface && std::abs(cardHeight() - g_card.cardH) > 0.5) { destroyAgentsCard(app); if (g_card.wanted) openAgentsCard(app); }
        else drawAgentsCard(app);
    }
    if (!inLayout) {
        if (g_card.surface) destroyAgentsCard(app);
        g_card.wanted = g_card.pinned = false;
        if (m3eControlsStep(app, clock.tick(t), app.inputButtons.count(0x110) > 0)) soon(16);
        else clock.rest();
        return;
    }

    // Hover intent: the card opens after the pointer has rested on the widget for 150 ms and closes 300 ms after it has left both.
    BarControl& b = g_agentsBtn;
    const bool over = b.hovered(app);
    AgentsCard& C = g_card;
    if (over || C.onCard) {
        C.leftAt = -1;
        if (over && C.hoverSince < 0) C.hoverSince = t;
        if (!C.wanted && over && !C.suppressed && t - C.hoverSince >= 0.15) openAgentsCard(app);
        else if (!C.wanted && over && !C.suppressed) soon(static_cast<int>((0.15 - (t - C.hoverSince)) * 1000) + 1);
    } else {
        C.hoverSince = -1;
        C.suppressed = false;
        if (C.wanted && !C.pinned) {
            if (C.leftAt < 0) C.leftAt = t;
            if (t - C.leftAt >= 0.3) closeAgentsCard();
            else soon(static_cast<int>((0.3 - (t - C.leftAt)) * 1000) + 1);
        }
    }
    b.ia.update(over, b.pressed && over, C.wanted);

    const double dt = clock.tick(t);
    bool moving = m3eControlsStep(app, dt, app.inputButtons.count(0x110) > 0);
    if (b.ia.step(dt) && b.bar) { moving = true; draw(*const_cast<Bar*>(b.bar)); }
    if (C.surface) {
        bool cardMoving = C.reveal.step(dt);
        cardMoving = C.fade.step(dt) || cardMoving;
        cardMoving = C.refresh.ia.step(dt) || cardMoving;
        if (!C.wanted && C.reveal.value <= 0.001 && !C.reveal.moving()) destroyAgentsCard(app);
        else if (cardMoving || t - C.lastDraw > 30) { C.lastDraw = t; drawAgentsCard(app); }
        moving = moving || cardMoving;
        if (C.surface) soon(30000);
    }
    if (moving) soon(16);
    else clock.rest();
}

// `bloom 'agents open|close|toggle|refresh'`
bool bloomIpc(App& app, const std::string& cmd, std::string& reply) {
    if (cmd.rfind("agents", 0) != 0 || (cmd.size() > 6 && cmd[6] != ' ')) return false;
    const std::string a = cmd.size() > 7 ? cmd.substr(7) : "toggle";
    if (a == "refresh") agentsWant(true, true);
    else if (a == "open" || (a == "toggle" && !g_card.wanted)) {
        if (!g_agentsBtn.bar) { reply = "add the agents widget to the bar first"; return true; }
        g_card.pinned = true;
        openAgentsCard(app);
    } else if (a == "close" || a == "toggle") closeAgentsCard();
    else { reply = "usage: agents [open|close|toggle|refresh]"; return true; }
    reply = "ok";
    return true;
}
