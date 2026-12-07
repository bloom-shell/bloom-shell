#!/usr/bin/env python3
"""Who owns a file outside the shell's own folders, and may the shell write to it.

The shell's helpers change files of other programs (kitty.conf, gtk.css, Hyprland overrides, mimeapps.list...). On a declarative
system (NixOS with home-manager) some of those files are generated, and writing to them either fails or fights the generator. Every
helper asks `guard(path, purpose)` before it writes, and the answer depends on what the file is:

  free       a plain file (or a missing one in a plain folder)               written automatically (unless turned off)
  nix-live   a home-manager link that ends outside /nix/store                 written only once the user allows it in Settings
             (mkOutOfStoreSymlink: declared in Nix, but the file is editable)
  nix-store  a home-manager link into /nix/store, or a read-only file          never written; Settings shows what to add instead

Each guarded path is remembered in $XDG_STATE_HOME/bloom/integrations.json (what it is, what for, the last answer) so Settings can list
them, and the user's answers live in $XDG_CONFIG_HOME/bloom-shell/integrations.json: one per file ("deny" also stops a free one)
and one per group (GROUPS: "deny" turns off every file of the group, e.g. all of Hyprland).

  integration.py --status                 every known path as JSON
  integration.py --tsv                    the same, one tab-separated line each (for Settings)
  integration.py --groups                 the groups (one switch each in Settings) and whether they are allowed
  integration.py --set PATH allow|deny|ask
  integration.py --set-group GROUP allow|deny
  integration.py --group-allowed GROUP    exit 0 when the group may be changed from Settings
  integration.py --check PATH             print what the file is
"""
import json
import os
import subprocess
import sys
import tempfile

HOME = os.path.expanduser("~")
STATE = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local", "state"), "bloom")
CONFIG = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "bloom-shell")
LOG = os.path.join(STATE, "integrations.json")
DECISIONS = os.path.join(CONFIG, "integrations.json")
NIX_DECISIONS = os.path.join(CONFIG, "integrations-managed.json")  # (read-only, from the home-manager module: wins)
STORE = "/nix/store/"


def _read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def _write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".integrations.")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, sort_keys=True)
        f.write("\n")
    os.replace(tmp, path)


def _hops(path):
    """Every link target met while resolving `path`, component by component (so a linked parent folder counts too)."""
    hops, parts, cur, seen = [], os.path.abspath(path).split(os.sep)[1:], "/", 0
    while parts and seen < 64:
        nxt = os.path.join(cur, parts.pop(0))
        if os.path.islink(nxt):
            seen += 1
            target = os.readlink(nxt)
            hops.append(target if os.path.isabs(target) else os.path.normpath(os.path.join(cur, target)))
            parts = os.path.abspath(hops[-1]).split(os.sep)[1:] + parts
            cur = "/"
        else:
            cur = nxt
    return hops


def classify(path):
    """(kind, real path): kind is free, nix-live or nix-store (see the module doc)."""
    path = os.path.abspath(os.path.expanduser(path))
    real = os.path.realpath(path)
    if any(h.startswith(STORE) for h in _hops(path)):
        return ("nix-store" if real.startswith(STORE) else "nix-live"), real
    if os.path.exists(path):
        return ("free" if os.access(path, os.W_OK) else "nix-store"), real
    parent = os.path.dirname(path)
    while parent and not os.path.exists(parent):
        parent = os.path.dirname(parent)
    return ("free" if os.access(parent or "/", os.W_OK) else "nix-store"), real


