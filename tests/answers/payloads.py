"""tests/answers/payloads.py: small drawn functions that take an enum's payload apart, against a model of the specification
written here. 09 and 11: what a `match` or an `is` binds is a copy of the payload as it was then, whatever is written
to its enum after, by its own name, by the place around it, by another reference, or by a function that it is lent to.
The enums stand in locals, in a struct's fields, in elements of an array by two indices that may be equal, in what the
caller lent and behind a reference, and their payloads are scalars of every width, structs, strings, arrays and other
enums. A compiler may read a payload where its enum stands, and make a case there; what the program gives, where it
traps and where each step stands are the language's.

Each program tells the host the line of every step (loops.py), so the host holds it under every smaller budget too.

Written by the compiler's author from the specification."""
import copy
import random
from program import program_t

DRAWN = 400
SEEDED = True
STEPS_MOST = 160
NAME_MOST = 40
COUNT = DRAWN
HEAD = """spot :: struct { u int, v int }

inner :: enum { empty, one(count int), two(at spot, on bool) }

state :: enum {
    idle,
    many(count int),
    flag(on bool),
    small(count int8),
    large(count int64),
    real(size float),
    at(place spot, n int),
    named(name string, n int),
    list(marks []int, n int),
    deep(held inner, n int),
}

holder :: struct { id int, now state, maybe ?int, other state }

inside :: function(&held inner) int {
    return match held {
        .empty => 4
        .one(count) => count * 3
        .two(at, on) => at.u * 5 + at.v * 7 + (if on then 1 else 2)
    }
}

weight :: function(&s state) int {
    return match s {
        .idle => 1
        .many(count) => count * 2
        .flag(on) => (if on then 3 else 5)
        .small(count) => int(count) * 7
        .large(count) => int(count % 1009) * 11
        .real(size) => int(size * 4.0) * 13
        .at(place, n) => place.u * 17 + place.v * 19 + n * 23
        .named(name, n) => name.length() * 29 + int(name.byte(name.length() - 1)) + n * 31
        .list(marks, n) => marks.length() * 37 + marks[0] * 41 + marks[marks.length() - 1] * 43 + n
        .deep(held, n) => inside(held) * 47 + n * 53
    }
}

put :: function(name string, &mutable s state, more int) int {
    n := name.length()
    s = state.named(name + "x", more)
    return n * 3 + name.length()
}

mark :: function(marks []int, &mutable s state) int {
    s = state.many(marks[0])
    return marks.length() * 100 + marks[0]
}

grow :: function(&mutable s state) {
    match s {
        .many(count) => { s = state.many((count + 1) % 1009) }
        .named(name, n) => { s = state.named(name, (n + name.length()) % 1009) }
        .at(place, n) => { s = state.at(spot { .u = place.v, .v = n }, place.u) }
        .deep(held, n) => {
            if held is .one(count) { s = state.deep(inner.two(spot { .u = count, .v = n }, true), count) } else { s = state.deep(inner.one(n), 1) }
        }
        _ => { s = state.flag(true) }
    }
}

swapped :: function(&mutable one state, &mutable all []state, index int) int {
    n := weight(one)
    first := one
    one = all[index]
    all[index] = first
    return n
}
"""
LINES = HEAD.split("\n")
CASES = ("idle", "many", "flag", "small", "large", "real", "at", "named", "list", "deep")
NAMES = {"idle": (), "many": ("count",), "flag": ("on",), "small": ("count",), "large": ("count",), "real": ("size",), "at": ("place", "n"), "named": ("name", "n"), "list": ("marks", "n"), "deep": ("held", "n")}


def line_of(text):
    found = [index + 1 for index, line in enumerate(LINES) if text in line]
    assert len(found) == 1, (text, found)
    return found[0]


DEEP_INSIDE, SWAPPED_WEIGHT = line_of("inside(held) * 47"), line_of("n := weight(one)")


