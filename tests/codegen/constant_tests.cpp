// tests/codegen/constant_tests.cpp - a struct constant held by its structure (plans/005-data 06 R36, AQ179): a field
// whose type is past CONSTANT_INLINE_BYTES (1,024) a node of its own, each model value's once, through the IR, the
// block and every run.

#include "cases.h"
#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // `s1` two ints of `first` and `second` by default, `s_k` two of `s_(k-1)`, and `main` reading a leaf of
    // `s_k{}`: so `s_k` is 2^k ints, and each level from `s10`, whose fields `s9` are 2,048 bytes, holds its fields as
    // nodes.
    void _nested_text(core::string_builder_t *text, uint32_t levels, int first, int second)
    {
        char line[160];
        snprintf(line, sizeof(line), "s1 :: struct { a int = %d, b int = %d }\n\n", first, second);
        bool made = core::append(text, core::text(line));
        for (uint32_t level = 2; level <= levels && made; level++)
        {
            snprintf(line, sizeof(line), "s%u :: struct { a s%u, b s%u }\n\n", level, level - 1, level - 1);
            made = core::append(text, core::text(line));
        }
        snprintf(line, sizeof(line), "main :: function() int {\n    x := s%u{}\n    return x", levels);
        made = made && core::append(text, core::text(line));
        for (uint32_t level = 1; level < levels && made; level++)
        {
            made = core::append(text, core::text(level % 2 == 0 ? ".a" : ".b"));
        }
        made = made && core::append(text, core::text(".b\n}\n"));
        PYCO_SCRIPT_ASSERT(made, "the nested program's text");
    }

    struct _held_t
    {
        uint32_t leaves;    // the IR's
        uint32_t constants; // the IR's
        uint32_t block;     // the block's bytes
        bool generated;
    };

    _held_t _held(test::context_t *context, const char *text)
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        _held_t held = {.leaves = built.ir.leaves.count, .constants = built.ir.constants.count, .block = 0, .generated = false};
        bytecode::verified_program_t program = {};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        held.generated = built.built && generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated;
        held.block = held.generated ? bytecode::program(&program)->size : 0;
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
        return held;
    }
} // namespace

void nested_defaults_are_held_by_their_nodes(test::context_t *context)
{
    // AQ179's shape: `s_k{}` of a non-zero default doubled the IR's leaves and the block's bytes with each level
    // (1,048,576 leaves and 4,195,136 bytes at 20). Held by its nodes (R36), each level past `s9` adds a node of two
    // references and none of its own leaves: the leaves stay those of `s9`'s node, and the block grows by a node's few
    // words a level.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    const uint32_t LEVELS[] = {10, 12, 16, 22};
    _held_t held[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
    {
        core::clear(&text.bytes);
        _nested_text(&text, LEVELS[index], 1, 2);
        PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, '\0'));
        held[index] = _held(context, text.bytes.data);
        PYCO_SCRIPT_CHECK(context, held[index].generated);
        printf("nested defaults at %u levels: %u leaves, %u struct constants, a block of %u bytes\n", LEVELS[index], held[index].leaves, held[index].constants, held[index].block);
    }
    for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
    {
        PYCO_SCRIPT_CHECK(context, held[index].leaves == held[0].leaves);
        PYCO_SCRIPT_CHECK(context, held[index].constants <= held[0].constants + (LEVELS[index] - LEVELS[0]));
        PYCO_SCRIPT_CHECK(context, held[index].block <= held[0].block + 64 * (LEVELS[index] - LEVELS[0]));
    }
    core::destroy(&text.bytes);
}

