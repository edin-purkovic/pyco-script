// tests/codegen/programs.cpp - the codegen suite's programs (programs.h): generated, disassembled, and run on bytecode
// against the IR.

#include "programs.h"

#include "differential/tested_host.h"

#include <stdio.h>

using namespace pyco_script;

static const interpreter::limits_t LIMITS = {.recursion_limit = 200, .step_budget = 1000000};

codegen::generated_t generate_bytecode(test::context_t *context, built_program_t *built, const codegen::options_t &options, bytecode::verified_program_t *program, core::string_builder_t *message, core::string_builder_t *listed)
{
    diagnostics::list_t list = {.allocator = context->allocator};
    // An optimized program's plain forms, as the compiler passes them, unless the case gave its own.
    codegen::options_t given = options;
    given.unoptimized = options.unoptimized.count > 0 || built->plain_count < built->ir.functions.count ? options.unoptimized : core::view_t<const ir::function_t>{.data = built->plain.data, .count = built->plain_count};
    codegen::generated_t generated = codegen::generate(context->allocator, &built->ir, &built->registry, &list, program, message, given);
    bool written = listed == nullptr || diagnostics::finish(&list, &built->registry);
    for (uint32_t index = 0; listed != nullptr && index < diagnostics::count(&list) && written; index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, index);
        source::position_t position = source::position(&built->registry, shown.range.start);
        written = core::append(listed, diagnostics::code_text(shown.code)) && core::append_byte(listed, ' ') && core::append(listed, source::file(&built->registry, position.file).path) && core::append_byte(listed, ' ') &&
                  core::append_unsigned(listed, position.line) && core::append_byte(listed, ':') && core::append_unsigned(listed, position.column) && core::append_byte(listed, '\n');
    }
    diagnostics::destroy(&list);
    return written ? generated : codegen::generated_t::refused;
}

bool bytecode_runs_alike(test::context_t *context, built_program_t *built, const interpreter::limits_t &limits, core::string_builder_t *difference, bytecode::verified_program_t *kept, codegen::placing_t placing)
{
    bytecode::verified_program_t generated = {};
    bytecode::verified_program_t *program = kept != nullptr ? kept : &generated;
    if (!built->built || built->ir.entry < 0)
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("not built: ")) && core::append(difference, core::view(&built->violation)));
        return false;
    }
    uint32_t entry = static_cast<uint32_t>(built->ir.entry);
    interpreter::outcome_t expected = {.allocator = context->allocator};
    differential::tested_host_t tested = {};
    differential::make_tested_host(&tested);
    interpreter::ran_t ran = interpreter::ran_t::refused;
    bool alike = differential::interpret(context->allocator, &built->ir, &built->registry, entry, limits, &tested.hosted, &expected, &ran, difference, plain_forms(built)) == differential::compared_t::alike && ran == interpreter::ran_t::ran;
    if (!alike)
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the interpreter did not run it")));
    }
    differential::compared_t compared = alike ? differential::run_alike(context->allocator, &built->ir, &built->registry, entry, limits, &expected, program, difference, nullptr, plain_forms(built), &tested.hosted, placing) : differential::compared_t::refused;
    if (alike && compared != differential::compared_t::alike)
    {
        PYCO_SCRIPT_UNUSED(core::append(difference, core::text(" (compared ")) && core::append_unsigned(difference, static_cast<uint32_t>(compared)) && core::append(difference, core::text(")")));
        alike = false;
    }
    differential::destroy(&tested);
    interpreter::destroy(&expected);
    bytecode::destroy(&generated);
    return alike;
}

static bool _runs_alike(test::context_t *context, const char *text, const interpreter::limits_t &limits, const ir::whole_limits_t &whole, const char *name, codegen::placing_t placing = codegen::placing_t::cheaper)
{
    bool alike = true;
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    // AQ10: the program at O0 and optimized names its functions alike.
    bytecode::verified_program_t programs[2] = {};
    for (uint32_t level = 0; level < 2 && alike; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built, whole);
        if (level == 1 && built.built)
        {
            optimize_program(&built);
        }
        alike = bytecode_runs_alike(context, &built, limits, &difference, &programs[level], placing) && (level == 0 || differential::named_alike(bytecode::program(&programs[0]), bytecode::program(&programs[1]), &difference));
        if (!alike)
        {
            printf("%s, %s: %.*s\n", name, level == 0 ? "at O0" : "optimized", static_cast<int>(difference.bytes.count), difference.bytes.data);
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            bytecode::verified_program_t program = {};
            if (built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &out) == codegen::generated_t::generated)
            {
                core::clear(&out);
                PYCO_SCRIPT_UNUSED(bytecode::disassemble(bytecode::program(&program), nullptr, &out));
                printf("%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
            }
            bytecode::destroy(&program);
            core::destroy(&out);
        }
        destroy(&built);
    }
    bytecode::destroy(&programs[0]);
    bytecode::destroy(&programs[1]);
    core::destroy(&difference);
    return alike;
}

