// The chips at the top of a Settings page are a table of contents, not a filter: every section of the page is shown, one under the other,
// each (but the first) under a heading, and a chip scrolls its section to the top on a spring. While the page scrolls, the chip of the
// section at the top lights up. Part of settings.cpp, included right before layoutPage().

#include "m3e/m3e.h"

Layout layoutPage(int pi);
double maxScroll(const Layout& L);

constexpr double kSecHeadH = 60;  // a heading: room above it, the name, room below

struct SecHead {
    std::string name;
    double y = 0;  // where the section starts in the page (its heading, or its first row for the first section)
    int row = 0;
};
std::map<int, std::vector<SecHead>> g_secHeads;  // per page, refreshed by every layoutPage()
std::map<int, double> g_secMaxScroll;            // per page, as last drawn (the spy runs every frame and must not lay the page out again)

double cardH();
// With every section on one page it is long: rows off the card are not drawn (nor hit), or a scroll frame costs all of them.
bool bloomRowOffscreen(const RowLayout& rl, double scroll) {
    constexpr double kSlack = 48;
    return rl.y + rl.h < scroll - kSlack || rl.y > scroll + cardH() + kSlack;
}

// Culled rows add no hits, so a hit's index changes as rows scroll in and out. The slider being dragged and the hovered control are
// held by index: point them at their own control again after a live draw, or a drag that outlives a scroll frame moves another row's
// slider. Called around drawPage() (the body and then the chips add hits).
struct HitKeep {
    bool live = false, hover = false, drag = false;
    Hit hoverHit, dragHit;
};
HitKeep bloomKeepHits(bool live) {
    HitKeep k;
    k.live = live;
    const int n = static_cast<int>(g.hits.size());
    if (g.hoverHit >= 0 && g.hoverHit < n) { k.hover = true; k.hoverHit = g.hits[g.hoverHit]; }
    if (g.dragHit >= 0 && g.dragHit < n) { k.drag = true; k.dragHit = g.hits[g.dragHit]; }
    return k;
}
void bloomRemapHits(const HitKeep& k) {
    if (!k.live) return;
    const auto find = [](const Hit& was) {
        for (size_t i = 0; i < g.hits.size(); i++) {
            const Hit& h = g.hits[i];
            if (h.row == was.row && h.opt == was.opt && h.kind == was.kind) return static_cast<int>(i);
        }
        return -1;
    };
    if (k.drag && g.dragHit >= 0) g.dragHit = find(k.dragHit);
    if (k.hover && g.hoverHit >= 0) g.hoverHit = find(k.hoverHit);
}

struct SecScroll {
    m3e::Spring scroll{m3e::SpringSpec{1.0, 420}};  // no overshoot: the page must not bounce past the section
    m3e::FrameClock clock;
    double lastSet = -1;  // the scroll this animation set last (the user scrolling moves it away, which stops the animation)
    int lockPage = -1, lockSection = -1;  // a chip just clicked keeps its light until the user scrolls, even if its section cannot reach the top
    double lockScroll = -1;
    int spyPage = -1;
    bool moving = false;
};
SecScroll g_secScroll;

// Called by layoutPage() before each row: the room for the heading of a section that starts at this row.
double bloomSectionGap(int pi, const Row& r, double y) {
    const Page& pg = g.pages[pi];
    const int index = static_cast<int>(&r - pg.rows.data());
    auto& heads = g_secHeads[pi];
    static bool chips = false;  // (asked once per layout, at its first row: hasChips walks every row)
    if (index == 0) heads.clear(), chips = hasChips(pg);
    if (!chips || r.section.empty() || !rowAvailable(r)) return 0;
    if (!heads.empty() && heads.back().name == r.section) return 0;
    heads.push_back({r.section, y, index});
    return heads.size() == 1 ? 0 : kSecHeadH;
}

