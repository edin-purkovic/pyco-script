# 14 Generics

A generic function or type is written once over type parameters and compiled once for each list of types it is used
with (monomorphization): a call of a generic function costs exactly what a call of the same function written for those
types costs, and every call is resolved at compile time.

## Type parameters

```grammar
type_parameters = "[" type_parameter { "," type_parameter } [ "," ] "]" .
type_parameter  = constant_name [ ":" constraint { "+" constraint } ] .
constraint      = qualified_name .
type_arguments  = "[" type { "," type } [ "," ] "]" .
```

- **Generic functions** put their type parameters after `function`: `identity :: function[T](value T) T`,
  `pair :: function[K, V](key K, value V)`.
- **Generic structs and enums** put them after the name: `stack[T] :: struct { items []T }`,
  `outcome[T] :: enum { done(value T), failed(reason string) }`. The type is then `stack[int]`, a value `stack[int]{}`,
  and a case `outcome[int].done(3)`.
- **Methods of a generic type** restate its parameters on the receiver: `stack[T].push :: mutable function(item T)`.
  Writing `stack.push` instead is an error (E1407).
- **Type parameters are written in upper case**, like constants ([02](02-declarations-and-scopes.md#names)): they are
  compile-time names. They obey the shadowing ban.
- A generic type written without its arguments where a type is needed (`numbers := stack{}`) is an error (E1406), and
  so is a wrong number of type arguments (E1405).
- *Pending user review (plans/006-abstraction 03 R8).* **An instance holds its arguments where its fields hold its
  parameters,** so a struct holding `box[node]`, where `box` holds its `T` by value, contains `node`
  ([06](06-structs-and-methods.md#struct-definitions)'s E0603), while one holding `list[node]` over a `[]T` does not.
  A generic type that holds an instance of itself by value, at its own arguments or any others (`bad[T]` holding
  `bad[T]`, `grow[T]` holding `grow[[]T]`), has no instance of a finite size: E0603 at that field.
- *Pending user review (plans/006-abstraction 03 R8).* A function, a struct and an enum take type parameters; an
  alias, a function type, a distinct type, an interface, a constant and a method's own beside its type's do not in
  this version, and type parameters on one are an error at them (E1409).

## Constraints

**A generic body is checked once, against its constraints**, not again for each list of types it is used with. An
error therefore points at the generic's own code or at the call that used it, never into code the compiler generated.
What a body may do with a value of type `T` is what `T`'s constraints allow; anything else is an error (E1404) whose fix
adds the constraint it needs.

| Constraint | What `T` has |
|---|---|
| none | Assignment, copying, and passing it on; *pending user review (03 R15):* a `[]T`, a `?T` and its `== none`, a struct holding one, a map's value, a `for` over a `[]T` |
| `comparable` | `==` and `!=` |
| `ordered` | Comparable, and `<`, `<=`, `>`, `>=` |
| `numeric` | Ordered, and `+`, `-`, `*`, `/`, unary `-`, `min`, `max`, `clamp`, `abs`, its limits (`T.MAXIMUM` and the rest, [03](03-scalars-and-operators.md#limits)), and the `sum`, `min` and `max` of an array of it ([09](09-arrays-and-maps.md#whole-arrays)) |
| `integer` | Numeric, and `%`, the bitwise operators and shifts |
| `hashable` | Comparable, and usable as a map key ([09](09-arrays-and-maps.md#operations)) |
| `defaulted` | *Pending user review (03 R7).* `T{}`, a definition of a `T` without a value, a literal that leaves out a `T` field: every type but an interface and what holds one |
| `printable` | *Pending user review (03 R15; its name is the user's to confirm).* An interpolation of a `T` and of a value whose type mentions it: every type but an interface and what holds one |
| An interface | Its methods, called with no dynamic dispatch |

Several constraints combine with `+`: `[T: ordered + hashable]`. These five names are built in, in the universe scope
([02](02-declarations-and-scopes.md#the-universe-scope)); *pending user review (03 R7, R15):* seven, with `defaulted`
and `printable`. A type that is no interface, a constraint named twice on one parameter, and two interfaces of one
parameter with a member of one name and different signatures are an error at the name (E1408); a name of no type is
E0315, as in any type's place. `>` on two values of a `T` needs `[T: ordered]`.

*Pending user review (plans/006-abstraction 03 R2, R4, R3, R16, R19, R21):*

- **What a constraint gives a `T`, it gives a type that mentions it:** `==` on two `[]T` needs `T: comparable`, a
  `[2]T{}` needs `T: defaulted`, a map keyed by `T` needs `T: hashable`.
- **A constant given to a `T` takes every type the constraint admits:** under `numeric` or `integer`, an integer from
  0 to 127 (`int8`'s and `uint8`'s alike), never a float constant (E0304, E0305); a constant zero divisor is E0306 and
  a constant shift count of 8 or more E0307, since each would trap on some type the constraint admits. Under no numeric
  constraint a `T` takes no constant (E1404). `T(7)` is that giving, written out.
- **A conversion between a `T` and another type is an error (E1404),** since no constraint gives one. *Pending user
  review (plans/006-abstraction 05 AQ609):* a type that only mentions a `T` converts as its instances do, checked in the
  generic once: an enum's cases have the same values at every argument, so `level[T](2)` where no case is 2 is E0304
  there, whether or not an instance is made.
- **A value of a `T` is never constant in the generic.** In an instance, what code written for its types folds is
  folded, and a fold that would be an error there is left to run instead: `T.MAXIMUM + 1` at `int8` traps
  `integer_overflow`. Unary `-` at an unsigned type, an error in code written for it (E0303), is `0 - x` in an instance:
  0 for 0, and a trap otherwise.
- **An operation is a `T`'s only where every type its constraint admits takes it in code written by hand,** a
  distinct type over each admitted base ([16](16-type-definitions.md#distinct-types)) and a float under `numeric`
  among them. So a shift's count is a `T` or a constant from 0 to 7, and a count of another type, or a `T` as another
  type's count, is an error (E0301), as for a distinct type; a constant pattern, or a range of them, in a `match` or
  an `is` over a `T` needs `integer`, since a float takes none ([07](07-enums-and-match.md#match)), each a constant
  given to the `T` as above, and a `match` over a `T` needs its `_`; and a format specifier on a `T`, or on a value
  whose type mentions one, is an error (E1404), since a distinct value takes none
  ([10](10-strings.md#format-specifiers)).
- *Pending user review (plans/006-abstraction 04 U5, R21, R22):* **a constant in a generic's body is the generic's.**
  One that names a type parameter, in a type (a fixed array's length among them), a type argument or an operand's type,
  is no constant expression there (E0209, its note naming the parameter), whether it would fold or run: its value would
  differ by instance, so a variable holds it (`count := slots[T]()`). One that names none is computed once, at the
  generic, a call in it run once ([18](18-compile-time-evaluation.md#calls-at-compile-time)), and every instance reads
  that value. Whatever the generic's own code folds is the generic's in the same way: folded and counted against 18's
  limits once, with no instance or with many, so a program's verdict never turns on how many instances it makes. What
  only an instance folds, since it waits for a type argument, is that instance's, and a limit it passes is reported at
  the call that asked for the instance.
- *Pending user review (plans/006-abstraction 05):* **a field's default and a case's value written in a generic type are
  the generic's in the same way,** judged once at the generic. What is wrong with one, a cycle (E0210) or a run that
  ends (E1802, E9903) among them, is reported there once, however many instances take it, and though each of them is in
  error for something else.

## Type arguments

- **Inferred from the arguments.** A call's type arguments are found by matching each argument's type with its
  parameter's, exactly: there are no conversions. An untyped constant argument takes its kind's default type
  (`identity(42)` is `identity[int]`) unless another argument fixes the type; untyped constants of the two kinds give
  `float`, as beside an operator. What waits for a type is inferred as a constant is
  ([03](03-scalars-and-operators.md#constants-that-wait-for-a-type)), a literal of constants wherever a parameter
  stands in its type: `count([9, 8], score)`, of a `[]T` and a `T`, is `count[uint8]` where `score` is a `uint8`.
- **Written explicitly** after the name: `default_of[int]()`, needed when a type parameter appears in no parameter.
  `name[...]` after a generic function is a type-argument list and after an array an index; one syntax node serves both
  and the checker decides from what the name denotes: `default_of[[int: int]]()` is an empty map.
- **Errors:** a type parameter that can't be inferred (E1401, whose fix writes the arguments, *pending user review (03
  R18):* a `manual` one, each parameter's name a placeholder the author replaces); one inferred as two
  different types (E1402, naming both, at the argument that disagrees); a type argument that does not meet a
  constraint (E1403, naming the missing method or operator, at the first argument it was inferred from).
- *Pending user review (plans/006-abstraction 03 R17):* **with its type arguments written, a generic function is a
  function value,** its instance's, wherever [12](12-functions-as-parameters.md) allows one:
  `apply(values, largest[int])`. `pick := largest[int]` stores it, which is E1103 as it is for any function. Named bare,
  `largest` is E1401 with its fix, since nothing infers type arguments from an expected function type in this version.
- Generic methods of non-generic types, default type arguments and specialization are not in this version.

```pyco
largest :: function[T: ordered](first T, second T) T {
    return if first > second then first else second
}

default_of :: function[T: defaulted]() T {
    return T{}
}

stack[T] :: struct { items []T }

stack[T].push :: mutable function(item T) {
    this.items.push(item)
}

stack[T].top :: function() ?T {
    return this.items.last()
}

main :: function() (int, float, ?string, int, [int: int]) {
    names := stack[string]{}
    names.push("ana")
    names.push("bo")
    return largest(3, 7), largest(2.5, 1.5), names.top(), default_of[int](), default_of[[int: int]]()
}
# expect: 7, 2.5, "bo", 0, [int: int]{}
```

```pyco
outcome[T] :: enum { done(value T), failed(reason string) }

safe_divide :: function(value int, divisor int) outcome[int] {
    if divisor == 0 {
        return outcome[int].failed("divide by zero")
    }
    return outcome[int].done(value / divisor)
}

main :: function() (outcome[int], outcome[int]) {
    return safe_divide(7, 2), safe_divide(1, 0)
}
# expect: outcome[int].done(3), outcome[int].failed("divide by zero")
```

An enum's instance converts to and from integers as the enum would ([07](07-enums-and-match.md#enums-without-payloads)),
a constant's among them:

```pyco
level[T] :: enum { low = 1, high = 3 }

stage :: struct { at level[int] = level[int](3) }

main :: function() (int, bool) {
    return int(stage{}.at), checked_convert[level[int]](2) == none
}
# expect: 3, true
```

In a generic, `level[T]` converts the same way, whatever its `T`:

```pyco
level[T] :: enum { low = 1, high = 3 }

number_of :: function[T](_value T, number int) int {
    return int(checked_convert[level[T]](number) ?? level[T].low)
}

main :: function() (int, int) {
    return number_of("a", 3), number_of(1.5, 2)
}
# expect: 3, 1
```

```pyco
level[T] :: enum { low = 1, high = 3 }

middle :: function[T](_value T) level[T] {
    return level[T](2)   # expect error E0304 at "level[T](2)"
}

main :: function() int {
    return 0
}
```

```pyco
distinct_count :: function[T: hashable](&values []T) int {
    seen := [T: bool]{}
    for value in values {
        seen[value] = true
    }
    return seen.length()
}

smallest :: function[T: numeric](&values []T) T {
    result := T.MAXIMUM
    for value in values {
        result = min(result, value)
    }
    return result
}

main :: function() (int, int8) {
    numbers := [3, 1, 3, 2]
    small := [int8(5), int8(-2)]
    return distinct_count(numbers), smallest(small)
}
# expect: 3, -2
```

```pyco
default_of :: function[T: defaulted]() T {
    return T{}
}

main :: function() int {
    value := default_of()   # expect error E1401 at "default_of()"
    return 0
}
```

```pyco
largest :: function[T: ordered](first T, second T) T {
    return if first > second then first else second
}

main :: function() float {
    count := 3
    ratio := 0.5
    return largest(count, ratio)   # expect error E1402 at "ratio"
}
```

```pyco
point :: struct { x int }

largest :: function[T: ordered](first T, second T) T {
    return if first > second then first else second
}

main :: function() point {
    return largest(point{}, point{})   # expect error E1403 at "point{}"
}
```

```pyco
bigger :: function[T](first T, second T) bool {
    return first > second   # expect error E1404 at "first > second"
}

main :: function() bool {
    return bigger(1, 2)
}
```

```pyco
stack[T] :: struct { items []T }

main :: function() int {
    numbers := stack[int, int]{}   # expect error E1405 at "stack[int, int]"
    return 0
}
```

```pyco
stack[T] :: struct { items []T }

main :: function() int {
    numbers := stack{}   # expect error E1406 at "stack"
    return 0
}
```

```pyco
stack[T] :: struct { items []T }

stack.push :: mutable function(item T) {   # expect error E1407 at "stack.push"
    this.items.push(item)
}

main :: function() int {
    return 0
}
```

*Pending user review (plans/006-abstraction 03 R6, R8):*

```pyco
largest :: function[T: ordered + ordered](first T, second T) T {   # expect error E1408 at "ordered" (2)
    return if first > second then first else second
}

main :: function() int {
    return 0
}
```

```pyco
pair[T] :: [2]T   # expect error E1409 at "[T]"

main :: function() int {
    return 0
}
```

```pyco
box[T] :: struct { value T }

node :: struct { inner box[node] }   # expect error E0603 at "box[node]"

main :: function() int {
    return 0
}
```

```pyco
grow[T] :: struct { value T, inner grow[[]T] }   # expect error E0603 at "grow[[]T]"

main :: function() int {
    return 0
}
```
