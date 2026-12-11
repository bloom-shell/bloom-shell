// Real game overlay output selection, without a compositor or live input.
#define main bloom_application_main
#include "../../src/main.cpp"
#undef main

int main() {
    int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
    App app{};
    CHECK(gameOverlayBar(app, "DP-1 0 0\n") == nullptr);
    CHECK(gameOverlayBar(app, "") == nullptr);
    auto dp1 = std::make_unique<Bar>();
    auto dp3 = std::make_unique<Bar>();
    dp1->connector = "DP-1";
    dp3->connector = "DP-3";
    dp1->output = reinterpret_cast<wl_output*>(uintptr_t{1});
    dp3->output = reinterpret_cast<wl_output*>(uintptr_t{3});
    Bar* first = dp1.get();
    Bar* third = dp3.get();
    app.bars.push_back(std::move(dp1));
    app.bars.push_back(std::move(dp3));
    for (int order = 0; order < 2; ++order) {
        for (Bar* preferred : {first, third}) {
            first->surface = nullptr;
            third->surface = nullptr;
            preferred->surface = reinterpret_cast<wl_surface*>(uintptr_t{1});
            CHECK(mainBar(app) == preferred);
            CHECK(gameOverlayBar(app, "DP-1 0 0\n") == first);
            CHECK(gameOverlayBar(app, "DP-3 1920 0\n") == third);
            CHECK(gameOverlayBar(app, "DP-3\n") == third);
            CHECK(gameOverlayBar(app, "DP-1") == first);
            CHECK(gameOverlayBar(app, "missing 0 0") == preferred);
            CHECK(gameOverlayBar(app, "") == preferred);
            CHECK(gameOverlayBar(app, "\n") == preferred);
        }
        std::swap(app.bars[0], app.bars[1]);
    }
    first->surface = reinterpret_cast<wl_surface*>(uintptr_t{1});
    third->surface = nullptr;
    third->output = nullptr;
    CHECK(gameOverlayBar(app, "DP-3 1920 0\n") == first);
    // An invalid matching bar must not hide a later valid match.
    first->connector = "DP-3";
    std::swap(app.bars[0], app.bars[1]);
    CHECK(gameOverlayBar(app, "DP-3 1920 0\n") == first);
    first->surface = nullptr;
    return failures ? 1 : 0;
}
