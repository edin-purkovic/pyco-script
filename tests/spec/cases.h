#pragma once
// spec/cases.h - the cases of pyco-spec-tests that live outside run_tests.cpp, which lists every case in its table,
// and what the case files share: docs/language as the build names it, and a fixture of one chapter.

#include "spec.h"

// run_tests.cpp: docs/language as CMake names it (PYCO_DOCS_DIRECTORY and its glob, PYCO_DOCS_FILES). False when a file
// can't be read.
bool read_docs(pyco::test::context_t *context, pyco::spec::specification_t *specification);
// A failure at `line` of `path`, through the runner's test::fail_at, which prints them where it prints a check's file
// and line, so it reads `docs/language/<file>:<line>: <message>` (plans/003 03 R1, AG3).
void fail_at(pyco::test::context_t *context, pyco::core::string_view_t path, uint32_t line, pyco::core::string_view_t message);

// reader_tests.cpp: a specification of one chapter, fixture.md with the text `chapter`, and a README whose chapter
// table lists it.
bool read_fixture(pyco::test::context_t *context, const char *chapter, pyco::spec::specification_t *specification);
void reader_orders_files_by_the_chapter_table(pyco::test::context_t *context);
void reader_splits_examples_into_files(pyco::test::context_t *context);
void reader_reads_every_kind_of_tag(pyco::test::context_t *context);
void reader_decodes_pyco_bytes(pyco::test::context_t *context);
void reader_reports_what_it_cannot_read(pyco::test::context_t *context);

// accounting_tests.cpp: the reach, compiling, the comparison, V16's verdicts, judging an example, and the manifest.
void reach_tables_are_disjoint(pyco::test::context_t *context);
void examples_compile_file_by_file(pyco::test::context_t *context);
void comparison_is_exact_within_the_reach(pyco::test::context_t *context);
void verdicts_follow_v16(pyco::test::context_t *context);
void examples_are_judged_whole(pyco::test::context_t *context);
void manifest_hash_is_fnv1a_of_the_block_as_written(pyco::test::context_t *context);
void manifest_lines_are_read_against_the_specification(pyco::test::context_t *context);

// library_tests.cpp: the library held to the specification's own text (R6).
void codes_match_the_catalogue(pyco::test::context_t *context);
void json_is_the_readmes_example(pyco::test::context_t *context);
void parser_survives_mutated_examples(pyco::test::context_t *context);
