# Layout

What is where in the repository, and the one rule each part keeps.

| Path | What it holds |
|---|---|
| `CLAUDE.md` | The session rules, and pointers into `docs/` and `plans/` |
| `CMakeLists.txt` | The `pyco` static library, the dependency check, and `tests/` when Pyco is the top-level project |
| `CMakePresets.json` | The presets: `debug`, `dev`, `release`, `sanitize`, and the unverified `gcc` ([verification](verification.md)) |
| `.clang-format` | The formatting of every C++ file |
| `cmake/pyco_flags.cmake` | `pyco_configure_target()`: the language level, warnings and code generation of every target, in one place |
| `cmake/pyco_dependency_check.cmake` | The check that `libpyco.a` uses no symbol outside its allowlist (no C++ standard library, no exceptions, no RTTI) |
| `cmake/pyco_expect_run.cmake` | Runs a program, under lldb when it is expected to trap, and checks its exit code and output, for the failure-path test entries |
| `pyco/pyco.h` | **The public header**, and the only one a host includes: namespace `pyco` and nothing that depends on how the library was built. So far `allocator_t` and `heap_allocator()` |
| `pyco/config/pyco_config.h` | The compile-time configuration; a host overrides it by pointing `PYCO_CONFIG_DIRECTORY` at a copy |
| `pyco/src/internal.h` | The seams between modules: `PYCO_ASSERT`, `PYCO_COUNT_OF`, `PYCO_UNUSED`, the allocation wrappers, arenas, the tracking allocator, the containers (it includes `core/containers.h` last), and what else several modules share |
| `pyco/src/core/` | The core module: `assert.cpp` (a failed assert), `allocator.cpp` (the wrappers every allocation goes through), `heap_allocator.cpp` (the default allocator, on malloc), `arena.cpp`, `tracking_allocator.cpp`, and `containers.h` (views, arrays, the hash map and the pool, all templates). Plan 002 adds strings and hashing |
| `tests/test/` | The test runner, the `pyco-test` library (namespace `pyco::test`, macros `PYCO_CHECK`, `PYCO_REQUIRE`, `PYCO_CHECK_EQUAL`). Each case runs under a fresh tracking allocator, `context->allocator`, and draws from `random_t` seeded with `seed(context)`. `sanitizer_options.cpp` is compiled into each suite itself when the sanitizers are on |
| `tests/runner/` | `pyco-runner-tests`: the runner tested on tables of its own |
| `tests/core/` | `pyco-core-tests`: the internal macros and the build settings they and the VM rely on (`run_tests.cpp`), allocation (`allocation_tests.cpp`) and the containers (`container_tests.cpp`); `cases.h` declares the cases kept outside `run_tests.cpp` |
| `tests/config/` | `pyco-config-override-check`: builds only if the configuration override is found through the include path |
| `docs/language/` | The language specification, which is normative ([README](../language/README.md)) |
| `docs/claude/` | This file and [verification.md](verification.md) |
| `plans/` | `roadmap.md` and one folder per plan |
| `build/<preset>/` | Build output, one directory per preset (ignored by git): `bin/` executables, `lib/` libraries |
| `snapshots/`, `audit/` | The two-session workflow's snapshots and the auditor's copies (ignored by git) |

## Rules the layout keeps

- **One library, one header.** A host links `libpyco.a` and includes `<pyco/pyco.h>`. Nothing in `pyco/src/` is public,
  and the public header holds no asserts, so a host never depends on the library's assert setting.
- **The library depends on nothing.** The dependency check fails the build on any symbol outside its allowlist, in
  every preset. Library and test code include C headers only (`stdint stddef string float math stdio`, and `stdlib` in
  `heap_allocator.cpp` alone, for malloc), never a C++ standard library header; the check enforces the link side of
  that, review the include side.
- **Every allocation names its allocator.** Library code allocates through `core::allocate`, `core::reallocate` and
  `core::free` with a `const allocator_t *`, where null means the heap; only `heap_allocator.cpp` calls malloc.
  Containers hold their allocator and no call takes one. An arena or a tracker is neither moved nor copied once
  `allocator_of` has been called, since the view it returns is its own.
- **A host's configuration replaces the library's whole file.** `pyco.h` includes `<pyco_config.h>` by name, so the
  include path decides; `PYCO_CONFIG_DIRECTORY` is on the library's PUBLIC include path, so library and host agree.
- **Suites are folders.** `tests/<suite>/run_tests.cpp` lists its cases in one table and is built as
  `pyco-<suite>-tests`; `tests/CMakeLists.txt` adds a suite with `pyco_add_suite(<suite> [more sources])`. Cases in a
  suite's other files are declared in its `cases.h`, so the table stays the one list.
- **Tests reach internals by their path.** A suite includes `<pyco/src/internal.h>` and, later, a module's own
  internal header; the library never includes anything from `tests/`.
