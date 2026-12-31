#pragma once
// tests/bytecode/cases.h - the cases of pyco-script-bytecode-tests that live outside run_tests.cpp, by the file that
// holds them, and the hand-built programs they share (programs.cpp).

#include "test/test.h"

#include <pyco-script/src/bytecode/bytecode.h>

// A function of a hand-built program: its signature and frame, its constants, added first so its instructions name
// them by index, at most one jump table, and its instructions, each with the range a debug entry would give it.
struct hand_function_t
{
    const char *name;
    pyco_script::core::view_t<const pyco_script::bytecode::type_t> parameters;
    pyco_script::core::view_t<const pyco_script::bytecode::type_t> results;
    uint32_t write_back_count;
    uint32_t frame_size;
    pyco_script::core::view_t<const uint64_t> constants;
    pyco_script::core::view_t<const int32_t> table; // its entries' offsets; none for no table
    uint64_t table_low;
    int32_t table_default;
    pyco_script::core::view_t<const pyco_script::bytecode::instruction_t> code;
    pyco_script::source::range_t name_range;
    // Its parameters' modes (plans/003 09 R14); none for the last `write_back_count` parameters `&mutable` and the rest
    // by value.
    pyco_script::core::view_t<const pyco_script::bytecode::parameter_mode_t> modes;
    // Its slots and its frame's memory in bytes (plans/005-data 01 R17).
    pyco_script::core::view_t<const pyco_script::bytecode::slot_t> slots;
    uint32_t memory_size;
    // Its counted slots, a run of its memory slots (plans/005-data 05 R19); none by default.
    uint32_t counted_first;
    uint32_t counted_count;
};

// A hand-built program's records, each its fields' types, and its struct constants, each a record's and its bytes
// (plans/005-data 01 R17), added before its functions.
struct hand_record_t
{
    pyco_script::core::view_t<const uint32_t> fields;
    pyco_script::bytecode::record_kind_t kind = pyco_script::bytecode::record_kind_t::structure; // an enum's for its cases' payloads (005/03 C6), an optional's for its payload (005/04 R5)
    uint32_t length = 0; // a fixed array's, its one field its element (005/06 R2)
    // An array's element set once every record is made (06 R25, bytecode::set_array_element): RECORD_BASE plus any
    // record's index, a later one included, so a hand-built type holds an array of itself; 0 for none.
    uint32_t element_later = 0;
    // A struct's layout as a host declares it (plans/007-boundary 01 H5): its size, its alignment, its fields' offsets.
    pyco_script::core::view_t<const uint32_t> layout = {};
};

struct hand_constant_t
{
    uint32_t record;
    pyco_script::core::view_t<const uint8_t> bytes;
    pyco_script::core::view_t<const uint32_t> references; // three words each (plans/005-data 06 R36); none for most
};

// A text form and a format of a hand-built program (plans/005-data 05 R25, R27), added after its constants.
struct hand_text_form_t
{
    pyco_script::bytecode::text_kind_t kind;
    pyco_script::core::string_view_t name;
    uint32_t operand;
    pyco_script::core::view_t<const pyco_script::bytecode::text_child_input_t> children;
};

struct hand_text_format_t
{
    uint32_t form;
    pyco_script::core::format_specifier_t specifier;
};

// An array of a hand-built program's (plans/005-data 06 R1), added after its strings, before its struct constants.
struct hand_array_t
{
    uint32_t element;
    uint32_t length;
    pyco_script::core::view_t<const uint8_t> bytes;
};

// A map of the program's (plans/005-data 07 R15, R22): its record, its length, its keys and then its values, added once
// `arrays_before` of the arrays are.
struct hand_map_t
{
    uint32_t record;
    uint32_t length;
    pyco_script::core::view_t<const uint8_t> bytes;
    uint32_t arrays_before;
};

// A method table (plans/006-abstraction 02 R3): its interface's record, the type it is for, and its functions.
struct hand_method_table_t
{
    uint32_t record;
    uint32_t held;
    pyco_script::core::view_t<const uint32_t> functions;
};

