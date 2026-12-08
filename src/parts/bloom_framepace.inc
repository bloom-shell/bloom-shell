// Animation frames of the shell at the refresh rate of the fastest screen instead of a fixed 60 fps. Upstream's loop asks for "a frame
// in 16 ms" while something moves (timeoutMs <= 16); here that wait ends on the next tick of a grid at the screen's frame period, so a
// 180 Hz screen gets ~180 steps a second. The popups that pace themselves with frame callbacks (hidpi::PopupRender) then draw every
// refresh; the others draw once per tick, never more often than the screen shows.
// Part of main.cpp: included at the end, inside its anonymous namespace.

std::map<const void*, int32_t> g_bloomRefresh;  // the current mode's refresh of each screen, mHz

void bloomOutputRefresh(const void* output, uint32_t flags, int32_t mHz) {
    if ((flags & WL_OUTPUT_MODE_CURRENT) && mHz > 0) g_bloomRefresh[output] = mHz;
}

void bloomFramePace(int& timeoutMs) {
    if (timeoutMs <= 0 || timeoutMs > 16) return;  // (no frame wanted: idle, or a longer timer)
    int32_t mHz = 60000;
    for (const auto& [output, hz] : g_bloomRefresh) mHz = std::max(mHz, hz);
    if (mHz <= 61000) return;  // (60 Hz: upstream's 16 ms is right)
    using namespace std::chrono;
    const auto period = duration_cast<steady_clock::duration>(duration<double>(1000.0 / mHz));
    static steady_clock::time_point next{};
    const auto now = steady_clock::now();
    if (next <= now) next = next + period > now ? next + period : now + period;  // (on the grid, or a fresh one after a rest)
    const int wait = static_cast<int>(std::ceil(duration<double, std::milli>(next - now).count()));
    timeoutMs = std::min(timeoutMs, std::max(1, wait));
}
