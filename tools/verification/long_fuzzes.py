#!/usr/bin/env python3
# tools/verification/long_fuzzes.py: the long fuzzes, results-only, sharing the machine within pyco-script's two heavy
# runs, each process that runs inputs one of them (CLAUDE.md, the machine section's last bullet, 2026-11-05: five long
# runs froze the Mac on 2026-10-14):
# - `standing`: the five standing fuzzes on sanitize, each 500,000 on fresh seeds (checker, IR, bytecode, generator,
#   API) (AQ77: ASan's stack depot and quarantine grow a process about 18 KB an input, so a generator's process is
#   kept to tens of thousands of inputs), and the generator's two properties of programs with generics, each a total of
#   its own (006/05-1: ended as the twin written out, and alike in any order of declarations);
# - `release`: R3's seven on release, each a fixed 2,000,000, and the two properties;
#   each target's processes sized to about ten minutes of its inputs by its measured rate, four at least
#   (`processes_for`, AQ335 for every target, 005/11: a hold ends a process part way and reruns it whole, and stage
#   09's four generator processes at scale 3 took 32 to 54 minutes each, two holds costing 19 minutes); at the whole
#   size the generator takes 42 processes on release and 37 on sanitize, release's IR fuzz 6, every other four;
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
# The limit (AQ284): each claim is made at the gate's long-limit when one is written (`gate.py long-limit N`), else at
# `limit:N`, and each run of a group's processes starts as many as that limit allows, at most `processes:N`; so a run is
# raised or lowered without a restart.
# The hold now (gate.py, AQ305): a process fuzz_run.py ended at the hold's end mark exits ENDED_AT_THE_HOLD with no
# verdict, and its run is started again whole, the same index and seed, once its claim is given again, that is once the
# hold is lifted; its log is the rerun's. A run is a function of its seed and its binary (003/10 R17), so the rerun runs
# the inputs the ended run had begun. `self-test` holds that with planted starts.
# `scale:N` divides every count by N, the same processes each running a share: after a stage's commit the long fuzzes
# run at about a third of their size, `scale:3`, and at full size at a milestone's end (CLAUDE.md, the user's amendment
# of 2026-11-04, evening).
# Usage: python3 -I tools/verification/long_fuzzes.py <scratch directory> [standing] [release] [long] [processes:N]
# [limit:N] [scale:N] [owed:<file>], or `self-test`, from a tree at carry.ROOT_LENGTH characters (AQ76; below).
# Logs go to <scratch directory>/long (start.log, one per process); the watchdog's list of logs in flight is
# <scratch directory>/runs_in_flight.txt.
import contextlib
import fcntl
import math, os, re, subprocess, sys, threading, time

# AQ335 (005/11): every target's processes are sized to about ten minutes of its inputs, so a hold, which ends a
# process part way and reruns it whole, loses at most that much; at least four, the total never smaller (each process
# takes the total divided up, rounded up) and the seed rules unchanged. Each rate is the slowest a process of the target
# ran at in stage 10's long runs (l094 on 3391357 and l100 on 64cfade, scale 3, two processes at once), its seconds over
# its inputs: release's generator 12.5 ms an input and its IR fuzz 1.7 ms, sanitize's 43.4 and 4.7. The API fuzz's again
# after R10's oracle (005/11 R17, r17/api, one process alone, its start included): release 500,000 in 14 s, sanitize
# 125,000 in 9 s.
PROCESS_SECONDS = 600
TOTALS = {"sanitize": 500000, "release": 2000000}
# A property's input is two or three whole programs, each compiled and run by every engine, so its total is the inputs of
# four processes of PROCESS_SECONDS by its rate, not the preset's.
PROPERTIES = {
    ("sanitize", "a_program_with_generics_ends_as_its_twin"): 130000, ("release", "a_program_with_generics_ends_as_its_twin"): 1610000,
    ("sanitize", "a_program_ends_alike_in_any_order"): 240000, ("release", "a_program_ends_alike_in_any_order"): 1290000,
}
RATES = {
    ("release", "generated_programs_run_alike"): 12.516e-3, ("release", "ir_survives_mutated_programs"): 1.722e-3,
    ("release", "checker_survives_mutated_examples"): 0.366e-3, ("release", "sources_fuzzed_by_coverage"): 0.324e-3,
    ("release", "bytecode_survives_mutated_programs"): 0.036e-3, ("release", "api_operations_fuzzed"): 0.028e-3,
    ("release", "blocks_fuzzed_by_coverage"): 0.018e-3,
    ("sanitize", "generated_programs_run_alike"): 43.395e-3, ("sanitize", "ir_survives_mutated_programs"): 4.680e-3,
    ("sanitize", "checker_survives_mutated_examples"): 1.008e-3, ("sanitize", "bytecode_survives_mutated_programs"): 0.120e-3,
    ("sanitize", "api_operations_fuzzed"): 0.072e-3,
    ("sanitize", "a_program_with_generics_ends_as_its_twin"): 17.453e-3, ("release", "a_program_with_generics_ends_as_its_twin"): 1.483e-3,
    ("sanitize", "a_program_ends_alike_in_any_order"): 9.960e-3, ("release", "a_program_ends_alike_in_any_order"): 1.855e-3,
}

