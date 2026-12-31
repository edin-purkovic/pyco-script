// tests/codegen/limit_tests.cpp - the limits codegen meets (plans/003 07 R9, R14), each at its number, at the name
// diagnostics.md gives it: E9909 for values live at once, a call's window over them, a window above registers freed
// below it, and a loop's step; E9910 for parameters, and results with write-backs; E9912 and E9913 through the
// builder's maxima set small; that codegen never reaches a function left unbuilt; its stack at the nesting limit; and
// E9916 for frame memory and E9917 for struct values live at once, which a function's length alone never meets
// (plans/005-data 01 R19, AQ83). Each program at its number is generated and runs alike on bytecode; one past it is
// limited, and nothing is emitted.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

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
// write-back given `seed`; `main` calls it when the counts fit a window. With `failure` the results are a result's
// success values, `(int, ...) or problem`, taken out by `must` (005/04 R13).
static bool _write_results_program(core::string_builder_t *out, uint32_t results, uint32_t write_backs, bool called, bool failure)
{
    bool written = (!failure || core::append(out, core::text("problem :: enum { bad }\n\n"))) && core::append(out, core::text("many :: function(seed int"));
    for (uint32_t index = 0; index < write_backs && written; index++)
    {
        written = _append_number(out, ", &mutable w", index, " int");
    }
    written = written && core::append(out, core::text(") ("));
    for (uint32_t index = 0; index < results && written; index++)
    {
        written = core::append(out, core::text(index == 0 ? "int" : ", int"));
    }
    written = written && core::append(out, core::text(failure ? ") or problem {\n" : ") {\n"));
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
        written = written && core::append(out, core::text(failure ? " := must(many(5" : " := many(5"));
        for (uint32_t index = 0; index < write_backs && written; index++)
        {
            written = _append_number(out, ", &mutable w", index, "");
        }
        written = written && core::append(out, core::text(failure ? "))\n    return first" : ")\n    return first"));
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
    PYCO_SCRIPT_UNUSED(other);
    PYCO_SCRIPT_UNUSED(flag);
    return _write_fragmented(out, count);
}

static bool _loop_pressure(core::string_builder_t *out, uint32_t count, uint32_t other, bool flag)
{
    PYCO_SCRIPT_UNUSED(other);
    PYCO_SCRIPT_UNUSED(flag);
    return _write_loop_pressure(out, count);
}

static bool _parameters(core::string_builder_t *out, uint32_t count, uint32_t other, bool called)
{
    PYCO_SCRIPT_UNUSED(other);
    return _write_parameters_program(out, count, called);
}

static bool _results(core::string_builder_t *out, uint32_t count, uint32_t write_backs, bool called)
{
    return _write_results_program(out, count, write_backs, called, false);
}

static bool _successes(core::string_builder_t *out, uint32_t count, uint32_t write_backs, bool called)
{
    return _write_results_program(out, count, write_backs, called, true);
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
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 255, 0, false, codegen::generated_t::generated, "", "255 values live"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 256, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "256 values live"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 245, 10, false, codegen::generated_t::generated, "", "245 values live and a window of 10"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 246, 10, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "246 values live and a window of 10"));
    // Near the limit a function needs more registers than it has values live at once (AQ5): the window is above every
    // register in use, whichever are free below it. With 85 parameters, 85 locals and the window, 255 fit, and 86 of
    // each need 258, though only 172 values are ever live at once. A window of 200 seeds over 54 values starts at r55,
    // seed's r0 freed below it, and over 55 at r56.
    PYCO_SCRIPT_CHECK(context, _generates(context, _fragmented, 85, 0, false, codegen::generated_t::generated, "", "85 parameters, 85 locals and their call"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _fragmented, 86, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "86 parameters, 86 locals and their call"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 54, 200, true, codegen::generated_t::generated, "", "54 values live and a window of 200 seeds"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _live, 55, 200, true, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "55 values live and a window of 200 seeds"));
    // A `for` loop's step takes a register at its increment, hoisted or not (AQ6): 251 values across the loop, with its
    // total, index and bound, fit with the step, and 252 do not, even with every constant at its use.
    PYCO_SCRIPT_CHECK(context, _generates(context, _loop_pressure, 251, 0, false, codegen::generated_t::generated, "", "251 values across a for loop"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _loop_pressure, 252, 0, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "252 values across a for loop"));
}

