#pragma once
// tests/api/cases.h - the cases of pyco-script-api-tests by the file that holds them, and what they share
// (programs.cpp): a host's files in memory, as the public API's source_files_t reads them, and a text compiled through
// the API.

#include "scalars/scalars.h"
#include "test/test.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/internal.h>

// A host's file: its path from the program's root and its text.
struct api_file_t
{
    const char *path;
    const char *text;
};

struct api_files_t
{
    const api_file_t *files;
    uint32_t count;
};

// `files` as the API reads a host's: a listing of each directory, and each file's text.
pyco_script::source_files_t source_files(const api_files_t *files);
pyco_script::text_t text_of(const char *text);
bool same_text(pyco_script::text_t text, const char *expected);
// The host says that it calls the program's `main`, whatever it gives, so it is used (W0203); before the first compile.
bool calls_main(pyco_script::host_t *host);
// `text` compiled by `compiler` as one file through compile_text (plans/003 09 R16), its status into `compiled`: the
// program, or null when it did not compile, which is printed with the compiler's diagnostics.
pyco_script::program_t *compile_printed(pyco_script::compiler_t *compiler, const char *text, const pyco_script::compile_options_t &options = {}, pyco_script::compiled_t *compiled = nullptr);

// holder_tests.cpp: what a dead value holds back (plans/007-boundary 07-8, AQ784).
void a_value_nothing_reads_holds_nothing_back(pyco_script::test::context_t *context);
void a_value_that_is_read_later_is_a_holder(pyco_script::test::context_t *context);
void a_value_beside_a_write_of_its_own_is_what_it_was(pyco_script::test::context_t *context);

// word_tests.cpp: what a host's function takes and gives a word at a time (plans/008-speed 04 U8, U9).
void every_number_comes_and_goes_as_it_is(pyco_script::test::context_t *context);
void every_number_lies_in_memory_as_it_is(pyco_script::test::context_t *context);
void a_remainder_by_a_constant_is_the_dividends(pyco_script::test::context_t *context);
void a_struct_as_small_as_a_handle_is_read_where_it_stands(pyco_script::test::context_t *context);
void what_a_host_gives_is_held_to_its_type(pyco_script::test::context_t *context);
void a_types_size_is_held_where_a_name_alone_says_it(pyco_script::test::context_t *context);

// compile_tests.cpp: compiling through the API, its diagnostics, an unsupported construct, and the float environment
// at compile (plans/003 09 R13).
void a_host_compiles_a_program_of_its_files(pyco_script::test::context_t *context);
// AQ252: one long string constant named n times compiles in time linear in the text.
void one_long_string_named_n_times_compiles_linearly(pyco_script::test::context_t *context);
// AQ254: a compile ends `refused` only when its allocator refused; types holding a map of themselves compile.
void a_compile_ends_refused_only_when_its_allocator_refuses(pyco_script::test::context_t *context);
void one_text_compiles_as_its_files_do(pyco_script::test::context_t *context);
void a_constants_steps_are_alike_under_every_option(pyco_script::test::context_t *context);
// AQ664: what a compile holds for a constant it keeps, against what 18 counts for it.
void a_kept_constant_costs_at_most_twice_what_it_counts(pyco_script::test::context_t *context);
void a_kept_constant_ends_at_the_memory_limit(pyco_script::test::context_t *context);
void a_compile_gives_every_byte_back_open(pyco_script::test::context_t *context);
void the_kernels_constants_keep_their_margin(pyco_script::test::context_t *context);
void diagnostics_read_back_as_structs_text_and_json(pyco_script::test::context_t *context);
void an_unsupported_construct_is_named(pyco_script::test::context_t *context);
void no_constant_is_run_beside_an_unsupported_construct(pyco_script::test::context_t *context);
void a_function_with_a_struct_is_found_by_no_host(pyco_script::test::context_t *context);
void a_methods_receiver_counts_toward_e9910(pyco_script::test::context_t *context);
void a_limit_of_an_instances_function_is_at_its_call(pyco_script::test::context_t *context);
void nested_optionals_compile_to_their_limit(pyco_script::test::context_t *context);
void a_method_is_found_by_no_host(pyco_script::test::context_t *context);
void a_distinct_scalar_is_called_as_its_base(pyco_script::test::context_t *context);
void a_function_with_an_enum_is_found_by_no_host(pyco_script::test::context_t *context);
void a_function_with_an_interface_is_a_hosts_to_call(pyco_script::test::context_t *context);
void compiling_runs_in_pycos_float_environment(pyco_script::test::context_t *context);
void a_compilation_and_its_run_never_default_to_the_heap(pyco_script::test::context_t *context);
void every_limit_is_decided_alike_at_both_levels(pyco_script::test::context_t *context);

