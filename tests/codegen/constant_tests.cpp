// tests/codegen/constant_tests.cpp - a struct constant held by its structure (plans/005-data 06 R36, AQ179): a field
// whose type is past CONSTANT_INLINE_BYTES (1,024) a node of its own, each model value's once, through the IR, the
// block and every run.

#include "../ir/constant_forms.h"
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
        uint32_t members;   // the checker's model's, its values' members (R37)
        uint32_t leaves;    // the IR's
        uint32_t constants; // the IR's
        uint32_t block;     // the block's bytes
        bool generated;
    };

    _held_t _held(test::context_t *context, const char *text)
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        _held_t held = {.members = built.model.members.count, .leaves = built.ir.leaves.count, .constants = built.ir.constants.count, .block = 0, .generated = false};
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
        // A level's record (four words), its two fields, its node (five words) and the node's two references (three
        // words each): 17 words.
        PYCO_SCRIPT_CHECK(context, held[index].block <= held[0].block + 17 * 4 * (LEVELS[index] - LEVELS[0]));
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

namespace
{
    // `s1 :: struct { a int = 1, b int = 2 }`, `s_k` two of `s_(k-1)`, then `holders` holder types, `holder_j ::
    // struct { maybe ?s_k, n int = j }`, and `main` summing each `holder_j{}`'s `n` and whether its `maybe` is `none`.
    void _holders_text(core::string_builder_t *text, uint32_t levels, uint32_t holders)
    {
        char line[200];
        bool made = core::append(text, core::text("s1 :: struct { a int = 1, b int = 2 }\n\n"));
        for (uint32_t level = 2; level <= levels && made; level++)
        {
            snprintf(line, sizeof(line), "s%u :: struct { a s%u, b s%u }\n\n", level, level - 1, level - 1);
            made = core::append(text, core::text(line));
        }
        for (uint32_t holder = 1; holder <= holders && made; holder++)
        {
            snprintf(line, sizeof(line), "holder%u :: struct { maybe ?s%u, n int = %u }\n\n", holder, levels, holder);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("main :: function() int {\n    total := 0\n"));
        for (uint32_t holder = 1; holder <= holders && made; holder++)
        {
            snprintf(line, sizeof(line), "    h%u := holder%u{}\n    total += h%u.n + (if h%u.maybe == none then 1 else 0)\n", holder, holder, holder, holder);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("    return total\n}\n")) && core::append_byte(text, '\0');
        PYCO_SCRIPT_ASSERT(made, "the holders' program text");
    }
} // namespace

