# Verification

How to build Pyco Script, run every suite and check, and what each preset is for. Builds use `-j 4` (the build presets
set it). Run one heavy process at a time: one preset's build or suites, never two at once.

## Presets

| Preset | Build type | Asserts | For |
|---|---|---|---|
| `debug` | Debug, `-O0 -g` | on | Writing and debugging; the default |
| `dev` | RelWithDebInfo, `-O2 -g` | on | Optimized code with asserts on: what the optimizer does to the library, with its checks still in |
| `release` | Release, `-O3` | off | What a host ships; the build benchmarks use |
| `sanitize` | Debug at `-O1` with `-fsanitize=address,undefined -fno-sanitize-recover=all` | on | Memory errors and undefined behavior in Pyco Script's C++. Any finding stops the program with exit status 1, so it fails its suite. The suites set `abort_on_error=0`, so a finding never calls abort() and no crash report is written |
| `debug-switch` | Debug, `-O0 -g`, with `PYCO_SCRIPT_VM_SWITCH_DISPATCH` | on | The VM dispatched by a switch, D8's fallback for a compiler without computed goto, which MSVC always builds (plans/003 09 R1): after the four, the suites whose binary links `vm::run` run on it, with their ctest entries, so the fallback is run here; each preset run lists them from `nm` (at 10-1 the VM's, the API's, the spec's, codegen's and the generator's), and every other suite is `debug`'s code, already run there (CLAUDE.md, the amendment of 2026-10-27). `pyco-script-vm-tests`' first case prints the dispatch a build has |
| `coverage` | Debug, `-O0 -g`, with `PYCO_SCRIPT_COVERAGE`: the library's modules alone built with `-fprofile-instr-generate -fcoverage-mapping`, every program linked with the profile runtime, and the VM counting its dispatches by row | on | The coverage run (plans/003 10 R5), and nothing else: `ctest --preset coverage` runs its one entry, `pyco-script-coverage`, below. It is not one of the presets' ordinary runs |
| `fuzz` | `sanitize`'s, with `PYCO_SCRIPT_FUZZ`: the library's modules alone built with `-fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp`, `core/tracking_allocator.cpp` excepted (AQ50), whose callbacks the fuzzer's library defines (plans/003 10 R16) | on | The coverage-guided fuzzer (below): `ctest --preset fuzz` runs every entry with the library instrumented, the fuzzer's self-tests and the two targets among them, at each snapshot from 003-10-3 on, after the five; and the targets' long runs. clang's alone (R23) |
| `gcc` | Debug, with `g++-15` | on | **Unverified.** gcc is not installed on this machine, and installing it needs the user's approval. Until a run of it is recorded here, a claim that Pyco Script builds with gcc is untested |