void nested_constants_run_alike(test::context_t *context)
{
    // R36's nodes run alike on the IR interpreter, the evaluator and the VM, at O0 and optimized: a nested default past
    // the inline bytes, read at a leaf of each half; one value two fields hold; an enum whose large case is not its
    // value (a zero run past its small case); an optional of a large struct, empty and not; and a copy written over an
    // older value, whose node's zero run must be written, not left.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    _nested_text(&text, 11, 3, 5);
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, '\0'));
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "a nested default of eleven levels"));
    core::destroy(&text.bytes);
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"one value two fields hold",
         "wide :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8 }\n\nrow :: struct { a wide, b wide, c wide, d wide }\n\nblock :: struct { a row, b row, c row, d row, e row }\n\n"
         "pair :: struct { left block, right block }\n\nmain :: function() (int64, int64) {\n    p := pair{}\n    return p.left.e.d.h, p.right.a.a.a\n}\n"},
        {"an enum's large case not its value",
         "wide :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8 }\n\nrow :: struct { a wide, b wide, c wide, d wide }\n\nblock :: struct { a row, b row, c row, d row, e row }\n\n"
         "shape :: enum { dot, big(inside block) }\n\nholder :: struct { s shape = shape.dot, n int = 9 }\n\n"
         "main :: function() (int, bool) {\n    h := holder{}\n    h = holder { .s = shape.big(block{}), .n = 1 }\n    h = holder{}\n    n := match h.s {\n        .dot => h.n\n        .big(inside) => int(inside.a.a.a)\n    }\n    return n, h == holder{}\n}\n"},
        {"an optional of a large struct",
         "wide :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8 }\n\nrow :: struct { a wide, b wide, c wide, d wide }\n\nblock :: struct { a row, b row, c row, d row, e row }\n\n"
         "holder :: struct { full ?block = block{}, empty ?block, n int = 4 }\n\nmain :: function() (int64, bool, int) {\n    h := holder{}\n    return (h.full ?? block{}).c.c.c, h.empty == none, h.n\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
    // A whole write over a larger case, seen: an enum of int32s with no padding, each case holding a payload, is a
    // plain record, compared by its bytes (a case of no payload is never plain), so a zero run left unwritten past its
    // small case makes `h == make(false)` false where every oracle says true.
    // The copy lands on bytes the larger case wrote where its temporary slot is reused, and the value it is compared
    // with must not come through the same slot, or both carry the same bytes: `make(false)`'s comes from a frame of its
    // own, zeroed at its entry.
    core::string_builder_t plain = {.bytes = {.allocator = context->allocator}};
    bool made = core::append(&plain, core::text("narrow :: struct {"));
    char field[32];
    for (uint32_t index = 0; index < 260 && made; index++)
    {
        snprintf(field, sizeof(field), "%s f%u int = %u", index == 0 ? "" : ",", index, index + 1);
        made = core::append(&plain, core::text(field));
    }
    made = made && core::append(&plain, core::text(" }\n\nshape :: enum { small(v int), big(inside narrow) }\n\nholder :: struct { s shape = shape.small(3), n int = 9 }\n\n"
                                                   "make :: function(big bool) holder {\n    if big {\n        return holder { .s = shape.big(narrow{}), .n = 9 }\n    }\n    return holder{}\n}\n\n"
                                                   "main :: function() bool {\n    h := holder{}\n    h = holder { .s = shape.big(narrow{}), .n = 9 }\n    h = holder{}\n    same := h == make(false)\n"
                                                   "    for i in 0 ..< 4 {\n        made := make(i % 2 == 0)\n        same = same && (i % 2 == 0 || made == make(false))\n"
                                                   "        chosen := if i % 2 == 0 then holder { .s = shape.big(narrow{}), .n = 9 } else holder{}\n"
                                                   "        same = same && (i % 2 == 0 || chosen == make(false))\n    }\n    return same\n}\n")) &&
           core::append_byte(&plain, '\0');
    PYCO_SCRIPT_REQUIRE(context, made);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, plain.bytes.data, "a whole write over a plain enum's larger case"));
    core::destroy(&plain.bytes);
}

