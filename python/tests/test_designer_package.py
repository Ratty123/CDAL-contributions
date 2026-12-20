"""The portable kit must reject mismatched build inputs before running them."""
import importlib.util
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "tools/package-designer.py"
SPEC = importlib.util.spec_from_file_location("designer_package", SCRIPT)
kit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(kit)


def put(path, content=b"test"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def test_portable_kit_checks_the_pair_and_bundled_tools(tmp_path, monkeypatch):
    monkeypatch.setattr(kit, "ROOT", tmp_path)
    resources = tmp_path / "studio/app/src-tauri/resources"
    bins = resources / "bsx/bin"
    build = tmp_path / "build"
    lua = build / "bsx/lua/Release"
    overlay = build / "bsx/overlay/Release"
    target = tmp_path / "target"
    dest = tmp_path / "new kit"

    for tool in (target / "release/cdal-studio.exe", lua / "bsx-lua-run.exe",
                 overlay / "bsx-overlay-snap.exe", overlay / "bsx-overlay-snap-LICENSE.txt"):
        put(tool)
        put(bins / tool.name)
    put(lua / "BSX.Lua.dll", b"ui_panels")
    put(overlay / "BSX.Overlay.dll", b"BSX.UiSkin/1")
    put(bins / "bsx-lua-run.exe", b"stale")
    with pytest.raises(ValueError, match="Stale Companion resource"):
        kit.assemble(dest, build, target, "a" * 40)
    put(bins / "bsx-lua-run.exe")
    with pytest.raises(ValueError, match="BSX.Lua.dll"):
        kit.assemble(dest, build, target, "a" * 40)
    put(lua / "BSX.Lua.dll", b"ui_skin_push ui_panels BSX.UiSkin/1")
    put(overlay / "BSX.Overlay.dll", b"old")
    with pytest.raises(ValueError, match="BSX.Overlay.dll"):
        kit.assemble(dest, build, target, "a" * 40)
    assert not dest.exists()


def test_checksums_are_relative_and_detect_extra_files(tmp_path):
    put(tmp_path / "app/bin/cli.exe")
    before = kit.inventory(tmp_path)
    assert before.endswith("  app/bin/cli.exe\n")
    assert str(tmp_path) not in before
    put(tmp_path / kit.MANIFEST, before.encode())
    assert kit.inventory(tmp_path) == before
    put(tmp_path / "MCP.json")
    assert kit.inventory(tmp_path) != before
