"""Presets that play a few loud moments over near silence, opened until they sound (05.12.2026).

Grid Expanse left fifty seconds of silence in a journey's video. Its integrated loudness read -19.6 LUFS -- BS.1770's
gate leaves the silence out -- so the loudness window took it for a preset in range and had lifted it by the twelve
decibels it allows; its plain RMS over the same minute lay 29.7 dB under that. Across the library that gap is 1.3 dB
in the median and 5.8 at the 99th percentile (measure_packs.silent_gap); 62 presets lay over eight, silent about four
fifths of the time. Nearly every one of them is choked by its own filter or resonator: a voice filter whose cutoff
lies under its sources (the SEM and Moog circuits at 400 .. 550 Hz, a Formant at 190 .. 250), a narrow band pass, a
Z-plane resonator mixed in at 0.7 .. 0.9. Switched off, they sound at the library's level.

So this opens what chokes a preset, a step at a time, and keeps the first step that lets it sound -- the gap at most
TARGET_GAP -- so a preset keeps as much of its colour as it can: a low pass's cutoff up (x1.5 .. x16), a high pass's
down, a band or formant's resonance narrowed first, the filter off as the last of them; the Z-plane's mix down; filter
steps and resonator steps interleaved, then both together. Each step is rendered as the library is measured (held
notes 45 52 59, brain rate 6, hour 21, its warm-up, sixty seconds, the pack folder in AMBIENT_PACKS). A preset that
sounds already when rendered afresh is left as it is and only measured again.

    python Tools/library/fix_silent.py               the presets the cache calls mostly silent, opened, written
    python Tools/library/fix_silent.py --dry-run     what it would change, nothing written
    python Tools/library/fix_silent.py --names "Grid Expanse,Redrock Bed"

Afterwards their level and their numbers (the names it writes to work/library/fixed-silent.txt):

    python Tools/library/remeasure_presets.py --work work/library --file work/library/fixed-silent.txt
"""
import argparse
import concurrent.futures
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import measure_packs as mp  # noqa: E402

TARGET_GAP = 6.0   # dB: RMS at most this far under the integrated loudness once opened (the library's 99 %: 5.8)
LOW_PASSES = {"LP 6", "LP 12", "LP 24", "Ladder", "Moog", "SEM", "Prophet", "Juno", "Diode"}
BANDS = {"BP 12", "Notch", "Peak", "Formant", "Comb"}


def settings_of(text):
    """A settings string as an ordered list of [key, value]."""
    return [kv.split("=", 1) for kv in text.split(";") if "=" in kv]


def with_values(text, values):
    """A settings string with these keys set (added at the end when it lacks them)."""
    pairs = settings_of(text)
    done = set()
    for p in pairs:
        if p[0] in values:
            p[1] = values[p[0]]
            done.add(p[0])
    pairs += [[k, v] for k, v in values.items() if k not in done]
    return ";".join(f"{k}={v}" for k, v in pairs)


def steps(kv):
    """What may be opened, mildest first: [{key: value}] -- the filter's ladder and the resonator's, interleaved, then
    both together."""
    num = lambda k, d: float(kv.get(k, d) or d)
    f = []
    if kv.get("filter_on", "on") != "off":
        model, cut, res = kv.get("filter_model", "LP 12"), num("cutoff", 2500.0), num("resonance", 0.15)
        if model == "HP 12":
            f = [{"cutoff": f"{max(40.0, cut / x):.4g}"} for x in (1.5, 2, 3, 4, 6, 8)]
        elif model in BANDS:
            f = [{"resonance": f"{res * 0.6:.4g}"}, {"resonance": f"{res * 0.35:.4g}"}]
            f += [{"resonance": f"{res * 0.35:.4g}", "cutoff": f"{min(18000.0, cut * x):.4g}"} for x in (1.5, 2, 3, 4)]
        else:
            f = [{"cutoff": f"{min(18000.0, cut * x):.4g}"} for x in (1.5, 2, 3, 4, 6, 8, 12, 16) if cut * x / 1.5 < 18000.0]
        f.append({"filter_on": "off"})   # the last filter step: a band pass that wider and higher still chokes
    z = []
    if num("z_mix", 0.0) > 0.0:
        z = [{"z_mix": f"{num('z_mix', 0.0) * x:.4g}"} for x in (0.7, 0.5, 0.3, 0.15, 0.0)]
    order = []
    for i in range(max(len(f), len(z))):
        order += ([f[i]] if i < len(f) else []) + ([z[i]] if i < len(z) else [])
    both = sorted(((i + j, i, j) for i in range(len(f)) for j in range(len(z))))
    order += [dict(f[i], **z[j]) for _, i, j in both]
    return order


