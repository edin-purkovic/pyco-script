# Pyco Script

Pyco Script is a statically typed scripting language made to be embedded in game engines and tools. Source compiles
to optimized, verified bytecode, which a register VM runs. Embedding it takes one static library and one header.

```pyco
shape :: enum { circle(radius float), rectangle(width float, height float) }

area :: function(item shape) float {
    return match item {
        .circle(radius) => 3.0 * radius * radius
        .rectangle(width, height) => width * height
    }
}

main :: function() string {
    shapes := []shape{}
    shapes.push(shape.circle(1.0))
    shapes.push(shape.rectangle(2.0, 4.5))

    total := 0.0
    for item in shapes {
        total += area(item)
    }
    return "{shapes.length()} shapes cover {total:.1} units"
}
# "2 shapes cover 12.0 units"
```

> **Status: in development.** The compiler and VM run most of the language today, and a host can compile programs
> and call their functions. Host bindings, coroutines and the command-line tools are not built yet, and the API will
> still grow. See [Status](#status).

## Why Pyco Script

**For the people who write scripts**

- **Static types that stay out of the way.** `count := 5` infers its type; mistakes are compile errors with a code,
  a source position and, where there is one, a fix.
- **No null and no exceptions.** A value that may be missing is an optional (`?T`); an operation that may fail
  returns a result (`T or E`). The compiler makes you handle both.
- **Every operation is defined.** Nothing is undefined or implementation-defined. An operation gives its stated
  result or stops with a named trap (`integer_overflow`, `division_by_zero`, `index_out_of_bounds`, ...) that
  carries the source position and the call stack.
- **The same result everywhere.** A program gives the same answer on every machine, at every optimization level
  and in every build, floating point and the `math` module included.
- **Values, not hidden sharing.** Structs, arrays, maps and strings are values: changing one never changes
  another. Storage is shared until it is written, and there is no garbage collector.

**For the host that embeds it**

- **One library, one header.** Link `libpyco_script.a` and include `pyco-script/pyco_script.h`. The library uses
  no C++ standard library, no exceptions and no RTTI, and has no global state.
- **Your allocator, your files.** Every byte goes through an allocator you pass in, and source is read through
  callbacks, so the library assumes no heap and no file system.
- **Scripts cannot take the host down.** The VM runs only bytecode its verifier has accepted. Each call can be given
  a step budget and a recursion limit, and can be interrupted from another thread.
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

When something goes wrong, the report says where:

```text
main.pyco:3:13: error E0316: a value of the wrong type
 3 |     count = "ten"
   |             ^^^^^
```

```text
division_by_zero in average at main.pyco:2:18
  called from main at main.pyco:6:12
```

## The language

| | |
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
in it states its expected result and is run as a test.

## Embedding

```cpp
#include <pyco-script/pyco_script.h>
#include <stdio.h>
#include <string.h>

using namespace pyco_script;

int main()
{
    const char *source =
        "export damage :: function(attack int, armor int) int {\n"
        "    return if attack > armor then attack - armor else 0\n"
        "}\n";

    // Compile. A compiler context holds the diagnostics; a program is immutable and can be shared across threads.
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    if (compile_text(compiler, {source, (uint32_t)strlen(source)}, {}, &program) != compiled_t::compiled)
    {
        text_t report = diagnostics_text(compiler);
        fwrite(report.data, 1, report.length, stderr);
        destroy(compiler);
        return 1;
    }

    // Find a function once, by its name and the signature the host expects.
    parameter_t parameters[] = {{value_type_t::int32, parameter_mode_t::value}, {value_type_t::int32, parameter_mode_t::value}};
    value_type_t results[] = {value_type_t::int32};
    function_t damage = find(program, {"damage", 6}, {parameters, 2, results, 1});

    // Call it as often as needed. An execution context belongs to one thread.
    context_t *context = create_context();
    value_t arguments[] = {{value_type_t::int32, {.int32 = 12}}, {value_type_t::int32, {.int32 = 5}}};
    value_t result[1];
    if (call(context, damage, arguments, 2, result, 1) == call_status_t::returned)
    {
        printf("damage: %d\n", result[0].as.int32); // damage: 7
    }
    else
    {
        text_t trap = render_trap(context); // the trap's name, source position and call stack
        fwrite(trap.data, 1, trap.length, stderr);
    }

    destroy(context);
    destroy(program);
    destroy(compiler);
    return 0;
}
```

With CMake, add the repository as a subdirectory and link the library. Added this way, only the library is built:

```cmake
add_subdirectory(pyco-script)
target_link_libraries(my_host PRIVATE pyco_script)
```

[`pyco-script/pyco_script.h`](pyco-script/pyco_script.h) is the whole public API and documents each call: compiling
from a host's files or from one text, diagnostics as structs, text or JSON, limits, interrupts, traps, and an arena
allocator for the memory a call uses.

## Status

Pyco Script is being built in milestones, each verified before the next begins.

**Works today**

- The whole pipeline: lexer, parser, type checker, SSA IR with optimization passes, bytecode generation, the
  bytecode verifier and the VM.
- Every chapter of the specification except host modules, annotations and coroutines. Of the specification's 531
  examples, 463 pass as tests; the other 68 need one of those features and are listed in
  [`tests/spec/unsupported.txt`](tests/spec/unsupported.txt). The compiler names the missing feature when a program
  uses one.
- The host API above: compile, find, call with scalar arguments and results, limits and traps.

**Not built yet**

- Host modules: a host's own types, functions and events, annotations, and values richer than scalars across the
  boundary.
- Coroutines (`async`, `await`, tasks).
- Tooling: a command-line compiler, serialized bytecode with a runtime-only library, hot reload.
- A stable release. Until then the API and the bytecode format may change.

**Platforms.** Development and testing happen on macOS on Apple Silicon with Apple clang. The code is written to be
portable (a `gcc` preset and MSVC code paths exist), but no other platform has been verified yet.

## Building and testing

You need CMake 3.25 or newer and a C++20 compiler.

```sh
cmake --preset release          # configure
cmake --build --preset release  # build the library, its checks and the test suites
ctest --preset release          # run every suite
```

Other presets include `debug` (the default for development), `dev` (optimized with asserts) and `sanitize`
(AddressSanitizer and UndefinedBehaviorSanitizer). Each builds into `build/<preset>/`.

Correctness is held by more than unit tests:

- **The specification is the test suite.** Every example in `docs/language/` is compiled and run, unoptimized and
  optimized, and both runs must agree with the stated result.
- **Independent engines must agree.** An IR interpreter, a bytecode evaluator and the VM run the same programs and
  are compared.
- **Fuzzing.** A program generator and a coverage-guided fuzzer exercise the compiler, the verifier and the VM;
  past failures are kept in `tests/corpus/` and replayed on every run.
- **Build checks.** The build fails if the library gains a dependency outside its allowlist or a module reaches
  into a layer above it.

[`docs/claude/verification.md`](docs/claude/verification.md) describes every preset, suite and check.

## Benchmarks

[`benchmarks/`](benchmarks/README.md) holds kernels written in Pyco Script beside C++ references of the same
algorithm, and a runner that times both through the public API. Recorded runs are kept beside them as baselines.

## Repository layout

| Path | Contents |
|---|---|
| `pyco-script/pyco_script.h` | The public header |
| `pyco-script/src/` | The library, one directory per module: `core`, `source`, `diagnostics`, `bytecode`, `vm`, `syntax`, `semantic`, `ir`, `codegen`, `compile_time`, `api` |
| `docs/language/` | The language specification |
| `tests/` | The test suites, the oracles they compare against, the fuzzer and its corpora |
| `benchmarks/` | Benchmark kernels, C++ references and the runner |
| `tools/` | Generators for committed tables, and the verification scripts |

[`docs/claude/layout.md`](docs/claude/layout.md) describes each part in detail.

## License

No license has been chosen yet.
