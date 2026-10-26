// tests/bytecode/verifier_tests.cpp - the bytecode verifier (plans/003 08 R8): a base program the builder makes of five
// functions, which between them hold every section, two loops' steps, a checked add, a short branch, a pool constant, a
// jump table, calls and a trap, each frame exact (AQ12), accepted with debug info and without; then, for each rule, the
// base with one thing patched that breaks that rule alone, rejected with that rule at its function and offset, the base
// unbroken its twin. Every rule of rules.inc has its case. And a refusal at every allocation the verifier makes ends
// refused, never as a rejection. The block's format is reached by its path (docs/claude/layout.md).

#include "cases.h"

#include <pyco/src/bytecode/block.h>

#include <stdio.h>

using namespace pyco;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const type_t INT32[] = {type_t::int32};

// `loop(n)`: a step, then n + 1, checked, while n < 10. `pick(n)`: a table's entry for n, a pool constant or 7.
// `main()`: loop(3), then pick of it. `stop()`: an assertion's trap. `wait()`: a loop whose way out, a return, comes
// before it in the code, so the lowest instruction a cycle without a step leaves is not on the cycle (AQ13).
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
static const uint64_t PICK_CONSTANTS[] = {100000};
// From the switch's end, at word 2: the constant's load at 2, the immediate's at 6, which is the default too.
static const int32_t PICK_TABLE[] = {0, 4};

static const hand_function_t BASE[] = {
    {.name = "loop", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {LOOP, PYCO_COUNT_OF(LOOP)}, .name_range = {{1}, {5}}},
    {.name = "pick", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {PICK_CONSTANTS, 1}, .table = {PICK_TABLE, 2}, .table_low = 0, .table_default = 4, .code = {PICK, PYCO_COUNT_OF(PICK)}, .name_range = {{6}, {10}}},
    {.name = "main", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {MAIN, PYCO_COUNT_OF(MAIN)}, .name_range = {{11}, {15}}},
    {.name = "stop", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {STOP, PYCO_COUNT_OF(STOP)}, .name_range = {{16}, {20}}},
    {.name = "wait", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WAIT, PYCO_COUNT_OF(WAIT)}, .name_range = {{21}, {25}}},
};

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

static void _wrong_version(bytecode::program_t *program)
{
    _header(program)->version = 2;
}

static void _unknown_flag(bytecode::program_t *program)
{
    _header(program)->flags |= 2;
}

static void _ragged_code(bytecode::program_t *program)
{
    _header(program)->sections[static_cast<uint32_t>(bytecode::_section_t::code)].size += 2;
}

static void _moved_constants(bytecode::program_t *program)
{
    _header(program)->sections[static_cast<uint32_t>(bytecode::_section_t::constants)].offset += 8;
}

// The five types' bytes are padded to 8, so the byte after them is padding.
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

static void _name_range_without_debug(bytecode::program_t *program)
{
    _record(program, 0)->name_start = 1;
}

// `loop`'s name from 6 to 5 (AQ12).
static void _name_range_backwards(bytecode::program_t *program)
{
    _record(program, 0)->name_start = 6;
}

static void _shifted_table(bytecode::program_t *program)
{
    _section<uint32_t>(program, bytecode::_section_t::table_directory)[0] = 1;
}