struct hand_memory_t
{
    pyco_script::core::view_t<const hand_record_t> records;
    pyco_script::core::view_t<const hand_constant_t> constants;
    pyco_script::core::view_t<const pyco_script::core::string_view_t> strings; // the program's strings (005/05 R1)
    pyco_script::core::view_t<const hand_text_form_t> text_forms;               // its text forms and formats (R25, R27)
    pyco_script::core::view_t<const hand_text_format_t> text_formats;
    pyco_script::core::view_t<const hand_array_t> arrays; // its arrays (005/06 R1)
    pyco_script::core::view_t<const hand_map_t> maps;     // its maps (005/07 R15)
    // Its signatures (plans/006-abstraction 01 R3), in order: each added once the records before its first function
    // value's record are, which names it by its `length`, the rest after the records.
    pyco_script::core::view_t<const pyco_script::bytecode::signature_t> signatures;
    // Its method tables (plans/006-abstraction 02 R3), each at the index its place gives it.
    pyco_script::core::view_t<const hand_method_table_t> method_tables = {};
    // What it uses of its host (plans/007-boundary 01 Y3), after its text forms: its types' forms and its constants.
    pyco_script::core::view_t<const uint32_t> host_types = {};
    pyco_script::core::view_t<const pyco_script::bytecode::host_constant_t> host_constants = {};
    // The functions of its host's it calls and their traps (plans/007-boundary 02 B1), each at the index its place
    // gives it.
    pyco_script::core::view_t<const pyco_script::bytecode::host_function_t> host_functions = {};
    pyco_script::core::view_t<const pyco_script::bytecode::host_trap_t> host_traps = {};
    // Its types' defaults, two words each, a form and a struct constant, by the forms rising (03-3).
    pyco_script::core::view_t<const uint32_t> type_defaults = {};
    // Whether none of its functions is a host's to call; else each of scalars alone is (03-2).
    bool unlisted = false;
};

