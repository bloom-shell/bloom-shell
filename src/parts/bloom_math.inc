// The launcher's calculator engine (Settings > Services > Search > Calculator): qalc, upstream's, or Rechenkern, a natural language
// calculator (github.com/NEDOSTUPN0/Rechenkern). Rechenkern reads whole phrases ("5 km in miles", "time in tokyo", "10 usd to eur"),
// so every query is asked; an answer to a phrase (or a number) goes on top as a card, like the QML shell's: what it was worked out from
// and what it came to, with the long names of both sides. A misspelled place comes back as an error with the fix to apply.
// Rechenkern starts in about 2 ms, so it runs once per expression through upstream's qalc pipe (`--serve` with the line on stdin, for
// the "clock" flag); an answer that follows the clock is asked again every second while it shows, and the exchange rates it reads
// offline are refreshed every 6 hours.
// Part of main.cpp: included at the end, inside its anonymous namespace.

#include "../rechenkern.h"

struct BloomMath {
    std::string raw;        // the reply last parsed (L.mathResult)
    rechenkern::Reply reply;
    bool parsed = false;
    std::chrono::steady_clock::time_point asked{}, ratesNext{};
    bool found = false;
    std::chrono::steady_clock::time_point foundAt{};
};
BloomMath g_bloomMath;

bool bloomRechenkernFound() {
    BloomMath& M = g_bloomMath;
    const auto now = std::chrono::steady_clock::now();
    if (M.foundAt != std::chrono::steady_clock::time_point{} && now - M.foundAt < std::chrono::seconds(10)) return M.found;
    M.foundAt = now;
    M.found = false;
    const char* path = std::getenv("PATH");
    std::stringstream dirs(path ? path : "");
    for (std::string d; std::getline(dirs, d, ':');)
        if (!d.empty() && access((d + "/rechenkern").c_str(), X_OK) == 0) { M.found = true; break; }
    return M.found;
}
// Rechenkern answers when it is chosen and installed; qalc otherwise.
bool bloomRechenkern() { return bloomGet("mathEngine") == "rechenkern" && bloomRechenkernFound(); }

// The child of upstream's requestMath, before it runs qalc: runs Rechenkern instead (it does not return then).
void bloomMathExec(const std::string& expr, bool clock24) {
    if (!bloomRechenkern()) return;
    int in[2];
    if (pipe(in) < 0) return;
    std::string line = expr;
    for (char& c : line) if (c == '\n' || c == '\r') c = ' ';  // (a line is a question)
    line += '\n';
    if (write(in[1], line.data(), line.size()) < 0) {}
    close(in[1]);
    dup2(in[0], STDIN_FILENO);
    close(in[0]);
    // Times as the shell's clock writes them: --12h, or a locale with a 24-hour clock (Rechenkern has no flag for that).
    if (clock24) setenv("LC_TIME", (std::string("C.") + "UTF-8").c_str(), 1);  // (in two parts: not a text to translate)
    if (clock24) execlp("rechenkern", "rechenkern", "--serve", "--offline", "--convert", "home", "--date-order", "dmy", nullptr);
    else execlp("rechenkern", "rechenkern", "--serve", "--offline", "--convert", "home", "--12h", "--date-order", "mdy", nullptr);
}

// Whether the query goes to the calculator at all. Rechenkern: anything but another prefix's query.
bool bloomIsMathQuery(const App&, const std::string& q) {
    if (looksLikeMath(q)) return true;
    if (!bloomRechenkern() || q.empty()) return false;
    const char c = q[0];
    return !(c == kPfxAction || c == kPfxApp || c == kPfxClipboard || c == kPfxEmoji || c == kPfxShell || c == kPfxWeb || c == kPfxKeybind || c == kPfxTranslate);
}

const rechenkern::Reply* bloomMathReply(const Launcher& L) {
    BloomMath& M = g_bloomMath;
    if (L.mathResult.empty()) return nullptr;
    if (L.mathResult != M.raw) {
        M.raw = L.mathResult;
        M.parsed = rechenkern::parse(M.raw, M.reply);
    }
    // An answer to an older line stays while the new one is on its way (a few ms), so the row does not blink at every key; once that
    // answer is in, an older one is dropped.
    return M.parsed && (M.reply.input == L.mathAsked || L.mathFd >= 0) ? &M.reply : nullptr;
}