// call_tests.cpp: lookup and calls, the boundary, write-backs, traps with their stacks and positions (R15), the
// interrupt, the limits between entries, and a refusal anywhere in the API.
void a_program_of_no_function_is_made(pyco_script::test::context_t *context);
void a_lookup_checks_the_signature(pyco_script::test::context_t *context);
void a_call_runs_and_writes_back(pyco_script::test::context_t *context);
void a_call_checks_its_arguments(pyco_script::test::context_t *context);
void a_trap_reads_back_with_its_stack(pyco_script::test::context_t *context);
void a_trap_carries_its_message(pyco_script::test::context_t *context);
void a_run_allocator_holds_the_runs_strings(pyco_script::test::context_t *context);
void an_arena_caps_a_runs_strings(pyco_script::test::context_t *context);
void an_arena_keeps_the_allocator_contract(pyco_script::test::context_t *context);
void a_trap_after_multibyte_characters_renders_the_diagnostics_column(pyco_script::test::context_t *context);
void a_trap_inside_a_built_in_value_is_its_callers(pyco_script::test::context_t *context);
void a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden(pyco_script::test::context_t *context);
void an_interrupt_from_another_thread_stops_a_run(pyco_script::test::context_t *context);
void one_program_runs_on_two_threads_at_once(pyco_script::test::context_t *context);
void limits_change_between_entries(pyco_script::test::context_t *context);
void a_refusal_anywhere_in_the_api_ends_clean(pyco_script::test::context_t *context);
void a_refusal_anywhere_in_a_failing_compile_ends_clean(pyco_script::test::context_t *context);
// The checker's refusal sweep in five parts (plans/005-data 08 R22, AQ269).
void a_refusal_in_the_checkers_messages_ends_clean(pyco_script::test::context_t *context);
void a_refusal_in_the_checkers_optional_paths_ends_clean_at_even_fillers(pyco_script::test::context_t *context);
void a_refusal_in_the_checkers_optional_paths_ends_clean_at_odd_fillers(pyco_script::test::context_t *context);
void a_refusal_in_the_checkers_array_paths_ends_clean_at_even_fillers(pyco_script::test::context_t *context);
void a_refusal_in_the_checkers_array_paths_ends_clean_at_odd_fillers(pyco_script::test::context_t *context);
void a_refused_listing_ends_the_compile_refused_whatever_the_host_answers(pyco_script::test::context_t *context);

// host_tests.cpp and host_layout_tests.cpp: what a host offers its scripts (plans/007-boundary 01).
void a_program_over_a_host_ends_as_its_twin(pyco_script::test::context_t *context);
void a_handle_is_copied_compared_and_kept(pyco_script::test::context_t *context);
void a_program_records_what_it_uses_of_its_host(pyco_script::test::context_t *context);
void a_host_refuses_what_the_specification_does(pyco_script::test::context_t *context);
// function_tests.cpp (plans/007-boundary 02)
void a_host_offers_functions_by_plain_rows(pyco_script::test::context_t *context);
void a_rows_text_is_read_as_a_signatures(pyco_script::test::context_t *context);
void a_host_refuses_what_no_function_is(pyco_script::test::context_t *context);
void a_refusal_while_functions_are_offered_ends_clean(pyco_script::test::context_t *context);
void a_hosts_function_makes_and_reads_values(pyco_script::test::context_t *context);
void a_program_is_held_to_its_hosts_functions(pyco_script::test::context_t *context);
void a_functions_type_is_its_signature(pyco_script::test::context_t *context);
void typed_functions_take_and_give_every_value(pyco_script::test::context_t *context);
void a_property_raises_the_traps_it_is_given(pyco_script::test::context_t *context);
// nested_tests.cpp: an entry a host's function starts inside the one that called it.
void an_entry_stands_inside_another(pyco_script::test::context_t *context);
void a_state_is_read_again_after_an_entry_inside(pyco_script::test::context_t *context);
void a_copy_kept_inside_an_entry_stands(pyco_script::test::context_t *context);

