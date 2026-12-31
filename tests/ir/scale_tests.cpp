// tests/ir/scale_tests.cpp - long inputs for the verifier (003-06-1's AM1) and the passes (R7): each program built at
// each size of test::grows_linearly's ladder, then `ir::verify` alone, or each pass alone, timed, as the semantic
// suite's long inputs are, so no phase's time hides another's. Linear work takes about 8 times as long for 8 times the
// items, and a walk per item up to 64 times, so 24 or more fails, on any machine and in any build, at the first size
// already past it. The verifier's shapes are those an earlier dominator computation took quadratic time on; the passes'
// add a chain of `if`s each deciding the next, which folding by repeated rounds would take quadratic time on (R7).

#include "programs.h"

#include <stdio.h>
#include <time.h>

using namespace pyco_script;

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

// `x := 0`, then `if x == 0 { x = 1 }`, `if x == 1 { x = 2 }` and so on: each join's value is constant only once the
// branch before it is decided, which SCCP finds in one walk.
static bool _write_deciding_ifs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("decide :: function() int {\n    x := 0\n"));
    for (uint32_t step = 0; step < count && written; step++)
    {
        written = core::append(out, core::text("    if x == ")) && core::append_unsigned(out, step) && core::append(out, core::text(" {\n        x = ")) && core::append_unsigned(out, step + 1) &&
                  core::append(out, core::text("\n    }\n"));
    }
    return written && core::append(out, core::text("    return x\n}\n")) && core::append_byte(out, '\0');
}

// `count` elements of one array read, and one of another's fields written, in turn: each write is asked of what is
// known of every element before it (008/02 M9).
static bool _write_elements(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("point :: struct { x int, y int }\n\nread :: function(&mutable all []point, n int) int {\n    t := 0\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    t = wrapping_add(t, all[")) && core::append_unsigned(out, index) && core::append(out, core::text("].x)\n    all[n].y = t\n"));
    }
    return written && core::append(out, core::text("    return t\n}\n")) && core::append_byte(out, '\0');
}

// `count` variables of a struct, each a copy of the one before it, and one of its fields swapped with it by a third: a
// copy's source is where the copy before it stands, and each is asked of every write between (008/02 M9).
static bool _write_chain(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("spot :: struct { u int, v int }\n\npair :: struct { a spot, b spot }\n\nmoved :: function(&mutable first pair) int {\n    p0 := first\n"));
    for (uint32_t index = 1; index < count && written; index++)
    {
        const char *const parts[] = {"    p", " := p", "\n    k", " := p", ".a\n    p", ".a = p", ".b\n    p", ".b = k", "\n"};
        const uint32_t numbers[] = {index, index - 1, index, index, index, index, index, index};
        for (uint32_t part = 0; part < PYCO_SCRIPT_COUNT_OF(parts) && written; part++)
        {
            written = core::append(out, core::text(parts[part])) && (part == PYCO_SCRIPT_COUNT_OF(numbers) || core::append_unsigned(out, numbers[part]));
        }
    }
    return written && core::append(out, core::text("    first = p")) && core::append_unsigned(out, count - 1) && core::append(out, core::text("\n    return first.a.u\n}\n")) && core::append_byte(out, '\0');
}

// `count` products of a parameter, and then the same again: more than the registers hold would be kept (008/02 S7).
static bool _write_repeated(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("again :: function(n int64) int64 {\n    t := n\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    t = wrapping_add(t, wrapping_mul(n, ")) && core::append_unsigned(out, index % (count / 2) + 2) && core::append(out, core::text("))\n"));
    }
    return written && core::append(out, core::text("    return t\n}\n")) && core::append_byte(out, '\0');
}

