"""Presets too quiet for the loudness window, and presets with holes, made to sound (23.12.2026).

The window lifts a preset by its master gain, and the master gain ends at +12 dB. 512 of the 15360 pack presets stood at
that end and still under -23 LUFS, three and more under the window's floor (one at -58): a formant, a band pass or a
Z-plane resonator lets next to nothing of the sources through. (Until 05.12.2026 the cache booked the lift the gain never
gave, so nobody saw them.) And 86 fall silent for part of the minute (measure_packs.silent_gap over GapMost).

Measured on fourteen of them, the sources have the level: the filter (a band pass, a formant) and the Z-plane resonator
take ten to twenty decibels, often one after the other. So both are opened on one scale of eight steps -- a low pass's
cutoff up, a band's resonance down and its cutoff up, the resonator's mix down, at the last step both off -- with every
source brought up by the same factor until the loudest stands at 1, which changes nothing in the sound:

    1  holes: a tonal clip that dies away gives way to a clean one of its kind that does not (clean_clips.py's choice, by
       the envelopes in work/library/clip_envelopes.json); when that is enough, nothing else is touched
    2  the mildest step that is loud enough and without holes, by halving the scale: three renders a preset
    3  then the filter alone and the resonator alone at that step: what one of them does, the other need not

A try is the library's measurement over thirty seconds; remeasure_presets.py has the last word. A preset the last step
does not help is named at the end and goes into quiet-unsolved.txt, to be replaced.

    python Tools/library/fix_quiet.py --dry-run
    python Tools/library/fix_quiet.py [--jobs 6]
    python Tools/library/remeasure_presets.py --work work/library --file work/library/fixed-quiet.txt
"""
import argparse
import collections
import concurrent.futures
import json
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import clean_clips as cc    # noqa: E402
import fix_silent as fs     # noqa: E402
import measure_packs as mp  # noqa: E402

QuietBelow = -23.0   # LUFS: what is taken up
LoudEnough = -21.0   # LUFS with the gain the window would give: what is reached
GapMost = 6.0        # dB: measure_packs.silent_gap at most
Seconds = 30
Steps = 7            # the scale: 0 the levels alone .. 7 filter and resonator off
Sources = ("osc_level", "src2_level", "src3_level", "src4_level")
SourceOf = {"osc_level": None, "src2_level": "src2_type", "src3_level": "src3_type", "src4_level": "src4_type"}


def dead(env):
    """The share of a clip's length that lies 24 dB and more under its loud parts."""
    top = sorted(env)[-4]
    return sum(v < top - 24.0 for v in env) / len(env)


def final_level(m, gain):
    """(LUFS, gain) of a measurement once the window has moved its gain."""
    g = min(max(gain + mp.window_delta(m), mp.GAIN_MIN), mp.GAIN_MAX)
    return m["lufs_i"] + g - gain, g


def good(m, gain):
    """Whether a measured try is loud enough and has no holes."""
    return m is not None and mp.silent_gap(m) <= GapMost and final_level(m, gain)[0] >= LoudEnough


def stand_ins(row, swap, env):
    """The tries against holes: [{clip: its stand-in}], for the tonal clips that die away."""
    out = []
    clips = [c for c in cc.CLIP.findall(row["texture"]) if c in env]
    for c in clips:
        if dead(env[c]) < 0.2:
            continue
        want, lit = cc.midi(c), swap.bright.get(c, 9.0)
        pool = [n for n in swap.best.get(cc.kind(c), ()) if n not in clips and n in env and dead(env[n]) <= 0.05
                and abs(cc.midi(n) - want) <= cc.MaxStep]
        pool.sort(key=lambda n: abs(cc.midi(n) - want) + 5.0 * abs(swap.bright.get(n, 9.0) - lit))
        out += [{c: n} for n in pool[:3]]
    return out


