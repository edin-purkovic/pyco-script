#!/usr/bin/env python3
# tools/verification/window.py: a window's figures (window.sh): each kernel's Pyco Script optimized least time a launch,
# from the runners' whole launches (`<name>-<k>.out`, k 1 to 5) and fib_iterative's ten more (`<name>-fib-<k>.out`, k
# 6 to 15), its median per runner, and each runner's median over the base's (the first named). A kernel whose launches
# are not all there is not compared, and said; a runner past 1.05 of the base, or under 1 / 1.05 of it, is named.
# Usage: python3 -I tools/verification/window.py <scratch directory> <base> <runner>...   (exits 1 when one is named)
#        python3 -I tools/verification/window.py --self-test
import os, re, shutil, statistics, sys, tempfile

LINE = re.compile(r"^pyco-script-benchmark-tests: ([a-z_0-9]+)\(.*Pyco Script optimized ([0-9.]+)/[0-9.]+ ms")
BOUND = 1.05


def times(directory, which):
    found = {}
    paths = [f"{directory}/{which}-{launch}.out" for launch in range(1, 6)] + [f"{directory}/{which}-fib-{launch}.out" for launch in range(6, 16)]
    for path in paths:
        try:
            text = open(path, encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        for line in text.split("\n"):
            match = LINE.match(line.replace("\r", "").strip())
            if match:
                found.setdefault(match.group(1), []).append(float(match.group(2)))
    return found


def judge(directory, runners):
    runs = {which: times(directory, which) for which in runners}
    base = runners[0]
    named = []
    lines = []
    kernels = sorted(runs[base])
    for kernel in kernels:
        want = 15 if kernel == "fib_iterative" else 5
        counts = {which: len(runs[which].get(kernel, [])) for which in runners}
        if any(count != want for count in counts.values()):
            lines.append(f"{kernel}: launches {counts}: NOT COMPARED")
            named.append(f"{kernel} (uncompared)")
            continue
        medians = {which: statistics.median(runs[which][kernel]) for which in runners}
        ratios = []
        for which in runners[1:]:
            ratio = medians[which] / medians[base]
            ratios.append(f"{which}/{base} {ratio:.3f}")
            if ratio > BOUND or ratio < 1 / BOUND:
                named.append(f"{kernel} ({which}/{base} {ratio:.3f})")
        spread = ", ".join(f"{which} {medians[which]:.2f} ({min(runs[which][kernel]):.2f} to {max(runs[which][kernel]):.2f})" for which in runners)
        lines.append(f"{kernel}: {spread}; {', '.join(ratios)}")
    lines.append(f"{len(kernels)} kernels; past {BOUND} of {base} either way, or uncompared: {', '.join(named) if named else 'none'}")
    return lines, named


def self_test():
    failures = []
    directory = tempfile.mkdtemp(prefix="window_self_test_")
    try:
        def launch(which, name, value):
            with open(os.path.join(directory, f"{which}-{name}.out"), "a") as out:
                out.write(f"pyco-script-benchmark-tests: hash(100): C++ 1.00 ms, Pyco Script optimized {value:.2f}/{value + 1:.2f} ms\n")
        for k in range(1, 6):
            launch("A", k, 60.0)
            launch("B", k, 61.0)
        lines, named = judge(directory, ["A", "B"])
        if named or "B/A 1.017" not in lines[0]:
            failures.append(f"a runner within 1.05 must not be named: {lines}")
        for k in range(1, 6):
            open(os.path.join(directory, f"B-{k}.out"), "w").close()
            launch("B", k, 70.0)
        lines, named = judge(directory, ["A", "B"])
        if not named or "hash (B/A 1.167)" not in named[0]:
            failures.append(f"a runner past 1.05 must be named: {named}")
        os.remove(os.path.join(directory, "B-5.out"))
        lines, named = judge(directory, ["A", "B"])
        if not named or "uncompared" not in named[0]:
            failures.append(f"a kernel short of a launch must be named uncompared: {named}")
    finally:
        shutil.rmtree(directory, ignore_errors=True)
    for failure in failures:
        print(f"window self-test: FAILED: {failure}")
    print("window self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if len(sys.argv) < 4:
        print("usage: window.py <scratch directory> <base> <runner>... | --self-test")
        sys.exit(2)
    lines, named = judge(sys.argv[1], sys.argv[2:])
    print("\n".join(lines))
    sys.exit(1 if named else 0)
