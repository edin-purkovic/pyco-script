"""tests/answers/order.py: an earlier part changed by a later one: X, then a call that gives V1 (`turn`) or V2 (`flip`)
and leaves V2 in X, then X again, in every construct with parts, by type, by the place X is, in a body and in a
constant. 04: everything evaluates left to right, so X, turn, X is V1, V1, V2. `main` gives 0, or the place of the first
construct that is wrong, 100 more for the constant's.

Written by the compiler's second reader from the specification, apart from its author's sets."""
import re
from program import program_t

COUNT = 335
MADE = []
# type: (written, first, its number, second, its number, a number read off `P`, hashable, ordered)
T = {
    "int": ("int", "7", 7, "-3", -3, "P", 1, 1),
    "int8": ("int8", "int8(100)", 100, "int8(-5)", -5, "int(P)", 1, 1),
    "u64": ("uint64", "uint64(9)", 9, "uint64(4)", 4, "int(P)", 1, 1),
    "f": ("float", "2.5", 5, "-1.5", -3, "int(P * 2.0)", 0, 1),
    "f64": ("float64", "float64(2.5)", 5, "float64(0.5)", 1, "int(P * 2.0)", 0, 1),
    "bool": ("bool", "true", 1, "false", 0, "(if P then 1 else 0)", 1, 0),
    "string": ("string", "\"abc\"", 3, "\"z\"", 1, "P.length()", 1, 1),
    "empty": ("string", "\"\"", 0, "\"zz\"", 2, "P.length()", 1, 1),
    "grade": ("grade", "grade.high", 3, "grade.low", 1, "int(P)", 1, 0),
    "lv": ("lv[int]", "lv[int].high", 4, "lv[int].low", 2, "int(P)", 1, 0),
    "reach": ("reach", "reach.found(5)", 5, "reach.nowhere", 0, "found_of(P)", 1, 0),
    "word": ("word", "word.two(\"abcd\", 5)", 45, "word.many([1, 2])", 2, "word_of(P)", 0, 0),
    "point": ("point", "point { .x = 4 }", 42, "point { .x = 1, .y = 3 }", 13, "P.x * 10 + P.y", 1, 0),
    "big": ("big", "big { .a = 3, .name = \"abc\" }", 33, "big{}", 10, "(P.a * 10 + P.name.length())", 0, 0),
    "bx": ("bx[string]", "bx[string]{ .item = \"abc\" }", 34, "bx[string]{ .item = \"q\", .n = 6 }", 16, "P.item.length() * 10 + P.n", 1, 0),
    "none": ("nothing", "nothing{}", 1, "nothing{}", 1, "(if P == nothing{} then 1 else 0)", 1, 0),
    "optint": ("?int", "opt_int(6)", 6, "?int{}", -1, "(P ?? -1)", 0, 0),
    "optstr": ("?string", "opt_str(\"abcd\")", 4, "?string{}", 0, "(P ?? \"\").length()", 0, 0),
    "optpt": ("?point", "opt_pt(5)", 5, "?point{}", -2, "(P?.x ?? -2)", 0, 0),
    "optlist": ("?[]int", "opt_list(3)", 13, "?[]int{}", 0, "(P ?? []int{}).length() * 10 + ((P ?? []int{}).last() ?? 0)", 0, 0),
    "ints": ("[]int", "[4, 5]", 25, "[1]", 11, "(P.length() * 10 + (P.last() ?? 0))", 0, 0),
    "strs": ("[]string", "[\"ab\", \"cde\"]", 23, "[\"x\"]", 11, "(P.length() * 10 + (P.last() ?? \"\").length())", 0, 0),
    "pts": ("[]point", "[point { .x = 4 }, point { .x = 5 }]", 25, "[point { .x = 1 }]", 11, "(P.length() * 10 + (P.last()?.x ?? 0))", 0, 0),
    "reaches": ("[]reach", "[reach.nowhere, reach.found(4)]", 24, "[reach.found(1)]", 11, "P.length() * 10 + found_of(must(P.last()))", 0, 0),
    "opts": ("[]?int", "[opt_int(3), ?int{}]", 23, "[?int{}]", 9, "((P[0] ?? -1) + P.length() * 10)", 0, 0),
    "trio": ("[3]int", "[3]int{}", 0, "three(4)", 15, "(P[0] + P[1] + P[2])", 0, 0),
    "pair": ("[2]string", "two(\"ab\")", 5, "[2]string{}", 0, "(P[0] + P[1]).length()", 0, 0),
    "map": ("[string: int]", "[\"a\": 4, \"b\": 5]", 25, "[\"b\": 1]", 11, "(P.length() * 10 + (P[\"b\"] ?? 0))", 0, 0),
    "lists": ("[int: []int]", "[1: [4, 5]]", 12, "[1: [6], 2: [7]]", 21, "(P.length() * 10 + must(P[1]).length())", 0, 0),
    "vec2": ("vec2", "vec2(1.0, 2.0)", 12, "vec2(3.0, 4.0)", 34, "int(P.x * 10.0 + P.y)", 0, 0),
    "vec3": ("vec3", "vec3(1.0, 2.0, 3.0)", 6, "vec3(0.0, -1.0, 0.0)", -1, "int(P.x + P.y + P.z)", 0, 0),
    "vec4": ("vec4", "vec4(1.0, 2.0, 3.0, 4.0)", 14, "vec4(5.0)", 55, "int(P.x * 10.0 + P.w)", 0, 0),
    "ivec2": ("ivec2", "ivec2(3, 4)", 34, "ivec2(-1, 0)", -10, "(P.x * 10 + P.y)", 1, 0),
    "quat": ("quat", "quat{}", 1, "quat(1.0, 2.0, 3.0, 4.0)", 14, "int(P.x * 10.0 + P.w)", 0, 0),
    "mat3": ("mat3", "mat3{}", 1, "mat3{} * 3.0", 3, "int(P.c1.y)", 0, 0),
    "mat4": ("mat4", "mat4{} * 2.0", 2, "mat4{}", 1, "int(P.c3.w)", 0, 0),
    "meters": ("meters", "meters(2.5)", 5, "meters(1.0)", 2, "int(float(P) * 2.0)", 0, 1),
    "label": ("label", "label(\"abcd\")", 4, "label(\"\")", 0, "P.length()", 1, 1),
    "spot": ("spot", "spot(point { .x = 4 })", 42, "spot(point { .x = 1, .y = 3 })", 13, "(P.x * 10 + P.y)", 1, 0),
    "cells": ("cells", "cells(three(4))", 15, "cells(three(1))", 6, "trio_sum(trio(P))", 0, 0),
    "book": ("book", "book(pages_of(5))", 25, "book(pages_of(1))", 21, "(pages(P).length() * 10 + (pages(P)[\"b\"] ?? 0))", 0, 0),
    "optopt": ("??int", "opt_opt(5)", 5, "??int{}", -1, "((P ?? ?int{}) ?? -1)", 0, 0),
}
HEAD = """grade :: enum { low = 1, high = 3 }

lv[L] :: enum { low = 2, high = 4 }

reach :: enum { nowhere, found(count int) }

word :: enum { none_said, two(text string, n int), many(list []int) }

point :: struct { x int, y int = 2 }

big :: struct { a int = 1, b int64, c float64 = 2.5, name string, list []int = [1, 2], at vec3, part point = point{}, more [2]point }

bx[I] :: struct { item I, n int = 4 }

nothing :: struct {}

trio :: [3]int

pages :: [string: int]

meters :: distinct float

label :: distinct string

spot :: distinct point

cells :: distinct trio

book :: distinct pages

found_of :: function(r reach) int {
    return match r {
        .nowhere => 0
        .found(count) => count
    }
}

word_of :: function(w word) int {
    return match w {
        .none_said => 0
        .two(text, n) => text.length() * 10 + n
        .many(list) => list.length()
    }
}

opt_int :: function(v int) ?int { return v }

opt_opt :: function(v int) ??int { return opt_int(v) }

opt_str :: function(v string) ?string { return v }

opt_pt :: function(v int) ?point { return point { .x = v } }

opt_list :: function(v int) ?[]int { return [v] }

three :: function(v int) [3]int { return [v, v + 1, v + 2] }

two :: function(v string) [2]string { return [v, v + "c"] }

pages_of :: function(v int) pages { return ["a": 4, "b": v] }

trio_sum :: function(t trio) int { return t[0] + t[1] + t[2] }

a_of :: function() TT { return V1 }

b_of :: function() TT { return V2 }

"""