class trapped_t(Exception):
    pass


class again_t(Exception):
    pass


def inside(held):
    kind = held[0]
    return 4 if kind == "empty" else held[1] * 3 if kind == "one" else held[1]["u"] * 5 + held[1]["v"] * 7 + (1 if held[2] else 2)


class run_t:
    def __init__(self):
        self.ints = {}
        self.locals = {}
        self.arrays = {}
        self.holder = None
        self.one = None
        self.steps = []

    def step(self, line):
        self.steps.append(line)
        if len(self.steps) > STEPS_MOST:
            raise again_t()

    def weight(self, s):
        """`weight(s)`, its own step taken by the caller."""
        kind = s[0]
        if kind == "deep":
            self.step(DEEP_INSIDE)
            return inside(s[1]) * 47 + s[2] * 53
        return {"idle": lambda: 1, "many": lambda: s[1] * 2, "flag": lambda: 3 if s[1] else 5, "small": lambda: s[1] * 7, "large": lambda: s[1] % 1009 * 11, "real": lambda: int(s[1] * 4) * 13,
                "at": lambda: s[1]["u"] * 17 + s[1]["v"] * 19 + s[2] * 23, "named": lambda: len(s[1]) * 29 + ord(s[1][-1]) + s[2] * 31,
                "list": lambda: len(s[1]) * 37 + s[1][0] * 41 + s[1][-1] * 43 + s[2]}[kind]()


