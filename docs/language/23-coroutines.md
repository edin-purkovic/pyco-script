# 23 Coroutines

A coroutine is a function that can wait: for the next frame, a duration, an event, or another coroutine, without
holding up the host while it waits. A door opens over several frames, an enemy patrols between waypoints, a level loads
in the background. Each is written top to bottom as the steps it takes, with `await` where it waits.

Pyco's coroutines are stackless. An async function compiles to a state machine whose state is a value of a size the
compiler knows: its locals, where it stopped, and the states of what it is waiting for. The state is stored where its
caller or the host puts it, never on a stack of its own, and there is no garbage collector. Nothing that can dangle is
kept in it, so a suspended state is plain data a host can save. The language holds no notion of time: frames, steps,
durations and events are things a host provides, as awaitables ([below](#host-awaitables)).

## Async functions

```grammar
async_function_definition = name "::" "async" "function" [ type_parameters ]
                            "(" [ parameter { "," parameter } [ "," ] ] ")" [ results ] block .
await_expression          = "await" unary .
start_expression          = "async" call .
task_type                 = "async" "[" [ results ] "]" .
```

`load :: async function(id int) level { ... }` defines an async function. `async` stands before `function`, where 06
puts a method's `mutable` ([06](06-structs-and-methods.md#methods)), and a method is made async the same way:
`door.report :: async function() float`. An async function may be generic (`later :: async function[T](value T) T`),
since every instance's state has a size known at compile time.

- **Its parameters are by value only.** A `&` or `&mutable` parameter, a span or a function value refers to memory in
  its caller's frame, which a suspended coroutine would outlive. Each is an error at the parameter (E2306).
- **It is called only with `await` or `async`.** `await load(3)` runs it in place ([below](#awaiting-in-place)) and
  `async load(3)` starts it as a task ([below](#tasks)). A plain call `load(3)` is an error (E2301), the commonest
  coroutine mistake. Inside an async function its fix inserts `await`, marked `machine`. Elsewhere there is no fix,
  since `await` may not go there, and the note says to make the calling function async. In a constant expression the
  call is E1801 instead ([below](#not-in-this-version)).
- **`await` appears only inside an async function** (E2302), whose note says to make that function async. An inline
  function ([12](12-functions-as-parameters.md)) is never async, so an `await` inside one is E2302 as well, and a
  constant can't await anything.
- **Results and `return`** are as in any function ([05](05-functions.md#returns)). `await` gives the results:
  `level := await load(3)`, `low, high := await bounds()`. A result must be used, as any call's must
  ([04](04-statements.md#expression-statements)).
- **`main` may be async.** The example runner then drives it to its end, one turn at a time
  ([README](README.md#the-runners-test-host)): the test host's `test.turns(count)` waits `count` turns.

```pyco
import test

countdown :: async function(from int) int {
    remaining := from
    while remaining > 0 {
        await test.turns(1)
        remaining--
    }
    return from * 10
}

main :: async function() int {
    return await countdown(3) + 1
}
# expect: 31
```

`main` starts, runs `countdown` in place, and waits at the first `test.turns(1)`. The runner then resumes it once a
turn. In turn 3 `countdown` returns 30, and `main` returns 31.

```pyco
import test

pause :: async function() {
    await test.turns(1)
}

main :: async function() int {
    pause()   # expect error E2301 at "pause()"
    return 1
}
```

```pyco
import test

pause :: async function() {
    await test.turns(1)
}

main :: function() int {
    await pause()   # expect error E2302 at "await"
    return 1
}
```

```pyco
fill :: async function(&mutable values []int) {   # expect error E2306 at "&mutable values"
    values.push(1)
}

main :: function() int {
    return 1
}
```

## Awaiting in place

`await f()` runs `f` as part of the function that awaits it. Nothing is started and nothing is allocated: `f`'s state is
a field of its caller's state, so a chain of in-place awaits is one state, sized at compile time. When `f` waits, its
caller waits with it. When `f` returns, the caller goes on with `f`'s results.

- **`await` binds as a unary operator** ([03](03-scalars-and-operators.md#precedence)), with the same precedence as `-`
  and `!`: `await f() + 1` is `(await f()) + 1`. 03's `unary` production gains `await` beside `-`, `!` and `~`.
- **What it takes:** a call of an async function or method, which runs in place; a task ([below](#tasks)), which it
  waits for; or a `race()` of tasks ([below](#race)). Anything else is an error (E2310), and so is `async` before a call
  of a function that is not async.
- **Every `await` is a suspension point**, whether or not it ends up waiting. That is where the rules about what may be
  live ([below](#what-may-be-live-across-an-await)) and about cancellation ([below](#cancellation)) apply.
- **A cycle of in-place awaits is an error** (E2305). If `f` awaits `g` in place and `g` awaits `f`, each state would
  hold the other, a state of infinite size. That holds for direct recursion, for mutual recursion and for recursion
  through generic instances alike.
  - The error is at the `await` that closes the cycle: the one whose callee comes first of the cycle's functions, taking
    files in path order and each file in source order. It carries a label on each other `await` of the cycle.
  - Its fix is `await async f(...)`, marked `manual`. That starts a task, which allocates its own state, so the
    recursion is visible and costs what it says. It is not `machine`, because a task starts behind the ones already
    ready ([below](#the-order-tasks-run-in)), and that can change the order of what the program logs and emits.

```pyco
import test

later :: async function[T](value T) T {
    await test.turns(1)
    return value
}

main :: async function() (int, string) {
    number := await later(3)
    name := await later("ana")
    return number, name
}
# expect: 3, "ana"
```

```pyco
countdown :: async function(count int) int {
    if count == 0 {
        return 0
    }
    return await countdown(count - 1) + 1   # expect error E2305 at "await countdown(count - 1)"
}

main :: async function() int {
    return await countdown(3)
}
```

```pyco
countdown :: async function(count int) int {
    if count == 0 {
        return 0
    }
    return await async countdown(count - 1) + 1
}

main :: async function() int {
    return await countdown(3)
}
# expect: 3
```

```pyco
twice :: function(value int) int {
    return value * 2
}

main :: async function() int {
    return await twice(2)   # expect error E2310 at "twice(2)"
}
```

## Tasks

### Starting a task

`job := async load(3)` starts `load` as a **task**, which runs alongside the code that started it and is given its own
state, allocated from the host's allocator. The starting code goes on at once. The new task runs when its turn comes
([below](#the-order-tasks-run-in)), and `await job` later waits for it and gives its results.

- **The type of `async f()` is `async[R]`**, where `R` is written as `f`'s results are in its definition
  ([05](05-functions.md#definitions)): `async[int]` for one result, `async[(int, bool)]` for several, and `async[]` for
  none. The type has no name in the universe scope, since `async` is a keyword.
- **A task starts only inside an async function** (E2304), and the task that started it **owns** it. The owner is the
  task the starting function runs in, not the function itself, so a function awaited in place may return a task it
  started, and the task goes on running under the caller's task. The note on E2304 says to make the function async, or
  to have the host start an entry ([below](#async-entries)).
- **A started task must be used.** `async f()` as a statement is an error (E2303). Its fix writes `_ = async f()`,
  marked `machine`, which starts the task on purpose and drops its handle. The task is still owned and still cancelled
  with its owner, and its state is freed the moment it finishes ([below](#memory)).
- **A task's end ends its children.** When a task ends, by returning or by being cancelled, every task it owns that is
  still running is cancelled ([below](#cancellation)). No task outlives its owner, so a script's tasks always form a
  tree under the entry that started the first one.

```pyco
import test

pause :: async function() {
    await test.turns(1)
}

main :: async function() int {
    async pause()   # expect error E2303 at "async pause()"
    return 1
}
```

```pyco
import test

pause :: async function() {
    await test.turns(1)
}

main :: function() int {
    _ = async pause()   # expect error E2304 at "async"
    return 1
}
```

### Awaiting a task

`await job` waits until the task finishes, then gives its results.

- **An `await` takes the result.** Every task waiting when it finishes gets a copy of its results, in the order they
  began waiting. The task is then **gone**, and a later `await` of any copy of its handle **traps with `task_gone`**. A
  task that has already finished, with its results not yet taken, gives them at once without waiting.
- **A cancelled task is gone too.** Awaiting it traps with `task_gone`, and so does a task that was waiting for it when
  it was cancelled, as soon as that task runs again.
- **What a task has**, as built-in methods like an array's `push`, so they take no names:

| Method | What it does |
|---|---|
| `cancel()` | Cancels the task and every task under it ([below](#cancellation)). On a finished task whose results are not yet taken, it drops them, and the task is gone. On a gone task it does nothing |
| `done()` | `true` when the task no longer runs: it has finished, or it is gone |
| `gone()` | `true` exactly when an `await` of the task would trap with `task_gone`: it was cancelled, or an `await` already took its results |

A script that needs to know why a task is gone keeps track of that itself. Code that may meet a gone task asks first:
`if !job.gone() { level := await job }`.

```pyco
import test

compute :: async function() int {
    await test.turns(1)
    return 21
}

check :: async function(job async[int]) int {
    return await job * 2
}

main :: async function() (int, int) {
    job := async compute()
    other := async check(job)
    mine := await job
    return mine, await other
}
# expect: 21, 42
```

`main` and `check` both wait for `job`, so both get 21 when it finishes in turn 1.

```pyco
double :: async function(value int) int {
    return value * 2
}

main :: async function() (bool, bool, bool, bool, int) {
    job := async double(4)
    before := job.done()
    value := await job
    nothing := async[int]{}
    return before, job.done(), job.gone(), nothing.gone(), value
}
# expect: false, true, true, true, 8
```

```pyco
double :: async function(value int) int {
    return value * 2
}

main :: async function() int {
    job := async double(4)
    first := await job
    second := await job   # expect trap task_gone
    return first + second
}
```

### Memory

A task's state is freed when it has finished and its results have been taken by an `await`, or when it finishes if it
was started as `_ = async f()`, or when its cleanup has run if it was cancelled. A task that finishes without anyone
taking its results keeps them until its owner ends. So the memory under an owner is bounded by the tasks it still runs
and by the results it has not yet taken. A root that starts a task every frame and awaits each one stays the same
size.

### What a task handle is

`job` is a **handle**: a value that names one task and owns nothing. Values are copied (D7), and so is a handle. The
owner is what keeps a task, never a copy of its handle.

- **A handle is two 64-bit words:** its root's identity, unique for the program's run, and the task's serial, unique
  within its root. No two tasks of a program's run have equal handles, and a handle is never reused, so a gone task is
  detected, never mistaken for another one. At a billion tasks a second, 64 bits of serial last for centuries, so
  there is no limit to reach.
- **A handle names a task of one root**, the entry the task was started under ([below](#async-entries)). Used under
  another root, or in an entry that is not a root's, a handle names nothing: it is gone there.
- **Its default value is the zero handle,** `async[int]{}`, all zero bits, which names no task: it is gone.
- **Equality and keys.** Handles compare with `==` and `!=`, equal when both words are, which is when they name the
  same task. A handle is `hashable`, so it can be a map key ([14](14-generics.md#constraints)). There is no ordering.
- **Where it can be:** in locals, fields, arrays, maps and a script's state struct; it is shareable, two 64-bit words
  ([20](20-the-host.md#host-layouts)).
- **Its text form** is its type and the task's serial within its root: the tasks of a root, waits on host awaitables
  among them, are numbered from 1 in the order they start, and the zero handle is 0, so the text forms are
  `async[int](1)` and `async[int](0)` ([10](10-strings.md#the-text-form-of-a-value)). Handles of two roots may share a
  text form and still be unequal.

```pyco
double :: async function(value int) int {
    return value * 2
}

main :: async function() string {
    first := async double(1)
    second := async double(2)
    _ = await first
    _ = await second
    nothing := async[int]{}
    return "{first} {second} {nothing}"
}
# expect: "async[int](1) async[int](2) async[int](0)"
```

## race

`index, value := await runners.race()` waits for the first of an array of tasks of one type to finish. It returns that
task's index and its results, and **cancels every other task of the array**.

- **`race()` is a built-in async method of `[]async[R]`.** It is awaited in place like any async method, or started
  with `async` as a task of type `async[(int, ...)]`. Its results are the index, then the winner's results: `int` for
  tasks of `async[]`, `(int, T)` for tasks of `async[T]`.
- **The winner** is the first task of the array to finish. When several have already finished at the call, it is the
  one with the lowest index among them. Its results are taken, as an `await` takes them.
- **The losers** are cancelled in index order, each with every task under it ([below](#cancellation)). An element equal
  to the winner is the winner, never a loser.
- **`race()` on an empty array traps with `array_empty`**, as `pop()` does ([09](09-arrays-and-maps.md#operations)),
  rather than waiting forever. An element that is already gone at the call traps with `task_gone`, as awaiting it
  would. When every element becomes gone while the race waits, without one finishing, the race traps with `task_gone`.
- There is no `all`: starting several tasks and awaiting each in turn already runs them together, with their results in
  a fixed order (`a := async f()`, `b := async g()`, then `x := await a`, `y := await b`).

```pyco
import test

arrive :: async function(name string, turns int) string {
    defer { test.log("{name} leaves") }
    await test.turns(turns)
    return name
}

main :: async function() (int, string) {
    runners := [async arrive("ana", 3), async arrive("bo", 1), async arrive("cy", 2)]
    index, winner := await runners.race()
    return index, winner
}
# expect log: "bo leaves"
# expect log: "ana leaves"
# expect log: "cy leaves"
# expect: 1, "bo"
```

`bo` finishes in turn 1 and wins. `ana` and `cy` are cancelled in index order, and their `defer`s run before `main` runs
again.

```pyco
main :: async function() int {
    runners := []async[int]{}
    index, _ := await runners.race()   # expect trap array_empty
    return index
}
```

## The order tasks run in

The tasks under one root run one at a time, in an order this section fixes, so a program's results never depend on how
the host schedules its own work (D6).

- **A root has a ready queue.** A task is ready when it can run. It joins the back of the queue when it is started, when
  the task it waits for finishes or is cancelled, when the race it waits on is decided, and when the host completes the
  awaitable it waits on ([below](#host-awaitables)). Tasks made ready by one event join in the order they began
  waiting.
- **A task runs until it suspends or ends.** It suspends at an `await` that has to wait. Then the task at the front of
  the queue runs.
- **An entry of the root runs ready tasks until the queue is empty**, then returns to the host
  ([below](#async-entries)). The root waits for the host only when nothing under it is ready. Awaiting an awaitable
  suspends that one task, never the root. A root left unfinished with no host wait pending can never be woken, and
  traps ([below](#a-root-nothing-can-wake)).
- **What the host completes between two entries** becomes ready in the order the host completed it.

```pyco
import test

tick :: async function(name string, every int, times int) int {
    for count in 1 ..= times {
        await test.turns(every)
        test.log("{name} {count}")
    }
    return times
}

main :: async function() int {
    fast := async tick("fast", 1, 3)
    slow := async tick("slow", 2, 2)
    return await fast + await slow
}
# expect log: "fast 1"
# expect log: "slow 1"
# expect log: "fast 2"
# expect log: "fast 3"
# expect log: "slow 2"
# expect: 5
```

`slow` began its wait for turn 2 in the first entry, before `fast` began its own in turn 1, so in turn 2 `slow` runs
first.

```pyco
import test

announce :: async function(value int) {
    await test.turns(value)
    emit test.happened(value)
}

main :: async function() int {
    later := async announce(2)
    sooner := async announce(1)
    emit test.happened(0)
    await later
    await sooner
    return 3
}
# expect emitted: test.happened(0), test.happened(1), test.happened(2)
# expect: 3
```

## A root nothing can wake

Only a host awaitable's completion resumes a root ([below](#async-entries)). So a root whose entry ends unfinished,
with no wait on a host awaitable pending under it, can never run again. Every task in it waits on another task or on a
race: the waits form a cycle, or a chain that ends in one. That is the classic coroutine bug, and the host would
otherwise keep the root forever with no word of why.

- **Such an entry traps with `deadlock`.** When an entry of a root has run the root's ready tasks, the root has not
  finished, and no wait on a host awaitable is pending under it, the entry stops with that trap instead of returning.
- **The trap is reported at the `await` where the root's own task waits**, the innermost of its chain of in-place
  awaits. Its report names every waiting task and what each one awaits.
- **A root waiting on an awaitable that never finishes** (`test.never()`) is not deadlocked: the host could still
  finish it, and whether it ever will is the host's knowledge, not the language's.
- **A cycle needs shared state.** A task learns handles from its arguments and from the results it awaits, and never
  holds its own. So, without a handle kept somewhere tasks share (a state struct, or the host), no task can learn the
  handle of one that waits on it, and no cycle can form. The example keeps one with the test host.

```pyco
import test

partner :: async function() int {
    myself := test.kept()
    return await myself + 1
}

main :: async function() int {
    job := async partner()
    test.keep(job)
    return await job   # expect trap deadlock
}
```

`partner` reads back its own handle and waits for itself. `main` waits for `partner`, nothing waits on the host, and
the first entry ends with nothing ready, so it traps.

## Cancellation

`job.cancel()` cancels a task: it stops, and its cleanup runs, which is how a coroutine that holds something (a
reservation, a sound, a lock on a door) lets go of it.

- **At once, `cancel()` marks** the task and every task under it as cancelled. From then each is gone (`done()` and
  `gone()` are true), and none of them runs again except for its cleanup. `cancel()` returns normally.
- **The cleanup runs before any other task runs:** when the running task next suspends or ends. A cancelled task's
  cleanup cancels its children first, the last one started first, each deepest first. Then it runs the task's pending
  `defer` blocks, innermost first ([04](04-statements.md#defer)): those of the functions it was running in place, from
  the innermost function out. A task waiting on an awaitable has the awaitable cancelled ([below](#host-awaitables)).
  Cancellations run their cleanups in the order `cancel()` was called.
- **Cancellation is never in the middle of an expression,** so a `defer` never runs inside the statement that
  cancelled, and never inside another task's code.
- **The running task can be cancelled**, through a copy of an ancestor's handle. It then goes on until its next `await`,
  where it stops instead of evaluating the operand, and its cleanup runs. A cancelled running task that returns before
  it reaches another `await` still ends cancelled: its results are dropped, and an `await` of it traps with
  `task_gone`.
- **A task that returns** first evaluates its results, then cancels its children that are still running, the last one
  started first, each deepest first. Then its pending `defer` blocks run, and then it finishes. A task's cleanup always
  comes after its children's, whether it was cancelled or returned.
- **A `defer` block can't wait or start a task:** `await` and `async` in one are errors (E2308). A cleanup must finish
  without suspending, or a cancellation could itself be waited on forever, and a task started while its owner ends
  would have no owner. A `defer` that traps stops the entry, as any trap does.

```pyco
import test

child :: async function(name string) {
    defer { test.log("{name} cleans up") }
    await test.never()
}

parent :: async function() {
    defer { test.log("parent cleans up") }
    _ = async child("first")
    _ = async child("second")
    await test.never()
}

main :: async function() bool {
    job := async parent()
    await test.turns(1)
    job.cancel()
    test.log("cancel returned")
    await test.turns(1)
    return job.gone()
}
# expect log: "cancel returned"
# expect log: "second cleans up"
# expect log: "first cleans up"
# expect log: "parent cleans up"
# expect: true
```

```pyco
import test

background :: async function() {
    defer { test.log("background stopped") }
    await test.never()
}

main :: async function() int {
    defer { test.log("main done") }
    _ = async background()
    await test.turns(1)
    return 7
}
# expect log: "background stopped"
# expect log: "main done"
# expect: 7
```

```pyco
import test

main :: async function() int {
    defer {
        await test.turns(1)   # expect error E2308 at "await"
    }
    return 1
}
```

## Traps

**A trap under a root stops the whole entry:** the root and every task under it, with no `defer` blocks run, as every
trap stops its entry ([README](README.md#normative-terms)). The host gets the trap. A root that trapped can't be resumed
or cancelled, only destroyed ([below](#ending-a-root)).

## What may be live across an await

A suspended task's state may move between entries, and while it is suspended the host and other tasks run. So **no
reference is live across an `await`**, which keeps a suspended state free of anything that could dangle. A
reference is:

- a `&` or `&mutable` argument, a span argument, or a function value argument, from where it is evaluated until its
  call returns. An `await` later in the same call's arguments is an error, and so is one in the arguments of a mutable
  method whose receiver was already evaluated: `this.items.push(await next())`. The fix is to await into a local first;
- the element of a `for &item` or `for &mutable item` loop, through the loop's body
  ([09](09-arrays-and-maps.md#iteration)). An `await` in such a body is an error. A by-value `for` loop iterates a
  snapshot ([09](09-arrays-and-maps.md#iteration)) and may await;
- in a mutable async method, `this` ([below](#async-methods)). A compound assignment whose target is reached through
  `this` reads the target before its value and writes it after ([04](04-statements.md#assignment)), so an `await` in
  its value is an error: `this.angle += await step()` would overwrite what the host wrote while it waited.

Each case is an error at the `await` (E2307), with a label on the reference. This list is what the verifier checks at
each suspension point, along with the parameter rule (E2306), and nothing else is a reference.

```pyco
import test

amount :: async function() int {
    await test.turns(1)
    return 2
}

add :: function(&mutable target int, value int) {
    target += value
}

main :: async function() int {
    total := 1
    add(&mutable total, await amount())   # expect error E2307 at "await"
    return total
}
```

```pyco
import test

main :: async function() int {
    values := [1, 2]
    for &mutable value in values {
        await test.turns(1)   # expect error E2307 at "await"
        value++
    }
    return values[0]
}
```

```pyco
import test

door :: struct { angle float }

step :: async function() float {
    await test.turns(1)
    return 90.0
}

door.swing :: mutable async function() {
    this.angle += await step()   # expect error E2307 at "await"
}

main :: function() int {
    return 1
}
```

## Async methods

- **A plain async method's `this` is a read-only copy** of its receiver, taken at the call. 06's `this` is a reference
  to the receiver ([06](06-structs-and-methods.md#methods)), and a reference can't be held across an `await`. A copy
  can, and it reads as the value was when the method was called.
- **A `mutable` async method** (`door.swing :: mutable async function()`) changes its receiver over time, as a game
  object's coroutine must (`this.angle += step` each frame). Because of that, it is allowed in exactly two ways:
  - as an entry, which the host starts and resumes with `this` bound to the state struct at every entry
    ([below](#async-entries));
  - awaited in place by another `mutable` async method on the same `this`: `await this.other()`.

  Starting one as a task, or calling one on anything but `this`, is an error (E2309).
- **`this` is exclusive between two suspension points**, as in any entry ([20](20-the-host.md#state)), and is not held
  across one: after an `await`, `this` reads the state as it now is, which the host or another entry may have written in
  between. Rebinding it at each entry is sound because each entry has an exclusive `this`, and the state may even have
  moved since the last one.

```pyco
import test

counter :: struct { value int }

counter.report :: async function() int {
    await test.turns(1)
    return this.value
}

main :: async function() (int, int) {
    tally := counter { .value = 1 }
    job := async tally.report()
    tally.value = 5
    return await job, tally.value
}
# expect: 1, 5
```

```pyco
import test

door :: struct { angle float }

door.swing :: mutable async function() {
    await test.turns(1)
    this.angle += 90.0
}

main :: async function() float {
    front := door{}
    await front.swing()   # expect error E2309 at "front.swing()"
    return front.angle
}
```

## The host

### Async entries

An async function or method can be an entry point ([20](20-the-host.md#entry-points)), and is how coroutines begin: a
script can start a task only from inside a coroutine, so the first one is started by the host. Its registration says
it is async, and an entry whose kind does not match its registration is E2007.

- **The root.** An async entry's state, its **root**, is a value of the size and alignment reflection gives
  ([20](20-the-host.md#reflection)). The host allocates it and keeps it between entries. The tasks the entry starts hang
  off the root, their states allocated from the host's allocator.
- **Starting.** The host starts the entry with its arguments, as one entry. The entry runs the root's ready tasks
  ([above](#the-order-tasks-run-in)) and returns when none is ready, saying whether the root has finished. When it has,
  the entry's results come with it.
- **Resuming.** Once the host has completed an awaitable the root waits on, it resumes the root, as another entry, with
  the step budget it passes. Each entry is exclusive: nothing else runs on the root while it does.
- **A mutable async method as an entry** gets `this` bound to the state struct the host passes at each entry, which may
  be at a new address each time ([above](#async-methods)).

### Host awaitables

A host function declared **`awaitable`**, such as `scene.next_frame()` or `scene.wait(seconds float)`, returns a task
type, `async[R]`. Calling one starts a wait: a task of the calling task's root, which the host finishes with a result
of `R`. A script awaits it as any task, `await scene.wait(0.5)`, and can race it.

- It is called only inside an async function (E2304), like `async f()`. Called as a statement, it drops its task
  (E2303), and the error then also offers a fix that inserts `await`, marked `manual`, since waiting is what such a
  statement usually meant.
- **The host completes a wait only between entries**, never from inside a host function called by script. Then it
  resumes the root.
- **An awaitable provides a cancel callback,** which the VM calls when the waiting task is cancelled, during the
  cleanup ([above](#cancellation)). The callback must not run script.
- The test host's `test.turns(count)` finishes `count` turns after the turn it was called in, and `test.never()` never
  finishes ([README](README.md#the-runners-test-host)).

```pyco
import test

main :: async function() int {
    wait := test.turns(2)
    await test.turns(1)
    test.log("turn 1")
    await wait
    test.log("turn 2")
    return 2
}
# expect log: "turn 1"
# expect log: "turn 2"
# expect: 2
```

`wait` begins in turn 0 and finishes in turn 2, while `main` waits for turn 1 in between.

```pyco
import test

main :: async function() int {
    test.turns(1)   # expect error E2303 at "test.turns(1)"
    return 1
}
```

### Ending a root

A root ends when its entry returns finished. A suspended root can also be ended by the host, in one of two ways:

- **cancelling it**, as an entry with the budget the host passes: the root's tasks are cancelled as one task's children
  are, the last one started first and each deepest first, and then the root's own pending `defer` blocks run;
- **destroying it**, which runs no script and no `defer` blocks, as after a trap. This is the only way to end a root
  that trapped.

### Steps, depth and events

- **The step budget is per entry** ([20](20-the-host.md#steps-and-depth)): each resume gets the budget the host passes.
  A cleanup's steps count against the entry it runs in.
- **Depth** on an entry starts, for each task it runs, at the length of that task's chain of in-place awaits, each async
  function in the chain counting as one call as written. Calls are counted from there as in any entry.
- **Events** keep 20's promise ([20](20-the-host.md#events-and-emit)): the events of one root reach the sink in the
  order they were emitted, across all its entries, with its tasks emitting in the order of
  [above](#the-order-tasks-run-in).
- **What the host API refuses:** an awaitable that is also `may_call_script`, since an awaitable completes only between
  entries and so never runs script inside a host call; an awaitable whose result is not a task type; a completion made
  during an entry; an async function as a batch, since a batch is a loop of calls ([20](20-the-host.md#batches)) and
  per-element suspension would need a state per element; and resuming or cancelling a root that has finished or
  trapped.

## Saving a suspended state

**A suspended root is plain data.** It holds values, strings, arrays and maps through their type's own copy
([20](20-the-host.md#host-layouts)), task handles, where each task stopped, and the states nested in it. The rules
above leave nothing in it that points into memory it does not own, so a host can write it out and read it back.

- **Each suspension point has a fingerprint:** a hash of its index among its function's `await`s, in source order, and
  of the names and types of the values live there. Reflection gives the fingerprints.
- **A saved state resumes in a new program** only when the fingerprint of every point it is suspended at matches the new
  program's. Otherwise the host is told the state is incompatible, and restarts the coroutine or drops it.
- The language promises only this match. How states are carried across a change field by field is milestone M8's. Host
  handles inside a state are the host's to remap, as with any state struct ([20](20-the-host.md#state)).

## Not in this version

- **Async interface members** (E2312) and **async function types**, including passing an async function or method as a
  function value (E2311). Awaiting through dynamic dispatch or a function value would need a state of unknown size,
  which is a hidden allocation per call. Both can be added later without breaking any program.
- **Coroutines at compile time.** A constant can't wait for anything, so a constant expression that calls an async
  function is an error at the constant (E1801), as a host call is
  ([18](18-compile-time-evaluation.md#calls-at-compile-time)).

```pyco
opener :: interface {
    open :: async function()   # expect error E2312 at "async"
}

main :: function() int {
    return 1
}
```

```pyco
import test

pause :: async function() {
    await test.turns(1)
}

run :: function(action function()) {
    action()
}

main :: function() int {
    run(pause)   # expect error E2311 at "pause"
    return 1
}
```

```pyco
answer :: async function() int {
    return 42
}

ANSWER :: answer()   # expect error E1801 at "answer()"

main :: function() int {
    return ANSWER
}
```