// taken_tests.cpp: what a host's function takes out of a state that its script is writing.
void what_a_host_takes_of_a_state_stays_as_it_was(pyco_script::test::context_t *context);
void what_no_reference_was_made_into_is_shared(pyco_script::test::context_t *context);

// work_tests.cpp: an entry's work budget, what `spent` says, and whose budget holds what.
void a_work_budget_ends_an_entry_where_its_work_passes_it(pyco_script::test::context_t *context);
void a_budget_says_which_ran_out(pyco_script::test::context_t *context);
void an_entry_inside_another_spends_its_work(pyco_script::test::context_t *context);
void a_loop_ends_at_the_step_that_is_refused(pyco_script::test::context_t *context);
void a_loop_over_an_array_ends_as_its_plain_form(pyco_script::test::context_t *context);
void a_batch_is_held_to_its_work_at_each_element(pyco_script::test::context_t *context);
void what_a_host_makes_is_worked_for(pyco_script::test::context_t *context);
void a_row_over_a_whole_array_stops_before_it_writes(pyco_script::test::context_t *context);
void a_text_of_separators_ends_within_a_piece(pyco_script::test::context_t *context);
void a_refused_table_of_pages_ends_what_it_is_for(pyco_script::test::context_t *context);
void an_entry_inside_another_is_given_texts(pyco_script::test::context_t *context);
// entry_tests.cpp: a host's call of a script's function, every value by its address.
void a_function_is_found_by_its_signature(pyco_script::test::context_t *context);
void a_reasons_text_ends_in_a_nul(pyco_script::test::context_t *context);
void an_entry_takes_and_gives_every_kind_of_value(pyco_script::test::context_t *context);
void an_entry_is_refused_before_it_runs(pyco_script::test::context_t *context);
void an_entry_inside_another_takes_what_it_was_lent(pyco_script::test::context_t *context);
void what_an_entry_gave_stands_until_the_next_has_ended(pyco_script::test::context_t *context);
void a_program_lives_while_what_it_gave_stands(pyco_script::test::context_t *context);

// keeping_tests.cpp: whose a string, an array or a map is once it has crossed to a host and back.
void what_a_script_fills_is_the_contexts_or_its_hosts(pyco_script::test::context_t *context);
void what_is_lent_for_writing_is_held_as_its_host_says(pyco_script::test::context_t *context);
void what_a_host_makes_is_for_the_next_entry(pyco_script::test::context_t *context);
void what_a_host_makes_of_another_program_holds_it(pyco_script::test::context_t *context);
void what_a_host_owns_outlives_the_entry_around(pyco_script::test::context_t *context);
void what_is_read_out_of_a_result_is_the_contexts(pyco_script::test::context_t *context);
void what_is_made_between_entries_is_the_contexts(pyco_script::test::context_t *context);
void a_function_is_found_by_each_parameters_mode(pyco_script::test::context_t *context);
void a_call_grows_with_what_it_is_lent(pyco_script::test::context_t *context);

// crossing_tests.cpp: a value of every type through every mode of an entry.
void an_optional_without_a_value_holds_nothing(pyco_script::test::context_t *context);
void bytes_of_no_value_change_no_answer(pyco_script::test::context_t *context);
void every_type_crosses_by_every_mode(pyco_script::test::context_t *context);
void drawn_types_cross_by_every_mode(pyco_script::test::context_t *context);

