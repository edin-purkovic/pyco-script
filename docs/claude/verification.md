# Verification

How to build Pyco, run every suite and check, and what each preset is for. Builds use `-j 4` (the build presets set
it). Run one heavy process at a time: one preset's build or suites, never two at once.

## Presets

| Preset | Build type | Asserts | For |
|---|---|---|---|
| `debug` | Debug, `-O0 -g` | on | Writing and debugging; the default |
| `dev` | RelWithDebInfo, `-O2 -g` | on | Optimized code with asserts on: what the optimizer does to the library, with its checks still in |
| `release` | Release, `-O3` | off | What a host ships; the build benchmarks use |
| `sanitize` | Debug at `-O1` with `-fsanitize=address,undefined -fno-sanitize-recover=all` | on | Memory errors and undefined behavior in Pyco's C++. Any finding stops the program with a nonzero exit, so it fails its suite |
| `gcc` | Debug, with `g++-15` | on | **Unverified.** gcc is not installed on this machine, and installing it needs the user's approval. Until a run of it is recorded here, a claim that Pyco builds with gcc is untested |

Each preset builds into `build/<preset>/`. Every preset uses the same warnings and code generation
(`cmake/pyco_flags.cmake`): C++20, no exceptions, no RTTI, warnings as errors, and `-ffp-contract=off` with no fast-math
flags, because the language promises the same float results on every machine. Leaks are covered by the tracking
allocator (plan 002, stage 02), not by the sanitizer: LeakSanitizer does not run on macOS arm64.

## Build and run

```sh
cmake --preset debug          # configure, once per build directory
cmake --build --preset debug  # build the library, the dependency check and the suites
ctest --preset debug          # run every suite and check of the preset, one at a time
```

Replace `debug` with any preset. From an empty `build/`, configure first. One suite runs on its own as
`build/<preset>/bin/pyco-<suite>-tests`, and takes case names or quoted prefixes:

```sh
build/debug/bin/pyco-core-tests                          # every case of the suite
build/debug/bin/pyco-core-tests count_of_counts_elements  # one case
build/debug/bin/pyco-core-tests 'assert_*'               # every case whose name starts with assert_
build/debug/bin/pyco-core-tests --list                   # the names
```

Exit codes: 0 when every selected case passed, 1 when one failed, 2 for a usage error (an unknown option, a bad case
table, or a name or prefix that matches no case).

## What ctest runs

| Entry | What it checks | Presets |
|---|---|---|
| `pyco-runner-tests` | The test runner: reports, filters, exit codes, bad tables | all |
| `pyco-core-tests` | `PYCO_COUNT_OF`, `PYCO_UNUSED`, the assert setting against the build type, a disabled assert never evaluating its condition, float arithmetic not fused | all |
| `pyco-runner-reports-a-failure` | A deliberately failing case ends the real process with exit code 1 and names its case, file and line | all |
| `pyco-assert-reports-and-traps` | A failing `PYCO_ASSERT`, run under lldb: one line with file, line, condition and message, then a trap | asserts on, on macOS |
| `pyco-config-override-check` | The configuration override is found through the include path (the check is that it builds) | all |

Also part of every build, not of ctest: the **dependency check**, which fails the build when `libpyco.a` needs a symbol
outside the allowlist in `cmake/pyco_dependency_check.cmake`. In the `sanitize` preset it allows the sanitizer
runtime's symbols as well, and only there.

## Formatting

clang-format is not on the PATH here; Xcode provides it. The style is `.clang-format`, checked with clang-format 17
(Apple clang-format 17.0.0); another version may format some constructs differently.

```sh
xcrun clang-format --dry-run --Werror --style=file $(find pyco tests -name '*.h' -o -name '*.cpp')   # check
xcrun clang-format -i --style=file <files>                                                            # apply
```

## A run expected to crash

Anything expected to trap or crash runs under lldb, with no stdin and a time limit, so the debugger catches it and no
crash report or dialog is produced. `cmake/pyco_expect_run.cmake` does this for ctest. By hand, with perl's `alarm` as
the time limit (macOS has no `timeout`):

```sh
perl -e 'alarm 60; exec @ARGV' lldb --batch -o run -k "bt 6" -k quit -- build/debug/bin/pyco-core-tests --deliberate-assert < /dev/null
```

`-k` commands run only after the program has crashed or trapped; with `-o` in their place nothing would run after the
stop.

## By hand

Rows no suite can check on this machine:

- **gcc.** The `gcc` preset, built and run after `brew install gcc` (pending the user's approval).
- **MSVC.** The flags in `cmake/pyco_flags.cmake` are written but have never been built; the assert's `__fastfail`
  branch too. A Windows machine has to build every target and run every suite.
- **The dependency check on MSVC**, where there is no nm: `dumpbin /symbols pyco.lib` and the same allowlist.
- **The failing-assert row off macOS**, where the ctest entry is not registered: run the command above under the
  platform's debugger and look for the `PYCO_ASSERT failed:` line and the stop.
