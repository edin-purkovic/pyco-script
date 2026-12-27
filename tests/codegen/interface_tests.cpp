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
        core::string_view_t feature = built->model.status == semantic::status_t::unsupported ? semantic::feature_name(built->model.feature) : core::text("");
        printf("; %.*s%s%.*s\n", static_cast<int>(built->violation.bytes.count), built->violation.bytes.data, feature.length > 0 ? " unsupported " : "", static_cast<int>(feature.length), feature.data);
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
    // A struct made an interface after the build changes the program's equality marks, made again as `declare` makes
    // them, which `verify_program` holds (AQ447).
    return kept && ir::equality_marks(program, &program->equatable);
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
        {"an interface value compared", "an interface value, or a value that holds one, is compared", false},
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

void the_ir_verifier_holds_the_equality_marks(test::context_t *context)
{
    // AQ447: the program's equality marks, made once at its declaration, left stale by a struct changed after it:
    // `pair`, compared in main, its first field made the interface `shape`, so it holds one, which no equality may
    // walk. `verify_program` refuses the marks; a function's `verify` presumes the program's tables, which
    // `verify_program` holds once before any function's check (the compiler's order, api/compiler.cpp), so it holds
    // main, reading the marks as given.
    static const char TEXT[] = "shape :: interface {\n    area :: function() int,\n}\n\nsquare :: struct { side int }\n\n"
                               "square.area :: function() int {\n    return this.side\n}\n\npair :: struct { n int, m bool }\n\n"
                               "main :: function() int {\n    a := pair {}\n    b := pair {}\n    held := shape(square { .side = 2 })\n"
                               "    return (if a == b then 1 else 0) + held.area()\n}\n";
    built_program_t built = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, TEXT, &built));
    ir::program_t *program = &built.ir;
    uint32_t pair = UINT32_MAX;
    uint32_t shape = UINT32_MAX;
    for (uint32_t index = 0; index < program->structures.count; index++)
    {
        const ir::structure_t &row = program->structures.data[index];
        pair = row.kind == ir::structure_kind_t::structure && row.field_count == 2 ? index : pair;
        shape = row.kind == ir::structure_kind_t::interface ? index : shape;
    }
    PYCO_SCRIPT_REQUIRE(context, pair != UINT32_MAX && shape != UINT32_MAX && program->equatable.data[pair]);
    program->fields.data[program->structures.data[pair].first_field] = {ir::TYPE_COUNT + shape};
    PYCO_SCRIPT_CHECK(context, _refused(&built, UINT32_MAX, "the program's equality marks are not each struct's as its fields give it", "stale equality marks"));
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bool held = ir::verify(program, _function_named(&built, "main"), &message) == ir::verified_t::held;
    if (!held)
    {
        printf("stale equality marks, main alone: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, held);
    core::destroy(&message.bytes);
    destroy(&built);
}

void interface_values_from_source_run_alike(test::context_t *context)
{
    // plans/006-abstraction 02-2: the IR builder's interface values from source, each run on the IR and as bytecode at
    // O0 and optimized: a struct converted where an interface is expected and its members called, read and `mutable`;
    // a held scalar, a plain enum's, called through its made function (R5); conversions at an argument, a definition, a
    // return, an array literal's element, an `if` and a `match` expression's arms, the conversion written out and a
    // `?shape`; a copy sharing its block before a `mutable` member makes it its own (R6); an element's member; and
    // members called through `?.` in place, a `mutable` one on a value shared with a copy, and on an absent one.
    static const char *const SHAPES = "shape :: interface {\n    area :: function() int,\n    grow :: mutable function(step int) int,\n}\n\n"
                                      "square :: struct { side int, label string }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\n"
                                      "square.grow :: mutable function(step int) int {\n    this.side += step\n    return this.side\n}\n\n"
                                      "line :: struct { length int }\n\nline.area :: function() int {\n    return 0\n}\n\n"
                                      "line.grow :: mutable function(step int) int {\n    this.length += step * 2\n    return this.length\n}\n\n";
    static const char *const MAINS[] = {
        "total :: function(item shape) int {\n    return item.area()\n}\n\nmain :: function() int {\n    held := square { .side = 3, .label = \"a\" }\n    return total(held)\n}\n",
        "main :: function() int {\n    item := shape(square { .side = 2, .label = \"b\" })\n    kept := item\n    grown := item.grow(5)\n    return grown * 100 + kept.area() * 10 + item.area()\n}\n",
        "pick :: function(wide bool) shape {\n    return if wide then square { .side = 4, .label = \"c\" } else line { .length = 1 }\n}\n\n"
        "choose :: function(k int) shape {\n    return match k {\n        0 => square { .side = 5, .label = \"d\" }\n        _ => line { .length = 2 }\n    }\n}\n\n"
        "main :: function() int {\n    items := [pick(true), pick(false), choose(0), choose(1)]\n    sum := 0\n    for item in items {\n        sum += item.area()\n    }\n"
        "    a := items[1].grow(3)\n    b := items[0].grow(1)\n    return sum * 1000 + items[0].area() + items[1].grow(0) + a * 10 + b\n}\n",
        "maybe :: function(given bool) ?shape {\n    if given {\n        return square { .side = 6, .label = \"e\" }\n    }\n    return none\n}\n\n"
        "main :: function() int {\n    held := maybe(true)\n    kept := held\n    absent := maybe(false)\n    a := held?.area() ?? 0\n    b := held?.grow(2) ?? 0\n"
        "    c := held?.area() ?? 0\n    d := absent?.grow(1) ?? 7\n    e := kept?.area() ?? 0\n    return a * 10000 + b * 1000 + c * 100 + d * 10 + e\n}\n",
        "maybe :: function(given bool) ?shape {\n    if given {\n        return square { .side = 6, .label = \"e\" }\n    }\n    return none\n}\n\nmain :: function() int {\n    found := maybe(true) ?? line { .length = 9 }\n    other := maybe(false) ?? line { .length = 9 }\n    return found.area() * 10 + other.grow(1)\n}\n",
    };
    char text[4096];
    static const char *const SCALAR = "sized :: interface {\n    size :: function() int,\n    bump :: mutable function(step int) int,\n}\n\n"
                                      "priority :: enum uint8 { low, high = 7 }\n\npriority.size :: function() int {\n    return int(this) + 1\n}\n\n"
                                      "priority.bump :: mutable function(step int) int {\n    this = priority.high\n    return step\n}\n\n"
                                      "main :: function() int {\n    item := sized(priority.low)\n    before := item.size()\n    got := item.bump(7)\n    return before * 100 + got * 10 + item.size()\n}\n";
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MAINS); index++)
    {
        snprintf(text, sizeof(text), "%s%s", SHAPES, MAINS[index]);
        char name[64];
        snprintf(name, sizeof(name), "interface values from source, program %u", index);
        built_program_t built = {};
        bool made = _built(context, text, &built); // what stopped it, said
        destroy(&built);
        PYCO_SCRIPT_CHECK(context, made && runs_alike(context, text, name));
    }
    built_program_t built = {};
    bool made = _built(context, SCALAR, &built);
    destroy(&built);
    PYCO_SCRIPT_CHECK(context, made && runs_alike(context, SCALAR, "a held scalar's interface value (R5)"));
    // A distinct scalar's, its `mutable` member's write-back stored into the block, read again after it.
    static const char *const DISTINCT = "sized :: interface {\n    size :: function() int,\n    bump :: mutable function(step int) int,\n}\n\n"
                                        "tile :: distinct int\n\ntile.size :: function() int {\n    return int(this) * 3\n}\n\n"
                                        "tile.bump :: mutable function(step int) int {\n    this = this + tile(step)\n    return int(this)\n}\n\n"
                                        "main :: function() int {\n    items := [sized(tile(2)), sized(tile(5))]\n    got := items[1].bump(4)\n    return items[0].size() * 1000 + items[1].size() * 10 + got\n}\n";
    built = {};
    made = _built(context, DISTINCT, &built);
    destroy(&built);
    PYCO_SCRIPT_CHECK(context, made && runs_alike(context, DISTINCT, "a distinct scalar's interface value (R5)"));
}

