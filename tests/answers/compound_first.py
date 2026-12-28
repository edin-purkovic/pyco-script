"""tests/answers/compound_first.py: a compound assignment reads its target before the value and writes it after (04,
"Evaluation order"), at places compound.py doesn't have: a map's value by reference, a span's element, a match's bound
part, an optional's value, a component of a vector and a matrix, `this` through an interface, a chain, the value of a
nested call. Each answer is worked out by hand.

Written by the compiler's second reader from the specification, apart from its author's sets."""
from program import program_t

COUNT = 26
MADE = []


def w(name, want, text):
    MADE.append(program_t(name, text, want))


CH = '''change :: function(&mutable text string) string {
    text = "zz"
    return "b"
}

'''
score = '''score :: function(text string) int {
    total := 0
    for character in text { total = total * 31 + character - 96 }
    return total
}

'''


def sc(s):
    t = 0
    for c in s:
        t = t * 31 + ord(c) - 96
    return t


H = CH + score
w("var", sc("ab"), H + '''main :: function() int {
    text := "a"
    text += change(&mutable text)
    return score(text)
}
''')
w("var_grown", sc("aacb"), H + '''main :: function() int {
    text := "a"
    text += "a"
    text += "c"
    text += change(&mutable text)
    return score(text)
}
''')
w("chain", sc("a" + "b" + "zz"), H + '''main :: function() int {
    text := "a"
    text += change(&mutable text) + text
    return score(text)
}
''')
w("before_in_value", sc("a" + "a" + "b"), H + '''main :: function() int {
    text := "a"
    text += text + change(&mutable text)
    return score(text)
}
''')
w("param", sc("ab"), H + '''grow :: function(&mutable text string) {
    text += change(&mutable text)
}

main :: function() int {
    text := "a"
    grow(&mutable text)
    return score(text)
}
''')
w("map_value", sc("ab"), H + '''main :: function() int {
    held := ["k": "a"]
    if &mutable value := held["k"] {
        value += change(&mutable value)
    }
    return score(held["k"] ?? "")
}
''')
w("span_element", sc("ab"), H + '''grow :: function(&mutable items span[string]) {
    items[0] += change(&mutable items[0])
}

main :: function() int {
    held := ["a", "q"]
    grow(&mutable held)
    return score(held[0])
}
''')
w("index", sc("ab"), H + '''main :: function() int {
    held := ["a", "q"]
    held[0] += change(&mutable held[0])
    return score(held[0])
}
''')
w("array_field", sc("ab"), H + '''box :: struct { name string }

main :: function() int {
    held := [box { .name = "a" }]
    held[0].name += change(&mutable held[0].name)
    return score(held[0].name)
}
''')
w("array_replaced", sc("ab"), H + '''swap :: function(&mutable held []string) string {
    held = ["y", "y", "y"]
    return "b"
}

main :: function() int {
    held := ["a"]
    held[0] += swap(&mutable held)
    return score(held[0])
}
''')
w("this_out", sc("ab"), H + '''writer :: struct { out string }

writer.token :: mutable function() string {
    this.out = "zz"
    return "b"
}

writer.run :: mutable function() {
    this.out += this.token()
}

main :: function() int {
    made := writer { .out = "a" }
    made.run()
    return score(made.out)
}
''')
w("shared_after", sc("ab") * 1000 + sc("a"), H + '''main :: function() int {
    text := "a"
    kept := text
    text += change(&mutable text)
    return score(text) * 1000 + score(kept)
}
''')
w("self", sc("aa"), H + '''main :: function() int {
    text := "a"
    text += text
    return score(text)
}
''')
w("nested_compound", sc("a" + "c"), H + '''inner :: function(&mutable text string) string {
    text += "x"
    return "c"
}

main :: function() int {
    text := "a"
    text += inner(&mutable text)
    return score(text)
}
''')
w("vector_part", 4, '''change :: function(&mutable at vec3) float {
    at = vec3(9.0, 9.0, 9.0)
    return 3.0
}

main :: function() int {
    at := vec3(1.0, 2.0, 3.0)
    at.x += change(&mutable at)
    return int(at.x)
}
''')
w("vector_rest", 9, '''change :: function(&mutable at vec3) float {
    at = vec3(9.0, 9.0, 9.0)
    return 3.0
}

main :: function() int {
    at := vec3(1.0, 2.0, 3.0)
    at.x += change(&mutable at)
    return int(at.y)
}
''')
w("constant", sc("ab"), H + '''build :: function() string {
    text := "a"
    text += change(&mutable text)
    return text
}

MADE :: build()

main :: function() int {
    return score(MADE)
}
''')
w("map_loop", sc("ab"), H + '''main :: function() int {
    held := ["k": "a"]
    for _, &mutable value in held {
        value += change(&mutable value)
    }
    return score(held["k"] ?? "")
}
''')
w("written_out", sc("ab"), H + '''main :: function() int {
    text := "a"
    text = text + change(&mutable text)
    return score(text)
}
''')
w("three", sc("abzz"), H + '''main :: function() int {
    text := "a"
    made := text + change(&mutable text) + text
    return score(made)
}
''')
w("text_form", sc("abzz"), H + '''main :: function() int {
    text := "a"
    made := "{text}{change(&mutable text)}{text}"
    return score(made)
}
''')
w("list", sc("a") * 10000 + sc("zz"), H + '''main :: function() int {
    text := "a"
    made := [text, change(&mutable text), text]
    return score(made[0]) * 10000 + score(made[2])
}
''')
w("appended_text", sc("acb"), H + '''main :: function() int {
    text := "a"
    text += "c{change(&mutable text)}"
    return score(text)
}
''')
w("if_value", sc("ab"), H + '''main :: function() int {
    text := "a"
    text += if text.length() == 1 then change(&mutable text) else "q"
    return score(text)
}
''')
w("twice", sc("abb"), H + '''main :: function() int {
    text := "a"
    for step in 0 ..< 2 {
        text += change(&mutable text)
    }
    return score(text)
}
''')
w("built_from_parts", sc("aab"), H + '''take :: function(&mutable text string) string {
    text += "x"
    text += "y"
    return "b"
}

main :: function() int {
    text := "a"
    text += "a"
    text += take(&mutable text)
    return score(text)
}
''')


def programs():
    return MADE
