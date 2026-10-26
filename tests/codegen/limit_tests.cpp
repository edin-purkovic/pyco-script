// tests/codegen/limit_tests.cpp - the limits codegen meets (plans/003 07 R9, R14), each at its number, at the name
// diagnostics.md gives it: E9909 for values live at once, a call's window over them, a window above registers freed
// below it, and a loop's step; E9910 for parameters, and results
// with write-backs; E9912 and E9913 through the builder's maxima set small; that codegen never reaches a function left
// unbuilt; and its stack at the nesting limit. Each program at its number is generated and runs alike on bytecode; one
// past it is limited, and nothing is emitted.

#include "programs.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco;

static const codegen::options_t DEFAULTS = {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0};

static bool _append_number(core::string_builder_t *out, const char *before, uint32_t number, const char *after)
{
    return core::append(out, core::text(before)) && core::append_unsigned(out, number) && core::append(out, core::text(after));
}

// `wide(seed)`, first in its file: `count` values live at once, each `seed + k`, summed only after the last is made,
// and, with `arguments`, a call that passes the first of them while all are live, so its window is above them all; or,
// `seeded`, passes `seed` as each argument, so seed holds r0 until the call and the values r1 up.
static bool _write_live(core::string_builder_t *out, uint32_t count, uint32_t arguments, bool seeded)
{
    bool written = core::append(out, core::text("wide :: function(seed int) int {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    v", index, " := seed + ") && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    if (arguments > 0)
    {
        written = written && core::append(out, core::text("    total := pass("));
        for (uint32_t index = 0; index < arguments && written; index++)
        {
            written = seeded ? core::append(out, core::text(index == 0 ? "seed" : ", seed")) : _append_number(out, index == 0 ? "v" : ", v", index, "");
        }
        written = written && core::append(out, core::text(")\n"));
        for (uint32_t index = 0; index < count && written; index++)
        {
            written = _append_number(out, "    total += v", index, "\n");
        }
    }
    else
    {
        written = written && core::append(out, core::text("    total := v0\n"));
        for (uint32_t index = 1; index < count && written; index++)
        {
            written = _append_number(out, "    total += v", index, "\n");
        }
    }
    written = written && core::append(out, core::text("    return total\n}\n\n"));
    if (arguments > 0)
    {
        written = written && core::append(out, core::text("pass :: function("));
        for (uint32_t index = 0; index < arguments && written; index++)
        {
            written = _append_number(out, index == 0 ? "p" : ", p", index, " int");
        }
        written = written && core::append(out, core::text(") int {\n    return p0\n}\n\n"));
    }
    return written && core::append(out, core::text("main :: function() int {\n    return wide(1)\n}\n")) && core::append_byte(out, '\0');
}

static bool _write_parameters(core::string_builder_t *out, const char *name, uint32_t count, const char *type)
{
    bool written = core::append(out, core::text(name)) && core::append(out, core::text(" :: function("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, index == 0 ? "p" : ", p", index, " ") && core::append(out, core::text(type));
    }
    return written && core::append(out, core::text(")"));
}

// `frag(p0, ...)`, first in its file: `count` locals, each its parameter plus one, made while every parameter is live,
// then a call passing the parameters, each dying there, while the locals live across it. The parameters hold r0 up and
// the locals the next `count`, so the call's window is above both: 3 times `count` registers, where never more than 2
// times `count` values are live at once.
static bool _write_fragmented(core::string_builder_t *out, uint32_t count)
{
    bool written = _write_parameters(out, "frag", count, "int") && core::append(out, core::text(" int {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    l", index, " := p") && core::append_unsigned(out, index) && core::append(out, core::text(" + 1\n"));
    }
    written = written && core::append(out, core::text("    total := pass("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, index == 0 ? "p" : ", p", index, "");
    }
    written = written && core::append(out, core::text(")\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    total += l", index, "\n");
    }
    written = written && core::append(out, core::text("    return total\n}\n\n")) && _write_parameters(out, "pass", count, "int") && core::append(out, core::text(" int {\n    return p0\n}\n\nmain :: function() int {\n    return frag("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, index == 0 ? "" : ", ", index, "");
    }
    return written && core::append(out, core::text(")\n}\n")) && core::append_byte(out, '\0');
}

// `loop(n)`, first in its file: `count` values, each `n + k`, live across a `for` loop with its total, its index and
// its bound `n`. The loop's step is a constant its increment reads from a register, so it takes one too: `count` plus
// 4 registers.
static bool _write_loop_pressure(core::string_builder_t *out, uint32_t count)
{
    bool written = core::append(out, core::text("loop :: function(n int) int {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    v", index, " := n + ") && core::append_unsigned(out, index + 1) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    total := 0\n    for index in 0 ..< n {\n        total += index\n    }\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    total += v", index, "\n");
    }
    return written && core::append(out, core::text("    return total\n}\n\nmain :: function() int {\n    return loop(3)\n}\n")) && core::append_byte(out, '\0');
}

// `many`: `count` parameters, returning the first; `main` calls it through `relay`, which passes its own parameters on
// reversed, every one dying at the call, so the window is r0 and the arguments one parallel move of cycles.
static bool _write_parameters_program(core::string_builder_t *out, uint32_t count, bool called)
{
    bool written = _write_parameters(out, "many", count, "int") && core::append(out, core::text(" int {\n    return p0\n}\n\n"));
    if (called)
    {
        written = written && _write_parameters(out, "relay", count, "int") && core::append(out, core::text(" int {\n    return many("));
        for (uint32_t index = count; index > 0 && written; index--)
        {
            written = _append_number(out, index == count ? "p" : ", p", index - 1, "");
        }
        written = written && core::append(out, core::text(")\n}\n\nmain :: function() int {\n    return relay("));
        for (uint32_t index = 0; index < count && written; index++)
        {
            written = _append_number(out, index == 0 ? "" : ", ", index, "");
        }
        return written && core::append(out, core::text(")\n}\n")) && core::append_byte(out, '\0');
    }
    return written && core::append(out, core::text("main :: function() int {\n    return 0\n}\n")) && core::append_byte(out, '\0');
}

// `many(seed)`: `results` results, then `write_backs` `&mutable` parameters, each result `seed + k` and each
// write-back given `seed`; `main` calls it when the counts fit a window.
static bool _write_results_program(core::string_builder_t *out, uint32_t results, uint32_t write_backs, bool called)
{
    bool written = core::append(out, core::text("many :: function(seed int"));
    for (uint32_t index = 0; index < write_backs && written; index++)
    {
        written = _append_number(out, ", &mutable w", index, " int");
    }
    written = written && core::append(out, core::text(") ("));
    for (uint32_t index = 0; index < results && written; index++)
    {
        written = core::append(out, core::text(index == 0 ? "int" : ", int"));
    }
    written = written && core::append(out, core::text(") {\n"));
    for (uint32_t index = 0; index < write_backs && written; index++)
    {
        written = _append_number(out, "    w", index, " = seed\n");
    }
    written = written && core::append(out, core::text("    return "));
    for (uint32_t index = 0; index < results && written; index++)
    {
        written = _append_number(out, index == 0 ? "seed + " : ", seed + ", index, "");
    }
    written = written && core::append(out, core::text("\n}\n\nmain :: function() int {\n"));
    if (called)
    {
        for (uint32_t index = 0; index < write_backs && written; index++)
        {
            written = _append_number(out, "    w", index, " := 0\n");
        }
        written = written && core::append(out, core::text("    first"));
        for (uint32_t index = 1; index < results && written; index++)
        {
            written = core::append(out, core::text(", _"));
        }
        written = written && core::append(out, core::text(" := many(5"));
        for (uint32_t index = 0; index < write_backs && written; index++)
        {
            written = _append_number(out, ", &mutable w", index, "");
        }
        written = written && core::append(out, core::text(")\n    return first"));
        for (uint32_t index = 0; index < write_backs && written; index++)
        {
            written = _append_number(out, " + w", index, "");
        }
        return written && core::append(out, core::text("\n}\n")) && core::append_byte(out, '\0');
    }
    return written && core::append(out, core::text("    return 0\n}\n")) && core::append_byte(out, '\0');
}

using write_t = bool (*)(core::string_builder_t *out, uint32_t count, uint32_t other, bool flag);

static bool _live(core::string_builder_t *out, uint32_t count, uint32_t arguments, bool seeded)
{
    return _write_live(out, count, arguments, seeded);
}

static bool _fragmented(core::string_builder_t *out, uint32_t count, uint32_t other, bool flag)
{
    PYCO_UNUSED(other);
    PYCO_UNUSED(flag);
    return _write_fragmented(out, count);
}

static bool _loop_pressure(core::string_builder_t *out, uint32_t count, uint32_t other, bool flag)
{
    PYCO_UNUSED(other);
    PYCO_UNUSED(flag);
    return _write_loop_pressure(out, count);
}

static bool _parameters(core::string_builder_t *out, uint32_t count, uint32_t other, bool called)
{
    PYCO_UNUSED(other);
    return _write_parameters_program(out, count, called);
}

static bool _results(core::string_builder_t *out, uint32_t count, uint32_t write_backs, bool called)
{
    return _write_results_program(out, count, write_backs, called);
}

// The program `write` makes, at O0 and optimized, ends as `expected` with `listed`.
static bool _generates(test::context_t *context, write_t write, uint32_t count, uint32_t other, bool flag, codegen::generated_t expected, const char *listed, const char *name)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool held = write(&text, count, other, flag);
    for (uint32_t level = 0; level < 2 && held; level++)
    {
        held = generates_as(context, text.bytes.data, true, level == 1, DEFAULTS, expected, listed, name);
    }
    if (!held)
    {
        printf("%s: count %u, other %u\n", name, count, other);
    }
    core::destroy(&text.bytes);
    return held;
}