void e9910_is_met_at_its_number(test::context_t *context)
{
    // 255 parameters, or 255 results with their write-backs, a result's success values among them, fit; one more is
    // E9910 at the function's name. A function
    // of 255 parameters is called with its arguments reversed, every one dying at the call: the window is r0 and the
    // arguments one parallel move through the temporary, r255, so no E9909 stands in the way.
    PYCO_SCRIPT_CHECK(context, _generates(context, _parameters, 255, 0, true, codegen::generated_t::generated, "", "255 parameters, called"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _parameters, 256, 0, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "256 parameters"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _results, 255, 0, true, codegen::generated_t::generated, "", "255 results, called"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _results, 256, 0, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "256 results"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _results, 254, 1, true, codegen::generated_t::generated, "", "254 results and a write-back, called"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _results, 255, 1, false, codegen::generated_t::limited, "E9910 main.pyco 1:1\n", "255 results and a write-back"));
    // A result's success values count as results (005/04 R13), though one record carries them.
    PYCO_SCRIPT_CHECK(context, _generates(context, _successes, 255, 0, true, codegen::generated_t::generated, "", "255 success values, called"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _successes, 256, 0, false, codegen::generated_t::limited, "E9910 main.pyco 3:1\n", "256 success values"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _successes, 254, 1, true, codegen::generated_t::generated, "", "254 success values and a write-back, called"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _successes, 255, 1, false, codegen::generated_t::limited, "E9910 main.pyco 3:1\n", "255 success values and a write-back"));
}

void a_return_needs_no_register_past_its_values(test::context_t *context)
{
    // AQ2: `many(seed)` returns `seed + 0` to `seed + 254`. The last takes seed's r0 as seed dies, so the values end in
    // r1-r254 and then r0, and they reach r0 up by one parallel move, a cycle of 255 through the temporary at r255,
    // never by copies above them, which would pass r254.
    PYCO_SCRIPT_CHECK(context, _generates(context, _results, 255, 0, true, codegen::generated_t::generated, "", "seed + 0 to seed + 254"));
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
    PYCO_SCRIPT_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 9, .program_bytes_maximum = 0}, codegen::generated_t::generated, "", "long at nine words"));
    PYCO_SCRIPT_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 8, .program_bytes_maximum = 0}, codegen::generated_t::limited, "E9912 main.pyco 1:1\n", "long at eight words"));
    uint64_t size = _block_size(context, text, true);
    PYCO_SCRIPT_REQUIRE(context, size > 0);
    PYCO_SCRIPT_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = size}, codegen::generated_t::generated, "", "the block at its size"));
    PYCO_SCRIPT_CHECK(context, generates_as(context, text, true, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = size - 1}, codegen::generated_t::limited, "E9913 main.pyco 5:1\n", "the block a byte under"));
    const char *no_entry = "first :: function() int {\n    return 1\n}\n\nsecond :: function() int {\n    return 2\n}\n";
    uint64_t small = _block_size(context, no_entry, false);
    PYCO_SCRIPT_REQUIRE(context, small > 0);
    PYCO_SCRIPT_CHECK(context, generates_as(context, no_entry, false, false, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = small - 1}, codegen::generated_t::limited, "E9913 main.pyco 1:1\n", "no entry, a byte under"));
}

void a_function_left_unbuilt_is_never_generated(test::context_t *context)
{
    // generate() runs only on a compilation with no error, and E9908, which leaves a function unbuilt, is one; a call's
    // immediate is the IR function's index, so a program with any function unbuilt is a fault before anything is
    // emitted, and the program stays empty. The function is marked unbuilt by hand here: generate() reads the mark
    // first.
    built_program_t built = {};
    build_text(context->allocator, "other :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return other()\n}\n", &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 2);
    built.ir.functions.data[0].built = false;
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t program = {};
    uint32_t reported = diagnostics::count(&built.diagnostics);
    PYCO_SCRIPT_CHECK(context, generate_bytecode(context, &built, DEFAULTS, &program, &message) == codegen::generated_t::faulted);
    PYCO_SCRIPT_CHECK(context, bytecode::program(&program)->block == nullptr && bytecode::program(&program)->size == 0 && diagnostics::count(&built.diagnostics) == reported);
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&message), core::text("function 0 is not built")));
    built.ir.functions.data[0].built = true;
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
    destroy(&built);
}

