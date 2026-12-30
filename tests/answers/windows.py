"""tests/answers/windows.py: small drawn functions full of calls, against a model of the specification written here:
values that live over a call beside values that end at it, arguments that are results of other calls, that change
places, or that a call of the same function takes again, a loop that carries a call's result, and two or three values
that change places in an assignment, at a loop's end, before a `break`, a `continue` or a `return`. 05's calls and their
results, 04's assignments of several values and loops, 11's references, 20's steps. A compiler keeps each value where it
likes, in a register or a call's own place; what the program gives, and where each step stands, are the language's.

Each program tells the host the line of every step (loops.py), so the host holds it under every smaller budget too.

Written by the compiler's author from the specification."""
import random
from program import program_t

DRAWN = 300
SEEDED = True
STEPS_LEAST, STEPS_MOST = 14, 120
MANY = range(222, 247)  # how many values live over the calls of a loop in `many`, over what one frame's registers hold
COUNT = DRAWN + len(MANY)
HEAD = """import outside

summed :: interface { sum :: function(n int) int }

spot :: struct { x int, y int }

spot.sum :: function(n int) int {
    return (this.x * 2 + this.y + n) % 1009
}

three :: function(a int, b int, c int) int {
    return (a * 3 + b * 5 + c * 7 + 1) % 1009
}

two :: function(a int, b int) (int, int) {
    return (a + b * 2) % 1009, (a * 2 + b + 3) % 1009
}

plain :: function() int {
    return 17
}

bump :: function(&mutable at spot, n int) {
    at.x = (at.x + n) % 1009
    at.y = (at.y * 3 + 1) % 1009
}

twice :: function(&mutable at spot, n int) int {
    bump(&mutable at, n)
    bump(&mutable at, (n + 1) % 1009)
    return (at.x + at.y * 2) % 1009
}

down :: function(n int, t int, u int) int {
    if n == 0 { return (t * 2 + u) % 1009 }
    return down(n - 1, (u + n) % 1009, t)
}
"""
DOWN = HEAD.split("\n").index("    return down(n - 1, (u + n) % 1009, t)") + 1
BUMPS = HEAD.split("\n").index("    bump(&mutable at, n)") + 1
VALUES = ("a", "b", "c", "d", "e")


class again_t(Exception):
    pass


class left_t(Exception):
    pass


class run_t:
    """A run of the model: the variables, the struct, and each step's line."""

    def __init__(self, given):
        self.values = dict(given)
        self.spot = [3, 4]
        self.steps = []

    def step(self, line):
        self.steps.append(line)
        if len(self.steps) > STEPS_MOST:
            raise again_t()


