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
  function's are ([05](05-functions.md#definitions)). It is named after what it is written in and the line and column
  of its `function` word, `main.function@7:22`, in a trap's frames and the debug information. In a function's text
  that is the function, a method with its type, `counter.next`, and a generic one with its arguments, `largest[int]`;
  in a constant's value it is the constant, in a field's default the field, and in an enum case's value the case. In a
  fixed array's length it is the definition the length is written in, a generic one with its parameters, `box[T]`,
  since its instances share the length.
- **A built-in function is a value too:** the universe's functions (`min`, `abs`, `checked_add`, `assert`, `must`
  and the rest, [03](03-scalars-and-operators.md#built-in-functions)), `math`'s ([21](21-math.md)) and `strings`'
  ([22](22-strings.md)). A built-in has several forms, so the function type it is given to chooses one: the built-in
  called with that type's parameters, each by value, must be a valid call whose result is exactly the type's result,
  or it is the wrong type for the parameter (E0506), whose note lists the built-in's forms. One that takes a type
  argument is written with it (`strings.parse_int[int]`, `checked_convert[int8]`). Where the expected type leaves the
  result open, as `sort_by`'s key does, the parameters alone choose the form: `values.sort_by(abs)`. Where no function
  type is expected, a built-in is a value nowhere (E1103). A trap inside one is reported at the call through the value.
  A type's name is a conversion and no function, and a method is no value (E1202).
- **Built-in methods take them too:** an array's `sort_by(key)` ([09](09-arrays-and-maps.md#operations)).
- **A host function takes them too,** and calls what it is given ([20](20-the-host.md#host-functions)).
- **Calling** a function parameter is calling a function: `transform(value)`, checked like any call.
- **A function parameter is passed by value.** A function value is read-only and never outlives its call, so `&` or
  `&mutable` on a parameter of a function type would only spell the same parameter a second way, and is an error
  (E1203), whose fix removes the marker: in a function's, a method's or an inline function's parameters, and in a
  function type's.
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
`&mutable` in the same call ([11](11-values-and-references.md#exclusivity)). The copy reads the whole variable, so
inside a reference loop or a reference binding's block that holds any path of it, a capture of it is an error (E1101),
as any other use of the held collection is. The loop's own element may be captured: its copy is the element's value.

## Non-escaping

**A function value exists only as a parameter**, and as the inline argument that binds to one. It may be passed on to
another call, but storing it in a variable, a field or an element, returning it, or capturing it in another inline
function is an error (E1103), naming the escape. A stored function would outlive the frame its captures came from:
without a garbage collector that would need ownership rules, and it would keep a suspended coroutine's state from
being plain data that can be saved and carried across a reload ([23](23-coroutines.md#saving-a-suspended-state)).

Because a function value never outlives its call, it needs no allocation: its captures stay in the caller's frame.

Dropping one keeps nothing, so a name that stands for a function may be dropped, however it is reached: `_ = work` is
how a body says that it leaves a parameter unused, and `_ = shapes.area` or `_ = largest[int]` does as little. An
inline function still stands only as an argument, and a built-in's name only where a function type is expected (E1103).

```pyco
import shapes

measured :: function(work function(int) int, value int) int {
    _ = work
    kept, _ := value, shapes.doubled
    return kept
}

main :: function() int {
    _ = shapes.doubled
    return measured(shapes.doubled, 4)
}
# expect: 4
# file: shapes.pyco
export doubled :: function(value int) int {
    return value * 2
}
```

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

A deliberate conversion is passed with its type argument, and the parameter's type chooses the rest of its form:

```pyco
narrow :: function(values []int, convert function(int) ?int8) []?int8 {
    result := []?int8{}
    for value in values {
        result.push(convert(value))
    }
    return result
}

main :: function() []?int8 {
    return narrow([3, 300], checked_convert[int8])
}
# expect: [3, none]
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

The copy is made where the inline function is written, in the order of the arguments, so a later argument that
changes the variable does not change it:

```pyco
call :: function(read function() int, added int) int {
    return read() * 10 + added
}

bump :: function(&mutable value int) int {
    value += 5
    return value
}

main :: function() int {
    count := 1
    return call(function() int { return count }, bump(&mutable count))
}
# expect: 16
```

A capture of the collection a reference loop holds is a use of it, even inside the inline function:

```pyco
count :: function(get function() int) int {
    return get()
}

main :: function() int {
    values := [1, 2, 3]
    total := 0
    for &mutable value in values {
        total += count(function() int { return values.length() })   # expect error E1101 at "values"
        total += count(function() int { return value * 10 })
        value = 0
    }
    return total
}
```

`this` is captured as a copy of the value the method was called on:

```pyco
counter :: struct { step int }

each :: function(values []int, change function(int) int) []int {
    result := []int{}
    for value in values {
        result.push(change(value))
    }
    return result
}

counter.added :: function(values []int, bonus int) []int {
    return each(values, function(value int) int { return value + this.step + bonus })
}

main :: function() []int {
    tens := counter { .step = 10 }
    return tens.added([1, 2], 100)
}
# expect: [111, 112]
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
import math

apply :: function(values []float, transform function(float) float) []float {
    result := []float{}
    for value in values {
        result.push(transform(value))
    }
    return result
}

main :: function() ([]float, []int) {
    numbers := [3, -1, 2, -5]
    numbers.sort_by(abs)
    return apply([4.0, 9.0], math.sqrt), numbers
}
# expect: [2.0, 3.0], [-1, 2, 3, -5]
```

A trap inside a built-in called through its value is reported at the call through the value:

```pyco
apply :: function(value int, transform function(int) int) int {
    return transform(value)   # expect trap integer_overflow
}

main :: function() int {
    least := -2147483647 - 1
    return apply(least, abs)
}
```

```pyco
import math

apply :: function(transform function(int) int) int {
    return transform(4)
}

main :: function() int {
    return apply(math.sqrt)   # expect error E0506 at "math.sqrt"
}
```

```pyco
import math

main :: function() float {
    root := math.sqrt   # expect error E1103 at "math.sqrt"
    return root(4.0)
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

```pyco
apply :: function(value int, &transform function(int) int) int {   # expect error E1203 at "&"
    return transform(value)
}

main :: function() int {
    return 0
}
```

A function type is written only where a function value can be: as a parameter's own type, of a function, a method, an
inline function or another function type, or as an alias's right side used so
([16](16-type-definitions.md#aliases)). Anywhere else, a local's, a field's, an element's, a map's key or value, an
optional's or a result's value, or a function's result, no value of the type could ever be stored, so the type itself
is the error (E1103). An optional function parameter (`on_done ?function()`) is not in this version.

```pyco
main :: function() int {
    actions := [string: function(int) int]{}   # expect error E1103 at "function(int) int"
    return actions.length()
}
```
