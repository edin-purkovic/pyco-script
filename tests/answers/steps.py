"""tests/answers/steps.py: small drawn functions against a model of the specification written here, apart from the
compiler: 04's order of evaluation (left to right, a target's parts before its value, a compound's target read where it
stands), 11's references (an element passed by reference is found last), the by-value loop's snapshot, the reference
loop's element, deferred blocks, short-circuits, 08's steps and bindings, 07's matches, 09's methods, 12's captures, a
result's `fail`, `try` and guard, spans, labels. The engines share one IR builder, so the generator's comparison of
engines can't see a fault of the builder's; this can. The state is a set of places of one type T, reached six ways; a
value may be a call that writes the state. A case runs up to eight statements and compares every place with what the
model left. A program holds 30, and its `main` gives the wrong ones' bits; one that would trap in the model is drawn
again.

Written by the compiler's author from the specification."""
import copy
import random
import re
from program import program_t

COUNT = 100
SEEDED = True
CASES = 30
R = random.Random()
WRITTEN = {
    "int": "int",
    "string": "string",
    "ints": "[]int",
    "note": "note",
    "vec3": "vec3",
    "maybe": "?string",
    "mark": "mark",
    "float64": "float64",
}
ADDS = ("int", "string", "vec3", "float64")
serial = [0]


def fresh(n):
    serial[0] = serial[0] % 90 + 1
    c = serial[0]
    return {"int": str(c), "string": f'"s{c}"', "ints": f"[{c}, {c + 100}]", "note": f'note {{ .text = "n{c}", .count = {c} }}', "vec3": f"vec3({c}.0, 1.0, 2.0)", "maybe": f'some("m{c}")', "mark": f'mark.named("k{c}")', "float64": f"float64({c}.5)"}[n]


class skip_t(Exception):
    pass


class break_t(Exception):
    pass  # its argument: the loop's label, or none


class continue_t(Exception):
    pass


class fail_t(Exception):
    pass


class return_t(Exception):
    pass


def add(n, x, y):
    if n == "string":
        if len(x) + len(y) > 400:
            raise skip_t()
        return x[:-1] + y[1:]
    if n == "int":
        if abs(int(x) + int(y)) > 10 ** 8:
            raise skip_t()
        return str(int(x) + int(y))
    numbers = lambda v: [float(p) for p in re.findall(r"[0-9.]+(?=[,)])", v[v.index("("):])]
    total = [p + q for p, q in zip(numbers(x), numbers(y))]
    if max(total) > 4e6:
        raise skip_t()
    return ("vec3(" if n == "vec3" else "float64(") + ", ".join(repr(t) for t in total) + ")"


HEAD = "either :: function[T](x T, y T, own bool) T {\n    return if own then x else y\n}\n\nnote :: struct { text string, count int }\n\nmark :: enum { empty, named(text string) }\n\nsome :: function(text string) ?string {\n    return text\n}\n\nnext :: function(&mutable at int) int {\n    at += 1\n    return at\n}\n\n"


def declared(n):
    t = WRITTEN[n]
    text = f"{n}_cell :: struct {{ v {t}, l []{t}, n int }}\n\n{n}_cell.give :: function(x {t}, own bool) {t} {{\n    return if own then this.v else x\n}}\n\n{n}_cell.put :: mutable function(x {t}) {t} {{\n    old := this.v\n    this.v = x\n    this.n += 1\n    return old\n}}\n\n" \
        f"{n}_kind :: enum {{ nothing, one(x {t}), two(x {t}, y {t}) }}\n\n{n}_state :: struct {{ a {t}, b {t}, l []{t}, f [2]{t}, h {n}_cell, g []{n}_cell, m [string: {t}], o ?{n}_cell, e {n}_kind, i int, j int, k string }}\n\n{n}_two :: function(first {t}, second {t}) [2]{t} {{\n    return [first, second]\n}}\n\n" \
        f"{n}_turn :: function(&mutable at {t}, left {t}, given {t}) {t} {{\n    at = left\n    return given\n}}\n\n{n}_both :: function(&mutable at {t}, left {t}, given {t}) ({t}, {t}) {{\n    before := at\n    at = left\n    return given, before\n}}\n\n" \
        f"{n}_held :: function(x {n}_cell) ?{n}_cell {{\n    return x\n}}\n\n{n}_wrong :: enum {{ bad(x {t}), other }}\n\n{n}_try :: function(at int, x {t}) {t} or {n}_wrong {{\n    if at > 1 {{\n        fail {n}_wrong.bad(x)\n    }}\n    return x\n}}\n\n{n}_ended :: function(got int or {n}_wrong, well bool, x {t}) bool {{\n    return match got {{\n        .ok(one) => well && one == 1\n        .failed(why) => !well && why == {n}_wrong.bad(x)\n    }}\n}}\n\n" \
        f"{n}_fill :: function(&mutable values span[{t}], x {t}) {t} {{\n    old := values[0]\n    values[0] = x\n    return old\n}}\n\n{n}_peek :: function(&values span[{t}], x {t}, own bool) {t} {{\n    return if own then values[1] else x\n}}\n\n" \
        f"{n}_apply :: function(run function({t}) {t}, x {t}) {t} {{\n    return run(x)\n}}\n\n{n}_first :: function(x {t}, y {t}) {t} {{\n    return x\n}}\n\n{n}_second :: function(x {t}, y {t}) {t} {{\n    return y\n}}\n\n{n}_see :: function(&x {t}, y {t}, own bool) {t} {{\n    return if own then x else y\n}}\n\n"
    if n != "maybe":
        text += f"{n}_or :: function(at int, x {t}) ?{t} {{\n    if at > 1 {{\n        return none\n    }}\n    return x\n}}\n\n"
    return text


