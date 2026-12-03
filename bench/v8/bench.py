#!/usr/bin/env python3
"""Octane 2.0 on the clang and the vcc d8: score per subtest, vcc/clang.

Octane is checked into V8 (test/benchmarks/data/octane) and runs in d8
alone.  Each run pins d8 to one CPU (taskset) and is repeated; the table
shows the median score of each build and the ratio vcc/clang (below 1:
vcc's d8 is slower).  doc/RESEARCH-v8-benchmark.md says why Octane and
what the numbers show.

  bench/v8/bench.py [-n RUNS] [--cpu N] [--flags '--jitless'] [SUITE...]

SUITE picks subtests by file (splay, regexp, code-load, pdfjs, ...);
default all.  --perf SUITE records `perf record` of the vcc d8 on one
suite into build/v8/perf-SUITE-{clang,vcc}.data.
"""
import argparse
import os
import re
import statistics
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WORK = os.environ.get("VROOM_WORK", os.path.join(ROOT, "work"))
V8 = os.path.join(WORK, "v8-root", "v8")
OCTANE = os.path.join(V8, "test", "benchmarks", "data", "octane")
BUILDS = ("clang", "vcc")

# Files each suite loads after base.js, in run.js's order.
SUITES = {
    "richards": ["richards.js"],
    "deltablue": ["deltablue.js"],
    "crypto": ["crypto.js"],
    "raytrace": ["raytrace.js"],
    "earley-boyer": ["earley-boyer.js"],
    "regexp": ["regexp.js"],
    "splay": ["splay.js"],
    "navier-stokes": ["navier-stokes.js"],
    "pdfjs": ["pdfjs.js"],
    "mandreel": ["mandreel.js"],
    "gbemu": ["gbemu-part1.js", "gbemu-part2.js"],
    "code-load": ["code-load.js"],
    "box2d": ["box2d.js"],
    "zlib": ["zlib.js", "zlib-data.js"],
    "typescript": ["typescript.js", "typescript-input.js", "typescript-compiler.js"],
}

DRIVER = """
BenchmarkSuite.RunSuites({
  NotifyResult: function(name, result) { print(name + ': ' + result); },
  NotifyError: function(name, error) { print(name + ': ERROR ' + error); },
  NotifyScore: function(score) { print('Score: ' + score); }
});
"""


def d8_path(build):
    return os.path.join(V8, "out", build, "d8")


def command(build, suites, flags, cpu, out_dir):
    driver = os.path.join(out_dir, "driver.js")
    with open(driver, "w") as f:
        f.write(DRIVER)
    files = ["base.js"]
    for s in suites:
        files.extend(SUITES[s])
    cmd = []
    if cpu is not None:
        cmd = ["taskset", "-c", str(cpu)]
    cmd.append(d8_path(build))
    cmd.extend(flags)
    cmd.extend(files)
    cmd.append(driver)
    return cmd


def run_once(build, suites, flags, cpu, out_dir):
    cmd = command(build, suites, flags, cpu, out_dir)
    p = subprocess.run(cmd, cwd=OCTANE, capture_output=True, text=True)
    scores = {}
    for line in p.stdout.splitlines():
        m = re.match(r"^(\w+): (\d+(?:\.\d+)?)$", line)
        if m:
            scores[m.group(1)] = float(m.group(2))
        elif "ERROR" in line:
            sys.stderr.write("%s: %s\n" % (build, line))
    if p.returncode != 0:
        sys.stderr.write("%s: d8 exited %d\n%s" % (build, p.returncode, p.stderr))
    return scores


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-n", "--runs", type=int, default=3)
    ap.add_argument("--cpu", type=int, default=2, help="CPU to pin d8 to (-1: none)")
    ap.add_argument("--flags", default="", help="extra d8 flags, e.g. --jitless")
    ap.add_argument("--perf", metavar="SUITE", help="perf record both d8s on SUITE")
    ap.add_argument("suites", nargs="*")
    a = ap.parse_args()

    out_dir = os.path.join(ROOT, "build", "v8")
    os.makedirs(out_dir, exist_ok=True)
    flags = a.flags.split()
    cpu = a.cpu
    if cpu < 0:
        cpu = None
    suites = a.suites
    if not suites:
        suites = list(SUITES)
    for s in suites:
        if s not in SUITES:
            sys.exit("unknown suite %s (one of %s)" % (s, " ".join(SUITES)))

    if a.perf:
        for build in BUILDS:
            data = os.path.join(out_dir, "perf-%s-%s.data" % (a.perf, build))
            cmd = ["perf", "record", "-q", "-o", data, "--"]
            cmd += command(build, [a.perf], flags, cpu, out_dir)
            subprocess.run(cmd, cwd=OCTANE, check=True)

            print("perf report -i %s --no-children --sort sym" % data)
        return

    results = {b: {} for b in BUILDS}
    for i in range(a.runs):
        for build in BUILDS:  # interleaved, so load drift hits both
            for name, score in run_once(build, suites, flags, cpu, out_dir).items():
                results[build].setdefault(name, []).append(score)

    names = [n for n in results["clang"] if n != "Score"]
    if "Score" in results["clang"]:
        names.append("Score")
    print("%-16s %10s %10s %7s" % ("subtest", "clang", "vcc", "vcc/cl"))
    for n in names:
        c = statistics.median(results["clang"][n])
        v = statistics.median(results["vcc"].get(n, [0]))
        ratio = 0.0
        if c:
            ratio = v / c
        print("%-16s %10.0f %10.0f %7.2f" % (n, c, v, ratio))


if __name__ == "__main__":
    main()
