// tests/ir/forwarding_tests.cpp - 008/02's forwarding (ir/forwarding.cpp, plans/008-speed 02 F): each reason it takes a
// copy out, and each to leave it, counted with the pass and without it.

#include "programs.h"

using namespace pyco_script;

void forwarding_takes_copies_out(test::context_t *context)
{
    // S4, S9, S12, S13, M1 to M3, M6. `own` has an array `c` and two structs `s` and `q` of its own; `lent` an array
    // and a struct that its caller lent.
    const pass_shape_t SHAPES[] = {
        {"a vector added to where it stands", "own", "    c[i].at += c[i].at * 2.0\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 3},
        {"a vector of one element added to another's", "own", "    c[i].at = c[j].at + s.at\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 1, 2},
        {"a string put together where it stood", "own", "    s.tag = s.tag + q.tag\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"a part of an array put where the array stood", "own", "    s.marks = s.marks[0 ..< 2]\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"a value read once more after its place was written", "own", "    first := s.inner\n    s.inner = q.inner\n    q.inner = first\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 3, 3},
        {"a value read before its place is written", "own", "    first := s.inner\n    n := look(first, 1)\n    s.inner = q.inner\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + n", ir::opcode_t::copy, 1, 2},
        {"a value read on both sides of a write", "own", "    first := s.inner\n    n := look(first, 1)\n    s.inner = q.inner\n    n += look(first, 2)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + n", ir::opcode_t::copy, 2, 2},
        {"a struct made of the one it is put over", "own", "    s.inner = spot { .u = s.inner.v, .v = s.inner.u }\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 1, 1},
        {"a struct made of another", "own", "    s.inner = spot { .u = q.inner.v, .v = q.inner.u }\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"a call's struct put in a field", "own", "    s.inner = turned(q.inner)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 1, 1},
        {"a call's struct in a variable of the function's", "own", "    r := turned(s.inner)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + r.u", ir::opcode_t::copy, 0, 0},
        {"a value lent by a call that writes its place", "own", "    first := s.inner\n    n := set(&mutable s.inner, 9) + look(first, 1)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + n", ir::opcode_t::copy, 1, 1},
        {"an element taken out, and its array grown before it is read", "own", "    first := c[i].inner\n    n := grow(&mutable c)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + look(first, n)", ir::opcode_t::copy, 1, 2},
        {"an element taken out and put in what may be its own place", "own", "    first := c[i].inner\n    c[j].inner = first\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 2, 3},
        {"an array's element put in a field", "own", "    s.pair[0] = q.pair[1]\n    s.inner = s.pair[0]\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"a value kept for past its block", "own", "    first := s.inner\n    if i < j { s.inner = q.inner }\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + first.u", ir::opcode_t::copy, 2, 2},
        {"a value made in two ways", "own", "    s.inner = if i < j then q.inner else spot { .u = i, .v = j }\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 2, 3},
        {"a value taken out and never read", "own", "    first := s.inner\n    _ = first\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"a place put over itself", "own", "    s.inner = s.inner\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"what a caller lent, read past a call that isn't lent it", "lent", "    first := p.inner\n    n := look(turned(all[i].inner), 1)\n    return look(first, n) + j", ir::opcode_t::copy, 0, 2},
        {"what a caller lent, read past a call that writes it", "lent", "    first := p.inner\n    n := set(&mutable p.inner, i)\n    return look(first, n) + j + all.length()", ir::opcode_t::copy, 1, 1},
        {"a caller's field, not written before a call that comes first", "lent", "    first := spot { .u = i, .v = j }\n    n := look(all[i].inner, 1)\n    p.inner = first\n    return look(p.inner, n)", ir::opcode_t::copy, 1, 2},
        {"a caller's field made in parts where nothing may trap", "lent", "    n := i & 7\n    p.inner = spot { .u = n, .v = n }\n    return look(p.inner, n) + j + all.length()", ir::opcode_t::copy, 0, 1},
        {"a caller's field made in parts where one may trap", "lent", "    p.inner = spot { .u = i, .v = i / j }\n    return look(p.inner, 0) + all.length()", ir::opcode_t::copy, 1, 1},
        {"a caller's vector added to", "lent", "    p.at += all[i].at * 2.0\n    return int(p.at.x) + j", ir::opcode_t::copy, 0, 1},
        {"an element put in a variable's place", "own", "    s = c[i]\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 0, 1},
        {"an element that a caller's variable is put over", "lent", "    p = all[i]\n    p.inner.u = 7\n    return all[i].inner.u + p.inner.u + j", ir::opcode_t::copy, 0, 1},
        {"a value changed after it was taken out", "own", "    first := s.inner\n    first.u = i\n    n := look(first, 1)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + n", ir::opcode_t::copy, 1, 1},
        {"a value read once more after it was put away", "own", "    first := spot { .u = i, .v = j }\n    s.inner = first\n    s.inner.u = 7\n    n := look(first, 1)\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + n", ir::opcode_t::copy, 1, 1},
        {"a caller's string made before a call that comes first", "lent", "    first := all[i].tag + \"x\"\n    n := look(all[i].inner, 1)\n    p.tag = first\n    return n + p.tag.length() + j", ir::opcode_t::copy, 1, 3},
        {"a caller's string made after the call", "lent", "    n := look(all[i].inner, 1)\n    first := all[i].tag + \"x\"\n    p.tag = first\n    return n + p.tag.length() + j", ir::opcode_t::copy, 0, 3},
        {"a value that nothing reads, made by a row that may trap", "own", "    first := s.tag + q.tag\n    _ = first\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::string_join, 1, 1},
        {"a place put over the one beside it", "own", "    t := both { .a = s.inner, .b = q.inner }\n    s.inner.u = i\n    t.a = t.b\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x) + t.a.u + t.b.v", ir::opcode_t::copy, 3, 3},
        {"an element bound for writing, read past a call", "lent", "    total := 0\n    for &mutable x in all {\n        x.inner.u += 1\n        first := x.inner\n        n := look(p.inner, 1)\n        total += look(first, n)\n    }\n    return total + i + j", ir::opcode_t::copy, 1, 1},
        {"a part made before the whole that it goes into, which reads where that is put", "lent", "    marks := [i, j]\n    marks.push(p.inner.u)\n    p = cell { .tag = \"z\", .inner = p.inner, .marks = marks }\n    return look(p.inner, i) + all.length() + p.marks.length()", ir::opcode_t::copy, 3, 4},
        {"a part made before the whole that it goes into, which is made where it is put", "lent", "    marks := [i, j]\n    marks.push(p.inner.u)\n    p = cell { .tag = \"z\", .inner = spot { .u = j, .v = i }, .marks = marks }\n    return look(p.inner, i) + all.length() + p.marks.length()", ir::opcode_t::copy, 1, 4},
        {"a part made after the whole that it goes into began", "own", "    s = cell { .at = q.at, .tag = q.tag, .inner = q.inner, .marks = [i, j] }\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 3, 5},
        {"an array turned round and put where it stood", "own", "    s.marks = s.marks.reversed()\n    return s.inner.u * 1000 + s.inner.v * 100 + q.inner.u * 10 + q.inner.v + c[i].inner.u + c[j].inner.v + s.marks.length() + q.tag.length() + int(s.at.x) + int(c[i].at.x)", ir::opcode_t::copy, 1, 1},
    };
    const shaped_program_t program = {
        .head = "spot :: struct { u int, v int }\n\nboth :: struct { a spot, b spot }\n\ncell :: struct { at vec3, tag string, inner spot, marks []int, pair [2]spot }\n\nmade :: function(n int) cell {\n    return cell { .at = vec3(float(n), 1.0, 2.0), .tag = \"t{n}\", .inner = spot { .u = n, .v = n + 1 }, .marks = [n, n + 1, n + 2] }\n}\n\nlook :: function(one spot, more int) int {\n    return one.u * 10 + one.v + more\n}\n\nturned :: function(one spot) spot {\n    return spot { .u = one.v, .v = one.u }\n}\n\ngrow :: function(&mutable all []cell) int {\n    all.push(all[0])\n    return all.length()\n}\n\nset :: function(&mutable one spot, n int) int {\n    one.u = n\n    return n\n}\n\nlent :: function(&mutable all []cell, &mutable p cell, i int, j int) int {\n",
        .middle = "\n}\n\nown :: function(i int, j int) int {\n    c := []cell{}\n    for k in 0 ..< 3 { c.push(made(k)) }\n    s := made(4)\n    q := made(5)\n",
        .end = "\n}\n\nmain :: function() (int, int, int, int) {\n    given := [made(1), made(2), made(3)]\n    one := made(6)\n    return own(1, 2), own(1, 1), lent(&mutable given, &mutable one, 1, 2), lent(&mutable given, &mutable one, 1, 1)\n}\n",
        .own = "    return i + j + s.inner.u + q.inner.v + c.length()",
        .lent = "    return all.length() + p.inner.u + i + j",
    };
    check_shapes(context, program, {SHAPES, PYCO_SCRIPT_COUNT_OF(SHAPES)}, ir::pass_t::forwarding);
}

// How many rows that make a slot from nothing stand in the first block of `f`, or of a round of its loops.
static uint32_t _made_at_first(const built_program_t *built)
{
    uint32_t found = 0;
    for (uint32_t index = 0; index < built->ir.functions.count; index++)
    {
        const ir::function_t &function = built->ir.functions.data[index];
        for (uint32_t instruction = 0; instruction < function.instructions.count && core::equal(source::text(&built->registry, function.name), core::text("f")); instruction++)
        {
            const ir::instruction_t &row = function.instructions.data[instruction];
            const bool first = row.block == 0 || function.instructions.data[function.blocks.data[row.block].first_instruction].opcode == ir::opcode_t::step;
            found += first && (row.opcode == ir::opcode_t::zero || row.opcode == ir::opcode_t::copy_constant) ? 1 : 0;
        }
    }
    return found;
}

// What a row makes from nothing goes to the one way of a branch whose blocks touch it (plans/008-speed 03): each reason
// to move it and each to leave it, by how many such rows stand in a first block with the pass and without it.
void a_slot_is_made_on_the_way_that_needs_it(test::context_t *context)
{
    static const struct
    {
        const char *what;
        const char *body; // of `f`, given a number and an array, which returns a number
        uint32_t with;
        uint32_t without;
    } FORMS[] = {
        {"a string that one way reads", "    s := \"\"\n    if x < 0 {\n        s += \"y\"\n        return s.length()\n    }\n    return 7", 0, 1},
        {"a string of a loop's round that one way reads", "    n := 0\n    for i in 0 ..< 6 {\n        s := \"\"\n        if i % 3 == x {\n            s += \"yy\"\n            n = n * 10 + s.length()\n        }\n    }\n    return n", 0, 1},
        {"a constant that one way adds to", "    s := \"abc\"\n    if x > 0 {\n        s += \"y\"\n        return s.length()\n    }\n    return 7", 0, 1},
        {"a string read past an early return", "    s := \"\"\n    if x < 0 { return 1 }\n    s += \"y\"\n    if x > 1 { s += \"zz\" }\n    return s.length()", 0, 1},
        {"a string that both ways read", "    s := \"\"\n    if x < 0 { s += \"y\" } else { s += \"zz\" }\n    return 7", 1, 1},
        {"a string read on one way and past it", "    s := \"\"\n    if x < 0 { s += \"y\" }\n    return s.length()", 1, 1},
        {"a string for a loop on one way", "    s := \"\"\n    if x > 0 {\n        for _ in 0 ..< x { s += \"y\" }\n        return s.length()\n    }\n    return 7", 1, 2}, // `"y"` stands in the round
        {"a string that grows on a way of a loop's body", "    s := \"\"\n    for i in 0 ..< 5 { if i > x { s += \"y\" } }\n    return s.length()", 1, 1},
        {"a string that grows on a way of a loop's body, and is read there", "    n := 0\n    s := \"\"\n    for i in 0 ..< 5 {\n        if i > x {\n            s += \"y\"\n            n = n * 10 + s.length()\n        }\n    }\n    return n", 1, 1},
        {"a string that a loop's next round reads before it is made again", "    n := 0\n    s := \"a\"\n    for i in 0 ..< 4 {\n        n = n * 10 + s.length()\n        s = \"\"\n        if i == x { s += \"yy\" }\n    }\n    return n", 2, 2},
        {"a string read before it is made again for one way", "    s := \"ab\"\n    n := s.length()\n    s = \"\"\n    if x < 0 {\n        s += \"y\"\n        return n * 10 + s.length()\n    }\n    return n", 1, 2},
        {"a string that a loop on one way grows and reads", "    n := 0\n    s := \"\"\n    if x > 0 {\n        for _ in 0 ..< x {\n            s += \"y\"\n            n += s.length()\n        }\n    }\n    return n", 1, 2},
        {"a string that a way of a way reads", "    s := \"\"\n    if x > 0 {\n        if x > 1 {\n            s += \"y\"\n            return s.length()\n        }\n        return 2\n    }\n    return 7", 0, 1},
        {"a string that one case reads", "    s := \"\"\n    match x {\n        1 => { return 1 }\n        2 => {\n            s += \"y\"\n            return s.length() + 8\n        }\n        _ => { return 3 }\n    }", 0, 1},
        {"a string that two cases read", "    s := \"\"\n    match x {\n        1 => {\n            s += \"yy\"\n            return s.length()\n        }\n        2 => {\n            s += \"y\"\n            return s.length() + 8\n        }\n        _ => { return 3 }\n    }", 1, 1},
        {"a string made again on the way that reads it", "    s := \"\"\n    if x < 1 {\n        s += \"y\"\n        n := s.length()\n        s = \"\"\n        s += \"zz\"\n        return n * 10 + s.length()\n    }\n    return 7", 0, 1},
        {"an array whose elements one way changes", "    c := []int{}\n    if x > 0 {\n        c.push(x)\n        c.push(5)\n        for &mutable e in c { e += 1 }\n        return c[0] * 10 + c[1]\n    }\n    return 7", 0, 1},
        {"a struct that one way fills", "    p := cell{}\n    if x < 1 {\n        p.tag += \"y\"\n        p.marks.push(3)\n        return p.tag.length() * 10 + p.marks.length()\n    }\n    return given.length()", 0, 1},
        {"an array that a call on one way is lent", "    c := []int{}\n    if x > 0 {\n        n := fill(&mutable c, x)\n        return n * 10 + c.length()\n    }\n    return 7", 0, 1},
    };
    for (uint32_t form = 0; form < PYCO_SCRIPT_COUNT_OF(FORMS); form++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const bool written = core::append(&text, core::text("cell :: struct { tag string, marks []int }\n\nfill :: function(&mutable into []int, n int) int {\n    for i in 0 ..< n { into.push(i) }\n    return n\n}\n\nf :: function(x int, &given []int) int {\n")) &&
                             core::append(&text, core::text(FORMS[form].body)) &&
                             core::append(&text, core::text("\n}\n\nmain :: function() (int, int, int, int) {\n    given := [1, 2]\n    return f(-1, given), f(0, given), f(1, given), f(2, given)\n}\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        for (uint32_t without = 0; without < 2; without++)
        {
            built_program_t built = {};
            build_text(context->allocator, text.bytes.data, &built);
            const uint32_t found = built.built && optimize_program(&built, without << static_cast<uint32_t>(ir::pass_t::forwarding) | ir::WITHOUT_INLINING) ? _made_at_first(&built) : UINT32_MAX;
            const uint32_t expected = without == 0 ? FORMS[form].with : FORMS[form].without;
            if (found != expected)
            {
                printf("%s, %s the pass: %u rows in a first block, not %u\n", FORMS[form].what, without == 0 ? "with" : "without", found, expected);
            }
            PYCO_SCRIPT_CHECK_EQUAL(context, found, expected);
            destroy(&built);
        }
        built_program_t built = {};
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        build_text(context->allocator, text.bytes.data, &built);
        const bool alike = built.built && optimizes_alike(context, &built, {.recursion_limit = 64, .step_budget = 10000}, &difference);
        if (!alike)
        {
            printf("%s: %.*s\n", FORMS[form].what, static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike);
        core::destroy(&difference);
        destroy(&built);
        core::destroy(&text);
    }
}

void a_struct_is_read_where_its_array_stands(test::context_t *context)
{
    // `own` has an array, one in a struct, structs with one each and a fixed one; `lent` two that its caller lent. In
    // `top` each array and enum of `mid` has another of its type at the same field of `mid`'s first one, which is where
    // a place moved into its copy's source twice would lie (AQ841).
    using ir::opcode_t;
    const pass_shape_t SHAPES[] = {
        {"a struct read", "own", "    p := all[i]\n    return p.x * 10 + p.y", opcode_t::element_reference, 1, 0},
        {"a struct read, and none copied", "own", "    p := all[i]\n    return p.x * 10 + p.y", opcode_t::array_load_record, 0, 1},
        {"one with a string", "own", "    p := named[i]\n    return p.name.length() + p.n", opcode_t::array_load_record, 0, 1},
        {"two of one array", "own", "    p := all[i]\n    q := all[j]\n    return p.x * 10 + q.y", opcode_t::array_load_record, 0, 2},
        {"a fixed array's", "own", "    p := cells[i]\n    return p.x * 10 + p.y", opcode_t::fixed_load_record, 0, 1},
        {"one of an array in a struct", "own", "    p := h.all[i]\n    return p.x * 10 + p.y + h.n", opcode_t::array_load_record, 0, 1},
        {"one of an array in an array's struct", "own", "    p := holders[i].all[j]\n    return p.x * 10 + p.y", opcode_t::array_load_record, 0, 1},
        {"each round's of a loop by value", "own", "    total := 0\n    for p in all { total = total * 3 + p.x - p.y }\n    return total", opcode_t::array_load_record, 0, 1},
        {"each round's of a loop by value, lent beside its array, which is written", "own", "    total := 0\n    for p in all { total += put(p, &mutable all) + p.y }\n    return total", opcode_t::array_load_record, 0, 1},
        {"one of a call's array, read twice", "own", "    p := made(3, 7)[i]\n    return p.x * 10 + p.y", opcode_t::array_load_record, 0, 1},
        {"its array written after its last use", "own", "    p := all[i]\n    n := p.x * 10 + p.y\n    all[i] = spot { .x = n, .y = j }\n    return n + all[i].x", opcode_t::array_load_record, 0, 1},
        {"its array written before its last use", "own", "    p := all[i]\n    all[i] = spot { .x = 7, .y = j }\n    return p.x + all[i].x", opcode_t::array_load_record, 1, 1},
        {"another element written before its last use", "own", "    p := all[i]\n    all[j] = spot { .x = 7, .y = j }\n    return p.x + all[j].x", opcode_t::array_load_record, 1, 1},
        {"a field of the element written before its last use", "own", "    p := all[i]\n    all[i].x = 9\n    return p.x + all[i].x", opcode_t::array_load_record, 1, 1},
        {"its array grown before its last use", "own", "    p := all[i]\n    all.push(spot{})\n    return p.x + all.length()", opcode_t::array_load_record, 1, 1},
        {"another array grown before its last use", "own", "    p := all[i]\n    more.push(spot{})\n    return p.x + more.length()", opcode_t::array_load_record, 0, 1},
        {"an array that shares its storage grown before its last use", "own", "    twin := all\n    p := all[i]\n    twin.push(spot { .x = 5, .y = 5 })\n    twin[i].x = 8\n    return p.x + twin.length() + twin[i].x", opcode_t::array_load_record, 0, 1},
        {"a variable given two elements in turn", "own", "    p := all[i]\n    n := p.x\n    p = all[j]\n    return n * 10 + p.y", opcode_t::array_load_record, 2, 2},
        {"the copy written", "own", "    p := all[i]\n    p.x += 1\n    return p.x * 10 + all[i].x", opcode_t::array_load_record, 1, 1},
        {"the copy read past its block", "own", "    p := all[i]\n    if i < j { return p.x }\n    return p.y", opcode_t::array_load_record, 1, 1},
        {"one copied into a struct", "own", "    h.at = all[i]\n    return h.at.x * 10 + h.at.y", opcode_t::array_load_record, 1, 1},
        {"one put on another array", "own", "    more.push(all[i])\n    return more[more.length() - 1].x", opcode_t::array_load_record, 0, 2},
        {"one put on its own array", "own", "    all.push(all[i])\n    return all[all.length() - 1].x", opcode_t::array_load_record, 1, 2},
        {"one of an array in a copy, which one row reads last beside it", "own", "    one := top.mid\n    p := one.all[i]\n    return both(p, one.all)", opcode_t::array_load_record, 0, 1},
        {"one of a fixed array in a copy, which one row reads last beside it", "own", "    one := top.mid\n    p := one.cells[i]\n    return both(p, one.all) + one.cells[j].x", opcode_t::fixed_load_record, 0, 1},
        {"a payload of an enum in a copy, which one row reads last beside it", "own", "    one := top.mid\n    return match one.e {\n        .it(m) => both(m, one.all)\n    }", opcode_t::case_reference, 1, 0},
        {"one of a payload's array, which one row reads last beside it", "own", "    if held is .some(kept, n) {\n        p := kept[i]\n        return both(p, kept) + n\n    }\n    return 0", opcode_t::array_load_record, 0, 1},
        {"one of an array in a struct of an array, which is made anew before its last use", "own", "    q := holders[i]\n    p := q.all[j]\n    first := q.n\n    fresh := several(3)\n    total := p.x * 10 + p.y + first\n    holders = fresh\n    if total > 5 { return total * 100 + holders.length() }\n    return holders[0].n", opcode_t::array_load_record, 0, 2},
        {"one in a struct that another variable takes and writes before its last use", "own", "    q := lone(3)\n    p := q.all[i]\n    x := q\n    x.all[i].x = 7\n    return p.x * 100 + x.all[i].x", opcode_t::array_load_record, 0, 1},
        {"one in a struct that another variable takes and writes after its last use", "own", "    q := lone(3)\n    p := q.all[i]\n    n := p.x\n    x := q\n    x.all[i].x = 7\n    return n * 100 + x.all[i].x", opcode_t::array_load_record, 0, 1},
        {"a struct that another variable takes once what is read in it is done with, made there", "lent", "    q := lone(3)\n    p := q.all[i]\n    n := p.x\n    x := q\n    x.all[i].x = 7\n    return n * 100 + x.all[i].x", opcode_t::copy, 0, 1},
        {"one of an array in a struct of an array that another variable takes and writes", "own", "    q := several(3)\n    r := q[i]\n    p := r.all[j]\n    x := q\n    x[i].all[j].x = 7\n    return p.x * 100 + x[i].all[j].x", opcode_t::array_load_record, 0, 2},
        {"a payload of an enum that another variable takes and writes before its last use", "own", "    q := sole(5)\n    match q {\n        .it(m) => {\n            x := q\n            x = only.it(spot { .x = 1, .y = j })\n            return m.x * 100 + seen(x)\n        }\n    }", opcode_t::case_reference, 1, 0},
        {"one of a payload's array, its enum made anew before its last use", "own", "    if held is .some(kept, _) {\n        p := kept[i]\n        fresh := drawn(2)\n        total := p.x * 10 + p.y\n        held = fresh\n        return total * 100 + size(held)\n    }\n    return 0", opcode_t::array_load_record, 0, 1},
        {"one of a caller's array", "lent", "    p := all[i]\n    return p.x * 10 + p.y", opcode_t::array_load_record, 0, 1},
        {"one of a caller's array, past a call that isn't lent it", "lent", "    p := all[i]\n    n := sum(more)\n    return p.x * 10 + n", opcode_t::array_load_record, 0, 1},
        {"one of a caller's array, past a call that writes it", "lent", "    p := all[i]\n    n := grown(&mutable all, 3)\n    return p.x * 10 + n", opcode_t::array_load_record, 1, 1},
        {"one of a caller's array, lent beside it", "lent", "    p := all[i]\n    return both(p, all) + p.y", opcode_t::array_load_record, 0, 1},
        {"one of a caller's array, lent beside it to be written", "lent", "    p := all[i]\n    return put(p, &mutable all) + p.y", opcode_t::array_load_record, 1, 1},
    };
    const shaped_program_t program = {
        .head = "spot :: struct { x int, y int }\n\ntag :: struct { name string, n int }\n\nholder :: struct { all []spot, at spot, n int }\n\n"
                "one_of :: enum { some(kept []spot, n int), nothing }\n\nonly :: enum { it(at spot) }\n\nlow :: struct { n int, all []spot, e only, cells [4]spot }\n\nmid :: struct { low low, all []spot, e only, cells [4]spot }\n\nwhole :: struct { mid mid, n int }\n\n"
                "size :: function(&v one_of) int {\n    return match v {\n        .some(all, n) => sum(all) + n\n        .nothing => 0\n    }\n}\n\n"
                "several :: function(count int) []holder {\n    list := []holder{}\n    for index in 0 ..< count { list.push(holder { .all = made(2, 13), .at = spot{}, .n = index }) }\n    return list\n}\n\n"
                "lone :: function(count int) holder {\n    return holder { .all = made(count, 5), .at = spot{}, .n = count }\n}\n\n"
                "sole :: function(count int) only {\n    return only.it(spot { .x = count, .y = count * 2 })\n}\n\nseen :: function(&v only) int {\n    return match v {\n        .it(m) => m.x * 10 + m.y\n    }\n}\n\n"
                "drawn :: function(count int) one_of {\n    return if count > 0 then one_of.some(made(count, 9), count) else one_of.nothing\n}\n\n"
                "made :: function(count int, apart int) []spot {\n    list := []spot{}\n    for index in 0 ..< count { list.push(spot { .x = index * apart, .y = index + apart }) }\n    return list\n}\n\n"
                "sum :: function(&all []spot) int {\n    total := 0\n    for &one in all { total += one.x + one.y * 2 }\n    return total\n}\n\n"
                "grown :: function(&mutable all []spot, more int) int {\n    for index in 0 ..< more { all.push(spot { .x = index, .y = more }) }\n    all[0].x += 50\n    all[1].x += 50\n    return all.length()\n}\n\n"
                "both :: function(&one spot, &all []spot) int {\n    return one.x * 100 + sum(all)\n}\n\n"
                "put :: function(&one spot, &mutable all []spot) int {\n    all.push(one)\n    return one.x + grown(&mutable all, 2)\n}\n\n"
                "lent :: function(&mutable all []spot, &mutable more []spot, i int, j int) int {\n",
        .middle = "\n}\n\nown :: function(i int, j int) int {\n"
                  "    all := made(4, 3)\n    more := made(2, 5)\n    h := holder { .all = made(3, 7), .at = spot{}, .n = 2 }\n    holders := [h, holder { .all = made(3, 9), .at = spot{}, .n = 3 }]\n"
                  "    named := [tag { .name = \"ab{i}\", .n = 4 }, tag { .name = \"abc{j}\", .n = 5 }]\n    cells := [3]spot{}\n    cells[i] = spot { .x = i + 3, .y = j }\n"
                  "    held := drawn(3 - i)\n    under := low { .n = 1, .all = made(3, 11), .e = only.it(spot { .x = 70, .y = 1 }), .cells = [4]spot{} }\n"
                  "    top := whole { .mid = mid { .low = under, .all = made(4, 3), .e = only.it(spot { .x = 5, .y = 2 }), .cells = [4]spot{} }, .n = 4 }\n    top.mid.cells[i] = spot { .x = 8, .y = i }\n",
        .end = "\n}\n\nmain :: function() (int, int, int, int) {\n    given := made(4, 3)\n    beside := made(3, 2)\n"
               "    return own(0, 1), own(1, 0), lent(&mutable given, &mutable beside, 1, 0), lent(&mutable given, &mutable beside, 0, 1)\n}\n",
        .own = "    _ = all\n    _ = more\n    _ = h\n    _ = holders\n    _ = named\n    _ = cells\n    _ = held\n    _ = top\n    return i + j",
        .lent = "    return sum(all) + sum(more) + i + j",
    };
    check_shapes(context, program, {SHAPES, PYCO_SCRIPT_COUNT_OF(SHAPES)}, ir::pass_t::forwarding);
}
