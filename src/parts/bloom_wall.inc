// bloom-wall, the animated wallpaper daemon (github: bloom-shell/bloom-wall): videos and Wallpaper Engine scenes drawn only where windows
// leave the desktop uncovered. The shell drives it through scripts/video_wallpaper.sh, which hands every call to scripts/bloom_wall.py
// first: a video, or a Wallpaper Engine project.json, plays in bloom-wall when it is installed (mpvpaper stays the fallback for videos).
//
// The still the shell paints under it, builds the palette from and shows in the sidebar is the wallpaper's best frame
// (scripts/bloom_frames.py: a few frames across the first half minute, the most typical one that looks like a picture; the user can pick
// another in the Wallpaper Engine panel). This part keeps the library of installed wallpapers, the Workshop results, the properties of
// each wallpaper, forwards the pointer to interactive scenes, and adds the Wallpaper Engine categories to the wallpaper selector. The
// panel itself is bloom_workshop.inc. Part of main.cpp: included at the end.

#include "../bloomjson.h"

namespace wl {
using bloomjson::Value;

std::string script(const char* name) { return assetsDir() + "/../scripts/" + name; }

// ---------------------------------------------------------------------------------------------------------------------------------------
// Work off the main thread: `work` runs in a thread of its own and returns what the main loop does with its result (bloomTick).
// What the threads share is never destroyed: they are detached, and at exit a condition variable destroyed under its waiting threads
// blocks the process for good (glibc's pthread_cond_destroy waits for them), until systemd kills it 90 s later.

std::mutex& g_doneMx = *new std::mutex;
std::vector<std::function<void(App&)>>& g_done = *new std::vector<std::function<void(App&)>>;
std::atomic<int> g_busy{0};

void async(std::function<std::function<void(App&)>()> work) {
    g_busy++;
    std::thread([work = std::move(work)] {
        std::function<void(App&)> done = work();
        std::lock_guard<std::mutex> lk(g_doneMx);
        if (done) g_done.push_back(std::move(done));
        g_busy--;
    }).detach();
}

// A script's JSON output, parsed in the worker thread.
void runJson(std::vector<std::string> argv, std::function<void(App&, const Value&)> then) {
    async([argv = std::move(argv), then = std::move(then)]() -> std::function<void(App&)> {
        bool ok = false;
        Value v = bloomjson::parse(captureArgv(argv), &ok);
        if (!ok) v = Value{};
        return [then, v = std::move(v)](App& app) { then(app, v); };
    });
}

// Pictures decoded by a few threads of their own (a Workshop preview is a GIF of megabytes: never on the main loop). The surface keeps the
// picture's aspect; the painter covers its box with it.
struct ImageJob {
    std::string path;
    int w, h;
};
std::mutex& g_imgMx = *new std::mutex;
std::condition_variable& g_imgCv = *new std::condition_variable;
std::deque<ImageJob>& g_imgQueue = *new std::deque<ImageJob>;  // (never destroyed either: see async)
std::map<std::string, cairo_surface_t*> g_images;  // key: path|w  (nullptr: could not be read)
std::set<std::string> g_imgPending;
int g_imgThreads = 0;

std::string imageKey(const std::string& path, int w) { return path + "|" + std::to_string(w); }

void imageWorker() {
    for (;;) {
        ImageJob job;
        {
            std::unique_lock<std::mutex> lk(g_imgMx);
            g_imgCv.wait(lk, [] { return !g_imgQueue.empty(); });
            job = g_imgQueue.front();
            g_imgQueue.pop_front();
        }
        cairo_surface_t* surf = nullptr;
        if (GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(job.path.c_str(), job.w, job.h, TRUE, nullptr)) {
            surf = surfaceFromPixbuf(pb);
            g_object_unref(pb);
        }
        const std::string key = imageKey(job.path, job.w);
        g_busy++;  // (until the main loop has taken it)
        std::lock_guard<std::mutex> lk(g_doneMx);
        g_done.push_back([key, surf](App&) {
            g_imgPending.erase(key);
            if (auto it = g_images.find(key); it != g_images.end() && it->second) cairo_surface_destroy(it->second);
            g_images[key] = surf;
            g_busy--;
        });
    }
}

// The picture at `path` decoded to fit w x h (or nullptr while it is being read).
cairo_surface_t* image(const std::string& path, int w, int h) {
    if (path.empty()) return nullptr;
    const std::string key = imageKey(path, w);
    if (auto it = g_images.find(key); it != g_images.end()) return it->second;
    if (g_imgPending.insert(key).second) {
        {
            std::lock_guard<std::mutex> lk(g_imgMx);
            g_imgQueue.push_back({path, w, h});
        }
        while (g_imgThreads < 3) { g_imgThreads++; std::thread(imageWorker).detach(); }
        g_imgCv.notify_one();
    }
    return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// The library and the Workshop

struct Prop {
    std::string key, type, text, condition;
    Value value, options;
    double min = 0, max = 1, step = 0;
    int precision = 0;
};

struct Item {
    std::string id, workshopId, source, dir, path, title, description, type, preview, thumb, rating, author, url;
    bool supported = false;
    std::vector<std::string> tags;
    std::vector<Prop> props;
    double size = 0, added = 0, subs = 0, favs = 0, views = 0, score = -1;
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Item itemFrom(const Value& v) {
    Item it;
    it.id = v["id"].str();
    it.workshopId = v["workshopId"].str(it.id);
    it.source = v["source"].str("workshop-online");
    it.dir = v["dir"].str();
    it.path = v["path"].str();
    it.title = v["title"].str();
    it.description = v["description"].str();
    it.type = lower(v["type"].str());
    it.preview = v["preview"].str();
    it.thumb = v["thumb"].str();
    it.rating = v["rating"].str("Everyone");
    it.author = v["author"].str();
    it.supported = v.find("supported") ? v["supported"].truthy() : (it.type == "scene" || it.type == "video");
    for (const Value& t : v["tags"].items) if (t.kind == Value::String) it.tags.push_back(t.s);
    for (const Value& p : v["properties"].items) {
        Prop pr;
        pr.key = p["key"].str();
        pr.type = p["type"].str();
        pr.text = p["text"].str(pr.key);
        pr.condition = p["condition"].str();
        pr.value = p["value"];
        pr.options = p["options"];
        pr.min = p["min"].num(0);
        pr.max = p["max"].num(pr.type == "slider" ? 100 : 1);
        pr.step = p["step"].num(0);
        pr.precision = static_cast<int>(p["precision"].num(p["fraction"].truthy() ? 2 : 0));
        if (!pr.key.empty()) it.props.push_back(std::move(pr));
    }
    it.size = v["size"].num();
    it.added = v["added"].num(v["updated"].num());
    it.subs = v["subscriptions"].num();
    it.favs = v["favorited"].num();
    it.views = v["views"].num();
    it.score = v["score"].num(-1);
    return it;
}

struct State {
    std::vector<Item> library;
    std::set<std::string> installedIds;  // Workshop ids on disk
    bool libraryLoaded = false, libraryLoading = false;
    std::vector<Item> results;
    int page = 0, pages = 0;
    double total = 0;
    bool searching = false;
    std::string searchError, searchKey;
    int searchGen = 0;
    std::map<std::string, std::string> details;  // Workshop id -> full description
    std::set<std::string> detailsAsked;
    std::deque<std::pair<std::string, bool>> downloads;  // queue: id, apply when done
    std::string downloading;
    std::map<std::string, std::string> downloadError;  // id -> what went wrong
    bool needLogin = false;
    std::string account;
    bool accountKnown = false, steamcmd = true;
    struct Frames {
        std::vector<std::string> files;
        int autoIdx = -1, chosen = -1;
        bool loading = false;
    };
    std::map<std::string, Frames> frames;  // wallpaper path -> its candidate stills
    Value overrides;  // {"properties": {path: {key: value}}, "zoom": {path: zoom}}
    bool overridesLoaded = false;
    double saveAt = 0;  // a property changed: write the file and show it then (a slider sends many)
    std::string saveFor;
    // The engine
    std::set<std::string> interactive;  // outputs whose scene takes the pointer
    double lastStatus = 0;
    bool statusAsked = false;
    int sock = -1;  // the pointer stream to bloom-wall
    double sockRetry = 0;
    std::string current;  // the animated wallpaper playing (video-wallpaper.txt), read once per tick
} g;

std::string stateFile(const char* name) { return stateDir() + "/" + name; }

std::string currentLive() {
    std::ifstream f(stateFile("video-wallpaper.txt"));
    std::string line;
    std::getline(f, line);
    return line;
}

bool isProject(const std::string& path) {
    static const std::string tail = "/project.json";
    return path.size() > tail.size() && path.compare(path.size() - tail.size(), tail.size(), tail) == 0;
}

const Item* libraryItem(const std::string& path) {
    for (const Item& it : g.library) if (it.path == path) return &it;
    return nullptr;
}

void loadLibrary() {
    if (g.libraryLoading) return;
    g.libraryLoading = true;
    std::string lang = lower(i18n::current());  // (WE's locale files are "ru-ru", "de-de"...; English is read anyway)
    if (lang.empty()) lang = "en-us";
    else if (lang.find('-') == std::string::npos) lang += "-" + lang;
    runJson({"python3", script("bloom_workshop.py"), "installed", "--lang", lang},
            [](App& app, const Value& v) {
                g.libraryLoading = false;
                if (v["items"].kind != Value::Array) return;
                g.library.clear();
                g.installedIds.clear();
                for (const Value& x : v["items"].items) {
                    g.library.push_back(itemFrom(x));
                    if (!g.library.back().workshopId.empty()) g.installedIds.insert(g.library.back().workshopId);
                }
                g.libraryLoaded = true;
                if (app.sel.open()) drawSelector(app);
            });
}

void loadOverrides() {
    if (g.overridesLoaded) return;
    g.overridesLoaded = true;
    std::ifstream f(stateFile("wall-properties.json"));
    std::stringstream ss;
    ss << f.rdbuf();
    bool ok = false;
    g.overrides = bloomjson::parse(ss.str(), &ok);
    if (!ok || g.overrides.kind != Value::Object) g.overrides = Value{};
    g.overrides.kind = Value::Object;
}

void saveOverrides() {
    const std::string path = stateFile("wall-properties.json");
    mkdir(stateDir().c_str(), 0755);
    std::ofstream(path + ".tmp") << bloomjson::dump(g.overrides);
    rename((path + ".tmp").c_str(), path.c_str());
}

// What a property is set to: the user's value, else the project's.
const Value& propValue(const Item& it, const Prop& p) {
    loadOverrides();
    if (const Value* o = g.overrides["properties"][it.path].find(p.key)) return *o;
    return p.value;
}

double zoomOf(const std::string& path) {
    loadOverrides();
    return g.overrides["zoom"][path].num(1);
}

// A change of the wallpaper's look: saved and shown after a short pause (bloom-wall reloads the scene for it).
void touched(const std::string& path) {
    g.saveFor = path;
    g.saveAt = bloomSeconds(std::chrono::steady_clock::now()) + 0.35;
}

void setProp(const Item& it, const Prop& p, const Value& v) {
    loadOverrides();
    Value& mine = g.overrides.at("properties").at(it.path);
    mine.kind = Value::Object;
    if (bloomjson::dump(v) == bloomjson::dump(p.value)) mine.erase(p.key);
    else mine.at(p.key) = v;
    if (mine.fields.empty()) g.overrides.at("properties").erase(it.path);
    touched(it.path);
}

void setZoom(const std::string& path, double z) {
    loadOverrides();
    z = std::round(z * 100) / 100;
    if (std::abs(z - 1) < 0.001) g.overrides.at("zoom").erase(path);
    else g.overrides.at("zoom").at(path) = Value::number(z);
    touched(path);
}

void resetProps(const std::string& path) {
    loadOverrides();
    g.overrides.at("properties").erase(path);
    g.overrides.at("zoom").erase(path);
    touched(path);
}

// WE's conditions: "a.value == 1 && !b.value || c.value != 'x'", over the project's properties.
bool conditionHolds(const Item& it, const std::string& cond) {
    if (cond.find_first_not_of(" \t") == std::string::npos) return true;
    auto valueOf = [&](const std::string& key) -> Value {
        for (const Prop& p : it.props) if (p.key == key) return propValue(it, p);
        return Value{};
    };
    auto trim = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t()"), b = s.find_last_not_of(" \t()");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    auto atom = [&](std::string a) {
        a = trim(a);
        bool neg = false;
        while (!a.empty() && a[0] == '!') { neg = !neg; a = trim(a.substr(1)); }
        size_t op = a.find("==");
        bool eq = true;
        if (const size_t ne = a.find("!="); ne != std::string::npos) { op = ne; eq = false; }
        std::string lhs = trim(op == std::string::npos ? a : a.substr(0, op));
        if (lhs.size() > 6 && lhs.compare(lhs.size() - 6, 6, ".value") == 0) lhs.resize(lhs.size() - 6);
        const Value v = valueOf(lhs);
        bool r;
        if (op == std::string::npos) r = v.truthy();
        else {
            std::string rhs = trim(a.substr(op + 2));
            while (!rhs.empty() && rhs[0] == '=') rhs = trim(rhs.substr(1));
            if (rhs.size() >= 2 && (rhs[0] == '\'' || rhs[0] == '"')) rhs = rhs.substr(1, rhs.size() - 2);
            const std::string have = v.str();
            r = have == rhs || (v.kind == Value::Number && std::strtod(rhs.c_str(), nullptr) == v.n && !rhs.empty()) ||
                (v.kind == Value::Bool && rhs == (v.b ? "true" : "false"));
            if (!eq) r = !r;
        }
        return neg ? !r : r;
    };
    auto split = [](const std::string& s, const std::string& sep) {
        std::vector<std::string> parts;
        size_t from = 0;
        for (size_t at; (at = s.find(sep, from)) != std::string::npos; from = at + sep.size()) parts.push_back(s.substr(from, at - from));
        parts.push_back(s.substr(from));
        return parts;
    };
    for (const std::string& any : split(cond, "||")) {
        bool all = true;
        for (const std::string& a : split(any, "&&")) all = all && atom(a);
        if (all) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Frames: the candidates for the still

void loadFrames(const std::string& path) {
    State::Frames& f = g.frames[path];
    if (f.loading || !f.files.empty()) return;
    f.loading = true;
    runJson({"python3", script("bloom_frames.py"), "list", path}, [path](App&, const Value& v) {
        State::Frames& f = g.frames[path];
        f.loading = false;
        f.files.clear();
        for (const Value& x : v["frames"].items) f.files.push_back(x.str());
        f.autoIdx = static_cast<int>(v["auto"].num(-1));
        f.chosen = static_cast<int>(v["chosen"].num(-1));
    });
}

// Throws the frames away and makes them again (bloom_frames.py remake); the still becomes the automatic one, at once when it is showing.
void remakeFrames(const std::string& path) {
    State::Frames& f = g.frames[path];
    if (f.loading) return;
    f.loading = true;
    f.files.clear();
    runJson({"python3", script("bloom_frames.py"), "remake", path}, [path](App& app, const Value& v) {
        State::Frames& f = g.frames[path];
        f.loading = false;
        f.files.clear();
        for (const Value& x : v["frames"].items) f.files.push_back(x.str());
        f.autoIdx = static_cast<int>(v["auto"].num(-1));
        f.chosen = static_cast<int>(v["chosen"].num(-1));
        if (currentLive() == path && f.chosen >= 0 && f.chosen < static_cast<int>(f.files.size())) applyTheme(app, f.files[f.chosen]);
    });
}

// Uses frame `idx` (-1: the one picked automatically) as the still from now on, and at once when the wallpaper is showing.
void pickFrame(const std::string& path, int idx) {
    State::Frames& f = g.frames[path];
    f.chosen = idx < 0 ? f.autoIdx : idx;
    runJson({"python3", script("bloom_frames.py"), "pick", path, idx < 0 ? "auto" : std::to_string(idx)}, [path](App& app, const Value&) {
        // (the script prints a plain path, not JSON: the still is read back from the list)
        if (currentLive() != path) return;
        const State::Frames& f = g.frames[path];
        if (f.chosen >= 0 && f.chosen < static_cast<int>(f.files.size())) applyTheme(app, f.files[f.chosen]);
    });
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Workshop searches and downloads

struct Query {
    std::string text, sort = "trend";
    int days = 7, page = 1;
    std::vector<std::string> tags;
    bool mature = false;  // Questionable and Mature items too (else the Workshop leaves them out)
};

void search(const Query& q) {
    std::vector<std::string> argv = {"python3", script("bloom_workshop.py"), "search", "--sort", q.sort, "--page", std::to_string(q.page),
                                     "--mature", q.mature ? "1" : "0"};
    if (q.sort == "trend") { argv.push_back("--days"); argv.push_back(std::to_string(q.days)); }
    if (!q.text.empty()) { argv.push_back("--query"); argv.push_back(q.text); }
    if (!q.tags.empty()) {
        std::string t;
        for (const auto& s : q.tags) t += (t.empty() ? "" : ",") + s;
        argv.push_back("--tags");
        argv.push_back(t);
    }
    std::string key;
    for (size_t i = 0; i < argv.size(); i++) if (argv[i] != "--page" && (i == 0 || argv[i - 1] != "--page")) key += argv[i] + '\x01';
    const bool append = q.page > 1 && key == g.searchKey;
    if (!append) { g.results.clear(); g.page = g.pages = 0; }
    g.searchKey = key;
    g.searching = true;
    g.searchError.clear();
    const int gen = ++g.searchGen;
    runJson(argv, [gen, append](App&, const Value& v) {
        if (gen != g.searchGen) return;  // (a newer search replaced it)
        g.searching = false;
        if (v.find("error") || v["items"].kind != Value::Array) {
            g.searchError = v["error"].str("The Workshop did not answer");
            return;
        }
        if (!append) g.results.clear();
        for (const Value& x : v["items"].items) {
            Item it = itemFrom(x);
            it.source = "online";
            it.url = "https://steamcommunity.com/sharedfiles/filedetails/?id=" + it.id;
            g.results.push_back(std::move(it));
        }
        g.page = static_cast<int>(v["page"].num(1));
        g.pages = static_cast<int>(v["pages"].num(1));
        g.total = v["total"].num();
    });
}

void fetchDetails(const std::string& id) {
    if (id.empty() || !g.detailsAsked.insert(id).second) return;
    runJson({"python3", script("bloom_workshop.py"), "details", id}, [id](App&, const Value& v) {
        if (!v.find("error")) g.details[id] = v["description"].str();
    });
}

void refreshAccount() {
    runJson({"python3", script("bloom_workshop.py"), "account"}, [](App&, const Value& v) {
        g.account = v["account"].str();
        g.steamcmd = v["steamcmd"].truthy();
        g.accountKnown = true;
    });
}

const Item* findInstalled(const std::string& workshopId) {
    for (const Item& it : g.library) if (it.workshopId == workshopId && !workshopId.empty()) return &it;
    return nullptr;
}

void apply(App& app, const Item& it) {
    if (!it.supported || it.path.empty()) return;
    applyTheme(app, it.path);
}

void nextDownload(App& app);
void download(App& app, const std::string& id, bool applyWhenDone) {
    if (id.empty() || id == g.downloading) return;
    for (const auto& d : g.downloads) if (d.first == id) return;
    g.downloadError.erase(id);
    g.downloads.push_back({id, applyWhenDone});
    nextDownload(app);
}

void nextDownload(App&) {
    if (!g.downloading.empty() || g.downloads.empty()) return;
    const auto [id, applyWhenDone] = g.downloads.front();
    g.downloads.pop_front();
    g.downloading = id;
    runJson({"python3", script("bloom_workshop.py"), "download", id}, [id, applyWhenDone](App& app, const Value& v) {
        g.downloading.clear();
        if (v.find("error") || v["path"].str().empty()) {
            g.downloadError[id] = v["error"].str("The download failed");
            if (v["login"].truthy()) g.needLogin = true;
        } else {
            g.needLogin = false;
            const std::string path = v["path"].str();
            // The library is read again; the new item is applied once it is in it (its type decides whether it can be).
            g.libraryLoading = false;
            runJson({"python3", script("bloom_workshop.py"), "installed"}, [path, applyWhenDone](App& app, const Value& lib) {
                if (lib["items"].kind == Value::Array) {
                    g.library.clear();
                    g.installedIds.clear();
                    for (const Value& x : lib["items"].items) {
                        g.library.push_back(itemFrom(x));
                        if (!g.library.back().workshopId.empty()) g.installedIds.insert(g.library.back().workshopId);
                    }
                    g.libraryLoaded = true;
                }
                if (applyWhenDone)
                    if (const Item* it = libraryItem(path)) apply(app, *it);
            });
        }
        nextDownload(app);
    });
}

void remove(const std::string& id) {
    runJson({"python3", script("bloom_workshop.py"), "remove", id}, [](App&, const Value&) {
        g.libraryLoading = false;
        loadLibrary();
    });
}

// The sign-in runs in a terminal: steamcmd asks the password and the Steam Guard code itself, the shell never sees them.
void login() {
    const std::string py = script("bloom_workshop.py");
    runDetached({g_bloomTerminal.c_str(), "-e", "python3", py.c_str(), "login"});
    g.needLogin = false;
    g.accountKnown = false;
}

void openUrl(const std::string& url) { runDetached({"xdg-open", url.c_str()}); }

// ---------------------------------------------------------------------------------------------------------------------------------------
// The engine: its status (which scenes take the pointer) and the pointer stream

void askStatus(double now) {
    g.lastStatus = now;
    if (g.statusAsked) return;
    g.statusAsked = true;
    runJson({"python3", script("bloom_wall.py"), "status"}, [](App&, const Value& v) {
        g.statusAsked = false;
        g.interactive.clear();
        for (const Value& o : v["outputs"].items) if (o["interactive"].truthy()) g.interactive.insert(o["name"].str());
    });
}

void closeSocket() {
    if (g.sock >= 0) close(g.sock);
    g.sock = -1;
}

bool openSocket(double now) {
    if (g.sock >= 0) return true;
    if (now < g.sockRetry) return false;
    g.sockRetry = now + 2;
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return false;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    const std::string path = runtimeDir() + "/bloom-wall.sock";
    std::snprintf(a.sun_path, sizeof a.sun_path, "%s", path.c_str());
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { close(fd); return false; }
    static const char hello[] = "{\"cmd\":\"input\"}\n";
    if (send(fd, hello, sizeof hello - 1, MSG_NOSIGNAL) < 0) { close(fd); return false; }
    g.sock = fd;
    return true;
}

// One pointer event over a screen's wallpaper (the shell's background surface owns the pointer; bloom-wall's takes no input).
void pointer(const std::string& output, const char* event, double x, double y) {
    if (!g.interactive.count(output)) return;
    const double now = bloomSeconds(std::chrono::steady_clock::now());
    if (!openSocket(now)) return;
    char line[256];
    const int n = std::snprintf(line, sizeof line, "{\"output\":\"%s\",\"event\":\"%s\",\"x\":%.1f,\"y\":%.1f}\n", output.c_str(), event, x, y);
    if (n <= 0 || n >= static_cast<int>(sizeof line)) return;
    if (send(g.sock, line, static_cast<size_t>(n), MSG_NOSIGNAL) < 0 && errno != EAGAIN) closeSocket();
    char sink[256];
    while (recv(g.sock, sink, sizeof sink, MSG_DONTWAIT) > 0) {}  // (the one reply to the hello)
}

}  // namespace wl

// ---------------------------------------------------------------------------------------------------------------------------------------
// Hooks (bloom_hooks.inc)

// A Wallpaper Engine project is an animated wallpaper like a video: the shell paints its still and bloom-wall plays it.
bool bloomLiveProject(const std::string& path) { return wl::isProject(path); }

// What the selector makes a tile's picture from: a project's preview.
std::string bloomThumbSource(const std::string& path) {
    if (!wl::isProject(path)) return path;
    if (const wl::Item* it = wl::libraryItem(path); it && !it->preview.empty()) return it->preview;
    return path;
}

// A tile's name: a project's title instead of "project".
std::string bloomTileName(const std::string& path, bool ext) {
    if (wl::isProject(path))
        if (const wl::Item* it = wl::libraryItem(path)) return it->title;
    return baseName(path, ext);
}

// The selector's "Now using" card names the wallpaper the shell shows. For a live one that is its still (bloom_frames.py's f1.jpg in a
// hashed cache folder); the still's .src file says which wallpaper it belongs to, and the card names that one instead.
void bloomHeroNames(const std::string& wallpaper, std::string& title, std::string& place) {
    std::ifstream src(wallpaper + ".src");
    std::string live;
    if (wallpaper.empty() || !std::getline(src, live) || live.empty()) return;
    title = bloomTileName(live, false);
    place = wl::isProject(live) ? "Wallpaper Engine" : baseName(dirName(live), false);
}

// The selector's Wallpaper Engine category, which opens the Wallpaper Engine panel. The installed wallpapers bloom-wall can show are known
// to the selector too, for Favorites and Recent.
void bloomSelectorCats(App& app) {
    Selector& sel = app.sel;
    if (!wl::g.libraryLoaded) wl::loadLibrary();
    for (const wl::Item& it : wl::g.library) {
        if (!it.supported) continue;
        if (std::find(sel.allFiles.begin(), sel.allFiles.end(), it.path) == sel.allFiles.end()) {
            sel.allFiles.push_back(it.path);
            sel.videoOnly.insert(it.path);  // (not in "All")
        }
    }
    sel.cats.push_back({"Wallpaper Engine", "wallengine"});  // (it opens the Wallpaper Engine panel, which holds the installed ones too)
}

void bloomWorkshopFromSelector(App& app);
bool bloomSelectCategory(App& app, const std::string& key) {
    if (key != "wallengine") return false;
    bloomWorkshopFromSelector(app);
    return true;
}

// The pointer over a screen's wallpaper goes on to an interactive scene (and still does what it does on the desktop).
void wlPointerMotion(App& app, double x, double y) {
    if (app.wallBar && !wl::g.interactive.empty()) wl::pointer(app.wallBar->connector, "move", x, y);
}
void wlPointerButton(App& app, uint32_t button, bool pressed) {
    if (button == 0x110 && app.wallBar && !wl::g.interactive.empty()) wl::pointer(app.wallBar->connector, pressed ? "down" : "up", app.pointerX, app.pointerY);
}
void wlPointerLeave(App& app, wl_surface* surface) {
    if (app.wallBar && surface == app.wallBar->wpSurface && !wl::g.interactive.empty()) wl::pointer(app.wallBar->connector, "leave", 0, 0);
}

// Settings of the engine changed (`bloom set wallFps ...`): bloom-wall gets them at once.
void wlConfigChanged(const std::string& key) {
    if (key == "wallFps" || key == "wallMinVisible" || key == "wallVolume" || key == "wallEngine")
        runDetached({"python3", wl::script("bloom_wall.py").c_str(), "configure"});
    if (key == "steamUser") wl::g.accountKnown = false;
}

void wlTick(App& app, double now, int& timeoutMs) {
    using namespace wl;
    std::vector<std::function<void(App&)>> done;
    {
        std::lock_guard<std::mutex> lk(g_doneMx);
        done.swap(g_done);
    }
    for (auto& f : done) f(app);
    static bool started = false;  // (read at start, so the selector has the Wallpaper Engine category the first time it opens)
    if (!started) { started = true; loadLibrary(); }
    if (g.saveAt > 0 && now >= g.saveAt) {
        g.saveAt = 0;
        saveOverrides();
        runDetached({"python3", script("bloom_wall.py").c_str(), "apply", g.saveFor.c_str()});
    }
    // Which scenes take the pointer: asked every few seconds while an animated wallpaper plays.
    g.current = currentLive();
    if (!g.current.empty() && now - g.lastStatus > 4) askStatus(now);
    if (g.current.empty() && !g.interactive.empty()) { g.interactive.clear(); closeSocket(); }
    if (g_busy > 0 || !done.empty() || g.saveAt > 0) timeoutMs = timeoutMs < 0 ? 50 : std::min(timeoutMs, 50);
}
