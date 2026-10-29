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
