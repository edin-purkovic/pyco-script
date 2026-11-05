#!/usr/bin/env python3
# tools/verification/long_fuzzes.py: the long fuzzes, results-only, sharing the machine within pyco-script's two heavy
# runs, each process that runs inputs one of them (CLAUDE.md, the machine section's last bullet, 2026-11-05: five long
# runs froze the Mac on 2026-10-14):
# - `standing`: the five standing fuzzes on sanitize, each 500,000 on fresh seeds (checker, IR, bytecode, generator,
#   API): four processes of 125,000, the generator sixteen of 31,250, four at a time (AQ77: ASan's stack depot and
#   quarantine grow its processes about 18 KB an input, so 31,250 keeps each near 1.1 GB, with full stacks);
# - `release`: R3's seven on release, each a fixed 2,000,000 as four processes of 500,000;
# - `long`: then the coverage targets' long runs (coverage_long_runs.sh: blocks 4 x 54,000,000, then sources
#   4 x 3,150,000, one target at a time, at the bounds compiled in, tests/spec/cases.h).
# A group's processes start `processes:N` at a time (2 by default, 1 while a build, a suite or a gate of ours holds the
# other slot), each N only while the machine's Pyco Script test processes (both sessions' and any other Pyco Script
# run's) leave room for them within `limit:N` (2, our two slots); the long runs take the same N
# (coverage_long_runs.sh's LONG_RUN_PROCESSES), their inputs the same in all; groups run in the order above.
# Each four, and the long runs, start only at memory pressure level 1 with swap not grown across two readings a minute
# apart (CLAUDE.md, the second amendment of 2026-11-03), each wait said. A group of more than four takes the gate again
# for each four, so another group's four may start between them (e1a56b7's run: the sanitize API's and the release
# groups after the sanitize generator's first four); every four still runs, and the order changes no result.
# Swap and free pages logged at the start and the end of the whole run and of each group; a hang or a limit hit while
# sharing is rerun alone before it is called a finding. Every process is run by fuzz_run.py (lldb, its own session, a
# time limit, survivors killed by their whole command line, its own log); the long runs by coverage_long_runs.sh. The
# builds are the repository's own: build/sanitize, build/release and build/fuzz, as the presets left them.
# `processes:N` above `limit:N` is refused, since such a group could never start. `self-test` checks the gate's room
# and the groups' split, and exits 0 when they hold.
# `scale:N` divides every count by N, the same processes each running a share: after a stage's commit the long fuzzes
# run at about a third of their size, `scale:3`, and at full size at a milestone's end (CLAUDE.md, the user's amendment
# of 2026-11-04, evening).
# Usage: python3 -I tools/verification/long_fuzzes.py <scratch directory> [standing] [release] [long] [processes:N]
# [limit:N] [scale:N], or `self-test`, from a tree at carry.ROOT_LENGTH characters (AQ76; below).
# Logs go to <scratch directory>/long (start.log, one per process); the watchdog's list of logs in flight is
# <scratch directory>/runs_in_flight.txt.
import os, re, subprocess, sys, threading, time

# Whether `room` more processes fit beside `running` within `limit`, and a group of `count` processes in runs of `size`.
def fits(running_count, room, limit):
    return running_count + room <= limit

def runs_of(count, size):
    return [list(range(first, min(first + size, count))) for first in range(0, count, size)]

if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    failures = []
    for running_count, room, limit, expected in ((0, 1, 2, True), (1, 1, 2, True), (2, 1, 2, False), (0, 2, 2, True), (1, 2, 2, False), (0, 4, 2, False)):
        if fits(running_count, room, limit) != expected:
            failures.append(f"{room} beside {running_count} within {limit} should {'fit' if expected else 'not fit'}")
    if [len(run) for run in runs_of(16, 2)] != [2] * 8 or [len(run) for run in runs_of(4, 1)] != [1] * 4 or sum(runs_of(5, 2), []) != list(range(5)):
        failures.append("a group's runs split it wrong")
    for failure in failures:
        print(f"long_fuzzes self-test: FAILED: {failure}")
    print("long_fuzzes self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    sys.exit(1 if failures else 0)

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, HERE)
import carry  # noqa: E402

