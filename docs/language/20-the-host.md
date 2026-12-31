# 20 The host

A script runs inside a host: an engine, an editor, a tool. The language has no engine in it. It knows no nodes, frames,
hooks, signals or scenes. A host appears to a script only as host modules, which the script imports like any other. Its
entry points are ordinary functions. Its batches are ordinary functions that the host runs over its own memory. A
script's state is an ordinary struct that the host allocates. Every rule below says what the host provides and what
the compiler or the VM checks.

## Host modules

- **A host declares modules** (`scene`, `physics`, `audio`, ...) holding types, functions, properties, constants,
  payload-less enums and events, and registers them before it compiles a program. A script imports them exactly as it
  imports a script module ([17](17-modules.md#imports)), under the same rules: qualified or selective, unused imports
  warned about, names under the shadowing ban.
- A host module and a script module with the same path is an error at the import (E1712). *Pending user review
  (plans/007-boundary 01):* a host module named `math` or `strings` is refused when the host registers it
  ([below](#what-the-host-api-refuses)), so no import meets one.
- **The host's resolver** is how a program's script modules are found: the host maps each imported path to source text,
  and the standard resolver ([17](17-modules.md#modules-and-files)) is one such mapping.
- The examples use the runner's test host, whose one module `test` is listed in the
  [README](README.md#the-runners-test-host).

### What the host API refuses

A host's declarations are checked when it registers them, before any program is compiled, so a bad one is the host's
error, never a script's. The host API refuses:

- a host function with a function-value parameter that is not declared `may_call_script` ([below](#effects));
- an event with a span, reference or function-value parameter, or with results ([below](#events-and-emit));
- a property whose getter is not a function from the handle to the property's type, or whose setter is not a
  function of the handle and that type ([below](#properties));
- a host value type whose fields are misaligned, out of its size, overlapping or not shareable
  ([below](#host-value-types));
- a host module whose path is `math` or `strings`, and a second annotation with a registered name
  ([19](19-annotations.md#registration));
- *Pending user review (plans/007-boundary 01):* what follows here, up to the coroutines' line:
  - a module's path that is not `snake_case` names with dots between them, or that is registered already;
  - a name a script could not declare in that module: no identifier, a keyword,
    a predeclared name, one declared already, or one not spelled as its kind is
    ([02](02-declarations-and-scopes.md#names));
  - a host value type of no size or of 2^31 bytes and more, whose size is no multiple of its alignment, whose
    alignment is no power of two or is past 16, or that names a type declared after it or not at all;
  - a host enum with no case, with two cases of one name or of one value, or with a value its integer type can't hold;
  - a constant that is a handle or holds one, that holds a value no script could make (a `bool` that is neither 0 nor
    1, an enum's value no case has, a string that is not UTF-8), or whose string, array or map inside a struct is not
    the empty one;
  - anything registered once a program was compiled with the host;
- *Pending user review (plans/007-boundary 02):* what follows here, up to the coroutines' line:
  - a function whose signature is no function's type ([05](05-functions.md#definitions)), or names a type the host did
    not declare before it, a type parameter or an interface;
  - a `pure` or `reads` function with a parameter it writes, a `&mutable` one, since a call that is dropped would drop
    the write;
  - a function that names a trap of another host's, or one trap twice ([below](#host-traps));
  - a method whose first parameter is no handle and no value type of the host's, or is a handle not passed by value;
  - a property of anything but a handle, or one with no getter; and two members of one type with one name, a field, a
    method or a property;
- an `awaitable` host function that is also `may_call_script`, or whose result is not a task type, and the misuses of
  coroutine roots [23](23-coroutines.md#steps-depth-and-events) lists.

## Host types

### Handles

A handle names an object the host owns, as an opaque 64-bit value: `scene.node`, `test.object`.

- **A handle is a value.** It is copied, compared with `==` and `!=`, used as a map key (it is `hashable`), stored in
  fields, arrays and a script's state, and passed and returned. Nothing inside it can be reached except through the
  host's functions, methods and properties.
- **Its default value is the zero handle**, `test.object{}`.
- **The language says nothing about what a stale or zero handle does.** That is each host function's behaviour, which
  it declares: a lookup returns `?node`, `none` when there is no such object, and a function given a handle it can't use
  may trap with a host trap ([below](#host-traps)).
- *Pending user review (plans/007-boundary 01):* **a handle converts to and from nothing** but a distinct type of its
  own ([below](#host-methods)). `uint64(target)`, `test.object(5)` and a conversion between two handle types are errors
  (E0310), since nothing inside a handle is reached except through the host.
- **Text form:** the type's name and the handle's 64 bits in hex, `test.object(0x0000000000000002)`.

```pyco
import test

main :: function() (test.object, bool, bool, ?int, ?test.object) {
    first := test.make(1)
    second := test.make(2)
    counts := [test.object: int]{}
    counts[first] = 10
    return second, first == second, test.object{} == test.object{}, counts[first], test.find(7)
}
# expect: test.object(0x0000000000000002), false, true, 10, none
```

```pyco
import test

main :: function() uint64 {
    return uint64(test.object{})   # expect error E0310 at "uint64(test.object{})"
}
```

### Host enums and constants

*Pending user review (plans/007-boundary 01), the whole section:*

- **A host enum has no payloads,** and a script uses it as its own: its cases, `match`, conversions to its integer type
  and back ([07](07-enums-and-match.md)). **Its default is the first case the host registers.**
- **A host constant is a constant of the script's** ([02](02-declarations-and-scopes.md#constants)): it folds, and it
  can be an array's length. Its type is any shareable one ([below](#host-layouts)) that holds no handle, since a handle
  names an object of the running host, and a constant is kept in the compiled program.
- **Bytes a value type leaves unnamed are zero in a constant,** whatever the host's own value held there, so one host
  compiles one program to the same bytes every time.

```pyco
import test

HALF :: test.LIMIT / 2

name :: function(chosen test.level) string {
    return match chosen {
        .low => "low"
        .high => "high"
    }
}

main :: function() (test.level, uint8, string, int) {
    return test.level{}, uint8(test.level.high), name(test.level.high), HALF
}
# expect: test.level.low, 1, "high", 50
```

### Host value types

A host value type is a struct the host declares field by field, `test.particle`, with each field's name, type and byte
offset, and the struct's size and alignment.

- **A script uses it as a struct:** it reads and writes fields, writes literals and `T{}`, and passes it by value, by
  `&` or by `&mutable`.
- **The host may leave bytes unnamed,** for padding or for fields it keeps to itself. A script never sees them; a
  literal or `T{}` zeroes them, and a copy carries them along, since copying a host value type copies its bytes.
  *Pending user review (plans/007-boundary 01):* a string, an array or a map it holds is copied as any struct's is.
  Unnamed bytes never count in `==`, in a map's key or in the text form.
- *Pending user review (plans/007-boundary 01):* **its fields are in the order of their offsets,** whatever order the
  host names them in, as a C++ struct's members are. The text form writes them so.
- **What the host API checks** before it accepts the declaration: every named field is aligned for its type and lies
  inside the size, no two fields overlap, and every field's type is shareable ([below](#host-layouts)). *Pending user
  review (plans/007-boundary 01):* its alignment is 16 at most.
- A script can't define methods on it (E0611) but can wrap it: `pose :: distinct scene.transform` takes methods
  ([16](16-type-definitions.md#distinct-types)).

```pyco
import test

main :: function() test.particle {
    moving := test.particle { .velocity = vec3(1.0, 0.0, 0.0) }
    moving.position += moving.velocity * 2.0
    return moving
}
# expect: test.particle { .position = vec3(2.0, 0.0, 0.0), .velocity = vec3(1.0, 0.0, 0.0) }
```

```pyco
import test { particle }

particle.speed :: function() float {   # expect error E0611 at "particle.speed"
    return this.velocity.x
}

main :: function() int {
    return 1
}
```

### Properties

A property is field syntax over host functions: on a handle, `target.position` calls the getter the host declared for
`position`, and `target.position = p` its setter. `target.position += velocity * dt` then reads as what it does,
rather than `scene.set_position(target, scene.position(target) + velocity * dt)`.

- **One getter call per read and one setter call per write,** in the order of evaluation of
  [04](04-statements.md#assignment), and nothing cached: a property is a host call, and the reader should know it is.
- **A write into a part of a property is read, change, write.** `target.position.x = 1.0` gets `position`, sets its `x`
  and calls the setter with the result. A swizzle, a field and an element of a fixed array are written the same way, and
  each target of a statement makes exactly one get and one set.
- **`=` makes the get right before the set** (*pending user review, plans/007-boundary U7*), after every value of the
  statement and target by target, so `target.position.x, target.position.y = 1.0, 2.0` writes both. A whole property,
  `target.position = p`, is set alone.
- **A compound assignment, `++` and `--` make the get where the target is evaluated,** before the value, and the set
  after it, as 04 orders them. Reads of properties inside the value are gets of their own, and what the value changes in
  the same property is written over.
- **A property is not a variable.** It can be an `&` argument, or what a `&` loop or binding reads, a temporary for the
  call or the block, but not a `&mutable` argument, a `&mutable` loop's or binding's collection, or the receiver of a
  mutable method (E2002), whose note says to read it into a local, change that, and assign it back.
- **An element of a dynamic array and a map's key are not written through a property** (*pending user review,
  plans/007-boundary U7*): `target.items[0] = 3` would copy the host's whole array for one write, so it is E2002 too.
- **A property without a setter is read-only**, and assigning it is an error (E2001).
- **Through `?.` a property is only read,** `target?.value ?? 0`, as a field is
  ([08](08-optionals-and-results.md#getting-the-value-out)). It names no place to write (E0413), so the handle is bound
  first: `if found := target { found.value = 1 }`.
- Properties exist on handles only. A value type has real fields, and a property there would look like a field without
  being one.

### Host methods

A host function declared as a method of a host type is called like a method: `target.child("Eye")`.

- On a handle, `this` is the handle, by value. On a value type, the host declares `this` as `&` or `&mutable`, and a
  `&mutable` one needs an assignable receiver ([06](06-structs-and-methods.md#methods)).
- **Host types satisfy script interfaces** through their methods, by 13's rule unchanged
  ([13](13-interfaces.md#satisfying-an-interface)): a `[]doubling` can hold handles, and calls through it reach the
  host.
- **Distinct handles** give a handle a meaning of the script's: `door :: distinct test.object` has methods of its own
  and, as 16 says of a distinct struct, none of the base's methods or properties. `test.object(front)` reaches them.

```pyco
import test

bump :: function(&mutable value int) {
    value++
}

main :: function() (int, int, int) {
    thing := test.make(4)
    thing.value += 3
    thing.value++
    held := thing.value
    bump(&mutable held)
    thing.value = held
    return thing.value, thing.serial, thing.doubled()
}
# expect: 9, 1, 18
```

```pyco
import test

overwrite :: function(target test.object) int {
    target.value = 100
    return 1
}

main :: function() int {
    thing := test.make(4)
    thing.value += overwrite(thing)
    return thing.value
}
# expect: 5
```

The get of `thing.value` comes first and reads 4; `overwrite` then sets 100, and the set writes 4 + 1.

```pyco
import test

overwrite :: function(target test.object) int {
    target.value = 100
    return 1
}

main :: function() (int, int) {
    first := test.make(4)
    second := test.make(5)
    first.value, second.value = overwrite(second), first.value
    return first.value, second.value
}
# expect: 1, 4
```

Both values are evaluated before either set, the second reading 4, and the sets then write over what `overwrite` set.

```pyco
import test

main :: function() int {
    thing := test.make(4)
    thing.serial = 5   # expect error E2001 at "thing.serial"
    return thing.serial
}
```

```pyco
import test

main :: function() (int, int) {
    missing := test.find(9)?.value ?? -1
    thing := test.make(4)
    if found := test.find(thing.serial) {
        found.value = 6
    }
    return missing, test.find(1)?.value ?? -1
}
# expect: -1, 6
```

```pyco
import test

main :: function() int {
    thing := test.make(4)
    test.find(1)?.value = 6   # expect error E0413 at "test.find(1)?.value"
    return thing.value
}
```

```pyco
import test

bump :: function(&mutable value int) {
    value++
}

main :: function() int {
    thing := test.make(4)
    bump(&mutable thing.value)   # expect error E2002 at "thing.value"
    return thing.value
}
```

```pyco
import test

doubling :: interface { doubled :: function() int }

total :: function(items []doubling) int {
    sum := 0
    for item in items {
        sum += item.doubled()
    }
    return sum
}

main :: function() int {
    items := []doubling{}
    items.push(test.make(2))
    items.push(test.make(5))
    return total(items)
}
# expect: 14
```

```pyco
import test

door :: distinct test.object

door.open :: function() int {
    return test.object(this).value
}

main :: function() int {
    front := door(test.make(5))
    return front.open()
}
# expect: 5
```

```pyco
import test

door :: distinct test.object

main :: function() int {
    front := door(test.make(5))
    return front.value   # expect error E0604 at "value"
}
```

## Host functions

- **Signatures are complete and checked like any call** ([05](05-functions.md#calls)): every parameter has a type and a
  mode, so a host function can take spans and fill a script's array through `&mutable values span[float]`. Results may
  be one, several, optionals or enums. A result must be used, with no exemption
  ([04](04-statements.md#expression-statements)), and there are no variadic host functions.
- **A function value parameter needs `may_call_script`** (below): only such a host function can call back into a script.
- *Pending user review (plans/007-boundary 04):* **the function it is given is the host's to call until its own call
  returns:** as often as it likes, once or as a batch ([below](#batches)), each call with what the function captured
  ([12](12-functions-as-parameters.md#captures)). It may be any function value a script can write: a function's name, an
  inline function, an instance, a built-in, another host function. Then:
  - **once the call has returned, a call of it is refused,** and so is one on another execution context, as a call with
    the wrong types is;
  - **its own parameters are of no function type,** since a host has no function value to give, and no host function
    gives one back;
  - **a trap in it comes back to the host function,** as one in any nested entry does ([below](#nested-entries)). One in
    a function that has no source, a built-in or another host function, is reported with no place in the source.
- A host function's name is a value of its function type ([12](12-functions-as-parameters.md)), like a script
  function's.

```pyco
import test

main :: function() int {
    test.square(3)   # expect error E0403 at "test.square(3)"
    return 1
}
```

### Effects

Each host function declares its effect, and the effect is what lets the optimizer and the verifier know what a call can
touch. What each promises a script's author:

- **`pure`:** the result depends only on the arguments, and the call touches no state. Pyco Script may make fewer calls
  than the program writes, merging two identical ones or dropping one whose result is discarded, but never more, and
  never one the program would not make. The author sees no difference, by definition. A host that declares a function
  `pure` when it is not makes results depend on optimization: that is the host breaking its contract, the one way a host
  can make a program's results differ between optimization levels.
- **`reads`:** the function reads host state and writes none. Pyco Script may drop a call whose result is discarded, and
  keeps its order relative to every call that writes.
- **No effect declared:** the function may read and write host state. Calls happen exactly as written, in order.
- **`may_call_script`:** the function may run script code before it returns, a function value it was given or another
  entry point ([below](#nested-entries)). The verifier knows such a call can reenter, and exclusivity
  ([11](11-values-and-references.md#exclusivity)) is checked at it as for any call with `&mutable` arguments.
- **`awaitable`:** the function starts a wait that the host finishes later, between entries, and returns it as a task
  ([23](23-coroutines.md#host-awaitables)). It runs no script, so it is never also `may_call_script`.

```pyco
import test

main :: function() (int, int, ?test.object) {
    made := test.make(6)
    return test.square(4), made.value, test.find(1)
}
# expect: 16, 6, test.object(0x0000000000000001)
```

### Host traps

A host function that can fail should say so in its result, with a `?T` or a `T or E`, so the script handles it with
`try`, `match`, `??` or `if` ([07](07-enums-and-match.md#match), [08](08-optionals-and-results.md)). When failing must
stop the entry, the host function **traps with a host trap**, a name the host registered, written `module.name`, so it
never collides with a language trap. *Pending user review (plans/007-boundary 02):* a host function raises the host's
own traps alone, and only those its declaration names. A function that names none can't trap, so a call of it is dropped
where its effect allows; a call of one that names any is never dropped, whatever its effect. A host trap stops the entry
as every trap does ([README](README.md#normative-terms)): at the call, with the script's call stack, and nothing after
it runs. Host traps join `stack_overflow`, `budget_exhausted` and `out_of_memory` as the traps whose occurrence the host
decides ([05](05-functions.md#limits-the-host-sets)).

```pyco
import test

main :: function() int {
    test.refuse()   # expect trap test.refused
    return 1
}
```

### What a host function keeps

*Pending user review (plans/007-boundary 02), the whole section.* A host function runs inside a script's entry, and what
it gives back is used as if a script had made it. So the call is held to its declaration once the function has returned,
in every build, and a function that broke it ends the entry there. That is a fault of the host's and no trap of the
script's: the host is told which function it was and what it did, and nothing after the call runs. A host function:

- **reads each argument as its own type, and gives every result it declares,** each a value its type has: a `bool` that
  is 0 or 1, an enum's value or tag of one of its cases, and the same for what it writes through a `&mutable` parameter;
- **makes strings of valid UTF-8 alone** ([10](10-strings.md)): asked for one of any other bytes, the host API
  makes none and says so, and the function chooses what to do, but bytes it gives as a result are a value its type
  doesn't have;
- **traps with a trap its declaration names** ([above](#host-traps));
- **starts no entry on the context that is running it,** unless it is `may_call_script`, and destroys neither that
  context nor its program;
- **leaves the thread's floating-point environment as it found it,** and throws no C++ exception out of itself.

A function that has no memory for what it makes may end the entry with `out_of_memory`, as the script's own making would
([05](05-functions.md#limits-the-host-sets)): the one trap of the language's that a host's function ends an entry by.

What a host lent or gave a script before the fault, or before a trap, holds valid values and nothing more is promised of
it.

## Events and emit

```grammar
emit_statement = "emit" call .
```

- **An event is a function the host declares as an event**, in a host module: its parameters are by value only, with no
  spans, references or function values, since whatever receives it runs later, and it has no results. It is called at
  each `emit` of it. A host that doesn't listen may declare one with no function of its own, and a script does the same
  work for it, the arguments worked out all the same (*pending user review, plans/007-boundary 05*).
- **`emit test.happened(3)` is a statement.** The call's arguments are checked as any call's. These are errors:
  - an event called without `emit` (E2003), so an event is visibly an event at every call, with a machine fix that
    inserts it where the call is a whole statement: anywhere else there is no program to fix it to, since an event gives
    nothing back;
  - `emit` of something that is not an event (E2004), with a manual fix that removes `emit`;
  - an event used as a value (E2005), a discard's among them (`_ = test.happened`), and `emit` where a value is expected
    (E2005).
- **What `emit` does:** it evaluates the arguments left to right, calls the event's function with them, and goes on.
  The function reads each argument where it stands, at no cost however long it is, and until it returns; what it keeps
  it copies, as any host function does ([above](#what-a-host-function-keeps)). An `emit` counts no step
  ([05](05-functions.md#limits-the-host-sets)). **It never runs script code**: an event's function that starts an entry
  has broken its declaration, and so has one that raises a trap.
- **What a script may rely on:** the events one entry emits reach the host in the order they were emitted, each with
  its arguments' values at the `emit`; in a batch, element by element in index order ([below](#batches)); and those of
  one coroutine root in the order they were emitted across all its entries
  ([23](23-coroutines.md#steps-depth-and-events)). A trap takes nothing back: what was emitted before it was told. What
  runs in response, and when, is the host's.
- `emit` can't run at compile time ([18](18-compile-time-evaluation.md#calls-at-compile-time)). Events declared by a
  script are not in this version.

```pyco
import test

main :: function() int {
    for value in 3 ..= 4 {
        emit test.happened(value)
    }
    test.log("emitted")
    return 2
}
# expect emitted: test.happened(3), test.happened(4)
# expect log: "emitted"
# expect: 2
```

```pyco
import test

main :: function() int {
    test.happened(3)   # expect error E2003 at "test.happened(3)"
    return 1
}
```

```pyco
import test

main :: function() int {
    emit test.log("hello")   # expect error E2004 at "emit"
    return 1
}
```

```pyco
import test

call_with :: function(action function(int), value int) {
    action(value)
}

main :: function() int {
    call_with(test.happened, 3)   # expect error E2005 at "test.happened"
    return 1
}
```

## Entry points

- **An entry point is a function the host calls.** The host looks it up once by name, as a handle, and calls it as often
  as it likes, never by name again. **Any module-level function or method of a root module can be one**, exported or
  not: a root module is one the host compiled directly, `export` is about modules, and a root module is the host's
  program, not a library.
- **The host may register the entry points it expects** before it compiles: by name (`update`, `player_state.update`),
  required or optional, or by an annotation it registered ([19](19-annotations.md#registration)), so that every
  function carrying `@on_hit` is an entry. Each registration has a signature, in which a parameter or the receiver may
  be "the program's state struct" ([below](#state)). A function outside the root module that carries one is an error
  (E2007), since no host would ever call it (*pending user review, plans/007-boundary 05*). The compiler checks them
  all:
  - a required entry point that is missing is an error at the end of the root module (E2006);
  - an entry point whose signature is not the registered one is an error (E2007), whose note shows the registered one;
  - every registered entry point counts as used (W0203).
- **Two signatures are compared by their types, their modes and their results,** never by their parameters' names. A
  registration names a type the script declares as a lookup does, and one the script doesn't declare is a difference
  like any other, since the script is what has it wrong. What the compiler takes, a lookup by the same signature finds.
- **A generic function is not an entry point:** there is no instance of it to call. A registration that names one is
  E2007, and a run-time lookup of one fails.
- **An async function or method can be an entry**, which the host starts and then resumes as often as the coroutine
  waits ([23](23-coroutines.md#async-entries)). A registration says whether the entry is async, and an entry of the
  other kind is E2007.
- *Pending user review (AQ505):* **a call's values may take their memory from an allocator the host gives that call
  alone**, such as an arena. Every value the call makes takes its memory from it (strings, arrays, maps, interface
  values), and so does the scratch of its sorts, equality walks and text forms. Each is given back by the time the call
  returns or traps, so the host may reset the arena after every call. The context's stacks, its frames' memory and a
  trap's message stay with the context's own allocator. A call that writes or gives a value holding a string, an array,
  a map or an interface value takes no such allocator, since that value outlives it, and an entry inside a call that has
  one writes no such value of the host's own. A value that needs more than the arena has left traps with
  `out_of_memory` ([05](05-functions.md#limits-the-host-sets)).
- **A host that registers nothing** can still look up any function of a root module when it runs the program, by its
  name and its signature. A type the script declares is written with its module's path, `main.mover`; the root module's
  own may leave it out. The lookup fails where the function has another signature, or is an instance, async, or one that
  takes a function value, and says why: a call is never made with the wrong types.
- The example runner registers `main` as required, with no parameters and any results, async or not, and the test
  host's annotation `@test_entry` marks entry points of the signature `function()`.

```pyco
import test

@test_entry
reset :: function() {
    test.log("reset")
}

main :: function() int {
    return 1
}
# expect: 1
```

`reset` is never called here, and is not reported as unused: the host may call it.

```pyco
start :: function() int {   # expect error E2006 at end
    return 1
}
```

```pyco
main :: function(count int) int {   # expect error E2007 at "main"
    return count
}
```

```pyco
main :: function[T]() int {   # expect error E2007 at "main"
    return 1
}
```

```pyco
@test_entry
reset :: function(count int) {   # expect error E2007 at "reset"
    _ = count
}

main :: function() int {
    return 1
}
```

### What an entry is given

*Pending user review (plans/007-boundary 03).* The host gives each parameter and each result by its address, and the
call is held to the signature before anything runs. Where it doesn't hold, nothing runs, and the host is told which
value and why.

- **Each value is one its type has:** of its type's size, at its alignment, a `bool` that is 0 or 1, an enum's value of
  one of its cases, a string of valid UTF-8. Memory a host lends is checked here, where it is lent, and never again
  where it is read.
- **What an entry writes lies over nothing else it is given.** That is each `&mutable` parameter and each result,
  against every other and every `&` one. What is given by value may lie anywhere: the entry has a copy of its own, and
  reads that whatever becomes of the host's while it runs.
- **An entry inside another is given nothing that one holds for writing,** and writes nothing it holds at all, but what
  the script lent to the host function that starts it. That may be handed on, for writing where the script lent it by
  `&mutable`. So while `mover.update` runs on a state, a host function it calls can't start `mover.on_hit` on the same
  state, since `update` holds it by `&mutable this`: the host starts it once `update` has ended, or `update` passes its
  state to that function.
- **A result that holds a string, an array or a map** is the host's to read until the next entry on that context has
  ended, so it can be the next one's argument. The host copies what it keeps longer.
- **What an entry writes into a string, an array or a map it was lent** has one holder. Where the host says the value is
  its own, as a state's is, the entry writes it where it stands, and the host gives it back. Any other is the context's:
  the entry writes a copy, and what it leaves there stands as a result does, until the next entry has ended. A value
  that isn't held as its host says is refused where that can be told: the context's lent as the host's own would be
  freed twice, and the host's own lent as the context's read once it is gone. So a host fills an array by one call
  after another and frees nothing, and lends what a script changes every frame as its own.
- **A value that holds a string, an array, a map or an interface's value is its program's,** since a constant of it
  stands in that program and its blocks name that program's types. The program outlives it, but for what a context
  holds, which holds the program too. An entry of another program is given a string by its text, and the rest made anew;
  a value of the wrong program is refused where that can be told.
- **After a trap,** what an entry was lent for writing holds a value of its type and nothing more is promised of it, and
  a string, an array or a map that isn't the host's own is as it was. No result was given.

## Batches

A batch is the main way a host runs script code over its data: one entry runs a function over every element of host
memory, and needs no syntax of its own.

- **The script writes a per-element function**, such as
  `step :: function(&mutable position vec3, &velocity vec3, dt float)`, and the host runs it as one entry over spans: it
  binds some parameters to spans of one length, here `position` and `velocity` from two arrays of components, and the
  rest, here `dt`, to one value for every element.
- **A batch is exactly a loop** calling the function once per index, in increasing order, with each spanned parameter
  bound to element `i`. Each element's call is one step ([below](#steps-and-depth)). A trap stops the batch at its
  element: the elements before it are done, the rest are not, and the trap reports the element's index. Nothing else
  is observable, which is what lets the VM run the function inlined into its own loop.
- **Arguments must not overlap where one is written.** A span or argument bound to a `&mutable` parameter may not
  overlap the memory of any other argument, whether a span, a `&` or a `&mutable` one, as 11's exclusivity requires
  ([11](11-values-and-references.md#exclusivity)). Read-only arguments may overlap each other, and a span of length
  zero overlaps nothing. The VM checks this at every entry, from each argument's base and length, and refuses the
  call with an error to the host, so a host's mistake is an error, never silent aliasing.
- Element types are shareable ([below](#host-layouts)). Results go to output spans the host provides, one per result.
- *Pending user review (plans/007-boundary 04):* what follows here, up to the coroutines' line:
  - **What may not overlap is the elements' own bytes.** Two fields of one array of structs, each a span whose elements
    stand a struct apart, are lent for writing side by side, and so is one place between the elements of a span. Two
    spans whose elements stand differently far apart overlap where the memory from the first element to the last does.
  - **A parameter by value that is a span** gives each element a copy of its own, and overlaps as one by `&` would,
    since a host may not rely on when an element is read. One that is the same for every element is read once, before
    the first, and overlaps nothing.
  - **A `&mutable` parameter that is the same for every element is a sum:** each element finds what the one before it
    left. A result is always a span.
  - **An element that holds a byte its type has no value for** ends the batch there, as a trap would, and the host is
    told which argument and which element. It is looked for before the element's step is counted, as in a call.
  - **An element is counted from 0,** in a trap's report and its text. However a batch ended, the host can read how many
    elements are done, and run the rest as a batch of its own.
  - **A batch of no elements** runs nothing and counts no step.
  - **Strings, arrays, maps and interface values cross for each element** as they do in an entry of its own, with two
    differences. What an element writes by `&mutable` and holds one of them is the host's own, never a value the last
    entry gave: those before a trap are done, which a copy given back at the end could not be. And each element's result
    stands until the next entry has ended, with those of every other, and after a trap too for the elements that are
    done.
  - **A string may be given as a text of the host's,** one for each element or one for all.
  - **A batch has no span for each element:** a parameter that is a `span` is the same for every one.
- **A batch's function is never async** ([23](23-coroutines.md#steps-depth-and-events)): a batch is a loop of calls,
  and suspending one element would need a state per element.
- **A function over spans is an ordinary entry too:** `integrate :: function(&mutable positions span[vec3], ...)` loops
  itself, for code that needs neighbours or a sum. A batch is for code that doesn't.

```pyco
import test

bump :: function(&mutable value int, step int) {
    value += step
}

main :: function() (int, int, int) {
    values := [1, 2, 3]
    test.run_batch(bump, &mutable values, 10)
    return values[0], values[1], values[2]
}
# expect: 11, 12, 13
```

## State

**A script's state is a struct the script declares and the host allocates.** The language has no module state, so
what a script keeps between entries lives in values of a type such as:

```pyco
mover :: struct {
    speed float = 2.0,
    travelled float,
}

mover.update :: mutable function(dt float) {
    this.travelled += this.speed * dt
}

main :: function() float {
    state := mover{}
    state.update(0.5)
    state.update(0.25)
    return state.travelled
}
# expect: 1.5
```

Here `main` does what a host does:

- it finds the struct, by its registration of the entry points ("the receiver of `update`"), by an annotation it
  registered, or by name;
- it reflects its size, alignment, fields and annotations ([below](#reflection));
- it allocates as many values as it has objects, initializes each with the type's default value, a constant computed
  when the program was compiled. A default past what a program holds whole, a list of large structs that comes to
  more than 4 MiB, is made by a script's own code alone, and its host is told that the type has none for it
  (*pending user review, plans/007-boundary 05*);
- it calls entry methods with `this` bound to one of them.

What the script may rely on:

- the state holds only its own fields;
- the host writes it only between entries, never during one, and that holds between the entries of an async entry
  too: after an `await`, a mutable async method's `this` reads what the host wrote
  ([23](23-coroutines.md#async-methods));
- a `&mutable this` is exclusive for its call ([11](11-values-and-references.md#exclusivity)).

The host copies and destroys state values only with the type's own copy and destroy, since they may hold strings and
arrays ([below](#host-layouts)). A state that an entry was lent by `&` or `&mutable` stays until that entry has
returned: where its script calls the host's `despawn` on the very state it runs on, the host lets the state go once the
entry has ended, and a destroy or a write before that is refused. A program is immutable and shared, and each value of
its state is just memory: a thousand enemies are one program and a thousand structs, and a batch over them is a batch
over a span of the struct.

*Pending user review (plans/008-speed 02):* **what a host function takes of a value that its script is writing stays as
it was at that moment.** A game that saves its world from a script's call copies the state that the script runs on, and
nothing the script writes afterwards shows in the copy, through whatever reference it writes, nor in what the function
gave back of that state or put into a value of its own. The copy is asked of the context whose entry runs, and takes
memory there: of each array, each map and each interface's value that the script has made a `&mutable` reference into.

### A state in another program

A state belongs to the program that made it. When its script has been compiled again, a host may ask for a value of the
new program's type made from the old one's (*pending user review, plans/007-boundary 05*). **What a value is, is said by
the names of its fields and its cases, never by its types' names,** and nothing is converted:

- **The new value begins as the new program's own default,** and each part that has one to come from is written over it.
  An array's element, an optional's value, a map's value and a payload's field begin as their type's default.
- **A struct goes by its fields' names,** in any order, and an enum by its case's, whatever its number. A field that is
  new keeps what the new program gives it, and so does one whose case is gone.
- **A number, a `bool`, a string, a vector and a handle go to their own type alone.** A distinct type goes as what it is
  made over ([04](16-type-definitions.md)).
- **An array, an optional and a `T or E` go one value at a time,** as many as there are, where what they hold can go. A
  fixed array gives as many elements as both have. Where what they hold can't, the whole part stays as it began.
- **A map goes where every part of its old key's type has its place in the new one,** so no two keys become one. An
  entry whose key holds a case that is gone is left out.

**What the old value held and the new one has no place for is told to the host, and is no failure:** the first by its
path, `items[].owner`, and how many more there are. The first is the one met first as the old value is read from its
first field, element and entry to its last. A part held something when it was a number other than 0, `true`, a string,
an array or a map that wasn't empty, an optional that was there, an enum at another case than its first, or anything
with such a part. A case that is gone is always told.

An interface value can't be carried, and a type that holds one has no default ([13](13-interfaces.md)),
so its value isn't made. The old value isn't changed, and goes with its own program.

## Host layouts

What a host sees of a value in memory it shares with a script: the state, a span's elements, a host value type's fields.
A type is **shareable** when it is made only of the kinds below other than spans, references and function values.

| Type | In memory |
|---|---|
| Integers and floats | C's types of the same width |
| `bool` | One byte, 0 or 1. Memory that holds another there is refused where the host lends it ([above](#what-an-entry-is-given)) |
| Vectors, quaternions, matrices | [15](15-vectors-and-matrices.md#types)'s layouts, which are C's `float[n]` and `int32_t[n]` |
| An enum without payloads | Its underlying integer type, `int` unless the enum names another ([07](07-enums-and-match.md#enums-without-payloads)). A value that no case has is refused where the host lends it, so a `match` never meets one |
| An enum with payloads | A C struct of a `uint32` tag, the case's position from 0, and a union of each case's payload laid out as a struct. The bytes past the payload of its case are no part of the value |
| `?T` | `struct { T value; uint8 present; }`, laid out by C's rules. Where there is none, `value` says nothing, and no string, array, map or interface value stands in it: a value where one does is refused |
| `T or E` | As an enum with payloads of two cases ([08](08-optionals-and-results.md#results)): `ok`, its success values laid out as a struct, then `failed`, its error |
| A struct | C's layout of its fields ([06](06-structs-and-methods.md#struct-definitions)) |
| `[N]T` | `N` elements inline, as a C array; `[0]T` one byte of alignment 1, as an empty struct is |
| A string, an array, a map | One opaque value the size and alignment of a pointer. A host reads and builds them only through the API, never by layout. All zero bits are the empty value: `""`, `[]T{}`, the empty map |
| An interface value | Two opaque words the size of a pointer, through the API |
| A handle | 64 bits |
| A task handle | Two 64-bit words, the root's identity and the task's serial; all zero bits are the zero handle ([23](23-coroutines.md#what-a-task-handle-is)) |
| A span, a reference, a function value | Never in memory: at a call they are arguments, a span as a pointer and a length, a function as a handle that is good until the call returns |

- **Copying and destroying.** A value of a type that holds a string, an array, a map or an interface value is copied and
  destroyed only with its type's own functions, since a byte copy would break their counts. Every other shareable type
  is copied by its bytes. A host destroys such a value before it writes another case of an enum, or a presence of 0,
  over it: what stood there is counted by nobody else.
- **Zero.** For a type made only of shareable kinds, all zero bytes are its default value unless something in it says
  otherwise: a field's default, or, *pending user review (plans/007-boundary 01, AQ703),* a `quat`, a `mat3` or a
  `mat4`, whose default is the identity ([15](15-vectors-and-matrices.md)), or an enum whose first case is not 0
  ([07](07-enums-and-match.md)). Reflection tells a host whether that holds, so it can clear memory rather than copy
  the default.

## The boundary

### The float environment

Each entry runs in Pyco Script's floating-point environment, round to nearest with ties to even and denormals kept
([03](03-scalars-and-operators.md#floats)), whatever the host had set, and so does each compilation, so a float the
compiler folds has the bits a run of it gives. The host's environment is restored when the entry returns or traps, and
when the compilation ends. Host functions called from a script run in Pyco Script's environment. A batch switches once.

A NaN a host reads, as a result or in memory a script wrote, has an unspecified sign and payload: two machines, or two
optimization levels, may give NaNs of different bits, and nothing at the boundary makes them alike. Every other bit of
every value is the same everywhere. A script can't tell one NaN from another ([03](03-scalars-and-operators.md#floats)).

### Steps and depth

The two limits a host sets on an entry ([05](05-functions.md#limits-the-host-sets)) are counted as the source writes the
program, so they trap at the same place at every optimization level:

- **one step is one iteration of a loop body, one call of a script function, or one pair of elements compared by
  `==`, `!=`, `contains` or `index_of`**, in every dynamic array the comparison reaches, as written: a call the
  optimizer inlines still counts as one, a loop it unrolls counts each iteration, and a comparison whose value is
  unused still runs. A comparison stops at the first pair that differs, that pair counted; arrays of two lengths count
  nothing, and a fixed array's own elements count nothing in a comparison, as a struct's fields count nothing, since
  that work is linear in bytes the frame already holds;
- **a map's `==` counts one step for each key of the left map it looks up in the right**, the key it does not find
  included, and its values' comparisons count as they would anywhere; maps of two lengths count nothing;
- **the budget bounds iterations, calls and compared pairs, never time or the bytes a program moves:** a copy of a
  string, an array or a map, an append, a map's lookup, insert, removal and `contains`, the growth of its storage, its
  `keys()` and `values()`, an array's `sum`, `min`, `max` and `fill`, and a fixed array's walk or comparison count no
  step, so their cost grows with the data
  they touch under any budget. A host that must bound time gives the entry a budget of [work](#work) beside it, or
  interrupts it, as the last item says;
- *Pending user review (plans/007-boundary 06 G10):* **a map places its keys by a hash under a seed the host gives its
  context, 0 unless it gives one**, so a program that knows the seed can choose keys that share one place, and then each
  lookup among them compares every one, at no step: the worst case of a map's work, which a budget of work bounds, or
  the interrupt. So a host that runs scripts it doesn't trust gives a random one. What a program observes never depends
  on the seed: a map's order is its keys' order of insertion, and its equality and text are the same under any seed. A
  map keeps the seed it was made under, wherever it is used, a constant's 0; a copy that a write makes is the writing
  context's;
- **a `sort` is charged `length() × ⌈log2(length())⌉` steps before it starts**, none under two elements, a fixed
  array's as a dynamic array's, since a sort's work passes its data's size: the budget and the interrupt are read
  then, before an element moves, so a sort that traps leaves its array as it was;
- **a comparison past the budget, or interrupted, traps with `budget_exhausted` at the comparison**, the budget and
  the interrupt read at each pair, so a comparison of long arrays stops within one pair;
- **depth counts the calls of script functions as written**, inlined ones included;
- *Pending user review (plans/007-boundary 02):* **a call of a host function is no step and no level,** a property's get
  and set among them, so a loop that calls the host is bounded by its own iterations; a call through a function value or
  an interface counts one step and one level whatever it reaches, a host's function too;
- **a call that meets both limits traps with `stack_overflow`**, since a call not made is no step;
- **the host's call of an entry counts one step and one level**, as any call of a script function does;
- **an entry that resumes a coroutine** counts both from where its tasks stopped
  ([23](23-coroutines.md#steps-depth-and-events)), with the budget the host passes for that entry;
- **without a budget, an entry runs until the host interrupts it** from another thread, which traps it with
  `budget_exhausted` at its next step, call or compared pair. The trap consumes the interrupt, so none is lost, and
  one sent between entries stops the next at its first step.

### Work

*Pending user review (plans/007-boundary 06).* Steps stop a loop or a recursion that never ends. **Work bounds time:** a
host may give an entry a budget of it beside its steps, where it compiled the program to be counted, and whichever runs
out first traps with `budget_exhausted`.

- **A unit of work is about the time of one plain instruction.** Each instruction the program runs is one, a longer
  operation as many more as it takes longer, and an operation that follows its data (a copy, an append, a lookup, a
  comparison, a sort, a text) as many as its data costs, counted before it is done.
- **The entry ends at a loop's iteration, at a call, at an operation that follows its data, or at its own end**: the
  `return` that ended it, or the function's end. The straight code between two such places is counted as it is entered,
  so an entry may do that much past its budget, and one that another trap ended may have counted a little more than it
  did.
- **One compiled program ends at the same place on every machine and in every run,** given the same values under the
  same seed for its maps, as long as no other thread holds a part of them: whether a write copies an array turns on who
  else holds it. That is not so of a program compiled another way: work is counted as the program was compiled, where
  steps are counted as it is written, and a later version of Pyco Script may count it otherwise. A host therefore
  measures what its own scripts need, which it can ask after any entry, and leaves room.
- **An entry costs its call and what it is given,** before its first instruction: a call's time, its frame, and the
  bytes of what it is given by value. **What the library does around it** is counted there too, and is most of a short
  entry's work. A [batch](#batches) has that once, for all its elements, and each of them costs its call and what it
  is given. A host that sizes a budget for many small calls counts that in.
- **What an entry lets go of as it ends is not in its own count.** Inside another entry whose work is counted, that one
  pays it.
- **A call of a host function costs the call, the bytes that cross it, and those of what the host makes for the script
  in it,** a string or an array. **Its own time is never counted:** a host function that may take long bounds itself.
- **A nested entry's work counts on in the outer entry's, as its steps do,** unless the host passes the nested entry a
  budget of work of its own: then that alone bounds it, and the outer entry's count goes on from where it was. An entry
  inside one whose work is counted is counted too.
- **Work is not memory:** a host bounds that by its allocator.
- An entry given no budget of work, and in no entry that has one, runs as if there were none, at no cost, and its work
  is not known.

### Nested entries

A `may_call_script` host function may start another entry on the same execution context before it returns, of the
program that called it or of another. An `awaitable` host function never starts one, since the host finishes its wait
between entries ([23](23-coroutines.md#host-awaitables)).

- **It shares the outer entry's depth,** since they share one stack, and takes one level of it. Each entry also stands
  on the thread's own stack, with the host's frames, so how many stand inside each other has a limit of its own, 16 in
  this version. One past either traps with `stack_overflow` before it begins.
- *Pending user review (plans/007-boundary 03):* **its steps count on in the outer entry's,** which goes on with what
  they leave of its budget, unless the host passes the nested entry a budget of its own: then that alone bounds it, and
  the outer entry's count goes on from where it was.
- **An interrupt ends every entry that stands,** each as it reaches its next step. One that ended an entry is over when
  the outermost ends; one that none of them met waits for the next entry.
- **A trap in a nested entry ends that entry** and returns to the host function as an error, which it may handle or turn
  into a trap of its own: a trap never passes through host code unseen.

## Reflection

What a host can see of a compiled program, read-only and the same for every value and every run:

- every module, with its exported and private definitions, in the order they are written, the root module's first;
- each type's size, alignment and fields (name, type and offset), its default value and whether that is all zero bytes,
  and its copy and destroy functions; an enum's cases with their values and payloads, and an interface's members;
- each generic as it is written, with its type parameters and their constraints, and with no size; and each of its
  instances that another declaration holds, `box[int]`, as the type it is
  (*pending user review, plans/007-boundary 05*);
- each function's signature, parameter names and all, with whether it is async; a method's first parameter is its
  receiver, `this`, by reference, or by mutable reference where the method is `mutable`;
- the value of a constant that carries an annotation (*pending user review, plans/007-boundary 05*);
- each async entry's state size and alignment, and the fingerprint of each suspension point
  ([23](23-coroutines.md#saving-a-suspended-state));
- every annotation, with its resolved arguments ([19](19-annotations.md#reflection));
- documentation comments ([01](01-lexical.md#comments)): of each line what follows its `#` and one space after it;
- the entry points it registered and where they are: any function or method that a host can call is found by its
  declaration, as by its name.

An untyped constant ([03](03-scalars-and-operators.md#untyped-constants)) is seen with the type it takes where nothing
asks for another: `int` or `float`, or `int64` or `uint64` for an integer that `int` can't hold.

A host may compile a program without all of this, for a game that ships its scripts compiled and has nothing to read
them with (*pending user review, plans/007-boundary 05*). Its code, its entry points and its constants are the same.

Calling a script interface on another program's value is a host's business built on these facts; it is not in the
language.
