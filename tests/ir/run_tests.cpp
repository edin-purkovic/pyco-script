// ir/run_tests.cpp - pyco-ir-tests: the IR (plans/003 06): its builder's goldens, its verifier's rules, the
// interpreter, and the limits. Each case's table row is here; the cases themselves are in the files cases.h names.

#include "cases.h"

using namespace pyco;

static const test::case_t CASES[] = {
    {"the_dump_shows_operations_and_calls", the_dump_shows_operations_and_calls},
    {"the_dump_shows_branches_and_loops", the_dump_shows_branches_and_loops},
    {"the_dump_shows_a_defer_chain", the_dump_shows_a_defer_chain},
    {"the_dump_shows_asserts_and_endless_loops", the_dump_shows_asserts_and_endless_loops},
    {"the_interpreter_runs_what_the_builder_makes", the_interpreter_runs_what_the_builder_makes},
    {"the_limits_count_as_the_source_writes", the_limits_count_as_the_source_writes},
    {"the_verifier_finds_each_violation", the_verifier_finds_each_violation},
    {"the_verifier_judges_dominance_on_random_graphs", the_verifier_judges_dominance_on_random_graphs},
    {"verifying_an_else_if_chain_scales_linearly", verifying_an_else_if_chain_scales_linearly},
    {"verifying_a_loop_of_breaks_scales_linearly", verifying_a_loop_of_breaks_scales_linearly},
    {"functions_past_e9908_are_not_built", functions_past_e9908_are_not_built},
    {"builder_stack_at_the_nesting_limit", builder_stack_at_the_nesting_limit},
    {"a_function_builds_alone", a_function_builds_alone},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
