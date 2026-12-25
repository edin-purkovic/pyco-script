// bytecode/run_tests.cpp - pyco-script-bytecode-tests: the bytecode (plans/003 07, 08): the opcode table against core's
// evaluator and the IR's, the encoding, the program and its builder, the disassembler's goldens, the test-only
// evaluator on hand-built programs, the verifier, and the layout routine (005/01 R6). Each case's table row is here;
// the cases themselves are in the files cases.h names.

#include "cases.h"

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_table_traps_as_the_evaluator_does", the_table_traps_as_the_evaluator_does},
    {"the_table_agrees_with_the_irs", the_table_agrees_with_the_irs},
    {"the_pages_hold_their_rows", the_pages_hold_their_rows},
    {"types_and_traps_are_the_irs", types_and_traps_are_the_irs},
    {"class_rows_are_closed_on_their_sets", class_rows_are_closed_on_their_sets},
    {"every_opcode_encodes_and_decodes", every_opcode_encodes_and_decodes},
    {"decoding_refuses_what_is_no_instruction", decoding_refuses_what_is_no_instruction},
    {"each_format_names_the_registers_it_reads_and_writes", each_format_names_the_registers_it_reads_and_writes},
    {"an_instruction_has_one_encoding", an_instruction_has_one_encoding},
    {"the_layout_is_the_librarys", the_layout_is_the_librarys},
    {"a_program_reads_as_it_was_built", a_program_reads_as_it_was_built},
    {"debug_info_changes_no_code", debug_info_changes_no_code},
    {"the_block_with_room_is_the_compile_time_programs_alone", the_block_with_room_is_the_compile_time_programs_alone},
    {"the_builder_meets_the_encodings_limits", the_builder_meets_the_encodings_limits},
    {"the_builders_maxima_only_lower_the_encodings", the_builders_maxima_only_lower_the_encodings},
    {"a_refused_build_leaks_nothing", a_refused_build_leaks_nothing},
    {"the_block_is_bounded", the_block_is_bounded},
    {"the_disassembly_shows_every_format", the_disassembly_shows_every_format},
    {"the_disassembly_shows_records_and_slots", the_disassembly_shows_records_and_slots},
    {"the_disassembly_shows_text_forms_and_formats", the_disassembly_shows_text_forms_and_formats},
    {"the_disassembly_shows_a_trap_message", the_disassembly_shows_a_trap_message},
    {"the_disassembly_shows_a_captures_slot", the_disassembly_shows_a_captures_slot},
    {"the_disassembly_shows_a_malformed_program_by_number", the_disassembly_shows_a_malformed_program_by_number},
    {"the_evaluator_runs_each_family", the_evaluator_runs_each_family},
    {"the_evaluator_calls_through_windows", the_evaluator_calls_through_windows},
    {"the_evaluator_counts_as_the_interpreter_does", the_evaluator_counts_as_the_interpreter_does},
    {"the_evaluator_refuses_malformed_code", the_evaluator_refuses_malformed_code},
    {"the_verifier_accepts_the_base", the_verifier_accepts_the_base},
    {"each_rule_rejects_what_breaks_it_alone", each_rule_rejects_what_breaks_it_alone},
    {"a_math_row_takes_every_code_to_pows", a_math_row_takes_every_code_to_pows},
    {"a_compile_time_program_notes_every_row", a_compile_time_program_notes_every_row},
    {"a_payload_is_a_structure_record", a_payload_is_a_structure_record},
    {"counted_slots_are_written_at_the_entry", counted_slots_are_written_at_the_entry},
    {"no_writer_takes_a_constants_cell", no_writer_takes_a_constants_cell},
    {"a_refusal_anywhere_in_the_verifier_ends_clean", a_refusal_anywhere_in_the_verifier_ends_clean},
    {"a_constant_map_loads_whole_or_refused_clean", a_constant_map_loads_whole_or_refused_clean},
    {"the_programs_arrays_are_made_at_verify", the_programs_arrays_are_made_at_verify},
    {"the_verifiers_scratch_is_within_its_bound", the_verifiers_scratch_is_within_its_bound},
    {"verifying_scales_linearly_in_the_frame", verifying_scales_linearly_in_the_frame, true},
    {"verifying_scales_linearly_in_slots", verifying_scales_linearly_in_slots, true},
    {"constant_maps_cost_their_blocks_bytes", constant_maps_cost_their_blocks_bytes, true},
    {"verifying_scales_linearly_in_records", verifying_scales_linearly_in_records, true},
    {"verifying_scales_linearly_in_nodes", verifying_scales_linearly_in_nodes, true},
    {"verifying_zero_runs_takes_each_whole", verifying_zero_runs_takes_each_whole, true},
    {"memory_rules_hold_on_their_own_programs", memory_rules_hold_on_their_own_programs},
    {"field_references_hold_their_rules", field_references_hold_their_rules},
    {"an_elements_pins_hold", an_elements_pins_hold},
    {"an_elements_holder_is_written", an_elements_holder_is_written},
    {"spans_live_from_their_make_to_their_call", spans_live_from_their_make_to_their_call},
    {"a_spans_elements_hold_inside_its_callee", a_spans_elements_hold_inside_its_callee},
    {"no_record_holds_a_span", no_record_holds_a_span},
    {"a_made_span_is_apart_from_every_reference", a_made_span_is_apart_from_every_reference},
    {"function_values_hold_their_pins_and_records", function_values_hold_their_pins_and_records},
    {"interface_values_are_made_and_called", interface_values_are_made_and_called},
    {"interface_rules_refuse_their_programs", interface_rules_refuse_their_programs},
    {"interface_slots_are_no_scalars_and_no_equalities", interface_slots_are_no_scalars_and_no_equalities},
    {"a_reference_inside_a_maps_value_pins_its_map", a_reference_inside_a_maps_value_pins_its_map},
    {"array_records_name_any_record_but_a_cycle_of_arrays_alone", array_records_name_any_record_but_a_cycle_of_arrays_alone},
    {"a_record_pushed_from_its_arrays_holder_is_refused", a_record_pushed_from_its_arrays_holder_is_refused},
    {"a_record_inserted_from_its_maps_holder_is_refused", a_record_inserted_from_its_maps_holder_is_refused},
    {"a_maps_word_is_no_field_of_its_slot", a_maps_word_is_no_field_of_its_slot},
    {"verifying_pins_is_linear", verifying_pins_is_linear, true},
    {"the_pins_cost_at_the_top", the_pins_cost_at_the_top, true},
    {"struct_constant_nodes_are_held", struct_constant_nodes_are_held},
    {"struct_constant_forms_are_one", struct_constant_forms_are_one},
    {"layouts_are_cpps", layouts_are_cpps},
    {"records_lay_out_as_cpp_and_lay_out_do", records_lay_out_as_cpp_and_lay_out_do},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
