"""tests/answers/literals.py: one literal (its shape, its content, its elements' type) at every place that gives a
literal a type: plain, under an optional or a result, an arm, an element, a comparison and a generic's parameter. Every
place's value is compared with the same value made from typed variables. `main` gives 0, or the number of the first
place that is wrong. Each program is also called for a constant.

Written by the compiler's author from the specification."""
from program import called_for_a_constant, program_t

COUNT = 1038
MADE = []
TYPES = ["int", "int8", "uint8", "int64", "float", "float64", "tile", "string"]
# each: its type, and its literal of two values
SHAPES = {
    "list": ("[]@", "[{a}, {b}]"),
    "fixed": ("[2]@", "[{a}, {b}]"),
    "map": ("[string: @]", '["a": {a}, "b": {b}]'),
    "keyed": ("[@: string]", '[{a}: "x", {b}: "y"]'),
    "both": ("[@: @]", "[{a}: {b}, {b}: {a}]"),
    "lists": ("[][]@", "[[{a}], [{b}, {a}]]"),
    "maplist": ("[string: []@]", '["a": [{a}, {b}], "b": [{b}]]'),
    "fixedlist": ("[2][]@", "[[{a}], [{b}]]"),
    "listfixed": ("[][2]@", "[[{a}, {b}], [{b}, {b}]]"),
    "listmap": ("[][string: @]", '[["a": {a}], ["b": {b}]]'),
    "keylist": ("[@: []@]", "[{a}: [{b}], {b}: [{a}, {b}]]"),
}


def contents(t):
    # each: the texts of the two values, where x holds the first and y the second; c is true
    one, two, other = ('"p"', '"q"', '"r"') if t == "string" else ("9", "8", "3")
    waits = f"(if c then {one} else {other})"
    yield "const", one, two
    yield "live", "x", "y"
    yield "mixed", "x", two
    yield "mixedback", one, "y"
    if t == "tile" or t == "string":
        yield "ternary", waits, two
    else:
        yield "waits", waits, two
        yield "waitsback", one, f"(16 / (if c then 2 else 4))" if t not in ("float", "float64") else "(if c then 8 else 2.5)"
        yield "waitslive", waits, "y"


