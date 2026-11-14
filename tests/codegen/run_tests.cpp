// tests/codegen/run_tests.cpp - pyco-script-codegen-tests: codegen (plans/003 07): selection, allocation and emission,
// held to the IR interpreter by the bytecode evaluator, and the limits. Each case's table row is here; the cases
// themselves are in the files cases.h names.

#include "cases.h"

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"every_family_runs_alike_on_bytecode", every_family_runs_alike_on_bytecode},
    {"structs_run_alike_on_bytecode", structs_run_alike_on_bytecode},
    {"nested_defaults_are_held_by_their_nodes", nested_defaults_are_held_by_their_nodes},
    {"nested_constants_run_alike", nested_constants_run_alike},
    {"the_deepest_nodes_copy_whole", the_deepest_nodes_copy_whole},
    {"constants_holding_wide_arrays_are_built_once", constants_holding_wide_arrays_are_built_once},
    {"wide_arrays_run_alike", wide_arrays_run_alike},
    {"empty_strings_and_arrays_are_zero_words", empty_strings_and_arrays_are_zero_words},
    {"fixed_arrays_cost_nothing_by_their_length", fixed_arrays_cost_nothing_by_their_length},
    {"an_empty_wide_array_is_a_program_array", an_empty_wide_array_is_a_program_array},
    {"empty_optionals_are_zero_runs", empty_optionals_are_zero_runs},
    {"literals_and_slices_cost_their_product", literals_and_slices_cost_their_product},
    {"methods_run_alike_on_bytecode", methods_run_alike_on_bytecode},
    {"distinct_types_run_alike_on_bytecode", distinct_types_run_alike_on_bytecode},
    {"enums_and_matches_run_alike_on_bytecode", enums_and_matches_run_alike_on_bytecode},
    {"checked_functions_run_alike_on_bytecode", checked_functions_run_alike_on_bytecode},
    {"optionals_run_alike_on_bytecode", optionals_run_alike_on_bytecode},
    {"results_run_alike_on_bytecode", results_run_alike_on_bytecode},
    {"arrays_run_alike_on_bytecode", arrays_run_alike_on_bytecode},
    {"fixed_arrays_run_alike_on_bytecode", fixed_arrays_run_alike_on_bytecode},
    {"fixed_matrix_runs_alike_on_bytecode", fixed_matrix_runs_alike_on_bytecode},
    {"array_methods_run_alike_on_bytecode", array_methods_run_alike_on_bytecode},
    {"comparisons_charge_their_pairs", comparisons_charge_their_pairs},
    {"constant_indexes_fold_to_offsets", constant_indexes_fold_to_offsets},
    {"a_branch_with_both_edges_to_one_block_runs_alike", a_branch_with_both_edges_to_one_block_runs_alike},
    {"a_bytecode_run_is_alike_only_whole", a_bytecode_run_is_alike_only_whole},
    {"codegen_emits_the_goldens", codegen_emits_the_goldens},
    {"a_host_finds_only_the_root_modules_functions", a_host_finds_only_the_root_modules_functions},
    {"selection_is_the_sampled_row", selection_is_the_sampled_row},
    {"immediates_are_taken_on_the_sides_r2_allows", immediates_are_taken_on_the_sides_r2_allows},
    {"the_check_finds_wrong_code", the_check_finds_wrong_code},
    {"coalescing_leaves_the_moves_a_shape_needs", coalescing_leaves_the_moves_a_shape_needs},
    {"values_live_through_loops_keep_their_registers", values_live_through_loops_keep_their_registers},
    {"constants_are_hoisted_unless_that_passes_r254", constants_are_hoisted_unless_that_passes_r254},
    {"a_hoisted_constant_lives_to_its_loops_end", a_hoisted_constant_lives_to_its_loops_end},
    {"a_hint_past_r127_is_taken_only_when_free", a_hint_past_r127_is_taken_only_when_free},
    {"a_dying_string_is_moved_and_a_living_one_copied", a_dying_string_is_moved_and_a_living_one_copied},
    {"e9909_is_met_at_its_number", e9909_is_met_at_its_number},
    {"e9910_is_met_at_its_number", e9910_is_met_at_its_number},
    {"e9916_is_met_at_its_number", e9916_is_met_at_its_number},
    {"e9917_is_met_at_its_number", e9917_is_met_at_its_number},
    {"a_functions_length_alone_never_meets_e9917", a_functions_length_alone_never_meets_e9917},
    {"a_return_needs_no_register_past_its_values", a_return_needs_no_register_past_its_values},
    {"e9912_and_e9913_are_met_at_small_maxima", e9912_and_e9913_are_met_at_small_maxima},
    {"a_function_left_unbuilt_is_never_generated", a_function_left_unbuilt_is_never_generated},
    {"codegen_stack_at_the_nesting_limit", codegen_stack_at_the_nesting_limit},
    {"a_refusal_anywhere_in_codegen_ends_clean", a_refusal_anywhere_in_codegen_ends_clean},
    {"generating_a_straight_run_scales_linearly", generating_a_straight_run_scales_linearly, true},
    {"generating_an_else_if_chain_scales_linearly", generating_an_else_if_chain_scales_linearly, true},
    {"generating_a_loop_of_breaks_scales_linearly", generating_a_loop_of_breaks_scales_linearly, true},
    {"generating_loops_with_values_live_scales_linearly", generating_loops_with_values_live_scales_linearly, true},
    {"generating_loops_carrying_one_value_scales_linearly", generating_loops_carrying_one_value_scales_linearly, true},
    {"generating_loops_past_the_registers_scales_linearly", generating_loops_past_the_registers_scales_linearly, true},
    {"verifying_a_full_frame_over_many_blocks_scales_linearly", verifying_a_full_frame_over_many_blocks_scales_linearly, true},
    {"generating_struct_temporaries_scales_linearly", generating_struct_temporaries_scales_linearly, true},
    {"generating_structs_live_at_once_scales_linearly", generating_structs_live_at_once_scales_linearly, true},
    {"generating_field_paths_scales_linearly", generating_field_paths_scales_linearly, true},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