// `count` structs, each counted in a loop of its own and read after all of them.
static bool _write_structs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("tally :: struct { count int64, sum int64 }\n\ncounted :: function(n int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        const char *const parts[] = {"    t", " := tally{}\n    for k in 0 ..< n { t", ".count = wrapping_add(t", ".count, k) }\n"};
        for (uint32_t part = 0; part < PYCO_SCRIPT_COUNT_OF(parts) && written; part++)
        {
            written = core::append(out, core::text(parts[part])) && (part + 1 == PYCO_SCRIPT_COUNT_OF(parts) || core::append_unsigned(out, index));
        }
    }
    written = written && core::append(out, core::text("    total := n\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total = wrapping_add(total, t")) && core::append_unsigned(out, index) && core::append(out, core::text(".count)\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// One struct, and `count` ways that meet, each with another value of its field.
static bool _write_struct_ways(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("tally :: struct { count int64, sum int64 }\n\nmet :: function(n int64) int64 {\n    t := tally{}\n    while t.sum < n {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("        if t.count < ")) && core::append_unsigned(out, index) && core::append(out, core::text(" { t.count = wrapping_add(t.count, n) }\n"));
    }
    return written && core::append(out, core::text("        t.sum += 1\n    }\n    return t.count\n}\n")) && core::append_byte(out, '\0');
}

// `count` strings made at a function's head, and each read on one way of a branch of its own further down: each is made
// where its way begins.
static bool _write_strings_for_ways(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("needed :: function(n int64) int64 {\n    total := n\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    s")) && core::append_unsigned(out, index) && core::append(out, core::text(" := \"\"\n"));
    }
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    if n == ")) && core::append_unsigned(out, index) && core::append(out, core::text(" {\n        s")) && core::append_unsigned(out, index) &&
                  core::append(out, core::text(" += \"y\"\n        total = wrapping_add(total, int64(s")) && core::append_unsigned(out, index) && core::append(out, core::text(".length()))\n    }\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` structs written before a place where more values live than a struct's field may stand beside, and read after
// it: each of them is asked of the rows between.
static bool _write_crowded_structs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("tally :: struct { count int64, sum int64 }\n\ncrowded :: function(n int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    t")) && core::append_unsigned(out, index) && core::append(out, core::text(" := tally { .count = n }\n"));
    }
    written = written && core::append(out, core::text("    total := n\n"));
    for (uint32_t index = 0; index < 400 && written; index++)
    {
        written = core::append(out, core::text(index < 200 ? "    v" : "    total = wrapping_add(total, v")) && core::append_unsigned(out, index % 200) && core::append(out, core::text(index < 200 ? " := wrapping_mul(n, " : ")\n")) &&
                  (index >= 200 || (core::append_unsigned(out, index + 3) && core::append(out, core::text(")\n"))));
    }
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total = wrapping_add(total, t")) && core::append_unsigned(out, index) && core::append(out, core::text(".count)\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n")) && core::append_byte(out, '\0');
}

// `count` struct locals, each returned under its own `if`: as many slots as returns, so a return checking every slot
// for an unwritten result is `count` times `count` (plans/005-data 01 R18).
static bool _write_returned_structs(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("point :: struct { x int }\n\nspread :: function(n int) point {\n"));
    for (uint32_t local = 0; local < count && written; local++)
    {
        written = core::append(out, core::text("    s")) && core::append_unsigned(out, local) && core::append(out, core::text(" := point {}\n    if n == ")) && core::append_unsigned(out, local) &&
                  core::append(out, core::text(" {\n        return s")) && core::append_unsigned(out, local) && core::append(out, core::text("\n    }\n"));
    }
    return written && core::append(out, core::text("    return point {}\n}\n")) && core::append_byte(out, '\0');
}

// `v`, 129 int64s (1,032 bytes, past CONSTANT_INLINE_BYTES), `w` of `count` `v` fields, and `w{}` in `main`: one
// struct constant whose `count` references each name `v{}`'s node (005/06 R36, AQ180 (d)).
static bool _write_wide_fields(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("v :: struct {"));
    for (uint32_t field = 0; field < 129 && written; field++)
    {
        written = core::append(out, core::text(field == 0 ? " a" : ", a")) && core::append_unsigned(out, field) && core::append(out, core::text(" int64 = 1"));
    }
    written = written && core::append(out, core::text(" }\n\nw :: struct {"));
    for (uint32_t field = 0; field < count && written; field++)
    {
        written = core::append(out, core::text(field == 0 ? " f" : ", f")) && core::append_unsigned(out, field) && core::append(out, core::text(" v"));
    }
    return written && core::append(out, core::text(" }\n\nmain :: function() int64 {\n    x := w{}\n    return x.f0.a0\n}\n")) && core::append_byte(out, '\0');
}

