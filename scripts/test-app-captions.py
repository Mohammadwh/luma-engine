#!/usr/bin/env python3
"""Isolate all caption writes in a temporary user's application profiles."""
import argparse
import os
from pathlib import Path
import re
import runpy
import shutil
import tempfile
import unittest
from unittest.mock import patch


class CaptionTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        src = Path(__file__).resolve().parents[1]
        app = root / "bin/luma-firefox-theme"
        sheet = root / "share/luma/firefox/luma-caption.css"
        for path in (app, sheet):
            path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(src / "scripts" / app.name, app)
        shutil.copy(src / "desktop/firefox" / sheet.name, sheet)
        self.config = root / "config"
        env = patch.dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(self.config))
        env.start()
        self.addCleanup(env.stop)
        self.m = runpy.run_path(str(app))["main"].__globals__
        self.m["running"] = lambda names: False
        self.args = argparse.Namespace(style="compact", app="firefox", remove=False, profile=None)

    def firefox(self):
        folder = self.config / "mozilla/firefox"
        profile = folder / "test.default"
        profile.mkdir(parents=True)
        (folder / "profiles.ini").write_text("[Install123]\nDefault=test.default\n")
        (profile / "prefs.js").write_bytes(b'user_pref("example", 1);\n')
        return profile

    def test_gtk(self):
        for app in ("gtk3", "gtk4"):
            for style, width in self.m["WIDTH"].items():
                css = self.m["gtk_css"](app, style)
                self.assertIn(f"min-width: {width}px".encode(), css)
                self.assertIn(b".maximized", css)
                self.assertIn(b".close:hover", css)
                self.assertEqual(style == "lights", b"#40ce75" in css)
                self.assertNotIn(b"url(", css)
                self.assertIn(b"windowcontrols" if app == "gtk4" else b".titlebutton", css)

    def test_gtk3_headerbar_palette(self):
        # A plain "headerbar" rule loses to Adwaita's "headerbar:backdrop"
        # as soon as Snip or another window steals focus from Splitix.
        path = Path(__file__).resolve().parents[1] / "desktop/themes/LumaEclipse/gtk-3.0/gtk.css"
        css = re.sub(r"/\*.*?\*/", "", path.read_text(), flags=re.S).split("@import", 1)[-1].partition(";")[2]
        colors = {}
        for selectors, body in re.findall(r"([^{}]+)\{([^{}]*)\}", css):
            declarations = dict(p.strip().split(":", 1) for p in body.split(";") if ":" in p)
            if "background-color" in declarations:
                for selector in selectors.split(","):
                    colors[selector.strip()] = declarations["background-color"].strip()
        for selector in ("headerbar", ".titlebar:not(headerbar)"):
            self.assertEqual(colors[selector], colors[selector + ":backdrop"])

    def test_gtk_round_trip(self):
        for ver in ("3", "4"):
            path = self.config / f"gtk-{ver}.0/gtk.css"
            path.parent.mkdir(parents=True)
            old = b'@import "other.css";\n/* User */\nbutton {color: #ffeed3;}'
            path.write_bytes(old)
            argv = ["luma-firefox-theme", "--app", "gtk" + ver]
            with patch("sys.argv", argv), patch("builtins.print"):
                self.m["main"]()
                argv.extend(["--style", "lights"])
                self.m["main"]()
                self.assertEqual(1, path.read_bytes().count(self.m["START"]))
                self.assertTrue(path.read_bytes().startswith(old))
                self.assertIn(b"#ff665f", path.read_bytes())
                argv.append("--remove")
                self.m["main"]()
                self.assertEqual(old, path.read_bytes())

    def test_firefox_closed_and_reversible(self):
        profile = self.firefox()
        self.m["running"] = lambda names: True
        with self.assertRaisesRegex(ValueError, "Close Firefox"):
            self.m["firefox"](self.config, self.args)
        self.assertFalse((profile / "chrome").exists())
        self.m["running"] = lambda names: False
        css = profile / "chrome/userChrome.css"
        for mode in ("windows", "compact", "lights"):
            self.args.style = mode
            self.m["firefox"](self.config, self.args)
            self.assertEqual(css.read_bytes().count(self.m["START"]), 1)
            self.assertIn(b"browser.xhtml", css.read_bytes())
        self.assertIn(b"#ff665f", css.read_bytes())
        prefs = (profile / "prefs.js").read_bytes()
        self.assertEqual(prefs.count(b"legacyUserProfileCustomizations"), 1)
        css.write_bytes(css.read_bytes() + b"/* user style */\n")
        self.args.remove = True
        self.m["firefox"](self.config, self.args)
        self.assertEqual(css.read_bytes(), b"/* user style */\n")
        self.assertEqual((profile / "prefs.js").read_bytes(), prefs)

    def test_no_unreviewed_styles(self):
        profile = self.firefox()
        css = profile / "chrome/userChrome.css"
        css.parent.mkdir()
        css.write_bytes(b"/* disabled style */")
        with self.assertRaisesRegex(ValueError, "Review existing"):
            self.m["firefox"](self.config, self.args)
        self.assertEqual(css.read_bytes(), b"/* disabled style */")
        self.assertNotIn(b"legacyUserProfileCustomizations", (profile / "prefs.js").read_bytes())

    def test_legacy_import(self):
        profile = self.firefox()
        css = profile / "chrome/userChrome.css"
        css.parent.mkdir()
        old = b'@import url("file:///usr/local/lib/luma-0.10.3/share/luma/firefox/luma-caption.css"); /* Luma Eclipse */\n'
        css.write_bytes(old + b'@import url("custom.css");\n')
        self.args.remove = True
        self.m["firefox"](self.config, self.args)
        self.assertEqual(css.read_bytes(), b'@import url("custom.css");\n')

    def test_editor_preserves_jsonc(self):
        for app, name in self.m["EDITORS"].items():
            args = argparse.Namespace(remove=False, app=app)
            path = self.config / name / "User/settings.json"
            path.parent.mkdir(parents=True)
            original = '\ufeff// ترجمه\n{ /* pref */"editor.test": "https://abc/\\\"", }\n'.encode()
            path.write_bytes(original)
            self.m["editor"](self.config, args)
            self.m["editor"](self.config, args)
            self.assertEqual(path.read_bytes().count(b'"window.titleBarStyle": "native"'), 1)
            args.remove = True
            self.m["editor"](self.config, args)
            self.assertEqual(path.read_bytes(), original)
            args.remove = False
            path.write_bytes(b'{"window.titleBarStyle": "custom"}')
            with self.assertRaisesRegex(ValueError, "already defines"):
                self.m["editor"](self.config, args)
            self.assertEqual(path.read_bytes(), b'{"window.titleBarStyle": "custom"}')

    def test_preserve_edits_and_symlinks(self):
        chunk = self.m["block"](b".test {}")
        for edited in (chunk + chunk, chunk[:-10], chunk.replace(b"test", b"other")):
            with self.assertRaisesRegex(ValueError, "edited"):
                self.m["strip_block"](edited)
        self.config.mkdir()
        dest = self.config / "actual"
        dest.write_bytes(b"original")
        link = self.config / "link"
        link.symlink_to(dest)
        with self.assertRaises(ValueError):
            self.m["read"](link)
        with self.assertRaisesRegex(ValueError, "changed"):
            self.m["write"](dest, b"stale", b"wrong")
        self.assertEqual(dest.read_bytes(), b"original")


if __name__ == "__main__":
    unittest.main()