FIELDS = ["a", "b", "l", "f", "h", "g", "m", "o", "e", "i", "j", "k"]


def typed(n):
    t = WRITTEN[n]
    return {
        "a": t,
        "b": t,
        "l": f"[]{t}",
        "f": f"[2]{t}",
        "h": f"{n}_cell",
        "g": f"[]{n}_cell",
        "m": f"[string: {t}]",
        "o": f"?{n}_cell",
        "e": f"{n}_kind",
        "i": "int",
        "j": "int",
        "k": "string",
    }


def written(n, f, v):
    listed = lambda l: f"[{', '.join(l)}]" if l else f"[]{WRITTEN[n]}{{}}"
    cell = lambda c: f"{n}_cell {{ .v = {c['v']}, .l = {listed(c['l'])}, .n = {c['n']} }}"
    if f in ("a", "b"):
        return v
    if f == "l":
        return listed(v)
    if f == "f":
        return f"{n}_two({v[0]}, {v[1]})"
    if f == "h":
        return cell(v)
    if f == "g":
        return "[" + ", ".join(cell(c) for c in v) + "]"
    if f == "o":
        return "none" if v is None else f"{n}_held({cell(v)})"
    if f == "e":
        return f"{n}_kind." + (f"{v[0]}(" + ", ".join(v[1:]) + ")" if len(v) > 1 else v[0])
    if f == "m" and not v:
        return f"[string: {WRITTEN[n]}]{{}}"
    if f == "m":
        return "[" + ", ".join(f'"{k}": {x}' for k, x in v.items()) + "]"
    return f'"{v}"' if f == "k" else str(v)


def at(l, i):
    if not 0 <= i < len(l):
        raise skip_t()
    return i


# A value is (source, ev(s), the roots it writes). A place is (source, parts(s), read(s, r) or None, write(s, r, v), its
# root, the roots its parts write). `env`: names in reach beside the state's (`own`, each a place's name, `kept`, each a
# value's), and `held`, the roots a reference loop holds.
class env_t:
    def __init__(self, n, own=(), kept=(), held=frozenset(), names=None, counts=(), loop=False, leaves=False, pure=False, late=False, labels=(), fails=False):
        self.n, self.own, self.kept, self.held, self.names, self.counts, self.loop, self.leaves, self.pure, self.late, self.labels, self.fails = (
            n,
            own,
            kept,
            held,
            names if names is not None else [0],
            counts,
            loop,
            leaves,
            pure,
            late,
            labels,
            fails,
        )
    def with_(self, **more):
        return env_t(**{**self.__dict__, **more})
    def name(self):
        self.names[0] += 1
        return f"t{self.names[0]}"


def free(env, root):
    return root not in env.held


def index(env, still):
    still = still or env.pure
    pick = R.randrange(4 if still else 6)
    if env.counts and R.randrange(3) == 0:
        f = R.choice(env.counts)
        return f, lambda s: s["$" + f][0], frozenset()
    if pick == 2 and free(env, "i"):
        return "%i", lambda s: s["i"], frozenset()
    if pick == 3 and free(env, "j"):
        return "%j", lambda s: s["j"], frozenset()
    if pick == 4 and free(env, "i"):
        def bump(s):
            s["i"] += 1
            return s["i"]
        return "next(&mutable %i)", bump, frozenset("i")
    if pick == 5 and free(env, "j"):
        def fall(s):
            s["j"] += 1
            return s["j"] - 1
        return "next(&mutable %j) - 1", fall, frozenset("j")
    k = R.randrange(2)
    return str(k), lambda s: k, frozenset()


def key(env):
    return R.choice([('"a"', lambda s: "a"), ("%k", lambda s: s["k"]), ('"new"', lambda s: "new")])


def place(env, read=False, still=False):
    # still: its parts write nothing
    still = still or env.pure
    while True:
        pick = R.randrange(10)
        none = frozenset()
        if pick < 2:
            f = "ab"[pick]
            got = "%" + f, lambda s: None, lambda s, r: s[f], lambda s, r, v: s.__setitem__(f, v), f, none
        elif pick == 2:
            got = "%h.v", lambda s: None, lambda s, r: s["h"]["v"], lambda s, r, v: s["h"].__setitem__("v", v), "h", none
        elif pick == 3:
            if read:
                continue
            k, part = R.choice([('"a"', lambda s: "a"), ("%k", lambda s: s["k"]), ('"new"', lambda s: "new")])
            got = f"%m[{k}]", part, None, lambda s, r, v: s["m"].__setitem__(r, v), "m", none
        elif pick == 9:
            if not env.own:
                continue
            f = R.choice(env.own)
            got = f, lambda s: None, lambda s, r: s["$" + f][0], lambda s, r, v: s["$" + f].__setitem__(0, v), "$" + f, none
        else:
            source, part, wrote = index(env, still)
            if pick in (4, 5):
                got = f"%l[{source}]", part, lambda s, r: s["l"][at(s["l"], r)], lambda s, r, v: s["l"].__setitem__(at(s["l"], r), v), "l", wrote
            elif pick == 6:
                got = f"%f[{source}]", part, lambda s, r: s["f"][at(s["f"], r)], lambda s, r, v: s["f"].__setitem__(at(s["f"], r), v), "f", wrote
            elif pick == 7:
                got = (
                    f"%h.l[{source}]",
                    part,
                    lambda s, r: s["h"]["l"][at(s["h"]["l"], r)],
                    lambda s, r, v: s["h"]["l"].__setitem__(at(s["h"]["l"], r), v),
                    "h",
                    wrote,
                )
            else:
                got = (
                    f"%g[{source}].v",
                    part,
                    lambda s, r: s["g"][at(s["g"], r)]["v"],
                    lambda s, r, v: s["g"][at(s["g"], r)].__setitem__("v", v),
                    "g",
                    wrote,
                )
        if free(env, got[4]) and not (got[5] and still):
            return got