// Builds `functions` into `program`, each instruction's range its index in its function plus 10, from `allocator`, and
// verifies it (AQ11), its scratch from the heap; with `memory`'s records and struct constants. False when an allocator
// refused, a limit was passed, or the verifier rejected it, which is printed with its rule, function and offset.
bool build_hand(const pyco_script::allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, pyco_script::bytecode::program_t *program, const hand_memory_t *memory = nullptr);
// The struct program of programs.cpp (plans/005-data 01 R17): its records and constants, and `shift` and `main`, whose
// `main` returns (true, 2), every memory row run on the way.
extern const hand_memory_t STRUCT_MEMORY;
extern const hand_function_t STRUCT_FUNCTIONS[2];
// The enum program of programs.cpp (plans/005-data 03 R9, C6): enums with payloads, each case its own payload record,
// a struct holding one, and `main`, which makes, unpacks, compares and loads tags and returns (1, 7, true, 0, 1).
extern const hand_memory_t ENUM_MEMORY;
extern const hand_function_t ENUM_FUNCTIONS[1];
// The optional program of programs.cpp (plans/005-data 04 R5): an optional of a struct, its payload and a struct
// holding one, and `main`, which copies a constant into one, loads within it, makes one, compares two, makes one in a
// field and reads one through a read-only reference, and returns (3, true, false, 3, 4).
extern const hand_memory_t OPTIONAL_MEMORY;
extern const hand_function_t OPTIONAL_FUNCTIONS[1];
extern const hand_function_t SELF_SOME_FUNCTIONS[1]; // `some` made from its own value (AQ122), OPTIONAL_MEMORY's
// An empty `?string` in a program array's element, a `[]?string`'s and a struct's (AQ164): copied into `main`'s two
// result areas, its string words stay 0.
extern const hand_memory_t ARRAY_STRING_MEMORY;
extern const hand_function_t ARRAY_STRING_FUNCTIONS[1];
// An empty `?string` constant copied into `main`'s result area (AQ152, AQ157): its string word stays 0.
extern const hand_memory_t EMPTY_STRING_MEMORY;
extern const hand_function_t EMPTY_STRING_FUNCTIONS[1];
// The string program of programs.cpp (plans/005-data 05): a string's record and a struct holding one, two program
// strings and two constants, and `main`, which runs each string row and a counted copy, constant and move, and returns
// (12, 195, 233, 2, false, 0, 7); and `drain`, which copies its `&` string into its own slot and gives its length.
extern const hand_memory_t STRING_MEMORY;
extern const hand_function_t STRING_FUNCTIONS[2];
// The array program of programs.cpp (plans/005-data 06 R1): arrays of int32, of strings, of arrays and of bools, an
// empty one, constants holding them, a text form, and `main`, which runs every array row, writes an array's text and
// returns (4, 2, 7, 7, 0, 2, false, 3, 18).
extern const hand_memory_t ARRAY_MEMORY;
extern const hand_function_t ARRAY_FUNCTIONS[1];
// The fixed program of programs.cpp (005/06-2b, R2, R35): `[4]int32` (record 0), `point` of two int32s (record 1) and
// `[3]point` (record 2), and `main`, which runs each fixed row, a constant index as an offset (`load_through`) and a
// reference to an element (`address_field`), and returns (7, 5, 7, 5, 7).
extern const hand_memory_t FIXED_MEMORY;
extern const hand_function_t FIXED_FUNCTIONS[1];
// The map program of programs.cpp (plans/005-data 07): record 1 `[string: int32]`, `?int32`, `[]string` and `[]int32`,
// map 0 ["ab": 3, "c": 5] in constant 0, and `main`, which runs every map row and returns (5, 2, true, 2, 0, 3, 7, 0).
extern const hand_memory_t MAP_MEMORY;
// The function value program of programs.cpp (plans/006-abstraction 01 R1, R5, R17, AQ381): record 0 captures { int32
// }, record 1 a function value of signature 0 `function(int32) int32`, and `main`, which calls a module function's
// value it made, passes an inline function's value with captures to `apply`, and calls a value it makes again at every
// turn of a loop, returning (40, 22, 9); `twice` (1), `add_captured` (2), `apply` (3).
extern const hand_memory_t FUNCTION_MEMORY;
// The host's callers of programs.cpp (plans/007-boundary 02): `main`, which calls five functions of a host `test` with
// a string, an array, a map, a span, a struct and scalars of its own, one of them a handle's method, and returns two
// numbers they gave it; its types host_types.h's. Its host's functions are given by whoever runs it.
extern const hand_function_t HOST_CALL_FUNCTIONS[1];
extern const hand_memory_t HOST_CALL_MEMORY;
extern const hand_function_t FUNCTION_FUNCTIONS[4];
// An interface value program (plans/006-abstraction 02 R1 to R6), its rows each met: programs.cpp.
extern const hand_memory_t INTERFACE_MEMORY;
extern const hand_function_t INTERFACE_FUNCTIONS[5];
// The `sort_by` program of programs.cpp (006/01 R13): a []int32 and a [3]int32 sorted by a keys' array, (20, 10, 20).
extern const hand_memory_t SORT_BY_MEMORY;
extern const hand_function_t SORT_BY_FUNCTIONS[1];
extern const hand_function_t MAP_FUNCTIONS[1];
// The rounds over an array of programs.cpp (008/04 E), a function each by ROUNDS_OVER_AN_ARRAY: of `start`, the sum of
// [10, 20, 30] from `start + 1` on, and the counter it ends at.
extern const hand_memory_t WALKED_MEMORY;
extern const hand_function_t WALKED_FUNCTIONS[3];
// The vector program of programs.cpp (005/08 R23): record 0 `vec3` and record 1 a struct of no fields; three `vec3`
// slots zeroed (r0 to r2 their addresses), r4 the empty struct's slot's address, r3 an int32, `vector_add` over the
// three at word 16, and `main` returns the sum's x, 0.0.
extern const hand_memory_t VECTOR_MEMORY;
extern const hand_function_t VECTOR_FUNCTIONS[1];
// A `quat`, a `vec3` and a `quat`, and `quat_axis_angle` into the first at word 14 (005/09-4, AQ325).
extern const hand_memory_t MATRIX_MEMORY;
extern const hand_function_t MATRIX_FUNCTIONS[1];
extern const hand_memory_t STRINGS_MEMORY;
extern const hand_function_t STRINGS_FUNCTIONS[1];
extern const hand_memory_t FIXED_COUNTED_MEMORY;
extern const hand_function_t FIXED_COUNTED_FUNCTIONS[1];
// A fixed array's place pinned, of programs.cpp (005/06 R43): two `[2]bin` slots, `bin` {items []point, n int32}, a
// writable reference into the first's [0].items' element live while the second's [1].n is stored at its constant
// offset, through the second's reference and through its element's field address, so the fuzz's kind 14 can move
// those stores into the first; `main` returns 7.
extern const hand_memory_t FIXED_PINNED_MEMORY;
extern const hand_function_t FIXED_PINNED_FUNCTIONS[1];
// A case made of a payload while another payload's array is pinned, of programs.cpp (005/06 AQ214): two `{items
// []point}` payload slots, a writable reference into the first's items' element live while the second is made into
// a case, so the fuzz's kind 15 can move that case's source into the first; `main` returns 9.
extern const hand_memory_t CASE_PINNED_MEMORY;
extern const hand_function_t CASE_PINNED_FUNCTIONS[1];
extern const hand_memory_t METHOD_MEMORY;
extern const hand_function_t METHOD_FUNCTIONS[1];
// A shared array stored out of bounds (R16), of ARRAY_MEMORY: `main` traps with index_out_of_bounds.
extern const hand_function_t ARRAY_BOUNDS_FUNCTIONS[1];
// The text program of programs.cpp (plans/005-data 05 R25, R27): a struct holding a string, an enum with payloads, an
// optional, a payload-less enum's form and a distinct type's, a format of each, and `main`, which appends each one's
// text form to a string by `string_call` and returns whether it is the text TEXT_EXPECTED and its length.
extern const hand_memory_t TEXT_MEMORY;
extern const hand_function_t TEXT_FUNCTIONS[1];
extern const char TEXT_EXPECTED[];
// The host's program of programs.cpp (plans/007-boundary 01): three structs of declared layouts, one of them aligned to
// 16, a handle and an enum of a host `test`, six constants of it, and `main`, which appends each type's text and
// returns whether the whole is HOST_EXPECTED, and a field of the first struct, 20.
extern const hand_memory_t HOST_MEMORY;
extern const hand_function_t HOST_FUNCTIONS[1];
extern const char HOST_EXPECTED[];
// plans/005-data 05 R28: a function that traps with assertion_failed and the message MESSAGE_EXPECTED, over
// TEXT_MEMORY; then the same trapping with division_by_zero, and one naming an int32 register for its message.
extern const hand_function_t MESSAGE_FUNCTIONS[3];
extern const char MESSAGE_EXPECTED[];
// build_hand() unverified, for a program malformed on purpose, which its case says; with `every_row`, a debug entry for
// every instruction, as the compile-time program has (plans/006-abstraction 04 R30).
bool build_unverified(const pyco_script::allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, pyco_script::bytecode::program_t *program, const hand_memory_t *memory = nullptr,
                      bool every_row = false, bool work_rows = false);
