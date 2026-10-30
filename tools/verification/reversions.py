#!/usr/bin/env python3
# tools/verification/reversions.py: the reversion table (CLAUDE.md, "Test time goes only where it can tell something"
# and its amendments). Every row of rows/ (rows_005_01_1.py and the chain it reads) takes one rule out of the tree's
# code, builds in a scratch tree, and runs what must catch it; a row is caught or it is a finding.
#
# Usage, from anywhere: python3 -I tools/verification/reversions.py <source tree> <scratch directory> [option...]
# - the source tree is the repository, copied by content into the scratch directory's trees, which hold every build;
#   the log, reversions.log, and the case times, times.jsonl, go to the scratch directory too;
# - `rows:<keys>` runs the named rows alone (each by its own edit); `trial` runs pass 1 alone; `select:<file>` chooses
#   the passes' rows by the carrying rules (below); `nofuzz` and `nogenerator` carry the two columns; `noquiet` and
#   `suites:` as said below; `choose` and `dump` print the selection or the named rows' entries and run nothing.
# - **A selection** (`select:<file>`, a JSON object; the workers are given it too): `whole_suites`, the suites whose
#   binaries changed beyond the test framework, whose rows all run; every row whose edit is in tests/test/; `new_rows`,
#   the stage's own; and one row of each other suite, drawn with the table's seed from the debug rows each row's last
#   run caught, read from `last_tables`, the logs of the tables before, each later one's result standing for the rows
#   it ran (CLAUDE.md, the amendment of 2026-10-27). `carry_columns` true carries both columns. `build_rows` names the
#   build rows (and the sanitize rows NM7s and C6s) that run; the others carry. Every other row carries.
#   003-10-3-3b's: {"whole_suites": ["runner"], "new_rows": ["NA1", "WD2"], "last_tables": [<table1032's log>,
#   <table1033's log>], "carry_columns": true, "build_rows": []}.
# - Without a selection or `rows:`, every row runs, both columns, every build row: the full table.
# What follows is 10-1's account of the harness, which stands.
# 003-10-1's reversion table (plans/003 10): every carried row rerun, since 10-1's `--input=K` changed the test runner
# every suite's binary is built on, 10-1's own, in two passes (CLAUDE.md, "Test time goes only where it can tell
# something"), the verifier's rows again in 08 R23's fuzz column, and the IR's passes', codegen's and the VM's rows in
# the generator's column (10 R11), each column under the runner's default per-case limit:
# - pass 1 runs each row's suite without its long-input cases (`--without-growth`), on 3 workers, each in a scratch tree
#   and debug build of its own at -j 4, each checking its own base first;
# - pass 2 runs every case, one row at a time with nothing else running: each cost row, and each row pass 1 did not
#   catch. A row is caught when either pass catches it;
# - the fuzz column runs each verifier row's edit (VR, VP and DV) under the bytecode fuzz, 50,000 iterations on
#   `sanitize`, between the passes, on 3 workers, each in a scratch tree and sanitize build of its own at -j 4, each
#   running its own base first. A row's fuzz result is the fuzz's alone, beside its passes'.
# Every suite runs with --case-times, under the runner's default limit (CASE_SECONDS), and each run's case times go to
# times.jsonl, so each pass's longest case under its own conditions is measured (plans/003 09's per-case limit). A row
# with `ctest` is caught by ctest's entries of that pattern, run after its suite's build: the failure-path entries, which
# run a binary under lldb or watch its exit. The api suite is new. The rows on another preset than debug, sanitize's
# and debug-switch's, run after pass 2, each after its suite's base on its preset.
# A row defined again later replaces the earlier: a carried row rewritten for the code a later stage moved.
# Rows that can never be caught are retired, each with its reason. A row runs nothing unless its edit applied and its
# build passed. Every suite run is under lldb with a time limit, in a session of its own, any process of its binary
# left behind killed by path; every line is timestamped into one progress log, whose last line is RUN ENDED.
# - the generator's column runs each row whose edit is in the IR's passes, codegen or the VM under the generator's fuzz
#   (`generated_programs_run_alike`, its 500 programs) on `sanitize`, 3 workers, as the fuzz column runs.
# The table runs its own workers as `worker:<k>/<n>`, `fuzz:<k>/<n>` and `generator:<k>/<n>`, passing them its
# `rows:`, `suites:` and `select:`.
import builtins, json, os, re, signal, subprocess, sys, time

source, scratch = sys.argv[1], sys.argv[2]
mode = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3].startswith(("worker:", "fuzz:", "generator:")) else "main"
only = next((argument for argument in sys.argv[3:] if argument.startswith("rows:")), None)
trial = "trial" in sys.argv[3:]
# `preflight`: the preflight alone, then the run ends: verify.sh's first check (004-01b: its gate built and ran debug
# for four minutes before a preflight that failed in a second).
preflight_only = "preflight" in sys.argv[3:]
# `resume`: pass 1's results are those its workers wrote, on the same bytes, and the table goes on from the column.
resume = "resume" in sys.argv[3:]
# `nofuzz`: the fuzz column carries, the spec binary it runs unchanged since its last run.
nofuzz = "nofuzz" in sys.argv[3:]
# `nogenerator`: the generator's column carries, its binary and the column's rows unchanged since its last run.
nogenerator = "nogenerator" in sys.argv[3:]
# `noquiet`: pass 2 runs without waiting for a quiet machine, for a table whose suites have no growth case, which is
# what the wait protects; each line still gives the load it ran under.
noquiet = "noquiet" in sys.argv[3:]
# `suites:<names>`: the passes and the sanitize rows run only those suites' rows, and the build rows carry; the column
# still runs every verifier row, since it runs the spec binary.
suites = next((argument[7:].split(",") for argument in sys.argv[3:] if argument.startswith("suites:")), None)

# `select:<file>`: the passes' rows chosen by the carrying rules, as the usage above says.
selection_path = next((argument[7:] for argument in sys.argv[3:] if argument.startswith("select:")), None)
SELECTION = json.load(open(selection_path, encoding="utf-8")) if selection_path else None
HERE = os.path.dirname(os.path.abspath(__file__))
# The last tables' logs, each row's last result the later one's, from which each suite's sampled row is drawn among the
# rows it caught.
LAST_TABLES = SELECTION.get("last_tables", []) if SELECTION else []
# The suites whose binaries changed beyond the framework: every row of theirs runs.
WHOLE_SUITES = set(SELECTION.get("whole_suites", [])) if SELECTION else set()
# The stage's own rows.
NEW_ROWS = set(SELECTION.get("new_rows", [])) if SELECTION else set()
if SELECTION and SELECTION.get("carry_columns"):
    nofuzz = True
    nogenerator = True
PASS_KEYS = None

def framework_row(entry):
    return any(edit[0].startswith("tests/test/") for edit in [(entry["path"],)] + list(entry.get("also", [])))

# The debug rows the last table caught, in either pass, by their keys.
def last_caught():
    results = {}
    for table in LAST_TABLES:
        ran = {}
        for line in open(table, encoding="utf-8"):
            found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW ([A-Za-z0-9]+) .*?\(pass ([12])\): (.*)$", line)
            if found:
                ran.setdefault(found.group(1), []).append(found.group(3))
        results.update(ran)
    return {key for key, shown in results.items() if any(caught(result) for result in shown)}

