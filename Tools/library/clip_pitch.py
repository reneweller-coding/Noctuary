"""Does a clip sound at the pitch its name says, and is it one note at all?

The engine pitches a tonal clip by the note at the end of its name (choir-03882_G#5.flac) and by nothing else: with
Pitch = Note every note of the conductor plays the clip transposed from there, with Pitch = Free it is moved to the
root or the fifth. The name was written by TextureGen's pitch detector, rounded to a semitone. So a clip thirty cents
flat, one named after the wrong partial, or one that holds a chord puts every preset that plays it out of tune, on
every note, and nothing that looks at the conductor's notes can see it (22.12.2026).

From the averaged spectrum of the clip's middle (sixteen windows of 1.5 s) the tonal peaks between 45 Hz and 5 kHz,
weighted by loudness (A-weighted power to the 0.3), are compared with the harmonics of the named note:

    cents     the clip's fine tuning against its name, -50 .. 50: where the harmonics fit best
    fit       0..1, the share of the peaks' weight on a harmonic of the named note at that tuning (within 30 cents)
    other     semitones to the note whose harmonics would fit better by at least 0.15, 0 if the name's is the best
    fit_other its share
    chord     the share on none of its harmonics but a third, fourth, fifth or sixth over it (within 30 cents)
    clash     the share a semitone, whole tone, tritone or seventh from it
    between   the share between the keys: more than 30 cents from every semitone over the note
    tones     its other notes: [semitones over the named note, share], the strongest first
    rough     the peaks against each other: Plomp-Levelt roughness of the pairs, normalised by the weights
    away      the share of the clip that stands on another note than its name's (12 places, 0.74 s each)
    foreign   the share of the weight heard as another note, averaged over those places: neither an octave nor a fifth
              of the note, nor a harmonic at least 15 dB under the loudest peak (a third: 9 dB)
    roughest  the roughness, averaged over those places
    tonal     how much of the band's loudness is in peaks at all (a low value: noise, the rest says little)

    Tools/TextureGen/.venv/Scripts/python Tools/library/clip_pitch.py [--dir <Textures>] [--jobs 6] [--limit N]

Written to Library/clip_pitch.json.
"""
import argparse
import glob
import json
import math
import os
import re
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "family"))
from family_constants import CONCERT_A  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
WIN = 65536


def note_hz(name):
    """The pitch at the end of a clip's name, in Hz (A4 = 440), or None."""
    m = re.search(r"_([A-G]#?)(-?\d)(?:_loop)?\.\w+$", name)
    if not m:
        return None
    midi = 12 * (int(m.group(2)) + 1) + NAMES.index(m.group(1))
    return CONCERT_A * 2.0 ** ((midi - 69) / 12.0)


def a_weight(f):
    """A-weighting in dB."""
    f2 = f * f
    r = (12194.0 ** 2 * f2 * f2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194.0 ** 2))
    return 20.0 * np.log10(np.maximum(r, 1e-9)) + 2.0


