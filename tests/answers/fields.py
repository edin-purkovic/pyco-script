"""tests/answers/fields.py: small drawn functions that keep what they count in structs, against a model of the
specification written here. 04 and 11: a struct's field is what was last written to it, whichever way a `break`, a
`continue`, a `return` or a deferred block's end took from there; a struct that is made is its fields' values, zeros and
constants; a deferred block sees them as they are when it runs, and a returned value is worked out before it. Their
fields are integers of four widths, a float with its zero's sign and its NaN, a bool and an enum, in locals, in a struct
within a struct, and in what the caller lent; some of the structs are copied, compared and lent as well. A compiler may
keep a struct's fields wherever it likes; what the program gives, where it traps and where each step stands are the
language's.

Each program tells the host the line of every step (loops.py), so the host holds it under every smaller budget too.

Written by the compiler's author from the specification."""
import copy
import math
import random
import re
from program import program_t

DRAWN = 400
SEEDED = True
STEPS_MOST = 160
COUNT = DRAWN
HEAD = """level :: enum { low, mid, high }

tally :: struct { count int, sum int64, small int8, on bool }

half :: struct { x float, n uint16, l level }

nest :: struct { a tally, b half, id int }

START :: tally { .count = 3, .small = -7, .on = true }

FULL :: nest { .a = tally { .count = 5, .sum = 70000000003 }, .b = half { .x = -0.0, .n = 65535, .l = level.high }, .id = 2 }

weigh :: function(&t tally) int {
    return t.count * 3 + int(t.sum % 1009) * 5 + int(t.small) + (if t.on then 200 else 300)
}

raise :: function(&mutable t tally, more int) {
    t.count = (t.count + more) % 1009
    t.on = !t.on
}
"""
ZERO = {
    "tally": {"count": 0, "sum": 0, "small": 0, "on": False},
    "half": {"x": 0.0, "n": 0, "l": 0},
}
ZERO["nest"] = {"a": ZERO["tally"], "b": ZERO["half"], "id": 0}
START = {"count": 3, "sum": 0, "small": -7, "on": True}
FULL = {"a": {"count": 5, "sum": 70000000003, "small": 0, "on": False}, "b": {"x": -0.0, "n": 65535, "l": 2}, "id": 2}
LEVELS = ("low", "mid", "high")


class trap_t(Exception):
    pass


class again_t(Exception):
    pass


class leave_t(Exception):
    """A way out of a block: `break` or `continue` with the loop it is for, or `return` with its value."""


class run_t:
    def __init__(self):
        self.ints = {}
        self.structs = {}
        self.maybe = None
        self.steps = []
        self.trap = 0

    def step(self, line):
        self.steps.append(line)
        if len(self.steps) > STEPS_MOST:
            raise again_t()


def narrow(value):
    return (value + 128) % 256 - 128


def weighed(t):
    return t["count"] * 3 + t["sum"] % 1009 * 5 + t["small"] + (200 if t["on"] else 300)


