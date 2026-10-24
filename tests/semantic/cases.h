#pragma once
// semantic/cases.h - the cases of pyco-semantic-tests that live outside run_tests.cpp, which lists every case in its
// table.

#include "test/test.h"

#include <pyco/src/semantic/semantic.h>

// semantic/checker_tests.cpp: the checker on programs of its own: each module-level diagnostic at its place with its
// fix, constants folded to 03's values, cycles, untyped floats in each type, `unsupported` and its first feature, the
// dump, modules of several files, the resolution's own stack, and refusal. The examples of docs/language are the spec
// suite's (tests/spec/), which checks them from 003-04-2.
void constants_fold_to_03s_values(pyco::test::context_t *context);
void module_level_diagnostics_stand_where_they_must(pyco::test::context_t *context);
void diagnostics_carry_their_fixes(pyco::test::context_t *context);
void cycles_are_one_report_per_component(pyco::test::context_t *context);
void untyped_floats_are_computed_in_each_type(pyco::test::context_t *context);
void unsupported_names_the_first_feature_met(pyco::test::context_t *context);
void unsupported_compilations_report_what_they_check(pyco::test::context_t *context);
void definitions_are_order_independent_across_files(pyco::test::context_t *context);
void signatures_resolve_with_their_modes(pyco::test::context_t *context);
void the_dump_shows_the_model(pyco::test::context_t *context);
void long_chains_resolve_on_their_own_stack(pyco::test::context_t *context);
void checking_is_deterministic(pyco::test::context_t *context);
void checker_refusal_is_reported(pyco::test::context_t *context);
