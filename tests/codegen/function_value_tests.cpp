// tests/codegen/function_value_tests.cpp - function values below the checker (plans/006-abstraction 01 R14, R15,
// AQ381): IR built by hand over a compiled program, both operations through the IR verifier, the interpreter, codegen,
// the bytecode verifier and both engines, alike at O0 and optimized.

#include "programs.h"

#include "differential/tested_host.h"

#include <stdio.h>

using namespace pyco_script;

static const char VALUES_TEXT[] = "captures :: struct { n int }\n\nvalue :: struct { a int64, b int64 }\n\n"
                                  "add_captured :: function(x int, c captures) int {\n    return x + c.n\n}\n\n"
                                  "twice :: function(x int) int {\n    return x * 2\n}\n\n"
                                  "apply :: function(f value, x int) int {\n    return twice(x)\n}\n\n"
                                  "main :: function() int {\n    c := captures { .n = 2 }\n    total := 0\n    for i in 0 ..< 3 {\n        v := value{}\n        total += add_captured(i, c)\n    }\n"
                                  "    w := value{}\n    total += apply(w, 5)\n    u := value{}\n    return total + twice(20)\n}\n";

// The function named `name`, or the program's count.
static uint32_t _function_named(const built_program_t *built, const char *name)
{
    uint32_t index = 0;
    while (index < built->ir.functions.count && !core::equal(source::text(&built->registry, built->ir.functions.data[index].name), core::text(name)))
    {
        index++;
    }
    return index;
}

// The `n`th instruction of `opcode` in `function`, or UINT32_MAX.
static uint32_t _nth(const ir::function_t *function, ir::opcode_t opcode, uint32_t n)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode && n-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// `row` given accesses of its own, whole slots `slots`, appended to its function's.
static bool _accesses(ir::function_t *function, uint32_t row, const uint32_t *slots, uint32_t count)
{
    function->instructions.data[row].first_access = function->accesses.count;
    function->instructions.data[row].access_count = count;
    bool kept = true;
    for (uint32_t index = 0; index < count && kept; index++)
    {
        kept = core::push(&function->accesses, ir::access_t{.slot = slots[index], .first_index = 0, .index_count = 0});
    }
    return kept;
}

// A make of `made` into the whole slot `slot`, with the captures slot `captures` when not 0, where `row` stood.
static bool _make(ir::function_t *function, uint32_t row, uint32_t made, uint32_t slot, uint32_t captures)
{
    if (row == UINT32_MAX)
    {
        return false;
    }
    const uint32_t slots[2] = {slot, captures};
    ir::instruction_t &instruction = function->instructions.data[row];
    instruction.opcode = ir::opcode_t::function_make;
    instruction.immediate = made;
    instruction.operand_count = 0;
    instruction.result_count = 0;
    return _accesses(function, row, slots, captures != 0 ? 2 : 1);
}

// The call at `row` made a call through the value in the whole slot `slot`, by signature `signature`, passing what it
// passed but `dropped` struct arguments at its accesses' end (a callee's captures, which the value now passes).
static bool _call_through(ir::function_t *function, uint32_t row, uint32_t slot, uint32_t signature, uint32_t dropped)
{
    if (row == UINT32_MAX || function->instructions.data[row].opcode != ir::opcode_t::call)
    {
        return false;
    }
    ir::instruction_t &instruction = function->instructions.data[row];
    uint32_t first = instruction.first_access;
    uint32_t count = instruction.access_count - dropped;
    instruction.opcode = ir::opcode_t::call_indirect;
    instruction.immediate = signature;
    instruction.first_access = function->accesses.count;
    instruction.access_count = 1 + count;
    bool kept = core::push(&function->accesses, ir::access_t{.slot = slot, .first_index = 0, .index_count = 0});
    for (uint32_t index = 0; index < count && kept; index++)
    {
        ir::access_t passed = function->accesses.data[first + index];
        kept = core::push(&function->accesses, passed);
    }
    return kept;
}