def same(a, b):
    return all(a[name] == b[name] for name in a)


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = HEAD.split("\n")
        self.depth = 1
        self.loops = []       # the loops around, innermost last: each its label and its counter
        self.bound = []       # the names that `if x := m` binds
        self.deferred = 0     # how deep in deferred blocks, and the loops that were around the outermost
        self.outside = 0
        # Which structs are used by their fields alone: most of them, so that they need no memory.
        self.plain = {name: drawn.random() < 0.75 for name in ("t", "u", "n")}
        self.plain["lent"] = False
        self.trapping = drawn.random() < 0.35

    def put(self, text):
        self.lines.append("    " * self.depth + text)
        return len(self.lines)

    # ---- places -----------------------------------------------------------------------------------------------------

    def of(self, *names):
        """A place by its path: its text, and the dictionary that holds its last name in a run."""
        def holder(r):
            held = r.structs[names[0]]
            for name in names[1:-1]:
                held = held[name]
            return held
        return ".".join(names), holder, names[-1]

    def tally(self):
        return self.drawn.choice((("t",), ("t",), ("u",), ("u",), ("n", "a"), ("lent",)))

    def half(self):
        return self.drawn.choice((("h",), ("h",), ("n", "b")))

    def field(self, name):
        path = self.half() if name in ("x", "n", "l") else ("n",) if name == "id" else self.tally()
        return self.of(*path, name)

    # ---- expressions ------------------------------------------------------------------------------------------------

    def integer(self):
        """An int from 0 to 1008, of a field for the most part: its text and what it gives a run."""
        kind = self.drawn.choice(("count", "count", "count", "sum", "small", "on", "x", "n", "l", "id", "maybe", "name", "name", "number"))
        much = self.drawn.randrange(1, 9)
        if kind == "number":
            return str(much), lambda r: much
        if kind == "maybe":
            return "(m ?? 8)", lambda r: 8 if r.maybe is None else r.maybe
        if kind == "name":
            name = self.drawn.choice(["i", "j"] + [counter for _, counter in self.loops] + self.bound)
            return name, lambda r: r.ints[name]
        text, holder, last = self.field(kind)
        found = lambda r: holder(r)[last]
        if kind == "count":
            if self.drawn.random() < 0.3:
                return f"({text} * {much} + {much}) % 1009", lambda r: (found(r) * much + much) % 1009
            return text, found
        if kind == "sum":
            return f"int({text} % 1009)", lambda r: found(r) % 1009
        if kind == "small":
            return f"(int({text}) + 128)", lambda r: found(r) + 128
        if kind == "on":
            return f"(if {text} then 6 else 9)", lambda r: 6 if found(r) else 9
        if kind == "n":
            return f"int({text}) % 1009", lambda r: found(r) % 1009
        if kind == "l":
            level = self.drawn.randrange(3)
            return f"(if {text} == level.{LEVELS[level]} then 7 else 2)", lambda r: 7 if found(r) == level else 2
        if kind == "x":
            which = self.drawn.randrange(3)
            if which == 0:
                return f"(if {text} == {text} then 2 else 5)", lambda r: 5 if math.isnan(found(r)) else 2
            if which == 1:
                return f"(if 1.0 / {text} < 0.0 then 4 else 3)", lambda r: 4 if not math.isnan(found(r)) and math.copysign(1, found(r)) < 0 else 3
            return f"(if {text} > 2.0 then 11 else 12)", lambda r: 11 if found(r) > 2 else 12
        return text, found

    def condition(self):
        kind = self.drawn.randrange(5)
        if kind == 0:
            text, holder, last = self.field("on")
            return text, lambda r: holder(r)[last]
        (a, one), (b, two) = self.integer(), self.integer()
        if kind == 1:
            much = self.drawn.randrange(2, 4)
            return f"({a}) % {much} == 1", lambda r: one(r) % much == 1
        if kind == 2:
            return "m == none", lambda r: r.maybe is None
        return f"{a} > {b}", lambda r: one(r) > two(r)

    # ---- statements -------------------------------------------------------------------------------------------------

    def added(self):
        (a, one), (b, two) = self.integer(), self.integer()
        self.put(f"total = (total * 31 + {a} * 7 + {b}) % 1000003")

        def run(r):
            r.ints["total"] = (r.ints["total"] * 31 + one(r) * 7 + two(r)) % 1000003
        return run

    def written(self):
        kind = self.drawn.choice(("count", "count", "count", "count", "sum", "sum", "small", "small", "on", "x", "x", "n", "l", "id"))
        text, holder, last = self.field(kind)
        (a, one), way = self.integer(), self.drawn.random()
        if kind in ("count", "id"):
            made, value = (f"({text} + {a}) % 1009", lambda r, was: (was + one(r)) % 1009) if way < 0.6 else (a, lambda r, was: one(r))
        elif kind == "sum":
            made, value = (f"{text} + int64({a})", lambda r, was: was + one(r)) if way < 0.6 else (f"int64({a}) * 10000000019", lambda r, was: one(r) * 10000000019)
        elif kind == "small":
            made, value = (f"wrapping_add({text}, int8(({a}) % 100))", lambda r, was: narrow(was + one(r) % 100)) if way < 0.7 else (f"int8(({a}) % 100)", lambda r, was: one(r) % 100)
        elif kind == "on":
            made, value = (f"!{text}", lambda r, was: not was) if way < 0.5 else (f"{a} > 7", lambda r, was: one(r) > 7)
        elif kind == "x":
            made, value = ((f"-{text}", lambda r, was: -was) if way < 0.35 else (f"{text} / {text}", lambda r, was: was / was if was != 0 else math.nan) if way < 0.5 else
                           (f"{text} + 0.5", lambda r, was: was + 0.5) if way < 0.7 else (f"float({a}) * 0.25", lambda r, was: one(r) * 0.25))
        elif kind == "n":
            made, value = (f"wrapping_sub({text}, uint16({a}))", lambda r, was: (was - one(r)) % 65536) if way < 0.6 else (f"uint16({a})", lambda r, was: one(r))
        else:
            level = self.drawn.randrange(3)
            made, value = f"level.{LEVELS[level]}", lambda r, was: level
        self.put(f"{text} = {made}")

        def run(r):
            holder(r)[last] = value(r, holder(r)[last])
        return run

    def made(self):
        """A struct written whole: zeros, a constant, or some of its fields."""
        kind, way = self.drawn.choice(("tally", "tally", "tally", "half", "nest")), self.drawn.random()
        path = self.tally() if kind == "tally" else self.half() if kind == "half" else ("n",)
        text, holder, last = self.of(*path) if len(path) > 1 else (path[0], lambda r: r.structs, path[0])
        if way < 0.3:
            value, now = f"{kind}{{}}", lambda r: copy.deepcopy(ZERO[kind])
        elif way < 0.6 and kind != "half":
            value, now = ("START", lambda r: dict(START)) if kind == "tally" else ("FULL", lambda r: copy.deepcopy(FULL))
        else:
            (a, one), (b, two) = self.integer(), self.integer()
            if kind == "tally":
                value, now = f"tally {{ .count = {a}, .small = int8(({b}) % 100) }}", lambda r: {"count": one(r), "sum": 0, "small": two(r) % 100, "on": False}
            elif kind == "half":
                value, now = f"half {{ .x = float({a}) - 4.0, .n = uint16({b}) }}", lambda r: {"x": one(r) - 4.0, "n": two(r), "l": 0}
            else:
                value, now = f"nest {{ .a = tally {{ .count = {a} }}, .id = {b} }}", lambda r: {**copy.deepcopy(ZERO["nest"]), "a": {**ZERO["tally"], "count": one(r)}, "id": two(r)}
        self.put(f"{text} = {value}")

        def run(r):
            holder(r)[last] = now(r)
        return run

    def optional(self):
        a, one = self.integer()
        none = self.drawn.random() < 0.25
        self.put("m = none" if none else f"m = {a}")

        def run(r):
            r.maybe = None if none else one(r)
        return run

    def whole(self):
        """What a struct in memory is asked for as a whole: a copy, a comparison, a call that reads or writes it."""
        free = [name for name in ("t", "u", "n", "lent") if not self.plain[name]]
        name = self.drawn.choice(free)
        text = "n.a" if name == "n" else name
        held = lambda r: r.structs["n"]["a"] if name == "n" else r.structs[name]
        kind = self.drawn.randrange(4)
        if kind == 0:
            line = self.put(f"total = (total * 5 + weigh({text})) % 1000003")

            def asked(r):
                r.step(line)
                r.ints["total"] = (r.ints["total"] * 5 + weighed(held(r))) % 1000003
            return asked
        if kind == 1:
            a, one = self.integer()
            line = self.put(f"raise(&mutable {text}, {a})")

            def raised(r):
                more = one(r)
                r.step(line)
                held(r)["count"] = (held(r)["count"] + more) % 1009
                held(r)["on"] = not held(r)["on"]
            return raised
        other = self.drawn.choice(free)
        beside = "n.a" if other == "n" else other
        found = lambda r: r.structs["n"]["a"] if other == "n" else r.structs[other]
        if kind == 2:
            self.put(f"{text} = {beside}")

            def copied(r):
                taken = dict(found(r))
                held(r).update(taken)
            return copied
        self.put(f"total += if {text} == {beside} then 3 else 5")

        def compared(r):
            r.ints["total"] += 3 if same(held(r), found(r)) else 5
        return compared

    def trapped(self):
        """What may trap in the middle of all that."""
        text, holder, last = self.field(self.drawn.choice(("count", "small")))
        (a, one), (b, two) = self.integer(), self.integer()
        while not re.search("[a-z]", a + b):  # by a constant 0 it is refused, never run
            (a, one), (b, two) = self.integer(), self.integer()
        if last == "count":
            line = self.put(f"{text} = abs(100 / ({a} - {b} + 1))")

            def divided(r):
                under = one(r) - two(r) + 1
                r.trap = line
                if under == 0:
                    raise trap_t("division_by_zero")
                holder(r)[last] = abs(int(100 / under))
            return divided
        line = self.put(f"{text} += int8(({a}) % 60)")

        def grown(r):
            value = holder(r)[last] + one(r) % 60
            r.trap = line
            if value > 127:
                raise trap_t("integer_overflow")
            holder(r)[last] = value
        return grown

    def left(self):
        """`if ... { break }` and the other ways out, with a loop's name or without."""
        text, holds = self.condition()
        inside = self.loops[self.outside:]
        ways = ([] if self.deferred else ["return"]) + (["break", "continue", "break", "continue"] if inside else [])
        if not ways:
            return self.added()
        way = self.drawn.choice(ways)
        self.put(f"if {text} {{")
        self.depth += 1
        before = self.written() if self.drawn.random() < 0.4 else lambda r: None
        if way == "return":
            a, one = self.integer()
            self.put(f"return total + {a}")
            leaves = lambda r: ("return", r.ints["total"] + one(r))
        else:
            label = self.drawn.choice(inside)[0] if self.drawn.random() < 0.4 else None
            self.put(way + (f" {label}" if label else ""))
            leaves = lambda r: (way, label)
        self.depth -= 1
        self.put("}")

        def run(r):
            if holds(r):
                before(r)
                raise leave_t(*leaves(r))
        return run

    def chosen(self):
        text, holds = self.condition()
        self.put(f"if {text} {{")
        first = self.block(self.drawn.randrange(1, 4))
        second = lambda r: None
        if self.drawn.random() < 0.5:
            self.put("} else {")
            second = self.block(self.drawn.randrange(1, 3))
        self.put("}")
        return lambda r: first(r) if holds(r) else second(r)

    def bound_one(self):
        name = f"x{len(self.lines)}"
        self.put(f"if {name} := m {{")
        self.bound.append(name)
        body = self.block(self.drawn.randrange(1, 3))
        self.bound.pop()
        self.put("}")

        def run(r):
            if r.maybe is not None:
                r.ints[name] = r.maybe
                body(r)
        return run

    def loop(self):
        name, rounds = f"k{len(self.lines)}", self.drawn.randrange(1, 5)
        label, kind = "of_" + name, self.drawn.randrange(3)
        if kind == 0:
            line = self.put(f"{label}: for {name} in 0 ..< {rounds} {{")
        else:
            self.put(f"{name} := 0")
            line = self.put(f"{label}: while {name} < {rounds} {{" if kind == 1 else f"{label}: while {{")
            self.put(f"    {name} += 1")
            if kind == 2:
                self.put(f"    if {name} > {rounds} {{ break }}")
        self.loops.append((label, name))
        body = self.block(self.drawn.randrange(2, 6))
        self.loops.pop()
        self.put("}")

        def run(r):
            r.ints[name] = 0
            at = 0
            while at < rounds or kind == 2:
                r.step(line)
                at += 1
                r.ints[name] = at - 1 if kind == 0 else at
                if kind == 2 and at > rounds:
                    break
                try:
                    body(r)
                except leave_t as way:
                    if way.args[0] == "return" or way.args[1] not in (None, label):
                        raise
                    if way.args[0] == "break":
                        break
        return run

    def ended(self):
        """The function's end: some of the fields read, so that the others are read nowhere or in the middle alone."""
        ends = []
        for _ in range(self.drawn.randrange(2, 7)):
            a, one = self.integer()
            self.put(f"total = (total * 7 + {a}) % 1000003")
            ends.append(one)
        self.put("return total")

        def run(r):
            for one in ends:
                r.ints["total"] = (r.ints["total"] * 7 + one(r)) % 1000003
            raise leave_t("return", r.ints["total"])
        return run

    def block(self, count, last=None):
        self.depth += 1
        parts, later = [], []
        for _ in range(count):
            if self.drawn.random() < 0.08 and self.depth < 6:
                self.put("defer {")
                loops, self.outside = self.outside, len(self.loops)
                self.deferred += 1
                parts.append((True, self.block(self.drawn.randrange(1, 3))))
                self.deferred -= 1
                self.outside = loops
                self.put("}")
                continue
            kinds = [self.added] * 4 + [self.written] * 10 + [self.made] * 2 + [self.optional]
            if not all(self.plain.values()):
                kinds += [self.whole]
            if self.trapping:
                kinds += [self.trapped] * 2
            if self.depth == 1:
                kinds += [self.loop] * 12 + [self.chosen] * 2
            elif self.depth < 6:
                kinds += [self.left] * (4 if self.loops else 1) + [self.chosen] * 4 + [self.bound_one] + [self.loop] * 2
            parts.append((False, self.drawn.choice(kinds)()))
        if last is not None:
            parts.append((False, last()))
        self.depth -= 1

        def run(r):
            waiting = []
            try:
                for deferred, part in parts:
                    if deferred:
                        waiting.append(part)
                    else:
                        part(r)
            except leave_t:
                for part in reversed(waiting):
                    part(r)
                raise
            for part in reversed(waiting):
                part(r)
        return run


