# The generator's corpus

Past failures of the generator's fuzz (plans/003 10 R4), each reduced and kept here once its fix is in, so it never
comes back. `the_corpus_still_holds` (the generator's suite) runs every `.pyco` file here through the oracle each
time, listing the directory at run time (`test::list_files`), so a file added runs with no other change and changes no
binary. This file is not one.

- **One program a file,** as the fuzz prints it between `--- the program` and `---`: main.pyco's text, then each
  module's after a line `# file: m_<k>.pyco`, which is no part of either file; then each pressure function's name
  on a line `# pressure: <name>` after the last file (005/11 AQ363), since the oracle passes E9909 at a pressure
  function alone and a program read back without those names would be judged otherwise.
- **Or one folded twin a file** (plans/003 10 R15), as the fuzz prints a `twins` failure between `--- the twins` and
  `---`: its side program after a line `# twins: T`, under which replay judges the side pair (`judge_twin`), not a
  plain program, so its folded X is held to the run.
- **Written by the run that failed** (005/11 R11): `pyco-script-generator-tests --corpus-out=<directory>` writes a
  failure, reduced, as `<check>_<seed>_<input>.pyco` in this form (`a_failure_is_written_as_a_corpus_entry`), and the
  long runs pass it (`tools/verification/long_fuzzes.py`, `<scratch>/long/corpus_<preset>/`). It comes here once its
  fix is in, the fix's snapshot then named on its first line. A diagnostic's reduction keeps no candidate with more
  errors than the failure gave (AQ377), so its entry is a valid program but for its defect; an entry reduced before
  that rule, which kept a use of a definition it deleted, is written again by hand as the smallest valid program of
  the failure's shape, and its first line says so (`diagnostic_2746949120_38775.pyco`).
- **Its first line,** a Pyco Script comment: `# broke: <check> at <snapshot>, <seed>/<input>`, the oracle's check that
  failed, the snapshot it failed at, and the `--seed=N --input=K` that drew it.
