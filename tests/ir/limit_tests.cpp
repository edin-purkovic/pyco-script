// tests/ir/limit_tests.cpp - what bounds the builder (plans/003 06 R11, Found 9): E9908 on a function whose IR would
// pass its limit, the builder's stack at the nesting limit, and a function built alone (V15).

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// A function whose loop takes `variables` slots and is left by `breaks` breaks: each break's edge passes every slot to
// the loop's merge, so its IR grows as their product while its source grows as their sum (Q4).
static void _append_quadratic(core::string_builder_t *out, const char *name, uint32_t variables, uint32_t breaks, bool *written)
{
    char line[64];
    *written = *written && core::append(out, core::text(name)) && core::append(out, core::text(" :: function(c bool) int {\n"));
    for (uint32_t index = 0; index < variables && *written; index++)
    {
        snprintf(line, sizeof(line), "    a%u := 0\n", index);
        *written = core::append(out, core::text(line));
    }
    *written = *written && core::append(out, core::text("    while {\n"));
    for (uint32_t index = 0; index < breaks && *written; index++)
    {
        *written = core::append(out, core::text("        if c {break}\n"));
    }
    for (uint32_t index = 0; index < variables && *written; index++)
    {
        snprintf(line, sizeof(line), "        a%u = 1\n", index);
        *written = core::append(out, core::text(line));
    }
    *written = *written && core::append(out, core::text("    }\n    return 0"));
    for (uint32_t index = 0; index < variables && *written; index++)
    {
        snprintf(line, sizeof(line), " + a%u", index);
        *written = core::append(out, core::text(line));
    }
    *written = *written && core::append(out, core::text("\n}\n\n"));
}

void a_limit_beneath_a_run_is_reported_once(test::context_t *context)
{
    // plans/006-abstraction 04 R18's one reporter, R3: a constant's run builds a function past E9908, the limit the
    // program's own build would meet; the run reports it, at the function's name, at the walk's time, and the compile
    // ends with that error, its build never made, so E9908 stands once. The growth not whole spends the compile-time
    // program (R3 (b)): the later constant's run ends it in error quietly, the trap it would report not reported.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = true;
    _append_quadratic(&text, "large", 3000, 3000, &written);
    written = written && core::append(&text, core::text("N :: large(true)\n\nT :: crash(0)\n\ncrash :: function(n int) int {\n    return 8 / n\n}\n\nmain :: function() int {\n    return N + T\n}\n")) &&
              core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, !built.compiled && listing(&built, &shown) && core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")));
    if (!core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")))
    {
        printf("the listing: %.*s\n", static_cast<int>(shown.bytes.count), shown.bytes.data);
    }
    core::destroy(&shown.bytes);
    core::destroy(&text.bytes);
    destroy(&built);
}

void functions_past_e9908_are_not_built(test::context_t *context)
{
    // Found 9: 3,000 slots and 3,000 breaks ask for 9 million edge arguments from about 120 KB, past the limit of
    // 4,096 plus 32 for each byte. E9908 stands at the function's name, the function is not built, and the rest of the
    // program is, the same loop of 300 by 300 well within its own limit.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = true;
    _append_quadratic(&text, "large", 3000, 3000, &written);
    _append_quadratic(&text, "small", 300, 300, &written);
    written = written && core::append(&text, core::text("main :: function() int {\n    return small(false) + large(true)\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, listing(&built, &shown) && core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")));
    if (!core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")))
    {
        printf("the listing is:\n%.*s(compiled %u, built %u)\n", static_cast<int>(shown.bytes.count), shown.bytes.data, built.compiled, built.built);
    }
    PYCO_SCRIPT_CHECK(context, built.ir.functions.count == 3 && !built.ir.functions.data[0].built && built.ir.functions.data[1].built && built.ir.functions.data[2].built);
    // Verified, the built ones pass, and the one not built is refused as such.
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, ir::verify(&built.ir, 1, &message) == ir::verified_t::held && ir::verify(&built.ir, 2, &message) == ir::verified_t::held && ir::verify(&built.ir, 0, &message) == ir::verified_t::violated);
    core::destroy(&message.bytes);
    core::destroy(&shown.bytes);
    destroy(&built);
    core::destroy(&text.bytes);
}

// ---- the builder's stack ------------------------------------------------------------------------------------------

struct _stack_run_t
{
    built_program_t *built;
    bool kept;
};

static void _build_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    built_program_t *built = run->built;
    run->kept = ir::build_program(&built->model, &built->program, &built->registry, &built->diagnostics, &built->ir) == ir::built_t::built;
}

// How many bytes of stack building `text`'s IR takes, its checking done before on the caller's, measured on a painted
// stack (test::stack_used). Every function it built is verified.
static size_t _stack_used(test::context_t *context, const char *text)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, false, &built);
    // build_program built it already; the IR is built again, alone, on the painted stack.
    ir::destroy(&built.ir);
    built.ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
    size_t used = 0;
    if (built.compiled)
    {
        _stack_run_t run = {.built = &built, .kept = false};
        size_t measured = test::stack_used(_build_on_its_own_stack, &run, 16u << 20);
        bool verified = run.kept;
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        for (uint32_t function = 0; function < built.ir.functions.count && verified; function++)
        {
            verified = ir::verify(&built.ir, function, &message) == ir::verified_t::held;
        }
        if (!verified)
        {
            printf("not verified: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        core::destroy(&message.bytes);
        used = verified ? measured : 0;
    }
    destroy(&built);
    return used;
}

// The nesting limit's stack bound, a secondary thread's default on macOS (512 KiB), and the most a case allows of it
// (AQ427): past 90% it fails, so a pass that grows towards the bound is seen before it is at the edge.
constexpr size_t _STACK_BOUND = 512u << 10;
constexpr size_t _STACK_MOST = _STACK_BOUND / 10 * 9;

// A nesting shape of the builder's case: a function holding `head`, then `count` levels of `open` around `middle`,
// closed by as many `close`s, then `tail`.
struct _nesting_shape_t
{
    const char *head; // the statement an expression stands in
    const char *open;
    const char *middle;
    const char *close;
    const char *tail;
    uint32_t count;
};

static void _write_nesting(char *text, size_t size, const _nesting_shape_t &shape, uint32_t count)
{
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "f :: function(y int, c bool) {\n%s", shape.head));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.open));
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.middle));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", shape.close));
    }
    snprintf(text + at, size - at, "%s}\n", shape.tail);
}

