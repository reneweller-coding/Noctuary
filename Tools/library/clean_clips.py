"""Clips that are one note, in place of clips that are not (22.12.2026).

A preset's tonal clip is played on every note of the conductor (Pitch = Note) or held on the root or the fifth
(Pitch = Free). clip_pitch.py measured what the 5748 clips hold: in the median one 0.43 of the loudness is heard as
another note than the one in its name -- chords, seconds, glides -- and make_presets.py drew them by kind and timbre
without knowing. So in every pack preset (and built-in) a clip of the worse half of its own category (Choir, Gong, ...)
gives way to one of the category's best third: the nearest in pitch and brightness, drawn by the preset's name so that
a pack does not end up on a handful of clips. The kind of sound stays, and so does a clip nobody hears as a note
(a slot under 0.1, or one whose clip is noise).

    score = foreign + away / 2 + roughest / 2        (clip_pitch.json; lower is cleaner)

    python Tools/library/clean_clips.py --out <dir>      # write changed copies of the packs there (to compare)
    python Tools/library/clean_clips.py                  # rewrite Library/Packs/*.ambientpack and Core/src/Presets.cpp
    python Tools/library/clean_clips.py --check          # count only
"""
import argparse
import collections
import glob
import hashlib
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CLIP = re.compile(r"Textures/([a-z\-]+?-\d+_[A-G]#?-?\d\.flac)")
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def midi(name):
    """The MIDI note at the end of a clip's name."""
    m = re.search(r"_([A-G]#?)(-?\d)\.\w+$", name)
    return 12 * (int(m.group(2)) + 1) + NAMES.index(m.group(1))


def kind(name):
    """The clip's category."""
    return re.sub(r"-\d+_.*", "", name)


class Swapper:
    """The measured clips by category, and the choice of a cleaner one."""

    def __init__(self):
        """Reads clip_pitch.json (the scores) and tonality.json (the brightness)."""
        self.pitch = json.load(open(os.path.join(ROOT, "Library", "clip_pitch.json"), encoding="utf-8"))
        ton = json.load(open(os.path.join(ROOT, "Library", "tonality.json"), encoding="utf-8"))["clips"]
        self.bright = {os.path.basename(k): math.log2(max(60.0, v.get("centroid", 500.0))) for k, v in ton.items()}
        self.score = {n: r["foreign"] + 0.5 * r["away"] + 0.5 * r["roughest"] for n, r in self.pitch.items()}
        by = collections.defaultdict(list)
        for n, r in self.pitch.items():
            if r["tonal"] >= 0.15 and r["peaks"] > 0:
                by[kind(n)].append(n)
        self.best, self.worse = {}, {}
        for k, v in by.items():
            v.sort(key=lambda n: (self.score[n], n))
            self.best[k] = v[:max(8, len(v) // 3)]
            self.worse[k] = set(v[len(v) // 2:])
        self.used = collections.Counter()

    def pick(self, name, preset):
        """The clip to play in place of `name` in the preset, or `name` itself."""
        k = kind(name)
        if name not in self.worse.get(k, ()):
            return name
        want, lit = midi(name), self.bright.get(name, 9.0)

        def cost(n):
            h = int(hashlib.sha1((preset + "|" + n).encode()).hexdigest()[:6], 16) / 0xffffff
            return abs(midi(n) - want) + 5.0 * abs(self.bright.get(n, 9.0) - lit) + 5.0 * h + 0.15 * self.used[n]
        new = min(self.best[k], key=cost)
        self.used[new] += 1
        return new


def rewrite(text, swap, count):
    """A pack's (or Presets.cpp's) text with the clips exchanged."""
    out = []
    preset = ""
    for line in text.split("\n"):
        head = line.split("|", 1)[0]
        preset = head if "master_gain=" in line else preset

        def sub(m):
            new = swap.pick(m.group(1), preset)
            count["clips"] += 1
            count["changed"] += new != m.group(1)
            return "Textures/" + new
        out.append(CLIP.sub(sub, line))
    return "\n".join(out)


def main():
    """Rewrites the packs and the built-ins, or counts."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", default="", help="write changed copies of the packs there instead")
    a = ap.parse_args()
    swap, count = Swapper(), collections.Counter()
    files = sorted(glob.glob(os.path.join(ROOT, "Library", "Packs", "*.ambientpack")))
    if not a.out:
        files.append(os.path.join(ROOT, "Core", "src", "Presets.cpp"))
    for p in files:
        with open(p, encoding="utf-8", newline="") as f:
            text = f.read()
        new = rewrite(text, swap, count)
        if a.check:
            continue
        q = os.path.join(a.out, os.path.basename(p)) if a.out else p
        if new != text or a.out:
            with open(q, "w", encoding="utf-8", newline="") as f:
                f.write(new)
    print(f"{count['changed']} of {count['clips']} tonal clips exchanged; {len(swap.used)} clips stand in, "
          f"each at most {max(swap.used.values(), default=0)} times")
    return 0


if __name__ == "__main__":
    sys.exit(main())