void interface_holders_run_alike(test::context_t *context)
{
    // plans/006-abstraction 02 R10, R21 and the findings on 006-02-2b-reading, each run on the IR and as bytecode at
    // O0 and optimized: a struct holding an interface value made by a literal that gives it, its member called through
    // the field, `mutable` too, and a copy that shares its block (AQ428); an optional of it asked `== none`, its
    // presence alone (R20); a constant holding an absent `?shape`, translated with its zero slot (AQ429); a distinct
    // type of an interface made from one, converted back by its conversion and called by its own methods, `mutable`
    // too, and converted to another interface its own methods satisfy, held in a struct of it alone (AQ430, AQ432,
    // R21); and a literal of one leaving fields out (AQ495).
    static const char *const COUNTER = "counter :: interface {\n    bump :: mutable function(amount int),\n    value :: function() int,\n}\n\n"
                                       "tally :: struct { count int }\n\ntally.bump :: mutable function(amount int) {\n    this.count += amount\n}\n\n"
                                       "tally.value :: function() int {\n    return this.count\n}\n\n"
                                       "holder :: struct { item counter, tag int }\n\n";
    static const char *const MAINS[] = {
        "main :: function() int {\n    first := holder{ .item = tally{ .count = 3 }, .tag = 1 }\n    second := first\n    first.item.bump(4)\n"
        "    return first.item.value() * 100 + second.item.value() * 10 + first.tag\n}\n",
        "make :: function(given bool) ?holder {\n    if given {\n        return holder{ .item = tally{ .count = 2 }, .tag = 5 }\n    }\n    return none\n}\n\n"
        "main :: function() int {\n    one := make(true)\n    two := make(false)\n    a := if one == none then 1 else 0\n    b := if two == none then 1 else 0\n    c := if one != none then 1 else 0\n"
        "    return a * 100 + b * 10 + c + (one?.tag ?? 0) * 1000\n}\n",
        "slots :: struct { spare ?counter, tag int }\n\nSPARE :: slots{ .tag = 4 }\n\n"
        "main :: function() int {\n    held := SPARE\n    return held.tag * 10 + (if held.spare == none then 1 else 0)\n}\n",
        "handle :: distinct counter\n\nhandle.value :: function() int {\n    return 70\n}\n\n"
        "handle.bump :: mutable function(amount int) {\n    inner := counter(this)\n    inner.bump(amount)\n    this = handle(inner)\n}\n\n"
        "sized :: interface {\n    value :: function() int,\n    bump :: mutable function(amount int),\n}\n\n"
        "main :: function() int {\n    held := handle(counter(tally{ .count = 3 }))\n    back := counter(held)\n    own := held.value()\n"
        "    other := sized(held)\n    kept := other\n    other.bump(5)\n    return back.value() * 1000 + own + kept.value() / 70 + counter(held).value() * 10 + handle(counter(tally{ .count = 1 })).value()\n}\n",
        // `?.` on an array's elements, a `mutable` member in place in an element's payload, present and absent.
        "maybe :: function(given bool) ?counter {\n    if given {\n        return tally{ .count = 2 }\n    }\n    return none\n}\n\n"
        "main :: function() int {\n    items := [maybe(true), maybe(false)]\n    items[0]?.bump(3)\n    items[1]?.bump(4)\n"
        "    return (items[0]?.value() ?? 0) * 10 + (items[1]?.value() ?? 7)\n}\n",
        // The entry's struct results an interface value and a struct holding one, compared by their held types and
        // values, never their blocks' addresses (AQ434).
        "main :: function() (counter, holder) {\n    item := counter(tally{ .count = 4 })\n    return item, holder{ .item = tally{ .count = 6 }, .tag = 2 }\n}\n",
        // A literal leaving fields out, each written with its own default: a scalar's, a string's and a struct's
        // (AQ495).
        "inner :: struct { a int = 6 }\n\nfull :: struct { item counter, n int = 3, m int, name string = \"ab\", deep inner }\n\n"
        "main :: function() int {\n    held := full{ .item = tally{ .count = 2 } }\n"
        "    return held.n * 10000 + held.m * 1000 + held.name.length() * 100 + held.deep.a * 10 + held.item.value()\n}\n",
    };
    char text[4096];
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MAINS); index++)
    {
        snprintf(text, sizeof(text), "%s%s", COUNTER, MAINS[index]);
        char name[64];
        snprintf(name, sizeof(name), "interface holders, program %u", index);
        built_program_t built = {};
        bool made = _built(context, text, &built); // what stopped it, said
        destroy(&built);
        PYCO_SCRIPT_CHECK(context, made && runs_alike(context, text, name));
    }
}

