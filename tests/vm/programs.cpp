// tests/vm/programs.cpp - the programs the VM suite's cases run (cases.h).

#include "cases.h"

#include <stdio.h>

using namespace pyco_script;

bool verify_hand(const allocator_t *allocator, const hand_function_t *functions, uint32_t count, bool debug, bytecode::verified_program_t *program, const hand_memory_t *memory)
{
    bytecode::program_t built = {};
    if (!build_unverified(allocator, functions, count, debug, &built, memory))
    {
        return false;
    }
    bytecode::rejection_t rejection = {};
    bytecode::verified_t verified = bytecode::verify(nullptr, &built, &rejection, program, bytecode::verify_options_t{.stretches = true});
    if (verified != bytecode::verified_t::accepted)
    {
        core::string_view_t rule = bytecode::rule_name(rejection.rule);
        const char *function = rejection.function < count ? functions[rejection.function].name : "none";
        printf("the verifier %s a hand-built program: %.*s at function %u (%s), offset %u\n", verified == bytecode::verified_t::refused ? "refused" : "rejects", static_cast<int>(rule.length), rule.data, rejection.function, function,
               rejection.offset);
    }
    bytecode::destroy(&built);
    return verified == bytecode::verified_t::accepted;
}

bool verifies_audited(test::context_t *context, const bytecode::verified_program_t *program, const char *name)
{
    bytecode::rejection_t rejection = {};
    bytecode::verified_t verified = bytecode::verify(context->allocator, bytecode::program(program), &rejection, bytecode::verify_options_t{.audit_pins = true});
    if (verified != bytecode::verified_t::accepted)
    {
        core::string_view_t rule = bytecode::rule_name(rejection.rule);
        printf("%s: verified %u under the pins' audit, %.*s at function %u, offset %u\n", name, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset);
    }
    return verified == bytecode::verified_t::accepted;
}

bool generate_text(test::context_t *context, const char *text, bool optimized, bool debug, built_program_t *built, bytecode::verified_program_t *program)
{
    build_text(context->allocator, text, built);
    if (!built->built || (optimized && !optimize_program(built)))
    {
        printf("not built%s: %.*s\n", optimized ? " and optimized" : "", static_cast<int>(built->violation.bytes.count), built->violation.bytes.data);
        // Its diagnostics, so a program that does not compile says why.
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        if (diagnostics::render_text(&built->diagnostics, &built->registry, &shown))
        {
            printf("%.*s", static_cast<int>(shown.bytes.count), shown.bytes.data);
        }
        core::destroy(&shown.bytes);
        return false;
    }
    diagnostics::list_t list = {.allocator = context->allocator};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    // An optimized program's plain forms, as the compiler passes them (005/05 AQ136, 005/06 R41).
    core::view_t<const ir::function_t> plain = {.data = built->plain.data, .count = built->plain_count == built->ir.functions.count ? built->plain_count : 0};
    codegen::generated_t generated = codegen::generate(context->allocator, &built->ir, &built->registry, &list, program, &message, {.debug = debug, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .stretches = true, .unoptimized = plain});
    if (generated != codegen::generated_t::generated)
    {
        printf("not generated (%u): %.*s\n", static_cast<uint32_t>(generated), static_cast<int>(message.bytes.count), message.bytes.data);
    }
    diagnostics::destroy(&list);
    core::destroy(&message.bytes);
    return generated == codegen::generated_t::generated;
}

uint32_t function_named(const bytecode::verified_program_t *program, const char *name)
{
    uint32_t index = UINT32_MAX;
    return bytecode::find(bytecode::program(program), core::text(name), &index) ? index : UINT32_MAX;
}

bool vm_runs_alike(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const char *name)
{
    core::tracking_allocator_t evaluated = {.parent = context->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    evaluator::ran_t ran = differential::run_evaluator(&evaluated, bytecode::program(program), function, arguments, limits, &outcome, evaluator::mode_t::trusting);
    differential::compared_t compared = ran == evaluator::ran_t::ran ? differential::vm_alike(context->allocator, program, function, arguments, limits, &outcome, core::peak_bytes(&evaluated), &difference) : differential::compared_t::different;
    if (compared != differential::compared_t::alike)
    {
        printf("%s: the evaluator ran %u, compared %u: %.*s\n", name, static_cast<uint32_t>(ran), static_cast<uint32_t>(compared), static_cast<int>(difference.bytes.count), difference.bytes.data);
    }
    evaluator::destroy(&outcome);
    core::destroy(&evaluated);
    core::destroy(&difference.bytes);
    return compared == differential::compared_t::alike;
}
