// tests/codegen/refusal_tests.cpp - a refusal at every allocation of codegen (D8, as the IR suite's sweep holds the
// IR's pipeline): the IR built once, then generated with debug info from an allocator refused at each allocation in
// turn, on a program that reaches every allocating path of the selection, the allocation, the emission, the check and
// the builder, and on one whose refusals reach a loop header's read (AQ33). A refusal must end the generation as a
// refusal, with nothing leaked and nothing left in the program, and never as a fault or a limit; past the last
// allocation the bytes are the whole run's. On `sanitize`, a read past an array a refused push left short would show.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// Pool constants of both kinds hoisted into a loop and loaded at a use, a loop-carried swap through the temporary, a
// defer chain's jump table left by `return`, `break` and `continue`, so its edges have stubs, calls with several
// results and a write-back, a window above live values, conversions free and not, an integer bit_cast, a float branch,
// an `else if` chain, and an `assert`.
static const char EVERY_PATH[] = "pair :: function(value int, &mutable total int) (int, int) {\n    total += value\n    return value * 2, value + 1\n}\n\n"
                                 "classify :: function(value int) int {\n    if value < 0 {\n        return -1\n    } else if value == 0 {\n        return 0\n    } else if value < 10 {\n"
                                 "        return 1\n    } else {\n        return 2\n    }\n}\n\n"
                                 "find :: function(limit int) int {\n    total := 0\n    a := 1\n    b := 2\n    for index in 0 ..< limit {\n        defer { total += 100 }\n        a, b = b, a\n"
                                 "        if index == 3 {\n            return index + total + a\n        }\n        if index == 1 {\n            continue\n        }\n        if index > 5 {\n"
                                 "            break\n        }\n        total += index\n    }\n    return total + b\n}\n\n"
                                 "scale :: function(x float64, big int64) (float64, int64, int8, uint32) {\n    y := x\n    wide := big\n    for _step in 0 ..< 3 {\n        y = y * 1.25 + 0.5\n"
                                 "        wide = wide + 5000000000 - 4999999999\n    }\n    if y < x {\n        y = x\n    }\n    return y, wide, int8(big - 1), bit_cast[uint32](int32(big))\n}\n\n"
                                 "main :: function() int {\n    total := 1\n    doubled, next := pair(20, &mutable total)\n    kept := doubled * 3\n    y, wide, narrow, bits := scale(2.0, 7)\n"
                                 "    assert(y > 2.0)\n    return kept + next + total + classify(next) + find(10) + int(wide) + int(narrow) + int(bits % 100)\n}\n";

// The generator's fuzz's seed 44, input 776 (AQ33): a range refused for a value the loop's header reads, defined
// before it, so the header's extension found no range of it. A sweep, not one count, so it holds as allocations move.
static const char LOOP_HEADER_READ[] = "f_1 :: function(v_2 int32, v_3 float) float {\n    if v_2 <= 0 {\n        return v_3\n    }\n    return f_1(v_2 - 1, saturating_convert[float32](float64(1.0e-40)))\n}\n\n"
                                       "main :: function() (float, int64, float32) {\n    _ = f_1((int(2147483647) & 7), float(-0.0))\n    v_4 := uint64(3)\n    v_5 := uint64(0)\n    if true {\n        v_6 := 0\n"
                                       "        while v_6 < 4 {\n            v_6 += 1\n            v_7 := -(((((((((int64(-16) & 15)) + (int64(-8) & 15)) % ((int64(14) & 7) | 1)) & 15)) * (int64(18) & 7)) & 63))\n"
                                       "            v_8 := int32(-13)\n        }\n        if false {\n            v_4, v_5 = v_5, v_4\n"
                                       "        } else if ((uint32(0) < uint32((int64(-9) & 63))) && (float(100.0) == float(-0.0))) {\n            v_5, v_4 = v_4, v_5\n"
                                       "            assert(((v_6 / ((int(13) & 7) | 1)) ^ (v_6 / ((int(13) & 7) | 1))) == int32(0))\n            v_9 := saturating_convert[int32](uint32(17))\n        }\n"
                                       "        for v_10 in uint64(0) ..= uint64(5) {\n            v_11 := ((((((-(((v_6 % ((v_6 & 7) | 1)) & 63)) & 15)) + (int32(0) & 15)) & 15)) * (int32(!(true)) & 7))\n"
                                       "            v_12 := ((((saturating_convert[int32](wrapping_convert[int64](v_6)) & 15)) - (v_11 & 15)) != v_6)\n            v_4, v_5 = v_5, v_4\n        }\n    } else {\n"
                                       "        assert(((int32(-11) % ((int32(0) & 7) | 1)) ^ (int32(-11) % ((int32(0) & 7) | 1))) == int32(0))\n        assert((wrapping_convert[int](v_4) ^ wrapping_convert[int](v_4)) == int32(0))\n    }\n"
                                       "    return float32(0.0), int64((((((((uint32(4294967295) & 15)) + (uint32(13) & 15)) / (((((uint32(12) | 16)) - (uint32(15) & 15)) & 7) | 1)) & 15)) + (uint32(0) & 15))), float(0.5)\n}\n";