void empty_optionals_are_zero_runs(test::context_t *context)
{
    // AQ181: an empty optional of a struct past the inline bytes, in a constant that is not zero, is a zero reference
    // in the IR and a zero run in the block, never its payload's zeros: over k the IR's struct constants stay as they
    // are and the block grows by a few words a level (at 06-2a-b, 16,385 struct constants and a block of 16,778,208
    // bytes at k 22); over n holders the block grows by one holder's few words each. Each runs alike.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    const uint32_t LEVELS[] = {10, 14, 18, 22};
    _held_t held[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
    {
        core::clear(&text.bytes);
        _holders_text(&text, LEVELS[index], 1);
        held[index] = _held(context, text.bytes.data);
        PYCO_SCRIPT_CHECK(context, held[index].generated);
        printf("an empty optional at %u levels: %u leaves, %u struct constants, a block of %u bytes\n", LEVELS[index], held[index].leaves, held[index].constants, held[index].block);
    }
    for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(LEVELS); index++)
    {
        PYCO_SCRIPT_CHECK(context, held[index].constants == held[0].constants && held[index].leaves == held[0].leaves);
        PYCO_SCRIPT_CHECK(context, held[index].block <= held[0].block + 64 * (LEVELS[index] - LEVELS[0]));
    }
    const uint32_t HOLDERS[] = {1, 4, 16};
    _held_t many[PYCO_SCRIPT_COUNT_OF(HOLDERS)] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(HOLDERS); index++)
    {
        core::clear(&text.bytes);
        _holders_text(&text, 18, HOLDERS[index]);
        many[index] = _held(context, text.bytes.data);
        PYCO_SCRIPT_CHECK(context, many[index].generated);
        printf("%u holders of an empty optional at 18 levels: a block of %u bytes\n", HOLDERS[index], many[index].block);
    }
    // Each holder past the first adds its node, its optional's and its code: at most 512 bytes.
    PYCO_SCRIPT_CHECK(context, many[2].block <= many[0].block + 512 * (HOLDERS[2] - HOLDERS[0]));
    core::clear(&text.bytes);
    _holders_text(&text, 11, 2);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "holders of an empty optional past the inline bytes"));
    PYCO_SCRIPT_CHECK(context, runs_alike(context, "s1 :: struct { a int = 1, b int = 2 }\n\ns2 :: struct { a s1, b s1 }\n\ns3 :: struct { a s2, b s2 }\n\ns4 :: struct { a s3, b s3 }\n\n"
                                                   "s5 :: struct { a s4, b s4 }\n\ns6 :: struct { a s5, b s5 }\n\ns7 :: struct { a s6, b s6 }\n\ns8 :: struct { a s7, b s7 }\n\n"
                                                   "s9 :: struct { a s8, b s8 }\n\nholder :: struct { maybe ?s9, n int = 4 }\n\n"
                                                   "main :: function() (int, bool) {\n    h := holder{}\n    h.maybe = s9{}\n    full := (h.maybe ?? s9{}).b.a.a.a.a.a.a.a.b\n"
                                                   "    h = holder{}\n    return full + h.n, h.maybe == none\n}\n",
                                          "an empty optional's run written over a full one"));
    core::destroy(&text.bytes);
}

namespace
{
    // R37's first product: `t` of `fields` int fields, each 1 by default, and `count` literals `t { .f0 = i }` in
    // `main`, each a constant of its own.
    void _literals_text(core::string_builder_t *text, uint32_t count, uint32_t fields)
    {
        char line[96];
        bool made = core::append(text, core::text("t :: struct {"));
        for (uint32_t field = 0; field < fields && made; field++)
        {
            snprintf(line, sizeof(line), "%s f%u int = 1", field == 0 ? "" : ",", field);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text(" }\n\nmain :: function() int {\n    total := 0\n"));
        for (uint32_t index = 0; index < count && made; index++)
        {
            snprintf(line, sizeof(line), "    x%u := t { .f0 = %u }\n    total = (total + x%u.f0) & 65535\n", index, index + 2, index);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("    return total\n}\n")) && core::append_byte(text, '\0');
        PYCO_SCRIPT_ASSERT(made, "the literals' program text");
    }

    // R37's second: `A` a constant array of `elements` ints, and `count` constants of its slices, `S_i :: A[0 ..<
    // elements - i]`, folded where a constant is required, each a constant array of its own, read in `main`.
    void _slices_text(core::string_builder_t *text, uint32_t count, uint32_t elements)
    {
        char line[96];
        bool made = core::append(text, core::text("A :: ["));
        for (uint32_t element = 0; element < elements && made; element++)
        {
            snprintf(line, sizeof(line), "%s%u", element == 0 ? "" : ", ", element + 1);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("]\n\n"));
        for (uint32_t index = 0; index < count && made; index++)
        {
            snprintf(line, sizeof(line), "S%u :: A[0 ..< %u]\n\n", index, elements - index);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("main :: function() int {\n    total := 0\n"));
        for (uint32_t index = 0; index < count && made; index++)
        {
            snprintf(line, sizeof(line), "    s%u := S%u\n    total = (total + s%u[0]) & 65535\n", index, index, index);
            made = core::append(text, core::text(line));
        }
        made = made && core::append(text, core::text("    return total\n}\n")) && core::append_byte(text, '\0');
        PYCO_SCRIPT_ASSERT(made, "the slices' program text");
    }
} // namespace

