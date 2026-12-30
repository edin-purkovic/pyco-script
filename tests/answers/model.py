"""tests/answers/model.py: drawn functions against a model of 03, 04, 09, 11 and 13 to 16 written from the chapters,
apart from the compiler and from steps.py's own model, for what that one leaves out: every integer type and compound
operator, `++`, a distinct type and its method, interface values (copied, replaced, stepped), constrained generics and
the methods of a generic struct checked once and run at each type, ivec3's parts and swizzles, `while` with labels, `&`
loops, sorting, matches of ranges. Each case is a function over one state, run in a body and as a constant (18), and
compares every place with what the model left. A program of 15 cases gives 0, or a bit for each that is wrong, the
constants' 15 above the bodies'. One that traps in the model is drawn again; model_traps.py holds those.

Written by the compiler's second reader from the specification, apart from its author's sets."""
import copy
import random
import re
from program import program_t

COUNT = 200
SEEDED = True
CASES = 15
R = random.Random()
# Only cases that trap in the model are kept: model_traps.py's.
TRAPS = False
TYPES = {"int8": (8, 1), "uint8": (8, 0), "int16": (16, 1), "uint16": (16, 0), "int": (32, 1), "uint32": (32, 0), "int64": (64, 1), "uint64": (64, 0)}


class Trap(Exception):
    pass


class Break(Exception):
    pass


class Continue(Exception):
    pass


class Return(Exception):
    pass


class Long(Exception):
    pass


def low(t):
    w, s = TYPES[t]
    return -(1 << (w - 1)) if s else 0


def high(t):
    w, s = TYPES[t]
    return (1 << (w - 1)) - 1 if s else (1 << w) - 1


def fits(t, v):
    if not low(t) <= v <= high(t):
        raise Trap("integer_overflow")
    return v


def wrap(t, v):
    w, s = TYPES[t]
    v &= (1 << w) - 1
    return v - (1 << w) if s and v >> (w - 1) else v


def divide(t, a, b):
    if b == 0:
        raise Trap("division_by_zero")
    q = abs(a) // abs(b)
    return fits(t, -q if (a < 0) != (b < 0) else q)


def rest(t, a, b):
    if b == 0:
        raise Trap("division_by_zero")
    r = abs(a) % abs(b)
    return -r if a < 0 else r


def shift(t, a, n, left):
    if not 0 <= n < TYPES[t][0]:
        raise Trap("shift_out_of_range")
    return wrap(t, a << n) if left else a >> n


OPS = {
    "+": lambda t, a, b: fits(t, a + b),
    "-": lambda t, a, b: fits(t, a - b),
    "*": lambda t, a, b: fits(t, a * b),
    "/": divide,
    "%": rest,
    "&": lambda t, a, b: wrap(t, a & b),
    "|": lambda t, a, b: wrap(t, a | b),
    "^": lambda t, a, b: wrap(t, a ^ b),
    "<<": lambda t, a, b: shift(t, a, b, True),
    ">>": lambda t, a, b: shift(t, a, b, False),
}


def at(l, i):
    if not 0 <= i < len(l):
        raise Trap("index_out_of_bounds")
    return i


def self_test():
    """What `Case.typed` says of operands written out by hand; the faults found (answers.py --self-test)."""
    case = Case.__new__(Case)
    case.p = "s."
    waits = ["(if (s.v == s.v) then -5 else 2)", "(if (if s.i > 1 then true else false) then 1 else 2)", "((if (s.i == s.i) then -5 else 2) << (s.i & 7))",
             "(((if n1 > 2 then 1 else 2) >> 3) + 1)", "(match s.i {\n1 => 2\n_ => 3\n})", "(1 << (s.l[(s.i & 1)] & 7))", "(if (s.i << 2) > 3 then 1 else (2 << (n1 & 7)))"]
    has = ["s.i", "(s.i << 2)", "(s.i + (if n1 > 1 then -5 else 2))", "(if n1 > 1 then -5 else s.i)", "((if n1 > 1 then 1 else 2) + n2)", "(match n1 {\n1 => 2\n_ => s.j\n})",
           "((1 << (n1 & 7)) + s.l[(s.i & 1)])", "(if (s.i << 2) > 3 then (n1 >> (s.i & 7)) else 2)"]
    return [f"typed({a!r}) is {case.typed(a)}" for a in waits + has if case.typed(a) != (a in has)]


