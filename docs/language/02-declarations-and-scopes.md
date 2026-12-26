# 02 Declarations and scopes

Pyco Script has three ways to bind a name, and each has its own syntax so that a reader, an author and the compiler
always agree on which one was meant:

| Syntax | What it does |
|---|---|
| `name :: definition` | **Defines** something fixed at compile time: a function, a constant, a type |
| `name := expression` | **Declares** a new local variable and gives it its first value |
| `name = expression` | **Assigns** a new value to a local that already exists |

`:=` and `=` are different statements from the parser on. Because a name may never be declared twice while it is
visible ([the shadowing ban](#the-shadowing-ban)), a one-character slip between them is always caught: `:=` where `=`
was meant reports that the name is already declared, and `=` where `:=` was meant reports that it is undefined.

## The module level

A module ([17](17-modules.md)) is a sequence of definitions, in one file or several. At the module level only
`::` definitions may appear. A `:=` declaration or any other statement there is an error (E0213): Pyco Script has no
module-level variables, because a module holds no mutable state. A name such a declaration introduces still counts as
declared, so its uses are not reported again. State a script keeps between calls lives in memory
the host provides ([20](20-the-host.md#state)).

**Module-level definitions are order-independent.** A function or constant may be used before the line that defines
it, anywhere in the module.

```pyco
main :: function() int {
    return twice(LIMIT)
}

twice :: function(value int) int {
    return value * 2
}

LIMIT :: 21
# expect: 42
```

```pyco
counter := 0   # expect error E0213 at "counter"

main :: function() int {
    return counter
}
```

## Local declarations

```grammar
declaration     = identifier_list ":=" expression_list .
identifier_list = binding { "," binding } .
binding         = name | "_" .
name            = identifier .
```

`name := expression` declares a new local variable in the innermost block and initializes it. Its type is the type of
the expression; an untyped constant gives it the constant's default type (`int`, `float`), and a conversion gives it
any other: `small := uint8(3)`. A local can then be assigned new values of that same type.

- **Every local is initialized.** `:=` is the only way to declare a local. A declaration with a written type,
  `x: int = 5` or `x: int`, is an error (E0205). Its fix keeps what was meant, and is machine where that is certain:
  - `x: T` becomes `x := T{}`, the type's default value ([06](06-structs-and-methods.md#default-values)), for every
    type;
  - `x: T = value` becomes `x := T(value)` when `T` is a scalar type and the value an untyped constant, and
    `x := value` when the value already is a `T`;
  - any other `x: T = value` gets a manual fix to `x := T(value)`, since the conversion may not exist, or may trap
    where the author wrote a mismatch;
  - a `T` written with `or`, `x: int or fault`, stands in no expression ([grammar.md](grammar.md#ambiguities)), so there
    is no fix where one would write it, and a note says to name it by an alias.
- **Several at once.** `a, b := 1, 2` declares two locals, and `low, high := bounds()` declares one for each result of
  a call ([05](05-functions.md#multiple-results)). Every name on the left is new; a name that is already visible is an
  error (E0201), even when the others are new. `_` on the left discards that value
  ([04](04-statements.md#discarding-a-result)).
- **A guard.** `player := find(name) else { return 0 }` declares the value of an optional, or each value of a result's
  success, and runs the block, which must leave, when there is none
  ([08](08-optionals-and-results.md#getting-the-value-out)).

```pyco
main :: function() int {
    small := uint8(200)
    large := 2_000_000_000
    first, second := 3, 4
    return int(small) + large / 1_000_000 + first * second
}
# expect: 2212
```

```pyco
main :: function() int {
    count: int = 5   # expect error E0205 at "count: int"
    return count
}
```

## Assignment

`name = expression` gives an existing local a new value of its type. The name must be declared and visible; an
undefined name is an error (E0202), and when the statement is an assignment the diagnostic notes that `:=` declares a
new local. Assigning to a constant is an error (E0204), as is assigning a value of another type (E0316). Assignment,
compound assignment and `++`/`--` are statements, specified in [04](04-statements.md#assignment); parameters, which
are read-only unless they are `&mutable`, in [05](05-functions.md#parameters).

```pyco
main :: function() int {
    total = 5   # expect error E0202 at "total"
    return 0
}
```

```pyco
PI :: 3.14159

main :: function() float {
    PI = 3.0   # expect error E0204 at "PI"
    return PI
}
```

## Blocks and scopes

A scope is a region of the source in which a name is visible. Scopes nest:

1. **The universe scope** holds the built-in names ([below](#the-universe-scope)) and encloses every module.
2. **The module scope** holds the module's definitions. They are visible everywhere in the module, in all its files.
3. **A file's scope** holds the names that file's imports bind ([17](17-modules.md#imports)), visible everywhere in
   that file.
4. **A function's scope** holds its parameters, visible everywhere in its body.
5. **Each block** `{ }` (a function body, the body of an `if`, `else`, `while`, `for` or `defer`, or a bare block)
   opens a scope. A `for` loop's variable is in the scope of its body.

A local, or a constant defined in a function, is visible from the end of its declaration to the end of the block
that holds it. Using it before its declaration, in its own initializer included, is an error (E0203) whose label
points at the declaration further down.

A bare block, `{ }` on its own, is a statement that opens a scope and runs its statements once.

```pyco
main :: function() int {
    total := 1
    {
        doubled := total * 2
        total = doubled + 1
    }
    return total
}
# expect: 3
```

```pyco
main :: function() int {
    doubled := base * 2   # expect error E0203 at "base"
    base := 21
    return doubled + base
}
```

## The shadowing ban

**Declaring a name that is already visible is an error (E0201)**, and the diagnostic names both places. That holds
whatever the visible name is: a local of an enclosing block, a parameter, a module-level definition, a name brought in
by an import ([17](17-modules.md#imports)), or a built-in of the universe scope. At the module level it means that two
definitions never share a name, so there is no overloading.

The rule is about visibility, not spelling. Two sibling blocks may each declare the same name, and so may an inner block
that ends before the enclosing block declares it, because neither name is visible where the other is declared. A name
reached through a module (`math.sqrt`, [17](17-modules.md#imports)) occupies nothing, and fields and methods are never
in scope on their own ([06](06-structs-and-methods.md) reaches them through a value or `this.`).

The old engine's scripting language let an inner block shadow an outer name, and its compiler then overwrote the outer
variable at every optimization level. Banning the declaration removes the question.

```pyco
main :: function() int {
    count := 1
    if count > 0 {
        count := 2   # expect error E0201 at "count"
    }
    return count
}
```

```pyco
speed :: function() int {
    return 3
}

main :: function() int {
    max := speed()   # expect error E0201 at "max"
    return max
}
```

```pyco
main :: function() int {
    total := 0
    if total == 0 {
        step := 5
        total += step
    }
    if total > 0 {
        step := 1 # a sibling block: the first step is not visible here
        total -= step
    }
    step := 10 # neither inner step is visible here, and this one was not visible to them
    return total + step
}
# expect: 14
```

## The universe scope

These names are built in and visible in every module. The shadowing ban applies to them like any other visible name,
so a script can never redefine one, and a reader always knows what `max(...)` means.

| Kind | Names |
|---|---|
| Types, which double as conversions ([03](03-scalars-and-operators.md#conversions)) | `bool` `int` `int8` `int16` `int32` `int64` `uint8` `uint16` `uint32` `uint64` `float` `float32` `float64` `string` |
| Vector and matrix types ([15](15-vectors-and-matrices.md)) | `vec2` `vec3` `vec4` `ivec2` `ivec3` `ivec4` `quat` `mat3` `mat4` |
| Generic types ([08](08-optionals-and-results.md), [11](11-values-and-references.md#spans)) | `optional` (the type `?T` names) `span` |
| Constraints ([14](14-generics.md#constraints)) | `comparable` `ordered` `numeric` `integer` `hashable` |
| Scalar functions ([03](03-scalars-and-operators.md#built-in-functions)) | `min` `max` `clamp` `abs` `wrapping_add` `wrapping_sub` `wrapping_mul` `wrapping_neg` `checked_add` `checked_sub` `checked_mul` `checked_neg` `saturating_add` `saturating_sub` `saturating_mul` `saturating_neg` `rotate_left` `rotate_right` |
| Deliberate conversions ([03](03-scalars-and-operators.md#deliberate-conversions)) | `checked_convert` `saturating_convert` `wrapping_convert` `bit_cast` |
| Checks ([04](04-statements.md#assert), [08](08-optionals-and-results.md#getting-the-value-out)) | `assert` `must` |

The universe stays this small on purpose: its functions are a fixed few, every one named as in shader languages, and
everything else it holds is a type, whose names no script would give a local.
Functions that will keep growing in number, such as `sqrt`, `sin`, `floor` and the vector functions, live in the
`math` module ([21](21-math.md)), which a script imports and may use unqualified through a selective import. Adding a
function to `math` therefore never breaks a script that already uses that name for something else.

## Constants

```grammar
constant_definition = constant_name "::" expression .
```

`NAME :: expression` defines a constant: a name for a value fixed at compile time. A constant may be defined at the
module level or in a function body, where it is visible like a local from its definition to the end of its block.

- **Constant expressions.** The expression is a constant expression: literals; other constants; the operators of
  [03](03-scalars-and-operators.md) applied to constants; a ternary whose condition and arms are constant;
  conversions of constants; the scalar functions and deliberate conversions of the universe scope (`min`, `max`,
  `clamp`, `abs`, `wrapping_*`, `checked_*`, `saturating_*`, `rotate_*`, `bit_cast`) applied to constants; composite
  literals and interpolated strings of constants; and calls of script functions, which run at compile time.
  [18](18-compile-time-evaluation.md#constant-expressions) gives the whole list. Anything else in it, such as a local
  or a parameter, is an error (E0209).
  - *Pending user review (plans/006-abstraction 04 R23):* **a `match` is a constant expression too,** when its value and
    its arms are, and so is `is`; and so is an enum case whose payloads are constant, `reach.pair(4, 9)`. Only the arm
    the value takes is evaluated. A binding in an arm names a part of the value: a typed constant of the arm, visible in
    it alone, and no local, so a `match` of a constant `FOUND` whose arms are `.ok(value) => value` and
    `.failed(_) => 0` is constant; a local or a parameter in an arm is still E0209.
- **Typed and untyped.** A constant whose expression is a conversion, `LIMIT :: int64(5)`, or any expression with a
  type, is typed: it has that type everywhere. A constant whose expression is untyped, `LIMIT :: 5`, is an untyped
  constant: like a literal, it takes its type at each use, and its default type where nothing gives one
  ([03](03-scalars-and-operators.md#untyped-constants)). `true` and `false` are typed `bool`. Writing the type as
  `LIMIT :: int64 = 5` is an error (E0211), whose fix follows E0205's rules: `LIMIT :: int64(5)` when the type is
  scalar and the value an untyped constant, `NAME :: value` when the value already has the type, both machine, and a
  manual `NAME :: T(value)` otherwise.
- **Evaluation.** Integer constant arithmetic is exact: the magnitude of every intermediate value must be below
  `2^128` (beyond that is E9902), and only the final value has to fit the type it takes. Float constant arithmetic is
  done in the type the constant takes at its use (or its own type, if typed), with IEEE operations in source order,
  exactly as the same expression would run, so folding a constant never changes a result. A constant expression that
  divides by zero, shifts out of range, overflows a typed operand or makes an infinity or NaN from finite operands is
  an error; the codes are in [03](03-scalars-and-operators.md#constant-expressions).
- **Order.** Module-level constants may refer to constants defined later. A constant that depends on itself, directly
  or through others, is an error (E0210), reported once at the first definition of the cycle, taking the module's
  files in path order ([17](17-modules.md#modules-and-files)) and each file in source order, with a label on each
  other definition in it. A struct's field defaults take part as constants do
  ([06](06-structs-and-methods.md#struct-definitions)).
- **Fixed.** Assigning to a constant is an error (E0204).

Functions and types are defined only at the module level; one defined in a function body is an error (E0212).

```pyco
SPEED :: 4 # untyped: an int here, a float where a float is needed
LIMIT :: int64(5) # typed: an int64 everywhere
HALF :: 0.5

main :: function() (int, int64, float) {
    TILE :: 16
    return SPEED * TILE, LIMIT * 3, SPEED * HALF
}
# expect: 64, 15, 2.0
```

An untyped float constant is computed in each type it is used at, so it keeps the precision of each:

```pyco
THIRD :: 1.0 / 3.0

main :: function() (float, float64) {
    return THIRD, float64(THIRD)
}
# expect: 0.33333334, 0.3333333333333333
```

```pyco
BIG :: 1 << 100 # exact: no type holds this, and none has to
MINIMUM :: -2147483648

main :: function() (int64, int) {
    return int64(BIG >> 70), MINIMUM
}
# expect: 1073741824, -2147483648
```

```pyco
main :: function() int {
    base := 4
    LIMIT :: base * 2   # expect error E0209 at "base"
    return LIMIT
}
```

```pyco
FIRST :: SECOND + 1   # expect error E0210 at "FIRST"
SECOND :: FIRST + 1

main :: function() int {
    return FIRST
}
```

```pyco
LIMIT :: int64 = 5   # expect error E0211 at "int64 = 5"

main :: function() int64 {
    return LIMIT
}
```

```pyco
main :: function() int {
    helper :: function() int {   # expect error E0212 at "helper"
        return 1
    }
    return helper()
}
```

```pyco
X :: (1 << 127) * 2   # expect error E9902 at "(1 << 127) * 2"

main :: function() int {
    return 1
}
```

## Names

How a name is written depends on what it names. A name in the wrong case is an error with a fix that renames it at
every use in the module.

| What it names | Case | Pattern |
|---|---|---|
| Locals, parameters, functions, labels, types, fields, methods, enum cases and modules | snake_case | `[a-z_][a-z0-9_]*` |
| Constants (`::` definitions that are not functions or types) and type parameters | UPPER_SNAKE | `_?[A-Z][A-Z0-9_]*` |

- A constant written in another case is an error (E0206); any other name written in another case is an error (E0207).
- A name that contains `__` is an error (E0208): two underscores in a row are kept for names the compiler generates.
- Any name may start with `_`, a constant's included (`_SPARE`). That marks it as deliberately unused
  ([below](#unused-declarations)).
- The rename fix is `machine` when the new name is free in the module, `manual` when it would collide.

```pyco
max_health :: 100   # expect error E0206 at "max_health"

main :: function() int {
    return max_health
}
```

```pyco
main :: function() int {
    playerHealth := 100   # expect error E0207 at "playerHealth"
    return playerHealth
}
```

```pyco
main :: function() int {
    player__health := 100   # expect error E0208 at "player__health"
    return player__health
}
```

## Unused declarations

A declaration that nothing uses is usually a mistake, and is a warning. Warnings never change what a program does,
and a module that has any error reports no warnings.

- **W0201** a local that is never read and never assigned after its declaration. A local constant and a loop variable
  are locals here.
- **W0202** a local that is assigned after its declaration but never read. The warning is at the declaration. `=`,
  `op=`, `++` and `--` write a local and never read it, so a counter that is only ever incremented is W0202. A
  call of a declared method uses its receiver, mutable or not, as passing it `&mutable` does
  ([11](11-values-and-references.md)): no W0202. A container's own writer whose result is dropped (`push`, `clear`)
  only writes it. A `&mutable` loop's variable or a `&mutable` binding's, written whole or through a path, changes
  its collection ([09](09-arrays-and-maps.md#iteration)), so the write is a use: no W0202.
- **W0203** a module-level definition, not exported ([17](17-modules.md#export)), that nothing in the module uses. An
  entry point the host registers counts as used ([20](20-the-host.md#entry-points)); the example runner registers
  `main`. Uses from definitions that are unused themselves don't count, so a function that only calls itself is
  unused, and so are two that only call each other.
- An unused parameter is W0501 ([05](05-functions.md#parameters)), and an unused label W0402
  ([04](04-statements.md#labels)).

A name that starts with `_` is exempt from all of these: `_previous := value` says on purpose that it is not used.

```pyco
main :: function() int {
    unused := 5   # expect warning W0201 at "unused"
    _kept := 6
    return 1
}
# expect: 1
```

```pyco
main :: function() int {
    score := 0   # expect warning W0202 at "score"
    score = 10
    return 1
}
# expect: 1
```

```pyco
counter :: struct { at int }

counter.next :: mutable function() int {
    this.at += 1
    return this.at
}

main :: function() int {
    ids := counter {}
    first := ids.next()
    return first + ids.next()
}
# expect: 3
```

```pyco
LIMIT :: 10   # expect warning W0203 at "LIMIT"
_SPARE :: 3

helper :: function() int {   # expect warning W0203 at "helper"
    return 2
}

main :: function() int {
    return 1
}
# expect: 1
```
