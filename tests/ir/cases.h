#pragma once
// tests/ir/cases.h - the cases of pyco-ir-tests that live outside run_tests.cpp, by the file that holds them.

#include "test/test.h"

#include <pyco/src/ir/ir.h>

// ir/dump_tests.cpp: the builder's IR for each construct of M3, as golden dumps (K6).
void the_dump_shows_operations_and_calls(pyco::test::context_t *context);
void the_dump_shows_branches_and_loops(pyco::test::context_t *context);
void the_dump_shows_a_defer_chain(pyco::test::context_t *context);
void the_dump_shows_asserts_and_endless_loops(pyco::test::context_t *context);

// ir/interpreter_tests.cpp: the builder's IR run, and the host's limits.
void the_interpreter_runs_what_the_builder_makes(pyco::test::context_t *context);
void the_limits_count_as_the_source_writes(pyco::test::context_t *context);

// ir/verifier_tests.cpp: the verifier's rules, each broken alone.
void the_verifier_finds_each_violation(pyco::test::context_t *context);
void the_verifier_judges_dominance_on_random_graphs(pyco::test::context_t *context);

// ir/scale_tests.cpp: the verifier's time on long inputs.
void verifying_an_else_if_chain_scales_linearly(pyco::test::context_t *context);
void verifying_a_loop_of_breaks_scales_linearly(pyco::test::context_t *context);

// ir/limit_tests.cpp: E9908, the builder's stack, and a function built alone.
void functions_past_e9908_are_not_built(pyco::test::context_t *context);
void builder_stack_at_the_nesting_limit(pyco::test::context_t *context);
void a_function_builds_alone(pyco::test::context_t *context);