namespace
{
    // An allocator that refuses past CAPPED_BYTES at once, so a walk without end is refused, not left to the machine.
    constexpr size_t CAPPED_BYTES = size_t{64} << 20;

    struct capped_t
    {
        const allocator_t *under;
        size_t held;
    };

    void *_capped_allocate(void *user_data, size_t size, size_t alignment)
    {
        capped_t *capped = static_cast<capped_t *>(user_data);
        if (capped->held + size > CAPPED_BYTES)
        {
            return nullptr;
        }
        void *made = capped->under->allocate(capped->under->user_data, size, alignment);
        capped->held += made != nullptr ? size : 0;
        return made;
    }

    void _capped_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        capped_t *capped = static_cast<capped_t *>(user_data);
        capped->held -= size;
        capped->under->free(capped->under->user_data, pointer, size, alignment);
    }
} // namespace

void a_text_type_waiting_on_itself_is_a_fault(test::context_t *context)
{
    // AQ625: a type's form waits on those it holds by value and on a distinct type's base, and no source's type holds
    // itself through these alone (E0603). IR that says so is the compiler's fault, met by a bound on the walk: once a
    // distinct type's base was never filled in, and release walked it until the machine's memory was gone. The text
    // types of a program that has each kind are given such a cycle by hand: a distinct type its own base, a struct its
    // own field, and two types each other's. As they were built, the program generates.
    const char *text = "meters :: distinct float\n\nspot :: struct { at meters, next []spot }\n\nheld :: struct { it spot }\n\nmain :: function() int {\n    h := held { .it = spot { .at = meters(1.0) } }\n"
                       "    return \"{h}\".length()\n}\n";
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built);
    uint32_t distinct = UINT32_MAX;
    uint32_t structures[2] = {UINT32_MAX, UINT32_MAX}; // `spot` and `held`, in the order made
    uint32_t found = 0;
    for (uint32_t type = 0; type < built.ir.text_types.count; type++)
    {
        ir::text_kind_t kind = built.ir.text_types.data[type].kind;
        distinct = kind == ir::text_kind_t::distinct ? type : distinct;
        if (kind == ir::text_kind_t::structure && found < 2)
        {
            structures[found++] = type;
        }
    }
    PYCO_SCRIPT_REQUIRE(context, distinct != UINT32_MAX && found == 2);
    uint32_t &base = built.ir.text_types.data[distinct].base;
    uint32_t &field = built.ir.text_children.data[built.ir.text_types.data[structures[0]].first_child].text_type;
    const struct
    {
        const char *name;
        uint32_t base;
        uint32_t field;
        bool generates;
    } ROWS[] = {
        {"as built", base, field, true},
        {"a distinct type its own base", distinct, field, false},
        {"a struct its own field", base, structures[0], false},
        {"a distinct type over the struct that holds it", structures[0], distinct, false},
    };
    for (const auto &row : ROWS)
    {
        base = row.base;
        field = row.field;
        capped_t capped = {.under = context->allocator, .held = 0};
        const allocator_t allocator = {.allocate = _capped_allocate, .reallocate = nullptr, .free = _capped_free, .user_data = &capped};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        codegen::generated_t generated = codegen::generate(&allocator, &built.ir, &built.registry, &built.diagnostics, &program, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0});
        uint32_t at = 0;
        bool held = row.generates ? generated == codegen::generated_t::generated : generated == codegen::generated_t::faulted && core::find(core::view(&message), core::text("holds itself through no array's element"), &at);
        if (!held)
        {
            printf("%s: generated %u: %.*s\n", row.name, static_cast<uint32_t>(generated), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
    }
    base = ROWS[0].base;
    field = ROWS[0].field;
    destroy(&built);
}

// ---- the stack (R11) ----------------------------------------------------------------------------------------------

struct _stack_run_t
{
    test::context_t *context;
    built_program_t *built;
    codegen::generated_t generated;
};

