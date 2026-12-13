// Screen recording through the graphics card (startRecording in 05_icons_tray_quick.inc calls in here): which recorder runs
// (recordBackend: wf-recorder, or gpu-screen-recorder when it is installed), the codec (recordCodec: the best one the graphics card
// encodes, a chosen one, or the processor) and the container (recordContainer: mp4, mkv, webm).
// What the graphics card encodes is found by encoding one frame with FFmpeg (wf-recorder is built on its libraries) or by asking
// gpu-screen-recorder (--info). The answer is kept in ~/.cache/bloom, keyed by the graphics cards, the driver and the tools, so it is
// asked again only when one of them changes. All of it runs in the recorder's own process, before the exec: the shell never waits.
// Part of main.cpp: included at the end, inside its anonymous namespace.

// The program `name` on PATH, resolved to its real file ("" when it is missing).
std::string recWhich(const std::string& name) {
    const char* path = std::getenv("PATH");
    std::stringstream dirs(path ? path : "");
    for (std::string dir; std::getline(dirs, dir, ':');) {
        if (dir.empty()) continue;
        const std::string p = dir + "/" + name;
        if (access(p.c_str(), X_OK) == 0) {
            std::error_code ec;
            const auto real = std::filesystem::canonical(p, ec);
            return ec ? p : real.string();
        }
    }
    return "";
}

bool bloomRecGsr() { return bloomGet("recordBackend") == "gpu-screen-recorder" && !recWhich("gpu-screen-recorder").empty(); }

// The muxer FFmpeg writes a recording of this name with (the editor-friendly copy keeps the container).
const char* bloomRecMuxer(const std::string& file) {
    if (file.size() > 4 && file.compare(file.size() - 4, 4, ".mkv") == 0) return "matroska";
    if (file.size() > 5 && file.compare(file.size() - 5, 5, ".webm") == 0) return "webm";
    return "mp4";
}

namespace rec {

struct Encoder { std::string codec, api, device; };  // codec: av1 / hevc / h264 / vp9; api: nvenc / vaapi / gsr

std::string readSmall(const std::string& path) {
    std::ifstream f(path);
    std::string s;
    std::getline(f, s);
    return s;
}

// What the answer depends on: the graphics cards (vendor and device of each render node), the NVIDIA driver, and the tool itself.
std::string hardwareKey(const std::string& tool) {
    std::vector<std::string> nodes;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("renderD", 0) == 0) nodes.push_back(n);
    }
    std::sort(nodes.begin(), nodes.end());
    std::string key;
    for (const std::string& n : nodes)
        key += n + "=" + readSmall("/sys/class/drm/" + n + "/device/vendor") + ":" + readSmall("/sys/class/drm/" + n + "/device/device") + ";";
    key += "nvidia=" + readSmall("/sys/module/nvidia/version") + ";";
    struct stat st{};
    if (!tool.empty() && stat(tool.c_str(), &st) == 0) key += tool + "@" + std::to_string(st.st_mtime);
    return key;
}

std::string cacheFile(const char* name) {
    const char* x = std::getenv("XDG_CACHE_HOME");
    return (x && *x ? std::string(x) : homeDir() + "/.cache") + "/bloom/" + name;
}

// The cache: the key on the first line, then one encoder per line ("codec api device").
bool loadCache(const std::string& file, const std::string& key, std::vector<Encoder>& out) {
    std::ifstream f(file);
    std::string line;
    if (!std::getline(f, line) || line != key) return false;
    while (std::getline(f, line)) {
        std::istringstream ls(line);
        Encoder e;
        if (ls >> e.codec >> e.api) { ls >> e.device; out.push_back(e); }
    }
    return true;
}
void saveCache(const std::string& file, const std::string& key, const std::vector<Encoder>& list) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
    std::ofstream f(file, std::ios::trunc);
    f << key << "\n";
    for (const Encoder& e : list) f << e.codec << " " << e.api << (e.device.empty() ? "" : " " + e.device) << "\n";
}

