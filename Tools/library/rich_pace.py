"""The conductors at Robert Rich's pace (29.11.2026).

The user, on a single pure tone that stood for minutes and outshone everything in Far Relay: "Genau solche Töne finde
ich als eher problematisch und kann vergleichbares z.B. bei Rich eher nicht finden", and then for the holds "eher bei
6-10 Sekunden (schon um näher an Rich ranzukommen)". The library's conductors held a note a median 223 .. 529 s (Hold
Min .. Max; 95 % of the presets over a minute) and decided once in 20 .. 100 s. Rich's 159 arhythmic recordings, measured
by GranularSynth/Tools/presets/rich_measure.py: a note stands a median 6 .. 7.5 s (upper quartile 10 .. 12, the tenth
decile 18 .. 21), 5 .. 8 sound together, the harmony moves 7 .. 15 times a minute.

So every preset's first conductor holds its notes 6 .. 10 s (Layers off, so the colours do not halve that), its lowest
voice -- the pedal -- 22 .. 38 s (Bass Hold 3.75), and decides every 8 / Density seconds, which keeps its Density
sounding (Autoplay's Every as well, which times Chords mode's exchanges, off the clock); the second conductor, mostly the low one, holds 20 .. 40 s at 30 / its Density; Overlap -- how long a leaving
note stays beside its successor -- at most 2.5 s (it reached 37). The conductor's onset guard follows the pace (no
longer three seconds between two onsets where the mean gap is two).

    python Tools/library/rich_pace.py            # rewrite Library/Packs/*.ambientpack and Core/src/Presets.cpp
    python Tools/library/rich_pace.py --check

make_library.write_pack() runs every preset through paced() as it writes it.
"""
import argparse
import glob
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def _get(settings, key, default):
    m = re.search(r"(?:^|;)%s=([-0-9.eE]+)" % re.escape(key), settings)
    return float(m.group(1)) if m else default


def _set(settings, key, value):
    text = ("%.4g" % value)
    if re.search(r"(?:^|;)%s=" % re.escape(key), settings):
        return re.sub(r"((?:^|;)%s=)[^;]*" % re.escape(key), lambda m: m.group(1) + text, settings, count=1)
    return settings.rstrip(";") + ";%s=%s" % (key, text)


def paced(settings):
    """
    A preset's conductors at Rich's pace (the module's docstring).
    @param[in] settings  the preset's "key=value;..." text
    @return the text with the holds, rates, Bass Hold, Layers and Overlap set
    """
    s = settings
    density = max(4.0, _get(s, "brain_density", 4.0))
    s = _set(s, "brain_hold_min", 6.0)
    s = _set(s, "brain_hold_max", 10.0)
    s = _set(s, "brain_rate", max(2.0, round(8.0 / density, 2)))
    # Chords mode exchanges a voice every Autoplay "Every" (a median 126 s in the library: a note lived eight
    # minutes there); the same pace, off the clock
    s = _set(s, "auto_rate", max(2.0, round(8.0 / density, 2)))
    s = re.sub(r"((?:^|;)auto_sync=)[^;]*", lambda m: m.group(1) + "Free", s)
    s = _set(s, "brain_bass_hold", 3.75)
    s = _set(s, "brain_layers", 0.0)
    s = _set(s, "brain_overlap", min(2.5, _get(s, "brain_overlap", 0.0)))
    d2 = max(1.0, _get(s, "brain2_density", 3.0))
    s = _set(s, "brain2_hold_min", 20.0)
    s = _set(s, "brain2_hold_max", 40.0)
    s = _set(s, "brain2_rate", max(2.0, round(30.0 / d2, 1)))
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="count, write nothing")
    a = ap.parse_args()
    presets = 0
    for path in sorted(glob.glob(os.path.join(ROOT, "Library", "Packs", "*.ambientpack"))):
        text = open(path, encoding="utf-8", newline="").read()
        out = []
        for line in text.splitlines(keepends=True):
            parts = line.split("|")
            if len(parts) > 2 and not line.startswith("#"):
                presets += 1
                parts[1] = paced(parts[1])
                line = "|".join(parts)
            out.append(line)
        if not a.check:
            open(path, "w", encoding="utf-8", newline="").write("".join(out))
    # the built-ins: the settings are concatenated literals; each key=value lives inside one of them
    path = os.path.join(ROOT, "Core", "src", "Presets.cpp")
    text = open(path, encoding="utf-8", newline="").read()
    built = [0]

    def fix(m):
        block = m.group(0)
        flat = re.sub(r'"\s*"', "", block)
        if "brain_hold_min=" not in flat:
            return block
        built[0] += 1
        density = max(4.0, _get(flat, "brain_density", 4.0))
        d2 = max(1.0, _get(flat, "brain2_density", 3.0))
        want = {"brain_hold_min": 6.0, "brain_hold_max": 10.0, "brain_rate": max(2.0, round(8.0 / density, 2)),
                "auto_rate": max(2.0, round(8.0 / density, 2)),
                "brain_bass_hold": 3.75, "brain_layers": 0.0, "brain2_hold_min": 20.0, "brain2_hold_max": 40.0,
                "brain2_rate": max(2.0, round(30.0 / d2, 1))}
        ov = _get(flat, "brain_overlap", None)
        if ov is not None:
            want["brain_overlap"] = min(2.5, ov)
        for k, v in want.items():   # only keys the preset sets; one it leaves out keeps the parameter's default
            block = re.sub(r"((?:\"|;)%s=)[^;\"]*" % re.escape(k), lambda mm: mm.group(1) + ("%.4g" % v), block)
        block = re.sub(r"((?:\"|;)auto_sync=)[^;\"]*", lambda mm: mm.group(1) + "Free", block)
        return block

    text2 = re.sub(r'\{\s*"[^"]+",\s*(?:"[^"]*"\s*)+', fix, text)
    if not a.check:
        open(path, "w", encoding="utf-8", newline="").write(text2)
    print("packs: %d presets paced; built-ins: %d%s" % (presets, built[0], " (check only)" if a.check else ""))


if __name__ == "__main__":
    main()