// `function`'s struct parameter at slot `slot`, its last parameter, made its captures slot (006/01 R6): its signature a
// run of its own in the program's types and modes, without it.
static bool _captures(ir::program_t *program, uint32_t function, uint32_t slot)
{
    ir::function_t *made = &program->functions.data[function];
    const ir::signature_t was = made->signature;
    ir::signature_t now = {.first_type = program->types.count, .first_mode = program->modes.count, .parameter_count = was.parameter_count - 1, .result_count = was.result_count, .write_back_count = was.write_back_count};
    bool kept = true;
    for (uint32_t index = 0; index < was.parameter_count + was.result_count && kept; index++)
    {
        ir::type_t type = program->types.data[was.first_type + index];
        kept = index == was.parameter_count - 1 || core::push(&program->types, type);
    }
    for (uint32_t index = 0; index + 1 < was.parameter_count && kept; index++)
    {
        semantic::parameter_mode_t mode = program->modes.data[was.first_mode + index];
        kept = core::push(&program->modes, mode);
    }
    made->slots.data[slot].kind = ir::slot_kind_t::captures;
    made->slots.data[slot].index = 0;
    made->signature = now;
    return kept;
}

// The struct `type` made a function value's of signature `signature`: two leaves, 16 bytes, no fields. A function that
// takes one is no host's to call, as the builder has it.
static void _function_value(ir::program_t *program, ir::type_t type, uint32_t signature)
{
    ir::structure_t *structure = &program->structures.data[type._value - ir::TYPE_COUNT];
    structure->kind = ir::structure_kind_t::function;
    structure->signature = signature;
    structure->field_count = 0;
    structure->leaves = 2;
    structure->bytes = 16;
    structure->alignment = 8;
    for (uint32_t index = 0; index < program->functions.count; index++)
    {
        ir::function_t *taking = &program->functions.data[index];
        for (uint32_t parameter = 0; parameter < taking->signature.parameter_count; parameter++)
        {
            taking->callable = taking->callable && program->types.data[taking->signature.first_type + parameter]._value != type._value;
        }
    }
}

// VALUES_TEXT's IR made a program of function values by hand, as 01-2's builder will make it (AQ381): `value` a
// function value's struct of signature 0, `(int32) -> (int32)`, twice's; add_captured's `c` its captures slot, so its
// signature is signature 0 too. `main` makes a value of add_captured with `c` as its captures at every turn of its
// loop, in the loop's block, and calls it there, the make consumed by that call; makes `w` of twice and passes it to
// apply, which calls it through its parameter; and makes `u` of twice and calls it. A struct argument's copy into a
// temporary, which no function value takes, is apply's `w` passed whole, and its temporary made a captures' slot,
// zeroed.
static bool _function_values(built_program_t *built)
{
    ir::program_t *program = &built->ir;
    uint32_t add_captured = _function_named(built, "add_captured");
    uint32_t twice = _function_named(built, "twice");
    uint32_t apply = _function_named(built, "apply");
    uint32_t main = _function_named(built, "main");
    if (main >= program->functions.count || apply >= program->functions.count || twice >= program->functions.count || add_captured >= program->functions.count)
    {
        return false;
    }
    // Signature 0, twice's own run in the program's types and modes.
    if (!core::push(&program->signatures, program->functions.data[twice].signature))
    {
        return false;
    }
    // add_captured's `c` (its slot 1, its last parameter) its captures, so its signature is twice's; `value`, main's
    // s2's type, a function value of signature 0.
    ir::function_t *entry = &program->functions.data[main];
    ir::type_t captures_type = program->functions.data[add_captured].slots.data[1].type;
    if (!_captures(program, add_captured, 1))
    {
        return false;
    }
    _function_value(program, entry->slots.data[2].type, 0);
    // main: s1 c, s2 v, s3 w, s4 u, s5 and s6 temporaries; each row found before any is changed.
    const uint32_t zeros[3] = {_nth(entry, ir::opcode_t::zero, 0), _nth(entry, ir::opcode_t::zero, 1), _nth(entry, ir::opcode_t::zero, 2)};
    const uint32_t calls[3] = {_nth(entry, ir::opcode_t::call, 0), _nth(entry, ir::opcode_t::call, 1), _nth(entry, ir::opcode_t::call, 2)};
    uint32_t copied = _nth(entry, ir::opcode_t::copy, 1);
    bool kept = _make(entry, zeros[0], add_captured, 2, 1) && _call_through(entry, calls[0], 2, 0, 1) && _make(entry, zeros[1], twice, 3, 0);
    // apply's `w`: s3 itself, its temporary s6 a captures' slot, zeroed.
    kept = kept && copied != UINT32_MAX && calls[1] != UINT32_MAX && entry->instructions.data[calls[1]].access_count == 1;
    if (kept)
    {
        entry->slots.data[6].type = captures_type;
        entry->instructions.data[copied].opcode = ir::opcode_t::zero;
        entry->instructions.data[copied].access_count = 1;
        const uint32_t passed[1] = {3};
        kept = _accesses(entry, calls[1], passed, 1);
    }
    kept = kept && _make(entry, zeros[2], twice, 4, 0) && _call_through(entry, calls[2], 4, 0, 0);
    // apply calls `f`, its slot 1, where it called twice.
    ir::function_t *applying = &program->functions.data[apply];
    return kept && _call_through(applying, _nth(applying, ir::opcode_t::call, 0), 1, 0, 0);
}

