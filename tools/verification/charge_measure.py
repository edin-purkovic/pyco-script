#!/usr/bin/env python3
# tools/verification/charge_measure.py: the measure behind what a constant's work is charged (006/04 R24, R27, R30;
# 006/05 R15): the rates and the fixed charges of vm_compile_time.h and the step limit of compile_time.h, which are
# figures of one VM's code on one machine. A milestone that changes the VM's rows records them again; the final check
# says whether it must. The kinds are tools/constant_kinds.inc's, timed by pyco-script-constant-measure.
#   build <directory> [<tree>]     freezes the tree (this one unless given), builds its release tool through the gate,
#                                  holds every kind's stated steps (--steps), and keeps the tool: a measure's one binary
#   trace <directory>              every charge each kind makes, counted by a copy of the VM (tools/charge_trace.inc);
#                                  before `run`, whose figures settle with them
#   run <directory> [until:<HH:MM>]    runs 1 and 2 over every kind, then the kinds whose figures disagree again, until
#                                  each settles; then figures.txt. The same command goes on from where one stopped.
#   read <directory>               reads the runs there are: each rate and fixed charge with its deciding kind, the step
#                                  limit, and what would run again; figures.txt only when nothing stands in the way
#   record <directory> <tree> [own]    writes figures.txt into the tree, and restates its kinds and rows from the trace;
#                                  `own`: the kinds alone, at the figures the tree holds (a kind added or rewritten)
#   check <directory> [beside:<measure>] [until:<HH:MM>]    the final check, on a build of the recorded bytes: every
#                                  kind once against what it is charged, one outside at two more places; its last line
#                                  is the verdict. `beside`: the measure the figures come from (AQ671), as every check
#                                  after a recording gives it
#   verdict <directory> [beside:<measure>]    the same verdict on the runs a check has made, no run made
#   self-test <tree>               on written output, and the trace's edits and the recorder against <tree>
#
# How a figure is taken:
# - **One binary makes every run of a measure.** A run records its binary's sha256; runs of two binaries are refused.
#   A kind added or a charge changed is a new measure, or `check` alone where only the charge changed.
# - **A run is batches of 20 kinds,** the loop first in each as its control, and a kind's cost is its iteration in its
#   own batch's instruction (the loop's iteration over its instructions), so a batch run a little faster moves no cost.
# - **Each run stands at a place of the stack of its own:** run N has (N - 1) x 1,024 bytes added to its environment, as
#   lldb starts every run alike (2026-12-23: a hot object a page boundary cuts cost up to twice its figure, and two runs
#   at one place agreed on it). Two runs at one place are refused.
# - **A kind's figure is the largest that two of its runs agree on within 5%.** A kind no two runs agree on runs again
#   alone when its figure could decide something, and moves nothing where it could not.
# - **A batch is quiet:** the load under 8, pressure level 1, swap not grown and no other run of ours, at two readings 3
#   minutes apart (10 s apart in an agreed window, `until:`), and void when a sample passes 10. Those kept are the
#   largest group whose loops lie within 5% of each other, over every run of the command, the quicker of two alike
#   (batch_control.sh's rule: held to the first clean one, an odd first batch voided every good one after it). One left
#   out runs again, and is kept again once later ones agree with it. A batch not kept at three of its runs, with no such
#   sample at any of them, stops the run.
# What decides what:
# - A unit's rate is its dearest kind's cost a unit, past that kind's instructions and its other charges, in
#   instructions x 1024, rounded up. A kind decides the unit it states first.
# - A fixed charge is what a row costs past its own instruction and its other charges, rounded up; none at 1 or under. A
#   kind `row-<rows>`, `chain-<rows>` or `fork-<rows>` decides the rows its name spells, alike; another decides the one it
#   states first.
#   In `chain-both-<rows>` each row takes the whole rest of the line, since each is in cycles without the others.
# - **A `chain-` kind's figure is a latency:** each of its operations waits for the one before. Elsewhere the same row
#   waits for nothing and costs about its instruction, so a row a chain decides is taken out of no kind's time but
#   another chain's (AQ661: `step % 7` ends most kinds, and its chain's 4 taken out of each recorded `unpack_case` at 0
#   for 12).
# - **A `fork-` kind's figure is a jump the processor could not foresee** (AQ667): its row goes on by a random bit. Every
#   other kind's branches repeat and cost about their instruction, so what a fork decides is taken out of no kind's time,
#   a chain's among them. A fork's values stand ready before its first test, so no chain's wait is taken out of its time.
# - **The figures and the kinds' statements settle together** (AQ661): a statement leaves out a row that was free when
#   it was recorded, so a row charged for the first time is stated by the trace and all are solved again, until nothing
#   moves. The runs solved by the table before a recording and after it give the same figures, which `record` holds. So
#   the order is `build`, `trace`, `run`, `record`.
# - All are solved together, so nothing pays for another's work. The step limit is the largest power of two whose
#   slowest constant takes at most 3 s.
# - **The final check holds the fixed charges from both sides:** a kind's figure at most 1.05 of its charge, a chain's by
#   its time alone (AQ671), and the sum
#   of a kind's fixed charges at most 2 steps and 15% of its whole cost over what the check's own run gives its rows
#   (AQ525: charges recorded before a kind stated all it pays held another row's cost too). Three honest runs of one
#   code differed by up to 13% of that cost (2026-12-24). A unit's rate is its dearest kind's by design, so nothing
#   holds it from above.
# - **The check reads a second program** (AQ671): the charges are numbers in the code they were timed in, so recording
#   them moves it, and a loop's or a chain's time moves with where its code stands. On 2026-12-26 the loop itself was 5%
#   slower in the recorded program, single chains 0.63 to 1.70 of their time in the measure's, and 787 kinds alike at the
#   median. So beside its measure a kind's fixed charges are held against the larger of its costs in the two programs: a
#   charge one of them needs is not past its rows' cost, and one that holds another row's cost is past both. And a chain
#   is held by the time its steps take, never by its charge, which says nothing in a program that stands elsewhere.
# - **The sum is judged, never one charge.** A row at 1 or under owes none, so one that crosses 1 between two runs moves
#   what the solver gives every row beside it, though no kind's cost moved: `zero` read 3.5 past its instruction, then
#   2.2, while 3 was free, so `fixed_load` went from 0 to 4 and `fixed-mix-f32`'s own row from 13 to 0 (2026-12-25). Their sum stays.
# - A recording ends with the preflight and the suites that state figures by hand, the semantic and the VM's, before
#   the final check.
import collections, glob, hashlib, math, os, re, shutil, statistics, subprocess, sys, tempfile, time

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import installed_gate, processes  # noqa: E402

AGREE = 0.05          # two figures agree within this, and so do the loops of the batches kept
FREE = 1.0            # instructions past its own that a row may cost and owe no fixed charge (AQ660: 3 left eight free rows a turn at 4.1 s)
LIMIT_SECONDS = 3.0   # the slowest constant's, on release (R27)
SLACK = 1.05          # what the final check allows a figure over its charge
OVER = (2, 0.15)      # what it allows a kind's fixed charges over its rows' cost: steps each, and a share of the kind's whole cost
PLACE_BYTES = 1024    # of environment, from one run's place on the stack to the next's
BATCH = 20
RUNS = 8              # a kind that eight runs leave unsettled is read by a person
TOOL = "pyco-script-constant-measure"
KINDS, ROWS, HEADER = "tools/constant_kinds.inc", "tools/constant_rows.inc", "pyco-script/src/vm/vm_compile_time.h"
STEPS_HEADER, CHAPTER = "pyco-script/src/compile_time/compile_time.h", "docs/language/18-compile-time-evaluation.md"
OPCODES, VM, MEASURE = "pyco-script/src/bytecode/opcodes.inc", "pyco-script/src/vm/vm.cpp", "tools/constant_measure.cpp"
TABLES = {"FIXED_MATH_FLOAT32": ("CONSTANT_MATH_FLOAT32_ROWS", ("math_float32",)), "FIXED_MATH_FLOAT64": ("CONSTANT_MATH_FLOAT64_ROWS", ("math_float64",)),
          "FIXED_VECTOR_MATH": ("CONSTANT_VECTOR_MATH_ROWS", ("vector_math",)), "FIXED_MATRIX": ("CONSTANT_MATRIX_ROWS", ("matrix_math", "matrix_determinant")),
          "FIXED_STRINGS": ("CONSTANT_STRINGS_ROWS", ("string_call",)), "FIXED_ARRAY": ("CONSTANT_ARRAY_ROWS", ("array_call",))}
TABLE_OF = {opcode: table for table, (_, opcodes) in TABLES.items() for opcode in opcodes}


class Refused(Exception):
    pass


def text_of(tree, path):
    with open(os.path.join(tree, path)) as file:
        return file.read()


# ---- what the tree states ------------------------------------------------------------------------------------------

MACRO = r"CONSTANT_(CHARGE|OWED|FIXED_ROW|FIXED_ENTRY)\(([^()]*)\)"
STATEMENT = re.compile(r", (\d+),\s*\{((?:CONSTANT_\w+\([^()]*\)(?:,\s*)?)*)\}, (\d+)\},")

# A charge: `times` alike of `units` of `place`, a rate's name ("BYTE"), an opcode's fixed charge ("copy"), a table's
# entry ("FIXED_MATRIX[3]") or a pair's step; `blocks` made and owed in one sum with COUNTED_VISIT units.
Charge = collections.namedtuple("Charge", "times units place blocks")
Kind = collections.namedtuple("Kind", "name instructions charges probed chained", defaults=(frozenset(),))  # chained: the places it pays whose charge is a wait it does not have, a chain's or a fork's (`kinds_of`)


def is_fixed(place):
    return "[" in place or place.islower()


def chunks_of(text):
    """constant_kinds.inc cut before each kind: (the kind's name or None, its text)."""
    pieces = re.split(r'(?=\n    \{")', text)
    return [((re.match(r'\n    \{"([a-z0-9-]+)"', piece) or [None, None])[1], piece) for piece in pieces]


def statement_of(name, piece):
    found = STATEMENT.search(piece)
    if not found:
        raise Refused(f"{name}: its statement is not read")
    charges = []
    for macro, given in re.findall(MACRO, found[2]):
        a = [word.strip() for word in given.split(",")]
        charges.append(Charge(int(a[0]), int(a[1]), a[2], 0) if macro == "CHARGE" else Charge(int(a[0]), int(a[1]), "COUNTED_VISIT", int(a[2])) if macro == "OWED"
                       else Charge(int(a[0]), 1, a[1], 0) if macro == "FIXED_ROW" else Charge(int(a[0]), 1, f"{a[1]}[{a[2]}]", 0))
    return Kind(name, int(found[1]), charges, int(found[3])), found


def kinds_of(text):
    names = [name for name, _ in chunks_of(text) if name]
    if twice := sorted({name for name in names if names.count(name) > 1}):
        raise Refused(f"kinds of one name: {', '.join(twice)}")
    kinds = {name: statement_of(name, piece)[0] for name, piece in chunks_of(text) if name}
    if next(iter(kinds), None) != "loop":
        raise Refused("the first kind is not the loop")
    waits, forks = (frozenset(place for kind in kinds.values() if kind.name.startswith(lead) for place in deciding(kind)) for lead in ("chain-", "fork-"))
    return {name: kind._replace(chained=forks if name.startswith("chain-") else waits | forks) for name, kind in kinds.items()}


def deciding(kind):
    """The places a kind decides: its first unit, or its first fixed charge, or the rows a `row-`, a `chain-` or a
    `fork-` kind's name spells. The loop decides none: it is the unit, whatever its own rows are charged."""
    if kind.name == "loop" or not kind.charges or kind.charges[0].place == "PAIR_STEP":
        return ()
    first = kind.charges[0].place
    stated = [c.place for c in kind.charges if is_fixed(c.place)]
    named = kind.name.split("-")[0]
    if not is_fixed(first) or named not in ("row", "chain", "fork"):
        return (first,)
    spelled, rest = [], kind.name[len(named):].removeprefix("-both")
    while rest:
        # The longest row first, so `map_value_at_record` is not read as `map_value_at`.
        place = next((p for p in sorted(stated, key=len, reverse=True) if (rest + "-").startswith(f"-{p.replace('_', '-')}-")), None)
        if place is None:
            return (first,)
        spelled.append(place)
        rest = rest[len(place) + 1:]
    return tuple(dict.fromkeys(spelled))


def rates_of(header):
    return {name: int(value) for name, value in re.findall(r"constexpr uint64_t STEPS_PER_1024_(\w+) = (\d+);", header)}