void literals_and_slices_cost_their_product(test::context_t *context)
{
    // R37: a struct literal's fold holds a member for each field of its type, and a constant array's slice its kept
    // elements, each what its run writes; neither shares across literals or slices, by ruling. So n literals of an
    // F-field type cost n·F in the model's members, the IR's leaves and the block's bytes, and n slices of an
    // L-element array n·L in the members and the bytes: doubling either size at most doubles each, and no more.
    struct shape_t
    {
        const char *name;
        void (*write)(core::string_builder_t *, uint32_t, uint32_t);
        bool leaves; // whether the IR's struct constants' leaves are a measure (a slice's elements are an array's)
    };
    static const shape_t SHAPES[] = {{"literals", _literals_text, true}, {"slices", _slices_text, false}};
    // (n, F): the base, n doubled, F doubled.
    static const uint32_t SIZES[3][2] = {{16, 64}, {32, 64}, {16, 128}};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const shape_t &shape : SHAPES)
    {
        _held_t held[3] = {};
        for (uint32_t index = 0; index < 3; index++)
        {
            core::clear(&text.bytes);
            shape.write(&text, SIZES[index][0], SIZES[index][1]);
            held[index] = _held(context, text.bytes.data);
            PYCO_SCRIPT_CHECK(context, held[index].generated);
            printf("%s, n %u of %u: %u model members, %u IR leaves, a block of %u bytes\n", shape.name, SIZES[index][0], SIZES[index][1], held[index].members, held[index].leaves, held[index].block);
        }
        for (uint32_t index = 1; index < 3; index++)
        {
            // At most twice the base's, and a tenth more for what each program holds besides.
            PYCO_SCRIPT_CHECK(context, 10 * uint64_t{held[index].members} <= 22 * uint64_t{held[0].members});
            PYCO_SCRIPT_CHECK(context, 10 * uint64_t{held[index].block} <= 22 * uint64_t{held[0].block});
            PYCO_SCRIPT_CHECK(context, !shape.leaves || 10 * uint64_t{held[index].leaves} <= 22 * uint64_t{held[0].leaves});
        }
    }
    core::destroy(&text.bytes);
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
    uint32_t _instructions(test::context_t *context, const char *text, const ir::whole_limits_t &whole = {})
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built, whole);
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
    // An array of elements past the inline bytes is the program's own (006/05 R16), whose code reads it in as many
    // instructions however deep it nests; and, past what the program may hold whole, one code builds where it is used,
    // each model value once a use, every further place a counted copy (005/06 R36). `A1 :: [big{}, big{}]`,
    // `A2 :: [A1, A1]`, and so on: the model holds k values and the IR builds k arrays, never 2^k pushes, so its
    // instructions grow by a few a level.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    const uint32_t LEVELS[] = {2, 6, 12};
    uint32_t counts[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
    uint32_t held[PYCO_SCRIPT_COUNT_OF(LEVELS)] = {};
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
        held[index] = _instructions(context, text.bytes.data);
        counts[index] = _instructions(context, text.bytes.data, {.alone = 0, .base = 0, .total = 1, .walk = 0});
        printf("wide arrays nested %u deep: %u IR instructions held whole, %u built by code\n", LEVELS[index], held[index], counts[index]);
    }
    PYCO_SCRIPT_CHECK(context, held[1] == held[0] && held[2] == held[0] && held[0] < counts[0]);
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

