#!/usr/bin/env python3
"""Wallpaper Engine wallpapers for the shell: the ones on disk, the Steam Workshop, and downloads through steamcmd.

  bloom_workshop.py installed [--lang ru-ru]
        every wallpaper on disk: Workshop items of the Steam libraries and of steamcmd's folder, the projects that come
        with Wallpaper Engine and the user's own
  bloom_workshop.py search [--query Q] [--sort S] [--days N] [--page N] [--tags a,b] [--exclude a,b] [--mature 0|1]
        one page of Workshop results (no Steam login needed to browse: the browse page carries its results as JSON);
        the previews are saved to ~/.cache/bloom/workshop-thumbs and their paths given as "thumb"
  bloom_workshop.py details ID
        the description and numbers of one item
  bloom_workshop.py download ID
        downloads the item with steamcmd into ~/.local/share/bloom/workshop; {"path": its project.json} or
        {"error": ..., "login": true} when steamcmd has no signed in session (see login)
  bloom_workshop.py remove ID
        deletes an item downloaded by download (items of the Steam client are the client's)
  bloom_workshop.py account
        the Steam account downloads use: the setting steamUser, else the one steamcmd remembers
  bloom_workshop.py login
        interactive, in a terminal: asks for the account if none is known and signs steamcmd in (password and Steam
        Guard once; steamcmd keeps the session after that)

Wallpaper Engine's Workshop items need an account that owns it, so anonymous downloads do not work. Every command
prints one JSON document; errors are {"error": "..."} with exit status 1.
"""
import concurrent.futures
import html
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.parse
import urllib.request
from typing import NoReturn

APPID = "431960"
TIMEOUT = 15
USER_AGENT = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36"
SUPPORTED_TYPES = {"scene", "video"}  # what bloom-wall draws; the rest is listed but cannot be applied
HOME = os.path.expanduser("~")
DATA = os.environ.get("XDG_DATA_HOME") or os.path.join(HOME, ".local", "share")
CACHE = os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache")
CONFIG = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "bloom-shell")
DOWNLOADS = os.path.join(DATA, "bloom", "workshop")  # steamcmd's +force_install_dir
THUMBS = os.path.join(CACHE, "bloom", "workshop-thumbs")


def out(data):
    print(json.dumps(data, ensure_ascii=False))


def fail(message, **extra) -> NoReturn:
    out({"error": message, **extra})
    sys.exit(1)


def options(argv):
    opts, key = {}, None
    for a in argv:
        if a.startswith("--"):
            key = a[2:]
            opts[key] = ""
        elif key is not None:
            opts[key] = a
            key = None
    return opts


def setting(key, default=""):
    value = default
    for name in ("config.json", "managed.json"):
        try:
            with open(os.path.join(CONFIG, name), encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict) and key in data:
                value = str(data[key])
        except (OSError, ValueError):
            pass
    return value


# ---------------------------------------------------------------- on disk

def steam_roots():
    candidates = [
        os.path.join(HOME, ".local/share/Steam"),
        os.path.join(HOME, ".steam/steam"),
        os.path.join(HOME, ".var/app/com.valvesoftware.Steam/.local/share/Steam"),
    ]
    return [c for c in candidates if os.path.isdir(c)]


def library_folders():
    seen = []
    for root in steam_roots():
        paths = [root]
        try:
            with open(os.path.join(root, "steamapps", "libraryfolders.vdf"), encoding="utf-8", errors="replace") as f:
                paths += re.findall(r'"path"\s+"([^"]+)"', f.read())
        except OSError:
            pass
        for p in paths:
            p = os.path.realpath(p.replace("\\\\", "/"))
            if p not in seen and os.path.isdir(p):
                seen.append(p)
    return seen


def workshop_dirs():
    dirs = [os.path.join(lib, "steamapps", "workshop", "content", APPID) for lib in library_folders()]
    dirs.append(os.path.join(DOWNLOADS, "steamapps", "workshop", "content", APPID))
    return [d for d in dirs if os.path.isdir(d)]


def engine_dir():
    for lib in library_folders():
        d = os.path.join(lib, "steamapps", "common", "wallpaper_engine")
        if os.path.isdir(d):
            return d
    return None


def load_locale(lang):
    """Wallpaper Engine's own strings, for the ui_* keys official projects use as labels."""
    d = engine_dir()
    if not d:
        return {}
    strings = {}
    for name in ("en-us", lang):
        if not name:
            continue
        try:
            with open(os.path.join(d, "locale", f"ui_{name.lower()}.json"), encoding="utf-8-sig") as f:
                strings.update(json.load(f))
        except (OSError, ValueError):
            pass
    return strings


