"""tests/answers/values.py: drawn functions over values that share storage (arrays, texts, structs, arrays of arrays,
optionals and an enum), passed by value beside writes of their own variable, over every way a block ends: branches,
loops, `break`, `continue`, `return`, `match` and `defer`. The model copies whole values, so it has no notion of a
place read where it stands, of a copy that moves or of a value let go of early, which is what each of these programs
asks of the compiler (plans/007-boundary 07-8). A program is one drawn function, every fourth also as a constant, and
gives the sum the model gives.

Written by the compiler's second reader from the specification, apart from its author's sets."""
import copy
import random
from program import called_for_a_constant, program_t

COUNT = 200
SEEDED = True
DRAWN = 160
R = random.Random()
S = None

HEAD = """bag :: struct { xs []int, name string, n int }

bag.bump :: mutable function(more_by int) int {
    this.xs.push(more_by & 1023)
    this.name += "!"
    this.n += 1
    return this.xs.length() + this.n
}

bag.take :: mutable function(more []int, name string, more_by int) int {
    this.xs.push(more_by & 1023)
    this.xs[0] = (this.xs[0] + 1) & 1023
    this.name += "?"
    return (dig(more) * 3 + name.length() + dig(this.xs)) & 65535
}

bag.sum :: function() int { return (dig(this.xs) + this.name.length() * 5 + this.n) & 65535 }

kind :: enum { many(xs []int, k int), text(s string), nothing }

dig :: function(xs []int) int {
    h := xs.length()
    for x in xs { h = (h * 7 + x) % 10007 }
    return h
}

mix :: function(t int, i int) int { return (t * 31 + i) % 1000003 }

grow :: function(&mutable xs []int, more_by int) int {
    xs.push(more_by & 1023)
    xs[0] = (xs[0] + 1) & 1023
    return xs.length()
}

wide :: function(&mutable s string, more_by int) int {
    s += if more_by % 2 == 0 then "ab" else "c"
    return s.length()
}

same :: function(xs []int) []int { return xs }

keep :: function(xs []int, more_by int) []int {
    ys := xs
    ys.push(more_by & 1023)
    return ys
}

pick :: function(a []int, more_by int, b []int) []int { return if more_by % 2 == 0 then a else b }

two :: function(a []int, more_by int, b []int) int { return (dig(a) * 3 + more_by * 5 + dig(b)) & 65535 }

beside :: function(a []int, &mutable b []int, more_by int) int {
    b.push(more_by & 1023)
    b[0] = (b[0] + 1) & 1023
    return (dig(a) * 3 + dig(b)) & 65535
}

weigh :: function(b bag, more_by int) int { return (b.sum() * 3 + more_by) & 65535 }

same_bag :: function(b bag) bag { return b }

glue :: function(s string, more_by int) int { return (s.length() * 100 + more_by) & 65535 }

maybe :: function(xs []int, more_by int) ?[]int { return if more_by % 2 == 0 then xs else none }

wrapped :: function(xs []int, s string, more_by int) kind {
    return if more_by % 3 == 0 then kind.many(xs, more_by) else if more_by % 3 == 1 then kind.text(s) else kind.nothing
}

apply :: function(f function() int, &mutable xs []int, more_by int) int {
    xs.push(more_by & 1023)
    return (f() * 3 + dig(xs)) & 65535
}

swap :: function(a []int, b []int) ([]int, []int) { return b, a }

drop :: function(&mutable k kind) int {
    k = kind.nothing
    return 3
}

"""
BEGINS = """    t := 7
    a := [1, 2, 3]
    b := [4]
    c := [5, 6]
    p := bag { .xs = [7, 8], .name = "pp", .n = 1 }
    q := bag { .xs = [9], .name = "q", .n = 2 }
    s := "st"
    u := "uvw"
    rows := [[10, 11], [12]]
"""
READ_LAST = ("dig(a)", "dig(b)", "dig(c)", "p.sum()", "q.sum()", "s.length()", "u.length()", "dig(rows[0])", "dig(rows[1])")


