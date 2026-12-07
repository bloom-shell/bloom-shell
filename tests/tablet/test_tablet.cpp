#define main end4pc_application_main
#include "../../src/main.cpp"
#undef main

namespace {
int failures = 0;
int releases = 0;
int clicks = 0, motions = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
wl_surface* surface(uintptr_t n) { return reinterpret_cast<wl_surface*>(n); }
void proximity(TabletTool& t, wl_surface* s, int x, int y) {
    kTabletToolListener.proximity_in(&t, nullptr, 91, nullptr, s);
    kTabletToolListener.motion(&t, nullptr, wl_fixed_from_int(x), wl_fixed_from_int(y));
}
void frame(TabletTool& t) { kTabletToolListener.frame(&t, nullptr, 10); }
}
int main() {
    App a;
    tabletInit(a); // Manager and seat are optional; no Wayland requests.
    CHECK(!a.tabletSeat);
    auto tool = std::make_unique<TabletTool>();
    auto& t = *tool; t.app = &a;
    a.tabletTools.push_back(std::move(tool));
    auto* pen = surface(1); auto* mouse = surface(2);
    onPointerEnter(&a, nullptr, 42, mouse, wl_fixed_from_int(8), wl_fixed_from_int(9));
    proximity(t, pen, 30, 40);
    kTabletToolListener.down(&t, nullptr, 92);
    frame(t);
    CHECK(a.inputTool == &t);
    CHECK(a.pointerX == 30 && a.pointerY == 40);
    CHECK(a.inputButtons.count(0x110));
    onPointerLeave(&a, nullptr, 42, mouse);
    CHECK(a.inputTool == &t && a.inputSurface == pen);
    onPointerEnter(&a, nullptr, 43, mouse, wl_fixed_from_int(1), wl_fixed_from_int(2));
    onPointerButton(&a, nullptr, 43, 0, 0x111, 1); // dropped while pen is down
    CHECK(!a.inputButtons.count(0x111) && a.inputTool == &t);
    kTabletToolListener.up(&t, nullptr); frame(t);
    CHECK(a.inputButtons.empty());
    onPointerMotion(&a, nullptr, 0, wl_fixed_from_int(11), wl_fixed_from_int(12));
    CHECK(!a.inputTool && a.pointerX == 11);
    onPointerButton(&a, nullptr, 43, 0, 0x111, 0); // unpaired release
    CHECK(a.inputButtons.empty());
    onPointerButton(&a, nullptr, 43, 0, 0x110, 1);
    kTabletToolListener.down(&t, nullptr, 92); frame(t);
    CHECK(!a.inputTool && a.inputButtons.count(0x110));
    onPointerButton(&a, nullptr, 43, 0, 0x110, 0);
    kTabletToolListener.up(&t, nullptr); frame(t);
    CHECK(a.inputTool == &t && a.inputButtons.empty());
    onPointerFrame(&a, nullptr);
    CHECK(a.inputTool == &t); // empty mouse frames do not steal ownership
    onPointerAxis(&a, nullptr, 0, WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_int(1));
    onPointerFrame(&a, nullptr);
    CHECK(!a.inputTool);
    proximity(t, pen, 70, 80);
    kTabletToolListener.down(&t, nullptr, 92);
    frame(t);
    CHECK(a.inputTool == &t && a.inputButtons.count(0x110));
    a.todo.release = [](App&, DeskWidget&) { ++releases; };
    a.dock.pressIdx = 2; a.dtp.pressIdx = 3; a.osk.movePending = true;
    a.clockP.sliding = a.ov.carrying = g_gn.selDrag = true;
    a.game.rsMode = a.cap.mode = 1;
    kTabletToolListener.up(&t, nullptr); // forced release followed by out must cancel
    kTabletToolListener.proximity_out(&t, nullptr); frame(t);
    CHECK(!a.inputTool && !a.inputSurface);
    CHECK(a.dock.pressIdx == -1 && a.dtp.pressIdx == -1 && !a.osk.movePending);
    CHECK(releases == 0);
    a.todo.release = nullptr;
    CHECK(!a.clockP.sliding && !a.ov.carrying && !g_gn.selDrag && !a.game.rsMode && !a.cap.mode);
    onPointerMotion(&a, nullptr, 0, wl_fixed_from_int(13), wl_fixed_from_int(14));
    CHECK(a.inputSurface == mouse && a.pointerX == 13);
    proximity(t, pen, 100, 110);
    inputSurfaceDestroyed(a, pen);
    frame(t);
    CHECK(!t.surface && a.inputSurface == mouse); // stale pen address cannot replace live mouse focus
    proximity(t, pen, 120, 130); frame(t); // new explicit enter may reuse address
    CHECK(a.inputSurface == pen);
    inputSurfaceDestroyed(a, pen);
    CHECK(!a.inputSurface && !a.inputTool);
    proximity(t, pen, 1, 2);
    kTabletToolListener.down(&t, nullptr, 1);
    kTabletToolListener.up(&t, nullptr);
    frame(t);
    CHECK(a.inputButtons.empty() && a.pointerX == 1 && a.pointerY == 2);
    kTabletToolListener.removed(&t, nullptr);
    CHECK(a.tabletTools.empty() && !a.inputTool && a.inputButtons.empty());
    onPointerMotion(&a, nullptr, 0, wl_fixed_from_int(15), wl_fixed_from_int(16));
    CHECK(a.inputSurface == mouse && a.pointerX == 15);
    inputSurfaceDestroyed(a, mouse);
    onPointerMotion(&a, nullptr, 0, 0, 0);
    CHECK(!a.inputSurface); // invalid cached mouse route cannot resurrect
    onPointerEnter(&a, nullptr, 44, mouse, 0, 0);
    CHECK(a.inputSurface == mouse);

    // A real release callback invalidates focus synchronously during frame drain.
    auto callbackTool = std::make_unique<TabletTool>();
    auto& c = *callbackTool; c.app = &a;
    a.tabletTools.push_back(std::move(callbackTool));
    a.todo.surface = pen;
    a.todo.motion = [](App&, DeskWidget&) { return true; };
    a.todo.release = [](App& app, DeskWidget&) { ++releases; inputSurfaceDestroyed(app, app.inputSurface); };
    proximity(c, pen, 21, 22);
    kTabletToolListener.down(&c, nullptr, 1);
    kTabletToolListener.up(&c, nullptr);
    kTabletToolListener.down(&c, nullptr, 1); // must not run after invalidation
    frame(c);
    CHECK(!a.inputSurface && !a.inputTool && a.inputButtons.empty());
    CHECK(releases == 1);
    a.todo.surface = nullptr;
    a.todo.motion = nullptr;
    a.todo.release = nullptr;
    // Closing an unrelated popup still aborts the drained frame safely.
    a.todo.surface = pen;
    a.todo.motion = [](App&, DeskWidget&) { return true; };
    a.todo.release = [](App& app, DeskWidget&) { ++releases; inputSurfaceDestroyed(app, surface(99)); };
    proximity(c, pen, 23, 24);
    kTabletToolListener.down(&c, nullptr, 1);
    kTabletToolListener.up(&c, nullptr);
    kTabletToolListener.down(&c, nullptr, 1);
    frame(c);
    CHECK(releases == 2 && a.inputButtons.empty() && !a.inputTool && !a.inputSurface);
    a.todo.surface = nullptr;
    a.todo.motion = nullptr;
    a.todo.release = nullptr;
    tabletShutdown(a);
    {
        App b;
        auto* s = surface(101);
        b.todo.surface = s;
        b.todo.motion = [](App&, DeskWidget&) { ++motions; return true; };
        b.todo.click = [](App&, DeskWidget&, int) { ++clicks; };
        b.todo.release = [](App&, DeskWidget&) { ++releases; };
        b.todo.hits.push_back({1, {0, 0, 100, 100}});
        const int x = kDeskRoom + 10, y = deskTopRoom(b.todo) + 10;
        auto p = std::make_unique<TabletTool>();
        auto& penTool = *p; penTool.app = &b; b.tabletTools.push_back(std::move(p));
        const int releaseStart = releases;
        proximity(penTool, s, x, y);
        kTabletToolListener.down(&penTool, nullptr, 1);
        kTabletToolListener.down(&penTool, nullptr, 1);
        kTabletToolListener.up(&penTool, nullptr);
        kTabletToolListener.up(&penTool, nullptr);
        frame(penTool);
        CHECK(clicks == 1 && releases == releaseStart + 1 && motions == 2);
        kTabletToolListener.down(&penTool, nullptr, 1); frame(penTool);
        CHECK(clicks == 2 && motions == 3);
        kTabletToolListener.down(&penTool, nullptr, 1); frame(penTool);
        CHECK(clicks == 2);
        onPointerEnter(&b, nullptr, 1, s, wl_fixed_from_int(x), wl_fixed_from_int(y));
        onPointerButton(&b, nullptr, 1, 0, 0x110, 1);
        CHECK(clicks == 2 && b.inputTool == &penTool);
        kTabletToolListener.up(&penTool, nullptr); frame(penTool);
        onPointerMotion(&b, nullptr, 0, wl_fixed_from_int(x), wl_fixed_from_int(y));
        onPointerButton(&b, nullptr, 1, 0, 0x110, 1);
        onPointerButton(&b, nullptr, 1, 0, 0x110, 1);
        onPointerButton(&b, nullptr, 1, 0, 0x110, 0);
        onPointerButton(&b, nullptr, 1, 0, 0x110, 0);
        CHECK(clicks == 3 && releases == releaseStart + 3);
        inputSurfaceDestroyed(b, s);
        b.todo.surface = nullptr;
        tabletShutdown(b);
    }
    {
        // Recorded compositor focus replay: up/out then in/down at the same
        // hardware frame timestamp is one contact, not a second UI activation.
        App b;
        auto* first = surface(201); auto* second = surface(202);
        b.todo.surface = first; b.weather.surface = second;
        for (auto* widget : std::array<DeskWidget*, 2>{&b.todo, &b.weather}) {
            widget->motion = [](App&, DeskWidget&) { return true; };
            widget->click = [](App&, DeskWidget&, int) { ++clicks; };
            widget->release = [](App&, DeskWidget&) { ++releases; };
            widget->hits.push_back({1, {0, 0, 100, 100}});
        }
        auto p = std::make_unique<TabletTool>();
        auto& t = *p; t.app = &b; b.tabletTools.push_back(std::move(p));
        const int x = kDeskRoom + 10, y = deskTopRoom(b.todo) + 10;
        auto at = [&](uint32_t time) { kTabletToolListener.frame(&t, nullptr, time); };
        auto down = [&] { kTabletToolListener.down(&t, nullptr, 1); };
        auto up = [&] { kTabletToolListener.up(&t, nullptr); };
        auto out = [&] { kTabletToolListener.proximity_out(&t, nullptr); };
        const int base = clicks;
        proximity(t, first, x, y); down(); at(100);
        up(); out(); at(101);
        proximity(t, second, x, y); down(); up(); at(101);
        CHECK(clicks == base + 1);
        down(); up(); at(102); // genuine next contact is not time-debounced
        CHECK(clicks == base + 2);

        proximity(t, first, x, y); down(); at(200);
        up(); out(); at(201);
        proximity(t, second, x, y); down(); at(201); // held focus replay
        CHECK(clicks == base + 3);
        up(); at(202);
        CHECK(b.inputButtons.empty());
        out(); at(203);
        proximity(t, first, x, y); at(204); // hover-only reentry rearms
        down(); up(); at(205);
        CHECK(clicks == base + 4);
        down(); up(); down(); up(); at(205); // valid rapid transitions survive
        CHECK(clicks == base + 6);
        proximity(t, second, x, y); down();
        inputSurfaceDestroyed(b, second);
        at(206);
        CHECK(clicks == base + 6 && b.inputButtons.empty());
        up(); out(); at(207); // raw contact survives destruction of its UI route
        proximity(t, second, x, y); down(); up(); at(207);
        CHECK(clicks == base + 6 && b.inputButtons.empty());
        down(); up(); at(208);
        CHECK(clicks == base + 7);
        out(); at(209);
        proximity(t, first, x, y); down(); up(); at(210);
        CHECK(clicks == base + 8); // different timestamp is a genuine contact
        b.todo.click = [](App& app, DeskWidget& widget, int) {
            ++clicks;
            inputSurfaceDestroyed(app, widget.surface);
        };
        proximity(t, first, x, y); down(); at(300);
        CHECK(clicks == base + 9 && !b.inputSurface && b.inputButtons.empty());
        up(); out(); at(301);
        proximity(t, second, x, y); down(); up(); at(301);
        CHECK(clicks == base + 9); // callback abort did not erase raw provenance
        inputSurfaceDestroyed(b, first);
        b.todo.surface = b.weather.surface = nullptr;
        tabletShutdown(b);
    }
    return failures ? 1 : 0;
}
