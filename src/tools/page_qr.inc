// Tools' QR maker: zxing-cpp makes the module grid, as for the shell's QR card (src/m3qr_encode.h; qrencode when this zxing-cpp cannot
// write codes); the shared M3 QR renderer draws and exports it.
struct QrPage final : ToolPage {
    static std::string tr(const char* s) { return i18n::tr(s); }
    std::string value, status;
    m3qr::Grid grid;
    m3qr::Layout layout;
    m3qr::Style style;
    Rect field{}, makeButton{}, copyButton{}, saveButton{};
    size_t caret = 0;
    bool focused = true, selectedAll = false, lastCaret = true, hotMake = false, hotCopy = false, hotSave = false;
    double textScroll = 0;
    Clock::time_point lastKey = Clock::now();
    m3e::Interaction makeState, copyState, saveState;
    m3e::FrameClock frameClock;
    Clock::time_point opened{};
    // The code moves as in the shell's QR card (its finders turn, its margin floats): about 30 drawings a second whatever the screen's rate,
    // the layer that rests drawn once and kept.
    static constexpr double kQrFrame = 1.0 / 30;
    bool qrShown = false;
    Clock::time_point qrDrawn{};
    std::shared_ptr<cairo_surface_t> qrStill;
    double qrStillSide = 0, qrStillScale = 0;
    m3qr::Style qrStillStyle;
    bool qrMoving() const { return grid.n && qrShown && !m3e::reducedMotion(); }
    double qrDue() const { return kQrFrame - std::chrono::duration<double>(Clock::now() - qrDrawn).count(); }

    const char* name() const override { return "QR code"; }
    const char* icon() const override { return "qr-code"; }
    bool animating() const override { return makeState.moving() || copyState.moving() || saveState.moving() || (qrMoving() && qrDue() <= 0.002); }
    int wakeInMs() const override { return qrMoving() ? std::max(1, static_cast<int>(std::ceil(qrDue() * 1000))) : -1; }

