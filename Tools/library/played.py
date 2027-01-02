"""The presets as the conductor plays them: ten octave bands each, into work/library/played.json.

The library's table (measure_packs.py, work/library/packs.json) is taken from three held notes (45, 52, 59). What a preset
holds in the bass when it PLAYS is another matter: over 48 presets of the journeys the table's share under 177 Hz and the
played one had a rank correlation of 0.23, so nothing chosen by the table could look after the foundation (02.01.2027).

    python Tools/library/played.py NAMES.txt      the presets of the file, one name a line
    python Tools/library/played.py --journeys DIR every preset the journeys of a folder name
    --jobs N   renders at once (3)     --again    measure what is there already

Each plays 60 s with nobody at the keys, its first 15 left out; about eight seconds a preset and core. What is measured is
kept after every twenty, so a run that was stopped goes on where it was.
"""
import argparse
import concurrent.futures
import glob
import json
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RENDER = os.path.join(ROOT, "bin", "msvc", "ambient_render.exe")
LIBRARY = os.path.join(ROOT, "Library")   # said outright: a program outside the tree found an old one in ProgramData
OUT = os.path.join(ROOT, "work", "library", "played.json")
EXE = [RENDER]   # another build than the one in bin with --exe


def bands(name):
    """(name, its ten bands in dB), None for a preset that could not be rendered."""
    flags = 0x4000 | 0x08000000 if os.name == "nt" else 0   # below normal, and no window
    p = subprocess.run([EXE[0], "--preset", name, "--skip", "15", "--seconds", "45", "--measure", "--bands"],
                       capture_output=True, text=True, encoding="utf-8", errors="replace", creationflags=flags,
                       env=dict(os.environ, AMBIENT_MUTE="1", AMBIENT_LIBRARY=LIBRARY,
                                AMBIENT_PACKS=os.path.join(LIBRARY, "Packs")))
    row = next((x for x in p.stdout.splitlines() if x.startswith("bands:")), None)
    return name, [float(x) for x in row[6:].split()] if row and p.returncode == 0 else None


def journeys_names(folder):
    """Every preset the journeys of a folder name, sorted."""
    names = set()
    for path in glob.glob(os.path.join(folder, "*.journey")):
        with open(path, encoding="utf-8") as f:
            names.update(x.split("|")[0].strip() for x in f if "|" in x and not x.startswith("#"))
    return sorted(names)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("names", nargs="?")
    ap.add_argument("--journeys")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--again", action="store_true")
    ap.add_argument("--exe", default=RENDER, help="another build than the one in bin")
    a = ap.parse_args()
    EXE[0] = os.path.abspath(a.exe)
    if a.journeys:
        names = journeys_names(a.journeys)
    elif a.names:
        with open(a.names, encoding="utf-8") as f:
            names = [x.strip() for x in f if x.strip()]
    else:
        sys.exit("which presets? a file of names, or --journeys DIR")
    have = {}
    if os.path.exists(a.out):
        with open(a.out, encoding="utf-8") as f:
            have = json.load(f)
    todo = [n for n in names if a.again or n not in have]
    print("%d presets, %d to measure" % (len(names), len(todo)), flush=True)
    began, failed = time.time(), []
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for k, (n, b) in enumerate(ex.map(bands, todo), 1):
            if b is None:
                failed.append(n)
            else:
                have[n] = b
            if k % 20 == 0 or k == len(todo):
                with open(a.out + ".tmp", "w", encoding="utf-8") as f:
                    json.dump(have, f)
                os.replace(a.out + ".tmp", a.out)
            if k % 100 == 0 or k == len(todo):
                print("%d / %d, %.0f s, %d failed" % (k, len(todo), time.time() - began, len(failed)), flush=True)
    if failed:
        sys.exit("not rendered: " + ", ".join(failed[:20]))


if __name__ == "__main__":
    main()
