// tests/vm/assert_tests.cpp - the VM's debug net end to end (plans/003 09 R12, AQ15): what `--deliberate-<what>` runs,
// each a verified program whose block is then changed in place, as no verified program can be, so the net's assert
// for it fails and traps. ctest runs each under lldb in the builds with asserts and checks its line; both dispatches
// assert an impossible code, so `debug` and `debug-switch` run those two each its own way.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const type_t INT8_[] = {type_t::int8};
static const type_t INT32_[] = {type_t::int32};
// `same`: its argument back.
static const instruction_t SAME[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}};
// `bump`: its argument plus 1.
static const instruction_t BUMP[] = {{.opcode = opcode_t::add_immediate_narrow, .a = 0, .b = 0, .c = 0, .d = 0, .word = bytecode::narrow_word(type_t::int8) | 1}, {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}};
static const hand_function_t FUNCTIONS[] = {
    {.name = "same", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SAME, 1}, .name_range = {}},
    {.name = "bump", .parameters = {INT8_, 1}, .results = {INT8_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BUMP, 2}, .name_range = {}},
};
constexpr uint32_t SAME_FUNCTION = 0;
constexpr uint32_t BUMP_FUNCTION = 1;

int deliberate_vm_assert(const char *what)
{
    bytecode::verified_program_t program = {};
    vm::context_t machine = {};
    if (!verify_hand(nullptr, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), false, &program) || !vm::create({.allocator = nullptr, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
    {
        printf("the deliberate assert's program was not made\n");
        return 2;
    }
    const bytecode::program_t *block = bytecode::program(&program);
    // The block's words under the read-only views of them, which only these runs write.
    uint32_t *same = const_cast<uint32_t *>(bytecode::function(block, SAME_FUNCTION).code.data);
    uint32_t *bump = const_cast<uint32_t *>(bytecode::function(block, BUMP_FUNCTION).code.data);
    uint32_t primary = bytecode::page_count(bytecode::page_t::primary);
    uint32_t extended = bytecode::page_count(bytecode::page_t::extended);
    uint32_t function = SAME_FUNCTION;
    uint64_t argument = 1;
    if (strcmp(what, "unknown-code") == 0 && primary < 256)
    {
        // The first code no primary row has.
        same[0] = (same[0] & ~0xFFu) | primary;
    }
    else if (strcmp(what, "unknown-extended-code") == 0 && extended < 256)
    {
        // The primary `extended` row, naming the first code no extended row has.
        same[0] = bytecode::code_of(opcode_t::extended) | (extended << 24);
    }
    else if (strcmp(what, "noncanonical-immediate") == 0)
    {
        // 200 is no int8 extended from the row's 16 bits, its type kept beside it.
        bump[1] = bytecode::narrow_word(type_t::int8) | 200;
        function = BUMP_FUNCTION;
        argument = 0;
    }
    else if (strcmp(what, "noncanonical-result") == 0)
    {
        // `same` returns an int8 now, and 0x100, a canonical int32, is none.
        *const_cast<type_t *>(bytecode::function(block, SAME_FUNCTION).results.data) = type_t::int8;
        argument = 0x100;
    }
    else
    {
        printf("no deliberate VM assert `%s`, or no code free on its page\n", what);
        return 2;
    }
    uint64_t result = 0;
    vm::ran_t ran = vm::run(&machine, &program, function, {&argument, 1}, &result);
    // Reached only in a build with asserts off.
    printf("the VM's run ended %u\n", static_cast<uint32_t>(ran));
    vm::destroy(&machine);
    bytecode::destroy(&program);
    return 1;
}