# The builds' tree at carry.ROOT_LENGTH characters (AQ76): a long fuzz's result carries by its binaries' objects, and a
# sanitize object compares alike across runs only when its tree's root has one length. A frozen copy is made at
# `python3 -I tools/verification/carry.py root <directory> <name>`.
TREE = os.path.realpath(os.path.join(HERE, "..", ".."))
if len(TREE) != carry.ROOT_LENGTH:
    raise SystemExit(f"long_fuzzes.py: the builds' tree {TREE} is {len(TREE)} characters, and must be {carry.ROOT_LENGTH} (AQ76): run it from a copy made at `carry.py root <directory> <name>`")
S = os.path.abspath(sys.argv[1])
RUNNER = os.path.join(HERE, "fuzz_run.py")
LONG_RUNS = os.path.join(HERE, "coverage_long_runs.sh")
LOGS = os.path.join(S, "long")
os.makedirs(LOGS, exist_ok=True)
STANDING = [("spec", "checker_survives_mutated_examples"), ("spec", "ir_survives_mutated_programs"), ("spec", "bytecode_survives_mutated_programs"), ("generator", "generated_programs_run_alike"), ("api", "api_operations_fuzzed")]
RELEASE = STANDING + [("spec", "sources_fuzzed_by_coverage"), ("spec", "blocks_fuzzed_by_coverage")]
LIMIT = next((int(argument[6:]) for argument in sys.argv[2:] if argument.startswith("limit:")), 2)
PROCESSES = next((int(argument[10:]) for argument in sys.argv[2:] if argument.startswith("processes:")), 2)
if PROCESSES < 1 or PROCESSES > LIMIT:
    raise SystemExit(f"long_fuzzes.py: processes:{PROCESSES} can't start within limit:{LIMIT}")
SCALE = next((int(argument[6:]) for argument in sys.argv[2:] if argument.startswith("scale:")), 1)
start = open(os.path.join(LOGS, "start.log"), "a")
lock = threading.Lock()

def say(line):
    with lock:
        start.write(time.strftime("%Y-%m-%d %H:%M:%S ") + line + "\n")
        start.flush()

# Our crash reports alone, by our binaries' exact names (the auditor's rule at 10-3-3b): another project's pyco-* binaries
# write reports here too.
OURS = re.compile(r"^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-")

def reports():
    return sum(1 for name in os.listdir(os.path.expanduser("~/Library/Logs/DiagnosticReports")) if OURS.match(name))

def memory():
    swap = " ".join(subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout.split())
    free = next((line for line in subprocess.run(["vm_stat"], capture_output=True, text=True).stdout.split("\n") if "Pages free" in line), "").strip()
    return f"swap {swap}; {' '.join(free.split())}"

def running():
    names = subprocess.run(["ps", "-axo", "comm="], capture_output=True, text=True).stdout.split("\n")
    return sum(1 for name in names if re.search(r"/pyco-script-[a-z-]+-tests$", name.strip()))

def flight(add=(), remove=()):
    with lock:
        path = os.path.join(S, "runs_in_flight.txt")
        kept = [line for line in open(path).read().split() if line not in remove] if os.path.exists(path) else []
        open(path, "w").write("\n".join(kept + [line for line in add if line not in kept]) + "\n")

gate = threading.Lock()

def _pressure():
    level = subprocess.run(["sysctl", "-n", "kern.memorystatus_vm_pressure_level"], capture_output=True, text=True).stdout.strip()
    used = re.search(r"used = ([0-9.]+)M", subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout)
    return level, float(used.group(1)) if used else 0.0

def wait_for(room, what):
    while not fits(running(), room, LIMIT):
        time.sleep(10)
    _, before = _pressure()
    waited = 0
    while True:
        time.sleep(60)
        level, now = _pressure()
        if level == "1" and now <= before:
            return
        if waited % 5 == 0:
            say(f"{what} waits: pressure level {level}, swap {before:.0f} then {now:.0f} MB")
        waited += 1
        before = now

