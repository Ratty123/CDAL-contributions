"""Every Crimson Desert mod on Nexus Mods that the game loads (an .asi or a loader DLL), downloaded and scanned against CDAL.

Runs on a maintainer's PC with their own Nexus Mods API key (docs/maintainers/NEXUS.md). The key is read from Windows
Credential Manager (or the NEXUS_API_KEY environment variable) and is only ever sent to api.nexusmods.com.
Downloads need a Premium account: the API hands out download links to Premium members only.

The library folder it keeps:

    index.json            every mod and file seen, what each archive holds, hashes and scan results
    INDEX.md              the same as a table
    COVERAGE.md           what the mods' current files use: CDAL IDs, addresses CDAL lacks, broken patterns
    INVENTORY.md          every mod by downloads: its kind (.asi, loader DLL, table, ReShade, ...), popularity, newest
                          code file and scan result; inventory.json has the same rows for scripts
    reports/<time>.md     what one run found new or changed
    mods/<id>-<name>/<file id>-<version>/<archive>   every version, as downloaded
    mods/<id>-<name>/<file id>-<version>/files/      the archive unpacked
    scans/<build>/<mod id>-<file id>.json            the full `cdal request` result for that file

The mods are other people's work: the folder is for checking CDAL, never for sharing.
"""

from __future__ import annotations

import ctypes
import hashlib
import http.client
import json
import os
import re
import secrets
import shutil
import stat
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Callable

from . import __version__, mdsafe, pe, request, safefile, sourcedb

GAME = "crimsondesert"
API = "https://api.nexusmods.com"
NEXUS_HOSTS = ("nexusmods.com", "nexus-cdn.com")  # fetch() takes these and their subdomains only
APP_NAME = "CDAL"
CRED_TARGET = "CDAL Nexus Mods API key"
INDEX_FORMAT = 1
# Files that put code into the game. ReShade addons are DLLs under another name.
CODE_EXT = (".asi", ".dll", ".addon64", ".addon", ".ct")
TABLE_EXT = (".ct",)  # Cheat Engine tables: scanned for their aobscan patterns, never run in the game
# Data files a mod reads beside its DLL (Live Transmog's display names TSV): kept like its settings files.
DATA_EXT = (".tsv", ".csv")
KINDS = 4  # bump when CODE_EXT or DATA_EXT grows: files read with an older list are looked at again on the next sync
# Proxy DLLs that ASI loaders and ReShade install. Recorded, but not scanned as a mod's own code.
# An archive without a content list is downloaded to look inside only up to this size.
UNLISTED_LIMIT = 200 * 1024 * 1024
# Hard limits for anything downloaded and unpacked, whatever the settings say: a file on Nexus is someone
# else's upload, so a huge or "zip bomb" archive must not fill the disk or the memory of the PC running this.
DOWNLOAD_LIMIT = 1024 * 1024 * 1024        # bytes per download
EXTRACT_LIMIT = 4 * 1024 * 1024 * 1024     # unpacked bytes per archive, archives inside it included
EXTRACT_FILES = 20000                      # files per archive, archives inside it included
LOADERS = {"dinput8.dll", "winmm.dll", "version.dll", "winhttp.dll", "wininet.dll", "dsound.dll", "xinput1_3.dll",
           "xinput1_4.dll", "dxgi.dll", "d3d11.dll", "d3d12.dll", "opengl32.dll"}


def _now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _slug(text: str, limit: int = 48) -> str:
    s = re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip("-.")
    return (s[:limit].rstrip("-.") or "mod")


def _sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def _md5(path: Path) -> str:
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


# --- The API key ----------------------------------------------------------------------------------------
# Windows Credential Manager through advapi32, so nothing has to be installed. The key never goes into a file.

class _FILETIME(ctypes.Structure):
    _fields_ = [("lo", ctypes.c_uint32), ("hi", ctypes.c_uint32)]


class _CREDENTIAL(ctypes.Structure):
    _fields_ = [("Flags", ctypes.c_uint32), ("Type", ctypes.c_uint32), ("TargetName", ctypes.c_wchar_p),
                ("Comment", ctypes.c_wchar_p), ("LastWritten", _FILETIME), ("CredentialBlobSize", ctypes.c_uint32),
                ("CredentialBlob", ctypes.POINTER(ctypes.c_ubyte)), ("Persist", ctypes.c_uint32),
                ("AttributeCount", ctypes.c_uint32), ("Attributes", ctypes.c_void_p),
                ("TargetAlias", ctypes.c_wchar_p), ("UserName", ctypes.c_wchar_p)]


_CRED_TYPE_GENERIC = 1
_CRED_PERSIST_LOCAL_MACHINE = 2


def _advapi():
    if sys.platform != "win32":
        return None
    return ctypes.WinDLL("advapi32", use_last_error=True)


def read_key() -> tuple[str | None, str]:
    """(key, where it came from). Credential Manager first, then NEXUS_API_KEY."""
    adv = _advapi()
    if adv:
        p = ctypes.POINTER(_CREDENTIAL)()
        if adv.CredReadW(CRED_TARGET, _CRED_TYPE_GENERIC, 0, ctypes.byref(p)):
            try:
                c = p.contents
                key = bytes(c.CredentialBlob[: c.CredentialBlobSize]).decode("utf-16-le")
            finally:
                adv.CredFree(p)
            if key:
                return key, "Windows Credential Manager"
    key = os.environ.get("NEXUS_API_KEY", "").strip()
    return (key, "the NEXUS_API_KEY environment variable") if key else (None, "")


def save_key(key: str) -> None:
    adv = _advapi()
    if not adv:
        raise OSError("storing the key needs Windows; elsewhere set NEXUS_API_KEY instead")
    blob = key.encode("utf-16-le")
    buf = (ctypes.c_ubyte * len(blob)).from_buffer_copy(blob)
    c = _CREDENTIAL(Type=_CRED_TYPE_GENERIC, TargetName=CRED_TARGET, CredentialBlobSize=len(blob),
                    CredentialBlob=ctypes.cast(buf, ctypes.POINTER(ctypes.c_ubyte)),
                    Persist=_CRED_PERSIST_LOCAL_MACHINE, UserName="nexusmods")
    if not adv.CredWriteW(ctypes.byref(c), 0):
        raise OSError(f"CredWriteW failed (error {ctypes.get_last_error()})")


def delete_key() -> bool:
    adv = _advapi()
    return bool(adv and adv.CredDeleteW(CRED_TARGET, _CRED_TYPE_GENERIC, 0))


# --- The API client -------------------------------------------------------------------------------------

class LibraryBusy(Exception):
    """Another sync holds the library and didn't end in time."""


def _lock_path(root: Path, kind: str = "nexus-library") -> Path:
    """The lock file for a library: on this PC's own disk (a lock file in OneDrive would be uploaded and held
    by OneDrive), named after the library's full path."""
    base = Path(os.environ.get("LOCALAPPDATA") or os.environ.get("XDG_RUNTIME_DIR") or Path.home() / ".cache")
    key = hashlib.sha256(str(Path(root).resolve()).casefold().encode("utf-8")).hexdigest()[:16]
    return base / "CDAL" / "locks" / f"{kind}-{key}.lock"


def _try_lock(f) -> bool:
    try:
        if sys.platform == "win32":
            import msvcrt
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        return True
    except OSError:
        return False


def _unlock(f) -> None:
    try:
        if sys.platform == "win32":
            import msvcrt
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)
        else:
            import fcntl
            fcntl.flock(f.fileno(), fcntl.LOCK_UN)
    except OSError:
        pass


class library_lock:
    """Holds a library for one sync. A second sync of the same library on this PC waits up to `wait_s`
    seconds (saying so once), then raises LibraryBusy. Windows releases the lock when a process ends, also
    when it is killed, so a crashed run never leaves the library locked."""

    def __init__(self, root: Path, wait_s: float = 3600, sleep: Callable[[float], None] = time.sleep,
                 clock: Callable[[], float] = time.monotonic, kind: str = "nexus-library"):
        self.path = _lock_path(root, kind)
        self.root = root
        self.wait_s, self.sleep, self.clock = wait_s, sleep, clock
        self.f = None

    def __enter__(self) -> "library_lock":
        self.path.parent.mkdir(parents=True, exist_ok=True)
        f = open(self.path, "a+b")
        if f.seek(0, 2) == 0:
            f.write(b"\0")
            f.flush()
        deadline = self.clock() + self.wait_s
        told = False
        while not _try_lock(f):
            if self.clock() >= deadline:
                f.close()
                raise LibraryBusy(f"another nexus sync is still using {self.root} after {self.wait_s / 60:.0f} "
                                  f"minutes (the mod watch, or a Scan from the Command Center); try again when it "
                                  f"ends")
            if not told:
                _log(f"Another nexus sync is using {self.root}; waiting for it to end...")
                told = True
            self.sleep(10)
        self.f = f
        return self

    def __exit__(self, *exc) -> None:
        if self.f:
            _unlock(self.f)
            self.f.close()
            self.f = None


class NexusError(Exception):
    pass


class RateLimited(NexusError):
    """Stopped to stay inside the account's request allowance; the next run carries on."""


@dataclass
class Response:
    status: int
    headers: dict[str, str]
    body: bytes


def _read_limited(r, limit: int) -> bytes:
    length = r.headers.get("Content-Length") if r.headers else None
    if length and length.isdigit() and int(length) > limit:
        raise NexusError(f"refusing a download of {int(length):,} bytes: the limit is {limit:,}")
    body = r.read(limit + 1) or b""
    if len(body) > limit:
        raise NexusError(f"refusing a download larger than {limit:,} bytes")
    return body


def _urlopen(req: urllib.request.Request, timeout: float = 60, limit: int = DOWNLOAD_LIMIT) -> Response:
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return Response(r.status, {k.lower(): v for k, v in r.headers.items()}, _read_limited(r, limit))
    except urllib.error.HTTPError as e:
        return Response(e.code, {k.lower(): v for k, v in (e.headers or {}).items()},
                        _read_limited(e, 1024 * 1024) if e.fp else b"")


