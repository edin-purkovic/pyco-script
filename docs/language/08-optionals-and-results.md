# 08 Optionals and results

`?T` is a value of type `T` or nothing, and `T or E` is a value of type `T` or a failure that carries a reason of type
`E`. They are how Pyco Script says a value may be missing, or that an operation may fail. There is no null: every
other type always holds a value. There are no exceptions either: a failure is a value the function returns, and
`try` passes one up in a word.

## Optionals

`?T` is the built-in generic enum `optional[T]` ([07](07-enums-and-match.md)), whose value is a `T` or nothing. The
`?` is a prefix and composes like `[]`: `[]?int` is an array of optional integers, `?[]int` an optional array.
Optionals may nest (`??int`), as generic code produces them.

- **`none`** is the empty optional of whatever optional type the context expects: an assigned variable's type, a
  parameter's, a result's, the other side of `==`, a conversion to a distinct type over an optional
  ([16](16-type-definitions.md#distinct-types)). Where nothing gives it a type (`nothing := none`) it is an error
  (E0801) whose fix writes `?int{}`. `?T{}` is `none`.
- **A `T` converts to `?T` wherever a `?T` is expected**: `return index` in a function that returns `?int`,
  `maybe = 5`, an argument for a `?T` parameter. This and its twin for results ([below](#results)) are Pyco Script's
  only implicit conversions: each wraps a value, loses nothing and can't be read two ways, and writing the wrapping at
  every such place would be noise. *Pending user review (plans/006-abstraction 02 R19):* a value's conversion to an
  interface it satisfies ([13](13-interfaces.md#satisfying-an-interface)) is a third, made at the same places.
- **A `?T` is not a `T`.** Using an optional where its value is needed (`find(key) + 1`) is an error (E0802) whose
  fixes unwrap it, with `??` or `if`.
- `==` and `!=` compare optionals: equal when both are empty, or both hold equal values; `maybe == none` asks whether
  it is empty ([11](11-values-and-references.md#equality)).
- An optional needs none of the forms below to be stored, passed, returned or compared with `none`. Only taking its
  value out does, and that is done with them, not with `match` or `is`: an optional is no enum a program takes apart
  by its cases, and a `match` or an `is` on one is an error (E0806). Its fix writes the form that says it: a value
  bound with `if value := maybe`, and `maybe == none` for the empty case.

## Results

```grammar
type           = type_operand [ "or" type_operand ] .
results        = type | "(" type "," type { "," type } [ "," ] ")" [ "or" type_operand ] .
fail_statement = "fail" expression .
```

`T or E`, read as plain English, is a result: a `T` when an operation succeeds, or a failure that carries an `E` when
it fails. `T` is what a success gives, and `E` what a failure carries: usually an enum of its own, so that a `match`
on the error is exhaustive too. A result is a built-in enum with two cases, `ok(value T)` and `failed(error E)`, and
has no name of its own, so no name joins the universe for it and `result` is free for a local.

- **`or` in a type** joins the success type on its left to the error type on its right, once: a second error type,
  `a or b or c`, is an error (E0810), since several kinds of failure are one enum's cases. `?` and `[]` bind tighter:
  `?level or load_error` is an optional level, or a load error. Parentheses group a type, so an array of results is
  `[](level or load_error)`. In an expression `or` is no operator (E0313, [03](03-scalars-and-operators.md#logic));
  [grammar.md](grammar.md#ambiguities) says where a type sits inside one.
- **In a signature `or` belongs to the results:** `parse :: function(text string) (layout, int) or parse_error`
  returns both values, or the error. A success of several values is taken out whole wherever its values are
  ([below](#getting-the-value-out)).
- **A `T` converts to `T or E` wherever one is expected**, as a `T` converts to `?T`: `return build(layout)` in a
  function that returns `level or load_error`, and `return shape, count` in one that returns
  `(layout, int) or parse_error`.
- **`fail error`** returns a failure from a function that returns a result, and runs the function's deferred blocks as
  `return` does ([04](04-statements.md#defer)): `fail load_error.missing(path)`. Its error has type `E` (E0316
  otherwise). `fail` in a function that returns no result is an error (E0809). Like `return`, it ends its block
  ([05](05-functions.md#returns)).
- **A result is made** from a `T`, by the wrapping above, by a call that returns one, or by `fail`. No expression
  builds a failure without returning it, so `ok` and `failed` are names only in a pattern, after a dot, and a local
  may still be called `failed`.
- A `T or E` is not a `T` (E0802), and two results are equal when they are the same case with equal values
  ([11](11-values-and-references.md#equality)).
- **`match` and `is` take a result apart**, since both of its cases carry data: `.ok(value)` and `.failed(error)`
  ([07](07-enums-and-match.md#match)). A success of several values lists each, as any payload does, with `_` for one
  that is not needed: `.ok(shape, _)`.

```pyco
parse_error :: enum { empty, bad_digit(position int) }

digit :: function(code int, position int) int or parse_error {
    if code < '0' || code > '9' {
        fail parse_error.bad_digit(position)
    }
    return code - '0'
}

where_wrong :: function(first int, second int) int {
    tens := digit(first, 0)
    ones := digit(second, 1)
    if value := tens {
        return match ones {
            .ok(unit) => value * 10 + unit
            .failed(error) => match error {
                .empty => -1
                .bad_digit(position) => -10 - position
            }
        }
    }
    return -10
}

main :: function() (int, int, int) {
    return where_wrong('4', '2'), where_wrong('4', 'x'), where_wrong('x', '2')
}
# expect: 42, -11, -10
```

A result's text form names its case: `ok(...)` around the success values, or `failed(...)` around the error
([10](10-strings.md#the-text-form-of-a-value)).

```pyco
parse_error :: enum { empty, bad_digit(position int) }

digit :: function(code int, position int) int or parse_error {
    if code == 0 {
        fail parse_error.empty
    }
    if code < '0' || code > '9' {
        fail parse_error.bad_digit(position)
    }
    return code - '0'
}

main :: function() (int or parse_error, int or parse_error, int or parse_error) {
    return digit('7', 0), digit('x', 1), digit(0, 2)
}
# expect: ok(7), failed(parse_error.bad_digit(1)), failed(parse_error.empty)
```

```pyco
parse_error :: enum { empty }

split :: function(code int) (int, int) or parse_error {
    if code < 0 {
        fail parse_error.empty
    }
    return code / 10, code % 10
}

main :: function() (int, int) or parse_error {
    return split(42)
}
# expect: ok(4, 2)
```

```pyco
problem :: enum { negative }

check :: function(value int) int {
    if value < 0 {
        fail problem.negative   # expect error E0809 at "fail"
    }
    return value
}

main :: function() int {
    return check(1)
}
```

```pyco
parse_error :: enum { empty }
load_error :: enum { missing }

load :: function(text int) int or parse_error or load_error {   # expect error E0810 at "or load_error"
    return text
}

main :: function() int {
    return 0
}
```

## Getting the value out

These forms take the value out of an optional and out of a result alike. For a result, a failure is what is empty for
an optional; only `match` and `is` see its error. A success of several values comes out whole: a form that names the
value names each of them, as a destructuring does ([05](05-functions.md#multiple-results)), its number of names the
number of values, and one for an optional (E0515).

- **`if value := maybe { ... } else { ... }`.** In an `if` header, `:=` binds the value when there is one, and runs
  the first block; the name, which obeys the shadowing ban, is visible in that block only. The `else` block runs when
  there is none. The expression must be an optional or a result (E0803). `if shape, count := parse(text)` binds each
  value of the success. With `&` or `&mutable` before one name, `if &mutable count := scores[key]`, the expression is
  a map's index and the name is the key's value where the map holds it, not a copy
  ([09](09-arrays-and-maps.md#indexing-and-slicing)).
- **`maybe ?? fallback`** is the value, or `fallback` when there is none. `fallback` has type `T` and is evaluated
  only when needed. `??` binds below arithmetic, bitwise operators and shifts and above the comparisons, and chains to
  the right ([03](03-scalars-and-operators.md#precedence)): `lookup(key) ?? 0 > limit` is `(lookup(key) ?? 0) > limit`,
  and `first ?? second ?? 0` is `first ?? (second ?? 0)`. A fallback is one value, so `??` takes a success of one
  value: on a result whose success is several, it is an error (E0811) whose fix writes the `else` guard.
- **The `else` guard**, `player := find(name) else { return 0 }`, declares `player` as the value, of type `T`, when
  there is one, and runs the block when there is none. It is the form for a value the rest of a block needs:
  - The block may not fall through (E0807): it must end as a function body with results must
    ([05](05-functions.md#returns)), or in a `break` or `continue`. `next := queue.pop() else { break }` is the
    loop form.
  - It declares a name for the value, or for each value of a result's success
    (`shape, count := parse(text) else { return 0 }`), which obeys the shadowing ban, visible from the guard to the
    end of its block. Its right side is one optional or result (E0803), and a result's error is discarded.
- **`must(maybe)` and `must(maybe, message)`** give the value, or every value of a result's success
  (`shape, count := must(parse(text))`), and **trap** when there is none: with
  `none_unwrapped` on an empty optional, and with `failure_unwrapped` on a failed result. The trap carries the
  message, a `string` evaluated only when the trap happens, as `assert`'s is ([04](04-statements.md#assert)), and for
  a result the error's text form after it ([10](10-strings.md#the-text-form-of-a-value)), so the report says why as
  well as what: `the value was checked: problem.negative`, the `: ` going with the message, and the error's text form
  alone for `must(result)` with none. A trap while the message is made is that trap, at its own position. `must` is
  for a value that is there unless the program is wrong, and it is easy to search for.
  `.unwrap()`, the spelling of other languages, is an error (E0805) whose fix writes `must(...)`.
- **`maybe?.field` and `maybe?.method()`** read a field or call a method of an optional's value when there is one,
  and are `none` when there is not. Whatever a `.` names on the value, `?.` names: a vector's component or swizzle and
  a matrix's column ([15](15-vectors-and-matrices.md)) as well. The result is an optional of the field's or method's
  type (not nested further): a `?int` field gives a `?int`. A distinct type over an optional is a type of its own
  ([16](16-type-definitions.md#distinct-types)), so a field of one, `reading :: distinct ?float`, gives a `?reading`.
  `?.` is for optionals only. The methods a string, an array, a fixed array and a map have of their own
  ([10](10-strings.md), [09](09-arrays-and-maps.md)) are called through it as any other.
- `maybe?.method()` on a method that returns nothing is a statement only (its result used as a value is E0514). On a
  `mutable` method, or an array's or a map's method that changes it (`push`, `remove`, `sort`), it needs an assignable
  optional ([06](06-structs-and-methods.md#methods)), and it changes the value the optional holds, in place.
- **A step works on the value where it stands,** and copies nothing: in a variable, a field or an element
  (`rooms[i].guest?.name()`), in a map's entry (`scores["ana"]?.best()`), or in what the step before it names
  (`house.owner?.pet?.name()`). In parentheses it is a value ([11](11-values-and-references.md#exclusivity)). The
  optional is tested first; where it holds a value the arguments are evaluated, in order, and the value is found after
  them, as an element's receiver is. So every step up to a method's result is one path, and an argument may not write
  what holds it (E0511).
- `?.` needs an optional on its left, and `??`, `try` and `must` an optional or a result (E0804).

```grammar
guard_declaration = identifier_list ":=" expression "else" block .
```

```pyco
find_index :: function(target int) ?int {
    for index in 0 ..< 10 {
        if index * index == target {
            return index
        }
    }
    return none
}

main :: function() (int, int, bool, ?int) {
    root := find_index(49) ?? -1
    missing := find_index(50) ?? -1
    found := false
    if value := find_index(16) {
        found = value == 4
    }
    return root, missing, found, find_index(81)
}
# expect: 7, -1, true, 9
```

```pyco
player :: struct { health int = 100 }

find :: function(name string) ?player {
    if name == "ana" {
        return player{}
    }
    return none
}

main :: function() (?int, ?int, int) {
    first := ?int{}
    second := ?int{}
    second = 3
    return find("ana")?.health, find("bo")?.health, first ?? second ?? 0
}
# expect: 100, none, 3
```

```pyco
bag :: struct { items []int = [1, 2] }

bag.at :: function(index int) int {
    return this.items[index]
}

bag.add :: mutable function(item int) {
    this.items.push(item)
}

chest :: struct { bag ?bag = bag{} }

room :: struct { chest ?chest = chest{} }

next :: function(&mutable counter int) int {
    counter += 1
    return counter
}

main :: function() (?int, ?int, []int, ?int, int) {
    rooms := [room{}, room { .chest = none }]
    named := ["hall": bag{}]
    kept := bag_of()
    before := kept
    counter := 0
    kept?.add(next(&mutable counter))
    first := rooms[0].chest?.bag?.at(1)
    second := rooms[1].chest?.bag?.at(next(&mutable counter))   # no bag, so its argument is not evaluated
    return first, second, kept?.items ?? before?.items ?? []int{}, named["hall"]?.at(0), counter
}

bag_of :: function() ?bag {
    return bag{}
}
# expect: 2, none, [1, 2, 1], 1, 1
```

```pyco
reading :: distinct ?float
plain :: ?float

reading.known :: function() bool {
    return plain(this) != none
}

probe :: struct { place vec3 = vec3(1.0, 2.0, 3.0), level reading }

main :: function() (?float, ?vec2, ?bool, ?float) {
    found := ?probe{}
    missing := found?.place?.y
    found = probe{}
    return found?.place?.z, found?.place?.yx, found?.level?.known(), missing
}
# expect: 3.0, vec2(2.0, 1.0), false, none
```

An optional of an optional holds an empty inner one as a value, so it is not `none` itself; its text form writes
`some(...)` around the inner one ([10](10-strings.md)):

```pyco
main :: function() (??int, ??int, ??int) {
    held := ?int{}
    held = 4
    full := ??int{}
    full = held
    empty_inside := ??int{}
    empty_inside = ?int{}
    return full, empty_inside, ??int{}
}
# expect: some(4), some(none), none
```

```pyco
find_index :: function(target int) ?int {
    for index in 0 ..< 10 {
        if index * index == target {
            return index
        }
    }
    return none
}

scaled :: function(target int) int {
    root := find_index(target) else {
        return 0
    }
    return root * 10
}

main :: function() (int, int) {
    return scaled(36), scaled(37)
}
# expect: 60, 0
```

```pyco
take :: function(&mutable left int) ?int {
    if left == 0 {
        return none
    }
    left--
    return left
}

main :: function() int {
    left := 3
    total := 0
    while {
        next := take(&mutable left) else {
            break
        }
        total += next
    }
    return total
}
# expect: 3
```

```pyco
counter :: struct { value int }

counter.advance :: mutable function() {
    this.value += 1
}

main :: function() int {
    maybe := ?counter{}
    maybe?.advance()
    maybe = counter{}
    maybe?.advance()
    maybe?.advance()
    return maybe?.value ?? 0
}
# expect: 2
```

The optional may stand anywhere a variable's path reaches, a field or an element, and hold an interface value:

```pyco
meter :: interface {
    advance :: mutable function() int,
}

counter :: struct { value int }

counter.advance :: mutable function() int {
    this.value += 1
    return this.value
}

panel :: struct { main ?meter, spares []?counter = [none, counter { .value = 5 }] }

main :: function() (?int, ?int, []?counter, int) {
    panels := [panel{}, panel{}]
    panels[1].main = counter{}
    kept := panels[1].spares
    first := panels[1].main?.advance()
    second := panels[1].main?.advance()
    _ = panels[1].spares[0]?.advance()
    _ = panels[1].spares[1]?.advance()
    return first, second, panels[1].spares, kept[1]?.value ?? 0
}
# expect: 1, 2, [none, counter { .value = 6 }], 5
```

An array in an optional is changed the same way, where there is one:

```pyco
basket :: struct { items ?[]int }

main :: function() (?int, ?int, ?[]int) {
    full := basket { .items = [3, 1, 2] }
    empty := basket {}
    full.items?.sort()
    full.items?.push(7)
    empty.items?.push(7)
    return full.items?.last(), empty.items?.length(), full.items
}
# expect: 7, none, [1, 2, 3, 7]
```

```pyco
main :: function() int {
    empty := ?int{}
    return must(empty, "the count was set")   # expect trap none_unwrapped: "the count was set"
}
```

```pyco
problem :: enum { negative }

checked :: function(value int) int or problem {
    if value < 0 {
        fail problem.negative
    }
    return value
}

main :: function() int {
    return must(checked(-1), "the value was checked")   # expect trap failure_unwrapped: "the value was checked: problem.negative"
}
```

```pyco
main :: function() int {
    nothing := none   # expect error E0801 at "none"
    return 0
}
```

```pyco
find :: function(target int) ?int {
    return target
}

main :: function() int {
    return find(3) + 1   # expect error E0802 at "find(3)"
}
```

```pyco
main :: function() int {
    count := 5
    if value := count {   # expect error E0803 at "count"
        return value
    }
    return 0
}
```

```pyco
find :: function(target int) ?int {
    return target
}

main :: function() int {
    value, extra := find(3) else {   # expect error E0515 at "value, extra"
        return 0
    }
    return value + extra
}
```

```pyco
main :: function() int {
    count := 5
    return count ?? 0   # expect error E0804 at "??"
}
```

```pyco
main :: function() int {
    maybe := ?int{}
    maybe = 3
    return maybe.unwrap()   # expect error E0805 at ".unwrap()"
}
```

```pyco
main :: function() int {
    maybe := ?int{}
    maybe = 5
    return match maybe {   # expect error E0806 at "match"
        .some(value) => value * 2
        .none => 0
    }
}
```

```pyco
main :: function() int {
    maybe := ?int{}
    value := maybe else {
        maybe = 1
    }   # expect error E0807 at "}"
    return value
}
```

```pyco
parse_error :: enum { empty }

parse :: function(text int) (int, int) or parse_error {
    return text / 10, text % 10
}

main :: function() int {
    count := parse(42) ?? 0   # expect error E0811 at "??"
    return count
}
```

```pyco
main :: function() (bool, bool) {
    limit := 3
    maybe := ?int{}
    maybe = 5
    ready := false
    return maybe ?? 0 > limit, ready || maybe ?? 0 == 5
}
# expect: true, true
```

## Passing a failure up

```grammar
try_expression = "try" unary .
```

`try expression` takes a result and gives its value, or every value of a success of several
(`shape, count := try parse(text)`). When it holds a failure, `try` returns that failure
from the enclosing function, running the function's deferred blocks as `return` does
([04](04-statements.md#defer)). On a `?T` it gives the value, or returns `none` from a function that returns an
optional. So a function that calls several that may fail reads as the steps it takes, with no check after each.

- `try` binds as the unary operators do ([03](03-scalars-and-operators.md#precedence)): `try parse(text) + 1` is
  `(try parse(text)) + 1`.
- **The enclosing function must be able to return the failure:** for a result, its own result is a result with the
  same `E`; for an optional, its result is an optional. Anything else is an error (E0808), whose fix converts the
  error with a `match`.
- A deferred block runs while its function is already leaving, so `try` in one is an error (E0416), as `return` is.

```pyco
parse_error :: enum { empty, bad_digit(position int) }

digit :: function(code int, position int) int or parse_error {
    if code < '0' || code > '9' {
        fail parse_error.bad_digit(position)
    }
    return code - '0'
}

number :: function(first int, second int) int or parse_error {
    tens := try digit(first, 0)
    ones := try digit(second, 1)
    return tens * 10 + ones
}

main :: function() (int, int, bool) {
    return number('4', '2') ?? -1, number('4', 'x') ?? -1, number('x', 'x') is .failed(_)
}
# expect: 42, -1, true
```

```pyco
parse_error :: enum { empty }

parse :: function(text int) (int, int) or parse_error {
    if text == 0 {
        fail parse_error.empty
    }
    return text / 10, text % 10
}

sum :: function(text int) int or parse_error {
    tens, ones := try parse(text)
    return tens + ones
}

main :: function() (int, int, bool) {
    first, second := parse(42) else {
        return 0, 0, false
    }
    return first * 10 + second, sum(42) ?? -1, sum(0) is .failed(_)
}
# expect: 42, 6, true
```

```pyco
first_even :: function(limit int) ?int {
    for value in 1 ..< limit {
        if value % 2 == 0 {
            return value
        }
    }
    return none
}

twice_first_even :: function(limit int) ?int {
    found := try first_even(limit)
    return found * 2
}

main :: function() (?int, ?int) {
    return twice_first_even(10), twice_first_even(2)
}
# expect: 4, none
```

```pyco
parse_error :: enum { empty }
load_error :: enum { missing }

parse :: function(text int) int or parse_error {
    if text == 0 {
        fail parse_error.empty
    }
    return text
}

load :: function(text int) int or load_error {
    value := try parse(text)   # expect error E0808 at "try parse(text)"
    return value
}

main :: function() int {
    return load(1) ?? 0
}
```

```pyco
problem :: enum { closed }

close :: function() int or problem {
    return 0
}

work :: function() int or problem {
    defer {
        _ = try close()   # expect error E0416 at "try close()"
    }
    return 1
}

main :: function() int {
    return work() ?? 0
}
```

## Which to use

- **A bug traps:** an index past the end, a broken invariant, an `assert` that fails ([04](04-statements.md#assert)).
  Nothing in the program is expected to handle it.
- **A value that may be missing is a `?T`:** a lookup that finds nothing, a search with no match, a field not yet
  set. Missing is no error, and there is nothing more to say about it.
- **A failure with a reason is a `T or E`:** a file that can't be read, text that doesn't parse. The caller
  decides what the reason means, and `try` hands it up when the caller can't.
