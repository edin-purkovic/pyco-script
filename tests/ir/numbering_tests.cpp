// tests/ir/numbering_tests.cpp - 008/02's numbering (ir/numbering.cpp, plans/008-speed 02 N): each reason it takes a
// row away, and each to leave it, counted with the pass and without it.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

void numbering_keeps_the_first_row(test::context_t *context)
{
    // S1 to S3, M1 to M5. `own` has an array that nothing else ever holds, `c`, and a struct, `s`; `lent` an array and
    // an element of it that its caller lent.
    const pass_shape_t SHAPES[] = {
        {"an element read twice", "own", "    return c[i].x * c[i].y + j + s.x", ir::opcode_t::element_reference, 1, 2},
        {"an element read and then written in an array of the function's own", "own", "    c[i].x = c[i].x + j + s.x\n    return c[0].x", ir::opcode_t::element_reference, 2, 3},
        {"the same in an array that was copied", "own", "    d := c\n    c[i].x = c[i].x + j + s.x\n    return d[0].x", ir::opcode_t::element_reference, 3, 3},
        {"the same in an array that a slice was taken of", "own", "    d := c[0 ..< 2]\n    c[i].x = c[i].x + j + s.x\n    return d[1].x", ir::opcode_t::element_reference, 3, 3},
        {"the same in an array that is a slice of what it was", "own", "    c = c[0 ..< 3]\n    c[i].x = c[i].x + j + s.x\n    return c[0].x", ir::opcode_t::element_reference, 3, 3},
        {"the same in an array that a caller lent", "lent", "    all[i].x = all[i].x + j\n    return at.x", ir::opcode_t::element_reference, 2, 2},
        {"an element read, another written, and the first read again", "own", "    first := c[i].x\n    c[j].x = 3 + s.x\n    return first * 10 + c[i].y", ir::opcode_t::element_reference, 2, 3},
        {"the same in an array that a caller lent, whose storage may move", "lent", "    first := all[i].x\n    all[j].x = 3 + at.x\n    return first * 10 + all[i].y", ir::opcode_t::element_reference, 3, 3},
        {"an element written again after a copy of its array", "own", "    c[i].x = 5 + s.x\n    d := c\n    c[i].x = 6 + j\n    return d[0].x", ir::opcode_t::element_reference, 3, 3},
        {"an element written again after a span of its array", "own", "    c[i].x = 5 + s.x\n    n := many(c)\n    c[i].x = 6 + n\n    return j", ir::opcode_t::element_reference, 2, 2},
        {"an element written twice in an array that a copy took before", "own", "    d := c\n    c[i].x = 5 + s.x\n    c[i].y = 6 + j\n    return d[0].x", ir::opcode_t::element_reference, 2, 3},
        {"an element after the one arm that goes on", "own", "    n := 0\n    if i < j { n = c[i].x } else { return s.x }\n    return n + c[i].y", ir::opcode_t::element_reference, 1, 2},
        {"a field read again after another element's was written", "own", "    first := c[i].x\n    c[j].y = 5 + s.x\n    return first * 100 + c[i].x", ir::opcode_t::load, 2, 3},
        {"a field read again after what may be the same was written", "own", "    first := c[i].x\n    c[j].x = 5 + s.x\n    return first * 100 + c[i].x", ir::opcode_t::load, 3, 3},
        {"a stored field's next load", "own", "    s.x = i * 2\n    return s.x + s.x + j + c.length()", ir::opcode_t::load, 0, 2},
        {"a length asked again", "own", "    c[i].x = c.length()\n    return c.length() + j + s.x", ir::opcode_t::array_length, 1, 2},
        {"a length asked again after a push", "own", "    n := c.length()\n    c.push(s)\n    return n * 10 + c.length() + i + j", ir::opcode_t::array_length, 2, 2},
        {"a length in an element after a push in what may be the same", "own", "    n := c[i].items.length()\n    c[j].items.push(s.x)\n    return n * 10 + c[i].items.length()", ir::opcode_t::array_length, 2, 2},
        {"a product again where the first stands before it", "own", "    n := i * j\n    if i < j { return i * j + s.x }\n    return n + c.length()", ir::opcode_t::multiply, 1, 2},
        {"a product in both ways of a branch", "own", "    n := 0\n    if i < j { n = i * j } else { n = i * j + 1 }\n    return n + s.x + c.length()", ir::opcode_t::multiply, 2, 2},
        {"a product after the loop that made it", "own", "    n := 0\n    for k in 0 ..< 3 { n += i * j + k }\n    return n + i * j + s.x + c.length()", ir::opcode_t::multiply, 2, 2},
        {"a comparison again, which each branch makes for itself", "own", "    n := 0\n    if i < j { n = 1 }\n    if i < j { n += s.x }\n    return n + c.length()", ir::opcode_t::less, 3, 3},
        {"a sum the other way round", "own", "    return (i + j) * (j + i) + s.x + c.length()", ir::opcode_t::add, 3, 4},
        {"a difference the other way round", "own", "    return (i - j) * (j - i) + s.x + c.length()", ir::opcode_t::subtract, 2, 2},
        {"a quotient that may trap", "own", "    return s.x / i + s.y / j + s.x / i + c.length()", ir::opcode_t::divide, 2, 3},
        {"what a caller lent, after a call", "lent", "    first := at.x\n    return first + look(all[i]) + at.x + j", ir::opcode_t::load, 1, 2},
        {"what a caller lent, after a call that writes it", "lent", "    first := all[i].x\n    n := more(&mutable all[i])\n    return first + n + all[i].x + j", ir::opcode_t::load, 2, 2},
        {"an element that a caller lent, read again after a call", "lent", "    first := all[i].x\n    n := look(at)\n    return first + n + all[i].y + j", ir::opcode_t::element_reference, 1, 2},
        {"an element that a caller lent, written again after a call", "lent", "    all[i].x = j\n    n := look(at)\n    all[i].y = n\n    return n", ir::opcode_t::element_reference, 2, 2},
        {"an element of the function's own, written again after a call", "own", "    c[i].x = j\n    n := look(s)\n    c[i].y = n\n    return n", ir::opcode_t::element_reference, 1, 2},
        {"what is the function's own, after a call", "own", "    first := s.x\n    return first + look(c[i]) + s.x + j", ir::opcode_t::load, 1, 2},
        {"in the one way from a branch", "own", "    n := s.x\n    if i < j { return s.x + 1 }\n    return n + c.length()", ir::opcode_t::load, 1, 2},
        {"past the loop that read it", "own", "    n := 0\n    while {\n        n += s.x + i + 1\n        if n > 9 { break }\n    }\n    return n + s.x + j + c.length()", ir::opcode_t::load, 2, 2},
        {"past a join", "own", "    n := s.x\n    if i < j { n = n + 1 }\n    return n + s.x + c.length()", ir::opcode_t::load, 2, 2},
        {"in a loop after what stands before it", "own", "    n := s.x\n    for k in i ..< 3 { n += s.x + k }\n    return n + j + c.length()", ir::opcode_t::load, 2, 2},
    };
    const shaped_program_t program = {
        .head = "part :: struct { x int, y int, items []int }\n\nmade :: function(n int) part {\n    return part { .x = n, .y = n + 1, .items = [n] }\n}\n\nlook :: function(at part) int {\n    return at.x + at.items.length()\n}\n\nmore :: function(&mutable at part) int {\n    at.x += 1\n    return at.x\n}\n\nmany :: function(&all span[part]) int {\n    return all.length()\n}\n\nlent :: function(&mutable all []part, at part, i int, j int) int {\n",
        .middle = "\n}\n\nown :: function(i int, j int) int {\n    c := []part{}\n    for k in 0 ..< 3 { c.push(made(k)) }\n    s := made(4)\n",
        .end = "\n}\n\nmain :: function() (int, int, int, int) {\n    given := [made(1), made(2), made(3)]\n    return own(1, 2), own(1, 1), lent(&mutable given, given[0], 1, 2), lent(&mutable given, given[1], 1, 1)\n}\n",
        .own = "    return i + j + s.x + c.length()",
        .lent = "    return all.length() + at.x + i + j",
    };
    check_shapes(context, program, {SHAPES, PYCO_SCRIPT_COUNT_OF(SHAPES)}, ir::pass_t::numbering);
}