void builder_stack_at_the_nesting_limit(test::context_t *context)
{
    // R11: the builder recurses over the tree's nesting alone, so its deepest bodies are those the parser's limit
    // allows: each statement that holds a block nested, and each expression form that builds recursively, on values no
    // constant folds away. The most a build used is printed for the stage to record (K3), beside the checker's, with
    // what a level of its deepest shape costs, measured between a quarter and a half of its count, and bounded by 90%
    // of 512 KiB, a secondary thread's default stack on macOS, in every build, sanitizers included (AQ427).
    static char text[32768];
    const _nesting_shape_t shapes[] = {
        {"", "if c {\n", "x := y\n", "}\n", "", 254},
        {"", "while c {\n", "break\n", "}\n", "", 254},
        {"", "for _ in 0 ..< y {\n", "x := y\n", "}\n", "", 254},
        {"", "defer {\n", "x := y\n", "}\n", "", 254},
        {"", "{\n", "x := y\n", "}\n", "", 254},
        {"x := ", "(", "y", ")", "\n", 250},
        {"x := ", "y + (", "y", ")", "\n", 250},
        {"x := ", "-(", "y", ")", "\n", 125}, // two levels each, a prefix and a bracket
        {"x := ", "int(", "y", ")", "\n", 250},
        {"x := ", "abs(", "y", ")", "\n", 250},
        {"x := ", "if c then (", "y", ") else y", "\n", 125},
        {"b := ", "c && (", "c", ")", "\n", 250},
    };
    size_t most = 0;
    const _nesting_shape_t *deepest = &shapes[0];
    for (const _nesting_shape_t &shape : shapes)
    {
        _write_nesting(text, sizeof(text), shape, shape.count);
        size_t used = _stack_used(context, text);
        if (used == 0)
        {
            printf("the shape `%s` was not built and verified\n", shape.open);
        }
        PYCO_SCRIPT_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = &shape;
        }
    }
    // A level's cost between a half and a quarter of the shape's count, both within the limit whatever the count.
    uint32_t half = deepest->count / 2;
    uint32_t quarter = deepest->count / 4;
    _write_nesting(text, sizeof(text), *deepest, half);
    size_t at_half = _stack_used(context, text);
    _write_nesting(text, sizeof(text), *deepest, quarter);
    size_t at_quarter = _stack_used(context, text);
    size_t level = at_quarter > 0 && at_half > at_quarter ? (at_half - at_quarter) / (half - quarter) : 0;
    printf("pyco-script-ir-tests: the builder's deepest stack at the nesting limit: %zu bytes, %.1f%% of %zu (`%.*s`), %zu bytes a level (between %u and %u levels)\n", most,
           100.0 * static_cast<double>(most) / _STACK_BOUND, _STACK_BOUND, static_cast<int>(strcspn(deepest->open, "\n")), deepest->open, level, quarter, half);
    PYCO_SCRIPT_CHECK(context, most > 0 && most <= _STACK_MOST);
}

void a_function_builds_alone(test::context_t *context)
{
    // V15: a compile-time call builds its callee on demand, so the builder runs per function. A call needs only its
    // callee's signature, so a caller built alone verifies; running it reaches the callee, unbuilt until it is built.
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", "twice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return twice(21)\n}\n"};
    build_program(context->allocator, &file, 1, true, &built);
    PYCO_SCRIPT_REQUIRE(context, built.compiled);
    ir::destroy(&built.ir);
    built.ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
    PYCO_SCRIPT_REQUIRE(context, ir::declare(&built.model, &built.program, &built.registry, &built.ir) && built.ir.functions.count == 2 && built.ir.entry == 1);
    PYCO_SCRIPT_REQUIRE(context, ir::build_function(&built.model, &built.program, &built.registry, &built.diagnostics, &built.ir, 1) == ir::built_t::built);
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, !built.ir.functions.data[0].built && built.ir.functions.data[1].built && ir::verify(&built.ir, 1, &message) == ir::verified_t::held);
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, interpreter::run(&built.ir, 1, {.data = nullptr, .count = 0}, {.recursion_limit = 10, .step_budget = 10}, &outcome) == interpreter::ran_t::unbuilt);
    interpreter::destroy(&outcome);
    outcome = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, ir::build_function(&built.model, &built.program, &built.registry, &built.diagnostics, &built.ir, 0) == ir::built_t::built);
    PYCO_SCRIPT_CHECK(context, interpreter::run(&built.ir, 1, {.data = nullptr, .count = 0}, {.recursion_limit = 10, .step_budget = 10}, &outcome) == interpreter::ran_t::ran && outcome.results.count == 1 && outcome.results.data[0] == 42);
    interpreter::destroy(&outcome);
    core::destroy(&message.bytes);
    destroy(&built);
}
