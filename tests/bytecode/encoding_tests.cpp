// tests/bytecode/encoding_tests.cpp - the instruction encoding (plans/003 07 R3): every opcode's words, round trip and
// layout, and the words decoding refuses.

#include "cases.h"

#include <stdio.h>

using namespace pyco;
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
        instruction.a = 9;
        instruction.b = 10;
        instruction.word = 0xFEDCBA98;
        break;
    case format_t::branch_short:
    case format_t::call:
        instruction.a = 11;
        instruction.b = 0x34;
        instruction.c = 0x12;
        instruction.word = 0x80000001;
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
    case format_t::step:
    case format_t::extended:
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
        PYCO_CHECK(context, held);
    }
    // A short immediate is extended as its class: sign extension for signed types, zero extension for the rest.
    instruction_t below = {.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 0xFF, .c = 0xFF, .d = 0, .word = 0};
    instruction_t above = {.opcode = opcode_t::branch_less_unsigned_short, .a = 0, .b = 0xFF, .c = 0xFF, .d = 0, .word = 0};
    PYCO_CHECK(context, bytecode::short_immediate(below) == UINT64_MAX && bytecode::short_immediate(above) == 0xFFFF);
    // A target counts words from the instruction's end, both ways.
    PYCO_CHECK(context, bytecode::target_of(4, 2, 3) == 9 && bytecode::target_of(4, 2, static_cast<uint32_t>(-6)) == 0);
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
        return {true, true, false, 2, UINT32_MAX};
    case format_t::branch_short:
    case format_t::call:
        return {true, true, true, 2, UINT32_MAX};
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
    }
    return {};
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
            c = extended ? info.code : (layout.c || (strays & 4) ? c : 0);
            uint32_t unused_second = layout.words == 2 ? ~layout.second : 0;
            second = layout.words == 2 ? (second & (layout.second | ((strays & 8) ? unused_second : 0))) : second;
            uint8_t code = extended ? extended_code : info.code;
            uint32_t words[2] = {static_cast<uint32_t>(code) | static_cast<uint32_t>(a) << 8 | static_cast<uint32_t>(b) << 16 | static_cast<uint32_t>(c) << 24, second};
            bool clean = (layout.a || a == 0) && (layout.b || b == 0) && (extended || layout.c || c == 0) && (layout.words == 1 || (second & unused_second) == 0);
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
    PYCO_CHECK(context, held);
}

void decoding_refuses_what_is_no_instruction(test::context_t *context)
{
    // A primary code no row has, an extended code no row has, and an instruction cut short by the code's end.
    uint32_t primary = bytecode::page_count(bytecode::page_t::primary);
    uint32_t extended = bytecode::page_count(bytecode::page_t::extended);
    instruction_t read = {};
    uint32_t length = 0;
    const uint32_t unknown[1] = {primary};
    PYCO_CHECK(context, primary == 256 || !bytecode::decode(unknown, 1, 0, &read, &length));
    const uint32_t unknown_extended[2] = {bytecode::opcode_info(opcode_t::extended).code | extended << 24, 0};
    PYCO_CHECK(context, extended == 256 || !bytecode::decode(unknown_extended, 2, 0, &read, &length));
    uint32_t words[2] = {};
    uint32_t count = bytecode::encode({.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4}, words);
    PYCO_CHECK(context, count == 2 && !bytecode::decode(words, 1, 0, &read, &length) && !bytecode::decode(words, 2, 2, &read, &length));
    PYCO_CHECK(context, bytecode::decode(words, 2, 0, &read, &length) && read.opcode == opcode_t::jump && read.word == 4 && length == 2);
}
