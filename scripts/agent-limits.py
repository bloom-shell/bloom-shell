#!/usr/bin/env python3
"""Collect plan usage for the local AI coding agents.

Three agents, three completely different ways of asking:

  claude       OAuth against api.anthropic.com, bearer token out of the CLI's
               own credentials file. The token lives ~8h, so it is refreshed
               here when it is about to expire -- otherwise the widget goes
               blind between `claude` sessions.
  codex        Bearer token out of ~/.codex/auth.json against the ChatGPT
               backend.
  antigravity  Bearer token out of the Secret Service entry `agy` keeps
               against Google's Cloud Code backend. Only `agy` refreshes it,
               so an hour after the last session it expires and the last
               reading is remembered and served with `stale` set.

One failing agent never takes the others down: every provider returns its own
state and the report always lists all three.

Besides the plan limits, what upstream's ai-usage.py reads (its functions are used, not copied): the Claude Code sessions open now and
the tokens of its current 5 hour window, and with --reset-credits the usage resets available on the Codex account (asked through the
`codex` CLI, read only, at most every 5 minutes).

Output (stdout, one JSON object; --tsv prints the same as tab-separated lines for the shell:
`P id name state installed stale capturedAt plan message`, `W id kind label usedPct resetsAt` and `X id key value`):

    {"generatedAt": 1757430000,
     "providers": [{"id": "claude", "name": "Claude Code", "state": "ok",
                    "plan": "max",
                    "installed": true,
                    "windows": [{"id": "session", "kind": "session", "label": "Session",
                                 "usedPct": 62, "resetsAt": 1757438000}],
                    "extras": {"sessions": 2, "tokens": 1830000}}]}

`extras`: claude has sessions and tokens; codex has resets (a count) and resetExpiries (comma-separated unix seconds, 0 for none, -1
unknown) when --reset-credits is given and the account answered.

`state` is one of ok | unavailable | error; `kind` is session (the short window, 5h on
the paid plans) | weekly | other; `installed` says whether the agent is on this PC; `resetsAt` is unix seconds, 0 when
the endpoint did not say. Tokens are never printed, not even on error.
"""

import base64
import fcntl
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request

CACHE_TTL = 60  # seconds; the Claude usage endpoint 429s well before this
HTTP_TIMEOUT = 10
REFRESH_BUFFER = 300  # refresh the token this long before it expires

CLAUDE_CREDS = os.path.expanduser("~/.claude/.credentials.json")
CLAUDE_USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
CLAUDE_TOKEN_URL = "https://platform.claude.com/v1/oauth/token"
CLAUDE_CLIENT_ID = "9d1c250a-e61b-44d9-88ed-5944d1962f5e"  # public Claude CLI id
CLAUDE_BETA = "oauth-2025-04-20"

CODEX_AUTH = os.path.expanduser("~/.codex/auth.json")
CODEX_USAGE_URL = "https://chatgpt.com/backend-api/wham/usage"

ANTIGRAVITY_API = "https://cloudcode-pa.googleapis.com"
ANTIGRAVITY_KEYRING_SERVICE = "gemini"
ANTIGRAVITY_KEYRING_USER = "antigravity"

# Anything the agents wrote themselves. A credentials file is a few hundred
# bytes; a cap keeps a corrupted or hostile file from being read into memory
# whole before json even sees it.
MAX_CREDS_BYTES = 256 * 1024
MAX_RESP_BYTES = 2 * 1024 * 1024


