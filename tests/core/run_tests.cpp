// core/run_tests.cpp - pyco-script-core-tests: the macros of pyco-script/src/internal.h and the build settings they and
// the VM depend on, and the table of every case in the suite (the allocation cases are core/allocation_tests.cpp, the
// container cases core/container_tests.cpp). `pyco-script-core-tests --deliberate-assert` fails a PYCO_SCRIPT_ASSERT on
// purpose, `--deliberate-break-at` reaches a tracking allocator's break_at, `--deliberate-out-of-bounds` and
// `--deliberate-change-during-iteration` trip the containers' asserts, and `--deliberate-misaligned-block` trips the
// allocation wrappers'; ctest entries run each under lldb and check the report and the trap (tests/CMakeLists.txt).
// `--deliberate-held-reference` and `--deliberate-held-value` read what a growth moved, `--deliberate-past-a-block` and
// `--deliberate-past-an-arenas-block` the byte after a block and `--deliberate-past-an-arrays-count` the one after an
// array's last element, and the sanitize preset's entries hold that each is stopped on.

#include "cases.h"

#include <pyco-script/src/core/atomic.h>
#include <pyco-script/src/internal.h>

#include <string.h>

using namespace pyco_script;

// ---- PYCO_SCRIPT_COUNT_OF
// --------------------------------------------------------------------------------------------------

static void count_of_counts_elements(test::context_t *context)
{
    struct pair_t
    {
        int32_t first;
        int32_t second;
    };
    uint8_t bytes[5] = {};
    pair_t pairs[3] = {};
    const char *names[] = {"first", "second"};
    int32_t grid[2][3] = {};
    // A constant expression even on local arrays that are not constants: sizeof never evaluates its operand.
    static_assert(PYCO_SCRIPT_COUNT_OF(bytes) == 5, "PYCO_SCRIPT_COUNT_OF is a constant expression");
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_COUNT_OF(bytes), 5);
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_COUNT_OF(pairs), 3);
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_COUNT_OF(names), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_COUNT_OF(grid), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_COUNT_OF(grid[0]), 3);
}

// ---- PYCO_SCRIPT_UNUSED
// ----------------------------------------------------------------------------------------------------

// A parameter the signature needs and the body does not, which is what PYCO_SCRIPT_UNUSED is for. The check is that
// this file builds under -Wunused-parameter and -Werror.
static int32_t _first_of(int32_t first, int32_t second)
{
    PYCO_SCRIPT_UNUSED(second); // the pair's signature is the point of the case; only the first value is wanted
    return first;
}

static void unused_marks_a_parameter(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, _first_of(4, 5), 4);
}

// ---- PYCO_SCRIPT_ASSERT
// ----------------------------------------------------------------------------------------------------

// PYCO_SCRIPT_TEST_EXPECTS_ASSERTS comes from the build type alone (tests/CMakeLists.txt), not from the
// PYCO_SCRIPT_ASSERTS option, so a preset that turns asserts on in a release build, or off in any other, fails here.
static void assert_setting_matches_the_build(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, PYCO_SCRIPT_ASSERTS, PYCO_SCRIPT_TEST_EXPECTS_ASSERTS);
}

// Only an assert calls this, so with asserts off it is never emitted.
[[maybe_unused]] static bool _count_and_hold(uint32_t *evaluations)
{
    (*evaluations)++;
    return true;
}

static void assert_evaluates_its_condition_only_when_on(test::context_t *context)
{
    uint32_t evaluations = 0;
    PYCO_SCRIPT_ASSERT(_count_and_hold(&evaluations), "a condition that holds");
    PYCO_SCRIPT_CHECK_EQUAL(context, evaluations, PYCO_SCRIPT_TEST_EXPECTS_ASSERTS ? 1u : 0u);
    // `limit` is read only by the assert below. With asserts off this still builds under -Werror, because a disabled
    // assert keeps its condition compiled, and so counts it as a use.
    int32_t limit = 3;
    PYCO_SCRIPT_ASSERT(limit > 0, "the limit is positive");
}

// What `--deliberate-assert` runs. The return is reached only in a build with asserts off.
static int32_t _deliberate_assert(int32_t argument_count)
{
    PYCO_SCRIPT_ASSERT(argument_count < 0, "this assert fails on purpose");
    return 3;
}

// ---- floating point -------------------------------------------------------------------------------------------------