def program(shape, t, a, b, content):
    kind, text = SHAPES[shape]
    s = kind.replace("@", t)
    lit = text.format(a=a, b=b)
    typed = text.format(a="x", b="y")
    one, two = ('"p"', '"q"') if t == "string" else ("tile(9)", "tile(8)") if t == "tile" else (f"{t}(9)", f"{t}(8)")
    pre = f"""tile :: distinct int

fault :: enum {{ worse }}

box :: struct {{ v {s}, o ?{s}, l []?{s} }}

pair[A, B] :: struct {{ a A, b B }}

typed :: function(x {t}, y {t}) {s} {{
    return {typed}
}}

given :: function(v {s}) {s} {{
    return v
}}

maybe :: function(v ?{s}, w {s}) {s} {{
    return v ?? w
}}

first :: function[T](a T, _b T) T {{
    return a
}}

second :: function[T](_a T, b T) T {{
    return b
}}

held :: function[T](a ?T, b T) T {{
    return a ?? b
}}

after :: function[T](a T, b ?T) T {{
    return b ?? a
}}

alike :: function[T: comparable](a T, b T) bool {{
    return a == b
}}

"""
    F = []  # (name, signature's result, body): the value it gives is compared with typed(x, y)
    def f(name, result, body, value="@"):
        F.append((name, result, body, value))
    ret = f"    return {lit}\n"
    f("plain", s, ret)
    f("optional", "?" + s, ret, "(@ ?? e)")
    f("result", f"{s} or fault", ret, "(@ ?? e)")
    f("failing", f"{s} or fault", f"    if !c {{\n        fail fault.worse\n    }}\n    return {lit}\n", "(@ ?? e)")
    f("arm", "?" + s, f"    return if c then {lit} else none\n", "(@ ?? e)")
    f("armback", "?" + s, f"    return if !c then none else {lit}\n", "(@ ?? e)")
    f("armtyped", s, f"    return if c then {lit} else typed(x, x)\n")
    f("armlast", s, f"    return if !c then typed(x, x) else {lit}\n")
    f("arms", s, f"    return if c then {lit} else {lit}\n")
    f("match", "?" + s, f"    return match n {{\n        1 => {lit}\n        _ => none\n    }}\n", "(@ ?? e)")
    f("matchtyped", s, f"    return match n {{\n        2 => typed(x, x)\n        _ => {lit}\n    }}\n")
    f("nestarm", "?" + s, f"    return if c then (if n == 1 then {lit} else none) else none\n", "(@ ?? e)")
    f("assign", s, f"    r := ?{s}{{}}\n    r = {lit}\n    return r ?? typed(y, y)\n")
    f("defined", s, f"    r := given({lit})\n    r = {lit}\n    return r\n")
    f(
        "field",
        s,
        f"    r := box {{ .v = {lit}, .o = {lit}, .l = [{lit}, none] }}\n    return if r.o == r.v && r.l[0] == r.v && r.l[1] == none then r.v else typed(y, y)\n",
    )
    f(
        "fieldset",
        s,
        f"    r := box {{ .v = typed(y, y) }}\n    r.o = {lit}\n    r.l.push({lit})\n    r.v = {lit}\n    return if r.o == r.v && r.l[0] == r.v then r.v else typed(y, y)\n",
    )
    f("argument", s, f"    return given({lit})\n")
    f("argopt", s, f"    return maybe({lit}, typed(y, y))\n")
    f("fall", s, f"    r := ?{s}{{}}\n    return r ?? {lit}\n")
    f("fallheld", s, f"    r := ?{s}{{}}\n    r = typed(x, y)\n    return r ?? {lit}\n")
    f("equal", s, f"    r := typed(x, y)\n    return if r == {lit} && {lit} == r && !(r != {lit}) then r else typed(y, y)\n")
    f(
        "equalopt",
        s,
        f"    r := ?{s}{{}}\n    r = typed(x, y)\n    q := ?{s}{{}}\n    return if r == {lit} && q != {lit} then {lit} else typed(y, y)\n",
    )
    f("element", s, f"    r := [typed(y, y), {lit}]\n    return r[1]\n")
    f("elementback", s, f"    r := [{lit}, typed(y, y)]\n    return r[0]\n")
    f("elements", s, f"    r := []?{s}{{}}\n    r = [none, {lit}]\n    return r[1] ?? typed(y, y)\n")
    f("pushed", s, f"    r := []?{s}{{}}\n    r.push({lit})\n    return r[0] ?? typed(y, y)\n")
    f("stored", s, f"    r := [string: ?{s}]{{}}\n    r[\"k\"] = {lit}\n    return (r[\"k\"] ?? ?{s}{{}}) ?? typed(y, y)\n")
    f("valued", s, f"    r := [\"k\": {lit}, \"l\": typed(y, y)]\n    return r[\"k\"] ?? typed(y, y)\n")
    f("several", f"({s}, ?{s})", f"    return {lit}, {lit}\n", "")
    f("inferred", s, f"    return second(typed(y, y), {lit})\n")
    f("inferback", s, f"    return first({lit}, typed(y, y))\n")
    f("inferopt", s, f"    return held({lit}, typed(y, y))\n")
    f("inferoptback", s, f"    return after(typed(y, y), {lit})\n")
    f("alike", s, f"    return if alike({lit}, typed(x, y)) && alike(typed(x, y), {lit}) then typed(x, y) else typed(y, y)\n")
    f("written", s, f"    r := pair[{s}, ?{s}] {{ .a = {lit}, .b = {lit} }}\n    return if r.b == r.a then r.a else typed(y, y)\n")
    f("explicit", s, f"    return held[{s}]({lit}, typed(y, y))\n")
    f("inline", s, f"    given_by := pair[{s}, ?{s}] {{ .a = typed(x, y), .b = if c then {lit} else none }}\n    return given_by.b ?? typed(y, y)\n")
    text = pre
    for name, result, body, value in F:
        text += f"at_{name} :: function(c bool, n int, x {t}, y {t}) {result} {{\n    _ = c\n    _ = n\n    _ = x\n    _ = y\n{body}}}\n\n"
    text += f"main :: function() int {{\n    x := {one}\n    y := {two}\n    e := typed(y, y)\n    w := typed(x, y)\n"
    for at, (name, result, body, value) in enumerate(F, 1):
        call = f"at_{name}(w == w, 1, x, y)"
        if name == "several":
            text += f"    p, q := {call}\n    if p != w || q != w {{\n        return {at}\n    }}\n"
        else:
            text += f"    if {value.replace('@', call)} != w {{\n        return {at}\n    }}\n"
    MADE.append(program_t(f"{shape}-{t}-{content}", text + "    return 0\n}\n", 0))


for shape in SHAPES:
    for t in TYPES:
        if SHAPES[shape][0].startswith("[@") and t.startswith("float"):
            continue
        for content, a, b in contents(t):
            if t == "tile" and content in ("ternary",):
                continue
            program(shape, t, a, b, content)
MADE += [called_for_a_constant(program) for program in MADE]


def programs():
    return MADE
