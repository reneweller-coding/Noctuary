"""The library's next archive: what the presets play and the published archives do not hold (23.12.2026).

The sample library lies on the release library-v5 in archives of up to 1.8 GB (upload_library_assets.py), and an archive
that is up never changes: its hash is in every installer built since. Samples made later go up as further parts. This
finds them -- every file under Library/ that a pack or a built-in preset names and that no part of the manifest lists --
and writes them into the next part, stored under the same paths, and beside it the manifest with that part added.

Nothing is uploaded, and the installer's includes stay as they are: an installer that names an archive the release does
not hold yet fails at its download. After the upload: put the new manifest in place of the old one
(dist/content/content-manifest.json) and run make_content_pack.py --emit-only.

    python Tools/library/make_library_addon.py --check       # what is missing, nothing written
    python Tools/library/make_library_addon.py               # dist/content/AmbientSynth-library-v5-partN.zip
"""
import argparse
import collections
import glob
import hashlib
import json
import os
import re
import sys
import zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
LIB = os.path.join(ROOT, "Library")
OUT = os.path.join(ROOT, "dist", "content")
KINDS = "Textures|FieldRecordings|Wavetables|Impulses|Archive"
NAMED = re.compile(r"(?:\.\./)?((?:%s)/[^;|\"\n]+?\.(?:flac|wav))" % KINDS)
MaxBytes = 1800 * 1024 * 1024


def named():
    """The library files the packs, the built-ins and the near layer name: {path: how often}."""
    out = collections.Counter()
    files = glob.glob(os.path.join(LIB, "Packs", "*.ambientpack"))
    files += [os.path.join(ROOT, "Core", "src", n) for n in ("Presets.cpp", "NearPresets.inc")]
    for p in files:
        if os.path.exists(p):
            with open(p, encoding="utf-8", errors="replace") as f:
                out.update(NAMED.findall(f.read()))
    return out


def main():
    """Finds the missing files, writes the part and the manifest."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only say what is missing")
    a = ap.parse_args()
    with open(os.path.join(OUT, "content-manifest.json"), encoding="utf-8") as f:
        man = json.load(f)
    # Without the extension: a pack may say .wav where the archive holds the .flac.
    have = {os.path.splitext(n)[0] for p in man["parts"] for n in p["files"]}
    new, gone = [], []
    for n in sorted(named()):
        if os.path.splitext(n)[0] in have:
            continue
        there = next((c for c in (n, os.path.splitext(n)[0] + ".flac", os.path.splitext(n)[0] + ".wav")
                      if os.path.exists(os.path.join(LIB, c))), None)
        (new.append(there) if there else gone.append(n))
        if there and os.path.exists(os.path.join(LIB, os.path.splitext(there)[0] + ".json")):
            new.append(os.path.splitext(there)[0] + ".json")
    size = sum(os.path.getsize(os.path.join(LIB, n)) for n in new)
    kinds = collections.Counter(re.sub(r"-\d+_.*|[_-]?\d.*", "", n) for n in new)
    print(f"{len(have)} files in {len(man['parts'])} archives; {len(new)} new, {size / 1e6:.0f} MB")
    print("  " + ", ".join(f"{k} {c}" for k, c in kinds.most_common(12)))
    if gone:
        sys.exit(f"named but not in Library/: {len(gone)}, first {gone[:3]}")
    if a.check or not new:
        return 0
    if size > MaxBytes:
        sys.exit("more than one archive's worth: split it")
    name = f"AmbientSynth-library-{man['version']}-part{len(man['parts']) + 1}.zip"
    path = os.path.join(OUT, name)
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_STORED, allowZip64=True) as z:
        for n in new:
            z.write(os.path.join(LIB, n), arcname=n)
    with zipfile.ZipFile(path) as z:
        if z.testzip() is not None or sorted(z.namelist()) != sorted(new):
            sys.exit("the archive does not read back")
    with open(path, "rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    man["parts"].append({"name": name, "bytes": os.path.getsize(path), "sha256": digest, "files": new})
    with open(os.path.join(OUT, f"content-manifest-part{len(man['parts'])}.json"), "w", encoding="utf-8") as f:
        json.dump(man, f, indent=1)
    print(f"{path}: {os.path.getsize(path) / 1e6:.0f} MB, sha256 {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
