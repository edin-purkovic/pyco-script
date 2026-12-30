"""tests/answers/known.py: small drawn functions that read and write one memory by many names, against a model of the
specification written here: elements of one array by two indices that may be equal, a copy of an array written beside the
array it was copied from, arrays in elements, fields of a struct in a struct, a map's values, an array lent by the caller,
elements and whole arrays lent to calls, a span, a loop by reference, indices that change between two uses, and the same
arithmetic written again. 09's arrays and maps, 11's values and references, 20's steps. A compiler may keep what it knows
of a place and work it out once; what the program gives, where it traps and where each step stands are the language's.

Each program tells the host the line of every step (loops.py), so the host holds it under every smaller budget too.

Written by the compiler's author from the specification."""
import copy
import random
from program import program_t

DRAWN = 400
SEEDED = True
STEPS_MOST = 160
COUNT = DRAWN
HEAD = """spot :: struct { u int, v int }

part :: struct { x int, y int, inner spot, items []int, cells [3]int }

bump :: function(&mutable at part, by_x int) {
    at.x = (at.x * 3 + by_x) % 1009
    at.inner.v = (at.y + at.x) % 1009
}

turn :: function(&mutable all []part) {
    first := all[0].x
    all[0].x = all[1].x
    all[1].x = first
    all[0].items.push(first)
}

look :: function(all []part, index int) int {
    return (all[index].x * 2 + all[index].items.length()) % 1009
}

spread :: function(&mutable to span[part], more int) {
    to[1].y = (to[1].y + more) % 1009
    to[0].y = (to[1].y + to[0].x) % 1009
}

made :: function(n int) part {
    return part { .x = n * 7 % 11, .y = n * 5 % 13, .inner = spot { .u = n, .v = n + 1 }, .items = [n, n + 2] }
}
"""
ARRAYS = ("a", "b", "lent")
OWN = "c"  # an array that no copy, no call and no reference to the whole of it ever takes, so nothing else holds it
FIELDS = (".x", ".y", ".inner.u", ".inner.v")


class trapped_t(Exception):
    pass


class left_t(Exception):
    pass


class again_t(Exception):
    pass


def made(n):
    return {"x": n * 7 % 11, "y": n * 5 % 13, "u": n, "v": n + 1, "items": [n, n + 2], "cells": [0, 0, 0]}


