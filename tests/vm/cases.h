#pragma once
// tests/vm/cases.h - the cases of pyco-script-vm-tests that live outside run_tests.cpp, by the file that holds them,
// and the programs they share (programs.cpp): hand-built ones, as the bytecode suite builds them, and ones compiled
// from text and generated, as the codegen suite generates them.

#include "../bytecode/cases.h"
#include "../ir/programs.h"
#include "differential/differential.h"

#include <pyco-script/src/vm/vm.h>

// build_unverified() of the bytecode suite's, then verified into `program`, its scratch from the heap; false when an
// allocator refused, a limit was passed, or the verifier rejected it, which is printed with its rule and place.
bool verify_hand(const pyco_script::allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, pyco_script::bytecode::verified_program_t *program, const hand_memory_t *memory = nullptr);
// `text`, its one file main.pyco with `main` required, built into the IR, optimized when asked, and generated into
// `program`, with debug info when asked; false, printed, when any step did not hold. The caller destroys both.
bool generate_text(pyco_script::test::context_t *context, const char *text, bool optimized, bool debug, built_program_t *built, pyco_script::bytecode::verified_program_t *program);
// Whether `program`, as codegen verified it, verifies again with the pins' audit on (06 R43): its counts held to the
// walk they replaced at every row.
bool verifies_audited(pyco_script::test::context_t *context, const pyco_script::bytecode::verified_program_t *program, const char *name);
// The callable function named `name`; UINT32_MAX when there is none.
uint32_t function_named(const pyco_script::bytecode::verified_program_t *program, const char *name);
// Whether `function` of `program` runs on the VM as the trusting evaluator runs it, under `limits`, printed when not:
// differential::vm_alike, as a host runs it, and from one register moving the stacks at every call.
bool vm_runs_alike(pyco_script::test::context_t *context, const pyco_script::bytecode::verified_program_t *program, uint32_t function, pyco_script::core::view_t<const uint64_t> arguments, const pyco_script::evaluator::limits_t &limits, const char *name);

// row_tests.cpp: the VM's dispatch against the table, and every row of it held to the evaluator on samples.
void the_vms_codes_are_the_tables(pyco_script::test::context_t *context);
void every_row_runs_as_the_evaluator_runs_it(pyco_script::test::context_t *context);