// The program's disassembly is `expected`, printed when it is not.
bool disassembles_as(pyco_script::test::context_t *context, const pyco_script::bytecode::program_t *program, const char *expected, const char *name);

// table_tests.cpp: the opcode table against core's evaluator and the IR's table, its pages, and its class rows
// closed on the sets the verifier's transfer gives them.
void the_table_traps_as_the_evaluator_does(pyco_script::test::context_t *context);
void the_table_agrees_with_the_irs(pyco_script::test::context_t *context);
void the_pages_hold_their_rows(pyco_script::test::context_t *context);
void types_and_traps_are_the_irs(pyco_script::test::context_t *context);
void class_rows_are_closed_on_their_sets(pyco_script::test::context_t *context);

// encoding_tests.cpp: every opcode's words, what decoding refuses, one encoding for each instruction, and each
// format's registers.
void every_opcode_encodes_and_decodes(pyco_script::test::context_t *context);
void an_immediates_load_says_what_stands_above_it(pyco_script::test::context_t *context);
void decoding_refuses_what_is_no_instruction(pyco_script::test::context_t *context);
void an_instruction_has_one_encoding(pyco_script::test::context_t *context);
void the_layout_is_the_librarys(pyco_script::test::context_t *context);
void each_format_names_the_registers_it_reads_and_writes(pyco_script::test::context_t *context);

// program_tests.cpp: the builder and the block.
void a_program_reads_as_it_was_built(pyco_script::test::context_t *context);
void debug_info_changes_no_code(pyco_script::test::context_t *context);
void the_builder_meets_the_encodings_limits(pyco_script::test::context_t *context);
void the_builders_maxima_only_lower_the_encodings(pyco_script::test::context_t *context);
void a_refused_build_leaks_nothing(pyco_script::test::context_t *context);
void the_block_is_bounded(pyco_script::test::context_t *context);
void a_compile_time_program_lists_nothing_of_a_host(pyco_script::test::context_t *context);
void a_block_holds_what_it_calls_of_its_host(pyco_script::test::context_t *context);
void a_functions_form_says_what_it_takes_and_how(pyco_script::test::context_t *context);
void the_block_with_room_is_the_compile_time_programs_alone(pyco_script::test::context_t *context);

