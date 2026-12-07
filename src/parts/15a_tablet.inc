// Shell-only absolute input. Pressure, tilt and drawing remain application concerns.
#include "../tablet_contact.h"
struct TabletTool {
    TabletContact contact;
    App* app = nullptr;
    zwp_tablet_tool_v2* proxy = nullptr;
    wl_surface* surface = nullptr;
    wl_fixed_t x = 0, y = 0;
    bool located = false;
    struct Event { uint32_t button, state; uint64_t rawId; };
    std::vector<Event> events;
    bool out = false;
    struct Segment {
        wl_surface* surface;
        wl_fixed_t x, y;
        bool located, out;
        std::vector<Event> events;
    };
    std::vector<Segment> segments;
};
void tabletCancel(TabletTool& t) {
    if (t.app->inputTool == &t) {
        cancelInput(*t.app);
        t.app->inputTool = nullptr;
    }
    t.surface = nullptr; t.located = t.out = false; t.events.clear(); t.segments.clear();
}
void tabletFrame(void* data, zwp_tablet_tool_v2*, uint32_t time) {
    auto& t = *static_cast<TabletTool*>(data);
    auto& a = *t.app;
    // Advance raw contact history before UI callbacks can invalidate routes.
    const auto accepted = t.contact.frame(time);
    auto segments = std::move(t.segments);
    t.segments.clear();
    segments.push_back({t.surface, t.x, t.y, t.located, t.out, std::move(t.events)});
    t.events.clear();
    const auto generation = a.inputGeneration;
    auto invalidated = [&] {
        if (generation == a.inputGeneration) return false;
        // A callback may close another surface while a release is still queued.
        // Dropping that release must not leave the delivered press pinned.
        cancelInput(a, false);
        a.inputTool = nullptr;
        return true;
    };
    for (auto& segment : segments) {
    t.surface = segment.surface; t.x = segment.x; t.y = segment.y;
    t.located = segment.located; t.out = segment.out;
    // Out contains implicit releases. Never replay them as actionable clicks.
    if (t.out) { tabletCancel(t); continue; }
    if (t.surface && t.located && acquireInput(a, &t, t.surface, t.x, t.y)) {
        dispatchMotion(&a, nullptr, time, t.x, t.y);
        if (invalidated()) return;
        for (auto e : segment.events) {
            if (!accepted.count(e.rawId)) continue;
            if (e.state) {
                if (!a.inputButtons.insert(e.button).second) continue;
            } else if (!a.inputButtons.erase(e.button)) continue;
            dispatchButton(&a, nullptr, 0, time, e.button, e.state);
            if (invalidated()) return;
        }
    }
    if (t.out) tabletCancel(t);
    }
}
void tabletRemoved(void* data, zwp_tablet_tool_v2*) {
    auto& t = *static_cast<TabletTool*>(data);
    auto& a = *t.app;
    tabletCancel(t);
    if (t.proxy) zwp_tablet_tool_v2_destroy(t.proxy);
    a.tabletTools.erase(std::remove_if(a.tabletTools.begin(), a.tabletTools.end(),
        [&](const auto& p) { return p.get() == &t; }), a.tabletTools.end());
}
void inputSurfaceDestroyed(App& a, wl_surface* surface) {
    if (!surface) return;
    bloomFocusRelease(surface);
    ++a.inputGeneration;
    if (a.mouseSurface == surface) a.mouseSurface = nullptr;
    if (a.inputSurface == surface) {
        cancelInput(a, false);
        a.inputTool = nullptr;
    }
    for (auto& t : a.tabletTools) if (t->surface == surface) {
        t->surface = nullptr; t->events.clear(); t->located = t->out = false;
    }
    for (auto& t : a.tabletTools)
        t->segments.erase(std::remove_if(t->segments.begin(), t->segments.end(),
            [&](const auto& segment) { return segment.surface == surface; }), t->segments.end());
}
const zwp_tablet_tool_v2_listener kTabletToolListener = {
    [](void*, zwp_tablet_tool_v2*, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*) {},
    tabletRemoved,
    [](void* d, zwp_tablet_tool_v2*, uint32_t, zwp_tablet_v2*, wl_surface* s) {
        auto& t = *static_cast<TabletTool*>(d);
        t.contact.event(TabletContact::In);
        if (t.surface) t.segments.push_back({t.surface, t.x, t.y, t.located, true, std::move(t.events)});
        t.surface = s; t.located = t.out = false; t.events.clear();
    },
    [](void* d, zwp_tablet_tool_v2*) {
        auto& t = *static_cast<TabletTool*>(d); t.out = true; t.contact.event(TabletContact::Out);
    },
    [](void* d, zwp_tablet_tool_v2*, uint32_t) {
        auto& t = *static_cast<TabletTool*>(d);
        t.events.push_back({0x110, 1, t.contact.event(TabletContact::Down)});
    },
    [](void* d, zwp_tablet_tool_v2*) {
        auto& t = *static_cast<TabletTool*>(d);
        t.events.push_back({0x110, 0, t.contact.event(TabletContact::Up)});
    },
    [](void* d, zwp_tablet_tool_v2*, wl_fixed_t x, wl_fixed_t y) {
        auto& t = *static_cast<TabletTool*>(d); t.x = x; t.y = y; t.located = true;
    },
    [](void*, zwp_tablet_tool_v2*, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*, uint32_t) {},
    [](void*, zwp_tablet_tool_v2*, wl_fixed_t, wl_fixed_t) {},
    [](void*, zwp_tablet_tool_v2*, wl_fixed_t) {},
    [](void*, zwp_tablet_tool_v2*, wl_fixed_t) {},
    [](void*, zwp_tablet_tool_v2*, wl_fixed_t, int32_t) {},
    // Shell actions intentionally use tip only; stylus buttons remain unbound.
    [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t, uint32_t) {},
    tabletFrame
};
const zwp_tablet_v2_listener kTabletListener = {
    [](void*, zwp_tablet_v2*, const char*) {},
    [](void*, zwp_tablet_v2*, uint32_t, uint32_t) {},
    [](void*, zwp_tablet_v2*, const char*) {},
    [](void*, zwp_tablet_v2*) {},
    [](void* d, zwp_tablet_v2* p) {
        auto& a = *static_cast<App*>(d);
        for (auto& t : a.tabletTools) { tabletCancel(*t); t->contact = {}; }
        a.tablets.erase(std::remove(a.tablets.begin(), a.tablets.end(), p), a.tablets.end());
        zwp_tablet_v2_destroy(p);
    }
};
const zwp_tablet_seat_v2_listener kTabletSeatListener = {
    [](void* d, zwp_tablet_seat_v2*, zwp_tablet_v2* p) {
        auto& a = *static_cast<App*>(d); a.tablets.push_back(p);
        zwp_tablet_v2_add_listener(p, &kTabletListener, d);
    },
    [](void* d, zwp_tablet_seat_v2*, zwp_tablet_tool_v2* p) {
        auto& a = *static_cast<App*>(d);
        auto t = std::make_unique<TabletTool>(); t->app = &a; t->proxy = p;
        zwp_tablet_tool_v2_add_listener(p, &kTabletToolListener, t.get());
        a.tabletTools.push_back(std::move(t));
    },
    [](void*, zwp_tablet_seat_v2*, zwp_tablet_pad_v2* p) { zwp_tablet_pad_v2_destroy(p); }
};
void tabletInit(App& a) {
    if (!a.seat || !a.tabletManager || a.tabletSeat) return;
    a.tabletSeat = zwp_tablet_manager_v2_get_tablet_seat(a.tabletManager, a.seat);
    zwp_tablet_seat_v2_add_listener(a.tabletSeat, &kTabletSeatListener, &a);
}
void tabletShutdown(App& a) {
    for (auto& t : a.tabletTools) {
        tabletCancel(*t);
        if (t->proxy) zwp_tablet_tool_v2_destroy(t->proxy);
    }
    a.tabletTools.clear();
    for (auto* p : a.tablets) zwp_tablet_v2_destroy(p);
    a.tablets.clear();
    if (a.tabletSeat) zwp_tablet_seat_v2_destroy(a.tabletSeat);
    if (a.tabletManager) zwp_tablet_manager_v2_destroy(a.tabletManager);
    a.tabletSeat = nullptr; a.tabletManager = nullptr;
}