def upstream_usage():
    """Upstream's scripts/ai-usage.py as a module (its file name is not importable as is)."""
    spec = importlib.util.spec_from_file_location("ai_usage", os.path.join(os.path.dirname(os.path.abspath(__file__)), "ai-usage.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def cache_dir():
    base = os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")
    path = os.path.join(base, "bloom")
    os.makedirs(path, exist_ok=True)
    return path


def read_json(path, cap=MAX_CREDS_BYTES):
    with open(path, "rb") as handle:
        raw = handle.read(cap + 1)
    if len(raw) > cap:
        raise ValueError("file is implausibly large")
    return json.loads(raw.decode("utf-8"))


def http_json(url, *, headers=None, data=None):
    """POST when data is given, GET otherwise. Returns (status, parsed body)."""
    body = json.dumps(data).encode("utf-8") if data is not None else None
    request = urllib.request.Request(url, data=body, headers=headers or {})
    if body is not None:
        request.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT) as response:
            payload = response.read(MAX_RESP_BYTES)
            return response.status, json.loads(payload.decode("utf-8"))
    except urllib.error.HTTPError as error:
        return error.code, None


def pct(value):
    try:
        number = float(value)
    except (TypeError, ValueError):
        return 0
    return max(0, min(100, round(number)))


def epoch(value):
    """Accept the several shapes these APIs use for a reset time."""
    if value in (None, "", 0):
        return 0
    if isinstance(value, (int, float)):
        # Milliseconds if it is far past the year 2100 as seconds.
        return int(value / 1000 if value > 4102444800 else value)
    text = str(value).strip().replace("Z", "+00:00")
    try:
        import datetime

        return int(datetime.datetime.fromisoformat(text).timestamp())
    except ValueError:
        return 0


def window_label(seconds):
    """Name a window by how long it is: Codex sizes them per plan, so the
    'primary' window is 5h on a paid plan and a month on the free one."""
    if not isinstance(seconds, (int, float)) or seconds <= 0:
        return "Usage"
    hours = seconds / 3600.0
    if hours < 24:
        return f"{round(hours)}h"
    days = round(hours / 24)
    if days == 7:
        return "Weekly"
    if days in (30, 31):
        return "Monthly"
    return f"{days}d"


def window_kind(seconds):
    """session for a window of hours, weekly for a week, other for the rest (a month on Codex's free plan)."""
    if not isinstance(seconds, (int, float)) or seconds <= 0:
        return "other"
    hours = seconds / 3600.0
    if hours < 24:
        return "session"
    return "weekly" if round(hours / 24) == 7 else "other"


# The agent's program or its folder: the popup lists the agents this PC has.
INSTALLED = {
    "claude": (("claude",), ("~/.claude",)),
    "codex": (("codex",), ("~/.codex",)),
    "antigravity": (("agy", "antigravity"), ("~/.antigravity", "~/.gemini/antigravity")),
}


def installed(pid):
    commands, folders = INSTALLED.get(pid, ((), ()))
    return any(shutil.which(c) for c in commands) or any(os.path.isdir(os.path.expanduser(f)) for f in folders)


def provider(pid, name, state, *, message="", plan="", windows=None):
    return {
        "id": pid,
        "name": name,
        "state": state,
        "message": message,
        "plan": plan,
        "windows": windows or [],
        # Filled in by the snapshot layer when the numbers are remembered
        # rather than fetched.
        "stale": False,
        "capturedAt": 0,
        "extras": {},
    }


# --------------------------------------------------------------------------
# Claude Code
# --------------------------------------------------------------------------

def claude_refresh(creds):
    """Trade the refresh token for a new access token and persist the result.

    Anthropic rotates refresh tokens, so a refresh that is not written back
    invalidates the one on disk and logs the user out of their CLI. The write
    re-reads the file first: this process holds a lock against other copies of
    itself, but not against `claude` itself, and the POST above took seconds.
    """
    oauth = creds.get("claudeAiOauth") or {}
    refresh_token = oauth.get("refreshToken")
    if not refresh_token:
        return None

    status, body = http_json(
        CLAUDE_TOKEN_URL,
        headers={"anthropic-beta": CLAUDE_BETA, "User-Agent": "claude-cli/1.0"},
        data={
            "grant_type": "refresh_token",
            "client_id": CLAUDE_CLIENT_ID,
            "refresh_token": refresh_token,
        },
    )
    if status != 200 or not isinstance(body, dict):
        return None

    access_token = body.get("access_token")
    if not isinstance(access_token, str) or not access_token:
        return None

    try:
        current = read_json(CLAUDE_CREDS)
    except (OSError, ValueError):
        return access_token  # usable now, just not persistable

    section = current.setdefault("claudeAiOauth", {})
    section["accessToken"] = access_token
    if isinstance(body.get("refresh_token"), str) and body["refresh_token"]:
        section["refreshToken"] = body["refresh_token"]
    expires_in = body.get("expires_in")
    section["expiresAt"] = int(time.time() * 1000) + int(
        (expires_in if isinstance(expires_in, (int, float)) else 3600) * 1000
    )

    # Same directory, so the replace is atomic; 0600 before anything is
    # written, so the token is never briefly world readable.
    temp = CLAUDE_CREDS + ".bloom-shell.tmp"
    handle = os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        with os.fdopen(handle, "w") as stream:
            json.dump(current, stream, indent=2)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp, CLAUDE_CREDS)
    except OSError:
        try:
            os.unlink(temp)
        except OSError:
            pass
    return access_token


