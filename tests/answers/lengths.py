"""tests/answers/lengths.py: an array literal's length waits whatever its elements are: each place a fixed array gives a
literal its type, either side, by ten element types and four forms of the literal, beside its twin given by a struct's
field, which 09 types. 7 when they agree, or the code of the refusal.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 730
MADE = []
# element type: a variable's value, a constant, another constant; the constant may be written beside the variable
E = {
    "int": ("int", "int(9)", "8", "5"),
    "uint8": ("uint8", "uint8(9)", "8", "5"),
    "float": ("float", "float(9.5)", "8.0", "5.5"),
    "int64": ("int64", "int64(9)", "8", "5"),
    "string": ("string", '"x{1}"', '"b"', '"c"'),
    "bool": ("bool", "1 == 1", "false", "true"),
    "vec2": ("vec2", "vec2(9.0, 1.0)", "vec2(8.0, 2.0)", "vec2(5.0, 3.0)"),
    "pair": ("[2]int", "one()", "[8, 7]", "[5, 4]"),
    "spot": ("spot", "spot { .a = 9 }", "spot { .a = 8 }", "spot { .a = 5 }"),
    "apples": ("apples", "apples(9)", "8", "5"),
}
FORMS = {"both": "[x, y]", "first": "[x, C]", "last": "[C, x]", "constants": "[C, D]"}
HEAD = "spot :: struct { a int, b int = 2 }\napples :: distinct int\none :: function() [2]int {\n    return [9, 6]\n}\n"


def w(name, want, t, x, body, extra=""):
    MADE.append(program_t(name, f"{HEAD}two :: struct {{ v [2]{t} }}\nmaybe_two :: struct {{ v ?[2]{t} }}\n{extra}\nmain :: function() int {{\n    x := {x}\n    y := x\n    _ = y\n    yes := y == x\n" + "".join("    " + l + "\n" for l in body.split("\n")) + "}\n", want))


G = "same :: function[T: comparable](a T, b T) bool {\n    return a == b\n}\n\n"
for e, (t, x, c, d) in E.items():
    for f, form in FORMS.items():
        L = form.replace("C", c).replace("D", d)
        other = f"[{c}, {c}]" if e == "bool" else f"[{d}, {d}]"  # x and y are both true
        twin = f"p := two {{ .v = {L} }}.v\no := two {{ .v = {other} }}.v\n"
        ok = lambda s: twin + f"return if {s} then 7 else 1"
        w(f"{e}-{f}-equal_right", 7, t, x, ok(f"p == {L} && !(o == {L})"))
        w(f"{e}-{f}-equal_left", 7, t, x, ok(f"{L} == p && !({L} == o)"))
        w(f"{e}-{f}-unequal", 7, t, x, ok(f"o != {L} && !({L} != p)"))
        w(f"{e}-{f}-element_after", 7, t, x, twin + f"l := [o, {L}]\nreturn if l[1] == p && l[0] == o then 7 else 1")
        w(f"{e}-{f}-element_before", 7, t, x, twin + f"l := [{L}, o]\nreturn if l[0] == p && l[1] == o then 7 else 1")
        w(f"{e}-{f}-arm_else", 7, t, x, twin + f"r := if !yes then o else {L}\nreturn if r == p then 7 else 1")
        w(f"{e}-{f}-arm_then", 7, t, x, twin + f"r := if yes then {L} else o\nreturn if r == p then 7 else 1")
        w(f"{e}-{f}-match_arm", 7, t, x, twin + f"r := match yes {{\n    false => o\n    true => {L}\n}}\nreturn if r == p then 7 else 1")
        w(f"{e}-{f}-mapped", 7, t, x, twin + f"m := [1: o, 2: {L}]\nreturn if (m[2] ?? o) == p then 7 else 1")
        w(f"{e}-{f}-generic_right", 7, t, x, ok(f"same(p, {L}) && !same(o, {L})"), G)
        w(f"{e}-{f}-generic_left", 7, t, x, ok(f"same({L}, p) && !same({L}, o)"), G)
        w(
            f"{e}-{f}-parameter",
            "e0301" if f == "constants" and e in ("uint8", "int64", "apples", "pair") else 7,
            t,
            x,
            twin + f"return if last({L}) == p[1] then 7 else 1",
            "last :: function[T](v [2]T) T {\n    return v[1]\n}\n\n",
        )
        w(f"{e}-{f}-coalesced", 7, t, x, twin + f"none_held := maybe_two{{}}\nr := none_held.v ?? {L}\nreturn if r == p then 7 else 1")
        w(
            f"{e}-{f}-nested",
            7,
            t,
            x,
            twin + f"q := [p, o]\ngood := [2][2]{t}{{}}\ngood[0] = p\ngood[1] = o\n_ = q\nreturn if good == [{L}, {other}] && [{L}, o] == good then 7 else 1",
        )
        long = L[:-1] + f", {c}]"
        w(f"{e}-{f}-three", "e0902", t, x, twin + f"return if p == {long} then 7 else 1")
        w(f"{e}-{f}-three_left", "e0902", t, x, twin + f"return if {long} == p then 7 else 1")
        w(f"{e}-{f}-alone", 7, t, x, twin + f"r := {L}\nr.push({c})\nreturn if r.length() == 3 && {L} == {L} then 7 else 1")
        w(f"{e}-{f}-by_name", "e0301", t, x, twin + f"r := {L}\nreturn if p == r then 7 else 1")
# a typed element of another type: never converted beside a value
for name, left, lit in [("int_uint8", "[2]uint8", "[x, 8]"), ("int_float", "[2]float", "[x, 8]"), ("int_optional", "[2]?int", "[x, 8]"), ("int_apples", "[2]apples", "[8, x]"), ("int_string", "[2]string", '[x, 8]')]:
    for side in ("p == L", "L == p"):
        MADE.append(program_t(f"other-{name}-{'right' if side[0]=='p' else 'left'}", HEAD + f"holder :: struct {{ v {left} }}\n\nread :: function(p {left}, x int) bool {{\n    return {side.replace('L',lit)}\n}}\n\nmain :: function() int {{\n    return if read(holder{{}}.v, 3) then 7 else 1\n}}\n", 'e0301'))


def programs():
    return MADE
