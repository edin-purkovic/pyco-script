// tests/ir/case_tests.cpp - a case's payload where it lies (plans/008-speed 02 S15, S16): each reason forwarding has to
// bind an unpacked payload in its enum's place, or to leave it unpacked, and to make a case of its one scalar, counted
// with the pass and without it; the first enum and the first payload that a row has no room for; and the verifier's
// rules of the two operations.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

void a_payload_is_bound_where_its_enum_stands(test::context_t *context)
{
    // `own` has a state `s`, a struct `h` with one and an array of them; `lent` a state and an array that its caller
    // lent.
    using ir::opcode_t;
    const pass_shape_t SHAPES[] = {
        {"a payload read", "own", "    if s is .named(name, k) { return name.length() + k }\n    return 0", opcode_t::case_reference, 1, 0},
        {"a payload read, and none unpacked", "own", "    if s is .named(name, k) { return name.length() + k }\n    return 0", opcode_t::unpack_case, 0, 1},
        {"a struct in a payload", "own", "    if s is .at(place, k) { return place.x * 10 + place.y + k }\n    return 0", opcode_t::case_reference, 1, 0},
        {"a struct in a payload, not copied out", "own", "    if s is .at(place, k) { return place.x * 10 + place.y + k }\n    return 0", opcode_t::copy, 0, 1},
        {"its enum written after its last use", "own", "    if s is .named(name, k) {\n        n := name.length() + k\n        s = state.many(n)\n        return n + weight(s)\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"its enum written before its last use", "own", "    if s is .named(name, k) {\n        s = state.many(k)\n        return name.length() + weight(s)\n    }\n    return 0", opcode_t::unpack_case, 1, 1},
        {"its enum made of what it was", "own", "    if s is .many(k) { s = state.many(k + 1) }\n    return weight(s)", opcode_t::case_reference, 1, 0},
        {"its enum made of a payload of its own", "own", "    if s is .at(place, k) { s = state.at(place, k + 1) }\n    return weight(s)", opcode_t::case_reference, 1, 0},
        {"lent beside its enum, which is written", "own", "    if s is .named(name, k) { return put(name, &mutable s) + k + weight(s) }\n    return 0", opcode_t::unpack_case, 1, 1},
        {"lent beside another, which is written", "own", "    if s is .named(name, k) { return put(name, &mutable h.now) + k + weight(s) }\n    return 0", opcode_t::case_reference, 1, 0},
        {"an enum in a struct", "own", "    if h.now is .named(name, k) { return name.length() + k }\n    return 0", opcode_t::case_reference, 1, 0},
        {"an enum in a struct that is written before its last use", "own", "    if h.now is .named(name, k) {\n        h = holder{}\n        return name.length() + k + weight(h.now)\n    }\n    return 0", opcode_t::unpack_case, 1, 1},
        {"an enum beside a field that is written", "own", "    if h.now is .named(name, k) {\n        h.n = 4\n        return name.length() + k + h.n\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"an element of an array", "own", "    if all[i] is .named(name, k) { return name.length() + k }\n    return 0", opcode_t::case_reference, 1, 0},
        {"an element taken out of an array that grows before its last use", "own", "    if all[i] is .named(name, k) {\n        all.push(state.idle)\n        return name.length() + k + all.length()\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"what a caller lent, past a call that isn't lent it", "lent", "    if p is .named(name, k) {\n        n := weight(all[i])\n        return name.length() + k + n\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"what a caller lent, past a call that writes it", "lent", "    if p is .named(name, k) {\n        n := put(\"ab\", &mutable p)\n        return name.length() + k + n\n    }\n    return 0", opcode_t::unpack_case, 1, 1},
        {"a payload whose copy is read past its block", "own", "    if s is .named(name, k) {\n        if i < j { return k }\n        return name.length()\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"a payload copied out and changed", "own", "    if s is .at(place, k) {\n        q := place\n        q.x += k\n        return q.x + place.x\n    }\n    return 0", opcode_t::case_reference, 1, 0},
        {"an enum in a payload, each in its place", "own", "    if deep is .inner(within, n) {\n        if within is .many(k) { return k * 10 + n }\n    }\n    return 0", opcode_t::case_reference, 2, 0},
        {"a payload of 256 bytes", "own", "    if wide is .full(cells) { return cells[j] }\n    return 0", opcode_t::case_reference, 1, 0},
        {"a payload of more", "own", "    if wide is .over(cells) { return cells[j] }\n    return 0", opcode_t::unpack_case, 1, 1},

        {"a case of one scalar", "own", "    s = state.many(i)\n    return weight(s)", opcode_t::make_case_of, 1, 0},
        {"a case of one scalar, with no payload's slot", "own", "    s = state.many(i)\n    return weight(s)", opcode_t::make_case, 0, 1},
        {"a case of more", "own", "    s = state.at(spot { .x = i, .y = j }, i)\n    return weight(s)", opcode_t::make_case, 1, 1},
        {"a case of one scalar in a struct", "own", "    h.now = state.many(i)\n    return weight(h.now)", opcode_t::make_case_of, 1, 0},
        {"a case of one scalar in a struct made whole", "own", "    h = holder { .now = state.many(i), .n = j }\n    return weight(h.now) + h.n", opcode_t::make_case_of, 1, 0},
        {"a case of what its enum holds", "own", "    s = state.many(weight(s))\n    return weight(s)", opcode_t::make_case_of, 1, 0},
        {"an optional of a scalar", "own", "    h.maybe = i\n    return h.maybe ?? 7", opcode_t::make_case_of, 1, 0},
        {"an optional whose value is made in another block", "own", "    h.maybe = (h.maybe ?? 7) + i\n    return h.maybe ?? 7", opcode_t::make_case, 1, 1},
        {"a case of one scalar in what a caller lent", "lent", "    p = state.many(i)\n    return weight(p) + all.length() + j", opcode_t::make_case_of, 1, 0},
        {"a case of a scalar whose making may trap, in what a caller lent", "lent", "    p = state.many(i / j)\n    return weight(p) + all.length()", opcode_t::make_case_of, 1, 0},
    };
    const shaped_program_t program = {
        .head = "spot :: struct { x int, y int }\n\nstate :: enum { idle, at(place spot, n int), named(name string, n int), many(count int) }\n\n"
                "holder :: struct { n int, now state, maybe ?int }\n\nouter :: enum { none_of, inner(held state, n int) }\n\nbroad :: enum { empty, full(cells [64]int), over(cells [65]int) }\n\n"
                "weight :: function(&s state) int {\n    return match s {\n        .idle => 1\n        .at(place, n) => place.x + place.y * 3 + n * 5\n        .named(name, n) => name.length() * 7 + n\n        .many(count) => count * 11\n    }\n}\n\n"
                "put :: function(name string, &mutable s state) int {\n    s = state.named(name + \"!\", 3)\n    return name.length()\n}\n\n"
                "drawn :: function(which int, i int, j int) state {\n    return if which == 0 then state.named(\"ab{i}\", i) else if which == 1 then state.at(spot { .x = i, .y = j }, 2) else if which == 2 then state.many(i) else state.idle\n}\n\n"
                "held :: function(which int, s state) holder {\n    return holder { .n = 1, .now = s, .maybe = if which == 2 then none else 5 }\n}\n\n"
                "nested :: function(which int, s state) outer {\n    return if which == 2 then outer.inner(s, 4) else outer.none_of\n}\n\n"
                "widened :: function(which int) broad {\n    return if which == 0 then broad.full([64]int{}) else if which == 1 then broad.over([65]int{}) else broad.empty\n}\n\n"
                "lent :: function(&mutable p state, &mutable all []state, i int, j int) int {\n",
        .middle = "\n}\n\nown :: function(which int, i int, j int) int {\n"
                  "    s := drawn(which, i, j)\n    h := held(which, s)\n    all := [s, s, s, s]\n    deep := nested(which, s)\n    wide := widened(which)\n",
        .end = "\n}\n\nmain :: function() (int, int, int, int, int, int) {\n    given := [state.named(\"abc\", 4), state.many(5), state.idle]\n    one := state.named(\"abcd\", 6)\n    two := state.many(8)\n"
               "    return own(0, 1, 2), own(1, 1, 2), own(2, 1, 2), own(3, 1, 2), lent(&mutable one, &mutable given, 1, 2), lent(&mutable two, &mutable given, 0, 1)\n}\n",
        .own = "    _ = s\n    _ = h\n    _ = all\n    _ = deep\n    _ = wide\n    return i + j",
        .lent = "    return weight(p) + all.length() + i + j",
    };
    check_shapes(context, program, {SHAPES, PYCO_SCRIPT_COUNT_OF(SHAPES)}, ir::pass_t::forwarding);
}

void a_row_names_the_first_cases_of_an_enum(test::context_t *context)
{
    // S16's edge: a row has a byte for a case, so of an enum with 257 of them the last is unpacked, and made of its
    // payload's slot, where the one before it is bound and made in place.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("many :: enum { "));
    for (uint32_t index = 0; index < 255; index++)
    {
        written = written && core::append(&text, core::text("c")) && core::append_unsigned(&text, index) && core::append(&text, core::text(", "));
    }
    written = written && core::append(&text, core::text("last(n int), past(n int) }\n\n"
                                                        "first :: function(&m many) int {\n    if m is .last(n) { return n }\n    return 0\n}\n\nsecond :: function(&m many) int {\n    if m is .past(n) { return n }\n    return 0\n}\n\n"
                                                        "made_first :: function(&mutable m many, n int) { m = many.last(n) }\n\nmade_second :: function(&mutable m many, n int) { m = many.past(n) }\n\n"
                                                        "main :: function() (int, int, int, int) {\n    m := many.c0\n    made_first(&mutable m, 5)\n    a := first(m)\n    b := second(m)\n    made_second(&mutable m, 6)\n"
                                                        "    return a, b, first(m), second(m)\n}\n")) &&
              core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    PYCO_SCRIPT_CHECK(context, runs_as(context, text.bytes.data, "returned 5, 0, 0, 6", "an enum of 257 cases"));
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built, ir::WITHOUT_INLINING));
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "first", ir::opcode_t::case_reference), 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "second", ir::opcode_t::case_reference), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "second", ir::opcode_t::unpack_case), 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "made_first", ir::opcode_t::make_case_of), 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "made_second", ir::opcode_t::make_case_of), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, count_operations(&built, "made_second", ir::opcode_t::make_case), 1u);
    destroy(&built);
    core::destroy(&text);
}

