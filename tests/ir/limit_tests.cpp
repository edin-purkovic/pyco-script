// tests/ir/limit_tests.cpp - what bounds the builder (plans/003 06 R11, Found 9): E9908 on a function whose IR would
// pass its limit, the builder's stack at the nesting limit, and a function built alone (V15).

#include "programs.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco;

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
    PYCO_REQUIRE(context, written);
    built_program_t built = {};
    build_text(context->allocator, text.bytes.data, &built);
    core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
    PYCO_CHECK(context, listing(&built, &shown) && core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")));
    if (!core::equal(core::view(&shown), core::text("E9908 main.pyco 1:1\n")))
    {
        printf("the listing is:\n%.*s(compiled %u, built %u)\n", static_cast<int>(shown.bytes.count), shown.bytes.data, built.compiled, built.built);
    }
    PYCO_CHECK(context, built.ir.functions.count == 3 && !built.ir.functions.data[0].built && built.ir.functions.data[1].built && built.ir.functions.data[2].built);
    // Verified, the built ones pass, and the one not built is refused as such.
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    PYCO_CHECK(context, ir::verify(&built.ir, 1, &message) == ir::verified_t::held && ir::verify(&built.ir, 2, &message) == ir::verified_t::held && ir::verify(&built.ir, 0, &message) == ir::verified_t::violated);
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

static void *_build_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    built_program_t *built = run->built;
    run->kept = ir::build_program(&built->model, &built->program, &built->registry, &built->diagnostics, &built->ir);
    return nullptr;
}

// How many bytes of stack building `text`'s IR takes, its checking done before on the caller's: it runs on a thread
// whose stack is painted first, and what it wrote over is what it used. Every function it built is verified.
static size_t _stack_used(test::context_t *context, const char *text)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, false, &built);
    // build_program built it already; the IR is built again, alone, on the painted stack.
    ir::destroy(&built.ir);
    built.ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
    const size_t size = 16u << 20;
    const size_t page = 16384;
    unsigned char *stack = built.compiled ? static_cast<unsigned char *>(aligned_alloc(page, size)) : nullptr;
    size_t used = 0;
    if (stack)
    {
        memset(stack, 0xA5, size);
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstack(&attributes, stack, size);
        _stack_run_t run = {.built = &built, .kept = false};
        pthread_t thread;
        if (pthread_create(&thread, &attributes, _build_on_its_own_stack, &run) == 0)
        {
            pthread_join(thread, nullptr);
            size_t untouched = 0;
            while (untouched < size && stack[untouched] == 0xA5)
            {
                untouched++;
            }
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
            used = verified ? size - untouched : 0;
        }
        pthread_attr_destroy(&attributes);
        free(stack);
    }
    destroy(&built);
    return used;
}

void builder_stack_at_the_nesting_limit(test::context_t *context)
{
    // R11: the builder recurses over the tree's nesting alone, so its deepest bodies are those the parser's limit
    // allows: each statement that holds a block nested, and each expression form that builds recursively, on values no
    // constant folds away. The most a build used is printed for the stage to record (K3), beside the checker's, and
    // bounded by 512 KiB, a secondary thread's default stack on macOS, in every build, sanitizers included.
    static char text[32768];
    struct shape_t
    {
        const char *head; // the statement an expression stands in
        const char *open;
        const char *middle;
        const char *close;
        const char *tail;
        uint32_t count;
    };
    const shape_t shapes[] = {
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
    const char *deepest = "";
    for (const shape_t &shape : shapes)
    {
        uint32_t at = static_cast<uint32_t>(snprintf(text, sizeof(text), "f :: function(y int, c bool) {\n%s", shape.head));
        for (uint32_t level = 0; level < shape.count && at + 64 < sizeof(text); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.open));
        }
        at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.middle));
        for (uint32_t level = 0; level < shape.count && at + 64 < sizeof(text); level++)
        {
            at += static_cast<uint32_t>(snprintf(text + at, sizeof(text) - at, "%s", shape.close));
        }
        snprintf(text + at, sizeof(text) - at, "%s}\n", shape.tail);
        size_t used = _stack_used(context, text);
        if (used == 0)
        {
            printf("the shape `%s` was not built and verified\n", shape.open);
        }
        PYCO_CHECK(context, used > 0);
        if (used > most)
        {
            most = used;
            deepest = shape.open;
        }
    }
    printf("pyco-ir-tests: the builder's deepest stack at the nesting limit: %zu bytes (`%.*s`)\n", most, static_cast<int>(strcspn(deepest, "\n")), deepest);
    PYCO_CHECK(context, most > 0 && most <= (512u << 10));
}

void a_function_builds_alone(test::context_t *context)
{
    // V15: a compile-time call builds its callee on demand, so the builder runs per function. A call needs only its
    // callee's signature, so a caller built alone verifies; running it reaches the callee, unbuilt until it is built.
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", "twice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return twice(21)\n}\n"};
    build_program(context->allocator, &file, 1, true, &built);
    PYCO_REQUIRE(context, built.compiled);
    ir::destroy(&built.ir);
    built.ir = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
    PYCO_REQUIRE(context, ir::declare(&built.model, &built.program, &built.registry, &built.ir) && built.ir.functions.count == 2 && built.ir.entry == 1);
    PYCO_REQUIRE(context, ir::build_function(&built.model, &built.program, &built.registry, &built.diagnostics, &built.ir, 1));
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    PYCO_CHECK(context, !built.ir.functions.data[0].built && built.ir.functions.data[1].built && ir::verify(&built.ir, 1, &message) == ir::verified_t::held);
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    PYCO_CHECK(context, interpreter::run(&built.ir, 1, {.data = nullptr, .count = 0}, {.recursion_limit = 10, .step_budget = 10}, &outcome) == interpreter::ran_t::unbuilt);
    interpreter::destroy(&outcome);
    outcome = {.allocator = context->allocator};
    PYCO_REQUIRE(context, ir::build_function(&built.model, &built.program, &built.registry, &built.diagnostics, &built.ir, 0));
    PYCO_CHECK(context, interpreter::run(&built.ir, 1, {.data = nullptr, .count = 0}, {.recursion_limit = 10, .step_budget = 10}, &outcome) == interpreter::ran_t::ran && outcome.results.count == 1 && outcome.results.data[0] == 42);
    interpreter::destroy(&outcome);
    core::destroy(&message.bytes);
    destroy(&built);
}
