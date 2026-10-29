// tests/bytecode/verifier_tests.cpp - the bytecode verifier (plans/003 08 R8): a base program the builder makes of nine
// functions, which between them hold every section, two loops' steps, a checked add, a short branch, a pool constant,
// two jump tables of one size, calls, a trap, a widening and a class row over two sets with no conversion (R25), a
// register a call clobbers, and registers past the first 64 rising around a loop (R19), each frame exact (AQ12),
// accepted with debug info and without; then, for each rejection the verifier makes, the base with one thing patched
// that breaks that rule alone, there, rejected with that rule at its function and offset, the base unbroken its twin.
// Every rule of rules.inc has its case, and every place a rule is checked. And a refusal at every allocation the
// verifier makes ends refused, never as a rejection. The block's format is reached by its path
// (docs/claude/layout.md).

#include "cases.h"

#include <pyco-script/src/bytecode/block.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const type_t INT32[] = {type_t::int32};

// `loop(n)`: a step, then n + 1, checked, while n < 10. `pick(n)`: a table's entry for n, a pool constant or 7.
// `main()`: loop(3), then pick of it. `stop()`: an assertion's trap. `wait()`: a loop whose way out, a return, comes
// before it in the code, so the lowest instruction a cycle without a step leaves is not on the cycle (AQ13).
// `widen(x int8) int32`: `x & 7` and `x + that` as int32s, reading the int8 as an int32 with no instruction (R25).
// `results()`: a 5 in r2, then loop(3) in a window from r1, which clobbers r2, and its result returned. `rises()`: an
// int8 in r64, then a loop whose header copies it to r65 and that to r66, whose body makes r64 an int64, and whose way
// out adds r66 to itself as an int64: so r64, r65 and r66 rise around the loop, past the first 64 registers, one copy
// fed by the block's own earlier write. `repick(n)`: `pick` again, its table of the first's size.
static const instruction_t LOOP[] = {
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::add_immediate_int32, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 10, .c = 0, .d = 0, .word = static_cast<uint32_t>(-5)},
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t PICK[] = {
    {.opcode = opcode_t::jump_table, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::load_constant, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2},
    {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 7},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t MAIN[] = {
    {.opcode = opcode_t::load_immediate, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 3},
    {.opcode = opcode_t::call, .a = 0, .b = 1, .c = 1, .d = 0, .word = 0},
    {.opcode = opcode_t::call, .a = 0, .b = 1, .c = 1, .d = 0, .word = 1},
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t STOP[] = {
    {.opcode = opcode_t::trap, .a = static_cast<uint8_t>(bytecode::trap_t::assertion_failed), .b = 0, .c = 0, .d = 0, .word = 0},
};
// From word 0: the load, a jump to the step at 5, the return at 4, the step, the branch back to it, the jump to 4.
static const instruction_t WAIT[] = {
    {.opcode = opcode_t::load_immediate, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 10, .c = 0, .d = 0, .word = static_cast<uint32_t>(-3)},
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-6)},
};
static const instruction_t WIDEN[] = {
    {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 7},
    {.opcode = opcode_t::bit_and, .a = 2, .b = 0, .c = 1, .d = 0, .word = 0},
    {.opcode = opcode_t::add_int32, .a = 3, .b = 0, .c = 2, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
};
// From word 0: the load of r64, the step at 2, the two copies, the branch out to 11, the body's load and its jump back
// to the step, then the way out's add and the return.
static const instruction_t RISES[] = {
    {.opcode = opcode_t::load_immediate, .a = 64, .b = static_cast<uint8_t>(type_t::int8), .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::move, .a = 65, .b = 64, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::move, .a = 66, .b = 65, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::branch_less_signed_short, .a = 64, .b = 10, .c = 0, .d = 0, .word = 4},
    {.opcode = opcode_t::load_immediate, .a = 64, .b = static_cast<uint8_t>(type_t::int64), .c = 0, .d = 0, .word = 2},
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-9)},
    {.opcode = opcode_t::add_int64, .a = 67, .b = 66, .c = 66, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 67, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t RESULTS[] = {
    {.opcode = opcode_t::load_immediate, .a = 2, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 5},
    {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 3},
    {.opcode = opcode_t::call, .a = 1, .b = 1, .c = 1, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const type_t INT8[] = {type_t::int8};
static const type_t INT64[] = {type_t::int64};
static const uint64_t PICK_CONSTANTS[] = {100000};
// From the switch's end, at word 2: the constant's load at 2, the immediate's at 6, which is the default too.
static const int32_t PICK_TABLE[] = {0, 4};

static const hand_function_t BASE[] = {
    {.name = "loop", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {LOOP, PYCO_SCRIPT_COUNT_OF(LOOP)}, .name_range = {{1}, {5}}},
    {.name = "pick", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {PICK_CONSTANTS, 1}, .table = {PICK_TABLE, 2}, .table_low = 0, .table_default = 4, .code = {PICK, PYCO_SCRIPT_COUNT_OF(PICK)}, .name_range = {{6}, {10}}},
    {.name = "main", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {MAIN, PYCO_SCRIPT_COUNT_OF(MAIN)}, .name_range = {{11}, {15}}},
    {.name = "stop", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {STOP, PYCO_SCRIPT_COUNT_OF(STOP)}, .name_range = {{16}, {20}}},
    {.name = "wait", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WAIT, PYCO_SCRIPT_COUNT_OF(WAIT)}, .name_range = {{21}, {25}}},
    {.name = "widen", .parameters = {INT8, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WIDEN, PYCO_SCRIPT_COUNT_OF(WIDEN)}, .name_range = {{26}, {30}}},
    {.name = "results", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RESULTS, PYCO_SCRIPT_COUNT_OF(RESULTS)}, .name_range = {{31}, {35}}},
    {.name = "rises", .parameters = {}, .results = {INT64, 1}, .write_back_count = 0, .frame_size = 68, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RISES, PYCO_SCRIPT_COUNT_OF(RISES)}, .name_range = {{36}, {40}}},
    {.name = "repick", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {PICK_CONSTANTS, 1}, .table = {PICK_TABLE, 2}, .table_low = 0, .table_default = 4, .code = {PICK, PYCO_SCRIPT_COUNT_OF(PICK)}, .name_range = {{41}, {45}}},
};

