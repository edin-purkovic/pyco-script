// tests/bytecode/disassembler_tests.cpp - the disassembler (plans/003 07): the golden of a hand-built program that
// holds every format, an extended row of each length among them, and each parameter mode, and that the verifier
// accepts (AQ11): its frame exact, every instruction reached, and no cycle.

#include "cases.h"

#include <pyco-script/src/bytecode/block.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const type_t PARAMETERS[] = {type_t::int32, type_t::float64};
static const type_t INT32[] = {type_t::int32};
// Each mode once (plans/003 09 R14): `formats` takes its int32 as `&` and its float64 by value, and `callee` takes its
// one parameter as `&mutable`, written back as its one result.
static const bytecode::parameter_mode_t FORMATS_MODES[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::value};
static const bytecode::parameter_mode_t CALLEE_MODES[] = {bytecode::parameter_mode_t::mutable_reference};

// Each format once, the word offsets on the right, every register written before it is read with a type its reader
// takes, so the verifier accepts it (AQ11, R25): the call clobbers r3 and up, which nothing after it reads, and the
// return at 31 is reached by the first branch alone.
static const instruction_t FORMATS[] = {
    {.opcode = opcode_t::load_immediate, .a = 4, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0xFFFFFFFF}, // 0
    {.opcode = opcode_t::add_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},                                                 // 2
    {.opcode = opcode_t::shift_left_int32, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},                                          // 3
    {.opcode = opcode_t::clamp_signed, .a = 3, .b = 2, .c = 0, .d = 4, .word = 0},                                              // 4
    {.opcode = opcode_t::negate_int32, .a = 3, .b = 2, .c = 0, .d = 0, .word = 0},                                              // 6
    {.opcode = opcode_t::add_immediate_int32, .a = 3, .b = 3, .c = 0, .d = 0, .word = 0xFFFFFFFB},                              // 7
    {.opcode = opcode_t::load_constant, .a = 5, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 0},         // 9
    {.opcode = opcode_t::branch_less_signed, .a = 2, .b = 3, .c = 0, .d = 0, .word = 18},                                       // 11
    {.opcode = opcode_t::branch_unless_less_float64, .a = 1, .b = 5, .c = 0, .d = 0, .word = 2},                                // 13
    {.opcode = opcode_t::branch_equal_signed_short, .a = 2, .b = 0xFD, .c = 0xFF, .d = 0, .word = 0},                           // 15
    {.opcode = opcode_t::less_signed, .a = 6, .b = 2, .c = 3, .d = 0, .word = 0},                                               // 17
    {.opcode = opcode_t::branch_true, .a = 6, .b = 0, .c = 0, .d = 0, .word = 0},                                               // 18
    {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},                                                      // 20
    {.opcode = opcode_t::jump_table, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},                                                // 22
    {.opcode = opcode_t::call, .a = 2, .b = 1, .c = 1, .d = 0, .word = 1},                                                      // 24
    {.opcode = opcode_t::wrap_to_int8, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},                                              // 26
    {.opcode = opcode_t::saturating_add_int8, .a = 2, .b = 2, .c = 2, .d = 0, .word = 0},                                       // 27
    {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},                                                      // 29
    {.opcode = opcode_t::trap, .a = static_cast<uint8_t>(bytecode::trap_t::assertion_failed), .c = 0, .d = 0, .word = 0},       // 30
    {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},                                             // 31
};
static const instruction_t CALLEE[] = {
    {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
};
static const uint64_t CONSTANTS[] = {0x4004000000000000ull}; // 2.5
// From the switch's end, at word 24: the call and the wrap after it; the default, the step at 29.
static const int32_t TABLE[] = {0, 2};

void the_disassembly_shows_every_format(test::context_t *context)
{
    const hand_function_t functions[] = {
        {.name = "formats", .parameters = {PARAMETERS, 2}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 7, .constants = {CONSTANTS, 1}, .table = {TABLE, 2}, .table_low = 3, .table_default = 5, .code = {FORMATS, PYCO_SCRIPT_COUNT_OF(FORMATS)}, .name_range = {}, .modes = {FORMATS_MODES, 2}},
        {.name = "callee", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 1, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLEE, 1}, .name_range = {}, .modes = {CALLEE_MODES, 1}},
    };
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program));
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &program, R"text(text form 0: scalar, int32
text form 1: scalar, float64
callable callee: forms 0
callable formats: forms 0, 1, 0
function 0 formats (& int32, float64) -> (int32), frame 7
  constant 0: 0x4004000000000000
  table 0: from 3, default 5, entries 0 2
     0  load_immediate r4, int32 -1
     2  add_int32 r2, r0, r0
     3  shift_left_int32 r2, r2, r0
     4  clamp_signed r3, r2, r0, r4
     6  negate_int32 r3, r2
     7  add_immediate_int32 r3, r3, -5
     9  load_constant r5, float64 constant 0 (2.5)
    11  branch_less_signed r2, r3 -> 31
    13  branch_unless_less_float64 r1, r5 -> 17
    15  branch_equal_signed_short r2, -3 -> 17
    17  less_signed r6, r2, r3
    18  branch_true r6 -> 20
    20  jump -> 22
    22  jump_table r2, table 0
    24  call 1 callee, r2, 1 in, 1 out
    26  wrap_to_int8 r2, r2
    27  saturating_add_int8 r2, r2, r2
    29  step
    30  trap assertion_failed
    31  return_values r2, 1
