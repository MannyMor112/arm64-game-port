#!/usr/bin/env python3
"""Tests of store.py with throw-away keys and a throw-away site. Usage: test_store.py"""
import base64, contextlib, io, json, os, subprocess, sys, tempfile, unittest
from unittest import mock
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import store

CERT, OTHER = "a" * 64, "b" * 64


def info(**k):
    return {"packageName": "org.example.game", "versionCode": 1, "versionName": "1.0", "minSdk": 29, "targetSdk": 36, "abis": ["arm64-v8a"],
            "debuggable": False, "launchable": True, "signers": [CERT], "size": 5, "sha256": "1" * 64, **k}


class StoreTest(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory(); self.addCleanup(t.cleanup); self.root = t.name
        os.makedirs(f"{self.root}/docs/store/img"); os.makedirs(f"{self.root}/store/games")
        with open(f"{self.root}/docs/store/img/i.webp", "wb") as f:
            f.write(b"picture")
        keys = {}
        for name in ("primary", "backup"):
            subprocess.run(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", f"{self.root}/catalog-{name}.pem"], check=True)
            der = subprocess.run(["openssl", "pkey", "-in", f"{self.root}/catalog-{name}.pem", "-pubout", "-outform", "DER"], check=True, stdout=subprocess.PIPE).stdout
            keys[name] = base64.b64encode(der).decode()
        for p in (mock.patch.object(store, "KEYS", self.root), mock.patch.object(store, "app_keys", lambda: keys)):
            p.start(); self.addCleanup(p.stop)
        self.write(self.game())

    def game(self, **k):
        return {"id": "game", "packageName": "org.example.game", "name": "Game", "summary": "s", "description": "d", "developer": "x", "category": "Action",
                "licencesUrl": "https://x/l", "sourceUrl": "https://x/s", "icon": "i.webp", "banner": "i.webp",
                "licences": [{"what": "Code", "id": "GPL-2.0-or-later"}],
                "rights": {"redistribution": "licence", "evidence": "Code GPL, data CC0, both in the COPYING file.", "checked": "2026-01-01"}, **k}

    def write(self, game):
        store.save(f"{self.root}/store/games/{game['id']}.json", game)

    def read(self):
        return store.load(f"{self.root}/store/games/game.json")

    def run_tool(self, *args, apk=None):
        out, err = io.StringIO(), io.StringIO()
        with mock.patch.object(store, "inspect", lambda _: apk or info()), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = store.main(["--site", self.root, *args])
        return code, out.getvalue() + err.getvalue()

    def ok(self, *args, **k):
        code, text = self.run_tool(*args, **k); self.assertEqual(code, 0, text); return text

    def refused(self, words, *args, **k):
        code, text = self.run_tool(*args, **k); self.assertEqual(code, 1, text); self.assertIn(words, text)

    def catalog(self):
        with open(f"{self.root}/docs/store/v1/catalog.json") as f:
            return store.open_envelope(f.read())

    def publish(self, *notes, **k):
        self.ok("add", "game", "x.apk", "--url", "https://x/a.apk", *notes, apk=info(**k)); self.ok("build")

    def test_publish_and_update(self):
        self.publish()
        first = self.catalog()
        self.assertEqual((first["sequence"], first["games"][0]["signers"]), (1, [CERT]))
        self.assertNotIn("rights", first["games"][0])
        self.assertIn("nothing changed", self.ok("build"))
        self.publish("--notes", "Better", versionCode=2, sha256="2" * 64)
        self.assertEqual((self.catalog()["sequence"], self.catalog()["games"][0]["release"]["changelog"]), (2, "Better"))
        self.ok("verify")

    def test_mistakes_that_strand_players(self):
        self.publish(versionCode=5)
        self.refused("another key", "add", "game", "x.apk", "--notes", "n", apk=info(versionCode=6, signers=[OTHER], sha256="2" * 64))
        self.refused("lower than", "add", "game", "x.apk", "--notes", "n", apk=info(versionCode=4, sha256="2" * 64))
        self.refused("already published", "add", "game", "x.apk", "--notes", "n", apk=info(versionCode=5, sha256="2" * 64))
        self.refused("package is", "add", "game", "x.apk", apk=info(packageName="org.other"))
        self.refused("debuggable", "add", "game", "x.apk", "--notes", "n", apk=info(versionCode=6, debuggable=True))
        self.refused("--notes", "add", "game", "x.apk", apk=info(versionCode=6, sha256="2" * 64))
        g = self.read(); g["signers"] = [OTHER]; self.write(g)
        self.refused("signer changed", "build")
        g["signers"] = [CERT]; g["release"]["versionCode"] = 4; self.write(g)
        self.refused("lower version", "build")

    def test_rights_gate(self):
        self.ok("add", "game", "x.apk", "--url", "https://x/a.apk")
        for change, words in (({"rights": None}, "rights.redistribution"), ({"rights": {"redistribution": "probably fine"}}, "rights.redistribution"),
                              ({"rights": {"redistribution": "licence", "evidence": "GPL", "checked": "x"}}, "rights.evidence"),
                              ({"sourceUrl": ""}, "GPL"), ({"licences": []}, "licences are missing")):
            with self.subTest(words):
                self.write({**self.read(), **self.game(), "signers": [CERT], "release": self.read()["release"], **change})
                self.refused(words, "build")

    def test_broken_entries(self):
        self.refused("no release", "build")
        self.publish()
        g = self.read(); self.write({**g, "id": "copy"})
        self.refused("same packageName", "check")
        os.remove(f"{self.root}/store/games/copy.json")
        self.write({**g, "icon": "missing.webp"}); self.refused("missing.webp", "check")

    def test_tampering(self):
        self.publish()
        path = f"{self.root}/docs/store/v1/catalog.json"
        e = store.load(path); p = json.loads(base64.b64decode(e["payload"])); p["games"][0]["name"] = "Evil"
        e["payload"] = base64.b64encode(json.dumps(p).encode()).decode(); store.save(path, e)
        self.refused("no signature", "verify")
        self.refused("no signature", "build")  # the sequence of a damaged catalog cannot be trusted

    def test_backup_key(self):
        self.ok("add", "game", "x.apk", "--url", "https://x/a.apk"); self.ok("build", "--key", "backup"); self.ok("verify")


if __name__ == "__main__":
    unittest.main()
