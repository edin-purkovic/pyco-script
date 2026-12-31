#!/usr/bin/env python3
# tools/verification/gate.py: pyco-script's one gate for its heavy runs (AQ159). Every heavy run of ours, a driver's
# (verify.sh, presets.sh, the table's workers, long_fuzzes.py, coverage_long_runs.sh) and a development build or suite
# (gated.sh), takes a claim here before it starts and gives it back when it ends, so the drivers and development work
# are counted in one place and their sum never passes pyco-script's two (CLAUDE.md, the machine section's last bullet;
# 2026-11-10: a long fuzz at limit:2 beside 06-1's builds and suites, which no count saw, made three).
# - **The room:** each heavy process of ours, by path under its roots: a test binary (`.../pyco-script-<name>-tests`), a
#   `cmake --build` naming one of our directories, and a compile of our sources (`c++ ... <our path>`). Each belongs to
#   its nearest ancestor that holds a claim, or to no one (lldb and debugserver start the program as their child). A
#   holder counts the greater of its claims and its heavy processes, and the processes of no one count as they are, so
#   a driver that runs more than it claimed is counted at what it runs (AQ160: a holder's one claim had hidden every
#   process under it). A compile under a counted build is the build's; the other compiles of one owner count one,
#   however many; a test binary under another of the same owner, as a suite starts itself for a case, is that one's
#   (AQ165: a table worker's suite and its child counted two under one claim). A claim whose holder is gone (its pid
#   dead, or reused: the start time differs) is dropped.
# - **The pressure:** a claim is made only at a memory pressure level within the gate's ceiling, with swap not grown
#   since a reading at least a minute old (CLAUDE.md, the second amendment of 2026-11-03). Every acquire records its
#   reading, so a start soon after another waits for no new minute.
# - **The ceiling** `<gate>/ceiling` (AQ343, the user's word of 2026-11-20, CLAUDE.md at 169808f): the highest level a
#   claim is made at, read at every poll, `ceiling 2` or `ceiling clear` (1, the default). Level 4 is above any ceiling
#   it takes. A claim of a group that records a number (TIMED_GROUPS: a benchmark window, baseline.sh, a bound's
#   calibration) asks for level 1 whatever the ceiling, and a claim made above 1 says its level in its line, so a run
#   that then fails only by a load mark or a growth ratio is rerun at level 1 before it counts.
# - **One reading, then the claim:** the room, the level and the swap are read in the one locked section that writes the
#   claim, so no other start can fall between the reading and the launch (AQ159: long_fuzzes.py read its room, then
#   slept a minute for the swap, then launched, and twice made three).
# - **A group's own limit:** a claim names its group and the group's limit, `limit:1` for a long fuzz beside development
#   work, so the fuzz takes one slot and leaves the other.
# - **The pause file** `<gate>/pause`: while it is there no claim is made, so every tool stops at its next boundary (a
#   row, a fuzz process, a preset, a development step) and nothing running is stopped (AQ109; never SIGSTOP).
# - **The hold file** `<gate>/hold` (AQ268): while it is there the long runs' group, `long-fuzz`, makes no claim, so
#   long_fuzzes.py and coverage_long_runs.sh stop at their next process's boundary while everything else claims as it
#   would; a window for another session's quiet run waits for the long runs' processes alone.
# - **The hold now** (`hold now`, AQ305): the hold file with an end mark, the word `end`. Each long-fuzz process's own
#   driver (fuzz_run.py, coverage_long_runs.sh) sees it within seconds, ends its process's group and its binary's
#   processes by their whole command line, and gives no verdict for that run; once the hold is lifted it reruns the same
#   process whole, with the same seed, so a run is still a function of its seed and its binary (003/10 R17). A window
#   then waits seconds, not a process's whole length (005-08-2c: 14 min 22 s). `ends` exits 0 while the mark stands.
# - **Waiters in order** (AQ268): an acquire that waits registers in `<gate>/waiters` at its first wait, and a free slot
#   goes to the earliest live waiter that the room, the pause, the hold and its group's limit admit; a later one, or a
#   new one, waits behind it ("an earlier waiter goes first"). A waiter that has not polled for two minutes (a stopped
#   process) or whose holder is gone is passed over and dropped. (005-07-3c: a free slot went to whichever waiter polled
#   first, the table's worker before the auditor's probes.) The long runs yield (AQ327): a `long-fuzz` acquire waits
#   for every admitted waiter of another group, whenever it came, and no other group waits behind a `long-fuzz` one.
# - **The long runs' limit** `<gate>/long-limit` (AQ284): long_fuzzes.py and coverage_long_runs.sh read it at each
#   process's claim, in place of the `limit:N` they were started with, so a run begun at 1 beside development work is
#   raised to 2 when that work stops, or lowered back, without a restart. `long-limit N` writes it, refused above what
#   pyco-script's total leaves beside the claims of ours outside `long-fuzz` held as it is asked; `long-limit clear`
#   removes it.
# - **The roots** `<gate>/roots` (AQ503): the repository and its sessions' scratchpads, which `install` writes from
#   the repository the installing tree is in, so no machine's path is written in this file.
# The gate's directory is PYCO_SCRIPT_GATE, else DIRECTORY below; PYCO_SCRIPT_GATE_TOTAL, PYCO_SCRIPT_GATE_ROOTS
# (colon-separated, in the roots' place, so a run of ours elsewhere changes no count it expects) and
# PYCO_SCRIPT_GATE_LEVEL (the pressure level read) are for the self-test.
# Usage: python3 -I tools/verification/gate.py acquire <what> <group> <limit> <holder pid> [<log>]: waits, each wait
#   said to the log (or stderr), then prints the claim's path; `release <claim>`; `used`: the count and what makes it;
#   `pause`, `unpause`, `hold`, `hold now`, `unhold`, `ends`; `total <N>` or `total clear` (the total every claimant
#   reads); `ceiling <N>` or `ceiling clear` (1 or 2, AQ343); `long-limit <N>` or `clear`, `long-limit-of <default>`
#   (the limit now, printed); `install` (AQ338: this copy's self-test, then the copy installed beside the gate's state,
#   which every claimant runs through installed_gate.py); `self-test`: plants test binaries, builds, compiles and
#   development runs, held and not, and prints `gate self-test: passed` and exits 0, or names each failure and exits 1.
import fcntl, hashlib, json, os, re, shutil, signal, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
# AQ503: no machine's path is written here. The sessions' scratchpads are under the user's own directory of the
# sessions' temporary space, named by the user's id; the gate's directory is beside them, the same for every tree, so
# a run on a frozen copy claims where the repository's runs do.
SCRATCH = f"/private/tmp/claude-{os.getuid()}"
DIRECTORY = os.path.join(SCRATCH, "pyco-script-gate")
# The tree this file is in (a frozen copy's) when it is in one: the copy installed beside the gate's state (AQ338) is
# in none.
_TREE = os.path.realpath(os.path.join(HERE, "..", ".."))
TEST = re.compile(r"/pyco-script-[a-z-]+-tests(-switch)?$")
COMPILERS = {"c++", "cc", "clang", "clang++", "ld", "ar", "ranlib", "libtool"}

