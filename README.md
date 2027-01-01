# Pyco Script

Pyco Script is a statically typed scripting language made to be embedded in game engines and tools. Source compiles
to optimized, verified bytecode, which a register VM runs. Embedding it takes one static library and one header.

```pyco
shape :: enum { square(side float), rectangle(width float, height float) }

area :: function(item shape) float {
    return match item {
        .square(side) => side * side
        .rectangle(width, height) => width * height
    }
}

main :: function() string {
    shapes := []shape{}
    shapes.push(shape.square(2.0))
    shapes.push(shape.rectangle(2.0, 4.0))

    total := 0.0
    for item in shapes {
        total += area(item)
    }
    return "{shapes.length()} shapes cover {total:.1} units"
}
# "2 shapes cover 12.0 units"
```

> **Status: in development.** The compiler and VM run the language but for its coroutines. A host can offer scripts its
> own functions, types and events, and call theirs. Coroutines and the command-line tools are not built yet, and the API
> may still change. See [Status](#status).

## Why Pyco Script

**For the people who write scripts**

- **Static types that stay out of the way.** `count := 5` infers its type; mistakes are compile errors with a code,
  a source position and, where there is one, a fix.
- **No null and no exceptions.** A value that may be missing is an optional (`?T`); an operation that may fail
  returns a result (`T or E`). The compiler makes you handle both.
- **Every operation is defined.** Nothing is undefined or implementation-defined. An operation gives its stated
  result or stops with a named trap (`integer_overflow`, `division_by_zero`, `index_out_of_bounds`, ...) that
  carries the source position and the call stack.
- **The same result everywhere, by specification.** Every result is defined to the bit, floating point and the
  `math` module included, so a program gives the same answer on every machine, at every optimization level and in
  every build; only the limits a host sets can end a run differently. So far this is tested on one platform (see
  [Status](#status)).
- **Values, not hidden sharing.** Structs, arrays, maps and strings are values: changing one never changes
  another. Storage is shared until it is written, and there is no garbage collector.

**For the host that embeds it**

- **One library, one header,** and the same in C. Link `libpyco_script.a` and include `pyco-script/pyco_script.h`, or
  `pyco-script/pyco_script_c.h` from C. The library uses no C++ standard library, no exceptions and no RTTI, so a C
  project links it by its C compiler, with no C++ runtime. It keeps no global state a run depends on.
- **Your allocator, your files.** Every byte goes through an `allocator_t`: pass your own, or none for the C
  library's heap. Source is read through your callbacks, so the library needs no file system.
- **A script's failure is a trap, not a crash.** The VM runs only bytecode its verifier has accepted, and every
  failure is a trap the host reads back. Calls nest only to a recursion limit (1,024 unless the host sets another).
  A step budget stops a loop or a recursion that never ends, a work budget bounds a call's time at the same place in
  every run, an allocator with a cap, such as the arena, bounds what its values take, and another thread may interrupt
  it.
- **Threads are simple.** A compiled program is immutable and shared freely; each thread runs it in its own
  execution context.

## A closer look

Failure is a value, and `try` passes it on:

```pyco
stock_error :: enum { unknown, short(missing int) }

take :: function(&mutable stock [string: int], name string, count int) int or stock_error {
    have := stock[name] else {
        fail stock_error.unknown
    }
    if have < count {
        fail stock_error.short(count - have)
    }
    stock[name] = have - count
    return have - count
}

restock :: function(&mutable stock [string: int]) int or stock_error {
    left := try take(&mutable stock, "bolts", 30)
    return left + try take(&mutable stock, "nuts", 80)
}

main :: function() string {
    stock := [string: int]{}
    stock["bolts"] = 100
    stock["nuts"] = 50

    return match restock(&mutable stock) {
        .ok(left) => "{left} left"
        .failed(error) => match error {
            .unknown => "no such part"
            .short(missing) => "{missing} short, {stock["bolts"] ?? 0} bolts kept"
        }
    }
}
# "30 short, 70 bolts kept"
```

Functions run at compile time, and generics are checked once against their constraints:

```pyco
primes_below :: function(limit int) []int {
    found := []int{}
    for candidate in 2 ..< limit {
        prime := true
        for known in found {
            if candidate % known == 0 {
                prime = false
                break
            }
        }
        if prime {
            found.push(candidate)
        }
    }
    return found
}

# The compiler runs the call: the program holds the finished array.
PRIMES :: primes_below(100)

largest :: function[T: ordered](&items []T) ?T {
    best := items.last() else {
        return none
    }
    for item in items {
        if item > best {
            best = item
        }
    }
    return best
}

main :: function() int {
    return PRIMES.length() * 1000 + (largest(PRIMES) ?? 0)
}
# 25097
```

When something goes wrong, the report says where. Assigning a string to an `int` named `count` does not compile:

```text
main.pyco:3:13: error E0316: a value of the wrong type
 3 |     count = "ten"
   |             ^^^^^
```

And a function `average` that `main` calls with a count of zero traps when it divides:

```text
division_by_zero in average at main.pyco:2:18
  called from main at main.pyco:6:12
```

## The language

| Area | What the language has |
|---|---|
| Scalars | `bool`, signed and unsigned integers from 8 to 64 bits, `float` and `float64`; checked arithmetic and explicit conversions |
| Data | Structs with methods and default values, enums with payloads, fixed and growable arrays, maps, strings with interpolation and format specifiers |
| Missing and failed values | Optionals (`?T`, `??`, `?.`, the `else` guard), results (`T or E`, `fail`, `try`, `must`) |
| Control flow | `if`, `while`, `for` over ranges and collections, `match` with exhaustiveness checking, labels, `defer`, `assert` |
| Abstraction | Functions as values with captures, interfaces satisfied implicitly, generics with constraints, aliases and distinct types |
| Math | `vec2` to `vec4`, integer vectors, quaternions, `mat3` and `mat4` built in; a `math` module specified to the bit |
| Programs | Modules with imports and `export`, constant expressions and calls evaluated at compile time |

The full language is in the [specification](docs/language/README.md), with its [grammar](docs/language/grammar.md)
and the [catalogue of diagnostics](docs/language/diagnostics.md). The specification is normative, and every example
in it states its expected result and is checked by the test suite. A rule it marks as pending review may still
change.

## Embedding

```cpp
#include <pyco-script/pyco_script.h>
#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// A function of the host's, which a script calls as `game.log`.
static void log_line(text_t line)
{
    printf("script: %.*s\n", (int)line.length, line.data);
}

int main()
{
    const char *source =
        "import game\n"
        "\n"
        "export damage :: function(attack int, armor int) int {\n"
        "    dealt := if attack > armor then attack - armor else 0\n"
        "    game.log(\"{attack} against {armor}\")\n"
        "    return dealt\n"
        "}\n";

    // What scripts may import: modules of functions, types, constants and events, by C++'s own types.
    host_t *host = create_host();
    add_function(add_module(host, "game"), "log", log_line);

    // Compile. A compiler context holds the diagnostics; a program is immutable and can be shared across threads.
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    if (compile_text(compiler, {source, (uint32_t)strlen(source)}, {.host = host}, &program) != compiled_t::compiled)
    {
        text_t report = diagnostics_text(compiler);
        fwrite(report.data, 1, report.length, stderr);
        return 1;
    }

    // Find a function once, by its name and the C++ signature the host calls it by.
    reason_t why;
    const entry_t<int32_t(int32_t, int32_t)> damage = find_entry<int32_t(int32_t, int32_t)>(program, "damage", &why);
    if (!damage)
    {
        fprintf(stderr, "%s\n", why.text); // the program has no such function, or another signature
        return 1;
    }

    // Call it as often as needed. An execution context belongs to one thread.
    context_t *context = create_context();
    int32_t dealt = 0;
    if (call(context, damage, &dealt, 12, 5) == call_status_t::returned)
    {
        printf("damage: %d\n", dealt);
    }
    else
    {
        text_t trap = render_trap(context); // the trap's name, source position and call stack
        fwrite(trap.data, 1, trap.length, stderr);
    }

    destroy(context);
    destroy(program);
    destroy(compiler);
    destroy(host);
    return 0;
}
```

It prints:

```text
script: 12 against 5
damage: 7
```

From C, or from a language that can call C, a host includes `pyco_script_c.h`, C99 by itself. It has every plain
function of the C++ header under a C name, and the same structs, member by member. This one prints the same:

```c
#include <pyco-script/pyco_script_c.h>
#include <stdio.h>
#include <string.h>

static void log_line(pyco_script_host_call_t *call, void *function_data)
{
    const pyco_script_string_t *line = pyco_script_argument_bytes(call, 0, sizeof(*line));
    const pyco_script_text_t text = pyco_script_text_of(*line);
    (void)function_data;
    printf("script: %.*s\n", (int)text.length, text.data);
}

int main(void)
{
    const char *source =
        "import game\n"
        "\n"
        "export damage :: function(attack int, armor int) int {\n"
        "    dealt := if attack > armor then attack - armor else 0\n"
        "    game.log(\"{attack} against {armor}\")\n"
        "    return dealt\n"
        "}\n";

    // A function of the host's by its row: its name, its signature as a script writes it, and what is called.
    pyco_script_host_t *host = pyco_script_create_host(NULL);
    const pyco_script_function_row_t log = {.name = "log", .signature = "function(line string)", .called = log_line};
    pyco_script_add_function(pyco_script_add_module(host, "game"), &log);

    pyco_script_compiler_t *compiler = pyco_script_create_compiler(NULL);
    pyco_script_program_t *program = NULL;
    const pyco_script_compile_options_t options = {.host = host};
    const pyco_script_text_t text = {source, (uint32_t)strlen(source)};
    if (pyco_script_compile_text(compiler, text, &options, &program) != PYCO_SCRIPT_COMPILED_COMPILED)
    {
        const pyco_script_text_t report = pyco_script_diagnostics_text(compiler);
        fwrite(report.data, 1, report.length, stderr);
        return 1;
    }

    pyco_script_reason_t why;
    const pyco_script_function_t damage = pyco_script_find(program, "damage", "function(attack int, armor int) int", &why);
    if (why.length > 0)
    {
        fprintf(stderr, "%s\n", why.text);
        return 1;
    }

    // What the call takes and then what it gives, each by its address and its size.
    const int32_t attack = 12;
    const int32_t armor = 5;
    int32_t dealt = 0;
    const pyco_script_argument_t values[] = {
        {.address = &attack, .size = sizeof(attack)},
        {.address = &armor, .size = sizeof(armor)},
        {.address = &dealt, .size = sizeof(dealt)},
    };
    pyco_script_context_t *context = pyco_script_create_context(NULL);
    if (pyco_script_call(context, damage, values, 3, NULL) == PYCO_SCRIPT_CALL_STATUS_RETURNED)
    {
        printf("damage: %d\n", (int)dealt);
    }
    else
    {
        const pyco_script_text_t trap = pyco_script_render_trap(context);
        fwrite(trap.data, 1, trap.length, stderr);
    }

    pyco_script_destroy_context(context);
    pyco_script_destroy_program(program);
    pyco_script_destroy_compiler(compiler);
    pyco_script_destroy_host(host);
    return 0;
}
```

With CMake, add your clone as a subdirectory and link the library. Added this way, the library and its link checks
are built, and no test is:

```cmake
add_subdirectory(path/to/your/clone)
target_link_libraries(my_host PRIVATE pyco_script)
```

A language that loads a library and can't link one, as C#, Python and Java, takes the C functions as a shared library,
which is built where it is asked for and shows nothing else:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DPYCO_SCRIPT_BUILD_TESTS=OFF -DPYCO_SCRIPT_BUILD_C_LIBRARY=ON
cmake --build build --target pyco_script_c
```

[`tests/c/shared.py`](tests/c/shared.py) is a host in Python over it, its types made from the header.

Without CMake, compile as C++20 with the repository's root and `pyco-script/config/` on the include path: the header
includes `pyco_script_config.h`, the library's compile-time constants, which a host may replace with a copy of its own.

[`examples/`](examples/README.md) holds a whole host to read: a world of 200 creatures moved by a script, with a trap handled
and the script replaced while it runs.

A host's own structs, enums and handles cross the same way: describe a struct's fields once, and scripts read and write
the host's memory where it stands. A batch runs one script function over arrays of the host's in a single call. Events
tell a host what happened, annotations mark a script's declarations for its tools, and reflection reads what a compiled
program declares.

[`pyco-script/pyco_script.h`](pyco-script/pyco_script.h) is the whole public API and documents each call: compiling
from a host's files or from one text, diagnostics as structs, text or JSON, what a host offers its scripts, calls and
batches, values a host keeps, limits, interrupts, traps, and an arena allocator for the strings, arrays, maps and
interface values a call makes. [`pyco-script/pyco_script_c.h`](pyco-script/pyco_script_c.h) is the same in C, and says for
each type of a script's what a C host writes for it.

## Status

Pyco Script is being built in milestones. `main` is the development branch and can hold work in progress between
them.

**Works today**

- The whole pipeline: lexer, parser, type checker, SSA IR with optimization passes, bytecode generation, the
  bytecode verifier and the VM.
- The specification's examples: 556 of 587 pass as tests. The other 31 need coroutines, which aren't built yet, and are
  listed in [`tests/spec/unsupported.txt`](tests/spec/unsupported.txt). The compiler names the missing feature when a
  program uses it.
- The host API: a host's modules of functions, types, properties, constants, events and annotations; typed calls in
  both directions and batches over a host's arrays; values a host keeps and takes to another program; reflection; limits
  and traps.

**Not built yet**

- Coroutines (`async`, `await`, tasks).
- Tooling: a command-line compiler, serialized bytecode with a runtime-only library, hot reload.
- A stable release. Until then the API and the bytecode format may change.

**Platforms.** Development and testing happen on macOS on Apple Silicon with Apple clang. The code is written to be
portable (a `gcc` preset and MSVC code paths exist), but neither has been built yet, and no other platform or
compiler has been verified.

## Building and testing

You need CMake 3.25 or newer, make and a C++20 compiler (Apple clang is the one tested). The optimized presets,
`release` and `dev`, also need Python 3 for their checks. On macOS the test runs go under lldb, from Xcode's
command-line tools.

```sh
cmake --preset debug          # configure
cmake --build --preset debug  # build the library, its checks and the test suites
ctest --preset debug          # run every suite
```

`debug` is the default for development. Other presets include `release` (what a host ships), `dev` (optimized with
asserts) and `sanitize` (AddressSanitizer and UndefinedBehaviorSanitizer). Each builds into `build/<preset>/`.

Correctness is held by more than unit tests:

- **The specification is the test suite.** Every example in `docs/language/` is compiled. Each one the compiler
  supports is run unoptimized and optimized, and both runs must agree with its stated result; each of the others
  must stop naming the feature it needs.
- **Independent engines must agree.** An IR interpreter, a bytecode evaluator and the VM run the same programs and
  are compared.
- **Some answers are known apart from the compiler.** [`tests/answers/`](tests/answers/) holds nearly
  seventeen thousand programs whose results were worked out from the specification with no part of the library, and each
  must give its own at both levels.
- **Fuzzing.** A program generator and a coverage-guided fuzzer exercise the compiler, the verifier and the VM;
  past failures are kept in `tests/corpus/` and replayed on every run.
- **Build checks.** The build fails if the library gains a dependency outside its allowlist or a module reaches
  into a layer above it.

[`docs/claude/verification.md`](docs/claude/verification.md) describes every preset, suite and check. It is the
project's working document, so it also cites plan and finding numbers that are not part of this repository.

## Benchmarks

[`benchmarks/`](benchmarks/README.md) holds kernels written in Pyco Script beside C++ references of the same
algorithm, and a runner, a host of the public API alone, that times each kernel beside its references. Recorded
runs are kept beside them as baselines. The newest is [`m6-baseline.txt`](benchmarks/m6-baseline.txt), on an Apple
M4 Pro with nothing else running. Its times, as multiples of optimized C++'s:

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

The milestone before, M5, has 45 of these 53 kernels in its baseline. M6 runs them in 0.46 of its time, in the
geometric mean. 40 of the 53 are within the milestone's aims beside C++. Written in typed GDScript, Godot's own
language, seventeen of them take 6.8 times as long as in Pyco Script
([the table](benchmarks/README.md#beside-gdscript)).

## Repository layout

| Path | Contents |
|---|---|
| `pyco-script/pyco_script.h` | The public header |
| `pyco-script/pyco_script_c.h` | The public header for C, and for every language that can call it |
| `pyco-script/src/` | The library, one directory per module: `core`, `source`, `diagnostics`, `syntax`, `bytecode`, `host`, `vm`, `semantic`, `ir`, `codegen`, `compile_time`, `api` |
| `docs/language/` | The language specification |
| `tests/` | The test suites, the oracles they compare against, the fuzzer and its corpora |
| `examples/` | Programs that embed Pyco Script, written to be read |
| `benchmarks/` | Benchmark kernels, C++ references and the runner |
| `tools/` | Generators for committed tables, and the verification scripts |

[`docs/claude/layout.md`](docs/claude/layout.md), another working document, describes each part in detail.

## License

Pyco Script is released under the [MIT License](LICENSE).
