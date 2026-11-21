# The source target's corpus

Past failures of the coverage-guided source target (`sources_fuzzed_by_coverage`, plans/003 10 R20), each reduced and
kept here once its fix is in, so it never comes back. `the_source_corpus_still_holds` (the spec suite) runs every
`.pyco` file here through `fuzz_source` each time, listing the directory at run time (`test::list_files`), so a file
added runs with no other change and changes no binary. This file is not one.

- **One main.pyco a file,** whole, as `--fuzz-reduce` wrote it, after its first line.
- **Its first line,** a Pyco Script comment, so the file is the program: `# broke: <check> at <snapshot>,
  <seed>/<input>`, the check that failed (the failure's signature, as `--fuzz-reduce` prints it), the snapshot it failed
  at, and the long run's seed and input count that found it. The line moves the program down one, so the file as kept,
  that line included, is replayed on the code before the fix and shown to fail as the run's input did before it is
  added.

**Programs held for their cost** (plans/005-data 11 R17) sit beside the findings: the costliest inputs the target's caps
admit, each a seed of the long runs, so a hang bound calibrated on those runs has them among its inputs. Their first
line is `# held: <what>, ends <trap>`, and the replay holds each to its trap with no run of it passed over at a cap,
so a cap moved below it, or a step budget that no longer reaches the trap, fails the case; it prints each one's
processor time (`a_held_program_off_its_trap_fails` holds that).

- `the_widest_nested_strings.pyco`: `[][]string`, 30 rows of 17 strings of 65,535 bytes, built and then a trap with all
  of it live; at 18 a row, the input's work cap (AQ200) passes a run of it over.
- `the_deepest_tree.pyco`: a struct holding an array of its own type nested 2,513 deep, a copy compared to it whole, and
  then a trap; at 537 bytes the step budget is 5,027, the build and the comparison a step a level each, so at 2,514 it
  ends `budget_exhausted`.

Each file here is also a seed of `sources_fuzzed_by_coverage`, as the generator's corpus is.