# A target's inputs in all, at full size.
def total_of(preset, case):
    return PROPERTIES.get((preset, case), TOTALS[preset])

# A target's processes and each one's inputs for `total`: about PROCESS_SECONDS each by its rate, four at least.
def processes_for(preset, case, total):
    size = max(4, math.ceil(total * RATES[(preset, case)] / PROCESS_SECONDS))
    return size, math.ceil(total / size)

# A group's processes, the indices given, in runs of `size`.
def runs_of(indices, size):
    return [indices[first:first + size] for first in range(0, len(indices), size)]

# A run of processes, each `(k, seed)`, to its end, each again with its own seed while it ends at the hold (AQ305):
# `start(k, seed)` claims its slot and starts it, `finish(k, process)` waits and gives the slot back, giving its exit
# status; `together`, a lock held while a run's processes are started, so they claim their slots together. Returns how
# many runs were ended at the hold.
ENDED_AT_THE_HOLD = 3

def run_whole(pairs, start, finish, say, together=None):
    ended = 0
    while pairs:
        with together or contextlib.nullcontext():
            running = [(k, seed, start(k, seed)) for k, seed in pairs]
        pairs = []
        for k, seed, process in running:
            if finish(k, process) == ENDED_AT_THE_HOLD:
                ended += 1
                say(f"process {k} ended at the hold: rerun whole with seed {seed} once the hold is lifted")
                pairs.append((k, seed))
    return ended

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

