// tests/api/inlined_tests.cpp - calls whose functions' code stands in their place (plans/008-speed 03 I), as a host
// sees them: a program ends as its plain form does, with the same steps, under every limit of depth and every budget
// of steps, and a trap's frames are those that the calls would have had.

#include "cases.h"

#include <pyco-script/src/api/api.h>

#include <string.h>

using namespace pyco_script;

namespace
{
    constexpr uint32_t _ENDS_MOST = 4096;

    // How an entry ended: its status and what it gave, its steps, and its trap as it is rendered.
    struct end_t
    {
        call_status_t status;
        int32_t gave;
        uint64_t steps;
        uint32_t frames;
        uint32_t length;
        char rendered[_ENDS_MOST];
    };

    const run_shape_t SHAPES[] = {
        // `inner` holds `leaf` twice, `outer` holds `inner` and `leaf`, and `main` all of them twice over: four levels.
        {"calls in calls, and a trap in the deepest",
         "leaf :: function(x int) int {\n    return 100 / x\n}\n\ninner :: function(x int) int {\n    return leaf(x) + leaf(x - 1)\n}\n\nouter :: function(x int, y int) int {\n    return inner(x) * 2 + leaf(y)\n}\n\n"
         "export main :: function(n int) int {\n    return outer(n, n + 1) - outer(n + 2, n)\n}\n",
         {5, 0, 1, -1}, 4, 10, 8},
        // Nothing between them can end a run: they are asked together, a level at a time and out of their levels'
        // order.
        {"calls that join, at levels that rise and fall",
         "same :: function(x int) int {\n    return x\n}\n\ntwice :: function(x int) int {\n    return same(same(x))\n}\n\nthrice :: function(x int) int {\n    return twice(same(x))\n}\n\n"
         "export main :: function(n int) int {\n    return same(n) & thrice(n) & same(n) & twice(thrice(n))\n}\n",
         {7, 0, 0, 0}, 1, 16, 8},
        // The loop's test is written at its end too, so a call in it is counted by two rows.
        {"a call in a loop's test",
         "below :: function(a int, b int) bool {\n    return a < b\n}\n\nsteps :: function(a int) int {\n    return a + 12 / (4 - a)\n}\n\n"
         "export main :: function(n int) int {\n    at := 0\n    while below(at, n) {\n        at = steps(at) - at + at / 2 + 1\n    }\n    return at\n}\n",
         {2, 9, 0, 0}, 2, 2, 5},
        // Each round spends its step and the two calls after it at once, and a budget may end between them; one of them
        // stands a level deeper, and what follows may trap (008/04 U3).
        {"calls that a loop's round counts",
         "same :: function(x int) int {\n    return x ^ 1\n}\n\ntwice :: function(x int) int {\n    return same(x) ^ 3\n}\n\n"
         "export main :: function(n int) int {\n    total := 0\n    for index in 0 ..< n {\n        total = total ^ same(index) ^ twice(total)\n        total += 60 / (4 - index)\n    }\n    return total\n}\n",
         {3, 6, 0, 1}, 4, 3, 5},
        // A place lent for writing and one for reading, and both arms of a branch in the callee's.
        {"methods, and what they are lent",
         "point :: struct { x int, y int }\n\npoint.grow :: mutable function(by_x int) {\n    this.x += by_x\n    if by_x > 3 {\n        this.y = this.x / (by_x - 5)\n    }\n}\n\npoint.sum :: function() int {\n    return this.x + this.y\n}\n\n"
         "export main :: function(n int) int {\n    held := point { .x = 1, .y = 2 }\n    held.grow(1)\n    held.grow(n)\n    before := held.sum()\n    held.grow(n + 1)\n    return before * held.sum()\n}\n",
         {1, 4, 5, 0}, 3, 5, 5},
        // As deep as the records of frames that a context begins with, and past them, each level with calls of its own.
        {"calls taken in a function that calls itself",
         "less :: function(n int) int {\n    return n - 1\n}\n\nleft :: function(n int) int {\n    return 1000 / less(n)\n}\n\nwalk :: function(n int) int {\n    if n == 40 {\n        return left(n - 39)\n    }\n    return walk(n + 1) + less(n)\n}\n\n"
         "export main :: function(n int) int {\n    return walk(n) + left(n)\n}\n",
         {38, 22, 1, 0}, 3, 4, 45},
        // Written by each of the callee's returns, a struct and a result of two kinds.
        {"results of more than one way",
         "problem :: enum { small, odd }\n\npair :: struct { a int, b int }\n\nmade :: function(n int) pair {\n    if n > 3 {\n        return pair { .a = n, .b = 60 / (n - 6) }\n    }\n    return pair { .a = 1, .b = n }\n}\n\n"
         "held :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.small\n    }\n    if n % 2 == 1 {\n        fail problem.odd\n    }\n    return n / 2\n}\n\n"
         "export main :: function(n int) int {\n    first := made(n)\n    second := held(first.a) ?? 7\n    return first.b * 100 + second\n}\n",
         {2, 8, 6, 5}, 4, 2, 4},
        // The loop's test holds a branch and stands at its end too, so its rows are entered at two places; and in it
        // and past it a result is written on each of two ways.
        {"a result of two ways in a loop's test",
         "problem :: enum { odd }\n\nkept :: function(a int, b int) int or problem {\n    if a <= b {\n        fail problem.odd\n    }\n    return a\n}\n\nover :: function(a int, b int) int {\n    return a / (kept(2, b) ?? b)\n}\n\n"
         "export main :: function(n int) int {\n    at := 0\n    while at < 2 && over(at, 1) < 2000 {\n        at += 1\n    }\n    return over(n, kept(n, 9) ?? 4) + at\n}\n",
         {5, 20, 0, 0}, 2, 5, 4},
        // Taken with the function that it is given (T22), whose frame says the place that it is written at.
        {"functions given to a loop, by name and written there",
         "over :: function(n int, step function(int) int) int {\n    total := 0\n    for index in 0 ..< n {\n        total += step(index - 2)\n    }\n    return total\n}\n\nshared :: function(x int) int {\n    return 12 / x\n}\n\n"
         "export main :: function(n int) int {\n    k := n + 1\n    return over(n, shared) + over(n, function(x int) int { return 60 / (x + k) })\n}\n",
         {2, 3, 1, 0}, 4, 4, 5},
        // A built-in's trap is told at the call through the value.
        {"a built-in function given",
         "applied :: function(n int, step function(int) int) int {\n    return step(n) + step(n / 2)\n}\n\n"
         "export main :: function(n int) int {\n    return applied(n, abs) - applied(n + 1, function(x int) int { return x })\n}\n",
         {-5, -2147483648, 3, 0}, 4, 4, 4},
    };
} // namespace