class run_t:
    """A run of the model: the ints, the struct, the arrays and the map, each a value of its own, and each step's line."""

    def __init__(self):
        self.ints = {}
        self.arrays = {}
        self.map = {}
        self.s = None
        self.one = None
        self.steps = []

    def step(self, line):
        self.steps.append(line)
        if len(self.steps) > STEPS_MOST:
            raise again_t()


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = HEAD.split("\n")
        self.lent = [line + 1 for line, text in enumerate(self.lines) if text.startswith("made ::")][0]
        self.depth = 1
        self.loops = []
        self.trapping = drawn.random() < 0.2
        self.inside = None  # what a loop or a binding by reference holds, which nothing else names meanwhile
        self.held = 0  # which of them, told apart
        # A program comes back to few places, since what is known of one matters where it is read again.
        self.arrays = drawn.sample(ARRAYS, 2)
        self.owned = drawn.random() < 0.6
        self.fields = drawn.sample(FIELDS, 2)
        self.places = []
        self.pairs = []

    def put(self, text):
        self.lines.append("    " * self.depth + text if text else "")
        return len(self.lines)

    # ---- places: each its text, how it is read and how it is written ------------------------------------------------

    def index(self):
        name = self.drawn.choice(["i", "i", "i", "j", "j", "j", "1"] + self.loops)
        return name, (lambda r: int(name)) if name.isdigit() else (lambda r: r.ints[name])

    def element(self):
        """A part, by one of its names: its text and the part itself, which the model writes in place."""
        kind = self.drawn.random()
        if self.inside is not None and kind < 0.7:
            return "one", lambda r: r.one
        if kind < 0.15:
            return "s", lambda r: r.s
        array = self.array(False)
        text, at = self.index()

        def found(r):
            if not 0 <= at(r) < len(r.arrays[array]):
                raise trapped_t("index_out_of_bounds")
            return r.arrays[array][at(r)]
        return f"{array}[{text}]", found

    def array(self, whole=True):
        """One of the program's arrays; where only an element of it, or a change in place, is meant, its own one too."""
        if not whole and self.owned and self.inside != OWN and self.drawn.random() < 0.6:
            return OWN
        free = [name for name in self.arrays if name != self.inside]
        return self.drawn.choice(free if self.drawn.random() < 0.9 else [name for name in ARRAYS if name != self.inside])

    def place(self):
        """A place, for the most part one that was named before and may be named here."""
        known = [place for place, loops, held in self.places[-6:] if set(loops) <= set(self.loops) and (self.inside is not None and held == self.held if place[0].startswith("one") else self.inside is None or not place[0].startswith(self.inside + "["))]
        if known and self.drawn.random() < 0.6:
            return self.drawn.choice(known)
        place = self.new_place()
        self.places.append((place, list(self.loops), self.held))
        return place

    def new_place(self):
        text, part = self.element()
        kind = self.drawn.random()
        if kind < 0.7:
            field = self.drawn.choice(self.fields)
            return text + field, part, lambda r, held: field.rsplit(".", 1)[1]
        index, at = self.index()
        if kind < 0.85:
            return f"{text}.cells[{index}]", part, lambda r, held: ("cells", at(r))

        def item(r, held):
            if not 0 <= at(r) < len(held["items"]):
                raise trapped_t("index_out_of_bounds")
            return ("items", at(r))
        return f"{text}.items[{index}]", part, item

    @staticmethod
    def read(held, key):
        return held[key] if isinstance(key, str) else held[key[0]][key[1]]

    @staticmethod
    def written(held, key, value):
        if isinstance(key, str):
            held[key] = value
        else:
            held[key[0]][key[1]] = value

    # ---- expressions ------------------------------------------------------------------------------------------------

    def name(self):
        name = self.drawn.choice(["t", "w", "i", "j", str(self.drawn.randrange(9))] + self.loops)
        return name, (lambda r: int(name)) if name.isdigit() else (lambda r: r.ints[name])

    def value(self, deep=2):
        kind = self.drawn.random()
        if deep == 0 or kind < 0.25:
            return self.name()
        if kind < 0.65:
            text, part, key = self.place()

            def got(r):
                held = part(r)
                return self.read(held, key(r, held))
            return text, got
        if kind < 0.72:
            array = self.array(False)
            return f"{array}.length()", lambda r: len(r.arrays[array])
        if kind < 0.8:
            # A difference, for the most part of two that were taken from one another the other way round.
            if self.pairs and self.drawn.random() < 0.6:
                (left, one), (right, other), loops = self.drawn.choice(self.pairs)
                if set(loops) <= set(self.loops):
                    return f"({right} - {left} + 1009) % 1009", lambda r: (other(r) - one(r) + 1009) % 1009
            (left, one), (right, other) = self.name(), self.name()
            self.pairs.append(((left, one), (right, other), list(self.loops)))
            return f"({left} - {right} + 1009) % 1009", lambda r: (one(r) - other(r) + 1009) % 1009
        (left, one), (right, other), by = self.value(deep - 1), self.value(deep - 1), self.drawn.randrange(2, 6)
        return f"({left} * {by} + {right}) % 1009", lambda r: (one(r) * by + other(r)) % 1009

    # ---- statements: each the lines, and what it does to a run ------------------------------------------------------

    def assign(self):
        # The value is worked out before the place it is put in is found (04).
        text, part, key = self.place()
        if self.drawn.random() < 0.4:
            more, value = self.value(1)
            self.put(f"{text} = ({text} * 2 + {more}) % 1009")

            def twice(r):
                held = part(r)
                now = self.read(held, key(r, held))
                put = (now * 2 + value(r)) % 1009
                held = part(r)
                self.written(held, key(r, held), put)
            return twice
        more, value = self.value()
        self.put(f"{text} = {more}")

        def once(r):
            held = part(r)
            where = key(r, held)
            self.written(held, where, value(r))
        return once

    def number(self):
        name = self.drawn.choice("tw")
        text, value = self.value(3)
        self.put(f"{name} = {text}")

        def run(r):
            r.ints[name] = value(r)
        return run

    def moved_index(self):
        name = self.drawn.choice("ij")
        by = self.drawn.randrange(1, 3)
        self.put(f"{name} = ({name} + {by}) % 3")

        def run(r):
            r.ints[name] = (r.ints[name] + by) % 3
        return run

    def copied(self):
        kind = self.drawn.random()
        if kind < 0.4 and self.inside is None:
            to, of = self.drawn.sample(self.arrays, 2)
            self.put(f"{to} = {of}")

            def whole(r):
                r.arrays[to] = copy.deepcopy(r.arrays[of])
            return whole
        array = self.array(kind < 0.7)
        text, at = self.index()

        def element(r):
            if not 0 <= at(r) < len(r.arrays[array]):
                raise trapped_t("index_out_of_bounds")
            return at(r)
        if kind < 0.7:
            self.put(f"s = {array}[{text}]")

            def out(r):
                r.s = copy.deepcopy(r.arrays[array][element(r)])
            return out
        self.put(f"{array}[{text}] = s")

        def put(r):
            r.arrays[array][element(r)] = copy.deepcopy(r.s)
        return put

    def changed(self):
        array, kind = self.array(False), self.drawn.random()
        if kind < 0.35:
            self.put(f"{array}.push(s)")

            def pushed(r):
                r.arrays[array].append(copy.deepcopy(r.s))
            return pushed
        if kind < 0.6:
            (left, one), (right, other) = self.index(), self.index()
            self.put(f"{array}.swap({left}, {right})")

            def swapped(r):
                held, x, y = r.arrays[array], one(r), other(r)
                if not (0 <= x < len(held) and 0 <= y < len(held)):
                    raise trapped_t("index_out_of_bounds")
                held[x], held[y] = held[y], held[x]
            return swapped
        text, part = self.element()
        more, value = self.value(1)
        self.put(f"{text}.items.push({more})")

        def grown(r):
            held = part(r)
            held["items"].append(value(r))
        return grown

    def called(self):
        kind = self.drawn.random()
        array = self.array()
        if kind < 0.4:
            text, part = self.element()
            name = self.drawn.choice("tw")
            line = self.put(f"bump(&mutable {text}, {name})")

            def bumped(r):
                more = r.ints[name]
                at = part(r)
                r.step(line)
                at["x"] = (at["x"] * 3 + more) % 1009
                at["v"] = (at["y"] + at["x"]) % 1009
            return bumped
        if kind < 0.6:
            line = self.put(f"turn(&mutable {array})")

            def turned(r):
                r.step(line)
                held = r.arrays[array]
                first = held[0]["x"]
                held[0]["x"], held[1]["x"] = held[1]["x"], first
                held[0]["items"].append(first)
            return turned
        if kind < 0.8:
            text, at = self.index()
            line = self.put(f"t = (t + look({array}, {text})) % 1009")

            def looked(r):
                was, index = r.ints["t"], at(r)
                r.step(line)
                if not 0 <= index < len(r.arrays[array]):
                    raise trapped_t("index_out_of_bounds")
                held = r.arrays[array][index]
                r.ints["t"] = (was + (held["x"] * 2 + len(held["items"])) % 1009) % 1009
            return looked
        line = self.put(f"spread(&mutable {array}, w)")

        def spread(r):
            r.step(line)
            held = r.arrays[array]
            held[1]["y"] = (held[1]["y"] + r.ints["w"]) % 1009
            held[0]["y"] = (held[1]["y"] + held[0]["x"]) % 1009
        return spread

    def branch(self):
        (left, one), (right, other) = self.value(1), self.value(1)
        self.put(f"if {left} < {right} {{")
        first = self.block(self.drawn.randrange(1, 3))
        second = lambda r: None
        if self.drawn.random() < 0.25:
            # What follows is reached by the first way alone.
            self.put("} else {")
            self.put("    return t")

            def second(r):
                raise left_t(r.ints["t"])
        elif self.drawn.random() < 0.5:
            self.put("} else {")
            second = self.block(self.drawn.randrange(1, 3))
        self.put("}")
        return lambda r: (first if one(r) < other(r) else second)(r)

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
        array = self.array(False)
        if self.drawn.random() < 0.5:
            line = self.put(f"for &mutable one in {array} {{")
            self.inside, self.held = array, len(self.lines)
            body = self.block(self.drawn.randrange(1, 4))
            self.inside = None
            self.put("}")

            def each(r):
                for part in r.arrays[array]:
                    r.step(line)
                    r.one = part
                    body(r)
            return each
        text, at = self.index()
        self.put(f"if &mutable one := m[{text}] {{")
        self.inside, self.held = "m", len(self.lines)
        body = self.block(self.drawn.randrange(1, 4))
        self.inside = None
        self.put("}")

        def held(r):
            if at(r) in r.map:
                r.one = r.map[at(r)]
                body(r)
        return held

    def trap(self):
        text = self.drawn.choice(["w = w / zero"] + [f"w = {name}[{at} + 40 * (1 - zero)].x" for name, at in (("a", "i"), ("lent", "j")) if name != self.inside])
        self.put(text)

        def run(r):
            raise trapped_t("division_by_zero" if "/ zero" in text else "index_out_of_bounds")
        return run

    def block(self, count):
        self.depth += 1
        kinds = [self.assign] * 9 + [self.number] * 6 + [self.moved_index] + [self.copied] * 3 + [self.changed] * 2 + [self.called] * 2
        if self.depth < 4:
            kinds += [self.branch] * 2 + [self.loop] + ([self.by_reference] if self.inside is None else [])
        parts = [self.drawn.choice(kinds)() for _ in range(count)]
        if self.trapping and self.depth == 2 and self.drawn.random() < 0.3:
            self.trapping = False
            parts.append(self.trap())
        self.depth -= 1

        def run(r):
            for part in parts:
                part(r)
        return run


