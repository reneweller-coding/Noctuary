"""Noctuary -- the journey templates: presets in a row, per pack and across the packs.

A journey (Core/include/ambient/Journey.h) is a plain text file of presets, each held for a
while drawn from a range and crossfaded into the next; the last one plays on when it is over. This
writes the templates the instrument ships in Library/Journeys, from the library's own
measurement (work/library/packs.json: the descriptors of every preset, fresh from the
rebuild) and the packs:

    python Tools/make_journeys.py                                   # every template
    python Tools/make_journeys.py --cache G:/.../work/library/packs.json

How a journey is composed stands in one place for the three synths (Family/tools/journey_form.py, 31.12.2026;
docs/ARRANGEMENT.md): along a curve of energy and one of brightness, in steps of a third to a half of a random pair's
distance with two or three doors in it, the last preset in the first one's colour, no two neighbours equally long, and
no pause anywhere. Before, twelve spread presets were chained by nearest neighbour.

For every pack, two journeys of twelve:

  <Pack> - Journey    twelve of the pack's presets in one of four forms (out and home, a night drive, a slow descent,
                      two sides), five and a half minutes each in the mean, the longest at its height.
  <Pack> - Night      from the pack's stillest third: down to its emptiest three quarters of the way, growing slower
                      and darker, the steps ten minutes in the mean and longer towards the end.

And for every family of artists (the sleep records, the deep ones, the ritual ones, the cold,
the British, the luminous, the space ones -- Tools/library/near_by_artist.json says which pack
is which), a crossing: a journey whose every step goes to another pack, so the evening walks from
artist to artist. Then the sixty-four themes of space (Family/tools/space_themes.py), a Journey and a Night each.

What a step costs beyond the sound: the tones the two scales do not share (Family/tools/scale_steps.py), a loudness
that jumps by more than a decibel.

Nothing here listens. The descriptors are what the map is built from, and a small step in that
space is a preset that measures alike -- which is the promise of a gentle crossfade, not of a
good one. Rene's own journeys, written in the plugin, go beside these.
"""
import argparse
import concurrent.futures
import importlib.util
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
# The composer lives in the family's repository; one() alone imports it, so that what else is read from here (make_night.py
# --check, on the CI's machine) needs only this one.
sys.path.insert(0, "G:/Tools/VRAudio/Family/tools")

PACKS = os.path.join(ROOT, "Library", "Packs")
OUT = os.path.join(ROOT, "Library", "Journeys")
#: The journey box's headings per family (04.12.2026, Rene: "eine noch kleinteiligere Unterteilung ... mit coolem Namen")
FAMILY_HEADINGS = {"sleep": "Slumber", "deep": "Abyss", "ritual": "Rites", "cold": "Frost", "brit": "Albion",
                   "luminous": "Radiance", "space": "Space: The Packs"}
FAMILY_TITLES = {"sleep": "Sleep", "deep": "Deep", "ritual": "Ritual", "cold": "Cold", "brit": "British",
                 "luminous": "Luminous", "space": "Space"}


def pack_presets():
    """pack title -> [preset names], in the packs' own order."""
    out = {}
    for f in sorted(os.listdir(PACKS)):
        if not f.endswith(".ambientpack"):
            continue
        title, names = None, []
        with open(os.path.join(PACKS, f), encoding="utf-8", errors="replace") as fh:
            for line in fh:
                t = line.strip()
                if not t or t.startswith("#"):
                    continue
                if t.startswith("pack "):
                    title = t[5:].strip()
                    continue
                if t.startswith("format "):
                    continue
                names.append(t.split("|", 1)[0].strip())
        if title and names:
            out[title] = names
    return out


def preset_keys():
    """preset -> (its scale's name, its root 0 .. 11), from the packs."""
    roots = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    out = {}
    for f in sorted(os.listdir(PACKS)):
        if not f.endswith(".ambientpack"):
            continue
        with open(os.path.join(PACKS, f), encoding="utf-8", errors="replace") as fh:
            for line in fh:
                name, bar, rest = line.partition("|")
                if not bar or line.startswith("#"):
                    continue
                scale = re.search(r"(?:^|[;|])scale=([^;|]+)", rest)
                root = re.search(r"(?:^|[;|])root=([^;|]+)", rest)
                r = root.group(1).strip() if root else "D"   # the parameters' defaults
                out[name.strip()] = (scale.group(1).strip() if scale else "JI 7-limit", roots.index(r) if r in roots else 0)
    return out