def tables_of(header):
    """Every fixed charge recorded: {place: steps}, a table's entries and `fixed_row`'s."""
    recorded = {}
    for table in TABLES:
        body = re.search(rf"constexpr uint32_t {table}\[[^\]]+\] = \{{(.*?)\}};", header, re.S)
        if not body:
            raise Refused(f"no table {table} in {HEADER}")
        recorded.update({f"{table}[{at}]": int(value) for at, value in enumerate(re.findall(r"^\s*(\d+),", body[1], re.M))})
    waiting = []
    for line in fixed_switch(header)[2].split("\n"):
        if found := re.search(r"case bytecode::opcode_t::(\w+):", line):
            waiting.append(found[1])
        elif found := re.search(r"return (\d+);", line):
            recorded.update({name: int(found[1]) for name in waiting})
            waiting = []
    return recorded


def fixed_switch(header):
    found = re.search(r"(constexpr uint32_t fixed_row\(bytecode::opcode_t opcode\)\n\s+\{\n\s+switch \(opcode\)\n\s+\{\n)(.*?)(                default:\n)", header, re.S)
    if not found:
        raise Refused(f"no fixed_row in {HEADER}")
    return found


def step_limit_of(text):
    found = re.search(r"constexpr uint64_t STEPS = uint64_t\{1\} << (\d+);", text)
    if not found:
        raise Refused(f"no step limit in {STEPS_HEADER}")
    return int(found[1])


