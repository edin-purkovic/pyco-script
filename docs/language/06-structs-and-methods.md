# 06 Structs and methods

A struct is a named group of fields. Like every type in Pyco Script it is a value: assigning one, passing it or
returning it gives the receiver its own copy ([11](11-values-and-references.md)). Methods are functions attached to a
type, reached through a value of it, and they read the value's fields through `this`.

## Struct definitions

```grammar
struct_definition = type_name [ type_parameters ] "::" "struct" "{" [ field { "," field } [ "," ] ] "}" .
field             = annotations name type [ "=" expression ] .
```

`player :: struct { name string, health int = 100, position vec3 }` defines a struct type at the module level. Its
name is in snake_case, like every type's.

- **Fields** are each a name and a type, separated by commas. The braces of a definition are like a literal's: line
  endings inside them are whitespace ([01](01-lexical.md#how-statements-end)), so a definition over several lines puts a
  comma after each field. A trailing comma is allowed, in this list as in every comma-separated list.
- Two fields of one struct with the same name are an error (E0601).
- **A field's default** follows `=` and is a constant expression of the field's type
  ([18](18-compile-time-evaluation.md#constant-expressions)), so it may call a script function, which runs when the
  program is compiled. A field without one takes its type's default value.
- **Defaults and constants are resolved together.** A literal, and `T{}`, take the default of every field they leave
  out, so they depend on those defaults, and a default depends on what its expression names. A cycle through field
  defaults and constants, with or without a constant in it, is an error (E0210), reported once at the first member of
  the cycle in program order, a constant's name or a field's, with a label on each other member: `a :: struct { b
  b_type = b_type{} }` beside `b_type :: struct { x int = a{}.b.x }` is a cycle of the two defaults alone. A default of
  a struct that contains itself (E0603, below) is in error with its struct, and reported no further.
- **A struct may not contain itself by value**, directly or through an optional (`?node`), a fixed array (`[4]node`) or
  a result (`node or problem`), because its size would be infinite (E0603). It is reported once for each cycle of
  structs that contain one another, at the first field in program order that is on the cycle, with a label at each other
  struct's field in it, so `a :: struct { b b_type }` beside `b_type :: struct { a a }` is one error. `[]node` and
  `[string: node]` hold their elements elsewhere and are allowed.
- **A struct may hold an array of itself**: `node :: struct { value int, children []node }` is a tree, and so is a
  cycle of structs or enums closed through an array (`a :: struct { bs []b }` with `b :: struct { as_well []a }`),
  through an optional of one (`?[]node`, `[]?node`), a fixed array of one, a result, or an alias or a distinct type over
  the array. The array is one word wherever it stands, its elements elsewhere, so the struct's size and its nesting
  depth ([99](#struct-definitions), E9918) count the array as one level whatever its element, and the default `node{}`
  is finite: its array is empty. A tree's copy is O(1) ([11](11-values-and-references.md)), its release, its `==` and
  its text form walk its elements, and a tree of any depth is released without recursion.
- **Layout.** A struct's fields are laid out as C lays out a struct of the same fields: in declaration order, each at
  its type's alignment, with the size rounded up to the largest alignment, and a struct of no fields one byte, as in
  C++. A host can therefore declare the same struct
  in C++ and share memory with a script, when its fields are scalars, vectors, matrices, and structs made of these
  ([15](15-vectors-and-matrices.md) gives the vector and matrix layouts). How strings, arrays, maps, optionals, enums
  and interface values look to a host is in [20](20-the-host.md#host-layouts).

```pyco
player :: struct {
    name string = "nobody",
    health int = 100,
    position vec3,
}

main :: function() (string, int, float) {
    ana := player { .name = "ana" }
    ana.position.y = 2.0
    nobody := player{}
    return ana.name, nobody.health, ana.position.y
}
# expect: "ana", 100, 2.0
```

```pyco
point :: struct { x int, x int }   # expect error E0601 at "x" (2)

main :: function() int {
    return 1
}
```

```pyco
roll :: function() int {
    return 4
}

dice :: struct { seed int = roll() }

main :: function() int {
    return dice{}.seed
}
# expect: 4
```

```pyco
node :: struct { value int, next ?node }   # expect error E0603 at "?node"

main :: function() int {
    return 1
}
```

```pyco
first_part :: struct { other second_part }   # expect error E0603 at "second_part"
second_part :: struct { back first_part }

main :: function() int {
    return 1
}
```

```pyco
node :: struct { value int, children []node }

depth :: function(tree node) int {
    deepest := 0
    for child in tree.children {
        below := depth(child)
        if below > deepest {
            deepest = below
        }
    }
    return deepest + 1
}

main :: function() int {
    tree := node{ .value = 1 }
    tree.children.push(node{ .value = 2 })
    tree.children[0].children.push(node{ .value = 3 })
    tree.children.push(node{ .value = 4 })
    return depth(tree) * 100 + tree.children[0].children[0].value * 10 + tree.children.length()
}
# expect: 332
```

```pyco
outer :: struct { inner inner_part = inner_part{} }   # expect error E0210 at "inner"
inner_part :: struct { count int = outer{}.inner.count }

main :: function() int {
    return 1
}
```

## Default values

**`T{}` is the default value of every type `T`**, a struct or not, but an interface and a type that holds one:

| Type | `T{}` |
|---|---|
| A struct | Every field at its default, or at its type's default where it has none |
| Integers, floats | `0`, `0.0` |
| `bool`, `string` | `false`, `""` |
| `?T` | `none` ([08](08-optionals-and-results.md#optionals)) |
| `T or E` | `ok` of `T{}`, each success value at its type's default ([08](08-optionals-and-results.md#results)) |
| `[]T`, `[K: V]` | Empty ([09](09-arrays-and-maps.md)) |
| `[N]T` | `N` elements, each `T{}` |
| An enum | Its first case, each payload field at its type's default ([07](07-enums-and-match.md)) |
| `vec2`, `vec3`, `vec4` and the integer vectors | Every component zero |
| `quat`, `mat3`, `mat4` | The identity ([15](15-vectors-and-matrices.md)) |
| An interface, or a type that holds one by value | None (E0615) |

The default value is always a valid value of its type, which is why a quaternion's is the identity, not zero. Generic
code relies on it ([14](14-generics.md)): `total := T{}` works for every `T` that has one.

```pyco
main :: function() (form, form) {
    late := form { .tries = 2 }
    return form{}, late
}

form :: struct { answer score or problem, tries int = 1 }

score :: struct { points int = 10, level int }

problem :: enum { missing, late(days int) }
# expect: form { .answer = ok(score { .points = 10, .level = 0 }), .tries = 1 }, form { .answer = ok(score { .points = 10, .level = 0 }), .tries = 2 }
```

*Pending user review (plans/006-abstraction 02 R10):* **an interface has no default value** ([13](13-interfaces.md)):
no value of it exists until one converts to it. Nor has a type that holds one by value: a struct with a field of it and
no default of its own, which a field of an interface type can't have, since no constant holds an interface value
(E1803); a fixed array of it; an enum whose first case's payload holds one; a result whose success value does; and a
distinct type of any of these. `T{}` of such a type, a struct literal that leaves such a field out, and `[N]T{}` are
E0615, its note naming the field that has none. `[]T`, `[K: T]` and `?T` keep their defaults, empty and `none`, so a
value of an interface type can always wait in one of those.

```pyco
sized :: interface {
    size :: function() int,
}

line :: struct { length int }

line.size :: function() int {
    return this.length
}

holder :: struct { item sized, tag int }

main :: function() int {
    given := holder { .item = line { .length = 3 }, .tag = 1 }
    blank := holder { .tag = 2 }   # expect error E0615 at "holder { .tag = 2 }"
    return given.item.size() + blank.tag
}
```

```pyco
main :: function() (int, float, bool, string, ?int, int) {
    blank := string{}
    return int{}, float{}, bool{}, string{}, ?int{}, blank.length()
}
# expect: 0, 0.0, false, "", none, 0
```

**A type is not a value.** The old engine's scripting language wrote `p := point` for a new point and `items := []int`
for an empty array; in Pyco Script a type name where a value is expected is an error (E0607) whose fix appends `{}`.

```pyco
point :: struct { x int, y int }

main :: function() point {
    spot := point   # expect error E0607 at "point"
    return spot
}
```

```pyco
main :: function() int {
    items := []int   # expect error E0607 at "[]int"
    return items.length()
}
```

## Struct literals

```grammar
struct_literal = type "{" [ field_value { "," field_value } [ "," ] ] "}" .
field_value    = "." name "=" expression .
```

`point { .x = 1, .y = 2 }` is a value of the struct `point`. Each field is named with a leading `.`, in any order, and
a field not named takes its default, so `point{}` is the default value.

- A field the struct does not have is an error (E0604), with a note naming the nearest field.
- A field named twice is an error (E0605).
- A field written without its `.` (`point { x = 1 }`), or a value with no field name at all (`point { 1, 2 }`), is an
  error (E0606) whose fix adds the names. User structs have no positional literals; vectors have constructors
  ([15](15-vectors-and-matrices.md)).
- In the header of an `if`, `while`, `for` or `match`, `name {` opens the body ([01](01-lexical.md#how-statements-end)),
  so a struct literal there is written in parentheses; without them it is an error (E0612) whose fix adds them.
- A literal whose field values are all constant is a constant expression, so `ORIGIN :: point{}` is a constant.

```pyco
point :: struct { x int, y int }

ORIGIN :: point{}

main :: function() (point, bool) {
    spot := point { .y = 2 }
    return spot, spot == ORIGIN
}
# expect: point { .x = 0, .y = 2 }, false
```

```pyco
point :: struct { x int, y int }

main :: function() point {
    return point { .x = 1, .x = 2 }   # expect error E0605 at ".x" (2)
}
```

```pyco
point :: struct { x int, y int }

main :: function() point {
    return point { x = 1 }   # expect error E0606 at "x = 1"
}
```

```pyco
point :: struct { x int, y int }

main :: function() int {
    spot := point{}
    if spot == point { .x = 1 } {   # expect error E0612 at "point { .x = 1 }"
        return 1
    }
    return 0
}
```

## Fields

`value.field` reads a field, of any value: a variable, a returned value, an element. A field of a variable, or of a
field or element of one, can be assigned, and so can a field of a field to any depth: `player.position.x = 100.0`.

- A field the type does not have is an error (E0604), with the nearest field named.
- Writing a field of a constant is the constant error (E0204); a field of a parameter, the parameter's (E0507, E0512).
  Each is reported at the variable's name, as a write of the whole variable is, since the variable is what can't be
  written.

```pyco
point :: struct { x int, y int }

main :: function() int {
    spot := point{}
    return spot.z   # expect error E0604 at "z"
}
```

```pyco
point :: struct { x int, y int }

ORIGIN :: point{}

main :: function() int {
    ORIGIN.x = 1   # expect error E0204 at "ORIGIN"
    return ORIGIN.x
}
```

## Methods

```grammar
method_definition  = type_name [ type_parameters ] "." name "::" [ "mutable" ] [ "async" ] function_signature block .
function_signature = "function" parameters [ results ] .
```

`counter.next :: function() int { ... }` defines a method of the type `counter`. A method is called through a value of
its type, `ticks.next()`, and inside it that value is `this`.

- **`this` is a reference to the value the method was called on**, never a copy, except in an async method
  ([23](23-coroutines.md#async-methods)). In a plain method it is read-only:
  assigning a field of `this` is an error (E0608) whose fix makes the method `mutable function`.
- **A `mutable function` may change `this`.** `counter.advance :: mutable function() { ... }`. Modifiers of a function
  stand before the word `function`, `async` among them, which makes a method a coroutine
  ([23](23-coroutines.md#async-methods)): `door.swing :: mutable async function()`.
- **A mutable method's receiver must be assignable**: a local, a `&mutable` parameter, or a field or element of one. A
  `&` or by-value parameter, a constant, a loop variable or a temporary is an error (E0609), and so is `this` in a plain
  method, which is read-only (`this.advance()` there is E0609). The receiver is not marked
  at the call: `ticks.advance()`, like `items.push(x)`, already names what changes. (A `&mutable` argument of a free
  function is still marked, [05](05-functions.md#parameters).)
- **Fields are reached only through `this.`.** A bare name is never a field. When a bare name that nothing declares
  matches a field of `this`, the undefined-name error (E0202) notes "did you mean `this.value`?": the old engine's
  scripting language turned such a name into a new local, which then quietly went unused.
- **A local never takes a member's name.** Inside a method, a `:=` declaration of a name that is a field or method of
  `this`'s type, in a multiple declaration or an `if` binding as well, is an error (E0614) whose fix writes
  `this.name = ...`: the old engine's scripting language made such a name a local, which the rest of the method then
  read where the field was meant. A parameter may share a field's name (`this.value = value`), because a parameter can't
  be assigned.
- **One namespace for members.** A type's fields and methods share their names: a method named like a field, or two
  methods with one name, is an error (E0610). So is a distinct type's method named like something the type keeps of its
  base ([16](16-type-definitions.md#distinct-types)): a struct's field, an enum's case, one of a string's own methods,
  or a component, a swizzle or a column of a vector, a `quat` or a matrix.
- **Methods belong to their type.** A method is defined in the module that defines its type
  ([17](17-modules.md#modules-together)), on a type a script declares: a struct, an enum ([07](07-enums-and-match.md)),
  a distinct type ([16](16-type-definitions.md)) or a generic type ([14](14-generics.md)). Defining one on a built-in
  type, or on a name that is not a type, is an error (E0611).
- A method calls another as `this.other()`, and calls chain: `first.add(second).scale(2)`.
- `this` outside a method is an error (E0613).
- Functions attached to a type without a value (`vec3.zero()`) are not in this version; a plain function does that.

```pyco
counter :: struct { value int, step int = 1 }

counter.next :: function() int {
    return this.value + this.step
}

counter.advance :: mutable function() {
    this.value = this.next()
}

counter.set :: mutable function(value int) {
    this.value = value
}

main :: function() int {
    ticks := counter { .step = 2 }
    ticks.set(10)
    ticks.advance()
    ticks.advance()
    return ticks.value
}
# expect: 14
```

```pyco
counter :: struct { value int }

counter.reset :: function() {
    this.value = 0   # expect error E0608 at "this.value"
}

main :: function() int {
    ticks := counter{}
    ticks.reset()
    return ticks.value
}
```

```pyco
counter :: struct { value int }

counter.advance :: mutable function() {
    this.value += 1
}

run :: function(ticks counter) int {
    ticks.advance()   # expect error E0609 at "ticks"
    return ticks.value
}

main :: function() int {
    return run(counter{})
}
```

```pyco
counter :: struct { value int }

counter.reset :: mutable function() {
    value = 0   # expect error E0202 at "value"
}

main :: function() int {
    ticks := counter{}
    ticks.reset()
    return ticks.value
}
```

```pyco
counter :: struct { value int }

counter.reset :: mutable function() {
    value := 0   # expect error E0614 at "value"
    this.value = value
}

main :: function() int {
    ticks := counter{}
    ticks.reset()
    return ticks.value
}
```

```pyco
counter :: struct { value int }

counter.value :: function() int {   # expect error E0610 at "value"
    return 1
}

main :: function() int {
    return counter{}.value
}
```

```pyco
name :: distinct string

name.initials :: function() string {
    return this.trim()[0 ..< 1]
}

name.length :: function() int {   # expect error E0610 at "length"
    return 1
}

main :: function() string {
    return name("ana").initials()
}
```

```pyco
int.doubled :: function() int {   # expect error E0611 at "int"
    return 2
}

main :: function() int {
    return 1
}
```

```pyco
half :: function() int {
    return this.value   # expect error E0613 at "this"
}

main :: function() int {
    return half()
}
```
