"""tests/answers/compound.py: a compound assignment whose value changes its target, every type by every kind of target
by every way of changing it, against 04: the target is read before the value and written after it. Each case is a
function that says whether it ended right; a program holds 24, and its `main` gives the wrong ones' bits.

Written by the compiler's author from the specification."""
import re
from program import program_t

COUNT = 10
CASES = 24
MADE = []
M = lambda *c: "mat3(" + ", ".join(f"vec3({x}.0, {x}.0, {x}.0)" for x in c) + ")"
# type: (written, start, set by the call, given by the call, operator, start op given)
TYPES = {
    "int": ("int", "5", "90", "3", "+=", "8"),
    "uint8": ("uint8", "uint8(5)", "uint8(90)", "uint8(3)", "-=", "uint8(2)"),
    "float": ("float", "1.5", "9.0", "2.0", "*=", "3.0"),
    "string": ("string", '"a"', '"z"', '"b"', "+=", '"ab"'),
    "vec3": ("vec3", "vec3(1.0, 2.0, 3.0)", "vec3(9.0, 9.0, 9.0)", "vec3(1.0, 1.0, 1.0)", "+=", "vec3(2.0, 3.0, 4.0)"),
    "ivec2": ("ivec2", "ivec2(1, 2)", "ivec2(9, 9)", "ivec2(1, 1)", "-=", "ivec2(0, 1)"),
    "mat3": ("mat3", M(1, 2, 3), M(9, 9, 9), M(1, 1, 1), "+=", M(2, 3, 4)),
}


def targets(t, start):
    # name: (declarations, the root's type, its start, the path to the target)
    inner = f"{t}_inner :: struct {{ other int, at {t} }}\n\n"
    outer = f"{t}_outer :: struct {{ other int, held {t}_inner, list []{t}, rows []{t}_inner, fixed [2]{t} }}\n\n"
    made = f"{t}_inner {{ .at = {start} }}"
    full = f"{t}_outer {{ .held = {made}, .list = [{start}, {start}], .rows = [{made}, {made}], .fixed = [{start}, {start}] }}"
    return (
        inner + outer,
        {
            "variable": (t, start, ""),
            "field": (f"{t}_inner", made, ".at"),
            "nested": (f"{t}_outer", full, ".held.at"),
            "element": (f"[]{t}", f"[{start}, {start}]", "[1]"),
            "fixed": (f"[2]{t}", f"[2]{t}{{}}", "[1]"),
            "field of element": (f"[]{t}_inner", f"[{made}, {made}]", "[1].at"),
            "element of field": (f"{t}_outer", full, ".list[1]"),
            "field of element of field": (f"{t}_outer", full, ".rows[1].at"),
            "fixed element of field": (f"{t}_outer", full, ".fixed[1]"),
            "element of element": (f"[][]{t}", f"[[{start}, {start}], [{start}, {start}]]", "[1][1]"),
        },
    )


cases, declared = [], []
for t, (written, start, other, given, op, right) in TYPES.items():
    head, kinds = targets(t, start)
    declared.append(head)
    for kind, (root, made, path) in kinds.items():
        n = len(cases)
        grows = root.startswith("[]")
        extra = ("    root.push(root[0])\n" if grows else "") + ("    root.list.push(root.list[0])\n    root.rows.push(root.rows[0])\n" if root == f"{t}_outer" else "")
        change = f"change_{n} :: function(&mutable root {root}) {written} {{\n    root{path} = {other}\n{extra}    return {given}\n}}\n\n"
        for way in ("local", "parameter", "loop", "method"):
            if way == "loop" and not grows and not root.startswith("[2]"):
                continue
            k = len(cases)
            setup = f"    root{path} = {start}\n"
            if way == "local":
                body = f"case_{k} :: function() bool {{\n    root := {made}\n{setup}    root{path} {op} change_{n}(&mutable root)\n    return root{path} == {right}\n}}\n\n"
            elif way == "parameter":
                body = f"by_{k} :: function(&mutable root {root}) {{\n    root{path} {op} change_{n}(&mutable root)\n}}\n\ncase_{k} :: function() bool {{\n    root := {made}\n{setup}    by_{k}(&mutable root)\n    return root{path} == {right}\n}}\n\n"
            elif way == "loop":
                # the loop's element, which holds its array: the call takes the element itself
                item, rest = root[2:] if root.startswith("[]") else root[3:], path[3:]
                body = f"item_{k} :: function(&mutable item {item}) {written} {{\n    item{rest} = {other}\n    return {given}\n}}\n\ncase_{k} :: function() bool {{\n    root := {made}\n{setup}    for &mutable item in root {{\n        item{rest} = {start}\n        item{rest} {op} item_{k}(&mutable item)\n    }}\n    return root{path} == {right}\n}}\n\n"
            else:
                # a method that writes what it is called on, and a target through `this`
                holder = f"holder_{k}"
                body = f"{holder} :: struct {{ root {root} }}\n\n{holder}.next :: mutable function() {written} {{\n    this.root{path} = {other}\n    return {given}\n}}\n\n{holder}.run :: mutable function() {{\n    this.root{path} {op} this.next()\n}}\n\ncase_{k} :: function() bool {{\n    held := {holder} {{ .root = {made} }}\n    held.root{path} = {start}\n    held.run()\n    return held.root{path} == {right}\n}}\n\n"
            cases.append((f"{t}, {kind}, {way}", (change if way == "local" else "") + body, n, change))


def program(part):
    needed = {}
    text = "".join(declared)
    for _, body, n, change in part:
        needed[n] = change
    text += "".join(needed.values()) + "".join(body.replace(change, "") for _, body, _, change in part)
    ids = [re.search(r"case_(\d+) ::", body)[1] for _, body, _, _ in part]
    return text + "main :: function() int {\n    wrong := 0\n" + "".join(f"    if !case_{k}() {{\n        wrong |= 1 << {at}\n    }}\n" for at, k in enumerate(ids)) + "    return wrong\n}\n"


def wrong_of(part):
    return lambda bits: "; ".join(case[0] for at, case in enumerate(part) if bits >> at & 1)


for at in range(0, len(cases), CASES):
    MADE.append(program_t(f"compound-{at}", program(cases[at:at + CASES]), 0, wrong_of(cases[at:at + CASES])))


def programs():
    return MADE