void numbering_leaves_the_registers_room(test::context_t *context)
{
    // M7, S7: `count` products, each summed as it is made, and then all of them again. Kept for that, they live at once
    // in the middle, so past the room that numbering leaves they are made again there.
    for (uint32_t count = 60; count <= 260; count += 100)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("kept :: function(seed int64) int64 {\n    total := seed\n"));
        for (uint32_t index = 0; index < 2 * count && written; index++)
        {
            written = core::append(&text, core::text("    total = wrapping_add(total * 3 % 1000003, wrapping_mul(seed, ")) && core::append_unsigned(&text, index % count + 3) && core::append(&text, core::text("))\n"));
        }
        written = written && core::append(&text, core::text("    return total\n}\n\nmain :: function() int64 {\n    return kept(1)\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        const uint32_t made = built.built && optimize_program(&built, ir::WITHOUT_INLINING) ? count_operations(&built, "kept", ir::opcode_t::wrapping_multiply) : UINT32_MAX;
        const bool room = count < 192;
        if (room ? made != count : made <= count || made > 2 * count)
        {
            printf("%u products and the same again: %u made\n", count, made);
        }
        PYCO_SCRIPT_CHECK(context, room ? made == count : made > count && made <= 2 * count);
        destroy(&built);
        core::destroy(&text);
    }
}

