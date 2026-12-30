"""tests/answers/loops.py: a loop of every form, by every way it can end, over every kind of thing its rounds take the
address of, with each step of the run in its place: 04's loops, `break`, `continue`, labels and `defer`, 11's copies and
references, 20's steps ("one step is one iteration of a loop body, one call of a script function"). An optimizer may
write a loop any way it likes, its test at its end, its counter and its step in one instruction, an address taken once
before it; what the program gives, and where each step and each trap stands in the source, are the language's.

Each program tells the host the line of every step, the entry's first, and of the trap that ends it, if one does. So the
host holds the count, and, run again under every smaller budget, the place where that budget ends it.

Written by the compiler's author from the specification."""
from program import program_t

HEAD = """spot :: struct { x int, y int }

pair :: struct { first spot, second spot }

HELD :: pair { .first = spot { .x = 11, .y = 12 }, .second = spot { .x = 13, .y = 14 } }

bump :: function(&mutable at spot, more int) {
    at.x = (at.x + more) % 500
}

total :: function(at spot, more int) int {
    return at.x * 2 + at.y + more
}

joined :: function(given pair) int {
    return given.first.x * 3 + given.second.x + given.second.y
}

below :: function(value int, end int) bool {
    return value < end
}
"""
ROUNDS = 4
TURNS = 2


class trap_t(Exception):
    pass


class break_t(Exception):
    pass


class continue_t(Exception):
    pass


class return_t(Exception):
    pass


class code_t:
    """The program as it is written: its lines, and how deep the next one stands."""

    def __init__(self):
        self.lines = HEAD.split("\n")
        self.depth = 0

    def put(self, text):
        self.lines.append("    " * self.depth + text if text else "")
        return len(self.lines)

    def open(self, text):
        line = self.put(text)
        self.depth += 1
        return line

    def close(self):
        self.depth -= 1
        self.put("}")


class run_t:
    """The model's run: its variables, and the line of each step."""

    def __init__(self):
        self.steps = []
        self.t = 1
        self.a = [3, 4]
        self.b = [0, 0]
        self.cells = [1, 2, 3, 4]
        self.spots = [[1, 2], [3, 4], [5, 6]]
        self.both = [[7, 8], [9, 10]]
        self.grown = []
        self.word = 0

    def step(self, line):
        self.steps.append(line)


def divided(left, right):
    """`/` of two ints: toward zero, and a trap by zero."""
    if right == 0:
        raise trap_t("division_by_zero")
    return abs(left) // abs(right) * (1 if (left < 0) == (right < 0) else -1)


def remainder(left, right):
    """`%`: of the dividend's sign."""
    return left - divided(left, right) * right


# The bodies: what a round does with `at`, its number. Each writes its lines and gives what they do.
def ints(code):
    code.put("t = (t * 3 + at) % 1000")

    def run(r, at):
        r.t = remainder(r.t * 3 + at, 1000)
    return run


def copied(code):
    for text in ("b = a", "b.x = (b.x + at) % 500", "a = b", "t = (t + b.x) % 1000"):
        code.put(text)

    def run(r, at):
        r.b = list(r.a)
        r.b[0] = remainder(r.b[0] + at, 500)
        r.a = list(r.b)
        r.t = remainder(r.t + r.b[0], 1000)
    return run


def lent(code):
    line = code.put("bump(&mutable a, at)")
    code.put("t = (t + a.x) % 1000")

    def run(r, at):
        r.step(line)
        r.a[0] = remainder(r.a[0] + at, 500)
        r.t = remainder(r.t + r.a[0], 1000)
    return run


def passed(code):
    line = code.put("t = (t + total(a, at)) % 1000")
    code.put("a.y = (a.y + 1) % 500")

    def run(r, at):
        r.step(line)
        r.t = remainder(r.t + r.a[0] * 2 + r.a[1] + at, 1000)
        r.a[1] = remainder(r.a[1] + 1, 500)
    return run


def fixed(code):
    for text in ("spots[at % 3].x += at", "s := spots[(at + 1) % 3]", "t = (t + s.x * 2 + s.y) % 1000"):
        code.put(text)

    def run(r, at):
        r.spots[at % 3][0] += at
        x, y = r.spots[(at + 1) % 3]
        r.t = remainder(r.t + x * 2 + y, 1000)
    return run


def grown(code):
    for text in ("grown.push(spot { .x = at, .y = t })", "s := grown[grown.length() - 1]", "t = (t + s.x + grown[0].y) % 1000"):
        code.put(text)

    def run(r, at):
        r.grown.append([at, r.t])
        r.t = remainder(r.t + r.grown[-1][0] + r.grown[0][1], 1000)
    return run


def texts(code):
    for text in ('word += "ab"', "t = (t + word.length()) % 1000"):
        code.put(text)

    def run(r, at):
        r.word += 2
        r.t = remainder(r.t + r.word, 1000)
    return run


