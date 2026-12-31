"""tests/answers/inlined.py: drawn programs of small functions that call each other, against a model of the specification
written here: scalars, structs lent for reading and for writing, methods, an optional's and a result's value, more than
one return, a branch and a loop in some of them, calls among a call's own arguments, and functions given to others (12),
by name or written there with what they capture. 20: "one step is one iteration
of a loop body, one call of a script function", and depth counts the calls of script functions as written, inlined ones
included. So a compiler may put a function's code in its caller's place, and what a host sees is what the calls would
have been: the steps, the depth, and where a trap or a limit ends the run, with every call that it stands in.

Each program tells the host, of every step, the entry's first: its line, the functions that it stands in, each with the
line that it was called at, and the depth that it asks for, 0 where it is a loop's; and the same of the trap that ends
it. The host runs it again under every smaller budget and at every smaller depth.

Written by the compiler's author from the specification."""
import random
import re
from program import program_t

DRAWN = 400
SEEDED = True
STEPS_MOST = 120
COUNT = DRAWN
HEAD = """spot :: struct { x int, y int }

problem :: enum { odd, big }
"""
KINDS = ("int", "int", "int", "one", "one", "apply", "apply", "bool", "spot", "read", "read", "write", "both", "grow", "maybe", "held")


class trapped_t(Exception):
    pass


class again_t(Exception):
    pass


class run_t:
    def __init__(self):
        self.stack = [["main", 0]]
        self.lines, self.frames, self.levels, self.trapped = [], [], [], None

    def chain(self):
        return "<".join([self.stack[-1][0]] + [f"{name}:{line}" for name, line in reversed(self.stack[:-1])])

    def step(self, line, level=0):
        self.stack[-1][1] = line
        self.lines.append(line)
        self.frames.append(self.chain())
        self.levels.append(level)
        if len(self.lines) > STEPS_MOST:
            raise again_t()

    def trap(self, name, line):
        self.stack[-1][1] = line
        self.trapped = (name, line, self.chain())
        raise trapped_t(name)

    def call(self, function, given, line):
        self.step(line, len(self.stack) + 1)
        self.stack.append([function.name, line])
        came = function.run(self, given)
        self.stack.pop()
        return came


class function_t:
    def __init__(self, name, kind):
        self.name, self.kind, self.body = name, kind, []

    def run(self, r, given):
        held = {"a": 0, "b": 0, "more": 0, "t": 0}
        if self.kind in ("int", "bool", "maybe", "held"):
            held["a"], held["b"] = given
        elif self.kind == "one":
            held["a"] = given[0]
        elif self.kind == "apply":
            held["a"], held["go"] = given
        elif self.kind == "grow":
            held["this"], held["more"] = given
        else:
            held["at"], held["more"] = given
        for statement in self.body:
            came = statement(r, held)
            if came is not None:
                return came[0]
        return None


