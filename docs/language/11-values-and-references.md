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
script's, and the host reclaims what it used. *Pending user review (plans/007-boundary 07-8):* a value that nothing
reads any more holds nothing back, whether or not its block or its statement has ended: after the last use of `alias`,
a change to `numbers` copies nothing, and a `push` costs what it adds.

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
  indices, even constant ones: `a.swap(i, j)` exchanges two elements. The receiver of a method called through `?.` is a
  path too, through every step before it by the fields it names: `house.owner?.pet?.age(year)` refers to
  `house.owner.pet`.
- **The rule.** A `&mutable` argument may not overlap any other argument of the call that is passed by reference, `&`
  or `&mutable` (E0511, [05](05-functions.md#parameters)). A mutable method's receiver counts as a `&mutable`
  argument. A plain method's receiver counts as a `&` argument, since `this` is a reference
  ([06](06-structs-and-methods.md#methods)). A by-value argument may overlap, because the call reads the value as it
  was where the argument is written.
- **Later arguments.** An argument passed by reference is the caller's path itself when the function runs, so a later
  argument of the same call may not change a path that overlaps it: a `&mutable` argument, or a mutable method's
  receiver, of a call anywhere inside the later argument is E0511 at that write, labelled at the earlier reference. A
  later argument that only reads the path is allowed, and so is a write in an argument before the reference, which is
  done before the reference is taken.
- **Element arguments.** An element passed by reference, `cells[i]` to a `&` parameter (whose argument takes no
  marker, [05](05-functions.md#parameters)) or `&mutable cells[i]`, is found last: its index is evaluated in
  order with the call's other arguments, and the element itself only once every argument has been, so an index out of
  bounds traps (`index_out_of_bounds`) after every argument's value is made. A method's element receiver,
  `cells[i].grow()`, is found last the same way, after the call's arguments ([06](06-structs-and-methods.md#methods)),
  and so is one reached through `?.`, whose optional is tested before them ([08](08-optionals-and-results.md)).
- *Pending user review (plans/007-boundary 02):* **what a `&mutable` argument lends of a string, an array or a map is
  the variable's own by the time the call is made,** made so once every argument has been evaluated, for a whole value
  and a span as for an element. So a copy that another argument took, an inline function's capture among them, holds
  what it held, whatever the call writes.
- **A path in parentheses is a value.** So it is wherever the parentheses stand, around the whole path, `(cells[i])`,
  or around where it starts, `(cells)[i]` and `(player).name`. Passed by reference, or as a method's receiver, a value
  is what it was where it is written, in its order with the call's other arguments: it overlaps nothing, and what the
  call writes does not change it. So is every other value read from a variable, such as a conversion or `try maybe`.
- **Reference loops.** A `for &item` or `for &mutable item` loop holds its collection exclusively while it runs: any
  other use of a path that overlaps it, inside the body, is an error (E1101), reads included. That is what lets `item`
  be the element itself ([09](09-arrays-and-maps.md#iteration)). A path apart from it may be read and written, another
  field of the element that holds the collection too: inside `for &item in rooms[0].items`, `rooms[0].total += 1`. An
  `if &value := scores[key]` binding holds its map the same way in its first block
  ([09](09-arrays-and-maps.md#indexing-and-slicing)).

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

A step's receiver is a path as well, so an argument may not write what holds it:

```pyco
pet :: struct { ages []int = [1, 2, 3] }

pet.age :: function(year int) int {
    return this.ages[year]
}

house :: struct { pet ?pet = pet{} }

leave :: function(&mutable from house) int {
    from.pet = none
    return 1
}

main :: function() ?int {
    home := house{}
    return home.pet?.age(leave(&mutable home))   # expect error E0511 at "home" (2)
}
```

In parentheses the variable is a value, so it overlaps nothing, and the call reads what it held:

```pyco
add_into :: function(&mutable target int, &amount int) {
    target += amount
    target += amount
}

main :: function() int {
    total := 3
    add_into(&mutable total, (total))
    return total
}
# expect: 9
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

Two fields of one element are apart in the same way, and so are a field and an element of an array in another field:

```pyco
body :: struct { position vec3, velocity vec3, pushes []vec3 }

step :: function(&mutable value vec3, &change vec3, seconds float) {
    value += change * seconds
}

main :: function() (float, float) {
    bodies := [body { .velocity = vec3(1.0, 2.0, 0.0), .pushes = [vec3(5.0, 0.0, 0.0)] }, body{}]
    step(&mutable bodies[0].position, bodies[0].velocity, 2.0)
    step(&mutable bodies[0].velocity, bodies[0].pushes[0], 1.0)
    return bodies[0].position.y, bodies[0].velocity.x
}
# expect: 4.0, 6.0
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
- **What a span has:** `length()`, `sum()`, `min()`, `max()` and, a `&mutable` one, `fill(value)`
  ([09](09-arrays-and-maps.md#whole-arrays)), indexing and assigning elements (trapping with `index_out_of_bounds`),
  slicing to a smaller span (passed on as an argument, since it is a span too), the four `for` forms, `==` and the text
  form, an array's ([10](10-strings.md#the-text-form-of-a-value)). A part of a span stands only as the whole of an
  argument a span parameter takes: compared, looped over, indexed, written into text or kept, it would be a span outside
  a parameter, the escaping error (E1103) at the slice. Pass it on and read it in the callee.
- **A part of an array is a span too:** `total(numbers[1 ..< 3])` passes those elements where they stand, and
  `zero_first(&mutable numbers[2 ..< 4])` writes them. A part outside its array traps with `index_out_of_bounds`, as
  a slice does ([09](09-arrays-and-maps.md#indexing-and-slicing)). A fixed array and a span bind to a span parameter
  the same way, whole or in part. Only a part written as the whole argument is passed where it stands: in
  parentheses it is a value, so `total((numbers[1 ..< 3]))` binds a copy of those elements. A span in parentheses
  would be a span outside a parameter, so it is the escaping error (E1103): a whole one, `total((values))`, at the
  parentheses, and a part, `total((values[1 ..< 2]))`, at the slice.
- **A by-value loop over a span holds it against writes.** A by-value loop over an array walks a snapshot that costs
  O(1), since the storage is shared ([09](09-arrays-and-maps.md#iteration)); a span shares nothing, so inside
  `for value in values` and `for index, value in values` over a span, a write of the span is an error (E1101): an
  element assigned, a `&mutable` use of it or of a part, a method that writes either, a reference loop over it. Reads
  are allowed, and the loop walks the span where it is, with no copy.
- **An index that reads a span's element may not write the span.** `values[next(&mutable values)]` is an error (E0511)
  at the write, and so is reading a field of the element, by `.` or by `?.`: an array's index gives the element the
  array had before the call, and a span has no storage to keep it in. Where the element's place is taken and not its
  value, an array finds it after its index too, so a span allows the same: an assignment's target, an argument passed
  by reference, a method's receiver, through `?.` as well.
- **Two parts of one array overlap,** whatever their bounds, as two elements do: passing one by `&mutable` and another
  to the same call is E0511 ([exclusivity](#exclusivity)).
- **Why a separate type.** A `&mutable []T` parameter can still push to its array and replace it, so it must be a
  script's array; a span can be any contiguous memory, part of an array included.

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
total :: function(&values span[int]) int {
    return values.length()
}

halves_equal :: function(&values span[int]) bool {
    middle := values.length() / 2
    return total(values[0 ..< middle]) == total(values[middle ..< values.length()])   # fine: each part an argument
}

first_half :: function(&values span[int]) int {
    for value in values[0 ..< 1] {   # expect error E1103 at "values[0 ..< 1]"
        return value
    }
    return 0
}

main :: function() int {
    _ = halves_equal([1, 2])
    return first_half([1, 2])
}
```

```pyco
total :: function(&values span[int]) int {
    return values.length()
}

second_part :: function(&values span[int]) int {
    return total((values[1 ..< 2]))   # expect error E1103 at "values[1 ..< 2]"
}

main :: function() int {
    numbers := [1, 2, 3]
    return total((numbers[1 ..< 3])) + second_part(numbers)
}
```

```pyco
total :: function(&values span[int]) int {
    return values.length()
}

all_of :: function(&values span[int]) int {
    return total((values))   # expect error E1103 at "(values)"
}

main :: function() int {
    return all_of([1, 2])
}
```

```pyco
next :: function(&mutable values span[int]) int {
    values[0] += 1
    return values[0]
}

skipped :: function(&mutable values span[int]) int {
    values[next(&mutable values)] = 7
    return values[next(&mutable values)]   # expect error E0511 at "values" (2)
}

main :: function() int {
    numbers := [0, 0, 0]
    return skipped(&mutable numbers)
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

```pyco
total :: function(&values span[int]) int {
    sum := 0
    for value in values {
        sum += value
    }
    return sum
}

tail_total :: function(&values span[int]) int {
    if values.length() == 0 {
        return 0
    }
    return total(values[1 ..< values.length()])
}

zero_first :: function(&mutable values span[int]) {
    values[0] = 0
}

shown :: function(&values span[int]) string {
    return "{values}"
}

main :: function() (int, int, int, []int, []int, int, string, string) {
    numbers := [1, 2, 3, 4]
    kept := numbers
    grid := [4]int{}
    grid[1] = 6
    grid[3] = 8
    zero_first(&mutable numbers[2 ..< 4])
    empty := []int{}
    return total(numbers[1 ..= 2]), tail_total(grid), tail_total(numbers[0 ..< 3]), numbers, kept, total(empty[0 ..< 0]), shown(numbers[1 ..< 3]), shown(numbers[0 ..< 0])
}
# expect: 2, 14, 2, [1, 2, 0, 4], [1, 2, 3, 4], 0, "[2, 0]", "[]int{}"
```

```pyco
PRIMES :: [2, 3, 5, 7]

total :: function(&values span[int]) int {
    sum := 0
    for value in values {
        sum += value
    }
    return sum
}

both :: function(&first span[int], &second span[int]) int {
    return total(first) + total(second)
}

main :: function() (int, int) {
    return total(PRIMES), both(PRIMES[0 ..< 2], PRIMES[2 ..< 4])
}
# expect: 17, 17
```

```pyco
point :: struct { x int, y int }

shift_all :: function(&mutable points span[point], amount int) {
    for &mutable p in points {
        p.x += amount
    }
}

main :: function() []point {
    points := [point { .x = 1, .y = 2 }, point { .x = 3, .y = 4 }]
    shift_all(&mutable points[1 ..< 2], 10)
    return points
}
# expect: [point { .x = 1, .y = 2 }, point { .x = 13, .y = 4 }]
```

```pyco
point :: struct { x int, y int }

same :: function(&left span[int], &right span[int]) bool {
    return left == right
}

differ :: function(&left span[int], &right span[int]) bool {
    return left != right
}

same_points :: function(&left span[point], &right span[point]) bool {
    return left == right
}

wide :: struct { a int64, b int64 }

same_wide :: function(&left span[wide], &right span[wide]) bool {
    return left == right
}

main :: function() (bool, bool, bool, bool, bool, bool, bool, bool, bool) {
    first := [1, 2, 3]
    second := [1, 2, 3]
    other := [1, 2, 4]
    empty := []int{}
    points := [point { .x = 1, .y = 2 }, point { .x = 1, .y = 2 }]
    wides := [wide { .a = 1, .b = 2 }]
    copied := [wide { .a = 1, .b = 2 }]
    return same(first, second), same(first, first[0 ..< 2]), same(first, other), same(first, first), same(empty, first[0 ..< 0]), differ(first, other), differ(first, second), same_points(points[0 ..< 1], points[1 ..< 2]), same_wide(wides, copied)
}
# expect: true, false, false, true, true, true, false, true, true
```

```pyco
holder :: struct { name string, tags []string }

rename :: function(&mutable names span[string], &mutable lists span[[]int]) {
    names[0] = names[1] + "!"
    for &mutable name in names {
        name = name + "?"
    }
    lists[0] = lists[1]
    lists[1].push(9)
}

count_tags :: function(&holders span[holder], &scores span[[string: int]]) int {
    total := 0
    for &held in holders {
        total += held.tags.length()
    }
    for &score in scores {
        total += score.length()
    }
    return total
}

main :: function() ([]string, [][]int, int) {
    names := ["ana", "bo"]
    lists := [[1], [2, 3]]
    rename(&mutable names, &mutable lists)
    holders := [holder { .name = "a", .tags = ["x", "y"] }]
    scores := [["ana": 1], ["bo": 2, "cy": 3]]
    return names, lists, count_tags(holders, scores)
}
# expect: ["bo!?", "bo?"], [[2, 3], [2, 3, 9]], 5
```

A span's element is passed on by `&` or `&mutable` as an array's is, a scalar's among them:

```pyco
point :: struct { x int, y int }

bump :: function(&mutable number int) {
    number += 10
}

twice :: function(&number int) int {
    return number * 2
}

shift :: function(&mutable spot point) {
    spot.x += 1
}

edit :: function(&mutable numbers span[int], &mutable words span[string], &mutable spots span[point]) int {
    bump(&mutable numbers[1])
    words[0] += "!"
    words[1] += words[0]
    shift(&mutable spots[0])
    bump(&mutable spots[1].y)
    return twice(numbers[1]) + twice(numbers[0])
}

main :: function() (int, []int, []string, []point) {
    numbers := [1, 2, 3]
    words := ["a", "b"]
    spots := [point { .x = 1, .y = 2 }, point { .x = 3, .y = 4 }]
    doubled := edit(&mutable numbers[1 ..< 3], &mutable words, &mutable spots)
    return doubled, numbers, words, spots
}
# expect: 30, [1, 2, 13], ["a!", "ba!"], [point { .x = 2, .y = 2 }, point { .x = 3, .y = 14 }]
```

```pyco
both :: function(&first span[int], &second span[int]) int {
    return first.length() + second.length()
}

main :: function() int {
    numbers := [1, 2, 3]
    last := 1
    return both(numbers[0 ..< 1], numbers[2 ..< last])   # expect trap index_out_of_bounds
}
```

```pyco
spread :: function(&mutable values span[int]) {
    for value in values {
        values[0] += value   # expect error E1101 at "values[0]"
    }
}

main :: function() int {
    numbers := [1, 2]
    spread(&mutable numbers)
    return numbers[0]
}
```

```pyco
copy_into :: function(&mutable to span[int], &from span[int]) {
    to[0] = from[0]
}

main :: function() []int {
    numbers := [1, 2, 3, 4]
    copy_into(&mutable numbers[0 ..< 2], numbers[2 ..< 4])   # expect error E0511 at "numbers[2 ..< 4]"
    return numbers
}
```
