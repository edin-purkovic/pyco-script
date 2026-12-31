// tests/ir/promotion_tests.cpp - 008/02's promotion (ir/promotion.cpp, plans/008-speed 02 P): each reason it has to
// keep a struct's fields as values, and each to leave them in memory, counted with the pass and without it; what a
// field is, bit for bit; the parameters it takes; and the registers it leaves.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

void a_small_structs_fields_are_values(test::context_t *context)
{
    // S6, S15, S17. `own` has its structs alone, `lent` one that its caller lent.
    using ir::opcode_t;
    const pass_shape_t SHAPES[] = {
        {"fields counted in a loop", "own", "    t := tally{}\n    for k in 0 ..< i {\n        t.count += 1\n        t.sum += k\n    }\n    return t.count * t.sum + j", opcode_t::load, 0, 4},
        {"fields counted in a loop, not stored", "own", "    t := tally{}\n    for k in 0 ..< i {\n        t.count += 1\n        t.sum += k\n    }\n    return t.count * t.sum + j", opcode_t::store, 0, 2},
        {"fields counted in a loop, not zeroed", "own", "    t := tally{}\n    for k in 0 ..< i {\n        t.count += 1\n        t.sum += k\n    }\n    return t.count * t.sum + j", opcode_t::zero, 0, 1},
        {"a struct constant's fields", "own", "    t := tally { .count = 3, .least = 9 }\n    if i < j { t.count = j }\n    return t.count * 100 + t.sum * 10 + t.least", opcode_t::copy_constant, 0, 1},
        {"a struct made of values", "own", "    t := tally { .count = i, .sum = j, .least = i, .most = j }\n    if i < j { t = tally { .count = j, .sum = i } }\n    return t.count * 10 + t.sum - t.least", opcode_t::store, 0, 6},
        {"a field that nothing reads", "own", "    t := tally{}\n    t.count = i\n    t.sum = j\n    return t.count", opcode_t::store, 0, 2},
        {"four fields that are read", "own", "    s := spread{}\n    if i < j { s = spread { .a = i, .b = j, .c = 3, .d = 4, .e = 5 } }\n    return s.a + s.b * 2 + s.c * 3 + s.d * 4", opcode_t::load, 0, 4},
        {"five that are", "own", "    s := spread{}\n    if i < j { s = spread { .a = i, .b = j, .c = 3, .d = 4, .e = 5 } }\n    return s.a + s.b * 2 + s.c * 3 + s.d * 4 + s.e * 5", opcode_t::load, 5, 5},
        {"a struct copied whole", "own", "    t := tally { .count = i }\n    if i < j { t.sum = j }\n    u := t\n    u.count += j\n    return t.count + t.sum * 10 + u.count * 100 + u.sum", opcode_t::copy, 1, 1},
        {"a struct lent to a call", "own", "    t := tally{}\n    for k in 0 ..< i { t.count += k }\n    return weight(t) + t.count", opcode_t::load, 2, 2},
        {"a struct lent to be written", "own", "    t := tally{}\n    for k in 0 ..< i { raise(&mutable t, k) }\n    return t.count", opcode_t::load, 1, 1},
        {"a struct compared whole", "own", "    t := tally{}\n    u := tally{}\n    for k in 0 ..< i { t.count += k }\n    if t == u { return 1 }\n    return t.count", opcode_t::load, 2, 2},
        {"structs in a struct", "own", "    b := both{}\n    for k in 0 ..< i {\n        b.one.count += k\n        b.two.sum += 1\n    }\n    return b.one.count * 10 + b.two.sum + j", opcode_t::load, 0, 4},
        {"a struct in a struct, written whole", "own", "    b := both{ .n = j }\n    for k in 0 ..< i {\n        b.one.count += k\n        if k == 2 { b.one = tally{} }\n    }\n    return b.one.count * 10 + b.n", opcode_t::load, 0, 3},
        {"a struct in a struct, made of a constant", "own", "    b := both{ .n = j }\n    for k in 0 ..< i {\n        b.two.sum += k\n        if k == 2 { b.two = tally { .count = 5, .sum = 7 } }\n    }\n    return b.two.sum * 10 + b.n", opcode_t::copy_constant, 0, 1},
        {"a field past a break", "own", "    t := tally{}\n    for k in 0 ..< 9 {\n        t.count += k\n        if t.count > i { break }\n        t.sum += j\n    }\n    return t.count * 100 + t.sum", opcode_t::load, 0, 4},
        {"a field past a continue", "own", "    t := tally{}\n    for k in 0 ..< 9 {\n        t.count += k\n        if t.count > i { continue }\n        t.sum += j\n    }\n    return t.count * 100 + t.sum", opcode_t::load, 0, 4},
        {"a field in a deferred block", "own", "    t := tally{}\n    for k in 0 ..< i {\n        defer { t.sum += t.count }\n        if k == j { continue }\n        t.count += k\n    }\n    return t.sum", opcode_t::load, 0, 4},
        {"a field whose value may trap", "own", "    t := tally { .count = 7 }\n    for k in 0 ..< i { t.count = t.count / (j - k) + t.count }\n    return t.count", opcode_t::load, 0, 2},
        {"an optional that a branch fills", "own", "    m := ?int{}\n    if i < j { m = i }\n    return m ?? 7", opcode_t::make_case_of, 0, 1},
        {"an optional in a struct", "own", "    h := held{}\n    if i < j { h.m = i }\n    return h.m ?? 7", opcode_t::make_case_of, 0, 1},
        {"an enum made of its one scalar", "own", "    e := state.idle\n    if i < j { e = state.many(i) }\n    if e is .many(_) { return 1 }\n    return 2", opcode_t::make_case_of, 1, 1},
        {"a fixed array's elements", "own", "    a := [2]int{}\n    for k in 0 ..< i {\n        a[0] += k\n        a[1] += 1\n    }\n    return a[0] * 10 + a[1] + j", opcode_t::fixed_load, 4, 4},
        {"a test of a field that is a constant", "own", "    t := tally{}\n    for k in 0 ..< i { t.count += k }\n    if t.sum > 0 { return t.count * j }\n    return i + t.count", opcode_t::multiply, 0, 1},
        {"a struct whose text nothing touches", "own", "    n := named{}\n    for k in 0 ..< i { n.n += k }\n    return n.n + j", opcode_t::load, 0, 2},
        {"a struct that a caller lent", "lent", "    for k in 0 ..< i { t.count += k }\n    return t.count + j", opcode_t::load, 2, 2},
    };
    const shaped_program_t program = {
        .head = "tally :: struct { count int, sum int, least int, most int }\n\nspread :: struct { a int, b int, c int, d int, e int }\n\nboth :: struct { one tally, two tally, n int }\n\nnamed :: struct { n int, name string }\n\nheld :: struct { n int, m ?int }\n\nstate :: enum { idle, many(count int) }\n\n"
                "weight :: function(&t tally) int { return t.count * 3 + t.sum }\n\nraise :: function(&mutable t tally, more int) { t.count += more }\n\n"
                "lent :: function(&mutable t tally, i int, j int) int {\n",
        .middle = "\n}\n\nown :: function(i int, j int) int {\n",
        .end = "\n}\n\nmain :: function() (int, int, int, int) {\n    given := tally { .count = 2, .sum = 3 }\n    return own(5, 9), own(2, 5), own(0, 0), lent(&mutable given, 3, 4)\n}\n",
        .own = "    return i + j",
        .lent = "    return t.count + i + j",
    };
    check_shapes(context, program, {SHAPES, PYCO_SCRIPT_COUNT_OF(SHAPES)}, ir::pass_t::promotion);
}

