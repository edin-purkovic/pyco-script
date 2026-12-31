#pragma once
// semantic/cases.h - the cases of pyco-script-semantic-tests that live outside run_tests.cpp, which lists every case in
// its table.

#include "test/test.h"

#include <pyco-script/src/semantic/semantic.h>

// semantic/checker_tests.cpp: the checker on programs of its own: each module-level diagnostic at its place with its
// fix, constants folded to 03's values, cycles, untyped floats in each type, `unsupported` and its first feature, the
// dump, modules of several files, the resolution's own stack, and refusal. The examples of docs/language are the spec
// suite's (tests/spec/), which checks them from 003-04-2.
void constants_fold_to_03s_values(pyco_script::test::context_t *context);
void module_level_diagnostics_stand_where_they_must(pyco_script::test::context_t *context);
void diagnostics_carry_their_fixes(pyco_script::test::context_t *context);
void cycles_are_one_report_per_component(pyco_script::test::context_t *context);
void untyped_floats_are_computed_in_each_type(pyco_script::test::context_t *context);
void unsupported_names_the_first_feature_met(pyco_script::test::context_t *context);
void unsupported_compilations_report_what_they_check(pyco_script::test::context_t *context);
void definitions_are_order_independent_across_files(pyco_script::test::context_t *context);
void signatures_resolve_with_their_modes(pyco_script::test::context_t *context);
void the_dump_shows_the_model(pyco_script::test::context_t *context);
void long_chains_resolve_on_their_own_stack(pyco_script::test::context_t *context);
void checking_is_deterministic(pyco_script::test::context_t *context);
void checker_refusal_is_reported(pyco_script::test::context_t *context);

// semantic/module_tests.cpp: programs of several modules, found by the standard resolver over a source in memory: 17's
// rules for paths and the import graph, file scopes, exports and qualified names, the modules M3 does not have, the
// required entry point (K5), and what needs every use: unused imports, E0202's note and renames across modules.
void resolver_finds_modules_by_17s_rules(pyco_script::test::context_t *context);
void files_are_registered_in_their_program_modules(pyco_script::test::context_t *context);
void paths_that_name_nothing_are_reported(pyco_script::test::context_t *context);
void import_cycles_are_one_report_per_component(pyco_script::test::context_t *context);
void imports_follow_the_shadowing_ban(pyco_script::test::context_t *context);
void exports_are_checked_where_they_are_reached(pyco_script::test::context_t *context);
void repeated_imports_bind_their_names(pyco_script::test::context_t *context);
void repeated_imports_are_fixed_as_17_says(pyco_script::test::context_t *context);
void imports_reach_constants_across_modules(pyco_script::test::context_t *context);
void unsupported_modules_end_the_compilation(pyco_script::test::context_t *context);
void the_required_entry_point_is_checked(pyco_script::test::context_t *context);
void the_model_names_its_entry(pyco_script::test::context_t *context);
void the_dump_shows_imports(pyco_script::test::context_t *context);
void a_name_bound_once_records_the_first_import(pyco_script::test::context_t *context);
void unused_imports_are_removed(pyco_script::test::context_t *context);
void undefined_names_note_a_directorys_other_files(pyco_script::test::context_t *context);
void siblings_are_read_only_for_a_note(pyco_script::test::context_t *context);
void renames_reach_other_modules(pyco_script::test::context_t *context);
void long_import_chains_resolve_on_their_own_stack(pyco_script::test::context_t *context);
void resolver_refusal_is_reported(pyco_script::test::context_t *context);
void checker_stack_at_the_nesting_limit(pyco_script::test::context_t *context);
void nested_checks_share_the_nesting_limit(pyco_script::test::context_t *context);