// Runs a program quietly and gives its exit status (-1: it could not run). The caller has reset SIGCHLD, so it can be waited for.
int runQuiet(const std::vector<std::string>& args) {
    const pid_t pid = fork();
    if (pid == 0) {
        const int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDIN_FILENO);
        dup2(nul, STDOUT_FILENO);
        dup2(nul, STDERR_FILENO);
        std::vector<char*> av;
        for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    if (pid < 0) return -1;
    int status = 0;
    pid_t done;
    do { done = waitpid(pid, &status, 0); } while (done < 0 && errno == EINTR);
    return done == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// One black frame through the encoder: the only sure way to know the card, its driver and FFmpeg's build all handle it.
bool ffmpegEncodes(const std::string& encoder, const std::string& device) {
    std::vector<std::string> a = {"timeout", "10", "ffmpeg", "-hide_banner", "-loglevel", "quiet", "-nostdin"};
    if (!device.empty()) { a.push_back("-vaapi_device"); a.push_back(device); }
    for (const char* s : {"-f", "lavfi", "-i", "color=black:s=256x256:r=30"}) a.push_back(s);
    if (!device.empty()) { a.push_back("-vf"); a.push_back("format=nv12,hwupload"); }
    for (const char* s : {"-frames:v", "1", "-c:v"}) a.push_back(s);
    a.push_back(encoder);
    for (const char* s : {"-f", "null", "-"}) a.push_back(s);
    return runQuiet(a) == 0;
}

// The encoders wf-recorder can use: NVENC on NVIDIA cards, VA-API on the others (NVIDIA's VA-API driver only decodes).
std::vector<Encoder> ffmpegEncoders() {
    const std::string ffmpeg = recWhich("ffmpeg");
    if (ffmpeg.empty()) return {};
    const std::string key = hardwareKey(ffmpeg) + ";" + recWhich("wf-recorder"), file = cacheFile("rec-encoders-ffmpeg.txt");
    std::vector<Encoder> list;
    if (loadCache(file, key, list)) return list;
    bool nvidia = false;
    std::vector<std::string> vaapi;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("renderD", 0) != 0) continue;
        if (readSmall("/sys/class/drm/" + n + "/device/vendor") == "0x10de") nvidia = true;
        else vaapi.push_back("/dev/dri/" + n);
    }
    std::sort(vaapi.begin(), vaapi.end());
    for (const char* codec : {"av1", "hevc", "h264"})
        if (nvidia && ffmpegEncodes(std::string(codec) + "_nvenc", "")) list.push_back({codec, "nvenc", ""});
    for (const std::string& dev : vaapi)
        for (const char* codec : {"av1", "hevc", "h264", "vp9"})
            if (ffmpegEncodes(std::string(codec) + "_vaapi", dev)) list.push_back({codec, "vaapi", dev});
    saveCache(file, key, list);
    return list;
}

// The codecs gpu-screen-recorder encodes on the graphics card (its --info, section video_codecs; software and Vulkan entries left out).
std::vector<Encoder> gsrEncoders() {
    const std::string gsr = recWhich("gpu-screen-recorder");
    const std::string key = hardwareKey(gsr), file = cacheFile("rec-encoders-gsr.txt");
    std::vector<Encoder> list;
    if (loadCache(file, key, list)) return list;
    std::istringstream info(captureArgv({"gpu-screen-recorder", "--info"}));
    bool codecs = false;
    for (std::string line; std::getline(info, line);) {
        if (line.rfind("section=", 0) == 0) { codecs = line == "section=video_codecs"; continue; }
        if (codecs && (line == "av1" || line == "hevc" || line == "h264" || line == "vp9" || line == "vp8")) list.push_back({line, "gsr", ""});
    }
    saveCache(file, key, list);
    return list;
}

const char* codecName(const std::string& c) { return c == "av1" ? "AV1" : c == "hevc" ? "HEVC" : c == "h264" ? "H.264" : c == "vp9" ? "VP9" : "VP8"; }

// (a.insert(a.end(), {"-x", "y"}) would take the two strings as an iterator range)
void add(std::vector<std::string>& a, std::initializer_list<std::string> more) { a.insert(a.end(), more); }

void notify(const std::string& text) { runDetached({"notify-send", "-a", "bloom", "Recording", text.c_str()}); }

// The encoder for the chosen codec and container: the chosen codec on the graphics card, else the best one it has (and a word about
// it), else none (the processor). WebM holds only AV1, VP9 and VP8.
const Encoder* pick(const std::vector<Encoder>& list, const std::string& want, bool webm) {
    const auto find = [&](const char* codec) -> const Encoder* {
        for (const Encoder& e : list) if (e.codec == codec) return &e;
        return nullptr;
    };
    const auto fits = [&](const std::string& codec) { return !webm || codec == "av1" || codec == "vp9" || codec == "vp8"; };
    if (want == "cpu") return nullptr;
    if (want != "auto" && fits(want))
        if (const Encoder* e = find(want.c_str())) return e;
    const Encoder* best = nullptr;
    for (const char* codec : {"av1", "hevc", "h264", "vp9", "vp8"})
        if (fits(codec) && (best = find(codec))) break;
    if (want != "auto") {
        const std::string what = !fits(want) ? std::string("WebM cannot hold ") + codecName(want)
                                             : std::string("The graphics card cannot encode ") + codecName(want);
        notify(what + (best ? std::string(": recording in ") + codecName(best->codec) + "." : std::string(": recording on the processor.")));
    }
    return best;
}

