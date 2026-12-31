# 04 Statements

A function body is a block, and a block is a sequence of statements, each ending at the end of its line
([01](01-lexical.md#how-statements-end)). Declarations are in [02](02-declarations-and-scopes.md), and `return` with
functions in [05](05-functions.md#returns). This chapter covers the rest.

## Expression statements

Only an expression that does something may stand as a statement: a call, an assignment, a compound assignment, an
increment or decrement, or a discard (`_ = expression`). Any other expression as a statement is an error (E0402):
it computes a value and drops it. When the statement is a comparison such as `count == 2`, the note suggests the
assignment `count = 2`.

A call whose function returns a value must use that value. A call statement that drops one is an error (E0403), with a
fix that inserts `_ = ` in front of it. Host functions follow the same rule, with no exemption.

```pyco
main :: function() int {
    count := 1
    count == 2   # expect error E0402 at "count == 2"
    return count
}
```

```pyco
roll :: function() int {
    return 4
}

main :: function() int {
    roll()   # expect error E0403 at "roll()"
    return 1
}
```

## Discarding a result

`_` is the blank. `_ = expression` evaluates the expression and drops its value, whatever it is, a call with several
results included. A call that returns nothing has no value to drop, so `_ = reset()` is an error (E0514). On the left of
`:=` or `=`, a `_` in a list drops that one value. `_` is never declared and holds nothing: reading it, as in
`value := _`, is an error (E0404), and so is `_ := value`, whose fix is `_ = value`.

```pyco
roll :: function() int {
    return 4
}

divide :: function(value int, divisor int) (int, int) {
    return value / divisor, value % divisor
}

main :: function() int {
    _ = roll()
    quotient, _ := divide(17, 5)
    _ = divide(1, 1)
    return quotient
}
# expect: 3
```

```pyco
main :: function() int {
    value := _   # expect error E0404 at "_"
    return value
}
```

```pyco
reset :: function() {
}

main :: function() int {
    _ = reset()   # expect error E0514 at "reset()"
    return 1
}
```

## Assignment

```grammar
assignment = target_list "=" expression_list | target compound_operator expression .
target_list = target { "," target } .
target = expression | "_" .
compound_operator = "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
```

`target = value` stores a value of the target's type (E0316 otherwise) in an existing variable: a local, or a
`&mutable` parameter, or a field or element of one ([06](06-structs-and-methods.md#fields),
[09](09-arrays-and-maps.md#indexing-and-slicing)). What is not a variable cannot be assigned: a constant
(E0204), a by-value parameter (E0507), a `&` parameter (E0512), a loop variable (E0408), and anything else, such as a
call (E0413).

- **Several at once.** `first, second = second, first` assigns each target its value. Every value is evaluated, left
  to right, before any target is assigned, so this swaps. `low, high = bounds()` assigns the results of one call. The
  number of targets must equal the number of values (E0420), and the same holds for `:=`.
- **Compound assignment.** `target op= value` is `target = target op value` with the target evaluated once, and with
  the operator's rules: `+=` traps on overflow as `+` does, `/=` traps on a zero divisor, `<<=` on a count out of range.
  Compound assignment takes one target and one value.

**Evaluation order.** Everything evaluates left to right in source order: the operands of an operator, the arguments
of a call, the values of a multiple assignment. In an assignment, the parts of the target that are expressions (an
index) are evaluated before the value. A compound assignment, `++` and `--` read the target where it is evaluated,
before the value, and write it after: `total += next()` adds the call's result to `total` as it was before the call.
*Pending user review (plans/007-boundary, AQ780):* **the element itself is found once the value has been made,** as an
argument's is ([11](11-values-and-references.md#exclusivity)). So an index out of bounds traps after the value is
evaluated, and a value whose call lengthens the array is written into the longer one. A compound assignment, `++` and
`--` read the element first, so there the bounds come before the value.

```pyco
main :: function() int {
    cells := [1, 2]
    zero := 0
    cells[2] = 1 / zero   # expect trap division_by_zero
    return cells[0]
}
```

```pyco
main :: function() int {
    cells := [1, 2]
    zero := 0
    cells[2] += 1 / zero   # expect trap index_out_of_bounds
    return cells[0]
}
```

```pyco
lengthen :: function(&mutable cells []int) int {
    cells.push(3)
    return 7
}

main :: function() []int {
    cells := [1, 2]
    cells[2] = lengthen(&mutable cells)
    return cells
}
# expect: [1, 2, 7]
```

```pyco
main :: function() (int, int, int) {
    first := 1
    second := 2
    first, second = second, first
    total := 10
    total += first * 3
    total -= 1
    total *= 2
    total %= 7
    bits := 0b0011
    bits <<= 2
    bits |= 1
    return first, total, bits
}
# expect: 2, 2, 13
```

```pyco
next :: function(&mutable count int) int {
    count += 1
    return count
}

main :: function() ([]int, int, ?int) {
    count := 0
    cells := [0, 0, 0]
    cells[next(&mutable count)] = next(&mutable count) * 10
    cells[next(&mutable count) - 3], count = count, 7
    ages := ["ana": 30]
    name := "ana"
    name, ages[name] = "bo", 31
    return cells, count, ages["ana"]
}
# expect: [3, 20, 0], 7, 31
```

```pyco
rename :: function(&mutable name string) string {
    name = "z"
    return "b"
}

main :: function() (string, string) {
    name := "a"
    name += rename(&mutable name)
    names := ["a"]
    names[0] += rename(&mutable names[0])
    return name, names[0]
}
# expect: "ab", "ab"
```

```pyco
value :: function() int {
    return 1
}

main :: function() int {
    value() = 2   # expect error E0413 at "value()"
    return 1
}
```

```pyco
main :: function() int {
    first, second := 1, 2, 3   # expect error E0420 at "1, 2, 3"
    return first + second
}
```

## Increment and decrement

```grammar
increment = postfix ( "++" | "--" ) .
```

`count++` and `count--` are statements that mean `count += 1` and `count -= 1`, with the same traps. They are postfix
only, and they are never expressions: `++count` is an error (E0414) with a fix to `count++`, and `next := count++` is an
error (E0415). Because neither form is an expression, there is no question of which value one gives.

```pyco
main :: function() int {
    lives := 3
    lives--
    lives--
    score := 0
    score++
    return lives * 10 + score
}
# expect: 11
```

```pyco
main :: function() int {
    count := 1
    ++count   # expect error E0414 at "++"
    return count
}
```

```pyco
main :: function() int {
    count := 1
    next := count++   # expect error E0415 at "count++"
    return next
}
```

## if

```grammar
if_statement = "if" condition block [ "else" ( if_statement | block ) ] .
condition    = [ ( identifier_list | "&" [ "mutable" ] binding ) ":=" ] expression .
```

The condition is a `bool` (E0401 otherwise; the fix for an integer writes `count != 0`). It needs no parentheses,
and the bodies always have braces. `else if` chains as many conditions as are needed; the first that holds runs its
block, and the rest are not evaluated. A header written `if name := value` binds an optional's value instead, and
`if shape, count := value` each value of a result's success ([08](08-optionals-and-results.md#getting-the-value-out)),
and `if &mutable count := scores[key]` one key's value where its map holds it
([09](09-arrays-and-maps.md#indexing-and-slicing)).

```pyco
classify :: function(value int) int {
    if value < 0 {
        return -1
    } else if value == 0 {
        return 0
    } else {
        return 1
    }
}

main :: function() (int, int, int) {
    return classify(-5), classify(0), classify(9)
}
# expect: -1, 0, 1
```

```pyco
main :: function() int {
    count := 3
    if count {   # expect error E0401 at "count"
        return 1
    }
    return 0
}
```

## The ternary

```grammar
ternary = "if" expression "then" expression "else" expression .
```

`if condition then first else second` is an expression. Its condition is a `bool` (E0401). Only the chosen arm is
evaluated.

- `else` is required (E0417): an expression always has a value.
- Both arms have one type, which is the ternary's type (E0418 otherwise). Untyped constants adapt as they do beside an
  operator ([03](03-scalars-and-operators.md#untyped-constants)), and where both arms are untyped the ternary waits for
  its type as a constant does ([03](03-scalars-and-operators.md#constants-that-wait-for-a-type)).
- Neither arm may be a call that returns nothing (E0419).
- `else if` chains: `if a then 1 else if b then 2 else 3`.
- The ternary binds loosest of all expressions, and each arm extends as far right as it can. A line ending after
  `then` or `else` continues the expression.

```pyco
sign :: function(value int) int {
    return if value > 0 then 1 else if value < 0 then -1 else 0
}

main :: function() (int, int, float) {
    zero := 0
    larger := if 3 > 2 then 3.5 else 2
    return sign(-8), (if zero == 0 then 0 else 100 / zero), larger
}
# expect: -1, 0, 3.5
```

```pyco
main :: function() int {
    ready := true
    value := if ready then 1   # expect error E0417 at "if ready then 1"
    return value
}
```

```pyco
main :: function() float {
    ready := true
    count := 1
    ratio := 0.5
    return if ready then count else ratio   # expect error E0418 at "ratio"
}
```

```pyco
reset :: function() {
}

main :: function() int {
    ready := true
    value := if ready then reset() else 1   # expect error E0419 at "reset()"
    return value
}
```

## while

```grammar
while_statement = [ label ":" ] "while" [ expression ] block .
```

`while condition { }` evaluates the condition, a `bool` (E0401), before each iteration, and runs the body while it
holds. `while { }` with no condition loops until a `break` leaves it, and `while true { }` is the same loop. The two
forms without an end are known to the compiler: code after one that no `break` leaves is unreachable, and a function
may end in one without a `return` after it ([05](05-functions.md#returns)).

```pyco
main :: function() int {
    total := 0
    step := 1
    while step <= 4 {
        total += step
        step++
    }
    while {
        total *= 2
        if total > 50 { break }
    }
    return total
}
# expect: 80
```

## for

```grammar
for_statement = [ label ":" ] "for" [ binding "," ] [ "&" [ "mutable" ] ] binding "in" iterable block .
iterable      = expression [ ( "..<" | "..=" ) expression [ "by" expression ] ] .
```

`for name in first ..< last { }` runs its body once for each integer from `first` up to, but not including, `last`.
`for name in first ..= last { }` includes `last`.

- **Bounds.** Both bounds have one integer type; untyped constants adapt, and two untyped bounds are `int`. Bounds of
  different types are an error (E0301), and bounds that are not integers are an error (E0409). Both are evaluated
  once, `first` then `last`, before the first iteration.
- **Values.** The loop visits each value once, ascending by 1 (a step of another size, or a descending one, is written
  with `by`, [09](09-arrays-and-maps.md#iteration)). `first ..< last` is empty when `first >= last`, and
  `first ..= last` is empty when `first > last`. A range that ends at the largest value of its type visits that value
  and ends: the loop never computes a value past the end, so it never overflows.
- **The loop variable** is a new binding for each iteration, holding that iteration's value, with the bounds' type. It
  is visible in the body only, and it is read-only: assigning it is an error (E0408). It obeys the shadowing ban like
  any declaration. When the body does not need it, it is written `_`.
- `..` alone is not a range operator (E0410): other languages give it opposite meanings, so Pyco Script spells out which
  end is included. The fix offers both forms.
- C's `for init; condition; step` loop is not in Pyco Script (E0411). Its fix rewrites a counting loop,
  `for name := low; name < high; name++`, to the range `for name in low ..< high`, with `..=` for `<=`, and `+= 1`
  counting as `++` does. The fix is `machine` only when `high` holds no call, `await` or `async`, and the body writes
  neither `name` nor any name in `high`: no assignment, compound assignment, `++`, `--` or `&mutable` argument names
  them, and no method is called on them, since a `mutable` method writes the value it is called on and the call does
  not mark it ([06](06-structs-and-methods.md#methods)). A body that writes its counter would become E0408, and a
  bound that changes would be read once instead of on every pass, so otherwise the fix is `manual`. The `;`s inside
  the loop are part of that one error and are not reported on their own. The compiler then reads the loop as its
  `init` declared in a scope around a `while condition` whose body ends with `step`, so the rest of the function is
  checked as written.
- `for { }` without a range is not a loop (E0412), and its fix is `while { }`. The compiler then reads it as
  `while { }`.
- There is no C-style `for` and no `for { }`: ranges and `while` say the same things with fewer ways to get them wrong.
  Iterating over arrays, maps, spans and strings, and the two-variable form `for index, item in items`, are in
  [09](09-arrays-and-maps.md#iteration).

```pyco
main :: function() (int, int, int) {
    total := 0
    for index in 0 ..< 5 {
        total += index
    }
    product := 1
    for factor in 1 ..= 5 {
        product *= factor
    }
    empty := 0
    for _ in 3 ..< 3 {
        empty++
    }
    return total, product, empty
}
# expect: 10, 120, 0
```

```pyco
main :: function() int {
    count := 0
    for value in int8(120) ..= int8(127) {
        count += int(value) - 119
    }
    return count
}
# expect: 36
```

```pyco
main :: function() int {
    total := 0
    for index in 0 ..< 10 {
        index += 2   # expect error E0408 at "index"
        total += index
    }
    return total
}
```

```pyco
main :: function() int {
    count := 0
    for step in 0.0 ..< 1.0 {   # expect error E0409 at "0.0 ..< 1.0"
        count++
    }
    return count
}
```

```pyco
main :: function() int {
    count := 0
    for index in 0..10 {   # expect error E0410 at ".."
        count += index
    }
    return count
}
```

```pyco
main :: function() int {
    count := 0
    for index := 0; index < 3; index++ {   # expect error E0411 at "index := 0; index < 3; index++"
        count += index
    }
    return count
}
```

```pyco
main :: function() int {
    count := 0
    for {   # expect error E0412 at "for"
        count++
        if count == 3 { break }
    }
    return count
}
```

## break and continue

`break` ends the innermost loop that encloses it. `continue` ends the current iteration of that loop and goes on with
the next: a `while` evaluates its condition again, and a `for` moves to its next value. Either one outside a loop is
an error (E0405).

```pyco
main :: function() int {
    odd_total := 0
    for value in 1 ..= 9 {
        if value % 2 == 0 { continue }
        odd_total += value
    }
    return odd_total
}
# expect: 25
```

```pyco
main :: function() int {
    break   # expect error E0405 at "break"
    return 1
}
```

### Labels

A loop can be named with a label, written before its keyword on the same line: `search: for row in ...`. `break search`
and `continue search` then act on that loop from anywhere inside it, through any number of inner loops.

- A `break` or `continue` that names a label no enclosing loop has is an error (E0406).
- A loop inside another may not take a label the outer one has (E0407).
- Labels have a namespace of their own, so a label never conflicts with a variable, and are written in snake_case
  (E0207).
- A label that no `break` or `continue` names is a warning (W0402).

```pyco
main :: function() (int, int) {
    found_row := -1
    found_column := -1
    search: for row in 0 ..< 4 {
        for column in 0 ..< 4 {
            if row * column == 6 {
                found_row = row
                found_column = column
                break search
            }
        }
    }
    return found_row, found_column
}
# expect: 2, 3
```

```pyco
main :: function() int {
    total := 0
    while total < 3 {
        total++
        break outer   # expect error E0406 at "outer"
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    grid: for row in 0 ..< 2 {
        grid: for column in 0 ..< 2 {   # expect error E0407 at "grid"
            total += row + column
        }
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    outer: for value in 0 ..< 3 {   # expect warning W0402 at "outer"
        total += value
    }
    return total
}
# expect: 3
```

## defer

```grammar
defer_statement = "defer" block .
```

`defer { ... }` schedules its block to run when control leaves the block that holds the `defer` statement, however it
leaves: by reaching its end, by `break`, by `continue`, or by `return` and the forms that return, `fail` and `try`
([08](08-optionals-and-results.md)).

- The deferred blocks of one block run in reverse order of their `defer` statements: the last one reached runs first. A
  `defer` statement that was never reached has nothing to run.
- A deferred block reads and writes variables as they are when it runs, not as they were when the `defer` statement
  ran.
- On `return`, the returned values are evaluated first, then the deferred blocks run, then the function returns those
  values.
- A deferred block may not leave itself: `return`, `fail` and `try` ([08](08-optionals-and-results.md)), and a
  `break` or `continue` for a loop outside the deferred block, are errors in it (E0416). A loop entirely inside the
  deferred block may use them.
- A deferred block may hold `defer` statements of its own. They run as it ends, and then control goes on where it was
  going.
- **Deferred blocks do not run when the program traps**: a trap stops the entry at once
  ([README](README.md#normative-terms)). Cancelling a coroutine runs them
  ([23](23-coroutines.md#cancellation)), so a deferred block can't wait or start a task: `await` and `async` in one are
  errors (E2308).

```pyco
main :: function() int {
    log := 0
    {
        defer { log = log * 10 + 1 }
        defer { log = log * 10 + 2 }
        log = 9
    }
    return log
}
# expect: 921
```

```pyco
count_down :: function(&mutable exits int) int {
    remaining := 3
    while remaining > 0 {
        defer { exits++ }
        remaining--
        if remaining == 1 { continue }
    }
    defer { exits += 100 }
    return remaining
}

main :: function() (int, int) {
    exits := 0
    result := count_down(&mutable exits)
    return result, exits
}
# expect: 0, 103
```

```pyco
closed :: function(last int) int {
    log := 0
    for round in 0 ..< 3 {
        defer {
            log = log * 10 + 1
            defer { log = log * 10 + 2 }
        }
        if round == last { break }
        log = log * 10 + 3
    }
    return log
}

main :: function() (int, int) {
    return closed(1), closed(3)
}
# expect: 31212, 312312312
```

```pyco
main :: function() int {
    defer {
        return 1   # expect error E0416 at "return"
    }
    return 0
}
```

## assert

`assert(condition)` and `assert(condition, message)` check that `condition`, a `bool`, holds. When it does not, the
program **traps with `assertion_failed`**, carrying the message if there is one. `message` is a `string`, evaluated
only when the assertion fails, so an interpolated message costs nothing while the condition holds. `assert` returns
nothing.

An assertion is checked in every build, at every optimization level: since a program's behavior never depends on
how it was built, an assertion is never compiled out.

```pyco
main :: function() int {
    health := 10
    assert(health > 0, "health must stay positive, is {health}")
    health -= 15
    assert(health > 0, "health must stay positive, is {health}")   # expect trap assertion_failed: "health must stay positive, is -5"
    return health
}
```

## Unreachable code

A statement that can never run is a warning (W0401), reported once per block at the first such statement. A statement
can't run when it follows, in the same block, a `return`, `fail`, `break` or `continue`; an `if` with an `else` whose
every branch ends in one of those; or a `while { }` or `while true { }` that no `break` leaves.

```pyco
main :: function() int {
    total := 0
    for value in 0 ..< 3 {
        total += value
        continue
        total += 100   # expect warning W0401 at "total += 100"
    }
    return total
}
# expect: 3
```