// The parameters of a function's blocks, its own left out.
static uint32_t _parameters(const built_program_t *built, const char *name)
{
    uint32_t found = 0;
    for (uint32_t index = 0; index < built->ir.functions.count; index++)
    {
        const ir::function_t &function = built->ir.functions.data[index];
        for (uint32_t block = 1; block < function.blocks.count && core::equal(source::text(&built->registry, function.name), core::text(name)); block++)
        {
            found += function.blocks.data[block].parameter_count;
        }
    }
    return found;
}

void a_field_has_a_parameter_where_ways_differ(test::context_t *context)
{
    // A field is passed on where the ways into a block bring it two values, and nowhere else. A loop that writes one
    // has two such blocks, its first and the one after it, which its test before the first round goes to as well.
    static const struct
    {
        const char *what;
        const char *body;
        uint32_t more; // parameters than without the pass
    } ROWS[] = {
        {"a field that no way changes", "    t := tally { .count = i }\n    for k in 0 ..< j { t.sum += k }\n    return t.count + t.sum", 2},
        {"a field that only a loop's inner loops could change", "    t := tally { .count = i }\n    for k in 0 ..< j {\n        for l in 0 ..< k { for m in 0 ..< l { t.sum += m } }\n    }\n    return t.count + t.sum", 6},
        {"a field that both ways of a branch give one value", "    t := tally{}\n    if i < j { t.count = i } else { t.count = i }\n    return t.count", 0},
        {"one that they give two", "    t := tally{}\n    if i < j { t.count = i } else { t.count = j }\n    return t.count", 1},
        {"one that they give two constants", "    t := tally{}\n    if i < j { t.count = 4 } else { t.count = 5 }\n    return t.count", 1},
        {"one that they give one constant", "    t := tally { .count = i }\n    if i < j { t.count = 4 } else { t = tally { .count = 4 } }\n    return t.count", 0},
        {"one that is written again before it is read", "    t := tally{}\n    if i < j { t.count = i } else { t.count = j }\n    t.count = 5\n    return t.count + i", 0},
        {"one that nothing reads after the loop", "    t := tally{}\n    for k in 0 ..< j {\n        t.count = k * i\n        if t.count > 9 { return k }\n    }\n    return 0", 0},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text("tally :: struct { count int, sum int }\n\nown :: function(i int, j int) int {\n")) && core::append(&text, core::text(ROWS[index].body)) &&
                                         core::append(&text, core::text("\n}\n\nmain :: function() (int, int) { return own(2, 6), own(6, 2) }\n")) && core::append_byte(&text, '\0'));
        uint32_t found[2] = {UINT32_MAX, UINT32_MAX};
        for (uint32_t without = 0; without < 2; without++)
        {
            built_program_t built = {};
            build_text(context->allocator, text.bytes.data, &built);
            if (built.built && optimize_program(&built, without << static_cast<uint32_t>(ir::pass_t::promotion) | ir::WITHOUT_INLINING))
            {
                found[without] = _parameters(&built, "own");
                PYCO_SCRIPT_CHECK(context, without == 1 || count_operations(&built, "own", ir::opcode_t::load) == 0);
            }
            destroy(&built);
        }
        if (found[0] != found[1] + ROWS[index].more)
        {
            printf("%s: %u parameters, and %u without the pass\n", ROWS[index].what, found[0], found[1]);
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, found[0], found[1] + ROWS[index].more);
        core::destroy(&text);
    }
}