// No fused multiply-add (cmake/pyco_script_flags.cmake, -ffp-contract=off). With a = 1 + 2^-12 and c = 1 + 2^-11, the
// exact a * a is 1 + 2^-11 + 2^-24, which float32 rounds to c, so separate operations give a * a - c == 0. A fused
// multiply-subtract rounds only once, at the end, and gives 2^-24. float64 the same, at 2^-27. The inputs pass through
// a volatile so the compiler can't fold the expressions away.
static void float_arithmetic_is_not_contracted(test::context_t *context)
{
    volatile float32_t single_input = 1.0f + 0x1p-12f;
    float32_t single = single_input;
    PYCO_SCRIPT_CHECK_EQUAL(context, single * single - (1.0f + 0x1p-11f), 0.0f);
    volatile float64_t double_input = 1.0 + 0x1p-27;
    float64_t precise = double_input;
    PYCO_SCRIPT_CHECK_EQUAL(context, precise * precise - (1.0 + 0x1p-26), 0.0);
}

// What `--deliberate-break-at` runs: allocation 2 of a tracker with break_at 2 traps.
static int32_t _deliberate_break_at()
{
    core::tracking_allocator_t tracking = {.break_at = 2};
    const allocator_t *view = core::allocator_of(&tracking);
    void *first = core::allocate(view, 8);
    void *second = core::allocate(view, 8);
    PYCO_SCRIPT_UNUSED(second); // allocation 2 traps, so this is never reached
    core::free(view, first, 8);
    core::destroy(&tracking);
    return 3;
}

// What `--deliberate-out-of-bounds` runs: core::at one past the end of an array. The returns are reached only in a
// build with asserts off.
static int32_t _deliberate_out_of_bounds()
{
    core::array_t<int32_t> values = {};
    if (!core::push(&values, 1))
    {
        return 4;
    }
    int32_t past = core::at(&values, 1);
    PYCO_SCRIPT_UNUSED(past); // the read above traps
    core::destroy(&values);
    return 3;
}

// What `--deliberate-change-during-iteration` runs: a new key inserted while a cursor walks the map.
static int32_t _deliberate_change_during_iteration()
{
    core::hash_map_t<uint32_t, uint32_t> map = {};
    if (!core::insert(&map, 1u, 10u) || !core::insert(&map, 2u, 20u))
    {
        return 4;
    }
    core::hash_map_cursor_t cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> entry = {};
    bool first = core::next(&map, &cursor, &entry);
    bool inserted = core::insert(&map, 3u, 30u);
    bool second = core::next(&map, &cursor, &entry); // traps
    PYCO_SCRIPT_UNUSED(first);
    PYCO_SCRIPT_UNUSED(inserted);
    PYCO_SCRIPT_UNUSED(second);
    core::destroy(&map);
    return 3;
}

// What `--deliberate-misaligned-block` runs: an allocator that ignores the alignment it is asked for. The return is
// reached only in a build with asserts off.
static void *_misaligned_allocate(void *user_data, size_t size, size_t alignment)
{
    PYCO_SCRIPT_UNUSED(size);
    PYCO_SCRIPT_UNUSED(alignment);
    return static_cast<uint8_t *>(user_data) + 1;
}

static void _misaligned_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    PYCO_SCRIPT_UNUSED(user_data);
    PYCO_SCRIPT_UNUSED(pointer);
    PYCO_SCRIPT_UNUSED(size);
    PYCO_SCRIPT_UNUSED(alignment);
}

static int32_t _deliberate_misaligned_block()
{
    alignas(DEFAULT_ALIGNMENT) uint8_t buffer[64] = {};
    const allocator_t misaligned = {.allocate = _misaligned_allocate, .reallocate = nullptr, .free = _misaligned_free, .user_data = buffer};
    void *block = core::allocate(&misaligned, 8); // traps
    PYCO_SCRIPT_UNUSED(block);
    return 3;
}

// What `--deliberate-held-reference` runs: an element's reference held across a push that its capacity had room for.
static int32_t _deliberate_held_reference()
{
    core::array_t<int32_t> values = {};
    if (!core::push(&values, 1))
    {
        return 4;
    }
    const int32_t &first = core::at(&values, 0);
    bool pushed = core::push(&values, 2);
    int32_t read = first; // stopped on, the storage moved
    core::destroy(&values);
    return pushed && read == 1 ? 3 : 4;
}

