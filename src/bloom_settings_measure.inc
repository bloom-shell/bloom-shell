// A cache of measure(): a page lays itself out on every frame, and with every section on one page (bloom_settings_sections.inc) that is
// many wrapped texts for pango to shape each time, enough to make scrolling stutter. The face is part of the key, and a new font
// configuration (applyShellFont reloads fontconfig when the font settings change) empties the cache. Part of settings.cpp, included right before measure().

struct MeasureKey {
    std::string face, text;
    double px, wrap;
    bool bold;
    bool operator<(const MeasureKey& o) const { return std::tie(text, px, wrap, bold, face) < std::tie(o.text, o.px, o.wrap, o.bold, o.face); }
};
std::map<MeasureKey, std::pair<double, double>> g_measureCache;

bool bloomMeasureCached(const std::string& s, double px, bool bold, double wrap, double& w, double& h) {
    static const void* fonts = nullptr;
    if (FcConfigGetCurrent() != fonts) { fonts = FcConfigGetCurrent(); g_measureCache.clear(); }
    const auto it = g_measureCache.find({g_face, s, px, wrap, bold});
    if (it == g_measureCache.end()) return false;
    w = it->second.first;
    h = it->second.second;
    return true;
}
void bloomMeasureStore(const std::string& s, double px, bool bold, double wrap, double w, double h) {
    if (g_measureCache.size() > 20000) g_measureCache.clear();
    g_measureCache[{g_face, s, px, wrap, bold}] = {w, h};
}