def condition(env, depth):
    if R.randrange(8) == 0 and free(env, "o"):
        return "%o == none", lambda s: s["o"] is None, frozenset()
    if R.randrange(8) == 0 and free(env, "e"):
        return "%e is .one(_)", lambda s: s["e"][0] == "one", frozenset()
    if R.randrange(8) == 0 and free(env, "l") and depth > 0:
        v = value(env, depth - 1)
        if "l" not in v[2]:
            return f"%l.contains({v[0]})", lambda s: v[1](s) in s["l"], v[2]
    if R.randrange(3) == 0 and free(env, "i") and free(env, "j"):
        return "%i < %j", lambda s: s["i"] < s["j"], frozenset()
    one, two = value(env, depth - 1), value(env, depth - 1)
    same = lambda s: (lambda x: x == two[1](s))(one[1](s))
    if depth > 1 and R.randrange(3) == 0:
        more = condition(env, depth - 1)
        if R.randrange(2):
            return f"{one[0]} == {two[0]} && {more[0]}", lambda s: same(s) and more[1](s), one[2] | two[2] | more[2]
        return f"{one[0]} == {two[0]} || {more[0]}", lambda s: same(s) or more[1](s), one[2] | two[2] | more[2]
    if R.randrange(2):
        return f"{one[0]} == {two[0]}", same, one[2] | two[2]
    return f"{one[0]} != {two[0]}", lambda s: not same(s), one[2] | two[2]