// The functions by their index, for the patches.
constexpr uint32_t RESULTS_INDEX = 6;
constexpr uint32_t RISES_INDEX = 7;
constexpr uint32_t REPICK_INDEX = 8;

// ---- the block, written in place --------------------------------------------------------------------------------

static bytecode::_header_t *_header(bytecode::program_t *program)
{
    return reinterpret_cast<bytecode::_header_t *>(program->block);
}

template <typename T>
static T *_section(bytecode::program_t *program, bytecode::_section_t section)
{
    return reinterpret_cast<T *>(program->block + _header(program)->sections[static_cast<uint32_t>(section)].offset);
}

static bytecode::_function_record_t *_record(bytecode::program_t *program, uint32_t function)
{
    return _section<bytecode::_function_record_t>(program, bytecode::_section_t::functions) + function;
}

// The function's code, its first word at 0.
static uint32_t *_code(bytecode::program_t *program, uint32_t function)
{
    return _section<uint32_t>(program, bytecode::_section_t::code) + _record(program, function)->code_first;
}

static bytecode::debug_entry_t *_entries(bytecode::program_t *program, uint32_t function)
{
    return _section<bytecode::debug_entry_t>(program, bytecode::_section_t::debug) + _record(program, function)->debug_first;
}

// `pick`'s one table: its low bound's two words, its count, its default, then its entries.
static uint32_t *_pick_table(bytecode::program_t *program)
{
    uint32_t first = _section<uint32_t>(program, bytecode::_section_t::table_directory)[_record(program, 1)->tables_first];
    return _section<uint32_t>(program, bytecode::_section_t::tables) + first;
}

// A first word's byte `index`: 0 its opcode's code, 1 `a`, 2 `b`, 3 `c`.
static void _set_byte(uint32_t *word, uint32_t index, uint32_t value)
{
    *word = (*word & ~(0xFFu << (8 * index))) | ((value & 0xFFu) << (8 * index));
}

static uint32_t _primary_code(opcode_t opcode)
{
    return bytecode::opcode_info(opcode).code;
}

// ---- the patches, each breaking one rule ------------------------------------------------------------------------

static void _short_block(bytecode::program_t *program)
{
    program->size = sizeof(bytecode::_header_t) - 8;
}

static void _wrong_magic(bytecode::program_t *program)
{
    _header(program)->magic ^= 1;
}

// The version before the modes' section (plans/003 09 R14), which a block of today's never is.
static void _wrong_version(bytecode::program_t *program)
{
    _header(program)->version = 1;
}

static void _unknown_flag(bytecode::program_t *program)
{
    _header(program)->flags |= 2;
}

static void _ragged_code(bytecode::program_t *program)
{
    _header(program)->sections[static_cast<uint32_t>(bytecode::_section_t::code)].size += 2;
}

// A function more than the records' section holds.
static void _function_count_past_the_records(bytecode::program_t *program)
{
    _header(program)->function_count += 1;
}

static void _moved_constants(bytecode::program_t *program)
{
    _header(program)->sections[static_cast<uint32_t>(bytecode::_section_t::constants)].offset += 8;
}

// The eleven types' bytes are padded to 16, so the byte after them is padding.
static void _dirty_padding(bytecode::program_t *program)
{
    const bytecode::_extent_t &types = _header(program)->sections[static_cast<uint32_t>(bytecode::_section_t::types)];
    program->block[types.offset + types.size] = 1;
}

static void _empty_name(bytecode::program_t *program)
{
    _record(program, 1)->name_length = 0;
}

static void _shifted_types(bytecode::program_t *program)
{
    _record(program, 1)->types_first += 1;
}

static void _no_type(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::types)[0] = bytecode::TYPE_COUNT;
}

// The parameters' modes (plans/003 09 R14): `pick`'s one byte on; a byte that is no mode; `loop`'s parameter
// `&mutable` with no write-back, and a write-back of it by value; and one byte no record's, `repick`'s parameter taken
// for a result, so its types stay where they were.
static void _shifted_modes(bytecode::program_t *program)
{
    _record(program, 1)->modes_first += 1;
}

static void _no_mode(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::modes)[0] = bytecode::PARAMETER_MODE_COUNT;
}

static void _mutable_not_written_back(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::modes)[0] = static_cast<uint8_t>(bytecode::parameter_mode_t::mutable_reference);
}