def grown(s):
    kind = s[0]
    if kind == "many":
        return ["many", (s[1] + 1) % 1009]
    if kind == "named":
        return ["named", s[1], (s[2] + len(s[1])) % 1009]
    if kind == "at":
        return ["at", {"u": s[1]["v"], "v": s[2]}, s[1]["u"]]
    if kind == "deep":
        return ["deep", ["two", {"u": s[1][1], "v": s[2]}, True], s[1][1]] if s[1][0] == "one" else ["deep", ["one", s[2]], 1]
    return ["flag", True]


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = list(LINES)
        self.depth = 1
        self.loops = []
        self.inside = None    # the array a reference is bound in
        self.bound = []       # what the arms around bind: each a name, its kind and what a run has for it
        self.count = 0
        self.near = [self.new_place() for _ in range(3)]

    def put(self, text):
        self.lines.append("    " * self.depth + text)
        return len(self.lines)

    # ---- places -----------------------------------------------------------------------------------------------------

    def index(self):
        name = self.drawn.choice(["i", "i", "j", "j", "0"] + self.loops)
        return name, (lambda r: int(name)) if name.isdigit() else (lambda r: r.ints[name])

    def new_place(self):
        """A state's place: its text, how a run reads it and writes it, and the array that holds it."""
        kind = self.drawn.random()
        if self.inside is not None and kind < 0.5:
            def write(r, s):
                r.one[0][r.one[1]] = s
            return "one", lambda r: r.one[0][r.one[1]], write, self.inside
        if kind < 0.4:
            name = self.drawn.choice(("s", "s", "p", "lent"))

            def store(r, s):
                r.locals[name] = s
            return name, lambda r: r.locals[name], store, None
        if kind < 0.65:
            field = self.drawn.choice(("now", "now", "other"))

            def fill(r, s):
                r.holder[field] = s
            return f"h.{field}", lambda r: r.holder[field], fill, None
        array = self.drawn.choice(("all", "given"))
        text, at = self.index()

        def found(r):
            if not 0 <= at(r) < len(r.arrays[array]):
                raise trapped_t("index_out_of_bounds")
            return r.arrays[array][at(r)]

        def place(r, s):
            found(r)
            r.arrays[array][at(r)] = s
        return f"{array}[{text}]", found, place, array

    def place(self, free=False):
        """A place that may be written: none in an array that a reference is bound in, but by that."""
        for _ in range(12):
            text, read, write, array = self.drawn.choice(self.near) if self.drawn.random() < 0.7 else self.new_place()
            index = text[text.index("[") + 1:-1] if "[" in text else "0"
            if text == "one" and self.inside is None or index not in ["i", "j", "0"] + self.loops:
                continue
            if text != "one" and array is not None and array == self.inside or free and array is not None:
                continue
            return text, read, write
        return "s", lambda r: r.locals["s"], lambda r, s: r.locals.__setitem__("s", s)

    # ---- integers and states ----------------------------------------------------------------------------------------

    def integer(self):
        """An int from 0 to 1008, of what is bound for the most part: its text and what it gives a run."""
        options = []
        for name, kind, held in self.bound:
            options += {"int": [(name, held)], "bool": [(f"(if {name} then 6 else 9)", lambda r, held=held: 6 if held(r) else 9)], "int8": [(f"int({name})", held)],
                        "int64": [(f"int({name} % 1009)", lambda r, held=held: held(r) % 1009)], "float": [(f"int({name} * 4.0)", lambda r, held=held: int(held(r) * 4))],
                        "spot": [(f"{name}.u", lambda r, held=held: held(r)["u"]), (f"{name}.v", lambda r, held=held: held(r)["v"])],
                        "string": [(f"{name}.length()", lambda r, held=held: len(held(r))), (f"int({name}.byte(0))", lambda r, held=held: ord(held(r)[0]))],
                        "list": [(f"{name}.length()", lambda r, held=held: len(held(r))), (f"{name}[{name}.length() - 1]", lambda r, held=held: held(r)[-1])], "inner": []}[kind]
        much = self.drawn.randrange(1, 9)
        if not options or self.drawn.random() < 0.3:
            options = [(str(much), lambda r: much), ("i", lambda r: r.ints["i"]), ("j", lambda r: r.ints["j"]), ("h.id", lambda r: r.holder["id"]), ("total % 97", lambda r: r.ints["total"] % 97),
                       ("(h.maybe ?? 8)", lambda r: 8 if r.holder["maybe"] is None else r.holder["maybe"])]
        text, value = self.drawn.choice(options)
        if self.drawn.random() < 0.35:
            return f"({text} * {much} + {much}) % 1009", lambda r: (value(r) * much + much) % 1009
        return text, value

    def of_kind(self, kind):
        return [(name, held) for name, found, held in self.bound if found == kind]

    def fresh(self):
        """A state made of integers and of what is bound: its text and what it gives a run."""
        case, (a, one), (b, two) = self.drawn.choice(CASES + ("many", "named", "at")), self.integer(), self.integer()
        if case == "idle":
            return "state.idle", lambda r: ["idle"]
        if case == "many":
            return f"state.many({a})", lambda r: ["many", one(r)]
        if case == "flag":
            return f"state.flag({a} > {b})", lambda r: ["flag", one(r) > two(r)]
        if case == "small":
            return f"state.small(int8(({a} + i) % 100))", lambda r: ["small", (one(r) + r.ints["i"]) % 100]
        if case == "large":
            return f"state.large(int64({a}) * 10000000019)", lambda r: ["large", one(r) * 10000000019]
        if case == "real":
            return f"state.real(float({a}) * 0.25)", lambda r: ["real", one(r) * 0.25]
        held = self.of_kind({"at": "spot", "named": "string", "list": "list", "deep": "inner"}[case])
        if held and self.drawn.random() < 0.7:
            name, value = self.drawn.choice(held)
            if case == "named":
                def longer(r):
                    if len(value(r)) >= NAME_MOST:
                        raise again_t()
                    return ["named", value(r) + "y", one(r)]
                return f"state.named({name} + \"y\", {a})", longer
            return f"state.{case}({name}, {a})", lambda r: [case, copy.deepcopy(value(r)), one(r)]
        if case == "at":
            return f"state.at(spot {{ .u = {a}, .v = {b} }}, {a})", lambda r: ["at", {"u": one(r), "v": two(r)}, one(r)]
        if case == "named":
            return f"state.named(\"Ab{{{a}}}\", {b})" if '"' not in a else "state.named(\"Ab\", 1)", lambda r: ["named", f"Ab{one(r)}", two(r)]
        if case == "list":
            return f"state.list([{a}, {b}], {b})", lambda r: ["list", [one(r), two(r)], two(r)]
        if self.drawn.random() < 0.5:
            return f"state.deep(inner.one({a}), {b})", lambda r: ["deep", ["one", one(r)], two(r)]
        return f"state.deep(inner.two(spot {{ .u = {a}, .v = {b} }}, {a} > 3), {b})", lambda r: ["deep", ["two", {"u": one(r), "v": two(r)}, one(r) > 3], two(r)]

    # ---- statements -------------------------------------------------------------------------------------------------

    def added(self):
        (a, one), (b, two) = self.integer(), self.integer()
        self.put(f"total = (total * 31 + {a} * 7 + {b}) % 1000003")

        def run(r):
            r.ints["total"] = (r.ints["total"] * 31 + one(r) * 7 + two(r)) % 1000003
        return run

    def written(self):
        text, _, write = self.place()
        made, value = self.fresh()
        self.put(f"{text} = {made}")
        return lambda r: write(r, value(r))

    def copied(self):
        (text, _, write), (other, read, _) = self.place(), self.place()
        self.put(f"{text} = {other}")
        return lambda r: write(r, copy.deepcopy(read(r)))

    def optional(self):
        a, one = self.integer()
        none = self.drawn.random() < 0.2
        self.put("h.maybe = none" if none else f"h.maybe = {a}")

        def run(r):
            r.holder["maybe"] = None if none else one(r)
        return run

    def weighed(self):
        text, read, _ = self.place()
        line = self.put(f"total = (total * 5 + weight({text})) % 1000003")

        def run(r):
            total, s = r.ints["total"], read(r)
            r.step(line)
            r.ints["total"] = (total * 5 + r.weight(s)) % 1000003
        return run

    def called(self):
        """A function that writes an enum, given what is bound where it takes that."""
        text, read, write = self.place()
        names, lists, kind = self.of_kind("string"), self.of_kind("list"), self.drawn.random()
        if names and kind < 0.6:
            (name, held), (a, one) = self.drawn.choice(names), self.integer()
            line = self.put(f"total += put({name}, &mutable {text}, {a})")

            def run(r):
                read(r)
                given, more = held(r), one(r)
                r.step(line)
                if len(given) >= NAME_MOST:
                    raise again_t()
                write(r, ["named", given + "x", more])
                r.ints["total"] += len(given) * 4
            return run
        if lists and kind < 0.8:
            name, held = self.drawn.choice(lists)
            line = self.put(f"total += mark({name}, &mutable {text})")

            def taken(r):
                read(r)
                given = held(r)
                r.step(line)
                write(r, ["many", given[0]])
                r.ints["total"] += len(given) * 100 + given[0]
            return taken
        line = self.put(f"grow(&mutable {text})")

        def grows(r):
            s = read(r)
            r.step(line)
            write(r, grown(s))
        return grows

    def exchanged(self):
        text, read, write = self.place(free=True)
        array = self.drawn.choice([name for name in ("all", "given") if name != self.inside])
        index, at = self.index()
        if text == "one":
            return self.added()
        line = self.put(f"total += swapped(&mutable {text}, &mutable {array}, {index})")

        def run(r):
            one, where, held = read(r), at(r), r.arrays[array]
            r.step(line)
            r.step(SWAPPED_WEIGHT)
            n = r.weight(one)
            write(r, held[where])
            held[where] = one
            r.ints["total"] += n
        return run

    def arrayed(self):
        array = self.drawn.choice([name for name in ("all", "given") if name != self.inside])
        text, read, _ = self.place()
        if self.drawn.random() < 0.6:
            self.put(f"{array}.push({text})")
            return lambda r: r.arrays[array].append(copy.deepcopy(read(r)))
        self.put(f"{array} = {array}[0 ..< 3]")

        def run(r):
            r.arrays[array] = r.arrays[array][:3]
        return run

    def arm(self, case, count):
        """A case's names, each a new one, and a block that may use them; what a run holds for them is set as it enters."""
        self.count += 1
        kinds = {"many": ("int",), "flag": ("bool",), "small": ("int8",), "large": ("int64",), "real": ("float",), "at": ("spot", "int"), "named": ("string", "int"), "list": ("list", "int"), "deep": ("inner", "int")}.get(case, ())
        names = [f"{name}{self.count}" for name in NAMES[case]]
        shown = [name if self.drawn.random() < 0.9 else "_" for name in names]
        before = list(self.bound)
        self.bound += [(name, kind, lambda r, name=name: r.locals[name]) for name, kind, seen in zip(names, kinds, shown) if seen != "_"]
        return names, "(" + ", ".join(shown) + ")" if names else "", before

    def matched(self):
        text, read, _ = self.place()
        chosen = self.drawn.sample(CASES[1:], self.drawn.randrange(2, 5))
        self.put(f"match {text} {{")
        self.depth += 1
        arms = {}
        for case in chosen:
            names, shown, before = self.arm(case, 0)
            self.put(f".{case}{shown} => {{")
            arms[case] = names, self.block(self.drawn.randrange(1, 4))
            self.put("}")
            self.bound = before
        self.put("_ => {")
        rest = self.block(1)
        self.put("}")
        self.depth -= 1
        self.put("}")

        def run(r):
            s = copy.deepcopy(read(r))
            if s[0] not in arms:
                rest(r)
                return
            names, body = arms[s[0]]
            r.locals.update(zip(names, s[1:]))
            body(r)
        return run

    def asked(self):
        text, read, _ = self.place()
        case = self.drawn.choice(CASES[1:])
        names, shown, before = self.arm(case, 0)
        self.put(f"if {text} is .{case}{shown} {{")
        body = self.block(self.drawn.randrange(1, 4))
        self.bound = before
        other = lambda r: None
        if self.drawn.random() < 0.4:
            self.put("} else {")
            other = self.block(1)
        self.put("}")

        def run(r):
            s = copy.deepcopy(read(r))
            if s[0] != case:
                other(r)
                return
            r.locals.update(zip(names, s[1:]))
            body(r)
        return run

    def loop(self):
        name, rounds = f"k{len(self.lines)}", self.drawn.randrange(1, 4)
        line = self.put(f"for {name} in 0 ..< {rounds} {{")
        self.loops.append(name)
        body = self.block(self.drawn.randrange(1, 4))
        self.loops.pop()
        self.put("}")

        def run(r):
            for at in range(rounds):
                r.step(line)
                r.ints[name] = at
                body(r)
        return run

    def by_reference(self):
        array = self.drawn.choice(("all", "given"))
        line = self.put(f"for &mutable one in {array} {{")
        self.inside = array
        body = self.block(self.drawn.randrange(1, 4))
        self.inside = None
        self.put("}")

        def each(r):
            held = r.arrays[array]
            for at in range(len(held)):
                r.step(line)
                r.one = (held, at)
                body(r)
        return each

    def block(self, count):
        self.depth += 1
        kinds = [self.added] * 4 + [self.written] * 7 + [self.copied] * 2 + [self.optional] + [self.weighed] * 2 + [self.called] * 3 + [self.exchanged] + [self.arrayed]
        if self.depth < 5:
            kinds += [self.matched] * 5 + [self.asked] * 5 + [self.loop] + ([self.by_reference] if self.inside is None and self.depth < 4 else [])
        parts = [self.drawn.choice(kinds)() for _ in range(count)]
        self.depth -= 1

        def run(r):
            for part in parts:
                part(r)
        return run


