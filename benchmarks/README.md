# Benchmarks against C++

Plan 003's stage 11 (`plans/003-vertical-slice/11-benchmarks.md`). Each benchmark is a Pyco Script program,
`<name>/<name>.pyco`, beside C++ references of the same algorithm with the same types and widths, `<name>/<name>.cpp`.
The runner, `pyco-script-benchmark-tests` (`runner/`), is a host of `pyco-script/pyco_script.h` alone. The build's
benchmark check (`cmake/pyco_script_benchmark_check.cmake`) holds it to that, so what it measures is what an embedder
gets.

## Running them

- **ctest** runs each benchmark at its ctest size on every preset. Each result is checked against both references and
  against the value checked in. A time is never checked. The entries are `pyco-script-benchmark-<name>`,
  `pyco-script-benchmark-boundary`, `pyco-script-benchmark-compile` and `pyco-script-benchmark-self-test`.
- **The table:** `build/release/bin/pyco-script-benchmark-tests --benchmark`, on the `release` preset, with nothing else
  on the machine. It runs every benchmark at its full size and prints a header (the machine, the OS, the compiler, the
  build, the VM's dispatch, the load), then one line for each benchmark. Each line gives the times, the least and the
  median of 5 timed runs after a warm-up, each run 50 ms at least:
  - the plain C++ reference;
  - the checked one;
  - fib's reference that keeps both calls;
  - Pyco Script at O0 and optimized.

  Then come the ratios and the result. Each time is wall time with its processor time beside it, and the runs of each
  measurement. Last comes the boundary's cost of a call through `pyco_script.h`, in nanoseconds, beside a C++ call
  across translation units. On another build the header says the times are not comparable. `--benchmark` asks for the
  performance cores and waits, five minutes at most, for the load to fall under 3, printing how long it waited. It
  fails only on a wrong result.
- **The switch:** on `release`, `build/release/bin/pyco-script-benchmark-tests-switch` is the same runner linked to
  `libpyco-script-switch.a`, whose VM dispatches by the switch (D8's fallback, which MSVC always builds), so its table
  is a host's on that dispatch. Its header names the dispatch, and ctest runs each benchmark on it too
  (`pyco-script-benchmark-switch-<name>`).
- **The figures kept:** `benchmarks/m3-baseline.txt` is a `--benchmark` run's own output, its header naming the
  machine, the OS, the compiler, the build and the dispatch; `benchmarks/m3-baseline-switch.txt` is the switch
  runner's, each recorded at 11-2. `--benchmark --against=benchmarks/m3-baseline.txt` sets
  each benchmark's Pyco Script optimized and C++ least times beside the recorded ones. It says when the machine or the
  compiler differs, since the figures then don't compare. Otherwise it warns of each benchmark whose Pyco Script time
  grew past 10% against the recorded one's (AQ137), and of each measured benchmark the recorded file holds no readable
  line of (AQ151). It ends with how many were compared of how many were measured, and the warnings, never failing on
  a time.
- **The newest baseline** is what each stage's last half runs `--benchmark --against` on, alone (the auditor's ruling on
  AQ137, 2026-11-10). A warning is a finding to explain or fix before that stage's commit. A stage whose figures moved
  past their spread, either way, records its own baseline, a `--benchmark` run's own output on its frozen bytes on
  `release`, and keeps the earlier ones as their stages' records: `m3-baseline.txt` (M3, 11-2), `005-05-baseline.txt`
  (stage 05's, after AQ137 took fib and tak 26% and 27% below M3's), `005-06-baseline.txt` (stage 06's, 501a854's
  release build, from R40's timed round 2; 005/06 R48), `005-10-baseline.txt` (stage 10's, 005-10-2b's release build
  with `_execute` on a 64-byte boundary, AQ329 and AQ340), M4a's kept figures, `m4a-baseline.txt` and its switch twin
  `m4a-baseline-switch.txt` (3245e33's release runners, 12-2, plans/005-data 12 R8), M4b's, `m4b-baseline.txt` and its
  switch twin `m4b-baseline-switch.txt` (006-05-3's release runners at the sizes of 006/05 R8), and M5's,
  `m5-baseline.txt` (007-06-4's release runner), and **M6's, `m6-baseline.txt`** (008-06-9's release runner), the
  newest. A later run is set beside `m6-baseline.txt`, and the switch runner's beside M4b's twin, since neither M5 nor
  M6 took one of its own (`baseline.sh`'s seventh argument names the runner). It is taken by
  `tools/verification/baseline.sh`, which writes the file as git stores it, with no carriage return (AQ150), and its
  one-file manifest. One launch is one draw (AQ331, 005-10): it launches the runner five times whole and ten more for
  `fib_iterative` alone, and `baseline_lines.py` writes each kernel's lines from its median launch by its optimized
  least time, `fib_iterative`'s of fifteen, whose least time has two levels (005-10, the ruling on its window). M4b's
  stages added `006-01-baseline.txt`, `calls_through`'s lines alone (006-01-2c's release runner), a kernel M4a's figures
  have no line for, held at each window by its ratio to `calls_1` (006/01 R2) until 008/03-3, whose compiler takes
  `calls_1`'s call into its caller, so each is held by its own instructions since. A kernel whose slower figure is its
  code's place in memory and not the code, a placement mark, records no line: three of `m4b-baseline.txt`'s are M4a's
  for that reason, `copied_over`'s, `fib_iterative`'s and, on M4a's VM at the size it has now, `calls_1`'s. So does one
  whose slower figure is the machine's, or whose C++ reference moved by its place: the lines of `words`, `baked`,
  `shapes` and `shapes_grown` in `m5-baseline.txt` are M4b's, since side by side the two versions took 0.914 to 1.011 of
  the same cycles. `m6-baseline.txt` holds every line as measured, `words`'s among them. The machine no longer gives
  M4b's 37.82 ms: M5 measured 47.11 and M6 46.13, though M5's code took 0.914 of M4b's cycles side by side, and a line
  held to the old figure would hide a real slowdown of up to a fifth. A reference in a slow place would make a gain that
  nobody made. The machine moves between baselines too: over the 38 kernels that both hold, C++'s own least time read
  about 2.5% higher in M5's at the median, so a kernel's figure beside an earlier baseline's is read with its C++ beside
  it.
- **The other runtimes,** by hand only: `bash benchmarks/other/run.sh` runs fib, loops and mandelbrot on what macOS
  ships: JavaScriptCore with its JIT off and on, `/usr/bin/python3` and `/usr/bin/ruby`. Each result is held to the
  C++ reference's. Nothing is installed, and nothing is linked into Pyco Script.

## Beside C++

The kernels of `m6-baseline.txt` as multiples of optimized C++'s time, on an Apple M4 Pro with nothing else running:

| What the kernel does | Kernels | Times C++ |
|---|---|---|
| Arithmetic in a loop | `loops`, `primes`, `collatz`, `mandelbrot`, `hash`, `fib_iterative` | 2.4 to 9.7 |
| Vectors, matrices and the fields of structs | `compositions`, `turrets`, `transforms`, `particles`, `nbody`, `flock` | 2.6 to 7.0 |
| Calls of small functions | `calls_0` to `calls_16`, `calls_through`, `fib`, `tak` | 2.7 to 16 |
| Calls in a cycle, and through an interface | `calls_kept`, `calls_through_kept`, `shapes`, `shapes_grown` | 9.2 to 13 |
| Branches over an enum's cases | `states`, `chosen` | 15 to 24 |
| Sorting, and a map of words | `sorted_keys`, `sorted_by`, `sorted_structs`, `words` | 1.3 to 8.4 |
| Writing to arrays and growing them | `pushed`, `sieve`, `appended` | 5.1 to 9.6 |
| A call from a script into its host, and an event | `host_numbers`, `host_struct`, `host_text`, `host_property`, `host_emit` | 4.0 to 12 |
| A host's member called through an interface | `host_interface` | 18 |
| A host that calls back into the script each round | `host_callback` | 62 |
| Summing an array by a loop | `sum_for`, `sum_index`, `fixed_for`, `fixed_index`, `totals` | 46 to 69 |

The kernels not named here, 9 of the 53, take 8.5 times C++'s time at most. `host_callback`'s
C++ is one call through a pointer, and its script's a whole entry from the host.

The C++ compiler turns the last row's loops into vector instructions that add several numbers at once and checks
nothing. Beside C++ that checks each index and each overflow, as Pyco Script does, they take 6.6 to 8.4 times as
long. An array's own `sum()` runs as one instruction of the VM and needs no such loop.

M5's baseline has 45 of these 53 kernels. M6 runs them in 0.46 of its time, in the geometric mean. 40 of the 53 are
within M6's aims beside C++.

## Beside other languages

Seventeen of the kernels in typed GDScript (`gdscript/kernels.gd`), in Python (`python/kernels.py`) and in JavaScript
(`javascript/kernels.js`), each the same algorithm at the same size. The times are milliseconds on the same Apple M4
Pro, with nothing else running: C++'s and Pyco Script's from `m6-baseline.txt`, the others' from the same day. The
first four columns are interpreters. The last two run as machine code: C++ is compiled ahead, and a JIT compiles
JavaScript while it runs, which iOS and game consoles generally don't let a game do.

| Kernel | Pyco Script | JavaScript, no JIT | GDScript | Python | JavaScript, JIT | C++ |
|---|---|---|---|---|---|---|
| `fib` | 91.26 | 404.32 | 2219.15 | 565.33 | 31.37 | 14.25 |
| `loops` | 60.36 | 1024.57 | 478.26 | 727.71 | 21.61 | 11.91 |
| `primes` | 61.67 | 535.60 | 498.98 | 538.23 | 11.76 | 11.14 |
| `collatz` | 151.66 | 583.97 | 859.06 | 957.90 | 122.92 | 16.26 |
| `hash` | 42.79 | 261.35 | 309.23 | 1152.27 | 18.19 | 18.17 |
| `mandelbrot` | 88.09 | 202.50 | 488.80 | 549.46 | 15.39 | 15.02 |
| `calls_0` | 43.72 | 366.53 | 1584.05 | 586.50 | 5.48 | 16.34 |
| `sum_index` | 194.86 | 942.50 | 1370.26 | 2099.02 | 33.81 | 4.23 |
| `sum_for` | 203.78 | 1155.82 | 1010.39 | 1415.77 | 89.15 | 4.37 |
| `pushed` | 81.93 | 507.27 | 303.21 | 545.80 | 54.52 | 16.19 |
| `sieve` | 132.23 | 334.36 | 654.02 | 726.80 | 65.98 | 15.89 |
| `particles` | 111.80 | 958.35 | 594.05 | 2051.88 | 45.74 | 16.25 |
| `transforms` | 56.85 | 764.33 | 207.67 | 2051.51 | 24.41 | 10.86 |
| `compositions` | 28.42 | 1021.34 | 187.01 | 2272.97 | 23.19 | 10.87 |
| `nbody` | 113.30 | 810.78 | 648.58 | 1769.34 | 29.29 | 16.32 |
| `flock` | 109.58 | 689.98 | 695.21 | 1773.27 | 31.57 | 15.72 |
| `turrets` | 45.63 | 119.79 | 174.38 | 252.67 | 23.64 | 15.11 |
| *Times Pyco Script's, geometric mean* | 1 | 6.5 | 6.8 | 12 | 0.36 | 0.15 |

- **One warm-up, then the least of three runs,** for each. Each is written the way that was the quickest of those
  tried in its language: a struct is an object in Python and JavaScript, and in GDScript a packed array for each of
  its fields.
- **JavaScript: JavaScriptCore's shell, from macOS 15.7.3,** with `--useJIT=false` and without it.
- **GDScript: Godot 4.7 stable, headless, by the editor's binary.** That is a debug build with its checks, so an
  exported game is faster than these times.
- **Python: CPython 3.14.2 from python.org, with no package.** A package such as NumPy would do much of the work on
  vectors and matrices in C.
- **Vectors and matrices** are built in only in Pyco Script and GDScript. Python and JavaScript work on their
  components one by one.
- **The results are the ones checked in,** but for some last bits, since the three languages' numbers have 64 bits:
  `nbody` and `turrets` differ in all three, and `flock`, `transforms` and `compositions` at full size in Python and
  JavaScript.

By hand only, from the repository's root. `check` runs each kernel once at the size that ctest runs, and holds its
result to the one checked in:

```sh
<Godot's binary> --headless --script benchmarks/gdscript/kernels.gd [-- check]
python3 benchmarks/python/kernels.py [check]
jsc=/System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/jsc
$jsc --useJIT=false benchmarks/javascript/kernels.js [-- check]
$jsc benchmarks/javascript/kernels.js
```

## The guards

Each benchmark's line in `--benchmark` is followed by its guards, printed and never failing on a time (D3, V10):
- **Growth:** the plain reference and Pyco Script at O0 are timed again at the benchmark's guard size, about an eighth
  of the full size's work. The reference's growth must be a quarter of Pyco Script's at least. Pyco Script at O0 runs
  every loop and call as written, in M6 as in M3, so its growth measures the work. A reference the C++ compiler folded,
  a loop closed into a formula, grows by far less.
- **The floors:** the plain reference at 10 ms at least, and Pyco Script optimized at 1 s at most. A size is set to
  give the reference 15 ms (below), so a kernel whose optimized time is 1 s / 15 ms, about 67 times its reference's,
  or more has no size within both: the ceiling alone sets it, the reference's floor falls to 1 ms, since a measurement
  repeats the reference until 50 ms have passed, and the guard prints "past 67x" without a warning (005/06 R32). The
  runner computes the ratio from the two limits. Its size is set by the plain rule once its ratio falls under that.
- **The boundary's share:** one call through `pyco_script.h` under 1% of each benchmark's time, checked once the
  boundary is timed.

A guard that fails prints a WARNING line, which the stage's note must answer. The self-test checks each guard on
times given, so no clock decides whether a guard works.

## The boundary's parts

A call through `pyco_script.h` is the VM's entry, Pyco Script's float environment around it, and the handle's and
arguments' checks:
- the entry alone is `an_entry_is_timed` in `pyco-script-vm-tests`;
- the float environment is `entries_run_in_pycos_float_environment`, the host's environment Pyco Script's and not;
- the checks are the rest of `the_boundary_is_timed`'s figure.

The note of a stage that measures sets the three side by side.

## The costs beside the kernels

- **Compile time** (plans/005-data 12 R7): `the_compile_is_timed` compiles every program of the set at O0 and
  optimized, as the runner compiles it, a compiler made once a program as a host keeps one, and with `--benchmark`
  prints a line for each program with its bytes and the two levels' times, the least and the median of 5
  measurements, then the set's bytes a millisecond at each level from each program's least time. M4a's figures are
  the first; ctest checks only that every program compiles at both levels.
- **The compile entry's own programs** (plans/006-abstraction 05 Q4), after the set's and out of its figure: 500
  constants each a run, each with a struct or a generic instance of its own, a chain of 60 instances, a struct of
  500 fields named by 500 bodies, and `compiled/charged.pyco`, a constant that does charged work while it compiles.
  Each grows a compile the way one of stage 04's cost findings did, so a slowdown its ratio does not show has a line.
- **A step budget's cost is not measured:** the VM counts steps with a budget or without one (003/11's reading), so
  the two times would be the same code's and their difference noise. What the budget costs is the `step` row: one
  at each back edge and each call, one of the four sums' six instructions an element, M6's to weigh.

## The set

| benchmark | entry | full size | ctest size, its result | second size, its result |
| --- | --- | --- | --- | --- |
| fib, recursive | `fib(n int) int` | 35 | 20, 6765 | 10, 55 |
| fib, iterative | `fib_iterative(n int) uint64`, by `wrapping_add` | 50000000 | 90, 2880067194370816120 | 45, 1134903170 |
| tak | `tak(x int, y int, z int) int` | 32, 16, 8 | 12, 8, 4, 5 | 9, 6, 2, 6 |
| nested loops | `loops(n int) int64` | 5000 | 100, 25581 | 50, 6321 |
| primes, trial division | `primes(limit int) int` | 400000 | 2000, 303 | 1000, 168 |
| collatz, longest under | `collatz(limit int) int` | 200000 | 2000, 1161 | 1000, 871 |
| hash, FNV-1a by `wrapping_mul` | `hash(count int) uint32` | 20000000 | 10000, 268611349 | 5000, 2368165789 |
| mandelbrot, float64, 100 iterations | `mandelbrot(size int) int` | 500 | 40, 423 | 20, 110 |
| a string appended to, `counted/` | `appended(n int) int` | 40000000 | 1000, 1000 | 500, 500 |
| a string passed down four calls | `passed(n int) int` | 9000000 | 1000, 3000 | 500, 1500 |
| a call of K string locals, K = 0, 1, 4 | `calls_K(n int) int` | 24000000 | 1000, 1000 | 500, 500 |
| a call of 16 string locals | `calls_16(n int) int` | 24000000 | 1000, 1000 | 500, 500 |
| calls_1's call through a function value (006/01 R2), the value made once and each turn a `call_function` (AQ403) | `calls_through(n int) int` | 24000000 | 1000, 1000 | 500, 500 |
| 1000 ints summed by index, `arrays/` | `sum_index(n int) int` | 120000 | 20, 19980 | 10, 9990 |
| 1000 ints summed by `for` | `sum_for(n int) int` | 120000 | 20, 19980 | 10, 9990 |
| 1000 ints pushed from empty | `pushed(n int) int` | 32000 | 20, 20190 | 10, 10045 |
| a sieve over `[]bool` | `sieve(n int) int` | 9000000 | 2000, 303 | 1000, 168 |
| `[1000]int` summed by index | `fixed_index(n int) int` | 120000 | 20, 19980 | 10, 9990 |
| `[1000]int` summed by `for` | `fixed_for(n int) int` | 120000 | 20, 19980 | 10, 9990 |
| a nested default at the inline bytes, `constants/` | `copied_under(n int) int` | 700000 | 20, 210 | 10, 55 |
| a nested default past them | `copied_over(n int) int` | 200000 | 20, 210 | 10, 55 |
| 10,000 particles moved, `vec3` | `particles(steps int) uint32` | 3100 | 4, 941628277 | 2, 2892580877 |
| `m * v`, a `mat4` times 1,000 `vec4`s, `matrices/` | `transforms(rounds int) uint32` | 11000 | 4, 2157707845 | 2, 3449553477 |
| `m * r`, 100 `mat4`s times one | `compositions(rounds int) uint32` | 35000 | 4, 129708389 | 2, 1681600869 |
| 64 bodies' n-body steps, `vec3` and `math.sqrt` | `nbody(steps int) uint32` | 3500 | 4, 3489524275 | 2, 2534046579 |
| a word count into a `[string: int]` | `words(n int) uint32` | 230000 | 100, 4130638859 | 50, 333478230 |
| structs heap-sorted by a key, `sorted/` | `sorted_structs(n int) uint32` | 330000 | 100, 1586736692 | 50, 2442673782 |
| keys sorted by `sort()` | `sorted_keys(n int) uint32` | 340000 | 100, 3265865914 | 50, 3521170469 |
| strings built by interpolation and `strings` | `built(n int) uint32` | 80000 | 100, 2120311223 | 50, 3552820392 |
| 1,000 entities through an enum's states | `states(rounds int) uint32` | 4200 | 4, 3458304882 | 2, 806186045 |
| structs sorted by `sort_by` with a module function's key (006/05 X13) | `sorted_by(n int) uint32` | 240000 | 100, 3214509021 | 50, 1437346885 |
| the same with a key that captures a local | `sorted_by_captured(n int) uint32` | 240000 | 100, 3214509021 | 50, 1437346885 |
| 1,000 member calls a round over three types, `shapes/` | `shapes(rounds int) uint32` | 20000 | 4, 1207093320 | 2, 1203910816 |
| the same after a `mutable` member on each | `shapes_grown(rounds int) uint32` | 10000 | 4, 1215368976 | 2, 1212209216 |
| a 4,096-entry table made by a constant's call, `baked/` | `baked(n int) uint32` | 10000000 | 1000, 2834860809 | 500, 2923884457 |
| the same table made anew for every 65,536 lookups | `unbaked(n int) uint32` | 10000000 | 1000, 2834860809 | 500, 2923884457 |
| a host's function of two numbers (007/02), `hosted/` | `host_numbers(n int) int` | 21000000 | 1000, 500 | 500, 250 |
| one of a struct by `&` | `host_struct(n int) int` | 21000000 | 1000, 999 | 500, 499 |
| a host's property read and written | `host_property(n int) int` | 13000000 | 1000, 500 | 500, 250 |
| a handle's method through an interface | `host_interface(n int) int` | 21000000 | 1000, 2500 | 500, 1250 |
| a string a host makes, given to another of its functions | `host_text(n int) int` | 1000000 | 1000, 5000 | 500, 2500 |
| a function given to the host, which calls it | `host_callback(n int) int` | 9000000 | 1000, 1500 | 500, 750 |
| an event of three values, emitted | `host_emit(n int) int` | 21000000 | 1000, 500 | 500, 250 |
| a count, a sum, a least and a greatest kept in a struct over 4,096 numbers (008/02), `totals/` | `totals(walks int) uint32` | 50000 | 4, 1712127669 | 2, 3022541311 |
| calls_1's call of a function in a cycle, which no caller takes (008/03), `counted/` | `calls_kept(n int) int` | 24000000 | 1000, 1000 | 500, 500 |
| calls_through's likewise, its applier in a cycle | `calls_through_kept(n int) int` | 24000000 | 1000, 1000 | 500, 500 |
| a vector or a struct chosen between two for 64 walkers a step (008/06), `chosen/` | `chosen(steps int) uint32` | 200000 | 200, 1447781603 | 100, 2498371481 |
| 48 birds that look at eight others each: `length`, `dot`, `distance` and `normalize`, `flock/` | `flock(steps int) uint32` | 17500 | 40, 4099831516 | 20, 1737112354 |
| 64 turrets that aim: `atan2`, `sin` and `cos`, `turrets/` | `turrets(steps int) uint32` | 18500 | 100, 4201222197 | 50, 3944832101 |
| sums, a least, a greatest and a fill over whole arrays of 4,096, `wholes/` | `wholes(walks int) uint32` | 3500 | 10, 1234943965 | 5, 1836760587 |
| the same by `sum`, `min`, `max` and `fill` (008/06-4), `wholes/` | `wholes_called(walks int) uint32` | 3500 | 10, 1234943965 | 5, 1836760587 |

- **Full sizes:** each is set to give the plain C++ reference 15 ms or more and Pyco Script optimized 1 s or less, on
  `release` (Apple M4 Pro). A kernel is sized again once its reference has read under 10.5 ms, the floor and 5%, at a
  whole launch of a baseline or a window; one above that keeps its size, so its line stays held against older
  baselines (006/05 R8). The sizes before M4b's end were the least that gave 10 ms: at 11-1 the auditor's preview
  sizes were the start, and five were raised, tak from 24, 16, 8 (1.54 ms in C++), loops from 3000, primes from
  200000, hash from 10000000 and mandelbrot from 400. "The rule above" below is that one.
- **A counted value's kernels** (plans/005-data 06 R26), `counted/counted.pyco` and `arrays/arrays.pyco`, each program
  read by several rows: stage 05's R19 kernels and R7's array kernels on the shipped VM, so every baseline guards a
  counted value. The counted kernels' sizes are from the shipped VM's figures (`snapshots/005-05-measure/run_vm.log`,
  06-1b), calls_16's set again at 12-1 (below); the array kernels' from R7's design figures, the four sums past the
  floors' ratio until M6. R7's fifth kernel, a walk by `for &mutable`, waits for element references (06-3). The four
  `calls_K` share one C++ reference, as do `sum_index` and `sum_for`.
- **The constants kernels** (plans/005-data 06 R36), `constants/constants.pyco`: a nested default copied whole a
  round, `s8` (1,024 bytes, at CONSTANT_INLINE_BYTES, one node) and `s10` (4,096 bytes, two references to `s9`'s
  node). Sized by the rule above in 06-2a's window, alone on `release`: at 8,000,000 the C++ references took 126.5 ms
  and 489.4 ms (15.8 and 61.2 ns a copy), so 700,000 and 200,000.
- **The particles** (plans/005-data 08, Q6's kernel), `particles/particles.pyco`: `position += velocity * dt` over
  10,000 structs of two `vec3`s, `steps` times, then FNV-1a over every position's components' bits, so the result
  holds each float to C++'s bits. Every constant is a binary fraction, so no literal rounds. Sized by the rule above
  from Q6's C++ figure, 2.84 ms for 500 steps (`snapshots/005-08-1-plan.md`), so 2,000; alone on `release` in
  005-08-1d's windows the C++ reference took 10.24 to 10.38 ms at 2,000. Its ctest results are the implementor's run
  of the references at 08-1d, and the auditor's own reference, written from `particles.pyco`, agrees at both sizes.
- **The matrix kernels** (plans/005-data 08-2, Q6's transform and composition), `matrices/matrices.pyco`: `m * v`,
  a `mat4` times each of 1,000 `vec4`s, and `m * r`, each of 100 `mat4`s times one turn, n rounds, each product
  summed into a `vec4` (two columns to a sum for `m * r`), then FNV-1a over the sums' bits. The C++ references sum
  each product's components in 15's order. Sized by the rule above from Q6's C++ figures, 3.39 ms for a million
  `m * v` and 1.17 ms for 250,000 `m * r` (`snapshots/005-08-1-plan.md`), so 3,000 and 21,000 rounds, set again at
  12-1 (below). Their ctest results are the implementor's run of the references at 08-2.
- **W13's kernels** (plans/005-data 12 R2), each in a directory of its own, `sorted/` two kernels:
  - `nbody`: 64 bodies, each a position, a velocity and a mass, every pair's pull by `vec3` arithmetic, `math.dot`
    and `math.sqrt` in `float32` with a softening, then every position moved; FNV-1a over the positions' bits.
  - `words`: a text of n words of two syllables built by `+=`, split at its spaces, each word counted into a
    `[string: int]` by a lookup and an insert, then FNV-1a over the map in insertion order, each key's length and
    bytes and its count.
  - `sorted_structs`: n entries of a key drawn by a linear congruential generator and their index, sorted in place by
    a heap sort written in Pyco Script, with no recursion and no second array (a struct is not ordered, and `sort_by`
    is M4b's); `sorted_keys`: the keys alone, an `[]int`, sorted by the built-in `sort()`.
  - `built`: for each of n records, a label by interpolation with a zero-padded width, the score in hex, the score
    padded by `strings.pad_left`, the three joined by `strings.join`, and the padded score read back by
    `strings.parse_int`.
  - `states`: 1,000 entities holding an enum with payloads, stepped by a mutable method that takes the state apart by
    `match` and returns a result, its failure passed up by `try`, each entity's target an optional.

  Each one's class (12 R4's, for the table of M4a against D3) and what of its reference is `noinline` (AQ367): every
  reference's kernel function is, so its inputs are read at run time and its result returned, as the others' are;
  past that:
  - `nbody`, vector and field: nothing more; its pair loop is the compiler's to arrange.
  - `words`, containers: its string and map helpers are left to the compiler, their work, not their calls, the
    subject.
  - `sorted_structs`, containers: `_sift_down` is left to the compiler, the sort its subject, not the call;
    `sorted_keys`, containers: the merge likewise.
  - `built`, strings: its helpers (digits, an interpolation, a padding, a join, a parse) are left to the compiler.
  - `states`, call-heavy: `_target_of`, `_step` and `_advance` are `noinline`, its calls its subject as `calls_K`'s
    are, so the reference makes each call Pyco Script makes.

  Their references are of the library's design (12 R3), with no standard container or string: a string a counted
  heap block (`runner/counted_text.h`), grown by doubling from 8 while it has one holder, a block of exactly its
  length where a call makes it whole, its digits written and read by a loop, never `snprintf` or `strtol`; the map
  the library's (its entries in insertion order with their stored hashes, an index of twice the entries' room probed
  linearly, its room doubled from 4, rapidhash's construction as `core::hash_bytes` writes it); `sorted_structs`'s the
  same heap sort; `sorted_keys`'s the library's bottom-up merge sort. Each result is equal bit for bit in Pyco Script
  and both references, floats included.
- **M4b's kernels** (plans/006-abstraction 05 X13, R6, R7), each held to the class of its nearest M4a kernel by its
  measured ratio (U1, below); both sides of each time the whole entry:
  - `calls_through`: `calls_1`'s call made through a function value (above).
  - `sorted_by`, `sorted_by_captured`: n records of one 32-bit draw each, sorted by a key that takes a remainder, so
    keys are held twice and the result shows the order kept among them. The references are the library's merge sort
    over keys computed once a record, each key by a call through a function pointer.
  - `shapes`, `shapes_grown`: 1,000 values of three types behind one interface. Each object of the C++ references is a
    counted block of its own, called by a virtual function, in an array of pointers, and the checked reference tests
    the count before a mutable call, so the references pay what the design pays. **The making of the array is in the
    time, and is a small part of it:** 60 of 70,328 microseconds in Pyco Script (0.09%) and 30 of 5,966 in C++ (0.50%)
    for `shapes`, 0.07% and 0.61% for `shapes_grown` (an entry of no rounds beside one of the full size, at the sizes
    of 006/05 X13's first look).
  - `baked`, `unbaked`: 4,096 entries of 64 rounds of a hash each, made by one call. `baked` reads the table out of a
    constant, whose call the compile ran within a quarter of the language's limit (R7), and its C++ table is
    `constexpr`. `unbaked` makes it at run time for every 65,536 lookups, as an entry called that often would, so what
    is past `baked`'s time is the making: about 70% of its run in Pyco Script (68 to 77 over five launches, since
    `baked` reads 46 to 65 ms from launch to launch) and 28% in C++, whose compiler makes four entries at once.

  Their references' machine code was read (release, 006-05-3): each virtual call and each call through a function
  pointer is still one, and `shapes_grown`'s checked reference tests the count at every call. `baked`'s and
  `unbaked`'s checked references are their plain ones, since the compiler drops a bound no masked index can pass.
- **M6's kernels of calls** (plans/008-speed 03), `counted/`: small functions are taken into their callers, so
  `calls_0`, `calls_1` and `calls_4` time the function's own work and no call. `calls_kept` and `calls_through_kept`
  keep one: their callee, or what calls through the value, is in a cycle of calls by a branch that no input takes.
- **M6's kernel of a struct** (plans/008-speed 02 P), `totals/`: a record kept in a struct of four fields while a loop
  goes over an array, as a script keeps its own totals. The plain reference takes several numbers at once, so its ratio
  is past the floors' and the ceiling sets its size; the checked one's additions each hold, so it takes one at a time.
- **M6's kernels of vectors, mathematics and whole arrays** (plans/008-speed 06 W3):
  - `chosen`: 64 walkers a step, whose push, stance and goal are each picked by `if then else` or by `??` and read at
    once. The references pick by `?:` over the same structs.
  - `flock`: 48 birds a step, each of which looks at eight others by `math.length`, `math.dot` and `math.distance`
    and takes its direction by `math.normalize`. The references write the four out, each product and sum rounded in
    its order, as the language gives them.
  - `turrets`: 64 turrets a step, an `atan2`, a `sin` and a `cos` each, over angles of a few turns. A `float`'s are
    correctly rounded here, which C's float functions don't promise, so the references take the double ones and round.
  - `wholes`: five loops over arrays of 4,096: two sums, a least, a greatest and a fill. The plain reference takes
    several ints at once, and never the floats' sum, whose order is the program's. `wholes_called` is the same work by
    09's `sum`, `min`, `max` and `fill`, over the same references.
- **M5's kernels** (plans/007-boundary 02), `hosted/`: what a script's call of its host costs. The host's functions do
  nearly nothing and are offered by `pyco_script.h`'s typed lines, as an embedder offers them; the references call the
  same functions, noinline, a method through a table of one, a function of the script's through a pointer to one of
  C++'s, and make a string by `malloc`. `host_emit` is what an `emit` costs beside a call of the same function of the
  host's. Every program is compiled with that host, and only these seven import it. Their sizes are from one look beside
  other runs (2026-12-28), C++ 0.77 ns a round for the first two and the interface's, 1.25 for the property's two calls
  and 17 for the string's; and from another (2026-12-29), 1.04 for the callback's two and 0.78 for the event's.
- **What an entry costs** (plans/007-boundary 03-4), `entries/`: the host's own loop calls a script's function that does
  nearly nothing, by `pyco_script.h`'s typed lines, eight kinds by what they take and give, each beside a C++ call
  across translation units that does the same: a line of nanoseconds an entry each, no row of the table, since what
  is timed is the call and no kernel. `the_entries_are_timed` holds each to what it gives; the boundary's own two
  lines, by plain rows, stand above them.
- **What a batch costs an element** (plans/007-boundary 04-2), `batches/`: one entry that runs a function over the
  host's memory, by `pyco_script.h`'s typed lines, beside C++'s loop over a memory of its own: an empty function, the
  particles' step, 64 chunks of 256 entities with a batch each, 1,024 states that hold a string, the same beside a
  result that stands on the context, and a batch of one element. `the_batches_are_timed` holds the two memories to one
  another, and the particles to `particles`'s own hash at 4 steps.
- **Sizes set at 12-1** (plans/005-data 12 R1): by the rule above from one results-only first run of
  `--benchmark` on release (2026-11-21, load 2.6): the six new kernels, and `calls_16` (C++ 6.70 ms at 9,000,000),
  `transforms` (3.22 ms at 3,000) and `compositions` (6.72 ms at 21,000), which the baseline warned of. `calls_0`,
  `calls_4` and `pushed` were within the floors already (11.18, 11.19 and 11.68 ms). The four sums stay past
  the floors' ratio until M6.
- **Sizes set at M4b's end** (006/05 R8): the twelve kernels whose reference had read under 10.5 ms in M4a's baseline or
  04-3b's window of fifteen launches. `calls_0`, `calls_1`, `calls_4`, `calls_16` and `calls_through` from 15,000,000
  to 24,000,000, `pushed` from 20,000 to 32,000, `nbody` from 2,200 to 3,500, `particles` from 2,000 to 3,100,
  `sorted_keys` from 220,000 to 340,000, `sorted_structs` from 220,000 to 330,000, `sieve` from 6,000,000 to
  9,000,000 and `states` from 2,700 to 4,200. M4a's baseline holds them at the old sizes, `m4b-baseline.txt` at these,
  so M4b's window ran each at M4a's size first. M4b's own were set from one look beside other runs, which read high:
  `shapes`, `shapes_grown` and `baked` read 14.0 to 14.5 ms in the baseline, over the 10.5 that sizes a kernel again.
- **The ctest sizes' results** are the auditor's run of the references, and the runner checks them against the
  references at every run.
- **The second size** gives another result, so a reference folded on a constant input is found as a result, not by
  timing.

## M4a against D3 (plans/005-data 12 R4, R5)

Each kernel's class and its optimized time over its plain and its checked reference, from `m4a-baseline.txt` (each
kernel's median launch of five, `fib_iterative`'s of fifteen). D3 gives vector and field kernels 2 to 5 and call-heavy
code about 10; the other classes' aims, 5 to 15 against the reference of the same design, are **proposed** (R4) until
the user rules, and D3 is amended only by the user's word. A kernel past its aim is M6's unless its round shows a copy
or a growth the design does not owe (R5); the roadmap's M6 list names each.

| class | kernel | / plain | / checked | aim |
| --- | --- | --- | --- | --- |
| call-heavy | fib | 8.5 | 5.9 | about 10 (D3) |
| call-heavy | tak | 8.4 | 5.2 | about 10 (D3) |
| call-heavy | states | 31.5 | 31.1 | about 10 (D3) |
| scalar loops | fib_iterative | 28.4 | 28.4 | 5 to 15 (proposed, R4) |
| scalar loops | loops | 7.0 | 4.1 | 5 to 15 (proposed, R4) |
| scalar loops | primes | 7.2 | 6.8 | 5 to 15 (proposed, R4) |
| scalar loops | collatz | 10.5 | 7.8 | 5 to 15 (proposed, R4) |
| scalar loops | hash | 3.5 | 3.5 | 5 to 15 (proposed, R4) |
| float | mandelbrot | 5.8 | 5.8 | 5 to 15 (proposed, R4) |
| counted values | appended | 11.6 | 6.8 | 5 to 15 (proposed, R4) |
| counted values | passed | 35.6 | 35.6 | 5 to 15 (proposed, R4) |
| counted values | calls_0 | 7.4 | 7.5 | 5 to 15 (proposed, R4) |
| counted values | calls_1 | 13.4 | 13.3 | 5 to 15 (proposed, R4) |
| counted values | calls_4 | 17.0 | 17.0 | 5 to 15 (proposed, R4) |
| counted values | calls_16 | 31.3 | 31.4 | 5 to 15 (proposed, R4) |
| containers | sum_index | 90.3 | 13.2 | 5 to 15 (proposed, R4) |
| containers | sum_for | 89.6 | 13.2 | 5 to 15 (proposed, R4) |
| containers | fixed_index | 85.8 | 12.6 | 5 to 15 (proposed, R4) |
| containers | fixed_for | 86.9 | 12.6 | 5 to 15 (proposed, R4) |
| containers | pushed | 12.7 | 11.4 | 5 to 15 (proposed, R4) |
| containers | sieve | 14.2 | 12.5 | 5 to 15 (proposed, R4) |
| containers | words | 3.6 | 3.6 | 5 to 15 (proposed, R4) |
| containers | sorted_structs | 11.0 | 11.1 | 5 to 15 (proposed, R4) |
| containers | sorted_keys | 1.6 | 1.6 | 5 to 15 (proposed, R4) |
| strings | built | 4.2 | 4.3 | 5 to 15 (proposed, R4) |
| constants | copied_under | 1.0 | 1.0 | (none proposed) |
| constants | copied_over | 0.9 | 0.9 | (none proposed) |
| vector and field | particles | 47.1 | 47.1 | 2 to 5 (D3) |
| vector and field | transforms | 16.6 | 16.7 | 2 to 5 (D3) |
| vector and field | compositions | 7.8 | 7.8 | 2 to 5 (D3) |
| vector and field | nbody | 30.1 | 30.5 | 2 to 5 (D3) |

## M4b's kernels against D3 (plans/006-abstraction 05 U1)

Each of M4b's kernels held to the class of its nearest M4a kernel by its measured ratio, both from `m4b-baseline.txt`
(`calls_1`'s line there is M4a's VM's, above). No aim is set by a number chosen before the measure: the aims are the
table's above. A call through a function value and a member call are a class of their own, since the reference's call
is indirect too, so the ratio is the interpreter's call and nothing the design adds.

| class | kernel | / plain | / checked | nearest | its / plain |
| --- | --- | --- | --- | --- | --- |
| a call, the reference's indirect too | calls_through | 16.3 | 16.3 | calls_1 | 13.2 |
| a call, the reference's indirect too | shapes | 19.2 | 19.2 | calls_4 | 17.7 |
| a call, the reference's indirect too | shapes_grown | 22.4 | 22.2 | calls_4 | 17.7 |
| containers | sorted_by | 1.9 | 1.9 | sorted_keys | 1.6 |
| containers | sorted_by_captured | 1.9 | 1.9 | sorted_keys | 1.6 |
| scalar loops | baked | 3.9 | 3.9 | hash | 3.5 |
| scalar loops | unbaked | 9.8 | 9.8 | collatz | 9.5 |

## The references

- **Plain:** idiomatic C++ with no overflow checks, the baseline D3 measures against.
- **Checked:** every integer operation Pyco Script checks goes through `__builtin_*_overflow` and its kin. It returns
  false where Pyco Script traps, so its ratio measures the interpreter apart from the checks Pyco Script's semantics
  owe. fib_iterative and hash have nothing Pyco Script checks (`wrapping_add`, `wrapping_mul`), so their checked
  references are the plain ones.
- **fib's both-calls reference** recurses through `benchmarks::fib_self`, a volatile pointer. So the compiler can't see
  the callee, and it keeps both calls, as Pyco Script makes them, with link-time optimization too.
- Each is built with the library's flags (`-O3` on `release`, `-ffp-contract=off`), in a translation unit of its own,
  each kernel `noinline`. Its inputs are read at run time and its result is returned.

What the compiler did with each, read from `otool -tV` of the `release` objects at 11-1:
- **fib:** the plain reference calls itself once and turns its second call into a loop, so it makes about half of
  Pyco Script's calls. The checked reference keeps both calls.
- **tak:** keeps its calls of itself.
- **The loops** (loops, primes, collatz, hash, mandelbrot, fib_iterative): none is vectorized, since no reference has
  a vector instruction. The particles' C++ may be, as a host's vector code would be; each lane rounds as the scalar
  code does, so its bits are the same. Whether a loop was closed into a formula is what 11-2's growth guard
  measures; it isn't read from the disassembly here.

## The self-test

`the_runner_reports_a_wrong_benchmark` runs the runner's checks on benchmarks planted to break one each
(`runner/fixtures/`, `runner/fixtures.cpp`):
- a program off by one;
- a value checked in that its reference doesn't give;
- a reference folded to a constant.

It requires each to be reported for that reason, and a right one for none. So a check taken out of the runner fails
there, whatever the real benchmarks give.
