"""The starter library: a part of the sample library that fits into one download of 2 GB (25.12.2026).

The whole library is 103 GB, and the setup's normal choice loaded all of it before the first note.
Most presets need little: half of them less than 20 MB, and many share their clips. This chooses the files:

 1. what the near layer plays by itself -- every single clip the near bank names and ten of each folder it draws from;
    the rooms Zodiacal's engine names; the credits;
 2. then a round over all packs, again and again: each pack takes the preset that is cheap in new data, that is far on
    the map from what the pack has already and that brings kinds of recordings (choir, rain on a roof, radio from
    space ...) it does not have or the starter is short of, until the budget is spent;
 3. what is still short of two clips of a kind, the smallest: Zodiacal draws its clips by kind. Clips the
    catalogue keeps out (clip_catalog.py: a hole, a click at the seam ...) do not count for that, nor the textures made
    since 22.12.2026, which Zodiacal's catalogue does not know.

Equal shares cost something: the 2 GB would hold 1,749 complete presets if only the cheapest next one counted, most of
them of a few packs. A preset is complete when every file it names is in: no other counts. Nothing is drawn at random, so
the same packs give the same list. The archive is one of its own with its own release tag: the published ones never
change. It holds copies of files that are also in the big ones, under the same paths.

    python Tools/library/make_starter.py                        # chooses, says what is complete, writes Deploy/starter.json
    python Tools/library/make_starter.py --archive [--library <folder>]
                                                                # packs it into dist/content, notes size and hash
Then run make_content_pack.py --emit-only, which writes the installer's lists. Nothing is uploaded: the archive has to be
on the release named below before a setup that offers it is given out.
"""
import argparse
import collections
import hashlib
import json
import math
import os
import re
import shutil
import sys
import zipfile

import clip_catalog

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DEPLOY = os.path.join(ROOT, "Deploy")
STARTER = os.path.join(DEPLOY, "starter.json")
TAG = "library-starter-1"                          # a changed starter is a new tag and a new archive
NAME = "AmbientSynth-library-starter-1.zip"
KINDS = "Textures|FieldRecordings|Wavetables|Impulses|Archive"
#: The rooms Zodiacal's engine names (GranularSynth/Core/src/Engine.cpp, RoomFiles).
ZODIACAL_ROOMS = ["room_%s" % n for n in ("chamber_00", "chamber_04", "hall_00", "hall_05", "cathedral_00", "cathedral_05",
                                          "cavern_00", "cavern_04", "plate_00", "plate_05", "bunker_00")]
ZODIACAL_ROOMS += ["real_air_aula_carolina_%s" % n for n in ("3m_0deg", "15m_90deg", "3m_180deg")]
#: Bytes of the archive at most: GitHub takes no asset of 2 GiB or more, and the setup says "2 GB".
BUDGET = 2_000_000_000
PER_FOLDER = 10        # recordings of a folder the near layer draws from
PER_KIND = 2           # recordings of every kind
#: A preset's price is its new bytes and this, so that one without new files still counts as something.
BASE_PRICE = 1e6
#: How much the distance on the map (0 .. 1), a kind new to the pack and a kind the starter is short of lower the price.
FAR, NEW_KIND, SHORT_KIND = 0.5, 0.1, 0.5
#: The textures' numbers from which on Zodiacal's catalogue (of 12.11.2026) knows none.
ZODIACAL_LAST = 6000


def library_sizes():
    """Every file of the published archives with its size, as the installer's list has them: {path: bytes}."""
    out = {}
    with open(os.path.join(DEPLOY, "content-list.txt"), encoding="utf-8") as f:
        for line in f:
            size, name = line.rstrip("\n").split(" ", 1)
            if size[0] != "=":
                out[name] = int(size)
    return out


def kind(path):
    """The kind of a recording by its name: "choir" of Textures/choir-00300_A3.flac; empty for tables and rooms."""
    m = re.match(r"(?:Textures|FieldRecordings)/(.+?)-\d", path)
    return m.group(1) if m else ""


class Preset:
    """A pack's preset as far as this needs it."""

    def __init__(self, pack, line, find):
        """Reads a line of a pack; find turns a name in it into the library's file."""
        field = line.split("|") + [""] * 9
        self.pack, self.name = pack, field[0]
        named = [x for k in (3, 4, 5, 8) for x in field[k].split(";") if x.strip()]
        self.files = {find(x) for x in named}
        self.kinds = {kind(x) for x in self.files} - {""}
        self.at = tuple(float(v) for v in field[2].split()[:2])   # its place on the map
        self.group = field[2].split()[-1]                         # and the group it was laid out in
        self.far = 0.5                                            # from what the pack has already


