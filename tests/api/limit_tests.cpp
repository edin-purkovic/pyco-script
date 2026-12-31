// tests/api/limit_tests.cpp - what a call asks before it is made (plans/008-speed 03 T13, T14): its depth, its step and
// the room for its frame, by each way that a script calls, in an entry and in one inside another, by the run's VM and
// by the one that counts work; and an interrupt sent by another thread, which ends one entry, and is lost to none.

#include "cases.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/core/atomic.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    const char *const TEXT = R"(import nest

walker :: interface { walk :: function(n int) int }

one :: struct { k int }

export down :: function(n int) int {
    if n <= 0 { return 0 }
    return down(n - 1) + 1
}

export held :: function(n int) int {
    text := "a{n}"
    if n <= 0 { return text.length() - 2 }
    return held(n - 1) + 1
}

turned :: function(f function(int) int, n int) int {
    return if n <= 0 then 0 else f(n - 1) + 1
}

export valued :: function(n int) int { return turned(valued, n) }

walked :: function(w walker, n int) int {
    return if n <= 0 then 0 else w.walk(n) + 1
}

one.walk :: function(n int) int { return walked(one { .k = this.k }, n - 1) }

export member :: function(n int) int { return walked(one { .k = 1 }, n) }

kept :: function(n int) int {
    text := ""
    if n % 3 == 1 { text = "b{n % 10}" }
    return text.length()
}

spoiled :: function(n int) int {
    cells := [4]int64{}
    for index in 0 ..< 4 { cells[index] = -1 }
    return int(cells[n % 4])
}

wide :: function(n int) int {
    cells := [20000]int{}
    cells[n] = n + 1
    return cells[n]
}

applied :: function(f function(int) int, n int) int { return if n < 0 then applied(f, -n) else f(n) }

two :: struct { k int }

two.walk :: function(n int) int {
    text := ""
    if n % 3 == 1 { text = "c{n % 10}" }
    return text.length() * this.k
}

export valued_again :: function(n int) int {
    total := 0
    for index in 0 ..< n { total += applied(spoiled, index) + applied(kept, index) }
    return total
}

export member_again :: function(n int) int {
    total := 0
    for index in 0 ..< n { total += applied(spoiled, index) + walked(two { .k = 1 }, index + 1) }
    return total
}

export widened :: function(n int) int { return applied(kept, 0) + applied(wide, n) }

count :: function(&mutable all [3]int, n int) {
    if n <= 0 { return }
    all[n % 3] += 1
    count(&mutable all, n - 1)
}

export given :: function(n int) int {
    all := [3]int{}
    count(&mutable all, n)
    return all[0] + all[1] + all[2]
}

export spun :: function(n int) int {
    total := 0
    for index in 0 ..< n { total += index % 2 }
    return total
}

export within :: function(n int) int { return nest.entered(n) }

export onward :: function(n int) int {
    inside := nest.entered(n)
    return spun(100) + inside
}
)";

    // A function of TEXT's by its depth: `each` levels for each of its n, and `first` for none.
    struct way_t
    {
        const char *name;
        uint32_t first;
        uint32_t each;
    };

    const way_t WAYS[] = {{"down", 1, 1}, {"held", 1, 1}, {"valued", 2, 2}, {"member", 2, 2}, {"given", 2, 1}};

    struct nest_t
    {
        const program_t *program;
        const char *name; // the entry that `entered` starts
        call_status_t ended;
        int32_t gave;
        uint64_t budget = 0; // of steps, its own; 0 for what the entry around it has left
    };

    int32_t _entered(host_call_t *call_of, int32_t n)
    {
        nest_t *nest = static_cast<nest_t *>(user_data(call_of));
        nest->gave = 0;
        nest->ended = call(context_of(call_of), {.run_allocator = nullptr, .step_budget = nest->budget}, find_entry<int32_t(int32_t)>(nest->program, nest->name), &nest->gave, n);
        return nest->gave;
    }

    program_t *_compiled(test::context_t *context, compiler_t *compiler, host_t *host, uint32_t form)
    {
        compile_options_t options = {.host = host};
        options.unoptimized = (form & 1) != 0;
        options.work_budgets = (form & 2) != 0;
        program_t *program = nullptr;
        const compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program);
        const text_t said = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(said.length), said.data);
        PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
        return program;
    }
} // namespace

