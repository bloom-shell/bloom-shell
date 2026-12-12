// The Wallpaper Engine panel: the installed wallpapers and the Steam Workshop side by side, with Wallpaper Engine's filters, a details pane,
// the wallpaper's own properties (colours, sliders, switches, choices), its zoom, and the frame used as its still. Workshop items are
// downloaded with steamcmd (scripts/bloom_workshop.py), so nothing goes through the Steam client. Opened from the selector's Wallpaper Engine
// category and with `bloom 'workshop'`. The data and the engine are bloom_wall.inc. Built on src/m3e/m3e.h (docs/design.md).
// Part of main.cpp: included at the end.

namespace ws {
using bloomjson::Value;
using wl::Item;
using wl::Prop;

constexpr double kRoom = 24;       // around the panel, for its shadow
constexpr double kRadius = m3e::corner::xl;
constexpr double kPad = 16;
constexpr double kHeaderH = 56;
constexpr double kChipH = 32;
constexpr double kDetailW = 400;
constexpr double kSideW = 272;
constexpr double kCardMinW = 220;
constexpr double kGap = 12;
constexpr int kThumbW = 480, kThumbH = 270, kHeroW = 960, kHeroH = 540, kFrameW = 320, kFrameH = 180;

struct Control {
    m3e::Box box;
    m3e::Interaction ia;
    bool seen = false;
};

struct Panel {
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    hidpi::PopupRender rendering;  // (three buffers painted again in turn, one frame at a time as the compositor asks)
    bool configured = false, wanted = false, onPanel = false, grabbed = false;
    int surfW = 0, surfH = 0;
    std::string connector;
    m3e::Spring show{m3e::springs::defaultSpatial}, fade{m3e::springs::defaultEffects};
    m3e::FrameClock clock;
    double px = -1, py = -1;
    std::map<std::string, Control> controls;
    std::vector<std::string> order;
    std::string pressed;
    bool dirty = false, animating = false;
    double lastDraw = 0;

