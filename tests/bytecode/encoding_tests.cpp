// tests/bytecode/encoding_tests.cpp - the instruction encoding (plans/003 07 R3): every opcode's words, round trip and
// layout, the words decoding refuses, and the registers each format reads and writes.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::format_t;
using bytecode::instruction_t;
using bytecode::opcode_t;

// The fields a format holds, each set to a value of its own, and the rest zero.
static instruction_t _sample(opcode_t opcode)
{
    instruction_t instruction = {.opcode = opcode, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    switch (bytecode::opcode_info(opcode).format)
    {
    case format_t::abc:
    case format_t::abc_count:
        instruction.a = 3;
        instruction.b = 254;
        instruction.c = 255;
        break;
    case format_t::abcd:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 3;
        instruction.d = 254;
        break;
    case format_t::ab:
        instruction.a = 255;
        instruction.b = 7;
        break;
    case format_t::ab_immediate:
    case format_t::a_type_immediate:
    case format_t::a_type_constant:
    case format_t::branch_registers:
    case format_t::branch_registers_unless:
    case format_t::round_registers:
    case format_t::round_array:
        instruction.a = 9;
        instruction.b = 10;
        instruction.word = 0xFEDCBA98;
        break;
    case format_t::branch_short:
    case format_t::round_short:
    case format_t::call:
    case format_t::host_call:
        instruction.a = 11;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.word = 0x80000001;
        break;
    case format_t::frame_release:
        // A record in the first word's three bytes (007-boundary 07-8).
        instruction.a = 0x56;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.word = 0x7FFFFFF8;
        break;
    case format_t::call_function:
        // `d` in the low byte, the signature above it (006/01 R1).
        instruction.a = 11;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.d = 0xFE;
        instruction.word = 0x80000100;
        break;
    case format_t::function_make:
        instruction.a = 200;
        instruction.word = 0x7FFFFFFF;
        break;
    case format_t::function_make_captures:
        instruction.a = 200;
        instruction.b = 7;
        instruction.word = 0x7FFFFFFF;
        break;
    case format_t::member_call:
        // `d` in the low byte, the member in the next, the signature above them (006/02 R6).
        instruction.a = 11;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.d = 0xFE;
        instruction.word = 0xFFFF7F00;
        break;
    case format_t::interface_make:
    case format_t::interface_make_scalar:
        instruction.a = 200;
        instruction.b = 7;
        instruction.word = 0x00FFFFFF;
        break;
    case format_t::branch_bool:
    case format_t::branch_bool_unless:
    case format_t::switch_table:
        instruction.a = 200;
        instruction.word = 0x7FFFFFFF;
        break;
    case format_t::jump:
        instruction.word = 0xFFFFFFFE;
        break;
    case format_t::return_values:
        instruction.a = 5;
        instruction.b = 6;
        break;
    case format_t::trap:
        instruction.a = 5;
        break;
    case format_t::inlined:
        instruction.a = 5;
        instruction.b = 6;
        instruction.word = 0xFFFFFFFE;
        break;
    case format_t::step:
    case format_t::extended:
        break;
    case format_t::frame_load:
    case format_t::frame_store:
        instruction.a = 9;
        instruction.b = 10;
        instruction.word = 0xFEDCBA98;
        break;
    case format_t::through_load:
    case format_t::through_store:
        instruction.a = 11;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.word = 0x80000001;
        break;
    case format_t::address_of:
    case format_t::memory_constant:
    case format_t::constant_address:
        instruction.a = 200;
        instruction.word = 0x7FFFFFFF;
        break;
    case format_t::memory_copy:
    case format_t::memory_case:
        instruction.a = 3;
        instruction.b = 254;
        instruction.word = 0xABCDEF00; // a record above a zero low byte
        break;
    case format_t::memory_zero:
        instruction.a = 255;
        instruction.word = 0x12345600;
        break;
    case format_t::memory_compare:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 3;
        instruction.word = 0x00FEDC00; // a record above c's byte
        break;
    case format_t::memory_field:
        instruction.a = 254;
        instruction.b = 3;
        instruction.word = 0x7FFFFFF8; // an offset in b's record (R22a)
        break;
    // An enum's payload where it lies (plans/008-speed 02 S15): `c` a type, a payload's offset or a layout, and the
    // second word whole, its case the low byte.
    case format_t::case_load:
    case format_t::case_at:
    case format_t::case_make:
        instruction.a = 254;
        instruction.b = 3;
        instruction.c = 0x9A;
        instruction.word = 0xFEDCBA98;
        break;
    // A string's rows (plans/005-data 05): a third register the second word's low byte, a condition above it, and a
    // slice's offsets' registers and its `..=` bit.
    case format_t::string_pair:
    case format_t::string_measure:
        instruction.a = 254;
        instruction.b = 3;
        break;
    case format_t::string_join:
    case format_t::string_at:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        break;
    case format_t::string_compare:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 3;
        instruction.word = 0x0000FF00; // a condition past every one: decoding takes it, the verifier refuses it
        break;
    case format_t::string_slice:
        instruction.a = 1;
        instruction.b = 2;
        instruction.word = 0x0001FE07; // the first offset's r7, the last's r254, `..=`
        break;
    case format_t::string_call:
        instruction.a = 254;
        instruction.b = 3;
        instruction.word = 0xFEDCBA00; // a format's index above `text`'s byte (R27)
        break;
    case format_t::trap_message:
        instruction.a = 5;
        instruction.b = 254;
        break;
    // An array's rows (plans/005-data 06): an element type, a third register, a record, a slice's bounds.
    case format_t::array_measure:
        instruction.a = 254;
        instruction.b = 3;
        break;
    case format_t::array_at:
    case format_t::array_put:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0x07; // an element's type
        break;
    case format_t::array_push:
    case format_t::array_pop:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 7; // an element's type
        break;
    case format_t::array_slice:
        instruction.a = 1;
        instruction.b = 2;
        instruction.word = 0x0001FE07; // the first bound's r7, the last's r254, `..=`
        break;
    case format_t::array_record_at:
    case format_t::array_record_put:
    case format_t::array_split:
    case format_t::element_at:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF00; // a record above c's byte
        break;
    case format_t::optional_at:
        instruction.a = 1;
        instruction.b = 2;
        instruction.word = 0xABCDEF00; // a record above a byte of zero
        break;
    // A fixed array's rows (005/06 R2): its record above the second word's low byte, a scalar row's element type that
    // byte, a record row's index register.
    case format_t::fixed_at:
    case format_t::fixed_put:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF07; // a record above an element's type
        break;
    case format_t::fixed_record_at:
    case format_t::fixed_record_put:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF00; // a record above c's byte
        break;
    case format_t::fixed_fill:
    case format_t::whole_method: // over a whole array, fixed array or span (008/06 V7), its record above the same
        instruction.a = 1;
        instruction.b = 2;
        instruction.word = 0xABCDEF07; // a record above an element's type
        break;
    case format_t::fixed_record_fill:
        instruction.a = 1;
        instruction.b = 2;
        instruction.word = 0xABCDEF00; // a record above a byte of zero
        break;
    case format_t::fixed_slice:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 3;
        instruction.word = 0xABCDEFFE; // a record above the end's register
        break;
    case format_t::array_record_push:
    case format_t::array_record_pop:
        instruction.a = 3;
        instruction.b = 254;
        instruction.word = 0xABCDEF00;
        break;
    // 09's other methods (005/06-2c): `array_call`'s and `reserve`'s second word whole (a method, `c` and a type, or
    // `last`'s record; flags and an element); `insert`'s and a fixed method's `c` its low byte, an element or a record
    // above it.
    case format_t::array_call:
    case format_t::array_reserve:
        instruction.a = 1;
        instruction.b = 254;
        instruction.word = 0xFEDCBA98;
        break;
    case format_t::array_insert:
    case format_t::fixed_method:
    case format_t::map_method:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF00;
        break;
    // A vector's row (plans/005-data 08 R23): a and b, `c` the second word's low byte, then n, `d` or the lanes and
    // their count above it.
    case format_t::vector:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF00;
        break;
    // 21's coded rows (005/09 R17): `c` the second word's low byte, `d` and the function above it, or the function
    // and the kind; the fourth byte zero.
    case format_t::math_call:
    case format_t::integer_division:
        instruction.a = 5;
        instruction.b = 6;
        instruction.c = 253;
        instruction.word = 0x00A1B200;
        break;
    // The rows of 8 and 16 bits (plans/008-speed 01 L1): `c` the second word's low byte, or an immediate's 16 bits
    // there, and the type in its third byte.
    case format_t::narrow_abc:
    case format_t::narrow_abc_count:
        instruction.a = 5;
        instruction.b = 6;
        instruction.c = 253;
        instruction.word = 0x00050000;
        break;
    case format_t::narrow_ab:
        instruction.a = 5;
        instruction.b = 6;
        instruction.word = 0x00010000;
        break;
    case format_t::narrow_ab_immediate:
        instruction.a = 5;
        instruction.b = 6;
        instruction.word = 0x0002FEDC;
        break;
    // A map's primary rows (005/07): a, b and c in the first word, the map's record above the second word's low byte,
    // a scalar part's type in it.
    case format_t::map_at:
        instruction.a = 1;
        instruction.b = 2;
        instruction.c = 254;
        instruction.word = 0xABCDEF07;
        break;
    }
    return instruction;
}

static bool _same(const instruction_t &first, const instruction_t &second)
{
    return first.opcode == second.opcode && first.a == second.a && first.b == second.b && first.c == second.c && first.d == second.d && first.word == second.word;
}

void every_opcode_encodes_and_decodes(test::context_t *context)
{
    // Each opcode's instruction, its every field set, decodes to itself at its length; a primary one's first byte is
    // its code, and an extended one's is `extended`'s, its code in `c` and its third register in the second word.
    uint8_t extended = bytecode::opcode_info(opcode_t::extended).code;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        if (opcode == opcode_t::extended)
        {
            continue;
        }
        instruction_t written = _sample(opcode);
        uint32_t words[3] = {0, 0, 0xDEADBEEF};
        uint32_t count = bytecode::encode(written, words);
        instruction_t read = {};
        uint32_t length = 0;
        bool decoded = bytecode::decode(words, count, 0, &read, &length);
        bool laid_out = info.page == bytecode::page_t::primary ? (words[0] & 0xFF) == info.code : ((words[0] & 0xFF) == extended && (words[0] >> 24) == info.code);
        bool held = count == bytecode::instruction_words(opcode) && decoded && length == count && _same(written, read) && laid_out && words[2] == 0xDEADBEEF;
        if (!held)
        {
            printf("%.*s: %u words, 0x%08x 0x%08x, decoded %u\n", static_cast<int>(info.name.length), info.name.data, count, words[0], words[1], decoded);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
    // A short immediate is extended as its class: sign extension for signed types, zero extension for the rest.
    instruction_t below = {.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 0xFF, .c = 0xFF, .d = 0, .word = 0};
    instruction_t above = {.opcode = opcode_t::branch_less_unsigned_short, .a = 0, .b = 0xFF, .c = 0xFF, .d = 0, .word = 0};
    PYCO_SCRIPT_CHECK(context, bytecode::short_immediate(below) == UINT64_MAX && bytecode::short_immediate(above) == 0xFFFF);
    // A target counts words from the instruction's end, both ways.
    PYCO_SCRIPT_CHECK(context, bytecode::target_of(4, 2, 3) == 9 && bytecode::target_of(4, 2, static_cast<uint32_t>(-6)) == 0);
}

// The fields a format holds, as bytecode.h's comments give them, apart from the encoding's own table: whether `a`, `b`
// and `c` are fields, and which bits of a second word are, `words` 2 when it has one.
struct _layout_t
{
    bool a;
    bool b;
    bool c;
    uint32_t words;
    uint32_t second;
};

static _layout_t _layout(opcode_t opcode)
{
    const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
    bool extended = info.page == bytecode::page_t::extended;
    switch (info.format)
    {
    case format_t::abc:
    case format_t::abc_count:
        return extended ? _layout_t{true, true, false, 2, 0xFF} : _layout_t{true, true, true, 1, 0};
    case format_t::abcd:
        return {true, true, true, 2, 0xFF};
    case format_t::ab:
    case format_t::return_values:
        return {true, true, false, 1, 0};
    case format_t::ab_immediate:
    case format_t::a_type_immediate:
    case format_t::a_type_constant:
    case format_t::branch_registers:
    case format_t::branch_registers_unless:
    case format_t::round_registers:
    case format_t::round_array:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::branch_short:
    case format_t::round_short:
    case format_t::call:
    case format_t::host_call:
    case format_t::call_function:
    case format_t::member_call:
        return {true, true, true, 2, UINT32_MAX};
    case format_t::function_make:
        return {true, false, false, 2, UINT32_MAX};
    case format_t::function_make_captures:
    case format_t::interface_make:
    case format_t::interface_make_scalar:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::branch_bool:
    case format_t::branch_bool_unless:
    case format_t::switch_table:
        return {true, false, false, 2, UINT32_MAX};
    case format_t::jump:
        return {false, false, false, 2, UINT32_MAX};
    case format_t::trap:
        return {true, false, false, 1, 0};
    case format_t::step:
    case format_t::extended:
        return {false, false, false, 1, 0};
    case format_t::inlined:
    case format_t::frame_load:
    case format_t::frame_store:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::through_load:
    case format_t::through_store:
    case format_t::frame_release:
        return {true, true, true, 2, UINT32_MAX};
    case format_t::address_of:
    case format_t::memory_constant:
    case format_t::constant_address:
        return {true, false, false, 2, UINT32_MAX};
    case format_t::memory_copy:
    case format_t::memory_case:
        return {true, true, false, 2, 0xFFFFFF00};
    case format_t::memory_zero:
        return {true, false, false, 2, 0xFFFFFF00};
    case format_t::memory_compare:
        return {true, true, false, 2, UINT32_MAX}; // c the second word's low byte, the record above it
    case format_t::memory_field:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::case_load:
    case format_t::case_at:
    case format_t::case_make:
        return {true, true, true, 2, UINT32_MAX};
    case format_t::string_pair:
    case format_t::string_measure:
        return {true, true, false, 1, 0};
    case format_t::string_join:
    case format_t::string_at:
        return {true, true, false, 2, 0xFF}; // c the second word's low byte
    case format_t::string_compare:
        return {true, true, false, 2, 0xFFFF}; // c the low byte, the condition above it
    case format_t::string_slice:
        return {true, true, false, 2, 0x3FFFF}; // two registers, the `..=` bit, then the unsigned bit (R24; AQ421)
    case format_t::string_call:
        return {true, true, false, 2, UINT32_MAX}; // the built-in, then what it reads (R27)
    case format_t::trap_message:
        return {true, true, false, 1, 0}; // a trap, then its message's reference (R28)
    // An array's rows (plans/005-data 06): a scalar row's element type in its second word or in `c`; a record row's
    // index register in the second word's low byte, its record above it.
    case format_t::array_measure:
        return {true, true, false, 1, 0};
    case format_t::array_at:
    case format_t::array_put:
        return {true, true, true, 2, 0xFF}; // the element's type
    case format_t::array_push:
    case format_t::array_pop:
        return {true, true, true, 1, 0}; // `c` the element's type
    case format_t::array_slice:
        return {true, true, false, 2, 0x3FFFF}; // two registers, the `..=` bit, then the unsigned bit (R24; AQ421)
    case format_t::array_record_at:
    case format_t::array_record_put:
    case format_t::array_split:
    case format_t::element_at:
        return {true, true, false, 2, UINT32_MAX}; // c the low byte, the record above it
    case format_t::optional_at:
    case format_t::array_record_push:
    case format_t::array_record_pop:
        return {true, true, false, 2, 0xFFFFFF00};
    // A fixed array's rows (005/06 R2): the array's record above the low byte, a scalar row's element type, a record
    // row's index register, and fill's nothing.
    case format_t::fixed_at:
    case format_t::fixed_put:
        return {true, true, true, 2, UINT32_MAX};
    case format_t::fixed_record_at:
    case format_t::fixed_record_put:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::fixed_fill:
    case format_t::whole_method:
        return {true, true, false, 2, UINT32_MAX};
    case format_t::fixed_record_fill:
        return {true, true, false, 2, 0xFFFFFF00};
    case format_t::fixed_slice:
        return {true, true, true, 2, UINT32_MAX}; // the end's register, the record above it
    case format_t::array_call:
    case format_t::array_reserve:
    case format_t::array_insert:
    case format_t::fixed_method:
    case format_t::map_method:
        return {true, true, false, 2, UINT32_MAX}; // the method or flags, or `c`, and what is above them (005/06-2c, 07)
    case format_t::vector:
        return {true, true, false, 2, UINT32_MAX}; // `c`, n, and `d` or a swizzle's lanes and count above it (005/08)
    case format_t::math_call:
    case format_t::integer_division:
        return {true, true, false, 2, 0x00FFFFFF}; // `c`, then `d` and the function, or the function and the kind (005/09)
    case format_t::narrow_abc:
    case format_t::narrow_abc_count:
    case format_t::narrow_ab:
    case format_t::narrow_ab_immediate:
        return {true, true, false, 2, UINT32_MAX}; // the type, and `c` or an immediate; every other bit the verifier's (008/01 L1)
    case format_t::map_at:
        return {true, true, true, 2, UINT32_MAX}; // the map's record above a scalar part's type or 0 (005/07)
    }
    return {};
}

// AQ421: this file's layout, which an_instruction_has_one_encoding draws words against, is the library's own
// (bytecode.h `_fields`), row by row and word by word, with no seed: its `a`, `b` and `c`, its count of words, and
// every bit of the second word a field holds, the low byte `c` or `d` takes there included. A row that differs is
// named, so a layout drifted from the library fails at once, not at the draw that sets the drifted bit (R24's unsigned
// bit stood 0x1FFFF here for array_slice and string_slice).
void the_layout_is_the_librarys(test::context_t *context)
{
    uint32_t differ = 0;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        const bytecode::_fields_t fields = bytecode::_fields(info.format, info.page);
        const _layout_t layout = _layout(opcode);
        uint32_t second = fields.second | (fields.second_is_c || fields.second_is_d ? 0xFFu : 0u);
        bool same = layout.a == fields.a && layout.b == fields.b && layout.c == fields.c && layout.words == fields.words && (layout.words == 1 || layout.second == second);
        if (!same)
        {
            printf("%.*s: this file's layout (a %u, b %u, c %u, %u words, second 0x%x), the library's (a %u, b %u, c %u, %u words, second 0x%x)\n", static_cast<int>(info.name.length), info.name.data,
                   layout.a, layout.b, layout.c, layout.words, layout.second, fields.a, fields.b, fields.c, fields.words, second);
            differ++;
        }
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, differ, 0u);
}

void an_instruction_has_one_encoding(test::context_t *context)
{
    // On 07-1's AO2: random words of each opcode decode exactly when every bit no field holds is zero, and then encode
    // back to the same words, so a stray bit in a loaded program is refused, never ignored.
    test::random_t random = {.state = test::seed(context)};
    uint8_t extended_code = bytecode::opcode_info(opcode_t::extended).code;
    bool held = true;
    for (uint32_t index = 0; index < bytecode::opcode_count() && held; index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        if (opcode == opcode_t::extended)
        {
            continue;
        }
        _layout_t layout = _layout(opcode);
        bool extended = info.page == bytecode::page_t::extended;
        for (uint32_t trial = 0; trial < 64 && held; trial++)
        {
            uint64_t bits = test::next(&random);
            uint32_t strays = static_cast<uint32_t>(test::next(&random));
            // Each field's byte at random; each unused byte or bit run zero in half the trials.
            uint8_t a = static_cast<uint8_t>(bits >> 8);
            uint8_t b = static_cast<uint8_t>(bits >> 16);
            uint8_t c = static_cast<uint8_t>(bits >> 24);
            uint32_t second = static_cast<uint32_t>(bits >> 32);
            a = layout.a || (strays & 1) ? a : 0;
            b = layout.b || (strays & 2) ? b : 0;
            uint32_t unused_second = layout.words == 2 ? ~layout.second : 0;
            second = layout.words == 2 ? (second & (layout.second | ((strays & 8) ? unused_second : 0))) : second;
            // What stands above an immediate as its type widens it: ones over a negative one of a signed type.
            const bool negative = b >= static_cast<uint8_t>(bytecode::type_t::int8) && b <= static_cast<uint8_t>(bytecode::type_t::int64) && second >> 31 != 0;
            const uint8_t above = opcode == opcode_t::load_immediate && negative ? 0xFF : 0;
            c = extended ? info.code : (layout.c || (strays & 4) ? c : above);
            uint8_t code = extended ? extended_code : info.code;
            uint32_t words[2] = {static_cast<uint32_t>(code) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(b) << 16 | static_cast<uint32_t>(c) << 24, second};
            bool clean = (layout.a || a == 0) && (layout.b || b == 0) && (extended || layout.c || c == above) && (layout.words == 1 || (second & unused_second) == 0);
            instruction_t read = {};
            uint32_t length = 0;
            bool decoded = bytecode::decode(words, layout.words, 0, &read, &length);
            uint32_t again[2] = {};
            bool back = decoded && bytecode::encode(read, again) == layout.words && again[0] == words[0] && (layout.words == 1 || again[1] == words[1]);
            held = decoded == clean && (!decoded || (back && read.opcode == opcode && length == layout.words));
            if (!held)
            {
                printf("%.*s: 0x%08x 0x%08x decoded %u, clean %u, encoded back %u\n", static_cast<int>(info.name.length), info.name.data, words[0], words[1], decoded, clean, back);
            }
        }
    }
    PYCO_SCRIPT_CHECK(context, held);
}

void an_immediates_load_says_what_stands_above_it(test::context_t *context)
{
    // plans/008-speed 04 U12: the highest byte of the first word is ones where the type widens the immediate by its
    // sign and it is negative, else none; no instruction names it, and any other is refused.
    using bytecode::type_t;
    struct load_t
    {
        type_t type;
        uint32_t word;
        uint32_t above;
    };
    const load_t LOADS[] = {{type_t::boolean, 1, 0}, {type_t::int8, 0xFFFFFFFD, 0xFF}, {type_t::int16, 0xFFFF8000, 0xFF}, {type_t::int32, 0xFFFFFFFF, 0xFF}, {type_t::int32, 0x7FFFFFFF, 0}, {type_t::int64, 0x80000000, 0xFF},
                            {type_t::uint8, 200, 0}, {type_t::uint32, 0xFFFFFFFF, 0}, {type_t::uint64, 0x80000000, 0}, {type_t::float32, 0xBF800000, 0}};
    for (const load_t &load : LOADS)
    {
        uint32_t words[2] = {};
        const instruction_t wrote = {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(load.type), .c = 0, .d = 0, .word = load.word};
        instruction_t read = {};
        uint32_t length = 0;
        PYCO_SCRIPT_CHECK(context, bytecode::encode(wrote, words) == 2 && words[0] >> 24 == load.above && words[1] == load.word);
        PYCO_SCRIPT_CHECK(context, bytecode::decode(words, 2, 0, &read, &length) && read.b == wrote.b && read.c == 0 && read.word == load.word);
        words[0] ^= 0xFF000000u;
        PYCO_SCRIPT_CHECK(context, !bytecode::decode(words, 2, 0, &read, &length));
        words[0] ^= 0xFE000000u;
        PYCO_SCRIPT_CHECK(context, !bytecode::decode(words, 2, 0, &read, &length));
    }
}

void decoding_refuses_what_is_no_instruction(test::context_t *context)
{
    // A primary code no row has, an extended code no row has, and an instruction cut short by the code's end.
    uint32_t primary = bytecode::page_count(bytecode::page_t::primary);
    uint32_t extended = bytecode::page_count(bytecode::page_t::extended);
    instruction_t read = {};
    uint32_t length = 0;
    const uint32_t unknown[1] = {primary};
    PYCO_SCRIPT_CHECK(context, primary == 256 || !bytecode::decode(unknown, 1, 0, &read, &length));
    const uint32_t unknown_extended[2] = {bytecode::opcode_info(opcode_t::extended).code | extended << 24, 0};
    PYCO_SCRIPT_CHECK(context, extended == 256 || !bytecode::decode(unknown_extended, 2, 0, &read, &length));
    uint32_t words[2] = {};
    uint32_t count = bytecode::encode({.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4}, words);
    PYCO_SCRIPT_CHECK(context, count == 2 && !bytecode::decode(words, 1, 0, &read, &length) && !bytecode::decode(words, 2, 2, &read, &length));
    PYCO_SCRIPT_CHECK(context, bytecode::decode(words, 2, 0, &read, &length) && read.opcode == opcode_t::jump && read.word == 4 && length == 2);
}

struct _roles_t
{
    instruction_t instruction;
    const char *reads; // the registers in order, as digits
    const char *writes;
    int32_t clobber;
};

static bool _roles_are(const bytecode::registers_t &registers, const _roles_t &expected)
{
    bool same = registers.read_count == strlen(expected.reads) && registers.write_count == strlen(expected.writes) && registers.clobber == expected.clobber;
    for (uint32_t index = 0; index < registers.read_count && same; index++)
    {
        same = registers.reads[index] == static_cast<uint8_t>(expected.reads[index] - '0');
    }
    for (uint32_t index = 0; index < registers.write_count && same; index++)
    {
        same = registers.writes[index] == static_cast<uint8_t>(expected.writes[index] - '0');
    }
    return same;
}

void each_format_names_the_registers_it_reads_and_writes(test::context_t *context)
{
    // R1: the per-operand rules codegen's structural check and stage 08's verifier read. One instruction of each
    // format, its registers each its own; then every opcode reads and writes as many registers as its format's does. A
    // trap's `a` is its kind, a type's `b` its type, and a short immediate's `b` and `c` its bits: no register among
    // them.
    const _roles_t ROLES[] = {
        {{.opcode = opcode_t::add_int32, .a = 1, .b = 2, .c = 3, .d = 0, .word = 0}, "23", "1", -1},
        {{.opcode = opcode_t::shift_left_int32, .a = 1, .b = 2, .c = 3, .d = 0, .word = 0}, "23", "1", -1},
        {{.opcode = opcode_t::clamp_signed, .a = 1, .b = 2, .c = 3, .d = 4, .word = 0}, "234", "1", -1},
        {{.opcode = opcode_t::move, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "2", "1", -1},
        {{.opcode = opcode_t::add_immediate_int32, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5}, "2", "1", -1},
        {{.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 5}, "", "1", -1},
        {{.opcode = opcode_t::load_constant, .a = 1, .b = static_cast<uint8_t>(bytecode::type_t::int64), .c = 0, .d = 0, .word = 0}, "", "1", -1},
        {{.opcode = opcode_t::branch_less_signed, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "", -1},
        {{.opcode = opcode_t::branch_unless_less_float64, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "", -1},
        {{.opcode = opcode_t::branch_equal_signed_short, .a = 1, .b = 7, .c = 8, .d = 0, .word = 0}, "1", "", -1},
        // A loop's round (008/01): its counter read and written, then its end, a register's or its own 16 bits.
        {{.opcode = opcode_t::round_less_int32, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "1", -1},
        {{.opcode = opcode_t::round_array_load, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "1", -1},
        {{.opcode = opcode_t::round_array_element_mutable, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "1", -1},
        {{.opcode = opcode_t::round_less_int32_short, .a = 1, .b = 7, .c = 8, .d = 0, .word = 0}, "1", "1", -1},
        {{.opcode = opcode_t::branch_true, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, "1", "", -1},
        {{.opcode = opcode_t::branch_false, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, "1", "", -1},
        {{.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, "", "", -1},
        {{.opcode = opcode_t::jump_table, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, "1", "", -1},
        {{.opcode = opcode_t::call, .a = 4, .b = 2, .c = 3, .d = 0, .word = 0}, "45", "456", 4},
        {{.opcode = opcode_t::host_call, .a = 4, .b = 2, .c = 3, .d = 0, .word = 0}, "45", "456", 4},
        // A call through a function value (006/01 R1): its arguments, then `d`, read; its results written; its window
        // clobbered from `a`, the captures' register a + b among it.
        {{.opcode = opcode_t::call_function, .a = 4, .b = 2, .c = 1, .d = 6, .word = 0}, "456", "4", 4},
        {{.opcode = opcode_t::function_make, .a = 1, .b = 0, .c = 0, .d = 0, .word = 3}, "1", "", -1},
        {{.opcode = opcode_t::function_make_captures, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3}, "12", "", -1},
        // A member call (006/02 R6): its arguments past the receiver's register a, which the row writes, then `d`,
        // read; its results written; its window clobbered from `a`. An interface value's makes read both references,
        // or the slot's and the scalar.
        {{.opcode = opcode_t::member_call, .a = 4, .b = 3, .c = 1, .d = 8, .word = 0}, "568", "4", 4},
        {{.opcode = opcode_t::member_call_mutable, .a = 4, .b = 1, .c = 0, .d = 2, .word = 0}, "2", "", 4},
        {{.opcode = opcode_t::optional_value_mutable, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "2", "1", -1},
        {{.opcode = opcode_t::interface_make, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3}, "12", "", -1},
        {{.opcode = opcode_t::interface_make_scalar, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3}, "12", "", -1},
        {{.opcode = opcode_t::return_values, .a = 2, .b = 3, .c = 0, .d = 0, .word = 0}, "234", "", -1},
        {{.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, "", "", -1},
        {{.opcode = opcode_t::call_inlined, .a = 3, .b = 2, .c = 0, .d = 0, .word = 4}, "", "", -1},
        {{.opcode = opcode_t::trap, .a = 3, .b = 0, .c = 0, .d = 0, .word = 0}, "", "", -1},
        // The memory rows (plans/005-data 01 R17): a type's `b` or `c` is no register, nor is a record's second word.
        {{.opcode = opcode_t::load_frame, .a = 1, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 8}, "", "1", -1},
        {{.opcode = opcode_t::store_frame, .a = 1, .b = static_cast<uint8_t>(bytecode::type_t::int32), .c = 0, .d = 0, .word = 8}, "1", "", -1},
        {{.opcode = opcode_t::load_through, .a = 1, .b = 2, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 4}, "2", "1", -1},
        {{.opcode = opcode_t::store_through, .a = 1, .b = 2, .c = static_cast<uint8_t>(bytecode::type_t::int32), .d = 0, .word = 4}, "12", "", -1},
        {{.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8}, "", "1", -1},
        // A slot let go of names its record in the first word: none of those bytes is a register (007-boundary 07-8).
        {{.opcode = opcode_t::release, .a = 1, .b = 2, .c = 3, .d = 0, .word = 8}, "", "", -1},
        {{.opcode = opcode_t::copy, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, "1", "", -1},
        {{.opcode = opcode_t::constant_address, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, "", "1", -1},
        {{.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 3u << 8}, "1", "", -1},
        {{.opcode = opcode_t::equal_records, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::address_field, .a = 1, .b = 2, .c = 0, .d = 0, .word = 8}, "2", "1", -1},
        {{.opcode = opcode_t::make_case, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        // An enum's payload where it lies (008/02 S15): read into `a` through `b`, or made at `a` of `b`.
        {{.opcode = opcode_t::load_case, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 20 | 1}, "2", "1", -1},
        {{.opcode = opcode_t::case_address, .a = 1, .b = 2, .c = 4, .d = 0, .word = 3u << 8 | 1}, "2", "1", -1},
        {{.opcode = opcode_t::make_case_of, .a = 1, .b = 2, .c = 0x13, .d = 0, .word = 8u << 8 | 1}, "12", "", -1},
        // A string's rows (plans/005-data 05): a condition is no register, and a slice's offsets are.
        {{.opcode = opcode_t::string_append, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "12", "", -1},
        {{.opcode = opcode_t::string_join, .a = 1, .b = 2, .c = 3, .d = 0, .word = 0}, "123", "", -1},
        {{.opcode = opcode_t::string_compare, .a = 1, .b = 2, .c = 3, .d = 0, .word = 2u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::string_length, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "2", "1", -1},
        {{.opcode = opcode_t::string_byte, .a = 1, .b = 2, .c = 3, .d = 0, .word = 0}, "23", "1", -1},
        {{.opcode = opcode_t::string_slice, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 5u << 8 | 1u << 16}, "1245", "", -1},
        // The built-in call (R27): `text` reads the string it appends to and its value.
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 7u << 8}, "12", "", -1},
        // 22's functions (005-data 10 R5): the slot written whole through a, its sources, and `join`'s separator's
        // reference, `repeat`'s count or a padding's width and fill in the second word's bytes.
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::to_upper)}, "12", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::repeat) | 4u << 8}, "124", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::join) | 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::pad_right) | 4u << 8 | 5u << 16}, "1245", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::from_bytes)}, "12", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::to_bytes)}, "12", "", -1},
        // 10-2's parsers: `T` in the second byte is a type, no register (built_in_registers).
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::parse_int) | static_cast<uint32_t>(bytecode::type_t::uint64) << 8}, "12", "", -1},
        {{.opcode = opcode_t::string_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::built_in_t::parse_float) | static_cast<uint32_t>(bytecode::type_t::float64) << 8}, "12", "", -1},
        // A trap's message (R28): its trap no register, its message's reference read.
        {{.opcode = opcode_t::trap_message, .a = 5, .b = 2, .c = 0, .d = 0, .word = 0}, "2", "", -1},
        // An array's rows (plans/005-data 06): an element's type and a record are no register; every reference is
        // read, the slot written through it or not, and an index and a slice's bounds are read.
        {{.opcode = opcode_t::array_length, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0}, "2", "1", -1},
        {{.opcode = opcode_t::array_load, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4}, "23", "1", -1},
        {{.opcode = opcode_t::array_store, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4}, "123", "", -1},
        {{.opcode = opcode_t::array_push, .a = 1, .b = 2, .c = 4, .d = 0, .word = 0}, "12", "", -1},
        {{.opcode = opcode_t::array_pop, .a = 1, .b = 2, .c = 4, .d = 0, .word = 0}, "2", "1", -1},
        {{.opcode = opcode_t::array_slice, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 5u << 8}, "1245", "", -1},
        {{.opcode = opcode_t::array_load_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_element, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::array_store_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_push_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::array_pop_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::array_split, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        // A fixed array's rows (005/06 R2): as an array's, the array's record and an element's type no register.
        {{.opcode = opcode_t::fixed_load, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u | 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::fixed_store, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u | 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::fixed_load_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::fixed_store_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::fixed_fill, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::fixed_fill_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::fixed_slice, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u | 3u << 8}, "1234", "", -1},
        // 09's other methods (005/06-2c): an `array_call`'s registers by its method (its second word the method, `c`
        // above it and a scalar `remove`'s type above that, or `last`'s record), a fixed array's by its row, and
        // `insert`'s and `reserve`'s; a type, a record and a flag no register.
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0u | 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 1u | 3u << 8 | 4u << 16}, "23", "1", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 2u | 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 0, .c = 0, .d = 0, .word = 3u}, "1", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u | 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 0, .c = 0, .d = 0, .word = 6u}, "1", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 7u}, "12", "", -1},
        {{.opcode = opcode_t::array_call, .a = 1, .b = 2, .c = 0, .d = 0, .word = 8u | 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_insert, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_insert_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8}, "123", "", -1},
        {{.opcode = opcode_t::array_reserve, .a = 1, .b = 2, .c = 0, .d = 0, .word = bytecode::RESERVE_UNSIGNED | 4u << 8}, "12", "", -1},
        {{.opcode = opcode_t::array_reserve_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u << 8}, "12", "", -1},
        {{.opcode = opcode_t::fixed_contains, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::fixed_index_of, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8}, "123", "", -1},
        {{.opcode = opcode_t::fixed_sort, .a = 1, .b = 0, .c = 0, .d = 0, .word = 4u << 8}, "1", "", -1},
        {{.opcode = opcode_t::fixed_reversed, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u << 8}, "12", "", -1},
        {{.opcode = opcode_t::fixed_swap, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8}, "123", "", -1},
        // Over a whole collection (008/06 V7): a number's sum written, every other `a` read, a reference; b a
        // reference, or a scalar filled with; the element's type and the record no register.
        {{.opcode = opcode_t::whole_sum, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 5u << 8}, "2", "1", -1},
        {{.opcode = opcode_t::whole_sum_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::whole_least, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::whole_greatest, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::whole_fill, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u | 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::whole_fill_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        // A map's rows (005/07): `a` written where the row gives a scalar, else read, a reference; then b and c as the
        // row reads them; the map's record, and a scalar part's type, no register.
        {{.opcode = opcode_t::map_lookup, .a = 1, .b = 2, .c = 3, .d = 0, .word = 5u << 8}, "123", "", -1},
        {{.opcode = opcode_t::map_insert, .a = 1, .b = 2, .c = 3, .d = 0, .word = 5u << 8}, "123", "", -1},
        {{.opcode = opcode_t::map_next, .a = 1, .b = 2, .c = 3, .d = 0, .word = 5u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::map_key_at, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u | 5u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::map_value_at, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u | 5u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::map_length, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "2", "1", -1},
        {{.opcode = opcode_t::map_contains, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u | 5u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::map_remove, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u | 5u << 8}, "123", "", -1},
        {{.opcode = opcode_t::map_clear, .a = 1, .b = 0, .c = 0, .d = 0, .word = 5u << 8}, "1", "", -1},
        {{.opcode = opcode_t::map_keys, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::map_values, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 8}, "12", "", -1},
        {{.opcode = opcode_t::map_key_at_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u | 5u << 8}, "123", "", -1},
        {{.opcode = opcode_t::map_value_at_record, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u | 5u << 8}, "123", "", -1},
        // A vector's rows (005/08 R23), each kind by its row: `a` read, an address, or `vector_equal`'s bool written;
        // b; c an address or a scalar form's value, or none; clamp's `d`. The count and a swizzle's lanes no register.
        {{.opcode = opcode_t::vector_add, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::ivector_scale, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::vector_negate, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::vector_to_ivector, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::vector_equal, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::ivector_clamp, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8 | 4u << 16}, "1234", "", -1},
        {{.opcode = opcode_t::swizzle_read, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0x1Bu << 16 | 3u << 24}, "12", "", -1},
        {{.opcode = opcode_t::swizzle_write, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0x1Bu << 16 | 3u << 24}, "12", "", -1},
        // 21's vector rows (005/09 R6, R17): `vector_math`'s sources by its function's code, a third one's `d`;
        // `vector_dot`'s, `vector_length`'s and `vector_distance`'s `a` a float written.
        {{.opcode = opcode_t::vector_math, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8 | 0u << 24}, "12", "", -1},
        {{.opcode = opcode_t::vector_math, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8 | 9u << 24}, "123", "", -1},
        {{.opcode = opcode_t::vector_math, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8 | 4u << 16 | 11u << 24}, "1234", "", -1},
        {{.opcode = opcode_t::vector_normalize, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "12", "", -1},
        {{.opcode = opcode_t::vector_cross, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "123", "", -1},
        {{.opcode = opcode_t::vector_dot, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "23", "1", -1},
        {{.opcode = opcode_t::vector_length, .a = 1, .b = 2, .c = 0, .d = 0, .word = 3u << 8}, "2", "1", -1},
        {{.opcode = opcode_t::vector_distance, .a = 1, .b = 2, .c = 3, .d = 0, .word = 3u << 8}, "23", "1", -1},
        // 21's matrix rows (005/09-4, R26): `matrix_math`'s destination and b, `slerp`'s c, and the third byte's `d`
        // the angle's or t's float where its code takes one; `matrix_determinant`'s `a` a float written.
        {{.opcode = opcode_t::matrix_math, .a = 1, .b = 2, .c = 0, .d = 0, .word = 16u << 8 | static_cast<uint32_t>(core::matrix_function_t::translation) << 24}, "12", "", -1},
        {{.opcode = opcode_t::matrix_math, .a = 1, .b = 2, .c = 0, .d = 0, .word = 4u << 8 | 4u << 16 | static_cast<uint32_t>(core::matrix_function_t::quat_axis_angle) << 24}, "124", "", -1},
        {{.opcode = opcode_t::matrix_math, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8 | 4u << 16 | static_cast<uint32_t>(core::matrix_function_t::slerp) << 24}, "1234", "", -1},
        {{.opcode = opcode_t::matrix_determinant, .a = 1, .b = 2, .c = 0, .d = 0, .word = 9u << 8 | static_cast<uint32_t>(core::matrix_function_t::determinant3) << 24}, "2", "1", -1},
        // The coded rows (005/09 R17): `a` written; b, then c and the second byte's `d` as the function's code takes
        // them; a division's b and c.
        {{.opcode = opcode_t::math_float32, .a = 1, .b = 2, .c = 0, .d = 0, .word = 5u << 16}, "2", "1", -1},
        {{.opcode = opcode_t::math_float64, .a = 1, .b = 2, .c = 3, .d = 0, .word = 9u << 16}, "23", "1", -1},
        {{.opcode = opcode_t::math_float32, .a = 1, .b = 2, .c = 3, .d = 0, .word = 4u << 8 | 12u << 16}, "234", "1", -1},
        {{.opcode = opcode_t::integer_division, .a = 1, .b = 2, .c = 3, .d = 0, .word = 1u << 8 | 3u << 16}, "23", "1", -1},
        // The rows of 8 and 16 bits (008/01 L1): `a` written; b, then `c`, its operand or its count.
        {{.opcode = opcode_t::add_narrow, .a = 1, .b = 2, .c = 3, .d = 0, .word = bytecode::narrow_word(bytecode::type_t::int8)}, "23", "1", -1},
        {{.opcode = opcode_t::shift_left_narrow, .a = 1, .b = 2, .c = 3, .d = 0, .word = bytecode::narrow_word(bytecode::type_t::uint16)}, "23", "1", -1},
        {{.opcode = opcode_t::negate_narrow, .a = 1, .b = 2, .c = 0, .d = 0, .word = bytecode::narrow_word(bytecode::type_t::int16)}, "2", "1", -1},
        {{.opcode = opcode_t::add_immediate_narrow, .a = 1, .b = 2, .c = 0, .d = 0, .word = bytecode::narrow_word(bytecode::type_t::uint8) | 7}, "2", "1", -1},
    };
    // A slot for each format, the last a narrow row's with an immediate (008/01 L1).
    constexpr uint32_t FORMATS = static_cast<uint32_t>(format_t::narrow_ab_immediate) + 1;
    bytecode::registers_t registers = {};
    uint32_t reads[FORMATS] = {};
    uint32_t writes[FORMATS] = {};
    bool seen[FORMATS] = {};
    for (const _roles_t &roles : ROLES)
    {
        bytecode::registers_of(roles.instruction, &registers);
        PYCO_SCRIPT_CHECK(context, _roles_are(registers, roles));
        uint32_t format = static_cast<uint32_t>(bytecode::opcode_info(roles.instruction.opcode).format);
        seen[format] = true;
        reads[format] = registers.read_count;
        writes[format] = registers.write_count;
    }
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        opcode_t opcode = static_cast<opcode_t>(index);
        format_t format = bytecode::opcode_info(opcode).format;
        // A call's and a return's registers are by their counts, an `array_call`'s by its method and a fixed method's,
        // a map's, a vector's and one over a whole collection by its row: each held by its own rows above.
        if (format == format_t::extended || format == format_t::call || format == format_t::call_function || format == format_t::member_call || format == format_t::host_call || format == format_t::return_values || format == format_t::array_call || format == format_t::fixed_method || format == format_t::map_at ||
            format == format_t::map_method || format == format_t::vector || format == format_t::math_call || format == format_t::whole_method)
        {
            continue;
        }
        bytecode::registers_of(_sample(opcode), &registers);
        uint32_t at = static_cast<uint32_t>(format);
        PYCO_SCRIPT_CHECK(context, seen[at] && registers.read_count == reads[at] && registers.write_count == writes[at] && registers.clobber == -1);
    }
}
