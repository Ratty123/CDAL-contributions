# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""Build a private portable Companion test kit or check the release inputs in isolation."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[1]
BIN = Path("resources/bsx/bin")
PLUGINS = Path("Game plugins/BSX/plugins")
MANIFEST = "SHA256SUMS.txt"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def regular_files(path):
    info = path.lstat()
    require(not stat.S_ISLNK(info.st_mode) and not
            (getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
            f"Unexpected linked resource: {path}")
    if stat.S_ISDIR(info.st_mode):
        for entry in path.iterdir():
            yield from regular_files(entry)
    else:
        require(stat.S_ISREG(info.st_mode), f"Unexpected resource: {path}")
        yield path


def inventory(folder):
    return "".join(f"{digest(p)}  {p.relative_to(folder).as_posix()}\n"
                   for p in sorted(regular_files(folder)) if p != folder / MANIFEST)


def assemble(folder, build, target, revision):
    """Only copy the outputs of the selected build. Never package local game files."""
    lua = build / "bsx/lua/Release"
    overlay = build / "bsx/overlay/Release"
    resources = ROOT / "studio/app/src-tauri/resources"
    helpers = {
        "cdal-studio.exe": target / "release/cdal-studio.exe",
        "bsx-lua-run.exe": lua / "bsx-lua-run.exe",
        "bsx-overlay-snap.exe": overlay / "bsx-overlay-snap.exe",
        "bsx-overlay-snap-LICENSE.txt": overlay / "bsx-overlay-snap-LICENSE.txt",
    }
    bins = resources / "bsx/bin"
    require({p.name for p in bins.iterdir()} == set(helpers), "Missing or unexpected Companion tool")
    for name, source in helpers.items():
        require(digest(bins / name) == digest(source), f"Stale Companion resource: {name}")
    for source, tokens in (
        (lua / "BSX.Lua.dll", [b"ui_skin_push", b"ui_panels", b"BSX.UiSkin/1"]),
        (overlay / "BSX.Overlay.dll", [b"BSX.UiSkin/1"]),
    ):
        data = source.read_bytes()
        require(all(t in data for t in tokens), f"Missing Designer support in {source.name}")
    folder.mkdir()
    shutil.copyfile(target / "release/cdal-companion.exe", folder / "cdal-designer.exe")
    for source in regular_files(resources):
        dest = folder / "resources" / source.relative_to(resources)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)
    plugins = folder / PLUGINS
    plugins.mkdir(parents=True)
    shutil.copy2(overlay / "BSX.Overlay.dll", plugins)
    shutil.copy2(lua / "BSX.Lua.dll", plugins)
    licenses = plugins.parent / "licenses"
    licenses.mkdir()
    for name in ("imgui-LICENSE.txt", "reshade-LICENSE.md", "fidelityfx-LICENSE.txt"):
        shutil.copy2(overlay / "licenses" / name, licenses)
    shutil.copy2(build / "bsx/lua/luajit/COPYRIGHT", licenses / "LuaJIT-COPYRIGHT.txt")
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        shutil.copy2(ROOT / name, folder)
    shutil.copy2(ROOT / "tools/designer-README.txt", folder / "Read me.txt")
    guide = (ROOT / "bsx/overlay/README.md").read_text(encoding="utf-8")
    guide = guide[guide.index("## Design a player page"):guide.index("## BSX Custom UI Framework")]
    guide = re.sub(r"\[([^\]]+)\]\((?!#|https?://)[^)]+\)", r"\1", guide)
    (folder / "Designer guide.md").write_text(guide.strip() + "\n", encoding="utf-8")
    (folder / "Revision.txt").write_text(revision + "\n", encoding="ascii")
    (folder / MANIFEST).write_text(inventory(folder), encoding="utf-8", newline="\n")