def claude_windows(usage):
    """Every window the endpoint reports, session and weekly first."""
    labels = {
        "five_hour": ("session", "Session"),
        "seven_day": ("weekly", "Weekly"),
    }
    windows = []
    for key in ("five_hour", "seven_day"):
        entry = usage.get(key)
        if isinstance(entry, dict):
            wid, label = labels[key]
            windows.append({
                "id": wid,
                "kind": wid,
                "label": label,
                "usedPct": pct(entry.get("utilization")),
                "resetsAt": epoch(entry.get("resets_at")),
            })
    # Per-model weekly caps arrive as seven_day_opus, seven_day_sonnet, ...
    # Not every seven_day_* key is a cap: seven_day_breakdown splits the weekly
    # usage by product and has no utilization of its own.
    for key, entry in sorted(usage.items()):
        if not key.startswith("seven_day_") or not isinstance(entry, dict):
            continue
        if entry.get("utilization") is None:
            continue
        model = key[len("seven_day_"):]
        windows.append({
            "id": key,
            "kind": "other",
            "label": model.replace("_", " ").title(),
            "usedPct": pct(entry.get("utilization")),
            "resetsAt": epoch(entry.get("resets_at")),
        })
    return windows


def collect_claude():
    name = "Claude Code"
    try:
        creds = read_json(CLAUDE_CREDS)
    except FileNotFoundError:
        return provider("claude", name, "unavailable", message="not signed in")
    except (OSError, ValueError):
        return provider("claude", name, "error", message="unreadable credentials")

    oauth = creds.get("claudeAiOauth") or {}
    token = oauth.get("accessToken")
    expires_at = oauth.get("expiresAt") or 0
    if isinstance(expires_at, (int, float)) and expires_at / 1000 - time.time() < REFRESH_BUFFER:
        token = claude_refresh(creds) or token
    if not token:
        return provider("claude", name, "unavailable", message="not signed in")

    status, body = http_json(
        CLAUDE_USAGE_URL,
        headers={"Authorization": f"Bearer {token}", "anthropic-beta": CLAUDE_BETA},
    )
    if status == 429:
        return provider("claude", name, "error", message="rate limited, try later")
    if status in (401, 403):
        return provider("claude", name, "unavailable", message="sign in again")
    if status != 200 or not isinstance(body, dict):
        return provider("claude", name, "error", message=f"HTTP {status}")

    return provider(
        "claude", name, "ok",
        plan=str(oauth.get("subscriptionType") or ""),
        windows=claude_windows(body),
    )


# --------------------------------------------------------------------------
# Codex
# --------------------------------------------------------------------------

def collect_codex():
    name = "Codex"
    token = ""
    try:
        auth = read_json(CODEX_AUTH)
        token = ((auth.get("tokens") or {}).get("access_token")) or ""
    except FileNotFoundError:
        token = ""
    except (OSError, ValueError):
        return provider("codex", name, "error", message="unreadable credentials")
    if not token:
        token = os.environ.get("OPENAI_API_KEY", "")
    if not token:
        return provider("codex", name, "unavailable", message="run `codex login`")

    status, body = http_json(
        CODEX_USAGE_URL,
        headers={"Authorization": f"Bearer {token}", "User-Agent": "bloom-shell"},
    )
    if status in (401, 403):
        return provider("codex", name, "unavailable", message="sign in again")
    if status != 200 or not isinstance(body, dict):
        return provider("codex", name, "error", message=f"HTTP {status}")

    limits = body.get("rate_limit") or {}
    windows = []
    for key, wid in (("primary_window", "session"), ("secondary_window", "weekly")):
        entry = limits.get(key)
        if not isinstance(entry, dict):
            continue
        resets = entry.get("reset_at")
        if not resets and entry.get("reset_after_seconds"):
            resets = time.time() + entry["reset_after_seconds"]
        windows.append({
            "id": wid,
            "kind": window_kind(entry.get("limit_window_seconds")),
            "label": window_label(entry.get("limit_window_seconds")),
            "usedPct": pct(entry.get("used_percent")),
            "resetsAt": epoch(resets),
        })

    return provider(
        "codex", name, "ok",
        plan=str(body.get("plan_type") or ""),
        windows=windows,
    )