// memory_tests.cpp: the frames' memory, on the bytecode suite's struct program.
void struct_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
// The bytecode suite's function value program (plans/006-abstraction 01 R1, R5, AQ379, AQ381): (40, 22, 9), the VM's
// and the evaluator's alike, the stacks moved at every call among the VM's runs.
void function_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void interface_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void a_released_block_releases_what_it_holds(pyco_script::test::context_t *context);
void a_count_stops_far_under_its_mark(pyco_script::test::context_t *context);
// The bytecode suite's `sort_by` program (006/01 R13): (20, 10, 20), the VM's and the evaluator's alike.
void sort_by_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void a_round_over_an_array_begins_at_any_counter(pyco_script::test::context_t *context);
void enum_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void optional_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void some_from_its_own_value_keeps_it(pyco_script::test::context_t *context);
void string_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void array_programs_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void a_bound_decides_its_trap_before_a_copy(pyco_script::test::context_t *context);
void text_forms_write_as_the_evaluator_writes_them(pyco_script::test::context_t *context);
void a_hosts_types_write_and_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void a_distinct_types_form_in_a_cycle_of_forms_writes_and_is_held(pyco_script::test::context_t *context);
void a_trap_message_is_copied_out_as_the_evaluator_reads_it(pyco_script::test::context_t *context);
void strings_are_released_at_every_exit(pyco_script::test::context_t *context);
void a_string_assigned_to_itself_keeps_it(pyco_script::test::context_t *context);
void appends_in_a_loop_scale_linearly(pyco_script::test::context_t *context);
void reserves_of_one_more_scale_linearly(pyco_script::test::context_t *context);
void reserves_at_the_bound_run_alike(pyco_script::test::context_t *context);
void strings_functions_scale_linearly(pyco_script::test::context_t *context);
void strings_results_share_their_text(pyco_script::test::context_t *context);
void appends_grow_their_room_by_doubling(pyco_script::test::context_t *context);
void pushes_grow_their_room_by_doubling(pyco_script::test::context_t *context);
// charge_tests.cpp: the charging VM's charges counted by hand (plans/006-abstraction 04 R24 to R28).
void a_struct_keys_bytes_are_its_parts(pyco_script::test::context_t *context);
void a_lone_counted_value_owes_its_count(pyco_script::test::context_t *context);
void elements_charged_by_their_number_owe_no_count(pyco_script::test::context_t *context);
void a_row_over_a_whole_array_is_charged_its_elements(pyco_script::test::context_t *context);
void a_run_holds_at_most_twice_what_it_counts(pyco_script::test::context_t *context);
void a_block_counts_what_its_layout_says(pyco_script::test::context_t *context);
void a_lookup_among_keys_of_one_place_is_charged_its_probes(pyco_script::test::context_t *context);
void a_walk_past_dead_entries_is_charged_them(pyco_script::test::context_t *context);
void a_compactions_placements_are_charged_their_probes(pyco_script::test::context_t *context);
void a_growths_placements_are_charged_their_probes(pyco_script::test::context_t *context);
void a_reversal_in_place_is_charged_its_swapped_bytes(pyco_script::test::context_t *context);
void every_arrival_counts_its_stretch(pyco_script::test::context_t *context);
void a_stretch_is_counted_where_it_is_entered(pyco_script::test::context_t *context);
void a_run_counts_the_same_again(pyco_script::test::context_t *context);
void a_block_made_is_charged_where_the_count_is_held(pyco_script::test::context_t *context);
void a_rows_own_trap_stands_over_its_blocks_made(pyco_script::test::context_t *context);
void reads_far_apart_are_told_by_their_pages(pyco_script::test::context_t *context);
// tests/vm/map_tests.cpp: a map's block (plans/005-data 07).
void inserts_grow_a_maps_block_by_doubling(pyco_script::test::context_t *context);
void a_queue_holds_its_level_and_allocates_nothing_more(pyco_script::test::context_t *context);

