#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace island_panels {
inline constexpr bool supportsBarStyle(std::string_view style) {
    return style == "island" || style == "split";
}
enum Id { Notifications, Controls, Player, Volume, Workspace, Weather, Tray, Battery, Count };
struct Entry { const char* key; const char* module; const char* title; const char* icon; };
inline constexpr Entry entries[] = {
    {"islandNotifications", "notifications", "Notifications", "bell"},
    {"islandControls", "avatar", "Control Center", "tuning-2"},
    {"islandPlayer", "media", "Player", "music-note"},
    {"islandVolume", "volume", "Volume", "volume-loud"},
    {"islandWorkspace", "workspaces", "Workspace alerts", "widget-2"},
    {"islandWeather", "weather", "Weather", "sun"},
    {"islandTray", "systray", "System tray", "box"},
    {"islandBattery", "battery", "Battery", "battery-full"},
};
inline constexpr Id loop[] = {Player, Volume, Weather, Tray, Battery};
inline constexpr const char* defaultOrder = "media,volume,weather,systray,battery";

inline std::vector<Id> order(std::string_view value) {
    std::vector<Id> result;
    while (!value.empty()) {
        const auto comma = value.find(',');
        const auto name = value.substr(0, comma);
        for (const Id id : loop)
            if (name == entries[id].module && std::find(result.begin(), result.end(), id) == result.end())
                result.push_back(id);
        if (comma == std::string_view::npos) break;
        value.remove_prefix(comma + 1);
    }
    for (const Id id : loop)
        if (std::find(result.begin(), result.end(), id) == result.end()) result.push_back(id);
    return result;
}
inline std::string serialize(const std::vector<Id>& order) {
    std::string value;
    for (const Id id : order) {
        if (!value.empty()) value += ',';
        value += entries[id].module;
    }
    return value;
}
}
