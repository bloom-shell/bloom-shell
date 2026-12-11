#!/usr/bin/env python3
"""The still picture of an animated wallpaper: the frame the shell paints under it, builds the palette from and shows in the sidebar.

The first frame is often the wrong one (a fade from black, the author's logo), and so is the preview of a Workshop item. So a few
frames are taken across the first half minute of a scene (rendered off screen by `bloom-wall debug-render`) or across a video
(ffmpeg), and the one picked is the most typical of them that also looks like a picture: a logo on a plain background, a dark fade
or a blank frame differs from the rest and has little colour, contrast or detail. The user can pick another one of them.

  bloom_frames.py still FILE      prints the still of FILE at once: the chosen frame, or while the frames are being made a quick
                                  one (the first frame, the project's preview); when they are ready the shell is told to use the
                                  chosen one (`bloom applytheme`), if FILE is still the wallpaper
  bloom_frames.py build FILE      makes the frames now (no output)
  bloom_frames.py list FILE       makes the frames if needed, prints JSON {"auto": i, "chosen": i, "frames": [paths]}
  bloom_frames.py pick FILE N     uses frame N from now on ("auto": the picked one), prints its path
  bloom_frames.py remake FILE     throws the frames away and makes them again (the engine got better, or the wallpaper was fixed);
                                  the choice goes back to the automatic one; prints what `list` prints

Frames live in ~/.cache/bloom/video-stills/<key>/ (the shell knows a still by that folder); choices in
~/.local/state/bloom/wall-frames.json.
"""
import hashlib
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

HOME = os.path.expanduser("~")
CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache"), "bloom", "video-stills")
STATE = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local", "state"), "bloom")
CHOICES = os.path.join(STATE, "wall-frames.json")
REMEMBERED = os.path.join(STATE, "video-wallpaper.txt")
HERE = os.path.dirname(os.path.abspath(__file__))
VERSION = "1"  # (part of the key: a change of the way frames are made or judged makes them again)

SCENE_TIMES = [1.5, 4, 8, 14, 22, 32]
VIDEO_FRACTIONS = [0.04, 0.16, 0.30, 0.45, 0.60, 0.78]
SAMPLE_W, SAMPLE_H = 64, 36


def read_json(path, default):
    try:
        with open(path, encoding="utf-8-sig") as f:
            return json.load(f)
    except (OSError, ValueError):
        return default


def write_json(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1)
    os.replace(tmp, path)


# ---------------------------------------------------------------- what to take frames of

def source(path):
    """("scene", project dir) or ("video", file), and the preview of a project (or "")."""
    if os.path.basename(path) != "project.json":
        return "video", path, ""
    project = read_json(path, {})
    folder = os.path.dirname(path)
    preview = project.get("preview")
    preview = os.path.join(folder, preview) if isinstance(preview, str) and preview else ""
    if preview and not os.path.isfile(preview):
        preview = ""
    if str(project.get("type", "")).lower() == "video" and isinstance(project.get("file"), str):
        return "video", os.path.join(folder, project["file"]), preview
    return "scene", folder, preview


def cache_key(path):
    st = os.stat(path)
    raw = f"{VERSION}|{path}|{st.st_mtime_ns}|{st.st_size}"
    return hashlib.sha1(raw.encode()).hexdigest()[:16]


def folder_of(path):
    return os.path.join(CACHE, cache_key(path))


def screen_size():
    """The largest screen, in pixels: frames are made at the size they are shown."""
    w = h = 0
    try:
        out = subprocess.run(["hyprctl", "-j", "monitors"], capture_output=True, text=True, timeout=3).stdout
        for m in json.loads(out or "[]"):
            mw, mh = int(m.get("width", 0)), int(m.get("height", 0))
            if int(m.get("transform", 0)) % 2:
                mw, mh = mh, mw
            if mw * mh > w * h:
                w, h = mw, mh
    except (OSError, ValueError, subprocess.SubprocessError):
        pass
    return (w, h) if w and h else (2560, 1440)


def engine():
    sys.path.insert(0, HERE)
    import bloom_wall  # noqa: E402 - the same lookup as the daemon's
    return bloom_wall.engine()


def ffmpeg(*args):
    return subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-y", *args], capture_output=True, timeout=120).returncode == 0


def duration(video):
    try:
        out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", video],
                             capture_output=True, text=True, timeout=20).stdout
        return float(out.strip())
    except (OSError, ValueError, subprocess.SubprocessError):
        return 0.0