// body_tests.cpp: function bodies (plans/003 05): their statements, scopes, calls, fixes and what M3 lacks in them,
// their flow, the warnings, renames and scalars' default values.
void bodies_report_each_statements_mistakes(pyco_script::test::context_t *context);
void forms_of_other_languages_note_what_to_write(pyco_script::test::context_t *context);
void bodies_resolve_names_in_their_scopes(pyco_script::test::context_t *context);
void calls_follow_their_signatures(pyco_script::test::context_t *context);
void body_fixes_say_what_was_meant(pyco_script::test::context_t *context);
void bodies_go_on_past_what_m3_lacks(pyco_script::test::context_t *context);
void local_constants_fold_and_untyped_floats_wait_for_every_use(pyco_script::test::context_t *context);
void long_bodies_cost_no_stack(pyco_script::test::context_t *context);
void the_dump_shows_a_body(pyco_script::test::context_t *context);
void the_model_holds_every_value_the_ir_builder_reads(pyco_script::test::context_t *context);
void flow_follows_04s_and_05s_rules(pyco_script::test::context_t *context);
void warnings_follow_02_04_05_17(pyco_script::test::context_t *context);
void renames_reach_every_use(pyco_script::test::context_t *context);
void no_fix_writes_a_name_with_an_invalid_byte(pyco_script::test::context_t *context);
void scalar_default_values_are_constants(pyco_script::test::context_t *context);
void an_operator_after_a_dropped_prefix_is_read_as_written(pyco_script::test::context_t *context);
// struct_tests.cpp: structs (plans/005-data 01): definitions and containment, literals and fields, writes through
// fields, defaults and constants together, field paths in exclusivity, the public face of exported structs.
void struct_definitions_are_checked(pyco_script::test::context_t *context);
void struct_literals_and_fields_are_checked(pyco_script::test::context_t *context);
void fields_are_written_to_any_depth(pyco_script::test::context_t *context);
void defaults_and_constants_resolve_together(pyco_script::test::context_t *context);
void exclusivity_holds_for_field_paths(pyco_script::test::context_t *context);
void fields_are_written_not_read(pyco_script::test::context_t *context);
void public_faces_hold_exported_structs(pyco_script::test::context_t *context);
void a_public_face_names_no_private_type(pyco_script::test::context_t *context);
void struct_limits_are_reported(pyco_script::test::context_t *context);
void zero_and_default_values_are_shared(pyco_script::test::context_t *context);
// method_tests.cpp: methods (plans/005-data 02, R1-R3, R8, R13): definitions and their names, `this`, receivers and
// members, a receiver's exclusivity, a method's warnings.
void method_definitions_are_checked(pyco_script::test::context_t *context);
void this_is_checked_where_it_stands(pyco_script::test::context_t *context);
void receivers_and_members_are_checked(pyco_script::test::context_t *context);
void receivers_are_exclusive(pyco_script::test::context_t *context);
void method_warnings_follow_r8(pyco_script::test::context_t *context);
void a_mutable_receiver_is_written(pyco_script::test::context_t *context);
// type_definition_tests.cpp: aliases and distinct types (plans/005-data 02, R4, R4a, R5, R8).
void aliases_are_their_targets(pyco_script::test::context_t *context);
void distinct_types_are_their_own(pyco_script::test::context_t *context);
// enum_tests.cpp: enums without payloads, `match` and `is` (plans/005-data 03, R1, R3-R8, R13, R14).
void enums_are_their_cases(pyco_script::test::context_t *context);
void enums_convert_and_compare(pyco_script::test::context_t *context);
void enums_have_methods_and_names(pyco_script::test::context_t *context);
void matches_cover_their_subjects(pyco_script::test::context_t *context);
void alternatives_join_patterns(pyco_script::test::context_t *context);
void matches_claim_their_arms_flow(pyco_script::test::context_t *context);
void is_tests_one_pattern(pyco_script::test::context_t *context);
void payloads_are_checked(pyco_script::test::context_t *context);
// optional_tests.cpp: optionals and results (plans/005-data 04, R1-R4, R6-R8, R11, R13).
void optionals_are_types_of_their_own(pyco_script::test::context_t *context);
void optionals_compare_and_need_their_values(pyco_script::test::context_t *context);
void optionals_give_their_values(pyco_script::test::context_t *context);
void a_none_in_a_place_in_error_is_quiet(pyco_script::test::context_t *context);
void an_optionals_constant_dumps(pyco_script::test::context_t *context);
void results_are_types_of_their_own(pyco_script::test::context_t *context);
void results_give_their_values(pyco_script::test::context_t *context);