class writer_t:
    def __init__(self, drawn):
        self.drawn = drawn
        self.lines = HEAD.split("\n")
        self.depth = 0
        self.names = list(VALUES)
        self.labels = []
        self.fresh = 0

    def put(self, text):
        self.lines.append("    " * self.depth + text if text else "")
        return len(self.lines)

    # ---- expressions: each its text and what it gives, given the run and its line ---------------------------------

    def leaf(self):
        if self.drawn.random() < 0.8:
            name = self.drawn.choice(self.names)
            return name, lambda r, line: r.values[name]
        number = self.drawn.randrange(10)
        return str(number), lambda r, line: number

    def value(self, deep=2):
        kind = self.drawn.random()
        if deep == 0 or kind < 0.35:
            return self.leaf()
        if kind < 0.6:
            (left, one), (right, other), by = self.value(deep - 1), self.value(deep - 1), self.drawn.randrange(1, 9)
            return f"({left} * {by} + {right}) % 1009", lambda r, line: (one(r, line) * by + other(r, line)) % 1009
        if kind < 0.64:
            (left, one), (right, other) = self.value(deep - 1), self.value(deep - 1)
            return f"outside.joined({left}, {right})", lambda r, line: (one(r, line) * 2 + other(r, line) * 3 + 5) % 1009
        if kind < 0.85:
            parts = [self.value(deep - 1) for _ in range(3)]

            def called(r, line):
                a, b, c = [part(r, line) for _, part in parts]
                r.step(line)
                return (a * 3 + b * 5 + c * 7 + 1) % 1009
            return f"{'three' if kind < 0.75 else 'held'}({', '.join(text for text, _ in parts)})", called
        if kind < 0.9:
            (text, part), member = self.value(deep - 1), self.drawn.random() < 0.5

            def method(r, line):
                n = part(r, line)
                r.step(line)
                return (9 + n if member else r.spot[0] * 2 + r.spot[1] + n) % 1009
            return f"{'item' if member else 's'}.sum({text})", method
        if kind < 0.95:
            (first, one), (second, other), n = self.value(deep - 1), self.value(deep - 1), self.drawn.randrange(4)

            def turned(r, line):
                t, u = one(r, line), other(r, line)
                r.step(line)
                for left in range(n, 0, -1):
                    r.step(DOWN)
                    t, u = (u + left) % 1009, t
                return (t * 2 + u) % 1009
            return f"down({n}, {first}, {second})", turned

        def plain(r, line):
            r.step(line)
            return 17
        return "plain()", plain

    def test(self):
        (text, part), by = self.value(1), self.drawn.randrange(2, 5)
        at = self.drawn.randrange(by)
        return f"({text}) % {by} == {at}", lambda r, line: part(r, line) % by == at

    # ---- statements -------------------------------------------------------------------------------------------------

    def assigned(self):
        name = self.drawn.choice(VALUES)
        text, part = self.value(3)
        if text == name:
            text, part = f"({name} + 1) % 1009", lambda r, line: (r.values[name] + 1) % 1009
        line = self.put(f"{name} = {text}")

        def run(r):
            r.values[name] = part(r, line)
        return run

    def exchanged(self):
        names = self.drawn.sample(VALUES, self.drawn.choice((2, 2, 2, 3, 3, 4)))
        parts = []
        for at in range(len(names)):
            other = names[(at + 1) % len(names)]
            parts.append((other, lambda r, line, other=other: r.values[other]))
        if len(names) > 2 and self.drawn.random() < 0.3:
            number = self.drawn.randrange(10)
            parts[self.drawn.randrange(len(names) - 1)] = (str(number), lambda r, line: number)
        if self.drawn.random() < 0.6:
            one, two = names[0], names[-1]
            parts[-1] = self.drawn.choice(((f"({one} + {two}) % 1009", lambda r, line: (r.values[one] + r.values[two]) % 1009), self.value(2)))
        line = self.put(f"{', '.join(names)} = {', '.join(text for text, _ in parts)}")

        def run(r):
            made = [part(r, line) for _, part in parts]
            r.values.update(zip(names, made))
        return run

    def paired(self):
        names = self.drawn.sample(VALUES, 2)
        (first, one), (second, other) = self.value(2), self.value(2)
        line = self.put(f"{names[0]}, {names[1]} = two({first}, {second})")

        def run(r):
            a, b = one(r, line), other(r, line)
            r.step(line)
            r.values[names[0]], r.values[names[1]] = (a + b * 2) % 1009, (a * 2 + b + 3) % 1009
        return run

    def passed_on(self):
        names, more = self.drawn.sample(VALUES, 3), self.drawn.randrange(10)
        (first, one), (second, other) = self.value(1), self.value(1)
        line = self.put(f"{names[0]}, {names[1]} = two({first}, {second})")
        next_line = self.put(f"{names[2]} = three({names[1]}, {more}, {names[0]})")

        def run(r):
            a, b = one(r, line), other(r, line)
            r.step(line)
            a, b = (a + b * 2) % 1009, (a * 2 + b + 3) % 1009
            r.values[names[0]], r.values[names[1]] = a, b
            r.step(next_line)
            r.values[names[2]] = (b * 3 + more * 5 + a * 7 + 1) % 1009
        return run

    def lent_on(self):
        name, (text, part) = self.drawn.choice(VALUES), self.value(2)
        line = self.put(f"{name} = twice(&mutable s, {text})")

        def run(r):
            n = part(r, line)
            r.step(line)
            for at, by in enumerate((n, (n + 1) % 1009)):
                r.step(BUMPS + at)
                r.spot[0], r.spot[1] = (r.spot[0] + by) % 1009, (r.spot[1] * 3 + 1) % 1009
            r.values[name] = (r.spot[0] + r.spot[1] * 2) % 1009
        return run

    def bumped(self):
        text, part = self.value(2)
        line = self.put(f"bump(&mutable s, {text})")

        def run(r):
            n = part(r, line)
            r.step(line)
            r.spot[0], r.spot[1] = (r.spot[0] + n) % 1009, (r.spot[1] * 3 + 1) % 1009
        return run

    def chosen(self, deep):
        text, part = self.test()
        line = self.put(f"if {text} {{")
        holds = self.block(deep - 1)
        fails = None
        if self.drawn.random() < 0.5:
            self.put("} else {")
            fails = self.block(deep - 1)
        self.put("}")

        def run(r):
            if part(r, line):
                holds(r)
            elif fails:
                fails(r)
        return run

    def left(self):
        what = self.drawn.choice(("break", "continue", "continue", "return"))
        label = self.drawn.choice([None, *self.labels]) if what != "return" else None
        text, part = self.test()
        line = self.put(f"if {text} {{")
        self.depth += 1
        before = self.exchanged() if self.drawn.random() < 0.4 else None
        gives = None
        if what == "return":
            text, gives = self.value(2)
            at = self.put(f"return {text}")
        else:
            self.put(f"{what} {label}" if label else what)
        self.depth -= 1
        self.put("}")

        def run(r):
            if part(r, line):
                if before:
                    before(r)
                raise left_t(what, gives(r, at) if gives else label)
        return run

    def looped(self, deep):
        self.fresh += 1
        label = f"out{self.fresh}" if self.drawn.random() < 0.4 else None
        counter, form = f"i{self.fresh}", self.drawn.choice(("range", "range", "while"))
        rounds, by = self.drawn.randrange(5), None
        end = str(rounds)
        if self.drawn.random() < 0.4:
            by = self.drawn.choice(VALUES)
            end = f"{by} % 4"
        if form == "while":
            self.put(f"{counter} := 0")
            until = f"until{self.fresh}"
            opened = self.put(f"{until} := {end}")
            line = self.put(f"{label + ': ' if label else ''}while {counter} < {until} {{")
        else:
            line = self.put(f"{label + ': ' if label else ''}for {counter} in 0 ..< {end} {{")
        self.names.append(counter)
        if form == "while":
            self.depth += 1
            self.put(f"{counter} += 1")
            self.depth -= 1
        self.labels += [label] if label else []
        body = self.block(deep - 1, True)
        self.labels = self.labels[:-1] if label else self.labels
        self.names.remove(counter)
        self.put("}")

        def run(r):
            count = r.values[by] % 4 if by else rounds
            for at in range(count):
                r.step(line)
                r.values[counter] = at + (1 if form == "while" else 0)
                try:
                    body(r)
                except left_t as way:
                    if way.args[0] == "return" or way.args[1] not in (None, label):
                        raise
                    if way.args[0] == "break":
                        break
        return run

    def block(self, deep, loop=False):
        self.depth += 1
        parts = []
        for _ in range(self.drawn.randrange(1, 4 if deep else 3)):
            kind = self.drawn.random()
            parts.append(self.assigned() if kind < 0.3 else self.exchanged() if kind < 0.55 else self.paired() if kind < 0.6 else self.passed_on() if kind < 0.65 else self.bumped() if kind < 0.68 else
                         self.lent_on() if kind < 0.72 else self.chosen(deep) if kind < 0.8 and deep else self.looped(deep) if deep else self.exchanged())
        if loop and self.drawn.random() < 0.5:
            parts.insert(len(parts), self.left())
            if self.drawn.random() < 0.6:
                parts.append(self.drawn.choice((self.assigned, self.exchanged))())
        self.depth -= 1

        def run(r):
            for part in parts:
                part(r)
        return run