// The `which`th instruction of `opcode` in `function`, or UINT32_MAX.
static uint32_t _nth(const ir::function_t *function, ir::opcode_t opcode, uint32_t which)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode && which-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

namespace
{
    enum class broken_case_t : uint32_t
    {
        nothing,
        another_case,          // the binding names the case of another payload
        no_case,               // it names one past the enum's
        an_optional,           // it binds in an optional
        a_struct,              // it binds in what holds the enum
        written_before_a_read, // the enum's writing stands before a read of the payload
        written_through,       // a store into what is bound
        made_of_more,          // a case whose payload is two scalars, made of one
        made_of_none,          // one that has no payload
        made_of_another_type,  // its one scalar of another type
        made_of_a_struct,      // a struct made as an enum
    };
} // namespace

void the_verifier_holds_a_payloads_binding(test::context_t *context)
{
    // S16: what `case_reference` binds and `make_case_of` makes, and the enum as it is until the payload's last use.
    static const char TEXT[] = "spot :: struct { x int, y int }\n\nstate :: enum { idle, at(place spot, n int), many(count int) }\n\nholder :: struct { wide int64, n int, now state, maybe ?int }\n\n"
                               "main :: function() int {\n    h := holder { .n = 2, .now = state.at(spot { .x = 1, .y = 2 }, 3), .maybe = 4 }\n    w := h.wide\n    other := h\n    if h.now is .at(place, n) {\n        other.now = state.idle\n        a := place.x + n\n"
                               "        h.now = state.idle\n        h.n = a\n        h.now = state.many(a)\n        return a + h.n + int(w) + other.n\n    }\n    return other.n\n}\n";
    static const char BINDS[] = "a payload's reference binds no element slot of a case of an enum, or one that is to be unpacked";
    static const char MAKES[] = "it makes no case of an enum slot, or `some` of an optional's, from the one scalar that is its payload";
    static const struct
    {
        const char *what;
        broken_case_t broken;
        const char *said;
    } ROWS[] = {
        {"as it is", broken_case_t::nothing, nullptr},
        {"the case of another payload", broken_case_t::another_case, BINDS},
        {"a case past the enum's", broken_case_t::no_case, BINDS},
        {"an optional's value", broken_case_t::an_optional, BINDS},
        {"what holds the enum", broken_case_t::a_struct, BINDS},
        {"the enum written before a read", broken_case_t::written_before_a_read, "it writes, moves or passes by `&mutable` a place an element's reference pins"},
        {"a store into the payload", broken_case_t::written_through, "it writes through an element bound for reading"},
        {"a case of two scalars made of one", broken_case_t::made_of_more, MAKES},
        {"a case of none made of one", broken_case_t::made_of_none, MAKES},
        {"a scalar of another type", broken_case_t::made_of_another_type, MAKES},
        {"a struct made as an enum", broken_case_t::made_of_a_struct, MAKES},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && optimize_program(&built, ir::WITHOUT_INLINING));
        ir::function_t *main = &built.ir.functions.data[0];
        const uint32_t binds = _nth(main, ir::opcode_t::case_reference, 0);
        uint32_t makes = UINT32_MAX;
        uint32_t clears = UINT32_MAX;
        for (uint32_t row = binds; row < main->instructions.count; row++)
        {
            const ir::opcode_t opcode = main->instructions.data[row].opcode;
            makes = opcode == ir::opcode_t::make_case_of ? row : makes;
            clears = clears == UINT32_MAX && (opcode == ir::opcode_t::zero || opcode == ir::opcode_t::copy_constant) ? row : clears;
        }
        uint32_t stores = UINT32_MAX;
        uint32_t reads = UINT32_MAX;
        for (uint32_t row = binds; row < main->instructions.count; row++)
        {
            const ir::instruction_t &held = main->instructions.data[row];
            stores = stores == UINT32_MAX && held.opcode == ir::opcode_t::store ? row : stores;
            reads = held.opcode == ir::opcode_t::load && main->accesses.data[held.first_access].slot == main->accesses.data[main->instructions.data[binds].first_access].slot ? row : reads;
        }
        PYCO_SCRIPT_REQUIRE(context, binds != UINT32_MAX && makes != UINT32_MAX && clears != UINT32_MAX && stores != UINT32_MAX && reads != UINT32_MAX);
        ir::access_t *bound = &main->accesses.data[main->instructions.data[binds].first_access];
        ir::access_t *made = &main->accesses.data[main->instructions.data[makes].first_access];
        switch (ROWS[index].broken)
        {
        case broken_case_t::nothing:
            break;
        case broken_case_t::another_case:
            main->instructions.data[binds].immediate = 2;
            break;
        case broken_case_t::no_case:
            main->instructions.data[binds].immediate = 3;
            break;
        case broken_case_t::an_optional:
            main->path.data[bound[1].first_index] = 3;
            break;
        case broken_case_t::a_struct:
            bound[1].index_count = 0;
            break;
        case broken_case_t::written_before_a_read:
            main->accesses.data[main->instructions.data[clears].first_access].slot = bound[1].slot; // `other`'s
            break;
        case broken_case_t::written_through:
            main->accesses.data[main->instructions.data[stores].first_access] = main->accesses.data[main->instructions.data[reads].first_access];
            break;
        case broken_case_t::made_of_more:
            main->instructions.data[makes].immediate = 1;
            break;
        case broken_case_t::made_of_none:
            main->instructions.data[makes].immediate = 0;
            break;
        case broken_case_t::made_of_another_type:
            main->operands.data[main->instructions.data[makes].first_operand]._value = main->instructions.data[_nth(main, ir::opcode_t::load, 0)].first_result;
            break;
        case broken_case_t::made_of_a_struct:
            made->index_count = 0;
            break;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        const ir::verified_t verified = ir::verify(&built.ir, 0, &message);
        uint32_t found = 0;
        const bool held = ROWS[index].said == nullptr ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(ROWS[index].said), &found);
        if (!held)
        {
            printf("%s: verified %u: %.*s\n", ROWS[index].what, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}
