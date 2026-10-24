#pragma once
// syntax/cases.h - the cases of pyco-syntax-tests that live outside run_tests.cpp, which lists every case in its table,
// and what the suite's files share: the walk over the specification's examples.

#include "test/test.h"

#include <pyco/src/syntax/syntax.h>

// syntax/examples.cpp: every example of docs/language. An example of several files (`# file:`) is visited a file at a
// time.
struct example_t
{
    const char *chapter;            // the file of docs/language it is in
    pyco::core::string_view_t text; // the text of one of its files
};

typedef void (*example_visit_t)(pyco::test::context_t *context, const example_t *example, void *state);

// Visits every example's files in order, and returns how many examples there were; 0 when a file could not be read.
uint32_t for_each_example(pyco::test::context_t *context, example_visit_t visit, void *state);
// The `# expect error` tags of `text` whose code `counted` takes, as (line, column, code) triples in a flat list: the
// column where the README says the tag's range starts, 0 when its text is not on its line.
void example_tags(pyco::core::string_view_t text, bool (*counted)(pyco::diagnostics::code_t code), pyco::core::array_t<uint32_t> *tags);
// The codes the lexer reports (plans/003 01), and those the parser reports besides (plans/003 02 R9, amended by R12,
// R16 and R17): an example's tags of each must be exactly what that stage reports, line by line.
bool lexer_reports(pyco::diagnostics::code_t code);
bool parser_reports(pyco::diagnostics::code_t code);

// syntax/parser_tests.cpp: the parser, its trees, its diagnostics, recovery, the nesting bound, refusal, the examples and
// fuzz smokes.
void parser_builds_each_constructs_tree(pyco::test::context_t *context);
void parser_tree_reads_through_its_layout(pyco::test::context_t *context);
void parser_reads_line_endings_as_01_says(pyco::test::context_t *context);
void parser_reports_each_of_its_diagnostics(pyco::test::context_t *context);
void parser_reads_idioms_as_they_meant(pyco::test::context_t *context);
void parser_attaches_documentation(pyco::test::context_t *context);
void parser_words_for_operators_fix_together(pyco::test::context_t *context);
void parser_mixes_read_as_c_reads_them(pyco::test::context_t *context);
void parser_reports_one_error_per_statement(pyco::test::context_t *context);
void parser_bounds_nesting_but_not_flat_code(pyco::test::context_t *context);
void parser_stack_at_the_nesting_limit(pyco::test::context_t *context);
void parser_refusal_is_reported(pyco::test::context_t *context);
void parser_survives_random_expressions(pyco::test::context_t *context);
void parser_survives_mutated_examples(pyco::test::context_t *context);
void parser_agrees_with_every_example(pyco::test::context_t *context);