def steps_of(charge, figures):
    """A charge's steps at `figures`, {place: a rate over 1024, or a fixed charge}."""
    if charge.place == "PAIR_STEP":
        return charge.times * charge.units
    if is_fixed(charge.place):
        return charge.times * figures.get(charge.place, 0)
    owed = charge.blocks * figures["BLOCK_MADE"] if charge.blocks else 0
    return charge.times * ((charge.units * figures[charge.place] + owed) // 1024)


# ---- a run's output ------------------------------------------------------------------------------------------------

HEAD = re.compile(r"^(\S+)\s+.*?: \d+ iterations [0-9.]+ s, \d+ iterations [0-9.]+ s; [0-9.]+ s an iteration \(([0-9.]+) ns\), (\d+) steps an iteration")
INSTRUCTION = re.compile(r"^\s+([0-9.]+) ns an instruction, the loop's iteration over its \d+")
FAULT = re.compile(r"FAILED|NOT HELD|NOT REFUSED|NOT COUNTED|were not counted|not compiled \(")

Batch = collections.namedtuple("Batch", "kinds loop status faults")  # kinds: {name: (cost in instructions, ns, steps)}
Run = collections.namedtuple("Run", "name binary place kinds loops faults")


def read_batch(text, name=""):
    text = text.replace("\r", "")
    figures, last, instruction, faults = {}, None, None, []
    for line in text.split("\n"):
        if head := HEAD.match(line):
            last = head[1]
            figures[last] = (float(head[2]), int(head[3]))
        elif last == "loop" and INSTRUCTION.match(line):
            instruction = float(INSTRUCTION.match(line)[1])
        # The depth's kind ends at the first frame that does not compile, by its design.
        if FAULT.search(line) and not line.startswith("depth "):
            faults.append(f"{name}: {line.strip()[:160]}")
    status = re.search(r"exited with status = (\d+) ", text)
    if "constant_measure: 0 kinds failed" not in text:
        faults.append(f'{name}: no "0 kinds failed"')
    if not re.search(r"^constant_measure: [1-9]\d* rates in vm_compile_time\.h, decided by no kind: none$", text, re.M):
        faults.append(f"{name}: its rates are not all decided by a kind")
    planted = re.search(r"^constant_measure: (\d+) of (\d+) planted rates without a kind seen$", text, re.M)
    if not planted or planted[1] != planted[2]:
        faults.append(f"{name}: a planted rate not seen")
    if instruction is None:
        return Batch({}, None, int(status[1]) if status else None, faults + [f"{name}: no loop control"])
    kinds = {kind: (ns / instruction, ns, steps) for kind, (ns, steps) in figures.items()}
    return Batch(kinds, figures["loop"][0], int(status[1]) if status else None, faults)


def read_run(directory, name):
    folder = os.path.join(directory, name)
    kinds, loops, faults = {}, [], []
    for path in sorted(glob.glob(os.path.join(folder, "batch-*.out"))):
        with open(path, errors="replace") as file:
            batch = read_batch(file.read(), f"{name}/{os.path.basename(path)}")
        faults += batch.faults
        loops += [batch.loop] if batch.loop else []
        for kind, figures in batch.kinds.items():
            if kind != "loop" and kind in kinds:
                faults.append(f"{name}: {kind} is in two batches")
            kinds.setdefault(kind, figures)
    return Run(name, read_mark(folder, "binary"), read_mark(folder, "place"), kinds, loops, faults)


def read_mark(folder, name):
    try:
        with open(os.path.join(folder, name)) as file:
            return file.read().strip()
    except OSError:
        return ""


def runs_of(directory, stem):
    names = [n for n in os.listdir(directory) if re.fullmatch(rf"{stem}-\d+", n)]
    return [read_run(directory, n) for n in sorted(names, key=lambda n: int(n.split("-")[1]))]


def refuse_mixed(runs):
    """Runs that may be read together: one binary, each at a place of its own."""
    binaries = {run.binary for run in runs}
    if len(binaries) != 1 or "" in binaries:
        raise Refused("runs of different binaries: " + ", ".join(f"{run.name} {run.binary[:16] or 'unnamed'}" for run in runs))
    places = collections.defaultdict(list)
    for run in runs:
        places[run.place].append(run.name)
    for place, names in places.items():
        if len(names) > 1 or place == "":
            raise Refused(f"{' and '.join(names)} at one place of the stack ({place or 'none given'} bytes)")


# ---- the figures ---------------------------------------------------------------------------------------------------

def taken(values):
    """The largest of the values that another of them agrees with, or None."""
    for at, value in sorted(enumerate(values), key=lambda v: -v[1]):
        if any(j != at and abs(other / value - 1) <= AGREE for j, other in enumerate(values)):
            return value
    return None


def past(kind, cost, figures, own):
    """What a kind costs past its instructions and every charge but those of the places `own` and those whose wait it does not have."""
    return cost - kind.instructions - sum(steps_of(c, figures) for c in kind.charges if c.place not in own and c.place not in kind.chained)


def own_times(kind):
    """The times a kind runs what it decides. A `chain-both-` kind's rows are each in cycles that pass the others nowhere,
    so each takes the whole of what its lines cost past the rest: its own times alone, not all of theirs together."""
    times = [c.times for c in kind.charges if c.place in deciding(kind)]
    return min(times) if kind.name.startswith("chain-both-") else sum(times)


def own_figure(kind, cost, figures):
    """What a kind asks of the places it decides, at the others' figures: a rate over 1024, or a fixed charge."""
    own = deciding(kind)
    left = past(kind, cost, figures, own)
    if is_fixed(own[0]):
        return math.ceil(math.ceil(left) / own_times(kind)) if left > FREE * own_times(kind) else 0
    return max(1, math.ceil(left / sum(c.times * c.units for c in kind.charges if c.place in own) * 1024))


def cycles(kinds):
    """The fixed charges decided through one another, [[place, ...]]: each one's deciding kinds pay the next, round to
    the first. Their figures would share one cost by the order they were solved in, so a constant that runs one of them
    alone could be charged under its time, which no check of the kinds themselves can see (AQ526)."""
    pays = collections.defaultdict(set)
    for kind in kinds.values():
        for place in (p for p in deciding(kind) if is_fixed(p)):
            pays[place] |= {c.place for c in kind.charges if is_fixed(c.place) and c.place not in deciding(kind) and c.place not in kind.chained}

    def reached(place):
        seen, waiting = set(), [place]
        while waiting:
            for other in pays.get(waiting.pop(), ()):
                if other not in seen:
                    seen.add(other)
                    waiting.append(other)
        return seen
    reach = {place: reached(place) for place in pays}
    return sorted({tuple(sorted({place, *(o for o in reach[place] if place in reach.get(o, ()))})) for place in pays if place in reach[place]})


def refuse_cycles(kinds):
    if found := cycles(kinds):
        raise Refused("decided through one another, so no figure is theirs alone (give one a kind that pays none of the rest): "
                      + "; ".join(", ".join(places) for places in found))


def solve(kinds, costs, names):
    """Every place's figure, the dearest of its kinds', none paying for another's work: {place: figure}, {place: kind}.
    Each round reads the round before alone, so no figure depends on the order the places are gone through."""
    refuse_cycles(kinds)
    figures = {name: 0 for name in names}
    figures.update({c.place: 0 for kind in kinds.values() for c in kind.charges if is_fixed(c.place)})
    of = collections.defaultdict(list)
    for name in costs:
        for place in deciding(kinds[name]):
            of[place].append(name)
    for _ in range(200):
        before = dict(figures)
        for place in of:
            figures[place] = max(own_figure(kinds[n], costs[n], before) for n in of[place])
        if figures == before:
            return figures, {place: max(of[place], key=lambda n: own_figure(kinds[n], costs[n], figures)) for place in of}
    raise Refused("the figures do not stand still in 200 rounds")


def charged_steps(kind, figures):
    return max(kind.instructions + sum(steps_of(c, figures) for c in kind.charges), 1)


Reading = collections.namedtuple("Reading", "figures by power again lines in_the_way")


def read_measure(kinds, rates, runs):
    """The runs read as one measure. `again`: the kinds no two runs agree on whose figure could decide something."""
    refuse_mixed(runs)
    lines, in_the_way = [], [fault for run in runs for fault in run.faults]
    for run in runs:
        spread = (max(run.loops) / min(run.loops) - 1) * 100 if run.loops else 0
        lines.append(f"{run.name}: {len(run.loops)} batches, {len([k for k in run.kinds if k != 'loop'])} kinds, {run.place} bytes of environment; the loop {min(run.loops, default=0):.4f} "
                     f"to {max(run.loops, default=0):.4f} ns ({spread:.1f}%)")
    listed = [name for name in kinds if name != "loop"]
    costs, times, low, high = {}, {}, {}, {}
    for name in listed:
        found = [run.kinds[name] for run in runs if name in run.kinds]
        if len(found) < 2:
            in_the_way.append(f"{name} is in {'one run alone' if found else 'no run'}")
            continue
        for at, (figure, ends) in enumerate(((costs, "cost"), (times, "ns"))):
            values = [f[at] for f in found]
            agreed = taken(values)
            figure[name] = max(values) if agreed is None else agreed
            low[name, ends], high[name, ends] = (min(values), max(values)) if agreed is None else (agreed, agreed)
    apart = [name for name in costs if low[name, "cost"] != high[name, "cost"] or low[name, "ns"] != high[name, "ns"]]
    lines.append(f"no two runs agree: {', '.join(apart) or 'none'}")
    if in_the_way or not costs:
        return Reading({}, {}, None, [], lines, in_the_way or ["no kind is timed"])
    figures, by = solve(kinds, costs, rates)
    undecided = [name for name in rates if name not in by]
    in_the_way += [f"decided by no kind: {name}" for name in undecided]
    # A kind apart could decide where its largest reaches what every other kind gives at its least.
    again = set()
    for place in by:
        rivals = [n for n in costs if place in deciding(kinds[n])]
        at_least = max(own_figure(kinds[n], low[n, "cost"], figures) for n in rivals)
        for n in rivals:
            most = own_figure(kinds[n], high[n, "cost"], figures)
            if n in apart and most >= at_least and most != own_figure(kinds[n], low[n, "cost"], figures):
                again.add(n)
    step = {n: charged_steps(kinds[n], figures) for n in costs}
    slowest_at_least = max(low[n, "ns"] / step[n] for n in costs)
    again |= {n for n in apart if low[n, "ns"] != high[n, "ns"] and high[n, "ns"] / step[n] >= slowest_at_least}
    slowest = max(costs, key=lambda n: times[n] / step[n])
    seconds = times[slowest] / step[slowest] * 1e-9
    power = max((p for p in range(20, 41) if 2 ** p * seconds <= LIMIT_SECONDS), default=None)
    in_the_way += [] if power else ["no step limit holds"]
    lines += [f"{place}: {figures[place]}, by {by[place]}, {costs[by[place]]:.2f} instructions" for place in [*rates, *sorted(p for p in by if is_fixed(p))] if place in by]
    lines.append(f"the slowest step: {slowest}, {seconds * 1e9:.4f} ns; 2^{power} steps in {2 ** (power or 0) * seconds:.2f} s")
    again = [name for name in listed if name in again]
    in_the_way += [f"to run again: {', '.join(again)}"] if again else []
    return Reading(figures, by, power, again, lines, in_the_way)


def figures_text(reading, rates):
    lines = [f"rate {name} {reading.figures[name]} # {reading.by[name]}" for name in rates]
    for place in sorted((p for p in reading.by if is_fixed(p) and reading.figures[p]), key=lambda p: ("[" not in p, re.sub(r"\d+(?=\])", lambda n: n[0].zfill(3), p))):
        lines.append(f"entry {place} {reading.figures[place]} # {reading.by[place]}")
    return "\n".join(lines + [f"steps {reading.power}"]) + "\n"


def read_figures(text):
    figures, power = {}, None
    for line in text.split("\n"):
        line = line.split("#")[0].strip()
        if found := re.fullmatch(r"(?:rate|entry) ([A-Za-z_0-9]+(?:\[\d+\])?) (\d+)", line):
            if found[1] in figures:
                raise Refused(f"given twice: {line}")
            figures[found[1]] = int(found[2])
        elif found := re.fullmatch(r"steps (\d+)", line):
            power = int(found[1])
        elif line:
            raise Refused(f"not a figure: {line}")
    if power is None:
        raise Refused("no step limit given")
    return figures, power


# ---- the final check -----------------------------------------------------------------------------------------------

def overcharged(kinds, figures, costs):
    """The kinds whose fixed charges, taken together, are past what their rows cost, solved from the check's own runs:
    [(kind, what they are charged, what they need, [(place, its charge, its need)] of those charged higher)]."""
    solved, _ = solve(kinds, costs, [name for name in figures if not is_fixed(name)])
    fixed = {name: [p for p in deciding(kinds[name]) if is_fixed(p)] for name in costs}
    needs = {}
    for name in (n for n in costs if fixed[n]):
        need = max(past(kinds[name], costs[name], solved, fixed[name]) / own_times(kinds[name]), 0)
        needs.update({place: max(needs.get(place, 0), need) for place in fixed[name]})
    found = []
    for name in (n for n in costs if fixed[n]):
        # Its own rows at their dearest kind's need, which 1 or under does not make 0 here; the others as solved beside
        # it.
        asked = {**solved, **{place: needs[place] for place in fixed[name]}}
        paid = [c for c in kinds[name].charges if is_fixed(c.place)]
        charged, needed = (sum(steps_of(c, held) for c in paid) for held in (figures, asked))
        if charged - needed > OVER[0] * own_times(kinds[name]) + OVER[1] * costs[name]:
            higher = sorted({(c.place, figures.get(c.place, 0), asked[c.place]) for c in paid if figures.get(c.place, 0) > asked[c.place]})
            found.append((name, charged, needed, higher))
    return found


def costs_beside(directory, tree):
    """Each kind's cost in the measure in `directory`, whose figures the tree holds: {kind: the figure two of its runs
    agree on}. Refused where the tree's figures are not that measure's, or its kinds are not the tree's programs."""
    figures, power = read_figures(text_of(directory, "figures.txt"))
    header = text_of(tree, HEADER)
    own = {**rates_of(header), **tables_of(header)}
    apart = sorted(place for place in {*figures, *own} if figures.get(place, 0) != own.get(place, 0))
    apart += [f"the step limit 2^{power}"] if power != step_limit_of(text_of(tree, STEPS_HEADER)) else []
    if apart:
        raise Refused(f"the tree's figures are not those of the measure beside it: {', '.join(apart[:8])}")
    # A kind's own program, whatever it is stated to pay, which the recording restates.
    timed, checked = ({name: STATEMENT.sub("", piece, count=1) for name, piece in chunks_of(text_of(where, KINDS)) if name} for where in (os.path.join(directory, "tree"), tree))
    if other := sorted(name for name in {*timed, *checked} if timed.get(name) != checked.get(name)):
        raise Refused(f"the kinds are not those of the measure beside it: {', '.join(other[:8])}")
    runs = runs_of(directory, "run")
    refuse_mixed(runs)
    agreed = {name: taken([run.kinds[name][0] for run in runs if name in run.kinds]) for name in timed if name != "loop"}
    return {name: cost for name, cost in agreed.items() if cost is not None}


def check(kinds, figures, power, runs, beside=None):
    """The verdict on one run and up to two more of the kinds outside: (its last line, the kinds to run again, lines).
    `beside`: each kind's cost in the program the figures were taken in (`costs_beside`)."""
    refuse_mixed(runs)
    faults = [fault for run in runs for fault in run.faults]
    missing = [name for name in kinds if name not in runs[0].kinds]
    faults += [f"{len(missing)} of {len(kinds)} kinds not in {runs[0].name}: {', '.join(missing[:8])}"] if missing else []
    again, standing, unsettled, rows, lines = [], [], [], [], []

    def read(name, cost, ns):
        """The cost over what the kind's own places charge it, and its seconds at the step limit."""
        kind, own = kinds[name], deciding(kinds[name])
        ratio = past(kind, cost, figures, own) / (sum(steps_of(c, figures) for c in kind.charges if c.place in own) or FREE * own_times(kind)) if own else 0
        return ratio, ns / charged_steps(kind, figures) * 2 ** power * 1e-9

    def outside(name, cost, ns):
        ratio, seconds = read(name, cost, ns)
        return (ratio > SLACK and not name.startswith("chain-")) or seconds > LIMIT_SECONDS * SLACK
    for name in (n for n in kinds if n in runs[0].kinds):
        # The loop leads every batch, a rerun's too, as its control: judged by the first run alone.
        found = [run.kinds[name][:2] for run in runs if name in run.kinds] if name != "loop" else [runs[0].kinds[name][:2]]
        others = found[1:] or found
        shown = (max(f[0] for f in found), max(f[1] for f in found))
        if len(found) < 3:
            again += [name] if len(found) == 2 or outside(name, *found[0]) else []
        elif not any(outside(name, *figure) for figure in others):
            if outside(name, *found[0]):
                # Both hold at their places: the first figure was its own place's mark.
                shown = (max(f[0] for f in others), max(f[1] for f in others))
                lines.append(f"a place's mark: {name}, {found[0][0] / shown[0]:.2f} times its other two runs")
        else:
            agreed = (taken([f[0] for f in found]), taken([f[1] for f in found]))
            if None in agreed:
                unsettled.append(name)
            else:
                shown = agreed
                standing += [name] if outside(name, *agreed) else []
        rows.append((*read(name, *shown), name))
        if name.startswith("chain-") and rows[-1][0] > SLACK:
            lines.append(f"a chain past its charge and held by its time: {name}, {rows[-1][0]:.3f} of its charge, {shown[1] / charged_steps(kinds[name], figures):.3f} ns a step")
    lines += [f"{name}: {ratio:.3f} of its charge, {seconds:.2f} s at 2^{power}" for ratio, seconds, name in sorted(rows, reverse=True)[:10]]
    if rows:
        lines.append(f"the slowest constant at 2^{power} steps: {max(rows, key=lambda r: r[1])[2]}, {max(r[1] for r in rows):.2f} s (at most {LIMIT_SECONDS * SLACK:.2f})")
    lines += [f"fault: {fault}" for fault in faults[:20]]
    if faults:
        return "NOT HELD: the tool's own checks", [], lines
    # The other side, once the first is settled, at the largest of a kind's figures: a low one is its own place's too.
    figure_of = {name: [run.kinds[name][0] for run in runs if name in run.kinds] for name in kinds if name != "loop"}
    over = [] if again else overcharged(kinds, figures, {name: max(*found, (beside or {}).get(name, 0)) for name, found in figure_of.items()})
    again += [name for name in kinds if name in {o[0] for o in over} and len(figure_of[name]) < 3]
    if again:
        return "to run again: " + ", ".join(again), again, lines
    # Both sides in one verdict, so that neither hides the other (AQ671).
    said = ["no two figures agree: " + ", ".join(unsettled)] if unsettled else []
    said += ["a higher figure stands, to be recorded: " + ", ".join(standing)] if standing else []
    said += ["charged past the rows' cost, to be recorded: " + "; ".join(
        f"{name} {charged} for {needed:.1f} ({', '.join(f'{place} {held} for {need:.1f}' for place, held, need in higher)})" for name, charged, needed, higher in over)] if over else []
    return "NOT HELD: " + "; and ".join(said) if said else "HOLDS", [], lines


# ---- the driver ----------------------------------------------------------------------------------------------------

class Machine:
    """What the driver reads of the machine and does to it, in one place, so the self-test can play it."""

    def __init__(self, directory, say):
        self.log, self.say = os.path.join(directory, "progress.log"), say
        self.gate, self.claim = installed_gate.load(), None

    now = staticmethod(time.time)
    sleep = staticmethod(time.sleep)

    @staticmethod
    def _sysctl(name):
        return subprocess.run(["sysctl", "-n", name], capture_output=True, text=True, check=True).stdout.strip()

    def load(self):
        return float(self._sysctl("vm.loadavg").split()[1])

    def level(self):
        return self._sysctl("kern.memorystatus_vm_pressure_level")

    def swap(self):
        return float(self._sysctl("vm.swapusage").split()[5].rstrip("M"))

    def others(self):
        """Our heavy runs but this one."""
        return self.gate.used()[0] - (1 if self.claim else 0)

    def take(self):
        self.claim = self.gate.acquire("the work charge's measure", "timed", 1, os.getpid(), self.say)

    def give_back(self):
        if self.claim:
            self.gate.release(self.claim)
        self.claim = None

    def launch(self, binary, arguments, out, place):
        """The binary under lldb, its start held (held_launch.sh), with `place` bytes added to its environment."""
        return subprocess.Popen(["bash", os.path.join(HERE, "held_launch.sh"), self.log, "900", out, binary, *arguments], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL, env={**os.environ, "STACK_PAD": "p" * place}, start_new_session=True)

    def end(self, process, binary):
        subprocess.run(["pkill", "-9", "-f", f"^{re.escape(binary)}( |$)"], stdout=subprocess.DEVNULL)
        processes.kill_group(process.pid)
        process.wait()


class WindowOver(Exception):
    pass


def agreed(loops):
    """The quickest loop of the largest group in which none is more than 5% above it: the quicker of two groups alike,
    since load only slows."""
    return max(sorted(loops), key=lambda least: sum(least <= loop <= least * (1 + AGREE) for loop in loops))


class Driver:
    def __init__(self, directory, machine, say, end=None):
        self.directory, self.machine, self.say, self.end = directory, machine, say, end
        self.binary = os.path.join(directory, TOOL)
        with open(self.binary, "rb") as file:
            self.sha256 = hashlib.sha256(file.read()).hexdigest()
        self.wanted = {}  # the batches of every run this command has asked for, by the run's name
        self.swap = machine.swap()

    def _window(self):
        if self.end is not None and self.machine.now() >= self.end:
            raise WindowOver()

    def _quiet(self):
        return self.machine.load() < 8 and self.machine.level() == "1" and self.machine.others() == 0

    def _wait(self):
        """The start rule, then the gate's claim. The readings are 3 minutes apart, or 10 s in a window agreed on."""
        apart, first, told = (10 if self.end is not None else 180), None, False
        self.machine.give_back()
        while True:
            self._window()
            swap = self.machine.swap()
            if not self._quiet():
                if not told:
                    self.say(f"waits: load {self.machine.load():.2f}, pressure {self.machine.level()}, {self.machine.others()} other runs of ours")
                first, told = None, True
            elif first is None or swap > first[1]:
                first = (self.machine.now(), swap)
            elif self.machine.now() - first[0] >= apart:
                self.say(f"quiet at two readings {self.machine.now() - first[0]:.0f} s apart: load {self.machine.load():.2f}, swap {swap:.0f} MB, not grown")
                break
            self.machine.sleep(10)
        self.machine.take()

    def _batch(self, folder, tag, kinds, place):
        """One batch run once: (kept, whether a void counts)."""
        running, samples = os.path.join(folder, tag + ".running"), []
        process = self.machine.launch(self.binary, ["--kinds=" + ",".join(kinds)], running, place)
        why, begun = "", self.machine.now()
        while process.poll() is None:
            if not samples or self.machine.now() - begun >= 10 * len(samples):
                samples.append(self.machine.load())
                if samples[-1] > 10 or self.machine.others() > 0:
                    why = f"a sample past 10 ({samples[-1]:.2f})" if samples[-1] > 10 else "another run of ours began"
                    self.machine.end(process, self.binary)
                    break
            self.machine.sleep(0.5)
        outside = why != ""
        with open(running, errors="replace") as file:
            batch = read_batch(file.read(), tag)
        if not why and (batch.status not in (0, 1) or not batch.loop):
            why = "no clean exit" if batch.status not in (0, 1) else "no loop control"
        load = f"load {min(samples, default=0):.2f} to {max(samples, default=0):.2f}"
        if why:
            os.replace(running, self._unused(folder, tag + ".void"))
            self.say(f"{os.path.basename(folder)} {tag} void: {why}; {load}")
            return False, not outside
        os.replace(running, os.path.join(folder, tag + ".out"))
        self.say(f"{os.path.basename(folder)} {tag} clean: {len(batch.kinds) - 1} kinds, loop {batch.loop:.4f} ns, {load}{'; THE TOOL FAILED' if batch.faults else ''}")
        return True, False

    @staticmethod
    def _unused(folder, stem):
        """`stem` with the first number no file of the folder has."""
        at = 1
        while os.path.exists(os.path.join(folder, f"{stem}{at}")):
            at += 1
        return os.path.join(folder, f"{stem}{at}")

    def _tags(self):
        """Every batch wanted: (the run's name, its folder, the batch's tag, its kinds), in the order they are run."""
        for name, batches in self.wanted.items():
            for number, kinds in enumerate(batches, 1):
                yield name, os.path.join(self.directory, name), f"batch-{number:02d}", kinds

    def _settle(self):
        """The clean batches judged against each other, those left out before too: one outside the group is set aside
        (`.left<n>`), and one set aside is put back when it is inside and its batch has none kept."""
        clean = []
        for name, folder, tag, _ in self._tags():
            left = [path for at in range(1, 100) for path in (os.path.join(folder, f"{tag}.left{at}"),) if os.path.exists(path)]
            for path in [os.path.join(folder, tag + ".out")] * os.path.exists(os.path.join(folder, tag + ".out")) + left:
                with open(path, errors="replace") as file:
                    clean.append((name, folder, tag, path, read_batch(file.read(), tag).loop))
        if not clean:
            return
        least = agreed([loop for *_, loop in clean])
        inside = [loop for *_, loop in clean if least <= loop <= least * (1 + AGREE)]
        group = f"{len(inside)} of {len(clean)} lie from {least:.4f} to {max(inside):.4f}"
        for name, folder, tag, path, loop in clean:
            if path.endswith(".out") and loop not in inside:
                os.replace(path, self._unused(folder, tag + ".left"))
                self.say(f"{name} {tag} left out: its loop {loop:.4f} ns, where {group}")
        for name, folder, tag, path, loop in clean:
            kept = os.path.join(folder, tag + ".out")
            if not path.endswith(".out") and loop in inside and not os.path.exists(kept):
                os.replace(path, kept)
                self.say(f"{name} {tag} kept again: its loop {loop:.4f} ns, where {group}")

    def run(self, name, batches):
        """Run `name` over its batches, those kept already passed over, and any batch of an earlier run that a later one
        left out. A run begun by an earlier command goes on over the batches it was begun with."""
        folder = os.path.join(self.directory, name)
        os.makedirs(folder, exist_ok=True)
        if read_mark(folder, "binary") not in ("", self.sha256):
            raise Refused(f"{name} was begun by another binary")
        begun = read_mark(folder, "batches")
        self.wanted[name] = [line.split(",") for line in begun.split("\n")] if begun else batches
        for mark, value in (("binary", self.sha256), ("place", str(self._place(name))), ("batches", "\n".join(",".join(kinds) for kinds in self.wanted[name]))):
            with open(os.path.join(folder, mark), "w") as file:
                file.write(value + "\n")
        self._settle()
        wait, lost = False, collections.Counter()
        while True:
            owed = next((batch for batch in self._tags() if not os.path.exists(os.path.join(batch[1], batch[2] + ".out"))), None)
            if owed is None:
                return
            self._window()
            if wait or not self.machine.claim or not self._quiet():
                self._wait()
                wait = False
                continue
            of, folder, tag, kinds = owed
            clean, counts = self._batch(folder, tag, kinds, self._place(of))
            if clean:
                self._settle()
                if os.path.exists(os.path.join(folder, tag + ".out")):
                    continue
            wait = True
            lost[of, tag] += clean or counts
            if lost[of, tag] == 3:
                raise Refused(f"{of} {tag} not kept at three of its runs, with no load to blame")

    @staticmethod
    def _place(name):
        return (int(name.split("-")[1]) - 1) * PLACE_BYTES


def batches_of(kinds, alone=()):
    """The loop first in each: the kinds by 20, then each of `alone` in a batch of its own."""
    listed = [name for name in kinds if name != "loop"]
    return [["loop", *listed[at:at + BATCH]] for at in range(0, len(listed), BATCH)] + [["loop", name] for name in alone]


def measure(driver, kinds, rates, read=None):
    """Runs 1 and 2, then the kinds apart until each settles. Gives the last reading, `read`'s of the runs."""
    read = read or (lambda runs: read_measure(kinds, rates, runs))
    driver.run("run-1", batches_of(kinds))
    driver.run("run-2", batches_of(kinds))
    for number in range(3, RUNS + 1):
        # A run begun before this command was started again goes on over the kinds it was begun with.
        runs = [run for run in runs_of(driver.directory, "run") if int(run.name.split("-")[1]) < number]
        reading = read(runs)
        if not reading.again:
            return reading
        driver.say(f"run-{number}: {', '.join(reading.again)}")
        driver.run(f"run-{number}", batches_of([], reading.again))
    return read(runs_of(driver.directory, "run"))


def final_check(driver, kinds, figures, power, beside=None):
    driver.run("check-1", batches_of(kinds, ("collisions", "depth")))
    number = 1
    while True:
        # The kinds past their charge run at two more places, then those charged past their cost: check-5 at the most.
        number += 1
        runs = [run for run in runs_of(driver.directory, "check") if int(run.name.split("-")[1]) < number]
        verdict, again, lines = check(kinds, figures, power, runs, beside)
        if not again:
            return verdict, lines
        driver.say(f"check-{number}: {', '.join(again)}")
        driver.run(f"check-{number}", batches_of([], again))


def settled(kinds_text, rates, runs, trace, before):
    """The runs read with every kind stating each row it runs that is charged: the reading, solved again as long as a
    figure moves. A row once stated stays stated, at none too, so no row comes and goes. `trace` was made at `before`."""
    figures = None
    for _ in range(20):
        reading = read_measure(kinds_of(kinds_text), rates, runs)
        if not reading.figures or reading.figures == figures:
            return reading
        figures = reading.figures
        kinds_text = restated(kinds_text, trace, before, {**before, **figures})[0]
    raise Refused("the figures and the kinds' statements do not settle in 20 rounds")


# ---- the trace -----------------------------------------------------------------------------------------------------

def distinct(rates):
    """The rates with a value of its own each, by which the trace names a charge."""
    seen, own = set(), {}
    for name, value in rates.items():
        while value in seen:
            value += 1
        seen.add(value)
        own[name] = value
    return own


def edited(path, text, edits):
    for old, new in edits:
        if text.count(old) != 1:
            raise Refused(f"the trace's edit stands {text.count(old)} times in {path}: {old.strip()[:120]!r}")
        text = text.replace(old, new)
    return text


def traced(tree):
    """The three files of the tree that the trace changes, edited: {path: text}."""
    header, rates = text_of(tree, HEADER), rates_of(text_of(tree, HEADER))
    own = distinct(rates)
    evaluated = "                if (!__builtin_is_constant_evaluated())\n                {\n                    ::pyco_script_trace_%s;\n                }\n"
    opened = "            constexpr uint64_t steps_of(uint64_t units, uint64_t per_1024)\n            {\n"
    added = "            constexpr uint64_t steps_added(uint64_t *counted, uint64_t units, uint64_t per_1024)\n            {\n"
    if header.count(opened) != 1:
        raise Refused(f"steps_of is not once in {HEADER}")
    body = header.split(opened)[1].split("\n            }\n")[0] + "\n            }\n"
    declared = ("extern uint64_t pyco_script_trace_counts[512][257];\nvoid pyco_script_trace_charge(uint64_t units, uint64_t per_1024);\n"
                "void pyco_script_trace_added(uint64_t before, uint64_t units, uint64_t per_1024);\nuint32_t pyco_script_trace_group();\n"
                "void pyco_script_trace_grouped(uint32_t group, uint64_t units, uint64_t per_1024);\nvoid pyco_script_trace_owe(uint64_t units, uint64_t per_1024);\n"
                "void pyco_script_trace_owed_back(uint64_t units);\n"
                "void pyco_script_trace_settle();\nuint64_t pyco_script_trace_fixed(uint32_t opcode);\n\n")
    header = edited(HEADER, header, [
        (opened, opened.replace("steps_of", "steps_quiet") + body + "\n" + opened + evaluated % "charge(units, per_1024)"),
        (added, added + evaluated % "added(*counted, units, per_1024)"),
        ("return steps_of(*counted, per_1024) - steps_of(before, per_1024);", "return steps_quiet(*counted, per_1024) - steps_quiet(before, per_1024);")])
    header = header.replace("namespace pyco_script\n{", declared + "namespace pyco_script\n{", 1)
    for name, value in own.items():
        header = edited(HEADER, header, [(f"STEPS_PER_1024_{name} = {rates[name]};", f"STEPS_PER_1024_{name} = {value};")])
    paid = "::pyco_script_trace_fixed(static_cast<uint32_t>(opcode_t::%s)) + fixed_row(opcode_t::%s), "
    vm = edited(VM, text_of(tree, VM), [
        ("            default:\n                return 1 + fixed_row(opcode);\n",
         "            default:\n                ::pyco_script_trace_counts[static_cast<uint32_t>(opcode)][256]++;\n                return 1 + fixed_row(opcode);\n"),
        ("            PYCO_SCRIPT_UNUSED(count);\n            return 1 + table[at];\n",
         "            PYCO_SCRIPT_UNUSED(count);\n            ::pyco_script_trace_counts[static_cast<uint32_t>(opcode)][at]++;\n            return 1 + table[at];\n"),
        ("    uint64_t name = 0;                       \\\n    uint64_t pyco_script_settled_##name = 0;\n",
         "    uint64_t name = 0;                       \\\n    uint32_t pyco_script_group_##name = ::pyco_script_trace_group(); \\\n    uint64_t pyco_script_settled_##name = 0;\n"),
        ("    PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_of(name, (per_1024)) - steps_of(pyco_script_settled_##name, (per_1024)), trap) \\\n",
         "    ::pyco_script_trace_grouped(pyco_script_group_##name, name - pyco_script_settled_##name, (per_1024)); \\\n"
         "    PYCO_SCRIPT_VM_ROUTINE_CHARGE(steps_quiet(name, (per_1024)) - steps_quiet(pyco_script_settled_##name, (per_1024)), trap) \\\n"),
        ("            counter->owed = saturated_sum(counter->owed,", "            ::pyco_script_trace_owe(units, per_1024);\n            counter->owed = saturated_sum(counter->owed,"),
        ("                context->counter->owed = before;\n", "                ::pyco_script_trace_owed_back((context->counter->owed - before) / STEPS_PER_1024_COUNTED_VISIT);\n                context->counter->owed = before;\n"),
        ("PYCO_SCRIPT_VM_ROUTINE_CHARGE(fixed_row(opcode_t::map_find), ", "PYCO_SCRIPT_VM_ROUTINE_CHARGE(" + paid % ("map_find", "map_find")),
        ("PYCO_SCRIPT_VM_ROUTINE_CHARGE(elements.element < bytecode::TYPE_COUNT ? 0 : fixed_row(opcode_t::equal_records), ",
         "PYCO_SCRIPT_VM_ROUTINE_CHARGE(elements.element < bytecode::TYPE_COUNT ? 0 : " + paid % ("equal_records", "equal_records")),
        ("            uint64_t owed = context->counter->owed;\n", "            ::pyco_script_trace_settle();\n            uint64_t owed = context->counter->owed;\n")])
    named = ", ".join(f'{{{value}, "{name}"}}' for name, value in own.items())
    tool = edited(MEASURE, text_of(tree, MEASURE), [
        ('#include "constant_kinds.inc"\n', '#include "constant_kinds.inc"\n\n' + f"struct trace_rate_t\n{{\n    uint64_t rate;\n    const char *name;\n}};\nstatic const trace_rate_t TRACE_RATES[] = {{{named}}};\n" + '#include "charge_trace.inc"\n'),
        ("constant_kind_steps(compiler, kind, kind.first, false, source->data, source->room);\n", "traced_steps(compiler, kind, 2, source->data, source->room);\n"),
        ("constant_kind_steps(compiler, kind, kind.second, false, source->data, source->room);\n", "traced_steps(compiler, kind, 3, source->data, source->room);\n"),
        ("second >= first && (second - first) % (kind.second - kind.first) == 0;\n        return counted ? (second - first) / (kind.second - kind.first) : 0;",
         "second >= first;\n        return counted ? second - first : 0;")])
    return {HEADER: header, VM: vm, MEASURE: tool}


Trace = collections.namedtuple("Trace", "rows paid units steps")


def read_trace(text, opcodes):
    """Each kind's rows, routine-paid fixed charges, units and steps an iteration: its 3 iterations less its 2."""
    counted = {"COUNT": collections.defaultdict(collections.Counter), "FIXED": collections.defaultdict(collections.Counter), "UNITS": collections.defaultdict(collections.Counter)}
    steps = {}
    for line in text.replace("\r", "").split("\n"):
        word = line.split()
        if len(word) == 6 and word[0] == "COUNT":
            counted["COUNT"][word[1], int(word[2])][opcodes[int(word[3])], word[4]] += int(word[5])
        elif len(word) == 5 and word[0] == "FIXED":
            counted["FIXED"][word[1], int(word[2])][opcodes[int(word[3])]] += int(word[4])
        elif len(word) == 7 and word[0] == "UNITS":
            counted["UNITS"][word[1], int(word[2])][word[3], int(word[4]), int(word[5])] += int(word[6])
        elif found := re.match(r"(\S+)\s+(\d+) steps an iteration", line):
            steps[found[1]] = int(found[2])

    def less(what, kind):
        more, fewer = counted[what][kind, 3], counted[what][kind, 2]
        return {key: more[key] - fewer[key] for key in {*more, *fewer} if more[key] != fewer[key]}
    return {kind: Trace(less("COUNT", kind), less("FIXED", kind), less("UNITS", kind), steps[kind]) for kind in steps}


# ---- the recorder --------------------------------------------------------------------------------------------------

def once(text, pattern, new, what):
    text, found = re.subn(pattern, new, text)
    if found != 1:
        raise Refused(f"{what} is there {found} times")
    return text


def names_of(rows, listed):
    """A list of constant_rows.inc: (its span, its lines, each entry's (line, value's name))."""
    block = re.search(rf"{listed}\[\] = \{{\n(.*?)\n\}};", rows, re.S)
    if not block:
        raise Refused(f"no {listed} in {ROWS}")
    lines = block[1].split("\n")
    return block, lines, [(at, found[1]) for at, line in enumerate(lines) if (found := re.match(r"    CONSTANT_\w+_ROW\((\w+),", line))]


def recorded(header, rows, figures):
    """vm_compile_time.h with the figures: every rate, every table, `fixed_row`'s cases gathered by their value."""
    rates = {name for name in figures if not is_fixed(name)}
    if rates != set(rates_of(header)):
        raise Refused(f"rates given apart from the header's: {', '.join(sorted(rates ^ set(rates_of(header))))}")
    left = {place: value for place, value in figures.items() if is_fixed(place) and value}
    for name in rates:
        header = once(header, rf"(constexpr uint64_t STEPS_PER_1024_{name} = )\d+;", rf"\g<1>{figures[name]};", name)
    for table, (listed, _) in TABLES.items():
        names = [name for _, name in names_of(rows, listed)[2]]
        values = [left.pop(f"{table}[{at}]", 0) for at in range(len(names))]
        body = "".join(f"{' ' * 16}{str(value) + ',':<6} // {name}\n" for value, name in zip(values, names))
        whole = "{\n" + body + " " * 12 + "};" if any(values) else "{};"
        header = once(header, rf"(constexpr uint32_t {table}\[[^\]]+\] = )\{{[^}}]*\}};", lambda found: found[1] + whole, table)
    order = [name for _, name in names_of(rows, "CONSTANT_OPCODE_ROWS")[2]]
    if unknown := [place for place in left if place not in order]:
        raise Refused(f"no such fixed charge: {', '.join(unknown)}")
    grouped = collections.defaultdict(list)
    for name in sorted(left, key=order.index):
        grouped[left[name]].append(name)
    cases = "".join("".join(f"{' ' * 16}case bytecode::opcode_t::{name}:\n" for name in names) + f"{' ' * 20}return {value};\n" for value, names in sorted(grouped.items()))
    switch = fixed_switch(header)
    return header[:switch.start(2)] + cases + header[switch.start(3):]


def restated(kinds_text, trace, before, after):
    """constant_kinds.inc with each kind's statement as its trace gives it: its deciding charge first, then every fixed
    charge it pays, its units by their size and the pairs' steps, which no unit makes. `before`: the figures the trace
    was made at, `after` those recorded. A statement that says the same already stays as it is; a kind whose counts
    differ from one iteration to the next is left to the tool's own check."""
    made_at = {**before, **distinct({name: value for name, value in before.items() if not is_fixed(name)})}
    room = int(re.search(r"\bCONSTANT_CHARGES = (\d+);", kinds_text)[1])
    pieces, changed, left, wrong = [], [], [], []
    for name, piece in chunks_of(kinds_text):
        if name is None:
            pieces.append(piece)
            continue
        kind, found = statement_of(name, piece)
        if name not in trace:
            wrong.append(f"{name}: not traced")
            continue
        ran = trace[name]
        if any(times < 0 for times in [*ran.rows.values(), *ran.units.values()]):
            left.append(name)
            pieces.append(piece)
            continue
        pays = collections.Counter()
        for (opcode, at), times in ran.rows.items():
            pays[f"{TABLE_OF[opcode]}[{at}]" if opcode in TABLE_OF else opcode] += times
        for opcode, times in ran.paid.items():
            pays[opcode] += times
        instructions = sum(ran.rows.values())
        fixed = [c._replace(times=pays[c.place]) for c in kind.charges if is_fixed(c.place)]
        wrong += [f"{name}: {c.place} never runs" for c in fixed if c.times == 0]
        fixed += [Charge(times, 1, place, 0) for place, times in sorted(pays.items()) if after.get(place, 0) and place not in {c.place for c in fixed}]
        units = [Charge(times, count, rate, blocks) for (rate, count, blocks), times in ran.units.items()]
        pairs = ran.steps - instructions - sum(steps_of(c, made_at) for c in units) - sum(times * before.get(place, 0) for place, times in pays.items())
        # Not stated: a charge that makes no step at four times its rate, and an ordinary map's probes, held apart.
        shown = [c for c in units if (c.blocks or c.units * after[c.place] * 4 >= 1024) and not (c.place == "PROBE" and kind.probed)]
        shown.sort(key=lambda c: (-steps_of(c, after), c.place, c.units, c.blocks))
        first = kind.charges[0].place if kind.charges else None
        lead = []
        if first and first != "PAIR_STEP" and not is_fixed(first):
            lead = [c for c in shown if c.place == first][:1]
            wrong += [] if lead else [f"{name}: its deciding {first} is not charged"]
        charges = lead + fixed + [c for c in shown if c not in lead] + ([Charge(1, pairs, "PAIR_STEP", 0)] if pairs else [])
        wrong += [f"{name}: {ran.steps} steps, less than its instructions and charges"] if pairs < 0 else []
        wrong += [f"{name}: {len(charges)} charges, past CONSTANT_CHARGES"] if len(charges) > room else []
        tiny = {c for c in kind.charges if c.place in after and not is_fixed(c.place) and not c.blocks and c.units * after[c.place] * 4 < 1024}
        if kind.instructions != instructions or sorted(c for c in kind.charges if c not in tiny) != sorted(charges):
            changed.append(name)
            piece = f"{piece[:found.start()]}, {instructions}, {{{', '.join(charge_text(c) for c in charges)}}}, {kind.probed}}},{piece[found.end():]}"
        pieces.append(piece)
    if wrong:
        raise Refused("nothing recorded: " + "; ".join(wrong))
    return "".join(pieces), changed, left


def charge_text(charge):
    if charge.place == "COUNTED_VISIT":
        return f"CONSTANT_OWED({charge.times}, {charge.units}, {charge.blocks})"
    if entry := re.fullmatch(r"(\w+)\[(\d+)\]", charge.place):
        return f"CONSTANT_FIXED_ENTRY({charge.times}, {entry[1]}, {entry[2]})"
    return f"CONSTANT_FIXED_ROW({charge.times}, {charge.place})" if is_fixed(charge.place) else f"CONSTANT_CHARGE({charge.times}, {charge.units}, {charge.place})"


def renamed(rows, kinds_text):
    """constant_rows.inc with each entry's kinds those whose charges name it (AQ515)."""
    charging = collections.defaultdict(set)
    for kind in kinds_of(kinds_text).values():
        for charge in kind.charges:
            charging[charge.place].add(kind.name)
    named, unmeasured = 0, []
    for listed, table in [("CONSTANT_OPCODE_ROWS", None)] + [(listed, table) for table, (listed, _) in TABLES.items()]:
        block, lines, entries = names_of(rows, listed)
        for at, (line, name) in enumerate(entries):
            who = ", ".join(sorted(charging.get(f"{table}[{at}]" if table else name, ())))
            found = re.match(r'(    CONSTANT_\w+_ROW\(\w+, )"([^"]*)", "([^"]*)"\),$', lines[line])
            if not found:
                raise Refused(f"{listed}: {lines[line].strip()} is not read")
            unmeasured += [name] if found[2] and not who else []
            if who and who != found[2]:
                lines[line] = f'{found[1]}"{who}", ""),'
                named += 1
        rows = rows[:block.start(1)] + "\n".join(lines) + rows[block.end(1):]
    if unmeasured:
        raise Refused(f"no kind charges: {', '.join(unmeasured)}")
    return rows, named


def record(tree, figures, power, trace_text):
    """The figures in the tree's files, {path: text}, and what changed."""
    header, rows = text_of(tree, HEADER), text_of(tree, ROWS)
    before = {**rates_of(header), **tables_of(header)}
    opcodes = re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+),", text_of(tree, OPCODES), re.M)
    kinds, changed, left = restated(text_of(tree, KINDS), read_trace(trace_text, opcodes), before, figures)
    rows, named = renamed(rows, kinds)
    texts = {HEADER: recorded(header, rows, figures), KINDS: kinds, ROWS: rows,
             STEPS_HEADER: once(text_of(tree, STEPS_HEADER), r"(constexpr uint64_t STEPS = uint64_t\{1\} << )\d+;", rf"\g<1>{power};", "the step limit"),
             CHAPTER: once(text_of(tree, CHAPTER), r"\*\*Steps: [\d,]+ \(2\^\d+\),\*\*", f"**Steps: {2 ** power:,} (2^{power}),**", "the chapter's step limit")}
    different = [path for path, text in texts.items() if text != text_of(tree, path)]
    said = (f"{len(rates_of(header))} rates, {sum(1 for p, v in figures.items() if is_fixed(p) and v)} fixed charges, 2^{power}; {len(changed)} kinds restated"
            f"{': ' + ', '.join(changed) if changed else ''}; left to the tool's own check: {', '.join(left) or 'none'}; {named} rows' kinds named anew; changed: {', '.join(different) or 'nothing'}")
    return texts, said