static program_t *_compiled(test::context_t *context, compiler_t *compiler, const run_shape_t &shape, bool unoptimized, bool work_budgets, bool without_debug_info)
{
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    options.work_budgets = work_budgets;
    options.without_debug_info = without_debug_info;
    program_t *program = compile_printed(compiler, shape.text, options);
    PYCO_SCRIPT_CHECK(context, program != nullptr);
    return program;
}

static uint32_t _inlined_in(const program_t *program)
{
    const bytecode::program_t *block = bytecode::program(&program->verified);
    uint32_t count = 0;
    for (uint32_t function = 0; function < bytecode::function_count(block); function++)
    {
        count += bytecode::function(block, function).inlined.count;
    }
    return count;
}

static void _ended(context_t *running, const program_t *program, int32_t given, uint32_t depth, uint64_t budget, end_t *end)
{
    set_limits(running, depth, budget, 0);
    end->gave = 0;
    end->status = call(running, find_entry<int32_t(int32_t)>(program, "main"), &end->gave, given);
    end->steps = spent(running).steps;
    end->frames = trap_frame_count(running);
    const text_t rendered = render_trap(running);
    end->length = rendered.length < _ENDS_MOST ? rendered.length : _ENDS_MOST;
    if (end->length > 0)
    {
        memcpy(end->rendered, rendered.data, end->length);
    }
}

// The functions of the report's frames alone, for a program without debug info, whose places are offsets into code that
// differs.
static bool _names_alike(const context_t *first, const context_t *second)
{
    bool alike = trap_frame_count(first) == trap_frame_count(second);
    for (uint32_t frame = 0; frame < trap_frame_count(first) && alike; frame++)
    {
        const text_t one = trap_frame(first, frame).function;
        const text_t other = trap_frame(second, frame).function;
        alike = one.length == other.length && memcmp(one.data, other.data, one.length) == 0;
    }
    return alike;
}

