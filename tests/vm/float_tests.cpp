// tests/vm/float_tests.cpp - each entry in Pyco Script's float environment (docs/language/20, plans/003 09 R7): with a
// host flushing denormals to zero and rounding toward zero, a run's floats round to nearest with denormals kept, and
// the host's register is as it was once the run returns or traps. The cost of entering and leaving is printed.

#include "cases.h"

#include <pyco-script/src/core/float_environment.h>

#include <stdio.h>
#include <time.h>

using namespace pyco_script;

// `small` makes a float32 subnormal, then divides by `divisor`, which traps at 0; `tenth` is float64's nearest tenth.
static const char FLOATS[] = "small :: function(x float, divisor int) float {\n    y := x / 1000.0\n    if 10 / divisor == 0 {\n        return 0.0\n    }\n    return y\n}\n\ntenth :: function(x float64) float64 {\n    return x / 10.0\n}\n\nmain :: function() int {\n    return 0\n}\n";

void entries_run_in_pycos_float_environment(test::context_t *context)
{
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, FLOATS, false, true, &built, &program));
    uint32_t small = function_named(&program, "small");
    uint32_t tenth = function_named(&program, "tenth");
    PYCO_SCRIPT_REQUIRE(context, small != UINT32_MAX && tenth != UINT32_MAX);
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    // Pyco Script's results, as C++ computes them in this thread's own environment, round to nearest with denormals
    // kept.
    const float32_t subnormal = 1.0e-38f / 1000.0f;
    const uint64_t returning[] = {core::to_bits<float32_t>(1.0e-38f), 1};
    const uint64_t trapping[] = {core::to_bits<float32_t>(1.0e-38f), 0};
    const uint64_t one[] = {core::to_bits<float64_t>(1.0)};
    PYCO_SCRIPT_CHECK(context, subnormal != 0.0f && subnormal < 1.17549435e-38f);

    uint64_t host = core::float_control();
    uint64_t flushing = host | core::FLOAT_CONTROL_FLUSH_TO_ZERO | core::FLOAT_CONTROL_TOWARD_ZERO;
    volatile float32_t operand = 1.0e-38f;
    volatile float64_t ten = 10.0;
    uint64_t small_result = 0;
    uint64_t tenth_result = 0;
    core::set_float_control(flushing);
    // What the host's own environment gives, so the case shows the script does not get it. Each is stored to a volatile
    // before the register is restored: a compiler takes arithmetic as the environment's alone, so it may compute a
    // value it reads only later after the restore, as `dev` did.
    volatile float32_t flushed = operand / 1000.0f;
    volatile float64_t truncated = 1.0 / ten;
    vm::ran_t returned = vm::run(&machine, &program, small, {returning, 2}, &small_result);
    uint64_t after_return = core::float_control();
    vm::ran_t trapped = vm::run(&machine, &program, small, {trapping, 2}, &small_result);
    uint64_t after_trap = core::float_control();
    bytecode::trap_t trap = machine.trap;
    vm::ran_t divided = vm::run(&machine, &program, tenth, {one, 1}, &tenth_result);
    core::set_float_control(host);

    PYCO_SCRIPT_CHECK(context, flushed == 0.0f && core::to_bits<float64_t>(truncated) == 0x3FB9999999999999ull);
    PYCO_SCRIPT_CHECK(context, returned == vm::ran_t::returned && small_result == core::to_bits<float32_t>(subnormal));
    PYCO_SCRIPT_CHECK(context, trapped == vm::ran_t::trapped && trap == bytecode::trap_t::division_by_zero);
    PYCO_SCRIPT_CHECK(context, divided == vm::ran_t::returned && tenth_result == 0x3FB999999999999Aull);
    PYCO_SCRIPT_CHECK_EQUAL(context, after_return, flushing);
    PYCO_SCRIPT_CHECK_EQUAL(context, after_trap, flushing);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::float_control(), host);

    // The cost of an entry's environment, printed for stage 11, never asserted: a read when the host already runs
    // Pyco Script's, and a read and two writes when it does not.
    const uint32_t rounds = 1000000;
    clock_t started = clock();
    for (uint32_t round = 0; round < rounds; round++)
    {
        core::leave_float_environment(core::enter_float_environment());
    }
    double same = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    core::set_float_control(flushing);
    started = clock();
    for (uint32_t round = 0; round < rounds; round++)
    {
        core::leave_float_environment(core::enter_float_environment());
    }
    double differing = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    core::set_float_control(host);
    printf("the float environment at an entry: %.1f ns when the host's is Pyco Script's, %.1f ns when it is not\n", same * 1e9 / rounds, differing * 1e9 / rounds);
    vm::destroy(&machine);
    bytecode::destroy(&program);
    destroy(&built);
}

// 005/11 R12 (03-scalars-and-operators.md: a `float64` converted to `float32` past its range at run time gives an
// infinity of the same sign and never traps): `float(x)` of a parameter, so the row is `convert_float64_to_float32`
// run on the VM at O0 and optimized, never a constant the checker folds (E0309's). The largest finite float32 stays
// itself, and a value past it by less than half its last step rounds back to it.
void a_float64_past_float32s_range_narrows_to_an_infinity(test::context_t *context)
{
    static const char NARROW[] = "narrow :: function(x float64) float {\n    return float(x)\n}\n\nmain :: function() int {\n    return 0\n}\n";
    struct
    {
        float64_t value;
        uint64_t bits; // the float32 result's
    } const CASES[] = {
        {1.0e300, 0x7F800000},
        {-1.0e300, 0xFF800000},
        {3.5e38, 0x7F800000},
        {-3.5e38, 0xFF800000},
        {1.7976931348623157e308, 0x7F800000},
        {-1.7976931348623157e308, 0xFF800000},
        {3.4028234663852886e38, 0x7F7FFFFF},
        {3.4028235e38, 0x7F7FFFFF},
        {-3.4028234663852886e38, 0xFF7FFFFF},
    };
    for (uint32_t optimized = 0; optimized < 2; optimized++)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, NARROW, optimized != 0, false, &built, &program));
        uint32_t narrow = function_named(&program, "narrow");
        PYCO_SCRIPT_REQUIRE(context, narrow != UINT32_MAX);
        bool narrowed = false;
        bytecode::function_t function = bytecode::function(bytecode::program(&program), narrow);
        for (uint32_t at = 0, words = 0; at < function.code.count && !narrowed; at += words)
        {
            bytecode::instruction_t instruction = {};
            words = 0;
            if (!bytecode::decode(function.code.data, function.code.count, at, &instruction, &words) || words == 0)
            {
                break;
            }
            narrowed = instruction.opcode == bytecode::opcode_t::convert_float64_to_float32;
        }
        PYCO_SCRIPT_CHECK(context, narrowed);
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CASES); index++)
        {
            const uint64_t argument[1] = {core::to_bits<float64_t>(CASES[index].value)};
            uint64_t result = 0;
            vm::ran_t ran = vm::run(&machine, &program, narrow, {argument, 1}, &result);
            if (ran != vm::ran_t::returned || result != CASES[index].bits)
            {
                printf("a float64 narrowed: %.17g gave 0x%08llX, not 0x%08llX (%s)\n", CASES[index].value, static_cast<unsigned long long>(result), static_cast<unsigned long long>(CASES[index].bits), optimized != 0 ? "optimized" : "O0");
            }
            PYCO_SCRIPT_CHECK(context, ran == vm::ran_t::returned && result == CASES[index].bits);
        }
        vm::destroy(&machine);
        bytecode::destroy(&program);
        destroy(&built);
    }
}