# --------------------------------------------------------------------------
# Antigravity
# --------------------------------------------------------------------------

def antigravity_token():
    """The access token `agy` keeps in the Secret Service, with its expiry.

    go-keyring stores it under service=gemini, username=antigravity, as JSON
    (optionally base64 or hex wrapped). Only `agy` refreshes it: the token
    lives an hour, so between sessions it goes stale and the snapshot layer
    takes over. Returns (token, expires_at) with ("", 0) when there is none.
    """
    try:
        result = subprocess.run(
            ["secret-tool", "lookup", "service", ANTIGRAVITY_KEYRING_SERVICE,
             "username", ANTIGRAVITY_KEYRING_USER],
            capture_output=True, text=True, timeout=5,
        )
    except (OSError, subprocess.TimeoutExpired):
        return "", 0
    raw = result.stdout.strip()[:MAX_CREDS_BYTES]
    try:
        if raw.startswith("go-keyring-base64:"):
            raw = base64.b64decode(raw.split(":", 1)[1]).decode("utf-8")
        elif raw.startswith("go-keyring-encoded:"):
            raw = bytes.fromhex(raw.split(":", 1)[1]).decode("utf-8")
        stored = json.loads(raw)
    except (ValueError, UnicodeDecodeError):
        return "", 0
    oauth = stored.get("token") if isinstance(stored, dict) else None
    if not isinstance(oauth, dict):
        return "", 0
    token = oauth.get("access_token")
    if not isinstance(token, str):
        return "", 0
    return token, epoch(oauth.get("expiry"))


def antigravity_call(token, method, payload):
    return http_json(
        f"{ANTIGRAVITY_API}/v1internal:{method}",
        headers={"Authorization": f"Bearer {token}", "User-Agent": "antigravity"},
        data=payload,
    )


def short_group(name):
    """'Gemini Models' -> 'Gemini', 'Claude and GPT models' -> 'Claude/GPT'."""
    text = re.sub(r"\s*models?\s*$", "", str(name), flags=re.IGNORECASE).strip()
    text = re.sub(r"\s+and\s+", "/", text, flags=re.IGNORECASE)
    return text or "Quota"


def short_bucket(bucket):
    """'weekly' -> 'Weekly'. The `window` field is the reliable one: the
    display name reads 'Weekly Limit Remaining', too long for a bar row."""
    window = str(bucket.get("window") or "").strip().lower()
    if window.startswith("week"):
        return "Weekly"
    if window.startswith("day") or window == "daily":
        return "Daily"
    if window.startswith("month"):
        return "Monthly"
    if "hour" in window or re.match(r"^\d+h$", window):
        digits = re.search(r"\d+", window)
        return f"{digits.group()}h" if digits else "5h"
    if window:
        return window.title()
    name = re.sub(r"\s*(limit|remaining)\s*", " ", str(bucket.get("displayName") or ""),
                  flags=re.IGNORECASE).strip()
    return name or "Usage"


def antigravity_windows(summary):
    """Antigravity splits its quota by model family, each with its own windows.

    Buckets nest under groups -- 'Gemini Models' and 'Claude and GPT models' --
    and state what is LEFT, so the used share is the complement of
    remainingFraction. Which buckets exist depends on the tier: the free one
    gets a weekly and a five-hour bucket per group.
    """
    # The Cloud Code API returns it bare; the IDE's language server wraps it.
    summary = summary.get("response") or summary
    windows = []
    for group in summary.get("groups") or []:
        if not isinstance(group, dict):
            continue
        group_name = short_group(group.get("displayName") or "")
        for bucket in group.get("buckets") or []:
            if not isinstance(bucket, dict):
                continue
            remaining = bucket.get("remainingFraction")
            if remaining is None:
                remaining = (bucket.get("remaining") or {}).get("remainingFraction")
            if not isinstance(remaining, (int, float)):
                continue
            bucket_name = short_bucket(bucket)
            windows.append({
                "id": str(bucket.get("bucketId") or f"{group_name}-{bucket_name}"),
                "kind": "weekly" if bucket_name == "Weekly" else "session" if re.match(r"^\d+h$", bucket_name) else "other",
                "label": f"{group_name} {bucket_name}".strip(),
                "usedPct": pct((1.0 - remaining) * 100.0),
                "resetsAt": epoch(bucket.get("resetTime") or bucket.get("nextRefreshTime")),
            })
    return windows


