// tests/codegen/allocation_tests.cpp - register allocation (plans/003 07 R2, R5, L10): what coalescing leaves of each
// shape's parallel moves, values live through loops kept in their registers whatever the layout puts after their last
// use (AQ1), constants hoisted before their loops, or loaded at their uses when hoisting would pass r254 (AQ4), and a
// hint's register past r127 taken only when it is free (AQ25).
// Every program runs alike on bytecode, at O0 and optimized; the counts pin what allocation leaves, never whether it is
// right.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

struct _shape_t
{
    const char *name;
    const char *text;
    uint32_t o0; // the moves left at O0
    uint32_t optimized;
};

// The moves each shape leaves. A cycle needs its moves and one through the temporary, values returned out of order a
// move each, and a value given a merge's parameter on one of its edges a move; everything else is coalesced. A loop's
// header value read after the loop dies at the latch's next value, which then takes its register (R15).
static const _shape_t SHAPES[] = {
    {"a for loop", "sum :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += index\n    }\n    return total\n}\n\nmain :: function() int {\n    return sum(10)\n}\n", 0, 0},
    {"a value carried unchanged", "keep :: function(limit int, kept int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += kept\n    }\n    return total + kept\n}\n\nmain :: function() int {\n    return keep(4, 3)\n}\n",
     0, 0},
    {"nested loops",
     "grid :: function(rows int, columns int) int {\n    total := 0\n    for row in 0 ..< rows {\n        for column in 0 ..< columns {\n            total += row * column\n        }\n    }\n    return total\n}\n\n"
     "main :: function() int {\n    return grid(4, 5)\n}\n",
     0, 0},
    {"a while with breaks",
     "find :: function(limit int) int {\n    count := 0\n    found := 0\n    while count < limit {\n        if count * count > 50 {\n            found = count\n            break\n        }\n        count++\n    }\n    return found + count\n}\n\n"
     "main :: function() int {\n    return find(100)\n}\n",
     1, 1}, // `found = count` on the break's edge; `count++` writes `count`'s register, live only into the exit (R15)
    {"a rotation of three",
     "rotate :: function(times int) (int, int, int) {\n    a := 1\n    b := 2\n    c := 3\n    for _index in 0 ..< times {\n        a, b, c = b, c, a\n    }\n    return a, b, c\n}\n\n"
     "main :: function() (int, int, int) {\n    return rotate(4)\n}\n",
     6, 6}, // the back edge's cycle of three through the temporary, and two of the results moved to r0 up
};

void coalescing_leaves_the_moves_a_shape_needs(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(SHAPES); index++)
    {
        const _shape_t &shape = SHAPES[index];
        uint32_t o0 = opcodes_in(context, shape.text, false, bytecode::opcode_t::move);
        uint32_t optimized = opcodes_in(context, shape.text, true, bytecode::opcode_t::move);
        if (o0 != shape.o0 || optimized != shape.optimized)
        {
            printf("%s: %u moves at O0 and %u optimized, %u and %u expected\n", shape.name, o0, optimized, shape.o0, shape.optimized);
        }
        PYCO_SCRIPT_CHECK(context, o0 == shape.o0 && optimized == shape.optimized && runs_alike(context, shape.text, shape.name));
    }
}