// string_tests.cpp: strings (plans/005-data 05, R1, R9; 05-1), interpolation and the text form (R7, R25, R26; 05-2).
void strings_are_values_of_their_own(pyco_script::test::context_t *context);
void strings_give_their_bytes_and_characters(pyco_script::test::context_t *context);
void joined_strings_stay_below_their_limit(pyco_script::test::context_t *context);
void interpolations_check_their_parts(pyco_script::test::context_t *context);
void interpolations_fold_to_text_forms(pyco_script::test::context_t *context);
void text_forms_are_held_to_their_limit(pyco_script::test::context_t *context);
// array_tests.cpp: dynamic arrays (plans/005-data 06, 06-1).
void array_literals_take_one_element_type(pyco_script::test::context_t *context);
void array_methods_hold_their_rules(pyco_script::test::context_t *context);
void array_elements_and_slices_are_checked(pyco_script::test::context_t *context);
void array_methods_and_loops_are_checked(pyco_script::test::context_t *context);
void arrays_are_fields_of_structs(pyco_script::test::context_t *context);
void types_may_hold_arrays_of_themselves(pyco_script::test::context_t *context);
void fixed_arrays_are_checked(pyco_script::test::context_t *context);
void cycles_through_composed_types_are_e0210(pyco_script::test::context_t *context);
void fixed_lengths_resolve_across_modules_and_chains(pyco_script::test::context_t *context);
void alias_roads_count_at_their_depth(pyco_script::test::context_t *context);
void values_without_elements_are_e0914(pyco_script::test::context_t *context);
void folds_are_held_to_compile_time_limits(pyco_script::test::context_t *context);
// map_tests.cpp: maps (plans/005-data 07, 07-1).
void map_literals_take_their_types(pyco_script::test::context_t *context);
void map_keys_are_hashable_and_written_once(pyco_script::test::context_t *context);
void map_values_are_read_and_written(pyco_script::test::context_t *context);
void map_methods_loops_and_equality_are_checked(pyco_script::test::context_t *context);
void map_reference_bindings_are_checked(pyco_script::test::context_t *context);
void span_types_are_parameters_alone(pyco_script::test::context_t *context);
void spans_bind_and_never_escape(pyco_script::test::context_t *context);
void spans_are_read_and_written_as_arrays(pyco_script::test::context_t *context);
void a_part_of_a_span_is_an_argument_alone(pyco_script::test::context_t *context);
void a_span_in_parentheses_escapes(pyco_script::test::context_t *context);
void an_index_that_reads_a_span_writes_none_of_it(pyco_script::test::context_t *context);
void span_loops_and_parts_hold_their_paths(pyco_script::test::context_t *context);
void map_constants_fold(pyco_script::test::context_t *context);
// vector_tests.cpp: the vectors in the checker (15, plans/005-data 08-1).
void vectors_are_made_by_one_rule(pyco_script::test::context_t *context);
void vector_components_and_swizzles_are_read(pyco_script::test::context_t *context);
void vector_operators_are_the_tables(pyco_script::test::context_t *context);
void vector_functions_and_keys(pyco_script::test::context_t *context);
void vector_components_and_swizzles_are_written(pyco_script::test::context_t *context);
void vector_literals_defaults_and_constants(pyco_script::test::context_t *context);
void vector_optionals_compile_whole(pyco_script::test::context_t *context);
void a_bit_cast_of_no_scalar_is_e0318(pyco_script::test::context_t *context);
void quaternions_and_matrices_check_as_15_says(pyco_script::test::context_t *context);
// math_tests.cpp: 21's `math` module in the checker (plans/005-data 09 Q1, Q2, R11 to R14).
void the_math_module_is_reached_by_its_imports(pyco_script::test::context_t *context);
void the_math_functions_take_their_shapes(pyco_script::test::context_t *context);
void math_calls_run_in_a_default(pyco_script::test::context_t *context);

// strings_module_tests.cpp: 22's `strings` module in the checker (plans/005-data 10 R2, R3).
void the_strings_module_is_reached_by_its_imports(pyco_script::test::context_t *context);
void the_strings_functions_take_their_signatures(pyco_script::test::context_t *context);
void the_strings_type_arguments_take_their_forms(pyco_script::test::context_t *context);
void strings_calls_run_in_a_default(pyco_script::test::context_t *context);
// function_value_tests.cpp: 12's function values in the checker (plans/006-abstraction 01).
void function_types_stand_only_as_parameters(pyco_script::test::context_t *context);
void function_values_never_escape(pyco_script::test::context_t *context);
void captures_are_copies_read_only(pyco_script::test::context_t *context);
void a_function_parameter_is_passed_by_value(pyco_script::test::context_t *context);
void a_capture_reads_its_variable_where_it_is_made(pyco_script::test::context_t *context);
void built_ins_take_their_form_from_the_type(pyco_script::test::context_t *context);
// interface_tests.cpp: 13's interfaces in the checker (plans/006-abstraction 02).
void interface_definitions_are_checked(pyco_script::test::context_t *context);
void interface_programs_compile_with_their_conversions(pyco_script::test::context_t *context);
void satisfaction_is_checked_where_a_value_converts(pyco_script::test::context_t *context);
void member_calls_are_checked_as_method_calls(pyco_script::test::context_t *context);
void a_type_holding_an_interface_has_no_default(pyco_script::test::context_t *context);
// waiting_tests.cpp: constants that wait for a type (03, AQ685, AQ686)
void what_waits_is_refused_where_its_type_refuses_it(pyco_script::test::context_t *context);
void integers_that_wait_are_no_floats_division(pyco_script::test::context_t *context);
void what_waits_meets_its_own_kind_alone(pyco_script::test::context_t *context);
void a_literals_length_waits(pyco_script::test::context_t *context);