function 1 callee (&mutable int32) -> (int32), 1 written back, frame 1
     0  return_values r0, 1
)text",
                                               "every format"));
    bytecode::destroy(&program);
}

void the_disassembly_shows_records_and_slots(test::context_t *context)
{
    // The struct program (programs.cpp, plans/005-data 01 R17): its records and struct constants first, then each
    // function's memory, slots and memory rows.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, STRUCT_FUNCTIONS, 2, false, &program, &STRUCT_MEMORY));
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &program, R"text(record 0: int32, int32
record 1: record 0, float64, bool
struct constant 0: record 0, 01 00 00 00 02 00 00 00
struct constant 1: record 1, 03 00 00 00 04 00 00 00 00 00 00 00 00 00 04 40 01 00 00 00 00 00 00 00
text form 0: scalar, bool
text form 1: scalar, int32
callable main: forms 0, 1
function 0 shift (address, &mutable address, address) -> (int32), frame 5
  slot 0: parameter 0, record 0
  slot 1: parameter 1, record 0
  slot 2: result 0, record 0
     0  load_through r3, int32 [r0 + 4]
     2  store_through int32 [r1 + 0], r3
     4  copy r2, r0, record 0
     6  load_through r4, int32 [r1 + 0]
     8  return_values r4, 1
function 1 main () -> (bool, int32), frame 16, memory 48
  slot 0: memory, record 0 at 0
  slot 1: memory, record 0 at 8
  slot 2: memory, record 1 at 16
  slot 3: memory, record 0 at 40
     0  address_of r0, [frame + 0]
     2  copy_constant r0, struct constant 0
     4  address_of r1, [frame + 8]
     6  zero r1, record 0
     8  address_of r2, [frame + 40]
    10  move r5, r0
    11  move r6, r1
    12  move r7, r2
    13  call 0 shift, r5, 3 in, 1 out
    15  load_frame r8, int32 [frame + 0]
    17  load_frame r9, int32 [frame + 8]
    19  store_frame int32 [frame + 4], r9
    21  address_of r10, [frame + 16]
    23  copy_constant r10, struct constant 1
    25  load_frame r11, float64 [frame + 24]
    27  address_of r12, [frame + 40]
    29  address_of r13, [frame + 0]
    31  equal_records r14, r12, r13, record 0
    33  not_equal_records r15, r12, r13, record 0
    35  move r0, r14
    36  move r1, r5
    37  return_values r0, 2
)text",
                                               "the struct program"));
    bytecode::destroy(&program);
    // The enum program (plans/005-data 03 R9, C6): its enum records listing their cases' payloads, and `make_case` and
    // `unpack_case` naming a case by its payload's record.
    bytecode::program_t enumerated = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, ENUM_FUNCTIONS, 1, false, &enumerated, &ENUM_MEMORY));
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &enumerated, R"text(record 0: int32
record 1: int64, int64
record 2:
record 3: enum of record 0, record 1, record 2
record 4: int32
record 5: enum of record 4
record 6: int32, record 3
struct constant 0: record 3, 01 00 00 00 00 00 00 00 07 00 00 00 00 00 00 00 09 00 00 00 00 00 00 00
struct constant 1: record 3, 00 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
text form 0: scalar, uint32
text form 1: scalar, int64
text form 2: scalar, bool
text form 3: scalar, int32
callable main: forms 0, 1, 2, 3, 0
function 0 main () -> (uint32, int64, bool, int32, uint32), frame 11, memory 104
  slot 0: memory, record 3 at 0
  slot 1: memory, record 1 at 24
  slot 2: memory, record 3 at 40
  slot 3: memory, record 0 at 64
  slot 4: memory, record 6 at 72
  table 0: from 0, default 1, entries 0 1 0
     0  address_of r0, [frame + 0]
     2  copy_constant r0, struct constant 0
     4  address_of r1, [frame + 24]
     6  unpack_case r1, r0, record 1
     8  load_frame r2, int64 [frame + 24]
    10  address_of r3, [frame + 40]
    12  make_case r3, r1, record 1
    14  equal_records r4, r3, r0, record 3
    16  load_frame r5, uint32 [frame + 0]
    18  address_of r6, [frame + 64]
    20  unpack_case r6, r0, record 0
    22  load_frame r7, int32 [frame + 64]
    24  address_of r8, [frame + 72]
    26  zero r8, record 6
    28  address_field r9, r8 + 8
    30  make_case r9, r1, record 1
    32  load_frame r10, uint32 [frame + 80]
    34  jump_table r5, table 0
    36  move r5, r10
    37  move r0, r5
    38  move r1, r2
    39  move r2, r4
    40  move r3, r7
    41  move r4, r10
    42  return_values r0, 5
)text",
                                               "the enum program"));
    bytecode::destroy(&enumerated);
}

