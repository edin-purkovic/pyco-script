# 05 Functions

A function is defined once, at the module level, with every parameter and result typed. Every call is checked
against that definition: the number of arguments, each argument's type, how each is passed, and what is done with the
result. The signature is the contract the reader, the author and the compiler all rely on.

## Definitions

```grammar
function_definition = name "::" [ "async" ] "function" [ type_parameters ] parameters [ results ] block .
parameters          = "(" [ parameter { "," parameter } [ "," ] ] ")" .
parameter           = annotations [ "&" [ "mutable" ] ] name type .
results             = type | "(" type "," type { "," type } [ "," ] ")" [ "or" type_operand ] .
```

`name :: function(first int, second float) int { ... }` defines a function at the module level (E0212 inside a
function body). Its name is in snake_case, and like every module-level definition it may be called from anywhere in
the module, before or after it.

- **Parameters** are each a name and a type, in that order, separated by a space. A parameter without a type is an error
  (E0513): generics ([14](14-generics.md)) are how one function serves several types with its types declared.
  `name: type`, the spelling of several other languages, is an error (E0519) whose fix removes the colon.
- **Results** follow the parameter list: one type, or several in parentheses ([multiple results](#multiple-results)).
  A function with no result type returns nothing. A single result type in parentheses, `function() (int)`, is a second
  spelling of `function() int` and is an error (E0523) whose fix removes the parentheses. A result that another `or`
  follows keeps them, `(int or missing) or fault`, since without them it would be another type (*pending user review,
  AQ533*). `->` before the result type is an error (E0518) whose fix removes it. A function that may fail returns a
  result, `level or load_error`, and with several values `(layout, int) or parse_error`, where `or` belongs to the
  results ([08](08-optionals-and-results.md#results)).
- `fn`, `func`, `fun` and `def` in the place of `function` are an error (E0520) with a fix to `function`.
- **`async` before `function`** makes the function a coroutine, which can wait and is called with `await` or `async`
  ([23](23-coroutines.md#async-functions)).
- Parameter names obey the shadowing ban: two parameters of one function, or a parameter and a module-level
  definition, never share a name (E0201).
- **No overloading:** a module has one definition per name (E0201), so a call always means one function. There are no
  variadic functions. Default parameter values (E0516) and named arguments (E0517) are not in this version of the
  language; they can be added later without breaking any program.

```pyco
mix :: function(from float, to float, amount float) float {
    return from + (to - from) * amount
}

main :: function() float {
    return mix(10.0, 20.0, 0.25)
}
# expect: 12.5
```

```pyco
half :: function(value) int {   # expect error E0513 at "value"
    return value / 2
}

main :: function() int {
    return half(4)
}
```

```pyco
half :: function(value: int) int {   # expect error E0519 at ":" (3)
    return value / 2
}

main :: function() int {
    return half(4)
}
```

```pyco
half :: function(value int) -> int {   # expect error E0518 at "->"
    return value / 2
}

main :: function() int {
    return half(4)
}
```

```pyco
half :: function(value int) (int) {   # expect error E0523 at "(int)"
    return value / 2
}

main :: function() int {
    return half(4)
}
```

```pyco
absent :: enum { gone }

broken :: enum { worn(cost int) }

stock :: function(place int) int or absent {
    if place > 2 {
        fail absent.gone
    }
    return place * 10
}

look :: function(place int) (int or absent) or broken {
    if place < 0 {
        fail broken.worn(place)
    }
    return stock(place)
}

main :: function() ((int or absent) or broken, (int or absent) or broken, (int or absent) or broken) {
    return look(1), look(3), look(-1)
}
# expect: ok(ok(10)), ok(failed(absent.gone)), failed(broken.worn(-1))
```

```pyco
half :: fn(value int) int {   # expect error E0520 at "fn"
    return value / 2
}

main :: function() int {
    return half(4)
}
```

```pyco
spawn :: function(count int = 1) int {   # expect error E0516 at "= 1"
    return count
}

main :: function() int {
    return spawn(2)
}
```

## Calls

`name(argument, ...)` calls a function. The arguments are evaluated left to right, then the function runs.

- The number of arguments must equal the number of parameters (E0505), and each argument must have its parameter's
  type (E0506), the label naming the parameter. An untyped constant argument takes its parameter's type.
- Calling something that is not a function is an error (E0521).
- `name = value` inside an argument list is a named argument, which is not in this version (E0517).
- A call of a function that returns nothing is a statement, never a value; a call of one that returns several values
  is destructured. Using either as one value is an error (E0514). A returned value must be used
  ([04](04-statements.md#expression-statements)).
- Functions may call themselves and each other, directly or through others.

```pyco
fibonacci :: function(n int) int {
    if n < 2 {
        return n
    }
    return fibonacci(n - 1) + fibonacci(n - 2)
}

is_even :: function(n int) bool {
    return if n == 0 then true else is_odd(n - 1)
}

is_odd :: function(n int) bool {
    return if n == 0 then false else is_even(n - 1)
}

main :: function() (int, bool, bool) {
    return fibonacci(20), is_even(10), is_odd(7)
}
# expect: 6765, true, true
```

```pyco
square :: function(value int) int {
    return value * value
}

main :: function() int {
    return square(2, 3)   # expect error E0505 at "square(2, 3)"
}
```

```pyco
square :: function(value int) int {
    return value * value
}

main :: function() int {
    ratio := 0.5
    return square(ratio)   # expect error E0506 at "ratio"
}
```

```pyco
main :: function() int {
    count := 3
    return count(2)   # expect error E0521 at "count"
}
```

```pyco
spawn :: function(count int) int {
    return count
}

main :: function() int {
    return spawn(count = 3)   # expect error E0517 at "count = 3"
}
```

## Parameters

A parameter is passed in one of three ways, and the way is part of the signature:

| Parameter | What the function gets | Inside the function | At the call |
|---|---|---|---|
| `name type` | The argument's value | Read-only (E0507) | Any expression of the type |
| `&name type` | Read access to the argument, never copied | Read-only (E0512) | Any expression of the type, unmarked |
| `&mutable name type` | The caller's variable itself | Read and written | `&mutable variable` |

- **By value.** A parameter is read-only in its function: assigning it is an error (E0507), whose note offers
  `&mutable` if the caller's variable should change, or a new local. A function that seems to change its argument but
  does not is a classic mistake, and this rule turns it into a diagnostic.
- **`&` (read-only reference).** The function reads the argument without a copy being made. That is a promise about
  cost, not about behavior: a `&` parameter behaves exactly like a by-value one. The argument needs no marker and may be
  any expression, including a temporary such as `b + 1`. Assigning a `&` parameter is an error (E0512) whose note offers
  `&mutable`.
- **`&mutable` (mutable reference).** The function reads and writes the caller's variable. The argument is marked at
  the call, `swap(&mutable first, &mutable second)`, so a reader sees where a mutation happens:
  - A missing marker is an error (E0508) whose fix inserts it.
  - A bare `&` before an argument, C's and Rust's way of passing a reference, is an error (E0522) at any parameter.
    Its fix writes `&mutable` for a `&mutable` parameter and removes the `&` for any other.
  - A marker on an argument whose parameter is not `&mutable` is an error (E0509); a `&` parameter takes no marker.
  - The argument must be a variable that can be assigned, or a field of one: a local or a `&mutable` parameter of the
    calling function, or a path into one ([11](11-values-and-references.md#exclusivity)) (E0510 for anything else,
    such as a literal, an expression, a constant, a by-value or `&` parameter, or a loop variable).
- **Exclusivity.** A variable passed as `&mutable` may not also be passed, in the same call, as another `&mutable`
  argument or to a `&` parameter (E0511): the function would see one variable under two names, one of them changing
  under the other. Passing it by value as well is allowed, because that value is copied, in order, before the call
  runs. **Nor may a later argument of the call change what an earlier one passed by reference**: an argument passed
  `&` or `&mutable` is the caller's variable itself when the function runs, so a `&mutable` argument of a call inside a
  later argument, `f(&mutable count, bump(&mutable count))`, is E0511 too, at that write. A later argument that only
  reads the variable, and a write in an argument before the reference, `f(bump(&mutable count), &mutable count)`, are
  allowed. [11](11-values-and-references.md#exclusivity) gives the rule for fields and elements, which it calls paths.
- **Unused parameters.** A parameter the function never reads is a warning (W0501). A `&mutable` parameter that is
  only assigned counts as used, and a name starting with `_` is exempt, for parameters a signature requires but a body
  does not need.

```pyco
swap :: function(&mutable first int, &mutable second int) {
    held := first
    first = second
    second = held
}

sum_squares :: function(&left int, &right int) int {
    return left * left + right * right
}

main :: function() (int, int, int) {
    a := 1
    b := 2
    swap(&mutable a, &mutable b)
    return a, b, sum_squares(a, b + 1)
}
# expect: 2, 1, 8
```

```pyco
countdown :: function(steps int) int {
    steps -= 1   # expect error E0507 at "steps"
    return steps
}

main :: function() int {
    return countdown(3)
}
```

```pyco
clear :: function(&value int) {
    value = 0   # expect error E0512 at "value"
}

main :: function() int {
    count := 5
    clear(count)
    return count
}
```

```pyco
reset :: function(&mutable value int) {
    value = 0
}

main :: function() int {
    count := 5
    reset(count)   # expect error E0508 at "count"
    return count
}
```

```pyco
reset :: function(&mutable value int) {
    value = 0
}

main :: function() int {
    count := 5
    reset(&count)   # expect error E0522 at "&"
    return count
}
```

```pyco
double :: function(value int) int {
    return value * 2
}

main :: function() int {
    count := 5
    return double(&mutable count)   # expect error E0509 at "&mutable"
}
```

```pyco
reset :: function(&mutable value int) {
    value = 0
}

main :: function() int {
    reset(&mutable 5)   # expect error E0510 at "5"
    return 1
}
```

```pyco
swap :: function(&mutable first int, &mutable second int) {
    held := first
    first = second
    second = held
}

main :: function() int {
    count := 5
    swap(&mutable count, &mutable count)   # expect error E0511 at "count" (2)
    return count
}
```

A later argument may read what an earlier one passes by reference, and an earlier argument may change it, but a later
one may not change it:

```pyco
bump :: function(&mutable value int) int {
    value += 1
    return value
}

add_into :: function(&mutable total int, amount int) int {
    total += amount
    return total
}

main :: function() (int, int, int) {
    count := 1
    first := add_into(&mutable count, count + 10)
    second := add_into(&mutable count, bump(&mutable count))   # expect error E0511 at "count" (2)
    return first, second, count
}
```

```pyco
bump :: function(&mutable value int) int {
    value += 1
    return value
}

add_into :: function(amount int, &mutable total int) int {
    total += amount
    return total
}

main :: function() (int, int) {
    count := 1
    second := add_into(bump(&mutable count), &mutable count)
    return second, count
}
# expect: 4, 4
```

```pyco
update :: function(delta float, _frame int) float {
    return delta * 2.0
}

ignore :: function(value int) int {   # expect warning W0501 at "value"
    return 0
}

main :: function() (float, int) {
    return update(0.5, 7), ignore(3)
}
# expect: 1.0, 0
```

## Returns

`return` ends the function. In a function with no result type it stands alone, and falling off the end of the body
returns too. In a function with results it carries a value for each of them.

- A `return` without a value in a function with results is an error (E0502), and so is a `return` with a value in a
  function without one (E0503). A returned value of the wrong type is an error (E0316), and the wrong number of values
  is an error (E0504).
- **Every path returns.** In a function with results, the body must end in a terminating statement, or it could
  reach its end with nothing to return (E0501, reported at the body's closing `}`). A terminating statement is:
  a `return` or a `fail` ([08](08-optionals-and-results.md#results)); a block whose last statement is terminating; an
  `if` with an `else` whose every branch is terminating; or a `while { }` or `while true { }` that no `break` leaves.

```pyco
first_square_above :: function(limit int) int {
    value := 1
    while {
        if value * value > limit {
            return value
        }
        value++
    }
}

main :: function() int {
    return first_square_above(50)
}
# expect: 8
```

```pyco
sign :: function(value int) int {
    if value > 0 {
        return 1
    } else if value < 0 {
        return -1
    }
}   # expect error E0501 at "}"

main :: function() int {
    return sign(3)
}
```

```pyco
reset :: function() {
    return 0   # expect error E0503 at "0"
}

main :: function() int {
    reset()
    return 1
}
```

### Multiple results

A function may return several values: its result types are listed in parentheses, and `return` gives one value for
each, in order.

- `return first, second` must match the list exactly, in number (E0504) and type (E0316). `return other()` forwards
  the results of a call whose result list is identical.
- The results are received by destructuring: `low, high := bounds()` declares a local for each, and
  `low, high = bounds()` assigns existing ones. The number of names must equal the number of results (E0515), and
  `_` drops one.
- Several results are not one value: they can't be bound to one name, passed on as the arguments of another call
  (`show(bounds())`), or used inside an expression. Each of these is an error (E0514).

```pyco
divide :: function(value int, divisor int) (int, int) {
    return value / divisor, value % divisor
}

forward :: function(value int) (int, int) {
    return divide(value, 4)
}

main :: function() (int, int, int) {
    quotient, remainder := divide(17, 5)
    whole, _ := forward(10)
    quotient, remainder = remainder, quotient
    return quotient, remainder, whole
}
# expect: 2, 3, 2
```

```pyco
bounds :: function() (int, int) {
    return 1   # expect error E0504 at "return 1"
}

main :: function() int {
    low, high := bounds()
    return low + high
}
```

```pyco
bounds :: function() (int, int) {
    return 1, 9
}

main :: function() int {
    pair := bounds()   # expect error E0514 at "bounds()"
    return pair
}
```

```pyco
bounds :: function() (int, int) {
    return 1, 9
}

main :: function() int {
    low, middle, high := bounds()   # expect error E0515 at "low, middle, high"
    return low + middle + high
}
```

## Limits the host sets

Three traps depend on how the host configured the VM. With the traps host functions raise
([20](20-the-host.md#host-traps)), they are the only traps whose occurrence the host decides; every other result of a
program is fixed by this specification. Both limits below are counted as the source writes the program, so they trap at
the same place at every optimization level ([20](20-the-host.md#steps-and-depth)).

- **`stack_overflow`.** A call that would nest deeper than the host's recursion limit traps with `stack_overflow`
  instead of being made. Depth counts the calls of script functions as written, inlined ones included.
- **`budget_exhausted`.** A host may give each entry a budget of execution steps: one step is one iteration of a loop
  body, one call of a script function, or one pair of array elements compared by `==`, `!=`, `contains` or
  `index_of`, as the source writes them, and a `sort` is charged by its length before it starts
  ([20](20-the-host.md#steps-and-depth)). When the budget runs out, the entry traps with `budget_exhausted`, a
  comparison or a sort at itself. That is how a host stops a loop or a recursion that never ends; without a budget,
  such a program runs until the host interrupts it, from another thread, which traps it with `budget_exhausted` at its
  next step, call or compared pair. The budget bounds steps, never time or the bytes a program moves: a copy, an append
  and a fixed array's walk count none ([20](20-the-host.md#steps-and-depth)). *Pending user review (plans/007-boundary
  06):* so a host that must bound time gives the entry a budget of work beside it ([20](20-the-host.md#work)), whose end
  is the same trap, or interrupts it; and the trap's message says which of the budgets ran out, or that the entry was
  interrupted.
- **`out_of_memory`.** A value, or a call's frame, that needs memory the host's allocator does not give (an array
  that grows, a string that is built, the registers of a call) traps with `out_of_memory`, a call's at the call. When
  that happens is the host's allocator's decision, which may refuse at any size; an array past the most it holds
  ([09](09-arrays-and-maps.md#operations)) traps so whatever the allocator would give, as the example's does.

```pyco
forever :: function() int {
    return forever() + 1   # expect trap stack_overflow
}

main :: function() int {
    return forever()
}
```

```pyco
main :: function() int {
    count := 0
    while { count = wrapping_add(count, 1) }   # expect trap budget_exhausted
}
```

```pyco
main :: function() int {
    values := []int{}
    values.reserve(int64(3_000_000_000))   # expect trap out_of_memory
    return values.length()
}
```
