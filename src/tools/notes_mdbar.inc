namespace notes_ui {
constexpr double kMdBtn = 34, kMdPad = 6, kMdGap = 2, kMdSep = 13, kMdBarH = kMdBtn + 2 * kMdPad;
constexpr double kMdBottom = 14, kMdAbove = 10;

struct MdTool {
    MdAct act;
    const char* icon;
    const char* tip;
    const char* keys;
};

constexpr MdTool kMdTools[] = {
    {MdAct::Bold, "text-bold", "Bold", "Ctrl+B"},
    {MdAct::Italic, "text-italic", "Italic", "Ctrl+I"},
    {MdAct::Strike, "text-cross", "Strikethrough", "Ctrl+Shift+X"},
    {MdAct::Code, "code", "Code", "Ctrl+`"},
    {MdAct::Heading, "hashtag/heading", "Heading", ""},
    {MdAct::Bullet, "list", "Bulleted list", ""},
    {MdAct::Numbered, "list-1", "Numbered list", ""},
    {MdAct::Task, "checklist", "Checklist", ""},
    {MdAct::Quote, "chat-line/quote", "Quote", ""},
    {MdAct::Link, "link", "Link", "Ctrl+K"},
    {MdAct::CodeBlock, "code-square", "Code block", ""},
    {MdAct::Rule, "minus-square/hr", "Divider line", ""},
};
constexpr int kMdGroups[] = {4, 1, 4, 3};
constexpr int kMdToolCount = static_cast<int>(sizeof kMdTools / sizeof kMdTools[0]);

struct MdBar {
    struct Btn { int tool; Rect r; };
    std::vector<Btn> btns;
    std::vector<double> seps;
    Rect bar{};
    int hover = -1, pressed = -1;

    void layout(double W, const Rect& card) {
        btns.clear();
        seps.clear();
        int groups = static_cast<int>(sizeof kMdGroups / sizeof kMdGroups[0]);
        auto widthOf = [&](int n) {
            double w = 2 * kMdPad;
            int count = 0;
            for (int gi = 0; gi < n; gi++) {
                w += kMdGroups[gi] * kMdBtn + (kMdGroups[gi] - 1) * kMdGap + (gi ? kMdSep : 0);
                count += kMdGroups[gi];
            }
            (void)count;
            return w;
        };
        while (groups > 1 && widthOf(groups) > W - 32) groups--;
        const double w = widthOf(groups);
        bar = {card.x + (W - w) / 2, card.y + card.h - kMdBottom - kMdBarH, w, kMdBarH};
        double x = bar.x + kMdPad;
        int tool = 0;
        for (int gi = 0; gi < groups; gi++) {
            if (gi) { seps.push_back(x + (kMdSep - 1) / 2.0 - 0.5); x += kMdSep; }
            for (int i = 0; i < kMdGroups[gi]; i++) {
                btns.push_back({tool++, {x, bar.y + kMdPad, kMdBtn, kMdBtn}});
                x += kMdBtn + (i + 1 < kMdGroups[gi] ? kMdGap : 0);
            }
        }
    }
    int hit(double x, double y) const {
        for (size_t i = 0; i < btns.size(); i++) if (btns[i].r.contains(x, y)) return static_cast<int>(i);
        return -1;
    }
    bool over(double x, double y) const { return bar.contains(x, y); }

    void draw(cairo_t* cr, const Color& bg, const Color& fg, unsigned on) const {
        const Color bar0 = mix(fg, bg, 0.12);
        rrect(cr, bar.x, bar.y, bar.w, bar.h, bar.h / 2);
        src(cr, bar0);
        cairo_fill(cr);
        for (double sx : seps) {
            rrect(cr, sx, bar.y + (bar.h - 18) / 2, 1.5, 18, 0.75);
            src(cr, fg, 0.28);
            cairo_fill(cr);
        }
        for (size_t i = 0; i < btns.size(); i++) {
            const MdTool& t = kMdTools[btns[i].tool];
            const Rect& r = btns[i].r;
            const bool active = (on >> btns[i].tool) & 1u, hot = static_cast<int>(i) == hover, down = static_cast<int>(i) == pressed;
            if (active || hot || down) {
                cairo_new_sub_path(cr);
                cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
                src(cr, active ? g.color("primary") : mix(fg, bar0, down ? 0.34 : 0.2), active && !hot && !down ? 1.0 : 1.0);
                cairo_fill(cr);
            }
            const Color ink = active ? g.color("on_primary") : fg;
            icon(cr, t.icon, r.x + (r.w - 20) / 2, r.y + (r.h - 20) / 2, 20, ink, active);
        }
    }
};
}
