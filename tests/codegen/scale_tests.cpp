// tests/codegen/scale_tests.cpp - long inputs for codegen (plans/003 07, V3): each program built at each size of
// test::grows_linearly's ladder, untimed, then generated, the whole of selection, allocation, emission and the check
// timed alone. Linear work takes about 8 times as long for 8 times the items, and a walk per item up to 64 times, so 24
// or more fails, on any machine and in any build, at the first size already past it. The shapes: a long straight run,
// an `else if` chain, a loop left by many `break`s, loops in sequence each hoisting a pool constant and carrying values
// live through all of them (R15's loop rule, R2's hoisting), the same with only their total carried, so that their
// hoisted constants' loads on the loops' edges are most of the work, and the same with more than 255 values live, which
// is E9909 at the first loop's header whatever the allocation, so its liveness stays linear too. Structs'
// (plans/005-data 01 R19, R22a): a struct temporary for each statement, which one frame slot serves; struct values all
// live at once, each a frame slot of its own; and fields written through a path of two in each statement, each a
// field target. Tables held whole (006/05 R16), their IR built, generated and verified, each timed. And the verifier's
// own (plans/003 08 R7): 250 values live through an `else if` chain, a frame at the registers' top over a block for
// each arm, generated untimed and `verify` timed alone.

#include "programs.h"

#include <stdio.h>
#include <time.h>

using namespace pyco_script;

using write_t = bool (*)(core::string_builder_t *out, uint32_t count);

static bool _number(core::string_builder_t *out, const char *before, uint32_t number, const char *after)
{
    return core::append(out, core::text(before)) && core::append_unsigned(out, number) && core::append(out, core::text(after));
}

// `count` statements, each reading the last: `x = x * 3 + k`, wrapping so it never traps.
static bool _write_straight(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("run :: function(seed int) int {\n    x := seed\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "    x = wrapping_add(wrapping_mul(x, 3), ", index % 1000, ")\n");
    }
    return written && core::append(out, core::text("    return x\n}\n")) && core::append_byte(out, '\0');
}

// `if n == 100000 { ... } else if n == 100001 { ... } ...`: `count` arms into one merge. Every case is past 16 bits, so
// every arm loads its constant and costs the same at every size: a branch's short immediate would make the small sizes
// cheaper per arm than the large.
static bool _write_else_ifs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("pick :: function(n int) int {\n    r := 0\n    if n == 100000 {\n        r = 1\n"));
    for (uint32_t arm = 1; arm < count && written; arm++)
    {
        written = _number(out, "    } else if n == ", 100000 + arm, " {\n") && _number(out, "        r = ", arm, "\n");
    }
    return written && core::append(out, core::text("    }\n    return r\n}\n")) && core::append_byte(out, '\0');
}

// One endless loop that `count` `break`s leave, each carrying a value out, each case past 16 bits as the chain's are.
static bool _write_breaks(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("leave :: function(start int) int {\n    n := start\n    found := 0\n    while {\n"));
    for (uint32_t exit = 0; exit < count && written; exit++)
    {
        written = _number(out, "        if n == ", 100000 + exit, " {\n") && _number(out, "            found = ", exit, "\n            break\n        }\n");
    }
    return written && core::append(out, core::text("        n = n - 1\n    }\n    return found\n}\n")) && core::append_byte(out, '\0');
}