def value(env, depth=2):
    n = env.n
    pick = R.randrange(36 if depth > 0 else 8)
    none = frozenset()
    if env.pure and pick in (6, 7, 8, 19, 22, 24):
        pick = 2
    if pick == 0:
        v = fresh(n)
        return v, lambda s: v, frozenset()
    if pick == 1 and env.kept:
        f = R.choice(env.kept)
        return f, lambda s: s["$" + f][0], frozenset()
    if pick < 6:
        source, part, read, _, root, wrote = place(env, read=True)
        return source, lambda s: read(s, part(s)), wrote
    if pick < 9:
        # a call that writes a place and gives another value: the place is found last
        for _ in range(20):
            p = place(env, read=True)
            left, given = (value(env, depth - 1), value(env, depth - 1)) if depth > 0 and R.randrange(2) else [(v, lambda s, v=v: v, frozenset()) for v in (fresh(n), fresh(n))]
            if p[4] in left[2] | given[2]:
                continue
            def turn(s):
                r = p[1](s)
                x = left[1](s)
                y = given[1](s)
                p[2](s, r)
                p[3](s, r, x)
                return y
            return f"{n}_turn(&mutable {p[0]}, {left[0]}, {given[0]})", turn, p[5] | left[2] | given[2] | {p[4]}
        return value(env, 0)
    one, two = value(env, depth - 1), value(env, depth - 1)
    both = one[2] | two[2]
    if pick == 9:
        return f"{n}_first({one[0]}, {two[0]})", lambda s: (lambda x: (two[1](s), x)[1])(one[1](s)), both
    if pick == 10:
        return f"{n}_second({one[0]}, {two[0]})", lambda s: (one[1](s), two[1](s))[1], both
    if pick == 11:
        k = R.randrange(2)
        return f"{n}_two({one[0]}, {two[0]})[{k}]", lambda s: [one[1](s), two[1](s)][k], both
    if pick == 12:
        k = R.randrange(2)
        return f"({n}_cell {{ .v = {one[0]}, .l = [{two[0]}], .n = 1 }})" + (".v", ".l[0]")[k], lambda s: [one[1](s), two[1](s)][k], both
    if pick == 13:
        c = condition(env, depth)
        return f"(if {c[0]} then {one[0]} else {two[0]})", lambda s: one[1](s) if c[1](s) else two[1](s), both | c[2]
    if pick == 14 and n in ADDS:
        return f"({one[0]} + {two[0]})", lambda s: (lambda x: add(n, x, two[1](s)))(one[1](s)), both
    if pick == 15 and n == "string":
        return f'"{{{one[0]}}}{{{two[0]}}}"', lambda s: (lambda x: add(n, x, two[1](s)))(one[1](s)), both
    if pick == 16 and n != "maybe" and free(env, "i"):
        def chosen(s):
            i = s["i"]
            x = one[1](s)
            return two[1](s) if i > 1 else x
        return f"({n}_or(%i, {one[0]}) ?? {two[0]})", chosen, both
    if pick == 17:
        # by reference, found last; in parentheses, a value in its order
        p = place(env, read=True)
        own = R.randrange(2)
        a_value = R.randrange(2) or p[4] in two[2]
        def see(s):
            r = p[1](s)
            x = p[2](s, r) if a_value else None
            y = two[1](s)
            x = x if a_value else p[2](s, r)
            return x if own else y
        return f"{n}_see({'(' + p[0] + ')' if a_value else p[0]}, {two[0]}, {'true' if own else 'false'})", see, p[5] | two[2]
    if pick == 20:
        own = R.randrange(2)
        return f"either({one[0]}, {two[0]}, {'true' if own else 'false'})", lambda s: (one[1](s), two[1](s))[1 - own], both
    if pick == 21 and n != "maybe" and free(env, "m"):
        k = key(env)
        def looked(s):
            x = s["m"].get(k[1](s))
            return x if x is not None else two[1](s)
        return f"(%m[{k[0]}] ?? {two[0]})", looked, two[2]
    if pick in (22, 23) and n != "maybe" and free(env, "o"):
        # a step: the optional tested, then the argument, then the value found
        own = R.randrange(2)
        if pick == 23 and R.randrange(3) == 0:
            return f"(%o?.v ?? {two[0]})", lambda s: s["o"]["v"] if s["o"] else two[1](s), two[2]
        if "o" not in one[2]:
            def stepped(s):
                if s["o"] is None:
                    return two[1](s)
                y = one[1](s)
                c = s["o"]
                old = c["v"]
                if pick == 22:
                    c["v"] = y
                    c["n"] += 1
                    return old
                return old if own else y
            return (f"(%o?.put({one[0]}) ?? {two[0]})", stepped, both | {"o"}) if pick == 22 else (f"(%o?.give({one[0]}, {'true' if own else 'false'}) ?? {two[0]})", stepped, both)
    if pick in (24, 25) and free(env, "l") and free(env, "h"):
        # an array's own methods
        where = R.choice([("%l", lambda s: s["l"], "l"), ("%h.l", lambda s: s["h"]["l"], "h")])
        if pick == 24:
            if R.randrange(2):
                def pop(s):
                    if not where[1](s):
                        raise skip_t()
                    return where[1](s).pop()
                return f"{where[0]}.pop()", pop, frozenset(where[2])
            source, part, wrote = index(env, False)
            return f"{where[0]}.remove({source})", lambda s: (lambda r: where[1](s).pop(at(where[1](s), r)))(part(s)), wrote | {where[2]}
        source, part, wrote = index(env, False)
        return f"{where[0]}.reversed()[{source}]", lambda s: (lambda l: l[at(l, part(s))])(list(reversed(where[1](s)))), wrote
    if pick in (26, 27) and not env.held and not env.pure:
        # an inline function: its captures copied where it is written, before the next argument is made
        name = env.name()
        inner = value(env.with_(pure=True, fails=False, own=(), kept=env.own + env.kept + (name,)), depth - 1)
        def applied(s):
            then = copy.deepcopy(s)
            x = two[1](s)
            then["$" + name] = [x]
            return inner[1](then)
        return f"{n}_apply(function({name} {WRITTEN[n]}) {WRITTEN[n]} {{ return {inner[0]} }}, {two[0]})", applied, two[2]
    if pick in (30, 31) and free(env, "i"):
        # a call that may fail: `try` leaves with its error, `??` goes on
        def tried(s):
            i = s["i"]
            x = one[1](s)
            if i > 1:
                raise fail_t(x)
            return x
        if pick == 30 and env.fails and not env.pure and not env.late:
            return f"(try {n}_try(%i, {one[0]}))", tried, one[2]
        if n != "maybe":
            def chosen(s):
                try:
                    return tried(s)
                except fail_t as failed:
                    if failed.args[0] is None:
                        raise
                    return two[1](s)
            def went(s):
                i = s["i"]
                x = one[1](s)
                return two[1](s) if i > 1 else x
            return f"({n}_try(%i, {one[0]}) ?? {two[0]})", went, both
    if pick in (32, 33, 34) and free(env, "l") and free(env, "f") and free(env, "h"):
        # a span: the array, or a part of it, found last
        where = R.choice([("%l", lambda s: s["l"], "l"), ("%h.l", lambda s: s["h"]["l"], "h"), ("%f", lambda s: s["f"], "f")])
        source, part, wrote = index(env, False)
        whole = R.randrange(2)
        if whole:
            source, part, wrote = "0", lambda s: 0, none
        if where[2] not in one[2]:
            span = where[0] if whole else f"{where[0]}[{source} ..< {source if False else 2}]"
            if not whole and "next" in source:
                span = f"{where[0]}[{source} ..< 2]"
            def found(s, r):
                l = where[1](s)
                if not whole and (len(l) < 2 or not 0 <= r <= 2):
                    raise skip_t()
                return l, r, (len(l) if whole else 2)
            if pick == 32 and not env.pure:
                def fill(s):
                    r = part(s)
                    x = one[1](s)
                    l, a, b = found(s, r)
                    if b - a < 1:
                        raise skip_t()
                    old = l[a]
                    l[a] = x
                    return old
                return f"{n}_fill(&mutable {span}, {one[0]})", fill, wrote | one[2] | {where[2]}
            own = R.randrange(2)
            def peek(s):
                r = part(s)
                x = one[1](s)
                l, a, b = found(s, r)
                if not own:
                    return x
                if b - a < 2:
                    raise skip_t()
                return l[a + 1]
            return f"{n}_peek({span}, {one[0]}, {'true' if own else 'false'})", peek, wrote | one[2]
    if pick in (28, 29) and free(env, "l"):
        # a slice is a value of its own
        k = R.randrange(2)
        up = R.choice(["2", "%l.length()"]) if not env.held else "2"
        def slice_(s):
            l = list(s["l"])
            end = 2 if up == "2" else len(l)
            if end > len(l):
                raise skip_t()
            return l[0:end][at(l[0:end], k)]
        return f"%l[0 ..< {up}][{k}]", slice_, none
    if pick >= 18:
        # a cell's method, plain or mutable: the receiver found last
        by_index = R.randrange(2)
        source, part, wrote = index(env, False) if by_index else ("", lambda s: None, frozenset())
        root = "g" if by_index else "h"
        mutable = pick == 19 and not env.pure
        if free(env, root) and root not in two[2]:
            cell = lambda s, r: s["g"][at(s["g"], r)] if by_index else s["h"]
            path = f"%g[{source}]" if by_index else "%h"
            own = R.randrange(2)
            def put(s):
                r = part(s)
                y = two[1](s)
                c = cell(s, r)
                old = c["v"]
                c["v"] = y
                c["n"] += 1
                return old
            def give(s):
                r = part(s)
                y = two[1](s)
                c = cell(s, r)
                return c["v"] if own else y
            return (f"{path}.put({two[0]})", put, wrote | two[2] | {root}) if mutable else (f"{path}.give({two[0]}, {'true' if own else 'false'})", give, wrote | two[2])
    return one


