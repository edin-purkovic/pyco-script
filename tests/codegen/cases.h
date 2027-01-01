#pragma once
// tests/codegen/cases.h - the cases of pyco-script-codegen-tests that live outside run_tests.cpp, by the file that
// holds them.

#include "test/test.h"

#include <pyco-script/src/codegen/codegen.h>

// codegen/differential_tests.cpp: programs run on bytecode and on the IR, at O0 and optimized, alike, and the rule.
void every_family_runs_alike_on_bytecode(pyco_script::test::context_t *context);
void structs_run_alike_on_bytecode(pyco_script::test::context_t *context);
// constant_tests.cpp: a struct constant held by its nodes (plans/005-data 06 R36, AQ179).
void nested_defaults_are_held_by_their_nodes(pyco_script::test::context_t *context);
void nested_constants_run_alike(pyco_script::test::context_t *context);
void the_deepest_nodes_copy_whole(pyco_script::test::context_t *context);
void constants_holding_wide_arrays_are_built_once(pyco_script::test::context_t *context);
void wide_arrays_run_alike(pyco_script::test::context_t *context);
void large_constants_run_alike(pyco_script::test::context_t *context);
void whole_constants_count_at_both_levels(pyco_script::test::context_t *context);
void a_programs_bound_holds_parts_of_no_scalar(pyco_script::test::context_t *context);
void a_constant_the_optimizer_drops_counts_at_both_levels(pyco_script::test::context_t *context);
void empty_strings_and_arrays_are_zero_words(pyco_script::test::context_t *context);
void fixed_arrays_cost_nothing_by_their_length(pyco_script::test::context_t *context);
void an_empty_wide_array_is_a_program_array(pyco_script::test::context_t *context);
void empty_optionals_are_zero_runs(pyco_script::test::context_t *context);
void literals_and_slices_cost_their_product(pyco_script::test::context_t *context);
void methods_run_alike_on_bytecode(pyco_script::test::context_t *context);
void distinct_types_run_alike_on_bytecode(pyco_script::test::context_t *context);
void types_holding_arrays_of_themselves_run_alike(pyco_script::test::context_t *context);
// vector_tests.cpp (plans/005-data 08)
void vector_programs_run_alike(pyco_script::test::context_t *context);
void a_math_literals_live_components_leave_the_identity(pyco_script::test::context_t *context);
// math_tests.cpp: 21's `math` on bytecode (plans/005-data 09 R6, R17, AQ306, AQ307).
void math_programs_run_alike(pyco_script::test::context_t *context);
// strings_tests.cpp: 22's numbers from text through the language on every engine (plans/005-data 10 R6, R7, R8).
void parsed_numbers_round_trip_on_every_engine(pyco_script::test::context_t *context);
void the_parsers_hold_22s_tables_on_every_engine(pyco_script::test::context_t *context);
// dispatch_tests.cpp: the rows the coverage run's fuzzes may miss, each named and dispatched (AQ330, 005-data 10-2).
void the_rows_the_fuzzes_miss_are_dispatched(pyco_script::test::context_t *context);
void a_constant_splat_costs_no_row(pyco_script::test::context_t *context);
void vector_constants_read_in_place_run_alike(pyco_script::test::context_t *context);
void constructions_read_through_a_selector_run_alike(pyco_script::test::context_t *context);
void compound_writes_through_an_element_run_alike(pyco_script::test::context_t *context);
void dropped_values_that_do_nothing_are_not_built(pyco_script::test::context_t *context);
void deep_trees_run_alike(pyco_script::test::context_t *context);
void text_forms_of_many_fields_of_one_type_run_alike(pyco_script::test::context_t *context);
void sources_meeting_their_destination_by_any_road_run_alike(pyco_script::test::context_t *context);
void enums_and_matches_run_alike_on_bytecode(pyco_script::test::context_t *context);
void checked_functions_run_alike_on_bytecode(pyco_script::test::context_t *context);
void conversions_of_every_edge_run_alike_on_bytecode(pyco_script::test::context_t *context);
void optionals_run_alike_on_bytecode(pyco_script::test::context_t *context);
void results_run_alike_on_bytecode(pyco_script::test::context_t *context);
void arrays_run_alike_on_bytecode(pyco_script::test::context_t *context);
void a_types_one_use_declares_it(pyco_script::test::context_t *context);
void fixed_arrays_run_alike_on_bytecode(pyco_script::test::context_t *context);
void fixed_matrix_runs_alike_on_bytecode(pyco_script::test::context_t *context);
void array_methods_run_alike_on_bytecode(pyco_script::test::context_t *context);
void maps_run_alike_on_bytecode(pyco_script::test::context_t *context);
void targets_with_bindings_run_alike(pyco_script::test::context_t *context);
void a_type_holding_a_map_of_itself_runs_alike(pyco_script::test::context_t *context);
void map_reference_loops_run_alike(pyco_script::test::context_t *context);
void map_slots_read_out_keep_their_zeros_run_alike(pyco_script::test::context_t *context);
void map_reference_bindings_run_alike(pyco_script::test::context_t *context);
void maps_written_through_this_run_alike(pyco_script::test::context_t *context);
void comparisons_charge_their_pairs(pyco_script::test::context_t *context);
void constant_indexes_fold_to_offsets(pyco_script::test::context_t *context);
void a_branch_with_both_edges_to_one_block_runs_alike(pyco_script::test::context_t *context);
void a_bytecode_run_is_alike_only_whole(pyco_script::test::context_t *context);