class Case:
    """One case: its integer type, whether its code stands in a generic's method, and what the text calls the state."""
    def __init__(self):
        self.t = R.choice(list(TYPES))
        self.way = R.choice(["generic", "generic", "parameter", "parameter", "local", "this", "element"])
        self.generic = self.way == "generic"
        self.T = "T" if self.generic else self.t
        self.p = {"generic": "this.", "this": "this.", "parameter": "s.", "local": "s.", "element": "s[1]."}[self.way]
        self.names = 0
        self.labels = 0
        self.steps = 0
    def lit(self, t, v=None):
        name = self.T if t == "T" else t
        kind = self.t if t == "T" else "int" if t in ("int", "meters") else t
        if v is None:
            v = R.choice([0, 1, 2, 3, 7, R.randint(0, 100), R.randint(0, 100)] + ([] if t == "T" and self.generic else [-1, -5, high(kind), low(kind), high(kind) - 1] if low(kind) < 0 else [high(kind), high(kind) - 1]))
        if t == "T" and self.generic:
            v = max(0, min(100, v))
        if low(kind) > v:
            v = 0
        return (str(v) if name == "int" else f"{name}({v})"), v
    def scalars(self, t, c, write=False):
        """The places of a type: (text, read, write, root)."""
        out = []
        def field(f):
            return (self.p + f, lambda s, f=f: s[f], lambda s, v, f=f: s.__setitem__(f, v), f)
        for f in {"T": ["x", "y"], "int": ["i", "j"], "meters": ["d"], "ivec3": ["v"]}[t]:
            out.append(field(f))
        if t == "int":
            for k, letters in enumerate(("x", "y", "z")):
                out.append((f"{self.p}v.{letters}", lambda s, k=k: s["v"][k], lambda s, v, k=k: s.__setitem__("v", s["v"][:k] + (v,) + s["v"][k + 1:]), "v"))
        for name, kind, writable in c["locals"]:
            if kind == t and (writable or not write):
                out.append((name, lambda s, n=name: s[n], lambda s, v, n=name: s.__setitem__(n, v), name))
        bad = c["forbid"] | (c["nowrite"] if write else set())
        return [o for o in out if o[3] not in bad]
    def index(self, c, d):
        """An index of the list: small, or a constant, or a call that writes."""
        r = R.random()
        if r < .5:
            v = R.randint(0, 2)
            return str(v), lambda s: v
        e, f = self.exp("int", c, d - 1)
        return f"(({e} & 1))" if R.random() < .3 else f"({e} & 1)", lambda s: f(s) & 1
    def element(self, c, d):
        i, f = self.index(c, d)
        return f"{self.p}l[{i}]", f
    def exp(self, t, c, d):
        """(text, value) of a type, evaluated left to right."""
        self.steps += 1
        if self.steps > 160:
            raise Long()
        if t == "bool":
            return self.condition(c, d)
        n = self.t if t == "T" else "int"
        places = self.scalars(t, c)
        if d <= 0 or R.random() < .22:
            if places and (R.random() < .75 or t == "ivec3"):
                p = R.choice(places)
                return p[0], p[1]
            if t == "ivec3":
                a = [R.randint(-9, 9) for _ in range(3)]
                return f"ivec3({a[0]}, {a[1]}, {a[2]})", lambda s: tuple(a)
            text, v = self.lit(t)
            return text, lambda s: v
        kinds = ["operator"] * 4 + ["ternary", "turn", "turn", "parenthesized", "match"]
        if t == "T":
            kinds += ["element", "element", "larger", "bits", "minimum", "pop", "last", "reversed"] + ([] if self.generic else ["convert", "convert", "wrapping"])
        if t == "int":
            kinds += ["step", "step", "level", "held", "twice", "length", "replace", "wrapping", "index_of", "tag"] + ([] if self.generic else ["from T"])
        if t == "meters":
            kinds = ["operator"] * 3 + ["ternary", "turn", "of int", "grow", "parenthesized"]
        if t == "ivec3":
            kinds = ["operator"] * 3 + ["ternary", "swizzle", "swizzle", "made", "turn", "parenthesized"]
        k = R.choice(kinds)
        e = lambda t, c = c: self.exp(t, c, d - 1)
        without = lambda *roots: dict(c, nowrite=c["nowrite"] | set(roots))
        usable = lambda *f: not (set(f) & c["forbid"])
        writable = lambda *f: usable(*f) and not (set(f) & c["nowrite"])
        if k == "parenthesized":
            a, f = e(t)
            return f"({a})", f
        if k == "ternary":
            q, h = e("bool")
            a, f = e(t)
            b, g = e(t)
            return f"(if {q} then {a} else {b})", lambda s: f(s) if h(s) else g(s)
        if k == "match" and t in ("T", "int") and not (t == "T" and self.generic):
            a, f = e("int")
            m = sorted(R.sample(range(-20, 60), 3))
            xs = [e(t) for _ in range(4)]
            cut = [lambda v: v < m[0], lambda v: v == m[1], lambda v: m[1] < v <= m[2]]
            lines = "\n".join([f"{low('int')} ..< {m[0]} => {xs[0][0]}", f"{m[1]} => {xs[1][0]}", f"{m[1] + 1} ..= {m[2]} => {xs[2][0]}", f"_ => {xs[3][0]}"])
            def matched(s):
                v = f(s)
                for q, x in zip(cut, xs):
                    if q(v):
                        return x[1](s)
                return xs[3][1](s)
            return f"(match {a} {{\n{lines}\n}})", matched
        if k == "turn":
            w = self.scalars(t, c, True)
            w = [x for x in w if "." not in x[0].replace(self.p, "", 1)] or None
            if w:
                a, f = e(t)
                p = R.choice(w)
                def turned(s):
                    v = f(s)
                    old = p[1](s)
                    p[2](s, v)
                    return old
                return f"turn({a}, &mutable {p[0]})", turned
        if k == "element" and usable("l"):
            i, f = self.index(c, d)
            def read(s):
                l = s["l"][:]
                return l[at(l, f(s))]
            return f"{self.p}l[{i}]", read
        if k == "larger":
            a, f = e(t)
            b, g = e(t)
            return f"larger({a}, {b})", lambda s: max(f(s), g(s))
        if k == "minimum":
            a, f = e(t)
            b, g = e(t)
            w = R.choice(["min", "max"])
            return f"{w}({a}, {b})", lambda s: (min if w == "min" else max)(f(s), g(s))
        if k == "bits" :
            a, f = e(t)
            return f"(~{a})", lambda s: wrap(n, ~f(s))
        if k == "pop" and writable("l"):
            def popped(s):
                if not s["l"]:
                    raise Trap("array_empty")  # 09, `pop()`
                return s["l"].pop()
            return f"{self.p}l.pop()", popped
        if k == "last" and usable("l"):
            a, f = e(t)
            return f"({self.p}l.last() ?? {a})", lambda s: s["l"][-1] if s["l"] else f(s)
        if k == "reversed" and usable("l"):
            i, f = self.index(c, d)
            def reversed_(s):
                l = s["l"][::-1]
                return l[at(l, f(s))]
            return f"{self.p}l.reversed()[{i}]", reversed_
        if k == "wrapping":
            a, f = e(t)
            b, g = e(t)
            w, h = R.choice([("add", lambda a, b: a + b), ("sub", lambda a, b: a - b), ("mul", lambda a, b: a * b)])
            return f"wrapping_{w}({a}, {b})", lambda s: wrap(n, h(f(s), g(s)))
        if k == "convert":
            how = R.choice(["wrapping", "saturating", "plain", "checked"])
            a, f = self.moving("int", c, d - 1)
            if how == "wrapping":
                return f"wrapping_convert[{self.T}]({a})", lambda s: wrap(n, f(s))
            if how == "saturating":
                return f"saturating_convert[{self.T}]({a})", lambda s: max(low(n), min(high(n), f(s)))
            if how == "checked":
                b, g = e(t)
                def checked(s):
                    v = f(s)
                    return v if low(n) <= v <= high(n) else g(s)
                return f"(checked_convert[{self.T}]({a}) ?? {b})", checked
            def plain(s):
                v = f(s)
                if not low(n) <= v <= high(n):
                    raise Trap("conversion_out_of_range")
                return v
            return (f"{self.T}({a if self.typed(a) else f'int({a})'})", plain) if n != "int" else (a, f)
        if k == "from T" and n == "int" and self.t != "int":
            a, f = self.moving("T", c, d - 1)
            return f"wrapping_convert[int]({a})", lambda s: wrap("int", f(s))
        if k == "of int":
            a, f = self.moving("int", c, d - 1)
            return f"meters({a})", f
        if k == "grow" and writable("d"):
            a, f = e("int", without("d"))
            def grown(s):
                v = f(s)
                old = s["d"]
                s["d"] = wrap("int", old + v)
                return old
            return f"{self.p}d.grow({a})", grown
        if k == "swizzle":
            a, f = e(t)
            m = [R.randint(0, 2) for _ in range(3)]
            a = a if re.fullmatch(r"[\w.\[\]]+", a) else f"({a})"
            return f"{a}." + "".join("xyz"[x] for x in m), lambda s: tuple(f(s)[x] for x in m) if False else (lambda v: tuple(v[x] for x in m))(f(s))
        if k == "made":
            xs = [self.exp("int", c, d - 1) for _ in range(3)]
            return "ivec3(" + ", ".join(x[0] for x in xs) + ")", lambda s: tuple(x[1](s) for x in xs)
        if k == "step":
            f_ = R.choice("hgc")
            if writable(f_):
                a, f = e("int", without(f_))
                return f"{self.p}{f_}.step({a})", lambda s: stepped(s, f_, f(s))
        if k == "level":
            f_ = R.choice("hgc")
            if usable(f_):
                return f"{self.p}{f_}.level()", lambda s: s[f_][1]
        if k == "tag":
            f_ = R.choice("hgc")
            if usable(f_):
                return f"tag_of({self.p}{f_})", lambda s: s[f_][0] * 7 % 100 + (s[f_][1] & 1)
        if k == "held":
            # by value: the callee's own copy steps, the caller's stays
            f_ = R.choice("hg")
            if usable(f_):
                a, f = e("int")
                def ahead(s):
                    h = s[f_]
                    return step(h, f(s))[0][1]
                return f"ahead({self.p}{f_}, {a})", ahead
        if k == "twice":
            f_ = R.choice("hgc")
            if writable(f_):
                a, f = e("int")
                def twice(s):
                    v = f(s)
                    first = stepped(s, f_, v)
                    return wrap("int", first - stepped(s, f_, wrap("int", v + 1)))
                return f"twice({a}, &mutable {self.p}{f_})", twice
        if k == "replace":
            f_, o = R.choice(["hg", "gh"])
            if writable(f_) and usable(o):
                how = R.choice(["counter", "doubler", "other", "concrete"])
                a, f = e("int")
                def replaced(s):
                    new = (1, f(s)) if how == "counter" else (2, f(s)) if how == "doubler" else s[o] if how == "other" else s["c"]
                    old = s[f_][1]
                    s[f_] = new
                    return old
                if how != "concrete" or usable("c"):
                    return (
                        f"replace({'counter { .at = ' + a + ' }' if how == 'counter' else 'doubler { .at = ' + a + ' }' if how == 'doubler' else self.p + (o if how == 'other' else 'c')}, &mutable {self.p}{f_})",
                        replaced,
                    )
        if k == "length" and usable("l"):
            return f"{self.p}l.length()", lambda s: len(s["l"])
        if k == "index_of" and usable("l"):
            # the receiver is held by reference: 11 refuses a write to the list in the argument (E0511)
            a, f = e("T", without("l"))
            def found(s):
                l = s["l"][:]
                v = f(s)
                return l.index(v) if v in l else -1
            return f"({self.p}l.index_of({a}) ?? -1)", found
        # an operator
        if t == "ivec3":
            if R.random() < .3:
                w = R.choice("+-")
                a, f = e(t)
                b, g = e(t)
                return f"({a} {w} {b})", lambda s: (lambda p, q: tuple(OPS[w]("int", x, y) for x, y in zip(p, q)))(f(s), g(s))
            w = R.choice("*%/")
            a, f = e(t)
            b, g = self.moving("int", c, d - 1)
            if w != "*":
                b, g = f"({b} | 1)", (lambda g: lambda s: g(s) | 1)(g)
            return f"({a} {w} {b})", lambda s: (lambda p, q: tuple(OPS[w]("int", x, q) for x in p))(f(s), g(s))
        w = R.choice(list(OPS))
        a, f = self.moving(t, c, d - 1)
        if w in ("<<", ">>"):
            v = R.randint(0, 7)
            if R.random() < .5:
                return f"({a} {w} {v})", lambda s: OPS[w](n, f(s), v)
            b, g = self.moving(t if t == "meters" or (t == "T" and self.generic) else "int", c, d - 1)
            return f"({a} {w} ({b} & 7))", lambda s: OPS[w](n, f(s), g(s) & 7)
        b, g = self.moving(t, c, d - 1) if w in "/%" else e(t)
        return f"({a} {w} {b})", lambda s: OPS[w](n, f(s), g(s))
    def moves(self, a):
        return re.search(re.escape(self.p) + r"|\bn\d", a) is not None
    def typed(self, a):
        """Whether an int has its type from what moves outside a choice's condition and a shift's count. One that hasn't
        waits for its type, and a conversion reaches its arms (03), where a constant that doesn't fit is an error (AQ795)."""
        kept, at = "", 0
        while at < len(a):
            if a[at:at + 4] in (" << ", " >> "):
                at, depth = at + 4, 0
                while at < len(a) and (depth > 0 or a[at] not in ") "):
                    depth += (a[at] in "([") - (a[at] in ")]")
                    at += 1
                continue
            kept += a[at]
            at += 1
        depth, rest = 0, ""
        for word in re.split(r"\b(if|then)\b", kept):
            depth += {"if": 1, "then": -1}.get(word, 0)
            rest += "" if depth else word
        return self.moves(re.sub(r"\bmatch [^{]*\{", "", rest))
    def moving(self, t, c, d):
        """An expression that is no constant, so nothing of it is folded, or refused by its value."""
        for _ in range(12):
            a, f = self.exp(t, c, d)
            if self.moves(a):
                return a, f
        p = self.scalars(t, c)
        if not p:
            raise Long()
        return p[0][0], p[0][1]
    def condition(self, c, d):
        k = R.random()
        if d > 0 and k < .3:
            a, f = self.condition(c, d - 1)
            b, g = self.condition(c, d - 1)
            w = R.choice(["&&", "||"])
            return f"({a} {w} {b})", (lambda s: f(s) and g(s)) if w == "&&" else (lambda s: f(s) or g(s))
        if d > 0 and k < .4:
            a, f = self.condition(c, d - 1)
            return f"!{a}" if a[0] == "(" else f"!({a})", lambda s: not f(s)
        t = R.choice(["T", "T", "int", "int", "meters", "ivec3"])
        w = R.choice(["==", "!="] if t == "ivec3" else ["==", "!=", "<", "<=", ">", ">="])
        a, f = self.moving(t, c, d - 1)
        b, g = self.exp(t, c, d - 1)
        return (
            f"({a} {w} {b})",
            lambda s: {"==": lambda x, y: x == y, "!=": lambda x, y: x != y, "<": lambda x, y: x < y, "<=": lambda x, y: x <= y, ">": lambda x, y: x > y, ">=": lambda x, y: x >= y}[w](f(s), g(s)),
        )
    def target(self, t, c, d):
        """A place assigned: (text, prepare(s) -> parts, read(s, parts), write(s, parts, v)); its index is evaluated once, first; its bounds are asked where it is read, if it is, and at the write (04)."""
        if t == "T" and R.random() < .4 and "l" not in c["forbid"] | c["nowrite"]:
            text, f = self.element(c, d)
            def write(s, i, v):
                s["l"][at(s["l"], i)] = v
            return text, f, lambda s, i: s["l"][at(s["l"], i)], write
        w = self.scalars(t, c, True)
        if not w:
            return None
        p = R.choice(w)
        return p[0], lambda s: None, lambda s, _: p[1](s), lambda s, _, v: p[2](s, v)
    def statement(self, c, d, pad):
        k = R.choice(["assign", "assign", "compound", "compound", "compound", "count", "several", "declare", "declare", "if", "if", "while", "range", "each", "read", "write", "list", "list", "sort", "swizzle", "swizzle", "held", "held", "return", "jump", "call"])
        e = lambda t, c = c, x = 2: self.exp(t, c, x)
        usable = lambda *f: not (set(f) & c["forbid"])
        writable = lambda *f: usable(*f) and not (set(f) & c["nowrite"])
        again = lambda: self.statement(c, d, pad)
        if k == "assign":
            t = R.choice(["T", "T", "int", "meters", "ivec3"])
            p = self.target(t, c, 2)
            if not p:
                return again()
            a, f = e(t)
            def run(s):
                i = p[1](s)
                p[3](s, i, f(s))
            return f"{pad}{p[0]} = {a}\n", run
        if k == "compound":
            t = R.choice(["T", "T", "T", "int", "meters", "ivec3"])
            n = self.t if t == "T" else "int"
            w = R.choice(list("+-") if t == "ivec3" else list(OPS))
            p = self.target(t, c, 2)
            if not p:
                return again()
            if w in ("<<", ">>"):
                b, g = self.moving(t if t == "meters" or (t == "T" and self.generic) else "int", c, 1)
                a, f = f"{b} & 7", (lambda g: lambda s: g(s) & 7)(g)
            else:
                a, f = self.moving(t, c, 2) if w in "/%" else e(t)
            def run(s):
                i = p[1](s)
                old = p[2](s, i)
                v = f(s)
                p[3](s, i, tuple(OPS[w]("int", x, y) for x, y in zip(old, v)) if t == "ivec3" else OPS[w](n, old, v))
            return f"{pad}{p[0]} {w}= {a}\n", run
        if k == "count":
            t = R.choice(["T", "int"])
            p = self.target(t, c, 1)
            w = R.choice(["+", "-"])
            if not p:
                return again()
            def run(s):
                i = p[1](s)
                p[3](s, i, OPS[w](self.t if t == "T" else "int", p[2](s, i), 1))
            return f"{pad}{p[0]}{w}{w}\n", run
        if k == "several":
            # the targets' parts, then the values, then the writes, each left to right
            ts = [R.choice(["T", "int", "meters"]) for _ in range(2)]
            ps = [self.target(t, c, 1) for t in ts]
            if not all(ps):
                return again()
            vs = [e(t, x=1) for t in ts]
            def run(s):
                parts = [p[1](s) for p in ps]
                values = [v[1](s) for v in vs]
                for p, i, v in zip(ps, parts, values):
                    p[3](s, i, v)
            return f"{pad}{ps[0][0]}, {ps[1][0]} = {vs[0][0]}, {vs[1][0]}\n", run
        if k == "declare":
            t = R.choice(["T", "int", "meters", "ivec3"])
            a, f = self.moving(t, c, 2)
            self.names += 1
            name = f"n{self.names}"
            c["locals"].append((name, t, True))
            def run(s):
                s[name] = f(s)
            return f"{pad}{name} := {a}\n", run
        if k == "if":
            q, h = self.condition(c, 2)
            body, run = self.block(c, d - 1, pad)
            other = self.block(c, d - 1, pad) if R.random() < .5 else None
            def branch(s):
                if h(s):
                    run(s)
                elif other:
                    other[1](s)
            return f"{pad}if {q} {{\n{body}{pad}}}" + (f" else {{\n{other[0]}{pad}}}" if other else "") + "\n", branch
        if k in ("while", "range", "each", "read", "write") and d > 0:
            self.labels += 1
            label = f"loop_{self.labels}"
            inner = dict(c, locals=list(c["locals"]), loops=c["loops"] + [label])
            self.names += 1
            name = f"n{self.names}"
            head = before = ""
            turns = None
            limit = 0
            if k == "while":
                q, h = self.condition(c, 1)
                limit = R.randint(1, 4)
                before = f"{pad}{name} := 0\n"
                head = f"while {name} < {limit} && {q}"
                inner["locals"].append((name, "int", False))
            elif k == "range":
                a, z, by = R.randint(-3, 4), R.randint(-3, 6), R.choice([1, 1, 2, 3, -1, -2])
                shut = R.random() < .4
                head = f"for {name} in {a} {'..=' if shut else '..<'} {z}" + (f" by {by}" if by != 1 else "")
                turns = lambda s: list(range(a, z + (1 if by > 0 else -1) * shut, by))
                inner["locals"].append((name, "int", False))
                if by < 0 and not shut:
                    turns = lambda s: list(range(a, z, by))
            elif not usable("l") or (k == "write" and "l" in c["nowrite"]):
                return again()
            elif k == "each":
                self.names += 1
                at_ = f"n{self.names}"
                head = f"for {at_}, {name} in {self.p}l"
                inner["locals"] += [(at_, "int", False), (name, "T", False)]
                turns = lambda s: list(enumerate(s["l"]))
            else:
                head = f"for &{'mutable ' if k == 'write' else ''}{name} in {self.p}l"
                inner["forbid"] = c["forbid"] | {"l"}
                inner["locals"].append((name, "T", k == "write"))
            body, run = self.block(inner, d - 1, pad, count=name if k == "while" else None)
            named = re.search(rf"(break|continue) {label}\b", body)
            def turn(s):
                """One turn: whether the loop goes on."""
                try:
                    run(s)
                except Break as b:
                    if b.args[0] != label:
                        raise
                    return False
                except Continue as b:
                    if b.args[0] != label:
                        raise
                return True
            def loop(s):
                if k == "while":
                    s[name] = 0
                    while s[name] < limit and h(s):
                        s[name] += 1
                        if not turn(s):
                            break
                elif k == "range":
                    for v in turns(s):
                        s[name] = v
                        if not turn(s):
                            break
                elif k == "each":
                    for i, v in turns(s):
                        s[at_], s[name] = i, v
                        if not turn(s):
                            break
                else:
                    for i in range(len(s["l"])):
                        s[name] = s["l"][i]
                        try:
                            on = turn(s)
                        finally:
                            s["l"][i] = s[name]
                        if not on:
                            break
            return before + f"{pad}{label + ': ' if named else ''}{head} {{\n{body}{pad}}}\n", loop
        if k == "list" and writable("l"):
            w = R.choice(["push", "push", "insert", "remove", "swap", "assign", "clear"])
            inner = dict(c, nowrite=c["nowrite"] | {"l"})
            a, f = self.exp("T", inner, 2)
            i = R.randint(0, 2)
            j = R.randint(0, 2)
            if w == "push":
                return f"{pad}{self.p}l.push({a})\n", lambda s: s["l"].append(f(s))
            if w == "insert":
                def run(s):
                    v = f(s)
                    if i > len(s["l"]):
                        raise Trap("index_out_of_bounds")
                    s["l"].insert(i, v)
                return f"{pad}{self.p}l.insert({i}, {a})\n", run
            if w == "remove":
                return f"{pad}_ = {self.p}l.remove({i})\n", lambda s: s["l"].pop(at(s["l"], i))
            if w == "swap":
                def run(s):
                    l = s["l"]
                    at(l, i)
                    at(l, j)
                    l[i], l[j] = l[j], l[i]
                return f"{pad}{self.p}l.swap({i}, {j})\n", run
            if w == "clear" and R.random() < .3:
                return f"{pad}{self.p}l.clear()\n", lambda s: s["l"].clear()
            xs = [self.moving("T", c, 1) for _ in range(R.randint(2, 4))]
            return f"{pad}{self.p}l = [" + ", ".join(x[0] for x in xs) + "]\n", lambda s: s.__setitem__("l", [x[1](s) for x in xs])
        if k == "sort" and writable("l"):
            if R.random() < .5:
                return f"{pad}{self.p}l.sort()\n", lambda s: s["l"].sort()
            v = R.randint(1, 5)
            return (
                f"{pad}{self.p}l.sort_by(function(item {self.T}) {self.T} {{ return item % {self.lit('T', v)[0]} }})\n",
                lambda s: s["l"].sort(key=lambda x: rest(self.t, x, v)),
            )
        if k == "swizzle":
            w = [p for p in self.scalars("ivec3", c, True)]
            if not w:
                return again()
            p = R.choice(w)
            m = R.sample(range(3), 2)
            a, f = e("ivec3", x=1)
            take = [R.randint(0, 2) for _ in range(2)]
            op = R.choice(["=", "=", "+=", "-="])
            a = a if re.fullmatch(r"[\w.]+", a) else f"({a})"
            def run(s):
                old = p[1](s)
                v = f(s)
                new = list(p[1](s))
                for x, y in zip(m, take):
                    new[x] = v[y] if op == "=" else OPS[op[0]]("int", old[x], v[y])
                p[2](s, tuple(new))
            return f"{pad}{p[0]}." + "".join("xyz"[x] for x in m) + f" {op} {a}." + "".join("xyz"[x] for x in take) + "\n", run
        if k == "held":
            f_, o = R.choice(["hg", "gh"])
            if not writable(f_) or not usable(o):
                return again()
            how = R.choice(["other", "other", "new", "concrete"])
            if how == "concrete" and not usable("c"):
                return again()
            if how == "new":
                b = R.choice([1, 2])
                a, f = e("int")
                return f"{pad}{self.p}{f_} = {['counter', 'doubler'][b - 1]} {{ .at = {a} }}\n", lambda s: s.__setitem__(f_, (b, f(s)))
            r = o if how == "other" else "c"
            return f"{pad}{self.p}{f_} = {self.p}{r}\n", lambda s: s.__setitem__(f_, s[r])
        if k == "call":
            a, f = self.moving("int", c, 3)
            return (f"{pad}_ = {a}\n", f)
        if k == "jump" and c["loops"]:
            q, h = self.condition(c, 1)
            w = R.choice(["break", "continue"])
            mine = c["loops"][-1]
            label = R.choice(c["loops"])
            def run(s):
                if h(s):
                    raise (Break if w == "break" else Continue)(label)
            return f"{pad}if {q} {{\n{pad}    {w}{'' if label == mine else ' ' + label}\n{pad}}}\n", run
        if k == "return" and R.random() < .4 and not (self.way == "local" and "l" in c["forbid"]):
            q, h = self.condition(c, 1)
            def run(s):
                if h(s):
                    raise Return()
            return f"{pad}if {q} {{\n{pad}    return\n{pad}}}\n", run
        return again()
    def block(self, c, d, pad, count=None, most=3):
        c = dict(c, locals=list(c["locals"]))
        pad += "    "
        parts = [(f"{pad}{count} += 1\n", lambda s: None)] if count else []
        parts += [self.statement(c, d, pad) for _ in range(R.randint(1, most))]
        def run(s):
            for _, one in parts:
                s["#"] += 1
                if s["#"] > 4000:
                    raise Long()
                one(s)
        return "".join(p[0] for p in parts), run


