// tests/codegen/interface_tests.cpp - interface values below the checker (plans/006-abstraction 02 R1 to R6, R12): IR
// built by hand over a compiled program, as 02-2's builder will make it, its operations through the IR verifier, the
// interpreter, codegen, the bytecode verifier and both engines, alike at O0 and optimized.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// `shape` stands for the interface, a struct of two leaves and 16 bytes as an interface value is; `square` holds a
// string, so its block's counts are walked; `wrap` is the struct of one `int` a held scalar's receiver is (R5).
static const char SHAPES_TEXT[] = "square :: struct { side int, hits int, label string }\n\nwrap :: struct { n int }\n\nshape :: struct { a int64, b int64 }\n\n"
                                  "area :: function(&s square) int {\n    return s.side * s.side\n}\n\n"
                                  "hit :: function(&mutable s square, step int) int {\n    s.hits += step\n    return s.hits\n}\n\n"
                                  "doubled :: function(&w wrap) int {\n    return w.n * 2\n}\n\n"
                                  "grow :: function(&mutable w wrap, step int) int {\n    w.n += step\n    return w.n\n}\n\n"
                                  "main :: function() int {\n    sq := square { .side = 3, .hits = 0, .label = \"sq\" }\n    n := wrap { .n = 7 }\n"
                                  "    v := shape{}\n    w := shape{}\n    s := shape{}\n    a := area(sq)\n    b := hit(&mutable sq, 2)\n    c := hit(&mutable sq, 5)\n"
                                  "    d := area(sq)\n    e := doubled(n)\n    f := grow(&mutable n, 3)\n    return a + b * 10 + c * 100 + d * 1000 + e * 10000 + f * 100000\n}\n";

// `text` built into `built`; when it is not, its diagnostics' codes and the IR verifier's violation printed.
static bool _built(test::context_t *context, const char *text, built_program_t *built)
{
    build_text(context->allocator, text, built);
    if (!built->built)
    {
        printf("not built (compiled %d):", built->compiled ? 1 : 0);
        for (uint32_t index = 0; index < diagnostics::count(&built->diagnostics); index++)
        {
            core::string_view_t code = diagnostics::code_text(diagnostics::diagnostic(&built->diagnostics, index).code);
            printf(" %.*s", static_cast<int>(code.length), code.data);
        }
        printf("; %.*s\n", static_cast<int>(built->violation.bytes.count), built->violation.bytes.data);
    }
    return built->built;
}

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

// The `n`th call of `callee` in `function`, or UINT32_MAX.
static uint32_t _call_of(const ir::function_t *function, uint32_t callee, uint32_t n)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode == ir::opcode_t::call && row.immediate == callee && n-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// The `n`th `zero` of a whole slot of `type` in `function`, or UINT32_MAX.
static uint32_t _zero_of(const ir::function_t *function, ir::type_t type, uint32_t n)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode == ir::opcode_t::zero && ir::same(function->slots.data[function->accesses.data[row.first_access].slot].type, type) && n-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// The slot of `row`'s access at `index`.
static uint32_t _slot_of(const ir::function_t *function, uint32_t row, uint32_t index)
{
    return function->accesses.data[function->instructions.data[row].first_access + index].slot;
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

// The value of the `int32` constant `bits` in `function`, interned as the builder interns its constants; UINT32_MAX
// when refused.
static uint32_t _constant(ir::function_t *function, uint64_t bits)
{
    for (uint32_t index = 0; index < function->values.count; index++)
    {
        const ir::value_row_t &row = function->values.data[index];
        if (row.kind == ir::value_kind_t::constant && ir::same(row.type, ir::TYPE_INT32) && row.bits == bits)
        {
            return index;
        }
    }
    uint32_t index = function->values.count;
    return core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::constant, .type = ir::TYPE_INT32, .owner = 0, .index = 0, .bits = bits}) ? index : UINT32_MAX;
}