// What `--deliberate-held-value` runs: a map's value held across an insert that its slots had room for.
static int32_t _deliberate_held_value()
{
    core::hash_map_t<uint32_t, uint32_t> map = {};
    if (!core::insert(&map, 1u, 10u))
    {
        return 4;
    }
    const uint32_t *first = core::find(&map, 1u);
    bool inserted = core::insert(&map, 2u, 20u);
    uint32_t read = *first; // stopped on, the entries moved
    core::destroy(&map);
    return inserted && read == 10 ? 3 : 4;
}

// What `--deliberate-past-a-block` runs: the byte after a block of a tracker's read, which is its guard's first.
static int32_t _deliberate_past_a_block()
{
    core::tracking_allocator_t tracking = {};
    uint8_t *block = static_cast<uint8_t *>(core::allocate(core::allocator_of(&tracking), 13));
    if (block == nullptr)
    {
        return 4;
    }
    memset(block, 1, 13);
    uint8_t read = block[13]; // stopped on
    core::destroy(&tracking);
    return read != 1 ? 3 : 4;
}

// Two threads raise one value, each by its own rising numbers: neither is ever given less than it gave, and the most of
// both is what is left.
struct _raising_t
{
    uint64_t *value;
    uint64_t first;
    uint32_t given_less;
};

constexpr uint64_t _RAISED_TO = 200000;

static void _raise(void *argument)
{
    _raising_t *raising = static_cast<_raising_t *>(argument);
    for (uint64_t least = raising->first; least <= _RAISED_TO; least += 2)
    {
        raising->given_less += core::raise_relaxed(raising->value, least) < least ? 1 : 0;
    }
}

static void a_raised_value_keeps_the_most(test::context_t *context)
{
    uint64_t value = 7;
    PYCO_SCRIPT_CHECK_EQUAL(context, core::raise_relaxed(&value, 5), 7u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::raise_relaxed(&value, 7), 7u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::raise_relaxed(&value, uint64_t{1} << 40), uint64_t{1} << 40);
    PYCO_SCRIPT_CHECK_EQUAL(context, value, uint64_t{1} << 40);
    value = 0;
    _raising_t odd = {.value = &value, .first = 1, .given_less = 0};
    _raising_t even = {.value = &value, .first = 2, .given_less = 0};
    test::thread_t thread = {};
    PYCO_SCRIPT_REQUIRE(context, test::start_thread(&thread, _raise, &odd));
    _raise(&even);
    test::join_thread(&thread);
    PYCO_SCRIPT_CHECK_EQUAL(context, odd.given_less + even.given_less, 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, value, _RAISED_TO);
}

// What `--deliberate-past-an-arrays-count` runs: the byte after an array's last element read, inside its own room.
static int32_t _deliberate_past_an_arrays_count()
{
    core::array_t<uint8_t> array = {};
    if (!core::push(&array, uint8_t{1}) || !core::push(&array, uint8_t{1}) || array.capacity <= array.count)
    {
        return 4;
    }
    uint8_t read = array.data[array.count]; // stopped on
    core::destroy(&array);
    return read != 1 ? 3 : 4;
}

// What `--deliberate-past-an-arenas-block` runs: the byte after the first of an arena's two blocks read.
static int32_t _deliberate_past_an_arenas_block()
{
    core::arena_t arena = {};
    uint8_t *block = static_cast<uint8_t *>(core::allocate(&arena, 13, 1));
    uint8_t *next = static_cast<uint8_t *>(core::allocate(&arena, 13, 1));
    if (block == nullptr || next == nullptr)
    {
        return 4;
    }
    memset(block, 1, 13);
    memset(next, 2, 13);
    uint8_t read = block[13]; // stopped on
    core::destroy(&arena);
    return read != 1 ? 3 : 4;
}

// ---- the table ------------------------------------------------------------------------------------------------------

