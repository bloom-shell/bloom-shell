// Focus grabs: a surface that needs the keyboard and the pointer for itself (the launcher, the screenshot selector, the window switcher,
// the app grid) holds a Hyprland focus grab (hyprland_focus_grab_v1) while it is open. Exclusive keyboard focus alone leaves a game's
// pointer lock in place: Hyprland drops a lock only when pointer focus leaves the locked surface, and a locked pointer never moves off it.
// A grab hands keyboard and pointer to the whitelisted surfaces (the grabbing one and the bars, so the bar's buttons keep working); a click
// anywhere else clears it, and the surface closes as it did on such a click. Without the protocol (sway, niri) nothing changes.
// Part of main.cpp: included at the end, inside its anonymous namespace.

#ifdef BLOOM_HAVE_FOCUS_GRAB

hyprland_focus_grab_manager_v1* g_focusGrabMgr = nullptr;

struct FocusGrab {
    App* app = nullptr;
    wl_surface* surface = nullptr;
    std::vector<wl_surface*> extra;
    std::function<void(App&)> cleared;
    wl_callback* mapped = nullptr;      // waits for the surface's first frame: a grab on a surface not mapped yet would not take focus
    hyprland_focus_grab_v1* grab = nullptr;
};
std::vector<std::unique_ptr<FocusGrab>> g_focusGrabs;

void focusGrabDrop(FocusGrab* g) {
    if (g->mapped) wl_callback_destroy(g->mapped);
    if (g->grab) hyprland_focus_grab_v1_destroy(g->grab);
    g_focusGrabs.erase(std::remove_if(g_focusGrabs.begin(), g_focusGrabs.end(), [g](const auto& p) { return p.get() == g; }), g_focusGrabs.end());
}

void onFocusGrabCleared(void* data, hyprland_focus_grab_v1*) {
    auto* g = static_cast<FocusGrab*>(data);
    App& app = *g->app;
    const auto cleared = g->cleared;
    focusGrabDrop(g);
    if (cleared) cleared(app);
}
const hyprland_focus_grab_v1_listener kFocusGrabListener = {onFocusGrabCleared};

void onFocusGrabMapped(void* data, wl_callback* cb, uint32_t) {
    auto* g = static_cast<FocusGrab*>(data);
    wl_callback_destroy(cb);
    g->mapped = nullptr;
    g->grab = hyprland_focus_grab_manager_v1_create_grab(g_focusGrabMgr);
    hyprland_focus_grab_v1_add_listener(g->grab, &kFocusGrabListener, g);
    hyprland_focus_grab_v1_add_surface(g->grab, g->surface);
    for (wl_surface* s : g->extra) hyprland_focus_grab_v1_add_surface(g->grab, s);
    for (const auto& bar : g->app->bars)
        if (bar->surface) hyprland_focus_grab_v1_add_surface(g->grab, bar->surface);
    hyprland_focus_grab_v1_commit(g->grab);
    // A standalone launcher's exclusive focus breaks pointer locks on map, but is redundant once grabbed:
    // Hyprland otherwise keeps the old focused window across workspace changes and restores it on close.
    if (g->surface == g->app->launcher.surface && g->app->launcher.layer && !g->app->ov.surface) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(g->app->launcher.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
        wl_surface_commit(g->surface);
    }
}
const wl_callback_listener kFocusGrabMapped = {onFocusGrabMapped};

void bloomRegistryGlobal(App&, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
    m3e::registryGlobal(registry, name, interface, version);
    if (std::strcmp(interface, hyprland_focus_grab_manager_v1_interface.name) == 0)
        g_focusGrabMgr = static_cast<hyprland_focus_grab_manager_v1*>(wl_registry_bind(registry, name, &hyprland_focus_grab_manager_v1_interface, 1));
}

bool bloomFocusGrabs() { return g_focusGrabMgr != nullptr; }

void bloomFocusRelease(wl_surface* surface) {
    for (const auto& g : g_focusGrabs)
        if (g->surface == surface) { focusGrabDrop(g.get()); return; }
}

// Called right after the surface's first (empty) commit: the grab starts once its first frame is on screen.
void bloomFocusGrab(App& app, wl_surface* surface, std::function<void(App&)> cleared, std::vector<wl_surface*> extra) {
    if (!g_focusGrabMgr || !surface) return;
    bloomFocusRelease(surface);
    auto g = std::make_unique<FocusGrab>();
    g->app = &app;
    g->surface = surface;
    g->extra = std::move(extra);
    g->extra.erase(std::remove(g->extra.begin(), g->extra.end(), nullptr), g->extra.end());
    g->cleared = std::move(cleared);
    g->mapped = wl_surface_frame(surface);
    wl_callback_add_listener(g->mapped, &kFocusGrabMapped, g.get());
    g_focusGrabs.push_back(std::move(g));
}

#else

void bloomRegistryGlobal(App&, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
    m3e::registryGlobal(registry, name, interface, version);
}
bool bloomFocusGrabs() { return false; }
void bloomFocusRelease(wl_surface*) {}
void bloomFocusGrab(App&, wl_surface*, std::function<void(App&)>, std::vector<wl_surface*>) {}

#endif
