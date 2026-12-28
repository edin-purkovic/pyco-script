"""tests/answers/compound_steps.py: every spelling of a place that a `&mutable` argument or a mutating method's receiver
may have, beside a string's += of the same variable. 04: the target is read before the piece and written after it. Each
piece writes "z" and gives "b", and the target begins "a", so it is "ab" everywhere.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 264
MADE = []


def sc(s):
    t = 0
    for c in s:
        t = t * 31 + ord(c) - 96
    return t


H = '''score :: function(text string) int {
    total := 0
    for character in text { total = total * 31 + character - 96 }
    return total
}

change :: function(&mutable text string) string {
    text = "z"
    return "b"
}

fill :: function(&mutable list span[string]) string {
    for index in 0 ..< list.length() { list[index] = "z" }
    return "b"
}

pen :: struct { ink string, inks []string, pair [3]string }

pen.next :: mutable function() string {
    this.ink = "z"
    this.inks[1] = "z"
    this.pair[1] = "z"
    return "b"
}

ink_all :: function(&mutable list span[pen]) string {
    for index in 0 ..< list.length() { list[index] = pen { .ink = "z", .inks = ["z", "z", "z"], .pair = ["z", "z", "z"] } }
    return "b"
}

made :: function() pen { return pen { .ink = "a", .inks = ["a", "a", "a"], .pair = ["a", "a", "a"] } }

'''
SPAN = '''through :: function(&mutable list span[string]) string { return fill(&mutable list[0 ..< 2]) }

'''


def w(name, body, extra="", want=sc("ab")):
    want = "e0510" if name.startswith(("slice_slice", "slice_elem")) else "e0609" if name.startswith("method_slice_elem") else "e0413" if name.startswith("target_slice") else want
    MADE.append(program_t(name, H + extra + "main :: function() int {\n" + "".join("    " + l + "\n" for l in body.strip("\n").split("\n")) + "}\n", want))


ROOTS = {
    "list": ('held := ["a", "a", "a"]\n', 'held'),
    "fixed": ('held := made().pair\n', 'held'),
    "field": ('held := made()\n', 'held.inks'),
    "field_fixed": ('held := made()\n', 'held.pair'),
    "deep": ('held := [made(), made()]\n', 'held[1].inks'),
    "deep_fixed": ('held := [made(), made()]\n', 'held[1].pair'),
}
WRITES = {
    "slice": 'fill(&mutable @[0 ..< 2])',
    "slice_to_end": 'fill(&mutable @[1 ..< @.length()])',
    "slice_closed": 'fill(&mutable @[0 ..= 1])',
    "through": 'through(&mutable @)',
    "through_slice": 'through(&mutable @[0 ..< 3])',
    "slice_slice": 'fill(&mutable @[0 ..< 3][1 ..< 2])',
    "slice_elem": 'change(&mutable @[0 ..< 2][1])',
    "whole": 'fill(&mutable @)',
    "nested": 'change(&mutable @[if fill(&mutable @[0 ..< 2]) == "b" then 1 else 0])',
    "index": '["b", "b"][fill(&mutable @[0 ..< 2]).length()]',
    "if": 'if true then fill(&mutable @[0 ..< 2]) else "n"',
    "text": '"{fill(&mutable @[0 ..< 2])}"',
    "joined": '"" + fill(&mutable @[0 ..< 2])',
}
for r, (pre, path) in ROOTS.items():
    for k, piece in WRITES.items():
        w(f"{k}-{r}", f"{pre}{path}[1] += {piece.replace('@', path)}\nreturn score({path}[1])", SPAN)
P = 'held := [made(), made()]\n'
for f in ("ink", "inks[1]", "pair[1]"):
    t = f.split("[")[0]
    w(f"boxes_slice-{t}", P + f'held[1].{f} += ink_all(&mutable held[0 ..< 2])\nreturn score(held[1].{f})')
    w(f"method_slice_elem-{t}", P + f'held[1].{f} += held[0 ..< 2][1].next()\nreturn score(held[1].{f})')
    w(f"method-{t}", P + f'held[1].{f} += held[1].next()\nreturn score(held[1].{f})')
    w(
        f"param-{t}",
        P + f'return run(&mutable held)',
        f'run :: function(&mutable list span[pen]) int {{\n    list[1].{f} += ink_all(&mutable list[0 ..< 2])\n    return score(list[1].{f})\n}}\n\n',
    )
    w(
        f"param_of_slice-{t}",
        P + f'return run(&mutable held[1 ..< 2])',
        f'run :: function(&mutable list span[pen]) int {{\n    list[0].{f} += ink_all(&mutable list[0 ..< 1])\n    return score(list[0].{f})\n}}\n\n',
    )
    w(
        f"generic-{t}",
        P + f'return run(&mutable held, 1)',
        f'run :: function[T](&mutable list span[pen], spare T) int {{\n    list[1].{f} += ink_all(&mutable list[0 ..< 2])\n    return score(list[1].{f})\n}}\n\n',
    )
    w(f"loop-{t}", P + f'total := 0\nfor &mutable each in held {{\n    each.{f} += each.next()\n    total = score(each.{f})\n}}\nreturn total')
    w(
        f"call_through-{t}",
        P + f'return run(&mutable held, ink_all)',
        f'run :: function(&mutable list span[pen], writer function(&mutable span[pen]) string) int {{\n    list[1].{f} += writer(&mutable list[0 ..< 2])\n    return score(list[1].{f})\n}}\n\n',
    )
    w(f"target_slice-{t}", P + f'held[0 ..< 2][1].{f} += held[1].next()\nreturn score(held[1].{f})')
    w(
        f"this_{t}",
        'held := made()\nreturn held.run()',
        f'pen.run :: mutable function() int {{\n    this.{t if t != "ink" else "inks"}[1] += fill(&mutable this.{t if t != "ink" else "inks"}[0 ..< 2])\n    return score(this.{t if t != "ink" else "inks"}[1])\n}}\n\n',
    )
# What else asks whether a variable is written: a by-value loop's snapshot (11), a value read before a call that writes
# it (04), a local whose value is known, a deferred write
N = '''zero :: function(&mutable list span[int]) int {
    for index in 0 ..< list.length() { list[index] = 0 }
    return 1
}

holder :: struct { cells [3]int, list []int }

sum :: function(list []int) int {
    total := 0
    for value in list { total = total * 10 + value }
    return total
}

sum3 :: function(list [3]int) int { return list[0] * 100 + list[1] * 10 + list[2] }

'''
KIND = {
    "list": ('held := [4, 5, 6]\n', 'held', 'sum'),
    "fixed": ('held := [3]int{}\nheld[0] = 4\nheld[1] = 5\nheld[2] = 6\n', 'held', 'sum3'),
    "field": ('held := holder { .cells = [4, 5, 6], .list = [4, 5, 6] }\n', 'held.list', 'sum'),
    "field_fixed": ('held := holder { .cells = [4, 5, 6], .list = [4, 5, 6] }\n', 'held.cells', 'sum3'),
}
for k, (pre, path, of) in KIND.items():
    for z, cut in (("part", f"{path}[0 ..< 3]"), ("all", f"{path}[0 ..< {path}.length()]"), ("tail", f"{path}[1 ..< 3]")):
        left = 456 if z != "tail" else 456
        w(
            f"loop_value-{k}-{z}",
            f"{pre}total := 0\nfor value in {path} {{\n    total = total * 10 + value\n    total += zero(&mutable {cut}) - 1\n}}\nreturn total",
            N,
            456,
        )
        w(
            f"loop_pair-{k}-{z}",
            f"{pre}total := 0\nfor index, value in {path} {{\n    total = total * 10 + value + index\n    total += zero(&mutable {cut}) - 1\n}}\nreturn total",
            N,
            468,
        )
        w(f"copy-{k}-{z}", f"{pre}kept := {path}\nspare := zero(&mutable {cut})\nreturn {of}(kept) * spare", N, 456)
        w(f"read_before-{k}-{z}", f"{pre}return {of}({path}) + zero(&mutable {cut}) - 1", N, 456)
        w(f"read_elem_before-{k}-{z}", f"{pre}return {path}[1] * 10 + zero(&mutable {cut}) + {path}[1]", N, 51)
        w(f"whole_before-{k}-{z}", f"{pre}before, after := {path}, zero(&mutable {cut})\nreturn {of}(before) * after", N, 456)
        w(f"compound-{k}-{z}", f"{pre}{path}[1] += zero(&mutable {cut})\nreturn {path}[1]", N, 6)
        w(
            f"literal-{k}-{z}",
            f"{pre}both := ({path}, zero(&mutable {cut}))\nreturn {of}(both.0) * both.1" if False else f"{pre}three := [{of}({path}), zero(&mutable {cut}), {of}({path})]\nreturn three[0] - three[2]",
            N,
            456 - (0 if z != "tail" else 400),
        )
        w(f"after-{k}-{z}", f"{pre}spare := zero(&mutable {cut})\nreturn {of}({path}) * spare", N, 0 if z != "tail" else 400)
        w(
            f"defer-{k}-{z}",
            f"{pre}return run()",
            N + f"run :: function() int {{\n    " + pre.replace("\n", "\n    ") + f"defer {{\n        spare := zero(&mutable {cut})\n        {path}[0] += spare\n    }}\n    return {of}({path})\n}}\n\n",
            456,
        )
        w(
            f"held_ref-{k}-{z}",
            f"{pre}total := 0\nfor &mutable value in {path} {{\n    total += zero(&mutable {cut}) + value\n}}\nreturn total",
            N,
            "e1101",
        )
        w(
            f"two_args-{k}-{z}",
            f"{pre}return two(&mutable {cut}, {path}[1])",
            N + "two :: function(&mutable list span[int], value int) int {\n    list[0] = 0\n    list[1] = 0\n    return value\n}\n\n",
            5,
        )
        w(
            f"two_refs-{k}-{z}",
            f"{pre}return two(&mutable {cut}, {path}[0 ..< 1])",
            N + "two :: function(&mutable list span[int], &value span[int]) int {\n    list[0] = 0\n    return value[0]\n}\n\n",
            "e0511",
        )


def programs():
    return MADE
