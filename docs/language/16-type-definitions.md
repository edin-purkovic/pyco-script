# 16 Type definitions

Besides structs, enums and interfaces, a module can give a type another name (an alias), or make a new type with an
existing type's representation that does not mix with it (a distinct type).

```grammar
type_definition = type_name "::" [ "distinct" ] type .
```

## Aliases

`tile_index :: int` makes `tile_index` another name for `int`. An alias is the same type: values of the two mix freely.
A diagnostic that names a type where the source wrote one (a parameter's, a field's, a result's or a local's declared
type, an alias's right side) writes it as written; a type computed for an expression is named by its target, since the
two are one type. *Pending user review (AQ562):* a type's name so written is whole up to 1,024 bytes. A longer one keeps
its own form with `...` in place of each part that no longer fits, one `...` ending a list, `[string: ...]` or
`function(int, ...) bool`, and a fix that would write it is not given: with `second :: first or first` a name can double
at every line. The right side is a type, which is how the definition differs from a constant's; the name is a type's,
in snake_case. A method is defined on the type itself, never through an alias (E0611). An alias may name an instantiated
generic type (`int_stack :: stack[int]`), a container (`counts :: [string: int]`), or a function type for the
parameters that take one ([12](12-functions-as-parameters.md#function-types-and-values)); generic aliases are not in
this version.

```pyco
comparer :: function(int, int) bool

descending :: function(a int, b int) bool {
    return a > b
}

first_by :: function(values []int, before comparer) int {
    best := values[0]
    for value in values {
        if before(value, best) {
            best = value
        }
    }
    return best
}

main :: function() int {
    return first_by([3, 9, 4], descending)
}
# expect: 9
```

```pyco
counts :: [string: int]

of_both :: function(first counts, second counts) int {
    return (first["apples"] ?? 0) + (second["apples"] ?? 0)
}

main :: function() int {
    return of_both(["apples": 3], ["apples": 4])
}
# expect: 7
```

A type definition that depends on itself, directly or through others, is an error (E1601), reported at the first
definition of the cycle, taking the module's files in path order ([17](17-modules.md#modules-and-files)) and each
file in source order.

`byte` and `rune` are not built in: under the shadowing ban a built-in name blocks every local of that name, and `byte`
is the natural name of a local in any loop over bytes. A module that wants one defines it: `byte :: uint8`. Used without
a definition, either is E0315, whose note says so.

## Distinct types

`meters :: distinct float` makes a new type with `float`'s representation and operators, which **never mixes with
`float`, or with another distinct type, without a conversion**. That catches the mistakes units and spaces invite:
seconds added to frames, a local position passed where a world position belongs.

- **Conversions** go both ways and cost nothing: `meters(2.5)`, `float(distance)`. A distinct type converts to and from
  its base alone, in every form, the deliberate conversions included: `int(distance)` is an error (E0310), whose note
  writes the conversion through the base, `int(float(distance))`. A distinct type of a distinct type converts to and
  from the type it was defined over. A typed argument is of the base's type, or of a distinct type the chain reaches;
  nothing is wrapped for it, so a `float` value is not a `?float`. An argument with no type of its own takes the base
  as its type, as `meters(2.5)` does, and is never converted through it: an untyped constant, `none`, and an array or a
  map literal, and what waits for a type as they do
  ([03](03-scalars-and-operators.md#constants-that-wait-for-a-type), *pending user review, plans/007-boundary, AQ693*).
  So over `?float` a constant holds its value and `none` is empty; a constant the base can't hold is the error at the
  constant that giving it to the base is (E0304 for 300 over `int8`, E0305 for 2.5 over an integer type); one of a
  kind the base takes none of, an integer over an enum, is E0310. The deliberate conversions to a distinct type take a
  constant alike.
- **Operators** are the base type's, between two values of the distinct type, and give the distinct type:
  `meters + meters` is `meters`. An untyped constant adapts like beside any typed operand (`distance * 2.0`); a value of
  the base type does not, and mixing them is an error (E0301) with a conversion as its fix.
- **Its own operations** are its operators and the built-in functions that take values of one type and give that type:
  `min`, `max`, `clamp`, `abs`, `rotate_left`, `rotate_right`, and the wrapping, checked and saturating ones, on values
  of the distinct type (a count or a bound of it too), or one of it and an untyped constant. Everywhere else a rule
  names a type or a family, a distinct value takes a conversion: a condition's `bool` (E0401, fixed by `bool(flag)`), a
  range's integers (E0409), a shift's or a rotation's count beside a built-in integer (E0301), a library function's
  parameter (E0506). A distinct type is a type of its own, never one of its base's family.
- *Pending user review (plans/006-abstraction 02 R21):* **a distinct type of an interface** converts to and from it
  alone, `handle(item)` and `shape(held)`, at no cost, the held value unchanged. Its own methods satisfy any other
  interface, never the one it is defined over, which it reaches only by that conversion (E1301 otherwise,
  [13](13-interfaces.md#interface-values)).
- **Methods** may be defined on a distinct type, as on any type a script declares, none named like something the type
  keeps of its base (E0610, [06](06-structs-and-methods.md#methods)). A distinct struct has the base's fields but none
  of its methods.
- **A distinct array or fixed array** keeps its base's operators, `==` and `!=`, but none of its elements or methods:
  an index, a slice, a `for` and a method take a conversion to the base first, `row(cells)[1]`, which costs nothing
  (E0914, E0907, E0604, each with that conversion in its note). A distinct type defined over a written type,
  `distinct [3]int`, converts back through an alias of that type, as `reading` does through `maybe_float` below. A
  distinct string keeps its base's operations: its slices, its methods, `for` and its text form, a slice and `+`
  giving the distinct type.
- `position :: distinct vec3` keeps the vector operators, swizzles and constructors. Its components and swizzles have
  the base's types: of a `color :: distinct vec4`, `tint.rgb` is a `vec3` and `tint.r` a `float`. A distinct type over
  any type of [15](15-vectors-and-matrices.md) keeps every form of its construction under its own name, giving the
  distinct type. An operator's row takes each operand as the row's type or a distinct type over it. Two operands of one
  row type must be of one type, or it is an error (E0301). A scalar operand is the component's type. The result is the
  type of the operand whose row type the result's is:

  | Written | Its row | Result |
  |---|---|---|
  | `tint * 2.0`, `tint * f` with `f float` | `vec4 * float` | `color` |
  | `tint + tint` | `vec4 + vec4` | `color` |
  | `tint + vec4(0.5)` | `vec4 + vec4`, of two types | E0301 |
  | `-tint`, `tint == tint` | `-vec4`, `vec4 == vec4` | `color`, `bool` |
  | `m * p` with `p position` | `mat3 * vec3` | `position` |
  | `turn * p` with `turn quat` | `quat * vec3` | `position` |
  | `spin * spin` with `spin :: distinct quat` | `quat * quat` | `spin` |
  | `spin * quat{}` | `quat * quat`, of two types | E0301 |
- The right side of `distinct` must be a type (E1602).

```pyco
meters :: distinct float
seconds :: distinct float
tile_index :: int

seconds.milliseconds :: function() float {
    return float(this) * 1000.0
}

speed :: function(distance meters, time seconds) float {
    return float(distance) / float(time)
}

main :: function() (float, meters, int, float) {
    run := meters(100.0)
    run += meters(10.0)
    first := tile_index(3)
    return speed(run, seconds(10.0)), run * 2.0, first + 1, seconds(0.25).milliseconds()
}
# expect: 11.0, meters(220.0), 4, 250.0
```

```pyco
color :: distinct vec4

main :: function() (vec3, float, color) {
    tint := color(vec4(0.25, 0.5, 0.75, 1.0))
    return tint.rgb, tint.a, tint * 2.0
}
# expect: vec3(0.25, 0.5, 0.75), 1.0, color(vec4(0.5, 1.0, 1.5, 2.0))
```

```pyco
meters :: distinct float
seconds :: distinct float

main :: function() float {
    total := meters(1.0) + seconds(1.0)   # expect error E0301 at "meters(1.0) + seconds(1.0)"
    return 0.0
}
```

```pyco
reading :: distinct ?float
maybe_float :: ?float

main :: function() (float, float) {
    present := reading(2.5)
    missing := reading(none)
    return maybe_float(present) ?? 0.0, maybe_float(missing) ?? -1.0
}
# expect: 2.5, -1.0
```

```pyco
small :: distinct int8

main :: function() small {
    return small(300)   # expect error E0304 at "300"
}
```

```pyco
reading :: distinct ?float

main :: function() float {
    level := 2.5
    sample := reading(level)   # expect error E0310 at "reading(level)"
    return 0.0
}
```

```pyco
first_type :: second_type   # expect error E1601 at "first_type"
second_type :: first_type

main :: function() int {
    return 1
}
```

```pyco
half :: distinct 0.5   # expect error E1602 at "0.5"

main :: function() int {
    return 1
}
```

```pyco
checksum :: function(value byte) int {   # expect error E0315 at "byte"
    return 0
}

main :: function() int {
    return checksum(1)
}
```
