#!/usr/bin/env python3
"""Exercise Sunrise with a synthetic local profile. No system writes or network."""
import io
import json
import os
from pathlib import Path
import runpy
import tempfile
import time
import unittest
from unittest.mock import patch
from urllib.parse import quote

from PIL import Image

api = runpy.run_path(str(Path(__file__).with_name("luma-spotlight")))
names = api["refresh"].__globals__


def jpeg(colour):
    out = io.BytesIO()
    Image.new("RGB", (1024, 640), colour).save(out, "JPEG")
    return out.getvalue()


class Spotlight(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)
        self.slot = self.directory / "spotlight.jpg"
        self.slot.touch()
        self.profile(3)

    def profile(self, template):
        record = json.dumps({"Template":template, "Wallpaper": False})
        (self.directory/"appearance.ini").write_text("[General]\nAppearance="+quote(record)+"\n")

    def test_allowed_sources(self):
        for url in ["file:///etc/passwd", "http://assets.msn.com/x", "https://assets.msn.com.evil.example/a",
                    "https://assets.msn.com@localhost/a", "https://www.bing.com/other", "https://localhost"]:
            self.assertFalse(api["allowed"](url))
        link = "https://res.public.onecdn.static.microsoft/creativeservice/landscape.jpg"
        item = {"ad":{"image_fullscreen_001_landscape":{"u":link}, "tracking":{"u":"https://other.invalid/"}}}
        data = {"batchrsp":{"items":[{"item":"not JSON"},{"item":json.dumps(item)}]}}
        self.assertEqual(list(api["images"](api["SPOTLIGHT"],data)),[link])

    def test_bing_fallback_and_sanitize(self):
        calls = []
        def fetch(url, limit):
            calls.append(url)
            if url == api["SPOTLIGHT"]:
                return b'{"batchrsp":{"errors":[{"code":2040}]}}'
            if url == api["BING"]:
                return b'{"images":[{"url":"//bad.invalid"},{"url":"/th?id=OHR.test.jpg"}]}'
            return jpeg("navy")+b"not part of the image"
        with patch.dict(names, fetch=fetch):
            api["refresh"](self.directory)
            api["refresh"](self.directory)
        self.assertEqual(calls, [api["SPOTLIGHT"],api["BING"],"https://www.bing.com/th?id=OHR.test.jpg"])
        self.assertNotIn(b"not part",self.slot.read_bytes())
        with Image.open(self.slot) as img:
            self.assertEqual(img.size,(1024,640))

    def test_offline_cache_and_template_switch(self):
        self.slot.write_bytes(jpeg("red"))
        before = self.slot.read_bytes()
        old = time.time() - 90000
        os.utime(self.slot,(old,old))
        def switch(data):
            self.profile(1)
            return jpeg("yellow")
        with patch.dict(names,download=switch):
            api["refresh"](self.directory)
        self.assertEqual(self.slot.read_bytes(),before)
        with patch.dict(names,download=lambda _: self.fail("unexpected request")):
            api["refresh"](self.directory)
        self.profile(3)
        def unavailable(*args):
            raise OSError("offline")
        with patch.dict(names,fetch=unavailable):
            api["refresh"](self.directory)
        self.assertEqual(self.slot.read_bytes(),before)
        with patch.dict(names,download=lambda _:jpeg("blue")):
            api["refresh"](self.directory)
        self.assertNotEqual(self.slot.read_bytes(),before)

    def test_no_links(self):
        self.slot.unlink()
        self.slot.symlink_to(self.directory/"appearance.ini")
        with self.assertRaises(OSError):
            api["refresh"](self.directory)


if __name__ == "__main__":
    unittest.main()