def collect_antigravity():
    name = "Antigravity"
    token, expires_at = antigravity_token()
    if not token:
        return provider("antigravity", name, "unavailable", message="run `agy` to sign in")
    if expires_at and expires_at < time.time():
        return provider("antigravity", name, "unavailable",
                        message="sign-in expired, run `agy`")

    status, body = antigravity_call(token, "retrieveUserQuotaSummary", {})
    if status in (401, 403):
        return provider("antigravity", name, "unavailable",
                        message="sign-in expired, run `agy`")
    if status != 200 or not isinstance(body, dict):
        return provider("antigravity", name, "error", message=f"HTTP {status}")
    windows = antigravity_windows(body)
    if not windows:
        return provider("antigravity", name, "error", message="no quota in response")

    # The tier is a label, so a failure here costs a word, not the quota.
    # currentTier is the Code Assist tier, 'free-tier' even on a paid Google
    # AI plan; the subscription is paidTier. 'g1-pro-tier' -> 'pro', in line
    # with how the other agents name their plans.
    plan = ""
    status, assist = antigravity_call(token, "loadCodeAssist", {"metadata": {
        "ideType": "ANTIGRAVITY", "platform": "LINUX_AMD64", "pluginType": "GEMINI",
    }})
    if status == 200 and isinstance(assist, dict):
        tier = (assist.get("paidTier") or assist.get("currentTier") or {}).get("id") or ""
        plan = re.sub(r"^g\d+-|-tier$", "", str(tier))
    return provider("antigravity", name, "ok", plan=plan, windows=windows)

# --------------------------------------------------------------------------

COLLECTORS = (collect_claude, collect_codex, collect_antigravity)


def state_dir():
    base = os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state")
    path = os.path.join(base, "bloom")
    os.makedirs(path, exist_ok=True)
    return path


def snapshot_path():
    return os.path.join(state_dir(), "agent-limits-last.json")


def load_snapshots():
    try:
        stored = read_json(snapshot_path())
    except (OSError, ValueError):
        return {}
    return stored if isinstance(stored, dict) else {}


def usable_snapshot(entry):
    """A remembered reading, minus the parts that are certainly wrong now.

    Windows that have passed their reset time have started over, so the stored
    percentage is not merely old, it is false -- those are dropped. A snapshot
    nobody has refreshed in a week is dropped whole.
    """
    if not isinstance(entry, dict):
        return None
    captured = entry.get("capturedAt")
    if not isinstance(captured, (int, float)):
        return None
    now = time.time()
    if now - captured > 7 * 24 * 3600:
        return None
    windows = [
        window for window in entry.get("windows") or []
        if isinstance(window, dict)
        and not (window.get("resetsAt") and window["resetsAt"] < now)
    ]
    if not windows:
        return None
    return {"plan": entry.get("plan") or "", "windows": windows,
            "capturedAt": int(captured)}


def collect():
    """Fetch every agent, then paper over the ones that could not answer.

    Antigravity's token only stays fresh while `agy` is in use, and Claude's
    endpoint rate limits -- without this the widget would go blank for hours. The last good reading stands in until a fresh one lands,
    flagged so the popup can say it is remembered rather than current.
    """
    snapshots = load_snapshots()
    providers = []
    for fn in COLLECTORS:
        try:
            result = fn()
        except Exception as error:  # one bad agent must not blank the widget
            name = fn.__name__.replace("collect_", "")
            result = provider(name, name.title(), "error",
                              message=type(error).__name__)

        if result["state"] == "ok" and result["windows"]:
            snapshots[result["id"]] = {
                "plan": result["plan"],
                "windows": result["windows"],
                "capturedAt": int(time.time()),
            }
        else:
            remembered = usable_snapshot(snapshots.get(result["id"]))
            if remembered:
                result["windows"] = remembered["windows"]
                result["plan"] = result["plan"] or remembered["plan"]
                result["stale"] = True
                result["capturedAt"] = remembered["capturedAt"]

        result["installed"] = installed(result["id"]) or result["state"] == "ok"
        if result["id"] == "claude" and result["installed"]:
            try:
                local = upstream_usage().claude()
                if local.get("available"):
                    result["extras"] = {"sessions": int(local.get("sessions") or 0), "tokens": int(local.get("tokens") or 0)}
            except Exception:
                pass
        providers.append(result)

    temp = snapshot_path() + ".tmp"
    try:
        with open(temp, "w") as handle:
            json.dump(snapshots, handle)
        os.replace(temp, snapshot_path())
    except OSError:
        pass

    return {"generatedAt": int(time.time()), "providers": providers}


