// tests/ir/constant_tests.cpp - what the program holds of its constants past the inline bytes (plans/006-abstraction 05
// R16): tables whose elements are nodes of their own, repeated values and values all zero, each run to the value the
// specification gives at both levels; what the builder holds whole and what it makes by code, by limits a case lowers;
// and the verifier's rules for the marks and for the leaves that name a node, each broken alone.

#include "constant_forms.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using constant_forms::ROWS;

// How a program's constants past the inline bytes stand: the bytes held whole, the struct constants among them, and
// the instructions of `main` that make a value by code, those inside a loop apart.
struct _standing_t
{
    uint64_t bytes;
    uint32_t whole;
    uint32_t made;
    uint32_t looped;
};

static bool _looped(const ir::function_t *function, uint32_t region)
{
    while (region != 0)
    {
        const ir::region_t &row = function->regions.data[region];
        if (row.kind == ir::region_kind_t::loop)
        {
            return true;
        }
        region = row.parent;
    }
    return false;
}

static _standing_t _standing(const built_program_t *built)
{
    _standing_t held = {.bytes = built->ir._whole_bytes, .whole = 0, .made = 0, .looped = 0};
    for (uint32_t constant = 0; constant < built->ir.constants.count; constant++)
    {
        held.whole += (built->ir.constants.data[constant].marks & ir::CONSTANT_WHOLE) != 0 ? 1 : 0;
    }
    const ir::function_t *entry = &built->ir.functions.data[built->ir.entry];
    for (uint32_t block = 0; block < entry->blocks.count; block++)
    {
        const ir::block_t &row = entry->blocks.data[block];
        for (uint32_t index = 0; index < row.instruction_count; index++)
        {
            ir::opcode_t opcode = entry->instructions.data[row.first_instruction + index].opcode;
            bool makes = opcode == ir::opcode_t::fixed_fill || opcode == ir::opcode_t::fixed_fill_record || opcode == ir::opcode_t::array_push_record;
            held.made += makes ? 1 : 0;
            held.looped += makes && _looped(entry, row.region) ? 1 : 0;
        }
    }
    return held;
}

// ROWS and then `text`, built within `limits`, run to `expected` at both levels, its constants standing as `held` says,
// its count of instructions that make one UINT32_MAX for any.
static bool _stands(test::context_t *context, const char *name, const char *text, const ir::whole_limits_t &limits, const char *expected, const _standing_t &held)
{
    core::string_builder_t whole = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    const interpreter::limits_t LIMITS = {.recursion_limit = 1000, .step_budget = 1000000};
    built_program_t built = {};
    bool right = core::append(&whole, core::text(ROWS)) && core::append(&whole, core::text(text)) && core::push(&whole.bytes, '\0');
    if (right)
    {
        build_text(context->allocator, whole.bytes.data, &built, limits);
    }
    right = right && run_text(context, &built, LIMITS, &out) && core::equal(core::view(&out), core::text(expected));
    _standing_t stands = built.built ? _standing(&built) : _standing_t{};
    right = right && stands.bytes == held.bytes && stands.whole == held.whole && (held.made == UINT32_MAX || stands.made == held.made) && stands.looped == held.looped;
    right = right && optimizes_alike(context, &built, LIMITS, &difference);
    if (!right)
    {
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_UNUSED(listing(&built, &shown) && (!built.compiled || ir_dump(&built, &shown)));
        printf("%s: %.*s; %llu bytes whole, %u constants, %u made, %u in a loop; optimized: %.*s\n%.*s\n", name, static_cast<int>(out.bytes.count), out.bytes.data, static_cast<unsigned long long>(stands.bytes),
               stands.whole, stands.made, stands.looped, static_cast<int>(difference.bytes.count), difference.bytes.data, static_cast<int>(shown.bytes.count), shown.bytes.data);
        core::destroy(&shown.bytes);
    }
    core::destroy(&difference.bytes);
    core::destroy(&out.bytes);
    core::destroy(&whole.bytes);
    if (right || built.files != nullptr)
    {
        destroy(&built);
    }
    return right;
}

void constant_tables_hold_large_elements(test::context_t *context)
{
    // Each form of constant_forms.h, held whole; and again under a ceiling of a byte, every value the program may not
    // hold made by code, before the loop that reads it, to the same result.
    for (const constant_forms::form_t &form : constant_forms::FORMS)
    {
        PYCO_SCRIPT_CHECK(context, _stands(context, form.name, form.text, {}, form.expected, {form.bytes, form.constants, form.made, 0}));
        PYCO_SCRIPT_CHECK(context, _stands(context, form.name, form.text, {.alone = 0, .base = 0, .total = 1, .walk = 0}, form.expected, {0, 0, UINT32_MAX, 0}));
    }
}

