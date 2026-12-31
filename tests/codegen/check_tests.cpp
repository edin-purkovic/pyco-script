// tests/codegen/check_tests.cpp - R5's structural check against wrong code (plans/003 07, 07-2's AQ3): a function
// driven through codegen's steps as generate() drives it, allocated, emitted and checked, with one thing broken between
// them, each a mistake the check exists to find: two values live at once given one register, a call's window moved from
// where its results are read or lowered over a value live across it, an instruction encoded with another register than
// its note says, an edge's renames dropped, and a back edge's alone, which only the join of a block's paths can find.
// Each must be a violation, and the same function unbroken must hold, so the check is shown to read the code and never
// to pass what it should not. The internals are reached by their path (docs/claude/layout.md).

#include "programs.h"

#include <pyco-script/src/codegen/generator.h>

#include <stdio.h>

using namespace pyco_script;

enum class _breakage_t : uint32_t
{
    none = 0,
    shared_register,   // the first instruction's result given the register of the function's first parameter
    moved_window,      // the first call's window one register higher than its results' registers
    lowered_window,    // the first call's window at r0, under a value live across it
    other_encoding,    // the first instruction's written register re-encoded one higher
    dropped_renames,   // every edge's renames forgotten
    back_edge_renames, // a loop's back edges' renames forgotten, its entry's kept
};

// The function `index` of `built`'s IR through the allocation, the emission and the check, broken as `breakage` says;
// how the check ended, its text in `message`.
static ir::verified_t _checked(test::context_t *context, built_program_t *built, uint32_t index, _breakage_t breakage, core::string_builder_t *message)
{
    const allocator_t *allocator = context->allocator;
    const ir::program_t *ir = &built->ir;
    const ir::function_t *function = &ir->functions.data[index];
    bytecode::builder_t builder = bytecode::make_builder(allocator, false, nullptr, 0, 0, 0);
    bytecode::type_t types[2 * bytecode::PARAMETERS_MAXIMUM] = {};
    uint32_t parameters = function->signature.parameter_count;
    uint32_t results = function->signature.result_count;
    for (uint32_t slot = 0; slot < parameters + results; slot++)
    {
        types[slot] = codegen::type_of(ir->types.data[function->signature.first_type + slot]);
    }
    // The IR's modes as codegen gives them, numbered as the bytecode's are.
    bytecode::parameter_mode_t modes[bytecode::PARAMETERS_MAXIMUM] = {};
    for (uint32_t slot = 0; slot < parameters; slot++)
    {
        modes[slot] = static_cast<bytecode::parameter_mode_t>(static_cast<uint32_t>(ir->modes.data[function->signature.first_mode + slot]));
    }
    codegen::_lookup_t lookup = {.rows = {.allocator = allocator}};
    codegen::_function_state_t state = codegen::_make_state(allocator, 0);
    state.ir = ir;
    state.function = function;
    state.index = index;
    state.lookup = &lookup;
    state.builder = &builder;
    state.message = message;
    state.moves = codegen::_make_moves(allocator);
    state.hoisting = true;
    ir::verified_t checked = ir::verified_t::refused;
    bool kept = state.moves != nullptr &&
                bytecode::begin_function(&builder, core::text("checked"), function->name, {.data = types, .count = parameters}, {.data = modes, .count = parameters}, {.data = types + parameters, .count = results}, function->signature.write_back_count) == bytecode::built_t::kept &&
                codegen::_allocate(&state) && !state.out_of_registers;
    if (kept && breakage == _breakage_t::shared_register)
    {
        const ir::block_t &entry = function->blocks.data[0];
        const ir::instruction_t &first = function->instructions.data[entry.first_instruction];
        state.registers.data[first.first_result] = state.registers.data[entry.first_parameter];
    }
    if (kept && (breakage == _breakage_t::moved_window || breakage == _breakage_t::lowered_window))
    {
        for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
        {
            if (function->instructions.data[instruction].opcode == ir::opcode_t::call)
            {
                state.windows.data[instruction] = breakage == _breakage_t::moved_window ? state.windows.data[instruction] + 1 : 0;
                break;
            }
        }
    }
    kept = kept && codegen::_emit(&state);
    if (kept && breakage == _breakage_t::other_encoding)
    {
        // The first word's `a` byte, bits 8 to 15: the register the instruction writes.
        uint32_t *word = &builder.code.data[builder.functions.data[builder.functions.count - 1].code_first];
        *word = (*word & ~0xFF00u) | ((((*word >> 8) & 0xFFu) + 1) << 8);
    }
    if (kept && breakage == _breakage_t::dropped_renames)
    {
        core::clear(&state.renames);
    }
    if (kept && breakage == _breakage_t::back_edge_renames)
    {
        // A transfer into a header from at or past its own first word is from inside its loop: a back edge.
        for (uint32_t region = 0; region < function->regions.count; region++)
        {
            uint32_t header = function->regions.data[region].header;
            for (uint32_t rename = 0; function->regions.data[region].kind == ir::region_kind_t::loop && rename < state.renames.count; rename++)
            {
                codegen::_rename_t &row = state.renames.data[rename];
                row.count = row.label == header && row.at >= state.labels.data[header] ? 0 : row.count;
            }
        }
    }
    if (kept)
    {
        checked = codegen::_check(&state);
    }
    codegen::_destroy_moves(allocator, state.moves);
    codegen::_destroy_state(&state);
    core::destroy(&lookup.rows);
    bytecode::destroy(&builder);
    return checked;
}