static void _value_written_back(bytecode::program_t *program)
{
    _record(program, 0)->write_back_count = 1;
}

static void _mode_unnamed(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->parameter_count -= 1;
    _record(program, REPICK_INDEX)->result_count += 1;
}

static void _write_backs_past_results(bytecode::program_t *program)
{
    _record(program, 0)->write_back_count = 2;
}

// `main` has a result and no parameter, so no `&mutable` one a write-back could be (AQ12).
static void _write_back_without_a_parameter(bytecode::program_t *program)
{
    _record(program, 2)->write_back_count = 1;
}

static void _frame_past_256(bytecode::program_t *program)
{
    _record(program, 0)->frame_size = bytecode::FRAME_REGISTERS_MAXIMUM + 1;
}

// `main`'s frame below its one result (AQ9), rejected before its code, which names r0, is read.
static void _frame_below_its_results(bytecode::program_t *program)
{
    _record(program, 2)->frame_size = 0;
}

static void _shifted_code(bytecode::program_t *program)
{
    _record(program, 1)->code_first += 1;
}

static void _shared_constants(bytecode::program_t *program)
{
    _record(program, 2)->constants_first = 0;
}

static void _shared_tables(bytecode::program_t *program)
{
    _record(program, 2)->tables_first = 0;
}

// Each section's last element no record's: the last record holding that section's elements one shorter, and the
// records after it moved back one, so every record's run still starts where the one before it ended.
static void _name_byte_unnamed(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->name_length -= 1;
}

static void _type_unnamed(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->result_count -= 1;
}

static void _code_word_unnamed(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->code_count -= 1;
}

static void _constant_unnamed(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->constants_count -= 1;
}

static void _table_unnamed_by_the_records(bytecode::program_t *program)
{
    _record(program, REPICK_INDEX)->tables_count -= 1;
}

// `rises` holds the last debug entries: `repick` traps nowhere.
static void _debug_entry_unnamed(bytecode::program_t *program)
{
    _record(program, RISES_INDEX)->debug_count -= 1;
    _record(program, REPICK_INDEX)->debug_first -= 1;
}

static void _name_range_without_debug(bytecode::program_t *program)
{
    _record(program, 0)->name_start = 1;
}

// `loop`'s name from 6 to 5 (AQ12).
static void _name_range_backwards(bytecode::program_t *program)
{
    _record(program, 0)->name_start = 6;
}

// The debug info's positions and paths (plans/003 09 R15). The base's sources are one file, "hand.pyco", so its paths
// are their count, one place, at 0 for 9 bytes, then its bytes.
static uint32_t *_paths(bytecode::program_t *program)
{
    return _section<uint32_t>(program, bytecode::_section_t::paths);
}

static void _paths_past_their_places(bytecode::program_t *program)
{
    _paths(program)[0] = 1000;
}

static void _path_one_byte_on(bytecode::program_t *program)
{
    _paths(program)[1] += 1;
}

static void _path_empty(bytecode::program_t *program)
{
    _paths(program)[2] = 0;
}

static void _paths_short_of_the_section(bytecode::program_t *program)
{
    _paths(program)[2] -= 1;
}

static void _name_of_no_file(bytecode::program_t *program)
{
    _record(program, 0)->name_position.file = 1;
}

static void _entry_of_no_file(bytecode::program_t *program)
{
    _entries(program, 0)[0].position.file = 1;
}

// `loop`'s name from column 6 to 5 of its line.
static void _name_position_backwards(bytecode::program_t *program)
{
    bytecode::debug_position_t *position = &_record(program, 0)->name_position;
    position->column = position->end_column + 1;
}

static void _entry_on_line_zero(bytecode::program_t *program)
{
    _entries(program, 0)[0].position.line = 0;
}

// Ending on a later line, so the end is no earlier than the start, at column 0.
static void _entry_ending_at_column_zero(bytecode::program_t *program)
{
    bytecode::debug_position_t *position = &_entries(program, 0)[0].position;
    position->end_line = position->line + 1;
    position->end_column = 0;
}

static void _name_position_without_debug(bytecode::program_t *program)
{
    _record(program, 0)->name_position.line = 1;
}

static void _shifted_table(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::table_directory)[0] = 1;
}

// `repick`'s table found at `pick`'s, the same size, so the tables the directory finds end with the section, though one
// is found twice and one never.
static void _one_table_twice_in_the_directory(bytecode::program_t *program)
{
    uint32_t *directory = _section<uint32_t>(program, bytecode::_section_t::table_directory);
    directory[1] = directory[0];
}

// `repick`'s table, the last, an entry shorter, so the section's last word is no table's.
static void _table_word_unheld(bytecode::program_t *program)
{
    uint32_t first = _section<uint32_t>(program, bytecode::_section_t::table_directory)[_record(program, REPICK_INDEX)->tables_first];
    _section<uint32_t>(program, bytecode::_section_t::tables)[first + 2] -= 1;
}

static void _name_index_past_the_functions(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::name_index)[0] = _header(program)->function_count;
}

// The index is `loop`, `main`, `pick`, `repick`, `results`, `rises`, `stop`, `wait`, `widen`: its first two swapped are
// out of order.
static void _unsorted_names(bytecode::program_t *program)
{
    uint32_t *index = _section<uint32_t>(program, bytecode::_section_t::name_index);
    uint32_t kept = index[0];
    index[0] = index[1];
    index[1] = kept;
}