// generic_tests.cpp (14, plans/006-abstraction 03-1)
void generic_definitions_are_collected(pyco_script::test::context_t *context);
void a_generics_parameters_are_its_definitions_limit(pyco_script::test::context_t *context);
void generic_types_take_their_arguments(pyco_script::test::context_t *context);
void generic_types_ask_what_their_parameters_give(pyco_script::test::context_t *context);
void a_row_read_after_a_table_grew_is_a_copy(pyco_script::test::context_t *context);
void a_generics_arguments_are_held_where_they_stand(pyco_script::test::context_t *context);
void generic_types_are_held_by_value(pyco_script::test::context_t *context);
void an_instances_defaults_are_made_by_need(pyco_script::test::context_t *context);
void what_a_length_makes_is_judged_once(pyco_script::test::context_t *context);
void an_instance_asks_for_its_arguments_layout_by_need(pyco_script::test::context_t *context);
void a_field_in_error_by_its_default_keeps_its_type(pyco_script::test::context_t *context);
void an_instance_laid_out_early_counts_in_its_holder(pyco_script::test::context_t *context);
void an_instance_in_error_ends_as_what_it_is_written_from(pyco_script::test::context_t *context);
void what_a_length_asks_of_a_type_is_by_need(pyco_script::test::context_t *context);
void a_type_past_its_limits_is_reported_once(pyco_script::test::context_t *context);
void a_type_past_its_bound_is_cut(pyco_script::test::context_t *context);
void a_fix_never_writes_a_cut_type(pyco_script::test::context_t *context);
void a_length_in_a_generic_names_no_type_parameter(pyco_script::test::context_t *context);
void an_instance_is_judged_where_it_is_asked_for(pyco_script::test::context_t *context);
void a_generic_enums_case_is_a_constant(pyco_script::test::context_t *context);
void an_alias_before_its_enum_has_its_cases(pyco_script::test::context_t *context);
void a_payload_enums_case_has_its_value_unasked(pyco_script::test::context_t *context);
void a_default_is_made_of_a_results_success(pyco_script::test::context_t *context);
void a_type_argument_may_be_a_map_type(pyco_script::test::context_t *context);
void generic_types_are_used_by_their_uses(pyco_script::test::context_t *context);
void a_generic_body_is_checked_against_its_constraints(pyco_script::test::context_t *context);
void a_constant_given_to_a_type_parameter_takes_every_type_it_admits(pyco_script::test::context_t *context);
void type_arguments_are_inferred_or_written(pyco_script::test::context_t *context);
void an_inline_function_names_its_generics_parameters(pyco_script::test::context_t *context);
void what_every_admitted_type_takes_by_hand(pyco_script::test::context_t *context);
void a_call_in_a_generics_body_is_checked_as_in_a_plain_one(pyco_script::test::context_t *context);
void a_type_that_mentions_a_parameter_converts_once_for_every_instance(pyco_script::test::context_t *context);
void a_containers_step_is_refused_as_its_method_is(pyco_script::test::context_t *context);
void a_receiver_is_held_while_its_arguments_are_checked(pyco_script::test::context_t *context);
void an_erroneous_calls_arguments_are_judged_by_their_own_errors(pyco_script::test::context_t *context);
void an_argument_takes_its_type_in_a_generics_body(pyco_script::test::context_t *context);
void what_an_instance_calls_is_used(pyco_script::test::context_t *context);
void generic_entries_and_faces_are_checked(pyco_script::test::context_t *context);
void instances_are_bounded(pyco_script::test::context_t *context);
void a_limit_an_instance_passes_is_reported_at_its_call(pyco_script::test::context_t *context);
void an_instance_never_reports(pyco_script::test::context_t *context);
void a_value_holding_an_interface_has_no_equality_or_text(pyco_script::test::context_t *context);
void distinct_interfaces_and_written_conversions_convert_by_their_rules(pyco_script::test::context_t *context);
void an_interface_value_is_laid_out_as_two_words(pyco_script::test::context_t *context);
void built_in_methods_are_judged_as_members(pyco_script::test::context_t *context);
void an_interface_reference_parameter_takes_its_value_by_its_mode(pyco_script::test::context_t *context);
// conversion_tests.cpp: every conversion by its target's kind and its operand's (AQ176).
void conversions_cover_every_pair(pyco_script::test::context_t *context);
// scale_tests.cpp: long inputs, each a cost paid once per item of a program (003-05-2's AL1-AL2 and their sweep).
void renames_scale_linearly(pyco_script::test::context_t *context);
void repeated_imports_scale_linearly(pyco_script::test::context_t *context);
void unused_names_scale_linearly(pyco_script::test::context_t *context);
void repeated_lists_scale_linearly(pyco_script::test::context_t *context);
void imports_of_many_modules_scale_linearly(pyco_script::test::context_t *context);
void a_directory_of_many_files_scales_linearly(pyco_script::test::context_t *context);
void import_cycles_scale_linearly(pyco_script::test::context_t *context);
void parameters_scale_linearly(pyco_script::test::context_t *context);
void references_scale_linearly(pyco_script::test::context_t *context);
void undefined_names_scale_linearly(pyco_script::test::context_t *context);
void bodies_after_a_large_one_scale_linearly(pyco_script::test::context_t *context);
void signatures_on_one_line_scale_linearly(pyco_script::test::context_t *context);
void imports_on_one_line_scale_linearly(pyco_script::test::context_t *context);
void a_rename_of_many_uses_scales_linearly(pyco_script::test::context_t *context);
void rendering_scales_linearly(pyco_script::test::context_t *context);
void struct_fields_scale_linearly(pyco_script::test::context_t *context);
void text_forms_of_many_types_scale_linearly(pyco_script::test::context_t *context);
void type_chains_scale_linearly(pyco_script::test::context_t *context);
void lengths_through_structs_scale_linearly(pyco_script::test::context_t *context);
void map_keys_of_one_hash_meet_as_neighbours(pyco_script::test::context_t *context);
void map_literal_keys_scale_linearly(pyco_script::test::context_t *context);
void struct_chains_scale_linearly(pyco_script::test::context_t *context);
void fallback_chains_scale_linearly(pyco_script::test::context_t *context);
void what_waits_scales_linearly(pyco_script::test::context_t *context);
void optional_cycles_scale_linearly(pyco_script::test::context_t *context);
void struct_cycles_scale_linearly(pyco_script::test::context_t *context);
void enum_cases_scale_linearly(pyco_script::test::context_t *context);
void an_enum_past_its_limit_is_e9919(pyco_script::test::context_t *context);
void an_interface_past_its_limits_is_e9922(pyco_script::test::context_t *context);
void match_arms_scale_linearly(pyco_script::test::context_t *context);
void methods_scale_linearly(pyco_script::test::context_t *context);
void interface_conversions_scale_linearly(pyco_script::test::context_t *context);
void generic_instances_scale_linearly(pyco_script::test::context_t *context);
void instance_chains_scale_linearly(pyco_script::test::context_t *context);
void instance_defaults_scale_linearly(pyco_script::test::context_t *context);
void chains_through_instances_compile(pyco_script::test::context_t *context);
void a_chain_of_instances_takes_no_more_stack(pyco_script::test::context_t *context);
void constant_runs_scale_linearly(pyco_script::test::context_t *context);
void layouts_asked_for_scale_linearly(pyco_script::test::context_t *context);
void shared_parts_scale_linearly(pyco_script::test::context_t *context);
void long_reports_scale_linearly(pyco_script::test::context_t *context);