def step(h, n):
    kind, v = h
    return ((1, wrap("int", v + n)), wrap("int", v + n)) if kind == 1 else ((2, wrap("int", v * 2 + n)), v)


def stepped(s, f, n):
    s[f], out = step(s[f], n)
    return out


HEAD = """stepper :: interface { step :: mutable function(n int) int, level :: function() int, tag :: function() int }

counter :: struct { at int }

counter.step :: mutable function(n int) int {
    this.at = wrapping_add(this.at, n)
    return this.at
}

counter.level :: function() int {
    return this.at
}

counter.tag :: function() int {
    return 7
}

doubler :: struct { at int }

doubler.step :: mutable function(n int) int {
    before := this.at
    this.at = wrapping_add(wrapping_mul(before, 2), n)
    return before
}

doubler.level :: function() int {
    return this.at
}

doubler.tag :: function() int {
    return 14
}

tag_of :: function[H: stepper](held H) int {
    return held.tag() + (held.level() & 1)
}

twice :: function[H: stepper](n int, &mutable held H) int {
    first := held.step(n)
    return wrapping_sub(first, held.step(wrapping_add(n, 1)))
}

ahead :: function(held stepper, n int) int {
    own := held
    _ = own.step(n)
    return own.level()
}

replace :: function(held stepper, &mutable place stepper) int {
    before := place.level()
    place = held
    return before
}

meters :: distinct int

meters.grow :: mutable function(n int) meters {
    before := this
    this = meters(wrapping_add(int(this), n))
    return before
}

larger :: function[T: ordered](a T, b T) T {
    return if a > b then a else b
}

turn :: function[T](value T, &mutable place T) T {
    before := place
    place = value
    return before
}

state[T] :: struct { x T, y T, l []T, i int, j int, d meters, v ivec3, h stepper, g stepper, c counter }

"""


