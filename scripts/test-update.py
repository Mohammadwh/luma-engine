#!/usr/bin/env python3
"""Local fixture tests. No real network, package manager or session required."""
import hashlib
import io
import json
import runpy
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from datetime import datetime
from unittest.mock import patch, Mock

module = runpy.run_path(str(Path(__file__).with_name("luma-update")))
api = module["main"].__globals__
name = "luma-0.17.0-arch-x86_64.tar.zst"
asset = dict(name=name, state="uploaded", size=1024, digest="sha256:"+"0"*64,
             browser_download_url=f"https://github.com/Mohammadwh/luma-engine/releases/download/v0.17.0/{name}")


class UpdateTests(unittest.TestCase):
    def test_version_and_channel(self):
        version = api["parts"]
        self.assertGreater(version("v0.17.0"), version("v0.10.3-r4"))
        self.assertGreater(version("v0.17.0-r12"), version("v0.17.0-r2"))
        meta = dict(tag_name="v0.17.0", draft=False, prerelease=False, assets=[asset])
        self.assertEqual(api["select"](meta)[1], asset)
        for changes in [dict(tag_name="main"), dict(draft=True), dict(prerelease=True), dict(prerelease=0),
                        dict(assets=None), dict(assets=[dict(asset, size=True)]), dict(assets=[dict(asset, digest=[])]),
                        dict(assets=[asset,asset]), dict(assets=[dict(asset,digest="")]),
                        dict(assets=[dict(asset,browser_download_url="https://example.com")])]:
            with self.assertRaises(ValueError):
                api["select"](dict(meta,**changes))

    def test_release_pin_and_current_version(self):
        tag = "v" + api["VERSION"]
        meta = dict(tag_name=tag, draft=False, prerelease=False, assets=[asset])
        fetch = Mock(return_value=json.dumps(meta))
        with patch.dict(api, fetch=fetch, installed=lambda: tag), patch.object(subprocess, "run") as run:
            self.assertFalse(api["main"](["check"])["available"])
            with self.assertRaisesRegex(ValueError, "changed"):
                api["install_release"](tag + "-r1")
            with self.assertRaisesRegex(ValueError, "Already up to date"):
                api["install_release"](tag)
            self.assertTrue(all(call.args[0] == api["LATEST"] for call in fetch.call_args_list))
            run.assert_not_called()

    def test_luma_only_transaction(self):
        # Use a real compressed archive, but never invoke pacman or change the system.
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            tag = "v" + api["VERSION"]
            target = base / ("luma-" + api["VERSION"])
            entry = "TryExec=" + str(target / "bin/luma-compositor") + "\n"
            files = {"RELEASE":tag, "REVISION":"a"*40, "runtime.txt":"qt6-base sddm",
                     "desktop/luma.desktop":entry, "scripts/install-session.sh":"exit 1",
                     "stage/share/luma/desktop/Authorize.qml":"", "stage/bin/luma-compositor":"",
                     "stage/bin/luma-auth":"", "stage/bin/luma-desktop":""}
            raw = io.BytesIO()
            with tarfile.open(fileobj=raw, mode="w") as tar:
                for path, text in files.items():
                    item = tarfile.TarInfo(name.removesuffix(".tar.zst") + "/" + path)
                    item.size = len(text.encode())
                    tar.addfile(item, io.BytesIO(text.encode()))
            blob = subprocess.check_output(["zstd", "-qc"], input=raw.getvalue())
            package = dict(asset, size=len(blob), digest="sha256:" + hashlib.sha256(blob).hexdigest())
            def fetch(url, limit, sink=None):
                if url == api["LATEST"]:
                    return json.dumps(dict(tag_name=tag, draft=False, prerelease=False, assets=[package]))
                self.assertEqual((url, limit), (package["browser_download_url"], len(blob)))
                sink.write(blob)
            ok = subprocess.CompletedProcess([], 0, "", "")
            fail = subprocess.CompletedProcess([], 1, "", "")
            missing = subprocess.CompletedProcess([], 127, "sddm\n", "")
            with patch.dict(api, VERSIONS=base, SESSIONS=base, PACMAN_LOCK=base/"lock",
                            installed=lambda: "v0.15.0", fetch=fetch, managed=Mock(), progress=Mock(),
                            upgrade=Mock(side_effect=AssertionError)), patch.object(subprocess, "run") as run:
                for replies, message in [([missing, fail], "dependencies"), ([ok, fail], "installer failed"),
                                         ([ok, ok], "verify the installed")]:
                    run.side_effect = replies
                    with self.assertRaisesRegex(ValueError, message):
                        api["install_release"](tag)
                self.assertEqual(run.call_args.args[0][1], "scripts/install-session.sh")
                api["stock"](target).parent.mkdir(parents=True)
                api["stock"](target).write_text(entry)
                api["entry"](target).write_text(entry)
                (target/"RELEASE").write_text(tag)
                (target/"REVISION").write_text("a"*40)
                (target/"bin").mkdir()
                (target/"bin/luma-desktop").touch(mode=0o755)
                run.reset_mock()
                run.side_effect = [missing, ok, ok]
                self.assertIn(tag + " installed", api["install_release"](tag)["message"])
                check, deps, installer = [call.args[0] for call in run.call_args_list]
                self.assertEqual(check, ["/usr/bin/pacman", "-T", "qt6-base", "sddm"])
                self.assertEqual(deps, ["/usr/bin/pacman", "-S", "--needed", "--noconfirm", "--", "sddm"])
                self.assertEqual(installer[:2], ["/usr/bin/bash", "scripts/install-session.sh"])
                self.assertEqual(installer[-1], "--upgrade")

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

    def test_deferred_activation(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            current, previous = base/"luma-0.17.0", base/"luma-0.16.0"
            current.mkdir()
            marker = current/"DEFERRED"
            marker.write_text(previous.name)
            with patch.dict(api, ROOT=current, VERSIONS=base, SESSIONS=base, managed=lambda p: None):
                old = api["entry"](previous)
                old.write_text("custom")
                api["entry"](current).write_text("new")
                source = api["stock"](previous)
                source.parent.mkdir(parents=True)
                source.write_text("original")
                with self.assertRaises(ValueError):
                    api["activate"]()
                self.assertEqual(old.read_text(), "custom")
                old.write_text("original")
                api["activate"]()
                self.assertFalse(old.exists())
                self.assertEqual((current/"PREVIOUS").read_text(), previous.name)
                self.assertEqual(api["entry"](current).read_text(), "new")
                with self.assertRaises(ValueError):
                    api["activate"]()

    def test_rollback(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            current, previous = base/"luma-0.17.0", base/"luma-0.10.3"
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



class ScheduleTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.base = Path(self.tmp.name)
        self.data = self.base / "data"
        self.units = self.base / "units"
        self.units.mkdir()
        self.control = Mock()
        self.clock = datetime(2026, 12, 21, 8, 10).timestamp()
        self.system = patch.dict(api, DATA=self.data, UNITS=self.units, SYSTEMD=self.base,
                                 PACMAN_LOCK=self.base / "lock", systemctl=self.control,
                                 ROOT=self.base / "luma-0.17.0", SESSIONS=self.base, time=Mock())
        self.system.start()
        self.addCleanup(self.system.stop)
        api["time"].time.return_value = self.clock

    def test_off_by_default_and_schedule(self):
        initial = api["main"](["status"])
        self.assertFalse(initial["autoInstall"])
        self.assertFalse(self.data.exists())
        self.control.assert_not_called()
        result = api["schedule"](["1", "1", "0", "5", "23", "17"])
        self.assertEqual(result["nextRun"], "2026-12-25 23:17")
        self.assertTrue(result["autoInstall"])
        self.assertFalse(result["autoPackages"])
        self.assertIn("OnCalendar=Fri *-*-* 23:17:00", (self.units / "luma-auto-update.timer").read_text())
        self.assertIn("Persistent=true", (self.units / "luma-auto-update.timer").read_text())
        self.assertIn("/luma-0.17.0/bin/luma-update scheduled", (self.units / "luma-auto-update.service").read_text())
        self.control.assert_any_call("enable", "luma-auto-update.timer")
        self.control.assert_any_call("restart", "luma-auto-update.timer")
        self.assertEqual(api["schedule"](["1","1","1","0","8","09"])["nextRun"], "2026-12-22 08:09")
        self.assertFalse(api["schedule"](["0","0","0","0","0","0"])["autoInstall"])
        self.control.assert_any_call("disable", "--now", "luma-auto-update.timer")

    def test_pause_resume_and_expiry(self):
        api["schedule"](["1","0","1","0","9","0"])
        for interval in ("1", "4", "24", "168", "720"):
            s = api["pause"](interval)
            self.assertTrue(s["paused"])
            self.assertEqual(s["pause"] - self.clock, 3600 * int(interval))
        self.assertFalse(api["pause"]("0")["paused"])
        self.assertEqual(api["pause"]("24")["nextRun"], "2026-12-22 09:00")
        api["time"].time.return_value = self.clock + 86400
        self.assertFalse(api["status"]()["paused"])

    def test_schedule_rejects_malformed_or_missing_sources(self):
        for data in ["1 0 0 0 0 0", "1 1 0 8 12 43", "1 0 1 7 24 0",
                     "1 1 1 0 13 60", "0 1 1 5 3", "1 1 1 -1 3 3", "true 1 0 0 3 4"]:
            with self.assertRaises(ValueError):
                api["schedule"](data.split())
        for value in ["721", "-1", "invalid", "3.5"]:
            with self.assertRaises(ValueError):
                api["pause"](value)
        self.control.assert_not_called()
        self.assertFalse(self.data.exists())

    def test_missed_run_before_opt_in_and_pause_skip(self):
        run = Mock(return_value="Arch complete")
        with patch.dict(api, upgrade=run, fetch=Mock(side_effect=AssertionError)):
            api["scheduled"]()
            api["schedule"](["1","0","1","0","9","0"])
            api["scheduled"]()
            api["pause"]("4")
            api["time"].time.return_value = self.clock + 3600
            api["scheduled"]()
            run.assert_not_called()
            api["time"].time.return_value = self.clock + 25 * 3600
            api["scheduled"]()
            run.assert_called_once_with()
            self.assertIn("Arch complete", api["status"]()["lastRun"])

    def test_only_luma_and_failure_history(self):
        apply = Mock(return_value="Updated Luma")
        with patch.dict(api, upgrade=Mock(side_effect=AssertionError), apply=apply,
                        select=lambda _: ("v" + api["VERSION"] + "-r1", asset), fetch=lambda *_: b"{}"):
            api["schedule"](["1","1","0","0","9","0"])
            api["time"].time.return_value = self.clock + 3600
            api["scheduled"]()
            apply.assert_called_once_with("v" + api["VERSION"] + "-r1", asset)
            self.assertIn("Updated Luma", api["status"]()["lastRun"])
            with patch.dict(api, fetch=Mock(side_effect=ValueError("Network unavailable"))):
                with self.assertRaises(ValueError):
                    api["scheduled"]()
            self.assertIn("Network unavailable", api["status"]()["lastRun"])

    def test_rebind_and_preserve_custom_units(self):
        args = ["1","1","1","0","12","00"]
        custom = self.units / "luma-auto-update.service"
        custom.write_text("# user supplied")
        with self.assertRaises(ValueError):
            api["schedule"](args)
        self.assertEqual(custom.read_text(), "# user supplied")
        custom.unlink()
        api["schedule"](args)
        with patch.dict(api, ROOT=self.base / "luma-0.17.0"):
            api["configure"](api["read_plan"](), rebind=True)
            self.assertIn("luma-0.17.0/bin/luma-update scheduled", custom.read_text())
        original = custom.read_bytes()
        self.control.side_effect = ValueError("systemd failed")
        with self.assertRaises(ValueError):
            api["schedule"](["0","1","0","0","2","30"])
        self.assertTrue(api["status"]()["autoInstall"])
        self.assertEqual(custom.read_bytes(), original)

    def test_package_preview_and_full_transaction(self):
        check = subprocess.CompletedProcess([],0,"foo 1 -> 2\nbar 3 -> 4\n","")
        plan = subprocess.CompletedProcess([],0,"LUMA-PKG|core|foo|2000|2-1\nLUMA-PKG|extra|bar|50000000|2-1\n","")
        with patch.object(subprocess,"run",side_effect=[check,plan]) as run:
            response = api["main"](["packages"])
            self.assertEqual(response["packages"], ["bar 3 → 4  ·  47.7 MiB","foo 1 → 2  ·  2 KiB"])
            self.assertEqual(response["count"],2)
            self.assertEqual(run.call_args_list[0].args[0], ["/usr/bin/checkupdates"])
            self.assertTrue(run.call_args_list[0].kwargs["env"]["CHECKUPDATES_DB"].startswith("/tmp/luma-check-"))
        with patch.object(subprocess,"run",return_value=subprocess.CompletedProcess([],2,"","")):
            self.assertEqual(api["packages"]()["count"],0)
        fixture = ("LUMA-PKG|core|small|1024|2-1\nLUMA-PKG|core|big|30000000|2-1\n"
                   "LUMA-PKG|extra|medium|10485760|2-1\nLUMA-PKG|core|tiny|500|2-1\n"
                   "LUMA-PKG|core|cached|0|2-1\n")
        cached = "\n".join("LUMA-PKG|" + target.replace("/", "|") + "|0|" + version
                           for target, _, version in api["package_plan"](fixture))
        pacman = Mock(side_effect=[fixture,"","","",cached,""])
        with patch.dict(api, pacman_run=pacman, parallel_config=lambda _: "/fixture.conf"):
            api["upgrade"]()
            commands = [call.args[0] for call in pacman.call_args_list]
            self.assertEqual(commands[0][0],"-Syup")
            self.assertEqual(commands[1][-1:],["core/big"])
            self.assertEqual(commands[2][-1:],["extra/medium"])
            self.assertEqual(commands[3][-2:],["core/small","core/tiny"])
            self.assertEqual(commands[4][0],"-Sup")
            self.assertEqual(commands[5],["-Su","--needed"])
            self.assertTrue(all(cmd[0] == "-Swdd" for cmd in commands[1:4]))
        pacman = Mock(side_effect=[fixture,"","","",fixture])
        with patch.dict(api, pacman_run=pacman, parallel_config=lambda _: "/fixture.conf"):
            with self.assertRaisesRegex(ValueError, "download is missing"):
                api["upgrade"]()
            self.assertFalse(any(call.args[0][0]=="-Su" for call in pacman.call_args_list))
        (self.base / "lock").touch()
        with self.assertRaises(ValueError):
            api["upgrade"]()

    def test_pacman_download_argv_and_recheck(self):
        # Exercise pacman_run itself so options cannot slip into the target list.
        plan = "LUMA-PKG|core|example|4521|1:2-3"
        cached = plan.replace("|4521|", "|0|")
        def success(output):
            return subprocess.CompletedProcess([], 0, output, "")
        with patch.dict(api, parallel_config=lambda _: "/fixture.conf"), \
             patch.object(subprocess, "run", side_effect=[success(out) for out in
                                                         (plan, "", cached, "")]) as run:
            api["upgrade"]()
            commands = [call.args[0] for call in run.call_args_list]
            download = commands[1]
            self.assertEqual(download[download.index("--")+1:], ["core/example"])
            self.assertEqual(download[:download.index("--")],
                             ["/usr/bin/pacman", "--color", "never", "--noconfirm",
                              "-Swdd", "--config", "/fixture.conf"])
            self.assertIn("-Sup", commands[2])
            self.assertEqual(commands[-1][-2:], ["-Su", "--needed"])

        for changed in ("", cached.replace("core", "extra"), cached.replace("1:2-3", "1:2-4")):
            with self.subTest(changed=changed), patch.dict(api, parallel_config=lambda _: "/fixture.conf"), \
                 patch.object(subprocess, "run", side_effect=[success(plan), success(""), success(changed)]) as run:
                with self.assertRaisesRegex(ValueError, "plan changed"):
                    api["upgrade"]()
                self.assertFalse(any("-Su" in call.args[0] for call in run.call_args_list))

    def test_failed_prefetch_stops_before_install_and_luma(self):
        plan = subprocess.CompletedProcess([], 0, "LUMA-PKG|core|test|1024|1.2", "")
        failed = subprocess.CompletedProcess([], 1, "", "error: download failed")
        with patch.dict(api, parallel_config=lambda _: "/fixture.conf", fetch=Mock(side_effect=AssertionError)), \
             patch.object(subprocess, "run", side_effect=[plan, failed]) as run:
            with self.assertRaisesRegex(ValueError, "download failed"):
                api["update_all"]()
            self.assertEqual(run.call_count, 2)

    def test_combined_updates_report_partial_success(self):
        run = Mock(return_value="Arch complete.")
        install = Mock(return_value="Luma installed.")
        with patch.dict(api, upgrade=run, apply=install, installed=lambda: "v0.12.0",
                        fetch=lambda *a: "{}",
                        select=lambda _: ("v0.17.0",asset)):
            result = api["update_all"]()
            self.assertTrue(result["archUpdated"] and result["lumaUpdated"])
            install.assert_called_once_with("v0.17.0",asset)
        with patch.dict(api, upgrade=run, fetch=Mock(side_effect=ValueError("Offline"))):
            result = api["update_all"]()
            self.assertTrue(result["archUpdated"] and result["lumaError"])
            self.assertFalse(result["lumaUpdated"])

    def test_download_config_preserves_signature_policy(self):
        conf = "[options]\nSigLevel = Required DatabaseOptional\nParallelDownloads = 1\n[core]\nServer = https://example.test/core\n"
        with patch.object(subprocess,"check_output",return_value=conf):
            path = Path(api["parallel_config"](self.base))
            contents = path.read_text()
            self.assertIn("ParallelDownloads = 6",contents)
            self.assertIn("SigLevel = Required DatabaseOptional",contents)
            self.assertIn("Server = https://example.test/core",contents)
            self.assertNotIn("ParallelDownloads = 1",contents)

    def test_incomplete_check_warns_about_cached_source(self):
        sync = self.base / "temp/sync"
        sync.mkdir(parents=True)
        (sync / "core.db").write_bytes(b"fresh")
        cache = self.base / "cache/sync"
        cache.mkdir(parents=True)
        (cache / "custom.db").write_bytes(b"cached")
        with patch.object(subprocess, "check_output", side_effect=["core\ncustom\n",str(cache.parent)]), \
             patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([],0,"foo 2 -> 3\n","")) as query:
            rows, warning = api["incomplete_check"](str(sync.parent))
            self.assertIn("custom", warning)
            self.assertIn("cached",warning)
            self.assertEqual(rows, ["foo 2 -> 3"])
            self.assertEqual((sync / "custom.db").read_bytes(), b"cached")
            self.assertEqual((sync / "core.db").read_bytes(), b"fresh")
            self.assertIn("-Qu",query.call_args.args[0])


if __name__ == "__main__":
    unittest.main()