def program(drawn, name):
    w = writer_t(drawn)
    w.put("run :: function(p int, q int, held function(int, int, int) int) int {")
    w.depth = 1
    w.put("item := summed(spot { .x = 2, .y = 5 })")
    w.put("s := spot { .x = 3, .y = 4 }")
    given = {}
    for at, value in enumerate(VALUES):
        text, number = drawn.choice((("p", 5), ("q", 8), (str(at + 1), at + 1)))
        w.put(f"{value} := {text}")
        given[value] = number
    w.depth = 0
    first, loop, last = w.block(1), None, None
    w.depth = 1
    loop = w.looped(3)
    w.depth = 0
    last = w.block(2)
    w.depth = 1
    w.put("return (a + b * 2 + c * 3 + d * 5 + e * 7 + s.x * 11 + s.y * 13) % 100000")
    w.depth = 0
    w.put("}")
    w.put("")
    entry = w.put("main :: function() int {")
    call = w.put("    return run(5, 8, three)")
    w.put("}")
    r = run_t(given)
    r.step(entry)
    r.step(call)
    try:
        for part in (first, loop, last):
            part(r)
        v = r.values
        answer = (v["a"] + v["b"] * 2 + v["c"] * 3 + v["d"] * 5 + v["e"] * 7 + r.spot[0] * 11 + r.spot[1] * 13) % 100000
    except left_t as way:
        answer = way.args[1]
    if len(r.steps) < STEPS_LEAST:
        raise again_t()
    return program_t(name, "\n".join(w.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + "\n", answer)


def many(count):
    """`count` values that live over a loop's calls, each read after it: at some count the loop's own values and a
    call's window find no register, and the compiler has to do without what it does otherwise."""
    lines = HEAD.split("\n") + ["run :: function(p int, q int) int {"] + [f"    w{at} := (p * {at % 7 + 1} + {at}) % 1009" for at in range(count)] + ["    a := p", "    b := q"]
    lines += ["    for i in 0 ..< 4 {", "        a, b = b, three(a, i, b)", "        a = outside.joined(a, w0)", "    }", "    t := a * 7 + b"]
    loop = len(lines) - 4
    lines += [f"    t = (t * 3 + w{at}) % 100003" for at in range(count)] + ["    return t", "}", "", "main :: function() int {", "    return run(5, 8)", "}"]
    held, a, b, steps = [(5 * (at % 7 + 1) + at) % 1009 for at in range(count)], 5, 8, [len(lines) - 2, len(lines) - 1]
    for i in range(4):
        steps += [loop, loop + 1]
        a, b = b, (a * 3 + i * 5 + b * 7 + 1) % 1009
        a = (a * 2 + held[0] * 3 + 5) % 1009
    t = a * 7 + b
    for value in held:
        t = (t * 3 + value) % 100003
    return program_t(f"many-{count}", "\n".join(lines) + "\n# steps: " + " ".join(map(str, steps)) + "\n", t)


def programs(seed):
    yield from (many(count) for count in MANY)
    drawn = random.Random(seed)
    made = 0
    while made < DRAWN:
        try:
            one = program(drawn, f"drawn-{made}")
        except again_t:
            continue
        made += 1
        yield one
