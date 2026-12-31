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
#include "evaluator/evaluator.h"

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

// A row's own bytes of its first word: its code, or on the second page `extended`'s and its code in the top byte.
static uint32_t _row_code(opcode_t opcode)
{
    const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
    return info.page == bytecode::page_t::primary ? info.code : bytecode::opcode_info(opcode_t::extended).code | static_cast<uint32_t>(info.code) << 24;
}

// A first word made another row's, `a` and `b` kept, where neither row has `c` there.
static void _set_row(uint32_t *word, opcode_t opcode)
{
    *word = (*word & 0x00FFFF00u) | _row_code(opcode);
}

// `loop`'s add of an immediate made the row of 8 and 16 bits, of the type `named` and the immediate `value`.
static void _add_narrow(bytecode::program_t *program, uint32_t named, uint32_t value)
{
    _set_row(&_code(program, 0)[1], opcode_t::add_immediate_narrow);
    _code(program, 0)[2] = named << 16 | value;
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

// A byte past the scalars and `address`, which a parameter may be (plans/005-data 01 R17).
static void _no_type(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::types)[0] = static_cast<uint8_t>(bytecode::type_t::address) + 1;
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
    index[0] = index[bytecode::_CALLABLE_WORDS];
    index[bytecode::_CALLABLE_WORDS] = kept;
}

// `loop`'s first form, the first of all, another type's.
static void _entry_of_another_type(bytecode::program_t *program)
{
    uint32_t *form = _section<uint32_t>(program, bytecode::_section_t::entry_forms);
    form[0] = form[0] == 0 ? 1 : 0;
}

// The second function's forms where the first's are.
static void _entry_forms_of_another(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::name_index)[bytecode::_CALLABLE_WORDS + 1] = 0;
}

static void _root_path_cut(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::root_path)[0] = 0xFF;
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

// `main`'s return of one by the row for none, its b left as it was, and `wait`'s of none by the row for one (008/03-1).
static void _return_of_one_as_none(bytecode::program_t *program)
{
    _set_byte(&_code(program, 2)[6], 0, _primary_code(opcode_t::return_none));
}

static void _return_of_none_as_one(bytecode::program_t *program)
{
    _set_byte(&_code(program, 4)[4], 0, _primary_code(opcode_t::return_value));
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

// `loop`'s add a remainder by the two divisors that its row asks nothing of, so none may name them (plans/008-speed 04
// U12).
static void _remainder_of(bytecode::program_t *program, uint32_t divisor)
{
    _set_row(&_code(program, 0)[1], opcode_t::remainder_immediate_int32);
    _code(program, 0)[2] = divisor;
}

static void _remainder_by_zero(bytecode::program_t *program)
{
    _remainder_of(program, 0);
}

static void _remainder_by_minus_one(bytecode::program_t *program)
{
    _remainder_of(program, UINT32_MAX);
}

// `loop`'s add an int8 row's, its immediate 200, which no int8 is: rejected before the row's read of the int32 is.
static void _add_immediate_past_int8(bytecode::program_t *program)
{
    _add_narrow(program, static_cast<uint32_t>(type_t::int8), 200);
}

// `loop`'s add a row of 8 and 16 bits (plans/008-speed 01 L1) that names an int32, or no type; and one of an int8
// with a bit in the word's top byte.
static void _narrow_row_of_int32(bytecode::program_t *program)
{
    _add_narrow(program, static_cast<uint32_t>(type_t::int32), 1);
}

static void _narrow_row_of_no_type(bytecode::program_t *program)
{
    _add_narrow(program, bytecode::TYPE_COUNT, 1);
}

static void _narrow_row_past_its_type(bytecode::program_t *program)
{
    _add_narrow(program, 1u << 8 | static_cast<uint32_t>(type_t::int8), 1);
}

// `results` returning r2, which its call clobbered: past the call's one result, so unset.
static void _read_past_a_calls_results(bytecode::program_t *program)
{
    _set_byte(&_code(program, RESULTS_INDEX)[6], 1, 2);
}

// `rises`'s way out adding as int32s, so reading r66, which the loop makes an int64, as one: the rejection rests on
// the rise of r64 around the loop reaching r65's copy, that copy's user, and the header's last writes (R19).
static void _risen_read_as_int32(bytecode::program_t *program)
{
    _code(program, RISES_INDEX)[11] = (_code(program, RISES_INDEX)[11] & ~0xFFu) | _primary_code(opcode_t::add_int32);
}

// `loop`'s add an int8 row's, reading the int32 `n` with no conversion: a narrowing (R25).
static void _narrowing_read(bytecode::program_t *program)
{
    _add_narrow(program, static_cast<uint32_t>(type_t::int8), 1);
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

// ---- the struct base's patches (plans/005-data 01 R17, R18) --------------------------------------------------------
//
// The bytecode suite's struct program (programs.cpp): records point and pair, constants point {1, 2} and a pair, and
// `shift` (function 0) and `main` (function 1). Their words: shift's load_through at 0, store_through at 2, copy at 4,
// load_through at 6 and return at 8; main's address_of at 0, copy_constant at 2, address_of at 4, zero at 6,
// address_of at 8, moves at 10-12, call at 13, load_frame at 15 and 17, store_frame at 19, address_of at 21,
// copy_constant at 23, load_frame at 25, address_of at 27 and 29, equal_records at 31 and not_equal_records at 33.

static uint32_t *_record_words(bytecode::program_t *program)
{
    return _section<uint32_t>(program, bytecode::_section_t::records);
}

static bytecode::slot_t *_slots(bytecode::program_t *program, uint32_t function)
{
    return _section<bytecode::slot_t>(program, bytecode::_section_t::slots) + _record(program, function)->slots_first;
}

// pair's fields one word on: its first field's index not where point's ended.
static void _record_fields_shifted(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 0] += 1;
}

// pair's first field its own record, which is no earlier one.
static void _record_holding_itself(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[2] = bytecode::RECORD_BASE + 1;
}

// point's constant of 4 bytes, not its record's 8.
static void _constant_of_another_size(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::memory_constants)[2] = 4;
}

// The pair constant's bool 2, which is not canonical.
static void _constant_not_canonical(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[8 + 16] = 2;
}

// shift's int32 result an address, which only a parameter is.
static void _result_an_address(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::types)[_record(program, 0)->types_first + 3] = static_cast<uint8_t>(type_t::address);
}

// shift's `&mutable` struct counted as a write-back, which only a scalar one has.
static void _struct_written_back(bytecode::program_t *program)
{
    _record(program, 0)->write_back_count = 1;
}

static void _slots_shifted(bytecode::program_t *program)
{
    _record(program, 1)->slots_first += 1;
}

static void _slot_of_no_record(bytecode::program_t *program)
{
    _slots(program, 1)[1].record = 9;
}

// main's pair at 20, not aligned to its 8.
static void _slot_misaligned(bytecode::program_t *program)
{
    _slots(program, 1)[2].place = 20;
}

// shift's result slot before its second parameter's, each kind still numbered in order: the k-th address parameter's
// slot is the k-th after the memory slots, so a result takes the parameters' last.
static void _result_slot_first(bytecode::program_t *program)
{
    bytecode::slot_t *slots = _slots(program, 0);
    bytecode::slot_t result = slots[2];
    slots[2] = slots[1];
    slots[1] = result;
}

// pair one field short, its bool a field past the last record's.
static void _fields_past_the_last_record(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 1] -= 1;
}

// point's constant of pair's record, its 8 bytes not pair's 24.
static void _constant_of_another_record(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::memory_constants)[0] = 1;
}

// The pair constant made a point, {3, 4}, of 8 bytes: the 16 bytes after it are no constant's.
static void _bytes_past_the_last_constant(bytecode::program_t *program)
{
    uint32_t *constants = _section<uint32_t>(program, bytecode::_section_t::memory_constants);
    constants[5] = 0; // the second constant's record, five words a constant (plans/005-data 06 R36)
    constants[7] = 8; // and its size
}

// main's last point at 42, after the pair's end but not aligned to its 4.
static void _slot_misaligned_past_the_others(bytecode::program_t *program)
{
    _slots(program, 1)[3].place = 42;
}

static void _memory_past_its_slots(bytecode::program_t *program)
{
    _record(program, 1)->memory_size = 56;
}

// main's first load at 2, inside s0's x.
static void _load_inside_a_field(bytecode::program_t *program)
{
    _code(program, 1)[16] = 2;
}

// main's second address_of at 12, inside s1 but not its start.
static void _address_inside_a_slot(bytecode::program_t *program)
{
    _code(program, 1)[5] = 12;
}

// main's zero of record 9.
static void _zero_of_no_record(bytecode::program_t *program)
{
    _code(program, 1)[7] = 9u << 8;
}

// main's first copy_constant of constant 2, past the two.
static void _constant_past_the_constants(bytecode::program_t *program)
{
    _code(program, 1)[3] = 2;
}

// main's first load_frame of type 20.
static void _frame_load_of_no_type(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[15], 2, 20);
}

// main's store_frame storing r0, s0's reference.
static void _reference_stored(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[19], 1, 0);
}

// main's first copy_constant of the pair constant into s0, a point.
static void _constant_into_another_record(bytecode::program_t *program)
{
    _code(program, 1)[3] = 1;
}

// main's zero of s1, a point, as a pair.
static void _zero_of_another_record(bytecode::program_t *program)
{
    _code(program, 1)[7] = 1u << 8;
}

// main's equal_records comparing r10, the pair, with s3, a point, as pairs: its second reference is of a record that
// doesn't begin with one. (As points the two may be compared: a pair begins with a point.)
static void _pair_compared_with_a_point(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[31], 2, 10);
    _set_byte(&_code(program, 1)[32], 1, 1);
}

// main's store_frame storing r9, an int32, as the pair's bool at 32.
static void _int32_stored_as_a_bool(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[19], 2, static_cast<uint32_t>(type_t::boolean));
    _code(program, 1)[20] = 32;
}

// shift's copy into r0, p by value, which is read-only.
static void _copy_into_a_read_only_reference(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[4], 1, 0);
}

// point's constant of record 9, no record.
static void _constant_of_no_record(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::memory_constants)[0] = 9;
}

// The pair constant at 16, not where point's ended, at 8.
static void _constant_not_where_the_previous_ended(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::memory_constants)[6] = 16; // the second constant's first byte
}

// main's second slot of kind 7, no kind.
static void _slot_of_no_kind(bytecode::program_t *program)
{
    _slots(program, 1)[1].kind = static_cast<bytecode::slot_kind_t>(7);
}

// main's second point at 4, aligned but before the first's end.
static void _slot_before_the_previous_end(bytecode::program_t *program)
{
    _slots(program, 1)[1].place = 4;
}

// shift's second parameter slot numbered 2, not 1.
static void _parameter_slot_out_of_order(bytecode::program_t *program)
{
    _slots(program, 0)[1].place = 2;
}

// shift's result slot numbered 1, not 0.
static void _result_slot_out_of_order(bytecode::program_t *program)
{
    _slots(program, 0)[2].place = 1;
}

// main's first load_frame at 100, past every slot.
static void _load_past_the_slots(bytecode::program_t *program)
{
    _code(program, 1)[16] = 100;
}

// main's second address_of at 100, past every slot.
static void _address_past_the_slots(bytecode::program_t *program)
{
    _code(program, 1)[5] = 100;
}

// point's first field of type 12, between the scalars and the records.
static void _field_between_scalars_and_records(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[0] = 12;
}

// shift's first load_through of type 20.
static void _load_through_no_type(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[0], 3, 20);
}

// main's equal_records comparing r12 with r8, an int32.
static void _value_compared_as_a_reference(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[32], 0, 8);
}

// shift's first load_through at 8, past point's fields.
static void _load_through_past_the_record(bytecode::program_t *program)
{
    _code(program, 0)[1] = 8;
}

// shift's store_through through r0, p by value, which is read-only.
static void _store_through_a_read_only_reference(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[2], 2, 0);
}

// main's zero of s1 made a zero of s0, so the call reads s1 unwritten.
static void _argument_never_written(bytecode::program_t *program)
{
    _set_byte(&_code(program, 1)[6], 1, 0);
}

// shift's copy into r1, q, so its result is never written.
static void _result_never_written(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[4], 1, 1);
}

// ---- the enum base's patches (plans/005-data 03 R9, C6) ------------------------------------------------------------
//
// The bytecode suite's enum program (programs.cpp): records a, b, c, the enum shape [a, b, c] (record 3, its words
// 9-11, its cases' fields 3-5), d, the enum other [d] (record 5, its case's field 7) and holder; constants shape's b at
// byte 0 and shape's a at byte 24, its union at 32. `main`'s words: make_case at 12, the tag's load_frame at 16 and
// address_field at 28.

// shape of kind 2, no kind.
static void _record_of_no_kind(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 3 + 2] = bytecode::RECORD_KIND_COUNT;
}

// shape's first case an int32, not a payload's record.
static void _case_of_a_scalar(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[3] = static_cast<uint32_t>(type_t::int32);
}

// shape with no case.
static void _enum_of_no_case(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 3 + 1] = 0;
}

// other's case shape, an enum's record.
static void _payload_an_enum(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[7] = bytecode::RECORD_BASE + 3;
}

// shape's second case a, its first case's payload too.
static void _payload_listed_twice(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[4] = bytecode::RECORD_BASE + 0;
}

// other's case a, which shape lists.
static void _payload_of_two_enums(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[7] = bytecode::RECORD_BASE + 0;
}

// main's make_case naming shape, which no enum lists as a payload.
static void _case_of_no_payload(bytecode::program_t *program)
{
    _code(program, 0)[13] = 3u << 8;
}

// main's make_case into p1, the payload, from s2, the enum.
static void _case_made_into_its_payload(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[12], 1, 1);
    _set_byte(&_code(program, 0)[12], 2, 3);
}

// main's load of s0's tag made a store to it.
static void _tag_stored(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[16], 0, bytecode::code_of(opcode_t::store_frame));
}

// main's load of s0's tag at 8, inside its union.
static void _load_past_the_tag(bytecode::program_t *program)
{
    _code(program, 0)[17] = 8;
}

// main's address_field at 16, inside h's shape.
static void _field_within_an_enum(bytecode::program_t *program)
{
    _code(program, 0)[29] = 16;
}

// The first constant's tag 3, past shape's three cases.
static void _tag_of_no_case(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[0] = 3;
}

// The second constant's byte past its case's payload, a's 4 bytes, inside its union.
static void _union_past_its_payload(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[24 + 12] = 1;
}

// The first constant's byte between its tag and its union.
static void _gap_after_the_tag(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[4] = 1;
}

// ---- the optional base's patches (plans/005-data 04 R5) ------------------------------------------------------------
//
// The bytecode suite's optional program (programs.cpp): records point, some, the optional ?point [some] (record 2, its
// field 3) and holder; constants ?point present at byte 0, its presence at 8, and empty at 16. `main`'s words: the
// presence's load_frame at 6, the store_frame into some at 12, make_case at 16, address_field into holder at 24 and
// load_through at 32.

// ?point of an int32, not a payload's record.
static void _optional_of_a_scalar(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[3] = static_cast<uint32_t>(type_t::int32);
}

// ?point of two payloads, some's and point, box's first field then point too.
static void _optional_of_two_payloads(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::records)[bytecode::_RECORD_WORDS * 2 + 1] = 2;
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[4] = bytecode::RECORD_BASE + 0;
}

// ?point's payload point, so some is no payload, and make_case names it.
static void _optional_of_another_payload(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[3] = bytecode::RECORD_BASE + 0;
}

// main's store into some at 0, s0's value's x.
static void _optional_value_stored(bytecode::program_t *program)
{
    _code(program, 0)[13] = 0;
}

// main's store of its presence bool into s0's presence.
static void _optional_presence_stored(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[12], 1, 2);
    _set_byte(&_code(program, 0)[12], 2, static_cast<uint32_t>(type_t::boolean));
    _code(program, 0)[13] = 8;
}

// main's load of s0's presence as an int32.
static void _presence_loaded_as_an_int(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[6], 2, static_cast<uint32_t>(type_t::int32));
}

// main's load through the read-only reference into s0's value made a store through it.
static void _stored_through_an_optional(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[32], 0, bytecode::code_of(opcode_t::store_through));
    _set_byte(&_code(program, 0)[32], 1, 1);
}

// main's address_field into s0's value, so its make_case makes `some` into a payload, no optional.
static void _some_made_into_a_value(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[24], 2, 0);
    _code(program, 0)[25] = 0;
}

// main's make_case made an unpack of ?point's payload, the extended row's code its first word's top byte.
static void _optional_unpacked(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::unpack_case);
}

// The present constant's presence 2.
static void _presence_of_two(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[8] = 2;
}

// The empty constant's value not zero.
static void _empty_with_a_value(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[16] = 1;
}

// The present constant's padding after its presence.
static void _optional_padding_set(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[9] = 1;
}

static const _rule_case_t OPTIONAL_CASES[] = {
    {"an optional of a scalar", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _optional_of_a_scalar},
    {"an optional of two payloads", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _optional_of_two_payloads},
    {"an optional of another payload than make_case names", bytecode::rule_t::record_index, 0, 16, false, _optional_of_another_payload},
    {"a store into an optional's value", bytecode::rule_t::memory_access, 0, 12, false, _optional_value_stored},
    {"a store into an optional's presence", bytecode::rule_t::memory_access, 0, 12, false, _optional_presence_stored},
    {"a presence loaded as an int32", bytecode::rule_t::memory_access, 0, 6, false, _presence_loaded_as_an_int},
    {"a store through a reference into an optional's value", bytecode::rule_t::reference_mutable, 0, 32, false, _stored_through_an_optional},
    {"some made into an optional's value", bytecode::rule_t::reference_record, 0, 26, false, _some_made_into_a_value},
    {"an optional's payload unpacked", bytecode::rule_t::record_index, 0, 16, false, _optional_unpacked},
    {"an optional constant's presence 2", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _presence_of_two},
    {"an empty constant with a value", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _empty_with_a_value},
    {"an optional constant's padding set", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _optional_padding_set},
};

static const _rule_case_t ENUM_CASES[] = {
    {"a record of no kind", bytecode::rule_t::record_kind, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _record_of_no_kind},
    {"an enum's case a scalar", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _case_of_a_scalar},
    {"an enum of no case", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _enum_of_no_case},
    {"a payload an enum", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _payload_an_enum},
    {"a payload one enum lists twice", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _payload_listed_twice},
    {"a payload two enums list", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _payload_of_two_enums},
    {"a case of a record no enum lists", bytecode::rule_t::record_index, 0, 12, false, _case_of_no_payload},
    {"a case made into its payload", bytecode::rule_t::reference_record, 0, 12, false, _case_made_into_its_payload},
    {"a tag stored", bytecode::rule_t::memory_access, 0, 16, false, _tag_stored},
    {"a load inside an enum's union", bytecode::rule_t::memory_access, 0, 16, false, _load_past_the_tag},
    {"a field addressed within an enum", bytecode::rule_t::field_offset, 0, 28, false, _field_within_an_enum},
    {"a constant's tag of no case", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _tag_of_no_case},
    {"a constant's union past its case's payload", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _union_past_its_payload},
    {"a constant's byte between its tag and its union", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _gap_after_the_tag},
};

// The rules the memory programs below break, which no patch of a base reaches: a record's size, an argument's
// reference, R18's dominance and R22a's field references, each on a program built for it.
// ---- the string base's patches (plans/005-data 05) -----------------------------------------------------------------
//
// The bytecode suite's string program (programs.cpp): records 0 a string and 1 named { string, int32 }; strings
// "héllo" at 0 of the strings' section and "ab" at 24; constant 0 the string 0 at 0 and 1 named { "ab", 7 } at 8.
// `main`'s words: string_join at 16, string_append at 18, string_length at 19, string_byte at 26, string_compare at 34,
// and the load_frame of s3's count at 41; `drain`'s copy of its `&` parameter at 2.

// The first string's count one, not the program's.
static void _string_counted_once(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::strings)[0] = 1;
}

// The first string's é made a byte no UTF-8 holds.
static void _string_not_utf8(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::strings)[sizeof(bytecode::string_header_t) + 1] = 0xFF;
}

// The first string's capacity past its length.
static void _string_capacity_past_its_length(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::strings)[2] = 99;
}

// Constant 1's string word 4, past the program's three strings, words their indexes plus 1 (rule 1, 06-2b).
static void _constant_string_past_the_strings(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[8] = 4;
}

// Constant 1's string word 3, naming the program's empty string, whose one form is 0 (rule 1, 06-2b).
static void _constant_string_naming_the_empty_one(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[8] = 3;
}

// named made a string's record, which holds no field.
static void _string_record_with_fields(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::records)[bytecode::_RECORD_WORDS * 1 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::string);
}

// main's counted run three slots, s3 and s4 outside it though they hold strings.
static void _counted_slots_outside_the_run(bytecode::program_t *program)
{
    _record(program, 0)->counted_count = 3;
}

// main's comparison of condition 4, past the four.
static void _comparison_of_no_condition(bytecode::program_t *program)
{
    _code(program, 0)[35] = 2u | 4u << 8;
}

// main's load of s3's count made a load of its name's word as a uint64, an owned address in a register (R2).
static void _string_word_loaded(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[41], 2, static_cast<uint32_t>(type_t::uint64));
    _code(program, 0)[42] = 24;
}

// The same load through s3's reference.
static void _string_word_loaded_through(bytecode::program_t *program)
{
    _code(program, 0)[41] = _primary_code(opcode_t::load_through) | 16u << 8 | 3u << 16 | static_cast<uint32_t>(type_t::uint64) << 24;
    _code(program, 0)[42] = 0;
}

// The load made a store of r10's int32 into s0's word.
static void _scalar_stored_into_a_string(bytecode::program_t *program)
{
    _code(program, 0)[41] = _primary_code(opcode_t::store_frame) | 10u << 8 | static_cast<uint32_t>(type_t::int32) << 16;
    _code(program, 0)[42] = 0;
}

// main's string_length of s3, a named, not a string.
static void _length_of_a_struct(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[19], 2, 3);
}

// main's append to s4, which nothing has written but the frame's entry, which zeroes the counted run (R41).
static void _append_to_an_unwritten_string(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[18], 1, 7);
}

// main's byte at r8's int64 offset.
static void _byte_at_an_int64(bytecode::program_t *program)
{
    _code(program, 0)[27] = 8;
}

// drain's copy of its `&` parameter made a move, which leaves its source zero: a write through a read-only reference.
static void _move_from_a_read_only_string(bytecode::program_t *program)
{
    _set_row(&_code(program, 1)[2], opcode_t::move_record);
}

// main's address_of r7 of s4 at 8 made the reference of a program constant past the two (plans/006-abstraction 05 R16).
static void _place_past_the_constants(bytecode::program_t *program)
{
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode({.opcode = opcode_t::constant_address, .a = 7, .b = 0, .c = 0, .d = 0, .word = 2}, encoded));
    _code(program, 0)[8] = encoded[0];
    _code(program, 0)[9] = encoded[1];
}

// ---- the array base's patches (plans/005-data 06 R1) ----------------------------------------------------------------
//
// The bytecode suite's array program (programs.cpp): arrays 0 [1, 2, 3] of int32 at 0 of the arrays' bytes, 1 two
// strings' words at 16, 2 empty at 32, 3 two arrays' words at 32, 4 two bools at 48, the section 56 bytes; records 1
// []int32 and 5 holder { []int32, int32 }; constant 0 holder { array 0, 3 }. `main`'s words: the push of r9 onto s1 at
// 22, s1's length at 23, its load at 26 and store of r9 at 28, the slice s0 = s1[r14 ..< r15] at 35, the zeroing of
// s4 at 47, the holder's push onto s4 at 49 and its load from it at 51, and the split into s2 at 62.

static uint32_t *_array_entry(bytecode::program_t *program, uint32_t index)
{
    return _section<uint32_t>(program, bytecode::_section_t::array_directory) + 4 * index;
}

static uint8_t *_array_bytes(bytecode::program_t *program)
{
    return _section<uint8_t>(program, bytecode::_section_t::array_bytes);
}

static void _array_too_long(bytecode::program_t *program)
{
    _array_entry(program, 0)[2] = 0x80000000u;
}

static void _array_size_not_its_length(bytecode::program_t *program)
{
    _array_entry(program, 0)[3] = 8;
}

static void _array_after_a_gap(bytecode::program_t *program)
{
    _array_entry(program, 1)[1] = 24;
}

static void _array_of_no_type(bytecode::program_t *program)
{
    _array_entry(program, 0)[0] = bytecode::RECORD_BASE - 1;
}

static void _array_padding_set(bytecode::program_t *program)
{
    _array_bytes(program)[13] = 1;
}

static void _array_bool_of_two(bytecode::program_t *program)
{
    _array_bytes(program)[48] = 2;
}

static void _array_string_past_the_strings(bytecode::program_t *program)
{
    _array_bytes(program)[16] = 6; // past the five strings, words their indexes plus 1 (rule 1, 06-2b)
}

static void _array_string_naming_the_empty_one(bytecode::program_t *program)
{
    _array_bytes(program)[16] = 5; // the empty string's index plus 1, whose one form is 0 (rule 1, 06-2b)
}

static void _array_naming_the_empty_one(bytecode::program_t *program)
{
    _array_bytes(program)[40] = 3; // array 3's second word naming array 2, the empty one, whose one form is 0
}

static void _array_naming_a_later_array(bytecode::program_t *program)
{
    _array_bytes(program)[32] = 5; // array 4's word (rule 1, 06-2b)
}

static void _array_naming_another_element_type(bytecode::program_t *program)
{
    _array_bytes(program)[32] = 2; // array 1's word, its element a string (rule 1, 06-2b)
}

static void _array_bytes_after_the_last_set(bytecode::program_t *program)
{
    _array_bytes(program)[52] = 1;
}

static void _constant_array_of_another_element_type(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[0] = 2; // array 1's word (rule 1, 06-2b)
}

static void _constant_array_naming_the_empty_one(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[0] = 3; // array 2's word, the empty one's (rule 1)
}

static void _array_record_of_two_fields(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::records)[bytecode::_RECORD_WORDS * 5 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::array);
}

// s1's length made s3's, a holder's.
static void _array_length_of_a_struct(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[23], 2, 3);
}

// The load named an int64's, s1 an []int32.
static void _array_load_of_another_type(bytecode::program_t *program)
{
    _code(program, 0)[27] = static_cast<uint32_t>(type_t::int64);
}

// The store of r11, an int64, into the []int32.
static void _array_store_of_another_type(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[28], 1, 11);
}

// The slice's first bound r0, a reference, not an int32.
static void _array_slice_by_a_reference(bytecode::program_t *program)
{
    _code(program, 0)[36] = 0u | 15u << 8;
}

// The slice's second word with a bit above its flags (R24).
static void _array_slice_past_its_flags(bytecode::program_t *program)
{
    _code(program, 0)[36] |= 1u << 18;
}

// The zeroing made s1's, so nothing but the frame's entry has written s4 at the holder's push (R41).
static void _array_pushed_unwritten(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[47], 1, 1);
    _code(program, 0)[48] = 1u << 8;
}

// The holder's load named record 6, the []holder, not its element's.
static void _array_record_of_another_element(bytecode::program_t *program)
{
    _code(program, 0)[52] = 16u | 6u << 8;
}

// The split into s0, an []int32.
static void _array_split_into_ints(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[62], 1, 0);
}

static const _rule_case_t ARRAY_CASES[] = {
    {"an array's length of a struct", bytecode::rule_t::reference_record, 0, 23, false, _array_length_of_a_struct},
    {"an array's load of another type", bytecode::rule_t::reference_record, 0, 26, false, _array_load_of_another_type},
    {"an array's store of another type", bytecode::rule_t::operand_type, 0, 28, false, _array_store_of_another_type},
    {"an array's slice by a reference", bytecode::rule_t::reference_read, 0, 35, false, _array_slice_by_a_reference},
    {"an array's slice with a bit above its flags", bytecode::rule_t::decode, 0, 35, false, _array_slice_past_its_flags},
    {"a record element's load of another record", bytecode::rule_t::reference_record, 0, 51, false, _array_record_of_another_element},
    {"a split into an []int32", bytecode::rule_t::reference_record, 0, 62, false, _array_split_into_ints},
    {"an array's length past 2^31 - 1", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_too_long},
    {"an array's size not its length times its element's", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_size_not_its_length},
    {"an array after a gap", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_after_a_gap},
    {"an array of no type", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_of_no_type},
    {"a byte between arrays set", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_padding_set},
    {"an array's bool of 2", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_bool_of_two},
    {"an array's string past the strings", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_string_past_the_strings},
    {"an array naming a later array", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_naming_a_later_array},
    {"an array naming one of another element type", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_naming_another_element_type},
    {"an array's string naming the empty one", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_string_naming_the_empty_one},
    {"an array naming the empty one", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_naming_the_empty_one},
    {"a byte after the last array set", bytecode::rule_t::array_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_bytes_after_the_last_set},
    {"a constant's array of another element type", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_array_of_another_element_type},
    {"a constant's array naming the empty one", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_array_naming_the_empty_one},
    {"an array's record of two fields", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _array_record_of_two_fields},
};

// ---- the map base's patches (plans/005-data 07 R15, R22) ------------------------------------------------------------
//
// The bytecode suite's map program (programs.cpp, MAP_MEMORY): map 0 ["ab": 3, "c": 5] of record 1, its keys' words at
// 0 and its values at 16 of the maps' bytes; `main`'s lookup at 14, its insert at 20, `contains` at 24, `keys` at 26,
// `map_value_at` at 35 and its removal at 37.

static uint32_t *_map_entry(bytecode::program_t *program, uint32_t index)
{
    return _section<uint32_t>(program, bytecode::_section_t::map_directory) + 5 * index;
}

static uint8_t *_map_bytes(bytecode::program_t *program)
{
    return _section<uint8_t>(program, bytecode::_section_t::map_bytes);
}

static void _map_too_long(bytecode::program_t *program)
{
    _map_entry(program, 0)[2] = 0x80000000u;
}

// AQ246: 2^31 - 1, within MAP_LENGTH_MAXIMUM, a length the block's bytes don't hold, refused before the keys' order is
// sized by it.
static void _map_longest_past_its_bytes(bytecode::program_t *program)
{
    _map_entry(program, 0)[2] = 0x7FFFFFFFu;
}

// The most scratch `verify` may take of a block (AQ246), from the block alone: every function's code, tables and slots
// as the largest's, its records, fields, text forms and strings, and a map entry for each byte of the maps' section,
// since each entry is at least a byte of it. A mutation in place changes none of these.
static uint64_t _scratch_bound_of(bytecode::program_t *program)
{
    const bytecode::program_t *shown = program;
    uint64_t words = 0;
    uint64_t slots = 0;
    for (uint32_t index = 0; index < bytecode::function_count(shown); index++)
    {
        words += bytecode::function(shown, index).code.count;
        slots += bytecode::function(shown, index).slots.count;
    }
    uint64_t fields = 0;
    for (uint32_t index = 0; index < bytecode::record_count(shown); index++)
    {
        fields += bytecode::record(shown, index).fields.count;
    }
    const bytecode::_extent_t *sections = _header(program)->sections;
    uint64_t entries = sections[static_cast<uint32_t>(bytecode::_section_t::tables)].size / sizeof(uint32_t);
    uint64_t tables = sections[static_cast<uint32_t>(bytecode::_section_t::table_directory)].size / sizeof(uint32_t);
    uint64_t map_bytes = sections[static_cast<uint32_t>(bytecode::_section_t::map_bytes)].size;
    return bytecode::verify_scratch_bound(words, entries, tables, bytecode::record_count(shown), fields, slots, bytecode::text_form_count(shown), map_bytes, bytecode::string_count(shown));
}

static void _map_size_not_its_parts(bytecode::program_t *program)
{
    _map_entry(program, 0)[3] = 16;
}

static void _map_after_a_gap(bytecode::program_t *program)
{
    _map_entry(program, 0)[1] = 8;
}

static void _map_of_no_map(bytecode::program_t *program)
{
    _map_entry(program, 0)[0] = 0; // the string's record
}

static void _map_after_more_arrays_than_there_are(bytecode::program_t *program)
{
    _map_entry(program, 0)[4] = 1; // the program has no array
}

static void _map_key_past_the_strings(bytecode::program_t *program)
{
    _map_bytes(program)[8] = 4; // the second key's word: past the three strings
}

static void _map_key_naming_the_empty_string(bytecode::program_t *program)
{
    _map_bytes(program)[8] = 3; // the empty string's index plus 1, whose one form is 0 (rule 1, 06-2b)
}

static void _map_of_two_equal_keys(bytecode::program_t *program)
{
    _map_bytes(program)[8] = 1; // "ab" again: the check-only verifier finds it as the loader would (R22)
}

static void _constant_naming_a_map_past_the_maps(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::memory_bytes)[0] = 2; // map 1, which is none
}

static void _map_record_of_three_fields(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::records)[bytecode::_RECORD_WORDS * 2 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::map); // the payload { int32 }
}

static void _map_record_of_a_float_key(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[_section<uint32_t>(program, bytecode::_section_t::records)[bytecode::_RECORD_WORDS * 1]] = static_cast<uint32_t>(type_t::float64);
}

// The lookup's map record made the string's.
static void _map_row_of_no_map(bytecode::program_t *program)
{
    _code(program, 0)[15] = 0u << 8;
}

// `map_value_at`'s type made int64, the map's value an int32.
static void _map_value_at_of_another_type(bytecode::program_t *program)
{
    _code(program, 0)[36] = static_cast<uint32_t>(type_t::int64) | 1u << 8;
}

// The lookup's `?int32` made s2, a []string.
static void _map_lookup_into_no_optional(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[14], 1, 2);
}

// The insert's key made s4, the `?int32`, the key a string.
static void _map_key_of_another_record(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[20], 2, 4);
}

// The insert's value, an int32's register, made s1's reference.
static void _map_value_by_a_reference(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[20], 3, 1);
}

// `keys` into s3, a []int32, the keys strings.
static void _map_keys_into_another_array(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[26], 1, 3);
}

static const _rule_case_t MAP_CASES[] = {
    {"a map's length past 2^31 - 1", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_too_long},
    {"a map's length 2^31 - 1, past its bytes", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_longest_past_its_bytes},
    {"a map's size not its keys' and values'", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_size_not_its_parts},
    {"a map after a gap", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_after_a_gap},
    {"a map of no map's record", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_of_no_map},
    {"a map made after more arrays than there are", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_after_more_arrays_than_there_are},
    {"a map's key past the strings", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_key_past_the_strings},
    {"a map's key naming the empty string", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_key_naming_the_empty_string},
    {"a map of two equal keys", bytecode::rule_t::map_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_of_two_equal_keys},
    {"a constant naming a map past the maps", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_naming_a_map_past_the_maps},
    {"a map's record of one field", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_record_of_three_fields},
    {"a map's record of a float key", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _map_record_of_a_float_key},
    {"a map row naming no map's record", bytecode::rule_t::record_index, 0, 14, false, _map_row_of_no_map},
    {"a map's value read as another type", bytecode::rule_t::built_in, 0, 35, false, _map_value_at_of_another_type},
    {"a lookup into no optional of the value", bytecode::rule_t::reference_record, 0, 14, false, _map_lookup_into_no_optional},
    {"a map's key of another record", bytecode::rule_t::reference_record, 0, 20, false, _map_key_of_another_record},
    {"a map's scalar value by a reference", bytecode::rule_t::reference_read, 0, 20, false, _map_value_by_a_reference},
    {"a map's keys into an array of another element", bytecode::rule_t::reference_record, 0, 26, false, _map_keys_into_another_array},
};

// The host base's (HOST_MEMORY, plans/007-boundary 01), each breaking a declared layout, a type or a constant of the
// host's alone. The layouts' words: spot's 0 to 3, particle's 4 to 14, holder's 15 to 18.
static uint32_t *_layout_words(bytecode::program_t *program)
{
    return _section<uint32_t>(program, bytecode::_section_t::record_layouts);
}

static uint32_t *_host_types(bytecode::program_t *program)
{
    return _section<uint32_t>(program, bytecode::_section_t::host_types);
}

static uint32_t *_host_constant(bytecode::program_t *program, uint32_t index)
{
    return _section<uint32_t>(program, bytecode::_section_t::host_constants) + bytecode::_HOST_CONSTANT_WORDS * index;
}

static uint8_t *_host_name(bytecode::program_t *program, uint32_t index)
{
    return _section<uint8_t>(program, bytecode::_section_t::host_names) + _host_constant(program, index)[0];
}

static void _a_declared_layout_after_a_gap(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 7 + 3] += 1;
}

static void _a_declared_layout_of_no_struct(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 8 + 3] = 0;
}

static void _a_declared_size_of_none(bytecode::program_t *program)
{
    _layout_words(program)[0] = 0;
}

static void _a_declared_size_not_its_alignments(bytecode::program_t *program)
{
    _layout_words(program)[0] = 18;
}

static void _a_declared_alignment_of_none(bytecode::program_t *program)
{
    _layout_words(program)[1] = 0;
}

static void _a_declared_alignment_of_twelve(bytecode::program_t *program)
{
    _layout_words(program)[0] = 24;
    _layout_words(program)[1] = 12;
}

static void _a_declared_alignment_past_the_most(bytecode::program_t *program)
{
    _layout_words(program)[5] = 32;
}

static void _a_declared_alignment_below_a_fields(bytecode::program_t *program)
{
    _layout_words(program)[16] = 4;
}

static void _a_declared_field_over_another(bytecode::program_t *program)
{
    _layout_words(program)[7] = 8;
}

static void _a_declared_field_before_the_last(bytecode::program_t *program)
{
    _layout_words(program)[2] = 12;
    _layout_words(program)[3] = 0;
}

static void _a_declared_field_past_the_size(bytecode::program_t *program)
{
    _layout_words(program)[3] = 16;
}

static void _a_declared_field_past_every_size(bytecode::program_t *program)
{
    _layout_words(program)[3] = 0xFFFFFFFCu;
}

static void _a_declared_field_misaligned(bytecode::program_t *program)
{
    _layout_words(program)[3] = 10;
}

static void _a_declared_size_past_the_most(bytecode::program_t *program)
{
    _layout_words(program)[0] = 0x80000000u;
}

static void _a_declared_payload(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 2 + 3] = 0; // the payload takes spot's words, three of the four
    _record_words(program)[bytecode::_RECORD_WORDS * 3 + 3] = 1;
}

static void _a_host_type_past_the_forms(bytecode::program_t *program)
{
    _host_types(program)[4] = 13;
}

static void _a_host_type_before_the_last(bytecode::program_t *program)
{
    _host_types(program)[1] = 9;
    _host_types(program)[2] = 4;
}

static void _a_host_type_twice(bytecode::program_t *program)
{
    _host_types(program)[1] = 3;
}

static void _a_host_type_of_a_scalar(bytecode::program_t *program)
{
    _host_types(program)[0] = 2;
}

static void _a_host_constant_after_a_gap(bytecode::program_t *program)
{
    _host_constant(program, 1)[0] += 1;
}

static void _a_host_constant_unnamed(bytecode::program_t *program)
{
    _host_constant(program, 5)[1] = 0;
}

static void _a_host_constant_past_the_names(bytecode::program_t *program)
{
    _host_constant(program, 5)[1] += 1;
}

static void _names_past_the_host_constants(bytecode::program_t *program)
{
    _host_constant(program, 5)[1] -= 1;
}

static void _a_host_constant_not_in_utf8(bytecode::program_t *program)
{
    _host_name(program, 5)[5] = 0xFF;
}

static void _host_constants_out_of_order(bytecode::program_t *program)
{
    _host_name(program, 4)[5] = 'A';
}

static void _a_host_constant_of_a_form_past_the_forms(bytecode::program_t *program)
{
    _host_constant(program, 0)[2] = 13;
}

static void _a_host_constant_of_a_handle(bytecode::program_t *program)
{
    _host_constant(program, 0)[2] = 4;
}

static void _a_host_constant_not_canonical(bytecode::program_t *program)
{
    _host_constant(program, 0)[4] = 1;
}

static void _a_host_constant_of_no_case(bytecode::program_t *program)
{
    _host_constant(program, 5)[3] = 3;
}

static void _a_host_constant_of_no_string(bytecode::program_t *program)
{
    _host_constant(program, 1)[3] = 2;
}

static void _a_host_constant_of_no_constant(bytecode::program_t *program)
{
    _host_constant(program, 2)[3] = 5;
}

static void _a_host_constant_of_another_record(bytecode::program_t *program)
{
    _host_constant(program, 2)[3] = 1;
}

static void _a_host_constant_wide(bytecode::program_t *program)
{
    _host_constant(program, 2)[4] = 1;
}

// The handle's format given a width, then a letter, which only a number's form takes.
static void _a_handle_of_a_width(bytecode::program_t *program)
{
    _section<bytecode::text_format_t>(program, bytecode::_section_t::text_formats)[3].fields = 5;
}

static void _a_handle_in_hexadecimal(bytecode::program_t *program)
{
    _section<bytecode::text_format_t>(program, bytecode::_section_t::text_formats)[3].flags = static_cast<uint32_t>(core::specifier_letter_t::hexadecimal) << bytecode::TEXT_LETTER_SHIFT;
}

static void _a_handle_of_a_float(bytecode::program_t *program)
{
    _section<bytecode::text_form_t>(program, bytecode::_section_t::text_forms)[4].operand = static_cast<uint32_t>(type_t::float64);
}

static void _a_handle_of_a_case(bytecode::program_t *program)
{
    _section<bytecode::text_form_t>(program, bytecode::_section_t::text_forms)[4].child_count = 1;
}

static const _rule_case_t HOST_CASES[] = {
    {"a handle's text of a width", bytecode::rule_t::text_format, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_handle_of_a_width},
    {"a handle's text in hexadecimal", bytecode::rule_t::text_format, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_handle_in_hexadecimal},
    {"a handle's form over a float", bytecode::rule_t::text_form_operand, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_handle_of_a_float},
    {"a handle's form with a case", bytecode::rule_t::text_form_children, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_handle_of_a_case},
    {"a declared layout after a gap", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_layout_after_a_gap},
    {"a declared layout no struct has", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_layout_of_no_struct},
    {"a declared size of 0", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_size_of_none},
    {"a declared size no multiple of its alignment", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_size_not_its_alignments},
    {"a declared alignment of 0", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_alignment_of_none},
    {"a declared alignment of 12", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_alignment_of_twelve},
    {"a declared alignment of 32", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_alignment_past_the_most},
    {"a declared alignment below a field's", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_alignment_below_a_fields},
    {"a declared field over the one before it", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_field_over_another},
    {"a declared field before the one before it", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_field_before_the_last},
    {"a declared field past the size", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_field_past_the_size},
    {"a declared field whose end wraps", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_field_past_every_size},
    {"a declared field misaligned", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_field_misaligned},
    {"a declared size of 2^31", bytecode::rule_t::record_size, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_size_past_the_most},
    {"a payload of a declared layout", bytecode::rule_t::record_case, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_declared_payload},
    {"a type of the host's past the forms", bytecode::rule_t::host_type, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_type_past_the_forms},
    {"a type of the host's before the one before it", bytecode::rule_t::host_type, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_type_before_the_last},
    {"a type of the host's twice", bytecode::rule_t::host_type, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_type_twice},
    {"a scalar as a type of the host's", bytecode::rule_t::host_type, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_type_of_a_scalar},
    {"a constant's name after a gap", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_after_a_gap},
    {"a constant of no name", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_unnamed},
    {"a constant's name past the names", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_past_the_names},
    {"a name's byte nothing has", bytecode::rule_t::host_trap, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _names_past_the_host_constants},
    {"a constant's name that is not UTF-8", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_not_in_utf8},
    {"a constant's name before the one before it", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _host_constants_out_of_order},
    {"a constant of a form past the forms", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_a_form_past_the_forms},
    {"a constant of a handle's type", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_a_handle},
    {"a constant's bits not canonical", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_not_canonical},
    {"a constant of no case of its enum", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_no_case},
    {"a constant past the strings", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_no_string},
    {"a constant past the struct constants", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_no_constant},
    {"a constant of another record's", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_of_another_record},
    {"a constant's index past 32 bits", bytecode::rule_t::host_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_constant_wide},
};

// The base that calls its host's functions (HOST_CALL_MEMORY, plans/007-boundary 02), each breaking what no builder can
// write of them, a name or a run that stands elsewhere, or a call; what one can is host_tests.cpp's. Its functions:
// `touch` of `test.object`'s 0, `give` 1, `lend` 2, `map` 3 and `sum` 4; its traps: `lost` and `refused`.
constexpr uint32_t HOST_CALL_AT = 4; // the first call's offset in the code, after two rows of two words

static uint32_t *_host_function(bytecode::program_t *program, uint32_t index)
{
    return _section<uint32_t>(program, bytecode::_section_t::host_functions) + bytecode::_HOST_FUNCTION_WORDS * index;
}

static uint8_t *_host_function_name(bytecode::program_t *program, uint32_t index)
{
    return _section<uint8_t>(program, bytecode::_section_t::host_names) + _host_function(program, index)[0];
}

static void _a_host_function_after_a_gap(bytecode::program_t *program)
{
    _host_function(program, 1)[0] += 1;
}

static void _a_host_function_of_no_module(bytecode::program_t *program)
{
    _host_function_name(program, 4)[4] = '_'; // where its dot stood
}

static void _a_host_functions_forms_after_a_gap(bytecode::program_t *program)
{
    _host_function(program, 1)[6] += 1;
}

static void _a_host_functions_traps_after_a_gap(bytecode::program_t *program)
{
    _host_function(program, 2)[7] += 1;
}

static void _a_host_trap_after_a_gap(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::host_traps)[bytecode::_HOST_TRAP_WORDS] += 1;
}

static void _a_name_past_the_host_traps(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::host_traps)[bytecode::_HOST_TRAP_WORDS + 2] -= 1;
}

static void _a_call_past_the_host_functions(bytecode::program_t *program)
{
    _code(program, 0)[HOST_CALL_AT + 1] = 5;
}

static const _rule_case_t HOST_CALL_CASES[] = {
    {"a host function's name after a gap", bytecode::rule_t::host_function, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_function_after_a_gap},
    {"a host function's module with no dot after it", bytecode::rule_t::host_function, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_function_of_no_module},
    {"a host function's forms after a gap", bytecode::rule_t::host_function_form, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_functions_forms_after_a_gap},
    {"a host function's traps after a gap", bytecode::rule_t::host_trap, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_functions_traps_after_a_gap},
    {"a host's trap's name after a gap", bytecode::rule_t::host_trap, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_host_trap_after_a_gap},
    {"a name's byte past the traps", bytecode::rule_t::host_trap, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _a_name_past_the_host_traps},
    {"a call of a function past the host's", bytecode::rule_t::host_callee, 0, HOST_CALL_AT, false, _a_call_past_the_host_functions},
};

// The fixed base's (FIXED_MEMORY, 005/06-2b), each breaking one rule of a fixed array's record or row alone.
static void _fixed_record_of_two_fields(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::fixed); // the point, fixed
}

static void _length_on_a_struct(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 3] = 4;
}

static void _fixed_load_naming_a_struct(bytecode::program_t *program)
{
    _code(program, 0)[11] = static_cast<uint32_t>(type_t::int32) | 1u << 8;
}

static void _fixed_load_of_another_type(bytecode::program_t *program)
{
    _code(program, 0)[11] = static_cast<uint32_t>(type_t::int64) | 0u << 8;
}

static void _fixed_store_naming_records(bytecode::program_t *program)
{
    _code(program, 0)[9] = static_cast<uint32_t>(type_t::int32) | 2u << 8; // the `[3]point`, whose element is no int32
}

static void _record_fill_of_scalars(bytecode::program_t *program)
{
    _code(program, 0)[23] = 0u << 8; // the `[4]int32`, whose element is no record
}

static void _record_load_into_another_slot(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[32], 1, 0); // s0, a `[4]int32`, as the point's slot
}

static void _offset_past_the_fixed_array(bytecode::program_t *program)
{
    _code(program, 0)[41] = 16; // s0's fifth int32, past its four
}

static void _reference_inside_an_element(bytecode::program_t *program)
{
    _code(program, 0)[43] = 4; // inside s2[0], at its y, a scalar
}

static void _fill_of_another_type(bytecode::program_t *program)
{
    _code(program, 0)[39] = static_cast<uint32_t>(type_t::int64) | 0u << 8;
}

// The slice's record made the point's, no fixed array (AQ184).
static void _slice_naming_a_struct(bytecode::program_t *program)
{
    _code(program, 0)[53] = 21u | 1u << 8;
}

// The slice made into s0, a `[4]int32`, no array.
static void _slice_into_no_array(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[52], 1, 0);
}

static const _rule_case_t FIXED_CASES[] = {
    {"a fixed record of two fields", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _fixed_record_of_two_fields},
    {"a length on a struct's record, a declared layout past the section", bytecode::rule_t::record_layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _length_on_a_struct},
    {"a fixed load naming a struct's record", bytecode::rule_t::reference_record, 0, 10, false, _fixed_load_naming_a_struct},
    {"a fixed load of another element type", bytecode::rule_t::reference_record, 0, 10, false, _fixed_load_of_another_type},
    {"a fixed store naming an array of records", bytecode::rule_t::reference_record, 0, 8, false, _fixed_store_naming_records},
    {"a record fill of an array of scalars", bytecode::rule_t::reference_record, 0, 22, false, _record_fill_of_scalars},
    {"a record load into a slot of another record", bytecode::rule_t::reference_record, 0, 32, false, _record_load_into_another_slot},
    {"a constant offset past the fixed array", bytecode::rule_t::reference_record, 0, 40, false, _offset_past_the_fixed_array},
    {"a reference inside an element", bytecode::rule_t::field_offset, 0, 42, false, _reference_inside_an_element},
    {"a fill of another element type", bytecode::rule_t::reference_record, 0, 38, false, _fill_of_another_type},
    {"a slice naming a struct's record", bytecode::rule_t::reference_record, 0, 52, false, _slice_naming_a_struct},
    {"a slice into no array", bytecode::rule_t::reference_record, 0, 52, false, _slice_into_no_array},
};

// ---- the methods base's patches (005/06-2c) -------------------------------------------------------------------------

// A methods row's case: its row found by opcode, the `nth` of them in the code (METHOD_FUNCTIONS), its words patched to
// break one rule; the rejection named at that row.
struct _method_case_t
{
    const char *name;
    bytecode::rule_t rule;
    opcode_t opcode;
    uint32_t nth;
    void (*patch)(uint32_t *words);
};

// The methods program's array_calls, in order: remove 0, swap 1, contains 2, index_of 3, reversed 4, sort 5, last 6,
// remove_record 7, clear 8.
static void _method_past_the_table(uint32_t *words)
{
    _set_byte(&words[1], 0, bytecode::ARRAY_METHOD_COUNT);
}

static void _last_naming_a_struct(uint32_t *words)
{
    words[1] = static_cast<uint32_t>(bytecode::array_method_t::last) | 1u << 8; // the point, no optional
}

static void _remove_of_another_type(uint32_t *words)
{
    _set_byte(&words[1], 2, static_cast<uint32_t>(type_t::int64));
}

static void _sort_with_a_third(uint32_t *words)
{
    _set_byte(&words[1], 1, 3);
}

static void _insert_of_another_type_value(uint32_t *words)
{
    _set_byte(&words[0], 2, 12); // the int64 index into the []int32
}

static void _insert_naming_another_type(uint32_t *words)
{
    _set_byte(&words[1], 1, static_cast<uint32_t>(type_t::int64));
}

static void _record_insert_naming_another_record(uint32_t *words)
{
    words[1] = (words[1] & 0xFFu) | 0u << 8; // the []int32's record, not the point's
}

static void _reserve_of_another_flag(uint32_t *words)
{
    words[1] |= 2u;
}

static void _reversed_into_another_array(uint32_t *words)
{
    _set_byte(&words[0], 1, 1); // s1, a []point, for the []int32's copy
}

static void _index_into_another_optional(uint32_t *words)
{
    _set_byte(&words[0], 1, 5); // s5, a ?point, for the ?int32
}

static void _fixed_method_naming_a_struct(uint32_t *words)
{
    words[1] = (words[1] & 0xFFu) | 1u << 8;
}

static void _fixed_swap_by_a_reference(uint32_t *words)
{
    _set_byte(&words[0], 2, 6); // r6, the fixed array's own reference
}

static void _record_remove_into_another_slot(uint32_t *words)
{
    _set_byte(&words[0], 1, 4); // s4, a ?int32, for the point
}

static void _contains_of_another_type(uint32_t *words)
{
    _set_byte(&words[1], 1, 12); // an int64 sought in the []int32
}

static const _method_case_t METHOD_CASES[] = {
    {"a method past the table", bytecode::rule_t::built_in, opcode_t::array_call, 0, _method_past_the_table},
    {"`last` naming a struct's record", bytecode::rule_t::reference_record, opcode_t::array_call, 6, _last_naming_a_struct},
    {"a scalar `remove` of another type", bytecode::rule_t::reference_record, opcode_t::array_call, 0, _remove_of_another_type},
    {"`sort` with a third register", bytecode::rule_t::built_in, opcode_t::array_call, 5, _sort_with_a_third},
    {"an `insert` of another type's value", bytecode::rule_t::operand_type, opcode_t::array_insert, 0, _insert_of_another_type_value},
    {"an `insert` naming another type", bytecode::rule_t::reference_record, opcode_t::array_insert, 0, _insert_naming_another_type},
    {"a record `insert` naming another record", bytecode::rule_t::reference_record, opcode_t::array_insert_record, 0, _record_insert_naming_another_record},
    {"a `reserve` of another flag", bytecode::rule_t::built_in, opcode_t::array_reserve, 0, _reserve_of_another_flag},
    {"`reversed` into another array", bytecode::rule_t::reference_record, opcode_t::array_call, 4, _reversed_into_another_array},
    {"`index_of` into another optional", bytecode::rule_t::reference_record, opcode_t::array_call, 3, _index_into_another_optional},
    {"a fixed method naming a struct's record", bytecode::rule_t::reference_record, opcode_t::fixed_contains, 0, _fixed_method_naming_a_struct},
    {"a fixed `swap` by a reference", bytecode::rule_t::reference_read, opcode_t::fixed_swap, 0, _fixed_swap_by_a_reference},
    {"a record `remove` into another slot", bytecode::rule_t::reference_record, opcode_t::array_call, 7, _record_remove_into_another_slot},
    {"`contains` of another type's value", bytecode::rule_t::operand_type, opcode_t::array_call, 2, _contains_of_another_type},
};

// The word offset of the `nth` row of `opcode` in function 0's code, or NO_OFFSET.
static uint32_t _row_offset(bytecode::program_t *program, opcode_t opcode, uint32_t nth)
{
    const uint32_t *code = _code(program, 0);
    uint32_t count = _record(program, 0)->code_count;
    uint32_t seen = 0;
    for (uint32_t at = 0; at < count;)
    {
        bytecode::instruction_t instruction = {};
        uint32_t words = 0;
        if (!bytecode::decode(code, count, at, &instruction, &words))
        {
            return bytecode::NO_OFFSET;
        }
        if (instruction.opcode == opcode && seen++ == nth)
        {
            return at;
        }
        at += words;
    }
    return bytecode::NO_OFFSET;
}

static const _rule_case_t STRING_CASES[] = {
    {"a string's count not the program's", bytecode::rule_t::string_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _string_counted_once},
    {"a string's bytes not UTF-8", bytecode::rule_t::string_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _string_not_utf8},
    {"a string's capacity past its length", bytecode::rule_t::string_pool, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _string_capacity_past_its_length},
    {"a constant's string past the strings", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_string_past_the_strings},
    {"a constant's string naming the empty one", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_string_naming_the_empty_one},
    {"a string's record with fields", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _string_record_with_fields},
    {"counted slots outside the run", bytecode::rule_t::record_counted, 0, bytecode::NO_OFFSET, false, _counted_slots_outside_the_run},
    {"a comparison of no condition", bytecode::rule_t::string_condition, 0, 34, false, _comparison_of_no_condition},
    {"a string's word loaded as a uint64", bytecode::rule_t::memory_access, 0, 41, false, _string_word_loaded},
    {"a string's word loaded through a reference", bytecode::rule_t::reference_record, 0, 41, false, _string_word_loaded_through},
    {"a scalar stored into a string's word", bytecode::rule_t::memory_access, 0, 41, false, _scalar_stored_into_a_string},
    {"a string's length of a struct", bytecode::rule_t::reference_record, 0, 19, false, _length_of_a_struct},
    {"a byte at an int64 offset", bytecode::rule_t::operand_type, 0, 26, false, _byte_at_an_int64},
    {"a move from a read-only string", bytecode::rule_t::reference_mutable, 1, 2, false, _move_from_a_read_only_string},
    {"a constant read in place past the constants", bytecode::rule_t::record_index, 0, 8, false, _place_past_the_constants},
};

// ---- the text program's rules (plans/005-data 05 R25, R27) ----------------------------------------------------------

// Form 0, int32's scalar, of kind TEXT_KIND_COUNT, past every kind.
static void _form_of_no_kind(bytecode::program_t *program)
{
    _section<bytecode::text_form_t>(program, bytecode::_section_t::text_forms)[0].kind = static_cast<bytecode::text_kind_t>(bytecode::TEXT_KIND_COUNT);
}

// `point`'s first byte made 0xFF, which is no UTF-8.
static void _form_name_not_utf8(bytecode::program_t *program)
{
    _section<char>(program, bytecode::_section_t::text_names)[0] = static_cast<char>(0xFF);
}

// Form 0's operand `address`, no scalar.
static void _scalar_form_of_an_address(bytecode::program_t *program)
{
    _section<bytecode::text_form_t>(program, bytecode::_section_t::text_forms)[0].operand = static_cast<uint32_t>(type_t::address);
}

// `point`'s form with one child, its record two fields.
static void _struct_form_missing_a_field(bytecode::program_t *program)
{
    _section<bytecode::text_form_t>(program, bytecode::_section_t::text_forms)[2].child_count = 1;
}

// `point`'s `x` of the string's form, its field an int32.
static void _field_form_of_another_type(bytecode::program_t *program)
{
    _section<bytecode::text_child_t>(program, bytecode::_section_t::text_children)[0].form = 1;
}

// Format 3, int32's `05x`, with a precision of 2 too.
static void _precision_on_an_integer(bytecode::program_t *program)
{
    bytecode::text_format_t &format = _section<bytecode::text_format_t>(program, bytecode::_section_t::text_formats)[3];
    format.flags |= bytecode::TEXT_PRECISION;
    format.fields |= 2u << 16;
}

// Format 6, the vec2's, with a precision of 2 (005/08 R14: E1003 in the checker, a format no vector suits).
static void _precision_on_a_vector(bytecode::program_t *program)
{
    bytecode::text_format_t &format = _section<bytecode::text_format_t>(program, bytecode::_section_t::text_formats)[6];
    format.flags |= bytecode::TEXT_PRECISION;
    format.fields |= 2u << 16;
}

// main's first `string_call` names a built-in past the table's.
static void _call_of_no_built_in(bytecode::program_t *program)
{
    _code(program, 0)[21] = bytecode::BUILT_IN_COUNT;
}

// main's first `string_call` made `trim` with a stray bit above its byte, which `trim` does not read.
static void _trim_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[21] = static_cast<uint32_t>(bytecode::built_in_t::trim) | 1u << 8;
}

// main's first `string_call` made `contains` of r1 and r2, with a stray bit above its third register.
static void _search_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[21] = static_cast<uint32_t>(bytecode::built_in_t::contains) | 2u << 8 | 1u << 16;
}

// main's first `string_call` names format 7, past the seven.
static void _write_of_no_format(bytecode::program_t *program)
{
    _code(program, 0)[21] = static_cast<uint32_t>(bytecode::built_in_t::text) | 7u << 8;
}

// main's first `string_call` writes s3, a shape, by point's format.
static void _write_of_another_record(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[20], 2, 3);
}

// main's `string_call` of r7's float64 by format 3, an int32's: bits no int32 holds (R2's sets, not names).
static void _write_of_another_scalar(bytecode::program_t *program)
{
    _code(program, 0)[37] = static_cast<uint32_t>(bytecode::built_in_t::text) | 3u << 8;
}

// The bytecode suite's vector program (programs.cpp, VECTOR_MEMORY): `vector_add r0, r1, r2` at word 16, its second
// word, c, n, clamp's `d` or a swizzle's lanes and their count, at 17 (005/08 R23); r3 an int32, r4 the address of a
// struct of no fields.
static void _vector_count_past_four(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[17], 1, 5);
}

static void _vector_count_of_one(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[17], 1, 1);
}

static void _vector_d_where_no_clamp(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[17], 2, 3);
}

static void _vector_lanes_counted_where_no_swizzle(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[17], 3, 2);
}

// The row made a swizzle of r0's lanes x, y and z with `b` the register given (AQ276: its other address's record was
// read before that address was held to a reference).
static void _vector_swizzle_of(bytecode::program_t *program, opcode_t opcode, uint32_t other)
{
    _set_row(&_code(program, 0)[16], opcode);
    _set_byte(&_code(program, 0)[16], 2, other);
    _code(program, 0)[17] = 0x24u << 16 | 3u << 24;
}

static void _vector_swizzle_read_of_an_int32(bytecode::program_t *program)
{
    _vector_swizzle_of(program, opcode_t::swizzle_read, 3);
}

static void _vector_swizzle_write_of_an_int32(bytecode::program_t *program)
{
    _vector_swizzle_of(program, opcode_t::swizzle_write, 3);
}

static void _vector_swizzle_read_of_no_fields(bytecode::program_t *program)
{
    _vector_swizzle_of(program, opcode_t::swizzle_read, 4);
}

static void _vector_swizzle_write_of_no_fields(bytecode::program_t *program)
{
    _vector_swizzle_of(program, opcode_t::swizzle_write, 4);
}

// Its twin: a swizzle of r0's lanes read into r1, accepted.
static void _vector_swizzle_read_of_a_vector(bytecode::program_t *program)
{
    _vector_swizzle_of(program, opcode_t::swizzle_read, 1);
}

// s2's zeroing at 12 made a program constant's address in r2 (R23: a constant splat read in place), so the row reads it
// as its `c`: accepted.
static void _vector_cell_read(bytecode::program_t *program)
{
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode({.opcode = opcode_t::constant_address, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, encoded));
    _code(program, 0)[12] = encoded[0];
    _code(program, 0)[13] = encoded[1];
}

// And the row's destination made that address: a write into a program constant.
static void _vector_cell_written(bytecode::program_t *program)
{
    _vector_cell_read(program);
    _set_byte(&_code(program, 0)[16], 1, 2);
}

// 08-2's rules. The row's count 9, a matrix's component-wise count, over its vec3s: their records' components are 3.
static void _vector_count_of_nine(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[17], 1, 9);
}

// The row made `vector_multiply`, which no matrix takes, of count 9: its encoding's.
static void _vector_count_of_nine_where_no_matrix(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::vector_multiply);
    _set_byte(&_code(program, 0)[17], 1, 9);
}

// The row made a quaternion's product of count 3, whose count its opcode fixes at 4.
static void _product_of_count_three(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::quaternion_multiply);
}

// The same of count 4 over the row's vec3s: its records are no `quat`s.
static void _product_of_vectors(bytecode::program_t *program)
{
    _product_of_count_three(program);
    _set_byte(&_code(program, 0)[17], 1, 4);
}

// The row made a matrix's resize, which takes no `c`, its `c` kept.
static void _resize_with_a_c(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::matrix_resize);
}

// The vec3's record made a `quat` of three float32s, and a matrix of three float32s, not columns.
static void _quaternion_of_three(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 0 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::quaternion);
}

static void _matrix_of_scalars(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 0 + 2] = static_cast<uint32_t>(bytecode::record_kind_t::matrix);
}

// 21's `vector_math` (005/09 R17): its function past the routine's, which is `math_code`; or `floor`, which takes one
// source, with the base row's `c` kept, which is `vector_row`.
static void _vector_math_past_its_functions(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::vector_math);
    _set_byte(&_code(program, 0)[17], 3, core::MATH_FUNCTION_COUNT);
}

static void _vector_math_of_one_with_a_c(bytecode::program_t *program)
{
    _set_row(&_code(program, 0)[16], opcode_t::vector_math);
    _set_byte(&_code(program, 0)[17], 3, static_cast<uint32_t>(core::math_function_t::floor));
}

// 21's matrix rows (005/09-4, R26), each made from the base's vec3 row at 16, its `c` zeroed: a `matrix_math` whose
// function is past the routine's, or a `matrix_determinant` whose function is no determinant, `math_code`; a
// `matrix_math` whose n is not its function's (translation's 16 given 3), `vector_row`; a `transpose3` over the vec3s,
// n 9 as it takes, whose records are no `mat3`s, `reference_record`.
static void _matrix_row(bytecode::program_t *program, opcode_t opcode, core::matrix_function_t function, uint32_t count)
{
    _set_row(&_code(program, 0)[16], opcode);
    _set_byte(&_code(program, 0)[16], 2, 0);
    _code(program, 0)[17] = count << 8 | static_cast<uint32_t>(function) << 24;
}

static void _matrix_math_past_its_functions(bytecode::program_t *program)
{
    _matrix_row(program, opcode_t::matrix_math, core::matrix_function_t::transpose3, 9);
    _set_byte(&_code(program, 0)[17], 3, core::MATRIX_FUNCTION_COUNT);
}

static void _matrix_determinant_of_no_determinant(bytecode::program_t *program)
{
    _matrix_row(program, opcode_t::matrix_determinant, core::matrix_function_t::transpose3, 9);
}

static void _matrix_math_of_another_count(bytecode::program_t *program)
{
    _matrix_row(program, opcode_t::matrix_math, core::matrix_function_t::translation, 3);
}

static void _matrix_math_over_vectors(bytecode::program_t *program)
{
    _matrix_row(program, opcode_t::matrix_math, core::matrix_function_t::transpose3, 9);
}

// AQ306: the slot walk reads a vector row's sources by vector_source_registers. The base's s2 left unwritten (its
// `zero` at 12 made s1's again); then a `mix` of s1, s1 and s2 reads s2 as its third source, `d`; and a `vector_dot`
// into r2, which held s2's reference, is no write of s2, so the load through r4 (made s2's) reads it unwritten.
static void _s2_unwritten(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[12], 1, 1);
}

static void _vector_mix_of_an_unwritten_third(bytecode::program_t *program)
{
    _s2_unwritten(program);
    _set_row(&_code(program, 0)[16], opcode_t::vector_math);
    _set_byte(&_code(program, 0)[16], 2, 1);
    _code(program, 0)[17] = 1u | 3u << 8 | 2u << 16 | static_cast<uint32_t>(core::math_function_t::mix) << 24;
}

static void _vector_dot_over_a_reference(bytecode::program_t *program)
{
    _s2_unwritten(program);
    _code(program, 0)[7] = 32;
    _set_row(&_code(program, 0)[16], opcode_t::vector_dot);
    _set_byte(&_code(program, 0)[16], 1, 2);
    _set_byte(&_code(program, 0)[16], 2, 0);
    _code(program, 0)[17] = 1u | 3u << 8;
    _set_byte(&_code(program, 0)[18], 2, 4);
}

static const _rule_case_t VECTOR_CASES[] = {
    {"a mix's third source unwritten (AQ306)", bytecode::rule_t::slot_unwritten, 0, 16, false, _vector_mix_of_an_unwritten_third},
    {"a vector_dot's `a` no destination (AQ306)", bytecode::rule_t::slot_unwritten, 0, 18, false, _vector_dot_over_a_reference},
    {"a vector_math's function past the routine's (005/09)", bytecode::rule_t::math_code, 0, 16, false, _vector_math_past_its_functions},
    {"a vector_math of one source with a c (005/09)", bytecode::rule_t::vector_row, 0, 16, false, _vector_math_of_one_with_a_c},
    {"a matrix_math's function past the routine's (005/09-4)", bytecode::rule_t::math_code, 0, 16, false, _matrix_math_past_its_functions},
    {"a matrix_determinant of no determinant (005/09-4)", bytecode::rule_t::math_code, 0, 16, false, _matrix_determinant_of_no_determinant},
    {"a matrix_math's count not its function's (005/09-4)", bytecode::rule_t::vector_row, 0, 16, false, _matrix_math_of_another_count},
    {"a matrix_math's transpose over vec3s (005/09-4)", bytecode::rule_t::reference_record, 0, 16, false, _matrix_math_over_vectors},
    {"a vector row's count past 4", bytecode::rule_t::vector_row, 0, 16, false, _vector_count_past_four},
    {"a vector row's count of 1", bytecode::rule_t::vector_row, 0, 16, false, _vector_count_of_one},
    {"a vector row's d where it is no clamp", bytecode::rule_t::vector_row, 0, 16, false, _vector_d_where_no_clamp},
    {"a vector row's lanes counted where it is no swizzle", bytecode::rule_t::vector_row, 0, 16, false, _vector_lanes_counted_where_no_swizzle},
    {"a swizzle read's other address an int32 (AQ276)", bytecode::rule_t::reference_read, 0, 16, false, _vector_swizzle_read_of_an_int32},
    {"a swizzle write's other address an int32 (AQ276)", bytecode::rule_t::reference_read, 0, 16, false, _vector_swizzle_write_of_an_int32},
    {"a swizzle read's other address a struct of no fields (AQ276)", bytecode::rule_t::reference_record, 0, 16, false, _vector_swizzle_read_of_no_fields},
    {"a swizzle write's other address a struct of no fields (AQ276)", bytecode::rule_t::reference_record, 0, 16, false, _vector_swizzle_write_of_no_fields},
    {"a vector row's destination a program constant's (R23)", bytecode::rule_t::reference_read, 0, 16, false, _vector_cell_written},
    {"a vector row's count 9 over vec3s (08-2)", bytecode::rule_t::reference_record, 0, 16, false, _vector_count_of_nine},
    {"a count of 9 on a row no matrix takes (08-2)", bytecode::rule_t::vector_row, 0, 16, false, _vector_count_of_nine_where_no_matrix},
    {"a quaternion's product of count 3 (08-2)", bytecode::rule_t::vector_row, 0, 16, false, _product_of_count_three},
    {"a quaternion's product over vec3s (08-2)", bytecode::rule_t::reference_record, 0, 16, false, _product_of_vectors},
    {"a matrix's resize with a c (08-2)", bytecode::rule_t::vector_row, 0, 16, false, _resize_with_a_c},
    {"a quat record of three components (08-2)", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _quaternion_of_three},
    {"a matrix record of scalars (08-2)", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _matrix_of_scalars},
};

// AQ325: `_check_matrix_reads`' every rejection on the matrix program (programs.cpp, MATRIX_MEMORY), its
// `quat_axis_angle` row at word 14: a determinant's code in `matrix_math`, `math_code`; the destination a program
// constant's (s2's zeroing at 10 made constant 0's address, the row's `a` r2; a `vec3`'s, since a `quat` constant has
// no place to read, so the destination's mutability is held before its record), `reference_read`; a source no
// reference (b r3, the float), `reference_read`; the scalar a reference (d r2), `operand_type`; `c` nonzero where the
// function takes none, `vector_row`; `d` nonzero where it takes none (`conjugate` of s2), `vector_row`.
static void _matrix_code(bytecode::program_t *program, core::matrix_function_t function)
{
    _set_byte(&_code(program, 0)[15], 3, static_cast<uint32_t>(function));
}

static void _matrix_determinant_in_matrix_math(bytecode::program_t *program)
{
    _matrix_code(program, core::matrix_function_t::determinant3);
}

static void _matrix_into_a_constant(bytecode::program_t *program)
{
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode({.opcode = opcode_t::constant_address, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, encoded));
    _code(program, 0)[10] = encoded[0];
    _code(program, 0)[11] = encoded[1];
    _code(program, 0)[14] = (_code(program, 0)[14] & ~0xFF00u) | 2u << 8;
}

static void _matrix_from_a_value(bytecode::program_t *program)
{
    _code(program, 0)[14] = (_code(program, 0)[14] & ~0xFF0000u) | 3u << 16;
}

static void _matrix_scalar_a_reference(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[15], 2, 2);
}

static void _matrix_c_untaken(bytecode::program_t *program)
{
    _set_byte(&_code(program, 0)[15], 0, 2);
}

static void _matrix_d_untaken(bytecode::program_t *program)
{
    _matrix_code(program, core::matrix_function_t::conjugate);
    _code(program, 0)[14] = (_code(program, 0)[14] & ~0xFF0000u) | 2u << 16;
}

static const _rule_case_t MATRIX_CASES[] = {
    {"a determinant's code in matrix_math (AQ325)", bytecode::rule_t::math_code, 0, 14, false, _matrix_determinant_in_matrix_math},
    {"a matrix row's destination a program constant's (AQ325)", bytecode::rule_t::reference_read, 0, 14, false, _matrix_into_a_constant},
    {"a matrix row's source a float (AQ325)", bytecode::rule_t::reference_read, 0, 14, false, _matrix_from_a_value},
    {"a matrix row's scalar a reference (AQ325)", bytecode::rule_t::operand_type, 0, 14, false, _matrix_scalar_a_reference},
    {"a matrix row's c where its function takes none (AQ325)", bytecode::rule_t::vector_row, 0, 14, false, _matrix_c_untaken},
    {"a matrix row's d where its function takes none (AQ325)", bytecode::rule_t::vector_row, 0, 14, false, _matrix_d_untaken},
};

// 005-data 10 R5: the verifier's every rejection of 22's built-ins on the strings program (programs.cpp,
// STRINGS_MEMORY), its rows' first words at 32 (`to_upper`), 34 (`repeat`), 36 (`join`), 38 (`pad_left`), 40
// (`from_bytes`) and 42 (`to_bytes`), each with its built-in's word after it: a code past the table's, and a bit no
// built-in reads, `built_in`; a reference of another record than its function's, `reference_record`; a count's or a
// fill's register of another type than `int32`, `operand_type`; a count, a fill or a source of the other kind, a value
// or a reference, `reference_read`; and a destination a program constant's, `reference_mutable`.
static void _strings_register(bytecode::program_t *program, uint32_t at, uint32_t byte, uint32_t reg)
{
    _set_byte(&_code(program, 0)[at], byte, reg);
}

static void _strings_code_past_the_table(bytecode::program_t *program)
{
    _code(program, 0)[33] = bytecode::BUILT_IN_COUNT;
}

static void _strings_case_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[33] |= 1u << 8;
}

static void _strings_repeat_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[35] |= 1u << 16;
}

static void _strings_padding_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[39] |= 1u << 24;
}

static void _strings_join_of_a_string(bytecode::program_t *program)
{
    _strings_register(program, 36, 2, 1);
}

static void _strings_join_by_parts(bytecode::program_t *program)
{
    _strings_register(program, 37, 1, 3);
}

static void _strings_case_into_an_optional(bytecode::program_t *program)
{
    _strings_register(program, 32, 1, 5);
}

static void _strings_from_bytes_into_a_string(bytecode::program_t *program)
{
    _strings_register(program, 40, 1, 0);
}

static void _strings_from_bytes_of_parts(bytecode::program_t *program)
{
    _strings_register(program, 40, 2, 3);
}

static void _strings_to_bytes_into_a_string(bytecode::program_t *program)
{
    _strings_register(program, 42, 1, 0);
}

static void _strings_to_bytes_of_bytes(bytecode::program_t *program)
{
    _strings_register(program, 42, 2, 4);
}

static void _strings_count_a_reference(bytecode::program_t *program)
{
    _strings_register(program, 35, 1, 1);
}

static void _strings_fill_a_reference(bytecode::program_t *program)
{
    _strings_register(program, 39, 2, 1);
}

// r7, the count's and the width's, loaded as a float32; r8, the fill's, as an int64.
static void _strings_count_a_float(bytecode::program_t *program)
{
    _strings_register(program, 28, 2, static_cast<uint32_t>(bytecode::type_t::float32));
}

static void _strings_fill_an_int64(bytecode::program_t *program)
{
    _strings_register(program, 30, 2, static_cast<uint32_t>(bytecode::type_t::int64));
}

static void _strings_source_a_value(bytecode::program_t *program)
{
    _strings_register(program, 32, 2, 7);
}

// 10-2's parser at 48, `parse_int` of s1 as an int32 into s7's `?int32`, its word at 49: `T` of the other kind, the
// other parser's, a stray bit above `T`, `built_in`; a `T` its `?T` is not of, a string's slot, a []string's source,
// `reference_record`.
static void _strings_parse_int_of_a_float(bytecode::program_t *program)
{
    _code(program, 0)[49] = static_cast<uint32_t>(bytecode::built_in_t::parse_int) | static_cast<uint32_t>(bytecode::type_t::float64) << 8;
}

static void _strings_parse_float_of_an_int(bytecode::program_t *program)
{
    _code(program, 0)[49] = static_cast<uint32_t>(bytecode::built_in_t::parse_float) | static_cast<uint32_t>(bytecode::type_t::int32) << 8;
}

static void _strings_parse_with_a_stray_bit(bytecode::program_t *program)
{
    _code(program, 0)[49] |= 1u << 16;
}

static void _strings_parse_into_another_t(bytecode::program_t *program)
{
    _code(program, 0)[49] = static_cast<uint32_t>(bytecode::built_in_t::parse_int) | static_cast<uint32_t>(bytecode::type_t::int64) << 8;
}

static void _strings_parse_into_a_string(bytecode::program_t *program)
{
    _strings_register(program, 48, 1, 0);
}

static void _strings_parse_of_parts(bytecode::program_t *program)
{
    _strings_register(program, 48, 2, 3);
}

// s6's address made constant 3's, the program's `[]uint8`, and its zeroing made a string's of s0, so `to_bytes` writes
// a constant.
static void _strings_into_a_constant(bytecode::program_t *program)
{
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode({.opcode = opcode_t::constant_address, .a = 6, .b = 0, .c = 0, .d = 0, .word = 3}, encoded));
    _code(program, 0)[12] = encoded[0];
    _code(program, 0)[13] = encoded[1];
    _strings_register(program, 18, 1, 0);
    _code(program, 0)[19] = 0u << 8;
}

static const _rule_case_t STRINGS_CASES[] = {
    {"a strings code past the table's", bytecode::rule_t::built_in, 0, 32, false, _strings_code_past_the_table},
    {"to_upper with a stray bit", bytecode::rule_t::built_in, 0, 32, false, _strings_case_with_a_stray_bit},
    {"repeat with a stray bit above its count", bytecode::rule_t::built_in, 0, 34, false, _strings_repeat_with_a_stray_bit},
    {"a padding with a stray bit above its fill", bytecode::rule_t::built_in, 0, 38, false, _strings_padding_with_a_stray_bit},
    {"join's parts a string's", bytecode::rule_t::reference_record, 0, 36, false, _strings_join_of_a_string},
    {"join's separator a []string's", bytecode::rule_t::reference_record, 0, 36, false, _strings_join_by_parts},
    {"to_upper into a ?string's slot", bytecode::rule_t::reference_record, 0, 32, false, _strings_case_into_an_optional},
    {"from_bytes into a string's slot", bytecode::rule_t::reference_record, 0, 40, false, _strings_from_bytes_into_a_string},
    {"from_bytes of a []string", bytecode::rule_t::reference_record, 0, 40, false, _strings_from_bytes_of_parts},
    {"to_bytes into a string's slot", bytecode::rule_t::reference_record, 0, 42, false, _strings_to_bytes_into_a_string},
    {"to_bytes of a []uint8", bytecode::rule_t::reference_record, 0, 42, false, _strings_to_bytes_of_bytes},
    {"repeat's count a reference", bytecode::rule_t::reference_read, 0, 34, false, _strings_count_a_reference},
    {"a padding's fill a reference", bytecode::rule_t::reference_read, 0, 38, false, _strings_fill_a_reference},
    {"repeat's count a float32", bytecode::rule_t::operand_type, 0, 34, false, _strings_count_a_float},
    {"a padding's fill an int64", bytecode::rule_t::operand_type, 0, 38, false, _strings_fill_an_int64},
    {"to_upper's source a value", bytecode::rule_t::reference_read, 0, 32, false, _strings_source_a_value},
    {"to_bytes into a program constant's", bytecode::rule_t::reference_mutable, 0, 42, false, _strings_into_a_constant},
    {"parse_int's T a float64 (10-2)", bytecode::rule_t::built_in, 0, 48, false, _strings_parse_int_of_a_float},
    {"parse_float's T an int32 (10-2)", bytecode::rule_t::built_in, 0, 48, false, _strings_parse_float_of_an_int},
    {"parse_int with a stray bit above its T (10-2)", bytecode::rule_t::built_in, 0, 48, false, _strings_parse_with_a_stray_bit},
    {"parse_int's T not its ?T's (10-2)", bytecode::rule_t::reference_record, 0, 48, false, _strings_parse_into_another_t},
    {"parse_int into a string's slot (10-2)", bytecode::rule_t::reference_record, 0, 48, false, _strings_parse_into_a_string},
    {"parse_int of a []string (10-2)", bytecode::rule_t::reference_record, 0, 48, false, _strings_parse_of_parts},
};

static const _rule_case_t TEXT_CASES[] = {
    {"a text form of no kind", bytecode::rule_t::text_form_kind, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _form_of_no_kind},
    {"a text form's name not UTF-8", bytecode::rule_t::text_form_name, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _form_name_not_utf8},
    {"a scalar form of an address", bytecode::rule_t::text_form_operand, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _scalar_form_of_an_address},
    {"a struct form missing a field", bytecode::rule_t::text_form_children, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _struct_form_missing_a_field},
    {"a field's form of another type", bytecode::rule_t::text_form_child, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _field_form_of_another_type},
    {"a precision on an integer's format", bytecode::rule_t::text_format, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _precision_on_an_integer},
    {"a precision on a vector's format", bytecode::rule_t::text_format, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _precision_on_a_vector},
    {"a call of no built-in", bytecode::rule_t::built_in, 0, 20, false, _call_of_no_built_in},
    {"a trim with a stray bit", bytecode::rule_t::built_in, 0, 20, false, _trim_with_a_stray_bit},
    {"a search with a stray bit", bytecode::rule_t::built_in, 0, 20, false, _search_with_a_stray_bit},
    {"a text write of no format", bytecode::rule_t::built_in, 0, 20, false, _write_of_no_format},
    {"a text write of another record", bytecode::rule_t::reference_record, 0, 20, false, _write_of_another_record},
    {"a text write of another scalar", bytecode::rule_t::operand_type, 0, 36, false, _write_of_another_scalar},
};

static const bytecode::rule_t MEMORY_PROGRAM_RULES[] = {bytecode::rule_t::record_size,      bytecode::rule_t::record_depth, bytecode::rule_t::argument_reference, bytecode::rule_t::slot_unwritten,
                                                        bytecode::rule_t::result_unwritten, bytecode::rule_t::field_offset, bytecode::rule_t::reference_targets,  bytecode::rule_t::field_result,
                                                        bytecode::rule_t::element_pinned, bytecode::rule_t::element_writable, bytecode::rule_t::argument_overlap, // the three by an_elements_pins_hold
                                                        bytecode::rule_t::release_slot, // a_slot_let_go_of_is_a_counted_one_whole (007/07-8)
                                                        bytecode::rule_t::round_step,   // a_round_goes_back_to_a_step (008/01-3)
                                                        bytecode::rule_t::round_loaded,  // a_round_over_an_array_takes_by_the_row_after_its_step (008/04-4)
                                                        bytecode::rule_t::round_counted, // a_round_spends_what_every_way_has_passed (008/04-4)
                                                        bytecode::rule_t::record_source_meets_destination, // a_record_pushed_from_its_arrays_holder_is_refused (06 R25, AQ227)
                                                        bytecode::rule_t::constant_place, // struct_constant_nodes_are_held (006/05 R16)
                                                        bytecode::rule_t::span_unmade, bytecode::rule_t::span_unconsumed, bytecode::rule_t::span_remade, bytecode::rule_t::span_touched,
                                                        bytecode::rule_t::span_writable, // spans_live_from_their_make_to_their_call (005/07 R27)
                                                        bytecode::rule_t::type_default, // a_fields_default_is_a_value_of_its_type (007/03-3)
                                                        bytecode::rule_t::function_form, // a_functions_form_says_what_it_takes_and_how (007/04-3)
                                                        bytecode::rule_t::module_row, bytecode::rule_t::declaration_row, bytecode::rule_t::member_row, bytecode::rule_t::documentation_row, bytecode::rule_t::annotation_row, bytecode::rule_t::declared_text,
                                                        bytecode::rule_t::declaration_place, // the API suite's a_listing_broken_is_refused (007/05-3)
                                                        bytecode::rule_t::record_inlined, bytecode::rule_t::inlined_call, bytecode::rule_t::inlined_count, bytecode::rule_t::inlined_run}; // each_rule_of_inlined_calls_is_held (008/03-3)


// ---- the function value base's patches (plans/006-abstraction 01 R1, R3, R5, R17) -----------------------------------
//
// The bytecode suite's function value program (programs.cpp): records 0 captures { int32 } and 1 a function value of
// signature 0, and `main` (0), `twice` (1), `add_captured` (2) and `apply` (3). main's words: address_of 0, make 2,
// load_immediate 4, move 6, call_function 7 (its second word 8), move 9, address_of 10, zero 12, load_immediate 14,
// store_through 16, make with captures 18, load_immediate 20, move 22, call 23, move 25, three load_immediates 26 to
// 30, the loop's step 32, its make 33, move 35, call_function 36 (37), add 38, add_immediate 39, branch 41, then the
// moves and the return. apply's: move 0, call_function 1 (2), return 3. The modes: the functions' five, then signature
// 0's at 5 and signature 1's at 6, which no record names (the bytecode fuzz's slot, Q11).

static uint32_t *_signature_words(bytecode::program_t *program)
{
    return _section<uint32_t>(program, bytecode::_section_t::signatures);
}

// A function's row at `word` given another instruction of the same length.
static void _function_row(bytecode::program_t *program, uint32_t function, uint32_t word, const bytecode::instruction_t &instruction)
{
    uint32_t encoded[2] = {};
    uint32_t words = bytecode::encode(instruction, encoded);
    for (uint32_t at = 0; at < words; at++)
    {
        _code(program, function)[word + at] = encoded[at];
    }
}

static void _value_record_of_no_signature(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 3] = 5;
}

static void _signature_types_shifted(bytecode::program_t *program)
{
    _signature_words(program)[0] += 1;
}

static void _signature_write_backs_past(bytecode::program_t *program)
{
    _signature_words(program)[3] = 2;
}

static void _signature_mode_of_none(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::modes)[_signature_words(program)[4]] = 9;
}

// Its parameter an address with no slot for it.
static void _signature_address_without_slot(bytecode::program_t *program)
{
    _section<uint8_t>(program, bytecode::_section_t::types)[_signature_words(program)[0]] = static_cast<uint8_t>(bytecode::type_t::address);
}

// main's first call through a value naming the last signature the 24 bits can, far past the block's, so a check that
// read its counts before its index would read past the block; and naming signature 1, of two parameters, where it
// passes one.
static void _call_of_no_signature(bytecode::program_t *program)
{
    _code(program, 0)[8] = 0 | 0xFFFFFFu << 8;
}

static void _call_of_other_counts(bytecode::program_t *program)
{
    _code(program, 0)[8] = 0 | 1u << 8;
}

// Signature 1's slot, of its `&captures`, made a function value's whose signature is 1 itself: a parameter's value
// names an earlier signature only, so the table has no cycle (R3).
static void _signature_naming_itself(bytecode::program_t *program)
{
    _record_words(program)[bytecode::_RECORD_WORDS * 1 + 3] = 1;
    bytecode::slot_t *slots = _section<bytecode::slot_t>(program, bytecode::_section_t::signature_slots);
    slots[0].record = 1;
}

static void _make_of_no_function(bytecode::program_t *program)
{
    _code(program, 0)[3] = 9;
}

// twice made with captures: one parameter fewer than its value takes.
static void _make_with_captures_of_twice(bytecode::program_t *program)
{
    _code(program, 0)[19] = 1;
}

// add_captured made with none: its captures slot left without a value.
static void _make_without_captures(bytecode::program_t *program)
{
    _code(program, 0)[3] = 2;
}

// apply made: of another signature.
static void _make_of_another_signature(bytecode::program_t *program)
{
    _code(program, 0)[3] = 3;
}

// The loop's call through the captures' slot.
static void _call_through_captures(bytecode::program_t *program)
{
    _code(program, 0)[37] = 5 | 0u << 8;
}

// The loop's make gone (AQ381): its call is the value's second, the first consumed it.
static void _second_call_with_no_make(bytecode::program_t *program)
{
    _function_row(program, 0, 33, {.opcode = bytecode::opcode_t::load_immediate, .a = 9, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0});
}

// A second make of s0 before apply's call consumes the first.
static void _made_twice(bytecode::program_t *program)
{
    _function_row(program, 0, 20, {.opcode = bytecode::opcode_t::function_make_captures, .a = 0, .b = 5, .c = 0, .d = 0, .word = 2});
}

// The loop's call gone: its block ends with its value made.
static void _made_and_not_called(bytecode::program_t *program)
{
    _function_row(program, 0, 36, {.opcode = bytecode::opcode_t::load_immediate, .a = 9, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0});
}

// The loop's make into the captures' slot, a struct's.
static void _made_into_captures(bytecode::program_t *program)
{
    _function_row(program, 0, 33, {.opcode = bytecode::opcode_t::function_make_captures, .a = 5, .b = 5, .c = 0, .d = 0, .word = 2});
}

// apply's window one on, its captures' register past its frame.
static void _window_past_the_frame(bytecode::program_t *program)
{
    _function_row(program, 3, 1, {.opcode = bytecode::opcode_t::call_function, .a = 3, .b = 1, .c = 1, .d = 1, .word = 0});
}

// main's zeroing of the captures (word 12) made a zeroing of the function value's record, and a copy of it into the
// captures' place from the value's: a function value is made by its own rows alone, never zeroed or copied (R1).
static void _function_value_zeroed(bytecode::program_t *program)
{
    _function_row(program, 0, 12, {.opcode = bytecode::opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = 1u << 8});
}

static void _function_value_copied(bytecode::program_t *program)
{
    _function_row(program, 0, 12, {.opcode = bytecode::opcode_t::copy, .a = 5, .b = 0, .c = 0, .d = 0, .word = 1u << 8});
}

// The captures' one field made a function value: no record holds one (R1).
static void _function_value_held_in_a_field(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[0] = bytecode::RECORD_BASE + 1;
}

// apply's parameter slot of a function value made a result's: no function value is a result (R1).
static void _function_value_a_result(bytecode::program_t *program)
{
    _slots(program, 3)[0].kind = bytecode::slot_kind_t::result;
}

// apply's return of a + b, which the call left unset (R1).
static void _captures_register_read_after_the_call(bytecode::program_t *program)
{
    _function_row(program, 3, 3, {.opcode = bytecode::opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0});
}

// A function's mark (006/01 R24): twice given a bit of no meaning; twice marked as having no source where its name
// and entries are placed (with debug info); main, a host's to call, marked.
static void _mark_of_no_meaning(bytecode::program_t *program)
{
    _record(program, 1)->flags = 2;
}

static void _marked_but_placed(bytecode::program_t *program)
{
    _record(program, 1)->flags = bytecode::FUNCTION_NO_SOURCE;
}

static void _marked_and_callable(bytecode::program_t *program)
{
    _record(program, 0)->flags = bytecode::FUNCTION_NO_SOURCE;
}

static const _rule_case_t FUNCTION_CASES[] = {
    {"a function value's record naming no signature", bytecode::rule_t::record_signature, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _value_record_of_no_signature},
    {"a signature's types one on", bytecode::rule_t::signature_types, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _signature_types_shifted},
    {"a signature's write-backs past its results", bytecode::rule_t::signature_counts, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _signature_write_backs_past},
    {"a signature's mode of none", bytecode::rule_t::signature_modes, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _signature_mode_of_none},
    {"a signature's address without its slot", bytecode::rule_t::signature_slots, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _signature_address_without_slot},
    {"a call through a value of no signature", bytecode::rule_t::call_signature, 0, 7, false, _call_of_no_signature},
    {"a call through a value of another signature's counts", bytecode::rule_t::call_signature, 0, 7, false, _call_of_other_counts},
    {"a signature's value parameter naming itself", bytecode::rule_t::signature_slots, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _signature_naming_itself},
    {"a make of no function", bytecode::rule_t::make_function, 0, 2, false, _make_of_no_function},
    {"twice made with captures", bytecode::rule_t::make_signature, 0, 18, false, _make_with_captures_of_twice},
    {"add_captured made without captures", bytecode::rule_t::make_signature, 0, 2, false, _make_without_captures},
    {"apply made as a function(int32) int32", bytecode::rule_t::make_signature, 0, 2, false, _make_of_another_signature},
    {"a call through the captures' slot", bytecode::rule_t::call_value, 0, 36, false, _call_through_captures},
    {"a value called twice, made once (AQ381)", bytecode::rule_t::function_unmade, 0, 36, false, _second_call_with_no_make},
    {"a value made twice before its call", bytecode::rule_t::function_remade, 0, 20, false, _made_twice},
    {"a value made and not called in its block", bytecode::rule_t::function_unconsumed, 0, 41, false, _made_and_not_called},
    {"a value made into the captures' slot", bytecode::rule_t::reference_record, 0, 33, false, _made_into_captures},
    {"a window past the frame by its captures' register", bytecode::rule_t::frame_register, 3, 1, false, _window_past_the_frame},
    {"the captures' register read after the call (R1)", bytecode::rule_t::read_unset, 3, 3, false, _captures_register_read_after_the_call},
    {"a function value zeroed", bytecode::rule_t::record_index, 0, 12, false, _function_value_zeroed},
    {"a function value copied", bytecode::rule_t::record_index, 0, 12, false, _function_value_copied},
    {"a function value held in a field", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _function_value_held_in_a_field},
    {"a function value a result", bytecode::rule_t::record_slot, 3, bytecode::NO_OFFSET, false, _function_value_a_result},
    {"a function's mark of no meaning", bytecode::rule_t::function_source, 1, bytecode::NO_OFFSET, false, _mark_of_no_meaning},
    {"a function marked as having no source, placed", bytecode::rule_t::function_source, 1, bytecode::NO_OFFSET, true, _marked_but_placed},
    {"a function marked as having no source, a host's to call", bytecode::rule_t::function_source, 0, bytecode::NO_OFFSET, false, _marked_and_callable},
};

// ---- the interface value base's (plans/006-abstraction 02 R2 to R6) ------------------------------------------------

// The interface record's first member naming signature 99, which the block has none of.
static void _member_of_no_signature(bytecode::program_t *program)
{
    uint32_t first = _record_words(program)[bytecode::_RECORD_WORDS * 1];
    _section<uint32_t>(program, bytecode::_section_t::record_fields)[first] = 99;
}

// Table 0 held as the interface itself, a type no interface value may hold.
static void _table_holding_an_interface(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::method_tables)[1] = bytecode::RECORD_BASE + 1;
}

// Table 0's sum given grow, which takes the receiver by `&mutable` and an int32.
static void _table_naming_another_member(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::method_table_functions)[0] = 2;
}

// main's word offset of its row `row`, each row before it encoded.
static uint32_t _interface_offset(uint32_t row)
{
    uint32_t offset = 0;
    for (uint32_t at = 0; at < row; at++)
    {
        uint32_t encoded[2] = {};
        offset += bytecode::encode(INTERFACE_FUNCTIONS[0].code.data[at], encoded);
    }
    return offset;
}

// main's make into s1 (row 7) naming table 9.
static void _make_of_no_table(bytecode::program_t *program)
{
    _code(program, 0)[_interface_offset(7) + 1] = 9;
}

// main's sum of s1 (row 12) naming member 1, grow, with sum's signature: no member of the slot's interface is that.
static void _member_of_another_signature(bytecode::program_t *program)
{
    _code(program, 0)[_interface_offset(12) + 1] = 0 << 16 | 1 << 8 | 2;
}

// main's growth of s1 (row 11) by the plain row: grow is `mutable`.
static void _plain_row_on_a_mutable_member(bytecode::program_t *program)
{
    bytecode::instruction_t row = INTERFACE_FUNCTIONS[0].code.data[11];
    row.opcode = bytecode::opcode_t::member_call;
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode(row, encoded));
    _code(program, 0)[_interface_offset(11)] = encoded[0];
}

struct _interface_case_t
{
    const char *name;
    bytecode::rule_t rule;
    uint32_t function;
    uint32_t row; // main's row it is refused at, or UINT32_MAX for none
    void (*patch)(bytecode::program_t *program);
};

static const _interface_case_t INTERFACE_CASES[] = {
    {"an interface's member naming no signature", bytecode::rule_t::record_member, bytecode::NO_FUNCTION, UINT32_MAX, _member_of_no_signature},
    {"a table holding an interface", bytecode::rule_t::method_table, bytecode::NO_FUNCTION, UINT32_MAX, _table_holding_an_interface},
    {"a table naming another member's function", bytecode::rule_t::method_table_function, 2, UINT32_MAX, _table_naming_another_member},
    {"a make of no table", bytecode::rule_t::make_table, 0, 7, _make_of_no_table},
    {"a member of another signature", bytecode::rule_t::call_member, 0, 12, _member_of_another_signature},
    {"the plain row on a `mutable` member", bytecode::rule_t::call_member, 0, 11, _plain_row_on_a_mutable_member},
};

static const _rule_case_t STRUCT_CASES[] = {
    {"a record's fields not where the previous ended", bytecode::rule_t::record_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _record_fields_shifted},
    {"a record holding itself", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _record_holding_itself},
    {"a constant of another size than its record", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_of_another_size},
    {"a constant's bool of 2", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_not_canonical},
    {"a result an address", bytecode::rule_t::record_type, 0, bytecode::NO_OFFSET, false, _result_an_address},
    {"a struct's `&mutable` written back", bytecode::rule_t::record_write_backs, 0, bytecode::NO_OFFSET, false, _struct_written_back},
    {"slots one on", bytecode::rule_t::record_slots, 1, bytecode::NO_OFFSET, false, _slots_shifted},
    {"a slot of no record", bytecode::rule_t::record_slot, 1, bytecode::NO_OFFSET, false, _slot_of_no_record},
    {"a slot not aligned to its record", bytecode::rule_t::record_slot, 1, bytecode::NO_OFFSET, false, _slot_misaligned},
    {"a slot not aligned to its record, past the others", bytecode::rule_t::record_slot, 1, bytecode::NO_OFFSET, false, _slot_misaligned_past_the_others},
    {"a field past the last record's", bytecode::rule_t::record_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _fields_past_the_last_record},
    {"a constant of another record", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_of_another_record},
    {"bytes past the last constant", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _bytes_past_the_last_constant},
    {"a constant past the constants", bytecode::rule_t::record_index, 1, 2, false, _constant_past_the_constants},
    {"a frame load of no type", bytecode::rule_t::load_type, 1, 15, false, _frame_load_of_no_type},
    {"a reference stored as a value", bytecode::rule_t::reference_read, 1, 19, false, _reference_stored},
    {"a pair constant into a point", bytecode::rule_t::reference_record, 1, 2, false, _constant_into_another_record},
    {"a point zeroed as a pair", bytecode::rule_t::reference_record, 1, 6, false, _zero_of_another_record},
    {"a pair compared with a point", bytecode::rule_t::reference_record, 1, 31, false, _pair_compared_with_a_point},
    {"an int32 stored as a bool", bytecode::rule_t::operand_type, 1, 19, false, _int32_stored_as_a_bool},
    {"a copy into a read-only reference", bytecode::rule_t::reference_mutable, 0, 4, false, _copy_into_a_read_only_reference},
    {"a field of type 12", bytecode::rule_t::record_field, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _field_between_scalars_and_records},
    {"a constant of no record", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_of_no_record},
    {"a constant not where the previous ended", bytecode::rule_t::memory_constant, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, false, _constant_not_where_the_previous_ended},
    {"a slot of no kind", bytecode::rule_t::record_slot, 1, bytecode::NO_OFFSET, false, _slot_of_no_kind},
    {"a slot before the previous one's end", bytecode::rule_t::record_slot, 1, bytecode::NO_OFFSET, false, _slot_before_the_previous_end},
    {"a parameter's slot out of order", bytecode::rule_t::record_slot, 0, bytecode::NO_OFFSET, false, _parameter_slot_out_of_order},
    {"a result's slot out of order", bytecode::rule_t::record_slot, 0, bytecode::NO_OFFSET, false, _result_slot_out_of_order},
    {"a load past every slot", bytecode::rule_t::memory_access, 1, 15, false, _load_past_the_slots},
    {"an address past every slot", bytecode::rule_t::address_slot, 1, 4, false, _address_past_the_slots},
    {"a result's slot before a parameter's", bytecode::rule_t::record_slot, 0, bytecode::NO_OFFSET, false, _result_slot_first},
    {"memory past its last slot", bytecode::rule_t::record_memory, 1, bytecode::NO_OFFSET, false, _memory_past_its_slots},
    {"a load inside a field", bytecode::rule_t::memory_access, 1, 15, false, _load_inside_a_field},
    {"an address inside a slot", bytecode::rule_t::address_slot, 1, 4, false, _address_inside_a_slot},
    {"a zero of no record", bytecode::rule_t::record_index, 1, 6, false, _zero_of_no_record},
    {"a load through of no type", bytecode::rule_t::load_type, 0, 0, false, _load_through_no_type},
    {"a value compared as a reference", bytecode::rule_t::reference_read, 1, 31, false, _value_compared_as_a_reference},
    {"a load through past its record's fields", bytecode::rule_t::reference_record, 0, 0, false, _load_through_past_the_record},
    {"a store through a read-only reference", bytecode::rule_t::reference_mutable, 0, 2, false, _store_through_a_read_only_reference},
    {"an argument never written", bytecode::rule_t::slot_unwritten, 1, 13, false, _argument_never_written},
    {"a result never written", bytecode::rule_t::result_unwritten, 0, 8, false, _result_never_written},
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
    // A type or a mode past every function's is a signature's, by their runs' order (006/01 R3): one no signature
    // covers is refused where the signatures end.
    {"a type no record's", bytecode::rule_t::signature_types, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _type_unnamed},
    {"a mode no record's", bytecode::rule_t::signature_modes, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _mode_unnamed},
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
    {"an entry's value of another type's form", bytecode::rule_t::entry_form, 0, bytecode::NO_OFFSET, true, _entry_of_another_type},
    {"an entry's forms where another's are", bytecode::rule_t::entry_form, 2, bytecode::NO_OFFSET, true, _entry_forms_of_another},
    {"a root module's path of no text", bytecode::rule_t::root_path, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _root_path_cut},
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
    {"a remainder by an immediate 0 (008/04)", bytecode::rule_t::immediate, 0, 1, true, _remainder_by_zero},
    {"a remainder by an immediate -1 (008/04)", bytecode::rule_t::immediate, 0, 1, true, _remainder_by_minus_one},
    {"a row of 8 and 16 bits naming an int32 (008/01)", bytecode::rule_t::narrow_type, 0, 1, true, _narrow_row_of_int32},
    {"a row of 8 and 16 bits naming no type (008/01)", bytecode::rule_t::narrow_type, 0, 1, true, _narrow_row_of_no_type},
    {"a row of 8 and 16 bits with a bit past its type (008/01)", bytecode::rule_t::narrow_bits, 0, 1, true, _narrow_row_past_its_type},
    {"an int32 constant of 2^32", bytecode::rule_t::constant_bits, 1, 2, true, _constant_past_int32},
    {"a branch into a second word", bytecode::rule_t::target, 0, 3, true, _branch_into_a_second_word},
    {"a switch past the tables", bytecode::rule_t::table_index, 1, 0, true, _switch_past_the_tables},
    {"a table's entry into a second word", bytecode::rule_t::table_target, 1, 0, true, _entry_into_a_second_word},
    {"a call past the functions", bytecode::rule_t::callee, 2, 2, true, _call_past_the_functions},
    {"a call taking no result of one", bytecode::rule_t::call_counts, 2, 2, true, _call_taking_none},
    {"a return of no value of one", bytecode::rule_t::return_count, 2, 6, true, _return_of_none},
    {"a return of none naming r1", bytecode::rule_t::return_count, 4, 4, true, _return_of_none_at_r1},
    {"a return of one by the row for none (008/03-1)", bytecode::rule_t::return_count, 2, 6, true, _return_of_one_as_none},
    {"a return of none by the row for one (008/03-1)", bytecode::rule_t::return_count, 4, 4, true, _return_of_none_as_one},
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
    {"an int64 risen around a loop read as an int32", bytecode::rule_t::operand_type, RISES_INDEX, 11, true, _risen_read_as_int32},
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

// The transcendentals (005/09 R17): a `math_float32` row and a `math_float64` row each take every code to `pow`'s (the
// float64 ones since 09-3), so `sin` of either type is accepted, and the code past `pow` is refused by its code alone.
static const type_t FLOAT32_ONE[] = {type_t::float32};
static const type_t FLOAT64_ONE[] = {type_t::float64};
static const instruction_t SINE_FLOAT32[] = {
    {.opcode = opcode_t::math_float32, .a = 1, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(core::math_function_t::sin) << 16},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t SINE_FLOAT64[] = {
    {.opcode = opcode_t::math_float64, .a = 1, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(core::math_function_t::sin) << 16},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t PAST_FLOAT32[] = {
    {.opcode = opcode_t::math_float32, .a = 1, .b = 0, .c = 0, .d = 0, .word = core::MATH_FUNCTION_COUNT << 16},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const instruction_t PAST_FLOAT64[] = {
    {.opcode = opcode_t::math_float64, .a = 1, .b = 0, .c = 0, .d = 0, .word = core::MATH_FUNCTION_COUNT << 16},
    {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
};

void a_math_row_takes_every_code_to_pows(test::context_t *context)
{
    const instruction_t *const CODE[4] = {SINE_FLOAT32, SINE_FLOAT64, PAST_FLOAT32, PAST_FLOAT64};
    for (uint32_t form = 0; form < 4; form++)
    {
        bool wide = form % 2 == 1;
        bool past = form >= 2;
        const type_t *types = wide ? FLOAT64_ONE : FLOAT32_ONE;
        const hand_function_t sine[] = {
            {.name = "sine", .parameters = {types, 1}, .results = {types, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
             .code = {CODE[form], 2}, .name_range = {{1}, {5}}},
        };
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, sine, 1, false, &program));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool expected = past ? verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::math_code && rejection.function == 0
                             : verified == bytecode::verified_t::accepted;
        if (!expected)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s of a float%s: verified %u, %.*s at function %u, offset %u\n", past ? "the code past pow" : "sin", wide ? "64" : "32", static_cast<uint32_t>(verified),
                   static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, expected);
        bytecode::destroy(&program);
    }
}

// A compile-time program has a debug entry for every instruction, each of which can trap by the budget, and a host's
// one for each that can trap and none for another (plans/006-abstraction 04 R30), but that one compiled for work
// budgets has one for each that they can end a run at (plans/007-boundary 06): `sum`'s add and step trap, its return is
// where a work budget can end it, and its move is neither. So built as a host's program its return and its move have no
// entry, built for work budgets its move alone, either refused by the compile-time program's rule at the move; and
// built with every entry, its move's is the one a host's rule refuses.
static const type_t SUM_TYPES[] = {type_t::int32, type_t::int32};
static const instruction_t SUM[] = {
    {.opcode = opcode_t::add_int32, .a = 2, .b = 0, .c = 1, .d = 0, .word = 0},
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::move, .a = 3, .b = 2, .c = 0, .d = 0, .word = 0},
    {.opcode = opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
};

void a_compile_time_program_notes_every_row(test::context_t *context)
{
    const hand_function_t sum[] = {
        {.name = "sum", .parameters = {SUM_TYPES, 2}, .results = {SUM_TYPES, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {SUM, PYCO_SCRIPT_COUNT_OF(SUM)}, .name_range = {{1}, {4}}},
    };
    for (uint32_t built = 0; built < 3; built++)
    {
        bool every_row = built == 1;
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, sum, 1, true, &program, nullptr, every_row, built == 2));
        PYCO_SCRIPT_CHECK(context, bytecode::function(&program, 0).code.count == 4 && bytecode::function(&program, 0).entries.count == (built == 0 ? 2u : built == 1 ? 4u : 3u));
        for (uint32_t verified_as = 0; verified_as < 2; verified_as++)
        {
            bool compile_time = verified_as == 1;
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, {.audit_pins = false, .room = false, .every_row = compile_time});
            // Accepted where the entries are the rule's; else refused at the move, offset 2.
            bool expected = every_row == compile_time ? verified == bytecode::verified_t::accepted
                                                      : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::debug_missing && rejection.function == 0 && rejection.offset == 2;
            if (!expected)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("sum built %s, verified as %s: verified %u, %.*s at function %u, offset %u\n", every_row ? "with every entry" : built == 2 ? "for work budgets" : "as a host's", compile_time ? "the compile-time program" : "a host's",
                       static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
            }
            PYCO_SCRIPT_CHECK(context, expected);
        }
        bytecode::destroy(&program);
    }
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
    // The struct base's, each breaking one memory rule alone (plans/005-data 01 R17, R18).
    for (const _rule_case_t &rule_case : STRUCT_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, STRUCT_FUNCTIONS, 2, rule_case.debug, &program, &STRUCT_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The function value base's, each breaking one rule of a signature's, a make's or a call's through a value alone
    // (plans/006-abstraction 01 R1, R3, R5).
    for (const _rule_case_t &rule_case : FUNCTION_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, FUNCTION_FUNCTIONS, 4, rule_case.debug, &program, &FUNCTION_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The interface value base's, each breaking one rule of a record's, a table's, a make's or a member call's alone
    // (plans/006-abstraction 02 R2 to R6).
    for (const _interface_case_t &rule_case : INTERFACE_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, INTERFACE_FUNCTIONS, 5, false, &program, &INTERFACE_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        bytecode::program_t view = program;
        rule_case.patch(&view);
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        uint32_t offset = rule_case.row == UINT32_MAX ? bytecode::NO_OFFSET : _interface_offset(rule_case.row);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == rule_case.rule && rejection.function == rule_case.function && rejection.offset == offset;
        if (!twin || !named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: twin %s, verified %u, %.*s at function %u, offset %u\n", rule_case.name, twin ? "accepted" : "not accepted", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, twin && named);
        bytecode::destroy(&program);
    }
    // The enum base's, each breaking one rule of an enum's alone (plans/005-data 03 R9, C6).
    for (const _rule_case_t &rule_case : ENUM_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, ENUM_FUNCTIONS, 1, rule_case.debug, &program, &ENUM_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The optional base's, each breaking one rule of an optional's alone (plans/005-data 04 R5).
    for (const _rule_case_t &rule_case : OPTIONAL_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, OPTIONAL_FUNCTIONS, 1, rule_case.debug, &program, &OPTIONAL_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The string base's, each breaking one rule of a string's alone (plans/005-data 05).
    for (const _rule_case_t &rule_case : STRING_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, STRING_FUNCTIONS, 2, rule_case.debug, &program, &STRING_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The fixed base's, each breaking one rule of a fixed array's alone (005/06-2b).
    for (const _rule_case_t &rule_case : FIXED_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, FIXED_FUNCTIONS, 1, rule_case.debug, &program, &FIXED_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The methods base's, each breaking one rule of a method's row alone (005/06-2c).
    for (const _method_case_t &method_case : METHOD_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, METHOD_FUNCTIONS, 1, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        bytecode::program_t view = program;
        uint32_t offset = _row_offset(&view, method_case.opcode, method_case.nth);
        PYCO_SCRIPT_REQUIRE(context, offset != bytecode::NO_OFFSET);
        method_case.patch(_code(&view, 0) + offset);
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == method_case.rule && rejection.function == 0 && rejection.offset == offset;
        if (!twin || !named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: twin %s, verified %u, %.*s at function %u, offset %u (the row at %u)\n", method_case.name, twin ? "accepted" : "not accepted", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function,
                   rejection.offset, offset);
        }
        PYCO_SCRIPT_CHECK(context, twin && named);
        bytecode::destroy(&program);
    }
    // The array base's, each breaking one rule of the program's arrays alone (plans/005-data 06 R1).
    for (const _rule_case_t &rule_case : ARRAY_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, ARRAY_FUNCTIONS, 1, rule_case.debug, &program, &ARRAY_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The map base's, each breaking one rule of a map's record, constant or row alone (plans/005-data 07 R15, R22), and
    // each given one verdict by the check-only verifier and the loading one (R22): the loader rejects no block the
    // checks accept, and accepts none they reject. And each mutant's verify takes at most its block's bound of scratch,
    // whatever length it claims (AQ246).
    for (const _rule_case_t &rule_case : MAP_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, MAP_FUNCTIONS, 1, rule_case.debug, &program, &MAP_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        bytecode::program_t view = program;
        rule_case.patch(&view);
        uint64_t bound = _scratch_bound_of(&view);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::verified_t verified = bytecode::verify(core::allocator_of(&tracking), &view, &rejection);
        size_t peak = core::peak_bytes(&tracking);
        bool bounded = peak <= bound && core::live_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!bounded)
        {
            printf("%s: verify's scratch peaked at %zu bytes, its block's bound %llu\n", rule_case.name, peak, static_cast<unsigned long long>(bound));
        }
        PYCO_SCRIPT_CHECK(context, bounded);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == rule_case.rule && rejection.function == rule_case.function && rejection.offset == rule_case.offset;
        bytecode::rejection_t loaded_rejection = {};
        bytecode::verified_program_t loaded = {};
        bytecode::program_t loading = view;
        bytecode::verified_t load = bytecode::verify(context->allocator, &loading, &loaded_rejection, &loaded);
        bool one_verdict = load == verified && (load != bytecode::verified_t::rejected || (loaded_rejection.rule == rejection.rule && loaded_rejection.offset == rejection.offset));
        if (!twin || !named || !one_verdict)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: twin %s, verified %u, %.*s at function %u, offset %u; loaded %u\n", rule_case.name, twin ? "accepted" : "not accepted", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function,
                   rejection.offset, static_cast<uint32_t>(load));
        }
        PYCO_SCRIPT_CHECK(context, twin && named && one_verdict);
        if (load == bytecode::verified_t::accepted)
        {
            bytecode::destroy(&loaded); // it took the block
            program = {};
        }
        bytecode::destroy(&program);
    }
    // The text base's, each breaking one rule of a text form, a format or a text write alone (plans/005-data 05 R25,
    // R27).
    for (const _rule_case_t &rule_case : TEXT_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, TEXT_FUNCTIONS, 1, rule_case.debug, &program, &TEXT_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The host base's, each breaking one rule of a declared layout or of the host's record alone (plans/007-boundary
    // 01).
    for (const _rule_case_t &rule_case : HOST_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, HOST_FUNCTIONS, 1, rule_case.debug, &program, &HOST_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::program_t view = program;
        rule_case.patch(&view);
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == rule_case.rule && rejection.function == rule_case.function && rejection.offset == rule_case.offset;
        if (!named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", rule_case.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, named);
        bytecode::destroy(&program);
    }
    // The host's callers' base's, each breaking one rule of what it calls alone (plans/007-boundary 02).
    for (const _rule_case_t &rule_case : HOST_CALL_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, HOST_CALL_FUNCTIONS, 1, rule_case.debug, &program, &HOST_CALL_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::program_t view = program;
        rule_case.patch(&view);
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == rule_case.rule && rejection.function == rule_case.function && rejection.offset == rule_case.offset;
        if (!named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", rule_case.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, named);
        bytecode::destroy(&program);
    }
    // The vector base's, each breaking the encoding of its row alone (005/08 R23).
    for (const _rule_case_t &rule_case : VECTOR_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, VECTOR_FUNCTIONS, 1, rule_case.debug, &program, &VECTOR_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The matrix program's (AQ325), each breaking its matrix row alone; its own twin accepted, as built.
    for (const _rule_case_t &rule_case : MATRIX_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, MATRIX_FUNCTIONS, 1, rule_case.debug, &program, &MATRIX_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    // The strings program's (005-data 10 R5), each breaking one of its rows alone; its own twin accepted, as built.
    for (const _rule_case_t &rule_case : STRINGS_CASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, STRINGS_FUNCTIONS, 1, rule_case.debug, &program, &STRINGS_MEMORY));
        bytecode::rejection_t rejection = {};
        bool twin = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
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
    {
        // The swizzles' twin: the same row over two vectors, accepted.
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, VECTOR_FUNCTIONS, 1, false, &program, &VECTOR_MEMORY));
        bytecode::program_t view = program;
        _vector_swizzle_read_of_a_vector(&view);
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a swizzle read of a vector: verified %u, %.*s at function %u, offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
    {
        // The cell's twin: the program constant read as the row's `c`, accepted (R23).
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, VECTOR_FUNCTIONS, 1, false, &program, &VECTOR_MEMORY));
        bytecode::program_t view = program;
        _vector_cell_read(&view);
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &view, &rejection);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a vector row reading a program constant: verified %u, %.*s at function %u, offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
    // R28: a trap's message accepted, then its trap one that carries none (trap_code), and its message an int32
    // register, no string slot's reference (reference_read), each at its `trap_message` row.
    {
        const bytecode::rule_t expected[] = {bytecode::rule_t::trap_code, bytecode::rule_t::trap_code, bytecode::rule_t::reference_read}; // the base's unread
        const uint32_t offsets[] = {bytecode::NO_OFFSET, 4, 6};
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(expected); index++)
        {
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &MESSAGE_FUNCTIONS[index], 1, false, &program, &TEXT_MEMORY));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
            bool named = index == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == expected[index] && rejection.function == 0 && rejection.offset == offsets[index];
            if (!named)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("the message program %u: verified %u, %.*s at function %u, offset %u\n", index, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
            }
            PYCO_SCRIPT_CHECK(context, named);
            bytecode::destroy(&program);
        }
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
    // with it and the empty sections after it, its padding zero, on a heap block of exactly its size. The count's check
    // rejects it before a place is read; the places' loop alone would read path 0's past the section and the block,
    // which ASan sees on `sanitize`.
    {
        // No function of it is a host's to call, so nothing stands past the paths.
        bytecode::program_t program = {};
        hand_memory_t unlisted = {};
        unlisted.unlisted = true;
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, BASE, PYCO_SCRIPT_COUNT_OF(BASE), true, &program, &unlisted));
        bytecode::_extent_t &paths = _header(&program)->sections[static_cast<uint32_t>(bytecode::_section_t::paths)];
        PYCO_SCRIPT_REQUIRE(context, paths.size >= sizeof(uint32_t) + sizeof(bytecode::_path_t) && paths.offset + paths.size <= program.size);
        paths.size = 6;
        uint32_t size = static_cast<uint32_t>(bytecode::place_aligned(paths.offset + paths.size));
        memset(program.block + paths.offset + paths.size, 0, size - paths.offset - paths.size);
        // The sections after it, empty in this program, at the cut block's end (005/01-2's five).
        for (uint32_t section = static_cast<uint32_t>(bytecode::_section_t::paths) + 1; section < bytecode::SECTION_COUNT; section++)
        {
            PYCO_SCRIPT_REQUIRE(context, _header(&program)->sections[section].size == 0);
            _header(&program)->sections[section].offset = size;
        }
        const allocator_t *heap = nullptr;
        bytecode::program_t exact = {.allocator = heap, .block = static_cast<uint8_t *>(core::allocate(heap, size, bytecode::PLACE_ALIGNMENT)), .size = size};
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
        for (const _rule_case_t &rule_case : STRUCT_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : ENUM_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : OPTIONAL_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : STRING_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : ARRAY_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : TEXT_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : MAP_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : VECTOR_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : HOST_CALL_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : HOST_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _rule_case_t &rule_case : FUNCTION_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (const _interface_case_t &rule_case : INTERFACE_CASES)
        {
            found = found || static_cast<uint32_t>(rule_case.rule) == rule;
        }
        for (bytecode::rule_t covered : MEMORY_PROGRAM_RULES)
        {
            found = found || static_cast<uint32_t>(covered) == rule;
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
    // A refusal at each of the verifier's allocations in turn is `refused`, with nothing left; past the last, accepted:
    // over the base, over the host's program, whose types take scratch of their own (plans/007-boundary 01), and over
    // the one that calls its host's functions, whose list the verifier makes (02).
    static const char *const OVER[] = {"", " over the host's program", " over the host's callers"};
    for (uint32_t base = 0; base < PYCO_SCRIPT_COUNT_OF(OVER); base++)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, base == 0   ? _base(context, true, &program)
                                       : base == 1 ? build_hand(context->allocator, HOST_FUNCTIONS, 1, true, &program, &HOST_MEMORY)
                                                   : build_hand(context->allocator, HOST_CALL_FUNCTIONS, 1, true, &program, &HOST_CALL_MEMORY));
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
        printf("pyco-script-bytecode-tests: the verifier's refusal sweep%s: %llu allocations refused in turn\n", OVER[base], static_cast<unsigned long long>(refused - 1));
        PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 10000);
        bytecode::destroy(&program);
    }
}

void the_programs_arrays_are_made_at_verify(test::context_t *context)
{
    // The verified program's own copy of the program's arrays (plans/005-data 06 R1): each non-empty one a header of
    // the program's count, its capacity its length and no owner, then its elements, a string's word its header in the
    // block and an array's word the copy's header of that array, an empty one 0; and a refusal at each allocation of
    // verify's, the copy's included, ends `refused` with nothing left, the block still the caller's.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, ARRAY_FUNCTIONS, 1, false, &program, &ARRAY_MEMORY));
    bytecode::rejection_t rejection = {};
    bytecode::verified_program_t verified = {};
    PYCO_SCRIPT_REQUIRE(context, bytecode::verify(context->allocator, &program, &rejection, &verified) == bytecode::verified_t::accepted);
    const bytecode::program_t *held = bytecode::program(&verified);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::array_count(held), 5u);
    const bytecode::array_header_t *numbers = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(bytecode::array_word(&verified, 0)));
    PYCO_SCRIPT_REQUIRE(context, numbers != nullptr);
    PYCO_SCRIPT_CHECK(context, numbers->count == bytecode::ARRAY_PROGRAMS && numbers->length == 3 && numbers->capacity == 3 && numbers->owner == nullptr);
    int32_t values[3] = {};
    memcpy(values, numbers->elements, sizeof(values));
    PYCO_SCRIPT_CHECK(context, values[0] == 1 && values[1] == 2 && values[2] == 3);
    PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::array_word(&verified, 2), uint64_t{0});
    const bytecode::array_header_t *texts = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(bytecode::array_word(&verified, 1)));
    PYCO_SCRIPT_REQUIRE(context, texts != nullptr);
    uint64_t words[2] = {};
    memcpy(words, texts->elements, sizeof(words));
    PYCO_SCRIPT_CHECK(context, words[0] == reinterpret_cast<uintptr_t>(bytecode::string(held, 0)) && words[1] == reinterpret_cast<uintptr_t>(bytecode::string(held, 1)));
    const bytecode::array_header_t *nested = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(bytecode::array_word(&verified, 3)));
    PYCO_SCRIPT_REQUIRE(context, nested != nullptr);
    memcpy(words, nested->elements, sizeof(words));
    PYCO_SCRIPT_CHECK(context, words[0] == bytecode::array_word(&verified, 0) && words[1] == 0);
    const bytecode::array_header_t *flags = reinterpret_cast<const bytecode::array_header_t *>(static_cast<uintptr_t>(bytecode::array_word(&verified, 4)));
    PYCO_SCRIPT_REQUIRE(context, flags != nullptr);
    PYCO_SCRIPT_CHECK(context, flags->length == 2 && flags->elements[0] == 1 && flags->elements[1] == 0);
    // Each element's address a multiple of 8, as a header's.
    PYCO_SCRIPT_CHECK(context, reinterpret_cast<uintptr_t>(numbers->elements) % 8 == 0 && reinterpret_cast<uintptr_t>(flags->elements) % 8 == 0);
    bytecode::destroy(&verified);
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 1000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = 0};
        bytecode::program_t built = {};
        if (!build_hand(core::allocator_of(&tracking), ARRAY_FUNCTIONS, 1, false, &built, &ARRAY_MEMORY))
        {
            clean = false;
            core::destroy(&tracking);
            break;
        }
        tracking.fail_at = core::allocation_count(&tracking) + refused;
        bytecode::verified_program_t made = {};
        bytecode::verified_t outcome = bytecode::verify(core::allocator_of(&tracking), &built, &rejection, &made);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        bool kept = reached ? outcome == bytecode::verified_t::refused && built.block != nullptr : outcome == bytecode::verified_t::accepted;
        if (outcome == bytecode::verified_t::accepted)
        {
            bytecode::destroy(&made);
        }
        else
        {
            bytecode::destroy(&built);
        }
        clean = kept && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!clean)
        {
            printf("refusing allocation %llu of verify's with arrays: verified %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(outcome));
        }
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-bytecode-tests: verify's refusal sweep with the program's arrays: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 1000);
}

// ---- the verifier's scratch (R19) ---------------------------------------------------------------------------------

// The worst shapes at a frame of 256, `count` long. `spread(n int32) int32`: a switch whose table names each of `count`
// one-word moves and the return after them, so every instruction begins a block. `calls() int32`: `count` calls of
// `one() int32` at the frame's top, each ending a block, built with `one` alone, its function 1.
static const uint32_t SPREAD = 2048;
static instruction_t SPREAD_CODE[SPREAD + 2];
static int32_t SPREAD_TABLE[SPREAD + 1];
static instruction_t CALLS_CODE[SPREAD + 1];
// A function of SLOTTED point slots, each its own block's whole write: its address, its zeroing and a branch on r0 to
// the next, so blocks and slots grow together (plans/005-data 01 R18).
static const uint32_t SLOTTED = 512;
static instruction_t SLOTTED_CODE[3 * SLOTTED + 1];
static bytecode::slot_t SLOTTED_SLOTS[SLOTTED];
// A function of the most slots, none touched, and BRANCHES blocks of a branch each, two words: a bit per slot per block
// would be 4 KiB a block, past the bound's 1,502 bytes for its two words (plans/005-data 01 R18).
static const uint32_t BRANCHES = 1024;
static instruction_t BRANCHY_CODE[BRANCHES + 1];
static bytecode::slot_t MOST_SLOTS[bytecode::SLOTS_MAXIMUM];
static const bytecode::slot_t ONE_POINT_SLOT[] = {{bytecode::slot_kind_t::memory, 0, 0}};
static const type_t BOOL_ONLY[] = {type_t::boolean};
static const instruction_t ONE[] = {
    {.opcode = opcode_t::load_immediate, .a = 0, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 1},
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};

static void _write_shapes()
{
    for (uint32_t slot = 0; slot < SLOTTED; slot++)
    {
        SLOTTED_SLOTS[slot] = {bytecode::slot_kind_t::memory, 0, 8 * slot};
        SLOTTED_CODE[3 * slot] = {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8 * slot};
        SLOTTED_CODE[3 * slot + 1] = {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0};
        SLOTTED_CODE[3 * slot + 2] = {.opcode = opcode_t::branch_true, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    }
    SLOTTED_CODE[3 * SLOTTED] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    for (uint32_t slot = 0; slot < bytecode::SLOTS_MAXIMUM; slot++)
    {
        MOST_SLOTS[slot] = {bytecode::slot_kind_t::memory, 0, 8 * slot};
    }
    for (uint32_t branch = 0; branch < BRANCHES; branch++)
    {
        BRANCHY_CODE[branch] = {.opcode = opcode_t::branch_true, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    }
    BRANCHY_CODE[BRANCHES] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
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
    // block at every word, near it, so the bound is the scratch's and not a guess above it. That shape holds a slot, so
    // the slots' dominance takes its scratch too (plans/005-data 01 R18); a shape grows blocks and slots together; and
    // one holds the most slots and a block every two words, where a bit per slot per block would pass the bound.
    _write_shapes();
    const hand_function_t functions[] = {
        {.name = "spread", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 256, .constants = {}, .table = {SPREAD_TABLE, SPREAD + 1}, .table_low = 0, .table_default = static_cast<int32_t>(SPREAD), .code = {SPREAD_CODE, SPREAD + 2}, .name_range = {},
         .modes = {}, .slots = {ONE_POINT_SLOT, 1}, .memory_size = 8},
        {.name = "calls", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 256, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLS_CODE, SPREAD + 1}, .name_range = {}},
        {.name = "one", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ONE, PYCO_SCRIPT_COUNT_OF(ONE)}, .name_range = {}},
        {.name = "slotted", .parameters = {BOOL_ONLY, 1}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SLOTTED_CODE, 3 * SLOTTED + 1}, .name_range = {},
         .modes = {}, .slots = {SLOTTED_SLOTS, SLOTTED}, .memory_size = 8 * SLOTTED},
        {.name = "branchy", .parameters = {BOOL_ONLY, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BRANCHY_CODE, BRANCHES + 1}, .name_range = {},
         .modes = {}, .slots = {MOST_SLOTS, bytecode::SLOTS_MAXIMUM}, .memory_size = 8 * bytecode::SLOTS_MAXIMUM},
    };
    struct shape_t
    {
        const char *name;
        uint32_t first;
        uint32_t count;
        uint64_t words;
        uint64_t entries;
        uint64_t tables;
        uint64_t slots;
        bool near;
    };
    const shape_t shapes[] = {
        {"a block at every word", 0, 1, 2 + SPREAD + 1, SPREAD + 2, 1, 1, true},
        {"a block at every call", 1, 2, 2 * SPREAD + 1, 0, 0, 0, false},
        {"a block and a slot every six words", 3, 1, 6 * SLOTTED + 1, 0, 0, SLOTTED, false},
        {"the most slots and a block every two words", 4, 1, 2 * BRANCHES + 1, 0, 0, bytecode::SLOTS_MAXIMUM, false},
    };
    for (const shape_t &shape : shapes)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, functions + shape.first, shape.count, false, &program, &STRUCT_MEMORY));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::rejection_t rejection = {};
        bool accepted = bytecode::verify(core::allocator_of(&tracking), &program, &rejection) == bytecode::verified_t::accepted;
        size_t peak = core::peak_bytes(&tracking);
        uint64_t bound = bytecode::verify_scratch_bound(shape.words, shape.entries, shape.tables, 2, 5, shape.slots); // STRUCT_MEMORY's 2 records and 5 fields
        bool within = accepted && peak <= bound && core::live_count(&tracking) == 0;
        bool near = !shape.near || static_cast<uint64_t>(peak) * 100 >= bound * 95;
        printf("pyco-script-bytecode-tests: the verifier's scratch, %s: %zu bytes for %llu words, %.1f a word, its bound %llu\n", shape.name, peak, static_cast<unsigned long long>(shape.words), static_cast<double>(peak) / static_cast<double>(shape.words),
               static_cast<unsigned long long>(bound));
        PYCO_SCRIPT_CHECK(context, within && near);
        core::destroy(&tracking);
        bytecode::destroy(&program);
    }
    // The text program's (plans/005-data 05 R25): its 10 forms counted, 4 bytes each, with its 7 records and 7 fields.
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, TEXT_FUNCTIONS, 1, false, &program, &TEXT_MEMORY));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::rejection_t rejection = {};
        bool accepted = bytecode::verify(core::allocator_of(&tracking), &program, &rejection) == bytecode::verified_t::accepted;
        uint64_t bound = bytecode::verify_scratch_bound(bytecode::function(&program, 0).code.count, 0, 0, 7, 7, 6, 10);
        PYCO_SCRIPT_CHECK(context, accepted && core::peak_bytes(&tracking) <= bound && core::live_count(&tracking) == 0);
        core::destroy(&tracking);
        bytecode::destroy(&program);
    }
    // The host program's (plans/007-boundary 01), whose forms are walked for the types it must list.
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, HOST_FUNCTIONS, 1, false, &program, &HOST_MEMORY));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::rejection_t rejection = {};
        bool accepted = bytecode::verify(core::allocator_of(&tracking), &program, &rejection) == bytecode::verified_t::accepted;
        PYCO_SCRIPT_CHECK(context, accepted && core::peak_bytes(&tracking) <= _scratch_bound_of(&program) && core::live_count(&tracking) == 0);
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

// ---- the slots' dominance on the blocks' and slots' axis (plans/005-data 01 R18) ------------------------------------

// `chained(go bool)` of `count` point slots, each its own block: its address, its zeroing, a load of the slot before
// it, written one block up, and a branch on r0 to the next. So blocks and slots grow together, the dominator tree is a
// chain `count` deep, and every read is judged against a write in a dominator. A walk per slot, or written bits per
// block, is `count` times `count`.
static bool _measure_chained(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t slot = 0; slot < count && kept; slot++)
    {
        uint32_t read = slot == 0 ? 0 : slot - 1;
        kept = core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::memory, 0, 8 * slot});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8 * slot});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::load_frame, .a = 2, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 8 * read});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::branch_true, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t function = {.name = "chained", .parameters = {BOOL_ONLY, 1}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code.data, code.count}, .name_range = {}, .modes = {}, .slots = {slots.data, slots.count}, .memory_size = 8 * count};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program, &STRUCT_MEMORY);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("chained at %u slots: %.*s at offset %u\n", count, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&slots);
    core::destroy(&code);
    return kept;
}

// `taker(p &point)` of `count` memory slots, its parameter's slot after them, and `giver()` of `count` calls of it,
// each passing the address of giver's one point. A call's address argument finds its parameter's slot at once, after
// the callee's memory slots; a search of the callee's slots at each call is `count` times `count`.
static const type_t ADDRESS_ONLY[] = {type_t::address};
static const bytecode::parameter_mode_t REFERENCE_ONLY[] = {bytecode::parameter_mode_t::reference};
static const instruction_t RETURN_ONLY[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};

static bool _measure_given(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t slot = 0; slot < count && kept; slot++)
    {
        kept = core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::memory, 0, 8 * slot});
    }
    kept = kept && core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::parameter, 0, 0});
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    for (uint32_t call = 0; call < count && kept; call++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::move, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::call, .a = 1, .b = 1, .c = 0, .d = 0, .word = 1});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t functions[] = {
        {.name = "giver", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code.data, code.count}, .name_range = {},
         .modes = {}, .slots = {ONE_POINT_SLOT, 1}, .memory_size = 8},
        {.name = "taker", .parameters = {ADDRESS_ONLY, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_ONLY, 1}, .name_range = {},
         .modes = {REFERENCE_ONLY, 1}, .slots = {slots.data, slots.count}, .memory_size = 8 * count},
    };
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, functions, 2, false, &program, &STRUCT_MEMORY);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("given at %u calls: %.*s at offset %u\n", count, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&slots);
    core::destroy(&code);
    return kept;
}

// The shapes of R21's growth: `count` reads of a record 64 deep, `count` constants of it, or a chain of 64 and `count`
// records refused at load. Each record holds the one before as its one field, the first an int32, all 4 bytes, so each
// access and each constant reaches its int32 through every level.
enum class _nesting_t
{
    accesses,
    constants,
    refused,
};

static bool _measure_nested(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    _nesting_t shape = *static_cast<const _nesting_t *>(user_data);
    uint32_t depth = shape == _nesting_t::refused ? bytecode::RECORD_DEPTH_MAXIMUM + count : bytecode::RECORD_DEPTH_MAXIMUM;
    core::array_t<uint32_t> fields = {.allocator = context->allocator};
    core::array_t<hand_record_t> records = {.allocator = context->allocator};
    core::array_t<uint32_t> values = {.allocator = context->allocator}; // each constant its own int32, each once
    core::array_t<hand_constant_t> constants = {.allocator = context->allocator};
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = core::push(&fields, static_cast<uint32_t>(type_t::int32));
    for (uint32_t record = 1; record < depth && kept; record++)
    {
        kept = core::push(&fields, bytecode::RECORD_BASE + record - 1);
    }
    for (uint32_t record = 0; record < depth && kept; record++)
    {
        kept = core::push(&records, hand_record_t{{fields.data + record, 1}});
    }
    for (uint32_t constant = 0; shape == _nesting_t::constants && constant < count && kept; constant++)
    {
        kept = core::push(&values, constant);
    }
    for (uint32_t constant = 0; shape == _nesting_t::constants && constant < count && kept; constant++)
    {
        kept = core::push(&constants, hand_constant_t{depth - 1, {reinterpret_cast<const uint8_t *>(values.data + constant), 4}});
    }
    const bytecode::slot_t slot[] = {{bytecode::slot_kind_t::memory, depth - 1, 0}};
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = (depth - 1) << 8});
    for (uint32_t read = 0; shape == _nesting_t::accesses && read < count && kept; read++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::load_frame, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t function = {.name = "nested", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = shape == _nesting_t::accesses ? 2u : 1u, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code.data, code.count}, .name_range = {}, .modes = {}, .slots = {slot, 1}, .memory_size = 4};
    const hand_memory_t memory = {{records.data, records.count}, {constants.data, constants.count}};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        kept = shape == _nesting_t::refused ? verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_depth : verified == bytecode::verified_t::accepted;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("nested at %u: verified %u, %.*s at offset %u\n", count, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    core::destroy(&constants);
    core::destroy(&values);
    core::destroy(&records);
    core::destroy(&fields);
    return kept;
}

// One record of `count` int32 fields, a slot of it, and a read of each field: each access finds its field among
// `count`.
static bool _measure_wide(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::array_t<uint32_t> fields = {.allocator = context->allocator};
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    for (uint32_t field = 0; field < count && kept; field++)
    {
        kept = core::push(&fields, static_cast<uint32_t>(type_t::int32));
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::load_frame, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 4 * field});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_record_t record[] = {{{fields.data, fields.count}}};
    const bytecode::slot_t slot[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const hand_function_t function = {.name = "wide", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code.data, code.count}, .name_range = {},
                                      .modes = {}, .slots = {slot, 1}, .memory_size = 4 * count};
    const hand_memory_t memory = {{record, 1}, {}};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("wide at %u fields: %.*s at offset %u\n", count, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    core::destroy(&fields);
    return kept;
}

// R36's nodes (plans/005-data 06 R36): `wide`, 129 int64s (1,032 bytes, past CONSTANT_INLINE_BYTES), and its constant;
// then, as `*shape` says, `count` constants of `holder` (a `wide` and an int64), each naming that node and holding its
// own int64, or one constant of a record of `count` `wide` fields, each a reference to that node. Each node's
// references are found by halving as the canonical walk reads through them, so both are linear in `count` and its log.
static bool _measure_nodes(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    bool many = *static_cast<const bool *>(user_data);
    uint32_t wide_fields[129] = {};
    for (uint32_t &field : wide_fields)
    {
        field = static_cast<uint32_t>(type_t::int64);
    }
    const uint32_t holder_fields[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int64)};
    core::array_t<uint32_t> many_fields = {.allocator = context->allocator};
    core::array_t<uint32_t> references = {.allocator = context->allocator};
    core::array_t<uint64_t> owns = {.allocator = context->allocator};
    core::array_t<hand_constant_t> constants = {.allocator = context->allocator};
    static const uint8_t WIDE_BYTES[1032] = {1};
    bool kept = core::push(&constants, hand_constant_t{0, {WIDE_BYTES, 1032}, {}});
    for (uint32_t index = 0; index < count && kept; index++)
    {
        kept = many ? core::push(&many_fields, bytecode::RECORD_BASE + 0) : core::push(&owns, uint64_t{index} + 1);
        kept = kept && core::push(&references, many ? 1032 * index : 0) && core::push(&references, 0u) && core::push(&references, 0u);
    }
    for (uint32_t index = 0; index < count && kept && !many; index++)
    {
        kept = core::push(&constants, hand_constant_t{1, {reinterpret_cast<const uint8_t *>(owns.data + index), 8}, {references.data + 3 * index, 3}});
    }
    kept = kept && (!many || core::push(&constants, hand_constant_t{2, {}, {references.data, references.count}}));
    const hand_record_t records[] = {{{wide_fields, 129}}, {{holder_fields, 2}}, {{many_fields.data, many_fields.count}}};
    const instruction_t nothing[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    const hand_memory_t memory = {.records = {records, many ? 3u : 2u}, .constants = {constants.data, constants.count}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &lone, 1, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("nodes at %u: %.*s\n", count, static_cast<int>(name.length), name.data);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&many_fields);
    core::destroy(&references);
    core::destroy(&owns);
    core::destroy(&constants);
    return kept;
}

void verifying_scales_linearly_in_nodes(test::context_t *context)
{
    // R36: the ladder's items are struct constants each naming one node, and then one constant's references, `verify`
    // alone timed.
    const bool shapes[2] = {false, true};
    const char *const names[2][1] = {{"verifying constants each naming a node"}, {"verifying a constant of many references"}};
    for (uint32_t shape = 0; shape < 2; shape++)
    {
        PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names[shape], 1, _measure_nodes, const_cast<bool *>(shapes + shape), 32000));
    }
}

// AQ180: `count` struct constants of `tail_enum { small(int32), big(count + 1 chunks of 128 int64s) }`, each its small
// case and the union's tail after it a zero run of about `count` KB. The canonical walk takes each run whole, so the
// verify is linear in `count`; read byte by byte, as at 06-2a's cut, it was `count` runs of `count` KB, quadratic.
static bool _measure_tails(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    uint32_t chunk_fields[128] = {};
    for (uint32_t &field : chunk_fields)
    {
        field = static_cast<uint32_t>(type_t::int64);
    }
    const uint32_t small_fields[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t cases[] = {bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 2};
    core::array_t<uint32_t> big_fields = {.allocator = context->allocator};
    core::array_t<uint32_t> references = {.allocator = context->allocator};
    core::array_t<uint8_t> owns = {.allocator = context->allocator};
    core::array_t<hand_constant_t> constants = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t index = 0; index <= count && kept; index++)
    {
        kept = core::push(&big_fields, bytecode::RECORD_BASE + 0);
    }
    // The enum: its tag, its union at 8 (the chunks' alignment), the small case's int32 at 8, the tail from 12.
    uint32_t tail = 8 + 1024 * (count + 1) - 12;
    for (uint32_t index = 0; index < count && kept; index++)
    {
        uint32_t value = index + 1;
        for (uint32_t byte = 0; byte < 12 && kept; byte++)
        {
            kept = core::push(&owns, static_cast<uint8_t>(byte < 8 ? 0 : value >> (8 * (byte - 8))));
        }
        kept = kept && core::push(&references, 12u) && core::push(&references, bytecode::MEMORY_CONSTANT_ZERO) && core::push(&references, tail);
    }
    for (uint32_t index = 0; index < count && kept; index++)
    {
        kept = core::push(&constants, hand_constant_t{3, {owns.data + 12 * index, 12}, {references.data + 3 * index, 3}});
    }
    const hand_record_t records[] = {{{chunk_fields, 128}}, {{small_fields, 1}}, {{big_fields.data, big_fields.count}}, {{cases, 2}, bytecode::record_kind_t::enumeration}};
    const instruction_t nothing[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    const hand_memory_t memory = {.records = {records, 4}, .constants = {constants.data, constants.count}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &lone, 1, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("zero runs at %u: %.*s\n", count, static_cast<int>(name.length), name.data);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&big_fields);
    core::destroy(&references);
    core::destroy(&owns);
    core::destroy(&constants);
    return kept;
}

void verifying_zero_runs_takes_each_whole(test::context_t *context)
{
    // AQ180: the ladder's items are constants each with a zero run of about the ladder's size in KB, `verify` alone
    // timed: linear, each run taken in one step however long.
    const char *const names[1] = {"verifying constants of a zero run growing with their count"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_tails, nullptr, 4000));
}

void struct_constant_forms_are_one(test::context_t *context)
{
    // AQ180 and AQ67's one form: an enum's union tail past its case's payload is a zero run exactly when it is past
    // CONSTANT_INLINE_BYTES, and its own bytes otherwise; a field is a node exactly when its record is past it.
    // Records: `wide` 129 int64s (1,032 bytes), `small` an int32, `tail_enum` { small, wide } (tag, union at 8, 1,040
    // bytes, so the small case's tail is 1,028 bytes), `mid` 64 int64s (512), `short_enum` { small, mid } (520, a tail
    // of 508), and `pair` { mid, int64 }.
    uint32_t wide_fields[129] = {};
    for (uint32_t &field : wide_fields)
    {
        field = static_cast<uint32_t>(type_t::int64);
    }
    uint32_t mid_fields[64] = {};
    for (uint32_t &field : mid_fields)
    {
        field = static_cast<uint32_t>(type_t::int64);
    }
    const uint32_t small_fields[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t tail_cases[] = {bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 0};
    const uint32_t short_cases[] = {bytecode::RECORD_BASE + 4, bytecode::RECORD_BASE + 3}; // a second `small`: a payload is one enum's
    const uint32_t pair_fields[] = {bytecode::RECORD_BASE + 3, static_cast<uint32_t>(type_t::int64)};
    // AQ181: `?wide` (1,032 bytes before its presence, then 7 of padding) and `?mid` (512), each over a payload of its
    // own.
    const uint32_t long_payload[] = {bytecode::RECORD_BASE + 7};
    const uint32_t short_payload[] = {bytecode::RECORD_BASE + 9};
    const hand_record_t records[] = {{{wide_fields, 129}}, {{small_fields, 1}}, {{tail_cases, 2}, bytecode::record_kind_t::enumeration}, {{mid_fields, 64}}, {{small_fields, 1}}, {{short_cases, 2}, bytecode::record_kind_t::enumeration}, {{pair_fields, 2}},
                                     {{wide_fields, 129}}, {{long_payload, 1}, bytecode::record_kind_t::optional}, {{mid_fields, 64}}, {{short_payload, 1}, bytecode::record_kind_t::optional}};
    static const uint8_t small_case[1040] = {0, 0, 0, 0, 0, 0, 0, 0, 5}; // tag 0, the small case's 5, then zeros
    static const uint8_t big_case[1040] = {1, 0, 0, 0, 0, 0, 0, 0, 7};   // tag 1, the wide's first int64 7, then zeros
    static const uint8_t mid_bytes[520] = {3};                           // a `mid` (512) or a `pair` (520), inline
    static const uint8_t pair_own[8] = {4};                              // a `pair`'s int64 beside its node
    static const uint8_t empty[1040] = {};                               // an empty optional's bytes, all zero
    struct variant_t
    {
        const char *name;
        uint32_t record;
        const uint8_t *bytes;
        uint32_t own;
        uint32_t reference[3];
        uint32_t references;
        bool node; // a `mid` constant first, the reference's node
        bool accepted;
    };
    const variant_t VARIANTS[] = {
        {"a small case's long tail as a zero run", 2, small_case, 12, {12, bytecode::MEMORY_CONSTANT_ZERO, 1028}, 1, false, true},
        // Of no reference, whole, its long tail its own bytes: the flat form (006/05 R16).
        {"a small case's long tail inline", 2, small_case, 1040, {}, 0, false, true},
        {"a zero run a word short of the tail", 2, small_case, 20, {12, bytecode::MEMORY_CONSTANT_ZERO, 1020}, 1, false, false},
        {"a zero run starting past the payload", 2, small_case, 16, {16, bytecode::MEMORY_CONSTANT_ZERO, 1024}, 1, false, false},
        {"the large case, its payload inline", 2, big_case, 1040, {}, 0, false, true},
        {"a short tail inline", 5, small_case, 520, {}, 0, false, true},
        {"a short tail as a zero run", 5, small_case, 12, {12, bytecode::MEMORY_CONSTANT_ZERO, 508}, 1, false, false},
        {"a field at most the inline bytes inline", 6, mid_bytes, 520, {}, 0, false, true},
        {"a field at most the inline bytes as a node", 6, pair_own, 8, {0, 0, 3}, 1, true, false},
        // AQ181: an empty optional's value before its presence, a zero run exactly when past the inline bytes.
        {"an empty optional's long value as a zero run", 8, empty, 8, {0, bytecode::MEMORY_CONSTANT_ZERO, 1032}, 1, false, true},
        {"an empty optional's long value inline", 8, empty, 1040, {}, 0, false, true},
        {"an empty optional's zero run a word short", 8, empty, 16, {0, bytecode::MEMORY_CONSTANT_ZERO, 1024}, 1, false, false},
        {"an empty optional's short value as a zero run", 10, empty, 8, {0, bytecode::MEMORY_CONSTANT_ZERO, 512}, 1, false, false},
        {"an empty optional's short value inline", 10, empty, 520, {}, 0, false, true},
    };
    const instruction_t nothing[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    for (const variant_t &variant : VARIANTS)
    {
        const hand_constant_t with_node[] = {{3, {mid_bytes, 512}, {}}, {variant.record, {variant.bytes, variant.own}, {variant.reference, 3 * variant.references}}};
        const hand_constant_t *constants = variant.node ? with_node : with_node + 1;
        const hand_memory_t memory = {.records = {records, 11}, .constants = {constants, variant.node ? 2u : 1u}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = variant.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::memory_constant;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("struct constant forms, %s: verified %u, %.*s\n", variant.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void verifying_scales_linearly_in_records(test::context_t *context)
{
    // R17: the ladder's items are a record's fields and the accesses to them together, `verify` alone timed.
    const char *const wide[1] = {"verifying accesses across a record of many fields"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, wide, 1, _measure_wide, nullptr, 32000));
    // R21: `count` reads, then `count` constants, of a record 64 deep, each reaching its int32 through every level, at
    // most 64 binary searches a read and 64 levels a constant; then a chain of 64 and `count` records, refused at
    // load.
    const _nesting_t shapes[3] = {_nesting_t::accesses, _nesting_t::constants, _nesting_t::refused};
    const char *const names[3][1] = {{"verifying reads of a record 64 deep"}, {"verifying constants of a record 64 deep"}, {"refusing a chain of records"}};
    const uint32_t counts[3] = {32000, 32000, 1000000}; // the refusal's linear work is little a record
    for (uint32_t shape = 0; shape < 3; shape++)
    {
        PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names[shape], 1, _measure_nested, const_cast<_nesting_t *>(shapes + shape), counts[shape]));
    }
}

// `returning(go bool)` of `count` memory slots, none touched, and `count` returns, each skipped while r0 holds: a
// return checking every slot for an unwritten result is `count` times `count`; the results' slots end the list.
static bool _measure_returns(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t slot = 0; slot < count && kept; slot++)
    {
        kept = core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::memory, 0, 8 * slot});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::branch_true, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1});
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t function = {.name = "returning", .parameters = {BOOL_ONLY, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code.data, code.count}, .name_range = {}, .modes = {}, .slots = {slots.data, slots.count}, .memory_size = 8 * count};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program, &STRUCT_MEMORY);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("returning at %u slots: %.*s at offset %u\n", count, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&slots);
    core::destroy(&code);
    return kept;
}

void verifying_scales_linearly_in_slots(test::context_t *context)
{
    // R18: the ladder's items are the blocks and slots together, 62, 500, 4,000 and 32,000, below the 32,763 a function
    // can refer to, `verify` alone timed. Then a callee's slots and the calls passing it an address together (R17's
    // call rules), and a function's slots and its returns together.
    const char *const chained[1] = {"verifying a slot a block, each read below its write"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, chained, 1, _measure_chained, nullptr, 32000));
    const char *const given[1] = {"verifying calls passing an address to a callee of many slots"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, given, 1, _measure_given, nullptr, 32000));
    const char *const returned[1] = {"verifying returns in a function of many slots"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, returned, 1, _measure_returns, nullptr, 32000));
}

// ---- the memory programs (plans/005-data 01 R12, R17, R18) ----------------------------------------------------------

namespace
{
    using bytecode::slot_kind_t;

    constexpr uint8_t INT32_TYPE = static_cast<uint8_t>(type_t::int32);

    instruction_t _i(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
    }

    const type_t BOOL_PARAMETER[] = {type_t::boolean};
    const type_t INT32_RESULT[] = {type_t::int32};
    const bytecode::slot_t ONE_POINT[] = {{slot_kind_t::memory, 0, 0}};

    // A function of one bool parameter in r0, a point at 0 of its memory, and an int32 result.
    hand_function_t _pointed(const char *name, const instruction_t *code, uint32_t count, uint32_t frame_size)
    {
        return {.name = name, .parameters = {BOOL_PARAMETER, 1}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = frame_size, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                .code = {code, count}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8};
    }

    // R18's cases: the point's whole writes against its reads, by dominance.
    // Both arms write it, and it is read after the merge, with no write before the branch: written on every path, but
    // by no write that dominates the read. This is where dominance and "written on every path" part (R18), and the rule
    // is the second (plans/008-speed 03 T18): accepted.
    const instruction_t ARMS[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 4), _i(opcode_t::copy_constant, 1, 0, 0, 0), _i(opcode_t::jump, 0, 0, 0, 2),
                                  _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // Its twin, zeroed before the branch, as the builder zeroes a struct ternary's slot: accepted.
    const instruction_t ARMS_ZEROED[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 4), _i(opcode_t::copy_constant, 1, 0, 0, 0), _i(opcode_t::jump, 0, 0, 0, 2),
                                         _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // Written in one arm and read in the other: a walk that never undoes its writes would take it as written.
    const instruction_t SIBLING[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 5), _i(opcode_t::copy_constant, 1, 0, 0, 0), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 5),
                                     _i(opcode_t::return_values, 2, 1, 0, 0), _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // Read before its write in the same block.
    const instruction_t EARLY[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // Written in a loop's body and read in its header, which the body does not dominate.
    const instruction_t LOOPED[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 5), _i(opcode_t::step, 0, 0, 0, 0),
                                    _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::jump, 0, 0, 0, static_cast<uint32_t>(-9)), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // A field stored before any whole write.
    const instruction_t STORED_FIRST[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 7), _i(opcode_t::store_frame, 2, INT32_TYPE, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0),
                                          _i(opcode_t::load_frame, 3, INT32_TYPE, 0, 0), _i(opcode_t::return_values, 3, 1, 0, 0)};
    // Read through a reference in one arm, the slot written only in the other.
    const instruction_t THROUGH_SIBLING[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 5), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 1),
                                             _i(opcode_t::return_values, 2, 1, 0, 0), _i(opcode_t::load_through, 2, 1, INT32_TYPE, 0), _i(opcode_t::return_values, 2, 1, 0, 0)};
    // Written two dominators up and read below them: accepted.
    const instruction_t FAR_ABOVE[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::branch_true, 0, 0, 0, 4), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 1),
                                       _i(opcode_t::jump, 0, 0, 0, 2), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 2), _i(opcode_t::branch_true, 0, 0, 0, 4), _i(opcode_t::load_immediate, 3, INT32_TYPE, 0, 3),
                                       _i(opcode_t::jump, 0, 0, 0, 2), _i(opcode_t::load_frame, 3, INT32_TYPE, 0, 0), _i(opcode_t::return_values, 3, 1, 0, 0)};

    // A struct result written in each arm and returned after the merge: (cond bool, result address) -> ().
    const type_t RESULT_PARAMETERS[] = {type_t::boolean, type_t::address};
    const bytecode::slot_t RESULT_SLOT[] = {{slot_kind_t::result, 0, 0}};
    const instruction_t RESULT_ARMS[] = {_i(opcode_t::branch_true, 0, 0, 0, 4), _i(opcode_t::copy_constant, 1, 0, 0, 0), _i(opcode_t::jump, 0, 0, 0, 2), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};

    // An argument's reference: `bump(&mutable q point)` zeroes q; `relay(&p point)` passes its read-only p; `paired()`
    // passes a pair for the point.
    const type_t ONE_ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t MUTABLE_MODE[] = {bytecode::parameter_mode_t::mutable_reference};
    const bytecode::parameter_mode_t READ_ONLY_MODE[] = {bytecode::parameter_mode_t::reference};
    const bytecode::slot_t ONE_PARAMETER[] = {{slot_kind_t::parameter, 0, 0}};
    const bytecode::slot_t ONE_PAIR[] = {{slot_kind_t::memory, 1, 0}};
    const instruction_t BUMP[] = {_i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t RELAY[] = {_i(opcode_t::call, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t PAIRED[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::copy_constant, 0, 0, 0, 1), _i(opcode_t::call, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};

    // The slots' and references' rules no patch of the base breaks alone: a memory slot after a parameter's; two
    // address parameters and one slot; a reference passed for an int32, returned, and added; and two references
    // joined, then read.
    const type_t TWO_ADDRESSES[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t TWO_READ_ONLY[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::reference};
    const bytecode::slot_t PARAMETER_THEN_POINT[] = {{slot_kind_t::parameter, 0, 0}, {slot_kind_t::memory, 0, 0}};
    const bytecode::slot_t TWO_POINTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 8}};
    const instruction_t RETURN_NOTHING[] = {_i(opcode_t::return_values, 0, 0, 0, 0)};
    const bytecode::slot_t POINT_AND_PAIR[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}};
    const instruction_t PAIR_INTO_POINT[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::address_of, 1, 0, 0, 8), _i(opcode_t::zero, 1, 0, 0, 1u << 8),
                                             _i(opcode_t::copy, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t POINT_INTO_PAIR[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::address_of, 1, 0, 0, 8), _i(opcode_t::zero, 1, 0, 0, 1u << 8),
                                             _i(opcode_t::copy, 1, 0, 0, 1u << 8), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t CONSTANT_THROUGH[] = {_i(opcode_t::copy_constant, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A point at 100, the last slot of its function, and the next function's address of 100, past its own one point:
    // no slot of its own, though the slot before its slots is at 100.
    const bytecode::slot_t POINT_AT_100[] = {{slot_kind_t::memory, 0, 100}};
    const instruction_t ADDRESS_AT_100[] = {_i(opcode_t::address_of, 0, 0, 0, 100), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t VALUE_FOR_AN_ADDRESS[] = {_i(opcode_t::load_immediate, 0, INT32_TYPE, 0, 7), _i(opcode_t::call, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t COPY_FROM_UNWRITTEN[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::address_of, 1, 0, 0, 8), _i(opcode_t::copy, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t WRITTEN_WITH_UNWRITTEN[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::address_of, 1, 0, 0, 8), _i(opcode_t::equal_records, 2, 0, 1, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t UNWRITTEN_WITH_WRITTEN[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::address_of, 1, 0, 0, 8), _i(opcode_t::equal_records, 2, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t STORED_THROUGH_FIRST[] = {_i(opcode_t::load_immediate, 1, INT32_TYPE, 0, 7), _i(opcode_t::store_through, 1, 0, INT32_TYPE, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t GIVE_A_REFERENCE[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::call, 0, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t RETURN_A_REFERENCE[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 1, 0, 0)};
    const instruction_t ADD_A_REFERENCE[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::add_int32, 1, 0, 0, 0), _i(opcode_t::return_values, 1, 1, 0, 0)};
    const instruction_t JOIN_TWO_REFERENCES[] = {_i(opcode_t::address_of, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::address_of, 2, 0, 0, 8), _i(opcode_t::zero, 2, 0, 0, 0),
                                                 _i(opcode_t::branch_true, 0, 0, 0, 3), _i(opcode_t::move, 3, 1, 0, 0), _i(opcode_t::jump, 0, 0, 0, 1), _i(opcode_t::move, 3, 2, 0, 0),
                                                 _i(opcode_t::zero, 3, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};

    struct memory_case_t
    {
        const char *name;
        hand_function_t functions[2];
        uint32_t count;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t function;
        uint32_t offset;
    };
} // namespace

void memory_rules_hold_on_their_own_programs(test::context_t *context)
{
    // R18's eight cases (plans/005-data 01), each rejected at its rule, function and offset unless it is accepted; then
    // the argument, slot and reference rules no patch of the base reaches; then a record of 2^31 bytes, which needs 29
    // records, and a constant's padding.
    const hand_function_t bump = {.name = "bump", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                  .code = {BUMP, 2}, .name_range = {}, .modes = {MUTABLE_MODE, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0};
    const memory_case_t CASES_HERE[] = {
        {"both arms write, read after the merge", {_pointed("arms", ARMS, 7, 3)}, 1, true, bytecode::rule_t::block_size, 0, 0},
        {"both arms write, zeroed before the branch", {_pointed("arms", ARMS_ZEROED, 8, 3)}, 1, true, bytecode::rule_t::block_size, 0, 0},
        {"written in one arm, read in the other", {_pointed("sibling", SIBLING, 7, 3)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 9},
        {"read before its write in its block", {_pointed("early", EARLY, 4, 3)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 2},
        {"written in a loop's body, read in its header", {_pointed("looped", LOOPED, 7, 3)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 2},
        {"a field stored before a whole write", {_pointed("stored", STORED_FIRST, 6, 4)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 4},
        {"read through a reference, written in a sibling", {_pointed("through", THROUGH_SIBLING, 7, 3)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 9},
        {"written two dominators up", {_pointed("far", FAR_ABOVE, 11, 4)}, 1, true, bytecode::rule_t::block_size, 0, 0},
        {"a result written in each arm",
         {{.name = "result", .parameters = {RESULT_PARAMETERS, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RESULT_ARMS, 5}, .name_range = {}, .modes = {},
           .slots = {RESULT_SLOT, 1}, .memory_size = 0}},
         1,
         true, // each way before the return has a write (T18)
         bytecode::rule_t::block_size,
         0,
         0},
        {"a read-only reference for `&mutable`",
         {bump,
          {.name = "relay", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RELAY, 2}, .name_range = {}, .modes = {READ_ONLY_MODE, 1},
           .slots = {ONE_PARAMETER, 1}, .memory_size = 0}},
         2,
         false,
         bytecode::rule_t::argument_reference,
         1,
         0},
        {"a pair for a point",
         {bump,
          {.name = "paired", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAIRED, 4}, .name_range = {}, .modes = {},
           .slots = {ONE_PAIR, 1}, .memory_size = 24}},
         2,
         false,
         bytecode::rule_t::argument_reference,
         1,
         4},
        {"a memory slot after a parameter's",
         {{.name = "after", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_NOTHING, 1}, .name_range = {},
           .modes = {READ_ONLY_MODE, 1}, .slots = {PARAMETER_THEN_POINT, 2}, .memory_size = 8}},
         1,
         false,
         bytecode::rule_t::record_slot,
         0,
         bytecode::NO_OFFSET},
        {"two address parameters, one slot",
         {{.name = "short", .parameters = {TWO_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_NOTHING, 1}, .name_range = {},
           .modes = {TWO_READ_ONLY, 2}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0}},
         1,
         false,
         bytecode::rule_t::record_slot,
         0,
         bytecode::NO_OFFSET},
        {"a reference passed for an int32",
         {{.name = "taker", .parameters = {INT32_RESULT, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_NOTHING, 1}, .name_range = {}},
          {.name = "giver", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {GIVE_A_REFERENCE, 4}, .name_range = {}, .modes = {},
           .slots = {ONE_POINT, 1}, .memory_size = 8}},
         2,
         false,
         bytecode::rule_t::reference_read,
         1,
         4},
        {"a reference returned",
         {{.name = "returned", .parameters = {}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_A_REFERENCE, 3}, .name_range = {},
           .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8}},
         1,
         false,
         bytecode::rule_t::reference_read,
         0,
         4},
        {"a reference added",
         {{.name = "added", .parameters = {}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ADD_A_REFERENCE, 4}, .name_range = {},
           .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8}},
         1,
         false,
         bytecode::rule_t::reference_read,
         0,
         4},
        {"a field stored through a result before its whole write",
         {{.name = "stored", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {STORED_THROUGH_FIRST, 4}, .name_range = {},
           .modes = {}, .slots = {RESULT_SLOT, 1}, .memory_size = 0}},
         1,
         false,
         bytecode::rule_t::slot_unwritten,
         0,
         2},
        {"a pair's point copied into a point",
         {{.name = "copied", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAIR_INTO_POINT, 6}, .name_range = {}, .modes = {},
           .slots = {POINT_AND_PAIR, 2}, .memory_size = 32}},
         1,
         true,
         bytecode::rule_t::block_size,
         0,
         0},
        {"a point copied into a pair",
         {{.name = "copied", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {POINT_INTO_PAIR, 6}, .name_range = {}, .modes = {},
           .slots = {POINT_AND_PAIR, 2}, .memory_size = 32}},
         1,
         false,
         bytecode::rule_t::reference_record,
         0,
         8},
        {"a zero through a read-only reference",
         {{.name = "zeroed", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BUMP, 2}, .name_range = {},
           .modes = {READ_ONLY_MODE, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0}},
         1,
         false,
         bytecode::rule_t::reference_mutable,
         0,
         0},
        {"a constant copied through a read-only reference",
         {{.name = "constant", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CONSTANT_THROUGH, 2}, .name_range = {},
           .modes = {READ_ONLY_MODE, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0}},
         1,
         false,
         bytecode::rule_t::reference_mutable,
         0,
         0},
        {"an address past every slot, where the previous function's last slot is",
         {{.name = "far", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURN_NOTHING, 1}, .name_range = {}, .modes = {},
           .slots = {POINT_AT_100, 1}, .memory_size = 108},
          {.name = "near", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ADDRESS_AT_100, 3}, .name_range = {}, .modes = {},
           .slots = {ONE_POINT, 1}, .memory_size = 8}},
         2,
         false,
         bytecode::rule_t::address_slot,
         1,
         0},
        {"a value passed for an address",
         {bump,
          {.name = "caller", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {VALUE_FOR_AN_ADDRESS, 3}, .name_range = {}}},
         2,
         false,
         bytecode::rule_t::reference_read,
         1,
         2},
        {"a copy from an unwritten slot",
         {{.name = "copied", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {COPY_FROM_UNWRITTEN, 5}, .name_range = {}, .modes = {},
           .slots = {TWO_POINTS, 2}, .memory_size = 16}},
         1,
         false,
         bytecode::rule_t::slot_unwritten,
         0,
         6},
        {"a written slot compared with an unwritten one",
         {{.name = "compared", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRITTEN_WITH_UNWRITTEN, 5}, .name_range = {}, .modes = {},
           .slots = {TWO_POINTS, 2}, .memory_size = 16}},
         1,
         false,
         bytecode::rule_t::slot_unwritten,
         0,
         6},
        {"an unwritten slot compared with a written one",
         {{.name = "compared", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {UNWRITTEN_WITH_WRITTEN, 5}, .name_range = {}, .modes = {},
           .slots = {TWO_POINTS, 2}, .memory_size = 16}},
         1,
         false,
         bytecode::rule_t::slot_unwritten,
         0,
         6},
        {"two references joined, then read",
         {{.name = "joined", .parameters = {BOOL_PARAMETER, 1}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {JOIN_TWO_REFERENCES, 10}, .name_range = {},
           .modes = {}, .slots = {TWO_POINTS, 2}, .memory_size = 16}},
         1,
         false,
         bytecode::rule_t::read_unset,
         0,
         14},
    };
    for (const memory_case_t &memory_case : CASES_HERE)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, memory_case.functions, memory_case.count, false, &program, &STRUCT_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = memory_case.accepted ? verified == bytecode::verified_t::accepted
                                         : verified == bytecode::verified_t::rejected && rejection.rule == memory_case.rule && rejection.function == memory_case.function && rejection.offset == memory_case.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", memory_case.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // A record of 2^31 bytes: an int64's record, then 28 each holding two of the one before.
    uint32_t chain[29][2] = {};
    hand_record_t records[29] = {};
    chain[0][0] = static_cast<uint32_t>(type_t::int64);
    records[0] = {{chain[0], 1}};
    for (uint32_t index = 1; index < 29; index++)
    {
        chain[index][0] = chain[index][1] = bytecode::RECORD_BASE + index - 1;
        records[index] = {{chain[index], 2}};
    }
    const hand_memory_t memory = {{records, 29}, {}};
    const instruction_t nothing[] = {_i(opcode_t::return_values, 0, 0, 0, 0)};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
    bytecode::rejection_t rejection = {};
    PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_size && rejection.function == bytecode::NO_FUNCTION);
    bytecode::destroy(&program);
    // A constant has one form (AQ67, AQ66's D): each of these, clean, is accepted, and with one byte changed,
    // memory_constant. Padding between fields; padding at the tail; an empty record's byte; a nested record's padding;
    // a nested bool of 2, which needs the walk to enter the nested record.
    {
        constexpr uint32_t RECORD = bytecode::RECORD_BASE;
        const uint32_t BYTE_THEN_INT[] = {static_cast<uint32_t>(type_t::uint8), static_cast<uint32_t>(type_t::int32)};
        const uint32_t INT_THEN_BYTE[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::uint8)};
        const uint32_t EMPTY_THEN_INT[] = {RECORD + 2, static_cast<uint32_t>(type_t::int32)};
        const uint32_t NESTED_THEN_INT64[] = {RECORD + 0, static_cast<uint32_t>(type_t::int64)};
        const uint32_t BOOL_ONLY_FIELD[] = {static_cast<uint32_t>(type_t::boolean)};
        const uint32_t INT_THEN_BOOLS[] = {static_cast<uint32_t>(type_t::int32), RECORD + 5};
        const hand_record_t shapes[] = {{{BYTE_THEN_INT, 2}}, {{INT_THEN_BYTE, 2}}, {{nullptr, 0}}, {{EMPTY_THEN_INT, 2}}, {{NESTED_THEN_INT64, 2}}, {{BOOL_ONLY_FIELD, 1}}, {{INT_THEN_BOOLS, 2}}};
        struct form_t
        {
            const char *name;
            uint32_t record;
            uint8_t bytes[16];
            uint32_t size;
            uint32_t changed;
            uint8_t value;
        };
        const form_t FORMS[] = {
            {"padding between fields", 0, {7, 0, 0, 0, 9, 0, 0, 0}, 8, 2, 1},
            {"padding at the tail", 1, {9, 0, 0, 0, 7, 0, 0, 0}, 8, 6, 1},
            {"an empty record's byte", 3, {0, 0, 0, 0, 9, 0, 0, 0}, 8, 0, 1},
            {"a nested record's padding", 4, {7, 0, 0, 0, 9, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0}, 16, 1, 1},
            {"a nested bool of 2", 6, {5, 0, 0, 0, 1, 0, 0, 0}, 8, 4, 2},
        };
        for (const form_t &form : FORMS)
        {
            for (uint32_t changed = 0; changed < 2; changed++)
            {
                const hand_constant_t constant[] = {{form.record, {form.bytes, form.size}}};
                const hand_memory_t shaped = {{shapes, PYCO_SCRIPT_COUNT_OF(shapes)}, {constant, 1}};
                bytecode::program_t form_program = {};
                PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &form_program, &shaped));
                if (changed == 1)
                {
                    _section<uint8_t>(&form_program, bytecode::_section_t::memory_bytes)[form.changed] = form.value;
                }
                bytecode::rejection_t refused = {};
                bytecode::verified_t verified = bytecode::verify(context->allocator, &form_program, &refused);
                bool held = changed == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::memory_constant;
                if (!held)
                {
                    core::string_view_t name = bytecode::rule_name(refused.rule);
                    printf("a constant, %s%s: verified %u, %.*s\n", form.name, changed == 1 ? ", changed" : "", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
                }
                PYCO_SCRIPT_CHECK(context, held);
                bytecode::destroy(&form_program);
            }
        }
    }
    // Two int32 constants, the second then made a 32-byte record's: its bytes would run past the section, which
    // memory_constant refuses before any of them is read.
    {
        const uint32_t ONE_INT32[] = {static_cast<uint32_t>(type_t::int32)};
        const uint32_t FOUR_INT64S[] = {static_cast<uint32_t>(type_t::int64), static_cast<uint32_t>(type_t::int64), static_cast<uint32_t>(type_t::int64), static_cast<uint32_t>(type_t::int64)};
        const hand_record_t two_records[] = {{{ONE_INT32, 1}}, {{FOUR_INT64S, 4}}};
        const uint8_t FIVE[] = {5, 0, 0, 0};
        const uint8_t SIX[] = {6, 0, 0, 0};
        const hand_constant_t two_constants[] = {{0, {FIVE, 4}}, {0, {SIX, 4}}};
        const hand_memory_t short_bytes = {{two_records, 2}, {two_constants, 2}};
        bytecode::program_t past_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &past_program, &short_bytes));
        uint32_t *entries = _section<uint32_t>(&past_program, bytecode::_section_t::memory_constants);
        entries[5] = 1;  // the second constant's record, five words a constant (06 R36)
        entries[7] = 32; // and its size
        bytecode::rejection_t refused = {};
        PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &past_program, &refused) == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::memory_constant);
        bytecode::destroy(&past_program);
    }
    // A constant whose size is not its record's, the program's one constant, so no later constant's place and no end
    // of the section refuses it, and its size alone does (AQ74): a point's 16 bytes, all zero, where the record's
    // walk finds every field canonical; and a point's none, at the block's end, which the size check refuses before
    // any read (its walk, without the check, stays inside the allocation's slack, where ASan sees nothing: AQ75).
    {
        const uint32_t TWO_INT32S[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
        const hand_record_t point_record[] = {{{TWO_INT32S, 2}}};
        const uint8_t SIXTEEN_ZEROS[16] = {};
        const hand_constant_t sized[][1] = {{{0, {SIXTEEN_ZEROS, 16}}}, {{0, {nullptr, 0}}}};
        const char *const SIZED_NAMES[] = {"a point's constant of 16 bytes", "a point's constant of no bytes"};
        for (uint32_t index = 0; index < 2; index++)
        {
            const hand_memory_t one_constant = {{point_record, 1}, {sized[index], 1}};
            bytecode::program_t sized_program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &sized_program, &one_constant));
            bytecode::rejection_t refused = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &sized_program, &refused);
            bool held = verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::memory_constant;
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(refused.rule);
                printf("%s: verified %u, %.*s\n", SIZED_NAMES[index], static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&sized_program);
        }
    }
    // Two constants of an int32's record, 4 bytes each, the second at 8: accepted; a byte of the padding between them
    // set, memory_constant.
    const uint32_t INT32_FIELD[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t int32_record[] = {{{INT32_FIELD, 1}}};
    const uint8_t SEVEN[] = {7, 0, 0, 0};
    const uint8_t EIGHT[] = {8, 0, 0, 0};
    const hand_constant_t padded_constants[] = {{0, {SEVEN, 4}}, {0, {EIGHT, 4}}};
    const hand_memory_t padded = {{int32_record, 1}, {padded_constants, 2}};
    for (uint32_t dirty = 0; dirty < 2; dirty++)
    {
        bytecode::program_t padded_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &padded_program, &padded));
        _section<uint8_t>(&padded_program, bytecode::_section_t::memory_bytes)[4] = static_cast<uint8_t>(dirty);
        bytecode::rejection_t refused = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &padded_program, &refused);
        PYCO_SCRIPT_CHECK(context, dirty == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::memory_constant);
        bytecode::destroy(&padded_program);
    }
    // A frame's memory of 2^31 bytes (R12): two slots of the chain's 2^30-byte record, built with its memory 8 bytes
    // short, the builder's own limit, then given the 2^31 its slots end at: record_memory, though it is their end.
    const bytecode::slot_t two_halves[] = {{slot_kind_t::memory, 27, 0}, {slot_kind_t::memory, 27, 1u << 30}};
    const hand_memory_t halves = {{records, 28}, {}};
    const hand_function_t whole = {.name = "whole", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {},
                                   .modes = {}, .slots = {two_halves, 2}, .memory_size = static_cast<uint32_t>(bytecode::MEMORY_BYTES_MAXIMUM - 7)};
    bytecode::program_t whole_program = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &whole, 1, false, &whole_program, &halves));
    _record(&whole_program, 0)->memory_size = 1u << 31;
    bytecode::rejection_t whole_rejection = {};
    PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &whole_program, &whole_rejection) == bytecode::verified_t::rejected && whole_rejection.rule == bytecode::rule_t::record_memory && whole_rejection.function == 0);
    bytecode::destroy(&whole_program);
    // R21: records nested 64 deep, each holding the one before as its one field, the first an int32's: accepted; 65,
    // record_depth.
    uint32_t nested[bytecode::RECORD_DEPTH_MAXIMUM + 1] = {};
    hand_record_t nesting[bytecode::RECORD_DEPTH_MAXIMUM + 1] = {};
    nested[0] = static_cast<uint32_t>(type_t::int32);
    for (uint32_t index = 0; index <= bytecode::RECORD_DEPTH_MAXIMUM; index++)
    {
        nested[index] = index == 0 ? nested[0] : bytecode::RECORD_BASE + index - 1;
        nesting[index] = {{nested + index, 1}};
    }
    for (uint32_t depth = bytecode::RECORD_DEPTH_MAXIMUM; depth <= bytecode::RECORD_DEPTH_MAXIMUM + 1; depth++)
    {
        const hand_memory_t deep = {{nesting, depth}, {}};
        bytecode::program_t nested_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &nested_program, &deep));
        bytecode::rejection_t refused = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &nested_program, &refused);
        bool held = depth > bytecode::RECORD_DEPTH_MAXIMUM ? verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::record_depth && refused.function == bytecode::NO_FUNCTION
                                                           : verified == bytecode::verified_t::accepted;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(refused.rule);
            printf("records %u deep: verified %u, %.*s\n", depth, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&nested_program);
    }
    // R20: SLOTS_MAXIMUM point slots, the last's mutable reference the states' top value, made and written through:
    // accepted; one slot more, record_slot, since its references would leave 16 bits and meet another state.
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    bool pushed = true;
    for (uint32_t slot = 0; slot <= bytecode::SLOTS_MAXIMUM && pushed; slot++)
    {
        pushed = core::push(&slots, bytecode::slot_t{slot_kind_t::memory, 0, 8 * slot});
    }
    PYCO_SCRIPT_REQUIRE(context, pushed);
    for (uint32_t count = bytecode::SLOTS_MAXIMUM; count <= bytecode::SLOTS_MAXIMUM + 1; count++)
    {
        const instruction_t last[] = {_i(opcode_t::address_of, 0, 0, 0, 8 * (count - 1)), _i(opcode_t::copy_constant, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
        const hand_function_t many = {.name = "many", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {last, 3}, .name_range = {},
                                      .modes = {}, .slots = {slots.data, count}, .memory_size = 8 * count};
        bytecode::program_t many_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &many, 1, false, &many_program, &STRUCT_MEMORY));
        bytecode::rejection_t refused = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &many_program, &refused);
        bool held = count > bytecode::SLOTS_MAXIMUM ? verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::record_slot && refused.function == 0 : verified == bytecode::verified_t::accepted;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(refused.rule);
            printf("%u slots: verified %u, %.*s at offset %u\n", count, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, refused.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&many_program);
    }
    core::destroy(&slots);
}

namespace
{
    // R22a's memory: STRUCT_MEMORY's point and pair, then a holder {pair, int32}, whose pair and the pair's point both
    // begin at 0.
    const uint32_t FIELD_POINT[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t FIELD_PAIR[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::float64), static_cast<uint32_t>(type_t::boolean)};
    const uint32_t FIELD_HOLDER[] = {bytecode::RECORD_BASE + 1, static_cast<uint32_t>(type_t::int32)};
    const hand_record_t FIELD_RECORDS[] = {{{FIELD_POINT, 2}}, {{FIELD_PAIR, 3}}, {{FIELD_HOLDER, 2}}};
    const hand_memory_t FIELD_MEMORY = {{FIELD_RECORDS, 3}, {}};

    const bytecode::slot_t ONE_HOLDER[] = {{slot_kind_t::memory, 2, 0}};
    const bytecode::slot_t PAIR_PARAMETER[] = {{slot_kind_t::parameter, 1, 0}};
    // A pair zeroed, its point's second int32 stored through the point's reference and read back.
    const instruction_t FIELD_READ_BACK[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 7),
                                             _i(opcode_t::store_through, 2, 1, INT32_TYPE, 4), _i(opcode_t::load_through, 3, 1, INT32_TYPE, 4), _i(opcode_t::return_values, 3, 1, 0, 0)};
    // A pair zeroed, its point passed to bump's `&mutable point`.
    const instruction_t FIELD_TO_MUTABLE[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::call, 1, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t INSIDE_A_FIELD[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 4), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t AT_A_SCALAR[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 8), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t POINT_ZEROED_AS_A_PAIR[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 1u << 8),
                                                    _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A holder's field at 0 is its pair, the shallowest record there: zeroed as a pair, accepted, and as the point that
    // the pair begins with, which leaves the rest of the pair as it was.
    const instruction_t HOLDER_AS_A_PAIR[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 2u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 1u << 8),
                                              _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t HOLDER_AS_A_POINT[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 2u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0u << 8),
                                               _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A read-only pair parameter's point zeroed.
    const instruction_t READ_ONLY_FIELD[] = {_i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A pair's point passed as made's result address.
    const instruction_t MADE[] = {_i(opcode_t::zero, 0, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    const instruction_t FIELD_FOR_A_RESULT[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::call, 1, 1, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A pair's point zeroed before the pair is written.
    const instruction_t FIELD_BEFORE_ITS_SLOT[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    // A written point copied into an unwritten pair's point.
    const bytecode::slot_t PAIR_AND_POINT[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 0, 24}};
    const instruction_t COPY_BEFORE_ITS_SLOT[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::address_of, 2, 0, 0, 24), _i(opcode_t::zero, 2, 0, 0, 0), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::copy, 1, 2, 0, 0),
                                                  _i(opcode_t::return_values, 0, 0, 0, 0)};
} // namespace

void field_references_hold_their_rules(test::context_t *context)
{
    // R22a (plans/005-data 01): a field's reference written through and read back, and passed for a `&mutable`; then
    // each of its rules broken alone, at its function and offset; then a path 64 deep; then the slots and field targets
    // at SLOTS_MAXIMUM and one past it.
    const hand_function_t bump = {.name = "bump", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                  .code = {BUMP, 2}, .name_range = {}, .modes = {MUTABLE_MODE, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0};
    auto pair_function = [](const char *name, const instruction_t *code, uint32_t count, uint32_t frame_size) -> hand_function_t {
        return {.name = name, .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = frame_size, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
                .slots = {ONE_PAIR, 1}, .memory_size = 24};
    };
    auto holder_function = [](const char *name, const instruction_t *code, uint32_t count) -> hand_function_t {
        return {.name = name, .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
                .slots = {ONE_HOLDER, 1}, .memory_size = 32};
    };
    const memory_case_t CASES_HERE[] = {
        {"a field written and read back",
         {{.name = "read", .parameters = {}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {FIELD_READ_BACK, 7}, .name_range = {}, .modes = {},
           .slots = {ONE_PAIR, 1}, .memory_size = 24}},
         1,
         true,
         bytecode::rule_t::block_size,
         0,
         0},
        {"a field for a `&mutable`", {bump, pair_function("given", FIELD_TO_MUTABLE, 5, 2)}, 2, true, bytecode::rule_t::block_size, 0, 0},
        {"a field's offset inside a field", {pair_function("inside", INSIDE_A_FIELD, 4, 2)}, 1, false, bytecode::rule_t::field_offset, 0, 4},
        {"a field's offset at a scalar", {pair_function("scalar", AT_A_SCALAR, 4, 2)}, 1, false, bytecode::rule_t::field_offset, 0, 4},
        {"a field's point zeroed as a pair", {pair_function("zeroed", POINT_ZEROED_AS_A_PAIR, 5, 2)}, 1, false, bytecode::rule_t::reference_record, 0, 6},
        {"a holder's field at 0 zeroed as its pair", {holder_function("pair", HOLDER_AS_A_PAIR, 5)}, 1, true, bytecode::rule_t::block_size, 0, 0},
        {"a holder's field at 0 zeroed as the pair's point", {holder_function("point", HOLDER_AS_A_POINT, 5)}, 1, true, bytecode::rule_t::block_size, 0, 0},
        {"a field of a read-only reference zeroed",
         {{.name = "read_only", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {READ_ONLY_FIELD, 3}, .name_range = {},
           .modes = {READ_ONLY_MODE, 1}, .slots = {PAIR_PARAMETER, 1}, .memory_size = 0}},
         1,
         false,
         bytecode::rule_t::reference_mutable,
         0,
         2},
        {"a field for a result's address",
         {{.name = "made", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {MADE, 2}, .name_range = {}, .modes = {},
           .slots = {RESULT_SLOT, 1}, .memory_size = 0},
          pair_function("maker", FIELD_FOR_A_RESULT, 5, 2)},
         2,
         false,
         bytecode::rule_t::field_result,
         1,
         6},
        {"a field zeroed before its slot is written", {pair_function("early", FIELD_BEFORE_ITS_SLOT, 4, 2)}, 1, false, bytecode::rule_t::slot_unwritten, 0, 4},
        {"a field copied into before its slot is written",
         {{.name = "copied", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {COPY_BEFORE_ITS_SLOT, 6}, .name_range = {}, .modes = {},
           .slots = {PAIR_AND_POINT, 2}, .memory_size = 32}},
         1,
         false,
         bytecode::rule_t::slot_unwritten,
         0,
         8},
    };
    for (const memory_case_t &memory_case : CASES_HERE)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, memory_case.functions, memory_case.count, false, &program, &FIELD_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = memory_case.accepted ? verified == bytecode::verified_t::accepted
                                         : verified == bytecode::verified_t::rejected && rejection.rule == memory_case.rule && rejection.function == memory_case.function && rejection.offset == memory_case.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", memory_case.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // A path 64 deep: records nested RECORD_DEPTH_MAXIMUM deep, each holding the one before at 0, the first an int32;
    // the deepest's slot zeroed, an address_field at 0 per level, each to the next record down, and the int32 stored
    // and read through the last: accepted.
    {
        constexpr uint32_t DEPTH = bytecode::RECORD_DEPTH_MAXIMUM;
        uint32_t nested[DEPTH] = {};
        hand_record_t nesting[DEPTH] = {};
        for (uint32_t index = 0; index < DEPTH; index++)
        {
            nested[index] = index == 0 ? static_cast<uint32_t>(type_t::int32) : bytecode::RECORD_BASE + index - 1;
            nesting[index] = {{nested + index, 1}};
        }
        const hand_memory_t deep = {{nesting, DEPTH}, {}};
        // address_of and zero, DEPTH - 1 address_fields, then the store, the load and the return.
        instruction_t code[2 + (DEPTH - 1) + 4] = {};
        uint32_t count = 0;
        code[count++] = _i(opcode_t::address_of, 0, 0, 0, 0);
        code[count++] = _i(opcode_t::zero, 0, 0, 0, (DEPTH - 1) << 8);
        for (uint32_t level = 0; level + 1 < DEPTH; level++)
        {
            code[count++] = _i(opcode_t::address_field, static_cast<uint8_t>((level + 1) % 2), static_cast<uint8_t>(level % 2), 0, 0);
        }
        uint8_t last = (DEPTH - 1) % 2;
        code[count++] = _i(opcode_t::load_immediate, 2, INT32_TYPE, 0, 7);
        code[count++] = _i(opcode_t::store_through, 2, last, INT32_TYPE, 0);
        code[count++] = _i(opcode_t::load_through, 2, last, INT32_TYPE, 0);
        code[count++] = _i(opcode_t::return_values, 2, 1, 0, 0);
        const bytecode::slot_t deepest[] = {{slot_kind_t::memory, DEPTH - 1, 0}};
        const hand_function_t path = {.name = "path", .parameters = {}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count},
                                      .name_range = {}, .modes = {}, .slots = {deepest, 1}, .memory_size = 4};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &path, 1, false, &program, &deep));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a path %u deep: verified %u, %.*s at offset %u\n", DEPTH, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
    // The cap covers slots and field targets together: a pair, then points to `count` slots, and the pair's point's
    // reference made and written through. SLOTS_MAXIMUM - 1 slots and the one target: accepted; SLOTS_MAXIMUM slots
    // and it, reference_targets at the address_field.
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    bool pushed = core::push(&slots, bytecode::slot_t{slot_kind_t::memory, 1, 0});
    for (uint32_t slot = 1; slot < bytecode::SLOTS_MAXIMUM && pushed; slot++)
    {
        pushed = core::push(&slots, bytecode::slot_t{slot_kind_t::memory, 0, 24 + 8 * (slot - 1)});
    }
    PYCO_SCRIPT_REQUIRE(context, pushed);
    const instruction_t one_target[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, 1u << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
    for (uint32_t count = bytecode::SLOTS_MAXIMUM - 1; count <= bytecode::SLOTS_MAXIMUM; count++)
    {
        const hand_function_t many = {.name = "many", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {one_target, 5}, .name_range = {},
                                      .modes = {}, .slots = {slots.data, count}, .memory_size = 24 + 8 * (count - 1)};
        bytecode::program_t many_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &many, 1, false, &many_program, &FIELD_MEMORY));
        bytecode::rejection_t refused = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &many_program, &refused);
        bool held = count == bytecode::SLOTS_MAXIMUM ? verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::reference_targets && refused.function == 0 && refused.offset == 4
                                                     : verified == bytecode::verified_t::accepted;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(refused.rule);
            printf("%u slots and a field target: verified %u, %.*s at offset %u\n", count, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, refused.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&many_program);
    }
    // The bytecode fuzz's seed at the cap, mutated (R22a): SLOTS_MAXIMUM - 1 slots, a duo {point, size} first, and its
    // point's reference made twice. A target is a slot, a record and its offset (06 R43, places exact to their
    // bytes): the first point's reference made twice is one target, and accepted; a line's second point and the duo's
    // size beside its point are each a new one, past the cap, reference_targets at the second address_field.
    {
        const uint32_t SIZE[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
        const uint32_t LINE[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 0};
        const uint32_t DUO[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 1};
        const hand_record_t records[] = {{{FIELD_POINT, 2}}, {{SIZE, 3}}, {{LINE, 2}}, {{DUO, 2}}};
        const hand_memory_t memory = {{records, 4}, {}};
        struct capped_case_t
        {
            uint32_t record;
            uint32_t size;
            uint32_t second;
            bool accepted;
        };
        const capped_case_t CAPPED[] = {{2, 16, 0, true}, {2, 16, 8, false}, {3, 20, 0, true}, {3, 20, 8, false}};
        for (const capped_case_t &capped_case : CAPPED)
        {
            core::array_t<bytecode::slot_t> capped = {.allocator = context->allocator};
            bool held = core::push(&capped, bytecode::slot_t{slot_kind_t::memory, capped_case.record, 0});
            for (uint32_t slot = 1; slot < bytecode::SLOTS_MAXIMUM - 1 && held; slot++)
            {
                held = core::push(&capped, bytecode::slot_t{slot_kind_t::memory, 0, capped_case.size + 8 * (slot - 1)});
            }
            PYCO_SCRIPT_REQUIRE(context, held);
            const instruction_t twice[] = {_i(opcode_t::address_of, 0, 0, 0, 0), _i(opcode_t::zero, 0, 0, 0, capped_case.record << 8), _i(opcode_t::address_field, 1, 0, 0, 0), _i(opcode_t::address_field, 2, 0, 0, capped_case.second),
                                           _i(opcode_t::zero, 1, 0, 0, 0), _i(opcode_t::return_values, 0, 0, 0, 0)};
            const hand_function_t function = {.name = "capped", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {twice, 6}, .name_range = {},
                                              .modes = {}, .slots = {capped.data, capped.count}, .memory_size = capped_case.size + 8 * (bytecode::SLOTS_MAXIMUM - 2)};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program, &memory));
            bytecode::rejection_t refused = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &refused);
            bool ok = capped_case.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && refused.rule == bytecode::rule_t::reference_targets && refused.offset == 6;
            if (!ok)
            {
                core::string_view_t name = bytecode::rule_name(refused.rule);
                printf("the capped seed, record %u, its second at %u: verified %u, %.*s at offset %u\n", capped_case.record, capped_case.second, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, refused.offset);
            }
            PYCO_SCRIPT_CHECK(context, ok);
            bytecode::destroy(&program);
            core::destroy(&capped);
        }
    }
    core::destroy(&slots);
}

void struct_constant_nodes_are_held(test::context_t *context)
{
    // A struct constant held by its structure (plans/005-data 06 R36): `wide`, 129 int64s (1,032 bytes, past
    // CONSTANT_INLINE_BYTES), and `holder`, a `wide` then an int64. Constant 0 is a `wide` whole; constant 1 a
    // `holder` whose `wide` is constant 0's node, its own bytes the int64 alone. Accepted; then each part of the rule
    // broken alone, each rejected by memory_constant: a reference to a node of another record, to itself, own bytes of
    // another count, a reference inside a field rather than at one, a zero run of no bytes, and (AQ180) a zero run over
    // a field, a scalar's or a record's. A field past the inline bytes held inline is the flat form, with no
    // reference in the constant (plans/006-abstraction 05 R16); beside a reference it is refused
    // (a_flat_constant_is_read_to_its_last_byte).
    uint32_t wide_fields[129] = {};
    for (uint32_t &field : wide_fields)
    {
        field = static_cast<uint32_t>(bytecode::type_t::int64);
    }
    const uint32_t holder_fields[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(bytecode::type_t::int64)};
    uint32_t unsigned_fields[129] = {};
    for (uint32_t &field : unsigned_fields)
    {
        field = static_cast<uint32_t>(bytecode::type_t::uint64);
    }
    const hand_record_t records[] = {{{wide_fields, 129}}, {{holder_fields, 2}}, {{unsigned_fields, 129}}};
    uint8_t wide_bytes[1032] = {};
    for (uint32_t field = 0; field < 129; field++)
    {
        wide_bytes[8 * field] = static_cast<uint8_t>(field + 1);
    }
    uint8_t own_bytes[1040] = {9}; // the variant's, apart from the holder's so the builder interns neither
    const uint8_t holder_bytes[8] = {7}; // the valid holder's
    struct variant_t
    {
        const char *name;
        uint32_t reference[6]; // one or two references
        uint32_t references;
        uint32_t own;
        bool accepted;
        bool later; // the holder first, naming the `wide` after it
    };
    const variant_t VARIANTS[] = {
        {"a node of its field's record", {0, 0, 0}, 1, 8, true, false},
        {"a node of another record", {0, 0, 1}, 1, 8, false, false},
        {"a node naming itself", {0, 3, 0}, 1, 8, false, false},
        {"a node after it", {0, 1, 0}, 1, 8, false, true},
        {"own bytes of another count", {0, 0, 0}, 1, 16, false, false},
        {"a reference inside a field", {8, 0, 0}, 1, 8, false, false},
        {"a zero run of no bytes", {0, bytecode::MEMORY_CONSTANT_ZERO, 0}, 1, 8, false, false},
        // Two references that overlap, and two out of offset order, the cover kept exact in count.
        {"two references that overlap", {0, 0, 0, 1028, bytecode::MEMORY_CONSTANT_ZERO, 8}, 2, 0, false, false},
        {"two references out of order", {1032, bytecode::MEMORY_CONSTANT_ZERO, 8, 0, 0, 0}, 2, 0, false, false},
        // A reference past its record's end, its own bytes counted as if inside.
        {"a reference past its record's end", {16, 0, 0}, 1, 8, false, false},
        // A reference of the constant's own record at 0, its whole size: an earlier node of the same record. The
        // canonical walk steps over a node only at a field of its record, and a field's record is strictly shallower
        // than its holder's, so this one is read into and refused, and every accepted chain of nodes steps down a
        // level of record depth, which the VM's stack of RECORD_DEPTH_MAXIMUM + 1 relies on.
        {"a node of its own record at its start", {0, 1, 1}, 1, 0, false, false},
        // A node of another record of the same size, the reference naming the field's: only the node's record refuses
        // it.
        {"a node of a record of the same size", {0, 2, 0}, 1, 8, false, false},
        // A zero run of no bytes before a node at the same offset, the cover exact: only the run's size refuses it.
        {"a zero run of no bytes beside a node", {0, bytecode::MEMORY_CONSTANT_ZERO, 0, 0, 0, 0}, 2, 8, false, false},
        // A zero run stands as an enum's union tail (AQ180) and, since R35's lowering (c), as a record field past the
        // inline bytes that is all zero, covering it exactly: its one form, since a node is never all zero. A word
        // short of the field, or over the int64, a scalar read inside it, it is refused.
        {"a zero run over a record field", {0, bytecode::MEMORY_CONSTANT_ZERO, 1032}, 1, 8, true, false},
        {"a zero run over a record field a word short", {0, bytecode::MEMORY_CONSTANT_ZERO, 1024}, 1, 16, false, false},
        {"a zero run over a scalar field", {0, 0, 0, 1032, bytecode::MEMORY_CONSTANT_ZERO, 8}, 2, 0, false, false},
        // The flat form (006/05 R16): every byte its own, and no reference.
        {"every field its own bytes, no reference", {}, 0, 1040, true, false},
    };
    const bytecode::instruction_t nothing[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    for (const variant_t &variant : VARIANTS)
    {
        // The `wide`, a `holder` of it, then the variant; or, `later`, the variant first, naming the `wide` after it.
        static const uint32_t FIRST[] = {0, 0, 0};
        static const uint32_t SECOND[] = {0, 1, 0};
        // A `wide` of uint64s third, a node of the same size as `wide`'s and of another record.
        const hand_constant_t in_order[] = {{0, {wide_bytes, 1032}, {}}, {1, {holder_bytes, 8}, {FIRST, 3}}, {2, {wide_bytes, 1032}, {}}, {1, {own_bytes, variant.own}, {variant.reference, 3 * variant.references}}};
        const hand_constant_t later[] = {{1, {own_bytes, variant.own}, {variant.reference, 3 * variant.references}}, {0, {wide_bytes, 1032}, {}}, {1, {holder_bytes, 8}, {SECOND, 3}}, {2, {wide_bytes, 1032}, {}}};
        const hand_constant_t *constants = variant.later ? later : in_order;
        const hand_memory_t memory = {.records = {records, 3}, .constants = {constants, 4}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = variant.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::memory_constant;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("struct constant nodes, %s: verified %u, %.*s\n", variant.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // A node is never all zero (R35's lowering, (c)): a `holder` naming an all-zero `wide` is refused, its field's one
    // form being a zero run, which the same holder with a run in its place is.
    static const uint8_t ZEROS[1032] = {};
    static const uint32_t NAMED[] = {0, 0, 0};
    static const uint32_t RUN[] = {0, bytecode::MEMORY_CONSTANT_ZERO, 1032};
    for (uint32_t trial = 0; trial < 2; trial++)
    {
        const hand_constant_t constants[] = {{0, {ZEROS, 1032}, {}}, {1, {holder_bytes, 8}, {trial == 0 ? NAMED : RUN, 3}}};
        const hand_memory_t memory = {.records = {records, 3}, .constants = {constants, 2}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial == 0 ? verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::memory_constant : verified == bytecode::verified_t::accepted;
        if (!held)
        {
            printf("struct constant nodes, %s: verified %u\n", trial == 0 ? "a node all zero named" : "its zero run instead", static_cast<uint32_t>(verified));
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // Read in place (plans/006-abstraction 05 R16): a constant whose bytes are its record's, whole, has a place, past
    // the inline bytes too, a flat one's among them, and one that names a node or a zero run has none,
    // `constant_place`.
    for (uint32_t trial = 0; trial < 4; trial++)
    {
        const hand_constant_t constants[] = {{0, {wide_bytes, 1032}, {}}, {1, {holder_bytes, 8}, {trial == 1 ? NAMED : RUN, 3}}, {1, {own_bytes, 1040}, {}}};
        const hand_memory_t memory = {.records = {records, 3}, .constants = {constants, 3}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}};
        const bytecode::instruction_t code[] = {
            {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = trial == 0 ? 0u : trial == 3 ? 2u : 1u},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t reader = {.name = "reader", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 2}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &reader, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial == 0 || trial == 3 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::constant_place && rejection.function == 0 && rejection.offset == 0;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a constant read in place, %s: verified %u, %.*s\n", trial == 0 ? "its bytes whole" : trial == 1 ? "naming a node" : trial == 2 ? "naming a zero run" : "flat", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

// A program of no code but a return, its constants and its array the ones a trial gives: whether the verifier accepts
// it, or refuses it by `rule`, as expected.
struct _flat_program_t
{
    test::context_t *context;
    core::view_t<const hand_record_t> records;
    core::view_t<const bytecode::signature_t> signatures;
    const hand_function_t *function;
};

static bool _flat_verdict(const _flat_program_t &flat, core::view_t<const hand_constant_t> constants, core::view_t<const hand_array_t> arrays, bool accepted, bytecode::rule_t rule)
{
    const hand_memory_t memory = {.records = flat.records, .constants = constants, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = arrays, .maps = {}, .signatures = flat.signatures};
    bytecode::program_t program = {};
    if (!build_unverified(flat.context->allocator, flat.function, 1, false, &program, &memory))
    {
        printf("a flat constant's program was not built\n");
        return false;
    }
    bytecode::rejection_t rejection = {};
    bytecode::verified_t verified = bytecode::verify(flat.context->allocator, &program, &rejection);
    bool held = accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == rule;
    if (!held)
    {
        core::string_view_t name = bytecode::rule_name(rejection.rule);
        printf("verified %u, %.*s, expected %s\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, accepted ? "accepted" : "refused");
    }
    bytecode::destroy(&program);
    return held;
}

void a_flat_constant_is_read_to_its_last_byte(test::context_t *context)
{
    // The flat form (plans/006-abstraction 05 R16): a constant of no reference holds its parts past
    // CONSTANT_INLINE_BYTES in its own bytes, which the node form leaves to a zero run or a node, so its walk reads
    // each byte of them. For each such part, all zero: accepted; and one byte of it set, its first, its middle and its
    // last: refused, as a struct constant (`memory_constant`) and as a program array's second element (`array_pool`).
    enum flat_record_t : uint32_t
    {
        FLAT_WIDE,           // 129 int64s, 1,032 bytes
        FLAT_PAYLOAD,        // a `wide`, an optional's payload
        FLAT_OPTIONAL,       // `?wide`
        FLAT_PADDED,         // 128 int64s and a uint8, 7 bytes of padding at its end
        FLAT_HOLDER,         // a `padded` and an int64
        FLAT_SMALL_CASE,     // an int32
        FLAT_WIDE_CASE,      // a `wide` and an int32
        FLAT_ENUMERATION,    // the two cases
        FLAT_INTERFACE,      // one member
        FLAT_HELD_PAYLOAD,   // an interface and a `wide`
        FLAT_HELD_OPTIONAL,  // an optional of it
        FLAT_PAIR,           // two `wide`s
        FLAT_BESIDE,         // a `?wide` and a `wide`
        FLAT_OUTER,          // a `holder` and an int64
        FLAT_AROUND,         // the enum and an int64
        FLAT_RECORDS,
    };
    constexpr uint32_t FLAT_BASE = bytecode::RECORD_BASE;
    constexpr uint32_t FLAT_INT64 = static_cast<uint32_t>(bytecode::type_t::int64);
    uint32_t wide_fields[129] = {};
    uint32_t padded_fields[129] = {};
    for (uint32_t field = 0; field < 129; field++)
    {
        wide_fields[field] = FLAT_INT64;
        padded_fields[field] = field < 128 ? FLAT_INT64 : static_cast<uint32_t>(bytecode::type_t::uint8);
    }
    const uint32_t payload[] = {FLAT_BASE + FLAT_WIDE};
    const uint32_t optional[] = {FLAT_BASE + FLAT_PAYLOAD};
    const uint32_t holder[] = {FLAT_BASE + FLAT_PADDED, FLAT_INT64};
    const uint32_t small_case[] = {static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t wide_case[] = {FLAT_BASE + FLAT_WIDE, static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t cases[] = {FLAT_BASE + FLAT_SMALL_CASE, FLAT_BASE + FLAT_WIDE_CASE};
    const uint32_t members[] = {0};
    const uint32_t held_payload[] = {FLAT_BASE + FLAT_INTERFACE, FLAT_BASE + FLAT_WIDE};
    const uint32_t held_optional[] = {FLAT_BASE + FLAT_HELD_PAYLOAD};
    const uint32_t pair[] = {FLAT_BASE + FLAT_WIDE, FLAT_BASE + FLAT_WIDE};
    const uint32_t beside[] = {FLAT_BASE + FLAT_OPTIONAL, FLAT_BASE + FLAT_WIDE};
    const uint32_t outer[] = {FLAT_BASE + FLAT_HOLDER, FLAT_INT64};
    const uint32_t around[] = {FLAT_BASE + FLAT_ENUMERATION, FLAT_INT64};
    const hand_record_t records[FLAT_RECORDS] = {{{wide_fields, 129}},
                                            {{payload, 1}},
                                            {{optional, 1}, bytecode::record_kind_t::optional, 0},
                                            {{padded_fields, 129}},
                                            {{holder, 2}},
                                            {{small_case, 1}},
                                            {{wide_case, 2}},
                                            {{cases, 2}, bytecode::record_kind_t::enumeration, 0},
                                            {{members, 1}, bytecode::record_kind_t::interface, 0},
                                            {{held_payload, 2}},
                                            {{held_optional, 1}, bytecode::record_kind_t::optional, 0},
                                            {{pair, 2}},
                                            {{beside, 2}},
                                            {{outer, 2}},
                                            {{around, 2}}};
    const bytecode::type_t one_int[] = {bytecode::type_t::int32};
    const bytecode::signature_t signatures[] = {{.parameters = {}, .modes = {}, .results = {one_int, 1}, .write_back_count = 0, .slots = {}}};
    const bytecode::instruction_t nothing[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    // Each record's size, from a program of the records alone.
    uint32_t sizes[FLAT_RECORDS] = {};
    {
        const hand_memory_t alone = {.records = {records, FLAT_RECORDS}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {signatures, 1}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &alone));
        bytecode::layout_t layouts[FLAT_RECORDS] = {};
        uint64_t offsets[512] = {};
        bytecode::lay_out_records(&program, layouts, offsets);
        for (uint32_t record = 0; record < FLAT_RECORDS; record++)
        {
            sizes[record] = static_cast<uint32_t>(layouts[record].size);
        }
        bytecode::destroy(&program);
    }
    PYCO_SCRIPT_REQUIRE(context, sizes[FLAT_WIDE] == 1032 && sizes[FLAT_OPTIONAL] == 1040 && sizes[FLAT_PADDED] == 1032 && sizes[FLAT_ENUMERATION] == 1048 && sizes[FLAT_HELD_OPTIONAL] == 1056 && sizes[FLAT_PAIR] == 2064);
    const _flat_program_t verdict = {context, {records, FLAT_RECORDS}, {signatures, 1}, &lone};
    struct part_t
    {
        const char *name;
        uint32_t record;
        uint32_t first; // the part's bytes, each of which must be zero
        uint32_t end;
    };
    const part_t PARTS[] = {
        {"an absent optional's value", FLAT_OPTIONAL, 0, 1032},
        {"an absent optional's value that holds an interface", FLAT_HELD_OPTIONAL, 0, 1048},
        {"an enum's bytes past its case's payload", FLAT_ENUMERATION, 12, 1048},
        {"the padding of a field past the inline bytes", FLAT_HOLDER, 1025, 1032},
    };
    static uint8_t bytes[2 * 1056] = {};
    for (const part_t &part : PARTS)
    {
        uint32_t size = sizes[part.record];
        PYCO_SCRIPT_REQUIRE(context, 2 * size <= sizeof(bytes) && part.end <= size);
        const uint32_t set[] = {UINT32_MAX, part.first, part.first + (part.end - part.first) / 2, part.end - 1};
        for (uint32_t at : set)
        {
            for (uint32_t element = 0; element < 2; element++)
            {
                // The constant's bytes, or the array's second element's, its first all zero.
                memset(bytes, 0, sizeof(bytes));
                if (at != UINT32_MAX)
                {
                    bytes[element * size + at] = 1;
                }
                const hand_constant_t constant[] = {{part.record, {bytes, size}, {}}};
                const hand_array_t array[] = {{FLAT_BASE + part.record, 2, {bytes, 2 * size}}};
                bytecode::rule_t rule = element == 0 ? bytecode::rule_t::memory_constant : bytecode::rule_t::array_pool;
                bool held = _flat_verdict(verdict, {constant, element == 0 ? 1u : 0u}, {array, element}, at == UINT32_MAX, rule);
                if (!held)
                {
                    printf("the flat form, %s, %s, byte %d\n", part.name, element == 0 ? "a constant" : "an array's element", static_cast<int>(at));
                }
                PYCO_SCRIPT_CHECK(context, held);
            }
        }
    }
    // The two forms never mix: a constant with one reference holds no other part past the inline bytes in its own, a
    // `wide` beside a node's or an absent optional's value beside one. And a constant that is flat has no node of
    // itself: an `outer` whose reference names the flat `holder` is refused, where the same by the node form's is
    // accepted. So is a value around the enum, flat by its zeros past its small case and by no field of it.
    memset(bytes, 0, sizeof(bytes));
    bytes[0] = 5;
    static uint8_t own[1048] = {};
    memset(own, 0, sizeof(own));
    own[0] = 3;
    const uint32_t FIRST_NODE[] = {0, 0, FLAT_WIDE};
    const uint32_t LAST_NODE[] = {1040, 0, FLAT_WIDE};
    const uint32_t PADDED_NODE[] = {0, 0, FLAT_PADDED};
    const uint32_t OUTER_NODE[] = {0, 1, FLAT_HOLDER};
    const hand_constant_t mixed_pair[] = {{FLAT_WIDE, {bytes, 1032}, {}}, {FLAT_PAIR, {own, 1032}, {FIRST_NODE, 3}}};
    const hand_constant_t mixed_optional[] = {{FLAT_WIDE, {bytes, 1032}, {}}, {FLAT_BESIDE, {bytes + 1032, 1040}, {LAST_NODE, 3}}};
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {mixed_pair, 2}, {}, false, bytecode::rule_t::memory_constant));
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {mixed_optional, 2}, {}, false, bytecode::rule_t::memory_constant));
    const hand_constant_t of_the_flat[] = {{FLAT_PADDED, {bytes, 1032}, {}}, {FLAT_HOLDER, {bytes, 1040}, {}}, {FLAT_OUTER, {own, 8}, {OUTER_NODE, 3}}};
    const hand_constant_t of_the_node[] = {{FLAT_PADDED, {bytes, 1032}, {}}, {FLAT_HOLDER, {own, 8}, {PADDED_NODE, 3}}, {FLAT_OUTER, {own, 8}, {OUTER_NODE, 3}}};
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {of_the_flat, 3}, {}, false, bytecode::rule_t::memory_constant));
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {of_the_node, 3}, {}, true, bytecode::rule_t::memory_constant));
    static uint8_t small_case_bytes[1048] = {};
    memset(small_case_bytes, 0, sizeof(small_case_bytes));
    small_case_bytes[8] = 1; // the case's int32, past its tag, 0
    const uint32_t ZEROS_NODE[] = {12, bytecode::MEMORY_CONSTANT_ZERO, 1036};
    const uint32_t AROUND_NODE[] = {0, 0, FLAT_ENUMERATION};
    const hand_constant_t around_the_flat[] = {{FLAT_ENUMERATION, {small_case_bytes, 1048}, {}}, {FLAT_AROUND, {own, 8}, {AROUND_NODE, 3}}};
    const hand_constant_t around_the_node[] = {{FLAT_ENUMERATION, {small_case_bytes, 12}, {ZEROS_NODE, 3}}, {FLAT_AROUND, {own, 8}, {AROUND_NODE, 3}}};
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {around_the_flat, 2}, {}, false, bytecode::rule_t::memory_constant));
    PYCO_SCRIPT_CHECK(context, _flat_verdict(verdict, {around_the_node, 2}, {}, true, bytecode::rule_t::memory_constant));
}

static bool _transfers(bytecode::format_t format)
{
    return format == bytecode::format_t::jump || format == bytecode::format_t::switch_table || format == bytecode::format_t::branch_short || format == bytecode::format_t::branch_registers ||
           format == bytecode::format_t::branch_registers_unless || format == bytecode::format_t::branch_bool || format == bytecode::format_t::branch_bool_unless || format == bytecode::format_t::round_registers ||
           format == bytecode::format_t::round_short || format == bytecode::format_t::round_array;
}

// Whether a call writes through its `argument`th argument, an address: a result's slot, or a `&mutable` parameter's, as
// the callee's signature says. Its non-memory slots stand in the order of its address parameters.
static bool _argument_written(core::view_t<const bytecode::type_t> parameters, core::view_t<const bytecode::parameter_mode_t> modes, core::view_t<const bytecode::slot_t> slots, uint32_t argument)
{
    uint32_t ordinal = 0;
    for (uint32_t before = 0; before < argument; before++)
    {
        ordinal += parameters.data[before] == bytecode::type_t::address ? 1 : 0;
    }
    for (uint32_t slot = 0; slot < slots.count; slot++)
    {
        if (slots.data[slot].kind != bytecode::slot_kind_t::memory && ordinal-- == 0)
        {
            return slots.data[slot].kind == bytecode::slot_kind_t::result || modes.data[argument] == bytecode::parameter_mode_t::mutable_reference;
        }
    }
    return true;
}

// Whether a row makes a reference of the one its `b` holds, read-only where that one is: a move, a field's, and an
// element's through a reference it only reads.
static bool _derives(opcode_t opcode)
{
    return opcode == opcode_t::move || opcode == opcode_t::address_field || (bytecode::opcode_info(opcode).format == bytecode::format_t::element_at && bytecode::opcode_info(opcode).writes == bytecode::writes_t::none);
}

// The verdict a constant's reference put in place of an `address_of` of register `held` at `from` must have, by the
// opcode table (plans/005-data 06 R41, plans/006-abstraction 05 R16): walking on in a straight line with every register
// that holds that reference or one made of it (`_derives`), the first row that writes through one, or moves from it
// (`written_references`), is refused, `reference_mutable`, and a call passing one to be written, `argument_reference`;
// none before no register holds one, or the function's end, and it is accepted. False when the walk meets a transfer of
// control or a call through a value, which it can't judge.
static bool _constant_verdict(const bytecode::program_t *program, const bytecode::function_t &shown, uint32_t from, uint8_t held, bool *refused, bytecode::rule_t *rule, uint32_t *at)
{
    *refused = false;
    bool holds[bytecode::FRAME_REGISTERS_MAXIMUM] = {};
    holds[held] = true;
    uint32_t words = 0;
    bytecode::instruction_t instruction = {};
    for (uint32_t offset = from; offset < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, offset, &instruction, &words); offset += words)
    {
        if (offset == from)
        {
            continue;
        }
        bytecode::format_t format = bytecode::opcode_info(instruction.opcode).format;
        bytecode::registers_t registers = {};
        bytecode::registers_of(instruction, &registers);
        for (uint32_t read = 0; read < registers.read_count && format == bytecode::format_t::call; read++)
        {
            bytecode::function_t callee = bytecode::function(program, instruction.word);
            if (holds[registers.reads[read]] && _argument_written(callee.parameters, callee.modes, callee.slots, registers.reads[read] - instruction.a))
            {
                *refused = true;
                *rule = bytecode::rule_t::argument_reference;
                *at = offset;
                return true;
            }
        }
        uint8_t written[2] = {};
        uint32_t written_count = bytecode::written_references(instruction, written);
        for (uint32_t write = 0; write < written_count; write++)
        {
            if (holds[written[write]])
            {
                *refused = true;
                *rule = bytecode::rule_t::reference_mutable;
                *at = offset;
                return true;
            }
        }
        if (_transfers(format) || format == bytecode::format_t::call_function || format == bytecode::format_t::member_call)
        {
            return false;
        }
        bool derived = _derives(instruction.opcode) && holds[instruction.b];
        for (uint32_t write = 0; write < registers.write_count; write++)
        {
            holds[registers.writes[write]] = derived;
        }
        bool any = false;
        for (bool one : holds)
        {
            any = any || one;
        }
        if (!any || format == bytecode::format_t::return_values || format == bytecode::format_t::trap)
        {
            return true;
        }
    }
    return true;
}

namespace
{
    struct _constant_base_t
    {
        const hand_function_t *functions;
        uint32_t count;
        const hand_memory_t *memory;
    };

    // The hand programs whose functions hold the rows that write through a reference (R41) or read a record through
    // one (006/05 R16), each accepted.
    // An optional's value bound for writing (006/05, AQ626), in OPTIONAL_MEMORY's records: s0 from constant 0, its
    // value's reference made and the value's y loaded through it.
    const type_t STEPPED_RESULTS[] = {type_t::int32};
    const bytecode::slot_t STEPPED_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}};
    const bytecode::instruction_t STEPPED_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::optional_value_mutable, .a = 2, .b = 1, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_through, .a = 0, .b = 2, .c = static_cast<uint8_t>(type_t::int32), .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t STEPPED_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {STEPPED_RESULTS, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {STEPPED_CODE, PYCO_SCRIPT_COUNT_OF(STEPPED_CODE)}, .name_range = {}, .modes = {}, .slots = {STEPPED_SLOTS, 1}, .memory_size = 12},
    };

    const _constant_base_t CONSTANT_BASES[] = {{STRING_FUNCTIONS, 2, &STRING_MEMORY},      {ARRAY_FUNCTIONS, 1, &ARRAY_MEMORY}, {ARRAY_STRING_FUNCTIONS, 1, &ARRAY_STRING_MEMORY}, {EMPTY_STRING_FUNCTIONS, 1, &EMPTY_STRING_MEMORY},
                                               {TEXT_FUNCTIONS, 1, &TEXT_MEMORY},          {&MESSAGE_FUNCTIONS[0], 1, &TEXT_MEMORY}, {METHOD_FUNCTIONS, 1, &METHOD_MEMORY},
                                               {FIXED_COUNTED_FUNCTIONS, 1, &FIXED_COUNTED_MEMORY}, {STRUCT_FUNCTIONS, 2, &STRUCT_MEMORY}, {ENUM_FUNCTIONS, 1, &ENUM_MEMORY},
                                               {OPTIONAL_FUNCTIONS, 1, &OPTIONAL_MEMORY},  {STEPPED_FUNCTIONS, 1, &OPTIONAL_MEMORY},  {FIXED_FUNCTIONS, 1, &FIXED_MEMORY},      {VECTOR_FUNCTIONS, 1, &VECTOR_MEMORY},
                                               {MAP_FUNCTIONS, 1, &MAP_MEMORY},            {HOST_FUNCTIONS, 1, &HOST_MEMORY}};

    // The all-zero constant of any record of theirs that may be one.
    static const uint8_t EMPTY_BYTES[bytecode::CONSTANT_INLINE_BYTES] = {};
} // namespace

void no_writer_takes_a_constants_place(test::context_t *context)
{
    // R41 and 006/05 R16, by the opcode table and not by a list. First, every `address_of` of a memory slot in the hand
    // programs made in turn the reference of each constant of its record that has a place: the verdict the table gives
    // (`_constant_verdict`), refused at the first row that writes through it, moves from it or passes it to be written,
    // else accepted. Then, before each row that reads a reference to a slot, that register made a program constant's
    // reference of the slot's record, an all-zero one added to the program's constants for each record that may be
    // one: refused at that row where its `writes` writes through it or moves from it (`written_references`),
    // `reference_mutable`, or `argument_reference` at a call that passes it for a `&mutable` parameter or a result, and
    // accepted at every other row. The rows refused are listed, and each of the table's kinds of `writes` but none is
    // met.
    uint32_t patches = 0;
    uint32_t refused = 0;
    uint32_t accepted = 0;
    uint32_t unjudged = 0;
    for (const _constant_base_t &base : CONSTANT_BASES)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, base.functions, base.count, false, &program, base.memory));
        bytecode::rejection_t rejection = {};
        for (uint32_t function = 0; function < base.count; function++)
        {
            bytecode::function_t shown = bytecode::function(&program, function);
            uint32_t words = 0;
            bytecode::instruction_t instruction = {};
            for (uint32_t offset = 0; offset < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, offset, &instruction, &words); offset += words)
            {
                uint32_t record = UINT32_MAX;
                for (uint32_t slot = 0; slot < shown.slots.count && instruction.opcode == opcode_t::address_of; slot++)
                {
                    const bytecode::slot_t &row = shown.slots.data[slot];
                    record = row.kind == bytecode::slot_kind_t::memory && row.place == instruction.word ? row.record : record;
                }
                for (uint32_t constant = 0; constant < bytecode::memory_constant_count(&program) && record != UINT32_MAX; constant++)
                {
                    bytecode::memory_constant_t held = bytecode::memory_constant(&program, constant);
                    if (held.record != record || !bytecode::constant_placed(held))
                    {
                        continue;
                    }
                    patches++;
                    bool expected_refused = false;
                    bytecode::rule_t expected_rule = bytecode::rule_t::block_size;
                    uint32_t expected_at = 0;
                    if (!_constant_verdict(&program, shown, offset, instruction.a, &expected_refused, &expected_rule, &expected_at))
                    {
                        unjudged++;
                        continue;
                    }
                    bytecode::program_t patched = {};
                    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, base.functions, base.count, false, &patched, base.memory));
                    uint32_t encoded[2] = {};
                    PYCO_SCRIPT_UNUSED(bytecode::encode({.opcode = opcode_t::constant_address, .a = instruction.a, .b = 0, .c = 0, .d = 0, .word = constant}, encoded));
                    _code(&patched, function)[offset] = encoded[0];
                    _code(&patched, function)[offset + 1] = encoded[1];
                    bytecode::verified_t verified = bytecode::verify(context->allocator, &patched, &rejection);
                    bool held_verdict = expected_refused ? verified == bytecode::verified_t::rejected && rejection.rule == expected_rule && rejection.function == function && rejection.offset == expected_at
                                                         : verified == bytecode::verified_t::accepted;
                    if (!held_verdict)
                    {
                        core::string_view_t name = bytecode::rule_name(rejection.rule);
                        printf("constant %u read in place at function %u, offset %u: verified %u, %.*s at %u, expected %s at %u\n", constant, function, offset, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset,
                               expected_refused ? "refused" : "accepted", expected_at);
                    }
                    PYCO_SCRIPT_CHECK(context, held_verdict);
                    refused += expected_refused ? 1 : 0;
                    accepted += expected_refused ? 0 : 1;
                    bytecode::destroy(&patched);
                }
            }
        }
        bytecode::destroy(&program);
    }
    PYCO_SCRIPT_CHECK(context, refused > 0 && accepted > 0);
    printf("pyco-script-bytecode-tests: a constant's place for an address: %u patches, %u refused, %u accepted, %u not judged\n", patches, refused, accepted, unjudged);
    // Then each reference operand on its own.
    uint32_t by_writes[static_cast<uint32_t>(bytecode::writes_t::method) + 1] = {};
    uint32_t arguments = 0;
    uint32_t operands = 0;
    uint32_t read_only = 0;
    uint32_t evaluated = 0;
    uint32_t skipped = 0;
    bool rows[512] = {};
    bool read_rows[512] = {};
    for (const _constant_base_t &base : CONSTANT_BASES)
    {
        // The base's constants, then an all-zero one for each record that may be one.
        core::array_t<hand_constant_t> constants = {.allocator = context->allocator};
        core::array_t<uint32_t> empty_of = {.allocator = context->allocator}; // a record's empty constant, or UINT32_MAX
        for (uint32_t index = 0; index < base.memory->constants.count; index++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&constants, base.memory->constants.data[index]));
        }
        bytecode::program_t plain = {}; // the base as it is, whose records' sizes and callees' signatures are read
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, base.functions, base.count, false, &plain, base.memory));
        core::array_t<bytecode::layout_t> layouts = {.allocator = context->allocator};
        core::array_t<uint64_t> offsets = {.allocator = context->allocator};
        uint32_t fields = 0;
        for (uint32_t index = 0; index < bytecode::record_count(&plain); index++)
        {
            fields += bytecode::record(&plain, index).fields.count;
        }
        PYCO_SCRIPT_REQUIRE(context, core::resize(&layouts, bytecode::record_count(&plain)) && core::resize(&offsets, fields));
        bytecode::lay_out_records(&plain, layouts.data, offsets.data);
        for (uint32_t index = 0; index < layouts.count; index++)
        {
            uint64_t size = layouts.data[index].size;
            bool held = bytecode::record_may_be_constant(bytecode::record_shape(bytecode::record(&plain, index).kind)) && size <= sizeof(EMPTY_BYTES);
            // The base's own, where it has one, since the builder keeps equal constants once.
            uint32_t own = UINT32_MAX;
            for (uint32_t constant = 0; constant < base.memory->constants.count && held; constant++)
            {
                const hand_constant_t &given = base.memory->constants.data[constant];
                own = given.record == index && given.references.count == 0 && given.bytes.count == size && memcmp(given.bytes.data, EMPTY_BYTES, size) == 0 ? constant : own;
            }
            PYCO_SCRIPT_REQUIRE(context, core::push(&empty_of, !held ? UINT32_MAX : own != UINT32_MAX ? own : constants.count));
            PYCO_SCRIPT_REQUIRE(context, !held || own != UINT32_MAX || core::push(&constants, hand_constant_t{.record = index, .bytes = {EMPTY_BYTES, static_cast<uint32_t>(size)}, .references = {}}));
        }
        core::destroy(&offsets);
        core::destroy(&layouts);
        hand_memory_t memory = *base.memory;
        memory.constants = {constants.data, constants.count};
        core::array_t<hand_function_t> functions = {.allocator = context->allocator};
        core::array_t<bytecode::instruction_t> code = {.allocator = context->allocator};
        for (uint32_t index = 0; index < base.count; index++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&functions, base.functions[index]));
        }
        for (uint32_t function = 0; function < base.count; function++)
        {
            const hand_function_t &hand = base.functions[function];
            bool straight = true;
            for (uint32_t index = 0; index < hand.code.count; index++)
            {
                straight = straight && !_transfers(bytecode::opcode_info(hand.code.data[index].opcode).format);
            }
            // Each register's slot record as the latest `address_of` of it gives it, in a straight line.
            uint32_t held[bytecode::FRAME_REGISTERS_MAXIMUM] = {};
            uint32_t place_of[bytecode::FRAME_REGISTERS_MAXIMUM] = {}; // the slot's place, for an `address_of` again
            for (uint32_t register_index = 0; register_index < bytecode::FRAME_REGISTERS_MAXIMUM; register_index++)
            {
                held[register_index] = UINT32_MAX;
            }
            for (uint32_t index = 0; index < hand.code.count && straight; index++)
            {
                const bytecode::instruction_t &row = hand.code.data[index];
                bytecode::format_t format = bytecode::opcode_info(row.opcode).format;
                uint8_t written[2] = {};
                uint32_t written_count = bytecode::written_references(row, written);
                // Every register the row reads that holds a reference, each once: a call's arguments, refused; any
                // other row's, refused where the table says the row writes through it or moves from it, and else
                // accepted, which the evaluator then runs.
                uint8_t taken[bytecode::FRAME_REGISTERS_MAXIMUM] = {};
                uint32_t taken_count = 0;
                bytecode::registers_t reads = {};
                bytecode::registers_of(row, &reads);
                for (uint32_t read = 0; read < reads.read_count; read++)
                {
                    bool seen = false;
                    for (uint32_t take = 0; take < taken_count; take++)
                    {
                        seen = seen || taken[take] == reads.reads[read];
                    }
                    if (!seen && held[reads.reads[read]] != UINT32_MAX)
                    {
                        taken[taken_count++] = reads.reads[read];
                    }
                }
                for (uint32_t take = 0; take < taken_count; take++)
                {
                    uint32_t record = held[taken[take]];
                    if (empty_of.data[record] == UINT32_MAX)
                    {
                        skipped++;
                        continue; // a record that is no constant's
                    }
                    bool through = false;
                    for (uint32_t write = 0; write < written_count; write++)
                    {
                        through = through || written[write] == taken[take];
                    }
                    bytecode::function_t callee = format == bytecode::format_t::call ? bytecode::function(&plain, row.word) : bytecode::function_t{};
                    bool passed = format == bytecode::format_t::call && _argument_written(callee.parameters, callee.modes, callee.slots, taken[take] - row.a);
                    bool refusing = passed || through;
                    // A vector's row takes its destination and its operands by one rule.
                    bool vector = format == bytecode::format_t::vector;
                    bytecode::rule_t expected = passed ? bytecode::rule_t::argument_reference : vector ? bytecode::rule_t::reference_read : bytecode::rule_t::reference_mutable;
                    // The constant's reference loaded into the register right before the row, and where the row only
                    // reads it and writes no other value into it, the slot's reference again right after; a row that
                    // makes a reference of it run again there, so the rows after it have the slot's.
                    bytecode::registers_t writes = {};
                    bytecode::registers_of(row, &writes);
                    bool again = !refusing && _derives(row.opcode);
                    bool restored = !refusing && index + 1 < hand.code.count; // none after a function's last row
                    for (uint32_t write = 0; write < writes.write_count; write++)
                    {
                        restored = restored && (again || writes.writes[write] != taken[take]);
                    }
                    core::clear(&code);
                    for (uint32_t copied = 0; copied < hand.code.count; copied++)
                    {
                        PYCO_SCRIPT_REQUIRE(context, copied != index || core::push(&code, bytecode::instruction_t{.opcode = opcode_t::constant_address, .a = taken[take], .b = 0, .c = 0, .d = 0, .word = empty_of.data[record]}));
                        PYCO_SCRIPT_REQUIRE(context, core::push(&code, hand.code.data[copied]));
                        PYCO_SCRIPT_REQUIRE(context, copied != index || !restored || core::push(&code, bytecode::instruction_t{.opcode = opcode_t::address_of, .a = taken[take], .b = 0, .c = 0, .d = 0, .word = place_of[taken[take]]}));
                        PYCO_SCRIPT_REQUIRE(context, copied != index || !restored || !again || core::push(&code, hand.code.data[copied]));
                    }
                    functions.data[function].code = {code.data, code.count};
                    bytecode::program_t patched = {};
                    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions.data, functions.count, false, &patched, &memory));
                    uint32_t at = 0;
                    bytecode::function_t shown = bytecode::function(&patched, function);
                    uint32_t words = 0;
                    bytecode::instruction_t decoded = {};
                    for (uint32_t counted = 0; counted <= index && bytecode::decode(shown.code.data, shown.code.count, at, &decoded, &words); counted++)
                    {
                        at += words; // past the rows before it and the constant's reference's
                    }
                    bytecode::rejection_t rejection = {};
                    bytecode::verified_t verified = bytecode::verify(context->allocator, &patched, &rejection);
                    bool named = refusing ? verified == bytecode::verified_t::rejected && rejection.rule == expected && rejection.function == function && rejection.offset == at : verified == bytecode::verified_t::accepted;
                    if (!named)
                    {
                        core::string_view_t name = bytecode::rule_name(rejection.rule);
                        core::string_view_t row_name = bytecode::opcode_info(row.opcode).name;
                        printf("a constant for r%u of %.*s at function %u, offset %u, %s expected: verified %u, %.*s at %u\n", taken[take], static_cast<int>(row_name.length), row_name.data, function, at, refusing ? "refused" : "accepted",
                               static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
                    }
                    PYCO_SCRIPT_CHECK(context, named);
                    // The evaluator's own rules, in its checking mode, for a function the host enters with nothing:
                    // the program runs to the row and breaks its memory assumption there where the table says the row
                    // writes through the constant's reference, and runs on with none broken where it says the row only
                    // reads it, so a row the table marks wrong is met either way.
                    if (hand.parameters.count == 0)
                    {
                        evaluator::outcome_t outcome = {.allocator = context->allocator};
                        evaluator::ran_t ran = evaluator::run(&patched, function, {}, {.recursion_limit = 64, .step_budget = 10000}, &outcome);
                        bool agrees = refusing ? ran == evaluator::ran_t::malformed && outcome.broken == evaluator::assumption_t::memory : ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none;
                        if (!agrees)
                        {
                            core::string_view_t row_name = bytecode::opcode_info(row.opcode).name;
                            printf("the evaluator on a constant for r%u of %.*s, %s expected: ran %u, broke %u\n", taken[take], static_cast<int>(row_name.length), row_name.data, refusing ? "broken" : "run", static_cast<uint32_t>(ran),
                                   static_cast<uint32_t>(outcome.broken));
                        }
                        PYCO_SCRIPT_CHECK(context, agrees);
                        evaluated++;
                        evaluator::destroy(&outcome);
                    }
                    operands += refusing ? 1 : 0;
                    read_only += refusing ? 0 : 1;
                    arguments += format == bytecode::format_t::call ? 1 : 0;
                    by_writes[static_cast<uint32_t>(bytecode::opcode_info(row.opcode).writes)] += refusing && format != bytecode::format_t::call ? 1 : 0;
                    rows[static_cast<uint32_t>(row.opcode)] = rows[static_cast<uint32_t>(row.opcode)] || refusing;
                    read_rows[static_cast<uint32_t>(row.opcode)] = read_rows[static_cast<uint32_t>(row.opcode)] || !refusing;
                    bytecode::destroy(&patched);
                }
                functions.data[function].code = hand.code;
                // The registers this row writes: the slot an `address_of` names, a reference a move carries.
                uint32_t carried = row.opcode == opcode_t::move ? held[row.b] : UINT32_MAX;
                bytecode::registers_t registers = {};
                bytecode::registers_of(row, &registers);
                for (uint32_t write = 0; write < registers.write_count; write++)
                {
                    held[registers.writes[write]] = UINT32_MAX;
                }
                held[row.a] = row.opcode == opcode_t::move ? carried : held[row.a];
                for (uint32_t slot = 0; slot < hand.slots.count && row.opcode == opcode_t::address_of; slot++)
                {
                    const bytecode::slot_t &place = hand.slots.data[slot];
                    held[row.a] = place.kind == bytecode::slot_kind_t::memory && place.place == row.word ? place.record : held[row.a];
                    place_of[row.a] = row.word;
                }
                place_of[row.a] = row.opcode == opcode_t::move ? place_of[row.b] : place_of[row.a];
            }
        }
        bytecode::destroy(&plain);
        core::destroy(&code);
        core::destroy(&functions);
        core::destroy(&empty_of);
        core::destroy(&constants);
    }
    printf("pyco-script-bytecode-tests: a constant's place for a reference operand: %u refused, %u only read and accepted, %u of either calls' arguments, %u run by the evaluator, each as the table says, %u operands of a record that is no constant's passed over; refused by writes a %u, b %u, a and b %u, a moving b %u, a built-in's %u, a method's %u; the rows:",
           operands, read_only, arguments, evaluated, skipped, by_writes[1], by_writes[2], by_writes[3], by_writes[4], by_writes[5], by_writes[6]);
    for (uint32_t row = 0; row < bytecode::opcode_count(); row++)
    {
        if (rows[row])
        {
            core::string_view_t name = bytecode::opcode_info(static_cast<opcode_t>(row)).name;
            printf(" %.*s", static_cast<int>(name.length), name.data);
        }
    }
    printf("; read in place:");
    for (uint32_t row = 0; row < bytecode::opcode_count(); row++)
    {
        if (read_rows[row])
        {
            core::string_view_t name = bytecode::opcode_info(static_cast<opcode_t>(row)).name;
            printf(" %.*s", static_cast<int>(name.length), name.data);
        }
    }
    printf("\n");
    for (uint32_t kind = 1; kind <= static_cast<uint32_t>(bytecode::writes_t::method); kind++)
    {
        PYCO_SCRIPT_CHECK(context, by_writes[kind] > 0);
    }
    PYCO_SCRIPT_CHECK(context, read_only > 0);
    PYCO_SCRIPT_CHECK(context, rows[static_cast<uint32_t>(opcode_t::optional_value_mutable)]);
    // A record `remove` into a read-only slot (the table's second register of a `method`): the methods program's
    // records, its `&point` parameter the slot, a []point of its frame the array, zeroed first.
    const uint32_t POINT_ARRAY = 2;
    const uint32_t POINT = 1;
    const bytecode::type_t ADDRESS[] = {bytecode::type_t::address};
    const bytecode::parameter_mode_t READ_ONLY[] = {bytecode::parameter_mode_t::reference};
    const bytecode::slot_t REMOVE_SLOTS[] = {{bytecode::slot_kind_t::memory, POINT_ARRAY, 0}, {bytecode::slot_kind_t::parameter, POINT, 0}};
    const bytecode::instruction_t REMOVE_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::array_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::array_method_t::remove_record) | 2u << 8},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t remover = {.name = "remover", .parameters = {ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                     .code = {REMOVE_CODE, PYCO_SCRIPT_COUNT_OF(REMOVE_CODE)}, .name_range = {}, .modes = {READ_ONLY, 1}, .slots = {REMOVE_SLOTS, 2}, .memory_size = 8, .counted_first = 0, .counted_count = 1};
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &remover, 1, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool named = verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::reference_mutable && rejection.function == 0 && rejection.offset == 6;
        if (!named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a record remove into a read-only slot: verified %u, %.*s at function %u, offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, named);
        bytecode::destroy(&program);
    }
    // Last, a constant's reference as a call's argument, for the string base's `drain(&text string)`, which reads it in
    // place and gives its length, and for it made `&mutable`, refused at the call (`argument_reference`).
    const bytecode::type_t CALLER_RESULTS[] = {bytecode::type_t::int32};
    const bytecode::instruction_t CALLER_CODE[] = {
        {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::call, .a = 0, .b = 1, .c = 1, .d = 0, .word = 1},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const bytecode::parameter_mode_t MUTABLE[] = {bytecode::parameter_mode_t::mutable_reference};
    for (uint32_t mode = 0; mode < 2; mode++)
    {
        hand_function_t drain = STRING_FUNCTIONS[1];
        drain.modes = mode == 0 ? drain.modes : core::view_t<const bytecode::parameter_mode_t>{MUTABLE, 1};
        const hand_function_t functions[] = {{.name = "caller", .parameters = {}, .results = {CALLER_RESULTS, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                              .code = {CALLER_CODE, PYCO_SCRIPT_COUNT_OF(CALLER_CODE)}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0},
                                             drain};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, 2, false, &program, &STRING_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool named = mode == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::argument_reference && rejection.function == 0 && rejection.offset == 2;
        if (!named)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a constant for drain's %s parameter: verified %u, %.*s at function %u, offset %u\n", mode == 0 ? "`&`" : "`&mutable`", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, named);
        // The evaluator's own rule, in its checking mode, as the call's.
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(&program, 0, {}, {.recursion_limit = 64, .step_budget = 10000}, &outcome);
        bool as_expected = mode == 0 ? ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && static_cast<int32_t>(outcome.results.data[0]) == 6
                                     : ran == evaluator::ran_t::malformed && outcome.broken == evaluator::assumption_t::memory;
        PYCO_SCRIPT_CHECK(context, as_expected);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

// R41 (plans/005-data 06): a slot of the counted run is written at the entry, which zeroes the run whole, the bytes a
// `zero` writes; so an append to a string, and a push onto an array, that only the entry has written are accepted,
// where before R41 each was `slot_unwritten`. A memory slot outside the run stays unwritten (each rule's cases'
// "an argument never written").
void counted_slots_are_written_at_the_entry(test::context_t *context)
{
    struct accepted_t
    {
        const char *name;
        const hand_function_t *functions;
        uint32_t count;
        const hand_memory_t *memory;
        void (*patch)(bytecode::program_t *program);
    };
    const accepted_t ACCEPTED[] = {
        {"an append to a string only the entry wrote", STRING_FUNCTIONS, 2, &STRING_MEMORY, _append_to_an_unwritten_string},
        {"a push onto an array only the entry wrote", ARRAY_FUNCTIONS, 1, &ARRAY_MEMORY, _array_pushed_unwritten},
    };
    for (const accepted_t &accepted : ACCEPTED)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, accepted.functions, accepted.count, false, &program, accepted.memory));
        accepted.patch(&program);
        bytecode::rejection_t rejection = {};
        bool held = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: %.*s at function %u, offset %u\n", accepted.name, static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

// The cost case's shapes (below): a depth, 0 the wide shape, whether the pins' audit is on, and whether the
// references are into maps' values rather than arrays' elements (07 R7).
struct _pins_shape_t
{
    uint32_t depth;
    bool audited;
    bool map;
};

static bool _measure_pins(test::context_t *context, void *user_data, uint32_t count, double *seconds);
static bool _measure_calls(test::context_t *context, void *user_data, uint32_t count, double *seconds);

void a_slot_let_go_of_is_a_counted_one_whole(test::context_t *context)
{
    // `release` (plans/007-boundary 07-8) on the methods program's records: a frame of a point at 0, which counts
    // nothing, and two []point, at 8 and 16, its counted run. The row names a slot of the run by its first byte and its
    // own record, and every other place or record is `release_slot`.
    using bytecode::instruction_t;
    const uint32_t POINT = 1;
    const uint32_t POINT_ARRAY = 2;
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, POINT, 0}, {bytecode::slot_kind_t::memory, POINT_ARRAY, 8}, {bytecode::slot_kind_t::memory, POINT_ARRAY, 16}};
    struct row_t
    {
        const char *name;
        uint32_t place;
        uint32_t record;
        bool accepted;
    };
    const row_t ROWS[] = {
        {"the run's first slot", 8, POINT_ARRAY, true},
        {"its last", 16, POINT_ARRAY, true},
        {"a slot that counts nothing", 0, POINT, false},
        {"a counted slot by another's record", 8, POINT, false},
        {"a counted slot by a record of no program's", 8, 1u << 16 | POINT_ARRAY, false},
        {"inside a slot", 12, POINT_ARRAY, false},
        {"past the frame's memory", 24, POINT_ARRAY, false},
    };
    for (const row_t &row : ROWS)
    {
        const instruction_t code[] = {
            {.opcode = opcode_t::release, .a = static_cast<uint8_t>(row.record), .b = static_cast<uint8_t>(row.record >> 8), .c = static_cast<uint8_t>(row.record >> 16), .d = 0, .word = row.place},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t function = {.name = "released", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 2},
                                          .name_range = {}, .modes = {}, .slots = {SLOTS, 3}, .memory_size = 24, .counted_first = 1, .counted_count = 2};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::release_slot && rejection.offset == 0;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

static bytecode::instruction_t _rounded(int32_t offset)
{
    return {.opcode = opcode_t::round_less_int32, .a = 1, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(offset)};
}

void a_round_goes_back_to_a_step(test::context_t *context)
{
    // A loop's round (plans/008-speed 01 L8): the row goes past what it goes back to, having spent it, so that is a
    // `step` and nothing else, an instruction though it be. Its other way spends none, and a cycle by it needs one of
    // its own. It counts an int32 up to another, and what it leaves is one whichever way it goes on: a counter that
    // came in as an int8 is read as one no more, past the row or back at the `step` (AQ807).
    using bytecode::instruction_t;
    const instruction_t ZERO = {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0};
    const instruction_t WIDE = {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int64), .c = 0, .d = 0, .word = 0};
    const instruction_t TINY = {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int8), .c = 0, .d = 0, .word = 0};
    // The counter's own, and read as an int8's: two words at 3, so the round is at 5 and its offset from 7.
    const instruction_t READ = {.opcode = opcode_t::wrapping_negate_narrow, .a = 1, .b = 1, .c = 0, .d = 0, .word = bytecode::narrow_word(type_t::int8)};
    const instruction_t SHORT_PAST_READ = {.opcode = opcode_t::round_less_int32_short, .a = 1, .b = 0x10, .c = 0x27, .d = 0, .word = static_cast<uint32_t>(-5)};
    const instruction_t STEP = {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    const instruction_t RETURN = {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0};
    // Each at 0 a load of two words, at 2 the step, at 3 the round, whose offset is from 5, and what follows it.
    const instruction_t SHORT = {.opcode = opcode_t::round_less_int32_short, .a = 1, .b = 0x10, .c = 0x27, .d = 0, .word = static_cast<uint32_t>(-3)};
    const instruction_t BACK = {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-4)};
    struct row_t
    {
        const char *name;
        instruction_t code[5];
        uint32_t count;
        type_t end;
        type_t result;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t offset;
    };
    const row_t ROWS[] = {
        {"to the loop's step", {ZERO, STEP, _rounded(-3), RETURN}, 4, type_t::int32, type_t::int32, true, {}, 0},
        {"to it, below 10,000", {ZERO, STEP, SHORT, RETURN}, 4, type_t::int32, type_t::int32, true, {}, 0},
        {"up to an int8", {ZERO, STEP, _rounded(-3), RETURN}, 4, type_t::int8, type_t::int32, true, {}, 0},
        {"to the load", {ZERO, STEP, _rounded(-5), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::round_step, 3},
        {"to itself", {ZERO, STEP, _rounded(-2), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::round_step, 3},
        {"on to the return", {ZERO, STEP, _rounded(0), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::round_step, 3},
        {"into the load's second word", {ZERO, STEP, _rounded(-4), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::target, 3},
        {"past the function", {ZERO, STEP, _rounded(40), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::target, 3},
        {"its other way back to itself", {ZERO, STEP, _rounded(-3), BACK}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::no_step, 3},
        {"up to an int64", {ZERO, STEP, _rounded(-3), RETURN}, 4, type_t::int64, type_t::int32, false, bytecode::rule_t::operand_type, 3},
        {"of an int64", {WIDE, STEP, _rounded(-3), RETURN}, 4, type_t::int32, type_t::int32, false, bytecode::rule_t::operand_type, 3},
        {"its counter returned as an int8", {ZERO, STEP, _rounded(-3), RETURN}, 4, type_t::int32, type_t::int8, false, bytecode::rule_t::return_type, 5},
        {"an int8 counted, and returned as one", {TINY, STEP, _rounded(-3), RETURN}, 4, type_t::int32, type_t::int8, false, bytecode::rule_t::return_type, 5},
        {"an int8 counted below 10,000, and returned as one", {TINY, STEP, SHORT, RETURN}, 4, type_t::int32, type_t::int8, false, bytecode::rule_t::return_type, 5},
        {"an int8 counted, and read as one back at the step", {TINY, STEP, READ, _rounded(-5), RETURN}, 5, type_t::int32, type_t::int32, false, bytecode::rule_t::operand_type, 3},
        {"an int8 counted below 10,000, and read as one back at the step", {TINY, STEP, READ, SHORT_PAST_READ, RETURN}, 5, type_t::int32, type_t::int32, false, bytecode::rule_t::operand_type, 3},
    };
    for (const row_t &row : ROWS)
    {
        const hand_function_t function = {.name = "rounds", .parameters = {&row.end, 1}, .results = {&row.result, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {row.code, row.count},
                                          .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program));
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.offset == row.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a round %s: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_round_over_an_array_takes_by_the_row_after_its_step(test::context_t *context)
{
    // plans/008-speed 04 E: the round does the row after the step it goes back to, by that row's own words, so it is
    // the round's own kind of row, which takes an element of the same array at the same counter, and nothing else. What
    // the two read is what each such row reads. Each program is one of WALKED_FUNCTIONS, one row of it another.
    using bytecode::instruction_t;
    constexpr uint8_t AN_INT = static_cast<uint8_t>(type_t::int32);
    struct row_t
    {
        const char *name;
        uint32_t function;
        uint32_t index; // the row of its code that is another
        instruction_t row;
        type_t counter;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t offset;
    };
    const instruction_t *code = WALKED_FUNCTIONS[0].code.data;
    const instruction_t *read = WALKED_FUNCTIONS[1].code.data;
    const row_t ROWS[] = {
        {"as it is", 0, 5, code[5], type_t::int32, true, {}, 0},
        {"its load by the sum", 0, 5, {.opcode = opcode_t::array_load, .a = 3, .b = 1, .c = 2, .d = 0, .word = AN_INT}, type_t::int32, false, bytecode::rule_t::round_loaded, 12},
        {"no load after its step", 0, 5, {.opcode = opcode_t::load_immediate, .a = 3, .b = AN_INT, .c = 0, .d = 0, .word = 0}, type_t::int32, false, bytecode::rule_t::round_loaded, 12},
        {"it counts the sum", 0, 7, {.opcode = opcode_t::round_array_load, .a = 2, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(-6)}, type_t::int32, false, bytecode::rule_t::round_loaded, 12},
        {"its array a number", 0, 7, {.opcode = opcode_t::round_array_load, .a = 0, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(-6)}, type_t::int32, false, bytecode::rule_t::round_loaded, 12},
        {"back to its load", 0, 7, {.opcode = opcode_t::round_array_load, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(-5)}, type_t::int32, false, bytecode::rule_t::round_step, 12},
        {"its counter an int64", 0, 5, code[5], type_t::int64, false, bytecode::rule_t::operand_type, 12},
        {"of an element read, as it is", 1, 5, read[5], type_t::int32, true, {}, 0},
        {"of an element written, as it is", 2, 5, WALKED_FUNCTIONS[2].code.data[5], type_t::int32, true, {}, 0},
        {"an element read at the sum", 1, 5, {.opcode = opcode_t::array_element, .a = 3, .b = 1, .c = 2, .d = 0, .word = 0}, type_t::int32, false, bytecode::rule_t::round_loaded, 14},
        {"an element read that it writes", 2, 5, read[5], type_t::int32, false, bytecode::rule_t::round_loaded, 14},
        {"an element written that it reads", 1, 5, WALKED_FUNCTIONS[2].code.data[5], type_t::int32, false, bytecode::rule_t::round_loaded, 14},
        {"an element that it loads", 1, 8, {.opcode = opcode_t::round_array_load, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(-8)}, type_t::int32, false, bytecode::rule_t::round_loaded, 14},
    };
    for (const row_t &row : ROWS)
    {
        instruction_t rows[11] = {};
        hand_function_t function = WALKED_FUNCTIONS[row.function];
        PYCO_SCRIPT_REQUIRE(context, function.code.count <= PYCO_SCRIPT_COUNT_OF(rows));
        memcpy(rows, function.code.data, function.code.count * sizeof(instruction_t));
        rows[row.index] = row.row;
        function.code = {rows, function.code.count};
        function.parameters = {&row.counter, 1};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program, &WALKED_MEMORY));
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.offset == row.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a round over an array, %s: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_value_that_two_types_hold_is_read_as_either(test::context_t *context)
{
    // The ninth set (plans/008-speed 04 U13): 0 to 2^31 - 1, an int32's and a uint32's alike. Each row that gives it
    // makes a value that is returned as the other type, and each is broken by a value one past the set: refused at the
    // return, or where it is read.
    using bytecode::instruction_t;
    constexpr uint8_t AN_INT = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t A_UINT = static_cast<uint8_t>(type_t::uint32);
    struct row_t
    {
        const char *name;
        type_t parameters[2];
        instruction_t code[5];
        uint32_t count;
        uint32_t frame;
        type_t result;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t offset;
    };
    const row_t ROWS[] = {
        {"the largest int's bits, a uint32", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"one more", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483648u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, false, bytecode::rule_t::return_type, 2},
        {"the largest int", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"one below 0", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 4294967295u), .d = 0, .word = 4294967295u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, false, bytecode::rule_t::return_type, 2},
        {"a uint32 under a mask of the largest int", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::bit_and, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"the mask the first of the two", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::bit_and, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"one under a mask of its highest bit", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483648u}, {.opcode = opcode_t::bit_and, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"one under another", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::bit_and, .a = 2, .b = 0, .c = 1, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, false, bytecode::rule_t::return_type, 1},
        {"a uint32 under a constant mask", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::bit_and_immediate, .a = 2, .b = 0, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"an int64 under one", {type_t::int64, type_t::int64}, {{.opcode = opcode_t::bit_and_immediate, .a = 2, .b = 0, .c = 0, .d = 0, .word = 255}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"one of the highest bit", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::bit_and_immediate, .a = 2, .b = 0, .c = 0, .d = 0, .word = 2147483648u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, false, bytecode::rule_t::immediate, 0},
        {"an int under a mask", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 255u), .d = 0, .word = 255u}, {.opcode = opcode_t::bit_and, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"an int beside a mask's bits", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 255u), .d = 0, .word = 255u}, {.opcode = opcode_t::bit_or, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"a uint32 shifted right by 1", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::shift_right_immediate_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"by 0", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::shift_right_immediate_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, false, bytecode::rule_t::return_type, 2},
        {"by 31", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::shift_right_immediate_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 31}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"by 32", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::shift_right_immediate_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 32}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, false, bytecode::rule_t::immediate, 0},
        {"a natural's remainder by any int", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::remainder_int32, .a = 2, .b = 2, .c = 1, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"an int's by a natural", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::remainder_int32, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"a natural's by a constant", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::remainder_immediate_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 7}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"an int's by one", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::remainder_immediate_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 7}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, false, bytecode::rule_t::return_type, 2},
        {"a uint32's remainder by a natural", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::remainder_uint32, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"a natural's by any uint32", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::remainder_uint32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"a uint32's by one past it", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483648u}, {.opcode = opcode_t::remainder_uint32, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' sum", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_int32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"a natural's and an int's", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"a natural and 1", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_immediate_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 1}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"a natural and -1", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 0u), .d = 0, .word = 0u}, {.opcode = opcode_t::add_immediate_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 4294967295u}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 4},
        {"a natural less 1", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 0u), .d = 0, .word = 0u}, {.opcode = opcode_t::subtract_immediate_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 1}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 4},
        {"two naturals' product", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::multiply_int32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"an int's and a natural's", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::multiply_int32, .a = 2, .b = 0, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' sum as uint32s, past them", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_uint32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' product as uint32s, past them", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::multiply_uint32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' sum as int64s, past them", {type_t::int64, type_t::int64}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_int64, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' product as int64s, past them", {type_t::int64, type_t::int64}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::multiply_int64, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::int32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' sum as uint64s, past them", {type_t::uint64, type_t::uint64}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::add_uint64, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' product as uint64s, past them", {type_t::uint64, type_t::uint64}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::multiply_uint64, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' quotient", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::divide_int32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"a natural's by an int", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::divide_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"two naturals' product, wrapped", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 2147483647u), .d = 0, .word = 2147483647u}, {.opcode = opcode_t::wrapping_multiply_int32, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 3, 3, type_t::uint32, false, bytecode::rule_t::return_type, 3},
        {"an int made a uint32", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::convert_checked_signed_to_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"an int64 made one", {type_t::int64, type_t::int64}, {{.opcode = opcode_t::convert_checked_signed_to_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::int32, false, bytecode::rule_t::return_type, 1},
        {"a uint64 made an int", {type_t::uint64, type_t::uint64}, {{.opcode = opcode_t::convert_checked_unsigned_to_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 2, 3, type_t::uint32, true, bytecode::rule_t::return_type, 0},
        {"a counter from 0 in its loop", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 0u), .d = 0, .word = 0u}, {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::add_uint32, .a = 3, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::round_less_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-4)}, {.opcode = opcode_t::return_value, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}}, 5, 4, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"a counter from 0 past its loop", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = AN_INT, .c = bytecode::widening(type_t::int32, 0u), .d = 0, .word = 0u}, {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::round_less_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-3)}, {.opcode = opcode_t::add_uint32, .a = 3, .b = 2, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}}, 5, 4, type_t::int32, false, bytecode::rule_t::operand_type, 5},
        {"a counter from an int in its loop", {type_t::int32, type_t::int32}, {{.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::add_uint32, .a = 3, .b = 1, .c = 1, .d = 0, .word = 0}, {.opcode = opcode_t::round_less_int32, .a = 1, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-4)}, {.opcode = opcode_t::return_value, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}}, 4, 4, type_t::int32, false, bytecode::rule_t::operand_type, 1},
        {"a natural by both ways", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::branch_less_unsigned, .a = 0, .b = 1, .c = 0, .d = 0, .word = 2}, {.opcode = opcode_t::shift_right_immediate_uint32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 4, 3, type_t::int32, true, bytecode::rule_t::return_type, 0},
        {"a natural by one of two", {type_t::uint32, type_t::uint32}, {{.opcode = opcode_t::load_immediate, .a = 2, .b = A_UINT, .c = 0, .d = 0, .word = 2147483647u}, {.opcode = opcode_t::branch_less_unsigned, .a = 0, .b = 1, .c = 0, .d = 0, .word = 1}, {.opcode = opcode_t::move, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_value, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}}, 4, 3, type_t::int32, false, bytecode::rule_t::return_type, 5},
    };
    for (const row_t &row : ROWS)
    {
        const hand_function_t function = {.name = "read", .parameters = {row.parameters, 2}, .results = {&row.result, 1}, .write_back_count = 0, .frame_size = row.frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {row.code, row.count},
                                          .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program));
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.offset == row.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_narrow_row_is_of_the_type_it_names(test::context_t *context)
{
    // A row of 8 and 16 bits (plans/008-speed 01 L1) reads registers of the type it names and gives one of it: another
    // type of the row's own is no other row's to refuse, so only the name does. An int8 is an int16 too, by its
    // canonical bits, as a uint8 is a uint16, and a shift's count is any integer's.
    using bytecode::instruction_t;
    struct row_t
    {
        const char *name;
        opcode_t opcode;
        type_t first;
        type_t second; // the other operand's, or the count's
        type_t named;
        type_t result; // the function's
        bool accepted;
        bytecode::rule_t rule;
        uint32_t offset;
    };
    const row_t ROWS[] = {
        {"two int8s added as int8s", opcode_t::add_narrow, type_t::int8, type_t::int8, type_t::int8, type_t::int8, true, {}, 0},
        {"two int8s added as int16s", opcode_t::add_narrow, type_t::int8, type_t::int8, type_t::int16, type_t::int16, true, {}, 0},
        {"two uint8s added as uint16s", opcode_t::add_narrow, type_t::uint8, type_t::uint8, type_t::uint16, type_t::uint16, true, {}, 0},
        {"an int8 shifted by a uint64", opcode_t::shift_left_narrow, type_t::int8, type_t::uint64, type_t::int8, type_t::int8, true, {}, 0},
        {"an int16 read as an int8", opcode_t::add_narrow, type_t::int16, type_t::int8, type_t::int8, type_t::int8, false, bytecode::rule_t::operand_type, 0},
        {"an int16 read as an int8, the second", opcode_t::add_narrow, type_t::int8, type_t::int16, type_t::int8, type_t::int8, false, bytecode::rule_t::operand_type, 0},
        {"a uint8 read as an int8", opcode_t::add_narrow, type_t::uint8, type_t::int8, type_t::int8, type_t::int8, false, bytecode::rule_t::operand_type, 0},
        {"an int16 shifted as an int8", opcode_t::shift_left_narrow, type_t::int16, type_t::int8, type_t::int8, type_t::int8, false, bytecode::rule_t::operand_type, 0},
        {"two int8s' int16 returned as an int8", opcode_t::add_narrow, type_t::int8, type_t::int8, type_t::int16, type_t::int8, false, bytecode::rule_t::return_type, 2},
        {"two uint8s' uint16 returned as a uint8", opcode_t::add_narrow, type_t::uint8, type_t::uint8, type_t::uint16, type_t::uint8, false, bytecode::rule_t::return_type, 2},
    };
    for (const row_t &row : ROWS)
    {
        const type_t parameters[] = {row.first, row.second};
        const instruction_t code[] = {
            {.opcode = row.opcode, .a = 2, .b = 0, .c = 1, .d = 0, .word = bytecode::narrow_word(row.named)},
            {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t function = {.name = "narrow", .parameters = {parameters, 2}, .results = {&row.result, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 2},
                                          .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program));
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.offset == row.offset;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void an_elements_pins_hold(test::context_t *context)
{
    const bytecode::verify_options_t AUDITED = {.audit_pins = true}; // each row's pins held to their walk (06 R43)
    // 06 R43, the element rule's three rules, each in a program of its own on the methods program's records (1 a point,
    // 2 a []point), three []point slots zeroed first, each element reference then read through after the row checked:
    // - under a writable element reference into slot 0, slot 0 zeroed (`element_pinned`) and slot 1 zeroed (accepted);
    // - a read reference into slot 0, then a writable one (`element_writable`), and a writable one, then a second
    //   (accepted: the array is one holder's from the first on, AQ623);
    // - slot 0 copied into slot 2 under a writable reference (`element_pinned`, AQ209's invariant) and under a read one
    //   (accepted);
    // - an element of slot 0 by `&` beside slot 0 by `&mutable` to one call (`element_pinned`: each argument is live
    //   into its call, so its pins hold there, AQ623);
    // - slot 0 by `&` and as the same call's struct result's address (`argument_overlap`: a result is written).
    using bytecode::instruction_t;
    const uint32_t POINT = 1;
    const uint32_t POINT_ARRAY = 2;
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, POINT_ARRAY, 0}, {bytecode::slot_kind_t::memory, POINT_ARRAY, 8}, {bytecode::slot_kind_t::memory, POINT_ARRAY, 16}};
    const instruction_t ZEROED = {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8};
    struct row_t
    {
        const char *name;
        opcode_t first;   // the element reference into slot 0
        opcode_t second;  // a second one into slot 0, or the row checked
        uint32_t target;  // the row checked's slot, or a call
        bool accepted;
        bytecode::rule_t rule;
    };
    const row_t ROWS[] = {
        {"slot 0 zeroed under a writable reference into it", opcode_t::array_element_mutable, opcode_t::zero, 0, false, bytecode::rule_t::element_pinned},
        {"slot 1 zeroed under a writable reference into slot 0", opcode_t::array_element_mutable, opcode_t::zero, 8, true, bytecode::rule_t::element_pinned},
        {"slot 0 let go of under a writable reference into it", opcode_t::array_element_mutable, opcode_t::release, 0, false, bytecode::rule_t::element_pinned},
        {"slot 0 let go of under a read reference into it", opcode_t::array_element, opcode_t::release, 0, false, bytecode::rule_t::element_pinned},
        {"slot 1 let go of under a writable reference into slot 0", opcode_t::array_element_mutable, opcode_t::release, 8, true, bytecode::rule_t::element_pinned},
        {"a writable reference under a read one", opcode_t::array_element, opcode_t::array_element_mutable, 0, false, bytecode::rule_t::element_writable},
        {"a writable reference under a writable one", opcode_t::array_element_mutable, opcode_t::array_element_mutable, 0, true, bytecode::rule_t::element_writable},
        {"slot 0 copied under a writable reference into it", opcode_t::array_element_mutable, opcode_t::copy, 0, false, bytecode::rule_t::element_pinned},
        {"slot 0 copied under a read reference into it", opcode_t::array_element, opcode_t::copy, 0, true, bytecode::rule_t::element_pinned},
        {"an element by `&` beside its array by `&mutable`", opcode_t::array_element, opcode_t::call, 0, false, bytecode::rule_t::element_pinned},
        {"an array by `&` and as its call's result's address", opcode_t::array_element, opcode_t::call, 1, false, bytecode::rule_t::argument_overlap},
    };
    const bytecode::type_t PINS_ADDRESSES[] = {bytecode::type_t::address, bytecode::type_t::address};
    const bytecode::parameter_mode_t BOTH_MODES[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::mutable_reference};
    const bytecode::slot_t BOTH_SLOTS[] = {{bytecode::slot_kind_t::parameter, POINT, 0}, {bytecode::slot_kind_t::parameter, POINT_ARRAY, 1}};
    const instruction_t BOTH_CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    // kept(&xs []point) []point: its result written whole, then returned.
    const bytecode::parameter_mode_t KEPT_MODES[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::value};
    const bytecode::slot_t KEPT_SLOTS[] = {{bytecode::slot_kind_t::parameter, POINT_ARRAY, 0}, {bytecode::slot_kind_t::result, POINT_ARRAY, 0}};
    const instruction_t KEPT_CODE[] = {{.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8}, {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    for (const row_t &row : ROWS)
    {
        instruction_t code[16] = {};
        uint32_t count = 0;
        for (uint32_t slot = 0; slot < 3; slot++)
        {
            code[count++] = {.opcode = opcode_t::address_of, .a = static_cast<uint8_t>(slot), .b = 0, .c = 0, .d = 0, .word = 8 * slot};
            instruction_t zeroed = ZEROED;
            zeroed.a = static_cast<uint8_t>(slot);
            code[count++] = zeroed;
        }
        code[count++] = {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = row.first, .a = 4, .b = 0, .c = 3, .d = 0, .word = 3u | POINT << 8};
        switch (row.second)
        {
        case opcode_t::zero:
            code[count++] = {.opcode = opcode_t::zero, .a = static_cast<uint8_t>(row.target / 8), .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8};
            break;
        case opcode_t::release:
            code[count++] = {.opcode = opcode_t::release, .a = POINT_ARRAY, .b = 0, .c = 0, .d = 0, .word = row.target};
            break;
        case opcode_t::array_element_mutable:
            code[count++] = {.opcode = opcode_t::array_element_mutable, .a = 5, .b = 0, .c = 3, .d = 0, .word = 3u | POINT << 8};
            break;
        case opcode_t::copy:
            code[count++] = {.opcode = opcode_t::copy, .a = 2, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8};
            break;
        default: // a call of `both`, its window at register 6
            code[count++] = {.opcode = opcode_t::move, .a = 6, .b = static_cast<uint8_t>(row.target == 1 ? 0 : 4), .c = 0, .d = 0, .word = 0};
            code[count++] = {.opcode = opcode_t::move, .a = 7, .b = 0, .c = 0, .d = 0, .word = 0};
            code[count++] = {.opcode = opcode_t::call, .a = 6, .b = 2, .c = 0, .d = 0, .word = row.target == 1 ? 2u : 1u}; // `both`, or `kept`
            break;
        }
        code[count++] = {.opcode = opcode_t::load_through, .a = 5, .b = 4, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
        const hand_function_t functions[3] = {
            {.name = "pinned", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = row.second == opcode_t::call ? 8u : 6u, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
             .slots = {SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 3},
            {.name = "both", .parameters = {PINS_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BOTH_CODE, 1}, .name_range = {},
             .modes = {BOTH_MODES, 2}, .slots = {BOTH_SLOTS, 2}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
            {.name = "kept", .parameters = {PINS_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {KEPT_CODE, 2}, .name_range = {},
             .modes = {KEPT_MODES, 2}, .slots = {KEPT_SLOTS, 2}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        };
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, 3, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
        bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.function == 0;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // One element reference passed to two calls: `both(&a[0], &mutable b)`, accepted, then `flipped(&mutable a,
    // &a[0])`, `element_pinned`: the element's pin on its array holds into the second call as into the first.
    {
        instruction_t code[16] = {};
        uint32_t count = 0;
        for (uint32_t slot = 0; slot < 3; slot++)
        {
            code[count++] = {.opcode = opcode_t::address_of, .a = static_cast<uint8_t>(slot), .b = 0, .c = 0, .d = 0, .word = 8 * slot};
            instruction_t zeroed = ZEROED;
            zeroed.a = static_cast<uint8_t>(slot);
            code[count++] = zeroed;
        }
        code[count++] = {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::array_element, .a = 4, .b = 0, .c = 3, .d = 0, .word = 3u | POINT << 8};
        code[count++] = {.opcode = opcode_t::move, .a = 6, .b = 4, .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::move, .a = 7, .b = 1, .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::call, .a = 6, .b = 2, .c = 0, .d = 0, .word = 1}; // both(&a[0], &mutable b)
        code[count++] = {.opcode = opcode_t::move, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::move, .a = 7, .b = 4, .c = 0, .d = 0, .word = 0};
        code[count++] = {.opcode = opcode_t::call, .a = 6, .b = 2, .c = 0, .d = 0, .word = 2}; // flipped(&mutable a, &a[0])
        code[count++] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
        static const bytecode::parameter_mode_t FLIPPED_MODES[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::reference};
        const bytecode::slot_t FLIPPED_SLOTS[] = {{bytecode::slot_kind_t::parameter, POINT_ARRAY, 0}, {bytecode::slot_kind_t::parameter, POINT, 1}};
        const hand_function_t functions[3] = {
            {.name = "twice", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
             .slots = {SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 3},
            {.name = "both", .parameters = {PINS_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BOTH_CODE, 1}, .name_range = {},
             .modes = {BOTH_MODES, 2}, .slots = {BOTH_SLOTS, 2}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
            {.name = "flipped", .parameters = {PINS_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BOTH_CODE, 1}, .name_range = {},
             .modes = {FLIPPED_MODES, 2}, .slots = {FLIPPED_SLOTS, 2}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        };
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, 3, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
        bool held = verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::element_pinned && rejection.function == 0;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("one element passed to two calls, the second beside its array: verified %u, %.*s at function %u, offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function,
                   rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // The pins' index is each function's (AQ216): `held` ends on its loop's body, last in code order, with a writable
    // reference into its slot 0's element live across the back edge; `passed` then passes its own slot 0, of the same
    // root number, offset and record, alone to a `&mutable` parameter. Accepted: no count of `held`'s stands at
    // `passed`'s call.
    {
        const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
        const instruction_t HELD_CODE[] = {
            {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8},
            {.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::array_element_mutable, .a = 3, .b = 1, .c = 2, .d = 0, .word = 2u | POINT << 8},
            {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3}, // to the body
            {.opcode = opcode_t::load_through, .a = 4, .b = 3, .c = int32, .d = 0, .word = 0},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::store_through, .a = 2, .b = 3, .c = int32, .d = 0, .word = 0},
            {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-10)}, // to the step, ten words back from the next row
        };
        const instruction_t PASSED_CODE[] = {
            {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = POINT_ARRAY << 8},
            {.opcode = opcode_t::move, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::call, .a = 1, .b = 1, .c = 0, .d = 0, .word = 2},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const instruction_t TAKES_CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
        const bytecode::type_t HELD_PARAMETERS[] = {bytecode::type_t::int32};
        const bytecode::type_t TAKES_PARAMETERS[] = {bytecode::type_t::address};
        static const bytecode::parameter_mode_t TAKES_MODES[] = {bytecode::parameter_mode_t::mutable_reference};
        const bytecode::slot_t TAKES_SLOTS[] = {{bytecode::slot_kind_t::parameter, POINT_ARRAY, 0}};
        const bytecode::slot_t ONE_ARRAY[] = {{bytecode::slot_kind_t::memory, POINT_ARRAY, 0}};
        const hand_function_t functions[3] = {
            {.name = "held", .parameters = {HELD_PARAMETERS, 1}, .results = {}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {HELD_CODE, 10}, .name_range = {},
             .modes = {}, .slots = {ONE_ARRAY, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
            {.name = "passed", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PASSED_CODE, 5}, .name_range = {}, .modes = {},
             .slots = {ONE_ARRAY, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
            {.name = "takes", .parameters = {TAKES_PARAMETERS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TAKES_CODE, 1}, .name_range = {},
             .modes = {TAKES_MODES, 1}, .slots = {TAKES_SLOTS, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        };
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, 3, false, &program, &METHOD_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a function's pins left for the next one's call: verified %u, %.*s at function %u, offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
            PYCO_SCRIPT_UNUSED(disassembles_as(context, &program, "", "held"));
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
    // Places exact to their bytes (R43.1): a holder {cells []point, n int32} whose cells a writable reference pins.
    // Its n stored through the holder's reference is no write of cells, accepted; the holder zeroed whole is.
    const uint32_t H_POINT[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t H_POINTS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t H_HOLDER[] = {bytecode::RECORD_BASE + 1, static_cast<uint32_t>(bytecode::type_t::int32)};
    const hand_record_t H_RECORDS[] = {{{H_POINT, 2}}, {{H_POINTS, 1}, bytecode::record_kind_t::array}, {{H_HOLDER, 2}}};
    const hand_memory_t H_MEMORY = {{H_RECORDS, 3}, {}, {}, {}, {}, {}};
    const bytecode::slot_t H_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}};
    for (uint32_t whole = 0; whole < 2; whole++)
    {
        const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
        const instruction_t written = whole == 1 ? instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8} : instruction_t{.opcode = opcode_t::store_through, .a = 2, .b = 0, .c = int32, .d = 0, .word = 8};
        const instruction_t code[] = {
            {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
            {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::array_element_mutable, .a = 3, .b = 1, .c = 2, .d = 0, .word = 2u},
            written,
            {.opcode = opcode_t::load_through, .a = 4, .b = 3, .c = int32, .d = 0, .word = 0},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t holder = {.name = "holder", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 8}, .name_range = {},
                                         .modes = {}, .slots = {H_SLOTS, 1}, .memory_size = 16, .counted_first = 0, .counted_count = 1};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &holder, 1, false, &program, &H_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
        bool held = whole == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::element_pinned;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a holder's %s under a writable reference into its cells: verified %u, %.*s at offset %u\n", whole == 1 ? "whole zero" : "n stored", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
    // The pins as a block enters (the counts, RX69, RX76): a writable reference into a []point slot, then a branch to
    // the block that reads it; the block between, next in code order, has the reference dead, so its zero of the slot
    // is no write under a pin, accepted. Its frame's states are its predecessor's, so its entry must move the pins by
    // its liveness alone.
    {
        const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
        // r0 the parameter the branch reads, so neither way is decided at verification.
        const instruction_t code[] = {
            {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::array_element_mutable, .a = 3, .b = 1, .c = 2, .d = 0, .word = 2u},
            {.opcode = opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3}, // past three words, to the reading block
            {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::load_through, .a = 4, .b = 3, .c = int32, .d = 0, .word = 0},
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const bytecode::type_t E_PARAMETERS[] = {bytecode::type_t::int32};
        const bytecode::slot_t E_SLOTS[] = {{bytecode::slot_kind_t::memory, 1, 0}};
        const hand_function_t entered = {.name = "entered", .parameters = {E_PARAMETERS, 1}, .results = {}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 9}, .name_range = {},
                                          .modes = {}, .slots = {E_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &entered, 1, false, &program, &H_MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a slot zeroed where its element's reference is dead: verified %u, %.*s at offset %u\n", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
    // A fixed array's place pinned (the counts, RX71): holder {f [2]S, k int32}, S {items []point, n int32}, and a
    // writable reference into f[0].items' element live, bound through f's element at a register index, so its chain
    // pins f[0].items' word and f's whole place. A fixed array's place is no leaf: codegen writes an element at a
    // constant index as a field of f's place, so a use narrower than f, inside it, meets the pin by f's own count.
    // f[0] and f[1] stored whole (`fixed_store_record`, its elements always one place) and f zeroed are each
    // `element_pinned`, and so is f[1].n stored as f's field at its constant offset; holder.k beside f is accepted.
    {
        const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
        const uint32_t X_POINT[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
        const uint32_t X_POINTS[] = {bytecode::RECORD_BASE + 0};
        const uint32_t X_S[] = {bytecode::RECORD_BASE + 1, static_cast<uint32_t>(bytecode::type_t::int32)};
        const uint32_t X_F[] = {bytecode::RECORD_BASE + 2};
        const uint32_t X_HOLDER[] = {bytecode::RECORD_BASE + 3, static_cast<uint32_t>(bytecode::type_t::int32)};
        const hand_record_t X_RECORDS[] = {{{X_POINT, 2}}, {{X_POINTS, 1}, bytecode::record_kind_t::array}, {{X_S, 2}}, {{X_F, 1}, bytecode::record_kind_t::fixed, 2}, {{X_HOLDER, 2}}};
        const hand_memory_t X_MEMORY = {{X_RECORDS, 5}, {}, {}, {}, {}, {}};
        const bytecode::slot_t X_SLOTS[] = {{bytecode::slot_kind_t::memory, 4, 0}, {bytecode::slot_kind_t::memory, 2, 40}};
        struct fixed_row_t
        {
            const char *name;
            instruction_t checked;
            bool accepted;
        };
        const fixed_row_t FIXED_ROWS[] = {
            {"f[0] stored whole", {.opcode = opcode_t::fixed_store_record, .a = 7, .b = 1, .c = 2, .d = 0, .word = 3u << 8}, false},
            {"f zeroed", {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 3u << 8}, false},
            {"f[1] stored whole", {.opcode = opcode_t::fixed_store_record, .a = 7, .b = 1, .c = 8, .d = 0, .word = 3u << 8}, false},
            {"f[1].n stored at its constant offset in f", {.opcode = opcode_t::store_through, .a = 2, .b = 1, .c = int32, .d = 0, .word = 24}, false},
            {"holder.k beside f stored", {.opcode = opcode_t::store_through, .a = 2, .b = 0, .c = int32, .d = 0, .word = 32}, true},
        };
        for (const fixed_row_t &row : FIXED_ROWS)
        {
            const instruction_t code[] = {
                {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4u << 8},
                {.opcode = opcode_t::address_of, .a = 7, .b = 0, .c = 0, .d = 0, .word = 40},
                {.opcode = opcode_t::zero, .a = 7, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
                {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::load_immediate, .a = 8, .b = int32, .c = 0, .d = 0, .word = 1},
                {.opcode = opcode_t::fixed_element_mutable, .a = 3, .b = 1, .c = 2, .d = 0, .word = 2u | 3u << 8},
                {.opcode = opcode_t::address_field, .a = 4, .b = 3, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::array_element_mutable, .a = 5, .b = 4, .c = 2, .d = 0, .word = 2u | 0u << 8},
                row.checked,
                {.opcode = opcode_t::load_through, .a = 6, .b = 5, .c = int32, .d = 0, .word = 0},
                {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            };
            const hand_function_t fixed = {.name = "fixed", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 9, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 13}, .name_range = {},
                                            .modes = {}, .slots = {X_SLOTS, 2}, .memory_size = 56, .counted_first = 0, .counted_count = 2};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &fixed, 1, false, &program, &X_MEMORY));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
            bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::element_pinned && rejection.offset == 20;
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("%s under a writable reference into f[0].items' element: verified %u, %.*s at offset %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
                PYCO_SCRIPT_UNUSED(disassembles_as(context, &program, "", row.name));
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&program);
        }
    }
    // A case made of a payload whose array an element reference pins (AQ214): payload {items []point}, an enum of one
    // case of it, and a reference into the payload's items' element live across `make_case`, which copies the payload
    // into the enum, so the array's storage gains a count: `element_pinned` under a writable reference, accepted under
    // a read one, as any copy is.
    {
        const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
        const uint32_t C_POINT[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
        const uint32_t C_POINTS[] = {bytecode::RECORD_BASE + 0};
        const uint32_t C_PAYLOAD[] = {bytecode::RECORD_BASE + 1};
        const uint32_t C_CASES[] = {bytecode::RECORD_BASE + 2};
        const hand_record_t C_RECORDS[] = {{{C_POINT, 2}}, {{C_POINTS, 1}, bytecode::record_kind_t::array}, {{C_PAYLOAD, 1}}, {{C_CASES, 1}, bytecode::record_kind_t::enumeration}};
        const hand_memory_t C_MEMORY = {{C_RECORDS, 4}, {}, {}, {}, {}, {}};
        const bytecode::slot_t C_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}, {bytecode::slot_kind_t::memory, 3, 8}};
        for (uint32_t writable = 0; writable < 2; writable++)
        {
            const instruction_t code[] = {
                {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
                {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
                {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
                {.opcode = opcode_t::address_field, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
                {.opcode = opcode_t::load_immediate, .a = 3, .b = int32, .c = 0, .d = 0, .word = 0},
                {.opcode = writable == 1 ? opcode_t::array_element_mutable : opcode_t::array_element, .a = 4, .b = 2, .c = 3, .d = 0, .word = 0u << 8},
                {.opcode = opcode_t::make_case, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
                {.opcode = opcode_t::load_through, .a = 5, .b = 4, .c = int32, .d = 0, .word = 0},
                {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            };
            const hand_function_t cased = {.name = "cased", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 6, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 10}, .name_range = {},
                                            .modes = {}, .slots = {C_SLOTS, 2}, .memory_size = 24, .counted_first = 0, .counted_count = 2};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &cased, 1, false, &program, &C_MEMORY));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
            bool held = writable == 0 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::element_pinned;
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("a case made of a payload under a %s reference into its array: verified %u, %.*s at offset %u\n", writable == 1 ? "writable" : "read", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data,
                       rejection.offset);
                PYCO_SCRIPT_UNUSED(disassembles_as(context, &program, "", "cased"));
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&program);
        }
    }
    // The cost case's shapes, small, under the audit: each row's counts held to the walk, flat, nested and wide, and
    // the map shapes flat and nested (07 R7).
    _pins_shape_t shapes[5] = {{1, true, false}, {bytecode::RECORD_DEPTH_MAXIMUM - 1, true, false}, {0, true, false}, {1, true, true}, {bytecode::RECORD_DEPTH_MAXIMUM - 1, true, true}};
    for (_pins_shape_t &shape : shapes)
    {
        double seconds = 0;
        PYCO_SCRIPT_CHECK(context, _measure_pins(context, &shape, 64, &seconds));
        PYCO_SCRIPT_CHECK(context, shape.depth == 0 || shape.map || _measure_calls(context, &shape, 300, &seconds)); // its calls, audited
    }
}

// An element of a program constant read in place (plans/006-abstraction 05 R16): its reference's chain ends at the
// constant, which nothing writes, so it pins nothing, and a function whose element rows are all of constants isn't
// walked for pins (plans/007-boundary 01) but under the audit, where a refusal is an assert. So each program is
// verified with the audit and without:
// - an element of a `[]point`, of a `[2]point` and of a `[2][2]point`'s element, and a value of a map, each read:
//   accepted;
// - each of the mutable rows on the same places, the one element row of its function: `reference_mutable` there;
// - a frame's array zeroed under a writable reference into it, a constant's element read before it is bound, and after:
//   `element_pinned` as it is alone, so the walk is asked for by any element row that is no constant's.
void a_constants_element_pins_nothing(test::context_t *context)
{
    using bytecode::instruction_t;
    const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
    // The records: 0 a point, 1 a []point, 2 a [2]point, 3 a [2][2]point, 4 a [int32: point].
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t OF_POINT[] = {bytecode::RECORD_BASE + 0};
    const uint32_t OF_TWO[] = {bytecode::RECORD_BASE + 2};
    const uint32_t MAP_FIELDS[] = {static_cast<uint32_t>(bytecode::type_t::int32), bytecode::RECORD_BASE + 0};
    const hand_record_t RECORDS[] = {{{POINT_FIELDS, 2}},
                                     {{OF_POINT, 1}, bytecode::record_kind_t::array},
                                     {{OF_POINT, 1}, bytecode::record_kind_t::fixed, 2},
                                     {{OF_TWO, 1}, bytecode::record_kind_t::fixed, 2},
                                     {{MAP_FIELDS, 2}, bytecode::record_kind_t::map}};
    // The constants: an empty array, a [2]point, a [2][2]point and an empty map.
    static const uint8_t ZERO_WORD[8] = {};
    static const uint8_t TWO_BYTES[16] = {1, 0, 0, 0, 2, 0, 0, 0, 3};
    static const uint8_t FOUR_BYTES[32] = {1, 0, 0, 0, 2, 0, 0, 0, 3};
    const hand_constant_t CONSTANTS[] = {{1, {ZERO_WORD, 8}}, {2, {TWO_BYTES, 16}}, {3, {FOUR_BYTES, 32}}, {4, {ZERO_WORD, 8}}};
    const hand_memory_t memory = {{RECORDS, 5}, {CONSTANTS, 4}, {}, {}, {}, {}};
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, 1, 0}};
    enum class frame_t : uint32_t
    {
        none = 0, // no array of the frame's
        before,   // its element bound before the constant's
        after,
    };
    struct row_t
    {
        const char *name;
        uint32_t constant;
        opcode_t element;
        uint32_t record; // what the element row names: the element's record for an array, the place's for the others
        bool nested;     // an element of that element read, by `fixed_element`
        frame_t frame;
        bool accepted;
        bytecode::rule_t rule;
    };
    const row_t ROWS[] = {
        {"an array's element", 0, opcode_t::array_element, 0, false, frame_t::none, true, bytecode::rule_t::element_pinned},
        {"a fixed array's element", 1, opcode_t::fixed_element, 2, false, frame_t::none, true, bytecode::rule_t::element_pinned},
        {"an element of a fixed array's element", 2, opcode_t::fixed_element, 3, true, frame_t::none, true, bytecode::rule_t::element_pinned},
        {"a map's value", 3, opcode_t::map_value_element, 4, false, frame_t::none, true, bytecode::rule_t::element_pinned},
        {"a writable array's element", 0, opcode_t::array_element_mutable, 0, false, frame_t::none, false, bytecode::rule_t::reference_mutable},
        {"a writable fixed array's element", 1, opcode_t::fixed_element_mutable, 2, false, frame_t::none, false, bytecode::rule_t::reference_mutable},
        {"a writable map's value", 3, opcode_t::map_value_element_mutable, 4, false, frame_t::none, false, bytecode::rule_t::reference_mutable},
        {"an array's element, then a frame array's pinned", 0, opcode_t::array_element, 0, false, frame_t::after, false, bytecode::rule_t::element_pinned},
        {"a frame array's pinned, then an array's element", 0, opcode_t::array_element, 0, false, frame_t::before, false, bytecode::rule_t::element_pinned},
        {"an element of an element, then a frame array's pinned", 2, opcode_t::fixed_element, 3, true, frame_t::after, false, bytecode::rule_t::element_pinned},
    };
    for (uint32_t trial = 0; trial < 2 * PYCO_SCRIPT_COUNT_OF(ROWS); trial++)
    {
        const row_t &row = ROWS[trial / 2];
        const bool audited = trial % 2 == 1;
        instruction_t code[16] = {};
        uint32_t count = 0;
        code[count++] = {.opcode = opcode_t::load_immediate, .a = 1, .b = int32, .c = 0, .d = 0, .word = 0};
        for (uint32_t step = 0; step < 2; step++)
        {
            // The frame's array at register 4, zeroed, and its first element bound writably at 5.
            if (row.frame != frame_t::none && (row.frame == frame_t::before) == (step == 0))
            {
                code[count++] = {.opcode = opcode_t::address_of, .a = 4, .b = 0, .c = 0, .d = 0, .word = 0};
                code[count++] = {.opcode = opcode_t::zero, .a = 4, .b = 0, .c = 0, .d = 0, .word = 1u << 8};
                code[count++] = {.opcode = opcode_t::array_element_mutable, .a = 5, .b = 4, .c = 1, .d = 0, .word = 1u | 0u << 8};
            }
            if (step == 0)
            {
                code[count++] = {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = row.constant};
                code[count++] = {.opcode = row.element, .a = 2, .b = 0, .c = 1, .d = 0, .word = 1u | row.record << 8};
                if (row.nested)
                {
                    code[count++] = {.opcode = opcode_t::fixed_element, .a = 2, .b = 2, .c = 1, .d = 0, .word = 1u | 2u << 8};
                }
                code[count++] = {.opcode = opcode_t::load_through, .a = 3, .b = 2, .c = int32, .d = 0, .word = 0};
            }
        }
        if (row.frame != frame_t::none)
        {
            code[count++] = {.opcode = opcode_t::zero, .a = 4, .b = 0, .c = 0, .d = 0, .word = 1u << 8};
            code[count++] = {.opcode = opcode_t::load_through, .a = 3, .b = 5, .c = int32, .d = 0, .word = 0};
        }
        code[count++] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
        const bool framed = row.frame != frame_t::none;
        const hand_function_t placed = {.name = "placed", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = framed ? 6u : 4u, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {},
                                         .modes = {}, .slots = {SLOTS, framed ? 1u : 0u}, .memory_size = framed ? 8u : 0u, .counted_first = 0, .counted_count = framed ? 1u : 0u};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &placed, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, bytecode::verify_options_t{.audit_pins = audited});
        bool held = row.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == row.rule && rejection.function == 0;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s of a constant's%s: verified %u, %.*s at offset %u\n", row.name, audited ? ", audited" : "", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
            PYCO_SCRIPT_UNUSED(disassembles_as(context, &program, "", "placed"));
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_reference_inside_a_maps_value_pins_its_map(test::context_t *context)
{
    // 07 R7: a reference into storage held in a map's value, an array's element there or a value of a map there, pins
    // the map's place by its chain, whose place in the map's value is laid out from the map record's value (its second
    // field, where an array's element is its first). The records: 0 a point, 1 a []point, 2 [int32: []point], 3
    // [int32: point], 4 [int32: [int32: point]]; slots 0 and 1 of the outer map's record. The outer map's value is
    // bound writably at position 0, then the inner element or value; the outer map is then cleared (`element_pinned`)
    // or slot 1 is (accepted), and the inner reference is read last, so it is live at the clear.
    using bytecode::instruction_t;
    const uint32_t int32 = static_cast<uint32_t>(bytecode::type_t::int32);
    const uint32_t POINT_FIELDS[] = {int32, int32};
    const uint32_t ARRAY_FIELDS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t ARRAYS_MAP[] = {int32, bytecode::RECORD_BASE + 1};
    const uint32_t POINTS_MAP[] = {int32, bytecode::RECORD_BASE + 0};
    const uint32_t MAPS_MAP[] = {int32, bytecode::RECORD_BASE + 3};
    const hand_record_t RECORDS[] = {{{POINT_FIELDS, 2}},
                                     {{ARRAY_FIELDS, 1}, bytecode::record_kind_t::array},
                                     {{ARRAYS_MAP, 2}, bytecode::record_kind_t::map},
                                     {{POINTS_MAP, 2}, bytecode::record_kind_t::map},
                                     {{MAPS_MAP, 2}, bytecode::record_kind_t::map}};
    const hand_memory_t memory = {.records = {RECORDS, 5}};
    const bytecode::verify_options_t AUDITED = {.audit_pins = true};
    for (uint32_t inner_map = 0; inner_map < 2; inner_map++)
    {
        uint32_t outer = inner_map == 1 ? 4u : 2u;
        for (uint32_t cleared = 0; cleared < 2; cleared++)
        {
            const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, outer, 0}, {bytecode::slot_kind_t::memory, outer, 8}};
            instruction_t code[16] = {};
            uint32_t count = 0;
            for (uint32_t slot = 0; slot < 2; slot++)
            {
                code[count++] = {.opcode = opcode_t::address_of, .a = static_cast<uint8_t>(slot), .b = 0, .c = 0, .d = 0, .word = 8 * slot};
                code[count++] = {.opcode = opcode_t::zero, .a = static_cast<uint8_t>(slot), .b = 0, .c = 0, .d = 0, .word = outer << 8};
            }
            code[count++] = {.opcode = opcode_t::load_immediate, .a = 2, .b = static_cast<uint8_t>(int32), .c = 0, .d = 0, .word = 0};
            code[count++] = {.opcode = opcode_t::map_value_element_mutable, .a = 3, .b = 0, .c = 2, .d = 0, .word = 2u | outer << 8};
            code[count++] = inner_map == 1 ? instruction_t{.opcode = opcode_t::map_value_element_mutable, .a = 4, .b = 3, .c = 2, .d = 0, .word = 2u | 3u << 8}
                                           : instruction_t{.opcode = opcode_t::array_element_mutable, .a = 4, .b = 3, .c = 2, .d = 0, .word = 2u | 0u << 8};
            code[count++] = {.opcode = opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 8 * cleared};
            code[count++] = {.opcode = opcode_t::map_clear, .a = 5, .b = 0, .c = 0, .d = 0, .word = outer << 8};
            code[count++] = {.opcode = opcode_t::load_through, .a = 6, .b = 4, .c = static_cast<uint8_t>(int32), .d = 0, .word = 0};
            code[count++] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            const hand_function_t pinned = {.name = "pinned", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {},
                                            .modes = {}, .slots = {slots, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 2};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &pinned, 1, false, &program, &memory));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, AUDITED);
            bool held = cleared == 1 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::element_pinned;
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("a reference inside a map's %s, slot %u cleared: verified %u, %.*s at offset %u\n", inner_map == 1 ? "map" : "array", cleared, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset);
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&program);
        }
    }
}

// R43's pin pass alone, timed: 240 writable element references live at once, each into an array slot of its own so
// none pins another's array, each bound through `depth` levels of element rows (an array of arrays, `depth` deep, to a
// point, so its chain has `depth` places), then `count` stores through them in turn, with a jump to the next row every
// eight rows so the liveness runs over as many blocks. The records: 0 a point, k an array of k - 1, to
// RECORD_DEPTH_MAXIMUM. Depth 0 is the wide shape: one slot, a struct of 240 arrays of points and an int32 last, each
// array pinned by an element reference into it, and every other row a store into the struct's int32 through the
// slot's reference, its pins' check down a path through the struct's 241 fields. A map shape (07 R7) has maps where the
// nested shape has arrays: record k a map of int32 keys to k - 1, each level bound by `map_value_element_mutable` at
// position 0, which no run reaches but verification takes as any position.
static uint32_t _NESTED_FIELDS[bytecode::RECORD_DEPTH_MAXIMUM];
static uint32_t _MAP_FIELDS[bytecode::RECORD_DEPTH_MAXIMUM][2];
static hand_record_t _NESTED_RECORDS[bytecode::RECORD_DEPTH_MAXIMUM];
static uint32_t _WIDE_FIELDS[241];

static bool _measure_pins(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _pins_shape_t &shape = *static_cast<const _pins_shape_t *>(user_data);
    const uint32_t depth = shape.depth; // levels of element rows, 1 to RECORD_DEPTH_MAXIMUM - 1; 0 the wide shape
    const bool wide = depth == 0;
    constexpr uint32_t REFERENCES = 240;
    static const uint32_t POINT[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
    _NESTED_RECORDS[0] = {{POINT, 2}};
    for (uint32_t level = 1; level <= (wide ? 1 : depth); level++)
    {
        _NESTED_FIELDS[level] = bytecode::RECORD_BASE + level - 1;
        _MAP_FIELDS[level][0] = static_cast<uint32_t>(bytecode::type_t::int32);
        _MAP_FIELDS[level][1] = bytecode::RECORD_BASE + level - 1;
        _NESTED_RECORDS[level] = shape.map ? hand_record_t{{_MAP_FIELDS[level], 2}, bytecode::record_kind_t::map} : hand_record_t{{&_NESTED_FIELDS[level], 1}, bytecode::record_kind_t::array};
    }
    for (uint32_t field = 0; field < REFERENCES; field++)
    {
        _WIDE_FIELDS[field] = bytecode::RECORD_BASE + 1;
    }
    _WIDE_FIELDS[REFERENCES] = static_cast<uint32_t>(bytecode::type_t::int32);
    _NESTED_RECORDS[2] = wide ? hand_record_t{{_WIDE_FIELDS, REFERENCES + 1}} : _NESTED_RECORDS[2];
    const hand_memory_t memory = {{_NESTED_RECORDS, wide ? 3 : depth + 1}, {}, {}, {}, {}, {}};
    const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t slot = 0; slot < (wide ? 1 : REFERENCES) && kept; slot++)
    {
        kept = core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::memory, wide ? 2 : depth, 8 * slot});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0});
    if (wide)
    {
        // The struct's slot in r0 throughout, each array's field reference in r1 and its element's into its own.
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}) &&
               core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8});
        for (uint32_t field = 0; field < REFERENCES && kept; field++)
        {
            kept = core::push(&code, instruction_t{.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8 * field}) &&
                   core::push(&code, instruction_t{.opcode = opcode_t::array_element_mutable, .a = static_cast<uint8_t>(3 + field), .b = 1, .c = 2, .d = 0, .word = 2u | 0u << 8});
        }
    }
    for (uint32_t slot = 0; slot < REFERENCES && kept && !wide; slot++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 8 * slot}) &&
               core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = depth << 8});
        // Each level's element from the last, between r0 and r1, the innermost, a point's, into its own register.
        for (uint32_t level = depth; level >= 1 && kept; level--)
        {
            uint8_t from = static_cast<uint8_t>((depth - level) % 2);
            uint8_t to = level == 1 ? static_cast<uint8_t>(3 + slot) : static_cast<uint8_t>(1 - from);
            kept = shape.map ? core::push(&code, instruction_t{.opcode = opcode_t::map_value_element_mutable, .a = to, .b = from, .c = 2, .d = 0, .word = 2u | level << 8})
                             : core::push(&code, instruction_t{.opcode = opcode_t::array_element_mutable, .a = to, .b = from, .c = 2, .d = 0, .word = 2u | (level - 1) << 8});
        }
    }
    for (uint32_t row = 0; row < count && kept; row++)
    {
        kept = wide && row % 2 == 1 ? core::push(&code, instruction_t{.opcode = opcode_t::store_through, .a = 2, .b = 0, .c = int32, .d = 0, .word = 8 * REFERENCES})
                                    : core::push(&code, instruction_t{.opcode = opcode_t::store_through, .a = 2, .b = static_cast<uint8_t>(3 + row % REFERENCES), .c = int32, .d = 0, .word = 0});
        if (kept && row % 8 == 7)
        {
            kept = core::push(&code, instruction_t{.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}); // to the next row, its offset from it
        }
    }
    // Every reference read at the end, so each is live through every row.
    for (uint32_t slot = 0; slot < REFERENCES && kept; slot++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::load_through, .a = 1, .b = static_cast<uint8_t>(3 + slot), .c = int32, .d = 0, .word = 0});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t pinned = {.name = "pinned", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3 + REFERENCES, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                    .code = {code.data, code.count}, .name_range = {}, .modes = {}, .slots = {slots.data, slots.count}, .memory_size = 8 * REFERENCES + (wide ? 8 : 0), .counted_first = 0, .counted_count = wide ? 1 : REFERENCES};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &pinned, 1, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection, bytecode::verify_options_t{.audit_pins = shape.audited}) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("the pins at %u rows, %u deep: %.*s at offset %u\n", count, depth, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    core::destroy(&slots);
    return kept;
}

// R43.3's overlap rule alone, timed (the auditor's fourth shape): 120 writable element references live at once, each
// into an array slot of its own and bound through `depth` levels of element rows as `_measure_pins` binds them, then
// calls of a function of 120 `&mutable` point parameters, each call's window filled by a move of each reference, so
// every call holds 120 chains of `depth` places apart. `count` rows in all, a call each 121.
static bool _measure_calls(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _pins_shape_t &shape = *static_cast<const _pins_shape_t *>(user_data);
    const uint32_t depth = shape.depth;
    constexpr uint32_t REFERENCES = 120;
    constexpr uint8_t WINDOW = 130;
    static const uint32_t POINT[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
    _NESTED_RECORDS[0] = {{POINT, 2}};
    for (uint32_t level = 1; level <= depth; level++)
    {
        _NESTED_FIELDS[level] = bytecode::RECORD_BASE + level - 1;
        _NESTED_RECORDS[level] = {{&_NESTED_FIELDS[level], 1}, bytecode::record_kind_t::array};
    }
    const hand_memory_t memory = {{_NESTED_RECORDS, depth + 1}, {}, {}, {}, {}, {}};
    const uint8_t int32 = static_cast<uint8_t>(bytecode::type_t::int32);
    static bytecode::type_t parameters[REFERENCES];
    static bytecode::parameter_mode_t modes[REFERENCES];
    static bytecode::slot_t parameter_slots[REFERENCES];
    for (uint32_t parameter = 0; parameter < REFERENCES; parameter++)
    {
        parameters[parameter] = bytecode::type_t::address;
        modes[parameter] = bytecode::parameter_mode_t::mutable_reference;
        parameter_slots[parameter] = {bytecode::slot_kind_t::parameter, 0, parameter};
    }
    static const instruction_t TAKEN[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    core::array_t<bytecode::slot_t> slots = {.allocator = context->allocator};
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = true;
    for (uint32_t slot = 0; slot < REFERENCES && kept; slot++)
    {
        kept = core::push(&slots, bytecode::slot_t{bytecode::slot_kind_t::memory, depth, 8 * slot});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::load_immediate, .a = 2, .b = int32, .c = 0, .d = 0, .word = 0});
    for (uint32_t slot = 0; slot < REFERENCES && kept; slot++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 8 * slot}) &&
               core::push(&code, instruction_t{.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = depth << 8});
        for (uint32_t level = depth; level >= 1 && kept; level--)
        {
            uint8_t from = static_cast<uint8_t>((depth - level) % 2);
            uint8_t to = level == 1 ? static_cast<uint8_t>(3 + slot) : static_cast<uint8_t>(1 - from);
            kept = core::push(&code, instruction_t{.opcode = opcode_t::array_element_mutable, .a = to, .b = from, .c = 2, .d = 0, .word = 2u | (level - 1) << 8});
        }
    }
    for (uint32_t row = 0; row + REFERENCES + 1 <= count && kept; row += REFERENCES + 1)
    {
        for (uint32_t argument = 0; argument < REFERENCES && kept; argument++)
        {
            kept = core::push(&code, instruction_t{.opcode = opcode_t::move, .a = static_cast<uint8_t>(WINDOW + argument), .b = static_cast<uint8_t>(3 + argument), .c = 0, .d = 0, .word = 0});
        }
        kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::call, .a = WINDOW, .b = REFERENCES, .c = 0, .d = 0, .word = 1});
    }
    // Every reference read at the end, so each is live through every call.
    for (uint32_t slot = 0; slot < REFERENCES && kept; slot++)
    {
        kept = core::push(&code, instruction_t{.opcode = opcode_t::load_through, .a = 1, .b = static_cast<uint8_t>(3 + slot), .c = int32, .d = 0, .word = 0});
    }
    kept = kept && core::push(&code, instruction_t{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    const hand_function_t functions[2] = {
        {.name = "caller", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = WINDOW + REFERENCES, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code.data, code.count}, .name_range = {}, .modes = {},
         .slots = {slots.data, slots.count}, .memory_size = 8 * REFERENCES, .counted_first = 0, .counted_count = REFERENCES},
        {.name = "taken", .parameters = {parameters, REFERENCES}, .results = {}, .write_back_count = 0, .frame_size = REFERENCES, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TAKEN, 1}, .name_range = {},
         .modes = {modes, REFERENCES}, .slots = {parameter_slots, REFERENCES}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, functions, 2, false, &program, &memory);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection, bytecode::verify_options_t{.audit_pins = shape.audited}) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("the calls at %u rows, %u deep: %.*s at function %u, offset %u\n", count, depth, static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    core::destroy(&slots);
    return kept;
}

void verifying_pins_is_linear(test::context_t *context)
{
    // R43 under R19 and R20: the pin pass reads the pinned places off the live references at each row, every live
    // register's state, so its work is the rows times the frame's registers, linear in the code; the liveness's fixed
    // point is over the blocks a jump every eight rows makes. `verify` alone, timed up the ladder.
    const char *const names[1] = {"verifying 240 live element references' pins over a growing function"};
    _pins_shape_t flat = {1, false, false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_pins, &flat, 32000));
    const char *const map_names[1] = {"verifying 240 live references into maps' values over a growing function"};
    _pins_shape_t map = {1, false, true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, map_names, 1, _measure_pins, &map, 32000));
}

void the_pins_cost_at_the_top(test::context_t *context)
{
    // R43's figures for the auditor's ruling on the pass's constant: `verify` alone at the ladder's top, 32,000 rows
    // and 240 live references, flat, nested to the record depth's most (63 levels of element rows), and wide (one
    // struct root, its 240 arrays each pinned), the least of three, printed beside each other; the same block with
    // the pass taken out is a build of RX56's edit (06-3's notes, the pins by counts).
    // 07 R7 adds the map shapes, flat and nested to the most, beside them.
    _pins_shape_t shapes[5] = {{1, false, false}, {bytecode::RECORD_DEPTH_MAXIMUM - 1, false, false}, {0, false, false}, {1, false, true}, {bytecode::RECORD_DEPTH_MAXIMUM - 1, false, true}};
    for (_pins_shape_t &shape : shapes)
    {
        double least = 0;
        for (uint32_t run = 0; run < 3; run++)
        {
            double seconds = 0;
            PYCO_SCRIPT_REQUIRE(context, _measure_pins(context, &shape, 32000, &seconds));
            least = run == 0 || seconds < least ? seconds : least;
        }
        if (shape.depth == 0)
        {
            printf("pyco-script-bytecode-tests: the pins at the top, 240 live references into one struct's 240 arrays over 32000 rows: %.3f s\n", least);
        }
        else
        {
            printf("pyco-script-bytecode-tests: the pins at the top, 240 live references %u deep%s over 32000 rows: %.3f s\n", shape.depth, shape.map ? " into maps' values" : "", least);
        }
    }
    // The fourth shape: calls of 120 `&mutable` reference arguments, flat and 63 deep; the same block with the overlap
    // rule taken out is a build of RX59's edit.
    _pins_shape_t calls[2] = {{1, false, false}, {bytecode::RECORD_DEPTH_MAXIMUM - 1, false, false}};
    for (_pins_shape_t &shape : calls)
    {
        double least = 0;
        for (uint32_t run = 0; run < 3; run++)
        {
            double seconds = 0;
            PYCO_SCRIPT_REQUIRE(context, _measure_calls(context, &shape, 32000, &seconds));
            least = run == 0 || seconds < least ? seconds : least;
        }
        printf("pyco-script-bytecode-tests: the calls at the top, 120 reference arguments %u deep over 32000 rows: %.3f s\n", shape.depth, least);
    }
}

void array_records_name_any_record_but_a_cycle_of_arrays_alone(test::context_t *context)
{
    // 06 R25 and 07 R12: an array record's element and a map record's value name any record, a later one included,
    // since a type that holds an array or a map of itself puts that record before its element's or value's, while a
    // struct's field and a map's key still name an earlier record; and a cycle of array or map records alone, an array
    // of itself or two arrays of each other, is refused (record_field), since no source type makes one and such a
    // record would have no value to lay out. The hand builder names earlier
    // records alone, so a later element is written into the block's words after it is built.
    const uint32_t int32 = static_cast<uint32_t>(bytecode::type_t::int32);
    const uint32_t INT_FIELD[] = {int32};
    const uint32_t NODE[] = {int32, bytecode::RECORD_BASE + 0};
    const uint32_t LATER[] = {int32};
    struct trial_t
    {
        const char *name;
        const hand_record_t *records;
        uint32_t count;
        uint32_t patched_field; // the record field word rewritten, or UINT32_MAX
        uint32_t patched_to;
        bool accepted;
    };
    // []node before node: record 0 the array, its element record 1 once patched; record 1 the struct {int32, []node}.
    const hand_record_t TREE[] = {{{INT_FIELD, 1}, bytecode::record_kind_t::array}, {{NODE, 2}}};
    // An array of itself: record 0's element record 0.
    const hand_record_t SELF[] = {{{INT_FIELD, 1}, bytecode::record_kind_t::array}};
    // Two arrays of each other: record 1's element record 0 as built, record 0's patched to record 1.
    const hand_record_t PAIR[] = {{{INT_FIELD, 1}, bytecode::record_kind_t::array}, {{NODE + 1, 1}, bytecode::record_kind_t::array}};
    // A struct naming a later record: record 0 {int32} patched to name record 1.
    const hand_record_t STRUCT_LATER[] = {{{LATER, 1}}, {{INT_FIELD, 1}}};
    // 07 R12, a map's value as an array's element: [int32: node] before node, record 0 the map, its value patched to
    // record 1; a map of itself, its value patched to record 0; a map whose key is a later record, its key patched to
    // record 1, which R3 refuses (a key is earlier); and an array and a map of each other, record 0 the array patched
    // to name record 1, the map [int32: record 0].
    const uint32_t KEY_VALUE[] = {int32, int32};
    const hand_record_t MAP_TREE[] = {{{KEY_VALUE, 2}, bytecode::record_kind_t::map}, {{NODE, 2}}};
    const hand_record_t MAP_SELF[] = {{{KEY_VALUE, 2}, bytecode::record_kind_t::map}};
    const hand_record_t ARRAY_MAP[] = {{{INT_FIELD, 1}, bytecode::record_kind_t::array}, {{NODE, 2}, bytecode::record_kind_t::map}};
    const trial_t TRIALS[] = {
        {"an array before the struct that holds it", TREE, 2, 0, bytecode::RECORD_BASE + 1, true},
        {"an array of itself", SELF, 1, 0, bytecode::RECORD_BASE + 0, false},
        {"two arrays of each other", PAIR, 2, 0, bytecode::RECORD_BASE + 1, false},
        {"a struct naming a later record", STRUCT_LATER, 2, 0, bytecode::RECORD_BASE + 1, false},
        {"a map before the struct that holds it", MAP_TREE, 2, 1, bytecode::RECORD_BASE + 1, true},
        {"a map of itself", MAP_SELF, 1, 1, bytecode::RECORD_BASE + 0, false},
        {"a map whose key is a later record", MAP_TREE, 2, 0, bytecode::RECORD_BASE + 1, false},
        {"an array and a map of each other", ARRAY_MAP, 2, 0, bytecode::RECORD_BASE + 1, false},
    };
    const instruction_t code[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    for (const trial_t &trial : TRIALS)
    {
        const hand_memory_t memory = {{trial.records, trial.count}, {}, {}, {}, {}, {}};
        const hand_function_t plain = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 1}, .name_range = {},
                                        .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &plain, 1, false, &program, &memory));
        _section<uint32_t>(&program, bytecode::_section_t::record_fields)[trial.patched_field] = trial.patched_to;
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_field;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", trial.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_record_pushed_from_its_arrays_holder_is_refused(test::context_t *context)
{
    // 06 R25, AQ227: with `node { value int32, children []node }` as records 0 (the array, its element patched to
    // record 1) and 1, a push into a node's `children` of that node itself, the array's word inside the source's
    // bytes, is refused (record_source_meets_destination), as are a store into its element 0 and an insert of the
    // node; a push or a store of another node's slot, a place apart from the array's, is accepted.
    const uint32_t int32 = static_cast<uint32_t>(bytecode::type_t::int32);
    const uint32_t ONE_FIELD[] = {int32};
    const uint32_t NODE[] = {int32, bytecode::RECORD_BASE + 0};
    const hand_record_t RECORDS[] = {{{ONE_FIELD, 1}, bytecode::record_kind_t::array}, {{NODE, 2}}};
    const hand_memory_t MEMORY = {{RECORDS, 2}, {}, {}, {}, {}, {}};
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, 1, 0}, {bytecode::slot_kind_t::memory, 1, 16}};
    struct trial_t
    {
        const char *name;
        instruction_t writing;
        bool accepted;
    };
    // r0 the node in slot 0, r1 its children's word, r2 the node in slot 1, r3 the index 0 and r4 element 0 of r1.
    const trial_t TRIALS[] = {
        {"the node pushed into its own children", {.opcode = opcode_t::array_push_record, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8}, false},
        {"another node pushed into them", {.opcode = opcode_t::array_push_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 1u << 8}, true},
        {"the node stored into its own element", {.opcode = opcode_t::array_store_record, .a = 0, .b = 1, .c = 3, .d = 0, .word = 1u << 8}, false},
        {"another node stored into its element", {.opcode = opcode_t::array_store_record, .a = 2, .b = 1, .c = 3, .d = 0, .word = 1u << 8}, true},
        {"the node inserted into its own children", {.opcode = opcode_t::array_insert_record, .a = 1, .b = 0, .c = 3, .d = 0, .word = 1u << 8}, false},
    };
    for (const trial_t &trial : TRIALS)
    {
        const instruction_t code[] = {
            {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
            {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
            {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::array_push_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 1u << 8}, // one element, so a store at 0 is in bounds at run time
            trial.writing,
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t main_function = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 9},
                                                .name_range = {}, .modes = {}, .slots = {SLOTS, 2}, .memory_size = 32, .counted_first = 0, .counted_count = 2};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &main_function, 1, false, &program, &MEMORY));
        _section<uint32_t>(&program, bytecode::_section_t::record_fields)[0] = bytecode::RECORD_BASE + 1; // the array's element, record 1, after the builder's check of earlier records
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_source_meets_destination;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", trial.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void a_record_inserted_from_its_maps_holder_is_refused(test::context_t *context)
{
    // 07 R12, as AQ227's case for an array: with `node { value int32, children [int32: node] }` as records 0 (the
    // map, its value patched to record 1, a later record, which R12 allows a map's value) and 1, an insert into a
    // node's `children` of that node itself, the map's word inside the source's bytes, is refused
    // (record_source_meets_destination); an insert of another node's slot, a place apart from the map's, is accepted.
    const uint32_t int32 = static_cast<uint32_t>(bytecode::type_t::int32);
    const uint32_t KEY_VALUE[] = {int32, int32};
    const uint32_t NODE[] = {int32, bytecode::RECORD_BASE + 0};
    const hand_record_t RECORDS[] = {{{KEY_VALUE, 2}, bytecode::record_kind_t::map}, {{NODE, 2}}};
    const hand_memory_t MEMORY = {{RECORDS, 2}, {}, {}, {}, {}, {}};
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, 1, 0}, {bytecode::slot_kind_t::memory, 1, 16}};
    struct trial_t
    {
        const char *name;
        instruction_t writing;
        bool accepted;
    };
    // r0 the node in slot 0, r1 its children's map word, r2 the node in slot 1, r3 the key 0.
    const trial_t TRIALS[] = {
        {"the node inserted into its own children", {.opcode = opcode_t::map_insert, .a = 1, .b = 3, .c = 0, .d = 0, .word = 0u << 8}, false},
        {"another node inserted into them", {.opcode = opcode_t::map_insert, .a = 1, .b = 3, .c = 2, .d = 0, .word = 0u << 8}, true},
    };
    for (const trial_t &trial : TRIALS)
    {
        const instruction_t code[] = {
            {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
            {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
            {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 0},
            trial.writing,
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t main_function = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 8},
                                                .name_range = {}, .modes = {}, .slots = {SLOTS, 2}, .memory_size = 32, .counted_first = 0, .counted_count = 2};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &main_function, 1, false, &program, &MEMORY));
        _section<uint32_t>(&program, bytecode::_section_t::record_fields)[1] = bytecode::RECORD_BASE + 1; // the map's value, record 1, after the builder's check of earlier records
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_source_meets_destination;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", trial.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

namespace
{
    // The 64-bit inverse of `x` (odd) by Newton's iteration, each step doubling its correct bits.
    uint64_t _inverse(uint64_t x)
    {
        uint64_t inverse = x;
        for (uint32_t step = 0; step < 6; step++)
        {
            inverse *= 2 - x * inverse;
        }
        return inverse;
    }

    // core::mix64's inverse: each `x ^= x >> 33` its own inverse, each product undone by its constant's inverse.
    uint64_t _unmix64(uint64_t value)
    {
        value ^= value >> 33;
        value *= _inverse(0xC4CEB9FE1A85EC53ull);
        value ^= value >> 33;
        value *= _inverse(0xFF51AFD7ED558CCDull);
        value ^= value >> 33;
        return value;
    }

    // R15's load base: record 0 [uint64: int32], one map of 64 keys whose hashes under seed 0 share their high 32 bits,
    // so every key has one home slot in any index and its slot's 32 bits are every other's: the keys built by mix64's
    // inverse, `unmix64(0xDEADBEEF << 32 | 2i)`, each key's value its number. `main` returns nothing.
    constexpr uint32_t _SHARED_KEYS = 64;
    const uint32_t SHARED_FIELDS[] = {static_cast<uint32_t>(type_t::uint64), static_cast<uint32_t>(type_t::int32)};
    const hand_record_t SHARED_RECORDS[] = {{{SHARED_FIELDS, 2}, bytecode::record_kind_t::map}};
    const bytecode::instruction_t SHARED_CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t SHARED_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SHARED_CODE, 1}, .name_range = {}, .modes = {}, .slots = {},
         .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };

    void _shared_bytes(uint8_t *bytes)
    {
        for (uint32_t key = 0; key < _SHARED_KEYS; key++)
        {
            uint64_t bits = _unmix64(0xDEADBEEFull << 32 | uint64_t{2 * key});
            int32_t value = static_cast<int32_t>(key);
            memcpy(bytes + 8 * key, &bits, sizeof(bits));
            memcpy(bytes + 8 * _SHARED_KEYS + 4 * key, &value, sizeof(value));
        }
    }

    // The entry holding `key` in the loaded block, probed as the VM probes it, or UINT32_MAX.
    uint32_t _probe(const bytecode::map_header_t *header, uint64_t key)
    {
        uint64_t stored = core::mix64(key ^ header->seed) | 1;
        const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
        const uint64_t *index = reinterpret_cast<const uint64_t *>(entries + uint64_t{header->capacity} * header->entry_bytes);
        uint64_t mask = (uint64_t{1} << header->index_bits) - 1;
        for (uint64_t slot = stored >> (64 - header->index_bits);; slot = (slot + 1) & mask)
        {
            if (index[slot] == 0)
            {
                return UINT32_MAX;
            }
            uint32_t at = static_cast<uint32_t>(index[slot]) - 1;
            uint64_t held = 0;
            uint64_t bits = 0;
            memcpy(&held, entries + uint64_t{at} * header->entry_bytes, sizeof(held));
            memcpy(&bits, entries + uint64_t{at} * header->entry_bytes + bytecode::MAP_KEY_OFFSET, sizeof(bits));
            if (held == stored && bits == key)
            {
                return at;
            }
        }
    }
} // namespace

void a_constant_map_loads_whole_or_refused_clean(test::context_t *context)
{
    // R15: a constant map of 64 keys sharing one home slot and their index's 32 bits, the worst its hashes can be, is
    // built at load under seed 0: every key found at its own entry, each holding its value, a key it lacks not found,
    // and the block held to its rules (`map_block_holds`); and a refusal at each allocation of the load in turn ends
    // `refused` with nothing left, the block still the caller's.
    static uint8_t bytes[8 * _SHARED_KEYS + 4 * _SHARED_KEYS];
    _shared_bytes(bytes);
    const hand_map_t maps[1] = {{0, _SHARED_KEYS, {bytes, sizeof(bytes)}, 0}};
    const hand_memory_t memory = {.records = {SHARED_RECORDS, 1}, .maps = {maps, 1}};
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, SHARED_FUNCTIONS, 1, false, &program, &memory));
    bytecode::rejection_t rejection = {};
    bytecode::verified_program_t verified = {};
    PYCO_SCRIPT_REQUIRE(context, bytecode::verify(context->allocator, &program, &rejection, &verified) == bytecode::verified_t::accepted);
    const bytecode::map_header_t *header = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(bytecode::map_word(&verified, 0)));
    PYCO_SCRIPT_REQUIRE(context, header != nullptr);
    bool found = header->count == bytecode::MAP_PROGRAMS && header->length == _SHARED_KEYS && header->seed == 0 && bytecode::map_block_holds(&verified, header);
    for (uint32_t key = 0; key < _SHARED_KEYS && found; key++)
    {
        uint32_t at = _probe(header, _unmix64(0xDEADBEEFull << 32 | uint64_t{2 * key}));
        int32_t value = -1;
        if (at != UINT32_MAX)
        {
            memcpy(&value, reinterpret_cast<const uint8_t *>(header + 1) + uint64_t{at} * header->entry_bytes + header->value_offset, sizeof(value));
        }
        found = at == key && value == static_cast<int32_t>(key);
    }
    found = found && _probe(header, _unmix64(0xDEADBEEFull << 32 | uint64_t{2 * _SHARED_KEYS})) == UINT32_MAX;
    PYCO_SCRIPT_CHECK(context, found);
    bytecode::destroy(&verified);
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 1000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = 0};
        bytecode::program_t built = {};
        if (!build_hand(core::allocator_of(&tracking), SHARED_FUNCTIONS, 1, false, &built, &memory))
        {
            clean = false;
            core::destroy(&tracking);
            break;
        }
        tracking.fail_at = core::allocation_count(&tracking) + refused;
        bytecode::verified_program_t made = {};
        bytecode::verified_t outcome = bytecode::verify(core::allocator_of(&tracking), &built, &rejection, &made);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        bool kept = reached ? outcome == bytecode::verified_t::refused && built.block != nullptr : outcome == bytecode::verified_t::accepted;
        if (outcome == bytecode::verified_t::accepted)
        {
            bytecode::destroy(&made);
        }
        else
        {
            bytecode::destroy(&built);
        }
        clean = kept && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!clean)
        {
            printf("refusing allocation %llu of a map's load: verified %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(outcome));
        }
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-bytecode-tests: a map's load refused at each allocation in turn: %llu\n", static_cast<unsigned long long>(refused - 1));
    PYCO_SCRIPT_CHECK(context, clean && refused > 3 && refused < 1000);
}

// ---- constant maps' cost in the block's bytes (AQ247) ---------------------------------------------------------------

namespace
{
    // AQ247's shapes, each block growing linearly in `count`: (a) `[string: int32]` of `count` keys naming by turns
    // two strings of 8 * `count` bytes that differ in their last byte, rejected, every other key equal; (b) the same
    // strings as a struct key's field beside the key's number, accepted; (c) a pool of `count` equal strings of 256
    // bytes and a map of one key, accepted: the builder interns its strings, so they are built distinct, their last
    // four bytes their number, and then made equal in the block, as an untrusted block may hold them. `main` returns
    // nothing.
    enum class _pool_shape_t : uint32_t
    {
        alternating,
        paired,
        equal_strings,
    };

    const uint32_t POOL_MAP_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const uint32_t POOL_PAIR_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const uint32_t POOL_PAIR_MAP_FIELDS[] = {bytecode::RECORD_BASE + 1, static_cast<uint32_t>(type_t::int32)};
    const hand_record_t POOL_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{POOL_MAP_FIELDS, 2}, bytecode::record_kind_t::map}};
    const hand_record_t POOL_PAIR_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{POOL_PAIR_FIELDS, 2}}, {{POOL_PAIR_MAP_FIELDS, 2}, bytecode::record_kind_t::map}};

    // The shape's program from `allocator`, unverified, or false when it was refused.
    bool _pool_program(const allocator_t *allocator, _pool_shape_t shape, uint32_t count, bytecode::program_t *program)
    {
        bool paired = shape == _pool_shape_t::paired;
        uint32_t strings = shape == _pool_shape_t::equal_strings ? count : 2;
        uint64_t length = shape == _pool_shape_t::equal_strings ? 256 : 8 * uint64_t{count};
        uint32_t keys = shape == _pool_shape_t::equal_strings ? 1 : count;
        uint64_t key_size = paired ? 16 : 8;
        core::array_t<char> text = {.allocator = allocator};
        core::array_t<core::string_view_t> views = {.allocator = allocator};
        core::array_t<uint8_t> bytes = {.allocator = allocator};
        uint64_t values_at = bytecode::map_values_offset(keys, key_size);
        bool kept = core::resize(&text, static_cast<uint32_t>(length * strings)) && core::resize(&views, strings) && core::resize(&bytes, static_cast<uint32_t>(values_at + 4 * uint64_t{keys}));
        if (kept)
        {
            memset(text.data, 'a', text.count);
            for (uint32_t index = 0; index < strings; index++)
            {
                char *first = text.data + index * length;
                views.data[index] = {.data = first, .length = static_cast<uint32_t>(length)};
                // Distinct by their last bytes: the two by one, the equal ones' by four letters of their number.
                for (uint32_t digit = 0; digit < (shape == _pool_shape_t::equal_strings ? 4u : 1u); digit++)
                {
                    first[length - 1 - digit] = static_cast<char>('a' + (index >> (4 * digit)) % 16);
                }
            }
            memset(bytes.data, 0, bytes.count);
            for (uint32_t key = 0; key < keys; key++)
            {
                uint64_t word = 1 + key % 2;
                int32_t number = static_cast<int32_t>(key);
                memcpy(bytes.data + key * key_size, &word, sizeof(word));
                if (paired)
                {
                    memcpy(bytes.data + key * key_size + 8, &number, sizeof(number));
                }
                memcpy(bytes.data + values_at + 4 * uint64_t{key}, &number, sizeof(number));
            }
        }
        const bytecode::instruction_t CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
        const hand_function_t FUNCTIONS[1] = {{.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CODE, 1},
                                               .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0}};
        const hand_map_t MAPS[1] = {{paired ? 2u : 1u, keys, {bytes.data, bytes.count}, 0}};
        const hand_memory_t memory = {.records = paired ? core::view_t<const hand_record_t>{POOL_PAIR_RECORDS, 3} : core::view_t<const hand_record_t>{POOL_RECORDS, 2}, .constants = {}, .strings = {views.data, views.count},
                                      .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {MAPS, 1}};
        kept = kept && build_unverified(allocator, FUNCTIONS, 1, false, program, &memory);
        if (kept && shape == _pool_shape_t::equal_strings)
        {
            // Each string's bytes made the first's, in place: one length, so the block's layout stands.
            const uint32_t *directory = _section<uint32_t>(program, bytecode::_section_t::string_directory);
            uint8_t *pool = _section<uint8_t>(program, bytecode::_section_t::strings);
            for (uint32_t index = 1; index < strings; index++)
            {
                memcpy(pool + directory[index] + sizeof(bytecode::string_header_t), pool + directory[0] + sizeof(bytecode::string_header_t), static_cast<size_t>(length));
            }
        }
        core::destroy(&bytes);
        core::destroy(&views);
        core::destroy(&text);
        return kept;
    }

    // The shape's verify timed, then, where it is accepted, its load.
    bool _measure_pool(test::context_t *context, void *user_data, uint32_t count, double *seconds)
    {
        _pool_shape_t shape = *static_cast<const _pool_shape_t *>(user_data);
        bool accepted = shape != _pool_shape_t::alternating;
        bytecode::program_t program = {};
        if (!_pool_program(context->allocator, shape, count, &program))
        {
            return false;
        }
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        bool held = accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::map_pool;
        if (held && accepted)
        {
            bytecode::verified_program_t loaded = {};
            started = clock();
            held = bytecode::verify(context->allocator, &program, &rejection, &loaded) == bytecode::verified_t::accepted;
            seconds[1] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
            if (held)
            {
                bytecode::destroy(&loaded); // it took the block
                program = {};
            }
        }
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("the pool's shape %u at %u: verified %u, %.*s\n", static_cast<uint32_t>(shape), count, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        bytecode::destroy(&program);
        return held;
    }
} // namespace

void constant_maps_cost_their_blocks_bytes(test::context_t *context)
{
    // AQ247: verify's and load's work on the constant maps is n log n in the block's bytes, whatever its strings: each
    // string hashed once and ranked, a key's string read never. The keys and the strings' bytes grow together, so a
    // string read a comparison grows as their product; the equal strings' sort reads a run's bytes a log of times.
    const _pool_shape_t alternating = _pool_shape_t::alternating;
    const char *const verified[1] = {"verifying a map whose keys name two long strings by turns"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, verified, 1, _measure_pool, const_cast<_pool_shape_t *>(&alternating), 40000));
    const _pool_shape_t paired = _pool_shape_t::paired;
    const char *const pairs[2] = {"verifying a map of struct keys naming two long strings", "loading it"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, pairs, 2, _measure_pool, const_cast<_pool_shape_t *>(&paired), 40000));
    const _pool_shape_t equal = _pool_shape_t::equal_strings;
    const char *const equals[2] = {"verifying a pool of equal strings beside a map", "loading it"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, equals, 2, _measure_pool, const_cast<_pool_shape_t *>(&equal), 40000));
}

void a_maps_word_is_no_field_of_its_slot(test::context_t *context)
{
    // AQ262: a map's record lists its key's and its value's types as fields at 0, for its layout alone; its slot is one
    // word, no place in it a field's. With record 0 [int32: int32] and record 2 [int32: point] (point record 1), a
    // load or a store of an int32 at 0 through a reference to the first map's own slot, and a field reference at 0
    // into the second's (a struct's walk took the last field at 0, the point, for a field there), are each refused;
    // an int32 read at 0 of a point is accepted. (The long fuzz's mutant on
    // 63b202d, seed 2302274748: a `map_value_element_mutable`'s register moved, so the next rows read and wrote the
    // map's word as its int32 key, and the run broke memory.)
    const uint32_t int32 = static_cast<uint32_t>(bytecode::type_t::int32);
    const uint32_t KEY_VALUE[] = {int32, int32};
    const uint32_t POINT[] = {int32, int32};
    const uint32_t POINT_VALUED[] = {int32, bytecode::RECORD_BASE + 1};
    const hand_record_t RECORDS[] = {{{KEY_VALUE, 2}, bytecode::record_kind_t::map}, {{POINT, 2}}, {{POINT_VALUED, 2}, bytecode::record_kind_t::map}};
    const hand_memory_t MEMORY = {{RECORDS, 3}, {}, {}, {}, {}, {}};
    const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, 0, 0}, {bytecode::slot_kind_t::memory, 2, 8}, {bytecode::slot_kind_t::memory, 1, 16}};
    struct trial_t
    {
        const char *name;
        instruction_t reached;
        bool accepted;
        bytecode::rule_t rule;
    };
    // r0 the first map's slot, r1 the second's, r2 the point's, r3 an int32.
    const trial_t TRIALS[] = {
        {"an int32 loaded at 0 of a map's slot", {.opcode = opcode_t::load_through, .a = 3, .b = 0, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 0}, false, bytecode::rule_t::reference_record},
        {"an int32 stored at 0 of a map's slot", {.opcode = opcode_t::store_through, .a = 3, .b = 0, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 0}, false, bytecode::rule_t::reference_record},
        {"a field reference at 0 of a map's slot", {.opcode = opcode_t::address_field, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0}, false, bytecode::rule_t::field_offset},
        {"an int32 loaded at 0 of a point", {.opcode = opcode_t::load_through, .a = 3, .b = 2, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 0}, true, bytecode::rule_t{}},
    };
    for (const trial_t &trial : TRIALS)
    {
        const instruction_t code[] = {
            {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
            {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
            {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
            {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
            {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},
            {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
            {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 7},
            trial.reached,
            {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        };
        const hand_function_t main_function = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, 9},
                                                .name_range = {}, .modes = {}, .slots = {SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 2};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &main_function, 1, false, &program, &MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool held = trial.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == trial.rule && rejection.offset == 14;
        if (!held)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u\n", trial.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
    }
}

void an_elements_holder_is_written(test::context_t *context)
{
    // AQ265: an element row reads its holder's slot, so the holder is written before it (`slot_unwritten` at the row).
    // dd85112's block target found a map's value taken through a function's result slot before the result was
    // written; the walk had no case for an element row, and the element target it made was taken as written. Each row
    // of the three families over its holder in an unwritten result slot, and a fixed array's over an unwritten local
    // (a plain one, outside the counted run, so its bytes are the frame's): refused at the row; each again with its
    // holder zeroed first, accepted. A span's row reads a span parameter, written at the entry, or a made span (R27).
    const uint8_t int32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t POINT = 0;
    const uint32_t POINTS = 1;
    const uint32_t FIXED = 2;
    const uint32_t MAP = 3;
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t OF_POINTS[] = {bytecode::RECORD_BASE + POINT};
    const uint32_t MAP_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + POINT};
    const hand_record_t RECORDS[] = {{{POINT_FIELDS, 2}}, {{OF_POINTS, 1}, bytecode::record_kind_t::array}, {{OF_POINTS, 1}, bytecode::record_kind_t::fixed, 2}, {{MAP_FIELDS, 2}, bytecode::record_kind_t::map}};
    const hand_memory_t MEMORY = {{RECORDS, 4}, {}, {}, {}, {}, {}};
    const type_t RESULT_ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t RESULT_MODE[] = {bytecode::parameter_mode_t::value};
    struct row_t
    {
        opcode_t opcode;
        uint32_t holder;
        bool local; // the holder a local memory slot, else the function's result
    };
    const row_t ROWS[] = {
        {opcode_t::array_element, POINTS, false},
        {opcode_t::array_element_mutable, POINTS, false},
        {opcode_t::fixed_element, FIXED, false},
        {opcode_t::fixed_element_mutable, FIXED, false},
        {opcode_t::map_value_element, MAP, false},
        {opcode_t::map_value_element_mutable, MAP, false},
        {opcode_t::fixed_element, FIXED, true},
        {opcode_t::fixed_element_mutable, FIXED, true},
    };
    for (const row_t &row : ROWS)
    {
        for (uint32_t zeroed = 0; zeroed < 2; zeroed++)
        {
            instruction_t code[8] = {};
            uint32_t count = 0;
            uint32_t at = 0; // the element row's offset in words
            if (row.local)
            {
                code[count++] = {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
                at += 2;
            }
            if (zeroed == 1)
            {
                code[count++] = {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = row.holder << 8};
                at += 2;
            }
            code[count++] = {.opcode = opcode_t::load_immediate, .a = 1, .b = int32, .c = 0, .d = 0, .word = 0};
            at += 2;
            code[count++] = {.opcode = row.opcode, .a = 2, .b = 0, .c = 1, .d = 0, .word = 1u | (row.holder == POINTS ? POINT : row.holder) << 8};
            code[count++] = {.opcode = opcode_t::load_through, .a = 3, .b = 2, .c = int32, .d = 0, .word = 0};
            code[count++] = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
            const bytecode::slot_t LOCAL_SLOT[] = {{bytecode::slot_kind_t::memory, row.holder, 0}};
            const bytecode::slot_t HOLDER_RESULT[] = {{bytecode::slot_kind_t::result, row.holder, 0}};
            const hand_function_t function = row.local ? hand_function_t{.name = "local", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                                                         .code = {code, count}, .name_range = {}, .modes = {}, .slots = {LOCAL_SLOT, 1}, .memory_size = 16, .counted_first = 0, .counted_count = 0}
                                                       : hand_function_t{.name = "result", .parameters = {RESULT_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0,
                                                                         .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {RESULT_MODE, 1}, .slots = {HOLDER_RESULT, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program, &MEMORY));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
            bool held = zeroed == 1 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::slot_unwritten && rejection.offset == at;
            if (!held)
            {
                core::string_view_t opcode = bytecode::opcode_info(row.opcode).name;
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("%.*s over %s %s: verified %u, %.*s at offset %u, not %s at %u\n", static_cast<int>(opcode.length), opcode.data, row.local ? "a local" : "the result", zeroed == 1 ? "zeroed first" : "unwritten",
                       static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.offset, zeroed == 1 ? "accepted" : "slot_unwritten", at);
                PYCO_SCRIPT_UNUSED(disassembles_as(context, &program, "", "the holder's program"));
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&program);
        }
    }
}

void a_fixed_array_of_none_is_counted_nowhere(test::context_t *context)
{
    // AQ651: a fixed array of no element holds nothing, whatever its element holds. Called counted, its slot made a
    // function's counted run of no word, which a call zeroes a word at a time, past the frame's memory. Each record
    // alone in a function's slot: refused with the slot in the counted run where the record holds nothing counted, and
    // out of it where it does; accepted the other way, and the run's own table (`record_counted`) says the same.
    const uint32_t NAME = 0;
    const uint32_t NAMES = 1; // [0]string
    const uint32_t OF_NAME[] = {bytecode::RECORD_BASE + NAME};
    const uint32_t OF_NAMES[] = {bytecode::RECORD_BASE + NAMES};
    const uint32_t BOTH[] = {bytecode::RECORD_BASE + NAMES, bytecode::RECORD_BASE + NAME};
    const hand_record_t RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                     {{OF_NAME, 1}, bytecode::record_kind_t::fixed, 0},
                                     {{OF_NAMES, 1}},                                   // a struct that holds one alone
                                     {{OF_NAMES, 1}, bytecode::record_kind_t::fixed, 3}, // three of them
                                     {{BOTH, 2}},                                       // one beside a string
                                     {{OF_NAME, 1}, bytecode::record_kind_t::fixed, 1}};
    const bool COUNTED[] = {true, false, false, false, true, true};
    const uint32_t SIZES[] = {8, 1, 1, 3, 16, 8}; // one of no element is a byte, as an empty struct is (09)
    static_assert(PYCO_SCRIPT_COUNT_OF(COUNTED) == PYCO_SCRIPT_COUNT_OF(RECORDS) && PYCO_SCRIPT_COUNT_OF(SIZES) == PYCO_SCRIPT_COUNT_OF(RECORDS), "each record's counting and size");
    const hand_memory_t MEMORY = {{RECORDS, PYCO_SCRIPT_COUNT_OF(RECORDS)}, {}, {}, {}, {}, {}};
    const instruction_t CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    for (uint32_t record = 0; record < PYCO_SCRIPT_COUNT_OF(RECORDS); record++)
    {
        for (uint32_t run = 0; run < 2; run++)
        {
            const bytecode::slot_t SLOT[] = {{bytecode::slot_kind_t::memory, record, 0}};
            const hand_function_t function = {.name = "held", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                              .code = {CODE, 1}, .name_range = {}, .modes = {}, .slots = {SLOT, 1}, .memory_size = SIZES[record], .counted_first = 0, .counted_count = run};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &program, &MEMORY));
            bytecode::rejection_t rejection = {};
            bytecode::verified_program_t verified = {};
            bytecode::verified_t outcome = bytecode::verify(context->allocator, &program, &rejection, &verified);
            bool right = (run == 1) == COUNTED[record];
            bool held = right ? outcome == bytecode::verified_t::accepted : outcome == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_counted;
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RECORDS) && held && right; index++)
            {
                held = bytecode::record_counted(&verified, index) == COUNTED[index];
            }
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("record %u, %u counted slots: verified %u, %.*s\n", record, run, static_cast<uint32_t>(outcome), static_cast<int>(name.length), name.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&verified);
            bytecode::destroy(&program);
        }
    }
}

void a_payload_is_a_structure_record(test::context_t *context)
{
    // AQ295: an enum's case's payload and an optional's are each a structure record, named by the one kind they may
    // be. Each of a vector, a `quat`, a matrix and a string as an enum's and as an optional's payload is `record_case`
    // (the list of what a payload may not be had no `vector`, `quaternion` or `matrix`); a span's is `record_field`
    // first, where no record holds a span (07 R23); a struct's is accepted. Each record before the one that lists it.
    constexpr uint32_t R = bytecode::RECORD_BASE;
    static const uint32_t FLOATS[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float32)};
    static const uint32_t COLUMNS[] = {R + 0, R + 0, R + 0};
    static const uint32_t INT[] = {static_cast<uint32_t>(type_t::int32)};
    struct payload_t
    {
        const char *name;
        uint32_t record; // among the records below
        bytecode::rule_t rule;
        bool accepted;
    };
    const payload_t PAYLOADS[] = {
        {"a vector", 0, bytecode::rule_t::record_case, false},
        {"a quat", 1, bytecode::rule_t::record_case, false},
        {"a matrix", 2, bytecode::rule_t::record_case, false},
        {"a span", 3, bytecode::rule_t::record_field, false},
        {"a string", 4, bytecode::rule_t::record_case, false},
        {"a struct", 5, bytecode::rule_t::record_case, true},
    };
    for (const payload_t &payload : PAYLOADS)
    {
        for (uint32_t optional = 0; optional < 2; optional++)
        {
            const uint32_t listed[] = {R + payload.record};
            const hand_record_t records[] = {
                {{FLOATS, 3}, bytecode::record_kind_t::vector},
                {{FLOATS, 4}, bytecode::record_kind_t::quaternion},
                {{COLUMNS, 3}, bytecode::record_kind_t::matrix},
                {{INT, 1}, bytecode::record_kind_t::span},
                {{nullptr, 0}, bytecode::record_kind_t::string},
                {{INT, 1}, bytecode::record_kind_t::structure},
                {{listed, 1}, optional == 1 ? bytecode::record_kind_t::optional : bytecode::record_kind_t::enumeration},
            };
            const hand_memory_t memory = {{records, PYCO_SCRIPT_COUNT_OF(records)}, {}};
            const bytecode::instruction_t nothing[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
            const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {nothing, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
            bytecode::program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
            bytecode::rejection_t rejection = {};
            bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
            bool held = payload.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == payload.rule;
            if (!held)
            {
                core::string_view_t name = bytecode::rule_name(rejection.rule);
                printf("%s as an %s's payload: verified %u, %.*s\n", payload.name, optional == 1 ? "optional" : "enum", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&program);
        }
    }
}

void a_fields_default_is_a_value_of_its_type(test::context_t *context)
{
    // The defaults a host's own values begin with (plans/007-boundary 03-3), written by `initialize` as they stand:
    // each is a value of its field's type, in a struct, by the structs' forms and then their fields, rising, which the
    // search needs.
    const uint32_t LONE[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t PAIR[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE};
    const hand_record_t records[] = {{{LONE, 1}}, {{PAIR, 2}}};
    const uint8_t bytes[] = {1, 0, 0, 0, 2, 0, 0, 0};
    const hand_constant_t constants[] = {{0, {bytes, 4}, {}}, {1, {bytes, 8}, {}}};
    const bytecode::text_child_input_t OF_LONE[] = {{core::text("x"), 0, 0}};
    const bytecode::text_child_input_t OF_PAIR[] = {{core::text("x"), 0, 0}, {core::text("inner"), 1, 0}};
    const hand_text_form_t forms[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int32), {}}, {bytecode::text_kind_t::structure, core::text("lone"), 0, {OF_LONE, 1}}, {bytecode::text_kind_t::structure, core::text("pair"), 1, {OF_PAIR, 2}}};
    const uint32_t RIGHT[] = {1, 0, 7, 0, 2, 0, 3, 0, 2, 1, 0, 0}; // each a form, a field and a value's two words
    struct broken_t
    {
        const char *name;
        uint32_t words[12];
        bool accepted;
    };
    const broken_t BROKEN[] = {
        {"as they were built", {1, 0, 7, 0, 2, 0, 3, 0, 2, 1, 0, 0}, true},
        {"the structs out of order", {2, 0, 3, 0, 1, 0, 7, 0, 2, 1, 0, 0}, false},
        {"the fields out of order", {1, 0, 7, 0, 2, 1, 0, 0, 2, 0, 3, 0}, false},
        {"one field's twice", {1, 0, 7, 0, 2, 0, 3, 0, 2, 0, 3, 0}, false},
        {"a number of more bits than its type's", {1, 0, 7, 1, 2, 0, 3, 0, 2, 1, 0, 0}, false},
        {"another record's constant", {1, 0, 7, 0, 2, 0, 3, 0, 2, 1, 1, 0}, false},
        {"a constant past the constants", {1, 0, 7, 0, 2, 0, 3, 0, 2, 1, 2, 0}, false},
        {"a scalar's form", {0, 0, 7, 0, 2, 0, 3, 0, 2, 1, 0, 0}, false},
        {"a form past the forms", {1, 0, 7, 0, 2, 0, 3, 0, 3, 0, 0, 0}, false},
        {"a field past its struct's", {1, 0, 7, 0, 1, 1, 3, 0, 2, 1, 0, 0}, false},
    };
    const instruction_t NOTHING[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    hand_function_t lone = {};
    lone.name = "lone";
    lone.code = {NOTHING, 1};
    for (const broken_t &broken : BROKEN)
    {
        hand_memory_t memory = {};
        memory.records = {records, 2};
        memory.constants = {constants, 2};
        memory.text_forms = {forms, 3};
        memory.type_defaults = {RIGHT, PYCO_SCRIPT_COUNT_OF(RIGHT)};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
        memcpy(_section<uint32_t>(&program, bytecode::_section_t::type_defaults), broken.words, sizeof(broken.words));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool right = broken.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::type_default;
        if (!right)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s\n", broken.name, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        bytecode::destroy(&program);
    }
}
