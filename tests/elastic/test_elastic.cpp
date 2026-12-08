// The scroll position with its rubber band and smooth wheel (src/elastic.h).
#include "../../src/elastic.h"

#include <cstdio>
#include <thread>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static void settle(Elastic& e) {
    for (int i = 0; i < 120 && e.over != 0; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        e.step();
    }
}

int main() {
    Elastic e;
    e.max = 1000;
    e.by(45);                                   // a wheel notch: the position is there at once, the content slides to it
    CHECK(e.pos == 45);
    CHECK(e.off() == 0);
    e.step();
    CHECK(e.off() > 0 && e.off() < 45);
    e.by(45);                                   // a second notch mid-slide: no jump back
    CHECK(e.pos == 90 && e.off() < 45);
    settle(e);
    CHECK(e.over == 0 && e.off() == 90);

    e.by(6);                                    // a touchpad step: no lag
    CHECK(e.pos == 96 && e.off() == 96);

    e.reset();
    e.by(-45);                                  // past the top: only the band
    CHECK(e.pos == 0 && e.over < 0 && e.glide == 0);
    settle(e);
    CHECK(e.over == 0);

    e.by(45);
    e.over = 0;                                 // a page that drops the offset (page change) drops the slide too
    e.step();
    CHECK(e.over == 0 && e.glide == 0 && e.band == 0);

    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