void the_ir_verifier_compares_no_value_holding_an_interface(test::context_t *context)
{
    // AQ435: the IR's `compare` refuses a struct that holds an interface value and an array of them, by
    // `equality_marks`, as it refuses an interface value itself: each copy of the program made a comparison of its two
    // places, refused at it.
    static const char *const TEXT = "counter :: interface {\n    value :: function() int,\n}\n\ntally :: struct { count int }\n\ntally.value :: function() int {\n    return this.count\n}\n\n"
                                    "holder :: struct { item counter, tag int }\n\n"
                                    "main :: function() int {\n    first := holder{ .item = tally{ .count = 3 }, .tag = 1 }\n    second := first\n    items := [counter(tally{ .count = 1 })]\n    other := items\n"
                                    "    return second.tag + other.length() + first.tag + items.length()\n}\n";
    uint32_t forged = 0;
    for (uint32_t which = 0; which < 2; which++)
    {
        built_program_t built = {};
        PYCO_SCRIPT_REQUIRE(context, _built(context, TEXT, &built));
        ir::program_t *program = &built.ir;
        uint32_t main = _function_named(&built, "main");
        PYCO_SCRIPT_REQUIRE(context, main < program->functions.count);
        ir::function_t *entry = &program->functions.data[main];
        uint32_t seen = 0;
        bool broken = false;
        for (uint32_t index = 0; index < entry->instructions.count && !broken; index++)
        {
            ir::instruction_t &row = entry->instructions.data[index];
            ir::type_t type = row.opcode == ir::opcode_t::copy ? entry->slots.data[_slot_of(entry, index, 0)].type : ir::TYPE_NONE;
            bool held = ir::is_structure(type) && !ir::is_interface(program, type) && (ir::is_array(program, type) || ir::structure(program, type).kind == ir::structure_kind_t::structure);
            if (held && seen++ == which)
            {
                row.opcode = ir::opcode_t::equal_structures;
                row.first_result = entry->values.count;
                row.result_count = 1;
                broken = core::push(&entry->values, ir::value_row_t{.kind = ir::value_kind_t::result, .type = ir::TYPE_BOOL, .owner = index, .index = 0, .bits = 0});
            }
        }
        forged += broken ? 1 : 0;
        PYCO_SCRIPT_CHECK(context, broken && _refused(&built, main, "an interface value, or a value that holds one, is compared", which == 0 ? "a struct holding one compared" : "an array of them compared"));
        destroy(&built);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, forged, 2u);
}

