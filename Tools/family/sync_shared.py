"""The family's shared files: one home for each, and copies made from it in the other instruments (24.12.2026).

Noctuary, Empyrean and Zodiacal stand in repositories of their own, public one by one, and each builds alone; so what
they share is checked in with each. Every such file has one home. A change is made there and this script writes the
copies; a copy is never edited. It holds them together where they had drifted apart by hand-copying (a correction made
in one instrument and missing in the next).

    python Tools/family/sync_shared.py             write the copies from their homes (needs the folders side by side)
    python Tools/family/sync_shared.py --check      exit 1 and name what differs; a test in every instrument

What a copy changes: the namespace and the macros' prefix (ambient / AMBIENT_, additiv / ADDITIV_, granular /
GRANULAR_), the names listed under RENAME, and a line that says where the file's home is. The check needs no sibling:
Tools/family/shared.json, written with the copies, holds the hash of every shared file without those differences, so a
repository alone notices an edited copy. Where the siblings are there, it compares with the homes as well.

Not here: the conductor (sync_brain.py, a template with parts for single instruments), and Noctuary's own files that
Empyrean and Zodiacal build byte for byte in Noctuary's namespace (sync_near.py, sync_filter.py). Standard library only.
"""
import argparse
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
#: instrument -> (its folder beside the others, its namespace, its name)
FAMILY = {"noctuary": ("AmbientSynth", "ambient", "Noctuary"), "empyrean": ("AdditivAmbientSynth", "additiv", "Empyrean"),
          "zodiacal": ("GranularSynth", "granular", "Zodiacal")}
ALL = ("empyrean", "zodiacal")
#: (the file with @ for the namespace, its home, the instruments with a copy)
SHARED = (
    ("Core/include/@/Constants.h", "noctuary", ALL), ("Core/include/@/Dsp.h", "noctuary", ALL),
    ("Core/include/@/Simd.h", "noctuary", ALL), ("Core/include/@/Oversample.h", "noctuary", ALL),
    ("Core/include/@/Tuning.h", "noctuary", ALL), ("Core/src/Tuning.cpp", "noctuary", ALL),
    ("Core/include/@/ToneEq.h", "noctuary", ALL), ("Core/include/@/MeterLanes.h", "noctuary", ALL),
    ("Core/include/@/Balance.h", "noctuary", ALL), ("Core/src/Balance.cpp", "noctuary", ALL),
    ("Core/include/@/Image.h", "noctuary", ALL), ("Core/src/Image.cpp", "noctuary", ALL),
    ("Core/include/@/Effects.h", "noctuary", ALL), ("Core/src/Effects.cpp", "noctuary", ALL),
    ("Core/include/@/Tame.h", "noctuary", ("empyrean",)), ("Core/include/@/BassRest.h", "noctuary", ("empyrean", "zodiacal")),
    ("Core/include/@/PieceTone.h", "noctuary", ("empyrean", "zodiacal")),
    ("Core/include/@/LibraryFolder.h", "noctuary", ALL),
    ("Core/include/@/Convolution.h", "noctuary", ("zodiacal",)), ("Core/src/Convolution.cpp", "noctuary", ("zodiacal",)),
    ("Core/include/@/Listening.h", "noctuary", ALL), ("Core/include/@/ScoreNotes.h", "noctuary", ALL),
    ("Core/include/@/Near.h", "noctuary", ("zodiacal",)),   # Empyrean builds Noctuary's own (sync_near.py)
    ("Core/include/@/Limiter.h", "empyrean", ("zodiacal",)), ("Core/src/Limiter.cpp", "empyrean", ("zodiacal",)),
    ("Core/include/@/Route.h", "empyrean", ("zodiacal",)), ("Core/src/Route.cpp", "empyrean", ("zodiacal",)),
    ("Core/include/@/Sun.h", "empyrean", ("zodiacal",)), ("Core/src/Sun.cpp", "empyrean", ("zodiacal",)),
    ("Plugin/Frame.h", "noctuary", ALL), ("Plugin/Frame.cpp", "noctuary", ALL), ("Plugin/JamNotes.h", "noctuary", ALL),
    ("Plugin/Jam.h", "noctuary", ALL), ("Plugin/Jam.cpp", "noctuary", ALL),
    ("Plugin/Tape.h", "noctuary", ALL), ("Plugin/Tape.cpp", "noctuary", ALL),
    ("Plugin/ScoreCues.h", "noctuary", ALL), ("Plugin/ScoreCues.cpp", "noctuary", ALL),
    ("Plugin/AudioStart.h", "noctuary", ALL), ("Plugin/AudioStart.cpp", "noctuary", ALL),
    ("Plugin/NightDesk.h", "noctuary", ALL), ("Plugin/NightDesk.cpp", "noctuary", ALL),
    ("Plugin/Relaunch.h", "empyrean", ("zodiacal",)), ("Plugin/Relaunch.cpp", "empyrean", ("zodiacal",)),
    ("Tools/renderapp/RenderKit.h", "noctuary", ALL), ("Tools/renderapp/RenderKit.cpp", "noctuary", ALL),
    ("Tools/renderapp/RenderWindow.h", "noctuary", ALL), ("Tools/renderapp/RenderWindow.cpp", "noctuary", ALL),
    ("Tools/renderapp/Mp3Writer.h", "noctuary", ALL), ("Tools/renderapp/Mp3Writer.cpp", "noctuary", ALL),
    ("Tests/TestRate.h", "noctuary", ALL),
    ("Tools/family/sync_shared.py", "noctuary", ALL), ("Tools/family/check_constants.py", "noctuary", ALL),
    ("Tools/family/family_constants.py", "noctuary", ALL),
)
#: names that mean the same thing and are called differently: file -> {instrument: name}
RENAME = {"Core/src/Route.cpp": {"empyrean": "preset", "zodiacal": "factoryPreset"}}
MANIFEST = os.path.join(HERE, "shared.json")