void e9909_is_met_at_its_number(test::context_t *context)
{
    // 255 values live at once fit r0-r254, and 256 are E9909 at the function's name. A call's window is above every
    // value live across it, so 245 of them and a call of 10 arguments fit, and 246 do not.
    PYCO_CHECK(context, _generates(context, _live, 255, 0, false, codegen::generated_t::generated, "", "255 values live"));
    PYCO_CHECK(context, _generates(context, _live, 256, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "256 values live"));
    PYCO_CHECK(context, _generates(context, _live, 245, 10, false, codegen::generated_t::generated, "", "245 values live and a window of 10"));
    PYCO_CHECK(context, _generates(context, _live, 246, 10, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "246 values live and a window of 10"));
    // Near the limit a function needs more registers than it has values live at once (AQ5): the window is above every
    // register in use, whichever are free below it. With 85 parameters, 85 locals and the window, 255 fit, and 86 of
    // each need 258, though only 172 values are ever live at once. A window of 200 seeds over 54 values starts at r55,
    // seed's r0 freed below it, and over 55 at r56.
    PYCO_CHECK(context, _generates(context, _fragmented, 85, 0, false, codegen::generated_t::generated, "", "85 parameters, 85 locals and their call"));
    PYCO_CHECK(context, _generates(context, _fragmented, 86, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "86 parameters, 86 locals and their call"));
    PYCO_CHECK(context, _generates(context, _live, 54, 200, true, codegen::generated_t::generated, "", "54 values live and a window of 200 seeds"));
    PYCO_CHECK(context, _generates(context, _live, 55, 200, true, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "55 values live and a window of 200 seeds"));
    // A `for` loop's step takes a register at its increment, hoisted or not (AQ6): 251 values across the loop, with its
    // total, index and bound, fit with the step, and 252 do not, even with every constant at its use.
    PYCO_CHECK(context, _generates(context, _loop_pressure, 251, 0, false, codegen::generated_t::generated, "", "251 values across a for loop"));
    PYCO_CHECK(context, _generates(context, _loop_pressure, 252, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "252 values across a for loop"));
}

