// tests/codegen/selection_tests.cpp - instruction selection against the table (plans/003 07 R1, R4): every operation
// the IR evaluates, of every type it takes, sampled against the table's rows as the bytecode suite's table case samples
// them (bytecode/pairs.h). codegen's lookup gives each free conversion no row, and each other pair the one row that
// computes it, swapped as `>` and `>=` are, so its closed forms are held to the samples, never to a list.
// And the immediates of `add` and `subtract`, by the side their constant is on.

#include "programs.h"

#include "../bytecode/pairs.h"

#include <stdio.h>

using namespace pyco_script;

struct _selection_check_t
{
    uint32_t pairs;
    uint32_t free;
    bool held;
};

static void _check_pair(void *user_data, const ir_pair_t &pair)
{
    _selection_check_t *check = static_cast<_selection_check_t *>(user_data);
    check->pairs++;
    check->free += pair.free ? 1 : 0;
    bool conversion = pair.operation->form == ir::form_t::conversion;
    bool free = conversion && codegen::conversion_is_free(pair.opcode, pair.operand, pair.result);
    bytecode::opcode_t row = bytecode::opcode_t::extended;
    bool swapped = false;
    bool found = codegen::row_of(pair.opcode, pair.operand, pair.result, &row, &swapped);
    // A pair no single row computes is the bytecode suite's table case's to report.
    bool held = free == pair.free && (pair.free ? !found : pair.rows != 1 || (found && row == pair.row && swapped == pair.swapped));
    if (!held)
    {
        core::string_view_t name = pair.operation->name;
        core::string_view_t operand = ir::type_name(pair.operand);
        core::string_view_t result = ir::type_name(pair.result);
        core::string_view_t chosen = found ? bytecode::opcode_info(row).name : core::text("no row");
        core::string_view_t sampled = pair.free ? core::text("free") : bytecode::opcode_info(pair.row).name;
        printf("%.*s of %.*s to %.*s: codegen selects %.*s%s%s, and the samples %.*s%s\n", static_cast<int>(name.length), name.data, static_cast<int>(operand.length), operand.data, static_cast<int>(result.length), result.data,
               static_cast<int>(chosen.length), chosen.data, swapped ? " swapped" : "", free ? " (free)" : "", static_cast<int>(sampled.length), sampled.data, pair.swapped ? " swapped" : "");
        check->held = false;
    }
}

void selection_is_the_sampled_row(test::context_t *context)
{
    _selection_check_t check = {.pairs = 0, .free = 0, .held = true};
    test::random_t random = {.state = test::seed(context)};
    visit_ir_pairs(&random, _check_pair, &check);
    printf("pyco-script-codegen-tests: selection: %u pairs of the IR's operations and types, %u of them free conversions, each as sampled\n", check.pairs, check.free);
    PYCO_SCRIPT_CHECK(context, check.held && check.pairs > 0 && check.free > 0);
}

void immediates_are_taken_on_the_sides_r2_allows(test::context_t *context)
{
    // `add` takes a constant on either side as its immediate, and `subtract` only on its right (R2): `x + 7` and
    // `7 + x` are one add_immediate each at both levels, and `7 - x` loads its 7.
    static const char RIGHT[] = "add :: function(x int) int {\n    return x + 7\n}\n\nmain :: function() int {\n    return add(5)\n}\n";
    static const char LEFT[] = "add :: function(x int) int {\n    return 7 + x\n}\n\nmain :: function() int {\n    return add(5)\n}\n";
    static const char SUBTRACT[] = "subtract :: function(x int) int {\n    return 7 - x\n}\n\nmain :: function() int {\n    return subtract(5)\n}\n";
    for (uint32_t level = 0; level < 2; level++)
    {
        bool optimized = level == 1;
        PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, RIGHT, optimized, bytecode::opcode_t::add_immediate_int32), 1u);
        PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, LEFT, optimized, bytecode::opcode_t::add_immediate_int32), 1u);
        PYCO_SCRIPT_CHECK_EQUAL(context, opcodes_in(context, SUBTRACT, optimized, bytecode::opcode_t::subtract_immediate_int32), 0u);
    }
}
