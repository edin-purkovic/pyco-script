#pragma once
// core/cases.h - the cases of pyco-core-tests that live outside run_tests.cpp, which lists every case in its table.

#include "test/test.h"

// core/allocation_tests.cpp: the allocator wrappers, the heap, arenas and the tracking allocator.
void heap_malloc_alignment_holds_the_default(pyco::test::context_t *context);
void heap_aligns_every_alignment(pyco::test::context_t *context);
void reallocate_without_a_reallocate_copies(pyco::test::context_t *context);
void huge_requests_are_refused(pyco::test::context_t *context);
void arena_zero_value_uses_the_heap(pyco::test::context_t *context);
void arena_aligns_every_alignment(pyco::test::context_t *context);
void arena_growth_never_moves_a_block(pyco::test::context_t *context);
void arena_large_request_gets_its_own_chunk(pyco::test::context_t *context);
void arena_rewind_reuses_its_chunks(pyco::test::context_t *context);
void arena_rewind_fills_released_memory(pyco::test::context_t *context);
void arena_reallocates_its_last_block_in_place(pyco::test::context_t *context);
void arena_growth_in_place_stops_at_the_last_mark(pyco::test::context_t *context);
void arena_parent_failure_changes_nothing(pyco::test::context_t *context);
void tracking_counts_and_lists_leaks(pyco::test::context_t *context);
void tracking_records_misuse_without_passing_it_on(pyco::test::context_t *context);
void tracking_check_finds_damage_on_live_blocks(pyco::test::context_t *context);
void tracking_fail_at_fails_that_allocation(pyco::test::context_t *context);
void tracking_survives_churn(pyco::test::context_t *context);
void tracking_fills_freed_memory(pyco::test::context_t *context);
void case_allocator_is_tracked(pyco::test::context_t *context);

// core/container_tests.cpp: arrays and views, the hash map, the pool, and allocator views.
void array_zero_value_uses_the_heap(pyco::test::context_t *context);
void array_grows_by_doubling(pyco::test::context_t *context);
void array_edits_keep_their_order(pyco::test::context_t *context);
void array_reserve_and_resize_are_exact(pyco::test::context_t *context);
void array_push_of_its_own_element(pyco::test::context_t *context);
void view_reads_and_writes_an_array(pyco::test::context_t *context);
void array_in_an_arena_grows_in_place(pyco::test::context_t *context);
void array_refusal_changes_nothing(pyco::test::context_t *context);
void stable_sort_keeps_equal_elements_in_order(pyco::test::context_t *context);
void stable_sort_refusal_changes_nothing(pyco::test::context_t *context);
void hash_map_zero_value_is_empty(pyco::test::context_t *context);
void hash_map_inserts_finds_and_removes(pyco::test::context_t *context);
void hash_map_matches_a_model(pyco::test::context_t *context);
void hash_map_iteration_is_the_same_for_the_same_seed(pyco::test::context_t *context);
void hash_map_takes_keys_of_every_kind(pyco::test::context_t *context);
void hash_map_refusal_changes_nothing(pyco::test::context_t *context);
void hash_map_counts_only_changes_that_move_entries(pyco::test::context_t *context);
void hash_map_iteration_allows_replacing_values(pyco::test::context_t *context);
void hash_map_grows_exactly_at_its_load_limit(pyco::test::context_t *context);
void hash_map_capacity_edges(pyco::test::context_t *context);
void hash_map_reset_costs_what_it_held(pyco::test::context_t *context);
void pool_zero_value_and_null_handle(pyco::test::context_t *context);
void pool_refuses_stale_and_foreign_handles(pyco::test::context_t *context);
void pool_retires_a_slot_whose_generation_would_wrap(pyco::test::context_t *context);
void pool_slots_never_move(pyco::test::context_t *context);
void pool_matches_a_model(pyco::test::context_t *context);
void pool_refusal_changes_nothing(pyco::test::context_t *context);
void allocator_of_gives_each_allocator_its_own_view(pyco::test::context_t *context);

// core/text_tests.cpp: string views, UTF-8, the builder, the interner and the byte hash.
void string_views_compare_and_search(pyco::test::context_t *context);
void utf8_matches_the_reference_for_every_short_sequence(pyco::test::context_t *context);
void utf8_encodes_every_scalar_value(pyco::test::context_t *context);
void utf8_validation_names_the_first_bad_byte(pyco::test::context_t *context);
void builder_appends_and_ends_with_a_nul(pyco::test::context_t *context);
void builder_refusal_changes_nothing(pyco::test::context_t *context);
void interner_gives_dense_stable_names(pyco::test::context_t *context);
void interner_refusal_changes_nothing(pyco::test::context_t *context);
void byte_hash_avalanches(pyco::test::context_t *context);
void byte_hash_has_no_collisions_on_dense_keys(pyco::test::context_t *context);
void string_views_key_a_hash_map(pyco::test::context_t *context);

// core/number_tests.cpp: parsing and formatting numbers, the float tables and the 128-bit product.
void float_parse_hard_cases_are_exact(pyco::test::context_t *context);
void float_parse_long_digit_strings_are_exact(pyco::test::context_t *context);
void float_parse_matches_the_reference_at_random(pyco::test::context_t *context);
void float_parse_refuses_what_is_not_a_number(pyco::test::context_t *context);
void float64_shortest_is_exact_at_random(pyco::test::context_t *context);
void float32_shortest_is_exact_at_random(pyco::test::context_t *context);
void float32_round_trips(pyco::test::context_t *context);
void float64_round_trips_at_random(pyco::test::context_t *context);
void float_text_forms_are_03s(pyco::test::context_t *context);
void float_specifiers_are_10s(pyco::test::context_t *context);
void float_fixed_precision_is_exact_at_random(pyco::test::context_t *context);
void float_precision_has_no_bound(pyco::test::context_t *context);
void integer_parse_holds_every_width(pyco::test::context_t *context);
void integer_literals_scan_as_01_writes_them(pyco::test::context_t *context);
void float_literals_scan_as_01_writes_them(pyco::test::context_t *context);
void integers_format_in_every_base(pyco::test::context_t *context);
void float_tables_are_what_they_say(pyco::test::context_t *context);
void multiply_128_is_the_same_everywhere(pyco::test::context_t *context);

// core/scalar_tests.cpp: 03's scalar operations and the exact integers of constant expressions (core/scalars.h).
void eight_bit_arithmetic_matches_wide_arithmetic(pyco::test::context_t *context);
void wide_arithmetic_matches_exact_integers(pyco::test::context_t *context);
void division_edges_trap_as_03_says(pyco::test::context_t *context);
void float_remainder_is_fmod(pyco::test::context_t *context);
void float_functions_follow_ieee_2019(pyco::test::context_t *context);
void float_to_integer_traps_exactly_outside_the_range(pyco::test::context_t *context);
void conversions_are_03s_table(pyco::test::context_t *context);
void exact_integers_keep_the_2_128_bound(pyco::test::context_t *context);
void exact_integers_fit_types_exactly(pyco::test::context_t *context);
void exact_integers_round_to_floats(pyco::test::context_t *context);
void exact_integers_truncate_decimals(pyco::test::context_t *context);
void exact_integers_match_the_native_128_bit_type(pyco::test::context_t *context);

// core/evaluate_tests.cpp: core's one evaluator of 03's operations on bits (core/evaluate.h).
void evaluate_runs_each_operation_on_bits(pyco::test::context_t *context);
void evaluate_reads_each_kind_as_its_c_type(pyco::test::context_t *context);
