#pragma once
#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <string_view>
#include <vector>
#include <wayland-client.h>
#include "tablet-v2-client-protocol.h"
#include "tablet_contact.h"

// Native, tip-only input for a single shell utility window. No drawing axes or
// tablet cursor requests: mouse cursor serials stay in the wl_pointer adapter.
class TabletWindow {
public:
    struct Tool {
        TabletContact contact;
        TabletWindow* owner;
        zwp_tablet_tool_v2* proxy = nullptr;
        struct Packet {
            wl_surface* surface = nullptr;
            double x = 0, y = 0;
            bool located = false, out = false, motionPending = false;
            struct Button { bool down; uint64_t rawId; };
            std::vector<Button> buttons;
        } packet;
        std::vector<Packet> packets;
        void resetPacket() { packet = {}; }
        void tip(bool down) { packet.buttons.push_back({down, contact.event(down ? TabletContact::Down : TabletContact::Up)}); }
        void enter(wl_surface* s) {
            contact.event(TabletContact::In);
            if (packet.surface) { packet.out = true; packets.push_back(std::move(packet)); }
            resetPacket(); packet.surface = s;
        }
        void leave() { packet.out = true; contact.event(TabletContact::Out); }
    };
    std::function<wl_surface*()> surface;
    std::function<void(double, double)> motion;
    std::function<void(uint32_t, bool)> button;
    std::function<void()> cancel;
    zwp_tablet_manager_v2* manager = nullptr;
    zwp_tablet_seat_v2* tabletSeat = nullptr;
    wl_seat* seat = nullptr;
    uint32_t managerName = 0, seatName = 0;
    std::vector<std::unique_ptr<Tool>> tools;
    std::vector<zwp_tablet_v2*> tablets;
    Tool* activeTool = nullptr;
    bool active = false, mouseInside = false;
    double mouseX = 0, mouseY = 0;
    std::set<uint32_t> held;

