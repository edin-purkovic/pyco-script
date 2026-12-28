"""tests/answers/waiting_values.py: one expression that waits for its type, in one type, at every place that gives a
type, checked against the value worked out here for both values of its condition. `main` gives 0, or the number of the
first check that is wrong. An expression a type can't take is a program of its own, refused. Each program that runs is
also called for a constant.

Written by the compiler's author from the specification."""
from program import called_for_a_constant, program_t

COUNT = 1057
MADE = []
INTS = ["int", "int8", "uint8", "int64", "uint32", "tile"]
FLOATS = ["float", "float64", "rate"]


class V:
    # a waiting expression: its text, its kind, its value by (c, k), and whether an operation in it is an integer's
    # alone
    def __init__(s, name, text, floating, value, integer_only=False, chooses=False):
        s.name, s.text, s.floating, s.value, s.integer_only, s.chooses = name, text, floating, value, integer_only, chooses


def quotient(a, b):
    return int(a / b)


A = "(if c then 7 else 3)"
a = lambda c, k: 7 if c else 3
M = "(match k {\n        1 => 7\n        2 => 5\n        _ => 3\n    })"
m = lambda c, k: {1: 7, 2: 5}.get(k, 3)
F = "(if c then 2.5 else 1.5)"
f = lambda c, k: 2.5 if c else 1.5
WAITS = [
    V("tern", A, 0, a, chooses=True),
    V("nest", "(if c then (if k == 1 then 9 else 2) else 3)", 0, lambda c, k: (9 if k == 1 else 2) if c else 3, chooses=True),
    V("match", M, 0, m, chooses=True),
    V("shift", "(1 << k)", 0, lambda c, k: 1 << k, True),
    V("shifts", "((if c then 3 else 1) << k)", 0, lambda c, k: (3 if c else 1) << k, True),
    V("right", "((if c then 60 else 8) >> 2)", 0, lambda c, k: (60 if c else 8) >> 2, True),
    V("add", f"({A} + 2)", 0, lambda c, k: a(c, k) + 2),
    V("addl", f"(2 + 3 + {A})", 0, lambda c, k: a(c, k) + 5),
    V("mul", f"({A} * 2 * 3)", 0, lambda c, k: a(c, k) * 6),
    V("sub", f"(20 - {A} - 1)", 0, lambda c, k: 19 - a(c, k)),
    V("two", f"({A} + {M} * 2)", 0, lambda c, k: a(c, k) + m(c, k) * 2),
    V("div", f"({A} / 2)", 0, lambda c, k: quotient(a(c, k), 2), True),
    V("divl", f"(29 / {A})", 0, lambda c, k: quotient(29, a(c, k)), True),
    V("rem", f"({A} % 4)", 0, lambda c, k: a(c, k) % 4, True),
    V("or", f"({A} | 8)", 0, lambda c, k: a(c, k) | 8, True),
    V("and", f"({A} & 6)", 0, lambda c, k: a(c, k) & 6, True),
    V("xor", f"(1 ^ {A})", 0, lambda c, k: a(c, k) ^ 1, True),
    V("arms", f"(if c then {A} / 2 else (1 << k) + 1)", 0, lambda c, k: quotient(a(c, k), 2) if c else (1 << k) + 1, True, True),
    V("paren", f"(((({A})) + (1)))", 0, lambda c, k: a(c, k) + 1),
    V("ftern", F, 1, f, chooses=True),
    V("fmix", "(if c then 2 else 1.5)", 1, lambda c, k: 2.0 if c else 1.5, chooses=True),
    V("fadd", f"({A} + 0.5)", 1, lambda c, k: a(c, k) + 0.5),
    V("fmul", f"(0.5 * {A} * 3)", 1, lambda c, k: 0.5 * a(c, k) * 3),
    V("fdiv", f"({F} / 2)", 1, lambda c, k: f(c, k) / 2),
    V("fneg", f"(8.0 - -{F})", 1, lambda c, k: 8 + f(c, k)),
    V("fdivi", f"({A} / 2.0)", 1, lambda c, k: a(c, k) / 2),
    V("fmatch", "(match k {\n        1 => 0.5\n        _ => 4\n    } * 2)", 1, lambda c, k: 1.0 if k == 1 else 8.0),
]
HEAD = """tile :: distinct int
rate :: distinct float

box :: struct { v @ }

same :: function(a @, b @) bool {
    return a == b
}

given :: function(v @) @ {
    return v
}

first :: function[T](a T, b T) T {
    return a
}

second :: function[T](a T, b T) T {
    return b
}

shown :: function(v @) string {
    return "{v}"
}

"""


def lit(t, v):
    return (repr(float(v)) if t in FLOATS else str(v)) if t not in ("tile", "rate") else f"{t}({float(v)!r})" if t == "rate" else f"{t}({v})"