// A case's shape, and what it times: the verifier, each pass in R7's order, or the struct constants' check.
struct _measured_t
{
    write_t write;
    bool passes;
    bool constants = false;
};

// The program of `count` items built, then its one function verified, or put through each pass with the verifier after
// each, untimed, each timed alone; false when it did not build, a pass was refused, or the verifier failed.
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
        kept = built.compiled && built.ir.functions.count == 1 && built.ir.functions.data[0].built;
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    for (uint32_t pass = 0; pass < (measured->passes ? ir::PASS_COUNT : 1) && kept; pass++)
    {
        clock_t started = clock();
        kept = measured->passes ? ir::run_pass(&built.ir, 0, static_cast<ir::pass_t>(pass))
                                : (measured->constants ? ir::verify_program(&built.ir, &message) : ir::verify(&built.ir, 0, &message)) == ir::verified_t::held;
        seconds[pass] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        kept = kept && (!measured->passes || ir::verify(&built.ir, 0, &message) == ir::verified_t::held);
    }
    if (message.bytes.count > 0)
    {
        printf("the verifier: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

void verifying_an_else_if_chain_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"verifying an else if chain"};
    _measured_t measured = {.write = _write_else_ifs, .passes = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void verifying_a_constant_of_many_nodes_scales_linearly(test::context_t *context)
{
    // AQ180 (d): a field found by halving the fields' leaves, so a constant of n references over a struct of n fields
    // is held in n log n, where finding each from the first field was n squared.
    const char *const names[1] = {"verifying a constant of many wide fields"};
    // To 32,000 fields, where n squared outweighs the references' own work (005/06-2a-b: at 8,000, ZR5's scan from
    // the first field grew 15.1 times for 8 times the fields, under the bound).
    _measured_t measured = {.write = _write_wide_fields, .passes = false, .constants = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 32000));
}

void verifying_returned_structs_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"verifying struct locals each returned"};
    _measured_t measured = {.write = _write_returned_structs, .passes = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 32000));
}

void verifying_a_loop_of_breaks_scales_linearly(test::context_t *context)
{
    const char *const names[1] = {"verifying a loop of breaks"};
    _measured_t measured = {.write = _write_breaks, .passes = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure, &measured, 80000));
}

void optimizing_an_else_if_chain_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on an else if chain", "the control_flow pass on an else if chain", "the copies pass on an else if chain", "the numbering pass on an else if chain", "the forwarding pass on an else if chain", "the promotion pass on an else if chain", "the dead_code pass on an else if chain"};
    _measured_t measured = {.write = _write_else_ifs, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 80000));
}

void optimizing_a_loop_of_breaks_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on a loop of breaks", "the control_flow pass on a loop of breaks", "the copies pass on a loop of breaks", "the numbering pass on a loop of breaks", "the forwarding pass on a loop of breaks", "the promotion pass on a loop of breaks", "the dead_code pass on a loop of breaks"};
    _measured_t measured = {.write = _write_breaks, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 80000));
}

void optimizing_deciding_ifs_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on deciding ifs", "the control_flow pass on deciding ifs", "the copies pass on deciding ifs", "the numbering pass on deciding ifs", "the forwarding pass on deciding ifs", "the promotion pass on deciding ifs", "the dead_code pass on deciding ifs"};
    _measured_t measured = {.write = _write_deciding_ifs, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 80000));
}

void optimizing_many_elements_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on many elements", "the control_flow pass on many elements", "the copies pass on many elements", "the numbering pass on many elements", "the forwarding pass on many elements", "the promotion pass on many elements", "the dead_code pass on many elements"};
    _measured_t measured = {.write = _write_elements, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 40000));
}