std::string extension(const std::string& container) { return container == "mkv" || container == "webm" ? container : "mp4"; }

void setExtension(std::string& file, const std::string& ext) {
    const size_t dot = file.rfind('.'), slash = file.rfind('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) file.resize(dot);
    file += "." + ext;
}

// A recording without sound gets a silent audio track: Telegram and other messengers show a video without one as a looping GIF.
// The video is copied as it is; the original is replaced only when FFmpeg succeeds.
void addSilentTrack(const std::string& file) {
    struct stat original{};
    if (stat(file.c_str(), &original) != 0 || original.st_size == 0) return;
    if (!captureArgv({"ffprobe", "-v", "error", "-select_streams", "a", "-show_entries", "stream=index", "-of", "csv=p=0", file}).empty())
        return;
    const char* muxer = bloomRecMuxer(file);
    const char* codec = std::strcmp(muxer, "webm") == 0 ? "libopus" : "aac";
    std::string temp = file + ".silent-XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) return;
    close(fd);
    const pid_t ffmpeg = fork();
    if (ffmpeg == 0) {
        childSignalReset();
        execlp("ffmpeg", "ffmpeg", "-nostdin", "-loglevel", "error", "-y", "-i", file.c_str(),
               "-f", "lavfi", "-i", "anullsrc=channel_layout=stereo:sample_rate=48000",
               "-map", "0", "-map", "1:a", "-c", "copy", "-c:a", codec, "-shortest", "-f", muxer, temp.c_str(), nullptr);
        _exit(127);
    }
    int status = 0;
    pid_t done = -1;
    if (ffmpeg > 0) {
        do { done = waitpid(ffmpeg, &status, 0); } while (done < 0 && errno == EINTR);
    }
    if (done > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
        chmod(temp.c_str(), original.st_mode & 0777) == 0 && rename(temp.c_str(), file.c_str()) == 0)
        return;
    unlink(temp.c_str());
}

}  // namespace rec

// The recorder's command line. `audioDev` is upstream's choice for wf-recorder ("" none, "-" the default microphone, else a source);
// gpu-screen-recorder takes the computer's sound and the microphone itself. `file` gets the container's extension.
std::vector<std::string> bloomRecArgs(const App& app, const std::string& audioDev, bool wantDesktop, bool wantMic,
                                      const std::string& geometry, const std::string& output, std::string& file) {
    childSignalReset();  // (the probes are waited for; the shell ignores SIGCHLD)
    std::string container = bloomGet("recordContainer");
    const std::string want = bloomGet("recordCodec");
    std::vector<std::string> a;
    if (bloomRecGsr()) {
        const std::vector<rec::Encoder> list = want == "cpu" ? std::vector<rec::Encoder>{} : rec::gsrEncoders();
        const rec::Encoder* e = rec::pick(list, want, container == "webm");
        if (!e && container == "webm") {  // (its processor encoder writes only H.264)
            rec::notify(want == "cpu" ? "GPU Screen Recorder records only H.264 on the processor, which WebM cannot hold: recording to MKV."
                                      : "WebM needs AV1 or VP9, which the graphics card cannot encode: recording to MKV.");
            container = "mkv";
        }
        rec::setExtension(file, rec::extension(container));
        a = {std::string("gpu-screen-recorder"), std::string("-w")};
        int x = 0, y = 0, w = 0, h = 0;
        if (!geometry.empty() && std::sscanf(geometry.c_str(), "%d,%d %dx%d", &x, &y, &w, &h) == 4) {
            a.push_back("region");
            a.push_back("-region");
            a.push_back(std::to_string(w) + "x" + std::to_string(h) + "+" + std::to_string(x) + "+" + std::to_string(y));
        } else a.push_back(output.empty() ? "screen" : output);
        rec::add(a, {"-c", rec::extension(container), "-k", e ? e->codec : "h264"});
        if (!e) rec::add(a, {"-encoder", "cpu"});
        else rec::add(a, {"-fallback-cpu-encoding", "yes"});
        if (app.cfg.recordFps > 0) rec::add(a, {"-f", std::to_string(app.cfg.recordFps)});
        if (app.cfg.recordEditorCompatible) rec::add(a, {"-fm", "cfr"});  // (a constant frame rate is what editors want)
        if (wantDesktop || wantMic) {
            a.push_back("-a");
            a.push_back(wantDesktop && wantMic ? "default_output|default_input" : wantDesktop ? "default_output" : "default_input");
            if (container == "webm") rec::add(a, {"-ac", "opus"});
        }
        rec::add(a, {"-o", file});
        return a;
    }
    rec::setExtension(file, rec::extension(container));
    a = {"wf-recorder"};
    if (audioDev == "-") a.push_back("-a");
    else if (!audioDev.empty()) a.push_back("--audio=" + audioDev);
    if (!audioDev.empty() && container == "webm") rec::add(a, {"-C", "libopus"});
    if (app.cfg.recordFps > 0) { a.push_back("-r"); a.push_back(std::to_string(app.cfg.recordFps)); }
    if (!geometry.empty()) { a.push_back("-g"); a.push_back(geometry); }
    else if (!output.empty()) { a.push_back("-o"); a.push_back(output); }
    const std::vector<rec::Encoder> list = want == "cpu" ? std::vector<rec::Encoder>{} : rec::ffmpegEncoders();
    if (const rec::Encoder* e = rec::pick(list, want, container == "webm")) {
        rec::add(a, {"-c", e->codec + "_" + e->api});
        if (e->api == "vaapi") rec::add(a, {"-d", e->device});
        else rec::add(a, {"-p", "rc=vbr", "-p", "cq=28", "-p", "b=0"});  // (NVENC: constant quality, not FFmpeg's 2 Mb/s)
    } else if (container == "webm")
        rec::add(a, {"-c", "libvpx-vp9", "-p", "deadline=realtime", "-p", "cpu-used=8", "-p", "row-mt=1", "-p", "b=0", "-p", "crf=32"});
    a.push_back("-f");
    a.push_back(file);
    return a;
}

