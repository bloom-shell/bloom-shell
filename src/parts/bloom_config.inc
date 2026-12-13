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

std::vector<BloomKey>& bloomKeys() {
    static std::vector<BloomKey> keys = {
        {"aiMain", "claude", {"claude", "codex", "antigravity"}, nullptr, "value must be claude, codex or antigravity"},
        {"aiWindow", "weekly", {"weekly", "session"}, nullptr, "value must be weekly or session"},
        {"launchWrapper", "", {}, [](const std::string& v) { return v.find_first_of("\"\\\n") == std::string::npos; }, "value must not contain double quotes, backslashes or new lines"},
        {"launchWrapperArg", "command", {"command", "desktop"}, nullptr, "value must be command or desktop"},
        {"launcherPosition", "top", {"top", "center", "bottom"}, nullptr, "value must be top, center or bottom"},
        {"launcherSize", "normal", {"normal", "large"}, nullptr, "value must be normal or large"},
        {"mathEngine", "qalc", {"qalc", "rechenkern"}, nullptr, "value must be qalc or rechenkern"},
        {"captureWindowFrame", "1", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"hideCloseButtons", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"captureQrCodes", "1", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"captureStyle", "standard", {"standard", "expressive"}, nullptr, "value must be standard or expressive"},
        {"barCenterAnchor", "", {}, [](const std::string& v) { return v.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos; }, "value must be a widget name, or empty for none"},
        {"sidebar", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"screenshotAlwaysSave", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"captureInstant", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"captureInstantEdit", "1", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"captureTextOutline", "1", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"sidebarToggles", "network:2,bluetooth:2,audio:2,nightLight:2,mic:1,darkMode:1,idleInhibitor:1,notifications:1", {},
         [](const std::string& v) { return v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ:,12") == std::string::npos; }, "value must be type:size items separated by commas"},
        // bloom-wall (bloom_wall.inc): its command (empty: bloom-wall on PATH), frame rate, the share of the screen under which it stops,
        // the sound of scenes, Questionable and Mature items in the Workshop, and the Steam account steamcmd downloads with.
        {"wallEngine", "", {}, [](const std::string& v) { return v.find_first_of("\"\\\n") == std::string::npos; }, "value must not contain double quotes, backslashes or new lines"},
        {"wallFps", "30", {}, [](const std::string& v) { const int n = std::atoi(v.c_str()); return !v.empty() && v.find_first_not_of("0123456789") == std::string::npos && n >= 5 && n <= 240; }, "value must be a frame rate from 5 to 240"},
        {"wallMinVisible", "0", {}, [](const std::string& v) { return !v.empty() && v.find_first_not_of("0123456789") == std::string::npos && std::atoi(v.c_str()) <= 100; }, "value must be a percentage"},
        {"wallVolume", "100", {}, [](const std::string& v) { return !v.empty() && v.find_first_not_of("0123456789") == std::string::npos && std::atoi(v.c_str()) <= 100; }, "value must be a percentage"},
        {"wallMature", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        {"steamUser", "", {}, [](const std::string& v) { return v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.@") == std::string::npos; }, "value must be a Steam account name"},
        {"sidebarRightClickMenus", "0", {"0", "1"}, nullptr, "value must be 0 or 1"},
        // Screen recording (bloom_record.inc): the recorder, the codec (auto: the best one the graphics card encodes; cpu: the processor) and the container.
        {"recordBackend", "wf-recorder", {"wf-recorder", "gpu-screen-recorder"}, nullptr, "value must be wf-recorder or gpu-screen-recorder"},
        {"recordCodec", "auto", {"auto", "av1", "hevc", "h264", "cpu"}, nullptr, "value must be auto, av1, hevc, h264 or cpu"},
        {"recordContainer", "mp4", {"mp4", "mkv", "webm"}, nullptr, "value must be mp4, mkv or webm"},
        // What draws the surfaces built on m3e::Canvas (src/m3e/target.h): cpu (cairo) or gpu (OpenGL ES, video memory only while one is open).
        {"renderer", "cpu", {"cpu", "gpu"}, nullptr, "value must be cpu or gpu"},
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
m3e::Backend bloomRenderer() { return bloomGet("renderer") == "gpu" ? m3e::Backend::Gpu : m3e::Backend::Cpu; }
bool bloomValid(const BloomKey& k, const std::string& v) {
    if (!k.allowed.empty()) return std::find(k.allowed.begin(), k.allowed.end(), v) != k.allowed.end();
    return k.valid ? k.valid(v) : true;
}

// barStyle "m3e" is the island bar drawn by the Material 3 Expressive rules: upstream's code sees "island", the file keeps "m3e".
// Its widgets sit in pills of their own (it runs upstream's groupStyle "pills" for the frameless looks it gives the widgets); the group
// style the user picked for the other bars is kept aside.
bool g_bloomM3eBar = false;
std::string g_bloomTerminal = "kitty";  // (upstream's terminal setting, kept for the dock, whose launch has no App; read and saved below)
std::string g_bloomGroupStyle = "free";

void bloomConfigRead(const std::string& text, Config& next) {
    for (BloomKey& k : bloomKeys()) {
        std::string v;
        if (readStringKey(text, k.key, v) && bloomValid(k, v)) k.value = v;
    }
    g_bloomTerminal = next.terminal;
    g_bloomM3eBar = next.barStyle == "m3e";
    if (g_bloomM3eBar) {
        next.barStyle = "island";
        std::string group;
        if (readStringKey(text, "groupStyle", group)) g_bloomGroupStyle = group;
        next.groupStyle = "pills";
    }
}

// Our keys go after all of upstream's, each line led by the comma that ends the previous one. The readers of config.json (the shell's,
// Settings', the lock's, Tools') take the first match of a quoted key anywhere in the text, so a value of ours that names an upstream key
// (barCenterAnchor "workspaces") written before that key was read as the key itself.
std::string bloomConfigJson(const App& app) {
    g_bloomTerminal = app.cfg.terminal;
    std::string out;
    for (const BloomKey& k : bloomKeys()) out += std::string(",\n  \"") + k.key + "\": \"" + k.value + "\"";
    return out;
}

std::string bloomBarStyleName(const Config& cfg) { return g_bloomM3eBar && cfg.barStyle == "island" ? "m3e" : cfg.barStyle; }
std::string bloomGroupStyleName(const Config& cfg) { return g_bloomM3eBar && cfg.barStyle == "island" ? g_bloomGroupStyle : cfg.groupStyle; }

void wlConfigChanged(const std::string& key);  // (bloom_wall.inc)
bool bloomConfigSet(App& app, const std::string& key, const std::string& value, std::string& error) {
    if (key == "barStyle") {
        static bool inner = false;  // (the call below comes back here with "island")
        if (inner) return false;
        const bool was = g_bloomM3eBar;
        g_bloomM3eBar = value == "m3e";
        if (was && !g_bloomM3eBar) app.cfg.groupStyle = g_bloomGroupStyle;  // (back to the user's groups)
        if (!g_bloomM3eBar) return false;
        if (!was) g_bloomGroupStyle = app.cfg.groupStyle;
        app.cfg.groupStyle = "pills";
        inner = true;
        error = setConfig(app, "barStyle", "island");
        inner = false;
        drawAll(app);
        return true;
    }
    if (key == "groupStyle" && g_bloomM3eBar) {  // (kept for the other bar styles; the M3E bar always groups)
        if (!validGroupStyle(value)) { error = "value must be free, transparent, pills or separated"; return true; }
        g_bloomGroupStyle = value;
        saveConfig(app);
        error.clear();
        return true;
    }
    BloomKey* k = bloomKey(key);
    if (!k) return false;
    if (!bloomValid(*k, value)) { error = k->hint; return true; }
    k->value = value;
    saveConfig(app);
    drawAll(app);
    error.clear();
    wlConfigChanged(key);
    return true;
}

bool bloomCloseShown() { return bloomGet("hideCloseButtons") != "1"; }
