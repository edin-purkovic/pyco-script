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
# Every process takes its slot through pyco-script's one gate (gate.py, AQ159), group `long-fuzz` at `limit:N`, before
# it starts, and gives it back at its end: the gate counts every heavy run of ours, the drivers' and development work's,
# builds included, and reads the room, the pressure and the swap in the one locked section that writes the claim
# (2026-11-10: this driver read its room, slept a minute for the swap, then launched, and beside 06-1's builds and
# suites, which it never counted, made three). `limit:1` (the default) beside development work, so the fuzz takes one
# slot and leaves the other; `limit:2` only when nothing else of ours is held, refused otherwise. A group's processes
# start `processes:N` at a time within it; the long runs' four processes a target run `limit:N` at a time
# (coverage_long_runs.sh's LONG_RUN_LIMIT, each process through the gate too), their inputs the same in all; groups run in the order above, and when their
# claims interleave, the order changes no result.
# `owed:<file>` runs only the processes the file names, one `<preset> <case> <k>` a line (`release
# checker_survives_mutated_examples 2`), each on a fresh seed with the count its group gives every process, and the
# coverage long runs only when `long` is given too: a group stopped part way resumes with what it owes, and its passed
# processes stand (005-05-2e's long fuzzes, paused at the user's word with 17 of 54 run).
# The pause: while `<gate>/pause` (gate.py pause) or `<scratch directory>/pause` is there, no process starts; each one
# running ends first (AQ109's kind, never SIGSTOP).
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
# [limit:N] [scale:N] [owed:<file>], or `self-test`, from a tree at carry.ROOT_LENGTH characters (AQ76; below).
# Logs go to <scratch directory>/long (start.log, one per process); the watchdog's list of logs in flight is
# <scratch directory>/runs_in_flight.txt.
import fcntl
import os, re, subprocess, sys, threading, time

# A group's processes, the indices given, in runs of `size`.
def runs_of(indices, size):
    return [indices[first:first + size] for first in range(0, len(indices), size)]

# The owed list's text as {(preset, case): [k, ...]}, or a SystemExit naming its first line that is not one.
def owed_of(text, processes_of):
    owed = {}
    for number, line in enumerate(text.split("\n"), 1):
        parts = line.split("#")[0].split()
        if not parts:
            continue
        if len(parts) != 3 or not parts[2].isdigit() or (parts[0], parts[1]) not in processes_of or int(parts[2]) >= processes_of[(parts[0], parts[1])]:
            raise SystemExit(f"long_fuzzes.py: the owed list's line {number} is no process of a group: {line.strip()}")
        owed.setdefault((parts[0], parts[1]), [])
        if int(parts[2]) not in owed[(parts[0], parts[1])]:
            owed[(parts[0], parts[1])].append(int(parts[2]))
    return {key: sorted(value) for key, value in owed.items()}

if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    failures = []
    if [len(run) for run in runs_of(list(range(16)), 2)] != [2] * 8 or [len(run) for run in runs_of(list(range(4)), 1)] != [1] * 4 or sum(runs_of(list(range(5)), 2), []) != list(range(5)) or runs_of([1, 2, 3, 15], 1) != [[1], [2], [3], [15]]:
        failures.append("a group's runs split it wrong")
    groups = {("sanitize", "checker_survives_mutated_examples"): 4, ("sanitize", "generated_programs_run_alike"): 16}
    if owed_of("sanitize checker_survives_mutated_examples 3\n# a comment\nsanitize generated_programs_run_alike 15\nsanitize checker_survives_mutated_examples 2\n", groups) != {("sanitize", "checker_survives_mutated_examples"): [2, 3], ("sanitize", "generated_programs_run_alike"): [15]}:
        failures.append("the owed list read wrong")
    for bad in ("sanitize checker_survives_mutated_examples 4", "release checker_survives_mutated_examples 1", "sanitize checker_survives_mutated_examples", "sanitize nothing 0"):
        try:
            owed_of(bad, groups)
            failures.append(f"the owed line {bad!r} must be refused")
        except SystemExit:
            pass
    for failure in failures:
        print(f"long_fuzzes self-test: FAILED: {failure}")
    print("long_fuzzes self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    sys.exit(1 if failures else 0)

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, HERE)
import carry  # noqa: E402
import gate  # noqa: E402
import processes  # noqa: E402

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
LIMIT = next((int(argument[6:]) for argument in sys.argv[2:] if argument.startswith("limit:")), 1)
PROCESSES = next((int(argument[10:]) for argument in sys.argv[2:] if argument.startswith("processes:")), LIMIT)
if LIMIT < 1 or LIMIT > 2 or PROCESSES < 1 or PROCESSES > LIMIT:
    raise SystemExit(f"long_fuzzes.py: processes:{PROCESSES} can't start within limit:{LIMIT}, nor limit:{LIMIT} within pyco-script's two")
OWED_PATH = next((argument[5:] for argument in sys.argv[2:] if argument.startswith("owed:")), None)
GROUP_SIZES = {("sanitize", case): 16 if case == "generated_programs_run_alike" else 4 for _, case in STANDING}
GROUP_SIZES.update({("release", case): 4 for _, case in RELEASE})
OWED = owed_of(open(OWED_PATH).read(), GROUP_SIZES) if OWED_PATH else None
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

