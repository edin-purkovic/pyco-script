#!/usr/bin/env python3
# tools/verification/reversions.py: the reversion table (CLAUDE.md, "Test time goes only where it can tell something"
# and its amendments). Every row of rows/ (rows_005_01_3.py and the chain it reads) takes one rule out of the tree's
# code, builds in a scratch tree, and runs what must catch it; a row is caught or it is a finding.
#
# Usage, from anywhere: python3 -I tools/verification/reversions.py <source tree> <scratch directory> [option...]
# - the source tree is the repository, copied by content into the scratch directory's trees, which hold every build;
#   the log, reversions.log, and the case times, times.jsonl, go to the scratch directory too;
# - `rows:<keys>` runs the named rows alone (each by its own edit); `trial` runs pass 1 alone, and the named rows on
#   another preset after it without their growth cases; `select:<file>` chooses
#   the passes' rows by the carrying rules (below); `nofuzz` and `nogenerator` carry the two columns; `alone` as said below; and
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
# - **The carry** (CLAUDE.md, the user's second amendment of 2026-11-03, AQ72; carry.py): every run of a row records
#   its entry (the harness's digest, its edit, seed, arguments, environment, toolchain, link line, run-time inputs and
#   every linked object's fingerprint) with its result, into `carry_*.jsonl`, merged at the end into `carry.json` in
#   the scratch directory and copied to `store:<path>` when given; `from:<label>` names what the rows are built from (a
#   commit, or a snapshot and its sources hash). Every suite runs in carry.py's fixed environment. Given
#   `carry:<store>`, a row is still built, and its run is skipped when the store's entry for its key and kind is alike
#   in every field: its line `CARRIED from <table> (<why>): <the stored result>`, judged as that result. Any difference,
#   or an entry that cannot be made (an unmodelled relocation, a -D path outside both roots, an input missing), runs
#   it, `RERUN <key> (<kind>): <why>` said first. The bases, ctest rows and build rows always run.
# - `recorded:<tree>` and `restates:<script>` (recorded_only.py, 006/05-3): the tree the store's rows ran on, when the
#   compile-time VM's charges were recorded since. The table starts only when the two trees differ in what a recording
#   writes alone; a row whose catch can't rest on a charge then carries (`RECORDED CARRIED`), one that may runs, its
#   reason said (`RECORDED RERUN`), and one of each suite and kind is run as their sample, as the framework rule's is.
# - A row's own suite given a case since (added_case.py, 007/01): a row caught by a case that is what it was carries,
#   unbuilt, where the suite's folder is all that changed (`ADDED CARRIED`); one that may not runs, its reason said
#   (`ADDED RERUN`), and one of each suite and kind is run as their sample. No argument asks for it: the store's entry
#   holds what each case that caught the row was made of. Beside `recorded:` it carries nothing.
# - `draw:<n>` draws a milestone's table; `own:<keys>` beside it puts the last stage's own rows in the same passes, so
#   its columns run the drawn rows alone. An own row not caught is said (`OWN <key> NOT CAUGHT`), as a drawn one is.
#   `column:<m>` beside it cuts the generator's column to a 1/m of the drawn rows it holds, since its catches are a
#   count and never a finding (AQ375): each row's verdict is its passes'.
# - `lift:<keys>` runs those rows though they are retired, and `lift:build` every one whose reason is of the build: what
#   a compiler made of the code once. Beside `draw:` they join the passes and never the draw, so a milestone's table
#   takes `lift:build`; beside `rows:` they are named there too. The end says of each whether its retirement stands.
# - `record:<a table's scratch directory>` runs no suite: it builds every row that table ran, as it ran it, makes each
#   entry, and takes the result from that table's log, so a table run before the carry is a store; `against:<tree>`,
#   the tree that table ran in, rebuilds 20 of its pass-1 rows, drawn with the seed, there, and the store is void
#   unless each one's objects are alike to those recorded.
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
# with `ctest` is caught by ctest's entries of that pattern, run after a build of its suite and of every program those
# entries run, or of the whole preset where a command names none (AQ314): the failure-path entries, which run a binary
# under lldb or watch its exit, and the tools' (09's exhaustive). The api suite is new. The rows on another preset
# than debug, sanitize's and debug-switch's, run after pass 2, each after its suite's base on its preset.
# A row defined again later replaces the earlier: a carried row rewritten for the code a later stage moved.
# Rows that can never be caught are retired, each with its reason. A row runs nothing unless its edit applied and its
# build passed. Every suite run is under lldb with a time limit, in a session of its own, any process of its binary
# left behind killed by path; every line is timestamped into one progress log, whose last line is RUN ENDED.
# - the generator's column runs each row whose edit is in the IR's builder or passes, codegen or the VM under the
#   generator's fuzz (`generated_programs_run_alike`, its 500 programs) on `sanitize`, 3 workers, as the fuzz column
#   runs.
# The table runs its own workers as `worker:<k>/<n>`, `fuzz:<k>/<n>` and `generator:<k>/<n>`, passing them its
# `rows:`, `suites:` and `select:`.
import ast, atexit, builtins, json, os, random, re, shutil, signal, subprocess, sys, time

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_skip  # noqa: E402
import relink  # noqa: E402  (AQ323)
import carry  # noqa: E402
import recorded_only  # noqa: E402
import added_case  # noqa: E402
import installed_gate  # noqa: E402
gate = installed_gate.load()  # the installed gate (AQ338), else this tree's
import processes  # noqa: E402

# The options the table passes on to every worker it starts: the carry's, and `held:` and `alone`, which a worker reads
# as the table does (AQ90: `held:` was left out, so a worker's HELD was its WORKERS and none was ever held).
def passed_on(arguments):
    # AQ368: `draw:` goes on too, so a worker's passes are the main's draw (each draws it again under the table's
    # seed, SEED, a constant every process holds); without it a worker ran every row (005-12-2's t122).
    return [argument for argument in arguments if argument.startswith(("carry:", "from:", "record:", "held:", "draw:", "own:", "column:", "recorded:", "lift:"))] + (["alone"] if "alone" in arguments else [])

# Whether a row on `preset` whose edit is in `path` runs in the generator's column (10 R11): the IR's builder (06-2b,
# by the auditor's ruling at 06-2a: the generator's oracle is its own, so a builder's fault is not common to it; ND6
# was caught there by hand), its passes, codegen and the VM, on debug.
def in_generator_column(path, preset):
    return preset == "debug" and (path in ("pyco-script/src/ir/builder.cpp", "pyco-script/src/ir/passes.cpp", "pyco-script/src/vm/vm.cpp") or path.startswith("pyco-script/src/codegen/"))

# Whether a row's result is a catch: carry.py's, so its self-test holds it, but never for a row NOT RUN, whatever its
# harness error's text holds (AQ92: a TimeoutExpired's message, or a FAIL line it quotes). Outside the judging code: a
# NOT RUN result is never stored.
def caught(result):
    return not result.startswith(("NOT RUN", "NOT SHOWN")) and carry.caught(result)

# A row's result as its log line gives it. A run that ended before its cases' summary, with nothing in it that caught
# the row, is no miss: not every case ran. `suite` can't tell it, since the spec suite prints its examples' line before
# its first case and that reads as its summary (006-05-3's FZS1: its edit let the fuzz engine's watchdog end the run
# before the case that catches it, and the line read as a plain miss). Said here, outside the judging code, so every
# stored result still carries and the store keeps the run's own words.
UNFINISHED = "ENDED BEFORE ITS CASES' SUMMARY, so not every case ran: neither a catch nor a miss"

def told(result):
    ran = re.search(r"pyco-script-[a-z-]+-tests: ", result) and not result.startswith(("NOT RUN", "NOT SHOWN", "BUILD ", "EDIT "))
    finished = re.search(r"pyco-script-[a-z-]+-tests: \d+ cases, \d+ checks, \d+ failed", result)
    return result if not ran or finished or caught(result) else f"{result}; {UNFINISHED}"

# `workers:<n>` and `held:<j>` (below), from a command line's options.
def workers_of(arguments):
    return next((int(argument[8:]) for argument in arguments if argument.startswith("workers:")), 3)

def held_of(arguments):
    return next((int(argument[5:]) for argument in arguments if argument.startswith("held:")), workers_of(arguments))

# Whether worker k waits for its join file: one from `held` on, until `join_<k>` is in the scratch directory (AQ84).
def held_waits(k, held, scratch_directory):
    return k >= held and not os.path.exists(os.path.join(scratch_directory, f"join_{k}"))

# Of a table's log lines, the rows a sampling rule carried, the framework's, a recorded table's (recorded_only.py) or an
# added case's (added_case.py), by kind and suite, and those of them whose kind and suite had no sample caught as the rule asks, to rerun (AQ97).
def framework_groups(lines):
    carried, held = {}, set()
    for line in lines:
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?(FRAMEWORK CARRIED|RECORDED CARRIED|ADDED CARRIED|SAMPLE) (\S+) \((\S+), the (\S+) suite\)(: caught as the rule asks)?", line)
        if found and found.group(1) != "SAMPLE":
            carried.setdefault((found.group(3), found.group(4)), []).append(found.group(2))
        elif found and found.group(5):
            held.add((found.group(3), found.group(4)))
    return carried, {group: keys for group, keys in carried.items() if group not in held}

# What a drawn miss reruns (`drawn_misses`' groups), given the stage's own rows and what the recorded table's rule or the
# added case's carried ({(kind, suite): keys}, `framework_groups`): an own row ran in the passes, so it isn't run again, but one the
# rule carried is, in a suite with a miss (the auditor, 2026-12-25).
def draw_sent(sent, missed, own, carried):
    groups = {}
    for (kind, name), keys in sent.items():
        groups[(kind, name)] = [key for key in keys if key not in own]
    for (kind, name), keys in carried.items():
        if name in missed:
            groups.setdefault((kind, name), []).extend(key for key in keys if key not in groups.get((kind, name), []))
    return {group: keys for group, keys in groups.items() if keys}

# Every row of a table's log whose catch has load marks alone (AQ78), run or carried from a run that was not alone, to
# rerun alone: unless another of its phases caught it by another mark, which stands (AQ93: EM9 by the generator's
# column's FAIL, VC42 by the fuzz column's).
def load_only_keys(lines):
    loaded, stands = set(), set()
    for line in lines:
        match = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW (\S+) .*?: (.*)$", line.rstrip("\n"))
        if match and carry.load_only(match.group(2)):
            loaded.add(match.group(1))
        elif match and caught(match.group(2)):
            stands.add(match.group(1))
    return sorted(loaded - stands)

# Every row pass 2 caught by growth cases alone, each at its case's last size and under NEAR_BOUND times, with its
# highest ratio: no larger size is left to fail at, so the next change of the code around it can hide the edit (SHP2:
# 25.8 times at its trial, 21.6 at the milestone's table, against a bound of 24).
NEAR_BOUND = 32.0
# `lift:<keys>`: whether a retired row runs again, being named, or, under `lift:build`, retired for what a compiler made
# of the code, which its reason's first words say: a later change undoes such a reason unseen (TR22, retired at 005/12-3,
# was caught at 006/05-3). A milestone's end asks for `lift:build`.
OF_THE_BUILD = "of the build: "
def lifts(key, reason, asked):
    return key in asked or ("build" in asked and reason.startswith(OF_THE_BUILD))

# What a table says of each lifted row at its end: caught, and it comes back, or not, and its retirement stands. Never a
# finding against the suites, so the draw knows nothing of it.
def lifted_verdicts(lines, lifted):
    results = {}
    for line in lines:
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW (\S+) .*?: (.*)$", line.rstrip("\n"))
        if found and found.group(1) in lifted:
            results.setdefault(found.group(1), []).append(found.group(2))
    said = {True: "CAUGHT, so the reason it was retired for no longer holds and it comes back", False: "not caught, so its retirement stands"}
    return [f"LIFTED {key}: " + (said[any(caught(result) for result in results[key])] if key in results else "no result") for key in sorted(lifted)]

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

# The workers' part of the self-test (AQ90): a worker started as the table starts one gets the table's `held:`, and a
# held worker waits for its file and no other's; a table given no `held:` holds none.
# The two pure parts of the end line's waste (AQ222), above the self-test, which calls them.
def _waste(records):
    # A phase's own waste, for the time account (AQ222): the rows its store gave (carried), those carried without a
    # build (unbuilt) and those built only to compare (a carried result after a build the carry could not skip: AQ219's
    # dead skip showed in no account), the rows run whose result an earlier table held (the store had them, yet they
    # ran), each with their seconds from the workers' records; and the catches by load marks alone (AQ78), by key, to
    # rerun alone. A record without seconds, an older table's, counts as 0 s.
    carried = [record for record in records if record["result"].startswith("CARRIED from ")]
    unbuilt = [record for record in carried if "; unbuilt): " in record["result"]]
    compared = [record for record in carried if "; unbuilt): " not in record["result"]]
    held = [record for record in records if record.get("held") and not record["result"].startswith(("CARRIED from ", "NOT RUN"))]
    loaded = sorted(record["key"] for record in records if carry.load_only(record["result"]))

    def seconds(rows):
        return f"{sum(float(row.get('seconds', 0)) for row in rows):.0f} s"

    return (f"{len(carried)} carried, {len(unbuilt)} of them unbuilt, {len(compared)} built only to compare ({seconds(compared)}); "
            f"{len(held)} run whose result an earlier table held ({seconds(held)}); load marks alone: {', '.join(loaded) or 'none'}")

def _rows_left(records, keys):
    done = {record["key"] for record in records}
    return [key for key in keys if key not in done]

# AQ230: a resume reads only what the stopped run wrote on these bytes. `_identity` is what a table runs on, which a
# fresh start writes into its scratch and a resume holds to: every file of the source tree by its path and bytes (its
# build, snapshot, audit and git directories left out), the rows file's bytes, and the arguments that choose what runs.
# `_fresh_scratch` removes every pass-1, column and stopped file an earlier table left there, before a worker starts.
# `_stopped_records` reads a phase's result files, `<prefix>_stopped.jsonl` an earlier resume wrote among them (so a
# second resume keeps the first stopped run's rows), passing over a line a worker killed in its write left torn, and
# writes the stopped file whole.
_IDENTITY_FILE = "identity.txt"

def _identity(tree, rows_file, arguments):
    import hashlib
    digest = hashlib.sha256()
    for root, dirs, files in os.walk(tree):
        dirs[:] = sorted(name for name in dirs if not (root == tree and name in ("build", "snapshots", "audit", ".git")))
        for name in sorted(files):
            path = os.path.join(root, name)
            digest.update(os.path.relpath(path, tree).encode("utf-8") + b"\0")
            with open(path, "rb") as held:
                digest.update(hashlib.sha256(held.read()).digest())
    with open(rows_file, "rb") as held:
        digest.update(hashlib.sha256(held.read()).digest())
    digest.update(json.dumps(arguments).encode("utf-8"))
    return digest.hexdigest()

def _fresh_scratch(directory, identity):
    gone = 0
    for name in os.listdir(directory):
        if name.endswith(".jsonl") and name.startswith(("pass1_", "fuzz_", "generator_")):
            os.remove(os.path.join(directory, name))
            gone += 1
    with open(os.path.join(directory, _IDENTITY_FILE), "w", encoding="utf-8") as kept:
        kept.write(identity + "\n")
    return gone

def _resumable(directory, identity):
    path = os.path.join(directory, _IDENTITY_FILE)
    return os.path.exists(path) and open(path, encoding="utf-8").read().strip() == identity

def _stopped_records(directory, prefix):
    records = {}
    torn = {}
    for name in sorted(os.listdir(directory)):
        if name.startswith(prefix + "_") and name.endswith(".jsonl"):
            for line in open(os.path.join(directory, name), encoding="utf-8", errors="replace"):
                try:
                    record = json.loads(line)
                except ValueError:
                    torn[name] = torn.get(name, 0) + 1
                    continue
                if "key" in record:
                    records[record["key"]] = record
    with open(os.path.join(directory, f"{prefix}_stopped.jsonl"), "w", encoding="utf-8") as kept:
        for record in records.values():
            kept.write(json.dumps(record) + "\n")
    return list(records.values()), torn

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

# The draw's own functions (005/11 R13), the harness's options given, so its self-test can hold them on rows made for
# it: a group's rows drawn by the table's seed and the group's name, a 1/`every` of them rounded up, at least
# DRAW_LEAST, every row of a group of DRAW_LEAST or fewer.
DRAW_LEAST = 5

