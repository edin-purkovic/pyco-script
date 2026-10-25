// tests/bytecode/programs.cpp - hand-built programs for the bytecode suite's cases (cases.h).

#include "cases.h"

#include <stdio.h>

using namespace pyco;

bool build_hand(const allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, bytecode::program_t *program)
{
    bytecode::builder_t builder = {.allocator = allocator,
                                   .debug = debug,
                                   .function_words_maximum = 0,
                                   .program_bytes_maximum = 0,
                                   .functions = {.allocator = allocator},
                                   .types = {.allocator = allocator},
                                   .constants = {.allocator = allocator},
                                   .code = {.allocator = allocator},
                                   .table_directory = {.allocator = allocator},
                                   .tables = {.allocator = allocator},
                                   .names = {.allocator = allocator},
                                   .entries = {.allocator = allocator},
                                   .callable = {.allocator = allocator},
                                   ._pool = {.allocator = allocator},
                                   ._open = false};
    bool kept = true;
    for (uint32_t index = 0; index < count && kept; index++)
    {
        const hand_function_t &hand = functions[index];
        kept = bytecode::begin_function(&builder, core::text(hand.name), hand.name_range, hand.parameters, hand.results, hand.write_back_count, true) == bytecode::built_t::kept;
        for (uint32_t constant = 0; constant < hand.constants.count && kept; constant++)
        {
            uint32_t at = 0;
            kept = bytecode::add_constant(&builder, hand.constants.data[constant], &at) && at == constant;
        }
        uint32_t table = 0;
        kept = kept && (hand.table.count == 0 || bytecode::add_table(&builder, hand.table_low, hand.table, hand.table_default, &table));
        for (uint32_t instruction = 0; instruction < hand.code.count && kept; instruction++)
        {
            source::range_t range = {.start = {instruction + 10}, .end = {instruction + 11}};
            kept = bytecode::emit(&builder, hand.code.data[instruction], range) == bytecode::built_t::kept;
        }
        kept = kept && bytecode::end_function(&builder, hand.frame_size) == bytecode::built_t::kept;
    }
    kept = kept && bytecode::finish(&builder, program) == bytecode::built_t::kept;
    bytecode::destroy(&builder);
    return kept;
}

bool disassembles_as(test::context_t *context, const bytecode::program_t *program, const char *expected, const char *name)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = bytecode::disassemble(program, nullptr, &out);
    bool same = written && core::equal(core::view(&out), core::text(expected));
    if (!same)
    {
        printf("%s: the disassembly is:\n%.*s", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}