// codegen/golden_tests.cpp: the disassembly of each program at O0 and optimized, and the names a host finds.
void codegen_emits_the_goldens(pyco_script::test::context_t *context);
void a_host_finds_only_the_root_modules_functions(pyco_script::test::context_t *context);

// codegen/selection_tests.cpp: the lookup against the table's sampled rows, and `add`'s and `subtract`'s immediates.
void selection_is_the_sampled_row(pyco_script::test::context_t *context);
void immediates_are_taken_on_the_sides_r2_allows(pyco_script::test::context_t *context);

// codegen/limit_tests.cpp: the limits codegen meets, each at its number.
void e9909_is_met_at_its_number(pyco_script::test::context_t *context);
void e9910_is_met_at_its_number(pyco_script::test::context_t *context);
void e9916_is_met_at_its_number(pyco_script::test::context_t *context);
void e9916_counts_made_constants_alike(pyco_script::test::context_t *context);
void e9917_is_met_at_its_number(pyco_script::test::context_t *context);
void e9917_counts_every_place_a_reference_reaches(pyco_script::test::context_t *context);
void a_functions_length_alone_never_meets_e9917(pyco_script::test::context_t *context);
void a_return_needs_no_register_past_its_values(pyco_script::test::context_t *context);
void e9912_and_e9913_are_met_at_small_maxima(pyco_script::test::context_t *context);
void a_function_left_unbuilt_is_never_generated(pyco_script::test::context_t *context);
void a_text_type_waiting_on_itself_is_a_fault(pyco_script::test::context_t *context);
void codegen_stack_at_the_nesting_limit(pyco_script::test::context_t *context);