void function_values_lower_from_the_ir_as_they_run_there(test::context_t *context)
{
    // plans/006-abstraction 01 R14, R15, AQ381: the program above, verified by the IR's verifier, run by the
    // interpreter, generated, verified as bytecode and run by the evaluator and the VM, alike, at O0 and optimized, to
    // (0 + 2) + (1 + 2) + (2 + 2) + twice(5) + twice(20) = 59; add_captured never callable by a host (AQ384).
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, VALUES_TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && _function_values(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = true;
        for (uint32_t index = 0; index < built.ir.functions.count && held; index++)
        {
            held = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        }
        if (held && level == 1)
        {
            held = optimize_program(&built);
        }
        bytecode::verified_program_t program = {};
        held = held && bytecode_runs_alike(context, &built, limits, &message, &program);
        // add_captured, a root function whose captures are no part of its signature, is no host's to call (AQ384).
        uint32_t callable = held ? bytecode::callable_count(bytecode::program(&program)) : 0;
        for (uint32_t index = 0; index < callable && held; index++)
        {
            held = !core::equal(bytecode::function(bytecode::program(&program), bytecode::callable(bytecode::program(&program), index).function).name, core::text("add_captured"));
        }
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.results.count == 1 &&
               outcome.results.data[0] == 59;
        if (!held)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_UNUSED(ir_dump(&built, &out));
            printf("function values, %s: %.*s\n%.*s\n", level == 0 ? "at O0" : "optimized", static_cast<int>(message.bytes.count), message.bytes.data, static_cast<int>(out.bytes.count), out.bytes.data);
            core::destroy(&out.bytes);
        }
        PYCO_SCRIPT_CHECK(context, held);
        interpreter::destroy(&outcome);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// A program of `count` int parameters: with `captures`, `f` of them and a struct `c` made its captures, `main`
// returning 0 (E9910's); else `g` of them called through a value by `main` with the arguments 0 up, the value
// `value`'s (E9909's).
static bool _limit_text(core::string_builder_t *out, uint32_t count, bool captures)
{
    bool written = core::append(out, core::text(captures ? "captures :: struct { n int }\n\nf :: function(" : "value :: struct { a int64, b int64 }\n\ng :: function("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = (index == 0 || core::append(out, core::text(", "))) && core::append_byte(out, 'x') && core::append_unsigned(out, index) && core::append(out, core::text(" int"));
    }
    written = written && core::append(out, core::text(captures ? ", c captures) int {\n    return x0 + c.n\n}\n\nmain :: function() int {\n    return 0\n}\n" : ") int {\n    return x0\n}\n\nmain :: function() int {\n    v := value{}\n    return g("));
    for (uint32_t index = 0; index < count && written && !captures; index++)
    {
        written = (index == 0 || core::append(out, core::text(", "))) && core::append_unsigned(out, index);
    }
    return written && (captures || core::append(out, core::text(")\n}\n"))) && core::append_byte(out, 0);
}

// `_limit_text`'s program patched: `f`'s `c` its captures; or `value` a function value of g's signature, made of g
// where `main` zeroed it and called where `main` called g.
static bool _limit_patch(built_program_t *built, bool captures)
{
    ir::program_t *program = &built->ir;
    if (captures)
    {
        uint32_t f = _function_named(built, "f");
        return f < program->functions.count && program->functions.data[f].slots.count == 2 && _captures(program, f, 1);
    }
    uint32_t g = _function_named(built, "g");
    uint32_t main = _function_named(built, "main");
    if (g >= program->functions.count || main >= program->functions.count || !core::push(&program->signatures, program->functions.data[g].signature))
    {
        return false;
    }
    ir::function_t *entry = &program->functions.data[main];
    _function_value(program, entry->slots.data[1].type, 0);
    uint32_t zeroed = _nth(entry, ir::opcode_t::zero, 0);
    uint32_t called = _nth(entry, ir::opcode_t::call, 0);
    return _make(entry, zeroed, g, 1, 0) && _call_through(entry, called, 1, 0, 0);
}

// `_limit_text`'s program of `count`, patched, at O0 and optimized, ends as `expected` with codegen's `listed`; one
// generated runs alike on bytecode.
// The same limits from source, which 01-2's builder makes (R16): `apply` taking a function type of `count` int
// parameters, given an inline function of as many capturing `base` (`captures`), which it never calls, so the inline
// function's own limit is the one met; or calling through it a module function `g`, its parameter's address a register
// of its frame below the call's window, so 253 arguments fit and 254 pass the frame (R1: the captures' register a + b).
static bool _source_limit_text(core::string_builder_t *out, uint32_t count, bool captures)
{
    bool written = core::append(out, core::text("apply :: function(f function("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = core::append(out, core::text(index == 0 ? "int" : ", int"));
    }
    written = written && core::append(out, core::text(captures ? ") int) int {\n    return 0\n}\n\n" : ") int) int {\n    return f("));
    for (uint32_t index = 0; index < count && written && !captures; index++)
    {
        written = core::append(out, core::text(index == 0 ? "0" : ", 0"));
    }
    written = written && (captures || core::append(out, core::text(")\n}\n\n")));
    if (!captures)
    {
        written = written && core::append(out, core::text("g :: function("));
        for (uint32_t index = 0; index < count && written; index++)
        {
            written = (index == 0 || core::append(out, core::text(", "))) && core::append_byte(out, 'a') && core::append_unsigned(out, index) && core::append(out, core::text(" int"));
        }
        return written && core::append(out, core::text(") int {\n    return a0\n}\n\nmain :: function() int {\n    return apply(g)\n}\n")) && core::append_byte(out, 0);
    }
    written = written && core::append(out, core::text("main :: function() int {\n    base := 1\n    return apply(function("));
    for (uint32_t index = 0; index < count && written; index++)
    {
        written = (index == 0 || core::append(out, core::text(", "))) && core::append_byte(out, 'a') && core::append_unsigned(out, index) && core::append(out, core::text(" int"));
    }
    return written && core::append(out, core::text(") int { return a0 + base })\n}\n")) && core::append_byte(out, 0);
}

static bool _limit_generates(test::context_t *context, uint32_t count, bool captures, codegen::generated_t expected, const char *listed, const char *name, bool from_source = false)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool held = from_source ? _source_limit_text(&text, count, captures) : _limit_text(&text, count, captures);
    for (uint32_t level = 0; level < 2 && held; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, text.bytes.data, &built);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
        held = built.built && (from_source || _limit_patch(&built, captures));
        for (uint32_t index = 0; index < built.ir.functions.count && held; index++)
        {
            held = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        }
        held = held && (level == 0 || optimize_program(&built));
        bytecode::verified_program_t program = {};
        codegen::generated_t generated = held ? generate_bytecode(context, &built, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}, &program, &message, &shown) : codegen::generated_t::refused;
        held = held && generated == expected && core::equal(core::view(&shown), core::text(listed));
        bytecode::destroy(&program);
        if (held && generated == codegen::generated_t::generated)
        {
            const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
            held = bytecode_runs_alike(context, &built, limits, &message);
        }
        if (!held)
        {
            printf("%s, %s: generated %u (%u expected), listing:\n%.*s%.*s\n", name, level == 0 ? "at O0" : "optimized", static_cast<uint32_t>(generated), static_cast<uint32_t>(expected), static_cast<int>(shown.bytes.count), shown.bytes.data,
                   static_cast<int>(message.bytes.count), message.bytes.data);
        }
        core::destroy(&shown.bytes);
        core::destroy(&message.bytes);
        destroy(&built);
    }
    core::destroy(&text.bytes);
    return held;
}

