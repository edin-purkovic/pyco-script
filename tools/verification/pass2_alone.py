#!/usr/bin/env python3
# tools/verification/pass2_alone.py: pass 2's conditions by hand, keeping what pass 2 drops (the auditor's ruling at
# 01-2b): a scratch copy of the tree; the base of every suite a named row runs, on each preset it runs on, every case,
# growth included, its growth lines kept, its highest ratio the noise floor its rows' verdicts are judged against
# (`base:` must name every such suite); then each named row's edits applied as reversions.py's run_row applies them
# (the flag first in its file when flagged), its suite built at -j 4 on the row's own preset (configured when its
# build directory is missing), every case run under lldb with a time limit in a group of its own, in carry.py's fixed
# environment, the binary killed by path after, then restored. Each row's line keeps its FAIL lines, every `..., not
# linear` line and its highest `grew ... times` line, and gives its verdict: a growth case's catch (24 or more)
# stands when its suite's floor in the same run is 12 or under, else is to rerun on a quiet machine (CLAUDE.md, the
# second amendment of 2026-11-03); a catch by a time limit alone (the runner's, the harness's, the engine's watchdog,
# perl's alarm) is to rerun on a quiet machine; a catch by a case that times nothing, an assert, a sanitizer or a
# crash stands; a miss stands. Swap, free pages and load at the start and the end; our crash reports before and after.
# Its builds and runs hold one slot of pyco-script's gate (gate.py, group `table`, AQ159), taken before the copy is
# built and given back at its end.
# Usage: python3 -I tools/verification/pass2_alone.py <tree> <scratch> <seed> rows:<keys> [base:<suites>]
# The log is <scratch>/pass2_alone.log, its last line RUN ENDED.
import json
import os
import re
import subprocess
import sys
import time

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import carry  # noqa: E402
import installed_gate  # noqa: E402
gate = installed_gate.load()  # the installed gate (AQ338), else this tree's
import processes  # noqa: E402

tree, scratch, seed = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
keys = next((argument[5:].split(",") for argument in sys.argv[4:] if argument.startswith("rows:")), [])
base_suites = next((argument[5:].split(",") for argument in sys.argv[4:] if argument.startswith("base:")), [])
os.makedirs(scratch, exist_ok=True)
work = os.path.join(scratch, "tree")
log = open(os.path.join(scratch, "pass2_alone.log"), "a")
FLAG = "[[maybe_unused]] static volatile bool _reversion = true;\n[[maybe_unused]] static volatile unsigned _reversion_sink = 0;\n"
OURS = re.compile(r"^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-")
NOT_LINEAR = re.compile(r": ([0-9.]+) times, not linear$")


def say(text):
    log.write(time.strftime("%Y-%m-%d %H:%M:%S ") + text + "\n")
    log.flush()


def conditions():
    swap = subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout.strip()
    free = next((line for line in subprocess.run(["vm_stat"], capture_output=True, text=True).stdout.split("\n") if line.startswith("Pages free")), "").split()[-1]
    level = subprocess.run(["sysctl", "-n", "kern.memorystatus_vm_pressure_level"], capture_output=True, text=True).stdout.strip()
    return f"memory pressure level {level} (1 normal); swap {swap}; pages free {free}; load {os.getloadavg()[0]:.2f} {os.getloadavg()[1]:.2f} {os.getloadavg()[2]:.2f}"


def reports():
    folder = os.path.expanduser("~/Library/Logs/DiagnosticReports")
    return sum(1 for name in os.listdir(folder) if OURS.match(name)) if os.path.isdir(folder) else 0


