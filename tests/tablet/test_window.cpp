#define main standalone_application_main
#ifdef TABLET_TEST_SETTINGS
#include "../../src/settings.cpp"
#else
#include "../../src/tools.cpp"
#endif
#undef main

namespace {
int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
#ifndef TABLET_TEST_SETTINGS
struct TestPage : ToolPage {
    int presses = 0, releases = 0;
    const char* name() const override { return "test"; }
    const char* icon() const override { return ""; }
    void draw(cairo_t*, Rect) override {}
    bool click(double, double, bool down) override { down ? ++presses : ++releases; return true; }
};
#endif
}
int main() {
#ifndef TABLET_TEST_SETTINGS
    TestPage page;
    g.pages.push_back(&page);
    g.switchT = 1;
#endif
    setupTablet();
    auto& w = g.tablet;
    w.init(); CHECK(!w.tabletSeat); // absent optional manager/seat
    g.surface = reinterpret_cast<wl_surface*>(uintptr_t(1));
    auto tool = std::make_unique<TabletWindow::Tool>();
    auto& t = *tool; t.owner = &w; w.tools.push_back(std::move(tool));
#ifdef TABLET_TEST_SETTINGS
    g.animT = 1;
    const double x = -100, y = -100; // no actionable hit, never writes settings
#else
    const auto rect = contentRect();
    const double x = rect.x + 10, y = rect.y + 10;
#endif
    t.packet.surface = g.surface; t.packet.located = true;
    t.packet.x = x; t.packet.y = y;
    t.tip(true); t.tip(true); t.tip(false); t.tip(false);
    w.frame(t);
    CHECK(g.px == x && g.py == y && w.held.empty() && w.activeTool == &t);
#ifndef TABLET_TEST_SETTINGS
    CHECK(page.presses == 1 && page.releases == 1);
#endif
    t.tip(true); w.frame(t);
    t.tip(true); w.frame(t);
    onPEnter(nullptr, nullptr, 42, g.surface, wl_fixed_from_int(4), wl_fixed_from_int(5));
    onPButton(nullptr, nullptr, 42, 0, 0x110, 1);
    CHECK(w.activeTool == &t && w.held.size() == 1);
    onPLeave(nullptr, nullptr, 42, g.surface);
    CHECK(w.activeTool == &t);
#ifdef TABLET_TEST_SETTINGS
    g.drag.on = g_mapDrag.on = g.selDrag = true; g.dragHit = 0;
#else
    g.tabDragFrom = 1; g.tabMenuClick = true;
    const int before = page.releases;
#endif
    t.tip(false); t.leave(); w.frame(t);
    CHECK(!w.active && !w.activeTool && w.held.empty());
#ifdef TABLET_TEST_SETTINGS
    CHECK(!g.drag.on && !g_mapDrag.on && !g.selDrag && g.dragHit == -1);
#else
    CHECK(page.releases == before && g.tabDragFrom == -1 && !g.tabMenuClick);
#endif
    onPEnter(nullptr, nullptr, 43, g.surface, wl_fixed_from_double(x), wl_fixed_from_double(y));
    CHECK(w.active && !w.activeTool && g.px == x);
    onPButton(nullptr, nullptr, 43, 0, 0x110, 1);
    onPButton(nullptr, nullptr, 43, 0, 0x110, 1);
    onPButton(nullptr, nullptr, 43, 0, 0x110, 0);
    onPButton(nullptr, nullptr, 43, 0, 0x110, 0);
    CHECK(w.held.empty());
    t.packet.surface = g.surface; t.packet.located = t.packet.motionPending = true;
    t.packet.x = x; t.packet.y = y; w.frame(t);
    CHECK(w.activeTool == &t);
    onPMotion(nullptr, nullptr, 0, wl_fixed_from_double(x), wl_fixed_from_double(y));
    CHECK(!w.activeTool && w.active); // genuine mouse motion works during pen hover
    w.frame(t);
    CHECK(!w.activeTool); // an empty tablet frame cannot steal focus back
    onPButton(nullptr, nullptr, 43, 0, 0x110, 1);
    t.tip(true); w.frame(t);
    CHECK(!w.activeTool && w.held.count(0x110)); // accepted mouse drag stays pinned
    onPButton(nullptr, nullptr, 43, 0, 0x110, 0);
    t.tip(false); w.frame(t);
    CHECK(w.held.empty()); // dropped pen press has no paired release
    t.packet.surface = g.surface; t.packet.located = true; t.tip(true);
    w.invalidateSurface(); w.frame(t);
    CHECK(!w.active && w.held.empty());
    t.tip(false); w.frame(t); // raw held contact ends even with no UI route
    {
        int presses = 0, releaseCount = 0;
        const auto action = w.button;
        w.button = [&](uint32_t code, bool down) {
            down ? ++presses : ++releaseCount;
            action(code, down); // retain the actual standalone action adapter
        };
        auto at = [&](uint32_t time) { TabletWindow::toolListener.frame(&t, nullptr, time); };
        auto enter = [&] {
            TabletWindow::toolListener.proximity_in(&t, nullptr, 1, nullptr, g.surface);
            TabletWindow::toolListener.motion(&t, nullptr, wl_fixed_from_double(x), wl_fixed_from_double(y));
        };
        enter(); t.tip(true); at(100);
        t.tip(false); t.leave(); at(101);
        enter(); t.tip(true); t.tip(false); at(101);
        CHECK(presses == 1 && releaseCount == 0);
        t.tip(true); t.tip(false); at(102);
        CHECK(presses == 2 && releaseCount == 1);
        t.tip(true); at(200);
        t.tip(false); t.leave(); at(201);
        enter(); t.tip(true); at(201);
        CHECK(presses == 3);
        t.tip(false); at(202);
        t.leave(); at(203);
        enter(); at(204);
        t.tip(true); t.tip(false); at(205);
        t.tip(true); t.tip(false); t.tip(true); t.tip(false); at(205);
        CHECK(presses == 6 && releaseCount == 4);
        t.tip(true); w.invalidateSurface(); at(206);
        t.tip(false); t.leave(); at(207);
        enter(); t.tip(true); t.tip(false); at(207);
        CHECK(presses == 6 && w.held.empty());
        t.leave(); at(208);
        enter(); t.tip(true); t.tip(false); at(209);
        CHECK(presses == 7); // different timestamp never gets debounced
        w.button = action;
    }
#ifdef TABLET_TEST_SETTINGS
    // A real native tip action reaches the existing close-button handler.
    const Rect close = closeRect();
    t.packet.surface = g.surface; t.packet.located = t.packet.motionPending = true;
    t.packet.x = close.x + 5; t.packet.y = close.y + 5; t.tip(true);
    w.frame(t);
    CHECK(!g.running);
#else
    // Filtered-out pages stay owned; their drags must not resume when re-shown.
    auto hidden = std::make_unique<ConverterPage>();
    auto* converter = hidden.get(); converter->dragging = true;
    g.ownedPages.push_back(std::move(hidden));
    cancelToolInput();
    CHECK(!converter->dragging);
    g.ownedPages.clear();
#endif
    g.surface = nullptr;
    w.shutdown();
#ifndef TABLET_TEST_SETTINGS
    g.pages.clear();
#endif
    return failures ? 1 : 0;
}