// codegen/allocation_tests.cpp: coalescing, values live through loops, hoisting, and hints past r127.
void coalescing_leaves_the_moves_a_shape_needs(pyco_script::test::context_t *context);
void a_literal_writes_its_default_only_for_what_it_leaves_out(pyco_script::test::context_t *context);
void entry_zeros_stand_in_for_zero_rows(pyco_script::test::context_t *context);
void a_slot_is_let_go_of_where_its_value_ends(pyco_script::test::context_t *context);
void a_value_is_kept_only_from_a_write_of_its_own(pyco_script::test::context_t *context);
void slots_read_on_one_of_many_ways_scale_linearly(pyco_script::test::context_t *context);
void calls_beside_many_slots_scale_linearly(pyco_script::test::context_t *context);
void constants_are_read_in_place(pyco_script::test::context_t *context);
void every_operation_has_a_slot_effect(pyco_script::test::context_t *context);
void values_live_through_loops_keep_their_registers(pyco_script::test::context_t *context);
void constants_are_hoisted_unless_that_passes_r254(pyco_script::test::context_t *context);
void a_place_that_a_row_names_twice_has_one_reference(pyco_script::test::context_t *context);
void addresses_are_hoisted_unless_that_passes_r254(pyco_script::test::context_t *context);
void a_loops_header_is_written_again_where_it_may_be(pyco_script::test::context_t *context);
void headers_written_again_pass_no_limit(pyco_script::test::context_t *context);
void a_rounds_step_is_not_loaded(pyco_script::test::context_t *context);
void a_loops_round_is_one_row_where_it_counts_by_one(pyco_script::test::context_t *context);
void a_round_is_told_by_how_its_loop_counts(pyco_script::test::context_t *context);
void calls_take_what_stands_in_their_windows(pyco_script::test::context_t *context);
void moves_in_deep_loops_cost_no_less(pyco_script::test::context_t *context);
void a_window_known_first_backs_off(pyco_script::test::context_t *context);
void a_round_passes_what_stands_before_an_inner_loop(pyco_script::test::context_t *context);
void a_constants_part_is_made_from_its_place(pyco_script::test::context_t *context);
void a_way_back_spares_an_elements_place(pyco_script::test::context_t *context);
void a_hoisted_constant_lives_to_its_loops_end(pyco_script::test::context_t *context);
void a_hint_past_r127_is_taken_only_when_free(pyco_script::test::context_t *context);
void a_dying_string_is_moved_and_a_living_one_copied(pyco_script::test::context_t *context);
void a_read_through_an_element_takes_its_part(pyco_script::test::context_t *context);
void a_maps_key_is_copied_where_the_value_may_write_it(pyco_script::test::context_t *context);

// codegen/refusal_tests.cpp: a refusal at every allocation of codegen.
void a_refusal_anywhere_in_codegen_ends_clean(pyco_script::test::context_t *context);

// codegen/scale_tests.cpp: long inputs, each generated in time linear in it.
void generating_a_straight_run_scales_linearly(pyco_script::test::context_t *context);
void generating_an_else_if_chain_scales_linearly(pyco_script::test::context_t *context);
void generating_a_loop_of_breaks_scales_linearly(pyco_script::test::context_t *context);
void generating_loops_with_values_live_scales_linearly(pyco_script::test::context_t *context);
void generating_loops_carrying_one_value_scales_linearly(pyco_script::test::context_t *context);
void generating_loops_that_turn_many_values_scales_linearly(pyco_script::test::context_t *context);
void generating_loops_past_the_registers_scales_linearly(pyco_script::test::context_t *context);
void verifying_a_full_frame_over_many_blocks_scales_linearly(pyco_script::test::context_t *context);
void generating_struct_temporaries_scales_linearly(pyco_script::test::context_t *context);
void generating_structs_live_at_once_scales_linearly(pyco_script::test::context_t *context);
void generating_field_paths_scales_linearly(pyco_script::test::context_t *context);
void tables_held_whole_scale_linearly(pyco_script::test::context_t *context);
void constants_of_no_scalar_scale_linearly(pyco_script::test::context_t *context);

// codegen/check_tests.cpp: R5's structural check against wrong code.
void the_check_finds_wrong_code(pyco_script::test::context_t *context);

// codegen/function_value_tests.cpp: function values below the checker (plans/006-abstraction 01 R14, AQ381).
void function_values_lower_from_the_ir_as_they_run_there(pyco_script::test::context_t *context);
void function_values_meet_the_limits_at_their_numbers(pyco_script::test::context_t *context);
void the_ir_verifier_holds_the_captures_read_only(pyco_script::test::context_t *context);
void a_write_back_through_a_function_value_runs_alike(pyco_script::test::context_t *context);
void a_trap_inside_a_called_value_releases_its_frames(pyco_script::test::context_t *context);
void function_values_from_source_run_alike(pyco_script::test::context_t *context);
void another_modules_function_is_a_value(pyco_script::test::context_t *context);
void another_modules_types_convert(pyco_script::test::context_t *context);
void a_value_in_parentheses_is_the_value_it_holds(pyco_script::test::context_t *context);

