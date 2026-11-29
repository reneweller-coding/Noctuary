"""Source ratios that fit a consonant conductor (29.11.2026).

The user, on the dissonance that stayed: "Wenn wir die Intervalle doch schon im Vorhinein kennen, sollten wir dann die
Presets nicht besser so einstellen, dass es solche Dissonanzen gar nicht erst gibt?" A source on a ratio plays every
note of the conductor that far over it. Of the ten ratios only the octave sits on every degree of a scale; the fifth and
the fourth sit on six of seven, which the conductor's own ear catches (ClusterBrain::sourcesRub); a third or a sixth
fits about half the chords, a whole tone (9/8) puts a second over every note, 7/4 lies 31 cents under the scale's
minor seventh. Measured on the library: 55 % of the presets had a sounding source off the octaves, about 3 % on each
of the eight ratios -- drawn uniformly, never chosen.

So in a preset whose conductor is set for consonance (Consonance at least 0.5, where the vetoes apply) each such ratio
moves to the nearest perfect consonance: 9/8 -> 1/1, 6/5 and 5/4 -> 4/3, 8/5 and 5/3 -> 3/2, 7/4 -> 2/1. A preset set for
clusters (under 0.5) keeps its ratios: it asks for the rub.

    python Tools/library/consonant_ratios.py            # rewrite Library/Packs/*.ambientpack and Core/src/Presets.cpp
    python Tools/library/consonant_ratios.py --check    # count only

make_library.write_pack() runs every preset through consonant() as it writes it.
"""
import argparse
import glob
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MOVE = {"9/8": "1/1", "6/5": "4/3", "5/4": "4/3", "8/5": "3/2", "5/3": "3/2", "7/4": "2/1"}
RATIO = re.compile(r"(?<![a-z0-9_])(src[1-4]_ratio)=([0-9]+/[0-9]+)")


def consonance_of(settings):
    """The first conductor's Consonance in a preset's settings (the parameter's default, 0.7, when it is not set)."""
    m = re.search(r"(?:^|;)brain_consonance=([-0-9.eE]+)", settings)
    return float(m.group(1)) if m else 0.7


def consonant(settings):
    """
    The settings with every source ratio moved to the nearest perfect consonance, when the conductor is set for
    consonance.
    @param[in] settings  a preset's "key=value;..." text
    @return the text, changed or not, and how many ratios moved
    """
    if consonance_of(settings) < 0.5:
        return settings, 0
    moved = [0]

    def sub(m):
        new = MOVE.get(m.group(2))
        if new is None:
            return m.group(0)
        moved[0] += 1
        return "%s=%s" % (m.group(1), new)

    return RATIO.sub(sub, settings), moved[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="count, write nothing")
    a = ap.parse_args()
    presets = changed = ratios = 0
    for path in sorted(glob.glob(os.path.join(ROOT, "Library", "Packs", "*.ambientpack"))):
        text = open(path, encoding="utf-8", newline="").read()
        out = []
        for line in text.splitlines(keepends=True):
            parts = line.split("|")
            if len(parts) > 2 and not line.startswith("#"):
                presets += 1
                s, n = consonant(parts[1])
                if n:
                    changed += 1
                    ratios += n
                    parts[1] = s
                    line = "|".join(parts)
            out.append(line)
        if not a.check:
            open(path, "w", encoding="utf-8", newline="").write("".join(out))
    # the built-ins: each preset is one C string literal list; the settings are concatenated literals
    path = os.path.join(ROOT, "Core", "src", "Presets.cpp")
    text = open(path, encoding="utf-8", newline="").read()
    built = 0

    def fix_block(m):
        nonlocal built
        block = m.group(0)
        flat = re.sub(r'"\s*"', "", block)
        if consonance_of(flat) < 0.5:
            return block
        new, n = RATIO.subn(lambda r: "%s=%s" % (r.group(1), MOVE.get(r.group(2), r.group(2))), block)
        if any(r.group(2) in MOVE for r in RATIO.finditer(block)):
            built += 1
        return new

    text2 = re.sub(r'\{\s*"[^"]+",\s*(?:"[^"]*"\s*)+', fix_block, text)
    if not a.check:
        open(path, "w", encoding="utf-8", newline="").write(text2)
    print("packs: %d presets, %d changed (%d ratios); built-ins changed: %d%s" % (
        presets, changed, ratios, built, " (check only)" if a.check else ""))


if __name__ == "__main__":
    main()