class Client:
    """Nexus Mods API v1, polite: one request per `interval` seconds at most, and it stops (RateLimited)
    while `reserve_hourly` / `reserve_daily` requests are still left so the account's mod manager keeps working.
    `send` is swappable for tests."""

    def __init__(self, key: str, send: Callable[[urllib.request.Request], Response] = _urlopen,
                 interval: float = 1.0, reserve_hourly: int = 50, reserve_daily: int = 2000,
                 sleep: Callable[[float], None] = time.sleep):
        self.key, self.send, self.interval, self.sleep = key, send, interval, sleep
        self.reserve_hourly, self.reserve_daily = reserve_hourly, reserve_daily
        self.requests = 0
        self.hourly_left: int | None = None
        self.hourly_reset: str | None = None
        self.max_wait = 3700.0
        self.daily_left: int | None = None
        self._last = 0.0
        self.agent = f"{APP_NAME}/{__version__} (cdal_tools nexus; Python {sys.version.split()[0]}; {sys.platform})"

    def _headers(self, api: bool) -> dict[str, str]:
        h = {"User-Agent": self.agent, "Application-Name": APP_NAME, "Application-Version": __version__}
        if api:  # the key goes to api.nexusmods.com and nowhere else
            h["apikey"] = self.key
            h["Accept"] = "application/json"
        return h

    @staticmethod
    def _until(stamp: str | None) -> float | None:
        """Seconds until an X-RL-*-Reset time such as 2026-10-27T16:00:00+00:00."""
        if not stamp:
            return None
        try:
            t = datetime.fromisoformat(stamp.strip().replace("Z", "+00:00"))
        except ValueError:
            return None
        if t.tzinfo is None:
            t = t.replace(tzinfo=timezone.utc)
        return max(0.0, (t - datetime.now(timezone.utc)).total_seconds())

    def _wait(self) -> None:
        gap = self.interval - (time.monotonic() - self._last)
        if gap > 0:
            self.sleep(gap)
        self._last = time.monotonic()

    def get(self, path: str, params: dict | None = None, missing_ok: bool = False):
        """GET an API path such as /v1/users/validate.json. None for a 404 when missing_ok."""
        if self.daily_left is not None and self.daily_left <= self.reserve_daily:
            raise RateLimited(f"stopped with {self.daily_left} requests left today")
        if self.hourly_left is not None and self.hourly_left <= self.reserve_hourly:
            # The hour's allowance is nearly used: wait for it to refill instead of ending the run.
            wait = self._until(self.hourly_reset)
            if wait is None or wait > self.max_wait:
                raise RateLimited(f"stopped with {self.hourly_left} requests left this hour")
            print(f"  {self.hourly_left} requests left this hour; waiting {wait / 60:.0f} min for the next hour",
                  flush=True)
            self.sleep(wait + 5)
            self.hourly_left = None
        url = API + path + ("?" + urllib.parse.urlencode(params) if params else "")
        for attempt in range(4):
            self._wait()
            try:
                r = self.send(urllib.request.Request(url, headers=self._headers(True)))
            except (urllib.error.URLError, TimeoutError, ConnectionError, http.client.HTTPException) as e:
                if attempt == 3:
                    raise NexusError(f"{path}: {e}") from e
                self.sleep(2 ** (attempt + 1))
                continue
            self.requests += 1
            if "x-rl-hourly-reset" in r.headers:
                self.hourly_reset = r.headers["x-rl-hourly-reset"]
            if "x-rl-hourly-remaining" in r.headers:
                self.hourly_left = int(r.headers["x-rl-hourly-remaining"])
            if "x-rl-daily-remaining" in r.headers:
                self.daily_left = int(r.headers["x-rl-daily-remaining"])
            if r.status == 200:
                return json.loads(r.body)
            if r.status == 404 and missing_ok:
                return None
            if r.status == 429:
                raise RateLimited("Nexus says the request allowance is used up; run again later")
            if r.status in (401, 403):
                msg = _message(r.body)
                raise NexusError(f"{path}: {r.status} {msg}")
            if r.status >= 500 and attempt < 3:
                self.sleep(2 ** (attempt + 1))
                continue
            raise NexusError(f"{path}: HTTP {r.status} {_message(r.body)}")
        raise NexusError(f"{path}: no answer")

    def graphql(self, query: str, variables: dict | None = None) -> dict:
        """The v2 GraphQL API. It needs no key, so none is sent, and it doesn't count against the allowance."""
        body = json.dumps({"query": query, "variables": variables or {}}).encode()
        for attempt in range(4):
            self._wait()
            try:
                r = self.send(urllib.request.Request(API + "/v2/graphql", data=body, method="POST",
                                                     headers={**self._headers(False),
                                                              "Content-Type": "application/json"}))
            except (urllib.error.URLError, TimeoutError, ConnectionError, http.client.HTTPException) as e:
                if attempt == 3:
                    raise NexusError(f"graphql: {e}") from e
                self.sleep(2 ** (attempt + 1))
                continue
            if r.status >= 500 or r.status == 429:
                if attempt == 3:
                    raise NexusError(f"graphql: HTTP {r.status}")
                self.sleep(2 ** (attempt + 2))
                continue
            d = json.loads(r.body or b"{}")
            if r.status != 200 or d.get("errors"):
                raise NexusError(f"graphql: HTTP {r.status} {str(d.get('errors'))[:300]}")
            return d["data"]
        raise NexusError("graphql: no answer")

    def fetch(self, url: str) -> bytes:
        """A file outside the API (a download or an archive's content list): no key, no allowance used."""
        url = quote_url(url)
        parts = urllib.parse.urlsplit(url)
        host = (parts.hostname or "").lower()
        if parts.scheme != "https" or not any(host == d or host.endswith("." + d) for d in NEXUS_HOSTS):
            raise NexusError(f"refusing to fetch from {host or url}: not a Nexus Mods host over https")
        for attempt in range(3):
            try:
                r = self.send(urllib.request.Request(url, headers=self._headers(False)))
            except (urllib.error.URLError, TimeoutError, ConnectionError, http.client.HTTPException) as e:
                if attempt == 2:
                    raise NexusError(f"{host}: {e}") from e
                self.sleep(2 ** (attempt + 1))
                continue
            if r.status == 200:
                return r.body
            if r.status >= 500 and attempt < 2:
                self.sleep(2 ** (attempt + 1))
                continue
            raise NexusError(f"{host}: HTTP {r.status}")
        raise NexusError(f"{host}: no answer")


def quote_url(url: str) -> str:
    """Nexus hands out links with raw spaces in the file name (content previews); percent-encode the path."""
    parts = urllib.parse.urlsplit(url)
    return urllib.parse.urlunsplit(parts._replace(path=urllib.parse.quote(parts.path, safe="/%:@!$&'()*+,;=-._~")))


def _message(body: bytes) -> str:
    try:
        return str(json.loads(body).get("message", ""))[:200]
    except (ValueError, AttributeError):
        return ""


def validate(client: Client) -> dict:
    """The account behind the key: name and whether it is Premium. The key itself is never printed."""
    u = client.get("/v1/users/validate.json")
    return {"name": u.get("name", "?"), "premium": bool(u.get("is_premium")), "supporter": bool(u.get("is_supporter"))}


# --- What an archive holds ------------------------------------------------------------------------------

def preview_names(tree: dict) -> list[str]:
    """File paths in a Nexus content preview (both v1 mod-file-manifests `files` lists and legacy `children` trees)."""
    if not isinstance(tree, dict):
        return []
    files = tree.get("files")
    if isinstance(files, list):
        out = []
        for entry in files:
            if not isinstance(entry, dict):
                continue
            path = entry.get("file_path") or entry.get("path") or ""
            if isinstance(path, str) and path and not path.endswith(("/", "\\")):
                out.append(path)
        return out
    out = []

    def walk(node: dict, prefix: str) -> None:
        for c in node.get("children") or []:
            name = c.get("name", "")
            path = c.get("path") or (prefix + name)
            if c.get("type") == "directory" or c.get("children"):
                walk(c, path.rstrip("/\\") + "/")
            else:
                out.append(path)

    walk(tree, "")
    return out


def code_names(names: list[str]) -> list[str]:
    return [n for n in names if n.lower().endswith(CODE_EXT)]


def game_loads(names: list[str]) -> bool:
    """Whether the game loads any of these files: an .asi (through the ASI loader) or a DLL named like one it
    looks for. A Cheat Engine table counts too, for its patterns. Anything else with code is a desktop tool,
    a ReShade add-on (its dxgi.dll is ReShade itself) or a replacement game DLL, which the library doesn't keep."""
    low = [Path(n).name.lower() for n in names]
    if any(n.endswith((".asi",) + TABLE_EXT) for n in low):
        return True
    return any(n in LOADERS for n in low) and not any(n.endswith((".addon", ".addon64")) for n in low)


# Programs that ship as a loader DLL but are no mod of their own: a ReShade preset carries ReShade, a frame
# generation pack OptiScaler. Found by the product name in the DLL's version resource.
INJECTORS = {"ReShade": "crosire's ReShade".encode("utf-16-le"), "OptiScaler": "OptiScaler".encode("utf-16-le")}


def injector(path: Path) -> str | None:
    """The program's name ("ReShade", "OptiScaler") when this DLL is one of them, else None."""
    try:
        data = path.read_bytes()
    except OSError:
        return None
    return next((name for name, mark in INJECTORS.items() if mark in data), None)


# ASI loaders that mods bundle under a loader DLL name (dinput8.dll, winmm.dll, version.dll): someone else's
# code, never scanned. Found by the product name in the DLL's version resource.
PROXY_LOADERS = ("Ultimate ASI Loader".encode("utf-16-le"), b"Ultimate ASI Loader")


def own_loader_code(root: Path, c: dict) -> bool:
    """Whether a loader-named DLL is the mod's own code (Hold-to-Sprint's dinput8.dll, a localisation's
    version.dll) rather than an ASI loader, ReShade or OptiScaler. Remembered in the entry as "own"."""
    if not c.get("loader"):
        return True
    if "own" not in c:
        path = _long(Path(root)) / c["path"]
        try:
            data = path.read_bytes()
        except OSError:
            return False  # not on disk (yet): decided when it is
        c["own"] = not any(mark in data for mark in PROXY_LOADERS) and \
            not any(mark in data for mark in INJECTORS.values())
    return bool(c["own"])


def files_load(root: Path, code: list[dict]) -> bool:
    """game_loads() on a downloaded file's code, leaving out loader DLLs that are ReShade or OptiScaler."""
    return game_loads([c["path"] for c in code if not (c.get("loader") and injector(root / c["path"]))])


# --- The library ----------------------------------------------------------------------------------------

def keep_out_of_git(root: Path) -> str | None:
    """A library inside a git checkout is excluded in that clone's own .git/info/exclude, which is never
    pushed, so the mods can't be committed by accident. Returns the exclude file it wrote to, if any."""
    git = shutil.which("git")
    if not git:
        return None

    def run(*a: str) -> subprocess.CompletedProcess:
        return subprocess.run([git, *a], cwd=root, capture_output=True, text=True)

    top = run("rev-parse", "--show-toplevel")
    if top.returncode != 0:
        return None  # not inside a checkout
    if run("check-ignore", "-q", ".").returncode == 0:
        return None  # already ignored
    common = run("rev-parse", "--git-common-dir").stdout.strip()
    exclude = (root / common).resolve() / "info" / "exclude"
    rel = root.resolve().relative_to(Path(top.stdout.strip()).resolve()).as_posix()
    exclude.parent.mkdir(parents=True, exist_ok=True)
    with open(exclude, "a", encoding="utf-8") as f:
        f.write(f"\n# Nexus mod library (cdal nexus): other people's files, never commit\n/{rel}/\n")
    return str(exclude)


