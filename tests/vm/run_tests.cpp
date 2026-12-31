// tests/vm/run_tests.cpp - pyco-script-vm-tests: the VM (plans/003 09): its handlers against the table and the
// evaluator, what it checks itself, traps as values, its stacks, fib(30)'s time, and the float environment. Each case's
// table row is here; the cases themselves are in the files cases.h names. `--deliberate-<what>` trips one of the debug
// net's asserts on purpose (assert_tests.cpp), which ctest runs under lldb. Every codegen case and spec example is held
// on the VM as well, by differential::run_alike, in those suites.

#include "cases.h"

#include <string.h>

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_vms_codes_are_the_tables", the_vms_codes_are_the_tables},
    {"every_row_runs_as_the_evaluator_runs_it", every_row_runs_as_the_evaluator_runs_it},
    {"struct_programs_run_as_the_evaluator_runs_them", struct_programs_run_as_the_evaluator_runs_them},
    {"function_programs_run_as_the_evaluator_runs_them", function_programs_run_as_the_evaluator_runs_them},
    {"interface_programs_run_as_the_evaluator_runs_them", interface_programs_run_as_the_evaluator_runs_them},
    {"a_released_block_releases_what_it_holds", a_released_block_releases_what_it_holds},
    {"a_count_stops_far_under_its_mark", a_count_stops_far_under_its_mark},
    {"sort_by_programs_run_as_the_evaluator_runs_them", sort_by_programs_run_as_the_evaluator_runs_them},
    {"a_round_over_an_array_begins_at_any_counter", a_round_over_an_array_begins_at_any_counter},
    {"enum_programs_run_as_the_evaluator_runs_them", enum_programs_run_as_the_evaluator_runs_them},
    {"a_payload_is_read_and_made_where_it_lies", a_payload_is_read_and_made_where_it_lies},
    {"a_payloads_enum_is_held_while_it_is_read", a_payloads_enum_is_held_while_it_is_read},
    {"optional_programs_run_as_the_evaluator_runs_them", optional_programs_run_as_the_evaluator_runs_them},
    {"some_from_its_own_value_keeps_it", some_from_its_own_value_keeps_it},
    {"string_programs_run_as_the_evaluator_runs_them", string_programs_run_as_the_evaluator_runs_them},
    {"array_programs_run_as_the_evaluator_runs_them", array_programs_run_as_the_evaluator_runs_them},
    {"a_bound_decides_its_trap_before_a_copy", a_bound_decides_its_trap_before_a_copy},
    {"text_forms_write_as_the_evaluator_writes_them", text_forms_write_as_the_evaluator_writes_them},
    {"a_hosts_types_write_and_run_as_the_evaluator_runs_them", a_hosts_types_write_and_run_as_the_evaluator_runs_them},
    {"a_distinct_types_form_in_a_cycle_of_forms_writes_and_is_held", a_distinct_types_form_in_a_cycle_of_forms_writes_and_is_held},
    {"a_trap_message_is_copied_out_as_the_evaluator_reads_it", a_trap_message_is_copied_out_as_the_evaluator_reads_it},
    {"strings_are_released_at_every_exit", strings_are_released_at_every_exit},
    {"a_string_assigned_to_itself_keeps_it", a_string_assigned_to_itself_keeps_it},
    {"appends_in_a_loop_scale_linearly", appends_in_a_loop_scale_linearly, true},
    {"reserves_of_one_more_scale_linearly", reserves_of_one_more_scale_linearly, true},
    {"strings_functions_scale_linearly", strings_functions_scale_linearly, true},
    {"strings_results_share_their_text", strings_results_share_their_text},
    {"appends_grow_their_room_by_doubling", appends_grow_their_room_by_doubling},
    {"pushes_grow_their_room_by_doubling", pushes_grow_their_room_by_doubling},
    {"inserts_grow_a_maps_block_by_doubling", inserts_grow_a_maps_block_by_doubling},
    {"a_queue_holds_its_level_and_allocates_nothing_more", a_queue_holds_its_level_and_allocates_nothing_more},
    {"a_host_takes_and_gives_every_value_in_every_way", a_host_takes_and_gives_every_value_in_every_way},
    {"what_a_host_breaks_ends_the_entry", what_a_host_breaks_ends_the_entry},
    {"a_host_gives_as_many_results_as_a_call_has", a_host_gives_as_many_results_as_a_call_has},
    {"what_a_host_makes_lasts_as_long_as_its_call", what_a_host_makes_lasts_as_long_as_its_call},
    {"a_hosts_call_grows_with_what_crosses_it", a_hosts_call_grows_with_what_crosses_it, true},
    {"a_refusal_inside_a_hosts_call_ends_clean", a_refusal_inside_a_hosts_call_ends_clean},
    {"a_running_context_answers_its_host", a_running_context_answers_its_host},
    {"the_evaluator_calls_a_host_as_the_vm_does", the_evaluator_calls_a_host_as_the_vm_does},
    {"a_host_that_answers_anything_is_met_alike", a_host_that_answers_anything_is_met_alike},
    {"items_grouped_through_a_binding_grow_their_list_by_doubling", items_grouped_through_a_binding_grow_their_list_by_doubling},
    {"each_map_allocation_refused_ends_out_of_memory", each_map_allocation_refused_ends_out_of_memory},
    {"constants_of_each_nesting_read_with_no_allocation", constants_of_each_nesting_read_with_no_allocation},
    {"a_position_naming_no_entry_traps_alike", a_position_naming_no_entry_traps_alike},
    {"a_constant_map_is_read_in_place", a_constant_map_is_read_in_place},
    {"positions_name_the_vms_entries_alike", positions_name_the_vms_entries_alike},
    {"a_shared_blocks_position_is_its_own_after_a_copy", a_shared_blocks_position_is_its_own_after_a_copy},
    {"a_found_position_is_its_own_after_a_copy", a_found_position_is_its_own_after_a_copy},
    {"a_shared_blocks_value_is_bound_after_a_copy", a_shared_blocks_value_is_bound_after_a_copy},
    {"equal_keys_hash_alike", equal_keys_hash_alike},
    {"a_collided_key_set_spreads_under_another_seed", a_collided_key_set_spreads_under_another_seed},
    {"a_written_constant_map_takes_the_runs_seed", a_written_constant_map_takes_the_runs_seed},
    {"reserves_at_the_bound_run_alike", reserves_at_the_bound_run_alike},
    {"a_run_the_cap_ends_is_told_from_a_difference", a_run_the_cap_ends_is_told_from_a_difference},
    {"a_run_the_work_ends_is_told_from_a_difference", a_run_the_work_ends_is_told_from_a_difference},
    {"each_rows_unpaid_work_is_its_formula", each_rows_unpaid_work_is_its_formula},
    {"every_row_says_what_pays_its_work", every_row_says_what_pays_its_work},
    {"every_row_says_what_it_retains", every_row_says_what_it_retains},
    {"retaining_rows_are_the_irs_copies", retaining_rows_are_the_irs_copies},
    {"an_element_is_written_through_its_reference", an_element_is_written_through_its_reference},
    {"a_targets_parts_come_before_its_values", a_targets_parts_come_before_its_values},
    {"a_step_writes_its_optional_where_it_stands", a_step_writes_its_optional_where_it_stands},
    {"a_spent_count_ends_the_run_at_its_walk", a_spent_count_ends_the_run_at_its_walk},
    {"a_deep_comparison_refused_ends_out_of_memory", a_deep_comparison_refused_ends_out_of_memory},
    {"allowed_element_pairs_verify_and_run_alike", allowed_element_pairs_verify_and_run_alike},
    {"two_places_of_one_array_go_to_one_call_as_11_says", two_places_of_one_array_go_to_one_call_as_11_says},
    {"a_type_that_holds_itself_has_a_text_from_each_type_of_its_cycle", a_type_that_holds_itself_has_a_text_from_each_type_of_its_cycle},
    {"every_method_of_a_container_goes_through_an_optional_step", every_method_of_a_container_goes_through_an_optional_step},
    {"a_containers_step_beside_what_a_program_does", a_containers_step_beside_what_a_program_does},
    {"a_step_reaches_its_optionals_value_in_place", a_step_reaches_its_optionals_value_in_place},
    {"a_steps_write_leaves_the_other_holders", a_steps_write_leaves_the_other_holders},
    {"a_step_that_traps_leaves_what_its_method_did", a_step_that_traps_leaves_what_its_method_did},
    {"a_step_finds_its_place_again_only_after_a_write", a_step_finds_its_place_again_only_after_a_write},
    {"a_row_writes_what_it_reads", a_row_writes_what_it_reads},
    {"a_vectors_row_writes_what_it_reads", a_vectors_row_writes_what_it_reads},
    {"the_value_of_none_traps", the_value_of_none_traps},
    {"a_container_lives_while_an_element_of_it_is_lent", a_container_lives_while_an_element_of_it_is_lent},
    {"a_value_is_what_it_was_where_it_is_written", a_value_is_what_it_was_where_it_is_written},
    {"a_span_gives_what_its_array_gives", a_span_gives_what_its_array_gives},
    {"an_elements_place_is_found_last", an_elements_place_is_found_last},
    {"a_step_names_what_a_plain_selector_names", a_step_names_what_a_plain_selector_names},
    {"a_named_types_own_method_is_found_wherever_it_is_called", a_named_types_own_method_is_found_wherever_it_is_called},
    {"an_empty_optional_string_constant_keeps_its_word_zero", an_empty_optional_string_constant_keeps_its_word_zero},
    {"an_empty_optional_string_in_a_program_array_keeps_its_word_zero", an_empty_optional_string_in_a_program_array_keeps_its_word_zero},
    {"a_counted_slot_reads_zero_at_every_entry", a_counted_slot_reads_zero_at_every_entry},
    {"a_constants_place_is_read_in_place", a_constants_place_is_read_in_place},
    {"a_return_releases_a_slot_whose_first_word_is_zero", a_return_releases_a_slot_whose_first_word_is_zero},
    {"deep_records_compare_as_the_evaluator_compares_them", deep_records_compare_as_the_evaluator_compares_them},
    {"frames_memory_crosses_chunks_and_comes_back", frames_memory_crosses_chunks_and_comes_back},
    {"a_fixed_array_of_none_is_no_counted_slot", a_fixed_array_of_none_is_no_counted_slot},
    {"a_frames_memory_is_open_to_its_last_byte", a_frames_memory_is_open_to_its_last_byte},
    {"narrow_fields_load_as_the_evaluator_loads_them", narrow_fields_load_as_the_evaluator_loads_them},
    {"plain_records_compare_every_byte", plain_records_compare_every_byte},
    {"a_record_copied_over_its_arrays_holder_runs_alike", a_record_copied_over_its_arrays_holder_runs_alike},
    {"field_references_run_as_the_evaluator_runs_them", field_references_run_as_the_evaluator_runs_them},
    {"calls_and_limits_run_as_the_evaluator_runs_them", calls_and_limits_run_as_the_evaluator_runs_them},
    {"a_zero_budget_is_no_budget", a_zero_budget_is_no_budget},
    {"an_interrupt_stops_the_next_step_or_call", an_interrupt_stops_the_next_step_or_call},
    {"an_interrupt_stops_a_comparison_within_a_pair", an_interrupt_stops_a_comparison_within_a_pair},
    {"a_sort_is_charged_before_it_starts", a_sort_is_charged_before_it_starts},
    {"a_trap_keeps_its_call_stack", a_trap_keeps_its_call_stack},
    {"the_stacks_grow_to_the_limit_and_no_further", the_stacks_grow_to_the_limit_and_no_further},
    {"no_frame_lies_across_a_pages_end", no_frame_lies_across_a_pages_end},
    {"a_refused_frame_traps_out_of_memory", a_refused_frame_traps_out_of_memory},
    {"a_refusal_anywhere_in_the_vm_ends_clean", a_refusal_anywhere_in_the_vm_ends_clean},
    {"every_allocating_row_is_refused_at_its_row", every_allocating_row_is_refused_at_its_row},
    {"debug_builds_poison_a_new_frame", debug_builds_poison_a_new_frame},
    {"the_cpp_stack_is_constant_in_the_depth", the_cpp_stack_is_constant_in_the_depth},
    {"a_deep_trees_walks_take_a_stack_constant_in_its_depth", a_deep_trees_walks_take_a_stack_constant_in_its_depth},
    {"fib_30_is_timed", fib_30_is_timed},
    {"an_entry_is_timed", an_entry_is_timed},
    {"entries_run_in_pycos_float_environment", entries_run_in_pycos_float_environment},
    {"a_float64_past_float32s_range_narrows_to_an_infinity", a_float64_past_float32s_range_narrows_to_an_infinity},
    {"step_costs_are_measured_when_asked", step_costs_are_measured_when_asked},
    {"a_struct_keys_bytes_are_its_parts", a_struct_keys_bytes_are_its_parts},
    {"a_lone_counted_value_owes_its_count", a_lone_counted_value_owes_its_count},
    {"elements_charged_by_their_number_owe_no_count", elements_charged_by_their_number_owe_no_count},
    {"a_row_over_a_whole_array_is_charged_its_elements", a_row_over_a_whole_array_is_charged_its_elements},
    {"a_run_holds_at_most_twice_what_it_counts", a_run_holds_at_most_twice_what_it_counts},
    {"a_block_counts_what_its_layout_says", a_block_counts_what_its_layout_says},
    {"a_lookup_among_keys_of_one_place_is_charged_its_probes", a_lookup_among_keys_of_one_place_is_charged_its_probes},
    {"a_walk_past_dead_entries_is_charged_them", a_walk_past_dead_entries_is_charged_them},
    {"a_compactions_placements_are_charged_their_probes", a_compactions_placements_are_charged_their_probes},
    {"a_growths_placements_are_charged_their_probes", a_growths_placements_are_charged_their_probes},
    {"a_reversal_in_place_is_charged_its_swapped_bytes", a_reversal_in_place_is_charged_its_swapped_bytes},
    {"every_arrival_counts_its_stretch", every_arrival_counts_its_stretch},
    {"a_stretch_is_counted_where_it_is_entered", a_stretch_is_counted_where_it_is_entered},
    {"a_run_counts_the_same_again", a_run_counts_the_same_again},
    {"a_block_made_is_charged_where_the_count_is_held", a_block_made_is_charged_where_the_count_is_held},
    {"a_rows_own_trap_stands_over_its_blocks_made", a_rows_own_trap_stands_over_its_blocks_made},
    {"reads_far_apart_are_told_by_their_pages", reads_far_apart_are_told_by_their_pages},
};

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-past-a-frame") == 0)
    {
        return deliberate_past_a_frame();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-past-a-constants-place") == 0)
    {
        return deliberate_past_a_constants_place();
    }
    const char *deliberate = "--deliberate-";
    if (argument_count == 2 && strncmp(arguments[1], deliberate, strlen(deliberate)) == 0)
    {
        return deliberate_vm_assert(arguments[1] + strlen(deliberate));
    }
    // `--step-costs`: step_costs_are_measured_when_asked measures each engine's worst cost of a step; the rest left to
    // the framework.
    const char *passed[64] = {};
    int32_t count = 0;
    for (int32_t index = 0; index < argument_count && count < 63; index++)
    {
        if (index > 0 && strcmp(arguments[index], "--step-costs") == 0)
        {
            step_costs_asked = true;
        }
        else
        {
            passed[count++] = arguments[index];
        }
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), count, passed);
}
