// The right sidebar, as the QML shell had it: a full height panel at the right edge of the screen that gathers what the control center,
// the network, bluetooth, volume and notification menus show one by one. Settings > Interface > Sidebar switches it on (`sidebar`); it
// then takes the control center's place (the bar's avatar, hot corners, `bloom control`) and the clicks on the bar's network, volume,
// bluetooth and notification icons. Built on src/m3e/m3e.h (docs/design.md). Part of main.cpp: included at the end.

constexpr double kSbW = 440;        // the panel
constexpr double kSbRoom = 24;      // around it, for the shadow
constexpr double kSbMargin = 8;     // from the screen's edge and the bar
constexpr double kSbRadius = 28;    // m3e: extra large (the QML shell's screen rounding)
constexpr double kSbPad = 10;       // between the panel's edge and its blocks, and between blocks
constexpr double kSbBlockR = 17;    // a block's corners (the QML shell's "normal" rounding)
constexpr double kSbBannerH = 180;  // the banner block
constexpr double kSbImageH = 120;   // its picture
constexpr double kSbAvatar = 52;
constexpr double kSbButton = 40;    // m3e: S icon buttons

// The type of the panel as the QML shell draws it: the shell's font at wght 450 everywhere, 15 px by default and 12 for the small print.
// Its variable axes (Appearance.font.variableAxes.main) override the weight its Text items ask for, so a tile's name (600), the user's name
// (DemiBold) and a tile's state (100) all come out at 450 too: measured against Quickshell, not read from the QML. Hierarchy is size and
// color. Its sizes are smaller than M3's roles: a desktop is seen from closer than a phone.
constexpr m3e::TypeRole kSbText{15, 20, 0, 450, 450}, kSbSmall{12, 16, 0, 450, 450}, kSbStrong = kSbText;
constexpr m3e::TypeRole kSbTileName{13, 18, 0, 450, 450}, kSbTileState{12, 16, 0, 450, 450}, kSbEmpty{16, 20, 0, 450, 450};
constexpr m3e::TypeRole kSbNotifTitle = kSbText, kSbNotifText = kSbText, kSbNotifSmall = kSbSmall;
constexpr double kSbTileH = 56;     // a quick toggle (the QML shell's Android style: 5 columns), one or two cells wide
constexpr double kSbTileGap = 6;
constexpr double kSbTilesPad = 6;   // between the toggles' block and its tiles
constexpr double kSbTilePad = 6;    // inside a tile: the icon's box (a wide tile's icon button) is inset by it
constexpr double kSbTileOnR = 18;   // an active tile's corners (an inactive one is a pill); pressed: kSbTilePressR
constexpr double kSbTilePressR = 12;
constexpr int kSbColumns = 5;
constexpr double kSbSliderH = 30;   // the QML shell's slider: M3 Expressive's size M at three quarters
constexpr double kSbTrackR = 9, kSbHandleW = 3, kSbHandleH = 39, kSbHandleGap = 4;

// ---------------------------------------------------------------------------------------------------------------------------------------
// State

// The quick toggles: the kinds the grid can hold, in the order the editor lists the unused ones.
struct SbToggleKind {
    const char* type;
    const char* name;
};
const SbToggleKind kSbToggleKinds[] = {
    {"network", "Internet"}, {"bluetooth", "Bluetooth"}, {"audio", "Sound"}, {"mic", "Microphone"}, {"nightLight", "Night light"},
    {"darkMode", "Dark theme"}, {"idleInhibitor", "Keep awake"}, {"notifications", "Do not disturb"}, {"powerProfile", "Power mode"},
    {"screenSnip", "Screenshot"}, {"record", "Screen record"}, {"colorPicker", "Color picker"}, {"onScreenKeyboard", "Keyboard"},
};
const char* sbToggleName(const std::string& type) {
    for (const auto& k : kSbToggleKinds) if (type == k.type) return k.name;
    return "";
}

struct SbTile {
    std::string type;
    int size = 1;  // cells: 1 (the icon) or 2 (the icon, the name and the state)
};

// Everything that reacts to the pointer is one control, known by its id, its box as laid out at the last frame.
struct SbControl {
    m3e::Box box;
    m3e::Interaction ia;
    bool seen = false;
};

struct Sidebar {
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    bool configured = false, wanted = false, onPanel = false;
    int surfW = 0, surfH = 0;
    std::string connector;
    m3e::Spring slide{m3e::springs::defaultSpatial}, fade{m3e::springs::defaultEffects};
    m3e::FrameClock clock;
    double px = -1, py = -1;
    std::map<std::string, SbControl> controls;
    std::vector<std::string> order;  // the controls of the last frame in painted order (the last on top)
    std::string pressed;             // the control a press started on: its action fires on a release over it
    cairo_surface_t* banner = nullptr;  // the wallpaper, cut to the banner's picture
    std::string bannerFor;
    double lastDraw = 0, lastStatus = 0;
    int micVolume = -1;      // the default source's volume (-1: not known)
    m3e::Spring notifScroll{m3e::SpringSpec{1.0, 600}};  // the notification list's scroll (pixels), no bounce
    double notifMax = 0;     // how far it can scroll
    m3e::Box notifList;      // the list's viewport at the last frame
    std::map<std::string, m3e::Spring> sliderShown;  // each slider's value as drawn: it glides to the real one
    double lastSend = 0;     // a dragged slider sends its value at most every 90 ms (brightness: 250 ms)
    bool dirty = false;      // redraw at the next frame (pointer moves come faster than frames)
    bool grabbed = false;    // it holds a focus grab (a click elsewhere closes it)
};
Sidebar g_sb;

bool bloomSidebarOn() { return bloomGet("sidebar") == "1"; }
bool bloomSidebarShown() { return g_sb.wanted; }

// The grid's tiles, from `sidebarToggles` ("type:size,type:size...").
std::vector<SbTile> sbTiles() {
    std::vector<SbTile> out;
    std::stringstream ss(bloomGet("sidebarToggles"));
    for (std::string item; std::getline(ss, item, ',');) {
        const size_t c = item.find(':');
        SbTile t{item.substr(0, c), c == std::string::npos ? 1 : std::clamp(std::atoi(item.c_str() + c + 1), 1, 2)};
        if (*sbToggleName(t.type)) out.push_back(t);
    }
    return out;
}

