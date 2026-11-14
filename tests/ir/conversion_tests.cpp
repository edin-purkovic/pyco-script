// tests/ir/conversion_tests.cpp - every conversion `T(x)` of the conversion matrix that compiles (AQ176), run by the
// interpreter and again optimized (runs_as): never faulted, never trapped, and its value the one 03 and 07 give,
// written here by hand from the operand of each pair. The semantic suite holds every pair's diagnostics.

#include "cases.h"
#include "programs.h"
#include "../semantic/conversion_matrix.h"

#include <stdio.h>

using namespace pyco_script;

// The value `T(x)` returns, as the runner writes it: a distinct type's value as its base's, an enum without payloads as
// its integer. Every operand holds 1 (`2.5` and `1.5` aside), `color.green` and `true` among them, so an integer target
// gets 1 but from 2.5 (03: toward zero), a float 1.0 but from a float operand, and `color(1)` is `green`.
static const char *_expected_value(conversion_matrix::target_t target, conversion_matrix::operand_value_t operand)
{
    using namespace conversion_matrix;
    bool typed = operand.operand == operand_t::typed;
    switch (target.kind)
    {
    case kind_t::int8:
    case kind_t::int32:
    case kind_t::uint64:
        return operand.operand == operand_t::untyped_float ? "returned 2" : "returned 1";
    case kind_t::float32:
    case kind_t::float64:
        if (operand.operand == operand_t::untyped_float)
        {
            return "returned 2.5";
        }
        return typed && (operand.kind == kind_t::float32 || operand.kind == kind_t::float64) ? "returned 1.5" : "returned 1.0";
    case kind_t::boolean:
        return "returned true";
    case kind_t::color:
        return "returned 1";
    case kind_t::shape:
        return "returned shape { 0, dot {}, circle { 0.0 } }";
    case kind_t::point:
        return "returned point { 1 }";
    case kind_t::string:
        return "returned \"s\"";
    case kind_t::optional:
        return operand.operand == operand_t::none ? "returned ?int { 0, false }" : "returned ?int { 1, true }";
    case kind_t::result:
        return "returned int or problem { 0, ok { 1 }, failed { 0 } }";
    case kind_t::array:
        return "returned [1]";
    case kind_t::fixed:
        // A distinct type over `[1]int` from the literal `[1]`, or from `[1]int{}`, its default (06-2b).
        return operand.operand == operand_t::literal ? "returned [1]int { 1 }" : "returned [1]int { 0 }";
    case kind_t::count:
        break;
    }
    return "";
}

void conversions_run_to_their_values(test::context_t *context)
{
    using namespace conversion_matrix;
    target_t targets[TARGETS_MOST] = {};
    operand_value_t operands[OPERANDS_MOST] = {};
    uint32_t target_count = conversion_matrix::targets(targets);
    uint32_t operand_count = conversion_matrix::operands(operands);
    uint32_t compiled = 0;
    uint32_t wrong = 0;
    for (uint32_t t = 0; t < target_count; t++)
    {
        for (uint32_t o = 0; o < operand_count; o++)
        {
            if (expected(targets[t], operands[o]) != nullptr)
            {
                continue;
            }
            char text[2048];
            PYCO_SCRIPT_REQUIRE(context, program(targets[t], operands[o], true, text, sizeof(text)));
            char name[160];
            char target[64];
            target_name(targets[t], target, sizeof(target));
            snprintf(name, sizeof(name), "conversion %s(%s)", target, operands[o].operand == operand_t::typed ? typed_value(operands[o].kind) : "an untyped operand, `none` or d_int32");
            wrong += runs_as(context, text, _expected_value(targets[t], operands[o]), name) ? 0 : 1;
            compiled++;
        }
    }
    printf("pyco-script-ir-tests: the conversion matrix: %u pairs compiled and run, %u wrong\n", compiled, wrong);
    PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
}
