#!/usr/bin/env python3
# tools/verification/reversions.py: whether a test sees its rule taken out (CLAUDE.md, the user's amendment of
# 2026-12-26, night: a new or rewritten row is tried once, when it is written, and no table of rows is run again). A row
# takes one rule out of the tree's code, builds in a scratch tree, and runs what must catch it; a row is caught or it is
# a finding.
#
# Usage, from anywhere: python3 -I tools/verification/reversions.py <source tree> <scratch directory> rows:<keys>
#        python3 -I tools/verification/reversions.py <source tree> <scratch directory> preflight
#        python3 -I tools/verification/reversions.py <source tree> <scratch directory> dump rows:<keys>
#        python3 -I tools/verification/reversions.py self-test
# - The source tree is the repository or a frozen copy, copied by content into the scratch directory's tree, which holds
#   every build; the log, reversions.log, and the case times, times.jsonl, go to the scratch directory too.
# - `rows:` names the rows, defined in ROWS_FILE, the cut's own; `preflight` checks every row's edit and ends; `dump`
#   prints the named rows' entries as JSON and runs nothing.
# - First every named row's suite runs without its long-input cases (`--without-growth`), after a base of the rows' own
#   suites, the runner's and ctest's framework entries, each of which must pass before any row runs. Then each row in
#   COST and each the first run missed, where its suite has a growth case, runs every case, its base's highest growth
#   ratio the noise floor its catch is held to. Then the rows on another preset, each after its suite's base there.
# - A row with `ctest` is caught by ctest's entries of that pattern, run after a build of its suite and of every program
#   those entries run, or of the whole preset where a command names none (AQ314).
# - A row runs nothing unless its edit applied and its build passed and relinked what it runs. Every suite run is under
#   lldb with a time limit, in a session of its own, any process of its binary left behind killed by path; every line is
#   timestamped into one log, whose last line is RUN ENDED. The run takes one slot of pyco-script's gate, group `table`.
import ast, atexit, glob, json, os, re, shutil, signal, subprocess, sys, time

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import relink  # noqa: E402  (AQ323)
import carry  # noqa: E402
import installed_gate  # noqa: E402
gate = installed_gate.load()  # the installed gate (AQ338), else this tree's
import processes  # noqa: E402

# Whether a row's result is a catch: carry.py's, so its self-test holds it, but never for a row NOT RUN, whatever its
# harness error's text holds (AQ92: a TimeoutExpired's message, or a FAIL line it quotes).
def caught(result):
    return not result.startswith(("NOT RUN", "NOT SHOWN")) and carry.caught(result)

# A row's result as its log line gives it. A run that ended before its cases' summary, with nothing in it that caught
# the row, is no miss: not every case ran. `suite` can't tell it, since the spec suite prints its examples' line before
# its first case and that reads as its summary (006-05-3's FZS1: its edit let the fuzz engine's watchdog end the run
# before the case that catches it, and the line read as a plain miss).
UNFINISHED = "ENDED BEFORE ITS CASES' SUMMARY, so not every case ran: neither a catch nor a miss"

def told(result):
    ran = re.search(r"pyco-script-[a-z-]+-tests: ", result) and not result.startswith(("NOT RUN", "NOT SHOWN", "BUILD ", "EDIT "))
    finished = re.search(r"pyco-script-[a-z-]+-tests: \d+ cases, \d+ checks, \d+ failed", result)
    return result if not ran or finished or caught(result) else f"{result}; {UNFINISHED}"

# Every row of a log whose catch has load marks alone (AQ78), to rerun alone, unless another of its runs caught it by
# another mark, which stands (AQ93).
def load_only_keys(lines):
    loaded, stands = set(), set()
    for line in lines:
        match = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW (\S+) .*?: (.*)$", line.rstrip("\n"))
        if match and carry.load_only(match.group(2)):
            loaded.add(match.group(1))
        elif match and caught(match.group(2)):
            stands.add(match.group(1))
    return sorted(loaded - stands)

# Of a log's lines, the named rows that have none, or none but those saying the row did not run.
def rows_not_run(lines, keys):
    ran = set()
    for line in lines:
        found = re.match(r"^\S+ \S+ ROW (\S+) .*? \((?:pass \d|on [a-z-]+)\): (.*)$", line.rstrip("\n"))
        if found and not found.group(2).startswith("NOT RUN"):
            ran.add(found.group(1))
    return [key for key in keys if key not in ran]

# Every row the second run caught by growth cases alone, each at its case's last size and under NEAR_BOUND times, with
# its highest ratio: no larger size is left to fail at, so the next change of the code around it can hide the edit
# (SHP2: 25.8 times at its trial, 21.6 a day later, against a bound of 24).
NEAR_BOUND = 32.0
GROWN = re.compile(r": \d+ items(, the last size,)? took [^:]*: ([\d.]+) times, not linear")
def near_the_bound(lines):
    near = {}
    for line in lines:
        match = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW (\S+) .*?\(pass 2\): (.*)$", line.rstrip("\n"))
        grown = GROWN.findall(match.group(2)) if match else []
        cases = set(re.findall(r"FAIL (\w+)", match.group(2))) if match else set()
        timed = set(re.findall(r"FAIL (\w+) (?:(?!FAIL ).)*? times, not linear", match.group(2))) if match else set()
        if grown and cases == timed and all(last for last, _ in grown) and max(float(ratio) for _, ratio in grown) < NEAR_BOUND:
            near[match.group(1)] = max(float(ratio) for _, ratio in grown)
    return [f"{key} ({ratio:.1f})" for key, ratio in sorted(near.items())]

# ctest's framework entries (the rule of 2026-10-27): a failing case fails the run, and a hung one is ended.
FRAMEWORK_ENTRIES = "^pyco-script-runner-(reports-a-failure|ends-a-case-past-its-limit)$"

# The ctest entries a base runs (AQ297): the framework's, and each entry a row of `entries` is caught by, never ctest
# whole. A row's catch is judged against its own entries' base alone (CLAUDE.md, 2026-11-18): 005-08-2's trial ran a
# base of ctest's 67 entries, 541 s, for one row judged by one entry.
def ctest_entries(entries):
    patterns = [FRAMEWORK_ENTRIES] + sorted({entry["ctest"] for entry in entries if entry.get("ctest")})
    return "|".join(f"({pattern})" for pattern in patterns)