def peaks_of(x, sr, lo=45.0, hi=5000.0, top=48, WIN=WIN):
    """The tonal peaks of a mono signal: (Hz, weight) by falling weight, and the tonal share of the band."""
    if len(x) < WIN:
        x = np.pad(x, (0, WIN - len(x)))
    hop = max(1, (len(x) - WIN) // 15)
    w = np.hanning(WIN)
    p = np.zeros(WIN // 2 + 1)
    n = 0
    for i in range(0, len(x) - WIN + 1, hop):
        s = np.fft.rfft(x[i:i + WIN] * w)
        p += s.real ** 2 + s.imag ** 2
        n += 1
    p /= max(1, n)
    hz = sr / WIN
    db = 10.0 * np.log10(p + 1e-20)
    a, b = int(lo / hz), int(hi / hz)
    # the floor: the median over a third octave each side, on a coarse grid
    grid = np.unique(np.round(np.geomspace(a, b, 160)).astype(int))
    fl = np.interp(np.arange(len(db)), grid, [np.median(db[max(1, int(g / 1.12)):int(g * 1.12) + 4]) for g in grid])
    mid = db[a:b]
    k = a + np.flatnonzero((mid >= db[a - 1:b - 1]) & (mid > db[a + 1:b + 1]) & (mid > fl[a:b] + 14.0))
    if not len(k):
        return np.zeros(0), np.zeros(0), 0.0
    d0, d1, d2 = db[k - 1], db[k], db[k + 1]
    f = (k + 0.5 * (d0 - d2) / (d0 - 2 * d1 + d2 - 1e-12)) * hz
    lev = d1 + a_weight(f)
    keep = lev > lev.max() - 45.0
    f, lev, k = f[keep], lev[keep], k[keep]
    wt = 10.0 ** (0.03 * (lev - lev.max()))
    o = np.argsort(-wt)
    f, wt, k = f[o], wt[o], k[o]
    out = []   # one peak per 25 cents: the skirts of a wavering partial are not notes of their own
    for i in range(len(f)):
        if all(abs(1200.0 * math.log2(f[i] / f[j])) > 25.0 for j in out):
            out.append(i)
        if len(out) >= top:
            break
    band = np.sum(p[a:b] * 10.0 ** (0.1 * a_weight(np.arange(a, b) * hz)))
    ton = sum(np.sum(p[j - 3:j + 4]) * 10.0 ** (0.1 * float(a_weight(np.array([j * hz]))[0])) for j in k[out])
    return f[out], wt[out], float(min(1.0, ton / band))


def comb_fit(f, w, f0, tol=30.0, nmax=16):
    """The share of the weight on a harmonic of f0 (f0/2, f0/4 count as f0's octaves), of the peaks up to nmax * f0."""
    r = f / f0
    use = r <= nmax * 1.02
    if not use.any():
        return 0.0
    r, w = r[use], w[use]
    n = np.where(r < 0.75, 2.0 ** np.round(np.log2(r)), np.maximum(1.0, np.round(r)))
    c = np.abs(1200.0 * np.log2(r / n))
    return float(np.sum(w[c <= tol]) / np.sum(w))


def rest_of(f, w, f0, tol=30.0, nmax=16):
    """What the peaks off the harmonics of f0 are: the shares chord, clash, between, and the notes themselves."""
    r = f / f0
    use = r <= nmax * 1.02
    r, w = r[use], w[use]
    if not len(r):
        return 0.0, 0.0, 0.0, []
    n = np.where(r < 0.75, 2.0 ** np.round(np.log2(r)), np.maximum(1.0, np.round(r)))
    off = np.abs(1200.0 * np.log2(r / n)) > tol
    semi = 12.0 * np.log2(r)
    pc = np.round(semi).astype(int) % 12
    keyed = np.abs(semi - np.round(semi)) * 100.0 <= tol
    tot = np.sum(w)
    by = [float(np.sum(w[off & keyed & (pc == k)]) / tot) for k in range(12)]
    chord = sum(by[k] for k in (0, 3, 4, 5, 7, 8, 9))
    clash = sum(by[k] for k in (1, 2, 6, 10, 11))
    tones = sorted(([k, round(v, 3)] for k, v in enumerate(by) if v >= 0.04), key=lambda x: -x[1])
    return chord, clash, float(np.sum(w[off & ~keyed]) / tot), tones


def roughness(f, w):
    """Plomp-Levelt roughness of all pairs (Sethares' curve), weighted by the quieter one, over the summed weight."""
    if len(f) < 2:
        return 0.0
    o = np.argsort(f)
    f, w = f[o], w[o]
    i, j = np.triu_indices(len(f), 1)
    s = 0.24 / (0.0207 * f[i] + 18.96)
    d = f[j] - f[i]
    return float(np.sum(np.minimum(w[i], w[j]) * 5.0 * (np.exp(-3.51 * s * d) - np.exp(-5.75 * s * d))) / np.sum(w))


def foreign_of(f, w, f0):
    """The share of the weight heard as another note than f0 (see the head)."""
    r = f / f0
    st = 12.0 * np.log2(r)
    k = np.round(st)
    pc = k.astype(int) % 12
    ok = (np.abs(st - k) < 0.3) & ((pc == 0) | (pc == 7))
    h = np.maximum(1.0, np.round(r))
    ok |= (r > 0.9) & (h <= 20) & (np.abs(1200.0 * np.log2(r / h)) <= 30.0) & (w < np.where(pc == 4, 0.55, 0.35))
    ok |= r > 24.0
    return float(np.sum(w[~ok]) / np.sum(w))


def salience(f, w, f0):
    """How much of the weight a note accounts for, its first harmonics counted most (Texture::tuneToNote's)."""
    part = np.array([1.0, 1.0, 1.0, 0.8, 0.8, 0.4, 0.6, 0.1, 0.5])
    r = f[None, :] / np.atleast_1d(f0)[:, None]
    h = np.where(r < 0.75, 2.0 ** np.round(np.log2(r)), np.maximum(1.0, np.round(r)))
    p = np.where(h < 1.0, 1.0, part[np.clip(h, 0, 8).astype(int)]) * ((r > 0.23) & (r < 8.5))
    return np.sum(p * w * np.exp(-(1200.0 * np.log2(r / h) / 18.0) ** 2), axis=1) / np.sum(w)


def along(x, sr, f0, places=12, win=32768):
    """away, foreign and roughest: the clip looked at place by place."""
    if len(x) < win:
        return 0.0, 1.0, 0.0
    cents = np.arange(-600, 600, 10)
    notes = f0 * 2.0 ** (cents / 1200.0)
    near = np.abs(cents) <= 50
    away, fo, ro = [], [], []
    for i in range(places):
        a = (len(x) - win) * i // (places - 1)
        f, w, _ = peaks_of(x[a:a + win], sr, top=24, WIN=win)
        if not len(f):
            continue
        s = salience(f, w, notes)
        own = np.max(s[near])
        away.append(np.max(s) > own + 0.15)
        fo.append(foreign_of(f, w, notes[near][np.argmax(s[near])]))
        ro.append(roughness(f, w))
    if not fo:
        return 0.0, 1.0, 0.0
    return float(np.mean(away)), float(np.mean(fo)), float(np.mean(ro))


def measure(path):
    """One clip: (name, figures) or (name, None) when the name carries no note."""
    import soundfile as sf
    name = os.path.basename(path)
    f0 = note_hz(name)
    if f0 is None:
        return name, None
    with sf.SoundFile(path) as s:
        sr = s.samplerate
        whole = s.read(dtype="float32", always_2d=True).mean(axis=1)
    n = min(len(whole), int(11.0 * sr))
    x = whole[(len(whole) - n) // 2:][:n]
    f, w, tonal = peaks_of(x, sr)
    if len(f) == 0:
        return name, {"cents": 0, "fit": 0.0, "chord": 0.0, "clash": 0.0, "between": 0.0,
                      "tones": [], "other": 0, "fit_other": 0.0, "rough": 0.0, "away": 0.0, "foreign": 1.0, "roughest": 0.0, "tonal": 0.0, "peaks": 0}
    # fine tuning: the first harmonics only, with a soft edge
    r = f / f0
    low = r <= 8.5
    rr, ww = (r[low], w[low]) if low.any() else (r, w)
    best, cents = -1.0, 0
    for c in range(-50, 51, 2):
        q = rr / 2.0 ** (c / 1200.0)
        n = np.where(q < 0.75, 2.0 ** np.round(np.log2(q)), np.maximum(1.0, np.round(q)))
        e = 1200.0 * np.log2(q / n)
        v = float(np.sum(ww * np.exp(-(e / 14.0) ** 2)))
        if v > best:
            best, cents = v, c
    fit = comb_fit(f, w, f0 * 2.0 ** (cents / 1200.0))
    other, fo = 0, fit
    for semi in range(-6, 6):
        if semi == 0:
            continue
        for c in range(-50, 51, 10):
            v = comb_fit(f, w, f0 * 2.0 ** (semi / 12.0 + c / 1200.0))
            if v > fo + 1e-6 and v > fit + 0.15:
                other, fo = semi, v
    away, foreign, roughest = along(whole, sr, f0 * 2.0 ** (cents / 1200.0))
    chord, clash, between, tones = rest_of(f, w, f0 * 2.0 ** (cents / 1200.0))
    return name, {"cents": cents, "fit": round(fit, 3), "chord": round(chord, 3), "clash": round(clash, 3),
                  "between": round(between, 3), "tones": tones, "other": other, "fit_other": round(fo, 3),
                  "rough": round(roughness(f, w), 4), "away": round(away, 3),
                  "foreign": round(foreign, 3), "roughest": round(roughest, 4), "tonal": round(tonal, 3), "peaks": int(len(f))}


def low_priority():
    """Workers below normal priority: the machine is worked on."""
    if os.name == "nt":
        import ctypes
        k = ctypes.windll.kernel32
        k.GetCurrentProcess.restype = ctypes.c_void_p
        k.SetPriorityClass(ctypes.c_void_p(k.GetCurrentProcess()), 0x4000)


def main():
    """Measures every clip and writes the table."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", default=os.path.join(ROOT, "Library", "Textures"))
    ap.add_argument("--out", default=os.path.join(ROOT, "Library", "clip_pitch.json"))
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--limit", type=int, default=0, help="every k-th clip, so that about N are measured")
    a = ap.parse_args()
    files = sorted(glob.glob(os.path.join(a.dir, "*.flac")))
    if a.limit and len(files) > a.limit:
        files = files[::max(1, len(files) // a.limit)]
    out = {}
    with ProcessPoolExecutor(a.jobs, initializer=low_priority) as ex:
        for i, (n, r) in enumerate(ex.map(measure, files, chunksize=16)):
            if r is not None:
                out[n] = r
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, indent=0, sort_keys=True)
        f.write("\n")
    print(f"{len(out)} of {len(files)} clips -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
