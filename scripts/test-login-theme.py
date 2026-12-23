#!/usr/bin/env python3
"""Exercise the theme helper with an entirely virtual system tree."""
import os
import runpy
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch


class LoginThemeTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        folder = Path(temp.name)
        self.theme = folder / "luma-eclipse"
        self.theme.mkdir()
        for target in ("Main.qml", "LoginFace.qml", "metadata.desktop", "theme.conf", "wallpaper.png"):
            (self.theme / target).touch()
        self.config = folder / "sddm.conf.d"
        self.config.mkdir()
        self.prior = self.config / "99-ryoku.conf"
        self.prior.write_text("[Theme]\nCurrent=ryoku\n")
        self.drop = self.config / "zz-luma.conf"
        self.override = folder / "sddm.conf"
        self.data = folder / "data"
        self.data.mkdir()
        self.profile = self.theme / "theme.conf.user"
        self.slots = self.data / "1000"
        self.invoke = runpy.run_path(str(Path(__file__).with_name("luma-login-theme")))["change"]
        self.invoke.__globals__.update(THEME=self.theme, DROP=self.drop, DATA=self.data, OVERRIDE=self.override)
        real_lstat = Path.lstat
        def fake_lstat(path):
            props = real_lstat(path)
            return SimpleNamespace(st_uid=1000 if path.parent == self.slots else 0, st_mode=props.st_mode)
        for mock in (patch.dict(os.environ, PKEXEC_UID="1000"),
                     patch.object(Path, "lstat", fake_lstat),
                     patch("os.fchown"), patch("pwd.getpwuid",return_value=SimpleNamespace(pw_uid=1000))):
            mock.start()
            self.addCleanup(mock.stop)

    def test_launcher_override_is_reversible(self):
        previous = self.config / "10-third-party.conf"
        previous.write_text("[Wayland]\nSessionCommand=/usr/share/ryoku/lockscreen/ryoku-wayland-session\n")
        with patch.object(os, "access", return_value=True):
            self.invoke("activate")
        platform = self.config / "zz-luma-platform.conf"
        self.assertIn("SessionCommand=/usr/share/sddm/scripts/wayland-session", platform.read_text())
        self.invoke("restore")
        self.assertFalse(platform.exists())
        self.assertTrue(previous.exists())

    def test_enfield_rejects_untrusted_media(self):
        import io
        checker = self.invoke.__globals__["checked_media"]
        with self.assertRaises(ValueError):
            checker(io.BytesIO(b"untrusted video"))
        self.assertFalse(self.profile.exists())

    def test_first_boot(self):
        self.prior.unlink()
        self.config.rmdir()
        self.invoke("install-default")
        self.assertEqual(self.drop.read_text(), "# Managed by Luma login\n[Theme]\nCurrent=luma-eclipse\n")
        self.assertFalse(self.profile.exists())
        self.assertFalse(self.slots.exists())
        self.invoke("restore")
        self.assertFalse(self.drop.exists())

    def test_preserve_local_selection(self):
        self.invoke("install-default")
        self.assertFalse(self.drop.exists())
        self.prior.unlink()
        self.override.write_text("[Theme]\nCurrent=custom\n")
        self.invoke("install-default")
        self.assertFalse(self.drop.exists())
        self.override.unlink()
        self.profile.write_text("[General]\nLayout=2\n")
        self.invoke("install-default")
        self.assertFalse(self.drop.exists())

    def test_preserve_personalization(self):
        self.prior.unlink()
        self.invoke("install-default")
        self.invoke("activate")
        photo = self.slots / "background.jpg"
        prefs = self.slots / "appearance.ini"
        photo.write_bytes(b"custom picture")
        prefs.write_text("[General]\nAppearance=%7B%22Style%22%3A2%7D\n")
        before = {p: p.read_bytes() for p in (photo, prefs, self.profile, self.drop)}
        self.invoke("install-default")
        for path, content in before.items():
            self.assertEqual(path.read_bytes(), content)

    def test_existing_profile_adds_only_daily_photo(self):
        self.invoke("activate")
        slot = self.slots / "spotlight.jpg"
        slot.unlink()
        photo = self.slots / "background.jpg"
        photo.write_bytes(b"keep mine")
        self.invoke("prepare-spotlight")
        self.assertEqual(slot.read_bytes(), b"")
        self.assertEqual(photo.read_bytes(), b"keep mine")
        slot.write_bytes(b"cached")
        self.invoke("prepare-spotlight")
        self.assertEqual(slot.read_bytes(), b"cached")
        self.invoke("restore")
        self.assertFalse(self.slots.exists())

    def test_roundtrip(self):
        self.invoke("activate")
        self.assertIn("SyncUid=1000", self.profile.read_text())
        self.assertIn("Current=luma-eclipse", self.drop.read_text())
        self.assertEqual((self.slots / "appearance.ini").read_text().strip(), "[General]\nAppearance=%7B%7D")
        self.assertEqual((self.slots / "background.jpg").stat().st_size,0)
        self.invoke("restore")
        self.assertFalse(self.drop.exists())
        self.assertFalse(self.profile.exists())
        self.assertFalse(self.slots.exists())
        self.assertEqual(self.prior.read_text(), "[Theme]\nCurrent=ryoku\n")

    def test_preserve_custom_settings(self):
        for file in (self.override,self.profile,self.drop):
            file.write_text("[Theme]\nCurrent=custom\n")
            with self.assertRaises(ValueError):
                self.invoke("activate")
            self.assertEqual(file.read_text(),"[Theme]\nCurrent=custom\n")
            file.unlink()
        self.invoke("activate")
        self.drop.write_text("custom")
        with self.assertRaises(ValueError):
            self.invoke("restore")
        self.assertEqual(self.drop.read_text(),"custom")

    def test_upgrade(self):
        self.profile.write_text("# Managed by Luma login\n[General]\nSyncUid=1000\n")
        self.slots.mkdir()
        (self.slots / "appearance.json").write_text("{}")
        (self.slots / "background.jpg").touch()
        self.invoke("activate")
        self.assertTrue((self.slots / "appearance.ini").is_file())
        self.invoke("restore")
        self.assertFalse(self.slots.exists())

    def test_reject_links(self):
        self.slots.mkdir()
        (self.slots / "background.jpg").symlink_to(self.prior)
        with self.assertRaises(ValueError):
            self.invoke("activate")
        self.assertEqual(self.prior.read_text(), "[Theme]\nCurrent=ryoku\n")
        self.assertFalse(self.drop.exists())


if __name__ == "__main__":
    unittest.main()