void constants_past_the_limits_are_made_by_code(test::context_t *context)
{
    // A value the limits refuse is made by code to the same result: once before the outermost loop that reads it, its
    // bounds and its condition among what it reads, and once for each of two loops. Each limit is lowered alone: a
    // value's own bytes, unless its nodes hold half of them; the program's whole bytes beside its nodes'; and the
    // ceiling over both. Which of two values the program's bytes hold follows the order they are read in, and the
    // result doesn't.
    struct judged_t
    {
        const char *name;
        const char *text;
        ir::whole_limits_t limits;
        const char *expected;
        _standing_t held;
    };
    const char *const LOOP = "FIRST :: [300]unit{}\nSECOND :: [400]unit{}\n\nmain :: function() (int, int) {\n    first := 0\n    second := 0\n    for at in 0 ..< 10 {\n        first += FIRST[at].x\n        second += SECOND[at].x + FIRST[at + 1].x\n    }\n"
                             "    return first, second\n}\n";
    const char *const TURNED = "FIRST :: [300]unit{}\nSECOND :: [400]unit{}\n\nmain :: function() (int, int) {\n    first := 0\n    second := 0\n    for at in 0 ..< 10 {\n        second += SECOND[at].x + FIRST[at + 1].x\n        first += FIRST[at].x\n    }\n"
                               "    return first, second\n}\n";
    const char *const TABLE = "TABLE :: [made(1), made(2), row{}]\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += TABLE[at].cells[at + 10] + TABLE[at].n\n    }\n    return sum\n}\n";
    // One row named four times, so one node.
    const char *const SHARED = "ROW :: made(1)\n\nTABLE :: [ROW, ROW, ROW, ROW]\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 4 {\n        sum += TABLE[at].cells[at + 10]\n    }\n    return sum\n}\n";
    // One fixed array named four times, its bytes all its own: a row's are its cells', a node of its own.
    const char *const LISTED = "cells_of :: function(n int) [300]int {\n    built := [300]int{}\n    for at in 0 ..< 300 {\n        built[at] = n * at\n    }\n    return built\n}\n\nCELLS :: cells_of(1)\n\nTABLE :: [CELLS, CELLS, CELLS, CELLS]\n\n"
                               "main :: function() int {\n    sum := 0\n    for at in 0 ..< 4 {\n        sum += TABLE[at][at + 10]\n    }\n    return sum\n}\n";
    // `STATE` is read by nothing, so it is neither held nor made.
    const char *const PART = "state :: struct {\n    units [300]unit,\n    n int = 3,\n}\n\nSTATE :: state{}\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += STATE.units[at].x\n    }\n    return sum\n}\n";
    // The chain reads `HOUSE.room`, what stands before its first step, though the checker folded one step more.
    const char *const CHAIN = "block :: struct {\n    units [300]unit,\n}\n\nblock.at :: function(at int) int {\n    return this.units[at].x\n}\n\nroom :: struct {\n    block ?block,\n    n int = 3,\n}\n\nhouse :: struct {\n    room ?room,\n}\n\n"
                              "HOUSE :: house { .room = room { .block = block{} } }\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += HOUSE.room?.block?.at(at) ?? 0\n    }\n    return sum\n}\n";
    const char *const CONVERTED = "sized :: interface {\n    size :: function() int,\n}\n\nstate :: struct {\n    units [300]unit,\n    n int = 3,\n}\n\nstate.size :: function() int {\n    return this.n\n}\n\nSTATE :: state{}\n\n"
                                  "size_of :: function(value sized) int {\n    return value.size()\n}\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += size_of(STATE)\n    }\n    return sum\n}\n";
    const judged_t JUDGED[] = {
        {"two repeated, none lowered", LOOP, {}, "returned 70, 140", {2800, 2, 0, 0}},
        {"past a value's own", LOOP, {.alone = 1300, .base = 0, .total = 0, .walk = 0}, "returned 70, 140", {1200, 1, 1, 0}},
        {"both past a value's own", LOOP, {.alone = 1000, .base = 0, .total = 0, .walk = 0}, "returned 70, 140", {0, 0, 2, 0}},
        {"past the program's", LOOP, {.alone = 0, .base = 1300, .total = 0, .walk = 0}, "returned 70, 140", {1200, 1, 1, 0}},
        {"past the program's, in the other order", TURNED, {.alone = 0, .base = 1700, .total = 0, .walk = 0}, "returned 70, 140", {1600, 1, 1, 0}},
        {"past the ceiling", LOOP, {.alone = 0, .base = 0, .total = 2799, .walk = 0}, "returned 70, 140", {1200, 1, 1, 0}},
        {"at the ceiling", LOOP, {.alone = 0, .base = 0, .total = 2800, .walk = 0}, "returned 70, 140", {2800, 2, 0, 0}},
        {"a table whose nodes hold half its bytes", TABLE, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 35", {3612, 0, 0, 0}},
        {"a table whose nodes hold a quarter", SHARED, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 46", {0, 0, 4, 0}},
        {"such a table at its own bytes", SHARED, {.alone = 4816, .base = 0, .total = 0, .walk = 0}, "returned 46", {4816, 0, 0, 0}},
        {"such a table a byte past them", SHARED, {.alone = 4815, .base = 0, .total = 0, .walk = 0}, "returned 46", {0, 0, 4, 0}},
        {"such a table of fixed arrays", LISTED, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 46", {0, 0, 4, 0}},
        {"tables that share nothing, whatever the program's", "ONE :: [made(1), made(2)]\nTWO :: [made(3), made(4)]\nTHREE :: [made(5), made(6)]\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 2 {\n        sum += ONE[at].n * 100 + TWO[at].n * 10 + THREE[at].n\n    }\n    return sum\n}\n",
         {.alone = 0, .base = 1, .total = 0, .walk = 0}, "returned 381", {7224, 0, 0, 0}},
        {"a loop's bound", "TABLE :: [300]unit{}\n\nmain :: function() int {\n    from := 4\n    sum := 0\n    for at in 0 ..< TABLE[from].x {\n        sum += at\n    }\n    return sum\n}\n", {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 21", {0, 0, 1, 0}},
        {"a loop's condition",
         "TABLE :: [300]unit{}\n\nmain :: function() int {\n    at := 0\n    while at < TABLE[at].x {\n        at += 1\n    }\n    return at\n}\n", {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 7", {0, 0, 1, 0}},
        {"a loop inside a loop",
         "TABLE :: [300]unit{}\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        for inner in 0 ..< TABLE[at].x {\n            sum += TABLE[inner].x\n        }\n    }\n    return sum\n}\n", {.alone = 1, .base = 0, .total = 0, .walk = 0},
         "returned 147", {0, 0, 1, 0}},
        {"two loops",
         "TABLE :: [300]unit{}\n\nmain :: function() int {\n    sum := 0\n    for at in 0 ..< 3 {\n        sum += TABLE[at].x + TABLE[at + 1].x\n    }\n    for at in 0 ..< 2 {\n        sum += TABLE[at].x\n    }\n    return sum\n}\n",
         {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 56", {0, 0, 2, 0}},
        {"a loop in a branch not taken, and one after it",
         "TABLE :: [300]unit{}\n\nof :: function(taken bool) int {\n    return if taken then 1 else 0\n}\n\nmain :: function() int {\n    sum := 0\n    if of(false) == 1 {\n        for at in 0 ..< 3 {\n            sum += TABLE[at].x\n        }\n    }\n"
         "    for at in 0 ..< 2 {\n        sum += TABLE[at].x\n    }\n    at := 9\n    return sum + TABLE[at].x\n}\n",
         {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 21", {0, 0, 3, 0}},
        {"one refused, asked for again once the program's nodes hold more",
         "FIRST :: [300]unit{}\nSECOND :: [400]unit{}\nBIG :: made(5)\n\nmain :: function() int {\n    at := 9\n    sum := FIRST[at].x + SECOND[at].x\n    sum += BIG.cells[at]\n    return sum + SECOND[at + 1].x\n}\n",
         {.alone = 0, .base = 1300, .total = 0, .walk = 0}, "returned 66", {1200, 1, 2, 0}},
        {"a part of a larger constant, in a loop", PART, {}, "returned 21", {1200, 1, 0, 0}},
        {"such a part past the limits", PART, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 21", {0, 0, 1, 0}},
        {"a chain of steps from a part of one, in a loop", CHAIN, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 21", {0, 0, 1, 0}},
        {"one converted to an interface, in a loop", CONVERTED, {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 9", {0, 0, 1, 0}},
        {"no loop", "TABLE :: [300]unit{}\n\nmain :: function() int {\n    at := 5\n    return TABLE[at].x\n}\n", {.alone = 1, .base = 0, .total = 0, .walk = 0}, "returned 7", {0, 0, 1, 0}},
    };
    for (const judged_t &judged : JUDGED)
    {
        PYCO_SCRIPT_CHECK(context, _stands(context, judged.name, judged.text, judged.limits, judged.expected, judged.held));
    }
}

// A constant table read in a constant's run: what makes one of `#` elements, or of four elements of `#` each, and one
// read of it at `at`, a statement of a loop, by an index inside the first `small` of them.
struct _read_t
{
    const char *name;
    const char *table;
    const char *read;
    uint32_t small;
    uint32_t large;
};

#define FILLED "filled :: function() [#]uint32 {\n    built := [#]uint32{}\n    for index in 0 ..< # {\n        built[index] = uint32(index)\n    }\n    return built\n}\n\n"
#define CELL "row.cell :: function(at int) int {\n    return this.cells[at % 16]\n}\n\n"
#define WORLD "world :: struct {\n    tag int,\n    tiles [#]uint32,\n}\n\nworld.tile :: function(at int) int {\n    return int(this.tiles[at % 16])\n}\n\n" FILLED "WORLD :: world { .tiles = filled() }\n\n"
static const _read_t READS[] = {
    {"a fixed array by an index", FILLED "TABLE :: filled()\n\n", "sum += int(TABLE[at % 16])", 16, 16384},
    {"a struct's field, then an index", WORLD, "sum += int(WORLD.tiles[at % 16])", 16, 16384},
    {"a method of it", WORLD, "sum += WORLD.tile(at)", 16, 16384},
    {"an argument to a `&` parameter", FILLED "TABLE :: filled()\n\nof :: function(&table [#]uint32, at int) int {\n    return int(table[at % 16])\n}\n\n", "sum += of(TABLE, at)", 16, 16384},
    {"a read span", FILLED "TABLE :: filled()\n\nof :: function(&values span[uint32], at int) int {\n    return int(values[at % 16])\n}\n\n", "sum += of(TABLE, at)", 16, 16384},
    {"a loop left at its first element", FILLED "TABLE :: filled()\n\n", "for one in TABLE {\n            sum += int(one) + at\n            break\n        }", 16, 16384},
    {"a fixed array's element past the inline bytes", "listed :: function() [#]row {\n    built := [#]row{}\n    for index in 0 ..< # {\n        built[index] = made(index)\n    }\n    return built\n}\n\nTABLE :: listed()\n\n", "sum += TABLE[at % 4].cells[at]", 4, 64},
    {"an array's", "listed :: function() []row {\n    built := []row{}\n    for index in 0 ..< # {\n        built.push(made(index))\n    }\n    return built\n}\n\nTABLE :: listed()\n\n", "sum += TABLE[at % 4].cells[at]", 4, 64},
    {"a map's value", "listed :: function() [int: row] {\n    built := [int: row]{}\n    for index in 0 ..< # {\n        built[index] = made(index)\n    }\n    return built\n}\n\nTABLE :: listed()\n\n", "sum += (TABLE[at % 4] ?? row{}).cells[at]", 4, 64},
    {"one value repeated", "TABLE :: [#][300]unit{}\n\n", "sum += TABLE[at % 4][at].x", 4, 64},
    {"a method by a step from an optional", CELL "listed :: function() [#]?row {\n    built := [#]?row{}\n    for index in 0 ..< # {\n        built[index] = made(index)\n    }\n    return built\n}\n\nTABLE :: listed()\n\n",
     "sum += TABLE[at % 4]?.cell(at) ?? 0", 4, 64},
    {"a method by a step from a map's value", CELL "listed :: function() [int: row] {\n    built := [int: row]{}\n    for index in 0 ..< # {\n        built[index] = made(index)\n    }\n    return built\n}\n\nTABLE :: listed()\n\n",
     "sum += TABLE[at % 4]?.cell(at) ?? 0", 4, 64},
    // An element read as a value is where it stands too, however large it is, and a table is not kept from an index
    // that writes, since nothing writes the table.
    {"a loop over an element left at its first", "strips :: function() [4][#]uint32 {\n    built := [4][#]uint32{}\n    for index in 0 ..< # {\n        built[index % 4][index] = uint32(index)\n    }\n    return built\n}\n\nTABLE :: strips()\n\n",
     "for one in TABLE[at % 4] {\n            sum += int(one) + at\n            break\n        }", 16, 4096},
    {"a method of an element", "strip :: struct {\n    tag int,\n    cells [#]uint32,\n}\n\nstrip.cell :: function(at int) int {\n    return int(this.cells[at % 16])\n}\n\n" FILLED "strips :: function() [4]strip {\n    built := [4]strip{}\n    for index in 0 ..< 4 {\n        built[index] = strip { .tag = index, .cells = filled() }\n    }\n    return built\n}\n\nTABLE :: strips()\n\n",
     "sum += TABLE[at % 4].cell(at)", 16, 4096},
    {"an element by an index that writes", FILLED "TABLE :: filled()\n\nnext :: function(&mutable from int) int {\n    from += 1\n    return from % 16\n}\n\n", "from := at\n        sum += int(TABLE[next(&mutable from)])", 16, 16384},
};
#undef WORLD
#undef CELL
#undef FILLED

// The steps of `read`'s constants, its table of `size` elements read `times` times by one of them, `X`, and `main`
// ending in `result`; 0 when it did not build.
static uint64_t _steps_of(test::context_t *context, const _read_t &read, uint32_t size, uint32_t times, const char *result = "return X")
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    const char *const PARTS[] = {ROWS, read.table, "read :: function(times int) int {\n    sum := 0\n    for at in 0 ..< times {\n        ", read.read, "\n    }\n    return sum\n}\n\nX :: read(@)\n\nmain :: function() int {\n    ", result, "\n}\n"};
    bool kept = true;
    for (const char *part : PARTS)
    {
        for (const char *at = part; *at != '\0' && kept; at++)
        {
            kept = *at == '#' ? core::append_unsigned(&text, size) : *at == '@' ? core::append_unsigned(&text, times) : core::append_byte(&text, *at);
        }
    }
    kept = kept && core::append_byte(&text, '\0');
    built_program_t built = {};
    if (kept)
    {
        build_text(context->allocator, text.bytes.data, &built);
    }
    uint64_t steps = built.built ? built.constant_steps : 0;
    destroy(&built);
    core::destroy(&text.bytes);
    return steps;
}

void a_tables_read_costs_the_same_whatever_its_size(test::context_t *context)
{
    // R16's cost, by steps and not by time: 100 reads more of a constant table take a constant's run the same steps
    // for a short table and a long one, so a read's work is no part of its table's size.
    for (const _read_t &read : READS)
    {
        uint64_t steps[2][2] = {};
        const uint32_t SIZES[] = {read.small, read.large};
        for (uint32_t size = 0; size < 2; size++)
        {
            steps[size][0] = _steps_of(context, read, SIZES[size], 8);
            steps[size][1] = _steps_of(context, read, SIZES[size], 108);
        }
        bool built = steps[0][0] != 0 && steps[0][1] != 0 && steps[1][0] != 0 && steps[1][1] != 0;
        uint64_t few = steps[0][1] - steps[0][0];
        uint64_t many = steps[1][1] - steps[1][0];
        // A map's lookup passes the slots before its key's own, a step or two each: at most a few, whatever it holds.
        uint64_t passed = strstr(read.table, "[int: row]") != nullptr ? 400 : 0;
        bool alike = built && steps[0][1] > steps[0][0] && few <= many + passed && many <= few + passed;
        if (!alike)
        {
            printf("%s: 100 reads take %llu steps of %u elements and %llu of %u%s\n", read.name, static_cast<unsigned long long>(few), read.small,
                   static_cast<unsigned long long>(many), read.large, built ? "" : ", one not built");
        }
        PYCO_SCRIPT_CHECK(context, alike);
    }
    // The compile-time program holds its constants by counts of its own, so what `main` reads of a table moves no
    // constant's steps.
    for (const _read_t &read : READS)
    {
        if (strstr(read.table, "[]row") != nullptr)
        {
            uint64_t alone = _steps_of(context, read, read.large, 8);
            uint64_t beside = _steps_of(context, read, read.large, 8, "at := 3\n    return X + TABLE[at].n");
            PYCO_SCRIPT_CHECK(context, alone != 0 && alone == beside);
        }
    }
}

void judgements_visit_nodes_within_their_limit(test::context_t *context)
{
    // A value past its own bytes is held when its nodes hold half of them, which a walk of them says. Tables that share
    // their nodes would walk the same ones again each, so a program's walks visit at most `walk` nodes and references
    // or WALK_PER_NODE for each it holds; a table asked for after that is made by code, to the same result. 96 tables
    // of the same 48 rows, each in an order of its own: a walk visits the 24 rows that hold half a table's bytes and
    // each one's reference to its cells, 48 in all. The program holds the rows, their cells and those references, 144,
    // and one more for each table, so at WALK_PER_NODE for each the walks stop after 72 tables.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text(ROWS));
    const uint32_t COUNT = 96;
    const uint32_t ROW_COUNT = 48;
    for (uint32_t row = 1; written && row <= ROW_COUNT; row++)
    {
        written = core::append(&text, core::text("R")) && core::append_unsigned(&text, row) && core::append(&text, core::text(" :: made(")) && core::append_unsigned(&text, row) && core::append(&text, core::text(")\n"));
    }
    for (uint32_t table = 0; written && table < COUNT; table++)
    {
        uint32_t step = table < ROW_COUNT ? 1 : 5;
        written = core::append(&text, core::text("T")) && core::append_unsigned(&text, table) && core::append(&text, core::text(" :: ["));
        for (uint32_t at = 0; written && at < ROW_COUNT; at++)
        {
            written = core::append(&text, core::text(at == 0 ? "R" : ", R")) && core::append_unsigned(&text, (at * step + table) % ROW_COUNT + 1);
        }
        written = written && core::append(&text, core::text("]\n"));
    }
    written = written && core::append(&text, core::text("\nmain :: function() int {\n    at := 3\n    sum := 0\n"));
    for (uint32_t table = 0; written && table < COUNT; table++)
    {
        written = core::append(&text, core::text("    sum += T")) && core::append_unsigned(&text, table) && core::append(&text, core::text("[at].cells[at]\n"));
    }
    written = written && core::append(&text, core::text("    return sum\n}\n")) && core::push(&text.bytes, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    const uint64_t WALKS[] = {0, 1};
    uint32_t held[2] = {};
    uint64_t walked[2] = {};
    uint64_t kept[2] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built, {.alone = 1, .base = 0, .total = 0, .walk = WALKS[which]});
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        // Each table's fourth row's fourth cell: 3 times (3 * step + turn) % 48 + 1, over a step's 48 turns 3 * 1,176.
        bool ran = run_text(context, &built, {.recursion_limit = 64, .step_budget = 10000000}, &out) && core::equal(core::view(&out), core::text("returned 7056"));
        uint64_t nodes = uint64_t{built.ir.constants.count} + built.ir.constant_references.count;
        uint64_t most = which == 0 ? ir::WHOLE_WALK_MAXIMUM : nodes * ir::WALK_PER_NODE;
        held[which] = static_cast<uint32_t>(built.ir._whole_bytes / (ROW_COUNT * 1204));
        walked[which] = built.ir._walked;
        kept[which] = nodes;
        bool right = ran && built.ir._walked > 0 && built.ir._walked <= most;
        if (!right)
        {
            printf("tables sharing their rows, walk %llu: %.*s, walked %llu of %llu, %u tables whole\n", static_cast<unsigned long long>(WALKS[which]), static_cast<int>(out.bytes.count), out.bytes.data,
                   static_cast<unsigned long long>(built.ir._walked), static_cast<unsigned long long>(most), held[which]);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&out.bytes);
        destroy(&built);
    }
    bool stopped = held[0] == COUNT && held[1] > 0 && held[1] < COUNT;
    if (!stopped)
    {
        printf("tables sharing their rows: %u of %u whole by walks of %llu over %llu nodes, and %u with the walks' stop lowered, %llu over %llu\n", held[0], COUNT, static_cast<unsigned long long>(walked[0]), static_cast<unsigned long long>(kept[0]), held[1],
               static_cast<unsigned long long>(walked[1]), static_cast<unsigned long long>(kept[1]));
    }
    PYCO_SCRIPT_CHECK(context, stopped);
    core::destroy(&text.bytes);
}

// The first struct constant whose marks among `mask` are `marks` and which has `references` references.
static ir::structure_constant_t *_marked(ir::program_t *ir, uint32_t mask, uint32_t marks, uint32_t references)
{
    for (uint32_t constant = 0; constant < ir->constants.count; constant++)
    {
        ir::structure_constant_t *node = &ir->constants.data[constant];
        if ((node->marks & mask) == marks && node->reference_count == references)
        {
            return node;
        }
    }
    return nullptr;
}

void the_verifier_holds_large_constants(test::context_t *context)
{
    // The marks of a node, and the leaves by which a table names one: the program verifies as built, and each change
    // alone is refused, before anything reads the node.
    const char *const TEXT = "TABLE :: [made(1), made(2), row{}]\nNAMED :: [\"a\": made(1)]\nUNITS :: [300]unit{}\nGRID :: [4][300]unit{}\nEMPTY :: [300]int{}\nCELLS :: [EMPTY, made(3).cells]\nLATE :: [made(9)]\n\n"
                             "choice :: enum {\n    one(n int),\n    other(cells [300]int),\n}\n\nCHOICE :: choice.one(4)\n\nof :: function(&held choice) int {\n    return match held {\n        .one(n) => n\n        .other(_) => 0\n    }\n}\n\n"
                             "main :: function() int {\n    at := 1\n    sum := UNITS[at].x + EMPTY[at] + TABLE[at].n + (NAMED[\"a\"] ?? row{}).n + GRID[at][at].x + CELLS[at][at]\n    return sum + LATE[at - 1].n + of(CHOICE)\n}\n";
    enum class broken_t : uint32_t
    {
        none = 0,
        leaf_past,        // an element's leaf no constant's
        leaf_type,        // a node of another type
        leaf_zeros,       // a node all zero, which CONSTANT_ZERO names
        leaf_later,       // a node made after the table
        value_past,       // a map's value's leaf no constant's
        repeated_missing, // one element's leaves for 300
        repeated_struct,  // a struct that repeats
        filled_missing,   // a repeated one not marked filled
        filled_over,      // one over a repeated one not marked filled
        filled_wrongly,   // one that holds none
        zeros_repeated,   // both forms at once
        zeros_filled,     // all zero and filled
        element_zero,     // a repeated one's element of zeros, which is all zero
        element_leaf,     // its element elsewhere than at leaf 0
        past_and_whole,   // two judgements
        copied_unjudged,  // read where it stands without being held whole
        judged_whole,     // judged where its node holds its every byte
        judged_caseless,  // judged, its tag no case's
    };
    struct trial_t
    {
        broken_t broken;
        const char *name;
    };
    const trial_t TRIALS[] = {
        {broken_t::none, "as built"},
        {broken_t::leaf_past, "an element that names no constant"},
        {broken_t::leaf_type, "an element that names a node of another type"},
        {broken_t::leaf_zeros, "an element that names a node of zeros"},
        {broken_t::leaf_later, "an element that names a later node"},
        {broken_t::value_past, "a map's value that names no constant"},
        {broken_t::repeated_missing, "a repeated one without its mark"},
        {broken_t::repeated_struct, "a struct marked repeated"},
        {broken_t::filled_missing, "a repeated one not marked filled"},
        {broken_t::filled_over, "one over a repeated one not marked filled"},
        {broken_t::filled_wrongly, "one that repeats nothing marked filled"},
        {broken_t::zeros_repeated, "zeros marked repeated"},
        {broken_t::zeros_filled, "zeros marked filled"},
        {broken_t::element_zero, "a repeated element of zeros"},
        {broken_t::element_leaf, "a repeated element past leaf 0"},
        {broken_t::past_and_whole, "one both held whole and refused"},
        {broken_t::copied_unjudged, "a filled one copied and not held whole"},
        {broken_t::judged_whole, "one whose node holds it judged"},
        {broken_t::judged_caseless, "an enum of no case judged"},
    };
    for (const trial_t &trial : TRIALS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(ROWS)) && core::append(&text, core::text(TEXT)) && core::push(&text.bytes, '\0'));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.maps.count > 0);
        ir::program_t *ir = &built.ir;
        const uint32_t FORM = ir::CONSTANT_REPEATED | ir::CONSTANT_ZEROS | ir::CONSTANT_FILLED;
        ir::structure_constant_t *units = _marked(ir, FORM, ir::CONSTANT_REPEATED | ir::CONSTANT_FILLED, 0);
        ir::structure_constant_t *grid = _marked(ir, FORM, ir::CONSTANT_REPEATED | ir::CONSTANT_FILLED, 1);
        ir::structure_constant_t *empty = _marked(ir, FORM, ir::CONSTANT_ZEROS, 0);
        // The table of rows: its last element zeros. The table of cells: its first.
        uint64_t *rows = nullptr;
        uint64_t *cells = nullptr;
        for (uint32_t array = 0; array < ir->arrays.count; array++)
        {
            const ir::array_constant_t &row = ir->arrays.data[array];
            uint64_t *leaves = ir->leaves.data + row.first_leaf;
            bool apart = ir::held_apart(ir, row.element);
            rows = apart && row.length == 3 && leaves[2] == ir::CONSTANT_ZERO ? leaves : rows;
            cells = apart && row.length == 2 && leaves[0] == ir::CONSTANT_ZERO ? leaves : cells;
        }
        PYCO_SCRIPT_REQUIRE(context, units != nullptr && grid != nullptr && empty != nullptr && rows != nullptr && cells != nullptr);
        ir::structure_constant_t *first = &ir->constants.data[rows[0]];
        ir::constant_reference_t *element = &ir->constant_references.data[grid->first_reference];
        ir::structure_constant_t *choice = _marked(ir, FORM | ir::CONSTANT_WHOLE, ir::CONSTANT_WHOLE, 1);
        PYCO_SCRIPT_REQUIRE(context, choice != nullptr && ir::structure(ir, choice->type).kind == ir::structure_kind_t::enumeration && ir->leaves.data[choice->first_leaf] == 0);
        const ir::map_constant_t &named = ir->maps.data[ir->maps.count - 1];
        switch (trial.broken)
        {
        case broken_t::none:
            break;
        case broken_t::leaf_past:
            rows[1] = ir->constants.count;
            break;
        case broken_t::leaf_type:
            // Made before the table and not all zero, so its type alone is wrong.
            PYCO_SCRIPT_REQUIRE(context, units->first_leaf <= static_cast<uint64_t>(rows - ir->leaves.data));
            rows[1] = static_cast<uint64_t>(units - ir->constants.data);
            break;
        case broken_t::leaf_zeros:
            PYCO_SCRIPT_REQUIRE(context, empty->first_leaf <= static_cast<uint64_t>(cells - ir->leaves.data));
            cells[0] = static_cast<uint64_t>(empty - ir->constants.data);
            break;
        case broken_t::leaf_later:
        {
            // LATE's row, the last constant of the type.
            uint32_t late = static_cast<uint32_t>(rows[0]);
            for (uint32_t constant = late; constant < ir->constants.count; constant++)
            {
                late = ir::same(ir->constants.data[constant].type, first->type) ? constant : late;
            }
            PYCO_SCRIPT_REQUIRE(context, ir->constants.data[late].first_leaf > static_cast<uint64_t>(rows - ir->leaves.data));
            rows[1] = late;
            break;
        }
        case broken_t::value_past:
            ir->leaves.data[named.first_leaf + 1] = ir->constants.count;
            break;
        case broken_t::repeated_missing:
            units->marks &= ~(ir::CONSTANT_REPEATED | ir::CONSTANT_FILLED);
            break;
        case broken_t::repeated_struct:
            first->marks |= ir::CONSTANT_REPEATED | ir::CONSTANT_FILLED;
            break;
        case broken_t::filled_missing:
            units->marks &= ~ir::CONSTANT_FILLED;
            break;
        case broken_t::filled_over:
            grid->marks &= ~ir::CONSTANT_FILLED;
            break;
        case broken_t::filled_wrongly:
            first->marks |= ir::CONSTANT_FILLED;
            break;
        case broken_t::zeros_repeated:
            empty->marks |= ir::CONSTANT_REPEATED;
            break;
        case broken_t::zeros_filled:
            empty->marks |= ir::CONSTANT_FILLED;
            break;
        case broken_t::element_zero:
            element->constant = ir::CONSTANT_ZERO;
            break;
        case broken_t::element_leaf:
            element->leaf++;
            break;
        case broken_t::past_and_whole:
            units->marks |= ir::CONSTANT_PAST;
            break;
        case broken_t::copied_unjudged:
            units->marks &= ~ir::CONSTANT_WHOLE;
            break;
        case broken_t::judged_whole:
            // A row's cells, 300 scalars listed.
            ir->constants.data[ir->constant_references.data[first->first_reference].constant].marks |= ir::CONSTANT_WHOLE;
            break;
        case broken_t::judged_caseless:
            ir->leaves.data[choice->first_leaf] = 2;
            break;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        // The program's tables, then each function, whose copies hold what they read.
        ir::verified_t verified = ir::verify_program(ir, &message);
        for (uint32_t function = 0; verified == ir::verified_t::held && function < ir->functions.count; function++)
        {
            verified = ir::verify(ir, function, &message);
        }
        bool right = verified == (trial.broken == broken_t::none ? ir::verified_t::held : ir::verified_t::violated);
        if (!right)
        {
            printf("%s: verified %u, %.*s\n", trial.name, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&message.bytes);
        destroy(&built);
        core::destroy(&text.bytes);
    }
}

void a_types_parts_apart_are_what_it_holds(test::context_t *context)
{
    // `parts_apart` (005/06 R36): a field or an element past CONSTANT_INLINE_BYTES is a node beside its holder's, so a
    // constant of the holder isn't whole in its own. A fixed array of no element holds none, whatever its element is.
    // Its values are all zeros, so no program's code shows the mark: it is read here.
    const char *const TEXT = "row :: struct { cells [300]int }\n\nof :: function(&empty [0]row, &pair [2]row, &few [2]int) int {\n    return empty.length() + pair.length() + few[0]\n}\n\n"
                             "main :: function() int {\n    return 0\n}\n";
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built);
    const ir::program_t *ir = &built.ir;
    uint32_t seen[4] = {}; // the array of no row, of two, those of scalars, and the struct
    for (uint32_t index = 0; index < ir->structures.count; index++)
    {
        const ir::structure_t &row = ir->structures.data[index];
        bool fixed = row.kind == ir::structure_kind_t::fixed;
        bool rows = fixed && ir::held_apart(ir, ir->fields.data[row.first_field]);
        bool apart = fixed ? rows && row.length != 0 : row.kind == ir::structure_kind_t::structure;
        seen[rows ? (row.length == 0 ? 0 : 1) : fixed ? 2 : 3]++;
        if (row.parts_apart != apart)
        {
            printf("structure %u, kind %u, of %u elements: its parts apart %u\n", index, static_cast<uint32_t>(row.kind), row.length, static_cast<uint32_t>(row.parts_apart));
        }
        PYCO_SCRIPT_CHECK(context, row.parts_apart == apart);
    }
    PYCO_SCRIPT_CHECK(context, seen[0] == 1 && seen[1] == 1 && seen[2] == 2 && seen[3] == 1);
    destroy(&built);
}

void the_dump_shows_large_constants(test::context_t *context)
{
    // A constant copied where it stands is written with its form beside its number, and that it is held whole; one
    // that holds itself with neither.
    const char *const FORMS[] = {
        "TABLE :: [300]unit{}\n\nmain :: function() int {\n    at := 3\n    return TABLE[at].x\n}\n",
        "TABLE :: [300]int{}\n\nmain :: function() int {\n    at := 3\n    return TABLE[at]\n}\n",
        "state :: struct {\n    units [300]unit,\n    n int = 3,\n}\n\nSTATE :: state{}\n\nof :: function(&held state) int {\n    return held.n\n}\n\nmain :: function() int {\n    return of(STATE)\n}\n",
        "TABLE :: made(5)\n\nmain :: function() int {\n    at := 3\n    return TABLE.cells[at]\n}\n",
    };
    const char *const MARKS[] = {" repeated whole", " zeros whole", " filled whole", ""};
    for (uint32_t form = 0; form < 4; form++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(ROWS)) && core::append(&text, core::text(FORMS[form])) && core::push(&text.bytes, '\0'));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, built.built && ir_dump(&built, &out) && core::push(&out.bytes, '\0'));
        const char *entry = strstr(out.bytes.data, " main (");
        const char *copied = entry != nullptr ? strstr(entry, "copy_constant ") : nullptr;
        const char *number = copied != nullptr ? strstr(copied, ", constant ") : nullptr;
        bool right = number != nullptr;
        if (right)
        {
            number += strlen(", constant ");
            number += strspn(number, "0123456789");
            right = strncmp(number, MARKS[form], strlen(MARKS[form])) == 0 && number[strlen(MARKS[form])] == '\n';
        }
        if (!right)
        {
            printf("a constant's marks, form %u, not `%s`:\n%s\n", form, MARKS[form], entry != nullptr ? entry : out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&out.bytes);
        destroy(&built);
        core::destroy(&text.bytes);
    }
}