void empty_strings_and_arrays_are_zero_words(test::context_t *context)
{
    // Rule 1 (06-2b): in a constant's bytes and a program array's elements an empty string's or array's word is 0 and
    // any other one's its index plus 1, every translation leaving 0 as 0. Empty ones beside ones that are not, in a
    // holder within the inline bytes, in one past them (its fields in a node), and as elements of constant arrays,
    // copied, written and compared, on every engine.
    struct program_row_t
    {
        const char *name;
        const char *body;
    };
    static const program_row_t PROGRAMS[] = {
        {"a holder within the inline bytes",
         "holder :: struct { a string = \"\", b string = \"xy\", c []int = []int{}, d []int = [1, 2], e int = 3 }\n\n"
         "main :: function() (int, int, int, bool, bool) {\n    h := holder{}\n    k := h\n    k.a += \"z\"\n    k.c = [4]\n"
         "    return h.a.length() + h.b.length(), h.c.length() + k.c.length(), k.a.length() + h.d.length() + h.e, h == holder{}, k == holder{}\n}\n"},
        {"a holder past the inline bytes",
         "holder :: struct { pad big, a string = \"\", b string = \"xy\", c []int = []int{}, d []int = [1, 2] }\n\n"
         "main :: function() (int, int, int64, bool) {\n    h := holder{}\n    k := h\n    k.a += \"z\"\n"
         "    return h.a.length() + h.b.length() + k.a.length(), h.c.length() + h.d.length(), h.pad.x.ag, h == holder{}\n}\n"},
        {"constant arrays of them",
         "NAMES :: [\"\", \"ab\", \"\"]\n\nLISTS :: [[]int{}, [1, 2], []int{}]\n\n"
         "main :: function() (int, int, int, bool) {\n    n := NAMES\n    l := LISTS\n"
         "    return n[0].length() + n[1].length() + n[2].length(), l[0].length() + l[1].length() + l[2].length(), n.length() + l.length(), n[0] == n[2]\n}\n"},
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

void wide_arrays_run_alike(test::context_t *context)
{
    // Each place an array of elements past the inline bytes stands in, held whole (006/05 R16) and built by code past
    // what the program may hold (005/06 R36), on the interpreter, the evaluator and the VM, at O0 and optimized: a
    // literal in a body, a `::` constant used, a struct's default holding one, an enum's payload holding one, an
    // optional's, and an outer array's element.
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
        // A fixed array of an element holding one (06-2b, R35): the element built once, its array the run's, and every
        // place filled from it, each retaining it.
        {"a fixed array filled with an element holding one", "holder :: struct { items []big = [big{}], n int = 1 }\n\nmain :: function() (int, int64) {\n    cells := [100]holder{}\n    return cells[50].items.length() + cells[99].n, cells[7].items[0].b\n}\n"},
    };
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        core::clear(&text.bytes);
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(_BIG)) && core::append(&text, core::text(PROGRAMS[index].body)) && core::append_byte(&text, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, PROGRAMS[index].name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, {.alone = 0, .base = 0, .total = 1, .walk = 0}, PROGRAMS[index].name));
    }
    core::destroy(&text.bytes);
}

void large_constants_run_alike(test::context_t *context)
{
    // Every form of ir/constant_forms.h on the interpreter, the evaluator and the VM, at O0 and optimized: held whole,
    // and made by code under a ceiling of a byte.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const constant_forms::form_t &form : constant_forms::FORMS)
    {
        core::clear(&text.bytes);
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(constant_forms::ROWS)) && core::append(&text, core::text(form.text)) && core::append_byte(&text, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, form.name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, {.alone = 0, .base = 0, .total = 1, .walk = 0}, form.name));
    }
    core::destroy(&text.bytes);
}

// `holder` with `count` fields of `type` beside its `n`, a constant of it `HELD`, and `main`.
static bool _holder_of(core::string_builder_t *text, uint32_t count, const char *type, const char *main)
{
    core::clear(&text->bytes);
    bool written = core::append(text, core::text("holder :: struct {\n    n int = 4,\n"));
    for (uint32_t field = 0; field < count && written; field++)
    {
        written = core::append(text, core::text("    cells")) && core::append_unsigned(text, field) && core::append_byte(text, ' ') && core::append(text, core::text(type)) && core::append(text, core::text(",\n"));
    }
    return written && core::append(text, core::text("}\n\nHELD :: holder{}\n\nof :: function(&held holder) int {\n    return held.n\n}\n\n")) && core::append(text, core::text(main)) && core::append_byte(text, '\0');
}