def pack_families():
    """pack title -> family, through the artists (near_by_artist.json) and their packs (artists.py)."""
    sys.path.insert(0, os.path.join(HERE, "library"))
    spec = importlib.util.spec_from_file_location("artists", os.path.join(HERE, "library", "artists.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    by_artist = {a["inspiration"]: a["name"] for a in m.ARTISTS}
    with open(os.path.join(HERE, "library", "near_by_artist.json"), encoding="utf-8") as f:
        table = json.load(f)
    fam = {}
    for artist, a in table["artists"].items():
        if artist in by_artist:
            fam[by_artist[artist]] = a.get("family", "sleep")
    return fam


def features(row):
    """The descriptors that matter for 'sounds alike', on scales where a unit is a real step."""
    t = row.get("timbre") or []
    t = (t + [0.0] * 8)[:8]
    return [math.log(max(row.get("centroid", 500.0), 30.0)),
            math.log(max(row.get("flatness", 0.001), 1e-5)) * 0.4,
            row.get("flux", 0.5) * 2.0,
            row.get("bass", 0.3) * 2.0,
            row.get("width", 0.5),
            row.get("evo_tone", 0.3) * 2.0,
            math.log1p(max(row.get("evo_level", 1.0), 0.0)) * 0.7,
            row.get("rms_db", -28.0) / 12.0,
            row.get("rough", 0.01) * 20.0,
            row.get("wet", 0.2) * 1.5] + [x * 0.5 for x in t]


def standardise(vecs):
    n, d = len(vecs), len(vecs[0])
    mean = [sum(v[k] for v in vecs) / n for k in range(d)]
    sd = [math.sqrt(sum((v[k] - mean[k]) ** 2 for v in vecs) / n) or 1.0 for k in range(d)]
    return [[(v[k] - mean[k]) / sd[k] for k in range(d)] for v in vecs]


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def energy(row):
    """How much goes on in a preset: its motion from the moment to the minute, and how rough it is. Not how bright: the
    brightness goes a way of its own (in 131 pieces of the reference albums it has nothing to do with the loudness: -0.05)."""
    return (row.get("flux", 0.5) * 2.0 + math.log1p(max(row.get("evo_level", 1.0), 0.0)) +
            2.0 * row.get("evo_tone", 0.3) + 10.0 * row.get("rough", 0.01))


def _k_weight(hz):
    """BS.1770-4's two filters at a frequency, dB: the shelf to 4 dB over 1.7 kHz, and the high pass at 38 Hz with its Q of
    one half -- 6 dB down there (until 02.01.2027 a Q of 1 stood here, which counted 38 Hz at 0 dB)."""
    s, w, q, h, hq = 2j * math.pi * hz, 2.0 * math.pi * 1681.974451, 0.7071752, 2.0 * math.pi * 38.135471, 0.5003270
    g, v = 10.0 ** (3.99984385 / 20.0), 10.0 ** (3.99984385 / 20.0 * 0.49966678)
    shelf = (g * s * s + v * w / q * s + w * w) / (s * s + w / q * s + w * w)
    return 20.0 * math.log10(abs(shelf * s * s / (s * s + h / hq * s + h * h)))


def brightness(row):
    return math.log(max(row.get("centroid", 500.0), 30.0))


def motion(row):
    """How much a preset moves by itself over the minute: what stands still is left sooner."""
    return math.log1p(max(row.get("evo_level", 1.6), 0.0)) + 2.0 * row.get("evo_tone", 0.42)


def stillness(row):
    """Lower is stiller: low flux, little evolution, a low centroid, a low roughness."""
    return (row.get("flux", 0.5) * 2.0 + math.log1p(max(row.get("evo_level", 1.0), 0.0)) +
            brightness(row) * 0.5 + row.get("rough", 0.01) * 20.0)


def write(path, name, steps, cyclic=False, group=None, form=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Noctuary journey: <preset> | <dwell m:ss or a range> | <fade> [| near=<near preset, auto or keep>]\n")
        f.write("# Made by Tools/make_journeys.py from the library's measurement; edit freely, or write your own beside it.\n")
        if group:   # the journey box's heading (04.12.2026: "# group: Space")
            f.write(group + "\n")
        if form:
            f.write("# form: %s\n" % form)
        f.write("journey %s\n" % name)
        f.write("cyclic %s\n" % ("on" if cyclic else "off"))
        for preset, dwell, fade in steps:
            f.write("%s | %s | %s\n" % (preset, dwell, fade))


def safe(s):
    return re.sub(r"[^A-Za-z0-9 \-_.']+", " ", s).strip()


JOURNEY_MEAN = 330.0   # seconds a journey's step stays, in the mean: twelve make an hour and six minutes
NIGHT_MEAN = 600.0     # a night's: two hours


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default=os.path.join(ROOT, "work", "library", "packs.json"))
    ap.add_argument("--played", default=os.path.join(ROOT, "work", "library", "played.json"),
                    help="the presets' octave bands as the conductor plays them (Tools/library/played.py)")
    ap.add_argument("--measured", action="store_true",
                    help="the last round: only presets measured as played stand in a journey, where the pool has twice "
                         "as many as it needs; the rounds before find out which to measure")
    ap.add_argument("--per-journey", type=int, default=12)
    ap.add_argument("--out", default=OUT, help="another folder than Library/Journeys, for a look first")
    ap.add_argument("--jobs", type=int, default=3)
    a = ap.parse_args()
    with open(a.cache, encoding="utf-8") as f:
        cache = json.load(f)
    played = {}   # the octave bands as the conductor plays them (Tools/library/played.py); the table's are of held notes
    if os.path.exists(a.played):
        with open(a.played, encoding="utf-8") as f:
            played = json.load(f)
    for n, row in cache.items():
        if row.get("bands"):
            row["highs"] = heard(row["bands"])[1]
        row["level"] = row.get("lufs_i", HELD_LUFS) - HELD_LUFS
        if played.get(n):
            row["ground"], row["highs_played"], row["loud_played"] = heard(played[n])
    middle = sorted(r["loud_played"] for r in cache.values() if "loud_played" in r)
    for row in cache.values():   # against the middle of what has been measured: the table's own level says little of it
        if "loud_played" in row:
            row["level"] = row["loud_played"] - middle[len(middle) // 2]
    packs = pack_presets()
    fams = pack_families()
    names, vecs, owner = [], [], {}
    for title, plist in packs.items():
        for p in plist:
            row = cache.get(p)
            if row is None:
                continue
            # A preset that plays a few loud moments over near silence has no place in a journey (05.12.2026: 50 s of
            # silence in a video): its ungated RMS lies far under its gated loudness (Tools/library/measure_packs.py
            # SILENT_GAP; fix_silent.py opens such presets).
            if row.get("lufs_i", -200.0) > -100.0 and "rms_db" in row and row["lufs_i"] - row["rms_db"] > 8.0:
                continue
            names.append(p); vecs.append(features(row)); owner[p] = title
    print("%d presets of %d packs measured" % (len(names), len(packs)))
    keys = preset_keys()
    vec = dict(zip(names, vecs))
    of_pack = {}
    for n in names:
        of_pack.setdefault(owner[n], []).append(n)
    jobs = []   # (file, title, heading, pool, kind, mood, across the packs)

    def both(title, pool, heading, mood=None):
        jobs.append(("%s - Journey" % safe(title), "%s: Journey" % title, heading, pool, "journey", mood, False))
        still = sorted(pool, key=lambda n: stillness(cache[n]))[:max(3 * a.per_journey, len(pool) // 3)]
        jobs.append(("%s - Night" % safe(title), "%s: Night" % title, heading, still, "night", mood, False))

    for title in packs:
        if len(of_pack.get(title, [])) >= a.per_journey:
            both(title, of_pack[title], "# group: " + FAMILY_HEADINGS.get(fams.get(title), "More"))
    for fam, ftitle in FAMILY_TITLES.items():
        pool = [n for n in names if fams.get(owner[n]) == fam]
        if len(pool) >= a.per_journey:
            jobs.append(("%s - Crossing" % ftitle, "%s: Crossing" % ftitle,
                         "# group: " + ("Space: Crossing" if fam == "space" else "Crossings"),
                         pool[::max(1, len(pool) // 600)], "journey", None, True))
    # 04.12.2026 (Rene: "ca 128 Weltraum-Journeys pro Synth"): sixty-four themes of space, each a Journey and a Night
    # (Family/tools/space_themes.py: sixteen places of the space packs, four moods), tagged for the journey box.
    import space_themes as st  # noqa: E402
    mine = {"%s - %s" % (safe(n), k) for n, _, _ in st.themes("noct") for k in ("Journey", "Night")}
    existing = {fn[:-len(".journey")] for fn in os.listdir(OUT) if fn.endswith(".journey")} - mine
    clash = st.check_names("noct", existing)
    if clash:
        sys.exit("space themes collide with journeys there are: %s" % clash)
    for name, mood, pool in st.themes("noct"):
        pn = [n for n in names if owner[n] in pool]
        if len(pn) < a.per_journey:
            print("  %s: only %d presets in %s, skipped" % (name, len(pn), pool))
            continue
        cand = st.candidates(pn, {n: brightness(cache[n]) for n in pn},
                             {n: cache[n].get("flux", 0.5) * 2.0 + math.log1p(max(cache[n].get("evo_level", 1.0), 0.0))
                              for n in pn},
                             {n: cache[n].get("rough", 0.01) for n in pn}, mood, least=48)
        both(name, cand, st.group_line(st.region_of("noct", name)), mood)

    work = []
    for fn, title, heading, pool, kind, mood, across in jobs:
        known = [n for n in pool if "ground" in cache[n]]
        if a.measured and len(known) >= 2 * a.per_journey:
            pool = known
        z = dict(zip(pool, standardise([vec[n] for n in pool])))   # the pool's own scale: its faces, not the library's
        work.append((fn, title, heading, kind, mood, across, a.per_journey, z,
                     {n: {k: cache[n].get(k) for k in USED if k in cache[n]} for n in pool},
                     {n: owner[n] for n in pool}, {n: keys.get(n, ("", 0)) for n in pool}))
    with concurrent.futures.ProcessPoolExecutor(a.jobs) as ex:
        for fn, title, heading, form, steps in ex.map(one, work, chunksize=4):
            write(os.path.join(a.out, fn + ".journey"), title, steps, group=heading, form=form)
    print("wrote %d journeys into %s" % (len(work), a.out))


USED = ("flux", "evo_level", "evo_tone", "rough", "centroid", "level", "loud_played", "highs", "ground")

#: What a station holds absolutely, whatever its pool (02.01.2027, journey_form.compose's limits): the journeys of
#: 31.12.2026 chose by ranks alone and stood 4 dB higher over 1.4 kHz than those before them ("DEUTLICH heller").
HIGHS_MOST = -22.5      # dB of the loudness over 1.4 kHz, from the library's table: the middle of the journeys until 2.14.0
HIGHS_WIDTH = 1.5
GROUND_LEAST = 41.0     # per cent of the loudness in the octaves to 177 Hz, as the conductor plays it (work/library/
                        # played.json): the middle of 1,500 recordings of dark ambient, measured alike (space ambient: 29)
GROUND_WIDTH = 7.0
LEVEL_LEAST = -2.0      # dB against the middle of the library as played: what plays softer loses its bass to the ear first
LEVEL_WIDTH = 1.5
HELD_LUFS = -20.0       # what the library is levelled to under held keys
#: BS.1770's weighting at the octave bands 31.5 Hz .. 16 kHz, dB: what of a band is heard as loudness.
K_BANDS = [_k_weight(31.5 * 2.0 ** k) for k in range(10)]


def heard(bands):
    """(share of the loudness in the three octaves to 177 Hz in per cent, the part over 1.4 kHz in dB of it all, all of
    it in dB)."""
    p = [10.0 ** ((b + k) / 10.0) for b, k in zip(bands, K_BANDS)]
    return 100.0 * sum(p[:3]) / sum(p), 10.0 * math.log10(max(sum(p[6:]), 1e-12) / sum(p)), \
        10.0 * math.log10(sum(p))


def one(job):
    """Composes one journey: (file, title, heading, form, its steps)."""
    import journey_form
    import scale_steps
    fn, title, heading, kind, mood, across, count, z, rows, owner, keys = job

    def cost(x, y):
        c = 0.3 * (1.0 - scale_steps.shared(*keys[x], *keys[y]))
        return c + (0.8 if across and owner[x] == owner[y] else 0.0)
    j = journey_form.compose(title, list(z), lambda x, y: dist(z[x], z[y]), {n: energy(r) for n, r in rows.items()},
                             {n: brightness(r) for n, r in rows.items()}, {n: motion(r) for n, r in rows.items()},
                             kind=kind, count=count, mean=NIGHT_MEAN if kind == "night" else JOURNEY_MEAN, mood=mood,
                             cost=cost, loud={n: r["level"] for n, r in rows.items()},
                             rough={n: r.get("rough", 0.01) for n, r in rows.items()},
                             limits=[({n: r.get("highs") for n, r in rows.items()}, None, HIGHS_MOST, HIGHS_WIDTH),
                                     ({n: r.get("ground") for n, r in rows.items()}, GROUND_LEAST, None, GROUND_WIDTH),
                                     ({n: r["level"] if "loud_played" in r else None for n, r in rows.items()},
                                      LEVEL_LEAST, None, LEVEL_WIDTH)])
    return fn, title, heading, j.form, [(n,) + r for n, r in zip(j.names, j.ranges())]


if __name__ == "__main__":
    main()