void a_call_asks_its_depth_then_its_step(test::context_t *context)
{
    // Each way at every depth to 40, under each limit of depth and budget of steps around what it needs: the first
    // call that either refuses ends it, by the depth where both do, since a call not made is no step (20). One context
    // for all, its stacks small at first, so its limits, its stacks' room and the deepest it nested all change between
    // entries.
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, add_function(add_module(host, "nest"), "entered", _entered, {.effect = effect_t::may_call_script, .traps = {}}) && is_valid(host));
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler();
        program_t *program = _compiled(context, compiler, host, form);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        nest_t nest = {.program = program, .name = "down", .ended = call_status_t::returned, .gave = 0};
        context_t *running = create_context({.allocator = context->allocator, .register_capacity = 300, .user_data = &nest});
        const uint64_t plenty = (form & 2) != 0 ? uint64_t{1} << 40 : 0;
        uint32_t wrong = 0;
        for (const way_t &way : WAYS)
        {
            for (int32_t n = 0; n <= 40; n += n < 6 ? 1 : 17)
            {
                const uint32_t needed = way.first + way.each * static_cast<uint32_t>(n);
                for (uint32_t depth = needed > 3 ? needed - 3 : 1; depth <= needed + 1; depth++)
                {
                    for (uint32_t budget = needed > 3 ? needed - 3 : 1; budget <= needed + 1; budget++)
                    {
                        set_limits(running, depth, budget, 0);
                        wrong += (depth + budget) % 7 == 0 && !vm::shrink(&running->machine) ? 1 : 0; // its stacks small again
                        int32_t gave = 0;
                        const call_status_t status = call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, way.name), &gave, n);
                        const bool returns = needed <= depth && needed <= budget;
                        const bool deep = !returns && depth <= budget;
                        const trap_kind_t kind = deep ? trap_kind_t::stack_overflow : trap_kind_t::budget_exhausted;
                        const uint64_t steps = returns ? needed : deep ? depth : uint64_t{budget} + 1;
                        const bool held = spent(running).steps == steps && (returns ? status == call_status_t::returned && gave == n : status == call_status_t::trapped && trap(running).kind == kind && trap_frame_count(running) == (deep ? depth : budget));
                        if (!held && wrong++ < 5)
                        {
                            printf("%s(%d), form %u, depth %u and budget %u: status %d, %llu steps and %u frames\n", way.name, n, form, depth, budget, static_cast<int>(status), static_cast<unsigned long long>(spent(running).steps), trap_frame_count(running));
                        }
                    }
                }
            }
        }
        // The same inside a host's function that a script called: two levels stand, and their steps are the outer's.
        for (const way_t &way : WAYS)
        {
            nest.name = way.name;
            for (int32_t n = 0; n <= 6; n++)
            {
                const uint32_t needed = 1 + way.first + way.each * static_cast<uint32_t>(n);
                for (uint32_t depth = needed > 2 ? needed - 2 : 1; depth <= needed; depth++)
                {
                    set_limits(running, depth, 0, 0);
                    int32_t gave = 0;
                    const call_status_t status = call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, "within"), &gave, n);
                    const bool held = status == call_status_t::returned && (depth == needed ? nest.ended == call_status_t::returned && gave == n : nest.ended == call_status_t::trapped && gave == 0);
                    if (!held && wrong++ < 5)
                    {
                        printf("%s(%d) inside, form %u, depth %u: status %d and %d inside\n", way.name, n, form, depth, static_cast<int>(status), static_cast<int>(nest.ended));
                    }
                }
            }
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
        destroy(running);
        destroy(program);
        destroy(compiler);
    }
    destroy(host);
}

