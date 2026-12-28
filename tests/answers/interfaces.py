"""tests/answers/interfaces.py: a struct with a part that may hold an interface's value and holds none, between two
parts of every kind, its defaults a constant's: read in a list, a fixed array, a map, an optional, an enum's payload and
a constant, by a constant index and one found in the run. `main` gives 0, or a bit for each place that is wrong.

Written by the compiler's author from the specification."""
from program import program_t

COUNT = 2916
MADE = []
HEAD = """counter :: interface {
    value :: function() int,
}

tally :: struct { count int }

tally.value :: function() int {
    return this.count
}

holder :: struct { item counter, tag int }
kind :: enum { held(item counter, more int), blank, wide(text string, n int) }
deep :: struct { spare ?counter, n int }

read_kind :: function(k kind) int {
    return match k {
        .held(item, more) => 1000
        .blank => 3
        .wide(text, n) => text.length() * 10 + n
    }
}

"""
I = {
    "spare": ("?counter", "none", "(if {} == none then 1 else 700)", 1),
    "holder": ("?holder", "none", "(if {} == none then 2 else 700)", 2),
    "blank": ("kind", "kind.blank", "read_kind({})", 3),
    "wide": ("kind", "kind.wide(\"abc\", 4)", "read_kind({})", 34),
    "twice": ("??counter", "none", "(if {} == none then 5 else 700)", 5),
    "fixed": ("[2]?counter", "[none, none]", "(if {0}[0] == none && {0}[1] == none then 6 else 700)", 6),
    "deep": ("?deep", "deep { .n = 8 }", "({}?.n ?? 700)", 8),
    "list": ("[]?counter", "[none, none, none]", "({0}.length() + (if {0}[2] == none then 4 else 700))", 7),
    "empty": ("?kind", "none", "(if {} == none then 11 else 700)", 11),
}
N = {
    "tiny": ("int8", "9", "int({})", 9),
    "long": ("int64", "12", "int({})", 12),
    "text": ("string", "\"hello\"", "{}.length()", 5),
    "ints": ("[]int", "[13, 14]", "({0}.length() + {0}[1])", 16),
    "pair": ("[2]int16", "[15, 16]", "int({}[1])", 16),
    "map": ("[string: int]", "[\"k\": 17]", "({}[\"k\"] ?? 700)", 17),
    "vec": ("vec3", "vec3 { .x = 1.0, .y = 18.0, .z = 2.0 }", "int({}.y)", 18),
    "maybe": ("?string", "\"xy\"", "({} ?? \"\").length()", 2),
    "yes": ("bool", "true", "(if {} then 19 else 700)", 19),
}
A = {**I, **N}
for x in A:
    for i in I:
        for y in A:
            f = [A[x], A[i], A[y]]
            t = HEAD + "row :: struct {\n" + "".join(f"    f{k} {v[0]} = {v[1]},\n" for k, v in enumerate(f)) + "}\n\nbox :: enum { nothing, one(item row, n int) }\n\n"
            t += "read :: function(r row) int {\n    return " + f[0][2].format("r.f0") + " * 10000 + " + f[1][2].format("r.f1") + " * 100 + " + f[2][2].format("r.f2") + "\n}\n\n"
            want = f[0][3] * 10000 + f[1][3] * 100 + f[2][3]
            t += "made_fixed :: function() [2]row {\n    return [row{}, row{}]\n}\n\nmade_maybe :: function() ?row {\n    return row{}\n}\n\n"
            t += "LIST :: [row{}, row{}]\nONE :: row{}\n\nmain :: function() int {\n    n := 1\n    list := [row{}, row{}]\n    fixed := made_fixed()\n    map := [\"a\": row{}, \"b\": row{}]\n    maybe := made_maybe()\n    item := box.one(row{}, 21)\n    rows := [[row{}], [row{}, row{}]]\n    bad := 0\n"
            for k, e in enumerate(["list[0]", "list[n]", "fixed[n]", "LIST[0]", "LIST[n]", "ONE", "(maybe ?? list[0])", "rows[1][n]", "row{}"]):
                t += f"    if read({e}) != {want} {{\n        bad += {1 << k}\n    }}\n"
            t += f"    if got := map[\"b\"] {{\n        if read(got) != {want} {{\n            bad += 512\n        }}\n    }} else {{\n        bad += 1024\n    }}\n"
            t += f"    good := match item {{\n        .nothing => false\n        .one(r, m) => read(r) == {want} && m == 21\n    }}\n    if !good {{\n        bad += 2048\n    }}\n    return bad\n}}\n"
            MADE.append(program_t(f"{x}-{i}-{y}", t, 0))


def programs():
    return MADE
