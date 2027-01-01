#pragma once
// tests/ir/cases.h - the cases of pyco-script-ir-tests that live outside run_tests.cpp, by the file that holds them.

#include "test/test.h"

#include <pyco-script/src/ir/ir.h>

// ir/dump_tests.cpp: the builder's IR for each construct of M3, as golden dumps (K6).
void the_dump_shows_operations_and_calls(pyco_script::test::context_t *context);
void the_dump_shows_branches_and_loops(pyco_script::test::context_t *context);
void the_dump_shows_a_defer_chain(pyco_script::test::context_t *context);
void the_dump_shows_asserts_and_endless_loops(pyco_script::test::context_t *context);

// ir/structure_tests.cpp: structs' slots as a golden dump, structs run as values, and the verifier's slot rules.
void the_dump_shows_slots_and_their_operations(pyco_script::test::context_t *context);
void structs_run_as_values(pyco_script::test::context_t *context);
void methods_run_as_values(pyco_script::test::context_t *context);
void distinct_types_run_as_values(pyco_script::test::context_t *context);
void enums_and_matches_run_as_values(pyco_script::test::context_t *context);
void payloads_run_as_values(pyco_script::test::context_t *context);
void a_methods_result_is_built_into_its_declaration(pyco_script::test::context_t *context);
void the_verifier_holds_slots_and_accesses(pyco_script::test::context_t *context);
void the_verifier_refuses_a_struct_result_never_written(pyco_script::test::context_t *context);
void the_verifier_refuses_a_field_copied_before_a_whole_write(pyco_script::test::context_t *context);
void the_verifier_takes_a_write_on_every_way(pyco_script::test::context_t *context);
void a_default_of_zeros_is_a_zero(pyco_script::test::context_t *context);

// ir/optional_tests.cpp: optionals and `checked_*` run as values (005/04), and the verifier's whole-write rule.
void optionals_run_as_values(pyco_script::test::context_t *context);
void checked_functions_run_as_values(pyco_script::test::context_t *context);
void results_run_as_values(pyco_script::test::context_t *context);
void the_dump_shows_optionals(pyco_script::test::context_t *context);
void the_verifier_refuses_writes_into_an_optional(pyco_script::test::context_t *context);

// ir/compound_tests.cpp: a compound assignment against its own value, by every type and kind of target (AQ679).
void a_compound_write_reads_its_target_before_its_value(pyco_script::test::context_t *context);
void a_generics_constants_are_its_instances(pyco_script::test::context_t *context);
void a_generics_increment_is_its_instances(pyco_script::test::context_t *context);

// ir/waiting_tests.cpp: constants that wait for a type, by every place that gives one (AQ685).
void what_waits_takes_its_places_type(pyco_script::test::context_t *context);
void a_conversion_reaches_what_waits(pyco_script::test::context_t *context);
void a_literal_takes_its_places_type(pyco_script::test::context_t *context);
void a_literal_is_a_fixed_array_beside_one(pyco_script::test::context_t *context);
void a_literal_converts_to_a_distinct_type(pyco_script::test::context_t *context);

// ir/string_tests.cpp: strings run as values (005/05), every count released.
void strings_run_as_values(pyco_script::test::context_t *context);
void an_append_reads_its_target_before_its_piece(pyco_script::test::context_t *context);
void string_methods_and_text_forms_run(pyco_script::test::context_t *context);
void the_verifier_refuses_broken_string_forms(pyco_script::test::context_t *context);

// ir/conversion_tests.cpp: every conversion of the matrix that compiles, run to its value (AQ176).
void conversions_run_to_their_values(pyco_script::test::context_t *context);
// ir/array_tests.cpp: dynamic arrays run as values (005/06), every count released.
void arrays_run_as_values(pyco_script::test::context_t *context);
void compound_writes_through_an_element_keep_04s_order(pyco_script::test::context_t *context);
void a_deep_tree_is_written_whole(pyco_script::test::context_t *context);
void a_listed_fixed_constant_of_one_scalar_is_filled(pyco_script::test::context_t *context);
void a_listed_arrays_filled_elements_are_filled(pyco_script::test::context_t *context);
void maps_run_as_values(pyco_script::test::context_t *context);
void a_map_grows_and_shrinks_through_many_keys(pyco_script::test::context_t *context);
void a_position_naming_no_entry_traps(pyco_script::test::context_t *context);
void a_maps_text_is_dumped_by_its_kind(pyco_script::test::context_t *context);
void a_map_written_through_this_builds(pyco_script::test::context_t *context);
// 09's forms over a fixed array by element and by how its type is written (005/06-2b-b).
void fixed_arrays_run_to_their_values(pyco_script::test::context_t *context);
void comparisons_spend_steps_at_every_level(pyco_script::test::context_t *context);
void array_methods_run_to_their_values(pyco_script::test::context_t *context);
void fixed_walks_copy_only_when_written(pyco_script::test::context_t *context);
void a_hold_binds_for_writing_what_its_block_writes_beside_it(pyco_script::test::context_t *context);