# The passes' rows: chosen once ROWS is defined, the same in every process, since the draw is the table's seed's.
def choose(rows):
    import random
    chosen = set()
    reasons = {}
    for entry in rows:
        if entry["suite"] in WHOLE_SUITES:
            chosen.add(entry["key"]); reasons[entry["key"]] = "its suite's binary changed beyond the framework"
        elif framework_row(entry):
            chosen.add(entry["key"]); reasons[entry["key"]] = "its edit is in the framework"
        elif entry["key"] in NEW_ROWS:
            chosen.add(entry["key"]); reasons[entry["key"]] = "new"
    caught_last = last_caught()
    draw = random.Random(SEED)
    sampled = {}
    for name in sorted({entry["suite"] for entry in rows} - WHOLE_SUITES):
        pool = sorted(entry["key"] for entry in rows if entry["suite"] == name and entry["preset"] == "debug" and entry["key"] in caught_last and entry["key"] not in chosen)
        if pool:
            key = draw.choice(pool)
            sampled[name] = (key, len(pool))
            chosen.add(key); reasons[key] = f"sampled for {name}, 1 of the {len(pool)} its last run caught"
    return chosen, reasons, sampled

def in_passes(entry):
    if only is not None:
        return True
    return PASS_KEYS is None or entry["key"] in PASS_KEYS

BUILD_ROWS = ["RU5", "EVL", "DFL", "LAY1", "COL1", "MEM1", "BR4", "DT1", "LAY2", "BR5", "BR6", "FZN1", "FZC1", "BNS1", "DN1", "DN2", "MC1",
              "ON1", "ON2", "ON3", "ON4", "ON5", "ON6", "ON7", "OL1", "OL2", "OL3", "OL4", "NM7s", "C6s"]

# Whether a build row, or a sanitize row run beside them (NM7s, C6s), runs: named in `rows:`, or in a selection's
# `build_rows`, or every one in a full table.
def build_row_runs(key):
    if only is not None:
        return key in only[5:].split(",")
    if SELECTION is not None:
        return key in SELECTION.get("build_rows", [])
    # `suites:` runs the sanitize row of a suite it names; the build rows carry under it, libpyco_script.a unchanged.
    return suites is None or (key == "NM7s" and "ir" in suites) or (key == "C6s" and "core" in suites)
WORKERS = 3
log_path = os.path.join(scratch, "reversions.log")
log_fd = os.open(log_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND | (os.O_TRUNC if mode == "main" and not resume else 0), 0o644)
who = "" if mode == "main" else f"[{mode.split(':')[0]} {mode.split(':')[1].split('/')[0]}] "

# Each line timestamped, and written whole in one write to the one log every process appends to.
def say(line):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + who + line
    print(line, flush=True)
    os.write(log_fd, (line + "\n").encode())

# Rows a growth case catches, by the cost each puts back: pass 2 runs each of them whatever pass 1 found.
COST = {"N4", "N5", "N6", "N7", "N9", "N10", "N11", "N12", "N13", "N14", "N15", "N16", "N17", "N18", "N31", "N32", "V6", "V7", "CF8", "EM12", "DV11"}
# Rows no test can catch, retired with their reasons (003-06-2).
RETIRED = {
    "N8": "moot: an import's removal is by marks, not columns, since 05-2b's column marks",
    "N19": "moot: a line's indentation is by marks since 05-2b's column marks",
    "N20": "moot: whether a body follows its signature is by marks since 05-2b's column marks",
    "N21": "moot: a late import's move is by marks since 05-2b's column marks",
    "N22": "moot: where the imports end is by marks since 05-2b's column marks",
    "N29": "unreachable in M3: O4's node that does not spell the name has no M3 form",
    "C6": "hidden on arm64, whose hardware gives MIN % -1 as 0: it runs as C6s on sanitize, where UBSan sees it",
    "EM6": "equivalent, and its edit was the old form 003-07-2's fix replaced: a shared branch's two edges leave from two instructions, the conditional and the jump, so a stub for renames changes no behaviour; a_branch_with_both_edges_to_one_block_runs_alike (hand-built IR: one argument, two, two crossed) holds the shared path in both forms (codegen_07_2/followup), and no branch M3 makes is shared (codegen_07_2/shared_probe.log)",
    "DF3": "defence only: codegen is deterministic, so no test can make two generations differ; DF4, a byte left unwritten, shows the comparison has teeth on the filling allocators",
    "VC60": "hidden on debug: with the count's check gone, the places' loop rejects the same block by the same rule, and only reads past the section first when it is shorter than one place, which only ASan sees: it runs as VC60s on sanitize, over the paths section of 6 bytes on a heap block of exactly its size",
    "D6": "moot since D4's fix: once the builder stopped, nothing reads a slot `_declare_slot` gives (`_walk_close` returns first, and no return's slots are read without a current block), so the guard is defence only; the sweep passes with it reverted on debug and on sanitize",
}

# Rows of 003-07-2's own that were wrongly written, withdrawn rather than retired: they edited nothing specified.
WITHDRAWN = {
    "DG1": "wrongly written: it changed E9909's message, and diagnostics.md gives a code's meaning, never its wording, so nothing specified could catch it",
}

def run(command, timeout=900):
    return subprocess.run(command, capture_output=True, text=True, timeout=timeout)

# Our crash reports alone, by our binaries' exact names, as the other tools count them: another project's pyco-*
# binaries write reports here too (004-00: this harness's count of any name holding "pyco" read 2, ours 0).
OURS = re.compile(r"^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-")

def reports():
    folder = os.path.expanduser("~/Library/Logs/DiagnosticReports")
    return sum(1 for name in os.listdir(folder) if OURS.match(name)) if os.path.isdir(folder) else 0

def build(target=None, preset="debug"):
    command = ["cmake", "--build", "--preset", preset, "-j", "4"] + (["--target", target] if target else [])
    result = run(command)
    if result.returncode != 0:
        # The compiler's first error, or else what CMake or make said: a check's failure (the column check's, the
        # dependency check's) is a CMake Error with no "error:" (table102c's void base builds named nothing).
        lines = [line.strip() for line in (result.stdout + result.stderr).split("\n") if line.strip()]
        first = next((line for line in lines if "error:" in line), "")
        if not first:
            at = next((index for index, line in enumerate(lines) if "CMake Error" in line), None)
            shown = lines[at:at + 4] if at is not None else lines[-4:]
            first = " | ".join(shown)
        return "BUILD FAILED, so the row is not shown: " + first
    return None

def reap(binary):
    found = subprocess.run(["pgrep", "-f", binary], capture_output=True, text=True).stdout.split()
    for pid in found:
        try:
            os.kill(int(pid), signal.SIGKILL)
        except ProcessLookupError:
            pass
    return len(found)

work = None

# The one seed every suite runs with, the base's and every row's alike (the auditor's rule of 2026-10-25, after 07-1's
# false catches by a clock-seeded case), so a row's catch is its edit's and never a seed's.
SEED = 20261025

TIMES = None