void a_pass_that_changes_nothing_is_passed_over(test::context_t *context)
{
    // `optimize` makes a function anew only where a pass changes it, so each kind of change is asked for: all of a
    // function that a rewrite can change, against the same passes with the function made anew after each.
    static const char *const PROGRAMS[] = {
        "main :: function() int {\n    if true { return 1 }\n    return 2\n}\n",
        "main :: function() int {\n    t := 3\n    while false { t += 1 }\n    return t\n}\n",
        "pick :: function(n int) int {\n    t := 0\n    if n > 2 { if n > 2 { t = 5 } } else { t = 5 }\n    return t\n}\n\nmain :: function() int { return pick(4) }\n",
        "same :: function(n int) int {\n    a := n\n    for i in 0 ..< n { a = a }\n    return a\n}\n\nmain :: function() int { return same(4) }\n",
        "twice :: function(n int) int {\n    return n * 3 + n * 3\n}\n\nmain :: function() int { return twice(4) }\n",
        "both :: function(&mutable all []int) int {\n    c := [1, 2, 3]\n    n := c[1]\n    c[1] = n + all[0]\n    return c[1]\n}\n\nmain :: function() int {\n    given := [4]\n    return both(&mutable given)\n}\n",
        "one :: struct { x int }\n\nread :: function(i int) int {\n    c := [one{ .x = 1 }, one{ .x = 2 }]\n    n := c[i].x\n    c[i].x = n + 1\n    return c[0].x\n}\n\nmain :: function() int { return read(1) }\n",
        "unread :: function(n int) int {\n    t := n + 1\n    u := t\n    for i in 0 ..< n { u = wrapping_add(u, i) }\n    _ = u\n    return 3\n}\n\nmain :: function() int { return unread(4) }\n",
        // A field that numbering knows, of a struct that promotion leaves: its test stays, since no round comes after
        // it.
        "at :: struct { x int }\n\nlook :: function(&a at) int { return a.x }\n\nknown :: function(i int) int {\n    s := at { .x = i }\n    s.x = 3\n    n := look(s)\n    if s.x > 2 { return n }\n    return 1\n}\n\nmain :: function() int { return known(1) }\n",
        // A test that promotion decides: the constants pass, when it comes again, finds the join's value and nothing
        // else.
        "flag :: struct { on bool, n int }\n\nkept :: function(n int) int {\n    t := flag{}\n    r := 5\n    if t.on { r = n }\n    return r\n}\n\nmain :: function() int { return kept(4) }\n",
        "two :: struct { x int, y int }\n\nkept :: function(n int) int {\n    t := two{}\n    if t.y > 0 { return 3 }\n    for i in 0 ..< n { t.x += i }\n    return t.x\n}\n\nmain :: function() int { return kept(4) }\n",
        // A conversion that can't fail: its branch is a jump as it is built, so only the region goes.
        "either :: function(&mutable s [2]int) int {\n    return checked_convert[int](s[0]) ?? s[1]\n}\n\nmain :: function() int {\n    s := [2]int{}\n    s[1] = 4\n    return either(&mutable s)\n}\n",
    };
    for (const char *text : PROGRAMS)
    {
        built_program_t passed = {};
        built_program_t anew = {};
        build_text(context->allocator, text, &passed);
        build_text(context->allocator, text, &anew);
        bool kept = passed.built && anew.built && optimize_program(&passed, ir::WITHOUT_INLINING);
        for (uint32_t pass = 0; pass < ir::PASS_COUNT && kept; pass++)
        {
            core::string_builder_t before = {.bytes = {.allocator = context->allocator}};
            core::string_builder_t after = {.bytes = {.allocator = context->allocator}};
            kept = ir_dump(&anew, &before) && run_pass_on(&anew, static_cast<ir::pass_t>(pass)) && ir_dump(&anew, &after);
            // One that promotion changed has the first three passes once more (008/02 S17).
            const bool promoted = kept && pass == static_cast<uint32_t>(ir::pass_t::promotion) && !core::equal(core::view(&before), core::view(&after));
            for (uint32_t again = 0; again < 3 && kept && promoted; again++)
            {
                kept = run_pass_on(&anew, static_cast<ir::pass_t>(again));
            }
            core::destroy(&before);
            core::destroy(&after);
        }
        core::string_builder_t first = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t second = {.bytes = {.allocator = context->allocator}};
        const bool alike = kept && ir_dump(&passed, &first) && ir_dump(&anew, &second) && core::equal(core::view(&first), core::view(&second));
        if (!alike)
        {
            printf("optimized:\n%.*s\neach pass's made anew:\n%.*s\n", static_cast<int>(first.bytes.count), first.bytes.data, static_cast<int>(second.bytes.count), second.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike);
        core::destroy(&first);
        core::destroy(&second);
        destroy(&passed);
        destroy(&anew);
    }
}