void optimizing_a_chain_of_copies_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on a chain of copies", "the control_flow pass on a chain of copies", "the copies pass on a chain of copies", "the numbering pass on a chain of copies", "the forwarding pass on a chain of copies", "the promotion pass on a chain of copies", "the dead_code pass on a chain of copies"};
    _measured_t measured = {.write = _write_chain, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 40000));
}

void optimizing_what_is_repeated_far_away_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on what is repeated far away", "the control_flow pass on what is repeated far away", "the copies pass on what is repeated far away", "the numbering pass on what is repeated far away", "the forwarding pass on what is repeated far away", "the promotion pass on what is repeated far away", "the dead_code pass on what is repeated far away"};
    _measured_t measured = {.write = _write_repeated, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 80000));
}

void optimizing_structs_read_after_all_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on structs read after all", "the control_flow pass on structs read after all", "the copies pass on structs read after all", "the numbering pass on structs read after all", "the forwarding pass on structs read after all", "the promotion pass on structs read after all", "the dead_code pass on structs read after all"};
    _measured_t measured = {.write = _write_structs, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 20000));
}

void optimizing_a_struct_over_many_ways_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on a struct over many ways", "the control_flow pass on a struct over many ways", "the copies pass on a struct over many ways", "the numbering pass on a struct over many ways", "the forwarding pass on a struct over many ways", "the promotion pass on a struct over many ways", "the dead_code pass on a struct over many ways"};
    _measured_t measured = {.write = _write_struct_ways, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 40000));
}

void optimizing_strings_that_one_way_needs_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on strings that one way needs", "the control_flow pass on strings that one way needs", "the copies pass on strings that one way needs", "the numbering pass on strings that one way needs", "the forwarding pass on strings that one way needs", "the promotion pass on strings that one way needs", "the dead_code pass on strings that one way needs"};
    _measured_t measured = {.write = _write_strings_for_ways, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 40000));
}

void optimizing_structs_beside_many_values_scales_linearly(test::context_t *context)
{
    const char *const names[ir::PASS_COUNT] = {"the constants pass on structs beside many values", "the control_flow pass on structs beside many values", "the copies pass on structs beside many values", "the numbering pass on structs beside many values", "the forwarding pass on structs beside many values", "the promotion pass on structs beside many values", "the dead_code pass on structs beside many values"};
    _measured_t measured = {.write = _write_crowded_structs, .passes = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, ir::PASS_COUNT, _measure, &measured, 40000));
}

// `count` structs, each compared, and its optional with `none`, in a function of its own: the build asks each struct's
// equality mark at each `== none`, and every function's check at each `==` (AQ447).
static bool _write_compared_structs(core::string_builder_t *out, uint32_t count)
{
    bool written = true;
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("s")) && core::append_unsigned(out, index) && core::append(out, core::text(" :: struct { x int }\n\nf")) && core::append_unsigned(out, index) &&
                  core::append(out, core::text(" :: function(a s")) && core::append_unsigned(out, index) && core::append(out, core::text(", b s")) && core::append_unsigned(out, index) &&
                  core::append(out, core::text(", c ?s")) && core::append_unsigned(out, index) && core::append(out, core::text(") bool {\n    return a == b || c == none\n}\n\n"));
    }
    return written && core::append_byte(out, '\0');
}

// `count` maps, each of the one before, the last's text asked for: a text function a type, each writing its type's own
// text in the empty form (10), which its bound cuts from the twelfth level on, its key's name being long (AQ581).
static bool _write_nested_map_texts(core::string_builder_t *out, uint32_t count)
{
#define PYCO_SCRIPT_LONG_KEY "a_key_of_a_name_so_long_that_a_map_of_maps_a_dozen_deep_has_a_type_past_the_bytes_a_types_text_is_cut_at"
    bool written = core::append(out, core::text(PYCO_SCRIPT_LONG_KEY " :: distinct int\n\na0 :: [" PYCO_SCRIPT_LONG_KEY ": int]\n"));
    for (uint32_t index = 1; index < count && written; index++)
    {
        written = core::append(out, core::text("a")) && core::append_unsigned(out, index) && core::append(out, core::text(" :: [" PYCO_SCRIPT_LONG_KEY ": a")) && core::append_unsigned(out, index - 1) && core::append(out, core::text("]\n"));
    }
#undef PYCO_SCRIPT_LONG_KEY
    return written && core::append(out, core::text("\nmain :: function() int {\n    held := a")) && core::append_unsigned(out, count - 1) && core::append(out, core::text("{}\n    return \"{held}\".length()\n}\n")) &&
           core::append_byte(out, '\0');
}

