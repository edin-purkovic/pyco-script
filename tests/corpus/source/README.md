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