def run_suite(name, every_growth_line, preset="debug"):
    # The suite's every case, growth included; its FAIL lines, its growth lines and its summary.
    binary = os.path.join(work, "build", preset, "bin", f"pyco-script-{name}-tests")
    started = time.time()
    run = subprocess.run(["perl", "-e", "setpgrp(0,0); alarm 1200; exec @ARGV", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", binary, f"--seed={seed}"],
                         capture_output=True, text=True, errors="replace", env=carry.ENVIRONMENT)
    subprocess.run(["pkill", "-f", f"^{binary}( |$)"])
    lines = (run.stdout + "\n" + run.stderr).split("\n")
    fails = [line.strip() for line in lines if line.startswith("FAIL ") and not line.rstrip().endswith("times, not linear")]
    summary = [line.strip() for line in lines if line.startswith(f"pyco-script-{name}-tests:") and "cases," in line]
    grew = [line.strip() for line in lines if " grew " in line and "times for 8 times the items" in line] if every_growth_line else []
    stops = [line.strip() for line in lines if "stop reason" in line][:1]
    ended = [] if summary else ["ENDED WITHOUT ITS SUMMARY"]
    judged = [f"lldb's verdict: {processes.lldb_verdict(run.stdout + chr(10) + run.stderr, f'pyco-script-{name}-tests')}"]
    return fails + carry.growth_lines(lines) + grew + summary + stops + ended + judged + [f"({time.time() - started:.0f} s)"]


# The marks of a catch that only load can make: carry.py's one list (AQ78).
TIME_MARKS = carry.LOAD_MARKS


_GREW = re.compile(r" grew ([0-9.]+) times for 8 times the items")


def floor_of(shown):
    # A base run's highest growth ratio, its noise floor under the run's own conditions; None with no growth case.
    found = [float(match.group(1)) for line in shown for match in [_GREW.search(line)] if match]
    return max(found) if found else None


def verdict(shown, floor):
    ratios = [float(found.group(1)) for line in shown for found in [NOT_LINEAR.search(line)] if found]
    timed = any(mark in line for line in shown for mark in TIME_MARKS)
    failed = any(line.startswith("lldb's verdict: FAILED") for line in shown)
    if not carry.caught(" ".join(shown)) and not timed:
        # lldb's verdict alone (AQ118): an exit past the summary that no mark names, a leak report's, say, which load
        # can't make, since a run load ends prints no summary.
        return "caught by its exit status alone (lldb's verdict): stands" if failed else "not caught: stands"
    if not ratios:
        # A FAIL of a case that times nothing, an assert, a sanitizer's report or a crash stands; a time limit's
        # catch alone does not.
        others = [line for line in shown if line.startswith("FAIL ") and not any(mark in line for mark in TIME_MARKS)] + [line for line in shown if "stop reason" in line and "SIGALRM" not in line]
        return "caught by its other marks: stands" if others else "a time limit's catch: to rerun on a quiet machine"
    # A growth case's catch against the noise floor its suite's base showed in the same run (CLAUDE.md, the second
    # amendment of 2026-11-03): at 24 or more, it stands while that floor is 12 or under, since noise inflating one
    # size's least-of-three processor time 2.7 times against the other's would show there first.
    if floor is None:
        return f"caught at {max(ratios):.1f} times, with no base floor for its suite: to rerun on a quiet machine"
    if floor <= 12.0:
        return f"caught at {max(ratios):.1f} times, its suite's floor {floor:.1f}: stands"
    return f"caught at {max(ratios):.1f} times, its suite's floor {floor:.1f}, above 12: to rerun on a quiet machine"


def main():
    say(f"RUN BEGINS: pass 2's conditions by hand, rows {','.join(keys)}, base {','.join(base_suites) or 'none'}, --seed={seed}, in carry.py's fixed environment; this log")
    say(f"at the start: {conditions()}; crash reports (ours) before: {reports()}")
    dumped = subprocess.run([sys.executable, "-I", os.path.join(os.path.dirname(os.path.abspath(__file__)), "reversions.py"), tree, os.path.join(scratch, "dump"), "dump", f"rows:{','.join(keys)}"], capture_output=True, text=True)
    rows = {entry["key"]: entry for entry in json.loads(dumped.stdout)} if keys else {}
    missing = [key for key in keys if key not in rows]
    if missing:
        say(f"rows not defined, so not run: {', '.join(missing)}")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", tree + "/", work + "/"], check=True)
    os.chdir(work)
    claim = gate.acquire("pass 2's conditions by hand", "table", 1, os.getpid(), say)
    try:
        run_rows(rows)
    finally:
        gate.release(claim)
    say(f"at the end: {conditions()}; crash reports (ours) after: {reports()}")
    say("RUN ENDED")

def run_rows(rows):
    subprocess.run(["cmake", "--preset", "debug"], capture_output=True, check=True)
    # Every suite a row names must have its base, on each preset its rows run on, for the floor its verdicts need.
    unbased = sorted({rows[key]["suite"] for key in keys if key in rows} - set(base_suites))
    if unbased:
        say(f"the rows name suites base: does not: {', '.join(unbased)}, so nothing runs")
        return
    floors = {}
    for name, preset in sorted({(rows[key]["suite"], rows[key]["preset"]) for key in keys if key in rows} | {(name, "debug") for name in base_suites}):
        if not os.path.isdir(os.path.join(work, "build", preset)):
            subprocess.run(["cmake", "--preset", preset], capture_output=True, check=True)
        built = subprocess.run(["cmake", "--build", "--preset", preset, "-j", "4", "--target", f"pyco-script-{name}-tests"], capture_output=True, text=True)
        if built.returncode != 0:
            say(f"BASE {name} on {preset}: BUILD FAILED")
            continue
        shown = run_suite(name, every_growth_line=True, preset=preset)
        # A base that fails gives no floor: its rows' growth catches then rerun on a quiet machine.
        floors[(name, preset)] = floor_of(shown) if any(line == "lldb's verdict: passed" for line in shown) else None
        floor = floors[(name, preset)]
        say(f"BASE {name} on {preset} (its floor {'none' if floor is None else f'{floor:.1f}'}): {' | '.join(shown)}")
    for key in keys:
        if key not in rows:
            continue
        entry = rows[key]
        edits = [(entry["path"], entry["old"], entry["new"])] + [tuple(edit) for edit in entry.get("also", [])]
        originals, edited = {}, {}
        applied = True
        for path, old, new in edits:
            if path not in originals:
                originals[path] = open(path, encoding="utf-8").read()
                edited[path] = originals[path]
            if edited[path].count(old) != 1:
                applied = False
                break
            edited[path] = edited[path].replace(old, new)
        if not applied:
            say(f"ROW {key}: EDIT DID NOT APPLY")
            continue
        if entry["flagged"]:
            edited[entry["path"]] = FLAG + edited[entry["path"]]
        preset = entry["preset"]
        if not os.path.isdir(os.path.join(work, "build", preset)):
            subprocess.run(["cmake", "--preset", preset], capture_output=True, check=True)
        time.sleep(1)
        for path, text in edited.items():
            open(path, "w", encoding="utf-8").write(text)
        try:
            built = subprocess.run(["cmake", "--build", "--preset", preset, "-j", "4", "--target", f"pyco-script-{entry['suite']}-tests"], capture_output=True, text=True)
            if built.returncode != 0:
                say(f"ROW {key}: BUILD FAILED")
                continue
            load = os.getloadavg()[0]
            shown = run_suite(entry["suite"], every_growth_line=False, preset=preset)
            say(f"ROW {entry['name']} (pass 2's conditions, on {preset}, load {load:.2f}): {' | '.join(shown)}")
            say(f"VERDICT {key}: {verdict(shown, floors.get((entry['suite'], preset)))}")
        finally:
            time.sleep(1)
            for path, text in originals.items():
                open(path, "w", encoding="utf-8").write(text)


main()