def ahead_of(h, n):
    return step(h, n)[0][1]


def case(k):
    while True:
        one = Case()
        t = one.t
        v = lambda: R.choice([0, 1, 2, 5, R.randint(0, 100), R.randint(low(t), high(t))])
        w = lambda: R.randint(-60, 60)
        s = {
            "x": v(),
            "y": v(),
            "l": [v() for _ in range(R.randint(2, 4))],
            "i": w(),
            "j": w(),
            "d": w(),
            "v": (w(), w(), w()),
            "h": (R.choice([1, 2]), w()),
            "g": (R.choice([1, 2]), w()),
            "c": (1, w()),
            "#": 0,
        }
        began = copy.deepcopy(s)
        trap = None
        try:
            code, run = one.block({"locals": [], "forbid": set(), "nowrite": set(), "loops": []}, 3, "", most=7)
            try:
                run(s)
            except Return:
                pass
        except Trap as found:
            trap = found.args[0]
        except Long:
            continue
        if (trap is not None) != TRAPS or len(code) > 7000:
            continue
        break
    num = lambda v: str(v) if t == "int" else f"{t}({v})"
    held = lambda h: f"{'counter' if h[0] == 1 else 'doubler'} {{ .at = {h[1]} }}"
    made = f"state[{t}] {{ .x = {num(began['x'])}, .y = {num(began['y'])}, .l = [" + ", ".join(map(num, began["l"])) + f"], .i = {began['i']}, .j = {began['j']}, .d = meters({began['d']}), .v = ivec3{began['v']}, .h = {held(began['h'])}, .g = {held(began['g'])}, .c = {held(began['c'])} }}"
    asked = lambda p: " && ".join([f"{p}x == {num(s['x'])}", f"{p}y == {num(s['y'])}", f"{p}l == " + ("[" + ", ".join(map(num, s["l"])) + "]" if s["l"] else f"[]{t}{{}}"), f"{p}i == {s['i']}", f"{p}j == {s['j']}", f"{p}d == meters({s['d']})", f"{p}v == ivec3{s['v']}",
                                   f"{p}h.level() == {s['h'][1]}", f"{p}h.tag() == {7 * s['h'][0]}", f"{p}g.level() == {s['g'][1]}", f"{p}g.tag() == {7 * s['g'][0]}", f"{p}c.at == {s['c'][1]}"])
    q = "s[1]." if one.way == "element" else "s."
    if one.way == "generic":
        text = f"state[T].run_{k} :: mutable function() {{\n{code}}}\n\n"
        call = f"s.run_{k}()"
    elif one.way == "this":
        text = f"level_{k} :: state[{t}]\n\nrun_{k} :: function(&mutable s state[{t}]) {{\n{code.replace('this.', 's.')}}}\n\n"
        call = f"run_{k}(&mutable s)"
    elif one.way == "parameter":
        text = f"run_{k} :: function(&mutable s state[{t}]) {{\n{code}}}\n\n"
        call = f"run_{k}(&mutable s)"
    elif one.way == "element":
        text = f"run_{k} :: function(&mutable s []state[{t}]) {{\n{code}}}\n\n"
        call = f"run_{k}(&mutable s)"
    else:
        text = ""
        call = None
    first = f"    s := {'[' + made + ', ' + made + ']' if one.way == 'element' else made}\n"
    if call is None:
        text = f"run_{k} :: function() state[{t}] {{\n{first}{re.sub(r'(?m)^( *)return$', lambda m: m[1] + 'return s', code)}    return s\n}}\n\n"
        first = f"    s := run_{k}()\n"
        call = "_ = s.i"
    text += f"case_{k} :: function() bool {{\n{first}    {call}\n    return " + ("true" if TRAPS else asked(q)) + "\n}\n\n" + f"CASE_{k} :: case_{k}()\n\n" * (not TRAPS)
    return text, one, trap


