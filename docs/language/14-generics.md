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

## Constraints

**A generic body is checked once, against its constraints**, not again for each list of types it is used with. An
error therefore points at the generic's own code or at the call that used it, never into code the compiler generated.
What a body may do with a value of type `T` is what `T`'s constraints allow; anything else is an error (E1404) whose fix
adds the constraint it needs.

| Constraint | What `T` has |
|---|---|
| none | Assignment, copying, `T{}`, and passing it on |
| `comparable` | `==` and `!=` |
| `ordered` | Comparable, and `<`, `<=`, `>`, `>=` |
| `numeric` | Ordered, and `+`, `-`, `*`, `/`, unary `-`, `min`, `max`, `clamp`, `abs`, and its limits (`T.MAXIMUM` and the rest, [03](03-scalars-and-operators.md#limits)) |
| `integer` | Numeric, and `%`, the bitwise operators and shifts |
| `hashable` | Comparable, and usable as a map key ([09](09-arrays-and-maps.md#operations)) |
| An interface | Its methods, called with no dynamic dispatch |

Several constraints combine with `+`: `[T: ordered + hashable]`. These five names are built in, in the universe scope
([02](02-declarations-and-scopes.md#the-universe-scope)). The old engine's scripting language's `max[T]` compared two
unconstrained values with `>`; in Pyco Script that needs `[T: ordered]`.

## Type arguments

- **Inferred from the arguments.** A call's type arguments are found by matching each argument's type with its
  parameter's, exactly: there are no conversions. An untyped constant argument takes its kind's default type
  (`identity(42)` is `identity[int]`) unless another argument fixes the type; untyped constants of the two kinds give
  `float`, as beside an operator.
- **Written explicitly** after the name: `default_of[int]()`, needed when a type parameter appears in no parameter.
  `name[...]` after a generic function is a type-argument list and after an array an index; one syntax node serves both
  and the checker decides from what the name denotes.
- **Errors:** a type parameter that can't be inferred (E1401, whose fix writes the arguments); one inferred as two
  different types (E1402, naming both, at the argument that disagrees); a type argument that does not meet a
  constraint (E1403, naming the missing method or operator, at the first argument it was inferred from).
- Generic methods of non-generic types, default type arguments and specialization are not in this version.

```pyco
largest :: function[T: ordered](first T, second T) T {
    return if first > second then first else second
}

default_of :: function[T]() T {
    return T{}
}

stack[T] :: struct { items []T }

stack[T].push :: mutable function(item T) {
    this.items.push(item)
}

stack[T].top :: function() ?T {
    return this.items.last()
}

main :: function() (int, float, ?string, int) {
    names := stack[string]{}
    names.push("ana")
    names.push("bo")
    return largest(3, 7), largest(2.5, 1.5), names.top(), default_of[int]()
}
# expect: 7, 2.5, "bo", 0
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
default_of :: function[T]() T {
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