def smoke(folder, work):
    # Exercise stdio outside the checkout, with a different process working
    # directory and no game, SDK or deploy options. Use a disposable mod copy.
    draft = work / "My mods/crimson_frame"
    shutil.copytree(folder / "resources/bsx/lua/cookbook/crimson_frame", draft)
    cmd = [folder / BIN / "cdal-studio.exe", "mcp", "--ui-root", draft]
    with subprocess.Popen(cmd, cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        timer = threading.Timer(60, proc.kill)
        timer.start()
        try:
            def send(msg):
                proc.stdin.write((json.dumps({"jsonrpc": "2.0", **msg}) + "\n").encode())
                proc.stdin.flush()

            def request(method, params):
                send({"id": 1, "method": method, "params": params})
                line = proc.stdout.readline()
                require(line, f"Packaged MCP stopped or timed out in {method}")
                response = json.loads(line)
                require(response.get("id") == 1 and "result" in response, str(response)[:240])
                return response["result"]

            def call(name, expect_error=False, **args):
                result = request("tools/call", {"name": name, "arguments": args})
                require(result["isError"] == expect_error, f"{name}: {str(result)[:240]}")
                if expect_error:
                    return result["content"][0]["text"]
                return result["structuredContent"]

            request("initialize", {"protocolVersion": "2025-03-26", "capabilities": {},
                                   "clientInfo": {"name": "cdal-package-test", "version": "1"}})
            send({"method": "notifications/initialized"})
            call("ui_new", template="photo")
            call("ui_save")
            call("ui_open", file="ui.json")
            preview = call("ui_render", width=3440, height=1440, ui_scale=100, image=False)
            require((preview["width"], preview["height"]) == (3440, 1440)
                    and preview["layout"]["scale"] == 1
                    and any(w["id"] == "free_cam" for w in preview["layout"]["items"]),
                    "Incorrect Photo mode preview")
            file = draft / "ui.json"
            edited = file.read_bytes() + b"\n"
            file.write_bytes(edited)
            require("changed on disk" in call("ui_save", expect_error=True)
                    and file.read_bytes() == edited, "Overwrote an external edit")
            controls = call("ui_controls", language="ENG")
            require(any(c["owner"] == "crimson_frame" and c["key"] == "checkbox:Free Cam"
                        for c in controls["controls"]),
                    "Packaged Lua runner did not expose Crimson Frame's Free Cam")
            call("ui_new", template="camera_studio", owner="crimson_frame")
            call("ui_save")
            call("ui_open", file="skin.json")
            player = call("ui_render", mode="solo", width=3440, height=1440, ui_scale=100, image=False)
            require(any(w["id"] == "free_cam" for w in player["layout"]["items"]),
                    "Missing Camera Studio controls")
            proc.stdin.close()
            require(proc.wait(timeout=5) == 0, "MCP server did not exit cleanly")
        finally:
            timer.cancel()
            if proc.poll() is None:
                proc.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--target", type=Path, default=ROOT / "target")
    parser.add_argument("--output", type=Path, help="New folder to keep after checks pass")
    parser.add_argument("--revision", help="Full Git commit for an exported source tree")
    args = parser.parse_args()
    revision = args.revision or subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    require(re.fullmatch("[0-9a-f]{40}", revision), "Expected a full Git revision")
    if args.output:
        require(not args.output.exists(), "Use a new output directory")
    with tempfile.TemporaryDirectory(prefix="cdal-kit-") as temp:
        work = Path(temp)
        folder = work / "Portable Designer"
        assemble(folder, args.build, args.target, revision)
        smoke(folder, work)
        expected = (folder / MANIFEST).read_text(encoding="utf-8")
        require(inventory(folder) == expected, "Package changed during validation")
        if args.output:
            shutil.copytree(folder, args.output)
            require(inventory(args.output) == expected
                    and (args.output / MANIFEST).read_text(encoding="utf-8") == expected,
                    "Copy verification failed")
    print(f"Designer package passed for {revision}")


if __name__ == "__main__":
    main()