def opened(row, step, parts="fz"):
    """The settings values of a step of the scale: f the filter, z the resonator, the sources' levels always."""
    kv = dict(fs.settings_of(row["settings"]))
    num = lambda k, d: float(kv.get(k, d) or d)
    lv = {k: num(k, 1.0 if k == "osc_level" else 0.5) for k in Sources
          if SourceOf[k] is None or kv.get(SourceOf[k], "Off") != "Off"}
    most, x = max(lv.values()), step / Steps
    out = {k: f"{v / most:.4g}" for k, v in lv.items()} if 0.0 < most < 0.97 else {}
    if step > 0 and "f" in parts and kv.get("filter_on", "on") != "off":
        model, cut, res = kv.get("filter_model", "LP 12"), num("cutoff", 2500.0), num("resonance", 0.15)
        if step == Steps:
            out["filter_on"] = "off"
        elif model == "HP 12":
            out["cutoff"] = f"{max(40.0, cut / 8.0 ** x):.4g}"
        elif model in fs.BANDS:
            out["resonance"] = f"{res * (1.0 - 0.8 * x):.4g}"
            out["cutoff"] = f"{min(18000.0, max(cut, min(cut * 4.0 ** x, 3000.0))):.4g}"
        else:
            out["cutoff"] = f"{min(18000.0, cut * 16.0 ** x):.4g}"
    if step > 0 and "z" in parts and num("z_mix", 0.0) > 0.0:
        out["z_mix"] = f"{num('z_mix', 0.0) * (1.0 - x):.4g}"
    return out


def parts_of(row):
    """Which of the two a preset has: "f", "z", "fz" or ""."""
    kv = dict(fs.settings_of(row["settings"]))
    return ("f" if kv.get("filter_on", "on") != "off" else "") + ("z" if float(kv.get("z_mix", 0) or 0) > 0.0 else "")


def changed(row, values, clips):
    """The row with a try applied."""
    r = dict(row, settings=fs.with_values(row["settings"], values) if values else row["settings"])
    for a, b in clips.items():
        r["texture"] = r["texture"].replace(a, b)
    return r


