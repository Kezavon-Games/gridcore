"""Tests for tools/release.py: the download has exactly the named files, none of the game's."""
import os
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import release  # noqa: E402


class Release(unittest.TestCase):
    def test_files(self):
        root = release.ROOT
        with tempfile.TemporaryDirectory() as t:
            for name, d in release.DEVICES.items():
                strip, build, d["build"] = d["strip"], d["build"], os.path.join(t, "bin", "")
                os.makedirs(d["build"], exist_ok=True)
                d["strip"] = os.path.join(t, "strip")
                with open(d["strip"], "w") as f:
                    f.write('#!/bin/sh\ncp "$3" "$2"\n')
                os.chmod(d["strip"], 0o755)
                for p in d["programs"]:
                    open(os.path.join(d["build"], p), "w").write("program")
                try:
                    release.main([os.path.join(t, "out"), name, "--zip"])
                finally:
                    d["strip"], d["build"] = strip, build
                top = os.path.join(t, "out", name)
                want = {"README.txt"} | set(d["files"]) | {d["dir"] + "/" + p for p in d["programs"]} | \
                    {d["dir"] + "/" + p for p in release.LICENSES} | {d["dir"] + "/pack/" + p for p in list(release.PACK) + list(release.TEXTS)}
                self.assertEqual(set(release.files_of(top)), want)
                self.assertEqual(set(zipfile.ZipFile(os.path.join(t, "out", "gridcore-%s-%s.zip" % (release.version(), name))).namelist()), want)
                self.assertNotIn("@", open(os.path.join(top, "README.txt")).read())
        with self.assertRaises(SystemExit):
            release.main([os.path.join(root, "x"), "miyoo"])


if __name__ == "__main__":
    unittest.main()
