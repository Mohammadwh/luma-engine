"""Check the real layer geometry on a private nested desktop, without invoking power actions."""
import argparse
import os
from pathlib import Path
import re
import runpy
import socket
import tempfile
from unittest.mock import patch


def check(stage, runtime):
    helpers = runpy.run_path(str(Path(__file__).with_name("test-session.py")))
    client, wait_for, log = (helpers[key] for key in ("client", "wait_for", "log"))
    full = (1672, 941)
    with client("weston", "-B", "headless", "--renderer=gl", "--width=1672", "--height=941",
                "--shell=kiosk-shell.so", "--socket=host", "--idle-time=0", "--no-config", display=""):
        wait_for(lambda: (runtime / "host").is_socket(), "private Weston")
        with patch.dict(os.environ, WAYLAND_DEBUG="client"), \
                client(str(stage / "bin/luma-compositor"), "--winit", display="host") as server, \
                socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as probe:
            probe.settimeout(3)
            probe.bind(str(runtime / "probe"))
            pattern = f"luma-wayland-*-{server.pid}.sock"
            wait_for(lambda: list(runtime.glob(pattern + ".*")), "private shell")
            probe.connect(str(next(runtime.glob(pattern))))

            def send(command):
                probe.send(command)
                return probe.recv(128)

            wait_for(lambda: send(b"test-shell-ready") == b"1", "taskbar with reserved space")
            # Wayland uses # or @ before object numbers depending on the library version.
            def geometry():
                trace = log.read_text(errors="replace")
                ids = re.findall(r'get_layer_surface\(new id (zwlr_layer_surface_v1[#@]\d+),[^\n]*"luma-overlay"', trace)
                if not ids:
                    return None
                events = re.findall(re.escape(ids[-1]) + r'\.configure\(\d+,\s*(\d+),\s*(\d+)\)', trace)
                return tuple(map(int, events[-1])) if events else None

            # Opening the power panel from Start changes an already mapped menu.
            send(b"launcher")
            wait_for(lambda: (g := geometry()) and g[0] == full[0] and 0 < g[1] < full[1], "work area")
            work = geometry()
            for command, size in [(b"power", full), (b"launcher", work)]:
                send(command)
                wait_for(lambda: geometry() == size, f"{command!r} overlay {size}")
            # Dismiss Start first, so the power panel now starts on a fresh layer.
            marker = log.stat().st_size
            send(b"launcher")
            wait_for(lambda: re.search(rb"zwlr_layer_surface_v1[#@]\d+\.destroy\(", log.read_bytes()[marker:]),
                     "dismissed Start")
            send(b"power")
            wait_for(lambda: geometry() == full, "direct power overlay")
            send(b"power")
            assert server.poll() is None
            print(f"Start {work}, power {full}, Start {work}, fresh power {full}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, nargs="?", default=Path("build-session/stage"))
    stage = parser.parse_args().stage.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="luma-power-", dir="/tmp") as tmp:
        runtime = Path(tmp)
        (runtime / "home").mkdir()
        env = dict(PATH=f"{stage}/bin:/usr/local/bin:/usr/bin:/bin", XDG_RUNTIME_DIR=tmp,
                   HOME=f"{tmp}/home", XDG_CONFIG_HOME=f"{tmp}/home/.config",
                   SHELL="/bin/sh", USER="luma-test", LANG="C.UTF-8", LUMA_PRIVATE_PREVIEW="1",
                   LUMA_XWAYLAND="0", LIBGL_ALWAYS_SOFTWARE="1", QT_QUICK_BACKEND="software",
                   DBUS_SESSION_BUS_ADDRESS=f"unix:path={tmp}/no-bus",
                   DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={tmp}/no-system-bus")
        with patch.dict(os.environ, env, clear=True):
            try:
                check(stage, runtime)
            except Exception:
                trace = (runtime / "server.log").read_text(errors="replace")
                print("\n".join(line for line in trace.splitlines() if "zwlr_layer_surface_v1" in line)[-2400:])
                raise