static void _unknown_opcode(bytecode::program_t *program)
{
    _code(program, 0)[0] = bytecode::page_count(bytecode::page_t::primary);
}

static void _main_ends_with_a_step(bytecode::program_t *program)
{
    _code(program, 2)[6] = _primary_code(opcode_t::step);
}

static void _add_into_r1(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[1], 1, 1);
}

static void _load_of_no_type(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[2], 2, bytecode::TYPE_COUNT);
}

static void _constant_past_the_pool(bytecode::program_t *program)
{
    _code(program, 1)[3] = 1;
}

// `pick`'s immediate 7 as a bool's.
static void _bool_of_seven(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[6], 2, static_cast<uint32_t>(type_t::boolean));
}

static void _constant_past_int32(bytecode::program_t *program)
{
    _section<uint64_t>(program, bytecode::_section_t::constants)[0] = 1ull << 32;
}

// `pick` names r0 and r1, and its frame 3 holds a register nothing names (AQ12).
static void _frame_past_its_code(bytecode::program_t *program)
{
    _record(program, 1)->frame_size = 3;
}

// `loop`'s branch to word 2, the add's second word.
static void _branch_into_a_second_word(bytecode::program_t *program)
{
    _code(program, 0)[4] = static_cast<uint32_t>(-3);
}

static void _switch_past_the_tables(bytecode::program_t *program)
{
    _code(program, 1)[1] = 1;
}

// An entry to word 7, the immediate's second word.
static void _entry_into_a_second_word(bytecode::program_t *program)
{
    _pick_table(program)[5] = 5;
}

static void _call_past_the_functions(bytecode::program_t *program)
{
    _code(program, 2)[3] = _header(program)->function_count;
}

// None, so the window stays inside `main`'s frame of 1, as with a return of none below.
static void _call_taking_none(bytecode::program_t *program)
{
    _set_byte(&_code(program, 2)[2], 3, 0);
}

static void _return_of_none(bytecode::program_t *program)
{
    _set_byte(&_code(program, 2)[6], 2, 0);
}

// `wait`'s return of none naming r1, a second form of the one naming r0 (08-1b's audit).
static void _return_of_none_at_r1(bytecode::program_t *program)
{
    _set_byte(&_code(program, 4)[4], 1, 1);
}

// `pick`'s jump at 4 a second switch of its one table (AQ14).
static void _table_named_twice(bytecode::program_t *program)
{
    _code(program, 1)[4] = _primary_code(opcode_t::jump_table);
    _code(program, 1)[5] = 0;
}

// `pick`'s switch a jump to the next instruction, so its table is named by none (AQ14).
static void _table_named_by_none(bytecode::program_t *program)
{
    _code(program, 1)[0] = _primary_code(opcode_t::jump);
}

static void _trap_of_the_budget(bytecode::program_t *program)
{
    _set_byte(&_code(program, 3)[0], 1, static_cast<uint32_t>(bytecode::trap_t::budget_exhausted));
}

// The entry and the default to word 8, the return, so the immediate's load at 6 is reached by nothing.
static void _immediate_never_reached(bytecode::program_t *program)
{
    uint32_t *table = _pick_table(program);
    table[3] = 6;
    table[5] = 6;
}

// `loop`'s step a move, so its cycle counts nothing.
static void _loop_without_its_step(bytecode::program_t *program)
{
    _code(program, 0)[0] = _primary_code(opcode_t::move);
}

// `wait`'s step a move: Kahn's algorithm leaves the return at 4 too, which the cycle reaches, and the rejection is at
// the cycle's lowest instruction, 5 (AQ13).
static void _wait_without_its_step(bytecode::program_t *program)
{
    _code(program, 4)[5] = _primary_code(opcode_t::move);
}

// `pick`'s pool constant loaded into r0, so the path through it leaves r1 unset at the return.
static void _load_into_r0(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[2], 1, 0);
}

// `loop`'s add an int8 row's, its immediate 200, which no int8 is: rejected before the row's read of the int32 is.
static void _add_immediate_past_int8(bytecode::program_t *program)
{
    _code(program, 0)[1] = (_code(program, 0)[1] & ~0xFFu) | _primary_code(opcode_t::add_immediate_int8);
    _code(program, 0)[2] = 200;
}

// `results` returning r2, which its call clobbered: past the call's one result, so unset.
static void _read_past_a_calls_results(bytecode::program_t *program)
{
    _set_byte(&_code(program, RESULTS_INDEX)[6], 1, 2);
}

// `rises`'s way out adding as int8s, so reading r66, which the loop makes an int64, as an int8: the rejection rests on
// the rise of r64 around the loop reaching r65's copy, that copy's user, and the header's last writes (R19).
static void _risen_read_as_int8(bytecode::program_t *program)
{
    _code(program, RISES_INDEX)[11] = (_code(program, RISES_INDEX)[11] & ~0xFFu) | _primary_code(opcode_t::add_int8);
}

// `loop`'s add an int8 row's, reading the int32 `n` with no conversion: a narrowing (R25).
static void _narrowing_read(bytecode::program_t *program)
{
    _code(program, 0)[1] = (_code(program, 0)[1] & ~0xFFu) | _primary_code(opcode_t::add_immediate_int8);
}