void function_values_meet_the_limits_at_their_numbers(test::context_t *context)
{
    // plans/006-abstraction 01 R16: an inline function's captures are one more parameter, so one that captures takes
    // 254 written ones, and 255 are E9910 at its name; an indirect call's window is its arguments and the value's
    // reference at a + b, so 254 arguments fit the frame's registers and 255 are E9909 at the caller's name, where a
    // direct call of 255 fits (e9910_is_met_at_its_number).
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 254, true, codegen::generated_t::generated, "", "254 parameters and captures"));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 255, true, codegen::generated_t::limited, "E9910 main.pyco 3:1\n", "255 parameters and captures"));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 254, false, codegen::generated_t::generated, "", "an indirect call of 254 arguments"));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 255, false, codegen::generated_t::limited, "E9909 main.pyco 7:1\n", "an indirect call of 255 arguments"));
    // From source (01-2's builder): the same four, an inline function's own name at its `function` word.
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 254, true, codegen::generated_t::generated, "", "254 parameters and captures from source", true));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 255, true, codegen::generated_t::limited, "E9910 main.pyco 7:18\n", "255 parameters and captures from source", true));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 253, false, codegen::generated_t::generated, "", "a call through a parameter of 253 arguments from source", true));
    PYCO_SCRIPT_CHECK(context, _limit_generates(context, 254, false, codegen::generated_t::limited, "E9909 main.pyco 1:1\n", "a call through a parameter of 254 arguments from source", true));
}

