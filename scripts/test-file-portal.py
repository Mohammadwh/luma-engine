#!/usr/bin/env python3
"""Exercise the staged Luma chooser on its own bus, with offscreen Qt windows.

Run python3 scripts/test-file-portal.py build-session/stage from the repository.
Requires dbus-run-session, dbus-python and PyGObject. No display or login needed.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time

SERVICE = "org.freedesktop.impl.portal.desktop.luma"
FRONTEND = "org.freedesktop.portal.Desktop"
DESKTOP = "/org/freedesktop/portal/desktop"
CHOOSER = "org.freedesktop.impl.portal.FileChooser"
REQUEST = "org.freedesktop.impl.portal.Request"
APP = "org.telegram.desktop"


def exercise(executable):
    runtime = Path(os.environ["XDG_RUNTIME_DIR"])
    address = os.environ["DBUS_SESSION_BUS_ADDRESS"]
    if (Path.home() != runtime / "home" or not runtime.name.startswith("luma-portal-")
            or address.split(",")[0] != f"unix:path={runtime}/bus" or ";" in address):
        raise RuntimeError("An isolated test bus is required")
    import dbus
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib

    DBusGMainLoop(set_as_default=True)
    bus = dbus.bus.BusConnection(address)
    other = dbus.bus.BusConnection(address)
    sender = bus.get_unique_name()[1:].replace(".", "_")
    context = GLib.MainContext.default()
    replies = {}

    def wait_for(predicate, label):
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            while context.pending():
                context.iteration(False)
            if server.poll() is not None:
                raise RuntimeError(f"Chooser exited with {server.returncode} while waiting for {label}")
            if predicate():
                return
            time.sleep(0.02)
        raise TimeoutError(f"Timed out waiting for {label}, replies {replies!r}")

    def handle(token):
        return f"{DESKTOP}/request/{sender}/{token}"

    def exported(token):
        try:
            xml = bus.call_blocking(SERVICE, handle(token), dbus.INTROSPECTABLE_IFACE,
                                    "Introspect", "", (), timeout=3)
            return REQUEST in xml and "Close" in xml
        except dbus.DBusException as exc:
            if exc.get_dbus_name() not in ("org.freedesktop.DBus.Error.UnknownObject",
                                           "org.freedesktop.DBus.Error.UnknownMethod"):
                raise
            return False

    def reject(connection, token):
        try:
            result = connection.call_blocking(SERVICE, DESKTOP, CHOOSER, "OpenFile",
                                              "osssa{sv}", (handle(token), APP, "", "Open", {}),
                                              timeout=3)
        except dbus.DBusException as exc:
            if exc.get_dbus_name() != "org.freedesktop.DBus.Error.AccessDenied":
                raise
        else:
            assert result == (2, {}), result
        assert not exported(token)

    def begin(token, method, **options):
        bus.call_async(SERVICE, DESKTOP, CHOOSER, method, "osssa{sv}",
                       (handle(token), APP, "", "Choose files", options),
                       lambda code, results: replies.update({token: (code, results)}),
                       lambda exc: replies.update({token: exc}), timeout=30)
        wait_for(lambda: token in replies or exported(token), f"{method} request {token}")
        assert token not in replies, replies[token]

    def cancel(token):
        bus.call_blocking(SERVICE, handle(token), REQUEST, "Close", "", (), timeout=3)
        wait_for(lambda: token in replies, f"{token} cancellation")
        assert replies[token] == (1, {}), replies[token]
        wait_for(lambda: not exported(token), f"{token} removal")

    def encoded(path):
        return dbus.ByteArray(os.fsencode(path) + b"\0")

    folder = Path.home() / "Downloads"
    folder.mkdir()
    sample = folder / "نمونه #50 %.txt"
    sample.write_text("Private picker test\n", encoding="utf-8")
    documents = dbus.Struct(("Documents", dbus.Array([(0, "*.txt"), (1, "application/pdf")],
                                                     signature="(us)")), signature="sa(us)")
    filters = dbus.Array([documents, ("All files", [(0, "*")])], signature="(sa(us))")
    choices = dbus.Array([("compress", "Compress", [], "true"),
                          ("quality", "Quality", [("normal", "Normal"), ("high", "High")], "normal")],
                         signature="(ssa(ss)s)")
    server = subprocess.Popen([executable], stdin=subprocess.DEVNULL)
    try:
        wait_for(lambda: bus.name_has_owner(SERVICE), "backend registration")
        reject(other, "no_owner")
        if bus.request_name(FRONTEND, dbus.bus.NAME_FLAG_DO_NOT_QUEUE) != dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER:
            raise RuntimeError("Cannot claim the private portal frontend")
        reject(other, "wrong_owner")
        print("File chooser · only the private portal owner can open a dialog")

        begin("attach", "OpenFile", multiple=True, modal=True, accept_label="_Open",
              current_folder=encoded(folder), filters=filters, current_filter=documents, choices=choices)
        begin("dirs", "OpenFile", directory=True, multiple=True, current_folder=encoded(folder))
        cancel("dirs")
        assert exported("attach") and "attach" not in replies
        cancel("attach")
        print("OpenFile · typed filters, choices and independent multiple file and directory requests")

        begin("save", "SaveFile", current_file=encoded(sample), current_name=sample.name,
              current_folder=encoded(folder), filters=filters, choices=choices)
        cancel("save")
        begin("batch", "SaveFiles", current_folder=encoded(folder),
              files=dbus.Array([encoded(sample.name), encoded("second.txt")], signature="ay"))
        cancel("batch")
        assert list(folder.iterdir()) == [sample] and sample.read_bytes() == b"Private picker test\n"
        print("SaveFile and SaveFiles · cancellation leaves files intact")

        begin("pending_one", "OpenFile")
        begin("pending_two", "SaveFile", current_name="sample.png")
        bus.release_name(FRONTEND)
        wait_for(lambda: not exported("pending_one") and not exported("pending_two"),
                 "pending request removal on frontend loss")
        print("File chooser · frontend loss closes pending requests")
    finally:
        if server.poll() is None:
            server.terminate()
            try:
                server.wait(timeout=3)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait()
        other.close()
        bus.close()


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--private":
        exercise(sys.argv[2])
        return
    if len(sys.argv) > 2:
        raise SystemExit(f"Usage: {sys.argv[0]} [stage]")
    stage = Path(sys.argv[1] if len(sys.argv) == 2 else "build-session/stage")
    executable = (stage / "bin/luma-file-chooser").resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="luma-portal-", dir="/tmp") as tmp:
        root = Path(tmp)
        home = root / "home"
        home.mkdir()
        # No service activation directories. Neither a system portal nor a
        # preinstalled Luma service may satisfy the checks in place of this build.
        config = root / "bus.conf"
        config.write_text(f"""<busconfig>
          <type>session</type><auth>EXTERNAL</auth><listen>unix:path={root}/bus</listen>
          <policy context="default">
            <allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/>
          </policy>
        </busconfig>""", encoding="utf-8")
        env = dict(PATH="/usr/local/bin:/usr/bin:/bin", HOME=str(home), XDG_RUNTIME_DIR=tmp,
                   XDG_CONFIG_HOME=str(home / ".config"), XDG_CURRENT_DESKTOP="Luma",
                   QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software",
                   QT_FORCE_STDERR_LOGGING="1", LANG="C.UTF-8")
        result = subprocess.run(["dbus-run-session", f"--config-file={config}", "--",
                                 sys.executable, str(Path(__file__).resolve()), "--private",
                                 str(executable)], env=env)
        raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()