// `count / 16` functions, each a text of an array of a result held twice a step, 16 steps: written whole, a type's
// name doubles at each step (AQ581).
static bool _write_doubled_result_texts(core::string_builder_t *out, uint32_t count)
{
    constexpr uint32_t STEPS = 16;
    bool written = core::append(out, core::text("wrong :: struct { n int }\n"));
    for (uint32_t chain = 0; chain < count / STEPS && written; chain++)
    {
        for (uint32_t step = 0; step < STEPS && written; step++)
        {
            written = core::append(out, core::text("r")) && core::append_unsigned(out, chain) && core::append_byte(out, '_') && core::append_unsigned(out, step) && core::append(out, core::text(" :: "));
            for (uint32_t side = 0; side < 2 && step > 0 && written; side++)
            {
                written = core::append(out, core::text(side == 0 ? "[]r" : " or []r")) && core::append_unsigned(out, chain) && core::append_byte(out, '_') && core::append_unsigned(out, step - 1);
            }
            written = written && core::append(out, core::text(step == 0 ? "int or wrong\n" : "\n"));
        }
        written = written && core::append(out, core::text("\nf")) && core::append_unsigned(out, chain) && core::append(out, core::text(" :: function() int {\n    held := []r")) && core::append_unsigned(out, chain) &&
                  core::append_byte(out, '_') && core::append_unsigned(out, STEPS - 1) && core::append(out, core::text("{}\n    return \"{held}\".length()\n}\n\n"));
    }
    return written && core::append_byte(out, '\0');
}

// A program to measure, and whether it must build into a function for each of its `count`.
struct _measured_program_t
{
    write_t write;
    bool function_each;
};

// The program checked, untimed; then built, timed, and verified, its tables and every function, timed: false when it
// did not build or the verifier failed.
static bool _measure_program(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _measured_program_t *measured = static_cast<const _measured_program_t *>(user_data);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = measured->write(&text, count);
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text.bytes.data};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    if (kept)
    {
        compile_program(context->allocator, context->allocator, &file, 1, false, &built);
        clock_t started = clock();
        kept = built.compiled && build_ir(&built) && (!measured->function_each || built.ir.functions.count == count);
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        started = clock();
        kept = kept && ir::verify_program(&built.ir, &message) == ir::verified_t::held;
        for (uint32_t function = 0; function < built.ir.functions.count && kept; function++)
        {
            kept = ir::verify(&built.ir, function, &message) == ir::verified_t::held;
        }
        seconds[1] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    }
    if (message.bytes.count > 0)
    {
        printf("the verifier: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    core::destroy(&message.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
    return kept;
}

void building_and_verifying_compared_structs_scales_linearly(test::context_t *context)
{
    // AQ447: each struct's equality mark made once a program, never once a function's check or a comparison's build.
    const char *const names[2] = {"building structs compared", "verifying every function of structs compared"};
    _measured_program_t measured = {.write = _write_compared_structs, .function_each = true};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 2, _measure_program, &measured, 16000));
}

void a_types_text_in_a_program_scales_linearly(test::context_t *context)
{
    // AQ581: the empty form's type is written to its bound, however long the type's own text is.
    const char *const nested[2] = {"building texts of maps nested", "verifying texts of maps nested"};
    _measured_program_t measured = {.write = _write_nested_map_texts, .function_each = false};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, nested, 2, _measure_program, &measured, 8000));
    const char *const doubled[2] = {"building texts of results held twice a step", "verifying texts of results held twice a step"};
    measured.write = _write_doubled_result_texts;
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, doubled, 2, _measure_program, &measured, 4096));
}