// seed_tests.cpp: the seed a host gives its context's maps.
void a_hosts_seed_changes_no_output(pyco_script::test::context_t *context);
void a_hosts_key_holds_no_secret_of_the_hashs(pyco_script::test::context_t *context);
// bare_tests.cpp: programs with little or nothing to call.
void a_root_with_nothing_to_call_is_as_one_with_a_main(pyco_script::test::context_t *context);
void what_a_type_is_costs_no_more_with_its_depth(pyco_script::test::context_t *context);
// own_tests.cpp: values of a script's types in the host's own memory.
void a_hosts_own_values_are_what_was_done_to_them(pyco_script::test::context_t *context);
void a_hosts_own_value_begins_as_its_fields_do(pyco_script::test::context_t *context);
void a_types_default_takes_its_sources_room(pyco_script::test::context_t *context);
void a_hosts_own_value_is_written_over_by_its_own_part(pyco_script::test::context_t *context);
void a_hosts_own_value_is_held_to_its_type(pyco_script::test::context_t *context);
void a_hosts_struct_stands_for_a_scripts(pyco_script::test::context_t *context);
void a_hosts_own_value_is_its_programs_and_its_contexts(pyco_script::test::context_t *context);
void a_state_that_an_entry_was_lent_stays_until_it_returns(pyco_script::test::context_t *context);
void a_functions_own_copy_is_written_as_its_hosts_values_are(pyco_script::test::context_t *context);
void what_the_context_holds_is_not_its_hosts_to_let_go(pyco_script::test::context_t *context);

// expected_tests.cpp: the entry points a host expects.
void what_a_host_expects_is_what_it_finds(pyco_script::test::context_t *context);
void what_a_host_expects_is_held_to_its_rules(pyco_script::test::context_t *context);
void typed_entries_take_and_give_every_type(pyco_script::test::context_t *context);
void a_batch_is_a_loop_of_calls(pyco_script::test::context_t *context);
void a_batchs_elements_are_apart_as_their_bytes_are(pyco_script::test::context_t *context);
void a_batch_ends_at_its_element(pyco_script::test::context_t *context);
void a_batch_is_refused_before_its_first_element(pyco_script::test::context_t *context);
void a_batch_reads_no_element_before_its_turn(pyco_script::test::context_t *context);
void a_batch_grows_with_what_it_is_lent(pyco_script::test::context_t *context);
void a_batch_says_why_while_all_of_it_stands(pyco_script::test::context_t *context);
void a_host_declares_its_events(pyco_script::test::context_t *context);
void an_event_is_told_in_its_order(pyco_script::test::context_t *context);
void an_event_starts_nothing_and_raises_nothing(pyco_script::test::context_t *context);
void a_program_is_held_to_its_hosts_events(pyco_script::test::context_t *context);
void a_host_registers_its_annotations(pyco_script::test::context_t *context);
void an_annotation_marks_the_entry_points(pyco_script::test::context_t *context);
void a_host_reads_what_a_program_declares(pyco_script::test::context_t *context);
void drawn_declarations_are_told_as_written(pyco_script::test::context_t *context);
void a_type_named_once_is_told(pyco_script::test::context_t *context);
void a_default_no_program_holds_is_said(pyco_script::test::context_t *context);
void what_no_program_holds_whole_is_listed_small(pyco_script::test::context_t *context);
void a_large_constant_of_a_hosts_is_read_by_its_parts(pyco_script::test::context_t *context);
void a_program_is_the_same_over_what_it_does_not_name(pyco_script::test::context_t *context);
void a_program_may_leave_its_declarations_out(pyco_script::test::context_t *context);
void questions_about_nothing_have_no_answer(pyco_script::test::context_t *context);
void a_listing_broken_is_refused(pyco_script::test::context_t *context);
void a_value_crosses_by_the_names_of_its_parts(pyco_script::test::context_t *context);
void a_value_crosses_whole_or_not_at_all(pyco_script::test::context_t *context);
void a_value_that_cannot_cross_says_why(pyco_script::test::context_t *context);
void a_wrong_byte_crosses_nowhere(pyco_script::test::context_t *context);
void a_value_crosses_inside_an_entry_of_its_context(pyco_script::test::context_t *context);
void a_value_nests_as_deep_as_its_data(pyco_script::test::context_t *context);
void drawn_values_cross_as_the_rules_say(pyco_script::test::context_t *context);
void a_crossing_grows_with_what_it_carries(pyco_script::test::context_t *context);
void a_listing_grows_with_what_it_lists(pyco_script::test::context_t *context);
void a_script_gives_its_host_every_function(pyco_script::test::context_t *context);
void a_batch_of_a_function_with_no_source_tells_its_element(pyco_script::test::context_t *context);
void a_batch_holds_what_a_call_does(pyco_script::test::context_t *context);
void an_element_leaves_nothing_in_its_frame(pyco_script::test::context_t *context);
void typed_batches_run_over_each(pyco_script::test::context_t *context);
void a_hosts_struct_is_held_where_an_entry_is_found(pyco_script::test::context_t *context);
void a_hosts_own_values_are_lent_as_its_types_say(pyco_script::test::context_t *context);

