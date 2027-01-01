#pragma once
// core/cases.h - the cases of pyco-script-core-tests that live outside run_tests.cpp, which lists every case in its
// table.

#include "test/test.h"

// core/allocation_tests.cpp: the allocator wrappers, the heap, arenas and the tracking allocator.
void heap_malloc_alignment_holds_the_default(pyco_script::test::context_t *context);
void heap_aligns_every_alignment(pyco_script::test::context_t *context);
void reallocate_without_a_reallocate_copies(pyco_script::test::context_t *context);
void huge_requests_are_refused(pyco_script::test::context_t *context);
void arena_zero_value_uses_the_heap(pyco_script::test::context_t *context);
void arena_aligns_every_alignment(pyco_script::test::context_t *context);
void arena_growth_never_moves_a_block(pyco_script::test::context_t *context);
void arena_large_request_gets_its_own_chunk(pyco_script::test::context_t *context);
void arena_rewind_reuses_its_chunks(pyco_script::test::context_t *context);
void arena_rewind_fills_released_memory(pyco_script::test::context_t *context);
void arena_reallocates_its_last_block_in_place(pyco_script::test::context_t *context);
void arena_growth_in_place_stops_at_the_last_mark(pyco_script::test::context_t *context);
void arena_parent_failure_changes_nothing(pyco_script::test::context_t *context);
void tracking_counts_and_lists_leaks(pyco_script::test::context_t *context);
void tracking_records_misuse_without_passing_it_on(pyco_script::test::context_t *context);
void tracking_check_finds_damage_on_live_blocks(pyco_script::test::context_t *context);
void tracking_fail_at_fails_that_allocation(pyco_script::test::context_t *context);
void tracking_limit_bytes_refuses_past_it(pyco_script::test::context_t *context);
void tracking_survives_churn(pyco_script::test::context_t *context);
void tracking_fills_freed_memory(pyco_script::test::context_t *context);
void tracking_fills_what_nothing_wrote(pyco_script::test::context_t *context);
void room_past_a_count_is_closed(pyco_script::test::context_t *context);
void asking_for_room_grows_linearly(pyco_script::test::context_t *context);
void a_guard_is_poisoned_to_the_byte(pyco_script::test::context_t *context);
void an_arenas_bytes_are_poisoned_but_its_blocks(pyco_script::test::context_t *context);
void case_allocator_is_tracked(pyco_script::test::context_t *context);

// core/container_tests.cpp: arrays and views, the hash map, the pool, and allocator views.
void array_zero_value_uses_the_heap(pyco_script::test::context_t *context);
void array_grows_by_doubling(pyco_script::test::context_t *context);
void array_edits_keep_their_order(pyco_script::test::context_t *context);
void array_reserve_and_resize_are_exact(pyco_script::test::context_t *context);
void array_reserve_grown_doubles(pyco_script::test::context_t *context);
void array_push_of_its_own_element(pyco_script::test::context_t *context);
void arrays_kept_in_step_take_their_room_together(pyco_script::test::context_t *context);
void small_containers_move_when_the_build_says(pyco_script::test::context_t *context);
void view_reads_and_writes_an_array(pyco_script::test::context_t *context);
void array_in_an_arena_grows_in_place(pyco_script::test::context_t *context);
void array_refusal_changes_nothing(pyco_script::test::context_t *context);
void stable_sort_keeps_equal_elements_in_order(pyco_script::test::context_t *context);
void stable_sort_refusal_changes_nothing(pyco_script::test::context_t *context);
void hash_map_zero_value_is_empty(pyco_script::test::context_t *context);
void hash_map_inserts_finds_and_removes(pyco_script::test::context_t *context);
void hash_map_matches_a_model(pyco_script::test::context_t *context);
void hash_map_iteration_is_the_same_for_the_same_seed(pyco_script::test::context_t *context);
void hash_map_takes_keys_of_every_kind(pyco_script::test::context_t *context);
void hash_map_refusal_changes_nothing(pyco_script::test::context_t *context);
void hash_map_counts_only_changes_that_move_entries(pyco_script::test::context_t *context);
void hash_map_iteration_allows_replacing_values(pyco_script::test::context_t *context);
void hash_map_grows_exactly_at_its_load_limit(pyco_script::test::context_t *context);
void hash_map_capacity_edges(pyco_script::test::context_t *context);
void hash_map_reset_costs_what_it_held(pyco_script::test::context_t *context);
void pool_zero_value_and_null_handle(pyco_script::test::context_t *context);
void pool_refuses_stale_and_foreign_handles(pyco_script::test::context_t *context);
void pool_retires_a_slot_whose_generation_would_wrap(pyco_script::test::context_t *context);
void pool_slots_never_move(pyco_script::test::context_t *context);
void pool_matches_a_model(pyco_script::test::context_t *context);
void pool_refusal_changes_nothing(pyco_script::test::context_t *context);
void allocator_of_gives_each_allocator_its_own_view(pyco_script::test::context_t *context);