void e9910_is_met_at_its_number(test::context_t *context)
{
    // 255 parameters, or 255 results with their write-backs, fit; one more is E9910 at the function's name. A function
    // of 255 parameters is called with its arguments reversed, every one dying at the call: the window is r0 and the
    // arguments one parallel move through the temporary, r255, so no E9909 stands in the way.
    PYCO_CHECK(context, _generates(context, _parameters, 255, 0, true, codegen::generated_t::generated, "", "255 parameters, called"));
    PYCO_CHECK(context, _generates(context, _parameters, 256, 0, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "256 parameters"));
    PYCO_CHECK(context, _generates(context, _results, 255, 0, true, codegen::generated_t::generated, "", "255 results, called"));
    PYCO_CHECK(context, _generates(context, _results, 256, 0, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "256 results"));
    PYCO_CHECK(context, _generates(context, _results, 254, 1, true, codegen::generated_t::generated, "", "254 results and a write-back, called"));
    PYCO_CHECK(context, _generates(context, _results, 255, 1, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "255 results and a write-back"));
}

void a_return_needs_no_register_past_its_values(test::context_t *context)
{
    // AQ2: `many(seed)` returns `seed + 0` to `seed + 254`. The last takes seed's r0 as seed dies, so the values end in
    // r1-r254 and then r0, and they reach r0 up by one parallel move, a cycle of 255 through the temporary at r255,
    // never by copies above them, which would pass r254.
    PYCO_CHECK(context, _generates(context, _results, 255, 0, true, codegen::generated_t::generated, "", "seed + 0 to seed + 254"));
}

