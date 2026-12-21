#!/usr/bin/env python3
"""Local fixture tests. No real network, package manager or session required."""
import hashlib
import io
import runpy
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

module = runpy.run_path(str(Path(__file__).with_name("luma-update")))
api = module["main"].__globals__
name = "luma-0.11.0-arch-x86_64.tar.zst"
asset = dict(name=name, state="uploaded", size=1024, digest="sha256:"+"0"*64,
             browser_download_url=f"https://github.com/Mohammadwh/luma-engine/releases/download/v0.11.0/{name}")


class UpdateTests(unittest.TestCase):
    def test_version_and_channel(self):
        version = api["parts"]
        self.assertGreater(version("v0.11.0"), version("v0.10.3-r4"))
        self.assertGreater(version("v0.11.0-r12"), version("v0.11.0-r2"))
        meta = dict(tag_name="v0.11.0", draft=False, prerelease=False, assets=[asset])
        self.assertEqual(api["select"](meta)[1], asset)
        for changes in [dict(tag_name="main"), dict(draft=True), dict(prerelease=True),
                        dict(assets=[asset,asset]), dict(assets=[dict(asset,digest="")]),
                        dict(assets=[dict(asset,browser_download_url="https://example.com")])]:
            with self.assertRaises(ValueError):
                api["select"](dict(meta,**changes))

    def test_untrusted_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            f = base / "release"
            f.write_bytes(b"test")
            with self.assertRaises(ValueError):
                api["unpack"](f,base,asset)
            raw = io.BytesIO()
            with tarfile.open(fileobj=raw,mode="w") as tar:
                tar.addfile(tarfile.TarInfo(name[:-8]+"/../oops"))
            f.write_bytes(subprocess.check_output(["zstd","-qc"],input=raw.getvalue()))
            digest = hashlib.sha256(f.read_bytes()).hexdigest()
            with self.assertRaises(ValueError):
                api["unpack"](f,base,dict(asset,size=f.stat().st_size,digest="sha256:"+digest))
            self.assertFalse((base/"oops").exists())

    def test_rollback(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            current, previous = base/"luma-0.11.0", base/"luma-0.10.3"
            current.mkdir()
            (current/"PREVIOUS").write_text(previous.name)
            service = base/"service"
            service.write_text(f"# Installed by Luma\nExec={current}/bin/luma-file-chooser\n")
            with patch.dict(api, ROOT=current, VERSIONS=base, SESSIONS=base, SERVICE=service, managed=lambda p: None):
                api["entry"](current).write_text("new")
                source = api["stock"](previous)
                source.parent.mkdir(parents=True)
                source.write_text("old")
                api["rollback"]()
                self.assertFalse(api["entry"](current).exists())
                self.assertEqual(api["entry"](previous).read_text(),"old")
                self.assertIn(str(previous),service.read_text())


if __name__ == "__main__":
    unittest.main()
