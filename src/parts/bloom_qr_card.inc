// The QR card's code in the Material 3 Expressive style of Android 16's share sheet (src/m3qr.h): made in the shell with zxing-cpp at the
// highest error correction (no qrencode), drawn alive in the theme's colours (the finders' cookies turn, some squares of the margin
// float), and written as a PNG of the same look for Copy and Save. Where zxing-cpp cannot write codes (before version 3), upstream's
// card asks qrencode for its plain code, as before.
// Part of main.cpp: included at the end, inside its anonymous namespace.

struct BloomQrCard {
    bool ok = false;
    m3qr::Grid grid;
    m3qr::Layout layout;
    m3qr::Style style;
    std::chrono::steady_clock::time_point opened{};
    wl_callback* frame = nullptr;
    App* app = nullptr;
    // What never moves, drawn once at the screen's pixels and kept: a frame only adds the turning cookies and the floating squares.
    std::shared_ptr<cairo_surface_t> still;
    std::chrono::steady_clock::time_point drawn{};
    double stillScale = 0, stillSize = 0;
    m3qr::Style stillStyle;
};
BloomQrCard g_bloomQrCard;

bool bloomQrCardMake(const std::string& text) {
    bloomQrCardClosed();
#ifdef BLOOM_HAVE_QR_WRITER
    BloomQrCard& Q = g_bloomQrCard;
    // H keeps the code readable under the rounding; a text too long for it falls back to M.
    for (const char* level : {"ecLevel=H", "ecLevel=M"}) {
        try {
            const auto code = ZXing::CreateBarcodeFromText(text, ZXing::CreatorOptions(ZXing::BarcodeFormat::QRCode, level));
            const auto symbol = code.symbol();
            if (symbol.width() < 21 || symbol.width() != symbol.height()) continue;
            Q.grid.n = symbol.width();
            Q.grid.dark.assign(Q.grid.n * Q.grid.n, 0);
            for (int y = 0; y < Q.grid.n; y++)
                for (int x = 0; x < Q.grid.n; x++) Q.grid.dark[y * Q.grid.n + x] = symbol.data(x, y)[0] < 128;
            Q.layout = m3qr::layout(Q.grid, static_cast<int>(Q.style.blockShapes.size()));
            Q.opened = std::chrono::steady_clock::now();
            Q.ok = true;
            return true;
        } catch (...) {}
    }
#else
    (void)text;
#endif
    return false;
}

// The theme's colours, as the share sheet takes them: a light container and dark marks in both colour modes (the "fixed" roles keep
// their tone), which is also what every reader expects.
void bloomQrCardStyle(const App& app, m3qr::Style& st) {
    auto rgb = [](const Color& c) { return m3qr::Rgb{c.r, c.g, c.b}; };
    const Color container = app.color("secondary_fixed"), main = app.color("on_primary_fixed_variant");
    const Color second = app.color("on_secondary_fixed_variant"), accent = app.color("on_tertiary_fixed_variant");
    st.container = rgb(container);
    st.tones[0] = rgb(main);
    st.tones[1] = rgb(second);
    st.tones[2] = rgb(accent);
    st.finder = rgb(main);
    st.faint = rgb(mixColor(second, container, 0.13));
}

void bloomQrShape(cairo_t* cr, const std::string& name, double x, double y, double size) { shapePath(cr, name, x, y, size); }

bool bloomQrCardDraw(App& app, cairo_t* cr, const Rect& r) {
    BloomQrCard& Q = g_bloomQrCard;
    if (!Q.ok) return false;
    bloomQrCardStyle(app, Q.style);
    Q.style.t = m3e::reducedMotion() ? 0 : std::chrono::duration<double>(std::chrono::steady_clock::now() - Q.opened).count();
    const double sc = hidpi::scaleOf(cr);
    auto sameColors = [](const m3qr::Style& a, const m3qr::Style& b) {
        return a.container == b.container && a.tones[0] == b.tones[0] && a.tones[1] == b.tones[1] && a.tones[2] == b.tones[2] && a.faint == b.faint && a.finder == b.finder;
    };
    if (!Q.still || Q.stillScale != sc || Q.stillSize != r.w || !sameColors(Q.stillStyle, Q.style)) {
        const int px = static_cast<int>(std::ceil(r.w * sc));
        cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
        cairo_surface_set_device_scale(img, sc, sc);
        cairo_t* ic = cairo_create(img);
        m3qr::draw(ic, Q.grid, Q.layout, 0, 0, r.w, Q.style, bloomQrShape, m3qr::kStill);
        cairo_destroy(ic);
        Q.still.reset(img, cairo_surface_destroy);
        Q.stillScale = sc;
        Q.stillSize = r.w;
        Q.stillStyle = Q.style;
    }
    cairo_set_source_surface(cr, Q.still.get(), r.x, r.y);
    cairo_paint(cr);
    m3qr::draw(cr, Q.grid, Q.layout, r.x, r.y, r.w, Q.style, bloomQrShape, m3qr::kMoving);
    return true;
}

// Asks for the frame after this one (before the card commits): the code moves as long as the card shows, and a hidden card gets no
// frames. Its motion is slow (a few pixels a second), so it is drawn about 30 times a second whatever the screen's rate: between two
// drawings the frames are only waited for (an empty commit asks for the next one).
constexpr double kQrCardFrame = 1.0 / 30;
void bloomQrCardRequest(App& app);
const wl_callback_listener kQrCardListener = {[](void*, wl_callback* cb, uint32_t) {
    BloomQrCard& q = g_bloomQrCard;
    wl_callback_destroy(cb);
    if (q.frame != cb) return;
    q.frame = nullptr;
    if (!q.ok || !q.app || !q.app->qr.surface) return;
    if (std::chrono::duration<double>(std::chrono::steady_clock::now() - q.drawn).count() >= kQrCardFrame - 0.002) drawQrCard(*q.app);
    else {
        bloomQrCardRequest(*q.app);
        wl_surface_commit(q.app->qr.surface);
    }
}};
void bloomQrCardRequest(App& app) {
    BloomQrCard& Q = g_bloomQrCard;
    Q.app = &app;
    Q.frame = wl_surface_frame(app.qr.surface);
    if (Q.frame) wl_callback_add_listener(Q.frame, &kQrCardListener, nullptr);
}
void bloomQrCardFrame(App& app) {
    BloomQrCard& Q = g_bloomQrCard;
    if (!Q.ok || !app.qr.surface) return;
    Q.drawn = std::chrono::steady_clock::now();
    if (Q.frame || m3e::reducedMotion()) return;
    bloomQrCardRequest(app);
}

// A PNG of the code as it rests (its first frame), 1024 pixels across with its container, for Copy and Save.
bool bloomQrCardWrite(App& app, const std::string& file) {
    BloomQrCard& Q = g_bloomQrCard;
    if (!Q.ok) return false;
    constexpr int kSize = 1024;
    cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kSize, kSize);
    cairo_t* cr = cairo_create(img);
    m3qr::Style st = Q.style;
    bloomQrCardStyle(app, st);
    st.t = 0;
    m3qr::draw(cr, Q.grid, Q.layout, 0, 0, kSize, st, bloomQrShape);
    cairo_destroy(cr);
    const bool ok = bloomWritePng(img, file);
    cairo_surface_destroy(img);
    return ok;
}

void bloomQrCardClosed() {
    BloomQrCard& Q = g_bloomQrCard;
    if (Q.frame) wl_callback_destroy(Q.frame);
    Q = BloomQrCard{};
}
