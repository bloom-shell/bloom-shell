// Layers of the desktop that Hyprland leaves invisible (Hyprland 0.57).
// A layer surface starts at alpha 0 and fades in when it maps, but not when the monitor shows a fullscreen window at that moment; leaving
// fullscreen later restores only the top layers. So a wallpaper or desktop widget that mapped under a fullscreen window (the shell started,
// or a monitor came back, while a game was fullscreen) stays invisible for good. Changing a layer's layer makes Hyprland set its alpha again
// (1 with no fullscreen window), so a stuck layer is moved to the other desktop layer and straight back.
// It costs nothing while all is well: Hyprland is asked once after one of these layers maps (and once at start), and again only while one is
// stuck, on the events that can end a fullscreen.
// Part of main.cpp: included at the end, inside its anonymous namespace.

struct LayerFadeState {
    bool pending = true;  // a layer may be stuck: ask Hyprland (at start, the layers mapped before the event socket was read)
    bool askNow = false;  // ask on the next loop pass (once for a whole batch of events)
};
LayerFadeState g_layerFade;

bool layerFadeTracked(std::string_view ns) {
    return ns == "bloom-wallpaper" || ns == "bloom-desk-viz" || ns.starts_with("bloom-widget-");
}

void layerFadeBounce(zwlr_layer_surface_v1* layer, wl_surface* surface, uint32_t home) {
    if (!layer || !surface) return;
    const uint32_t other = home == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
    zwlr_layer_surface_v1_set_layer(layer, other);
    wl_surface_commit(surface);
    zwlr_layer_surface_v1_set_layer(layer, home);
    wl_surface_commit(surface);
}

// Moves the desktop layers of one monitor away and back (a layer that is not stuck keeps its alpha of 1).
void layerFadeFix(App& app, const std::string& connector) {
    for (auto& bar : app.bars)
        if (bar->connector == connector) layerFadeBounce(bar->wpLayer, bar->wpSurface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
    const Bar* home = widgetBar(app);
    if (!home || home->connector != connector) return;
    for (DeskWidget* d : deskList(app))
        if (d->open() && !d->full) layerFadeBounce(d->layer, d->surface, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    if (app.dv.output == home->output) layerFadeBounce(app.dv.layer, app.dv.surface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
}

// One line per monitor with a stuck layer of ours: its name, and 1 while it still shows a fullscreen window.
void layerFadeCheck(App& app) {
    const std::string out = captureArgv({"bash", "-c",
        "l=$(hyprctl -j layers 2>/dev/null); m=$(hyprctl -j monitors 2>/dev/null); w=$(hyprctl -j workspaces 2>/dev/null);"
        "[ -n \"$l\" ] || l='{}'; [ -n \"$m\" ] || m='[]'; [ -n \"$w\" ] || w='[]';"
        "jq -rn --argjson l \"$l\" --argjson m \"$m\" --argjson w \"$w\" --argjson pid \"$1\" '"
        "$m[] | .name as $n | .activeWorkspace.id as $a | (.specialWorkspace.id // 0) as $s"
        " | [($l[$n].levels // {}) | ((.[\"0\"] // []) + (.[\"1\"] // []))[]"
        "    | select(.pid == $pid and .alpha == 0 and (.namespace | test(\"^bloom-(wallpaper$|desk-viz$|widget-)\")))] | length"
        " | select(. > 0)"
        " | [$n, (if any($w[]; (.id == $a or .id == $s) and .hasfullscreen) then 1 else 0 end)] | @tsv'",
        "sh", std::to_string(getpid())});
    bool waiting = false;
    std::istringstream lines(out);
    std::string line;
    while (std::getline(lines, line)) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        if (line.compare(tab + 1, 1, "1") == 0) { waiting = true; continue; }  // still under a fullscreen window: Hyprland would hide it again
        layerFadeFix(app, line.substr(0, tab));
    }
    g_layerFade.pending = waiting;
}

void bloomWmEvent(App&, const std::string& line) {
    if (wmKind() != Wm::Hyprland) return;
    constexpr std::string_view opened = "openlayer>>";
    if (line.starts_with(opened)) {
        if (layerFadeTracked(std::string_view(line).substr(opened.size()))) g_layerFade.pending = g_layerFade.askNow = true;
        return;
    }
    if (!g_layerFade.pending) return;
    for (const char* p : {"fullscreen>>", "workspace>>", "focusedmon>>", "closewindow>>", "movewindow>>", "activespecial>>"})
        if (line.starts_with(p)) { g_layerFade.askNow = true; return; }
}

void bloomLayerFadeTick(App& app) {
    if (!g_layerFade.askNow) return;
    g_layerFade.askNow = false;
    layerFadeCheck(app);
}
