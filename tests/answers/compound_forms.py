"""tests/answers/compound_forms.py: a string's compound assignment, which the compiler builds in its target's place (K =
target; the value; target = ""; K += value; target = K), where that could go wrong: the piece a place inside the
target's own root, a second holder left by the value, an index the value moves, an array it shrinks, a trap's order.
Each answer is worked out by hand from 04, 09 and 11.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 15
MADE = []


def sc(s):
    t = 0
    for c in s:
        t = t * 31 + ord(c) - 96
    return t


H = '''box :: struct { name string }

score :: function(text string) int {
    total := 0
    for character in text { total = total * 31 + character - 96 }
    return total
}

'''


def w(name, want, text):
    MADE.append(program_t(name, H + text, want))


def m(b):
    return "main :: function() int {\n" + "".join("    " + l + "\n" for l in b.strip("\n").split("\n")) + "}\n"


P = '''pick :: function(&mutable held []box) int {
    held.push(box { .name = "q" })
    return 0
}

'''
w("piece_is_the_target", sc("aa"), P + m('held := [box { .name = "a" }]\nheld[0].name += held[pick(&mutable held)].name\nreturn score(held[0].name)'))
w(
    "piece_beside_it",
    sc("ac"),
    P.replace("return 0", "return 1") + m('held := [box { .name = "a" }, box { .name = "c" }]\nheld[0].name += held[pick(&mutable held)].name\nreturn score(held[0].name)'),
)
w(
    "piece_changed_target",
    sc("aa"),
    P.replace('held.push(box { .name = "q" })', 'held[0].name = "z"') + m('held := [box { .name = "a" }]\nheld[0].name += held[pick(&mutable held)].name\nreturn score(held[0].name)'),
)
w("piece_is_the_target_index", sc("aa"), '''pick :: function(&mutable held []string) int {
    held.push("q")
    return 0
}

''' + m('held := ["a"]\nheld[0] += held[pick(&mutable held)]\nreturn score(held[0])'))
w("if_piece", sc("aa"), '''change :: function(&mutable text string) string {
    text = "z"
    return "b"
}

''' + m('text := "a"\nflag := text.length() == 1\ntext += if flag then text else change(&mutable text)\nreturn score(text)'))
K = '''keep :: function(held []string, &mutable other []string) string {
    other = held
    return "b"
}

'''
w(
    "second_holder",
    sc("ab") * 1000 + sc("a"),
    K + m('held := ["a"]\nother := []string{}\nheld[0] += keep(held, &mutable other)\nreturn score(held[0]) * 1000 + score(other[0])'),
)
w(
    "second_holder_field",
    sc("ab") * 1000 + sc("a"),
    K.replace("[]string", "[]box") + m('held := [box { .name = "a" }]\nother := []box{}\nheld[0].name += keep(held, &mutable other)\nreturn score(held[0].name) * 1000 + score(other[0].name)'),
)
w("second_holder_text", sc("ab") * 1000 + sc("a"), '''keep :: function(text string, &mutable other string) string {
    other = text
    return "b"
}

''' + m('text := "a"\ntext += ""\nother := ""\ntext += keep(text, &mutable other)\nreturn score(text) * 1000 + score(other)'))
w("index_moved", sc("ab") * 1000 + sc("c"), '''move :: function(&mutable at int) string {
    at = 1
    return "b"
}

''' + m('held := ["a", "c"]\nat := 0\nheld[at] += move(&mutable at)\nreturn score(held[0]) * 1000 + score(held[1])'))
S = '''drop :: function(&mutable held []%s) %s {
    held = []%s{}
    return %s
}

'''
for t, a, b in (("string", '"a"', '"b"'), ("int", "1", "2")):
    w("shrunk_" + t, "index_out_of_bounds", S % (t, t, t, b) + m(f'held := [{a}]\nheld[0] += drop(&mutable held)\nreturn held.length()'))
    w("past_the_end_" + t, "index_out_of_bounds", '''late :: function(zero int) %s {
    if 1 / zero == 0 { return %s }
    return %s
}

''' % (t, b, b) + m(f'held := [{a}]\nheld[3] += late(0)\nreturn held.length()'))
N = '''box.next :: mutable function() string {
    this.name = "zz"
    return "b"
}

'''
w("nested_mutable_method", sc("ab"), N + m('held := [box { .name = "a" }]\nheld[0].name += "{held[0].next()}"\nreturn score(held[0].name)'))
w(
    "other_element",
    sc("ab") * 1000 + sc("zz"),
    N + m('held := [box { .name = "a" }, box { .name = "c" }]\nheld[0].name += held[1].next()\nreturn score(held[0].name) * 1000 + score(held[1].name)'),
)


def programs():
    return MADE