# AQ314: the programs a ctest row's matching entries run, from `ctest -N -V`'s listing, so the row builds each with its
# edit before its ctest (005-09-2: the row built its suite alone, and pyco-script-exhaustive ran unedited). Every token
# of a command, and every `-D<name>=` value whatever the name, that is a path under the build's bin/ (and no directory)
# names its program's target. A command naming no such program, whatever else it names, takes the whole preset: the
# slow path is the fallback, never the silent miss. Returns (entries, targets, whole).
def ctest_programs(listing, build_directory):
    import shlex
    binaries = os.path.join(os.path.realpath(build_directory), "bin") + os.sep
    entries, targets, whole = 0, set(), False
    for line in listing.split("\n"):
        command = re.match(r"^\s*\d+: Test command: (.*)$", line)
        if not command:
            continue
        entries += 1
        try:
            tokens = shlex.split(command.group(1))
        except ValueError:
            whole = True
            continue
        named = set()
        for token in tokens:
            value = token.split("=", 1)[1] if token.startswith("-D") and "=" in token else token
            path = os.path.realpath(value) if os.path.isabs(value) else ""
            if path.startswith(binaries) and not os.path.isdir(path):
                named.add(os.path.basename(path))
        targets |= named
        whole = whole or not named
    return entries, sorted(targets), whole

# The programs a ctest row's edit must have relinked (AQ323): those its entries run, which judge it, never its suite's
# binary beside them, which may not link the edit (AQ348: CCR1's edit is the coverage tool's, which the runner suite
# does not link); the suite's binary only when the listing names no program.
def relinked_by_ctest(programs, suite_target):
    return sorted(programs) if programs else [suite_target]

# A ctest run's summary, `N% tests passed, ...`. A verbose preset (coverage's) lists the passed entries first under
# "The following tests passed:", which is no summary (AQ347: CCR1 judged NOT SHOWN on its base's such line).
def ctest_summary(output):
    return next((line.strip() for line in output.split("\n") if re.match(r"\s*\d+% tests passed", line)), "no summary")

# The harness's own guard on a ctest run, past the limit ctest itself holds each entry to, its own or its test preset's:
# a guard of 600 s ended an entry that takes 938 (006/05-3, TA1's base, NOT SHOWN though the entry passes).
def ctest_limit(shown, presets, preset):
    default = next((one.get("execution", {}).get("timeout") for one in json.loads(presets)["testPresets"] if one["name"] == preset), None) or 1500
    entries = json.loads(shown).get("tests", []) if shown.strip() else []
    return 60 + int(sum(next((held["value"] for held in entry.get("properties", []) if held["name"] == "TIMEOUT"), default) for entry in entries))

# AQ315: a row on another preset than debug is judged against a base of its own there: its suite, and its ctest pattern
# with every program that pattern's entries run built (or the whole preset), one base a preset, suite and pattern. A
# row whose base fails to build, whose base suite fails, whose base gave no line for its pattern, or whose failing
# entry fails in its base too, is `NOT SHOWN: ...`, never a catch, and said `ROW <key>: NOT RUN (...)` beside it.
def judged_against_base(base, entry, result):
    if base.get("failed"):
        return f"NOT SHOWN: the base's build fails without the edit ({base['failed'][:160]})"
    if caught(base.get("suite") or ""):
        return f"NOT SHOWN: pyco-script-{entry['suite']}-tests fails without the edit"
    if entry.get("ctest"):
        line = base.get("ctest") or ""
        if not line.startswith(f"ctest {entry['ctest']}:"):
            return f"NOT SHOWN: the base gave no line for ctest {entry['ctest']}"
        failing = sorted(set(re.findall(r"FAIL ctest ([^\s;]+)", line)) & set(re.findall(r"FAIL ctest ([^\s;]+)", result)))
        if failing:
            return f"NOT SHOWN: {', '.join(failing)} fails without the edit"
        if "100% tests passed" not in line and not re.findall(r"FAIL ctest ([^\s;]+)", line):
            return f"NOT SHOWN: the base's ctest {entry['ctest']} gave no pass ({line[:160]})"
    return result

# ---- the gate's slot (above the self-test, which holds it) ----
# What builds or runs holds one slot of pyco-script's gate (gate.py, AQ159), group `table`, taken before the first build
# and given back at the end. `suite` asks nothing itself: each run of one follows a build.
CLAIM = [None]

def slot_held():
    if CLAIM[0] is None:
        CLAIM[0] = gate.acquire("the rows' trial", "table", 1, os.getpid(), say)

def give_slot():
    if CLAIM[0] is not None:
        gate.release(CLAIM[0])
        CLAIM[0] = None

atexit.register(give_slot)

def build(target=None, preset="debug"):
    slot_held()
    targets = [target] if isinstance(target, str) else list(target or [])
    command = ["cmake", "--build", "--preset", preset, "-j", "4"] + (["--target"] + targets if targets else [])
    result = run(command)
    if result.returncode != 0:
        # The compiler's first error, or else what CMake or make said: a check's failure (the column check's, the
        # dependency check's) is a CMake Error with no "error:" (a base's void builds named nothing).
        lines = [line.strip() for line in (result.stdout + result.stderr).split("\n") if line.strip()]
        first = next((line for line in lines if "error:" in line), "")
        if not first:
            at = next((index for index, line in enumerate(lines) if "CMake Error" in line), None)
            shown = lines[at:at + 4] if at is not None else lines[-4:]
            first = " | ".join(shown)
        return "BUILD FAILED, so the row is not shown: " + first
    return None