def label(text, locale):
    if not isinstance(text, str):
        return ""
    text = locale.get(text, text)
    text = re.sub(r"<br\s*/?>", " ", text, flags=re.I)
    text = re.sub(r"<[^>]+>", "", text)
    return html.unescape(text).strip()


def properties(project, locale):
    props = project.get("general", {}).get("properties", {}) or {}
    found = []
    for key, p in props.items():
        if not isinstance(p, dict):
            continue
        ptype = str(p.get("type", "")).lower()
        if key == "schemecolor" or ptype in ("", "file", "directory", "scenetexture", "usershortcut"):
            continue
        entry = {"key": key, "type": ptype, "text": label(p.get("text", key), locale) or key, "value": p.get("value"),
                 "order": p.get("order", p.get("index", 0))}
        for k in ("min", "max", "step", "precision", "fraction", "condition"):
            if k in p:
                entry[k] = p[k]
        if isinstance(p.get("options"), list):
            entry["options"] = [{"label": label(o.get("label", ""), locale), "value": o.get("value")} for o in p["options"] if isinstance(o, dict)]
        found.append(entry)
    found.sort(key=lambda e: e["order"] if isinstance(e["order"], (int, float)) else 0)
    return found


def dir_size(path):
    total = 0
    for root, _, files in os.walk(path):
        for f in files:
            try:
                total += os.path.getsize(os.path.join(root, f))
            except OSError:
                pass
    return total


def read_project(path, source, locale):
    try:
        with open(os.path.join(path, "project.json"), encoding="utf-8-sig") as f:
            project = json.load(f)
    except (OSError, ValueError):
        return None
    ptype = str(project.get("type", "")).lower()
    preview = project.get("preview")
    preview = os.path.join(path, preview) if isinstance(preview, str) and preview else ""
    if preview and not os.path.isfile(preview):
        preview = ""
    base = os.path.basename(path)
    workshop_id = str(project.get("workshopid", "") or "")
    if source in ("workshop", "steamcmd"):
        workshop_id = workshop_id or base
    try:
        added = int(os.path.getmtime(path))
    except OSError:
        added = 0
    return {
        "id": workshop_id if source in ("workshop", "steamcmd") else f"{source}:{base}",
        "workshopId": workshop_id,
        "source": source,
        "dir": path,
        "path": os.path.join(path, "project.json"),
        "title": label(project.get("title", base), locale) or base,
        "description": label(project.get("description", ""), locale),
        "type": ptype,
        "supported": ptype in SUPPORTED_TYPES,
        "preview": preview,
        "tags": [t for t in project.get("tags") or [] if isinstance(t, str)],
        "rating": project.get("contentrating", "Everyone") or "Everyone",
        "properties": properties(project, locale),
        "size": dir_size(path),
        "added": added,
    }


def cmd_installed(opts):
    locale = load_locale(opts.get("lang", ""))
    items, seen = [], set()
    mine = os.path.realpath(os.path.join(DOWNLOADS, "steamapps", "workshop", "content", APPID))

    def scan(parent, source):
        try:
            names = sorted(os.listdir(parent))
        except OSError:
            return
        for name in names:
            d = os.path.join(parent, name)
            if not os.path.isfile(os.path.join(d, "project.json")):
                continue
            item = read_project(d, source, locale)
            # (an item both Steam and steamcmd downloaded is listed once, the Steam client's copy first)
            key = item["workshopId"] or d if item else d
            if item and key not in seen:
                seen.add(key)
                items.append(item)

    for d in workshop_dirs():
        scan(d, "steamcmd" if os.path.realpath(d) == mine else "workshop")
    engine = engine_dir()
    if engine:
        scan(os.path.join(engine, "projects", "myprojects"), "mine")
        scan(os.path.join(engine, "projects", "defaultprojects"), "default")
    out({"engine": engine or "", "items": items})


# ---------------------------------------------------------------- online

def fetch(url, data=None, raw=False):
    req = urllib.request.Request(url, data=data, headers={"User-Agent": USER_AGENT, "Accept-Language": "en-US,en;q=0.8"})
    with urllib.request.urlopen(req, timeout=TIMEOUT) as r:
        body = r.read()
    return body if raw else body.decode("utf-8", errors="replace")


def ssr_queries(page):
    m = re.search(r'<script type="application/json" id="valve-ssr-data"[^>]*>(.*?)</script>', page, re.S)
    if not m:
        return []
    found = []

    def walk(o):
        if isinstance(o, str) and len(o) > 50 and o[:1] in "[{":
            try:
                o = json.loads(o)
            except ValueError:
                return
        if isinstance(o, dict):
            if "queryKey" in o and "state" in o:
                found.append(o)
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)

    walk(json.loads(m.group(1)))
    return found