def write(tree, texts):
    for path, text in texts.items():
        if text != text_of(tree, path):
            with open(os.path.join(tree, path), "w") as file:
                file.write(text)


# ---- a measure's directory -----------------------------------------------------------------------------------------

def frozen(source, destination):
    """The repository's files, tracked and new, copied; gives `<sha256>  <path>` lines."""
    listed = subprocess.run(["git", "-C", source, "ls-files", "-co", "--exclude-standard", "-z"], capture_output=True, text=True, check=True).stdout.split("\0")
    lines = []
    for path in sorted(p for p in listed if p and os.path.isfile(os.path.join(source, p))):
        os.makedirs(os.path.dirname(os.path.join(destination, path)), exist_ok=True)
        shutil.copy2(os.path.join(source, path), os.path.join(destination, path))
        with open(os.path.join(destination, path), "rb") as file:
            lines.append(f"{hashlib.sha256(file.read()).hexdigest()}  {path}")
    return lines


def built(tree, directory, what, say, stem):
    """The tool of a frozen tree, built on release through the gate and run with --steps: (its path, that output)."""
    with open(os.path.join(directory, f"{stem}.out"), "w") as out:
        if subprocess.run(["cmake", "--preset", "release"], cwd=tree, stdout=out, stderr=out).returncode != 0:
            raise Refused(f"{what}: the configure failed ({stem}.out)")
        command = ["cmake", "--build", os.path.join(tree, "build/release"), "-j", "4", "--target", TOOL]
        if subprocess.run(["bash", os.path.join(HERE, "gated.sh"), os.path.join(directory, "progress.log"), what, "dev", "2", *command], stdout=out, stderr=out).returncode != 0:
            raise Refused(f"{what}: the build failed ({stem}.out)")
    binary, steps = os.path.join(tree, "build/release/bin", TOOL), os.path.join(directory, f"{stem}-steps.out")
    subprocess.run(["bash", os.path.join(HERE, "held_launch.sh"), os.path.join(directory, "progress.log"), "120", steps, binary, "--steps"], check=False)
    with open(steps, errors="replace") as file:
        text = file.read()
    say(f"{what}: built and run with --steps, {(re.search(r'exited with status = .*', text) or ['no clean exit'])[0].strip()}")
    return binary, text