// `main`'s 3 loaded as an int64 and passed to `loop`, whose parameter is an int32.
static void _wider_argument(bytecode::program_t *program)
{
    _set_byte(&_code(program, 2)[0], 2, static_cast<uint32_t>(type_t::int64));
}

// `loop`'s add an int64 row's, so `n` it returns is every 64 bits, and `loop` returns an int32.
static void _wider_return(bytecode::program_t *program)
{
    _code(program, 0)[1] = (_code(program, 0)[1] & ~0xFFu) | _primary_code(opcode_t::add_immediate_int64);
}

static void _entries_swapped(bytecode::program_t *program)
{
    bytecode::debug_entry_t *entries = _entries(program, 0);
    entries[0].offset = 1;
    entries[1].offset = 0;
}

static void _entry_at_a_second_word(bytecode::program_t *program)
{
    _entries(program, 0)[1].offset = 2;
}

// The add's entry moved to the branch, which can't trap.
static void _entry_at_the_branch(bytecode::program_t *program)
{
    _entries(program, 0)[1].offset = 3;
}

static void _range_backwards(bytecode::program_t *program)
{
    _entries(program, 0)[0].range = {.start = {100}, .end = {5}};
}

struct _rule_case_t
{
    const char *name;
    bytecode::rule_t rule;
    uint32_t function;
    uint32_t offset;
    bool debug; // the base built with debug info
    void (*patch)(bytecode::program_t *program);
};

