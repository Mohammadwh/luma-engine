"""Probe the updated compositor in a private Weston, never the active login.

Run: python3 scripts/test-compositor-reload.py build-session/stage
"""
from pathlib import Path
import argparse
import os
import runpy
import shutil
import socket
import tempfile
import time
from unittest.mock import patch


def check(stage, runtime):
    helpers = runpy.run_path(str(Path(__file__).with_name("test-session.py")))
    client, wait_for = helpers["client"], helpers["wait_for"]
    program = stage / "bin/luma-compositor"
    with client("weston", "-B", "headless", "--renderer=gl", "--width=1672", "--height=941",
                "--shell=kiosk-shell.so", "--socket=host", "--idle-time=0", "--no-config",
                display="") as host:
        wait_for(lambda: (runtime / "host").is_socket(), "private Weston")
        with client(str(program), "--winit", display="host") as server, \
                socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as probe:
            probe.settimeout(3)
            probe.bind(str(runtime / "probe"))
            running = Path(f"/proc/{server.pid}/exe")

            def shell_socket(previous=None):
                if server.poll() is not None:
                    raise RuntimeError(f"compositor exited with {server.returncode}")
                return next((p for p in runtime.glob(f"luma-wayland-*-{server.pid}.sock.*")
                             if p.is_socket() and p.suffix != previous), None)

            def send(command):
                # The server rebinds its datagram socket on exec.
                if command == b"test-reload-compositor":
                    command += (time.monotonic_ns() // 1_000_000).to_bytes(8, "big")
                probe.sendto(command, str(control))
                return probe.recv(128)

            wait_for(shell_socket, "original shell")
            original = shell_socket()
            control = original.with_suffix("")
            wait_for(lambda: send(b"test-shell-ready") == b"1", "original taskbar")
            display = next(p.name for p in runtime.glob("wayland-*") if p.is_socket())
            assert running.samefile(program)
            with client(str(stage / "bin/luma-desktop"), "--files", display=display) as files:
                wait_for(lambda: send(b"report") == b"1 1", "mapped Files window")
                # Simulate the installed binary being replaced, without ever
                # writing to the original build or the user's desktop.
                newer = stage / "compositor.new"
                shutil.copy2(program, newer)
                newer.replace(program)
                assert not running.samefile(program)
                result = send(b"test-reload-compositor")
                assert result == b"windows", result
                assert send(b"report") == b"1 1" and files.poll() is None
                assert shell_socket() == original and not running.samefile(program)
                send(b"d2")
                wait_for(lambda: send(b"report") == b"2 0", "empty second workspace")
                assert send(b"test-reload-compositor") == b"windows"
                send(b"d1")
                wait_for(lambda: send(b"report") == b"1 1", "Files on first workspace")
                send(b"minimize")
                wait_for(lambda: send(b"report") == b"1 0", "minimized Files")
                assert send(b"test-reload-compositor") == b"windows"
                send(b"cycle")
                wait_for(lambda: send(b"report") == b"1 1", "restored Files")
                assert files.poll() is None and shell_socket() == original
                print("Refused restart with a visible, parked or minimized Files window")

            wait_for(lambda: send(b"report") == b"1 0", "Files window closed")
            assert send(b"test-reload-compositor" + bytes(8)) == b"busy"
            # A broken replacement must not take down a working desktop.
            program.rename(newer)
            assert send(b"test-reload-compositor") == b"unavailable"
            program.symlink_to(newer)
            assert send(b"test-reload-compositor") == b"unavailable"
            program.unlink()
            shutil.copy2("/usr/bin/true", program)
            assert send(b"test-reload-compositor") == b"unavailable"
            newer.replace(program)
            assert shell_socket() == original and send(b"test-shell-ready") == b"1"
            print("Missing, symlinked and incompatible replacements safely rejected")
            result = send(b"test-reload-compositor")
            assert result == b"ready", result
            wait_for(lambda: shell_socket(original.suffix), "replacement shell")
            replacement = shell_socket(original.suffix)
            control = replacement.with_suffix("")
            wait_for(lambda: send(b"test-shell-ready") == b"1", "replacement taskbar")
            assert running.samefile(program), "same PID must run the new binary"
            assert (running.parent / "comm").read_text().strip() == "luma-compositor"
            assert not original.exists(), "stale shell control socket"
            assert send(b"report") == b"1 0"
            send(b"settings")
            wait_for(lambda: send(b"report") == b"1 1", "Settings after re-exec")
            assert send(b"status")[1] & 2
            assert host.poll() is None and server.poll() is None
            print("New binary, unchanged compositor PID, new shell PID and working Settings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, nargs="?", default=Path("build-session/stage"))
    parser.add_argument("--xwayland", action="store_true", help="also check Xwayland starts twice")
    args = parser.parse_args()
    source = args.stage.resolve(strict=True)
    for name in ("bin/luma-compositor", "bin/luma-desktop", "share/luma/desktop/Bar.qml"):
        if not (source / name).is_file():
            parser.error(f"not a staged Luma session: missing {name}")
    with tempfile.TemporaryDirectory(prefix="luma-reload-", dir="/tmp") as tmp:
        runtime = Path(tmp)
        stage = runtime / "stage"
        shutil.copytree(source, stage)
        (runtime / "home").mkdir()
        env = dict(PATH=f"{stage}/bin:/usr/local/bin:/usr/bin:/bin", XDG_RUNTIME_DIR=tmp,
                   HOME=f"{tmp}/home", XDG_CONFIG_HOME=f"{tmp}/home/.config",
                   SHELL="/bin/sh", USER="luma-test", LANG="C.UTF-8", LUMA_PRIVATE_PREVIEW="1",
                   LUMA_XWAYLAND="1" if args.xwayland else "0", LIBGL_ALWAYS_SOFTWARE="1", QT_QUICK_BACKEND="software",
                   DBUS_SESSION_BUS_ADDRESS=f"unix:path={tmp}/no-bus",
                   DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={tmp}/no-system-bus")
        try:
            with patch.dict(os.environ, env, clear=True):
                check(stage, runtime)
                if args.xwayland:
                    assert (runtime / "server.log").read_text(errors="replace").count("Xwayland ready") >= 2
                    print("Xwayland started before and after the compositor restart")
        except Exception:
            log = runtime / "server.log"
            if log.is_file():
                print(log.read_text(errors="replace")[-2300:])
            raise