// `text`'s main run on the IR to the one int result `expected`, and alike on bytecode at O0 and optimized; said when
// not.
static bool _returns(test::context_t *context, const char *text, int32_t expected, const char *name)
{
    built_program_t built = {};
    bool held = _built(context, text, &built);
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 100000};
    held = held && interpreter::run(&built.ir, static_cast<uint32_t>(built.ir.entry), {.data = nullptr, .count = 0}, limits, &outcome) == interpreter::ran_t::ran && outcome.trap == ir::trap_t::none &&
           outcome.results.count == 1 && static_cast<int32_t>(outcome.results.data[0]) == expected;
    if (!held)
    {
        printf("%s: trap %u, %u results, the first %lld, expected %d\n", name, static_cast<uint32_t>(outcome.trap), outcome.results.count, outcome.results.count > 0 ? static_cast<long long>(static_cast<int32_t>(outcome.results.data[0])) : 0LL,
               expected);
    }
    interpreter::destroy(&outcome);
    destroy(&built);
    return held && runs_alike(context, text, name);
}

void interface_values_give_their_held_types_methods(test::context_t *context)
{
    // Each conversion's table is its pair's, by the checker's types: two distinct types over one scalar, each with its
    // own method, converted to one interface, each called by its own (a table kept by the lowered held type would give
    // the second the first's).
    static const char *const TWO_SCALARS = "sized :: interface {\n    size :: function() int,\n}\n\n"
                                           "tile :: distinct int\n\ntile.size :: function() int {\n    return int(this) * 3\n}\n\n"
                                           "meters :: distinct int\n\nmeters.size :: function() int {\n    return int(this) + 100\n}\n\n"
                                           "main :: function() int {\n    a := sized(tile(2))\n    b := sized(meters(2))\n    return a.size() * 1000 + b.size()\n}\n";
    PYCO_SCRIPT_CHECK(context, _returns(context, TWO_SCALARS, 6102, "two distinct scalars' tables"));
    // AQ442's other forms, as the auditor's probes write them (audit/probes/p0602/triage-022c-1.md): the two in one
    // array in both orders; a struct and a distinct type of it; a plain enum and its distinct type beside two distinct
    // types of one enum with payloads; two distinct types of one interface toward another (R21's struct of it alone);
    // and a `mutable` member of each of two distinct scalars, in copies.
    struct program_t
    {
        const char *text;
        int32_t expected;
    };
    static const program_t FORMS[] = {
        {"sized :: interface {\n    size :: function() int,\n}\n\ntile :: distinct int\nmeters :: distinct int\n\ntile.size :: function() int {\n    return int(this) * 3\n}\n\nmeters.size :: function() int {\n    return int(this) + 100\n}\n\nmain :: function() int {\n    first := sized(tile(2))\n    second := sized(meters(2))\n    return first.size() * 1000 + second.size()\n}\n",
         6102},
        {"sized :: interface {\n    size :: function() int,\n}\n\ntile :: distinct int\nmeters :: distinct int\n\ntile.size :: function() int {\n    return int(this) * 3\n}\n\nmeters.size :: function() int {\n    return int(this) + 100\n}\n\nmain :: function() int {\n    items := []sized{}\n    items.push(meters(1))\n    items.push(tile(1))\n    items.push(meters(2))\n    items.push(tile(2))\n    total := 0\n    for item in items {\n        total = total * 7 + item.size()\n    }\n    return total\n}\n",
         35510},
        {"sized :: interface {\n    size :: function() int,\n}\n\npoint :: struct { x int, y int }\nspot :: distinct point\n\npoint.size :: function() int {\n    return this.x + this.y\n}\n\nspot.size :: function() int {\n    return point(this).x * point(this).y\n}\n\nmain :: function() int {\n    plain := sized(point{ .x = 3, .y = 4 })\n    marked := sized(spot(point{ .x = 3, .y = 4 }))\n    return plain.size() * 100 + marked.size()\n}\n",
         712},
        {"sized :: interface {\n    size :: function() int,\n}\n\nlevel :: enum { low, high }\ngrade :: distinct level\n\nlevel.size :: function() int {\n    return if this == level.high then 2 else 1\n}\n\ngrade.size :: function() int {\n    return if level(this) == level.high then 20 else 10\n}\n\ntoken :: enum { number(value int), blank }\nfirst_kind :: distinct token\nsecond_kind :: distinct token\n\nfirst_kind.size :: function() int {\n    return 300\n}\n\nsecond_kind.size :: function() int {\n    return 4000\n}\n\nmain :: function() int {\n    items := []sized{}\n    items.push(level.high)\n    items.push(grade(level.high))\n    items.push(first_kind(token.number(1)))\n    items.push(second_kind(token.blank))\n    total := 0\n    for item in items {\n        total += item.size()\n    }\n    return total\n}\n",
         4322},
        {"measured :: interface {\n    size :: function() int,\n}\n\nnamed :: interface {\n    code :: function() int,\n}\n\nline :: struct { length int }\n\nline.size :: function() int {\n    return this.length\n}\n\nhandle :: distinct measured\nticket :: distinct measured\n\nhandle.code :: function() int {\n    return measured(this).size() + 10\n}\n\nticket.code :: function() int {\n    return measured(this).size() + 200\n}\n\nmain :: function() int {\n    first := named(handle(measured(line{ .length = 1 })))\n    second := named(ticket(measured(line{ .length = 2 })))\n    return first.code() * 1000 + second.code()\n}\n",
         11202},
        {"stepped :: interface {\n    step :: mutable function(),\n    value :: function() int,\n}\n\nup :: distinct int\ndown :: distinct int\n\nup.step :: mutable function() {\n    this += 1\n}\n\nup.value :: function() int {\n    return int(this)\n}\n\ndown.step :: mutable function() {\n    this -= 1\n}\n\ndown.value :: function() int {\n    return int(this)\n}\n\nmain :: function() int {\n    first := stepped(up(5))\n    second := stepped(down(5))\n    third := second\n    first.step()\n    second.step()\n    second.step()\n    return first.value() * 100 + second.value() * 10 + third.value()\n}\n",
         635},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FORMS); index++)
    {
        char name[64];
        snprintf(name, sizeof(name), "AQ442's form %u", index);
        PYCO_SCRIPT_CHECK(context, _returns(context, FORMS[index].text, FORMS[index].expected, name));
    }
}

