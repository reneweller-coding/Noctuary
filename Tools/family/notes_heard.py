#!/usr/bin/env python3
"""Is every note the instrument reports in the sound, at its pitch? (30.12.2026)

Reads what the family's render apps write -- NoctuaryJourneys, EmpyreanJourneys and ZodiacalJourneys with --cues: a
rendering <x>.wav and the notes that sound in it, <x>.notes.tsv -- and asks two questions:

 1. A note loud enough to be heard (its level over 0.12, among the six loudest of its moment, at least 3 s old): is there
    a spectral peak within 25 cents of its pitch, or of two of its partials 2 .. 4, 9 dB over the floor beside it? If
    not, is there one 30 .. 70 cents away?
 2. The strongest peaks of a moment, 60 Hz .. 2 kHz: does each lie on a partial of a note that sounds or sounded in the
    last 25 s? The rest is noise bands, inharmonic recordings -- or a tone nobody plays, which is what to look at.

The first run (36 journeys, 90 s each): Empyrean 100 %, Zodiacal 98.3 %, Noctuary 98.1 % of the notes heard, 0.1 % beside
their pitch; the second question found the Foundations that slide between the tones.

Usage: python Tools/family/notes_heard.py <file.wav>...      exit code 1 when a file has under 90 % of its notes
Needs numpy and scipy. Three processes, a second or two a file.
@author Rene Weller
"""
import math
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import scipy.io.wavfile as W

from family_constants import CONCERT_A

A4 = CONCERT_A
N = 1 << 16   # the transform: 1.4 s at 48 kHz, a line every 0.7 Hz


def notes(path):
    """The notes of a .notes.tsv: lists of (seconds, key, level, voice), one list a note."""
    out = {}
    done = []
    for l in open(path, encoding="utf-8"):
        p = l.rstrip("\n").split("\t")
        if len(p) < 6 or not p[1].endswith("/note"):
            continue
        t, i, k, v, w = float(p[0]), p[2], float(p[3]), float(p[4]), p[5]
        out.setdefault(i, []).append((t, k, v, w))
    for i, seq in out.items():
        cur = None
        for t, k, v, w in seq:
            if cur is None:
                cur = [(t, k, v, w)]
            else:
                cur.append((t, k, v, w))
            if v <= 0:
                done.append(cur)
                cur = None
        if cur:
            done.append(cur)
    return done


def at(n, t):
    """A note's last word before a time, or None."""
    last = None
    for e in n:
        if e[0] <= t:
            last = e
        else:
            break
    return last