def in_use():
    number, said = gate.used()
    return f"{number} of pyco-script's heavy runs in use ({'; '.join(said) or 'nothing'})"

def flight(add=(), remove=()):
    # Under the threads' lock and a lock on the file, which coverage_long_runs.sh's changes take too (AQ161 ruling 4).
    with lock, open(os.path.join(S, "runs_in_flight.txt"), "a+") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        f.seek(0)
        kept = [line for line in f.read().split() if line not in remove]
        f.seek(0)
        f.truncate()
        f.write("".join(line + "\n" for line in kept + [line for line in add if line not in kept]))

# The threads take the gate one at a time, so a run of a group's processes claims its slots together.
order = threading.Lock()

def group(preset, suite, case, count, limit, size=4):
    # The group's `size` processes, or those owed, PROCESSES at a time, each through the gate.
    indices = OWED.get((preset, case), []) if OWED is not None else list(range(size))
    if not indices:
        return
    paths = {k: os.path.join(LOGS, f"{preset}_{case}_{k}.log") for k in indices}
    passed = 0
    for run in runs_of(indices, PROCESSES):
        claims = []
        running_now = []
        with order:
            for k in run:
                processes.wait_while_paused(S, say)
                claims.append(gate.acquire(f"long fuzz {preset} {case} {k}", "long-fuzz", LIMIT, os.getpid(), say))
                flight(add=[paths[k]])
                seed = int.from_bytes(os.urandom(4), "little")
                say(f"{preset} {case}: process {k} of {size}, {count} inputs, seed {seed}, begins; {memory()}")
                running_now.append(subprocess.Popen([sys.executable, "-I", RUNNER, preset, suite, case, str(count), str(limit), paths[k], f"--seed={seed}"], stdin=subprocess.DEVNULL))
        for process in running_now:
            process.wait()
        for claim in claims:
            gate.release(claim)
        flight(remove=[paths[k] for k in run])
    for k, path in sorted(paths.items()):
        text = open(path, encoding="utf-8", errors="replace").read()
        # Its end, not its start: the summary and the peak memory (AQ91), any failure, a stop, a hang or a limit, lldb's
        # verdict (AQ118) and the runner's last line.
        lines = [line for line in text.split("\n") if re.search(r"cases, [0-9]+ checks|: peak memory |^\S+ \S+ FAIL|stop reason|TIMED|passed its|ended after|killed|lldb's verdict|RUN ENDED", line)]
        say(f"{preset} {case} {k}: " + " | ".join(re.sub(r"^\S+ \S+ ", "", line)[:300] for line in lines[-7:]))
        passed += 1 if "lldb's verdict: passed" in text else 0
    say(f"{preset} {case}: ended, {passed} of {len(indices)} passed by lldb's verdict ({'the owed ' + ', '.join(str(k) for k in indices) if OWED is not None else 'all'} of {size}); {memory()}")

def main():
    which = [argument for argument in sys.argv[2:] if not argument.startswith(("limit:", "scale:", "processes:"))] or ["standing", "release", "long"]
    held = gate.used()[0]
    if LIMIT > 1 and held > 0:
        raise SystemExit(f"long_fuzzes.py: limit:{LIMIT} only when nothing else of ours is held, and {in_use()}")
    which = [part for part in which if not part.startswith("owed:")]
    say(f"RUN BEGINS: the long fuzzes ({', '.join(which)}" + (f", the {sum(len(k) for k in OWED.values())} processes owed in {OWED_PATH}" if OWED is not None else "") + f"), {PROCESSES} at a time within limit:{LIMIT}, " + ("beside development work" if LIMIT == 1 else "nothing else of ours held") + (f", each count divided by {SCALE}" if SCALE > 1 else "") + f"; this log; {in_use()}; crash reports before: {reports()}; {memory()}")
    threads = []
    if OWED is not None:
        which_groups = [preset for preset in ("sanitize", "release") if any(key[0] == preset for key in OWED)]
        which = [part for part in which if part == "long"] + [{"sanitize": "standing", "release": "release"}[preset] for preset in which_groups]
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
        processes.wait_while_paused(S, say)
        say(f"the coverage long runs begin (coverage_long_runs.sh, its own log long/step2.log, each process through the gate); {in_use()}; {memory()}")
        flight(add=[os.path.join(LOGS, "step2.log")])
        subprocess.run(["bash", LONG_RUNS, LOGS, str(54000000 // SCALE), str(3150000 // SCALE), os.path.join(S, "runs_in_flight.txt")], stdin=subprocess.DEVNULL, env=dict(os.environ, LONG_RUN_LIMIT=str(LIMIT)))
        for line in open(os.path.join(LOGS, "step2.log"), encoding="utf-8"):
            if re.search(r": (ended|KILLED|FINDING)|^\S+ \S+ (blocks|sources): |swap grew|survivors", line):
                say("long runs: " + re.sub(r"^\S+ \S+ ", "", line.rstrip())[:500])
        flight(remove=[os.path.join(LOGS, "step2.log")])
    say(f"crash reports after: {reports()}; {memory()}")
    say("RUN ENDED")

main()