// Every container the bytecode builder fills (AQ128): records of a struct holding a string, of an enum whose case holds
// one and of an optional of the struct, their slots, a struct constant with a string in it, and the strings' pool, with
// each string row on the way.
static const char CONTAINER_PATHS[] = "named :: struct { name string, count int }\nshape :: enum { circle(r int), label(text string), empty }\n"
                                      "DEFAULT :: named { .name = \"ann\", .count = 2 }\n\n"
                                      "main :: function() int {\n    a := DEFAULT\n    a.name += \"e\"\n    b := a.name + \"!\"\n    s := shape.label(b)\n    maybe := ?named{}\n    maybe = a\n"
                                      "    total := 0\n    for character in b {\n        total += character\n    }\n    n := match s {\n        .label(text) => text.length()\n"
                                      "        .circle(r) => r\n        .empty => 0\n    }\n    same := if a.name < b then 1 else 0\n"
                                      "    return total + n + same + (maybe?.count ?? 0) + b[0 ..< 1].length() + int(b.byte(0))\n}\n";

static bool _same_block(const bytecode::program_t *one, const bytecode::program_t *other)
{
    return one->size == other->size && memcmp(one->block, other->block, one->size) == 0;
}

// `text` generated from an allocator refused at each allocation in turn: true when every refusal ends clean.
static bool _sweep(test::context_t *context, const char *text, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    PYCO_SCRIPT_CHECK(context, built.built);
    if (!built.built)
    {
        destroy(&built);
        return false;
    }
    // Whole, it generates and runs alike, as every program does.
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text, name));
    const codegen::options_t options = {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t whole_list = {.allocator = context->allocator};
    bytecode::verified_program_t whole = {};
    bool clean = codegen::generate(context->allocator, &built.ir, &built.registry, &whole_list, &whole, &message, options) == codegen::generated_t::generated;
    PYCO_SCRIPT_CHECK(context, clean);
    diagnostics::destroy(&whole_list);
    uint64_t refused = 1;
    for (; refused < 100000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        const allocator_t *allocator = core::allocator_of(&tracking);
        diagnostics::list_t list = {.allocator = allocator};
        bytecode::verified_program_t program = {};
        core::clear(&message);
        codegen::generated_t generated = codegen::generate(allocator, &built.ir, &built.registry, &list, &program, &message, options);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            clean = generated == codegen::generated_t::refused && bytecode::program(&program)->block == nullptr && bytecode::program(&program)->size == 0 && diagnostics::count(&list) == 0;
        }
        else
        {
            clean = generated == codegen::generated_t::generated && _same_block(bytecode::program(&program), bytecode::program(&whole));
        }
        if (!clean)
        {
            printf("%s: refusing allocation %llu of codegen's: generated %u, %s: %.*s\n", name, static_cast<unsigned long long>(refused), static_cast<uint32_t>(generated), reached ? "refused" : "whole", static_cast<int>(message.bytes.count),
                   message.bytes.data);
        }
        bytecode::destroy(&program);
        diagnostics::destroy(&list);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-codegen-tests: the refusal sweep of %s: %llu allocations refused in turn\n", name, static_cast<unsigned long long>(refused - 1));
    clean = clean && refused >= 2 && refused < 100000;
    bytecode::destroy(&whole);
    core::destroy(&message.bytes);
    destroy(&built);
    return clean;
}