Each preset builds into `build/<preset>/`. Every preset uses the same warnings and code generation
(`cmake/pyco_script_flags.cmake`): C++20, no exceptions, no RTTI, warnings as errors, and `-ffp-contract=off` with no
fast-math flags, because the language promises the same float results on every machine. Leaks are caught by the tracking
allocator every case runs under ([below](#memory-in-the-suites)), not by the sanitizer: LeakSanitizer does not run on
macOS arm64.

## Build and run

```sh
cmake --preset debug          # configure, once per build directory
cmake --build --preset debug  # build the library, the dependency check and the suites
ctest --preset debug          # run every suite and check of the preset, one at a time
```

Replace `debug` with any preset. From an empty `build/`, configure first. One suite runs on its own as
`build/<preset>/bin/pyco-script-<suite>-tests`, and takes case names or quoted prefixes:

```sh
build/debug/bin/pyco-script-core-tests                          # every case of the suite
build/debug/bin/pyco-script-core-tests count_of_counts_elements  # one case
build/debug/bin/pyco-script-core-tests 'assert_*'               # every case whose name starts with assert_
build/debug/bin/pyco-script-core-tests --list                   # the names
build/debug/bin/pyco-script-semantic-tests --without-growth     # every case but the long-input ones
```

Exit codes: 0 when every selected case passed, 1 when one failed, 2 for a usage error (an unknown option, a bad case
table, a name or prefix that matches no case, `--without-growth` included, `--break-at=` or `--iterations=` without a
number of 1 or more, or `--case-seconds=`, `--case-bytes=` or `--seed=` without a number).

**Each case has a time limit,** `--case-seconds=N` seconds of wall-clock time, the preset's (`CASE_SECONDS` in
`tests/test/test.h`, compiled in from `PYCO_SCRIPT_CASE_SECONDS`; the table below) unless given, and `--case-seconds=0`
is none, as the long fuzz runs give it. A case past its limit can't be stopped in
its own process, so a watchdog thread writes `FAIL <case>: past its N s limit` and `<program>: case <case> passed its
time limit, so the run ends`, and ends the process with exit code 1. So a hang is caught in seconds and named, and the
cases after it do not run. It never calls `abort()`, which writes a crash report outside a debugger. `--case-times`
prints each case's wall-clock time after it, and the most it held at once of its allocator, `<program>: case <name>
took S s, its peak N bytes`, from which the limits are chosen: each time at least 3 times the longest case under its
run's conditions (plans/003 09).

**The case limit by preset** (AQ220: at 005-06-3d's verification two fuzz-preset cases passed the 60 s that had served
every preset since 003-09-2). A case's limit is a hang guard, so on every preset it is at least twice the slowest case's
time alone on that preset, set per preset in `CMakePresets.json` (`PYCO_SCRIPT_CASE_SECONDS`, compiled into the runner
as `CASE_SECONDS`) from a measurement; a suite's launcher under ctest gets twice the limit and 40 s more, 280 at least,
under the preset's ctest timeout. Under `--case-times` the runner says its slowest case against the limit, and `NEARING
ITS LIMIT` when it is past half, which presets.sh repeats under the suite's line and counts at its end, and verify.sh's
checks line counts: so a half's checks (debug and sanitize) show a case nearing its limit before a stage's presets find
one past the whole limit. A limit is resized on a measurement, never a check made smaller.

| Preset | Limit | The slowest case alone, and when it was measured |
| --- | --- | --- |
| debug | 120 s | api's `a_refusal_anywhere_in_the_checker_ends_clean`, 36.4 s (005-06-3d's checks, 2026-11-15) |
| dev | 60 s | the same, 12.4 s (3d's presets) |
| release | 60 s | the same, 12.1 s (3d's presets) |
| sanitize | 120 s | the same, 42.7 s (3d's checks) |
| debug-switch | 120 s | the same, 36.6 s (3d's presets) |
| fuzz | 300 s | spec's `sources_fuzzed_by_coverage`, 130.8 s on 005-10-1's bytes alone, 128.1 s on 3391357's and 117.0 s on 47967a8's (AQ328, 2026-11-20, `m328/window.log`); it was 62.2 s at 3d |
| coverage | 300 s | fuzz's, the instrumentation alike; its suites run under the coverage entry alone, unmeasured by case |
| gcc | 120 s | debug's; unmeasured, the preset runs where gcc is |

**Each case has an allocation limit,** `--case-bytes=N` bytes held at once of its allocator, `CASE_BYTES`
(`tests/test/test.h`, 3 GiB) unless given, and `--case-bytes=0` is none. An allocation past it is refused, as one the
system refused, and the case fails with `FAIL <case>: past its N bytes (--case-bytes=N), K allocations refused`. So a
runaway ends at its budget, its refusals turned into the library's own, and never takes the machine's memory (AQ101: a
codegen loop put back by a reversion row reached 11 GB of footprint).

**Long-input cases** are marked `growth` in their suite's table (`{"renames_scale_linearly", renames_scale_linearly,
true}`), and `--without-growth` leaves them out, as a reversion table's first pass does (CLAUDE.md, "Test time goes only
where it can tell something"): they are most of a suite's time, and they catch only cost rows. Each times the phase that
holds its cost up `test::grows_linearly`'s ladder: a 512th of its size against a 64th, the 64th against an eighth, then
the eighth against the whole, the two sizes of each pair run three times, interleaved, and each size's least time
compared, the smaller counting as 2 ms at least. Linear work takes about 8 times as long, and a scan per item up to 64
times, so 24 times or more fails at the first size already past it, and a cost put back fails in seconds, not at the
suite's time limit. **The whole run is timed beside the phases** (07-1, on 003-06-2's known gap): `grows_linearly` times
each call of the case's measure as one more phase, "the whole run", on the same ladder, so a cost put back in a phase
the case does not time fails as early, and the phases stay timed alone. The least of three is measurement, not a retry:
a scan is slower in every run, and a run that load slowed decides nothing. On macOS the growth cases ask for the
performance cores (`QOS_CLASS_USER_INTERACTIVE`), since under load the system moves a process between performance and
efficiency cores (003-06-2's false failure: 25.2 times, where 15 is usual on `sanitize`).

**The checker's value builders** (AQ179, AQ181, R37): a compile's memory and time follow the source, never a type's
nesting. A cost that doubles with a level of nesting, or that no size written in the source bounds, is a finding; a
product of two sizes the source writes is not (R37). Every place the checker makes a record's or an array's value
member by member is listed here with how it is bounded, and **a new one names its line here, with the case that holds
it,** in the snapshot that adds it:
- `_zero_value` (constants.cpp), an empty optional's payload or a result's `ok` of zeros: shares, memoised per type
  (`zero_values`); `zero_and_default_values_are_shared` (semantic) holds the model's constants and the tracked peak
  linear in k for `?s_k{}` and `holder{}`.
- `_default_value` of a struct: shares, made once on the struct's row; the same case's `s_k{}` shape, and
  `nested_defaults_are_held_by_their_nodes` (codegen) for the IR and the block.
- `_default_value` of an enum's first case, `_none_value`, `_ok_value`, a case without a payload's value, an `ok` or a
  `some` wrapping, an enum case with a payload `e.c(x)`, `[]T{}`, `checked_*`'s and `?.`'s folds: bounded by their
  source, a few members each, their members shared.
- An array literal's fold: bounded by its source, its elements written, each shared
  (`constants_holding_wide_arrays_are_built_once`).
- A struct literal's fold: a product, n literals of an F-field type cost n·F (F at most 65,535, E9914), what each run
  writes; `literals_and_slices_cost_their_product` (codegen) holds it to the product in the model's members, the IR's
  leaves and the block's bytes.
- A constant array's slice: a product, n slices of an L-element array cost n·L; the same case.
- A field read in a constant expression, a conversion to a distinct record (R22): no value made.

**Randomized cases** (the hash map's and the pool's against their reference models, the byte hash's avalanche, and the
float cases against the test's own big-integer reference) run on fixed seeds plus the run's own: `--seed=N`, or a fresh
one from the clock. A case says its seed when it first takes it, before its first input, as
`<program>: case <name> uses seed N; --seed=N repeats it`, so a crash, an assert or a sanitizer's report leaves it said
(AQ28); a failing case that used the seed is followed by `<program>: case <name> used seed N; --seed=N repeats it`. `--iterations=N` sets how long each runs; the default is
short enough for every preset, and long runs go on `release`:

```sh
build/release/bin/pyco-script-core-tests --iterations=1000000 hash_map_matches_a_model pool_matches_a_model
```

`lexer_survives_random_input` (the syntax suite) is the lexer's fuzz smoke: 3000 random inputs by default, drawn
mostly from the characters the lexer's rules turn on. A long run goes on `release`
(`build/release/bin/pyco-script-syntax-tests --iterations=1000000 lexer_survives_random_input`) after any change to the
lexer. `parser_survives_random_expressions` is the parser's: 3000 definitions of random pieces of the expression grammar
and the statements around it, each of which must end in a tree that keeps its invariants (`syntax::well_formed`) and
dumps. Its long run is the same, after any change to the parser. `parser_survives_mutated_examples` (the spec suite,
plans/003 02 K7) mutates the files of the examples of `docs/language/` as a parser's interesting input is, nearly
valid: a byte flipped to one the grammar turns on, a token deleted or doubled, or the file cut short, 3000 by default,
each held to the same. Its long run goes on `sanitize`, where asserts and the address sanitizer are both on
(`build/sanitize/bin/pyco-script-spec-tests --iterations=500000 parser_survives_mutated_examples`).
`checker_survives_mutated_examples` (the spec suite, plans/003 04 K7) compiles whole examples, one file mutated the
same way, through the resolver and the checker with `main` required, 2000 by default, each ending in a model that
dumps and whose errors are accounted for, as every example's are. One that compiles is carried through the IR
(plans/003 06 R11): built, every function verified, dumped, checked against bytecode's capabilities, and its entry run
by the IR interpreter under a recursion limit of 64 and a budget of 10,000 steps, which must end as the IR says; then
optimized in place, the verifier after each pass, and run again under the same limits, which must end alike after as
many steps and at the same depth, the optimized program using no capability the built one does not (V5, R8). As built
and as optimized, it is generated into bytecode, twice to the same bytes with every fresh byte of the one set unlike the
other's, and once without debug info to the same code, and its entry run by the bytecode evaluator, then by the VM as a
host runs it and moving its stacks at every call, each of which must end as the interpreter's run did (plans/003 07 R11,
09 R8); a limit codegen meets is a diagnostic, and codegen's structural check failing or the verifier rejecting what it
made (plans/003 08) is a failure. Its long run goes on `sanitize` too, after any change to the checker, the resolver,
the IR or codegen (`build/sanitize/bin/pyco-script-spec-tests --iterations=500000 checker_survives_mutated_examples`).
Few of its mutants compile, so `ir_survives_mutated_programs` (the spec suite) takes the examples that run, those with a
value or a trap tag, and respells one to three of main.pyco's literals and operators each as another of its family (an
integer as another, `+` as `%`, `<` as `>=`, `&&` as `||`, `true` as `false`), so most still compile and run some other
way, 2000 by default, each carried through the IR, the passes and bytecode the same way, the count it carried printed.
Its long run goes on `sanitize` after any change to the IR, the interpreter, codegen or the evaluator
(`build/sanitize/bin/pyco-script-spec-tests --iterations=500000 ir_survives_mutated_programs`).
`bytecode_survives_mutated_programs` (the spec suite, plans/003 08 R8, R22, R23) takes the bytecode of every example
that compiles and of four programs of its own, which hold what no example does (a trap a run reaches, two switches in
one function, loads of every width, values rising around a loop through class rows, values past the first 64 registers),
at O0 and optimized, prints a census of what that corpus holds of its mutations' targets and of its debug info's bytes
(entries, name positions and paths, plans/003 09 R15), and mutates a copy of one block, exactly its size on the heap,
one way: a bit, a byte or a word at random, a change found in the unmutated block (an instruction's register, opcode,
target or second word, a record's field, a section's extent, a table's or a debug entry's word, a table directory's
entry moved a little or far past the tables, which table_extent must reject before it reads the table, a jump table
named by a second switch or by none, a switch's index moved past its function's tables, which table_index must reject,
a load's type, a trap's code, or a parameter's mode; the mutations of a table and a trap's code drawn from the blocks
that have one, so each rule is reached by aim rather than by chance, AQ39, the aimed shares in the census), a read
after a call moved into what the call clobbers past its results (DV2's, plans/003 10 R12), or the block itself cut
short or misaligned, each in an allocation of exactly its bytes; or a change that keeps the program valid, a shape
codegen never makes: two independent instructions of one block swapped (at most one able to trap, the pairs turned
away counted), two registers' names exchanged over a whole function, or a call without arguments run twice, the block
grown by its words and its debug entry, drawn from the blocks with such a call (a program of the fuzz's own puts them
in branches and loops); 2000 by default. Each mutant is verified, accepted or rejected and never refused, a mutant that keeps its program valid
accepted and held to what its unmutated block computes (BF3's oracle: given twice the original's step budget, the same
trap or the same results, unless the original ran out of its budget), and its rejections are counted by rule and printed
with each mutation's count as made. An accepted one runs every function in the evaluator's trusting mode, where a broken
assumption is the verifier's gap, and then on the VM in both of its stacks' modes, held to the evaluator's run
(plans/003 09 R8), where a debug build's net asserts what the verifier proved, and every accepted program's names and
modes and each trapping run's position and path are read as the API reads them (plans/003 10 R11), so a verifier
weakened on those rules shows on `sanitize`; either failing fails the case with the seed, the iteration, the example,
the level and the change. Its long run goes on `sanitize` after any change to the verifier, the block's format, the
evaluator or the VM (`build/sanitize/bin/pyco-script-spec-tests --iterations=500000
bytecode_survives_mutated_programs`). The checker's and the IR's fuzzes take 40 generated programs as examples besides
the docs' (plans/003 10 R1), so they mutate shapes the docs never had.

**The generator's fuzz,** `generated_programs_run_alike` (`pyco-script-generator-tests`, plans/003 10 R1-R4, R10), draws
500 programs by default from `tests/generator/`'s generator, each under a swarm mask of its own, and judges each with
the oracle: compiled with `main` required and no diagnostic but E9909 at a pressure function, built and verified, run by
the IR interpreter at O0 and optimized, generated twice to the same bytes, and run by the trusting evaluator and the VM
in both stack modes alike, on a ladder of step budgets and recursion limits around the run's own
(`tests/generator/oracle.cpp`). A program's pressure function keeps 129 to 254 values live 70 times in 100, so its
registers pass r127, where it folds its first values into one, carries one round a loop and converts one for free, each
value hinted to a register a live value holds; 5 times in 100 it keeps more than its frame holds, so E9909 is met in
about 2.5% of programs (AQ25), and over a sample of `PRESSURE_SAMPLE_LEAST` pressure functions or more the case requires
most of them to keep 129 to 254. Each input is 8 bytes of the run's sequence, which `fuzz_one(data, size)` turns into a
program and its verdict, so `--seed=N --input=K` runs input K alone, whatever the count: `--input=K` caps it at K + 1
(AQ53), so the line a failure prints repeats it as printed. A failure prints its seed, its input, its program
and that program reduced (R4); an input slower than `GENERATOR_INPUT_MILLISECONDS` (`tests/generator/cases.h`, 3 times
the slowest input of the long run below, under its own conditions), measured on the case thread's processor time so a
machine that stalls the process fails no input, fails as a hang (held by `pyco-script-generator-hang-is-bounded`); and
over a sample of
`MIX_PROGRAMS_LEAST` programs or more, never one input alone, the case requires most runs to return, the planted traps
the rest. **Its folded twins** (R15) hold what the checker folds to what the runs compute, which no run can tell, since
every run runs the constant the checker folded: a mask with `FEATURE_TWINS` draws 1 to 5 expressions beside the program,
each written twice from the same draws with typed literal leaves, once as drawn and once with each leaf through
`_opaque_T`, which no pass folds through at M3 (and the O0 run computes whatever an inliner later does). Each is its own
side program: `X :: <literal>`, and `main` returning X, the literal again as a local and the opaque copy, which must be
one value, bit for bit with NaN against NaN; or, when the literal copy errs, the same errors at X and at the local, the
first that is not E0309 pairing with the trap the opaque copy alone must run to (E0308 `integer_overflow`, E0304
`conversion_out_of_range`, E0306 `division_by_zero`, E0307 `shift_out_of_range`), and E0309 at the twin's root with an
infinity or NaN. A twin plants one trap at most, 1 guard in 8, never in a ternary's branch or logic's second operand. A
failure is the check `twins`, printed with its side program after a line `# twins: T`, unreduced; over a sample the case
requires twins that fold alike and twins that err and trap. Its census prints what the run reached: programs, bytes,
runs held alike, the slowest input, the most steps, values live and frame, the pressure functions by the values they
keep live, each trap kind reached and planted, each construct, each type's values, the twins by type and by outcome, and
each operation. Its long run goes on `sanitize` after any change to the generator or
to anything a program passes through: 500,000 programs as four processes of
`build/sanitize/bin/pyco-script-generator-tests --iterations=125000 --case-seconds=0 --seed=N
generated_programs_run_alike` at once, each on a fresh seed of its own, about 13 minutes. A failure it finds, once
fixed, is reduced and checked in to `tests/corpus/generator/` as the fuzz printed it, main.pyco's text and then each
module's after a line `# file: <path>`, or a twin's side program after its line `# twins: T`, which replays as its side
pair, with a first line `# broke: <check> at <snapshot>, <seed>/<input>`, and `the_corpus_still_holds` runs every file
of it each time.

**Refusals** (plans/003 10 R7). Every input the generator's fuzz judges, and every mutant the checker's and the IR's
fuzzes compile, is compiled once more through pyco_script.h as a host does (`tests/differential/refusals.cpp`), once to
count its allocations and again with one of them refused, drawn from the input's own bytes in one of the run's parts
(the compile, the context's making, the call): it must end as a refusal ends, no compiler, the compile `refused`, no
context, or the call trapped with `out_of_memory`, nothing leaked, and never otherwise, so a refusal swallowed where it
changed nothing of this input still shows. Each fuzz's census counts the endings. A stage's own refusal case is a sweep
of every allocation in turn, and every sweep is strict: a refusal reached never ends whole, and past the last allocation
the run is whole and the same as the unrefused one, so a refusal taken for an answer (AQ34's, a refused push read as
"holds a call") is found, not only a crash. A refused result read as made, past a stage's guards, is an assert on
`debug` and a silent read on `release`, where asserts are off (AQ32, AQ33), so the long fuzzes on `sanitize` are where
this class shows; their census lines of the refusals are the evidence. Every fallible call of the library, and
pyco_script.h's results that say how a call ended, are `[[nodiscard]]`, so a dropped refusal does not build (`-Werror`):
only diagnostics' `report`, `label`, `note`, `fix` and `edit` may be dropped, since the list remembers `out_of_memory`,
which the compile reads, and the checker's void helpers, whose result is its `refused` flag.

**Coverage** (plans/003 10 R5, Q5). `cmake --preset coverage && cmake --build --preset coverage && ctest --preset
coverage` runs `pyco-script-coverage` (`cmake/pyco_script_coverage.cmake`): every fuzz on its standing seed, as ctest's
standing-seed entries run it (the lexer's and the parser's, the spec suite's mutators, the bytecode fuzz and the
coverage-guided fuzzer's two targets, plain mutators there, the generator's and the API's), the generator's at 5000
programs and the bytecode fuzz at 20000 mutants, 10 times their defaults, at which every verifier rule is broken and, at
003-10-2, every row of the VM's table was dispatched; at 003-10-3-3, 330 of the 331, `convert_checked_float32_to_int8`
never. That row is rare by the generator's draw: about 5 programs in 5000 write a guarded float32-to-int8 conversion,
and whether one runs depends on its program's control flow, so at 10-2 it was 4 programs of the standing seed's 5000,
and AQ52's take-back, which shifts every later draw of a program, left none. The row is held without the fuzz by the VM
suite's `every_row_runs_as_the_evaluator_runs_it`, which runs every value row of the table on each of its types against
the evaluator (36 dispatches of it at 10-3-3); each process under lldb with a profile and a count file of its own; then
the profiles merged by Apple's own `llvm-profdata` and summarized by `llvm-cov`, both found through `xcrun`, so nothing
is installed. It prints a line per module of `pyco-script/src`, its lines and branches covered of its total, and the
library's; the bytecode fuzz's rejections by rule and the verifier's rules no mutant broke, from its census (AQ71); the
VM's rows no run dispatched, and `string_call`'s built-ins no run ran (005-data 10 R5), which
`pyco-script-coverage-codes` (`tests/coverage/`) sums from the count each process's runner wrote at exit to the file
`PYCO_SCRIPT_CODE_COUNTS` names; and the run's time. The figures are printed, never
asserted (R5): a fuzz that fails fails the run, and nothing else does. **The coverage-guided fuzzer** (plans/003 10
R16-R25), our own, `tests/fuzzer/`. On `fuzz` every module of the library is instrumented, the tracking allocator
excepted (its table is keyed by addresses, which the load address moves, and it is the harnesses' bookkeeping, not a
target's behavior: AQ50): each edge's 8-bit counter, bucketed (1, 2, 3, 4-7, 8-15, 16-31, 32-127, 128+), is the feedback
that keeps an input, and each compare against a constant made while the target runs puts its constant in a ring the
mutations write from. A run is a function of `--seed` and the binary alone (R17): nothing it decides reads a clock, no
compare of two values, against 0 or outside the target is kept, since those can hold addresses, and no counter is in
code that branches on an address (AQ50); `pyco-script-fuzzer-runs-are-the-seeds` holds it for the planted targets and
the real ones. The real targets are cases of the spec suite, `sources_fuzzed_by_coverage` and
`blocks_fuzzed_by_coverage`: `--seed=N` and `--iterations=N` give a run's seed and inputs, and each prints its end line
(inputs, corpus, the corpus's digest, counters reached of the total, the slowest input's wall and processor time). Each
input is written to a mapped file before it runs, so however the process ends the file holds it, and past the target's
hang bound (`SOURCE_INPUT_MILLISECONDS`, `BLOCK_INPUT_MILLISECONDS` in `tests/spec/cases.h`: three times the slowest
input of a calibration under the long run's conditions, at least twice the worst cost shape's whole time alone, and at
least 1 s, the case's comment giving the calibrations and their figures) a watchdog ends the process with 1, naming the
input's number. The bound is the input thread's processor
time (`test::thread_nanoseconds`), so an input that spins is ended and one the machine stalls is not
(`a_sleeping_input_is_not_ended`). `pyco-script-vm-tests --step-costs` (each engine's worst whole run of a row, setup
included, and the control rows' loops and widest windows), `blocks_fuzzed_by_coverage --fuzz-verify-cost` and
`sources_fuzzed_by_coverage --fuzz-source-cost` print what parts of an input cost, run alone on `fuzz`: informative
figures, never asserted, and not the bounds' source. The self-tests' inputs are calibrated by `pyco-script-fuzzer-tests
--calibrate-planted=32` and `--calibrate-keyword=32` (five times the most of 32 seeds); a calibration under lldb and
outside it prints alike. Off `fuzz` the engine runs as a plain mutator, and the cases that need the instrumentation say
so. The corpus it grows is not kept (R20): a finding, reduced, goes into `tests/corpus/`.

Every run a fuzz makes under a budget is bounded by what its input makes (AQ200): each side of the input's comparison,
the evaluator's runs, the VM's and the IR interpreter's, counts the bytes its runs allocate over the whole input
(`differential::input_work_t`, a `work_allocator_t` over each run tracker's parent), and past its limit,
`differential::WORK_BYTES_MOST` (the interpreter's 9 times it), refuses the allocation. A run so refused is passed over
and tallied apart from the live cap's, in each target's end line; the VM cut while the evaluator's side made under a
quarter of the VM side's limit is a difference. The block, bytecode and source targets, the generator's oracle and the
API fuzz each hold it; the spec's examples and the suites' own cases do not. Its size is the calibration's
(`--fuzz-block-cost` and `--fuzz-source-cost` with AQ200's shapes; `--fuzz-work-bytes=<n>` measures under another).

The work a row does that no step and no counted allocation pays for is bounded too (AQ201): each oracle, the evaluator
and the IR interpreter, counts it by a closed table (`evaluator::unpaid_of`, by row, array method and built-in;
`interpreter::unpaid_of`, by form), each entry's formula added before the row's work at its upper bound, times its
class's weight (bytes moved or compared by libc 1; leaves walked through `core::evaluate` 16 in the evaluator, 64 in
the interpreter; bytes searched by `core::find_bytes` 4 and 64; a record's counted leaves retained or released 4; a
map's key bytes hashed 1 and 8, its keys probed 4 and 1, its entries moved or its index rebuilt 1 and 8, R13's), over
the whole input, against
`differential::UNPAID_BYTES_MOST` (the interpreter's 9 times it). A run past it ends `unpaid`, passed over and tallied
apart; the VM, uncounted, runs only after its evaluator run ended within it. The API fuzz's VM calls have no oracle run
before them, so this bound does not reach them (AQ202, open, stage 11); its programs are `_KNOWN`'s four scalar
functions and their text's mutants. `--fuzz-unpaid-bytes=<n>` measures under another bound, and at 0 a shape's
floor; `--fuzz-cost-shape=<text>` runs the cost shapes whose name holds the text, alone. A weight is the least power of
two at which every shape's unpaid part, its time alone less its floor, at every size, is at most a fixed quarter of
its target's bound (`evaluator::UNPAID_PART_MOST_*_MILLISECONDS`).

A long run (R21) is the targets' cases with options the spec suite's main takes before the framework
(`tests/spec/cases.h`): `--fuzz-mapped=<file>` for the mapped file, `--fuzz-progress=<n>` for a progress line every n
inputs, and `--fuzz-corpus=<file>` for the corpus at the end. `--fuzz-merge=<file>,...` merges several processes'
corpora through the target, printing the entries kept and the counters they reach, and `--fuzz-replay=<file>` runs each
entry of a corpus once under the hang bound. A finding is replayed alone and reduced by `--fuzz-reduce=<mapped file>
--debugger=<lldb>`, each candidate replayed in a process of its own under lldb and kept only while it fails as the input
did (a trap's stop reason and first frame in the library, the target's `fuzz failure:` line, or the watchdog's), the
two signatures printed; the reduced input goes into `tests/corpus/block/` or `tests/corpus/source/` with R4's first
line, after the file as kept is shown to fail so on the code before the fix; a block also gets its verdict line
(`# verdict: ...`, the verifier's verdict on it after the fix), which `the_block_corpus_still_holds` holds it to, and
`a_block_that_lost_its_verdict_fails` holds the replay to refusing a block whose verdict changed (AQ73).

The library writes no file: `vm::code_counts()` keeps the counts, bumped relaxed (`core/atomic.h`), and the test runner
writes them. All of it is under `PYCO_SCRIPT_COVERAGE`, which every other preset builds as 0, compiling nothing in: a
swap, each preset's objects built with the switch's lines and blanked lines of the same count, compares every object of
`libpyco_script.a` and the runner's, section by section.

**The specification's own suite**, `pyco-script-spec-tests` (plans/003 03, V16), is how every example of
`docs/language/` is run, and the only suite that reads `docs/language/` (R6). It reads the files when it runs, so a docs
edit needs no rebuild:

```sh
build/debug/bin/pyco-script-spec-tests                                     # every example, the manifest, and the rest
build/debug/bin/pyco-script-spec-tests every_example_agrees_with_its_tags  # the examples alone
```

- **Every example is compiled as far as the compiler goes:** its program is what the standard resolver finds from
  main.pyco over the example's files, checked with `main` the required entry point (plans/003 04 K5). Its tags are
  compared with what it reports, exactly within the reach: the codes the built phases' tables hold, today the lexer's,
  the parser's and the checker's (04 K1). At 05's end (05 R7), the checker's is every code of chapters 02-05 and 17
  that M3 reports, the warnings and E0501 among them, 20's E2006 and E2007, and E9902: 77 codes. A tag matches one
  diagnostic of its code and severity whose range is the whole range the tag names.
- **Beyond the reach,** a diagnostic must still match a tag exactly, so nothing the compiler says is false, and every
  tag is pending, met or not, as are the emitted and log tags, the runner's test host's, M5's (03 R3, amended on
  003-04-2's Q1). In a compilation that ended `unsupported`, a tag of the checker's table may go unmet, since it may
  stand in what was not checked; the syntax phases always finish, so their tags stay exact (04 R5).
- **A run's tags are judged by the VM** (plans/003 09, V16 as amended): an example whose compilation ends `compiled`
  with no error is built into the IR, every function verified, and `main` run by `tests/interpreter/` at O0 under the
  runner's limits, `RUNNER_RECURSION_LIMIT` (1,000 levels) and `RUNNER_STEP_BUDGET` (1,000,000 steps) in
  `tests/spec/spec.h`, the one definition the VM runs under too. Its bytecode at O0 is run on the VM as a host runs it,
  and that run is the one judged, the interpreter's and the evaluator's held to it (below): a value tag is met by
  `main`'s results in 03's text form, joined by `, `; a trap tag by the trap of its name at an operation on the tag's
  line of the tag's file. A verifier's violation fails the example with the violation's text, and so does IR the
  interpreter can't run.
- **And again optimized** (V5, as R10 amends V16): the IR is checked against bytecode's capabilities (R8), optimized in
  place by R7's passes with the verifier after each, and `main` run again under the same limits. The two runs must end
  alike, the same results or the same trap at the same range, after as many steps and at the same depth, and the
  optimized program may use no capability the built one does not. Anything else fails the example, saying what.
- **And on bytecode, at both levels** (plans/003 07 R7, R8, R10): after each run the IR is generated into bytecode
  twice, the two blocks the same bytes though every byte either allocator gave was set unlike the other's, and once
  without debug info, every function the same code; `main` is run by `tests/evaluator/` under the same limits, trusting
  the verified program, and must end as the IR interpreter's run did, after as many steps and at the same depth
  (`tests/differential/`). Then it is run on the VM (plans/003 09 R8), as a host runs it and again with both its stacks
  moved to new blocks at every call (R2's test mode, so a pointer kept past a call is a use after free on `sanitize`),
  and each run must end as the evaluator's did: the same results, or the same trap in the same function at the same
  offset and range, after as many steps and at the same depth. A difference, a limit codegen meets (no example meets
  one), codegen's structural check failing, the verifier rejecting the program (plans/003 08) or the evaluator finding
  a gap of the verifier's fails the example, saying what. The codegen suite's programs are held the same way.
- **What a model holds in error is accounted for:** an example whose compilation ends `compiled` with no error
  reported, and whose model holds the error type or an erroneous symbol anywhere, fails, since an error went unreported
  (V3; plans/003 05, on 003-05-1's AK2).
- **The count line** says where the examples stand. At 003-07-1 it is
  `464 examples: 196 passed, 0 pending (0 for the checker, 0 for a run), 0 failed, 268 listed`: nothing waits, and
  every example that compiles is run at both levels, from 003-07-2 on bytecode as well (at 003-05-2, 129 passed and 66
  waited for a run; 003-06-2 added
  03's discarded `_ = 7 / zero`, and 003-07-1 the 17 of 07's `is` and 08's results, guards, `must` and `try`, which
  M4 checks and runs).
- **A failure names its Markdown line,** in the place the runner prints a check's file and line, so an editor opens it:
  `FAIL every_example_agrees_with_its_tags docs/language/04-statements.md:212: main.pyco 3:5-3:9: tagged error E0411,
  which is not reported`.
- **`tests/spec/unsupported.txt` is the manifest** of the examples the compiler does not support yet (V16), and its
  header defines its lines. A failure about it prints the line to add, remove or correct; the runner keeps it exact.
- **The structural checks** (`the_specification_is_well_formed`, R5) hold the docs to the rules the examples and the
  catalogue rest on:
  - fences have known info strings;
  - tags stand where the README says, each example has one outcome and one emitted tag at most, and an example with
    an error tags no warning;
  - the catalogue's codes and traps are each tagged, as the README says;
  - grammar.md agrees with every chapter's `grammar` blocks;
  - links and anchors resolve, and no file repeats an anchor;
  - prose stays within 120 columns;
  - files end their lines with a line feed alone.

  That every example has `main` is the compiler's own E2006 since 003-04-2, so the check of it retired (03 R5, 04 K5).
  The case prints the counts check_spec.py printed before the checks replaced it: at 003-03-2, 431 `pyco`, 6
  `pyco-bytes`, 55 `grammar` and 2 other blocks; 118 productions in grammar.md and 92 in the other files; 227 codes and
  17 traps, all tagged but the 3 no example can show.

`parser_stack_at_the_nesting_limit` parses the deepest inputs at the nesting limit, statements among them, each on a
thread of its own whose stack is painted first, and prints the most stack any of them used. **A parse needs at most
512 KiB of stack**, a secondary thread's default on macOS: the case fails above it, in every build, so a parser that
recurses more per level shows, and that bound is the stack a host gives a compilation's parse (M5's embedding
documentation states it). The measured figure is information, the number plans/003 02 R4 records: at 003-02-2b,
301,952 bytes on `debug`, 137,344 on `dev`, 145,536 on `release` and 264,384 on `sanitize`.

`checker_stack_at_the_nesting_limit` (the semantic suite, plans/003 04 K3) does the same for a whole compilation, its
parse included: the deepest constants and bodies at the nesting limit and past it, every form whose checking recurses,
under the same 512 KiB. Each frame the checker keeps live across a recursion holds little, and what follows the
recursion is a function of its own, so at every optimization level the checker needs about what the parser does.
Bodies' statements nest within the same limit (plans/003 05 R10), each a little cheaper than an expression's level. At
003-05-2b, 304,272 bytes on `debug`, 138,992 on `dev`, 147,184 on `release` and 267,808 on `sanitize`.

`builder_stack_at_the_nesting_limit` (the IR suite, plans/003 06 R11) does the same for the IR builder alone, the
checking done first on the caller's stack: each statement that holds a block nested to the limit, and each expression
form the builder builds recursively, on values no constant folds away, under the same 512 KiB, every function verified.
At 003-06-1, 213,952 bytes on `debug`, 91,184 on `dev`, 95,248 on `release` and 248,208 on `sanitize`, the deepest a
`for` nesting or an `if`'s; the checker's at the same snapshot is 304,320, 138,880, 147,216 and 268,080.

`the_cpp_stack_is_constant_in_the_depth` (the VM suite, plans/003 09, K3) runs `down(10)` and `down(1000)`, a
recursion of one call a level, each on a thread whose stack is painted first, and prints what each took. A script call
is a frame record on the context's own array, never a C++ frame, so with stacks the limit's size, which never grow,
the two take the same bytes, and the case fails otherwise; from one register, where the run grows its stacks at each
doubling, within 1 KiB, the allocator's own frames being the same at any depth. `fib_30_is_timed` prints fib(30)'s
processor time on the VM at O0 and optimized, and the nanoseconds a step, never asserted (D3, plans/003 09 R10), with
fib(20) held to the evaluator, so the code timed is the code that runs alike; stage 11 measures from it. At 003-09-1,
with stacks the limit's size, a run took 1,496 bytes at either depth on `debug`, 1,056 on `dev`, 848 on `release`, 2,544
on `sanitize` and 1,512 on `debug-switch`; from one register, 2,320 and 2,420, 1,776 and 1,728, 1,520 and 1,520, 4,928
and 5,232, and 2,336 and 2,436. fib(30), 2,692,537 steps at O0 and optimized alike, took 0.496 s on `debug` (184 ns a
step), 0.063 s on `dev` (23), 0.020 s at O0 and 0.019 s optimized on `release` (7.4 and 7.0), 0.186 s on `sanitize` (69)
and 0.519 s on `debug-switch` (193).

`float32_round_trips` takes `--iterations=` as the number of patterns it strides through, 2^18 by default; at
`--iterations=4294967295` it reads back every one of the 2^32 float32 bit patterns, a run of minutes on `release`
([by hand](#by-hand)).

## Generated files

`pyco-script/src/core/float_tables.inc` is printed by `tools/float_tables.cpp`, which every preset builds as
`pyco-script-float-tables`. To change the tables, change the generator, then run it and review the difference:

```sh
build/debug/bin/pyco-script-float-tables > pyco-script/src/core/float_tables.inc
```

The ctest entry `pyco-script-float-tables-match` fails while the file is not what the generator prints, and the core
case `float_tables_are_what_they_say` recomputes every entry from its stated definition with the test's own big
integers.

## Memory in the suites

Every case runs under a fresh tracking allocator, `context->allocator`, and allocates through it. When the case ends,
the runner checks it, and each finding is a failure of the case:

```
FAIL <case> memory: free of a pointer that is not allocated here (freed twice, or never allocated)
FAIL <case> memory: allocation #3 (16 bytes) freed or reallocated with size 24
FAIL <case> memory: allocation #3 (16 bytes, alignment 16) freed or reallocated with alignment 32
FAIL <case> memory: allocation #3 (16 bytes) written past its end
FAIL <case> leak: allocation #3, 16 bytes
```

A free of a pointer the tracker does not hold, or with the wrong size or alignment, is recorded and refused, never
passed on to the heap, so the case goes on. A block written past its end is recorded and still freed. Up to 8 leaks are
listed, oldest first. Allocations are numbered from 1 in each case, so `--break-at=N` with that one case selected
traps at the allocation a line names, and the debugger shows what made it:

```sh
perl -e 'alarm 60; exec @ARGV' lldb --batch -o run -k "bt 8" -k quit -- build/debug/bin/pyco-script-core-tests some_case --break-at=3 < /dev/null
```

## What ctest runs

**Every entry runs its program under lldb** where macOS has it (AQ118), so a trap or a crash stops in the debugger and
writes no crash report. An entry that runs a target of ours, a suite or a benchmark, runs it through the launcher
(`cmake/pyco_script_test_launcher.cmake`, CMake's `TEST_LAUNCHER`), which ends as the program ended: its exit status,
134 for a stop, 124 past its 280 s, under the presets' 300. An entry run by a script passes lldb to the script, which
runs each program through `cmake/pyco_script_lldb.cmake`. Both run a copy of the binary beside it, killed by that path
afterwards, since lldb's debugserver starts the program in a process group of its own; a run whose output is compared
byte for byte sends the program's stdout alone to a file (`process launch -o`).

| Entry | What it checks | Presets |
|---|---|---|
| `pyco-script-runner-tests` | The test runner: reports (the summary, then the run's peak memory on a line of its own, `<suite>: peak memory <n> MB`, which run_suite.sh, presets.sh, fuzz_run.py and long_fuzzes.py log, AQ91), a failure at the place and with the text a case gives (`test::fail_at`), filters, exit codes, bad tables, memory and leak reports, `--break-at=`, `--seed=`, `--iterations=` and `--input=`, a fuzz's failure past its default count repeated from its printed line alone (AQ53), `--case-seconds=` and `--case-times`, `--without-growth` leaving out the long-input cases, and `test::grows_linearly`'s ladder on fake measures (the interleaved order, a linear phase passing with its ratio, one run slowed fifty times changing nothing, a quadratic one failing at the eighth with the whole never measured, and linear phases in a whole run of quadratic processor time failing at the eighth on the whole run's line) | all |
| `pyco-script-core-tests` | `PYCO_SCRIPT_COUNT_OF`, `PYCO_SCRIPT_UNUSED`, the assert setting against the build type, a disabled assert never evaluating its condition, float arithmetic not fused; allocation: the wrappers, the heap at every alignment, the heap's direct path (`HEAP_MALLOC_ALIGNMENT`), arenas (alignment, growth that never moves a block, rewind, in-place reallocation and where it stops, a parent's failure) and the tracking allocator (leaks, misuse, guards, `fail_at`, churn); the containers: arrays and views, the hash map and the pool against reference models, which hash map changes count as moving entries, the hash map's sizing edges and its growth at the load limit, `reset` at the cost of what a map held, every refusal under a `fail_at` sweep, and allocator views; text: string views, every UTF-8 sequence of up to three bytes against a reference decoder and every scalar value encoded, the builder and the interner (dense names, refusals that change nothing), the byte hash's avalanche and collisions; numbers: float parsing (hard cases with their expected bits, long digit strings, random decimals) and shortest digits (random bits) checked exactly against the test's big integers with `strtod` and `strtof` as a second opinion, round trips, 03's text forms and 10's specifiers, fixed precision against the exact expansion, precisions of any size in both forms, integer parsing at every width's limits, the literal scanners' errors, integer formatting, the float tables recomputed, and the 128-bit product and the two zero counts native against portable (AQ316, AQ319); 03's scalar operations (`core/scalars.h`): every pair of 8-bit operands through each operator, wrapping, saturating, shift and rotation against wide arithmetic, random 16- to 64-bit operands against exact integers, division's edges, the float remainder against libm's `fmod` bit for bit, IEEE 754-2019 `minimum` and `maximum`, float to integer exactly at the range's edges against `trunc`, and 03's conversions and deliberate conversions; core's one evaluator of those operations on bits (`core/evaluate.h`): a table of every operation and kind written by hand, with sign-extended results and traps that leave the result alone, and random values of every kind against the templates on its C type; the exact integers: the 2^128 bound, fitting a type, rounding to both float types, decimals truncated, and random values against the compiler's 128-bit type; 21's matrices' and quaternions' functions (09-4): 21's examples to the bit, integer matrices of determinant 1 or -1 inverted exactly (the inverse times the matrix the identity) and their determinants held to Leibniz's in exact integers, a singular matrix's inverse infinite or NaN, slerp's three branches at 0.9995's float32 and one past it, a NaN d and opposite ends, and the rotations against 15's `q * v`; 22's `strings` functions' routines (10-1): each one's results by 22's table, the case change over every byte, a fill that is no scalar value refused whether or not padding is needed, a negative count refused before its size, and each size at its bound and one past it, a product that would wrap among them | all |
| `pyco-script-source-tests` | The source registry: the zero value, line tables over every line ending, `line_of` at every offset, columns through the column marks at every offset of long lines, the empty file, columns in code points (a tab and each invalid byte one), one location space across files, a file's module given and changed, refusals under a `fail_at` sweep, and E9904's limit at exactly 2^31 - 1 and 2^31 bytes, with real bytes (one MiB registered again and again) | all |
| `pyco-script-diagnostics-tests` | Codes' text, severity and patterns; messages from patterns; labels, notes, fixes and edits; the final order (path, start, emission); warnings dropped beside an error, and kept as errors when asked; E9905 at the 10,001st report, a warning past the limit dropped with no report, and the error after 10,000 warnings E9905; one fix's edits checked against each other at `finish`; refusals, and an error refused at its message or its entry still counted by `has_errors`, a warning refused not (AQ31); the JSON's escapes and empty arrays; the text layout, with a long line's excerpt a window of it and an edit's long text cut | all |
| `pyco-script-syntax-tests` | The lexer: kinds, text and line breaks; the longest match; keywords and reserved words; integer and float literals and every error of theirs, with their fixes; strings, escapes and interpolations as head, middle and tail tokens, nesting to 16 and E9906; character literals; documentation runs; `//` and `/*`; the source-text errors, each once; E9905 from a generated source; refusals under a strict sweep; and random input. The parser: each construct's tree as its golden dump, result types where a type goes and where one sits inside an expression among them, and the invariants a tree keeps; each of its diagnostics at its place with its fix applied; each idiom read as what it meant; recovery, one error per statement; the nesting bound and flat code of any length; the stack at the limit; refusals under a strict sweep, E0311's and E0411's walks for a call and a write among them, a refusal there never taken for one (AQ34), and a `-1` pattern after 0 to 7 definitions and arms, no node made from a refused child (AQ36); each operator node's operators read as the parser recorded them, after E0414's `--x` too, in the dump and E0312's place, and well_formed refusing one out of its place, of another kind, or a comparison of three (AQ27); and random expressions | all |
| `pyco-script-semantic-tests` | The checker (plans/003 04 and 05): the type table's fixed handles and interning, the feature list against the roadmap's milestones; constants folded to 03's values, and an operator after E0414's dropped prefix read as written, E0414 alone, no assert, and the operator's own value (AQ27); each module-level error at its place, one mistake once, and each fix applied, their warnings left to the next two files, since nothing registers or exports these fragments' definitions; E0210 one report per strongly connected component, labelled in source order; untyped floats in each type a use gives them (04 C4); `unsupported` naming the earliest construct in program order, with what it still checks; one module scope over several files; signatures with their modes; the dump as golden text; chains of 10,000 constants and a cycle through them on the resolution's own stack; determinism; and refusals under a strict `fail_at` sweep, of a program with a required entry whose `main` comes first and takes a parameter, so a signature refused comes before the entry's check (AQ32), and of constants read before they are declared. The forms of 07-1's syntax work (the `else` guard and `if :=` with a name for each value, `try`, `fail`, `must`, result types `T or E` wherever a type goes, an alias's among them, and `is`) end `unsupported`, their parts checked and their names quiet, and a `return` in a function whose result is in error is held to its values' own errors, since a result's success may be several. Programs of several modules (`module_tests.cpp`), from the standard resolver over a source in memory: 17's rules for paths (E1702-E1704, E1712, a host's `math` or `strings` included), each file's module in the registry the program's, in either read order, import cycles one report per component (E1711), file scopes under the shadowing ban, selective and qualified names (E1705, E1713, E1715), a repeated import (E1706) binding its names once and each of its three fixes, host modules and `strings`' parsers (10-2's) ending `unsupported`, the required entry point (E2006, E2007), the dump, a name bound once, W1701 and W1702 with their fixes, E0202's note for a directory's other files, which are read only for it and once, renames across modules, a chain of 3,000 modules, refusals under a strict sweep, E0202's note reading a sibling file that holds a syntax error among them, a refusal in its discarded list ending the check refused (AQ37), and a compilation's stack at the nesting limit, constants' and bodies' shapes alike. 22's `strings` (10-1): its imports and 17's rules on them, each function checked as the script function of its signature (E0505, E0506), a type argument's forms (E1401, E1405, E1403, an alias its type, a distinct type refused), and a function as a value, a constant expression's call and a parser ending `unsupported`. Function bodies (`body_tests.cpp`): each statement's mistakes at their places (02, 04 and 05), scopes under the shadowing ban with E0203 and E0202 once per name of a body, calls against their signatures (D15's counts, types and modes), each fix applied, the constructs beyond the subset in bodies with what checking still finds past them, local constants and C4's end pass, a body's dump, a body of 10,000 statements, flow (E0501 and W0401), every warning a body or a module's definitions can have, E0206's and E0207's renames, a scalar's default value `T{}`, the model's entry, and every value the IR builder reads (a chain's folded untyped prefix, an untyped shift count's `int`). Long inputs (`scale_tests.cpp`): each cost the checker, the resolver, the parser or the diagnostics pay once per item of a program, held to growing linearly: each program is compiled up the ladder, a 512th of its size, a 64th, an eighth and the whole, and 24 times the processor time of the size an eighth as large or more fails, where linear work takes about 8 and a scan per item up to 64, in any build, at the first size already past it; each well under a second on `release`, and each prints its ratio (003-05-2's AL1, AL2 and their sweep) | all |
| `pyco-script-spec-tests` | The specification's own suite, and the one reader of `docs/language/`: every example resolved from its main.pyco and checked with `main` required, its tags compared exactly within the reach (code, severity and whole range, no diagnostic untagged), what lies beyond pending with every diagnostic still matching a tag, each model's errors accounted for, and the manifest `tests/spec/unsupported.txt` kept exact; the README's chapter table against the directory; the structural checks (fences, tags and outcomes, the catalogue's codes and traps, the grammar's agreement, links, anchors, prose width and line feeds); the reader, the comparison, V16's verdicts and the manifest's lines and hash on fixtures; the code table against the catalogue in both directions; the JSON against the README's example byte for byte; each example that compiles built into the IR, verified, and its `main` run by the IR interpreter under the runner's limits and its own cap (AQ198: `interpreter::RUN_BYTES_MOST`, 9 × 64 MiB, its whole machine; an example whose run passes it fails, `an_example_past_the_interpreters_cap_fails`), then optimized and run again, the two runs alike, each run again on bytecode by the evaluator and the VM, alike, its value and trap tags judged by the VM's run at O0, the generation deterministic and its code the same without debug info, the optimized bytecode naming its functions as O0's does (AQ10), and the judgement on fixtures, refused at each allocation in turn a refusal and never a mismatch; and the parser, the checker and the IR with its passes and bytecode over mutated examples, the last two's bytecode at both levels naming its functions alike, the last two's mutants each compiled once more with one allocation refused and ending refused (plans/003 10 R7); every example, and a program of five modules each with an error, compiled under two map seeds on two allocators filling what they give unlike, to the same bytes, diagnostics text and JSON (V13, R8); and the examples' bytecode at both levels mutated one way at a time (a string's or an array's slot's `address_of` made a program constant's cell among them, 06 R41), verified, its rejections counted by rule, and each accepted mutant run in the evaluator's trusting mode with no assumption broken and on the VM alike; and the coverage-guided fuzzer's two targets (plans/003 10 R20), each run by the engine for its inputs on the case's seed with its hang bound, no input failing: the source target, main.pyco alone through the checker fuzz's step and then compiled through pyco_script.h at O0 and optimized, neither refused nor faulted and the two alike, a run past the interpreter's cap passed over and counted (AQ198), from the examples of one file, 500 generated programs and the generator's corpus, 8,000 inputs on `fuzz`; and the block target, a block verified and, accepted, run as the bytecode fuzz runs an accepted mutant, from the fuzz's corpus, 20,000 inputs on `fuzz`; each 2,000 as a plain mutator elsewhere; and their corpora of past findings, every file of `tests/corpus/block/` and `tests/corpus/source/` opening with `# broke: `, read whole (a block's hex two digits a byte), and passing its target | all |
| `pyco-script-ir-tests` | The IR (plans/003 06): the builder's goldens for each construct of M3 (operations at their tokens, calls with `&mutable` copied in and out, branches and loops whose joins take a parameter only where their edges disagree, a defer chain with its dispatch and the exits it records, `assert` and the three endless loops); the interpreter on the builder's IR (what each construct computes, each trap at its position, `&mutable` write-backs after the defers and around a loop, parallel edge moves) and the host's limits as V14 counts them (the entry's step and level, depth before step), every program run at O0 and again optimized, the two runs alike after as many steps and at the same depth, and each difference of two runs alone making them unlike; each of the verifier's rules broken alone and named; its dominance on random graphs against a search; each pass's goldens, for what it does and what it must not do (SCCP folding through the evaluator and leaving a trapping operation that would trap, reading a shift's count as its own type, wider or narrower, CFG simplification dissolving folded selections and loops whose bodies went, folding a defer chain's dispatch, never merging a body's entry, keeping a cleanup apart from the block in another region that alone enters it, and taking each operand at the end of its chain of replacements, copy propagation of parameters that pass each other one value and through a `continue`, and meeting again what a parameter gave before it stood for itself, DCE keeping every operation that may trap, every call and every step), runs that must end alike at both levels (a discarded trap, a removed body's step, discarded calls' steps), the optimized goldens of two of the builder's, `optimize` stopped by the verifier after the first pass and naming it, and each pass under a refusal sweep, refused with its function as it was or whole; the table's trap kinds against core's evaluator over sampled operands, each kind reached and none outside its row (G3); capabilities read from the IR against bytecode and a test-only target lacking each, each operation of the table using what its row's trap kinds need, told the first use and where (a 64-bit value only passed between blocks and a call cycle of three among them), or none, and the check under a refusal sweep; the verifier's time and each pass's alone on an `else if` chain, a loop of many `break`s and a chain of deciding `if`s, up the ladder, as the semantic suite's long inputs are (003-06-1's AM1, R7); E9908 at a function's name with the rest built; the builder's stack at the nesting limit; a function built alone (V15); the verifier and `optimize` telling an allocator's refusal from a violation under refusal sweeps; and the IR built, verified, run, optimized and run again on a program reaching every allocating path of the builder, a function of sixteen parameters of four types and one result declared first so the signatures' types grow at a parameter, and 18 programs with a `for` loop after 0 to 5 two-armed `if`s and 0 to 2 one-armed, so one's header is the block whose push grows the blocks (AQ32's class), refused at each allocation in turn, a refusal that happened ending refused with nothing leaked and never absorbed (07-1's early defects); and enums with payloads by the interpreter (005/03 R3, R5, R7, R9): their values, a case's payload unpacked into its bindings in a match's arms, `is` binding in an `if`'s and a `while`'s block, a payload-less case tested first, an enum within a payload, `==`, `T{}`, R3's constants and a match and `is` on one, each run optimized alike; and plans/005-data 06-3's element pin (R4, R43): programs with reference loops and element arguments verifying as built, and each changed in one access or one binding verifying or failing by the rule it names, a write, a move, a writable binding or a `&mutable` pass under either pin, a copy or a `&` pass under a writable one, in a block the element is live through and after its last access, through a nested element's chain, one slot bound to two places or both ways, a write through a read binding, and an element slot written whole with no binding (`the_verifier_holds_an_elements_pin`); and 22's `strings_call` (005-data 10 R5): as built it verifies, and its rule refuses a code past the table's, a destination of another function's type, and another count of places or operands (`the_verifier_holds_a_strings_function_to_its_places`) | all |
| `pyco-script-bytecode-tests` | The bytecode (plans/003 07, 08): each row's trap kinds against core's evaluator over sampled operands (G3's rule); the table against the IR's, every operation at every type it takes computed by exactly one row, bit for bit and trap for trap, or a conversion free on canonical bits, so the free set is derived, no row orphaned and each IR row's trap kinds its rows', and those of a step, a call and `trap`, which no evaluator computes, the same in both tables; the two pages' codes and counts; each class row's results closed on its operands' canonical sets (plans/003 08 R25), its result set from theirs holding every result it computes; every opcode's encoding round trip and layout, the words decoding refuses, and the registers each format reads and writes; a program read back as built, each parameter's mode and, with debug info, each entry's and name's position and the files' paths among it (plans/003 09 R14, R15), the callable functions found by binary search of their names and a function no host can call never found, the same input giving the same bytes over allocators that fill what they give with different bytes, debug info changing no code word, the encoding's limits at their numbers, the builder's maxima only lowering the encoding's (R14), and the builder under a refusal sweep; the disassembler's golden of every format and of the parameters' modes; and the evaluator on hand-built programs: each family, the extended page, NaN's `unless`, a jump table, calls through windows with several results and write-backs, recursion, the host's limits counted as the IR interpreter counts them, each of the twelve assumptions of plans/003 08 R1 broken and named as `malformed` in the checking mode, a broken one a `gap` in the trusting mode (R21), a callee's code past the block refused at the call and function 1's code before function 0's run, each on a copy of exactly the block's size, a trap's range backwards and a name range backwards at a trap at the entry, and a refusal sweep; and the verifier (plans/003 08): a base program of nine functions, each frame exact, accepted with debug info and without, each of rules.inc's rules broken alone by a patch of it and rejected with that rule at its function and offset, a cycle without a step reported on the cycle when its way out comes before it (AQ13), every place a rule is checked with its case, registers past the first 64 rising around a loop and a register a call clobbers (R19), the type rules over R25's canonical sets, a jump table named twice or by none (R24), a mode that is no mode, modes past their section and write-backs unlike the `&mutable` modes, a file index past the paths, a position from 0, ending before it starts or at column 0, the paths' extent and lengths, and a paths section shorter than its first place on a heap block of exactly its size, each rejected by its rule (plans/003 09 R14, R15), a refusal sweep, its scratch's peak within `verify_scratch_bound` with a block at every call and near it with a block at every word (R19), and verifying's time as the frame grows, up the ladder (R20); the enum base (programs.cpp, 005/03 C6) accepted, and each of its fourteen cases rejected by its rule alone: a record of no kind, an enum's case a scalar, an enum of no case, a payload an enum's, one an enum lists twice or two enums list, a case row of a record no enum lists or made into its payload, a tag stored, a load inside a union, a field addressed within an enum, a constant's tag of no case, its union past its case's payload or its byte between its tag and its union not zero; its disassembly; the matrix program (programs.cpp, 005/09-4, AQ325) accepted, and each of its six cases rejected by its rule alone (a determinant's code in `matrix_math`, the destination a constant's, a source a float, the scalar a reference, an unused `c`, an unused `d`), with the vector base's four matrix-row cases; the strings program's (005-data 10 R5), each rejection of 22's built-ins (a code past the table's, a stray bit past each built-in's bytes, each reference of another record than its function's, a count or a fill of another type or kind, a destination a constant's); and every hand-built program verified as it is built, but those malformed on purpose for the evaluator (AQ11); and plans/005-data 06 R41: the slots of a function's counted run written at its entry (`counted_slots_are_written_at_the_entry`), and a program constant's cell (`constant_address`) put for every `address_of` of a string's or an array's slot in the hand programs, and then for each operand a row writes through or moves from by the opcode table's `writes` and for a call's argument of either mode, refused there as the table says and accepted where it is only read (`no_writer_takes_a_constants_cell`), its rule cases (`constant_cell`, an index past the constants) and its disassembly | all |
| `pyco-script-codegen-tests` | Codegen (plans/003 07): goldens at O0 and optimized of each family of operations, every terminator, immediates and pool constants, fused branches in both senses, the defer chain's table, conversions free and not, calls' windows above only what lives across them, several results and write-backs, and parallel moves through the temporary; a program of three modules each with a private `helper`, of which a host finds the root's alone, every other function under its module's path, at O0 and optimized (AQ10); programs of each family, integer bit casts, a shape for each of selection's and emission's rules and the host's limits run on bytecode by the evaluator against the IR interpreter at both levels, and on the VM against the evaluator in both of its stacks' modes, each generated twice to the same bytes on allocators whose fresh bytes differ and verified (plans/003 08), the two levels naming their functions alike (AQ10), and a branch whose two edges go to one block, built by hand as IR with one argument, two and two crossed, run alike on both edges, and each difference of two such runs alone making them unlike; the structural check finding each of two values in one register, a call's window moved or lowered under a live value, an instruction encoded with another register than its note, a loop's renames dropped, and its back edge's alone, which only the join finds, the same functions unbroken holding; the selection of every operation of the IR at every type it takes held to the table's samples (`../bytecode/pairs.cpp`), free conversions included, and `add`'s immediate taken on either side and `subtract`'s on its right only; the moves coalescing leaves of each shape, values live through loops (AQ1), constants hoisted unless that passes r254 and a hoisted one living to its loop's end (AQ4, R15), a hint's register past r127 taken only when free, a loop's parameter and a free conversion each hinted to a register a live value holds while the one 128 below it is free (AQ25); E9909 at 255 and 256 values live and with a call's window, at a window above registers freed below it (85 and 86 parameters with as many locals, 54 and 55 values under 200 seeds) and at a `for` loop's step (251 and 252 values across the loop), E9910 at 255 and 256 parameters, results and write-backs, a 255-parameter call with its arguments reversed, a return's values reaching r0 by one parallel move (AQ2), E9912 and E9913 through the builder's maxima, a function left unbuilt never generated, a call of a function that never returns run alike (AQ9), and generation's stack at the nesting limit the same as at one level; a refusal at every allocation of codegen, on a program reaching every allocating path and on the generator's seed 44 input 776, whose refused range was once read at a loop's header (AQ33); and generation's time on a straight run, an `else if` chain, a loop of breaks and loops in sequence carrying 200 values, one and 256, and the verifier's on 250 values live through an `else if` chain, a frame at the registers' top over a block for each arm (plans/003 08 R7), up the ladder; and plans/005-data 06 R41 at the optimized level: a whole counted slot's `zero` that the entry's zeroing stands in for emitting nothing, one a loop's back edge or a shared frame slot's earlier value reaches kept (`entry_zeros_stand_in_for_zero_rows`), every IR operation in the closed table of what it does to the slots it names (`every_operation_has_a_slot_effect`), and a string's or an array's constant read where the program holds it, its load hoisted before a loop, while a `&` argument keeps its temporary, and, at 06-3 (R41's two kept temporaries), a loop over a literal reads its cell in blocks its copy dominates and a string pushed or stored as an element reads its own (`constants_are_read_in_place`) | all |
| `pyco-script-vm-tests` | The VM (plans/003 09): its dispatch's codes the table's; every row that computes a value, loads one or branches built into a function of its own for every type it serves and run on the type's samples, 48 a parameter and 12 for clamp's three, a constant loaded from a pool's second entry under another, held to the trusting evaluator (`differential::same`); calls through windows above kept values, several results, write-backs and a callee's results moved down over themselves, the depth first at a call, then its step, the entry's level and step and a loop's steps, held to the evaluator in both of R2's modes (`differential::vm_alike`); a zero budget as no budget; an interrupt between entries, trapping at the entry's own step at the function's name and consumed, and one sent during a run, trapping at the next step; a trap two calls down kept as a value, its function, offset and range, empty without debug info, and the frames as they stood with each call's offset, nothing allocated at it; the stacks growing from one register to the limit and no further, and a first capacity and a limit past theirs clamped; a refused frame trapping with `out_of_memory` at the call and at the entry, the context running again; a refusal at every allocation of a context's and its run's ending as `create`'s false or `out_of_memory`, nothing leaked; debug builds' poison in a new frame, none in release; the C++ stack the same at depth 11 and 1001; fib(30) timed, and an entry alone (`an_entry_is_timed`, plans/003 11 R5: an empty function through `vm::run`, 5 measurements of 1,000,000 entries, the least and the median printed, which a call through `pyco_script.h` is read against); jump tables on int64 and uint64 selectors at their low plus 2^32, below their low across zero and at the extremes, held to the evaluator (AQ17); each entry run in Pyco Script's float environment whatever the host set, flush-to-zero and round-toward-zero, a denormal and a tenth exact, the host's register back after a return and after a trap, the cost of entering it printed (R7); with `--step-costs`, each engine's worst cost of a step printed, never asserted, for the block target's hang bound; the bytecode suite's enum program run as the evaluator runs it, a case unpacked from an enum of another giving zeros (005/03 R9's (i)); and plans/005-data 06 R41: a counted slot reading zero at every entry, the host's and a call's and after a trap with it full, in both stack modes, and a move's source zero after it, held to the checking evaluator (`a_counted_slot_reads_zero_at_every_entry`), and a program constant's cell read in place by each reading row, the cells unchanged after two runs in each stack mode, the checking evaluator alike (`a_constants_cell_is_read_in_place`); and R42: a return testing a string's or an array's slot's one word before its walk and walking every other counted slot whole, a holder whose first word is zero released with nothing left, on the VM in both stack modes and on the checking evaluator, its tracker empty after (`a_return_releases_a_slot_whose_first_word_is_zero`); and AQ200: an input's work, a wide `text` appended whole into an emptied string under the bound running alike, the evaluator's side small refusing at the crossing allocation and not at the live cap, a later run that makes only its tables running, the VM's side small `work_capped`, and a difference beside an evaluator's side that made under a quarter of the VM's limit (`a_run_the_work_ends_is_told_from_a_difference`); and AQ201: each family of the oracles' closed tables held by an exact count, the evaluator's and the interpreter's weighted `unpaid_bytes` of 15 small programs (`each_rows_unpaid_work_is_its_formula`), and every opcode, array method, built-in and IR form listed in them (`every_row_says_what_pays_its_work`); and 22's functions (005-data 10): each linear in its text and its result (`strings_functions_scale_linearly`, a growth case of five phases), and a result equal to its text that string itself, its count raised, one allocation fewer than its twin's and none left live (`strings_results_share_their_text`, R4) | all |
| `pyco-script-api-tests` | The public API (plans/003 09 R6): a host's files compiled into a program and one text compiled to the same bytes and diagnostics (R16), an import from it E1702 at its place; the diagnostics read back as structs, text and JSON; an unsupported construct named; compiling in Pyco Script's float environment, a folded `1.0 / 10.0` and a denormal the unfolded run's bits under flush-to-zero and round-toward-zero, the host's register unchanged after (R13); `find` checking a signature's types, counts and modes; calls that return and write back, and each mismatched handle, count and type refused before anything runs, the last trap cleared; an index past the diagnostics or a trap's frames a zero struct; a trap read back with its frames, positions and `render_trap`'s text, with debug info and without, a trap after multibyte characters at the diagnostics' column, and a trap in a program's second file placed in that file, its caller in the first (R15); a trap's rendering read back the same after its program is destroyed; a handle to a function no host can call mismatched; an interrupt from another thread stopping a run, and one sent between entries trapping the next at its function's name; limits changed between entries; a refusal at every allocation across the API ending clean, nothing leaked, and across three compiles that fail (E0206's rename, 24 floats bit-cast, E0505), each refusal ending refused and the rest failed; a host's listing that goes on past `found`'s false, its compile refused at every allocation all the same (AQ35); and the API fuzz (plans/003 10 R9), 3000 random operations over pools of up to four compilers, programs and contexts, each context with a thread of its own calling `interrupt()` at random moments: compiles of a known program, a failing one and the known one mutated, finds with the right signature, another's and an absent name, calls right or wrong one of six ways (a zero handle, an argument more or fewer, an argument's type, a result more, a bool byte past 1), limits, creates and destroys, each status held to pyco_script.h's contract and to a model of every handle, a call mismatched exactly when it is wrong, whatever program its handle names; one made right into the known program returning what its function computes or trapping as only it or an interrupt can, and one into a mutant a lookup found the function in returning or trapping with its stack, whatever it computes (AQ41; the calls into mutants counted in the census, which ctest's 3000 operations seldom reach, so `a_call_into_a_mutant_is_judged_as_it_runs` holds the judgement: a `_KNOWN` whose add returns `a + 6`, accepted as a mutant's call and rejected as the known program's); a site that ends the run unsound saying why; its census printed, and ctest's `pyco-script-api-fuzz-standing-seed` running it on the standing seed | all |
| `pyco-script-dispatch-check` | The computed-goto VM's dispatch as its optimized object holds it (AQ194, `tools/verification/dispatch_check.py`, reading `llvm-objdump` and the `_PRIMARY` table's words): each primary row's handler ends in an indirect `br` no other row's reaches (rows whose body jumps into shared code exempt: the jump table, a call, a return, a trap), so no tail merging folded the dispatches into one; and the step row bumps the step count in a register and stores nothing to the stack, so no body took its address. It prints the dispatches through a copy of pc beside them (AQ195), a figure each half's note carries, and fails on neither. Its self-test holds both rules to handlers given. On an object it cannot read (no Mach-O arm64) it fails, never passing unchecked. Rows AX1 and AX2 plant each cause | release, dev |
| `pyco-script-handler-check` | The hot handlers of the VM's release `_execute` held to an absolute table (AQ301, `tools/verification/handler_check.py`, its table `handler_table.txt`): each named handler's straight line (from its row's label in the `_PRIMARY` or `_EXTENDED` table, unconditional branches followed, to its dispatch's `br`) holds at most the table's `bl`s, stack accesses (on sp or x29) and `adrp`s. The named handlers are the call, the return, the step, the jump, the move, every primary conditional branch, the eleven float rows run in place, and every row a benchmark kernel's inner loop runs (AQ303), each with the kernels that run it. The figures are dd85112's, or a later cut's where that is better, never a cut's base otherwise, each exception written in the table with its reason; a row whose handler holds a loop of its own is left out with its reason, so a spill of the frame record or the table's base, or a call into a handler, fails before a cut rather than a kernel after a commit. Each run plants a spill, a call and an adrp in a copy of the measured handlers, past the table's first, and sees each refused; its self-test does the same on handlers given. The out-of-line functions are tabled too (AQ309, R18): `_vector_rows`' frame, callee-saved registers stored and stack accesses, and each kernel row's case in it (from its jump-table entry to the next row's dispatch) by the three figures and its instruction count, at 47967a8's figures; a kernel's row with a case and no `in` line is refused, so a row added to the family cannot move another's code unseen (005-09-1: the math rows, inlined there, grew its frame from 112 to 384 bytes and its stack accesses from 14 to 46, `transforms` 1.066). Each run plants a spill and an added instruction in two tabled cases and raises each function figure, and sees each refused. A stale or unreadable object fails, as for the dispatch check. Dev is not tabled: its handlers hold its asserts' code | release |
| `pyco-script-handler-rows` | The handler check's table covers the kernels' hot rows (AQ303, `tools/verification/handler_rows.py` over `tools/kernel_listing.cpp`, which lists each benchmark kernel's optimized bytecode as the runner compiles it, run under lldb): in each function the innermost natural loops (back edges to a dominator), or the whole function where it has none, give the rows each kernel file's inner loops run; every such row is in the table, held or left out, and each table row's kernels are exactly those files, so a kernel added or changed brings its rows into the table in the same cut. `--print` gives the kernels field. Its self-test holds a rotated loop found, a backward jump to a shared return no loop, and a missing row, a wrong kernel and a stale kernel each refused | release |
| `pyco-script-runner-reports-a-failure` | A deliberately failing case ends the real process with exit code 1 and names its case, file and line | all |
| `pyco-script-launcher-ends-as-its-program-did` | The launcher itself (AQ118): a run that passes ends it 0, one whose case fails 1, and, with asserts compiled in, one that traps 134 with lldb's stop in its output; no copy and no process is left after any of them | all, on macOS |
| `pyco-script-runner-draws-fresh-seeds` | Four processes of `pyco-script-runner-tests --deliberate-seed`, back to back, print four different fresh seeds, drawn from the system's entropy (AQ48; a seed of the clock's second was one seed for processes started together) | all |
| `pyco-script-fuzzer-tests` | The coverage-guided fuzzer's engine (plans/003 10 R22): the planted target, "Pyco Script" as four byte tests and a 32-bit magic, reached on each of 8 seeds within `PLANTED_INPUTS` with feedback and the compares, and on none without feedback or without the compares; the planted keyword, "interface" behind libc's memcmp, reached on each within `KEYWORD_INPUTS` with the dictionary and on none without it; the counters' regions disjoint, summing to the count; the dictionary the lexer's every backquoted spelling; the merge dropping a copy and keeping an entry that adds a byte, the counters it reaches more than the first's alone; the reducer taking an input to the pattern it fails on; a corpus file read back entry for entry, an empty one among them, and a file cut inside an entry or a length refused; a failure's signature naming a trap by its reason and first frame in the library, never an address, a reported failure by its line, a hang by the watchdog's, and a pass by nothing; an input that sleeps twice the hang bound not ended, the bound being processor time. Off `fuzz` the cases that need the instrumentation say so | all |
| `pyco-script-fuzzer-hang-ends-its-input` | The planted hang under a 200 ms bound: the engine's watchdog ends the process with 1, saying so and naming the input's number, and the mapped file holds the input (R19) | all |
| `pyco-script-fuzzer-crash-leaves-its-input` | The planted crash traps under lldb, the mapped file holds its input, and `--reduce-crash` shrinks it, each candidate replayed under lldb and kept only while it traps as the input did, to the five bytes it traps on in at most 17 candidates, its signature the input's (R19) | all, on macOS |
| `pyco-script-fuzzer-reduction-keeps-its-failure` | The planted two-way target's 100-byte input, failing as A, reduced to the 20 bytes that still fail as A, not to the byte that fails as B: a candidate is kept only on the input's own signature; in at most 42 candidates, a pass stepping on by its run where a candidate keeps no failure (10-3-2) | all, on macOS |
| `pyco-script-spec-long-run-modes` | Two 2,000-input runs of the block target writing their corpora, their merge reading every entry of both, keeping some and reaching at least either's counters, and the kept replayed, each passing (R21) | `fuzz` |
| `pyco-script-fuzzer-runs-are-the-seeds` | Each planted target's calibration over 32 seeds, and the spec suite's two targets on one seed, blocks at 10,000 inputs and sources at 1,200, in three processes, the first under lldb (address randomization off), printing alike, the targets' end lines with the corpus's digest (R17, AQ50) | `fuzz` |
| `pyco-script-benchmark-tests` | The benchmarks against C++ (plans/003 11), a host of `pyco-script/pyco_script.h` alone: each benchmark's program compiled at O0 and optimized, its entry called at its ctest size and a second size, the result held to the plain C++ reference, the checked one (every integer operation Pyco Script checks done by `__builtin_*_overflow`), fib's reference that keeps both its calls and the values checked in, the two sizes' results different so a reference folded on a constant input is found; the boundary's two calls checked; the self-test holding each of those checks to a benchmark planted to break it alone (`benchmarks/runner/fixtures/`), and R7's three guards (the reference's growth against Pyco Script's, the floors, the boundary's share) to times given. Never a time: `--benchmark` prints the full sizes' table on release, wall and processor time and the runs a measurement, after waiting for a quiet machine, each benchmark's guard line, warnings never failing (D3, V10), and the boundary's cost, and `--against=<file>` sets a recorded table (benchmarks/m3-baseline.txt) beside it (benchmarks/README.md); it fails only on a wrong result. ctest has one entry for each benchmark, the boundary's and the self-test's, and on `release` each benchmark's again on `pyco-script-benchmark-tests-switch`, the runner of the switch's library (R6) | all |
| `pyco-script-generator-tests` | The program generator and its oracle (plans/003 10): its productions held to the IR's table, one for each operation an evaluator computes, on the operand types the IR's row takes, `T(x)` convert or convert_checked exactly where the IR's conversions are, and each deliberate conversion for exactly the IR's pairs; 400 programs under every feature but planted traps and pressure compiling with no diagnostic, running alike, and writing every production and construct, enums with payloads among them (005/03-2); the census reached within its bound on 40 seeds drawn from 20261119, each need exact, and the seed needing most compiled to its need (AQ292, AQ321); a float production over constants alone taken back whatever its shape (AQ52), held on 400 programs whose every leaf is a literal: each passing the oracle, their text converting nothing but a literal to a float in each spelling, and conversions and bit_casts to a float among what was taken back; the fuzz of 500 programs with its census, its hang bound and most runs returning, a run past the interpreter's cap passed over as a refusal and counted in the census (AQ198, `a_run_past_the_interpreters_cap_is_passed_over`), each program run once more through pyco_script.h with one allocation of its compile, its context or its call refused, ending as a refusal ends (R7); a pressure function of up to 300 values live meeting E9909 at its own name or compiling, both happening, half of them drawn past the frame; the reducer taking a trapping program to a smaller one that traps the same way, and a program meeting E9909 at its pressure function to the values its frame cannot hold, each spare one's read taken to zero and its declaration away (AQ26); the corpus, each file opening with `# broke: ` and passing the oracle, and its form: 40 programs of modules written as the fuzz prints them and read back as the same files, a path given twice or main.pyco's refused; and a twins entry (`# twins: T`) replaying as its side pair, one whose copies differ and one that errs but whose opaque copy returns failing as `twins`, and one alike, one erring with E0308 and E0306 each running to its trap, and one with E0309 at its root giving an infinity, passing with their outcomes (R15); and 22's `strings` (005-data 10 R8) in the root's string expressions outside a twin, one time in sixteen, its count, width or fill near its edges and, with traps planted, one time in four one that traps | all |
| `pyco-script-syntax-fuzzes-standing-seed`, `pyco-script-spec-fuzzes-standing-seed`, `pyco-script-generator-standing-seed` | Every fuzz on its standing seed, `--seed=20261027` (plans/003 10 R3), beside each suite's own run on a fresh one: the lexer's and the parser's random inputs; the parser's, the checker's and the IR's mutated examples, the bytecode fuzz and the coverage-guided fuzzer's two targets; the generator's | all |
| `pyco-script-generator-hang-is-bounded` | The generator's fuzz on input 3 alone, made to spin past `GENERATOR_INPUT_MILLISECONDS` on the processor (`--planted-slow-input=3`), failing as V3's hang with the bound's line (R10) | all |
| `pyco-script-generator-one-input` | The generator's fuzz on one input alone, `--seed=20261025 --input=404`, as a failure's line says to repeat it (plans/003 10 R3, AQ24): at 003-10-1 a program that traps with a planted integer_overflow, so the fuzz's mix of returns is held only to a sample of `MIX_PROGRAMS_LEAST` programs or more | all |
| `pyco-script-core-vectors-nan-seed-a`, `-b` | `vectors_compute_as_their_components_do` on `--seed=13794758618500078039` and `--seed=1`, whose 9- and 16-component float vectors meet two NaN operands, where release's vectorized routine commutes add and multiply (AQ300): a NaN alike with any NaN, every other bit exact | all |
| `pyco-script-builder-asserts-a-recorded-suffix` | The IR builder's assert that a suffix another follows has its type recorded at its arguments (AQ294): `pyco-script-ir-tests --deliberate-unrecorded-suffix` clears the record of `vec4(a)` in `vec4(a).w` and builds, which must report and trap; without asserts `an_unrecorded_suffix_is_refused` holds the refusal | asserts on |
| `pyco-script-runner-refuses-a-case-past-its-bytes` | A case allocating without end, under `--case-bytes=1048576`, has its allocations refused there and fails with its FAIL line, exit code 1, its summary reached (AQ101) | all |
| `pyco-script-runner-ends-a-case-past-its-limit` | A case that never ends, under `--case-seconds=1`, ends the real process with exit code 1 and its FAIL line, the summary line never reached | all |
| `pyco-script-runner-ends-a-nested-run-aloud` | A run nested in a case, its output captured, whose case never ends under `--case-seconds=1`, ends the real process with exit code 1 and its FAIL line and its run's end on the real standard output, not only in the capture (AQ54) | all |
| `pyco-script-runner-keeps-a-case-inside-its-limit` | A case of 100 ms of processor time under `--case-seconds=1` passes with its summary: the limit's unit, seconds, held from outside the run (AQ54) | all |
| `pyco-script-assert-reports-and-traps` | A failing `PYCO_SCRIPT_ASSERT`, run under lldb: one line with file, line, condition and message, then a trap | asserts on, on macOS |
| `pyco-script-fix-edits-never-overlap` | The diagnostics builder's assert that one fix's edits never overlap, run under lldb as the containers' asserts are | asserts on, on macOS |
| `pyco-script-vm-asserts-a-code-of-its-page`, `pyco-script-vm-asserts-an-extended-code-of-its-page`, `pyco-script-vm-asserts-a-canonical-immediate`, `pyco-script-vm-asserts-a-canonical-result` | The VM's debug net (plans/003 09 R12, AQ15), run under lldb: a verified block changed in place to a code no row of the primary or the extended page has, an int8 immediate past int8, or a result type a returned value is not canonical for, each reporting its `PYCO_SCRIPT_ASSERT failed:` line and trapping in the VM's run, an impossible code in computed goto's dispatch on `debug` and in the switch's on `debug-switch` | asserts on, on macOS |
| `pyco-script-at-checks-bounds`, `pyco-script-iteration-checks-changes` | The containers' asserts, run under lldb: `core::at` past the end, and a hash map changed during its iteration, each reporting its `PYCO_SCRIPT_ASSERT failed:` line and trapping with the caller on the stack | asserts on, on macOS |
| `pyco-script-break-at-traps` | A tracking allocator's `break_at`, run under lldb: the `break_at 2 reached` line, then a trap in `_deliberate_break_at` (in Release and MinSizeRel, where it is inlined into `main`, any frame #1) | on macOS |
| `pyco-script-sanitizer-options-ASAN`, `pyco-script-sanitizer-options-UBSAN` | Each runtime, asked with `help=1`, prints `abort_on_error` as false: the options in `tests/test/sanitizer_options.cpp` are in effect | `sanitize` |
| `pyco-script-float-tables-match` | `pyco-script/src/core/float_tables.inc` is byte for byte what `pyco-script-float-tables` prints | all |
| `pyco-script-math-tables-match` | `pyco-script/src/core/math_tables.inc` is byte for byte what `pyco-script-math-tables` prints (tools/math_tables.cpp): every table entry and constant of core's float32 transcendentals the reference's nearest float64, or a rational rounded exactly (plans/005-data 09 R3) | every preset |
| `pyco-script-math-tables-64-match` | `pyco-script/src/core/math_tables64.inc` is byte for byte what `pyco-script-math-tables float64` prints: each pair of the float64 transcendentals' tables the reference's nearest and its rest, each cut constant its nearest multiple of 2^-42 and its rest (09-3) | every preset |
| `pyco-script-exhaustive-rows`, `-strided` | Every correctly rounded float32 function's rows run (its table strictly ascending, each row undecided by the evaluation and the reference's), and its evaluation over every 16381st input, each decided input the reference's (09 R3, R21, AQ312) | every preset |
| `pyco-script-exhaustive-atan2`, `-pow` | float32 atan2 and pow over every exponent pair and sign at 8 samples and the specials, each within the reference's bracket, infinity alone from 2^128 (R2) | every preset |
| `pyco-script-math-measure` | Each float64 transcendental on `tools/math_inputs.h`'s inputs at `--samples=1 --near-one=512` and the auditor's lines: within the reference's bracket, infinity alone past the range, and under its written bound (09-3, R22, R24) | every preset |
| `pyco-script-math-results-match` | `docs/language/21-math-results.txt`, U2's file, is byte for byte what `pyco-script-math-results` prints on this preset: the same bits on every target and at every optimization level (R10) | every preset |
| `pyco-script-math-results-measured` | Every line of U2's file within the measure's tests (`pyco-script-math-measure --results`), its float32 atan2 and pow lines within the float32 bracket | every preset |
| `pyco-script-rounding-check` | core's own `floor`, `ceil`, `trunc` and `round` by the significand's bits (`core/math.h`), which a target without the instructions runs, give the instructions' bits over every float32 input, a NaN alike with any NaN (plans/005-data 09 R15, `tools/rounding_check.cpp`, four threads, seconds) | release |
| `pyco-script-config-override-check` | The configuration override is found through the include path (the check is that it builds) | all |

Also part of every build, not of ctest:
- the **dependency check**, which fails the build when `libpyco_script.a` needs a symbol outside the allowlist in
  `cmake/pyco_script_dependency_check.cmake`. In the `sanitize` preset it allows the sanitizer runtime's symbols as
  well, and only there; in `fuzz`, the coverage callbacks and, on Mach-O, the linker's `section$start$`/`section$end$`
  bounds of `__sancov_cntrs` and `__sancov_pcs`, checked before the sanitizers' pattern, which the callbacks would match
  too, and refused wherever the archive defines one. It holds what the archive is, too (AQ49): every namespace under
  `pyco_script` in any symbol, read demangled, is one of `PYCO_SCRIPT_MODULES`, passed whole, so a test library is
  refused with no list to keep; every symbol it defines is in namespace `pyco_script`, read from the mangled name, but
  the sanitizers' and the profile's own where those are built in, with no other exception (`source.cpp` calls C's
  `memchr` by its builtin, since libc++'s const overload would be emitted into the archive at -O0). And no symbol of the
  archive, defined or needed, external or local (`nm -C`, every symbol), names the library's old namespace `pyco::`
  (plans/004 R1, R5), which Pyco Engine holds: an operator's, a local function's and a template argument's included,
  which the mangled name would not show;
- the **layering check**, which fails the build when a module's objects reference a module above it, read from their
  mangled names (`cmake/pyco_script_layering_check.cmake`);
- the **benchmark check** (`cmake/pyco_script_benchmark_check.cmake`, plans/003 11 R1), which fails the build of
  `pyco-script-benchmark-tests` when one of its own objects names a module's namespace (`pyco_script::<module>::`
  anywhere in a demangled name, `nm -C`, needed or defined; AQ43), so the runner measures what an embedder gets, through
  `pyco-script/pyco_script.h` alone;
- the **member check**, which fails the build when two members of `libpyco_script.a` share a name (`ar t`,
  `cmake/pyco_script_member_check.cmake`, plans/003 11 AQ40), since a host that unpacks the archive keeps one of each
  name; so every library source has a name no other shares, its module's prefix where the name alone would repeat
  (`api_calls.cpp`, `semantic_calls.cpp`);
- the **column check** (`pyco-script-column-check`, `cmake/pyco_script_column_check.cmake`), which fails the build on
  any whole-line comment past 120 characters, its indentation counted, and names each by its file and line: a `//` line
  of the `.h`, `.cpp` and `.inc` files of `pyco-script/`, `tests/`, `cmake/` and `tools/`, and a `#` line of the CMake
  files. That is the column rule for comments, written down here since 003-08-1b: code has no column limit
  (`.clang-format`'s `ColumnLimit: 0`, as the coding conventions say), and a trailing comment belongs to its code line,
  so neither is checked. Characters are counted, not bytes. The library depends on it, so it holds the build of every
  target built on the library. Its file list is `cmake/pyco_script_column_files.cmake`'s, which the check run by itself
  on a tree reads too (`cmake -DROOT=<tree> -P cmake/pyco_script_column_check.cmake`, no `FILES`), so a tree is checked
  as the build will check it before anything copies it. It runs only when Pyco Script is the top-level project, since it
  reads the repository's files, and it replaced a rule held by eye, which 42 lines had passed by 003-08-1. Markdown is
  not checked: the docs' and the plans' tables pass 120 by design, and the spec's prose has its own check
  (`the_specification_is_well_formed`);
- the **name check** (`pyco-script-name-check`, `cmake/pyco_script_name_check.cmake`, plans/004 R5), which fails the
  build on any line of the column check's files, every C++ file the build compiles (the library's, the tests', the
  benchmarks' and `tools/`'s, 210 at 004-01) and every CMake file, that holds one of the library's old names: a
  `namespace pyco` not `pyco_script`, the qualifier `pyco::`, a `PYCO_` macro not `PYCO_SCRIPT_`, and an include of
  `pyco.h` or `pyco_config.h`; each line named by its file and line. Its patterns write the old names with one letter in
  brackets, so it holds none itself. It runs as the column check does, and the library depends on it.

## Formatting

clang-format is not on the PATH here; Xcode provides it. The style is `.clang-format`, checked with clang-format 17
(Apple clang-format 17.0.0); another version may format some constructs differently.

```sh
xcrun clang-format --dry-run --Werror --style=file $(find pyco-script tests -name '*.h' -o -name '*.cpp')   # check
xcrun clang-format -i --style=file <files>                                                            # apply
```

## The verification tools

`tools/verification/` holds the implementor's tools (CLAUDE.md, the user's amendment of 2026-10-29), versioned and read
at intake like any other file. Each finds the repository from its own place; the scratch directory each is given holds
every build tree, log and list it makes, so nothing of a run is kept in the tree. A suite run is under lldb with a time
limit in a process group of its own, anything left of its binary killed by its full path, crash reports counted by our
binaries' exact names (other projects' `pyco-*` binaries write reports there too), and a log's last line `RUN ENDED`.

