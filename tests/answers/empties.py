"""tests/answers/empties.py: a constant record with a part that holds no value of a type an interface is in, before,
between and after a field of every kind, wherever a constant record can stand. `main` gives 7, or 100 + the number of
the first field that isn't as it was written.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 1558
MADE = []
HEAD = """meter :: interface { advance :: mutable function() int, name :: function() string }
handle :: distinct meter
kind :: enum { one, two, three }
spot :: struct { x int, y float64 }
held :: struct { m meter, n int }
pair_of :: struct { a meter, b string, c meter }
plain :: struct { m ?meter, n int = 3 }
large :: struct { m meter, cells [300]int }
choice :: enum { nothing, with(m meter), counted(n int) }
box[T] :: struct { v T, n int = 6 }
fault :: enum { broken, late }

"""
# a part: type, the value written, whether x is as written
S = {
    "meter": ("?meter", "none", "{x} == none"),
    "handle": ("?handle", "none", "{x} == none"),
    "held": ("?held", "none", "{x} == none"),
    "pair": ("?pair_of", "none", "{x} == none"),
    "twice": ("??meter", "none", "{x} == none"),
    "fixed": ("[2]?meter", "[none, none]", "({x}[0] == none && {x}[1] == none)"),
    "of_fixed": ("?[3]meter", "none", "{x} == none"),
    "choice": ("choice", "choice.nothing", "is_nothing({x})"),
    "counted": ("choice", "choice.counted(4)", "count_of({x}) == 4"),
    "list": ("[]?meter", "[none, none]", "({x}.length() == 2 && {x}[1] == none)"),
    "empty_list": ("[]meter", "[]meter{}", "{x}.length() == 0"),
    "map": ("[string: ?meter]", '["a": none]', "{x}.length() == 1"),
    "empty_map": ("[string: meter]", "[string: meter]{}", "{x}.length() == 0"),
    "plain": ("plain", "plain{}", "({x}.m == none && {x}.n == 3)"),
    "maybe_plain": ("?plain", "plain { .n = 5 }", "n_of({x}) == 5"),
    "box": ("box[?meter]", "box[?meter] { .v = none }", "({x}.v == none && {x}.n == 6)"),
    "large": ("?large", "none", "{x} == none"),
    "list_of": ("[]plain", "[plain{}, plain { .n = 8 }]", "({x}[0].n == 3 && {x}[1].n == 8)"),
    "opt_list": ("?[]meter", "none", "{x} == none"),
}
F = {
    "int": ("int", "4", "{x} == 4"),
    "uint8": ("uint8", "200", "{x} == 200"),
    "float64": ("float64", "2.5", "{x} == 2.5"),
    "int64": ("int64", "5000000000", "{x} == 5000000000"),
    "bool": ("bool", "true", "{x}"),
    "string": ("string", '"ab"', '{x} == "ab"'),
    "ints": ("[]int", "[4, 5]", "{x} == [4, 5]"),
    "map": ("[string: int]", '["k": 3]', '({x}["k"] ?? 0) == 3'),
    "vec3": ("vec3", "vec3(1.0, 2.0, 3.0)", "{x} == vec3(1.0, 2.0, 3.0)"),
    "mat3": ("mat3", "mat3{}", "{x} == mat3{}"),
    "kind": ("kind", "kind.two", "{x} == kind.two"),
    "spot": ("spot", "spot { .x = 2, .y = 0.5 }", "{x} == spot { .x = 2, .y = 0.5 }"),
    "fixed": ("[3]int", "[7, 8, 9]", "{x}[0] + {x}[1] * {x}[2] == 79"),
    "maybe": ("?int", "6", "{x} == 6"),
    "maybe_text": ("?string", '"q"', '{x} == "q"'),
    "no_text": ("?string", "none", "{x} == none"),
    "no_list": ("?[]int", "none", "{x} == none"),
    "strings": ("[]string", '["x", "yz"]', '{x} == ["x", "yz"]'),
}
HELP = """is_nothing :: function(c choice) bool {
    return match c {
        .nothing => true
        _ => false
    }
}

