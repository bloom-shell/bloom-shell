#pragma once
// The modules of a QR code for m3qr.h, made with zxing-cpp (3 and later write codes; older ones only read). Shared by the shell's QR card
// and Tools' QR page. The code gets error correction H, which keeps it readable under m3qr's rounded marks; a text too long for H falls
// back to M. Without a writer (no zxing-cpp, or one that only reads) m3qr::encode returns false and m3qr::kCanEncode is false.

#include "m3qr.h"

#include <string>

#ifdef BLOOM_HAVE_ZXING
#if __has_include(<ZXing/Version.h>)
#include <ZXing/Version.h>
#endif
#if defined(ZXING_VERSION_MAJOR) && ZXING_VERSION_MAJOR >= 3 && defined(ZXING_WRITERS)
#include <ZXing/CreateBarcode.h>
#define BLOOM_HAVE_QR_WRITER 1
#endif
#endif

namespace m3qr {

#ifdef BLOOM_HAVE_QR_WRITER
inline constexpr bool kCanEncode = true;
#else
inline constexpr bool kCanEncode = false;
#endif

inline bool encode(const std::string& text, Grid& grid) {
    grid = {};
#ifdef BLOOM_HAVE_QR_WRITER
    for (const char* level : {"ecLevel=H", "ecLevel=M"}) {
        try {
            const auto code = ZXing::CreateBarcodeFromText(text, ZXing::CreatorOptions(ZXing::BarcodeFormat::QRCode, level));
            const auto symbol = code.symbol();
            if (symbol.width() < 21 || symbol.width() != symbol.height()) continue;
            grid.n = symbol.width();
            grid.dark.assign(static_cast<size_t>(grid.n) * grid.n, 0);
            for (int y = 0; y < grid.n; y++)
                for (int x = 0; x < grid.n; x++) grid.dark[static_cast<size_t>(y) * grid.n + x] = symbol.data(x, y)[0] < 128;
            return true;
        } catch (...) {}
    }
#else
    (void)text;
#endif
    return false;
}

}  // namespace m3qr