struct _broken_t
{
    const char *name;
    const char *text;
    const char *function; // the function broken
    _breakage_t breakage;
    const char *found; // the check's text begins so
};

void the_check_finds_wrong_code(test::context_t *context)
{
    static const _broken_t BROKEN[] = {
        {"two values live at once in one register", "mix :: function(a int, b int) int {\n    c := a + b\n    return a * c\n}\n\nmain :: function() int {\n    return mix(2, 3)\n}\n", "mix", _breakage_t::shared_register,
         "function 0: at offset 1, the instruction reads r0 holds value"},
        {"a call's window moved from its results", "next :: function(x int) int {\n    return x + 1\n}\n\nouter :: function(a int) int {\n    y := next(a)\n    return y * a\n}\n\nmain :: function() int {\n    return outer(4)\n}\n", "outer",
         _breakage_t::moved_window, "function 1: at offset"},
        // No arguments and no results: only the callee's writing from its window up can clobber the value.
        {"a call's window over a value live across it", "nothing :: function() {\n}\n\nouter :: function(a int) int {\n    nothing()\n    return a\n}\n\nmain :: function() int {\n    return outer(4)\n}\n", "outer",
         _breakage_t::lowered_window, "function 1: at offset 2, the instruction reads r0 holds nothing known where value"},
        {"an instruction encoded with another register", "mix :: function(a int, b int) int {\n    c := a + b\n    return a * c\n}\n\nmain :: function() int {\n    return mix(2, 3)\n}\n", "mix", _breakage_t::other_encoding,
         "function 0: at offset 0, an instruction that reads or writes other registers than its note says"},
        {"a loop's renames dropped", "sum :: function(limit int) int {\n    total := 0\n    for index in 0 ..< limit {\n        total += index\n    }\n    return total\n}\n\nmain :: function() int {\n    return sum(10)\n}\n", "sum",
         _breakage_t::dropped_renames, "function 0: at offset"},
        // The entry passes `start` and the back edge `value + 1`, each a rename into r0: with only the back edge's
        // dropped, the first path into the header agrees, and only the join of both can find r0 unknown (AQ7).
        {"a loop's back edge's renames dropped", "count :: function(start int, limit int) int {\n    value := start\n    while value < limit {\n        value += 1\n    }\n    return value\n}\n\nmain :: function() int {\n    return count(1, 5)\n}\n", "count",
         _breakage_t::back_edge_renames, "function 0: at offset 2, the instruction reads r0 holds nothing known where value"},
    };
    for (const _broken_t &broken : BROKEN)
    {
        built_program_t built = {};
        build_text(context->allocator, broken.text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built);
        uint32_t index = 0;
        while (index < built.ir.functions.count && !core::equal(source::text(&built.registry, built.ir.functions.data[index].name), core::text(broken.function)))
        {
            index++;
        }
        PYCO_SCRIPT_REQUIRE(context, index < built.ir.functions.count);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool whole = _checked(context, &built, index, _breakage_t::none, &message) == ir::verified_t::held && message.bytes.count == 0;
        core::clear(&message);
        ir::verified_t checked = _checked(context, &built, index, broken.breakage, &message);
        core::string_view_t found = core::view(&message);
        uint32_t length = static_cast<uint32_t>(core::text(broken.found).length);
        bool named = checked == ir::verified_t::violated && found.length >= length && core::equal({.data = found.data, .length = length}, core::text(broken.found));
        if (!whole || !named)
        {
            printf("%s: whole %u, broken %u: %.*s\n", broken.name, whole, static_cast<uint32_t>(checked), static_cast<int>(found.length), found.data);
        }
        PYCO_SCRIPT_CHECK(context, whole && named);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// R41's closed table (plans/005-data 06): every operation of operations.inc has an entry in codegen's slot effects, so
// a later operation cannot be taken for a read by default; and an operation of a form that names a memory slot is
// never listed as naming none. The forms listed as naming none are the scalar and the control forms.
void every_operation_has_a_slot_effect(test::context_t *context)
{
    static const ir::opcode_t OPERATIONS[] = {
#define PYCO_SCRIPT_OPERATION(name, dump_name, form, operand_types, traps, evaluated, destination) ir::opcode_t::name,
#include <pyco-script/src/ir/operations.inc>
#undef PYCO_SCRIPT_OPERATION
    };
    static const ir::form_t NO_SLOT[] = {ir::form_t::binary, ir::form_t::unary, ir::form_t::comparison, ir::form_t::conversion, ir::form_t::shift, ir::form_t::overflow, ir::form_t::ternary,
                                         ir::form_t::fits, ir::form_t::branch, ir::form_t::jump, ir::form_t::step, ir::form_t::switch_branch, ir::form_t::trap};
    uint32_t listed = 0;
    for (ir::opcode_t opcode : OPERATIONS)
    {
        codegen::_slot_effect_t effect = codegen::_slot_effect(opcode);
        bool slotless = false;
        for (ir::form_t form : NO_SLOT)
        {
            slotless = slotless || ir::operation_info(opcode).form == form;
        }
        bool held = effect != codegen::_slot_effect_t::unlisted && (effect == codegen::_slot_effect_t::none) == slotless;
        if (!held)
        {
            core::string_view_t name = ir::operation_info(opcode).name;
            printf("%.*s: slot effect %u, its form %s\n", static_cast<int>(name.length), name.data, static_cast<uint32_t>(effect), slotless ? "names no slot" : "names a slot");
        }
        listed += held ? 1 : 0;
        PYCO_SCRIPT_CHECK(context, held);
    }
    // 113, 07-1's eleven map operations, 07-2's three (R7, R20), 07-3's five span operations (R23), 08-1's 32 vector
    // operations (R16), 08-2's five products and resize (R23), 09-1's 23 of 21's `math` (R15: 17 on scalars, 6 on
    // vectors), 09-2's 13 transcendentals on float32 scalars, 09-4's `matrix_math` and `matrix_determinant` (R26), and
    // 10-1's `strings_call` (005-data 10 R5), 006/01-1's `function_make` and `call_indirect` (R14), 01-2's
    // `array_sort_by` (R13), 02-1's interface makes and member calls, two each (006/02 R12), `host_call`
    // (007-boundary 02), `case_reference` and `make_case_of` (008/02 S15), `call_inlined` (008/03 T19), and 008/06-4's
    // four over a whole array.
    PYCO_SCRIPT_CHECK(context, listed == PYCO_SCRIPT_COUNT_OF(OPERATIONS) && listed == 223);
}