void the_disassembly_shows_a_trap_message(test::context_t *context)
{
    // A trap's message (programs.cpp's message program, plans/005-data 05 R28): the row's trap by name and its string
    // slot's reference, after the text program's memory, which the_disassembly_shows_text_forms_and_formats holds.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, MESSAGE_FUNCTIONS, 1, false, &program, &TEXT_MEMORY));
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, bytecode::disassemble(&program, nullptr, &out));
    static const char EXPECTED[] = R"text(
function 0 fails () -> (), frame 1, memory 8, counted slots 0 to 0
  slot 0: memory, record 0 at 0
     0  address_of r0, [frame + 0]
     2  copy_constant r0, struct constant 4
     4  trap_message assertion_failed, r0
)text";
    core::string_view_t written = core::view(&out);
    size_t length = sizeof(EXPECTED) - 1;
    bool ends = written.length >= length && memcmp(written.data + written.length - length, EXPECTED, length) == 0;
    if (!ends)
    {
        printf("the message program: the disassembly is:\n%.*s", static_cast<int>(written.length), written.data);
    }
    PYCO_SCRIPT_CHECK(context, ends);
    core::destroy(&out);
    bytecode::destroy(&program);
    // The message read where the program holds it (plans/005-data 06 R41): its constant's place, a read-only reference,
    // in the copy's place.
    const bytecode::instruction_t IN_PLACE[] = {
        {.opcode = bytecode::opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = bytecode::opcode_t::trap_message, .a = static_cast<uint8_t>(bytecode::trap_t::assertion_failed), .b = 0, .c = 0, .d = 0, .word = 0},
    };
    hand_function_t in_place = MESSAGE_FUNCTIONS[0];
    in_place.code = {IN_PLACE, PYCO_SCRIPT_COUNT_OF(IN_PLACE)};
    in_place.slots = {};
    in_place.memory_size = 0;
    in_place.counted_count = 0;
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, &in_place, 1, false, &program, &TEXT_MEMORY));
    out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, bytecode::disassemble(&program, nullptr, &out));
    static const char EXPECTED_IN_PLACE[] = R"text(
function 0 fails () -> (), frame 1
     0  constant_address r0, struct constant 4 in place
     2  trap_message assertion_failed, r0
)text";
    written = core::view(&out);
    length = sizeof(EXPECTED_IN_PLACE) - 1;
    ends = written.length >= length && memcmp(written.data + written.length - length, EXPECTED_IN_PLACE, length) == 0;
    if (!ends)
    {
        printf("the message read in place: the disassembly is:\n%.*s", static_cast<int>(written.length), written.data);
    }
    PYCO_SCRIPT_CHECK(context, ends);
    core::destroy(&out);
    bytecode::destroy(&program);
}

void the_disassembly_shows_a_captures_slot(test::context_t *context)
{
    // A captures slot by its kind's name (AQ470: `captures`, plans/006-abstraction 01-1's, had no name, and the
    // disassembler read past its names' table): the function program's `add_captured`, its one slot the captures its
    // second parameter points to, among `main`'s memory slots and `apply`'s parameter slot.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, FUNCTION_FUNCTIONS, 4, false, &program, &FUNCTION_MEMORY));
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, bytecode::disassemble(&program, nullptr, &out));
    static const char EXPECTED[] = R"text(
