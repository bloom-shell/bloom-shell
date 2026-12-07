#pragma once
#include <cstdint>
#include <set>
#include <vector>

// Protocol provenance, not a time debounce. Some compositors replay a held tip
// after changing client surfaces: out, then explicit in/down at the exact same
// hardware frame timestamp. Preserve that contact without replaying its action.
struct TabletContact {
    enum Kind { In, Down, Up, Out };
    struct Raw { Kind kind; uint64_t id; };
    std::vector<Raw> pending;
    uint64_t nextId = 0;
    bool down = false, suppressed = false, bridge = false;
    uint32_t outTime = 0;

    uint64_t event(Kind kind) {
        const auto id = ++nextId;
        pending.push_back({kind, id});
        return id;
    }
    std::set<uint64_t> frame(uint32_t time) {
        std::set<uint64_t> accepted;
        if (bridge && outTime != time) bridge = false;
        bool contactInSegment = down, candidate = false;
        for (auto raw : pending) {
            switch (raw.kind) {
            case In:
                candidate = bridge && outTime == time;
                bridge = false;
                down = suppressed = contactInSegment = false;
                break;
            case Down:
                contactInSegment = true;
                if (down) break;
                down = true;
                suppressed = candidate;
                candidate = false;
                if (!suppressed) accepted.insert(raw.id);
                break;
            case Up:
                if (!down) break;
                down = false;
                if (!suppressed) accepted.insert(raw.id);
                suppressed = false;
                candidate = false;
                break;
            case Out:
                bridge = contactInSegment;
                outTime = time;
                down = suppressed = candidate = contactInSegment = false;
                break;
            }
        }
        pending.clear();
        return accepted;
    }
};
