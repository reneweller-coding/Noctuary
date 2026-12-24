"""Tries the installer's sample library download (Deploy/content-install.iss) on a library of three tiny archives.

A setup of nothing but that part is compiled with the lists make_content_pack.py writes, the archives stand on a web
server of this process, and the setup runs silently into a folder of its own: what it fetches is what the server saw.
Nothing is installed on the machine (no uninstaller, no registry, everything under work/installer-test).

    python Tools/library/test_installer_content.py        # half a minute; needs Inno Setup
"""
import functools
import glob
import hashlib
import http.server
import os
import shutil
import subprocess
import sys
import threading
import zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import make_content_pack  # noqa: E402

WORK = os.path.join(ROOT, "work", "installer-test")
SCRIPT = r"""
#define ContentBaseUrl "http://127.0.0.1:{port}"
[Setup]
AppName=Noctuary content test
AppVersion=1
DefaultDirName={{param:Lib}}
OutputDir=.
OutputBaseFilename=test-setup
PrivilegesRequired=lowest
Uninstallable=no
ArchiveExtraction=auto
[CustomMessages]
{messages}
[Types]
Name: "full"; Description: "full"
[Components]
Name: "packs"; Description: "packs"; Types: full
Name: "packs\content"; Description: "content"; Types: full
[Tasks]
Name: "none"; Description: "a page before the last one, as in the real setup"
[Files]
#include "content-files.iss"
Source: "content-list.txt"; Flags: dontcopy
[Code]
function LibDir(Param: String): String;
begin
  Result := ExpandConstant('{{param:Lib}}');
end;
#include "content-install.iss"
"""


def make_library(lib, served):
    """Three archives of four files each, two sounds and two texts. @return the manifest"""
    parts = []
    for p in range(1, 4):
        name = f"test-part{p}.zip"
        files = [f"Textures/bell-{p}_D#3.flac", f"FieldRecordings/sea {p}.wav", f"Textures/bell-{p}_D#3.json", f"Archive/NOTE{p}.md"]
        with zipfile.ZipFile(os.path.join(served, name), "w", zipfile.ZIP_STORED) as z:
            for i, n in enumerate(files):
                path = os.path.join(lib, n)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(os.urandom(1000 * p + 100 * i))
                z.write(path, n)
        with open(os.path.join(served, name), "rb") as f:
            data = f.read()
        parts.append({"name": name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "files": files})
    return {"version": "test", "parts": parts}


def same(a, b, files):
    """Whether every file of the list is the same in both folders."""
    def read(d, n):
        try:
            with open(os.path.join(d, n), "rb") as f:
                return f.read()
        except OSError:
            return None
    return all(read(a, n) == read(b, n) is not None for n in files)


def main():
    """Runs the cases; the exit code says whether all of them held."""
    iscc = (glob.glob(r"C:\Program Files*\Inno Setup *\ISCC.exe") + [None])[0]
    if not iscc:
        sys.exit("Inno Setup not found")
    shutil.rmtree(WORK, ignore_errors=True)
    lib, served, target = (os.path.join(WORK, d) for d in ("library", "served", "installed"))
    for d in (lib, served):
        os.makedirs(d)
    manifest = make_library(lib, served)
    asked = []

    class Handler(http.server.SimpleHTTPRequestHandler):
        """Serves the archives and notes which were asked for."""
        def do_GET(self):
            """Notes the archive, then serves it."""
            asked.append(os.path.basename(self.path))
            super().do_GET()

        def log_message(self, *a):
            """Quiet."""

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Handler, directory=served))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    make_content_pack.write_installer_include(manifest, WORK, lib)
    with open(os.path.join(ROOT, "Deploy", "Noctuary.iss"), encoding="utf-8") as f:
        messages = "".join(x[3:] for x in f if x.startswith(("en.Content", "en.DownloadFailed")))
    with open(os.path.join(WORK, "test.iss"), "w", encoding="utf-8") as f:
        f.write(SCRIPT.format(port=server.server_address[1], messages=messages))
    # A copy, because an include is looked for beside the file that includes it: there it finds this test's lists.
    shutil.copy(os.path.join(ROOT, "Deploy", "content-install.iss"), WORK)
    built = subprocess.run([iscc, "/Q", os.path.join(WORK, "test.iss")], capture_output=True, text=True)
    if built.returncode:
        sys.exit("the test setup does not compile:\n" + built.stdout + built.stderr)
    every = [n for p in manifest["parts"] for n in p["files"]]
    failed = 0

    def case(what, wanted, whole=True):
        """One run of the setup: it has to fetch exactly these parts, and leave the library whole."""
        nonlocal failed
        asked.clear()
        rc = subprocess.run([os.path.join(WORK, "test-setup.exe"), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART",
                             "/Lib=" + target, "/LOG=" + os.path.join(WORK, "setup.log")], timeout=120).returncode
        got = sorted({int(a[9:-4]) for a in asked})
        ok = rc == 0 and got == wanted and (not whole or same(lib, target, every))
        failed += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {what}: fetched {got}, wanted {wanted}, exit {rc}")

    case("nothing here yet", [1, 2, 3])
    case("everything here", [])
    os.remove(os.path.join(target, "FieldRecordings", "sea 2.wav"))
    case("a recording of the second missing", [2])
    with open(os.path.join(target, "Textures", "bell-3_D#3.flac"), "ab") as f:
        f.write(b"x")
    case("a recording of the third of another length", [3])
    with open(os.path.join(target, "Archive", "NOTE1.md"), "ab") as f:
        f.write(b"x")
    case("a text written anew", [], whole=False)
    shutil.copy(os.path.join(lib, "Archive", "NOTE1.md"), os.path.join(target, "Archive", "NOTE1.md"))
    os.remove(os.path.join(target, "Textures", "bell-1_D#3.flac"))
    os.remove(os.path.join(served, "test-part1.zip"))
    case("the archive gone from the server: the rest installs", [1], whole=False)
    server.shutdown()
    print("all as wanted" if not failed else f"{failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