// The zero at `row` made an interface value's make into its slot, of table `table`: the struct in slot `held`, or
// with `held` UINT32_MAX the scalar constant `bits`.
static bool _make(ir::function_t *function, uint32_t row, uint32_t table, uint32_t held, uint64_t bits)
{
    if (row == UINT32_MAX)
    {
        return false;
    }
    const uint32_t slots[2] = {_slot_of(function, row, 0), held};
    ir::instruction_t &instruction = function->instructions.data[row];
    instruction.immediate = table;
    instruction.result_count = 0;
    if (held != UINT32_MAX)
    {
        instruction.opcode = ir::opcode_t::interface_make;
        instruction.operand_count = 0;
        return _accesses(function, row, slots, 2);
    }
    uint32_t value = _constant(function, bits);
    instruction.opcode = ir::opcode_t::interface_make_value;
    instruction.first_operand = function->operands.count;
    instruction.operand_count = 1;
    return value != UINT32_MAX && core::push(&function->operands, ir::value_t{value}) && _accesses(function, row, slots, 1);
}

// The zero at `row` made a copy into its slot from slot `from`.
static bool _copy(ir::function_t *function, uint32_t row, uint32_t from)
{
    if (row == UINT32_MAX)
    {
        return false;
    }
    const uint32_t slots[2] = {_slot_of(function, row, 0), from};
    function->instructions.data[row].opcode = ir::opcode_t::copy;
    return _accesses(function, row, slots, 2);
}

// The call at `row` made a call of member `member` of the interface value in slot `slot`, a `mutable` one's row when
// `writes`: its first access, its receiver, dropped, the value's slot in its place, its operands and results as they
// were.
static bool _member_call(ir::function_t *function, uint32_t row, uint32_t slot, uint32_t member, bool writes)
{
    if (row == UINT32_MAX || function->instructions.data[row].opcode != ir::opcode_t::call)
    {
        return false;
    }
    ir::instruction_t &instruction = function->instructions.data[row];
    instruction.opcode = writes ? ir::opcode_t::member_call_mutable : ir::opcode_t::member_call;
    instruction.immediate = member;
    function->accesses.data[instruction.first_access] = ir::access_t{.slot = slot, .first_index = 0, .index_count = 0};
    return true;
}

// A signature of the program's: `parameters` int parameters by value and one int result, its own run in the program's
// types and modes; its index, or UINT32_MAX when refused.
static uint32_t _int_signature(ir::program_t *program, uint32_t parameters)
{
    ir::signature_t made = {.first_type = program->types.count, .first_mode = program->modes.count, .parameter_count = parameters, .result_count = 1, .write_back_count = 0};
    bool kept = true;
    for (uint32_t index = 0; index < parameters + 1 && kept; index++)
    {
        kept = core::push(&program->types, ir::TYPE_INT32);
    }
    for (uint32_t index = 0; index < parameters && kept; index++)
    {
        kept = core::push(&program->modes, semantic::parameter_mode_t::value);
    }
    uint32_t signature = program->signatures.count;
    return kept && core::push(&program->signatures, made) ? signature : UINT32_MAX;
}

// `type` made an interface of two members, `area() int` and `mutable hit(step int) int` (R3), with a table for `square`
// of area and hit and one for `int` of doubled and grow, whose receiver is a `wrap` (R5): tables 0 and 1.
static bool _interface(built_program_t *built, ir::type_t type, ir::type_t held)
{
    ir::program_t *program = &built->ir;
    uint32_t functions[4] = {_function_named(built, "area"), _function_named(built, "hit"), _function_named(built, "doubled"), _function_named(built, "grow")};
    for (uint32_t index = 0; index < 4; index++)
    {
        if (functions[index] >= program->functions.count)
        {
            return false;
        }
    }
    uint32_t plain = _int_signature(program, 0);
    uint32_t writing = _int_signature(program, 1);
    ir::structure_t *structure = &program->structures.data[type._value - ir::TYPE_COUNT];
    structure->kind = ir::structure_kind_t::interface;
    structure->field_count = 0;
    structure->leaves = 2;
    structure->bytes = 16;
    structure->alignment = 8;
    structure->depth = 1;
    structure->strings = true; // its block counted (R2)
    structure->first_member = program->members.count;
    structure->member_count = 2;
    bool kept = plain != UINT32_MAX && writing != UINT32_MAX && core::push(&program->members, ir::interface_member_t{.signature = plain, .is_mutable = false}) &&
                core::push(&program->members, ir::interface_member_t{.signature = writing, .is_mutable = true});
    kept = kept && core::push(&program->method_tables, ir::method_table_t{.interface = type, .held = held, .first_function = 0}) &&
           core::push(&program->method_tables, ir::method_table_t{.interface = type, .held = ir::TYPE_INT32, .first_function = 2});
    for (uint32_t index = 0; index < 4 && kept; index++)
    {
        kept = core::push(&program->method_table_functions, functions[index]);
    }
    return kept;
}