// codegen/interface_tests.cpp: interface values below the checker (plans/006-abstraction 02 R1 to R6, R12).
void interface_values_lower_from_the_ir_as_they_run_there(pyco_script::test::context_t *context);
// host_tests.cpp (plans/007-boundary 02)
void a_hosts_calls_lower_from_the_ir_as_they_run_there(pyco_script::test::context_t *context);
void entries_inside_a_hosts_calls_run_there_alike(pyco_script::test::context_t *context);
void a_hosts_functions_stand_where_a_scripts_do(pyco_script::test::context_t *context);
void a_hosts_typed_functions_stand_where_a_scripts_do(pyco_script::test::context_t *context);
void a_function_given_to_the_host_does_what_one_given_to_a_script_does(pyco_script::test::context_t *context);
void an_event_is_told_as_a_functions_call_is(pyco_script::test::context_t *context);
void a_hosts_result_stands_apart_from_its_arguments(pyco_script::test::context_t *context);
void a_property_is_written_as_a_field_is(pyco_script::test::context_t *context);
void a_hosts_methods_stand_behind_an_interface(pyco_script::test::context_t *context);
void a_hosts_names_are_reached_in_every_way(pyco_script::test::context_t *context);
void a_hosts_method_is_called_on_what_a_scripts_is(pyco_script::test::context_t *context);
void a_host_call_goes_only_where_its_effect_lets_it(pyco_script::test::context_t *context);
void a_function_is_one_value_by_every_name(pyco_script::test::context_t *context);
void an_empty_interface_value_traps_at_its_call(pyco_script::test::context_t *context);
void the_ir_verifier_holds_interface_values(pyco_script::test::context_t *context);
void the_ir_verifier_holds_the_equality_marks(pyco_script::test::context_t *context);
void interface_values_from_source_run_alike(pyco_script::test::context_t *context);
void interface_holders_run_alike(pyco_script::test::context_t *context);
void interface_values_give_their_held_types_methods(pyco_script::test::context_t *context);
void constants_hold_absent_interfaces(pyco_script::test::context_t *context);
void built_in_types_satisfy_by_their_methods(pyco_script::test::context_t *context);
void the_ir_verifier_compares_no_value_holding_an_interface(pyco_script::test::context_t *context);
void a_payload_is_of_the_enum_that_stands_there_now(pyco_script::test::context_t *context);

// generic_tests.cpp (14, plans/006-abstraction 03)
void generic_functions_run_alike(pyco_script::test::context_t *context);
void the_constraint_table_holds_at_every_admitted_type(pyco_script::test::context_t *context);
void what_an_instance_leaves_to_run_traps(pyco_script::test::context_t *context);
void generic_types_run_alike(pyco_script::test::context_t *context);
void an_instance_compiles_as_its_twin(pyco_script::test::context_t *context);

// inlining_tests.cpp: small functions taken into their callers (plans/008-speed 03 I).
void inlined_calls_are_counted_together(pyco_script::test::context_t *context);
void a_round_over_an_array_takes_its_next_element(pyco_script::test::context_t *context);
void a_conversion_that_cant_fail_is_no_instruction(pyco_script::test::context_t *context);
void a_value_read_as_both_its_types_has_one_register(pyco_script::test::context_t *context);
void three_hundred_elements_are_held_at_once(pyco_script::test::context_t *context);
void a_place_at_a_structs_start_is_made_by_no_row(pyco_script::test::context_t *context);
void records_of_every_size_are_copied_whole(pyco_script::test::context_t *context);
void a_round_spends_the_steps_of_the_calls_after_it(pyco_script::test::context_t *context);
void a_function_past_a_limit_takes_the_fullest_form_that_fits(pyco_script::test::context_t *context);
void slots_that_ways_write_are_a_callers_share(pyco_script::test::context_t *context);

// whole_array_tests.cpp (plans/008-speed 06 V7)
void whole_array_methods_do_what_their_loops_do(pyco_script::test::context_t *context);
void narrow_elements_store_their_bytes_alone(pyco_script::test::context_t *context);
void a_floats_bounds_run_alike_beside_arithmetic(pyco_script::test::context_t *context);