def path_in(who, name):
    """The file in an instrument's repository, relative to it."""
    return name.replace("@", FAMILY[who][1])


def text(path):
    """A file's text with LF line endings, and the ending it has."""
    with open(path, "rb") as f:
        data = f.read()
    return data.decode("utf-8").replace("\r\n", "\n"), "\r\n" if b"\r\n" in data else "\n"


def neutral(who, name, s):
    """A file's text without what differs between a home and its copies."""
    ns = FAMILY[who][1]
    s = re.sub(r" \*\n \* @note Shared by the family; its home is [^\n]*\n", "", s)
    if name.endswith(".py"):
        return s
    s = re.sub(r"\b%s(?=::|/)|(?<=namespace )%s\b" % (ns, ns), "@NS@", s).replace(ns.upper() + "_", "@NS@_")
    if name in RENAME:
        s = re.sub(r"\b%s\( " % RENAME[name][who], "@PRESET@( ", s)
    return s


def written(who, home, name, s):
    """The neutral text as an instrument's copy."""
    if name.endswith(".py"):
        return s
    ns = FAMILY[who][1]
    s = s.replace("@NS@_", ns.upper() + "_").replace("@NS@", ns)
    if name in RENAME:
        s = s.replace("@PRESET@( ", RENAME[name][who] + "( ")
    note = " *\n * @note Shared by the family; its home is %s's %s: change it there, then Tools/family/sync_shared.py.\n" % (
        FAMILY[home][2], os.path.basename(name))
    head = s.index(" * @author")
    return s[:head] + note + s[head:]


def main():
    """Writes the copies, or checks them."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only compare, exit 1 on a difference")
    ap.add_argument("--to", choices=ALL, help="write the copies of one instrument only")
    args = ap.parse_args()
    me = next(k for k, v in FAMILY.items() if os.path.isdir(os.path.join(REPO, "Core", "include", v[1])))
    root = os.path.dirname(REPO)
    there = {k: os.path.join(root, v[0]) for k, v in FAMILY.items() if os.path.isdir(os.path.join(root, v[0], "Core", "include", v[1]))}
    there[me] = REPO
    bad = []
    if not args.check:
        if len(there) < len(FAMILY):
            sys.exit("sync_shared: the instruments' folders have to stand side by side to write the copies")
        hashes = {}
        for name, home, copies in SHARED:
            s = neutral(home, name, text(os.path.join(there[home], path_in(home, name)))[0])
            hashes[name] = hashlib.sha256(s.encode()).hexdigest()
            for who in copies:
                if args.to not in (None, who):
                    continue
                dst = os.path.join(there[who], path_in(who, name))
                old, eol = text(dst) if os.path.isfile(dst) else ("", "\n")
                new = written(who, home, name, s)
                if new != old:
                    with open(dst, "wb") as f:
                        f.write(new.replace("\n", eol).encode("utf-8"))
                    print("wrote", os.path.relpath(dst, root))
        for who in FAMILY:
            if args.to not in (None, who) and who != "noctuary":
                continue
            mine = {n: hashes[n] for n, home, copies in SHARED if who == home or who in copies}
            with open(os.path.join(there[who], "Tools", "family", "shared.json"), "w", encoding="utf-8", newline="\n") as f:
                json.dump(mine, f, indent=1)
                f.write("\n")
        print("sync_shared: %d files" % len(SHARED))
        return 0
    with open(MANIFEST, encoding="utf-8") as f:
        hashes = json.load(f)
    count = 0
    for name, home, copies in SHARED:
        if me != home and me not in copies:
            continue
        count += 1
        mine = neutral(me, name, text(os.path.join(REPO, path_in(me, name)))[0])
        if hashlib.sha256(mine.encode()).hexdigest() != hashes.get(name):
            bad.append("%s differs from Tools/family/shared.json%s" % (
                path_in(me, name), ": run sync_shared.py" if me == home else ": a copy; its home is " + FAMILY[home][2]))
        for who in (home,) + tuple(copies):
            other = os.path.join(there[who], path_in(who, name)) if who in there else ""
            if who != me and os.path.isfile(other) and neutral(who, name, text(other)[0]) != mine:
                bad.append("%s differs from %s's" % (path_in(me, name), FAMILY[who][2]))
    print("sync_shared: %d files in sync" % count if not bad else "sync_shared:\n  " + "\n  ".join(bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
