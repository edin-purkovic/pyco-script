"""tests/answers/prefixes.py: a chain that starts with constants, which the compiler folds, before an operand of every
family: each beside its twin with the prefix in parentheses. 7 when they are equal.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 1372
MADE = []
FL = [
    "2.0 * 3.0 *",
    "1.0 + 2.0 +",
    "6.0 / 2.0 *",
    "2.0 * math.PI *",
    "-2.0 * 3.0 *",
    "TWO_F * 3.0 *",
    "2.0 * 3.0 * 0.5 *",
    "2 * 3.0 *",
    "7 / 2 *",
    "3.0 - 1.0 -",
    "6.0 / 2.0 /",
    "2.0 * INNER *",
]
IN = ["2 * 3 *", "1 + 2 +", "7 / 2 *", "TWO * 3 *", "-2 * 3 *", "2 * 3 * 5 *", "5 - 1 -", "60 / 2 /", "7 % 4 *", "2 * INNER_I *"]
F = {
    "vec2": ("vec2(1.5, 2.0)", FL),
    "vec3": ("vec3(1.5, 2.0, 4.0)", FL),
    "vec4": ("vec4(1.5, 2.0, 4.0, 0.5)", FL),
    "ivec2": ("ivec2(3, 4)", IN),
    "ivec3": ("ivec3(3, 4, 5)", IN),
    "ivec4": ("ivec4(3, 4, 5, 6)", IN),
    "quat": ("quat(0.5, 0.5, 0.5, 0.5)", [f for f in FL if f.endswith("*")]),
    "mat3": ("mat3(vec3(1.0, 2.0, 0.0), vec3(0.5, 1.0, 0.0), vec3(3.0, 0.0, 1.0))", [f for f in FL if f.endswith("*")]),
    "mat4": (
        "mat4(vec4(1.0, 2.0, 0.0, 0.0), vec4(0.5, 1.0, 0.0, 0.0), vec4(3.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0))",
        [f for f in FL if f.endswith("*")],
    ),
    "color": ("color(vec4(1.5, 2.0, 4.0, 0.5))", []),
    "float": ("1.5", FL),
    "float64": ("float64(1.5)", [f for f in FL if "PI" not in f]),
    "int": ("3", IN),
    "uint8": ("uint8(1)", [f for f in IN if "-2" not in f]),
    "int64": ("int64(3)", IN),
    "meters": ("meters(1.5)", [f for f in FL if "PI" not in f]),
    "apples": ("apples(3)", IN),
    "string": ('"xyz"', ['"a" + "b" +', 'AB + "c" +', '"a" + AB + "c" +', '"{TWO}" + "b" +']),
}


def w(name, body, extra=""):
    MADE.append(program_t(name, "import math\n\nTWO :: 2\nTWO_F :: 2.0\nAB :: \"ab\"\nmeters :: distinct float\napples :: distinct int\ncolor :: distinct vec4\n\npart :: struct { v @, l []@ }\n\n".replace("@", body[0]) + extra + "main :: function() int {\n    _ = math.PI\n" + "".join("    " + l + "\n" for l in body[1].split("\n")) + "}\n", 7))


for t, (make, chains) in F.items():
    for i, c in enumerate(chains):
        if t[-1] in "234" and t != "float64" and t != "int64" and c[-1] in "+-":
            continue
        op = c.rsplit(" ", 1)[1]
        k = c.rsplit(" ", 1)[0]
        I = "    INNER :: 3.0\n    INNER_I :: 3\n    _ = INNER\n    _ = INNER_I\n"
        def pair(x, after=""):
            return f"{k} {op} {x}{after}", f"({k}) {op} {x}{after}"
        inner = I.replace("    ", "", 1).replace("\n    ", "\n").rstrip("\n")
        for p, (pre, x, after) in {"local": (f"v := {make}", "v", ""), "field": (f"p := part {{ .v = {make}, .l = [{make}] }}", "p.v", ""), "element": (f"p := part {{ .v = {make}, .l = [{make}] }}", "p.l[0]", ""), "longer": (f"v := {make}", "v", (" + v" if t in("string",) or op in "+-" else " * v" if t not in("mat3", "mat4", "quat") else " * v"))}.items():
            a, b = pair(x, after)
            w(f"{t}-{i}-{p}", (t, f"{inner}\n{pre}\nleft := {a}\nright := {b}\nreturn if left == right then 7 else 1"))
        a, b = pair("v")[0], pair("u")[1]
        w(f"{t}-{i}-assigned", (t, f"{inner}\nv := {make}\nu := v\nv = {a}\nu = {b}\nreturn if u == v then 7 else 1"))
        if op == "*" and t not in("quat", "mat3", "mat4", "string"):
            w(f"{t}-{i}-compound", (t, f"{inner}\nv := {make}\nu := v\nv += {a}\nu += {b}\nreturn if u == v then 7 else 1"))
        a, b = pair("v")
        w(
            f"{t}-{i}-generic",
            (t, f"return same(1, {make})"),
            f"same :: function[Z](_z Z, v {t}) int {{\n{I}    left := {a}\n    right := {b}\n    return if left == right then 7 else 1\n}}\n\n",
        )
        w(
            f"{t}-{i}-constant",
            (t, "return FOUND"),
            f"same :: function(v {t}) int {{\n{I}    left := {a}\n    right := {b}\n    return if left == right then 7 else 1\n}}\n\nFOUND :: same({make})\n\n",
        )
        w(f"{t}-{i}-folded", (t, f"{inner}\nleft := {k} {op} {make}\nright := ({k}) {op} {make}\nreturn if left == right then 7 else 1"))
for i, c in enumerate(IN):
    k, op = c.rsplit(" ", 1)
    if "-2" in c or "INNER" in c:
        continue
    w(
        f"T-{i}",
        ("int", "return if same(3) + same(uint8(3)) + same(int64(3)) == 21 then 7 else 1"),
        f"same :: function[T: integer](v T) int {{\n    left := {k} {op} v\n    right := ({k}) {op} v\n    return if left == right then 7 else 1\n}}\n\n",
    )


def programs():
    return MADE