# Each case's time of a suite run, from its --case-times lines, for the run's row (None for a base) and pass.
def record_times(name, stdout, row_key, growth, preset):
    if TIMES is None:
        return
    for line in stdout.split("\n"):
        found = re.match(rf"^pyco-script-{name}-tests: case (\S+) took ([0-9.]+) s", line)
        if found:
            TIMES.write(json.dumps({"who": who.strip(), "row": row_key, "suite": name, "preset": preset, "growth": growth, "case": found.group(1), "seconds": float(found.group(2))}) + "\n")
    TIMES.flush()

def suite(name, *arguments, preset="debug", growth=True, fuzzing=False, row_key=None):
    binary = os.path.join(work, f"build/{preset}/bin/pyco-script-{name}-tests")
    extra = [] if growth else ["--without-growth"]
    timed = [] if fuzzing else ["--case-times"]
    command = ["perl", "-e", "alarm shift; exec @ARGV", "300", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 4", "-k", "quit", "--", binary, *extra, *timed, f"--seed={SEED}", *arguments]
    started = time.time()
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace", stdin=subprocess.DEVNULL, start_new_session=True)
    try:
        stdout, stderr = process.communicate(timeout=330)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        stdout, stderr = process.communicate()
    # A run its limit ended, though it printed a line first, as the bytecode fuzz's census is (003-08-2's table).
    limited = time.time() - started >= 299 and not any(line.startswith(f"pyco-script-{name}-tests:") and "cases" in line for line in stdout.split("\n"))
    survivors = reap(binary)
    record_times(name, stdout, row_key, growth, preset)
    elapsed = f"({time.time() - started:.0f} s" + (f", {survivors} left behind and killed)" if survivors else ")")
    lines = stdout.split("\n")
    fails = sorted(set(re.sub(r"^(FAIL [a-z0-9_]+).*", r"\1", line) for line in lines if line.startswith("FAIL ")))
    summary = [line for line in lines if line.startswith(f"pyco-script-{name}-tests:") and not re.match(rf"^pyco-script-{name}-tests: case \S+ took ", line) and ("cases" in line or "examples:" in line or (fuzzing and "the bytecode fuzz" in line))]
    summary += [line for line in lines if fuzzing and line.startswith(("the verifier's gap", "the bytecode fuzz, seed", "the generator's fuzz, seed"))]
    summary += [line for line in lines if fuzzing and line.startswith(f"pyco-script-{name}-tests: the generator's census: ")]
    # AQ52's case's line (10-3-3): what a row's programs converted to a float, so its catch is read, not assumed.
    summary += [line for line in lines if line.startswith(f"pyco-script-{name}-tests: ") and "programs of literal leaves" in line]
    stops = [line.strip() for line in lines if "stop reason" in line or "PYCO_SCRIPT_ASSERT failed" in line or "runtime error:" in line][:2]
    # A case past the runner's own limit ends the run with its FAIL line and no summary, which is the case's catch.
    ended = [line.strip() for line in lines if "passed its time limit, so the run ends" in line][:1]
    if ended and not limited:
        return " ".join(fails + ended + [elapsed])
    if limited:
        return " ".join(fails + summary + ["TIMED OUT at the suite's 300 s limit", elapsed])
    if not summary and not stops:
        # The suite ended by its own exit before its summary (10-3-2: WCL1 and WCH1 were written "TIMED OUT" in 1-3 s).
        # The engine's watchdog line is the catch, quoted: under lldb's `process launch -X false` the program's stderr
        # reaches lldb's stdout, so both are read. Any other such end is named for what it is and is no catch.
        status = next((match.group(1) for match in [re.search(r"exited with status = (-?\d+)", stdout)] if match), "?")
        watchdog = [line.strip() for line in (stdout + "\n" + stderr).split("\n") if line.strip().startswith("pyco-script-fuzzer: ") and "passed its" in line and "bound of processor time" in line][:1]
        if watchdog:
            return " ".join(fails + ["ENDED BY THE ENGINE'S WATCHDOG:"] + watchdog + [f"(its exit status {status}, no summary)", elapsed])
        return " ".join(fails + [f"ENDED BY ITS OWN EXIT, status {status}, no summary: not a catch", elapsed])
    return " ".join(fails + summary + stops + [elapsed])

# Pass 2 times things, so it wants a quiet machine, which other projects' jobs share: before its base and each row it
# waits until the one-minute load average is under QUIET, saying so each minute. Once a wait has lasted 10 minutes the
# load is the machine's for now, and no later wait is long: each line says the load it ran under. The growth cases'
# least of three interleaved runs, at the performance cores' QoS, is what keeps a loaded row's result (the load check
# passed beside 10 busy loops at a load average of 36).
QUIET = 6.0
_gave_up = False

def quiet():
    global _gave_up
    waited = 0
    while os.getloadavg()[0] >= QUIET and not _gave_up and not noquiet:
        if waited % 60 == 0:
            say(f"waiting for a quiet machine: load average {os.getloadavg()[0]:.1f}")
        time.sleep(10)
        waited += 10
        _gave_up = waited >= 600
    load = os.getloadavg()[0]
    return "" if load < QUIET else f" LOADED: load average {load:.1f}"

def caught(result):
    return any(text in result for text in ("FAIL ", "stop reason", "PYCO_SCRIPT_ASSERT", "runtime error", "TIMED OUT", "AddressSanitizer", "ENDED BY THE ENGINE'S WATCHDOG"))

# ctest's entries matching `pattern` in the worker's tree, on `preset`: the names of those that failed, or that all
# passed, which a row's catch reads as any other run's.
def ctest(pattern, preset="debug"):
    started = time.time()
    try:
        result = subprocess.run(["ctest", "--preset", preset, "-R", pattern], capture_output=True, text=True, errors="replace", timeout=600, start_new_session=True)
        output = result.stdout + result.stderr
    except subprocess.TimeoutExpired:
        return f"ctest {pattern}: TIMED OUT at 600 s"
    for binary in ("runner", "core", "vm", "diagnostics"):
        reap(os.path.join(work, f"build/{preset}/bin/pyco-script-{binary}-tests"))
    failed = sorted(set(re.findall(r"\d+ - (\S+) \(", output)))
    summary = next((line.strip() for line in output.split("\n") if "tests passed" in line), "no summary")
    shown = " ".join(f"FAIL ctest {name}" for name in failed)
    return f"ctest {pattern}: {shown + '; ' if shown else ''}{summary} ({time.time() - started:.0f} s)"

FLAG = "[[maybe_unused]] static volatile bool _reversion = true;\n[[maybe_unused]] static volatile unsigned _reversion_sink = 0;\n"
ROWS = []
# Every suite's binary changed with the test runner, so every row reruns.
RERUN_SUITES = {"runner", "core", "source", "diagnostics", "syntax", "semantic", "ir", "bytecode", "codegen", "spec", "vm", "api", "generator", "benchmark", "fuzzer"}
CARRYING = False
CARRIED = []

# AQ40 (stage 11) renamed the library's nine sources whose names repeated: a carried row keeps its text, and its file
# is read under the new name.
RENAMED = {f"pyco-script/src/{module}/{name}.cpp": f"pyco-script/src/{module}/{module}_{name}.cpp" for module, name in (("api", "calls"), ("semantic", "calls"), ("ir", "dump"), ("semantic", "dump"), ("syntax", "dump"), ("bytecode", "program"), ("semantic", "program"), ("bytecode", "verifier"), ("ir", "verifier"))}

def row(name, path, old, new, flagged=False, suite_name="semantic", preset="debug", rewritten=False, ctest=None, also=()):
    key = name.split(" ")[0]
    path = RENAMED.get(path, path)
    also = [(RENAMED.get(edit[0], edit[0]),) + tuple(edit[1:]) for edit in also]
    if key in RETIRED:
        return
    if suite_name not in RERUN_SUITES:
        CARRIED.append(key)
        return
    if only is not None and key not in only[5:].split(","):
        return
    # `also`: more edits, (path, old, new), each applied with the row's and restored with it (10-2's rows of two
    # fixes reverted together, RK1+RK3's).
    entry = {"name": name, "key": key, "path": path, "old": old, "new": new, "flagged": flagged, "suite": suite_name, "preset": preset, "ctest": ctest, "also": list(also)}
    # A key defined again replaces the earlier row only when the later one says it rewrites it: 08-2's first table
    # lost 07-1's VR3 to a new row that took its key.
    for index, earlier in enumerate(ROWS):
        if earlier["key"] == key:
            if not rewritten:
                raise SystemExit(f"row {key} defined twice: {earlier['name']!r} and {name!r}")
            ROWS[index] = entry
            return
    if rewritten:
        raise SystemExit(f"row {key} rewrites no row")
    ROWS.append(entry)

# The verifier's rows, which R23's fuzz column runs again under the bytecode fuzz.
def verifier_row(entry):
    return entry["key"].startswith(("VC", "VP", "DV"))

# Restores the row's file whatever ends the process: SIGTERM leaves through the row's `finally`, and a second one is
# ignored, so the restore it is in finishes (003-06-2's stopped run left one worker tree's row edited).
def _stopped(number, frame):
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    raise SystemExit(1)

signal.signal(signal.SIGTERM, _stopped)

def run_row(entry, growth):
    # Every edit of the row, the main one first, each to apply exactly once; a path edited twice takes both in turn.
    edits = [(entry["path"], entry["old"], entry["new"])] + entry.get("also", [])
    originals = {}
    edited = {}
    for path, old, new in edits:
        if path not in originals:
            originals[path] = open(path, encoding="utf-8").read()
            edited[path] = originals[path]
        if edited[path].count(old) != 1:
            return f"EDIT DID NOT APPLY ({edited[path].count(old)} matches in {path}), so the row is not shown"
        edited[path] = edited[path].replace(old, new)
    if entry["flagged"]:
        edited[entry["path"]] = FLAG + edited[entry["path"]]
    time.sleep(1)  # make compares times to the second
    for path, text in edited.items():
        open(path, "w", encoding="utf-8").write(text)
    try:
        failed = build(f"pyco-script-{entry['suite']}-tests", entry["preset"])
        if failed:
            return failed
        if entry.get("ctest"):
            return ctest(entry["ctest"], entry["preset"])
        return suite(entry["suite"], preset=entry["preset"], growth=growth, row_key=entry["key"])
    finally:
        time.sleep(1)
        for path, text in originals.items():
            open(path, "w", encoding="utf-8").write(text)

def prepare(tree):
    global work
    work = tree
    # By content, and with no times kept, so a file a stopped row left edited comes back newer than its object.
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    run(["cmake", "--preset", "debug"])
    return build()

def base(growth):
    shown = " | ".join(suite(name, growth=growth) for name in ("runner", "core", "source", "diagnostics", "syntax", "semantic", "ir", "bytecode", "codegen", "spec", "vm", "api", "generator", "benchmark", "fuzzer"))
    # ctest's entries too, so a ctest row's catch is its edit's.
    return shown + " | " + ctest(".")

ROWS_FILE = os.path.join(HERE, "rows", "rows_005_01_1.py")
FUZZ_ITERATIONS = 50000

# Some carried rows files read a tree file as they define their rows (07-1's IV, 09-1's sites): they read it by its
# new name too.
def _renamed_open(path, *arguments, **options):
    return builtins.open(RENAMED.get(path, path), *arguments, **options)

def define_rows():
    global PASS_KEYS
    exec(open(ROWS_FILE, encoding="utf-8").read(), dict(globals(), open=_renamed_open))
    PASS_KEYS = choose(ROWS)[0] if SELECTION else None


# RU5: the interpreter linked into libpyco_script.a, which the dependency check must refuse; its catch is the build's
# failure at the check, with the check's reason, so the row runs no suite. COL1 builds a suite instead, whose library
# the column check holds, so the row shows every target held.
def build_row(name, path, old, new, expected, target="pyco-script-dependency-check", checked="the dependency check"):
    original = open(path, encoding="utf-8").read()
    if original.count(old) != 1:
        say(f"ROW {name}: EDIT DID NOT APPLY ({original.count(old)} matches), so the row is not shown")
        return
    time.sleep(1)
    open(path, "w", encoding="utf-8").write(original.replace(old, new))
    try:
        result = run(["cmake", "--build", "--preset", "debug", "--target", target])
        output = result.stdout + result.stderr
        lines = output.split("\n")
        # CMake wraps a FATAL_ERROR message at its own width, so a check's text can cross a line break (AQ59: MEM1's
        # "share a name with another", once the rename lengthened the names before it). The expected text is looked for
        # in the output with every run of whitespace one space, and shown from the line where it begins.
        flat, starts = "", []
        for text in lines:
            starts.append(len(flat))
            flat += " ".join(text.split()) + " "
        found = flat.find(" ".join(expected.split()))
        at = max(index for index, start in enumerate(starts) if start <= found) if found >= 0 else None
        line = " ".join(part.strip() for part in lines[at:at + 4]) if at is not None else ""
        say(f"ROW {name}: " + (f"BUILD REFUSED by {checked}: {line[:200]}" if result.returncode != 0 and at is not None else f"NOT CAUGHT (exit {result.returncode})"))
    finally:
        time.sleep(1)
        open(path, "w", encoding="utf-8").write(original)
        run(["cmake", "--build", "--preset", "debug", "--target", target])

# A named row that gave no result (10-3-1b: LAY1, named alone, sat under COL1's gate and ran nothing, which read as
# silence): every key `rows:` names that no ROW, RETIRED or WITHDRAWN line of this log gives is said NOT RUN, beside
# EDIT DID NOT APPLY and BUILD FAILED, and counted, and a table with any is not done.
def not_run():
    if only is None:
        return
    seen = set()
    for line in open(log_path, encoding="utf-8"):
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?(?:ROW|RETIRED|WITHDRAWN) ([A-Za-z0-9]+)", line)
        if found:
            seen.add(found.group(1))
    missing = [key for key in only[5:].split(",") if key not in seen]
    for key in missing:
        say(f"ROW {key}: NOT RUN (named in rows:, but no result was given)")
    say(f"named rows not run: {len(missing)}" + (": THE TABLE IS NOT DONE" if missing else ""))

def open_times():
    global TIMES
    TIMES = open(os.path.join(scratch, "times.jsonl"), "a")

def worker(k, n):
    open_times()
    failed = prepare(os.path.join(scratch, f"tree{k}"))
    shown = base(growth=False)
    say(f"pass 1 base build: {failed or 'passed'}; base suites without growth: {shown}")
    results = open(os.path.join(scratch, f"pass1_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    define_rows()
    for index, entry in enumerate(entry for entry in ROWS if entry["preset"] == "debug" and in_passes(entry)):
        if index % n != k:
            continue
        result = run_row(entry, growth=False)
        say(f"ROW {entry['name']} (pass 1): {result}")
        results.write(json.dumps({"key": entry["key"], "result": result}) + "\n")
        results.flush()
    return 0

# The bytecode fuzz on `sanitize` in this worker's tree, `iterations` of it under the table's seed: its summary, its
# rejections by rule, and anything that caught.
def fuzz(iterations=FUZZ_ITERATIONS):
    return suite("spec", f"--iterations={iterations}", "bytecode_survives_mutated_programs", preset="sanitize", fuzzing=True)

# The generator's column (10 R11): the rows whose edit is in the IR's passes, codegen or the VM.
def generator_row(entry):
    path = entry["path"]
    return entry["preset"] == "debug" and (path == "pyco-script/src/ir/passes.cpp" or path.startswith("pyco-script/src/codegen/") or path == "pyco-script/src/vm/vm.cpp")

# The generator's fuzz on `sanitize` in this worker's tree, under the table's seed and the default per-case limit.
def generated():
    return suite("generator", "generated_programs_run_alike", preset="sanitize", fuzzing=True)

def generator_worker(k, n):
    global work
    work = os.path.join(scratch, f"generator{k}")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    run(["cmake", "--preset", "sanitize"])
    failed = build("pyco-script-generator-tests", "sanitize")
    shown = "" if failed else generated()
    say(f"generator base build: {failed or 'passed'}; base generator fuzz: {shown}")
    results = open(os.path.join(scratch, f"generator_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE GENERATOR'S BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    define_rows()
    for index, entry in enumerate(entry for entry in ROWS if generator_row(entry)):
        if index % n != k:
            continue
        original = open(entry["path"], encoding="utf-8").read()
        if entry.get("also"):
            result = "A ROW OF SEVERAL EDITS, which this column does not run, so the row is not shown"
        elif original.count(entry["old"]) != 1:
            result = f"EDIT DID NOT APPLY ({original.count(entry['old'])} matches), so the row is not shown"
        else:
            edited = original.replace(entry["old"], entry["new"])
            edited = FLAG + edited if entry["flagged"] else edited
            time.sleep(1)
            open(entry["path"], "w", encoding="utf-8").write(edited)
            try:
                failed = build("pyco-script-generator-tests", "sanitize")
                result = failed if failed else generated()
            finally:
                time.sleep(1)
                open(entry["path"], "w", encoding="utf-8").write(original)
        say(f"ROW {entry['name']} (generator): {result}")
        results.write(json.dumps({"key": entry["key"], "result": result}) + "\n")
        results.flush()
    return 0

def fuzz_worker(k, n):
    global work
    work = os.path.join(scratch, f"fuzz{k}")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    run(["cmake", "--preset", "sanitize"])
    failed = build("pyco-script-spec-tests", "sanitize")
    shown = "" if failed else fuzz()
    say(f"fuzz base build: {failed or 'passed'}; base fuzz: {shown}")
    results = open(os.path.join(scratch, f"fuzz_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE FUZZ'S BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    results.write(json.dumps({"base": shown}) + "\n")
    define_rows()
    for index, entry in enumerate(entry for entry in ROWS if verifier_row(entry)):
        if index % n != k:
            continue
        result = run_fuzz_row(entry)
        say(f"ROW {entry['name']} (fuzz): {result}")
        results.write(json.dumps({"key": entry["key"], "result": result}) + "\n")
        results.flush()
    return 0

def run_fuzz_row(entry):
    if entry.get("also"):
        return "A ROW OF SEVERAL EDITS, which this column does not run, so the row is not shown"
    original = open(entry["path"], encoding="utf-8").read()
    if original.count(entry["old"]) != 1:
        return f"EDIT DID NOT APPLY ({original.count(entry['old'])} matches), so the row is not shown"
    edited = original.replace(entry["old"], entry["new"])
    if entry["flagged"]:
        edited = FLAG + edited
    time.sleep(1)
    open(entry["path"], "w", encoding="utf-8").write(edited)
    try:
        failed = build("pyco-script-spec-tests", "sanitize")
        return failed if failed else fuzz()
    finally:
        time.sleep(1)
        open(entry["path"], "w", encoding="utf-8").write(original)

def main():
    # The preflight on the source tree before anything copies it (pyco-62's guard after table102c): the column check,
    # its list the build's own, and every row's edits applying once. On a failure the table does not start.
    check = subprocess.run([sys.executable, "-I", os.path.join(os.path.dirname(os.path.abspath(__file__)), "preflight.py"), source, f"rows:{ROWS_FILE}"], capture_output=True, text=True)
    preflight = [line for line in (check.stdout + check.stderr).strip().split("\n") if line]
    if check.returncode != 0 or not preflight or preflight[-1] != "PREFLIGHT PASSED":
        for line in preflight:
            say(f"preflight: {line}")
        say("the preflight failed, so the table does not start")
        say("RUN ENDED")
        sys.exit(1)
    if preflight_only:
        say(f"the preflight: {' '.join(preflight)}")
        say("RUN ENDED")
        sys.exit(0)
    open_times()
    say(f"RUN BEGINS: the reversion table ({os.path.relpath(ROWS_FILE, HERE)}{', the selection ' + selection_path if SELECTION else ''}), and the generator's column, two passes and the fuzz column, {WORKERS} workers in pass 1 and the column, every suite with --seed={SEED}; this log" + (" (a trial: pass 1 alone)" if trial else "") + (" (resumed after pass 1, whose main process stopped)" if resume else "") + (" (the fuzz column carried)" if nofuzz else "") + (f" ({only[5:].count(',') + 1} rows named)" if only else "") + (f" (the passes on {','.join(suites)} alone)" if suites else ""))
    say(f"the preflight: {' '.join(preflight)}")
    say(f"crash reports before: {reports()}")
    for key, reason in RETIRED.items():
        say(f"RETIRED {key}: {reason}")
    for key, reason in WITHDRAWN.items():
        say(f"WITHDRAWN {key}: {reason}")
    # The rows defined once before any worker starts, so a fault in them (a key defined twice) stops the table here,
    # said, and not in each worker; then forgotten, since the main defines them again after pass 1.
    here = os.getcwd()
    os.chdir(source)
    try:
        define_rows()
    except SystemExit as fault:
        say(f"the rows do not load: {fault}")
        say("RUN ENDED")
        raise
    if SELECTION:
        chosen, reasons, sampled = choose(ROWS)
        say(f"the passes' rows: {len(chosen)} of {len(ROWS)}; the rest carry, as the last tables gave them ({', '.join(LAST_TABLES)})")
        for name, (key, size) in sorted(sampled.items()):
            say(f"SAMPLED for {name}: {key}, drawn with seed {SEED} from the {size} debug rows the last tables caught")
        for key in sorted(chosen):
            say(f"CHOSEN {key}: {reasons[key]}")
    os.chdir(here)
    ROWS.clear()
    CARRIED.clear()
    workers = []
    for k in range(0 if resume else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"worker:{k}/{WORKERS}"] + ([only] if only else []) + ([f"suites:{','.join(suites)}"] if suites else []) + ([f"select:{selection_path}"] if selection_path else [])
        workers.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"worker{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        for process in workers:
            process.wait()
    except SystemExit:
        for process in workers:
            os.killpg(process.pid, signal.SIGTERM)
        raise
    # A worker that ended in a fault of its own leaves its rows unrun: said, with its error's last line.
    for k, process in enumerate(workers):
        if process.returncode != 0:
            lines = open(os.path.join(scratch, f"worker{k}.err"), encoding="utf-8", errors="replace").read().strip().split("\n")
            say(f"worker {k} ended with status {process.returncode}: {lines[-1] if lines else ''}")
    first = {}
    for k in range(WORKERS):
        for line in open(os.path.join(scratch, f"pass1_{k}.jsonl")):
            record = json.loads(line)
            if "base" in record:
                say(f"worker {k}'s base failed: pass 1 is not whole")
                continue
            first[record["key"]] = record["result"]
    say(f"pass 1 ended: {len(first)} rows, {sum(1 for result in first.values() if caught(result))} caught" + (" (as its workers wrote them before the resume)" if resume else ""))
    # The rows files read some trees' files by relative paths: the source tree's, read alone.
    os.chdir(source)
    define_rows()
    say(f"carried: {sum(1 for entry in ROWS if not in_passes(entry))} rows of the passes, each as its last table gave it")
    if trial:
        not_run()
        say(f"crash reports after: {reports()}")
        say("RUN ENDED")
        return
    # The fuzz column (R23), on 3 workers.
    columns = []
    for k in range(0 if nofuzz else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"fuzz:{k}/{WORKERS}"] + ([only] if only else []) + ([f"suites:{','.join(suites)}"] if suites else []) + ([f"select:{selection_path}"] if selection_path else [])
        columns.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"fuzz{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        for process in columns:
            process.wait()
    except SystemExit:
        for process in columns:
            os.killpg(process.pid, signal.SIGTERM)
        raise
    column = {}
    for k in range(0 if nofuzz else WORKERS):
        for line in open(os.path.join(scratch, f"fuzz_{k}.jsonl")):
            record = json.loads(line)
            if "key" in record:
                column[record["key"]] = record["result"]
            elif record.get("base") == "failed":
                say(f"fuzz worker {k}'s base failed: the column is not whole")
    say("the fuzz column carries: its spec binary is unchanged since its last run" if nofuzz else f"the fuzz column ended: {len(column)} rows, {sum(1 for result in column.values() if caught(result))} caught")
    # The generator's column (10 R11), on 3 workers.
    generators = []
    for k in range(0 if nogenerator else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"generator:{k}/{WORKERS}"] + ([only] if only else []) + ([f"select:{selection_path}"] if selection_path else [])
        generators.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"generator{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        for process in generators:
            process.wait()
    except SystemExit:
        for process in generators:
            os.killpg(process.pid, signal.SIGTERM)
        raise
    generator_column = {}
    for k in range(0 if nogenerator else WORKERS):
        for line in open(os.path.join(scratch, f"generator_{k}.jsonl")):
            record = json.loads(line)
            if "key" in record:
                generator_column[record["key"]] = record["result"]
            elif record.get("base") == "failed":
                say(f"generator worker {k}'s base failed: the column is not whole")
    say("the generator's column carries" if nogenerator else f"the generator's column ended: {len(generator_column)} rows, {sum(1 for result in generator_column.values() if caught(result))} caught")
    # Pass 2, one row at a time: every cost row, and every row pass 1 ran and did not catch.
    ROWS.clear()
    failed = prepare(os.path.join(scratch, "tree"))
    loaded = quiet()
    shown = base(growth=True)
    say(f"pass 2 base build: {failed or 'passed'}; base suites: {shown}{loaded}")
    if failed or caught(shown):
        say("THE BASE DOES NOT PASS, so pass 2 runs no row")
    else:
        define_rows()
        for entry in (entry for entry in ROWS if entry["preset"] == "debug" and in_passes(entry)):
            result = first.get(entry["key"])
            shown_first = result is not None and not result.startswith(("EDIT DID NOT APPLY", "BUILD FAILED"))
            if entry["key"] in COST or (shown_first and not caught(result)):
                loaded = quiet()
                say(f"ROW {entry['name']} (pass 2): {run_row(entry, growth=True)}{loaded}")
        if build_row_runs("RU5"):
            build_row("RU5 the interpreter linked into the library", "CMakeLists.txt", "    pyco-script/src/ir/ir_dump.cpp)\n", "    pyco-script/src/ir/ir_dump.cpp\n    tests/interpreter/interpreter.cpp)\n", "a test's, which the library never holds")
        if build_row_runs("EVL"):
            build_row("EVL the evaluator linked into the library", "CMakeLists.txt", "    pyco-script/src/bytecode/bytecode_verifier.cpp)\n", "    pyco-script/src/bytecode/bytecode_verifier.cpp\n    tests/evaluator/evaluator.cpp)\n", "a test's, which the library never holds")
        if build_row_runs("DFL"):
            build_row("DFL the differential library linked into the library", "CMakeLists.txt", "    pyco-script/src/codegen/codegen.cpp)\n", "    pyco-script/src/codegen/codegen.cpp\n    tests/differential/differential.cpp)\ntarget_include_directories(pyco-script-codegen PRIVATE \"${CMAKE_CURRENT_SOURCE_DIR}/tests\")\n", "a test's, which the library never holds")
        # LAY1 has a gate of its own (10-3-1b: named alone under COL1's gate, it never ran).
        if build_row_runs("LAY1"):
            build_row("LAY1 the VM using codegen, above it", "pyco-script/src/vm/vm.cpp", "#include \"vm.h\"\n",
                      "#include \"vm.h\"\n\n#include <pyco-script/src/codegen/codegen.h>\n\nauto *pyco_layering_probe = &pyco_script::codegen::generate;\n",
                      "a module uses one that is not below it", checked="the layering check")
        if build_row_runs("COL1"):
            build_row("COL1 a long comment put back", "pyco-script/src/core/scalars.h",
                      "        // `%` takes the sign of the dividend, so `a == (a / b) * b + a % b`; the smallest signed value's remainder by\n        // -1 is 0, which fits, and C leaves undefined. On floats, float_remainder.\n",
                      "        // `%` takes the sign of the dividend, so `a == (a / b) * b + a % b`; the smallest signed value's remainder by -1\n        // is 0, which fits, and C leaves undefined. On floats, float_remainder.\n",
                      "pyco_script column check", target="pyco-script-runner-tests", checked="the column check")
        if build_row_runs("MEM1"):
            # AQ40: a member's name repeated, the semantic module's semantic_calls.cpp listed in the API module too, so
            # the archive holds two members of that name; the member check must refuse the archive.
            build_row("MEM1 two members of libpyco_script.a of one name", "CMakeLists.txt", "    pyco-script/src/api/api_calls.cpp)\n", "    pyco-script/src/api/api_calls.cpp\n    pyco-script/src/semantic/semantic_calls.cpp)\n",
                      "share a name with another", checked="the member check")
        if build_row_runs("BR4"):
            # The runner's dependency rule (plans/003 11 R1): the runner made to call one of the library's own
            # functions, which pyco_script_benchmark_check.cmake must refuse before the runner links.
            build_row("BR4 the benchmark runner calling the library's insides", "benchmarks/runner/run_benchmarks.cpp", "#include <pyco-script/pyco_script.h>\n",
                      "#include <pyco-script/pyco_script.h>\n#include <pyco-script/src/internal.h>\n\nauto *pyco_benchmark_probe = &pyco_script::core::free;\n",
                      "the runner uses", target="pyco-script-benchmark-tests", checked="the benchmark check")
        if build_row_runs("DT1"):
            # AQ46: a test's namespace in a library symbol's arguments, which the Itanium ABI writes as a substitution
            # (`NS_4test`), so the mangled search passed it; the dependency check reads its tests' namespaces demangled.
            # In ir_dump.cpp, the ir module's last object, well past the archive's first member.
            build_row("DT1 a test's namespace in a library symbol's arguments", "pyco-script/src/ir/ir_dump.cpp", "#include \"ir.h\"\n",
                      "#include \"ir.h\"\n\nnamespace pyco_script\n{\n    namespace test\n    {\n        struct probe_t;\n    }\n    namespace ir\n    {\n        int planted(test::probe_t *probe)\n        {\n            return probe != nullptr;\n        }\n    }\n}\n",
                      "a test's, which the library never holds")
        if build_row_runs("LAY2"):
            # The layering check past its lists' first elements (pyco-62, at AQ45): a module's last object, ir's
            # ir_dump.cpp, using codegen above it; LAY1 is the VM's only object.
            build_row("LAY2 the IR's last object using codegen, above it", "pyco-script/src/ir/ir_dump.cpp", "#include \"ir.h\"\n",
                      "#include \"ir.h\"\n\n#include <pyco-script/src/codegen/codegen.h>\n\nauto *pyco_layering_probe = &pyco_script::codegen::generate;\n",
                      "a module uses one that is not below it", checked="the layering check")
        if build_row_runs("BR5"):
            # AQ43: a module's type named only through a framework template, which the Itanium ABI writes as a
            # substitution (`NS_2vm`), so a search of mangled names for `11pyco_script2vm` passed it; the check reads
            # demangled.
            build_row("BR5 the runner naming a module through pyco_script::test", "benchmarks/runner/run_benchmarks.cpp", "#include <pyco-script/pyco_script.h>\n",
                      "#include <pyco-script/pyco_script.h>\n#include <pyco-script/src/vm/vm.h>\n\nbool pyco_benchmark_probe = pyco_script::test::_equal<const pyco_script::vm::context_t *>(nullptr, nullptr);\n",
                      "the runner uses", target="pyco-script-benchmark-tests", checked="the benchmark check")
        if build_row_runs("BR6"):
            # 11-2: the check read only the runner's first object while COMMAND_EXPAND_LISTS split its list; a module
            # named in a reference's object, not the first, is refused only when every object is read.
            build_row("BR6 a reference's object naming a module", "benchmarks/fib/fib.cpp", "#include \"runner/benchmarks.h\"\n",
                      "#include \"runner/benchmarks.h\"\n\n#include <pyco-script/src/vm/vm.h>\n\nint pyco_benchmark_probe(const pyco_script::vm::context_t *context)\n{\n    return context != nullptr;\n}\n",
                      "the runner uses", target="pyco-script-benchmark-tests", checked="the benchmark check")
        if build_row_runs("FZN1"):
            # AQ49: a test library's namespace no list named; the check holds every pyco_script namespace to the
            # modules.
            build_row("FZN1 a fuzzer's symbol defined in the IR's last object", "pyco-script/src/ir/ir_dump.cpp", "#include \"ir.h\"\n",
                      "#include \"ir.h\"\n\nnamespace pyco_script\n{\n    namespace fuzzer\n    {\n        bool instrumented_probe()\n        {\n            return true;\n        }\n    }\n}\n",
                      "no module of the library's")
        if build_row_runs("FZC1"):
            # AQ49: a coverage callback defined in the library, which would clash with an embedder's fuzzer.
            build_row("FZC1 a coverage callback defined in the API's last object", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\nextern \"C\" void __sanitizer_cov_8bit_counters_init(char *start, char *end)\n{\n    static_cast<void>(start);\n    static_cast<void>(end);\n}\n",
                      "the fuzzer's own")
        if build_row_runs("BNS1"):
            # AQ49: a test library's namespace outside pyco_script, as the benchmarks' `benchmarks` is; codegen.cpp is
            # member 48 of 51.
            build_row("BNS1 a benchmarks:: function defined in codegen's last object", "pyco-script/src/codegen/codegen.cpp", "#include \"generator.h\"\n",
                      "#include \"generator.h\"\n\nnamespace benchmarks\n{\n    int primes_probe(int count)\n    {\n        return count + 1;\n    }\n}\n",
                      "not in namespace pyco_script")
        if build_row_runs("DN1"):
            # D8 itself (pyco-62, at 10-3-1b, whose AQ49 rewrote the loop its rules sit in): operator new in compiler.cpp,
            # member 50 of 51, past DT1's, FZN1's and BNS1's; in pyco_script::api, so `(forbidden)` is its one reason.
            build_row("DN1 operator new in the API's compiler", "pyco-script/src/api/compiler.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\nnamespace pyco_script\n{\n    namespace api\n    {\n        int *new_probe()\n        {\n            return new int(1);\n        }\n    }\n}\n",
                      "(forbidden)")
        if build_row_runs("DN2"):
            # D8's allowlist: a C function it does not name, strlen, in api_calls.cpp, the last member; in
            # pyco_script::api, so the plain line is its one reason.
            build_row("DN2 strlen in the API's last object", "pyco-script/src/api/api_calls.cpp", "#include <string.h>\n",
                      "#include <string.h>\n\nnamespace pyco_script\n{\n    namespace api\n    {\n        size_t length_probe(const char *text)\n        {\n            return strlen(text);\n        }\n    }\n}\n",
                      "strlen")
        if build_row_runs("MC1"):
            # 10-3-2 (AQ49's ruling): source.cpp's plain memchr call back, whose libc++ const overload -O0 emits into
            # the archive; the dependency check, its exception gone, must refuse it.
            build_row("MC1 libc++'s const memchr overload back in the source registry", "pyco-script/src/source/source.cpp",
                      "            const void *found = __builtin_memchr(text.data + from, byte, text.length - from);\n",
                      "            const void *found = memchr(text.data + from, byte, text.length - from);\n",
                      "not in namespace pyco_script")
        # 004-01 (plans/004 R5): the name check refuses each old name, past its lists' first elements: every form, in
        # the last module's last source (api_calls.cpp), and one in the list's last file (tools/float_tables.cpp), in a
        # benchmark's source and in a CMake file, so the list holds every file the build compiles and the CMake files.
        if build_row_runs("ON1"):
            build_row("ON1 the old namespace in the API's last source", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\nnamespace pyco\n{\n    int name_probe();\n}\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON2"):
            build_row("ON2 the old qualifier in the API's last source", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\nstatic_assert(sizeof(pyco::value_t) > 0, \"a probe\");\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON3"):
            build_row("ON3 a macro of the old prefix in the API's last source", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\n#define PYCO_NAME_PROBE 1\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON4"):
            build_row("ON4 the old configuration header included in the API's last source", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      "#include \"api.h\"\n\n#include <pyco_config.h>\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON5"):
            build_row("ON5 a macro of the old prefix in the list's last file", "tools/float_tables.cpp", "#include <string.h>\n",
                      "#include <string.h>\n\n#define PYCO_TABLES_PROBE 1\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON6"):
            build_row("ON6 the old qualifier in the benchmark runner", "benchmarks/runner/run_benchmarks.cpp", "#include <pyco-script/pyco_script.h>\n",
                      "#include <pyco-script/pyco_script.h>\n\nstatic_assert(sizeof(pyco::value_t) > 0, \"a probe\");\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        if build_row_runs("ON7"):
            build_row("ON7 a variable of the old prefix in the tests' CMake file", "tests/CMakeLists.txt", "target_link_libraries(pyco-script-test PUBLIC pyco_script)\n",
                      "target_link_libraries(pyco-script-test PUBLIC pyco_script)\nset(PYCO_TESTS_PROBE ON)\n",
                      "holding an old name", target="pyco-script-name-check", checked="the name check")
        # The built library's check (R5, the auditor's ruling): a name in the old namespace that no line spells out, the
        # namespace made by token pasting so the name check passes it, in the archive's last member, read demangled from
        # every symbol: an operator, whose mangled name has no length after the namespace; a template argument, inside
        # a name of the new namespace; a local function, which `nm -g` does not list; and a symbol only needed.
        old_namespace = "#include \"api.h\"\n\n#define PYCO_SCRIPT_PROBE_JOIN(first, second) first##second\n\nnamespace PYCO_SCRIPT_PROBE_JOIN(py, co)\n{\n"
        if build_row_runs("OL1"):
            build_row("OL1 an operator in the old namespace, in the API's last object", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      old_namespace + "    struct planted_t\n    {\n    };\n\n    int operator+(planted_t, planted_t)\n    {\n        return 0;\n    }\n}\n",
                      "the library's old namespace")
        if build_row_runs("OL2"):
            build_row("OL2 a template argument in the old namespace, in the API's last object", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      old_namespace + "    struct planted_t\n    {\n    };\n}\n\nnamespace pyco_script\n{\n    namespace api\n    {\n        template <typename type_t>\n        int planted_size()\n        {\n            return static_cast<int>(sizeof(type_t));\n        }\n\n        int planted_probe()\n        {\n            return planted_size<PYCO_SCRIPT_PROBE_JOIN(py, co)::planted_t>();\n        }\n    }\n}\n",
                      "the library's old namespace")
        if build_row_runs("OL3"):
            build_row("OL3 a local function in the old namespace, in the API's last object", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      old_namespace + "    static int planted_local()\n    {\n        return 1;\n    }\n}\n\nnamespace pyco_script\n{\n    namespace api\n    {\n        int planted_caller()\n        {\n            return PYCO_SCRIPT_PROBE_JOIN(py, co)::planted_local();\n        }\n    }\n}\n",
                      "the library's old namespace")
        if build_row_runs("OL4"):
            build_row("OL4 a symbol of the old namespace needed by the API's last object", "pyco-script/src/api/api_calls.cpp", "#include \"api.h\"\n",
                      old_namespace + "    int planted_missing();\n}\n\nnamespace pyco_script\n{\n    namespace api\n    {\n        int planted_needing()\n        {\n            return PYCO_SCRIPT_PROBE_JOIN(py, co)::planted_missing();\n        }\n    }\n}\n",
                      "the library's old namespace")
        # The rows that run on another preset alone, sanitize's and debug-switch's, each after its suite's base there.
        for entry in (entry for entry in ROWS if entry["preset"] != "debug" and in_passes(entry)):
            run(["cmake", "--preset", entry["preset"]])
            failed = build(f"pyco-script-{entry['suite']}-tests", entry["preset"])
            say(f"{entry['preset']} base build: {failed or 'passed'}; base {entry['suite']} suite: {suite(entry['suite'], preset=entry['preset'])}")
            say(f"ROW {entry['name']}: {run_row(entry, growth=True)}")
        carried_build = [key for key in BUILD_ROWS if not build_row_runs(key)]
        if carried_build:
            say(f"carried, not run here: {', '.join(carried_build)}, as their last table gave them")
        if build_row_runs("NM7s"):
            # NM7 where ASan sees the shared array freed under the made function, whatever debug's allocator shows.
            run(["cmake", "--preset", "sanitize"])
            failed = build("pyco-script-ir-tests", "sanitize")
            say(f"sanitize base build: {failed or 'passed'}; base IR suite: {suite('ir', preset='sanitize')}")
            entry = {"name": "NM7s a body array left out of _empty_body, on sanitize", "key": "NM7s", "path": "pyco-script/src/ir/ir.cpp", "old": "            function->regions = {.allocator = allocator};\n", "new": "", "flagged": False, "suite": "ir", "preset": "sanitize"}
            say(f"ROW {entry['name']}: {run_row(entry, growth=True)}")
        if build_row_runs("C6s"):
            # C6 where the undefined behavior is seen: on arm64 the hardware gives MIN % -1 as 0, so only UBSan finds it.
            run(["cmake", "--preset", "sanitize"])
            failed = build("pyco-script-core-tests", "sanitize")
            say(f"sanitize base build: {failed or 'passed'}; base core suite: {suite('core', preset='sanitize')}")
            entry = {"name": "C6s MIN % -1 left to C, on sanitize", "key": "C6s", "path": "pyco-script/src/core/scalars.h", "old": "                    if (divisor == -1)\n", "new": "                    if (false)\n", "flagged": False, "suite": "core", "preset": "sanitize"}
            say(f"ROW {entry['name']}: {run_row(entry, growth=True)}")
    not_run()
    say(f"crash reports after: {reports()}")
    say("RUN ENDED")

# `choose` with `select:`: the passes' rows and why, printed, nothing run.
if "choose" in sys.argv[3:]:
    if not SELECTION:
        raise SystemExit("choose needs select:<file>")
    os.chdir(source)
    exec(open(ROWS_FILE, encoding="utf-8").read(), dict(globals(), open=_renamed_open))
    chosen, reasons, sampled = choose(ROWS)
    print(json.dumps({"chosen": sorted(chosen), "reasons": reasons, "sampled": sampled, "rows": len(ROWS), "fuzz column": sum(1 for entry in ROWS if verifier_row(entry)), "generator column": sum(1 for entry in ROWS if generator_row(entry))}, indent=1))
    sys.exit(0)

# `dump` with `rows:`: the named rows' entries printed as JSON, nothing run, so a probe applies a row's edits as the
# table does, its renames and its flag among them (10-3-2's step 4).
if "dump" in sys.argv[3:]:
    os.chdir(source)
    define_rows()
    print(json.dumps(ROWS))
    sys.exit(0)

if mode == "main":
    main()
else:
    k, n = (int(part) for part in mode.split(":")[1].split("/"))
    sys.exit(worker(k, n) if mode.startswith("worker:") else fuzz_worker(k, n) if mode.startswith("fuzz:") else generator_worker(k, n))