static const _rule_case_t CASES[] = {
    {"a block shorter than its header", bytecode::rule_t::block_size, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _short_block},
    {"another magic", bytecode::rule_t::magic, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _wrong_magic},
    {"another version", bytecode::rule_t::version, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _wrong_version},
    {"a flag the format lacks", bytecode::rule_t::flags, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _unknown_flag},
    {"code of half a word", bytecode::rule_t::section_size, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _ragged_code},
    {"a function more than the records", bytecode::rule_t::section_size, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _function_count_past_the_records},
    {"the pools moved by 8", bytecode::rule_t::layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _moved_constants},
    {"a padding byte set", bytecode::rule_t::padding, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _dirty_padding},
    {"an empty name", bytecode::rule_t::record_name, 1, bytecode::NO_OFFSET, true, _empty_name},
    {"types one byte on", bytecode::rule_t::record_types, 1, bytecode::NO_OFFSET, true, _shifted_types},
    {"a parameter of no type", bytecode::rule_t::record_type, 0, bytecode::NO_OFFSET, true, _no_type},
    {"more write-backs than results", bytecode::rule_t::record_counts, 0, bytecode::NO_OFFSET, true, _write_backs_past_results},
    {"a write-back without a parameter", bytecode::rule_t::record_counts, 2, bytecode::NO_OFFSET, true, _write_back_without_a_parameter},
    {"modes one byte on", bytecode::rule_t::record_modes, 1, bytecode::NO_OFFSET, true, _shifted_modes},
    {"a parameter of no mode", bytecode::rule_t::record_mode, 0, bytecode::NO_OFFSET, true, _no_mode},
    {"a `&mutable` parameter not written back", bytecode::rule_t::record_write_backs, 0, bytecode::NO_OFFSET, true, _mutable_not_written_back},
    {"a parameter by value written back", bytecode::rule_t::record_write_backs, 0, bytecode::NO_OFFSET, true, _value_written_back},
    {"a frame of 257", bytecode::rule_t::record_frame, 0, bytecode::NO_OFFSET, true, _frame_past_256},
    {"a frame below its results", bytecode::rule_t::record_frame, 2, bytecode::NO_OFFSET, true, _frame_below_its_results},
    {"code one word on", bytecode::rule_t::record_code, 1, bytecode::NO_OFFSET, true, _shifted_code},
    {"constants another's", bytecode::rule_t::record_constants, 2, bytecode::NO_OFFSET, true, _shared_constants},
    {"tables another's", bytecode::rule_t::record_tables, 2, bytecode::NO_OFFSET, true, _shared_tables},
    {"a name's byte no record's", bytecode::rule_t::record_name, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _name_byte_unnamed},
    {"a type no record's", bytecode::rule_t::record_types, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _type_unnamed},
    {"a mode no record's", bytecode::rule_t::record_modes, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _mode_unnamed},
    {"a code word no record's", bytecode::rule_t::record_code, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _code_word_unnamed},
    {"a constant no record's", bytecode::rule_t::record_constants, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _constant_unnamed},
    {"a table no record's", bytecode::rule_t::record_tables, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _table_unnamed_by_the_records},
    {"a debug entry no record's", bytecode::rule_t::record_debug, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _debug_entry_unnamed},
    {"a name's range without debug info", bytecode::rule_t::record_debug, 0, bytecode::NO_OFFSET, false, _name_range_without_debug},
    {"a name's range backwards", bytecode::rule_t::record_debug, 0, bytecode::NO_OFFSET, true, _name_range_backwards},
    {"a name's position without debug info", bytecode::rule_t::record_debug, 0, bytecode::NO_OFFSET, false, _name_position_without_debug},
    {"a table one word on", bytecode::rule_t::table_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _shifted_table},
    {"a table found twice", bytecode::rule_t::table_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _one_table_twice_in_the_directory},
    {"a table's word no table's", bytecode::rule_t::table_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _table_word_unheld},
    {"names out of order", bytecode::rule_t::name_index, 0, bytecode::NO_OFFSET, true, _unsorted_names},
    {"a name's function past the functions", bytecode::rule_t::name_index, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _name_index_past_the_functions},
    {"the paths' count past their places", bytecode::rule_t::debug_paths, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _paths_past_their_places},
    {"a path one byte on", bytecode::rule_t::debug_paths, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _path_one_byte_on},
    {"an empty path", bytecode::rule_t::debug_paths, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _path_empty},
    {"the paths short of their section", bytecode::rule_t::debug_paths, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _paths_short_of_the_section},
    {"an opcode no row has", bytecode::rule_t::decode, 0, 0, true, _unknown_opcode},
    {"a function ending in a step", bytecode::rule_t::falls_off, 2, 6, true, _main_ends_with_a_step},
    {"a register past the frame", bytecode::rule_t::frame_register, 0, 1, true, _add_into_r1},
    {"a load of no type", bytecode::rule_t::load_type, 1, 2, true, _load_of_no_type},
    {"a constant past the pool", bytecode::rule_t::constant_index, 1, 2, true, _constant_past_the_pool},
    {"a bool's immediate of 7", bytecode::rule_t::immediate, 1, 6, true, _bool_of_seven},
    {"an int8 add's immediate of 200", bytecode::rule_t::immediate, 0, 1, true, _add_immediate_past_int8},
    {"an int32 constant of 2^32", bytecode::rule_t::constant_bits, 1, 2, true, _constant_past_int32},
    {"a branch into a second word", bytecode::rule_t::target, 0, 3, true, _branch_into_a_second_word},
    {"a switch past the tables", bytecode::rule_t::table_index, 1, 0, true, _switch_past_the_tables},
    {"a table's entry into a second word", bytecode::rule_t::table_target, 1, 0, true, _entry_into_a_second_word},
    {"a call past the functions", bytecode::rule_t::callee, 2, 2, true, _call_past_the_functions},
    {"a call taking no result of one", bytecode::rule_t::call_counts, 2, 2, true, _call_taking_none},
    {"a return of no value of one", bytecode::rule_t::return_count, 2, 6, true, _return_of_none},
    {"a return of none naming r1", bytecode::rule_t::return_count, 4, 4, true, _return_of_none_at_r1},
    {"a table named by a second switch", bytecode::rule_t::table_use, 1, 4, true, _table_named_twice},
    {"a trap of the budget", bytecode::rule_t::trap_code, 3, 0, true, _trap_of_the_budget},
    {"a frame past its code's registers", bytecode::rule_t::frame_exact, 1, bytecode::NO_OFFSET, true, _frame_past_its_code},
    {"a table no switch names", bytecode::rule_t::table_use, 1, bytecode::NO_OFFSET, true, _table_named_by_none},
    {"an instruction reached by nothing", bytecode::rule_t::unreachable, 1, 6, true, _immediate_never_reached},
    {"a loop without its step", bytecode::rule_t::no_step, 0, 0, true, _loop_without_its_step},
    {"a loop without its step, its way out before it", bytecode::rule_t::no_step, 4, 5, true, _wait_without_its_step},
    {"a register one path leaves unset", bytecode::rule_t::read_unset, 1, 8, true, _load_into_r0},
    {"a register a call clobbered", bytecode::rule_t::read_unset, RESULTS_INDEX, 6, true, _read_past_a_calls_results},
    {"an int32 read by an int8 row", bytecode::rule_t::operand_type, 0, 1, true, _narrowing_read},
    {"an int64 risen around a loop read as an int8", bytecode::rule_t::operand_type, RISES_INDEX, 11, true, _risen_read_as_int8},
    {"an int64 passed as an int32", bytecode::rule_t::argument_type, 2, 2, true, _wider_argument},
    {"an int64 returned as an int32", bytecode::rule_t::return_type, 0, 5, true, _wider_return},
    {"debug entries swapped", bytecode::rule_t::debug_order, 0, 0, true, _entries_swapped},
    {"a debug entry at a second word", bytecode::rule_t::debug_offset, 0, 2, true, _entry_at_a_second_word},
    {"a debug entry at a branch", bytecode::rule_t::debug_missing, 0, 1, true, _entry_at_the_branch},
    {"a range backwards", bytecode::rule_t::debug_range, 0, 0, true, _range_backwards},
    {"a name of no file", bytecode::rule_t::debug_file, 0, bytecode::NO_OFFSET, true, _name_of_no_file},
    {"an entry of no file", bytecode::rule_t::debug_file, 0, 0, true, _entry_of_no_file},
    {"a name's position backwards", bytecode::rule_t::debug_position, 0, bytecode::NO_OFFSET, true, _name_position_backwards},
    {"an entry on line 0", bytecode::rule_t::debug_position, 0, 0, true, _entry_on_line_zero},
    {"an entry ending at column 0", bytecode::rule_t::debug_position, 0, 0, true, _entry_ending_at_column_zero},
};

static bool _base(test::context_t *context, bool debug, bytecode::program_t *program)
{
    return build_hand(context->allocator, BASE, PYCO_SCRIPT_COUNT_OF(BASE), debug, program);
}