class written_t:
    """A function written as an argument: `held`, what its caller has, copied as it is made."""

    def __init__(self, place, held, gives):
        self.name, self.gives = place["name"], gives
        self.held = {name: dict(value) if isinstance(value, dict) else value for name, value in held.items()}

    def run(self, r, given):
        self.held["v"] = given[0]
        return self.gives(r, self.held)


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = HEAD.split("\n")
        self.depth = 0
        self.done = []
        self.name = "main"  # the function in the making
        self.given = False  # it is given one, `go`
        self.within = False  # in a function written as an argument
        self.places = []  # each such function's name, once its line stands

    def put(self, text):
        # Such a function is named by its place, which is known once its whole line is.
        while "\x01" in text:
            at = text.index("\x01")
            past = text.index("\x02")
            place = self.places[int(text[at + 1:past])]
            place["name"] = f"{self.name}.function@{self.here()}:{self.depth * 4 + at + 1}"
            text = text[:at] + text[past + 1:]
        self.lines.append("    " * self.depth + text if text else "")

    def here(self):
        return len(self.lines) + 1

    # ---- values -----------------------------------------------------------------------------------------------------

    def value(self, ints, spots, deep):
        """A value of 0 to 1023, of the names of ints and of structs that stand: its text, and what it gives a run."""
        drawn, line = self.drawn, self.here()
        kind = drawn.random()
        if deep == 0 or kind < 0.18:
            if spots and drawn.random() < 0.45:
                name, field = drawn.choice(spots), drawn.choice("xy")
                return f"{name}.{field}", lambda r, h: h[name][field]
            if ints and drawn.random() < 0.8:
                name = drawn.choice(ints)
                return name, lambda r, h: h[name]
            number = drawn.choice((0, 1, 2, 3, 5, 9, 40, 300))
            return str(number), lambda r, h: number
        if self.given and not self.within and drawn.random() < 0.3:
            text, much = self.value(ints, spots, deep - 1)
            return f"go({text})", lambda r, h: r.call(h["go"], [much(r, h)], line)
        calls = [f for f in self.done if f.kind in ("int", "one", "maybe", "held") or (f.kind in ("read", "spot") and spots) or (f.kind == "apply" and not self.within)]
        if calls and kind < 0.68:
            return self.called(drawn.choice(calls), ints, spots, deep - 1)
        left, one = self.value(ints, spots, deep - 1)
        right, other = self.value(ints, spots, deep - 1)
        if kind < 0.76:
            much = drawn.randrange(1, 7)
            return f"(({left} * {much} + {right}) % 1009)", lambda r, h: (one(r, h) * much + other(r, h)) % 1009
        if kind < 0.9:
            sign = drawn.choice("^&|")
            work = {"^": lambda x, y: x ^ y, "&": lambda x, y: x & y, "|": lambda x, y: x | y}[sign]
            return f"({left} {sign} {right})", lambda r, h: work(one(r, h), other(r, h))
        if kind < 0.95 and re.search(r"\b(?!(if|then|else)\b)[a-z]", right):  # by a constant 0 it is refused, never run
            sign = drawn.choice("/%")

            def divided(r, h):
                x, y = one(r, h), other(r, h)
                if y == 0:
                    r.trap("division_by_zero", line)
                return x // y if sign == "/" else x % y
            return f"({left} {sign} {right})", divided
        asked, holds = self.asked(ints, spots, deep - 1)
        return f"(if {asked} then {left} else {right})", lambda r, h: one(r, h) if holds(r, h) else other(r, h)

    def called(self, function, ints, spots, deep):
        """A call that gives a value, and what is taken of what it gives."""
        drawn, line = self.drawn, self.here()
        if function.kind in ("read", "spot"):
            place = drawn.choice(spots)
            more, much = self.value(ints, spots, deep)
            if function.kind == "read":
                return f"{function.name}({place}, {more})", lambda r, h: self.given_to(r, function, lambda: [h[place], much(r, h)], line)
            field = drawn.choice("xy")
            return f"{function.name}({place}, {more}).{field}", lambda r, h: self.given_to(r, function, lambda: [h[place], much(r, h)], line)[field]
        left, one = self.value(ints, spots, deep)
        if function.kind == "one":
            return f"{function.name}({left})", lambda r, h: self.given_to(r, function, lambda: [one(r, h)], line)
        if function.kind == "apply":
            text, made = self.function_given(ints, spots)
            return f"{function.name}({left}, {text})", lambda r, h: self.given_to(r, function, lambda: [one(r, h), made(h)], line)
        right, other = self.value(ints, spots, deep)
        text = f"{function.name}({left}, {right})"

        def made(r, h):
            return self.given_to(r, function, lambda: [one(r, h), other(r, h)], line)
        if function.kind in ("int", "bool"):
            return text, made
        otherwise, last = self.value(ints, spots, min(deep, 1))

        def held(r, h):
            came = made(r, h)
            return last(r, h) if came is None else came
        return f"({text} ?? {otherwise})", held

    @staticmethod
    def given_to(r, function, arguments, line):
        return r.call(function, arguments(), line)

    def function_given(self, ints, spots):
        """A function of an int as an argument: its text, and what stands for it in a run that has `h`."""
        named = [f for f in self.done if f.kind == "one"]
        if self.given and self.drawn.random() < 0.3:
            return "go", lambda h: h["go"]
        if named and self.drawn.random() < 0.4:
            function = self.drawn.choice(named)
            return function.name, lambda h: function
        place = {}
        self.places.append(place)
        number = len(self.places) - 1
        self.within = True
        text, gives = self.value(["v"] + ints, spots, 2)
        self.within = False
        return f"\x01{number}\x02function(v int) int {{ return {text} }}", lambda h: written_t(place, h, gives)

    def asked(self, ints, spots, deep):
        calls = [f for f in self.done if f.kind == "bool"]
        if calls and self.drawn.random() < 0.4:
            return self.called(self.drawn.choice(calls), ints, spots, deep)
        left, one = self.value(ints, spots, deep)
        right, other = self.value(ints, spots, deep)
        sign = self.drawn.choice(("<", ">", "==", "<="))
        work = {"<": lambda x, y: x < y, ">": lambda x, y: x > y, "==": lambda x, y: x == y, "<=": lambda x, y: x <= y}[sign]
        return f"{left} {sign} {right}", lambda r, h: work(one(r, h), other(r, h))

    # ---- statements -------------------------------------------------------------------------------------------------

    def writing(self, ints, spots, into):
        """A call that writes a struct lent to it, on a line of its own; `into`, where what it gives goes, or none."""
        calls = [f for f in self.done if f.kind in ("write", "both", "grow")]
        if not calls or not spots:
            return None
        function, place, line = self.drawn.choice(calls), self.drawn.choice(spots), self.here()
        more, much = self.value(ints, spots, 1)
        text = f"{place}.{function.name.split('.')[1]}({more})" if function.kind == "grow" else f"{function.name}(&mutable {place}, {more})"
        gives = function.kind != "write"
        self.put((f"{into} = " if gives and into else "_ = " if gives else "") + text)

        def done(r, h):
            came = r.call(function, [h[place], much(r, h)], line)
            if gives and into:
                h[into] = came
        return done

    def statements(self, ints, spots, written, count):
        """Some statements that end nothing: an int's or a field's new value, a call that writes, a branch, a loop."""
        made = []
        for _ in range(count):
            kind = self.drawn.random()
            if kind < 0.3 and written:
                done = self.writing(ints, written, "t" if self.drawn.random() < 0.6 else None)
                if done is not None:
                    made.append(done)
                    continue
            if kind < 0.45 and written:
                place, field = self.drawn.choice(written), self.drawn.choice("xy")
                text, one = self.value(ints, spots, 2)
                self.put(f"{place}.{field} = {text}")
                made.append(lambda r, h, place=place, field=field, one=one: h[place].__setitem__(field, one(r, h)))
            elif kind < 0.6 and self.depth < 3:
                text, holds = self.asked(ints, spots, 1)
                self.put(f"if {text} {{")
                self.depth += 1
                inner = self.statements(ints, spots, written, 1)
                self.depth -= 1
                self.put("}")
                made.append(lambda r, h, holds=holds, inner=inner: [done(r, h) for done in inner] and None if holds(r, h) else None)
            else:
                text, one = self.value(ints, spots, 2)
                self.put(f"t = {text}")
                made.append(lambda r, h, one=one: h.__setitem__("t", one(r, h)))
        return made

    def loop(self, ints, spots, written):
        """A loop of a few rounds, so that a function isn't taken into its callers, and calls in one."""
        line, rounds = self.here(), self.drawn.randrange(1, 4)
        below = [f for f in self.done if f.kind == "int"]
        name = f"n{self.here()}"
        if below and self.drawn.random() < 0.5:
            function = self.drawn.choice(below)
            self.put(f"{name} := 0")
            line = self.here()
            self.put(f"while {name} < {rounds} && {function.name}({name}, 1) < 2000 {{")
            self.depth += 1
            inner = self.statements(ints + [name], spots, written, 2)
            self.put(f"{name} += 1")
            self.depth -= 1
            self.put("}")

            def turned(r, h):
                h[name] = 0
                while h[name] < rounds and r.call(function, [h[name], 1], line) < 2000:
                    r.step(line)
                    for done in inner:
                        done(r, h)
                    h[name] += 1
            return turned
        self.put(f"for {name} in 0 ..< {rounds} {{")
        self.depth += 1
        inner = self.statements(ints + [name], spots, written, 2)
        self.depth -= 1
        self.put("}")

        def passed(r, h):
            for index in range(rounds):
                h[name] = index
                r.step(line)
                for done in inner:
                    done(r, h)
        return passed

    def function(self, number):
        drawn = self.drawn
        kind = drawn.choice(KINDS)
        name = f"spot.f{number}" if kind == "grow" else f"f{number}"
        made = function_t(name, kind)
        whole = {"int": "(a int, b int) int", "one": "(a int) int", "apply": "(a int, go function(int) int) int", "bool": "(a int, b int) bool", "maybe": "(a int, b int) ?int", "held": "(a int, b int) int or problem", "spot": "(at spot, more int) spot", "read": "(at spot, more int) int",
                 "write": "(&mutable at spot, more int)", "both": "(&mutable at spot, more int) int", "grow": "(more int) int"}[kind]
        self.put("")
        self.put(f"{name} :: {'mutable ' if kind == 'grow' else ''}function{whole} {{")
        self.depth = 1
        self.name, self.given = name, kind == "apply"
        ints = ["a", "b"] if kind in ("int", "bool", "maybe", "held") else ["a"] if kind in ("one", "apply") else ["more"]
        spots = [] if ints[0] == "a" else ["this" if kind == "grow" else "at"]
        written = spots if kind in ("write", "both", "grow") else []
        if drawn.random() < 0.55:
            text, one = self.value(ints, spots, 1)
            self.put(f"t := {text}")
            made.body.append(lambda r, h, one=one: h.__setitem__("t", one(r, h)))
            ints = ints + ["t"]
            made.body += self.statements(ints, spots, written, drawn.randrange(0, 3))
            if drawn.random() < (0.5 if self.given else 0.15):
                made.body.append(self.loop(ints, spots, written))
        if drawn.random() < 0.5 or kind in ("maybe", "held"):
            text, holds = self.asked(ints, spots, 1)
            self.put(f"if {text} {{")
            self.depth = 2
            early = self.ending(kind, ints, spots, True)
            self.depth = 1
            self.put("}")
            made.body.append(lambda r, h, holds=holds, early=early: early(r, h) if holds(r, h) else None)
        made.body.append(self.ending(kind, ints, spots, False))
        self.name, self.given = "main", False
        self.depth = 0
        self.put("}")
        self.done.append(made)

    def ending(self, kind, ints, spots, early):
        """A function's return: what it gives, in a list of its own, since a return ends the body."""
        if kind == "write":
            place, (text, one) = spots[0], self.value(ints, spots, 2)
            self.put(f"{place}.x = {text}")
            if early:
                self.put("return")
            return lambda r, h: (h[place].__setitem__("x", one(r, h)), [None])[1]
        if kind == "bool":
            text, holds = self.asked(ints, spots, 1)
            self.put(f"return {text}")
            return lambda r, h: [holds(r, h)]
        if kind == "spot":
            (left, one), (right, other) = self.value(ints, spots, 1), self.value(ints, spots, 1)
            self.put(f"return spot {{ .x = {left}, .y = {right} }}")
            return lambda r, h: [{"x": one(r, h), "y": other(r, h)}]
        if kind == "maybe" and early:
            self.put("return none")
            return lambda r, h: [None]
        if kind == "held" and early:
            self.put("fail problem.odd")
            return lambda r, h: [None]
        text, one = self.value(ints, spots, 2)
        self.put(f"return {text}")
        return lambda r, h: [one(r, h)]


