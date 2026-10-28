# Benchmarks against C++

Plan 003's stage 11 (`plans/003-vertical-slice/11-benchmarks.md`). Each benchmark is a Pyco program,
`<name>/<name>.pyco`, beside C++ references of the same algorithm with the same types and widths, `<name>/<name>.cpp`.
The runner, `pyco-benchmark-tests` (`runner/`), is a host of `pyco/pyco.h` alone. The build's benchmark check
(`cmake/pyco_benchmark_check.cmake`) holds it to that, so what it measures is what an embedder gets.

## Running them

- **ctest** runs each benchmark at its ctest size on every preset. Each result is checked against both references and
  against the value checked in. A time is never checked. The entries are `pyco-benchmark-<name>`,
  `pyco-benchmark-boundary` and `pyco-benchmark-self-test`.
- **The table:** `build/release/bin/pyco-benchmark-tests --benchmark`, on the `release` preset, with nothing else on
  the machine. It runs every benchmark at its full size and prints a header (the machine, the OS, the compiler, the
  build, the VM's dispatch, the load), then one line for each benchmark. Each line gives the times, the least and the
  median of 5 timed runs after a warm-up, each run 50 ms at least:
  - the plain C++ reference;
  - the checked one;
  - fib's reference that keeps both calls;
  - Pyco at O0 and optimized.

  Then come the ratios and the result. Last comes the boundary's cost of a call through `pyco.h`, in nanoseconds,
  beside a C++ call across translation units. On another build the header says the times are not comparable.
  `--benchmark` fails only on a wrong result.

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

- **Full sizes:** each is the least at which the plain C++ reference takes 10 ms or more and Pyco optimized 1 s or
  less, on `release` at 11-1 (Apple M4 Pro). The auditor's preview sizes were the start, and five were raised: tak
  from 24, 16, 8 (1.54 ms in C++), loops from 3000, primes from 200000, hash from 10000000 and mandelbrot from 400.
- **The ctest sizes' results** are the auditor's run of the references, and the runner checks them against the
  references at every run.
- **The second size** gives another result, so a reference folded on a constant input is found as a result, not by
  timing.

## The references

- **Plain:** idiomatic C++ with no overflow checks, the baseline D3 measures against.
- **Checked:** every integer operation Pyco checks goes through `__builtin_*_overflow` and its kin. It returns false
  where Pyco traps, so its ratio measures the interpreter apart from the checks Pyco's semantics owe. fib_iterative
  and hash have nothing Pyco checks (`wrapping_add`, `wrapping_mul`), so their checked references are the plain ones.
- **fib's both-calls reference** recurses through `benchmarks::fib_self`, a volatile pointer. So the compiler can't see
  the callee, and it keeps both calls, as Pyco makes them, with link-time optimization too.
- Each is built with the library's flags (`-O3` on `release`, `-ffp-contract=off`), in a translation unit of its own,
  each kernel `noinline`. Its inputs are read at run time and its result is returned.

What the compiler did with each, read from `otool -tV` of the `release` objects at 11-1:
- **fib:** the plain reference calls itself once and turns its second call into a loop, so it makes about half of
  Pyco's calls. The checked reference keeps both calls.
- **tak:** keeps its calls of itself.
- **The loops** (loops, primes, collatz, hash, mandelbrot, fib_iterative): none is vectorized, since no reference has
  a vector instruction. Whether a loop was closed into a formula is what 11-2's growth guard measures; it isn't read
  from the disassembly here.

## The self-test

`the_runner_reports_a_wrong_benchmark` runs the runner's checks on benchmarks planted to break one each
(`runner/fixtures/`, `runner/fixtures.cpp`):
- a program off by one;
- a value checked in that its reference doesn't give;
- a reference folded to a constant.

It requires each to be reported for that reason, and a right one for none. So a check taken out of the runner fails
there, whatever the real benchmarks give.