# ---- the model's own of what HEAD declares ---------------------------------------------------------------------------

def dig(xs):
    h = len(xs)
    for x in xs:
        h = (h * 7 + x) % 10007
    return h


def bag_sum(bag):
    return (dig(bag["xs"]) + len(bag["name"]) * 5 + bag["n"]) & 65535


def mix(e, value):
    e["t"] = (e["t"] * 31 + value) % 1000003


def grown(xs, by):
    xs = list(xs) + [by & 1023]
    xs[0] = xs[0] + 1 & 1023
    return xs


class Break(Exception):
    pass


class Continue(Exception):
    pass


class Return(Exception):
    pass


# ---- what is drawn: an expression or a statement is its text and a routine over the variables, which reads and writes
# in the order the text says -------------------------------------------------------------------------------------------

class Scope:
    def __init__(self):
        self.lists, self.bags, self.texts, self.ints = ["a", "b", "c"], ["p", "q"], ["s", "u"], ["n", "t"]
        self.next = 0

    def new(self, letter):
        self.next += 1
        return f"{letter}{self.next}"


class Place:
    """An array where it stands: a variable, a struct's field or an element of `rows`."""

    def __init__(self, kind, name, index=0):
        self.kind, self.name, self.index = kind, name, index
        self.text = {"variable": name, "field": f"{name}.xs", "element": f"{name}[{index}]"}[kind]

    def read(self, e):
        return e[self.name] if self.kind == "variable" else e[self.name]["xs" if self.kind == "field" else self.index]

    def write(self, e, value):
        if self.kind == "variable":
            e[self.name] = value
        else:
            e[self.name]["xs" if self.kind == "field" else self.index] = value


def place():
    variables = [Place("variable", x) for x in S.lists]
    fields = [Place("field", x) for x in S.bags]
    return R.choice(variables * 2 + fields * 2 + [Place("element", "rows", k) for k in (0, 1)])


def text():
    s = R.choice(S.texts + [x + ".name" for x in S.bags])
    if s.endswith(".name"):
        return s, lambda e: e[s[:-5]]["name"]
    return s, lambda e: e[s]


def pure():
    """A number that writes nothing."""
    r = R.random()
    if r < .4:
        k = R.randrange(9)
        return str(k), lambda e: k
    if r < .7:
        x = R.choice(S.ints)
        return f"({x} & 255)", lambda e: e[x] & 255
    p = place()
    return f"{p.text}.length()", lambda e: len(p.read(e))


def grower():
    """A number whose call writes one of the variables."""
    a, by_of = pure()
    r = R.random()
    if r < .55:
        p = place()

        def go(e):
            by = by_of(e)
            p.write(e, grown(p.read(e), by))
            return len(p.read(e))
        return f"grow(&mutable {p.text}, {a})", go
    if r < .75:
        name = R.choice(S.bags)

        def go(e):
            by = by_of(e)
            bag = e[name]
            bag["xs"] = bag["xs"] + [by & 1023]
            bag["name"] += "!"
            bag["n"] += 1
            return len(bag["xs"]) + bag["n"]
        return f"{name}.bump({a})", go
    s = R.choice(S.texts + [x + ".name" for x in S.bags])

    def go(e):
        add = "ab" if by_of(e) % 2 == 0 else "c"
        if s.endswith(".name"):
            e[s[:-5]]["name"] += add
            return len(e[s[:-5]]["name"])
        e[s] += add
        return len(e[s])
    return f"wide(&mutable {s}, {a})", go