count_of :: function(c choice) int {
    return match c {
        .counted(n) => n
        _ => -1
    }
}

n_of :: function(p ?plain) int {
    return if p != none then must(p).n else -1
}

"""


def rec(parts, defaults):
    return "rec :: struct { " + ", ".join(f"p{i} {t[0]}" + (f" = {t[1]}" if defaults else "") for i, t in enumerate(parts)) + " }\n"


def lit(parts):
    return "rec { " + ", ".join(f".p{i} = {t[1]}" for i, t in enumerate(parts)) + " }"


def check(parts):
    return "holds :: function(r rec) int {\n" + "".join(f"    if !({t[2].replace('{x}',f'r.p{i}')}) {{\n        return {100+i}\n    }}\n" for i, t in enumerate(parts)) + "    return 7\n}\n\n"


# where the record stands: declarations, main's body, the value given to holds
P = {
    "constant": ("C :: @\n", "", "C"),
    "local": ("", "r := @", "r"),
    "listed": ("", "l := [@, @]", "l[1]"),
    "listed_constant": ("C :: [@, @]\n", "", "C[1]"),
    "fixed": ("three :: struct { l [3]rec }\nC :: three { .l = [@, @, @] }\n", "", "C.l[2]"),
    "mapped": ('C :: ["a": @, "b": @]\n', "r := C[\"b\"] ?? must(C[\"a\"])", "r"),
    "nested": (
        "outer :: struct { a int, r rec, z string }\nC :: outer { .a = 1, .r = @, .z = \"end\" }\n",
        "if C.z != \"end\" || C.a != 1 {\n        return 90\n    }",
        "C.r",
    ),
    "optional": ("outer :: struct { r ?rec, z int }\nC :: outer { .r = @, .z = 5 }\n", "if C.z != 5 {\n        return 91\n    }", "must(C.r)"),
    "payload": ("one_of :: enum { none_of, some_of(r rec, z int) }\nC :: one_of.some_of(@, 5)\n", "", "part_of(C)"),
    "made": (
        "make :: function(n int) rec {\n    r := @\n    return if n == 1 then r else rec_of()\n}\n\nrec_of :: function() rec {\n    return @\n}\n\nC :: make(1)\nD :: make(2)\n",
        "if holds(D) != 7 {\n        return 92\n    }",
        "C",
    ),
    "argument": ("", '', "@"),
    "twice": ("C :: [[@], [@, @]]\n", "", "C[1][1]"),
    "captured": ("", "r := @\n    l := []rec{}\n    l.push(r)\n    l.push(@)", "l[1]"),
    "loop": ("", "total := 0\n    for r in [@, @, @] {\n        total += holds(r)\n    }\n    if total != 21 {\n        return total\n    }", "@"),
}


def program(parts, defaults):
    r = lit(parts) if not defaults else "rec{}"
    return HEAD + rec(parts, defaults) + "\n" + HELP + check(parts), r


def w(name, parts, place, defaults):
    t, r = program(parts, defaults)
    d, b, v = P[place]
    if place == "payload":
        d += "\npart_of :: function(c one_of) rec {\n    return match c {\n        .some_of(r, _) => r\n        _ => rec_of()\n    }\n}\n\nrec_of :: function() rec {\n    return @\n}\n"
    MADE.append(program_t(name, t + (d + "\n" if d else "").replace("@", r) + "main :: function() int {\n" + ("    " + b.replace("@", r) + "\n" if b else "") + f"    return holds({v.replace('@',r)})\n}}\n", 7))


ALL = list(F.values())
for s, part in S.items():
    # each part between two fields of each kind, the places in turn, so every pair and every place is met
    for i, (f, field) in enumerate(F.items()):
        for k in range(3):
            place = list(P)[(i * 3 + k + list(S).index(s)) % len(P)]
            w(f"{s}-{f}-{place}", [field, part, field], place, False)
    # each place by a record with the part between fields of every kind, written and by default
    whole = [x for g in ALL for x in (part, g)] + [part]
    for place in P:
        w(f"{s}-all-{place}", whole, place, False)
        w(f"{s}-default-{place}", whole, place, True)


def programs():
    return MADE