def program(w, t, generic=None):
    # `generic`: a constraint, every function then one of a type parameter `T`, given `t` where it is called
    floating = t in FLOATS
    n = [0]
    fs = []
    own = t
    t = "T" if generic else t
    text = HEAD if generic else HEAD.replace("@", t)
    if generic:
        text = "tile :: distinct int\nrate :: distinct float\n\nbox[T] :: struct { v T }\n\n" + "".join(part.replace("function(", "function[T](").replace("@", "T") + "\n\n" for part in text.strip().split("\n\n") if part.startswith(("given", "first", "second")))
    def check(name, body, result, want):
        # a function of c, k and a value x of the type (6), and what it gives
        n[0] += 1
        fs.append((f"at_{name}", body, result, want))
    v = w.value
    X = 6
    check("argument", f"    return given{'[T]' if generic else ''}({w.text})\n", t, v)
    check("return", f"    return {w.text}\n", t, v)
    check("optional", f"    held := ?{t}{{}}\n    held = {w.text}\n    return held ?? x\n", t, v)
    check("maybe", f"    return some{'[T]' if generic else ''}({w.text}, c, k) ?? x\n", t, v)
    check("field", f"    held := {'box[T]' if generic else 'box'}{{ .v = {w.text} }}\n    return held.v\n", t, v)
    check("assign", f"    r := x\n    r = {w.text}\n    return r\n", t, v)
    check("plus", f"    r := x\n    r += {w.text}\n    return r\n", t, lambda c, k: X + v(c, k))
    check("beside", f"    return x + {w.text}\n", t, lambda c, k: X + v(c, k))
    check("before", f"    return {w.text} + x\n", t, lambda c, k: X + v(c, k))
    check("chain", f"    return 1 + 2 + {w.text} + 3 + x + {w.text}\n", t, lambda c, k: X + 6 + 2 * v(c, k))
    check("times", f"    return {w.text} * 2 + x\n", t, lambda c, k: X + 2 * v(c, k))
    check("list", f"    r := [x, {w.text}]\n    return r[1]\n", t, v)
    check("listed", f"    r := [{w.text}, x]\n    return r[0]\n", t, v)
    check("pushed", f"    r := []{t}{{}}\n    r.push({w.text})\n    return r[0]\n", t, v)
    check("arm", f"    return if k < 100 then {w.text} else x\n", t, v)
    check("other", f"    return if k > 100 then x else {w.text}\n", t, v)
    check("marm", f"    return match k {{\n        100 => x\n        _ => {w.text}\n    }}\n", t, v)
    check("fall", f"    held := ?{t}{{}}\n    return held ?? {w.text}\n", t, v)
    check("infer", f"    return first({w.text}, x)\n", t, v)
    check("inferred", f"    return second(x, {w.text})\n", t, v)
    check("map", f"    r := [\"a\": x, \"b\": {w.text}]\n    return r[\"b\"] ?? x\n", t, v)
    check("nested", f"    r := [[x], [{w.text}, {w.text}]]\n    return r[1][1]\n", t, v)
    if t not in ("tile", "rate", "T"):
        check("less", f"    return if {w.text} < x then x else {w.text}\n", t, lambda c, k: X if v(c, k) < X else v(c, k))
    check("equal", f"    return if x != {w.text} then {w.text} else x\n", t, v)
    whole = lambda c, k: v(c, k) if floating or not w.floating else int(v(c, k))
    if t not in ("tile", "rate", "T") and (not floating or not w.integer_only or not w.chooses):
        check("converted", f"    return {t}({w.text})\n", t, whole)
    if t in ("int", "float") and w.floating == floating:
        check("default", f"    r := {w.text}\n    return r\n", t, v)
        check("defaults", f"    r := [{w.text}, {w.text}]\n    return r[1]\n", t, v)
        check("alike", f"    return if {w.text} == {w.text} then {w.text} else x\n", t, v)
        check("same", f"    return first({w.text}, {w.text})\n", t, v)
        check("pair", f"    r, s := {w.text}, x\n    return r\n", t, v)
        check(
            "shown",
            f"    return if \"{{{w.text.replace(chr(10), ' ')}}}\" == shown({w.text}) then {w.text} else x\n" if "\n" not in w.text else f"    return {w.text}\n",
            t,
            v,
        )
    many = f"[T: {generic}]" if generic else ""
    text += f"some :: function{many}(v ?{t}, c bool, k int) ?{t} {{\n    return v\n}}\n\n"
    for name, body, result, want in fs:
        text += f"{name} :: function{many}(c bool, k int, x {t}) {t} {{\n{body}}}\n\n"
    text += "main :: function() int {\n"
    t = own
    at = 0
    for name, body, result, want in fs:
        for c, k in ((True, 1), (False, 2)):
            at += 1
            text += f"    if {name}({str(c).lower()}, {k}, {lit(t, X)}) != {lit(t, want(c, k))} {{\n        return {at}\n    }}\n"
    return text + "    return 0\n}\n"


def refusal(w, t, body, generic=None):
    many = f"[T: {generic}]" if generic else ""
    own = "T" if generic else t
    call = f"    _ = at(true, 1, {lit(t, 6)})\n" if generic else ""
    return f"tile :: distinct int\nrate :: distinct float\n\nat :: function{many}(c bool, k int, x {own}) {own} {{\n{body}}}\n\nmain :: function() int {{\n{call}    return 0\n}}\n"


