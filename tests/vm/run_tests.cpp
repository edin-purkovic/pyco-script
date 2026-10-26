// tests/vm/run_tests.cpp - pyco-vm-tests: the VM (plans/003 09): its handlers against the table and the evaluator, what
// it checks itself, traps as values, its stacks, and fib(30)'s time. Each case's table row is here; the cases
// themselves are in the files cases.h names. Every codegen case and spec example is held on the VM as well, by
// differential::run_alike, in those suites.

#include "cases.h"

using namespace pyco;

static const test::case_t CASES[] = {
    {"the_vms_codes_are_the_tables", the_vms_codes_are_the_tables},
    {"every_row_runs_as_the_evaluator_runs_it", every_row_runs_as_the_evaluator_runs_it},
    {"calls_and_limits_run_as_the_evaluator_runs_them", calls_and_limits_run_as_the_evaluator_runs_them},
    {"a_zero_budget_is_no_budget", a_zero_budget_is_no_budget},
    {"an_interrupt_stops_the_next_step_or_call", an_interrupt_stops_the_next_step_or_call},
    {"a_trap_keeps_its_call_stack", a_trap_keeps_its_call_stack},
    {"the_stacks_grow_to_the_limit_and_no_further", the_stacks_grow_to_the_limit_and_no_further},
    {"a_refused_frame_traps_out_of_memory", a_refused_frame_traps_out_of_memory},
    {"a_refusal_anywhere_in_the_vm_ends_clean", a_refusal_anywhere_in_the_vm_ends_clean},
    {"debug_builds_poison_a_new_frame", debug_builds_poison_a_new_frame},
    {"the_cpp_stack_is_constant_in_the_depth", the_cpp_stack_is_constant_in_the_depth},
    {"fib_30_is_timed", fib_30_is_timed},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
