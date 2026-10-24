# 08 Optionals

`?T` is a value of type `T` or nothing. It is how Pyco says a value may be missing: a lookup that finds nothing, a
search with no match, a field not yet set. There is no null: every other type always holds a value.

## The type

`?T` is the built-in generic enum `optional[T]` with two cases, `none` and `some(value T)` ([07](07-enums-and-match.md)),
so everything enums have, optionals have, including `match`. The `?` is a prefix and composes like `[]`: `[]?int` is
an array of optional integers, `?[]int` an optional array. Optionals may nest (`??int`), as generic code produces them.

- **`none`** is the empty optional of whatever optional type the context expects: an assigned variable's type, a
  parameter's, a result's, the other side of `==`. Where nothing gives it a type (`nothing := none`) it is an error
  (E0801) whose fix writes `?int{}`. `?T{}` is `none`.
- **A `T` converts to `?T` wherever a `?T` is expected**: `return index` in a function that returns `?int`,
  `maybe = 5`, an argument for a `?T` parameter. This is the one implicit conversion in Pyco: it loses nothing and
  can't be read two ways, and writing `some(index)` at every such place would be noise.
- **A `?T` is not a `T`.** Using an optional where its value is needed (`find(key) + 1`) is an error (E0802) whose
  fixes unwrap it, with `??` or `if`.
- `==` and `!=` compare optionals: equal when both are empty, or both hold equal values; `maybe == none` asks whether
  it is empty ([11](11-values-and-references.md#equality)).

## Getting the value out

- **`if value := maybe { ... } else { ... }`.** In an `if` header, `:=` binds the optional's value when there is one,
  and runs the first block; the name, which obeys the shadowing ban, is visible in that block only. The `else` block
  runs when the optional is empty. The expression must be an optional (E0803).
- **`maybe ?? fallback`** is the value, or `fallback` when the optional is empty. `fallback` has type `T` and is
  evaluated only when needed. `??` binds below arithmetic, bitwise operators and shifts and above the comparisons,
  and chains to the right ([03](03-scalars-and-operators.md#precedence)): `lookup(key) ?? 0 > limit` is
  `(lookup(key) ?? 0) > limit`, and `first ?? second ?? 0` is `first ?? (second ?? 0)`.
- **`maybe.unwrap()`** is the value, and **traps with `none_unwrapped`** when there is none: for a value that is
  present unless the program is wrong.
- **`maybe?.field` and `maybe?.method()`** read a field or call a method of the value when there is one, and are
  `none` when there is not. The result is an optional of the field's or method's type (not nested further).
- `maybe?.method()` on a method that returns nothing is a statement only (its result used as a value is E0514). On a
  `mutable` method it needs an assignable optional ([06](06-structs-and-methods.md#methods)), and it changes the value
  the optional holds, in place.
- `match maybe { .some(value) => ..., .none => ... }` takes it apart like any enum.
- `?.` and `??` need an optional on their left (E0804).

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
main :: function() int {
    maybe := ?int{}
    maybe = 5
    return match maybe {
        .some(value) => value * 2
        .none => 0
    }
}
# expect: 10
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

```pyco
main :: function() int {
    empty := ?int{}
    return empty.unwrap()   # expect trap none_unwrapped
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
main :: function() int {
    count := 5
    return count ?? 0   # expect error E0804 at "??"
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
