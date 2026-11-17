// tests/vm/stack_tests.cpp - the C++ stack a VM run takes, the same at any script depth (K3, plans/003 09), and
// fib(30) on the VM, timed and printed, never asserted (R10, D3).

#include "cases.h"

#include <stdio.h>
#include <time.h>

using namespace pyco_script;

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

static void _run_on_its_own_stack(void *argument)
{
    _stack_run_t *run = static_cast<_stack_run_t *>(argument);
    run->ran = vm::run(run->machine, run->program, run->function, {&run->argument, 1}, &run->result);
}

// How many bytes of stack the run takes, measured on a painted stack (test::stack_used), as codegen's case measures its
// own. 0 when it could not be measured or did not return.
static size_t _stack_used(_stack_run_t *run)
{
    size_t used = test::stack_used(_run_on_its_own_stack, run, 1u << 20);
    return run->ran == vm::ran_t::returned ? used : 0;
}

void the_cpp_stack_is_constant_in_the_depth(test::context_t *context)
{
    // K3: a call pushes a frame record, never a C++ frame, so down(1000) takes the stack down(10) does: with stacks
    // the limit's size, which never grow, the same to the byte; from one register, growing at every doubling, within
    // what growing itself takes, which is the same at any depth. Each figure is printed for the stage to record.
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, DOWN, false, true, &built, &program));
    uint32_t down = function_named(&program, "down");
    PYCO_SCRIPT_REQUIRE(context, down != UINT32_MAX);
    const uint32_t capacities[] = {(VM_RECURSION_LIMIT + 1) * 256, 1};
    for (uint32_t capacity : capacities)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = capacity, .relocate_at_every_call = false}, &machine));
        _stack_run_t shallow = {.machine = &machine, .program = &program, .function = down, .argument = 10, .result = 0, .ran = vm::ran_t::trapped};
        size_t shallow_used = _stack_used(&shallow);
        _stack_run_t deep = {.machine = &machine, .program = &program, .function = down, .argument = 1000, .result = 0, .ran = vm::ran_t::trapped};
        size_t deep_used = _stack_used(&deep);
        bool grown = capacity == 1;
        printf("the VM's stack from %u registers: %zu bytes at depth 11, %zu at depth 1001\n", capacity, shallow_used, deep_used);
        PYCO_SCRIPT_CHECK(context, shallow_used > 0 && deep_used > 0 && shallow.result == 10 && deep.result == 1000);
        PYCO_SCRIPT_CHECK(context, grown ? deep_used <= shallow_used + 1024 : deep_used == shallow_used);
        vm::destroy(&machine);
    }
    bytecode::destroy(&program);
    destroy(&built);
}

// A tree `depth` deep (06 R25), built by pushing each tree into a new one, then compared with its copy, written as
// text and dropped: its text's length when the copy is equal.
static const char TREE[] = "node :: struct { value int, children []node }\n\nbuild :: function(depth int) node {\n    tree := node{ .value = -1 }\n    for index in 0 ..< depth {\n"
                           "        outer := node{ .value = index }\n        outer.children.push(tree)\n        tree = outer\n    }\n    return tree\n}\n\n"
                           "dropped :: function(depth int) int {\n    tree := build(depth)\n    copy := tree\n    text := \"{tree}\"\n    return if tree == copy then text.length() else -1\n}\n\n"
                           "main :: function() int {\n    return dropped(3)\n}\n";