    int tab = 0;  // 0: installed, 1: Workshop
    std::string query;
    double queryAt = 0;  // the Workshop is asked this long after the last key
    // The filters of the side column, named after Wallpaper Engine's own tags; one set for both sources.
    std::string libSort = "added";
    wl::Query q;
    std::string type, rating, source, resolution;  // one each ("": any)
    std::set<std::string> genres, features;        // all of them
    bool supportedOnly = true;
    bool settingsOpen = false;  // the side column shows the engine's settings instead
    std::map<std::string, double> dragged;  // a settings slider while it is dragged (saved on release)
    std::string selected;  // library: the path; Workshop: the id
    m3e::Spring gridScroll{m3e::SpringSpec{1.0, 600}}, detailScroll{m3e::SpringSpec{1.0, 600}}, sideScroll{m3e::SpringSpec{1.0, 600}};
    double gridMax = 0, detailMax = 0, sideMax = 0;
    m3e::Box gridBox, detailBox, sideBox;
    std::string colorOpen;  // the colour property whose sliders are open
    std::string armed;      // a button that asks for a second press (remove)
    bool searched = false;
    bool engine = true;  // bloom-wall is installed (engineInstalled; looked for again each time the panel opens)
} P;

// bloom-wall, as scripts/bloom_wall.py finds it: the command of wallEngine, else `bloom-wall` on PATH.
bool engineInstalled() {
    const auto runnable = [](const std::string& cmd) {
        if (cmd.empty()) return false;
        if (cmd.find('/') != std::string::npos) return access(cmd.c_str(), X_OK) == 0;
        const char* path = getenv("PATH");
        std::stringstream dirs(path ? path : "");
        for (std::string dir; std::getline(dirs, dir, ':');)
            if (!dir.empty() && access((dir + "/" + cmd).c_str(), X_OK) == 0) return true;
        return false;
    };
    std::string configured = bloomGet("wallEngine");
    configured.erase(0, configured.find_first_not_of(" \t"));
    configured.erase(configured.find_last_not_of(" \t") + 1);
    return runnable(expandHome(configured)) || runnable("bloom-wall");
}
constexpr const char* kEnginePage = "https://github.com/NEDOSTUPN0/bloom-wall";

// The way in from the wallpaper selector (M3 container transform): the selector's card grows into the panel's, and its parts travel to
// the panel's parts that take their place (the category rail to the filters, the search to the header, the "Now using" card to the
// details, the tiles to the grid), the old content fading out as the new fades in. The back arrow plays it backwards into the selector.
struct Morph {
    cairo_surface_t* snap = nullptr;  // the selector's last frame (its card, in its own coordinates)
    bool wanted = false;              // the selector is asked for that frame (bloomSelectorFrame)
    int dir = 0;                      // 1: growing into the panel, -1: going back to the selector, 0: still
    bool back = false;                // the selector is reopened at the end; the panel goes once it shows
    double t0 = 0;
    std::string connector, selCat;    // the selector's screen and the category it showed
    m3e::Spring box{m3e::springs::defaultSpatial};
    m3e::Spring part[4] = {m3e::Spring{m3e::springs::defaultSpatial}, m3e::Spring{m3e::springs::defaultSpatial},
                           m3e::Spring{m3e::springs::defaultSpatial}, m3e::Spring{m3e::springs::defaultSpatial}};
    m3e::Box dst[4];                  // the panel's parts as last painted: side column, header, details, grid
    cairo_surface_t* content = nullptr;  // the panel's content, painted once for the way (paintContent)
    size_t contentImages = 0;            // the pictures it had (painted again, at most every 0.1 s, as more arrive)
    double contentAt = 0;
} M;
constexpr double kMorphDelay[4] = {0.03, 0.0, 0.09, 0.06};  // (header first, then filters, grid, details; the other way round going back)

void morphContentDrop() {
    if (M.content) cairo_surface_destroy(M.content);
    M.content = nullptr;
}
void morphDrop() {
    if (M.snap) cairo_surface_destroy(M.snap);
    M.snap = nullptr;
    morphContentDrop();
    M.dir = 0;
    M.back = M.wanted = false;
}

const std::vector<std::string> kGenres = {"Abstract", "Animal", "Anime", "Cartoon", "CGI", "Cyberpunk", "Fantasy", "Game", "Girls", "Guys",
                                          "Landscape", "Medieval", "Memes", "MMD", "Music", "Nature", "Pixel art", "Relaxing", "Retro",
                                          "Sci-Fi", "Sports", "Technology", "Television", "Vehicle", "Unspecified"};
const std::vector<std::string> kFeatures = {"Audio responsive", "Customizable", "3D", "Video Texture", "Media Integration", "Puppet Warp", "HDR", "Approved"};
const std::vector<std::string> kResolutions = {"1920 x 1080", "2560 x 1440", "3840 x 2160", "Ultrawide 2560 x 1080", "Ultrawide 3440 x 1440",
                                               "Dual 3840 x 1080", "Portrait 1080 x 1920", "Dynamic resolution"};
const std::vector<std::string> kRatings = {"Everyone", "Questionable", "Mature"};
struct TypeSpec { const char* value; const char* label; const char* icon; };
const TypeSpec kTypes[] = {{"Scene", "Scene", "layers"}, {"Video", "Video", "video-frame"}, {"Web", "Web", "global"}, {"Application", "Application", "apps"}};

Control& ctl(const std::string& id, const m3e::Box& box) {
    Control& c = P.controls[id];
    c.box = box;
    c.seen = true;
    P.order.push_back(id);
    return c;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// What is listed

// The animated wallpaper playing, when it is a video outside the library (its frames can be picked here too).
Item g_currentVideo;
const Item* currentVideo() {
    const std::string cur = wl::g.current;
    if (cur.empty() || wl::isProject(cur) || wl::libraryItem(cur)) return nullptr;
    if (g_currentVideo.path != cur) {
        g_currentVideo = Item{};
        g_currentVideo.id = g_currentVideo.path = cur;
        g_currentVideo.source = "video";
        g_currentVideo.title = baseName(cur, false);
        g_currentVideo.type = "video";
        g_currentVideo.supported = true;
        g_currentVideo.preview = thumbCachePath(cur);
    }
    return &g_currentVideo;
}

std::string itemKey(const Item& it) { return it.source == "online" ? it.id : it.path; }

bool matches(const Item& it, const std::string& q) {
    if (q.empty()) return true;
    if (wl::lower(it.title).find(q) != std::string::npos || wl::lower(it.author).find(q) != std::string::npos) return true;
    for (const auto& t : it.tags) if (wl::lower(t).find(q) != std::string::npos) return true;
    return false;
}

std::vector<const Item*> items() {
    std::vector<const Item*> out;
    if (P.tab == 1) {
        for (const Item& it : wl::g.results) out.push_back(&it);
        return out;
    }
    const std::string q = wl::lower(P.query);
    const bool mature = bloomGet("wallMature") == "1";
    auto hasAll = [](const Item& it, const std::set<std::string>& wanted) {
        for (const auto& w : wanted) {
            const std::string lw = wl::lower(w);
            if (std::none_of(it.tags.begin(), it.tags.end(), [&](const std::string& t) { return wl::lower(t) == lw; })) return false;
        }
        return true;
    };
    if (const Item* v = currentVideo(); v && matches(*v, q) && P.type.empty() && P.source.empty()) out.push_back(v);
    for (const Item& it : wl::g.library) {
        if (P.supportedOnly && !it.supported) continue;
        if (!P.type.empty() && it.type != wl::lower(P.type)) continue;
        if (!P.rating.empty() ? it.rating != P.rating : !mature && it.rating != "Everyone") continue;
        if (!P.source.empty() && it.source != P.source && !(P.source == "workshop" && it.source == "steamcmd")) continue;
        if (!hasAll(it, P.genres) || !hasAll(it, P.features)) continue;
        if (!matches(it, q)) continue;
        out.push_back(&it);
    }
    const bool hasCurrent = !out.empty() && out[0] == currentVideo();
    std::stable_sort(out.begin() + (hasCurrent ? 1 : 0), out.end(), [](const Item* a, const Item* b) {
        if (P.libSort == "name") return strcasecmp(a->title.c_str(), b->title.c_str()) < 0;
        if (P.libSort == "size") return a->size > b->size;
        if (P.libSort == "type") return a->type != b->type ? a->type < b->type : a->added > b->added;
        return a->added > b->added;
    });
    return out;
}

const Item* selectedItem() {
    if (P.selected.empty()) return nullptr;
    if (P.tab == 1) {
        for (const Item& it : wl::g.results) if (it.id == P.selected) return &it;
        return nullptr;
    }
    if (const Item* v = currentVideo(); v && v->path == P.selected) return v;
    return wl::libraryItem(P.selected);
}

// The copy on disk of what is shown: the item itself, or the installed copy of a Workshop result.
const Item* onDisk(const Item& it) { return it.source == "online" ? wl::findInstalled(it.id) : &it; }

bool isCurrent(const Item& it) {
    const Item* d = onDisk(it);
    return d && !d->path.empty() && d->path == wl::g.current;
}

void startSearch(int page = 1) {
    wl::Query q = P.q;
    q.text = P.query;
    q.page = page;
    q.tags.clear();
    for (const std::string* one : {&P.type, &P.rating, &P.resolution}) if (!one->empty()) q.tags.push_back(*one);
    q.tags.insert(q.tags.end(), P.genres.begin(), P.genres.end());
    q.tags.insert(q.tags.end(), P.features.begin(), P.features.end());
    q.mature = !P.rating.empty() || bloomGet("wallMature") == "1";
    wl::search(q);
    P.searched = true;
    if (page == 1) P.gridScroll.snap(0);
}

std::string sizeText(double bytes) {
    char b[32];
    if (bytes >= 1e9) std::snprintf(b, sizeof b, "%.1f GB", bytes / 1e9);
    else if (bytes >= 1e6) std::snprintf(b, sizeof b, "%.0f MB", bytes / 1e6);
    else if (bytes >= 1e3) std::snprintf(b, sizeof b, "%.0f KB", bytes / 1e3);
    else return "";
    return b;
}

std::string countText(double n) {
    char b[32];
    if (n >= 1e6) std::snprintf(b, sizeof b, "%.1fM", n / 1e6);
    else if (n >= 1e3) std::snprintf(b, sizeof b, "%.1fk", n / 1e3);
    else std::snprintf(b, sizeof b, "%.0f", n);
    return b;
}

std::string typeName(const std::string& t) {
    if (t == "scene") return i18n::tr("Scene");
    if (t == "video") return i18n::tr("Video");
    if (t == "web") return i18n::tr("Web");
    if (t == "application") return i18n::tr("Application");
    return t;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Drawing helpers

m3e::Rgb R(const App& app, const char* name) { return role(app, name); }

// One line of text, cut with an ellipsis at maxW. Returns the width drawn.
double line(cairo_t* cr, PangoLayout* L, const std::string& s, const m3e::TypeRole& role, double x, double cy, double maxW, const m3e::Rgb& c, double alpha = 1) {
    m3e::setText(L, s, {role});
    if (maxW > 0) {
        pango_layout_set_width(L, static_cast<int>(maxW * PANGO_SCALE));
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
    }
    int w = 0, h = 0;
    pango_layout_get_pixel_size(L, &w, &h);
    m3e::source(cr, c, alpha);
    m3e::showLayout(cr, L, x, cy - h / 2.0);
    pango_layout_set_width(L, -1);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_attributes(L, nullptr);
    return w;
}

// Wrapped text (`lines` < 0: all of it); its height.
double wrapped(cairo_t* cr, PangoLayout* L, const std::string& s, const m3e::TypeRole& role, double x, double y, double w, int lines, const m3e::Rgb& c, bool paint) {
    m3e::setText(L, s, {role});
    pango_layout_set_width(L, static_cast<int>(std::max(1.0, w) * PANGO_SCALE));
    pango_layout_set_wrap(L, PANGO_WRAP_WORD_CHAR);
    if (lines > 0) {
        pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_END);
        pango_layout_set_height(L, -lines);
    }
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(L, &pw, &ph);
    if (paint) {
        m3e::source(cr, c);
        m3e::showLayout(cr, L, x, y);
    }
    pango_layout_set_width(L, -1);
    pango_layout_set_height(L, -1);
    pango_layout_set_ellipsize(L, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_attributes(L, nullptr);
    return ph;
}

double labelWidth(PangoLayout* L, const std::string& s, const m3e::TypeRole& role) { return m3e::textWidth(L, s, {role}); }

// A picture covering `b` with rounded corners (a placeholder tone while it is being read).
void cover(cairo_t* cr, const App& app, cairo_surface_t* img, const m3e::Box& b, double radius, double alpha = 1) {
    if (!img) {
        m3e::fill(cr, b, radius, R(app, "surface_container_highest"), alpha);
        return;
    }
    const double iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img);
    if (iw <= 0 || ih <= 0) return;
    const double s = std::max(b.w / iw, b.h / ih);
    cairo_save(cr);
    m3e::path(cr, b, radius);
    cairo_clip(cr);
    cairo_translate(cr, b.x + (b.w - iw * s) / 2, b.y + (b.h - ih * s) / 2);
    cairo_scale(cr, s, s);
    cairo_set_source_surface(cr, img, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint_with_alpha(cr, alpha);
    cairo_restore(cr);
}

// M3's circular indeterminate indicator: an arc that grows and shrinks while it turns.
void spinner(cairo_t* cr, double cx, double cy, double r, const m3e::Rgb& c, double width = 4) {
    const double t = bloomSeconds(std::chrono::steady_clock::now());
    const double head = std::fmod(t * 1.4, 1.0), sweep = 0.1 + 0.6 * (0.5 - 0.5 * std::cos(t * 2.4));
    const double a0 = t * 4.2 + head * 2 * M_PI;
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, r, a0, a0 + sweep * 2 * M_PI);
    cairo_set_line_width(cr, width);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    m3e::source(cr, c);
    cairo_stroke(cr);
    P.animating = true;
}

// Buttons (M3 Expressive, size S: 40 high, corners full, squarer while pressed). kind: 0 filled, 1 tonal, 2 outlined, 3 text.
double button(cairo_t* cr, PangoLayout* L, const App& app, const std::string& id, double x, double y, const std::string& text, const char* icon, int kind, bool enabled = true) {
    const double h = m3e::size::buttonS, iconW = icon ? 20 + 8 : 0;
    const double w = 16 + iconW + labelWidth(L, text, m3e::type::labelLarge) + 16;
    Control& c = ctl(enabled ? id : "", {x, y, w, h});
    const double radius = c.ia.corner(h, 8);
    const char* fillRole = kind == 0 ? "primary" : kind == 1 ? "secondary_container" : "surface";
    const char* inkRole = kind == 0 ? "on_primary" : kind == 1 ? "on_secondary_container" : kind == 2 ? "on_surface_variant" : "primary";
    const double alpha = enabled ? 1 : m3e::state::disabledContent;
    if (kind <= 1) m3e::fill(cr, {x, y, w, h}, radius, enabled ? R(app, fillRole) : R(app, "on_surface"), enabled ? 1 : m3e::state::disabledContainer);
    if (kind == 2) {
        m3e::path(cr, {x + 0.5, y + 0.5, w - 1, h - 1}, radius);
        m3e::source(cr, R(app, "outline_variant"));
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    const m3e::Rgb ink = enabled ? R(app, inkRole) : R(app, "on_surface");
    if (enabled) m3e::fill(cr, {x, y, w, h}, radius, ink, c.ia.layer());
    double tx = x + 16;
    if (icon) {
        drawIcon(cr, icon, tx, y + (h - 20) / 2, 20, toColor(ink), kind == 0);
        tx += iconW;
    }
    m3e::text(cr, L, text, {m3e::type::labelLarge}, tx, y + h / 2, ink, alpha);
    return w;
}

void iconButton(cairo_t* cr, const App& app, const std::string& id, const m3e::Box& b, const char* icon, const char* inkRole = "on_surface_variant", const char* fillRole = nullptr) {
    Control& c = ctl(id, b);
    const double radius = c.ia.corner(b.h, 8);
    if (fillRole) m3e::fill(cr, b, radius, R(app, fillRole));
    m3e::fill(cr, b, radius, R(app, inkRole), c.ia.layer());
    drawIcon(cr, icon, b.x + (b.w - 20) / 2, b.y + (b.h - 20) / 2, 20, toColor(R(app, inkRole)));
}

// A filter chip: 32 high, small corners; selected it is filled and shows a check.
double chip(cairo_t* cr, PangoLayout* L, const App& app, const std::string& id, double x, double y, const std::string& text, bool selected, bool measureOnly = false) {
    const double tw = labelWidth(L, text, m3e::type::labelLarge);
    const double w = (selected ? 8 + 18 + 8 : 16) + tw + 16;
    if (measureOnly) return w;
    Control& c = ctl(id, {x, y, w, kChipH});
    c.ia.select.to(selected ? 1 : 0);
    const double sel = std::clamp(c.ia.select.value, 0.0, 1.0);
    const m3e::Box b{x, y, w, kChipH};
    const double radius = m3e::corner::s + (m3e::corner::m - m3e::corner::s) * c.ia.morph.value;
    if (sel > 0) m3e::fill(cr, b, radius, R(app, "secondary_container"), sel);
    if (sel < 1) {
        m3e::path(cr, {x + 0.5, y + 0.5, w - 1, kChipH - 1}, radius);
        m3e::source(cr, R(app, "outline_variant"), 1 - sel);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    const m3e::Rgb ink = m3e::mix(R(app, "on_surface_variant"), R(app, "on_secondary_container"), sel);
    m3e::fill(cr, b, radius, ink, c.ia.layer());
    double tx = x + 16;
    if (selected) {
        drawIcon(cr, "check", x + 8, y + (kChipH - 18) / 2, 18, toColor(ink));
        tx = x + 8 + 18 + 8;
    }
    m3e::text(cr, L, text, {m3e::type::labelLarge}, tx, y + kChipH / 2, ink);
    return w;
}

// M3's switch: 52 x 32; the handle grows from 16 to 24 when on, to 28 while pressed.
void toggleSwitch(cairo_t* cr, const App& app, const std::string& id, double x, double y, bool on) {
    constexpr double w = 52, h = 32;
    Control& c = ctl(id, {x - 4, y - 4, w + 8, h + 8});
    c.ia.select.to(on ? 1 : 0);
    const double t = std::clamp(c.ia.select.value, 0.0, 1.0);
    const m3e::Box track{x, y, w, h};
    m3e::fill(cr, track, h / 2, m3e::mix(R(app, "surface_container_highest"), R(app, "primary"), t));
    if (t < 1) {
        m3e::path(cr, {x + 1, y + 1, w - 2, h - 2}, h / 2 - 1);
        m3e::source(cr, R(app, "outline"), 1 - t);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
    }
    const double d = c.ia.press.value > 0.01 ? 16 + (28 - 16) * std::max(t, c.ia.press.value) : 16 + 8 * t;
    const double cx = x + 16 + (w - 32) * t, cy = y + h / 2;
    m3e::fill(cr, {cx - 20, cy - 20, 40, 40}, 20, R(app, on ? "primary" : "on_surface"), c.ia.layer());
    m3e::fill(cr, {cx - d / 2, cy - d / 2, d, d}, d / 2, m3e::mix(R(app, "outline"), R(app, "on_primary"), t));
}

// M3 Expressive's slider (size XS): a 16 px track split by the 4 px handle, a gap on each side of it.
void slider(cairo_t* cr, const App& app, const std::string& id, const m3e::Box& b, double frac) {
    constexpr double track = 16, handleH = 44, gap = 6;
    Control& c = ctl(id, {b.x, b.y + (b.h - handleH) / 2, b.w, handleH});
    frac = std::clamp(frac, 0.0, 1.0);
    const double handleW = 4 - 2 * std::clamp(c.ia.morph.value, 0.0, 1.0);
    const double hx = b.x + handleW / 2 + frac * (b.w - handleW), cy = b.y + b.h / 2;
    const double aw = hx - gap - b.x;
    if (aw > 1) {
        m3e::path(cr, {b.x, cy - track / 2, aw, track}, 8, 2, 2, 8);
        m3e::source(cr, R(app, "primary"));
        cairo_fill(cr);
    }
    const double rx = hx + gap, rw = b.x + b.w - rx;
    if (rw > 1) {
        m3e::path(cr, {rx, cy - track / 2, rw, track}, 2, 8, 8, 2);
        m3e::source(cr, R(app, "secondary_container"));
        cairo_fill(cr);
        if (rw > 12) m3e::fill(cr, {b.x + b.w - 6 - 2, cy - 2, 4, 4}, 2, R(app, "primary"));
    }
    m3e::fill(cr, {hx - handleW / 2, cy - handleH / 2, handleW, handleH}, handleW / 2, R(app, "primary"));
}

// The fraction a slider's box gives for the pointer's x.
double sliderFrac(const std::string& id, double x) {
    const auto it = P.controls.find(id);
    if (it == P.controls.end()) return 0;
    const m3e::Box& b = it->second.box;
    return std::clamp((x - b.x) / std::max(1.0, b.w), 0.0, 1.0);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The header and the filters

m3e::Box panelBox() { return {kRoom, kRoom, P.surfW - 2.0 * kRoom, P.surfH - 2.0 * kRoom}; }

void paintHeader(cairo_t* cr, PangoLayout* L, const App& app, const m3e::Box& b) {
    // The two sources: a connected button group (the selected one full round, the inner corners of the rest small).
    const std::string names[2] = {i18n::tr("Installed"), i18n::tr("Workshop")};
    const char* icons[2] = {"wallpaper", "global"};
    double x = b.x;
    const double h = 40, y = b.y + (b.h - h) / 2;
    if (M.snap) {  // (opened from the selector: back into it)
        iconButton(cr, app, "morph:back", {x - 8, y, 40, 40}, "arrow-left", "on_surface");
        x += 40;
    }
    if (!P.engine) {  // (nothing to search or switch between)
        line(cr, L, i18n::tr("Wallpaper Engine"), m3e::type::titleLarge, x + 8, b.y + b.h / 2, b.w / 2, R(app, "on_surface"));
        iconButton(cr, app, "close", {b.x + b.w - 48, y, 40, 40}, "close");
        return;
    }
    for (int i = 0; i < 2; i++) {
        const double w = 16 + 20 + 8 + labelWidth(L, names[i], m3e::type::labelLarge) + 16;
        Control& c = ctl("tab:" + std::to_string(i), {x, y, w, h});
        c.ia.select.to(P.tab == i ? 1 : 0);
        const double sel = std::clamp(c.ia.select.value, 0.0, 1.0);
        const double inner = 8 + (h / 2 - 8) * sel - 4 * c.ia.morph.value;
        const double outer = h / 2;
        const double tl = i == 0 ? outer : inner, bl = tl, tr = i == 1 ? outer : inner, br = tr;
        m3e::path(cr, {x, y, w, h}, tl, tr, br, bl);
        m3e::source(cr, m3e::mix(R(app, "surface_container_highest"), R(app, "secondary"), sel));
        cairo_fill(cr);
        const m3e::Rgb ink = m3e::mix(R(app, "on_surface_variant"), R(app, "on_secondary"), sel);
        m3e::path(cr, {x, y, w, h}, tl, tr, br, bl);
        m3e::source(cr, ink, c.ia.layer());
        cairo_fill(cr);
        drawIcon(cr, icons[i], x + 16, y + (h - 20) / 2, 20, toColor(ink), P.tab == i);
        m3e::text(cr, L, names[i], {m3e::type::labelLarge}, x + 16 + 28, y + h / 2, ink);
        x += w + 2;
    }
    // The search field.
    const double right = b.x + b.w - 3 * 48;
    const double fx = x + 16, fw = std::min(560.0, right - 16 - fx), fh = 48, fy = b.y + (b.h - fh) / 2;
    Control& f = ctl("field", {fx, fy, fw, fh});
    m3e::fill(cr, f.box, fh / 2, R(app, "surface_container_high"));
    m3e::fill(cr, f.box, fh / 2, R(app, "on_surface"), f.ia.layer());
    drawIcon(cr, "search", fx + 16, fy + (fh - 24) / 2, 24, toColor(R(app, "on_surface_variant")));
    const double tx = fx + 16 + 24 + 12, tw = fw - (tx - fx) - 16;
    if (P.query.empty()) {
        line(cr, L, i18n::tr(P.tab == 1 ? "Search the Workshop" : "Search your wallpapers"), m3e::type::bodyLarge, tx, fy + fh / 2, tw, R(app, "on_surface_variant"));
        m3e::fill(cr, {tx, fy + 14, 2, fh - 28}, 1, R(app, "primary"));
    } else {
        const double w = line(cr, L, P.query, m3e::type::bodyLarge, tx, fy + fh / 2, tw, R(app, "on_surface"));
        m3e::fill(cr, {tx + std::min(w, tw) + 1, fy + 14, 2, fh - 28}, 1, R(app, "primary"));
        iconButton(cr, app, "clear", {fx + fw - 4 - 40, fy + 4, 40, 40}, "close");
    }
    iconButton(cr, app, "side:settings", {b.x + b.w - 3 * 48, b.y + (b.h - 40) / 2, 40, 40}, "tuning-2", P.settingsOpen ? "on_secondary_container" : "on_surface_variant",
               P.settingsOpen ? "secondary_container" : nullptr);
    iconButton(cr, app, "refresh", {b.x + b.w - 2 * 48, b.y + (b.h - 40) / 2, 40, 40}, "refresh");
    iconButton(cr, app, "close", {b.x + b.w - 48, b.y + (b.h - 40) / 2, 40, 40}, "close");
}

std::string numberText(double v, int precision);

// Chips that wrap onto as many lines as they need; returns the height.
struct ChipSpec {
    std::string id, text;
    bool selected;
    const char* icon = nullptr;
};

double chipFlow(cairo_t* cr, PangoLayout* L, const App& app, double x, double y, double w, const std::vector<ChipSpec>& chips) {
    double cx = x, cy = y;
    for (const ChipSpec& c : chips) {
        const double cw = chip(cr, L, app, c.id, 0, 0, c.text, c.selected || c.icon, true);
        if (cx + cw > x + w && cx > x) { cx = x; cy += kChipH + 6; }
        if (c.icon && !c.selected) {  // (an unselected chip with an icon: the icon where the check goes)
            Control& k = ctl(c.id, {cx, cy, cw, kChipH});
            k.ia.select.to(0);
            const double radius = m3e::corner::s + (m3e::corner::m - m3e::corner::s) * k.ia.morph.value;
            m3e::path(cr, {cx + 0.5, cy + 0.5, cw - 1, kChipH - 1}, radius);
            m3e::source(cr, R(app, "outline_variant"));
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            m3e::fill(cr, k.box, radius, R(app, "on_surface_variant"), k.ia.layer());
            drawIcon(cr, c.icon, cx + 8, cy + (kChipH - 18) / 2, 18, toColor(R(app, "on_surface_variant")));
            m3e::text(cr, L, c.text, {m3e::type::labelLarge}, cx + 34, cy + kChipH / 2, R(app, "on_surface_variant"));
        } else chip(cr, L, app, c.id, cx, cy, c.text, c.selected);
        cx += cw + 6;
    }
    return cy + kChipH - y;
}

// A section's name in the side column.
double sideHeader(cairo_t* cr, PangoLayout* L, const App& app, const std::string& text, double x, double y) {
    line(cr, L, text, m3e::type::labelLarge, x, y + 22, 0, R(app, "on_surface_variant"));
    return 34;
}

// A switch with its label, the width of the column; its height.
double switchRow(cairo_t* cr, PangoLayout* L, const App& app, const std::string& id, const std::string& text, bool on, double x, double y, double w) {
    const double th = wrapped(cr, L, text, m3e::type::bodyMedium, x, y + 6, w - 64, 3, R(app, "on_surface"), false);
    const double h = std::max(44.0, th + 12);
    wrapped(cr, L, text, m3e::type::bodyMedium, x, y + (h - th) / 2, w - 64, 3, R(app, "on_surface"), true);
    toggleSwitch(cr, app, id, x + w - 52, y + (h - 32) / 2, on);
    return h;
}

int activeFilters() {
    return (P.type.empty() ? 0 : 1) + (P.rating.empty() ? 0 : 1) + (P.source.empty() || P.tab == 1 ? 0 : 1) + (P.resolution.empty() || P.tab == 0 ? 0 : 1) +
           static_cast<int>(P.genres.size() + P.features.size());
}

// The engine's settings as the side column shows them (a dragged slider shows its value until it is let go and saved).
double settingValue(const std::string& key, double fallback) {
    if (auto d = P.dragged.find(key); d != P.dragged.end()) return d->second;
    const std::string& v = bloomGet(key.c_str());
    return v.empty() ? fallback : std::atof(v.c_str());
}
struct SettingSlider { const char* key; const char* title; double min, max; const char* unit; };
const SettingSlider kSettingSliders[] = {
    {"wallFps", "Frame rate", 10, 144, "fps"}, {"wallMinVisible", "Stop when less shows", 0, 50, "%"}, {"wallVolume", "Wallpaper sound", 0, 100, "%"}};

double paintSettings(cairo_t* cr, PangoLayout* L, App& app, double x, double y, double w) {
    const double top = y;
    iconButton(cr, app, "side:back", {x - 8, y, 40, 40}, "arrow-left", "on_surface");
    line(cr, L, i18n::tr("Live wallpaper"), m3e::type::titleMedium, x + 40, y + 20, w - 40, R(app, "on_surface"));
    y += 48;
    for (const SettingSlider& sl : kSettingSliders) {
        const double v = settingValue(sl.key, sl.min);
        line(cr, L, i18n::tr(sl.title), m3e::type::bodyMedium, x, y + 12, w - 64, R(app, "on_surface"));
        const std::string vt = numberText(v, 0) + " " + sl.unit;
        m3e::text(cr, L, vt, {m3e::type::labelLarge, false, true}, x + w - labelWidth(L, vt, m3e::type::labelLarge), y + 12, R(app, "on_surface_variant"));
        slider(cr, app, std::string("set:") + sl.key, {x, y + 26, w, 44}, (v - sl.min) / (sl.max - sl.min));
        y += 76;
    }
    y += 4;
    y += switchRow(cr, L, app, "set:videoPauseFullscreen", i18n::tr("Pause under fullscreen windows"), app.cfg.videoPauseFullscreen, x, y, w) + 4;
    y += switchRow(cr, L, app, "set:videoPauseBattery", i18n::tr("Pause on battery"), app.cfg.videoPauseBattery, x, y, w) + 4;
    y += switchRow(cr, L, app, "set:wallMature", i18n::tr("Questionable and mature"), bloomGet("wallMature") == "1", x, y, w) + 12;
    y += sideHeader(cr, L, app, i18n::tr("Steam"), x, y);
    if (!wl::g.accountKnown) wl::refreshAccount();
    const std::string who = !wl::g.steamcmd ? i18n::tr("steamcmd is not installed")
                          : wl::g.account.empty() ? i18n::tr("Not signed in") : wl::g.account;
    line(cr, L, who, m3e::type::bodyLarge, x, y + 12, w, R(app, "on_surface"));
    y += 28;
    y += wrapped(cr, L, i18n::tr("Workshop downloads go through steamcmd with an account that owns Wallpaper Engine."), m3e::type::bodySmall, x, y, w, 3,
                 R(app, "on_surface_variant"), true) + 10;
    if (wl::g.steamcmd) {
        button(cr, L, app, "btn:login", x, y, i18n::tr(wl::g.account.empty() ? "Sign in" : "Sign in again"), "login", 1);
        y += 52;
    }
    button(cr, L, app, "btn:settings", x, y, i18n::tr("All settings"), "settings", 3);
    y += 48;
    return y - top;
}

double paintFilterList(cairo_t* cr, PangoLayout* L, App& app, double x, double y, double w) {
    const double top = y;
    line(cr, L, i18n::tr("Browse"), m3e::type::titleMedium, x, y + 20, w - 100, R(app, "on_surface"));
    if (activeFilters() > 0) {
        const std::string t = i18n::tr("Reset");
        const double bw = 16 + labelWidth(L, t, m3e::type::labelLarge) + 16;
        button(cr, L, app, "f:reset", x + w - bw + 8, y, t, nullptr, 3);
    }
    y += 44;
    y += sideHeader(cr, L, app, i18n::tr("Sort by"), x, y);
    std::vector<ChipSpec> sorts;
    if (P.tab == 0) {
        for (const auto& [v, name] : std::vector<std::pair<const char*, const char*>>{{"added", "Recently added"}, {"name", "Name"}, {"size", "Size"}, {"type", "Type"}})
            sorts.push_back({std::string("lsort:") + v, i18n::tr(name), P.libSort == v});
    } else {
        for (const auto& [v, name] : std::vector<std::pair<const char*, const char*>>{
                 {"trend", "Most popular"}, {"mostrecent", "Most recent"}, {"lastupdated", "Last updated"}, {"totaluniquesubscribers", "Most subscribed"}, {"toprated", "Top rated"}})
            sorts.push_back({std::string("sort:") + v, i18n::tr(name), P.q.sort == v});
    }
    y += chipFlow(cr, L, app, x, y, w, sorts) + 8;
    if (P.tab == 1 && P.q.sort == "trend") {
        std::vector<ChipSpec> days;
        for (const auto& [d, name] : std::vector<std::pair<int, const char*>>{{1, "Today"}, {7, "This week"}, {30, "This month"}, {90, "3 months"}, {365, "This year"}, {-1, "All time"}})
            days.push_back({"days:" + std::to_string(d), i18n::tr(name), P.q.days == d});
        y += chipFlow(cr, L, app, x, y, w, days) + 8;
    }
    y += sideHeader(cr, L, app, i18n::tr("Type"), x, y);
    std::vector<ChipSpec> types;
    for (const TypeSpec& t : kTypes) types.push_back({std::string("type:") + t.value, i18n::tr(t.label), P.type == t.value, P.type == t.value ? nullptr : t.icon});
    y += chipFlow(cr, L, app, x, y, w, types) + 8;
    y += sideHeader(cr, L, app, i18n::tr("Age rating"), x, y);
    std::vector<ChipSpec> ratings;
    for (const auto& r : kRatings) ratings.push_back({"rating:" + r, i18n::tr(r.c_str()), P.rating == r});
    y += chipFlow(cr, L, app, x, y, w, ratings) + 8;
    if (P.tab == 0) {
        y += sideHeader(cr, L, app, i18n::tr("Source"), x, y);
        std::vector<ChipSpec> sources;
        for (const auto& [v, name] : std::vector<std::pair<const char*, const char*>>{{"workshop", "Workshop"}, {"default", "Official"}, {"mine", "My wallpapers"}})
            sources.push_back({std::string("source:") + v, i18n::tr(name), P.source == v});
        y += chipFlow(cr, L, app, x, y, w, sources) + 8;
    } else {
        y += sideHeader(cr, L, app, i18n::tr("Resolution"), x, y);
        std::vector<ChipSpec> res;
        for (const auto& r : kResolutions) res.push_back({"res:" + r, r, P.resolution == r});
        y += chipFlow(cr, L, app, x, y, w, res) + 8;
    }
    y += sideHeader(cr, L, app, i18n::tr("Features"), x, y);
    std::vector<ChipSpec> feats;
    for (const auto& f : kFeatures) feats.push_back({"feature:" + f, i18n::tr(f.c_str()), P.features.count(f) > 0});
    y += chipFlow(cr, L, app, x, y, w, feats) + 8;
    y += sideHeader(cr, L, app, i18n::tr("Genre"), x, y);
    std::vector<ChipSpec> genres;
    for (const auto& g : kGenres) genres.push_back({"genre:" + g, i18n::tr(g.c_str()), P.genres.count(g) > 0});
    y += chipFlow(cr, L, app, x, y, w, genres) + 8;
    y += sideHeader(cr, L, app, i18n::tr("Show"), x, y);
    if (P.tab == 0) y += switchRow(cr, L, app, "f:supported", i18n::tr("Only what bloom-wall can draw"), P.supportedOnly, x, y, w) + 4;
    y += switchRow(cr, L, app, "set:wallMature", i18n::tr("Questionable and mature"), bloomGet("wallMature") == "1", x, y, w) + 8;
    return y - top;
}

// The side column: the filters, or the engine's settings.
void paintSide(cairo_t* cr, PangoLayout* L, App& app, const m3e::Box& b) {
    P.sideBox = b;
    m3e::fill(cr, b, m3e::corner::xl, R(app, "surface_container_low"));
    cairo_save(cr);
    m3e::path(cr, b, m3e::corner::xl);
    cairo_clip(cr);
    const double scroll = std::clamp(P.sideScroll.value, 0.0, P.sideMax + 40);
    const double x = b.x + 16, w = b.w - 32, y = b.y + 12 - scroll;
    const double h = P.settingsOpen ? paintSettings(cr, L, app, x, y, w) : paintFilterList(cr, L, app, x, y, w);
    cairo_restore(cr);
    P.sideMax = std::max(0.0, h + 24 - b.h);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The grid

std::string thumbOf(const Item& it) {
    if (it.source == "online") return it.thumb;
    return it.preview;  // (a video outside the library: the selector's thumbnail of it)
}

void paintCard(cairo_t* cr, PangoLayout* L, const App& app, const Item& it, const m3e::Box& b) {
    const std::string key = itemKey(it);
    const double imgH = b.w * 9 / 16;
    Control& c = ctl("card:" + key, b);
    const bool sel = P.selected == key;
    c.ia.select.to(sel ? 1 : 0);
    const double s = std::clamp(c.ia.select.value, 0.0, 1.2);
    const double radius = m3e::corner::l + (m3e::corner::xl - m3e::corner::l) * s - 4 * c.ia.morph.value;
    const m3e::Box img{b.x, b.y, b.w, imgH};
    const Item* disk = onDisk(it);
    const bool playable = it.supported || it.source == "online";
    cover(cr, app, wl::image(thumbOf(it), kThumbW, kThumbH), img, radius, playable ? 1 : 0.45);
    m3e::fill(cr, img, radius, {0, 0, 0}, c.ia.layer() * 1.5);
    if (s > 0.01) {  // (the selected card: a ring with a gap)
        m3e::path(cr, {img.x - 4, img.y - 4, img.w + 8, img.h + 8}, radius + 4);
        m3e::source(cr, R(app, "primary"), std::clamp(s, 0.0, 1.0));
        cairo_set_line_width(cr, 3);
        cairo_stroke(cr);
    }
    // Badges: the type at the top left; the state at the top right.
    const std::string type = typeName(it.type);
    if (!type.empty()) {
        const double tw = labelWidth(L, type, m3e::type::labelMedium) + 16;
        m3e::fill(cr, {img.x + 8, img.y + 8, tw, 24}, 12, R(app, "surface_container_highest"), 0.92);
        m3e::text(cr, L, type, {m3e::type::labelMedium}, img.x + 16, img.y + 20, R(app, it.supported || it.source == "online" ? "on_surface" : "error"));
    }
    const m3e::Box badge{img.x + img.w - 8 - 28, img.y + 8, 28, 28};
    const bool busy = it.source == "online" && (wl::g.downloading == it.id || std::any_of(wl::g.downloads.begin(), wl::g.downloads.end(), [&](const auto& d) { return d.first == it.id; }));
    if (busy) {
        m3e::fill(cr, badge, 14, R(app, "primary_container"));
        spinner(cr, badge.x + 14, badge.y + 14, 8, R(app, "on_primary_container"), 3);
    } else if (isCurrent(it)) {
        m3e::fill(cr, badge, 14, R(app, "primary"));
        drawIcon(cr, "play", badge.x + 4, badge.y + 4, 20, toColor(R(app, "on_primary")), true);
    } else if (it.source == "online" && disk) {
        m3e::fill(cr, badge, 14, R(app, "secondary_container"));
        drawIcon(cr, "check", badge.x + 4, badge.y + 4, 20, toColor(R(app, "on_secondary_container")));
    }
    line(cr, L, it.title, m3e::type::titleSmall, b.x + 2, img.y + imgH + 8 + 10, b.w - 4, R(app, "on_surface"));
    std::string meta;
    if (it.source == "online") meta = countText(it.subs) + " " + i18n::tr("subscribers");
    else if (it.source == "video") meta = i18n::tr("Playing now");
    else meta = sizeText(it.size);
    if (!it.author.empty() && it.source == "online") meta = it.author + " · " + meta;
    line(cr, L, meta, m3e::type::bodySmall, b.x + 2, img.y + imgH + 8 + 20 + 8, b.w - 4, R(app, "on_surface_variant"));
}

void paintGrid(cairo_t* cr, PangoLayout* L, const App& app, const m3e::Box& b) {
    P.gridBox = b;
    const auto list = items();
    const int cols = std::max(2, static_cast<int>((b.w + kGap) / (kCardMinW + kGap)));
    const double cw = (b.w - (cols - 1) * kGap) / cols, ch = cw * 9 / 16 + 8 + 20 + 16 + 4 + 16;
    const int rows = (static_cast<int>(list.size()) + cols - 1) / cols;
    const double content = rows * ch + std::max(0, rows - 1) * kGap + 8 + (P.tab == 1 && wl::g.page < wl::g.pages ? 64 : 0);
    P.gridMax = std::max(0.0, content - b.h);
    const double scroll = std::clamp(P.gridScroll.value, 0.0, P.gridMax + 40);
    cairo_save(cr);
    cairo_rectangle(cr, b.x - 8, b.y, b.w + 16, b.h);
    cairo_clip(cr);
    const double top = b.y + 6 - scroll;
    for (size_t i = 0; i < list.size(); i++) {
        const int r = static_cast<int>(i) / cols, c = static_cast<int>(i) % cols;
        const double y = top + r * (ch + kGap);
        if (y + ch < b.y - 8 || y > b.y + b.h + 8) continue;
        paintCard(cr, L, app, *list[i], {b.x + c * (cw + kGap), y, cw, ch});
    }
    const double end = top + rows * (ch + kGap);
    const bool loading = P.tab == 1 ? wl::g.searching : wl::g.libraryLoading && !wl::g.libraryLoaded;
    if (loading) spinner(cr, b.x + b.w / 2, std::min(end + 32, b.y + b.h - 32), 14, R(app, "primary"));
    else if (list.empty()) {
        std::string msg = P.tab == 1 ? (wl::g.searchError.empty() ? i18n::tr("Nothing found. Try other filters.") : wl::g.searchError)
                                     : (wl::g.library.empty() ? i18n::tr("No Wallpaper Engine wallpapers on this computer yet. Find some in the Workshop.")
                                                              : i18n::tr("Nothing matches these filters."));
        wrapped(cr, L, msg, m3e::type::bodyLarge, b.x, b.y + 24, b.w, 3, R(app, P.tab == 1 && !wl::g.searchError.empty() ? "error" : "on_surface_variant"), true);
    }
    cairo_restore(cr);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The details pane

double sectionTitle(cairo_t* cr, PangoLayout* L, const App& app, const std::string& text, double x, double y) {
    line(cr, L, text, m3e::type::titleSmall, x, y + 14, 0, R(app, "primary"));
    return 28;
}

// "r g b" (0..1) <-> colour
m3e::Rgb parseColor(const std::string& s) {
    m3e::Rgb c{1, 1, 1};
    std::sscanf(s.c_str(), "%lf %lf %lf", &c.r, &c.g, &c.b);
    if (c.r > 1 || c.g > 1 || c.b > 1) { c.r /= 255; c.g /= 255; c.b /= 255; }
    return {std::clamp(c.r, 0.0, 1.0), std::clamp(c.g, 0.0, 1.0), std::clamp(c.b, 0.0, 1.0)};
}
std::string formatColor(const m3e::Rgb& c) {
    char b[64];
    std::snprintf(b, sizeof b, "%.5g %.5g %.5g", c.r, c.g, c.b);
    return b;
}
void toHsv(const m3e::Rgb& c, double& h, double& s, double& v) {
    const double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b}), d = mx - mn;
    v = mx;
    s = mx > 0 ? d / mx : 0;
    if (d <= 0) h = 0;
    else if (mx == c.r) h = std::fmod((c.g - c.b) / d + 6, 6) / 6;
    else if (mx == c.g) h = ((c.b - c.r) / d + 2) / 6;
    else h = ((c.r - c.g) / d + 4) / 6;
}
m3e::Rgb fromHsv(double h, double s, double v) {
    const double i = std::floor(h * 6), f = h * 6 - i, p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
    switch (static_cast<int>(i) % 6) {
        case 0: return {v, t, p};
        case 1: return {q, v, p};
        case 2: return {p, v, t};
        case 3: return {p, q, v};
        case 4: return {t, p, v};
        default: return {v, p, q};
    }
}

std::string numberText(double v, int precision) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", std::clamp(precision, 0, 4), v);
    return b;
}

// One property row; returns its height.
double paintProp(cairo_t* cr, PangoLayout* L, const App& app, const Item& it, const Prop& p, double x, double y, double w) {
    const Value& v = wl::propValue(it, p);
    const std::string id = "prop:" + p.key;
    if (p.type == "bool") {
        const double th = wrapped(cr, L, p.text, m3e::type::bodyLarge, x, y + 12, w - 68, 2, R(app, "on_surface"), true);
        const double h = std::max(56.0, th + 24);
        toggleSwitch(cr, app, id, x + w - 52, y + (h - 32) / 2, v.truthy());
        return h;
    }
    if (p.type == "slider") {
        const double val = v.num(p.min);
        line(cr, L, p.text, m3e::type::bodyLarge, x, y + 14, w - 72, R(app, "on_surface"));
        const std::string vt = numberText(val, p.precision);
        const double vw = labelWidth(L, vt, m3e::type::labelLarge);
        m3e::text(cr, L, vt, {m3e::type::labelLarge, false, true}, x + w - vw, y + 14, R(app, "on_surface_variant"));
        slider(cr, app, "slider:" + p.key, {x, y + 30, w, 44}, (val - p.min) / std::max(1e-9, p.max - p.min));
        return 80;
    }
    if (p.type == "combo") {
        double h = wrapped(cr, L, p.text, m3e::type::bodyLarge, x, y + 4, w, 2, R(app, "on_surface"), true) + 12;
        double cx = x, cy = y + h;
        for (size_t i = 0; i < p.options.items.size(); i++) {
            const Value& o = p.options.items[i];
            const std::string text = o["label"].str(o["value"].str());
            const bool selected = o["value"].str() == v.str();
            const double cw = chip(cr, L, app, "", 0, 0, text, selected, true);
            if (cx + cw > x + w && cx > x) { cx = x; cy += kChipH + 8; }
            chip(cr, L, app, "opt:" + p.key + ":" + std::to_string(i), cx, cy, text, selected);
            cx += cw + 8;
        }
        return cy + kChipH + 12 - y;
    }
    if (p.type == "color") {
        const m3e::Rgb c = parseColor(v.str("1 1 1"));
        line(cr, L, p.text, m3e::type::bodyLarge, x, y + 24, w - 64, R(app, "on_surface"));
        Control& sw = ctl("color:" + p.key, {x + w - 48, y + 4, 40, 40});
        m3e::fill(cr, sw.box.inset(-2), 22, R(app, "outline_variant"));
        m3e::fill(cr, sw.box, sw.ia.corner(40, 12), c);
        m3e::fill(cr, sw.box, sw.ia.corner(40, 12), R(app, "on_surface"), sw.ia.layer());
        if (P.colorOpen != p.key) return 52;
        double h, s, val;
        toHsv(c, h, s, val);
        const char* names[3] = {"Hue", "Saturation", "Brightness"};
        const double vals[3] = {h, s, val};
        double yy = y + 56;
        for (int k = 0; k < 3; k++) {
            line(cr, L, i18n::tr(names[k]), m3e::type::bodyMedium, x + 8, yy + 10, w, R(app, "on_surface_variant"));
            slider(cr, app, "hsv:" + p.key + ":" + std::to_string(k), {x + 8, yy + 22, w - 16, 40}, vals[k]);
            yy += 64;
        }
        return yy - y + 4;
    }
    // text (a label in Wallpaper Engine's list) and text input (shown, not edited here)
    const std::string text = p.type == "textinput" ? p.text + ": " + v.str() : p.text;
    return wrapped(cr, L, text, m3e::type::bodyMedium, x, y + 4, w, 4, R(app, "on_surface_variant"), true) + 12;
}

void paintDetails(cairo_t* cr, PangoLayout* L, App& app, const m3e::Box& b) {
    P.detailBox = b;
    m3e::fill(cr, b, m3e::corner::xl, R(app, "surface_container_low"));
    const Item* it = selectedItem();
    if (!it) {
        const double cy = b.y + b.h / 2;
        drawIcon(cr, "wallpaper", b.x + (b.w - 48) / 2, cy - 60, 48, toColor(R(app, "outline")));
        wrapped(cr, L, i18n::tr("Pick a wallpaper to see it here, change how it looks and choose the frame its colours come from."), m3e::type::bodyLarge,
                b.x + 32, cy, b.w - 64, 4, R(app, "on_surface_variant"), true);
        return;
    }
    const Item* disk = onDisk(*it);
    cairo_save(cr);
    m3e::path(cr, b, m3e::corner::xl);
    cairo_clip(cr);
    const double pad = 16, x = b.x + pad, w = b.w - 2 * pad;
    const double scroll = std::clamp(P.detailScroll.value, 0.0, P.detailMax + 40);
    double y = b.y + pad - scroll;
    // The picture: the chosen still once it is known, else the preview.
    std::string hero = thumbOf(*it);
    if (disk && disk->supported) {
        const auto f = wl::g.frames.find(disk->path);
        if (f != wl::g.frames.end() && f->second.chosen >= 0 && f->second.chosen < static_cast<int>(f->second.files.size())) hero = f->second.files[f->second.chosen];
    }
    cairo_surface_t* heroImg = wl::image(hero, kHeroW, kHeroH);
    if (!heroImg && hero != thumbOf(*it)) heroImg = wl::image(thumbOf(*it), kThumbW, kThumbH);
    const double heroH = w * 9 / 16;
    cover(cr, app, heroImg, {x, y, w, heroH}, m3e::corner::l);
    y += heroH + 16;
    y += wrapped(cr, L, it->title, m3e::type::titleLarge, x, y, w, 3, R(app, "on_surface"), true) + 4;
    std::string meta = typeName(it->type);
    const double size = it->size > 0 ? it->size : disk ? disk->size : 0;
    if (size > 0) meta += " · " + sizeText(size);
    if (!it->author.empty()) meta += " · " + it->author;
    if (it->rating != "Everyone" && !it->rating.empty()) meta += " · " + it->rating;
    y += wrapped(cr, L, meta, m3e::type::bodyMedium, x, y, w, 2, R(app, "on_surface_variant"), true) + 4;
    if (it->source == "online") {
        const std::string stats = countText(it->subs) + " " + i18n::tr("subscribers") + " · " + countText(it->favs) + " " + i18n::tr("favorites");
        y += wrapped(cr, L, stats, m3e::type::bodyMedium, x, y, w, 1, R(app, "on_surface_variant"), true) + 4;
    }
    y += 12;
    // The actions.
    const bool busy = it->source == "online" && (wl::g.downloading == it->id || std::any_of(wl::g.downloads.begin(), wl::g.downloads.end(), [&](const auto& d) { return d.first == it->id; }));
    double bx = x;
    if (disk && disk->supported) {
        if (isCurrent(*it)) bx += button(cr, L, app, "", bx, y, i18n::tr("On your desktop"), "check", 1, false) + 8;
        else bx += button(cr, L, app, "btn:apply", bx, y, i18n::tr("Apply"), "wallpaper", 0) + 8;
    } else if (it->source == "online" && !disk && !busy) {
        bx += button(cr, L, app, "btn:dlapply", bx, y, i18n::tr("Download and apply"), "download", 0, it->supported) + 8;
        if (bx + 120 < x + w) bx += button(cr, L, app, "btn:dl", bx, y, i18n::tr("Download"), nullptr, 1, it->supported) + 8;
    }
    double ix = x + w - 40;
    if (!it->workshopId.empty() || it->source == "online") { iconButton(cr, app, "btn:page", {ix, y, 40, 40}, "square-arrow-right-up"); ix -= 44; }
    if (disk && !disk->dir.empty()) { iconButton(cr, app, "btn:folder", {ix, y, 40, 40}, "folder-open"); ix -= 44; }
    if (disk && disk->source == "steamcmd") iconButton(cr, app, "btn:remove", {ix, y, 40, 40}, "delete", P.armed == "btn:remove" ? "on_error" : "on_surface_variant", P.armed == "btn:remove" ? "error" : nullptr);
    y += 40 + 12;
    if (busy) {
        const bool first = wl::g.downloading == it->id;
        line(cr, L, i18n::tr(first ? "Downloading with steamcmd…" : "Waiting for the other downloads…"), m3e::type::bodyMedium, x, y + 10, w - 40, R(app, "on_surface_variant"));
        spinner(cr, x + w - 12, y + 10, 9, R(app, "primary"), 3);
        y += 32;
    }
    if (!it->supported && it->source != "video") {
        y += wrapped(cr, L, i18n::tr("bloom-wall shows scenes and videos. Web and application wallpapers are not supported."), m3e::type::bodyMedium, x, y, w, 3, R(app, "error"), true) + 12;
    }
    if (const auto e = wl::g.downloadError.find(it->id); e != wl::g.downloadError.end() && it->source == "online") {
        y += wrapped(cr, L, e->second, m3e::type::bodyMedium, x, y, w, 3, R(app, "error"), true) + 8;
    }
    if (it->source == "online" && !disk && (wl::g.needLogin || (wl::g.accountKnown && wl::g.account.empty()))) {
        if (!wl::g.accountKnown) wl::refreshAccount();
        const std::string why = !wl::g.steamcmd ? i18n::tr("steamcmd is not installed. Install it to download from the Workshop.")
                                                : i18n::tr("Downloads need a Steam account that owns Wallpaper Engine. You sign in once in a terminal; steamcmd keeps the session.");
        y += wrapped(cr, L, why, m3e::type::bodyMedium, x, y, w, 4, R(app, "on_surface_variant"), true) + 8;
        if (wl::g.steamcmd) {
            button(cr, L, app, "btn:login", x, y, i18n::tr("Sign in to Steam"), "login", 1);
            y += 40 + 12;
        }
    }
    // The still.
    if (disk && disk->supported) {
        wl::loadFrames(disk->path);
        const wl::State::Frames& f = wl::g.frames[disk->path];
        y += 8;
        sectionTitle(cr, L, app, i18n::tr("Frame for colours"), x, y);
        y += 28;
        y += wrapped(cr, L, i18n::tr("The picture under the wallpaper, in the sidebar and on the lock screen, and where the colours come from."), m3e::type::bodySmall, x, y, w, 3,
                     R(app, "on_surface_variant"), true) + 10;
        if (f.loading || f.files.empty()) {
            if (f.loading) {
                spinner(cr, x + 12, y + 12, 9, R(app, "primary"), 3);
                line(cr, L, i18n::tr("Looking for the best frames…"), m3e::type::bodyMedium, x + 32, y + 12, w - 32, R(app, "on_surface_variant"));
            } else line(cr, L, i18n::tr("No frames could be made."), m3e::type::bodyMedium, x, y + 12, w, R(app, "on_surface_variant"));
            y += 36;
        } else {
            const int cols = 3;
            const double fw = (w - (cols - 1) * 8) / cols, fh = fw * 9 / 16;
            for (size_t i = 0; i < f.files.size(); i++) {
                const double fx = x + (i % cols) * (fw + 8), fy = y + (i / cols) * (fh + 8);
                Control& c = ctl("frame:" + std::to_string(i), {fx, fy, fw, fh});
                const bool chosen = static_cast<int>(i) == f.chosen;
                c.ia.select.to(chosen ? 1 : 0);
                const double r = m3e::corner::s + (m3e::corner::l - m3e::corner::s) * std::clamp(c.ia.select.value, 0.0, 1.2);
                cover(cr, app, wl::image(f.files[i], kFrameW, kFrameH), {fx, fy, fw, fh}, r);
                m3e::fill(cr, {fx, fy, fw, fh}, r, {0, 0, 0}, c.ia.layer() * 1.5);
                if (c.ia.select.value > 0.01) {
                    m3e::path(cr, {fx + 1.5, fy + 1.5, fw - 3, fh - 3}, r - 1.5);
                    m3e::source(cr, R(app, "primary"), std::clamp(c.ia.select.value, 0.0, 1.0));
                    cairo_set_line_width(cr, 3);
                    cairo_stroke(cr);
                }
                if (static_cast<int>(i) == f.autoIdx) {
                    m3e::fill(cr, {fx + 6, fy + 6, 22, 22}, 11, R(app, "surface_container_highest"), 0.92);
                    drawIcon(cr, "stars", fx + 9, fy + 9, 16, toColor(R(app, "primary")), true);
                }
            }
            y += ((f.files.size() + cols - 1) / cols) * (fh + 8) + 4;
            chip(cr, L, app, "frame:auto", x, y, i18n::tr("Automatic"), f.chosen == f.autoIdx);
            const std::string again = i18n::tr("Make again");
            const double aw = 16 + 28 + labelWidth(L, again, m3e::type::labelLarge) + 16;
            button(cr, L, app, "btn:remakeFrames", x + w - aw, y + (kChipH - m3e::size::buttonS) / 2, again, "refresh", 3);
            y += kChipH + 12;
        }
    }
    // The zoom and the wallpaper's own properties.
    if (disk && disk->supported && wl::isProject(disk->path)) {
        y += 8;
        sectionTitle(cr, L, app, i18n::tr("Look"), x, y);
        if (!disk->props.empty() || std::abs(wl::zoomOf(disk->path) - 1) > 0.001) {
            const std::string reset = i18n::tr("Reset");
            const double rw = 16 + labelWidth(L, reset, m3e::type::labelLarge) + 16;
            button(cr, L, app, "btn:reset", x + w - rw, y - 6, reset, nullptr, 3);
        }
        y += 36;
        const double z = wl::zoomOf(disk->path);
        line(cr, L, i18n::tr("Zoom"), m3e::type::bodyLarge, x, y + 14, w - 72, R(app, "on_surface"));
        const std::string zt = numberText(z, 2) + "×";
        m3e::text(cr, L, zt, {m3e::type::labelLarge, false, true}, x + w - labelWidth(L, zt, m3e::type::labelLarge), y + 14, R(app, "on_surface_variant"));
        slider(cr, app, "slider:@zoom", {x, y + 30, w, 44}, (z - 0.5) / 1.5);
        y += 84;
        for (const Prop& p : disk->props) {
            if (!wl::conditionHolds(*disk, p.condition)) continue;
            y += paintProp(cr, L, app, *disk, p, x, y, w) + 4;
        }
    }
    // What it is.
    std::string desc = it->description;
    if (it->source == "online") {
        wl::fetchDetails(it->id);
        if (auto d = wl::g.details.find(it->id); d != wl::g.details.end() && !d->second.empty()) desc = d->second;
    }
    if (!desc.empty()) {
        y += 8;
        y += sectionTitle(cr, L, app, i18n::tr("About"), x, y) + 4;
        y += wrapped(cr, L, desc, m3e::type::bodyMedium, x, y, w, 40, R(app, "on_surface_variant"), true) + 12;
    }
    if (!it->tags.empty()) {
        double cx = x;
        for (const auto& t : it->tags) {
            const double tw = labelWidth(L, t, m3e::type::labelMedium) + 20;
            if (cx + tw > x + w && cx > x) { cx = x; y += 32; }
            m3e::path(cr, {cx + 0.5, y + 0.5, tw - 1, 27}, m3e::corner::s);
            m3e::source(cr, R(app, "outline_variant"));
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            m3e::text(cr, L, t, {m3e::type::labelMedium}, cx + 10, y + 14, R(app, "on_surface_variant"));
            cx += tw + 6;
        }
        y += 40;
    }
    cairo_restore(cr);
    P.detailMax = std::max(0.0, y + scroll - (b.y + b.h) + pad);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The surface

void bufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kBuffer = {bufferRelease};

// The selector's card in the panel's coordinates (both surfaces sit in the middle of the same screen), and its parts that travel.
m3e::Box selectorCard() { return {(P.surfW - kSelW) / 2.0, (P.surfH - kSelH) / 2.0, double(kSelW), double(kSelH)}; }
m3e::Box selectorPart(int i) {
    const m3e::Box c = selectorCard();
    const m3e::Box parts[4] = {{0, 0, double(kMainX), double(kSelH)}, {double(kMainX), double(kSearchY), double(kMainW), double(kSearchH)},
                               {double(kMainX), double(kHeroY), double(kMainW), double(kHeroH)},
                               {double(kMainX), double(kHeadY), double(kMainW), double(kSelH - kHeadY)}};
    return {c.x + parts[i].x, c.y + parts[i].y, parts[i].w, parts[i].h};
}
// The panel's card is as see-through as the selector's and the bar (barOpacity; the compositor blurs what is behind it).
double panelOpacity(const App& app) { return std::clamp(app.cfg.barOpacity / 100.0, 0.0, 1.0); }

m3e::Box lerpBox(const m3e::Box& a, const m3e::Box& b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, std::max(1.0, a.w + (b.w - a.w) * t), std::max(1.0, a.h + (b.h - a.h) * t)};
}
// Paints `from` (a box of the source drawn by `src`) into `to`: scaled by the widths, top left on top left, cut to `to`.
void paintMoved(cairo_t* cr, const m3e::Box& from, const m3e::Box& to, double alpha, const std::function<void()>& src) {
    if (alpha <= 0.002) return;
    cairo_save(cr);
    cairo_rectangle(cr, to.x, to.y, to.w, to.h);
    cairo_clip(cr);
    double k = to.w / from.w, x = to.x - from.x, y = to.y - from.y;
    if (std::abs(k - 1) < 0.004) {
        // (nearly there: whole device pixels at scale 1, so the text is as sharp as it is once the panel paints itself again)
        const double scale = hidpi::scaleOf(cr);
        k = 1;
        x = std::round(x * scale) / scale;
        y = std::round(y * scale) / scale;
        cairo_translate(cr, x, y);
    } else {
        cairo_translate(cr, to.x, to.y);
        cairo_scale(cr, k, k);
        cairo_translate(cr, -from.x, -from.y);
    }
    src();
    cairo_paint_with_alpha(cr, std::min(1.0, alpha));
    cairo_restore(cr);
}

// Without bloom-wall nothing here can be shown: where to get it, instead of the panel.
void paintMissing(cairo_t* cr, PangoLayout* L, App& app, const m3e::Box& b) {
    const double w = std::min(520.0, b.w), x = b.x + (b.w - w) / 2;
    const std::string body = i18n::tr("Wallpaper Engine wallpapers play in bloom-wall, a program of its own. Install it from github.com/NEDOSTUPN0/bloom-wall, then come back here.");
    const double bodyH = wrapped(cr, L, body, m3e::type::bodyLarge, x, 0, w, 6, R(app, "on_surface_variant"), false);
    const double total = 96 + 24 + 32 + 12 + bodyH + 28 + m3e::size::buttonS;
    double y = b.y + std::max(0.0, (b.h - total) / 2);
    m3e::fill(cr, {b.x + b.w / 2 - 48, y, 96, 96}, 48, R(app, "primary_container"));
    drawIcon(cr, "wallpaper", b.x + b.w / 2 - 24, y + 24, 48, toColor(R(app, "on_primary_container")), true);
    y += 96 + 24;
    const std::string title = i18n::tr("bloom-wall is not installed");
    const double tw = labelWidth(L, title, m3e::type::headlineSmall);
    line(cr, L, title, m3e::type::headlineSmall, b.x + (b.w - std::min(tw, w)) / 2, y + 16, w, R(app, "on_surface"));
    y += 32 + 12;
    pango_layout_set_alignment(L, PANGO_ALIGN_CENTER);
    wrapped(cr, L, body, m3e::type::bodyLarge, x, y, w, 6, R(app, "on_surface_variant"), true);
    pango_layout_set_alignment(L, PANGO_ALIGN_LEFT);
    y += bodyH + 28;
    const std::string open = i18n::tr("Open the page"), again = i18n::tr("Check again");
    const double ow = 16 + 28 + labelWidth(L, open, m3e::type::labelLarge) + 16, aw = 16 + 28 + labelWidth(L, again, m3e::type::labelLarge) + 16;
    double bx = b.x + (b.w - ow - 8 - aw) / 2;
    bx += button(cr, L, app, "btn:enginePage", bx, y, open, "global", 0) + 8;
    button(cr, L, app, "btn:engineCheck", bx, y, again, "refresh", 1);
}

void paintContent(cairo_t* cr, App& app, const m3e::Box& B) {
    PangoLayout* L = pango_cairo_create_layout(cr);
    for (auto& [id, c] : P.controls) c.seen = false;
    P.order.clear();
    const double x = B.x + 24, w = B.w - 48;
    double y = B.y + 12;
    M.dst[1] = {x, y, w, kHeaderH};
    paintHeader(cr, L, app, M.dst[1]);
    y += kHeaderH + 12;
    const double bottom = B.y + B.h - 24;
    const double sideW = std::min(kSideW, w * 0.22), detailW = std::min(kDetailW, w * 0.3);
    M.dst[0] = {x, y, sideW, bottom - y};
    M.dst[3] = {x + sideW + 16, y, w - sideW - detailW - 32, bottom - y};
    M.dst[2] = {x + w - detailW, y, detailW, bottom - y};
    if (!P.engine) {
        paintMissing(cr, L, app, {x, y, w, bottom - y});
        g_object_unref(L);
        return;
    }
    paintSide(cr, L, app, M.dst[0]);
    paintGrid(cr, L, app, M.dst[3]);
    paintDetails(cr, L, app, M.dst[2]);
    g_object_unref(L);
}

void draw(App& app) {
    if (!P.surface || !P.configured || P.surfH <= 0) return;
    if (P.rendering.defer([&app] { draw(app); })) return;
    hidpi::PopupBuffer frame;
    if (!frame.begin(&P.rendering, app.cfg.renderOptimizations, app.shm, P.surfW, P.surfH, P.scale.factor(), "bloom-workshop")) return;
    cairo_surface_t* const target = frame.pixels().surface;
    cairo_t* cr = mkcr(target);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    P.animating = false;
    const double fade = std::clamp(P.fade.value, 0.0, 1.0);
    const m3e::Box B = panelBox();
    const bool morphing = M.snap && (M.dir != 0 || M.box.moving());
    if (morphing) {
        // The card between the selector's and the panel's, as see-through as both (barOpacity, blurred by the compositor) all the way.
        const double v = M.box.value, vc = std::clamp(v, 0.0, 1.0);
        const m3e::Box C = lerpBox(selectorCard(), B, v), S = selectorCard();
        const double radius = kSelRadius + (kRadius - kSelRadius) * vc;
        for (int i = 10; i >= 1; i--) m3e::fill(cr, {C.x - i, C.y - i + 4, C.w + 2 * i, C.h + 2 * i}, radius + i, {0, 0, 0}, 0.025 * vc);
        m3e::fill(cr, C, radius, m3e::mix(R(app, "surface"), R(app, "surface_container"), vc), panelOpacity(app));
        cairo_save(cr);
        m3e::path(cr, C, radius);
        cairo_clip(cr);
        // The panel is painted once where it ends (its content does not change while it travels); each frame then only moves pictures:
        // every part from where its selector part is, the selector's picture fading out as the panel's fades in.
        const double now = bloomSeconds(std::chrono::steady_clock::now());
        if (M.content && wl::g_images.size() != M.contentImages && now - M.contentAt > 0.1) {
            cairo_t* c = mkcr(M.content);  // (the same font options as the panel's own frames)
            cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
            cairo_paint(c);
            cairo_set_operator(c, CAIRO_OPERATOR_OVER);
            paintContent(c, app, B);
            cairo_destroy(c);
            M.contentImages = wl::g_images.size();
            M.contentAt = now;
        }
        if (!M.content) {
            M.contentImages = wl::g_images.size();
            M.contentAt = now;
            M.content = cairo_surface_create_similar_image(target, CAIRO_FORMAT_ARGB32, cairo_image_surface_get_width(target),
                                                           cairo_image_surface_get_height(target));
            double sx = 1, sy = 1;
            cairo_surface_get_device_scale(target, &sx, &sy);
            cairo_surface_set_device_scale(M.content, sx, sy);
            cairo_t* c = mkcr(M.content);  // (the same font options as the panel's own frames)
            paintContent(c, app, B);
            // (the selected tab and chips would come in from nothing on their own springs, after the picture was taken: they are put
            // where they go, and the content painted again)
            for (auto& [id, ctl] : P.controls) { ctl.ia.select.snap(ctl.ia.select.target); ctl.ia.morph.snap(ctl.ia.morph.target); }
            cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
            cairo_paint(c);
            cairo_set_operator(c, CAIRO_OPERATOR_OVER);
            paintContent(c, app, B);
            cairo_destroy(c);
        }
        for (int i = 0; i < 4; i++) {
            const double pv = M.part[i].value;
            const m3e::Box now = lerpBox(selectorPart(i), M.dst[i], pv);
            paintMoved(cr, selectorPart(i), now, 1 - std::clamp(pv / 0.5, 0.0, 1.0), [&] {
                cairo_set_source_surface(cr, M.snap, S.x, S.y);
                cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
            });
            // (the panel's part with half the gap around it: a selected card's ring reaches past the grid's edge)
            const double k = now.w / M.dst[i].w, mx = 8, my = 6;
            const m3e::Box from{M.dst[i].x - mx, M.dst[i].y - my, M.dst[i].w + 2 * mx, M.dst[i].h + 2 * my};
            const m3e::Box to{now.x - mx * k, now.y - my * k, now.w + 2 * mx * k, now.h + 2 * my * k};
            paintMoved(cr, from, to, std::clamp((pv - 0.2) / 0.5, 0.0, 1.0), [&] {
                cairo_set_source_surface(cr, M.content, 0, 0);
                cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
            });
        }
        cairo_restore(cr);
        P.animating = true;
    } else {
        // It grows out of the middle a little as it comes (the spatial spring may overshoot).
        const double sc = 0.94 + 0.06 * P.show.value;
        cairo_save(cr);
        cairo_translate(cr, B.x + B.w / 2, B.y + B.h / 2);
        cairo_scale(cr, sc, sc);
        cairo_translate(cr, -(B.x + B.w / 2), -(B.y + B.h / 2));
        for (int i = 10; i >= 1; i--) m3e::fill(cr, {B.x - i, B.y - i + 4, B.w + 2 * i, B.h + 2 * i}, kRadius + i, {0, 0, 0}, 0.025 * fade);
        m3e::fill(cr, B, kRadius, R(app, "surface_container"), panelOpacity(app) * fade);
        cairo_save(cr);
        m3e::path(cr, B, kRadius);
        cairo_clip(cr);
        cairo_push_group(cr);
        paintContent(cr, app, B);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, std::clamp((fade - 0.3) / 0.7, 0.0, 1.0));
        cairo_restore(cr);
        cairo_restore(cr);
    }
    cairo_destroy(cr);
    for (auto it = P.controls.begin(); it != P.controls.end();) it = it->second.seen ? std::next(it) : P.controls.erase(it);
    wl_region* region = wl_compositor_create_region(app.compositor);
    if (P.wanted && !morphing) wl_region_add(region, static_cast<int>(B.x), static_cast<int>(B.y), static_cast<int>(B.w), static_cast<int>(B.h));
    wl_surface_set_input_region(P.surface, region);
    wl_region_destroy(region);
    wl_buffer* buffer = frame.finish(app.shm, &kBuffer);
    if (!buffer) return;
    frame.present(&P.rendering, P.surface, buffer, P.scale);
    // Its first frame is the selector's own picture in the selector's place: the selector can go now, unseen.
    if (M.dir == 1 && app.sel.open()) closeSelector(app);
}

void destroy(App& app) {
    if (!P.surface) return;
    bloomFocusRelease(P.surface);
    inputSurfaceDestroyed(app, P.surface);
    if (P.layer) zwlr_layer_surface_v1_destroy(P.layer);
    hidpi::detach(P.scale);
    P.rendering.clear();
    wl_surface_destroy(P.surface);
    P.surface = nullptr;
    P.layer = nullptr;
    P.configured = P.onPanel = false;
    P.controls.clear();
    P.pressed.clear();
    P.show.snap(0);
    P.fade.snap(0);
    morphDrop();
}

void close(App& app) {
    if (!P.wanted || M.dir == -1) return;
    P.wanted = false;
    P.pressed.clear();
    P.armed.clear();
    P.show.spec = m3e::springs::fastEffects;
    P.show.to(0);
    P.fade.to(0);
    if (P.surface) bloomFocusRelease(P.surface);
    P.grabbed = false;
    draw(app);
}

void onConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    P.configured = true;
    draw(*static_cast<App*>(d));
}
void onClosed(void* d, zwlr_layer_surface_v1*) { destroy(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kListener = {onConfigure, onClosed};

void grab(App& app) {
    P.grabbed = true;
    bloomFocusGrab(app, P.surface, [](App& a) {
        P.grabbed = false;
        if (!a.cap.surface) close(a);
    });
}

void open(App& app, const std::string& connector, bool fromSelector = false) {
    if (P.wanted) return;
    P.engine = engineInstalled();
    if (fromSelector && !P.surface) {
        // (the selector stays until the panel's first frame, which shows it in its place; it closes then, in draw)
        M.dir = 1;
        M.t0 = bloomSeconds(std::chrono::steady_clock::now());
        M.box.snap(0);
        M.box.to(1);
        for (m3e::Spring& sp : M.part) sp.snap(0);
        P.show.snap(1);
        P.fade.snap(1);
    } else {
        morphDrop();
        closeAllPopups(app);
        P.show.spec = m3e::springs::defaultSpatial;
        P.show.to(1);
        P.fade.to(1);
    }
    P.wanted = true;
    wl::g.libraryLoading = false;
    wl::loadLibrary();
    if (!wl::g.accountKnown) wl::refreshAccount();
    if (P.tab == 1 && !P.searched) startSearch();
    if (P.surface) { draw(app); return; }
    Bar* bar = sbBarFor(app, connector);
    if (!bar || !app.compositor || !app.layerShell) { P.wanted = false; return; }
    P.connector = bar->connector;
    const int ow = bar->wpW ? static_cast<int>(bar->wpW) : 1920, oh = bar->wpH ? static_cast<int>(bar->wpH) : 1080;
    P.surfW = std::min(1600, ow - 64) + static_cast<int>(2 * kRoom);
    P.surfH = std::min(860, oh - 96) + static_cast<int>(2 * kRoom);
    P.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, P.scale, P.surface, [&app] { draw(app); });
    P.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, P.surface, bar->output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "bloom-workshop");
    zwlr_layer_surface_v1_set_size(P.layer, P.surfW, P.surfH);
    zwlr_layer_surface_v1_set_exclusive_zone(P.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(P.layer, bloomFocusGrabs() ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(P.layer, &kListener, &app);
    wl_surface_commit(P.surface);
    grab(app);
}

// The selector's Wallpaper Engine category: the selector is asked for a picture of itself, and the panel grows out of it once that comes
// (bloomSelectorFrame). Without a selector on screen the panel just opens.
void openFromSelector(App& app) {
    Selector& sel = app.sel;
    if (P.surface || !sel.open() || !sel.configured || popIsOut(sel.anim)) {
        retractSelector(app);
        open(app, {});
        return;
    }
    M.connector = sel.wallpaperTarget;
    M.selCat = sel.cat >= 0 && sel.cat < static_cast<int>(sel.cats.size()) ? sel.cats[sel.cat].second : "all";
    M.wanted = true;
    drawSelector(app);
}

// The back arrow: the parts travel back into the selector's, which opens in its place when they are there (finishMorphBack).
void morphBack(App& app) {
    if (!M.snap || M.dir == -1) return;
    M.dir = -1;
    M.t0 = bloomSeconds(std::chrono::steady_clock::now());
    morphContentDrop();  // (painted again as it is now)
    M.box.to(0);
    P.wanted = false;
    P.pressed.clear();
    P.armed.clear();
    if (P.surface) bloomFocusRelease(P.surface);
    P.grabbed = false;
}
void finishMorphBack(App& app) {
    M.back = true;
    openSelector(app, M.connector);
    Selector& sel = app.sel;
    sel.anim = PopAnim{};  // (already in place: no pop)
    for (size_t i = 0; i < sel.cats.size(); i++)
        if (sel.cats[i].second == M.selCat && M.selCat != "wallengine") { selectCategory(app, static_cast<int>(i)); break; }
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Input

std::string controlAt(double x, double y) {
    for (auto it = P.order.rbegin(); it != P.order.rend(); ++it) {
        if (it->empty()) continue;
        const auto c = P.controls.find(*it);
        if (c != P.controls.end() && c->second.box.contains(x, y)) {
            // (a card or a frame cut by its scrolling box takes no pointer outside it)
            if (it->rfind("card:", 0) == 0 && !P.gridBox.contains(x, y)) continue;
            if (P.sideBox.contains(c->second.box.x + 1, c->second.box.y + 1) && !P.sideBox.contains(x, y)) continue;
            return *it;
        }
    }
    return {};
}

void updateHover() {
    const std::string at = P.onPanel ? controlAt(P.px, P.py) : std::string();
    // (the controls without an id, a disabled or a plain state button, share one entry and never take the pointer: "" is also "nothing")
    for (auto& [id, c] : P.controls) {
        const bool on = !id.empty() && id == at;
        c.ia.update(on, on && id == P.pressed, c.ia.select.target > 0.5);
    }
}

void setTab(int tab) {
    if (P.tab == tab) return;
    P.tab = tab;
    P.selected.clear();
    P.gridScroll.snap(0);
    P.detailScroll.snap(0);
    P.query.clear();
    if (tab == 1 && !P.searched) startSearch();
}

void select(const std::string& key) {
    if (P.selected == key) return;
    P.selected = key;
    P.detailScroll.snap(0);
    P.colorOpen.clear();
    P.armed.clear();
}

// A slider moved to the pointer's x.
bool settingSlide(App& app, const std::string& id, double x, bool final);
void slide(App& app, const std::string& id, double x, bool final = false) {
    if (settingSlide(app, id, x, final)) return;
    const Item* it = selectedItem();
    const Item* disk = it ? onDisk(*it) : nullptr;
    if (!disk) return;
    const double f = sliderFrac(id, x);
    if (id == "slider:@zoom") { wl::setZoom(disk->path, 0.5 + 1.5 * f); return; }
    if (id.rfind("slider:", 0) == 0) {
        const std::string key = id.substr(7);
        for (const Prop& p : disk->props) {
            if (p.key != key) continue;
            double v = p.min + f * (p.max - p.min);
            if (p.step > 0) v = p.min + std::round((v - p.min) / p.step) * p.step;
            else if (p.precision == 0) v = std::round(v);
            const double m = std::pow(10, std::clamp(p.precision, 0, 4));
            v = std::round(v * m) / m;
            wl::setProp(*disk, p, Value::number(std::clamp(v, std::min(p.min, p.max), std::max(p.min, p.max))));
        }
        return;
    }
    if (id.rfind("hsv:", 0) == 0) {
        const size_t c = id.rfind(':');
        const std::string key = id.substr(4, c - 4);
        const int which = std::atoi(id.c_str() + c + 1);
        for (const Prop& p : disk->props) {
            if (p.key != key) continue;
            double h, s, v;
            toHsv(parseColor(wl::propValue(*disk, p).str("1 1 1")), h, s, v);
            (which == 0 ? h : which == 1 ? s : v) = std::min(f, which == 0 ? 0.999 : 1.0);
            wl::setProp(*disk, p, Value::string(formatColor(fromHsv(h, s, v))));
        }
    }
}

void activate(App& app, const std::string& id) {
    const Item* it = selectedItem();
    const Item* disk = it ? onDisk(*it) : nullptr;
    if (id != "btn:remove") P.armed.clear();
    if (id == "close") close(app);
    else if (id == "morph:back") morphBack(app);
    else if (id == "btn:enginePage") runDetached({"xdg-open", kEnginePage});
    else if (id == "btn:engineCheck") { P.engine = engineInstalled(); if (P.engine) { wl::g.libraryLoading = false; wl::loadLibrary(); } }
    else if (id == "clear") { P.query.clear(); if (P.tab == 1) startSearch(); }
    else if (id == "refresh") {
        wl::g.libraryLoading = false;
        wl::loadLibrary();
        wl::g.accountKnown = false;
        if (P.tab == 1) { wl::g.searchKey.clear(); startSearch(); }
    }
    else if (id.rfind("tab:", 0) == 0) setTab(std::atoi(id.c_str() + 4));
    else if (id.rfind("lsort:", 0) == 0) P.libSort = id.substr(6);
    else if (id == "f:supported") P.supportedOnly = !P.supportedOnly;
    else if (id == "f:reset") {
        P.type.clear(); P.rating.clear(); P.source.clear(); P.resolution.clear(); P.genres.clear(); P.features.clear();
        if (P.tab == 1) startSearch();
    }
    else if (id == "side:settings") { P.settingsOpen = !P.settingsOpen; P.sideScroll.snap(0); }
    else if (id == "side:back") { P.settingsOpen = false; P.sideScroll.snap(0); }
    else if (id == "btn:settings") { close(app); toggleSettings(); }
    else if (id == "set:videoPauseFullscreen" || id == "set:videoPauseBattery") {
        const std::string key = id.substr(4);
        const bool on = key == "videoPauseBattery" ? app.cfg.videoPauseBattery : app.cfg.videoPauseFullscreen;
        setConfig(app, key, on ? "0" : "1");
        videoPauseSync(app, true);
    }
    else if (id == "set:wallMature") {
        std::string err;
        bloomConfigSet(app, "wallMature", bloomGet("wallMature") == "1" ? "0" : "1", err);
        if (P.tab == 1) startSearch();
    }
    else if (id.rfind("type:", 0) == 0 || id.rfind("rating:", 0) == 0 || id.rfind("source:", 0) == 0 || id.rfind("res:", 0) == 0) {
        const size_t c = id.find(':');
        const std::string group = id.substr(0, c), v = id.substr(c + 1);
        std::string& slot = group == "type" ? P.type : group == "rating" ? P.rating : group == "source" ? P.source : P.resolution;
        slot = slot == v ? "" : v;
        if (P.tab == 1 && group != "source") startSearch();
    }
    else if (id.rfind("genre:", 0) == 0 || id.rfind("feature:", 0) == 0) {
        const size_t c = id.find(':');
        std::set<std::string>& set = id[0] == 'g' ? P.genres : P.features;
        const std::string v = id.substr(c + 1);
        if (!set.erase(v)) set.insert(v);
        if (P.tab == 1) startSearch();
    }
    else if (id.rfind("sort:", 0) == 0) { P.q.sort = id.substr(5); startSearch(); }
    else if (id.rfind("days:", 0) == 0) { P.q.days = std::atoi(id.c_str() + 5); startSearch(); }
    else if (id.rfind("card:", 0) == 0) select(id.substr(5));
    else if (id == "btn:apply" && disk) wl::apply(app, *disk);
    else if ((id == "btn:dl" || id == "btn:dlapply") && it) wl::download(app, it->id, id == "btn:dlapply");
    else if (id == "btn:page" && it) wl::openUrl("https://steamcommunity.com/sharedfiles/filedetails/?id=" + (it->workshopId.empty() ? it->id : it->workshopId));
    else if (id == "btn:folder" && disk) wl::openUrl("file://" + disk->dir);
    else if (id == "btn:remove" && disk) {
        if (P.armed != id) P.armed = id;
        else { P.armed.clear(); wl::remove(disk->workshopId); if (P.tab == 0) P.selected.clear(); }
    }
    else if (id == "btn:login") wl::login();
    else if (id == "btn:reset" && disk) wl::resetProps(disk->path);
    else if (id == "frame:auto" && disk) wl::pickFrame(disk->path, -1);
    else if (id == "btn:remakeFrames" && disk) wl::remakeFrames(disk->path);
    else if (id.rfind("frame:", 0) == 0 && disk) wl::pickFrame(disk->path, std::atoi(id.c_str() + 6));
    else if (id.rfind("color:", 0) == 0) { const std::string k = id.substr(6); P.colorOpen = P.colorOpen == k ? "" : k; }
    else if (id.rfind("prop:", 0) == 0 && disk) {
        for (const Prop& p : disk->props) if (p.key == id.substr(5)) wl::setProp(*disk, p, Value::boolean(!wl::propValue(*disk, p).truthy()));
    }
    else if (id.rfind("opt:", 0) == 0 && disk) {
        const size_t c = id.rfind(':');
        const std::string key = id.substr(4, c - 4);
        const size_t idx = static_cast<size_t>(std::atoi(id.c_str() + c + 1));
        for (const Prop& p : disk->props)
            if (p.key == key && idx < p.options.items.size()) wl::setProp(*disk, p, p.options.items[idx]["value"]);
    }
    P.dirty = true;
}

bool isSlider(const std::string& id) { return id.rfind("slider:", 0) == 0 || id.rfind("hsv:", 0) == 0 || (id.rfind("set:wall", 0) == 0 && id != "set:wallMature"); }

// A settings slider: its value follows the drag, and is saved when it is let go (config.json is rewritten for each save).
bool settingSlide(App& app, const std::string& id, double x, bool final) {
    for (const SettingSlider& sl : kSettingSliders) {
        if (id != std::string("set:") + sl.key) continue;
        const double v = std::round(sl.min + sliderFrac(id, x) * (sl.max - sl.min));
        P.dragged[sl.key] = v;
        if (final) {
            std::string err;
            bloomConfigSet(app, sl.key, numberText(v, 0), err);
            P.dragged.erase(sl.key);
        }
        return true;
    }
    return false;
}

bool pointerEnter(wl_surface* surface) {
    P.onPanel = P.surface && surface == P.surface;
    return P.onPanel;
}
bool pointerLeave(App& app, wl_surface* surface) {
    if (!P.surface || surface != P.surface) return false;
    P.onPanel = false;
    P.px = P.py = -1;
    P.pressed.clear();
    updateHover();
    draw(app);
    return true;
}
bool pointerMotion(App& app, double x, double y) {
    if (!P.onPanel) return false;
    app.pointerX = x;
    app.pointerY = y;
    P.px = x;
    P.py = y;
    if (isSlider(P.pressed)) { slide(app, P.pressed, x); P.dirty = true; return true; }
    updateHover();
    P.dirty = true;
    return true;
}
bool pointerButton(App& app, uint32_t button, bool pressed) {
    if (!P.onPanel) return false;
    if (button != 0x110) return true;
    const std::string at = controlAt(P.px, P.py);
    if (pressed) {
        P.pressed = at;
        if (isSlider(at)) slide(app, at, P.px);
    } else {
        const std::string was = P.pressed;
        P.pressed.clear();
        if (isSlider(was)) slide(app, was, P.px, true);
        else if (!was.empty() && was == at) activate(app, was);
    }
    updateHover();
    draw(app);
    return true;
}
bool axis(bool down) {
    if (!P.onPanel) return false;
    const double d = down ? 96 : -96;
    if (P.sideBox.contains(P.px, P.py)) P.sideScroll.to(std::clamp(P.sideScroll.target + d, 0.0, P.sideMax));
    else if (P.detailBox.contains(P.px, P.py)) P.detailScroll.to(std::clamp(P.detailScroll.target + d, 0.0, P.detailMax));
    else if (P.gridBox.contains(P.px, P.py)) P.gridScroll.to(std::clamp(P.gridScroll.target + d * 1.5, 0.0, P.gridMax));
    P.dirty = true;
    return true;
}

// Keys: typing goes to the search field; Enter searches the Workshop at once, Escape closes.
bool key(App& app, uint32_t key) {
    if (!P.wanted) return false;
    if (key == kKeyEsc) { if (!P.armed.empty() || !P.colorOpen.empty()) { P.armed.clear(); P.colorOpen.clear(); P.dirty = true; } else close(app); return true; }
    if (!app.xkbState) return true;
    const bool ctrl = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const std::string before = P.query;
    if (key == kKeyEnter || key == kKeyKpEnter) {
        if (P.tab == 1) { P.queryAt = 0; startSearch(); }
    } else if (key == kKeyBackspace) {
        if (ctrl) P.query.clear();
        else if (!P.query.empty()) {
            size_t i = P.query.size() - 1;
            while (i > 0 && (static_cast<unsigned char>(P.query[i]) & 0xC0) == 0x80) i--;
            P.query.erase(i);
        }
    } else if (!ctrl) {
        char buf[64] = {};
        const int n = xkb_state_key_get_utf8(app.xkbState, key + 8, buf, sizeof buf);
        if (n > 0 && static_cast<unsigned char>(buf[0]) >= 0x20 && buf[0] != 0x7f) P.query += buf;
    }
    if (P.query != before) {
        if (P.tab == 1) P.queryAt = bloomSeconds(std::chrono::steady_clock::now()) + 0.8;
        else { P.gridScroll.snap(0); }
    }
    P.dirty = true;
    return true;
}

void tick(App& app, double t, int& timeoutMs) {
    if (!P.surface) { P.clock.rest(); return; }
    if (P.wanted && !P.grabbed && !app.cap.surface && P.configured) grab(app);
    const double dt = P.clock.tick(t);
    bool moving = P.show.step(dt);
    moving = P.fade.step(dt) || moving;
    for (auto& [id, c] : P.controls) moving = c.ia.step(dt) || moving;
    moving = P.gridScroll.step(dt) || moving;
    moving = P.detailScroll.step(dt) || moving;
    moving = P.sideScroll.step(dt) || moving;
    if (M.dir != 0) {
        // Each part sets off a little after the one before it (going back, in the reverse order).
        const double since = t - M.t0;
        for (int i = 0; i < 4; i++)
            if (since >= (M.dir == 1 ? kMorphDelay[i] : 0.09 - kMorphDelay[i])) M.part[i].to(M.dir == 1 ? 1 : 0);
        moving = M.box.step(dt) || moving;
        bool settled = !M.box.moving();
        for (m3e::Spring& sp : M.part) { moving = sp.step(dt) || moving; settled = settled && !sp.moving() && sp.target == (M.dir == 1 ? 1 : 0); }
        if (settled && M.dir == 1) { M.dir = 0; morphContentDrop(); P.dirty = true; }
        else if (settled && M.dir == -1 && !M.back) finishMorphBack(app);
    }
    if (!P.wanted && M.dir != -1 && P.fade.value <= 0.002 && !P.fade.moving()) { destroy(app); return; }
    if (P.queryAt > 0 && t >= P.queryAt) { P.queryAt = 0; startSearch(); }
    // The next page of the Workshop comes when the grid nears its end.
    if (P.tab == 1 && !wl::g.searching && wl::g.page > 0 && wl::g.page < wl::g.pages && P.gridScroll.target > P.gridMax - 400) startSearch(wl::g.page + 1);
    const bool live = moving || P.animating || P.dirty || wl::g_busy > 0;
    if (live && t - P.lastDraw >= 0.008) { P.lastDraw = t; P.dirty = false; draw(app); }
    else if (t - P.lastDraw > 1) { P.lastDraw = t; draw(app); }
    const int wait = moving || P.animating || P.dirty || isSlider(P.pressed) ? 8 : wl::g_busy > 0 ? 50 : 500;
    timeoutMs = timeoutMs < 0 ? wait : std::min(timeoutMs, wait);
    if (!moving) P.clock.rest();
}

}  // namespace ws

void bloomWorkshopOpen(App& app, const std::string& connector) { ws::open(app, connector); }
void bloomWorkshopFromSelector(App& app) { ws::openFromSelector(app); }

// Every frame of the selector passes here: the picture the panel grows out of is taken from it, and once the selector is back in place
// of the panel (the back arrow), the panel goes.
void bloomSelectorFrame(App& app, cairo_surface_t* frame) {
    ws::Morph& M = ws::M;
    if (M.wanted && frame) {
        M.wanted = false;
        double sx = 1, sy = 1;
        cairo_surface_get_device_scale(frame, &sx, &sy);
        cairo_surface_t* copy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cairo_image_surface_get_width(frame), cairo_image_surface_get_height(frame));
        cairo_surface_set_device_scale(copy, sx, sy);
        cairo_t* cr = cairo_create(copy);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_surface(cr, frame, 0, 0);
        cairo_paint(cr);
        cairo_destroy(cr);
        if (M.snap) cairo_surface_destroy(M.snap);
        M.snap = copy;
        ws::open(app, M.connector, true);
    } else if (M.back && ws::P.surface) ws::destroy(app);
}

// The selector's next frame is wanted as a picture (so it is drawn on the CPU, bloom_selector.inc).
bool bloomSelectorWantsFrame() { return ws::M.wanted; }

bool bloomKeyboard(App& app, uint32_t key) { return ws::key(app, key); }

// One notch of the wheel over a surface of ours (the sidebar, bloom_sidebar.inc, or this panel).
bool bloomPointerAxis(App& app, bool down) { return sbAxis(app, down) || ws::axis(down); }

// `bloom 'workshop [open [PATH|current|@workshop|@settings]|morph|back|close|toggle]'`; morph and back play the way in from the selector
// and back into it: with a path the installed wallpaper at it is selected (current:
// the one playing); @workshop opens on the Workshop, @settings with the engine's settings in the side column.
bool wsIpc(App& app, const std::string& cmd, std::string& reply) {
    if (cmd.rfind("workshop", 0) != 0 || (cmd.size() > 8 && cmd[8] != ' ')) return false;
    const std::string a = cmd.size() > 9 ? cmd.substr(9) : "toggle";
    if (a == "open @workshop" || a == "open @settings") {
        if (a == "open @settings") ws::P.settingsOpen = true;
        else ws::setTab(1);
        ws::open(app, {});
    } else if (a.rfind("open ", 0) == 0) {
        const std::string path = a.substr(5) == "current" ? wl::currentLive() : a.substr(5);
        ws::setTab(0);
        ws::select(path);
        ws::open(app, {});
    } else if (a == "morph") ws::openFromSelector(app);  // (from the open selector, as its Wallpaper Engine category does)
    else if (a == "back") ws::morphBack(app);
    else if (a == "open" || (a == "toggle" && !ws::P.wanted)) ws::open(app, {});
    else if (a == "close" || a == "toggle") ws::close(app);
    else { reply = "usage: workshop [open|morph|back|close|toggle]"; return true; }
    reply = ws::P.wanted ? "open" : "closed";
    return true;
}