def _pending_index(root: Path, p: Path, data: dict, any_age: bool = False) -> dict | None:
    """The index a run couldn't put in place because another program held index.json (`Library.save`), when it
    is newer than index.json (or index.json is unreadable: `any_age`) and whole. Older versions named it
    `index.tmp`."""
    for tmp in (root / "index.json.tmp", root / "index.tmp"):
        try:
            if not tmp.is_file() or (not any_age and p.exists() and tmp.stat().st_mtime <= p.stat().st_mtime):
                continue
            pending = json.loads(tmp.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue  # cut off half way: the run stopped while it was written
        if isinstance(pending, dict) and pending.get("cdal_nexus") == INDEX_FORMAT and \
                isinstance(pending.get("mods"), dict) and len(pending["mods"]) >= len(data.get("mods") or {}):
            _log(f"  {tmp.name} is newer than index.json (a run couldn't replace index.json): using it")
            return pending
    return None


@dataclass
class Library:
    root: Path
    data: dict = field(default_factory=dict)
    # Authors excluded from CDAL by request (compat.excluded_authors, db/compat-opt-out.json "scrub"): set by the
    # caller from the repository, never saved in index.json. Their files are never downloaded and prune() deletes
    # what is there, with their lab runs and full records.
    excluded: list = field(default_factory=list, repr=False)
    _behind: bool = field(default=False, repr=False)  # the last save couldn't replace index.json
    _saved: float = field(default_factory=time.monotonic, repr=False)

    @classmethod
    def open(cls, root: Path) -> "Library":
        root.mkdir(parents=True, exist_ok=True)
        p = root / "index.json"
        try:
            data = json.loads(p.read_text(encoding="utf-8")) if p.exists() else {}
            broken = None
        except ValueError as e:  # cut off while written in place (`safefile`): the .tmp file holds it whole
            data, broken = {}, e
        pending = _pending_index(root, p, data, any_age=broken is not None)
        if pending is not None:
            data = pending
        elif broken is not None:
            raise ValueError(f"{p}: {broken}")
        if data and data.get("cdal_nexus") != INDEX_FORMAT:
            raise ValueError(f"{p}: not a library index this tool knows (cdal_nexus {INDEX_FORMAT})")
        data.setdefault("cdal_nexus", INDEX_FORMAT)
        data.setdefault("game", GAME)
        data.setdefault("mods", {})
        lib = cls(root, data)
        for m in data["mods"].values():
            for e in m.get("files", {}).values():
                if "listed" not in e and isinstance(e.get("contents"), list):  # once held every file's name
                    e["listed"] = len(e["contents"])
                    e["contents"] = code_names(e["contents"])
                opened = "layout" in e  # downloaded and looked inside: its status is known for sure
                # an empty content list was once taken for "no code"
                if not opened and not e.get("listed") and e.get("status") == "no_code" and not e.get("code"):
                    e["status"] = "wanted" if (e.get("size") or 0) <= UNLISTED_LIMIT else "unlisted"
                # ... and that rule once sent files already opened and found empty back to "wanted"
                if opened and e.get("status") == "wanted" and e.get("code") == [] and \
                        not code_names(e.get("contents") or []):
                    e["status"] = "no_code"
                # CODE_EXT grew (Cheat Engine tables) or DATA_EXT did: read the file's content list again; a
                # bare table uploaded as it is was taken for an installer
                if e.get("kinds", 1) < KINDS:
                    e["kinds"] = KINDS
                    if e.get("file_name", "").lower().endswith(TABLE_EXT) and e.get("status") != "downloaded":
                        e["status"] = "wanted"
                    elif e.get("listed"):
                        e["recheck"] = True
                        m.pop("checked", None)
                    elif e.get("status") == "downloaded" and (e.get("layout") or 0) < 4 and \
                            (e.get("dropped") or {}).get("files"):
                        # No content list says what was dropped when it was unpacked: fetched again in case
                        # a data file was among it
                        e["refetch"] = True
                # A desktop program (an .exe in an archive, no mod code) was once filed as data only: the short
                # content lists of current files are read again once, so mod managers show as desktop tools.
                if e.get("status") == "no_code" and "programs" not in e and 1 <= (e.get("listed") or 0) <= 3 \
                        and e.get("category", "").upper() not in OLD_CATEGORIES:
                    e["recheck"] = True
                    m.pop("checked", None)
        keep_out_of_git(root)
        readme = root / "README.txt"
        if not readme.exists():
            readme.write_text(
                "Crimson Desert mods from Nexus Mods, kept by `cdal nexus` (CDAL docs/maintainers/NEXUS.md) to check CDAL\n"
                "against every mod that loads code into the game.\n\n"
                "These files are other people's work. They are here for testing only: never share, upload or\n"
                "commit them. CDAL takes only byte patterns from them, credited to their authors.\n",
                encoding="utf-8")
        return lib

    def save(self, must: bool = False) -> bool:
        """Writes index.json. OneDrive, Windows Defender or the search indexer can hold it for a moment; the
        write is tried again for about 15 seconds (`safefile`). When it is still held, the new index stays in
        `index.json.tmp` (read back by the next `open`), a warning is printed and the run goes on: the next save
        tries again, without the waits until one gets through. With `must` (the last save of a run) it waits
        the full time and raises `safefile.FileHeld` when the file stays held. Returns whether it was saved."""
        p = self.root / "index.json"
        text = json.dumps(self.data, indent=1, sort_keys=True) + "\n"
        try:
            safefile.write_text(p, text, delays=safefile.RETRY_DELAYS if must or not self._behind else ())
        except safefile.FileHeld as e:
            if must:
                raise
            if not self._behind:
                _log(f"  warning: {e}. Going on; the next save tries again.")
            self._behind = True
            return False
        if self._behind:
            _log("  index.json saved again.")
        self._behind = False
        self._saved = time.monotonic()
        return True

    def checkpoint(self, every: float = 20.0) -> bool:
        """Saves when the last save is more than `every` seconds old. For loops that change the index after
        every file: a large index.json written every few seconds keeps OneDrive uploading (and holding) it."""
        if time.monotonic() - self._saved < every:
            return False
        return self.save()

    @property
    def mods(self) -> dict:
        return self.data["mods"]

    def mod(self, mod_id: int) -> dict:
        return self.mods.setdefault(str(mod_id), {"id": mod_id, "files": {}})


@dataclass
class Run:
    """What one sync did, for the report."""
    started: str = field(default_factory=_now)
    new_mods: list[str] = field(default_factory=list)
    new_files: list[str] = field(default_factory=list)
    downloaded: list[str] = field(default_factory=list)
    scan_changes: list[str] = field(default_factory=list)
    problems: list[str] = field(default_factory=list)
    checked: int = 0
    skipped_big: int = 0
    stopped: str = ""


def _log(msg: str) -> None:
    print(msg, flush=True)


def main_file_uploaded(files: dict) -> str:
    """Newest upload in Nexus's current Main files, independent of archive contents or scans."""
    dates = []
    for entry in files.get("files", []):
        if entry.get("category_name") != "MAIN":
            continue
        stamp = entry.get("uploaded_timestamp")
        if not isinstance(stamp, (int, float)) or isinstance(stamp, bool) or stamp <= 0:
            continue
        try:
            dates.append(datetime.fromtimestamp(stamp, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"))
        except (ValueError, OverflowError, OSError):
            continue
    return max(dates, default="")


def check_mod(client: Client, lib: Library, mod_id: int, run: Run) -> None:
    """Reads a mod's file list; for each file not seen before, reads what its archive holds."""
    files = client.get(f"/v1/games/{GAME}/mods/{mod_id}/files.json", missing_ok=True)
    run.checked += 1
    m = lib.mod(mod_id)
    m["checked"] = _now()
    m["main_file_uploaded"] = main_file_uploaded(files or {})
    if files is None:
        m["state"] = "gone"  # hidden, removed or under moderation; what was downloaded stays
        m.update(m.pop("pending", None) or {})
        return
    m["state"] = "ok"
    for f in files.get("files", []):
        fid = str(f.get("file_id"))
        entry = m["files"].get(fid)
        if entry is None:
            entry = m["files"][fid] = {
                "file_id": f.get("file_id"), "name": f.get("name", ""), "file_name": f.get("file_name", ""),
                "version": f.get("version") or f.get("mod_version") or "", "size": f.get("size_in_bytes"),
                "uploaded": datetime.fromtimestamp(f.get("uploaded_timestamp") or 0, timezone.utc)
                .strftime("%Y-%m-%dT%H:%M:%SZ"),
                "status": "new",
            }
        entry["category"] = f.get("category_name") or ""
        entry.setdefault("kinds", KINDS)
        recheck = entry.pop("recheck", False)
        if entry.get("contents") is None or recheck:
            link = f.get("content_preview_link")
            if link:
                try:
                    names = preview_names(json.loads(client.fetch(link)))
                    # Only the code files are kept: a texture mod lists thousands of names.
                    entry["listed"] = len(names)
                    entry["contents"] = code_names(names)
                    if not entry["contents"]:  # a desktop program (a mod manager, an editor) and no mod code
                        entry["programs"] = [n for n in names if n.lower().endswith(".exe")][:5]
                    have ={Path(c["path"]).name.lower() for c in entry.get("code") or []}
                    # Fetched again: a table the earlier rules left out, or data files dropped when it was
                    # unpacked. A file already downloaded stays "downloaded" (and on its page) until then.
                    if recheck and entry["status"] in ("no_code", "downloaded") and any(
                            n.lower().endswith(TABLE_EXT) and Path(n).name.lower() not in have
                            for n in entry["contents"]) or \
                            recheck and entry["status"] == "downloaded" and (entry.get("layout") or 0) < 4 and any(
                            n.lower().endswith(DATA_EXT) for n in names):
                        if entry["status"] == "downloaded":
                            entry["refetch"] = True
                        else:
                            entry["status"] = "wanted"
                except (NexusError, ValueError) as e:
                    entry["contents_error"] = str(e)
            # No list: decided after download.
        listed = bool(entry.get("listed"))  # an empty listing means Nexus has none, not an empty archive
        if listed and entry["status"] == "new":
            if not entry["contents"]:
                entry["status"] = "no_code"
            else:
                entry["status"] = "wanted" if game_loads(entry["contents"]) else "not_game"
        elif not listed and entry["status"] == "new":
            # No content list: downloaded to look inside, unless it is too big to be a code mod.
            entry["status"] = "wanted" if (entry.get("size") or 0) <= UNLISTED_LIMIT else "unlisted"
    pending = m.pop("pending", None)
    if pending:  # the listing's name, author and date, taken once the files are read
        m.update(pending)
    wanted = any(e["status"] == "wanted" for e in m["files"].values())
    if wanted and not m.get("announced"):
        m["announced"] = True
        run.new_mods.append(f"{m.get('name', mod_id)} by {m.get('author', '?')} ({mod_id})")
    for fid, e in m["files"].items():
        if e["status"] == "wanted" and not e.get("announced"):
            e["announced"] = True
            run.new_files.append(f"{m.get('name', mod_id)}: {e['name']} {e['version']} ({e['category']})")


MODS_QUERY = """query($filter: ModsFilter, $offset: Int, $count: Int) {
  mods(filter: $filter, sort: [{createdAt: {direction: ASC}}], offset: $offset, count: $count) {
    totalCount nodes { modId name version author uploader { name } updatedAt category downloads endorsements } } }"""


def list_mods(client: Client, page: int = 100, complete: list | None = None) -> list[dict]:
    """Every published mod of the game, from the v2 GraphQL API (no key, no allowance used): about 20 requests.
    Nexus leaves hidden, removed and moderated mods out of this list. `complete`, when given, gets True appended
    when the list reached Nexus's own total, so a short answer is never read as mods having gone."""
    flt = {"gameDomainName": [{"value": GAME, "op": "EQUALS"}]}
    out: list[dict] = []
    total = None
    while total is None or len(out) < total:
        d = client.graphql(MODS_QUERY, {"filter": flt, "offset": len(out), "count": page})["mods"]
        total = d["totalCount"]
        if not d["nodes"]:
            break
        out += d["nodes"]
    if complete is not None and total is not None and len({n["modId"] for n in out}) >= total:
        complete.append(True)
    return out


GAME_QUERY = """query($domain: String!) { game(domainName: $domain) { id } }"""
STATUS_QUERY = """query($ids: [CompositeDomainWithIdInput!]!) { legacyMods(ids: $ids) { nodes { modId status } } }"""
PUBLISHED = "published"
NOT_FOUND = "not_found"  # Nexus has no mod with that number any more (deleted)


def mod_statuses(client: Client, mod_ids: list[int], page: int = 50) -> dict[int, str]:
    """Nexus's status of each mod ("published", "hidden", "removed", "under_moderation", ...), from the v2 GraphQL
    API. Unlike list_mods it answers for mods that aren't published; a mod it doesn't return is NOT_FOUND."""
    if not mod_ids:
        return {}
    game = int(client.graphql(GAME_QUERY, {"domain": GAME})["game"]["id"])
    out: dict[int, str] = {}
    for i in range(0, len(mod_ids), page):
        chunk = mod_ids[i:i + page]
        nodes = client.graphql(STATUS_QUERY, {"ids": [{"gameId": game, "modId": m} for m in chunk]})
        for n in nodes["legacyMods"]["nodes"] or []:
            if isinstance(n.get("status"), str) and n["status"]:
                out[int(n["modId"])] = n["status"].strip().lower()
        for m in chunk:
            out.setdefault(m, NOT_FOUND)
    return out


def _record_unlisted(client: Client, lib: Library, run: Run, listed_ids: set[int]) -> None:
    """Marks each library mod Nexus no longer lists with its Nexus status (nexus_status), and each listed one
    "published". The export copies a status other than "published" into db/compat, and the status page leaves
    those mods out (docs/maintainers/STATUS_SITE.md#mods-nexus-no-longer-shows). Their scans and lab runs stay."""
    for mid in listed_ids:
        if (m := lib.mods.get(str(mid))) is not None:
            m["nexus_status"] = PUBLISHED
    unlisted = sorted(int(k) for k in lib.mods if int(k) not in listed_ids)
    if not unlisted:
        return
    try:
        statuses = mod_statuses(client, unlisted)
    except (NexusError, KeyError, TypeError, ValueError) as e:  # unknown: keep what the library had
        run.problems.append(f"Nexus status of {len(unlisted)} unlisted mods: {type(e).__name__}: {e}"[:300])
        return
    for mid, status in statuses.items():
        m = lib.mods[str(mid)]
        if status != PUBLISHED and m.get("nexus_status") != status:
            run.scan_changes.append(f"{m.get('name') or mid}: {status} on Nexus, left off the status page")
        m["nexus_status"] = status


def _mod_ids_to_check(client: Client, lib: Library, run: Run, full: bool, only: list[int] | None = None) -> list[int]:
    """Lists every mod, keeps its name, author and date, and returns the ones that are new or changed
    since the last run (all of them with `full`), plus the ones a run failed on."""
    complete: list = []
    listed = list_mods(client, complete=complete)
    _log(f"Nexus lists {len(listed)} Crimson Desert mods.")
    ids = []
    for node in listed:
        mid = int(node["modId"])
        m = lib.mods.get(str(mid))
        if only is not None:
            check = mid in only
        else:
            check = (full or m is None or m.get("updated") != node.get("updatedAt") or bool(m.get("retry"))
                     or "pending" in m or not m.get("checked"))
        if not check and m is None:
            continue
        m = lib.mod(mid)
        meta = {"name": node.get("name") or f"mod {mid}",
                "author": node.get("author") or (node.get("uploader") or {}).get("name") or "",
                "uploader": (node.get("uploader") or {}).get("name") or "",
                "version": node.get("version") or "", "category": node.get("category") or "",
                "updated": node.get("updatedAt") or "",
                "downloads": int(node.get("downloads") or 0), "endorsements": int(node.get("endorsements") or 0),
                "url": f"https://www.nexusmods.com/{GAME}/mods/{mid}"}
        if check:
            ids.append(mid)
            m["pending"] = meta  # the date is taken once the files are read, so a stopped run retries
        elif m.get("checked"):
            m.update(meta)
        else:
            m["pending"] = meta  # listed, files not read yet: the date waits for that
    if complete:
        _record_unlisted(client, lib, run, {int(n["modId"]) for n in listed})
    missing = sorted(set(only or []) - set(ids))
    if missing:
        run.problems.append("not listed on Nexus: " + ", ".join(map(str, missing)))
    # The most-downloaded mods first, so a short or stopped run has read the ones most players use.
    popularity = {int(n["modId"]): int(n.get("downloads") or 0) for n in listed}
    return sorted(ids, key=lambda i: (-popularity.get(i, 0), i))


def _file_folder(lib: Library, mod_id: int | str, fid: str) -> Path:
    m, e = lib.mods[str(mod_id)], lib.mods[str(mod_id)]["files"][fid]
    return lib.root / "mods" / f"{mod_id}-{_slug(m.get('name', ''))}" / f"{fid}-{_slug(e['version'] or 'v', 24)}"


def download_file(client: Client, lib: Library, mod_id: int, fid: str, run: Run, keep_archives: bool = False) -> None:
    m = lib.mods[str(mod_id)]
    e = m["files"][fid]
    folder = _file_folder(lib, mod_id, fid)
    try:
        links = client.get(f"/v1/games/{GAME}/mods/{mod_id}/files/{fid}/download_link.json")
    except NexusError as ex:
        if ": 403 " in str(ex):  # quarantined or removed by Nexus: asking again won't help
            e["status"] = "unavailable"
            e["error"] = str(ex).split(": 403 ", 1)[1][:200]
            run.problems.append(f"{m.get('name', mod_id)}: {e['name']} {e['version']} (file {fid}): {e['error']}")
            return
        raise
    if not links:
        raise NexusError("no download link")
    if (e.get("size") or 0) > DOWNLOAD_LIMIT:
        e["status"] = "unavailable"
        e["error"] = f"larger than the {DOWNLOAD_LIMIT >> 20} MiB download limit"
        run.problems.append(f"{m.get('name', mod_id)}: {e['name']} {e['version']} (file {fid}): {e['error']}")
        return
    url = links[0]["URI"]
    data = client.fetch(url)
    if e.get("size") and len(data) < e["size"]:
        # Some files on Nexus lost whole 5 MiB blocks; every mirror serves the same short file.
        e["status"] = "unavailable"
        e["error"] = f"incomplete on Nexus: the server has {len(data):,} of {e['size']:,} bytes"
        run.problems.append(f"{m.get('name', mod_id)}: {e['name']} {e['version']} (file {fid}): {e['error']}")
        return
    folder.mkdir(parents=True, exist_ok=True)
    name = _slug(e["file_name"] or urllib.parse.unquote(urllib.parse.urlsplit(url).path.rsplit("/", 1)[-1]), 120)
    archive = folder / name
    archive.write_bytes(data)
    e["archive"] = archive.relative_to(lib.root).as_posix()
    e["md5"] = _md5(archive)
    e["sha256"] = _sha256(archive)
    e["downloaded"] = _now()
    process_archive(lib, mod_id, fid, keep_archives)
    run.downloaded.append(f"{m.get('name', mod_id)}: {e['name']} {e['version']}")


# Files kept from an archive besides code: a mod's own settings, notes and data files, so it can run in the lab.
KEEP_TEXT = (".ini", ".json", ".toml", ".cfg", ".txt", ".md", ".xml", ".yaml", ".yml", ".lua") + DATA_EXT
KEEP_TEXT_LIMIT = 2 * 1024 * 1024
ARCHIVE_EXT = (".zip", ".7z", ".rar")
# Libraries mods bundle from others (upscalers, runtimes). Hashed and listed, not kept or scanned.
REDIST = re.compile(r"^(nvngx_|sl\.|libxess|amd_fidelityfx|ffx_|d3dcompiler_|dxcompiler|dxil|msvcp|vcruntime|concrt|"
                    r"dstorage|nvapi|ucrtbase|api-ms-win-).*\.dll$", re.IGNORECASE)
# Big DLLs mods ship under a proxy name (OptiScaler as version.dll or dxgi.dll): someone else's code.
BUNDLED_MARKERS = (b"OptiScaler",)
LAYOUT = 4  # bump when process_archive keeps or names files differently: local archives are processed again


def _bundled(p: Path, low: str, size: int) -> bool:
    if low not in LOADERS or size < 8 * 1024 * 1024:
        return False
    data = p.read_bytes()
    return any(mk in data for mk in BUNDLED_MARKERS)


def process_archive(lib: Library, mod_id: int | str, fid: str, keep_archives: bool = False) -> None:
    """Unpacks a downloaded archive (and archives inside it, one level), keeps the code and the mod's own small
    text files, and lists everything else with its size. The archive itself is removed unless keep_archives."""
    m = lib.mods[str(mod_id)]
    e = m["files"][fid]
    root = _long(lib.root)
    archive = root / e["archive"]
    out = archive.parent / "files"
    if out.exists():
        # A file downloaded again: its old files folder goes first. OneDrive marks it read-only, which a
        # plain rmtree can't remove ("[WinError 5] Access is denied").
        _rmtree(out)
    try:
        unpack(archive, out)
        for inner in sorted(p for p in out.rglob("*") if p.is_file() and p.suffix.lower() in ARCHIVE_EXT):
            used, files = _measure(out)
            try:
                unpack(inner, inner.with_name(inner.name + ".files"), EXTRACT_LIMIT - used, EXTRACT_FILES - files)
                inner.unlink()
            except TooBig:
                raise
            except NexusError:
                pass  # a data archive the game reads itself; it stays listed below
    except NotAnArchive as ex:
        e["status"] = "installer"
        e["error"] = str(ex)
        e["code"] = []
        e["layout"] = LAYOUT
        if not keep_archives:
            e.pop("archive")
            _remove_folder(archive.parent)
        return
    code, dropped, dropped_bytes, redist = [], 0, 0, []
    for p in sorted(out.rglob("*")):
        if not p.is_file():
            continue
        low, size = p.name.lower(), p.stat().st_size
        rel = p.relative_to(root).as_posix()
        if low.endswith(CODE_EXT) and not REDIST.match(low) and not _bundled(p, low, size):
            code.append({"path": rel, "sha256": _sha256(p), "size": size, "loader": low in LOADERS})
        elif low.endswith(KEEP_TEXT) and size <= KEEP_TEXT_LIMIT:
            pass
        else:
            if low.endswith(CODE_EXT):
                redist.append({"name": p.name, "sha256": _sha256(p), "size": size})
            dropped += 1
            dropped_bytes += size
            if not keep_archives:
                p.unlink()
    if not keep_archives:
        for d in sorted((d for d in out.rglob("*") if d.is_dir()), key=lambda d: -len(d.parts)):
            try:
                if not any(d.iterdir()):
                    d.rmdir()
            except OSError:
                pass  # held open for a moment (antivirus, indexer): an empty folder does no harm
        archive.unlink()
        e.pop("archive")
    e.update(code=code, redist=redist, dropped={"files": dropped, "bytes": dropped_bytes}, layout=LAYOUT)
    loads = files_load(lib.root, code)
    e["status"] = ("downloaded" if loads else "not_game") if code else "no_code"
    found = sorted({n for c in code if c.get("loader") and (n := injector(root / c["path"]))})
    if found:
        e["injector"] = found[0].lower()  # "reshade" / "optiscaler": the inventory names the file's kind by it
    else:
        e.pop("injector", None)
    e.pop("error", None)
    if not loads and not keep_archives:
        # a data-only mod (JSON patches, textures) or one the game doesn't load: nothing of it is kept
        _remove_folder(archive.parent)


def _writable_retry(func, path, *_) -> None:
    """rmtree's error handler: OneDrive marks the library's folders read-only, and on Windows a read-only
    folder (or file) can't be removed. Clear the flag and try the same step once more."""
    os.chmod(path, stat.S_IWRITE | stat.S_IREAD | stat.S_IEXEC)
    func(path)


def _rmtree(folder: Path) -> None:
    if sys.version_info >= (3, 12):
        shutil.rmtree(folder, onexc=_writable_retry)
    else:
        shutil.rmtree(folder, onerror=_writable_retry)


def _rmtree_quiet(folder: Path) -> None:
    """_rmtree that leaves what it can't remove (tidy() takes it on a later run)."""
    try:
        _rmtree(folder)
    except OSError:
        pass


def _remove_folder(folder: Path, tries: int = 3, sleep: Callable[[float], None] = time.sleep) -> bool:
    """Removes one version's folder, and the mod's folder too when no other version is left in it.
    Read-only folders (OneDrive marks them so) are made writable first. Windows Defender or the search
    indexer can hold a freshly unpacked folder for a moment, so it tries a few times and then leaves what
    is left for tidy() on a later run. Returns whether the folder is gone."""
    for attempt in range(tries):
        try:
            if folder.exists():
                _rmtree(folder)
            break
        except OSError:
            if attempt + 1 < tries:
                sleep(1.0)
    try:
        parent = folder.parent
        if parent.is_dir() and not any(parent.iterdir()):
            os.chmod(parent, stat.S_IWRITE | stat.S_IREAD | stat.S_IEXEC)
            parent.rmdir()
    except OSError:
        pass
    return not folder.exists()


OLD_CATEGORIES = ("OLD_VERSION", "ARCHIVED", "REMOVED")


def lean_files(m: dict) -> set[str]:
    """The files a lean library keeps of a mod (`lib.data["lean"]`): only the ones a player would download today
    (the newest one when the author archived them all), and of those only files the game loads as code, an .asi
    or a loader-named DLL, not a Cheat Engine table alone. A file whose contents aren't known yet counts: it is
    downloaded to look inside, and dropped afterwards if it holds no such code."""
    files = m.get("files", {})
    live = [fid for fid, e in files.items() if e.get("category", "").upper() not in OLD_CATEGORIES]
    if not live and files:
        live = [max(files, key=lambda fid: files[fid].get("uploaded", ""))]
    keep = set()
    for fid in live:
        e = files[fid]
        names = [c["path"] for c in e.get("code") or []] or list(e.get("contents") or [])
        low = [Path(n).name.lower() for n in names]
        if not names or any(n.endswith(".asi") or n in LOADERS for n in low):
            keep.add(fid)
    return keep


def skipped_authors(lib: Library) -> list[str]:
    """The authors whose mods the library never downloads: the maintainer's own (--skip-author, remembered in
    index.json) and the authors excluded from CDAL by request."""
    return list(lib.data.get("skip_authors") or []) + list(lib.excluded or [])


def _prune_excluded(lib: Library) -> int:
    """Deletes what the library holds of the excluded authors' mods besides their downloads (prune() deletes
    those): their in-game runs (lab/<mod id>-*), full records (compat/<mod id>-*.json) and scans
    (scans/<build>/<mod id>-*.json) and reviewed places (reviews/places/<mod id>.json), and their index entries' scan results. Returns how many were deleted."""
    if not lib.excluded:
        return 0
    n = 0
    for mid, m in lib.mods.items():
        if not by_author(m, lib.excluded):
            continue
        for pattern in (f"lab/{mid}-*", f"compat/{mid}-*.json", f"scans/*/{mid}-*.json", f"reviews/{mid}-*",
                        f"reviews/places/{mid}.json"):
            for p in lib.root.glob(pattern):
                if p.is_dir():
                    n += _remove_folder(_long(p))
                else:
                    p.unlink(missing_ok=True)
                    n += 1
        for e in m.get("files", {}).values():
            for k in ("scan", "redist"):
                e.pop(k, None)
    return n


def prune(lib: Library) -> int:
    """Deletes downloaded files the library no longer keeps: every file of an author in `skip_authors`, and in a
    lean library what lean_files() leaves out (old versions once a current one is downloaded, Cheat Engine
    tables). Each stays in the index as "pruned", so it isn't fetched again. Returns how many were deleted."""
    skip = skipped_authors(lib)
    n = _prune_excluded(lib)
    if not lib.data.get("lean") and not skip:
        if n:
            lib.save()
        return n
    for mid, m in lib.mods.items():
        have = {fid for fid, e in m["files"].items() if e.get("status") == "downloaded"}
        if skip and by_author(m, skip):
            keep = set()
            have_current = True  # nothing of it is kept, current files included
        elif lib.data.get("lean"):
            keep = lean_files(m)
            have_current = bool(have & keep)
        else:
            continue
        for fid in sorted(have - keep):
            e = m["files"][fid]
            names = [Path(c["path"]).name.lower() for c in e.get("code") or []]
            game_code = any(x.endswith(".asi") or x in LOADERS for x in names)
            # An old version goes only once a current one is here; a table goes either way.
            if game_code and not have_current:
                continue
            gone = _remove_folder(_long(_file_folder(lib, mid, fid)))
            # A folder that stays (locked) but holds none of its code any more is pruned too: otherwise
            # every later scan tries to open the deleted files.
            if gone or not any(_long(lib.root / c["path"]).exists() for c in e.get("code") or []):
                e["status"] = "pruned"
                for k in ("code", "scan", "redist", "archive"):
                    e.pop(k, None)
                n += 1
    if n:
        lib.save()
    return n


def tidy(lib: Library, keep_archives: bool = False) -> int:
    """Processes archives already in the library again when the layout changed (or they predate it), and
    removes what earlier versions left of mods without code, and of mods the game doesn't load."""
    n = 0
    for mid, m in lib.mods.items():
        for fid, e in m["files"].items():
            # Kept by versions before game_loads(): a desktop tool, ReShade add-on or replacement DLL
            if e.get("status") == "downloaded" and e.get("code") and not files_load(lib.root, e["code"]):
                e["status"] = "not_game"
                for k in ("code", "scan", "redist"):
                    e.pop(k, None)
            if not keep_archives and e.get("status") in ("no_code", "installer", "not_game") and not e.get("archive"):
                folder = _long(_file_folder(lib, mid, fid))
                if folder.exists() and _remove_folder(folder):  # left by older versions or a locked folder
                    n += 1
            if e.get("archive") and e.get("layout") != LAYOUT and (lib.root / e["archive"]).is_file():
                try:
                    process_archive(lib, mid, fid, keep_archives)
                except Exception as ex:  # a corrupt archive stays listed with its error
                    e["error"] = str(ex)[:200]
                n += 1
                lib.checkpoint()
    return n


class NotAnArchive(NexusError):
    pass


def _long(path: Path) -> Path:
    """On Windows, an extended-length path, so files deep inside a mod's archive pass the 260-character limit."""
    if sys.platform != "win32":
        return path
    text = str(path.resolve())
    return Path(text if text.startswith("\\\\?\\") else "\\\\?\\" + text)


def _safe_part(part: str) -> str:
    part = re.sub(r'[<>:"|?*\x00-\x1f]', "_", part).rstrip(" .")
    return part or "_"


class TooBig(NexusError):
    """An archive that unpacks to more than the limits allow."""


def _measure(folder: Path) -> tuple[int, int]:
    """(bytes, files) under a folder."""
    total = files = 0
    for p in Path(folder).rglob("*"):
        if p.is_file():
            total += p.stat().st_size
            files += 1
    return total, files


def _check_listing(name: str, sizes: list[int], limit: int, max_files: int) -> None:
    if len(sizes) > max_files:
        raise TooBig(f"{name}: {len(sizes):,} files; the limit is {max_files:,}")
    if sum(sizes) > limit:
        raise TooBig(f"{name}: unpacks to {sum(sizes):,} bytes; the limit is {limit:,}")


def _listed_sizes(argv: list[str], line: re.Pattern) -> list[int] | None:
    r = subprocess.run(argv, capture_output=True, text=True, errors="replace")
    if r.returncode:
        return None
    return [int(m.group(1)) for m in map(line.match, r.stdout.splitlines()) if m]


def unpack(archive: Path, out: Path, limit: int = EXTRACT_LIMIT, max_files: int = EXTRACT_FILES) -> None:
    """zip with Python (names made safe for Windows); 7z, rar and self-extracting exe with 7-Zip when
    installed, else Windows' own tar (libarchive). Refuses (TooBig) an archive whose content list adds up to
    more than `limit` bytes or `max_files` files, and checks what was really written afterwards."""
    out.mkdir(parents=True, exist_ok=True)
    try:
        _unpack(archive, out, limit, max_files)
    except TooBig:
        _rmtree_quiet(out)
        raise
    size, files = _measure(out)
    if size > limit or files > max_files:
        _rmtree_quiet(out)
        raise TooBig(f"{archive.name}: unpacked to {size:,} bytes in {files:,} files; the limits are "
                     f"{limit:,} bytes and {max_files:,} files")


def _unpack(archive: Path, out: Path, limit: int, max_files: int) -> None:
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as z:
            # zipfile never reads more than an entry's listed size, so the list is a real limit.
            _check_listing(archive.name, [i.file_size for i in z.infolist() if not i.is_dir()], limit, max_files)
            for info in z.infolist():
                parts = [x for x in info.filename.replace("\\", "/").split("/") if x not in ("", ".")]
                if ".." in parts or (parts and re.match(r"^[A-Za-z]:", parts[0])):
                    raise NexusError(f"{archive.name}: unsafe path {info.filename}")
                if info.is_dir() or not parts:
                    continue
                target = _long(out.joinpath(*map(_safe_part, parts)))
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, open(target, "wb") as dst:
                    shutil.copyfileobj(src, dst)
        return
    if archive.suffix.lower() in CODE_EXT:  # a bare .asi or .dll
        shutil.copy2(archive, out / archive.name)
        return
    tools = [shutil.which("7z"), shutil.which("7za")]
    for pf in (os.environ.get("ProgramFiles"), os.environ.get("ProgramW6432"), os.environ.get("ProgramFiles(x86)"),
               r"C:\Program Files"):
        if pf:
            tools.append(str(Path(pf) / "7-Zip" / "7z.exe"))
    sevenzip = next((t for t in tools if t and Path(t).is_file()), None)
    if sevenzip:
        sizes = _listed_sizes([sevenzip, "l", "-slt", str(archive)], re.compile(r"^Size = (\d+)$"))
        if sizes is not None:
            _check_listing(archive.name, sizes, limit, max_files)
            r = subprocess.run([sevenzip, "x", "-y", f"-o{out}", str(archive)], capture_output=True, text=True)
            if r.returncode == 0:
                return
    tar = shutil.which("tar")
    if tar and archive.suffix.lower() != ".exe":
        # bsdtar's long listing: mode, links, owner, group, size, ...
        sizes = _listed_sizes([tar, "-tvf", str(archive)], re.compile(r"^\S+\s+\d+\s+\S+\s+\S+\s+(\d+)\s"))
        if sizes is not None:
            _check_listing(archive.name, sizes, limit, max_files)
            r = subprocess.run([tar, "-xf", str(archive), "-C", str(out)], capture_output=True, text=True)
            if r.returncode == 0:
                return
    if archive.suffix.lower() in (".exe", ".msi"):
        raise NotAnArchive(f"{archive.name} is a program or installer, not an archive")
    raise NexusError(f"{archive.name}: could not unpack" +
                     ("" if sevenzip else " (install 7-Zip from https://www.7-zip.org/)"))


# --- Scanning against CDAL ------------------------------------------------------------------------------

def db_fingerprint(db_dir: Path) -> str:
    h = hashlib.sha256()
    for p in sorted(Path(db_dir).rglob("*.json")):
        h.update(p.relative_to(db_dir).as_posix().encode())
        h.update(p.read_bytes())
    return h.hexdigest()[:16]


def _scan_key(mine: list[dict], build: str, dbfp: str = "") -> str:
    """What a scan depends on: the mod's code files and the game exe. Scans before 2026-10-31 also
    put the database fingerprint in it (`dbfp`)."""
    return hashlib.sha256(("|".join(c["sha256"] for c in mine) + build + dbfp).encode()).hexdigest()[:16]


def scan_library(lib: Library, db: sourcedb.SourceDB, db_dir: Path, image: Path, run: Run,
                 force: bool = False, only: list[int] | None = None, top: int | None = None) -> int:
    """Runs `cdal request` (the static part: byte patterns written in the mod's files) on every downloaded
    file whose files or game exe changed since its last scan, or only on the mods in `only`. A file whose
    files and exe are the same and only CDAL's database changed is not scanned again: the addresses its
    patterns found are matched against the new IDs (`request.recover`), which takes a moment instead of
    minutes. Returns how many files were scanned or matched again.

    A forced scan (`--rescan`) that stops before the end (a crash, a closed window) goes on where it stopped
    the next time: `lib.data["rescan"]` remembers when it started, each file it scans is marked with that
    time and a random part, and a file so marked for the same game build and database is not scanned again."""
    img = pe.load_image(image)
    build = next((b.build for b in db.builds if (b.pe_timestamp, b.size_of_image) ==
                  (img.timestamp, img.size_of_image)), None) or f"pe-{img.timestamp:08X}"
    dbfp = db_fingerprint(db_dir)
    since = ""
    if force:
        rescan = lib.data.get("rescan") or {}
        if rescan.get("build") == build and rescan.get("db") == dbfp and rescan.get("since"):
            since = rescan["since"]
            _log(f"  going on with the rescan started {since} (the files it already scanned are skipped)")
        else:
            # It marks the files this rescan scanned, so it must be unique: the Windows clock steps by up to 16 ms,
            # and two rescans within one step got the same time (PF-057).
            since = f"{datetime.now(timezone.utc):%Y-%m-%dT%H:%M:%S.%fZ}-{secrets.token_hex(4)}"
            lib.data["rescan"] = {"build": build, "db": dbfp, "since": since}
    funcs = md = None
    n = 0
    chosen = top_mods(lib, top) if top else None
    try:
        # The most-downloaded mods first: a scan of the whole library takes hours after a game patch.
        for mid, m in sorted(lib.mods.items(), key=lambda kv: (-kv[1].get("downloads", 0), int(kv[0]))):
            if only and int(mid) not in only:
                continue
            if chosen is not None and mid not in chosen:
                continue
            if lib.excluded and by_author(m, lib.excluded):
                continue  # excluded from CDAL by request: never scanned
            for fid, e in sorted(m["files"].items(), key=lambda kv: int(kv[0])):
                # The mod's own code: its .asi files, tables and loader-named DLLs that aren't an ASI loader,
                # ReShade or OptiScaler.
                mine = [c for c in e.get("code") or [] if e.get("status") == "downloaded" and
                        own_loader_code(lib.root, c)]
                if e.get("status") != "downloaded" or not mine:
                    continue
                key = _scan_key(mine, build)
                old = e.get("scan") or {}
                same_files = old.get("build") == build and not old.get("error") and \
                    old.get("key") in (key, _scan_key(mine, build, old.get("db", "")))
                if same_files and old.get("db") == dbfp and (not force or old.get("rescan") == since):
                    continue  # unchanged, or already scanned again by this rescan before it stopped
                req = None
                if same_files and not force and old.get("file") and (lib.root / old["file"]).is_file():
                    try:
                        prev = json.loads((lib.root / old["file"]).read_text(encoding="utf-8"))
                        if funcs is None:
                            funcs, md = request.Functions(img), request._disassembler()
                        req = request.recover(db, img, prev, funcs, md)
                    except (ValueError, KeyError, OSError):
                        req = None  # an unreadable or older scan file: scan again
                paths = [_long(lib.root / c["path"]) for c in mine]
                try:
                    if req is None:
                        req = request.build_request(db, img, paths, [], m.get("name") or f"mod {mid}",
                                                    m.get("author", ""))
                except (ValueError, pe.PEError, OSError) as ex:
                    # A file gone from this PC (a virus scanner, OneDrive) says nothing about the mod: the scan of the
                    # same files stays, and an older db in it makes the next run scan again (PF-063).
                    if not (same_files and old.get("file") and isinstance(ex, FileNotFoundError)):
                        e["scan"] = {"key": key, "build": build, "error": str(ex)}
                    run.problems.append(f"scan {m.get('name', mid)} {e['name']}: {ex}")
                    continue
                out = lib.root / "scans" / build / f"{mid}-{fid}.json"
                out.parent.mkdir(parents=True, exist_ok=True)
                try:
                    safefile.write_text(out, json.dumps(req, indent=1) + "\n")
                except safefile.FileHeld as ex:  # tried again at the next run
                    e["scan"] = {"key": key, "build": build, "error": str(ex)}
                    run.problems.append(f"scan {m.get('name', mid)} {e['name']}: {ex}")
                    continue
                ids = sorted({c["id"] for s in req["sites"] for c in s["covered"]})
                new = [s["rva"] for s in req["sites"] if s["proposal"]]
                scan = {"key": key, "build": build, "db": dbfp, "when": _now(),
                        "file": out.relative_to(lib.root).as_posix(), "patterns": len(req["sites"]) + len(req["unmatched_patterns"]), "ids": ids, "new": new,
                        "unmatched": len(req["unmatched_patterns"]), **({"rescan": since} if force else {})}
                if old.get("build") == build and (set(new) - set(old.get("new", []))):
                    run.scan_changes.append(f"{m.get('name', mid)} {e['version']}: new addresses "
                                            + ", ".join(sorted(set(new) - set(old.get("new", [])))))
                elif not old and new:
                    run.scan_changes.append(f"{m.get('name', mid)} {e['version']}: {len(new)} addresses CDAL lacks")
                e["scan"] = scan
                n += 1
                lib.checkpoint()
    except BaseException:
        lib.save()  # what was scanned so far, so a run started again goes on from there
        raise
    lib.data.pop("rescan", None)
    lib.data["scanned_build"] = build
    lib.data["last_scan"] = _now()
    return n


# --- Reports --------------------------------------------------------------------------------------------

def _cell(s) -> str:
    return mdsafe.text(s)


def current_files(m: dict) -> list[tuple[str, dict]]:
    """The files a player would download today: not old versions or archived ones. A mod whose author
    archived every file counts with its newest one."""
    have = [(fid, e) for fid, e in m["files"].items() if e.get("status") == "downloaded"]
    live = [(fid, e) for fid, e in have if e.get("category", "").upper() not in ("OLD_VERSION", "ARCHIVED", "REMOVED")]
    if live or not have:
        return live
    return [max(have, key=lambda kv: kv[1].get("uploaded", ""))]


def code_mods(lib: Library) -> list[tuple[str, dict]]:
    return sorted(((k, m) for k, m in lib.mods.items()
                   if any(e.get("status") in ("downloaded", "wanted", "failed", "unavailable") for e in m["files"].values())),
                  key=lambda kv: int(kv[0]))


def index_markdown(lib: Library) -> str:
    rows = sorted(code_mods(lib), key=lambda kv: (-kv[1].get("downloads", 0), int(kv[0])))
    out = ["# Crimson Desert mods the game loads (.asi, loader DLLs)", "",
           f"From Nexus Mods, kept by `cdal nexus sync`. Last check on Nexus: {lib.data.get('last_sync') or 'never'}. "
           f"Last scan: {lib.data.get('last_scan') or 'never'}, against "
           f"{lib.data.get('scanned_build') or 'no build yet'}. {len(rows)} mods, most-downloaded first. "
           f"INVENTORY.md has every mod with its kind and popularity.", "",
           "Other people's work, kept for testing CDAL only: don't share these files.", "",
           "| Mod | Author | Downloads | File | Version | Category | Uploaded | Code files | CDAL IDs | "
           "New addresses | Patterns not found |",
           "|---|---|---:|---|---|---|---|---|---|---|---|"]
    for mid, m in rows:
        first = True
        for fid, e in sorted(m["files"].items(), key=lambda kv: kv[1].get("uploaded", ""), reverse=True):
            if e.get("status") in ("no_code", "not_game"):
                continue
            s = e.get("scan") or {}
            code = ", ".join(Path(c["path"]).name for c in e.get("code") or []) or \
                ", ".join(Path(n).name for n in code_names(e.get("contents") or []))
            status = {"wanted": " (not downloaded yet)", "failed": f" (failed: {e.get('error', '')})",
                      "unavailable": f" (unavailable: {e.get('error', '')})"}.get(e.get("status"), "")
            if e.get("status") in ("installer", "unlisted"):
                continue
            mod = f"[{_cell(m.get('name', mid))}]({mdsafe.nexus_url(m.get('url', ''))})" if first else ""
            out.append(f"| {mod} | {_cell(m.get('author', '')) if first else ''} | "
                       f"{format(m.get('downloads', 0), ',') if first else ''} | {_cell(e['name'])}{status} | "
                       f"{_cell(e['version'])} | {e.get('category', '')} | {e.get('uploaded', '')[:10]} | "
                       f"{_cell(code)} | {len(s.get('ids', [])) if s else ''} | {len(s.get('new', [])) if s else ''} | "
                       f"{s.get('unmatched', '') if s else ''} |")
            first = False
    return "\n".join(out) + "\n"


def coverage_markdown(lib: Library, db: sourcedb.SourceDB) -> str:
    """What the current files of every mod use, against CDAL: the work list for new IDs."""
    names = {s.id: s.name for s in db.symbols}
    by_id: dict[int, set[str]] = {}
    new: dict[str, dict] = {}
    broken = []
    build = lib.data.get("scanned_build") or "?"
    for mid, m in code_mods(lib):
        label = f"{m.get('name', mid)} ({mid})"
        for fid, e in current_files(m):
            s = e.get("scan") or {}
            if s.get("build") != build:
                continue
            for i in s.get("ids", []):
                by_id.setdefault(i, set()).add(label)
            if s.get("unmatched"):
                broken.append((label, e, s))
            if not s.get("new"):
                continue
            req = json.loads((lib.root / s["file"]).read_text(encoding="utf-8"))
            for site in req["sites"]:
                if not site["proposal"]:
                    continue
                n = new.setdefault(site["rva"], {"site": site, "mods": set(), "downloads": {}})
                n["mods"].add(label)
                n["downloads"][label] = m.get("downloads", 0)
    out = [f"# What the mods use, against CDAL on {build}", "",
           "The current files of every Crimson Desert mod with code (old versions left out), scanned for the byte "
           "patterns written in them (`cdal request` without the in-game collector). A mod that hooks by address "
           "or builds its patterns at run time shows less here than it uses.", ""]
    out += ["## Addresses CDAL has no ID for", "",
            "Most-used first: by how many mods use the address, then by the Nexus downloads of those mods. Each is "
            "a candidate for a new ID: `request.json` in the mod's scan file has the proposed entry and signature.",
            "",
            "| Address | Kind | Where | Downloads | Mods |", "|---|---|---|---:|---|"]
    for rva, n in sorted(new.items(), key=lambda kv: (-len(kv[1]["mods"]), -sum(kv[1]["downloads"].values()),
                                                      int(kv[0], 16))):
        site = n["site"]
        where = (f"{site['inside']['name']} +{site['inside']['offset']}" if site.get("inside") else
                 f"function 0x{int(site['function'], 16):X}" if site.get("function") else "")
        out.append(f"| `{rva}` | {site['proposal']['kind']} | {_cell(where)} | {sum(n['downloads'].values()):,} | "
                   f"{len(n['mods'])}: "
                   f"{_cell(', '.join(sorted(n['mods'])))} |")
    out += ["", "## CDAL IDs the mods use", "", "| ID | Name | Mods |", "|---|---|---|"]
    for i, mods in sorted(by_id.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        out.append(f"| {i} | `{names.get(i, '?')}` | {len(mods)}: {_cell(', '.join(sorted(mods)))} |")
    out += ["", "## Patterns that don't find one place in this exe", "",
            "Either the mod is broken on this build, or the pattern finds several places and the mod picks one "
            "itself. The scan file lists each pattern and how many places it found.", "",
            "| Mod | File | Version | Patterns not found | Scan |", "|---|---|---|---|---|"]
    for label, e, s in sorted(broken, key=lambda x: x[0].lower()):
        out.append(f"| {_cell(label)} | {_cell(e['name'])} | {_cell(e['version'])} | {s['unmatched']} of "
                   f"{s['patterns']} | `{s['file']}` |")
    return "\n".join(out) + "\n"


# --- The inventory: what kind of mod each one is, and how popular ------------------------------------------

# What a file holds, best first: the first kind in this list that a mod's files have is the mod's kind.
KIND_ORDER = ("asi", "loader_dll", "cheat_table", "unknown", "reshade_addon", "reshade", "optiscaler", "other_dll",
              "desktop_tool", "installer", "data_only")
KIND_TEXT = {
    "asi": "ASI mod (.asi, loaded by the ASI loader)",
    "loader_dll": "Loader DLL (a DLL named like one the game loads, such as dinput8.dll)",
    "cheat_table": "Cheat Engine table (.ct, patterns only, never run in the game)",
    "unknown": "Not looked inside yet (no content list, not downloaded)",
    "reshade_addon": "ReShade add-on (.addon64)",
    "reshade": "ReShade or a ReShade preset (its own dxgi.dll)",
    "optiscaler": "OptiScaler frame generation pack",
    "other_dll": "Other DLLs the game doesn't load as a mod (desktop tools, mod managers, replacement game DLLs)",
    "desktop_tool": "Desktop program (an .exe in an archive and no mod code: mod managers, editors)",
    "installer": "Installer (.exe, not an archive)",
    "data_only": "No code (textures, JSON patches, data files)",
}
GAME_CODE = ("asi", "loader_dll")  # code the game runs: what CDAL ports and the lab tests
SCANNED = GAME_CODE + ("cheat_table",)  # kinds with byte patterns


def kind_from_names(names: list[str], injector_name: str | None = None) -> str:
    """The kind of a file from the names of the code files in it (see KIND_ORDER)."""
    low = [Path(n).name.lower() for n in names]
    if any(n.endswith(".asi") for n in low):
        return "asi"
    if injector_name in ("reshade", "optiscaler"):
        return injector_name
    if any(n.endswith((".addon", ".addon64")) for n in low):
        return "reshade_addon"
    if any(n in LOADERS for n in low):
        return "loader_dll"
    if any(n.endswith(TABLE_EXT) for n in low):
        return "cheat_table"
    if any(n.endswith(".dll") for n in low):
        return "other_dll"
    return "data_only"


def file_kind(e: dict) -> str:
    """What one Nexus file holds, from what the library knows of it."""
    status = e.get("status")
    if status == "no_code":
        return "desktop_tool" if e.get("programs") else "data_only"
    if status == "installer":
        return "installer"
    names = [c["path"] for c in e.get("code") or []] or list(e.get("contents") or [])
    if not names:
        if e.get("file_name", "").lower().endswith(TABLE_EXT):
            return "cheat_table"
        return "unknown"
    kind = kind_from_names(names, e.get("injector"))
    if status == "not_game" and kind in GAME_CODE:
        # a loader DLL that turned out to be ReShade or OptiScaler, from an older run that kept no reason
        return "reshade" if "dxgi.dll" in [Path(n).name.lower() for n in names] else "other_dll"
    return kind


def _live(m: dict) -> list[dict]:
    """The files a player would download today, or every file when the author archived them all."""
    files = list(m.get("files", {}).values())
    live = [e for e in files if e.get("category", "").upper() not in ("OLD_VERSION", "ARCHIVED", "REMOVED")]
    return live or files


def mod_kind(m: dict) -> str:
    """The best kind among the mod's current files. A file not looked inside yet doesn't hide the code the
    others are known to hold; it wins only over files without code (data only, installers)."""
    kinds = {file_kind(e) for e in _live(m)} or {"unknown"}
    code = kinds - {"unknown", "data_only", "installer"}
    return min(code or kinds, key=KIND_ORDER.index)


def _epoch(stamp: str) -> float | None:
    try:
        return datetime.strptime(stamp[:19], "%Y-%m-%dT%H:%M:%S").replace(tzinfo=timezone.utc).timestamp()
    except (ValueError, TypeError):
        return None


def after_build(stamp: str, builds: list) -> str:
    """The newest game build that was compiled before this upload time: a file uploaded later can have been
    updated for it (the build's PE timestamp is when it was compiled, a day or so before Steam shipped it)."""
    t = _epoch(stamp)
    if t is None:
        return ""
    older = [b for b in builds if b.pe_timestamp < t]
    return max(older, key=lambda b: b.pe_timestamp).build if older else ""


def scan_result(s: dict) -> str:
    """works / partly / broken / no patterns, from one file's scan, as in the patch-day mod report."""
    if not s or s.get("error"):
        return "scan failed" if s else ""
    patterns, missing = s.get("patterns", 0), s.get("unmatched", 0)
    if not patterns:
        return "no patterns"
    return "works" if not missing else "broken" if missing >= patterns else "partly"


def inventory(lib: Library, db: sourcedb.SourceDB) -> list[dict]:
    """One row per mod the library knows, most-downloaded first: its kind, popularity, newest code file and
    how its current files scan on the last scanned build."""
    build = lib.data.get("scanned_build") or ""
    rows = []
    for mid, m in lib.mods.items():
        if not m.get("files") and not m.get("name"):
            continue
        kind = mod_kind(m)
        code_files = [e for e in m.get("files", {}).values() if file_kind(e) in SCANNED]
        newest = max((e.get("uploaded", "") for e in code_files), default="")
        current = [e for _, e in current_files(m)] if kind in SCANNED else []
        scans = [e.get("scan") or {} for e in current]
        scans = [x for x in scans if x.get("build") == build]
        found = sum(x.get("patterns", 0) - x.get("unmatched", 0) for x in scans)
        patterns = sum(x.get("patterns", 0) for x in scans)
        rows.append({
            "id": int(mid), "name": m.get("name") or f"mod {mid}", "author": m.get("author", ""),
            "uploader": m.get("uploader", ""), "url": m.get("url", f"https://www.nexusmods.com/{GAME}/mods/{mid}"),
            "category": m.get("category", ""), "state": m.get("state", ""),
            "nexus_status": m.get("nexus_status", ""), "kind": kind,
            "game_loads": kind in GAME_CODE, "downloads": int(m.get("downloads", 0)),
            "endorsements": int(m.get("endorsements", 0)), "nexus_version": m.get("version", ""),
            "nexus_updated": m.get("updated", ""), "newest_code_upload": newest,
            "after_build": after_build(newest, db.builds) if newest else "",
            "current_versions": sorted({e.get("version", "") for e in current}),
            "scan": {"build": build, "result": scan_result({"patterns": patterns, "unmatched": patterns - found})
                     if scans else "", "patterns": patterns, "found": found,
                     "ids": sorted({i for x in scans for i in x.get("ids", [])}),
                     "new": len({a for x in scans for a in x.get("new", [])})} if scans else None,
        })
    rows.sort(key=lambda r: (-r["downloads"], r["id"]))
    return rows


def top_mods(lib: Library, n: int) -> set[str]:
    """The ids of the n most-downloaded mods with game code or a Cheat Engine table."""
    ranked = sorted(((mid, m) for mid, m in lib.mods.items() if mod_kind(m) in SCANNED),
                    key=lambda kv: (-kv[1].get("downloads", 0), int(kv[0])))
    return {mid for mid, _ in ranked[:n]}


def inventory_json(lib: Library, db: sourcedb.SourceDB) -> dict:
    rows = inventory(lib, db)
    return {"cdal_nexus_inventory": 1, "generated": _now(), "last_sync": lib.data.get("last_sync") or "",
            "scanned_build": lib.data.get("scanned_build") or "",
            "builds": [{"build": b.build, "compiled": datetime.fromtimestamp(b.pe_timestamp, timezone.utc)
                        .strftime("%Y-%m-%dT%H:%M:%SZ")} for b in sorted(db.builds, key=lambda b: b.pe_timestamp)],
            "kinds": {k: sum(r["kind"] == k for r in rows) for k in KIND_ORDER}, "mods": rows}


def inventory_markdown(lib: Library, db: sourcedb.SourceDB) -> str:
    rows = inventory(lib, db)
    build = lib.data.get("scanned_build") or "no build yet"
    out = ["# Crimson Desert mods on Nexus, by kind and popularity", "",
           f"Every mod `cdal nexus sync` has seen ({len(rows)}), most-downloaded first. Last check on Nexus: "
           f"{lib.data.get('last_sync') or 'never'}. Scans are against {build}. `inventory.json` beside this file "
           f"has the same rows for scripts.", "",
           "**After build** is the newest game build compiled before the mod's newest code file was uploaded: the "
           "file can have been updated for that build or an older one, never a newer one. It is a hint, not "
           "proof: the scan result says whether the mod's patterns still find the game code.", "",
           "## How many of each kind", "", "| Kind | Mods | Downloads |", "|---|---:|---:|"]
    for k in KIND_ORDER:
        mine = [r for r in rows if r["kind"] == k]
        if mine:
            out.append(f"| {KIND_TEXT[k]} | {len(mine)} | {sum(r['downloads'] for r in mine):,} |")
    out += ["", "## Mods the game loads code from, and Cheat Engine tables", "",
            "These are the mods CDAL can help: the work list for porting, the lab and new IDs.", "",
            "| # | Mod | Author | Kind | Downloads | Endorsements | Updated on Nexus | Newest code file | "
            "After build | Scan | Found | CDAL IDs | New addresses |",
            "|---:|---|---|---|---:|---:|---|---|---|---|---|---:|---:|"]
    n = 0
    for r in rows:
        if r["kind"] not in SCANNED:
            continue
        n += 1
        s = r["scan"] or {}
        found = f"{s['found']}/{s['patterns']}" if s else ""
        out.append(f"| {n} | [{_cell(r['name'])}]({mdsafe.nexus_url(r['url'])}) | {_cell(r['author'])} | {r['kind']} | "
                   f"{r['downloads']:,} | {r['endorsements']:,} | {r['nexus_updated'][:10]} | "
                   f"{r['newest_code_upload'][:10]} | {r['after_build']} | {s.get('result', '')} | "
                   f"{found} | "
                   f"{len(s.get('ids', [])) if s else ''} | {s.get('new', '') if s else ''} |")
    out += ["", "## Other code the game doesn't load as a mod", "",
            "ReShade add-ons and presets, OptiScaler packs, desktop tools and mod managers: recorded so a later run "
            "doesn't look at them again. A mod listed here by mistake (a real `.asi` mod) is a bug in "
            "`kind_from_names`; please report it.", "",
            "| Mod | Author | Kind | Downloads |", "|---|---|---|---:|"]
    for r in rows:
        if r["kind"] in ("reshade_addon", "reshade", "optiscaler", "other_dll", "desktop_tool", "installer"):
            out.append(f"| [{_cell(r['name'])}]({mdsafe.nexus_url(r['url'])}) | {_cell(r['author'])} | {r['kind']} | "
                       f"{r['downloads']:,} |")
    return "\n".join(out) + "\n"


RESULT_RANK = {"works": 0, "partly": 1, "broken": 2}


def patch_report(before: dict, after: dict, top: int | None = None) -> dict:
    """What a game patch did to the mods: compares two inventory.json files (the one kept from before the patch
    and the one after the rescan), mod by mod. Only mods with game code or a Cheat Engine table whose current
    files were scanned on the new build count; `top` keeps the N most-downloaded of those."""
    old_build, new_build = before.get("scanned_build", ""), after.get("scanned_build", "")
    old = {r["id"]: r for r in before.get("mods", [])}
    rows = []
    for r in after.get("mods", []):
        s = r.get("scan") or {}
        if r.get("kind") not in SCANNED or s.get("build") != new_build or s.get("result") not in RESULT_RANK:
            continue
        o = (old.get(r["id"]) or {}).get("scan") or {}
        was = o.get("result") if o.get("build") == old_build and o.get("result") in RESULT_RANK else ""
        now = s["result"]
        change = ("new" if not was else "worse" if RESULT_RANK[now] > RESULT_RANK[was]
                  else "better" if RESULT_RANK[now] < RESULT_RANK[was] else "same")
        rows.append({"id": r["id"], "name": r["name"], "url": r["url"], "downloads": r.get("downloads", 0),
                     "author": r.get("author", ""), "uploader": r.get("uploader", ""),
                     "before": was, "after": now, "change": change,
                     "found_before": f"{o.get('found', 0)}/{o.get('patterns', 0)}" if was else "",
                     "found_after": f"{s['found']}/{s['patterns']}", "cdal_ids": len(s.get("ids", []))})
    rows.sort(key=lambda x: (-x["downloads"], x["id"]))
    if top:
        rows = rows[:top]
    count = lambda key, value: sum(x[key] == value for x in rows)  # noqa: E731
    return {"cdal_nexus_patch_report": 1, "before": old_build, "after": new_build, "mods": rows,
            "totals": {"checked": len(rows), "works": count("after", "works"), "partly": count("after", "partly"),
                       "broken": count("after", "broken"), "worse": count("change", "worse"),
                       "better": count("change", "better")}}


def patch_report_markdown(rep: dict, limit: int = 40) -> str:
    """The patch report as Markdown, for the pull request and the maintainer: the mods that got worse first."""
    t = rep["totals"]
    out = [f"## Nexus mods on {rep['after']}", ""]
    if not t["checked"]:
        return "\n".join(out + [f"No mod with code was scanned on {rep['after']} yet.", ""])
    out.append(f"Of the {t['checked']} most-downloaded mods with code scanned on {rep['after']}, {t['works']} still "
               f"find all their byte patterns, {t['partly']} find some and {t['broken']} find none. Compared with "
               f"{rep['before'] or 'no earlier scan'}: **{t['worse']} got worse** and {t['better']} got better. "
               f"A static scan of each mod's own byte patterns: it says whether a mod's code can still find its "
               f"places in the game, not whether it works in game.")
    def table(title: str, rows: list[dict]) -> None:
        out.extend(["", f"### {title}", ""])
        if not rows:
            out.append("None.")
            return
        out.extend(["| Mod | Downloads | Before | After | Patterns found | CDAL IDs |", "|---|---:|---|---|---|---:|"])
        for x in rows[:limit]:
            out.append(f"| [{_cell(x['name'])}]({mdsafe.nexus_url(x['url'])}) | {x['downloads']:,} | {x['before'] or '–'} "
                       f"({x['found_before'] or '–'}) | {x['after']} | {x['found_after']} | {x['cdal_ids']} |")
        if len(rows) > limit:
            out.append(f"| … {len(rows) - limit} more | | | | | |")
    table("Got worse with this patch", [x for x in rep["mods"] if x["change"] == "worse"])
    table(f"Still broken or partly on {rep['after']}",
          [x for x in rep["mods"] if x["change"] != "worse" and x["after"] != "works"])
    table("Got better", [x for x in rep["mods"] if x["change"] == "better"])
    return "\n".join(out) + "\n"


def has_code(e: dict) -> bool:
    return bool(e.get("code")) or bool(code_names(e.get("contents") or []))


def authors_markdown(lib: Library) -> str:
    """Authors of mods with code, by the downloads of those mods: who to fetch first."""
    rows: dict[str, dict] = {}
    for mid, m in lib.mods.items():
        if not any(has_code(e) or e.get("status") in ("wanted", "failed") for e in m["files"].values()):
            continue
        who = m.get("uploader") or m.get("author") or "?"
        r = rows.setdefault(who.casefold(), {"name": who, "downloads": 0, "mods": [], "have": 0})
        r["downloads"] += m.get("downloads", 0)
        r["mods"].append(f"{m.get('name', mid)} ({mid})")
        r["have"] += any(e.get("status") == "downloaded" for e in m["files"].values())
    out = ["# Authors of mods with code", "",
           "Every Crimson Desert mod whose files hold an `.asi`, a loader DLL or a Cheat Engine table, grouped by uploader and "
           "sorted by the downloads of those mods. Fetch an author's mods with `-Author <name>`.", "",
           "| Author | Downloads | Mods with code | Downloaded | Mods |", "|---|---|---|---|---|"]
    for r in sorted(rows.values(), key=lambda r: -r["downloads"]):
        out.append(f"| {_cell(r['name'])} | {r['downloads']:,} | {len(r['mods'])} | {r['have']} | "
                   f"{_cell(', '.join(sorted(r['mods'])))} |")
    return "\n".join(out) + "\n"


def run_markdown(run: Run, client: Client | None) -> str:
    out = [f"# Nexus sync {run.started}", ""]
    if run.stopped:
        out += [f"Stopped early: {run.stopped}. The next run carries on where this one stopped.", ""]
    out.append(f"Mods checked: {run.checked}." + (f" API requests: {client.requests}, left this hour: "
                                                  f"{client.hourly_left}, left today: {client.daily_left}."
                                                  if client else "")
               + (f" Files left for later because they are bigger than the size limit: {run.skipped_big}."
                  if run.skipped_big else ""))
    for title, items in (("New mods with code", run.new_mods), ("New files", run.new_files),
                         ("Downloaded", run.downloaded), ("Scan changes", run.scan_changes),
                         ("Problems", run.problems)):
        out += ["", f"## {title}", ""] + ([f"- {i}" for i in items] or ["None."])
    return "\n".join(out) + "\n"


def write_reports(lib: Library, db: sourcedb.SourceDB, run: Run, client: Client | None) -> Path:
    """Writes the library's reports. One that another program (OneDrive) keeps locked is skipped with a warning:
    the next run writes it again."""
    def put(path: Path, text: str) -> None:
        try:
            safefile.write_text(path, text)
        except safefile.FileHeld as e:
            _log(f"  warning: {e}. Skipped; the next run writes it again.")
    put(lib.root / "INDEX.md", index_markdown(lib))
    put(lib.root / "COVERAGE.md", coverage_markdown(lib, db))
    put(lib.root / "AUTHORS.md", authors_markdown(lib))
    put(lib.root / "INVENTORY.md", inventory_markdown(lib, db))
    put(lib.root / "inventory.json", json.dumps(inventory_json(lib, db), indent=1) + "\n")
    reports = lib.root / "reports"
    reports.mkdir(exist_ok=True)
    p = reports / (run.started.replace(":", "-") + ".md")
    put(p, run_markdown(run, client))
    return p


# --- One sync -------------------------------------------------------------------------------------------

def by_author(m: dict, authors: list[str]) -> bool:
    names = {a.casefold() for a in authors}
    return (m.get("author") or "").casefold() in names or (m.get("uploader") or "").casefold() in names


def sync(client: Client, lib: Library, run: Run, full: bool = False, only: list[int] | None = None,
         download: bool = True, max_mods: int | None = None, keep_archives: bool = False,
         authors: list[str] | None = None, max_size: int | None = None, top: int | None = None) -> None:
    """Finds new mods and files, then downloads the ones with code. Stops cleanly on RateLimited; the index
    is saved after every mod, so a stopped run loses nothing."""
    try:
        ids = _mod_ids_to_check(client, lib, run, full, only)
        if max_mods is not None:
            ids = ids[:max_mods]
        _log(f"Checking {len(ids)} mod ids...")
        for n, mid in enumerate(ids, 1):
            try:
                check_mod(client, lib, mid, run)
                lib.mod(mid).pop("retry", None)
            except RateLimited:
                raise
            except (NexusError, OSError, ValueError, KeyError, TypeError) as e:  # one odd mod never stops a run
                run.problems.append(f"mod {mid}: {type(e).__name__}: {e}")
                lib.mod(mid)["retry"] = True
            if n % 25 == 0 or n == len(ids):
                _log(f"  {n}/{len(ids)} checked ({client.requests} requests, {client.hourly_left} left this hour)")
                lib.save()
        lib.data["last_sync"] = run.started
        lib.save()
        if download:
            chosen = top_mods(lib, top) if top else None
            for mid, m in sorted(code_mods(lib), key=lambda kv: (-kv[1].get("downloads", 0), int(kv[0]))):
                if authors and not by_author(m, authors):
                    continue
                if only and int(mid) not in only:
                    continue
                if chosen is not None and mid not in chosen:
                    continue
                if by_author(m, skipped_authors(lib)):
                    continue  # the maintainer's own mods (--skip-author) and excluded authors: listed, never downloaded
                lean = lean_files(m) if lib.data.get("lean") else None
                for fid, e in sorted(m["files"].items(), key=lambda kv: int(kv[0])):
                    if lean is not None and fid not in lean:
                        continue  # an old version or a Cheat Engine table: a lean library doesn't keep it
                    if not e.get("refetch") and (e["status"] not in ("wanted", "failed") or
                                                 (e["status"] == "failed" and e.get("tries", 0) >= 3)):
                        continue
                    if max_size is not None and (e.get("size") or 0) > max_size:
                        run.skipped_big += 1  # stays wanted: a run with a higher limit takes it
                        continue
                    _log(f"  downloading {m.get('name', mid)}: {e['name']} {e['version']}")
                    try:
                        download_file(client, lib, int(mid), fid, run, keep_archives)
                        e.pop("refetch", None)
                    except RateLimited:
                        raise
                    except Exception as ex:  # a corrupt archive or an odd file never stops the run
                        if e.get("archive") and not keep_archives:
                            e.pop("archive")
                            _remove_folder(_long(_file_folder(lib, mid, fid)))
                        e["status"] = "failed"
                        e.pop("refetch", None)
                        e["error"] = f"{type(ex).__name__}: {ex}"[:200]
                        e["tries"] = e.get("tries", 0) + 1
                        run.problems.append(f"download {m.get('name', mid)}: {e['name']} {e['version']} "
                                            f"(file {fid}, try {e['tries']} of 3): {e['error']}")
                    lib.save()
    except RateLimited as e:
        run.stopped = str(e)
        lib.save()