def made(name, answer, text):
    MADE.append(program_t(name, text, answer))


for w in WAITS:
    for t in INTS + FLOATS:
        floating = t in FLOATS
        if (w.floating and not floating):
            for name, body in (("return", f"    return {w.text}\n"), ("beside", f"    return x + {w.text}\n"), ("list", f"    r := [x, {w.text}]\n    return r[1]\n"), ("arm", f"    return if k < 100 then {w.text} else x\n")):
                made(f"{w.name}-{t}-{name}", 'e', f"tile :: distinct int\nrate :: distinct float\n\nat :: function(c bool, k int, x {t}) {t} {{\n{body}}}\n\nmain :: function() int {{\n    return 0\n}}\n")
            continue
        if t == "tile" and "<< k" in w.text:
            # a distinct type is shifted by a count of its own type (04)
            made(f"{w.name}-{t}", 'e0301', program(w, t))
            continue
        if floating and w.integer_only:
            for name, body in (("return", f"    return {w.text}\n"), ("beside", f"    return x + {w.text}\n"), ("list", f"    r := [x, {w.text}]\n    return r[1]\n"), ("arm", f"    return if k < 100 then {w.text} else x\n")):
                made(f"{w.name}-{t}-{name}", 'e0302', f"tile :: distinct int\nrate :: distinct float\n\nat :: function(c bool, k int, x {t}) {t} {{\n{body}}}\n\nmain :: function() int {{\n    return 0\n}}\n")
            continue
        made(f"{w.name}-{t}", 0, program(w, t))
# the same in a generic's body, of a type parameter: an integer's operation needs `integer`, a float's constant fits
# none
for w in WAITS:
    for generic, t in (("numeric", "int"), ("numeric", "float"), ("integer", "uint8"), ("integer", "int64")):
        code = "e1404" if w.floating or (w.integer_only and generic == "numeric") else None
        if "<< k" in w.text and code is None:
            code = "e0301"  # a parameter's shift takes a count of its own type
        for name, body in (("return", f"    return {w.text}\n"), ("beside", f"    return x + {w.text}\n"), ("arm", f"    return if k < 100 then {w.text} else x\n")) if code else ():
            made(f"{w.name}-{generic}-{t}-{name}", 'e' if w.floating else code, refusal(w, t, body, generic))
        if not code:
            made(f"{w.name}-{generic}-{t}", 0, program(w, t, generic))
# whole literals compared, and a scalar beside a vector
for w in WAITS:
    for t in ("int", "int8", "float", "float64"):
        floating = t in FLOATS
        if (w.floating and not floating) or (floating and w.integer_only):
            continue
        v = w.value
        text = f"made :: function(a {t}, b {t}) []{t} {{\n    return [a, b]\n}}\n\nmapped :: function(a {t}, b {t}) [string: {t}] {{\n    return [\"a\": a, \"b\": b]\n}}\n\n"
        checks = [
            f"made({{v}}, {lit(t, 5)}) == [{w.text}, 5]",
            f"[{w.text}, 5] == made({{v}}, {lit(t, 5)})",
            f"!(made({lit(t, 5)}, {{v}}) != [5, {w.text}])",
            f"mapped({{v}}, {lit(t, 5)}) == [\"b\": 5, \"a\": {w.text}]",
            f"[\"a\": {w.text}, \"b\": 5] == mapped({{v}}, {lit(t, 5)})",
            f"[[5], [{w.text}]] == [made({lit(t, 5)}, {lit(t, 5)}).reversed()] || made({{v}}, {{v}})[1] == {w.text}",
            f"[{w.text}, 5] == [{w.text}, 5]" if (w.floating or t in ("int",)) else "true",
            f"(if c then [{w.text}, 5] else made({{v}}, {lit(t, 5)})) == made({{v}}, {lit(t, 5)})",
            f"{w.text} == {{v}} && {{v}} >= {w.text}",
        ]
        if t == "float":
            checks += [
                f"(vec3{{ .x = 2.0, .y = 1.0 }} * {w.text}).x == 2.0 * {{v}}",
                f"({w.text} * vec2{{ .x = 2.0, .y = 1.0 }}).y == {{v}}",
                f"(2 * {w.text} * vec2{{ .x = 2.0, .y = 1.0 }}).y == 2.0 * {{v}}",
            ]
        for c, k in ((True, 1), (False, 2)):
            text += f"at{k} :: function(c bool, k int) int {{\n" + "".join(f"    if !({e.replace('{v}', lit(t, v(c, k)))}) {{\n        return {n + 1}\n    }}\n" for n, e in enumerate(checks)) + "    return 0\n}\n\n"
        made(f"{w.name}-whole-{t}", 0, text + "main :: function() int {\n    first := at1(true, 1)\n    return if first != 0 then first else at2(false, 2) * 100\n}\n")
MADE += [called_for_a_constant(program) for program in MADE if program.answer == "0"]


def programs():
    return MADE