// ir/interpreter_tests.cpp: the builder's IR run, the host's limits, and two runs compared.
void the_interpreter_runs_what_the_builder_makes(pyco_script::test::context_t *context);
void a_deferred_blocks_own_defers_keep_the_way_out(pyco_script::test::context_t *context);
void the_limits_count_as_the_source_writes(pyco_script::test::context_t *context);
void two_runs_are_alike_only_whole(pyco_script::test::context_t *context);

// ir/verifier_tests.cpp: the verifier's rules, each broken alone, and a refusal told from a violation.
void the_verifier_finds_each_violation(pyco_script::test::context_t *context);
void a_transcendental_takes_the_float_types(pyco_script::test::context_t *context);
void a_refusal_is_no_violation(pyco_script::test::context_t *context);
void constants_hold_their_leaves_exactly(pyco_script::test::context_t *context);
void references_name_fields_of_leaves(pyco_script::test::context_t *context);
void references_name_elements(pyco_script::test::context_t *context);
void the_verifier_judges_dominance_on_random_graphs(pyco_script::test::context_t *context);
void the_verifier_holds_an_elements_pin(pyco_script::test::context_t *context);
void the_verifier_holds_a_calls_references_apart(pyco_script::test::context_t *context);
void the_verifier_holds_an_optionals_value_in_place(pyco_script::test::context_t *context);
void the_verifier_refuses_a_record_from_its_arrays_holder(pyco_script::test::context_t *context);
void the_verifier_holds_a_row_onto_what_it_reads(pyco_script::test::context_t *context);
void a_row_that_gives_a_value_writes_nothing(pyco_script::test::context_t *context);
void a_row_that_gives_a_value_reads_what_is_bound_for_reading(pyco_script::test::context_t *context);
void an_element_converts_for_a_reference(pyco_script::test::context_t *context);
void the_verifier_holds_a_span_to_its_rows(pyco_script::test::context_t *context);
void the_verifier_holds_a_quaternion_to_its_rows(pyco_script::test::context_t *context);
void the_verifier_holds_a_quaternion_to_mix_alone(pyco_script::test::context_t *context);
void the_verifier_holds_a_matrix_function_to_its_places(pyco_script::test::context_t *context);
void the_verifier_holds_a_strings_function_to_its_places(pyco_script::test::context_t *context);
void the_verifier_holds_a_whole_method_to_its_elements(pyco_script::test::context_t *context);
void an_unrecorded_suffix_is_refused(pyco_script::test::context_t *context);
// `--deliberate-unrecorded-suffix` (AQ294): the builder's assert reached; its ctest entry holds it.
int deliberate_unrecorded_suffix(void);

// ir/pass_tests.cpp: each pass's goldens, and runs that end alike at O0 and optimized.
void constant_propagation_folds_through_the_evaluator(pyco_script::test::context_t *context);
void constant_propagation_reads_a_shift_count_as_its_own_type(pyco_script::test::context_t *context);
void control_flow_simplification_keeps_the_regions(pyco_script::test::context_t *context);
void control_flow_simplification_resolves_chains_of_replacements(pyco_script::test::context_t *context);
void copy_propagation_replaces_parameters(pyco_script::test::context_t *context);
void copy_propagation_passes_through_a_continue(pyco_script::test::context_t *context);
void copy_propagation_meets_what_a_lowered_parameter_gave(pyco_script::test::context_t *context);
void dead_code_elimination_keeps_every_effect(pyco_script::test::context_t *context);
void the_passes_change_nothing_that_runs(pyco_script::test::context_t *context);
void the_optimized_dumps_hold(pyco_script::test::context_t *context);
void optimize_verifies_after_each_pass(pyco_script::test::context_t *context);
void a_refused_pass_leaves_the_function_as_it_was(pyco_script::test::context_t *context);
void one_functions_passes_leave_nothing_to_the_next(pyco_script::test::context_t *context);

// ir/forwarding_tests.cpp: which copies forwarding takes out, and what it makes on the one way that needs it.
void forwarding_takes_copies_out(pyco_script::test::context_t *context);
void a_slot_is_made_on_the_way_that_needs_it(pyco_script::test::context_t *context);

// ir/numbering_tests.cpp: what numbering takes away and what it leaves.
void numbering_keeps_the_first_row(pyco_script::test::context_t *context);
void numbering_leaves_the_registers_room(pyco_script::test::context_t *context);
void a_pass_that_changes_nothing_is_passed_over(pyco_script::test::context_t *context);

// ir/table_tests.cpp: the operation table's trap kinds against core's evaluator.
void the_table_traps_as_the_evaluator_does(pyco_script::test::context_t *context);

