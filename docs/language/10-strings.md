# 10 Strings

A string is immutable text, always valid UTF-8. Copying one is O(1); building one by appending is fast when nothing
else shares it. This chapter also defines the text form every value has, which interpolation and the examples'
expectations use.

## Strings

- **Values.** A string never changes: operations that make a different string return a new one. The old engine's
  scripting language's documentation showed `name[0] = 'T'`; strings were never mutable, and are not.
- **Valid UTF-8.** Literals are ([01](01-lexical.md#string-literals)), and every operation keeps them so.
- **`+`** joins two strings. **`text += piece`** appends, and is **amortized O(1) per byte appended** when `text` holds
  the only reference to its characters, which is the case for a string built in a loop: there is no separate builder
  type.
- **Bytes.** `length()` is the number of bytes, O(1). `byte(i)` is the byte at `i` as a `uint8`, trapping with
  `index_out_of_bounds` outside the string. `text[first ..< last]` and `text[first ..= last]` are the string between
  two byte offsets, a range's bounds as an array's slice takes them ([09](09-arrays-and-maps.md#indexing-and-slicing)):
  of one integer type, any, each compared in full. A range is inside the string when `0 <= first <= end <= length()`,
  its end `last + 1` for `..=`;
  any other traps with `index_out_of_bounds`, and one whose start or end falls inside a character's bytes, an empty
  one's too, **traps with `string_boundary`**, so a slice is always valid UTF-8.
- **Characters.** `for character in text` iterates the Unicode code points, each as an `int`, and
  `for offset, character in text` gives each one's byte offset too ([09](09-arrays-and-maps.md#iteration)). There are
  no reference forms, since a string can't be changed: `for &character in text` is an error (E1006) whose fix drops
  the `&`.
- **No `text[i]`.** A byte is the wrong answer for text, and the `i`-th code point costs O(n). Indexing a string is an
  error (E1001) whose note names `byte(i)` and the `for` loop.
- **Comparison.** `==` compares bytes; `<` and the other orderings compare bytes in order, which for UTF-8 is the order
  of the code points.
- **Methods:** `find(text)` is the byte offset of the first occurrence as a `?int`; `contains`, `starts_with` and
  `ends_with` take a string and give a `bool`; `split(separator)` gives a `[]string`; `trim()` removes leading and
  trailing spaces, tabs and line endings. Case conversion, parsing numbers and the rest are in the `strings` module
  ([22](22-strings.md)). On a `?string`, `?.` calls them on the value when there is one
  ([08](08-optionals-and-results.md)), so `name?.find("b")` is a `?int`.
- *Pending user review (plans/006-abstraction 02 R16):* **each is a method** an interface's member
  ([13](13-interfaces.md#satisfying-an-interface)) is met by when its signature is the member's: `length`
  `function() int`, `byte` `function(index int) uint8`, `find` `function(text string) ?int`, `contains`,
  `starts_with` and `ends_with` `function(text string) bool`, `trim` `function() string`, `split`
  `function(separator string) []string`. A distinct string keeps them, beside its own,
  none of which may take one of their names (E0610, [06](06-structs-and-methods.md#methods)).
- **At the edges.** The empty string occurs in every string: `find("")` is `0`, and `contains("")`,
  `starts_with("")` and `ends_with("")` are `true`. `split` cuts at every separator, so consecutive separators give
  empty pieces and a separator at either end an empty first or last piece, and `"".split(",")` is `[""]`.
  **`split("")` traps with `empty_separator`**, and is an error (E1005) when the separator is a constant: splitting at
  nothing could mean bytes, characters or one piece, languages disagree on which, and code that relied on one would be
  silently wrong elsewhere. Iterating characters has its own spelling, `for character in text`.

```pyco
main :: function() (int, uint8, string, bool, ?int, []string) {
    word := "héllo"
    return word.length(), word.byte(0), word[0 ..< 1], word.starts_with("h"), word.find("llo"), "a,b,c".split(",")
}
# expect: 6, 104, "h", true, 3, ["a", "b", "c"]
```

```pyco
name :: distinct string

name.initial :: function() string {
    return this.trim()[0 ..< 1]
}

main :: function() (string, int, ?string) {
    who := name(" ana")
    maybe := ?name{}
    maybe = name("bo")
    return who.initial(), who.length(), maybe?.initial()
}
# expect: "a", 4, "b"
```

```pyco
main :: function() (?int, ?int, int, bool) {
    name := ?string{}
    missing := name?.find("b")
    name = " bob "
    return missing, name?.find("b"), name?.trim()?.length() ?? 0, name?.ends_with(" ") ?? false
}
# expect: none, 1, 3, true
```

A raw string ([01](01-lexical.md#string-literals)) holds backslashes and braces as written, and may span lines:

```pyco
main :: function() (string, string, string, int) {
    path := r"C:\data\maps"
    json := r#"{"name": "ana"}"#
    lines := r"first
  second"
    return path, json, lines, r"{x}".length()
}
# expect: "C:\\data\\maps", "{\"name\": \"ana\"}", "first\n  second", 3
```

A string in an optional or a struct is a value like any other:

```pyco
named :: struct { name ?string }

main :: function() (?string, ?string, named, string) {
    found := ?string{}
    found = "hello"
    return found, ?string{}, named { .name = "ana" }, found ?? ""
}
# expect: "hello", none, named { .name = "ana" }, "hello"
```

```pyco
main :: function() string {
    text := ""
    for index in 0 ..< 5 {
        text += "{index}"
    }
    return text + "!"
}
# expect: "01234!"
```

```pyco
main :: function() (int, string) {
    count := 0
    offsets := ""
    for offset, character in "aé€" {
        count++
        offsets += "{offset}:{character} "
    }
    return count, offsets
}
# expect: 3, "0:97 1:233 3:8364 "
```

```pyco
main :: function() ([]string, []string, ?int, bool, bool) {
    return "".split(","), ",a,,b".split(","), "abc".find(""), "abc".contains(""), "abc".ends_with("")
}
# expect: [""], ["", "a", "", "b"], 0, true, true
```

```pyco
main :: function() []string {
    separator := ""
    return "a,b".split(separator)   # expect trap empty_separator
}
```

```pyco
main :: function() []string {
    return "a,b".split("")   # expect error E1005 at '""'
}
```

```pyco
main :: function() string {
    word := "héllo"
    return word[0 ..< 2]   # expect trap string_boundary
}
```

```pyco
main :: function() string {
    word := "héllo"
    return word[2 ..< 2]   # expect trap string_boundary
}
```

```pyco
main :: function() string {
    word := "héllo"
    return word[2 ..< 3]   # expect trap string_boundary
}
```

```pyco
main :: function() int {
    count := 0
    for &character in "ab" {   # expect error E1006 at "&"
        count++
    }
    return count
}
```

```pyco
main :: function() string {
    word := "hello"
    return word[0]   # expect error E1001 at "word[0]"
}
```

## Format specifiers

An interpolation may end with a format specifier: `"{ratio:.2}"`. The specifier begins at the first `:` that stands
outside any brackets inside the interpolation, so `"{["a": 1]}"` has none.

```grammar
format_specifier = [ "0" ] [ width ] [ "." precision ] [ "x" | "b" | "e" ] .
```

| Part | Meaning | For |
|---|---|---|
| `width` | At least this many characters, padded on the left with spaces, or with zeros after a leading `0`; a negative number's `-` comes first and counts in the width (`{-5:03}` is `-05`). An infinity or NaN is always padded with spaces, since `000inf` would read as a number | Integers, floats |
| `.precision` | Exactly this many digits after the point, rounded to nearest with ties to even on the value's exact binary form | Floats |
| `x`, `b` | Hexadecimal (lower case) or binary digits, with a `-` for a negative value | Integers |
| `e` | Scientific form, with the shortest digits (or `precision` digits after the point), and the exponent as in [03](03-scalars-and-operators.md#formatting) | Floats |

An unknown specifier is an error (E1002), and so is one that does not suit the value's type (E1003). `.2f`, Python's
spelling, gets E1002 with a fix to `.2`. A width or a precision is at most 65,535 (E9921), a limit of the language's
version, the same for every host.

```pyco
main :: function() string {
    ratio := 2.0 / 3.0
    return "{ratio:.2} {255:x} {5:b} {7:03} {-5:03} {1234.5:e} {ratio:8.3}"
}
# expect: "0.67 ff 101 007 -05 1.2345e+03    0.667"
```

```pyco
main :: function() string {
    ratio := 0.5
    return "{ratio:.2f}"   # expect error E1002 at ".2f"
}
```

```pyco
main :: function() string {
    ratio := 0.5
    return "{ratio:x}"   # expect error E1003 at "x"
}
```

```pyco
main :: function() string {
    return "{7:70000}"   # expect error E9921 at "70000"
}
```

## The text form of a value

Every value except interface and function values has a text form, which is how it is written as a literal. It is what
interpolation writes, what the examples' `# expect:` lines are written in ([README](README.md#examples)), and how
traps and tools show values.

| Value | Text form |
|---|---|
| Integers, floats, `bool` | As in [03](03-scalars-and-operators.md#formatting) |
| A string | Its text when interpolated directly; inside another value, its quoted literal (`"ana"`), escaped as an expectation is |
| A struct | `point { .x = 1, .y = 2 }`, every field in declaration order; `marker {}` for a struct with no fields |
| An enum | `shape.circle(2.0)`, `priority.high`; a generic one with its arguments, `outcome[int].done(3)` |
| An optional | `none`, or its value's text form; when the value is itself an optional, `some(...)` around it |
| A result | `ok(42)`, `ok(1, 2)` for a success of several values, `failed(parse_error.bad_digit(3))` |
| An array, a span | `[1, 2, 3]`; an empty dynamic array or span `[]int{}`, an empty fixed array `[0]int{}` |
| A map | `["ana": 4, "cy": 1]`, in iteration order; an empty one `[string: int]{}` |
| A vector, a quaternion, a matrix | `vec3(1.0, 2.0, 3.0)`, `quat(0.0, 0.0, 0.0, 1.0)`, `mat3(vec3(...), vec3(...), vec3(...))` by columns |
| A distinct type | Its conversion from the base value: `meters(2.5)` |
| A handle | Its type and its 64 bits in hex: `test.object(0x0000000000000001)` ([20](20-the-host.md#handles)) |
| A task | Its type and its serial within its root: `async[int](1)`, and `async[int](0)` for the zero handle ([23](23-coroutines.md#what-a-task-handle-is)) |

A type defined in another module than a root module ([20](20-the-host.md#entry-points)), a host module's included, is
written with its module's path: `geometry.point { .x = 1.0, .y = 2.0 }`, `shapes.kind.square`. A root module's own
types are written by their names alone, as in every example.

Interpolating an interface or function value is an error (E1004).

```pyco
point :: struct { x int, y int }

main :: function() string {
    spot := point { .x = 1, .y = 2 }
    names := ["ana", "bo"]
    nothing := ?int{}
    return "{spot} {names} {vec2(0.5, 1.0)} {nothing} {names[0]}"
}
# expect: "point { .x = 1, .y = 2 } [\"ana\", \"bo\"] vec2(0.5, 1.0) none ana"
```

*Pending user review (AQ536, AQ562):* an empty array or map is written with its type, a result in parentheses where it
is an element of an array, an optional's value or a part of another result, and a type longer than 1,024 bytes cut as a
diagnostic cuts it ([16](16-type-definitions.md#aliases)):

```pyco
fault :: enum { gone, bad(code int) }

main :: function() string {
    rows := [](int or fault){}
    maybe := [](?int or fault){}
    held := []?(int or fault){}
    named := [string: int or fault]{}
    return "{rows} {maybe} {held} {named}"
}
# expect: "[](int or fault){} [](?int or fault){} []?(int or fault){} [string: int or fault]{}"
```

A struct's string is quoted inside it, an enum's case written with its enum, a result's case and an optional's value
as each holds it, and a distinct type's value as its conversion:

```pyco
point :: struct { x int, y int }
labelled :: struct { name string, at point }
shape :: enum { circle(radius float), dot }
priority :: enum { low = 1, high = 5 }
meters :: distinct float64
problem :: enum { empty }

measure :: function(text string) int or problem {
    if text == "" {
        fail problem.empty
    }
    return text.length()
}

main :: function() string {
    tag := labelled { .name = "a\"b", .at = point { .x = 1, .y = -2 } }
    round := shape.circle(2.0)
    level := priority.high
    wide := checked_add(int8(100), int8(27))
    over := checked_add(int8(100), int8(28))
    return "{tag} {round} {shape.dot} {level} {wide} {over} {measure("ab")} {measure("")} {meters(2.5)}"
}
# expect: "labelled { .name = \"a\\\"b\", .at = point { .x = 1, .y = -2 } } shape.circle(2.0) shape.dot priority.high 127 none ok(2) failed(problem.empty) meters(2.5)"
```

```pyco
show :: function(callback function(int) int) string {
    return "{callback}"   # expect error E1004 at "callback"
}

main :: function() string {
    return show(function(value int) int { return value })
}
```