def armed(code):
    # The addresses in one arm alone, which most rounds never come to.
    code.open("if at == 1 {")
    code.put("b = a")
    line = code.put("bump(&mutable b, 7)")
    code.put("a = b")
    code.close()
    code.put("t = (t + a.x) % 1000")

    def run(r, at):
        if at == 1:
            r.b = list(r.a)
            r.step(line)
            r.b[0] = remainder(r.b[0] + 7, 500)
            r.a = list(r.b)
        r.t = remainder(r.t + r.a[0], 1000)
    return run


def fields(code):
    # Two fields of one struct, each lent by its own address.
    lines = [code.put("bump(&mutable both.first, at)"), code.put("bump(&mutable both.second, at + 1)")]
    code.put("t = (t + both.first.x * 3 + both.second.x) % 1000")

    def run(r, at):
        for line, field, by in zip(lines, r.both, (at, at + 1)):
            r.step(line)
            field[0] = remainder(field[0] + by, 500)
        r.t = remainder(r.t + r.both[0][0] * 3 + r.both[1][0], 1000)
    return run


def constant(code):
    # The same of a constant, read where the program keeps it.
    lines = [code.put("t = (t + total(HELD.second, at)) % 1000"), code.put("t = (t + total(HELD.first, 1)) % 1000")]

    def run(r, at):
        for line, (x, y), by in zip(lines, ((13, 14), (11, 12)), (at, 1)):
            r.step(line)
            r.t = remainder(r.t + x * 2 + y + by, 1000)
    return run


def whole(code):
    # A struct lent whole and by a field of its own in one loop, and a constant the same.
    lines = [code.put(text) for text in ("bump(&mutable both.second, at)", "t = (t + joined(both) + total(both.second, 1)) % 1000", "t = (t + joined(HELD) + total(HELD.second, at)) % 1000")]

    def run(r, at):
        r.step(lines[0])
        r.both[1][0] = remainder(r.both[1][0] + at, 500)
        for line, first, (x, y), by in ((lines[1], r.both[0][0], r.both[1], 1), (lines[2], 11, (13, 14), at)):
            r.step(line)
            r.step(line)
            r.t = remainder(r.t + first * 3 + x + y + x * 2 + y + by, 1000)
    return run


def nested(code):
    line = code.open("for inner in 0 ..< at {")
    code.put("b = a")
    code.put("a.y = (b.y + inner) % 500")
    code.close()
    code.put("t = (t + a.y) % 1000")

    def run(r, at):
        for inner in range(at):
            r.step(line)
            r.b = list(r.a)
            r.a[1] = remainder(r.b[1] + inner, 500)
        r.t = remainder(r.t + r.a[1], 1000)
    return run


BODIES = (ints, copied, lent, passed, fixed, grown, texts, armed, fields, constant, whole, nested)


# The ways out, written before the body. Each is over in the round numbered 2.
def counted(code):
    return lambda r, at: None


def left_by(text, raised):
    def write(code):
        code.open("if at == 2 {")
        code.put(text)
        code.close()

        def run(r, at):
            if at == 2:
                raise raised(text.partition(" ")[2])
        return run
    return write


def returned(code):
    code.open("if at == 2 {")
    code.put("return t * 10 + 3")
    code.close()

    def run(r, at):
        if at == 2:
            raise return_t(r.t * 10 + 3)
    return run


def trapped(code):
    line = code.put("t += 12 / (at - 2)")

    def run(r, at):
        r.trap = line
        r.t += divided(12, at - 2)
    return run


def deferred(code):
    code.open("defer {")
    code.put("t = (t + 5) % 1000")
    code.close()
    code.open("if at == 2 {")
    code.put("continue")
    code.close()

    def run(r, at):
        if at == 2:
            raise continue_t("")
    return run


ENDS = {
    "counted": counted, "break": left_by("break", break_t), "continue": left_by("continue", continue_t), "return": returned, "trap": trapped,
    "break_out": left_by("break out", break_t), "continue_out": left_by("continue out", continue_t), "defer": deferred,
}


# The loops: the lines before one, its own, the first of its rounds', and what gives each round's number, steps counted.
def over(r, line, numbers):
    for at in numbers:
        r.step(line)
        yield at


def tested(r, line, holds):
    """A `while`'s rounds: its test before each, then the round's step."""
    at = 0
    while holds(at):
        r.step(line)
        yield at
        at += 1


def called(r, line):
    def holds(at):
        r.step(line)
        return at < ROUNDS
    return holds


def indexed(r, line):
    def holds(at):
        r.trap = line
        if at >= len(r.cells):
            raise trap_t("index_out_of_bounds")
        return r.cells[at] != 9
    return holds