// disassembler_tests.cpp: goldens of hand-built programs.
void the_disassembly_shows_every_format(pyco_script::test::context_t *context);
void the_disassembly_shows_records_and_slots(pyco_script::test::context_t *context);
void the_disassembly_shows_text_forms_and_formats(pyco_script::test::context_t *context);
void the_disassembly_shows_a_hosts_types(pyco_script::test::context_t *context);
void the_disassembly_shows_a_trap_message(pyco_script::test::context_t *context);
void the_disassembly_shows_a_captures_slot(pyco_script::test::context_t *context);
void the_disassembly_shows_a_malformed_program_by_number(pyco_script::test::context_t *context);

// evaluator_tests.cpp: hand-built programs run.
void the_evaluator_runs_each_family(pyco_script::test::context_t *context);
void the_evaluator_calls_through_windows(pyco_script::test::context_t *context);
void the_evaluator_counts_as_the_interpreter_does(pyco_script::test::context_t *context);
void the_evaluator_refuses_malformed_code(pyco_script::test::context_t *context);

// verifier_tests.cpp: the verifier on a base program, each rule's breakage of it, and a refusal at each allocation.
void the_verifier_accepts_the_base(pyco_script::test::context_t *context);
void each_rule_rejects_what_breaks_it_alone(pyco_script::test::context_t *context);
void a_math_row_takes_every_code_to_pows(pyco_script::test::context_t *context);
void a_compile_time_program_notes_every_row(pyco_script::test::context_t *context);
void a_fixed_array_of_none_is_counted_nowhere(pyco_script::test::context_t *context);
void a_payload_is_a_structure_record(pyco_script::test::context_t *context);
void counted_slots_are_written_at_the_entry(pyco_script::test::context_t *context);
void no_writer_takes_a_constants_place(pyco_script::test::context_t *context);
void a_refusal_anywhere_in_the_verifier_ends_clean(pyco_script::test::context_t *context);
void a_constant_map_loads_whole_or_refused_clean(pyco_script::test::context_t *context);
void the_programs_arrays_are_made_at_verify(pyco_script::test::context_t *context);
void the_verifiers_scratch_is_within_its_bound(pyco_script::test::context_t *context);
void verifying_scales_linearly_in_the_frame(pyco_script::test::context_t *context);
void verifying_scales_linearly_in_slots(pyco_script::test::context_t *context);
void constant_maps_cost_their_blocks_bytes(pyco_script::test::context_t *context);
void verifying_scales_linearly_in_records(pyco_script::test::context_t *context);
void verifying_scales_linearly_in_nodes(pyco_script::test::context_t *context);
void verifying_zero_runs_takes_each_whole(pyco_script::test::context_t *context);
void memory_rules_hold_on_their_own_programs(pyco_script::test::context_t *context);
void field_references_hold_their_rules(pyco_script::test::context_t *context);
// 06 R43: the element rule's three rules, each by a hand program, and their accepted neighbours.
void an_elements_pins_hold(pyco_script::test::context_t *context);
void a_slot_let_go_of_is_a_counted_one_whole(pyco_script::test::context_t *context);
void a_narrow_row_is_of_the_type_it_names(pyco_script::test::context_t *context);
void a_round_goes_back_to_a_step(pyco_script::test::context_t *context);
void a_value_that_two_types_hold_is_read_as_either(pyco_script::test::context_t *context);
void a_round_over_an_array_takes_by_the_row_after_its_step(pyco_script::test::context_t *context);
void a_constants_element_pins_nothing(pyco_script::test::context_t *context);
void an_elements_holder_is_written(pyco_script::test::context_t *context);
// The rows over a whole array, fixed array or span (plans/008-speed 06 V7): whole_tests.cpp.
void a_row_over_a_whole_collection_names_its_elements(pyco_script::test::context_t *context);
void a_fill_writes_what_nothing_else_holds(pyco_script::test::context_t *context);

