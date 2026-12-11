#!/usr/bin/env python3
"""bloom-wall, the animated wallpaper daemon (videos and Wallpaper Engine scenes), behind the shell's video wallpaper.

scripts/video_wallpaper.sh hands every call here first. Exit 99 means "not ours": it goes on with mpvpaper.

  still FILE        the still picture of FILE: its best frame (bloom_frames.py), also for videos mpvpaper plays
  start FILE        bloom-wall shows FILE (a video or a Wallpaper Engine project.json), when it is installed
  stop              bloom-wall quits; then mpvpaper's stop runs as well (99)
  pause | resume    bloom-wall stops or goes on, while it runs
  covered           0 while bloom-wall runs: it stops by itself where windows cover it
  restore           shows the remembered wallpaper again (login, a restart of the shell)

The shell's own:
  available         exit 0 when bloom-wall is installed
  configure         hands it the frame rate, the visible minimum and the volume of config.json
  apply FILE        shows FILE again with its properties and zoom (they changed), when it is the wallpaper
  status            bloom-wall's status JSON (exit 1: it does not run)

bloom-wall is the command of the setting wallEngine, else `bloom-wall` on PATH. The properties and the zoom of each
wallpaper (what the Workshop panel sets) are kept in ~/.local/state/bloom/wall-properties.json.
"""
import json
import os
import shutil
import subprocess
import sys
import time

HOME = os.path.expanduser("~")
STATE = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local", "state"), "bloom")
CONFIG = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "bloom-shell")
REMEMBERED = os.path.join(STATE, "video-wallpaper.txt")
PROPERTIES = os.path.join(STATE, "wall-properties.json")
LOG = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache"), "bloom", "bloom-wall.log")
HERE = os.path.dirname(os.path.abspath(__file__))
NOT_OURS = 99


def read_json(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return default


def setting(key, default=""):
    """A key of config.json, with managed.json (settings fixed in Nix) laid over it."""
    value = default
    for name in ("config.json", "managed.json"):
        data = read_json(os.path.join(CONFIG, name), {})
        if isinstance(data, dict) and key in data:
            value = str(data[key])
    return value


def engine():
    configured = os.path.expanduser(setting("wallEngine").strip())
    if configured:
        found = shutil.which(configured)
        if found:
            return found
    return shutil.which("bloom-wall")


def run(bw, *args, quiet=True):
    try:
        r = subprocess.run([bw, *args], capture_output=True, text=True, timeout=20)
    except (OSError, subprocess.SubprocessError):
        return False, ""
    if not quiet and r.returncode != 0 and r.stderr:
        sys.stderr.write(r.stderr)
    return r.returncode == 0, r.stdout


def running(bw):
    return run(bw, "status")[0]


def ensure(bw):
    if running(bw):
        return True
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    with open(LOG, "ab") as log:
        subprocess.Popen([bw], stdin=subprocess.DEVNULL, stdout=log, stderr=log, start_new_session=True)
    for _ in range(60):
        time.sleep(0.1)
        if running(bw):
            configure(bw)
            return True
    return False


def number(key, default, low, high):
    try:
        v = float(setting(key, str(default)))
    except ValueError:
        v = default
    return str(min(max(v, low), high))


def configure(bw):
    return run(bw, "configure", "--fps", number("wallFps", 30, 1, 240), "--min-visible", number("wallMinVisible", 0, 0, 100),
               "--volume", number("wallVolume", 100, 0, 100))[0]


def is_project(path):
    return os.path.basename(path) == "project.json"


def set_args(path):
    data = read_json(PROPERTIES, {})
    props = (data.get("properties") or {}).get(path) or {}
    zoom = (data.get("zoom") or {}).get(path, 1)
    args = ["set", path]
    # Always for a scene, {} too: without -p bloom-wall keeps the values it was
    # last given, so a property set back to its default would never reach it.
    if is_project(path):
        args += ["-p", json.dumps(props)]
    if zoom != 1:
        args += ["-z", str(zoom)]
    return args


def notify(title, body):
    try:
        subprocess.Popen(["notify-send", "-a", "Wallpaper", title, body], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        pass


def remembered():
    try:
        with open(REMEMBERED, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


def show(bw, path):
    subprocess.run(["pkill", "-KILL", "-x", "mpvpaper"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not ensure(bw):
        notify("Can't show this wallpaper", "bloom-wall did not start")
        return 1
    ok, _ = run(bw, *set_args(path), quiet=False)
    if not ok:
        notify("Can't show this wallpaper", "bloom-wall could not load it")
        return 1
    return 0


def main():
    if len(sys.argv) < 2:
        print((__doc__ or "").strip(), file=sys.stderr)
        return 2
    cmd, rest = sys.argv[1], sys.argv[2:]
    if cmd == "still":
        os.execv(sys.executable, [sys.executable, os.path.join(HERE, "bloom_frames.py"), "still", *rest])
    bw = engine()
    if cmd == "available":
        return 0 if bw else 1
    if cmd == "start":
        if not rest or not os.path.isfile(rest[0]):
            return 1
        path = os.path.realpath(rest[0])
        if not bw:
            if is_project(path):
                notify("Can't show this wallpaper", "Wallpaper Engine wallpapers need bloom-wall")
                return 1
            return NOT_OURS
        os.makedirs(STATE, exist_ok=True)
        with open(REMEMBERED, "w", encoding="utf-8") as f:
            f.write(path + "\n")
        return show(bw, path)
    if cmd == "stop":
        if bw and running(bw):
            run(bw, "quit")
        return NOT_OURS
    if cmd == "restore":
        path = remembered()
        if not path or not os.path.isfile(path):
            return 0
        if not bw:
            return 0 if is_project(path) else NOT_OURS
        if running(bw):
            # The shell was restarted: its still, mapped just now, lies over bloom-wall's layer (both are background layers, stacked in
            # the order they were mapped). bloom-wall starts again so that its layer comes after, once the still is up.
            run(bw, "quit")
            for _ in range(30):
                if not running(bw):
                    break
                time.sleep(0.1)
            time.sleep(1.0)
        return show(bw, path)
    if cmd == "apply":
        if bw and rest and remembered() == os.path.realpath(rest[0]) and running(bw):
            return 0 if run(bw, *set_args(os.path.realpath(rest[0])))[0] else 1
        return 0
    if cmd in ("pause", "resume", "covered", "configure", "status"):
        if not bw or not running(bw):
            return 1 if cmd in ("configure", "status") else NOT_OURS
        if cmd == "covered":
            print(0)
            return 0
        if cmd == "configure":
            return 0 if configure(bw) else 1
        ok, out = run(bw, cmd)
        if cmd == "status":
            sys.stdout.write(out)
        return 0 if ok else 1
    return NOT_OURS


if __name__ == "__main__":
    sys.exit(main())
