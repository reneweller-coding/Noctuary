"""Whether a value of Constants.h is written a second time: pi, 2 pi, the roots, the sample rate, A4 and C4, ln 1000, the speed of sound.

    python Tools/family/check_constants.py          # exit 1 and the places, if there are any

Read are the C++, CUDA and Python files the repository keeps, but for third-party code, the tables (presets, their
measurements), comments and texts. Fine is a line that names several rates, for it means them, and one that ends in
"// constant: <why>" ("# constant: ..." in Python). The same file in every instrument of the family (sync_shared.py).
"""
import os
import re
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SKIP = re.compile(r"ThirdParty/|neonshim|/Constants\.h$|Presets\.(cpp|h)$|PresetMeta|Help\.cpp$|check_constants\.py$")
#: what is looked for: (the constant, the number as it would be written)
NUMBERS = (
    ("Pi, PiD", r"\b3\.1415\d*f?\b"), ("TwoPi, TwoPiD", r"\b6\.28318\d*f?\b"), ("0.5 * PiD", r"\b1\.5707\d*f?\b"),
    ("Sqrt2, Sqrt2D", r"\b1\.4142\d*f?\b"), ("SqrtHalf, SqrtHalfD", r"(?<![\d.])0?\.70710?\d*f?\b"),
    ("Ln1000, Ln1000D", r"\b6\.90(?:77\d*|8)f?\b"), ("SpeedOfSound", r"\b343(?:\.0*)?f?\b"),
    ("DefaultSampleRate", r"(?<![\w.])48000(?:\.0*)?f?\b"), ("MiddleC", r"\b261\.62\d*f?\b"),
    ("ConcertA", r"\b440(?:\.0*)?f?\b(?=.*(?:- ?69|/ ?12))|(?:- ?69|69(?:\.0)? \+).*\b440(?:\.0*)?f?\b"
     r"|log2f?\(.*/ ?440(?:\.0*)?f?\b"),
)
#: a constant's name given to something else in C++: a second definition, or (24.12.2026, a slip that left Empyrean's
#: moving pictures standing still) one made of itself, "const float Pi = Pi;"
AGAIN = re.compile(r"\b(?:const|constexpr|float|double|auto)\b[^;=()]*\b(Pi|PiD|TwoPi|TwoPiD|Sqrt2|Sqrt2D|SqrtHalf|SqrtHalfD|Ln1000"
                   r"|Ln1000D|SpeedOfSound|DefaultSampleRate|MiddleC|ConcertA|MixGateDb|PlayedLufs)\s*=[^=]")
PYTHON = ("DefaultSampleRate", "MiddleC", "ConcertA")   # Python has pi of its own (math.pi)


def main():
    """Prints the second places; the exit code says whether there are any."""
    listed = subprocess.run(["git", "ls-files", "*.h", "*.cpp", "*.cu", "*.cuh", "*.in", "*.py"], cwd=ROOT, capture_output=True, text=True)
    if listed.returncode:
        print("check_constants: not a git checkout, nothing checked")
        return 0
    found = 0
    for name in listed.stdout.split("\n"):
        path = os.path.join(ROOT, name)
        if not name or SKIP.search(name) or not os.path.isfile(path):
            continue
        py, quoted = name.endswith(".py"), False
        with open(path, encoding="utf-8", errors="replace") as f:
            for i, line in enumerate(f, 1):
                if py:
                    quotes = line.count('"""')
                    if quoted or quotes:
                        quoted ^= quotes % 2 == 1
                        continue
                if re.search(r"(//|#) constant:|44100|96000", line) or re.match(r"\s*(\*|/\*|//|#(?!\w))", line):
                    continue
                code = re.sub(r'"(?:[^"\\]|\\.)*"' + (r"|'(?:[^'\\]|\\.)*'" if py else ""), '""', line)
                code = re.sub(r"\s#.*" if py else r"//.*", "", code)
                again = None if py else AGAIN.search(code)
                if again:
                    found += 1
                    print("%s:%d: %s  -> %s is Constants.h's name" % (name, i, line.strip()[:110], again.group(1)))
                for constant, number in NUMBERS:
                    if (not py or constant in PYTHON) and re.search(number, code):
                        found += 1
                        print("%s:%d: %s  -> %s (Constants.h)" % (name, i, line.strip()[:110], constant))
    print("check_constants: every value once" if not found else "check_constants: %d second places" % found)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