def build(directory, tree, say):
    os.makedirs(directory, exist_ok=True)
    kept = os.path.join(directory, "tree")
    if os.path.exists(kept):
        raise Refused(f"{kept} is there already: a measure keeps the one binary it began with")
    lines = frozen(tree, kept)
    refuse_cycles(kinds_of(text_of(kept, KINDS)))
    with open(os.path.join(directory, "manifest.txt"), "w") as file:
        file.write("\n".join(lines) + "\n")
    binary, text = built(kept, directory, "the measure's tool", say, "build")
    if "exited with status = 0 " not in text:
        raise Refused("the kinds do not hold (build-steps.out)")
    shutil.copy2(binary, os.path.join(directory, TOOL))
    say(f"{len(lines)} files frozen, {len(kinds_of(text_of(kept, KINDS)))} kinds held")


def trace(directory, say):
    copy = os.path.join(directory, "trace-tree")
    if not os.path.exists(copy):
        shutil.copytree(os.path.join(directory, "tree"), copy, ignore=shutil.ignore_patterns("build"))
        for path, text in traced(copy).items():
            with open(os.path.join(copy, path), "w") as file:
                file.write(text)
        subprocess.run(["git", "init", "-q", copy], check=True)  # its CMake asks git for its files
    text = built(copy, directory, "the trace's tool", say, "trace")[1]
    kinds = kinds_of(text_of(copy, KINDS))
    counted = read_trace(text, re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+),", text_of(copy, OPCODES), re.M))
    missing = [name for name in kinds if name not in counted or not counted[name].rows]
    if missing:
        raise Refused(f"not traced: {', '.join(missing[:8])}")
    with open(os.path.join(directory, "trace.out"), "w") as file:
        file.write(text.replace("\r", ""))
    say(f"{len(counted)} kinds traced")