void values_live_through_loops_keep_their_registers(test::context_t *context)
{
    // AQ1: each value defined before a loop and used only after it lives over the whole loop, so no value of the loop
    // takes its register, wherever the layout puts the loop's blocks against its last use: loops left by `break` from
    // several depths, an exit laid out before the body, a loop in a loop's exit, and values made in the loop's body
    // pressing on the registers. The structural check (AQ3) and the run both hold each.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"through one loop",
         "through :: function(n int) int {\n    kept := n * 7\n    other := n * 3\n    total := 0\n    index := 0\n    while index < n {\n        a := index * 2\n        b := a + index\n        if b > 10 {\n            break\n        }\n"
         "        total += a + b\n        index++\n    }\n    return total + kept + other\n}\n\nmain :: function() int {\n    return through(9)\n}\n"},
        {"through nested loops left from inside",
         "nested :: function(n int) int {\n    kept := n * 11\n    total := 0\n    outer: for row in 0 ..< n {\n        for column in 0 ..< n {\n            if row * column > 12 {\n                break outer\n            }\n"
         "            if column > row {\n                continue outer\n            }\n            total += row - column\n        }\n    }\n    return total + kept\n}\n\nmain :: function() int {\n    return nested(6)\n}\n"},
        {"a loop in a loop's exit",
         "exits :: function(n int) int {\n    kept := n + 100\n    count := 0\n    while count < n {\n        count++\n        if count == 3 {\n            break\n        }\n    }\n    again := 0\n"
         "    while again < count {\n        again += 2\n    }\n    return kept + again\n}\n\nmain :: function() int {\n    return exits(8)\n}\n"},
        {"an endless loop left by returns",
         "spin :: function(n int) int {\n    kept := n * 5\n    step := 0\n    while {\n        step += 3\n        if step > n {\n            return kept + step\n        }\n        if step == 7 {\n            return kept\n        }\n    }\n}\n\n"
         "main :: function() int {\n    return spin(20) + spin(6)\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

// `hoist(seed)`: `count` int64 values live across a loop, each `seed + k`, and in the loop `constants` int64 constants
// past 32 bits, each used twice; the values are summed after the loop.
static bool _write_hoisting(core::string_builder_t *out, uint32_t count, uint32_t constants)
{
    bool written = core::append(out, core::text("hoist :: function(seed int64) int64 {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := seed + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    total := seed\n    for _index in 0 ..< 3 {\n"));
    for (uint32_t index = 0; index < constants && written; index++)
    {
        written = core::append(out, core::text("        total = total + 5000000")) && core::append_unsigned(out, 100 + index) && core::append(out, core::text(" - 5000000")) && core::append_unsigned(out, 100 + index) &&
                  core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    }\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("    total += v")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n\nmain :: function() int64 {\n    return hoist(1)\n}\n")) && core::append_byte(out, '\0');
}

// The `load_constant`s of `hoist` at O0, its program run alike.
static uint32_t _pool_loads(test::context_t *context, uint32_t count, uint32_t constants)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    uint32_t loads = _write_hoisting(&text, count, constants) ? opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant) : UINT32_MAX;
    if (loads != UINT32_MAX && !runs_alike(context, text.bytes.data, "hoisting"))
    {
        loads = UINT32_MAX;
    }
    core::destroy(&text.bytes);
    return loads;
}

void constants_are_hoisted_unless_that_passes_r254(test::context_t *context)
{
    // R2, AQ4: a pool constant used in a loop is loaded once, before the loop. With 10 values live across the loop, its
    // 12 constants, each used twice, are 12 loads. With 245, hoisting them all would pass r254 (245 values, `total`,
    // the index and 13 constants, the loop's 1 among them), so the function is allocated again with each loaded at its
    // use: 24 loads, and no E9909. At 254 even that passes r254.
    PYCO_SCRIPT_CHECK_EQUAL(context, _pool_loads(context, 10, 12), 12u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _pool_loads(context, 245, 12), 24u);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_hoisting(&text, 254, 12));
    PYCO_SCRIPT_CHECK(context, generates_as(context, text.bytes.data, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "254 live and constants"));
    core::destroy(&text.bytes);
}

// `pressed(seed)`: a loop of three iterations whose body reads a pool constant twice first, then makes `count` values
// from it, live at once and summed after the last, into what it carries round.
static bool _write_pressed(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("pressed :: function(seed int64) int64 {\n    total := seed\n    for _index in 0 ..< 3 {\n        a := wrapping_add(total, 5000000123)\n"
                                                "        b := wrapping_add(a, 5000000123)\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text("        t")) && core::append_unsigned(out, index) && core::append(out, core::text(" := b + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("        sum := t0\n"));
    for (uint32_t index = 1; index < count && written; index++)
    {
        written = core::append(out, core::text("        sum += t")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("        total = wrapping_add(b, sum % 7)\n    }\n    return total\n}\n\nmain :: function() int64 {\n    return pressed(1)\n}\n")) && core::append_byte(out, '\0');
}

void a_hoisted_constant_lives_to_its_loops_end(test::context_t *context)
{
    // R15: a hoisted constant is loaded only on the edges entering its loop, so it lives to the loop's end, as a
    // parameter of the header that its back edges pass to itself, and never frees its register after its last read.
    // With 250 values made after its reads, the body needs r0-r254: those values, `b`, the index, and the three
    // constants hoisted (the pool's, the index's 1 and the remainder's 7). One load, before the loop, and every
    // iteration reads the constant whole. With 251 the hoisted constants would pass r254, so each is loaded at its
    // reads, the pool constant twice. The check (AQ3) and the run hold both.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write_pressed(&text, 250));
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant), 1u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "250 values after a hoisted constant"));
    core::clear(&text.bytes);
    PYCO_SCRIPT_REQUIRE(context, _write_pressed(&text, 251));
    PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, text.bytes.data, false, bytecode::opcode_t::load_constant), 2u);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "251 values after the constant, loaded at its reads"));
    core::destroy(&text.bytes);
}