def array(depth):
    r = R.random()
    if depth <= 0 or r < .3:
        p = place()
        return p.text, p.read
    if r < .4:
        a, f = array(depth - 1)
        return f"same({a})", f
    if r < .55:
        a, f = array(depth - 1)
        b, g = number(depth - 1)

        def go(e):
            xs = list(f(e))
            return xs + [g(e) & 1023]
        return f"keep({a}, {b})", go
    if r < .7:
        a, f = array(depth - 1)
        b, g = number(depth - 1)
        c, h = array(depth - 1)

        def go(e):
            first = list(f(e))
            by = g(e)
            second = list(h(e))
            return first if by % 2 == 0 else second
        return f"pick({a}, {b}, {c})", go
    if r < .78:
        a, f = number(depth - 1)
        b, g = number(depth - 1)
        return f"[{a}, {b}]", lambda e: [f(e), g(e)]
    if r < .86:
        p = place()
        a, f = number(depth - 1)

        def go(e):
            xs = list(p.read(e))
            f(e)
            return xs[0:1]
        return f"{p.text}[0 ..< ({a} & 0) + 1]", go
    if r < .93:
        a, f = pure()
        b, g = array(depth - 1)
        c, h = array(depth - 1)
        return f"(if {a} % 2 == 0 then {b} else {c})", lambda e: g(e) if f(e) % 2 == 0 else h(e)
    a, f = array(depth - 1)
    b, g = number(depth - 1)
    c, h = array(depth - 1)

    def go(e):
        xs = list(f(e))
        return xs if g(e) % 2 == 0 else h(e)
    return f"(maybe({a}, {b}) ?? {c})", go


def number(depth):
    r = R.random()
    if depth <= 0 or r < .12:
        return pure()
    if r < .3:
        return grower()
    if r < .4:
        a, f = array(depth - 1)
        return f"dig({a})", lambda e: dig(f(e))
    if r < .52:
        a, f = array(depth - 1)
        b, g = number(depth - 1)
        c, h = array(depth - 1)

        def go(e):
            first = list(f(e))
            by = g(e)
            return (dig(first) * 3 + by * 5 + dig(h(e))) & 65535
        return f"two({a}, {b}, {c})", go
    if r < .6:
        a, f = array(depth - 1)
        b, g = pure()
        p = place()

        def go(e):
            first = list(f(e))
            by = g(e)
            p.write(e, grown(p.read(e), by))
            return (dig(first) * 3 + dig(p.read(e))) & 65535
        return f"beside({a}, &mutable {p.text}, {b})", go
    if r < .68:
        name = R.choice(S.bags)
        a, f = number(depth - 1)
        through = R.random() < .4

        def go(e):
            bag = copy.deepcopy(e[name])
            by = f(e)
            return (bag_sum(bag) * 3 + by) & 65535
        return f"weigh(same_bag({name}), {a})" if through else f"weigh({name}, {a})", go
    if r < .74:
        a, f = text()
        b, g = number(depth - 1)

        def go(e):
            s = f(e)
            return (len(s) * 100 + g(e)) & 65535
        return f"glue({a}, {b})", go
    if r < .8:
        a, f = array(depth - 1)
        b, g = array(depth - 1)

        def go(e):
            first = list(f(e))
            return 1 if first == list(g(e)) else 2
        return f"(if {a} == {b} then 1 else 2)", go
    if r < .86:
        p = place()
        a, f = number(depth - 1)

        def go(e):
            xs = list(p.read(e))
            f(e)
            return xs[0]
        return f"{p.text}[{a} & 0]", go
    if r < .92:
        name = R.choice(S.bags)
        more = R.choice([name, R.choice(S.bags)])
        s, h = text()
        a, f = pure()

        def go(e):
            given = list(e[more]["xs"])
            named = h(e)
            by = f(e)
            bag = e[name]
            bag["xs"] = grown(bag["xs"], by)
            bag["name"] += "?"
            return (dig(given) * 3 + len(named) + dig(bag["xs"])) & 65535
        return f"{name}.take({more}.xs, {s}, {a})", go
    if r < .96:
        captured = R.choice(S.lists)
        written = R.choice(S.lists)
        a, f = pure()

        def go(e):
            held = list(e[captured])
            by = f(e)
            e[written] = e[written] + [by & 1023]
            return (dig(held) * 3 + dig(e[written])) & 65535
        return f"apply(function() int {{ return dig({captured}) }}, &mutable {written}, {a})", go
    a, f = text()
    b, g = text()
    c, h = number(depth - 1)

    def go(e):
        first = f(e)
        second = g(e)
        return len(first + second + str(h(e)))
    return f'({a} + {b} + "{{{c}}}").length()', go


