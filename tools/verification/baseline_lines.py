#!/usr/bin/env python3
# tools/verification/baseline_lines.py: a recorded baseline's lines from several launches (AQ331, 005-10): one launch
# is one draw, and a kernel with two levels (fib_iterative, AQ329's 187.81 ms `appended`) moves by 15% from launch to
# launch. The first whole launch gives the order and every line that is not a kernel's; each kernel's line, and its
# guards' line after it, come from the launch whose `Pyco Script optimized` least time is that kernel's median among
# every launch that ran it (an odd count, so one launch's own figure, never a mean). fib_iterative is judged by fifteen
# launches, the five whole ones and ten of it alone (the auditor's ruling of 2026-11-20); every other kernel by five.
# Usage: python3 -I tools/verification/baseline_lines.py <launch output>... (the whole launches first, each lldb's
#   output of `--benchmark`, then any of one kernel alone): prints the baseline's lines, carriage returns taken off;
#   `self-test`: plants launches whose medians are known and prints `baseline_lines self-test: passed`, or what failed.
import re, sys

PREFIX = "pyco-script-benchmark-tests: "
KERNEL = re.compile(r"^" + re.escape(PREFIX) + r"([a-z_0-9]+)\(.*Pyco Script optimized ([0-9.]+)/")

# A launch's lines of the runner, in order.
def _lines(text):
    return [line.rstrip("\r") for line in text.replace("\r\n", "\n").split("\n") if line.rstrip("\r").startswith(PREFIX)]

# Each kernel's (least, its line, its guards' line) in one launch.
def _kernels(lines):
    found = {}
    for at, line in enumerate(lines):
        matched = KERNEL.match(line)
        if matched:
            guards = lines[at + 1] if at + 1 < len(lines) and lines[at + 1].startswith(f"{PREFIX}{matched.group(1)}'s guards:") else None
            found[matched.group(1)] = (float(matched.group(2)), line, guards)
    return found

# The baseline's lines and, for each kernel, the launches it was judged by: [(name, count, chosen least)].
def compose(texts):
    launches = [_lines(text) for text in texts]
    kernels = [_kernels(lines) for lines in launches]
    out = []
    judged = []
    skeleton = launches[0]
    at = 0
    while at < len(skeleton):
        matched = KERNEL.match(skeleton[at])
        if not matched:
            out.append(skeleton[at])
            at += 1
            continue
        name = matched.group(1)
        runs = sorted((found[name] for found in kernels if name in found), key=lambda run: run[0])
        chosen = runs[(len(runs) - 1) // 2]
        judged.append((name, len(runs), chosen[0]))
        out.append(chosen[1])
        if chosen[2] is not None:
            out.append(chosen[2])
        at += 2 if at + 1 < len(skeleton) and skeleton[at + 1].startswith(f"{PREFIX}{name}'s guards:") else 1
    return out, judged

def _launch(figures, extra=""):
    lines = [f"{PREFIX}waited 0 s for a quiet machine, load 2.00"]
    for name, least in figures:
        lines.append(f"{PREFIX}{name}(10): C++ 1.00/1.00 ms Pyco Script O0 9.00/9.00 ms Pyco Script optimized {least:.2f}/{least + 1:.2f} ms{extra}\r")
        lines.append(f"{PREFIX}{name}'s guards: from its guard size to its full, C++ {least:.2f} ms\r")
    lines.append(f"{PREFIX}load at the end 2.00")
    return "Process 1 launched\n" + "\n".join(lines) + "\nProcess 1 exited with status = 0\n"

def self_test():
    failures = []
    whole = [_launch([("fib", 10.0 + k), ("fib_iterative", [300.0, 340.0, 295.0, 330.0, 335.0][k])]) for k in range(5)]
    alone = [_launch([("fib_iterative", least)]) for least in [298.0, 297.0, 299.0, 296.0, 294.0, 341.0, 342.0, 300.5, 301.0, 302.0]]
    out, judged = compose(whole + alone)
    # fib: 10 to 14, its median 12, from the third launch; fib_iterative: 15 launches, its median the eighth least.
    every = sorted([300.0, 340.0, 295.0, 330.0, 335.0, 298.0, 297.0, 299.0, 296.0, 294.0, 341.0, 342.0, 300.5, 301.0, 302.0])
    if judged != [("fib", 5, 12.0), ("fib_iterative", 15, every[7])]:
        failures.append(f"the medians judged: {judged}")
    if not any("Pyco Script optimized 12.00/" in line for line in out) or not any(f"Pyco Script optimized {every[7]:.2f}/" in line for line in out):
        failures.append("a kernel's line is not its median launch's")
    if not any(line.startswith(f"{PREFIX}fib's guards:") and "12.00 ms" in line for line in out):
        failures.append("a kernel's guards' line is not its median launch's")
    if any("\r" in line for line in out) or out[0] != f"{PREFIX}waited 0 s for a quiet machine, load 2.00" or out[-1] != f"{PREFIX}load at the end 2.00":
        failures.append(f"the skeleton's lines, or a carriage return: {out[0]!r} ... {out[-1]!r}")
    if len(out) != 6:
        failures.append(f"{len(out)} lines, not 6")
    for failure in failures:
        print(f"baseline_lines self-test: FAILED: {failure}")
    print("baseline_lines self-test: passed" if not failures else f"baseline_lines self-test: {len(failures)} failed")
    return 1 if failures else 0

def main(arguments):
    if arguments == ["self-test"]:
        return self_test()
    if not arguments:
        print("usage: baseline_lines.py <launch output>... | self-test", file=sys.stderr)
        return 2
    out, judged = compose([open(path, errors="replace").read() for path in arguments])
    for line in out:
        print(line)
    for name, count, least in judged:
        print(f"judged: {name} by {count} launches, its median {least:.2f} ms", file=sys.stderr)
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
