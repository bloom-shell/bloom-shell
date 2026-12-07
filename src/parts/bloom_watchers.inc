// Watchers the shell keeps running as child processes, restarted when they end.
// Part of main.cpp: included after the other bloom parts, inside its anonymous namespace.

// `pactl subscribe` (upstream's startAudioWatcher): when it ends (pactl missing from PATH, the sound server restarted) its pipe hangs up,
// and poll would report that at once on every pass, spinning the main loop at full CPU. The pipe is closed instead and the watcher started
// again a few seconds later. Called each pass before poll; `pfd` is the watcher's entry in the poll set, its revents from the last poll.
void bloomAudioWatcher(int& fd, pollfd& pfd, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    static std::chrono::steady_clock::time_point retryAt{};
    constexpr auto kRetry = std::chrono::seconds(5);
    if (fd >= 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL))) {
        close(fd);
        fd = -1;
        retryAt = now + kRetry;
    }
    if (fd < 0 && now >= retryAt) {
        fd = startAudioWatcher();
        retryAt = now + kRetry;  // (when even the pipe cannot be made)
    }
    pfd.fd = fd;
    pfd.revents = 0;
    if (fd < 0) {
        const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(retryAt - now).count()) + 1;
        timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
    }
}