void a_programs_bound_holds_parts_of_no_scalar(test::context_t *context)
{
    // AQ136, AQ653: a program's block is within codegen's bound of its bytes, which decides whether a plain form is
    // generated to be judged by the limits. A constant of many parts with no scalar, for which the IR holds no leaf and
    // no reference: past the inline bytes each a run of zeros of its node, within them the node's own bytes. Nothing is
    // held whole beside the nodes, so nothing else is counted for them. As many parts as take the bound well past what
    // it allows for the rest of a program, and no more, so that a walk that reads them over again still ends.
    const uint32_t FIELDS[] = {1500, 40};
    const char *const TYPES[] = {"[1100][0]int", "[1000][0]int"};
    const uint32_t LEAST[] = {12 * FIELDS[0], 1000 * FIELDS[1]};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (uint32_t which = 0; which < 2; which++)
    {
        PYCO_SCRIPT_REQUIRE(context, _holder_of(&text, FIELDS[which], TYPES[which], "main :: function() int {\n    return of(HELD)\n}\n"));
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built, {.alone = 1, .base = 1, .total = 1, .walk = 0});
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir._whole_bytes == 0);
        uint64_t bound = codegen::program_bytes_bound(&built.ir, &built.registry, false);
        bytecode::verified_program_t program = {};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool generated = generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message) == codegen::generated_t::generated;
        uint32_t block = generated ? bytecode::program(&program)->size : 0;
        printf("a constant of %u parts of %s: a block of %u bytes, within %llu\n", FIELDS[which], TYPES[which], block, static_cast<unsigned long long>(bound));
        PYCO_SCRIPT_CHECK(context, generated && block > LEAST[which] && block <= bound);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    core::destroy(&text.bytes);
}

namespace
{
    // Whether `text` is generated within `maximum` bytes of block, at O0 or optimized.
    bool _fits(test::context_t *context, const char *text, bool optimized, uint64_t maximum, uint32_t *block)
    {
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        PYCO_SCRIPT_CHECK(context, built.built && (!optimized || optimize_program(&built)));
        bytecode::verified_program_t program = {};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        codegen::generated_t generated = built.built ? generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = maximum}, &program, &message) : codegen::generated_t::refused;
        PYCO_SCRIPT_CHECK(context, generated == codegen::generated_t::generated || generated == codegen::generated_t::limited);
        *block = generated == codegen::generated_t::generated ? bytecode::program(&program)->size : 0;
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
        return generated == codegen::generated_t::generated;
    }

    // The least maximum `text` is generated within, 0 when 1 MiB is not enough, and its block's bytes there.
    uint64_t _least_maximum(test::context_t *context, const char *text, bool optimized, uint32_t *block)
    {
        uint64_t low = 0; // refused, or none
        uint64_t high = uint64_t{1} << 20;
        bool fits = _fits(context, text, optimized, high, block);
        PYCO_SCRIPT_CHECK(context, fits);
        while (fits && high - low > 1)
        {
            uint32_t taken = 0;
            uint64_t middle = low + (high - low) / 2;
            (_fits(context, text, optimized, middle, &taken) ? high : low) = middle;
        }
        return fits ? high : 0;
    }
} // namespace