def program(drawn, name):
    writer = writer_t(drawn)
    for number in range(drawn.randrange(3, 9)):
        writer.function(number)
    writer.put("")
    writer.put("main :: function() int {")
    writer.depth = 1
    first = [drawn.randrange(0, 40) for _ in range(6)]
    writer.put(f"p := spot {{ .x = {first[0]}, .y = {first[1]} }}")
    writer.put(f"q := spot {{ .x = {first[2]}, .y = {first[3]} }}")
    writer.put(f"i := {first[4]}")
    writer.put(f"t := {first[5]}")
    writer.put("i += 0")
    ints, spots = ["i", "t"], ["p", "q"]
    body = writer.statements(ints, spots, spots, drawn.randrange(2, 5))
    if drawn.random() < 0.6:
        body.append(writer.loop(ints, spots, spots))
        body += writer.statements(ints, spots, spots, 1)
    writer.put("return ((p.x * 3 + p.y) % 1009 + (q.x * 5 + q.y) % 1009 * 7 + t) % 1009")
    writer.depth = 0
    writer.put("}")
    r = run_t()
    entry = next(index + 1 for index, line in enumerate(writer.lines) if line.startswith("main ::"))
    r.step(entry, 1)
    held = {"p": {"x": first[0], "y": first[1]}, "q": {"x": first[2], "y": first[3]}, "i": first[4], "t": first[5]}
    try:
        for done in body:
            done(r, held)
        p, q = held["p"], held["q"]
        answer = ((p["x"] * 3 + p["y"]) % 1009 + (q["x"] * 5 + q["y"]) % 1009 * 7 + held["t"]) % 1009
    except trapped_t as trap:
        answer = str(trap)
    text = "\n".join(writer.lines) + "\n\n# steps: " + " ".join(map(str, r.lines)) + "\n# frames: " + " ".join(r.frames) + "\n# levels: " + " ".join(map(str, r.levels)) + "\n"
    if r.trapped:
        text += f"# trap: {r.trapped[1]} {r.trapped[2]}\n"
    return program_t(name, text, answer)


def programs(seed):
    drawn = random.Random(seed)
    made = 0
    while made < DRAWN:
        try:
            one = program(drawn, f"inlined-{made}")
        except again_t:
            continue
        made += 1
        yield one