| Tool | What it does | Run as |
| --- | --- | --- |
| `reversions.py` | The reversion table: every row of `rows/` takes one rule out, in scratch trees of the repository's bytes, and runs what must catch it; pass 1 on up to 3 workers without the growth cases (each tree at `carry.fixed_root`'s one length, AQ76; the rows claimed one at a time; each worker joins through `gate.py` (group `table`), the main giving its own slot back while a phase's workers run, and a worker past 0 gives up once no row is left and waits before a row while the level is not 1; with `held:<j>`, workers from j on join only once `join_<k>` is made in the scratch directory, AQ84, the option passed on to every worker, AQ90), the fuzz column (the verifier's rows under the bytecode fuzz) and the generator's column (the passes', codegen's and the VM's rows under the generator's fuzz), pass 2 (every cost row and each row pass 1 did not catch; it shares the machine, its catches judged by the floor rule; its base's suites run only when it has a row, AQ94), then the rows on other presets and the build rows; one seed, 20261025, for every suite of the table. A fault of the harness's in a row (a command past its limit, an exception) is that row's `NOT RUN` result, never a catch, and the worker goes on; at each phase's end the main says `ROW <key>: NOT RUN (...)` for every row of the phase no worker gave a result, which verify.sh counts (AQ92). **The pause file** (AQ109, `processes.py`): while `<scratch>/pause` exists, no worker and no pass-2 or other-preset loop starts a row, each waiting at the row's boundary and saying so, so a peer's quiet window stops nothing running and no time limit runs on through it (never SIGSTOP); every group the harness ends goes through `processes.kill_group`, which takes a group already gone as ended. `rows:<keys>` runs the named rows alone, `trial` pass 1 alone, `select:<file>` chooses the passes' rows by the carrying rules (the suites whose binaries changed beyond the framework whole, the framework's rows, the stage's own, one row of each other suite drawn from the rows each one's last table caught; the columns and the build rows carried as it says), `choose` and `dump` print, run nothing; `preflight` runs the preflight alone and ends; `resume` (AQ222) takes a table whose main process stopped up from its workers' entries: each phase's finished rows stand as its workers wrote them (kept in `<phase>_stopped.jsonl`, claimed for no new worker), the rows left run, a phase its workers finished stands whole, and the dead workers' carry entries merge as any worker's do. Every phase's end line gives the phase's own waste for the time account (AQ222): the rows carried, those of them unbuilt and those built only to compare, the rows run whose result an earlier table held, each group with its seconds from the workers' records, and the catches by load marks alone. **The carry** (the user's second amendment of 2026-11-03, `carry.py`): every row run records its entry and result into `carry.json`, its inputs from the record the run leaves beside its binary (AQ95) (`store:<path>` copies it, `from:<label>` names the bytes); given `carry:<store>`, a row whose stored build record holds against its base's snapshot (`build_skip.py`) is neither built nor run, `CARRIED from <table> (alike in ...; unbuilt): <result>`, else it is built (`BUILT <key> (<kind>): <why>`) and, alike in every field, not run, `CARRIED from <table> (<why>): <result>`, and any other is run after `RERUN <key> (<kind>): <the difference>`; a row whose objects differ from its last run's in the framework's alone (`tests/test/`, `carry.framework_only`) carries by the rule of 2026-10-27 (`FRAMEWORK CARRIED`, AQ97) unless its edit is in the framework or it is its suite's and kind's sample, drawn with the seed from the rows its last run caught (`SAMPLED`), whose catch is held to its last one's cases (`SAMPLE ...: caught as the rule asks`); a suite and kind with no sample so held has every row the rule carried rerun by the main after the passes (`FRAMEWORK RERUN`), and the runner suite and ctest's framework entries run in every base; builds and configures run in carry.py's fixed environment, cmake by its path; a catch by load marks alone (`carry.load_only`) is listed at each phase's end and the table's (AQ78), the table's list leaving out a row another phase caught by another mark (AQ93) and not recorded in the store unless the run is `alone`, whose entries keep `alone: true` and, carried, are not listed again; `record:<a table's scratch> from:<commit> [against:<the table's tree>]` builds every row that table ran and takes its results from its log, no suite run, the store void unless 20 rows drawn with the seed rebuild alike in the table's tree. `self-test` checks the decision (the framework rule's too), that a worker gets the table's `held:` and waits for its own join file alone, the framework's groups read from a log, the load-mark rows to rerun alone (AQ93), that a `NOT RUN` is no catch, and `processes.py`'s self-test | `python3 -I tools/verification/reversions.py <repository> <scratch> [option...]`, `python3 -I tools/verification/reversions.py self-test` |
| `processes.py` | What the tools do to their own process groups (AQ109): `kill_group` ends a group, taking ProcessLookupError (nothing left) and PermissionError (only its leader left, an unreaped zombie, which macOS's killpg refuses with EPERM) as a group gone; and the pause file, `wait_while_paused`, at a row's boundary; and `lldb_verdict`, a run's verdict from its output under lldb by `lldb_verdict.sh`'s one rule (AQ118). Its self-test: a live group ended by SIGKILL, a zombie-led group and a reaped one taken as gone, a pause of two polls waited and said, and four runs planted under lldb judged (a pass, a trap, a failing exit, no summary) | imported by `reversions.py`, `fuzz_run.py`, `long_fuzzes.py` and `pass2_alone.py`; `python3 -I tools/verification/processes.py self-test` |
| `pass2_alone.py` | Pass 2's conditions by hand, keeping what the table drops (the auditor's ruling at 01-2b): the base of every suite a named row runs (`base:` must name each), on each preset its rows run on, with every case, its highest growth ratio the noise floor, then each named row's edits as run_row applies them, its suite on the row's preset with every case under lldb with a time limit in carry.py's fixed environment; each row's FAIL lines, `not linear` lines and highest `grew` line, and its VERDICT: a growth catch (24 or more) stands while its suite's floor in the same run is 12 or under, else reruns on a quiet machine; a time limit's catch alone reruns on a quiet machine; a catch by lldb's verdict alone, an exit past the summary that no mark names, stands (AQ118); a miss stands; a base that fails lldb's verdict gives no floor; swap, free pages and load at the start and end | `python3 -I tools/verification/pass2_alone.py <tree> <scratch> <seed> rows:<keys> [base:<suites>]` |
| `carry.py` | The row carry's entry and decision, imported by `reversions.py`: the harness's digest (the AST of the code that makes and judges a stored result, `JUDGING`, the names it reaches and shape no result in `NOT_JUDGING`), the edit's digest, the seed and arguments, the fixed environment every suite runs in, the toolchain (clang's, the SDK's, macOS's and cmake's versions, the SDK's and the compiler's resource directory), the binary's link line without the flags that only write a side file, the linker's map (AQ87; `link_whole`, the whole line's digest, by which an entry from before AQ87 is compared), the run-time inputs (what the row's last run read, from its record when that run's was whole, AQ95: `tests/test/`'s `<binary>.inputs`, named in `PYCO_SCRIPT_INPUTS` so a child that runs the binary again adds to it and only its maker ends it, AQ98, each file by its bytes and each directory it listed by every name in it, the run's scratch in the build directory left out; else every source-tree path a `-D` of a linked target names, hashed, a directory by each file's relative path and bytes), every linked object's fingerprint (`compare_code.py`'s); `decide` names the first field that differs; an entry that cannot be made soundly (an unmodelled relocation, a -D path outside both roots, an input missing) runs the row and records nothing. `LOAD_MARKS` and `load_only`, a catch by load marks alone (AQ78), `pass2_alone.py`'s marks too; `fixed_root` gives a tree's root at `ROOT_LENGTH` (200) characters (AQ76), refusing a directory too long. Its self-test: alike carries; an object, a docs file, the edit, the seed, the arguments, the system each rerun; a new key reruns; the map's flag in each form leaves the link key alike and any other flag does not, and an entry from before AQ87 carries on the same whole line alone; a row differing only in test.cpp.o or sanitizer_options.cpp.o is framework-only (AQ97), and one differing in a library object, its suite's object, its edit, or what it links too is not; a flags.make's inputs keep a source path and drop the build directory's; a run's record read, a file added to a directory it listed rerunning the row and one added elsewhere carrying, a file it read changed rerunning it, and an unfinished record, one naming a path outside the tree, or none keying nothing (AQ95); the suites' fixed environment setting no `PYCO_SCRIPT_` variable, so no outermost run takes itself for a child (AQ98); the digest changes with `suite`, `SEED` or `CAUGHT` and not with a comment, `merge_store` or `decide`, and every name the judging code reaches is listed; the fixed root. `restamp` gives an older store's entries the new digest only when the judging code is alike in both copies; `root` prints a fixed-length path for a frozen copy; `merge` joins two stores, the second's entry standing for a key and kind both hold (self-tested) | `python3 -I tools/verification/carry.py self-test`, `... carry.py restamp <store> <old tools> <out>`, `... carry.py root <directory> <name>`, `... carry.py merge <store> <store> <out>` |
| `build_skip.py` | A row carried without its build (design §9): after a base build, `snapshot` takes every object's depfile and compile command, every linked object's fingerprint and the link lines; a built row's `record` keeps the objects its edit recompiled, each with its command's digest, every file its depfile lists by sha256 (the edited files by their bytes before the edit, the toolchain's two header directories left out) and the files named as its dependencies; `unbuilt` checks the edited files, the recompiled set, each command, each dependency, the shadows, the object list and every other object's fingerprint, naming the first difference; an edit no compile reads, a dependency outside both roots and the toolchain's, or one asking `__has_include` builds. Its self-test compiles a small tree into CMake's layout and gives each case its exact reason | `python3 -I tools/verification/build_skip.py self-test` |
| `rows/` | The rows: `rows_005_04_1.py`, the newest (optionals; stage 03's test gaps: AN4 and CH5 retired, CQ2 rewritten with both marks out), reads `rows_005_03_2.py` (enums with payloads: PI for the IR builder's lowering, PB for the verifier's records, payload table and enum stops, PG for codegen's records, constants and case rows, PV for the VM's equality, PC for the checker's payload constants, PW for the runner's writer), reads `rows_005_03_1.py` (enums without payloads, `match` and `is`: twenty-one carried rows rewritten for the predicates' sites that ask the operand representation, the walk's enum members, the IR's lowering by `lowered` and a match statement's flow, EU for the checker's enums, MT for its patterns, cover and flow, EI for the IR's enums, matches and the `trap` rows (U2), EW for the runner's writer), reads `rows_005_02_2.py` (type definitions: seventeen carried rows rewritten for the predicates that take the table and the sites that ask for the representation, TD for the checker's aliases and distinct types, TI for the IR's representation and a distinct receiver, DW for the runner's writer, TG for the generator's), reads `rows_005_02_1.py` (methods: eight carried rows rewritten for the code 02-1 moved, MD for the checker's methods, `this` and receivers, MI for the IR's receiver and a method's declaration, MG for the generator's methods), reads `rows_005_01_3.py` (structs' compiler half: SQ for R19's frame slots by live range and E9917's count, FA for R22's field references in codegen, the VM and the evaluator, and VQ67 to VQ72 for R22a's field targets in the verifier), reads `rows_005_01_2.py` (structs' second half: twenty carried rows rewritten for the code it moved, the IR verifier's dominators into `core/dominators.cpp`, the verifier's states widened to 16 bits and the frame memory beside the registers, and the stage's own, VQ for the verifier's memory rules and its four per-use costs put back, DQ for the slots' dominance, KQ for core's dominator tree, IQ8 on for the IR's slot rule and the builder's zero, LY5, LY6 and SX17 for R21's depth, MQ for the VM's memory, EQ for the evaluator, FQ for the block fuzz and XQ for the disassembler's fallbacks), reads 01-1's `rows_005_01_1.py` (structs' first half: nineteen carried rows rewritten for the code structs moved and the builder's "slot" renamed "variable", and the stage's own, SX for the checker, IQ for the IR and the interpreter, LY for the layout, CQ for the capability), which reads the rename's `rows_004_01.py` (SG1 rewritten for AQ57's fix), which reads 10-3-3's, which reads 10-3-2's, and so on back to 07-1's, with 08-2's and 09-2's generated rows (`rows_generated_08_2.py`, `rows_generated_09_2.py`). A row is `row("KEY what it takes out", path, old, new, ...)`, its edit applied exactly once or the row is not shown; a later row of a key replaces an earlier one only when it says it rewrites it | read by `reversions.py` and `preflight.py` |
| `preflight.py` | Before a run copies or builds: the column check on the tree itself, every row's edits applying exactly once, and every file the tests, the benchmarks and the library open, list, stat or run, and every getenv, listed with its path's origin (the library has none) (a build macro, a scratch macro, an argument, a listed caller: `OPEN_SITES`), so the carry's inputs are complete; a new or changed open fails it; every input site is a recording call (`test::open_input`, `list_files`, or `read_file` and `read_directory`, which open through it) and the readers record, so a run's record holds every input it read (AQ95) | `python3 -I tools/verification/preflight.py <repository> [rows:<rows file>]` |
| `verify.sh` | A snapshot's verification: first the preflight (`reversions.py preflight`, the rows' edits, in a second); then the checks, every snapshot's (`PRESETS="debug sanitize" presets.sh`: debug from an empty build directory, every suite, the stacks and ctest in full, then sanitize's, each ctest at 100% passed); with no table option that is all. Given table options, a stage's last half: the table starts with the checks in a process group of its own, its second worker held (`held:1`, added unless the options give one), and the checks' end hands it their slot, `join_1` made when they pass and the table stopped when they fail (005-03-2d's time account); the other presets (dev, release, debug-switch, fuzz, coverage) then take their slots through `gate.py`, preset by preset, sharing the machine with the table (a growth failure or a limit hit while sharing reruns alone; the table's catches judged by their marks), and the table's held worker joins after them only when its rows left outlast a base build or for the columns (AQ148); every start logs the gate's count and our footprint; it says whether the table ran clean (no edit unapplied, no build failed, no named row unrun, every base passing) and whether all six presets' ctest and coverage passed. Every gate reads the tools' own lines by their whole form. `self-test` checks the checks' hand-off and the second worker's decision on logs made for it (the count is `gate.py`'s) | `bash tools/verification/verify.sh <scratch> <title> [table option...]`, `bash tools/verification/verify.sh self-test` |
| `presets.sh` | Every preset from an empty build directory after the preflight: every suite with `--case-times`, the stacks at the nesting limit, ctest; debug-switch the suites linking `vm::run`; then coverage's entry; `PRESETS="..."` runs those alone, in that order (verify.sh's two parts); each preset, its build, suites and ctest, holds one slot of `gate.py` (group `presets`), its build naming its directory by its absolute path. The summary, each line stamped, goes to stdout and to `presets.log` in the log directory | `bash tools/verification/presets.sh <log directory> <title> [suite argument...]` |
| `gate.py` | pyco-script's one gate for its heavy runs (AQ159): every driver's run (presets.sh's presets, the table's main and workers, long_fuzzes.py's and coverage_long_runs.sh's processes) and every development build or suite (`gated.sh`) takes a claim before it starts and gives it back at its end. The room counts every heavy process of ours, by path: a test binary, a `cmake --build` naming one of our directories, compiles of our sources; each belongs to its nearest ancestor holding a claim (lldb and debugserver start the program as their child), a holder counts the greater of its claims and its heavy processes (AQ160), and the processes of no one count as they are; a compile under a counted build is the build's, an owner's other compiles count one; a claim whose holder is gone is dropped. A claim is made only within pyco-script's two, within its group's own limit, at memory pressure level 1 with swap not grown since a reading at least a minute old, all read in the one locked section that writes it; while `<gate>/pause` is there, none is made; while `<gate>/hold` is there, the `long-fuzz` group makes none (AQ268), and `hold now` writes it with an end mark, at which each long-fuzz process is ended within seconds and rerun whole with its seed after the hold (AQ305). Its self-test plants test binaries (ours, another tree's, one under lldb, two under one claim's holder), builds, compiles under a build and alone, and a development run, held and not; a dead holder, a third claim, a group at its limit, level 2, swap grown, the pause, and two starts during a wait each hold a claim back; the hold now's mark is written, seen and lifted with the hold | `python3 -I tools/verification/gate.py acquire <what> <group> <limit> <holder pid> [<log>]`, `release <claim>`, `used`, `held <group>`, `pause`, `unpause`, `hold`, `hold now`, `unhold`, `ends` (exit 0 while the end mark stands), `long-limit <N>` or `clear` (AQ284: the long runs' limit at their next claim, refused above pyco-script's total less our claims outside `long-fuzz`), `long-limit-of <default>`, `self-test` |
| `gated.sh` | One development run through `gate.py`: its slot taken before it starts and given back however it ends, its start and end logged with the machine's state. Its group is what it waits beside (AQ298): `dev` for a build or a suite, `measure` for a long results-only measure, `long-build` for `long_start.sh`'s builds | `bash tools/verification/gated.sh <log> <what> <group> <limit> <command...>` |
| `long_start.sh` | A commit's long fuzzes started whole (AQ284): a `git archive` copy at `carry.py root`'s fixed root, its sanitize, release and fuzz presets built through `gated.sh` in `long-build`, then `long_fuzzes.py` there with the arguments given; `<scratch>/start.log` has a line a step, `FAILED: <step> exit N` for any step that does not end 0 (the driver's when it ends before its first process included), a failed copy or build stopping the run, and `RUN ENDED` last. Its self-test plants a repository whose build fails and one whose driver exits 1 at once, and sees each log say FAILED | `bash tools/verification/long_start.sh <commit> <scratch> [long_fuzzes.py arguments]`, started detached; `--self-test` |
| `long_fuzzes.py` | The long fuzzes on the committed bytes, from a tree at `carry.ROOT_LENGTH` characters (AQ76: made at `carry.py root`, refused otherwise), results-only: the five standing fuzzes on sanitize (4 x 125,000 each, the generator 16 x 31,250, AQ77), R3's seven on release (4 x 500,000 each), then the coverage targets' long runs; `scale:N` divides every count. Every process takes its slot through `gate.py` (group `long-fuzz`) before it starts and gives it back at its end: `limit:1`, the default, beside development work, `limit:2` only when nothing else of ours is held (refused otherwise); `processes:N` of a group at a time within it. The gate's written long-limit (`gate.py long-limit N`, AQ284) replaces `limit:N` at each claim, and a run of a group starts no more processes than it allows, so a run is raised or lowered without a restart. `owed:<file>` runs only the processes the file names, `<preset> <case> <k>` a line, each on a fresh seed, and the long runs only when `long` is given too (a group stopped part way). The gate's pause file or `<scratch>/pause` holds the next process back; nothing running is stopped. A process ended at the hold now (AQ305) is rerun whole, the same index and seed, once the hold is lifted, and only the rerun's verdict counts. Swap and free pages logged at each group's start and end. Its self-test holds the owed list, the groups' split and the rerun with planted starts; `self-test coverage-hold` (about a minute) runs `coverage_long_runs.sh` on a planted binary, the hold now set during its first process: that process ends once and reruns with its seed, all four end clean | `python3 -I tools/verification/long_fuzzes.py <scratch> [standing] [release] [long] [processes:N] [limit:N] [scale:N] [owed:<file>]`, `python3 -I tools/verification/long_fuzzes.py self-test`, `... self-test coverage-hold` |
| `fuzz_run.py` | One long fuzz process: its suite's case on a preset, `--case-seconds=0`, a heartbeat every five minutes; a run past its limit has its group ended by `processes.kill_group`; its log's `lldb's verdict:` line (AQ118), which `long_fuzzes.py` counts per group. It looks for the hold now's mark every 5 s: then it ends its group and its binary's processes, says so, gives no verdict and exits 3, for its driver to rerun it (AQ305); `--self-test` holds that on a planted binary | run by `long_fuzzes.py`; `python3 -I tools/verification/fuzz_run.py --self-test` |
| `coverage_long_runs.sh` | The coverage-guided targets' long runs on fuzz, one target at a time, four processes each, or three when the swap in use is 3,000 MB or more as a target begins, its inputs in all the same (blocks 216,000,000, then sources 12,600,000, at the bounds `tests/spec/cases.h` compiles in; since 004-00, after swap grew during 10-3-3's shared runs), then each target's corpora merged; a process ended only by its summary, no stop and lldb's exit of status 0 (AQ118). Each process and each merge takes its slot through `gate.py` (group `long-fuzz` at `LONG_RUN_LIMIT`, long_fuzzes.py's `limit:N`), so a target runs at most that many processes. At the hold now (AQ305) each process's job ends it within 5 s and reruns it whole with its seed once its slot is given again; a merge ends at its boundary | run by `long_fuzzes.py` |
| `compare_code.py` | The object comparison a long fuzz's result and a reversion row carry by (CLAUDE.md, the user's amendments of 2026-10-29 and the second of 2026-11-03, AQ72): every object in two build directories of one preset read as Mach-O and compared by every section's bytes but the debug information's, every relocation with its target (a symbol by name, a string or a private label by its content), and its external symbols, the source tree's and the build directory's roots written as tokens (`fingerprint_parts`), each object paired by its path from the build directory, `map:` turning a before path into its after path where a rename moved it; each object whose code differs printed with the first differing instruction on each side, the function holding it and every binary of `bin/` linking it (by the build's own link lines, an archive's members those the binary's linker map `bin/<binary>.map` lists as loaded, every member when it has none, AQ85), then the objects on one side alone and a summary line; with `detail`, each such object's differing functions from the two disassemblies, the operands' symbol names left out and a PC-relative target written `<target>` (a renamed callee, or a target moved by growth before it, is no difference), each function aligned with every immediate masked (AQ56, so a `__LINE__` stepping through repeated checks pairs each check with itself) and given a kind: `immediates` when its masked instructions are the same, with each differing immediate at its place, else `instructions`, with each run replaced, removed or added; exit 0 when every object is paired and alike. Reads, writes nothing. A function at a section's start is named by its own symbol, not the section's label `ltmp0` (AQ58). `self-test` checks the alignment and that naming on lists made for them, and the comparison on objects it compiles for its cases: a call retargeted, a table entry and a string changed each differ, two roots and a string renumbered alike | `python3 -I tools/verification/compare_code.py <before build> <after build> [map:<before>=<after>...] [detail]`, `python3 -I tools/verification/compare_code.py self-test` |
| `exhaustive.py` | The exhaustive runs' record (plans/005-data 09 R20, R21): `run` builds pyco-script-exhaustive in the build given first, through the gate, and stops if that fails (AQ310); then the full run of each function named, or of each without a full line that still stands (every input, the evaluation alone: held when no decided input differs), and the rows run of each (seconds: the table strictly ascending, each row undecided by the evaluation and `math_float32` of it the reference's, as many rows as the full run's undecided inputs), through the gate's `exhaustive` group; it writes `exhaustive_record.txt`, the AQ72 fingerprints of the evaluation's objects (core's math_float32 and float environment, the reference, the tool) and the tables' (core's math_exceptions), a full line a function standing on the first and a rows line on both, each naming its log kept under `snapshots/exhaustive/` and the log's sha256 (AQ318). `tables` writes `core/math_exceptions.inc` from the full runs' row lines, refusing a log whose bytes are not its sha256's. `check` compares a build's objects with the record, `held by` or `owed`, at every cut through snapshot.sh; its self-test plants a changed constant in an evaluation object (every line owed) and in the tables' (the rows lines alone), and a kept log changed by one byte (refused) | `python3 -I tools/verification/exhaustive.py run build/release <log directory> [function...]`, `tables build/release`, `check build/release`, `self-test` |
| `relink.py` | AQ323's relink assertion, which reversions.py applies after each row's build: this machine's make compares times by the second, so every program a row runs must have been linked since its edit's write whenever the edit is in a C++ source, header or include outside docs/ and tools/verification/, else `BUILD DID NOT RELINK`, never a verdict (verify.sh counts them, and a table with any is not clean). Its self-test builds a small program by make, rewrites its source in the same second, and must name it stale | `python3 -I tools/verification/relink.py self-test` (and `reversions.py self-test`) |
| `snapshot.sh` | A snapshot: the files changed against the HEAD given (plans/, CLAUDE.md and .gitignore left out), as `snapshots/<name>.tar`, its manifest and its diff, unpacked and checked, and the sources hash; when a file the VM's object is built from changed, the dispatch check on dev and release and the handler check on release (AQ285, AQ301), and the exhaustive runs' check (09 R20, refusing a cut other than a reading cut while owed), their figures at the note's top and the cut refused unless HEAD's own fails too and the cut is no worse on each count | `bash tools/verification/snapshot.sh <name> <HEAD> <scratch>` |
| `run_suite.sh` | One suite run by hand on the repository's build, a quick check under lldb, its result a line of `quick.log` led by lldb's verdict (`lldb_verdict.sh`). Its self-test runs a planted trap and a passing program through it | `bash tools/verification/run_suite.sh <log directory> <label> <preset> <suite binary> [argument...]`, `... run_suite.sh self-test` |
| `lldb_verdict.sh` | A suite's verdict from its run under lldb, sourced by presets.sh and run_suite.sh (AQ118: under lldb a crash writes no report to count): `passed` when lldb saw it exit with status 0, nothing stopped it (`stop reason =`) and it printed its summary, else `FAILED`, with what was missing. verify.sh's checks fail on any suite's `FAILED`. Its self-test plants a pass, a trap, an exit 1 and a run without a summary | `bash tools/verification/lldb_verdict.sh self-test` |

## A run expected to crash

Anything expected to trap or crash runs under lldb, with no stdin and a time limit, so the debugger catches it and no
crash report or dialog is produced. `cmake/pyco_script_expect_run.cmake` does this for ctest. By hand, with perl's
`alarm` as the time limit (macOS has no `timeout`):

```sh
perl -e 'alarm 60; exec @ARGV' lldb --batch -o run -k "bt 6" -k quit -- build/debug/bin/pyco-script-core-tests --deliberate-assert < /dev/null
```

`-k` commands run only after the program has crashed or trapped; with `-o` in their place nothing would run after the
stop.

## By hand

Rows no suite can check, on this machine or alone:

- **The other runtimes** (plans/003 11 R10): `bash benchmarks/other/run.sh`, three of the benchmarks (fib 35, loops
  5000, mandelbrot 500) on what macOS ships: JavaScriptCore's shell with its JIT off and on, `/usr/bin/python3` and
  `/usr/bin/ruby`, each result held to the C++ reference's, each time the least of three, the load printed. Never in
  ctest: its figures go in a stage's note beside `--benchmark`'s table.
- **gcc.** The `gcc` preset, built and run after `brew install gcc` (pending the user's approval), the VM's computed
  goto among it: its uses marked `__extension__` must build warning-free under gcc's `-Wpedantic -Werror` too, and
  `pyco-script-vm-tests` print "the VM dispatches by computed goto".
- **MSVC.** The flags in `cmake/pyco_script_flags.cmake` are written but have never been built; the assert's
  `__fastfail` branch too, `core/atomic.h`'s relaxed loads, stores and adds, a volatile read and the `_Interlocked*`
  family there, which the VM's interrupt flag and the API fuzz's stop flag use (a 64-bit load single-copy atomic on
  arm64 and x86-64 alone, the only targets `core/float_environment.h` builds for), the VM's switch dispatch, which MSVC
  always builds (`debug-switch` builds it here with clang), the runner's watchdog thread for `--case-seconds`, on
  Win32's critical section and condition variable, the cases' threads (`test::start_thread`, `join_thread`,
  `sleep_microseconds`) and `test::stack_used`, whose thread paints its own reserved stack downward from below its
  frame, since Win32 gives a thread no stack of the caller's (AQ38), the clocks (`test::wall_nanoseconds` on the
  performance counter, `test::process_nanoseconds` on `GetProcessTimes`, plans/003 11 R4), the peak memory line's
  `K32GetProcessMemoryInfo` (AQ91), and the float environment's
  `_mm_getcsr` and `_mm_setcsr` (x86-64; MSVC on arm64 fails the build until its FPCR access is written). A Windows
  machine has to build every target and run every suite.
- **The float environment on x86-64** (plans/003 09 R7, R13): MXCSR read and written by `stmxcsr` and `ldmxcsr`,
  never built here, where FPCR is. `entries_run_in_pycos_float_environment` and
  `compiling_runs_in_pycos_float_environment` must pass there.
- **The dependency check on MSVC**, where there is no nm: `dumpbin /symbols pyco_script.lib` and the same allowlist. The
  layering check too: MSVC mangles names in another scheme, so the check would read `dumpbin /symbols` of each module's
  objects for `pyco_script::<module>::` names. The member check by `lib /list pyco_script.lib`: every member's name
  once. The benchmark check by `dumpbin /symbols` of the runner's objects, and the checked references' MSVC branch
  (`benchmarks/runner/benchmarks.h`, wider arithmetic and bounds in place of `__builtin_*_overflow`).
- **The fuzzer elsewhere** (plans/003 10 R19, R23): the mapped file's Win32 branch (`CreateFileMapping`), the fresh
  seed's `BCryptGenRandom` (AQ48), both unbuilt here; gcc's `-fsanitize-coverage=trace-pc` and `trace-cmp`, from which
  the engine would count edges itself, and MSVC's `/fsanitize-coverage`, close to clang's, neither written; and off
  macOS, where `pyco-script-fuzzer-crash-leaves-its-input` is not registered, `pyco-script-fuzzer-tests
  --planted-crash=<file>` under the platform's debugger, then `--reduce-crash=<file> --debugger=<it>`, which must print
  the mapped input and its reduction to `PYCO!`.
- **The dependency check with GNU nm** (Linux): a weak undefined symbol, which GNU nm marks `w` or `v`, must count as
  needed. A library member holding a weak reference to a symbol outside the allowlist must fail the check.
- **`HEAP_MALLOC_ALIGNMENT` on other targets**: an asserts-on run of the core suite there checks every block malloc
  returns against it. The default assumes malloc gives what the compiler declares for operator new.
- **The exhaustive float32 round trip**, on `release` after any change to float parsing or formatting:
  `build/release/bin/pyco-script-core-tests --iterations=4294967295 float32_round_trips`.
- **The 128-bit product's and the zero counts' other branches.** This machine builds the native `__int128`,
  `__builtin_clzll` and `__builtin_ctzll` branches only. The portable forms are checked against them by
  `multiply_128_is_the_same_everywhere`, `leading_zeros_is_the_same_everywhere` and
  `trailing_zeros_is_the_same_everywhere`, and the core suite passes with the product's forced (002/04's reversion row
  27), but no target here selects them. MSVC's `_umul128`, `_BitScanReverse64` and `_BitScanForward64` branches have
  never been built (AQ316, AQ319).
- **The reference on MSVC** (AQ316): `tests/reference/reference.cpp` keeps its own `unsigned __int128` (`__extension__`
  for gcc's `-Wpedantic`) and `__builtin_clzll`, so it shares no helper with what it judges; MSVC needs a product and a
  count written without them there. That changes one of the exhaustive record's objects, so the eleven full runs follow
  it (exhaustive.py run). `tools/exhaustive.cpp` and `tools/math_tables.cpp` use neither.
- **The float64 transcendentals' cost** (09-3, R23), after any change to `core/math_float64.cpp`, on `release` with
  nothing else on the machine: `build/release/bin/pyco-script-math-cost`, each function's ns a call beside the C
  library's, the least of five runs. Its table goes in the half's note and M6's list.
- **The worst reductions' generator**, after any change to it: `python3 tools/math_worst_reductions.py --check` must say
  the committed `tools/math_worst_reductions.inc` is what it prints (exact rationals, a few tenths of a second).
- **The growth cases under load,** after any change to `test::grows_linearly` or to a growth case: the semantic, IR,
  bytecode and codegen suites on `sanitize`, where the ratios are highest, with busy loops beside them on every
  performance core, must pass. From the tree, in bash:

  ```sh
  for i in $(seq $(sysctl -n hw.perflevel0.physicalcpu)); do (while :; do :; done) & done
  build/sanitize/bin/pyco-script-semantic-tests; build/sanitize/bin/pyco-script-ir-tests; build/sanitize/bin/pyco-script-bytecode-tests
  build/sanitize/bin/pyco-script-codegen-tests
  kill $(jobs -p)
  ```
- **The failing-assert, container-assert, overlapping-edits and break_at rows off macOS**, where their ctest entries
  are not registered: run `pyco-script-core-tests` with `--deliberate-assert`, `--deliberate-out-of-bounds`,
  `--deliberate-change-during-iteration` and `--deliberate-break-at`, and `pyco-script-diagnostics-tests` with
  `--deliberate-overlapping-edits`, under the platform's debugger, and look for the `PYCO_SCRIPT_ASSERT failed:` or
  `break_at 2 reached` line and the stop.