# coverage_long_runs.sh's hold now (AQ305), on a planted tree: its script and the gate beside a binary that sleeps 6 s
# and ends clean (its corpus written, 0 failed). Its blocks target's four processes at limit 1; the hold now set while
# the first runs, lifted once its log says it ended. The first must end once and rerun with its seed, all four end
# clean, the run end, and nothing of the binary be left. About a minute; `self-test coverage-hold`.
def coverage_hold_self_test():
    import shutil, tempfile
    here = os.path.dirname(os.path.abspath(__file__))
    work = tempfile.mkdtemp(prefix="coverage_hold_self_test_")
    tools = os.path.join(work, "tools", "verification")
    os.makedirs(tools)
    for name in ("coverage_long_runs.sh", "gate.py", "installed_gate.py"):
        shutil.copy(os.path.join(here, name), tools)
    binary = os.path.join(work, "build", "fuzz", "bin", "pyco-script-spec-tests")
    os.makedirs(os.path.dirname(binary))
    open(binary + ".c", "w").write("#include <stdio.h>\n#include <string.h>\n#include <unistd.h>\n"
                                   "int main(int count, char **arguments) {\n    const char *corpus = 0; int merge = 0;\n"
                                   "    for (int k = 1; k < count; k++) {\n"
                                   "        if (strncmp(arguments[k], \"--fuzz-corpus=\", 14) == 0) corpus = arguments[k] + 14;\n"
                                   "        if (strncmp(arguments[k], \"--fuzz-merge=\", 13) == 0) merge = 1;\n    }\n"
                                   "    if (!merge) sleep(6);\n    if (corpus) { FILE *f = fopen(corpus, \"w\"); if (f) { fputs(\"x\", f); fclose(f); } }\n"
                                   "    printf(\"pyco-script-spec-tests: 1 cases, 1 checks, 0 failed\\n\");\n    return 0;\n}\n")
    failures = []
    if subprocess.run(["cc", "-o", binary, binary + ".c"], capture_output=True).returncode != 0:
        failures.append("the planted binary did not build")
    else:
        environment = dict(os.environ, PYCO_SCRIPT_GATE=os.path.join(work, "gate"), PYCO_SCRIPT_GATE_ROOTS=work, PYCO_SCRIPT_GATE_TOTAL="2", LONG_RUN_LIMIT="1", TARGETS="blocks")
        logs = os.path.join(work, "logs")
        # The planted gate's first reading two minutes old, so its first claim does not wait the minute a fresh gate's
        # swap reading takes.
        os.makedirs(os.path.join(work, "gate"))
        open(os.path.join(work, "gate", "readings.txt"), "w").write(f"{time.time() - 120:.0f} 1 999999.00\n")
        gate_command = [sys.executable, "-I", os.path.join(tools, "gate.py")]
        run = subprocess.Popen(["bash", os.path.join(tools, "coverage_long_runs.sh"), logs, "10", "10", os.path.join(work, "flight.txt")], env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        step = os.path.join(logs, "step2.log")
        def logged(text, seconds):
            deadline = time.time() + seconds
            while time.time() < deadline:
                if os.path.exists(step) and text in open(step).read():
                    return True
                time.sleep(0.5)
            return False
        if not logged("blocks_1: seed", 30):
            failures.append("the first process did not start")
        time.sleep(2)
        subprocess.run(gate_command + ["hold", "now"], env=environment, check=True)
        if not logged("ended at the hold", 30):
            failures.append("the first process was not ended at the hold within 30 s")
        subprocess.run(gate_command + ["unhold"], env=environment, check=True)
        try:
            run.wait(timeout=180)
        except subprocess.TimeoutExpired:
            failures.append("the run did not end within 180 s")
            os.killpg(run.pid, 9)
        text = open(step).read() if os.path.exists(step) else ""
        seeds = re.findall(r"blocks_1: seed (\d+)", text)
        ended_lines = re.findall(r"blocks_1: ended at the hold .* seed (\d+)", text)
        if len(ended_lines) != 1 or not seeds or ended_lines[0] != seeds[0]:
            failures.append(f"blocks_1 must end at the hold once, naming its seed: {ended_lines} against {seeds}")
        if len(re.findall(r"blocks_[1-4]: ended;", text)) != 4:
            failures.append("all four processes must end clean, with one verdict each")
        # The watchdog's limit by process (005/11 R13): each process's alarm and its own mapped file, a line as it starts
        # (blocks_1 twice: its start and its rerun after the hold).
        limits = open(os.path.join(logs, "limits.txt")).read().split("\n") if os.path.exists(os.path.join(logs, "limits.txt")) else []
        if sorted(set(line for line in limits if line)) != sorted(f"10800 {logs}/blocks_{k}.mapped" for k in range(1, 5)):
            failures.append(f"each process's limits line must be its alarm and its own mapped file: {limits}")
        if failures:
            print("long_fuzzes self-test coverage-hold: its log:\n" + text)
        if "RUN ENDED" not in text:
            failures.append("the run must end")
        if subprocess.run(["pgrep", "-f", binary], capture_output=True).returncode == 0:
            failures.append("a process of the planted binary was left")
            subprocess.run(["pkill", "-9", "-f", binary])
    shutil.rmtree(work, ignore_errors=True)
    for failure in failures:
        print(f"long_fuzzes self-test coverage-hold: FAILED: {failure}")
    print("long_fuzzes self-test coverage-hold: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

if __name__ == "__main__" and sys.argv[1:] == ["self-test", "coverage-hold"]:
    sys.exit(coverage_hold_self_test())

if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    failures = []
    if [len(run) for run in runs_of(list(range(16)), 2)] != [2] * 8 or [len(run) for run in runs_of(list(range(4)), 1)] != [1] * 4 or sum(runs_of(list(range(5)), 2), []) != list(range(5)) or runs_of([1, 2, 3, 15], 1) != [[1], [2], [3], [15]]:
        failures.append("a group's runs split it wrong")
    for (preset, case), rate in RATES.items():
        size, count = processes_for(preset, case, total_of(preset, case))
        if size < 4 or size * count < total_of(preset, case) or (size > 4 and count * rate > PROCESS_SECONDS * 1.05):
            failures.append(f"{preset} {case}: {size} processes of {count} inputs, each past ten minutes or the total short")
    if processes_for("sanitize", "generated_programs_run_alike", 500000)[0] < 30 or processes_for("release", "api_operations_fuzzed", 2000000)[0] != 4:
        failures.append("a slow target must take more processes and a fast one four (AQ335)")
    groups = {("sanitize", "checker_survives_mutated_examples"): 4, ("sanitize", "generated_programs_run_alike"): 16}
    if owed_of("sanitize checker_survives_mutated_examples 3\n# a comment\nsanitize generated_programs_run_alike 15\nsanitize checker_survives_mutated_examples 2\n", groups) != {("sanitize", "checker_survives_mutated_examples"): [2, 3], ("sanitize", "generated_programs_run_alike"): [15]}:
        failures.append("the owed list read wrong")
    for bad in ("sanitize checker_survives_mutated_examples 4", "release checker_survives_mutated_examples 1", "sanitize checker_survives_mutated_examples", "sanitize nothing 0"):
        try:
            owed_of(bad, groups)
            failures.append(f"the owed line {bad!r} must be refused")
        except SystemExit:
            pass
    # The hold now: process 1 of a run of two ends at the hold once, then passes on the same seed; process 0 passes.
    started, said, exits = [], [], {(0, 11): [0], (1, 12): [ENDED_AT_THE_HOLD, 0]}
    def start(k, seed):
        started.append((k, seed))
        return (k, seed)
    def finish(k, process):
        return exits[process].pop(0)
    if run_whole([(0, 11), (1, 12)], start, finish, said.append) != 1 or started != [(0, 11), (1, 12), (1, 12)] or len(said) != 1 or "seed 12" not in said[0]:
        failures.append(f"a process ended at the hold must rerun once, alone, with its seed: started {started}, said {said}")
    for failure in failures:
        print(f"long_fuzzes self-test: FAILED: {failure}")
    print("long_fuzzes self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    sys.exit(1 if failures else 0)

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, HERE)
import carry  # noqa: E402
import installed_gate  # noqa: E402
gate = installed_gate.load()  # the installed gate (AQ338), else this tree's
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
STANDING = [("spec", "checker_survives_mutated_examples"), ("spec", "ir_survives_mutated_programs"), ("spec", "bytecode_survives_mutated_programs"), ("generator", "generated_programs_run_alike"), ("api", "api_operations_fuzzed"),
            ("generator", "a_program_with_generics_ends_as_its_twin"), ("generator", "a_program_ends_alike_in_any_order")]
RELEASE = STANDING + [("spec", "sources_fuzzed_by_coverage"), ("spec", "blocks_fuzzed_by_coverage")]
LIMIT = next((int(argument[6:]) for argument in sys.argv[2:] if argument.startswith("limit:")), 1)
PROCESSES = next((int(argument[10:]) for argument in sys.argv[2:] if argument.startswith("processes:")), LIMIT)
if LIMIT < 1 or LIMIT > 2 or PROCESSES < 1 or PROCESSES > LIMIT:
    raise SystemExit(f"long_fuzzes.py: processes:{PROCESSES} can't start within limit:{LIMIT}, nor limit:{LIMIT} within pyco-script's two")
OWED_PATH = next((argument[5:] for argument in sys.argv[2:] if argument.startswith("owed:")), None)
SCALE = next((int(argument[6:]) for argument in sys.argv[2:] if argument.startswith("scale:")), 1)
GROUP_SIZES = {(preset, case): processes_for(preset, case, total_of(preset, case) // SCALE)[0] for preset, cases in (("sanitize", STANDING), ("release", RELEASE)) for _, case in cases}
OWED = owed_of(open(OWED_PATH).read(), GROUP_SIZES) if OWED_PATH else None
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
chapter_lock = threading.Lock()
# The standing seed's (005/11 R7): the bytecode fuzz's long runs take its one-file programs as a chapter of their corpus.
STANDING_SEED = 20261027

def write_chapter(preset, directory):
    # The chapter, written once a preset by its own build's generator (`--chapter=`), under the claim of the bytecode
    # fuzz's first process, before any of them reads it.
    path = os.path.join(directory, "standing.md")
    with chapter_lock:
        if os.path.exists(path):
            return
        os.makedirs(directory, exist_ok=True)
        binary = os.path.join(TREE, "build", preset, "bin", "pyco-script-generator-tests")
        output = os.path.join(directory, "written.out")
        with open(output, "w") as out:
            subprocess.run(["perl", "-e", "alarm 300; exec @ARGV", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", binary, f"--seed={STANDING_SEED}", f"--chapter={path}"],
                           stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
        subprocess.run(["pkill", "-9", "-f", f"^{binary} --seed={STANDING_SEED} --chapter="], capture_output=True)
        written = next((line.strip() for line in open(output, encoding="utf-8", errors="replace") if "a chapter of seed" in line), "NOT WRITTEN")
        say(f"{preset}: the standing seed's chapter for the bytecode fuzz's corpus (005/11 R7): {written}")

def group(preset, suite, case, count, limit, size=4):
    # The group's `size` processes, or those owed, PROCESSES at a time, each through the gate.
    indices = OWED.get((preset, case), []) if OWED is not None else list(range(size))
    if not indices:
        return
    paths = {k: os.path.join(LOGS, f"{preset}_{case}_{k}.log") for k in indices}
    passed = 0
    claims = {}
    chapters = os.path.join(LOGS, f"chapter_{preset}")
    extra = [f"--corpus={chapters}"] if case == "bytecode_survives_mutated_programs" else []
    if case == "generated_programs_run_alike":
        # 005/11 R11: a failing process writes its reduced failure here as a corpus entry, for tests/corpus/generator
        # once its fix is in.
        failures = os.path.join(LOGS, f"corpus_{preset}")
        os.makedirs(failures, exist_ok=True)
        extra = [f"--corpus-out={failures}"]
    def start(k, seed):
        claims[k] = processes.claim_unpaused(S, say, lambda: gate.acquire(f"long fuzz {preset} {case} {k}", "long-fuzz", gate.long_limit(LIMIT), os.getpid(), say), gate.release)
        if extra:
            write_chapter(preset, chapters)
        flight(add=[paths[k]])
        say(f"{preset} {case}: process {k} of {size}, {count} inputs, seed {seed}, begins; {memory()}")
        return subprocess.Popen([sys.executable, "-I", RUNNER, preset, suite, case, str(count), str(limit), paths[k], f"--seed={seed}"] + extra, stdin=subprocess.DEVNULL)
    def finish(k, process):
        status = process.wait()
        gate.release(claims.pop(k))
        flight(remove=[paths[k]])
        # Its verdict said at once, in words a check's grep finds (AQ420: a FAILED stood 35 minutes unread until its
        # group's summary): passed, FAILED, or none, a process a hold ended, which runs again whole.
        text = open(paths[k], encoding="utf-8", errors="replace").read() if os.path.exists(paths[k]) else ""
        verdict = "passed" if "lldb's verdict: passed" in text else "FAILED" if "lldb's verdict" in text else "no verdict"
        say(f"{preset} {case} {k}: process ended, {verdict} by lldb's verdict; its output {paths[k]}")
        return status
    def said(line):
        say(f"{preset} {case}: {line}")
    remaining = list(indices)
    while remaining:
        # As many at once as the limit now allows (AQ284), so a run lowered to 1 never waits on its own claim.
        width = max(1, min(PROCESSES, gate.long_limit(LIMIT)))
        run, remaining = remaining[:width], remaining[width:]
        run_whole([(k, int.from_bytes(os.urandom(4), "little")) for k in run], start, finish, said, together=order)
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
    for preset, cases, name, limit in (("sanitize", STANDING, "standing", 3600), ("release", RELEASE, "release", 7200)):
        if name in which:
            for suite, case in cases:
                size, count = processes_for(preset, case, total_of(preset, case) // SCALE)
                threads.append(threading.Thread(target=group, args=(preset, suite, case, count, limit, size)))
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