// Whether the answer goes on top. Rechenkern: a number or the math prefix, as upstream, or a phrase it answered (or tripped over).
// Single words stay at the bottom: it also answers "e" or "day", far more likely the start of an app's name.
bool bloomMathFirst(const App& app, const std::string& q) {
    if (looksLikeMath(q)) return true;
    if (!bloomRechenkern()) return false;
    const rechenkern::Reply* r = bloomMathReply(app.launcher);
    if (!r || (!r->answered() && r->error.empty())) return false;
    return trimmed(q).find_first_of(" +-*/^%=") != std::string::npos;
}

// Rechenkern's row: the answer (a card when it is on top) or why there is none. False: qalc's, upstream builds it.
bool bloomMathRow(App& app, bool queryIsMath, std::vector<LauncherResult>& results) {
    if (!bloomRechenkern()) return false;
    if (!queryIsMath) return true;
    const rechenkern::Reply* rep = bloomMathReply(app.launcher);
    if (!rep) return true;
    LauncherResult r;
    r.kind = ResMath;
    if (rep->answered()) {
        r.name = rep->answer;
        r.payload = rep->copy.empty() ? rep->answer : rep->copy;
        r.type = "Math result";
        r.verb = "Copy";
        r.icon = "calculate";
        r.card = results.empty();  // (on top: nothing came before it)
    } else if (!rep->error.empty()) {
        r.name = rep->error;
        if (!r.name.empty() && r.name[0] >= 'a' && r.name[0] <= 'z') r.name[0] = static_cast<char>(r.name[0] - 'a' + 'A');
        r.payload = rechenkern::suggestionFix(app.launcher.text, rep->error);
        r.type = "Can't calculate";
        r.verb = r.payload.empty() ? "" : "Replace";
        r.icon = "error";
        r.comment = "rechenkern-error";
    } else return true;
    results.push_back(std::move(r));
    return true;
}

// Enter on Rechenkern's row: 0 not ours, 1 done (the launcher closes), 2 done and it stays open.
int bloomMathActivate(App& app, const LauncherResult& r) {
    if (!bloomRechenkern() || r.kind != ResMath) return 0;
    Launcher& L = app.launcher;
    if (r.comment == "rechenkern-error") {
        if (r.payload.empty()) return 2;
        L.text = r.payload;  // (the misspelled word replaced by the one it meant)
        L.cursor = L.anchor = L.text.size();
        launcherTextChanged(app);
        drawLauncher(app);
        return 2;
    }
    copyToClipboard(r.payload.empty() ? r.name : r.payload);
    return 1;
}

// ---- the card ------------------------------------------------------------------------------------------------------------------------

double bloomMathCardH() { return bloomLauncherLarge() ? 150 : 136; }
// What the card adds to its row's height, when it is the first row shown.
double bloomMathCardExtra(const App& app) {
    const Launcher& L = app.launcher;
    if (L.scroll != 0 || L.results.empty() || !L.results[0].card || L.previewOpen) return 0;
    return bloomMathCardH() - kLaunItemH;
}

struct BloomMathForm {
    const char* title;
    const char* icon;
    const char* shape;
};
BloomMathForm bloomMathForm(const std::string& form) {
    if (form == "conversion") return {"Conversion", "swap_horiz", "Cookie7Sided"};
    if (form == "time_at_place" || form == "time_conversion") return {"Time zones", "schedule", "Cookie12Sided"};
    if (form == "time_difference") return {"Time difference", "more_time", "Cookie12Sided"};
    if (form == "date_shift") return {"Date", "event", "Clover4Leaf"};
    if (form == "date_interval") return {"Date interval", "date_range", "Clover4Leaf"};
    if (form == "value") return {"Value", "calculate", "SoftBurst"};
    return {"Calculation", "calculate", "SoftBurst"};
}

void bloomMathFont(PangoLayout* layout, double px, int weight) {
    PangoFontDescription* fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
    pango_font_description_set_weight(fd, weight < 500 ? PANGO_WEIGHT_NORMAL : weight < 600 ? PANGO_WEIGHT_MEDIUM : PANGO_WEIGHT_BOLD);
    pango_font_description_set_variations(fd, ("wght=" + std::to_string(weight)).c_str());
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
}
std::string bloomMarkupEscape(const std::string& s) {
    gchar* e = g_markup_escape_text(s.c_str(), -1);
    std::string out = e;
    g_free(e);
    return out;
}

