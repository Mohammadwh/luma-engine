#!/usr/bin/python3 -I
"""Exercise the wallpaper browser with in-memory responses and a private home."""
import io
import json
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import urlsplit,unquote,parse_qs

try:
    from PIL import Image
except ImportError:
    Image=None


@unittest.skipIf(not Image,"Install Pillow to test wallpaper decoding")
class Backgrounds(unittest.TestCase):
    def setUp(self):
        tmp=self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.dict(os.environ, HOME=tmp,XDG_CACHE_HOME=tmp+"/cache",XDG_DATA_HOME=tmp+"/data"))
        s=runpy.run_path(str(Path(__file__).with_name("luma-backgrounds")))
        self.s=s
        self.run_helper=s["run"]
        self.problem=s["Problem"]
        self.urls=[]
        self.pages={}
        self.assets={}
        self.url=s["UPLOAD"]+"b/b7/Forest.jpg"
        self.small=s["UPLOAD"]+"thumb/b/b7/Forest.jpg/500px-Forest.jpg"
        self.enterContext(patch.object(s["urllib"].request,"build_opener")).return_value.open.side_effect=self.reply

    def reply(self,request,timeout):
        url=request.full_url
        self.urls.append(url)
        if url.startswith(self.s["COMMONS"]+"?"):
            data=json.dumps(self.pages).encode()
        elif url in self.assets:
            data=self.assets[url]
        else:
            raise OSError("offline")
        out=io.BytesIO(data)
        out.headers={"Content-Length":str(len(data))}
        return out

    def jpg(self,size=(1200,700)):
        buf=io.BytesIO()
        Image.new("RGB",size,"#554080").save(buf,"JPEG",comment=b"private metadata")
        return buf.getvalue()

    def commons(self):
        info=dict(url=self.url,thumburl=self.small,width=1200,height=700,size=100000,
                  extmetadata={"Artist":{"value":"<b>Alice &amp; Bob</b>"},"LicenseShortName":{"value":"CC BY"}})
        self.pages={"query":{"pages":[dict(index=1,title="File:Forest.jpg",imageinfo=[info])]},"continue":{}}
        self.assets[self.small]=self.jpg((500,300))

    def test_commons_thumbnail(self):
        self.commons()
        result=self.run_helper(["search","جنگل", "2"])
        self.assertTrue(result["more"])
        params=parse_qs(urlsplit(self.urls[0]).query)
        self.assertIn("جنگل",params["gsrsearch"][0])
        self.assertEqual(params["gsroffset"],["12"])
        item,=result["items"]
        self.assertEqual(item["credit"],"Alice & Bob · CC BY")
        self.assertEqual(item["source"],"https://commons.wikimedia.org/wiki/File:Forest.jpg")
        self.assertEqual(item["url"],self.url)
        path=Path(unquote(urlsplit(item["thumb"]).path))
        self.assertEqual(path.parent,self.s["CACHE"])
        with Image.open(path) as img:
            self.assertLessEqual(img.width,480)
            self.assertNotIn("comment",img.info)
        self.assertNotIn(self.url,self.urls)
        self.run_helper(["search","جنگل","2"])
        self.assertEqual(self.urls.count(self.small),1)

    def test_reject_foreign_paths(self):
        s=self.s
        for url in ["file:///etc/hosts","https://upload.wikimedia.org.evil.invalid/x.jpg",
                    s["UPLOAD"]+"a/ab/../file.jpg",s["UPLOAD"]+"a/ab/%2e%2e/test.png",
                    s["RAW"]+"main/a%2fb.jpg",s["RAW"]+"abc/file.png",self.url+"?file=abc.png",
                    self.url+".svg",self.url+"\n",self.url+"#frag.png"]:
            with self.subTest(url=url),self.assertRaises(self.problem):
                self.run_helper(["download",url])
        for page in ("-1","0","101","foo"):
            with self.assertRaises(self.problem): self.run_helper(["search","snow",page])
        with self.assertRaises(self.problem):
            s["NoRedirect"]().redirect_request(None,None,None,None,None,"https://other.invalid/")
        self.assertFalse(self.urls)

    def test_download_no_overwrite(self):
        self.assets[self.url]=self.jpg()
        first=Path(self.run_helper(["download",self.url])["path"])
        first.write_bytes(b"saved copy")
        second=Path(self.run_helper(["download",self.url])["path"])
        self.assertNotEqual(first,second)
        self.assertEqual(first.read_bytes(),b"saved copy")
        self.assertEqual(second.parent,self.s["DATA"])
        with Image.open(second) as img:
            self.assertEqual(img.format,"JPEG")
            self.assertNotIn("comment",img.info)
        self.assertEqual(second.stat().st_mode & 0o777,0o600)

    def test_bad_image(self):
        self.assets[self.url]=self.jpg()
        with self.assertRaises(self.problem): self.s["fetch"](self.url,1)
        for raw in [b"not an image",self.jpg((90,80)),self.jpg((12010,80))]:
            self.assets[self.url]=raw
            with self.assertRaises(self.problem): self.run_helper(["download",self.url])
        self.assertFalse(self.s["DATA"].exists())

    def test_fallback_pages_keep_budget_and_order(self):
        s=self.s
        tree=[dict(mode="100644",type="blob",size=3*s["MB"],path=f"night/{i}.jpg") for i in range(5)]
        self.assets[s["TREE"]]=json.dumps(dict(sha="a"*40,tree=tree)).encode()
        first,more=s["github"]("night",1)
        self.assertTrue(more)
        second,more=s["github"]("night",2)
        self.assertFalse(more)
        self.assertEqual(len(first),3)
        self.assertEqual([x["title"] for x in first+second],list("01234"))

    def test_github_fallback(self):
        s=self.s
        self.pages={"error":{"code":"busy"}}
        image=self.jpg()
        rows=[]
        for i in range(16):
            path=f"nature/green park {i}.jpg"
            rows.append(dict(mode="100644",type="blob",size=len(image),path=path,sha="e"*40))
            self.assets[s["RAW"]+"main/"+path.replace(" ","%20")]=image
        rows.extend([dict(rows[0],mode="120000"),dict(rows[0],path="nature/url.qml"),
                     dict(rows[0],path="nature/../test.png")])
        self.assets[s["TREE"]]=json.dumps(dict(sha="a"*40,tree=rows)).encode()
        first=self.run_helper(["search","طبیعت","1"])
        self.assertTrue(first["more"])
        self.assertEqual(len(first["items"]),12)
        second=self.run_helper(["search","nature","2"])
        self.assertEqual(len(second["items"]),4)
        self.assertFalse(second["more"])
        self.assertEqual(self.urls.count(s["TREE"]),1)
        item=first["items"][0]
        self.assertEqual(set(item),{"title","url","thumb","credit","source"})
        self.assertTrue(item["url"].startswith(s["RAW"]+"main/"))
        self.assertIn("path",self.run_helper(["download",item["url"]]))

if __name__=="__main__":
    unittest.main()