void whole_constants_count_at_both_levels(test::context_t *context)
{
    // E9913 (006/05 R16): a constant held by its nodes and read where it stands is in the optimized program's block
    // once more, whole, and in O0's never, so both levels count it: each program's least maximum is the same at both,
    // and at least the bytes of either block and of its whole forms. The first is held by its nodes and read whole;
    // the second is read whole by two functions, once in the block; the third's is a table's elements; the last a
    // repeated value, which both hold.
    struct counted_t
    {
        const char *name;
        const char *text;
        uint32_t whole;
    };
    static const counted_t COUNTED[] = {
        {"a constant held by its nodes", "pair :: struct {\n    first row,\n    second row,\n}\n\nPAIR :: pair { .first = made(1), .second = made(2) }\n\nmain :: function() int {\n    at := 7\n    return PAIR.first.cells[at] + PAIR.second.cells[at]\n}\n", 2408},
        {"one two functions read",
         "pair :: struct {\n    first row,\n    second row,\n}\n\nPAIR :: pair { .first = made(1), .second = made(2) }\n\nof :: function(at int) int {\n    return PAIR.first.cells[at]\n}\n\nmain :: function() int {\n    at := 7\n    return of(at) + PAIR.second.cells[at]\n}\n",
         2408},
        {"a table's elements", "TABLE :: [made(1), made(1), made(1), made(1)]\n\nmain :: function() int {\n    at := 3\n    return TABLE[at].cells[at]\n}\n", 4816},
        {"a repeated value", "TABLE :: [40][300]unit{}\n\nmain :: function() int {\n    at := 39\n    return TABLE[at][at].x\n}\n", 48000},
    };
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const counted_t &counted : COUNTED)
    {
        core::clear(&text.bytes);
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(constant_forms::ROWS)) && core::append(&text, core::text(counted.text)) && core::append_byte(&text, '\0'));
        uint64_t least[2] = {};
        uint32_t blocks[2] = {};
        for (uint32_t level = 0; level < 2; level++)
        {
            least[level] = _least_maximum(context, text.bytes.data, level == 1, &blocks[level]);
        }
        bool right = least[0] == least[1] && least[0] >= blocks[0] && least[0] >= blocks[1] && blocks[1] > counted.whole && blocks[1] < 2 * counted.whole + 8192;
        printf("%s: blocks of %u bytes at O0 and %u optimized, the least maximum %llu and %llu\n", counted.name, blocks[0], blocks[1], static_cast<unsigned long long>(least[0]), static_cast<unsigned long long>(least[1]));
        PYCO_SCRIPT_CHECK(context, right);
    }
    core::destroy(&text.bytes);
}

void a_constant_the_optimizer_drops_counts_at_both_levels(test::context_t *context)
{
    // E9913 (006/05 R16, AQ653): a constant that only a branch never taken reads is in O0's program and not in the
    // optimized one, so the optimized program's own bytes don't say what O0's take; its plain form does, generated when
    // the bound says that it may not fit. Each program's least maximum is the same at both levels: a constant of
    // scalars, and one as large of parts with none.
    const char *const TYPES[] = {"[250]int", "[1000][0]int"};
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const char *type : TYPES)
    {
        PYCO_SCRIPT_REQUIRE(context, _holder_of(&text, 40, type, "main :: function() int {\n    never := false\n    if never {\n        return of(HELD)\n    }\n    return 1\n}\n"));
        uint64_t least[2] = {};
        uint32_t blocks[2] = {};
        for (uint32_t level = 0; level < 2; level++)
        {
            least[level] = _least_maximum(context, text.bytes.data, level == 1, &blocks[level]);
        }
        printf("40 parts of %s: blocks of %u bytes at O0 and %u optimized, the least maximum %llu and %llu\n", type, blocks[0], blocks[1], static_cast<unsigned long long>(least[0]), static_cast<unsigned long long>(least[1]));
        PYCO_SCRIPT_CHECK(context, least[0] == least[1] && least[0] >= blocks[0] && blocks[0] > 40000 && blocks[1] < 8192);
    }
    core::destroy(&text.bytes);
}

namespace
{
    // One shape's compile at a length (06-2b): its tracked peak through the IR and codegen, its processor time, its
    // block's bytes and a verify of the block alone, its processor time.
    struct _by_length_t
    {
        size_t peak;
        uint64_t compile;
        uint64_t verify;
        uint32_t block;
        bool generated;
    };

