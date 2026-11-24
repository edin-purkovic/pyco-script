# 13 Interfaces

An interface names a set of methods. Any type that has those methods satisfies it, without saying so, and a value of
the interface type can hold a value of any such type and call its methods: dynamic dispatch, for collections of mixed
types and for code that must not know the concrete type.

## Interface definitions

```grammar
interface_definition = type_name "::" "interface" "{" member { "," member } [ "," ] "}" .
member               = annotations name "::" [ "mutable" ] function_signature .
```

`shape :: interface { area :: function() float, grow :: mutable function(factor float) }` defines an interface. Each
member is a method signature, written as a method is defined ([06](06-structs-and-methods.md#methods)), with
`mutable` where the method may change its value. The members are separated by commas, and the braces are a literal's.
A member can't be async in this version (E2312, [23](23-coroutines.md#not-in-this-version)).

- Two members with one name are an error (E1302).
- An interface has no fields: a member that is not a method is an error (E1303).

## Satisfying an interface

A type satisfies an interface when it has, for every member, a method with the same name and an identical signature: the
same parameter types and modes, the same results, and `mutable` exactly where the member has it. Nothing declares it. It
is checked where a value converts to the interface (an assignment, an argument, an element of a container of the
interface type, a returned value), and a type that does not satisfy it is an error there (E1301), naming the member that
is missing or different. *Pending user review (plans/006-abstraction 02 R16):* a built-in type's methods are methods
too, so a `string` and a `[]int` satisfy `sized :: interface { length :: function() int }`; their signatures are
[09](09-arrays-and-maps.md#operations)'s and [10](10-strings.md)'s, an index or a count of any integer type meeting
whichever one the member writes, and `contains`, `index_of`, `sort` and `sort_by` satisfying only where their elements
or keys have what they need. *Pending user review (plans/006-abstraction 02 R19):* a value converts to an interface
wherever a `T` converts to a `?T` ([08](08-optionals-and-results.md)), and nowhere else: a definition with a written
type, an assignment, an argument, a returned value, a literal's field and element, a map's value, `push` and `insert`, a
default, the right side of `??`, and an `if` or a `match` expression's arms where the expected type reaches them. A
`square` given for a `?shape` or a `shape or E` converts and then wraps. A `[]square` is not a `[]shape` (E0506): its
elements convert one by one.

## Interface values

A value of an interface type holds one value of a type that satisfies it, together with that type's methods.

- **Calling a member** calls the held value's method: `item.area()`. A `mutable` member needs an assignable interface
  value ([06](06-structs-and-methods.md#methods)), and changes the value it holds.
- **Copying is O(1).** The held value lives in counted, shared storage, copied only when one copy changes it, like an
  array's ([11](11-values-and-references.md#value-semantics)).
- **Converting a value to an interface allocates** that storage. Interfaces suit collections of mixed types and code
  that must not know the type; in hot paths, generics resolve the same calls at compile time with no allocation and no
  dispatch ([14](14-generics.md)).
- Interface values have no `==` (E0302) and no text form (E1004), and neither has a value that holds one, which the
  note names; an optional of one still asks `maybe == none`. *Pending user review (plans/006-abstraction 02 R20):* the
  rule reaches through what a value holds.
- *Pending user review (plans/006-abstraction 02 R10):* an interface has no default value, and no constant holds an
  interface value (E1803), a field's default included, so a struct with a field of an interface type has no default
  ([06](06-structs-and-methods.md#default-values), E0615): a literal gives that field.
- *Pending user review (plans/006-abstraction 02 R21):* a distinct type of an interface, `handle :: distinct shape`,
  converts to its base by its conversion alone, `shape(held)`, at no cost; its own methods never satisfy the interface
  it is defined over, so a `handle` given where a `shape` is expected is E1301, its note that conversion. Toward any
  other interface its own methods satisfy, it converts as any type does ([16](16-type-definitions.md)).
- The old engine's scripting language's mixed collections are `[]shape`, holding values of different types.
- Recovering the concrete type of an interface value, an interface that every type satisfies, and interfaces built
  from other interfaces are not in this version.

```pyco
shape :: interface {
    area :: function() float,
    grow :: mutable function(factor float),
}

square :: struct { side float }

square.area :: function() float {
    return this.side * this.side
}

square.grow :: mutable function(factor float) {
    this.side *= factor
}

circle :: struct { radius float }

circle.area :: function() float {
    return 3.0 * this.radius * this.radius
}

circle.grow :: mutable function(factor float) {
    this.radius *= factor
}

total_area :: function(&shapes []shape) float {
    total := 0.0
    for item in shapes {
        total += item.area()
    }
    return total
}

main :: function() float {
    shapes := []shape{}
    shapes.push(square { .side = 2.0 })
    shapes.push(circle { .radius = 1.0 })
    for &mutable item in shapes {
        item.grow(2.0)
    }
    return total_area(shapes)
}
# expect: 28.0
```

```pyco
shape :: interface {
    area :: function() float,
    grow :: mutable function(factor float),
}

triangle :: struct { base float, height float }

triangle.area :: function() float {
    return 0.5 * this.base * this.height
}

main :: function() int {
    shapes := []shape{}
    shapes.push(triangle{})   # expect error E1301 at "triangle{}"
    return shapes.length()
}
```

```pyco
shape :: interface {
    area :: function() float,
    area :: function() int,   # expect error E1302 at "area"
}

main :: function() int {
    return 1
}
```

```pyco
shape :: interface {
    side float,   # expect error E1303 at "side float"
}

main :: function() int {
    return 1
}
```

```pyco
shape :: interface {
    area :: function() float,
}

same :: function(first shape, second shape) bool {
    return first == second   # expect error E0302 at "first == second"
}

main :: function() int {
    return 1
}
```