void a_deep_trees_walks_take_a_stack_constant_in_its_depth(test::context_t *context)
{
    // R46's measurement: a tree 10, 1,000 and 1,000,000 deep built, compared with its copy, written as text and
    // dropped, each run on a painted stack of 1 MiB: the release, `==` and the text writer each keep their walk's
    // first entries on the stack and the rest on the heap, so the deepest takes what the shallowest does, within one
    // growth of a walk's entries, where a walk that recursed by the data would pass the stack. Each figure is printed
    // for the stage to record.
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TREE, false, false, &built, &program));
    uint32_t dropped = function_named(&program, "dropped");
    PYCO_SCRIPT_REQUIRE(context, dropped != UINT32_MAX);
    const uint64_t depths[] = {10, 1000, 1000000};
    const uint64_t lengths[] = {392, 36932, 39888932}; // `node { .value = I, .children = [` and `] }` a level
    size_t used[3] = {};
    bool held = true;
    for (uint32_t at = 0; at < 3; at++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        _stack_run_t run = {.machine = &machine, .program = &program, .function = dropped, .argument = depths[at], .result = 0, .ran = vm::ran_t::trapped};
        used[at] = _stack_used(&run);
        held = held && used[at] > 0 && run.result == lengths[at];
        vm::destroy(&machine);
    }
    printf("the VM's stack for a tree built, compared, written and dropped: %zu bytes 10 deep, %zu 1,000 deep, %zu 1,000,000 deep\n", used[0], used[1], used[2]);
    PYCO_SCRIPT_CHECK(context, held);
    PYCO_SCRIPT_CHECK(context, used[1] <= used[0] + 1024 && used[2] <= used[0] + 1024);
    bytecode::destroy(&program);
    destroy(&built);
}

static const char NOTHING[] = "nothing :: function() int {\n    return 0\n}\n\nmain :: function() int {\n    return nothing()\n}\n";

// R5 (plans/003 11): the VM's entry alone, a function that returns 0 run through vm::run, Pyco Script's float
// environment set at the entry and the host's back at the return (09 R7), the host's here being Pyco Script's already.
// Nanoseconds an entry, the least and the median of 5 measurements of 1,000,000 entries on the wall clock, printed for
// stage 11's boundary to be read against, never asserted (D3): a call through pyco_script.h is this, its float
// environment and its handle's and arguments' checks.
void an_entry_is_timed(test::context_t *context)
{
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, NOTHING, true, false, &built, &program));
    uint32_t nothing = function_named(&program, "nothing");
    vm::context_t machine = {};
    bool made = nothing != UINT32_MAX && vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine);
    PYCO_SCRIPT_CHECK(context, made);
    if (made)
    {
        constexpr uint32_t entries = 1000000;
        double measured[5] = {};
        bool returned = true;
        uint64_t sum = 0;
        for (uint32_t measurement = 0; measurement < 5; measurement++)
        {
            uint64_t started = test::wall_nanoseconds();
            for (uint32_t entry = 0; entry < entries; entry++)
            {
                uint64_t result = 1;
                returned = vm::run(&machine, &program, nothing, {}, &result) == vm::ran_t::returned && returned;
                sum += result;
            }
            measured[measurement] = static_cast<double>(test::wall_nanoseconds() - started) / entries;
        }
        for (uint32_t i = 1; i < 5; i++)
        {
            for (uint32_t j = i; j > 0 && measured[j - 1] > measured[j]; j--)
            {
                double swapped = measured[j];
                measured[j] = measured[j - 1];
                measured[j - 1] = swapped;
            }
        }
        core::string_view_t dispatch = vm::dispatch_name();
        printf("an entry on the VM (%.*s): %.1f ns the least, %.1f the median, of 5 measurements of %u entries\n", static_cast<int>(dispatch.length), dispatch.data, measured[0], measured[2], entries);
        PYCO_SCRIPT_CHECK(context, returned && sum == 0);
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
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, FIB, optimized == 1, false, &built, &program));
        uint32_t fib = function_named(&program, "fib");
        PYCO_SCRIPT_REQUIRE(context, fib != UINT32_MAX);
        const uint64_t twenty[] = {20};
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, fib, {twenty, 1}, {.recursion_limit = 64, .step_budget = UINT64_MAX}, "fib(20)"));
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        const uint64_t thirty[] = {30};
        uint64_t result = 0;
        clock_t started = clock();
        vm::ran_t ran = vm::run(&machine, &program, fib, {thirty, 1}, &result);
        double seconds = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        core::string_view_t dispatch = vm::dispatch_name();
        printf("fib(30) %s on the VM (%.*s): %.3f s, %llu steps, %.1f ns a step\n", optimized == 1 ? "optimized" : "at O0", static_cast<int>(dispatch.length), dispatch.data, seconds, static_cast<unsigned long long>(machine.steps),
               seconds * 1e9 / static_cast<double>(machine.steps));
        PYCO_SCRIPT_CHECK(context, ran == vm::ran_t::returned && result == 832040);
        vm::destroy(&machine);
        bytecode::destroy(&program);
        destroy(&built);
    }
}
