"""tests/answers/forwarded.py: small drawn functions that move whole values about, against a model of the specification
written here: structs, vectors, strings, arrays, fixed arrays and optionals copied out of a place and into another, swapped,
made from the very place they are put in, given to a call and taken from one, in locals, in elements of arrays by two
indices that may be equal, in a map's values, in what the caller lent and through a reference. 11's values are copies: a
value taken out of a place is what the place held then, whatever is written after. A compiler may read it where it
stands or make it where it goes; what the program gives, where it traps and where each step stands are the language's.

Each program tells the host the line of every step (loops.py), so the host holds it under every smaller budget too.

Written by the compiler's author from the specification."""
import copy
import random
import struct
from program import program_t

DRAWN = 400
SEEDED = True
STEPS_MOST = 160
TAG_MOST = 300
COUNT = DRAWN
HEAD = """import strings

spot :: struct { u int, v int }

cell :: struct { at ivec3, vel vec2, tag string, marks []int, inner spot, pair [2]spot, maybe ?spot }

shifted :: function(a ivec3, b ivec3) ivec3 {
    return (a * 2 + b) % 1009
}

turned :: function(one spot) spot {
    return spot { .u = one.v, .v = (one.u + 1) % 1009 }
}

renamed :: function(one cell, more string) cell {
    two := one
    two.tag = more + one.tag
    two.inner = turned(one.inner)
    two.at = two.at.zxy
    return two
}

nudge :: function(&mutable at cell, more ivec3, one spot) {
    at.at = shifted(at.at, more)
    at.inner = one
    at.inner.u = (at.inner.v + more.x) % 1009
}

taken :: function(&mutable all []cell, one cell, index int) {
    first := all[0]
    all[index] = one
    all[0].inner = first.inner
}

cut :: function(text string) string {
    return if text.length() > 9 then text[0 ..< 9] else text
}

made :: function(n int) cell {
    return cell { .at = ivec3(int32(n), int32(n * 2), 7), .vel = vec2(float(n), 0.5), .tag = "Ab{n}", .marks = [n, n + 2], .inner = spot { .u = n, .v = n + 1 } }
}
"""
LINES = HEAD.split("\n")
FIELDS = ("at", "at", "vel", "tag", "tag", "marks", "inner", "inner", "pair", "maybe")


def line_of(text):
    found = [index + 1 for index, line in enumerate(LINES) if text in line]
    assert len(found) == 1, (text, found)
    return found[0]


RENAMED_TURNS, NUDGE_SHIFTS = line_of("two.inner = turned(one.inner)"), line_of("at.at = shifted(at.at, more)")


class trapped_t(Exception):
    pass


class again_t(Exception):
    pass


def f32(x):
    try:
        return struct.unpack("f", struct.pack("f", x))[0]
    except OverflowError:
        raise again_t()


def made(n):
    return {"at": [n, n * 2, 7], "vel": [float(n), 0.5], "tag": f"Ab{n}", "marks": [n, n + 2], "inner": {"u": n, "v": n + 1}, "pair": [{"u": 0, "v": 0}, {"u": 0, "v": 0}], "maybe": None}


def turned(one):
    return {"u": one["v"], "v": (one["u"] + 1) % 1009}


def shifted(a, b):
    return [(x * 2 + y) % 1009 for x, y in zip(a, b)]