void the_verifier_accepts_the_base(test::context_t *context)
{
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _base(context, debug == 1, &program));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("the base%s: verified %u, %.*s at function %u, offset %u\n", debug == 1 ? " with debug info" : "", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
}

void each_rule_rejects_what_breaks_it_alone(test::context_t *context)
{
    for (const _rule_case_t &rule_case : CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _base(context, rule_case.debug, &program));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        // A view of the program, so a patch to its size leaves the block freed as it was given.
        bytecode::program_t view = program;
        rule_case.patch(&view);
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == rule_case.rule && rejection.function == rule_case.function && rejection.offset == rule_case.offset;
        if (!twin || !named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: twin %s, verified %u, %.*s at function %u, offset %u\n", rule_case.name, twin ? "accepted" : "not accepted", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, twin && named);
        bytecode::destroy(&program);
    }
    // Paths in a block without debug info, which no patch of the base reaches: a program of one function that can't
    // trap, so it has no entries, built with debug info, then its flag and its name's range and position cleared.
    {
        static const instruction_t ONLY_RETURN[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
        const hand_function_t returns[] = {{.name = "returns", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ONLY_RETURN, 1}, .name_range = {}}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, returns, 1, true, &program));
        _header(&program)->flags = 0;
        _record(&program, 0)->name_start = 0;
        _record(&program, 0)->name_end = 0;
        _record(&program, 0)->name_position = {};
        bytecode::rejection_t rejection = {};
        PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::debug_paths && rejection.function == bytecode::NO_FUNCTION);
        bytecode::destroy(&program);
    }
    // A paths section shorter than its first place, 6 bytes: the count and part of path 0's place, the block cut to end
    // with it, its padding zero, on a heap block of exactly its size. The count's check rejects it before a place is
    // read; the places' loop alone would read path 0's past the section and the block, which ASan sees on `sanitize`.
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _base(context, true, &program));
        bytecode::_extent_t &paths = _header(&program)->sections[static_cast<uint32_t>(bytecode::_section_t::paths)];
        PYCO_SCRIPT_REQUIRE(context, paths.size >= sizeof(uint32_t) + sizeof(bytecode::_path_t) && paths.offset + paths.size <= program.size);
        paths.size = 6;
        uint32_t size = (paths.offset + paths.size + 7) & ~7u;
        memset(program.block + paths.offset + paths.size, 0, size - paths.offset - paths.size);
        const allocator_t *heap = nullptr;
        bytecode::program_t exact = {.allocator = heap, .block = static_cast<uint8_t *>(core::allocate(heap, size, 8)), .size = size};
        PYCO_SCRIPT_REQUIRE(context, exact.block != nullptr);
        memcpy(exact.block, program.block, size);
        bytecode::rejection_t rejection = {};
        PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &exact, &rejection) == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::debug_paths && rejection.function == bytecode::NO_FUNCTION);
        bytecode::destroy(&exact);
        bytecode::destroy(&program);
    }
    // Every rule has its case.
    for (uint32_t rule = 0; rule < bytecode::rule_count(); rule++)
    {
        bool found = false;
        for (const _rule_case_t &rule_case : CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        if (!found)
        {
            core::string_view_t name = bytecode::rule_name(static_cast<bytecode::rule_t>(rule));
            printf("rule %.*s has no case\n", static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, found);
    }
}

void a_refusal_anywhere_in_the_verifier_ends_clean(test::context_t *context)
{
    // A refusal at each of the verifier's allocations in turn is `refused`, with nothing left; past the last, accepted.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _base(context, true, &program));
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 10000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(core::allocator_of(&tracking), &program, &rejection);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        clean = (reached ? verified == bytecode::verified_t::refused : verified == bytecode::verified_t::accepted) && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!clean)
        {
            printf("refusing allocation %llu of the verifier's: verified %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(verified));
        }
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-bytecode-tests: the verifier's refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 10000);
    bytecode::destroy(&program);
}

// ---- the verifier's scratch (R19) ---------------------------------------------------------------------------------

// The worst shapes at a frame of 256, `count` long. `spread(n int32) int32`: a switch whose table names each of `count`
// one-word moves and the return after them, so every instruction begins a block. `calls() int32`: `count` calls of
// `one() int32` at the frame's top, each ending a block, built with `one` alone, its function 1.
static const uint32_t SPREAD = 2048;
static instruction_t SPREAD_CODE[SPREAD + 2];
static int32_t SPREAD_TABLE[SPREAD + 1];
static instruction_t CALLS_CODE[SPREAD + 1];
static const instruction_t ONE[] = {
    {.opcode = opcode_t::load_immediate, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};

static void _write_shapes()
{
    SPREAD_CODE[0] = {.opcode = opcode_t::jump_table, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    for (uint32_t move = 0; move < SPREAD; move++)
    {
        SPREAD_CODE[1 + move] = {.opcode = opcode_t::move, .a = static_cast<uint8_t>(1 + move % 255), .b = 0, .c = 0, .d = 0, .word = 0};
        SPREAD_TABLE[move] = static_cast<int32_t>(move);
    }
    SPREAD_TABLE[SPREAD] = static_cast<int32_t>(SPREAD);
    SPREAD_CODE[SPREAD + 1] = {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0};
    for (uint32_t call = 0; call < SPREAD; call++)
    {
        CALLS_CODE[call] = {.opcode = opcode_t::call, .a = 255, .b = 0, .c = 1, .d = 0, .word = 1};
    }
    CALLS_CODE[SPREAD] = {.opcode = opcode_t::return_values, .a = 255, .b = 1, .c = 0, .d = 0, .word = 0};
}

void the_verifiers_scratch_is_within_its_bound(test::context_t *context)
{
    // R19: verify's peak scratch, on the tracking allocator, within bytecode.h's bound for the worst shapes, and, for a
    // block at every word, near it, so the bound is the scratch's and not a guess above it.
    _write_shapes();
    const hand_function_t functions[] = {
        {.name = "spread", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 256, .constants = {}, .table = {SPREAD_TABLE, SPREAD + 1}, .table_low = 0, .table_default = static_cast<int32_t>(SPREAD), .code = {SPREAD_CODE, SPREAD + 2}, .name_range = {}},
        {.name = "calls", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 256, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLS_CODE, SPREAD + 1}, .name_range = {}},
        {.name = "one", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ONE, PYCO_SCRIPT_COUNT_OF(ONE)}, .name_range = {}},
    };
    struct shape_t
    {
        const char *name;
        uint32_t first;
        uint32_t count;
        uint64_t words;
        uint64_t entries;
        uint64_t tables;
        bool near;
    };
    const shape_t shapes[] = {
        {"a block at every word", 0, 1, 2 + SPREAD + 1, SPREAD + 2, 1, true},
        {"a block at every call", 1, 2, 2 * SPREAD + 1, 0, 0, false},
    };
    for (const shape_t &shape : shapes)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, functions + shape.first, shape.count, false, &program));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::rejection_t rejection = {};
        bool accepted = bytecode::verify(core::allocator_of(&tracking), &program, &rejection) == bytecode::verified_t::accepted;
        size_t peak = core::peak_bytes(&tracking);
        uint64_t bound = bytecode::verify_scratch_bound(shape.words, shape.entries, shape.tables);
        bool within = accepted && peak <= bound && core::live_count(&tracking) == 0;
        bool near = !shape.near || static_cast<uint64_t>(peak) * 100 >= bound * 95;
        printf("pyco-script-bytecode-tests: the verifier's scratch, %s: %zu bytes for %llu words, %.1f a word, its bound %llu\n", shape.name, peak, static_cast<unsigned long long>(shape.words), static_cast<double>(peak) / static_cast<double>(shape.words),
               static_cast<unsigned long long>(bound));
        PYCO_SCRIPT_CHECK(context, within && near);
        core::destroy(&tracking);
        bytecode::destroy(&program);
    }
}