function 2 add_captured (int32, & address) -> (int32), frame 4
  slot 0: captures 0, record 0
     0  load_through r2, int32 [r1 + 0]
)text";
    core::string_view_t written = core::view(&out);
    size_t length = sizeof(EXPECTED) - 1;
    bool holds = false;
    for (size_t at = 0; !holds && at + length <= written.length; at++)
    {
        holds = memcmp(written.data + at, EXPECTED, length) == 0;
    }
    if (!holds)
    {
        printf("the function program: the disassembly is:\n%.*s", static_cast<int>(written.length), written.data);
    }
    PYCO_SCRIPT_CHECK(context, holds);
    core::destroy(&out);
    bytecode::destroy(&program);
}

void the_disassembly_shows_a_hosts_types(test::context_t *context)
{
    // The host program (programs.cpp, plans/007-boundary 01): each declared layout after its record, a handle's form,
    // and the host's types and constants the program uses.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, HOST_FUNCTIONS, 1, false, &program, &HOST_MEMORY));
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &program, R"text(record 0: string
record 1: vector of float32, float32, float32
record 2: int32, int32; declared: 16 bytes, aligned to 4, its fields at 0, 12
record 3: uint64
record 4: optional of record 3
record 5: fixed 2 of int32
record 6: array of record 2
record 7: record 1, record 1, float32, int32, record 0, record 5, record 6, record 2, bool; declared: 96 bytes, aligned to 16, its fields at 0, 16, 28, 32, 40, 48, 56, 64, 80
record 8: record 4, uint64; declared: 40 bytes, aligned to 8, its fields at 0, 24
struct constant 0: record 2, 03 00 00 00 00 00 00 00 00 00 00 00 04 00 00 00
struct constant 1: record 7, 00 00 80 3f 00 00 00 40 00 00 40 40 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 3f 00 00 80 3e 14 00 00 00 00 00 00 00 01 00 00 00 00 00 00 00 07 00 00 00 08 00 00 00 00 00 00 00 00 00 00 00 03 00 00 00 00 00 00 00 00 00 00 00 04 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
struct constant 2: record 1, 00 00 00 00 00 00 80 3f 00 00 00 00
struct constant 3: record 8, 02 00 00 00 00 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
struct constant 4: record 0, 02 00 00 00 00 00 00 00
string 0: "boss"
string 1: "test.particle { .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(0.0, 0.0, 0.5), .life = 0.25, .rank = test.level.medium, .name = \"boss\", .marks = [7, 8], .spots = []test.spot{}, .home = test.spot { .x = 3, .y = 4 }, .active = true }test.holder { .owner = test.object(0x0000000000000002), .self = test.object(0x0000000000000005) }test.level.hightest.object(0x0000000000000005)"
text form 0: scalar, float32
text form 1: vector vec3, record 1: form 0, form 0, form 0
text form 2: scalar, int32
text form 3: struct test.spot, record 2: x form 2, y form 2
text form 4: handle test.object, uint64
text form 5: optional, record 4: form 4
text form 6: string, record 0
text form 7: fixed [2]int, record 5: form 2
text form 8: array []test.spot, record 6: form 3
text form 9: enum test.level, int32: low 10, medium 20, high 30
text form 10: scalar, bool
text form 11: struct test.particle, record 7: position form 1, velocity form 1, life form 0, rank form 9, name form 6, marks form 7, spots form 8, home form 3, active form 10
text form 12: struct test.holder, record 8: owner form 5, self form 4
format 0: form 11
format 1: form 12
format 2: form 9
format 3: form 4
host type: form 3
host type: form 4
host type: form 9
host type: form 11
host type: form 12
host constant test.LIMIT: form 2, 100
host constant test.NAME: form 6, string 0
host constant test.ORIGIN: form 3, constant 0
host constant test.START: form 11, constant 1
host constant test.UP: form 1, constant 2
host constant test.WARNING: form 9, case 1
callable main: forms 10, 2
function 0 main () -> (bool, int32), frame 8, memory 160, counted slots 0 to 2
  slot 0: memory, record 0 at 0
  slot 1: memory, record 7 at 16
  slot 2: memory, record 0 at 112
  slot 3: memory, record 8 at 120
     0  address_of r0, [frame + 0]
     2  address_of r1, [frame + 16]
     4  address_of r2, [frame + 112]
     6  address_of r3, [frame + 120]
     8  zero r0, record 0
    10  copy_constant r1, struct constant 1
    12  copy_constant r2, struct constant 4
    14  copy_constant r3, struct constant 3
    16  string_call r0, r1, text #11 struct test.particle
    18  string_call r0, r3, text #12 struct test.holder
    20  load_immediate r4, int32 30
    22  string_call r0, r4, text #9 enum test.level int32
    24  load_frame r5, uint64 [frame + 144]
    26  string_call r0, r5, text #4 handle test.object uint64
    28  equal_records r6, r0, r2, record 0
    30  load_frame r7, int32 [frame + 48]
    32  return_values r6, 2
)text", "the host program"));
    bytecode::destroy(&program);
}