// core/text_tests.cpp: string views, UTF-8, the builder, the interner and the byte hash.
void string_views_compare_and_search(pyco_script::test::context_t *context);
void string_methods_hold_to_their_definitions(pyco_script::test::context_t *context);
void string_search_holds_on_periodic_needles(pyco_script::test::context_t *context);
void string_search_grows_linearly(pyco_script::test::context_t *context);
void strings_module_routines_give_22s_results(pyco_script::test::context_t *context);
void strings_module_sizes_never_wrap(pyco_script::test::context_t *context);
void utf8_matches_the_reference_for_every_short_sequence(pyco_script::test::context_t *context);
void utf8_encodes_every_scalar_value(pyco_script::test::context_t *context);
void utf8_validation_names_the_first_bad_byte(pyco_script::test::context_t *context);
void utf8_matches_the_reference_for_every_two_bytes_and_two_edges(pyco_script::test::context_t *context);
void utf8_validation_matches_the_reference_over_drawn_texts(pyco_script::test::context_t *context);
void builder_appends_and_ends_with_a_nul(pyco_script::test::context_t *context);
void builder_refusal_changes_nothing(pyco_script::test::context_t *context);
void interner_gives_dense_stable_names(pyco_script::test::context_t *context);
void interner_refusal_changes_nothing(pyco_script::test::context_t *context);
void byte_hash_avalanches(pyco_script::test::context_t *context);
void byte_hash_has_no_collisions_on_dense_keys(pyco_script::test::context_t *context);
void byte_hash_secrets_lie_in_no_string(pyco_script::test::context_t *context);
void string_views_key_a_hash_map(pyco_script::test::context_t *context);

// core/number_tests.cpp: parsing and formatting numbers, the float tables and the 128-bit product.
void float_parse_hard_cases_are_exact(pyco_script::test::context_t *context);
void float_parse_long_digit_strings_are_exact(pyco_script::test::context_t *context);
void float_parse_matches_the_reference_at_random(pyco_script::test::context_t *context);
void float_parse_refuses_what_is_not_a_number(pyco_script::test::context_t *context);
void float64_shortest_is_exact_at_random(pyco_script::test::context_t *context);
void float32_shortest_is_exact_at_random(pyco_script::test::context_t *context);
void float32_round_trips(pyco_script::test::context_t *context);
void float64_round_trips_at_random(pyco_script::test::context_t *context);
void float_text_forms_are_03s(pyco_script::test::context_t *context);
void float_specifiers_are_10s(pyco_script::test::context_t *context);
void float_fixed_precision_is_exact_at_random(pyco_script::test::context_t *context);
void float_precision_has_no_bound(pyco_script::test::context_t *context);
void integer_parse_holds_every_width(pyco_script::test::context_t *context);
void integer_literals_scan_as_01_writes_them(pyco_script::test::context_t *context);
void float_literals_scan_as_01_writes_them(pyco_script::test::context_t *context);
void integers_format_in_every_base(pyco_script::test::context_t *context);
void float_tables_are_what_they_say(pyco_script::test::context_t *context);
void multiply_128_is_the_same_everywhere(pyco_script::test::context_t *context);
void leading_zeros_is_the_same_everywhere(pyco_script::test::context_t *context);
void trailing_zeros_is_the_same_everywhere(pyco_script::test::context_t *context);