def _gate():
    return os.environ.get("PYCO_SCRIPT_GATE", DIRECTORY)

# pyco-script's total of heavy runs: the gate's `total` file when there is one (`total N`, `total clear`), so one setting
# holds for every claimant, a long run started earlier included; else PYCO_SCRIPT_GATE_TOTAL, else 2.
def _total():
    try:
        written = open(os.path.join(_gate(), "total")).read().split()
        if written and written[0].isdigit():
            return int(written[0])
    except OSError:
        pass
    return int(os.environ.get("PYCO_SCRIPT_GATE_TOTAL", "2"))

# The groups whose runs record a number (AQ343): their claims are made at level 1 alone, whatever the ceiling.
TIMED_GROUPS = {"timed"}

# The highest pressure level a claim is made at: the gate's `ceiling` file when it holds 1 or 2, else 1 (AQ343).
def _ceiling():
    try:
        written = open(os.path.join(_gate(), "ceiling")).read().split()
        if written and written[0] in ("1", "2"):
            return int(written[0])
    except OSError:
        pass
    return 1

# Whether a claim of `group` may be made at pressure `level` (sysctl's figure, as a string): within the ceiling, and at
# 1 alone for a group that records a number. The level is one the system gives, 1 or 2 here (AQ344 (c)): any other
# figure, a 0 or a 3 that no system gives, is refused, never read as within the ceiling.
def _level_admits(level, group):
    if level not in ("1", "2"):
        return False
    return int(level) <= (1 if group in TIMED_GROUPS else _ceiling())

# The files the gate starts by and is set by, each given today's time as a claim is made where it is older than a day:
# the system clears its temporary space of what stands unchanged for some days, however often it is read, and took
# `roots` so on 2026-12-31. A gate that nobody claims from for days may still go; what it then says is what to run.
KEPT = ("gate.py", "installed", "roots", "total", "ceiling", "long-limit")

def _freshen():
    for name in KEPT:
        path = os.path.join(_gate(), name)
        try:
            if time.time() - os.path.getmtime(path) > 86400:
                os.utime(path)
        except OSError:
            pass

def _in_tree(directory):
    return os.path.exists(os.path.join(directory, "tools", "verification", "gated.sh"))

# AQ503: the roots of the repository at `repository`: itself, and the scratchpads of the sessions working in it, both
# keyed by its path with every character that is no letter or digit written as a hyphen, as the sessions name them
# (audit/watchdog.sh's key), each to its end so the projects beside it never match.
def roots_of(repository, scratch=SCRATCH):
    repository = repository.rstrip("/")
    return [repository + "/", os.path.join(scratch, re.sub(r"[^A-Za-z0-9]", "-", repository)) + "/"]

# The repository a tree is in: the outermost directory from the tree up that holds the tools, where it is a git
# repository, so an audit copy inside the repository gives the repository; None for a tree in the sessions' scratch
# (a frozen copy, a clone), whose path keys no scratchpad of the repository's, and for a tree in no repository.
def repository_of(tree, scratch=SCRATCH):
    tree = os.path.realpath(tree)
    scratch = os.path.realpath(scratch)
    if tree == scratch or tree.startswith(scratch + "/"):
        return None
    found = None
    directory = tree
    while True:
        if _in_tree(directory):
            found = directory
        parent = os.path.dirname(directory)
        if parent == directory:
            break
        directory = parent
    return found if found and os.path.exists(os.path.join(found, ".git")) else None

# The roots `install` wrote beside the gate's state, one a line, read at every count as the total and the ceiling are.
def _written_roots():
    try:
        return [line.strip() for line in open(os.path.join(_gate(), "roots")) if line.strip()]
    except OSError:
        return []

def _write_roots(repository, scratch=SCRATCH):
    os.makedirs(_gate(), exist_ok=True)
    with open(os.path.join(_gate(), "roots.new"), "w") as out:
        out.write("".join(root + "\n" for root in roots_of(repository, scratch)))
    os.replace(os.path.join(_gate(), "roots.new"), os.path.join(_gate(), "roots"))

# Ours: PYCO_SCRIPT_GATE_ROOTS when given (the self-test's), else the roots install wrote, else, for a gate in a tree
# with none installed, its repository's; and the tree this file is in. A gate that finds no roots refuses to count,
# since counting none of ours would admit any claim.
def _roots(tree=_TREE, scratch=SCRATCH):
    given = [root.rstrip("/") + "/" for root in os.environ.get("PYCO_SCRIPT_GATE_ROOTS", "").split(":") if root]
    roots = given
    if not roots:
        repository = repository_of(tree, scratch) if _in_tree(tree) else None
        roots = _written_roots() or (roots_of(repository, scratch) if repository else [])
        roots = roots + ([tree + "/"] if _in_tree(tree) else [])
    if not roots:
        sys.exit(f"gate: no roots in {_gate()}/roots: run `gate.py install` from the repository (AQ503)")
    # A path given as /tmp/... is /private/tmp/... on macOS; both spellings are ours.
    return roots + [root[len("/private"):] for root in roots if root.startswith("/private/")]

def _ours(token, roots):
    return any(root in token for root in roots)

# Every process's pid, parent and arguments, split on spaces (none of our paths holds one).
def _processes():
    listed = subprocess.run(["ps", "-axo", "pid=,ppid=,args="], capture_output=True, text=True).stdout.split("\n")
    table = {}
    for line in listed:
        parts = line.split()
        if len(parts) >= 3 and parts[0].isdigit() and parts[1].isdigit():
            table[int(parts[0])] = (int(parts[1]), parts[2:])
    return table

def _kind(arguments, roots):
    program = arguments[0]
    name = os.path.basename(program)
    if TEST.search(program) and _ours(program, roots):
        return "test"
    if name == "cmake" and "--build" in arguments and any(_ours(argument, roots) for argument in arguments[1:]):
        return "build"
    if name in COMPILERS and any(_ours(argument, roots) for argument in arguments[1:]):
        return "compile"
    return None

def _ancestors(pid, table):
    seen = []
    while pid in table and pid not in seen and pid > 1:
        seen.append(pid)
        pid = table[pid][0]
    return seen

