// Config keys of bloom-shell's own parts. They live in config.json beside upstream's keys but are declared here, so a new setting of ours
// never touches upstream's Config struct and its reader, writer and setter (04_theme_config.inc only calls the hooks below).
// Part of main.cpp: included at the end, inside its anonymous namespace.

struct BloomKey {
    const char* key;
    std::string value;                  // the current value (the default until config.json says otherwise)
    std::vector<std::string> allowed;   // the values it may take (empty: any, checked by `valid`)
    bool (*valid)(const std::string&) = nullptr;
    const char* hint = "";              // what `bloom set` answers to a wrong value
};

// A comma-separated list of distinct agents, in the order the bar tries them.
bool validAgentOrder(const std::string& v) {
    if (v.empty()) return false;
    std::vector<std::string> seen;
    std::stringstream ss(v);
    for (std::string id; std::getline(ss, id, ',');) {
        if (id != "claude" && id != "codex" && id != "antigravity") return false;
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) return false;
        seen.push_back(id);
    }
    return true;
}

std::vector<BloomKey>& bloomKeys() {
    static std::vector<BloomKey> keys = {
        {"agentsWindow", "weekly", {"weekly", "session"}, nullptr, "value must be weekly or session"},
        {"agentsOrder", "claude,codex,antigravity", {}, validAgentOrder, "a comma-separated order of claude, codex and antigravity"},
    };
    return keys;
}

BloomKey* bloomKey(const std::string& key) {
    for (BloomKey& k : bloomKeys())
        if (key == k.key) return &k;
    return nullptr;
}
const std::string& bloomGet(const char* key) {
    static const std::string none;
    const BloomKey* k = bloomKey(key);
    return k ? k->value : none;
}
bool bloomValid(const BloomKey& k, const std::string& v) {
    if (!k.allowed.empty()) return std::find(k.allowed.begin(), k.allowed.end(), v) != k.allowed.end();
    return k.valid ? k.valid(v) : true;
}

// barStyle "m3e" is the island layout drawn by the Material 3 Expressive rules: upstream's code sees "island", the file keeps "m3e".
bool g_bloomM3eBar = false;

void bloomConfigRead(const std::string& text, Config& next) {
    for (BloomKey& k : bloomKeys()) {
        std::string v;
        if (readStringKey(text, k.key, v) && bloomValid(k, v)) k.value = v;
    }
    g_bloomM3eBar = next.barStyle == "m3e";
    if (g_bloomM3eBar) next.barStyle = "island";
}

std::string bloomConfigJson(const App&) {
    std::string out;
    for (const BloomKey& k : bloomKeys()) out += std::string("  \"") + k.key + "\": \"" + k.value + "\",\n";
    return out;
}

std::string bloomBarStyleName(const Config& cfg) { return g_bloomM3eBar && cfg.barStyle == "island" ? "m3e" : cfg.barStyle; }

bool bloomConfigSet(App& app, const std::string& key, const std::string& value, std::string& error) {
    if (key == "barStyle") {
        static bool inner = false;  // (the call below comes back here with "island")
        if (inner) return false;
        g_bloomM3eBar = value == "m3e";
        if (!g_bloomM3eBar) return false;
        inner = true;
        error = setConfig(app, "barStyle", "island");
        inner = false;
        drawAll(app);
        return true;
    }
    BloomKey* k = bloomKey(key);
    if (!k) return false;
    if (!bloomValid(*k, value)) { error = k->hint; return true; }
    k->value = value;
    saveConfig(app);
    drawAll(app);
    error.clear();
    return true;
}