// SHAPES_TEXT's IR made a program of interface values by hand: `shape` the interface, `v` made of `sq` by table 0, `w`
// a copy of `v`, sharing its block, `s` made of the scalar 7 by table 1; area and hit called as members of `v` and `w`,
// hit first on `w`, whose shared block is copied, then on `v`, whose block is its own by then; doubled and grow as
// members of `s`.
static bool _shapes(built_program_t *built)
{
    ir::program_t *program = &built->ir;
    uint32_t main = _function_named(built, "main");
    uint32_t area = _function_named(built, "area");
    uint32_t hit = _function_named(built, "hit");
    uint32_t doubled = _function_named(built, "doubled");
    uint32_t grow = _function_named(built, "grow");
    if (main >= program->functions.count || area >= program->functions.count || hit >= program->functions.count || doubled >= program->functions.count || grow >= program->functions.count)
    {
        return false;
    }
    ir::function_t *entry = &program->functions.data[main];
    uint32_t first_area = _call_of(entry, area, 0);
    if (first_area == UINT32_MAX)
    {
        return false;
    }
    uint32_t square_slot = _slot_of(entry, first_area, 0);
    ir::type_t square = entry->slots.data[square_slot].type;
    // `shape`, the type of `v`: the first zero's whose slot is not `sq`'s or `n`'s, as the source declares them.
    ir::type_t shape = ir::TYPE_NONE;
    for (uint32_t index = 0; index < entry->instructions.count && ir::same(shape, ir::TYPE_NONE); index++)
    {
        const ir::instruction_t &row = entry->instructions.data[index];
        if (row.opcode == ir::opcode_t::zero)
        {
            ir::type_t zeroed = entry->slots.data[_slot_of(entry, index, 0)].type;
            shape = ir::same(zeroed, square) || ir::structure(program, zeroed).field_count == 1 ? ir::TYPE_NONE : zeroed;
        }
    }
    if (ir::same(shape, ir::TYPE_NONE) || !_interface(built, shape, square))
    {
        return false;
    }
    // Each row found before any is changed: the three zeros of `shape`, then the calls.
    const uint32_t zeros[3] = {_zero_of(entry, shape, 0), _zero_of(entry, shape, 1), _zero_of(entry, shape, 2)};
    const uint32_t calls[6] = {first_area, _call_of(entry, hit, 0), _call_of(entry, hit, 1), _call_of(entry, area, 1), _call_of(entry, doubled, 0), _call_of(entry, grow, 0)};
    if (zeros[0] == UINT32_MAX || zeros[1] == UINT32_MAX || zeros[2] == UINT32_MAX)
    {
        return false;
    }
    uint32_t v = _slot_of(entry, zeros[0], 0);
    uint32_t w = _slot_of(entry, zeros[1], 0);
    uint32_t s = _slot_of(entry, zeros[2], 0);
    return _make(entry, zeros[0], 0, square_slot, 0) && _copy(entry, zeros[1], v) && _make(entry, zeros[2], 1, UINT32_MAX, 7) && _member_call(entry, calls[0], v, 0, false) &&
           _member_call(entry, calls[1], w, 1, true) && _member_call(entry, calls[2], v, 1, true) && _member_call(entry, calls[3], w, 0, false) && _member_call(entry, calls[4], s, 0, false) &&
           _member_call(entry, calls[5], s, 1, true);
}

// Every function of `built` and its tables through the IR's verifier; its message into `message` when not held.
static bool _verified(built_program_t *built, core::string_builder_t *message)
{
    bool held = ir::verify_program(&built->ir, message) == ir::verified_t::held;
    for (uint32_t index = 0; index < built->ir.functions.count && held; index++)
    {
        held = ir::verify(&built->ir, index, message) == ir::verified_t::held;
    }
    return held;
}