bool runs_alike(test::context_t *context, const char *text, const interpreter::limits_t &limits, const char *name)
{
    return _runs_alike(context, text, limits, {}, name);
}

bool runs_alike(test::context_t *context, const char *text, const char *name)
{
    return _runs_alike(context, text, LIMITS, {}, name);
}

bool runs_alike(test::context_t *context, const char *text, codegen::placing_t placing, const char *name)
{
    return _runs_alike(context, text, LIMITS, {}, name, placing);
}

bool runs_alike(test::context_t *context, const char *text, const ir::whole_limits_t &whole, const char *name)
{
    return _runs_alike(context, text, LIMITS, whole, name);
}

bool disassembles_as(test::context_t *context, const char *text, bool optimized, const char *expected, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    if (optimized && built.built)
    {
        optimize_program(&built, ir::WITHOUT_INLINING);
    }
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    bool same = built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &out) == codegen::generated_t::generated;
    if (same)
    {
        core::clear(&out);
        same = bytecode::disassemble(bytecode::program(&program), nullptr, &out) && core::equal(core::view(&out), core::text(expected));
    }
    if (!same)
    {
        printf("%s, %s: the disassembly is:\n%.*s", name, optimized ? "optimized" : "at O0", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    bytecode::destroy(&program);
    core::destroy(&out);
    destroy(&built);
    return same;
}

uint32_t opcodes_in(test::context_t *context, const char *text, bool optimized, bytecode::opcode_t opcode, codegen::placing_t placing)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    if (optimized && built.built)
    {
        optimize_program(&built, ir::WITHOUT_INLINING);
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint32_t found = UINT32_MAX;
    if (built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0, .placing = placing}, &program, &message) == codegen::generated_t::generated)
    {
        found = 0;
        for (uint32_t index = 0; index < bytecode::function_count(bytecode::program(&program)); index++)
        {
            bytecode::function_t function = bytecode::function(bytecode::program(&program), index);
            for (uint32_t at = 0; at < function.code.count;)
            {
                bytecode::instruction_t instruction = {};
                uint32_t length = 0;
                if (!bytecode::decode(function.code.data, function.code.count, at, &instruction, &length))
                {
                    break;
                }
                found += instruction.opcode == opcode ? 1 : 0;
                at += length;
            }
        }
    }
    bytecode::destroy(&program);
    core::destroy(&message);
    destroy(&built);
    return found;
}

bool generates_as(test::context_t *context, const char *text, bool entry, bool optimized, const codegen::options_t &options, codegen::generated_t expected, const char *listed, const char *name)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, entry, &built);
    bool held = built.built && (!optimized || optimize_program(&built));
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    codegen::generated_t generated = held ? generate_bytecode(context, &built, options, &program, &message, &shown) : codegen::generated_t::refused;
    held = held && generated == expected && core::equal(core::view(&shown), core::text(listed)) && (generated == codegen::generated_t::generated) == (bytecode::program(&program)->block != nullptr);
    if (!held)
    {
        printf("%s, %s: generated %u (%u expected), built %u, listing:\n%.*s%.*s\n", name, optimized ? "optimized" : "at O0", static_cast<uint32_t>(generated), static_cast<uint32_t>(expected), built.built, static_cast<int>(shown.bytes.count),
               shown.bytes.data, static_cast<int>(message.bytes.count), message.bytes.data);
    }
    bytecode::destroy(&program);
    core::destroy(&shown.bytes);
    core::destroy(&message.bytes);
    if (held && generated == codegen::generated_t::generated && entry)
    {
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        held = bytecode_runs_alike(context, &built, LIMITS, &difference);
        if (!held)
        {
            printf("%s, %s: %.*s\n", name, optimized ? "optimized" : "at O0", static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        core::destroy(&difference.bytes);
    }
    destroy(&built);
    return held;
}