def same_bytes(directory, tree):
    """The files a recording changes or reads, held to the bytes the measure was made on."""
    with open(os.path.join(directory, "manifest.txt")) as file:
        frozen_as = dict(reversed(line.rstrip("\n").split("  ", 1)) for line in file)
    for path in (HEADER, KINDS, ROWS, STEPS_HEADER, VM, OPCODES, MEASURE):
        with open(os.path.join(tree, path), "rb") as file:
            if hashlib.sha256(file.read()).hexdigest() != frozen_as.get(path):
                raise Refused(f"{path} is not the one the measure was made on")


# ---- the self-test -------------------------------------------------------------------------------------------------

PLANTED = """
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"bytes", "", "", "", "", 1, 2, 10, {CONSTANT_CHARGE(1, 4096, BYTE), CONSTANT_FIXED_ROW(1, copy)}, 0},
    {"bytes-slow", "", "", "", "", 1, 2, 10, {CONSTANT_CHARGE(1, 4096, BYTE)}, 0},
    {"blocks", "", "", "", "", 1, 2, 10, {CONSTANT_CHARGE(1, 1, BLOCK_MADE)}, 0},
    {"row-copy", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, copy)}, 0},
    {"row-push-pop", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, push), CONSTANT_FIXED_ROW(1, pop), CONSTANT_FIXED_ROW(1, copy)}, 0},
"""


def planted_output(kinds, costs, instruction=1.0, status=0, faults=""):
    """A batch's output as the tool prints it, each kind at a cost in instructions."""
    lines = []
    for name in kinds:
        ns = (5 if name == "loop" else costs[name]) * instruction
        lines.append(f"{name}  planted: 1 iterations 0.001 s, 2 iterations 0.300 s; 0.000000001 s an iteration ({ns:.4f} ns), 5 steps an iteration, 0.000000001 s a step\r")
        if name == "loop":
            lines.append(f"                  {instruction:.4f} ns an instruction, the loop's iteration over its 5\r")
    lines += ["constant_measure: 0 kinds failed\r", "constant_measure: 2 rates in vm_compile_time.h, decided by no kind: none\r", "constant_measure: 2 of 2 planted rates without a kind seen\r", faults,
              f"Process 1 exited with status = {status} (0x0000000{status}) \r"]
    return "\n".join(lines) + "\n"


class PlantedMachine:
    """A machine whose clock moves only as the driver sleeps, whose load and runs are planted, and whose binary costs what
    `costs(run, kind)` says."""

    def __init__(self, costs, load=lambda now: 2.0, loop=lambda run: 1.0, others=lambda now: 0):
        self.time, self.costs, self.loads, self.loop_of, self.others_of = 0.0, costs, load, loop, others
        self.claim, self.launched, self.taken = None, [], 0

    def now(self):
        return self.time

    def sleep(self, seconds):
        self.time += seconds

    def load(self):
        return self.loads(self.time)

    def level(self):
        return "1"

    def swap(self):
        return 100.0

    def others(self):
        return self.others_of(self.time)

    def take(self):
        self.claim, self.taken = "claim", self.taken + 1

    def give_back(self):
        self.claim = None

    def launch(self, binary, arguments, out, place):
        run, kinds = os.path.basename(os.path.dirname(out)), arguments[0][len("--kinds="):].split(",")
        self.launched.append((run, place, kinds))
        with open(out, "w") as file:
            file.write(planted_output(kinds, {k: self.costs(run, k) for k in kinds}, self.loop_of(run)))
        ends, machine = self.time + 30, self

        class Process:
            def poll(self):
                return 0 if machine.time >= ends else None
        return Process()

    def end(self, process, binary):
        pass


def self_test(tree):
    wrong = []

    def held(what, got, expected):
        if got != expected:
            wrong.append(f"{what}: {got!r}, not {expected!r}")

    def refused(what, call, part):
        try:
            call()
            wrong.append(f"{what}: not refused")
        except Refused as why:
            if part not in str(why):
                wrong.append(f"{what}: refused as {why}")
    kinds, rates = kinds_of(PLANTED), ["BYTE", "BLOCK_MADE"]
    # bytes: 10 instructions, 80.5 for its 4,096 bytes and copy's 5; push and pop 8 each beside copy's 5; blocks 22.2.
    true = {"bytes": 95.5, "bytes-slow": 70.0, "blocks": 32.2, "row-copy": 14.4, "row-push-pop": 30.3}

    def run_as(name, costs, binary="one", place=None, faults=()):
        number = int(name.split("-")[1])
        return Run(name, binary, str((number - 1) * PLACE_BYTES) if place is None else place, {"loop": (5.0, 5.0, 5), **{k: (c, c, 5) for k, c in costs.items()}}, [5.0], list(faults))

    reading = read_measure(kinds, rates, [run_as("run-1", true), run_as("run-2", {k: c * 1.01 for k, c in true.items()})])
    held("two runs that agree", (reading.again, reading.in_the_way), ([], []))
    # 96.455 - 10 - 5 over 4,096 x 1024 = 20.36; 32.522 - 10 = 22.522 x 1024 = 23062.5; 14.544 - 10 = 4.54; 15.603 by 2.
    held("each figure rounded up, past the kind's other charges", {p: reading.figures[p] for p in sorted(reading.by)}, {"BLOCK_MADE": 23063, "BYTE": 21, "copy": 5, "pop": 8, "push": 8})
    held("the step limit", reading.power, 31)
    held("the figures as text, read again", read_figures(figures_text(reading, rates)), ({**{p: reading.figures[p] for p in reading.by}}, 31))
    one = {**true, "bytes": 140.0, "bytes-slow": 60.0}
    reading = read_measure(kinds, rates, [run_as("run-1", true), run_as("run-2", one)])
    held("a deciding kind that disagrees is named, one that decides nothing is not", (reading.again, reading.in_the_way), (["bytes"], ["to run again: bytes"]))
    reading = read_measure(kinds, rates, [run_as("run-1", true), run_as("run-2", {k: c for k, c in true.items() if k != "blocks"})])
    held("a kind missing from a run", reading.in_the_way, ["blocks is in one run alone"])
    refused("runs of two binaries", lambda: read_measure(kinds, rates, [run_as("run-1", true), run_as("run-2", true, binary="two")]), "different binaries")
    refused("two runs at one place", lambda: read_measure(kinds, rates, [run_as("run-1", true), run_as("run-2", true, place="0")]), "one place of the stack")
    held("a tool's own fault", read_measure(kinds, rates, [run_as("run-1", true, faults=["x"]), run_as("run-2", true)]).in_the_way, ["x"])
    held("the rows a kind's name spells", [deciding(kinds[k]) for k in ("bytes", "row-copy", "row-push-pop")], [("BYTE",), ("copy",), ("push", "pop")])

    refused("two kinds of one name", lambda: kinds_of(PLANTED + PLANTED.split("\n")[-2] + "\n"), "kinds of one name: row-push-pop")
    # Two fixed charges each decided by a kind that pays the other: refused; apart once one has a kind of its own.
    circle = """
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-make", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, make), CONSTANT_FIXED_ROW(1, write)}, 0},
    {"row-write", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(2, write), CONSTANT_FIXED_ROW(1, make)}, 0},
"""
    refused("two fixed charges decided through one another", lambda: solve(kinds_of(circle), {"row-make": 30.0, "row-write": 36.0}, []), "one another, so no figure is theirs alone (give one a kind that pays none of the rest): make, write")
    apart = kinds_of(circle.replace("CONSTANT_FIXED_ROW(1, make), CONSTANT_FIXED_ROW(1, write)}", "CONSTANT_FIXED_ROW(1, make)}"))
    backwards = dict(reversed(apart.items()))
    held("the same two, one with a kind that pays it alone", solve(apart, {"row-make": 22.0, "row-write": 38.0}, [])[0], {"make": 12, "write": 8})
    held("and with the kinds in the other order", solve(backwards, {"row-make": 22.0, "row-write": 38.0}, [])[0], {"make": 12, "write": 8})
    held("a row 2 past its instruction pays 2, one 1 past it nothing", [solve(apart, {"row-make": cost, "row-write": 38.0}, [])[0]["make"] for cost in (12.0, 11.0)], [2, 0])
    # What a chain decides: a plain kind that pays the same row keeps its own row's whole figure; a chain on it does not.
    linked = kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-unpack", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, unpack), CONSTANT_FIXED_ROW(1, left)}, 0},
    {"chain-left", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, left)}, 0},
    {"chain-over", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, over), CONSTANT_FIXED_ROW(4, left)}, 0},
""")
    held("a chain each 0.8 past its own owes none, each 1.1 past pays 2", [solve(linked, {"row-unpack": 22.0, "chain-left": 9 + 4 * each, "chain-over": 45.0}, [])[0]["left"] for each in (0.8, 1.1)], [0, 2])
    held("the check holds it at none", check(linked, {"unpack": 0, "left": 0, "over": 0}, 31, [run_as("check-1", {"row-unpack": 10.0, "chain-left": 12.2, "chain-over": 9.0})])[0], "HOLDS")
    # A chain is held by its time, every other kind by its charge too (AQ671): the chain's 33 steps, the rows' 33 and 16.
    waits = kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"chain-left", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, left)}, 0},
    {"row-right", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, right)}, 0},
    {"row-load", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, load)}, 0},
""")

    def waited(held_at, **costs):
        return check(waits, held_at, 31, [run_as(f"check-{at}", {name.replace("_", "-"): cost for name, cost in costs.items()}) for at in (1, 2, 3)])[0]
    owed = {"left": 6, "right": 6, "load": 6}
    held("the check: a chain at 1.3 of its charge, within its time", waited(owed, chain_left=40.2, row_right=33.0, row_load=16.0), "HOLDS")
    held("the check: a chain past its time", waited(owed, chain_left=50.0, row_right=33.0, row_load=16.0), "NOT HELD: a higher figure stands, to be recorded: chain-left")
    held("the check: a row at 1.06 of its charge", waited(owed, chain_left=33.0, row_right=33.0, row_load=16.36), "NOT HELD: a higher figure stands, to be recorded: row-load")
    held("the check: four rows a turn, each 0.8 past its own, held at none", waited({"left": 0, "right": 0, "load": 0}, chain_left=9.0, row_right=12.2, row_load=10.0), "HOLDS")
    held("a row beside a chained one keeps its charge", solve(linked, {"row-unpack": 22.0, "chain-left": 33.0, "chain-over": 45.0}, [])[0], {"unpack": 12, "left": 6, "over": 3})
    # What a fork decides: a plain kind and a chain that run the same row, foreseen, keep their own rows' whole figures,
    # and the fork keeps its own beside rows no line of it waits for.
    forked = kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-unpack", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, unpack), CONSTANT_FIXED_ROW(1, turn)}, 0},
    {"chain-left", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, left), CONSTANT_FIXED_ROW(1, turn)}, 0},
    {"fork-turn", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, turn), CONSTANT_FIXED_ROW(4, left)}, 0},
    {"fork-turn-left", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, turn_left), CONSTANT_FIXED_ROW(4, left), CONSTANT_FIXED_ROW(1, turn)}, 0},