# A suite's hang guard by the clock: a row's is three times what the suite took on its base, at the same preset and
# with the same cases, and at least LIMIT_FLOOR (the auditor's ruling of 2026-12-27: at 300 s for every suite the
# generator's, 295 to 300 s on a quiet machine, ended GNW1 before its verdict). A base is held to BASE_LIMIT alone.
# While the machine's load is past 14, one a performance core and the four others, a guard is ten times longer
# (2026-12-24), so a loaded machine ends no run that would pass (006-04-3b: five suites reached a wall limit at a load
# of 40, each passing in under its limit of processor time). A case's own limit counts the processor's time
# (tests/test/test.cpp), so it stands as it is, and a row that hangs is ended as soon as on a quiet machine. No result
# depends on a guard but one it made, which is a load mark and reruns alone.
GUARD_LOAD = 14.0
LIMIT_FLOOR = 300
BASE_LIMIT = 3000
LIMITS = {}  # (preset, suite, growth): the guard of its rows, in seconds, once its base has run or been carried

def base_took(shown, preset, name, growth):
    # A base's line, `... 0 failed (829 s)`: its time is its last such figure; none in a line the suite did not end.
    times = re.findall(r"\((\d+) s[,)]", shown or "")
    if times:
        LIMITS[(preset, name, growth)] = max(LIMIT_FLOOR, 3 * int(times[-1]))

def suite_limit(preset, name, growth, load):
    limit = LIMITS.get((preset, name, growth), BASE_LIMIT)
    return limit * 10 if load > GUARD_LOAD else limit

