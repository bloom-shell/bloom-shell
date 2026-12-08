// What a QR code found by the snip overlay holds (src/qrcontent.h): `meson test -C build qrcontent`.
#include "../../src/qrcontent.h"

#include <cstdio>

static int failures = 0;
static void expect(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); failures++; }
}

int main() {
    using qrcontent::read;
    {
        const auto c = read("  https://example.org/a?b=1 \n");
        expect(c.icon == "link" && c.url == "https://example.org/a?b=1" && c.copy == c.url, "a link opens and copies itself");
    }
    expect(read("www.example.org").url == "https://www.example.org", "www. gets https://");
    expect(read("https://a b").icon == "notes", "a link with a space is text");
    {
        const auto c = read("mailto:me%40example.org?subject=hi");
        expect(c.icon == "mail" && c.display == "me@example.org" && c.copy == "me@example.org" && c.url.rfind("mailto:", 0) == 0, "mailto: shows the address");
    }
    {
        const auto c = read("TEL:+49 30 1234");
        expect(c.icon == "call" && c.display == "+49 30 1234" && c.url == "TEL:+49 30 1234", "tel: in any case");
    }
    {
        const auto c = read("WIFI:T:WPA;S:Home\\;Net;P:se\\:cret;;");
        expect(c.icon == "wifi" && c.display == "Home;Net" && c.copy == "se:cret" && c.copyText == "Copy password" && c.url.empty(), "Wi-Fi: escaped name and password");
    }
    {
        const auto c = read("WIFI:S:Open;;");
        expect(c.copy == "Open" && c.copyText == "Copy", "Wi-Fi without a password copies the name");
    }
    {
        const auto c = read("line one\n  line two");
        expect(c.icon == "notes" && c.display == "line one line two" && c.copy == "line one\n  line two" && c.url.empty(), "text: one line shown, all of it copied");
    }
    if (failures == 0) std::printf("ok\n");
    return failures == 0 ? 0 : 1;
}