// core/scalar_tests.cpp: 03's scalar operations and the exact integers of constant expressions (core/scalars.h).
void eight_bit_arithmetic_matches_wide_arithmetic(pyco_script::test::context_t *context);
void wide_arithmetic_matches_exact_integers(pyco_script::test::context_t *context);
void division_edges_trap_as_03_says(pyco_script::test::context_t *context);
void float_remainder_is_fmod(pyco_script::test::context_t *context);
void float_functions_follow_ieee_2019(pyco_script::test::context_t *context);
void float_to_integer_traps_exactly_outside_the_range(pyco_script::test::context_t *context);
void conversions_are_03s_table(pyco_script::test::context_t *context);
void exact_integers_keep_the_2_128_bound(pyco_script::test::context_t *context);
void exact_integers_fit_types_exactly(pyco_script::test::context_t *context);
void exact_integers_round_to_floats(pyco_script::test::context_t *context);
void exact_integers_truncate_decimals(pyco_script::test::context_t *context);
void exact_integers_match_the_native_128_bit_type(pyco_script::test::context_t *context);

// core/evaluate_tests.cpp: core's one evaluator of 03's operations on bits (core/evaluate.h).
void evaluate_runs_each_operation_on_bits(pyco_script::test::context_t *context);
// vector_tests.cpp: core/vectors.h, the one routine of 15's vector operations (plans/005-data 08 R10).
void vectors_compute_as_their_components_do(pyco_script::test::context_t *context);
void a_vector_traps_at_its_first_component_and_writes_nothing(pyco_script::test::context_t *context);
void a_vector_operation_reads_its_sources_before_it_writes(pyco_script::test::context_t *context);
void a_float_vectors_equality_is_ieee(pyco_script::test::context_t *context);
void vector_conversions_trap_in_order(pyco_script::test::context_t *context);

// lane_tests.cpp: core/lanes.h, a float's register worked on whole (plans/008-speed 06 W14).
void a_floats_register_is_whole_by_lanes_as_by_one(pyco_script::test::context_t *context);
void every_pair_of_eight_bits_is_worked_on_as_its_type(pyco_script::test::context_t *context);
void sixteen_bits_are_worked_on_as_their_type(pyco_script::test::context_t *context);
void a_vectors_float_is_a_whole_register_by_lanes(pyco_script::test::context_t *context);

// element_tests.cpp: core/elements.h, 09's `sum`, `min`, `max` and `fill` over a whole run (plans/008-speed 06 V7).
void a_whole_run_adds_and_compares_as_its_loop_does(pyco_script::test::context_t *context);
void a_sum_traps_where_a_total_passes_its_type_and_comes_back(pyco_script::test::context_t *context);
void a_block_of_wide_integers_is_added_whole_only_where_it_can_be(pyco_script::test::context_t *context);
void a_fill_writes_each_element_and_nothing_past_them(pyco_script::test::context_t *context);
void evaluate_reads_each_kind_as_its_c_type(pyco_script::test::context_t *context);

// math_tests.cpp: core/math.h, the one routine of 21's `math` module (plans/005-data 09 N11, R15).
void the_rounding_functions_are_exact_and_keep_a_zeros_sign(pyco_script::test::context_t *context);
void the_formula_functions_give_their_edge_table(pyco_script::test::context_t *context);
void radians_and_degrees_round_their_constants_once(pyco_script::test::context_t *context);
void the_integer_functions_trap_as_division_does_and_keep_the_identity(pyco_script::test::context_t *context);
void the_vector_functions_follow_their_formulas(pyco_script::test::context_t *context);
void float32_functions_round_their_float64s(pyco_script::test::context_t *context);
void math_runs_with_no_fused_operation(pyco_script::test::context_t *context);
void the_float32_transcendentals_agree_with_the_auditors_sample(pyco_script::test::context_t *context);
void the_matrix_functions_give_21s_examples(pyco_script::test::context_t *context);
void an_integer_matrix_of_determinant_one_inverts_exactly(pyco_script::test::context_t *context);
void slerp_takes_its_three_branches(pyco_script::test::context_t *context);
void a_rotation_matrix_rotates_as_its_quaternion(pyco_script::test::context_t *context);

// core/dominator_tests.cpp: the one dominator routine (core/dominators.h) against a brute force.
void dominators_hold_on_random_graphs(pyco_script::test::context_t *context);
