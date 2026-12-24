"""The values of Constants.h for the Python tools: read from the C++ header, so there is one place that writes them.

    sys.path.insert(0, <Tools/family>)
    from family_constants import CONCERT_A, MIDDLE_C, SAMPLE_RATE, PLAYED_LUFS

The same file in every instrument of the family (Tools/family/sync_shared.py); it finds the header of the repository it
stands in. Standard library only.
"""
import glob
import os
import re

HEADER = glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Core", "include", "*", "Constants.h"))[0]


def value(name):
    """The number a constant of the header is defined as."""
    with open(HEADER, encoding="utf-8") as f:
        m = re.search(r"constexpr double\s+%s\s*=\s*([0-9.eE+-]+);" % name, f.read())
    if not m:
        raise KeyError("%s is not a plain number in %s" % (name, HEADER))
    return float(m.group(1))


SAMPLE_RATE = int(value("DefaultSampleRate"))   # Hz, as an int: files and FFTs count with it
CONCERT_A = value("ConcertA")                   # A4, Hz
MIDDLE_C = value("MiddleC")                     # C4, Hz
PLAYED_LUFS = value("PlayedLufs")               # what a preset is levelled to as it plays
