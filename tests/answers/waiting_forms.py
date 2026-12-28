"""tests/answers/waiting_forms.py: constants in a generic's body and constants that wait for a type, crossed: every form
a constant is written in, by every place that gives it a type, by the place's type, in three ways of writing the
function: plain (the type itself), inside (the type itself in a generic's instance) and param (the type is the generic's
`T`, under `integer` or `numeric`). Then every shift and rotation by a constant's forms, on a typed value, in the same
ways. A program holds 60 cases, and its `main` gives the first wrong one's place, or -1.

Written by the compiler's author from the specification."""
import re
from program import program_t

COUNT = 129
MADE = []
CASES = 60
HEAD = """apples :: distinct int8
meters :: distinct float
fault :: enum { worse, other }
FIVE :: 5
TWO :: 2
ON :: true

box[B] :: struct { v B, l []B }
keep :: struct { a uint8, b int64, c apples }

second :: function[P](first P, other P) P {
    _ = first
    return other
}

"""
TYPES = ["uint8", "int8", "int", "int64", "uint64", "apples", "float", "float64", "meters"]
FLOATS = ("float", "float64", "meters")
SIGNED = ("int8", "int", "int64", "apples", "float", "float64", "meters")
# form: (text, value at c true and n 3, whether it needs an integer place). `n` is of the place's own type where the
# place's type is distinct or T.
FORMS = {
    "plain": ("5", 5, 0),
    "named": ("FIVE", 5, 0),
    "sum": ("(2 + 3)", 5, 0),
    "constant_shift": ("(1 << 3)", 8, 0),
    "constant_if": ("(if ON then 4 else 5)", 4, 0),
    "if": ("(if c then 4 else 5)", 4, 0),
    "if_else_if": ("(if !c then 4 else if c then 6 else 5)", 6, 0),
    "if_named": ("(if c then FIVE else TWO + 1)", 5, 0),
    "match": ("(match k {\n        3 => 4\n        _ => 5\n    })", 4, 0),
    "match_if": ("(match k {\n        2 => 9\n        _ => (if c then 7 else 5)\n    })", 7, 0),
    "shift": ("(1 << n)", 8, 1),
    "shift_right": ("(100 >> n)", 12, 1),
    "if_shift": ("(if c then 1 << n else 5)", 8, 1),
    "shift_if": ("(if !c then 5 else TWO << n)", 16, 1),
    "if_plus": ("(1 + (if c then 4 else 5))", 5, 0),
    "shift_plus": ("((1 << n) + 1)", 9, 1),
    "shift_or": ("((1 << n) | 1)", 9, 1),
}
# place: the statements that give `F` its type and leave the value in `r` or return it.
PLACES = {
    "return": "    return F\n",
    "assigned": "    r := x\n    r = F\n    return r\n",
    "both": "    r, s := x, x\n    r, s = F, F\n    return second(s, r)\n",
    "field": "    b := box[X] { .v = F, .l = []X{} }\n    return b.v\n",
    "field_assigned": "    b := box[X] { .v = x, .l = []X{} }\n    b.v = F\n    return b.v\n",
    "element": "    l := [x, x]\n    l[1] = F\n    return l[1]\n",
    "literal": "    b := box[X] { .v = x, .l = [F, F] }\n    return b.l[1]\n",
    "pushed": "    l := [x]\n    l.push(F)\n    return l[1]\n",
    "inserted": "    l := [x]\n    l.insert(0, F)\n    return l[0]\n",
    "keyed": "    m := [1: x]\n    m[2] = F\n    return m[2] ?? x\n",
    "argument": "    return second[X](x, F)\n",
    "inferred": "    return second(x, F)\n",
    "fallback": "    m := [1: x]\n    return m[2] ?? F\n",
    "chain": "    return x + F - x\n",
    "optional": "?",
    "result": "!",
    "optional_assigned": "    r := maybe(x)\n    r = F\n    return r ?? x\n",
}
# On a typed value `x` (3) or `w` (40): the forms of a constant count, AQ682's.
COUNTS = {
    "plain": ("3", 3),
    "named": ("TWO", 2),
    "sum": ("(1 + 2)", 3),
    "minus": ("(FIVE - 2)", 3),
    "if": ("(if ON then 1 else 2)", 1),
    "shift": ("(1 << 1)", 2),
    "zero": ("0", 0),
}


