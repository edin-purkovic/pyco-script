# 09 Arrays and maps

Pyco Script has three containers: the dynamic array `[]T`, the fixed array `[N]T` and the map `[K: V]`. Each is a value,
so copying one gives a copy ([11](11-values-and-references.md)); dynamic arrays and maps make that copy cheap by sharing
storage until one side changes it. Any type can be an element, and any hashable type a key.

## Types and literals

| Type | What it is |
|---|---|
| `[]T` | A dynamic array: any number of `T`s, growing and shrinking |
| `[N]T` | A fixed array of exactly `N` `T`s, held inline; `N` is a constant expression of an integer type ([18](18-compile-time-evaluation.md#constant-expressions)) |
| `[K: V]` | A map from keys of type `K` to values of type `V`, kept in insertion order |

- **An array literal** `[1, 2, 3]` is a `[]T` of its elements' type, or a `[N]T` where a fixed array of exactly that
  length is expected; a literal of another length there is an error (E0902). Its elements have one type (untyped
  constants adapt, and untyped constants alone take one type as an operator's operands do, so `[1, 2.5]` and
  `[2.5, 1]` are each a `[]float`); elements of different types are an error (E0903). An empty `[]` has no element to
  give it a type and is an error (E0912) whose fix writes `[]T{}`, with `T` from the context where there is one.
- **A map literal** `["ana": 3, "bo": 5]` lists keys and values. A constant key written twice is an error (E0906).
- *Pending user review (plans/007-boundary, AQ685, AQ690):* **a literal of untyped constants alone** takes its type from
  where it is used, as each of them does ([03](03-scalars-and-operators.md#constants-that-wait-for-a-type)): beside a
  typed array or map in `==` and `!=`, as a ternary's or a `match`'s arm, as an argument and as another literal's
  element. So `scores == [9, 8]` compares two `[]uint8`s where `scores` is one, and `[scores, [9, 8]]` is a `[][]uint8`.
  Where an optional or a result is expected, any literal takes the type of the value it holds: `return [9, 8]` in a
  function that returns `?[]uint8`.
- *Pending user review (plans/007-boundary, AQ691):* **an array literal's length takes its type from the same places,**
  whatever its elements are: a literal is a `[N]T` beside a `[N]T`, and a `[]T` where nothing says otherwise. So with
  `spot` a `[2]int` and `x` an `int`, `spot == [x, 8]` and `[spot, [x, 8]]` are right, and `spot == [x]` is E0902. A
  typed element keeps its own type there, so `[x, 8]` beside a `[2]uint8` is an error, as `x` beside a `uint8` is.
- **A fixed array's length** is a constant of any integer type, an untyped one taking `int`; one below 0, or one
  that is no integer (a distinct type's among them, [16](16-type-definitions.md)), is an error (E0913). `[0]T` is
  allowed: it holds nothing and is one byte, as an empty struct is ([20](20-the-host.md#host-layouts)). A length may
  name any constant, defined before or after it, a struct's default among what that constant reads; one that depends
  on itself through a length is a cycle of constants (E0210).
- **The empty containers** are default values ([06](06-structs-and-methods.md#default-values)): `[]int{}`,
  `[4]float{}` (four zeros), `[string: int]{}`.
- **An array's element may be the type that holds it** ([06](06-structs-and-methods.md#struct-definitions)): `[]node`
  inside `node` makes a tree. The array is one word wherever it stands and counts one level of nesting whatever its
  element, so `[][][]int` nests no deeper than `[]int` does.
- Literals of constants are constant expressions: `PRIMES :: [2, 3, 5, 7]`.

```pyco
main :: function() ([]int, [][]string, int) {
    empty := []int{}
    groups := [][]string{}
    groups.push([]string{})
    return empty, groups, groups[0].length()
}
# expect: []int{}, [[]string{}], 0
```

```pyco
squares :: function() [3]int {
    return [1, 4]   # expect error E0902 at "[1, 4]"
}

main :: function() int {
    return squares()[0]
}
```

```pyco
main :: function() int {
    mixed := [1, "two"]   # expect error E0903 at '"two"'
    return 0
}
```

```pyco
main :: function() int {
    grid := [-1]int{}   # expect error E0913 at "-1"
    return 0
}
```

```pyco
holder :: struct { cells [N]int, size int = 4 }   # expect error E0210 at "cells"

N :: holder{}.size

main :: function() int {
    return 0
}
```

```pyco
main :: function() int {
    counts := ["a": 1, "a": 2]   # expect error E0906 at '"a"' (2)
    return 0
}
```

## Indexing and slicing

- **`items[i]`** is the element at `i`, counted from 0. `i` may be of any integer type (E0910 otherwise). An index
  outside `0` to `length() - 1` **traps with `index_out_of_bounds`**; a constant index outside a fixed array's length
  is an error (E0901).
- **`items[i] = value`** replaces an element. If the array shares its storage with a copy, it is first given storage
  of its own, so the copy does not change.
- **`items[first ..< last]`** and **`items[first ..= last]`** are a new `[]T` of those elements. A slice shares
  storage with its array until either changes, so making one costs O(1). The bounds are a range's
  ([04](04-statements.md)): of one integer type, any of them, an untyped constant taking the other's and two untyped
  ones `int`; bounds of two types are an error (E0301), and one that is no integer is too (E0409). Each bound is
  compared in full in its own type, so `items[0 ..= -1]` is empty and a `uint64` past the array traps. A range outside
  the array traps with `index_out_of_bounds`; over a fixed array, a constant slice bound with which every run would
  trap is an error (E0901), so over four elements `grid[4 ..< 4]` is empty and `grid[2 ..< 5]` is E0901.
- **An index or a slice of anything else**, a value of no array, fixed array, string or map type, is an error
  (E0914). A distinct type over an array or a fixed array keeps none of its base's elements
  ([16](16-type-definitions.md#distinct-types)), so it is indexed through a conversion to its base, `row(cells)[1]`,
  which the error's note writes.
- **`scores[key]`** reads a map's value as a `?V`: `none` when the key is missing, never a trap. The key adapts to the
  map's key type as an assigned value does, and a key of another type is an error (E0316), in an index and in a
  method's argument (`scores[1]` and `scores.contains(1)` on a `[string: int]`). **`scores[key] =
  value`** inserts the key, or replaces its value. Because the read is an optional, a compound assignment to a map
  element (`scores["ana"] += 1`) is an error (E0905) whose fix writes `scores["ana"] = (scores["ana"] ?? 0) + 1`.
  So is a write through a map's element, which would change a copy: a field (`spots["a"].x = 1`), an element
  (`lists["a"][0] = 2`), a writing method (`lists["a"].push(2)`, `spots["a"]?.move()`) or a `&mutable` argument
  (`grow(&mutable lists["a"])`). The error's note writes the change in place, with the binding below. A step that only
  reads copies nothing: `spots["a"]?.distance()` and `lists["a"]?.length()` read the value where the map holds it
  ([08](08-optionals-and-results.md)).
- **`if &value := scores[key] { ... } else { ... }`** and **`if &mutable value := scores[key] { ... } else
  { ... }`** bind one key's value where the map holds it: one lookup, and no copy. The first block runs when the key
  is present, and `value` is the value itself: read-only after `&` (assigning it is an error, E0408), and written
  through after `&mutable`, which changes the map at once. The `else` block runs when the key is absent. The form is
  an `if`'s header's, `else if`'s included, and binds one name; the expression after it must be a map's index, and
  anything else is an error (E0916). The map is a place as a reference loop's collection is
  ([Iteration](#iteration)): a temporary is an error (E0909), and for `&mutable` the map must be assignable (E0915),
  which then makes its storage its own first. Each error points at the map, the index less its last key (`scores`,
  `make()`, `this.counts`). Inside the first block the map is held as a reference loop holds its
  collection: any use of it is an error (E1101), reads included. The `else` block holds nothing, so it may insert
  the key.
- **A value that is itself a container** is changed in place by the binding: `if &mutable list := groups[key] {
  list.push(item) }`. Read out, changed and assigned back (`list := groups[key] ?? []int{}`, then `list.push(item)`
  and `groups[key] = list`), it is a copy that shares the map's storage, so the push copies the whole list first
  ([11](11-values-and-references.md)): grouping n items under one key that way costs O(n²), and through the binding
  O(n). A compound assignment (`scores["ana"] = (scores["ana"] ?? 0) + 1`) stays the form that inserts an absent
  key, which the binding does not.

```pyco
main :: function() ([4]int, int, []int) {
    grid := [4]int{}
    grid[2] = 7
    numbers := [10, 20, 30, 40]
    return grid, grid.length(), numbers[1 ..= 2]
}
# expect: [0, 0, 7, 0], 4, [20, 30]
```

```pyco
main :: function() int {
    numbers := [1, 2, 3]
    position := 3
    return numbers[position]   # expect trap index_out_of_bounds
}
```

```pyco
main :: function() ([]int, []int, int) {
    numbers := [10, 20, 30, 40]
    first := uint8(1)
    last := int64(-1)
    return numbers[first ..< 3], numbers[0 ..= last], numbers[int16(2) ..= 3].length()
}
# expect: [20, 30], []int{}, 2
```

```pyco
main :: function() []int {
    numbers := [10, 20, 30]
    last := uint64(18446744073709551615)
    return numbers[uint64(0) ..= last]   # expect trap index_out_of_bounds
}
```

```pyco
main :: function() []int {
    numbers := [10, 20, 30]
    first := int8(0)
    return numbers[first ..< uint8(2)]   # expect error E0301 at "first ..< uint8(2)"
}
```

```pyco
main :: function() int {
    grid := [4]int{}
    return grid[4]   # expect error E0901 at "4"
}
```

```pyco
main :: function() int {
    numbers := [1, 2, 3]
    return numbers[1.5]   # expect error E0910 at "1.5"
}
```

```pyco
row :: [3]int
cells :: distinct row

main :: function() int {
    grid := cells{}
    return grid[1] + row(grid)[2]   # expect error E0914 at "grid[1]"
}
```

```pyco
main :: function() int {
    counts := [string: int]{}
    counts["a"] += 1   # expect error E0905 at 'counts["a"] += 1'
    return counts.length()
}
```

```pyco
main :: function() ([string: []int], int) {
    groups := [string: []int]{}
    for item in [1, 2, 3, 4, 5] {
        key := if item % 2 == 0 then "even" else "odd"
        if &mutable group := groups[key] {
            group.push(item)
        } else {
            groups[key] = [item]
        }
    }
    total := 0
    if &odd := groups["odd"] {
        total = odd.length()
    }
    return groups, total
}
# expect: ["odd": [1, 3, 5], "even": [2, 4]], 3
```

A map in a field is written so too, `this`'s in a mutable method included:

```pyco
tally :: struct { counts [string: int] }

tally.add :: mutable function(word string) {
    if &mutable count := this.counts[word] {
        count += 1
    } else {
        this.counts[word] = 1
    }
}

main :: function() [string: int] {
    words := tally {}
    for word in ["a", "b", "a"] {
        words.add(word)
    }
    return words.counts
}
# expect: ["a": 2, "b": 1]
```

```pyco
main :: function() int {
    scores := ["ana": 3]
    if &score := scores["ana"] {
        return score + scores.length()   # expect error E1101 at "scores"
    }
    return 0
}
```

```pyco
f :: function(scores [string: int]) int {
    if &mutable score := scores["ana"] {   # expect error E0915 at "scores"
        score += 1
    }
    return scores.length()
}

main :: function() int {
    return f(["ana": 3])
}
```

```pyco
main :: function() int {
    values := [1, 2]
    if &value := values[0] {   # expect error E0916 at "values[0]"
        return value
    }
    return 0
}
```

## Operations

The operations of the containers are methods ([06](06-structs-and-methods.md#methods)). The ones that change the
container need an assignable receiver (E0609). `length()` is the size of every container (and of a string,
[10](10-strings.md)); `len()`, `size()`, `count` and `length` without parentheses, the spellings of other languages,
are an error (E0911) whose fix writes `length()`.

| Arrays | |
|---|---|
| `length()` | The number of elements |
| `push(value)` | Appends; amortized O(1) |
| `pop()` | Removes and returns the last element; **traps with `array_empty`** when there is none |
| `last()` | The last element as a `?T`, without removing it |
| `insert(index, value)`, `remove(index)` | Insert before `index` (which may equal `length()`), or remove and return the element at `index`. The index is one as `items[i]` takes: of any integer type, compared in full, and outside the array it traps with `index_out_of_bounds` |
| `clear()` | Removes every element |
| `reserve(count)` | Makes room for `count` elements in total, so pushing up to that many does not reallocate. `count` is of any integer type; a negative one traps with `negative_count`, and one past the most an array holds (2^31 − 1 elements) with `out_of_memory`, as any growth past it does |
| `contains(value)`, `index_of(value)` | Whether `value` is an element, and the index of its first occurrence as a `?int`; need `T` comparable |
| `sort()` | Sorts ascending, stably (equal elements keep their order); needs `T` ordered. On floats it orders by `<`, with every NaN after every number and equal to every other NaN, and `-0.0` equal to `0.0`, so the result is fully determined |
| `sort_by(key)` | Sorts stably by `key(element)`, where `key` is a function from the element to an ordered type ([12](12-functions-as-parameters.md)); a float key orders as in `sort()`. This is how an array of structs is sorted |
| `reversed()` | A copy in reverse order |
| `sum()` | The elements added in their order, from zero on ([below](#whole-arrays)); needs a `T` that `+` adds: a number, a vector, a quaternion, a matrix ([15](15-vectors-and-matrices.md#operators)) or a distinct type over one. An integer's **traps with `integer_overflow`** where the loop would |
| `min()`, `max()` | The least and the greatest element as a `?T`, `none` when there is none; need a `T` that `min(a, b)` takes ([03](03-scalars-and-operators.md#built-in-functions)): a number, a vector ([15](15-vectors-and-matrices.md#operators)) or a distinct type over one |
| `fill(value)` | Every element made `value`; the length stays. Any `T` |
| `swap(i, j)` | Exchanges two elements, which two `&mutable` arguments could not ([11](11-values-and-references.md#exclusivity)). Each index is one as `items[i]` takes, and one outside the array traps with `index_out_of_bounds`; on a fixed array a constant one outside its length is E0901, as in `[i]` |
| `race()` | On an array of tasks, an async method: waits for the first to finish, returns its index and results, and cancels the rest ([23](23-coroutines.md#race)) |

A fixed array has `length()`, indexing, slicing, `contains`, `index_of`, `sort`, `sort_by`, `reversed`, `swap`,
`sum`, `min`, `max` and `fill`; it never changes length.

| Maps | |
|---|---|
| `length()` | The number of keys |
| `contains(key)` | Whether the key is present |
| `remove(key)` | Removes the key and returns its value as a `?V`. Like any call's value, it must be used: a statement that drops it is E0403, so a key removed for its own sake is `_ = scores.remove(key)` ([04](04-statements.md#expression-statements)) |
| `clear()` | Removes every key |
| `keys()`, `values()` | The keys, or the values, as an array in iteration order |

*Pending user review (plans/006-abstraction 02 R16):* **each of these is a method**, which an interface's member
([13](13-interfaces.md#satisfying-an-interface)) is met by when its signature is the member's, `T` the element, `K` and
`V` a map's key and value, `I` an index or a count of whichever integer type the member writes:

| Array | Signature | Fixed array | Map | Signature |
|---|---|---|---|---|
| `length` | `function() int` | yes | `length` | `function() int` |
| `push` | `mutable function(value T)` | | `contains` | `function(key K) bool` |
| `pop` | `mutable function() T` | | `remove` | `mutable function(key K) ?V` |
| `last` | `function() ?T` | | `clear` | `mutable function()` |
| `insert` | `mutable function(index I, value T)` | | `keys` | `function() []K` |
| `remove` | `mutable function(index I) T` | | `values` | `function() []V` |
| `clear` | `mutable function()` | | | |
| `reserve` | `mutable function(count I)` | | | |
| `contains` | `function(value T) bool`, `T` comparable | yes | | |
| `index_of` | `function(value T) ?int`, `T` comparable | yes | | |
| `sort` | `mutable function()`, `T` ordered | yes | | |
| `sort_by` | `mutable function(key function(T) K)` or `function(&T) K`, `K` ordered | yes | | |
| `reversed` | `function() []T`, a fixed array's its own type | yes | | |
| `swap` | `mutable function(i I, j I)` | yes | | |
| `sum` | `function() T`, `T` added by `+`, no string | yes | | |
| `min`, `max` | `function() ?T`, `T` taken by `min(a, b)` | yes | | |
| `fill` | `mutable function(value T)` | yes | | |

A distinct array, fixed array or map keeps none of them ([16](16-type-definitions.md#distinct-types)), a span has
`length`, `sum`, `min`, `max` and `fill` and satisfies no interface, since converting it would store it (E1103), and
`race()` is 23's.

**Map order is insertion order.** Iteration, `keys()` and `values()` give the keys in the order they were first
inserted. Removing a key keeps the others in order, and assigning to a key that is present keeps its place. A
program's result never depends on hashing.

**Keys** are of a hashable type: integer types, `bool`, `string`, an enum without payloads, the integer vectors
`ivec2` to `ivec4` (grid coordinates), a distinct type over a hashable type (hashed and compared as its base,
[16](16-type-definitions.md#distinct-types)), and structs and enums made only of these. The list is closed: any other
type, or anything holding one, is not a key (E0904), and the error's note names the part by its path (`spot.at.y`) and
says why:
- **a float or a float vector:** NaN is unequal to itself and `-0.0` equal to `0.0`, so neither could be found again
  reliably;
- **an optional:** `scores[key]` already gives `none` for a key that is absent;
- **an array, a fixed array or a map:** its hash and its comparison would cost its whole length at every lookup.

```pyco
main :: function() ([]int, int, int, ?int) {
    numbers := [3, 1, 2]
    numbers.push(5)
    numbers.sort()
    last := numbers.pop()
    copy := numbers
    copy[0] = 100
    return numbers, last, copy[0], numbers.index_of(3)
}
# expect: [1, 2, 3], 5, 100, 2
```

```pyco
main :: function() ([string: int], ?int, ?int, []string) {
    scores := ["ana": 3, "bo": 5]
    scores["cy"] = 1
    scores["ana"] = 4
    removed := scores.remove("bo")
    return scores, scores["cy"], removed, scores.keys()
}
# expect: ["ana": 4, "cy": 1], 1, 5, ["ana", "cy"]
```

```pyco
main :: function() ([ivec2: string], ?string) {
    tiles := [ivec2: string]{}
    tiles[ivec2(1, 2)] = "wall"
    return tiles, tiles[ivec2(0, 0)]
}
# expect: [ivec2(1, 2): "wall"], none
```

```pyco
player :: struct { name string, score int }

by_score :: function(entry player) int {
    return entry.score
}

main :: function() ([]float, []string) {
    zero := 0.0
    values := [2.0, zero / zero, -zero, 1.0, zero]
    values.sort()
    players := [player { .name = "ana", .score = 3 }, player { .name = "bo", .score = 1 }, player { .name = "cy", .score = 3 }]
    players.sort_by(by_score)
    names := []string{}
    for entry in players {
        names.push(entry.name)
    }
    return values, names
}
# expect: [-0.0, 0.0, 1.0, 2.0, nan], ["bo", "ana", "cy"]
```

```pyco
main :: function() int {
    stack := []int{}
    return stack.pop()   # expect trap array_empty
}
```

```pyco
main :: function() int {
    values := []int{}
    count := -1
    values.reserve(count)   # expect trap negative_count
    return values.length()
}
```

```pyco
main :: function() int {
    items := []   # expect error E0912 at "[]"
    return 0
}
```

```pyco
main :: function() int {
    weights := [float: int]{}   # expect error E0904 at "float"
    return weights.length()
}
```

```pyco
main :: function() int {
    numbers := [1, 2, 3]
    return numbers.len()   # expect error E0911 at "len"
}
```

### Whole arrays

`sum`, `min`, `max` and `fill` do over a whole array, a fixed array or a span ([11](11-values-and-references.md#spans))
what a loop over it does, to the bit, and faster:

- **`values.sum()`** is `total` after `total := T{}` and `for value in values { total += value }`, with `T{}` made of
  zeros only, a quaternion's and a matrix's too, whose defaults aren't that ([15](15-vectors-and-matrices.md)). So an
  empty array's sum is zero, `[-0.0].sum()` is `0.0`, a float's sum is rounded at each element in their order, and an
  integer's or an integer vector's traps with `integer_overflow`, at the call, when the total passes the type at any
  element, though a later one might bring it back.
- **`values.min()`** begins at the first element and goes on by `least = min(least, value)`, and `max` by `max`. So a
  NaN among the elements gives NaN, `-0.0` is less than `0.0`, and of vectors each component is the least, or the
  greatest, of its own, whichever elements they come from.
- **`values.fill(value)`** works out `value` once, before it writes any element, so `cells.fill(cells[0])` fills with
  what `cells[0]` held. The receiver is assignable, as `sort`'s is (E0609 otherwise), and a span is a `&mutable` one.
- **An element type that has no `+`**, or that `min(a, b)` doesn't take, is an error (E0302) at the method's name, its
  note naming the type. `+` joins strings, but no `sum` does: `strings.join(parts, "")` is the one that says how
  ([22](22-strings.md)). Under a type parameter `sum`, `min` and `max` need `[T: numeric]`
  ([14](14-generics.md#constraints)).
- **A distinct type's** sum, least and greatest are of that type: `[meters(1.0), meters(2.0)].sum()` is `meters(3.0)`.

```pyco
main :: function() (int, ?int, ?int, []int) {
    heights := [3, 9, 4]
    total := heights.sum()
    heights.fill(1)
    return total, [3, 9, 4].max(), []int{}.min(), heights
}
# expect: 16, 9, none, [1, 1, 1]
```

```pyco
main :: function() (float, float, ?float, vec3, ?vec3) {
    places := [vec3(1.0, 2.0, 3.0), vec3(0.5, 0.0, -3.0)]
    return [-0.0].sum(), []float{}.sum(), [2.0, -1.5].min(), places.sum(), places.max()
}
# expect: 0.0, 0.0, -1.5, vec3(1.5, 2.0, 0.0), vec3(1.0, 2.0, 3.0)
```

```pyco
# A part of an array, by a span, with no copy of it.
clear :: function(&mutable cells span[int]) {
    cells.fill(0)
}

main :: function() []int {
    board := [1, 2, 3, 4, 5]
    clear(&mutable board[1 ..< 4])
    return board
}
# expect: [1, 0, 0, 0, 5]
```

```pyco
meters :: distinct float
route :: struct { name string, stops [3]meters }

WEIGHTS :: [0.25, 0.5, 0.25]
TOTAL :: WEIGHTS.sum()

main :: function() (meters, float, []string, [2]quat) {
    way := route { .name = "north", .stops = [meters(1.0), meters(2.5), meters(0.5)] }
    names := ["a", "b"]
    names.fill(way.name)
    turns := [2]quat{}
    turns.fill(turns.sum())
    return way.stops.sum(), TOTAL, names, turns
}
# expect: meters(4.0), 1.0, ["north", "north"], [quat(0.0, 0.0, 0.0, 2.0), quat(0.0, 0.0, 0.0, 2.0)]
```

```pyco
main :: function() int8 {
    small := [int8(100), int8(27), int8(1), int8(-5)]
    return small.sum()   # expect trap integer_overflow
}
```

```pyco
main :: function() string {
    parts := ["a", "b"]
    return parts.sum()   # expect error E0302 at "sum"
}
```

```pyco
total :: function(values []int) int {
    values.fill(0)   # expect error E0609 at "values"
    return values.sum()
}

main :: function() int {
    return total([1, 2])
}
```

## Iteration

```grammar
for_statement = [ label ":" ] "for" [ binding "," ] [ "&" [ "mutable" ] ] binding "in" iterable block .
iterable      = expression [ ( "..<" | "..=" ) expression [ "by" expression ] ] .
```

`for` runs its body once for each element of an array, fixed array, span ([11](11-values-and-references.md#spans)) or
map, or for each value of a range ([04](04-statements.md#for)). Iterating anything else is an error (E0907).

| Form | Each iteration |
|---|---|
| `for item in items` | `item` is a copy of the element |
| `for index, item in items` | `index` is the element's position, from 0, as an `int`, and `item` the element |
| `for &item in items` | `item` reads the element in place, never copying it |
| `for &mutable item in items` | `item` is the element itself: assigning it changes the array |
| `for value in scores`, `for key, value in scores` | Over a map, in insertion order: its values, or its keys and values (also with `&` and `&mutable` before `value`) |

- **The position comes first** in the two-variable form, as it does in Go, Python and Rust: `for index, item`,
  `for key, value`. An author used to that order would otherwise swap the two with no error whenever they have one type
  (`[]int`, `[int: int]`). Indices and keys are always read-only.
- **A by-value loop iterates the collection as it was when the loop began.** Taking that snapshot costs O(1), because
  the storage is shared. The body may change the collection (push to it, sort it, assign it); the loop goes on over
  the snapshot, and the change costs one copy of the storage, only if it happens. A span has no storage to share, so a
  by-value loop over one holds it against writes instead ([11](11-values-and-references.md#spans)).
- **A reference loop (`&item`, `&mutable item`) holds the collection exclusively** while it runs: anything else in the
  body that uses the collection is an error ([11](11-values-and-references.md#exclusivity)). That is what lets `item`
  be the element itself. Its subject must be a variable or a module's constant, or a field or element of one; a `&`
  loop over a constant reads it where it is. A reference loop over a temporary is an error (E0909), and so is one over a
  range, whose values are made as it counts and live nowhere. A `&mutable` loop
  writes its collection, so the collection must also be assignable, as a mutable method's receiver must be
  ([06](06-structs-and-methods.md#methods)): a local, a `&mutable` parameter, or a field or element of one. Over a `&`
  or by-value parameter, a by-value or `&` loop's variable, a constant (a module's constant included: it names a place,
  so E0909 does not apply, but one that can't be assigned), or `this` in a plain method, it is an error (E0915).
- **No write is ever lost.** Before a `&mutable` loop starts, the array is given storage of its own if it shares any,
  and each `item` is then the element in that storage. A write through `item` changes the array at once, so it stays
  however the loop ends: at its end, by `break`, by `continue` or by `return`. The first example below is a loop left by
  `break`.
- **Steps.** `for value in first ..< last by step` and `..= last by step` count by `step`, any nonzero integer of the
  bounds' type. The bounds alone give the range its type, by 04's rule, and the step then takes it, a constant adapting
  to it: a step gives the bounds no type, so `0 ..< 10 by stride` with `stride` an `int8` is an error (E0301), since the
  bounds are `int`. A negative step counts down, from `first` toward `last`: `5 ..= 1 by -2` is 5, 3, 1. A step that is
  a constant zero is an error (E0908); one that is zero when the loop starts **traps with `invalid_step`**. The loop
  never computes a value past its end, so it never overflows. Without `by`, the step is 1. **An unsigned range does not
  count down:** the step is of the bounds' type, so a negative one on unsigned bounds is an error (E0304) whose note
  says to count a signed range down.
- To iterate an array backwards, iterate `items.reversed()` or count down over its indices.
- *Pending user review (AQ504):* **a range takes one name.** Its value is its own position, so a second name would say
  nothing new: `for index, value in 0 ..< 3` is an error (E0917), whose machine fix drops the first name and its comma.

```pyco
main :: function() int {
    a := [1, 2, 3]
    for &mutable x in a {
        x = 99
        break
    }
    return a[0]
}
# expect: 99
```

```pyco
main :: function() (int, int, string) {
    values := [10, 20, 30]
    weighted := 0
    for index, value in values {
        weighted += index * value
    }
    for &mutable value in values {
        value += 1
    }
    order := ""
    for key, count in ["x": 1, "y": 2] {
        order += "{key}{count}"
    }
    return weighted, values[2], order
}
# expect: 80, 31, "x1y2"
```

```pyco
main :: function() []int {
    list := [1, 2]
    for item in list {
        list.push(item * 10)
    }
    return list
}
# expect: [1, 2, 10, 20]
```

```pyco
main :: function() (string, string) {
    down := ""
    for value in 5 ..= 1 by -2 {
        down += "{value}"
    }
    up := ""
    for value in 0 ..< 10 by 3 {
        up += "{value}"
    }
    return down, up
}
# expect: "531", "0369"
```

```pyco
main :: function() int {
    total := 0
    step := 0
    for value in 0 ..< 5 by step {   # expect trap invalid_step
        total += value
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    for value in 0 ..< 5 by 0 {   # expect error E0908 at "0" (2)
        total += value
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    for item in 5 {   # expect error E0907 at "5"
        total += item
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    for &mutable item in [1, 2] {   # expect error E0909 at "[1, 2]"
        total += item
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    for &value in 0 ..< 3 {   # expect error E0909 at "0 ..< 3"
        total += value
    }
    return total
}
```

```pyco
main :: function() int {
    total := 0
    for index, value in 0 ..< 3 {   # expect error E0917 at "index"
        total += value
    }
    return total
}
```

```pyco
bump :: function(scores []int) int {
    for &mutable score in scores {   # expect error E0915 at "scores"
        score += 1
    }
    return scores.length()
}

main :: function() int {
    return bump([1, 2])
}
```

```pyco
shelf :: struct { sizes []int }

SIZES :: [3, 4]
SHELF :: shelf{ .sizes = [5] }
GRID :: [[1], [2, 6]]

main :: function() int {
    total := 0
    for &size in SIZES {
        total += size
    }
    for &size in SHELF.sizes {
        total += size
    }
    for &cell in GRID[1] {
        total += cell
    }
    return total
}
# expect: 20
```

```pyco
LIMITS :: [3, 4]

main :: function() int {
    for &mutable limit in LIMITS {   # expect error E0915 at "LIMITS"
        limit += 1
    }
    return 0
}
```