TYPES = {"scene", "video", "web", "application"}
RATINGS = {"everyone", "questionable", "mature"}


def normalize(r, authors):
    tags = [t.get("tag", "") for t in r.get("tags") or [] if isinstance(t, dict)]
    lower = [t.lower() for t in tags]
    votes = r.get("vote_data") or {}
    score = votes.get("score")
    return {
        "id": str(r.get("publishedfileid", "")),
        "title": r.get("title", ""),
        "preview": r.get("preview_url", ""),
        "tags": tags,
        "type": next((t for t in lower if t in TYPES), ""),
        "rating": next((t for t in tags if t.lower() in RATINGS), "Everyone"),
        "size": int(r.get("file_size") or 0),
        "created": int(r.get("time_created") or 0),
        "updated": int(r.get("time_updated") or 0),
        "subscriptions": int(r.get("subscriptions") or r.get("lifetime_subscriptions") or 0),
        "favorited": int(r.get("favorited") or 0),
        "views": int(r.get("views") or 0),
        "score": score if isinstance(score, (int, float)) else -1,
        "author": authors.get(str(r.get("creator", "")), ""),
        "description": r.get("short_description", "") or "",
    }


def thumb(item):
    """Saves the item's preview (scaled down by Steam's image server) and returns its path, or ""."""
    url = item.get("preview") or ""
    if not url:
        return ""
    path = os.path.join(THUMBS, f"{item['id']}.jpg")
    if os.path.isfile(path) and os.path.getsize(path) > 0:
        return path
    sep = "&" if "?" in url else "?"
    try:
        data = fetch(f"{url}{sep}imw=480&imh=270&ima=fit&impolicy=Letterbox&imcolor=%23000000&letterbox=false", raw=True)
    except Exception:  # noqa: BLE001 - a missing preview is not an error
        return ""
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)  # type: ignore[arg-type]
    os.replace(tmp, path)
    return path