void a_field_is_what_a_load_gives(test::context_t *context)
{
    // S17: a NaN is a NaN, a zero has its sign, and a narrow integer its own range, whether a field was stored, zeroed
    // or a constant's.
    static const char HEAD[] = "small :: struct { a int8, b uint16, c float32, d float64, e bool }\n\nMOST :: small { .a = -128, .b = 65535, .c = -0.0, .d = -0.0, .e = true }\n\nlevel :: enum { low, high }\n\nat :: struct { l level, n int8 }\n\n";
    static const struct
    {
        const char *what;
        const char *body;
        const char *expected;
    } ROWS[] = {
        {"a narrow integer stored", "    s := small{}\n    for k in 0 ..< n { s.a = wrapping_add(s.a, int8(100)) }\n    return int(s.a), int(s.a) + 1, 0", "returned -56, -55, 0"},
        {"narrow integers of a constant", "    s := MOST\n    for k in 0 ..< n { s.b = wrapping_add(s.b, uint16(2)) }\n    return int(s.a), int(s.b), int(s.a) + int(s.b)", "returned -128, 3, -125"},
        {"a zero's sign, stored", "    s := small{}\n    if n > 1 {\n        s.c = -s.c\n        s.d = -s.d\n    }\n    return (if 1.0 / s.d < 0.0 then 1 else 2), (if float32(1.0) / s.c < 0.0 then 1 else 2), n", "returned 1, 1, 2"},
        {"a zero's sign, zeroed", "    s := MOST\n    if n > 1 { s = small{} }\n    return (if 1.0 / s.d < 0.0 then 1 else 2), (if float32(1.0) / s.c < 0.0 then 1 else 2), n", "returned 2, 2, 2"},
        {"a zero's sign in a constant", "    s := small{}\n    if n > 1 { s = MOST }\n    return (if 1.0 / s.d < 0.0 then 1 else 2), (if float32(1.0) / s.c < 0.0 then 1 else 2), n", "returned 1, 1, 2"},
        {"a NaN", "    s := small{}\n    if n > 1 {\n        s.d = s.d / s.d\n        s.c = s.c / s.c\n    }\n    return (if s.d == s.d then 1 else 2), (if s.c == s.c then 1 else 2), n", "returned 2, 2, 2"},
        {"a bool", "    s := MOST\n    for k in 0 ..< n + 1 { s.e = !s.e }\n    return (if s.e then 1 else 2), (if !s.e then 1 else 2), n", "returned 2, 1, 2"},
        {"an enum of names", "    s := at{}\n    for k in 0 ..< n { s.l = if s.l == level.low then level.high else level.low }\n    if n > 1 { s.l = level.high }\n    return (if s.l == level.high then 1 else 2), int(s.n), n", "returned 1, 0, 2"},
        {"a narrow optional", "    m := ?int8{}\n    for k in 0 ..< n { if k == 1 { m = wrapping_add(int8(k + 60), int8(90)) } }\n    return int(m ?? int8(1)), (if m == none then 1 else 2), n", "returned -105, 2, 2"},
        {"a constant's zero fields", "    s := small { .b = 7 }\n    if n > 1 { s.b = 9 }\n    return int(s.a), int(s.b), (if s.e then 1 else 2)", "returned 0, 9, 2"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HEAD)) && core::append(&text, core::text("own :: function(n int) (int, int, int) {\n")) && core::append(&text, core::text(ROWS[index].body)) &&
                                         core::append(&text, core::text("\n}\n\nmain :: function() (int, int, int) { return own(2) }\n")) && core::append_byte(&text, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_as(context, text.bytes.data, ROWS[index].expected, ROWS[index].what));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built, ir::WITHOUT_INLINING));
        const uint32_t left = count_operations(&built, "own", ir::opcode_t::load) + count_operations(&built, "own", ir::opcode_t::store);
        if (left != 0)
        {
            printf("%s: %u loads and stores left\n", ROWS[index].what, left);
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, left, 0u);
        destroy(&built);
        core::destroy(&text);
    }
}