void the_disassembly_shows_text_forms_and_formats(test::context_t *context)
{
    // The text program (programs.cpp, plans/005-data 05 R25, R27): its text forms, each kind's operand and children,
    // its formats with their specifiers, each `string_call`'s format decoded, and 10's methods by name (05-2).
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, TEXT_FUNCTIONS, 1, false, &program, &TEXT_MEMORY));
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &program, R"text(record 0: string
record 1: int32, record 0
record 2: float64
record 3:
record 4: enum of record 2, record 3
record 5: int32
record 6: optional of record 5
record 7: vector of float32, float32
struct constant 0: record 1, 07 00 00 00 00 00 00 00 01 00 00 00 00 00 00 00
struct constant 1: record 4, 00 00 00 00 00 00 00 00 00 00 00 00 00 00 04 40
struct constant 2: record 6, 05 00 00 00 01 00 00 00
struct constant 3: record 0, 02 00 00 00 00 00 00 00
struct constant 4: record 0, 03 00 00 00 00 00 00 00
string 0: "a\"b"
string 1: "point { .x = 7, .name = \"a\\\"b\" }shape.circle(2.5)5000fflevel.highmeters(2.5)"
string 2: " \x09ab c\x0a"
text form 0: scalar, int32
text form 1: string, record 0
text form 2: struct point, record 1: x form 0, name form 1
text form 3: scalar, float64
text form 4: payload, record 2: form 3
text form 5: payload, record 3
text form 6: cases shape, record 4: circle form 4, dot form 5
text form 7: optional, record 6: form 0
text form 8: enum level, int32: low 0, high 5
text form 9: distinct meters, form 3
text form 10: scalar, float32
text form 11: vector vec2, record 7: form 10, form 10
text form 12: scalar, bool
text form 13: scalar, uint8
format 0: form 2
format 1: form 6
format 2: form 7
format 3: form 0 :05x
format 4: form 8
format 5: form 9
format 6: form 11
callable main: forms 12, 0, 12, 12, 12, 0, 13, 0
function 0 main () -> (bool, int32, bool, bool, bool, int32, uint8, int32), frame 17, memory 64, counted slots 0 to 2
  slot 0: memory, record 0 at 0
  slot 1: memory, record 1 at 8
  slot 2: memory, record 0 at 24
  slot 3: memory, record 4 at 32
  slot 4: memory, record 6 at 48
  slot 5: memory, record 6 at 56
  constant 0: 0x4004000000000000
     0  address_of r0, [frame + 0]
     2  address_of r1, [frame + 8]
     4  address_of r2, [frame + 24]
     6  address_of r3, [frame + 32]
     8  address_of r4, [frame + 48]
    10  zero r0, record 0
    12  copy_constant r1, struct constant 0
    14  copy_constant r2, struct constant 3
    16  copy_constant r3, struct constant 1
    18  copy_constant r4, struct constant 2
    20  string_call r0, r1, text #2 struct point
    22  string_call r0, r3, text #6 cases shape
    24  string_call r0, r4, text #7 optional
    26  load_immediate r5, int32 255
    28  string_call r0, r5, text #0 scalar int32 :05x
    30  load_immediate r6, int32 5
    32  string_call r0, r6, text #8 enum level int32
    34  load_constant r7, float64 constant 0 (2.5)
    36  string_call r0, r7, text #9 distinct meters
    38  equal_records r8, r0, r2, record 0
    40  string_length r9, r0
    41  copy_constant r2, struct constant 4
    43  address_of r16, [frame + 56]
    45  string_call r10, r0, contains r2
    47  string_call r11, r0, starts_with r0
    49  string_call r12, r2, ends_with r2
    51  string_call r16, r0, find r0
    53  load_frame r13, int32 [frame + 56]
    55  load_frame r14, uint8 [frame + 60]
    57  string_call r2, r2, trim
    59  string_length r15, r2
    60  return_values r8, 8
)text", "the text program"));
    bytecode::destroy(&program);
}

