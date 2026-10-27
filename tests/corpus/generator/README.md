# The generator's corpus

Past failures of the generator's fuzz (plans/003 10 R4), each reduced and kept here once its fix is in, so it never
comes back. `the_corpus_still_holds` (the generator's suite) runs every `.pyco` file here through the oracle each
time, and the build globs them again at each build, so a file added runs with no other change. This file is not one.

- **One program a file,** as the fuzz prints it between `--- the program` and `---`: main.pyco's text, then each
  module's after a line `# file: m_<k>.pyco`, which is no part of either file.
- **Its first line,** a Pyco comment: `# broke: <check> at <snapshot>, <seed>/<input>`, the oracle's check that failed,
  the snapshot it failed at, and the `--seed=N --input=K` that drew it.
