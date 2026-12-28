"""tests/answers/distinct_literals.py: a literal converted to a distinct type, in each form an argument can hold one,
each compared with the conversion of the same value given its type by a function's result. `main` gives 0, or the number
of the first that is wrong; a literal the type can't take is a program of its own, refused.

Written by the compiler's author from the specification."""
from program import program_t

COUNT = 77
MADE = []
# each: the base's type, a literal of two values, the values' type
ROOTS = {
    "fixed": ("[2]int", "[{a}, {b}]", "int"),
    "list": ("[]uint8", "[{a}, {b}]", "uint8"),
    "map": ("[string: uint8]", '["a": {a}, "b": {b}]', "uint8"),
    "keys": ("[uint8: string]", '[{a}: "x", {b}: "y"]', "uint8"),
    "maybe": ("?[2]int", "[{a}, {b}]", "int"),
    "maybelist": ("?[]uint8", "[{a}, {b}]", "uint8"),
    "maybemap": ("?[string: int64]", '["a": {a}, "b": {b}]', "int64"),
    "rows": ("[][2]int", "[[{a}, {b}], [{b}, {b}]]", "int"),
    "floats": ("[2]float", "[{a}, {b}]", "float"),
    "strings": ("[2]string", "[{a}, {b}]", "string"),
    "again": ("held", "[{a}, {b}]", "uint8"),
}


def write(name, answer, text):
    MADE.append(program_t(name, text, answer))


for name, (base, lit, t) in ROOTS.items():
    one, two = ('"p"', '"q"') if t == "string" else ("9", "8")
    given = (lambda v: v) if t == "string" else (lambda v: f"{t}({v})")
    for content, a, b in (("const", one, two), ("live", "x", "y"), ("mixed", "x", two), ("back", one, "y"), ("waits", f"(if c then {one} else {two})", two)):
        L = lit.format(a=a, b=b)
        other = lit.format(a=two, b=one if name == "keys" else two)
        typed = lit.format(a="x", b="y")
        plain = "[]uint8" if base == "held" else base
        head = f"held :: distinct []uint8\n\nkept :: distinct {base}\n\nbase :: function(x {t}, y {t}) {plain} {{\n    return {typed}\n}}\n\ntwin :: function(x {t}, y {t}) kept {{\n    return kept({'held(base(x, y))' if base == 'held' else 'base(x, y)'})\n}}\n\n"
        forms = [
            f"kept({L})",
            f"kept(({L}))",
            f"kept(if c then {L} else {other})",
            f"kept((if !c then {other} else {L}))",
            f"kept(match n {{\n        1 => {L}\n        _ => {other}\n    }})",
            f"kept(if c then (if n == 1 then {L} else {other}) else {other})",
            f"kept(if c then ({L}) else ({other}))",
        ]
        if name == "maybemap" and content in ("live", "mixed", "back"):
            forms = [forms[0], forms[1], None, None, "kept(w0)"]  # typed, so no arm of its own is wrapped
        optional = base.startswith("?")
        of = (lambda f: f"back({f})") if optional else (lambda f: f)  # a distinct optional has no `==` (16)
        head += f"back :: {base}\n\n" if optional else ""
        body = "".join(f"    if {of(f if 'match' not in f else 'm')} != {of('w')} {{\n        return {i}\n    }}\n" for i, f in enumerate(forms, 1) if f and "w0" not in f)
        write(
            f"{name}-{content}",
            0,
            head + f"at :: function(c bool, n int, x {t}, y {t}) int {{\n    w := twin(x, y)\n    m := {forms[4] if 'w0' not in forms[4] else 'w'}\n{body}    return 0\n}}\n\nmain :: function() int {{\n    n := 1\n    return at(n == 1, n, {given(one)}, {given(two)})\n}}\n",
        )
    tail = f"at :: function(c bool, x {t}, n int64) bool {{\n    _ = c\n    _ = x\n    _ = n\n    return kept(@) == kept(@)\n}}\n\nmain :: function() int {{\n    return 0\n}}\n"
    head = f"held :: distinct []uint8\n\nkept :: distinct {base}\n\n"
    if "[2]" in base and name != "rows":
        for form, code in ((f"[x, x, x]", "e0902"), (f"([x])", "e0902"), (f"if c then [x] else [x, x]", "e0902")):
            write(f"{name}-count{len(MADE)}", code, head + tail.replace("@", form))
    if t == "uint8" and name in ("list", "maybelist"):
        for form, code in (("[300, x]", "e0304"), ("([300, 1])", "e0304"), ("if c then [300] else [1]", "e0304"), ("if c then [n] else [n]", "e0310"), ('if c then ["a"] else ["b"]', "e0310")):
            write(f"{name}-refused{len(MADE)}", code, head + tail.replace("@", form))


def programs():
    return MADE