// ---- a malformed program's fallbacks (AQ68) -----------------------------------------------------------------------

template <typename T>
static T *_section(bytecode::program_t *program, bytecode::_section_t section)
{
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    return reinterpret_cast<T *>(program->block + header->sections[static_cast<uint32_t>(section)].offset);
}

// The function's code, its first word at 0.
static uint32_t *_code(bytecode::program_t *program, uint32_t function)
{
    const bytecode::_function_record_t *record = _section<bytecode::_function_record_t>(program, bytecode::_section_t::functions) + function;
    return _section<uint32_t>(program, bytecode::_section_t::code) + record->code_first;
}

// A first word's byte `index`: 0 its opcode's code, 1 `a`, 2 `b`, 3 `c`.
static void _set_byte(uint32_t *word, uint32_t index, uint32_t value)
{
    *word = (*word & ~(0xFFu << (8 * index))) | ((value & 0xFFu) << (8 * index));
}

void the_disassembly_shows_a_malformed_program_by_number(test::context_t *context)
{
    // The disassembler takes unverified programs, so what no verified program holds shows as a number: the struct
    // program with point's second field of type 12, main's slot 1 of kind 7, a load and a store of type 255 (address_of
    // untyped by its row, never by a type byte) and shift's first load_through of type 11.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, STRUCT_FUNCTIONS, 2, false, &program, &STRUCT_MEMORY));
    _section<uint32_t>(&program, bytecode::_section_t::record_fields)[1] = 12;
    uint32_t main_slots = _section<bytecode::_function_record_t>(&program, bytecode::_section_t::functions)[1].slots_first;
    _section<bytecode::slot_t>(&program, bytecode::_section_t::slots)[main_slots + 1].kind = static_cast<bytecode::slot_kind_t>(7);
    _set_byte(&_code(&program, 1)[15], 2, UINT8_MAX);
    _set_byte(&_code(&program, 1)[19], 2, UINT8_MAX);
    _set_byte(&_code(&program, 0)[0], 3, bytecode::TYPE_COUNT);
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, &program, R"text(record 0: int32, type 12
record 1: record 0, float64, bool
struct constant 0: record 0, 01 00 00 00 02 00 00 00
struct constant 1: record 1, 03 00 00 00 04 00 00 00 00 00 00 00 00 00 04 40 01 00 00 00 00 00 00 00
text form 0: scalar, bool
text form 1: scalar, int32
callable main: forms 0, 1
function 0 shift (address, &mutable address, address) -> (int32), frame 5
  slot 0: parameter 0, record 0
  slot 1: parameter 1, record 0
  slot 2: result 0, record 0
     0  load_through r3, type 11 [r0 + 4]
     2  store_through int32 [r1 + 0], r3
     4  copy r2, r0, record 0
     6  load_through r4, int32 [r1 + 0]
     8  return_values r4, 1
function 1 main () -> (bool, int32), frame 16, memory 48
  slot 0: memory, record 0 at 0
  slot 1: kind 7, record 0, place 8
  slot 2: memory, record 1 at 16
  slot 3: memory, record 0 at 40
     0  address_of r0, [frame + 0]
     2  copy_constant r0, struct constant 0
     4  address_of r1, [frame + 8]
     6  zero r1, record 0
     8  address_of r2, [frame + 40]
    10  move r5, r0
    11  move r6, r1
    12  move r7, r2
    13  call 0 shift, r5, 3 in, 1 out
    15  load_frame r8, type 255 [frame + 0]
    17  load_frame r9, int32 [frame + 8]
    19  store_frame type 255 [frame + 4], r9
    21  address_of r10, [frame + 16]
    23  copy_constant r10, struct constant 1
    25  load_frame r11, float64 [frame + 24]
    27  address_of r12, [frame + 40]
    29  address_of r13, [frame + 0]
    31  equal_records r14, r12, r13, record 0
    33  not_equal_records r15, r12, r13, record 0
    35  move r0, r14
    36  move r1, r5
    37  return_values r0, 2
)text",
                                               "the struct program, malformed"));
    bytecode::destroy(&program);
}
