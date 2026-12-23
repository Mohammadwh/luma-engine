"""Exercise real xdg-shell clients on an isolated nested Luma display."""
from contextlib import contextmanager
from pathlib import Path
import json
import os
import shutil
import socket
import stat
import struct
import subprocess
import time
import zlib

runtime = Path(os.environ["XDG_RUNTIME_DIR"])
log = runtime / "server.log"


def wait_for(predicate, title):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.09)
    raise RuntimeError("Timed out waiting for " + title)


def check_screenshot(folder):
    # The encoder writes asynchronously. Seeing a new file does not mean it is complete.
    end = b"\0\0\0\0IEND\xaeB\x60\x82"
    wait_for(lambda: any(p.read_bytes().endswith(end) for p in folder.glob("*.png")),
             "completed screenshot")
    path, = folder.glob("*.png")
    assert stat.S_IMODE(path.stat().st_mode) == 0o600
    data = path.read_bytes()
    assert data.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR") and data.endswith(end)
    assert struct.unpack_from(">IIBBBBB", data, 16) == (1672, 941, 8, 6, 0, 0, 0)
    offset = 8
    compressed = bytearray()
    while offset < len(data):
        length, kind = struct.unpack_from(">I4s", data, offset)
        crc = offset + 8 + length
        assert zlib.crc32(data[offset + 4:crc]) == struct.unpack_from(">I", data, crc)[0]
        if kind == b"IDAT":
            compressed.extend(data[offset + 8:crc])
        offset = crc + 4
    assert len(zlib.decompress(compressed)) == (1672 * 4 + 1) * 941
    print("Screenshot · completed 1672×941 RGBA PNG, mode 0600")
    return data


@contextmanager
def client(*args, display):
    with log.open("ab") as out:
        process = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=out, stderr=out,
                                   env=dict(os.environ, WAYLAND_DISPLAY=display))
        try:
            yield process
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def check_snip(server, display):
    # Match current_exe().with_file_name() after an upgrade. Only send generated
    # pixels to the picker on the isolated compositor, never to the host.
    picker = Path(f"/proc/{server.pid}/exe").readlink().with_name("luma-desktop")
    trace = runtime / "snip-wayland.log"
    with trace.open("wb") as errors, (runtime / "frame.raw").open("w+b") as frame:
        frame.write(bytes((30, 45, 70, 255)) * (320 * 180))
        frame.seek(0)
        env = dict(os.environ, WAYLAND_DISPLAY=display, QT_QPA_PLATFORM="wayland", WAYLAND_DEBUG="client")
        with subprocess.Popen([picker, "--snip", "320", "180", "nested"], env=env,
                              stdin=frame, stdout=subprocess.PIPE, stderr=errors) as process:
            try:
                def mapped():
                    if process.poll() is not None:
                        raise RuntimeError(f"Snip exited early: {process.returncode}")
                    data = trace.read_bytes()
                    return b"luma-snip" in data and b".attach(wl_buffer" in data
                wait_for(mapped, "Snip overlay with a rendered frame")
            finally:
                if process.poll() is None:
                    process.terminate()
            print("Snip · picker launched and rendered on the nested output")