// The size of `text`'s block, generated with the defaults; 0 when it was not.
static uint64_t _block_size(test::context_t *context, const char *text, bool entry)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, entry, &built);
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint64_t size = built.built && generate_bytecode(context, &built, DEFAULTS, &program, &message) == codegen::generated_t::generated ? bytecode::program(&program)->size : 0;
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
    return size;
}

void e9912_and_e9913_are_met_at_small_maxima(test::context_t *context)
{
    // R14: through the builder's maxima. `long` is nine words, four two-word additions and a return: kept at nine, and
    // E9912 at its name at eight. The block is kept at its own size, and a byte under it is E9913 at the entry's name,
    // or at the first function's in a program with none.
    const char *text = "long :: function(a int) int {\n    return a + 1 + 2 + 3 + 4\n}\n\nmain :: function() int {\n    return long(5)\n}\n";
    PYCO_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 9, .program_bytes_maximum = 0}, codegen::generated_t::generated, "", "long at nine words"));
    PYCO_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 8, .program_bytes_maximum = 0}, codegen::generated_t::limited, "E9912 main.pyco 1:1\n", "long at eight words"));
    uint64_t size = _block_size(context, text, true);
    PYCO_REQUIRE(context, size > 0);
    PYCO_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = size}, codegen::generated_t::generated, "", "the block at its size"));
    PYCO_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = size - 1}, codegen::generated_t::limited, "E9913 main.pyco 5:1\n", "the block a byte under"));
    const char *no_entry = "first :: function() int {\n    return 1\n}\n\nsecond :: function() int {\n    return 2\n}\n";
    uint64_t small = _block_size(context, no_entry, false);
    PYCO_REQUIRE(context, small > 0);
    PYCO_CHECK(context, generates_as(context, no_entry, false, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = small - 1}, codegen::generated_t::limited, "E9913 main.pyco 1:1\n", "no entry, a byte under"));
}

void a_function_left_unbuilt_is_never_generated(test::context_t *context)
{
    // generate() runs only on a compilation with no error, and E9908, which leaves a function unbuilt, is one; a call's
    // immediate is the IR function's index, so a program with any function unbuilt is a fault before anything is
    // emitted, and the program stays empty. The function is marked unbuilt by hand here: generate() reads the mark
    // first.
    built_program_t built = {};
    build_text(context->allocator, "other :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return other()\n}\n", &built);
    PYCO_REQUIRE(context, built.built && built.ir.functions.count == 2);
    built.ir.functions.data[0].built = false;
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint32_t reported = diagnostics::count(&built.diagnostics);
    PYCO_CHECK(context, generate_bytecode(context, &built, DEFAULTS, &program, &message) == codegen::generated_t::faulted);
    PYCO_CHECK(context, bytecode::program(&program)->block == nullptr && bytecode::program(&program)->size == 0 && diagnostics::count(&built.diagnostics) == reported);
    PYCO_CHECK(context, core::equal(core::view(&message), core::text("function 0 is not built")));
    built.ir.functions.data[0].built = true;
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
}

// ---- the stack (R11) ----------------------------------------------------------------------------------------------

struct _stack_run_t
{
    test::context_t *context;
    built_program_t *built;
    codegen::generated_t generated;
};

static void *_generate_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    core::string_builder_t message = {.bytes = {.allocator = run->context->allocator}};
    bytecode::verified_program_t program = {};
    run->generated = generate_bytecode(run->context, run->built, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message);
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    return nullptr;
}

