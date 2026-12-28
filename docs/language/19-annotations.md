# 19 Annotations

An annotation attaches data to a declaration for the host to read: a range an editor's slider keeps to, a field that
an inspector shows, a function that a host calls when something happens. Pyco Script knows no annotation of its own. The
host registers each one with typed parameters and the declarations it may stand on, the compiler checks every use
against that registration, and the host reads the resolved arguments back. What an annotation means is the host's
business.

## Writing an annotation

```grammar
annotations          = { annotation } .
annotation           = "@" annotation_name [ "(" annotation_arguments ")" ] .
annotation_name      = name | keyword .
annotation_arguments = annotation_argument { "," annotation_argument } [ "," ] .
annotation_argument  = [ name "=" ] expression .
```

- `@name`, or `@name(arguments)`: `@test_range(0.0, 20.0)`, `@test_note(text = "shown in the inspector")`.
- **Positional arguments come first, then named ones** written `name = value`, the spelling calls reserve for named
  arguments ([05](05-functions.md#calls)), so the two would agree if calls ever gain them. A positional argument after
  a named one is an error (E1904).
- `@name()` with nothing in the parentheses is a second spelling of `@name`, and is an error (E1903) whose machine fix
  removes them.
- The name is a word in snake_case, and may be a keyword, since the `@` marks it. So `@export` is an annotation a host
  may register, and the `export` that makes a definition public ([17](17-modules.md#export)) means nothing there.
  Anywhere else a keyword is still not a name (E0119).

## Where annotations go

- **Above or before a definition** at the module level: a function, a method, a constant, a struct, an enum, an
  interface or a type definition. An annotation on the lines directly above a definition, or before it on its line,
  belongs to it. The line end after an annotation is whitespace and ends nothing
  ([01](01-lexical.md#how-statements-end)).
- **Before a field, an enum case, a parameter or an interface member**, inside the braces or parentheses, on the same
  line or the line above. A field of a case's payload ([07](07-enums-and-match.md#enum-definitions)) takes them as a
  struct's does, and so does a parameter of an interface's member (*pending user review, plans/007-boundary 05*).
- **Nowhere else:** an annotation on a local declaration, a statement or an import, or one with no declaration after
  it, is an error (E1910). Locals and statements hold nothing a host could act on, and neither does a type, a result, a
  type parameter or an inline function's parameter, which no host can read. Annotations on a whole module are not in
  this version.
- **Documentation comes first.** A declaration's documentation ([01](01-lexical.md#comments)) is the comment run
  directly above its first annotation.
- **Several annotations** stack, each on its own line or side by side, and their order is kept. The same annotation
  twice on one declaration is an error (E1909) unless the host registered it as repeatable.

```pyco
import test

# The state of one mover.
@test_note(text = "shown in the inspector")
mover :: struct {
    @test_range(0.0, 20.0) speed float = 5.0,
    @test_note
    heading float,
}

@test_level(test.level.high)
@test_note @test_note(text = "test_note is registered as repeatable")
step :: function(@test_range(0.0, 1.0) amount float) float {
    return amount * 2.0
}

main :: function() float {
    return step(mover{}.speed / 10.0)
}
# expect: 1.0
```

```pyco
main :: function() int {
    @test_note value := 1   # expect error E1910 at "@test_note"
    return value
}
```

```pyco
step :: function(@test_range(0.0, 1.0) @test_range(0.0, 2.0) amount float) float {   # expect error E1909 at "@test_range" (2)
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
mover :: struct {
    @export speed float,   # expect error E1901 at "@export"
}

main :: function() float {
    return mover{}.speed
}
```

## Registration

The host registers each annotation before it compiles a program ([20](20-the-host.md#reflection)), with:

- its name;
- its parameters, each a name, a type and, if it has one, a default;
- the kinds of declaration it may stand on: function, method, constant, struct, enum, enum case, interface, interface
  member, type definition, field, parameter;
- whether it is repeatable.

A parameter's type is one of the universe's or of the host's, and its default is a value of that type, in which an
array or a map is empty (*pending user review, plans/007-boundary 05*).

Annotation names are one namespace for the whole program. They need no import, and they don't occupy names of the
module scope: `@` marks them. A host with several subsystems prefixes their annotations (`@physics_layer`,
`@editor_range`); qualified names (`@physics.layer`) could be added later without breaking any program.

## Checking

Each use is checked against its registration, and each of these is an error, at the annotation or at the argument:

- a name the host has not registered (E1901), with a manual fix to the nearest registered name when one is close: at
  most a third of its letters differ, two exchanged counting as one, and no other name is as near
  (*pending user review, plans/007-boundary 05*);
- a declaration the annotation is not registered for (E1902), whose note lists the ones it is;
- a parameter that has no default and no argument (E1905);
- a named argument the annotation does not have (E1906);
- a parameter given twice, by position and by name or by name twice (E1907);
- more positional arguments than the annotation has parameters (E1908);
- an argument of the wrong type (E0506), and one that is not a constant expression (E0209).

```pyco
mover :: struct {
    @inspect speed float,   # expect error E1901 at "@inspect"
}

main :: function() float {
    return mover{}.speed
}
```

```pyco
import test

@test_level(test.level.low)   # expect error E1902 at "@test_level"
mover :: struct { speed float }

main :: function() float {
    return mover{}.speed
}
```

```pyco
@test_note()   # expect error E1903 at "()"
main :: function() int {
    return 1
}
```

```pyco
step :: function(@test_range(low = 0.0, 1.0) amount float) float {   # expect error E1904 at "1.0"
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
step :: function(@test_range(0.0) amount float) float {   # expect error E1905 at "@test_range(0.0)"
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
@test_note(title = "speed")   # expect error E1906 at "title"
main :: function() int {
    return 1
}
```

```pyco
step :: function(@test_range(0.0, high = 1.0, low = 0.5) amount float) float {   # expect error E1907 at "low"
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
step :: function(@test_range(0.0, 1.0, 2.0) amount float) float {   # expect error E1908 at "2.0"
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
step :: function(@test_range("low", 1.0) amount float) float {   # expect error E0506 at '"low"'
    return amount
}

main :: function() float {
    return step(0.5)
}
```

```pyco
scale :: function(limit float, @test_range(0.0, limit) amount float) float {   # expect error E0209 at "limit" (2)
    return amount * limit
}

main :: function() float {
    return scale(2.0, 0.5)
}
```

## Arguments

- **An argument is a constant expression** ([18](18-compile-time-evaluation.md#constant-expressions)) of its parameter's
  type, written as it would be anywhere else, so it may call script functions. Untyped constants adapt to the
  parameter's type, as in a call ([05](05-functions.md#calls)).
- **An annotation is its definition's,** whatever a call or an instance gives it, so an argument that names a
  parameter or a type parameter of the definition is no constant (E0209). And no declaration depends on its own
  annotations: `@test_range(0.0, LIMIT)` may stand on `LIMIT`, and a field's on the default of the struct it is in
  (*pending user review, plans/007-boundary 05*).
- **An argument is a use** of what it names, as an expression in the definition's body is
  ([02](02-declarations-and-scopes.md#unused-declarations)): an import that an annotation alone needs is used. An
  annotation makes its own definition no more used than it was, but for one that marks an entry point
  ([20](20-the-host.md#entry-points)).
- **Parameter types** are what a constant can hold ([18](18-compile-time-evaluation.md#what-a-constant-can-hold)), maps
  excepted, drawn from the universe and from host modules: the host registers its annotations before it has compiled
  anything, so no parameter has a type of the script's.
- **An enum value is written with its type's name**, which must be visible in the file: `@test_level(test.level.high)`
  after `import test`, or `@test_level(level.high)` after `import test { level }`. The leading-dot form is for patterns
  only ([07](07-enums-and-match.md#enum-definitions)), here as everywhere.

```pyco
import test

@test_level(.high)   # expect error E0702 at ".high"
step :: function() int {
    return 1
}

main :: function() int {
    return step()
}
```

## Reflection

For each annotated declaration, the host reads ([20](20-the-host.md#reflection)):

- the annotation's name;
- its arguments, resolved to typed constant values, in parameter order, with each default filled in where no argument
  was given;
- the declaration it stands on, and its source range.

Two compilations of the same source give the same reflected values, in the same order. An instance of a generic
([14](14-generics.md)) carries what its generic does.