""")
    held("what a fork decides is taken out of no other kind", solve(forked, {"row-unpack": 22.0, "chain-left": 33.0, "fork-turn": 53.0, "fork-turn-left": 49.0}, [])[0],
         {"unpack": 12, "left": 6, "turn": 11, "turn_left": 10})
    held("the rows a chain's name spells", deciding(kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"chain-push-pop", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(4, push), CONSTANT_FIXED_ROW(4, pop)}, 0},
""")["chain-push-pop"]), ("push", "pop"))
    # A line of two rows costs 12 past its instructions and runs each four times: 3 a run of the two, half of it each
    # where every cycle passes both, the whole of it each where one may be in a cycle without the other.
    paired = lambda name: kinds_of(f"""
    {{"loop", "", "", "", "", 1, 2, 5, {{}}, 0}},
    {{"{name}", "", "", "", "", 1, 2, 10, {{CONSTANT_FIXED_ROW(4, push), CONSTANT_FIXED_ROW(4, pop)}}, 0}},
""")
    held("a pair's rest is shared by its rows, or whole for each", [solve(paired(name), {name: 22.0}, [])[0] for name in ("chain-push-pop", "chain-both-push-pop")], [{"push": 2, "pop": 2}, {"push": 3, "pop": 3}])
    # `load` runs `zero`, free when the kinds were recorded and so not stated, and the chained `left`: settled, `zero`'s
    # new charge is taken out of `load`, `left`'s is not, and the table recorded solves the same runs alike.
    unstated = """
constexpr uint32_t CONSTANT_CHARGES = 4;
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-zero", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, zero)}, 0},
    {"row-load", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, load)}, 0},
    {"chain-left", "", "", "", "", 1, 2, 9, {CONSTANT_FIXED_ROW(4, left)}, 0},
"""
    codes = ["add", "left", "zero", "load"]
    runs_rows = {"loop": (4, 1, 0, 0), "row-zero": (8, 1, 1, 0), "row-load": (7, 1, 1, 1), "chain-left": (5, 4, 0, 0)}
    ran = "\n".join([f"COUNT {name} {turn} {at} - {times * turn}" for name, rows in runs_rows.items() for at, times in enumerate(rows) if times for turn in (2, 3)]
                    + [f"{name}  {sum(rows)} steps an iteration" for name, rows in runs_rows.items()])
    free = {"zero": 0, "load": 0, "left": 0}
    timed = [run_as(f"run-{number}", {"row-zero": 13.5, "row-load": 22.0, "chain-left": 33.0}) for number in (1, 2)]
    reading = settled(unstated, [], timed, read_trace(ran, codes), free)
    held("a row charged for the first time taken out where it runs", reading.figures, {"zero": 4, "load": 8, "left": 6})
    recorded_as = kinds_of(restated(unstated, read_trace(ran, codes), free, reading.figures)[0])
    held("the table as recorded states each", {c.place for c in recorded_as["row-load"].charges}, {"load", "zero", "left"})
    held("and solves the same runs alike", read_measure(recorded_as, [], timed).figures, reading.figures)
    # The loop's own row charged by a kind of its own: the loop states it and decides nothing.
    alone = """
constexpr uint32_t CONSTANT_CHARGES = 2;
    {"loop", "", "", "", "", 1, 2, 2, {}, 0},
    {"chain-left", "", "", "", "", 1, 2, 5, {CONSTANT_FIXED_ROW(4, left)}, 0},
"""
    ran = "\n".join(f"COUNT {name} {turn} {at} - {times * turn}" for name, rows in (("loop", ((0, 1), (1, 1))), ("chain-left", ((0, 1), (1, 4)))) for at, times in rows for turn in (2, 3))
    ran += "\nloop  2 steps an iteration\nchain-left  5 steps an iteration"
    text, changed, _ = restated(alone, read_trace(ran, ["add", "left"]), {"left": 0}, {"left": 3})
    looped = kinds_of(text)
    held("the loop's row charged is the loop's to state", (changed, looped["loop"].charges, deciding(looped["loop"])), (["loop"], [Charge(1, 1, "left", 0)], ()))

    # The final check, at the figures the first reading gives.
    figures, power = {"BYTE": 21, "BLOCK_MADE": 23063, "copy": 5, "push": 8, "pop": 8}, 31
    charged = {name: float(charged_steps(kind, figures)) for name, kind in kinds.items() if name != "loop"}

    def verdict(*costs):
        return check(kinds, figures, power, [run_as(f"check-{at + 1}", c) for at, c in enumerate(costs)])[0]
    held("the check: within", verdict({**charged, "bytes": 15 + 84 * 1.04}), "HOLDS")
    held("the check: a unit past", verdict({**charged, "bytes": 15 + 84 * 1.06}), "to run again: bytes")
    held("the check: a fixed charge past", verdict({**charged, "row-copy": 15.5}), "to run again: row-copy")
    slow = run_as("check-1", charged)
    slow.kinds["blocks"] = (charged["blocks"], charged["blocks"] * 1.5, 5)
    held("the check: a step past the limit's time", check(kinds, figures, power, [slow])[0], "to run again: blocks")
    held("the check: one more run, the other owed", verdict({**charged, "bytes": 140}, {"bytes": 99}), "to run again: bytes")
    held("the check: a place's mark", verdict({**charged, "bytes": 200}, {"bytes": 99}, {"bytes": 98}), "HOLDS")
    held("the check: a higher figure stands", verdict({**charged, "bytes": 140}, {"bytes": 99}, {"bytes": 139}), "NOT HELD: a higher figure stands, to be recorded: bytes")
    held("the check: no two agree", verdict({**charged, "bytes": 200}, {"bytes": 99}, {"bytes": 140}), "NOT HELD: no two figures agree: bytes")
    held("the check: a kind not run", verdict({k: c for k, c in charged.items() if k != "blocks"}), "NOT HELD: the tool's own checks")
    # push and pop at 8 each with copy's 5: the kind costs 10 + 5 + 16. At 21 the three need 11 of their 21: 10 over,
    # past 7.2.
    held("the check: fixed charges past their rows' cost", verdict({**charged, "row-push-pop": 21.0}), "to run again: row-push-pop")
    held("the check: at two more places too", verdict({**charged, "row-push-pop": 21.0}, {"row-push-pop": 20.8}, {"row-push-pop": 20.9}),
         "NOT HELD: charged past the rows' cost, to be recorded: row-push-pop 21 for 11.0 (pop 8 for 3.0, push 8 for 3.0)")
    # Beside the measure (AQ671): the program the figures were taken in needs what this one does not, or neither does and
    # the charge holds another row's cost (AQ525).
    twice = [run_as(f"check-{at + 1}", c) for at, c in enumerate(({**charged, "row-push-pop": 21.0}, {"row-push-pop": 20.8}, {"row-push-pop": 20.9}))]
    held("the check: a charge the measure's program needs", check(kinds, figures, power, twice, {"row-push-pop": charged["row-push-pop"]})[0], "HOLDS")
    held("the check: a charge neither program needs", check(kinds, figures, power, twice, {"row-push-pop": 21.5})[0],
         "NOT HELD: charged past the rows' cost, to be recorded: row-push-pop 21 for 11.5 (pop 8 for 3.2, push 8 for 3.2)")
    both = [run_as(f"check-{at + 1}", c) for at, c in enumerate(({**charged, "row-push-pop": 21.0, "bytes": 140}, {"row-push-pop": 20.8, "bytes": 139}, {"row-push-pop": 20.9, "bytes": 140}))]
    held("the check: both sides in one verdict", check(kinds, figures, power, both)[0],
         "NOT HELD: a higher figure stands, to be recorded: bytes; and charged past the rows' cost, to be recorded: row-push-pop 21 for 11.0 (pop 8 for 3.0, push 8 for 3.0)")
    held("the check: a low figure its place's alone", verdict({**charged, "row-push-pop": 21.0}, {"row-push-pop": 30.0}, {"row-push-pop": 30.2}), "HOLDS")
    held("the check: within a run's own noise of its charge", verdict({**charged, "row-push-pop": 24.5}), "HOLDS")
    # `zero` goes from 1.5 past its instructions to 0.9 and owes none, so `load` owes 2 and `mix` 7, not 13: no kind's
    # sum moved.
    chain = kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-zero", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, zero)}, 0},
    {"row-load", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(1, load), CONSTANT_FIXED_ROW(1, zero)}, 0},
    {"row-mix", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(2, mix), CONSTANT_FIXED_ROW(6, load)}, 0},
""")
    before, after = {"row-zero": 11.5, "row-load": 12.7, "row-mix": 36.0}, {"row-zero": 10.9, "row-load": 11.8, "row-mix": 35.5}
    recording = solve(chain, before, [])[0]
    held("a chain of rows recorded", recording, {"zero": 2, "load": 0, "mix": 13})
    held("the same chain a row across 1 later", solve(chain, after, [])[0], {"zero": 0, "load": 2, "mix": 7})
    held("its recording held by the later run", overcharged(chain, recording, after), [])
    held("`load` charged beside a `mix` that holds it", [o[0] for o in overcharged(chain, {**recording, "load": 5}, after)], ["row-load", "row-mix"])
    # A row 0.9 past its instruction owes none, and its runs still cost what they do: sixteen a turn recorded at 3 are 48
    # for the 14.4 they need, 33.6 over, within 35.7; judged as needing nothing they would be 48 over.
    many = kinds_of("""
    {"loop", "", "", "", "", 1, 2, 5, {}, 0},
    {"row-many", "", "", "", "", 1, 2, 10, {CONSTANT_FIXED_ROW(16, many)}, 0},