// A control's interaction, laid out at `box` for this frame.
SbControl& sbControl(const std::string& id, const m3e::Box& box) {
    SbControl& c = g_sb.controls[id];
    c.box = box;
    c.seen = true;
    g_sb.order.push_back(id);
    return c;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The toggles' state and actions

struct SbToggleState {
    bool on = false, available = true;
    std::string icon, status;
    bool page = false;  // it has a page of its own (a wide tile opens it from its name, its icon still switches)
};

SbToggleState sbToggleState(const App& app, const std::string& type) {
    SbToggleState s;
    const ControlCenter& C = app.cc;
    auto onOff = [&](bool on) { return std::string(i18n::tr(on ? "On" : "Off")); };
    if (type == "network") {
        const bool wifiThere = C.wifi != "absent" && !C.wifi.empty();
        if (!wifiThere && app.netKind != "none" && app.netKind != "wifi") {
            s.on = true;
            s.icon = app.netKind == "vpn" ? "vpn_lock" : "lan";
            s.status = i18n::tr(app.netKind == "vpn" ? "VPN" : "Ethernet");
        } else {
            s.available = wifiThere;
            s.on = C.wifi == "on";
            s.icon = s.on ? "wifi" : "wifi_off";
            s.status = !s.available ? i18n::tr("Not available") : s.on ? (C.wifiName.empty() ? onOff(true) : C.wifiName) : onOff(false);
        }
        s.page = true;
    } else if (type == "bluetooth") {
        s.available = C.bt != "absent" && !C.bt.empty();
        s.on = C.bt == "on";
        s.icon = s.on ? "bluetooth" : "bluetooth_disabled";
        s.status = !s.available ? i18n::tr("Not available") : s.on ? (C.btName.empty() ? onOff(true) : C.btName) : onOff(false);
        s.page = true;
    } else if (type == "audio") {
        s.on = !app.muted;
        s.icon = app.muted ? "volume_off" : "volume_up";
        s.status = app.muted ? i18n::tr("Muted") : std::to_string(app.volume) + " %";
        s.page = true;
    } else if (type == "mic") {
        s.on = !app.micMuted;
        s.icon = app.micMuted ? "mic_off" : "mic";
        s.status = i18n::tr(app.micMuted ? "Muted" : "On");
    } else if (type == "nightLight") {
        s.available = C.night != "absent" && !C.night.empty();
        s.on = C.night == "on";
        s.icon = "bedtime";
        s.status = !s.available ? i18n::tr("Not available") : onOff(s.on);
    } else if (type == "darkMode") {
        s.on = app.cfg.colorMode == "dark";
        s.icon = s.on ? "dark_mode" : "light_mode";
        s.status = onOff(s.on);
    } else if (type == "idleInhibitor") {
        s.on = app.cfg.keepAwake != 0;
        s.icon = "coffee";
        s.status = onOff(s.on);
    } else if (type == "notifications") {
        s.on = app.cfg.doNotDisturb != 0;
        s.icon = s.on ? "notifications_off" : "notifications";
        s.status = onOff(s.on);
    } else if (type == "powerProfile") {
        s.available = !app.perfProfile.empty();
        s.on = s.available && app.perfProfile != "balanced";
        s.icon = app.perfProfile == "power-saver" ? "energy_savings_leaf" : app.perfProfile == "performance" ? "bolt" : "speed";
        s.status = !s.available ? i18n::tr("Not available") : app.perfProfile == "power-saver" ? i18n::tr("Power saver") : app.perfProfile == "performance" ? i18n::tr("Performance") : i18n::tr("Balanced");
    } else if (type == "screenSnip") {
        s.icon = "screenshot_region";
        s.status = i18n::tr("Select an area");
    } else if (type == "record") {
        s.on = app.recording;
        s.icon = "screen_record";
        s.status = i18n::tr(app.recording ? "Recording" : "Off");
    } else if (type == "colorPicker") {
        s.icon = "colorize";
        s.status = i18n::tr("Pick a color");
    } else if (type == "onScreenKeyboard") {
        s.on = app.osk.surface != nullptr;
        s.icon = "keyboard";
        s.status = onOff(s.on);
    }
    return s;
}

void bloomSidebarClose(App& app);
void sbRefreshStatus(App& app, double now) {
    g_sb.lastStatus = now;
    ccRunScript("status");  // (writes cc.txt: Wi-Fi, bluetooth and night light, read by ccReadStatus in the tick)
    app.micMuted = readMicMuted();
    {
        const std::string v = cmdFirstLine("wpctl get-volume @DEFAULT_AUDIO_SOURCE@ 2>/dev/null");  // "Volume: 0.45 [MUTED]"
        const size_t at = v.find(':');
        g_sb.micVolume = at == std::string::npos ? -1 : static_cast<int>(std::lround(std::atof(v.c_str() + at + 1) * 100));
    }
    app.perfProfile = readPerfProfile();
}

void sbToggleAct(App& app, const std::string& type) {
    if (type == "network") { if (app.cc.wifi == "on" || app.cc.wifi == "off") ccToggleRadio(app, true); }
    else if (type == "bluetooth") { if (app.cc.bt == "on" || app.cc.bt == "off") ccToggleRadio(app, false); }
    else if (type == "audio") { runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"}); app.muted = !app.muted; }
    else if (type == "mic") quickAction(app, kQaMic);
    else if (type == "nightLight") { if (app.cc.night == "on" || app.cc.night == "off") { ccRunScript("toggle", "night"); app.cc.night = app.cc.night == "on" ? "off" : "on"; } }
    else if (type == "darkMode") quickAction(app, kQaDark);
    else if (type == "idleInhibitor") { app.cfg.keepAwake = app.cfg.keepAwake ? 0 : 1; saveConfig(app); setKeepAwake(app, app.cfg.keepAwake); }
    else if (type == "notifications") setDoNotDisturb(app, !app.cfg.doNotDisturb);
    else if (type == "powerProfile") quickAction(app, kQaPerf);
    else if (type == "screenSnip") { bloomSidebarClose(app); quickAction(app, kQaScreenshot); }
    else if (type == "record") { bloomSidebarClose(app); quickAction(app, kQaRecord); }
    else if (type == "colorPicker") { bloomSidebarClose(app); quickAction(app, kQaPicker); }
    else if (type == "onScreenKeyboard") quickAction(app, kQaOsk);
    drawAll(app);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Painting

std::string sbUptime() {
    double s = 0;
    std::ifstream f("/proc/uptime");
    f >> s;
    const long m = static_cast<long>(s / 60), d = m / 1440, h = (m / 60) % 24, mm = m % 60;
    std::string t = d ? std::to_string(d) + "d " : "";
    if (d || h) t += std::to_string(h) + "h ";
    return std::string(i18n::tr("Up")) + " · " + t + std::to_string(mm) + "m";
}

std::string sbHost() {
    char h[256] = {};
    gethostname(h, sizeof h - 1);
    return h;
}

// The wallpaper of the panel's screen, decoded once at the picture's size (in buffer pixels) and cut to cover it.
cairo_surface_t* sbBannerImage(App& app, int w, int h) {
    Sidebar& S = g_sb;
    std::string path = wallpaperForOutput(app, S.connector);
    if (!path.empty() && isVideoPath(path)) path = thumbCachePath(path);
    const std::string key = path + "|" + std::to_string(w) + "x" + std::to_string(h);
    if (key == S.bannerFor) return S.banner;
    if (S.banner) cairo_surface_destroy(S.banner);
    S.banner = nullptr;
    S.bannerFor = key;
    int iw = 0, ih = 0;
    if (path.empty() || !gdk_pixbuf_get_file_info(path.c_str(), &iw, &ih) || iw <= 0 || ih <= 0) return nullptr;
    const double sc = std::max(double(w) / iw, double(h) / ih);
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(path.c_str(), std::max(w, int(iw * sc + 0.5)), std::max(h, int(ih * sc + 0.5)), FALSE, nullptr);
    if (!pb) return nullptr;
    cairo_surface_t* img = surfaceFromPixbuf(pb);
    S.banner = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = mkcr(S.banner);
    cairo_set_source_surface(cr, img, (w - gdk_pixbuf_get_width(pb)) / 2.0, (h - gdk_pixbuf_get_height(pb)) / 2.0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(img);
    g_object_unref(pb);
    return S.banner;
}

void sbIconButton(cairo_t* cr, const App& app, const std::string& id, const m3e::Box& box, const char* icon) {
    SbControl& c = sbControl(id, box);
    const m3e::Rgb on = role(app, "on_surface");
    m3e::fill(cr, box, c.ia.corner(box.h, 12), on, c.ia.layer());  // (a plain icon button: only its state layer)
    drawIcon(cr, icon, box.x + (box.w - 20) / 2, box.y + (box.h - 20) / 2, 20, toColor(on));
}

// The banner: the wallpaper, the avatar on its lower edge, who and where, how long up, and the session's buttons.
void sbPaintBanner(cairo_t* cr, PangoLayout* L, App& app, const m3e::Box& b) {
    Sidebar& S = g_sb;
    constexpr double inset = 5;
    m3e::fill(cr, b, kSbBlockR, role(app, "surface_container_low"));
    const m3e::Box pic{b.x + inset, b.y + inset, b.w - 2 * inset, kSbImageH};
    const double picR = kSbBlockR - inset;
    const double f = S.scale.factor();
    if (cairo_surface_t* img = sbBannerImage(app, static_cast<int>(std::ceil(pic.w * f)), static_cast<int>(std::ceil(pic.h * f)))) {
        cairo_save(cr);
        m3e::path(cr, pic, picR);
        cairo_clip(cr);
        cairo_translate(cr, pic.x, pic.y);
        cairo_scale(cr, 1 / f, 1 / f);
        cairo_set_source_surface(cr, img, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        m3e::fill(cr, pic, picR, role(app, "primary_container"));
    }
    // The avatar sits half over the picture, cut out of it by a ring of the block's color.
    const double ax = pic.x + 14, ay = pic.y + pic.h - kSbAvatar / 2, acx = ax + kSbAvatar / 2, acy = ay + kSbAvatar / 2;
    cairo_new_sub_path(cr);
    cairo_arc(cr, acx, acy, kSbAvatar / 2 + 4, 0, 2 * M_PI);
    m3e::source(cr, role(app, "surface_container_low"));
    cairo_fill(cr);
    if (app.avatar) {
        cairo_save(cr);
        cairo_new_sub_path(cr);
        cairo_arc(cr, acx, acy, kSbAvatar / 2, 0, 2 * M_PI);
        cairo_clip(cr);
        const double sc = kSbAvatar / cairo_image_surface_get_width(app.avatar);
        cairo_translate(cr, ax, ay);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, app.avatar, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        cairo_new_sub_path(cr);
        cairo_arc(cr, acx, acy, kSbAvatar / 2, 0, 2 * M_PI);
        m3e::source(cr, role(app, "primary_container"));
        cairo_fill(cr);
        drawIcon(cr, "user-circle", ax + (kSbAvatar - 28) / 2, ay + (kSbAvatar - 28) / 2, 28, toColor(role(app, "on_primary_container")));
    }
    // The session's buttons on the right of the row under the picture.
    const double rowY = pic.y + pic.h, rowH = b.y + b.h - rowY;
    const char* ids[] = {"btn:restart", "btn:settings", "btn:power"};
    const char* icons[] = {"restart", "settings", "power"};
    constexpr int n = 3;
    double bx = b.x + b.w - 10 - n * kSbButton - (n - 1) * m3e::space::x1;
    const double firstX = bx;
    for (int i = 0; i < n; i++) {
        sbIconButton(cr, app, ids[i], {bx, rowY + (rowH - kSbButton) / 2, kSbButton, kSbButton}, icons[i]);
        bx += kSbButton + m3e::space::x1;
    }
    // Who and how long, between the avatar and the buttons.
    const double tx = ax + kSbAvatar + 12, tw = firstX - 8 - tx, cy = rowY + rowH / 2;
    cairo_save(cr);
    cairo_rectangle(cr, tx, rowY, std::max(0.0, tw), rowH);
    cairo_clip(cr);
    m3e::text(cr, L, shownName(app) + "@" + sbHost(), {kSbStrong}, tx, cy - 9, role(app, "on_surface"));
    m3e::text(cr, L, sbUptime(), {kSbSmall}, tx, cy + 10, role(app, "on_surface"), 0.6);
    cairo_restore(cr);
}

// The tiles in rows of kSbColumns cells; a wide tile that does not fit goes to the next row.
struct SbTilePlace {
    SbTile tile;
    m3e::Box box;
};
std::vector<SbTilePlace> sbLayoutTiles(const std::vector<SbTile>& tiles, double x, double y, double w, double& height) {
    std::vector<SbTilePlace> out;
    const double cell = (w - (kSbColumns - 1) * kSbTileGap) / kSbColumns;
    int col = 0, row = 0;
    for (const SbTile& t : tiles) {
        if (col + t.size > kSbColumns) { col = 0; row++; }
        out.push_back({t, {x + col * (cell + kSbTileGap), y + row * (kSbTileH + kSbTileGap), t.size * cell + (t.size - 1) * kSbTileGap, kSbTileH}});
        col += t.size;
    }
    height = tiles.empty() ? 0 : (row + 1) * kSbTileH + row * kSbTileGap;
    return out;
}

// The type of the panel, in the QML shell's sizes (smaller than M3's roles: a desktop is seen from closer than a phone).


// One tile, as the QML shell's Android style draws them. Inactive: a pill on the panel's layer 2, the icon light. Active: primary, the
// corners squaring off, the icon dark and filled. A wide tile of a toggle with a page keeps its body and puts the state on its icon, a
// button of its own inset in it with concentric corners (the icon switches, the rest opens the page).
void sbPaintTile(cairo_t* cr, PangoLayout* L, const App& app, const SbTile& t, const m3e::Box& b) {
    const SbToggleState st = sbToggleState(app, t.type);
    const bool wide = t.size > 1, split = wide && st.page;
    SbControl& c = sbControl("tile:" + t.type, b);
    c.ia.select.to(st.on ? 1 : 0);
    const double on = std::clamp(c.ia.select.value, 0.0, 1.0);
    const double rest = b.h / 2 + (kSbTileOnR - b.h / 2) * on;
    const double corner = std::clamp(rest + (kSbTilePressR - rest) * std::clamp(c.ia.morph.value, 0.0, 1.0), 0.0, b.h / 2);
    const m3e::Rgb layer2 = role(app, "surface_container"), primary = role(app, "primary");
    const m3e::Rgb fill = split ? layer2 : m3e::mix(layer2, primary, on);
    const m3e::Rgb ink = split ? role(app, "on_surface") : m3e::mix(role(app, "on_surface"), role(app, "on_primary"), on);
    const double dim = st.available ? 1.0 : m3e::state::disabledContent;
    m3e::container(cr, b, corner, fill, 1, ink, st.available ? c.ia.layer() : 0);
    const double iconBox = b.h - 2 * kSbTilePad;
    const m3e::Box ib{wide ? b.x + kSbTilePad : b.x + (b.w - iconBox) / 2, b.y + kSbTilePad, iconBox, iconBox};
    m3e::Rgb iconInk = ink;
    if (split) {
        SbControl& ic = sbControl("icon:" + t.type, ib);
        const m3e::Rgb ifill = m3e::mix(role(app, "surface_container_high"), primary, on);
        iconInk = m3e::mix(role(app, "on_surface"), role(app, "on_primary"), on);
        m3e::container(cr, ib, std::max(0.0, corner - kSbTilePad), ifill, 1, iconInk, st.available ? ic.ia.layer() : 0);
    }
    const int is = wide ? 22 : 24;
    cairo_push_group(cr);
    drawIcon(cr, st.icon, ib.x + (ib.w - is) / 2, ib.y + (ib.h - is) / 2, is, toColor(iconInk), st.on);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, dim);
    if (!wide) return;
    const double tx = ib.x + ib.w + 8, tw = b.x + b.w - 10 - tx, cy = b.y + b.h / 2;
    cairo_save(cr);
    cairo_rectangle(cr, tx, b.y, std::max(0.0, tw), b.h);
    cairo_clip(cr);
    const std::string name = i18n::tr(sbToggleName(t.type));
    m3e::text(cr, L, name, {kSbTileName}, tx, cy - 8, ink, dim);
    m3e::text(cr, L, st.status, {kSbTileState}, tx, cy + 8, ink, dim * 0.8);
    cairo_restore(cr);
    // A fading edge where a long name or state is cut.
    if (m3e::textWidth(L, st.status, {kSbTileState}) > tw || m3e::textWidth(L, name, {kSbTileName}) > tw) {
        cairo_pattern_t* fadeEdge = cairo_pattern_create_linear(tx + tw - 16, 0, tx + tw, 0);
        cairo_pattern_add_color_stop_rgba(fadeEdge, 0, fill.r, fill.g, fill.b, 0);
        cairo_pattern_add_color_stop_rgba(fadeEdge, 1, fill.r, fill.g, fill.b, 1);
        cairo_rectangle(cr, tx + tw - 16, b.y + 4, 16, b.h - 8);
        cairo_set_source(cr, fadeEdge);
        cairo_fill(cr);
        cairo_pattern_destroy(fadeEdge);
    }
}

double sbPaintToggles(cairo_t* cr, PangoLayout* L, App& app, double x, double y, double w) {
    double h = 0;
    const auto places = sbLayoutTiles(sbTiles(), x + kSbTilesPad, y + kSbTilesPad, w - 2 * kSbTilesPad, h);
    if (places.empty()) return 0;
    const m3e::Box block{x, y, w, h + 2 * kSbTilesPad};
    m3e::fill(cr, block, kSbBlockR, role(app, "surface_container_low"));
    for (const SbTilePlace& p : places) sbPaintTile(cr, L, app, p.tile, p.box);
    return block.h;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Sliders

struct SbSlider {
    const char* id;
    const char* icon;
    double value;  // 0..1
    bool muted;
};

std::vector<SbSlider> sbSliders(const App& app) {
    std::vector<SbSlider> out;
    const auto b = app.brightVal.find(g_sb.connector);
    if (b != app.brightVal.end()) out.push_back({"slider:brightness", "brightness_medium", b->second / 100.0, false});
    out.push_back({"slider:volume", app.muted || app.volume == 0 ? "volume_off" : "volume_up", volFrac(app, app.volume), app.muted});
    if (g_sb.micVolume >= 0) out.push_back({"slider:mic", app.micMuted ? "mic_off" : "mic", std::clamp(g_sb.micVolume / 100.0, 0.0, 1.0), app.micMuted});
    return out;
}

// The QML shell's slider (M3 Expressive, size M at three quarters): the active part primary with round outer corners, a thin handle a
// little taller than the track with a gap on both sides, the rest secondary container, the icon at the end (next to the handle once the
// value nears the end). Pressed, the handle narrows. The value glides to where it is set.
void sbPaintSlider(cairo_t* cr, PangoLayout*, const App& app, const SbSlider& sl, const m3e::Box& b) {
    Sidebar& S = g_sb;
    SbControl& c = sbControl(sl.id, {b.x, b.y + (b.h - kSbHandleH) / 2, b.w, kSbHandleH});
    m3e::Spring& shown = S.sliderShown.try_emplace(sl.id, m3e::SpringSpec{1.0, 1600}, sl.value).first->second;
    if (S.pressed == sl.id) shown.snap(sl.value);
    else shown.to(sl.value);
    const double v = std::clamp(shown.value, 0.0, 1.0);
    const double handleW = kSbHandleW - (kSbHandleW - 1.5) * std::clamp(c.ia.morph.value, 0.0, 1.0);
    const double track = b.h, cy = b.y + b.h / 2;
    const double hx = b.x + kSbHandleGap + handleW / 2 + v * (b.w - 2 * kSbHandleGap - handleW);
    const m3e::Rgb active = role(app, sl.muted ? "outline" : "primary"), rest = role(app, "secondary_container");
    const double aw = hx - kSbHandleGap - handleW / 2 - b.x;
    if (aw > 1) {
        m3e::path(cr, {b.x, cy - track / 2, aw, track}, kSbTrackR, 2, 2, kSbTrackR);
        m3e::source(cr, active);
        cairo_fill(cr);
    }
    const double rx = hx + handleW / 2 + kSbHandleGap, rw = b.x + b.w - rx;
    if (rw > 1) {
        m3e::path(cr, {rx, cy - track / 2, rw, track}, 2, kSbTrackR, kSbTrackR, 2);
        m3e::source(cr, rest);
        cairo_fill(cr);
    }
    m3e::fill(cr, {hx - handleW / 2, cy - kSbHandleH / 2, handleW, kSbHandleH}, handleW / 2, active);
    const bool nearFull = v >= 0.9;
    const double ix = nearFull ? hx - handleW / 2 - kSbHandleGap - 8 - 20 : b.x + b.w - 8 - 20;
    drawIcon(cr, sl.icon, ix, cy - 10, 20, toColor(role(app, nearFull ? (sl.muted ? "surface" : "on_primary") : "on_secondary_container")), false);
}

double sbPaintSliders(cairo_t* cr, PangoLayout* L, App& app, double x, double y, double w) {
    const auto list = sbSliders(app);
    if (list.empty()) return 0;
    constexpr double padX = 12, padY = 4, rowH = 46;
    const double h = 2 * padY + list.size() * rowH;
    m3e::fill(cr, {x, y, w, h}, kSbBlockR, role(app, "surface_container_low"));
    for (size_t i = 0; i < list.size(); i++)
        sbPaintSlider(cr, L, app, list[i], {x + padX, y + padY + i * rowH + (rowH - kSbSliderH) / 2, w - 2 * padX, kSbSliderH});
    return h;
}

// A slider dragged to `x` (surface coordinates): the value goes to the system, at most every 90 ms while it moves (brightness: 250 ms,
// always on release).
void sbSliderSet(App& app, const std::string& id, double x, bool final) {
    const auto it = g_sb.controls.find(id);
    if (it == g_sb.controls.end()) return;
    const m3e::Box& b = it->second.box;
    const double f = std::clamp((x - b.x - kSbHandleGap) / (b.w - 2 * kSbHandleGap), 0.0, 1.0);
    const double now = bloomSeconds(std::chrono::steady_clock::now());
    const bool send = final || now - g_sb.lastSend > (id == "slider:brightness" ? 0.25 : 0.09);
    if (send) g_sb.lastSend = now;
    if (id == "slider:volume") {
        app.volume = std::min(volFromFrac(app, f), app.cfg.volumeMax);
        if (send) runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", (std::to_string(app.volume) + "%").c_str()});
    } else if (id == "slider:mic") {
        g_sb.micVolume = static_cast<int>(std::lround(f * 100));
        if (send) runDetached({"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SOURCE@", (std::to_string(g_sb.micVolume) + "%").c_str()});
    } else if (id == "slider:brightness") {
        if (send) changeBrightness(app, 0, static_cast<int>(std::lround(f * 100)), g_sb.connector);
        else app.brightVal[g_sb.connector] = static_cast<int>(std::lround(f * 100));
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Notifications

constexpr double kSbNotifPad = 10, kSbNotifIcon = 38, kSbNotifR = 17, kSbNotifGap = 4, kSbNotifCollapsed = 80, kSbStatusH = 40;

// A text block wrapped at `w`, cut after `lines` lines; its height.
double sbWrapped(cairo_t* cr, PangoLayout* L, const std::string& text, const m3e::TextStyle& st, double x, double y, double w, int lines, const m3e::Rgb& c, bool paint, double alpha = 1) {
    m3e::setText(L, text, st);
    pango_layout_set_width(L, static_cast<int>(std::max(1.0, w) * PANGO_SCALE));
    pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(L, -lines);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(L, &pw, &ph);
    if (paint) {
        m3e::source(cr, c, alpha);
        m3e::showLayout(cr, L, x, y);
    }
    pango_layout_set_width(L, -1);
    pango_layout_set_height(L, -1);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_attributes(L, nullptr);
    return ph;
}

std::vector<std::pair<std::string, std::string>> sbNotifActions(const Notif& n) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& a : n.actions) if (a.first != "default" && !a.second.empty()) out.push_back(a);
    return out;
}

// The notifications of one app, newest first, as the QML shell groups them.
struct SbNotifGroup {
    std::string app;
    std::vector<const Notif*> items;
};
std::vector<SbNotifGroup> sbNotifGroups(const App& app) {
    std::vector<SbNotifGroup> out;
    for (const Notif& n : app.notifs) {  // (app.notifs is newest first)
        const std::string key = notifAppLabel(n);
        auto it = std::find_if(out.begin(), out.end(), [&](const SbNotifGroup& g) { return g.app == key; });
        if (it == out.end()) out.push_back({key, {&n}});
        else it->items.push_back(&n);
    }
    return out;
}
std::set<std::string> g_sbExpanded;  // the groups opened with their expand button

// The round picture of a notification, or its app's icon filling the circle.
void sbNotifIcon(cairo_t* cr, App& app, const Notif& n, double x, double y, bool usePicture) {
    const bool urgent = n.urgency >= 2;
    const double cx = x + kSbNotifIcon / 2, cy = y + kSbNotifIcon / 2;
    cairo_save(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, kSbNotifIcon / 2, 0, 2 * M_PI);
    cairo_clip_preserve(cr);
    m3e::source(cr, role(app, urgent ? "error" : "secondary_container"));
    cairo_fill(cr);
    cairo_surface_t* pic = usePicture ? notifPicture(app, n) : nullptr;
    const bool isApp = !pic && app.cfg.notificationAppIcons && (pic = notifAppIcon(app, n));
    if (pic) {
        const double size = isApp ? kSbNotifIcon * 0.7 : kSbNotifIcon;
        const double sw = cairo_image_surface_get_width(pic), sh = cairo_image_surface_get_height(pic), sc = size / std::min(sw, sh);
        cairo_translate(cr, cx - sw * sc / 2, cy - sh * sc / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, pic, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
    } else {
        drawIcon(cr, notifSolarIcon(n), cx - 11, cy - 11, 22, toColor(role(app, urgent ? "on_error" : "on_secondary_container")), true);
    }
    cairo_restore(cr);
}

// The actions of a notification as small tonal buttons in a row; the height they take.
double sbNotifActionRow(cairo_t* cr, PangoLayout* L, App& app, const Notif& n, double x, double y, double w, bool paint) {
    const auto actions = sbNotifActions(n);
    if (actions.empty()) return 0;
    if (!paint) return 6 + 32;
    double ax = x;
    const m3e::TextStyle st{kSbSmall};
    const double width = (w - (actions.size() - 1) * 4) / actions.size();
    for (size_t i = 0; i < actions.size(); i++) {
        const m3e::Box ab{ax, y + 6, width, 32};
        SbControl& ac = sbControl("notif:" + std::to_string(n.id) + ":" + actions[i].first, ab);
        const double rl = i == 0 ? 12 : 4, rr = i + 1 == actions.size() ? 12 : 4;
        m3e::path(cr, ab, rl, rr, rr, rl);
        m3e::source(cr, role(app, "surface_container_highest"));
        cairo_fill(cr);
        m3e::fill(cr, ab, 4, role(app, "on_surface"), ac.ia.layer());
        const std::string& label = actions[i].second;
        const double tw = std::min(m3e::textWidth(L, label, st), ab.w - 16);
        cairo_save(cr);
        cairo_rectangle(cr, ab.x + 8, ab.y, ab.w - 16, ab.h);
        cairo_clip(cr);
        m3e::text(cr, L, label, st, ab.x + (ab.w - tw) / 2, ab.y + 16, role(app, "on_surface"));
        cairo_restore(cr);
        ax += width + 4;
    }
    return 6 + 32;
}

// One group's card: the icon, a top row (the title of a lone notification, else the app's name, and when) with the expand button, then
// the notifications: collapsed, the newest two on a line each (the second faded when there are more); expanded, all of them with their
// text and actions (each in a box of its own when the group has several). Returns its height (paint false: measures).
double sbNotifGroupCard(cairo_t* cr, PangoLayout* L, App& app, const SbNotifGroup& g, const m3e::Box& b, double top, double bottom, bool paint) {
    const bool expanded = g_sbExpanded.count(g.app) > 0, single = g.items.size() == 1;
    const Notif& newest = *g.items.front();
    const double cx = b.x + kSbNotifPad + kSbNotifIcon + 10, cw = b.x + b.w - kSbNotifPad - cx;
    const m3e::Rgb ink = role(app, "on_surface"), sub = role(app, "on_surface_variant");
    const std::string gid = "group:" + g.app;
    double y = b.y + kSbNotifPad;
    // The top row.
    const double rowH = 24;
    const std::string when = i18n::tr(notifAgo(newest.time).c_str());
    std::string count = single ? "" : std::to_string(g.items.size());
    const double expW = (count.empty() ? 0 : m3e::textWidth(L, count, {kSbNotifSmall, true}) + 4) + 20 + 16;
    if (paint) {
        const m3e::Box eb{b.x + b.w - kSbNotifPad - expW, y, expW, rowH};
        SbControl& ec = sbControl(gid + ":expand", eb);
        m3e::container(cr, eb, rowH / 2, role(app, "surface_container_high"), 1, ink, ec.ia.layer());
        double ex = eb.x + 8;
        if (!count.empty()) ex += m3e::text(cr, L, count, {kSbNotifSmall, true}, ex, eb.y + rowH / 2, ink) + 4;
        drawIcon(cr, expanded ? "expand_less" : "expand_more", ex, eb.y + 2, 20, toColor(ink));
        const std::string head = single ? (newest.summary.empty() ? g.app : newest.summary) : g.app;
        const m3e::TextStyle hs{single ? kSbNotifTitle : kSbNotifSmall, single};
        const double whenW = m3e::textWidth(L, when, {kSbNotifSmall});
        const double room = eb.x - 10 - cx - whenW - 5;
        const double headW = std::min(m3e::textWidth(L, head, hs), std::max(0.0, room));
        cairo_save(cr);
        cairo_rectangle(cr, cx, y, headW, rowH);
        cairo_clip(cr);
        m3e::text(cr, L, head, hs, cx, y + rowH / 2, single ? ink : sub);
        cairo_restore(cr);
        m3e::text(cr, L, when, {kSbNotifSmall}, cx + headW + 5, y + rowH / 2, sub);
        sbNotifIcon(cr, app, newest, b.x + kSbNotifPad, b.y + kSbNotifPad, single);
    }
    y += rowH;
    // The notifications.
    const size_t shown = expanded ? g.items.size() : std::min<size_t>(2, g.items.size());
    for (size_t i = 0; i < shown; i++) {
        const Notif& n = *g.items[i];
        const std::string body = stripMarkup(n.body);
        const double alpha = !expanded && i == 1 && g.items.size() > 2 ? 0.5 : 1;
        if (!expanded) {
            // One line: the text of a lone notification; else its title, then its text.
            const double lh = 20;
            if (paint) {
                cairo_save(cr);
                cairo_rectangle(cr, cx, y, cw, lh + 2);
                cairo_clip(cr);
                double tx = cx;
                if (!single) tx += m3e::text(cr, L, n.summary, {kSbNotifText, true}, tx, y + lh / 2 + 1, ink, alpha) + 6;
                sbWrapped(cr, L, single ? body : body, {kSbNotifText}, tx, y + 1, cx + cw - tx, 1, sub, true, alpha);
                cairo_restore(cr);
            }
            y += lh + 3;
            continue;
        }
        // Expanded: the whole text and the actions, in a box of its own when there are several.
        const double pad = single ? 0 : 8, iw = cw - 2 * pad;
        double h = pad;
        if (!single) h += sbWrapped(cr, L, n.summary, {kSbNotifText, true}, 0, 0, iw, 2, ink, false) + 2;
        if (!body.empty()) h += sbWrapped(cr, L, body, {kSbNotifText}, 0, 0, iw, 12, sub, false);
        h += sbNotifActionRow(cr, L, app, n, 0, 0, iw, false) + pad;
        if (paint) {
            const m3e::Box ib{cx, y + 3, cw, h};
            SbControl& c = sbControl("notif:" + std::to_string(n.id), ib);
            if (!single) m3e::container(cr, ib, 12, role(app, "surface_container_high"), 1, ink, c.ia.layer() * 0.6);
            double iy = ib.y + pad;
            if (!single) iy += sbWrapped(cr, L, n.summary, {kSbNotifText, true}, ib.x + pad, iy, iw, 2, ink, true) + 2;
            if (!body.empty()) iy += sbWrapped(cr, L, body, {kSbNotifText}, ib.x + pad, iy, iw, 12, sub, true);
            sbNotifActionRow(cr, L, app, n, ib.x + pad, iy, iw, true);
        }
        y += 3 + h + (single ? 0 : 2);
    }
    double h = y + kSbNotifPad - b.y;
    h = std::max(h, 2 * kSbNotifPad + kSbNotifIcon);
    if (!expanded) h = std::min(h, kSbNotifCollapsed);
    return h;
}

// The notifications in the QML shell's block: the groups (rounded cards 4 px apart, scrolled by the wheel) above a connected button group:
// do not disturb, how many, and clear all. Nothing to show: a calm empty state.
void sbPaintNotifications(cairo_t* cr, PangoLayout* L, App& app, const m3e::Box& b) {
    Sidebar& S = g_sb;
    m3e::fill(cr, b, kSbBlockR, role(app, "surface_container_low"));
    constexpr double pad = 6;
    const m3e::Box status{b.x + pad, b.y + b.h - pad - kSbStatusH, b.w - 2 * pad, kSbStatusH};
    const m3e::Box list{b.x + pad, b.y + pad, b.w - 2 * pad, status.y - 5 - (b.y + pad)};
    S.notifList = list;
    // The status row: three connected buttons.
    {
        const bool dnd = app.cfg.doNotDisturb != 0;
        const double side = kSbStatusH + 8;
        const m3e::Box db{status.x, status.y, side, status.h}, cb{status.x + status.w - side, status.y, side, status.h};
        const m3e::Box mb{db.x + db.w + 3, status.y, cb.x - 3 - (db.x + db.w + 3), status.h};
        const double outer = status.h / 2, inner = 6;
        SbControl& dc = sbControl("btn:dnd", db);
        dc.ia.select.to(dnd ? 1 : 0);
        const double on = std::clamp(dc.ia.select.value, 0.0, 1.0);
        const m3e::Rgb dFill = m3e::mix(role(app, "surface_container"), role(app, "primary"), on), dInk = m3e::mix(role(app, "on_surface"), role(app, "on_primary"), on);
        m3e::path(cr, db, outer, inner, inner, outer);
        m3e::source(cr, dFill);
        cairo_fill(cr);
        m3e::path(cr, db, outer, inner, inner, outer);
        m3e::source(cr, dInk, dc.ia.layer());
        cairo_fill(cr);
        drawIcon(cr, "notifications_paused", db.x + (db.w - 20) / 2, db.y + (db.h - 20) / 2, 20, toColor(dInk), dnd);
        m3e::path(cr, mb, inner, inner, inner, inner);
        m3e::source(cr, role(app, "surface_container"));
        cairo_fill(cr);
        const std::string t = std::to_string(app.notifs.size()) + " " + i18n::tr(app.notifs.size() == 1 ? "notification" : "notifications");
        const m3e::TextStyle ts{kSbNotifTitle};
        m3e::text(cr, L, t, ts, mb.x + (mb.w - m3e::textWidth(L, t, ts)) / 2, mb.y + mb.h / 2, role(app, "on_surface"));
        SbControl& cc = sbControl("btn:clear", cb);
        m3e::path(cr, cb, inner, outer, outer, inner);
        m3e::source(cr, role(app, "surface_container"));
        cairo_fill(cr);
        m3e::path(cr, cb, inner, outer, outer, inner);
        m3e::source(cr, role(app, "on_surface"), cc.ia.layer());
        cairo_fill(cr);
        drawIcon(cr, "delete_sweep", cb.x + (cb.w - 20) / 2, cb.y + (cb.h - 20) / 2, 20, toColor(role(app, "on_surface")));
    }
    if (app.notifs.empty()) {
        const double cy = list.y + list.h / 2;
        drawIcon(cr, "emoji_events", list.x + list.w / 2 - 28, cy - 44, 56, toColor(role(app, "outline")));
        const std::string t = i18n::tr("You're all caught up");
        const m3e::TextStyle ts{kSbEmpty};
        m3e::text(cr, L, t, ts, list.x + (list.w - m3e::textWidth(L, t, ts)) / 2, cy + 26, role(app, "outline"));
        S.notifMax = 0;
        return;
    }
    const auto groups = sbNotifGroups(app);
    std::vector<double> heights;
    double total = 0;
    for (const SbNotifGroup& g : groups) { heights.push_back(sbNotifGroupCard(cr, L, app, g, {list.x, 0, list.w, 0}, 0, 0, false)); total += heights.back() + kSbNotifGap; }
    total -= kSbNotifGap;
    S.notifMax = std::max(0.0, total - list.h);
    if (S.notifScroll.target > S.notifMax) S.notifScroll.to(S.notifMax);
    cairo_save(cr);
    m3e::path(cr, list, kSbNotifR);
    cairo_clip(cr);
    double y = list.y - S.notifScroll.value;
    for (size_t i = 0; i < groups.size(); i++) {
        const double h = heights[i];
        if (y + h >= list.y && y <= list.y + list.h) {
            const m3e::Box card{list.x, y, list.w, h};
            SbControl& c = sbControl("group:" + groups[i].app, {card.x, std::max(card.y, list.y), card.w, std::max(0.0, std::min(card.y + h, list.y + list.h) - std::max(card.y, list.y))});
            const bool urgent = std::any_of(groups[i].items.begin(), groups[i].items.end(), [](const Notif* n) { return n->urgency >= 2; });
            m3e::container(cr, card, kSbNotifR, role(app, urgent ? "error_container" : "surface_container"), 1, role(app, "on_surface"), c.ia.layer() * 0.6);
            cairo_save(cr);
            m3e::path(cr, card, kSbNotifR);
            cairo_clip(cr);
            sbNotifGroupCard(cr, L, app, groups[i], card, list.y, list.y + list.h, true);
            cairo_restore(cr);
        }
        y += h + kSbNotifGap;
    }
    cairo_restore(cr);
}

bool sbNotifClick(App& app, const std::string& id) {
    if (id == "btn:clear") {
        std::vector<uint32_t> ids;
        for (const auto& n : app.notifs) ids.push_back(n.id);
        for (uint32_t i : ids) deleteNotif(app, i);
        g_sb.notifScroll.snap(0);
        g_sbExpanded.clear();
        return true;
    }
    if (id == "btn:dnd") { setDoNotDisturb(app, !app.cfg.doNotDisturb); return true; }
    if (id.rfind("group:", 0) == 0) {
        const bool expand = id.size() > 7 && id.compare(id.size() - 7, 7, ":expand") == 0;
        const std::string key = id.substr(6, id.size() - 6 - (expand ? 7 : 0));
        // The expand button opens or closes the group; a click on a collapsed group's card opens it too.
        if (expand || !g_sbExpanded.count(key)) { if (!g_sbExpanded.erase(key)) g_sbExpanded.insert(key); }
        return true;
    }
    if (id.rfind("notif:", 0) != 0) return false;
    const size_t colon = id.find(':', 6);
    const uint32_t nid = static_cast<uint32_t>(std::strtoul(id.c_str() + 6, nullptr, 10));
    const std::string rest = colon == std::string::npos ? "" : id.substr(colon + 1);
    if (!rest.empty()) { notifInvoke(app, nid, rest); deleteNotif(app, nid); }
    else if (const Notif* n = findNotif(app, nid)) {
        bool had = false;
        for (const auto& a : n->actions) if (a.first == "default") had = true;
        if (had) { notifInvoke(app, nid, "default"); deleteNotif(app, nid); bloomSidebarClose(app); }
    }
    return true;
}

void sbBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kSbBuffer = {sbBufferRelease};

// Where the panel is on its surface at this frame: it slides in from the screen's edge.
m3e::Box sbPanelBox() {
    const Sidebar& S = g_sb;
    const double out = (1 - S.slide.value) * (kSbW + kSbRoom);
    return {kSbRoom + out, kSbRoom, kSbW, S.surfH - 2 * kSbRoom};
}

void drawSidebar(App& app) {
    Sidebar& S = g_sb;
    if (!S.surface || !S.configured || S.surfH <= 0) return;
    hidpi::Frame hf;
    if (!hidpi::begin(hf, S.surfW, S.surfH, S.scale.factor(), "bloom-sidebar")) return;
    cairo_t* cr = mkcr(hf.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    const double fade = std::clamp(S.fade.value, 0.0, 1.0);
    const m3e::Box P = sbPanelBox();
    // Elevation: a soft shadow, the panel floats over the desktop.
    for (int i = 8; i >= 1; i--) m3e::fill(cr, {P.x - i, P.y - i + 3, P.w + 2 * i, P.h + 2 * i}, kSbRadius + i, {0, 0, 0}, 0.022 * fade);
    m3e::fill(cr, P, kSbRadius, role(app, "background"), 0.98 * fade + 0.02);
    cairo_save(cr);
    m3e::path(cr, P, kSbRadius);
    cairo_clip(cr);
    cairo_push_group(cr);
    PangoLayout* L = pango_cairo_create_layout(cr);
    for (auto& [id, c] : S.controls) c.seen = false;
    S.order.clear();
    const double x = P.x + kSbPad, w = P.w - 2 * kSbPad;
    double y = P.y + kSbPad;
    sbPaintBanner(cr, L, app, {x, y, w, kSbBannerH});
    y += kSbBannerH + kSbPad;
    const double th = sbPaintToggles(cr, L, app, x, y, w);
    if (th > 0) y += th + kSbPad;
    const double sh = sbPaintSliders(cr, L, app, x, y, w);
    if (sh > 0) y += sh + kSbPad;
    sbPaintNotifications(cr, L, app, {x, y, w, std::max(160.0, P.y + P.h - kSbPad - y)});
    g_object_unref(L);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, std::clamp((fade - 0.3) / 0.7, 0.0, 1.0));  // (the content follows the container in)
    cairo_restore(cr);
    cairo_destroy(cr);
    for (auto it = S.controls.begin(); it != S.controls.end();) it = it->second.seen ? std::next(it) : S.controls.erase(it);
    wl_region* region = wl_compositor_create_region(app.compositor);
    if (S.wanted) wl_region_add(region, static_cast<int>(P.x), static_cast<int>(P.y), static_cast<int>(P.w), static_cast<int>(P.h));
    wl_surface_set_input_region(S.surface, region);
    wl_region_destroy(region);
    wl_buffer* buffer = hidpi::buffer(hf, app.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kSbBuffer, nullptr);
    hidpi::present(S.surface, buffer, hf, S.scale);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Open and close

void destroySidebar(App& app) {
    Sidebar& S = g_sb;
    if (!S.surface) return;
    bloomFocusRelease(S.surface);
    inputSurfaceDestroyed(app, S.surface);
    if (S.layer) zwlr_layer_surface_v1_destroy(S.layer);
    hidpi::detach(S.scale);
    wl_surface_destroy(S.surface);
    if (S.banner) cairo_surface_destroy(S.banner);
    S.banner = nullptr;
    S.bannerFor.clear();
    S.surface = nullptr;
    S.layer = nullptr;
    S.configured = S.onPanel = false;
    S.controls.clear();
    S.pressed.clear();
    S.slide.snap(0);
    S.fade.snap(0);
}

void bloomSidebarClose(App& app) {
    Sidebar& S = g_sb;
    if (!S.wanted) return;
    S.wanted = false;
    S.pressed.clear();
    S.slide.spec = m3e::springs::fastEffects;  // (leaving: quicker, and no bounce)
    S.slide.to(0);
    S.fade.to(0);
    if (S.surface) bloomFocusRelease(S.surface);
    S.grabbed = false;
    drawSidebar(app);
}

void onSidebarConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (h > 0) g_sb.surfH = static_cast<int>(h);
    g_sb.configured = true;
    drawSidebar(*static_cast<App*>(d));
}
void onSidebarClosed(void* d, zwlr_layer_surface_v1*) { destroySidebar(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kSidebarListener = {onSidebarConfigure, onSidebarClosed};

// The screen the panel opens on: the one named, else the clicked bar's, else the focused one.
Bar* sbBarFor(App& app, const std::string& connector) {
    if (!connector.empty())
        for (const auto& b : app.bars) if (b->connector == connector) return b.get();
    if (app.hoverBar) return app.hoverBar;
    const std::string focused = focusedOutputName();
    for (const auto& b : app.bars) if (b->connector == focused) return b.get();
    return app.bars.empty() ? nullptr : app.bars[0].get();
}

// A click anywhere else closes the panel. The snip overlay takes the grab over: the panel stays (it is being shot), and grabs again after.
void sbGrab(App& app) {
    g_sb.grabbed = true;
    bloomFocusGrab(app, g_sb.surface, [](App& a) {
        g_sb.grabbed = false;
        if (!a.cap.surface) bloomSidebarClose(a);
    });
}

void bloomSidebarOpen(App& app, const std::string& connector = {}) {
    Sidebar& S = g_sb;
    if (S.wanted) return;
    closeAllPopups(app);
    S.wanted = true;
    S.slide.spec = m3e::springs::defaultSpatial;
    S.slide.to(1);
    S.fade.to(1);
    sbRefreshStatus(app, bloomSeconds(std::chrono::steady_clock::now()));
    {  // the popups on screen go: the panel lists them
        std::vector<uint32_t> up;
        for (const auto& n : app.notifs) if (n.popup) up.push_back(n.id);
        for (uint32_t id : up) dismissNotif(app, id, 1);  // (1: as if expired, the app is not told it was closed)
    }
    if (S.surface) { drawSidebar(app); return; }  // (it was still leaving: it turns round)
    Bar* bar = sbBarFor(app, connector);
    if (!bar || !app.compositor || !app.layerShell) { S.wanted = false; return; }
    if (!app.brightVal.count(bar->connector) && app.brightFd < 0) startBrightnessJob(app, "get", 0, bar->connector);  // (its slider shows once known)
    if (!app.avatarTried) loadAvatar(app);
    S.connector = bar->connector;
    S.surfW = static_cast<int>(kSbW + 2 * kSbRoom);
    S.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, S.scale, S.surface, [&app] { drawSidebar(app); });
    S.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, S.surface, bar->output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "bloom-sidebar");
    zwlr_layer_surface_v1_set_anchor(S.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    // The panel keeps out of the bar's reserved zone (exclusive zone 0); the room for its shadow overlaps the margin.
    const int m = static_cast<int>(kSbMargin + app.cfg.frame - kSbRoom);
    zwlr_layer_surface_v1_set_margin(S.layer, m, m, m, 0);
    zwlr_layer_surface_v1_set_size(S.layer, S.surfW, 0);
    zwlr_layer_surface_v1_set_exclusive_zone(S.layer, 0);
    zwlr_layer_surface_v1_set_keyboard_interactivity(S.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(S.layer, &kSidebarListener, &app);
    wl_surface_commit(S.surface);
    sbGrab(app);
}

void bloomSidebarToggle(App& app, const std::string& connector = {}) {
    if (g_sb.wanted) bloomSidebarClose(app);
    else bloomSidebarOpen(app, connector);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Hooks

// The control center's entry points ask these first (10_power_control.inc): true when the panel took the call.
bool g_sbPassCc = false;  // a right click asked for the control center itself (sbOwnMenu)
bool bloomSidebarInsteadOpen(App& app, const std::string& connector) {
    if (!bloomSidebarOn() || g_sbPassCc) return false;
    bloomSidebarOpen(app, connector);
    return true;
}
bool bloomSidebarInsteadToggle(App& app, const std::string& connector) {
    if (!bloomSidebarOn() || g_sbPassCc) return false;
    bloomSidebarToggle(app, connector);
    return true;
}

// The control under the pointer: the last painted one that contains it (an icon button lies on its tile).
std::string sbControlAt(double x, double y) {
    const Sidebar& S = g_sb;
    for (auto it = S.order.rbegin(); it != S.order.rend(); ++it) {
        const auto c = S.controls.find(*it);
        if (c != S.controls.end() && c->second.box.contains(x, y)) return *it;
    }
    return {};
}

void sbUpdateHover() {
    Sidebar& S = g_sb;
    const std::string at = S.onPanel ? sbControlAt(S.px, S.py) : std::string();
    for (auto& [id, c] : S.controls) c.ia.update(id == at, id == at && id == S.pressed, c.ia.select.target > 0.5);
}

bool sbPointerEnter(wl_surface* surface) {
    g_sb.onPanel = g_sb.surface && surface == g_sb.surface;
    return g_sb.onPanel;
}
bool sbPointerLeave(App& app, wl_surface* surface) {
    if (!g_sb.surface || surface != g_sb.surface) return false;
    g_sb.onPanel = false;
    g_sb.px = g_sb.py = -1;
    g_sb.pressed.clear();
    sbUpdateHover();
    drawSidebar(app);
    return true;
}
bool sbPointerMotion(App& app, double x, double y) {
    if (!g_sb.onPanel) return false;
    app.pointerX = x;
    app.pointerY = y;
    g_sb.px = x;
    g_sb.py = y;
    if (g_sb.pressed.rfind("slider:", 0) == 0) { sbSliderSet(app, g_sb.pressed, x, false); g_sb.dirty = true; return true; }
    sbUpdateHover();
    return true;
}

void sbActivate(App& app, const std::string& id) {
    if (id == "btn:restart") { bloomSidebarClose(app); restartShell(); }
    else if (id == "btn:settings") { bloomSidebarClose(app); toggleSettings(); }
    else if (id == "btn:power") { bloomSidebarClose(app); togglePowerMenu(app); }
    else if (sbNotifClick(app, id)) {}
    else if (id.rfind("icon:", 0) == 0) sbToggleAct(app, id.substr(5));
    else if (id.rfind("tile:", 0) == 0) {
        const std::string type = id.substr(5);
        if (!sbToggleState(app, type).available) return;
        sbToggleAct(app, type);  // (a wide tile with a page opens it from its name: the pages come with the next part)
    }
}

// The bar's icons that open the panel instead of their own menus.
bool sbBarIcon(Hit h) { return h == HitNetwork || h == HitVolume || h == HitBluetooth || h == HitNotif || h == HitAvatar; }

// With `sidebarRightClickMenus` a right click on those icons opens what a left click opens without the panel: the volume, bluetooth and
// notification menus, and the control center (on its Wi-Fi page for the network icon, which has no menu of its own).
void sbOwnMenu(App& app, Hit h) {
    bloomSidebarClose(app);
    Bar* bar = app.hoverBar;
    if (h == HitVolume) toggleAudioMenu(app, bar);
    else if (h == HitBluetooth) toggleBtMenu(app, bar);
    else if (h == HitNotif) toggleNotifPanel(app, bar);
    else {
        g_sbPassCc = true;
        if (h == HitNetwork) ccOpenPage(app, CcPageWifi);
        else toggleControlCenter(app, true);
        g_sbPassCc = false;
    }
}

bool sbPointerButton(App& app, uint32_t button, bool pressed) {
    constexpr uint32_t kLeft = 0x110;
    Sidebar& S = g_sb;
    if (S.onPanel) {
        if (button != kLeft) return true;
        const std::string at = sbControlAt(S.px, S.py);
        if (pressed) {
            S.pressed = at;
            if (at.rfind("slider:", 0) == 0) sbSliderSet(app, at, S.px, false);  // (a slider jumps to the press and follows the drag)
        } else {
            const std::string was = S.pressed;
            S.pressed.clear();
            if (was.rfind("slider:", 0) == 0) sbSliderSet(app, was, S.px, true);
            else if (!was.empty() && was == at) sbActivate(app, was);  // (an action fires on release)
        }
        sbUpdateHover();
        drawSidebar(app);
        return true;
    }
    constexpr uint32_t kRight = 0x111;
    const bool right = button == kRight && bloomGet("sidebarRightClickMenus") == "1";
    if (!bloomSidebarOn() || (button != kLeft && !right) || !app.hoverBar || app.onCatcher) return false;
    const Hit h = hitTest(*app.hoverBar, app.pointerX, app.pointerY);
    if (!sbBarIcon(h)) return false;
    if (right) { if (pressed) sbOwnMenu(app, h); }  // (upstream opens its menus on the press)
    else if (!pressed) bloomSidebarToggle(app, app.hoverBar->connector);
    return true;
}

void sbTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    Sidebar& S = g_sb;
    if (S.wanted && !bloomSidebarOn()) bloomSidebarClose(app);
    if (!S.surface) { S.clock.rest(); return; }
    if (S.wanted && !S.grabbed && !app.cap.surface && S.configured) sbGrab(app);  // (back from the snip overlay)
    const double t = bloomSeconds(now), dt = S.clock.tick(t);
    // The radios and the night light come from cc.sh (asked again every few seconds while the panel is open), the rest from the shell.
    if (S.wanted && t - S.lastStatus > 4) sbRefreshStatus(app, t);
    const std::string before = app.cc.wifi + app.cc.wifiName + app.cc.bt + app.cc.btName + app.cc.night;
    ccReadStatus(app);
    static size_t notifsSeen = 0;
    const bool statusChanged = before != app.cc.wifi + app.cc.wifiName + app.cc.bt + app.cc.btName + app.cc.night || notifsSeen != app.notifCount + app.notifs.size();
    notifsSeen = app.notifCount + app.notifs.size();
    bool moving = S.slide.step(dt);
    moving = S.fade.step(dt) || moving;
    for (auto& [id, c] : S.controls) moving = c.ia.step(dt) || moving;
    moving = S.notifScroll.step(dt) || moving;
    for (auto& [id, sp] : S.sliderShown) moving = sp.step(dt) || moving;
    if (!S.wanted && S.fade.value <= 0.002 && !S.fade.moving()) { destroySidebar(app); return; }
    // (at most one frame per 8 ms: a pointer sends moves faster than the screen shows them)
    if ((moving || statusChanged || S.dirty || t - S.lastDraw > 1) && t - S.lastDraw >= 0.008) { S.lastDraw = t; S.dirty = false; drawSidebar(app); }
    const int wait = moving || S.dirty || S.pressed.rfind("slider:", 0) == 0 ? 8 : 500;
    timeoutMs = timeoutMs < 0 ? wait : std::min(timeoutMs, wait);
    if (!moving) S.clock.rest();
}

// One notch of the wheel over the panel: the notification list scrolls.
bool sbAxis(App& app, bool down) {
    Sidebar& S = g_sb;
    if (!S.onPanel) return false;
    if (S.notifList.contains(S.px, S.py)) {
        S.notifScroll.to(std::clamp(S.notifScroll.target + (down ? 72 : -72), 0.0, S.notifMax));
        S.dirty = true;
    }
    return true;
}

// `bloom 'sidebar [open|close|toggle]'`
bool sbIpc(App& app, const std::string& cmd, std::string& reply) {
    if (cmd.rfind("sidebar", 0) != 0 || (cmd.size() > 7 && cmd[7] != ' ')) return false;
    const std::string a = cmd.size() > 8 ? cmd.substr(8) : "toggle";
    if (a == "open") bloomSidebarOpen(app);
    else if (a == "close") bloomSidebarClose(app);
    else if (a == "toggle") bloomSidebarToggle(app);
    else { reply = "usage: sidebar [open|close|toggle]"; return true; }
    reply = g_sb.wanted ? "open" : "closed";
    return true;
}

bool bloomPointerAxis(App& app, bool down) { return sbAxis(app, down); }