def target(env):
    n = env.n
    while True:
        pick = R.randrange(18)
        if pick == 14 and free(env, "o"):
            return "%o", lambda s: None, lambda s, r, v: s.__setitem__("o", v), ("none", lambda s: None)
        if pick == 15 and free(env, "o") and free(env, "h"):
            return "%o", lambda s: None, lambda s, r, v: s.__setitem__("o", v), ("%h", lambda s: copy.deepcopy(s["h"]))
        if pick in (16, 17) and free(env, "e"):
            one, two = value(env), value(env)
            form = R.randrange(3)
            return (
                "%e",
                lambda s: None,
                lambda s, r, v: s.__setitem__("e", v),
                [(f"{n}_kind.nothing", lambda s: ("nothing",)), (f"{n}_kind.one({one[0]})", lambda s: ("one", one[1](s))), (f"{n}_kind.two({one[0]}, {two[0]})", lambda s: ("two", one[1](s), two[1](s)))][form],
            )
        if pick >= 14:
            continue
        if pick < 9:
            source, part, _, write, root, _ = place(env)
            return source, part, write, value(env)
        if pick == 9:
            f = R.choice("ij")
            other = "j" if f == "i" else "i"
            if not (free(env, "i") and free(env, "j")):
                continue
            return (
                "%" + f,
                lambda s: None,
                lambda s, r, v: s.__setitem__(f, v),
                R.choice([("0", lambda s: 0), ("1", lambda s: 1), ("%" + other, lambda s: s[other]), (f"1 - %{f}", lambda s: 1 - s[f])]),
            )
        if pick == 10:
            return "%k", lambda s: None, lambda s, r, v: s.__setitem__("k", v), R.choice([('"a"', lambda s: "a"), ('"b"', lambda s: "b")])
        if not (free(env, "h") and free(env, "g") and free(env, "l")):
            continue
        if pick == 11:
            one, two = value(env), value(env)
            return (
                "%l",
                lambda s: None,
                lambda s, r, v: s.__setitem__("l", v),
                R.choice([("%h.l", lambda s: copy.deepcopy(s["h"]["l"])), (f"[{one[0]}, {two[0]}]", lambda s: [one[1](s), two[1](s)]), ("%g[0].l", lambda s: copy.deepcopy(s["g"][0]["l"]))]),
            )
        if pick == 12:
            return (
                "%h",
                lambda s: None,
                lambda s, r, v: s.__setitem__("h", v),
                R.choice([("%g[1]", lambda s: copy.deepcopy(s["g"][1])), ("%g[0]", lambda s: copy.deepcopy(s["g"][0]))]),
            )
        return "%g[1]", lambda s: None, lambda s, r, v: s["g"].__setitem__(1, v), ("%h", lambda s: copy.deepcopy(s["h"]))


def deferred(body, late):
    def run(s):
        try:
            body(s)
        except skip_t:
            raise
        except (break_t, continue_t, return_t, fail_t):
            late(s)
            raise
        late(s)
    return run


def looped(items, set_, body, label=None):
    def run(s):
        for item in items(s):
            set_(s, item)
            try:
                body(s)
            except continue_t as left:
                if left.args[0] not in (None, label):
                    raise
            except break_t as left:
                if left.args[0] not in (None, label):
                    raise
                break
    return run


def statements(env, depth, pad):
    lines, runs = [], []
    for _ in range(R.choice([1, 2, 2, 3])):
        text, run, env = statement(env, depth, pad)
        lines.append(text)
        runs.append(run)
    def go(s):
        for run in runs:
            run(s)
    return "".join(lines), go