def mixed(a, f):
    return f"t = mix(t, {a})", lambda e: mix(e, f(e))


def indented(lines):
    return ["    " + line for line in lines]


def block(depth, loop, size):
    """Statements in a scope of their own, those of its `defer`s run last to first however it ends."""
    global S
    outer = copy.copy(S)
    S.lists, S.bags, S.texts, S.ints = list(S.lists), list(S.bags), list(S.texts), list(S.ints)
    lines, does = [], []
    for _ in range(size):
        more, go, deferred = statement(depth, loop)
        lines += more
        does.append((go, deferred))
    outer.next = S.next
    S = outer

    def run(e):
        waiting = []
        try:
            for go, deferred in does:
                if deferred:
                    waiting.append(go)
                else:
                    go(e)
        finally:
            for go in reversed(waiting):
                go(e)
    return lines, run


def statement(depth, loop):
    """A statement's lines, what it does, and whether that waits for its block's end."""
    r = R.random()
    if r < .16:
        line, go = mixed(*number(2))
        return [line], go, False
    if r < .3:
        p = place()
        a, f = array(2)
        return [f"{p.text} = {a}"], lambda e: p.write(e, list(f(e))), False
    if r < .38:
        p = place()
        a, f = pure()
        return [f"{p.text}.push({a} & 1023)"], lambda e: p.write(e, list(p.read(e)) + [f(e) & 1023]), False
    if r < .5:
        v = S.new("v")
        a, f = array(2)
        S.lists.append(v)

        def go(e):
            e[v] = list(f(e))
            mix(e, len(e[v]))
        return [f"{v} := {a}", f"t = mix(t, {v}.length())"], go, False
    if r < .55:
        v = S.new("w")
        name = R.choice(S.bags)
        S.bags.append(v)

        def go(e):
            e[v] = copy.deepcopy(e[name])
            mix(e, e[v]["n"])
        return [f"{v} := {name}", f"t = mix(t, {v}.n)"], go, False
    if r < .6:
        s = R.choice(S.texts)
        a, f = text()
        b, g = text()

        def go(e):
            made = f(e) + g(e)
            e[s] = made if len(made) < 200 else "z"
        return [f"{s} = {a} + {b}", f'if {s}.length() >= 200 {{ {s} = "z" }}'], go, False
    if r < .64:
        x, y = R.sample(S.lists, 2)
        a, f = array(1)
        b, g = array(1)

        def go(e):
            first = list(f(e))
            e[x], e[y] = list(g(e)), first
        return [f"{x}, {y} = swap({a}, {b})"], go, False
    if r < .68:
        x, y = R.choice(S.bags), R.choice(S.bags)
        if x != y:
            return [f"{x} = {y}"], lambda e: e.__setitem__(x, copy.deepcopy(e[y])), False
    if depth <= 0 or r < .7:
        line, go = mixed(*number(1))
        return [line], go, False
    if r < .8:
        a, f = pure()
        k = R.choice([2, 3])
        y, g = block(depth - 1, loop, R.randint(1, 3))
        n, h = block(depth - 1, loop, R.randint(0, 3)) if R.random() < .7 else ([], None)

        def go(e):
            if f(e) % k == 0:
                g(e)
            elif h:
                h(e)
        return [f"if {a} % {k} == 0 {{"] + indented(y) + (["} else {"] + indented(n) if n else []) + ["}"], go, False
    if r < .87:
        i = S.new("i")
        turns = R.randint(2, 4)
        S.ints.append(i)
        y, g = block(depth - 1, True, R.randint(1, 4))
        S.ints.remove(i)

        def go(e):
            for turn in range(turns):
                e[i] = turn
                try:
                    g(e)
                except Break:
                    break
                except Continue:
                    continue
        return [f"for {i} in 0 ..< {turns} {{"] + indented(y) + ["}"], go, False
    if r < .9:
        v = S.new("m")
        a, f = array(1)
        b, g = pure()
        held = S.lists
        S.lists = held + [v]
        y, h = block(depth - 1, loop, R.randint(1, 3))
        S.lists = held
        z, o = block(depth - 1, loop, R.randint(1, 2))

        def go(e):
            xs = list(f(e))
            if g(e) % 2 == 0:
                e[v] = xs
                mix(e, len(xs))
                h(e)
            else:
                o(e)
        return ([f"if {v}_got := maybe({a}, {b}) {{", f"    {v} := {v}_got", f"    t = mix(t, {v}.length())"] + indented(y) + ["} else {"] + indented(z) + ["}"]), go, False
    if r < .94:
        k, v, w, s = S.new("k"), S.new("x"), S.new("y"), S.new("z")
        a, f = array(1)
        c, g = text()
        b, h = pure()
        many, does_many = block(depth - 1, loop, R.randint(0, 2))
        texts, does_text = block(depth - 1, loop, R.randint(0, 2))
        rest, does_rest = block(depth - 1, loop, 1)

        def go(e):
            xs = list(f(e))
            said = g(e)
            by = h(e)
            if by % 3 == 0:
                mix(e, (dig(xs) * 3 + 3 * 5 + dig(xs)) & 65535)
                mix(e, by)
                does_many(e)
            elif by % 3 == 1:
                mix(e, (len(said) * 100 + 3) & 65535)
                does_text(e)
            else:
                does_rest(e)
        lines = [f"{k} := wrapped({a}, {c}, {b})", f"match {k} {{"]
        lines += [f"    .many({v}, {w}) => {{", f"        t = mix(t, two({v}, drop(&mutable {k}), {v}))", f"        t = mix(t, {w})"] + indented(indented(many)) + ["    }"]
        lines += [f"    .text({s}) => {{", f"        t = mix(t, glue({s}, drop(&mutable {k})))"] + indented(indented(texts)) + ["    }"]
        lines += ["    .nothing => {"] + indented(indented(rest)) + ["    }", "}"]
        return lines, go, False
    if r < .96:
        line, go = mixed(*grower())
        return ["defer {", "    " + line, "}"], go, True
    a, f = pure()
    k = R.choice([2, 3, 5])
    how = R.choice(["return t"] + (["break", "continue"] * 2 if loop else []))

    def go(e):
        if f(e) % k == 1:
            raise {"return t": Return, "break": Break, "continue": Continue}[how](e["t"])
    return [f"if {a} % {k} == 1 {{ {how} }}"], go, False


