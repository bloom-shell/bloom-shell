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

enum class SbOpening { None, Buffers, WarmSecond, WaitForFrame };

struct Sidebar {
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    m3e::Target target;  // its frames, on the CPU or the GPU (bloomRenderer)
    bool configured = false, wanted = false, onPanel = false;
    int surfW = 0, surfH = 0;
    std::string connector;
    m3e::Spring slide{m3e::springs::defaultSpatial}, fade{m3e::springs::defaultEffects};
    m3e::FrameClock clock;
    SbOpening opening = SbOpening::None;
    std::chrono::steady_clock::time_point gpuOpeningSince;
    bool cpuOpeningFallback = false;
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
    // The Wi-Fi and Bluetooth pages (SbPage): they slide in over everything below the banner.
    int page = 0, pageDrawn = 0;  // the page asked for, and the one painted (it stays while the page slides out)
    m3e::Spring pageIn{m3e::springs::defaultSpatial};  // 0: the main view, 1: the page
    m3e::Spring pageScroll{m3e::SpringSpec{1.0, 600}};
    double pageMax = 0;
    m3e::Box pageList;
    std::string rowOpen, rowWas;  // the row shown open (its actions or the password field), and the one closing
    m3e::Spring rowOpenH{m3e::springs::fastSpatial}, rowWasH{m3e::springs::fastSpatial};
    std::string password;
    bool showPassword = false;
    std::string rowError, rowErrorFor;  // what went wrong, and on which row
    double nextList = 0;     // when netbt.sh lists the networks and devices again
    std::string wired;       // the wired connection in use (its name), for the Wi-Fi page
};
enum SbPage { SbPageNone = 0, SbPageWifi, SbPageBt };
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
    bool wired = false;  // the network tile on a wire: every part of it opens the page (its icon too: there is no radio to switch)
    const char* name = nullptr;  // a name that follows the state (the network tile), else the kind's
};

// The joined Wi-Fi network's signal (0..100, -1: not known), from the list netbt.sh writes.
int sbWifiStrength(const App& app) {
    for (const CcAp& a : app.cc.radio.aps) if (a.active) return a.strength;
    return -1;
}
// Material's Wi-Fi icon for a signal (-1: the full one).
const char* sbWifiIcon(int strength) {
    if (strength < 0 || strength > 75) return "signal_wifi_4_bar";
    return strength > 50 ? "network_wifi_3_bar" : strength > 25 ? "network_wifi_2_bar" : "network_wifi_1_bar";
}