def measure(name, packs, settings, values):
    """The library's measurement of a preset with these values set: the parsed numbers, or None."""
    cmd = [mp.RENDER, "--packs", packs, "--preset", name, "--seconds", "60", "--notes", "45,52,59",
           "--set", "brain_rate=6", "--hour", "21", "--measure", "--loudness"]
    skip = mp.warm_up(with_values(settings, values))
    if skip > 0.0:
        cmd += ["--skip", f"{skip:.0f}"]
    for k, v in values.items():
        cmd += ["--set", f"{k}={v}"]
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace",
                       env=dict(mp._packs_env(packs), AMBIENT_MUTE="1"), **mp.LOW_PRIORITY)
    return mp.parse_measure(r.stdout) if r.returncode == 0 else None


def open_one(name, row, packs):
    """(the values to set or None, the gap as it is, the gap after, a word on what happened)."""
    kv = dict(settings_of(row["settings"]))
    first = measure(name, packs, row["settings"], {})
    if first is None:
        return None, None, None, "did not render"
    gap0 = mp.silent_gap(first)
    if gap0 <= TARGET_GAP:
        return None, gap0, gap0, "sounds as it is"
    for values in steps(kv):
        m = measure(name, packs, row["settings"], values)
        if m is not None and mp.silent_gap(m) <= TARGET_GAP:
            return values, gap0, mp.silent_gap(m), "opened"
    return None, gap0, None, "STILL SILENT: nothing tried opened it"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--work", default=os.path.join(ROOT, "work", "library"))
    ap.add_argument("--packs", default=os.path.join(ROOT, "Library", "Packs"))
    ap.add_argument("--names", default="", help="comma-separated preset names (default: the cache's mostly silent)")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    cache = json.load(open(os.path.join(a.work, "packs.json"), encoding="utf-8"))
    if a.names:
        names = [n.strip() for n in a.names.split(",") if n.strip()]
    else:
        names = sorted((n for n, m in cache.items() if isinstance(m, dict) and mp.silent_gap(m) > mp.SILENT_GAP),
                       key=lambda n: -mp.silent_gap(cache[n]))
    files = sorted(f for f in os.listdir(a.packs) if f.endswith(".ambientpack"))
    packs = {f: mp.read_pack(os.path.join(a.packs, f)) for f in files}
    where = {r["name"]: f for f, (_, rr) in packs.items() for r in rr}
    rows = {r["name"]: r for _, rr in packs.values() for r in rr}
    names = [n for n in names if n in rows]
    print(f"{len(names)} presets, {a.jobs} at a time")
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        results = dict(zip(names, ex.map(lambda n: open_one(n, rows[n], a.packs), names)))
    touched, done = set(), []
    print(f"\n{'preset':24s} {'gap':>6s} {'now':>6s}  change")
    for n in names:
        values, g0, g1, word = results[n]
        fmt = lambda g: "-" if g is None else f"{g:.1f}"
        print(f"{n:24s} {fmt(g0):>6s} {fmt(g1):>6s}  {word}" + (": " + ", ".join(f"{k} {v}" for k, v in values.items())
                                                                 if values else ""))
        if values:
            rows[n]["settings"] = with_values(rows[n]["settings"], values)
            touched.add(where[n])
        if g1 is not None:
            done.append(n)
    if a.dry_run:
        print("\ndry run: nothing written")
        return 0
    for f in sorted(touched):
        head, rr = packs[f]
        mp.write_pack(os.path.join(a.packs, f), head, rr)
    path = os.path.join(a.work, "fixed-silent.txt")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(done) + "\n")
    print(f"\nwrote {len(touched)} packs; {len(done)} names in {path} -- now remeasure_presets.py --file it")
    return 0 if len(done) == len(names) else 1


if __name__ == "__main__":
    sys.exit(main())