void constants_hold_absent_interfaces(test::context_t *context)
{
    // AQ688: an interface has two leaves and no fields, so a constant's bytes are read from the IR's leaves past an
    // absent one only by its count. A struct with an absent interface before, between and after a field of each kind (a
    // number, a string, an array, a fixed array, a map, a vector, an optional struct and an enum's payload, both with
    // one of their own), and under two optionals: an element of a constant array, in a function and named, every field
    // read back. The value worked by hand.
    static const char *const TEXT = "counter :: interface {\n    bump :: mutable function(amount int),\n    value :: function() int,\n}\n\n"
                                         "tally :: struct { count int }\n\n"
                                         "tally.bump :: mutable function(amount int) {\n    this.count += amount\n}\n\n"
                                         "tally.value :: function() int {\n    return this.count\n}\n\n"
                                         "deep :: struct { spare ?counter, a int8, b int64 }\n\n"
                                         "kind :: enum { blank, both(spare ?counter, n int), last(n int) }\n\n"
                                         "full :: struct {\n    first ?counter,\n    n int = 7,\n    name string = \"abc\",\n    second ?counter,\n    items []int = [4, 5],\n"
                                         "    fixed [2]int16 = [8, 9],\n    third ?counter,\n    names [string: int] = [\"k\": 6],\n    at vec2 = vec2 { .x = 1.0, .y = 2.0 },\n"
                                         "    nested ?deep = deep { .a = 3, .b = 4 },\n    made kind = kind.both(none, 5),\n    absent ?deep,\n    deeper ??counter,\n    end int = 2,\n}\n\n"
                                         "read :: function(held full) int64 {\n    made := match held.made {\n        .blank => 0\n"
                                         "        .both(spare, n) => n + (if spare == none then 0 else 4)\n        .last(n) => 9\n    }\n    total := int64(held.n)\n"
                                         "    total = total * 10 + int64(held.name.length())\n    total = total * 10 + int64(held.items.length() * 2 + held.items[1] - 1)\n"
                                         "    total = total * 10 + int64(held.fixed[1])\n    total = total * 10 + int64(held.names[\"k\"] ?? 0)\n    total = total * 10 + int64(held.at.y)\n"
                                         "    total = total * 10 + (held.nested?.b ?? 9)\n    total = total * 10 + int64(held.nested?.a ?? 9)\n    total = total * 10 + int64(made)\n"
                                         "    total = total * 10 + int64(held.end)\n"
                                         "    spares := [held.first == none, held.second == none, held.third == none, held.absent == none, held.deeper == none]\n    for spare in spares {\n"
                                         "        total = total * 2 + (if spare then 1 else 0)\n    }\n    return total\n}\n\n"
                                         "LISTED :: [full{}, full { .end = 1 }]\n\n"
                                         "main :: function() int {\n    held := [full{}, full{ .n = 1 }]\n    held[0].third = tally { .count = 3 }\n    held[0].third?.bump(2)\n"
                                         "    a := read(held[0])\n    b := read(held[1])\n    c := read(LISTED[0])\n    d := read(LISTED[1])\n    e := held[0].third?.value() ?? 0\n"
                                         "    good := a == 7389624352 * 32 + 27 && b == 1389624352 * 32 + 31 && c == 7389624352 * 32 + 31 && d == 7389624351 * 32 + 31\n"
                                         "    return e * 10 + (if good then 1 else 0)\n}\n";
    PYCO_SCRIPT_CHECK(context, _returns(context, TEXT, 51, "constants with absent interfaces"));
}

