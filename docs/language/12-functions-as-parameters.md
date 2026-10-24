# 12 Functions as parameters

A function can take another function as a parameter: a module function passed by name, or an inline function written
at the call. Such a function value lives only for the call it is passed to, which is what lets it be cheap and safe
without a garbage collector.

## Function types and values

```grammar
function_type   = "function" "(" [ parameter_type { "," parameter_type } [ "," ] ] ")" [ results ] .
parameter_type  = [ "&" [ "mutable" ] ] type .
inline_function = "function" parameters [ results ] block .
```

- **A function type** lists the parameter types and the result: `function(int, float) bool`, `function(string)` for one
  that returns nothing. It names no parameters, so it can't disagree with the function it describes. A parameter's mode
  is part of its type, written as in a parameter list without the name: `function(&mutable int, int)`. A function
  value matches only a type with the same modes, since a mode is part of a signature
  ([05](05-functions.md#parameters)); one with other modes is the wrong type for the parameter (E0506).
- **A module function's name** is a value of its type: `apply(values, twice)`.
- **An inline function** is written where the argument goes, with its whole signature:
  `apply(values, function(value int) int { return value * 2 })`. Its parameter types are always written, as every
  function's are ([05](05-functions.md#definitions)).
- **Built-in methods take them too:** an array's `sort_by(key)` ([09](09-arrays-and-maps.md#operations)).
- **Calling** a function parameter is calling a function: `transform(value)`, checked like any call.
- **Async functions are not values** in this version, and there are no async function types: an async function or
  method passed as a function value, and `async` in a function type, are an error (E2311)
  ([23](23-coroutines.md#not-in-this-version)).
- **Methods are not values** in this version: `ticks.next` without a call is an error (E1202). An inline function that
  calls the method does the same: `function() int { return ticks.next() }`.

## Captures

An inline function can read the variables visible where it is written. **It captures them by value**: each is copied
into the inline function when the inline function is created, and the inline function reads its copy. A capture is
read-only; assigning one is an error (E1201), whose note says that the copy, not the variable, would change. `this` is
captured the same way, as a copy of the value the method was called on. Because a capture is a copy made when the
argument is evaluated, it is a by-value use: a variable captured by an inline argument may also be passed as
`&mutable` in the same call ([11](11-values-and-references.md#exclusivity)).

## Non-escaping

**A function value exists only as a parameter**, and as the inline argument that binds to one. It may be passed on to
another call, but storing it in a variable, a field or an element, returning it, or capturing it in another inline
function is an error (E1103), naming the escape. A stored function would outlive the frame its captures came from:
without a garbage collector that would need ownership rules, and it would keep a suspended coroutine's state from
being plain data that can be saved and carried across a reload ([23](23-coroutines.md#saving-a-suspended-state)).

Because a function value never outlives its call, it needs no allocation: its captures stay in the caller's frame.

```pyco
apply :: function(values []int, transform function(int) int) []int {
    result := []int{}
    for value in values {
        result.push(transform(value))
    }
    return result
}

twice :: function(value int) int {
    return value * 2
}

main :: function() ([]int, []int) {
    offset := 10
    return apply([1, 2], twice), apply([1, 2], function(value int) int { return value + offset })
}
# expect: [2, 4], [11, 12]
```

The capture is a copy, so a callee that changes the captured variable afterwards does not change what the inline
function sees:

```pyco
bump_then_call :: function(&mutable counter int, read function() int) int {
    counter = 100
    return read()
}

main :: function() (int, int) {
    base := 1
    seen := bump_then_call(&mutable base, function() int { return base })
    return seen, base
}
# expect: 1, 100
```

```pyco
apply_to :: function(&mutable value int, change function(&mutable int)) {
    change(&mutable value)
}

double :: function(&mutable value int) {
    value *= 2
}

main :: function() int {
    count := 21
    apply_to(&mutable count, double)
    return count
}
# expect: 42
```

```pyco
apply :: function(transform function(int) int) int {
    return transform(1)
}

bump :: function(&value int) int {
    return value + 1
}

main :: function() int {
    return apply(bump)   # expect error E0506 at "bump"
}
```

```pyco
call_twice :: function(action function()) {
    action()
    action()
}

main :: function() int {
    count := 0
    call_twice(function() {
        count += 1   # expect error E1201 at "count"
    })
    return count
}
```

```pyco
counter :: struct { value int }

counter.next :: function() int {
    return this.value + 1
}

apply :: function(read function() int) int {
    return read()
}

main :: function() int {
    ticks := counter{}
    return apply(ticks.next)   # expect error E1202 at "ticks.next"
}
```

```pyco
keep :: function(transform function(int) int) int {
    saved := transform   # expect error E1103 at "transform"
    return saved(1)
}

main :: function() int {
    return keep(function(value int) int { return value })
}
```

A literal's type may hold a function type, but no function value can be stored in what it makes:

```pyco
double :: function(value int) int {
    return value * 2
}

main :: function() int {
    actions := [string: function(int) int]{}
    actions["twice"] = double   # expect error E1103 at "double"
    return actions.length()
}
```