def presets(find):
    """The presets of every pack, in the packs' and their own order: {pack: [Preset]}."""
    out = {}
    folder = os.path.join(ROOT, "Library", "Packs")
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".ambientpack"):
            continue
        pack = ""
        with open(os.path.join(folder, name), encoding="utf-8") as f:
            for line in f:
                line = line.rstrip("\n")
                if line.startswith("pack "):
                    pack = line[5:].strip()
                    out[pack] = []
                elif "|" in line and not line.startswith("#"):
                    out[pack].append(Preset(pack, line, find))
    return out


def near_files(sizes, find):
    """What the near layer plays: the clips its bank names, and some of each folder, spread over the folder's names."""
    with open(os.path.join(ROOT, "Core", "src", "NearPresets.inc"), encoding="utf-8") as f:
        named = sorted(set(re.findall(r'"((?:%s)/[^"]+)"' % KINDS, f.read())))
    out = set()
    for n in named:
        if n.endswith("/"):
            there = sorted(x for x in sizes if x.startswith(n) and sizes[x] > 0)
            step = max(1.0, len(there) / PER_FOLDER)
            out |= {there[int(k * step)] for k in range(min(PER_FOLDER, len(there)))}
        else:
            out.add(find(n))
    return out


def choose(sizes):
    """The starter's files and the presets of every pack. @return (files, presets by pack, the presets taken)"""
    def find(name):
        """The library's file of a name in a pack or the bank: .flac for a .wav, too."""
        stem = os.path.splitext(name.strip().replace("../", ""))[0]
        there = next((stem + e for e in (".flac", ".wav") if stem + e in sizes), None)
        if there is None:
            sys.exit(f"named, but in no archive: {name}")
        return there

    packs = presets(find)
    have = near_files(sizes, find) | {find("Impulses/" + r) for r in ZODIACAL_ROOMS}
    # The texts: credits and sources whole, and beside every sound its own (.json, a few hundred bytes).
    texts = {n for n, s in sizes.items() if s == 0 and not n.endswith(".json")}
    room = BUDGET - 30_000_000   # for the texts and the archive's own directory
    spent = sum(sizes[n] for n in have)
    taken = {p: [] for p in packs}

    def price(p):
        """The bytes a preset would add."""
        return sum(sizes[x] for x in p.files if x not in have)

    def take(p):
        """Takes a preset: its files, and how far the pack's others are from what it has now."""
        nonlocal spent
        spent += price(p)
        have.update(p.files)
        taken[p.pack].append(p)
        for q in packs[p.pack]:
            q.far = min(q.far, math.dist(p.at, q.at))

    # The clips that would still make up PER_KIND of every kind, the smallest first: what has to be left of the budget.
    with open(os.path.join(ROOT, "Library", "tonality.json"), encoding="utf-8") as f:
        measured = json.load(f)
    by_kind = collections.defaultdict(list)
    for n, s in sorted(sizes.items(), key=lambda x: (x[1], x[0])):
        number = re.match(r"Textures/.+?-(\d+)_", n)
        known = number is None or int(number.group(1)) <= ZODIACAL_LAST
        if kind(n) and s > 0 and known and not clip_catalog.unusable(n, measured["clips"].get(n), measured.get("silent", ())):
            by_kind[kind(n)].append(n)

    def wanting(and_these=frozenset()):
        """The clips of the kinds that are short, were these files in as well."""
        out = []
        for names in by_kind.values():
            short = PER_KIND - sum(n in have or n in and_these for n in names)
            if short > 0:
                out += [n for n in names if n not in have and n not in and_these][:short]
        return out

    # 2. the rounds
    full = False
    while not full:
        short = {kind(n) for n in wanting()}
        for pack, packed in packs.items():
            known = set().union(*(p.kinds for p in taken[pack])) if taken[pack] else set()
            left = [p for p in packed if p not in taken[pack]]
            if not left:
                continue
            best = min(left, key=lambda p: ((price(p) + BASE_PRICE) / (1.0 + FAR * p.far + NEW_KIND * len(p.kinds - known)
                                                                       + SHORT_KIND * len(p.kinds & short)), p.name))
            if spent + price(best) + sum(sizes[n] for n in wanting(best.files)) > room:
                full = True
                break
            take(best)
    # 3. the kinds that are still short
    have.update(wanting())
    beside = {os.path.splitext(n)[0] + ".json" for n in have}
    return have | texts | {n for n in beside if n in sizes}, packs, taken