// program_tests.cpp: a value given to an entry of another program than its own.
void a_value_is_its_programs(pyco_script::test::context_t *context);
void a_hosts_function_gives_values_of_its_callers_program(pyco_script::test::context_t *context);

// range_tests.cpp: what an entry is lent beside what it writes, against a map of the host's bytes.
void an_entrys_ranges_are_apart_as_their_bytes_are(pyco_script::test::context_t *context);
// function_tests.cpp's own `spot_t`, in a module that has typed_tests.cpp's: `other_spot`, and a function that gives an
// array of them.
bool offer_another_spot(pyco_script::module_t scene);
void a_handle_names_by_name(pyco_script::test::context_t *context);
void a_hosts_function_writes_an_element(pyco_script::test::context_t *context);
void a_host_is_closed_by_its_first_compile(pyco_script::test::context_t *context);
void a_hosts_modules_name_each_others_types(pyco_script::test::context_t *context);
void a_note_writes_a_hosts_declaration_out(pyco_script::test::context_t *context);
void a_refusal_while_a_host_is_offered_ends_clean(pyco_script::test::context_t *context);
void one_host_serves_two_compiles_at_once(pyco_script::test::context_t *context);
void a_hosts_types_are_laid_out_as_cpp_lays_them(pyco_script::test::context_t *context);

// api/fuzz_tests.cpp: random operations over pools of compilers, programs and contexts, interrupted at random (R9), and
// a call into a mutant judged as the mutant runs (AQ41), and the oracle that ends unpaid work before the VM (R10).
void api_operations_fuzzed(pyco_script::test::context_t *context);
void a_call_into_a_mutant_is_judged_as_it_runs(pyco_script::test::context_t *context);
void the_oracle_ends_unpaid_work_before_the_vm(pyco_script::test::context_t *context);

// limit_tests.cpp: what a call asks before it is made, and an interrupt from another thread (plans/008-speed 03 T13,
// T14).
void a_call_asks_its_depth_then_its_step(pyco_script::test::context_t *context);
void a_frames_memory_is_its_own_by_each_way(pyco_script::test::context_t *context);
void an_interrupt_ends_one_entry(pyco_script::test::context_t *context);
void an_entry_leaves_the_one_around_it_its_own_limit(pyco_script::test::context_t *context);
// A program whose `main` takes an int and gives one, and how it is run (`ends_as_its_plain_form`, inlined_tests.cpp).
struct run_shape_t
{
    const char *name;
    const char *text;
    int32_t given[4]; // main's argument, each of `given_count`
    uint32_t given_count;
    uint32_t inlined; // the least calls taken into its functions, together
    uint32_t depth;   // the limits of depth tried, from 1
};
void ends_as_its_plain_form(pyco_script::test::context_t *context, pyco_script::compiler_t *compiler, const run_shape_t &shape);
void inlined_calls_end_as_calls_do(pyco_script::test::context_t *context);
void a_way_not_taken_asks_for_no_memory(pyco_script::test::context_t *context);
void a_taken_call_asks_for_no_memory(pyco_script::test::context_t *context);

// scalar_tests.cpp: what an entry is given by value, and where it may lie (plans/008-speed 03 T15).
void what_is_given_by_value_is_read_before_anything_is_written(pyco_script::test::context_t *context);
