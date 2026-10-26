// tests/bytecode/disassembler_tests.cpp - the disassembler (plans/003 07): the golden of a hand-built program that
// holds every format, an extended row of each length among them, and that the verifier accepts (AQ11): its frame
// exact, every instruction reached, and no cycle.

#include "cases.h"

using namespace pyco;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const type_t PARAMETERS[] = {type_t::int32, type_t::float64};
static const type_t INT32[] = {type_t::int32};

// Each format once, the word offsets on the right.
static const instruction_t FORMATS[] = {
    {.opcode = opcode_t::add_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},                                                 // 0
    {.opcode = opcode_t::shift_left_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},                                          // 1
    {.opcode = opcode_t::clamp_signed, .a = 3, .b = 2, .c = 0, .d = 4, .word = 0},                                              // 2
    {.opcode = opcode_t::negate_int32, .a = 3, .b = 2, .c = 0, .d = 0, .word = 0},                                              // 4
    {.opcode = opcode_t::add_immediate_int32, .a = 3, .b = 3, .c = 0, .d = 0, .word = 0xFFFFFFFB},                              // 5
    {.opcode = opcode_t::load_immediate, .a = 4, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0xFFFFFFFF}, // 7
    {.opcode = opcode_t::load_constant, .a = 5, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 0},         // 9
    {.opcode = opcode_t::branch_less_signed, .a = 2, .b = 3, .c = 0, .d = 0, .word = 17},                                       // 11
    {.opcode = opcode_t::branch_unless_less_float64, .a = 1, .b = 5, .c = 0, .d = 0, .word = 2},                                // 13
    {.opcode = opcode_t::branch_equal_signed_short, .a = 2, .b = 0xFD, .c = 0xFF, .d = 0, .word = 0},                           // 15
    {.opcode = opcode_t::branch_true, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0},                                               // 17
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},                                                      // 19
    {.opcode = opcode_t::jump_table, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},                                                // 21
    {.opcode = opcode_t::call, .a = 6, .b = 1, .c = 1, .d = 0, .word = 1},                                                      // 23
    {.opcode = opcode_t::saturating_add_int8, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0},                                       // 25
    {.opcode = opcode_t::wrap_to_int8, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},                                              // 27
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},                                                      // 28
    {.opcode = opcode_t::trap, .a = static_cast<uint8_t>(bytecode::trap_t::assertion_failed), .c = 0, .d = 0, .word = 0},       // 29
    {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},                                             // 30
};
static const instruction_t CALLEE[] = {
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const uint64_t CONSTANTS[] = {0x4004000000000000ull}; // 2.5
static const int32_t TABLE[] = {0, 2};

void the_disassembly_shows_every_format(test::context_t *context)
{
    const hand_function_t functions[] = {
        {.name = "formats", .parameters = {PARAMETERS, 2}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 7, .constants = {CONSTANTS, 1}, .table = {TABLE, 2}, .table_low = 3, .table_default = 4, .code = {FORMATS, PYCO_COUNT_OF(FORMATS)}, .name_range = {}},
        {.name = "callee", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLEE, 1}, .name_range = {}},
    };
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, build_hand(context->allocator, functions, PYCO_COUNT_OF(functions), false, &program));
    PYCO_CHECK(context, disassembles_as(context, &program, R"text(function 0 formats (int32, float64) -> (int32), frame 7
  constant 0: 0x4004000000000000
  table 0: from 3, default 4, entries 0 2
     0  add_int32 r2, r0, r0
     1  shift_left_int32 r2, r2, r0
     2  clamp_signed r3, r2, r0, r4
     4  negate_int32 r3, r2
     5  add_immediate_int32 r3, r3, -5
     7  load_immediate r4, int32 -1
     9  load_constant r5, float64 constant 0 (2.5)
    11  branch_less_signed r2, r3 -> 30
    13  branch_unless_less_float64 r1, r5 -> 17
    15  branch_equal_signed_short r2, -3 -> 17
    17  branch_true r6 -> 19
    19  jump -> 21
    21  jump_table r2, table 0
    23  call 1 callee, r6, 1 in, 1 out
    25  saturating_add_int8 r2, r2, r2
    27  wrap_to_int8 r2, r2
    28  step
    29  trap assertion_failed
    30  return_values r2, 1
function 1 callee (int32) -> (int32), frame 1
     0  return_values r0, 1
)text",
                                        "every format"));
    bytecode::destroy(&program);
}
