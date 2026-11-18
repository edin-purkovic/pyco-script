# 11 Values and references

Every type in Pyco Script is a value type: assigning a value, passing it or returning it gives the receiver a value of
its own, and changing one never changes another. There is no garbage collector and nothing a script can leak. References
exist only as parameters, so no reference ever outlives the call it was made for.

## Value semantics

```pyco
point :: struct { x int, y int }

main :: function() (int, int, int, int) {
    first := point { .x = 1 }
    second := first
    second.x = 5
    numbers := [1, 2, 3]
    alias := numbers
    alias[0] = 9
    return first.x, second.x, numbers[0], alias[0]
}
# expect: 1, 5, 1, 9
```

**What copying costs.** Copying is O(1) for everything that holds its data elsewhere: strings, dynamic arrays, maps
and interface values share their storage, counted, until one side changes it, and the change copies the storage once
(copy on write). Scalars, vectors, matrices, fixed arrays, structs, enums and optionals hold their data inline and copy
it, field by field; a struct holding an array copies the array's O(1) handle, not its elements.

| Type | Copy | Destroy | Element of a container | Field | Parameter | Result |
|---|---|---|---|---|---|---|
| Scalars, vectors, quaternions, matrices | Its bits | Nothing | Yes | Yes | Yes | Yes |
| `string` | O(1), shared | Releases its share | Yes | Yes | Yes | Yes |
| `[]T`, `[K: V]` | O(1), shared until changed | Releases its share | Yes | Yes | Yes | Yes |
| `[N]T` | Each element | Each element | Yes | Yes | Yes | Yes |
| Structs, enums, `?T` | Each field or payload | Each field or payload | Yes | Yes | Yes | Yes |
| Interface values | O(1), shared until changed | Releases its share | Yes | Yes | Yes | Yes |
| `span[T]` | Not copied | Nothing | No | No | Only with `&` or `&mutable` | No |
| Function values | Not copied | Nothing | No | No | Yes | No |
| `&` and `&mutable` | Not copied | Nothing | No | No | Yes | No |

**When values are destroyed.** A local is destroyed at the end of its block, after the block's `defer`s have run; a
temporary at the end of its statement. Destroying is never observable (there are no destructors), so Pyco Script
promises only that the memory a value used comes back, never when; a trap stops an entry without running anything of the
script's, and the host reclaims what it used.

**Never escaping.** A span, a function value or a reference exists only as a parameter. Storing one in a variable, a
field or an element, returning it, or capturing it in an inline function is an error (E1103), whose message names the
escape: without a garbage collector, nothing can hold one past the call it belongs to.

## Equality

`==` and `!=` compare values by what they hold, never by where they are, and no type defines its own:

- strings by their bytes; vectors, quaternions and matrices component by component;
- structs field by field, in declaration order, when every field type has `==`;
- arrays and spans by length, then element by element, each pair of a dynamic array's elements a step of the host's
  budget ([20](20-the-host.md#steps-and-depth)); maps by their keys and values, in any order;
- optionals and enums by case, then payload.

Floats inside them keep their IEEE meaning, so a struct holding a NaN is unequal to itself, and `a != b` is always
`!(a == b)`. Interface values and function values have no `==`, nor has a type holding one; using it is an error
(E0302) whose label names the field that blocks it. Ordering (`<` and the rest) exists only on scalars and strings.
Two arrays that share one storage are compared as any two are, each pair a step, so no count depends on what shares
what. A comparison of values nested deeper than the implementation's record depth
([06](06-structs-and-methods.md#struct-definitions)), a tree of a type that holds an array of itself, takes memory
from the host's limit as it walks, and ends `out_of_memory` where that is refused.

## Exclusivity

A `&mutable` argument lets a function change a variable, and **while it does, nothing else in the call may refer to the
same storage**, or the function would see one thing under two names, one of them changing under the other.

- **Paths.** An argument refers to a path: a variable, then field names and element accesses (`player.position.x`,
  `cells[i].height`). Two paths overlap when one is a prefix of the other: `player` and `player.health` overlap,
  `player.health` and `player.name` do not. **Two element accesses of one array always overlap**, whatever their
  indices, even constant ones: `a.swap(i, j)` exchanges two elements.
- **The rule.** A `&mutable` argument may not overlap any other argument of the call that is passed by reference, `&`
  or `&mutable` (E0511, [05](05-functions.md#parameters)). A mutable method's receiver counts as a `&mutable`
  argument. A plain method's receiver counts as a `&` argument, since `this` is a reference
  ([06](06-structs-and-methods.md#methods)). A by-value argument may overlap, because its value is copied before the
  call runs.
- **Later arguments.** An argument passed by reference is the caller's path itself when the function runs, so a later
  argument of the same call may not change a path that overlaps it: a `&mutable` argument, or a mutable method's
  receiver, of a call anywhere inside the later argument is E0511 at that write, labelled at the earlier reference. A
  later argument that only reads the path is allowed, and so is a write in an argument before the reference, which is
  done before the reference is taken.
- **Element arguments.** An element passed by reference, `cells[i]` to a `&` parameter (whose argument takes no
  marker, [05](05-functions.md#parameters)) or `&mutable cells[i]`, is found last: its index is evaluated in
  order with the call's other arguments, and the element itself only once every argument has been, so an index out of
  bounds traps (`index_out_of_bounds`) after every argument's value is made. A method's element receiver,
  `cells[i].grow()`, is found last the same way, after the call's arguments ([06](06-structs-and-methods.md#methods)).
- **Reference loops.** A `for &item` or `for &mutable item` loop holds its collection exclusively while it runs: any
  other use of a path that overlaps it, inside the body, is an error (E1101), reads included. That is what lets `item`
  be the element itself ([09](09-arrays-and-maps.md#iteration)). An `if &value := scores[key]` binding holds its map
  the same way in its first block ([09](09-arrays-and-maps.md#indexing-and-slicing)).

```pyco
add_into :: function(&mutable target int, &amount int) {
    target += amount
}

main :: function() int {
    totals := [1, 2]
    add_into(&mutable totals[0], totals[1])   # expect error E0511 at "totals[1]"
    return totals[0]
}
```

Two fields of one variable are two paths that do not overlap, and a variable overlaps each of its fields:

```pyco
point :: struct { x int, y int }

swap :: function(&mutable first int, &mutable second int) {
    held := first
    first = second
    second = held
}

main :: function() (int, int) {
    spot := point { .x = 1, .y = 2 }
    swap(&mutable spot.x, &mutable spot.y)
    return spot.x, spot.y
}
# expect: 2, 1
```

```pyco
point :: struct { x int, y int }

move :: function(&mutable target point, &amount int) {
    target.x += amount
}

main :: function() int {
    spot := point{}
    move(&mutable spot, spot.x)   # expect error E0511 at "spot.x"
    return spot.x
}
```

```pyco
main :: function() int {
    values := [1, 2, 3]
    for &mutable value in values {
        value += values.length()   # expect error E1101 at "values"
    }
    return values[0]
}
```

## Spans

`span[T]` is a view of contiguous `T`s that someone else owns: the storage of a script's array, or memory a host
provides, which is what a host's batches are built on ([20](20-the-host.md#batches)). A span cannot grow or shrink.

- **A span is always a parameter passed by reference:** `&values span[T]` reads its elements, and
  `&mutable values span[T]` reads and writes them. A span parameter passed by value is an error (E1102), and a span
  anywhere but a parameter is the escaping error (E1103).
- **An array binds to a span parameter without a copy**, as the argument of the call; for a `&mutable` span the array
  is first given storage of its own if it shares any, and the argument is marked `&mutable` as usual.
- **What a span has:** `length()`, indexing and assigning elements (trapping with `index_out_of_bounds`), slicing to a
  smaller span (passed on as an argument, since it is a span too), the four `for` forms, and `==`.
- **Why a separate type.** A `&mutable []T` parameter can still push to its array and replace it (the old engine's
  scripting language's `refit`), so it must be a script's array; a span can be any contiguous memory, part of an array
  included.

```pyco
total :: function(&values span[int]) int {
    sum := 0
    for value in values {
        sum += value
    }
    return sum
}

double_all :: function(&mutable values span[int]) {
    for &mutable value in values {
        value *= 2
    }
}

grow :: function(&mutable values []int) {
    values.push(values.length())
}

main :: function() (int, []int) {
    numbers := [1, 2, 3]
    double_all(&mutable numbers)
    grow(&mutable numbers)
    return total(numbers), numbers
}
# expect: 15, [2, 4, 6, 3]
```

```pyco
total :: function(values span[int]) int {   # expect error E1102 at "span[int]"
    return values.length()
}

main :: function() int {
    return total([1, 2])
}
```

```pyco
first_of :: function(&values span[int]) int {
    view := values   # expect error E1103 at "values"
    return view[0]
}

main :: function() int {
    return first_of([1, 2])
}
```
