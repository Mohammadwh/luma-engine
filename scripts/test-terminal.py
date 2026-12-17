"""Verify real VTE tabs and the offline logo in an isolated Weston test home."""
import os
from pathlib import Path
import runpy
import shutil
import time

assert os.getenv("LUMA_PRIVATE_PREVIEW") == "1"
home = Path.home()
assert home == Path(os.environ["XDG_RUNTIME_DIR"]) / "home"
assert not (home / ".config/fastfetch").exists()
os.environ["GDK_BACKEND"] = "wayland"
os.environ["SHELL"] = "/bin/bash"
app = runpy.run_path(shutil.which("luma-terminal"),run_name="terminal_test")
Gtk, Vte = app["Gtk"], app["Vte"]
win = app["Window"]()


def wait(predicate, name):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        while Gtk.events_pending():
            Gtk.main_iteration_do(False)
        if predicate():
            return
        time.sleep(.025)
    raise RuntimeError("Terminal test timed out: " + name)


def check(page):
    layer = page.term.get_parent()
    assert layer.env, "No local logo loaded"
    wait(lambda: page.pid and layer.image.get_mapped(), "Fastfetch picture")
    assert layer.image.get_pixbuf().get_width() > 32
    assert "⠀⠀" in page.term.get_text_format(Vte.Format.TEXT)
    assert Path("/proc/%d/exe" % page.pid).resolve().name == "bash"


one = win.active()
check(one)
target = home / "Projects" / "Example"
one.term.feed_child(b'cd "$HOME/Projects/Example"\n')
wait(lambda: Path("/proc/%d/cwd" % one.pid).resolve() == target, "working directory")
win.plus.clicked()
two = win.active()
assert two != one and win.book.get_n_pages() == 2
check(two)
assert two.path == str(target)
two.term.feed_child(b"clear\n")
wait(lambda: not two.term.get_parent().image.get_visible(), "clear image")
two.term.feed_child(b"exit\n")
wait(lambda: win.book.get_n_pages() == 1 and win.active() == one, "close tab")
assert one.term.get_parent().image.get_visible()
print("Graphical tabs, separate shells, current directory and local logo passed.")