static void _generate_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    core::string_builder_t message = {.bytes = {.allocator = run->context->allocator}};
    bytecode::verified_program_t program = {};
    run->generated = generate_bytecode(run->context, run->built, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message);
    bytecode::destroy(&program);
    core::destroy(&message.bytes);
}

// How many bytes of stack generating `text`'s bytecode takes, its IR built before on the caller's, measured on a
// painted stack (test::stack_used). 0 when it was not generated.
static size_t _stack_used(test::context_t *context, const char *text)
{
    built_program_t built = {};
    const ir_file_t file = {"main.pyco", text};
    build_program(context->allocator, &file, 1, false, &built);
    size_t used = 0;
    if (built.built)
    {
        _stack_run_t run = {.context = context, .built = &built, .generated = codegen::generated_t::refused};
        size_t measured = test::stack_used(_generate_on_its_own_stack, &run, 16u << 20);
        used = run.generated == codegen::generated_t::generated ? measured : 0;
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
        PYCO_SCRIPT_CHECK(context, shallow > 0 && deep > 0 && deep <= shallow + 4096);
        if (deep > most)
        {
            most = deep;
            deepest = shape.open;
        }
    }
    printf("pyco-script-codegen-tests: codegen's deepest stack at the nesting limit: %zu bytes (`%.*s`)\n", most, static_cast<int>(strcspn(deepest, "\n")), deepest);
}

// `wide`, after `point`: `count` struct locals, each built in its own slot by its literal (AQ82) and read only after
// the last is made, so all are live at once (plans/005-data 01 R19). With `field`, p0 is a line, whose first point is
// passed on by its reference, one field target more (R22a); its slot is a line's, which no point takes, since each
// record has its own free list.
static bool _write_structs_live(core::string_builder_t *out, uint32_t count, bool field)
{
    bool written = core::append(out, core::text(field ? "point :: struct { x int }\nline :: struct { from point, to point }\nwide :: function() int {\n    p0 := line{}\n" : "point :: struct { x int }\n\nwide :: function() int {\n"));
    for (uint32_t index = field ? 1 : 0; index < count && written; index++)
    {
        written = _append_number(out, "    p", index, " := point{}\n");
    }
    written = written && core::append(out, core::text(field ? "    total := first(p0.from)\n" : "    total := p0.x\n"));
    for (uint32_t index = 1; index < count && written; index++)
    {
        written = _append_number(out, "    total += p", index, ".x\n");
    }
    written = written && core::append(out, core::text("    return total\n}\n\n"));
    written = written && (!field || core::append(out, core::text("first :: function(&spot point) int {\n    return spot.x\n}\n\n")));
    return written && core::append(out, core::text("main :: function() int {\n    return wide()\n}\n")) && core::append_byte(out, '\0');
}

static bool _structs_live(core::string_builder_t *out, uint32_t count, uint32_t other, bool field)
{
    PYCO_SCRIPT_UNUSED(other);
    return _write_structs_live(out, count, field);
}

// `wide` passes `count` places within its one parameter by reference, each once: a point's in a field of a field, all
// at offsets past zero, so each is one `address_field` and one target; or, with `elements`, the first point of an array
// there, the array's target and its element's. `touch` calls itself, so no call of it is inlined.
static bool _references_taken(core::string_builder_t *out, uint32_t count, uint32_t other, bool elements)
{
    PYCO_SCRIPT_UNUSED(other);
    constexpr uint32_t FIELDS = 184; // 0 to 183, the first of each left out: 33,489 places, past the limit's number
    bool written = core::append(out, core::text("point :: struct { x int }\nrow :: struct { "));
    for (uint32_t index = 0; index < FIELDS && written; index++)
    {
        written = _append_number(out, index == 0 ? "b" : ", b", index, elements ? " []point" : " point");
    }
    written = written && core::append(out, core::text(" }\ntable :: struct { "));
    for (uint32_t index = 0; index < FIELDS && written; index++)
    {
        written = _append_number(out, index == 0 ? "a" : ", a", index, " row");
    }
    written = written && core::append(out, core::text(" }\nwide :: function(&mutable whole table) {\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = _append_number(out, "    touch(&mutable whole.a", 1 + index / (FIELDS - 1), "") && _append_number(out, ".b", 1 + index % (FIELDS - 1), elements ? "[0], 1)\n" : ", 1)\n");
    }
    return written && core::append(out, core::text("}\n\ntouch :: function(&mutable spot point, times int) {\n    if times > 0 {\n        spot.x += 1\n        touch(&mutable spot, times - 1)\n    }\n}\n\n"
                                                   "main :: function() int {\n    whole := table{}\n    wide(&mutable whole)\n    return 0\n}\n")) && core::append_byte(out, '\0');
}

