// tests/ir/scale_tests.cpp - long inputs for the verifier (003-06-1's AM1): each program built once, then
// `ir::verify` alone timed at a size and at an eighth of it, as the semantic suite's long inputs are. Linear work takes
// about 8 times as long for 8 times the items, and a walk per item up to 64 times, so 24 or more fails, on any machine
// and in any build. Each shape is one an earlier dominator computation took quadratic time on.

#include "programs.h"

#include <stdio.h>
#include <time.h>

using namespace pyco;

using write_t = bool (*)(core::string_builder_t *out, uint32_t count);

// `if n == 0 { ... } else if n == 1 { ... } ...`: one merge of `count` predecessors under a chain of as many
// dominators. The chain is flat, so E9907 does not bound it.
static bool _write_else_ifs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("pick :: function(n int) int {\n    r := 0\n    if n == 0 {\n        r = 1\n"));
    for (uint32_t arm = 1; arm < count && written; arm++)
    {
        written = core::append(out, core::text("    } else if n == ")) && core::append_unsigned(out, arm) && core::append(out, core::text(" {\n        r = ")) && core::append_unsigned(out, arm) &&
                  core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("    }\n    return r\n}\n")) && core::append_byte(out, '\0');
}

// One endless loop that `count` `break`s leave: the loop's merge has as many predecessors, under the chain of the
// `if`s that hold them.
static bool _write_breaks(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("leave :: function(n int) int {\n    while {\n"));
    for (uint32_t exit = 0; exit < count && written; exit++)
    {
        written = core::append(out, core::text("        if n == ")) && core::append_unsigned(out, exit) && core::append(out, core::text(" {\n            break\n        }\n"));
    }
    return written && core::append(out, core::text("    }\n    return n\n}\n")) && core::append_byte(out, '\0');
}

// The program of `count` items built, then its one function verified, timed alone; false when it did not build.
static bool _verify_time(test::context_t *context, write_t write, uint32_t count, clock_t *ticks)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = write(&text, count);
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text.bytes.data};
    if (kept)
    {
        build_program(context->allocator, &file, 1, false, &built);
        kept = built.compiled && built.ir.functions.count == 1 && built.ir.functions.data[0].built;
    }
    if (kept)
    {
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        clock_t started = clock();
        kept = ir::verify(&built.ir, 0, &message);
        *ticks = clock() - started;
        core::destroy(&message.bytes);
    }
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

// `count` items' verification against an eighth as many's, which counts as 2 ms at least, so a fast build's small run
// is no noise. The ratio is printed for the stage to record.
static void _verify_scales_linearly(test::context_t *context, const char *name, write_t write, uint32_t count)
{
    clock_t small = 0;
    clock_t large = 0;
    PYCO_REQUIRE(context, _verify_time(context, write, count / 8, &small) && _verify_time(context, write, count, &large));
    const clock_t floor = CLOCKS_PER_SEC / 500;
    clock_t base = small > floor ? small : floor;
    printf("pyco-ir-tests: verifying %s grew %.1f times for 8 times the items (%.3f s)\n", name, static_cast<double>(large) / static_cast<double>(base), static_cast<double>(large) / CLOCKS_PER_SEC);
    if (large >= 24 * base)
    {
        printf("%s: %u items took %.3f s, and %u took %.3f s: not linear\n", name, count, static_cast<double>(large) / CLOCKS_PER_SEC, count / 8, static_cast<double>(small) / CLOCKS_PER_SEC);
        test::fail_at(context, __FILE__, __LINE__, name);
    }
}

void verifying_an_else_if_chain_scales_linearly(test::context_t *context)
{
    _verify_scales_linearly(context, "an else if chain", _write_else_ifs, 80000);
}

void verifying_a_loop_of_breaks_scales_linearly(test::context_t *context)
{
    _verify_scales_linearly(context, "a loop of breaks", _write_breaks, 80000);
}