def program(n):
    while True:
        cases = [case(k) for k in range(n)]
        text = HEAD + "".join(c[0] for c in cases)
        generic = [c for c in cases if c[1].generic]
        text = text.replace("state[T] :: struct", "state[T: integer] :: struct" if generic else "state[T] :: struct")
        return (
            cases,
            text + "main :: function() int {\n    wrong := 0\n" + "".join(f"    if !case_{k}() {{\n        wrong |= 1 << {k}\n    }}\n" + (f"    if !CASE_{k} {{\n        wrong |= 1 << {k + n}\n    }}\n" if not TRAPS else "") for k in range(n)) + "    return wrong\n}\n",
        )


def drawn(seed, count, traps):
    """`count` programs: of CASES cases each, or, with `traps`, of one that traps."""
    global TRAPS
    TRAPS = traps
    R.seed(seed)
    for at in range(count):
        cases, text = program(1 if traps else CASES)
        yield program_t(f"model-{seed}-{at}", text, cases[0][2] if traps else 0, wrong_of(cases))


def wrong_of(cases):
    count = len(cases)
    return lambda bits: "; ".join(f"case_{at % count}, {cases[at % count][1].way}" + (", as a constant" if at >= count else "") for at in range(2 * count) if bits >> at & 1)


def programs(seed):
    return drawn(seed, COUNT, False)