// `wide` writes `count` vectors within its one parameter, each the first field of a struct past the parameter's start:
// by one address, the struct's, and two targets, the struct's place and the vector's, which the row finds there.
static bool _vectors_begun(core::string_builder_t *out, uint32_t count, uint32_t other, bool unused)
{
    PYCO_SCRIPT_UNUSED(other);
    PYCO_SCRIPT_UNUSED(unused);
    constexpr uint32_t FIELDS = 130; // 0 to 129, the first of each left out: 16,641 places, past the limit's half
    bool written = core::append(out, core::text("spot :: struct { at vec3 }\nrow :: struct { "));
    for (uint32_t index = 0; index < FIELDS && written; index++)
    {
        written = _append_number(out, index == 0 ? "b" : ", b", index, " spot");
    }
    written = written && core::append(out, core::text(" }\ntable :: struct { "));
    for (uint32_t index = 0; index < FIELDS && written; index++)
    {
        written = _append_number(out, index == 0 ? "a" : ", a", index, " row");
    }
    written = written && core::append(out, core::text(" }\nwide :: function(&mutable whole table, times int) {\n    if times > 0 {\n        wide(&mutable whole, times - 1)\n    }\n"));
    for (uint32_t index = 0; index < count && written; index++)
    {
        const uint32_t row = 1 + index / (FIELDS - 1);
        const uint32_t field = 1 + index % (FIELDS - 1);
        written = _append_number(out, "    whole.a", row, "") && _append_number(out, ".b", field, ".at = whole.a") && _append_number(out, "", row, "") && _append_number(out, ".b", field, ".at * 2.0\n");
    }
    return written && core::append(out, core::text("}\n\nmain :: function() int {\n    whole := table{}\n    wide(&mutable whole, 1)\n    return 0\n}\n")) && core::append_byte(out, '\0');
}

void e9917_counts_every_place_a_reference_reaches(test::context_t *context)
{
    // 006/05 AQ622: the count is the verifier's, a place each and not a struct type each: the parameter and 32,762 of
    // its points passed by reference compile, one more is E9917, where the bytecode verifier refused what codegen
    // made. An array's first point is two places, the array and its element: the parameter and 16,381 of them are the
    // number exactly.
    PYCO_SCRIPT_CHECK(context, _generates(context, _references_taken, bytecode::SLOTS_MAXIMUM - 1, 0, false, codegen::generated_t::generated, "", "32,762 fields passed by reference"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _references_taken, bytecode::SLOTS_MAXIMUM, 0, false, codegen::generated_t::limited, "E9917 main.pyco 4:1\n", "32,763 fields passed by reference"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _references_taken, (bytecode::SLOTS_MAXIMUM - 1) / 2, 0, true, codegen::generated_t::generated, "", "16,381 elements passed by reference"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _references_taken, (bytecode::SLOTS_MAXIMUM - 1) / 2 + 1, 0, true, codegen::generated_t::limited, "E9917 main.pyco 4:1\n", "16,382 elements passed by reference"));
    // The vector that a struct begins with is a place of its own, whether an address is made of it or not (008/06 W9).
    PYCO_SCRIPT_CHECK(context, _generates(context, _vectors_begun, (bytecode::SLOTS_MAXIMUM - 1) / 2, 0, false, codegen::generated_t::generated, "", "16,381 vectors at their structs' starts"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _vectors_begun, (bytecode::SLOTS_MAXIMUM - 1) / 2 + 1, 0, false, codegen::generated_t::limited, "E9917 main.pyco 4:1\n", "16,382 vectors at their structs' starts"));
}

