"""Exercise the installed CLI contract and headless Qt scene with isolated state."""
import json
import os
from pathlib import Path
import select
import struct
import subprocess
import sys
import tempfile
import time

app = Path(sys.argv[1]).resolve()
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", QT_SCALE_FACTOR="1")
env.pop("HYPRLAND_INSTANCE_SIGNATURE", None)
env.pop("NIRI_SOCKET", None)


def run(*args, success=True):
    p = subprocess.run([app, *args], capture_output=True, text=True, env=env, timeout=8)
    if success:
        assert p.returncode == 0, (args, p.returncode, p.stderr)
        assert "qrc:/qml/" not in p.stderr and "failed to load" not in p.stderr.lower(), p.stderr
        return p.stdout
    assert p.returncode > 0, (args, p.returncode, p.stderr)
    return p.stderr


def plugin_states():
    result = json.loads(run("--plugins"))
    assert result["error"] == "", result
    return {plugin["id"]: plugin["enabled"] for plugin in result["plugins"]}


def render(frame, *options):
    run(*options, "--render", frame)
    data = frame.read_bytes()
    assert data.startswith(b"\x89PNG") and len(data) > 20000
    width, height = struct.unpack(">II", data[16:24])
    assert width >= 800 and height >= 540
    return data


def await_line(proc, check):
    until = time.monotonic() + 3
    while time.monotonic() < until:
        if not select.select([proc.stdout], [], [], 0.25)[0]:
            continue
        line = proc.stdout.readline()
        assert line, "Widget stream terminated prematurely"
        record = json.loads(line)
        if check(record):
            return record
    raise TimeoutError("No matching stream update")


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    env.update(XDG_CONFIG_HOME=tmp, XDG_RUNTIME_DIR=tmp)
    settings = root / "luma" / "config.toml"
    assert not json.loads(run("--runtime-json"))["connected"]
    run("--check", success=False)
    assert not settings.exists()
    default = json.loads(run("--show"))
    run("--check")
    assert default["layout"] == "floating"
    run("--set", "gap=28", "--set", "radius=-1", success=False)
    assert json.loads(run("--show")) == default
    run("--plan", "0x0", success=False)
    run("--show", "--reset", success=False)
    assert "hyprland" in run("--windows", success=False).lower()
    assert "hyprland" in run("--window", "0x1:123:18000002", "--action", "left", success=False).lower()
    assert plugin_states()["desk-stats"] is False
    run("--enable-plugin", "desk-stats")
    assert plugin_states()["desk-stats"] is True
    run("--enable-plugin", "unknown-plugin", success=False)
    assert plugin_states()["desk-stats"] is True
    run("--disable-plugin", "desk-stats")
    assert plugin_states()["desk-stats"] is False
    assert json.loads(run("--show")) == default
    renders = set()
    for mode in ("classic", "floating", "tiling"):
        run("--set", f"layout={mode}", "--set", "accent=#276EF1")
        plan = json.loads(run("--plan", "1920x1080"))
        assert plan["files"]["w"] > 800 and plan["dock"]["h"] > 0
        renders.add(render(root / (mode + ".png")))
    for page in ("windows", "plugins"):
        renders.add(render(root / (page + ".png"), "--render-page", page))
    assert len(renders) == 5
    for mode in ("--watch", "--waybar"):
        proc = subprocess.Popen([app, mode], stdout=subprocess.PIPE, env=env, bufsize=0)
        try:
            if mode == "--waybar":
                await_line(proc, lambda j: j["class"] == "preview" and "text" in j)
            else:
                await_line(proc, lambda j: j["values"]["layout"] == "tiling")
                run("--set", "layout=classic", "--set", "animations=false")
                await_line(proc, lambda j: j["values"]["layout"] == "classic")
                run("--enable-plugin", "layout-label")
                state = await_line(proc, lambda j: j["plugins"])
                assert state["plugins"][0]["text"] == "classic · Preview" and not state["pluginError"]
                run("--disable-plugin", "layout-label")
                await_line(proc, lambda j: not j["plugins"])
                valid = settings.read_bytes()
                settings.write_text("gap = [")
                assert await_line(proc, lambda j: j["error"])["values"]["layout"] == "classic"
                run("--set", "layout=floating", success=False)
                assert settings.read_text() == "gap = ["
                settings.write_bytes(valid)
                await_line(proc, lambda j: not j["error"])
        finally:
            proc.terminate()
            proc.wait(timeout=2)
    assert json.loads(run("--reset")) == default