def report(files, packs, sizes):
    """Says what the list holds. @return how many presets are complete"""
    whole = {p: [x for x in packed if x.files <= files] for p, packed in packs.items()}
    count = sorted(len(v) for v in whole.values())
    complete, of = sum(count), sum(len(v) for v in packs.values())
    kinds = collections.Counter(kind(n) for n in files if n.endswith((".flac", ".wav"))) - collections.Counter([""])
    clips = sum(v for k, v in kinds.items() if k)
    groups = collections.Counter(x.group for v in whole.values() for x in v)
    played = {k for v in whole.values() for x in v for k in x.kinds}
    size = sum(sizes[n] for n in files)
    print(f"{complete} of {of} presets are complete, {count[0]} to {count[-1]} of a pack ({count[len(count) // 2]} in the "
          f"middle); {sum(1 for v in packs.values() for p in v if not p.files)} of them play no recording at all")
    print(f"of the {len(groups)} groups of the map {min(groups.values())} to {max(groups.values())} each; {len(played)} "
          f"kinds of recordings are played by a complete preset")
    print(f"{len(files)} files, {size / 1e9:.2f} GB: {clips} recordings of {len([k for k in kinds if k])} kinds, "
          + ", ".join(f"{sum(n.startswith(k + '/') and sizes[n] > 0 for n in files)} {k}"
                      for k in ("Wavetables", "Impulses", "Archive")))
    return complete, of


def pack(names, library, out):
    """Writes the archive, stored, and reads it back. @return (bytes, SHA-256)"""
    need = sum(os.path.getsize(os.path.join(library, n)) for n in names)
    free = shutil.disk_usage(out).free
    if free < 10 * need:
        sys.exit(f"only {free / 1e9:.0f} GB free on the disk of {out}")
    path = os.path.join(out, NAME)
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_STORED, allowZip64=True) as z:
        for n in names:
            # One date for all, so that the same files give the same archive.
            info = zipfile.ZipInfo(n, date_time=(2026, 12, 25, 0, 0, 0))
            info.external_attr = 0o644 << 16
            with open(os.path.join(library, n), "rb") as f:
                z.writestr(info, f.read())
    with zipfile.ZipFile(path) as z:
        if z.testzip() is not None or z.namelist() != names:
            sys.exit("the archive does not read back")
    if os.path.getsize(path) >= 2 ** 31:
        sys.exit("the archive is over GitHub's 2 GiB")
    with open(path, "rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    print(f"{path}: {os.path.getsize(path) / 1e9:.3f} GB, sha256 {digest}")
    return os.path.getsize(path), digest


def main():
    """Chooses the files, writes the list and, asked to, the archive."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--archive", action="store_true", help="pack the archive as well")
    ap.add_argument("--library", default=os.path.join(ROOT, "Library"), help="the folder that holds Textures ...")
    a = ap.parse_args()
    sizes = library_sizes()
    files, packs, _ = choose(sizes)
    complete, of = report(files, packs, sizes)
    names = sorted(files)
    entry = {"tag": TAG, "name": NAME, "bytes": 0, "sha256": "", "presets": complete, "presets_of": of, "files": names}
    if a.archive:
        for n in names:
            if sizes[n] and os.path.getsize(os.path.join(a.library, n)) != sizes[n]:
                sys.exit(f"not the file the archives hold: {n}")
        out = os.path.join(ROOT, "dist", "content")
        os.makedirs(out, exist_ok=True)
        entry["bytes"], entry["sha256"] = pack(names, a.library, out)
    elif os.path.exists(STARTER):
        with open(STARTER, encoding="utf-8") as f:
            old = json.load(f)
        if old["files"] == names:   # chosen again: the archive is the same
            entry["bytes"], entry["sha256"] = old["bytes"], old["sha256"]
        elif old["sha256"]:
            print("the list is another than the archive's: pack it again, and under a new name once it is published")
    with open(STARTER, "w", encoding="utf-8", newline="\n") as f:
        json.dump(entry, f, indent=1)
        f.write("\n")
    print(f"written: {STARTER}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