def test():
    if Path.home() != runtime / "home" or os.getenv("LUMA_PRIVATE_PREVIEW") != "1":
        raise RuntimeError("Run scripts/test-session.sh to create an isolated test environment")
    pictures = Path.home() / "Pictures"
    pictures.mkdir()
    sample = pictures / "تصویر #1.png"
    # Use an actual image and a local path with non-ASCII and reserved characters.
    wallpaper = Path(os.environ["PATH"].split(":")[0]).parent / "share/luma/desktop/wallpaper.png"
    sample.write_bytes(wallpaper.read_bytes())
    with client("weston", "-B", "headless", "--renderer=gl", "--width=1672", "--height=941",
                "--shell=kiosk-shell.so", "--socket=host", "--idle-time=0", "--no-config",
                display="") as host:
        wait_for(lambda: (runtime / "host").is_socket(), "headless output")
        with client("luma-compositor", "--winit", display="host") as server:
            wait_for(lambda: list(runtime.glob("luma-wayland-*.sock.*")), "shell control channel")
            path = next(runtime.glob("luma-wayland-*.sock"))
            display = next(p.name for p in runtime.glob("wayland-*") if p.is_socket())
            with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as ctl:
                ctl.settimeout(2)
                ctl.bind(str(runtime / "probe"))
                ctl.connect(str(path))

                def send(message):
                    ctl.send(message.encode())
                    return ctl.recv(128).decode()

                def tasks():
                    ctl.send(b"test-tasks")
                    data = ctl.recv(32768)
                    assert data[:1] == b"T"
                    i = 1
                    result = {}
                    while i < len(data):
                        key, flags = data[i:i+4], data[i+4]
                        i += 5
                        app = data[i+1:i+1+data[i]].decode()
                        i += 1 + data[i]
                        i += 1 + data[i]  # title
                        result[app] = (key, flags)
                    assert i == len(data)
                    return result

                def expect(desk, count):
                    expected = f"{desk} {count}"
                    wait_for(lambda: send("report") == expected, "desk and mapped windows " + expected)
                    print(f"Desk {desk} · {count} mapped windows")

                expect(1, 0)
                subprocess.run(["python3",str(Path(__file__).with_name("test-terminal.py"))],
                               env=dict(os.environ,WAYLAND_DISPLAY=display),check=True,timeout=50)
                expect(1, 0)
                # Status is a binary packet: workspace, visible built-ins, XKB group.
                assert send("status") == "1\x00\x00"
                assert send("layout") == "1\x00\x01"
                assert send("status") == "1\x00\x01"
                assert send("layout") == "1\x00\x00"
                print("Input layout · EN → FA → EN")
                send("files")
                expect(1, 1)
                wait_for(lambda: tasks()["luma-files"][1] & 2, "Files focus")
                assert send("layout")[-1] == "\x01"
                time.sleep(0.15)
                send("settings")
                expect(1, 2)
                wait_for(lambda: send("status")[-1] == "\x00", "Settings English layout")
                # Exercise the real child lifecycle with two live clients.
                before = {name: data[0] for name, data in tasks().items()}
                shell = next(runtime.glob("luma-wayland-*.sock.*"))
                health = send("health")
                send("test-shell-restart")
                wait_for(lambda: not shell.exists() and list(runtime.glob("luma-wayland-*.sock.*")),
                         "a replacement desktop shell")
                wait_for(lambda: send("test-shell-ready") == "1", "restored taskbar and work area")
                wait_for(lambda: send("health") == health, "restart without a crash incident")
                expect(1, 2)
                assert {name: data[0] for name, data in tasks().items()} == before
                assert server.poll() is None
                print("Shell restart · same compositor, workspace and two window IDs")
                # Use the mirrored 35/65 layout. Merely offering another
                # window must not move it or transfer keyboard focus.
                send("test-snap-assist")
                assert tasks()["luma-settings"][1] & 2
                def frames():
                    return sorted(tuple(map(int, token.split(":"))) for token in send("test-snap-frame").split())
                wait_for(lambda: (0, 585) in frames(), "first Snap Assist zone")
                send("test-snap-fill")
                wait_for(lambda: frames() == [(0, 585), (585, 1087)], "both snapped windows")
                assert tasks()["luma-files"][1] & 2
                print("Snap Assist · Settings and Files share the work area 35/65")
                wait_for(lambda: send("status")[-1] == "\x01", "Files Persian layout")
                assert send("layout")[-1] == "\x00"
                print("Smart Language · separate layouts remembered for Files and Settings")
                if shutil.which("wl-copy") and shutil.which("wl-paste"):
                    # This test runs only against the private nested compositor.
                    clip_env = dict(os.environ, WAYLAND_DISPLAY=display)
                    def read_text(*args):
                        return subprocess.run(["wl-paste", "-n", *args], env=clip_env,
                                              capture_output=True, timeout=3).stdout
                    with client("wl-copy", "--foreground", "--primary", "--type",
                                "text/plain", "sghl", display=display):
                        wait_for(lambda: read_text("--primary") == b"sghl", "test selection")
                        wait_for(lambda: tasks()["luma-files"][1] & 2, "Files selection target")
                        send("test-layout-fix")
                        wait_for(lambda: read_text() == "سلام".encode(), "fixed Persian text")
                        print("Keyboard correction · PRIMARY selection sghl → سلام")
                # The private shell saves a real profile. Park its clients on
                # an inactive desktop, then restore both in a single action.
                profiles = Path(os.environ["XDG_CONFIG_HOME"]) / "luma/workspace-profiles.json"
                send("test-profile-save")
                wait_for(profiles.exists, "Workspace profile saved")
                saved = json.loads(profiles.read_text())["profiles"][0]
                assert saved["name"] == "Nested test" and saved["desk"] == 1
                assert sorted(w["app"] for w in saved["windows"]) == ["luma-files", "luma-settings"]
                assert all(set(w) == {"app", "placement"} for w in saved["windows"])
                assert stat.S_IMODE(profiles.stat().st_mode) == 0o600
                time.sleep(0.15)
                send("d2")
                expect(2, 0)
                send("test-profile-restore")
                expect(1, 2)
                wait_for(lambda: frames() == [(0, 585), (585, 1087)], "saved workspace positions")
                print("Workspace profiles · two windows, desktop, size and position restored")
                send("settings")
                before = tasks()
                assert before["luma-settings"][1] & 2
                send("test-tab")
                assert tasks() == before
                send("test-cancel")
                assert tasks() == before
                send("test-reverse")
                send("test-commit")
                assert tasks()["luma-files"][1] & 2
                for expected, flags in [(1, 1), (2, 2)]:
                    ctl.send(b"W" + before["luma-files"][0])
                    ctl.recv(128)
                    expect(1, expected)
                    assert tasks()["luma-files"][1] == flags
                for _ in range(3):
                    send("desktop")
                    expect(1, 0)
                    send("desktop")
                    expect(1, 2)
                send("overview")
                send("test-cancel")
                send("settings")
                assert tasks()["luma-settings"][1] & 2
                print("Taskbar · minimize, restore, show desktop and switcher cancel/commit passed")
                send("minimize")
                expect(1, 1)
                send("settings")
                expect(1, 2)
                send("d2")
                expect(2, 0)
                with client("weston-terminal", display=display):
                    expect(2, 1)
                    send("d1")
                    expect(1, 2)
                    send("d2")
                    expect(2, 1)
                expect(2, 0)
                if shutil.which("kitty"):
                    # Exercise the oversized first map without the user's config or login shell.
                    with client("kitty", "--config", "NONE", "-o", "linux_display_server=wayland",
                                "-o", "confirm_os_window_close=0", "-o", "remember_window_size=no",
                                "-o", "initial_window_width=1920", "-o", "initial_window_height=1016",
                                "/usr/bin/sleep", "30", display=display) as terminal:
                        expect(2, 1)
                        send("minimize")
                        expect(2, 0)
                        send("cycle")
                        expect(2, 1)
                        assert terminal.poll() is None
                    expect(2, 0)
                    print("Kitty · oversized launch, minimize and restore")
                    # Exercise the real shell preference watcher and fullscreen protocol.
                    # New motion styles must survive every temporary override.
                    prefs = Path(os.environ["XDG_CONFIG_HOME"]) / "luma/appearance.json"
                    previous = prefs.read_bytes() if prefs.exists() else None
                    def game_mode(policy):
                        prefs.with_suffix(".tmp").write_text(json.dumps(dict(
                            gameMode=policy, animations=True, liquidGlass=True, cursorMode=2,
                            barFinish=3, windowOpen=7, windowClose=8)))
                        prefs.with_suffix(".tmp").replace(prefs)
                    def normal():
                        return send("test-effects") == "1 1 2 3 7 8"
                    def playing():
                        return send("test-effects") == "0 0 0 0 7 8"
                    try:
                        game_mode(2)
                        wait_for(playing, "Game Mode forced on")
                        game_mode(1)
                        wait_for(normal, "Game Mode standby")
                        with client("kitty", "--config", "NONE", "-o", "linux_display_server=wayland",
                                    "--start-as=fullscreen", "/usr/bin/sleep", "30", display=display):
                            expect(2, 1)
                            wait_for(playing, "automatic Game Mode")
                        expect(2, 0)
                        wait_for(normal, "restoring desktop effects after fullscreen")
                        print("Game Mode · manual, fullscreen, automatic restore, Lift and Focus")
                    finally:
                        if previous is not None:
                            prefs.write_bytes(previous)
                        else:
                            prefs.unlink(missing_ok=True)
                else:
                    print("Kitty unavailable · skipped oversized terminal check")
                send("d1")
                expect(1, 2)
                # Only toggle the power menu. No session or system action is requested.
                for panel in ("launcher", "quick", "power"):
                    for _ in range(2):
                        send(panel)
                        time.sleep(0.65)
                expect(1, 2)
                check_snip(server, display)
                send("test-print")
                image = check_screenshot(pictures / "Screenshots")
                if shutil.which("wl-paste"):
                    def paste_png():
                        result = subprocess.run(
                            ["wl-paste", "--no-newline", "--type", "image/png"],
                            env=dict(os.environ, WAYLAND_DISPLAY=display),
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=4)
                        return result.returncode == 0 and result.stdout == image
                    wait_for(paste_png, "screenshot clipboard bytes")
                    assert paste_png(), "A second paste should return the same image"
                    print("Clipboard · exact PNG bytes available twice on the nested display")
                expect(1, 2)
                send("photos")
                expect(1, 3)
                assert send("status") == "1\x07\x00"
                send("minimize")
                expect(1, 2)
                assert send("status") == "1\x03\x00"
                send("photos")
                expect(1, 3)
                send("photos")
                time.sleep(0.5)
                expect(1, 3)
                assert send("status") == "1\x07\x00"
                with client("luma-desktop", "--photos", str(sample), display=display) as viewer:
                    expect(1, 4)
                    time.sleep(0.4)
                    assert viewer.poll() is None
                expect(1, 3)
                print("Photos · open, minimize, restore, reuse and direct image launch")
                assert host.poll() is None and server.poll() is None
                output = log.read_text(errors="replace")
                for problem in ("TypeError:", "ReferenceError:", "failed to load component",
                                "panicked at", "Binding loop", "Cannot open:", "Cannot assign", "is not a type", "eglQuerySurface: EGL_BAD_SURFACE"):
                    if problem in output:
                        raise RuntimeError("Unexpected diagnostic " + problem)
                print("Luma session test passed")


if __name__ == "__main__":
    try:
        test()
    except Exception:
        print(log.read_text(errors="replace")[-2200:])
        raise