bool bloomSectionStarts(int pi, int row) {
    const auto it = g_secHeads.find(pi);
    if (it == g_secHeads.end()) return false;
    for (size_t k = 1; k < it->second.size(); k++) if (it->second[k].row == row) return true;
    return false;
}

void bloomDrawSectionHeads(Pen* cr, int pi, double scroll, const Layout& L) {
    g_secMaxScroll[pi] = maxScroll(L);
    const auto it = g_secHeads.find(pi);
    if (it == g_secHeads.end() || !hasChips(g.pages[pi])) return;
    for (size_t k = 1; k < it->second.size(); k++) {
        const SecHead& h = it->second[k];
        double tw = 0, th = 0;
        measure(h.name, 15, true, 0, tw, th);
        text(cr, h.name, kPadX, h.y - scroll + kSecHeadH - th - 14, 15, true, g.color("primary"));
    }
}

void secSelectSpy(int pi, int section) {
    if (g.secSel[pi] == section) return;
    g.secSel[pi] = section;
    // The chip fill slides to it (no cross-fade of the page: nothing is swapped, the page only scrolls).
    g.secAnim.prevTab = g.secAnim.tab;
    g.secAnim.dir = section > g.secAnim.tab ? 1 : -1;
    g.secAnim.tab = section;
    g.secAnim.last = std::chrono::steady_clock::now();
}

// Lights the chip of the section at the top of the page (called while the page header is drawn).
void bloomSectionSpy(int pi, double scroll) {
    const auto it = g_secHeads.find(pi);
    if (it == g_secHeads.end() || it->second.size() < 2) return;
    SecScroll& S = g_secScroll;
    const bool fresh = S.spyPage != pi;
    S.spyPage = pi;
    int active = 0;
    if (S.lockPage == pi && S.lockSection >= 0 && (S.moving || std::fabs(g.scroll - S.lockScroll) < 0.5)) {
        active = S.lockSection;
    } else {
        S.lockPage = S.lockSection = -1;
        const double top = scroll + pageTop(pi) + 24;
        for (size_t k = 0; k < it->second.size(); k++) if (it->second[k].y <= top) active = static_cast<int>(k);
        const double end = g_secMaxScroll[pi];
        if (end > 0 && scroll >= end - 1) active = static_cast<int>(it->second.size()) - 1;  // the last section may be too short to reach the top
    }
    active = std::min(active, static_cast<int>(sectionNames(g.pages[pi]).size()) - 1);
    if (fresh) { g.secSel[pi] = active; g.secAnim.snap(active); return; }
    secSelectSpy(pi, active);
}

// A chip was clicked: its section scrolls to the top.
void bloomScrollToSection(int section) {
    const int pi = g.page;
    const Layout L = layoutPage(pi);
    const auto& heads = g_secHeads[pi];
    if (section < 0 || section >= static_cast<int>(heads.size())) return;
    const double target = section == 0 ? 0 : std::clamp(heads[section].y - pageTop(pi), 0.0, maxScroll(L));
    SecScroll& S = g_secScroll;
    if (!S.moving) S.scroll.snap(g.scroll);
    S.scroll.to(target);
    S.lastSet = g.scroll;
    S.moving = true;
    S.lockPage = pi;
    S.lockSection = section;
    S.lockScroll = target;
    secSelectSpy(pi, section);
}

bool bloomSectionsMoving() { return g_secScroll.moving; }

// Steps the scroll toward a clicked section; true when it moved (the window redraws).
bool bloomSectionsTick() {
    SecScroll& S = g_secScroll;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!S.moving) { S.clock.rest(); return false; }
    if (std::fabs(g.scroll - S.lastSet) > 0.5) {  // the user took over (wheel, drag, another page)
        S.moving = false;
        S.lockPage = S.lockSection = -1;
        S.clock.rest();
        return false;
    }
    S.moving = S.scroll.step(S.clock.tick(now));
    g.scroll = S.scroll.value;
    S.lastSet = g.scroll;
    if (!S.moving) { S.lockScroll = g.scroll; S.clock.rest(); }
    return true;
}