def _notify(path, purpose):
    try:
        subprocess.Popen(["notify-send", "-a", "bloom-shell", "-i", "dialog-question", "A file managed by Nix",
                          "%s\n%s is declared in your Nix config but can be edited. Allow it in Settings > System > Integrations."
                          % (purpose, path.replace(HOME, "~"))], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        pass


# Groups: one switch in Settings for every file of a kind. "deny" turns the whole group off, files that would be automatic included.
GROUPS = [
    ("hyprland", "Hyprland", "Settings > Hyprland: options, displays, idle, animations, window rules and border colors"),
    ("terminal", "Terminal colors", "kitty, Ghostty and the fish start-up colors"),
    ("gtk", "GTK", "GTK colors (gtk.css) and GTK settings (settings.ini)"),
    ("kde", "KDE and Qt", "The KDE color scheme and qt5ct / qt6ct"),
    ("desktop", "Desktop", "Default cursor, default apps, the file chooser portal, Firefox"),
    ("niri", "niri", "Settings > Niri"),
]


def group_of(purpose):
    head = purpose.split(":", 1)[0].strip().lower()
    for prefix, group in (("hyprland", "hyprland"), ("hypridle", "hyprland"), ("kitty", "terminal"), ("ghostty", "terminal"),
                          ("fish", "terminal"), ("gtk", "gtk"), ("kde", "kde"), ("qt", "kde"), ("niri", "niri")):
        if head.startswith(prefix):
            return group
    return "desktop"


def _decisions(own_only=False):
    d = _read(DECISIONS)
    paths = dict(d.get("paths", {}))
    paths.update({k: v for k, v in d.items() if k.startswith("/") and isinstance(v, str)})  # (the first, flat format)
    groups = dict(d.get("groups", {}))
    if not own_only:
        groups.update(_read(NIX_DECISIONS).get("groups", {}))
    return groups, paths


def group_allowed(group):
    return _decisions()[0].get(group, "allow") != "deny"


def guard(path, purpose, snippet=""):
    """True when the shell may write `path` now. `purpose` says what for (shown in Settings, and its first word picks the group);
    `snippet` is what to add to one's own config instead, when the file cannot be written."""
    path = os.path.abspath(os.path.expanduser(path))
    kind, real = classify(path)
    groups, paths = _decisions()
    decision = paths.get(path, "ask")
    group = group_of(purpose)
    allowed = groups.get(group, "allow") != "deny" and decision != "deny" and (kind == "free" or (kind == "nix-live" and decision == "allow"))
    log = _read(LOG)
    old = log.get(path, {})
    log[path] = {"kind": kind, "real": real, "purpose": purpose, "snippet": snippet or old.get("snippet", ""), "allowed": allowed}
    if log != _read(LOG):
        _write(LOG, log)
    if kind == "nix-live" and decision == "ask" and groups.get(group) != "deny" and old.get("kind") != "nix-live":
        _notify(path, purpose)  # (once per file, the first time it is met)
    return allowed


def known_points():
    """Every file the shell's helpers may write, whether they have touched it yet or not: (path, purpose, snippet)."""
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.insert(0, here)
    points = []
    for name in ("templates", "hyprconf", "system_appearance", "system_session", "niriconf"):
        try:
            points += list(getattr(__import__(name), "integration_points", lambda: [])())
        except Exception:  # (a helper that cannot load here simply adds nothing)
            pass
    return points


def status():
    log = _read(LOG)
    groups, paths = _decisions()
    entries = {p: {"purpose": e.get("purpose", ""), "snippet": e.get("snippet", "")} for p, e in log.items()}
    for path, purpose, snippet in known_points():
        path = os.path.abspath(os.path.expanduser(path))
        e = entries.setdefault(path, {"purpose": purpose, "snippet": snippet})
        e["snippet"] = e["snippet"] or snippet
    out = []
    for path, e in sorted(entries.items(), key=lambda kv: (group_of(kv[1]["purpose"]), kv[0])):
        kind, real = classify(path)  # (fresh: a rebuild may have changed it since)
        out.append({"path": path, "kind": kind, "real": real, "purpose": e["purpose"], "snippet": e["snippet"],
                    "decision": paths.get(path, "ask"), "group": group_of(e["purpose"])})
    return out


def set_decision(path, value):
    path = os.path.abspath(os.path.expanduser(path))
    groups, paths = _decisions(own_only=True)
    if value == "ask":
        paths.pop(path, None)
    else:
        paths[path] = value
    _write(DECISIONS, {"groups": groups, "paths": paths})


def set_group(group, value):
    groups, paths = _decisions(own_only=True)
    if value == "allow":
        groups.pop(group, None)
    else:
        groups[group] = "deny"
    _write(DECISIONS, {"groups": groups, "paths": paths})


def main():
    a = sys.argv[1:]
    esc = lambda t: t.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", " ")
    if a == ["--status"]:
        print(json.dumps(status(), indent=1))
    elif a == ["--tsv"]:  # (for Settings: path, kind, decision, purpose, snippet, group; newlines in the snippet as \\n)
        for e in status():
            print("\t".join([e["path"], e["kind"], e["decision"], esc(e["purpose"]), esc(e["snippet"]), e["group"]]))
    elif a == ["--groups"]:  # (for Settings: id, title, description, allow|deny, "nix" when the home-manager module sets it)
        g, nix = _decisions()[0], _read(NIX_DECISIONS).get("groups", {})
        for gid, title, desc in GROUPS:
            print("\t".join([gid, title, desc, g.get(gid, "allow"), "nix" if gid in nix else ""]))
    elif len(a) == 3 and a[0] == "--set" and a[2] in ("allow", "deny", "ask"):
        set_decision(a[1], a[2])
    elif len(a) == 3 and a[0] == "--set-group" and a[2] in ("allow", "deny"):
        set_group(a[1], a[2])
    elif len(a) == 2 and a[0] == "--group-allowed":
        return 0 if group_allowed(a[1]) else 1
    elif len(a) == 2 and a[0] == "--check":
        print("%s\t%s" % classify(a[1]))
    else:
        print((__doc__ or "").strip(), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