class run_t:
    def __init__(self):
        self.ints = {}
        self.arrays = {}
        self.locals = {}
        self.map = {}
        self.one = None
        self.steps = []

    def step(self, line):
        self.steps.append(line)
        if len(self.steps) > STEPS_MOST:
            raise again_t()


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = list(LINES)
        self.depth = 1
        self.loops = []
        self.inside = None
        self.count = 0
        self.arrays = drawn.sample(("a", "b", "lent", "c"), 2)
        self.places = [self.new_cell() for _ in range(4)]

    def put(self, text):
        self.lines.append("    " * self.depth + text)
        return len(self.lines)

    # ---- places -----------------------------------------------------------------------------------------------------

    def index(self):
        name = self.drawn.choice(["i", "i", "j", "j", "0"] + self.loops)
        return name, (lambda r: int(name)) if name.isdigit() else (lambda r: r.ints[name])

    def new_cell(self):
        """A cell, by one of its names: its text, the cell itself, which the model writes in place, and what holds it."""
        kind = self.drawn.random()
        if self.inside is not None and kind < 0.5:
            return "one", lambda r: r.one, None
        if kind < 0.3:
            name = self.drawn.choice("ps")
            return name, lambda r: r.locals[name], None
        array = self.drawn.choice(self.arrays)
        text, at = self.index()

        def found(r):
            if not 0 <= at(r) < len(r.arrays[array]):
                raise trapped_t("index_out_of_bounds")
            return r.arrays[array][at(r)]
        return f"{array}[{text}]", found, array

    def cell(self):
        for _ in range(9):
            place = self.drawn.choice(self.places) if self.drawn.random() < 0.7 else self.new_cell()
            text, _, holder = place
            index = text[text.index("[") + 1:-1] if "[" in text else "0"
            if (holder is None or holder != self.inside) and (text != "one" or self.inside is not None) and (index.isdigit() or index in ["i", "j"] + self.loops):
                return place[0], place[1]
        return "p", lambda r: r.locals["p"]

    def holder(self):
        free = [name for name in self.arrays if name != self.inside]
        return self.drawn.choice(free)

    # ---- values of a field, some of them made from the place that they are put in -----------------------------------

    def value(self, field, near):
        """A value for `field`, for the most part of the cells `near`: its text and what it gives a run."""
        (left, one), (right, other) = self.drawn.choice(near), self.drawn.choice(near)
        kind, much = self.drawn.random(), self.drawn.randrange(1, 5)
        if kind < 0.3:
            return f"{left}.{field}", lambda r: copy.deepcopy(one(r)[field])
        if field == "at":
            if kind < 0.45:
                return f"({left}.at * {much} + {right}.at) % 1009", lambda r: [(x * much + y) % 1009 for x, y in zip(one(r)["at"], other(r)["at"])]
            if kind < 0.6:
                return f"{left}.at.yzx", lambda r: [one(r)["at"][k] for k in (1, 2, 0)]
            if kind < 0.75:
                return f"max({left}.at, {right}.at)", lambda r: [max(x, y) for x, y in zip(one(r)["at"], other(r)["at"])]
            line = len(self.lines) + 1

            def shift(r):
                a, b = list(one(r)["at"]), list(other(r)["at"])
                r.step(line)
                return shifted(a, b)
            return f"shifted({left}.at, {right}.at)", shift
        if field == "vel":
            if kind < 0.55:
                return f"{left}.vel - {right}.vel", lambda r: [f32(x - y) for x, y in zip(one(r)["vel"], other(r)["vel"])]
            if kind < 0.8:
                return f"{left}.vel + {right}.vel * 0.5", lambda r: [f32(x + f32(y * 0.5)) for x, y in zip(one(r)["vel"], other(r)["vel"])]
            return f"{left}.vel.yx", lambda r: one(r)["vel"][::-1]
        if field == "tag":
            if kind < 0.5:
                return f"{left}.tag + {right}.tag", lambda r: one(r)["tag"] + other(r)["tag"]
            if kind < 0.6:
                return f"{left}.tag[1 ..< {much}]", lambda r: self.sliced(one(r)["tag"], 1, much)
            if kind < 0.7:
                name, how = self.drawn.choice((("to_upper", str.upper), ("to_lower", str.lower)))
                return f"strings.{name}({left}.tag)", lambda r: how(one(r)["tag"])
            if kind < 0.8:
                return f"strings.pad_left({left}.tag, {much + 3}, '.')", lambda r: one(r)["tag"].rjust(much + 3, ".")
            line = len(self.lines) + 1

            def cut(r):
                text = one(r)["tag"] + other(r)["tag"]
                r.step(line)
                return text[:9]
            return f"cut({left}.tag + {right}.tag)", cut
        if field == "marks":
            if kind < 0.6:
                return f"{left}.marks[0 ..< {much}]", lambda r: self.sliced(one(r)["marks"], 0, much)
            if kind < 0.8:
                return f"[{left}.inner.u, {right}.inner.v, {much}]", lambda r: [one(r)["inner"]["u"], other(r)["inner"]["v"], much]
            return f"{left}.marks.reversed()", lambda r: one(r)["marks"][::-1]
        if field == "inner":
            if kind < 0.55:
                return f"spot {{ .u = {left}.inner.v, .v = {right}.inner.u }}", lambda r: {"u": one(r)["inner"]["v"], "v": other(r)["inner"]["u"]}
            if kind < 0.7:
                return f"{left}.pair[{much % 2}]", lambda r: dict(one(r)["pair"][much % 2])
            if kind < 0.8:
                return f"{left}.maybe ?? {right}.inner", lambda r: dict(one(r)["maybe"] or other(r)["inner"])
            line = len(self.lines) + 1

            def turn(r):
                held = dict(one(r)["inner"])
                r.step(line)
                return turned(held)
            return f"turned({left}.inner)", turn
        if field == "pair":
            if kind < 0.7:
                return f"[{left}.inner, {right}.pair[0]]", lambda r: [dict(one(r)["inner"]), dict(other(r)["pair"][0])]
            return f"[{left}.pair[1], {left}.pair[0]]", lambda r: [dict(one(r)["pair"][1]), dict(one(r)["pair"][0])]
        if kind < 0.8:
            return f"{left}.inner", lambda r: dict(one(r)["inner"])
        return "none", lambda r: None

    @staticmethod
    def sliced(held, first, end):
        if end > len(held) or first > end:
            raise trapped_t("index_out_of_bounds")
        return held[first:end]

    @staticmethod
    def held(cell):
        if len(cell["tag"]) > TAG_MOST:
            raise again_t()

    # ---- statements -------------------------------------------------------------------------------------------------

    def near(self):
        return [self.cell(), self.cell()]

    def assign(self):
        field, near = self.drawn.choice(FIELDS), self.near()
        text, cell = near[0]
        more, value = self.value(field, near)
        self.put(f"{text}.{field} = {more}")

        def run(r):
            given = value(r)
            cell(r)[field] = given
            self.held(cell(r))
        return run

    def grown(self):
        near = self.near()
        (text, cell), (other, source) = near
        kind, much = self.drawn.random(), self.drawn.randrange(1, 4)
        if kind < 0.3:
            self.put(f"{text}.at += {other}.at")
            self.put(f"{text}.at %= 1009")

            def run(r):
                more = list(source(r)["at"])
                cell(r)["at"] = [(x + y) % 1009 for x, y in zip(cell(r)["at"], more)]
        elif kind < 0.5:
            self.put(f"{text}.vel += {other}.vel * 0.25")

            def run(r):
                more = [f32(y * 0.25) for y in source(r)["vel"]]
                cell(r)["vel"] = [f32(x + y) for x, y in zip(cell(r)["vel"], more)]
        elif kind < 0.65:
            self.put(f"{text}.tag += {other}.tag")

            def run(r):
                more = source(r)["tag"]
                cell(r)["tag"] += more
                self.held(cell(r))
        elif kind < 0.8:
            self.put(f"{text}.marks.push({other}.inner.u + {much})")

            def run(r):
                cell(r)["marks"].append(source(r)["inner"]["u"] + much)
        else:
            self.put(f"{text}.inner.v = ({other}.inner.u * {much} + {text}.inner.v) % 1009")

            def run(r):
                cell(r)["inner"]["v"] = (source(r)["inner"]["u"] * much + cell(r)["inner"]["v"]) % 1009
        return run

    def swapped(self):
        (left, one), (right, other) = self.near()
        field = self.drawn.choice(FIELDS + ("", "", ""))
        dot = f".{field}" if field else ""
        self.count += 1
        if self.drawn.random() < 0.6:
            name = f"first{self.count}"
            self.put(f"{name} := {left}{dot}")
            self.put(f"{left}{dot} = {right}{dot}")
            self.put(f"{right}{dot} = {name}")
        else:
            self.put(f"{left}{dot}, {right}{dot} = {right}{dot}, {left}{dot}")

        def run(r):
            first, second = one(r), other(r)
            if field:
                was, now = copy.deepcopy(first[field]), copy.deepcopy(second[field])
                first[field] = now
                second[field] = was
            else:
                was, now = copy.deepcopy(first), copy.deepcopy(second)
                first.update(now)
                second.update(was)
        return run

    def kept(self):
        """A value taken out, the place changed, and the value put somewhere: it is what the place held before."""
        (left, one), (right, other) = self.near()
        field = self.drawn.choice(FIELDS)
        self.count += 1
        name = f"kept{self.count}"
        self.put(f"{name} := {left}.{field}")
        between = self.drawn.choice([self.assign, self.grown, self.called])()
        self.put(f"{right}.{field} = {name}")

        def run(r):
            was = copy.deepcopy(one(r)[field])
            between(r)
            other(r)[field] = was
        return run

    def whole(self):
        near = self.near()
        (text, cell), (other, source) = near
        kind = self.drawn.random()
        if kind < 0.35:
            self.put(f"{text} = {other}")

            def run(r):
                given = copy.deepcopy(source(r))
                cell(r).update(given)
        elif kind < 0.65:
            parts = [(field,) + self.value(field, near) for field in ("at", "vel", "tag", "marks", "inner")]
            line = self.put(f"{text} = cell {{ " + ", ".join(f".{field} = {more}" for field, more, _ in parts) + " }")
            assert line == len(self.lines)

            def run(r):
                given = made(0)
                for field, _, value in parts:
                    given[field] = value(r)
                cell(r).update(given)
                self.held(cell(r))
        else:
            word = self.drawn.choice(("x", "yy"))
            line = self.put(f'{text} = renamed({other}, "{word}")')

            def run(r):
                given = copy.deepcopy(source(r))
                r.step(line)
                given["tag"] = word + given["tag"]
                r.step(RENAMED_TURNS)
                given["inner"] = turned(given["inner"])
                given["at"] = [given["at"][k] for k in (2, 0, 1)]
                cell(r).update(given)
                self.held(cell(r))
        return run

    def built(self):
        """A cell put together of parts made before it, each a variable of its own, some changed before they go in."""
        near = self.near()
        (text, cell), (other, source) = near
        self.count += 1
        parts = []
        for field in self.drawn.sample(("at", "tag", "marks", "inner"), self.drawn.randrange(1, 4)):
            more, value = self.value(field, near)
            name, kind = f"{field}{self.count}", self.drawn.random()
            self.put(f"{name} := {more}")
            if field == "marks" and kind < 0.7:
                self.put(f"{name}.push({other}.inner.u)")
            elif field == "inner" and kind < 0.5:
                self.put(f"{name}.v = {other}.inner.u")
            elif field == "tag" and kind < 0.5:
                self.put(f"{name} += {other}.tag")
            parts.append((field, value, kind))
        self.put(f"{text} = cell {{ " + ", ".join(f".{field} = {field}{self.count}" for field, _, _ in parts) + " }")

        def run(r):
            given = {"at": [0, 0, 0], "vel": [0.0, 0.0], "tag": "", "marks": [], "inner": {"u": 0, "v": 0}, "pair": [{"u": 0, "v": 0}, {"u": 0, "v": 0}], "maybe": None}
            for field, value, kind in parts:
                given[field] = value(r)
                if field == "marks" and kind < 0.7:
                    given[field].append(source(r)["inner"]["u"])
                elif field == "inner" and kind < 0.5:
                    given[field]["v"] = source(r)["inner"]["u"]
                elif field == "tag" and kind < 0.5:
                    given[field] += source(r)["tag"]
            cell(r).update(given)
            self.held(cell(r))
        return run

    def called(self):
        near = self.near()
        (text, cell), (other, source) = near
        if self.drawn.random() < 0.6:
            line = self.put(f"nudge(&mutable {text}, {other}.at, {other}.inner)")

            def nudged(r):
                more, one = list(source(r)["at"]), dict(source(r)["inner"])
                at = cell(r)
                r.step(line)
                r.step(NUDGE_SHIFTS)
                at["at"] = shifted(at["at"], more)
                at["inner"] = one
                at["inner"]["u"] = (at["inner"]["v"] + more[0]) % 1009
            return nudged
        array = self.holder()
        index, at = self.index()
        line = self.put(f"taken(&mutable {array}, {other}, {index})")

        def took(r):
            one, where, held = copy.deepcopy(source(r)), at(r), r.arrays[array]
            r.step(line)
            first = copy.deepcopy(held[0])
            if not 0 <= where < len(held):
                raise trapped_t("index_out_of_bounds")
            held[where] = one
            held[0]["inner"] = first["inner"]
        return took

    def arrayed(self):
        array, kind = self.holder(), self.drawn.random()
        (text, cell), _ = self.near()
        if kind < 0.35:
            self.put(f"{array}.push({text})")
            return lambda r: r.arrays[array].append(copy.deepcopy(cell(r)))
        if kind < 0.55 and self.inside is None and len(self.arrays) > 1:
            other = [name for name in self.arrays if name != array][0]
            self.put(f"{array} = {other}")

            def run(r):
                r.arrays[array] = copy.deepcopy(r.arrays[other])
            return run
        if kind < 0.8:
            (left, one), (right, other) = self.index(), self.index()
            self.put(f"{array}.swap({left}, {right})")

            def swap(r):
                held, x, y = r.arrays[array], one(r), other(r)
                held[x], held[y] = held[y], held[x]
            return swap
        self.put(f"{array} = {array}[0 ..< 3]")

        def short(r):
            r.arrays[array] = self.sliced(r.arrays[array], 0, 3)
        return short

    def moved_index(self):
        name = self.drawn.choice("ij")
        self.put(f"{name} = ({name} + 1) % 3")

        def run(r):
            r.ints[name] = (r.ints[name] + 1) % 3
        return run

    def branch(self):
        (left, one), (right, other) = self.near()
        self.put(f"if {left}.inner.u < {right}.inner.v {{")
        first = self.block(self.drawn.randrange(1, 3))
        second = lambda r: None
        if self.drawn.random() < 0.5:
            self.put("} else {")
            second = self.block(self.drawn.randrange(1, 3))
        self.put("}")
        return lambda r: (first if one(r)["inner"]["u"] < other(r)["inner"]["v"] else second)(r)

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
        if self.drawn.random() < 0.6:
            array = self.holder()
            line = self.put(f"for &mutable one in {array} {{")
            self.inside = array
            body = self.block(self.drawn.randrange(1, 4))
            self.inside = None
            self.put("}")

            def each(r):
                for cell in r.arrays[array]:
                    r.step(line)
                    r.one = cell
                    body(r)
            return each
        text, at = self.index()
        self.put(f"if &mutable one := m[{text}] {{")
        self.inside = "m"
        body = self.block(self.drawn.randrange(1, 4))
        self.inside = None
        self.put("}")

        def held(r):
            if at(r) in r.map:
                r.one = r.map[at(r)]
                body(r)
        return held

    def block(self, count):
        self.depth += 1
        kinds = [self.assign] * 9 + [self.grown] * 5 + [self.swapped] * 4 + [self.kept] * 5 + [self.whole] * 5 + [self.built] * 4 + [self.called] * 3 + [self.arrayed] * 2 + [self.moved_index]
        if self.depth < 4:
            kinds += [self.branch] * 2 + [self.loop] * 2 + ([self.by_reference] * 2 if self.inside is None else [])
        parts = [self.drawn.choice(kinds)() for _ in range(count)]
        self.depth -= 1

        def run(r):
            for part in parts:
                part(r)
        return run