void a_frames_memory_is_its_own_by_each_way(test::context_t *context)
{
    // A call through a value, and one of a member, whose function keeps a string, made where frames have stood as deep
    // and left other bytes: it takes the memory in its own handler (T13), and its string is empty until it is written.
    // Then one whose memory needs a chunk of its own, which the context's allocator refuses: the call isn't made, so
    // the trap stands in its caller.
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, add_function(add_module(host, "nest"), "entered", _entered, {.effect = effect_t::may_call_script, .traps = {}}) && is_valid(host));
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler();
        program_t *program = _compiled(context, compiler, host, form);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        const uint64_t plenty = (form & 2) != 0 ? uint64_t{1} << 40 : 0;
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        PYCO_SCRIPT_REQUIRE(context, running != nullptr);
        int32_t gave = 0;
        // Each turn -1 of the bytes left, and 2 of a string of two, which every third turn writes; a member's one more.
        PYCO_SCRIPT_CHECK(context, call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, "valued_again"), &gave, 30) == call_status_t::returned && gave == -10);
        PYCO_SCRIPT_CHECK(context, call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, "member_again"), &gave, 30) == call_status_t::returned && gave == 20);
        tracking.limit_bytes = core::live_bytes(&tracking);
        PYCO_SCRIPT_CHECK(context, call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, "widened"), &gave, 7) == call_status_t::trapped);
        tracking.limit_bytes = 0;
        const bool held = trap(running).kind == trap_kind_t::out_of_memory && trap_frame_count(running) == 2 && same_text(trap_frame(running, 0).function, "applied") && same_text(trap_frame(running, 1).function, "widened");
        if (!held)
        {
            const text_t said = render_trap(running);
            printf("form %u: %.*s", form, static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        destroy(running);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
        core::destroy(&tracking);
        destroy(program);
        destroy(compiler);
    }
    destroy(host);
}

namespace
{
    // One thread sends an interrupt each time the other asks for one, after a wait that differs, and says when it has
    // been sent.
    struct sender_t
    {
        context_t *target;
        uint32_t rounds;
        uint32_t asked; // by the case's thread
        uint32_t sent;  // by the sender's
    };

    void _send(void *argument)
    {
        sender_t *sender = static_cast<sender_t *>(argument);
        uint32_t drawn = 2463534242u;
        for (uint32_t round = 1; round <= sender->rounds; round++)
        {
            while (core::load_acquire(&sender->asked) < round)
            {
            }
            drawn ^= drawn << 13;
            drawn ^= drawn >> 17;
            drawn ^= drawn << 5;
            for (uint32_t wait = drawn % (round % 3 == 0 ? 4000 : 200); wait > 0; wait--)
            {
                PYCO_SCRIPT_UNUSED(core::load_acquire(&sender->asked));
            }
            interrupt(sender->target);
            core::subtract_ordered(&sender->sent, UINT32_MAX); // one more, seen after all that this thread did before
        }
    }
} // namespace