COUNT_UP = ("at := i", "i += 1")
LOOPS = {
    "for_const": ((), "for at in 0 ..< 4 {", (), lambda r, line: over(r, line, range(4))),
    "for_param": ((), "for at in 0 ..< n {", (), lambda r, line: over(r, line, range(ROUNDS))),
    "for_from": ((), "for at in 1 ..< n + 1 {", (), lambda r, line: over(r, line, range(1, ROUNDS + 1))),
    "for_closed": ((), "for at in 1 ..= n {", (), lambda r, line: over(r, line, range(1, ROUNDS + 1))),
    "for_none": ((), "for at in 0 ..< zero {", (), lambda r, line: over(r, line, range(0))),
    "for_each": ((), "for at, cell in cells {", ("t += cell - cell",), lambda r, line: over(r, line, range(4))),
    "while_less": (("i := 0",), "while i < n {", COUNT_UP, lambda r, line: tested(r, line, lambda at: at < ROUNDS)),
    "while_and": (("i := 0",), "while i < n && t < 900 {", COUNT_UP, lambda r, line: tested(r, line, lambda at: at < ROUNDS and r.t < 900)),
    "while_call": (("i := 0",), "while below(i, n) {", COUNT_UP, lambda r, line: tested(r, line, called(r, line))),
    "while_trap": (("i := 0",), "while cells[i] != 9 {", COUNT_UP, lambda r, line: tested(r, line, indexed(r, line))),
    "forever": (("i := 0",), "while true {", ("if i >= n { break }",) + COUNT_UP, lambda r, line: tested(r, line, lambda at: True)),
}
COUNT = len(LOOPS) * len(ENDS) * len(BODIES)


def looped(r, rounds, label, body):
    for at in rounds:
        try:
            body(at)
        except break_t as left:
            if left.args[0] not in ("", label):
                raise
            break
        except continue_t as left:
            if left.args[0] not in ("", label):
                raise


def program(kind, end, body, within):
    before, head, first, rounds = LOOPS[kind]
    out = end.endswith("_out")
    code = code_t()
    code.open("run :: function(n int, zero int) int {")
    for text in ("t := 1", "a := spot { .x = 3, .y = 4 }", "b := spot { .x = 0, .y = 0 }", "cells := [1, 2, 3, 4]", "spots := [3]spot{}", "spots[0] = spot { .x = 1, .y = 2 }", "spots[1] = spot { .x = 3, .y = 4 }", "spots[2] = spot { .x = 5, .y = 6 }", "both := pair { .first = spot { .x = 7, .y = 8 }, .second = spot { .x = 9, .y = 10 } }", "grown := []spot{}", 'word := ""'):
        code.put(text)
    outer = code.open(f"{'out: ' if out else ''}for turn in 0 ..< {TURNS} {{") if within else None
    if within:
        code.put("t = (t + turn) % 1000")
    for text in before:
        code.put(text)
    line = code.open(("out: " if out and not within else "") + head)
    for text in first:
        code.put(text)
    ends = ENDS[end](code)
    does = body(code)
    code.close()
    if within:
        code.close()
    code.put("return (t * 100 + a.x * 7 + a.y * 5 + b.x * 3 + b.y + spots[0].x + both.second.x + grown.length() + word.length()) % 100000")
    code.close()
    code.put("")
    entry = code.open("main :: function() int {")
    call = code.put(f"return run({ROUNDS}, 0)")
    code.close()

    r = run_t()
    r.trap = 0

    def one(at):
        if kind == "forever" and at >= ROUNDS:
            raise break_t("")
        try:
            ends(r, at)
            does(r, at)
        except trap_t:
            raise
        except (break_t, continue_t, return_t):
            r.t = remainder(r.t + 5, 1000) if end == "defer" else r.t
            raise
        r.t = remainder(r.t + 5, 1000) if end == "defer" else r.t

    def turned(turn):
        r.t = remainder(r.t + turn, 1000)
        looped(r, rounds(r, line), "out" if out and not within else None, one)

    r.step(entry)
    r.step(call)
    trap = None
    try:
        if within:
            looped(r, over(r, outer, range(TURNS)), "out" if out else None, turned)
        else:
            looped(r, rounds(r, line), "out" if out else None, one)
        answer = remainder(r.t * 100 + r.a[0] * 7 + r.a[1] * 5 + r.b[0] * 3 + r.b[1] + r.spots[0][0] + r.both[1][0] + len(r.grown) + r.word, 100000)
    except return_t as left:
        answer = left.args[0]
    except trap_t as left:
        answer, trap = left.args[0], r.trap
    text = "\n".join(code.lines) + "\n# steps: " + " ".join(map(str, r.steps)) + (f"\n# trap: {trap}" if trap is not None else "") + "\n"
    return program_t(f"{kind}-{end}-{body.__name__}", text, answer)


def programs():
    for k, kind in enumerate(LOOPS):
        for e, end in enumerate(ENDS):
            for b, body in enumerate(BODIES):
                yield program(kind, end, body, (k + e + b) % 2 == 1)