def told(name, call):
    """What an array holds, folded into one number in the program and in the model."""
    lines = [f"    for &one in {name} {{", "        h = (h * 31 + int(one.at.x) + int(one.at.y) * 3 + int(one.at.z) * 5 + one.inner.u * 7 + one.inner.v * 11 + one.pair[0].u + one.pair[1].v * 2 + one.tag.length() * 13) % 1000003",
             "        h = (h * 3 + int(clamp(one.vel.x, -900.0, 900.0) * 8.0) + int(clamp(one.vel.y, -900.0, 900.0) * 8.0) * 5 + 90000) % 1000003",
             "        if one.tag.length() > 0 { h = (h * 5 + int(one.tag.byte(0)) + int(one.tag.byte(one.tag.length() - 1)) * 3 + int(one.tag.byte(one.tag.length() / 2))) % 1000003 }",
             "        if spot_in := one.maybe { h = (h * 7 + spot_in.u + spot_in.v * 3) % 1000003 }",
             "        for mark in one.marks { h = (h * 17 + mark) % 1000003 }", "    }"]

    def eighths(x):
        return int(f32(max(-900.0, min(900.0, x)) * 8.0))

    def run(r, first, h):
        for one in call(r):
            r.step(first)
            h = (h * 31 + one["at"][0] + one["at"][1] * 3 + one["at"][2] * 5 + one["inner"]["u"] * 7 + one["inner"]["v"] * 11 + one["pair"][0]["u"] + one["pair"][1]["v"] * 2 + len(one["tag"]) * 13) % 1000003
            h = (h * 3 + eighths(one["vel"][0]) + eighths(one["vel"][1]) * 5 + 90000) % 1000003
            tag = one["tag"].encode()
            if tag:
                h = (h * 5 + tag[0] + tag[-1] * 3 + tag[len(tag) // 2]) % 1000003
            if one["maybe"] is not None:
                h = (h * 7 + one["maybe"]["u"] + one["maybe"]["v"] * 3) % 1000003
            for mark in one["marks"]:
                r.step(first + 5)
                h = (h * 17 + mark) % 1000003
        return h
    return lines, run


def program(drawn, name):
    w = writer_t(drawn)
    w.depth = 0
    w.put("run :: function(&mutable lent []cell, i0 int, j0 int) int {")
    w.depth = 1
    first = len(w.lines) + 1
    for text in ("a := [made(3), made(4), made(5)]", "b := a", "c := []cell{}", "for k in 0 ..< 3 { c.push(made(k + 10)) }", "p := made(6)", "s := made(9)", "m := [int: cell]{}", "m[0] = made(7)", "m[2] = made(8)", "i := i0", "j := j0"):
        w.put(text)
    w.depth = 0
    body = w.block(drawn.randrange(6, 16))
    w.depth = 0
    w.put("    h := i + j * 2")
    folds = []
    for array, call in (("a", lambda r: r.arrays["a"]), ("b", lambda r: r.arrays["b"]), ("c", lambda r: r.arrays["c"]), ("alone", lambda r: [r.locals["p"], r.locals["s"]])):
        if array == "alone":
            w.put("    alone := [p, s]")
        lines, fold = told(array, call)
        folds.append((len(w.lines) + 1, fold))
        w.lines += lines
    w.put("    if &one := m[2] { h = (h * 3 + one.inner.u + int(one.at.y) * 2 + one.marks.length()) % 1000003 }")
    w.put("    return h")
    w.put("}")
    w.put("")
    i = drawn.randrange(3)
    j = i if drawn.random() < 0.5 else drawn.randrange(3)
    entry = w.put("main :: function() int {")
    w.put("    given := [made(1), made(2), made(12)]")
    call = w.put(f"    h := run(&mutable given, {i}, {j})")
    lines, fold = told("given", lambda r: r.arrays["lent"])
    last = (len(w.lines) + 1, fold)
    w.lines += lines
    w.put("    return h")
    w.put("}")
    r = run_t()
    r.step(entry)
    for _ in range(3):
        r.step(entry + 1)
    r.arrays["lent"] = [made(1), made(2), made(12)]
    r.step(call)
    for line, count in ((first, 3), (first + 3, 6), (first + 4, 1), (first + 5, 1), (first + 7, 1), (first + 8, 1)):
        for _ in range(count):
            r.step(line)
    r.arrays["a"] = [made(3), made(4), made(5)]
    r.arrays["b"] = copy.deepcopy(r.arrays["a"])
    r.arrays["c"] = [made(10), made(11), made(12)]
    r.locals, r.map = {"p": made(6), "s": made(9)}, {0: made(7), 2: made(8)}
    r.ints = {"i": i, "j": j}
    try:
        body(r)
        h = r.ints["i"] + r.ints["j"] * 2
        for line, one in folds:
            h = one(r, line, h)
        two = r.map[2]
        h = (h * 3 + two["inner"]["u"] + two["at"][1] * 2 + len(two["marks"])) % 1000003
        answer = last[1](r, last[0], h)
    except trapped_t as trap:
        answer = trap.args[0]
    return program_t(name, "\n".join(w.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + "\n", answer)


def programs(seed):
    drawn = random.Random(seed)
    made_so_far = 0
    while made_so_far < DRAWN:
        try:
            one = program(drawn, f"forwarded-{made_so_far}")
        except again_t:
            continue
        made_so_far += 1
        yield one