// host_tests.cpp: a call of a host's function (plans/007-boundary 02).
void a_host_takes_and_gives_every_value_in_every_way(pyco_script::test::context_t *context);
void what_a_host_breaks_ends_the_entry(pyco_script::test::context_t *context);
void a_host_gives_as_many_results_as_a_call_has(pyco_script::test::context_t *context);
void what_a_host_makes_lasts_as_long_as_its_call(pyco_script::test::context_t *context);
void a_hosts_call_grows_with_what_crosses_it(pyco_script::test::context_t *context);
void a_refusal_inside_a_hosts_call_ends_clean(pyco_script::test::context_t *context);
void a_running_context_answers_its_host(pyco_script::test::context_t *context);
void the_evaluator_calls_a_host_as_the_vm_does(pyco_script::test::context_t *context);
void a_host_that_answers_anything_is_met_alike(pyco_script::test::context_t *context);
void items_grouped_through_a_binding_grow_their_list_by_doubling(pyco_script::test::context_t *context);
void each_map_allocation_refused_ends_out_of_memory(pyco_script::test::context_t *context);
void constants_of_each_nesting_read_with_no_allocation(pyco_script::test::context_t *context);
void a_position_naming_no_entry_traps_alike(pyco_script::test::context_t *context);
void a_constant_map_is_read_in_place(pyco_script::test::context_t *context);
void positions_name_the_vms_entries_alike(pyco_script::test::context_t *context);
void a_shared_blocks_position_is_its_own_after_a_copy(pyco_script::test::context_t *context);
void a_found_position_is_its_own_after_a_copy(pyco_script::test::context_t *context);
void a_shared_blocks_value_is_bound_after_a_copy(pyco_script::test::context_t *context);
void equal_keys_hash_alike(pyco_script::test::context_t *context);
void a_collided_key_set_spreads_under_another_seed(pyco_script::test::context_t *context);
void a_written_constant_map_takes_the_runs_seed(pyco_script::test::context_t *context);
void a_run_the_cap_ends_is_told_from_a_difference(pyco_script::test::context_t *context);
void a_run_the_work_ends_is_told_from_a_difference(pyco_script::test::context_t *context);
void each_rows_unpaid_work_is_its_formula(pyco_script::test::context_t *context);
void every_row_says_what_pays_its_work(pyco_script::test::context_t *context);
void every_row_says_what_it_retains(pyco_script::test::context_t *context);
void retaining_rows_are_the_irs_copies(pyco_script::test::context_t *context);
void an_element_is_written_through_its_reference(pyco_script::test::context_t *context);
void a_targets_parts_come_before_its_values(pyco_script::test::context_t *context);
void a_step_writes_its_optional_where_it_stands(pyco_script::test::context_t *context);
void a_spent_count_ends_the_run_at_its_walk(pyco_script::test::context_t *context);
void a_deep_comparison_refused_ends_out_of_memory(pyco_script::test::context_t *context);
// R43: every pair of references 09 and 11 allow, through a local, a field and a `&mutable` parameter, verified and run
// alike at both levels; each overlapping one refused by the checker.
void allowed_element_pairs_verify_and_run_alike(pyco_script::test::context_t *context);
void two_places_of_one_array_go_to_one_call_as_11_says(pyco_script::test::context_t *context);
void a_type_that_holds_itself_has_a_text_from_each_type_of_its_cycle(pyco_script::test::context_t *context);
void every_method_of_a_container_goes_through_an_optional_step(pyco_script::test::context_t *context);
void a_containers_step_beside_what_a_program_does(pyco_script::test::context_t *context);
void a_step_reaches_its_optionals_value_in_place(pyco_script::test::context_t *context);
void a_steps_write_leaves_the_other_holders(pyco_script::test::context_t *context);
void a_step_that_traps_leaves_what_its_method_did(pyco_script::test::context_t *context);
void a_step_finds_its_place_again_only_after_a_write(pyco_script::test::context_t *context);
void the_value_of_none_traps(pyco_script::test::context_t *context);
void a_container_lives_while_an_element_of_it_is_lent(pyco_script::test::context_t *context);
void a_value_is_what_it_was_where_it_is_written(pyco_script::test::context_t *context);
void a_span_gives_what_its_array_gives(pyco_script::test::context_t *context);
void an_elements_place_is_found_last(pyco_script::test::context_t *context);

// vm/step_tests.cpp: what a `?.` step names, by the value's type and the step's place.
void a_step_names_what_a_plain_selector_names(pyco_script::test::context_t *context);
void a_named_types_own_method_is_found_wherever_it_is_called(pyco_script::test::context_t *context);
// `text`'s `f(1)` at O0 and optimized, the VM's run held to the evaluator's in both stack modes, and to `result`, or to
// `trap` (memory_tests.cpp).
void runs_to(pyco_script::test::context_t *context, const char *name, const char *text, uint64_t result, pyco_script::bytecode::trap_t trap);
void an_empty_optional_string_constant_keeps_its_word_zero(pyco_script::test::context_t *context);
void an_empty_optional_string_in_a_program_array_keeps_its_word_zero(pyco_script::test::context_t *context);
void a_counted_slot_reads_zero_at_every_entry(pyco_script::test::context_t *context);
void a_constants_place_is_read_in_place(pyco_script::test::context_t *context);
void a_return_releases_a_slot_whose_first_word_is_zero(pyco_script::test::context_t *context);
void deep_records_compare_as_the_evaluator_compares_them(pyco_script::test::context_t *context);
void frames_memory_crosses_chunks_and_comes_back(pyco_script::test::context_t *context);
void a_fixed_array_of_none_is_no_counted_slot(pyco_script::test::context_t *context);
void a_frames_memory_is_open_to_its_last_byte(pyco_script::test::context_t *context);
void narrow_fields_load_as_the_evaluator_loads_them(pyco_script::test::context_t *context);
void plain_records_compare_every_byte(pyco_script::test::context_t *context);
void a_record_copied_over_its_arrays_holder_runs_alike(pyco_script::test::context_t *context);
void field_references_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
// Each engine's worst cost of a step, `--step-costs` (row_tests.cpp, limit_tests.cpp): the most nanoseconds of this
// thread's processor time, and what took it.
struct step_cost_t
{
    double nanoseconds;
    const char *what;
};
struct step_costs_t
{
    step_cost_t evaluator;
    step_cost_t vm;
};
extern bool step_costs_asked; // set by the suite's main for `--step-costs`
void keep_step_cost(step_cost_t *cost, double nanoseconds, const char *what);
void step_costs_are_measured_when_asked(pyco_script::test::context_t *context);
// limit_tests.cpp: the control rows' cost of a step, per step over the limit cases' functions and the widest windows.
void calls_and_steps_cost(pyco_script::test::context_t *context, step_costs_t *costs);