void interface_values_lower_from_the_ir_as_they_run_there(test::context_t *context)
{
    // plans/006-abstraction 02 R1 to R6, R12: the program above, verified by the IR's verifier, run by the
    // interpreter, generated, verified as bytecode and run by the evaluator and the VM, alike, at O0 and optimized:
    // area 9; hit on `w` 2, its block copied from `v`'s; hit on `v` 5, in place; area through `w` 9; doubled 14 and
    // grow 10 on the scalar 7: 9 + 2 * 10 + 5 * 100 + 9 * 1000 + 14 * 10000 + 10 * 100000 = 1149529. Every block, and
    // the label each square block counts, released by the run's end, which the engines' allocators hold.
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        PYCO_SCRIPT_REQUIRE(context, _built(context, SHAPES_TEXT, &built) && _shapes(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = _verified(&built, &message);
        held = held && (level == 0 || optimize_program(&built));
        bytecode::verified_program_t program = {};
        held = held && bytecode_runs_alike(context, &built, limits, &message, &program);
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.trap == ir::trap_t::none &&
               outcome.results.count == 1 && outcome.results.data[0] == 1149529;
        if (!held)
        {
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_UNUSED(ir_dump(&built, &out));
            printf("interface values, %s: %.*s\n%.*s\n", level == 0 ? "at O0" : "optimized", static_cast<int>(message.bytes.count), message.bytes.data, static_cast<int>(out.bytes.count), out.bytes.data);
            core::destroy(&out.bytes);
        }
        PYCO_SCRIPT_CHECK(context, held);
        interpreter::destroy(&outcome);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void an_empty_interface_value_traps_at_its_call(test::context_t *context)
{
    // plans/006-abstraction 02 R4: a member call of a zero interface value traps `empty_interface`, before its depth
    // and its step: `u` left zero and area called as its member, with a step budget of 1 that the call's step would
    // pass, so a step counted first would trap `budget_exhausted` instead. Alike on the interpreter, the evaluator and
    // the VM, at O0 and optimized.
    static const char TEXT[] = "square :: struct { side int, hits int, label string }\n\nwrap :: struct { n int }\n\nshape :: struct { a int64, b int64 }\n\n"
                               "area :: function(&s square) int {\n    return s.side * s.side\n}\n\n"
                               "hit :: function(&mutable s square, step int) int {\n    s.hits += step\n    return s.hits\n}\n\n"
                               "doubled :: function(&w wrap) int {\n    return w.n * 2\n}\n\n"
                               "grow :: function(&mutable w wrap, step int) int {\n    w.n += step\n    return w.n\n}\n\n"
                               "main :: function() int {\n    sq := square { .side = 3, .hits = 0, .label = \"sq\" }\n    u := shape{}\n    return area(sq)\n}\n";
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 1};
    for (uint32_t level = 0; level < 2; level++)
    {
        built_program_t built = {};
        PYCO_SCRIPT_REQUIRE(context, _built(context, TEXT, &built));
        ir::program_t *program = &built.ir;
        uint32_t main = _function_named(&built, "main");
        uint32_t area = _function_named(&built, "area");
        PYCO_SCRIPT_REQUIRE(context, main < program->functions.count && area < program->functions.count);
        ir::function_t *entry = &program->functions.data[main];
        uint32_t call = _call_of(entry, area, 0);
        PYCO_SCRIPT_REQUIRE(context, call != UINT32_MAX);
        ir::type_t square = entry->slots.data[_slot_of(entry, call, 0)].type;
        uint32_t zeroed = UINT32_MAX;
        for (uint32_t index = 0; index < entry->instructions.count && zeroed == UINT32_MAX; index++)
        {
            if (entry->instructions.data[index].opcode == ir::opcode_t::zero && !ir::same(entry->slots.data[_slot_of(entry, index, 0)].type, square))
            {
                zeroed = index;
            }
        }
        PYCO_SCRIPT_REQUIRE(context, zeroed != UINT32_MAX);
        uint32_t u = _slot_of(entry, zeroed, 0);
        PYCO_SCRIPT_REQUIRE(context, _interface(&built, entry->slots.data[u].type, square) && _member_call(entry, call, u, 0, false));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = _verified(&built, &message) && (level == 0 || optimize_program(&built)) && bytecode_runs_alike(context, &built, limits, &message);
        interpreter::outcome_t outcome = {.allocator = context->allocator};
        held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.trap == ir::trap_t::empty_interface;
        if (!held)
        {
            printf("an empty interface value, %s: trap %u: %.*s\n", level == 0 ? "at O0" : "optimized", static_cast<uint32_t>(outcome.trap), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        interpreter::destroy(&outcome);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// `function` of `built` refused by the IR's verifier with `expected` in its message, or the program's tables when
// `function` is UINT32_MAX; printed when not.
static bool _refused(built_program_t *built, uint32_t function, const char *expected, const char *name)
{
    core::string_builder_t message = {.bytes = {.allocator = built->ir.allocator}};
    uint32_t at = 0;
    ir::verified_t verified = function == UINT32_MAX ? ir::verify_program(&built->ir, &message) : ir::verify(&built->ir, function, &message);
    bool refused = verified == ir::verified_t::violated && core::find(core::view(&message), core::text(expected), &at);
    if (!refused)
    {
        printf("%s: %.*s\n", name, static_cast<int>(message.bytes.count), message.bytes.data);
    }
    core::destroy(&message.bytes);
    return refused;
}

void the_ir_verifier_holds_interface_values(test::context_t *context)
{
    // plans/006-abstraction 02 R3, R5, R6, R9, R12: each of the IR verifier's rules for interface values, broken once
    // on SHAPES_TEXT's program, which it holds whole: a member call's row not its member's (`mutable` or not); a
    // member past its interface's; a make of another table's held type; an interface value compared; a table's entry
    // taking its receiver by the other mode; and a table's functions not where the previous one's end.
    struct case_t
    {
        const char *name;
        const char *expected;
        bool program; // the tables' rule, else main's
    };
    static const case_t CASES[] = {
        {"a plain row for a mutable member", "a member call's row is not its member's", false},
        {"a member past the interface's", "names no member of its interface", false},
        {"a make of another held type", "holds no value of its table's held type", false},
        {"an interface value compared", "an interface value is compared", false},
        {"an entry by the other mode", "its functions are no run where the previous one's end, each its member's", true},
        {"a table's functions out of their run", "its functions are no run where the previous one's end, each its member's", true},
    };
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(CASES); which++)
    {
        built_program_t built = {};
        PYCO_SCRIPT_REQUIRE(context, _built(context, SHAPES_TEXT, &built) && _shapes(&built));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, _verified(&built, &message));
        core::destroy(&message.bytes);
        ir::program_t *program = &built.ir;
        uint32_t main = _function_named(&built, "main");
        ir::function_t *entry = &program->functions.data[main];
        bool broken = false;
        for (uint32_t index = 0; index < entry->instructions.count && !broken; index++)
        {
            ir::instruction_t &row = entry->instructions.data[index];
            switch (which)
            {
            case 0:
                broken = row.opcode == ir::opcode_t::member_call_mutable;
                row.opcode = broken ? ir::opcode_t::member_call : row.opcode;
                break;
            case 1:
                broken = row.opcode == ir::opcode_t::member_call;
                row.immediate = broken ? 2 : row.immediate;
                break;
            case 2:
                broken = row.opcode == ir::opcode_t::interface_make;
                row.immediate = broken ? 1 : row.immediate;
                break;
            case 3:
                // The copy of `v` into `w` made a comparison of the two.
                broken = row.opcode == ir::opcode_t::copy && ir::is_interface(program, entry->slots.data[_slot_of(entry, index, 0)].type);
                if (broken)
                {
                    row.opcode = ir::opcode_t::equal_structures;
                    row.first_result = entry->values.count;
                    row.result_count = 1;
                    broken = core::push(&entry->values, ir::value_row_t{.kind = ir::value_kind_t::result, .type = ir::TYPE_BOOL, .owner = index, .index = 0, .bits = 0});
                }
                break;
            default:
                break;
            }
        }
        if (which == 4)
        {
            // area, the first entry, takes its receiver by `&mutable`.
            uint32_t area = program->method_table_functions.data[0];
            broken = core::push(&program->modes, semantic::parameter_mode_t::mutable_reference);
            ir::signature_t &signature = program->functions.data[area].signature;
            uint32_t first = program->modes.count - 1;
            for (uint32_t index = 1; index < signature.parameter_count && broken; index++)
            {
                semantic::parameter_mode_t mode = program->modes.data[signature.first_mode + index];
                broken = core::push(&program->modes, mode);
            }
            signature.first_mode = first;
        }
        if (which == 5)
        {
            program->method_tables.data[1].first_function = 1;
            broken = true;
        }
        PYCO_SCRIPT_CHECK(context, broken && _refused(&built, CASES[which].program ? UINT32_MAX : main, CASES[which].expected, CASES[which].name));
        destroy(&built);
    }
}