def statement(env, depth, pad):
    n = env.n
    pick = R.randrange(42)
    if pick < 5:
        targets = [target(env) for _ in range(R.choice([1, 1, 2, 3]))]
        def run(s):
            parts = [t[1](s) for t in targets]
            values = [copy.deepcopy(t[3][1](s)) for t in targets]
            for t, p, v in zip(targets, parts, values):
                t[2](s, p, v)
        return pad + ", ".join(t[0] for t in targets) + " = " + ", ".join(t[3][0] for t in targets) + "\n", run, env
    if pick < 10 and n in ADDS:
        p, v = place(env, read=True), value(env)
        def run(s):
            r = p[1](s)
            x = p[2](s, r)
            y = v[1](s)
            p[3](s, r, add(n, x, y))
        return f"{pad}{p[0]} += {v[0]}\n", run, env
    if pick < 12:
        name, v = env.name(), value(env)
        kept = R.randrange(2)
        def run(s):
            s["$" + name] = [v[1](s)]
        return f"{pad}{name} := {v[0]}\n", run, env.with_(own=env.own + (name,)) if not kept else env.with_(kept=env.kept + (name,))
    if pick < 14:
        for _ in range(10):
            v = value(env)
            where = R.choice([("%l", lambda s: s["l"], "l"), ("%h.l", lambda s: s["h"]["l"], "h")])
            if where[2] in v[2] or not free(env, where[2]):
                continue
            def run(s):
                y = v[1](s)
                where[1](s).append(y)
                if len(where[1](s)) > 40:
                    raise skip_t()
            return f"{pad}{where[0]}.push({v[0]})\n", run, env
    if pick == 20 and free(env, "l"):
        source, part, wrote = index(env, False)
        other, part2, wrote2 = index(env, False)
        def swap(s):
            x = part(s)
            y = part2(s)
            l = s["l"]
            x, y = at(l, x), at(l, y)
            l[x], l[y] = l[y], l[x]
        return f"{pad}%l.swap({source}, {other})\n", swap, env
    if pick == 21 and free(env, "l"):
        source, part, wrote = index(env, False)
        v = value(env)
        if "l" not in v[2]:
            def insert(s):
                r = part(s)
                y = v[1](s)
                l = s["l"]
                if not 0 <= r <= len(l) or len(l) > 40:
                    raise skip_t()
                l.insert(r, y)
            return f"{pad}%l.insert({source}, {v[0]})\n", insert, env
    if pick == 22 and free(env, "m"):
        k = key(env)
        return f"{pad}_ = %m.remove({k[0]})\n", lambda s: s["m"].pop(k[1](s), None), env
    if pick == 23 and free(env, "o") and n != "maybe":
        # a write through a step: where there is no value, 08 says what is evaluated
        v = value(env)
        if "o" not in v[2]:
            def bump(s):
                if s["o"] is not None:
                    y = v[1](s)
                    s["o"]["v"] = y
                    s["o"]["n"] += 1
            return f"{pad}_ = %o?.put({v[0]})\n", bump, env
    if pick in (24, 34) and (env.loop or env.leaves) and not (env.late and env.leaves):
        way = R.choice((["break", "continue"] + [f"{w} {l}" for l in env.labels for w in ("break", "continue")] if env.loop else []) + (["return 1"] if env.leaves else []) + (["fail"] if env.fails else []))
        word = way.split()[0]
        v = value(env, 1)
        if word == "fail":
            way = f"fail {n}_wrong.bad({v[0]})"
        def out(s):
            if word == "fail":
                raise fail_t(v[1](s))
            if word == "return":
                raise return_t()
            raise {"break": break_t, "continue": continue_t}[word](way.split()[1] if " " in way else None)
        if pick == 34 and free(env, "i"):
            # a guard
            x, name = value(env), env.name()
            def guard(s):
                i = s["i"]
                y = x[1](s)
                if i > 1:
                    out(s)
                s["$" + name] = [y]
            return f"{pad}{name} := {n}_try(%i, {x[0]}) else {{\n{pad}    {way}\n{pad}}}\n", guard, env.with_(kept=env.kept + (name,))
        c = condition(env, 1)
        def leave(s):
            if c[1](s):
                out(s)
        return f"{pad}if ({c[0]}) {{\n{pad}    {way}\n{pad}}}\n", leave, env
    if pick == 25:
        for _ in range(10):
            p = place(env, read=True)
            left, given = value(env), value(env)
            x_name, y_name = env.name(), env.name()
            if p[4] in left[2] | given[2]:
                continue
            def run(s):
                r = p[1](s)
                x = left[1](s)
                y = given[1](s)
                before = p[2](s, r)
                p[3](s, r, x)
                s["$" + x_name] = [y]
                s["$" + y_name] = [before]
            return (
                f"{pad}{x_name}, {y_name} := {n}_both(&mutable {p[0]}, {left[0]}, {given[0]})\n",
                run,
                env.with_(own=env.own + (x_name,), kept=env.kept + (y_name,)),
            )
    if pick == 14:
        for _ in range(10):
            p = place(env, read=True)
            left, given = value(env), value(env)
            one, two = place(env), place(env)
            if p[4] in left[2] | given[2]:
                continue
            def run(s):
                r1, r2 = one[1](s), two[1](s)
                r = p[1](s)
                x = left[1](s)
                y = given[1](s)
                before = p[2](s, r)
                p[3](s, r, x)
                one[3](s, r1, y)
                two[3](s, r2, before)
            return f"{pad}{one[0]}, {two[0]} = {n}_both(&mutable {p[0]}, {left[0]}, {given[0]})\n", run, env
    if depth > 0 and pick >= 26:
        inner = pad + "    "
        if pick == 26 and free(env, "m"):
            # a map's value, a copy
            k, name = key(env), env.name()
            one, two = statements(env.with_(kept=env.kept + (name,)), depth - 1, inner), statements(env, depth - 1, inner)
            def bound(s):
                x = s["m"].get(k[1](s))
                if x is None:
                    two[1](s)
                else:
                    s["$" + name] = [x]
                    one[1](s)
            return f"{pad}if {name} := %m[{k[0]}] {{\n{one[0]}{pad}}} else {{\n{two[0]}{pad}}}\n", bound, env
        if pick == 27 and free(env, "m"):
            # a map's value where it stands
            k, name = key(env), env.name()
            one, two = statements(env.with_(own=env.own + (name,), held=env.held | {"m"}), depth - 1, inner), statements(env, depth - 1, inner)
            def held(s):
                at_key = k[1](s)
                x = s["m"].get(at_key)
                if x is None:
                    two[1](s)
                    return
                s["$" + name] = [x]
                try:
                    one[1](s)
                finally:
                    s["m"][at_key] = s["$" + name][0]
            return f"{pad}if &mutable {name} := %m[{k[0]}] {{\n{one[0]}{pad}}} else {{\n{two[0]}{pad}}}\n", held, env
        if pick == 28 and free(env, "o") and n != "maybe":
            name = env.name()
            one, two = statements(env.with_(kept=env.kept + (name + ".v",)), depth - 1, inner), statements(env, depth - 1, inner)
            def bound(s):
                if s["o"] is None:
                    two[1](s)
                else:
                    s["$" + name + ".v"] = [s["o"]["v"]]
                    one[1](s)
            return f"{pad}if {name} := %o {{\n{one[0]}{pad}}} else {{\n{two[0]}{pad}}}\n", bound, env
        if pick in (29, 30) and free(env, "e"):
            x, y, z = env.name(), env.name(), env.name()
            arms = [
                statements(env, depth - 1, inner + "    "),
                statements(env.with_(kept=env.kept + (x,)), depth - 1, inner + "    "),
                statements(env.with_(kept=env.kept + (y, z)), depth - 1, inner + "    "),
            ]
            def matched(s):
                e = s["e"]
                if e[0] == "one":
                    s["$" + x] = [e[1]]
                if e[0] == "two":
                    s["$" + y], s["$" + z] = [e[1]], [e[2]]
                arms[{"nothing": 0, "one": 1, "two": 2}[e[0]]][1](s)
            return (
                f"{pad}match %e {{\n" + "".join(f"{inner}{head} => {{\n{arm[0]}{inner}}}\n" for head, arm in zip([".nothing", f".one({x})", f".two({y}, {z})"], arms)) + f"{pad}}}\n",
                matched,
                env,
            )
        if pick == 31 and free(env, "e"):
            # a match's value: the target's parts, the subject, then the arm
            x, y = env.name(), env.name()
            p = place(env)
            arms = [value(env, 1), value(env.with_(kept=env.kept + (x,)), 1), value(env.with_(kept=env.kept + (y,)), 1)]
            def chosen(s):
                r = p[1](s)
                e = s["e"]
                if e[0] == "one":
                    s["$" + x] = [e[1]]
                if e[0] == "two":
                    s["$" + y] = [e[2]]
                p[3](s, r, arms[{"nothing": 0, "one": 1, "two": 2}[e[0]]][1](s))
            return (
                f"{pad}{p[0]} = match %e {{\n" + "".join(f"{inner}{head} => {arm[0]}\n" for head, arm in zip([".nothing", f".one({x})", f".two(_, {y})"], arms)) + f"{pad}}}\n",
                chosen,
                env,
            )
        name = env.name()
        loops = env.with_(loop=not env.late or env.loop)
        if pick == 32:
            # a range counts
            body = statements(env.with_(counts=env.counts + (name,), loop=True), depth - 1, inner)
            return (
                f"{pad}for {name} in 0 ..< 2 {{\n{body[0]}{pad}}}\n",
                looped(lambda s: [0, 1], lambda s, k: s.__setitem__("$" + name, [k]), body[1]),
                env,
            )
        if pick in (35, 36):
            # a loop with a name, which an inner one may leave or go on with
            label = env.name()
            body = statements(env.with_(counts=env.counts + (name,), loop=True, labels=env.labels + (label,)), depth - 1, inner)
            return (
                f"{pad}{label}: for {name} in 0 ..< 2 {{\n{body[0]}{pad}}}\n",
                looped(lambda s: [0, 1], lambda s, k: s.__setitem__("$" + name, [k]), body[1], label),
                env,
            )
        if pick == 37:
            # `while`, by a count its body only reads
            body = statements(env.with_(counts=env.counts + (name,), loop=True), depth - 1, inner)
            c = condition(env, 1)
            def wound(s):
                s["$" + name] = [0]
                while s["$" + name][0] < 2 and not c[1](s):
                    s["$" + name][0] += 1
                    try:
                        body[1](s)
                    except continue_t as left:
                        if left.args[0]:
                            raise
                    except break_t as left:
                        if left.args[0]:
                            raise
                        break
            return (
                f"{pad}{name} := 0\n{pad}while {name} < 2 && !({c[0]}) {{\n{inner}{name}++\n{body[0]}{pad}}}\n",
                wound,
                env.with_(counts=env.counts + (name,)),
            )
        if pick in (38, 39) and free(env, "m"):
            # a map as it was, in insertion order
            body = statements(env.with_(kept=env.kept + (name,), loop=True), depth - 1, inner)
            named = env.name() if pick == 39 else ""
            return (
                f"{pad}for {named + ', ' if named else ''}{name} in %m {{\n{body[0]}{pad}}}\n",
                looped(lambda s: list(s["m"].values()), lambda s, item: s.__setitem__("$" + name, [item]), body[1]),
                env,
            )
        if pick in (40, 41) and free(env, "m"):
            # a map's values where they stand
            body = statements(env.with_(own=env.own + (name,), held=env.held | {"m"}, loop=True), depth - 1, inner)
            def over_map(s):
                for k in list(s["m"]):
                    s["$" + name] = [s["m"][k]]
                    try:
                        body[1](s)
                    except continue_t as left:
                        if left.args[0]:
                            raise
                    except break_t as left:
                        if left.args[0]:
                            raise
                        break
                    finally:
                        s["m"][k] = s["$" + name][0]
            return f"{pad}for &mutable {name} in %m {{\n{body[0]}{pad}}}\n", over_map, env
        if pick == 33 and free(env, "l"):
            at_name = env.name()
            body = statements(env.with_(kept=env.kept + (name,), counts=env.counts + (at_name,), loop=True), depth - 1, inner)
            def set_(s, pair):
                s["$" + at_name] = [pair[0]]
                s["$" + name] = [pair[1]]
            return f"{pad}for {at_name}, {name} in %l {{\n{body[0]}{pad}}}\n", looped(lambda s: list(enumerate(s["l"])), set_, body[1]), env
    if depth > 0 and pick < 20:
        inner = pad + "    "
        if pick == 15:
            c = condition(env, 1)
            one, two = statements(env, depth - 1, inner), statements(env, depth - 1, inner)
            return f"{pad}if ({c[0]}) {{\n{one[0]}{pad}}} else {{\n{two[0]}{pad}}}\n", lambda s: one[1](s) if c[1](s) else two[1](s), env
        if pick == 16:
            late, body = (
                statements(env.with_(late=True, loop=False, leaves=False, fails=False, labels=()), 0, inner + "    "),
                statements(env, depth - 1, inner),
            )
            return f"{pad}{{\n{inner}defer {{\n{late[0]}{inner}}}\n{body[0]}{pad}}}\n", deferred(body[1], late[1]), env
        name = env.name()
        over = R.choice([("%l", lambda s: s["l"], "l"), ("%h.l", lambda s: s["h"]["l"], "h"), ("%f", lambda s: s["f"], "f")])
        if free(env, over[2]):
            if pick < 19:
                # as it was when the loop began
                body = statements(env.with_(kept=env.kept + (name,), loop=True), depth - 1, inner)
                return (
                    f"{pad}for {name} in {over[0]} {{\n{body[0]}{pad}}}\n",
                    looped(lambda s: list(over[1](s)), lambda s, item: s.__setitem__("$" + name, [item]), body[1]),
                    env,
                )
            body = statements(env.with_(own=env.own + (name,), held=env.held | {over[2]}, loop=True), depth - 1, inner)
            def run(s):
                held = over[1](s)
                for k in range(len(held)):
                    s["$" + name] = [held[k]]
                    try:
                        body[1](s)
                    except continue_t as left:
                        if left.args[0]:
                            raise
                    except break_t as left:
                        if left.args[0]:
                            raise
                        break
                    finally:
                        held[k] = s["$" + name][0]
            return f"{pad}for &mutable {name} in {over[0]} {{\n{body[0]}{pad}}}\n", run, env
    return statement(env, depth, pad)


