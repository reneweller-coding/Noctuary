"""Runs ambient_selftest a test at a time in several processes, the longest first.

In one process the tests take as long as all of them together (some eight minutes, half of it testResearchBatch); in
four they take little more than that one. Every test runs, each in a process and a temporary folder of its own, and the
output of a test that fails is printed whole.

    python Tools/run_selftest.py build/release/Tests/ambient_selftest.exe [--jobs 4] [--only a,b]

Exit code 0 when every test passed.
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile
import time

#: The long ones, so that none of them starts last; the others follow in the order of --list.
LONGEST = ["testResearchBatch", "testNearLayer", "testConductorArrives", "testCast", "testFloorSpread",
           "testPitchInvariants", "testWhoPlaysTicker", "testConductorsNoUnison", "testConductorsListen",
           "testAfterTheClassics", "testConductorOwnVoices", "testModulation", "testJamHeard", "testReviewRound"]


def run(exe, number, name):
    """One test in a process of its own: (name, exit code, seconds, output)."""
    start = time.time()
    with tempfile.TemporaryDirectory(prefix="noctuary_selftest_", ignore_cleanup_errors=True) as tmp:
        env = dict(os.environ, TEMP=tmp, TMP=tmp, TMPDIR=tmp)
        env.pop("AMBIENT_MUTE", None)   # a muted engine measures silence
        flags = 0x4000 | 0x08000000 if os.name == "nt" else 0   # below normal, no window
        r = subprocess.run([exe, "--only", str(number)], capture_output=True, text=True, encoding="utf-8",
                           errors="replace", env=env, creationflags=flags)
    return name, r.returncode, time.time() - start, r.stdout + r.stderr


def main():
    """Lists the tests, runs them and reports; the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--only", default="", help="parts of test names, separated by commas")
    a = ap.parse_args()
    exe = os.path.abspath(a.exe)
    listing = subprocess.run([exe, "--list"], capture_output=True, text=True, check=True).stdout
    tests = [(int(n), name) for n, name in re.findall(r"^\s*(\d+)\s+(\w+)\s*$", listing, re.M)]
    if a.only:
        parts = [p.lower() for p in a.only.split(",") if p]
        tests = [t for t in tests if any(p in t[1].lower() for p in parts)]
    if not tests:
        print("no test selected")
        return 2
    tests.sort(key=lambda t: (LONGEST.index(t[1]) if t[1] in LONGEST else len(LONGEST), t[0]))
    start, failed = time.time(), []
    with concurrent.futures.ThreadPoolExecutor(max(1, a.jobs)) as pool:
        for job in concurrent.futures.as_completed([pool.submit(run, exe, n, name) for n, name in tests]):
            name, code, secs, out = job.result()
            if code != 0:
                failed.append(name)
                print(f"---- {name}: exit {code}\n{out}", flush=True)
            else:
                print(f"  {name} {secs:.1f} s", flush=True)
    print(f"selftest: {len(tests)} tests in {time.time() - start:.0f} s, "
          + (f"FAILED: {', '.join(failed)}" if failed else "all passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