def program(drawn, name):
    w = writer_t(drawn)
    w.depth = 0
    w.put("run :: function(&mutable lent tally, i int, j int) int {")
    w.depth = 1
    for text in ("total := 1", "t := tally{}", "u := START", "h := half { .x = 1.5, .n = 9 }", "n := FULL", "m := ?int{}"):
        w.put(text)
    w.depth = 0
    body = w.block(drawn.randrange(4, 11), w.ended)
    w.put("}")
    w.put("")
    i, j = drawn.randrange(4), drawn.randrange(4)
    entry = w.put("main :: function() int {")
    w.put("    lent := tally { .count = 4, .sum = 5 }")
    call = w.put(f"    total := run(&mutable lent, {i}, {j})")
    last = w.put("    return (total % 1000003 + weigh(lent)) % 1000003")
    w.put("}")
    r = run_t()
    r.step(entry)
    r.ints = {"i": i, "j": j, "total": 1}
    r.structs = {"lent": {"count": 4, "sum": 5, "small": 0, "on": False}, "t": dict(ZERO["tally"]), "u": dict(START), "h": {"x": 1.5, "n": 9, "l": 0}, "n": copy.deepcopy(FULL)}
    r.step(call)
    trap, total = None, 0
    try:
        try:
            body(r)
        except leave_t as way:
            total = way.args[1]
        r.step(last)
        answer = (total % 1000003 + weighed(r.structs["lent"])) % 1000003
    except trap_t as left:
        answer, trap = left.args[0], r.trap
    return program_t(name, "\n".join(w.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + (f"\n# trap: {trap}" if trap is not None else "") + "\n", answer)


def programs(seed):
    drawn = random.Random(seed)
    made_so_far = 0
    while made_so_far < DRAWN:
        try:
            one = program(drawn, f"fields-{made_so_far}")
        except again_t:
            continue
        made_so_far += 1
        yield one