def cmd_search(opts):
    sort = opts.get("sort") or "trend"
    params = [("appid", APPID), ("browsesort", sort), ("actualsort", sort), ("section", "readytouseitems"),
              ("p", opts.get("page") or "1"), ("numperpage", "30")]
    if sort == "trend":
        params.append(("days", opts.get("days") or "7"))
    if opts.get("query"):
        params.append(("searchtext", opts["query"]))
    for t in filter(None, (opts.get("tags") or "").split(",")):
        params.append(("requiredtags[]", t))
    exclude = list(filter(None, (opts.get("exclude") or "").split(",")))
    if opts.get("mature") != "1":
        exclude += ["Questionable", "Mature"]
    for t in dict.fromkeys(exclude):
        params.append(("excludedtags[]", t))
    try:
        page = fetch("https://steamcommunity.com/workshop/browse/?" + urllib.parse.urlencode(params))
    except Exception as e:  # noqa: BLE001 - shown in the panel as text
        fail(f"Workshop request failed: {e}")
    authors, result = {}, None
    for q in ssr_queries(page):
        key = q.get("queryKey") or []
        data = (q.get("state") or {}).get("data")
        if not key or not isinstance(data, dict):
            continue
        if key[0] == "workshop_browse" and "results" in data:
            result = data
        elif key[0] == "PlayerLinkDetails":
            pub = data.get("public_data") or {}
            authors[str(pub.get("steamid", ""))] = pub.get("persona_name", "")
    if result is None:
        fail("The Workshop page had no results (its layout changed?)")
    items = [normalize(r, authors) for r in result.get("results", [])]
    os.makedirs(THUMBS, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        for item, path in zip(items, pool.map(thumb, items)):
            item["thumb"] = path
    out({"page": int(result.get("current_page") or 1), "pages": int(result.get("total_pages") or 1),
         "total": int(result.get("total_count") or 0), "items": items})


def bbcode_to_text(s):
    s = re.sub(r"\[url=([^\]]+)\](.*?)\[/url\]", r"\2 (\1)", s, flags=re.S | re.I)
    s = re.sub(r"\[/?[a-z0-9*]+(=[^\]]*)?\]", "", s, flags=re.I)
    return s.strip()


def cmd_details(item_id):
    body = urllib.parse.urlencode({"itemcount": 1, "publishedfileids[0]": item_id}).encode()
    try:
        data = json.loads(fetch("https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/", body))
    except Exception as e:  # noqa: BLE001
        fail(f"Workshop request failed: {e}")
    details = (data.get("response", {}).get("publishedfiledetails") or [{}])[0]
    if details.get("result") != 1:
        fail("Item not found")
    item = normalize(details, {})
    item["description"] = bbcode_to_text(details.get("description", ""))
    out(item)


# ---------------------------------------------------------------- steamcmd

def steamcmd_configs():
    """config.vdf of the places steamcmd keeps its session (NixOS's wrapper, the usual installs)."""
    homes = [os.path.join(DATA, "steamcmd", ".local", "share", "Steam"), os.path.join(HOME, ".steam", "steamcmd"),
             os.path.join(HOME, "Steam"), os.path.join(HOME, ".local", "share", "Steam"), os.path.join(HOME, ".steam", "steam")]
    return [os.path.join(h, "config", "config.vdf") for h in homes if os.path.isfile(os.path.join(h, "config", "config.vdf"))]


def account():
    user = setting("steamUser").strip()
    if user:
        return user
    for path in steamcmd_configs():
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
        except OSError:
            continue
        m = re.search(r'"Accounts"\s*\{\s*"([^"]+)"', text)
        if m:
            return m.group(1)
    return ""


LOGIN_ERRORS = ("Cached credentials not found", "Invalid Password", "Login Failure", "FAILED (", "Two-factor", "need two-factor",
                "Steam Guard", "password:")


def cmd_download(item_id):
    if not re.fullmatch(r"\d+", item_id or ""):
        fail("Not a Workshop item id")
    if not shutil.which("steamcmd"):
        fail("steamcmd is not installed")
    user = account()
    if not user:
        fail("Sign in to Steam first", login=True)
    os.makedirs(DOWNLOADS, exist_ok=True)
    try:
        r = subprocess.run(["steamcmd", "+force_install_dir", DOWNLOADS, "+login", user, "+workshop_download_item", APPID, item_id, "+quit"],
                           stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=1800)
    except subprocess.TimeoutExpired:
        fail("steamcmd took too long")
    except OSError as e:
        fail(f"steamcmd could not start: {e}")
    log = re.sub(r"\x1b\[[0-9;]*m", "", r.stdout + r.stderr).replace("\r", "")
    m = re.search(r'Success\. Downloaded item \d+ to "([^"]+)"', log)
    if m and os.path.isfile(os.path.join(m.group(1), "project.json")):
        out({"path": os.path.join(m.group(1), "project.json")})
        return
    if any(e in log for e in LOGIN_ERRORS):
        fail("Steam asks to sign in again", login=True)
    m = re.search(r"ERROR! (.+)", log)
    fail(m.group(1).strip() if m else "steamcmd could not download it")


def cmd_remove(item_id):
    if not re.fullmatch(r"\d+", item_id or ""):
        fail("Not a Workshop item id")
    d = os.path.join(DOWNLOADS, "steamapps", "workshop", "content", APPID, item_id)
    if not os.path.isdir(d):
        fail("Only wallpapers downloaded here can be removed here")
    shutil.rmtree(d)
    out({"removed": item_id})


def cmd_login():
    """Run in a terminal: the password and the Steam Guard code go to steamcmd, never through the shell."""
    if not shutil.which("steamcmd"):
        input("steamcmd is not installed. Press Enter to close.")
        return
    user = account()
    if not user:
        user = input("Steam account name: ").strip()
        if not user:
            return
        subprocess.run(["bloom", f"set steamUser {user}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(f"Signing in {user}. steamcmd asks for the password and the Steam Guard code once, then keeps the session.\n")
    r = subprocess.run(["steamcmd", "+login", user, "+quit"])
    print("\nDone." if r.returncode == 0 else "\nsteamcmd ended with an error.")
    input("Press Enter to close.")


def main():
    if len(sys.argv) < 2:
        fail("usage: bloom_workshop.py installed | search | details ID | download ID | remove ID | account | login")
    cmd, rest = sys.argv[1], sys.argv[2:]
    if cmd == "installed":
        cmd_installed(options(rest))
    elif cmd == "search":
        cmd_search(options(rest))
    elif cmd == "details" and rest:
        cmd_details(rest[0])
    elif cmd == "download" and rest:
        cmd_download(rest[0])
    elif cmd == "remove" and rest:
        cmd_remove(rest[0])
    elif cmd == "account":
        out({"account": account(), "steamcmd": bool(shutil.which("steamcmd"))})
    elif cmd == "login":
        cmd_login()
    else:
        fail(f"unknown command {cmd}")


if __name__ == "__main__":
    main()
