"""tests/answers/compound_places.py: what the piece of a compound assignment itself stands in, and by what call the
target's variable is written. 04: the target is read before the piece and written after it, and a second name of the
variable never sees the write. Each answer is worked out by hand.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 217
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

at :: function(&mutable text string) int {
    text = "z"
    return 1
}

box :: struct { name string, names []string, fixed [2]string, maybe ?string, entry [string: string] }

made :: function() box {
    return box { .name = "a", .names = ["p", "b"], .fixed = ["p", "b"], .maybe = "b", .entry = ["k": "b"] }
}

box.turn :: mutable function() int {
    this.name = "z"
    this.names[0] = "y"
    return 1
}

boxed :: function(&mutable text string) box {
    text = "z"
    return made()
}

no_box :: function() ?box { return none }

no_text :: function() ?string { return none }

LIST :: ["p", "b"]
FIXED :: [2]string{}

'''


def w(name, want, text):
    MADE.append(program_t(name, H + text, want))


def m(b):
    return "main :: function() int {\n" + "".join("    " + l + "\n" for l in b.strip("\n").split("\n")) + "}\n"


AB = sc("ab")
# The piece an element, a field, an entry, picked by what writes the target: by a local, a field, an element, a
# parameter
PIECES = {
    "elem": 'names[at(&mutable @)]',
    "fixed": 'pair[at(&mutable @)]',
    "field_elem": 'other.names[at(&mutable @)]',
    "field_fixed": 'other.fixed[at(&mutable @)]',
    "elem_field": 'boxes[at(&mutable @)].name',
    "deep": 'boxes[at(&mutable @)].names[at(&mutable @)]',
    "paren": '(names[at(&mutable @)])',
    "paren2": '((other.names[at(&mutable @)]))',
    "constant_list": 'LIST[at(&mutable @)]',
    "constant_fixed": 'FIXED[at(&mutable @)] + "b"',
    "call_field": 'boxed(&mutable @).fixed[1]',
    "call_deep": 'boxed(&mutable @).names[1]',
    "call_map": 'boxed(&mutable @).entry["k"] ?? "n"',
    "call_maybe": 'boxed(&mutable @).maybe ?? "n"',
    "optional_step": 'maybe_box?.name ?? change(&mutable @)',
    "ternary": 'if at(&mutable @) == 1 then names[1] else pair[0]',
    "ternary_target": 'if yes then pair[at(&mutable @)] else @',
    "map": '(entries["{at(&mutable @)}"] ?? "n")',
    "match": 'match at(&mutable @) {\n        1 => names[1]\n        _ => "n"\n    }',
    "fallback": 'nothing ?? names[at(&mutable @)]',
    "fallback_second": 'nothing ?? change(&mutable @)',
    "interpolated": '"{change(&mutable @)}"',
    "literal_elem": '[change(&mutable @), "q"][0]',
    "literal_index": '["q", "b"][at(&mutable @)]',
    "slice": 'word[at(&mutable @) ..< 2]',
    "trim": 'change(&mutable @).trim()',
    "split": 'change(&mutable @).split(",")[0]',
    "conversion": '"{at(&mutable @)}".split("1")[0] + "b"',
    "joined_target": 'change(&mutable @) + ""',
}
PRE = '''names := ["p", "b"]
pair := made().fixed
other := made()
boxes := [made(), box { .name = "b", .names = ["p", "b"], .fixed = ["p", "b"], .maybe = none, .entry = ["k": "b"] }]
maybe_box := no_box()
yes := names.length() == 2
entries := ["1": "b"]
nothing := no_text()
word := "pb"
'''
USED = 'spare := names.length() + pair.length() + other.names.length() + boxes.length() + entries.length() + word.length() + (if yes then 1 else 0) + (if nothing == none then 1 else 0) + (if maybe_box == none then 1 else 0)\n'
PLACES = {
    "var": ('text := "a"\n', 'text'),
    "field": ('held := made()\n', 'held.name'),
    "elem": ('held := ["a", "c"]\n', 'held[0]'),
    "elemfield": ('held := [made(), made()]\n', 'held[0].name'),
    "deep": ('held := [box { .name = "c", .names = ["a", "d"], .fixed = ["p", "q"], .maybe = none, .entry = ["k": "b"] }]\n', 'held[0].names[0]'),
    "fixed": ('held := made()\nheld.fixed[0] = "a"\n', 'held.fixed[0]'),
}
for p, piece in PIECES.items():
    for t, (pre, path) in PLACES.items():
        w(f"{p}-{t}", AB, m(PRE + pre + USED + f'{path} += {piece.replace("@", path)}\nreturn if spare > 0 then score({path}) else 0'))
# The target's own holder the piece's holder: an element of the array the target stands in, its index moving that array
SELF = '''grow :: function(&mutable held []string) int {
    held[0] = "z"
    held.push("q")
    held.push("r")
    return 1
}

grown :: function(&mutable held []box) int {
    held[0].name = "z"
    held[0].names[0] = "z"
    held.push(held[1])
    held.push(held[1])
    return 1
}

'''
w("own_array", AB, SELF + m('held := ["a", "b"]\nheld[0] += held[grow(&mutable held)]\nreturn score(held[0])'))
w(
    "own_array_ternary",
    AB,
    SELF + m('held := ["a", "b"]\nheld[0] += if held.length() == 2 then held[grow(&mutable held)] else "n"\nreturn score(held[0])'),
)
w(
    "own_boxes",
    AB,
    SELF + m('held := [made(), box { .name = "b", .names = ["q"], .fixed = ["", ""], .maybe = none, .entry = ["k": "b"] }]\nheld[0].name += held[grown(&mutable held)].name\nreturn score(held[0].name)'),
)
w(
    "own_boxes_deep",
    AB,
    SELF + m('held := [made(), made()]\nheld[0].names[0] = "a"\nheld[0].names[0] += held[grown(&mutable held)].names[1]\nreturn score(held[0].names[0])'),
)
w("own_array_paren", AB, SELF + m('held := ["a", "b"]\nheld[0] += (held[grow(&mutable held)])\nreturn score(held[0])'))
w("own_field", AB, m('held := made()\nheld.name += held.names[held.turn()]\nreturn score(held.name)'))
w("own_field_whole", sc("ap"), m('held := made()\nheld.name += held.names[held.turn() - 1]\nreturn score(held.name)'))
w(
    "own_names",
    sc("pz"),
    m('held := made()\nheld.names[0] += "{held.names[held.turn()].length()}" .split("1")[0] + held.name\nreturn score(held.names[0])'),
)
w("own_twice", sc("aabb"), m('text := "a"\ntext += text + change(&mutable text) + change(&mutable text)\nreturn score(text)'))
w("own_twice_late", sc("abz"), m('text := "a"\ntext += change(&mutable text) + text\nreturn score(text)'))
# How the variable is written: a method, one of a constraint, an interface's, through `?.`, a container's own, a sort, a
# removed entry
B = '''pen :: struct { ink string, spare ?nib, list []nib }

nib :: struct { mark string }

nib.next :: mutable function() string {
    this.mark = "z"
    return "b"
}

pen.next :: mutable function() string {
    this.ink = "z"
    return "b"
}

nexter :: interface { next :: mutable function() string }

case_of :: struct { ink string, held nexter }

run :: function[T: nexter](&mutable value T, before string) string {
    text := before
    text += value.next()
    return text
}

pen.run :: mutable function() {
    this.ink += this.next()
}

holder[T] :: struct { item T, text string }

holder[T].next :: mutable function() string {
    this.text = "z"
    return "b"
}

holder[T].run :: mutable function() {
    this.text += this.next()
}

direct :: function[T](&mutable value holder[T]) {
    value.text += value.next()
}

'''
PEN = 'held := pen { .ink = "a", .spare = nib { .mark = "a" }, .list = [nib { .mark = "a" }, nib { .mark = "c" }] }\n'
w("method", AB, B + m(PEN + 'held.ink += held.next()\nreturn score(held.ink)'))
w("method_this", AB, B + m(PEN + 'held.run()\nreturn score(held.ink)'))
w("method_generic", AB, B + m('held := holder[int] { .item = 1, .text = "a" }\nheld.run()\nreturn score(held.text)'))
w("method_generic_string", AB, B + m('held := holder[string] { .item = "q", .text = "a" }\nheld.run()\nreturn score(held.text)'))
w("method_generic_direct", AB, B + m('held := holder[string] { .item = "q", .text = "a" }\ndirect(&mutable held)\nreturn score(held.text)'))
w("method_constraint", AB, B + m(PEN + 'return score(run(&mutable held, "a"))'))
w("method_interface", AB, B + m('held := case_of { .ink = "a", .held = nib { .mark = "c" } }\nheld.ink += held.held.next()\nreturn score(held.ink)'))
w("method_element", AB, B + m(PEN + 'held.list[0].mark += held.list[0].next()\nreturn score(held.list[0].mark)'))
w(
    "method_step",
    AB * 1000 + sc("z"),
    B + m(PEN + 'held.ink += held.spare?.next() ?? "n"\nreturn score(held.ink) * 1000 + score(held.spare?.mark ?? "n")'),
)
w(
    "method_loop",
    sc("ab") * 1000 + sc("cb"),
    B + m(PEN + 'for &mutable item in held.list { item.mark += item.next() }\nreturn score(held.list[0].mark) * 1000 + score(held.list[1].mark)'),
)
w(
    "method_binding",
    AB,
    B + m('found := ["k": nib { .mark = "a" }]\nif &mutable item := found["k"] { item.mark += item.next() }\nreturn if item := found["k"] then score(item.mark) else 0'.replace('return if item := found["k"] then score(item.mark) else 0', 'if item := found["k"] { return score(item.mark) }\nreturn 0')),
)
w("entry_binding", AB, m('found := ["k": "a"]\nif &mutable item := found["k"] { item += change(&mutable item) }\nreturn score(found["k"] ?? "n")'))
w(
    "loop",
    sc("ab") * 1000 + sc("cb"),
    m('held := ["a", "c"]\nfor &mutable item in held { item += change(&mutable item) }\nreturn score(held[0]) * 1000 + score(held[1])'),
)
w(
    "loop_index",
    sc("ab") * 1000 + sc("cb"),
    m('held := ["a", "c"]\nfor index, &mutable item in held { item += change(&mutable item) + "{index}".split("{index}")[0] }\nreturn score(held[0]) * 1000 + score(held[1])'),
)
w("popped", sc("ab"), m('held := ["a", "b"]\nheld[0] += held.pop()\nreturn if held.length() == 1 then score(held[0]) else 0'))
w("removed_self", "index_out_of_bounds", m('held := ["a"]\nheld[0] += held.remove(0)\nreturn score(held[0])'))
w("removed_self_two", sc("aa"), m('held := ["a", "c"]\nheld[0] += held.remove(0)\nreturn if held.length() == 1 then score(held[0]) else 0'))
w("cleared", "index_out_of_bounds", '''clear :: function(&mutable held []string) string {
    held.clear()
    return "b"
}

''' + m('held := ["a"]\nheld[0] += clear(&mutable held)\nreturn held.length()'))
w(
    "removed_entry",
    AB,
    m('held := made()\nheld.name += held.entry.remove("k") ?? "n"\nreturn if held.entry.length() == 0 then score(held.name) else 0'),
)
w("span", AB, '''write :: function(&mutable part span[string]) string {
    part[0] = "z"
    return "b"
}

append :: function(&mutable part span[string]) {
    part[0] += write(&mutable part)
}

''' + m('held := ["p", "a", "q"]\nappend(&mutable held[1 ..< 3])\nreturn score(held[1])'))
w("span_of_the_array", AB, '''write :: function(&mutable part span[string]) string {
    part[0] = "z"
    return "b"
}

''' + m('held := ["p", "a", "q"]\nheld[1] += write(&mutable held[1 ..< 3])\nreturn score(held[1])'))
w("through_function", AB, '''apply :: function(&mutable text string, step function(&mutable string) string) {
    text += step(&mutable text)
}

''' + m('text := "a"\napply(&mutable text, change)\nreturn score(text)'))
w("inline_function", AB, '''apply :: function(&mutable text string, step function(&mutable string) string) {
    text += step(&mutable text)
}

''' + m('text := "a"\napply(&mutable text, function(&mutable held string) string {\n    held = "z"\n    return "b"\n})\nreturn score(text)'))
w("captured", sc("aa"), '''call :: function(step function() string) string {
    return step()
}

''' + m('text := "a"\ntext += call(function() string { return text })\nreturn score(text)'))
w("tried", AB, '''fault :: enum { bad }

attempt :: function(&mutable text string) string or fault {
    text = "z"
    return "b"
}

run_it :: function() string or fault {
    text := "a"
    text += try attempt(&mutable text)
    return text
}

''' + m('return score(run_it() ?? "n")'))
w("distinct", AB, '''name_text :: distinct string

name_text.next :: mutable function() string {
    this = name_text("z")
    return "b"
}

pair_of :: struct { name name_text, text string }

pair_of.next :: mutable function() string {
    this.text = "z"
    return this.name.next()
}

''' + m('held := pair_of { .name = name_text("q"), .text = "a" }\nheld.text += held.next()\nreturn score(held.text)'))
w("twin_writes", sc("ab") * 1000 + sc("cb"), '''both :: function(&mutable first string, &mutable second string) string {
    first = "z"
    second = "y"
    return "b"
}

''' + m('one := "a"\ntwo := "c"\none += both(&mutable one, &mutable two)\ntwo = "c"\ntwo += both(&mutable one, &mutable two)\none = "ab"\nreturn score(one) * 1000 + score(two)'))
# A constant's twin of the first places, by the evaluator
for p in ("elem", "field_elem", "ternary", "constant_list", "call_deep", "interpolated"):
    path, pre = "text", 'text := "a"\n'
    w(
        f"constant-{p}",
        AB,
        "computed :: function() string {\n" + "".join("    " + l + "\n" for l in (PRE + pre + USED + f'{path} += {PIECES[p].replace("@", path)}\nreturn if spare > 0 then {path} else ""').split("\n")) + "}\n\nDONE :: computed()\n\n" + m('return score(DONE)'),
    )


def programs():
    return MADE