def make_frames(path, folder, tag=""):
    """Writes f0.jpg ... (f0-TAG.jpg ... with a tag) into `folder`; returns their paths."""
    kind, target, _ = source(path)
    w, h = screen_size()
    os.makedirs(folder, exist_ok=True)
    frames = []
    with tempfile.TemporaryDirectory(prefix="bloom-frames-") as tmp:
        shots = []
        if kind == "scene":
            bw = engine()
            if bw:
                times = [f"{t:g}" for t in SCENE_TIMES]
                subprocess.run([bw, "debug-render", target, os.path.join(tmp, "s"), f"{w}x{h}", *times],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300)
                shots = sorted(os.path.join(tmp, n) for n in os.listdir(tmp) if n.endswith(".png"))
        else:
            length = duration(target)
            times = [length * f for f in VIDEO_FRACTIONS] if length > 2 else [0.0]
            for i, t in enumerate(times):
                out = os.path.join(tmp, f"v{i}.png")
                if ffmpeg("-ss", f"{t:.3f}", "-i", target, "-frames:v", "1", out) and os.path.isfile(out):
                    shots.append(out)
        for i, shot in enumerate(shots):
            out = os.path.join(folder, f"f{i}{'-' + tag if tag else ''}.jpg")
            if ffmpeg("-i", shot, "-q:v", "2", out + ".tmp.jpg"):
                os.replace(out + ".tmp.jpg", out)
                with open(out + ".src", "w", encoding="utf-8") as f:
                    f.write(path + "\n")  # (which wallpaper this still belongs to: a preset saved with only the still finds it again)
                frames.append(out)
    return frames


# ---------------------------------------------------------------- judging them

def sample(image):
    """The picture squeezed to SAMPLE_W x SAMPLE_H, as a list of (r, g, b) in 0..1."""
    try:
        raw = subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-i", image, "-vf", f"scale={SAMPLE_W}:{SAMPLE_H}:flags=area",
                              "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True, timeout=30).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    if len(raw) != SAMPLE_W * SAMPLE_H * 3:
        return []
    return [(raw[i] / 255, raw[i + 1] / 255, raw[i + 2] / 255) for i in range(0, len(raw), 3)]


def mean_std(values):
    n = len(values)
    m = sum(values) / n
    return m, math.sqrt(sum((v - m) ** 2 for v in values) / n)


