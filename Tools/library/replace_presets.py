"""Presets nothing could repair, replaced by new ones of the same pack (23.12.2026).

fix_quiet.py leaves in work/library/quiet-unsolved.txt what stays too quiet or falls silent whatever is opened. Each of
them gives its line to a spare: a preset make_library.py draws for the same pack with another seed, into a folder beside
Library/Packs. Spares of the same moving or still half (make_library's astir: every other line) come first. The first
that plays loud enough at a gain inside the window, without holes and without clipping, takes the line, under its own
name -- it is another sound, and its foreground cues come from its name.

    python Tools/library/make_library.py --seed 2027 --per-style 40 --out-dir Library/_spare --styles "Corridor,..."
    python Tools/library/replace_presets.py --names-file work/library/quiet-unsolved.txt
    python Tools/library/remeasure_presets.py --work work/library --file work/library/replaced.txt
"""
import argparse
import collections
import concurrent.futures
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import fix_quiet as fq      # noqa: E402
import measure_packs as mp  # noqa: E402

Tries = 5            # spares measured for each line (--tries)
GapWanted = 4.0      # dB: a new preset has to be better than what fix_quiet lets pass


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--names-file", required=True)
    ap.add_argument("--work", default=os.path.join(ROOT, "work", "library"))
    ap.add_argument("--packs", default=os.path.join(ROOT, "Library", "Packs"))
    ap.add_argument("--spare", default=os.path.join(ROOT, "Library", "_spare"))
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--tries", type=int, default=Tries)
    a = ap.parse_args()
    with open(a.names_file, encoding="utf-8") as f:
        bad = {l.strip() for l in f if l.strip()}
    packs = {f: mp.read_pack(os.path.join(a.packs, f)) for f in sorted(os.listdir(a.packs)) if f.endswith(".ambientpack")}
    taken = {r["name"] for _, rr in packs.values() for r in rr}
    plan = []            # (file, line, the spares for it)
    for f, (_, rr) in packs.items():
        lines = [i for i, r in enumerate(rr) if r["name"] in bad]
        if not lines:
            continue
        spare = [(k, r) for k, r in enumerate(mp.read_pack(os.path.join(a.spare, f))[1]) if r["name"] not in taken]
        for i in lines:
            spare.sort(key=lambda kr: ((kr[0] - i) % 2, kr[0]))
            plan.append((f, i, [r for _, r in spare[:a.tries]]))
            spare = spare[a.tries:]
    todo = collections.defaultdict(list)
    for _, _, rr in plan:
        for r in rr:
            todo[mp.warm_up(r["settings"])].append(r["name"])
    jobs = [(s, ns[i:i + 5]) for s, ns in sorted(todo.items()) for i in range(0, len(ns), 5)]
    got = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        for res in ex.map(lambda j: mp.render_batch(j[1], a.spare, 60, None, j[0]), jobs):
            got.update(res)
    swapped, left = {}, []
    for f, i, rr in plan:
        old = packs[f][1][i]["name"]
        for r in rr:
            m, g = got.get(r["name"]), mp.get_gain(r["settings"])
            if m is None or not fq.good(m, g) or mp.silent_gap(m) > GapWanted:
                continue
            if m["truepeak"] + fq.final_level(m, g)[1] - g > mp.GUIDE_TRUEPEAK_MAX + 0.1:
                continue
            packs[f][1][i] = r
            swapped[old] = r["name"]
            print(f"{f[:-12]:20s} {old:20s} -> {r['name']:22s} {fq.final_level(m, g)[0]:6.1f} LUFS  gap {mp.silent_gap(m):4.1f}")
            break
        else:
            left.append(old)
    for f in {f for f, i, _ in plan}:
        mp.write_pack(os.path.join(a.packs, f), *packs[f])
    with open(os.path.join(a.work, "replaced.json"), "w", encoding="utf-8") as fh:
        json.dump(swapped, fh, indent=1)
    with open(os.path.join(a.work, "replaced.txt"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(swapped.values()) + "\n")
    print(f"{len(swapped)} replaced, {len(got)} spares measured; no spare good enough for {len(left)}: {', '.join(left)}")
    return 1 if left else 0


if __name__ == "__main__":
    sys.exit(main())
