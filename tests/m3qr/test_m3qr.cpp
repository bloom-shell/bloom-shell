// The expressive QR code (src/m3qr.h) stays readable: codes of a few sizes, drawn through a whole loop of the animation, are read back by
// zxing-cpp at full size and at a third of it. `meson test -C build m3qr` (built when zxing-cpp is found).
#include <ZXing/CreateBarcode.h>
#include <ZXing/ReadBarcode.h>
#include <cairo.h>

#include <cstdio>
#include <string>

#include "../../src/m3qr.h"
#include "../../src/shapes.h"

static bool readsBack(cairo_surface_t* img, const std::string& text) {
    cairo_surface_flush(img);
    const ZXing::ImageView view(cairo_image_surface_get_data(img), cairo_image_surface_get_width(img), cairo_image_surface_get_height(img),
                                static_cast<ZXing::ImageFormat>(0x04020100), cairo_image_surface_get_stride(img));
    const auto found = ZXing::ReadBarcodes(view, ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::QRCode).setTryHarder(false));
    return !found.empty() && found[0].text() == text;
}

int main() {
    const auto& table = shapes::table(SOURCE_ROOT "/assets");
    int failures = 0;
    for (const std::string text : {"hello", "https://github.com/NEDOSTUPN0/Rechenkern", "WIFI:T:WPA;S:Bloom Home;P:correct horse battery staple;;"}) {
        const auto code = ZXing::CreateBarcodeFromText(text, ZXing::CreatorOptions(ZXing::BarcodeFormat::QRCode, "ecLevel=H"));
        const auto symbol = code.symbol();
        m3qr::Grid g;
        g.n = symbol.width();
        g.dark.resize(g.n * g.n);
        for (int y = 0; y < g.n; y++)
            for (int x = 0; x < g.n; x++) g.dark[y * g.n + x] = symbol.data(x, y)[0] < 128;
        m3qr::Style style;
        const auto lay = m3qr::layout(g, static_cast<int>(style.blockShapes.size()));
        constexpr int kFrames = 24, kSize = 600;
        int full = 0, third = 0;
        for (int f = 0; f < kFrames; f++) {
            cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kSize, kSize);
            cairo_t* cr = cairo_create(img);
            cairo_set_source_rgb(cr, 0.09, 0.09, 0.11);
            cairo_paint(cr);
            style.t = f * m3qr::kLoop / kFrames;
            m3qr::draw(cr, g, lay, 8, 8, kSize - 16, style, [&](cairo_t* c, const std::string& n, double x, double y, double s) { shapes::path(c, table, n, x, y, s); });
            cairo_destroy(cr);
            full += readsBack(img, text);
            cairo_surface_t* small = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kSize / 3, kSize / 3);
            cr = cairo_create(small);
            cairo_scale(cr, 1.0 / 3, 1.0 / 3);
            cairo_set_source_surface(cr, img, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_destroy(cr);
            third += readsBack(small, text);
            cairo_surface_destroy(small);
            cairo_surface_destroy(img);
        }
        std::printf("%dx%d: read %d/%d at full size, %d/%d at a third\n", g.n, g.n, full, kFrames, third, kFrames);
        if (full != kFrames || third != kFrames) failures++;
    }
    std::printf(failures ? "FAIL\n" : "ok\n");
    return failures ? 1 : 0;
}
