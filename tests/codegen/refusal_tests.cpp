// tests/codegen/refusal_tests.cpp - a refusal at every allocation of codegen (D8, as the IR suite's sweep holds the
// IR's pipeline): the IR built once, then generated with debug info from an allocator refused at each allocation in
// turn, on a program that reaches every allocating path of the selection, the allocation, the emission, the check and
// the builder. A refusal must end the generation as a refusal, with nothing leaked and nothing left in the program, and
// never as a fault or a limit; past the last allocation the bytes are the whole run's. On `sanitize`, a read past an
// array a refused push left short would show.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco;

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

static bool _same_block(const bytecode::program_t *one, const bytecode::program_t *other)
{
    return one->size == other->size && memcmp(one->block, other->block, one->size) == 0;
}

void a_refusal_anywhere_in_codegen_ends_clean(test::context_t *context)
{
    built_program_t built = {};
    build_text(context->allocator, EVERY_PATH, &built);
    PYCO_REQUIRE(context, built.built);
    // Whole, it generates and runs alike, as every program does.
    PYCO_CHECK(context, runs_alike(context, EVERY_PATH, "every path"));
    const codegen::options_t options = {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t whole_list = {.allocator = context->allocator};
    bytecode::verified_program_t whole = {};
    PYCO_REQUIRE(context, codegen::generate(context->allocator, &built.ir, &built.registry, &whole_list, &whole, &message, options) == codegen::generated_t::generated);
    diagnostics::destroy(&whole_list);
    bool clean = true;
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
            printf("refusing allocation %llu of codegen's: generated %u, %s: %.*s\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(generated), reached ? "refused" : "whole", static_cast<int>(message.bytes.count),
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
    printf("pyco-codegen-tests: the refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    PYCO_CHECK(context, clean && refused >= 2 && refused < 100000);
    bytecode::destroy(&whole);
    core::destroy(&message.bytes);
    destroy(&built);
}