def drawn():
    """A function of one number, its lines after its head, and what it gives for 3."""
    global S
    S = Scope()
    lines, go = block(4, False, R.randint(4, 9))
    e = {"n": 3, "t": 7, "a": [1, 2, 3], "b": [4], "c": [5, 6], "p": {"xs": [7, 8], "name": "pp", "n": 1}, "q": {"xs": [9], "name": "q", "n": 2}, "s": "st", "u": "uvw", "rows": [[10, 11], [12]]}
    try:
        go(e)
    except Return as gave:
        given = gave.args[0]
    else:
        for value in (dig(e["a"]), dig(e["b"]), dig(e["c"]), bag_sum(e["p"]), bag_sum(e["q"]), len(e["s"]), len(e["u"]), dig(e["rows"][0]), dig(e["rows"][1])):
            mix(e, value)
        given = e["t"]
    body = BEGINS + "    {\n" + "\n".join(indented(indented(lines))) + "\n    }\n" + "".join(f"    t = mix(t, {x})\n" for x in READ_LAST) + "    return t\n"
    return body, given


def programs(seed):
    R.seed(seed)
    made = []
    for index in range(DRAWN):
        body, given = drawn()
        program = program_t(f"drawn-{index}", f"{HEAD}drawn :: function(n int) int {{\n{body}}}\n\nmain :: function() int {{\n    return drawn(3)\n}}\n", given)
        made.append(program)
        if index % 4 == 0:
            made.append(called_for_a_constant(program))
    return made