def _started(pid):
    return subprocess.run(["ps", "-o", "lstart=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()

def _claims():
    folder = os.path.join(_gate(), "claims")
    os.makedirs(folder, exist_ok=True)
    found = []
    for name in sorted(os.listdir(folder)):
        path = os.path.join(folder, name)
        try:
            claim = json.load(open(path))
        except (OSError, ValueError):
            continue
        claim["path"] = path
        found.append(claim)
    return found

# The live claims, the stale ones removed (under the lock). A claim made within another (AQ334, `within` its path) is
# that claim while it lives, so it is left out: it counts once, toward its group's limit and the total alike, and the
# processes under its holder belong to the outer claim's holder, their nearest ancestor that holds one.
def _live():
    live = []
    for claim in _claims():
        if _started(claim["holder"]) == claim["started"]:
            live.append(claim)
        else:
            try:
                os.remove(claim["path"])
            except FileNotFoundError:
                pass
    paths = {claim["path"] for claim in live}
    return [claim for claim in live if claim.get("within") not in paths]

# AQ334: the claim of `group` that a strict ancestor of `holder` holds, its nearest, or None. A run that claims under
# its own run's claim of the same group (gated.sh around snapshot.sh, whose builds claim through gated.sh again) is
# that run, so it is made at once, never waiting on its parent. The holder itself is no ancestor: long_fuzzes.py holds
# one claim a process under its own pid, each counted.
def _outer_claim(holder, group, live, table):
    for ancestor in _ancestors(holder, table)[1:]:
        for claim in live:
            if claim["holder"] == ancestor and claim["group"] == group:
                return claim
    return None

# The heavy runs in use: (count, the words saying what makes it).
def count(live):
    roots = _roots()
    table = _processes()
    claims_of = {}
    for claim in live:
        claims_of.setdefault(claim["holder"], []).append(claim)
    # Each heavy process to its owner: its nearest ancestor holding a claim, or None.
    found = {}
    for pid, (_, arguments) in table.items():
        kind = _kind(arguments, roots)
        if kind is None:
            continue
        lineage = _ancestors(pid, table)
        owner = next((ancestor for ancestor in lineage[1:] if ancestor in claims_of), None)
        found[pid] = (kind, owner, lineage)
    total = 0
    said = []
    for owner in list(claims_of) + [None]:
        mine = {pid: kind for pid, (kind, held_by, _) in found.items() if held_by == owner}
        builds = [pid for pid, kind in mine.items() if kind == "build"]
        # A test binary under another of the same owner, as a suite starts itself for a case, is that one's (AQ165).
        all_tests = {pid for pid, kind in mine.items() if kind == "test"}
        tests = [pid for pid in all_tests if not all_tests & set(found[pid][2][1:])]
        compiles = [pid for pid, kind in mine.items() if kind == "compile" and not set(builds) & set(found[pid][2])]
        heavy = len(tests) + len(builds) + (1 if compiles else 0)
        if owner is None:
            total += heavy
            said += [f"unclaimed test {table[pid][1][0]}" for pid in tests] + [f"unclaimed build {' '.join(table[pid][1][:4])}" for pid in builds]
            said += [f"unclaimed compiles ({len(compiles)} processes)"] if compiles else []
            continue
        claimed = claims_of[owner]
        total += max(len(claimed), heavy)
        said += [f"claim {claim['group']}: {claim['what']}" for claim in claimed]
        if heavy > len(claimed):
            said.append(f"{heavy} heavy processes under holder {owner}'s {len(claimed)} claim(s)")
    return total, said

class _locked:
    def __enter__(self):
        os.makedirs(_gate(), exist_ok=True)
        self.file = open(os.path.join(_gate(), "lock"), "w")
        fcntl.flock(self.file, fcntl.LOCK_EX)
        return self

    def __exit__(self, *_):
        fcntl.flock(self.file, fcntl.LOCK_UN)
        self.file.close()

def pressure():
    # PYCO_SCRIPT_GATE_LEVEL stands for the machine's level in the self-test's own runs (gated.sh's case), so its
    # verdict is the gate's and not the machine's (AQ343: at level 2 the case had waited out its 30 s); read only in a
    # gate of its own, never the installed one's directory (AQ344 (b)), so no variable set gets a real claim past it.
    planted = os.path.realpath(_gate()) != os.path.realpath(DIRECTORY)
    level = (os.environ.get("PYCO_SCRIPT_GATE_LEVEL") if planted else None) or subprocess.run(["sysctl", "-n", "kern.memorystatus_vm_pressure_level"], capture_output=True, text=True).stdout.strip()
    used = re.search(r"used = ([0-9.]+)M", subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout)
    return level, float(used.group(1)) if used else 0.0

# The readings kept, the newest last: (time, level, swap). The newest a minute to fifteen minutes old is compared.
def _readings():
    path = os.path.join(_gate(), "readings.txt")
    kept = []
    for line in open(path).read().split("\n") if os.path.exists(path) else []:
        parts = line.split()
        if len(parts) == 3:
            kept.append((float(parts[0]), parts[1], float(parts[2])))
    return kept

def _record(readings, reading):
    kept = (readings + [reading])[-200:]
    path = os.path.join(_gate(), "readings.txt")
    with open(path + ".new", "w") as out:
        out.write("".join(f"{when:.0f} {level} {swap:.2f}\n" for when, level, swap in kept))
    os.replace(path + ".new", path)

def paused():
    return os.path.exists(os.path.join(_gate(), "pause"))

def on_hold():
    return os.path.exists(os.path.join(_gate(), "hold"))

# Whether the hold has the end mark (AQ305): the long-fuzz processes running end now, not at their boundary.
def hold_ends():
    try:
        return open(os.path.join(_gate(), "hold")).read().split()[:1] == ["end"]
    except OSError:
        return False

# The long runs' limit now: the written one, else `default`, the one their run was started with (AQ284).
def long_limit(default):
    try:
        return int(open(os.path.join(_gate(), "long-limit")).read().split()[0])
    except (OSError, ValueError, IndexError):
        return default

# Writes the long runs' limit, or says why not: at least 1, and no more than the total leaves beside the claims of ours
# held outside `long-fuzz`.
def set_long_limit(limit):
    with _locked():
        others = sum(1 for claim in _live() if claim["group"] != "long-fuzz")
        if limit < 1 or limit > _total() - others:
            return f"long-limit {limit} refused: at least 1, and at most {_total() - others}, pyco-script's {_total()} less {others} claim(s) of ours outside long-fuzz"
        os.makedirs(_gate(), exist_ok=True)
        open(os.path.join(_gate(), "long-limit"), "w").write(f"{limit}\n")
        return None

# Why a claim of `group` at `limit` can't be made now for the room, the pause and the hold alone, or None.
def _refusal(group, limit, live, used, said):
    in_group = sum(1 for claim in live if claim["group"] == group)
    if paused():
        return "the pause file is there"
    if group == "long-fuzz" and on_hold():
        return "the hold file is there: the long runs wait at their boundary"
    if used + 1 > _total():
        return f"{used} of pyco-script's {_total()} heavy runs in use: {'; '.join(said)}"
    if in_group + 1 > limit:
        return f"{in_group} of {group}'s {limit} in use"
    return None

# The waiters registered, in order, each a dict with its file's path; those whose holder is gone, or that have not
# polled for two minutes of `now`, dropped.
def _waiters(now):
    folder = os.path.join(_gate(), "waiters")
    os.makedirs(folder, exist_ok=True)
    kept = []
    for name in sorted(os.listdir(folder)):
        path = os.path.join(folder, name)
        try:
            waiter = json.load(open(path))
        except (OSError, ValueError):
            continue
        if _started(waiter["holder"]) != waiter["started"] or now - waiter["polled"] > 120:
            try:
                os.remove(path)
            except FileNotFoundError:
                pass
            continue
        waiter["path"] = path
        kept.append(waiter)
    return kept

def _say_to(log):
    def say(line):
        text = time.strftime("%Y-%m-%d %H:%M:%S ") + line + "\n"
        if log:
            with open(log, "a") as out:
                out.write(text)
        else:
            sys.stderr.write(text)
    return say

# Whether `waiter` goes before an acquire of `group` whose own waiter file is `mine` (None while it has not waited).
# The earliest waiter goes first: one registered before this one, or any when this one is new (AQ268). The long runs
# yield (AQ327): a `long-fuzz` acquire goes after every waiter of another group, whenever it came, and no other group
# waits behind a `long-fuzz` waiter, so the stage in hand never waits for a long run's next process (005-09-4: the
# sanitize suites waited 15 min 54 s while the coverage hour's next process, waiting longer, took each free slot).
def _goes_first(waiter, group, mine):
    if waiter["path"] == mine:
        return False
    if (waiter["group"] == "long-fuzz") != (group == "long-fuzz"):
        return group == "long-fuzz"
    return mine is None or waiter["path"] < mine

# Waits until `what`, of `group`, fits beside every heavy run of ours and the machine allows it, then claims its slot
# for `holder` (a pid among the run's ancestors, alive while it runs) and returns the claim's path; or returns None once
# `stop()` is true (a table worker whose rows are all taken). Each kind of wait is said when it begins and every five
# minutes; the claim is said with what it was made beside.
def acquire(what, group, limit, holder, say, stop=None, read=pressure, sleep=time.sleep, clock=time.time):
    mine = [None]
    try:
        return _acquire(what, group, limit, holder, say, stop, read, sleep, clock, mine)
    finally:
        if mine[0] is not None:
            with _locked():
                try:
                    os.remove(mine[0])
                except FileNotFoundError:
                    pass

def _acquire(what, group, limit, holder, say, stop, read, sleep, clock, mine):
    told = ("", 0.0)
    started = _started(holder)
    if not started:
        raise SystemExit(f"gate: the holder {holder} is not running")
    while True:
        if stop is not None and stop():
            return None
        with _locked():
            _freshen()
            live = _live()
            outer = _outer_claim(holder, group, live, _processes())
            if outer is not None:
                folder = os.path.join(_gate(), "claims")
                path = os.path.join(folder, f"{group}-{holder}-{int(clock() * 1000)}.json")
                with open(path + ".new", "w") as out:
                    json.dump({"what": what, "group": group, "holder": holder, "started": started, "made": clock(), "within": outer["path"]}, out)
                os.replace(path + ".new", path)
                say(f"gate: {what} claims within its run's claim, {outer['what']} (holder {outer['holder']}), counted once (AQ334)")
                return path
            used, said = count(live)
            level, swap = read()
            now = clock()
            readings = _readings()
            _record(readings, (now, level, swap))
            earlier = [reading for reading in readings if 60 <= now - reading[0] <= 900]
            refused = _refusal(group, limit, live, used, said)
            # A waiter goes first only when it could claim now, the level included (AQ344 (d)): a timed waiter at level
            # 2 holds no later claim the level admits back, as one held every other at 15:13 on 2026-11-20.
            ahead = [waiter for waiter in _waiters(now) if _goes_first(waiter, group, mine[0]) and
                     _refusal(waiter["group"], waiter["limit"], live, used, said) is None and _level_admits(level, waiter["group"])]
            if refused:
                reason = refused
            elif ahead:
                reason = f"{'a waiter of another group' if ahead[0]['group'] != group else 'an earlier waiter'} goes first: {ahead[0]['what']}"
            elif not _level_admits(level, group):
                reason = f"memory pressure level {level}, above {'1, a timed claim' if group in TIMED_GROUPS else f'the ceiling {_ceiling()}'}"
            elif not earlier:
                reason = "no swap reading a minute old yet"
            elif swap > earlier[-1][2]:
                reason = f"swap grew, {earlier[-1][2]:.0f} then {swap:.0f} MB"
            else:
                folder = os.path.join(_gate(), "claims")
                path = os.path.join(folder, f"{group}-{holder}-{int(now * 1000)}.json")
                with open(path + ".new", "w") as out:
                    json.dump({"what": what, "group": group, "holder": holder, "started": started, "made": now}, out)
                os.replace(path + ".new", path)
                above = f", above 1 by the ceiling {_ceiling()} (AQ343): a failure by a load mark or a growth ratio reruns at level 1" if level != "1" else ""
                say(f"gate: {what} claims its slot beside {used} of {_total()} ({'; '.join(said) or 'nothing'}); pressure level {level}{above}, swap {swap:.0f} MB")
                return path
            # Registered at its first wait, its poll's time kept, so the waiters behind it see it alive (AQ268).
            if mine[0] is None:
                folder = os.path.join(_gate(), "waiters")
                os.makedirs(folder, exist_ok=True)
                mine[0] = os.path.join(folder, f"{int(now * 1000):016d}-{holder}-{os.getpid()}.json")
            with open(mine[0] + ".new", "w") as out:
                json.dump({"what": what, "group": group, "limit": limit, "holder": holder, "started": started, "polled": now}, out)
            os.replace(mine[0] + ".new", mine[0])
        kind = reason.split(",")[0].split(":")[0]
        if kind != told[0] or now - told[1] >= 300:
            say(f"gate: {what} waits: {reason}")
            told = (kind, now)
        sleep(10)

def release(path):
    with _locked():
        try:
            os.remove(path)
        except FileNotFoundError:
            pass

def held(group):
    with _locked():
        return sum(1 for claim in _live() if claim["group"] == group)

def used():
    with _locked():
        return count(_live())

# ---- the self-test ------------------------------------------------------------------------------------------------

def self_test():
    failures = []
    work = tempfile.mkdtemp(prefix="gate_self_test_")
    os.environ["PYCO_SCRIPT_GATE"] = os.path.join(work, "gate")
    os.environ["PYCO_SCRIPT_GATE_ROOTS"] = os.path.join(work, "ours")
    os.environ["PYCO_SCRIPT_GATE_TOTAL"] = "2"
    ours = os.path.join(work, "ours")
    os.makedirs(ours)
    # The total: the gate's file over the environment, and the environment's again once it is cleared.
    main(["total", "4"])
    if _total() != 4:
        failures.append(f"the total file's 4 read as {_total()}")
    main(["total", "clear"])
    if _total() != 2:
        failures.append(f"the cleared total read as {_total()}, not the environment's 2")
    # AQ503: the roots. A repository's are itself and its scratchpads' key; a copy inside it gives the repository, a
    # tree in the scratch or in no repository none; the roots written beside the gate are read in the environment's
    # absence, with the tree this file is in, and a gate with none of either refuses to count.
    scratch = os.path.join(work, "scratch")
    if roots_of("/a/b.c-d_e/", scratch) != ["/a/b.c-d_e/", os.path.join(scratch, "-a-b-c-d-e") + "/"]:
        failures.append(f"a repository's roots must be itself and its key: {roots_of('/a/b.c-d_e/', scratch)}")
    repository = os.path.realpath(os.path.join(work, "repository"))
    for tree in (repository, os.path.join(repository, "audit", "copy"), os.path.join(scratch, "copy")):
        os.makedirs(os.path.join(tree, "tools", "verification"))
        open(os.path.join(tree, "tools", "verification", "gated.sh"), "w").close()
    # Each a git repository but the last: a clone in the scratch is refused by its place, a tree in no repository by
    # the want of one.
    os.makedirs(os.path.join(repository, ".git"))
    os.makedirs(os.path.join(scratch, "copy", ".git"))
    os.makedirs(os.path.join(work, "nowhere", "tools", "verification"))
    open(os.path.join(work, "nowhere", "tools", "verification", "gated.sh"), "w").close()
    for tree, expected in ((repository, repository), (os.path.join(repository, "audit", "copy"), repository),
                           (os.path.join(scratch, "copy"), None), (os.path.join(work, "nowhere"), None)):
        if repository_of(tree, scratch) != expected:
            failures.append(f"the repository of {tree} must be {expected}, not {repository_of(tree, scratch)}")
    # Written for another repository than the copy's, so the written roots are seen to be read over the copy's own.
    _write_roots("/written/repository", scratch)
    if _written_roots() != roots_of("/written/repository", scratch):
        failures.append(f"the roots written must read back: {_written_roots()}")
    del os.environ["PYCO_SCRIPT_GATE_ROOTS"]
    try:
        copy = os.path.join(repository, "audit", "copy")
        if _roots(copy, scratch)[:3] != roots_of("/written/repository", scratch) + [copy + "/"]:
            failures.append(f"the written roots and the tree must be read with no roots given: {_roots(copy, scratch)}")
        os.remove(os.path.join(_gate(), "roots"))
        if _roots(copy, scratch)[:3] != roots_of(repository, scratch) + [copy + "/"]:
            failures.append(f"a tree's gate with none installed must take its repository's: {_roots(copy, scratch)}")
        try:
            _roots(work, scratch)
            failures.append("a gate in no tree with no roots written must refuse to count")
        except SystemExit:
            pass
    finally:
        os.environ["PYCO_SCRIPT_GATE_ROOTS"] = ours
    # One sleeper, any arguments, run under the names of the heavy kinds: a test binary of ours, one of another tree's,
    # a build naming our build directory, a compile of our source. Given `--then <program> <arguments...>`, it starts
    # that as its child first, as a build starts its compiles.
    source = os.path.join(work, "sleeper.c")
    open(source, "w").write("#include <string.h>\n#include <unistd.h>\nint main(int count, char **arguments) {\n"
                            "    for (int k = 1; k + 1 < count; k++) {\n"
                            "        if (strcmp(arguments[k], \"--then\") == 0 && fork() == 0) {\n"
                            "            execv(arguments[k + 1], arguments + k + 1);\n"
                            "            _exit(1);\n"
                            "        }\n"
                            "    }\n"
                            "    sleep(60);\n"
                            "    return 0;\n"
                            "}\n")
    sleeper = os.path.join(work, "sleeper")
    if subprocess.run(["cc", "-o", sleeper, source], capture_output=True).returncode != 0:
        print("gate self-test: FAILED: the sleeper did not build")
        return 1
    def named(directory, name):
        os.makedirs(directory, exist_ok=True)
        path = os.path.join(directory, name)
        subprocess.run(["cp", sleeper, path], check=True)
        return path
    test = named(os.path.join(ours, "build", "bin"), "pyco-script-spec-tests")
    other = named(os.path.join(work, "theirs", "bin"), "pyco-script-spec-tests")
    cmake = named(os.path.join(work, "tools"), "cmake")
    compiler = named(os.path.join(work, "tools"), "cc")
    started = []
    def start(arguments, **options):
        process = subprocess.Popen(arguments, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True, **options)
        started.append(process)
        time.sleep(0.3)
        return process
    # Each planted process leads a group of its own, ended whole; a program under lldb, which debugserver starts in a
    # session of its own, is ended by its path.
    def stop(process):
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
        process.wait()
    # Every process of a planted binary ended by its path, waited for until none is listed.
    def gone(path):
        deadline = time.time() + 10
        while time.time() < deadline and subprocess.run(["pgrep", "-f", f"^{path}( |$)"], capture_output=True).returncode == 0:
            subprocess.run(["pkill", "-9", "-f", f"^{path}( |$)"])
            time.sleep(0.2)
    def expect(number, why):
        got, said = used()
        if got != number:
            failures.append(f"{why}: {number} in use, not {got} ({'; '.join(said)})")
    level = ["1"]
    swap = [100.0]
    clock = [10000.0]
    def read():
        return level[0], swap[0]
    def advance(seconds):
        clock[0] += seconds
    said = []
    def quick(what, group, limit, holder, stop=None, rounds=3):
        # An acquire that gives up after `rounds` sleeps of 10 s, each a minute of the clock: None when it waited.
        slept = [0]
        def sleeping(_):
            slept[0] += 1
            advance(60)
        def given_up():
            return slept[0] >= rounds or (stop is not None and stop())
        return acquire(what, group, limit, holder, said.append, stop=given_up, read=read, sleep=sleeping, clock=lambda: clock[0])
    try:
        expect(0, "nothing running")
        planted = start([test, "--seed=1"])
        expect(1, "a test binary of ours")
        foreign = start([other])
        expect(1, "another tree's test binary is not ours")
        stop(foreign)
        build = start([cmake, "--build", os.path.join(ours, "build"), "-j", "4"])
        expect(2, "a test binary and a build of ours")
        # A compile under the build is the build's; one alone counts one, however many.
        under = start(["/bin/sh", "-c", f"{compiler} -c {ours}/a.cpp & {compiler} -c {ours}/b.cpp & wait"])
        expect(3, "a compile alone counts one beside the test and the build")
        stop(under)
        expect(2, "the compiles ended")
        stop(build)
        expect(1, "the build ended")
        # A compile under a counted build is the build's: the build counts one, not two.
        nested = start([cmake, "--build", os.path.join(ours, "build"), "--then", compiler, "-c", os.path.join(ours, "c.cpp")])
        expect(2, "a build with a compile under it, beside the test")
        stop(nested)
        # AQ165: a test binary started by a test binary, as a suite starts itself for a case, is its parent's: one.
        parent = start([test, "--then", test, "--seed=3"])
        expect(2, "a test binary with a test binary under it counts one, beside the first test")
        stop(parent)
        stop(planted)
        expect(0, "everything ended")
        # The first claim waits for a reading a minute old, then is made.
        holder = start(["/bin/sh", "-c", "sleep 60"])
        # Each file that the gate keeps, five days old, is of today once a claim is made.
        for name in KEPT:
            with open(os.path.join(_gate(), name), "w") as out:
                out.write("1" if name == "ceiling" else "4" if name == "total" else "")
            os.utime(os.path.join(_gate(), name), (time.time() - 5 * 86400,) * 2)
        first = quick("a development build", "dev", 1, holder.pid)
        for name in KEPT:
            if time.time() - os.path.getmtime(os.path.join(_gate(), name)) > 3600:
                failures.append(f"a claim must freshen the gate's `{name}`")
            os.remove(os.path.join(_gate(), name))
        if first is None:
            failures.append(f"a claim with room and a flat swap must be made within a minute's readings: {said[-3:]}")
        expect(1, "one claim")
        # Its holder's test binary under lldb, as the tools run them: held by the claim, so still one.
        lldb = start(["/bin/sh", "-c", f"perl -e 'alarm 50; exec @ARGV' lldb --batch -o 'process launch -X false' -k 'process kill' -k quit -- {test} < /dev/null > /dev/null 2>&1"])
        deadline = time.time() + 20
        while time.time() < deadline and subprocess.run(["pgrep", "-f", f"^{test}$"], capture_output=True).returncode != 0:
            time.sleep(0.5)
        if subprocess.run(["pgrep", "-f", f"^{test}$"], capture_output=True).returncode != 0:
            failures.append("the test binary under lldb did not start within 20 s")
        if first is not None:
            os.remove(first)
        # The holder of the lldb run is the shell above: claim it for that shell, made with the clock as it is.
        quick("a suite under lldb", "dev", 2, lldb.pid)
        expect(1, "a claimed test binary under lldb and debugserver counts once")
        # AQ160: a holder running more than it claimed counts what it runs: two test binaries under one claim's holder.
        # The claim is made first, while its holder sleeps; then the holder starts both.
        two = start(["/bin/sh", "-c", f"sleep 3; {test} --seed=5 & {test} --seed=6 & wait"])
        one = quick("one claim for two suites", "dev", 2, two.pid)
        if one is None:
            failures.append(f"the claim for two suites must be made beside the lldb suite's: {said[-2:]}")
        time.sleep(4)
        expect(3, "two test binaries under a holder with one claim count two, beside the lldb suite's one")
        if one is not None:
            os.remove(one)
        stop(two)
        # A second claim fits the total; a third does not, and waits; the group's own limit holds below the total.
        second = quick("a long fuzz process", "long-fuzz", 1, holder.pid)
        if second is None:
            failures.append("a second claim must fit within two")
        expect(2, "two claims")
        if quick("a third", "dev", 2, holder.pid) is not None:
            failures.append("a third claim must not fit within two")
        if second is not None:
            os.remove(second)
        if quick("a second long fuzz process", "long-fuzz", 1, holder.pid) is None:
            failures.append("a long-fuzz claim must fit at limit 1 when none is held")
        if quick("a third long fuzz process", "long-fuzz", 1, holder.pid) is not None:
            failures.append("a group at its own limit must wait though the total has room")
        stop(lldb)
        gone(test)
        # A dead holder's claims are dropped.
        stop(holder)
        expect(0, "a dead holder's claims are dropped")
        # AQ334: a claim of its group under a strict ancestor's claim is made at once and counted once; one of another
        # group under it counts as its own.
        outer = start(["/bin/sh", "-c", "sleep 60 & wait"])
        inner = int(subprocess.run(["pgrep", "-P", str(outer.pid)], capture_output=True, text=True).stdout.split()[0])
        held_by_outer = quick("a run that claims", "dev", 1, outer.pid)
        if held_by_outer is None:
            failures.append(f"the outer claim must be made: {said[-2:]}")
        expect(1, "the outer claim")
        within = quick("a claim within it", "dev", 1, inner, rounds=1)
        if within is None:
            failures.append(f"a claim of its group under an ancestor's claim must be made at once: {said[-2:]}")
        expect(1, "a claim within its run's claim counts once")
        other_group = quick("another group's under it", "long-fuzz", 1, inner, rounds=1)
        if other_group is None:
            failures.append(f"another group's claim under it must fit beside the one: {said[-2:]}")
        expect(2, "another group's claim under it counts as its own")
        for made in (within, other_group, held_by_outer):
            if made is not None:
                os.remove(made)
        stop(outer)
        expect(0, "the nested runs ended")
        # The room is read in the locked section that writes the claim, not before a wait: two test binaries started
        # after an acquire began, while it waited for its minute's reading, hold the claim back.
        holder = start(["/bin/sh", "-c", "sleep 60"])
        planted_late = []
        def plant_after_the_first_reading():
            if len(said) and not planted_late:
                planted_late.append(start([test, "--seed=2"]))
                planted_late.append(start([test, "--seed=3"]))
            return False
        said.clear()
        _record([], (clock[0] - 30, "1", swap[0]))
        if quick("a claim with two starts during its wait", "dev", 2, holder.pid, stop=plant_after_the_first_reading, rounds=4) is not None:
            failures.append("a claim must not be made when two unclaimed test binaries started during its wait")
        gone(test)
        # Pressure above 1 and swap grown each hold a claim back; the pause file holds it back too.
        level[0] = "2"
        if quick("a claim at level 2", "dev", 2, holder.pid) is not None:
            failures.append("a claim must not be made at pressure level 2")
        # The ceiling (AQ343): at 2 a claim is made at level 2 and says so; level 4 is refused; a timed claim is not.
        open(os.path.join(_gate(), "ceiling"), "w").write("2\n")
        said.clear()
        at_two = quick("a claim at level 2 under the ceiling 2", "dev", 2, holder.pid)
        if at_two is None:
            failures.append(f"a claim must be made at level 2 under the ceiling 2: {said[-2:]}")
        else:
            if not any("pressure level 2, above 1 by the ceiling 2" in line for line in said):
                failures.append(f"a claim at level 2 must say its level: {said[-1:]}")
            os.remove(at_two)
        timed = quick("a timed claim at level 2 under the ceiling 2", "timed", 1, holder.pid)
        if timed is not None:
            failures.append("a claim that records a number must not be made at level 2, whatever the ceiling")
            os.remove(timed)
        level[0] = "4"
        if quick("a claim at level 4 under the ceiling 2", "dev", 2, holder.pid) is not None:
            failures.append("a claim must not be made at pressure level 4")
        # AQ344 (c): a figure the system does not give is no level within the ceiling.
        for figure in ("0", "3", ""):
            level[0] = figure
            if quick(f"a claim at the figure {figure!r} under the ceiling 2", "dev", 2, holder.pid, rounds=1) is not None:
                failures.append(f"a claim must not be made at a pressure figure the system does not give, {figure!r}")
        # AQ344 (d): a timed waiter the level refuses, registered first, goes before no claim the level admits.
        level[0] = "2"
        folder = os.path.join(_gate(), "waiters")
        os.makedirs(folder, exist_ok=True)
        planted_waiter = os.path.join(folder, f"{int(clock[0] * 1000) - 5000:016d}-{holder.pid}-1.json")
        json.dump({"what": "a timed waiter at level 2", "group": "timed", "limit": 1, "holder": holder.pid, "started": _started(holder.pid), "polled": clock[0]}, open(planted_waiter, "w"))
        said.clear()
        behind = quick("a claim behind a timed waiter at level 2", "dev", 2, holder.pid, rounds=1)
        if behind is None:
            failures.append(f"a timed waiter the level refuses must not hold back a claim it admits: {said[-1:]}")
        else:
            os.remove(behind)
        os.remove(planted_waiter)
        # AQ344 (a): swap grown is refused at level 2 under the ceiling too, as at 1.
        advance(120)
        swap[0] += 100.0
        if quick("a claim at level 2 with swap grown", "dev", 2, holder.pid, rounds=1) is not None:
            failures.append("a claim must not be made at level 2 while swap grew, whatever the ceiling")
        os.remove(os.path.join(_gate(), "ceiling"))
        level[0] = "1"
        advance(120)
        swap[0] = 900.0
        if quick("a claim with swap grown", "dev", 2, holder.pid, rounds=1) is not None:
            failures.append("a claim must not be made while swap grew since the reading a minute old")
        open(os.path.join(_gate(), "pause"), "w").close()
        if quick("a claim while paused", "dev", 2, holder.pid) is not None:
            failures.append("a claim must not be made while the pause file is there")
        os.remove(os.path.join(_gate(), "pause"))
        # The hold file holds the long runs' group back and no other (AQ268).
        open(os.path.join(_gate(), "hold"), "w").close()
        if quick("a long fuzz process on hold", "long-fuzz", 1, holder.pid) is not None:
            failures.append("a long-fuzz claim must not be made while the hold file is there")
        beside = quick("a development run beside the hold", "dev", 2, holder.pid)
        if beside is None:
            failures.append(f"a development claim must be made while the hold file is there: {said[-3:]}")
        else:
            os.remove(beside)
        if hold_ends():
            failures.append("a plain hold must not carry the end mark")
        # The hold now (AQ305): a hold too, with the end mark the processes' drivers end their runs by.
        if main(["hold", "now"]) != 0 or not hold_ends() or main(["ends"]) != 0:
            failures.append("`hold now` must write the end mark, and `ends` see it")
        if quick("a long fuzz process on hold now", "long-fuzz", 1, holder.pid) is not None:
            failures.append("a long-fuzz claim must not be made while the hold now is there")
        main(["unhold"])
        if hold_ends() or main(["ends"]) != 1:
            failures.append("the end mark must go with the hold")
        # The long runs' limit (AQ284): the run's own until one is written; written within the total; refused above
        # it, and above what a claim of ours outside long-fuzz leaves.
        if long_limit(1) != 1 or set_long_limit(2) is not None or long_limit(1) != 2:
            failures.append("long-limit 2 must be written with nothing of ours held, and read back")
        if set_long_limit(3) is None or set_long_limit(0) is None:
            failures.append("long-limit must be refused above pyco-script's total and below 1")
        developing = quick("a development run beside long-limit", "dev", 2, holder.pid)
        if developing is None:
            failures.append(f"a development claim must be made beside a written long-limit: {said[-3:]}")
        else:
            if set_long_limit(2) is None:
                failures.append("long-limit 2 must be refused while a development claim is held")
            if set_long_limit(1) is not None:
                failures.append("long-limit 1 must be written beside a development claim")
            os.remove(developing)
        main(["long-limit", "clear"])
        if long_limit(1) != 1:
            failures.append("`long-limit clear` must give the run's own limit back")
        # Waiters in order (AQ268): an earlier live waiter the room admits goes first; a stale one or one of a gone
        # holder does not.
        waiters = os.path.join(_gate(), "waiters")
        os.makedirs(waiters, exist_ok=True)
        early = os.path.join(waiters, f"{0:016d}-{holder.pid}-1.json")
        json.dump({"what": "an earlier waiter", "group": "dev", "limit": 2, "holder": holder.pid, "started": _started(holder.pid), "polled": clock[0] + 1000}, open(early, "w"))
        if quick("a later claim", "dev", 2, holder.pid, rounds=1) is not None:
            failures.append("a claim must wait while an earlier waiter the room admits is waiting")
        if not any("an earlier waiter goes first" in line for line in said[-3:]):
            failures.append(f"the wait behind an earlier waiter must be said: {said[-3:]}")
        json.dump({"what": "a stale waiter", "group": "dev", "limit": 2, "holder": holder.pid, "started": _started(holder.pid), "polled": clock[0] - 1000}, open(early, "w"))
        stale = quick("a claim behind a stale waiter", "dev", 2, holder.pid)
        if stale is None:
            failures.append(f"a waiter that has not polled for two minutes must be passed over: {said[-3:]}")
        else:
            os.remove(stale)
        if os.path.exists(early) or os.listdir(waiters):
            failures.append(f"the stale waiter and every finished acquire's entry must be gone: {os.listdir(waiters)}")
        # The long runs yield (AQ327): a long-fuzz claim waits for a development waiter that came after it, and a
        # development claim does not wait for a long-fuzz waiter that came before it.
        later = os.path.join(waiters, f"{9 * 10 ** 15:016d}-{holder.pid}-2.json")
        json.dump({"what": "a later development waiter", "group": "dev", "limit": 2, "holder": holder.pid, "started": _started(holder.pid), "polled": clock[0] + 1000}, open(later, "w"))
        # Two polls: at its first a new acquire yields to any waiter, so only its second, registered before the
        # development waiter's file, tells the long runs' rule from the order alone.
        yielded = quick("a long fuzz process", "long-fuzz", 1, holder.pid, rounds=2)
        if yielded is not None:
            failures.append("a long-fuzz claim must wait while a waiter of another group is waiting, even one that came after it")
            os.remove(yielded)
        if not any("a waiter of another group goes first" in line for line in said[-3:]):
            failures.append(f"the long run's wait behind another group must be said: {said[-3:]}")
        os.remove(later)
        json.dump({"what": "an earlier long fuzz waiter", "group": "long-fuzz", "limit": 1, "holder": holder.pid, "started": _started(holder.pid), "polled": clock[0] + 1000}, open(early, "w"))
        beside = quick("a development claim behind a long fuzz waiter", "dev", 2, holder.pid)
        if beside is None:
            failures.append(f"a development claim must not wait behind a long-fuzz waiter: {said[-3:]}")
        else:
            os.remove(beside)
        os.remove(early)
        if os.listdir(waiters):
            failures.append(f"every finished acquire's entry must be gone after the long runs' cases: {os.listdir(waiters)}")
        made = quick("a claim after the pause", "dev", 2, holder.pid)
        if made is None:
            failures.append(f"a claim must be made once the pause ends and the swap is flat: {said[-3:]}")
        # gated.sh: a development run holds its claim while it runs and gives it back at its end.
        if made is not None:
            os.remove(made)
        log = os.path.join(work, "dev.log")
        env = dict(os.environ, PYCO_SCRIPT_GATE_LEVEL="1")
        clock[0] = time.time()
        _record(_readings(), (time.time() - 120, "1", 1e9))
        gated = start(["bash", os.path.join(HERE, "gated.sh"), log, "a planted development suite", "dev", "1", test, "--seed=4"], env=env)
        deadline = time.time() + 30
        while time.time() < deadline and held("dev") == 0:
            time.sleep(0.5)
        expect(1, "a development run through gated.sh, its test binary held by its claim")
        gone(test)
        try:
            gated.wait(timeout=30)
        except subprocess.TimeoutExpired:
            failures.append("gated.sh must end within 30 s of its command")
            stop(gated)
        expect(0, "gated.sh gives its claim back at its end")
        text = open(log).read() if os.path.exists(log) else ""
        if "begins: a planted development suite" not in text or "ends: a planted development suite" not in text:
            failures.append(f"gated.sh must log its run's start and end: {text[-300:]}")
        stop(holder)
    except Exception as error:
        failures.append(f"the self-test failed in itself: {type(error).__name__}: {error}")
    finally:
        for process in started:
            stop(process)
        for name in (test, compiler, cmake, other):
            gone(name)
        subprocess.run(["rm", "-rf", work])
    for failure in failures:
        print(f"gate self-test: FAILED: {failure}")
    print("gate self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

# AQ338: the gate every claimant runs is one installed copy, `<gate>/gate.py` beside the gate's state, so a run started on
# older bytes is judged by the newest rules and not its own tree's (005-10-2: stage 09's long fuzzes, on 3391357's gate,
# took a slot ahead of the whole cut's waiters). `install`, from a tree's copy, runs that copy's self-test and installs it
# once it passes, recording its sha256 and source in `<gate>/installed`; installed_gate.py gives every claimant its path.
def install():
    source = os.path.abspath(__file__)
    if os.path.realpath(HERE) == os.path.realpath(_gate()):
        print("gate: install runs from a tree's copy, never the installed one")
        return 1
    repository = repository_of(_TREE)
    if repository is None:
        print(f"gate: install runs from the repository or a copy inside it, not {_TREE} (AQ503: its roots are written "
              "from the repository's path)")
        return 1
    test = subprocess.run([sys.executable, "-I", source, "self-test"], capture_output=True, text=True)
    if test.returncode != 0 or "gate self-test: passed" not in test.stdout:
        print(test.stdout[-2000:] + test.stderr[-1000:])
        print(f"gate: {source} not installed: its self-test did not pass")
        return 1
    os.makedirs(_gate(), exist_ok=True)
    target = os.path.join(_gate(), "gate.py")
    with _locked():
        shutil.copyfile(source, target + ".new")
        os.replace(target + ".new", target)
        digest = hashlib.sha256(open(target, "rb").read()).hexdigest()
        with open(os.path.join(_gate(), "installed.new"), "w") as out:
            out.write(f"{digest} {source} {time.strftime('%Y-%m-%d %H:%M:%S')}\n")
        os.replace(os.path.join(_gate(), "installed.new"), os.path.join(_gate(), "installed"))
        _write_roots(repository)
    print(f"gate: installed {target} from {source}, sha256 {digest}, its self-test passed; its roots "
          f"{' '.join(roots_of(repository))}")
    return 0

def main(arguments):
    if arguments == ["self-test"]:
        return self_test()
    if arguments == ["install"]:
        return install()
    if len(arguments) in (5, 6) and arguments[0] == "acquire":
        path = acquire(arguments[1], arguments[2], int(arguments[3]), int(arguments[4]), _say_to(arguments[5] if len(arguments) == 6 else None))
        print(path)
        return 0
    if len(arguments) == 2 and arguments[0] == "release":
        release(arguments[1])
        return 0
    if arguments == ["used"]:
        number, said = used()
        print(f"{number}: {'; '.join(said) or 'nothing'}")
        return 0
    if len(arguments) == 2 and arguments[0] == "held":
        print(held(arguments[1]))
        return 0
    if len(arguments) == 2 and arguments[0] == "total":
        os.makedirs(_gate(), exist_ok=True)
        if arguments[1] == "clear":
            try:
                os.remove(os.path.join(_gate(), "total"))
            except FileNotFoundError:
                pass
            return 0
        if not arguments[1].isdigit() or not 1 <= int(arguments[1]) <= 10:
            print("gate: total takes 1 to 10, or clear")
            return 2
        open(os.path.join(_gate(), "total"), "w").write(arguments[1] + "\n")
        return 0
    if len(arguments) == 2 and arguments[0] == "ceiling":
        os.makedirs(_gate(), exist_ok=True)
        if arguments[1] == "clear":
            try:
                os.remove(os.path.join(_gate(), "ceiling"))
            except FileNotFoundError:
                pass
            return 0
        if arguments[1] not in ("1", "2"):
            print("gate: ceiling takes 1 or 2, or clear (AQ343: level 4 is never admitted)")
            return 2
        open(os.path.join(_gate(), "ceiling"), "w").write(arguments[1] + "\n")
        return 0
    if arguments == ["pause"]:
        os.makedirs(_gate(), exist_ok=True)
        open(os.path.join(_gate(), "pause"), "w").close()
        return 0
    if arguments == ["unpause"]:
        try:
            os.remove(os.path.join(_gate(), "pause"))
        except FileNotFoundError:
            pass
        return 0
    if arguments == ["hold"]:
        os.makedirs(_gate(), exist_ok=True)
        open(os.path.join(_gate(), "hold"), "w").close()
        return 0
    if arguments == ["hold", "now"]:
        os.makedirs(_gate(), exist_ok=True)
        open(os.path.join(_gate(), "hold"), "w").write("end\n")
        return 0
    if arguments == ["ends"]:
        return 0 if hold_ends() else 1
    if len(arguments) == 2 and arguments[0] == "long-limit":
        if arguments[1] == "clear":
            try:
                os.remove(os.path.join(_gate(), "long-limit"))
            except FileNotFoundError:
                pass
            return 0
        if not arguments[1].isdigit():
            sys.stderr.write("gate.py: long-limit takes a number or `clear`\n")
            return 2
        refused = set_long_limit(int(arguments[1]))
        if refused:
            sys.stderr.write(f"gate.py: {refused}\n")
            return 1
        return 0
    if len(arguments) == 2 and arguments[0] == "long-limit-of":
        print(long_limit(int(arguments[1])))
        return 0
    if arguments == ["unhold"]:
        try:
            os.remove(os.path.join(_gate(), "hold"))
        except FileNotFoundError:
            pass
        return 0
    sys.stderr.write("usage: gate.py acquire <what> <group> <limit> <holder pid> [<log>] | release <claim> | used | install | held <group> | ceiling <N>|clear | pause | unpause | hold | hold now | unhold | ends | long-limit <N>|clear | long-limit-of <default> | self-test\n")
    return 2

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