// Each program run plain and optimized, at each limit of depth with every budget of steps up to what it needs, on one
// context each, so the stacks' room and the deepest told differ from entry to entry; and by the VM that counts work.
void ends_as_its_plain_form(test::context_t *context, compiler_t *compiler, const run_shape_t &shape)
{
    static end_t plain;
    static end_t taken;
    for (uint32_t form = 0; form < 3; form++)
    {
        const bool work_budgets = form == 1;
        const bool without_debug_info = form == 2;
        program_t *programs[2] = {_compiled(context, compiler, shape, true, work_budgets, without_debug_info), _compiled(context, compiler, shape, false, work_budgets, without_debug_info)};
        context_t *machines[2] = {create_context({.allocator = context->allocator, .register_capacity = 1}), create_context({.allocator = context->allocator, .register_capacity = 1})};
        PYCO_SCRIPT_REQUIRE(context, programs[0] != nullptr && programs[1] != nullptr && machines[0] != nullptr && machines[1] != nullptr);
        PYCO_SCRIPT_CHECK(context, _inlined_in(programs[0]) == 0);
        PYCO_SCRIPT_CHECK(context, _inlined_in(programs[1]) >= shape.inlined);
        uint32_t wrong = 0;
        uint32_t ends = 0;
        for (uint32_t which = 0; which < shape.given_count; which++)
        {
            _ended(machines[0], programs[0], shape.given[which], 0, 0, &plain);
            const uint64_t steps = plain.steps;
            for (uint32_t depth = 1; depth <= shape.depth + 1; depth++)
            {
                for (uint64_t budget = 0; budget <= steps; budget++)
                {
                    // The last depth is the context's own, and a budget of 0 none.
                    const uint32_t limit = depth > shape.depth ? 0 : depth;
                    _ended(machines[0], programs[0], shape.given[which], limit, budget, &plain);
                    _ended(machines[1], programs[1], shape.given[which], limit, budget, &taken);
                    const bool told = without_debug_info ? _names_alike(machines[0], machines[1]) : plain.length == taken.length && memcmp(plain.rendered, taken.rendered, plain.length) == 0;
                    const bool alike = plain.status == taken.status && plain.gave == taken.gave && plain.steps == taken.steps && plain.frames == taken.frames && told;
                    ends++;
                    if (!alike && wrong++ == 0)
                    {
                        printf("%s, %d given, depth %u, %llu steps allowed%s: plain %u gives %d in %llu steps\n%.*staken %u gives %d in %llu steps\n%.*s", shape.name, shape.given[which], limit, static_cast<unsigned long long>(budget),
                               work_budgets ? ", counting work" : without_debug_info ? ", without debug info" : "", static_cast<uint32_t>(plain.status), plain.gave, static_cast<unsigned long long>(plain.steps), static_cast<int>(plain.length), plain.rendered,
                               static_cast<uint32_t>(taken.status), taken.gave, static_cast<unsigned long long>(taken.steps), static_cast<int>(taken.length), taken.rendered);
                    }
                }
            }
        }
        PYCO_SCRIPT_CHECK(context, wrong == 0);
        PYCO_SCRIPT_CHECK(context, ends > 20);
        destroy(machines[0]);
        destroy(machines[1]);
        destroy(programs[0]);
        destroy(programs[1]);
    }
}

void inlined_calls_end_as_calls_do(test::context_t *context)
{
    // 20: depth counts the calls of script functions as written, and a call is a step, the first that has no room for
    // its level, or then for its step, ending the run.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    for (const run_shape_t &shape : SHAPES)
    {
        ends_as_its_plain_form(context, compiler, shape);
    }
    destroy(compiler);
}

