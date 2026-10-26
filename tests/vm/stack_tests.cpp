// tests/vm/stack_tests.cpp - the C++ stack a VM run takes, the same at any script depth (K3, plans/003 09), and
// fib(30) on the VM, timed and printed, never asserted (R10, D3).

#include "cases.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using namespace pyco;

static const char DOWN[] = "down :: function(n int) int {\n    if n == 0 {\n        return 0\n    }\n    return down(n - 1) + 1\n}\n\nmain :: function() int {\n    return down(10)\n}\n";

static const char FIB[] = "fib :: function(n int) int {\n    if n < 2 {\n        return n\n    }\n    return fib(n - 1) + fib(n - 2)\n}\n\nmain :: function() int {\n    return fib(30)\n}\n";

struct _stack_run_t
{
    vm::context_t *machine;
    const bytecode::verified_program_t *program;
    uint32_t function;
    uint64_t argument;
    uint64_t result;
    vm::ran_t ran;
};

static void *_run_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    run->ran = vm::run(run->machine, run->program, run->function, {&run->argument, 1}, &run->result);
    return nullptr;
}

// How many bytes of stack the run takes: it runs on a thread whose stack is painted first, and what it wrote over is
// what it used, as codegen's case measures its own. 0 when it could not be measured or did not return.
static size_t _stack_used(_stack_run_t *run)
{
    const size_t size = 1u << 20;
    const size_t page = 16384;
    unsigned char *stack = static_cast<unsigned char *>(aligned_alloc(page, size));
    size_t used = 0;
    if (stack)
    {
        memset(stack, 0xA5, size);
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstack(&attributes, stack, size);
        pthread_t thread;
        if (pthread_create(&thread, &attributes, _run_on_its_own_stack, run) == 0)
        {
            pthread_join(thread, nullptr);
            size_t untouched = 0;
            while (untouched < size && stack[untouched] == 0xA5)
            {
                untouched++;
            }
            used = run->ran == vm::ran_t::returned ? size - untouched : 0;
        }
        pthread_attr_destroy(&attributes);
        free(stack);
    }
    return used;
}

void the_cpp_stack_is_constant_in_the_depth(test::context_t *context)
{
    // K3: a call pushes a frame record, never a C++ frame, so down(1000) takes the stack down(10) does: with stacks
    // the limit's size, which never grow, the same to the byte; from one register, growing at every doubling, within
    // what growing itself takes, which is the same at any depth. Each figure is printed for the stage to record.
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_REQUIRE(context, generate_text(context, DOWN, false, true, &built, &program));
    uint32_t down = function_named(&program, "down");
    PYCO_REQUIRE(context, down != UINT32_MAX);
    const uint32_t capacities[] = {(VM_RECURSION_LIMIT + 1) * 256, 1};
    for (uint32_t capacity : capacities)
    {
        vm::context_t machine = {};
        PYCO_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = capacity, .relocate_at_every_call = false}, &machine));
        _stack_run_t shallow = {.machine = &machine, .program = &program, .function = down, .argument = 10, .result = 0, .ran = vm::ran_t::trapped};
        size_t shallow_used = _stack_used(&shallow);
        _stack_run_t deep = {.machine = &machine, .program = &program, .function = down, .argument = 1000, .result = 0, .ran = vm::ran_t::trapped};
        size_t deep_used = _stack_used(&deep);
        bool grown = capacity == 1;
        printf("the VM's stack from %u registers: %zu bytes at depth 11, %zu at depth 1001\n", capacity, shallow_used, deep_used);
        PYCO_CHECK(context, shallow_used > 0 && deep_used > 0 && shallow.result == 10 && deep.result == 1000);
        PYCO_CHECK(context, grown ? deep_used <= shallow_used + 1024 : deep_used == shallow_used);
        vm::destroy(&machine);
    }
    bytecode::destroy(&program);
    destroy(&built);
}

void fib_30_is_timed(test::context_t *context)
{
    // R10: fib(30), at O0 and optimized, on the VM with no budget, its processor time printed for stage 11 to start
    // from, never asserted (D3); fib(20) held to the evaluator, so the timed code is the code that runs alike.
    for (uint32_t optimized = 0; optimized < 2; optimized++)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_REQUIRE(context, generate_text(context, FIB, optimized == 1, false, &built, &program));
        uint32_t fib = function_named(&program, "fib");
        PYCO_REQUIRE(context, fib != UINT32_MAX);
        const uint64_t twenty[] = {20};
        PYCO_CHECK(context, vm_runs_alike(context, &program, fib, {twenty, 1}, {.recursion_limit = 64, .step_budget = UINT64_MAX}, "fib(20)"));
        vm::context_t machine = {};
        PYCO_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        const uint64_t thirty[] = {30};
        uint64_t result = 0;
        clock_t started = clock();
        vm::ran_t ran = vm::run(&machine, &program, fib, {thirty, 1}, &result);
        double seconds = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        core::string_view_t dispatch = vm::dispatch_name();
        printf("fib(30) %s on the VM (%.*s): %.3f s, %llu steps, %.1f ns a step\n", optimized == 1 ? "optimized" : "at O0", static_cast<int>(dispatch.length), dispatch.data, seconds, static_cast<unsigned long long>(machine.steps),
               seconds * 1e9 / static_cast<double>(machine.steps));
        PYCO_CHECK(context, ran == vm::ran_t::returned && result == 832040);
        vm::destroy(&machine);
        bytecode::destroy(&program);
        destroy(&built);
    }
}