def main():
    global GapMost, Seconds
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--work", default=os.path.join(ROOT, "work", "library"))
    ap.add_argument("--packs", default=os.path.join(ROOT, "Library", "Packs"))
    ap.add_argument("--names", default="", help="comma-separated preset names (default: what the cache calls quiet or holed)")
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--clips-only", type=float, default=0.0, metavar="DB",
                    help="only give the named presets other clips, those with holes over DB, and keep what lies under it")
    ap.add_argument("--seconds", type=int, default=Seconds, help="length of a try; 60 is what the library is measured over")
    ap.add_argument("--gap", type=float, default=GapMost, metavar="DB", help="the holes a try may keep")
    a = ap.parse_args()
    GapMost, Seconds = a.gap, a.seconds
    if a.clips_only:
        GapMost = a.clips_only
    with open(os.path.join(a.work, "packs.json"), encoding="utf-8") as f:
        cache = json.load(f)
    with open(os.path.join(a.work, "clip_envelopes.json"), encoding="utf-8") as f:
        env = {k: v for k, v in json.load(f).items() if v}
    swap = cc.Swapper()
    files = sorted(f for f in os.listdir(a.packs) if f.endswith(".ambientpack"))
    packs = {f: mp.read_pack(os.path.join(a.packs, f)) for f in files}
    where = {r["name"]: f for f, (_, rr) in packs.items() for r in rr}
    rows = {r["name"]: r for _, rr in packs.values() for r in rr}
    names = [n.strip() for n in a.names.split(",") if n.strip()] or \
        [n for n, m in cache.items() if n in rows and (m["lufs_i"] < QuietBelow or mp.silent_gap(m) > GapMost)]
    if a.limit:
        names = names[::max(1, len(names) // a.limit)][:a.limit]
    print(f"{len(names)} presets, {a.jobs} at a time", flush=True)
    # The tries lie in folders beside Library/Packs, so that ../Textures means what it means in the packs (one level
    # deeper, every clip was missing and nothing helped).
    trydir = os.path.join(ROOT, "Library", "_try_quiet")
    t0, tries = time.time(), [0]

    def measure(todo):
        """The tries {key: (name, values, clips)} rendered: {key: measurement}."""
        folders, used = [], collections.Counter()
        for key, (n, values, clips) in todo.items():
            w = used[n]
            used[n] += 1
            while len(folders) <= w:
                folders.append({})
            folders[w][n] = (key, changed(rows[n], values, clips))
        jobs, out = [], {}
        for w, there in enumerate(folders):
            d = trydir + str(w)
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(d)
            mp.write_pack(os.path.join(d, "Try.ambientpack"), ["pack Try", "format 2"], [r for _, r in there.values()])
            warm = collections.defaultdict(list)
            for n, (_, r) in there.items():
                warm[mp.warm_up(r["settings"])].append(n)
            jobs += [(w, d, skip, ns[i:i + 6]) for skip, ns in warm.items() for i in range(0, len(ns), 6)]
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
            for (w, _, _, _), res in zip(jobs, ex.map(lambda j: mp.render_batch(j[3], j[1], Seconds, None, j[2]), jobs)):
                for n, m in res.items():
                    out[folders[w][n][0]] = m
        tries[0] += len(todo)
        return out

    def say(what):
        print(f"  {what}: {tries[0]} tries, {(time.time() - t0) / 60:.1f} min", flush=True)

    won = {}      # name -> (word, values, clips, measurement)
    gain = {n: mp.get_gain(rows[n]["settings"]) for n in names}
    try:
        todo = {(n, i): (n, {}, c) for n in names if mp.silent_gap(cache[n]) > GapMost
                for i, c in enumerate(stand_ins(rows[n], swap, env))}
        got = measure(todo) if todo else {}
        for (n, i), m in sorted(got.items(), key=lambda x: x[0]):
            # the clip with the fewest holes, not the nearest in pitch
            if good(m, gain[n]) and (n not in won or mp.silent_gap(m) < mp.silent_gap(won[n][3]) - 0.5):
                won[n] = ("clip", {}, todo[n, i][2], m)
        say(f"other clips help {len(won)}")

        lo, hi, best = {}, {}, {}      # the mildest good step lies in lo .. hi (hi = Steps + 1: none)
        for n in names:
            if n not in won and not a.clips_only:
                lo[n], hi[n] = 0, Steps + 1
        while any(lo[n] < hi[n] for n in lo):
            mid = {n: 1 if hi[n] - lo[n] > Steps else (lo[n] + hi[n]) // 2 for n in lo if lo[n] < hi[n]}   # step 1 does for most
            got = measure({n: (n, opened(rows[n], s), {}) for n, s in mid.items()})
            for n, s in mid.items():
                if good(got.get(n), gain[n]):
                    hi[n], best[n] = s, got[n]
                else:
                    lo[n] = s + 1
            say(f"halving, {sum(lo[n] < hi[n] for n in lo)} open")
        todo = {(n, p): (n, opened(rows[n], hi[n], p), {}) for n in best if parts_of(rows[n]) == "fz" and hi[n] > 0 for p in "zf"}
        got = measure(todo) if todo else {}
        for n in best:
            won[n] = ("both" if hi[n] else "levels", opened(rows[n], hi[n]), {}, best[n])
            if hi[n] and parts_of(rows[n]) != "fz":
                won[n] = ({"f": "filter", "z": "resonator", "": "levels"}[parts_of(rows[n])],) + won[n][1:]
            for p, word in (("f", "filter"), ("z", "resonator")):     # the filter alone when both would do
                if won[n][0] in ("both",) and good(got.get((n, p)), gain[n]):
                    won[n] = (word, todo[n, p][1], {}, got[n, p])
        say("one alone")
        steps = collections.Counter(hi[n] for n in best)
        print("  steps: " + ", ".join(f"{s}: {c}" for s, c in sorted(steps.items())))
    finally:
        for w in range(8):
            shutil.rmtree(trydir + str(w), ignore_errors=True)

    unsolved = [n for n in names if n not in won]
    words = collections.Counter(v[0] for v in won.values())
    print(f"solved {len(won)}: {dict(words)}; nothing helped {len(unsolved)}: {', '.join(unsolved)}")
    if a.dry_run:
        for n, (word, values, clips, m) in list(won.items())[:40]:
            print(f"  {n:24s} {cache[n]['lufs_i']:6.1f} -> {final_level(m, mp.get_gain(rows[n]['settings']))[0]:6.1f}  "
                  f"gap {mp.silent_gap(cache[n]):4.1f} -> {mp.silent_gap(m):4.1f}  {word} {values} {clips or ''}")
        return 0
    touched = set()
    for n, (_, values, clips, _) in won.items():
        rows[n].update(changed(rows[n], values, clips))
        touched.add(where[n])
    for f in sorted(touched):
        head, rr = packs[f]
        mp.write_pack(os.path.join(a.packs, f), head, rr)
    for name, ns in (("fixed-quiet.txt", list(won)), ("quiet-unsolved.txt", unsolved)):
        with open(os.path.join(a.work, name), "w", encoding="utf-8") as fh:
            fh.write("\n".join(ns) + ("\n" if ns else ""))
    with open(os.path.join(a.work, "fixed-quiet.json"), "w", encoding="utf-8") as fh:
        json.dump({n: {"word": v[0], "values": v[1], "clips": v[2], "was": cache[n]["lufs_i"]}
                   for n, v in won.items()}, fh, indent=1)
    print(f"wrote {len(touched)} packs; now remeasure_presets.py --file {os.path.join(a.work, 'fixed-quiet.txt')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