""")
    held("a row too near its instruction to owe", solve(many, {"row-many": 24.4}, [])[0], {"many": 0})
    held("such a row judged by what its runs need", overcharged(many, {"many": 3}, {"row-many": 24.4}), [])
    held("and past that named", [o[0] for o in overcharged(many, {"many": 4}, {"row-many": 24.4})], ["row-many"])

    scratch = tempfile.mkdtemp(prefix="charge_measure_self_test_")
    try:
        _self_test_driver(scratch, held, refused, kinds, rates, true)
        if tree:
            _self_test_tree(tree, held, refused)
    finally:
        shutil.rmtree(scratch)
    print("\n".join(f"charge_measure self-test: FAILED: {line}" for line in wrong) or "charge_measure self-test: passed")
    return 1 if wrong else 0


def _self_test_driver(scratch, held, refused, kinds, rates, true):
    said = []

    def driver(name, machine, end=None):
        directory = os.path.join(scratch, name)
        os.makedirs(directory, exist_ok=True)
        with open(os.path.join(directory, TOOL), "w") as file:
            file.write(f"planted {name.split('.')[0]}")
        return Driver(directory, machine, said.append, end)
    # A kind slow at the first run's place alone: named by the first two, settled by the third.
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0) * (1.5 if (run, kind) == ("run-1", "bytes") else 1))
    reading = measure(driver("placed", machine), kinds, rates)
    held("a kind slow at one place, settled by a later run", (reading.in_the_way, reading.figures.get("BYTE")), ([], 21))
    figures = reading.figures
    held("the runs' places and what they ran", [(run, place, len(k)) for run, place, k in machine.launched], [("run-1", 0, 6), ("run-2", 1024, 6), ("run-3", 2048, 2)])
    held("two readings 3 minutes apart before the first batch, and one claim", (machine.taken, machine.time >= 180), (1, True))
    machine = PlantedMachine(lambda run, kind: 0)
    held("the same command again runs nothing", (measure(driver("placed", machine), kinds, rates).in_the_way, machine.launched), ([], []))
    with open(os.path.join(scratch, "placed", TOOL), "a") as file:
        file.write(" rebuilt")
    refused("a run gone on with by another binary", lambda: Driver(os.path.join(scratch, "placed"), machine, said.append).run("run-1", batches_of(kinds)), "another binary")
    # A load that passes 10 during the first batch: void, waited out, and not counted.
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0), load=lambda now: 12.0 if 190 <= now < 600 else 2.0)
    held("a batch under load is void and runs again", (measure(driver("loaded", machine), kinds, rates).in_the_way, len(machine.launched), machine.taken), ([], 3, 2))
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0), others=lambda now: 1 if 190 <= now < 600 else 0)
    held("a batch beside another run of ours is void", (measure(driver("beside", machine), kinds, rates).in_the_way, len(machine.launched)), ([], 3))
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0), loop=lambda run: 1.0 if run == "run-1" else 1.1)
    refused("a loop 10% off at every place but the first", lambda: measure(driver("drifted", machine), kinds, rates), "not kept at three of its runs")
    # An odd first batch, slow or quick, voids none after it, and is run again itself; one left out alone is put back
    # once a later one agrees with it; and what was left out counts when the same command is given again.
    for name, loops, again, left in (("odd-slow", [1.07], ["run-1", "run-2", "run-1"], ["run-1/batch-01.left1"]), ("odd-quick", [0.93], ["run-1", "run-2", "run-2", "run-1"], ["run-1/batch-01.left1", "run-2/batch-01.left1"]),
                                     ("put-back", [1.07, 1.0, 0.9, 1.06], ["run-1", "run-2", "run-1", "run-2"], ["run-1/batch-01.left2", "run-2/batch-01.left1"])):
        planted = iter(loops)
        machine = PlantedMachine(lambda run, kind: true.get(kind, 0), loop=lambda run: next(planted, 1.0))
        reading = measure(driver(name, machine), kinds, rates)
        folder = os.path.join(scratch, name)
        held(f"{name}: what ran, and what was left out", ([run for run, _, _ in machine.launched], sorted(os.path.relpath(path, folder) for path in glob.glob(os.path.join(folder, "*", "*.left*")))), (again, left))
        held(f"{name}: the reading", (reading.in_the_way, reading.figures), ([], figures))
        machine = PlantedMachine(lambda run, kind: 0)
        held(f"{name}: the same command again", (measure(driver(name, machine), kinds, rates).figures, machine.launched), (figures, []))
    held("the loop put back", read_run(os.path.join(scratch, "put-back"), "run-1").loops, [5.35])
    held("two groups of one size, the quicker kept", agreed([1.2, 1.0, 1.21, 1.04]), 1.0)
    held("a loop 5% off is in, one past it is out", (agreed([1.0, 1.05]), agreed([1.0, 1.051, 1.052])), (1.0, 1.051))
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0))
    driver("begun", machine).run("run-1", batches_of([], ["bytes"]))
    driver("begun", machine).run("run-1", batches_of([], ["bytes", "row-copy"]))
    held("a run goes on over the batches it was begun with", [k for _, _, k in machine.launched], [["loop", "bytes"]])
    machine = PlantedMachine(lambda run, kind: true.get(kind, 0))
    try:
        measure(driver("window", machine, end=35), kinds, rates)
        held("a window's end", "went on", "stopped")
    except WindowOver:
        held("no batch begins past a window's end", [run for run, _, _ in machine.launched], ["run-1"])
    # The final check end to end: every kind, then the one outside at two more places.
    machine = PlantedMachine(lambda run, kind: 200.0 if (run, kind) == ("check-1", "bytes") else true.get(kind, 0))
    result = final_check(driver("check", machine), kinds, {"BYTE": 21, "BLOCK_MADE": 23063, "copy": 5, "push": 8, "pop": 8}, 31)
    held("the check end to end", (result[0], [(run, len(k)) for run, _, k in machine.launched]), ("HOLDS", [("check-1", 6), ("check-1", 2), ("check-1", 2), ("check-2", 2), ("check-3", 2)]))


def _self_test_tree(tree, held, refused):
    """The trace's edits and the recorder on the tree's own files."""
    texts = traced(tree)
    held("the trace's edits", [path for path, text in texts.items() if text == text_of(tree, path)], [])
    header, kinds, rows = text_of(tree, HEADER), kinds_of(text_of(tree, KINDS)), text_of(tree, ROWS)
    now, power = {**rates_of(header), **tables_of(header)}, step_limit_of(text_of(tree, STEPS_HEADER))
    decided = {place for kind in kinds.values() for place in deciding(kind)}
    held("the rates no kind decides", [name for name in rates_of(header) if name not in decided], [])
    held("the fixed charges decided through one another", cycles(kinds), [])
    held("the fixed charges no kind decides", [p for p, v in now.items() if is_fixed(p) and v and p not in decided], [])
    # The figures the tree holds, recorded again, change no byte; one changed changes its own line.
    held("the tree's own figures recorded", recorded(header, rows, now) == header, True)
    changed = recorded(header, rows, {**now, "BYTE": now["BYTE"] + 1})
    held("one rate recorded", changed == header.replace(f"STEPS_PER_1024_BYTE = {now['BYTE']};", f"STEPS_PER_1024_BYTE = {now['BYTE'] + 1};"), True)
    refused("a rate the header has not", lambda: recorded(header, rows, {**now, "PLANTED": 1}), "PLANTED")
    refused("a fixed charge of no row", lambda: recorded(header, rows, {**now, "planted": 1}), "planted")
    held("the rows' kinds named again", renamed(rows, text_of(tree, KINDS)) == (rows, 0), True)
    # The measure beside a check (AQ671): the tree's own figures and kinds, refused where one is another's.
    beside = tempfile.mkdtemp(prefix="charge_measure_beside_")
    try:
        def left_there(path, text):
            os.makedirs(os.path.dirname(os.path.join(beside, path)), exist_ok=True)
            with open(os.path.join(beside, path), "w") as file:
                file.write(text)
        figures = "".join(f"{'entry' if is_fixed(p) else 'rate'} {p} {v}\n" for p, v in now.items() if v or not is_fixed(p)) + f"steps {power}\n"
        left_there(os.path.join("tree", KINDS), text_of(tree, KINDS))
        left_there("figures.txt", figures)
        for number, cost in ((1, 20.0), (2, 20.4)):
            for name, text in (("binary", "one"), ("place", str((number - 1) * PLACE_BYTES)), ("batch-01.out", planted_output(["loop", "string-copy"], {"string-copy": cost}))):
                left_there(os.path.join(f"run-{number}", name), text)
        held("the costs of the measure beside", costs_beside(beside, tree), {"string-copy": 20.4})
        left_there("figures.txt", figures.replace(f"rate BYTE {now['BYTE']}\n", f"rate BYTE {now['BYTE'] + 1}\n"))
        refused("a measure of other figures", lambda: costs_beside(beside, tree), "the measure beside it: BYTE")
        left_there("figures.txt", figures)
        left_there(os.path.join("tree", KINDS), text_of(tree, KINDS).replace('{"string-copy", "', '{"string-copy", "x', 1))
        refused("a measure of other kinds", lambda: costs_beside(beside, tree), "the measure beside it: string-copy")
    finally:
        shutil.rmtree(beside)
    # A trace written from what every kind states, but for one that pays a row's fixed charge once more.
    opcodes = re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+),", text_of(tree, OPCODES), re.M)
    made_at = {**now, **distinct(rates_of(header))}
    once_more = "row-equal-records"
    lines = []
    for name, kind in kinds.items():
        rows_run = collections.Counter()
        for charge in kind.charges:
            if is_fixed(charge.place):
                table = re.fullmatch(r"(\w+)\[(\d+)\]", charge.place)
                rows_run[(TABLES[table[1]][1][0], table[2]) if table else (charge.place, "-")] += charge.times
        rows_run["move", "-"] += kind.instructions - sum(rows_run.values())
        rows_run["copy", "-"] += 1 if name == once_more else 0
        # Fixed charges past the instructions are a routine's own (a search's pairs), with no row of their own.
        over, instructions = max(0, -rows_run["move", "-"]), kind.instructions + (1 if name == once_more else 0)
        paid = {}
        if over:
            largest = max((key for key in rows_run if key[1] == "-"), key=lambda key: rows_run[key])
            rows_run[largest] -= over
            rows_run["move", "-"] = 0
            paid[largest[0]] = over
        units = [c for c in kind.charges if not is_fixed(c.place) and c.place != "PAIR_STEP"]
        steps = instructions + sum(steps_of(c, made_at) for c in kind.charges) + (now["copy"] if name == once_more else 0)
        for turn in (2, 3):
            lines += [f"COUNT {name} {turn} {opcodes.index(op)} {at} {times * turn}" for (op, at), times in rows_run.items() if times]
            lines += [f"FIXED {name} {turn} {opcodes.index(op)} {times * turn}" for op, times in paid.items()]
            lines += [f"UNITS {name} {turn} {c.place} {c.units} {c.blocks} {c.times * turn}" for c in units]
        lines.append(f"{name}  {steps} steps an iteration")
    counted = read_trace("\n".join(lines), opcodes)
    text, changed, left = restated(text_of(tree, KINDS), counted, now, now)
    held("a trace of the statements restates the one that pays more", (changed, left), ([once_more], []))
    copies = {c.place: c.times for c in kinds_of(text)[once_more].charges}.get("copy")
    held("its new charge", copies, {c.place: c.times for c in kinds[once_more].charges}.get("copy", 0) + 1)
    del counted["bytes" if "bytes" in counted else "string-copy"]
    refused("a kind not traced", lambda: restated(text_of(tree, KINDS), counted, now, now), "not traced")


# ---- the modes -----------------------------------------------------------------------------------------------------

def main(arguments):
    mode, given = (arguments or [""])[0], arguments[1:]
    if mode == "self-test":
        return self_test(given[0] if given else None)
    if mode not in ("build", "run", "read", "trace", "record", "check", "verdict") or not given or (mode == "record" and given[2:] not in ([], ["own"])) or (mode == "record" and len(given) < 2):
        print("usage: charge_measure.py build <directory> [<tree>] | trace <directory> | run <directory> [until:<HH:MM>] | read <directory> | record <directory> <tree> [own] | "
              "check <directory> [beside:<measure>] [until:<HH:MM>] | verdict <directory> [beside:<measure>] | self-test <tree>")
        return 2
    directory = os.path.abspath(given[0])

    def say(line):
        with open(os.path.join(directory, "progress.log"), "a") as file:
            file.write(time.strftime("%Y-%m-%d %H:%M:%S ") + line + "\n")
    try:
        if mode == "build":
            build(directory, os.path.abspath(given[1]) if len(given) > 1 else os.path.dirname(os.path.dirname(HERE)), say)
            return 0
        if mode == "trace":
            trace(directory, say)
            return 0
        tree = os.path.join(directory, "tree")
        header = text_of(tree, HEADER)
        kinds, rates = kinds_of(text_of(tree, KINDS)), list(rates_of(header))
        written = os.path.join(directory, "figures.txt")

        def read(runs):
            opcodes = re.findall(r"^PYCO_SCRIPT_OPCODE\((\w+),", text_of(tree, OPCODES), re.M)
            return settled(text_of(tree, KINDS), rates, runs, read_trace(text_of(directory, "trace.out"), opcodes), {**rates_of(header), **tables_of(header)})
        if mode in ("run", "read") and not os.path.exists(os.path.join(directory, "trace.out")):
            raise Refused("no trace.out: `trace` goes before `run`, since the figures settle with what each kind runs")
        if mode == "record":
            target = os.path.abspath(given[1])
            same_bytes(directory, target)
            own = ({**rates_of(header), **tables_of(header)}, step_limit_of(text_of(tree, STEPS_HEADER)))
            figures, power = own if given[2:] else read_figures(text_of(directory, "figures.txt"))
            texts, said = record(target, figures, power, text_of(directory, "trace.out"))
            if not given[2:]:
                again = read_measure(kinds_of(texts[KINDS]), rates, runs_of(directory, "run")).figures
                if moved := [f"{p} {figures.get(p, 0)}, then {v}" for p, v in again.items() if v != figures.get(p, 0)]:
                    raise Refused(f"the runs solved by the table as recorded give other figures: {'; '.join(moved[:12])}")
            write(target, texts)
            print(said)
            print("owed next: the preflight, the semantic and VM suites (they state figures by hand), then `build` and `check` on the recorded bytes")
            return 0
        beside = next((costs_beside(os.path.abspath(a[len("beside:"):]), tree) for a in given[1:] if a.startswith("beside:")), None) if mode in ("check", "verdict") else None
        if mode == "verdict":
            verdict, again, lines = check(kinds, {**rates_of(header), **tables_of(header)}, step_limit_of(text_of(tree, STEPS_HEADER)), runs_of(directory, "check"), beside)
            print("\n".join([*lines, verdict]))
            return 0 if verdict == "HOLDS" else 1
        if mode == "read":
            reading = read(runs_of(directory, "run"))
        else:
            end = next((a[len("until:"):] for a in given[1:] if a.startswith("until:")), None)
            if end is not None:
                end = time.mktime(time.strptime(time.strftime("%Y-%m-%d ") + end, "%Y-%m-%d %H:%M"))
                end += 86400 if end <= time.time() else 0
            machine = Machine(directory, say)
            gate = installed_gate.path()
            say(f"RUN BEGINS: {mode}, pid {os.getpid()}, load {machine.load():.2f}, pressure {machine.level()}, swap {machine.swap():.0f} MB")
            if end is not None:
                subprocess.run([sys.executable, "-I", gate, "hold", "now"], check=False, stdout=subprocess.DEVNULL)
            try:
                driver = Driver(directory, machine, say, end)
                if mode == "check":
                    verdict, lines = final_check(driver, kinds, {**rates_of(header), **tables_of(header)}, step_limit_of(text_of(tree, STEPS_HEADER)), beside)
                    print("\n".join([*lines, verdict]))
                    say(f"RUN ENDED: the final check: {verdict}")
                    return 0 if verdict == "HOLDS" else 1
                reading = measure(driver, kinds, rates, read)
            except WindowOver:
                say("RUN ENDED: the window is over; the same command goes on from here")
                return 3
            finally:
                machine.give_back()
                if end is not None:
                    subprocess.run([sys.executable, "-I", gate, "unhold"], check=False, stdout=subprocess.DEVNULL)
        print("\n".join(reading.lines))
        if reading.in_the_way:
            print("\n".join(["figures.txt is not written:", *(f"  {why}" for why in reading.in_the_way)]))
        else:
            with open(written, "w") as file:
                file.write(figures_text(reading, rates))
            print(f"figures.txt: {len(rates)} rates, {sum(1 for p in reading.by if is_fixed(p) and reading.figures[p])} fixed charges, 2^{reading.power}")
        if mode == "run":
            say(f"RUN ENDED: the measure: {'; '.join(reading.in_the_way) or 'figures.txt written'}")
        return 1 if reading.in_the_way else 0
    except Refused as why:
        if mode in ("run", "check"):
            say(f"RUN ENDED: refused: {why}")
        print(f"charge_measure: refused: {why}")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