def _drawn(pool, label, seed, every):
    pool = sorted(pool)
    size = len(pool) if len(pool) <= DRAW_LEAST else max(DRAW_LEAST, -(-len(pool) // every))
    return sorted(random.Random(f"{seed} draw {label}").sample(pool, size))

# The draw over `rows`: the passes' keys, each column's keys, and the log's lines naming them. `cut` draws the
# generator's column again, a 1/`cut` of what it would run.
def draw_rows(rows, seed, every, cost, fuzz_row, generator_row, cut=None):
    keys = set()
    lines = []
    for name in sorted({entry["suite"] for entry in rows}):
        plain = [entry["key"] for entry in rows if entry["suite"] == name and entry["key"] not in cost]
        costly = [entry["key"] for entry in rows if entry["suite"] == name and entry["key"] in cost]
        for label, pool in ((f"the {name} suite", plain), (f"the {name} suite's cost rows", costly)):
            if pool:
                picked = _drawn(pool, label, seed, every)
                keys.update(picked)
                lines.append(f"DRAWN {label}: {len(picked)} of {len(pool)}: {', '.join(picked)}")
    # AQ375 (b): a column draws nothing of its own. It runs the column's rows the passes drew, so each is judged by its
    # pass and no pass row is added.
    columns = {}
    for column, selector in (("the fuzz column", fuzz_row), ("the generator's column", generator_row)):
        pool = [entry["key"] for entry in rows if selector(entry)]
        columns[column] = {key for key in pool if key in keys}
        if cut and column == "the generator's column":
            held = columns[column]
            columns[column] = set(_drawn(held, column, seed, cut)) if held else held
            lines.append(f"DRAWN {column}: {len(columns[column])} of the {len(held)} drawn rows it holds, cut by column:{cut}: {', '.join(sorted(columns[column]))}")
            continue
        lines.append(f"DRAWN {column}: {len(columns[column])} of {len(pool)}, the passes' drawn rows of it: {', '.join(sorted(columns[column]))}")
    lines.append("DRAWN the build rows: every one, being no suite's")
    return keys, columns, lines

# The columns' rows (AQ372: defined here, before the self-test, which holds them): every verifier row in the fuzz column
# and every row of the IR's builder, passes, codegen and the VM in the generator's (10 R11), but under `draw:`, those
# drawn alone; COLUMN_DRAW is the main's draw, made in define_rows.
COLUMN_DRAW = None

def verifier_row(entry):
    return entry["key"].startswith(("VC", "VP", "DV"))

def generator_row(entry):
    return in_generator_column(entry["path"], entry["preset"])

def fuzz_column_row(entry):
    return verifier_row(entry) and (COLUMN_DRAW is None or entry["key"] in COLUMN_DRAW["the fuzz column"])

def generator_column_row(entry):
    return generator_row(entry) and (COLUMN_DRAW is None or entry["key"] in COLUMN_DRAW["the generator's column"])

# The rows a column's worker runs (`fuzz` or `generator`), in the rows' order: its column's, the drawn alone under
# `draw:` (AQ372: the workers ran every row of their column, its draw ignored, as AQ368's pass-1 workers had).
def column_entries(rows, column):
    selector = fuzz_column_row if column == "fuzz" else generator_column_row
    return [entry for entry in rows if selector(entry)]

# The drawn rows that no run caught, read from a table's log (`ROW <key> ... (<label>): <result>`), each with its group;
# and the rows to rerun for them, {(kind, suite): keys}: every row of a missed row's suite the draw left out, a cost row
# in pass 2 and the others in pass 1, each on its preset; every row of a missed column the draw left out.
def drawn_misses(lines, rows, keys, columns, cost, fuzz_row, generator_row):
    # A row's runs in the passes: pass 1's and pass 2's, and a row of another preset's, `(on <preset>)` (AQ375 (a)).
    # A column's runs are counted by its end line, as a whole table's are, and never make a miss (AQ375 (b)).
    shown = {}
    for line in lines:
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW ([A-Za-z0-9]+)\b.* \((pass [12][^()]*|on [a-z][a-z-]*)\): (.*)$", line.rstrip("\n"))
        if found:
            shown.setdefault(found.group(1), []).append(found.group(3))
    misses, sent = [], {}
    by_suite = {}
    for entry in rows:
        by_suite.setdefault(entry["suite"], []).append(entry)
    for name, entries in sorted(by_suite.items()):
        missed = [entry for entry in entries if entry["key"] in keys and not any(caught(result) for result in shown.get(entry["key"], []))]
        misses += [(entry["key"], f"the {name} suite") for entry in missed]
        # A missed row reruns the undrawn rows judged as it is: those of its ctest entry where a ctest entry judges it
        # (AQ375 (c)), else its suite's judged by none.
        entries_missed = {entry.get("ctest") or None for entry in missed}
        for entry in entries if missed else []:
            if entry["key"] not in keys and (entry.get("ctest") or None) in entries_missed:
                kind = f"{'pass2' if entry['key'] in cost else 'pass1'}@{entry['preset']}"
                sent.setdefault((kind, name), []).append(entry["key"])
    return misses, sent

# ---- the gate's slot (above the self-test, which holds it) ----
# Every process of the table that builds or runs takes its slot through pyco-script's gate (gate.py, AQ159), group
# `table` within the table's workers: the main where it builds or runs (pass 2, the bases, the rows on other presets,
# the build rows), giving it back before a phase's workers start, and each worker when it joins, its slot given back
# when it ends. So the table, the presets beside it, the long fuzzes and development work are counted in one place
# (2026-11-10: three of our heavy runs went at once, which no one count saw). The main takes no slot as a phase's
# workers end: what it does then, reading their records and writing the log's end, needs none, and `slot_held` takes
# one before the next build (006-04-3's time account: two trials with nothing left to run waited 13 min 6 s for one).
CLAIM = [None]

def take_slot(what, stop=None):
    CLAIM[0] = gate.acquire(what, "table", WORKERS, os.getpid(), say, stop=stop)
    return CLAIM[0] is not None

def give_slot():
    if CLAIM[0] is not None:
        gate.release(CLAIM[0])
        CLAIM[0] = None

atexit.register(give_slot)

# The slot a build or a run needs, taken when this process holds none: a worker holds its own for its life, so only the
# main ever takes one here. Every suite the main runs follows a build of its own, and `suite` is judging code
# (carry.py), so it asks nothing itself.
def slot_held(what="the table's main"):
    if CLAIM[0] is None:
        take_slot(what)

# A phase's workers waited for, the main holding no slot while they run, nor after until it builds.
def wait_for(processes):
    while any(process.poll() is None for process in processes):
        time.sleep(10)

def build(target=None, preset="debug"):
    slot_held()
    targets = [target] if isinstance(target, str) else list(target or [])
    command = ["cmake", "--build", "--preset", preset, "-j", "4"] + (["--target"] + targets if targets else [])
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

# A suite's hang guard under load (the auditor's ruling of 2026-12-24): while the machine's load is past 14, one a
# performance core and the four others, a suite launched by `suite` has ten times its time by the clock, so a loaded
# machine ends no run that would pass (006-04-3b: five suites reached a wall limit at a load of 40, each passing in
# under its limit of processor time). A case's own limit counts the processor's time (tests/test/test.cpp), so it stands
# as it is, and a row that hangs is ended as soon as on a quiet machine. The guard is given at the launch, outside the
# judged code, and the entry's arguments are without it: no result depends on it but one a limit made, which is a load
# mark and reruns alone.
GUARD_LOAD = 14.0
_SUITE_LAUNCH = ["perl", "-e", "alarm shift; exec @ARGV", "300"]

def guarded_launch(command, load):
    # The command as it is launched, and whether its guard is the longer one.
    if not isinstance(command, list) or command[:4] != _SUITE_LAUNCH or load <= GUARD_LOAD:
        return command, False
    return command[:3] + ["3000"] + command[4:], True

# The known case first (007/01, the auditor's yes of 2026-12-26). A row of either pass whose last run there was caught by a
# case, on the edit it has now, runs that case alone before its suite, and a catch by it is the row's: a case that fails
# under the edit is a catch whichever others do, and each case takes the suite's seed for itself. Its catch counts only
# when the case passes alone on the base's own build too, once a table for each case. A growth case's catch is held to
# its bound by itself, and to the noise floor of pass 2's base, whose suites run whole. The suite runs whole for every
# other row: a new or rewritten one, one with no stored case, one on another preset, and one its known case doesn't
# catch, or catches by a load mark alone, which the log says. A miss is never the known case's to give.
KNOWN_BASE = "known_base.jsonl"
# Each case's seconds in this process's bases, by suite and preset, by which the quickest known case is taken.
CASE_SECONDS = {}

def keep_base(preset):
    # The base's suites as it built them, cloned before any row's edit, in a folder that `suite` reads as a tree.
    built, kept = (os.path.join(root, "build", preset, "bin") for root in (work, os.path.join(work, "build", "known-base")))
    shutil.rmtree(kept, ignore_errors=True)
    os.makedirs(kept)
    for name in os.listdir(built) if os.path.isdir(built) else []:
        if re.fullmatch(r"pyco-script-\w+-tests", name) and subprocess.run(["cp", "-c", os.path.join(built, name), kept], capture_output=True).returncode != 0:
            shutil.copy2(os.path.join(built, name), kept)

def passes_alone(suite_name, preset, case, growth):
    global work
    path, asked = os.path.join(scratch, KNOWN_BASE), [suite_name, preset, case]
    for line in open(path, encoding="utf-8") if os.path.exists(path) else []:
        if json.loads(line)["asked"] == asked:
            return json.loads(line)["passed"]
    tree, work = work, os.path.join(work, "build", "known-base")
    try:
        result = suite(suite_name, case, preset=preset, growth=growth)
    finally:
        work = tree
    passed = not caught(result) and " 1 cases, " in result and " 0 failed" in result
    with open(path, "a", encoding="utf-8") as file:
        file.write(json.dumps({"asked": asked, "passed": passed, "result": result}) + "\n")
    if not passed:
        say(f"KNOWN CASE NOT PASSED ON THE BASE: {case} (the {suite_name} suite, {preset}), so no catch rests on it: {result[:200]}")
    return passed

def known_first(entry, kind, preset, suite_name, previous, edit, among=None):
    growth = kind == "pass2@debug" # pass 2's kind; a row on another preset has that preset's name in it
    case = added_case.known(previous, edit, CASE_SECONDS.get((suite_name, preset), {}), among) if growth or kind.startswith("pass1@") else None
    if case is None:
        return None
    result = suite(suite_name, case, preset=preset, growth=growth, row_key=entry["key"])
    if not carry.caught(result) or carry.load_only(result):
        say(f"KNOWN CASE MISSED {entry['key']} ({kind}): caught at {previous['table']} by {case}, not now, so its suite runs whole: {result[:200]}")
        return None
    return f"{result} (its known case alone)" if passes_alone(suite_name, preset, case, growth) else None

def worker_self_test():
    import tempfile
    failures = []
    table = ["carry:/s/store.json", "from:x", "workers:3", "held:1", "alone", "rows:A1", "own:B1,B2", "recorded:/s/old"]
    if [argument for argument in passed_on(table) if argument.startswith(("own:", "recorded:"))] != ["own:B1,B2", "recorded:/s/old"]:
        failures.append(f"a worker must be given the own rows and the recorded table's tree: {passed_on(table)}")
    worker = ["worker:1/3"] + passed_on(table)
    if held_of(worker) != 1:
        failures.append(f"a worker of a table given held:1 reads held {held_of(worker)}")
    if "alone" not in worker or any(argument.startswith(("rows:", "workers:")) for argument in passed_on(table)):
        failures.append(f"passed on: {passed_on(table)}")
    if caught("NOT RUN: the harness failed in this row: PermissionError: FAIL x TIMED OUT") or not caught("FAIL x pyco-script-ir-tests: 1 failed"):
        failures.append("a row NOT RUN must never be a catch, and a FAIL must be one")
    # A suite's guard is ten times longer past the load, everything else it is launched with alike, and no other
    # command's changes.
    launched = _SUITE_LAUNCH + ["lldb", "--batch", "--", "/s/bin/pyco-script-ir-tests", "--case-times", "--seed=1"]
    if guarded_launch(launched, GUARD_LOAD) != (launched, False) or guarded_launch(["cmake", "--build", "x"], 60.0) != (["cmake", "--build", "x"], False) or \
       guarded_launch(launched, GUARD_LOAD + 1) != (launched[:3] + ["3000"] + launched[4:], True):
        failures.append(f"a suite's guard under load: {guarded_launch(launched, GUARD_LOAD + 1)}")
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
    # 06-2b: the generator's column takes the IR's builder's rows, its passes', codegen's and the VM's, on debug alone.
    column = {("pyco-script/src/ir/builder.cpp", "debug"): True, ("pyco-script/src/ir/passes.cpp", "debug"): True,
              ("pyco-script/src/codegen/structures.cpp", "debug"): True, ("pyco-script/src/vm/vm.cpp", "debug"): True,
              ("pyco-script/src/ir/ir_verifier.cpp", "debug"): False, ("pyco-script/src/ir/ir.cpp", "debug"): False,
              ("pyco-script/src/semantic/constants.cpp", "debug"): False, ("pyco-script/src/ir/builder.cpp", "sanitize"): False}
    for (path, preset), wanted in column.items():
        if in_generator_column(path, preset) != wanted:
            failures.append(f"the generator's column {'must' if wanted else 'must not'} take a row of {path} on {preset}")
    directory = tempfile.mkdtemp(prefix="reversions_self_test_")
    try:
        if held_waits(0, 1, directory) or not held_waits(1, 1, directory) or not held_waits(2, 1, directory):
            failures.append("without join files, worker 0 must run and workers 1 and 2 wait")
        open(os.path.join(directory, "join_1"), "w").close()
        if held_waits(1, 1, directory) or not held_waits(2, 1, directory):
            failures.append("join_1 must let worker 1 join, and worker 2 alone keep waiting")
        if any(held_waits(k, held_of(["worker:2/3"] + passed_on(["workers:3"])), directory) for k in range(3)):
            failures.append("a table given no held: must hold no worker")
    finally:
        shutil.rmtree(directory)
    # AQ97: a suite whose sample was caught as the rule asks keeps its carried rows; one caught otherwise, or with no
    # sample, sends them back; another kind of the same suite is its own group.
    lines = ["2026-11-05 10:00:00 [worker 1] FRAMEWORK CARRIED A1 (pass1@debug, the ir suite)\n",
             "2026-11-05 10:00:01 [worker 0] SAMPLED A2 (pass1@debug, the ir suite): drawn with seed 1 from the rows its last run caught; the framework alone differs\n",
             "2026-11-05 10:00:02 [worker 0] SAMPLE A2 (pass1@debug, the ir suite): caught as the rule asks\n",
             "2026-11-05 10:00:03 [worker 2] FRAMEWORK CARRIED B1 (pass1@debug, the semantic suite)\n",
             "2026-11-05 10:00:04 [worker 2] FRAMEWORK CARRIED B2 (pass1@debug, the semantic suite)\n",
             "2026-11-05 10:00:05 [worker 0] SAMPLE B3 (pass1@debug, the semantic suite): CAUGHT OTHERWISE than at t, so every row of the suite the framework rule carried reruns\n",
             "2026-11-05 10:00:06 [fuzz 0] FRAMEWORK CARRIED C1 (fuzz@sanitize, the spec suite)\n",
             "2026-11-05 10:00:07 ROW A3 an ir row (pass 1): CARRIED from t (alike in all but the framework's objects, by the rule of 2026-10-27): FAIL x\n"]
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
    # A lifted row: named, or by its reason, and no other; its verdict its catches', a miss no finding.
    asked = [[key for key, reason in (("A1", OF_THE_BUILD + "one compiler's inlining"), ("B1", "moot: of the build: no"), ("C1", "never caught")) if lifts(key, reason, lift)] for lift in ({"build"}, {"C1"}, {"build", "B1"}, set())]
    if asked != [["A1"], ["C1"], ["A1", "B1"], []]:
        failures.append(f"the retired rows `lift:` lifts: {asked}")
    verdicts = lifted_verdicts(["2026-12-26 18:00:00 [worker 0] ROW A1 marks taken out (pass 1): pyco-script-vm-tests: 109 cases, 9 checks, 0 failed\n", "2026-12-26 18:01:00 ROW A1 marks taken out (pass 2): FAIL a_case\n",
                                "2026-12-26 18:02:00 ROW B1 an option (on release): built; ctest x: 100% tests passed\n", "2026-12-26 18:03:00 ROW D1 another: FAIL a_case\n"], {"A1": "", "B1": "", "C1": ""})
    if [verdict.split(",")[0].split("; ")[0] for verdict in verdicts] != ["LIFTED A1: CAUGHT", "LIFTED B1: not caught", "LIFTED C1: no result"]:
        failures.append(f"what a table says of its lifted rows: {verdicts}")
    # The known case first: it counts only when it catches by a mark load can't make and passes alone on the base, asked
    # once a case, with the growth cases in only in pass 2; a row on another preset, and one with another edit, never ask
    # it.
    directory, ran, had = tempfile.mkdtemp(prefix="reversions_self_test_"), [], {name: globals().get(name) for name in ("suite", "say", "scratch", "work")}
    def stood_in(name, *cases, preset="debug", growth=True, fuzzing=False, row_key=None):
        base = work.endswith("known-base")
        ran.append(("base" if base else "row", *cases) + (("growth",) if growth else ()))
        fails = "breaks_everywhere" in cases if base else "misses" not in cases
        limit = " pyco-script-made-tests: case slow passed its time limit, so the run ends" if "slow" in cases else ""
        return f"FAIL {cases[0]}{limit} pyco-script-made-tests: 1 cases, 9 checks, 1 failed (1 s)" if fails else "pyco-script-made-tests: 1 cases, 9 checks, 0 failed (1 s)"
    try:
        globals().update(suite=stood_in, say=lambda line: ran.append(line.split(":")[0]), scratch=directory, work=directory)
        for what, case, kind, edit, wanted, log in (("a catch", "catches", "pass1@debug", "e", True, [("row", "catches"), ("base", "catches")]), ("its base asked once", "catches", "pass1@debug", "e", True, [("row", "catches")]),
                                                    ("a case that fails on the base", "breaks_everywhere", "pass1@debug", "e", False, [("row", "breaks_everywhere"), ("base", "breaks_everywhere"), "KNOWN CASE NOT PASSED ON THE BASE"]),
                                                    ("a miss", "misses", "pass1@debug", "e", False, [("row", "misses"), "KNOWN CASE MISSED R1 (pass1@debug)"]), ("a load mark", "slow", "pass1@debug", "e", False, [("row", "slow"), "KNOWN CASE MISSED R1 (pass1@debug)"]),
                                                    ("pass 2", "grows", "pass2@debug", "e", True, [("row", "grows", "growth"), ("base", "grows", "growth")]),
                                                    ("a miss in pass 2", "misses", "pass2@debug", "e", False, [("row", "misses", "growth"), "KNOWN CASE MISSED R1 (pass2@debug)"]),
                                                    ("another preset", "catches", "pass2@sanitize", "e", False, []), ("a rewritten edit", "catches", "pass1@debug", "f", False, [])):
            ran.clear()
            given = known_first({"key": "R1"}, kind, "debug", "made", {"edit": "e", "table": "t", "result": f"FAIL {case} pyco-script-made-tests: 9 cases, 1 failed (3 s)"}, edit)
            if (given is not None) != wanted or ran != log:
                failures.append(f"the known case first, {what}: {given!r}, having run {ran}, not {log}")
    finally:
        globals().update(had)
        shutil.rmtree(directory)
    # AQ218: `suites:` narrows the passes under `rows:` too; without it every named row is in them.
    had = {name: globals()[name] for name in ("only", "suites", "PASS_KEYS") if name in globals()}
    try:
        globals().update(only="rows:A1,B1", suites=["spec"], PASS_KEYS=None)
        if not in_passes({"key": "A1", "suite": "spec"}) or in_passes({"key": "B1", "suite": "semantic"}):
            failures.append("under suites:spec and rows:A1,B1, A1 of spec must be in the passes and B1 of semantic not")
        globals()["suites"] = None
        if not in_passes({"key": "B1", "suite": "semantic"}):
            failures.append("under rows: alone every named row is in the passes")
    finally:
        for name in ("only", "suites", "PASS_KEYS"):
            globals().pop(name, None)
        globals().update(had)
    # AQ222: the end line's waste from the workers' records, and a stopped phase's rows left.
    records = [{"key": "A1", "result": "CARRIED from t (alike; unbuilt): FAIL x", "seconds": 0.5, "held": True},
               {"key": "A2", "result": "CARRIED from t (alike): FAIL x", "seconds": 30.0, "held": True},
               {"key": "A3", "result": "FAIL x pyco-script-ir-tests: 1 failed (12 s)", "seconds": 12.0, "held": True},
               {"key": "A4", "result": "pyco-script-ir-tests: 0 failed (9 s)", "seconds": 9.0, "held": False},
               {"key": "A5", "result": "NOT RUN: the harness failed in this row: x", "seconds": 1.0, "held": True},
               {"key": "A6", "result": "pyco-script-ir-tests: 0 failed (3 s)"}]
    waste = _waste(records)
    if not waste.startswith("2 carried, 1 of them unbuilt, 1 built only to compare (30 s); 1 run whose result an earlier table held (12 s); load marks alone: none"):
        failures.append(f"the waste line: {waste}")
    if _rows_left(records, ["A1", "A3", "B1", "A6", "B2"]) != ["B1", "B2"]:
        failures.append(f"the rows left after a stopped phase: {_rows_left(records, ['A1', 'A3', 'B1', 'A6', 'B2'])}")
    # AQ230: a fresh start leaves none of an earlier table's results; a resume holds to the tree and the arguments; a
    # torn line is passed over, and a second resume keeps the first stopped run's rows.
    directory = tempfile.mkdtemp(prefix="reversions_self_test_")
    try:
        tree = os.path.join(directory, "tree")
        held = os.path.join(directory, "scratch")
        os.makedirs(tree)
        os.makedirs(held)
        rows_file = os.path.join(directory, "rows.py")
        for path, text in ((os.path.join(tree, "a.cpp"), "one"), (rows_file, "rows")):
            with open(path, "w", encoding="utf-8") as written:
                written.write(text)
        for name in ("fuzz_0.jsonl", "pass1_1.jsonl", "generator_2.jsonl", "pass1_stopped.jsonl"):
            with open(os.path.join(held, name), "w", encoding="utf-8") as written:
                written.write('{"key": "OLD", "result": "FAIL x"}\n')
        identity = _identity(tree, rows_file, [1])
        if _fresh_scratch(held, identity) != 4 or any(name.endswith(".jsonl") for name in os.listdir(held)):
            failures.append("a fresh start must remove the four result files an earlier table left")
        if not _resumable(held, identity) or _resumable(held, _identity(tree, rows_file, [2])):
            failures.append("a resume must be allowed on the same identity and refused on other arguments")
        with open(os.path.join(tree, "a.cpp"), "w", encoding="utf-8") as written:
            written.write("two")
        if _resumable(held, _identity(tree, rows_file, [1])):
            failures.append("a resume must be refused on another tree")
        with open(os.path.join(held, "pass1_stopped.jsonl"), "w", encoding="utf-8") as written:
            written.write('{"key": "A1", "result": "FAIL x"}\n')
        with open(os.path.join(held, "pass1_0.jsonl"), "w", encoding="utf-8") as written:
            written.write('{"key": "A2", "result": "FAIL y"}\n{"key": "A3", "res')
        stopped, torn = _stopped_records(held, "pass1")
        if sorted(record["key"] for record in stopped) != ["A1", "A2"] or torn != {"pass1_0.jsonl": 1} or _stopped_records(held, "pass1")[0] != stopped:
            failures.append(f"a resume's records: {stopped}, torn {torn}")
    finally:
        shutil.rmtree(directory)
    carried, sent = framework_groups(lines)
    # The recorded table's rule is read as the framework's is, and a drawn miss reruns what it carried of the miss's
    # suite and the undrawn rows, less the own rows the passes ran (the auditor, 2026-12-25).
    over = [f"2026-12-26 06:00:0{at} [worker 0] {text}\n" for at, text in enumerate((
        "RECORDED CARRIED A1 (pass1@debug, the ir suite)", "RECORDED RERUN A2 (pass1@debug, the ir suite): a cost row", "RECORDED CARRIED B1 (pass1@debug, the vm suite)",
        "ADDED CARRIED B2 (pass1@debug, the vm suite)", "SAMPLE A3 (pass1@debug, the ir suite): caught as the rule asks", "SAMPLE B3 (pass1@debug, the vm suite): CAUGHT OTHERWISE than at t"))]
    if framework_groups(over) != ({("pass1@debug", "ir"): ["A1"], ("pass1@debug", "vm"): ["B1", "B2"]}, {("pass1@debug", "vm"): ["B1", "B2"]}):
        failures.append(f"the recorded table's groups and the added case's: {framework_groups(over)}")
    drawn = draw_sent({("pass1@debug", "ir"): ["A4", "A5", "A1"], ("pass2@debug", "ir"): ["A6"]}, {"ir"}, {"A1", "A5", "A6"}, framework_groups(over)[0])
    if drawn != {("pass1@debug", "ir"): ["A4", "A1"]}:
        failures.append(f"a drawn miss among own and carried rows reruns {drawn}")
    if carried != {("pass1@debug", "ir"): ["A1"], ("pass1@debug", "semantic"): ["B1", "B2"], ("fuzz@sanitize", "spec"): ["C1"]} or sent != {("pass1@debug", "semantic"): ["B1", "B2"], ("fuzz@sanitize", "spec"): ["C1"]}:
        failures.append(f"the framework's groups: carried {carried}, sent back {sent}")
    # The milestone table's draw (005/11 R13): a suite of 12 rows, 2 of them cost rows, and one of 3; its 10 plain rows
    # drawn to 5, its cost rows and the small suite's every one; the same keys at a second call with the seed, other
    # keys with another; and a log where one drawn row of the large suite is not caught gives that suite's undrawn rows
    # to rerun, from pass 1, and nothing of the small suite.
    def no_column(entry):
        return False
    made = [{"key": f"S{index}", "suite": "large", "preset": "debug"} for index in range(1, 13)] + [{"key": f"T{index}", "suite": "small", "preset": "debug"} for index in range(1, 4)]
    costly = {"S11", "S12"}
    keys, columns, lines = draw_rows(made, 20261120, 5, costly, no_column, no_column)
    plain = sorted(key for key in keys if key.startswith("S") and key not in costly)
    # AQ368: a worker started for a drawn table (a planted start, `worker:1/3` and what passed_on gives it) reads the
    # draw from its own arguments, as the module reads DRAW, and draws the main's keys.
    started = ["worker:1/3"] + passed_on(["draw:5", "carry:/s/store.json", "workers:3"])
    worker_draw = next((int(argument[5:]) for argument in started if argument.startswith("draw:")), None)
    if worker_draw != 5 or draw_rows(made, 20261120, worker_draw or 0, costly, no_column, no_column)[0] != keys:
        failures.append(f"a worker of a drawn table must draw the main's keys: its arguments {started}")
    # AQ372: a column worker started for a drawn table runs its column's drawn rows alone. A planted column of twelve
    # verifier rows and twelve rows of the generator's column, the module's draw set as the main sets it, and each
    # worker's rows as its loop takes them.
    global COLUMN_DRAW
    held_draw = COLUMN_DRAW
    column_rows = [{"key": f"VC{index}", "path": "pyco-script/src/bytecode/bytecode_verifier.cpp", "preset": "sanitize", "suite": "spec"} for index in range(1, 13)]
    column_rows += [{"key": f"GC{index}", "path": "pyco-script/src/codegen/emission.cpp", "preset": "debug", "suite": "codegen"} for index in range(1, 13)]
    COLUMN_DRAW = draw_rows(column_rows, 20261120, 5, set(), verifier_row, generator_row)[1]
    for column, worker in (("the fuzz column", "fuzz"), ("the generator's column", "generator")):
        ran = {entry["key"] for entry in column_entries(column_rows, worker)}
        if ran != COLUMN_DRAW[column] or len(ran) != 5:
            failures.append(f"a worker of {column} in a drawn table must run its drawn rows alone: it ran {sorted(ran)}, drawn {sorted(COLUMN_DRAW[column])}")
    COLUMN_DRAW = None
    if len(column_entries(column_rows, "fuzz")) != 12 or len(column_entries(column_rows, "generator")) != 12:
        failures.append("a column's worker in a whole table must run every row of its column")
    COLUMN_DRAW = held_draw
    if len(plain) != 5 or not costly <= keys or not {"T1", "T2", "T3"} <= keys or not any(line.startswith("DRAWN the large suite: 5 of 10: ") for line in lines):
        failures.append(f"the draw's sizes: {sorted(keys)}; {lines}")
    if draw_rows(made, 20261120, 5, costly, no_column, no_column)[0] != keys:
        failures.append("the draw must give the same keys at a second call with the seed")
    others = [draw_rows(made, seed, 5, costly, no_column, no_column)[0] for seed in (1, 2, 3)]
    if all(other == keys for other in others):
        failures.append("the draw must give other keys with other seeds")
    log = [f"2026-11-20 20:00:00 [worker 0] ROW {key} a row (pass 1): FAIL x" for key in sorted(keys) if key != plain[0] and key not in costly]
    log += [f"2026-11-20 20:00:00 [worker 0] ROW {plain[0]} a row (pass 1): pyco-script-large-tests: 0 failed (3 s)", f"2026-11-20 20:00:00 [worker 0] ROW {plain[0]} a row (pass 2): pyco-script-large-tests: 0 failed (9 s)"]
    log += [f"2026-11-20 20:00:00 ROW {key} a cost row (pass 2): FAIL y" for key in sorted(costly)]
    misses, sent = drawn_misses(log, made, keys, columns, costly, no_column, no_column)
    undrawn = sorted(key for key in (entry["key"] for entry in made if entry["suite"] == "large") if key not in keys)
    if misses != [(plain[0], "the large suite")] or sent != {("pass1@debug", "large"): undrawn}:
        failures.append(f"a drawn miss must rerun its suite's undrawn rows alone: {misses}, {sent}")
    # AQ375 (a): a row caught on another preset, `(on release)`, is no miss.
    other = [{"key": "R1", "suite": "vm", "preset": "release"}, {"key": "R2", "suite": "vm", "preset": "release"}]
    misses, sent = drawn_misses(["2026-11-21 14:00:00 ROW R1 a release row (on release): FAIL a_case"], other, {"R1"}, {}, set(), no_column, no_column)
    if misses or sent:
        failures.append(f"a row caught on another preset is no miss: {misses}, {sent}")
    # AQ375 (b): a column draws only the passes' drawn rows of it, and its non-catch makes no miss.
    verifiers = [{"key": f"VC{index}", "suite": "bytecode", "preset": "debug"} for index in range(1, 13)]
    drawn, drawn_columns, _ = draw_rows(verifiers, 20261120, 5, set(), verifier_row, no_column)
    if drawn_columns["the fuzz column"] != drawn or drawn_columns["the generator's column"]:
        failures.append(f"a column must run the passes' drawn rows of it alone: {sorted(drawn_columns['the fuzz column'])}, drawn {sorted(drawn)}")
    column_log = [f"2026-11-21 14:00:00 [worker 0] ROW {key} a verifier row (pass 1): FAIL a_case" for key in sorted(drawn)]
    column_log += [f"2026-11-21 14:00:00 [fuzz 0] ROW {key} a verifier row (fuzz): pyco-script-spec-tests: 0 failed" for key in sorted(drawn)]
    misses, sent = drawn_misses(column_log, verifiers, drawn, drawn_columns, set(), verifier_row, no_column)
    if misses or sent:
        failures.append(f"a column's non-catch makes no miss: {misses}, {sent}")
    # `column:`: the generator's column is a part of the passes' drawn rows of it, the same in the main and in a worker
    # started for it; the passes, the fuzz column and what a drawn miss sends back are as they are without it.
    many = [{"key": f"GC{index}", "path": "pyco-script/src/codegen/emission.cpp", "preset": "debug", "suite": "codegen"} for index in range(1, 201)] + [dict(entry, path="x") for entry in verifiers]
    started = ["worker:1/3"] + passed_on(["draw:5", "column:5"])
    worker_cut = next((int(argument[7:]) for argument in started if argument.startswith("column:")), None)
    whole, whole_columns, _ = draw_rows(many, 20261120, 5, set(), verifier_row, generator_row)
    cut, cut_columns, cut_lines = draw_rows(many, 20261120, 5, set(), verifier_row, generator_row, worker_cut)
    part, held = cut_columns["the generator's column"], whole_columns["the generator's column"]
    if cut != whole or cut_columns["the fuzz column"] != whole_columns["the fuzz column"] or len(held) != 40 or len(part) != 8 or not part < held or part != draw_rows(many, 20261120, 5, set(), verifier_row, generator_row, 5)[1]["the generator's column"]:
        failures.append(f"a cut column must be a fifth of its drawn rows, the passes' draw as it was: {sorted(part)} of {sorted(held)}")
    if not any(line.startswith("DRAWN the generator's column: 8 of the 40 drawn rows it holds, cut by column:5: GC") for line in cut_lines):
        failures.append(f"a cut column's rows must be named: {cut_lines}")
    missed = min(part)
    cut_log = [f"2026-12-26 02:00:00 [worker 0] ROW {key} a row (pass 1): " + ("pyco-script-codegen-tests: 0 failed (3 s)" if key == missed else "FAIL a_case") for key in sorted(cut)] + [f"2026-12-26 02:00:00 ROW {missed} a row (pass 2): pyco-script-codegen-tests: 0 failed (9 s)"]
    sent_whole = drawn_misses(cut_log, many, cut, whole_columns, set(), verifier_row, generator_row)
    if drawn_misses(cut_log, many, cut, cut_columns, set(), verifier_row, generator_row) != sent_whole or sent_whole[0] != [(missed, "the codegen suite")] or len(sent_whole[1].get(("pass1@debug", "codegen"), [])) != 160:
        failures.append(f"a drawn miss must send back its suite's rows whatever the column's cut: {sent_whole}")
    # AQ375 (c): a missed row judged through a ctest entry reruns the undrawn rows that entry judges, not its suite's.
    judged = [{"key": "D1", "suite": "vm", "preset": "release", "ctest": "pyco-script-dispatch-check"}, {"key": "D2", "suite": "vm", "preset": "release", "ctest": "pyco-script-dispatch-check"},
              {"key": "P1", "suite": "vm", "preset": "release"}, {"key": "P2", "suite": "vm", "preset": "release"}]
    misses, sent = drawn_misses(["2026-11-21 14:00:00 ROW D1 a checked row (on release): built: the whole preset; ctest pyco-script-dispatch-check: 100% tests passed"], judged, {"D1", "P1"}, {}, set(), no_column, no_column)
    log_p1 = "2026-11-21 14:00:00 ROW P1 a plain row (on release): FAIL a_case"
    misses_p, sent_p = drawn_misses(["2026-11-21 14:00:00 ROW D1 a checked row (on release): built: the whole preset; ctest pyco-script-dispatch-check: 100% tests passed", log_p1], judged, {"D1", "P1"}, {}, set(), no_column, no_column)
    if misses_p != [("D1", "the vm suite")] or sent_p != {("pass1@release", "vm"): ["D2"]}:
        failures.append(f"a row judged through a ctest entry reruns that entry's undrawn rows alone: {misses_p}, {sent_p}")
    # The main's slot (006/05, 04-3's time account), on a planted gate: none is taken as a phase's workers end, one is
    # before the next build, and one alone while it is held; and what builds or runs outside `build` asks first.
    asked = []
    planted_gate = type("planted_gate", (), {"acquire": staticmethod(lambda what, *rest, **named: asked.append(("acquire", what)) or "claim"), "release": staticmethod(lambda claim: asked.append(("release", claim)))})
    done = type("done", (), {"poll": staticmethod(lambda: 0)})
    had = {name: globals().get(name) for name in ("gate", "say", "run", "WORKERS")}
    try:
        globals().update(gate=planted_gate, say=lambda line: None, WORKERS=1, run=lambda command: asked.append(("run", command[0])) or subprocess.CompletedProcess(command, 0, "", ""))
        wait_for([done])
        if asked:
            failures.append(f"a main whose workers ended takes no slot: {asked}")
        build()
        build()
        give_slot()
        if asked != [("acquire", "the table's main"), ("run", "cmake"), ("run", "cmake"), ("release", "claim")]:
            failures.append(f"a main with no slot takes one before its build, and one alone: {asked}")
    finally:
        CLAIM[0] = None
        globals().update(had)
    examples = "pyco-script-spec-tests: 566 examples: 498 passed, 0 pending (0 for the checker, 0 for a run), 0 failed, 68 listed"
    whole = examples + " pyco-script-spec-tests: 61 cases, 54844 checks, 0 failed (98 s)"
    for result, marked in ((examples + " (101 s)", True), ("CARRIED from 05-3 (alike in harness): " + examples + " (101 s)", True), (whole, False), ("CARRIED from 05-3 (alike in harness): " + whole, False),
                           ("FAIL a_case " + examples + " (101 s)", False), ("NOT RUN: the harness failed in this row: OSError: pyco-script-spec-tests: gone", False), ("BUILD FAILED, so the row is not shown: error: x", False)):
        if (UNFINISHED in told(result)) != marked or caught(told(result)) != caught(result):
            failures.append(f"a result {'ended before' if marked else 'with'} its cases' summary told wrongly: {told(result)}")
    defined = {node.name: node for node in ast.parse(open(os.path.abspath(__file__), encoding="utf-8").read()).body if isinstance(node, ast.FunctionDef)}
    for name in ("build", "ctest", "build_row"):
        calls = [node.func.id for node in ast.walk(defined[name]) if isinstance(node, ast.Call) and isinstance(node.func, ast.Name)]
        lines = {called: min(node.lineno for node in ast.walk(defined[name]) if isinstance(node, ast.Call) and getattr(node.func, "id", getattr(node.func, "attr", "")) == called) for called in ("slot_held", "run") if called in calls or name == "ctest"}
        if "slot_held" not in lines or lines["slot_held"] > lines["run"]:
            failures.append(f"{name} must hold a slot before it runs anything: {lines}")
    for failure in failures:
        print(f"reversions self-test: FAILED: {failure}")
    print("reversions self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

# Whether a row is in the passes; its options (`only`, `suites`, `PASS_KEYS`) are read below, after this file's
# self-test, which sets them itself.
def in_passes(entry):
    # Under `suites:` a row of another suite is not in the passes, whatever names it (AQ218); otherwise every named
    # row is, and without `rows:` the selection's rows.
    if suites is not None and entry["suite"] not in suites:
        return False
    if only is not None:
        return True
    return PASS_KEYS is None or entry["key"] in PASS_KEYS

# `reversions.py self-test`: the carry's decision on entries made for it (carry.py), the workers' options, the groups'
# kill and the pause file (processes.py), and the relink assertion (relink.py, AQ323: make's one-second times).
if sys.argv[1:] == ["self-test"]:
    sys.exit(carry.self_test() | recorded_only.self_test() | added_case.self_test() | worker_self_test() | processes.self_test() | (0 if relink.self_test() else 1))

source, scratch = sys.argv[1], sys.argv[2]
mode = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3].startswith(("worker:", "fuzz:", "generator:", "recorder:")) else "main"
only = next((argument for argument in sys.argv[3:] if argument.startswith("rows:")), None)
trial = "trial" in sys.argv[3:]
# `preflight`: the preflight alone, then the run ends: verify.sh's first check (004-01b: its gate built and ran debug
# for four minutes before a preflight that failed in a second).
preflight_only = "preflight" in sys.argv[3:]
# `resume` (AQ222): a table whose main process stopped goes on from its workers' entries: each phase's finished rows are
# those its workers wrote, on the same bytes, and the rows left run; a phase its workers finished stands as written.
resume = "resume" in sys.argv[3:]
# `nofuzz`: the fuzz column carries, the spec binary it runs unchanged since its last run.
nofuzz = "nofuzz" in sys.argv[3:]
# `nogenerator`: the generator's column carries, its binary and the column's rows unchanged since its last run.
nogenerator = "nogenerator" in sys.argv[3:]
# `alone`: the machine is this run's alone (the other sessions holding), so a catch by load marks alone is recorded in
# the store; otherwise such a catch is listed to rerun alone and not recorded (AQ78).
alone = "alone" in sys.argv[3:]
# `suites:<names>`: the passes run only those suites' rows, under `rows:` too (AQ218: before 005-06-3d's cut it
# narrowed nothing beside `rows:`), the sanitize rows NM7s and C6s run only when their suite is named, and the build
# rows carry; the column still runs every verifier row, since it runs the spec binary.
suites = next((argument[7:].split(",") for argument in sys.argv[3:] if argument.startswith("suites:")), None)

# The carry's options, as the usage above says; `carry:` and `from:` go to every worker too.
carry_path = next((argument[6:] for argument in sys.argv[3:] if argument.startswith("carry:")), None)
PREVIOUS = carry.load(carry_path) if carry_path else None
BUILT_FROM = next((argument[5:] for argument in sys.argv[3:] if argument.startswith("from:")), "unnamed")
store_path = next((argument[6:] for argument in sys.argv[3:] if argument.startswith("store:")), None)
record_from = next((argument[7:] for argument in sys.argv[3:] if argument.startswith("record:")), None)
against = next((argument[8:] for argument in sys.argv[3:] if argument.startswith("against:")), None)
PASSED_ON = passed_on(sys.argv[3:])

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

# `draw:<n>` (CLAUDE.md, the user's amendment of 2026-11-20, evening; 005/11 R13): a milestone's table drawn, not
# whole. For each suite, a 1/n of its rows rounded up, at least DRAW_LEAST, every row of a suite of DRAW_LEAST or fewer;
# its cost rows drawn the same way, apart, for pass 2; the fuzz column and the generator's column each drawn as one
# suite. Each draw is the table's seed's, by its group's name, the same in every process. The log names the rows drawn
# (`DRAWN <group>: k of n: <keys>`); a drawn row no run caught is a finding and reruns its group (draw_reruns). The
# build rows run whole, being no suite's.
DRAW = next((int(argument[5:]) for argument in sys.argv[3:] if argument.startswith("draw:")), None)
if DRAW is None and any(argument.startswith("own:") for argument in sys.argv[3:]):
    sys.exit("own: puts the stage's own rows beside a draw, so it needs draw:<n>; rows: names rows alone")
COLUMN_CUT = next((int(argument[7:]) for argument in sys.argv[3:] if argument.startswith("column:")), None)
if COLUMN_CUT is not None and (DRAW is None or COLUMN_CUT < 1):
    sys.exit("column:<m> cuts a drawn table's generator's column to a 1/m, so it needs draw:<n> and an m of 1 or more")
OWN = {key for argument in sys.argv[3:] if argument.startswith("own:") for key in argument[4:].split(",") if key}
# `lift:<keys>`, and the rows it lifted with the reasons they were retired for, filled by define_rows.
LIFT = {key for argument in sys.argv[3:] if argument.startswith("lift:") for key in argument[5:].split(",") if key}
LIFTED = {}

# The recorded table's rule (the usage above): what recorded_only.py held of the two trees, which the main leaves in the
# scratch directory for its workers, and the rows this process runs as samples of it.
RECORDED_FROM = next((argument[9:] for argument in sys.argv[3:] if argument.startswith("recorded:")), None)
RESTATES = next((argument[9:] for argument in sys.argv[3:] if argument.startswith("restates:")), None)
RECORDED_SAMPLES = set()
_RULE = []

def recorded_rule():
    if RECORDED_FROM is not None and not _RULE:
        _RULE.append(json.load(open(os.path.join(scratch, "recorded.json"), encoding="utf-8")))
    return _RULE[0] if _RULE else None

def hold_recorded():
    try:
        rule = recorded_only.held(os.path.abspath(RECORDED_FROM), os.path.abspath(source), RESTATES)
    except recorded_only.Refused as why:
        say(f"the recorded table's rule is refused, so the table does not start: {why}")
        say("RUN ENDED")
        sys.exit(1)
    rule["cases"] = recorded_only.cases_of(os.path.abspath(RECORDED_FROM), rule["recorded"])
    with open(os.path.join(scratch, "recorded.json"), "w", encoding="utf-8") as file:
        json.dump(rule, file)
    say(f"the recorded table's rule holds: the store's rows ran on {RECORDED_FROM}, and only what a recording writes differs here: {', '.join(rule['recorded'])}; aside, read by no build of a suite: {', '.join(rule['aside']) or 'nothing'}")

BUILD_ROWS = ["RU5", "EVL", "DFL", "LAY1", "COL1", "MEM1", "BR4", "DT1", "LAY2", "BR5", "BR6", "FZN1", "FZC1", "BNS1", "DN1", "DN2", "MC1",
              "ON1", "ON2", "ON3", "ON4", "ON5", "ON6", "ON7", "OL1", "OL2", "OL3", "OL4", "RZB1", "TLB1", "FPR1", "FPR2", "NM7s", "C6s"]

# Whether a build row, or a sanitize row run beside them (NM7s, C6s), runs: named in `rows:`, or in a selection's
# `build_rows`, or every one in a full table.
def build_row_runs(key):
    if only is not None:
        return key in only[5:].split(",")
    if SELECTION is not None:
        return key in SELECTION.get("build_rows", [])
    # `suites:` runs the sanitize row of a suite it names; the build rows carry under it, libpyco_script.a unchanged.
    return suites is None or (key == "NM7s" and "ir" in suites) or (key == "C6s" and "core" in suites)
# `workers:<n>`: how many worker processes a pass, a column or record mode runs, 3 unless given: each builds at -j 4
# and counts as one heavy run under the machine's shared count (CLAUDE.md, the amendment of 2026-11-03).
WORKERS = workers_of(sys.argv[3:])
# `held:<j>` (AQ84): of the WORKERS, those from j on start held, each joining a pass or a column only once the file
# `join_<k>` is in the scratch directory, made by hand on the other projects' word that a slot is free (`touch`), and
# then as `joined` lets it; a held worker that never joins writes an empty result. The main reads each worker's file
# that exists, so a resume with more workers than pass 1 had reads the files pass 1 left.
HELD = held_of(sys.argv[3:])
# The scratch directory made before its log opens, so a fresh one is no FileNotFoundError (AQ70).
os.makedirs(scratch, exist_ok=True)
log_path = os.path.join(scratch, "reversions.log")
log_fd = os.open(log_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND | (os.O_TRUNC if mode == "main" and not resume else 0), 0o644)
who = "" if mode == "main" else f"[{mode.split(':')[0]} {mode.split(':')[1].split('/')[0]}] "

# Each line timestamped, and written whole in one write to the one log every process appends to.
def say(line):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + who + line
    print(line, flush=True)
    os.write(log_fd, (line + "\n").encode())

# Up to WORKERS workers share a pass or a column while the machine's memory pressure is normal (design §10; CLAUDE.md,
# the second amendment of 2026-11-03). Each joins through the gate, which holds it until pyco-script has a slot, the
# level is 1 and swap has not grown since a reading a minute old; a worker past 0 gives up once no row is left. Before
# each row a worker past 0 waits while the level is not 1, each wait said. The rows are claimed one at a time, so a
# worker that waits leaves its rows to the others, and stops waiting once none is left.
def _pressure():
    level = subprocess.run(["sysctl", "-n", "kern.memorystatus_vm_pressure_level"], capture_output=True, text=True).stdout.strip()
    used = re.search(r"used = ([0-9.]+)M", subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout)
    return level, float(used.group(1)) if used else 0.0

def _claims(phase):
    return os.path.join(scratch, f"claims_{phase}")

def claimed(phase, key):
    os.makedirs(_claims(phase), exist_ok=True)
    try:
        os.close(os.open(os.path.join(_claims(phase), key), os.O_CREAT | os.O_EXCL | os.O_WRONLY))
        return True
    except FileExistsError:
        return False

def _left(phase, keys):
    return any(not os.path.exists(os.path.join(_claims(phase), key)) for key in keys)

def joined(k, phase, keys):
    # Whether worker k may take rows now: once the gate gives it a slot, or never, for a worker past 0, when the others
    # have claimed every row. A held worker (AQ84) waits first for its join file, said once.
    if k >= HELD:
        said = False
        while _left(phase, keys) and held_waits(k, HELD, scratch):
            if not said:
                say(f"held: joins once join_{k} is made")
                said = True
            time.sleep(30)
        if not _left(phase, keys):
            return False
        say(f"join_{k} is made")
    return take_slot(f"table worker {k} ({phase})", stop=None if k == 0 else lambda: not _left(phase, keys))

def steady(k, phase, keys):
    # Before a row: every worker waits while the pause file is there (AQ109); then worker 0 goes on, and another waits
    # while the level is not 1, or until no row is left.
    processes.wait_while_paused(scratch, say)
    waited = 0
    while k != 0 and _left(phase, keys):
        level, used = _pressure()
        if level == "1":
            if waited:
                say(f"goes on: pressure level 1, swap {used:.0f} MB, after {waited * 30} s")
            return True
        if waited % 10 == 0:
            say(f"waits before its next row: pressure level {level}, swap {used:.0f} MB")
        waited += 1
        time.sleep(30)
    return k == 0 or _left(phase, keys)

# Rows a growth case catches, by the cost each puts back: pass 2 runs each of them whatever pass 1 found.
COST = {"N4", "N5", "N6", "N7", "N9", "N10", "N11", "N12", "N13", "N14", "N15", "N16", "N17", "N18", "N31", "N32", "V6", "V7", "CF8", "EM12", "DV11", "GR2", "KV1", "KG1", "CNZ1"}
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
# Both as this file gives them, before any rows file adds to them: define_rows starts from these each time (AQ102).
RETIRED_BASE, WITHDRAWN_BASE = dict(RETIRED), dict(WITHDRAWN)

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

# What the carry over a recorded table asks of an entry (recorded_only.py), which neither the judging nor the comparison
# reads: the digest of the tree its row ran on (`tree`, AQ668), and each line of its whole output that names a charge or
# a step count and that the base's run of the suite, in the same process, didn't print (`charged`, AQ669; left out when
# no run's output was held, which is no clean output).
CHARGED = {}
CHARGED_BY_BASE = {}
_TREE = []

def ran_on():
    if not _TREE:
        _TREE.append(recorded_only.tree_digest(source))
    return _TREE[0]

def keep_charged(name, stdout, row_key, growth, preset):
    lines = recorded_only.charged_lines(stdout)
    if row_key is None:
        CHARGED_BY_BASE[(name, preset, growth)] = lines
    else:
        printed = set(CHARGED_BY_BASE.get((name, preset, growth), ()))
        CHARGED[row_key] = [line for line in lines if line not in printed]

# Each case's time of a suite run, from its --case-times lines, for the run's row (None for a base) and pass.
def record_times(name, stdout, row_key, growth, preset):
    keep_charged(name, stdout, row_key, growth, preset)
    if TIMES is None:
        return
    for line in stdout.split("\n"):
        found = re.match(rf"^pyco-script-{name}-tests: case (\S+) took ([0-9.]+) s", line)
        if found:
            if row_key is None:
                CASE_SECONDS.setdefault((name, preset), {})[found.group(1)] = float(found.group(2))
            TIMES.write(json.dumps({"who": who.strip(), "row": row_key, "suite": name, "preset": preset, "growth": growth, "case": found.group(1), "seconds": float(found.group(2))}) + "\n")
    TIMES.flush()

class _GuardedLaunch(subprocess.Popen):
    def __init__(self, command, *rest, **named):
        command, self.longer = guarded_launch(command, os.getloadavg()[0])
        super().__init__(command, *rest, **named)
    def communicate(self, input=None, timeout=None):
        return super().communicate(input, 3300 if self.longer and timeout is not None else timeout)

subprocess.Popen = _GuardedLaunch

# A suite's command line past its binary, which the carry records as the run's arguments.
def suite_arguments(growth=True, fuzzing=False, arguments=()):
    return ([] if growth else ["--without-growth"]) + ([] if fuzzing else ["--case-times"]) + [f"--seed={SEED}", *arguments]

def suite(name, *arguments, preset="debug", growth=True, fuzzing=False, row_key=None):
    binary = os.path.join(work, f"build/{preset}/bin/pyco-script-{name}-tests")
    command = ["perl", "-e", "alarm shift; exec @ARGV", "300", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 4", "-k", "process kill", "-k", "quit", "--", binary, *suite_arguments(growth, fuzzing, arguments)]
    started = time.time()
    # In the carry's fixed environment, which every entry records, never the harness's own (AQ72's ruling 3b).
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace", stdin=subprocess.DEVNULL, start_new_session=True, env=carry.ENVIRONMENT)
    try:
        stdout, stderr = process.communicate(timeout=330)
    except subprocess.TimeoutExpired:
        processes.kill_group(process.pid, signal.SIGKILL)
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
    # A growth case's ratios (the auditor's, at 01-2b's pass 2): each `not linear` line whole, and the run's highest
    # `grew ... times` line, so a catch shows by how much, and a pass its noise floor. Text only: caught() reads them as
    # it read the result without them.
    summary += carry.growth_lines(lines)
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

# Pass 2 shares the machine (CLAUDE.md, the second amendment of 2026-11-03): its catches are judged by the floor rule,
# its base's highest growth ratio in each suite, so it waits for no quiet machine (the auditor's cut at 01-3); each
# line gives the load it ran under.
def load_shown():
    return f" (load average {os.getloadavg()[0]:.1f})"


# ctest's entries matching `pattern` in the worker's tree, on `preset`: the names of those that failed, or that all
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

# ---- the carry (carry.py) ----
_TOOLS = None
TABLE = os.path.abspath(scratch)

def _tools():
    global _TOOLS
    if _TOOLS is None:
        _TOOLS = carry.toolchain()
    return _TOOLS

def _record(entry, result, table, built_from):
    # This process's entries, a line each, into a file of its own, which the main merges at the end.
    name = re.sub(r"[^a-z0-9]+", "_", mode.lower())
    with open(os.path.join(scratch, f"carry_{name}.jsonl"), "a", encoding="utf-8") as file:
        file.write(json.dumps(dict(entry, result=result, table=table, built_from=built_from)) + "\n")

# The base of each preset this process built, as built, before any row (build_skip.py's snapshot, design §9): what a
# row's skip is judged against, since a built row leaves its objects in the build directory until the next build.
BASES = {}
# What the added case's rule reads of each base, made with it (added_case.py), and the rows this process runs as its
# samples.
SUITES_READ = {}
ADDED_SAMPLES = set()

def snapshot(preset):
    try:
        BASES[preset] = build_skip.snapshot(os.path.join(work, "build", preset), _tools())
        SUITES_READ[preset] = added_case.Suites(BASES[preset], os.path.abspath(source))
        keep_base(preset)
    except (build_skip.Unknown, carry.Uncomparable) as why:
        BASES.pop(preset, None)
        SUITES_READ.pop(preset, None)
        say(f"no snapshot of {preset}'s base, so its rows build: {why}")

def _alone_of(previous, by_code=False):
    # A stored entry's `alone` flag, and where it came from, kept when it carries (AQ78), and what the recorded table's
    # rule reads, the tree by the rule it carries by (recorded_only.py's `kept`).
    return dict({field: previous[field] for field in ("alone", "alone_from") if field in previous}, **recorded_only.kept(previous, ran_on() if by_code else None))

# What an entry holds for the added case's rule: made from the tree that ran it, or that its catch carries on to by the
# code rule; by the added case's own rule, the cases that are the same, since no other is shown to catch it here; by any
# other, what it held.
def _suite_of(previous, kind, preset, suite_name, by):
    if by == "code" and preset in SUITES_READ:
        return added_case.made(kind, suite_name, previous["result"], SUITES_READ[preset].of(suite_name))
    if "suite" not in previous:
        return {}
    return {"suite": dict(previous["suite"], cases=added_case.same(previous, SUITES_READ[preset].of(suite_name))) if by == "added" else previous["suite"]}

def _alone_said(previous):
    return "; recorded alone" if previous.get("alone") else ""

# The framework rule of 2026-10-27 within the code carry (AQ97). A row whose objects differ from its last run's in the
# framework's alone (carry.framework_only) carries, unless its edit is in the framework or it is its suite's sample:
# one row of each suite and kind, drawn with the table's seed from those whose last result of that kind was a catch,
# the same in every process. A sample caught by other cases than at its last run, or not caught, reruns every row of
# its suite that the rule carried (framework_reruns, in the main, after the passes), each then in FORCED. The runner
# suite and ctest's framework entries run in every base, which must pass before any row runs.
FORCED = set()
_SAMPLES = {}

def _edits_framework(entry):
    return any(path.startswith("tests/test/") for path in [entry["path"]] + [edit[0] for edit in entry.get("also", [])])

def framework_sample(kind, suite_name):
    if (kind, suite_name) not in _SAMPLES:
        whole = kind.startswith(("fuzz@", "generator@"))  # a column runs one suite
        keys = sorted(entry["key"] for entry in ROWS if (whole or entry["suite"] == suite_name) and PREVIOUS is not None and (entry["key"], kind) in PREVIOUS and caught(PREVIOUS[(entry["key"], kind)]["result"]))
        _SAMPLES[(kind, suite_name)] = random.Random(f"{SEED} {kind} {suite_name}").choice(keys) if keys else None
    return _SAMPLES[(kind, suite_name)]

# The one row of a suite and kind that runs for those the recorded table's rule carries, drawn with the table's seed,
# the same in every process.
_RECORDED_SAMPLES = {}

def recorded_sample(kind, suite_name):
    if (kind, suite_name) not in _RECORDED_SAMPLES:
        rule = recorded_rule()
        keys = sorted(entry["key"] for entry in ROWS if entry["suite"] == suite_name and kind.endswith(f"@{entry['preset']}") and in_passes(entry) and not entry.get("ctest") and (entry["key"], kind) in PREVIOUS
                      and recorded_only.rests(entry, kind, PREVIOUS[(entry["key"], kind)], COST, rule) is None)
        _RECORDED_SAMPLES[(kind, suite_name)] = random.Random(f"{SEED} recorded {kind} {suite_name}").choice(keys) if keys else None
    return _RECORDED_SAMPLES[(kind, suite_name)]

# The one row of a suite and kind that runs for those the added case's rule carries, drawn with the table's seed from
# the rows it would carry, the same in every process.
_ADDED_DRAWN = {}

def added_sample(kind, preset, suite_name, arguments):
    if (kind, suite_name) not in _ADDED_DRAWN:
        keys = []
        for entry in ROWS:
            previous = PREVIOUS.get((entry["key"], kind))
            if entry["suite"] == suite_name and entry["preset"] == preset and in_passes(entry) and not entry.get("ctest") and previous is not None and added_case.rests(entry, kind, previous, SUITES_READ[preset].of(suite_name)) is None:
                alike, _, over, _ = _unbuilt(entry, kind, preset, suite_name, arguments, previous)
                keys += [entry["key"]] if alike and over else []
        _ADDED_DRAWN[(kind, suite_name)] = random.Random(f"{SEED} added {kind} {suite_name}").choice(sorted(keys)) if keys else None
    return _ADDED_DRAWN[(kind, suite_name)]

# Whether the store's entry stands for the row on this base, unbuilt: (whether, why, the objects that differ by the files
# a rule allows alone, the entry made of this tree). The files are a recording's, or else the suite's own folder's.
def _unbuilt(entry, kind, preset, suite_name, arguments, previous):
    base, binary, rule = BASES[preset], f"pyco-script-{suite_name}-tests", recorded_rule()
    allowed = rule["recorded"] if rule else added_case.folder_files(base["source"], suite_name) if "suite" in previous else ()
    alike, why, over = build_skip.unbuilt_over(previous, entry, base, binary, allowed)
    if not alike:
        return False, why, over, None
    objects = sorted(item for item, users in base["linked"].items() if binary in users)
    try:
        current = {"key": entry["key"], "kind": kind, "harness": carry.harness_digest(), "edit": carry.edit_digest(entry, FLAG), "seed": SEED, "arguments": list(arguments), "environment": carry.ENVIRONMENT,
                   "toolchain": _tools(), "link": base["links"].get(binary), "objects": previous["objects"], "build": previous["build"]}
        current = carry.key_inputs(current, previous, base["build"], work, objects)
    except carry.Uncomparable as found:
        return False, str(found), over, None
    alike, why = carry.decide(previous, current)
    return alike, why, over, current

def unbuilt_run(entry, kind, preset, suite_name, arguments):
    # The row carried without its build or its edit, when the store's entry has a build record that the base's
    # snapshot shows unchanged and every other field is alike (design §9); otherwise None, and the row builds, its line
    # BUILT saying why when the store held it. A row a rule's sample sent back (FORCED) always builds.
    previous = PREVIOUS.get((entry["key"], kind)) if PREVIOUS is not None else None
    if previous is None or preset not in BASES or (entry["key"], kind) in FORCED:
        return None
    alike, why, over, current = _unbuilt(entry, kind, preset, suite_name, arguments, previous)
    if not alike:
        say(f"BUILT {entry['key']} ({kind}): {why}")
        return None
    by = "code"
    if over:
        # A rule's carry: the same binary but for what compiles from the files it allows.
        place = f"{entry['key']} ({kind}, the {suite_name} suite)"
        by = "recorded" if recorded_rule() else "added"
        resting = recorded_only.rests(entry, kind, previous, COST, recorded_rule()) if by == "recorded" else added_case.rests(entry, kind, previous, SUITES_READ[preset].of(suite_name))
        if resting:
            say(f"{by.upper()} RERUN {place}: {resting}")
            return None
        if (recorded_sample(kind, suite_name) if by == "recorded" else added_sample(kind, preset, suite_name, arguments)) == entry["key"]:
            (RECORDED_SAMPLES if by == "recorded" else ADDED_SAMPLES).add((entry["key"], kind))
            return None
        say(f"{by.upper()} CARRIED {place}")
        why += f", but for {len(over)} objects " + ("by the recorded figures alone" if by == "recorded" else "of its suite's own, a case that caught it the same")
    _record(dict(current, **_alone_of(previous, by_code=not over), **_suite_of(previous, kind, preset, suite_name, by)), previous["result"], previous["table"], previous["built_from"])
    return f"CARRIED from {previous['table']} ({why}; unbuilt{_alone_said(previous)}): {previous['result']}"

def carried_run(entry, kind, preset, suite_name, arguments, running, originals=None):
    # The row built, its entry made from this tree's build; its stored result when the store's entry is alike in
    # every field, else `running()`'s. Either way its entry is recorded, with its build record (build_skip.py) when the
    # base's snapshot and the edited files' bytes before the edit (`originals`) give one.
    previous = PREVIOUS.get((entry["key"], kind)) if PREVIOUS is not None else None
    try:
        current = carry.make_entry(entry, kind, FLAG, SEED, arguments, os.path.join(work, "build", preset), work, f"pyco-script-{suite_name}-tests", _tools(), previous)
    except carry.Uncomparable as why:
        # Nothing may carry on it, nor be recorded for it: the row runs.
        say(f"RERUN {entry['key']} ({kind}): {why}")
        return running()
    if originals is not None and preset in BASES:
        try:
            current["build"] = build_skip.record(entry, BASES[preset], {path: text.encode() for path, text in originals.items()}, f"pyco-script-{suite_name}-tests")
        except build_skip.Unknown as why:
            say(f"no build record for {entry['key']} ({kind}), so its next table builds it: {why}")
    alike, why = carry.decide(previous, current) if PREVIOUS is not None else (False, None)
    if alike:
        _record(dict(current, **_alone_of(previous, by_code=True), **_suite_of(previous, kind, preset, suite_name, "code")), previous["result"], previous["table"], previous["built_from"])
        return f"CARRIED from {previous['table']} ({why}{_alone_said(previous)}): {previous['result']}"
    # The framework rule (AQ97, above): carried, or this suite's sample, run and held to its last catch.
    sampled = None
    if (entry["key"], kind) in RECORDED_SAMPLES | ADDED_SAMPLES and (entry["key"], kind) not in FORCED:
        sampled = True
        say(f"SAMPLED {entry['key']} ({kind}, the {suite_name} suite): drawn with seed {SEED} from the rows the " + ("recorded table's" if (entry["key"], kind) in RECORDED_SAMPLES else "added case's") + " rule carries")
    elif previous is not None and (entry["key"], kind) not in FORCED and carry.framework_differs(previous, current):
        framework = carry.framework_only(previous, current) and not _edits_framework(entry)
        if framework_sample(kind, suite_name) == entry["key"]:
            sampled = framework
            say(f"SAMPLED {entry['key']} ({kind}, the {suite_name} suite): drawn with seed {SEED} from the rows its last run caught; " + ("the framework alone differs" if framework else f"it reruns for its code too ({why})"))
        elif framework:
            say(f"FRAMEWORK CARRIED {entry['key']} ({kind}, the {suite_name} suite)")
            _record(dict(current, **dict(_alone_of(previous), framework=True), **_suite_of(previous, kind, preset, suite_name, "framework")), previous["result"], previous["table"], previous["built_from"])
            return f"CARRIED from {previous['table']} (alike in all but the framework's objects, by the rule of 2026-10-27{_alone_said(previous)}): {previous['result']}"
    if why:
        say(f"RERUN {entry['key']} ({kind}): {why}")
    # What the run reads, recorded beside its binary (AQ95): the store keys its next run on it.
    record = os.path.join(work, "build", preset, "bin", f"pyco-script-{suite_name}-tests.inputs")
    if os.path.exists(record):
        os.remove(record)
    CHARGED.pop(entry["key"], None)
    added = (entry["key"], kind) in ADDED_SAMPLES
    known = known_first(entry, kind, preset, suite_name, previous, current["edit"], added_case.same(previous, SUITES_READ[preset].of(suite_name)) if added else None)
    result = known or running()
    try:
        current = carry.inputs_read(current, record, os.path.join(work, "build", preset), work)
    except carry.Uncomparable as found:
        say(f"NOT RECORDED {entry['key']} ({kind}): {found}")
        return result
    if sampled is not None:
        # A sample alike but for the framework is held to its last catch's cases; one that reran for its code too, to
        # being caught; one of the added case's rule, to each case that is what it was, since a new one may catch it too.
        # Caught by its known case, it is the same catch.
        if known:
            held = True
        elif added:
            held = set(added_case.same(previous, SUITES_READ[preset].of(suite_name))) <= set(added_case.catchers(result))
        else:
            held = carry.catching(result) == carry.catching(previous["result"]) if sampled else caught(result)
        say(f"SAMPLE {entry['key']} ({kind}, the {suite_name} suite): " + ("caught as the rule asks" if held else f"CAUGHT OTHERWISE than at {previous['table']}, so every row of the suite it stands for reruns"))
    if carry.recordable(result, alone):
        _record(dict(current, tree=ran_on(), **({"charged": CHARGED[entry["key"]]} if entry["key"] in CHARGED else {}), **({"alone": True} if alone else {}), **(added_case.made(kind, suite_name, result, SUITES_READ[preset].of(suite_name)) if preset in SUITES_READ else {})), result, TABLE, BUILT_FROM)
    else:
        say(f"NOT RECORDED {entry['key']} ({kind}): a catch by load marks alone, to rerun alone (AQ78)")
    return result

def merge_store():
    # Every process's entries into carry.json, one per key and kind, the last recorded standing; copied to store:.
    entries = {}
    # The main's file last, so a row it reran after the workers' (framework_reruns) stands.
    for name in sorted(os.listdir(scratch), key=lambda name: (name == "carry_main.jsonl", name)):
        if name.startswith("carry_") and name.endswith(".jsonl"):
            for line in open(os.path.join(scratch, name), encoding="utf-8"):
                entry = json.loads(line)
                entries[(entry["key"], entry["kind"])] = entry
    path = os.path.join(scratch, "carry.json")
    json.dump({"table": TABLE, "built_from": BUILT_FROM, "entries": [entries[key] for key in sorted(entries)]}, open(path, "w", encoding="utf-8"))
    if store_path:
        os.makedirs(os.path.dirname(os.path.abspath(store_path)), exist_ok=True)
        shutil.copyfile(path, store_path)
    carried = sum(1 for entry in entries.values() if entry["table"] != TABLE)
    say(f"the carry's store: {len(entries)} entries, {carried} of them carried from an earlier table, {path}" + (f", copied to {store_path}" if store_path else ""))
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
    # A row's key is no build row's (AQ127: 04-1's OL1 was 004/01's build row OL1 too, and both ran in 04-2c's table).
    if key in BUILD_ROWS:
        raise SystemExit(f"row {key} defined twice: {name!r} and the build row {key}")
    path = RENAMED.get(path, path)
    also = [(RENAMED.get(edit[0], edit[0]),) + tuple(edit[1:]) for edit in also]
    if key in RETIRED and not lifts(key, RETIRED[key], LIFT):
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
# Restores the row's file whatever ends the process: SIGTERM leaves through the row's `finally`, and a second one is
# ignored, so the restore it is in finishes (003-06-2's stopped run left one worker tree's row edited).
def _stopped(number, frame):
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    raise SystemExit(1)

signal.signal(signal.SIGTERM, _stopped)

# A row's run of its suite, what its stored result is the text of (AQ79: named, so carry.JUDGING holds it).
def row_running(entry, growth):
    return lambda: suite(entry["suite"], preset=entry["preset"], growth=growth, row_key=entry["key"])

def run_row(entry, growth):
    # Carried unbuilt when the store and the base's snapshot allow it (design §9); a ctest row always runs.
    kind = f"{'pass2' if growth else 'pass1'}@{entry['preset']}"
    if not entry.get("ctest"):
        shown = unbuilt_run(entry, kind, entry["preset"], entry["suite"], suite_arguments(growth))
        if shown:
            return told(shown)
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
        return told(carried_run(entry, kind, entry["preset"], entry["suite"], suite_arguments(growth), row_running(entry, growth), originals))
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
        snapshot(entry["preset"])
        # A row judged by ctest is held to its entries' base alone (run_row runs no suite for it).
        shown = None if entry.get("ctest") else suite(entry["suite"], preset=entry["preset"], growth=growth)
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

def prepare(tree, debug=True):
    global work
    work = tree
    # By content, and with no times kept, so a file a stopped row left edited comes back newer than its object.
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    if not debug:
        return None
    run(["cmake", "--preset", "debug"])
    return build()

SUITES = ("runner", "core", "source", "diagnostics", "syntax", "semantic", "ir", "bytecode", "codegen", "spec", "vm", "api", "generator", "benchmark", "fuzzer")

# A base's suite carried from an earlier base in this scratch directory (the auditor's ruling of 2026-12-24): a base is
# the tree's own code, so a table begun again, one suite of its base ended by the machine's load, runs that suite and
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
        CHARGED_BY_BASE[(name, "debug", False)] = previous.get("charged", [])
        return f"CARRIED from the base of {previous['at']}: {previous['result']}"
    shown = suite(name, growth=False)
    if not caught(shown) and re.search(r"cases, \d+ checks, 0 failed", shown):
        try:
            made = carry.inputs_read(base_entry(name), os.path.join(work, "build", "debug", "bin", f"pyco-script-{name}-tests.inputs"), os.path.join(work, "build", "debug"), work)
        except carry.Uncomparable as why:
            say(f"the base's {name} suite is not recorded: {why}")
        else:
            with open(os.path.join(scratch, BASE_STORE), "a", encoding="utf-8") as kept:
                kept.write(json.dumps(dict(made, result=shown, at=time.strftime("%Y-%m-%d %H:%M:%S"), charged=CHARGED_BY_BASE.get((name, "debug", False), []))) + "\n")
    return shown

# The base: every suite, or those named (pass 2's, its rows' alone, AQ149; pass 1's too, AQ257), and ctest's entries
# unless left out, so a ctest row's catch is its edit's; `pattern` narrows them (pass 1's framework entries).
def base(growth, names=SUITES, with_ctest=True, pattern="."):
    shown = " | ".join(base_suite(name, growth) for name in SUITES if name in names)
    return shown + (" | " + ctest(pattern) if with_ctest else "")

# Pass 1's base (AQ257): the suites its rows run, every worker's, and the runner suite, with ctest's framework entries,
# which the framework rule runs in every base, and the entries its rows are caught by (`ctest=`, AQ297). A base of every
# suite and all of ctest took 44 min 46 s of 07-1's four trials, whose rows named a few suites and no ctest.
def pass1_base_plan():
    here = os.getcwd()
    held_rows, held_carried = list(ROWS), list(CARRIED)
    os.chdir(source)
    ROWS.clear()
    CARRIED.clear()
    define_rows()
    chosen = [entry for entry in ROWS if entry["preset"] == "debug" and in_passes(entry)]
    names = sorted({entry["suite"] for entry in chosen} | {"runner"})
    pattern = ctest_entries(chosen)
    ROWS.clear()
    CARRIED.clear()
    ROWS.extend(held_rows)
    CARRIED.extend(held_carried)
    os.chdir(here)
    return names, pattern

# Whether a suite has a growth case, by its own listing: `--list` and `--list --without-growth` differ only by its
# growth cases (AQ149). A listing that fails counts as having one, so pass 2 runs the row: it errs toward a run.
def has_growth(name, preset="debug"):
    binary = os.path.join(work, f"build/{preset}/bin/pyco-script-{name}-tests")
    def listed(*extra):
        command = ["perl", "-e", "alarm shift; exec @ARGV", "60", "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 4", "-k", "process kill", "-k", "quit", "--", binary, "--list", *extra]
        output = subprocess.run(command, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL, env=carry.ENVIRONMENT).stdout
        return [line for line in output.split("\n") if re.match(r"^[a-z][a-z0-9_]*$", line)]
    full = listed()
    return not full or len(full) != len(listed("--without-growth"))

ROWS_FILE = os.path.join(HERE, "rows", "rows_007_01.py")
FUZZ_ITERATIONS = 50000

# Some carried rows files read a tree file as they define their rows (07-1's IV, 09-1's sites): they read it by its
# new name too.
def _renamed_open(path, *arguments, **options):
    return builtins.open(RENAMED.get(path, path), *arguments, **options)

# The rows, defined afresh on every call (AQ102: a second call kept the first's rows, so every key was "defined twice",
# and the rows files' retirements of the first, so a row retired after its definition, 01-3's CQ1, was in one call's
# rows and not the next's, and a held worker waited on it for ever). A retired key leaves its row out wherever the
# retirement comes in the chain, as the preflight reads it.
def define_rows():
    global PASS_KEYS
    ROWS.clear()
    CARRIED.clear()
    RETIRED.clear()
    RETIRED.update(RETIRED_BASE)
    WITHDRAWN.clear()
    WITHDRAWN.update(WITHDRAWN_BASE)
    exec(open(ROWS_FILE, encoding="utf-8").read(), dict(globals(), open=_renamed_open))
    LIFTED.clear()
    LIFTED.update({key: reason for key, reason in RETIRED.items() if lifts(key, reason, LIFT)})
    for key in LIFTED:
        del RETIRED[key]
    if LIFT - {"build"} - set(LIFTED):
        raise SystemExit(f"lift: names no retired row: {', '.join(sorted(LIFT - {'build'} - set(LIFTED)))}")
    ROWS[:] = [entry for entry in ROWS if entry["key"] not in RETIRED]
    CARRIED[:] = [key for key in CARRIED if key not in RETIRED]
    global COLUMN_DRAW
    if DRAW is not None and not SELECTION:
        PASS_KEYS, COLUMN_DRAW, _ = draw_rows(standing_rows(), SEED, DRAW, COST, verifier_row, generator_row, COLUMN_CUT)
        PASS_KEYS |= OWN | set(LIFTED)
    else:
        PASS_KEYS = choose(ROWS)[0] if SELECTION else None

# The rows a draw is made of: a lifted row is beside it, so a draw is the same with it and without.
def standing_rows():
    return [entry for entry in ROWS if entry["key"] not in LIFTED]

# The rows as one call defines them, for define_rows's check below.
def _defined():
    define_rows()
    return [dict(entry) for entry in ROWS], list(CARRIED), dict(RETIRED), dict(WITHDRAWN), PASS_KEYS


# RU5: the interpreter linked into libpyco_script.a, which the dependency check must refuse; its catch is the build's
# failure at the check, with the check's reason, so the row runs no suite. COL1 builds a suite instead, whose library
# the column check holds, so the row shows every target held.
def build_row(name, path, old, new, expected, target="pyco-script-dependency-check", checked="the dependency check"):
    original = open(path, encoding="utf-8").read()
    if original.count(old) != 1:
        say(f"ROW {name}: EDIT DID NOT APPLY ({original.count(old)} matches), so the row is not shown")
        return
    slot_held()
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
# EDIT DID NOT APPLY, BUILD FAILED and BUILD DID NOT RELINK (AQ323), and counted, and a table with any is not done.
def framework_reruns():
    # Every row a rule carried, the framework's, the recorded table's or the added case's, in a suite and kind whose
    # sample was caught otherwise, or that had no sample caught as the rule asks, rerun here in the main's tree, from the log every process writes (AQ97); a pass 1 rerun
    # that is not caught runs pass 2 too, as pass 1's misses do.
    lines = open(log_path, encoding="utf-8", errors="replace").readlines()
    carried, sent = framework_groups(lines)
    if not carried:
        return
    if recorded_rule():
        named = {word: sorted(set(re.findall(rf" {word} (\S+) \(", "".join(lines)))) for word in ("RECORDED CARRIED", "RECORDED RERUN", "SAMPLED")}
        say(f"the recorded table's rule carried {len(named['RECORDED CARRIED'])} rows in {len(carried)} suites and kinds; run again, since their catch may rest on a charge: {' '.join(named['RECORDED RERUN']) or 'none'}; run as the samples: {' '.join(named['SAMPLED']) or 'none'}")
    else:
        # A suite's rows are one rule's: a changed framework is beside every suite's folder, so no added case's carries.
        added = framework_groups([line for line in lines if " ADDED CARRIED " in line])[0]
        if added:
            say(f"the added case's rule carried {sum(len(keys) for keys in added.values())} rows in {len(added)} suites and kinds; run as the samples: {' '.join(sorted(set(re.findall(r' SAMPLED (\S+) ', ''.join(lines))))) or 'none'}")
        if carried != added:
            say(f"the framework rule carried {sum(len(keys) for group, keys in carried.items() if group not in added)} rows in {len(set(carried) - set(added))} suites and kinds; the runner suite and ctest's framework entries ran in every base")
    if not sent:
        return
    word, purpose = ("RECORDED", "for the recorded table") if recorded_rule() else ("ADDED", "for the added case") if set(sent) <= set(added) else ("FRAMEWORK", "for the framework")
    _rerun_sent(sent, word, purpose, "its sample not caught as the rule asks")

# The rows of `sent` ({(kind, suite): keys}) run here in the main's tree, each forced to run (FORCED), a pass 1 rerun
# that is not caught running pass 2 too, as pass 1's misses do: the framework rule's reruns (AQ97) and the draw's (R13).
def _rerun_sent(sent, word, purpose, why):
    failed = prepare(carry.fixed_root(scratch, "tree"))
    snapshot("debug")
    if failed:
        say(f"THE {word}'S RERUNS DO NOT BUILD ({failed}), so their rows are not shown")
        return
    define_rows()
    by_key = {entry["key"]: entry for entry in ROWS}
    for (kind, suite_name), keys in sorted(sent.items()):
        phase, preset = kind.split("@")
        say(f"{word} RERUN of the {suite_name} suite ({kind}): {len(keys)} rows, {why}")
        if preset != "debug":
            run(["cmake", "--preset", preset])
            built = build({"fuzz": "pyco-script-spec-tests", "generator": "pyco-script-generator-tests"}.get(phase, f"pyco-script-{suite_name}-tests"), preset)
            snapshot(preset)
            if built:
                say(f"THE {word}'S RERUNS ON {preset} DO NOT BUILD ({built}), so their rows are not shown")
                continue
        for key in sorted(keys):
            entry = by_key[key]
            FORCED.add((key, kind))
            runner = {"pass1": lambda: run_row(entry, growth=False), "pass2": lambda: run_row(entry, growth=True), "fuzz": lambda: run_fuzz_row(entry), "generator": lambda: run_generator_row(entry)}[phase]
            result = guarded(runner)
            label = {"pass1": "pass 1", "pass2": "pass 2"}.get(phase, phase) + ("" if preset in ("debug", "sanitize") else f", on {preset}")
            say(f"ROW {entry['name']} ({label}, rerun {purpose}): {result}")
            if phase == "pass1" and not caught(result) and not result.startswith(("EDIT DID NOT APPLY", "BUILD FAILED", "BUILD DID NOT RELINK", "NOT RUN")):
                FORCED.add((key, f"pass2@{preset}"))
                say(f"ROW {entry['name']} (pass 2, rerun {purpose}): {guarded(lambda: run_row(entry, growth=True))}")

# The draw's reruns (005/11 R13): each drawn row that no run of it caught, read from the log, is a finding, said, and
# every row of its suite, or its column, that the draw left out runs here (a cost row in pass 2, the others from pass
# 1), as the framework rule's suite does.
def draw_reruns():
    if DRAW is None:
        return
    define_rows()
    keys, columns, _ = draw_rows(standing_rows(), SEED, DRAW, COST, verifier_row, generator_row, COLUMN_CUT)
    lines = open(log_path, encoding="utf-8", errors="replace").readlines()
    misses, sent = drawn_misses(lines, standing_rows(), keys, columns, COST, verifier_row, generator_row)
    suite_of = {entry["key"]: entry["suite"] for entry in ROWS}
    sent = draw_sent(sent, {suite_of[key] for key, _ in misses}, OWN, framework_groups([line for line in lines if " RECORDED CARRIED " in line or " ADDED CARRIED " in line])[0])
    sent = {(kind, name): left for (kind, name), rows in sent.items() if (left := [key for key in rows if (key, kind) not in FORCED])}
    for key, _ in drawn_misses(lines, ROWS, OWN - keys, {}, COST, verifier_row, generator_row)[0]:
        say(f"OWN {key} NOT CAUGHT: a finding")
    for key, group in misses:
        say(f"DRAWN {key} NOT CAUGHT: a finding; every row of {group} the draw left out reruns")
    say(f"the draw's misses: {len(misses)}" + (f", so {sum(len(rows) for rows in sent.values())} rows rerun" if sent else ""))
    if sent:
        _rerun_sent(sent, "DRAW", "for the draw", "a drawn row of it not caught")

def not_run():
    if only is None and not OWN and not LIFTED:
        return
    seen = set()
    for line in open(log_path, encoding="utf-8"):
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?(?:ROW|RETIRED|WITHDRAWN) ([A-Za-z0-9]+)", line)
        if found:
            seen.add(found.group(1))
    missing = [key for key in (only[5:].split(",") if only is not None else sorted(OWN | set(LIFTED))) if key not in seen]
    for key in missing:
        say(f"ROW {key}: NOT RUN (named in {'rows:' if only is not None else 'own: or lift:'}, but no result was given)")
    say(f"named rows not run: {len(missing)}" + (": THE TABLE IS NOT DONE" if missing else ""))

# A phase's rows that no worker gave a result, or whose result is NOT RUN (AQ92: a worker that died left the row it had
# claimed with none), each said `ROW <key>: NOT RUN`, which verify.sh counts, so the table is not done.
def unrun(phase, keys, results):
    missing = [key for key in keys if key not in results or results[key].startswith("NOT RUN")]
    for key in missing:
        why = results[key] if key in results else "claimed by no worker that ended, or by one that died in it"
        say(f"ROW {key}: NOT RUN ({phase}: {why})")
    return len(missing)

def open_times():
    global TIMES
    TIMES = open(os.path.join(scratch, "times.jsonl"), "a")

def _row_keys(chosen):
    # The keys of the rows a phase runs, read from the source tree, before this worker's own is made; the rows the
    # process held before are held again after (the main asks at a phase's end, AQ92).
    here = os.getcwd()
    held_rows, held_carried = list(ROWS), list(CARRIED)
    os.chdir(source)
    ROWS.clear()
    CARRIED.clear()
    define_rows()
    keys = [entry["key"] for entry in ROWS if chosen(entry)]
    ROWS.clear()
    CARRIED.clear()
    ROWS.extend(held_rows)
    CARRIED.extend(held_carried)
    os.chdir(here)
    return keys

# A row's run, any fault of the harness's in it the row's own result (AQ92: a worker died on one, leaving the row it had
# claimed without a result): the row NOT RUN, which the table counts, and the worker goes on to its next row. The row's
# edits are restored by its own `finally` first.
def guarded(running):
    try:
        return running()
    except Exception as error:
        said = str(error).strip().split("\n")[0][:200]
        return f"NOT RUN: the harness failed in this row: {type(error).__name__}: {said}"

def worker(k, n):
    open_times()
    keys = _row_keys(lambda entry: entry["preset"] == "debug" and in_passes(entry))
    if not joined(k, "pass1", keys):
        open(os.path.join(scratch, f"pass1_{k}.jsonl"), "w").close()
        return 0
    names, pattern = pass1_base_plan()
    failed = prepare(carry.fixed_root(scratch, f"tree{k}"))
    snapshot("debug")
    shown = base(growth=False, names=names, pattern=pattern)
    say(f"pass 1 base build: {failed or 'passed'}; base suites without growth, its rows' and the runner ({', '.join(names)}), and ctest's framework entries and its rows' own: {shown}")
    results = open(os.path.join(scratch, f"pass1_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    define_rows()
    for entry in (entry for entry in ROWS if entry["preset"] == "debug" and in_passes(entry)):
        if not steady(k, "pass1", keys) or not claimed("pass1", entry["key"]):
            continue
        started = time.time()
        result = guarded(lambda: run_row(entry, growth=False))
        say(f"ROW {entry['name']} (pass 1): {result}")
        results.write(json.dumps(_result_record(entry, "pass1@debug", result, started)) + "\n")
        results.flush()
    return 0

# The bytecode fuzz on `sanitize` in this worker's tree, `iterations` of it under the table's seed: its summary, its
# rejections by rule, and anything that caught.
def fuzz(iterations=FUZZ_ITERATIONS):
    return suite("spec", f"--iterations={iterations}", "bytecode_survives_mutated_programs", preset="sanitize", fuzzing=True)

# The generator's fuzz on `sanitize` in this worker's tree, under the table's seed and the default per-case limit.
def generated():
    return suite("generator", "generated_programs_run_alike", preset="sanitize", fuzzing=True)

def generator_worker(k, n):
    global work
    keys = _row_keys(generator_column_row)
    if not joined(k, "generator", keys):
        open(os.path.join(scratch, f"generator_{k}.jsonl"), "w").close()
        return 0
    work = carry.fixed_root(scratch, f"generator{k}")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    run(["cmake", "--preset", "sanitize"])
    failed = build("pyco-script-generator-tests", "sanitize")
    snapshot("sanitize")
    shown = "" if failed else generated()
    say(f"generator base build: {failed or 'passed'}; base generator fuzz: {shown}")
    results = open(os.path.join(scratch, f"generator_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE GENERATOR'S BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    define_rows()
    for entry in column_entries(ROWS, "generator"):
        if not steady(k, "generator", keys) or not claimed("generator", entry["key"]):
            continue
        started = time.time()
        result = guarded(lambda: run_generator_row(entry))
        say(f"ROW {entry['name']} (generator): {result}")
        results.write(json.dumps(_result_record(entry, "generator@sanitize", result, started)) + "\n")
        results.flush()
    return 0

def run_generator_row(entry):
    original = open(entry["path"], encoding="utf-8").read()
    arguments = suite_arguments(True, True, ("generated_programs_run_alike",))
    shown = None if entry.get("also") else unbuilt_run(entry, "generator@sanitize", "sanitize", "generator", arguments)
    if entry.get("also"):
        return "A ROW OF SEVERAL EDITS, which this column does not run, so the row is not shown"
    if shown:
        return shown
    if original.count(entry["old"]) != 1:
        return f"EDIT DID NOT APPLY ({original.count(entry['old'])} matches), so the row is not shown"
    edited = original.replace(entry["old"], entry["new"])
    edited = FLAG + edited if entry["flagged"] else edited
    time.sleep(1)
    open(entry["path"], "w", encoding="utf-8").write(edited)
    try:
        failed = build("pyco-script-generator-tests", "sanitize")
        return failed if failed else carried_run(entry, "generator@sanitize", "sanitize", "generator", arguments, generated, {entry["path"]: original})
    finally:
        time.sleep(1)
        open(entry["path"], "w", encoding="utf-8").write(original)

def fuzz_worker(k, n):
    global work
    keys = _row_keys(fuzz_column_row)
    if not joined(k, "fuzz", keys):
        open(os.path.join(scratch, f"fuzz_{k}.jsonl"), "w").close()
        return 0
    work = carry.fixed_root(scratch, f"fuzz{k}")
    subprocess.run(["rsync", "-rl", "--checksum", "--delete", "--exclude", "build", "--exclude", "snapshots", "--exclude", "audit", "--exclude", ".git", source + "/", work + "/"], check=True)
    os.chdir(work)
    run(["cmake", "--preset", "sanitize"])
    failed = build("pyco-script-spec-tests", "sanitize")
    snapshot("sanitize")
    shown = "" if failed else fuzz()
    say(f"fuzz base build: {failed or 'passed'}; base fuzz: {shown}")
    results = open(os.path.join(scratch, f"fuzz_{k}.jsonl"), "w")
    if failed or caught(shown):
        say("THE FUZZ'S BASE DOES NOT PASS, so this worker runs no row")
        results.write(json.dumps({"base": "failed"}) + "\n")
        return 1
    results.write(json.dumps({"base": shown}) + "\n")
    define_rows()
    for entry in column_entries(ROWS, "fuzz"):
        if not steady(k, "fuzz", keys) or not claimed("fuzz", entry["key"]):
            continue
        started = time.time()
        result = guarded(lambda: run_fuzz_row(entry))
        say(f"ROW {entry['name']} (fuzz): {result}")
        results.write(json.dumps(_result_record(entry, "fuzz@sanitize", result, started)) + "\n")
        results.flush()
    return 0

def run_fuzz_row(entry):
    if entry.get("also"):
        return "A ROW OF SEVERAL EDITS, which this column does not run, so the row is not shown"
    arguments = suite_arguments(True, True, (f"--iterations={FUZZ_ITERATIONS}", "bytecode_survives_mutated_programs"))
    shown = unbuilt_run(entry, "fuzz@sanitize", "sanitize", "spec", arguments)
    if shown:
        return shown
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
        return failed if failed else carried_run(entry, "fuzz@sanitize", "sanitize", "spec", arguments, fuzz, {entry["path"]: original})
    finally:
        time.sleep(1)
        open(entry["path"], "w", encoding="utf-8").write(original)

# A worker's record of a row: its result, its seconds, and whether the store held an entry for it (`held`), so the
# phase's end line can give its own waste (AQ222).
def _result_record(entry, kind, result, started):
    return {"key": entry["key"], "result": result, "seconds": round(time.time() - started, 1), "held": PREVIOUS is not None and (entry["key"], kind) in PREVIOUS}

# A phase's result files, `<prefix>_<k>.jsonl`, read into their records and the results by key; a worker's base that
# failed said.
def _read_results(prefix, count, phase):
    records = []
    for k in range(count):
        path = os.path.join(scratch, f"{prefix}_{k}.jsonl")
        if not os.path.exists(path):
            continue  # a held worker that never joined, or one that died before its file (AQ84, AQ92): its rows are said as unrun
        for line in open(path):
            record = json.loads(line)
            if "key" in record:
                records.append(record)
            elif record.get("base") == "failed":
                say(f"{phase} worker {k}'s base failed: {phase} is not whole")
    return records

# AQ222: a phase that stopped part way resumes from its workers' whole entries. Under `resume`, every result file the
# stopped run's workers left is read (their records kept in `<prefix>_stopped.jsonl`, since the new workers write the
# files afresh), the rows they finished are claimed for no worker, so the new workers take the rows left, and the dead
# workers' carry entries stay in their carry_*.jsonl files, merged at the end as any worker's are. The rows left are
# `_rows_left`'s; none left, and the phase's results are the stopped run's as they stand.
#
# AQ230: the stopped runs' own records alone. A fresh start removes every result file a table before it left in the
# scratch (`_fresh_scratch`), and a resume refuses a tree other than the one the stopped run began on (`_identity`).
# `<prefix>_stopped.jsonl`, an earlier resume's, is read too, so a second resume keeps the first stopped run's rows, and
# is written whole; a line a worker killed in its write left torn is passed over, said.
def _stopped_results(prefix, phase, keys):
    records, torn = _stopped_records(scratch, prefix)
    for name, count in sorted(torn.items()):
        say(f"{phase} resumes past {count} torn line{'s' if count > 1 else ''} of {name}, a worker's write cut off")
    shutil.rmtree(_claims(phase), ignore_errors=True)
    for record in records:
        claimed(phase, record["key"])
    left = _rows_left(records, keys)
    say(f"{phase} resumes: {len(records)} rows as the stopped run's workers wrote them, {len(left)} left to run" + ("" if left else " (none: the phase stands as written)"))
    return records, left

def load_only_rows():
    return load_only_keys(open(log_path, encoding="utf-8", errors="replace"))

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
    # define_rows's check (AQ102), on this table's own rows files: two calls in a row define the same rows, carried
    # rows, retirements and withdrawals, and no retired key is among the rows. Else the table does not start.
    here = os.getcwd()
    os.chdir(source)
    try:
        first, second = _defined(), _defined()
    except SystemExit as fault:
        first, second = (str(fault),), ()
    os.chdir(here)
    ROWS.clear()
    CARRIED.clear()
    differs = [name for name, one, two in zip(("rows", "carried rows", "retirements", "withdrawals", "the passes' keys"), first, second) if one != two]
    retired_rows = sorted(entry["key"] for entry in (first[0] if len(first) > 1 else []) if entry["key"] in first[2])
    if len(first) != len(second) or differs or retired_rows:
        say(f"the rows' definition is not the same twice: {first[0] if len(first) == 1 else ', '.join(differs) or 'retired rows defined ' + ', '.join(retired_rows)}, so the table does not start")
        say("RUN ENDED")
        sys.exit(1)
    # Before the preflight's last line, which verify.sh reads as the line's end.
    preflight.insert(len(preflight) - 1, f"the rows defined twice alike: {len(first[0])} rows, {len(first[1])} carried, {len(first[2])} retired")
    if preflight_only:
        say(f"the preflight: {' '.join(preflight)}")
        say("RUN ENDED")
        sys.exit(0)
    open_times()
    say(f"RUN BEGINS: the reversion table ({os.path.relpath(ROWS_FILE, HERE)}{', the selection ' + selection_path if SELECTION else ''}), and the generator's column, two passes and the fuzz column, {WORKERS} workers in pass 1 and the column, every suite with --seed={SEED}; this log" + (" (a trial: pass 1 alone)" if trial else "") + (" (resumed after pass 1, whose main process stopped)" if resume else "") + (" (the fuzz column carried)" if nofuzz else "") + (f" ({only[5:].count(',') + 1} rows named)" if only else "") + (f" (the passes on {','.join(suites)} alone)" if suites else ""))
    say(f"the preflight: {' '.join(preflight)}")
    say(f"crash reports before: {reports()}")
    # The rows defined once before any worker starts, so a fault in them (a key defined twice) stops the table here,
    # said, and not in each worker; then forgotten, since the main defines them again after pass 1. The retired and
    # withdrawn rows are said after, since a rows file retires rows of its own (AQ86: 01-3's CQ1).
    here = os.getcwd()
    os.chdir(source)
    try:
        define_rows()
    except SystemExit as fault:
        say(f"the rows do not load: {fault}")
        say("RUN ENDED")
        raise
    for key, reason in RETIRED.items():
        say(f"RETIRED {key}: {reason}")
    for key, reason in WITHDRAWN.items():
        say(f"WITHDRAWN {key}: {reason}")
    for key, reason in LIFTED.items():
        say(f"LIFTED {key}, retired: {reason}")
    if DRAW is not None and not SELECTION:
        for line in draw_rows(standing_rows(), SEED, DRAW, COST, verifier_row, generator_row, COLUMN_CUT)[2]:
            say(line)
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
    # AQ230: a resume only on the tree, rows, seed and arguments the stopped run began with; a fresh start clears what
    # an earlier table left.
    identity = _identity(source, ROWS_FILE, [SEED, only, suites, selection_path, nofuzz, nogenerator, DRAW, sorted(OWN), sorted(LIFT), RECORDED_FROM])
    if resume and not _resumable(scratch, identity):
        say("the resume is refused: the scratch's table began on another tree, rows file, seed or arguments, or wrote no identity (AQ230)")
        say("RUN ENDED")
        sys.exit(1)
    if not resume:
        gone = _fresh_scratch(scratch, identity)
        if gone:
            say(f"a fresh start: {gone} result files an earlier table left in the scratch removed (AQ230)")
    if RECORDED_FROM is not None:
        hold_recorded()
    # Each phase's claims start empty; a resumed table keeps a stopped phase's finished rows claimed (AQ222).
    pass1_keys = _row_keys(lambda entry: entry["preset"] == "debug" and in_passes(entry))
    stopped, left = _stopped_results("pass1", "pass1", pass1_keys) if resume else ([], pass1_keys)
    whole = resume and not left
    for phase in ("fuzz", "generator") if resume else ("pass1", "fuzz", "generator"):
        shutil.rmtree(_claims(phase), ignore_errors=True)
    # Pass 1's size, which verify.sh reads to decide whether a second worker is worth its base build (AQ148 (b)).
    if not whole:
        say(f"pass 1 begins: {len(left)} rows")
    workers = []
    for k in range(0 if whole else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"worker:{k}/{WORKERS}"] + ([only] if only else []) + ([f"suites:{','.join(suites)}"] if suites else []) + ([f"select:{selection_path}"] if selection_path else []) + PASSED_ON
        workers.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"worker{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        wait_for(workers)
    except SystemExit:
        for process in workers:
            processes.kill_group(process.pid, signal.SIGTERM)
        raise
    # A worker that ended in a fault of its own leaves its rows unrun: said, with its error's last line.
    for k, process in enumerate(workers):
        if process.returncode != 0:
            lines = open(os.path.join(scratch, f"worker{k}.err"), encoding="utf-8", errors="replace").read().strip().split("\n")
            say(f"worker {k} ended with status {process.returncode}: {lines[-1] if lines else ''}")
    records = stopped + ([] if whole else _read_results("pass1", WORKERS, "pass 1"))
    first = {record["key"]: record["result"] for record in records}
    say(f"pass 1 ended: {len(first)} rows, {sum(1 for result in first.values() if caught(result))} caught; {_waste(records)}" + (f" ({len(stopped)} as the stopped run's workers wrote them)" if resume else ""))
    unrun("pass 1", _row_keys(lambda entry: entry["preset"] == "debug" and in_passes(entry)), first)
    # The rows files read some trees' files by relative paths: the source tree's, read alone.
    os.chdir(source)
    define_rows()
    if SELECTION:
        say(f"not in the passes: {sum(1 for entry in ROWS if not in_passes(entry))} rows, each as its last table gave it (the selection's rule)")
    if trial:
        # The named rows on another preset, results only, without the growth cases, in a tree of their own (005/01 R20
        # as amended: a verifier row the debug net caught runs on release, where its case alone must catch it).
        others = [entry for entry in ROWS if entry["preset"] != "debug" and in_passes(entry)]
        if others:
            prepare(carry.fixed_root(scratch, "tree"), debug=False)
            bases = {}
            for entry in others:
                processes.wait_while_paused(scratch, say)
                other_preset_row(entry, False, bases, f"pass 1, on {entry['preset']}")
            os.chdir(source)
        framework_reruns()
        draw_reruns()
        not_run()
        loaded = load_only_rows()
        say(f"catches by load marks alone, to rerun alone (AQ78): {', '.join(loaded) if loaded else 'none'}")
        say(f"caught near the bound at their case's last size, to be given a larger one: {', '.join(near_the_bound(open(log_path, encoding='utf-8', errors='replace'))) or 'none'}")
        for verdict in lifted_verdicts(open(log_path, encoding='utf-8', errors='replace'), LIFTED):
            say(verdict)
        merge_store()
        say(f"crash reports after: {reports()}")
        say("RUN ENDED")
        return
    # The fuzz column (R23), on 3 workers; a stopped one resumed from its workers' entries (AQ222).
    fuzz_stopped, fuzz_left = _stopped_results("fuzz", "fuzz", _row_keys(fuzz_column_row)) if resume and not nofuzz else ([], None)
    # A column with no rows runs no base (006-02-2d's time account: the fuzz column waited 8 min 24 s for a slot, then
    # built and ran its base 8 min, for none).
    fuzz_empty = not nofuzz and not _row_keys(fuzz_column_row)
    fuzz_whole = nofuzz or fuzz_empty or (resume and not fuzz_left)
    columns = []
    give_slot()
    for k in range(0 if fuzz_whole else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"fuzz:{k}/{WORKERS}"] + ([only] if only else []) + ([f"suites:{','.join(suites)}"] if suites else []) + ([f"select:{selection_path}"] if selection_path else []) + PASSED_ON
        columns.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"fuzz{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        wait_for(columns)
    except SystemExit:
        for process in columns:
            processes.kill_group(process.pid, signal.SIGTERM)
        raise
    column_records = fuzz_stopped + ([] if fuzz_whole else _read_results("fuzz", WORKERS, "the fuzz column"))
    column = {record["key"]: record["result"] for record in column_records}
    say("the fuzz column carries: its spec binary is unchanged since its last run" if nofuzz else "the fuzz column has no rows, so it runs no base" if fuzz_empty else f"the fuzz column ended: {len(column)} rows, {sum(1 for result in column.values() if caught(result))} caught; {_waste(column_records)}")
    if not nofuzz:
        unrun("the fuzz column", _row_keys(fuzz_column_row), column)
    # The generator's column (10 R11), on 3 workers; a stopped one resumed from its workers' entries (AQ222).
    generator_stopped, generator_left = _stopped_results("generator", "generator", _row_keys(generator_column_row)) if resume and not nogenerator else ([], None)
    generator_empty = not nogenerator and not _row_keys(generator_column_row)
    generator_whole = nogenerator or generator_empty or (resume and not generator_left)
    generators = []
    give_slot()
    for k in range(0 if generator_whole else WORKERS):
        command = [sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"generator:{k}/{WORKERS}"] + ([only] if only else []) + ([f"select:{selection_path}"] if selection_path else []) + PASSED_ON
        generators.append(subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"generator{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True))
    try:
        wait_for(generators)
    except SystemExit:
        for process in generators:
            processes.kill_group(process.pid, signal.SIGTERM)
        raise
    generator_records = generator_stopped + ([] if generator_whole else _read_results("generator", WORKERS, "the generator's column"))
    generator_column = {record["key"]: record["result"] for record in generator_records}
    say("the generator's column carries" if nogenerator else "the generator's column has no rows, so it runs no base" if generator_empty else f"the generator's column ended: {len(generator_column)} rows, {sum(1 for result in generator_column.values() if caught(result))} caught; {_waste(generator_records)}")
    if not nogenerator:
        unrun("the generator's column", _row_keys(generator_column_row), generator_column)
    # Pass 2, one row at a time: every cost row, and every row pass 1 ran and did not catch.
    # Its base's suites run only when it has a row (AQ94: a `rows:` run of two pass-1 catches ran them 7 minutes for
    # none); the build rows and the other presets' rows need its build alone, and each of the latter its own base.
    ROWS.clear()
    prepare(carry.fixed_root(scratch, "tree"), debug=False)
    define_rows()
    # AQ471: the tree's debug build is made only when something runs on it: a cost row or a row pass 1 ran and did not
    # catch (pass 2's candidates), a build row, or a row on another preset; otherwise it told nothing (11 s at 03-2c).
    def _missed(entry):
        result = first.get(entry["key"])
        return result is not None and not result.startswith(("EDIT DID NOT APPLY", "BUILD FAILED", "BUILD DID NOT RELINK", "NOT RUN")) and not caught(result)
    built_on = [entry for entry in ROWS if in_passes(entry) and (entry["preset"] != "debug" or entry["key"] in COST or _missed(entry))]
    failed = None
    made = bool(built_on) or any(build_row_runs(key) for key in BUILD_ROWS)
    if made:
        run(["cmake", "--preset", "debug"])
        failed = build()
        snapshot("debug")
    else:
        say("pass 2 base build: not made, since no row runs on it (AQ471)")
    second = []
    # AQ149: a row pass 1 ran and missed reruns in pass 2 only when its suite has a growth case; otherwise pass 2 would
    # run the same cases on the same code, seed and arguments, and pass 1's result carries by the code rule.
    growing = {}
    for entry in (entry for entry in ROWS if entry["preset"] == "debug" and in_passes(entry)):
        result = first.get(entry["key"])
        shown_first = result is not None and not result.startswith(("EDIT DID NOT APPLY", "BUILD FAILED", "BUILD DID NOT RELINK", "NOT RUN"))
        if entry["key"] in COST:
            second.append(entry)
        elif shown_first and not caught(result):
            if entry["suite"] not in growing and not failed:
                growing[entry["suite"]] = has_growth(entry["suite"])
            if growing.get(entry["suite"], True):
                second.append(entry)
            else:
                say(f"ROW {entry['name']} (pass 2): carried from pass 1, since the {entry['suite']} suite has no growth case (AQ149)")
    if second and not failed:
        loaded = load_shown()
        names = sorted({entry["suite"] for entry in second})
        shown = base(growth=True, names=names, with_ctest=any(entry.get("ctest") for entry in second), pattern=ctest_entries(second))
        say(f"pass 2 base build: passed; base suites, its rows' alone ({', '.join(names)}): {shown}{loaded}")
    else:
        shown = ""
        if made:
            say(f"pass 2 base build: {failed or 'passed'}; " + ("base suites not run: pass 2 has no row" if not second else "base suites not run"))
    if failed or caught(shown):
        say("THE BASE DOES NOT PASS, so pass 2 runs no row")
    else:
        for entry in second:
            processes.wait_while_paused(scratch, say)
            loaded = load_shown()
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
        # RZB1 (005-06-3d, RZ4 as it is held): an IR operation's entry taken out of codegen's closed table, a switch
        # with no default, which the build refuses (-Wswitch under -Werror); as a suite's row it never built.
        if build_row_runs("RZB1"):
            build_row("RZB1 an operation's entry missing from codegen's closed table (R41)", "pyco-script/src/codegen/allocation.cpp", "            case ir::opcode_t::copy:\n", "",
                      "enumeration value 'copy' not handled in switch", target="pyco_script", checked="the closed table's -Wswitch")
        # TLB1 (AQ220): the preset's case limit not compiled into the runner, which test.h refuses to build without.
        if build_row_runs("TLB1"):
            build_row("TLB1 the preset's case limit not compiled into the runner (AQ220)", "tests/CMakeLists.txt", "add_compile_definitions(PYCO_SCRIPT_CASE_SECONDS=${PYCO_SCRIPT_CASE_SECONDS})\n", "",
                      "PYCO_SCRIPT_CASE_SECONDS, the preset's case limit, must be defined", target="pyco-script-test", checked="test.h's #error")
        # FPR1, FPR2 (006/01 R4, AQ378, AQ380): a saved program's meaning changed with `_FINGERPRINT` kept, the build
        # refused by its static_assert: two primary codes exchanged, and two slot kinds' members exchanged.
        fingerprint = "the format's fingerprint is its recorded one"
        if build_row_runs("FPR1"):
            call = "PYCO_SCRIPT_OPCODE(call, call, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, none, none, none, \"call the function the second word names, its window at a\")\n"
            called = "PYCO_SCRIPT_OPCODE(call_function, call_function, primary, none, none, TRAP_BUDGET_EXHAUSTED | TRAP_STACK_OVERFLOW | TRAP_OUT_OF_MEMORY, none, none, none, none, \"call the function value d refers to, its window at a, its captures' address into register a + b, of the signature above d\")\n"
            build_row("FPR1 two primary codes exchanged, the fingerprint kept (R4, AQ378)", "pyco-script/src/bytecode/opcodes.inc", call + called, called + call, fingerprint, target="pyco_script", checked="the fingerprint's static_assert")
        if build_row_runs("FPR2"):
            build_row("FPR2 two slot kinds exchanged, the fingerprint kept (AQ380: each list's members in order)", "pyco-script/src/bytecode/bytecode.h", "            memory = 0,\n            parameter,\n            result,\n",
                      "            memory = 0,\n            result,\n            parameter,\n", fingerprint, target="pyco_script", checked="the fingerprint's static_assert")
        # The rows that run on another preset alone, sanitize's and debug-switch's, each after its suite's base there.
        bases = {}
        for entry in (entry for entry in ROWS if entry["preset"] != "debug" and in_passes(entry)):
            processes.wait_while_paused(scratch, say)
            other_preset_row(entry, True, bases, f"on {entry['preset']}")
        carried_build = [key for key in BUILD_ROWS if not build_row_runs(key)]
        if carried_build:
            say(f"carried, not run here: {', '.join(carried_build)}, as their last table gave them")
        if build_row_runs("NM7s"):
            # NM7 where ASan sees the shared array freed under the made function, whatever debug's allocator shows.
            run(["cmake", "--preset", "sanitize"])
            failed = build("pyco-script-ir-tests", "sanitize")
            snapshot("sanitize")
            say(f"sanitize base build: {failed or 'passed'}; base IR suite: {suite('ir', preset='sanitize')}")
            entry = {"name": "NM7s a body array left out of _empty_body, on sanitize", "key": "NM7s", "path": "pyco-script/src/ir/ir.cpp", "old": "            function->regions = {.allocator = allocator};\n", "new": "", "flagged": False, "suite": "ir", "preset": "sanitize"}
            say(f"ROW {entry['name']}: {run_row(entry, growth=True)}")
        if build_row_runs("C6s"):
            # C6 where the undefined behavior is seen: on arm64 the hardware gives MIN % -1 as 0, so only UBSan finds it.
            run(["cmake", "--preset", "sanitize"])
            failed = build("pyco-script-core-tests", "sanitize")
            snapshot("sanitize")
            say(f"sanitize base build: {failed or 'passed'}; base core suite: {suite('core', preset='sanitize')}")
            entry = {"name": "C6s MIN % -1 left to C, on sanitize", "key": "C6s", "path": "pyco-script/src/core/scalars.h", "old": "                    if (divisor == -1)\n", "new": "                    if (false)\n", "flagged": False, "suite": "core", "preset": "sanitize"}
            say(f"ROW {entry['name']}: {run_row(entry, growth=True)}")
    framework_reruns()
    draw_reruns()
    not_run()
    loaded = load_only_rows()
    say(f"catches by load marks alone, to rerun alone (AQ78): {', '.join(loaded) if loaded else 'none'}")
    say(f"caught near the bound at their case's last size, to be given a larger one: {', '.join(near_the_bound(open(log_path, encoding='utf-8', errors='replace'))) or 'none'}")
    for verdict in lifted_verdicts(open(log_path, encoding='utf-8', errors='replace'), LIFTED):
        say(verdict)
    merge_store()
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

# ---- `record:`: a table run before the carry made a store, its rows built as it ran them, no suite run ----

def table_results(directory):
    # Each row's result in that table, by key and kind, from its log: pass 1's, pass 2's, a row's on another preset,
    # the two columns'. A row whose edit did not apply, whose build failed, or that its column does not run, has none.
    by_key = {entry["key"]: entry for entry in ROWS}
    results = {}
    for line in open(os.path.join(directory, "reversions.log"), encoding="utf-8", errors="replace"):
        found = re.match(r"^\S+ \S+ (?:\[\w+ \d+\] )?ROW (\S+) ", line)
        if not found or found.group(1) not in by_key:
            continue
        entry = by_key[found.group(1)]
        rest = line.rstrip("\n").split(f"ROW {entry['name']}", 1)[-1]
        on = re.match(r"^ \(pass 1, on ([a-z-]+)\): (.*)$", rest)
        kinds = [(" (pass 1): ", f"pass1@{entry['preset']}"), (" (pass 2): ", f"pass2@{entry['preset']}"), (" (fuzz): ", "fuzz@sanitize"), (" (generator): ", "generator@sanitize"), (": ", f"pass2@{entry['preset']}")]
        kind, result = (f"pass1@{on.group(1)}", on.group(2)) if on else next(((kind, rest[len(mark):]) for mark, kind in kinds if rest.startswith(mark)), (None, None))
        if kind is None or result.startswith(("EDIT DID NOT APPLY", "BUILD FAILED", "BUILD DID NOT RELINK", "A ROW OF SEVERAL EDITS", "CARRIED from", "NOT RUN")):
            continue
        results[(entry["key"], kind)] = result
    return results

def _applied(entry):
    # The row's edits applied as run_row applies them: the originals to restore, or why they did not apply.
    originals, edited = {}, {}
    for path, old, new in [(entry["path"], entry["old"], entry["new"])] + list(entry.get("also", [])):
        if path not in originals:
            originals[path] = open(path, encoding="utf-8").read()
            edited[path] = originals[path]
        if edited[path].count(old) != 1:
            return None, f"EDIT DID NOT APPLY in {path}"
        edited[path] = edited[path].replace(old, new)
    if entry["flagged"]:
        edited[entry["path"]] = FLAG + edited[entry["path"]]
    time.sleep(1)
    for path, text in edited.items():
        open(path, "w", encoding="utf-8").write(text)
    return originals, None

def _restored(originals):
    time.sleep(1)
    for path, text in originals.items():
        open(path, "w", encoding="utf-8").write(text)

def _kind_build(kind, entry):
    # The preset and suite a kind's run builds: a pass's row its own; the columns the spec's and the generator's.
    preset = kind.split("@")[1]
    return preset, "spec" if kind.startswith("fuzz") else "generator" if kind.startswith("generator") else entry["suite"]

def _kind_arguments(kind):
    if kind.startswith("fuzz"):
        return suite_arguments(True, True, (f"--iterations={FUZZ_ITERATIONS}", "bytecode_survives_mutated_programs"))
    if kind.startswith("generator"):
        return suite_arguments(True, True, ("generated_programs_run_alike",))
    return suite_arguments(kind.startswith("pass2"))

def recorder(k, n):
    # This worker's share of the rows, each built once per preset and suite its kinds need, each kind's entry made.
    global work
    take_slot(f"table recorder {k}")
    failed = prepare(carry.fixed_root(scratch, f"tree{k}"))
    if failed:
        say(f"recorder base build: {failed}")
        return 1
    define_rows()
    results = table_results(record_from)
    by_key = {entry["key"]: entry for entry in ROWS}
    configured = {"debug"}
    keys = sorted({key for key, _ in results})
    for index, key in enumerate(keys):
        if index % n != k:
            continue
        entry = by_key[key]
        kinds = sorted(kind for found, kind in results if found == key)
        builds = {}
        for kind in kinds:
            builds.setdefault(_kind_build(kind, entry), []).append(kind)
        for (preset, suite_name), its_kinds in sorted(builds.items()):
            if preset not in configured:
                run(["cmake", "--preset", preset])
                configured.add(preset)
            originals, why = _applied(entry)
            if originals is None:
                say(f"RECORD {key}: {why}, not recorded")
                continue
            try:
                failed = build(f"pyco-script-{suite_name}-tests", preset)
                for kind in its_kinds:
                    if failed:
                        say(f"RECORD {key} ({kind}): {failed}, not recorded")
                        continue
                    current = carry.make_entry(entry, kind, FLAG, SEED, _kind_arguments(kind), os.path.join(work, "build", preset), work, f"pyco-script-{suite_name}-tests", _tools())
                    _record(current, results[(key, kind)], os.path.abspath(record_from), BUILT_FROM)
                    say(f"RECORD {key} ({kind}): {len(current['objects'])} objects, {len(current['inputs'])} inputs")
            finally:
                _restored(originals)
    return 0

def record_main():
    say(f"RUN BEGINS: the carry's store recorded from the table in {record_from}, built from {BUILT_FROM}, {WORKERS} workers, no suite run; this log")
    os.chdir(source)
    define_rows()
    results = table_results(record_from)
    say(f"that table's results: {len(results)} runs of {len({key for key, _ in results})} rows")
    ROWS.clear()
    workers = [subprocess.Popen([sys.executable, "-I", os.path.abspath(__file__), source, scratch, f"recorder:{k}/{WORKERS}"] + PASSED_ON, stdout=subprocess.DEVNULL, stderr=open(os.path.join(scratch, f"recorder{k}.err"), "w"), stdin=subprocess.DEVNULL, start_new_session=True) for k in range(WORKERS)]
    for process in workers:
        process.wait()
    for k, process in enumerate(workers):
        if process.returncode != 0:
            say(f"recorder {k} ended with status {process.returncode}")
    merge_store()
    stored = carry.load(os.path.join(scratch, "carry.json"))
    void = len(stored) != len(results)
    if void:
        say(f"THE STORE IS VOID: {len(stored)} entries recorded of {len(results)} runs")
    elif against:
        void = not sample_against(stored)
    if void and store_path and os.path.exists(store_path):
        os.remove(store_path)
    say("the store is void, so no table may carry from it" if void else "the store stands")
    say("RUN ENDED")

def sample_against(stored):
    # 20 of the recorded pass-1 rows, drawn with the seed, built again in the tree the table ran in: each one's
    # objects and inputs alike to those recorded, or the store does not show the table's code.
    global work
    work = os.path.abspath(against)
    os.chdir(work)
    define_rows()
    by_key = {entry["key"]: entry for entry in ROWS}
    drawn = random.Random(SEED).sample(sorted(key for key, kind in stored if kind == "pass1@debug"), 20)
    differing = []
    for key in drawn:
        entry = by_key[key]
        originals, why = _applied(entry)
        if originals is None:
            differing.append(f"{key}: {why}")
            continue
        try:
            failed = build(f"pyco-script-{entry['suite']}-tests", "debug")
            if failed:
                differing.append(f"{key}: {failed}")
                continue
            current = carry.make_entry(entry, "pass1@debug", FLAG, SEED, _kind_arguments("pass1@debug"), os.path.join(work, "build", "debug"), work, f"pyco-script-{entry['suite']}-tests", _tools())
            alike, reason = carry.decide(stored[(key, "pass1@debug")], current)
            say(f"SAMPLE {key} against {against}: {'alike' if alike else reason}")
            if not alike:
                differing.append(f"{key}: {reason}")
        finally:
            _restored(originals)
    say(f"the sample against the table's tree: {20 - len(differing)} of 20 alike" + (f"; {'; '.join(differing)}: THE STORE IS VOID" if differing else ""))
    return not differing

if mode == "main":
    record_main() if record_from else main()
else:
    k, n = (int(part) for part in mode.split(":")[1].split("/"))
    sys.exit(worker(k, n) if mode.startswith("worker:") else fuzz_worker(k, n) if mode.startswith("fuzz:") else generator_worker(k, n) if mode.startswith("generator:") else recorder(k, n))
