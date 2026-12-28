// tests/api/run_tests.cpp - pyco-script-api-tests: the public API (pyco-script/pyco_script.h, plans/003 09 R6):
// compiling a host's files with its diagnostics, finding and calling functions with checked arguments, traps read back
// with their stacks and positions, the interrupt and the limits, the float environment at compile, and a refusal
// anywhere in it. Each case's table row is here; the cases themselves are in the files cases.h names.

#include "cases.h"

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"a_host_compiles_a_program_of_its_files", a_host_compiles_a_program_of_its_files},
    {"one_long_string_named_n_times_compiles_linearly", one_long_string_named_n_times_compiles_linearly, true},
    {"a_compile_ends_refused_only_when_its_allocator_refuses", a_compile_ends_refused_only_when_its_allocator_refuses},
    {"one_text_compiles_as_its_files_do", one_text_compiles_as_its_files_do},
    {"a_constants_steps_are_alike_under_every_option", a_constants_steps_are_alike_under_every_option},
    {"a_kept_constant_costs_at_most_twice_what_it_counts", a_kept_constant_costs_at_most_twice_what_it_counts},
    {"a_kept_constant_ends_at_the_memory_limit", a_kept_constant_ends_at_the_memory_limit},
    {"a_compile_gives_every_byte_back_open", a_compile_gives_every_byte_back_open},
    {"the_kernels_constants_keep_their_margin", the_kernels_constants_keep_their_margin},
    {"diagnostics_read_back_as_structs_text_and_json", diagnostics_read_back_as_structs_text_and_json},
    {"an_unsupported_construct_is_named", an_unsupported_construct_is_named},
    {"no_constant_is_run_beside_an_unsupported_construct", no_constant_is_run_beside_an_unsupported_construct},
    {"a_function_with_a_struct_is_found_by_no_host", a_function_with_a_struct_is_found_by_no_host},
    {"a_methods_receiver_counts_toward_e9910", a_methods_receiver_counts_toward_e9910},
    {"a_limit_of_an_instances_function_is_at_its_call", a_limit_of_an_instances_function_is_at_its_call},
    {"nested_optionals_compile_to_their_limit", nested_optionals_compile_to_their_limit},
    {"a_method_is_found_by_no_host", a_method_is_found_by_no_host},
    {"a_distinct_scalar_is_called_as_its_base", a_distinct_scalar_is_called_as_its_base},
    {"a_function_with_an_enum_is_found_by_no_host", a_function_with_an_enum_is_found_by_no_host},
    {"a_function_with_an_interface_is_found_by_no_host", a_function_with_an_interface_is_found_by_no_host},
    {"compiling_runs_in_pycos_float_environment", compiling_runs_in_pycos_float_environment},
    {"a_compilation_and_its_run_never_default_to_the_heap", a_compilation_and_its_run_never_default_to_the_heap},
    {"every_limit_is_decided_alike_at_both_levels", every_limit_is_decided_alike_at_both_levels},
    {"a_program_of_no_function_is_made", a_program_of_no_function_is_made},
    {"a_lookup_checks_the_signature", a_lookup_checks_the_signature},
    {"a_call_runs_and_writes_back", a_call_runs_and_writes_back},
    {"a_call_checks_its_arguments", a_call_checks_its_arguments},
    {"a_trap_reads_back_with_its_stack", a_trap_reads_back_with_its_stack},
    {"a_trap_carries_its_message", a_trap_carries_its_message},
    {"a_run_allocator_holds_the_runs_strings", a_run_allocator_holds_the_runs_strings},
    {"an_arena_caps_a_runs_strings", an_arena_caps_a_runs_strings},
    {"an_arena_keeps_the_allocator_contract", an_arena_keeps_the_allocator_contract},
    {"a_trap_after_multibyte_characters_renders_the_diagnostics_column", a_trap_after_multibyte_characters_renders_the_diagnostics_column},
    {"a_trap_inside_a_built_in_value_is_its_callers", a_trap_inside_a_built_in_value_is_its_callers},
    {"a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden", a_trap_in_a_second_file_names_it_and_its_functions_stay_hidden},
    {"an_interrupt_from_another_thread_stops_a_run", an_interrupt_from_another_thread_stops_a_run},
    {"one_program_runs_on_two_threads_at_once", one_program_runs_on_two_threads_at_once},
    {"limits_change_between_entries", limits_change_between_entries},
    {"a_refusal_anywhere_in_the_api_ends_clean", a_refusal_anywhere_in_the_api_ends_clean},
    {"a_refusal_anywhere_in_a_failing_compile_ends_clean", a_refusal_anywhere_in_a_failing_compile_ends_clean},
    {"a_refusal_in_the_checkers_messages_ends_clean", a_refusal_in_the_checkers_messages_ends_clean},
    {"a_refusal_in_the_checkers_optional_paths_ends_clean_at_even_fillers", a_refusal_in_the_checkers_optional_paths_ends_clean_at_even_fillers},
    {"a_refusal_in_the_checkers_optional_paths_ends_clean_at_odd_fillers", a_refusal_in_the_checkers_optional_paths_ends_clean_at_odd_fillers},
    {"a_refusal_in_the_checkers_array_paths_ends_clean_at_even_fillers", a_refusal_in_the_checkers_array_paths_ends_clean_at_even_fillers},
    {"a_refusal_in_the_checkers_array_paths_ends_clean_at_odd_fillers", a_refusal_in_the_checkers_array_paths_ends_clean_at_odd_fillers},
    {"a_refused_listing_ends_the_compile_refused_whatever_the_host_answers", a_refused_listing_ends_the_compile_refused_whatever_the_host_answers},
    {"a_program_over_a_host_ends_as_its_twin", a_program_over_a_host_ends_as_its_twin},
    {"a_handle_is_copied_compared_and_kept", a_handle_is_copied_compared_and_kept},
    {"a_program_records_what_it_uses_of_its_host", a_program_records_what_it_uses_of_its_host},
    {"a_host_refuses_what_the_specification_does", a_host_refuses_what_the_specification_does},
    {"a_host_offers_functions_by_plain_rows", a_host_offers_functions_by_plain_rows},
    {"a_host_refuses_what_no_function_is", a_host_refuses_what_no_function_is},
    {"a_refusal_while_functions_are_offered_ends_clean", a_refusal_while_functions_are_offered_ends_clean},
    {"a_hosts_function_makes_and_reads_values", a_hosts_function_makes_and_reads_values},
    {"a_program_is_held_to_its_hosts_functions", a_program_is_held_to_its_hosts_functions},
    {"a_functions_type_is_its_signature", a_functions_type_is_its_signature},
    {"typed_functions_take_and_give_every_value", typed_functions_take_and_give_every_value},
    {"a_handle_names_by_name", a_handle_names_by_name},
    {"a_hosts_function_writes_an_element", a_hosts_function_writes_an_element},
    {"a_host_is_closed_by_its_first_compile", a_host_is_closed_by_its_first_compile},
    {"a_hosts_modules_name_each_others_types", a_hosts_modules_name_each_others_types},
    {"a_note_writes_a_hosts_declaration_out", a_note_writes_a_hosts_declaration_out},
    {"a_refusal_while_a_host_is_offered_ends_clean", a_refusal_while_a_host_is_offered_ends_clean},
    {"one_host_serves_two_compiles_at_once", one_host_serves_two_compiles_at_once},
    {"a_hosts_types_are_laid_out_as_cpp_lays_them", a_hosts_types_are_laid_out_as_cpp_lays_them},
    {"api_operations_fuzzed", api_operations_fuzzed},
    {"a_call_into_a_mutant_is_judged_as_it_runs", a_call_into_a_mutant_is_judged_as_it_runs},
    {"the_oracle_ends_unpaid_work_before_the_vm", the_oracle_ends_unpaid_work_before_the_vm},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
