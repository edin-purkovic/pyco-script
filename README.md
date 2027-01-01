# Pyco Script

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)
![Status: in development](https://img.shields.io/badge/status-in%20development-orange.svg)

**A fast, statically typed scripting language for game engines and tools.** Scripts compile to optimized bytecode that
is verified before it runs. Embedding it takes one static library and one header, from C++ or from C.

```pyco
import math

enemy :: struct {
    name string,
    at vec2,
    health int = 100,
}

# Takes the damage, and says whether that was the end of it.
enemy.hit :: mutable function(damage int) bool {
    this.health = max(this.health - damage, 0)
    return this.health == 0
}

# Hits everything near the blast, the nearer the harder.
explode :: function(&mutable enemies []enemy, center vec2) int {
    fallen := 0
    for &mutable one in enemies {
        distance := math.distance(one.at, center)
        if distance < 10.0 && one.hit(int(100.0 - distance * 10.0)) {
            fallen++
        }
    }
    return fallen
}

main :: function() string {
    enemies := [
        enemy { .name = "bat", .at = vec2(1.0, 2.0), .health = 30 },
        enemy { .name = "troll", .at = vec2(3.0, 4.0) },
    ]
    fallen := explode(&mutable enemies, vec2(0.0, 0.0))
    return "{fallen} down, the {enemies[1].name} has {enemies[1].health} left"
}
# "1 down, the troll has 50 left"
```

[Quick start](#quick-start) · [Language tour](#language-tour) · [Embedding](#embedding) ·
[Performance](#performance) · [Status](#status) · [Documentation](#documentation)

> [!NOTE]
> Pyco Script is in development. Coroutines and the command-line tools are not built yet, the API may still change, and
> it has been built and tested on macOS with Apple Silicon only. See [Status](#status).

## Why Pyco Script

- **Mistakes are found before the script runs.** Types are static and inferred (`count := 5`), and an error names the
  place, the reason and, where there is one, the fix.
- **A failure is a trap, not a crash.** Nothing in the language is undefined. What goes wrong at run time stops the
  script with a named trap, its source position and its call stack, and the host carries on.
- **Every call can be bounded.** A budget of steps or of work stops a loop that never ends, and another thread can
  interrupt a call.
- **No null, no exceptions, no garbage collector.** A value that may be missing is a `?T`, a call that may fail returns
  `T or E`, and the compiler makes you handle both. Arrays, maps and strings are values: changing one never changes
  another.
- **One answer.** Every result is specified to the bit, floating point and the `math` module included, and the
  optimizer may not change it.
- **Made for games.** Vectors, quaternions and matrices are built in, scripts work on the host's own memory, and one
  call runs a script over a whole array of entities.
- **Easy to embed.** It needs the C library alone: no C++ standard library, no exceptions and no RTTI. Memory goes
  through your allocator, files through your callbacks, and no run depends on global state.

## Quick start

You need CMake 3.25 or newer, make and a C++20 compiler. Build the library, then an
[example](examples/README.md) host that moves 200 creatures by a script:

```sh
git clone https://github.com/edin-purkovic/pyco-script.git
cd pyco-script
cmake --preset release -DPYCO_SCRIPT_BUILD_TESTS=OFF
cmake --build --preset release
c++ -std=c++20 -I. -Ipyco-script/config examples/wanderers/wanderers.cpp build/release/lib/libpyco_script.a -o build/wanderers
build/wanderers examples/wanderers
```

Now change [`examples/wanderers/wanderer.pyco`](examples/wanderers/wanderer.pyco) and run it again. Nothing needs to be
rebuilt: the host compiles the script when it starts.

## Language tour

Enums carry values, `match` must cover every case, and a failure is a value that `try` passes on to the caller:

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
squares :: function(count int) []int {
    made := []int{}
    for number in 1 ..= count {
        made.push(number * number)
    }
    return made
}

# The compiler runs the call, so the program holds the finished array.
SQUARES :: squares(12)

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
    return largest(SQUARES) ?? 0
}
# 144
```

An error says what is wrong and where. Assigning a string to an `int` named `count` does not compile:

```text
main.pyco:3:13: error E0316: a value of the wrong type
 3 |     count = "ten"
   |             ^^^^^
```

A function `average` that `main` calls with a count of zero traps when it divides:

```text
division_by_zero in average at main.pyco:2:18
  called from main at main.pyco:6:12
```

### What the language has

| Area | |
|---|---|
| **Scalars** | `bool`, signed and unsigned integers from 8 to 64 bits, `float` and `float64`; checked arithmetic and explicit conversions |
| **Data** | Structs with methods and default values, enums with payloads, strings with interpolation and format specifiers |
| **Collections** | Fixed and growable arrays, maps and spans; sorting; `sum`, `min`, `max` and `fill` over a whole array at once |
| **Missing and failed values** | Optionals (`?T`, `??`, `?.`, the `else` guard), results (`T or E`, `fail`, `try`, `must`) |
| **Control flow** | `if`, `while`, `for` over ranges and collections, exhaustive `match`, labels, `defer`, `assert` |
| **Abstraction** | Functions as values with captures, interfaces satisfied implicitly, generics with constraints, aliases and distinct types |
| **Math** | `vec2` to `vec4`, integer vectors, quaternions, `mat3` and `mat4`; a `math` module specified to the bit |
| **Programs** | Modules with imports and `export`, constants and calls evaluated at compile time, annotations a host can read |

The [language specification](docs/language/README.md) covers all of it, chapter by chapter.

## Embedding

A host offers functions, compiles a script and calls it with plain C++ types:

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

Add your clone to a CMake project and link the library. Added this way, no test is built:

```cmake
add_subdirectory(path/to/your/clone)
target_link_libraries(my_host PRIVATE pyco_script)
```

Without CMake, compile as C++20 with the repository's root and `pyco-script/config/` on the include path, and link
`libpyco_script.a`.

There is more a host can do:

| | |
|---|---|
| **Share its types** | Describe a struct, an enum or a handle once, and scripts read and write the host's memory where it stands |
| **Run batches** | One script function over arrays of the host's, in a single call |
| **Exchange events** | Scripts emit what happened, and the host listens |
| **Read a script's declarations** | Fields, defaults, comments and annotations, as an editor needs them |
| **Set limits** | Steps, work, call depth and memory for each call, and an interrupt from another thread |
| **Use threads** | A compiled program is immutable and shared freely, and each thread runs it in its own context |
| **Replace a script** | A script's values can be carried into a newly compiled program, as the [example](examples/README.md) does |

<details>
<summary><b>The same host in C, and Pyco Script from other languages</b></summary>

<br>

[`pyco_script_c.h`](pyco-script/pyco_script_c.h) is C99 by itself. It has every plain function of the C++ header under
a C name, and the same structs, member by member. This prints the same as the C++ host above:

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

A language that loads a library and can't link one, as C#, Python and Java, takes the C functions as a shared library:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DPYCO_SCRIPT_BUILD_TESTS=OFF -DPYCO_SCRIPT_BUILD_C_LIBRARY=ON
cmake --build build --target pyco_script_c
```

[`tests/c/shared.py`](tests/c/shared.py) is a host in Python over it.

</details>

## Performance

Pyco Script is interpreted. Times are in milliseconds on an Apple M4 Pro, and lower is better. The first four columns
are interpreters, and the last two run as machine code:

| Benchmark | Pyco Script | JavaScript, no JIT | GDScript | Python | JavaScript, JIT | C++ |
|---|---|---|---|---|---|---|
| `fib`: recursive calls | **91** | 404 | 2,219 | 565 | 31 | 14 |
| `loops`: nested integer loops | **60** | 1,025 | 478 | 728 | 22 | 12 |
| `hash`: bytes into a hash | **43** | 261 | 309 | 1,152 | 18 | 18 |
| `sieve`: primes in an array | **132** | 334 | 654 | 727 | 66 | 16 |
| `particles`: 10,000 structs of vectors | **112** | 958 | 594 | 2,052 | 46 | 16 |
| `nbody`: 64 bodies pulling on each other | **113** | 811 | 649 | 1,769 | 29 | 16 |
| `flock`: 48 birds steering together | **110** | 690 | 695 | 1,773 | 32 | 16 |
| `turrets`: 64 turrets aiming | **46** | 120 | 174 | 253 | 24 | 15 |

Over seventeen benchmarks JavaScript without its JIT takes 6.5 times as long as Pyco Script on average, GDScript 6.8
times and Python 12 times. With its JIT JavaScript takes about a third of Pyco Script's time. A JIT makes machine code
while a program runs, which iOS and game consoles generally don't let a game do.

Beside optimized C++, 37 of Pyco Script's 53 benchmarks take less than 10 times as long. The furthest from it are
loops that add up an array one number at a time, which C++ turns into vector instructions (46 to 69 times; the array's
own `sum()` avoids the loop), and a host that enters a script again and again for very little work (62 times).

JavaScript ran in JavaScriptCore, the engine of Safari, and Python is CPython 3.14 with no packages. GDScript ran in
Godot 4.7's editor binary, a debug build, so an exported game is faster than these times.
[`benchmarks/`](benchmarks/README.md) has every benchmark with its source, all the results and how they were measured.

## Status

**Works today:** the compiler with its optimizer, the bytecode verifier and the VM; the host API for C++ and C; and the
whole language but for coroutines. Of the specification's 587 examples 556 pass as tests, and the other
[31](tests/spec/unsupported.txt) need coroutines.

**Planned:**

- Coroutines: `async`, `await` and tasks, so that a script can wait across frames
- A command-line tool to check, build and run scripts, and bytecode saved to a file
- Hot reload as part of the library (today a host compiles the new script and carries the values over itself)
- Tests written in Pyco Script
- A first stable release; until then the API and the bytecode format may change

**Platforms:** macOS on Apple Silicon with Apple clang is the one that is built and tested. The code is written to be
portable, with a `gcc` preset and paths for MSVC, but neither has been tried yet.

## Documentation

| | |
|---|---|
| [Language specification](docs/language/README.md) | Every feature, with examples that the test suite runs |
| [Grammar](docs/language/grammar.md) | The whole syntax on one page |
| [Diagnostics](docs/language/diagnostics.md) | Every error and warning, by its code |
| [C++ API](pyco-script/pyco_script.h) and [C API](pyco-script/pyco_script_c.h) | The two public headers, each call documented where it is declared |
| [Examples](examples/README.md) | A whole host to read, with its scripts |
| [Benchmarks](benchmarks/README.md) | What is measured, how, and the results |

## Building and testing

```sh
cmake --preset debug          # configure
cmake --build --preset debug  # build the library, its checks and the test suites
ctest --preset debug          # run every suite
```

Each preset builds into `build/<preset>/`. Use `release` for what a host ships, `dev` for an optimized build with
asserts and `sanitize` for AddressSanitizer and UndefinedBehaviorSanitizer. With the tests, `release` and `dev` also
need Python 3, and on macOS the tests run under lldb, from Xcode's command-line tools.

Three things hold the implementation to the specification:

- **The specification is a test suite.** Every example in it is compiled, and each that the compiler supports runs with
  and without the optimizer and must give its stated result.
- **Independent engines must agree.** An IR interpreter, a bytecode evaluator and the VM run the same programs, and
  nearly 17,000 [generated programs](tests/answers/) have answers worked out without the library.
- **Fuzzing** covers the compiler, the verifier and the VM, and every past failure is replayed on each run.

### Repository layout

| Path | Contents |
|---|---|
| `pyco-script/pyco_script.h`, `pyco_script_c.h` | The public headers, for C++ and for C |
| `pyco-script/src/` | The library, one directory per module: `core`, `source`, `diagnostics`, `syntax`, `bytecode`, `host`, `vm`, `semantic`, `ir`, `codegen`, `compile_time`, `api` |
| `docs/language/` | The language specification |
| `examples/` | Programs that embed Pyco Script, written to be read |
| `tests/` | The test suites, the oracles they compare against, the fuzzer and its corpora |
| `benchmarks/` | The benchmarks, their versions in C++ and other languages, and the runner |
| `tools/` | Generators for committed tables, and the verification scripts |

## Contributing

Pyco Script isn't taking outside contributions yet, so please don't send pull requests for now. The language and its API
are still changing.

Bug reports are welcome: [open an issue](https://github.com/edin-purkovic/pyco-script/issues) with the script, what you
expected, what happened instead, and your platform and compiler.

## License

Pyco Script is released under the [MIT License](LICENSE).
