// ir/run_tests.cpp - pyco-script-ir-tests: the IR (plans/003 06): its builder's goldens, its verifier's rules, the
// interpreter, the passes, capabilities, and the limits. Each case's table row is here; the cases themselves are in the
// files cases.h names.

#include "cases.h"

#include <string.h>

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_dump_shows_operations_and_calls", the_dump_shows_operations_and_calls},
    {"the_dump_shows_branches_and_loops", the_dump_shows_branches_and_loops},
    {"the_dump_shows_a_defer_chain", the_dump_shows_a_defer_chain},
    {"the_dump_shows_asserts_and_endless_loops", the_dump_shows_asserts_and_endless_loops},
    {"the_dump_shows_slots_and_their_operations", the_dump_shows_slots_and_their_operations},
    {"structs_run_as_values", structs_run_as_values},
    {"methods_run_as_values", methods_run_as_values},
    {"distinct_types_run_as_values", distinct_types_run_as_values},
    {"conversions_run_to_their_values", conversions_run_to_their_values},
    {"enums_and_matches_run_as_values", enums_and_matches_run_as_values},
    {"payloads_run_as_values", payloads_run_as_values},
    {"optionals_run_as_values", optionals_run_as_values},
    {"checked_functions_run_as_values", checked_functions_run_as_values},
    {"results_run_as_values", results_run_as_values},
    {"the_dump_shows_optionals", the_dump_shows_optionals},
    {"the_verifier_refuses_writes_into_an_optional", the_verifier_refuses_writes_into_an_optional},
    {"strings_run_as_values", strings_run_as_values},
    {"string_methods_and_text_forms_run", string_methods_and_text_forms_run},
    {"arrays_run_as_values", arrays_run_as_values},
    {"compound_writes_through_an_element_keep_04s_order", compound_writes_through_an_element_keep_04s_order},
    {"a_deep_tree_is_written_whole", a_deep_tree_is_written_whole},
    {"a_listed_fixed_constant_of_one_scalar_is_filled", a_listed_fixed_constant_of_one_scalar_is_filled},
    {"maps_run_as_values", maps_run_as_values},
    {"a_map_grows_and_shrinks_through_many_keys", a_map_grows_and_shrinks_through_many_keys},
    {"a_position_naming_no_entry_traps", a_position_naming_no_entry_traps},
    {"a_maps_text_is_dumped_by_its_kind", a_maps_text_is_dumped_by_its_kind},
    {"a_map_written_through_this_builds", a_map_written_through_this_builds},
    {"fixed_arrays_run_to_their_values", fixed_arrays_run_to_their_values},
    {"comparisons_spend_steps_at_every_level", comparisons_spend_steps_at_every_level},
    {"array_methods_run_to_their_values", array_methods_run_to_their_values},
    {"fixed_walks_copy_only_when_written", fixed_walks_copy_only_when_written},
    {"the_verifier_refuses_broken_string_forms", the_verifier_refuses_broken_string_forms},
    {"a_methods_result_is_built_into_its_declaration", a_methods_result_is_built_into_its_declaration},
    {"the_verifier_holds_slots_and_accesses", the_verifier_holds_slots_and_accesses},
    {"the_verifier_refuses_a_struct_result_never_written", the_verifier_refuses_a_struct_result_never_written},
    {"the_verifier_refuses_a_field_copied_before_a_whole_write", the_verifier_refuses_a_field_copied_before_a_whole_write},
    {"the_verifier_refuses_a_struct_ternary_unzeroed", the_verifier_refuses_a_struct_ternary_unzeroed},
    {"a_default_of_zeros_is_a_zero", a_default_of_zeros_is_a_zero},
    {"the_interpreter_runs_what_the_builder_makes", the_interpreter_runs_what_the_builder_makes},
    {"the_limits_count_as_the_source_writes", the_limits_count_as_the_source_writes},
    {"two_runs_are_alike_only_whole", two_runs_are_alike_only_whole},
    {"the_verifier_finds_each_violation", the_verifier_finds_each_violation},
    {"a_transcendental_takes_the_float_types", a_transcendental_takes_the_float_types},
    {"a_refusal_is_no_violation", a_refusal_is_no_violation},
    {"constants_hold_their_leaves_exactly", constants_hold_their_leaves_exactly},
    {"references_name_fields_of_leaves", references_name_fields_of_leaves},
    {"references_name_elements", references_name_elements},
    {"the_verifier_judges_dominance_on_random_graphs", the_verifier_judges_dominance_on_random_graphs},
    {"the_verifier_holds_an_elements_pin", the_verifier_holds_an_elements_pin},
    {"the_verifier_refuses_a_record_from_its_arrays_holder", the_verifier_refuses_a_record_from_its_arrays_holder},
    {"the_verifier_holds_a_span_to_its_rows", the_verifier_holds_a_span_to_its_rows},
    {"the_verifier_holds_a_quaternion_to_its_rows", the_verifier_holds_a_quaternion_to_its_rows},
    {"the_verifier_holds_a_quaternion_to_mix_alone", the_verifier_holds_a_quaternion_to_mix_alone},
    {"the_verifier_holds_a_matrix_function_to_its_places", the_verifier_holds_a_matrix_function_to_its_places},
    {"the_verifier_holds_a_strings_function_to_its_places", the_verifier_holds_a_strings_function_to_its_places},
    {"an_unrecorded_suffix_is_refused", an_unrecorded_suffix_is_refused},
    {"constant_propagation_folds_through_the_evaluator", constant_propagation_folds_through_the_evaluator},
    {"constant_propagation_reads_a_shift_count_as_its_own_type", constant_propagation_reads_a_shift_count_as_its_own_type},
    {"control_flow_simplification_keeps_the_regions", control_flow_simplification_keeps_the_regions},
    {"control_flow_simplification_resolves_chains_of_replacements", control_flow_simplification_resolves_chains_of_replacements},
    {"copy_propagation_replaces_parameters", copy_propagation_replaces_parameters},
    {"copy_propagation_passes_through_a_continue", copy_propagation_passes_through_a_continue},
    {"copy_propagation_meets_what_a_lowered_parameter_gave", copy_propagation_meets_what_a_lowered_parameter_gave},
    {"dead_code_elimination_keeps_every_effect", dead_code_elimination_keeps_every_effect},
    {"the_passes_change_nothing_that_runs", the_passes_change_nothing_that_runs},
    {"the_optimized_dumps_hold", the_optimized_dumps_hold},
    {"optimize_verifies_after_each_pass", optimize_verifies_after_each_pass},
    {"a_refused_pass_leaves_the_function_as_it_was", a_refused_pass_leaves_the_function_as_it_was},
    {"the_table_traps_as_the_evaluator_does", the_table_traps_as_the_evaluator_does},
    {"capabilities_are_read_from_the_ir", capabilities_are_read_from_the_ir},
    {"every_trap_kind_needs_its_capability", every_trap_kind_needs_its_capability},
    {"a_target_lacking_a_capability_is_told_where", a_target_lacking_a_capability_is_told_where},
    {"a_refusal_anywhere_in_the_ir_ends_clean", a_refusal_anywhere_in_the_ir_ends_clean},
    {"verifying_an_else_if_chain_scales_linearly", verifying_an_else_if_chain_scales_linearly, true},
    {"verifying_a_loop_of_breaks_scales_linearly", verifying_a_loop_of_breaks_scales_linearly, true},
    {"verifying_a_constant_of_many_nodes_scales_linearly", verifying_a_constant_of_many_nodes_scales_linearly, true},
    {"verifying_returned_structs_scales_linearly", verifying_returned_structs_scales_linearly, true},
    {"optimizing_an_else_if_chain_scales_linearly", optimizing_an_else_if_chain_scales_linearly, true},
    {"optimizing_a_loop_of_breaks_scales_linearly", optimizing_a_loop_of_breaks_scales_linearly, true},
    {"optimizing_deciding_ifs_scales_linearly", optimizing_deciding_ifs_scales_linearly, true},
    {"building_and_verifying_compared_structs_scales_linearly", building_and_verifying_compared_structs_scales_linearly, true},
    {"functions_past_e9908_are_not_built", functions_past_e9908_are_not_built},
    {"a_limit_beneath_a_run_is_reported_once", a_limit_beneath_a_run_is_reported_once},
    {"builder_stack_at_the_nesting_limit", builder_stack_at_the_nesting_limit},
    {"a_function_builds_alone", a_function_builds_alone},
    {"vectors_run_as_15_says", vectors_run_as_15_says},
    {"a_vectors_text_takes_no_specifier", a_vectors_text_takes_no_specifier},
};

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-unrecorded-suffix") == 0)
    {
        return deliberate_unrecorded_suffix();
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