RESETS_TTL = 300  # seconds between two questions to the Codex account


def codex_resets():
    """The usage resets available on the Codex account: (count, [expiry, ...]) or None. Cached for RESETS_TTL."""
    path = os.path.join(cache_dir(), "codex-resets.json")
    try:
        if time.time() - os.path.getmtime(path) < RESETS_TTL:
            stored = read_json(path)
            return (stored["count"], stored["expiries"]) if stored else None
    except (OSError, ValueError, KeyError, TypeError):
        pass
    balance = None
    try:
        usage = upstream_usage()
        balance = usage.codex_reset_balance(usage.codex_account_limits())
    except Exception:
        balance = None
    try:
        with open(path + ".tmp", "w") as handle:
            json.dump({"count": balance[0], "expiries": balance[1]} if balance else {}, handle)
        os.replace(path + ".tmp", path)
    except OSError:
        pass
    return balance


def add_resets(text):
    """The report with the Codex account's resets added (they are not in the cached report: they have their own pace)."""
    report = json.loads(text)
    balance = codex_resets()
    if balance is not None:
        for p in report.get("providers") or []:
            if p.get("id") == "codex":
                p.setdefault("extras", {})["resets"] = balance[0]
                p["extras"]["resetExpiries"] = ",".join(str(int(e)) for e in balance[1])
    return json.dumps(report)


def clean(value):
    return " ".join(str(value).split())


def tsv(report):
    """The report as lines of tab-separated fields (see the top of the file), for a reader with no JSON parser."""
    lines = []
    for p in report.get("providers") or []:
        lines.append("\t".join(["P", clean(p.get("id", "")), clean(p.get("name", "")), clean(p.get("state", "")),
                                "1" if p.get("installed") else "0", "1" if p.get("stale") else "0",
                                str(int(p.get("capturedAt") or 0)), clean(p.get("plan", "")), clean(p.get("message", ""))]))
        for w in p.get("windows") or []:
            lines.append("\t".join(["W", clean(p.get("id", "")), clean(w.get("kind", "other")), clean(w.get("label", "")),
                                    str(int(w.get("usedPct") or 0)), str(int(w.get("resetsAt") or 0))]))
        for key, value in (p.get("extras") or {}).items():
            lines.append("\t".join(["X", clean(p.get("id", "")), clean(key), clean(value)]))
    return "\n".join(lines) + "\n"


def emit(text):
    if "--reset-credits" in sys.argv[1:]:
        text = add_resets(text)
    sys.stdout.write(tsv(json.loads(text)) if "--tsv" in sys.argv[1:] else text)


def main():
    force = "--force" in sys.argv[1:]
    cache = os.path.join(cache_dir(), "agent-limits.json")

    if not force:
        try:
            if time.time() - os.path.getmtime(cache) < CACHE_TTL:
                with open(cache) as handle:
                    emit(handle.read())
                    return 0
        except OSError:
            pass

    # One fetch per interval even with several shells running: the loser of the
    # race waits for the winner's answer rather than issuing its own.
    lock_path = os.path.join(cache_dir(), "agent-limits.lock")
    with open(lock_path, "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            if not force and time.time() - os.path.getmtime(cache) < CACHE_TTL:
                with open(cache) as handle:
                    emit(handle.read())
                    return 0
        except OSError:
            pass

        report = json.dumps(collect())
        temp = cache + ".tmp"
        with open(temp, "w") as handle:
            handle.write(report)
        os.replace(temp, cache)

    emit(report)
    return 0


if __name__ == "__main__":
    sys.exit(main())
