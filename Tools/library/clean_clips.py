"""Clips that are one note, in place of clips that are not (22.12.2026).

A preset's tonal clip is played on every note of the conductor (Pitch = Note) or held on the root or the fifth
(Pitch = Free). clip_pitch.py measured what the clips hold: in the median one 0.43 of the loudness is heard as
another note than the one in its name -- chords, seconds, glides -- and make_presets.py drew them by kind and timbre
without knowing. So in every pack preset (and built-in) a clip that is not one note gives way to one of its own category
(Drone String, Pipe Organ, ...) that is:

    score = foreign + away / 2 + roughest / 2        (clip_pitch.json; lower is cleaner)
    clean  up to 0.383, the cleanest sixth of the library as it was generated in September
    poor   over 0.50: these give way

Only in a category that has the clips for it, at least MinClean clean ones and MinShare of the whole: strings, organs,
guitars, winds, flutes, glass. Choirs, water tones, hulls keep theirs -- a partial off the harmonic row is
what they are, and five clean gongs for 480 slots would be the end of the gongs. Ice, bells and singing bowls had as few
and were made anew on 22.12.2026 (clips from number 06001 on; _Sources/StableAudio3/clean_gen.py), one note to a clip;
on 23.12.2026 twelve more kinds, gongs and wires among them (from 10001 on; clean_gen2.py). Choirs keep theirs: of
sixteen tries none was one note, voices beat against each other.
The stand-in is the nearest in pitch (an octave at most) and brightness, drawn by the preset's name; none sounds in more
than MaxUse slots, and none twice in one preset.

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


Clean, Poor = 0.383, 0.50        # the scores of a clip that may stand in, and of one that gives way
MinClean, MinShare = 14, 0.14    # what a category must hold for it
MaxUse, MaxStep = 25, 12         # slots a stand-in may fill, its own included; semitones it may lie away
MaxGap = 1.5                     # seconds of silence inside a stand-in (clip_catalog.py's MAX_GAP_TEXTURE)
# Presets that keep the clips they have: measured with the stand-ins on 24.12.2026 they were silent most of the time
# (measure_packs.silent_gap over eight decibels, before 0.7 and 0.6) -- the one gong rang once and nothing followed.
Keep = frozenset(("Cairn Basin", "Katabatic Bloom"))


def score(r):
    """How far a measured clip is from one note, 0 for one that is."""
    return r["foreign"] + 0.5 * r["away"] + 0.5 * r["roughest"]


class Swapper:
    """The measured clips by category, and the choice of a cleaner one."""

    def __init__(self, uses=()):
        """
        Reads clip_pitch.json (the scores) and tonality.json (the brightness).
        @param[in] uses  the clip names in the text to be rewritten, one for each slot
        """
        with open(os.path.join(ROOT, "Library", "clip_pitch.json"), encoding="utf-8") as f:
            pitch = {n: r for n, r in json.load(f).items() if r}
        with open(os.path.join(ROOT, "Library", "tonality.json"), encoding="utf-8") as f:
            ton = json.load(f)["clips"]
        self.gap = {os.path.basename(k): v.get("gap", 0.0) for k, v in ton.items()}
        self.bright = {os.path.basename(k): math.log2(max(60.0, v.get("centroid", 500.0))) for k, v in ton.items()}
        self.score = {n: score(r) for n, r in pitch.items() if r["tonal"] >= 0.15 and r["peaks"] > 0}
        by = collections.defaultdict(list)
        for n in pitch:
            by[kind(n)].append(n)
        self.best = {}
        for k, v in by.items():
            clean = sorted(n for n in v if self.score.get(n, 9.0) <= Clean and pitch[n]["other"] == 0)
            clean = [n for n in clean if self.gap.get(n, 0.0) <= MaxGap]
            if len(clean) >= MinClean and len(clean) >= MinShare * len(v):
                self.best[k] = clean
        self.used = collections.Counter(n for n in uses if n in self.score)
        self.stood_in = collections.Counter()

    def pick(self, name, preset, taken=()):
        """The clip to play in place of `name` in the preset, or `name` itself; `taken`: what the preset plays already."""
        k = kind(name)
        if k not in self.best or self.score.get(name, 0.0) <= Poor:
            return name
        want, lit = midi(name), self.bright.get(name, 9.0)

        def cost(n):
            h = int(hashlib.sha1((preset + "|" + n).encode()).hexdigest()[:6], 16) / 0xffffff
            return abs(midi(n) - want) + 5.0 * abs(self.bright.get(n, 9.0) - lit) + 5.0 * h + 0.4 * self.used[n]
        free = [n for n in self.best[k] if self.used[n] < MaxUse and n not in taken and abs(midi(n) - want) <= MaxStep]
        if not free:
            return name
        new = min(free, key=cost)
        self.used[new] += 1
        self.used[name] -= 1
        self.stood_in[new] += 1
        return new


def rewrite(text, swap, count):
    """A pack's (or Presets.cpp's) text with the clips exchanged."""
    out = []
    preset = ""
    for line in text.split("\n"):
        head = line.split("|", 1)[0]
        preset = head if "master_gain=" in line else preset
        there = CLIP.findall(line)
        chosen = {}

        def sub(m):
            if m.group(1) not in chosen:
                chosen[m.group(1)] = swap.pick(m.group(1), preset, set(there) | set(chosen.values()))
            new = chosen[m.group(1)]
            count["clips"] += 1
            count["changed"] += new != m.group(1)
            return "Textures/" + new
        out.append(line if preset in Keep else CLIP.sub(sub, line))
    return "\n".join(out)


def main():
    """Rewrites the packs and the built-ins, or counts."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", default="", help="write changed copies of the packs there instead")
    a = ap.parse_args()
    files = sorted(glob.glob(os.path.join(ROOT, "Library", "Packs", "*.ambientpack")))
    if not a.out:
        files.append(os.path.join(ROOT, "Core", "src", "Presets.cpp"))
    texts = {}
    for p in files:
        with open(p, encoding="utf-8", newline="") as f:
            texts[p] = f.read()
    swap, count = Swapper([n for x in texts.values() for n in CLIP.findall(x)]), collections.Counter()
    for p, text in texts.items():
        new = rewrite(text, swap, count)
        if a.check:
            continue
        q = os.path.join(a.out, os.path.basename(p)) if a.out else p
        if new != text or a.out:
            with open(q, "w", encoding="utf-8", newline="") as f:
                f.write(new)
    print(f"{count['changed']} of {count['clips']} tonal clips exchanged; {len(swap.stood_in)} clips stand in, "
          f"each at most {max(swap.stood_in.values(), default=0)} times")
    by = collections.Counter(kind(n) for n in swap.stood_in.elements())
    print("  " + ", ".join(f"{k} {n}" for k, n in by.most_common()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