# use: (definitions, body lines, its value from the two numbers a and b, what the type must be)
def fill(s, name, v1, v2, read):
    while "CODE(" in s:
        a = s.index("CODE(")
        depth = 0
        for b in range(a + 4, len(s)):
            depth += s[b] == "("
            depth -= s[b] == ")"
            if depth == 0:
                break
        s = s[:a] + "(" + read.replace("P", "\x00").replace("\x00", s[a + 5:b] if s[a + 5:b].replace("_", "").isalnum() else "(" + s[a + 5:b] + ")") + ")" + s[b + 1:]
    return s.replace("V1", v1).replace("V2", v2).replace("TT", name)


HEAD += "sized :: interface { length :: function() int }\n\nsized_of :: function(text string) sized { return text }\n\n"
T["iface"] = ("sized", "sized_of(\"abc\")", 3, "sized_of(\"z\")", 1, "P.length()", 0, 0)
del T["none"]
# place: (the root's type, its start, the path)
PLACES = {
    "var": ("TT", "V1", ""),
    "field": ("holds", "holds { .f = V1 }", ".f"),
    "elem": ("[]TT", "[V1, V1]", "[1]"),
    "elemfield": ("[]holds", "[holds { .f = V1 }, holds { .f = V1 }]", "[1].f"),
    "fixed": ("[2]TT", "both_of()", "[1]"),
    "deep": ("outer", "outer { .l = [holds { .f = V1 }] }", ".l[0].f"),
    "param": ("TT", "V1", ""),
    "this": ("holds", "holds { .f = V1 }", ".f"),
}
SUM = lambda p, q, r: f"return CODE({p}) * 10000 + CODE({q}) * 100 + CODE({r})"
aab = lambda a, b: a * 10000 + a * 100 + b
# construct: (body, wanted, needs)
U = {
    "list": ("v := [X, TURN, X]\n    " + SUM("v[0]", "v[1]", "v[2]"), aab, ""),
    "struct": ("v := tri { .p = X, .q = TURN, .r = X }\n    " + SUM("v.p", "v.q", "v.r"), aab, ""),
    "structback": ("v := tri { .r = X, .q = TURN, .p = X }\n    " + SUM("v.r", "v.q", "v.p"), aab, ""),
    "call": ("return take(X, TURN, X)", aab, ""),
    "paren": ("return take((X), TURN, (X))", aab, ""),
    "generic": ("return gtake(reads, X, TURN, X)", aab, ""),
    "value": ("return run(function(p TT, q TT, r TT) int { " + SUM("p", "q", "r") + " }, X, TURN, X)", aab, ""),
    "through": ("return take(pass(X), pass(TURN), pass(X))", aab, ""),
    "enum": (
        "return match wrap.two(X, TURN, X) {\n        .empty => 0\n        .two(p, q, r) => CODE(p) * 10000 + CODE(q) * 100 + CODE(r)\n    }",
        aab,
        "",
    ),
    "define": ("p, q, r := X, TURN, X\n    " + SUM("p", "q", "r"), aab, ""),
    "assign": ("p, q, r := V2, V2, V1\n    p, q, r = X, TURN, X\n    " + SUM("p", "q", "r"), aab, ""),
    "results": ("p, q, r := KEEPRESULTS\n    " + SUM("p", "q", "r"), aab, "results"),
    "map": ("m := [\"a\": X, \"b\": TURN, \"c\": X]\n    " + SUM("at_of(m, \"a\")", "at_of(m, \"b\")", "at_of(m, \"c\")"), aab, ""),
    "mapkey": ("m := [X: 1, FLIP: 2]\n    return (m[V1] ?? 0) * 10 + (m[V2] ?? 0)", lambda a, b: 12, "hash"),
    "eq": ("return if X == FLIP then 1 else 2", lambda a, b: 2, "eq"),
    "ne": ("return if X != TURN then 1 else 2", lambda a, b: 2, "eq"),
    "eqafter": ("return if FLIP == X then 1 else 2", lambda a, b: 1, "eq"),
    "and": ("return if X == V1 && FLIP == V2 && X == V2 then 1 else 2", lambda a, b: 1, "eq"),
    "less": ("return (if X < FLIP then 1 else 2) * 10 + (if X < X then 1 else 2)", "order", "order"),
    "opt": ("return take_opt(X, TURN, X)", aab, "opt"),
    "text": ("t := \"{X}|{TURN}|{X}\"\n    return if t == \"{V1}|{V1}|{V2}\" then 1 else 2", lambda a, b: 1, "text"),
    "tern": ("nn := grow(1)\n    return take(if nn == 2 then X else TURN, if nn == 3 then X else TURN, if nn == 2 then X else V1)", aab, ""),
    "matchvalue": (
        "nn := grow(1)\n    return take(match nn {\n        2 => X\n        _ => V2\n    }, TURN, match nn {\n        2 => X\n        _ => V1\n    })",
        aab,
        "",
    ),
    "target": ("o := [V1, V1]\n    o[PUT] = X\n    return CODE(o[0]) * 100 + CODE(o[1])", lambda a, b: b * 100 + a, ""),
    "targets": ("o := [V1, V1]\n    o[1], o[PUT] = X, X\n    return CODE(o[0]) * 100 + CODE(o[1])", lambda a, b: b * 100 + b, ""),
    "capture": ("return hold(function() int { return CODE(X) }, TURN) * 100 + CODE(X)", lambda a, b: a * 100 + b, "capture"),
    "indexed": ("v := [X, TURN, X][PUT]\n    return CODE(v) * 100 + CODE(X)", lambda a, b: a * 100 + b, ""),
    "push": (
        "o := []TT{}\n    o.push(X)\n    o.push(TURN)\n    o.push(X)\n    o.insert(PUT, X)\n    return CODE(o[0]) * 1000000 + CODE(o[1]) * 10000 + CODE(o[2]) * 100 + CODE(o[3])",
        lambda a, b: b * 1000000 + a * 10000 + a * 100 + b,
        "",
    ),
    "resultof": ("return match tried(X, TURN, X) {\n        .ok(v) => v\n        .failed(e) => -1\n    }", aab, ""),
    "coalesce": ("return take(none_of() ?? X, none_of() ?? TURN, none_of() ?? X)", aab, "opt"),
    "ifbind": (
        "o := one_of(X)\n    if v := o {\n        o = TURN\n        return CODE(v) * 100 + CODE(X)\n    }\n    return -1",
        lambda a, b: a * 100 + b,
        "opt",
    ),
    "matchbind": (
        "w := wrap.two(X, X, X)\n    match w {\n        .two(p, q, r) => {\n            w = wrap.two(FLIP, X, X)\n            " + SUM("p", "q", "X") + "\n        }\n        .empty => {}\n    }\n    return -1",
        aab,
        "",
    ),
    "loop": (
        "o := [X, X]\n    total := 0\n    for v in o {\n        o = [FLIP, X]\n        total = total * 100 + CODE(v)\n    }\n    return total * 100 + CODE(o[0])",
        lambda a, b: (a * 100 + a) * 100 + b,
        "",
    ),
    "keep": ("k := X\n    _ = TURN\n    return CODE(k) * 100 + CODE(X)", lambda a, b: a * 100 + b, ""),
}
DEFS = """holds :: struct { n int = 1, f TT }

outer :: struct { m int = 2, l []holds }

tri :: struct { p TT, n int = 3, q TT, r TT }

wrap :: enum { empty, two(p TT, q TT, r TT) }

oops :: enum { bad }

both_of :: function() [2]TT {
    v := [2]TT{}
    v[0] = V1
    v[1] = V1
    return v
}

grow :: function(v int) int { return v + 1 }

reads :: function(v TT) int { return CODE(v) }

pass :: function(v TT) TT { return v }

take :: function(p TT, q TT, r TT) int { return CODE(p) * 10000 + CODE(q) * 100 + CODE(r) }

gtake :: function[G](read function(G) int, p G, q G, r G) int { return read(p) * 10000 + read(q) * 100 + read(r) }

run :: function(f function(TT, TT, TT) int, p TT, q TT, r TT) int { return f(p, q, r) }

hold :: function(f function() int, v TT) int { return f() }

at_of :: function(m [string: TT], key string) TT {
    for k, v in m {
        if k == key { return v }
    }
    return V2
}

tried :: function(p TT, q TT, r TT) int or oops {
    if grow(1) == 3 { fail oops.bad }
    return take(p, q, r)
}

"""
OPT = "take_opt :: function(p ?TT, q ?TT, r ?TT) int { return CODE(must(p)) * 10000 + CODE(must(q)) * 100 + CODE(must(r)) }\n\nnone_of :: function() ?TT { return none }\n\none_of :: function(v TT) ?TT { return v }\n\n"
for t, (name, v1, a, v2, b, read, hashed, ordered) in T.items():
    optional = name.startswith("?")
    if a == b:
        continue
    for place, (root, start, path) in PLACES.items():
        X = {"param": "x", "this": "this" + path}.get(place, "x" + path)
        R = "this" if place == "this" else "x"
        call = (lambda f: f"this.{f}()") if place == "this" else (lambda f: f"{f}(&mutable x)")
        text = (DEFS.replace(DEFS[DEFS.index("both_of ::"):DEFS.index("grow ::")], "") if t == "iface" else DEFS) + (OPT if not optional else "")
        if t == "iface" and place == "fixed":
            continue
        if place == "this":
            for f, r, v in (("turn", "TT", "V1"), ("flip", "TT", "V2"), ("put", "int", "0")):
                text += f"holds.{f} :: mutable function() {r} {{\n    this.f = V2\n    return {v}\n}}\n\n"
            text += "holds.results :: mutable function() (TT, TT, TT) { return this.f, this.turn(), this.f }\n\n"
        else:
            for f, r, v in (("turn", "TT", "V1"), ("flip", "TT", "V2"), ("put", "int", "0")):
                text += f"{f} :: function(&mutable x {root}) {r} {{\n    x{path} = V2\n    return {v}\n}}\n\n"
            text += f"results :: function(&mutable x {root}) (TT, TT, TT) {{ return x{path}, turn(&mutable x), x{path} }}\n\n"
        calls = []
        bit = 0
        for u, (body, want, needs) in U.items():
            if needs == "opt" and optional or needs == "hash" and not hashed or needs == "order" and not ordered or needs in ("eq", "text") and t == "iface":
                continue
            body = body.replace("KEEPRESULTS", call("results")).replace("TURN", call("turn")).replace("FLIP", call("flip")).replace(
                "PUT",
                call("put"),
            )
            body = re.sub(r"\bX\b", X, body)
            if want == "order":
                w = {"label": 22, "string": 12, "empty": 12}.get(t, 12 if a < b else 22)
            else:
                w = want(a, b)
            if place in ("param", "this"):
                text += (f"holds.u_{u} :: mutable function() int {{\n    {body}\n}}\n\n" if place == "this" else f"u_{u} :: function(&mutable x TT) int {{\n    {body}\n}}\n\n")
                calls.append(f"    x{bit} := {start}\n    if " + (f"x{bit}.u_{u}()" if place == "this" else f"u_{u}(&mutable x{bit})") + f" != {w} {{ wrong += int64(1) << {bit}   # {u}\n    }}\n")
            else:
                text += f"u_{u} :: function() int {{\n    x := {start}\n    {body}\n}}\n\n"
                calls.append(f"    if u_{u}() != {w} {{ wrong += int64(1) << {bit}   # {u}\n    }}\n")
            bit += 1
        text += "first :: function(bits int64) int {\n    at := 1\n    left := bits\n    while left % 2 == 0 {\n        left /= 2\n        at++\n    }\n    return at\n}\n\nall :: function() int64 {\n    wrong := int64(0)\n" + "".join(calls) + "    return wrong\n}\n\nMADE :: all()\n\nmain :: function() int {\n    if all() != 0 { return first(all()) }\n    return if MADE == 0 then 0 else 100 + first(MADE)\n}\n"
        MADE.append(program_t(f"{t}-{place}", fill(HEAD + text, name, v1, v2, read), 0))


def programs():
    return MADE
