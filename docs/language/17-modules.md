# 17 Modules

A program is made of modules. A module is a scope of definitions, written in one file or several; it uses another
module by importing it, and sees only what that module exports. Nothing runs when a module is imported, so a module is
a set of definitions and nothing more.

## Modules and files

- **A module is one or more files sharing one module scope.** A definition in any file of the module is visible in all
  of them, before or after its line, as order-independence already says for one file
  ([02](02-declarations-and-scopes.md#the-module-level)). Private means private to the module, not to the file.
- **A module's path comes from the host, not from the file.** No file names its own module. When a module imports
  `physics.queries`, the host's resolver ([20](20-the-host.md#host-modules)) turns the path into source text, so Pyco
  Script never assumes a file system, and an engine with packed assets resolves paths its own way.
- **A module path** is one or more names, joined by dots, each in snake_case (E0207 otherwise): `physics.queries`.
- **The standard resolver**, which the example runner and `pycoc` use and any host may adopt, maps a path to files
  below the program's root directory:
  - `a.b` is the file `a/b.pyco`, if it exists;
  - otherwise it is every `.pyco` file directly in the directory `a/b/`, which together are one module;
  - a path that is both a file and a directory of `.pyco` files is an error (E1703), and a path that is neither is an
    error (E1702);
  - a file belongs to one module: importing `gfx.texture`, the file `gfx/texture.pyco`, in a program that also imports
    `gfx` as the directory `gfx/` is an error (E1704).
  - a file of a directory imported on its own, `gfx.mesh` without `gfx`, is a module by itself, so the names it
    used from its sibling files are undefined there (E0202). The note says where the name is defined and what to
    import: "`scaled` is defined in gfx/scale.pyco, another file of the directory gfx/; import `gfx` to use the
    directory as one module".
- Moving a file renames its module, and that is all a rename takes.

```pyco
import gfx

main :: function() int {
    return gfx.load_texture(1) + gfx.load_mesh(2)
}
# file: gfx/texture.pyco
export load_texture :: function(id int) int {
    return id * 10
}
# file: gfx/mesh.pyco
export load_mesh :: function(id int) int {
    return scaled(id, 20)
}
# file: gfx/scale.pyco
scaled :: function(id int, factor int) int {
    return id * factor
}
# expect: 50
```

`scaled` is private to `gfx` and used in another of its files without an import.

```pyco
import gfx.mesh

main :: function() int {
    return mesh.load_mesh(2)
}
# file: gfx/mesh.pyco
export load_mesh :: function(id int) int {
    return scaled(id, 20)   # expect error E0202 at "scaled"
}
# file: gfx/scale.pyco
scaled :: function(id int, factor int) int {
    return id * factor
}
```

```pyco
import physics   # expect error E1702 at "physics"

main :: function() int {
    return 1
}
```

```pyco
import shapes   # expect error E1703 at "shapes"

main :: function() int {
    return shapes.unit()
}
# file: shapes.pyco
export unit :: function() int {
    return 1
}
# file: shapes/circle.pyco
export radius :: function() int {
    return 2
}
```

```pyco
import gfx
import gfx.texture   # expect error E1704 at "gfx.texture"

main :: function() int {
    return gfx.load() + texture.load()
}
# file: gfx/texture.pyco
export load :: function() int {
    return 1
}
```

## Imports

```grammar
import_declaration = "import" module_path ( [ "as" name ] | "{" name { "," name } [ "," ] "}" ) .
module_path        = name { "." name } .
```

- **Qualified.** `import physics.queries` binds the path's last name, `queries`, and the module's exports are reached
  through it: `queries.raycast(...)`. `import physics.queries as hits` binds `hits` instead.
- **Selective.** `import geometry { point, distance }` binds exactly the names listed, for use without the module's
  name. It works alike for types, functions, constants and events, and it does not bind `geometry`.
- A file may hold one import of each form for one module, so `import geometry` and `import geometry { point }` can stand
  together. A second import of the same form is an error (E1706), whose machine fix keeps what it binds:
  - one that binds nothing an earlier import of the module does not is removed;
  - one that lists names no earlier list has is removed, and those names are added to the first list;
  - one that binds the module under a name of its own is removed, and the first import's name is written at each use
    of its name. The shadowing ban keeps that correct, since nothing in the file can take the first import's name.

  An import with both `as` and a list of names is an error (E1714). It takes part in no comparison for E1706, since
  which form it keeps is what fixing it decides.
- **Imports come first** in a file, before any definition: an import after a definition is an error (E1701) whose
  machine fix moves it to the top. A reader finds a file's dependencies in one place.
- **Imports belong to their file.** They occupy a file scope between the module scope and the scopes of functions, so
  one file's import never reaches another file of the module. The names they bind obey the shadowing ban
  ([02](02-declarations-and-scopes.md#the-shadowing-ban)): a module name or a selectively imported name equal to a
  module-level definition anywhere in the module, to another import's name, or to a local in that file is an error
  (E0201), with both places labelled. The names reached through a qualified import (`queries.raycast`) occupy nothing.
- **A module's name is not a value or a type:** only what the module exports is reached through it. The name alone
  where a value or a type goes, or called, is an error (E1715), whose note says to reach an export, `shapes.name`.
- **Selective imports are checked at the import.** A name the module does not have, or does not export, is an error at
  that name (E1705), whose note says "exists but is not exported" when that is the case. A qualified name the module
  does not export or does not have, `shapes.scale`, is an error at its use (E1713), with the same note.
- `from shapes import area`, the spelling of other languages, is an error (E1707) whose machine fix writes
  `import shapes { area }`. `from` is not reserved: the diagnostic recognizes the line.
- **An unused import is a warning:** a qualified import whose name nothing in the file uses (W1701), and each
  selectively imported name that nothing uses (W1702), each with a machine fix that removes it (the whole line when it
  was the last name). There is no `_` exemption: an unused import is always removable.

```pyco
import geometry
import geometry { point }
import physics.queries as hits

main :: function() (float, int, geometry.point) {
    spot := point { .x = 3.0, .y = 4.0 }
    return geometry.length(spot), hits.count(), spot
}
# file: geometry.pyco
import math

export point :: struct { x float, y float }

export length :: function(of point) float {
    return math.sqrt(of.x * of.x + of.y * of.y)
}
# file: physics/queries.pyco
export count :: function() int {
    return 7
}
# expect: 5.0, 7, geometry.point { .x = 3.0, .y = 4.0 }
```

A value of a type from another module is written with its module's path ([10](10-strings.md#the-text-form-of-a-value)).

```pyco
import helpers
import math

main :: function() float {
    return helpers.root(math.sqrt(256.0))
}
# file: helpers.pyco
export root :: function(value float) float {
    return math.sqrt(value)   # expect error E0202 at "math"
}
```

`math` is imported in `main.pyco`, not in `helpers.pyco`.

```pyco
main :: function() int {
    return 1
}

import math   # expect error E1701 at "import math"
```

```pyco
import shapes { area }

area :: function() int {   # expect error E0201 at "area"
    return 0
}

main :: function() int {
    return area()
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
```

```pyco
import shapes { area, scale }   # expect error E1705 at "scale"

main :: function() int {
    return area(2, 3)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}

export doubled_area :: function(width int, height int) int {
    return scale(area(width, height))
}

scale :: function(value int) int {
    return value * 2
}
```

```pyco
import shapes

main :: function() int {
    return shapes.scale(3)   # expect error E1713 at "shapes.scale"
}
# file: shapes.pyco
export doubled :: function(value int) int {
    return scale(value)
}

scale :: function(value int) int {
    return value * 2
}
```

```pyco
import shapes

main :: function() int {
    return shapes   # expect error E1715 at "shapes"
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
```

```pyco
import shapes
import shapes   # expect error E1706 at "import shapes"

main :: function() int {
    return shapes.area(2, 3)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
```

The fix of this one adds `perimeter` to the first list, `import shapes { area, perimeter }`, and removes the second
import:

```pyco
import shapes { area }
import shapes { area, perimeter }   # expect error E1706 at "import shapes { area, perimeter }"

main :: function() int {
    return area(2, 3) + perimeter(2, 3)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}

export perimeter :: function(width int, height int) int {
    return 2 * (width + height)
}
```

```pyco
import shapes as forms { area }   # expect error E1714 at "as forms"

main :: function() int {
    return area(2, 3)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
```

```pyco
from shapes import area   # expect error E1707 at "from shapes import area"

main :: function() int {
    return area(2, 3)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
```

```pyco
import shapes   # expect warning W1701 at "shapes"
import scales { quarter, double }   # expect warning W1702 at "double"

main :: function() float {
    return quarter(16.0)
}
# file: shapes.pyco
export area :: function(width int, height int) int {
    return width * height
}
# file: scales.pyco
export quarter :: function(value float) float {
    return value / 4.0
}

export double :: function(value float) float {
    return value * 2.0
}
# expect: 4.0
```

## Export

```grammar
exported_definition = "export" definition .
```

- **`export` marks a module-level definition as public:** a function, a constant, a type of any kind (struct, enum,
  interface, alias, distinct type) and, one by one, methods: `export rectangle.area :: function() int { ... }`. Without
  it a definition is private to its module. A private definition that nothing in its module uses is W0203; an exported
  one is never reported, since other modules may use it.
- A method is private unless exported, like a function, so a type can keep helper methods to itself. Exporting a method
  of a private type is an error (E1708).
- **Fields and enum cases go with their type.** An exported struct's fields can all be read, written and named in a
  literal by any importer, and an exported enum's cases can all be built and matched. Fields can't be private in this
  version.
- **A private type in an exported definition's public face is an error** (E1709) whose machine fix exports the type.
  The public face is:
  - an exported function's or method's parameters and results;
  - an exported constant's type;
  - an exported struct's field types and an exported enum's case payloads;
  - an exported interface's member signatures;
  - an exported alias's right side and an exported distinct type's base;
  - an exported generic's constraints;
  - and anywhere inside these: `?size`, `[]size`, `[string: size]`, `stack[size]`, `function(size) int`, and *pending
    user review (AQ534)* `size or problem` and `span[size]`.

  Each would leak a value, or a requirement, of a type that an importer can't name.
- `export` before an import, or before a definition inside a function body, is an error (E1710).
- A module can't export what it imported: there is no re-export in this version. Several files make one module where
  one name should gather several parts.

```pyco
import shapes

main :: function() (int, shapes.kind) {
    box := shapes.rectangle { .width = 2, .height = 3 }
    return box.area(), shapes.kind.square
}
# file: shapes.pyco
export kind :: enum { square, round }

export rectangle :: struct { width int, height int }

export rectangle.area :: function() int {
    return this.width * this.height
}
# expect: 6, shapes.kind.square
```

```pyco
import shapes

main :: function() int {
    return shapes.measure(1)
}
# file: shapes.pyco
size :: struct { width int }

export measure :: function(of size) int {   # expect error E1709 at "size"
    return of.width
}
```

```pyco
import shapes

main :: function() shapes.outline {
    return shapes.outline.empty
}
# file: shapes.pyco
size :: struct { width int }

export outline :: enum { boxed(of size), empty }   # expect error E1709 at "size"
```

```pyco
import shapes

main :: function() int {
    items := []shapes.measured{}
    return items.length()
}
# file: shapes.pyco
size :: struct { width int }

export measured :: interface { measure :: function() ?size }   # expect error E1709 at "?size"
```

```pyco
helper :: struct { value int }

export helper.get :: function() int {   # expect error E1708 at "helper.get"
    return this.value
}

main :: function() int {
    return helper{}.get()
}
```

```pyco
main :: function() int {
    export LIMIT :: 3   # expect error E1710 at "export"
    return LIMIT
}
```

## Modules together

- **Methods live in their type's module.** A method is defined in the module that defines its type, in any of its
  files. Defining one on a type imported from another module is E0611, whose note says so.
- **An interface is satisfied with the methods visible where the value converts**
  ([13](13-interfaces.md#satisfying-an-interface)): all of a type's methods inside its own module, and only its exported
  methods anywhere else. When the method exists but is not exported, E1301's note says so.
- **An exported generic is instantiated once per program for each list of type arguments**, as if its definition were
  compiled with the program that uses it. The names in its body mean what they mean in its own module; nothing of an
  importer's reaches in. A constraint's methods are bound where the type arguments are given: a module may pass its
  own type, private methods included, to another module's generic, as it could pass a function value. The body is still
  checked once, against its constraints ([14](14-generics.md#constraints)). *Pending user review
  (plans/006-abstraction 03 R9):* a generic's constraints are part of its exported face, so a private interface as an
  exported generic's constraint is an error at the constraint (E1709), since a caller must name what it meets.

```pyco
import collections

score :: struct { points int }

score.weight :: function() int {
    return this.points * 2
}

main :: function() int {
    return collections.total_weight([score { .points = 1 }, score { .points = 4 }])
}
# file: collections.pyco
export weighted :: interface { weight :: function() int }

export total_weight :: function[T: weighted](items []T) int {
    total := 0
    for item in items {
        total += item.weight()
    }
    return total
}
# expect: 10
```

`score.weight` is private to `main`, and the generic calls it because `main` gave it `score`.

```pyco
import shapes { rectangle }

measurable :: interface { area :: function() int }

main :: function() int {
    box := rectangle { .width = 2, .height = 3 }
    items := []measurable{}
    items.push(box)   # expect error E1301 at "box"
    return 1
}
# file: shapes.pyco
export rectangle :: struct { width int, height int }

rectangle.area :: function() int {
    return this.width * this.height
}

export covered :: function(box rectangle) int {
    return box.area()
}
```

```pyco
import shapes { rectangle }

rectangle.double :: function() int {   # expect error E0611 at "rectangle.double"
    return this.width * 2
}

main :: function() int {
    return 1
}
# file: shapes.pyco
export rectangle :: struct { width int, height int }
```

## The import graph

- **Nothing runs when a module is imported.** There is no module initialization: a module holds no state
  ([02](02-declarations-and-scopes.md#the-module-level)), and its constants are computed when it is compiled
  ([18](18-compile-time-evaluation.md)). The order in which modules are compiled can't be observed, so it is not
  specified.
- **The import graph must be acyclic.** A cycle is an error (E1711), reported once: at the import that closes it in the
  first of its modules in path order, with a label on each other import in the cycle. A module that imports itself is a
  cycle of one. Keeping modules layered lets each be compiled before the modules that import it.
- **`math` and `strings` are built-in modules,** in every program: [21](21-math.md) and [22](22-strings.md). Their paths
  are reserved, and a script module with one of them, or with a host module's path, is an error at the import (E1712).
  *Pending user review (plans/007-boundary 01):* a host module never has one of them, since the host is refused it
  when it registers the module ([20](20-the-host.md#what-the-host-api-refuses)).

```pyco
import first

main :: function() int {
    return first.one()
}
# file: first.pyco
import second   # expect error E1711 at "second"

export one :: function() int {
    return second.two() - 1
}
# file: second.pyco
import first

export two :: function() int {
    return first.one() + 1
}
```

```pyco
import math   # expect error E1712 at "math"

main :: function() float {
    return math.sqrt(4.0)
}
# file: math.pyco
export sqrt :: function(value float) float {
    return value
}
```