FIRST = [["named", "Ab7", 7], ["many", 11], ["at", {"u": 2, "v": 3}, 4], ["list", [5, 6, 7], 8]]


def program(drawn, name):
    w = writer_t(drawn)
    w.depth = 0
    w.put("run :: function(&mutable lent state, &mutable given []state, i0 int, j0 int) int {")
    w.depth = 1
    for text in ("i := i0", "j := j0", "total := 1", "s := state.at(spot { .u = 9, .v = i }, j)", "p := state.deep(inner.one(6), 3)", "h := holder { .id = 12, .now = state.named(\"Ab{i}\", 5), .maybe = 14, .other = state.list([j, 2], 1) }",
                 "all := [state.many(21), state.named(\"Abc\", 22), state.deep(inner.two(spot { .u = 23, .v = 24 }, true), 25), state.real(6.5)]"):
        w.put(text)
    w.depth = 0
    body = w.block(drawn.randrange(5, 13))
    w.depth = 1
    ends = [w.put(f"total = (total * 7 + weight({text})) % 1000003") for text in ("s", "p", "lent", "h.now", "h.other")]
    w.put("total = (total * 7 + (h.maybe ?? 8)) % 1000003")
    sums = [(w.put(f"for &one in {array} {{"), w.put("    total = (total * 7 + weight(one)) % 1000003"), w.put("}")) for array in ("all", "given")]
    w.put("return total")
    w.depth = 0
    w.put("}")
    w.put("")
    i = drawn.randrange(3)
    j = i if drawn.random() < 0.5 else drawn.randrange(3)
    entry = w.put("main :: function() int {")
    w.put("    lent := state.large(80000000001)")
    w.put("    given := [state.named(\"Ab7\", 7), state.many(11), state.at(spot { .u = 2, .v = 3 }, 4), state.list([5, 6, 7], 8)]")
    call = w.put(f"    total := run(&mutable lent, &mutable given, {i}, {j})")
    last = w.put("    return (total + weight(lent)) % 1000003")
    w.put("}")
    r = run_t()
    r.step(entry)
    r.arrays["given"] = copy.deepcopy(FIRST)
    r.locals = {"lent": ["large", 80000000001], "s": ["at", {"u": 9, "v": i}, j], "p": ["deep", ["one", 6], 3]}
    r.holder = {"id": 12, "now": ["named", f"Ab{i}", 5], "maybe": 14, "other": ["list", [j, 2], 1]}
    r.arrays["all"] = [["many", 21], ["named", "Abc", 22], ["deep", ["two", {"u": 23, "v": 24}, True], 25], ["real", 6.5]]
    r.ints = {"i": i, "j": j, "total": 1}
    r.step(call)
    try:
        body(r)
        total = r.ints["total"]
        for line, s in zip(ends, (r.locals["s"], r.locals["p"], r.locals["lent"], r.holder["now"], r.holder["other"])):
            r.step(line)
            total = (total * 7 + r.weight(s)) % 1000003
        total = (total * 7 + (8 if r.holder["maybe"] is None else r.holder["maybe"])) % 1000003
        for (head, line, _), array in zip(sums, ("all", "given")):
            for s in r.arrays[array]:
                r.step(head)
                r.step(line)
                total = (total * 7 + r.weight(s)) % 1000003
        r.step(last)
        answer = (total + r.weight(r.locals["lent"])) % 1000003
    except trapped_t as trap:
        answer = trap.args[0]
    return program_t(name, "\n".join(w.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + "\n", answer)


def programs(seed):
    drawn = random.Random(seed)
    made_so_far = 0
    while made_so_far < DRAWN:
        try:
            one = program(drawn, f"payloads-{made_so_far}")
        except again_t:
            continue
        made_so_far += 1
        yield one