// `text`'s `main` run by the evaluator from an allocator refused at each allocation in turn (005/06 R36: the record its
// constant's nodes expand into, and the walk's stack): each refusal ends as `refused` with nothing leaked, and past the
// last allocation the results are the whole run's.
static bool _evaluator_sweep(test::context_t *context, const char *text, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    const codegen::options_t options = {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t list = {.allocator = context->allocator};
    bytecode::verified_program_t program = {};
    bool clean = built.built && codegen::generate(context->allocator, &built.ir, &built.registry, &list, &program, &message, options) == codegen::generated_t::generated;
    PYCO_SCRIPT_CHECK(context, clean);
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000000};
    const uint32_t entry = clean ? static_cast<uint32_t>(built.ir.entry) : 0;
    evaluator::outcome_t whole = {.allocator = context->allocator};
    clean = clean && evaluator::run(bytecode::program(&program), entry, {.data = nullptr, .count = 0}, limits, &whole, evaluator::mode_t::trusting) == evaluator::ran_t::ran && whole.trap == bytecode::trap_t::none;
    PYCO_SCRIPT_CHECK(context, clean);
    uint64_t refused = 1;
    for (; refused < 100000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        evaluator::outcome_t outcome = {.allocator = core::allocator_of(&tracking)};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), entry, {.data = nullptr, .count = 0}, limits, &outcome, evaluator::mode_t::trusting);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            clean = ran == evaluator::ran_t::refused;
        }
        else
        {
            clean = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == whole.results.count &&
                    memcmp(outcome.results.data, whole.results.data, whole.results.count * sizeof(uint64_t)) == 0;
        }
        if (!clean)
        {
            printf("%s: refusing allocation %llu of the evaluator's: ran %u, %s\n", name, static_cast<unsigned long long>(refused), static_cast<uint32_t>(ran), reached ? "refused" : "whole");
        }
        evaluator::destroy(&outcome);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-codegen-tests: the evaluator's refusal sweep of %s: %llu allocations refused in turn\n", name, static_cast<unsigned long long>(refused - 1));
    clean = clean && refused >= 2 && refused < 100000;
    evaluator::destroy(&whole);
    bytecode::destroy(&program);
    diagnostics::destroy(&list);
    core::destroy(&message.bytes);
    destroy(&built);
    return clean;
}

void a_refusal_anywhere_in_codegen_ends_clean(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, _sweep(context, EVERY_PATH, "every path"));
    PYCO_SCRIPT_CHECK(context, _sweep(context, LOOP_HEADER_READ, "a loop's header read"));
    PYCO_SCRIPT_CHECK(context, _sweep(context, CONTAINER_PATHS, "every container of the builder"));
    PYCO_SCRIPT_CHECK(context, _sweep(context, NODE_PATHS_TEXT, "constants held by their nodes"));
    PYCO_SCRIPT_CHECK(context, _evaluator_sweep(context, NODE_PATHS_TEXT, "constants held by their nodes"));
    // AQ128: the growth point moved across the containers, so a refusal lands in each one's growth: 0 to 15 strings of
    // the pool before a join's, and 0 to 15 records before a struct's that holds a string, with its constant.
    bool clean = true;
    for (uint32_t count = 0; count < 16 && clean; count++)
    {
        char text[4096] = "main :: function() int {\n    total := 0\n";
        for (uint32_t index = 0; index < count; index++)
        {
            char line[64] = {};
            snprintf(line, sizeof(line), "    total += \"x%u\".length()\n", index);
            strcat(text, line);
        }
        strcat(text, "    word := \"ab\"\n    joined := word + word\n    return total + joined.length()\n}\n");
        clean = _sweep(context, text, "strings before a join");
    }
    for (uint32_t count = 0; count < 16 && clean; count++)
    {
        char text[4096] = "";
        for (uint32_t index = 0; index < count; index++)
        {
            char line[96] = {};
            snprintf(line, sizeof(line), "r%u :: struct { x int }\n", index);
            strcat(text, line);
        }
        strcat(text, "named :: struct { name string, count int }\nDEFAULT :: named { .name = \"ann\", .count = 2 }\n\nmain :: function() int {\n    total := 0\n");
        for (uint32_t index = 0; index < count; index++)
        {
            char line[96] = {};
            snprintf(line, sizeof(line), "    p%u := r%u { .x = total }\n    total += p%u.x\n", index, index, index);
            strcat(text, line);
        }
        strcat(text, "    a := DEFAULT\n    a.name += \"e\"\n    return total + a.name.length() + a.count\n}\n");
        clean = _sweep(context, text, "records before a string's");
    }
    PYCO_SCRIPT_CHECK(context, clean);
}