    bool penOwnsCursor() const { return active && activeTool; }
    void clear() {
        held.clear(); active = false; activeTool = nullptr;
        if (cancel) cancel();
    }
    bool acquire(Tool* tool, double x, double y) {
        if ((!active || activeTool != tool) && !held.empty()) return false;
        if (!active || activeTool != tool) clear();
        active = true; activeTool = tool;
        if (motion) motion(x, y);
        return true;
    }
    bool mouseMove(double x, double y) {
        mouseX = x; mouseY = y;
        return mouseInside && acquire(nullptr, x, y);
    }
    void mouseLeave() {
        mouseInside = false;
        if (active && !activeTool) clear();
    }
    void mouseLost() { mouseLeave(); mouseX = mouseY = 0; }
    void mouseButton(uint32_t code, bool down) {
        if (!down && (!active || activeTool || !held.count(code))) return;
        if (!mouseInside || !acquire(nullptr, mouseX, mouseY)) return;
        deliver(code, down);
    }
    void deliver(uint32_t code, bool down) {
        if (down) {
            if (!held.insert(code).second) return;
        } else if (!held.erase(code)) return;
        if (button) button(code, down);
    }
    void invalidateSurface() {
        clear(); mouseInside = false;
        for (auto& t : tools) { t->packet = {}; t->packets.clear(); }
    }
    void frame(Tool& t, uint32_t time = 0) {
        const auto accepted = t.contact.frame(time);
        auto packets = std::move(t.packets);
        t.packets.clear();
        packets.push_back(t.packet);
        t.packet.buttons.clear();
        t.packet.motionPending = false;
        for (auto& p : packets) {
            if (p.out) {
                if (activeTool == &t) clear();
                continue; // implicit up before out must never activate a release action
            }
            if (!surface || p.surface != surface() || !p.surface || !p.located) continue;
            if (!p.motionPending && p.buttons.empty()) continue;
            if (!acquire(&t, p.x, p.y)) continue;
            for (auto event : p.buttons) {
                if (!accepted.count(event.rawId)) continue;
                if (!active || activeTool != &t || !surface() || t.packet.surface != surface()) break;
                deliver(0x110, event.down);
            }
        }
        if (t.packet.out) t.packet = {};
    }
    void init() {
        if (!seat || !manager || tabletSeat) return;
        tabletSeat = zwp_tablet_manager_v2_get_tablet_seat(manager, seat);
        zwp_tablet_seat_v2_add_listener(tabletSeat, &seatListener, this);
    }
    bool global(wl_registry* registry, uint32_t name, const char* iface) {
        if (std::string_view(iface) != zwp_tablet_manager_v2_interface.name) return false;
        managerName = name;
        manager = static_cast<zwp_tablet_manager_v2*>(wl_registry_bind(registry, name, &zwp_tablet_manager_v2_interface, 1));
        init();
        return true;
    }
    void resetDevices() {
        if (activeTool) clear();
        for (auto& t : tools) if (t->proxy) zwp_tablet_tool_v2_destroy(t->proxy);
        tools.clear();
        for (auto* t : tablets) zwp_tablet_v2_destroy(t);
        tablets.clear();
        if (tabletSeat) zwp_tablet_seat_v2_destroy(tabletSeat);
        tabletSeat = nullptr;
    }
    void removeGlobal(uint32_t name) {
        if (name == seatName) { resetDevices(); mouseLost(); seat = nullptr; seatName = 0; }
        if (name == managerName) {
            resetDevices();
            if (manager) zwp_tablet_manager_v2_destroy(manager);
            manager = nullptr; managerName = 0;
        }
    }
    void shutdown() {
        invalidateSurface(); resetDevices();
        if (manager) zwp_tablet_manager_v2_destroy(manager);
        manager = nullptr;
    }
    // Kept alongside routing state so headless tests can use the actual callbacks.
    inline static const zwp_tablet_tool_v2_listener toolListener = {
        [](void*, zwp_tablet_tool_v2*, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*) {},
        [](void* d, zwp_tablet_tool_v2*) {
            auto* t = static_cast<Tool*>(d); auto& w = *t->owner;
            if (w.activeTool == t) w.clear();
            if (t->proxy) zwp_tablet_tool_v2_destroy(t->proxy);
            std::erase_if(w.tools, [&](const auto& p) { return p.get() == t; });
        },
        [](void* d, zwp_tablet_tool_v2*, uint32_t, zwp_tablet_v2*, wl_surface* s) {
            static_cast<Tool*>(d)->enter(s);
        },
        [](void* d, zwp_tablet_tool_v2*) { static_cast<Tool*>(d)->leave(); },
        [](void* d, zwp_tablet_tool_v2*, uint32_t) { static_cast<Tool*>(d)->tip(true); },
        [](void* d, zwp_tablet_tool_v2*) { static_cast<Tool*>(d)->tip(false); },
        [](void* d, zwp_tablet_tool_v2*, wl_fixed_t x, wl_fixed_t y) {
            auto& p = static_cast<Tool*>(d)->packet;
            p.x = wl_fixed_to_double(x); p.y = wl_fixed_to_double(y); p.located = p.motionPending = true;
        },
        [](void*, zwp_tablet_tool_v2*, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*, uint32_t) {},
        [](void*, zwp_tablet_tool_v2*, wl_fixed_t, wl_fixed_t) {},
        [](void*, zwp_tablet_tool_v2*, wl_fixed_t) {},
        [](void*, zwp_tablet_tool_v2*, wl_fixed_t) {},
        [](void*, zwp_tablet_tool_v2*, wl_fixed_t, int32_t) {},
        [](void*, zwp_tablet_tool_v2*, uint32_t, uint32_t, uint32_t) {},
        [](void* d, zwp_tablet_tool_v2*, uint32_t time) { auto& t = *static_cast<Tool*>(d); t.owner->frame(t, time); }
    };
    inline static const zwp_tablet_v2_listener tabletListener = {
        [](void*, zwp_tablet_v2*, const char*) {},
        [](void*, zwp_tablet_v2*, uint32_t, uint32_t) {},
        [](void*, zwp_tablet_v2*, const char*) {},
        [](void*, zwp_tablet_v2*) {},
        [](void* d, zwp_tablet_v2* t) {
            auto& w = *static_cast<TabletWindow*>(d);
            w.clear();
            for (auto& tool : w.tools) { tool->resetPacket(); tool->packets.clear(); tool->contact = {}; }
            std::erase(w.tablets, t); zwp_tablet_v2_destroy(t);
        }
    };
    inline static const zwp_tablet_seat_v2_listener seatListener = {
        [](void* d, zwp_tablet_seat_v2*, zwp_tablet_v2* t) {
            auto& w = *static_cast<TabletWindow*>(d); w.tablets.push_back(t);
            zwp_tablet_v2_add_listener(t, &tabletListener, d);
        },
        [](void* d, zwp_tablet_seat_v2*, zwp_tablet_tool_v2* proxy) {
            auto& w = *static_cast<TabletWindow*>(d);
            auto t = std::make_unique<Tool>(); t->owner = &w; t->proxy = proxy;
            zwp_tablet_tool_v2_add_listener(proxy, &toolListener, t.get());
            w.tools.push_back(std::move(t));
        },
        [](void*, zwp_tablet_seat_v2*, zwp_tablet_pad_v2* pad) { zwp_tablet_pad_v2_destroy(pad); }
    };
};