// How many bytes of stack generating `text`'s bytecode takes, its IR built before on the caller's: it runs on a thread
// whose stack is painted first, and what it wrote over is what it used. 0 when it was not generated.
static size_t _stack_used(test::context_t *context, const char *text)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, false, &built);
    const size_t size = 16u << 20;
    const size_t page = 16384;
    unsigned char *stack = built.built ? static_cast<unsigned char *>(aligned_alloc(page, size)) : nullptr;
    size_t used = 0;
    if (stack)
    {
        memset(stack, 0xA5, size);
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstack(&attributes, stack, size);
        _stack_run_t run = {.context = context, .built = &built, .generated = codegen::generated_t::refused};
        pthread_t thread;
        if (pthread_create(&thread, &attributes, _generate_on_its_own_stack, &run) == 0)
        {
            pthread_join(thread, nullptr);
            size_t untouched = 0;
            while (untouched < size && stack[untouched] == 0xA5)
            {
                untouched++;
            }
            used = run.generated == codegen::generated_t::generated ? size - untouched : 0;
        }
        pthread_attr_destroy(&attributes);
        free(stack);
    }
    destroy(&built);
    return used;
}

// A function nesting `count` levels of a shape: an `if`'s blocks, a loop's, or an expression's brackets.
static void _write_nested(char *text, size_t size, const char *head, const char *open, const char *middle, const char *close, const char *tail, uint32_t count)
{
    uint32_t at = static_cast<uint32_t>(snprintf(text, size, "f :: function(y int, c bool) int {\n    x := y\n%s", head));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", open));
    }
    at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", middle));
    for (uint32_t level = 0; level < count && at + 64 < size; level++)
    {
        at += static_cast<uint32_t>(snprintf(text + at, size - at, "%s", close));
    }
    snprintf(text + at, size - at, "%s    return x\n}\n", tail);
}

void codegen_stack_at_the_nesting_limit(test::context_t *context)
{
    // R11: nothing in codegen recurses, so its stack is the same whatever the IR's nesting: each shape the builder's
    // nesting case takes to the parser's limit is generated at one level and at the limit, and the limit's stack is
    // the one level's give or take 4 KiB. Nested `for`s stop at 250, where their indices and the function's values
    // fill r0-r254. The most is printed for the stage to record, beside the builder's.
    static char text[32768];
    struct shape_t
    {
        const char *head;
        const char *open;
        const char *middle;
        const char *close;
        const char *tail;
        uint32_t count;
    };
    const shape_t shapes[] = {
        {"", "if c {\n", "x = y\n", "}\n", "", 254},
        {"", "while c {\n", "break\n", "}\n", "", 254},
        {"", "for _ in 0 ..< y {\n", "x = y\n", "}\n", "", 250}, // each level's index lives in it: 250, `y`, `c`, `x` and the 1
        {"", "defer {\n", "x = y\n", "}\n", "", 254},
        {"x = ", "(", "y", ")", "\n", 250},
        {"x = ", "y + (", "y", ")", "\n", 250},
        {"x = ", "if c then (", "y", ") else y", "\n", 125},
    };
    size_t most = 0;
    const char *deepest = "";
    for (const shape_t &shape : shapes)
    {
        _write_nested(text, sizeof(text), shape.head, shape.open, shape.middle, shape.close, shape.tail, 1);
        size_t shallow = _stack_used(context, text);
        _write_nested(text, sizeof(text), shape.head, shape.open, shape.middle, shape.close, shape.tail, shape.count);
        size_t deep = _stack_used(context, text);
        if (shallow == 0 || deep == 0 || deep > shallow + 4096)
        {
            printf("the shape `%.*s`: %zu bytes at one level, %zu at the limit\n", static_cast<int>(strcspn(shape.open, "\n")), shape.open, shallow, deep);
        }
        PYCO_CHECK(context, shallow > 0 && deep > 0 && deep <= shallow + 4096);
        if (deep > most)
        {
            most = deep;
            deepest = shape.open;
        }
    }
    printf("pyco-codegen-tests: codegen's deepest stack at the nesting limit: %zu bytes (`%.*s`)\n", most, static_cast<int>(strcspn(deepest, "\n")), deepest);
}