def self_test():
    import tempfile
    failures = []
    if caught("NOT RUN: the harness failed in this row: PermissionError: FAIL x TIMED OUT") or not caught("FAIL x pyco-script-ir-tests: 1 failed"):
        failures.append("a row NOT RUN must never be a catch, and a FAIL must be one")
    # A row's guard is three times its base's time, whole or carried, never under the floor, and ten times longer past the
    # load; a suite of another preset, or with its growth cases, has its own, and a base the one all bases have.
    base_took("pyco-script-generator-tests: 30 cases, 30506 checks, 0 failed the highest growth: x grew 9.0 times (0.022 s) (829 s)", "debug", "generator", False)
    base_took("CARRIED from the base of 2026-12-27 01:48:33: pyco-script-core-tests: 128 cases, 367365 checks, 0 failed (5 s)", "debug", "core", False)
    base_took("ended with no time", "debug", "ir", False)
    held = [suite_limit(preset, name, growth, load) for preset, name, growth, load in (("debug", "generator", False, GUARD_LOAD), ("debug", "generator", False, GUARD_LOAD + 1), ("debug", "core", False, 0.0),
                                                                                     ("debug", "generator", True, 0.0), ("sanitize", "generator", False, 0.0), ("debug", "ir", False, 0.0))]
    LIMITS.clear()
    if held != [2487, 24870, LIMIT_FLOOR, BASE_LIMIT, BASE_LIMIT, BASE_LIMIT]:
        failures.append(f"a suite's guard from its base's time: {held}")
    # AQ297: a base runs ctest's framework entries and its rows' own entries, each once, never ctest whole.
    entries = [{"ctest": "pyco-script-fuzzer-hang"}, {"ctest": None}, {}, {"ctest": "pyco-script-fuzzer-hang"}, {"ctest": "pyco-script-generator-one-input"}]
    if ctest_entries(entries) != f"({FRAMEWORK_ENTRIES})|(pyco-script-fuzzer-hang)|(pyco-script-generator-one-input)" or ctest_entries([{}]) != f"({FRAMEWORK_ENTRIES})":
        failures.append(f"a base's ctest entries: {ctest_entries(entries)}")
    # AQ314: a ctest row builds the programs its entries run (a token or any -D value under bin/), and takes the whole
    # preset when a command names none; a listing of no entry is counted as none.
    with tempfile.TemporaryDirectory() as scratch:
        os.makedirs(os.path.join(scratch, "bin"))
        os.makedirs(os.path.join(scratch, "tests"))
        tool = os.path.join(scratch, "bin", "pyco-script-exhaustive")
        listing = (f'46: Test command: /x/cmake "-DSECONDS=280" "-P" "/s/launcher.cmake" "--" "{tool}" "all" "--rows"\n'
                   f'  Test #46: pyco-script-exhaustive-rows\n'
                   f'45: Test command: /x/cmake "-DPLANTED={scratch}/bin/pyco-script-math-tables" "-P" "/s/compare.cmake"\n')
        found = ctest_programs(listing, scratch)
        if found != (2, ["pyco-script-exhaustive", "pyco-script-math-tables"], False):
            failures.append(f"a ctest row's programs, a non-suite binary and a -D value of any name: {found}")
        directory = f'12: Test command: /x/cmake "-DSCRATCH={scratch}/tests" "-P" "/s/check.cmake"\n'
        if ctest_programs(listing + directory, scratch)[2] is not True or ctest_programs(directory, scratch)[1:] != ([], True):
            failures.append("a ctest command naming only a directory of the build must take the whole preset")
        if ctest_programs("No tests were found!!!\n", scratch)[0] != 0:
            failures.append("a listing of no entry must count none")
        if caught("NOT RUN: the ctest pattern x matches no entry on debug"):
            failures.append("a ctest pattern matching no entry must be NOT RUN, never a catch")
    # A ctest run's guard: each entry's own limit, or its preset's, and a minute.
    presets = json.dumps({"testPresets": [{"name": "debug", "execution": {"timeout": 2140}}, {"name": "gcc"}]})
    shown = json.dumps({"tests": [{"name": "a", "properties": [{"name": "WORKING_DIRECTORY", "value": "/x"}, {"name": "TIMEOUT", "value": 3180.0}]}, {"name": "b"}]})
    if [ctest_limit(shown, presets, "debug"), ctest_limit(shown, presets, "gcc"), ctest_limit("", presets, "debug")] != [5380, 4740, 60]:
        failures.append(f"a ctest run's guard: {[ctest_limit(shown, presets, 'debug'), ctest_limit(shown, presets, 'gcc'), ctest_limit('', presets, 'debug')]}")
    # AQ315: an other-preset row judged against its base's line, planted; its base holds no suite.
    entry = {"suite": "vm", "ctest": "pyco-script-dispatch-check"}
    failing = "built: the whole preset; ctest pyco-script-dispatch-check: FAIL ctest pyco-script-dispatch-check; 0% tests passed, 1 tests failed out of 1 (0 s)"
    passing = {"suite": "pyco-script-vm-tests: 67 cases, 1 checks, 0 failed (3 s)", "ctest": "ctest pyco-script-dispatch-check: 100% tests passed, 0 tests failed out of 1 (5 s)"}
    broken = dict(passing, ctest="ctest pyco-script-dispatch-check: FAIL ctest pyco-script-dispatch-check; 0% tests passed, 1 tests failed out of 1 (5 s)")
    judged = [judged_against_base(broken, entry, failing), judged_against_base(passing, entry, failing), judged_against_base(dict(passing, ctest=None), entry, failing), judged_against_base(dict(passing, suite=None), entry, failing),
              judged_against_base(dict(passing, suite="FAIL x pyco-script-vm-tests: 67 cases, 1 checks, 1 failed (3 s)"), entry, failing),
              judged_against_base(dict(passing, failed="BUILD FAILED, so the row is not shown: x"), entry, failing)]
    if not judged[0].startswith("NOT SHOWN: pyco-script-dispatch-check fails without the edit") or judged[1] != failing or not judged[2].startswith("NOT SHOWN") \
            or judged[3] != failing or not judged[4].startswith("NOT SHOWN") or not judged[5].startswith("NOT SHOWN") or caught(judged[0]) or not caught(judged[1]):
        failures.append(f"an other-preset row against its base: {judged}")
    # AQ347: a verbose preset's ctest output lists the passed entries before its summary; the summary is still taken.
    verbose = "1/1 Test #40: pyco-script-coverage-codes-self-test ...   Passed    1.20 sec\n\nThe following tests passed:\n" \
              "\tpyco-script-coverage-codes-self-test\n\n100% tests passed, 0 tests failed out of 1\n\nTotal Test time (real) =   1.21 sec\n"
    summary = ctest_summary(verbose)
    based = judged_against_base(dict(passing, ctest=f"ctest pyco-script-dispatch-check: {summary} (2 s)"), entry, failing)
    if summary != "100% tests passed, 0 tests failed out of 1" or based != failing or ctest_summary("The following tests passed:\n") != "no summary":
        failures.append(f"a verbose ctest output's summary must be its N% line, and a base of it a pass: {summary!r}, {based[:80]!r}")
    # AQ348: a ctest row's relink check holds the programs its entries run, the suite's binary only when none is named.
    held = relinked_by_ctest(["pyco-script-coverage-codes"], "pyco-script-runner-tests")
    if held != ["pyco-script-coverage-codes"] or relinked_by_ctest([], "pyco-script-runner-tests") != ["pyco-script-runner-tests"]:
        failures.append(f"a ctest row's relink check must hold its entries' programs alone, the suite's when none: {held}")
    # AQ93: a load-mark catch beside another phase's FAIL stands; one beside a miss, or alone, reruns alone.
    marks = ["2026-11-04 10:28:26 [worker 0] ROW EM9 the temporary (pass 1): FAIL every_family_runs_alike_on_bytecode pyco-script-codegen-tests: case every_family_runs_alike_on_bytecode passed its time limit, so the run ends (--case-seconds=N) (62 s)\n",
             "2026-11-04 12:05:44 [generator 0] ROW EM9 the temporary (generator): FAIL generated_programs_run_alike pyco-script-generator-tests: 1 cases, 163 checks, 1 failed the generator's fuzz, input 58\n",
             "2026-11-04 10:44:45 [worker 0] ROW EA11 the evaluator (pass 1): FAIL the_evaluator_refuses_malformed_code pyco-script-bytecode-tests: case the_evaluator_refuses_malformed_code passed its time limit, so the run ends (--case-seconds=N) (61 s)\n",
             "2026-11-04 12:00:00 [generator 0] ROW EA11 the evaluator (generator): pyco-script-generator-tests: 1 cases, 163 checks, 0 failed\n",
             "2026-11-04 11:19:00 [worker 0] ROW WCH1 the watch (pass 1): ENDED BY THE ENGINE'S WATCHDOG: pyco-script-fuzzer: the raced target: input 218 passed its 200 ms bound of processor time, so the process ends (2 s)\n"]
    if load_only_keys(marks) != ["EA11", "WCH1"]:
        failures.append(f"the load-mark rows to rerun alone: {load_only_keys(marks)}, not EA11 and WCH1")
    # A catch near the bound at the last size is listed; one at a size with a larger after it, one well past the bound,
    # and one another case shares are not.
    grown = lambda key, *cases: f"2026-12-26 17:00:00 ROW {key} a cost row (pass 2): " + " ".join(cases) + " (115 s)\n"
    timed = lambda case, last, ratio: f"FAIL {case} pyco-script-semantic-tests: 271 cases, 30479 checks, 1 failed FAIL {case} t/tests/test/test.cpp:1318: parts: 8192 items{last} took 0.094 s, and 1024 took 0.004 s: {ratio} times, not linear"
    near = near_the_bound([grown("G1", timed("parts_scale", ", the last size,", 25.8)), grown("G2", timed("parts_scale", "", 26.6)),
                           grown("G3", timed("parts_scale", ", the last size,", 45.0)), grown("G4", "FAIL a_type_is_cut", timed("parts_scale", ", the last size,", 25.8)),
                           grown("G5", timed("parts_scale", ", the last size,", 25.8), timed("others_scale", "", 40.1)), grown("G6", "pyco-script-semantic-tests: 271 cases, 30478 checks, 0 failed")])
    if near != ["G1 (25.8)"]:
        failures.append(f"the catches near the bound at the last size: {near}, not G1 alone")
    # The slot, on a planted gate: taken before the first build, one alone while it is held, given back at the end.
    asked = []
    planted_gate = type("planted_gate", (), {"acquire": staticmethod(lambda what, *rest, **named: asked.append(("acquire", what)) or "claim"), "release": staticmethod(lambda claim: asked.append(("release", claim)))})
    had = {name: globals().get(name) for name in ("gate", "say", "run")}
    try:
        globals().update(gate=planted_gate, say=lambda line: None, run=lambda command: asked.append(("run", command[0])) or subprocess.CompletedProcess(command, 0, "", ""))
        build()
        build()
        give_slot()
        if asked != [("acquire", "the rows' trial"), ("run", "cmake"), ("run", "cmake"), ("release", "claim")]:
            failures.append(f"one slot is taken before the first build, and given back: {asked}")
    finally:
        CLAIM[0] = None
        globals().update(had)
    # The end counts a named row with no line, and one whose every line says it did not run.
    ended = ["2026-12-26 23:00:00 ROW A1 one (pass 1): FAIL x\n", "2026-12-26 23:00:01 ROW A2 two (pass 1): NOT RUN: the harness failed in this row: OSError: x\n",
             "2026-12-26 23:00:02 ROW A3 three (on release): NOT RUN: the ctest pattern x matches no entry on release\n", "2026-12-26 23:00:03 ROW A3 three (on release): FAIL y\n"]
    if rows_not_run(ended, ["A1", "A2", "A3", "A4"]) != ["A2", "A4"]:
        failures.append(f"the named rows that did not run: {rows_not_run(ended, ['A1', 'A2', 'A3', 'A4'])}, not A2 and A4")
    examples = "pyco-script-spec-tests: 566 examples: 498 passed, 0 pending (0 for the checker, 0 for a run), 0 failed, 68 listed"
    whole = examples + " pyco-script-spec-tests: 61 cases, 54844 checks, 0 failed (98 s)"
    for result, marked in ((examples + " (101 s)", True), ("CARRIED from the base (alike in harness): " + examples + " (101 s)", True), (whole, False), ("CARRIED from the base (alike in harness): " + whole, False),
                           ("FAIL a_case " + examples + " (101 s)", False), ("NOT RUN: the harness failed in this row: OSError: pyco-script-spec-tests: gone", False), ("BUILD FAILED, so the row is not shown: error: x", False)):
        if (UNFINISHED in told(result)) != marked or caught(told(result)) != caught(result):
            failures.append(f"a result {'ended before' if marked else 'with'} its cases' summary told wrongly: {told(result)}")
    defined = {node.name: node for node in ast.parse(open(os.path.abspath(__file__), encoding="utf-8").read()).body if isinstance(node, ast.FunctionDef)}
    for name in ("build", "ctest"):
        calls = [node.func.id for node in ast.walk(defined[name]) if isinstance(node, ast.Call) and isinstance(node.func, ast.Name)]
        lines = {called: min(node.lineno for node in ast.walk(defined[name]) if isinstance(node, ast.Call) and getattr(node.func, "id", getattr(node.func, "attr", "")) == called) for called in ("slot_held", "run") if called in calls or name == "ctest"}
        if "slot_held" not in lines or lines["slot_held"] > lines["run"]:
            failures.append(f"{name} must hold a slot before it runs anything: {lines}")
    for failure in failures:
        print(f"reversions self-test: FAILED: {failure}")
    print("reversions self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

# `reversions.py self-test`: this file's own parts, the entry a base's suite carries by (carry.py), the groups' kill and
# the pause file (processes.py), and the relink assertion (relink.py, AQ323: make's one-second times).
if sys.argv[1:] == ["self-test"]:
    sys.exit(carry.self_test() | self_test() | processes.self_test() | (0 if relink.self_test() else 1))

if len(sys.argv) < 4:
    sys.exit("usage: reversions.py <source tree> <scratch directory> rows:<keys> | preflight | dump rows:<keys>, or reversions.py self-test")
source, scratch = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
named = next((argument[5:].split(",") for argument in sys.argv[3:] if argument.startswith("rows:")), None)
preflight_only = "preflight" in sys.argv[3:]
unread = [argument for argument in sys.argv[3:] if argument not in ("preflight", "dump") and not argument.startswith("rows:")]
if unread or (named is None and not preflight_only):
    sys.exit(f"not an option of a trial: {', '.join(unread)}" if unread else "name the rows to try: rows:<keys>")
HERE = os.path.dirname(os.path.abspath(__file__))
# The cut's own rows, in the one file there. It leaves the repository once its cut is committed, so none reads another;
# named here, the last cut's stood for two cuts after it was gone (008/03-3).
_rows_files = glob.glob(os.path.join(HERE, "rows", "rows_*.py"))
if len(_rows_files) != 1:
    sys.exit(f"the rows of one cut in tools/verification/rows, and there are {len(_rows_files)} files")
ROWS_FILE = _rows_files[0]

# The scratch directory made before its log opens, so a fresh one is no FileNotFoundError (AQ70).
os.makedirs(scratch, exist_ok=True)
log_path = os.path.join(scratch, "reversions.log")
log_fd = os.open(log_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND | os.O_TRUNC, 0o644)

# Each line timestamped, and written whole in one write.
def say(line):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + line
    print(line, flush=True)
    os.write(log_fd, (line + "\n").encode())

# The keys a rows file adds of rows whose edit puts a cost back: every case runs for each, whatever the first run found.
COST = set()

# A build's or a configure's command, in carry.py's fixed environment, as every suite runs (design §9.1), so a variable
# of the session (CPATH, SDKROOT, MACOSX_DEPLOYMENT_TARGET) changes no compile unseen; cmake by its path.
# A command's run, its time limit a failure of its own (AQ92: a build stopped past its 900 s raised TimeoutExpired, and
# its worker died with its row unrun): its returncode TIMED_OUT, and a line saying so last in its stderr.
TIMED_OUT = -9

def run(command, timeout=900):
    command = [carry.CMAKE if command[0] == "cmake" else command[0]] + command[1:]
    try:
        return subprocess.run(command, capture_output=True, text=True, timeout=timeout, env=carry.ENVIRONMENT)
    except subprocess.TimeoutExpired as expired:
        shown = [part.decode(errors="replace") if isinstance(part, bytes) else (part or "") for part in (expired.stdout, expired.stderr)]
        return subprocess.CompletedProcess(command, TIMED_OUT, shown[0], shown[1] + f"\nerror: past its {timeout} s limit, so it was ended")

# Our crash reports alone, by our binaries' exact names, as the other tools count them: another project's pyco-*
# binaries write reports here too (004-00: this harness's count of any name holding "pyco" read 2, ours 0).
OURS = re.compile(r"^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-")

def reports():
    folder = os.path.expanduser("~/Library/Logs/DiagnosticReports")
    return sum(1 for name in os.listdir(folder) if OURS.match(name)) if os.path.isdir(folder) else 0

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
            TIMES.write(json.dumps({"row": row_key, "suite": name, "preset": preset, "growth": growth, "case": found.group(1), "seconds": float(found.group(2))}) + "\n")
    TIMES.flush()

# A suite's command line past its binary, which the carry records as the run's arguments.
def suite_arguments(growth=True, fuzzing=False, arguments=()):
    return ([] if growth else ["--without-growth"]) + ([] if fuzzing else ["--case-times"]) + [f"--seed={SEED}", *arguments]

def suite(name, *arguments, preset="debug", growth=True, fuzzing=False, row_key=None):
    binary = os.path.join(work, f"build/{preset}/bin/pyco-script-{name}-tests")
    limit = suite_limit(preset, name, growth, os.getloadavg()[0])
    command = ["perl", "-e", "alarm shift; exec @ARGV", str(limit), "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 4", "-k", "process kill", "-k", "quit", "--", binary, *suite_arguments(growth, fuzzing, arguments)]
    started = time.time()
    # In the carry's fixed environment, which every entry records, never the harness's own (AQ72's ruling 3b).
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace", stdin=subprocess.DEVNULL, start_new_session=True, env=carry.ENVIRONMENT)
    try:
        stdout, stderr = process.communicate(timeout=limit + 30)
    except subprocess.TimeoutExpired:
        processes.kill_group(process.pid, signal.SIGKILL)
        stdout, stderr = process.communicate()
    # A run its limit ended, though it printed a line first, as the bytecode fuzz's census is (003-08-2).
    limited = time.time() - started >= limit - 1 and not any(line.startswith(f"pyco-script-{name}-tests:") and "cases" in line for line in stdout.split("\n"))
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
    # A growth case's ratios (the auditor's, at 01-2b): each `not linear` line whole, and the run's highest
    # `grew ... times` line, so a catch shows by how much, and a pass its noise floor. Text only: caught() reads them as
    # it read the result without them.
    summary += carry.growth_lines(lines)
    stops = [line.strip() for line in lines if "stop reason" in line or "PYCO_SCRIPT_ASSERT failed" in line or "runtime error:" in line][:2]
    # A case past the runner's own limit ends the run with its FAIL line and no summary, which is the case's catch.
    ended = [line.strip() for line in lines if "passed its time limit, so the run ends" in line][:1]
    if ended and not limited:
        return " ".join(fails + ended + [elapsed])
    if limited:
        return " ".join(fails + summary + [f"TIMED OUT at the suite's {limit} s limit", elapsed])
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

# The second run shares the machine (CLAUDE.md, the second amendment of 2026-11-03): its catches are judged by the floor
# rule, its base's highest growth ratio in each suite, so it waits for no quiet machine (the auditor's cut at 01-3);
# each line gives the load it ran under.
def load_shown():
    return f" (load average {os.getloadavg()[0]:.1f})"

# ctest's entries matching `pattern` in the scratch tree, on `preset`: the names of those that failed, or that all
# passed, which a row's catch reads as any other run's.
def ctest(pattern, preset="debug"):
    slot_held()
    started = time.time()
    shown = subprocess.run([carry.CTEST, "--preset", preset, "--show-only=json-v1", "-R", pattern], capture_output=True, text=True, errors="replace", timeout=120, env=carry.ENVIRONMENT).stdout
    limit = ctest_limit(shown, open("CMakePresets.json", encoding="utf-8").read(), preset)
    running = subprocess.Popen([carry.CTEST, "--preset", preset, "-R", pattern], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", start_new_session=True, env=carry.ENVIRONMENT)
    try:
        output = running.communicate(timeout=limit)[0]
    except subprocess.TimeoutExpired:
        processes.kill_group(running.pid)
        running.communicate()
        output = None
    binaries = os.path.join(work, "build", preset, "bin")
    for name in sorted(os.listdir(binaries)) if os.path.isdir(binaries) else []:
        if re.fullmatch(r"pyco-script-[a-z-]+", name):
            reap(os.path.join(binaries, name))
    if output is None:
        return f"ctest {pattern}: TIMED OUT at {limit} s"
    failed = sorted(set(re.findall(r"\d+ - (\S+) \(", output)))
    shown = " ".join(f"FAIL ctest {name}" for name in failed)
    return f"ctest {pattern}: {shown + '; ' if shown else ''}{ctest_summary(output)} ({time.time() - started:.0f} s)"

def ctest_listing(pattern, preset="debug"):
    result = subprocess.run([carry.CTEST, "--preset", preset, "-N", "-V", "-R", pattern], capture_output=True, text=True, errors="replace", timeout=120, env=carry.ENVIRONMENT)
    return ctest_programs(result.stdout + result.stderr, os.path.join(work, "build", preset))

FLAG = "[[maybe_unused]] static volatile bool _reversion = true;\n[[maybe_unused]] static volatile unsigned _reversion_sink = 0;\n"

_TOOLS = None

def _tools():
    global _TOOLS
    if _TOOLS is None:
        _TOOLS = carry.toolchain()
    return _TOOLS

ROWS = []

def row(name, path, old, new, flagged=False, suite_name="semantic", preset="debug", ctest=None, also=()):
    key = name.split(" ")[0]
    if any(earlier["key"] == key for earlier in ROWS):
        raise SystemExit(f"row {key} defined twice: {name!r}")
    # `also`: more edits, (path, old, new), each applied with the row's and restored with it (10-2's rows of two
    # fixes reverted together, RK1+RK3's).
    ROWS.append({"name": name, "key": key, "path": path, "old": old, "new": new, "flagged": flagged, "suite": suite_name, "preset": preset, "ctest": ctest, "also": list(also)})

# The rows defined from the source tree's root, which some read as they are defined; those named alone are kept.
def define_rows():
    here = os.getcwd()
    os.chdir(source)
    ROWS.clear()
    COST.clear()
    try:
        exec(open(ROWS_FILE, encoding="utf-8").read(), dict(globals()))
    finally:
        os.chdir(here)
    if named is not None:
        ROWS[:] = [entry for entry in ROWS if entry["key"] in named]

# Restores the row's file whatever ends the process: SIGTERM leaves through the row's `finally`, and a second one is
# ignored, so the restore it is in finishes (003-06-2's stopped run left one tree's row edited).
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
    edited_at = relink.written_at(list(edited))
    binaries = os.path.join(work, "build", entry["preset"], "bin")
    try:
        suite_target = f"pyco-script-{entry['suite']}-tests"
        if entry.get("ctest"):
            # AQ314: every program its entries run, built with the edit; no entry is the row's error, never a pass.
            entries, programs, whole = ctest_listing(entry["ctest"], entry["preset"])
            if entries == 0:
                return f"NOT RUN: the ctest pattern {entry['ctest']} matches no entry on {entry['preset']}"
            targets = sorted(set(programs) | {suite_target})
            failed = build(None if whole else targets, entry["preset"])
            if failed:
                return failed
            stale = relink.stale(binaries, relinked_by_ctest(programs, suite_target), edited_at) if relink.edit_links(list(edited)) else []
            if stale:
                return f"BUILD DID NOT RELINK {', '.join(stale)}, so the row is not shown (AQ323)"
            built = "the whole preset" if whole else ", ".join(targets)
            return f"built: {built}; " + ctest(entry["ctest"], entry["preset"])
        failed = build(suite_target, entry["preset"])
        if failed:
            return failed
        stale = relink.stale(binaries, [suite_target], edited_at) if relink.edit_links(list(edited)) else []
        if stale:
            return f"BUILD DID NOT RELINK {', '.join(stale)}, so the row is not shown (AQ323)"
        return told(suite(entry["suite"], preset=entry["preset"], growth=growth, row_key=entry["key"]))
    finally:
        time.sleep(1)
        for path, text in originals.items():
            open(path, "w", encoding="utf-8").write(text)

# AQ315: the base of a row on another preset, built and run once for its preset, suite and ctest pattern (`bases`).
def other_preset_base(entry, growth, bases):
    key = (entry["preset"], entry["suite"], entry.get("ctest"))
    if key not in bases:
        run(["cmake", "--preset", entry["preset"]])
        targets, whole = [f"pyco-script-{entry['suite']}-tests"], False
        if entry.get("ctest"):
            _, programs, whole = ctest_listing(entry["ctest"], entry["preset"])
            targets = sorted(set(targets) | set(programs))
        failed = build(None if whole else targets, entry["preset"])
        # A row judged by ctest is held to its entries' base alone (run_row runs no suite for it).
        shown = None if entry.get("ctest") else suite(entry["suite"], preset=entry["preset"], growth=growth)
        base_took(shown, entry["preset"], entry["suite"], growth)
        line = ctest(entry["ctest"], entry["preset"]) if entry.get("ctest") and not failed else None
        built = "the whole preset" if whole else ", ".join(targets)
        say(f"{entry['preset']} base build ({built}): {failed or 'passed'}; base {entry['suite']} suite: {shown or 'not run, since ctest alone judges its rows'}" + (f" | base {line}" if line else ""))
        bases[key] = {"failed": failed, "suite": shown, "ctest": line}
    else:
        run(["cmake", "--preset", entry["preset"]])
    return bases[key]

def other_preset_row(entry, growth, bases, label):
    base = other_preset_base(entry, growth, bases)
    given = run_row(entry, growth=growth)
    result = judged_against_base(base, entry, given)
    say(f"ROW {entry['name']} ({label}): {result}")
    if result.startswith("NOT SHOWN"):
        say(f"ROW {entry['key']}: NOT RUN ({result})")
        say(f"what {entry['key']}'s run gave, judged by no base: {given}")

# The source tree copied by content into the scratch directory's, with no times kept, so a file a stopped run left
# edited comes back newer than its object.
def prepare():
    global work
    work = carry.fixed_root(scratch, "tree")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)

# A base's suite carried from an earlier base in this scratch directory (the auditor's ruling of 2026-12-24): a base is
# the tree's own code, so a trial begun again, one suite of its base ended by the machine's load, runs that suite and
# not the others (006-04-3b's bases took 16 minutes each, twice). A passed run carries by the rows' own comparison
# (carry.decide): its objects, its link, what it read, its seed and arguments, the harness, the toolchain. Pass 2's
# never does: its growth ratios are the floor its rows' catches are held to, measured beside them.
BASE_STORE = "base_suites.jsonl"

def base_held(name):
    # The last entry this scratch directory holds for the suite, or None.
    path, held = os.path.join(scratch, BASE_STORE), None
    for line in open(path, encoding="utf-8") if os.path.exists(path) else []:
        entry = json.loads(line)
        held = entry if entry["key"] == f"base/{name}" else held
    return held

def base_entry(name, previous=None):
    row_of = {"key": f"base/{name}", "path": "", "old": "", "new": "", "also": [], "flagged": False, "suite": name, "preset": "debug", "ctest": None}
    return carry.make_entry(row_of, "base@debug", "", SEED, suite_arguments(False), os.path.join(work, "build", "debug"), work, f"pyco-script-{name}-tests", _tools(), previous)

def base_suite(name, growth):
    if growth:
        return suite(name, growth=True)
    previous = base_held(name)
    try:
        alike, _ = carry.decide(previous, base_entry(name, previous) if previous else None)
    except carry.Uncomparable:
        alike = False
    if alike:
        return f"CARRIED from the base of {previous['at']}: {previous['result']}"
    shown = suite(name, growth=False)
    if not caught(shown) and re.search(r"cases, \d+ checks, 0 failed", shown):
        try:
            made = carry.inputs_read(base_entry(name), os.path.join(work, "build", "debug", "bin", f"pyco-script-{name}-tests.inputs"), os.path.join(work, "build", "debug"), work)
        except carry.Uncomparable as why:
            say(f"the base's {name} suite is not recorded: {why}")
        else:
            with open(os.path.join(scratch, BASE_STORE), "a", encoding="utf-8") as kept:
                kept.write(json.dumps(dict(made, result=shown, at=time.strftime("%Y-%m-%d %H:%M:%S"))) + "\n")
    return shown

# The base: the suites named, and ctest's entries of `pattern` when given, so a ctest row's catch is its edit's.
def base(growth, names, pattern=None):
    lines = []
    for name in names:
        lines.append(base_suite(name, growth))
        base_took(lines[-1], "debug", name, growth)
    shown = " | ".join(lines)
    return shown + (" | " + ctest(pattern) if pattern else "")

# Whether a suite has a growth case, by its own listing: `--list` and `--list --without-growth` differ only by its
# growth cases (AQ149). A listing that fails counts as having one, so the second run is made: it errs toward a run.
def has_growth(name, preset="debug"):
    binary = os.path.join(work, f"build/{preset}/bin/pyco-script-{name}-tests")
    def listed(*extra):
        command = ["perl", "-e", "alarm shift; exec @ARGV", "60", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 4", "-k", "process kill", "-k", "quit", "--", binary, "--list", *extra]
        output = subprocess.run(command, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL, env=carry.ENVIRONMENT).stdout
        return [line for line in output.split("\n") if re.match(r"^[a-z][a-z0-9_]*$", line)]
    full = listed()
    return not full or len(full) != len(listed("--without-growth"))

# A row's run, any fault of the harness's in it the row's own result (AQ92): the row NOT RUN, which the end counts, and
# the run goes on to its next row. The row's edits are restored by its own `finally` first.
def guarded(running):
    try:
        return running()
    except Exception as error:
        said = str(error).strip().split("\n")[0][:200]
        return f"NOT RUN: the harness failed in this row: {type(error).__name__}: {said}"

NO_RUN = ("EDIT DID NOT APPLY", "BUILD FAILED", "BUILD DID NOT RELINK", "NOT RUN")

def ended(why=None):
    if why:
        say(why)
    say("RUN ENDED")
    sys.exit(1 if why else 0)

def main():
    # The preflight on the source tree before anything copies it (after a run whose every base build was void): the
    # column check, its list the build's own, and every row's edits applying once. On a failure no row runs.
    check = subprocess.run([sys.executable, "-I", os.path.join(HERE, "preflight.py"), source, f"rows:{ROWS_FILE}"], capture_output=True, text=True)
    preflight = [line for line in (check.stdout + check.stderr).strip().split("\n") if line]
    if check.returncode != 0 or not preflight or preflight[-1] != "PREFLIGHT PASSED":
        for line in preflight:
            say(f"preflight: {line}")
        ended("the preflight failed, so no row runs")
    if preflight_only:
        say(f"the preflight: {' '.join(preflight)}")
        ended()
    try:
        define_rows()
    except SystemExit as fault:
        ended(f"the rows do not load: {fault}")
    unknown = [key for key in named if not any(entry["key"] == key for entry in ROWS)]
    if unknown:
        ended(f"no row of {os.path.relpath(ROWS_FILE, HERE)} is named {', '.join(unknown)}, so no row runs")
    global TIMES
    TIMES = open(os.path.join(scratch, "times.jsonl"), "w")
    say(f"RUN BEGINS: {len(ROWS)} rows of {os.path.relpath(ROWS_FILE, HERE)} tried, pid {os.getpid()}; seed {SEED}; {load_shown().strip(' ()')}")
    say(f"the preflight: {' '.join(preflight)}")
    say(f"crash reports before: {reports()}")
    prepare()
    here, others = [entry for entry in ROWS if entry["preset"] == "debug"], [entry for entry in ROWS if entry["preset"] != "debug"]
    first = {}
    if here:
        run(["cmake", "--preset", "debug"])
        failed = build()
        names = sorted({entry["suite"] for entry in here} | {"runner"})
        shown = "" if failed else base(False, names, ctest_entries(here))
        say(f"the base's build: {failed or 'passed'}; its suites without growth, the rows' and the runner ({', '.join(names)}), and ctest's framework entries and the rows' own: {shown}")
        if failed or caught(shown):
            ended("THE BASE DOES NOT PASS, so no row runs")
        for entry in here:
            processes.wait_while_paused(scratch, say)
            first[entry["key"]] = guarded(lambda: run_row(entry, growth=False))
            say(f"ROW {entry['name']} (pass 1): {first[entry['key']]}")
        # Every case, long inputs too: each cost row, and each missed row whose suite has a growth case (AQ149).
        missed = {entry["key"] for entry in here if not first[entry["key"]].startswith(NO_RUN) and not caught(first[entry["key"]])}
        failed = build() if missed or COST & set(first) else None
        growing = {name: has_growth(name) for name in sorted({entry["suite"] for entry in here if entry["key"] in missed})} if not failed else {}
        second = [entry for entry in here if entry["key"] in COST or (entry["key"] in missed and growing.get(entry["suite"], True))]
        if second:
            names = sorted({entry["suite"] for entry in second})
            shown = failed or base(True, names, ctest_entries(second) if any(entry["ctest"] for entry in second) else None)
            say(f"the second run's base, every case of {', '.join(names)}: {shown}{load_shown()}")
            if failed or caught(shown):
                ended("THE BASE DOES NOT PASS, so the second run runs no row")
            for entry in second:
                processes.wait_while_paused(scratch, say)
                say(f"ROW {entry['name']} (pass 2): {guarded(lambda: run_row(entry, growth=True))}{load_shown()}")
    # The rows on another preset, each after its suite's base there, whose failure is its rows' alone (AQ315).
    bases = {}
    for entry in others:
        processes.wait_while_paused(scratch, say)
        other_preset_row(entry, True, bases, f"on {entry['preset']}")
    lines = open(log_path, encoding="utf-8", errors="replace").read().split("\n")
    say(f"catches by load marks alone, to rerun alone (AQ78): {', '.join(load_only_keys(lines)) or 'none'}")
    say(f"caught near the bound at their case's last size, to be given a larger one: {', '.join(near_the_bound(lines)) or 'none'}")
    left = rows_not_run(lines, [entry["key"] for entry in ROWS])
    for key in left:
        say(f"ROW {key}: NOT RUN")
    say(f"named rows not run: {len(left)}")
    say(f"crash reports after: {reports()}")
    ended()

if "dump" in sys.argv[3:]:
    define_rows()
    print(json.dumps(ROWS))
else:
    main()