void e9917_is_met_at_its_number(test::context_t *context)
{
    // R19: SLOTS_MAXIMUM struct values live at once, 32,763, compile, verify and run alike at O0 and optimized; one
    // more is E9917 at the function's name.
    PYCO_SCRIPT_CHECK(context, _generates(context, _structs_live, bytecode::SLOTS_MAXIMUM, 0, false, codegen::generated_t::generated, "", "32,763 structs live"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _structs_live, bytecode::SLOTS_MAXIMUM + 1, 0, false, codegen::generated_t::limited, "E9917 main.pyco 3:1\n", "32,764 structs live"));
    // A field target counts as a slot does: a line, 32,761 points and the target compile; one point more is E9917.
    PYCO_SCRIPT_CHECK(context, _generates(context, _structs_live, bytecode::SLOTS_MAXIMUM - 1, 0, true, codegen::generated_t::generated, "", "a line, 32,761 points and a field target"));
    PYCO_SCRIPT_CHECK(context, _generates(context, _structs_live, bytecode::SLOTS_MAXIMUM, 0, true, codegen::generated_t::limited, "E9917 main.pyco 3:1\n", "a line, 32,762 points and a field target"));
}

void a_functions_length_alone_never_meets_e9917(test::context_t *context)
{
    // R19: a function of 40,000 statements, each making a struct temporary that dies within it, compiles, verifies and
    // runs alike at O0 and optimized, its frame one point's slot of 4 bytes.
    constexpr uint32_t STATEMENTS = 40000;
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("point :: struct { x int }\n\nmake :: function(n int) point {\n    return point { .x = n }\n}\n\nlong :: function() int {\n    total := 0\n"));
    for (uint32_t index = 0; index < STATEMENTS && written; index++)
    {
        written = core::append(&text, core::text("    total += make(1).x\n"));
    }
    written = written && core::append(&text, core::text("    return total\n}\n\nmain :: function() int {\n    return long()\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    for (uint32_t level = 0; level < 2; level++)
    {
        PYCO_SCRIPT_CHECK(context, generates_as(context, text.bytes.data, true, level == 1, DEFAULTS, codegen::generated_t::generated, "", "40,000 struct temporaries"));
        built_program_t built = {};
        const ir_file_t file = {"main.pyco", text.bytes.data};
        build_program(context->allocator, &file, 1, true, &built);
        bool held = built.built && (level == 0 || optimize_program(&built, ir::WITHOUT_INLINING)); // each temporary lent to a call that stands
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bytecode::verified_program_t program = {};
        held = held && generate_bytecode(context, &built, DEFAULTS, &program, &message) == codegen::generated_t::generated;
        uint32_t slots = UINT32_MAX;
        uint32_t memory = UINT32_MAX;
        for (uint32_t index = 0; held && index < bytecode::function_count(bytecode::program(&program)); index++)
        {
            bytecode::function_t function = bytecode::function(bytecode::program(&program), index);
            if (core::equal(function.name, core::text("long")))
            {
                slots = function.slots.count;
                memory = function.memory_size;
            }
        }
        bool small = held && slots == 1 && memory == 4;
        if (!small)
        {
            printf("40,000 struct temporaries, %s: %u slots, %u bytes of memory\n", level == 1 ? "optimized" : "at O0", slots, memory);
        }
        PYCO_SCRIPT_CHECK(context, small);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    core::destroy(&text.bytes);
}

// Structs doubling from `s0`, one int64, to `s27`, 2^30 bytes, then `wide`, on line 30 (AQ83): `shape` 0 one s27 read,
// 1 two live at once, 2 two one after the other, each in a block of its own.
static bool _write_frame_memory(core::string_builder_t *out, uint32_t shape)
{
    bool written = core::append(out, core::text("s0 :: struct { a int64 }\n"));
    for (uint32_t index = 1; index < 28 && written; index++)
    {
        written = _append_number(out, "s", index, " :: struct { a ") && _append_number(out, "s", index - 1, ", b ") && _append_number(out, "s", index - 1, " }\n");
    }
    char path[2 * 28 + 1] = {};
    for (uint32_t level = 0; level < 28; level++)
    {
        path[2 * level] = '.';
        path[2 * level + 1] = 'a';
    }
    written = written && core::append(out, core::text("\nwide :: function() int64 {\n"));
    if (shape == 0)
    {
        written = written && core::append(out, core::text("    x := s27{}\n    return x")) && core::append(out, core::text(path)) && core::append(out, core::text("\n"));
    }
    else if (shape == 1)
    {
        written = written && core::append(out, core::text("    x := s27{}\n    y := s27{}\n    return x")) && core::append(out, core::text(path)) && core::append(out, core::text(" + y")) && core::append(out, core::text(path)) &&
                  core::append(out, core::text("\n"));
    }
    else
    {
        written = written && core::append(out, core::text("    total := int64(0)\n    {\n        x := s27{}\n        total += x")) && core::append(out, core::text(path)) &&
                  core::append(out, core::text("\n    }\n    {\n        y := s27{}\n        total += y")) && core::append(out, core::text(path)) && core::append(out, core::text("\n    }\n    return total\n"));
    }
    return written && core::append(out, core::text("}\n")) && core::append_byte(out, '\0');
}

void e9916_is_met_at_its_number(test::context_t *context)
{
    // AQ83: a struct of 2^30 bytes compiles, its frame 2^30 (a declaration builds in its own slot, AQ82); two live at
    // once would reach 2^31, E9916 at the function's name; two one after the other share a slot, and compile. At O0
    // and optimized, generated without an entry, so no frame of 2^30 is run.
    const char *const names[] = {"one value of 2^30 bytes", "two values of 2^30 bytes live at once", "two values of 2^30 bytes one after the other"};
    for (uint32_t shape = 0; shape < 3; shape++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _write_frame_memory(&text, shape));
        for (uint32_t level = 0; level < 2; level++)
        {
            PYCO_SCRIPT_CHECK(context, generates_as(context, text.bytes.data, false, level == 1, DEFAULTS, shape == 1 ? codegen::generated_t::limited : codegen::generated_t::generated, shape == 1 ? "E9916 main.pyco 30:1\n" : "", names[shape]));
        }
        core::destroy(&text.bytes);
    }
}

void e9916_counts_made_constants_alike(test::context_t *context)
{
    // A constant past the budget of the whole form is made by code, once before the outermost loop that reads it
    // (006/05 R16), into a place that lives as long as the loop. Two of 2^30 bytes one loop reads are E9916 at both
    // levels; one alone, or each read by a loop of its own, compiles at both: the two are of
    // one type, whose places a frame shares.
    struct program_t
    {
        const char *name;
        const char *text;
        const char *listed;
    };
#define TABLES                                                                                                                   \
    "big :: struct {\n    cells [268435455]int,\n    n int,\n}\n\nLOW :: big { .n = 1 }\n\nHIGH :: big { .n = 2 }\n\n"              \
    "of :: function(&held big, at int) int {\n    return held.cells[at] + held.n\n}\n\nmain :: function(n int) int {\n    sum := 0\n"
    static const program_t PROGRAMS[] = {
        {"one constant of 2^30 bytes", TABLES "    for at in 0 ..< n {\n        sum += of(LOW, at)\n    }\n    return sum\n}\n", ""},
        {"two in one loop", TABLES "    for at in 0 ..< n {\n        sum += of(LOW, at) + of(HIGH, at)\n    }\n    return sum\n}\n", "E9916 main.pyco 14:1\n"},
        {"two in a loop in a loop", TABLES "    for at in 0 ..< n {\n        sum += of(LOW, at)\n        for other in 0 ..< at {\n            sum += of(HIGH, other)\n        }\n    }\n    return sum\n}\n", "E9916 main.pyco 14:1\n"},
        {"two, each in a loop of its own", TABLES "    for at in 0 ..< n {\n        sum += of(LOW, at)\n    }\n    for at in 0 ..< n {\n        sum += of(HIGH, at)\n    }\n    return sum\n}\n", ""},
    };
#undef TABLES
    for (const program_t &program : PROGRAMS)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            PYCO_SCRIPT_CHECK(context, generates_as(context, program.text, false, level == 1, DEFAULTS, program.listed[0] == '\0' ? codegen::generated_t::generated : codegen::generated_t::limited, program.listed, program.name));
        }
    }
}