def start(n):
    cell = lambda: {"v": fresh(n), "l": [fresh(n), fresh(n)], "n": 1}
    return {
        "a": fresh(n),
        "b": fresh(n),
        "l": [fresh(n), fresh(n), fresh(n)],
        "f": [fresh(n), fresh(n)],
        "h": cell(),
        "g": [cell(), cell()],
        "m": {"a": fresh(n)},
        "o": R.choice([None, cell()]),
        "e": R.choice([("nothing",), ("one", fresh(n)), ("two", fresh(n), fresh(n))]),
        "i": 0,
        "j": 1,
        "k": "b",
    }


def case(k):
    n = R.choice(list(WRITTEN))
    while True:
        s = start(n)
        began = copy.deepcopy(s)
        way = R.choice(["local", "parameter", "field", "this", "parameter's field", "element"])
        try:
            leaves = way in ("parameter", "this", "parameter's field")
            code, run = statements(env_t(n, leaves=leaves, fails=leaves), 2, "    ")
            well, why = True, fresh(n)
            try:
                run(s)
            except return_t:
                pass
            except fail_t as failed:
                well, why = False, failed.args[0]
        except skip_t:
            continue
        if len(code) < 6000:
            break
    types = typed(n)
    made = f"{n}_state {{ " + ", ".join(f".{f} = {written(n, f, began[f])}" for f in FIELDS) + " }"
    ended = f"{n}_ended(got, {'true' if well else 'false'}, {why})"
    checks = lambda p: " && ".join(f"{p}{f} == {written(n, f, s[f])}" for f in FIELDS)
    code = code.replace("%", {"local": "", "parameter": "", "field": "s.", "this": "this.", "parameter's field": "s.", "element": "s[1]."}[way])
    if way == "local":
        body = f"case_{k} :: function() bool {{\n" + "".join((f"    {f} := ?{n}_cell{{}}\n" if f == "o" and began[f] is None else f"    {f} := {written(n, f, began[f])}\n") for f in FIELDS) + code + f"    return {checks('')}\n}}\n\n"
    elif way == "parameter":
        body = f"run_{k} :: function(" + ", ".join(f"&mutable {f} {types[f]}" for f in FIELDS) + f") int or {n}_wrong {{\n" + code + "    return 1\n}\n\n" + f"case_{k} :: function() bool {{\n    s := {made}\n    got := run_{k}(" + ", ".join(f"&mutable s.{f}" for f in FIELDS) + f")\n    return {ended} && {checks('s.')}\n}}\n\n"
    elif way == "field":
        body = f"case_{k} :: function() bool {{\n    s := {made}\n{code}    return {checks('s.')}\n}}\n\n"
    elif way == "this":
        body = f"{n}_state.run_{k} :: mutable function() int or {n}_wrong {{\n{code}    return 1\n}}\n\ncase_{k} :: function() bool {{\n    s := {made}\n    got := s.run_{k}()\n    return {ended} && {checks('s.')}\n}}\n\n"
    elif way == "parameter's field":
        body = f"run_{k} :: function(&mutable s {n}_state) int or {n}_wrong {{\n{code}    return 1\n}}\n\ncase_{k} :: function() bool {{\n    s := {made}\n    got := run_{k}(&mutable s)\n    return {ended} && {checks('s.')}\n}}\n\n"
    else:
        body = f"case_{k} :: function() bool {{\n    one := {made}\n    s := [one, one]\n{code}    return {checks('s[1].')} && s[0] == {made}\n}}\n\n"
    return n, way, code, body


def program():
    part = [case(k) for k in range(CASES)]
    return (
        part,
        HEAD + "".join(declared(n) for n in sorted({p[0] for p in part})) + "".join(p[3] for p in part) + "main :: function() int {\n    wrong := 0\n" + "".join(f"    if !case_{k}() {{\n        wrong |= 1 << {k}\n    }}\n" for k in range(CASES)) + "    return wrong\n}\n",
    )


def wrong_of(part):
    return lambda bits: "; ".join(f"case_{at}, {case[0]} by {case[1]}" for at, case in enumerate(part) if bits >> at & 1)


def programs(seed):
    R.seed(seed)
    for at in range(COUNT):
        part, text = program()
        yield program_t(f"steps-{seed}-{at}", text, 0, wrong_of(part))
