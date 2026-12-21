#!/usr/bin/python3 -I
"""Offline tests for Luma Wallpaper's Lively catalogue and local media helper."""
import io
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, unquote, urlsplit

try:
    from PIL import Image
except ImportError:
    Image = None


@unittest.skipIf(not Image, "Install Pillow to test wallpaper decoding")
class Backgrounds(unittest.TestCase):
    def setUp(self):
        tmp = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.dict(os.environ, HOME=tmp, XDG_CACHE_HOME=tmp+"/cache"))
        s = runpy.run_path(str(Path(__file__).with_name("luma-backgrounds")))
        self.run_helper = s["run"]
        self.s = self.run_helper.__globals__
        self.problem = s["Problem"]
        self.cache = s["CACHE"]
        self.urls = []
        self.requests = []
        self.assets = {}
        self.enterContext(patch.object(s["urllib"].request, "build_opener")).return_value.open.side_effect = self.reply
        photo = io.BytesIO()
        Image.new("RGB", (640, 360), "#2467dd").save(photo, "WEBP")
        self.photo = photo.getvalue()
        self.card = self.make_card("northern-sky")
        self.detail = s["DETAIL"]+"northern-sky/"

    def make_card(self, slug):
        base = self.s["CDN"]+"wallpapers/"+slug+"/"
        cover = self.s["CDN"]+"images/wallpapers/library/"+slug+"-640.webp"
        self.assets[cover] = self.photo
        return dict(slug=slug, title=slug.replace("-", " ").title(), resolution="4K", duration=12.5,
                    search="Nature calm night", cover_url=cover, preview_url=base+"preview.mp4",
                    download_url=base+"download.mp4", size="7 MB")

    def reply(self, request, timeout):
        url = request.full_url
        self.requests.append(request)
        self.urls.append(url)
        if url not in self.assets:
            raise OSError("offline")
        body = self.assets[url]
        out = io.BytesIO(body)
        out.headers = {"Content-Length": str(len(body))}
        return out

    def catalog(self, rows):
        self.assets[self.s["CATALOG"]] = json.dumps({"wallpapers": rows}).encode()

    def workshop(self, **changes):
        item = dict(result=1, publishedfileid="1234", consumer_app_id=431960, visibility=0, banned=0,
                    title="  Stars\nat  Night\x00", file_url="https://cdn.steamusercontent.com/ugc/122/ABCD/",
                    preview_url="https://images.steamusercontent.com/ugc/122/EF12/")
        item.update(changes)
        self.assets[self.s["STEAM_DETAILS"]] = json.dumps(
            dict(response=dict(result=1, publishedfiledetails=[item]))).encode()
        return item["file_url"]

    @unittest.skipUnless(Path("/usr/bin/ffmpeg").is_file() and Path("/usr/bin/ffprobe").is_file(),
                         "Install ffmpeg to exercise video verification")
    def test_workshop_public_video(self):
        for ext, codec in (("mp4", "mpeg4"), ("webm", "libvpx-vp9")):
            with self.subTest(ext=ext):
                video = self.cache.parent/("test."+ext)
                video.parent.mkdir(parents=True, exist_ok=True)
                subprocess.run(["/usr/bin/ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=s=160x90:d=0.2",
                                "-c:v", codec, str(video)], check=True, stdin=subprocess.DEVNULL)
                raw = video.read_bytes()
                url = self.workshop(filename="clip.mp4" if ext == "mp4" else "", file_size=str(len(raw)),
                                    file_url="https://cdn.steamusercontent.com/ugc/122/A"+ext+"/")
                self.assets[url] = raw
                result = self.run_helper(["workshop", "1234"])
                path = Path(result["path"])
                self.assertEqual(result, dict(path=str(path), name="Stars at Night", id="1234"))
                self.assertEqual(path.parent, self.cache)
                self.assertEqual(path.suffix, "."+ext)
                self.assertEqual(path.read_bytes(), raw)
                self.assertEqual(self.urls, [self.s["STEAM_DETAILS"], url])
                request = self.requests[-2]
                self.assertEqual(request.get_method(), "POST")
                self.assertEqual(parse_qs(request.data.decode()), {"itemcount": ["1"], "publishedfileids[0]": ["1234"]})
                self.assertIsNone(request.get_header("Cookie"))
                self.urls.clear()
                self.assertEqual(self.run_helper(["workshop", "1234"]), result)
                self.assertEqual(self.urls, [self.s["STEAM_DETAILS"]])
                self.urls.clear()
                self.workshop(file_url="")
                with self.assertRaisesRegex(self.problem, "Steam does not offer"):
                    self.run_helper(["workshop", "1234"])
                self.urls.clear()

    def test_workshop_standalone_projects(self):
        for name, content in (("index.html", b"<!doctype html><canvas></canvas>"),
                              ("scene.pkg", (Path(__file__).resolve().parents[1] / "desktop/interactive/moonlit-pines/scene.pkg").read_bytes())):
            url = self.workshop(filename=name, file_size=len(content))
            self.assets[url] = content
            received = Path(self.run_helper(["workshop", "1234"])["path"])
            self.assertEqual(received.suffix, Path(name).suffix)
            self.assertEqual(received.read_bytes(), content)

    def test_workshop_requires_public_original(self):
        for value in ("0", "01234", "1&x=2", "١٢٣", str(2**64), "file:///tmp/test"):
            with self.subTest(value=value), self.assertRaises(self.problem):
                self.run_helper(["workshop", value])
        self.assertEqual(self.urls, [])
        for invalid in (dict(result=9), dict(visibility=1), dict(banned=1), dict(consumer_app_id=42),
                        dict(publishedfileid="4321"), dict(file_url=""), dict(file_url=None),
                        dict(file_url="https://images.steamusercontent.com/ugc/122/EF12/"),
                        dict(file_url="https://cdn.steamusercontent.com/ugc/122/EF12"),
                        dict(file_url="https://cdn.steamusercontent.com.attacker.test/ugc/122/ABCD/"),
                        dict(file_url="http://cdn.steamusercontent.com/ugc/122/ABCD/"),
                        dict(file_url="https://cdn.steamusercontent.com/ugc/122/../foo"),
                        dict(filename="preview.zip"), dict(filename="index.exe"),
                        dict(file_size=160*1024**2+1), dict(file_size="bad")):
            self.workshop(**invalid)
            with self.subTest(invalid=invalid), self.assertRaises(self.problem):
                self.run_helper(["workshop", "1234"])
            self.assertEqual(self.urls, [self.s["STEAM_DETAILS"]])
            self.urls.clear()

    def test_workshop_bad_response_and_non_movie(self):
        for data in (b"not JSON", b"null", b'{"response": {"result": 1, "publishedfiledetails": []}}'):
            self.assets[self.s["STEAM_DETAILS"]] = data
            with self.assertRaisesRegex(self.problem, "Steam did not return"):
                self.run_helper(["workshop", "1234"])
        for invalid in (b"<!doctype html>", self.photo, b"\x1a\x45\xdf\xa3matroska"):
            self.assets[self.workshop()] = invalid
            with self.assertRaises(self.problem):
                self.run_helper(["workshop", "1234"])
        self.assertFalse(list(self.cache.iterdir()))

    def test_browse_search_page_and_cache(self):
        self.catalog([self.card]+[self.make_card("space-"+str(i)) for i in range(12)])
        page = self.run_helper(["live", "", "1"])
        self.assertTrue(page["more"])
        self.assertEqual(len(page["items"]), 12)
        self.assertEqual(page["items"][0]["url"], self.detail)
        self.assertNotIn("search", page["items"][0])
        thumb = Path(unquote(urlsplit(page["items"][0]["thumb"]).path))
        self.assertEqual(thumb.parent, self.cache)
        with Image.open(thumb) as image:
            self.assertEqual(image.format, "JPEG")
            self.assertEqual(image.size, (640, 360))
        self.assertFalse(any(url.endswith(".mp4") for url in self.urls))
        page = self.run_helper(["live", "", "2"])
        self.assertFalse(page["more"])
        self.assertEqual([item["name"] for item in page["items"]], ["Space 11"])
        self.urls.clear()
        page = self.run_helper(["live", "SKY calm", "1"])
        self.assertEqual([item["name"] for item in page["items"]], ["Northern Sky"])
        self.assertEqual(self.urls, [])
        page = self.run_helper(["live", "no results", "1"])
        self.assertFalse(page["items"])
        self.assertFalse(page["more"])

    def test_bad_and_duplicate_rows(self):
        self.catalog([None, dict(self.card, slug="../bad"), dict(self.card, preview_url="file:///tmp/movie"),
                      dict(self.card, cover_url="https://example.org/banner.png"), self.card, self.card])
        self.assertEqual(len(self.run_helper(["live", "", "1"])["items"]), 1)
        self.assertCountEqual(self.urls, [self.s["CATALOG"], self.card["cover_url"]])

    def test_offline_and_stale_catalog(self):
        with self.assertRaises(self.problem):
            self.run_helper(["live", "", "1"])
        self.catalog([self.card])
        self.run_helper(["live", "", "1"])
        os.utime(self.cache/"lively-cards.json", (0, 0))
        self.assets.clear()
        response = self.run_helper(["live", "", "1"])
        self.assertTrue(response["message"])
        self.assertEqual(len(response["items"]), 1)

    def test_untrusted_requests(self):
        for value in ("https://example.org/", self.detail+"?test", self.detail+"../", self.detail+"#fragment",
                      self.detail.replace("https:", "http:"), self.detail.replace(".app/", ".app.evil/"),
                      self.detail.replace("northern-sky", "a%2Fbad"), "file:///tmp/movie.mp4"):
            for action in ("preview", "download"):
                with self.subTest(url=value, action=action), self.assertRaises(self.problem):
                    self.run_helper([action, value])
        for args in (["live", "x"*121, "1"], ["live", "", "0"], ["live", "", "-2"], ["download"]):
            with self.assertRaises(self.problem):
                self.run_helper(args)
        with self.assertRaises(self.problem):
            self.s["read_url"]("https://cdn.livelywallpaper.app.evil/files/a.mp4", 4096)
        with self.assertRaises(self.problem):
            self.s["NoRedirect"]().redirect_request(None, None)
        self.assertEqual(self.urls, [])

    def test_invalid_media(self):
        self.catalog([self.card])
        self.assets[self.card["cover_url"]] = b"not a thumbnail"
        self.assets[self.card["preview_url"]] = b"<html>not a video</html>"
        for args in (["live", "", "1"], ["preview", self.detail]):
            with self.assertRaises(self.problem):
                self.run_helper(args)
        self.assertFalse(list(self.cache.glob("*.mp4")))
        self.assertFalse(list(self.cache.glob(".luma-*")))

    def test_stream_limits(self):
        self.assets[self.card["preview_url"]] = b"x"*128
        with self.assertRaises(self.problem):
            self.s["read_url"](self.card["preview_url"], 64)
        out = io.BytesIO(b"x"*129)
        out.headers = {}
        with patch.object(self.s["urllib"].request, "build_opener") as opener:
            opener.return_value.open.return_value = out
            with self.assertRaises(self.problem):
                self.s["read_url"](self.card["preview_url"], 128)

    @unittest.skipUnless(Path("/usr/bin/ffmpeg").is_file() and Path("/usr/bin/ffprobe").is_file(),
                         "Install ffmpeg to exercise video verification")
    def test_preview_original_and_hd_fallback(self):
        # A real MP4 avoids a false positive when the ffprobe invocation is incorrect.
        video = self.cache.parent/"tiny.mp4"
        video.parent.mkdir(parents=True)
        subprocess.run(["/usr/bin/ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=s=160x90:d=0.2",
                        "-c:v", "mpeg4", str(video)], check=True, stdin=subprocess.DEVNULL)
        raw = video.read_bytes()
        self.assets[self.card["preview_url"]] = raw
        self.assets[self.card["download_url"]] = raw
        preview = Path(self.run_helper(["preview", self.detail])["path"])
        self.assertEqual(preview.parent, self.cache)
        self.assertEqual(preview.read_bytes(), raw)
        self.assertEqual(self.urls, [self.card["preview_url"]])
        original = Path(self.run_helper(["download", self.detail])["path"])
        self.assertNotEqual(preview, original)
        self.assertEqual(original.read_bytes(), raw)
        self.urls.clear()
        self.assertEqual(self.run_helper(["preview", self.detail])["path"], str(preview))
        self.assertEqual(self.run_helper(["download", self.detail])["path"], str(original))
        self.assertEqual(self.urls, [])
        original.unlink()
        self.assets[self.card["download_url"]] = b"\0\0\0\x18ftypfake"
        hd = self.card["download_url"].replace("/download.mp4", "/hd.mp4")
        self.assets[hd] = raw
        replacement = self.run_helper(["download", self.detail])
        self.assertIn("HD", replacement["message"])
        self.assertEqual(self.urls, [self.card["download_url"], hd])
        self.assertEqual(Path(replacement["path"]).read_bytes(), raw)

    def test_trim_ignores_unrelated_media(self):
        self.cache.mkdir(parents=True)
        old = self.cache/("a"*64+".mp4")
        new = self.cache/("b"*64+".mp4")
        user = self.cache/"movie.mp4"
        for path in (old, new, user):
            path.write_bytes(b"test")
        os.utime(old, (0, 0))
        with patch.dict(self.s, CACHE_LIMIT=4):
            self.s["trim"]()
        self.assertFalse(old.exists())
        self.assertTrue(new.exists())
        self.assertTrue(user.exists())


if __name__ == "__main__":
    unittest.main()