// The recorder's process: runs the recorder (relaying the shell's SIGINT, which stops it), makes the editor-friendly copy when asked
// (upstream's recEditorCompatible), then, like a screenshot, a notification with the first frame, where the file is, and buttons to open
// it or its folder. The notification waits for the answer apart from this process, whose end tells the shell the recording stopped.
void bloomRecRun(char* const argv[], const std::string& file, bool remux) {
    if (remux) recEditorCompatible(argv, file);
    else {
        sigset_t events;
        sigemptyset(&events);
        sigaddset(&events, SIGINT);
        sigaddset(&events, SIGCHLD);
        sigprocmask(SIG_BLOCK, &events, nullptr);
        signal(SIGCHLD, SIG_DFL);
        const pid_t recorder = fork();
        if (recorder == 0) {
            childSignalReset();
            execvp(argv[0], argv);
            _exit(127);
        }
        if (recorder < 0) return;
        pid_t done = 0;
        int status = 0;
        while (done == 0) {
            if (sigwaitinfo(&events, nullptr) == SIGINT) kill(recorder, SIGINT);
            done = waitpid(recorder, &status, WNOHANG);
            if (done < 0 && errno == EINTR) done = 0;
        }
    }
    rec::addSilentTrack(file);
    struct stat st{};
    if (stat(file.c_str(), &st) != 0 || st.st_size == 0) return;
    close_range(3, ~0U, CLOSE_RANGE_CLOEXEC);  // (the "recorder is alive" pipe must not live on in the notification)
    const std::string thumbs = rec::cacheFile("rec-thumbs");
    std::error_code ec;
    std::filesystem::create_directories(thumbs, ec);
    const std::string name = std::filesystem::path(file).filename().string();
    const std::string thumb = thumbs + "/" + name.substr(0, name.rfind('.')) + ".png";
    static const char* kScript =
        "f=\"$1\"; t=\"$2\"; "
        "ffmpeg -nostdin -loglevel quiet -y -i \"$f\" -frames:v 1 -vf scale=480:-2 \"$t\" || t=; "
        "a=\"$(timeout 900 notify-send -a bloom ${t:+-i \"$t\"} -A open=Open -A folder='Show in folder' -w 'Recording saved' \"$f\" 2>/dev/null)\"; "
        "case \"$a\" in open) exec xdg-open \"$f\";; folder) exec xdg-open \"${f%/*}\";; esac";
    runDetached({"bash", "-c", kScript, "bash", file.c_str(), thumb.c_str()});
}