// `function` of `built` refused by the IR's verifier with `expected` in its message; printed when not.
static bool _refused(built_program_t *built, uint32_t function, const char *expected, const char *name)
{
    core::string_builder_t message = {.bytes = {.allocator = built->ir.allocator}};
    uint32_t at = 0;
    bool refused = ir::verify(&built->ir, function, &message) == ir::verified_t::violated && core::find(core::view(&message), core::text(expected), &at);
    if (!refused)
    {
        printf("%s: %.*s\n", name, static_cast<int>(message.bytes.count), message.bytes.data);
    }
    core::destroy(&message.bytes);
    return refused;
}

void the_ir_verifier_holds_the_captures_read_only(test::context_t *context)
{
    // plans/006-abstraction 01 R5, R6: an inline function's captures are the caller's, read-only, one slot at most:
    // `bump`'s `&mutable c` made its captures is refused at its write, and add_captured given a second captures slot
    // is refused at its slots.
    static const char BUMP_TEXT[] = "captures :: struct { n int }\n\nbump :: function(x int, &mutable c captures) int {\n    c.n = x\n    return x\n}\n\n"
                                    "main :: function() int {\n    c := captures{}\n    return bump(1, &mutable c)\n}\n";
    built_program_t built = {};
    build_text(context->allocator, BUMP_TEXT, &built);
    uint32_t bump = _function_named(&built, "bump");
    PYCO_SCRIPT_REQUIRE(context, built.built && bump < built.ir.functions.count && _captures(&built.ir, bump, 1));
    PYCO_SCRIPT_CHECK(context, _refused(&built, bump, "it writes an inline function's captures, which are read-only", "a write into the captures"));
    destroy(&built);
    built = {};
    build_text(context->allocator, VALUES_TEXT, &built);
    uint32_t add_captured = _function_named(&built, "add_captured");
    PYCO_SCRIPT_REQUIRE(context, built.built && add_captured < built.ir.functions.count && _captures(&built.ir, add_captured, 1));
    ir::function_t *captured = &built.ir.functions.data[add_captured];
    ir::slot_t second = captured->slots.data[1];
    PYCO_SCRIPT_REQUIRE(context, core::push(&captured->slots, second));
    PYCO_SCRIPT_CHECK(context, _refused(&built, add_captured, "a captures slot is not a plain struct's, index 0, one at most", "two captures slots"));
    destroy(&built);
}

void a_write_back_through_a_function_value_runs_alike(test::context_t *context)
{
    // plans/006-abstraction 01 R1, R3: a scalar `&mutable` parameter's write-back through a call of a value, its
    // signature's result after the declared one: `g(&mutable n, 10)` with n 1 gives 22 and leaves n 11, at O0 and
    // optimized, the interpreter, the evaluator and the VM alike.
    static const char TEXT[] = "value :: struct { a int64, b int64 }\n\ng :: function(&mutable x int, y int) int {\n    x += y\n    return x * 2\n}\n\n"
                               "main :: function() (int, int) {\n    n := 1\n    v := value{}\n    r := g(&mutable n, 10)\n    return r, n\n}\n";
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && _limit_patch(&built, false));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = true;
        for (uint32_t index = 0; index < built.ir.functions.count && held; index++)
        {
            held = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        }
        held = held && (level == 0 || optimize_program(&built)) && bytecode_runs_alike(context, &built, limits, &message);
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.results.count == 2 &&
               outcome.results.data[0] == 22 && outcome.results.data[1] == 11;
        if (!held)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_UNUSED(ir_dump(&built, &out));
            printf("a write-back through a value, %s: %.*s\n%.*s\n", level == 0 ? "at O0" : "optimized", static_cast<int>(message.bytes.count), message.bytes.data, static_cast<int>(out.bytes.count), out.bytes.data);
            core::destroy(&out.bytes);
        }
        PYCO_SCRIPT_CHECK(context, held);
        interpreter::destroy(&outcome);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// W7's program: `measure`'s `c` its captures, a string among them, so they are counted; `main` refills the string