def traits(px):
    lum = [0.2126 * r + 0.7152 * g + 0.0722 * b for r, g, b in px]
    lum_mean, lum_std = mean_std(lum)
    # Colourfulness (Hasler and Süsstrunk).
    rg_m, rg_s = mean_std([r - g for r, g, _ in px])
    yb_m, yb_s = mean_std([0.5 * (r + g) - b for r, g, b in px])
    colour = math.hypot(rg_s, yb_s) + 0.3 * math.hypot(rg_m, yb_m)
    # Detail: how much neighbours differ.
    edge = 0.0
    for y in range(SAMPLE_H - 1):
        for x in range(SAMPLE_W - 1):
            i = y * SAMPLE_W + x
            edge += abs(lum[i] - lum[i + 1]) + abs(lum[i] - lum[i + SAMPLE_W])
    edge /= (SAMPLE_W - 1) * (SAMPLE_H - 1)
    # Coverage: how much of the picture is not the background (the colour of most of the border). A logo on a plain field has little.
    border = [px[i] for i in range(SAMPLE_W)] + [px[(SAMPLE_H - 1) * SAMPLE_W + i] for i in range(SAMPLE_W)]
    border += [px[y * SAMPLE_W] for y in range(SAMPLE_H)] + [px[y * SAMPLE_W + SAMPLE_W - 1] for y in range(SAMPLE_H)]
    bg = tuple(sorted(c[k] for c in border)[len(border) // 2] for k in range(3))
    coverage = sum(1 for p in px if max(abs(p[k] - bg[k]) for k in range(3)) > 0.09) / len(px)
    return {"lum": lum_mean, "contrast": lum_std, "colour": colour, "edge": edge, "coverage": coverage}


def distance(a, b):
    return sum(abs(p[k] - q[k]) for p, q in zip(a, b) for k in range(3)) / (3 * len(a))


def best(frames):
    samples = [sample(f) for f in frames]
    usable = [i for i, s in enumerate(samples) if s]
    if not usable:
        return 0, []
    t = {i: traits(samples[i]) for i in usable}
    # How unlike the other frames it is: the typical look of the wallpaper is what most frames share, an intro is the odd one out.
    odd = {i: sum(distance(samples[i], samples[j]) for j in usable if j != i) / max(1, len(usable) - 1) for i in usable}

    def top(key):
        return max(t[i][key] for i in usable) or 1

    scores = {}
    for i in usable:
        s = 0.6 * t[i]["colour"] / top("colour") + 0.6 * t[i]["contrast"] / top("contrast") + 0.5 * t[i]["edge"] / top("edge")
        s += 0.8 * t[i]["coverage"]
        s -= 1.5 * odd[i] / (max(odd.values()) or 1)
        if t[i]["lum"] < 0.06 or t[i]["lum"] > 0.97:
            s -= 2
        if t[i]["coverage"] < 0.25:
            s -= 1
        scores[i] = round(s, 4)
    return max(usable, key=lambda i: scores[i]), [scores.get(i) for i in range(len(frames))]


# ---------------------------------------------------------------- the commands

def build(path, tag=""):
    folder = folder_of(path)
    meta = read_json(os.path.join(folder, "meta.json"), None)
    if not tag and meta and all(os.path.isfile(f) for f in meta.get("frames", [])) and meta.get("frames"):
        return meta
    frames = make_frames(path, folder, tag)
    if not frames:
        return None
    auto, scores = best(frames)
    meta = {"path": path, "frames": frames, "auto": auto, "scores": scores}
    write_json(os.path.join(folder, "meta.json"), meta)
    return meta


def chosen(path, meta):
    pick = read_json(CHOICES, {}).get(path)
    frames = meta["frames"]
    return pick if isinstance(pick, int) and 0 <= pick < len(frames) else meta["auto"]


def quick(path):
    """A still for the moment: the first frame of a video, the preview of a project."""
    kind, target, preview = source(path)
    folder = folder_of(path)
    out = os.path.join(folder, "quick.jpg")
    if os.path.isfile(out):
        return out
    os.makedirs(folder, exist_ok=True)
    src = target if kind == "video" else preview
    if src and ffmpeg("-i", src, "-frames:v", "1", "-q:v", "2", out + ".tmp.jpg"):
        os.replace(out + ".tmp.jpg", out)
        with open(out + ".src", "w", encoding="utf-8") as f:
            f.write(path + "\n")
        return out
    return ""


def tell_shell(still):
    cli = shutil.which("bloom") or os.path.join(HERE, "..", "build", "bloom")
    subprocess.run([cli, f"applytheme {still}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=20)


def current():
    try:
        with open(REMEMBERED, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


def main():
    if len(sys.argv) < 3:
        print((__doc__ or "").strip(), file=sys.stderr)
        return 2
    cmd, path = sys.argv[1], os.path.realpath(sys.argv[2])
    if not os.path.isfile(path):
        return 1
    if cmd == "still":
        meta = read_json(os.path.join(folder_of(path), "meta.json"), None)
        if meta and meta.get("frames") and all(os.path.isfile(f) for f in meta["frames"]):
            print(meta["frames"][chosen(path, meta)])
            return 0
        # The frames take a few seconds: a quick still now, the chosen one when they are ready.
        subprocess.Popen([sys.executable, os.path.abspath(__file__), "build-then-apply", path], stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        still = quick(path)
        if not still:
            return 1
        print(still)
        return 0
    if cmd == "build-then-apply":
        lock = os.path.join(folder_of(path), "building")
        os.makedirs(os.path.dirname(lock), exist_ok=True)
        try:
            if os.path.getmtime(lock) < __import__("time").time() - 600:
                os.unlink(lock)  # (left behind by one that was killed)
        except OSError:
            pass
        try:
            fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.close(fd)
        except FileExistsError:
            return 0  # (another one is making them)
        try:
            meta = build(path)
        finally:
            os.unlink(lock)
        if meta and current() == path:
            tell_shell(meta["frames"][chosen(path, meta)])
        return 0
    if cmd == "build":
        return 0 if build(path) else 1
    if cmd == "list":
        meta = build(path)
        if not meta:
            print(json.dumps({"auto": -1, "chosen": -1, "frames": []}))
            return 1
        print(json.dumps({"auto": meta["auto"], "chosen": chosen(path, meta), "frames": meta["frames"]}))
        return 0
    if cmd == "remake":
        # New names for the new frames: the shell keeps pictures by their path, and would go on showing the old ones.
        folder = folder_of(path)
        old = read_json(os.path.join(folder, "meta.json"), {}).get("frames", [])
        meta = build(path, tag=str(int(__import__("time").time())))
        choices = read_json(CHOICES, {})
        if choices.pop(path, None) is not None:
            write_json(CHOICES, choices)
        if not meta:
            print(json.dumps({"auto": -1, "chosen": -1, "frames": []}))
            return 1
        for f in old:
            if f not in meta["frames"]:
                for junk in (f, f + ".src"):
                    try:
                        os.unlink(junk)
                    except OSError:
                        pass
        print(json.dumps({"auto": meta["auto"], "chosen": chosen(path, meta), "frames": meta["frames"]}))
        return 0
    if cmd == "pick" and len(sys.argv) > 3:
        meta = build(path)
        if not meta:
            return 1
        choices = read_json(CHOICES, {})
        if sys.argv[3] == "auto":
            choices.pop(path, None)
        else:
            choices[path] = max(0, min(int(sys.argv[3]), len(meta["frames"]) - 1))
        write_json(CHOICES, choices)
        print(meta["frames"][chosen(path, meta)])
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main())