def one(wav):
    """Both questions for one rendering."""
    sr, x = W.read(wav)
    x = x.astype(np.float64)
    x = x / (np.abs(x).max() + 1e-9)
    ns = notes(wav[:-4] + ".notes.tsv")
    win = np.hanning(N)
    freqs = np.arange(N // 2 + 1) * sr / N
    res = dict(file=os.path.basename(wav), asked=0, heard=0, off=0, missing=0, energy=0.0, foreign=0.0, bad=[], strange=[])
    for t in np.arange(8.0, len(x) / sr - N / sr, 4.0):
        a = int(t * sr)
        sp = sum(np.abs(np.fft.rfft(x[a:a + N, c] * win)) ** 2 for c in range(x.shape[1]))
        mid = t + 0.5 * N / sr
        db = 10 * np.log10(sp + 1e-20)

        def peak(hz, cents):
            lo, hi = hz * 2 ** (-cents / 1200), hz * 2 ** (cents / 1200)
            i, j = int(math.floor(lo * N / sr)), int(math.ceil(hi * N / sr))
            k = i + int(np.argmax(sp[i:j + 1]))
            # a true peak: over the ground beside it (a third either side, the median)
            b0, b1 = int(hz * 0.84 * N / sr), int(hz * 1.19 * N / sr) + 1
            ground = np.median(db[b0:b1])
            inner = 0 < k < len(sp) - 1 and sp[k] >= sp[k - 1] and sp[k] >= sp[k + 1]
            return db[k] - ground if inner else 0.0, k * sr / N
        now = []
        for n in ns:
            e = at(n, mid)
            if e and e[2] > 0:
                now.append((e[2], A4 * 2 ** ((e[1] - 69) / 12), mid - n[0][0], e[3]))
        now.sort(reverse=True)
        for v, hz, age, w in now[:6]:
            if v < 0.12 or age < 3.0 or hz > 4000 or hz < 28:
                continue
            tol = max(25.0, 1200 * math.log2(1 + 1.0 * sr / N / hz))
            on = [peak(hz * k, tol if k == 1 else 25.0)[0] for k in (1, 2, 3, 4)]
            res["asked"] += 1
            if on[0] > 9 or sum(o > 9 for o in on[1:]) >= 2:
                res["heard"] += 1
                continue
            near = max((peak(hz * 2 ** (c / 1200), 12)[0], c) for c in range(-70, 71, 5) if abs(c) > 30)
            if near[0] > 12:
                res["off"] += 1
            else:
                res["missing"] += 1
            if len(res["bad"]) < 400:
                res["bad"].append((round(float(t), 1), round(hz, 1), round(v, 2), w, [round(float(o)) for o in on],
                                   (round(float(near[0])), near[1])))
        # what sounds, against what is or was played
        recent = []
        for n in ns:
            e = at(n, mid)
            if e is None:
                continue
            if e[2] > 0 or mid - n[-1][0] < 25.0:
                recent += [A4 * 2 ** ((q[1] - 69) / 12) for q in (n[0], e, n[-1] if n[-1][0] <= mid else e)]
        recent = np.array(sorted(set(recent))) if recent else np.array([1.0])
        i0, i1 = int(60 * N / sr), int(2000 * N / sr)
        band = sp[i0:i1]
        top = band.max()
        k = np.flatnonzero((band[1:-1] >= band[:-2]) & (band[1:-1] >= band[2:]) & (band[1:-1] > top * 10 ** -2.4)) + 1 + i0
        for q in k:
            b0, b1 = int(q * 0.84), int(q * 1.19) + 1
            if db[q] - np.median(db[b0:b1]) < 12:
                continue
            f = freqs[q]
            tol = max(30.0, 1200 * math.log2(1 + 0.8 * sr / N / f))
            ok = any(np.any(np.abs(1200 * np.log2(f / (recent * m))) < tol) for m in (0.5, 1, 2, 3, 4, 5, 6, 7, 8))
            res["energy"] += sp[q]/top
            if not ok:
                res["foreign"] += sp[q]/top
                c = 1200 * np.log2(f / recent)
                fold = ((c + 600) % 1200) - 600
                res["strange"].append((float(sp[q]/top), round(float(f), 1), round(float(t), 1), int(round(float(fold[np.argmin(np.abs(fold))])))))
    res["strange"] = sorted(res["strange"], reverse=True)[:12]
    return res


if __name__ == "__main__":
    files = [f for f in sys.argv[1:] if os.path.exists(f[:-4] + ".notes.tsv")]
    if not files:
        sys.exit(__doc__)
    with ProcessPoolExecutor(3) as ex:
        rs = list(ex.map(one, files))
    for r in rs:
        a = max(1, r["asked"])
        print(f'{r["file"]:12s} notes looked for {r["asked"]:4d}  heard {100*r["heard"]/a:5.1f} %  off pitch {100*r["off"]/a:5.1f} %  '
              f'not found {100*r["missing"]/a:5.1f} %  | tones nobody plays {100*r["foreign"]/max(1e-9,r["energy"]):5.1f} %')
    a = max(1, sum(r["asked"] for r in rs))
    print(f'ALL {len(rs)}: heard {100*sum(r["heard"] for r in rs)/a:.1f} %, off {100*sum(r["off"] for r in rs)/a:.1f} %, not found '
          f'{100*sum(r["missing"] for r in rs)/a:.1f} %, foreign {100*sum(r["foreign"] for r in rs)/max(1e-9,sum(r["energy"] for r in rs)):.1f} %')
    for r in rs:
        if r["asked"] and (r["heard"] / r["asked"] < 0.9 or r["foreign"] / max(1e-9, r["energy"]) > 0.15):
            print("--", r["file"], "bad:", r["bad"][:5])
            print("   strange:", r["strange"][:6])
    sys.exit(any(r["asked"] and r["heard"] / r["asked"] < 0.9 for r in rs))