// compile_time_tests.cpp
void early_checks_are_judged_as_late_ones(pyco_script::test::context_t *context);
void an_instance_in_a_cycle_is_e0210(pyco_script::test::context_t *context);
void module_constants_run_their_calls(pyco_script::test::context_t *context);
void a_growth_in_the_blocks_room_names_what_it_adds(pyco_script::test::context_t *context);
void a_growth_not_whole_spends_the_compile_time_program(pyco_script::test::context_t *context);
void a_member_past_the_figure_in_a_growth_is_e9913(pyco_script::test::context_t *context);
void a_constants_expression_meets_a_functions_limits(pyco_script::test::context_t *context);
void runs_end_at_their_limits(pyco_script::test::context_t *context);
void a_run_reads_a_name_with_an_invalid_byte(pyco_script::test::context_t *context);
void a_traps_label_stands_at_its_own_row(pyco_script::test::context_t *context);
void an_enums_instance_is_a_constant_as_an_enum_is(pyco_script::test::context_t *context);
void a_built_in_method_runs_in_a_constant(pyco_script::test::context_t *context);
void a_run_reaches_the_optional_a_step_takes_apart(pyco_script::test::context_t *context);
void a_conversion_is_a_value_that_takes_what_its_call_takes(pyco_script::test::context_t *context);
void a_step_follows_a_conversion(pyco_script::test::context_t *context);
void a_call_not_taken_leaves_its_expression_to_the_run(pyco_script::test::context_t *context);
void every_string_method_goes_through_an_optional_step(pyco_script::test::context_t *context);
// kind_limit_tests.cpp: each kind of work reaches the step limit by the measure's own program (04 R24, R27).
void each_kind_of_work_reaches_the_step_limit(pyco_script::test::context_t *context);
void the_step_option_at_the_languages_limit_is_the_language(pyco_script::test::context_t *context);
void every_row_has_its_kind_or_its_reason(pyco_script::test::context_t *context);
void body_constants_run_at_their_place(pyco_script::test::context_t *context);
void cycles_label_each_definition_once_in_program_order(pyco_script::test::context_t *context);
void generic_constants_are_computed_once(pyco_script::test::context_t *context);
void a_signature_in_its_cycle_is_read_quietly(pyco_script::test::context_t *context);
void a_generic_types_defaults_and_cases_are_its_own(pyco_script::test::context_t *context);
void fixed_array_lengths_run_their_calls(pyco_script::test::context_t *context);
void a_run_reaches_types_declared_later(pyco_script::test::context_t *context);
void an_instance_takes_its_generics_folds(pyco_script::test::context_t *context);
void an_untyped_part_beside_a_parameter_is_each_instances(pyco_script::test::context_t *context);
void a_trap_labels_its_stack(pyco_script::test::context_t *context);
void each_place_ends_at_each_limit(pyco_script::test::context_t *context);
void unwrapping_forms_run_to_their_values(pyco_script::test::context_t *context);
void a_runs_literals_start_from_their_defaults(pyco_script::test::context_t *context);
void constant_matches_bind_their_parts(pyco_script::test::context_t *context);
void a_function_with_a_syntax_error_is_never_run(pyco_script::test::context_t *context);
void a_run_reaches_no_type_in_error(pyco_script::test::context_t *context);
void defaults_and_cases_run_their_calls(pyco_script::test::context_t *context);
void a_run_gives_what_a_written_constant_may_hold(pyco_script::test::context_t *context);
void instances_are_complete_where_they_are_read(pyco_script::test::context_t *context);
void exported_constants_are_places(pyco_script::test::context_t *context);
void a_hosts_functions_are_called_as_a_scripts_are(pyco_script::test::context_t *context);
void a_property_is_no_variable(pyco_script::test::context_t *context);
void an_event_is_emitted_and_nothing_else(pyco_script::test::context_t *context);
void an_annotation_goes_where_its_host_says(pyco_script::test::context_t *context);
void an_annotations_arguments_are_held_to_its_parameters(pyco_script::test::context_t *context);
void an_annotations_mistakes_are_each_told_once(pyco_script::test::context_t *context);
void a_constant_calls_no_host(pyco_script::test::context_t *context);
void a_property_lends_nothing(pyco_script::test::context_t *context);
void a_private_method_is_its_modules(pyco_script::test::context_t *context);

// whole_array_tests.cpp: 09's `sum`, `min`, `max` and `fill` (plans/008-speed 06 V7).
void whole_array_methods_give_their_elements_types(pyco_script::test::context_t *context);
void whole_array_methods_hold_their_rules(pyco_script::test::context_t *context);