void a_constants_field_held_apart_is_found(test::context_t *context)
{
    // 005/06 R36: a field of more than a kilobyte is a constant of its own beside the one that holds it, so a leaf past
    // it stands that many places sooner, and one within it in the other constant.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("wide :: struct { "));
    for (uint32_t field = 0; field < 129 && written; field++)
    {
        written = core::append(&text, core::text(field == 0 ? "a" : ", a")) && core::append_unsigned(&text, field) && core::append(&text, core::text(" int64"));
    }
    written = written && core::append(&text, core::text(" }\n\napart :: struct { n int64, first wide, m int64, second wide, last int64 }\n\n"
                                                         "HELD :: apart { .n = 3, .first = wide { .a7 = 70, .a128 = 9 }, .m = 5, .last = 6 }\n\n"
                                                         "ends :: function(n int64) int64 {\n    s := HELD\n    if n > 1 { s.n = 4 }\n    return s.n * 1000 + s.m * 100 + s.last * 10\n}\n\n"
                                                         "within :: function(n int64) int64 {\n    s := HELD\n    if n > 1 { s.first.a0 = 8 }\n    return s.first.a0 * 1000 + s.first.a7 * 100 + s.first.a128 * 10 + s.second.a7\n}\n\n"
                                                         "main :: function() (int64, int64, int64) {\n    return ends(2), within(2), within(1)\n}\n")) &&
              core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    PYCO_SCRIPT_CHECK(context, runs_as(context, text.bytes.data, "returned 4560, 15090, 7090", "a constant's fields held apart"));
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built, ir::WITHOUT_INLINING));
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "ends", ir::opcode_t::copy_constant), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "within", ir::opcode_t::copy_constant), 0u);
    destroy(&built);
    core::destroy(&text);
}

