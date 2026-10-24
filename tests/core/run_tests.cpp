// core/run_tests.cpp - pyco-core-tests: the macros of pyco/src/internal.h and the build settings they and the VM depend
// on, and the table of every case in the suite (the allocation cases are core/allocation_tests.cpp).
// `pyco-core-tests --deliberate-assert` fails a PYCO_ASSERT on purpose and `--deliberate-break-at` reaches a tracking
// allocator's break_at; ctest entries run each under lldb and check the report and the trap (tests/CMakeLists.txt).

#include "cases.h"

#include <pyco/src/internal.h>

#include <string.h>

using namespace pyco;

// ---- PYCO_COUNT_OF --------------------------------------------------------------------------------------------------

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
    static_assert(PYCO_COUNT_OF(bytes) == 5, "PYCO_COUNT_OF is a constant expression");
    PYCO_CHECK_EQUAL(context, PYCO_COUNT_OF(bytes), 5);
    PYCO_CHECK_EQUAL(context, PYCO_COUNT_OF(pairs), 3);
    PYCO_CHECK_EQUAL(context, PYCO_COUNT_OF(names), 2);
    PYCO_CHECK_EQUAL(context, PYCO_COUNT_OF(grid), 2);
    PYCO_CHECK_EQUAL(context, PYCO_COUNT_OF(grid[0]), 3);
}

// ---- PYCO_UNUSED ----------------------------------------------------------------------------------------------------

// A parameter the signature needs and the body does not, which is what PYCO_UNUSED is for. The check is that this file
// builds under -Wunused-parameter and -Werror.
static int32_t _first_of(int32_t first, int32_t second)
{
    PYCO_UNUSED(second); // the pair's signature is the point of the case; only the first value is wanted
    return first;
}

static void unused_marks_a_parameter(test::context_t *context)
{
    PYCO_CHECK_EQUAL(context, _first_of(4, 5), 4);
}

// ---- PYCO_ASSERT ----------------------------------------------------------------------------------------------------

// PYCO_TEST_EXPECTS_ASSERTS comes from the build type alone (tests/CMakeLists.txt), not from the PYCO_ASSERTS option, so
// a preset that turns asserts on in a release build, or off in any other, fails here.
static void assert_setting_matches_the_build(test::context_t *context)
{
    PYCO_CHECK_EQUAL(context, PYCO_ASSERTS, PYCO_TEST_EXPECTS_ASSERTS);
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
    PYCO_ASSERT(_count_and_hold(&evaluations), "a condition that holds");
    PYCO_CHECK_EQUAL(context, evaluations, PYCO_TEST_EXPECTS_ASSERTS ? 1u : 0u);
    // `limit` is read only by the assert below. With asserts off this still builds under -Werror, because a disabled
    // assert keeps its condition compiled, and so counts it as a use.
    int32_t limit = 3;
    PYCO_ASSERT(limit > 0, "the limit is positive");
}

// What `--deliberate-assert` runs. The return is reached only in a build with asserts off.
static int32_t _deliberate_assert(int32_t argument_count)
{
    PYCO_ASSERT(argument_count < 0, "this assert fails on purpose");
    return 3;
}

// ---- floating point -------------------------------------------------------------------------------------------------

// No fused multiply-add (cmake/pyco_flags.cmake, -ffp-contract=off). With a = 1 + 2^-12 and c = 1 + 2^-11, the exact
// a * a is 1 + 2^-11 + 2^-24, which float32 rounds to c, so separate operations give a * a - c == 0. A fused
// multiply-subtract rounds only once, at the end, and gives 2^-24. float64 the same, at 2^-27. The inputs pass through
// a volatile so the compiler can't fold the expressions away.
static void float_arithmetic_is_not_contracted(test::context_t *context)
{
    volatile float32_t single_input = 1.0f + 0x1p-12f;
    float32_t single = single_input;
    PYCO_CHECK_EQUAL(context, single * single - (1.0f + 0x1p-11f), 0.0f);
    volatile float64_t double_input = 1.0 + 0x1p-27;
    float64_t precise = double_input;
    PYCO_CHECK_EQUAL(context, precise * precise - (1.0 + 0x1p-26), 0.0);
}

// What `--deliberate-break-at` runs: allocation 2 of a tracker with break_at 2 traps.
static int32_t _deliberate_break_at()
{
    core::tracking_allocator_t tracking = {.break_at = 2};
    allocator_t view = core::allocator_of(&tracking);
    void *first = core::allocate(&view, 8);
    void *second = core::allocate(&view, 8);
    PYCO_UNUSED(second); // allocation 2 traps, so this is never reached
    core::free(&view, first, 8);
    core::destroy(&tracking);
    return 3;
}

// ---- the table ------------------------------------------------------------------------------------------------------

static const test::case_t CASES[] = {
    {"count_of_counts_elements", count_of_counts_elements},
    {"unused_marks_a_parameter", unused_marks_a_parameter},
    {"assert_setting_matches_the_build", assert_setting_matches_the_build},
    {"assert_evaluates_its_condition_only_when_on", assert_evaluates_its_condition_only_when_on},
    {"float_arithmetic_is_not_contracted", float_arithmetic_is_not_contracted},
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
    {"tracking_survives_churn", tracking_survives_churn},
    {"tracking_fills_freed_memory", tracking_fills_freed_memory},
    {"case_allocator_is_tracked", case_allocator_is_tracked},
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
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