// before each turn's make, as its pin allows, and the third call traps inside the called value.
static const char TRAPPED_TEXT[] = "captures :: struct { s string, n int }\n\nvalue :: struct { a int64, b int64 }\n\n"
                                   "measure :: function(x int, c captures) int {\n    assert(x < 2)\n    return x + c.n\n}\n\n"
                                   "main :: function() int {\n    c := captures { .s = \"abc\", .n = 2 }\n    total := 0\n    for i in 0 ..< 3 {\n        c.s = \"turn\"\n"
                                   "        v := value{}\n        total += measure(i, c)\n    }\n    return total\n}\n";

static bool _trapped_patch(built_program_t *built)
{
    ir::program_t *program = &built->ir;
    uint32_t measure = _function_named(built, "measure");
    uint32_t main = _function_named(built, "main");
    if (measure >= program->functions.count || main >= program->functions.count || !_captures(program, measure, 1) || !core::push(&program->signatures, program->functions.data[measure].signature))
    {
        return false;
    }
    ir::function_t *entry = &program->functions.data[main];
    // main's s1 `c`, s2 `v`; the call's copy of `c` is dropped, the value passing it.
    _function_value(program, entry->slots.data[2].type, 0);
    uint32_t zeroed = _nth(entry, ir::opcode_t::zero, 0);
    uint32_t called = _nth(entry, ir::opcode_t::call, 0);
    return _make(entry, zeroed, measure, 2, 1) && _call_through(entry, called, 2, 0, 1);
}

void a_trap_inside_a_called_value_releases_its_frames(test::context_t *context)
{
    // 005's W7 for 006/01: a call through a value whose captures hold a string, refilled at every turn, traps
    // `assertion_failed` inside the callee at its third; the interpreter, the evaluator and the VM alike, at O0 and
    // optimized, every frame's counted slots released (the case's leak check), the captures the caller's alone.
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_text(context->allocator, TRAPPED_TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && _trapped_patch(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = true;
        for (uint32_t index = 0; index < built.ir.functions.count && held; index++)
        {
            held = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        }
        held = held && (level == 0 || optimize_program(&built)) && bytecode_runs_alike(context, &built, limits, &message);
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.trap == ir::trap_t::assertion_failed;
        if (!held)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_UNUSED(ir_dump(&built, &out));
            printf("a trap inside a called value, %s: trap %u: %.*s\n%.*s\n", level == 0 ? "at O0" : "optimized", static_cast<uint32_t>(outcome.trap), static_cast<int>(message.bytes.count), message.bytes.data,
                   static_cast<int>(out.bytes.count), out.bytes.data);
            core::destroy(&out.bytes);
        }
        PYCO_SCRIPT_CHECK(context, held);
        interpreter::destroy(&outcome);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void function_values_from_source_run_alike(test::context_t *context)
{
    // plans/006-abstraction 01-2: the IR builder's function values from source, each run on the IR and as bytecode at
    // O0 and optimized: a struct passed by value through a call through a value, which codegen emits as a call's
    // copy (AQ390: its check took only `call` for a call); an inline function's captures of a struct and a string,
    // nested, and `this`; `sort_by` on a dynamic and a fixed array, by value and by `&`, with string keys; a built-in
    // made in two forms; a function value passed on; and a declaration of what a call through a value gives, a struct,
    // a result and a vector, the value read before the declaration's slot is taken (AQ545).
    static const char *const PROGRAMS[] = {
        "point :: struct { x int, name string }\n\napply :: function(spot point, read function(point) int) int {\n    return read(spot)\n}\n\n"
        "measure :: function(spot point) int {\n    return spot.x + spot.name.length()\n}\n\nmain :: function() int {\n    return apply(point { .x = 2, .name = \"abc\" }, measure)\n}\n",
        "point :: struct { x int, name string }\n\ncall :: function(read function() int) int {\n    return read()\n}\n\n"
        "main :: function() int {\n    spot := point { .x = 4, .name = \"ab\" }\n    label := \"xyz\"\n    return call(function() int {\n        return call(function() int { return spot.x + label.length() }) + spot.name.length()\n    })\n}\n",
        "counter :: struct { step int }\n\ncall :: function(read function() int) int {\n    return read()\n}\n\ncounter.read :: function() int {\n    return call(function() int { return this.step * 3 })\n}\n\n"
        "main :: function() int {\n    c := counter { .step = 7 }\n    return c.read()\n}\n",
        "point :: struct { x int, name string }\n\nmain :: function() (int, int, string) {\n    spots := [point { .x = 3, .name = \"c\" }, point { .x = 1, .name = \"a\" }, point { .x = 2, .name = \"b\" }]\n"
        "    spots.sort_by(function(&spot point) string { return spot.name })\n    fixed := [3]int{}\n    fixed[0] = 5\n    fixed[2] = -9\n    fixed.sort_by(abs)\n"
        "    spots.sort_by(function(spot point) int { return -spot.x })\n    return fixed[0], fixed[2], spots[0].name\n}\n",
        "import math\n\nboth :: function(a float, b float64, f function(float) float, g function(float64) float64) float64 {\n    return float64(f(a)) + g(b)\n}\n\n"
        "pass_on :: function(value float, f function(float) float) float {\n    return apply(value, f)\n}\n\napply :: function(value float, f function(float) float) float {\n    return f(value)\n}\n\n"
        "main :: function() float64 {\n    return both(4.0, 9.0, math.sqrt, math.sqrt) + float64(pass_on(16.0, math.sqrt))\n}\n",
        "size :: struct { width int, height int, depth int }\n\nfault :: enum { worse, bad(code int) }\n\nholds :: function(make function(int) size, other function(int) (int, size) or fault) int {\n    made := make(3)\n"
        "    outcome := other(made.width)\n    failed := other(9)\n    given := match outcome {\n        .ok(count, value) => count * 100 + value.depth\n        .failed(_) => 0\n    }\n"
        "    bonus := if failed is .failed(_) then 1000000 else 0\n    return given * 10 + made.height + bonus\n}\n\nmaker :: function(n int) size {\n    return size{ .width = n, .height = n + 1, .depth = n + 2 }\n}\n\n"
        "outer :: function(n int) (int, size) or fault {\n    if n > 5 {\n        fail fault.bad(n)\n    }\n    return n, maker(n * 2)\n}\n\nmain :: function() int {\n    return holds(maker, outer)\n}\n",
        "turned :: function(v vec3, turn function(vec3) vec3) float {\n    w := turn(v)\n    return w.x * 100.0 + w.y * 10.0 + w.z\n}\n\nmain :: function() float {\n    s := 2.0\n"
        "    return turned(vec3(1.0, s, 3.0), function(v vec3) vec3 { return vec3(v.z, v.x * s, v.y) })\n}\n",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        char name[64];
        snprintf(name, sizeof(name), "function values from source, program %u", index);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index], name));
    }
}