// ir/capability_tests.cpp: what a program uses, against bytecode and a test-only target.
void capabilities_are_read_from_the_ir(pyco_script::test::context_t *context);
void every_trap_kind_needs_its_capability(pyco_script::test::context_t *context);
void a_target_lacking_a_capability_is_told_where(pyco_script::test::context_t *context);

// ir/refusal_tests.cpp: a refusal at every allocation of the IR's pipeline.
void a_refusal_anywhere_in_the_ir_ends_clean(pyco_script::test::context_t *context);
void a_refusal_in_every_optional_step_ends_clean(pyco_script::test::context_t *context);
void a_refusal_in_every_containers_path_ends_clean(pyco_script::test::context_t *context);
void a_refusal_in_a_whole_programs_passes_ends_clean(pyco_script::test::context_t *context);
void a_step_the_checker_left_unresolved_is_a_fault(pyco_script::test::context_t *context);

// ir/scale_tests.cpp: the verifier's and each pass's time on long inputs.
void verifying_an_else_if_chain_scales_linearly(pyco_script::test::context_t *context);
void verifying_a_loop_of_breaks_scales_linearly(pyco_script::test::context_t *context);
void verifying_a_constant_of_many_nodes_scales_linearly(pyco_script::test::context_t *context);
void verifying_returned_structs_scales_linearly(pyco_script::test::context_t *context);
void optimizing_an_else_if_chain_scales_linearly(pyco_script::test::context_t *context);
void optimizing_a_loop_of_breaks_scales_linearly(pyco_script::test::context_t *context);
void optimizing_deciding_ifs_scales_linearly(pyco_script::test::context_t *context);
void optimizing_many_elements_scales_linearly(pyco_script::test::context_t *context);
void optimizing_a_chain_of_copies_scales_linearly(pyco_script::test::context_t *context);
void optimizing_what_is_repeated_far_away_scales_linearly(pyco_script::test::context_t *context);
void building_and_verifying_compared_structs_scales_linearly(pyco_script::test::context_t *context);
void a_types_text_in_a_program_scales_linearly(pyco_script::test::context_t *context);

// ir/limit_tests.cpp: E9908, the builder's stack, and a function built alone.
void functions_past_e9908_are_not_built(pyco_script::test::context_t *context);
void a_limit_beneath_a_run_is_reported_once(pyco_script::test::context_t *context);
void builder_stack_at_the_nesting_limit(pyco_script::test::context_t *context);
void a_function_builds_alone(pyco_script::test::context_t *context);
// vector_tests.cpp (plans/005-data 08)
void vectors_run_as_15_says(pyco_script::test::context_t *context);
void a_vectors_text_takes_no_specifier(pyco_script::test::context_t *context);

// ir/constant_tests.cpp: constants past the inline bytes: tables of nodes, repeated values and zeros, what is held
// whole by limits a case lowers, and the verifier's rules for their marks and leaves.
void constant_tables_hold_large_elements(pyco_script::test::context_t *context);
void constants_past_the_limits_are_made_by_code(pyco_script::test::context_t *context);
void a_tables_read_costs_the_same_whatever_its_size(pyco_script::test::context_t *context);
void judgements_visit_nodes_within_their_limit(pyco_script::test::context_t *context);
void the_verifier_holds_large_constants(pyco_script::test::context_t *context);
void an_inline_function_is_named_after_what_holds_it(pyco_script::test::context_t *context);
void the_dump_shows_large_constants(pyco_script::test::context_t *context);
void a_types_parts_apart_are_what_it_holds(pyco_script::test::context_t *context);

// forwarding_tests.cpp: an array's struct bound where it stands (plans/008-speed 06 W15).
void a_struct_is_read_where_its_array_stands(pyco_script::test::context_t *context);

// case_tests.cpp: a case's payload bound and made where it lies (plans/008-speed 02 S15, S16).
void a_payload_is_bound_where_its_enum_stands(pyco_script::test::context_t *context);
void a_row_names_the_first_cases_of_an_enum(pyco_script::test::context_t *context);
void the_verifier_holds_a_payloads_binding(pyco_script::test::context_t *context);

// promotion_tests.cpp: a small struct's fields as values (plans/008-speed 02 P).
void a_small_structs_fields_are_values(pyco_script::test::context_t *context);
void a_field_has_a_parameter_where_ways_differ(pyco_script::test::context_t *context);
void a_field_is_what_a_load_gives(pyco_script::test::context_t *context);
void a_constants_field_held_apart_is_found(pyco_script::test::context_t *context);
void promotion_leaves_the_registers_room(pyco_script::test::context_t *context);

// scale_tests.cpp's for promotion.
void optimizing_structs_read_after_all_scales_linearly(pyco_script::test::context_t *context);
void optimizing_a_struct_over_many_ways_scales_linearly(pyco_script::test::context_t *context);
void optimizing_strings_that_one_way_needs_scales_linearly(pyco_script::test::context_t *context);
void optimizing_structs_beside_many_values_scales_linearly(pyco_script::test::context_t *context);