// A span below the checker (plans/005-data 07 R23, R27, R28): span_tests.cpp.
void spans_live_from_their_make_to_their_call(pyco_script::test::context_t *context);
void a_spans_elements_hold_inside_its_callee(pyco_script::test::context_t *context);
void no_record_holds_a_span(pyco_script::test::context_t *context);
void a_made_span_is_apart_from_every_reference(pyco_script::test::context_t *context);
void two_references_into_one_array_are_apart_by_their_places(pyco_script::test::context_t *context);
void a_reference_within_an_optional_pins_as_it_was_reached(pyco_script::test::context_t *context);
void an_optionals_value_is_bound_for_writing_alone(pyco_script::test::context_t *context);
void a_members_receiver_is_apart_from_its_arguments(pyco_script::test::context_t *context);
void the_evaluator_holds_a_calls_arguments_apart(pyco_script::test::context_t *context);
// Function values below the checker (plans/006-abstraction 01 R1, R3, R5, R17): function_tests.cpp.
void function_values_hold_their_pins_and_records(pyco_script::test::context_t *context);
// Interface values below the checker (plans/006-abstraction 02 R1 to R6): interface_tests.cpp.
void interface_values_are_made_and_called(pyco_script::test::context_t *context);
void no_format_reaches_an_interface(pyco_script::test::context_t *context);
void a_fields_default_is_a_value_of_its_type(pyco_script::test::context_t *context);
void interface_rules_refuse_their_programs(pyco_script::test::context_t *context);
void interface_slots_are_no_scalars_and_no_equalities(pyco_script::test::context_t *context);
// 07 R7: a reference into an array or a map in a map's value pins the map by its chain.
void a_reference_inside_a_maps_value_pins_its_map(pyco_script::test::context_t *context);
void array_records_name_any_record_but_a_cycle_of_arrays_alone(pyco_script::test::context_t *context);
void a_record_pushed_from_its_arrays_holder_is_refused(pyco_script::test::context_t *context);
void a_record_inserted_from_its_maps_holder_is_refused(pyco_script::test::context_t *context);
void a_maps_word_is_no_field_of_its_slot(pyco_script::test::context_t *context);
// R43 under R19: the pin pass linear in the code, 240 references live through a growing function of many blocks.
void verifying_pins_is_linear(pyco_script::test::context_t *context);
// R43: the pass at the ladder's top, flat and nested to the depth's most, for the auditor's figures.
void the_pins_cost_at_the_top(pyco_script::test::context_t *context);
void struct_constant_nodes_are_held(pyco_script::test::context_t *context);
void a_flat_constant_is_read_to_its_last_byte(pyco_script::test::context_t *context);
void struct_constant_forms_are_one(pyco_script::test::context_t *context);

// host_tests.cpp: what a program keeps of its host, and that held against a host's declarations.
void a_block_lists_the_types_of_its_host(pyco_script::test::context_t *context);
void a_program_is_held_against_a_host(pyco_script::test::context_t *context);
void a_constant_held_apart_is_held_against_a_host(pyco_script::test::context_t *context);

// layout_tests.cpp: the layout routine against C++'s sizeof, alignof and offsetof.
void layouts_are_cpps(pyco_script::test::context_t *context);
void records_lay_out_as_cpp_and_lay_out_do(pyco_script::test::context_t *context);

// case_tests.cpp: a case's rows held to their enum, and an enum to a payload read in its place (plans/008-speed 02
// S15).
void a_cases_rows_are_held_to_its_enum(pyco_script::test::context_t *context);
void an_enum_stands_while_its_payload_is_read_in_place(pyco_script::test::context_t *context);

// begun_tests.cpp: a struct's reference where a row wants the record that it begins with (plans/008-speed 06 W9).
void a_struct_serves_for_the_record_it_begins_with(pyco_script::test::context_t *context);

// written_tests.cpp: a slot written whole on each way to a read (plans/008-speed 03 T18).
void a_slot_is_written_on_every_way_to_a_read(pyco_script::test::context_t *context);
void slots_lost_one_after_another_scale_linearly(pyco_script::test::context_t *context);
void inlined_calls_are_kept_as_they_were_built(pyco_script::test::context_t *context);
void a_round_spends_what_every_way_has_passed(pyco_script::test::context_t *context);
void each_rule_of_inlined_calls_is_held(pyco_script::test::context_t *context);