void built_in_types_satisfy_by_their_methods(test::context_t *context)
{
    // plans/006-abstraction 02 R16 (U1): a string's, an array's, a fixed array's and a map's own methods satisfy an
    // interface's members, each table entry a made function lowered as the method's call is. Every method of 09 and 10
    // called through an interface value, `mutable` ones writing the value the block holds, an index of any integer
    // type, `sort_by`'s key a function value; a copy made before a `mutable` member keeps the value it shares; a
    // distinct string with its base's methods and one of its own. Each program's value worked by hand.
    struct program_t
    {
        const char *name;
        const char *text;
        int32_t expected;
    };
    static const program_t PROGRAMS[] = {
        {"a string's methods",
         "texty :: interface {\n    length :: function() int,\n    byte :: function(index int) uint8,\n    find :: function(text string) ?int,\n    contains :: function(text string) bool,\n"
         "    starts_with :: function(text string) bool,\n    ends_with :: function(text string) bool,\n    trim :: function() string,\n    split :: function(separator string) []string,\n}\n\n"
         "main :: function() int {\n    text := \"  ab,cd \"\n    item := texty(text)\n    total := item.length()\n    total = total * 10 + int(item.byte(2))\n    total = total * 10 + (item.find(\"cd\") ?? 99)\n"
         "    total = total * 2 + (if item.contains(\",\") then 1 else 0)\n    total = total * 2 + (if item.starts_with(\"  a\") then 1 else 0)\n    total = total * 2 + (if item.ends_with(\"x\") then 1 else 0)\n"
         "    total = total * 10 + item.trim().length()\n    total = total * 10 + item.split(\",\").length()\n    return total\n}\n",
         1420652},
        {"an array's methods",
         "stack :: interface {\n    length :: function() int,\n    push :: mutable function(value int),\n    pop :: mutable function() int,\n    last :: function() ?int,\n"
         "    insert :: mutable function(index int64, value int),\n    remove :: mutable function(index uint8) int,\n    clear :: mutable function(),\n    reserve :: mutable function(count int),\n"
         "    contains :: function(value int) bool,\n    index_of :: function(value int) ?int,\n    sort :: mutable function(),\n    reversed :: function() []int,\n    swap :: mutable function(i int, j int16),\n}\n\n"
         "main :: function() int {\n    items := [5, 3, 9]\n    held := stack(items)\n    held.push(1)\n    a := held.pop()\n    held.insert(0, 7)\n    b := held.remove(2)\n    held.sort()\n    held.swap(0, 2)\n"
         "    c := held.last() ?? 0\n    d := held.index_of(7) ?? 9\n    e := if held.contains(9) then 1 else 0\n    f := held.reversed()[0]\n    held.reserve(10)\n    g := held.length()\n"
         "    kept := held\n    held.clear()\n    h := held.length()\n    i := kept.length()\n    j := items.length()\n"
         "    return ((((((((a * 10 + b) * 10 + c) * 10 + d) * 10 + e) * 10 + f) * 10 + g) * 10 + h) * 10 + i) * 10 + j\n}\n",
         1351153033},
        {"an array's sort_by, a fixed array's and a map's methods",
         "ranked :: interface {\n    sort_by :: mutable function(key function(int) int),\n    last :: function() ?int,\n}\n\n"
         "trio :: interface {\n    length :: function() int,\n    contains :: function(value int) bool,\n    reversed :: function() [3]int,\n    swap :: mutable function(i int, j int),\n    sort :: mutable function(),\n}\n\n"
         "mapped :: interface {\n    length :: function() int,\n    contains :: function(key string) bool,\n    remove :: mutable function(key string) ?int,\n    keys :: function() []string,\n"
         "    values :: function() []int,\n    clear :: mutable function(),\n}\n\n"
         "made :: function() [3]int {\n    return [4, 6, 5]\n}\n\n"
         "main :: function() int {\n    items := [3, 1, 2]\n    held := ranked(items)\n    held.sort_by(function(value int) int { return -value })\n    a := held.last() ?? 0\n"
         "    fixed := trio(made())\n    fixed.sort()\n    fixed.swap(0, 2)\n    flipped := fixed.reversed()\n    b := flipped[0]\n    c := if fixed.contains(5) then fixed.length() else 0\n"
         "    scores := [\"a\": 1, \"b\": 2]\n    map := mapped(scores)\n    d := map.remove(\"a\") ?? 0\n    e := map.length()\n    f := if map.contains(\"b\") then 1 else 0\n"
         "    g := map.keys().length() * 10 + map.values()[0]\n    map.clear()\n    h := map.length()\n"
         "    return ((((((a * 10 + b) * 10 + c) * 10 + d) * 10 + e) * 10 + f) * 100 + g) * 10 + h\n}\n",
         143111120},
        {"a distinct string's methods, its base's and its own",
         "named :: interface {\n    length :: function() int,\n    loud :: function() int,\n}\n\n"
         "word :: distinct string\n\nword.loud :: function() int {\n    return string(this).length() * 100\n}\n\n"
         "main :: function() int {\n    item := named(word(\"abc\"))\n    return item.length() + item.loud()\n}\n",
         303},
    };
    for (const program_t &one : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, _returns(context, one.text, one.expected, one.name));
    }
    // An array of structs: its elements by their places, pushed, inserted, sought, removed and popped.
    static const char *const RECORDS = "point :: struct { x int, y int }\n\n"
                                       "points :: interface {\n    push :: mutable function(value point),\n    insert :: mutable function(index int, value point),\n"
                                       "    contains :: function(value point) bool,\n    index_of :: function(value point) ?int,\n    remove :: mutable function(index int) point,\n"
                                       "    pop :: mutable function() point,\n    length :: function() int,\n}\n\n"
                                       "main :: function() int {\n    held := points([]point{})\n    held.push(point{ .x = 1, .y = 2 })\n    held.insert(0, point{ .x = 3, .y = 4 })\n"
                                       "    a := if held.contains(point{ .x = 1, .y = 2 }) then 1 else 0\n    b := held.index_of(point{ .x = 1, .y = 2 }) ?? 9\n    c := held.remove(0).x\n"
                                       "    d := held.pop().y\n    return ((a * 10 + b) * 10 + c) * 10 + d + held.length() * 10000\n}\n";
    PYCO_SCRIPT_CHECK(context, _returns(context, RECORDS, 1132, "an array of structs' methods"));
    // A trap inside a made function, `pop` of an empty array through an interface value: alike at every level.
    static const char *const EMPTY = "stack :: interface {\n    pop :: mutable function() int,\n}\n\nmain :: function() int {\n    held := stack([]int{})\n    return held.pop()\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, EMPTY, "an empty array's pop through an interface"));
}