// The index is `loop`, `main`, `pick`, `stop`: its first two swapped are out of order.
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
    {"the pools moved by 8", bytecode::rule_t::layout, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _moved_constants},
    {"a padding byte set", bytecode::rule_t::padding, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _dirty_padding},
    {"an empty name", bytecode::rule_t::record_name, 1, bytecode::NO_OFFSET, true, _empty_name},
    {"types one byte on", bytecode::rule_t::record_types, 1, bytecode::NO_OFFSET, true, _shifted_types},
    {"a parameter of no type", bytecode::rule_t::record_type, 0, bytecode::NO_OFFSET, true, _no_type},
    {"more write-backs than results", bytecode::rule_t::record_counts, 0, bytecode::NO_OFFSET, true, _write_backs_past_results},
    {"a write-back without a parameter", bytecode::rule_t::record_counts, 2, bytecode::NO_OFFSET, true, _write_back_without_a_parameter},
    {"a frame of 257", bytecode::rule_t::record_frame, 0, bytecode::NO_OFFSET, true, _frame_past_256},
    {"code one word on", bytecode::rule_t::record_code, 1, bytecode::NO_OFFSET, true, _shifted_code},
    {"constants another's", bytecode::rule_t::record_constants, 2, bytecode::NO_OFFSET, true, _shared_constants},
    {"tables another's", bytecode::rule_t::record_tables, 2, bytecode::NO_OFFSET, true, _shared_tables},
    {"a name's range without debug info", bytecode::rule_t::record_debug, 0, bytecode::NO_OFFSET, false, _name_range_without_debug},
    {"a name's range backwards", bytecode::rule_t::record_debug, 0, bytecode::NO_OFFSET, true, _name_range_backwards},
    {"a table one word on", bytecode::rule_t::table_extent, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _shifted_table},
    {"names out of order", bytecode::rule_t::name_index, 0, bytecode::NO_OFFSET, true, _unsorted_names},
    {"an opcode no row has", bytecode::rule_t::decode, 0, 0, true, _unknown_opcode},
    {"a function ending in a step", bytecode::rule_t::falls_off, 2, 6, true, _main_ends_with_a_step},
    {"a register past the frame", bytecode::rule_t::frame_register, 0, 1, true, _add_into_r1},
    {"a load of no type", bytecode::rule_t::load_type, 1, 2, true, _load_of_no_type},
    {"a constant past the pool", bytecode::rule_t::constant_index, 1, 2, true, _constant_past_the_pool},
    {"a bool's immediate of 7", bytecode::rule_t::immediate, 1, 6, true, _bool_of_seven},
    {"an int32 constant of 2^32", bytecode::rule_t::constant_bits, 1, 2, true, _constant_past_int32},
    {"a branch into a second word", bytecode::rule_t::target, 0, 3, true, _branch_into_a_second_word},
    {"a switch past the tables", bytecode::rule_t::table_index, 1, 0, true, _switch_past_the_tables},
    {"a table's entry into a second word", bytecode::rule_t::table_target, 1, 0, true, _entry_into_a_second_word},
    {"a call past the functions", bytecode::rule_t::callee, 2, 2, true, _call_past_the_functions},
    {"a call taking no result of one", bytecode::rule_t::call_counts, 2, 2, true, _call_taking_none},
    {"a return of no value of one", bytecode::rule_t::return_count, 2, 6, true, _return_of_none},
    {"a trap of the budget", bytecode::rule_t::trap_code, 3, 0, true, _trap_of_the_budget},
    {"a frame past its code's registers", bytecode::rule_t::frame_exact, 1, bytecode::NO_OFFSET, true, _frame_past_its_code},
    {"an instruction reached by nothing", bytecode::rule_t::unreachable, 1, 6, true, _immediate_never_reached},
    {"a loop without its step", bytecode::rule_t::no_step, 0, 0, true, _loop_without_its_step},
    {"a loop without its step, its way out before it", bytecode::rule_t::no_step, 4, 5, true, _wait_without_its_step},
    {"debug entries swapped", bytecode::rule_t::debug_order, 0, 0, true, _entries_swapped},
    {"a debug entry at a second word", bytecode::rule_t::debug_offset, 0, 2, true, _entry_at_a_second_word},
    {"a debug entry at a branch", bytecode::rule_t::debug_missing, 0, 1, true, _entry_at_the_branch},
    {"a range backwards", bytecode::rule_t::debug_range, 0, 0, true, _range_backwards},
};

static bool _base(test::context_t *context, bool debug, bytecode::program_t *program)
{
    return build_hand(context->allocator, BASE, PYCO_COUNT_OF(BASE), debug, program);
}

void the_verifier_accepts_the_base(test::context_t *context)
{
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::program_t program = {};
        PYCO_REQUIRE(context, _base(context, debug == 1, &program));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        if (verified != bytecode::verified_t::accepted)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("the base%s: verified %u, %.*s at function %u, offset %u\n", debug == 1 ? " with debug info" : "", static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data, rejection.function, rejection.offset);
        }
        PYCO_CHECK(context, verified == bytecode::verified_t::accepted);
        bytecode::destroy(&program);
    }
}

void each_rule_rejects_what_breaks_it_alone(test::context_t *context)
{
    for (const _rule_case_t &rule_case : CASES)
    {
        bytecode::program_t program = {};
        PYCO_REQUIRE(context, _base(context, rule_case.debug, &program));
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
        PYCO_CHECK(context, twin && named);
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
        PYCO_CHECK(context, found);
    }
}

void a_refusal_anywhere_in_the_verifier_ends_clean(test::context_t *context)
{
    // A refusal at each of the verifier's allocations in turn is `refused`, with nothing left; past the last, accepted.
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, _base(context, true, &program));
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
    printf("pyco-bytecode-tests: the verifier's refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    PYCO_CHECK(context, clean && refused >= 2 && refused < 10000);
    bytecode::destroy(&program);
}