void the_deepest_nodes_copy_whole(test::context_t *context)
{
    // The stack case: a chain of nodes as deep as a type nests (E9918's 64), each level past the inline bytes, so a
    // copy of the deepest constant walks a node a level: `d1` 129 int64s (1,032 bytes), `d_k` `d_(k-1)` and an int, to
    // `d64`.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool made = core::append(&text, core::text("d1 :: struct {"));
    char line[160];
    for (uint32_t field = 0; field < 129 && made; field++)
    {
        snprintf(line, sizeof(line), "%s f%u int64 = %u", field == 0 ? "" : ",", field, field + 1);
        made = core::append(&text, core::text(line));
    }
    made = made && core::append(&text, core::text(" }\n\n"));
    for (uint32_t level = 2; level <= 64 && made; level++)
    {
        snprintf(line, sizeof(line), "d%u :: struct { inner d%u, n int = %u }\n\n", level, level - 1, level);
        made = core::append(&text, core::text(line));
    }
    made = made && core::append(&text, core::text("main :: function() (int64, int) {\n    x := d64{}\n    return x"));
    for (uint32_t level = 2; level <= 64 && made; level++)
    {
        made = core::append(&text, core::text(".inner"));
    }
    made = made && core::append(&text, core::text(".f32, x.inner.n\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, made);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "nodes 64 deep"));
    core::destroy(&text.bytes);
}

namespace
{
    // `big`, three int64s and four `part`s of 33 (1,080 bytes), past the inline bytes, so an array of it is built by
    // code (R36).
    const char _BIG[] = "part :: struct { a int64 = 1, b int64 = 2, c int64 = 3, d int64 = 4, e int64 = 5, f int64 = 6, g int64 = 7, h int64 = 8, i int64 = 9, j int64 = 10, k int64 = 11, "
                        "l int64 = 12, m int64 = 13, n int64 = 14, o int64 = 15, p int64 = 16, q int64 = 17, r int64 = 18, s int64 = 19, t int64 = 20, u int64 = 21, v int64 = 22, "
                        "w int64 = 23, x int64 = 24, y int64 = 25, z int64 = 26, aa int64 = 27, ab int64 = 28, ac int64 = 29, ad int64 = 30, ae int64 = 31, af int64 = 32, ag int64 = 33 }\n\n"
                        "big :: struct { a int64 = 1, b int64 = 2, c int64 = 3, w part, x part, y part, z part }\n\n";

    // The IR's instructions in all its functions.
    uint32_t _instructions(test::context_t *context, const char *text)
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        uint32_t count = 0;
        for (uint32_t function = 0; built.built && function < built.ir.functions.count; function++)
        {
            count += built.ir.functions.data[function].instructions.count;
        }
        PYCO_SCRIPT_CHECK(context, built.built);
        destroy(&built);
        return count;
    }
} // namespace

void constants_holding_wide_arrays_are_built_once(test::context_t *context)
{
    // An array of elements past the inline bytes is no program array (R36): code builds it where it is used, each
    // model value once a use, every further place a counted copy. `A1 :: [big{}, big{}]`, `A2 :: [A1, A1]`, and so on:
    // the model holds k values and the IR builds k arrays, never 2^k pushes, so its instructions grow by a few a level.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    const uint32_t LEVELS[] = {2, 6, 12};
    uint32_t counts[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
    char line[160];
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
    {
        core::clear(&text.bytes);
        bool made = core::append(&text, core::text(_BIG)) && core::append(&text, core::text("A1 :: [big{}, big{}]\n\n"));
        for (uint32_t level = 2; level <= LEVELS[index] && made; level++)
        {
            snprintf(line, sizeof(line), "A%u :: [A%u, A%u]\n\n", level, level - 1, level - 1);
            made = core::append(&text, core::text(line));
        }
        snprintf(line, sizeof(line), "main :: function() int {\n    x := A%u\n    return x.length()\n}\n", LEVELS[index]);
        made = made && core::append(&text, core::text(line)) && core::append_byte(&text, '\0');
        PYCO_SCRIPT_REQUIRE(context, made);
        counts[index] = _instructions(context, text.bytes.data);
        printf("wide arrays nested %u deep: %u IR instructions\n", LEVELS[index], counts[index]);
    }
    // Linear: the step from 6 to 12 levels at most twice the step from 2 to 6 per level, and far from doubling.
    uint32_t early = (counts[1] - counts[0]) / (LEVELS[1] - LEVELS[0]);
    uint32_t late = (counts[2] - counts[1]) / (LEVELS[2] - LEVELS[1]);
    PYCO_SCRIPT_CHECK(context, counts[1] > counts[0] && late <= 2 * early + 2);
    core::destroy(&text.bytes);
}

void an_empty_wide_array_is_a_program_array(test::context_t *context)
{
    // AQ180 (a): an empty array holds no element's bytes, so it is a program array whatever its element, and a default
    // holding one stays one constant, as one of a small element does: `holder{}` builds in as many IR instructions with
    // an empty `[]big` (1,080 bytes an element) as with an empty `[]part` (264), and runs alike.
    const char *const bodies[2] = {"holder :: struct { items []big = []big{}, n int = 3 }\n\nmain :: function() int {\n    h := holder{}\n    return h.items.length() + h.n\n}\n",
                                   "holder :: struct { items []part = []part{}, n int = 3 }\n\nmain :: function() int {\n    h := holder{}\n    return h.items.length() + h.n\n}\n"};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    uint32_t counts[2] = {};
    for (uint32_t index = 0; index < 2; index++)
    {
        core::clear(&text.bytes);
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(_BIG)) && core::append(&text, core::text(bodies[index])) && core::append_byte(&text, '\0'));
        counts[index] = _instructions(context, text.bytes.data);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, index == 0 ? "an empty wide array in a default" : "an empty array of a small element in a default"));
    }
    printf("an empty array in a default: %u IR instructions of a wide element, %u of a small one\n", counts[0], counts[1]);
    PYCO_SCRIPT_CHECK(context, counts[0] == counts[1]);
    core::destroy(&text.bytes);
}