def wrap(X, v):
    bits = {"uint8": 8, "int8": 8, "int": 32, "int64": 64, "uint64": 64, "apples": 8}[X]
    v %= 1 << bits
    return v - (1 << bits) if X in SIGNED and v >> (bits - 1) else v


cases = []


def add(name, X, way, body, value, integer, pair=False, maybe=False):
    T = "T" if way == "param" else X
    C = "integer" if integer or X not in FLOATS else "numeric"
    head = {"plain": "", "inside": "[Z]", "param": f"[T: {C}]"}[way]
    z = "z Z, " if way == "inside" else ""
    body = re.sub(r"\bX\b", T, body)
    n = T if way == "param" or X == "apples" else "int"
    at = len(cases) % CASES
    f = f"c{at}"
    extra = ""
    used = "".join(f"    _ = {p}\n" for p in (["z"] if z else []) + ["x", "w", "c", "k", "n"])
    given = f"{X}(3), {X}(40), true, 3, {X}(3)" if n == T else f"{X}(3), {X}(40), true, 3, 3"
    given = ('"z", ' if z else "") + given
    if X == "int":
        given = given.replace("int(3)", "3").replace("int(40)", "40")
    sig = f"x {T}, w {T}, c bool, k int, n {n}"
    if body in ("?", "!"):
        text, result, ask = f"    return F\n", f"?{T}" if body == "?" else f"{T} or fault", f"({f}({given}) ?? {X}(1))"
    else:
        text, result, ask = body, T, f"{f}({given})"
    if maybe:
        extra = f"may{at} :: function{head}({z}x {T}) ?{T} {{\n    _ = x\n    return none\n}}\n\n".replace(
            "    _ = x\n",
            ("    _ = z\n" if z else "") + "    _ = x\n",
        )
        text = text.replace("maybe(x)", f"may{at}({'z, ' if z else ''}x)")
    cases.append((name, extra + f"{f} :: function{head}({z}{sig}) {result} {{\n{used}{text}}}\n\n", f"    if {ask} != {value} {{\n        return {at}\n    }}\n"))


for X in TYPES:
    for way in ("plain", "inside", "param"):
        for form, (text, value, integer) in FORMS.items():
            if integer and X in FLOATS:
                continue
            for place, body in PLACES.items():
                add(
                    f"{form}/{place}/{X}/{way}",
                    X,
                    way,
                    body if body in "?!" else body.replace("F", text),
                    value,
                    integer,
                    maybe=place == "optional_assigned",
                )
                if body in ("?", "!"):
                    cases[-1:] = [(cases[-1][0], cases[-1][1].replace("return F\n", f"return {text}\n"), cases[-1][2])] if cases and cases[-1][0] == f"{form}/{place}/{X}/{way}" else cases[-1:]
        if X in FLOATS:
            continue
        for count, (text, by) in COUNTS.items():
            for op, value in ((">>", 40 >> by), ("<<", wrap(X, 40 << by))):
                if way == "param" and value < 0:
                    continue
                v = f"{X}({value})" if value < 0 else value
                add(f"count {op} {count}/value/{X}/{way}", X, way, f"    return w {op} {text}\n", v, True)
                add(f"count {op} {count}/compound/{X}/{way}", X, way, f"    r := w\n    r {op}= {text}\n    return r\n", v, True)
                add(
                    f"count {op} {count}/field/{X}/{way}",
                    X,
                    way,
                    f"    b := box[X] {{ .v = w, .l = [w] }}\n    b.l[0] {op}= {text}\n    b.v = b.l[0]\n    return b.v\n",
                    v,
                    True,
                )
            if way != "param":
                bits = {"uint8": 8, "int8": 8, "int": 32, "int64": 64, "uint64": 64, "apples": 8}[X]
                v = wrap(X, (40 << by) | (40 >> (bits - by))) if by else 40
                add(f"rotate {count}/value/{X}/{way}", X, way, f"    return rotate_left(w, {text})\n", f"{X}({v})" if v < 0 else v, True)


def wrong_of(part):
    return lambda at: part[at][0] if 0 <= at < len(part) else "no such case"


for at in range(0, len(cases), CASES):
    part = cases[at:at + CASES]
    text = HEAD + "".join(case[1] for case in part) + "main :: function() int {\n" + "".join(case[2] for case in part) + "    return -1\n}\n"
    MADE.append(program_t(f"waiting_forms-{at // CASES}", text, -1, wrong_of(part)))


def programs():
    return MADE