SbToggleState sbToggleState(const App& app, const std::string& type) {
    SbToggleState s;
    const ControlCenter& C = app.cc;
    auto onOff = [&](bool on) { return std::string(i18n::tr(on ? "On" : "Off")); };
    if (type == "network") {
        // Named after what carries the traffic: Ethernet (or VPN) while a wire has the default route and no Wi-Fi network is joined,
        // Wi-Fi otherwise. A wired tile opens the page (its icon would otherwise switch a radio it does not show).
        const bool wifiThere = C.wifi != "absent" && !C.wifi.empty();
        const CcRadioJobs& jobs = app.wifiJobs;
        const bool wired = (app.netKind == "ethernet" || app.netKind == "vpn") && C.wifiName.empty();
        s.page = true;
        if (wired || (!wifiThere && app.netKind != "none")) {
            s.on = true;
            s.wired = true;
            s.name = app.netKind == "vpn" ? "VPN" : "Ethernet";
            s.icon = app.netKind == "vpn" ? "vpn_lock" : "settings_ethernet";
            s.status = i18n::tr("Connected");
        } else {
            s.name = "Wi-Fi";
            s.available = wifiThere;
            s.on = jobs.power.valid() ? jobs.wantOn : C.wifi == "on";
            s.icon = s.on ? sbWifiIcon(C.wifiName.empty() ? -1 : sbWifiStrength(app)) : "wifi_off";
            s.status = !s.available ? i18n::tr("Not available") : jobs.power.valid() ? i18n::tr(jobs.wantOn ? "Turning on..." : "Turning off...")
                     : s.on ? (C.wifiName.empty() ? onOff(true) : C.wifiName) : onOff(false);
        }
    } else if (type == "bluetooth") {
        const CcRadioJobs& jobs = app.btJobs;
        s.available = C.bt != "absent" && !C.bt.empty();
        s.on = jobs.power.valid() ? jobs.wantOn : C.bt == "on";
        s.icon = !s.on ? "bluetooth_disabled" : C.btName.empty() ? "bluetooth" : "bluetooth_connected";
        s.status = !s.available ? i18n::tr("Not available") : jobs.power.valid() ? i18n::tr(jobs.wantOn ? "Turning on..." : "Turning off...")
                 : s.on ? (C.btName.empty() ? onOff(true) : C.btName) : onOff(false);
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

// drawIcon on a canvas: the same mask, scaled by the icon size setting about its centre.
void sbIcon(m3e::Canvas& cv, const std::string& name, double x, double y, int size, const m3e::Rgb& c, bool filled = false, double alpha = 1) {
    const int scaled = g_iconScale == 100 ? size : std::max(8, static_cast<int>(std::lround(size * g_iconScale / 100.0)));
    if (cairo_surface_t* mask = iconMaskPx(name, filled, scaled, hidpi::bufferExtent(scaled, g_sb.scale.factor())))
        cv.mask(mask, x + (size - scaled) / 2.0, y + (size - scaled) / 2.0, c, alpha);
}

void sbIconButton(m3e::Canvas& cv, const App& app, const std::string& id, const m3e::Box& box, const char* icon) {
    SbControl& c = sbControl(id, box);
    const m3e::Rgb on = role(app, "on_surface");
    cv.fill(box, c.ia.corner(box.h, 12), on, c.ia.layer());  // (a plain icon button: only its state layer)
    sbIcon(cv, icon, box.x + (box.w - 20) / 2, box.y + (box.h - 20) / 2, 20, on);
}

// The banner: the wallpaper, the avatar on its lower edge, who and where, how long up, and the session's buttons.
void sbPaintBanner(m3e::Canvas& cv, PangoLayout* L, App& app, const m3e::Box& b) {
    Sidebar& S = g_sb;
    constexpr double inset = 5;
    cv.fill(b, kSbBlockR, role(app, "surface_container_low"));
    const m3e::Box pic{b.x + inset, b.y + inset, b.w - 2 * inset, kSbImageH};
    const double picR = kSbBlockR - inset;
    const double f = S.scale.factor();
    if (cairo_surface_t* img = sbBannerImage(app, static_cast<int>(std::ceil(pic.w * f)), static_cast<int>(std::ceil(pic.h * f)))) {
        cv.pushClip(pic, picR);
        cv.image(img, {pic.x, pic.y, cairo_image_surface_get_width(img) / f, cairo_image_surface_get_height(img) / f});
        cv.popClip();
    } else {
        cv.fill(pic, picR, role(app, "primary_container"));
    }
    // The avatar sits half over the picture, cut out of it by a ring of the block's color.
    const double ax = pic.x + 14, ay = pic.y + pic.h - kSbAvatar / 2, acx = ax + kSbAvatar / 2, acy = ay + kSbAvatar / 2;
    const double ring = kSbAvatar / 2 + 4;
    cv.fill({acx - ring, acy - ring, 2 * ring, 2 * ring}, ring, role(app, "surface_container_low"));
    const m3e::Box face{ax, ay, kSbAvatar, kSbAvatar};
    if (app.avatar) {
        cv.pushClip(face, kSbAvatar / 2);
        const double sc = kSbAvatar / cairo_image_surface_get_width(app.avatar);
        cv.image(app.avatar, {ax, ay, kSbAvatar, cairo_image_surface_get_height(app.avatar) * sc}, 1, true);
        cv.popClip();
    } else {
        cv.fill(face, kSbAvatar / 2, role(app, "primary_container"));
        sbIcon(cv, "user-circle", ax + (kSbAvatar - 28) / 2, ay + (kSbAvatar - 28) / 2, 28, role(app, "on_primary_container"));
    }
    // The session's buttons on the right of the row under the picture.
    const double rowY = pic.y + pic.h, rowH = b.y + b.h - rowY;
    const char* ids[] = {"btn:restart", "btn:settings", "btn:power"};
    const char* icons[] = {"restart", "settings", "power"};
    constexpr int n = 3;
    double bx = b.x + b.w - 10 - n * kSbButton - (n - 1) * m3e::space::x1;
    const double firstX = bx;
    for (int i = 0; i < n; i++) {
        sbIconButton(cv, app, ids[i], {bx, rowY + (rowH - kSbButton) / 2, kSbButton, kSbButton}, icons[i]);
        bx += kSbButton + m3e::space::x1;
    }
    // Who and how long, between the avatar and the buttons.
    const double tx = ax + kSbAvatar + 12, tw = firstX - 8 - tx, cy = rowY + rowH / 2;
    cv.pushClip({tx, rowY, std::max(0.0, tw), rowH});
    m3e::text(cv, L, shownName(app) + "@" + sbHost(), {kSbStrong}, tx, cy - 9, role(app, "on_surface"));
    m3e::text(cv, L, sbUptime(), {kSbSmall}, tx, cy + 10, role(app, "on_surface"), 0.6);
    cv.popClip();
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
void sbPaintTile(m3e::Canvas& cv, PangoLayout* L, const App& app, const SbTile& t, const m3e::Box& b) {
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
    m3e::container(cv, b, corner, fill, 1, ink, st.available ? c.ia.layer() : 0);
    const double iconBox = b.h - 2 * kSbTilePad;
    const m3e::Box ib{wide ? b.x + kSbTilePad : b.x + (b.w - iconBox) / 2, b.y + kSbTilePad, iconBox, iconBox};
    m3e::Rgb iconInk = ink;
    if (split) {
        SbControl& ic = sbControl("icon:" + t.type, ib);
        const m3e::Rgb ifill = m3e::mix(role(app, "surface_container_high"), primary, on);
        iconInk = m3e::mix(role(app, "on_surface"), role(app, "on_primary"), on);
        m3e::container(cv, ib, std::max(0.0, corner - kSbTilePad), ifill, 1, iconInk, st.available ? ic.ia.layer() : 0);
    }
    const int is = wide ? 22 : 24;
    sbIcon(cv, st.icon, ib.x + (ib.w - is) / 2, ib.y + (ib.h - is) / 2, is, iconInk, st.on, dim);
    if (!wide) return;
    const double tx = ib.x + ib.w + 8, tw = b.x + b.w - 10 - tx, cy = b.y + b.h / 2;
    cv.pushClip({tx, b.y, std::max(0.0, tw), b.h});
    const std::string name = i18n::tr(st.name ? st.name : sbToggleName(t.type));
    m3e::text(cv, L, name, {kSbTileName}, tx, cy - 8, ink, dim);
    m3e::text(cv, L, st.status, {kSbTileState}, tx, cy + 8, ink, dim * 0.8);
    cv.popClip();
    // A fading edge where a long name or state is cut.
    if (m3e::textWidth(L, st.status, {kSbTileState}) > tw || m3e::textWidth(L, name, {kSbTileName}) > tw) {
        cv.gradientH({tx + tw - 16, b.y + 4, 16, b.h - 8}, tx + tw - 16, tx + tw, fill, 0, 1);
    }
}

double sbPaintToggles(m3e::Canvas& cv, PangoLayout* L, App& app, double x, double y, double w) {
    double h = 0;
    const auto places = sbLayoutTiles(sbTiles(), x + kSbTilesPad, y + kSbTilesPad, w - 2 * kSbTilesPad, h);
    if (places.empty()) return 0;
    const m3e::Box block{x, y, w, h + 2 * kSbTilesPad};
    cv.fill(block, kSbBlockR, role(app, "surface_container_low"));
    for (const SbTilePlace& p : places) sbPaintTile(cv, L, app, p.tile, p.box);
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
void sbPaintSlider(m3e::Canvas& cv, PangoLayout*, const App& app, const SbSlider& sl, const m3e::Box& b) {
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
    if (aw > 1) cv.fill({b.x, cy - track / 2, aw, track}, {kSbTrackR, 2, 2, kSbTrackR}, active);
    const double rx = hx + handleW / 2 + kSbHandleGap, rw = b.x + b.w - rx;
    if (rw > 1) cv.fill({rx, cy - track / 2, rw, track}, {2, kSbTrackR, kSbTrackR, 2}, rest);
    cv.fill({hx - handleW / 2, cy - kSbHandleH / 2, handleW, kSbHandleH}, handleW / 2, active);
    const bool nearFull = v >= 0.9;
    const double ix = nearFull ? hx - handleW / 2 - kSbHandleGap - 8 - 20 : b.x + b.w - 8 - 20;
    sbIcon(cv, sl.icon, ix, cy - 10, 20, role(app, nearFull ? (sl.muted ? "surface" : "on_primary") : "on_secondary_container"));
}

double sbPaintSliders(m3e::Canvas& cv, PangoLayout* L, App& app, double x, double y, double w) {
    const auto list = sbSliders(app);
    if (list.empty()) return 0;
    constexpr double padX = 12, padY = 4, rowH = 46;
    const double h = 2 * padY + list.size() * rowH;
    cv.fill({x, y, w, h}, kSbBlockR, role(app, "surface_container_low"));
    for (size_t i = 0; i < list.size(); i++)
        sbPaintSlider(cv, L, app, list[i], {x + padX, y + padY + i * rowH + (rowH - kSbSliderH) / 2, w - 2 * padX, kSbSliderH});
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
double sbWrapped(m3e::Canvas* cv, PangoLayout* L, const std::string& text, const m3e::TextStyle& st, double x, double y, double w, int lines, const m3e::Rgb& c, bool paint, double alpha = 1) {
    m3e::setText(L, text, st);
    pango_layout_set_width(L, static_cast<int>(std::max(1.0, w) * PANGO_SCALE));
    pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(L, -lines);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(L, &pw, &ph);
    if (paint && cv) cv->layout(L, x, y, c, alpha);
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
void sbNotifIcon(m3e::Canvas& cv, App& app, const Notif& n, double x, double y, bool usePicture) {
    const bool urgent = n.urgency >= 2;
    const double cx = x + kSbNotifIcon / 2, cy = y + kSbNotifIcon / 2;
    const m3e::Box circle{x, y, kSbNotifIcon, kSbNotifIcon};
    cv.pushClip(circle, kSbNotifIcon / 2);
    cv.fill(circle, kSbNotifIcon / 2, role(app, urgent ? "error" : "secondary_container"));
    cairo_surface_t* pic = usePicture ? notifPicture(app, n) : nullptr;
    const bool isApp = !pic && app.cfg.notificationAppIcons && (pic = notifAppIcon(app, n));
    if (pic) {
        const double size = isApp ? kSbNotifIcon * 0.7 : kSbNotifIcon;
        const double sw = cairo_image_surface_get_width(pic), sh = cairo_image_surface_get_height(pic), sc = size / std::min(sw, sh);
        cv.image(pic, {cx - sw * sc / 2, cy - sh * sc / 2, sw * sc, sh * sc}, 1, true);
    } else {
        sbIcon(cv, notifSolarIcon(n), cx - 11, cy - 11, 22, role(app, urgent ? "on_error" : "on_secondary_container"), true);
    }
    cv.popClip();
}

// The actions of a notification as small tonal buttons in a row; the height they take.
double sbNotifActionRow(m3e::Canvas* cv, PangoLayout* L, App& app, const Notif& n, double x, double y, double w, bool paint) {
    const auto actions = sbNotifActions(n);
    if (actions.empty()) return 0;
    if (!paint || !cv) return 6 + 32;
    double ax = x;
    const m3e::TextStyle st{kSbSmall};
    const double width = (w - (actions.size() - 1) * 4) / actions.size();
    for (size_t i = 0; i < actions.size(); i++) {
        const m3e::Box ab{ax, y + 6, width, 32};
        SbControl& ac = sbControl("notif:" + std::to_string(n.id) + ":" + actions[i].first, ab);
        const double rl = i == 0 ? 12 : 4, rr = i + 1 == actions.size() ? 12 : 4;
        cv->fill(ab, {rl, rr, rr, rl}, role(app, "surface_container_highest"));
        cv->fill(ab, 4, role(app, "on_surface"), ac.ia.layer());
        const std::string& label = actions[i].second;
        const double tw = std::min(m3e::textWidth(L, label, st), ab.w - 16);
        cv->pushClip({ab.x + 8, ab.y, ab.w - 16, ab.h});
        m3e::text(*cv, L, label, st, ab.x + (ab.w - tw) / 2, ab.y + 16, role(app, "on_surface"));
        cv->popClip();
        ax += width + 4;
    }
    return 6 + 32;
}

// One group's card: the icon, a top row (the title of a lone notification, else the app's name, and when) with the expand button, then
// the notifications: collapsed, the newest two on a line each (the second faded when there are more); expanded, all of them with their
// text and actions (each in a box of its own when the group has several). Returns its height (paint false: measures).
double sbNotifGroupCard(m3e::Canvas* cv, PangoLayout* L, App& app, const SbNotifGroup& g, const m3e::Box& b, double top, double bottom, bool paint) {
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
    if (paint && cv) {
        m3e::Canvas& c = *cv;
        const m3e::Box eb{b.x + b.w - kSbNotifPad - expW, y, expW, rowH};
        SbControl& ec = sbControl(gid + ":expand", eb);
        m3e::container(c, eb, rowH / 2, role(app, "surface_container_high"), 1, ink, ec.ia.layer());
        double ex = eb.x + 8;
        if (!count.empty()) ex += m3e::text(c, L, count, {kSbNotifSmall, true}, ex, eb.y + rowH / 2, ink) + 4;
        sbIcon(c, expanded ? "expand_less" : "expand_more", ex, eb.y + 2, 20, ink);
        const std::string head = single ? (newest.summary.empty() ? g.app : newest.summary) : g.app;
        const m3e::TextStyle hs{single ? kSbNotifTitle : kSbNotifSmall, single};
        const double whenW = m3e::textWidth(L, when, {kSbNotifSmall});
        const double room = eb.x - 10 - cx - whenW - 5;
        const double headW = std::min(m3e::textWidth(L, head, hs), std::max(0.0, room));
        c.pushClip({cx, y, headW, rowH});
        m3e::text(c, L, head, hs, cx, y + rowH / 2, single ? ink : sub);
        c.popClip();
        m3e::text(c, L, when, {kSbNotifSmall}, cx + headW + 5, y + rowH / 2, sub);
        sbNotifIcon(c, app, newest, b.x + kSbNotifPad, b.y + kSbNotifPad, single);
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
            if (paint && cv) {
                cv->pushClip({cx, y, cw, lh + 2});
                double tx = cx;
                if (!single) tx += m3e::text(*cv, L, n.summary, {kSbNotifText, true}, tx, y + lh / 2 + 1, ink, alpha) + 6;
                sbWrapped(cv, L, single ? body : body, {kSbNotifText}, tx, y + 1, cx + cw - tx, 1, sub, true, alpha);
                cv->popClip();
            }
            y += lh + 3;
            continue;
        }
        // Expanded: the whole text and the actions, in a box of its own when there are several.
        const double pad = single ? 0 : 8, iw = cw - 2 * pad;
        double h = pad;
        if (!single) h += sbWrapped(nullptr, L, n.summary, {kSbNotifText, true}, 0, 0, iw, 2, ink, false) + 2;
        if (!body.empty()) h += sbWrapped(nullptr, L, body, {kSbNotifText}, 0, 0, iw, 12, sub, false);
        h += sbNotifActionRow(nullptr, L, app, n, 0, 0, iw, false) + pad;
        if (paint && cv) {
            const m3e::Box ib{cx, y + 3, cw, h};
            SbControl& c = sbControl("notif:" + std::to_string(n.id), ib);
            if (!single) m3e::container(*cv, ib, 12, role(app, "surface_container_high"), 1, ink, c.ia.layer() * 0.6);
            double iy = ib.y + pad;
            if (!single) iy += sbWrapped(cv, L, n.summary, {kSbNotifText, true}, ib.x + pad, iy, iw, 2, ink, true) + 2;
            if (!body.empty()) iy += sbWrapped(cv, L, body, {kSbNotifText}, ib.x + pad, iy, iw, 12, sub, true);
            sbNotifActionRow(cv, L, app, n, ib.x + pad, iy, iw, true);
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
void sbPaintNotifications(m3e::Canvas& cv, PangoLayout* L, App& app, const m3e::Box& b) {
    Sidebar& S = g_sb;
    cv.fill(b, kSbBlockR, role(app, "surface_container_low"));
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
        cv.fill(db, {outer, inner, inner, outer}, dFill);
        cv.fill(db, {outer, inner, inner, outer}, dInk, dc.ia.layer());
        sbIcon(cv, "notifications_paused", db.x + (db.w - 20) / 2, db.y + (db.h - 20) / 2, 20, dInk, dnd);
        cv.fill(mb, inner, role(app, "surface_container"));
        const std::string t = std::to_string(app.notifs.size()) + " " + i18n::tr(app.notifs.size() == 1 ? "notification" : "notifications");
        const m3e::TextStyle ts{kSbNotifTitle};
        m3e::text(cv, L, t, ts, mb.x + (mb.w - m3e::textWidth(L, t, ts)) / 2, mb.y + mb.h / 2, role(app, "on_surface"));
        SbControl& cc = sbControl("btn:clear", cb);
        cv.fill(cb, {inner, outer, outer, inner}, role(app, "surface_container"));
        cv.fill(cb, {inner, outer, outer, inner}, role(app, "on_surface"), cc.ia.layer());
        sbIcon(cv, "delete_sweep", cb.x + (cb.w - 20) / 2, cb.y + (cb.h - 20) / 2, 20, role(app, "on_surface"));
    }
    if (app.notifs.empty()) {
        const double cy = list.y + list.h / 2;
        sbIcon(cv, "emoji_events", list.x + list.w / 2 - 28, cy - 44, 56, role(app, "outline"));
        const std::string t = i18n::tr("You're all caught up");
        const m3e::TextStyle ts{kSbEmpty};
        m3e::text(cv, L, t, ts, list.x + (list.w - m3e::textWidth(L, t, ts)) / 2, cy + 26, role(app, "outline"));
        S.notifMax = 0;
        return;
    }
    const auto groups = sbNotifGroups(app);
    std::vector<double> heights;
    double total = 0;
    for (const SbNotifGroup& g : groups) { heights.push_back(sbNotifGroupCard(nullptr, L, app, g, {list.x, 0, list.w, 0}, 0, 0, false)); total += heights.back() + kSbNotifGap; }
    total -= kSbNotifGap;
    S.notifMax = std::max(0.0, total - list.h);
    if (S.notifScroll.target > S.notifMax) S.notifScroll.to(S.notifMax);
    cv.pushClip(list, kSbNotifR);
    double y = list.y - S.notifScroll.value;
    for (size_t i = 0; i < groups.size(); i++) {
        const double h = heights[i];
        if (y + h >= list.y && y <= list.y + list.h) {
            const m3e::Box card{list.x, y, list.w, h};
            SbControl& c = sbControl("group:" + groups[i].app, {card.x, std::max(card.y, list.y), card.w, std::max(0.0, std::min(card.y + h, list.y + list.h) - std::max(card.y, list.y))});
            const bool urgent = std::any_of(groups[i].items.begin(), groups[i].items.end(), [](const Notif* n) { return n->urgency >= 2; });
            m3e::container(cv, card, kSbNotifR, role(app, urgent ? "error_container" : "surface_container"), 1, role(app, "on_surface"), c.ia.layer() * 0.6);
            cv.pushClip(card, kSbNotifR);
            sbNotifGroupCard(&cv, L, app, groups[i], card, list.y, list.y + list.h, true);
            cv.popClip();
        }
        y += h + kSbNotifGap;
    }
    cv.popClip();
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

// ---------------------------------------------------------------------------------------------------------------------------------------
// The Wi-Fi and Bluetooth pages
//
// A wide tile's name (a right click on any tile, a click on the wired network tile) opens its page: it slides in over everything below
// the banner. A header (back, the title and what is joined, scan, the radio's switch), a scan indicator, then the networks or devices as
// a segmented list. A click joins a network; a protected one, a joined one and every device open their row instead: the password field,
// or the actions. The data and the actions are the control center's (netbt.sh, cc.sh), shared with its pages.

constexpr double kSbPageHeadH = 64, kSbRowH = 60, kSbRowGap = 2, kSbRowOuterR = 16, kSbRowInnerR = 4, kSbRowMore = 56;
constexpr double kSbLabelH = 32, kSbFieldH = 44;
constexpr m3e::TypeRole kSbTitle{20, 26, 0, 450, 450}, kSbLabel{13, 18, 0, 450, 450};

bool sbTyping();
void sbOpenRow(const std::string& rid) {
    Sidebar& S = g_sb;
    if (S.rowOpen == rid) return;
    if (!S.rowOpen.empty()) { S.rowWas = S.rowOpen; S.rowWasH.snap(S.rowOpenH.value); S.rowWasH.to(0); }
    S.rowOpen = rid;
    S.rowOpenH.snap(0);
    S.rowOpenH.to(rid.empty() ? 0 : 1);
    if (S.rowWas == rid) S.rowWas.clear();
    S.password.clear();
    S.showPassword = false;
    if (S.rowErrorFor != rid) S.rowError.clear();
}

// The page of a quick toggle (false: it has none yet).
bool sbOpenPage(App& app, const std::string& type) {
    Sidebar& S = g_sb;
    const int page = type == "network" ? SbPageWifi : type == "bluetooth" ? SbPageBt : SbPageNone;
    if (!page) return false;
    S.page = S.pageDrawn = page;
    S.pageIn.spec = m3e::springs::defaultSpatial;
    S.pageIn.to(1);
    S.pageScroll.snap(0);
    S.rowOpen.clear();
    S.rowWas.clear();
    S.rowError.clear();
    S.password.clear();
    app.cc.radio.note.clear();
    S.nextList = 0;  // (listed at the next tick)
    if (page == SbPageWifi && ccPowerState(app.cc, true) == "on") ccStartScan(app, true);
    S.dirty = true;
    return true;
}
void sbClosePage() {
    Sidebar& S = g_sb;
    if (!S.page) return;
    S.page = SbPageNone;
    S.pageIn.spec = m3e::springs::fastEffects;  // (leaving: quicker, and no bounce)
    S.pageIn.to(0);
    S.rowOpen.clear();
    S.rowWas.clear();
    S.password.clear();
    S.dirty = true;
}

// M3's switch: 52 x 32, the handle grows from 16 to 24 when on (with a check mark) and to 28 while pressed.
void sbSwitch(m3e::Canvas& cv, const App& app, const std::string& id, double x, double y, bool on, bool enabled) {
    constexpr double w = 52, h = 32;
    SbControl& c = sbControl(id, {x - 4, y - 4, w + 8, h + 8});
    c.ia.select.to(on ? 1 : 0);
    const double t = std::clamp(c.ia.select.value, 0.0, 1.0), a = enabled ? 1 : m3e::state::disabledContent;
    cv.fill({x, y, w, h}, h / 2, m3e::mix(role(app, "surface_container_highest"), role(app, "primary"), t), a);
    if (t < 1) cv.stroke({x + 1, y + 1, w - 2, h - 2}, h / 2 - 1, 2, role(app, "outline"), (1 - t) * a);
    const double press = enabled ? std::clamp(c.ia.press.value, 0.0, 1.0) : 0;
    const double d = 16 + 8 * t + (28 - 16 - 8 * t) * press;
    const double cx = x + 16 + (w - 32) * t, cy = y + h / 2;
    if (enabled) cv.fill({cx - 20, cy - 20, 40, 40}, 20, role(app, on ? "primary" : "on_surface"), c.ia.layer());
    cv.fill({cx - d / 2, cy - d / 2, d, d}, d / 2, m3e::mix(role(app, "outline"), role(app, "on_primary"), t), a);
    if (t > 0.5) sbIcon(cv, "check", cx - 8, cy - 8, 16, role(app, "on_primary_container"), false, (t - 0.5) * 2 * a);
}

// A pill button: filled (primary) or tonal (secondary container), its label centred.
double sbPillWidth(PangoLayout* L, const std::string& label) { return m3e::textWidth(L, label, {kSbLabel}) + 32; }
void sbPill(m3e::Canvas& cv, PangoLayout* L, const App& app, const std::string& id, const m3e::Box& b, const std::string& label, bool filled, bool enabled = true) {
    SbControl& c = sbControl(id, b);
    const m3e::Rgb fill = role(app, filled ? "primary" : "secondary_container"), ink = role(app, filled ? "on_primary" : "on_secondary_container");
    const double a = enabled ? 1 : m3e::state::disabledContent;
    m3e::container(cv, b, c.ia.corner(b.h, 12), fill, enabled ? 1 : m3e::state::disabledContainer / m3e::state::disabledContent, ink, enabled ? c.ia.layer() : 0);
    m3e::text(cv, L, label, {kSbLabel}, b.x + (b.w - m3e::textWidth(L, label, {kSbLabel})) / 2, b.y + b.h / 2, enabled ? ink : role(app, "on_surface"), a);
}

// M3 Expressive's indeterminate linear progress: a primary run that sweeps along the track, 4 px gaps on both of its sides.
void sbSweep(m3e::Canvas& cv, const App& app, const m3e::Box& b, double t) {
    const double phase = std::fmod(t, 1.6) / 1.6;
    const double head = std::clamp((phase * 1.4) * b.w, 0.0, b.w), tail = std::clamp((phase * 1.4 - 0.45) * b.w, 0.0, b.w);
    const double r = b.h / 2, gap = 4;
    if (tail - gap > 1) cv.fill({b.x, b.y, tail - gap, b.h}, r, role(app, "secondary_container"));
    if (head - tail > 1) cv.fill({b.x + tail, b.y, head - tail, b.h}, r, role(app, "primary"));
    if (b.w - head - gap > 1) cv.fill({b.x + head + gap, b.y, b.w - head - gap, b.h}, r, role(app, "secondary_container"));
}

struct SbRow {
    std::string rid;       // "ap:<ssid>", "dev:<mac>", "wired"
    std::string icon, title, sub;
    bool active = false;   // joined, connected
    bool lock = false;     // a protected network
    bool error = false;    // the sub line is what went wrong
    bool opens = false;    // a click opens the row (else it acts at once)
};

std::vector<SbRow> sbWifiRows(const App& app) {
    const Sidebar& S = g_sb;
    const CcRadio& R = app.cc.radio;
    std::vector<SbRow> out;
    for (const CcAp& a : R.aps) {
        SbRow r;
        r.rid = "ap:" + a.ssid;
        r.icon = sbWifiIcon(a.strength);
        r.title = a.ssid;
        r.active = a.active;
        r.lock = a.secure;
        r.opens = a.active || (a.secure && !a.saved);
        const bool busy = R.actStatus == "busy" && R.actTarget == a.ssid;
        if (busy) r.sub = i18n::tr(R.actAction == "wifi-down" ? "Disconnecting..." : "Connecting...");
        else if (S.rowErrorFor == r.rid && !S.rowError.empty()) { r.sub = i18n::tr(S.rowError.c_str()); r.error = true; }
        else r.sub = i18n::tr(a.active ? "Connected" : a.saved ? "Saved" : a.secure ? "Secured" : "Open");
        out.push_back(r);
    }
    return out;
}

std::vector<SbRow> sbBtRows(const App& app) {
    const Sidebar& S = g_sb;
    const CcRadio& R = app.cc.radio;
    std::vector<SbRow> out;
    for (const CcDev& d : R.devs) {
        if (d.state == "new" && !ccDevHasName(d)) continue;  // (nameless devices nearby: noise)
        SbRow r;
        r.rid = "dev:" + d.mac;
        r.icon = rdDeviceIcon(d.icon);
        r.title = ccDevHasName(d) ? d.name : d.mac;
        r.active = d.state == "connected";
        r.opens = d.state != "new";
        const bool busy = R.actStatus == "busy" && R.actTarget == d.mac;
        if (busy) r.sub = i18n::tr(R.actAction == "bt-disconnect" ? "Disconnecting..." : R.actAction == "bt-pair" ? "Pairing..." : R.actAction == "bt-forget" ? "Forgetting..." : "Connecting...");
        else if (S.rowErrorFor == r.rid && !S.rowError.empty()) { r.sub = i18n::tr(S.rowError.c_str()); r.error = true; }
        else {
            r.sub = i18n::tr(d.state == "connected" ? "Connected" : d.state == "paired" ? "Paired" : "Available");
            if (d.battery >= 0) r.sub += " · " + std::to_string(d.battery) + " %";
        }
        out.push_back(r);
    }
    return out;
}

// How far a row is open (0..1).
double sbRowOpenness(const std::string& rid) {
    const Sidebar& S = g_sb;
    if (rid == S.rowOpen) return std::clamp(S.rowOpenH.value, 0.0, 1.2);
    if (rid == S.rowWas) return std::clamp(S.rowWasH.value, 0.0, 1.2);
    return 0;
}

// What an open row shows under its name: the password field and Connect, or the actions.
void sbPaintRowMore(m3e::Canvas& cv, PangoLayout* L, const App& app, const SbRow& r, const m3e::Box& m, bool live) {
    Sidebar& S = g_sb;
    const bool busy = app.cc.radio.actStatus == "busy";
    const double by = m.y + (m.h - 40) / 2;
    if (r.rid.rfind("ap:", 0) == 0 && !r.active) {
        const std::string connect = i18n::tr("Connect");
        const double bw = sbPillWidth(L, connect);
        const m3e::Box field{m.x, m.y + (m.h - kSbFieldH) / 2, m.w - bw - 8, kSbFieldH};
        cv.fill(field, field.h / 2, role(app, "surface_container_highest"));
        const m3e::Box eye{field.x + field.w - 4 - 36, field.y + (field.h - 36) / 2, 36, 36};
        const m3e::TextStyle ts{kSbText};
        const double tx = field.x + 18;
        cv.pushClip({tx, field.y, eye.x - 4 - tx, field.h});
        double cursorX = tx;
        if (S.password.empty()) {
            m3e::text(cv, L, i18n::tr("Password"), ts, tx, field.y + field.h / 2, role(app, "on_surface_variant"));
        } else {
            std::string shown = S.password;
            if (!S.showPassword) {
                size_t n = 0;
                for (unsigned char ch : S.password) if ((ch & 0xC0) != 0x80) n++;
                shown.clear();
                for (size_t i = 0; i < n; i++) shown += "•";
            }
            const double w = m3e::textWidth(L, shown, ts), room = eye.x - 8 - tx;
            const double x = w > room ? tx + room - w : tx;  // (the end of a long one stays in view)
            m3e::text(cv, L, shown, ts, x, field.y + field.h / 2, role(app, "on_surface"));
            cursorX = x + w + 1;
        }
        cv.popClip();
        if (live) cv.fill({cursorX, field.y + 12, 2, field.h - 24}, 1, role(app, "primary"));
        SbControl& ec = sbControl("act:eye:" + r.rid, eye);
        cv.fill(eye, 18, role(app, "on_surface"), ec.ia.layer());
        sbIcon(cv, S.showPassword ? "eye-closed" : "eye", eye.x + 8, eye.y + 8, 20, role(app, "on_surface_variant"));
        sbPill(cv, L, app, "act:connect:" + r.rid, {m.x + m.w - bw, by, bw, 40}, connect, true, !S.password.empty() && !busy);
        return;
    }
    // The actions, at the row's end: the main one filled.
    std::vector<std::pair<std::string, std::string>> acts;
    if (r.rid.rfind("ap:", 0) == 0) acts = {{"disconnect", "Disconnect"}};
    else if (r.rid.rfind("dev:", 0) == 0) acts = {{"forget", "Forget"}, {r.active ? "disconnect" : "connect", r.active ? "Disconnect" : "Connect"}};
    double x = m.x + m.w;
    for (size_t i = acts.size(); i-- > 0;) {
        const std::string label = i18n::tr(acts[i].second.c_str());
        const double bw = sbPillWidth(L, label);
        x -= bw;
        sbPill(cv, L, app, "act:" + acts[i].first + ":" + r.rid, {x, by, bw, 40}, label, i + 1 == acts.size(), !busy);
        x -= 8;
    }
}

double sbRowHeight(const SbRow& r) { return kSbRowH + kSbRowMore * sbRowOpenness(r.rid); }

// One row of a segmented list: `first` and `last` round the group's outer corners.
void sbPaintRow(m3e::Canvas& cv, PangoLayout* L, const App& app, const SbRow& r, const m3e::Box& b, bool first, bool last, const m3e::Box& view) {
    const Sidebar& S = g_sb;
    const double open = sbRowOpenness(r.rid);
    const m3e::Box hit{b.x, std::max(b.y, view.y), b.w, std::max(0.0, std::min(b.y + kSbRowH, view.y + view.h) - std::max(b.y, view.y))};
    SbControl& c = sbControl("row:" + r.rid, hit);
    c.ia.select.to(r.active ? 1 : 0);
    const double on = std::clamp(c.ia.select.value, 0.0, 1.0);
    const double tight = kSbRowInnerR + (kSbRowOuterR - kSbRowInnerR) * std::clamp(std::max(on, open), 0.0, 1.0);
    const double pressed = std::clamp(c.ia.morph.value, 0.0, 1.0);
    const double top = (first ? kSbRowOuterR : tight) * (1 - 0.4 * pressed), bottom = (last ? kSbRowOuterR : tight) * (1 - 0.4 * pressed);
    const m3e::Rgb fill = m3e::mix(role(app, "surface_container"), role(app, "primary_container"), on);
    const m3e::Rgb ink = m3e::mix(role(app, "on_surface"), role(app, "on_primary_container"), on);
    const m3e::Corners k{top, top, bottom, bottom};
    cv.fill(b, k, fill);
    cv.fill({b.x, b.y, b.w, kSbRowH}, k, ink, c.ia.layer());
    // The icon in a circle that turns primary when joined.
    const m3e::Box ic{b.x + 10, b.y + (kSbRowH - 40) / 2, 40, 40};
    cv.fill(ic, 20, m3e::mix(role(app, "surface_container_highest"), role(app, "primary"), on));
    sbIcon(cv, r.icon, ic.x + 10, ic.y + 10, 20, m3e::mix(role(app, "on_surface"), role(app, "on_primary"), on), r.active);
    const double tx = ic.x + ic.w + 12, tr = b.x + b.w - (r.lock && !r.active ? 40 : 16);
    cv.pushClip({tx, b.y, std::max(0.0, tr - tx), kSbRowH});
    const double cy = b.y + kSbRowH / 2;
    m3e::text(cv, L, r.title, {kSbText}, tx, cy - 9, ink);
    m3e::text(cv, L, r.sub, {kSbSmall}, tx, cy + 10, r.error ? role(app, "error") : ink, r.error ? 1 : 0.72);
    cv.popClip();
    if (m3e::textWidth(L, r.title, {kSbText}) > tr - tx || m3e::textWidth(L, r.sub, {kSbSmall}) > tr - tx)
        cv.gradientH({tr - 16, b.y + 4, 16, kSbRowH - 8}, tr - 16, tr, fill, 0, 1);
    if (r.lock && !r.active) sbIcon(cv, "lock", b.x + b.w - 16 - 18, cy - 9, 18, ink, false, 0.72);
    if (open > 0.01) {
        const m3e::Box more{b.x + 12, b.y + kSbRowH - 4, b.w - 24, kSbRowMore};
        cv.pushClip({b.x, b.y + kSbRowH - 4, b.w, std::max(0.0, b.h - kSbRowH + 4)});
        cv.pushLayer();
        sbPaintRowMore(cv, L, app, r, more, r.rid == S.rowOpen && sbTyping());
        cv.popLayer(std::clamp((open - 0.3) / 0.7, 0.0, 1.0));
        cv.popClip();
    }
}

// A small label over a group of rows.
void sbPaintLabel(m3e::Canvas& cv, PangoLayout* L, const App& app, const std::string& text, double x, double y) {
    m3e::text(cv, L, text, {kSbLabel}, x + 6, y + kSbLabelH / 2 + 2, role(app, "primary"));
}

// A calm empty state in the list's middle.
void sbPaintEmpty(m3e::Canvas& cv, PangoLayout* L, const App& app, const m3e::Box& list, const char* icon, const std::string& text) {
    const double cy = list.y + std::min(list.h / 2, 150.0);
    sbIcon(cv, icon, list.x + list.w / 2 - 28, cy - 44, 56, role(app, "outline"));
    const m3e::TextStyle ts{kSbEmpty};
    m3e::text(cv, L, text, ts, list.x + (list.w - m3e::textWidth(L, text, ts)) / 2, cy + 26, role(app, "outline"));
}

void sbPaintPage(m3e::Canvas& cv, PangoLayout* L, App& app, const m3e::Box& b, double now) {
    Sidebar& S = g_sb;
    const bool wifi = S.pageDrawn == SbPageWifi;
    const ControlCenter& C = app.cc;
    const CcRadioJobs& jobs = wifi ? app.wifiJobs : app.btJobs;
    if (S.page) sbControl("page:bg", b);  // (the page takes the clicks meant for what is under it)
    cv.fill(b, kSbBlockR, role(app, "surface_container_low"));
    // The header.
    sbIconButton(cv, app, "page:back", {b.x + 8, b.y + 12, kSbButton, kSbButton}, "arrow-left");
    const std::string state = ccPowerState(C, wifi);
    const bool available = state == "on" || state == "off";
    const bool radioOn = jobs.power.valid() ? jobs.wantOn : state == "on";
    const double sx = b.x + b.w - 14 - 52;
    sbSwitch(cv, app, "page:switch", sx, b.y + (kSbPageHeadH - 32) / 2, radioOn, available && !jobs.power.valid());
    const bool scanning = radioOn && !jobs.power.valid() && jobs.scan.valid();
    const m3e::Box scan{sx - 8 - kSbButton, b.y + 12, kSbButton, kSbButton};
    if (radioOn && !jobs.power.valid()) sbIconButton(cv, app, "page:scan", scan, "refresh");
    const double tx = b.x + 8 + kSbButton + 8, tw = scan.x - 4 - tx;
    std::string sub;
    if (!available) sub = i18n::tr("Not available");
    else if (jobs.power.valid()) sub = i18n::tr(jobs.wantOn ? "Turning on..." : "Turning off...");
    else if (!jobs.powerError.empty()) sub = i18n::tr(jobs.powerError.c_str());
    else if (!radioOn) sub = i18n::tr("Off");
    else if (scanning) sub = i18n::tr(wifi ? "Looking for networks..." : "Looking for devices...");
    else {
        const std::string joined = wifi ? C.wifiName : C.btName;
        sub = joined.empty() ? i18n::tr(wifi ? "Not connected" : "No device connected") : joined;
    }
    cv.pushClip({tx, b.y, std::max(0.0, tw), kSbPageHeadH});
    m3e::text(cv, L, i18n::tr(wifi ? "Wi-Fi" : "Bluetooth"), {kSbTitle}, tx, b.y + kSbPageHeadH / 2 - 9, role(app, "on_surface"));
    m3e::text(cv, L, sub, {kSbSmall}, tx, b.y + kSbPageHeadH / 2 + 13, role(app, "on_surface_variant"));
    cv.popClip();
    if (scanning) sbSweep(cv, app, {b.x + 16, b.y + kSbPageHeadH - 2, b.w - 32, 4}, now);
    // The list.
    const m3e::Box list{b.x + 6, b.y + kSbPageHeadH + 8, b.w - 12, b.h - kSbPageHeadH - 8 - 6};
    S.pageList = list;
    std::vector<SbRow> rows = radioOn && !jobs.power.valid() ? (wifi ? sbWifiRows(app) : sbBtRows(app)) : std::vector<SbRow>{};
    std::vector<SbRow> wired;
    if (wifi && !S.wired.empty()) wired.push_back({"wired", "settings_ethernet", S.wired, i18n::tr("Connected"), true});
    if (rows.empty() && wired.empty()) {
        S.pageMax = 0;
        if (!available) sbPaintEmpty(cv, L, app, list, wifi ? "wifi_off" : "bluetooth_disabled", i18n::tr(wifi ? "No Wi-Fi adapter" : "No Bluetooth adapter"));
        else if (!radioOn) sbPaintEmpty(cv, L, app, list, wifi ? "wifi_off" : "bluetooth_disabled", i18n::tr(wifi ? "Wi-Fi is off" : "Bluetooth is off"));
        else if (!scanning && !jobs.power.valid()) sbPaintEmpty(cv, L, app, list, wifi ? "wifi" : "bluetooth", i18n::tr(wifi ? "No networks found" : "No devices found"));
        return;
    }
    // The groups: wired, then the joined network or the connected devices, then the rest.
    struct Group { std::string label; std::vector<SbRow> rows; };
    std::vector<Group> groups;
    if (!wired.empty()) groups.push_back({i18n::tr("Ethernet"), wired});
    if (wifi) {
        if (!rows.empty()) groups.push_back({i18n::tr(wired.empty() ? "Networks" : "Wi-Fi networks"), rows});
    } else {
        Group mine{i18n::tr("Your devices"), {}}, near{i18n::tr("Nearby"), {}};
        for (const SbRow& r : rows) (r.opens ? mine : near).rows.push_back(r);
        if (!mine.rows.empty()) groups.push_back(mine);
        if (!near.rows.empty()) groups.push_back(near);
    }
    double total = 0;
    for (const Group& g : groups) {
        total += kSbLabelH;
        for (const SbRow& r : g.rows) total += sbRowHeight(r) + kSbRowGap;
        total += 8 - kSbRowGap;
    }
    S.pageMax = std::max(0.0, total - list.h);
    if (S.pageScroll.target > S.pageMax) S.pageScroll.to(S.pageMax);
    cv.pushClip(list, kSbRowOuterR);
    double y = list.y - S.pageScroll.value;
    for (const Group& g : groups) {
        if (y + kSbLabelH >= list.y && y <= list.y + list.h) sbPaintLabel(cv, L, app, g.label, list.x, y);
        y += kSbLabelH;
        for (size_t i = 0; i < g.rows.size(); i++) {
            const double h = sbRowHeight(g.rows[i]);
            if (y + h >= list.y && y <= list.y + list.h) sbPaintRow(cv, L, app, g.rows[i], {list.x, y, list.w, h}, i == 0, i + 1 == g.rows.size(), list);
            y += h + kSbRowGap;
        }
        y += 8 - kSbRowGap;
    }
    cv.popClip();
}

// The page's clicks (false: not one of its controls).
bool sbPageClick(App& app, const std::string& id) {
    Sidebar& S = g_sb;
    const bool wifi = S.pageDrawn == SbPageWifi;
    if (id == "page:bg") return true;
    if (id == "page:back") { sbClosePage(); return true; }
    if (id == "page:switch") { ccToggleRadio(app, wifi); S.rowOpen.clear(); return true; }
    if (id == "page:scan") { ccStartScan(app, wifi); return true; }
    if (id.rfind("row:", 0) == 0) {
        const std::string rid = id.substr(4);
        CcRadio& R = app.cc.radio;
        if (rid.rfind("ap:", 0) == 0) {
            const std::string ssid = rid.substr(3);
            const auto a = std::find_if(R.aps.begin(), R.aps.end(), [&](const CcAp& x) { return x.ssid == ssid; });
            if (a == R.aps.end()) return true;
            if (a->active || (a->secure && !a->saved)) { sbOpenRow(S.rowOpen == rid ? std::string() : rid); return true; }
            sbOpenRow({});
            S.rowError.clear();
            R.note.clear();
            netbtRun("wifi-connect", ssid.c_str());
        } else if (rid.rfind("dev:", 0) == 0) {
            const std::string mac = rid.substr(4);
            const auto d = std::find_if(R.devs.begin(), R.devs.end(), [&](const CcDev& x) { return x.mac == mac; });
            if (d == R.devs.end()) return true;
            if (d->state != "new") { sbOpenRow(S.rowOpen == rid ? std::string() : rid); return true; }
            S.rowError.clear();
            R.note.clear();
            netbtRun("bt-pair", mac.c_str());  // (the device must be in pairing mode)
        }
        return true;
    }
    if (id.rfind("act:", 0) != 0) return false;
    const size_t colon = id.find(':', 4);
    if (colon == std::string::npos) return true;
    const std::string what = id.substr(4, colon - 4), rid = id.substr(colon + 1);
    const bool ap = rid.rfind("ap:", 0) == 0;
    const std::string target = rid.substr(ap ? 3 : 4);
    if (what == "eye") { S.showPassword = !S.showPassword; return true; }
    if (app.cc.radio.actStatus == "busy") return true;
    S.rowError.clear();
    app.cc.radio.note.clear();
    if (what == "connect" && ap) {
        if (S.password.empty()) return true;
        ccWritePsk(S.password);
        netbtRun("wifi-password", target.c_str());
    } else if (what == "disconnect") netbtRun(ap ? "wifi-down" : "bt-disconnect", target.c_str());
    else if (what == "connect") netbtRun("bt-connect", target.c_str());
    else if (what == "forget") netbtRun("bt-forget", target.c_str());
    return true;
}

// The password field takes the keys while its row is open.
bool sbTyping() {
    const Sidebar& S = g_sb;
    return S.page == SbPageWifi && S.rowOpen.rfind("ap:", 0) == 0 && S.rowOpenH.target > 0;
}
bool sbOpenRowIsJoined(const App& app) {
    const std::string ssid = g_sb.rowOpen.size() > 3 ? g_sb.rowOpen.substr(3) : "";
    for (const CcAp& a : app.cc.radio.aps) if (a.ssid == ssid) return a.active;
    return false;
}

bool sbKey(App& app, uint32_t key) {
    constexpr uint32_t kEsc = 1, kBackspace = 14, kEnter = 28, kKpEnter = 96;
    Sidebar& S = g_sb;
    if (!S.wanted) return false;
    S.dirty = true;
    if (key == kEsc) {
        if (!S.rowOpen.empty()) sbOpenRow({});
        else if (S.page) sbClosePage();
        else bloomSidebarClose(app);
        return true;
    }
    if (!sbTyping() || sbOpenRowIsJoined(app) || !app.xkbState) return true;
    if (key == kEnter || key == kKpEnter) { sbPageClick(app, "act:connect:" + S.rowOpen); return true; }
    if (key == kBackspace) {
        if (xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) S.password.clear();
        else if (!S.password.empty()) {
            size_t n = S.password.size() - 1;
            while (n > 0 && (static_cast<unsigned char>(S.password[n]) & 0xC0) == 0x80) n--;  // a whole UTF-8 letter
            S.password.resize(n);
        }
        return true;
    }
    if (xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) return true;
    char buf[16];
    const int n = xkb_state_key_get_utf8(app.xkbState, key + 8, buf, sizeof buf);
    if (n > 0 && static_cast<unsigned char>(buf[0]) >= 0x20 && buf[0] != 0x7f && S.password.size() < 256) {
        S.password.append(buf, n);
        if (S.rowErrorFor == S.rowOpen) S.rowError.clear();
    }
    return true;
}

// The radios' jobs (cc.sh power, netbt.sh scan) and netbt.sh's lists and results, while the control center, which reads them when it is
// open, is closed: a job nobody collects would block the next switch for good.
void sbRadioTick(App& app, double now) {
    Sidebar& S = g_sb;
    if (app.cc.open()) return;
    for (bool wifi : {true, false}) {
        CcRadioJobs& jobs = wifi ? app.wifiJobs : app.btJobs;
        if (jobs.power.valid() && jobs.power.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const std::string reply = jobs.power.get();
            jobs.powerError = reply == "ok\n" ? "" : reply == "unconfirmed\n" ? "State unconfirmed" : "Toggle failed";
            ccReadStatus(app);
            S.nextList = 0;
            if (wifi && jobs.wantOn && reply == "ok\n" && S.page == SbPageWifi) ccStartScan(app, true);
            S.dirty = true;
        }
        if (!jobs.powerError.empty() && app.cc.stamp && ccPowerState(app.cc, wifi) == (jobs.wantOn ? "on" : "off")) { jobs.powerError.clear(); S.dirty = true; }
        if (jobs.scan.valid() && jobs.scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { jobs.scan.get(); S.dirty = true; }
    }
    if (!S.page) return;
    if (now >= S.nextList) {
        netbtRun("list");
        S.nextList = now + 5;
        if (S.page == SbPageWifi) {  // (the wired connection in use, shown above the networks)
            S.wired = app.netKind == "ethernet" ? cmdFirstLine("nmcli -t -f TYPE,STATE,CONNECTION device 2>/dev/null | awk -F: '$1==\"ethernet\" && $2==\"connected\" {print $3; exit}'") : "";
        }
    }
    CcRadio& R = app.cc.radio;
    const std::string actBefore = R.actId;
    if (ccRadioRead(app)) S.dirty = true;
    // A network that wants a password opens its row for it; what failed shows on its row; a success closes it.
    const std::string prefix = S.page == SbPageWifi ? "ap:" : "dev:";
    if (R.dialog == CcDlgWifiPassword) {
        const std::string rid = "ap:" + R.dlgTarget;
        ccDlgClose(R);
        if (S.page == SbPageWifi) sbOpenRow(rid);
    }
    if (!R.note.empty()) {
        S.rowError = R.note;
        S.rowErrorFor = prefix + R.actTarget;
        if (S.rowOpen == S.rowErrorFor) S.password.clear();
        R.note.clear();
    }
    if (R.actId != actBefore && R.actStatus == "ok" && S.rowOpen == prefix + R.actTarget) sbOpenRow({});
}

void sbBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kSbBuffer = {sbBufferRelease};

// Where the panel is on its surface at this frame: it slides in from the screen's edge.
m3e::Box sbPanelBox(double slide) {
    const Sidebar& S = g_sb;
    const double out = (1 - slide) * (kSbW + kSbRoom);
    return {kSbRoom + out, kSbRoom, kSbW, S.surfH - 2 * kSbRoom};
}

void drawSidebar(App& app) {
    Sidebar& S = g_sb;
    if (!S.surface || !S.configured || S.surfH <= 0) return;
    if (S.opening == SbOpening::WaitForFrame || (S.opening == SbOpening::WarmSecond && !S.target.ready())) return;
    const auto renderer = bloomRenderer();
    const double scale = S.scale.factor();
    const bool first = S.opening == SbOpening::Buffers;
    const bool second = S.opening == SbOpening::WarmSecond;
    bool rehearse = false;
    if ((first || second) && renderer == m3e::Backend::Gpu && !S.cpuOpeningFallback) {
        const auto start = std::chrono::steady_clock::now();
        const auto prepared = S.target.prepareGpu(S.surfW, S.surfH, scale);
        if (prepared == m3e::GpuPreparation::Pending && start - S.gpuOpeningSince < std::chrono::milliseconds(150)) return;
        rehearse = prepared == m3e::GpuPreparation::Ready;
        if (!rehearse) {
            S.target.release();
            S.cpuOpeningFallback = true;  // (do not switch backends in the middle of this opening)
        }
    }
    m3e::Canvas* c = S.target.begin(S.cpuOpeningFallback ? m3e::Backend::Cpu : renderer, S.surfW, S.surfH, scale, "bloom-sidebar");
    if (!c) return;
    c->clear();
    // Warm the full layout first, then the narrow clip used as the panel starts sliding in.
    const double warmProgress = second ? 0.05 : 1;
    const double fade = rehearse ? warmProgress : std::clamp(S.fade.value, 0.0, 1.0);
    const m3e::Box P = sbPanelBox(rehearse ? warmProgress : S.slide.value);
    // Elevation: a soft shadow, the panel floats over the desktop.
    for (int i = 8; i >= 1; i--) c->fill({P.x - i, P.y - i + 3, P.w + 2 * i, P.h + 2 * i}, kSbRadius + i, {0, 0, 0}, 0.022 * fade);
    c->fill(P, kSbRadius, role(app, "background"), 0.98 * fade + 0.02);
    c->pushClip(P, kSbRadius);
    c->pushLayer();
    PangoLayout* L = c->createLayout();
    for (auto& [id, ctl] : S.controls) ctl.seen = false;
    S.order.clear();
    const double x = P.x + kSbPad, w = P.w - 2 * kSbPad;
    double y = P.y + kSbPad;
    sbPaintBanner(*c, L, app, {x, y, w, kSbBannerH});
    y += kSbBannerH + kSbPad;
    // Below the banner: the main view, or a page sliding in over it (each moves a little and fades, the way M3's shared axis does).
    const double pin = std::clamp(S.pageIn.value, 0.0, 1.0), bottom = P.y + P.h - kSbPad;
    const m3e::Box below{P.x, y, P.w, P.y + P.h - y};
    if (pin < 1 || !S.pageDrawn) {
        const bool layer = pin > 0;
        if (layer) { c->pushClip(below); c->pushLayer(); }
        double my = y;
        const double th = sbPaintToggles(*c, L, app, x, my, w);
        if (th > 0) my += th + kSbPad;
        const double sh = sbPaintSliders(*c, L, app, x, my, w);
        if (sh > 0) my += sh + kSbPad;
        sbPaintNotifications(*c, L, app, {x, my, w, std::max(160.0, bottom - my)});
        if (layer) { c->popLayer(1 - pin, {1, 0, 0, -40 * pin, 0}); c->popClip(); }
    }
    if (pin > 0 && S.pageDrawn) {
        const bool layer = pin < 1;
        if (layer) { c->pushClip(below); c->pushLayer(); }
        sbPaintPage(*c, L, app, {x, y, w, bottom - y}, bloomSeconds(std::chrono::steady_clock::now()));
        if (layer) { c->popLayer(std::clamp(pin, 0.0, 1.0), {1, 0, 0, 40 * (1 - pin), 0}); c->popClip(); }
    }
    g_object_unref(L);
    c->popLayer(std::clamp((fade - 0.3) / 0.7, 0.0, 1.0));  // (the content follows the container in)
    c->popClip();
    for (auto it = S.controls.begin(); it != S.controls.end();) it = it->second.seen ? std::next(it) : S.controls.erase(it);
    // Both initial GPU commits stay transparent and non-interactive; their cold work must not advance the springs.
    if (rehearse) c->clear();
    wl_region* region = wl_compositor_create_region(app.compositor);
    if (S.wanted && !rehearse) wl_region_add(region, static_cast<int>(P.x), static_cast<int>(P.y), static_cast<int>(P.w), static_cast<int>(P.h));
    wl_surface_set_input_region(S.surface, region);
    wl_region_destroy(region);
    const bool presented = S.target.present(S.surface, S.scale, app.shm, &kSbBuffer);
    if (first || second) {
        S.opening = rehearse && presented ? (first ? SbOpening::WarmSecond : SbOpening::WaitForFrame) : SbOpening::None;
        if (S.opening == SbOpening::None) {
            S.slide.to(1);
            S.fade.to(1);
            S.clock.last = bloomSeconds(std::chrono::steady_clock::now());
        }
    }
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
    S.target.release();
    wl_surface_destroy(S.surface);
    if (S.banner) cairo_surface_destroy(S.banner);
    S.banner = nullptr;
    S.bannerFor.clear();
    S.surface = nullptr;
    S.layer = nullptr;
    S.configured = S.onPanel = S.grabbed = false;
    S.opening = SbOpening::None;
    S.cpuOpeningFallback = false;
    S.clock.rest();
    S.controls.clear();
    S.pressed.clear();
    S.slide.snap(0);
    S.fade.snap(0);
    S.page = S.pageDrawn = SbPageNone;
    S.pageIn.snap(0);
    S.rowOpen.clear();
    S.rowWas.clear();
    S.password.clear();
}

void bloomSidebarClose(App& app) {
    Sidebar& S = g_sb;
    if (!S.wanted) return;
    S.wanted = false;
    if (S.opening != SbOpening::None) { destroySidebar(app); return; }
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
    S.page = S.pageDrawn = SbPageNone;  // (it opens on the main view)
    S.pageIn.snap(0);
    S.rowOpen.clear();
    S.rowWas.clear();
    S.slide.spec = m3e::springs::defaultSpatial;
    sbRefreshStatus(app, bloomSeconds(std::chrono::steady_clock::now()));
    {  // the popups on screen go: the panel lists them
        std::vector<uint32_t> up;
        for (const auto& n : app.notifs) if (n.popup) up.push_back(n.id);
        for (uint32_t id : up) dismissNotif(app, id, 1);  // (1: as if expired, the app is not told it was closed)
    }
    if (S.surface) { S.slide.to(1); S.fade.to(1); drawSidebar(app); return; }  // (it was still leaving: it turns round)
    Bar* bar = sbBarFor(app, connector);
    if (!bar || !app.compositor || !app.layerShell) { S.wanted = false; return; }
    if (g_animEnabled && bloomRenderer() == m3e::Backend::Gpu) {
        S.opening = SbOpening::Buffers;
        S.gpuOpeningSince = std::chrono::steady_clock::now();
    } else { S.slide.to(1); S.fade.to(1); }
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
    else if (sbPageClick(app, id)) {}
    else if (sbNotifClick(app, id)) {}
    else if (id.rfind("icon:", 0) == 0) {
        const std::string type = id.substr(5);
        if (!(sbToggleState(app, type).wired && sbOpenPage(app, type))) sbToggleAct(app, type);  // (a wired tile's icon opens the page too)
    }
    else if (id.rfind("tile:", 0) == 0) {
        const std::string type = id.substr(5);
        const SbToggleState st = sbToggleState(app, type);
        // A wide tile with a page opens it from its name, the wired network tile from anywhere; the rest switches.
        const bool wide = [&] { for (const SbTile& t : sbTiles()) if (t.type == type) return t.size > 1; return false; }();
        if (st.page && (st.wired || wide) && sbOpenPage(app, type)) return;
        if (!st.available) return;
        sbToggleAct(app, type);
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
        if (button == 0x111 && pressed) {  // (a right click on a tile: its page, as a long press does on a phone)
            const std::string at = sbControlAt(S.px, S.py);
            const size_t colon = at.find(':');
            if ((at.rfind("tile:", 0) == 0 || at.rfind("icon:", 0) == 0) && sbOpenPage(app, at.substr(colon + 1))) drawSidebar(app);
        }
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
    if (S.opening != SbOpening::None && (S.opening != SbOpening::WaitForFrame || !S.target.ready())) {
        drawSidebar(app);
        timeoutMs = timeoutMs < 0 ? 8 : std::min(timeoutMs, 8);
        return;
    }
    if (S.opening == SbOpening::WaitForFrame) {
        S.opening = SbOpening::None;
        S.slide.to(1);
        S.fade.to(1);
    }
    const double t = bloomSeconds(now), dt = S.clock.tick(t);
    // The radios and the night light come from cc.sh (asked again every few seconds while the panel is open), the rest from the shell.
    if (S.wanted && t - S.lastStatus > 4) sbRefreshStatus(app, t);
    sbRadioTick(app, t);
    const std::string before = app.cc.wifi + app.cc.wifiName + app.cc.bt + app.cc.btName + app.cc.night + app.netKind;
    ccReadStatus(app);
    static size_t notifsSeen = 0;
    const bool statusChanged = before != app.cc.wifi + app.cc.wifiName + app.cc.bt + app.cc.btName + app.cc.night + app.netKind || notifsSeen != app.notifCount + app.notifs.size();
    notifsSeen = app.notifCount + app.notifs.size();
    bool moving = S.slide.step(dt);
    moving = S.fade.step(dt) || moving;
    for (auto& [id, c] : S.controls) moving = c.ia.step(dt) || moving;
    moving = S.notifScroll.step(dt) || moving;
    moving = S.pageIn.step(dt) || moving;
    moving = S.pageScroll.step(dt) || moving;
    moving = S.rowOpenH.step(dt) || moving;
    if (!S.rowWasH.step(dt) && !S.rowWas.empty()) S.rowWas.clear();
    else if (!S.rowWas.empty()) moving = true;
    if (!S.page && S.pageDrawn && !S.pageIn.moving() && S.pageIn.value <= 0.001) S.pageDrawn = SbPageNone;
    // (the scan's sweep moves while it runs)
    if (S.pageDrawn && (app.wifiJobs.scan.valid() || app.btJobs.scan.valid()) && S.pageIn.value > 0) moving = true;
    for (auto& [id, sp] : S.sliderShown) moving = sp.step(dt) || moving;
    if (!S.wanted && S.fade.value <= 0.002 && !S.fade.moving()) { destroySidebar(app); return; }
    // (a frame when the compositor wants one: once per refresh of the screen, and pointer moves, which come faster, wait for it)
    if ((moving || statusChanged || S.dirty || t - S.lastDraw > 1) && S.target.ready()) { S.lastDraw = t; S.dirty = false; drawSidebar(app); }
    const int wait = moving || S.dirty || S.pressed.rfind("slider:", 0) == 0 ? 8 : 500;
    timeoutMs = timeoutMs < 0 ? wait : std::min(timeoutMs, wait);
    if (!moving) S.clock.rest();
}

// One notch of the wheel over the panel: the notification list scrolls.
bool sbAxis(App& app, bool down) {
    Sidebar& S = g_sb;
    if (!S.onPanel) return false;
    if (S.page && S.pageList.contains(S.px, S.py)) {
        S.pageScroll.to(std::clamp(S.pageScroll.target + (down ? 72 : -72), 0.0, S.pageMax));
        S.dirty = true;
    } else if (!S.page && S.notifList.contains(S.px, S.py)) {
        S.notifScroll.to(std::clamp(S.notifScroll.target + (down ? 72 : -72), 0.0, S.notifMax));
        S.dirty = true;
    }
    return true;
}

// `bloom 'sidebar [open|close|toggle|wifi|bluetooth]'` (wifi, bluetooth: open on that page)
bool sbIpc(App& app, const std::string& cmd, std::string& reply) {
    if (cmd.rfind("sidebar", 0) != 0 || (cmd.size() > 7 && cmd[7] != ' ')) return false;
    const std::string a = cmd.size() > 8 ? cmd.substr(8) : "toggle";
    if (a == "open") bloomSidebarOpen(app);
    else if (a == "close") bloomSidebarClose(app);
    else if (a == "toggle") bloomSidebarToggle(app);
    else if (a == "wifi" || a == "bluetooth") { bloomSidebarOpen(app); sbOpenPage(app, a == "wifi" ? "network" : "bluetooth"); drawSidebar(app); }
    else { reply = "usage: sidebar [open|close|toggle|wifi|bluetooth]"; return true; }
    reply = g_sb.wanted ? "open" : "closed";
    return true;
}