// limit_tests.cpp: calls, the host's limits and the interrupt, traps as values, the stacks' growth and refusals.
void calls_and_limits_run_as_the_evaluator_runs_them(pyco_script::test::context_t *context);
void a_zero_budget_is_no_budget(pyco_script::test::context_t *context);
void an_interrupt_stops_the_next_step_or_call(pyco_script::test::context_t *context);
void an_interrupt_stops_a_comparison_within_a_pair(pyco_script::test::context_t *context);
void a_sort_is_charged_before_it_starts(pyco_script::test::context_t *context);
void a_trap_keeps_its_call_stack(pyco_script::test::context_t *context);
void the_stacks_grow_to_the_limit_and_no_further(pyco_script::test::context_t *context);
void no_frame_lies_across_a_pages_end(pyco_script::test::context_t *context);
void a_refused_frame_traps_out_of_memory(pyco_script::test::context_t *context);
void a_refusal_anywhere_in_the_vm_ends_clean(pyco_script::test::context_t *context);
void every_allocating_row_is_refused_at_its_row(pyco_script::test::context_t *context);
void debug_builds_poison_a_new_frame(pyco_script::test::context_t *context);

// stack_tests.cpp: the C++ stack a run takes, constant in the script's depth, and fib(30)'s time, printed.
void the_cpp_stack_is_constant_in_the_depth(pyco_script::test::context_t *context);
void a_deep_trees_walks_take_a_stack_constant_in_its_depth(pyco_script::test::context_t *context);
void fib_30_is_timed(pyco_script::test::context_t *context);
void an_entry_is_timed(pyco_script::test::context_t *context);

// float_tests.cpp: each entry in Pyco Script's float environment, whatever the host's, and the host's back after it.
void entries_run_in_pycos_float_environment(pyco_script::test::context_t *context);
// And a float64 past float32's range narrowed at run time: an infinity of its sign, never a trap (005/11 R12).
void a_float64_past_float32s_range_narrows_to_an_infinity(pyco_script::test::context_t *context);

// assert_tests.cpp: what `--deliberate-<what>` runs, a verified block changed in place so the VM's debug net traps:
// `unknown-code`, `unknown-extended-code`, `noncanonical-immediate` or `noncanonical-result`. Returns only in a build
// with asserts off, 1, or 2 when `what` names none.
int deliberate_vm_assert(const char *what);
// What `--deliberate-past-a-frame` runs (AQ586, memory_tests.cpp): a frame's memory read one byte past its last slot.
int deliberate_past_a_frame();
// What `--deliberate-past-a-constants-place` runs (R16's ruling 9, memory_tests.cpp): a struct constant's place read
// one byte past the constant, where the block holds the next one's.
int deliberate_past_a_constants_place();

// vm/destination_tests.cpp: rows whose destination is one of their operands.
void a_row_writes_what_it_reads(pyco_script::test::context_t *context);
void a_vectors_row_writes_what_it_reads(pyco_script::test::context_t *context);

// case_tests.cpp: a case's payload read and made where it lies (plans/008-speed 02 S15).
void a_payload_is_read_and_made_where_it_lies(pyco_script::test::context_t *context);
void a_payloads_enum_is_held_while_it_is_read(pyco_script::test::context_t *context);