// A value of one side: centred on cx, as big as fits in `w` (it shrinks before it is cut). Returns its height.
double bloomMathValue(cairo_t* cr, PangoLayout* layout, const std::string& markup, double cx, double y, double w, double px, int weight, const Color& c) {
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    int tw = 0, th = 0;
    for (double size = px;; size -= 1) {
        bloomMathFont(layout, size, weight);
        pango_layout_set_markup(layout, markup.c_str(), -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        if (tw <= w || size <= 13) break;
    }
    if (tw > w) {
        pango_layout_set_width(layout, static_cast<int>(w * PANGO_SCALE));
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        pango_layout_get_pixel_size(layout, &tw, &th);
    }
    setSource(cr, c);
    cairo_move_to(cr, std::round(cx - tw / 2.0), std::round(y));
    pango_cairo_show_layout(cr, layout);
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    return th;
}

// A label pill under a value: centred on cx when it is the only one, else starting at x. Returns its width.
double bloomMathPill(cairo_t* cr, PangoLayout* layout, const std::string& text, double x, double y, const Color& bg, double bgAlpha, const Color& ink, bool measureOnly = false) {
    bloomMathFont(layout, 11.5, 500);
    pango_layout_set_text(layout, text.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double w = tw + 16, h = 22;
    if (measureOnly) return w;
    roundedRect(cr, x, y, w, h, h / 2);
    setSource(cr, bg, bgAlpha);
    cairo_fill(cr);
    setSource(cr, ink);
    cairo_move_to(cr, std::round(x + 8), std::round(y + (h - th) / 2.0));
    pango_cairo_show_layout(cr, layout);
    return w;
}

// Draws Rechenkern's answer as a card in the launcher's row `it`. False: not a card, upstream draws the row.
bool bloomDrawMathCard(App& app, cairo_t* cr, PangoLayout* layout, const LauncherResult& r, const Rect& it, bool sel, bool hot) {
    if (!r.card || it.h < bloomMathCardH() - 1) return false;
    const rechenkern::Reply* rep = bloomMathReply(app.launcher);
    if (!rep || !rep->answered()) return false;
    const BloomMathForm form = bloomMathForm(rep->form);
    const Color ink = app.color(sel ? "on_primary_container" : "on_surface");
    const Color sub = app.color(sel ? "on_primary_container" : "on_surface_variant");

    roundedRect(cr, it.x, it.y, it.w, it.h, 24);
    setSource(cr, app.color(sel ? "primary_container" : hot ? "surface_container_highest" : "surface_container_high"));
    cairo_fill(cr);

    const double x0 = it.x + 20, w = it.w - 40, top = it.y + 16;
    // What kind of answer this is, and what Enter does with it.
    drawIcon(cr, form.icon, x0, top, 16, sub, true);
    bloomMathFont(layout, 12, 500);
    const std::string title = i18n::tr(form.title);
    pango_layout_set_text(layout, title.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    setSource(cr, sub, sel ? 0.75 : 1.0);
    cairo_move_to(cr, x0 + 22, std::round(top + (16 - th) / 2.0));
    pango_cairo_show_layout(cr, layout);
    if (sel && !r.verb.empty()) {
        drawIcon(cr, "keyboard_return", x0 + w - 16, top, 16, sub);
        const std::string verb = i18n::tr(r.verb.c_str());
        pango_layout_set_text(layout, verb.c_str(), -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        setSource(cr, sub, 0.75);
        cairo_move_to(cr, x0 + w - 16 - 6 - tw, std::round(top + (16 - th) / 2.0));
        pango_cairo_show_layout(cr, layout);
    }

    // The two sides and the shape between them.
    const bool two = rep->twoSided();
    std::string srcMarkup;
    if (two) srcMarkup = bloomMarkupEscape(rep->source.text);
    else
        for (const auto& p : rechenkern::pieces(rep->input, rep->tokens))
            srcMarkup += p.joiner ? "<span alpha=\"45%\">" + bloomMarkupEscape(p.text) + "</span>" : bloomMarkupEscape(p.text);
    const std::string tgtMarkup = bloomMarkupEscape(two ? rep->target.text : rep->answer);
    const std::string srcLabel = two ? rep->source.label : "";
    const std::string tgtLabel = two ? rep->target.label : rep->form == "date_interval" && rep->hasSource && rep->hasTarget ? rep->source.text + " → " + rep->target.text : "";
    const bool labels = !srcLabel.empty() || !tgtLabel.empty() || !rep->note.empty();

    constexpr double kShape = 44, kGap = 12, kLabelRow = 22 + 6;
    const double sideW = (w - kShape - 2 * kGap) / 2, valuePx = bloomLauncherLarge() ? 30 : 26;
    // The values (and their labels) in the middle of the space under the title; without labels the values take the middle alone.
    const double below = top + 16, block = std::max(kShape, valuePx * 1.35) + (labels ? kLabelRow : 0);
    const double vy = std::round(below + (it.y + it.h - 12 - below - block) / 2 + (std::max(kShape, valuePx * 1.35) - valuePx * 1.35) / 2);
    const double srcCx = x0 + sideW / 2, tgtCx = x0 + sideW + kGap + kShape + kGap + sideW / 2;
    const double vh = bloomMathValue(cr, layout, srcMarkup, srcCx, vy, sideW, valuePx, 450, ink);
    bloomMathValue(cr, layout, tgtMarkup, tgtCx, vy, sideW, valuePx, 650, ink);

    const double scx = x0 + sideW + kGap + kShape / 2, scy = vy + vh / 2;
    cairo_save(cr);
    cairo_translate(cr, scx, scy);
    if (sel) cairo_rotate(cr, M_PI / 2);  // (it turns when the card is picked)
    shapePath(cr, form.shape, -kShape / 2, -kShape / 2, kShape);
    setSource(cr, app.color(sel ? "primary" : "secondary_container"));
    cairo_fill(cr);
    cairo_restore(cr);
    drawIcon(cr, two ? "arrow_forward" : "equal", scx - 12, scy - 12, 24, app.color(sel ? "on_primary" : "on_secondary_container"));

    if (labels) {  // the long names, level on both sides
        const double ly = vy + vh + 6;
        const Color pillBg = sel ? app.color("on_primary_container") : app.color("secondary_container");
        const double pillAlpha = sel ? 0.12 : 1.0;
        const Color pillInk = app.color(sel ? "on_primary_container" : "on_secondary_container");
        if (!srcLabel.empty()) {
            const double pw = bloomMathPill(cr, layout, srcLabel, 0, 0, pillBg, pillAlpha, pillInk, true);
            bloomMathPill(cr, layout, srcLabel, srcCx - pw / 2, ly, pillBg, pillAlpha, pillInk);
        }
        double total = 0;
        if (!tgtLabel.empty()) total += bloomMathPill(cr, layout, tgtLabel, 0, 0, pillBg, pillAlpha, pillInk, true);
        if (!rep->note.empty()) total += (total > 0 ? 4 : 0) + bloomMathPill(cr, layout, rep->note, 0, 0, pillBg, pillAlpha, pillInk, true);
        double px = tgtCx - total / 2;
        if (!tgtLabel.empty()) px += bloomMathPill(cr, layout, tgtLabel, px, ly, pillBg, pillAlpha, pillInk) + 4;
        if (!rep->note.empty()) bloomMathPill(cr, layout, rep->note, px, ly, app.color("tertiary_container"), 1.0, app.color("on_tertiary_container"));
    }
    return true;
}

// ---- keeping answers fresh -------------------------------------------------------------------------------------------------------------

void bloomMathTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    if (!bloomRechenkern()) return;
    BloomMath& M = g_bloomMath;
    if (now >= M.ratesNext) {  // (answers use cached rates only, so a keystroke never waits on the network)
        M.ratesNext = now + std::chrono::hours(6);
        runDetached({"rechenkern", "--update-rates"});
    }
    Launcher& L = app.launcher;
    const rechenkern::Reply* r = L.open() ? bloomMathReply(L) : nullptr;
    if (!r || !r->clock || L.mathFd >= 0) return;
    const auto due = M.asked + std::chrono::seconds(1);
    if (now >= due) {  // an answer that reads the clock keeps up with it while it shows
        M.asked = now;
        const std::string expr = L.mathAsked;
        L.mathAsked.clear();
        requestMath(app, expr);
        return;
    }
    const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(due - now).count()) + 1;
    timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
}