def told(name, call):
    """What an array holds, folded into one number in the program and in the model."""
    lines = [f"    for &one in {name} {{", "        h = (h * 31 + one.x * 7 + one.y * 5 + one.inner.u * 3 + one.inner.v + one.cells[0] + one.cells[1] * 2 + one.cells[2] * 4) % 1000003", "        for item in one.items { h = (h * 17 + item) % 1000003 }", "    }"]

    def run(r, first, h):
        for one in call(r):
            r.step(first)
            h = (h * 31 + one["x"] * 7 + one["y"] * 5 + one["u"] * 3 + one["v"] + one["cells"][0] + one["cells"][1] * 2 + one["cells"][2] * 4) % 1000003
            for item in one["items"]:
                r.step(first + 2)
                h = (h * 17 + item) % 1000003
        return h
    return lines, run


def program(drawn, name):
    w = writer_t(drawn)
    w.depth = 0
    w.put("run :: function(&mutable lent []part, i0 int, j0 int, zero int) int {")
    w.depth = 1
    for text in ("a := [made(3), made(4), made(5)]", "b := a", "c := []part{}", "for k in 0 ..< 3 { c.push(made(k + 10)) }", "s := made(6)", "m := [int: part]{}", "m[0] = made(7)", "m[2] = made(8)", "i := i0", "j := j0", "t := 1", "w := 2"):
        w.put(text)
    first = len(w.lines) - 11
    w.depth = 0
    body = w.block(drawn.randrange(8, 20))
    w.depth = 0
    w.put("    h := (t * 3 + w * 5 + i + j * 2) % 1000003")
    folds = []
    for array, call in (("a", lambda r: r.arrays["a"]), ("b", lambda r: r.arrays["b"]), (OWN, lambda r: r.arrays[OWN]), ("[s]", lambda r: [r.s])):
        if array == "[s]":
            w.put("    alone := [s]")
            array = "alone"
        lines, fold = told(array, call)
        folds.append((len(w.lines) + 1, fold))
        w.lines += lines
    w.put("    if &one := m[2] { h = (h * 3 + one.x + one.y * 2 + one.inner.v) % 1000003 }")
    w.put("    return h")
    w.put("}")
    w.put("")
    i = drawn.randrange(3)
    j = i if drawn.random() < 0.5 else drawn.randrange(3)
    entry = w.put("main :: function() int {")
    w.put("    given := [made(1), made(2), made(9)]")
    call = w.put(f"    h := run(&mutable given, {i}, {j}, 0)")
    lines, fold = told("given", lambda r: r.arrays["lent"])
    last = (len(w.lines) + 1, fold)
    w.lines += lines
    w.put("    return h")
    w.put("}")
    r = run_t()
    r.step(entry)
    for _ in range(3):
        r.step(entry + 1)
    r.arrays["lent"] = [made(1), made(2), made(9)]
    r.step(call)
    for line, count in ((first, 3), (first + 3, 6), (first + 4, 1), (first + 6, 1), (first + 7, 1)):
        for _ in range(count):
            r.step(line)
    r.arrays["a"] = [made(3), made(4), made(5)]
    r.arrays["b"] = copy.deepcopy(r.arrays["a"])
    r.arrays[OWN] = [made(10), made(11), made(12)]
    r.s, r.map = made(6), {0: made(7), 2: made(8)}
    r.ints = {"i": i, "j": j, "t": 1, "w": 2, "zero": 0}
    try:
        try:
            body(r)
            h = (r.ints["t"] * 3 + r.ints["w"] * 5 + r.ints["i"] + r.ints["j"] * 2) % 1000003
            for line, one in folds:
                h = one(r, line, h)
            two = r.map[2]
            h = (h * 3 + two["x"] + two["y"] * 2 + two["v"]) % 1000003
        except left_t as way:
            h = way.args[0]
        answer = last[1](r, last[0], h)
    except trapped_t as trap:
        answer = trap.args[0]
    return program_t(name, "\n".join(w.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + "\n", answer)


def programs(seed):
    drawn = random.Random(seed)
    made_so_far = 0
    while made_so_far < DRAWN:
        try:
            one = program(drawn, f"known-{made_so_far}")
        except again_t:
            continue
        made_so_far += 1
        yield one
