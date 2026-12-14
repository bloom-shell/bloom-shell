// AI usage: how much of their plan the AI coding agents have used (Claude Code, Codex, Antigravity). In the M3E bar it takes over
// upstream's "aiusage" widget, with upstream's look (the agent's icon and its number) and the real limits of the accounts: one agent, the one
// picked in Settings (or the first other with data), its weekly or 5 hour window (Settings). Hovering it opens a card with every agent on
// this PC at once: its limits, and what upstream's widget knew besides (Claude Code's open sessions and tokens, the resets on the Codex
// account). scripts/agent-limits.py asks the agents' accounts and borrows upstream's ai-usage.py for the rest. Built on the M3E foundation
// (src/m3e/m3e.h, docs/design.md). Part of main.cpp: included at the end.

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
    std::map<std::string, std::string> extras;  // claude: sessions, tokens; codex: resets, resetExpiries
};

std::mutex g_agentsMx;
std::string g_agentsText;                // the script's last answer (under g_agentsMx)
std::atomic<uint64_t> g_agentsVersion{0};
std::atomic<bool> g_agentsWanted{false}, g_agentsForce{false}, g_agentsStarted{false}, g_agentsResets{false};
ServiceWake& g_agentsWake = *new ServiceWake;

void agentsLoop(std::string script) {
    using Clock = std::chrono::steady_clock;
    auto next = Clock::time_point{};
    for (;;) {
        const auto seen = g_agentsWake.snapshot();
        const bool force = g_agentsForce.exchange(false);
        if (g_agentsWanted.load() && (force || Clock::now() >= next)) {
            std::string out;
            const std::string args = std::string(" --tsv") + (force ? " --force" : "") + (g_agentsResets.load() ? " --reset-credits" : "");
            if (FILE* p = popen(("python3 '" + script + "'" + args + " 2>/dev/null").c_str(), "r")) {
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

// `resets`: also ask the Codex account for its resets (upstream's aiCodexResets: over the network, so only when switched on).
void agentsWant(bool want, bool force = false, bool resets = false) {
    if (g_agentsResets.exchange(resets) != resets && want) force = true;
    if (force) g_agentsForce = true;
    if (g_agentsWanted.exchange(want) != want || force) g_agentsWake.signal();
    if (want && !g_agentsStarted.exchange(true)) std::thread(agentsLoop, assetsDir() + "/../scripts/agent-limits.py").detach();
}

// Lines of tab-separated fields: `P id name state installed stale capturedAt plan message`, `W id kind label usedPct resetsAt`,
// `X id key value`.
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
        } else if (f.size() >= 3 && f[0] == "X") {
            for (Agent& a : out)
                if (a.id == f[1]) a.extras[f[2]] = f.size() > 3 ? f[3] : "";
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

const std::vector<std::string> kAgentIds = {"claude", "codex", "antigravity"};

const Agent* agentById(const std::string& id) {
    for (const Agent& a : g_agents.agents)
        if (a.id == id) return &a;
    return nullptr;
}

// The window the bar shows for `a`: the kind chosen in Settings, else the agent's longest one (Codex's free plan has only a monthly window).
const AgentWindow* agentWindow(const Agent& a) {
    const std::string& want = bloomGet("aiWindow");
    for (const AgentWindow& w : a.windows)
        if (w.kind == want) return &w;
    for (const char* kind : {"weekly", "other", "session"})
        for (const AgentWindow& w : a.windows)
            if (w.kind == kind) return &w;
    return nullptr;
}

// The agent of the bar: the one picked in Settings, or the first other one with a number to show.
const Agent* barAgent() {
    if (const Agent* a = agentById(bloomGet("aiMain")); a && agentWindow(*a)) return a;
    for (const std::string& id : kAgentIds)
        if (const Agent* a = agentById(id); a && agentWindow(*a)) return a;
    return nullptr;
}

// The agents of the card: every one on this PC, the bar's first.
std::vector<const Agent*> cardAgents() {
    std::vector<const Agent*> out;
    const Agent* top = barAgent();
    if (top && top->installed) out.push_back(top);
    for (const std::string& id : kAgentIds)
        if (const Agent* a = agentById(id); a && a->installed && a != top) out.push_back(a);
    return out;
}

const char* agentIcon(const std::string& id) { return id == "claude" ? "claude" : id == "codex" ? "openai" : "rocket_launch"; }
const char* agentShape(const std::string& id) { return id == "claude" ? "Clover4Leaf" : id == "codex" ? "Cookie7Sided" : id == "antigravity" ? "Gem" : "Circle"; }

// How close to the limit: the accent while there is room, tertiary from 75 %, error from 90 %.
const char* usageRole(int used) { return used >= 90 ? "error" : used >= 75 ? "tertiary" : "primary"; }

// The percentage as Settings wants it (upstream's aiCodexPercent, now for every agent): used, or left.
bool showLeft(const App& app) { return app.cfg.aiCodexPercent == "available"; }
int shownPct(const App& app, int used) { return showLeft(app) ? 100 - used : used; }
std::string pctText(const App& app, int used) { return std::to_string(shownPct(app, used)) + "%"; }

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

// When a window starts over, as Settings wants it (upstream's aiCodexResetFormat): a countdown, or the local time (with the date when it
// is not today).
std::string resetText(const App& app, long long at) {
    if (at <= std::time(nullptr)) return "";
    if (app.cfg.aiCodexResetFormat != "local") return std::string(i18n::tr("resets in")) + " " + untilText(at);
    const std::time_t t = static_cast<std::time_t>(at), now = std::time(nullptr);
    std::tm local{}, today{};
    if (!localtime_r(&t, &local) || !localtime_r(&now, &today)) return "";
    char clock[32]{}, date[32]{};
    std::strftime(clock, sizeof clock, app.cfg.clock24 ? "%H:%M" : "%l:%M %p", &local);
    std::string label = std::string(i18n::tr("resets at")) + " " + trimmed(clock);
    if (local.tm_yday != today.tm_yday || local.tm_year != today.tm_year) {
        std::strftime(date, sizeof date, "%b %e", &local);
        label += " " + std::string(i18n::tr("on")) + " " + trimmed(date);
    }
    return label;
}

std::string tokensText(long long n) {
    char buf[32];
    if (n >= 1000000) std::snprintf(buf, sizeof buf, "%.1fM", n / 1e6);
    else if (n >= 1000) std::snprintf(buf, sizeof buf, "%lldk", n / 1000);
    else std::snprintf(buf, sizeof buf, "%lld", n);
    return buf;
}

long long extraNum(const Agent& a, const char* key, long long fallback = -1) {
    const auto it = a.extras.find(key);
    return it == a.extras.end() || it->second.empty() ? fallback : std::atoll(it->second.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The bar widget, in a pill of its own: upstream's look, the agent's icon and its number. It stays selected while its card is open.

constexpr double kAiIcon = 18, kAiLead = 8, kAiGap = 6, kAiTrail = 8;
const m3e::TextStyle kAiLabel{{15, 18, 0, 500, 600}, false, true};

BarControl& aiBarButton(const App& app) {
    static BarControl absent;
    if (!bloomM3eBar(app)) return absent;
    if (app.hoverBar && hasSlot(*app.hoverBar, "aiusage")) return g_barControls[app.hoverBar]["aiusage"];
    for (const auto& bar : app.bars)
        if (hasSlot(*bar, "aiusage")) return g_barControls[bar.get()]["aiusage"];
    return absent;
}

std::string aiBarText(const App& app) {
    const Agent* a = barAgent();
    const AgentWindow* w = a ? agentWindow(*a) : nullptr;
    return w ? pctText(app, w->used) : "—";
}

double aiBarWidth(const App& app) {
    return kAiLead + kAiIcon + kAiGap + m3e::textWidth(measureLayout(), aiBarText(app), kAiLabel) + kAiTrail;
}

void aiBarPaint(cairo_t* cr, App& app, Bar& bar) {
    BarControl& c = g_barControls[&bar]["aiusage"];
    placeControl(c, bar, slotX(bar, "aiusage"), bloomBarWidth(bar, "aiusage", aiBarWidth(app)), "aiusage");
    const m3e::Rgb content = paintControl(cr, app, c);
    const Agent* a = barAgent();
    const AgentWindow* w = a ? agentWindow(*a) : nullptr;
    const int used = w ? w->used : 0;
    const m3e::Rgb ink = !w ? m3e::mix(content, role(app, pillRole(c.group)), 0.4) : used >= 75 ? m3e::mix(role(app, usageRole(used)), content, c.ia.select.value) : content;
    const double cy = c.box.y + c.box.h / 2, ix = c.box.x + kM3ePillPad + kAiLead;
    drawIcon(cr, agentIcon(a ? a->id : bloomGet("aiMain")), ix, cy - kAiIcon / 2, static_cast<int>(kAiIcon), toColor(ink), true);
    if (a && a->id == "codex" && extraNum(*a, "resets", 0) > 0) {  // (the resets on the account: upstream's badge, as a dot on the icon)
        cairo_new_sub_path(cr);
        cairo_arc(cr, ix + kAiIcon - 1, cy - kAiIcon / 2 + 2, m3e::size::badgeDot / 2, 0, 2 * M_PI);
        m3e::source(cr, role(app, "error"));
        cairo_fill(cr);
    }
    PangoLayout* layout = pango_cairo_create_layout(cr);
    cairo_save(cr);
    cairo_rectangle(cr, c.box.x, c.box.y, c.box.w - kM3ePillPad, c.box.h);
    cairo_clip(cr);
    m3e::text(cr, layout, aiBarText(app), kAiLabel, ix + kAiIcon + kAiGap, cy, ink);
    cairo_restore(cr);
    g_object_unref(layout);
}

bool aiInBar(const App& app) { return bloomM3eBar(app) && inBarLayout(app, "aiusage"); }

double bloomModuleWidth(const App& app, const std::string& module) {
    if (module == "aiusage" && bloomM3eBar(app)) return g_agents.ready && cardAgents().empty() ? 0 : aiBarWidth(app);
    return m3eModuleWidth(app, module);
}

Hit bloomHitTest(const Bar& bar, double x) {
    constexpr Hit kHitAgents = 5000;
    if (bloomM3eBar(*bar.app) && hasSlot(bar, "aiusage")) {
        const double sx = slotX(bar, "aiusage");
        if (x >= sx - kM3ePillPad && x < sx + bloomBarWidth(bar, "aiusage", aiBarWidth(*bar.app)) + kM3ePillPad) return kHitAgents;
    }
    return m3eHitTest(bar, x);
}

void bloomBarPaint(cairo_t* cr, App& app, Bar& bar) {
    m3eBarPaint(cr, app, bar);
    if (bloomM3eBar(app) && hasSlot(bar, "aiusage")) aiBarPaint(cr, app, bar);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The card: a surface-container-low card (the tiers of the QML shell: card low, blocks container, tiles high) under the widget, grown out of it on a fast spatial spring, its content fading in on an effects one.
// Every agent is a block of a segmented list: its mark, name and plan; its two main windows (5 hours and weekly) as tiles with the number
// big; its other windows (per model, per group) as rows; then what else is known (sessions and tokens, account resets).

constexpr double kCardW = 420, kCardPad = 16, kCardRadius = m3e::corner::xl, kCardShadow = 16, kCardGapFromBar = 8;
constexpr double kBlockPad = 12, kBlockShape = 40, kRowH = 24, kHeaderH = 48, kAgentTileH = 92, kAgentTileGap = 8;
constexpr double kBlockOuter = kCardRadius - kCardPad, kBlockInner = m3e::corner::xs;  // (segmented: concentric outside, tight inside)
constexpr int kMaxResetRows = 5;

struct AgentsCard {
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    bool configured = false, onCard = false, wanted = false;
    bool pinned = false;        // opened by `bloom ai open`: stays until closed the same way or by a click on the widget
    bool suppressed = false;    // closed by a click: the hover does not open it again until the pointer has left the widget
    bool up = false;            // the bar is at the bottom: the card grows upwards
    int surfW = 0, surfH = 0;
    double cardH = 0;
    m3e::Spring reveal{m3e::springs::fastSpatial}, fade{m3e::springs::fastEffects};
    BarControl refresh;         // the refresh button of the header (its box is in card coordinates)
    double hoverSince = -1, leftAt = -1, lastDraw = 0;
};
AgentsCard g_card;

// What a block holds, decided once for its height and its paint.
struct AgentBlock {
    std::vector<const AgentWindow*> tiles, rows;
    std::vector<std::pair<const char*, std::string>> extras;  // icon, text
    std::vector<long long> resets;                            // expiry of each reset on the account (shown under its line)
    std::string status;
};

AgentBlock agentBlock(const App& app, const Agent& a) {
    AgentBlock b;
    int sessions = 0, weekly = 0;
    for (const AgentWindow& w : a.windows) { sessions += w.kind == "session"; weekly += w.kind == "weekly"; }
    // Tiles for an agent with one 5 hour and one weekly window (Claude Code, Codex): the 5 hours first. Antigravity has them per group of
    // models: rows. A lone window (Codex's free plan) is a tile too.
    if (sessions <= 1 && weekly <= 1) {
        for (const char* kind : {"session", "weekly"})
            for (const AgentWindow& w : a.windows)
                if (w.kind == kind) b.tiles.push_back(&w);
        if (b.tiles.empty() && a.windows.size() == 1) b.tiles.push_back(&a.windows[0]);
    }
    for (const AgentWindow& w : a.windows)
        if (std::find(b.tiles.begin(), b.tiles.end(), &w) == b.tiles.end()) b.rows.push_back(&w);
    if (const long long n = extraNum(a, "sessions"); n >= 0) {
        std::string t = std::to_string(n) + " " + i18n::tr(n == 1 ? "session open" : "sessions open");
        if (const long long tokens = extraNum(a, "tokens"); tokens >= 0) t += " · " + tokensText(tokens) + " " + i18n::tr("tokens in the 5 hour window");
        b.extras.push_back({"programming", t});
    }
    if (const long long n = extraNum(a, "resets"); n >= 0 && app.cfg.aiCodexResets) {
        b.extras.push_back({"ticket", std::to_string(n) + " " + i18n::tr(n == 1 ? "reset available" : "resets available")});
        std::stringstream ss(a.extras.at("resetExpiries"));
        for (std::string v; std::getline(ss, v, ',') && static_cast<int>(b.resets.size()) < kMaxResetRows;)
            if (!v.empty()) b.resets.push_back(std::atoll(v.c_str()));
    }
    std::vector<std::string> parts;
    if (&a == barAgent()) parts.push_back(i18n::tr("On the bar"));
    if (a.stale) parts.push_back(std::string(i18n::tr("Last known")) + " " + agoText(a.capturedAt));
    if ((a.state != "ok" || a.stale) && !a.message.empty()) parts.push_back(a.message);
    else if (a.windows.empty() && a.message.empty()) parts.push_back(i18n::tr("No data"));
    for (size_t i = 0; i < parts.size(); i++) b.status += (i ? " · " : "") + parts[i];
    return b;
}

double blockHeight(const App& app, const Agent& a) {
    const AgentBlock b = agentBlock(app, a);
    double h = kBlockPad + kBlockShape;
    if (!b.tiles.empty()) h += kBlockPad + kAgentTileH;
    if (!b.rows.empty()) h += m3e::space::x2 + b.rows.size() * kRowH;
    if (!b.extras.empty()) h += m3e::space::x2 + (b.extras.size() + b.resets.size()) * kRowH;
    return h + kBlockPad;
}

double cardHeight(const App& app) {
    double h = kCardPad + kHeaderH + m3e::space::x2;
    const auto list = cardAgents();
    if (!g_agents.ready || list.empty()) h += 56;
    for (size_t i = 0; i < list.size(); i++) h += blockHeight(app, *list[i]) + (i ? 2 : 0);
    return h + kCardPad;
}

void agentsCardBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kAgentsCardBuffer = {agentsCardBufferRelease};

// A main window: its name, the number big (used or left), the progress, and when it starts over.
void paintAgentTile(cairo_t* cr, PangoLayout* L, const App& app, const AgentWindow& w, const m3e::Box& t) {
    m3e::fill(cr, t, m3e::corner::s, role(app, "surface_container_high"));
    const double x = t.x + kBlockPad, iw = t.w - 2 * kBlockPad;
    const std::string label = w.kind == "session" ? i18n::tr("5 hours") : w.kind == "weekly" ? i18n::tr("Weekly") : w.label;
    m3e::text(cr, L, label, {m3e::type::labelMedium}, x, t.y + 18, role(app, "on_surface_variant"));
    const m3e::TextStyle big{m3e::type::headlineSmall, true, true};
    const std::string pct = pctText(app, w.used);
    const double pw = m3e::text(cr, L, pct, big, x, t.y + 44, role(app, w.used >= 75 ? usageRole(w.used) : "on_surface"));
    m3e::text(cr, L, i18n::tr(showLeft(app) ? "left" : "used"), {m3e::type::bodySmall}, x + pw + m3e::space::x1, t.y + 47, role(app, "on_surface_variant"));
    m3e::linearProgress(cr, {x, t.y + 62, iw, 4}, shownPct(app, w.used) / 100.0, role(app, usageRole(w.used)), role(app, "secondary_container"));
    const std::string reset = resetText(app, w.resetsAt);
    if (!reset.empty()) {
        cairo_save(cr);
        cairo_rectangle(cr, x, t.y, iw, t.h);
        cairo_clip(cr);
        m3e::text(cr, L, reset, {m3e::type::bodySmall}, x, t.y + 78, role(app, "on_surface_variant"));
        cairo_restore(cr);
    }
}

void paintAgentBlock(cairo_t* cr, PangoLayout* L, const App& app, const Agent& a, const m3e::Box& b, bool first, bool last) {
    const double top = first ? kBlockOuter : kBlockInner, bottom = last ? kBlockOuter : kBlockInner;
    m3e::path(cr, b, top, top, bottom, bottom);
    m3e::source(cr, role(app, "surface_container"));
    cairo_fill(cr);
    const AgentBlock k = agentBlock(app, a);
    const bool ok = !a.windows.empty();
    int worst = 0;
    for (const AgentWindow& w : a.windows) worst = std::max(worst, w.used);
    // The agent's mark: its icon cut into its own library shape, then its name, plan and state.
    const double sx = b.x + kBlockPad, sy = b.y + kBlockPad;
    shapePath(cr, agentShape(a.id), sx, sy, kBlockShape);
    m3e::source(cr, role(app, ok ? "primary_container" : "surface_container_high"));
    cairo_fill(cr);
    drawIcon(cr, agentIcon(a.id), sx + (kBlockShape - 24) / 2, sy + (kBlockShape - 24) / 2, 24,
             toColor(role(app, ok ? (worst >= 75 ? usageRole(worst) : "on_primary_container") : "on_surface_variant")), true);
    const double tx = sx + kBlockShape + kBlockPad, tw = b.x + b.w - kBlockPad - tx;
    const double nameY = k.status.empty() ? sy + kBlockShape / 2 : sy + 11;
    const double nameW = m3e::text(cr, L, a.name, {m3e::type::titleSmall, true}, tx, nameY, role(app, "on_surface"));
    if (!a.plan.empty()) {
        std::string plan = a.plan;
        plan[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(plan[0])));
        m3e::text(cr, L, plan, {m3e::type::labelMedium}, tx + nameW + m3e::space::x2, nameY, role(app, "on_surface_variant"));
    }
    if (!k.status.empty()) {
        cairo_save(cr);
        cairo_rectangle(cr, tx, sy, tw, kBlockShape);
        cairo_clip(cr);
        m3e::text(cr, L, k.status, {m3e::type::bodySmall}, tx, sy + 30, role(app, a.state == "error" && !a.stale ? "error" : "on_surface_variant"));
        cairo_restore(cr);
    }
    double y = sy + kBlockShape;
    const double iw = b.w - 2 * kBlockPad;
    if (!k.tiles.empty()) {
        y += kBlockPad;
        const double n = static_cast<double>(k.tiles.size()), w = (iw - (n - 1) * kAgentTileGap) / n;
        for (size_t i = 0; i < k.tiles.size(); i++) paintAgentTile(cr, L, app, *k.tiles[i], {sx + i * (w + kAgentTileGap), y, w, kAgentTileH});
        y += kAgentTileH;
    }
    if (!k.rows.empty()) {
        y += m3e::space::x2;
        constexpr double labelW = 128, pctW = 40, resetW = 58;
        for (const AgentWindow* w : k.rows) {
            const double cy = y + kRowH / 2;
            cairo_save(cr);
            cairo_rectangle(cr, sx, y, labelW - 8, kRowH);
            cairo_clip(cr);
            m3e::text(cr, L, w->label, {m3e::type::bodySmall}, sx, cy, role(app, "on_surface"));
            cairo_restore(cr);
            const double px = sx + labelW, pw = iw - labelW - pctW - resetW - 8;
            m3e::linearProgress(cr, {px, cy - 2, pw, 4}, shownPct(app, w->used) / 100.0, role(app, usageRole(w->used)), role(app, "secondary_container"));
            const std::string pct = pctText(app, w->used);
            const m3e::TextStyle pctStyle{m3e::type::labelMedium, true, true};
            m3e::text(cr, L, pct, pctStyle, px + pw + pctW - m3e::textWidth(L, pct, pctStyle), cy, role(app, w->used >= 75 ? usageRole(w->used) : "on_surface"));
            if (w->resetsAt > 0) m3e::text(cr, L, untilText(w->resetsAt), {m3e::type::labelSmall, false, true}, px + pw + pctW + 8, cy, role(app, "on_surface_variant"));
            y += kRowH;
        }
    }
    if (!k.extras.empty()) {
        y += m3e::space::x2;
        for (const auto& [icon, text] : k.extras) {
            const double cy = y + kRowH / 2;
            drawIcon(cr, icon, sx, cy - 9, 18, toColor(role(app, "on_surface_variant")), false);
            m3e::text(cr, L, text, {m3e::type::bodySmall}, sx + 18 + m3e::space::x2, cy, role(app, "on_surface"));
            y += kRowH;
            if (std::string(icon) == "ticket")
                for (size_t i = 0; i < k.resets.size(); i++, y += kRowH) {
                    const double ry = y + kRowH / 2, rx = sx + 18 + m3e::space::x2;
                    m3e::text(cr, L, std::string(i18n::tr("Reset")) + " " + std::to_string(i + 1), {m3e::type::bodySmall}, rx, ry, role(app, "on_surface_variant"));
                    m3e::text(cr, L, clkCodexExpiry(app, k.resets[i]), {m3e::type::labelMedium, false, true}, rx + 72, ry, role(app, "on_surface"));
                }
        }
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
        m3e::fill(cr, card, kCardRadius, role(app, "surface_container_low"), 0.98 * fade + 0.02);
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
        m3e::text(cr, L, i18n::tr("AI usage"), {m3e::type::titleLarge, true}, kCardPad, hy - 8, role(app, "on_surface"));
        if (tw) m3e::text(cr, L, top->name + " · " + tw->label, {m3e::type::bodySmall}, kCardPad, hy + 14, role(app, "on_surface_variant"));
        C.refresh.box = {kCardW - kCardPad - kM3eControl, hy - kM3eControl / 2, kM3eControl, kM3eControl};
        const m3e::Rgb onVar = role(app, "on_surface_variant");
        m3e::fill(cr, C.refresh.box, C.refresh.ia.corner(kM3eControl), onVar, C.refresh.ia.layer());
        drawIcon(cr, "refresh", C.refresh.box.x + 6, C.refresh.box.y + 6, 20, toColor(onVar));
        if (tw) {
            const std::string pct = pctText(app, tw->used);
            const m3e::TextStyle big{m3e::type::headlineSmall, true, true};
            const double pw = m3e::textWidth(L, pct, big);
            m3e::text(cr, L, pct, big, C.refresh.box.x - m3e::space::x2 - pw, hy, role(app, usageRole(tw->used)));
        }
        double y = kCardPad + kHeaderH + m3e::space::x2;
        const auto list = cardAgents();
        if (!g_agents.ready || list.empty()) {
            m3e::fill(cr, {kCardPad, y, kCardW - 2 * kCardPad, 56}, kBlockOuter, role(app, "surface_container"));
            m3e::text(cr, L, g_agents.ready ? i18n::tr("No agents on this PC") : i18n::tr("Loading…"), {m3e::type::bodyMedium}, kCardPad + kBlockPad, y + 28, role(app, "on_surface_variant"));
        }
        for (size_t i = 0; i < list.size(); i++) {
            const double h = blockHeight(app, *list[i]);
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
    Bar* bar = const_cast<Bar*>(aiBarButton(app).bar);
    if (C.surface || !app.compositor || !app.layerShell || !bar) return;
    const BarPopupAnchor anchor = barPopupAnchor(app, bar, "widget", [](const Bar& b, bool) { return slotX(b, "aiusage") + aiBarWidth(*b.app) / 2; });
    C.up = barAtEnd(app);
    C.cardH = cardHeight(app);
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

void bloomPointerEnter(App&, wl_surface* surface) {
    sbPointerEnter(surface);  // (bloom_sidebar.inc)
    ws::pointerEnter(surface);  // (bloom_workshop.inc)
    g_card.onCard = g_card.surface && surface == g_card.surface;
}
void bloomPointerLeave(App& app, wl_surface* surface) {
    wlPointerLeave(app, surface);  // (bloom_wall.inc: an interactive scene hears the pointer leave)
    if (sbPointerLeave(app, surface)) return;
    if (ws::pointerLeave(app, surface)) return;
    if (g_card.surface && surface == g_card.surface) {
        g_card.onCard = false;
        g_card.refresh.ia.update(false, false);
        drawAgentsCard(app);
    }
}

bool bloomPointerMotion(App& app, double x, double y) {
    if (sbPointerMotion(app, x, y)) return true;
    if (ws::pointerMotion(app, x, y)) return true;
    wlPointerMotion(app, x, y);
    if (!g_card.onCard) return false;
    app.pointerX = x;
    app.pointerY = y;
    const double cx = x - kCardShadow, cy = y - kCardShadow - (g_card.up ? g_card.cardH * (1 - g_card.reveal.value) : 0);
    g_card.refresh.ia.update(g_card.refresh.box.contains(cx, cy), g_card.refresh.pressed);
    return true;
}

bool bloomPointerButton(App& app, uint32_t button, bool pressed) {
    constexpr uint32_t kLeft = 0x110, kMiddle = 0x112;
    if (sbPointerButton(app, button, pressed)) return true;
    if (ws::pointerButton(app, button, pressed)) return true;
    wlPointerButton(app, button, pressed);
    if (g_card.onCard) {
        BarControl& r = g_card.refresh;
        if (button == kLeft) {
            const bool over = r.ia.hover.target > 0.5;
            if (pressed && over) r.pressed = true;
            if (!pressed && r.pressed && over) agentsWant(true, true, app.cfg.aiCodexResets);
            if (!pressed) r.pressed = false;
            r.ia.update(over, r.pressed);
        }
        return true;
    }
    BarControl& b = aiBarButton(app);
    if (!b.hovered(app)) return false;
    if (button == kMiddle) {
        if (pressed) agentsWant(true, true, app.cfg.aiCodexResets);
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
    auto frameDelta = [&] {
        if (clock.last < 0) clock.last = t - std::chrono::duration<double>(bloomFramePeriod()).count();
        return clock.tick(t);
    };
    auto soon = [&](int ms) { timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms); };
    m3e::idle(bloomRenderer());  // (src/m3e/target.h: the GPU device stays ready while the GPU renderer is chosen)
    bloomMathTick(app, now, timeoutMs);  // (bloom_math.inc: Rechenkern's clock answers and rates)
    bloomCaptureTick(app, now, timeoutMs);  // (bloom_capture.inc: the snip overlay's guide)
    sbTick(app, now, timeoutMs);  // (bloom_sidebar.inc)
    wlTick(app, t, timeoutMs);  // (bloom_wall.inc)
    ws::tick(app, t, timeoutMs);  // (bloom_workshop.inc)
    bloomLayerFadeTick(app);  // (bloom_layer_fade.inc)

    const bool inLayout = aiInBar(app);
    agentsWant(inLayout || g_card.surface, false, app.cfg.aiCodexResets);
    if (const uint64_t v = g_agentsVersion.load(); v != g_agents.version) {
        std::string text;
        { std::lock_guard<std::mutex> lk(g_agentsMx); text = g_agentsText; }
        g_agents.agents = agentsParse(text);
        g_agents.ready = true;
        g_agents.version = v;
        drawAll(app);  // (the widget's width may have changed)
        if (g_card.surface && std::abs(cardHeight(app) - g_card.cardH) > 0.5) { destroyAgentsCard(app); if (g_card.wanted) openAgentsCard(app); }
        else drawAgentsCard(app);
    }
    if (!inLayout) {
        if (g_card.surface) destroyAgentsCard(app);
        g_card.wanted = g_card.pinned = false;
        if (m3eControlsStep(app, frameDelta(), app.inputButtons.count(0x110) > 0)) soon(16);
        else clock.rest();
        return;
    }

    // Hover intent: the card opens after the pointer has rested on the widget for 150 ms and closes 300 ms after it has left both.
    BarControl& b = aiBarButton(app);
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
    const double dt = frameDelta();
    bool moving = m3eControlsStep(app, dt, app.inputButtons.count(0x110) > 0, C.wanted);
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

// `bloom 'ai open|close|toggle|refresh'`
bool bloomIpc(App& app, const std::string& cmd, std::string& reply) {
    if (sbIpc(app, cmd, reply)) return true;
    if (wsIpc(app, cmd, reply)) return true;
    if (cmd.rfind("ai", 0) != 0 || (cmd.size() > 2 && cmd[2] != ' ')) return false;
    const std::string a = cmd.size() > 3 ? cmd.substr(3) : "toggle";
    if (a == "refresh") agentsWant(true, true, app.cfg.aiCodexResets);
    else if (a == "open" || (a == "toggle" && !g_card.wanted)) {
        if (!aiBarButton(app).bar) { reply = "add the AI usage widget to the Expressive bar first"; return true; }
        g_card.pinned = true;
        openAgentsCard(app);
    } else if (a == "close" || a == "toggle") closeAgentsCard();
    else { reply = "usage: ai [open|close|toggle|refresh]"; return true; }
    reply = "ok";
    return true;
}