void wide_arrays_run_alike(test::context_t *context)
{
    // Each kind R36 builds by code, on the interpreter, the evaluator and the VM, at O0 and optimized: a literal in a
    // body, a `::` constant used, a struct's default holding one, an enum's payload holding one, an optional's, and an
    // outer array's element.
    struct program_row_t
    {
        const char *name;
        const char *body;
    };
    static const program_row_t PROGRAMS[] = {
        {"a literal in a body", "main :: function() (int64, int) {\n    items := [big{}, big{}]\n    return items[1].c, items.length()\n}\n"},
        {"a constant used", "PAIR :: [big{}, big{}]\n\nmain :: function() (int64, int) {\n    p := PAIR\n    q := PAIR\n    q[0] = big { .a = 40 }\n    return p[0].a + q[0].a, p.length()\n}\n"},
        {"a struct's default holding one", "holder :: struct { items []big = [big{}, big{}], n int = 3 }\n\nmain :: function() (int64, int) {\n    h := holder{}\n    return h.items[1].b, h.n\n}\n"},
        {"an enum's payload holding one",
         "bag :: enum { empty, full(items []big) }\n\nmain :: function() int {\n    b := bag.full([big{}, big{}])\n    return match b {\n        .empty => 0\n        .full(items) => items.length()\n    }\n}\n"},
        {"an optional's payload holding one", "keeper :: struct { maybe ?[]big = [big{}, big{}] }\n\nmain :: function() int {\n    k := keeper{}\n    return (k.maybe ?? []big{}).length()\n}\n"},
        {"an outer array's element", "NESTED :: [[big{}], [big{}, big{}]]\n\nmain :: function() (int64, int) {\n    n := NESTED\n    return n[1][1].c, n.length()\n}\n"},
    };
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        core::clear(&text.bytes);
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(_BIG)) && core::append(&text, core::text(PROGRAMS[index].body)) && core::append_byte(&text, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, PROGRAMS[index].name));
    }
    core::destroy(&text.bytes);
}
