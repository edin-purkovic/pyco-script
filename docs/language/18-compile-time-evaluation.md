# 18 Compile-time evaluation

A constant is computed when its module is compiled, and its value is part of the program. Constant expressions can call
script functions, which then run at compile time, in the same VM and with the same results they would give at run time.
A module holds no state ([02](02-declarations-and-scopes.md#the-module-level)), so a table computed once, such as a sine
table, a noise permutation or a curve baked from its control points, lives here or nowhere.

## Constant expressions

Five places require a constant expression: a constant's expression ([02](02-declarations-and-scopes.md#constants)), a
field's default ([06](06-structs-and-methods.md#struct-definitions)), an enum case's value
([07](07-enums-and-match.md)), an annotation's argument ([19](19-annotations.md#arguments)) and a fixed array's length
([09](09-arrays-and-maps.md#types-and-literals)). A constant expression is made of:

- literals, and other constants, `math.PI` and a host module's constants ([20](20-the-host.md#host-modules)) included;
- the operators of [03](03-scalars-and-operators.md) and [15](15-vectors-and-matrices.md#operators) on constant
  operands, string `+` among them, and a ternary whose condition and arms are constant;
- conversions, and the scalar functions and deliberate conversions of the universe scope;
- struct, vector, array and map literals whose parts are constant;
- a field, a component, an element or a slice of a constant;
- an interpolated string whose parts are all constant: formatting is Pyco Script's own, so it gives the same text at
  compile time as at run time ([10](10-strings.md#format-specifiers));
- **calls** ([below](#calls-at-compile-time)).
  - *Pending user review (plans/006-abstraction 04 R23):* **a `match` whose value and arms are constant,** and an `is`
    whose value is ([07](07-enums-and-match.md)), and an enum case whose payloads are constant. Only the arm the value
    takes is evaluated, as only a ternary's taken arm is: a trap or a limit in another arm is not the constant's, though
    every arm is checked as written. A binding in an arm names a part of the value, a typed constant of the arm, visible
    in it alone and no local; where the value is a call's, the binding is that call's part, known when the constant
    runs, and an inline function in the arm takes a copy of it, as it would of a variable. A fixed array's length in
    the arm, and a constant of an inline function's there, may not name it (E0209), whatever the value is: each is
    needed while the arm is checked, before the constant is evaluated.

Anything else in one, such as a local, a parameter or `this`, is an error (E0209), and so it is in an inline function
written in one, whose own parameters and locals are its own. A constant's type follows 02's rules: a call's result, like
a conversion's, is typed.

```pyco
apply :: function(change function(int) int) int { return change(1) }

main :: function() int {
    step := 3
    KNOWN :: apply(function(value int) int { return value + 2 })
    MOVED :: apply(function(value int) int { return value + step })   # expect error E0209 at "step"
    return KNOWN + MOVED
}
```

```pyco
reach :: enum { none_found, found(count int) }

find :: function(from int) reach { return reach.found(from + 1) }

FOUND :: match find(3) {
    .found(count) => [count]int{}.length()   # expect error E0209 at "count" (2)
    .none_found => 0
}

main :: function() int { return FOUND }
```

**Calls run at compile time only where a constant expression is required:** in the five places above. Anywhere else, an
expression with a call of a script function, a method, or a `math` or `strings` function in it is not constant, and
those calls run when the program does. The universe's scalar functions and conversions are constant wherever their
arguments are ([03](03-scalars-and-operators.md#built-in-functions)), as `min(1, 2)` is in a function body. The checks
that look at constant operands, such as a division by a constant zero ([03](03-scalars-and-operators.md#integers)) or a
constant index outside a fixed array ([09](09-arrays-and-maps.md#indexing-and-slicing)), follow the same line: they
look at expressions without such calls, and at constants, which a call may define. A step through an optional that
calls a method is such a call even when the optional is a constant `none` and the call never runs. A ternary and a
`match` are constant by all their arms, the ones not taken among them.

```pyco
EMPTY :: ?string{}

main :: function() int {
    return 10 / (EMPTY?.find("a") ?? 0)   # expect trap division_by_zero
}
```

```pyco
main :: function() int {
    parts := 3
    return 10 / (match 1 {   # expect trap division_by_zero
        2 => parts
        _ => 0
    })
}
```

```pyco
point :: struct { x int, y int }

NAME :: "pyco"
LIMIT :: 3
ORIGIN :: point { .x = 1, .y = 2 }
GREETING :: "hello " + NAME
LABEL :: "{NAME}: {LIMIT * 2}"
CORNERS :: [ORIGIN, point { .x = 4, .y = 2 }]

main :: function() (string, string, int, int) {
    return GREETING, LABEL, ORIGIN.y, CORNERS[1].x
}
# expect: "hello pyco", "pyco: 6", 2, 4
```

## Calls at compile time

- **A call in a constant expression runs at compile time.** It can call any script function, generic or not, any
  method of a script type, the built-in methods of built-in types, the universe functions, and the `math` and `strings`
  modules ([21](21-math.md), [22](22-strings.md)). The function runs exactly as it would at run time, with its own
  locals, loops and calls, and the result is the one it would have at run time: results never depend on where or how a
  program runs ([README](README.md#normative-terms)).
- **What can't run at compile time:** a host function, whose implementation need not exist where the program is
  compiled; `emit` ([20](20-the-host.md#events-and-emit)); and a coroutine, which a constant can't wait for
  ([23](23-coroutines.md#not-in-this-version)). When compile-time evaluation
  reaches one, it stops with an error at the constant (E1801), with a label on each call of the stack, as E1802 has.
  The rule is about the path the evaluation takes, not about the code it could take: a host call on a branch not taken
  is fine, a call through a function value or an interface value is followed to where it goes, and a function that
  logs only on an error path can still feed a constant. The functions on the way can always be called at run time.
- **A constant that needs itself through a function**, as in `LIMIT :: twice()` where `twice` reads `LIMIT`, is E0210,
  reported at the first constant of the cycle, taking the module's files in path order and each file in source order,
  with a label on each other definition in it. A field's default is a member of such a cycle as a constant is, and a
  cycle of defaults alone is one too ([06](06-structs-and-methods.md#struct-definitions)): its first member in program
  order, a constant or a field, is where it is reported.

```pyco
squares :: function(count int) []int {
    result := []int{}
    for index in 0 ..< count {
        result.push(index * index)
    }
    return result
}

SQUARES :: squares(8)

main :: function() (int, int, int) {
    TILE :: squares(5)[4]
    return SQUARES[7], SQUARES.length(), TILE
}
# expect: 49, 8, 16
```

A built-in type's method is a call as any other, by itself or in a function that a constant calls:

```pyco
NAMES :: ["ana", "bo"]
SIZES :: ["small": 1, "large": 8]
PARTS :: "a,b".split(",")
HAS_LARGE :: SIZES.contains("large")

last_length :: function() int {
    return NAMES.last()?.length() ?? 0
}

row :: struct { cells [last_length()]int }

main :: function() ([]string, bool, int) {
    return PARTS, HAS_LARGE, row{}.cells.length()
}
# expect: ["a", "b"], true, 2
```

```pyco
cells :: function(side int) int {
    return side * side
}

main :: function() int {
    grid := [cells(2)]int{}
    return grid.length()
}
# expect: 4
```

A fixed array's length is a constant
expression too, so `cells(2)` runs at compile time.

```pyco
import test

SIDE :: test.square(3)   # expect error E1801 at "test.square(3)"

main :: function() int {
    return SIDE
}
```

```pyco
import test

area :: function(side int) int {
    return test.square(side)
}

AREA :: area(3)   # expect error E1801 at "area(3)"

main :: function() int {
    return AREA
}
```

```pyco
import test

checked_square :: function(value int) int {
    if value < 0 {
        test.log("negative")
        return 0
    }
    return value * value
}

AREA :: checked_square(3)

main :: function() int {
    return AREA
}
# expect: 9
```

The host call is on a branch the evaluation never takes.

```pyco
twice :: function() int {
    return LIMIT * 2
}

LIMIT :: twice()   # expect error E0210 at "LIMIT"

main :: function() int {
    return LIMIT
}
```

## What a constant can hold

A constant's value is a scalar, a vector, a quaternion or a matrix; a string, an enum or an optional; or a struct, a
fixed array, an array or a map of these. An interface value can't be a constant (E1803): it would hold a value of a
type the constant does not name, and calls through it would have nothing to check against. Nor can a value that holds
one, a field's default included, the note naming where; an optional of one that is `none`, an empty array or map of
them and another case of an enum hold none, and may be in a constant, written or given by a call (*pending user review,
plans/006-abstraction 02 R10, AQ531*). Nor can a result (`T or E`) itself: a constant holds
what a computation gives, so its author unwraps it with `??` or `must` (E1803, *pending user review,
plans/006-abstraction 04 U4*). One that a struct, an array, a map or an optional holds is data, and may be in a constant
(*pending user review, AQ530*). Spans, references and function values can't even be returned
([11](11-values-and-references.md#value-semantics)).

**What a constant costs.** A constant of an array, map or string type is stored once in the program and never changes.
Using it is an O(1) copy of a shared value ([11](11-values-and-references.md#value-semantics)); a copy that is then
changed copies its storage, as any shared array does, and the constant stays as it was.

```pyco
shape :: interface { area :: function() int }

square :: struct { side int }

square.area :: function() int {
    return this.side * this.side
}

make :: function() shape {
    return square { .side = 2 }
}

SHAPE :: make()   # expect error E1803 at "make()"

main :: function() int {
    return 1
}
```

```pyco
shape :: interface { area :: function() int }

board :: struct { name string, shapes []shape, best ?shape }

named :: function(name string) board {
    return board { .name = name + "!" }
}

BOARD :: named("empty")

main :: function() (string, int, bool) {
    return BOARD.name, BOARD.shapes.length(), BOARD.best == none
}
# expect: "empty!", 0, true
```

```pyco
problem :: enum { bad(code int), worse }

attempt :: struct { outcome int or problem, n int }

digit :: function(n int) int or problem {
    if n > 9 {
        fail problem.bad(n)
    }
    return n
}

attempts :: function() []attempt {
    return [attempt { .outcome = digit(7), .n = 1 }, attempt { .outcome = digit(12), .n = 2 }]
}

ATTEMPTS :: attempts()

main :: function() ([]attempt, int, bool) {
    return ATTEMPTS, ATTEMPTS[1].outcome ?? 0, ATTEMPTS == attempts()
}
# expect: [attempt { .outcome = ok(7), .n = 1 }, attempt { .outcome = failed(problem.bad(12)), .n = 2 }], 0, true
```

```pyco
DIGITS :: [1, 2, 3]

main :: function() ([]int, []int) {
    changed := DIGITS
    changed.push(4)
    return DIGITS, changed
}
# expect: [1, 2, 3], [1, 2, 3, 4]
```

## Traps and limits

- **A trap is an error.** A compile-time call or slice that traps is an error (E1802) at the call or the slice. It
  names the trap, and a call's labels each call on the stack where it happened, so the author sees where in the
  function it went wrong.
  - *Pending user review (plans/006-abstraction 04 R8):* **the labels run from the trap outward,** the first at the
    operation that trapped and each other at the call toward it, one for each function on the stack. A function with
    no source of its own, such as a library's, has no label; its caller's names it. Past 16 labels, the 8 innermost
    and the 8 outermost are kept, and a note says how many calls between them are left out. A trap's message, such
    as an `assert`'s, is a note.

```pyco
NAME :: "héllo"
SHORT :: NAME[0 ..< 3]
ALL :: NAME[0 ..= 5]
NONE :: NAME[6 ..< 6]

main :: function() (string, string, string) {
    return SHORT, ALL, NONE
}
# expect: "hé", "héllo", ""
```

```pyco
NAME :: "héllo"
CUT :: NAME[0 ..< 2]   # expect error E1802 at "NAME[0 ..< 2]"

main :: function() string {
    return CUT
}
```

```pyco
NAME :: "héllo"
PAST :: NAME[0 ..< 7]   # expect error E1802 at "NAME[0 ..< 7]"

main :: function() string {
    return PAST
}
```
- **Compile-time evaluation has limits of its own, fixed by the language version.** They are the same for every host
  and every machine, and no host can change them, since whether a program compiles must not depend on where it is
  compiled. Depth and steps are counted as the source writes the program, as at run time
  ([20](20-the-host.md#steps-and-depth)). Memory is counted in the language's own terms, not an allocator's bytes: what
  is alive at once, by the layout of its type ([06](06-structs-and-methods.md)) and a fixed number for each value.
  Going past one is an error (E9903) whose message names the limit, so a constant whose computation never ends is an
  error, not a compiler that hangs.
  - **Memory: 67,108,864 (2^26) bytes,** in two parts (*pending user review, plans/006-abstraction 04 R6, AQ476, AQ483,
    AQ664*):
    - **What the compile's constants keep,** summed over a compile, since a constant lives until the compile ends: 64
      bytes for each value inside a constant's value (an element, a field, a component of a vector or a quaternion, a
      column of a matrix and each component of it, a map's key and its entry's value, an optional's presence, a case's
      tag), and for each string twice its bytes and 32 more. So a `vec4` in a list counts five values and a `mat4` 21. A
      string or an array a constant expression makes without a call (a join, an interpolation, a slice) counts the same.
      A literal's own values are the source's and count nothing.
    - **What a constant's calls hold while they run,** given back as they let go of it:
      - an array counts its room times its element's size, and 32 bytes. `reserve` takes the room asked, or twice the
        array's room when that is more, and a push's growth up to twice its elements. A slice that shares its array's
        elements counts the 32 alone;
      - a map counts, for each entry of its room, its key's size, its value's size and 24 bytes, and 32 for the map;
      - a string counts its room and 16 bytes, an interface value the size of the value it holds and 16;
      - the calls in progress count their frames' memory past the first 64 KiB, in steps of 64 KiB, and their stacks'
        growth past their first state;
      - an operation counts what it needs while it runs: a sort's copy of its elements, and an interpolation's text
        while it is written.
  - **Steps: 4,294,967,296 (2^32),** each pair of elements a constant comparison compares, as a run counts them, a fixed
    array's too (a repeated form's pair once), stopping at the first difference.
    - *Pending user review (plans/006-abstraction 04 R24, R27, R28, R30):* **with calls, a step is an operation
      executed, and the steps count work as well.** Each operation of the compiled computation is a step, and one
      whose own work costs more than a few operations even at its smallest (a math function, a matrix's inverse, a
      call, a map's lookup) pays a fixed number more. Each operation whose work grows with its data or its type is
      charged the units it does besides, in the language's terms: the bytes and
      elements it copies, moves, makes, hashes, compares or searches, the fields, elements and keys a comparison
      visits, the parts of a struct key, the room `reserve` takes, the slots a map's lookup passes, the removed
      entries a walk passes, and the words of a call's frame that hold counted values. Each block of memory a
      computation takes, for a string, an array, a map or an operation's own scratch, new or grown, is a unit too,
      and so is each field visited to share or let go of what a struct, an enum or an optional holds, and each
      string, array, map or interface value shared or let go of by itself.
      Each unit has a fixed rate, measured against an operation, and an operation pays floor(units × rate / 1024)
      steps for its whole work. The computation is compiled the same way whatever a host asks of its own program,
      so the count is the same for every host, option, machine and optimization level.
    - *Pending user review (plans/007-boundary 06 G5):* **the operations of a straight stretch are counted together
      when it is entered,** each one's step and the fixed steps its work costs. A stretch goes from where a
      computation comes to it, a call's start, the way a condition chose, the next turn of a loop, what follows a
      call, to where it next leaves the straight line.
    - **The count is held to the limit** at each turn of a loop, at each call, at each operation whose work grows with
      its data, before that work, and at the end. So a constant compiles exactly when its whole count is within the
      limit, and one whose count is past it is E9903.
    - **An operation that traps by its own rule is charged nothing for its work:** an index outside its array, a
      length, a string or a room past the language's bounds. Its own trap is the error (E1802), never E9903, though
      the stretch it stands in may have counted past the limit by then.
    - **The blocks an operation makes and the fields it visits to share or let go of values are charged where the count
      is next held to the limit:** one sum over both and over every operation since the last such place, rounded down
      once, its remainder dropped (what a computation lets go of as it returns its result is not charged). An
      operation that makes blocks and then traps by its own rule, out of memory among them, ends by its own trap, its
      blocks uncharged.
  - **Depth** is set with compile-time calls.
  - **Nesting: 256 levels,** what a literal can write ([grammar](grammar.md#nesting)): a constant's value nests no
    deeper, so a call that makes one deeper (a chain of structs, each holding the next in an array) passes it.
  - E9903 is reported at the expression that passes a limit, once a compile; nothing is made after it.
    *Pending user review (plans/007-boundary, AQ698):* an error that only shows with the value of a constant left
    unmade is reported once the limit's error is mended, so which errors stand beside E9903 can follow the order of
    the declarations.
  - *Pending user review (plans/006-abstraction 04 R21, R22):* **a generic's constants and folds count once,** at
    the generic, however many instances the program makes ([14](14-generics.md#constraints)); what only an
    instance folds counts for that instance, and a limit it passes is reported at the call that asked for it.

```pyco
first_of :: function(values []int) int {
    return values[0]
}

FIRST :: first_of([]int{})   # expect error E1802 at "first_of([]int{})"

main :: function() int {
    return FIRST
}
```

```pyco
forever :: function(value int) int {
    return forever(value + 1)
}

ENDLESS :: forever(0)   # expect error E9903 at "forever(0)"

main :: function() int {
    return ENDLESS
}
```
