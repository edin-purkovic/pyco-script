# 07 Enums and match

An enum is a type whose value is one of a fixed set of cases, each of which may carry values of its own (its payload).
`match` takes a value apart by its case, and the compiler checks that every case is handled.

## Enum definitions

```grammar
enum_definition = type_name [ type_parameters ] "::" "enum" [ type_name ] "{" case { "," case } [ "," ] "}" .
case            = annotations name [ "(" payload_field { "," payload_field } [ "," ] ")" ] [ "=" expression ] .
payload_field   = name type .
```

`shape :: enum { circle(radius float), rectangle(width float, height float), empty }` defines an enum. Each case is a
name, with its payload declared like a parameter list. As with struct fields, the cases are separated by commas and
the braces are a literal's.

- Two cases with one name are an error (E0701).
- Two payload fields with one name in one case are an error (E0201), as two parameters are. A field may share its
  name with another case's field, a case, a method or a module-level definition: a payload's fields are positional,
  never looked up by name.
- An enum may not contain itself by value, as a struct may not (E0603); `[]tree` gives the indirection a recursive
  enum needs.
- Methods may be defined on an enum like on a struct ([06](06-structs-and-methods.md#methods)), and `this` is the enum
  value.

**A value is built by naming its enum and its case:** `shape.circle(2.0)`, `shape.empty`. The payload's values are
positional and all required, like a call's arguments (E0505, E0506), and a case without a payload is written without
parentheses, as its pattern is: `shape.empty()` is an error (E0505). A case without its enum's name in an expression
(`.circle(2.0)`) is an error (E0702) whose fix adds it: the leading-dot form is for patterns only. An enum's default
value, `shape{}`, is its first case, each payload field at its type's default: `shape.circle(0.0)`
([06](06-structs-and-methods.md#default-values)).

```pyco
color :: enum { red, red }   # expect error E0701 at "red" (2)

main :: function() int {
    return 1
}
```

```pyco
shape :: enum { circle(radius float), empty }

main :: function() shape {
    return .circle(1.0)   # expect error E0702 at ".circle"
}
```

```pyco
tree :: enum { leaf, branch(left tree, right tree) }   # expect error E0603 at "tree" (2)

main :: function() int {
    return 1
}
```

## Enums without payloads

An enum whose cases carry no payload has an integer value for each case: its position from 0, or a constant integer
written after `=`. `int(e)` (or any integer type) converts an enum to its value, and `priority(n)` converts an integer
back, trapping with `conversion_out_of_range` when no case has that value. Hosts and saved data rely on these numbers,
so they are part of the type. The values are constants of the enum's **underlying type**, `int` unless an integer type
follows `enum`, and the enum is stored as one: `layer :: enum uint8 { ground, water = 4 }` is a `uint8`, so a host can
lay out a compact field of it ([20](20-the-host.md#host-layouts)).

- Explicit values are only for enums without payloads, must be constant integers that fit the underlying type, and
  must differ; anything else is an error (E0703).
- An underlying type that is not an integer type, or one written on an enum with payloads, is an error (E0710).
- An enum with payloads has no integer conversion (E0310).
- Its default value, `priority{}`, is its first case.

```pyco
priority :: enum { low = 1, normal = 5, high = 10 }

main :: function() (int, priority, priority) {
    level := priority(5)
    return int(priority.high), level, priority{}
}
# expect: 10, priority.normal, priority.low
```

```pyco
priority :: enum { low = 1, normal = 5, high = 10 }

main :: function() priority {
    value := 7
    return priority(value)   # expect trap conversion_out_of_range
}
```

```pyco
priority :: enum { low = 1, high = 1 }   # expect error E0703 at "1" (2)

main :: function() int {
    return 1
}
```

```pyco
layer :: enum uint8 { ground, water = 4 }

main :: function() (uint8, layer, layer) {
    return uint8(layer.water), layer(4), layer{}
}
# expect: 4, layer.water, layer.ground
```

```pyco
layer :: enum uint8 { ground, deep = 300 }   # expect error E0703 at "300"

main :: function() int {
    return 1
}
```

```pyco
shape :: enum uint8 { circle(radius float), empty }   # expect error E0710 at "uint8"

main :: function() int {
    return 1
}
```

## match

```grammar
match    = "match" expression "{" [ arm { line_end arm } [ line_end ] ] "}" .
arm      = pattern { "|" pattern } "=>" ( expression | statement | block ) .
pattern  = "." member_name [ "(" binding { "," binding } [ "," ] ")" ] | constant [ ( "..<" | "..=" ) constant ]
           | "_" .
binding  = name | "_" .
constant = [ "-" ] integer_literal | character_literal | string_literal | raw_string | "true" | "false" .
member_name = name | "none" .
```

`match value { ... }` compares a value with each arm's pattern in order and runs the first arm that matches. Its body
is a block, so each arm stands on a line of its own ([01](01-lexical.md#how-statements-end)): `pattern => result`.
`->` or `:` in place of `=>`, the spellings of other languages, is an error (E0707) with a fix.

**Patterns:**

- **`.case(bindings)`** matches a case of the value's enum. Each payload field is bound, in order, to a name, which
  obeys the shadowing ban, or to `_` to ignore it. Every field is listed: a pattern naming the wrong number is an error
  (E0705), and a case with a payload written without one (`.circle`) is an error (E0709) whose fix adds `_` for each
  field.
- **`.case`** alone matches a case that has no payload.
- **A constant** (an integer, character, string or bool) matches an equal value, and **a range of integer constants**
  (`1 ..= 3`) matches every value in it.
- **`_`** matches anything.
- **Patterns joined by `|`** (`'a' ..= 'z' | 'A' ..= 'Z' | '_'`) are one arm's alternatives: the arm runs when any of
  them matches, each tried in order on the subject, which is evaluated once. Every alternative binds the same names,
  each to a payload field of one type, so `.circle(size) | .square(size) => size` stands and `.circle(_) | .empty`
  binds nothing; alternatives that bind other names, or a name of other types, are an error (E0712) at the first that
  differs. A line ending in `|` goes on, and no line starts with one.
- A pattern that is not a case of the value's enum, or a constant of another type, is an error (E0706). An integer
  constant takes the value's type, as beside an operator, so one it can't hold (`300` against a `uint8`) is E0304.
- A result is taken apart as any enum is, by `.ok(value)` and `.failed(error)`, and an optional is not: a `match` on
  one is an error (E0806) whose fix writes `if value := maybe` ([08](08-optionals-and-results.md#optionals)).

**Exhaustiveness.** A `match` must cover every value its subject can have: every case of an enum, both values of a
`bool`, and the whole range of an integer type, which its constants and ranges may cover without a `_`; a match on
strings needs a `_` arm. One that does not is an error (E0704) that lists what is
missing, with a fix that adds those arms; a `match` with no arm yet, `match value { }`, is one, its fix writing an arm
for every case. An arm that can never be reached, because an earlier arm or `_` already
covers everything it matches, or because its range is empty (`5 ..= 3`), is a warning (W0701). An arm of alternatives
covers what any of them does; an alternative that adds nothing to the arms before it and to the alternatives before it
is that warning at the alternative, `_` included.

A tokenizer's classes, each one arm of alternatives, and a payload bound by either of two cases:

```pyco
classify :: function(c uint8) int {
    return match c {
        'a' ..= 'z' | 'A' ..= 'Z' | '_' => 1
        '0' ..= '9' => 2
        ' ' | '\t' | '\n' => 3
        _ => 0
    }
}

figure :: enum { circle(size float), square(size float), empty }

size_of :: function(f figure) float {
    return match f {
        .circle(size) | .square(size) => size
        .empty => 0.0
    }
}

main :: function() (int, int, int, int, float, float, bool) {
    round := figure.circle(1.0)
    return classify('q'), classify('_'), classify('7'), classify('+'), size_of(figure.square(2.5)), size_of(figure.empty), round is .circle(_) | .square(_)
}
# expect: 1, 1, 2, 0, 2.5, 0.0, true
```

Alternatives that bind other names can't share the arm's one block:

```pyco
figure :: enum { circle(size float), square(side float) }

measure :: function(f figure) float {
    return match f {
        .circle(size) | .square(side) => 1.0   # expect error E0712 at ".square(side)"
    }
}

main :: function() float {
    return measure(figure.circle(2.0))
}
```

On an enum that will grow, prefer listing every case to writing `_`: when a case is added, every `match` without `_`
reports it until it is handled, where a `_` would take the new case silently.

**As an expression,** a `match` gives the value of the arm that ran. Every arm is then an expression, and all have one
type (untyped constants adapt, and wait where every arm is one, as with the ternary); an arm of another type, or one
with no value, is an error (E0708). **As a statement,** each arm is a statement or a block.

```pyco
PI :: 3.14159

shape :: enum {
    circle(radius float),
    rectangle(width float, height float),
    empty,
}

shape.area :: function() float {
    return match this {
        .circle(radius) => PI * radius * radius
        .rectangle(width, height) => width * height
        .empty => 0.0
    }
}

main :: function() (float, float, float) {
    return shape.circle(1.0).area(), shape.rectangle(2.0, 3.0).area(), shape.empty.area()
}
# expect: 3.14159, 6.0, 0.0
```

An arm may build a new value from its bindings, which is written in its text form as it is built
([10](10-strings.md#the-text-form-of-a-value)):

```pyco
shape :: enum { circle(radius float), rectangle(width float, height float), empty }

grown :: function(s shape, by_much float) shape {
    return match s {
        .circle(radius) => shape.circle(radius + by_much)
        .rectangle(width, height) => shape.rectangle(width + by_much, height + by_much)
        .empty => shape.empty
    }
}

main :: function() (shape, shape, shape, bool) {
    still := grown(shape.empty, 2.0)
    return grown(shape.circle(1.0), 0.5), grown(shape.rectangle(2.0, 3.0), 1.0), still, still == shape.circle(0.0)
}
# expect: shape.circle(1.5), shape.rectangle(3.0, 4.0), shape.empty, false
```

```pyco
describe :: function(count int) string {
    return match count {
        0 => "none"
        1 ..= 3 => "few"
        _ => "many"
    }
}

main :: function() (string, string, string) {
    return describe(0), describe(2), describe(40)
}
# expect: "none", "few", "many"
```

A negative integer, a character and a string are constants as well, and a range of characters is a range of
integers:

```pyco
classify :: function(value int, letter int, word string) (string, string, string) {
    sign := match value {
        -1 => "minus one"
        0 => "zero"
        _ => "other"
    }
    kind := match letter {
        'a' ..= 'z' => "lower"
        _ => "other"
    }
    greeting := match word {
        "hello" => "greeting"
        _ => "other"
    }
    return sign, kind, greeting
}

main :: function() (string, string, string) {
    return classify(-1, 'q', "hello")
}
# expect: "minus one", "lower", "greeting"
```

```pyco
half :: function(value uint8) string {
    return match value {
        0 ..< 128 => "low"
        128 ..= 255 => "high"
    }
}

main :: function() (string, string) {
    return half(5), half(200)
}
# expect: "low", "high"
```

```pyco
main :: function() int {
    total := 0
    for index in 0 ..< 4 {
        match index % 2 == 0 {
            true => total += 10
            false => {
                total += 1
            }
        }
    }
    return total
}
# expect: 22
```

```pyco
shape :: enum { circle(radius float), empty }

shape.area :: function() float {
    return match this {   # expect error E0704 at "match"
        .circle(radius) => radius * radius
    }
}

main :: function() float {
    return shape.empty.area()
}
```

```pyco
shape :: enum { rectangle(width float, height float), empty }

shape.area :: function() float {
    return match this {
        .rectangle(width) => width   # expect error E0705 at ".rectangle(width)"
        .empty => 0.0
    }
}

main :: function() float {
    return shape.empty.area()
}
```

```pyco
shape :: enum { circle(radius float), empty }

shape.area :: function() float {
    return match this {
        .square(side) => side * side   # expect error E0706 at ".square(side)"
        _ => 0.0
    }
}

main :: function() float {
    return shape.empty.area()
}
```

```pyco
shape :: enum { circle(radius float), empty }

shape.area :: function() float {
    return match this {
        .circle(radius) => radius * radius
        .empty -> 0.0   # expect error E0707 at "->"
    }
}

main :: function() float {
    return shape.empty.area()
}
```

```pyco
shape :: enum { circle(radius float), empty }

shape.label :: function() float {
    return match this {
        .circle(radius) => radius
        .empty => "none"   # expect error E0708 at '"none"'
    }
}

main :: function() float {
    return shape.empty.label()
}
```

```pyco
shape :: enum { circle(radius float), empty }

shape.area :: function() float {
    return match this {
        .circle => 1.0   # expect error E0709 at ".circle"
        .empty => 0.0
    }
}

main :: function() float {
    return shape.empty.area()
}
```

```pyco
describe :: function(count int) string {
    return match count {
        _ => "any"
        0 => "none"   # expect warning W0701 at "0 =>"
    }
}

main :: function() string {
    return describe(0)
}
# expect: "any"
```

## is

```grammar
comparison = fallback [ comparison_operator fallback | "is" pattern { "|" pattern } ] .
```

`value is pattern` is a `bool` that asks whether a value matches one pattern, without listing the others:
`if event is .key_pressed(code) { handle(code) }`.

- Its patterns are `match`'s, alternatives joined by `|` included, every payload field listed (E0705), with `_` where
  one is unused, and a pattern that can't match the value's type is an error (E0706). On an optional it is an error
  (E0806), as `match` is. A pattern that matches every value (`value is _`) makes it always true, a warning (W0701).
- **Its bindings exist only where `is` is the whole condition of an `if` or a `while`**, in the block that condition
  guards: an `if`'s first block, or a `while`'s body. Anywhere else (`pressed := event is .key_pressed(code)`, or
  inside `&&`), a pattern that binds a name is an error (E0711) whose fix writes `_` for it.
- `is` stands at the comparisons' level ([03](03-scalars-and-operators.md#precedence)), and like a comparison it does
  not chain.

```pyco
event :: enum { key_pressed(code int), closed, resized(width int, height int) }

handle :: function(happened event) int {
    if happened is .key_pressed(code) {
        return code
    }
    if happened is .closed {
        return -1
    }
    return 0
}

main :: function() (int, int, int, bool) {
    wide := event.resized(800, 600) is .resized(_, _)
    return handle(event.key_pressed(65)), handle(event.closed), handle(event.resized(1, 2)), wide
}
# expect: 65, -1, 0, true
```

```pyco
event :: enum { key_pressed(code int), closed }

main :: function() bool {
    happened := event.closed
    pressed := happened is .key_pressed(code)   # expect error E0711 at "code"
    return pressed
}
```
