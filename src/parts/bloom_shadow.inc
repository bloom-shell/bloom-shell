// The soft shadow under a card whose size changes while it animates (the launcher, the notification panel, the audio menu, the media
// panel). Upstream blurs a new shadow mask for the card's exact size (makeShadowMask), so every frame of a resize blurred one: up to
// 4-6 ms of a 5.5 ms frame at 180 Hz for the launcher. Here a mask of one fixed size per corner radius is blurred once and put down in
// nine parts: the corners as they are, the edges repeated from a band where the blur no longer reaches the corners (its rows or columns
// are all alike there), the middle filled solid. Cards smaller than that fixed size get their exact mask, cached per owner.
// The caller sets the source (the shadow's color and alpha) first, as for upstream's cairo_mask_surface.
// Part of main.cpp: included at the end, inside its anonymous namespace.

struct BloomShadowParts {
    double size = 0;  // the side of the square card the parts come from
    int split = 0;    // where the near parts end and the far parts begin, mask pixels
    cairo_surface_t* whole = nullptr;   // the mask (the corners come from it)
    cairo_surface_t* top = nullptr;     // kTile wide: the band column repeated, rows 0..split
    cairo_surface_t* bottom = nullptr;  // rows split..end
    cairo_surface_t* left = nullptr;    // kTile high: the band row repeated, columns 0..split
    cairo_surface_t* right = nullptr;   // columns split..end
    static constexpr int kTile = 128;
};

const BloomShadowParts& bloomShadowParts(double radius) {
    static std::map<int, BloomShadowParts> all;
    const int key = static_cast<int>(std::lround(radius * 4));
    if (auto it = all.find(key); it != all.end()) return it->second;
    BloomShadowParts& S = all[key];
    constexpr int kBlur = 15;  // how far the blur reaches (makeShadowMaskOf: three passes of radius 5)
    S.size = std::ceil(2 * radius) + 2 * kBlur + 16;
    S.whole = makeShadowMask(S.size, S.size, radius);
    const int mw = cairo_image_surface_get_width(S.whole), mh = cairo_image_surface_get_height(S.whole);
    S.split = mw / 2;
    const int band = S.split;  // (the middle of the band where rows and columns no longer change)
    cairo_surface_flush(S.whole);
    const unsigned char* src = cairo_image_surface_get_data(S.whole);
    const int ss = cairo_image_surface_get_stride(S.whole);
    auto strip = [&](int w, int h, auto&& value) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
        unsigned char* d = cairo_image_surface_get_data(s);
        const int ds = cairo_image_surface_get_stride(s);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) d[y * ds + x] = value(x, y);
        cairo_surface_mark_dirty(s);
        return s;
    };
    S.top = strip(BloomShadowParts::kTile, S.split, [&](int, int y) { return src[y * ss + band]; });
    S.bottom = strip(BloomShadowParts::kTile, mh - S.split, [&](int, int y) { return src[(S.split + y) * ss + band]; });
    S.left = strip(S.split, BloomShadowParts::kTile, [&](int x, int) { return src[band * ss + x]; });
    S.right = strip(mw - S.split, BloomShadowParts::kTile, [&](int x, int) { return src[band * ss + S.split + x]; });
    return S;
}

// Puts `m` down at (x, y) inside the box (bx, by, bw, bh), repeated every `stepX` / `stepY` (0: once).
void bloomMaskTiled(cairo_t* cr, cairo_surface_t* m, double bx, double by, double bw, double bh, double x, double y, double stepX, double stepY) {
    if (bw <= 0 || bh <= 0) return;
    cairo_save(cr);
    cairo_rectangle(cr, bx, by, bw, bh);
    cairo_clip(cr);
    for (double ty = y; ty < by + bh; ty += stepY > 0 ? stepY : 1e9)
        for (double tx = x; tx < bx + bw; tx += stepX > 0 ? stepX : 1e9) cairo_mask_surface(cr, m, tx, ty);
    cairo_restore(cr);
}

// The shadow of a w x h card with corners of `radius` whose top-left is at (cardX, cardY), where upstream put makeShadowMask's mask
// (kLaunShadow around the card, 2 px down). `owner` keys the exact mask of a small card.
void bloomShadow(cairo_t* cr, const void* owner, double w, double h, double radius, double cardX, double cardY) {
    const double x = cardX - kLaunShadow, y = cardY - kLaunShadow + 2;
    const BloomShadowParts& S = bloomShadowParts(radius);
    if (w < S.size || h < S.size) {
        struct Exact { cairo_surface_t* mask = nullptr; int w = 0, h = 0; double radius = 0; };
        static std::map<const void*, Exact> exact;
        Exact& e = exact[owner];
        if (!e.mask || e.w != static_cast<int>(w) || e.h != static_cast<int>(h) || e.radius != radius) {
            if (e.mask) cairo_surface_destroy(e.mask);
            e = {makeShadowMask(w, h, radius), static_cast<int>(w), static_cast<int>(h), radius};
        }
        cairo_mask_surface(cr, e.mask, x, y);
        return;
    }
    const double mw = cairo_image_surface_get_width(S.whole), mh = cairo_image_surface_get_height(S.whole);
    const double W = static_cast<int>(w) + 2 * kLaunShadow, H = static_cast<int>(h) + 2 * kLaunShadow, sp = S.split;
    const double farW = mw - sp, farH = mh - sp, midW = W - sp - farW, midH = H - sp - farH;
    const double rx = x + W - farW, by = y + H - farH;  // where the right column and the bottom row of parts start
    const double tile = BloomShadowParts::kTile;
    bloomMaskTiled(cr, S.whole, x, y, sp, sp, x, y, 0, 0);                       // top left
    bloomMaskTiled(cr, S.whole, rx, y, farW, sp, rx - sp, y, 0, 0);              // top right
    bloomMaskTiled(cr, S.whole, x, by, sp, farH, x, by - sp, 0, 0);              // bottom left
    bloomMaskTiled(cr, S.whole, rx, by, farW, farH, rx - sp, by - sp, 0, 0);     // bottom right
    bloomMaskTiled(cr, S.top, x + sp, y, midW, sp, x + sp, y, tile, 0);          // top edge
    bloomMaskTiled(cr, S.bottom, x + sp, by, midW, farH, x + sp, by, tile, 0);   // bottom edge
    bloomMaskTiled(cr, S.left, x, y + sp, sp, midH, x, y + sp, 0, tile);         // left edge
    bloomMaskTiled(cr, S.right, rx, y + sp, farW, midH, rx, y + sp, 0, tile);    // right edge
    if (midW > 0 && midH > 0) {                                                  // the middle (the mask is solid there)
        cairo_rectangle(cr, x + sp, y + sp, midW, midH);
        cairo_fill(cr);
    }
}
