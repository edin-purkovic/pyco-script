#pragma once
// syntax/cases.h - the cases of pyco-script-syntax-tests that live outside run_tests.cpp, which lists every case in its
// table.

#include "test/test.h"

#include <pyco-script/src/syntax/syntax.h>

// syntax/parser_tests.cpp: the parser, its trees, its diagnostics, recovery, the nesting bound, refusal and a fuzz
// smoke. The examples of docs/language are the spec suite's (tests/spec/, plans/003 03 R6).
void parser_builds_each_constructs_tree(pyco_script::test::context_t *context);
void parser_tree_reads_through_its_layout(pyco_script::test::context_t *context);
void parser_trees_are_well_formed(pyco_script::test::context_t *context);
void operators_are_recorded_where_they_are_written(pyco_script::test::context_t *context);
void parser_reads_line_endings_as_01_says(pyco_script::test::context_t *context);
void parser_reports_each_of_its_diagnostics(pyco_script::test::context_t *context);
void parser_reads_idioms_as_they_meant(pyco_script::test::context_t *context);
void parser_reads_keywords_as_annotation_names(pyco_script::test::context_t *context);
void parser_attaches_documentation(pyco_script::test::context_t *context);
void parser_words_for_operators_fix_together(pyco_script::test::context_t *context);
void parser_mixes_read_as_c_reads_them(pyco_script::test::context_t *context);
void parser_reports_one_error_per_statement(pyco_script::test::context_t *context);
void parser_bounds_nesting_but_not_flat_code(pyco_script::test::context_t *context);
void parser_stack_at_the_nesting_limit(pyco_script::test::context_t *context);
void parser_refusal_is_reported(pyco_script::test::context_t *context);
void parser_survives_random_expressions(pyco_script::test::context_t *context);