    _by_length_t _compile_by_length(test::context_t *context, const char *text)
    {
        _by_length_t made = {};
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        const allocator_t *allocator = core::allocator_of(&tracking);
        uint64_t started = test::process_nanoseconds();
        built_program_t built = {};
        build_text(allocator, text, &built);
        bytecode::verified_program_t program = {};
        core::string_builder_t message = {.bytes = {.allocator = allocator}};
        diagnostics::list_t list = {.allocator = allocator};
        made.generated = built.built && codegen::generate(allocator, &built.ir, &built.registry, &list, &program, &message, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}) == codegen::generated_t::generated;
        made.compile = test::process_nanoseconds() - started;
        made.peak = tracking._peak_bytes;
        if (made.generated)
        {
            made.block = bytecode::program(&program)->size;
            bytecode::rejection_t rejection = {};
            started = test::process_nanoseconds();
            made.generated = bytecode::verify(allocator, bytecode::program(&program), &rejection) == bytecode::verified_t::accepted;
            made.verify = test::process_nanoseconds() - started;
        }
        if (!made.generated)
        {
            printf("not generated: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        bytecode::destroy(&program);
        diagnostics::destroy(&list);
        core::destroy(&message.bytes);
        destroy(&built);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        return made;
    }
} // namespace

void fixed_arrays_cost_nothing_by_their_length(test::context_t *context)
{
    // R35's lowering's condition: nothing at compile or verify time walks a fixed array by its length, which the source
    // writes in a few digits. Each shape compiled at a length of 2^10 and of 2^28 bytes: its compile's tracked peak and
    // processor time, the block's bytes and the verify's processor time flat, the block a few bytes apart (the length's
    // constant). The shapes: a zero local, a repeated record of a non-zero default (filled), a struct holding one, an
    // optional's and an enum's payload of one, and an array of arrays. Nothing is run: a run's work is the bytes it
    // writes (R28).
    static const char *const SHAPES[] = {
        "main :: function() int {\n    x := [N]uint8{}\n    return x.length()\n}\n",
        "tile :: struct { kind uint8 = 1 }\n\nmain :: function() uint8 {\n    x := [N]tile{}\n    return x[3].kind\n}\n",
        "tile :: struct { kind uint8 = 1 }\n\nworld :: struct { cells [N]tile, n int = 3 }\n\nmain :: function() int {\n    w := world{}\n    return w.n\n}\n",
        "tile :: struct { kind uint8 = 1 }\n\nholder :: struct { maybe ?[N]tile = [N]tile{}, n int = 2 }\n\nshape :: enum { dot, full(cells [N]tile) }\n\nmain :: function() int {\n    h := holder{}\n    s := shape.full([N]tile{})\n    n := match s {\n        .dot => 0\n        .full(cells) => int(cells[1].kind)\n    }\n    return h.n + n\n}\n",
        "tile :: struct { kind uint8 = 1 }\n\nmain :: function() uint8 {\n    x := [N][16]tile{}\n    return x[2][3].kind\n}\n",
    };
    const char *const NAMES[] = {"a zero local", "a repeated record filled", "a struct holding one", "an optional's and an enum's payload", "an array of arrays"};
    for (uint32_t shape = 0; shape < PYCO_SCRIPT_COUNT_OF(SHAPES); shape++)
    {
        _by_length_t measured[2] = {};
        for (uint32_t size = 0; size < 2; size++)
        {
            uint32_t length = (size == 0 ? 1u << 10 : 1u << 28) / (shape == 4 ? 16u : 1u);
            // Each `N` the length.
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            bool written = true;
            for (const char *at = SHAPES[shape]; *at != '\0' && written; at++)
            {
                written = *at == 'N' ? core::append_unsigned(&text, length) : core::append_byte(&text, *at);
            }
            PYCO_SCRIPT_REQUIRE(context, written && core::append_byte(&text, '\0'));
            measured[size] = _compile_by_length(context, text.bytes.data);
            core::destroy(&text.bytes);
        }
        printf("%s: peak %zu then %zu bytes, compile %.3f then %.3f ms, block %u then %u bytes, verify %.3f then %.3f ms\n", NAMES[shape], measured[0].peak, measured[1].peak, measured[0].compile / 1e6, measured[1].compile / 1e6, measured[0].block,
               measured[1].block, measured[0].verify / 1e6, measured[1].verify / 1e6);
        bool flat = measured[0].generated && measured[1].generated && measured[1].peak <= measured[0].peak + 65536 && measured[1].block <= measured[0].block + 64 &&
                    measured[1].compile <= 4 * measured[0].compile + 20000000 && measured[1].verify <= 4 * measured[0].verify + 20000000;
        PYCO_SCRIPT_CHECK(context, flat);
    }
}