// `live` int64 values made first and summed last, live through `count` loops in sequence, each adding a pool constant
// of its own (past 32 bits, so it is hoisted before its loop) to a total it carries.
static bool _write_loops(core::string_builder_t *out, uint32_t count, uint32_t live)
{
    bool written = core::append(out, core::text("loops :: function(seed int64) int64 {\n    total := seed\n"));
    for (uint32_t index = 0; index < live && written; index++)
    {
        written = _number(out, "    v", index, " := seed + ") && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    for (uint32_t loop = 0; loop < count && written; loop++)
    {
        written = core::append(out, core::text("    for _index in 0 ..< 2 {\n")) && _number(out, "        total = wrapping_add(total, 5000", 100000 + loop % 100000, ")\n    }\n");
    }
    for (uint32_t index = 0; index < live && written; index++)
    {
        written = _number(out, "    total += v", index, "\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

static bool _write_loops_live(core::string_builder_t *out, uint32_t count)
{
    return _write_loops(out, count, 200);
}

static bool _write_loops_carrying_one(core::string_builder_t *out, uint32_t count)
{
    return _write_loops(out, count, 0);
}

static bool _write_loops_past(core::string_builder_t *out, uint32_t count)
{
    return _write_loops(out, count, 256);
}

// 100 loops in sequence over `count` / 100 values, at least two, each of which passes every value round to the one
// before it: a pair at a time, the second one more than the first was.
static bool _write_loops_turning(core::string_builder_t *out, uint32_t count)
{
    const uint32_t values = count / 100 < 2 ? 2 : count / 100;
    bool written = core::append(out, core::text("turning :: function(seed int) int {\n"));
    for (uint32_t index = 0; index < values && written; index++)
    {
        written = _number(out, "    v", index, " := seed\n");
    }
    for (uint32_t loop = 0; loop < 100 && written; loop++)
    {
        written = core::append(out, core::text("    for _ in 0 ..< 2 {\n"));
        for (uint32_t index = 0; index + 1 < values && written; index += 2)
        {
            written = _number(out, "        v", index, ", v") && _number(out, "", index + 1, " = v") && _number(out, "", index + 1, ", wrapping_add(v") && _number(out, "", index, ", 1)\n");
        }
        written = written && core::append(out, core::text("    }\n"));
    }
    written = written && core::append(out, core::text("    total := 0\n"));
    for (uint32_t index = 0; index < values && written; index++)
    {
        written = _number(out, "    total = wrapping_add(total, v", index, ")\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` statements, each reading a field of a struct a call returns, a temporary that dies in its statement.
static bool _write_struct_temporaries(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n }\n}\n\ntemporaries :: function() int {\n    total := 0\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total += make(total).x\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` points made first and read last, all live at once.
static bool _write_structs_live(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("point :: struct { x int, y int }\n\nlive :: function() int {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "    p", index, " := point{}\n");
    }
    written = written && core::append(out, core::text("    total := 0\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "    total += p", index, ".y\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` statements each copying a point into a field of one of 64 outers' inner, a path of two and a field target.
static bool _write_field_paths(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("point :: struct { x int, y int }\ninner :: struct { z int, spot point }\nouter :: struct { w int, held inner }\n\npaths :: function() int {\n    p := point { .x = 1 }\n"));
    for (uint32_t index = 0; index < 64 && written; index++)
    {
        written = _number(out, "    o", index, " := outer{}\n");
    }
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "    o", index % 64, ".held.spot = p\n");
    }
    written = written && core::append(out, core::text("    total := 0\n"));
    for (uint32_t index = 0; index < 64 && written; index++)
    {
        written = _number(out, "    total += o", index, ".held.spot.x\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `pick(seed, n)`: 250 int64 values made first and summed last, live through an `else if` chain of `count` arms, so the
// frame is at the registers' top over a block for each arm (plans/003 08 R7).
static bool _write_else_ifs_live(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("pick :: function(seed int64, n int64) int64 {\n"));
    for (uint32_t index = 0; index < 250 && written; index++)
    {
        written = _number(out, "    v", index, " := seed + ") && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    r := seed\n    if n == 100000 {\n        r = 1\n"));
    for (uint32_t arm = 1; arm < count && written; arm++)
    {
        written = _number(out, "    } else if n == ", 100000 + arm, " {\n") && _number(out, "        r = ", arm, "\n");
    }
    written = written && core::append(out, core::text("    }\n    total := r\n"));
    for (uint32_t index = 0; index < 250 && written; index++)
    {
        written = _number(out, "    total += v", index, "\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` / 16 texts made first and read by the last of as many ways of one `match`, each way with a selection of its
// own: a slot let go of as each way begins, or where each way's own selection ends, would be as many rows as there are
// ways, for each text (07-8).
static bool _write_texts_read_on_one_way(core::string_builder_t *out, uint32_t count)
{
    const uint32_t each = count / 16;
    bool written = core::append(out, core::text("made :: function(n int) string { return \"{n}\" }\n\nways :: function(n int) int {\n"));
    for (uint32_t index = 0; index < each && written; index++)
    {
        written = _number(out, "    s", index, " := made(n)\n");
    }
    written = written && core::append(out, core::text("    total := 0\n    match n {\n"));
    for (uint32_t index = 0; index < each && written; index++)
    {
        written = _number(out, "        ", index, " => {\n            if total == 0 { total = made(n).length() }\n            total += made(n).length()\n        }\n");
    }
    written = written && core::append(out, core::text("        _ => {\n"));
    for (uint32_t index = 0; index < each && written; index++)
    {
        written = _number(out, "            total += s", index, ".length()\n");
    }
    return written && core::append(out, core::text("        }\n    }\n    return total + made(n).length()\n}\n\nmain :: function() int { return ways(3) }\n")) && core::append_byte(out, '\0');
}

// `count` texts, all live to the end, half of them made before and half after `count` / 2 statements that each call: a
// row that calls can tell of each value held (07-8).
static bool _write_calls_beside_texts(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("made :: function(n int) string { return \"{n}\" }\n\nbeside :: function(n int) int {\n    total := 0\n"));
    for (uint32_t index = 0; index < count / 2 && written; index++)
    {
        written = _number(out, "    s", index, " := made(n)\n");
    }
    for (uint32_t index = 0; index < count / 2 && written; index++)
    {
        written = core::append(out, core::text("    total += made(total).length()\n"));
    }
    for (uint32_t index = 0; index < count / 2 && written; index++)
    {
        written = _number(out, "    total += s", index, ".length()\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

struct _measured_t
{
    write_t write;
    codegen::generated_t expected;
    bool optimized;
};

// The program of `count` items built, untimed, then generated, timed; false when it did not build, or generating did
// not end as expected.
static bool _measure(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _measured_t *measured = static_cast<const _measured_t *>(user_data);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = measured->write(&text, count);
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text.bytes.data};
    if (kept)
    {
        build_program(context->allocator, &file, 1, false, &built);
        kept = built.built && built.ir.functions.count >= 1; // the struct temporaries' callee among them
        kept = kept && (!measured->optimized || optimize_program(&built));
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t list = {.allocator = context->allocator};
    bytecode::verified_program_t program = {};
    if (kept)
    {
        clock_t started = clock();
        codegen::generated_t generated = codegen::generate(context->allocator, &built.ir, &built.registry, &list, &program, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .unoptimized = plain_forms(&built)});
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        kept = generated == measured->expected;
        if (!kept)
        {
            printf("generating %u items: %u, %u expected: %.*s\n", count, static_cast<uint32_t>(generated), static_cast<uint32_t>(measured->expected), static_cast<int>(message.bytes.count), message.bytes.data);
        }
    }
    bytecode::destroy(&program);
    diagnostics::destroy(&list);
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

void generating_a_straight_run_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating a straight run"};
    _measured_t measured = {.write = _write_straight, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void generating_an_else_if_chain_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating an else if chain"};
    _measured_t measured = {.write = _write_else_ifs, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void generating_a_loop_of_breaks_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating a loop of breaks"};
    _measured_t measured = {.write = _write_breaks, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void generating_loops_with_values_live_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating loops with 200 values live"};
    _measured_t measured = {.write = _write_loops_live, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
}

void generating_loops_carrying_one_value_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating loops carrying one value"};
    _measured_t measured = {.write = _write_loops_carrying_one, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
}

void generating_loops_that_turn_many_values_scales_linearly(test::context_t *context)
{
    // plans/008-speed 01 L17: 100 loops whose rounds pass up to 160 values round, optimized: a value's register, and
    // whether a way back's moves may stand before its branch, asked of sets of registers and of no list of the values.
    const char *const names[1] = {"generating loops that turn many values"};
    _measured_t measured = {.write = _write_loops_turning, .expected = codegen::generated_t::generated, .optimized = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
}

void generating_loops_past_the_registers_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating loops with 256 values live"};
    _measured_t measured = {.write = _write_loops_past, .expected = codegen::generated_t::limited, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
}

// The program of `count` items built and generated, untimed, then verified, timed alone; false when it did not build,
// or was not generated at a frame of at least 250, or not accepted.
static bool _measure_verify(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _measured_t *measured = static_cast<const _measured_t *>(user_data);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = measured->write(&text, count);
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text.bytes.data};
    if (kept)
    {
        build_program(context->allocator, &file, 1, false, &built);
        kept = built.built && built.ir.functions.count == 1;
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t list = {.allocator = context->allocator};
    bytecode::verified_program_t program = {};
    codegen::generated_t generated = codegen::generated_t::refused;
    if (kept)
    {
        generated = codegen::generate(context->allocator, &built.ir, &built.registry, &list, &program, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0});
        kept = generated == codegen::generated_t::generated && bytecode::function(bytecode::program(&program), 0).frame_size >= 250;
        if (!kept)
        {
            printf("verifying %u items: generated %u, frame %u: %.*s\n", count, static_cast<uint32_t>(generated), generated == codegen::generated_t::generated ? bytecode::function(bytecode::program(&program), 0).frame_size : 0,
                   static_cast<int>(message.bytes.count), message.bytes.data);
        }
    }
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        clock_t started = clock();
        kept = bytecode::verify(context->allocator, bytecode::program(&program), &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("verifying %u items: %.*s at offset %u\n", count, static_cast<int>(rule.length), rule.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    diagnostics::destroy(&list);
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

void verifying_a_full_frame_over_many_blocks_scales_linearly(test::context_t *context)
{
    // R7: the dataflow's own bound, a frame at the registers' top over a block for each arm, `verify` alone timed.
    const char *const names[1] = {"verifying a full frame over many blocks"};
    _measured_t measured = {.write = _write_else_ifs_live, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_verify, &measured, 16000));
}

void generating_struct_temporaries_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating struct temporaries"};
    _measured_t measured = {.write = _write_struct_temporaries, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void generating_structs_live_at_once_scales_linearly(test::context_t *context)
{
    // Under E9917's 32,763.
    const char *const names[1] = {"generating structs live at once"};
    _measured_t measured = {.write = _write_structs_live, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
}

void slots_read_on_one_of_many_ways_scale_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating texts read on one of many ways"};
    _measured_t measured = {.write = _write_texts_read_on_one_way, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 16000));
    // The rows too: twice the ways beside twice the texts let go of twice as many, not four times.
    uint32_t releases[2] = {};
    for (uint32_t twice = 0; twice < 2; twice++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _write_texts_read_on_one_way(&text, twice == 0 ? 1024 : 2048));
        releases[twice] = opcodes_in(context, text.bytes.data, true, bytecode::opcode_t::release);
        core::destroy(&text.bytes);
    }
    if (releases[1] > releases[0] * 5 / 2 || releases[0] < 64 * 8)
    {
        printf("64 ways beside 64 texts: %u releases; 128 beside 128: %u\n", releases[0], releases[1]);
    }
    PYCO_SCRIPT_CHECK(context, releases[1] <= releases[0] * 5 / 2 && releases[0] >= 64 * 8);
}

void calls_beside_many_slots_scale_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating calls beside many texts"};
    _measured_t measured = {.write = _write_calls_beside_texts, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 32000));
}

void generating_field_paths_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"generating field paths"};
    _measured_t measured = {.write = _write_field_paths, .expected = codegen::generated_t::generated, .optimized = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

// `count` pairs of constants, each of two rows of 1,204 bytes that hold one int that is not zero: a fixed array and a
// struct that holds one, each array read by an index known only as the function runs, so held whole (006/05 R16).
static bool _write_tables(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("row :: struct {\n    cells [300]int,\n    n int,\n}\n\nworld :: struct {\n    tag int,\n    rows [2]row,\n}\n\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "TABLE_", index, " :: [row { .n = ") && _number(out, "", index + 1, " }, row { .n = 3 }]\n\n") && _number(out, "WORLD_", index, " :: world { .rows = [row { .n = 4 }, row { .n = ") && _number(out, "", index + 1, " }] }\n\n");
    }
    written = written && core::append(out, core::text("total_of :: function(at int) int {\n    total := 0\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _number(out, "    total = wrapping_add(total, TABLE_", index, "[at].n)\n") && _number(out, "    total = wrapping_add(total, WORLD_", index, ".rows[at].n)\n");
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// The program of `count` pairs of tables checked, untimed; then its IR built, its bytecode generated from it as it was
// built, and that verified, each timed; false when a step failed or a table is not held whole.
static bool _measure_tables(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    diagnostics::list_t list = {.allocator = context->allocator};
    bytecode::verified_program_t program = {};
    built_program_t built = {};
    bool kept = _write_tables(&text, count);
    const ir_file_t file = {"main.pyco", text.bytes.data};
    if (kept)
    {
        compile_program(context->allocator, context->allocator, &file, 1, false, &built);
        clock_t started = clock();
        kept = built.compiled && build_ir(&built) && built.ir._whole_bytes == uint64_t{count} * (2 * 1204 + 2 * 1204);
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        started = clock();
        kept = kept && codegen::generate(context->allocator, &built.ir, &built.registry, &list, &program, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}) == codegen::generated_t::generated;
        seconds[1] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        bytecode::rejection_t rejection = {};
        started = clock();
        kept = kept && bytecode::verify(context->allocator, bytecode::program(&program), &rejection) == bytecode::verified_t::accepted;
        seconds[2] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    }
    if (!kept)
    {
        printf("%u tables: %s, %llu bytes held whole: %.*s\n", count, built.compiled ? "compiled" : "not compiled", static_cast<unsigned long long>(built.ir._whole_bytes), static_cast<int>(message.bytes.count), message.bytes.data);
    }
    bytecode::destroy(&program);
    diagnostics::destroy(&list);
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

// Parts of no scalar, `count` fields of `[1000][0]int`, or, where `user_data` holds true, one of `count` thousand
// elements: the program checked, untimed; then its IR built, its optimized bytecode generated beside its plain form,
// which reads the constant where it stands, and that verified, each timed, the passes between them untimed.
static bool _measure_blanks(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    bool one = *static_cast<const bool *>(user_data);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    built_program_t built = {};
    bool kept = core::append(&text, core::text("holder :: struct {\n    n int = 4,\n"));
    for (uint32_t field = 0; field < (one ? 1 : count) && kept; field++)
    {
        kept = core::append(&text, core::text("    cells")) && core::append_unsigned(&text, field) && core::append(&text, core::text(" [")) && core::append_unsigned(&text, one ? 1000 * count : 1000) &&
               core::append(&text, core::text("][0]int,\n"));
    }
    kept = kept && core::append(&text, core::text("}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\nmain :: function() int {\n    return of(HELD)\n}\n")) && core::append_byte(&text, '\0');
    const ir_file_t file = {"main.pyco", text.bytes.data};
    if (kept)
    {
        compile_program(context->allocator, context->allocator, &file, 1, false, &built);
        clock_t started = clock();
        kept = built.compiled && build_ir(&built);
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        built.built = kept;
        kept = kept && optimize_program(&built, ir::WITHOUT_INLINING); // which would leave `of` nothing to read
        started = clock();
        kept = kept && generate_bytecode(context, &built, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated;
        seconds[1] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        kept = kept && bytecode::program(&program)->size > 1000 * count;
        bytecode::rejection_t rejection = {};
        started = clock();
        kept = kept && bytecode::verify(context->allocator, bytecode::program(&program), &rejection) == bytecode::verified_t::accepted;
        seconds[2] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    }
    if (!kept)
    {
        printf("%u parts of no scalar: %s, a block of %u bytes: %.*s\n", count, built.compiled ? "compiled" : "not compiled", bytecode::program(&program) != nullptr ? bytecode::program(&program)->size : 0,
               static_cast<int>(message.bytes.count), message.bytes.data);
    }
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

void constants_of_no_scalar_scale_linearly(test::context_t *context)
{
    // AQ654: the verifier's walk over a constant's bytes moved on by a field alone, so each element that holds none
    // read every byte before it again. Many parts, each within the inline bytes, and one of as many bytes, held whole.
    bool one[2] = {false, true};
    const char *const names[2][3] = {{"building fields of no scalar", "generating fields of no scalar", "verifying fields of no scalar"},
                                     {"building one field of no scalar", "generating one field of no scalar", "verifying one field of no scalar"}};
    for (uint32_t shape = 0; shape < 2; shape++)
    {
        PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names[shape], 3, _measure_blanks, one + shape, 1024));
    }
}

void tables_held_whole_scale_linearly(test::context_t *context)
{
    // 006/05 R16: what a program holds of its tables is judged, written and verified by its own bytes, once each, so
    // twice as many tables take twice the work, in the IR builder, in codegen and in the verifier.
    const char *const names[3] = {"building tables held whole", "generating tables held whole", "verifying tables held whole"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 3, _measure_tables, nullptr, 8192));
}
