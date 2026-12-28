"""tests/answers/expected_types.py: a constant that waits for its type (a shift, a ternary, a match, one in another, a
sum of one), where the place expects a uint8, an optional or a result of one, or a T in an instance: returned, assigned,
given, a field's, an element's, pushed, a map's, a fallback's.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 288
MADE = []
W = {
    "shift": ("1 << n", 8),
    "ternary": ("if n == 3 then 4 else 5", 4),
    "match": ("match n {\n        3 => 6\n        _ => 7\n    }", 6),
    "nested": ("if n == 3 then 1 << n else 5", 8),
    "sum": ("(1 << n) + 1", 9),
    "plain": ("7", 7),
    "chain": ("if n == 4 then 1 else if n == 3 then 2 else 3", 2),
    "paren": ("(if n == 3 then (4) else (5))", 4),
}
HEAD = "fault :: enum { gone, bad }\n\n"


def w(n, want, text):
    MADE.append(program_t(n, HEAD + text, want))


for t, (ty, par, arg, ok) in {"u8": ("uint8", "", "", None), "T": ("T", "[T: integer]", "uint8", None)}.items():
    count, three = ("int", "3") if t == "u8" else ("T", "uint8(3)")
    for h, (H, un) in {"bare": ("@", "{r}"), "optional": ("?@", "({r} ?? 99)"), "result": ("@ or fault", "({r} ?? 99)")}.items():
        full = H.replace("@", ty)
        decl = f"function{par}"
        one = f"_x {ty}"
        def run(name, want, body, extra=""):
            w(
                name,
                want,
                extra + f"give :: {decl}(n {count}, {one}) {full} {{\n    " + body.replace("\n", "\n    ") + "\n}\n\nmain :: function() int {\n    r := give(" + three + ", uint8(1))\n    return int(" + un.format(r="r") + ")\n}\n",
            )
        for k, (e, v) in W.items():
            run(f"returned-{h}-{t}-{k}", v, f"return {e}")
            if h != "result":
                run(
                    f"assigned-{h}-{t}-{k}",
                    v,
                    f"held := {full}{{}}\nheld = {e}\nreturn held" if h == "optional" else f"held := _x\nheld = {e}\nreturn held",
                )
                run(
                    f"argument-{h}-{t}-{k}",
                    v,
                    f"return same{'[T]' if t=='T' else ''}({e}, _x)",
                    f"same :: {decl}(value {full}, _y {ty}) {full} {{ return value }}\n\n",
                )
                run(
                    f"field-{h}-{t}-{k}",
                    v,
                    f"held := box{'[T]' if t=='T' else ''} {{ .value = {e} }}\nreturn held.value",
                    f"box{'[T: integer]' if t=='T' else ''} :: struct {{ value {full} }}\n\n",
                )
                run(f"element-{h}-{t}-{k}", v, f"held := []{full}{{}}\nheld.push({e})\nheld.insert(0, {e})\nheld[1] = {e}\nreturn held[1]")
                run(
                    f"map-{h}-{t}-{k}",
                    v,
                    f"held := [string: {full}]{{}}\nheld[\"a\"] = {e}\nfor _, value in held {{ return value }}\nreturn {'none' if h=='optional' else '_x'}",
                )
        if h == "bare":
            for k, (e, v) in W.items():
                if h == "bare":
                    run(f"literal-{t}-{k}", v, f"held := [_x, _x]\nheld = [{e}, _x]\nreturn held[0]")
                    run(f"fallback-{t}-{k}", v, f"held := ?{ty}{{}}\nreturn held ?? ({e})")
                    run(f"compound-{t}-{k}", v + 1, f"held := _x\nheld += {e}\nreturn held")
                    run(
                        f"several-{t}-{k}",
                        v,
                        f"a, b := pair(_x, n)\n_ = b\nreturn a",
                        f"pair :: {decl}({one}, n {count}) ({ty}, int) {{\n    return {e}, 1\n}}\n\n",
                    )
                    if t == "T":
                        run(f"conversion-{t}-{k}", v, f"return T({e})")
                    if t == "T":
                        run(f"beside_plain-{t}-{k}", v, f"held := [7, _x]\nother := [\"a\": 1, \"b\": _x]\n_ = other\nheld[0] = {e}\nreturn held[0]")


def programs():
    return MADE
