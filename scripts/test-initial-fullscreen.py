"""Test pre-map xdg fullscreen on a private Luma display, with a docked taskbar."""
import argparse
import os
from pathlib import Path
import runpy
import socket
import subprocess
import tempfile
from unittest.mock import patch
import zlib


def build(runtime):
    xml = "/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml"
    for kind, filename in (("client-header", "xdg-shell-client-protocol.h"), ("private-code", "xdg-shell.c")):
        subprocess.run(["wayland-scanner", kind, xml, filename], cwd=runtime, check=True)
    src = Path(__file__).resolve().with_name("initial-fullscreen-client.c")
    probe = runtime / "fullscreen"
    subprocess.run(["cc", "-std=c11", "-I.", src, "xdg-shell.c", "-lwayland-client", "-o", probe],
                   cwd=runtime, check=True)
    return probe


def check_edges(png):
    # The fixture paints a solid magenta XRGB buffer. Decode the first column
    # only: the PNG filters have no left-hand neighbour at x=0.
    pos, compressed = 8, bytearray()
    while pos < len(png):
        size = int.from_bytes(png[pos:pos+4], "big")
        if png[pos+4:pos+8] == b"IDAT":
            compressed.extend(png[pos+8:pos+8+size])
        pos += size + 12
    raw = zlib.decompress(compressed)
    up = bytes(4)
    for y in range(941):
        p = y * (1672 * 4 + 1)
        mode = raw[p]
        assert mode <= 4
        up = bytes((value + (0 if mode < 2 else prior // 2 if mode == 3 else prior)) % 256
                   for value, prior in zip(raw[p+1:p+5], up))
        assert all(abs(a - b) <= 2 for a, b in zip(up, (192, 64, 192, 255))), (y, list(up))


def check(stage, runtime):
    helpers = runpy.run_path(str(Path(__file__).with_name("test-session.py")))
    client, wait_for = helpers["client"], helpers["wait_for"]
    fixture = build(runtime)
    full = (1672, 941)
    with client("weston", "-B", "headless", "--renderer=gl", "--width=1672", "--height=941",
                "--shell=kiosk-shell.so", "--socket=host", "--idle-time=0", "--no-config", display=""):
        wait_for(lambda: (runtime / "host").is_socket(), "private Weston")
        with client(str(stage / "bin/luma-compositor"), "--winit", display="host") as server, \
                socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as probe:
            probe.settimeout(3)
            probe.bind(str(runtime / "probe"))
            pattern = f"luma-wayland-*-{server.pid}.sock"
            wait_for(lambda: list(runtime.glob(pattern + ".*")), "private shell")
            probe.connect(str(next(runtime.glob(pattern))))
            display = next(p.name for p in runtime.glob("wayland-*") if p.is_socket())

            def send(command):
                probe.send(command)
                return probe.recv(128)

            wait_for(lambda: send(b"test-shell-ready") == b"1", "taskbar with reserved space")
            for mode in ("implicit", "explicit", "cancel"):
                with subprocess.Popen([fixture, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      env=dict(os.environ, WAYLAND_DISPLAY=display)) as child:
                    def state(cmd=b""):
                        if cmd:
                            child.stdin.write(cmd)
                            child.stdin.flush()
                        line = child.stdout.readline()
                        assert line, (mode, cmd, child.poll())
                        return tuple(map(int, line.split()))

                    first = state()
                    wait_for(lambda: send(b"report") == b"1 1", "one mapped client")
                    if mode == "cancel":
                        assert first[2:] == (0, 0), first
                    else:
                        assert first == full + (1, 0), (mode, first)
                        if mode == "implicit":
                            send(b"test-print")
                            check_edges(helpers["check_screenshot"](Path.home() / "Pictures/Screenshots"))
                        restored = state(b"u")
                        assert restored[2:] == (0, 0) and restored[1] < full[1], restored
                    maximized = state(b"m")
                    assert maximized[0] == full[0] and 0 < maximized[1] < full[1], maximized
                    assert maximized[2:] == (0, 1), maximized
                    assert state(b"f")[:3] == full + (1,)
                    again = state(b"u")
                    assert again == maximized, again
                    # A media viewer may update its eventual window state
                    # before leaving fullscreen, in either direction.
                    assert state(b"f")[:3] == full + (1,)
                    assert state(b"n") == full + (1, 0)
                    normal = state(b"u")
                    assert normal == (600, 420, 0, 0), normal
                    assert state(b"f") == full + (1, 0)
                    assert state(b"m") == full + (1, 1)
                    assert state(b"u") == maximized
                    assert state(b"n") == normal
                    if mode == "cancel":
                        config = Path.home() / ".config/luma/appearance.json"
                        config.parent.mkdir(parents=True, exist_ok=True)
                        config.write_text('{"barAutoHide":1,"barHeight":59}')
                        state(b"m")
                        wait_for(lambda: state(b"r") == full + (0, 1), "maximized without reserved strip")
                        assert state(b"f") == full + (1, 1)
                        assert state(b"u") == full + (0, 1)
                        config.write_text('{"barAutoHide":0,"barHeight":59}')
                        expected = (full[0], full[1] - 59, 0, 1)
                        wait_for(lambda: state(b"r") == expected, "re-enable reserved strip")
                        print("Maximize: auto-hide uses full height, docked bar reserves 59 rows")
                    child.stdin.write(b"q")
                    child.stdin.flush()
                    assert child.wait(timeout=3) == 0
                    print(f"{mode}: first {first}, maximized {maximized}, after fullscreen {again}")
                wait_for(lambda: send(b"report") == b"1 0", "client closed")
            assert server.poll() is None


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, nargs="?", default=Path("build-session/stage"))
    stage = parser.parse_args().stage.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="luma-fullscreen-", dir="/tmp") as tmp:
        runtime = Path(tmp)
        (runtime / "home/Pictures").mkdir(parents=True)
        env = dict(PATH=f"{stage}/bin:/usr/local/bin:/usr/bin:/bin", XDG_RUNTIME_DIR=tmp,
                   HOME=f"{tmp}/home", XDG_CONFIG_HOME=f"{tmp}/home/.config",
                   SHELL="/bin/sh", USER="luma-test", LANG="C.UTF-8", LUMA_PRIVATE_PREVIEW="1",
                   LUMA_XWAYLAND="0", LIBGL_ALWAYS_SOFTWARE="1", QT_QUICK_BACKEND="software",
                   DBUS_SESSION_BUS_ADDRESS=f"unix:path={tmp}/no-bus",
                   DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={tmp}/no-system-bus")
        with patch.dict(os.environ, env, clear=True):
            check(stage, runtime)