// ---- the dataflow's cost on the frame's axis (R20) ----------------------------------------------------------------

// `shift() int64` at a frame of `frame`: r0 loaded as an int64, then LOOPS loops in sequence, each after a load of
// every other register as an int32, and each a step, a move of every register into the one above it, from the top down,
// and a branch back. So a register's set rises to `all` one register a time around each loop, every loop anew, since
// its loads narrow the registers again: a plain worklist walks each loop once a register, F times F moves, while the
// sparse dataflow carries each rise once. Without the loads only the first loop would rise one register a trip, the
// rest entered with every register risen already, and a plain worklist would cost F times F once and pass. The function
// grows with F, a load and a move a register.
static const uint32_t LOOPS = 256;

static bool _measure_shift(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    uint32_t frame = count < 2 ? 2 : count;
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = true;
    kept = core::push(&code, instruction_t{.opcode = opcode_t::load_immediate, .a = 0, .b = static_cast<uint8_t>(type_t::int64), .c = 0, .d = 0, .word = 0});
    for (uint32_t loop = 0; loop < LOOPS && kept; loop++)
    {
        for (uint32_t register_index = 1; register_index < frame && kept; register_index++)
        {
            kept = core::push(&code, instruction_t{.opcode = opcode_t::load_immediate, .a = static_cast<uint8_t>(register_index), .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0});
        }
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
        for (uint32_t register_index = frame - 1; register_index > 0 && kept; register_index--)
        {
            kept = core::push(&code, instruction_t{.opcode = opcode_t::move, .a = static_cast<uint8_t>(register_index), .b = static_cast<uint8_t>(register_index - 1), .c = 0, .d = 0, .word = 0});
        }
        // Back to the step, past the branch's own two words, the frame's moves, one fewer than its registers, and the
        // step.
        uint32_t back = 2 + frame;
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 10, .c = 0, .d = 0, .word = static_cast<uint32_t>(-static_cast<int32_t>(back))});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0});
    const hand_function_t function = {.name = "shift", .parameters = {}, .results = {INT64, 1}, .write_back_count = 0, .frame_size = frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code.data, code.count}, .name_range = {}};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("shift at a frame of %u: %.*s at offset %u\n", frame, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    return kept;
}

void verifying_scales_linearly_in_the_frame(test::context_t *context)
{
    // R20: the ladder's items are the frame's registers, 4, 32 and 256, `verify` alone timed. About 8 times for 8 times
    // the frame is the sparse dataflow's; a plain worklist's F times F is about 64, which fails.
    const char *const names[1] = {"verifying registers rising around loops"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_shift, nullptr, 256));
}