def group(preset, suite, case, count, limit, processes=4):
    # The group's processes PROCESSES at a time, each run of them behind the gate.
    paths = [os.path.join(LOGS, f"{preset}_{case}_{k}.log") for k in range(processes)]
    passed = 0
    for run in runs_of(processes, PROCESSES):
        first = run[0]
        four = [paths[k] for k in run]
        with gate:
            wait_for(len(four), f"{preset} {case}")
            flight(add=four)
            say(f"{preset} {case}: processes {first} to {first + len(four) - 1} of {processes}, each of {count}, begin; {running()} Pyco Script processes running before; {memory()}")
            running_now = []
            for path in four:
                seed = int.from_bytes(os.urandom(4), "little")
                running_now.append(subprocess.Popen([sys.executable, "-I", RUNNER, preset, suite, case, str(count), str(limit), path, f"--seed={seed}"], stdin=subprocess.DEVNULL))
            time.sleep(20)  # until their binaries show, so the next gate counts them
        for process in running_now:
            process.wait()
        flight(remove=four)
    for k, path in enumerate(paths):
        text = open(path, encoding="utf-8", errors="replace").read()
        # Its end, not its start: the summary and the peak memory (AQ91), any failure, a stop, a hang or a limit, lldb's
        # verdict (AQ118) and the runner's last line.
        lines = [line for line in text.split("\n") if re.search(r"cases, [0-9]+ checks|: peak memory |^\S+ \S+ FAIL|stop reason|TIMED|passed its|ended after|killed|lldb's verdict|RUN ENDED", line)]
        say(f"{preset} {case} {k}: " + " | ".join(re.sub(r"^\S+ \S+ ", "", line)[:300] for line in lines[-7:]))
        passed += 1 if "lldb's verdict: passed" in text else 0
    say(f"{preset} {case}: ended, {passed} of {processes} passed by lldb's verdict; {memory()}")

def main():
    which = [argument for argument in sys.argv[2:] if not argument.startswith(("limit:", "scale:", "processes:"))] or ["standing", "release", "long"]
    say(f"RUN BEGINS: the long fuzzes ({', '.join(which)}), {PROCESSES} at a time within {LIMIT} heavy runs of ours" + (f", each count divided by {SCALE}" if SCALE > 1 else "") + f"; this log; crash reports before: {reports()}; {memory()}")
    threads = []
    if "standing" in which:
        threads += [threading.Thread(target=group, args=("sanitize", suite, case) + ((31250 // SCALE, 3600, 16) if case == "generated_programs_run_alike" else (125000 // SCALE, 3600))) for suite, case in STANDING]
    if "release" in which:
        threads += [threading.Thread(target=group, args=("release", suite, case, 500000 // SCALE, 7200)) for suite, case in RELEASE]
    for thread in threads:
        thread.start()
        time.sleep(1)
    for thread in threads:
        thread.join()
    if "long" in which:
        with gate:
            wait_for(PROCESSES, "the coverage long runs")
            say(f"the coverage long runs begin (coverage_long_runs.sh, its own log long/step2.log); {running()} Pyco Script processes running before; {memory()}")
            flight(add=[os.path.join(LOGS, "step2.log")])
        subprocess.run(["bash", LONG_RUNS, LOGS, str(54000000 // SCALE), str(3150000 // SCALE), os.path.join(S, "runs_in_flight.txt")], stdin=subprocess.DEVNULL, env=dict(os.environ, LONG_RUN_PROCESSES=str(PROCESSES)))
        for line in open(os.path.join(LOGS, "step2.log"), encoding="utf-8"):
            if re.search(r": (ended|KILLED|FINDING)|^\S+ \S+ (blocks|sources): |swap grew|survivors", line):
                say("long runs: " + re.sub(r"^\S+ \S+ ", "", line.rstrip())[:500])
        flight(remove=[os.path.join(LOGS, "step2.log")])
    say(f"crash reports after: {reports()}; {memory()}")
    say("RUN ENDED")

main()