void an_interrupt_ends_one_entry(test::context_t *context)
{
    // Entries begun and ended without a pause, some inside another, while each interrupt is sent: it ends one of them,
    // at its next step or by the first step of the next; and none other, those that begin before the sender's own
    // call has returned among them (T14: with a word for the interrupt beside the limit, one sent could end two).
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, add_function(add_module(host, "nest"), "entered", _entered, {.effect = effect_t::may_call_script, .traps = {}}) && is_valid(host));
    compiler_t *compiler = create_compiler();
    program_t *program = _compiled(context, compiler, host, 0);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    nest_t nest = {.program = program, .name = "spun", .ended = call_status_t::returned, .gave = 0};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &nest});
    const entry_t<int32_t(int32_t)> entries[] = {find_entry<int32_t(int32_t)>(program, "spun"), find_entry<int32_t(int32_t)>(program, "within")};
    sender_t sender = {.target = running, .rounds = 20000, .asked = 0, .sent = 0};
    test::thread_t thread = {};
    PYCO_SCRIPT_REQUIRE(context, test::start_thread(&thread, _send, &sender));
    uint32_t lost = 0;  // sent, and the entry after it returned
    uint32_t twice = 0; // an entry ended by one that had ended another
    uint32_t late = 0;  // met past the entry's first step, though it was sent before the entry began
    uint64_t begun = 0;
    for (uint32_t round = 1; round <= sender.rounds; round++)
    {
        core::subtract_ordered(&sender.asked, UINT32_MAX);
        bool ended = false;
        while (!ended && lost == 0)
        {
            const bool stands = core::load_acquire(&sender.sent) == round;
            int32_t gave = 0;
            const uint32_t which = begun % 3 == 0 ? 1 : 0;
            nest.ended = call_status_t::returned;
            ended = call(running, entries[which], &gave, static_cast<int32_t>(begun % 23)) == call_status_t::trapped;
            // Met inside: `within` takes no step after it, so it returns, and the interrupt is over with it.
            ended = ended || nest.ended == call_status_t::trapped;
            begun++;
            late += stands && ended && spent(running).steps != 1 ? 1 : 0;
            lost += stands && !ended ? 1 : 0;
        }
        // At once, while the sender may stand between its last write and its return; and once more when it has.
        for (uint32_t after = 0; after < 3; after++)
        {
            while (after == 2 && core::load_acquire(&sender.sent) != round)
            {
            }
            int32_t gave = 0;
            twice += call(running, entries[after % 2], &gave, 5) == call_status_t::returned && gave == 2 ? 0 : 1;
        }
    }
    test::join_thread(&thread);
    if (lost + twice + late != 0)
    {
        printf("of %u interrupts %u were lost, %u ended a second entry and %u came late\n", sender.rounds, lost, twice, late);
    }
    PYCO_SCRIPT_CHECK(context, lost == 0 && twice == 0 && late == 0 && begun >= sender.rounds);
    // And some that are sent for certain between two entries, whatever limit the last one left (T17): the next ends by
    // it at its first step, and the one after it returns.
    uint32_t wrong = 0;
    for (uint32_t round = 0; round < 1000; round++)
    {
        int32_t gave = 0;
        const call_options_t options = {.run_allocator = nullptr, .step_budget = round % 4 == 0 ? uint64_t{0} : uint64_t{4000} * (round % 4)};
        const bool before = call(running, options, entries[round % 2], &gave, 5) == call_status_t::returned && gave == 2;
        interrupt(running);
        const bool ended = call(running, options, entries[round / 2 % 2], &gave, 5) == call_status_t::trapped && spent(running).steps == 1 && same_text(trap_message(running), "it was interrupted");
        wrong += before && ended && call(running, entries[round % 2], &gave, 5) == call_status_t::returned && gave == 2 ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK(context, wrong == 0);
    destroy(running);
    destroy(program);
    destroy(compiler);
    destroy(host);
}

void an_entry_leaves_the_one_around_it_its_own_limit(test::context_t *context)
{
    // One inside another, with a budget of its own that is enough or isn't, or with none: the outer one goes on for as
    // many steps as its own budget has, and not one more (T17).
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, add_function(add_module(host, "nest"), "entered", _entered, {.effect = effect_t::may_call_script, .traps = {}}) && is_valid(host));
    struct inside_t
    {
        uint64_t budget;
        call_status_t ended;
        int32_t gave;
        uint64_t steps; // of the outer entry's: its call, `spun`'s and its rounds, and the inner's where they count on
    };
    const inside_t INSIDE[] = {{0, call_status_t::returned, 2, 107}, {5, call_status_t::returned, 2, 102}, {3, call_status_t::trapped, 0, 102}};
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler();
        program_t *program = _compiled(context, compiler, host, form);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        for (const inside_t &inside : INSIDE)
        {
            nest_t nest = {.program = program, .name = "spun", .ended = call_status_t::returned, .gave = 0, .budget = inside.budget};
            context_t *running = create_context({.allocator = context->allocator, .user_data = &nest});
            const uint64_t plenty = (form & 2) != 0 ? uint64_t{1} << 40 : 0;
            const uint64_t BUDGETS[] = {0, inside.steps, inside.steps - 1};
            for (const uint64_t budget : BUDGETS)
            {
                int32_t gave = 0;
                const call_status_t status = call(running, {.run_allocator = nullptr, .step_budget = budget, .work_budget = plenty}, find_entry<int32_t(int32_t)>(program, "onward"), &gave, 4);
                const bool returns = budget != inside.steps - 1;
                const bool right = nest.ended == inside.ended && spent(running).steps == inside.steps && (returns ? status == call_status_t::returned && gave == 50 + inside.gave : status == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
                if (!right)
                {
                    printf("form %u, a budget of %llu inside and %llu outside: status %d and %d inside, %d given, %llu steps\n", form, static_cast<unsigned long long>(inside.budget), static_cast<unsigned long long>(budget), static_cast<int>(status), static_cast<int>(nest.ended), gave, static_cast<unsigned long long>(spent(running).steps));
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
            destroy(running);
        }
        destroy(program);
        destroy(compiler);
    }
    destroy(host);
}
