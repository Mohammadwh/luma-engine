#!/usr/bin/python3 -I
"""Exercise the real catalog, import and receipt logic using a private fake network."""
import hashlib
import importlib.machinery
import importlib.util
import io
import json
import os
import sys
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import unquote, urlsplit


def encode(payload):
    return json.dumps(payload).encode()


def digest(data):
    return hashlib.sha256(data).hexdigest()


class StoreTest(unittest.TestCase):
    def setUp(self):
        root = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.dict(os.environ, HOME=root, XDG_CACHE_HOME=root+"/cache",
                                      XDG_DATA_HOME=root+"/data"))
        loader = importlib.machinery.SourceFileLoader("store", str(Path(__file__).with_name("luma-store")))
        module = importlib.util.module_from_spec(importlib.util.spec_from_loader("store",loader))
        with patch.object(sys,"dont_write_bytecode",True):
            loader.exec_module(module)
        self.store = module
        self.urls = []
        self.payloads = {}
        self.enterContext(patch.object(module.urllib.request, "build_opener")).return_value.open.side_effect = self.open
        self.enterContext(patch.object(module.subprocess, "run", side_effect=AssertionError("unexpected command")))
        self.om = dict(id="pennyfx.spectrum", kind="DesktopWidget", status="Available",
                       repositoryLayout="root-plugin",repo="https://github.com/sample/spectrum.git",
                       upstreamValidatedCommit="a"*40)
        self.ryo = dict(id="nothing-analog-clock", path="plugins/nothing-analog-clock",
                        hosts=["desktopWidget"], manifest="product-manifest.json",manifestSha256="a"*64)

    def open(self, request, timeout):
        url = request.full_url
        self.urls.append(url)
        if url not in self.payloads:
            raise OSError("offline")
        data = self.payloads[url]
        reply = io.BytesIO(data)
        reply.headers = {"Content-Length":str(len(data))}
        return reply

    def product(self, category, row, assets):
        folder = self.store.KINDS[category]
        base = self.store.BASE + row["path"] + "/"
        files = []
        for name, body in assets.items():
            files.append(dict(source=name,size=len(body),sha256=digest(body)))
            self.payloads[base+name] = body
        manifest = encode(dict(schema=1,id=row["id"],category=folder,files=files))
        row["manifestSha256"] = digest(manifest)
        self.payloads[base+row["manifest"]] = manifest
        self.payloads[self.store.BASE+folder+"/registry.json"] = encode({folder:[row]})
        return base

    def test_luma_offline_without_cache_or_feeds(self):
        s = self.store
        with patch.object(s, "download", side_effect=AssertionError("offline catalog accessed network")):
            rows = s.run(["browse","all","cached"])["items"]
            self.assertEqual(rows, s.run(["browse","all","refresh"])["items"])
            self.assertEqual({r["provider"] for r in rows}, {"luma"})
            self.assertIn("login", {r["kind"] for r in rows})
            self.assertIn("media", {r["kind"] for r in rows})
            for row in rows:
                self.assertEqual(s.run(["install","luma",row["id"]])["spec"], row["widget"])
                self.assertFalse(row["hasPreview"])
            with self.assertRaises(s.Problem):
                s.run(["install","luma","enfield"])
            self.assertFalse(s.CACHE.exists())
            self.assertFalse(s.LIB.exists())

    def test_online_feeds_require_independent_opt_in(self):
        s = self.store
        self.payloads[s.OM] = encode(dict(plugins=[self.om]))
        self.payloads[s.BASE+"plugins/registry.json"] = encode(dict(plugins=[self.ryo]))
        item, = s.run(["browse","community","refresh"])["items"]
        self.assertEqual(item["provider"], "omarchy")
        self.assertEqual(self.urls, [s.OM])
        self.urls.clear()
        item, = s.run(["browse","legacy","refresh"])["items"]
        self.assertEqual(item["provider"], "ryoku")
        self.assertTrue(self.urls and all(url.startswith(s.BASE) for url in self.urls))
        self.urls.clear()
        s.run(["browse","all","cached"])
        self.assertFalse(self.urls)

    def test_reject_requests_before_network(self):
        s = self.store
        for key in ("../folder","abc..def","/tmp/foo","a%20b","a b","-flags","n\n","x;true","x"*161):
            with self.subTest(key=key), self.assertRaises(s.Problem):
                s.run(["install","ryoku",key])
        for args in ([], ["browse","../login","cached"], ["exec","omarchy","x"]):
            with self.assertRaises(s.Problem):
                s.run(args)
        with self.assertRaises(s.Problem):
            s.download("https://raw.githubusercontent.com.example.org/repo",1024)
        with self.assertRaises(s.Problem):
            s.FixedOrigin().redirect_request(None,None,302,"",{},"https://example.org/")
        self.assertFalse(self.urls)
        self.payloads[s.OM] = b"1234"
        with self.assertRaises(s.Problem):
            s.download(s.OM,3)

    def test_unsupported_duplicates_and_wrong_paths(self):
        s = self.store
        unsupported = dict(id="another",path="plugins/another",hosts=["desktopWidget"])
        self.payloads[s.BASE+"plugins/registry.json"] = encode(dict(plugins=[
            None, dict(self.ryo,path="plugins/wrong"), unsupported, self.ryo,
            dict(self.ryo,name="Duplicate"), dict(id="../bad",path="plugins/../bad")]))
        items = s.run(["browse","ryoku","refresh"])["items"]
        self.assertEqual([(item["id"],item["kind"]) for item in items],
                         [(self.ryo["id"],"analog"),("another","")])
        self.assertNotEqual(items[0]["name"],"Duplicate")
        for key in ("another","missing"):
            with self.assertRaises(s.Problem):
                s.run(["install","ryoku",key])
        self.assertEqual(len(self.urls),1)
        self.assertFalse(s.LIB.exists())

    def test_unified_browse_keeps_identity_and_interleaves_sections(self):
        s=self.store
        duplicate=dict(self.ryo,name="Duplicate")
        self.payloads[s.BASE+"plugins/registry.json"]=encode(dict(plugins=[self.ryo,duplicate]))
        logins=[dict(id=str(n),path="lockscreens/"+str(n),name="Clockwork",tags=["game"],
                     manifest="manifest.json",manifestSha256="f"*64)
                for n in range(42)]
        self.payloads[s.BASE+"lockscreens/registry.json"]=encode(dict(lockscreens=logins))
        style=dict(self.om,id="demo.vetro",name="Vetro",kind="Overlay",category="Appearance",
                   previewImage="assets/img/plugins/glass.webp")
        same_id=dict(self.om,id=self.ryo["id"],name="Nothing Analog Clock")
        self.payloads[s.OM]=encode(dict(plugins=[self.om,same_id,style]))
        data=s.run(["browse","online","refresh"])
        self.assertEqual(data["message"],"")
        self.assertEqual(len(self.urls),3)
        rows=data["items"]
        self.assertEqual(len(rows),44)
        self.assertEqual([row["section"] for row in rows[:3]],
                         ["Login screens","Clocks","Music & audio"])
        self.assertEqual(rows[0]["tags"],["Game"])
        self.assertEqual(rows[1]["provider"],"ryoku")
        self.assertEqual(rows[1]["kind"],"analog")
        self.assertTrue(all(row["kind"] for row in rows))
        self.assertNotIn("demo.vetro",{row["id"] for row in rows})
        self.assertEqual({row["provider"] for row in rows if row["id"]==self.ryo["id"]},
                         {"ryoku"})
        self.assertEqual(data,s.run(["browse","online","cached"]))
        self.assertEqual(len(self.urls),3)
        legacy=s.run(["browse","omarchy","cached"])["items"]
        self.assertEqual({row["id"] for row in legacy},{self.om["id"],self.ryo["id"]})
        self.assertNotIn("provider",legacy[0])
        for args in (["install","all",self.ryo["id"]],["preview","all","x"],
                     ["browse","all","bad"],["install","omarchy",style["id"]]):
            with self.assertRaises(s.Problem):
                s.run(args)
        self.assertEqual(len(self.urls),3)
        self.assertFalse(s.LIB.exists())

    def test_unified_browse_excludes_unavailable_and_unverified(self):
        s=self.store
        panels=[dict(self.om,id="demo.meridian",name="Meridian",kind="Panel",category="System"),
                dict(self.om,id="fred.clock",upstreamValidatedCommit="main"),
                dict(self.om,id="sysmon",repo="https://invalid.invalid/not/valid")]
        self.payloads[s.OM]=encode(dict(plugins=panels+[self.om]))
        self.payloads[s.BASE+"plugins/registry.json"]=encode(dict(plugins=[dict(self.ryo,manifestSha256=None)]))
        entries=s.run(["browse","online","refresh"])["items"]
        self.assertEqual([item["id"] for item in entries],[self.om["id"]])

    def test_unified_browse_uses_cached_and_partial_data(self):
        s=self.store
        with self.assertRaises(s.Problem):
            s.run(["browse","online","cached"])
        self.payloads[s.OM]=encode(dict(plugins=[self.om]))
        self.payloads[s.BASE+"plugins/registry.json"]=b"malformed"
        partial=s.run(["browse","online","refresh"])
        self.assertIn("unavailable",partial["message"])
        self.assertEqual([row["id"] for row in partial["items"]],[self.om["id"]])
        self.payloads.clear()
        self.payloads[s.BASE+"plugins/registry.json"]=encode(dict(plugins=[self.ryo]))
        mixed=s.run(["browse","online","refresh"])
        self.assertIn("saved",mixed["message"])
        self.assertIn("unavailable",mixed["message"])
        self.assertEqual({row["provider"] for row in mixed["items"]},{"ryoku","omarchy"})

    def test_unified_sections_are_not_install_permissions(self):
        s=self.store
        for expected,name,tags in [
            ("Login screens","Lock screen",["clock"]),
            ("Clocks","Glass Clock",["appearance"]),
            ("Styles","Photo Frame",["desktop-widget"]),
            ("Weather","Forecast",["bar-widget","system"]),
            ("Music & audio","Radio Atlas",["bar"]),
            ("System & devices","CPU Stats",["bar-widget"]),
            ("Calendars","Agenda",["productivity"]),
            ("Taskbar","Switcher",["workspaces"]),
            ("Productivity","Notes",["bar-widget"]),
            ("Tools","Clipboard",["system"]),
            ("Games","Solitaire",["bar","games"]),
            ("Other","Unknown",["quickshell","desktop-widget"])]:
            with self.subTest(name=name):
                row=dict(self.om,id="example",name=name,tags=tags)
                item,=s.listing("omarchy",{"example":row})
                self.assertEqual(s.section(item),expected)
                self.assertFalse(item["kind"])

    def test_offline_and_corrupt_refresh(self):
        s = self.store
        with self.assertRaises(s.Problem):
            s.catalog("omarchy")
        old = s.CACHE.parent.parent/"ryoku"/"ryostore"/"omarchy-plugins"/"catalog.json"
        old.parent.mkdir(parents=True)
        old.write_bytes(encode(dict(plugins=[self.om])))
        with self.assertRaises(s.Problem): s.catalog("omarchy")
        s.atomic(s.CACHE/"omarchy.json",old.read_bytes())
        items, message = s.catalog("omarchy",True)
        self.assertIn(self.om["id"],items)
        self.assertIn("Offline",message)
        self.payloads[s.OM] = old.read_bytes()
        s.catalog("omarchy",True)
        old.unlink()
        self.urls.clear()
        self.assertFalse(s.catalog("omarchy")[1])
        self.assertFalse(self.urls)
        cache = s.CACHE/"omarchy.json"
        for bad in (b"not-json",b'{"plugins":[]}',b"null"):
            self.payloads[s.OM] = bad
            self.assertIn("Offline",s.catalog("omarchy",True)[1])
            self.assertNotEqual(cache.read_bytes(),bad)
        old.symlink_to(cache)
        with self.assertRaises(s.Problem):
            s.read(old,4*s.MB)

    def test_verified_commit_and_receipt(self):
        s = self.store
        for change in (dict(upstreamValidatedCommit="main"),dict(repo="https://example.org/a/b"),
                       dict(status="Disabled"),dict(repositoryLayout="unknown")):
            with self.subTest(change=change), self.assertRaises(s.Problem):
                s.install("omarchy",dict(self.om,**change))
        self.assertFalse(self.urls)
        url = "https://raw.githubusercontent.com/sample/spectrum/" + "a"*40 + "/manifest.json"
        for manifest in (dict(id="wrong",schemaVersion=1),dict(id=self.om["id"],schemaVersion=99)):
            self.payloads[url] = encode(manifest)
            with self.assertRaises(s.Problem):
                s.install("omarchy",self.om)
        self.payloads[url] = encode(dict(id=self.om["id"],schemaVersion=1,command="must not execute"))
        spec = s.install("omarchy",self.om)
        self.assertEqual(spec["kind"],"spectrum")
        self.assertNotIn("command",spec)
        self.urls.clear()
        self.payloads.clear()
        self.assertEqual(s.install("omarchy",self.om),spec)
        self.assertFalse(self.urls)
        updated = dict(self.om,upstreamValidatedCommit="b"*40)
        self.assertIsNone(s.load_install("omarchy",updated))
        with self.assertRaises(s.Problem):
            s.install("omarchy",updated)
        self.assertIn("b"*40,self.urls[-1])
        self.assertEqual(s.load_install("omarchy",self.om),spec)
        s.receipt("omarchy",self.om).write_bytes(encode(dict(revision=None,spec=spec)))
        self.assertIsNone(s.load_install("omarchy",dict(self.om,upstreamValidatedCommit=None)))

    def test_ryoku_desktop_adapters(self):
        s=self.store
        for key,kind in [("photo-frame","image"),("nothing-dashboard","battery"),
                         ("nothing-screen-time","screen"),("nothing-audio","controls")]:
            with self.subTest(key=key):
                row=dict(self.ryo,id=key,path="plugins/"+key)
                config=dict(id=key,hosts=["desktopWidget"],command="ignore",picture="/private/file")
                base=self.product("ryoku",row,{"manifest.json":encode(config),"main.qml":b"never fetch"})
                item,=s.run(["browse","ryoku","refresh"])["items"]
                self.assertTrue(item["desktopWidget"])
                self.assertEqual(item["kind"],kind)
                self.assertIn(s.section(item),s.SECTION_WORDS)
                spec=s.run(["install","ryoku",key])["spec"]
                self.assertEqual(item["widget"],spec)
                self.assertNotIn("command",spec)
                self.assertNotIn("picture",spec)
                self.assertEqual(spec.get("design"),None if kind=="image" else "nothing")
                self.assertNotIn(base+"main.qml",self.urls)
                self.assertEqual(s.compatible("omarchy",dict(self.om,id=key)),"")
                self.assertEqual(s.compatible("ryoku",dict(row,hosts=["topbarGlyph"])),"")
                # A revised signed package must itself declare a desktop host.
                self.product("ryoku",row,{"manifest.json":encode(dict(config,hosts="desktopWidget"))})
                with self.assertRaises(s.Problem):
                    s.install("ryoku",row)

    def test_desktop_widget_filter_does_not_authorize_untrusted_plugins(self):
        s=self.store
        for category,row,desktop,kind in [
            ("ryoku",dict(self.ryo,id="unknown",hosts=["topbarGlyph","desktopWidget"]),True,""),
            ("ryoku",dict(self.ryo,hosts=["topbarGlyph"]),False,""),
            ("omarchy",dict(self.om,id="unknown",kind="Desktop widget"),True,""),
            ("omarchy",dict(self.om,id="unknown",kind="Bar widget"),False,""),
            ("omarchy",dict(self.om,kind="Bar widget"),True,"spectrum"),
            ("login",dict(id="user",hosts=["desktopWidget"]),False,"login")]:
            with self.subTest(category=category,row=row):
                item,=s.listing(category,{row["id"]:row})
                self.assertIs(item["desktopWidget"],desktop)
                self.assertEqual(item["kind"],kind)
                if not kind:
                    with self.assertRaises(s.Problem):
                        s.install(category,row)
        self.assertFalse(self.urls)

    def test_product_and_asset_checksums(self):
        s = self.store
        row = self.ryo
        widget = encode(dict(id=row["id"],hosts=["desktopWidget"]))
        base = self.product("ryoku",row,{"manifest.json":widget,"main.qml":b"never fetch"})
        for bad in ("0"*64,None):
            with self.subTest(checksum=bad), self.assertRaises(s.Problem):
                s.install("ryoku",dict(row,manifestSha256=bad))
        altered = json.loads(self.payloads[base+row["manifest"]])
        altered["files"][0]["sha256"] = None
        original = self.payloads[base+row["manifest"]]
        self.payloads[base+row["manifest"]] = encode(altered)
        with self.assertRaises(s.Problem):
            s.install("ryoku",dict(row,manifestSha256=digest(encode(altered))))
        self.payloads[base+row["manifest"]] = original
        self.payloads[base+"manifest.json"] = widget+b" "
        with self.assertRaises(s.Problem):
            s.install("ryoku",row)
        self.assertFalse(s.receipt("ryoku",row).exists())
        self.payloads[base+"manifest.json"] = widget
        spec = s.run(["install","ryoku",row["id"]])["spec"]
        self.assertEqual(spec["kind"],"analog")
        self.assertNotIn(base+"main.qml",self.urls)
        self.assertTrue(s.run(["browse","ryoku","cached"])["items"][0]["installed"])

    def mock_image(self, fmt, size=(42,31)):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is optional")
        buf=io.BytesIO()
        Image.new("RGB",size,"#337baa").save(buf,fmt)
        return buf.getvalue()

    def test_store_facets_and_sample_do_not_install_or_fetch_assets(self):
        s = self.store
        row=dict(self.om, category="Developer Tools", tags=["AI","power-management","ai",None],
                 description="Published widget description",previewImage="assets/img/plugins/demo.webp")
        self.payloads[s.OM]=encode(dict(plugins=[row]))
        item,=s.run(["browse","omarchy","cached"])["items"]
        self.assertEqual(item["tags"],["Developer Tools","AI","Power management"])
        self.assertEqual(item["description"],row["description"])
        self.assertNotEqual(item["summary"],item["description"])
        self.assertEqual(item["widget"],dict(kind="spectrum",style=2,scale=115,
                                             design="mirrored",color="#70c8ff"))
        self.assertTrue(item["hasPreview"])
        self.assertFalse(item["preview"])
        self.assertEqual(self.urls,[s.OM])
        self.assertFalse(s.LIB.exists())
        self.assertEqual(s.categories(dict(hosts=["desktopWidget"],tags=["desktop-widget","power"])),
                         ["Desktop widget","Power"])
        self.assertEqual(s.categories(dict(tags=[None,"","<b>","	"])),["Other"])

    def test_rejected_preview_paths_are_never_requested(self):
        s=self.store
        for filename in ("https://other.invalid/x.jpg","../tile.jpg","%2e%2e/x.jpg","x.jpg?k=1",
                         "x.svg","x.gif#test","x\\y.png","/x.png",""):
            with self.subTest(filename=filename):
                path="assets/img/plugins/"+filename
                item=dict(self.om,previewImage=path)
                self.assertFalse(s.listing("omarchy",{item["id"]:item})[0]["hasPreview"])
                for key in (item["id"],"../bad","missing"):
                    with self.assertRaises(s.Problem):
                        s.run(["preview","omarchy",key])
                with self.assertRaises(s.Problem):
                    s.download(s.OM_PREVIEWS+filename,100)
        # Even the per-source cache index cannot supply an arbitrary URL.
        s.atomic(s.CACHE/"previews"/"omarchy.json",encode({"sample":["../../outside.png",""]}))
        with self.assertRaises(s.Problem):
            s.run(["preview","omarchy","sample"])
        self.assertFalse(self.urls)

    def test_omarchy_preview_cache_and_revision(self):
        s=self.store
        row=dict(self.om,id="unsupported",previewThumbnail="assets/img/plugins/demo.png")
        params=["preview","omarchy",row["id"]]
        self.payloads[s.OM]=encode(dict(plugins=[row]))
        image_url=s.OM_PREVIEWS+"demo.png"
        self.payloads[image_url]=self.mock_image("PNG")
        first,=s.run(["browse","omarchy","cached"])["items"]
        self.assertFalse(first["kind"])
        self.assertNotIn("widget",first)
        with patch.object(s,"catalog",side_effect=AssertionError("unnecessary catalog parse")):
            result=s.run(params)
        target=Path(unquote(urlsplit(result["preview"]).path))
        self.assertEqual(target.parent, s.CACHE/"previews"/"omarchy")
        self.assertTrue(target.read_bytes().startswith(b"\xff\xd8"))
        self.assertEqual(result,dict(ok=True,id=row["id"],preview=target.as_uri()))
        self.assertEqual(self.urls,[s.OM,image_url])
        self.payloads.clear()
        self.urls.clear()
        self.assertEqual(s.run(params),result)
        self.assertEqual(s.run(["browse","omarchy","cached"])["items"][0]["preview"],target.as_uri())
        self.assertFalse(self.urls)
        self.payloads[s.OM]=encode(dict(plugins=[dict(row,upstreamValidatedCommit="b"*40)]))
        self.assertFalse(s.run(["browse","omarchy","refresh"])["items"][0]["preview"])
        self.payloads[image_url]=b"<svg />"
        with self.assertRaises(s.Problem):
            s.run(params)
        self.payloads[image_url]=self.mock_image("PNG")
        self.assertNotEqual(s.run(params)["preview"],result["preview"])
        self.assertFalse(s.LIB.exists())

    def test_ryostore_previews_verify_manifest_and_asset_hashes(self):
        s=self.store
        login=dict(id="demo",path="lockscreens/demo",manifest="manifest.json")
        for category,item,fmt in (("ryoku",self.ryo,"PNG"),("login",login,"GIF")):
            with self.subTest(category=category):
                raw=self.mock_image(fmt)
                name="assets/preview."+fmt.lower()
                item.update(preview=name)
                base=self.product(category,item,{name:raw,"Main.qml":b"must never fetch"})
                row,=s.run(["browse",category,"cached"])["items"]
                self.assertTrue(row["hasPreview"])
                params=["preview",category,item["id"]]
                manifest=base+item["manifest"]
                saved=self.payloads[manifest]
                self.payloads[manifest]=saved+b" "
                with self.assertRaises(s.Problem):
                    s.run(params)
                self.assertNotIn(base+name,self.urls)
                self.payloads[manifest]=saved
                self.payloads[base+name]=raw+b" "
                with self.assertRaises(s.Problem):
                    s.run(params)
                self.payloads[base+name]=raw
                self.assertTrue(s.run(params)["ok"])
                self.assertNotIn(base+"Main.qml",self.urls)
                self.assertFalse(s.LIB.exists())

    def animation(self,fmt="GIF",delays=(70,60,70)):
        try:
            from PIL import Image,features
        except ImportError:
            self.skipTest("Pillow is optional")
        if fmt=="WEBP" and not features.check("webp"):
            self.skipTest("Pillow lacks WebP support")
        buf=io.BytesIO()
        frames=[Image.new("RGB",(40,24),(30,index%256,200-index%200)) for index in range(len(delays))]
        frames[0].save(buf,fmt,save_all=True,append_images=frames[1:],duration=list(delays),
                       loop=0,lossless=True,comment=b"must not reach the shell")
        return buf.getvalue()

    def test_animated_login_keeps_poster_and_reuses_verified_download(self):
        s=self.store
        raw=self.animation(delays=[70,60,70]*39+[70])
        from PIL import Image
        row=dict(id="girl-coffee",path="lockscreens/girl-coffee",manifest="manifest.json",
                 preview="assets/preview.gif")
        base=self.product("login",row,{row["preview"]:raw})
        item,=s.run(["browse","login","cached"])["items"]
        self.assertTrue(item["motion"])
        result=s.run(["preview","login",row["id"]])
        self.assertTrue(result["motion"])
        jpg=Path(unquote(urlsplit(result["preview"]).path))
        self.assertFalse(jpg.with_suffix(".gif").exists())
        self.assertEqual(jpg.read_bytes()[:2],b"\xff\xd8")
        self.assertEqual(self.urls.count(base+row["preview"]),1)
        self.urls.clear()
        request=["motion","login",row["id"]]
        response=s.run(request)
        target=jpg.with_suffix(".gif")
        self.assertEqual(response,dict(ok=True,id=row["id"],motion=target.as_uri()))
        self.assertEqual(target.stat().st_mode & 0o777,0o600)
        self.assertNotEqual(target.read_bytes(),raw)
        with Image.open(target) as movie:
            self.assertEqual(movie.n_frames,118)
            self.assertEqual(movie.info.get("loop"),0)
            self.assertNotIn("comment",movie.info)
            durations=[]
            for i in range(movie.n_frames):
                movie.seek(i)
                durations.append(movie.info["duration"])
            self.assertEqual(durations,[70,60,70]*39+[70])
        self.assertFalse(jpg.with_suffix(".anim").exists())
        self.assertEqual(s.run(request),response)
        self.assertFalse(self.urls)
        self.assertFalse(s.LIB.exists())

    def test_legacy_poster_motion_rechecks_revision_and_asset(self):
        s=self.store
        raw=self.animation()
        row=dict(id="demo",path="lockscreens/demo",manifest="manifest.json",
                 preview="assets/preview.gif")
        base=self.product("login",row,{row["preview"]:raw})
        key=row["id"]
        old=s.preview_file("login",key,s.preview_entry("login",row))
        s.atomic(old,self.mock_image("JPEG"))
        item,=s.run(["browse","login","cached"])["items"]
        self.assertTrue(item["motion"])
        self.assertEqual(item["preview"],old.as_uri())
        request=["motion","login",key]
        self.payloads[base+row["preview"]]=raw+b"changed"
        with self.assertRaises(s.Problem):
            s.run(request)
        self.assertFalse(old.with_suffix(".gif").exists())
        self.payloads[base+row["preview"]]=raw
        self.assertEqual(s.run(request)["motion"],old.with_suffix(".gif").as_uri())
        self.product("login",row,{row["preview"]:self.mock_image("GIF")})
        self.assertFalse(s.run(["browse","login","refresh"])["items"][0]["preview"])
        self.assertEqual(s.run(request),dict(ok=True,id=key,motion=""))

    def test_motion_detected_for_non_gif_previews(self):
        s=self.store
        for ext in ("png","webp"):
            with self.subTest(ext=ext):
                row=dict(self.om,previewImage="assets/img/plugins/demo."+ext)
                self.payloads[s.OM_PREVIEWS+"demo."+ext]=self.animation(ext.upper())
                self.assertFalse(s.listing("omarchy",{row["id"]:row})[0]["motion"])
                self.assertTrue(s.run(["preview","omarchy",row["id"]])["motion"])
                self.assertTrue(s.listing("omarchy",{row["id"]:row})[0]["motion"])
                self.assertTrue(s.run(["motion","omarchy",row["id"]])["motion"].endswith(".gif"))

    def test_forced_loops_and_video_poster(self):
        s=self.store
        raw=self.animation()
        from PIL import Image
        finite=raw.replace(b"NETSCAPE2.0\x03\x01\0\0",b"NETSCAPE2.0\x03\x01\x02\0")
        with Image.open(io.BytesIO(finite)) as source: self.assertEqual(source.info["loop"],2)
        with Image.open(io.BytesIO(s.motion_bytes(finite))) as movie: self.assertEqual(movie.info["loop"],0)
        row=dict(self.om,previewVideo="assets/img/plugins/movie.webm",previewImage="assets/img/plugins/still.png")
        self.payloads[s.OM_PREVIEWS+"movie.webm"]=b"sample"
        self.assertTrue(s.listing("omarchy",{row["id"]:row})[0]["motion"])
        with patch.object(s,"video_frames",side_effect=[self.mock_image("JPEG"),raw]) as convert:
            self.assertTrue(s.run(["preview","omarchy",row["id"]])["motion"])
            self.assertTrue(s.run(["motion","omarchy",row["id"]])["motion"].endswith(".gif"))
            self.assertEqual(convert.call_count,2)
        self.assertEqual(self.urls,[s.OM_PREVIEWS+"movie.webm"])

    def test_motion_limits(self):
        s=self.store
        for bad in (b"not an animation",self.mock_image("GIF",(4100,2)),
                    self.animation(delays=[31000,31000]),self.animation(delays=[50]*361)):
            with self.assertRaises(s.Problem):
                s.motion_bytes(bad)
        with patch.object(s,"MB",1),self.assertRaises(s.Problem):
            s.motion_bytes(self.animation())
        with self.assertRaises(s.Problem):
            s.run(["motion","login","../outside"])
        self.assertFalse(self.urls)

    def test_preview_cache_prunes_only_its_own_images(self):
        s=self.store
        folder=s.CACHE/"previews"/"omarchy"
        keep=folder/("a"*64+".jpg")
        old=folder/("b"*64+".jpg")
        other=folder/"photo.jpg"
        movie=old.with_suffix(".gif")
        source=old.with_suffix(".anim")
        for file in (keep,old,movie,source,other):
            s.atomic(file,b"x"*80)
        with patch.object(s,"MB",1):
            s.tidy_previews(folder,keep)
        self.assertTrue(keep.is_file())
        self.assertFalse(old.exists())
        self.assertFalse(movie.exists())
        self.assertFalse(source.exists())
        self.assertTrue(other.is_file())

    def test_preview_limits(self):
        s=self.store
        for content in (b"not an image",self.mock_image("PNG",(8300,4))):
            with self.assertRaises(s.Problem):
                s.preview_bytes(content)
        self.payloads[s.OM_PREVIEWS+"large.jpg"]=b"x"*100
        with self.assertRaises(s.Problem):
            s.download(s.OM_PREVIEWS+"large.jpg",99)

    def test_enfield_caches_verified_motion_separately_from_poster(self):
        s = self.store
        row = dict(id="enfield",path="lockscreens/enfield",manifest="manifest.json")
        base = self.product("login",row,{"content/bg.mp4":b"movie","content/font/test.ttf":b"font",
                                        "content/Main.qml":b"never run"})
        assets=(("bg.mp4",5,digest(b"movie")),("font/test.ttf",4,digest(b"font")))
        with patch.object(s,"ENFIELD",assets), patch.object(s,"still",return_value=b"poster"):
            spec=s.install("login",row)
            folder=s.receipt("login",row).parent
            self.assertEqual((folder/"background.jpg").read_bytes(),b"poster")
            self.assertEqual((folder/"bg.mp4").read_bytes(),b"movie")
            self.assertEqual((folder/"test.ttf").read_bytes(),b"font")
            self.assertNotIn(base+"content/Main.qml",self.urls)
            self.payloads.clear()
            self.assertEqual(list(s.enfield_assets()),[b"movie",b"font"])
            self.assertEqual(s.load_install("login",row),spec)

    def test_login_still_and_receipt(self):
        s = self.store
        row = dict(id="pixel-demo",path="lockscreens/pixel-demo",manifest="manifest.json")
        base = self.product("login",row,{"content/bg.mp4":b"mock video","Main.qml":b"never fetch"})
        with patch.object(s,"still",return_value=b"converted image") as convert:
            spec = s.install("login",row)
            convert.assert_called_once_with(b"mock video",True)
        self.assertNotIn(base+"Main.qml",self.urls)
        image = s.receipt("login",row).parent/"background.jpg"
        self.assertEqual(spec["loginPicture"],image.as_uri())
        self.assertEqual(image.read_bytes(),b"converted image")
        self.assertEqual(s.load_install("login",row),spec)
        image.unlink()
        self.assertIsNone(s.load_install("login",row))
        image.symlink_to(s.receipt("login",row))
        self.assertIsNone(s.load_install("login",row))


if __name__ == "__main__":
    unittest.main()
