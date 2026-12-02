#pragma once

namespace bar_popup_settings {
enum Id { Clock, Weather, AI, Resources, Battery, Audio, Power, Drives, Count };
struct Entry { const char* key; const char* module; };
inline constexpr Entry entries[] = {
    {"clockPanelPosition", "clock"},
    {"weatherPanelPosition", "weather"},
    {"aiPanelPosition", "aiusage"},
    {"resourcePanelPosition", "resources"},
    {"batteryPanelPosition", "battery"},
    {"audioPanelPosition", "volume"},
    {"powerPanelPosition", "power"},
    {"drivesPanelPosition", "drives"},
};
}