void a_value_in_parentheses_is_the_value_it_holds(test::context_t *context)
{
    // plans/006-abstraction 01-2, AQ392: parentheses name the value they hold, so a function's name, a parameter passed
    // on, an inline function and a built-in, each in parentheses, are made or passed as each is without them, as an
    // argument and as `sort_by`'s key, each run on the IR and as bytecode at O0 and optimized.
    static const char *const PROGRAMS[] = {
        "apply :: function(value int, f function(int) int) int {\n    return f(value)\n}\n\n"
        "twice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return apply(5, (twice)) + apply(1, ((twice)))\n}\n",
        "apply :: function(value int, f function(int) int) int {\n    return f(value)\n}\n\n"
        "pass_on :: function(value int, transform function(int) int) int {\n    return apply(value, (transform))\n}\n\n"
        "twice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return pass_on(7, twice)\n}\n",
        "apply :: function(value int, f function(int) int) int {\n    return f(value)\n}\n\n"
        "main :: function() (int, int) {\n    offset := 3\n    values := [4, -9, 2]\n"
        "    values.sort_by((function(v int) int { return -v * offset }))\n"
        "    return apply(5, (function(v int) int { return v + offset })) + apply(2, ((function(v int) int { return v * offset }))), values[0]\n}\n",
        "import math\n\napply :: function(value float, f function(float) float) float {\n    return f(value)\n}\n\n"
        "apply_int :: function(value int, f function(int) int) int {\n    return f(value)\n}\n\n"
        "main :: function() (float, int, int) {\n    values := [3, -8, 1]\n    values.sort_by((abs))\n    return apply(16.0, (math.sqrt)), values[2], apply_int(-3, (abs))\n}\n",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        char name[64];
        snprintf(name, sizeof(name), "a function value in parentheses, program %u", index);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index], name));
    }
}