// A body stands in its caller on every way, but its memory is no more than the plain form asks for (AQ833): functions
// that hold much, on ways that an entry doesn't take, one of them three calls down, one through a function given, and
// what each entry has its context hold at the most, plain and optimized.
void a_way_not_taken_asks_for_no_memory(test::context_t *context)
{
    static const char TEXT[] = "wide :: function(n int) int {\n    cells := [20000]int{}\n    cells[n] = n\n    return cells[n]\n}\n\n"
                               "some :: function(n int) int {\n    cells := [200]int{}\n    cells[n] = n\n    return cells[n]\n}\n\n"
                               "applied :: function(step function(int) int, n int) int {\n    return step(n)\n}\n\n"
                               "export beside :: function(n int) int {\n    if n < 0 {\n        return wide(-n)\n    }\n    return n\n}\n\n"
                               "export twice :: function(n int) int {\n    if n < 0 {\n        return some(-n) + some(1 - n)\n    }\n    return n\n}\n\n"
                               "third :: function(n int) int {\n    if n < 0 {\n        return wide(-n)\n    }\n    return n\n}\n\n"
                               "second :: function(n int) int {\n    if n < 0 {\n        return wide(1 - n)\n    }\n    return third(n)\n}\n\n"
                               "export down :: function(n int) int {\n    if n < 0 {\n        return wide(2 - n)\n    }\n    return second(n)\n}\n\n"
                               "export given :: function(n int) int {\n    if n < 0 {\n        return applied(wide, -n)\n    }\n    return n\n}\n";
    static const char *const NAMES[] = {"beside", "twice", "down", "given"};
    uint64_t asked[2][4] = {};
    for (uint32_t level = 0; level < 2; level++)
    {
        compiler_t *compiler = create_compiler();
        program_t *program = nullptr;
        compile_options_t options = {};
        options.unoptimized = level == 0;
        PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program) == compiled_t::compiled);
        for (uint32_t name = 0; name < 4; name++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
            PYCO_SCRIPT_REQUIRE(context, running != nullptr);
            const uint64_t before = core::live_bytes(&tracking);
            int32_t gave = 0;
            PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, NAMES[name]), &gave, 3) == call_status_t::returned && gave == 3);
            asked[level][name] = core::peak_bytes(&tracking) - before;
            if (asked[1][name] > asked[0][name])
            {
                printf("%s: %llu bytes held, and %llu plain\n", NAMES[name], static_cast<unsigned long long>(asked[1][name]), static_cast<unsigned long long>(asked[0][name]));
            }
            PYCO_SCRIPT_CHECK(context, level == 0 || asked[1][name] <= asked[0][name]);
            // The way that holds it asks for it, so the case would see it asked for.
            PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, NAMES[name]), &gave, -3) == call_status_t::returned && core::peak_bytes(&tracking) - before > asked[level][name]);
            destroy(running);
            core::destroy(&tracking);
        }
        destroy(program);
        destroy(compiler);
    }
}

void a_taken_call_asks_for_no_memory(test::context_t *context)
{
    // A call taken into its caller has no record, so its level asks for no memory, however deep (AQ831); and a call
    // that stands does, past it. `walk` stands at every depth up to 40 when it calls `left`, two levels more, and each
    // allocation of its context is refused in turn: every refusal that a run meets is told, by both levels alike.
    const run_shape_t WALKED = {"a walk",
                            "less :: function(n int) int {\n    return n - 1\n}\n\nleft :: function(n int) int {\n    return less(n) + less(n + 1)\n}\n\nwalk :: function(n int) int {\n    if n == 40 {\n        return left(n)\n    }\n    return walk(n + 1) + less(n)\n}\n\n"
                            "export main :: function(n int) int {\n    return walk(n)\n}\n",
                            {}, 0, 0, 0};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    uint32_t ends[2] = {};
    bool sound = true;
    for (uint32_t form = 0; form < 2; form++)
    {
        program_t *program = _compiled(context, compiler, WALKED, form == 0, false, false);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        for (int32_t given = 2; given <= 40 && sound; given++)
        {
            bool reached = true;
            for (uint64_t refused = 1; reached && sound; refused++)
            {
                core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
                context_t *running = create_context({.allocator = core::allocator_of(&tracking), .register_capacity = 1});
                int32_t gave = 0;
                const call_status_t status = running == nullptr ? call_status_t::none : call(running, find_entry<int32_t(int32_t)>(program, "main"), &gave, given);
                reached = tracking.fail_at <= core::allocation_count(&tracking);
                tracking.fail_at = 0;
                const bool out = running == nullptr || (status == call_status_t::trapped && trap(running).kind == trap_kind_t::out_of_memory);
                sound = reached ? out : status == call_status_t::returned;
                ends[form] += reached ? 1 : 0;
                if (!sound)
                {
                    printf("walk from %d, %s, allocation %llu %s: status %u, trap %u\n", given, form == 0 ? "plain" : "taken", static_cast<unsigned long long>(refused), reached ? "refused" : "not reached", static_cast<uint32_t>(status),
                           running == nullptr ? 0u : static_cast<uint32_t>(trap(running).kind));
                }
                if (running != nullptr)
                {
                    destroy(running);
                }
                sound = sound && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
                core::destroy(&tracking);
            }
        }
        destroy(program);
    }
    PYCO_SCRIPT_CHECK(context, sound && ends[0] > 100 && ends[1] > 100);
    destroy(compiler);
}