static const test::case_t CASES[] = {
    {"count_of_counts_elements", count_of_counts_elements},
    {"unused_marks_a_parameter", unused_marks_a_parameter},
    {"assert_setting_matches_the_build", assert_setting_matches_the_build},
    {"assert_evaluates_its_condition_only_when_on", assert_evaluates_its_condition_only_when_on},
    {"float_arithmetic_is_not_contracted", float_arithmetic_is_not_contracted},
    {"a_raised_value_keeps_the_most", a_raised_value_keeps_the_most},
    {"heap_malloc_alignment_holds_the_default", heap_malloc_alignment_holds_the_default},
    {"heap_aligns_every_alignment", heap_aligns_every_alignment},
    {"reallocate_without_a_reallocate_copies", reallocate_without_a_reallocate_copies},
    {"huge_requests_are_refused", huge_requests_are_refused},
    {"arena_zero_value_uses_the_heap", arena_zero_value_uses_the_heap},
    {"arena_aligns_every_alignment", arena_aligns_every_alignment},
    {"arena_growth_never_moves_a_block", arena_growth_never_moves_a_block},
    {"arena_large_request_gets_its_own_chunk", arena_large_request_gets_its_own_chunk},
    {"arena_rewind_reuses_its_chunks", arena_rewind_reuses_its_chunks},
    {"arena_rewind_fills_released_memory", arena_rewind_fills_released_memory},
    {"arena_reallocates_its_last_block_in_place", arena_reallocates_its_last_block_in_place},
    {"arena_growth_in_place_stops_at_the_last_mark", arena_growth_in_place_stops_at_the_last_mark},
    {"arena_parent_failure_changes_nothing", arena_parent_failure_changes_nothing},
    {"tracking_counts_and_lists_leaks", tracking_counts_and_lists_leaks},
    {"tracking_records_misuse_without_passing_it_on", tracking_records_misuse_without_passing_it_on},
    {"tracking_check_finds_damage_on_live_blocks", tracking_check_finds_damage_on_live_blocks},
    {"tracking_fail_at_fails_that_allocation", tracking_fail_at_fails_that_allocation},
    {"tracking_limit_bytes_refuses_past_it", tracking_limit_bytes_refuses_past_it},
    {"tracking_survives_churn", tracking_survives_churn},
    {"tracking_fills_freed_memory", tracking_fills_freed_memory},
    {"tracking_fills_what_nothing_wrote", tracking_fills_what_nothing_wrote},
    {"room_past_a_count_is_closed", room_past_a_count_is_closed},
    {"asking_for_room_grows_linearly", asking_for_room_grows_linearly, true},
    {"a_guard_is_poisoned_to_the_byte", a_guard_is_poisoned_to_the_byte},
    {"an_arenas_bytes_are_poisoned_but_its_blocks", an_arenas_bytes_are_poisoned_but_its_blocks},
    {"case_allocator_is_tracked", case_allocator_is_tracked},
    {"array_zero_value_uses_the_heap", array_zero_value_uses_the_heap},
    {"array_grows_by_doubling", array_grows_by_doubling},
    {"array_edits_keep_their_order", array_edits_keep_their_order},
    {"array_reserve_and_resize_are_exact", array_reserve_and_resize_are_exact},
    {"array_reserve_grown_doubles", array_reserve_grown_doubles},
    {"array_push_of_its_own_element", array_push_of_its_own_element},
    {"arrays_kept_in_step_take_their_room_together", arrays_kept_in_step_take_their_room_together},
    {"small_containers_move_when_the_build_says", small_containers_move_when_the_build_says},
    {"view_reads_and_writes_an_array", view_reads_and_writes_an_array},
    {"array_in_an_arena_grows_in_place", array_in_an_arena_grows_in_place},
    {"array_refusal_changes_nothing", array_refusal_changes_nothing},
    {"stable_sort_keeps_equal_elements_in_order", stable_sort_keeps_equal_elements_in_order},
    {"stable_sort_refusal_changes_nothing", stable_sort_refusal_changes_nothing},
    {"hash_map_zero_value_is_empty", hash_map_zero_value_is_empty},
    {"hash_map_inserts_finds_and_removes", hash_map_inserts_finds_and_removes},
    {"hash_map_matches_a_model", hash_map_matches_a_model},
    {"hash_map_iteration_is_the_same_for_the_same_seed", hash_map_iteration_is_the_same_for_the_same_seed},
    {"hash_map_takes_keys_of_every_kind", hash_map_takes_keys_of_every_kind},
    {"hash_map_refusal_changes_nothing", hash_map_refusal_changes_nothing},
    {"hash_map_counts_only_changes_that_move_entries", hash_map_counts_only_changes_that_move_entries},
    {"hash_map_iteration_allows_replacing_values", hash_map_iteration_allows_replacing_values},
    {"hash_map_grows_exactly_at_its_load_limit", hash_map_grows_exactly_at_its_load_limit},
    {"hash_map_capacity_edges", hash_map_capacity_edges},
    {"hash_map_reset_costs_what_it_held", hash_map_reset_costs_what_it_held},
    {"pool_zero_value_and_null_handle", pool_zero_value_and_null_handle},
    {"pool_refuses_stale_and_foreign_handles", pool_refuses_stale_and_foreign_handles},
    {"pool_retires_a_slot_whose_generation_would_wrap", pool_retires_a_slot_whose_generation_would_wrap},
    {"pool_slots_never_move", pool_slots_never_move},
    {"pool_matches_a_model", pool_matches_a_model},
    {"pool_refusal_changes_nothing", pool_refusal_changes_nothing},
    {"allocator_of_gives_each_allocator_its_own_view", allocator_of_gives_each_allocator_its_own_view},
    {"string_views_compare_and_search", string_views_compare_and_search},
    {"string_methods_hold_to_their_definitions", string_methods_hold_to_their_definitions},
    {"string_search_holds_on_periodic_needles", string_search_holds_on_periodic_needles},
    {"string_search_grows_linearly", string_search_grows_linearly, true},
    {"strings_module_routines_give_22s_results", strings_module_routines_give_22s_results},
    {"strings_module_sizes_never_wrap", strings_module_sizes_never_wrap},
    {"utf8_matches_the_reference_for_every_short_sequence", utf8_matches_the_reference_for_every_short_sequence},
    {"utf8_encodes_every_scalar_value", utf8_encodes_every_scalar_value},
    {"utf8_validation_names_the_first_bad_byte", utf8_validation_names_the_first_bad_byte},
    {"utf8_matches_the_reference_for_every_two_bytes_and_two_edges", utf8_matches_the_reference_for_every_two_bytes_and_two_edges},
    {"utf8_validation_matches_the_reference_over_drawn_texts", utf8_validation_matches_the_reference_over_drawn_texts},
    {"builder_appends_and_ends_with_a_nul", builder_appends_and_ends_with_a_nul},
    {"builder_refusal_changes_nothing", builder_refusal_changes_nothing},
    {"interner_gives_dense_stable_names", interner_gives_dense_stable_names},
    {"interner_refusal_changes_nothing", interner_refusal_changes_nothing},
    {"byte_hash_avalanches", byte_hash_avalanches},
    {"byte_hash_has_no_collisions_on_dense_keys", byte_hash_has_no_collisions_on_dense_keys},
    {"byte_hash_secrets_lie_in_no_string", byte_hash_secrets_lie_in_no_string},
    {"string_views_key_a_hash_map", string_views_key_a_hash_map},
    {"float_parse_hard_cases_are_exact", float_parse_hard_cases_are_exact},
    {"float_parse_long_digit_strings_are_exact", float_parse_long_digit_strings_are_exact},
    {"float_parse_matches_the_reference_at_random", float_parse_matches_the_reference_at_random},
    {"float_parse_refuses_what_is_not_a_number", float_parse_refuses_what_is_not_a_number},
    {"float64_shortest_is_exact_at_random", float64_shortest_is_exact_at_random},
    {"float32_shortest_is_exact_at_random", float32_shortest_is_exact_at_random},
    {"float32_round_trips", float32_round_trips},
    {"float64_round_trips_at_random", float64_round_trips_at_random},
    {"float_text_forms_are_03s", float_text_forms_are_03s},
    {"float_specifiers_are_10s", float_specifiers_are_10s},
    {"float_fixed_precision_is_exact_at_random", float_fixed_precision_is_exact_at_random},
    {"float_precision_has_no_bound", float_precision_has_no_bound},
    {"integer_parse_holds_every_width", integer_parse_holds_every_width},
    {"integer_literals_scan_as_01_writes_them", integer_literals_scan_as_01_writes_them},
    {"float_literals_scan_as_01_writes_them", float_literals_scan_as_01_writes_them},
    {"integers_format_in_every_base", integers_format_in_every_base},
    {"float_tables_are_what_they_say", float_tables_are_what_they_say},
    {"multiply_128_is_the_same_everywhere", multiply_128_is_the_same_everywhere},
    {"leading_zeros_is_the_same_everywhere", leading_zeros_is_the_same_everywhere},
    {"trailing_zeros_is_the_same_everywhere", trailing_zeros_is_the_same_everywhere},
    {"eight_bit_arithmetic_matches_wide_arithmetic", eight_bit_arithmetic_matches_wide_arithmetic},
    {"wide_arithmetic_matches_exact_integers", wide_arithmetic_matches_exact_integers},
    {"division_edges_trap_as_03_says", division_edges_trap_as_03_says},
    {"float_remainder_is_fmod", float_remainder_is_fmod},
    {"float_functions_follow_ieee_2019", float_functions_follow_ieee_2019},
    {"float_to_integer_traps_exactly_outside_the_range", float_to_integer_traps_exactly_outside_the_range},
    {"conversions_are_03s_table", conversions_are_03s_table},
    {"exact_integers_keep_the_2_128_bound", exact_integers_keep_the_2_128_bound},
    {"exact_integers_fit_types_exactly", exact_integers_fit_types_exactly},
    {"exact_integers_round_to_floats", exact_integers_round_to_floats},
    {"exact_integers_truncate_decimals", exact_integers_truncate_decimals},
    {"exact_integers_match_the_native_128_bit_type", exact_integers_match_the_native_128_bit_type},
    {"evaluate_runs_each_operation_on_bits", evaluate_runs_each_operation_on_bits},
    {"evaluate_reads_each_kind_as_its_c_type", evaluate_reads_each_kind_as_its_c_type},
    {"vectors_compute_as_their_components_do", vectors_compute_as_their_components_do},
    {"a_vector_traps_at_its_first_component_and_writes_nothing", a_vector_traps_at_its_first_component_and_writes_nothing},
    {"a_vector_operation_reads_its_sources_before_it_writes", a_vector_operation_reads_its_sources_before_it_writes},
    {"a_float_vectors_equality_is_ieee", a_float_vectors_equality_is_ieee},
    {"vector_conversions_trap_in_order", vector_conversions_trap_in_order},
    {"a_floats_register_is_whole_by_lanes_as_by_one", a_floats_register_is_whole_by_lanes_as_by_one},
    {"every_pair_of_eight_bits_is_worked_on_as_its_type", every_pair_of_eight_bits_is_worked_on_as_its_type},
    {"sixteen_bits_are_worked_on_as_their_type", sixteen_bits_are_worked_on_as_their_type},
    {"a_vectors_float_is_a_whole_register_by_lanes", a_vectors_float_is_a_whole_register_by_lanes},
    {"a_whole_run_adds_and_compares_as_its_loop_does", a_whole_run_adds_and_compares_as_its_loop_does},
    {"a_sum_traps_where_a_total_passes_its_type_and_comes_back", a_sum_traps_where_a_total_passes_its_type_and_comes_back},
    {"a_block_of_wide_integers_is_added_whole_only_where_it_can_be", a_block_of_wide_integers_is_added_whole_only_where_it_can_be},
    {"a_fill_writes_each_element_and_nothing_past_them", a_fill_writes_each_element_and_nothing_past_them},
    {"the_rounding_functions_are_exact_and_keep_a_zeros_sign", the_rounding_functions_are_exact_and_keep_a_zeros_sign},
    {"the_formula_functions_give_their_edge_table", the_formula_functions_give_their_edge_table},
    {"radians_and_degrees_round_their_constants_once", radians_and_degrees_round_their_constants_once},
    {"the_integer_functions_trap_as_division_does_and_keep_the_identity", the_integer_functions_trap_as_division_does_and_keep_the_identity},
    {"the_vector_functions_follow_their_formulas", the_vector_functions_follow_their_formulas},
    {"float32_functions_round_their_float64s", float32_functions_round_their_float64s},
    {"math_runs_with_no_fused_operation", math_runs_with_no_fused_operation},
    {"the_float32_transcendentals_agree_with_the_auditors_sample", the_float32_transcendentals_agree_with_the_auditors_sample},
    {"the_matrix_functions_give_21s_examples", the_matrix_functions_give_21s_examples},
    {"an_integer_matrix_of_determinant_one_inverts_exactly", an_integer_matrix_of_determinant_one_inverts_exactly},
    {"slerp_takes_its_three_branches", slerp_takes_its_three_branches},
    {"a_rotation_matrix_rotates_as_its_quaternion", a_rotation_matrix_rotates_as_its_quaternion},
    {"dominators_hold_on_random_graphs", dominators_hold_on_random_graphs},
};

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-assert") == 0)
    {
        return _deliberate_assert(argument_count);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-break-at") == 0)
    {
        return _deliberate_break_at();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-out-of-bounds") == 0)
    {
        return _deliberate_out_of_bounds();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-change-during-iteration") == 0)
    {
        return _deliberate_change_during_iteration();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-misaligned-block") == 0)
    {
        return _deliberate_misaligned_block();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-held-reference") == 0)
    {
        return _deliberate_held_reference();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-held-value") == 0)
    {
        return _deliberate_held_value();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-past-a-block") == 0)
    {
        return _deliberate_past_a_block();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-past-an-arrays-count") == 0)
    {
        return _deliberate_past_an_arrays_count();
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-past-an-arenas-block") == 0)
    {
        return _deliberate_past_an_arenas_block();
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