// Whether `files`' `main` gives `wanted`, scalars alone, on the IR and as bytecode at both levels; printed when not.
static bool _modules_give(test::context_t *context, const ir_file_t *files, uint32_t count, core::view_t<const uint64_t> wanted, const char *name)
{
    bool all = true;
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        build_program(context->allocator, files, count, true, &built);
        core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
        const interpreter::limits_t limits = {.recursion_limit = 16, .step_budget = 1000};
        bool held = built.built && (level == 0 || optimize_program(&built)) && bytecode_runs_alike(context, &built, limits, &said);
        differential::tested_host_t tested = {};
        differential::make_tested_host(&tested);
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        interpreter::ran_t ran = interpreter::ran_t::refused;
        held = held && differential::interpret(context->allocator, &built.ir, &built.registry, static_cast<uint32_t>(built.ir.entry), limits, &tested.hosted, &outcome, &ran, &said, plain_forms(&built)) == differential::compared_t::alike;
        held = held && outcome.results.count == wanted.count;
        for (uint32_t index = 0; index < wanted.count && held; index++)
        {
            held = outcome.results.data[index] == wanted.data[index];
        }
        if (!held)
        {
            PYCO_SCRIPT_UNUSED(listing(&built, &said));
            printf("%s, level %u: %.*s%.*s\n", name, level, static_cast<int>(said.bytes.count), said.bytes.data, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
        }
        all = all && held;
        interpreter::destroy(&outcome);
        differential::destroy(&tested);
        core::destroy(&said.bytes);
        destroy(&built);
    }
    return all;
}

void another_modules_function_is_a_value(test::context_t *context)
{
    // AQ709: a function passed by the name its module gives it, `lib.twice`, in parentheses, an instance of a generic
    // named with its type argument, a member of a selective import, one of the host's and one of the language's own
    // modules, each at both levels.
    static const ir_file_t FILES[] = {
        {"main.pyco", "import lib\nimport lib { thrice }\nimport math\nimport test\n\napply :: function(called function(int) int, value int) int {\n    return called(value)\n}\n\n"
                      "root :: function(called function(float) float, value float) float {\n    return called(value)\n}\n\n"
                      "main :: function() (int, int, int, int, int, int, float) {\n    values := [1, 3, 2]\n    values.sort_by(lib.negated)\n"
                      "    return apply(lib.twice, 4), apply((lib.twice), 5), apply(lib.same[int], 6), apply(thrice, 7), apply(test.square, 8), values[0], root(math.sqrt, 81.0)\n}\n"},
        {"lib.pyco", "export twice :: function(value int) int {\n    return value * 2\n}\n\nexport thrice :: function(value int) int {\n    return value * 3\n}\n\n"
                     "export negated :: function(value int) int {\n    return -value\n}\n\nexport same :: function[T](value T) T {\n    return value\n}\n"},
    };
    static const uint64_t WANTED[] = {8, 10, 6, 21, 64, 3, 0x41100000};
    PYCO_SCRIPT_CHECK(context, _modules_give(context, FILES, PYCO_SCRIPT_COUNT_OF(FILES), {.data = WANTED, .count = PYCO_SCRIPT_COUNT_OF(WANTED)}, "another module's function"));
}

void another_modules_types_convert(test::context_t *context)
{
    // AQ710: a conversion to a struct and to an interface by the name its module gives it, beside a distinct
    // type's and an enum's, and a host's struct's.
    static const ir_file_t FILES[] = {
        {"main.pyco", "import lib\nimport test\n\nmine :: distinct lib.point\nyours :: distinct test.particle\n\n"
                      "main :: function() (int, int, int, int, int, int, float) {\n    held := mine(lib.point { .x = 3 })\n    speck := yours(test.particle { .position = vec3(2.5) })\n    spot := lib.point { .x = 5 }\n"
                      "    return lib.point(held).x, lib.point(held).sum(), lib.seen(spot).sum(), lib.seen(spot).sum() + lib.next(lib.seen(spot)), int(lib.tone(1)), int(lib.meters(4)), test.particle(speck).position.y\n}\n"},
        {"lib.pyco", "export point :: struct { x int }\n\nexport point.sum :: function() int {\n    return this.x + 1\n}\n\nexport seen :: interface { sum :: function() int }\n\nexport tone :: enum { low = 1 }\n\nexport meters :: distinct int\n\nexport next :: function(held seen) int {\n    return held.sum() + 1\n}\n"},
    };
    static const uint64_t WANTED[] = {3, 4, 6, 13, 1, 4, 0x40200000};
    PYCO_SCRIPT_CHECK(context, _modules_give(context, FILES, PYCO_SCRIPT_COUNT_OF(FILES), {.data = WANTED, .count = PYCO_SCRIPT_COUNT_OF(WANTED)}, "another module's types"));
}