void promotion_leaves_the_registers_room(test::context_t *context)
{
    // M7, S7: `values` products that live over a struct's loop, and then the struct's field beside them; and structs of
    // one field, of which a function's first 64 go.
    static const struct
    {
        uint32_t values;
        uint32_t structs;
        uint32_t stored; // stores that are left
    } ROWS[] = {{100, 1, 0}, {180, 1, 0}, {200, 1, 1}, {0, 64, 0}, {0, 70, 6}, {150, 60, 20}}; // the seed and the total beside the 150
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("one :: struct { x int64 }\n\nkept :: function(seed int64) int64 {\n"));
        for (uint32_t value = 0; value < ROWS[index].values && written; value++)
        {
            written = core::append(&text, core::text("    v")) && core::append_unsigned(&text, value) && core::append(&text, core::text(" := wrapping_mul(seed, ")) && core::append_unsigned(&text, value + 3) && core::append(&text, core::text(")\n"));
        }
        for (uint32_t local = 0; local < ROWS[index].structs && written; local++)
        {
            written = core::append(&text, core::text("    s")) && core::append_unsigned(&text, local) && core::append(&text, core::text(" := one{}\n"));
        }
        for (uint32_t local = 0; local < ROWS[index].structs && written; local++)
        {
            written = core::append(&text, core::text("    if seed > ")) && core::append_unsigned(&text, local) && core::append(&text, core::text(" { s")) && core::append_unsigned(&text, local) && core::append(&text, core::text(".x = seed }\n"));
        }
        written = written && core::append(&text, core::text("    total := seed\n"));
        for (uint32_t local = 0; local < ROWS[index].structs && written; local++)
        {
            written = core::append(&text, core::text("    total = wrapping_add(total * 3 % 1000003, s")) && core::append_unsigned(&text, local) && core::append(&text, core::text(".x)\n"));
        }
        for (uint32_t value = 0; value < ROWS[index].values && written; value++)
        {
            written = core::append(&text, core::text("    total = wrapping_add(total * 3 % 1000003, v")) && core::append_unsigned(&text, value) && core::append(&text, core::text(")\n"));
        }
        written = written && core::append(&text, core::text("    return total\n}\n\nmain :: function() int64 { return kept(20) }\n")) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, written);
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        const uint32_t stored = built.built && optimize_program(&built, ir::WITHOUT_INLINING) ? count_operations(&built, "kept", ir::opcode_t::store) : UINT32_MAX;
        if (stored != ROWS[index].stored)
        {
            printf("%u values over %u structs: %u stores left, not %u\n", ROWS[index].values, ROWS[index].structs, stored, ROWS[index].stored);
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, stored, ROWS[index].stored);
        destroy(&built);
        core::destroy(&text);
    }
}