// `high(seed, d)`: `seed` and `d` in r0 and r1, 127 values in r2-r128 and `a` in r129, all but `d` live to the end;
// `d` read last by a branch, so r1 is free after it; then a value hinted to `a`'s register while `a` still holds it.
// Either a loop's header parameter starting from `a` (`conversion` false), or `a` converted for free to int64 (true),
// read by two values and dying at the second, so a register it shared with `a` would be freed under `a` and taken.
static bool _write_high_hint(core::string_builder_t *out, bool conversion)
{
    bool written = core::append(out, core::text("high :: function(seed int32, d int32) int64 {\n"));
    for (uint32_t index = 0; index < 127 && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := wrapping_add(seed, ")) && core::append_unsigned(out, index) && core::append(out, core::text(")\n"));
    }
    written = written && core::append(out, core::text("    a := wrapping_mul(seed, 5)\n    if d == 12345 {\n        return 0\n    }\n"));
    written = written && core::append(out, conversion ? core::text("    p := int64(a)\n    q := p * 3\n    w := p * 5\n    total := q + w + int64(a)\n")
                                                      : core::text("    p := a\n    while p < seed + 40 {\n        p = wrapping_add(p, 3)\n    }\n    total := int64(p) + int64(a)\n"));
    for (uint32_t index = 0; index < 127 && written; index++)
    {
        written = core::append(out, core::text("    total += int64(v")) && core::append_unsigned(out, index) && core::append(out, core::text(")\n"));
    }
    return written && core::append(out, core::text("    return total + int64(seed)\n}\n\nmain :: function() int64 {\n    return high(7, 2)\n}\n")) && core::append_byte(out, '\0');
}

void a_hint_past_r127_is_taken_only_when_free(test::context_t *context)
{
    // L10, R5, AQ25: a hint's register past r127 is free only when its own bit says so. With 130 values live and r1
    // free, a loop's header parameter hinted to `a`'s r129, and a free conversion's result hinted to it, each while `a`
    // holds it, take another register. Were r129 read as r1, the parameter would take r129 beside `a` and its loop
    // write it, and the conversion's result would free r129 under `a` when it dies, for the next value to take: either
    // way `a` is lost, which the check (AQ3) and the run both see, with or without asserts.
    for (uint32_t conversion = 0; conversion < 2; conversion++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _write_high_hint(&text, conversion == 1));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, conversion == 1 ? "a free conversion hinted past r127" : "a loop's parameter hinted past r127"));
        core::destroy(&text.bytes);
    }
}

void a_dying_string_is_moved_and_a_living_one_copied(test::context_t *context)
{
    // plans/005-data 05 R2, R19: a by-value string argument is the caller's temporary, filled by a copy; where the
    // argument's own slot is read by nothing after the call, the copy is a move, its count unchanged, and where it is
    // read after, a copy. Each runs alike on bytecode.
    const char *dies = "echo :: function(text string) int {\n    return text.length()\n}\n\nmain :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    return echo(word)\n}\n";
    const char *lives = "echo :: function(text string) int {\n    return text.length()\n}\n\nmain :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    return echo(word) + word.length()\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, dies, "a string dying at its call") && runs_alike(context, lives, "a string read after its call"));
    PYCO_SCRIPT_CHECK(context, opcodes_in(context, dies, false, bytecode::opcode_t::move_record) == 1 && opcodes_in(context, dies, false, bytecode::opcode_t::copy) == 0);
    PYCO_SCRIPT_CHECK(context, opcodes_in(context, lives, false, bytecode::opcode_t::move_record) == 0 && opcodes_in(context, lives, false, bytecode::opcode_t::copy) == 1);
}
