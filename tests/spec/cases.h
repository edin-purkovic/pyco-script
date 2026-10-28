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
// A specification of `chapters`, given without a README: the README made for them lists each in its chapter table, in
// the order given, with `readme_extra` after the table.
bool read_documents(pyco::test::context_t *context, const pyco::spec::document_source_t *chapters, uint32_t count, const char *readme_extra, pyco::spec::specification_t *specification);
void reader_orders_files_by_the_chapter_table(pyco::test::context_t *context);
void reader_splits_examples_into_files(pyco::test::context_t *context);
void reader_reads_every_kind_of_tag(pyco::test::context_t *context);
void reader_decodes_pyco_bytes(pyco::test::context_t *context);
void reader_reports_what_it_cannot_read(pyco::test::context_t *context);

// accounting_tests.cpp: the reach, compiling, the comparison, V16's verdicts, judging an example, whole or refused,
// accounting for errors, and the manifest.
void reach_tables_are_disjoint(pyco::test::context_t *context);
void examples_are_resolved_from_main(pyco::test::context_t *context);
void comparison_is_exact_within_the_reach(pyco::test::context_t *context);
void verdicts_follow_v16(pyco::test::context_t *context);
void examples_are_judged_whole(pyco::test::context_t *context);
void a_refused_judgement_is_no_mismatch(pyco::test::context_t *context);
void errors_are_accounted_for(pyco::test::context_t *context);
void manifest_hash_is_fnv1a_of_the_block_as_written(pyco::test::context_t *context);
void manifest_lines_are_read_against_the_specification(pyco::test::context_t *context);

// structure_tests.cpp: the structural checks (R5), each on a fixture that breaks it, and the counts they print.
void fences_have_known_info_strings(pyco::test::context_t *context);
void outcome_tags_stand_where_they_must(pyco::test::context_t *context);
void catalogue_and_tags_agree(pyco::test::context_t *context);
void traps_are_tagged_and_known(pyco::test::context_t *context);
void grammar_agrees_with_its_chapters(pyco::test::context_t *context);
void links_and_anchors_resolve(pyco::test::context_t *context);
void anchors_are_unique_in_a_file(pyco::test::context_t *context);
void prose_fits_120_columns(pyco::test::context_t *context);
void files_end_lines_with_line_feeds(pyco::test::context_t *context);
void structure_counts_count_each_kind(pyco::test::context_t *context);

// library_tests.cpp: the library held to the specification's own text (R6).
void codes_match_the_catalogue(pyco::test::context_t *context);
void json_is_the_readmes_example(pyco::test::context_t *context);
void parser_survives_mutated_examples(pyco::test::context_t *context);
void checker_survives_mutated_examples(pyco::test::context_t *context);
void compilations_are_the_same_under_any_map_seed(pyco::test::context_t *context);
void ir_survives_mutated_programs(pyco::test::context_t *context);
// The source target of the coverage-guided fuzzer (plans/003 10 R20), a fuzzer::target_t whose `user_data` is the
// case's test::context_t, and its structured mutator, a fuzzer::mutator_t of the same; the case runs the engine on it.
bool fuzz_source(void *user_data, const uint8_t *data, size_t size);
// Each target's hang bound (plans/003 10 R19), as R10's: three times the slowest input of a calibration under the long
// run's conditions, four processes at once on the fuzz preset, each on a seed of its own, and at least 1 s. At 10-3-1:
// the source target's slowest of 4 x 25,000 and 4 x 100,000 inputs 356.9 ms, so 1,071 ms, rounded up; the block
// target's of 4 x 100,000 51.4 ms, so 1 s.
constexpr uint32_t SOURCE_INPUT_MILLISECONDS = 1100;
constexpr uint32_t BLOCK_INPUT_MILLISECONDS = 1000;
size_t mutate_source(void *user_data, pyco::test::random_t *random, uint8_t *data, size_t size, size_t capacity);
void sources_fuzzed_by_coverage(pyco::test::context_t *context);
// bytecode_fuzz.cpp: the bytecode fuzz, and the block target of the coverage-guided fuzzer (plans/003 10 R20), a
// fuzzer::target_t whose `user_data` is the case's test::context_t, with its structured mutator; the case runs the
// engine on it.
void bytecode_survives_mutated_programs(pyco::test::context_t *context);
bool fuzz_block(void *user_data, const uint8_t *data, size_t size);
size_t mutate_block(void *user_data, pyco::test::random_t *random, uint8_t *data, size_t size, size_t capacity);
void blocks_fuzzed_by_coverage(pyco::test::context_t *context);