    void updateStates() {
        makeState.update(hotMake, false);
        copyState.update(hotCopy, false);
        saveState.update(hotSave, false);
    }
    bool tick() override {
        const double now = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
        const double dt = frameClock.tick(now);
        bool changed = makeState.step(dt) | copyState.step(dt) | saveState.step(dt);
        const bool caretOn = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - lastKey).count() / 530 % 2 == 0;
        if (focused && caretOn != lastCaret) { lastCaret = caretOn; changed = true; }
        if (qrMoving() && qrDue() <= 0.002) changed = true;
        if (makeState.moving() || copyState.moving() || saveState.moving()) return true;
        frameClock.rest();
        return changed;
    }
    bool motion(double x, double y) override {
        const bool a = makeButton.contains(x,y), b = grid.n && copyButton.contains(x,y), c = grid.n && saveButton.contains(x,y);
        if (a == hotMake && b == hotCopy && c == hotSave) return false;
        hotMake = a; hotCopy = b; hotSave = c; updateStates(); return true;
    }
    bool leave() override {
        if (!hotMake && !hotCopy && !hotSave) return false;
        hotMake = hotCopy = hotSave = false; updateStates(); return true;
    }
    void blur() override { focused = false; }
    void restartCaret() { lastKey = Clock::now(); lastCaret = true; }

    m3qr::Style qrStyle() const {
        m3qr::Style s;
        auto rgb = [](Color c) { return m3qr::Rgb{c.r,c.g,c.b}; };
        const Color container = g.color("secondary_fixed"), main = g.color("on_primary_fixed_variant");
        const Color second = g.color("on_secondary_fixed_variant"), accent = g.color("on_tertiary_fixed_variant");
        s.container = rgb(container); s.tones[0] = rgb(main); s.tones[1] = rgb(second); s.tones[2] = rgb(accent);
        s.finder = rgb(main); s.faint = rgb(mix(second, container, 0.13));
        s.t = m3e::reducedMotion() || opened == Clock::time_point{} ? 0 : std::chrono::duration<double>(Clock::now() - opened).count();
        return s;
    }
    static void qrShape(cairo_t* cr, const std::string& n, double x, double y, double s) { shapePath(cr,n,x,y,s); }
    cairo_surface_t* makePngSurface(double side) const {
        if (!grid.n || side <= 0) return nullptr;
        auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, static_cast<int>(side), static_cast<int>(side));
        if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(surface); return nullptr; }
        cairo_t* cr = cairo_create(surface);
        const auto st = qrStyle();
        m3qr::draw(cr, grid, layout, 0, 0, side, st, qrShape, m3e::reducedMotion() ? m3qr::kStill : m3qr::kStill);
        cairo_destroy(cr);
        return surface;
    }
    bool encode() {
        grid = {}; status.clear(); qrStill.reset();
        if (value.empty()) { status = tr("Enter text or a link"); return false; }
        if (m3qr::kCanEncode) {
            if (!m3qr::encode(value, grid)) { status = tr("Could not make a QR code"); return false; }
            layout = m3qr::layout(grid, static_cast<int>(style.blockShapes.size()));
            opened = Clock::now();
            return true;
        }
        std::string pattern = runtimeDir() + "/bloom-tools-qr-XXXXXX";
        std::vector<char> tmp(pattern.begin(), pattern.end());
        tmp.push_back('\0');
        const int fd = mkstemp(tmp.data());
        if (fd < 0) { status = tr("Could not make a QR code"); return false; }
        close(fd);
        const std::string path(tmp.data());
        const pid_t pid = fork();
        if (pid == 0) {
            execlp("qrencode", "qrencode", "-s", "1", "-m", "0", "-l", "M", "-o", path.c_str(), "--", value.c_str(), nullptr);
            _exit(127);
        }
        int rc = -1, st = 0;
        if (pid > 0) { while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {} if (WIFEXITED(st)) rc = WEXITSTATUS(st); }
        if (rc == 0) {
            cairo_surface_t* png = cairo_image_surface_create_from_png(path.c_str());
            if (cairo_surface_status(png) == CAIRO_STATUS_SUCCESS) {
                cairo_surface_flush(png);
                const int n = cairo_image_surface_get_width(png), h = cairo_image_surface_get_height(png), stride = cairo_image_surface_get_stride(png);
                if (n == h && n >= 21 && n <= 177) {
                    grid.n = n; grid.dark.resize(static_cast<size_t>(n) * n);
                    const auto* pixels = cairo_image_surface_get_data(png);
                    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
                        const uint32_t px = *reinterpret_cast<const uint32_t*>(pixels + y * stride + x * 4);
                        grid.dark[static_cast<size_t>(y) * n + x] = ((px >> 16) & 255) < 128;
                    }
                    layout = m3qr::layout(grid, static_cast<int>(style.blockShapes.size()));
                    opened = Clock::now();
                }
            }
            cairo_surface_destroy(png);
        }
        unlink(path.c_str());
        if (!grid.n) status = rc == 127 ? tr("QR code generator is not installed") : tr("Could not make a QR code");
        return grid.n != 0;
    }
    void drawQr(cairo_t* cr, double x, double y, double side) {
        const m3qr::Style st = qrStyle();
        const double sc = hidpi::scaleOf(cr);
        auto sameColors = [](const m3qr::Style& a, const m3qr::Style& b) {
            return a.container == b.container && a.tones[0] == b.tones[0] && a.tones[1] == b.tones[1] && a.tones[2] == b.tones[2] && a.faint == b.faint && a.finder == b.finder;
        };
        if (!qrStill || qrStillSide != side || qrStillScale != sc || !sameColors(qrStillStyle, st)) {
            const int px = static_cast<int>(std::ceil(side * sc));
            cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
            cairo_surface_set_device_scale(img, sc, sc);
            cairo_t* ic = cairo_create(img);
            m3qr::draw(ic, grid, layout, 0, 0, side, st, qrShape, m3qr::kStill);
            cairo_destroy(ic);
            qrStill.reset(img, cairo_surface_destroy);
            qrStillSide = side; qrStillScale = sc; qrStillStyle = st;
        }
        cairo_set_source_surface(cr, qrStill.get(), x, y);
        cairo_paint(cr);
        m3qr::draw(cr, grid, layout, x, y, side, st, qrShape, m3qr::kMoving);
        qrShown = true;
        qrDrawn = Clock::now();
    }
    void draw(cairo_t* cr, Rect r) override {
        qrShown = false;
        const double pad = 28, gap = 24;
        const bool sideBySide = r.w >= 900 && r.h >= 440;
        const double maxQr = std::max(0.0, std::min({300.0, r.w * 0.32, sideBySide ? r.h - 330 : r.h - 386}));
        const double qrSide = std::min(300.0, std::max(0.0, maxQr));
        const double rightX = sideBySide ? r.w - pad - qrSide : pad;
        const double leftW = sideBySide ? std::max(0.0, rightX - pad - gap) : std::max(0.0, r.w - 2 * pad);
        text(cr, tr("Make a QR code"), pad, 24, 28, true, g.color("on_surface"));
        text(cr, tr("Enter text or a link. Scan the code with any camera app."), pad, 62, 15, false, g.color("on_surface_variant"), leftW);
        field = {pad, 112, leftW, 58};
        rrect(cr, field.x, field.y, field.w, field.h, 16);
        src(cr, focused ? g.color("secondary_container") : g.color("surface_container_high")); cairo_fill(cr);
        const Rect textBox{field.x + 16, field.y + 8, std::max(0.0, field.w - 32), field.h - 16};
        const std::string shown = value.empty() ? tr("Text or URL") : value;
        if (value.empty()) {
            double tw = 0, th = 0;
            measure(shown, 16, false, 0, tw, th);
            text(cr, shown, textBox.x, textBox.y + (textBox.h - th) / 2, 16, false, g.color("on_surface_variant"), textBox.w);
            textScroll = 0;
            if (focused && lastCaret) {
                src(cr, g.color("primary"));
                cairo_rectangle(cr, textBox.x, textBox.y + (textBox.h - 22) / 2, 2, 22);
                cairo_fill(cr);
            }
        } else {
            double prefixW = 0, prefixH = 0, totalW = 0, totalH = 0;
            measure(value.substr(0, std::min(caret, value.size())), 16, false, 0, prefixW, prefixH);
            measure(value, 16, false, 0, totalW, totalH);
            const double visibleW = textBox.w;
            if (prefixW - textScroll < 0) textScroll = prefixW;
            else if (prefixW - textScroll > visibleW - 2) textScroll = prefixW - std::max(0.0, visibleW - 2);
            textScroll = std::clamp(textScroll, 0.0, std::max(0.0, totalW - visibleW));
            cairo_save(cr);
            cairo_rectangle(cr, textBox.x, textBox.y, textBox.w, textBox.h);
            cairo_clip(cr);
            PangoLayout* layoutText = pango_cairo_create_layout(cr);
            setFont(layoutText, 16, false);
            pango_layout_set_single_paragraph_mode(layoutText, TRUE);
            pango_layout_set_text(layoutText, value.data(), static_cast<int>(value.size()));
            src(cr, g.color("on_secondary_container"));
            cairo_move_to(cr, textBox.x - textScroll, textBox.y + (textBox.h - totalH) / 2);
            pango_cairo_show_layout(cr, layoutText);
            g_object_unref(layoutText);
            if (focused && (lastCaret || !g.imePreedit.empty())) {
                const double cx = textBox.x + prefixW - textScroll;
                src(cr, g.color("primary"));
                cairo_rectangle(cr, std::clamp(cx, textBox.x, textBox.x + textBox.w - 2),
                                textBox.y + (textBox.h - 22) / 2, 2, 22);
                cairo_fill(cr);
            }
            cairo_restore(cr);
        }
        makeButton = {pad, 190, 152, 48};
        rrect(cr, makeButton.x, makeButton.y, makeButton.w, makeButton.h, makeState.corner(makeButton.h, 8));
        src(cr, g.color("primary")); cairo_fill(cr);
        src(cr, g.color("on_primary"));
        maskIconBox(cr, iconMask("qr-code", 20, false), makeButton.x + 16, makeButton.y + 14, 20, 20);
        text(cr, tr("Create code"), makeButton.x + 46, makeButton.y + 15, 15, true, g.color("on_primary"));
        if (!status.empty()) text(cr, status, pad, 258, 14, false, g.color("error"), leftW);
        if (grid.n && qrSide >= 64) {
            const double x = rightX, y = sideBySide ? 112 : 292;
            if (y + qrSide + 94 <= r.h) {
                rrect(cr, x - 16, y - 16, qrSide + 32, qrSide + 32, 28);
                src(cr, g.color("surface_container_high")); cairo_fill(cr);
                drawQr(cr, x, y, qrSide);
                text(cr, tr("Ready to scan"), x, y + qrSide + 24, 16, true, g.color("on_surface"));
                copyButton = {x, y + qrSide + 54, 112, 40};
                saveButton = {x + 124, y + qrSide + 54, 112, 40};
                for (const auto& pair : {std::pair{copyButton, &copyState}, std::pair{saveButton, &saveState}}) {
                    const auto& b = pair.first; const auto& i = *pair.second;
                    rrect(cr, b.x, b.y, b.w, b.h, i.corner(b.h, 8));
                    src(cr, g.color("secondary_container")); cairo_fill(cr);
                    cairo_new_path(cr); rrect(cr,b.x,b.y,b.w,b.h,b.h/2); src(cr,g.color("on_secondary_container"),i.layer()); cairo_fill(cr);
                }
                text(cr, tr("Copy text"), copyButton.x + 16, copyButton.y + 11, 14, true, g.color("on_secondary_container"));
                text(cr, tr("Save image"), saveButton.x + 14, saveButton.y + 11, 14, true, g.color("on_secondary_container"));
            } else copyButton = saveButton = {};
        }
    }
    void invalidate() { grid = {}; status.clear(); qrStill.reset(); }
    bool click(double x, double y, bool press) override {
        if (!press) return false;
        if (field.contains(x,y)) { focused = true; restartCaret(); return true; }
        if (makeButton.contains(x,y)) { focused = false; encode(); return true; }
        if (grid.n && copyButton.contains(x,y)) {
            if (!trRunSync({"wl-copy", "--", value}, "", nullptr, 3000)) status = tr("Could not copy text");
            return true;
        }
        if (grid.n && saveButton.contains(x,y)) {
            const char* xdg = std::getenv("XDG_PICTURES_DIR");
            const std::string dir = xdg && *xdg ? xdg : homeDir() + "/Pictures";
            std::error_code ec; std::filesystem::create_directories(dir, ec);
            const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(Clock::now().time_since_epoch()).count();
            std::string path;
            int reserved = -1;
            for (int i = 1; i < 1000 && reserved < 0; ++i) {
                path = dir + "/qr-code-" + std::to_string(stamp) + (i == 1 ? "" : "-" + std::to_string(i)) + ".png";
                reserved = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
                if (reserved < 0 && errno != EEXIST) break;
            }
            if (reserved >= 0) close(reserved);
            cairo_surface_t* png = makePngSurface(640);
            const bool ok = reserved >= 0 && png && cairo_surface_write_to_png(png, path.c_str()) == CAIRO_STATUS_SUCCESS;
            if (png) cairo_surface_destroy(png);
            if (!ok && reserved >= 0) unlink(path.c_str());
            status = ok ? tr("Saved QR image") : tr("Could not save image");
            return true;
        }
        focused = false;
        return false;
    }
    bool key(const KeyEvent& k) override {
        if (!focused) return false;
        if (k.ctrl && k.sym == XKB_KEY_v) {
            std::string paste;
            if (trRunSync({"wl-paste", "-n", "-t", "text"}, "", &paste, 1500) && !paste.empty() && paste.size() <= 2048 - (selectedAll ? 0 : value.size())) {
                if (selectedAll) { value.clear(); caret = 0; selectedAll = false; }
                value.insert(caret, paste); caret += paste.size(); invalidate(); restartCaret();
            }
            return true;
        }
        if (k.ctrl && k.sym == XKB_KEY_a) { selectedAll = true; restartCaret(); return true; }
        if (k.sym == XKB_KEY_BackSpace) {
            if (selectedAll) { value.clear(); caret = 0; selectedAll = false; invalidate(); restartCaret(); return true; }
            if (caret) { const size_t prev = trPrevChar(value,caret); value.erase(prev,caret-prev); caret = prev; invalidate(); restartCaret(); }
            return true;
        }
        if (k.sym == XKB_KEY_Delete) {
            if (selectedAll) { value.clear(); caret = 0; selectedAll = false; invalidate(); restartCaret(); return true; }
            if (caret < value.size()) { value.erase(caret,trNextChar(value,caret)-caret); invalidate(); restartCaret(); }
            return true;
        }
        if (k.sym == XKB_KEY_Left) { selectedAll = false; caret = trPrevChar(value,caret); restartCaret(); return true; }
        if (k.sym == XKB_KEY_Right) { selectedAll = false; caret = trNextChar(value,caret); restartCaret(); return true; }
        if (k.sym == XKB_KEY_Home) { selectedAll = false; caret = 0; restartCaret(); return true; }
        if (k.sym == XKB_KEY_End) { selectedAll = false; caret = value.size(); restartCaret(); return true; }
        if (k.sym == XKB_KEY_Return || k.sym == XKB_KEY_KP_Enter) { focused = false; encode(); return true; }
        if (!k.ctrl && !k.alt && !k.text.empty() && value.size() + k.text.size() <= 2048) {
            if (selectedAll) { value.clear(); caret = 0; selectedAll = false; }
            value.insert(caret,k.text); caret += k.text.size(); invalidate(); restartCaret(); return true;
        }
        return false;
    }
    bool grabsKeys() const override { return focused; }
    bool imeContext(ImeContext& c) override { c = imeField(value,caret,{field.x + 16,field.y + 12,2,28}); if (selectedAll) c.anchor = 0; return focused; }
    void imeEdit(const ImeEdit& e) override {
        auto rep = imeReplacement(value,selectedAll ? 0 : caret,selectedAll ? value.size() : caret,e);
        value.replace(rep.first,rep.last-rep.first,rep.text); caret = rep.first + rep.text.size(); selectedAll = false; invalidate(); restartCaret();
    }
    Cursor cursorAt(double x, double y) const { return field.contains(x,y) ? Cursor::Text : Cursor::Default; }
    Cursor cursor(double x, double y) const override { return cursorAt(x,y); }
};
