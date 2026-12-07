#!/usr/bin/env python3
"""Who owns a file outside the shell's own folders, and may the shell write to it.

The shell's helpers change files of other programs (kitty.conf, gtk.css, Hyprland overrides, mimeapps.list...). On a declarative
system (NixOS with home-manager) some of those files are generated, and writing to them either fails or fights the generator. Every
helper asks `guard(path, purpose)` before it writes, and the answer depends on what the file is:

  free       a plain file (or a missing one in a plain folder)               written automatically
  nix-live   a home-manager link that ends outside /nix/store                 written only once the user allows it in Settings
             (mkOutOfStoreSymlink: declared in Nix, but the file is editable)
  nix-store  a home-manager link into /nix/store, or a read-only file          never written; Settings shows what to add instead

Each guarded path is remembered in $XDG_STATE_HOME/bloom/integrations.json (what it is, what for, the last answer) so Settings can list
them, and the user's answers for nix-live files live in $XDG_CONFIG_HOME/bloom-shell/integrations.json.

  integration.py --status                 every known path as JSON
  integration.py --tsv                    the same, one tab-separated line each (for Settings)
  integration.py --set PATH allow|deny|ask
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


def guard(path, purpose, snippet=""):
    """True when the shell may write `path` now. `purpose` says what for (shown in Settings); `snippet` is what to add to one's own
    config instead, when the file cannot be written."""
    path = os.path.abspath(os.path.expanduser(path))
    kind, real = classify(path)
    decision = _read(DECISIONS).get(path, "ask")
    allowed = kind == "free" or (kind == "nix-live" and decision == "allow")
    log = _read(LOG)
    old = log.get(path, {})
    log[path] = {"kind": kind, "real": real, "purpose": purpose, "snippet": snippet or old.get("snippet", ""), "allowed": allowed}
    if log != _read(LOG):
        _write(LOG, log)
    if kind == "nix-live" and decision == "ask" and old.get("kind") != "nix-live":
        _notify(path, purpose)  # (once per file, the first time it is met)
    return allowed


def status():
    log, decisions = _read(LOG), _read(DECISIONS)
    out = []
    for path, e in sorted(log.items()):
        kind, real = classify(path)  # (fresh: a rebuild may have changed it since)
        out.append({"path": path, "kind": kind, "real": real, "purpose": e.get("purpose", ""), "snippet": e.get("snippet", ""),
                    "decision": decisions.get(path, "ask")})
    return out


def set_decision(path, value):
    path = os.path.abspath(os.path.expanduser(path))
    d = _read(DECISIONS)
    if value == "ask":
        d.pop(path, None)
    else:
        d[path] = value
    _write(DECISIONS, d)


def main():
    a = sys.argv[1:]
    if a == ["--status"]:
        print(json.dumps(status(), indent=1))
    elif a == ["--tsv"]:  # (for Settings: path, kind, decision, purpose, snippet; newlines in the snippet as \\n)
        for e in status():
            print("\t".join([e["path"], e["kind"], e["decision"], e["purpose"], e["snippet"].replace("\\", "\\\\").replace("\n", "\\n")]))
    elif len(a) == 3 and a[0] == "--set" and a[2] in ("allow", "deny", "ask"):
        set_decision(a[1], a[2])
    elif len(a) == 2 and a[0] == "--check":
        print("%s\t%s" % classify(a[1]))
    else:
        print((__doc__ or "").strip(), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
