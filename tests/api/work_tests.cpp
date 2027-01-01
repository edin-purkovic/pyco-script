// tests/api/work_tests.cpp - an entry's work budget (plans/007-boundary 06 G1, G2, G8, G9): where it ends an entry,
// what `spent` says of one, and whose budget holds an entry inside another, a batch's elements, what a host's
// function makes, and the pieces of a `split`.

#include "cases.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/bytecode/charges.h>

#include <string.h>

using namespace pyco_script;

namespace
{
    constexpr uint64_t _PLENTY = uint64_t{1} << 40;

    // What the host's functions here run and note: the program they call into, a handle's budgets, and what each entry
    // inside the outer one ended with.
    struct work_t
    {
        const program_t *program;
        call_options_t given;
        call_status_t inside;
        spent_t before; // the calling entry's, as the host's function began
        spent_t within; // and the inner one's after it had ended, asked of the outer
        uint32_t calls;
        char said[160];
    };

    struct refusing_table_t
    {
        const allocator_t *from;
        uint32_t asked; // how often a block of the table's size was asked for
    };

    const char *const TEXT = R"(import work

export counted :: function(n int) int {
    held := [string: int]{}
    names := []string{}
    for index in 0 ..< n {
        name := "item {index % 17}"
        names.push(name)
        held[name] = (held[name] ?? 0) + index
    }
    names.sort()
    total := 0
    for name in names { total += held[name] ?? 0 }
    return total & 0xFFFF
}

export spins :: function() {
    count := 0
    while { count = wrapping_add(count, 1) }
}

export copies :: function(n int) int {
    many := []int64{}
    for _ in 0 ..< n { many.push(1) }
    total := 0
    for index in 0 ..< 8 {
        mine := many
        mine[index] = 2
        total += int(mine[index])
    }
    return total
}

export outer :: function(n int) int {
    sum := 0
    for index in 0 ..< n { sum += work.inside(index) }
    return sum
}

export far :: function(n int) int {
    held := []int64{}
    held.reserve(n)
    for index in 0 ..< 8 { held.push(int64(index)) }
    total := 0
    for index in 0 ..< 8 { total += int(held[index]) }
    return total
}

export step :: function(&mutable sum int, add int) { sum += add }

export turn :: function(value int) int {
    total := 0
    for index in 0 ..< value { total += index }
    return total
}

export told :: function(length int) int {
    return work.text(length).length()
}

export pieces :: function(text string) int { return text.split(",").length() }

export filled :: function(&mutable values span[int], value int) { values.fill(value) }

export summed :: function(&mutable into span[ivec3], &values span[ivec3]) { into[0] = values.sum() }
)";
}

static work_t *_work(host_call_t *call)
{
    return static_cast<work_t *>(user_data(call));
}

// An entry of `counted` inside the one that calls, by the budgets the case gave.
static int32_t _inside(host_call_t *made, int32_t index)
{
    work_t *work = _work(made);
    context_t *running = context_of(made);
    const function_t counted = find(work->program, "counted", "function(n int) int");
    int32_t gave = 0;
    const int32_t given = 20 + index;
    const argument_t values[] = {{.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}, {.address = &gave, .size = sizeof(gave), .kind = argument_kind_t::value}};
    work->before = spent(running);
    work->inside = call(running, counted, values, 2, work->given);
    const text_t said = trap_message(running);
    const uint32_t kept = said.length < sizeof(work->said) - 1 ? said.length : static_cast<uint32_t>(sizeof(work->said)) - 1;
    memcpy(work->said, said.data, kept);
    work->said[kept] = '\0';
    work->within = spent(running);
    work->calls++;
    return work->inside == call_status_t::returned ? gave : -1;
}

static text_t _long_text(host_call_t *made, int32_t length)
{
    static char text[1 << 20];
    memset(text, 'x', sizeof(text));
    _work(made)->calls++;
    return {.data = text, .length = static_cast<uint32_t>(length)};
}

static host_t *_host(const allocator_t *allocator)
{
    host_t *host = create_host(allocator);
    const module_t module = add_module(host, "work");
    const bool offered = add_function(module, "inside", _inside, {.effect = effect_t::may_call_script}) && add_function(module, "text", _long_text);
    if (!offered || !is_valid(host))
    {
        const text_t said = host_errors(host);
        printf("%.*s\n", static_cast<int>(said.length), said.data);
    }
    return host;
}

static program_t *_compiled(test::context_t *context, host_t *host, bool work_budgets, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    const compiled_t compiled = compile_text(compiler, text_of(TEXT), {.unoptimized = unoptimized, .work_budgets = work_budgets, .host = host}, &program);
    const text_t said = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(said.length), said.data);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

template <typename T>
static argument_t _of(T *value)
{
    return {.address = value, .size = sizeof(T), .kind = argument_kind_t::value};
}

// One call of a function of one `int` each way.
static call_status_t _call(context_t *running, const program_t *program, const char *name, int32_t given, int32_t *gave, const call_options_t &options = {})
{
    const argument_t values[] = {_of(&given), _of(gave)};
    return call(running, find(program, name, "function(n int) int"), values, 2, options);
}

void a_work_budget_ends_an_entry_where_its_work_passes_it(test::context_t *context)
{
    // `spent` is the least budget that an entry returns with, on any context and in every run; its steps are the
    // steps of an entry without one, and so is what it gives.
    host_t *host = _host(context->allocator);
    for (uint32_t level = 0; level < 2; level++)
    {
        program_t *program = _compiled(context, host, true, level == 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        work_t work = {.program = program};
        context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
        context_t *other = create_context({.allocator = context->allocator, .register_capacity = 1, .user_data = &work});
        other->machine.relocate_at_every_call = true;
        const char *const NAMES[] = {"counted", "copies", "outer", "told", "turn"};
        for (const char *name : NAMES)
        {
            int32_t wanted = 0;
            PYCO_SCRIPT_CHECK(context, _call(running, program, name, 60, &wanted) == call_status_t::returned);
            const spent_t plain = spent(running);
            PYCO_SCRIPT_CHECK(context, plain.steps > 0 && plain.work == 0 && !plain.work_counted);
            int32_t gave = 0;
            PYCO_SCRIPT_CHECK(context, _call(running, program, name, 60, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == wanted);
            const spent_t cost = spent(running);
            PYCO_SCRIPT_CHECK(context, cost.steps == plain.steps && cost.work > cost.steps && cost.work_counted);
            for (uint32_t turn = 0; turn < 2; turn++)
            {
                context_t *const on = turn == 0 ? running : other;
                PYCO_SCRIPT_CHECK(context, _call(on, program, name, 60, &gave, {.work_budget = cost.work}) == call_status_t::returned && gave == wanted && spent(on).work == cost.work && spent(on).steps == cost.steps);
                PYCO_SCRIPT_CHECK(context, _call(on, program, name, 60, &gave, {.work_budget = cost.work - 1}) == call_status_t::trapped && trap(on).kind == trap_kind_t::budget_exhausted && spent(on).work >= cost.work);
            }
            // Anywhere under it, the same place twice.
            for (uint64_t budget = 1; budget < cost.work; budget += 1 + cost.work / 40)
            {
                position_t places[2] = {};
                spent_t spents[2] = {};
                for (uint32_t turn = 0; turn < 2; turn++)
                {
                    context_t *const on = turn == 0 ? running : other;
                    PYCO_SCRIPT_CHECK(context, _call(on, program, name, 60, &gave, {.work_budget = budget}) == call_status_t::trapped && trap(on).kind == trap_kind_t::budget_exhausted);
                    places[turn] = trap(on).position;
                    spents[turn] = spent(on);
                    PYCO_SCRIPT_CHECK(context, spents[turn].work > budget && places[turn].line > 0);
                }
                PYCO_SCRIPT_CHECK(context, places[0].line == places[1].line && places[0].column == places[1].column && spents[0].work == spents[1].work && spents[0].steps == spents[1].steps);
            }
        }
        // What the source doesn't show costs too: 8 copies of an array of 10,000, at as many steps as of 10.
        int32_t gave = 0;
        spent_t costs[2] = {};
        for (uint32_t turn = 0; turn < 2; turn++)
        {
            PYCO_SCRIPT_CHECK(context, _call(running, program, "copies", turn == 0 ? 10 : 10000, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == 16);
            costs[turn] = spent(running);
        }
        printf("pyco-script-api-tests: 8 copies of 10 and of 10,000 numbers at level %u: work of %llu and %llu\n", level, static_cast<unsigned long long>(costs[0].work), static_cast<unsigned long long>(costs[1].work));
        PYCO_SCRIPT_CHECK(context, costs[1].work - costs[0].work > 8 * 9990 * 8 / 32);
        destroy(running);
        destroy(other);
        destroy(program);
    }
    destroy(host);
}

void a_budget_says_which_ran_out(test::context_t *context)
{
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .step_budget = 1000000, .user_data = &work});
    const function_t spins = find(program, "spins", "function()");
    const struct
    {
        call_options_t options;
        const char *said;
    } ENDS[] = {
        {{}, "its step budget of 1,000,000 ran out"},
        {{.step_budget = 999}, "its step budget of 999 ran out"},
        {{.work_budget = 20050}, "its work budget of 20,050 ran out"},
        {{.step_budget = 40, .work_budget = 5000000}, "its step budget of 40 ran out"},
        {{.step_budget = 5000000, .work_budget = 1}, "its work budget of 1 ran out"},
    };
    for (const auto &end : ENDS)
    {
        PYCO_SCRIPT_CHECK(context, call(running, spins, nullptr, 0, end.options) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
        const bool right = same_text(trap_message(running), end.said) && !trap_message_lost(running);
        if (!right)
        {
            printf("`%.*s`, not `%s`\n", static_cast<int>(trap_message(running).length), trap_message(running).data, end.said);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    interrupt(running);
    PYCO_SCRIPT_CHECK(context, call(running, spins, nullptr, 0, {.work_budget = 5000}) == call_status_t::trapped && same_text(trap_message(running), "it was interrupted"));
    PYCO_SCRIPT_CHECK(context, same_text(render_trap(running), "budget_exhausted in spins at main.pyco:17:8: it was interrupted\n"));
    // The context's own, which `set_limits` gives anew, and a call's before it.
    set_limits(running, 0, 0, 30000);
    PYCO_SCRIPT_CHECK(context, call(running, spins, nullptr, 0) == call_status_t::trapped && same_text(trap_message(running), "its work budget of 30,000 ran out") && spent(running).work_counted);
    PYCO_SCRIPT_CHECK(context, call(running, spins, nullptr, 0, {.work_budget = 40000}) == call_status_t::trapped && same_text(trap_message(running), "its work budget of 40,000 ran out"));
    set_limits(running, 0, 70, 0);
    PYCO_SCRIPT_CHECK(context, call(running, spins, nullptr, 0) == call_status_t::trapped && same_text(trap_message(running), "its step budget of 70 ran out") && !spent(running).work_counted);
    destroy(running);
    destroy(program);
    destroy(host);
}

void an_entry_inside_another_spends_its_work(test::context_t *context)
{
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    program_t *bare = _compiled(context, host, false, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr && bare != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
    int32_t gave = 0;
    int32_t wanted = 0;
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &wanted) == call_status_t::returned && !work.before.work_counted && !work.within.work_counted && work.within.steps > work.before.steps);
    int32_t alone[3] = {};
    uint64_t inner = 0;   // what the three cost on their own
    uint64_t dearest = 0; // and the dearest of them
    for (int32_t index = 0; index < 3; index++)
    {
        PYCO_SCRIPT_CHECK(context, _call(running, program, "counted", 20 + index, &alone[index], {.work_budget = _PLENTY}) == call_status_t::returned);
        inner += spent(running).work;
        dearest = spent(running).work > dearest ? spent(running).work : dearest;
    }
    PYCO_SCRIPT_CHECK(context, wanted == alone[0] + alone[1] + alone[2]);
    // With none of its own it counts on in the other's, which it is held to.
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == wanted);
    const uint64_t together = spent(running).work;
    PYCO_SCRIPT_CHECK(context, work.before.work_counted && work.within.work > work.before.work && together >= inner && together < inner + 2000);
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = together}) == call_status_t::returned && gave == wanted && spent(running).work == together);
    work.calls = 0;
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = inner / 2}) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
    PYCO_SCRIPT_CHECK(context, work.calls == 2 && work.inside == call_status_t::trapped && strncmp(work.said, "its work budget of ", 19) == 0 && spent(running).work > inner / 2);
    // Given one of its own it is held to that alone, and the other's count goes on from where it was.
    work.given = {.work_budget = _PLENTY};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == wanted);
    const uint64_t apart = spent(running).work;
    PYCO_SCRIPT_CHECK(context, apart < 2000 && work.within.work == work.before.work);
    // And counted from none, whatever the other has done by then: what the dearest costs alone is enough for each, and
    // one less for all but it.
    work.given = {.work_budget = dearest};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == wanted);
    work.given = {.work_budget = dearest - 1};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave != wanted);
    work.given = {.work_budget = 10};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = apart}) == call_status_t::returned && gave == -3 && strcmp(work.said, "its work budget of 10 ran out") == 0);
    // Inside one whose work isn't counted it is counted from none, and that one's isn't afterwards either.
    work.given = {.work_budget = _PLENTY};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave) == call_status_t::returned && gave == wanted && !work.within.work_counted && !spent(running).work_counted && spent(running).work == 0);
    // A program that doesn't say what its code costs: refused by its own budget, and inside an entry that has one.
    PYCO_SCRIPT_CHECK(context, _call(running, bare, "counted", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, same_text(trap_message(running), "`counted`: it has a work budget, and its program was compiled without `work_budgets`"));
    work.program = bare;
    work.given = {};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 1, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == -1 && work.inside == call_status_t::mismatched);
    PYCO_SCRIPT_CHECK(context, strcmp(work.said, "`counted`: it is called inside an entry that has a work budget, and its program was compiled without `work_budgets`") == 0);
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 1, &gave) == call_status_t::returned && work.inside == call_status_t::returned);
    destroy(running);
    destroy(bare);
    destroy(program);
    destroy(host);
}

void a_batch_is_held_to_its_work_at_each_element(test::context_t *context)
{
    // A batch costs what as many calls do but for the entry's own part, which it has once (AQ786), and one that its
    // budget ends has done the elements before.
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
    constexpr uint32_t COUNT = 64;
    int32_t values[COUNT] = {};
    int32_t results[COUNT] = {};
    const uint64_t entered = bytecode::CHARGES.host_entered / 1024;
    uint64_t each[COUNT + 1] = {entered}; // the work of the first so many, as calls one by one have it
    const function_t turn = find(program, "turn", "function(value int) int");
    for (uint32_t index = 0; index < COUNT; index++)
    {
        values[index] = static_cast<int32_t>(index * 7 % 13);
        const argument_t one[] = {_of(&values[index]), _of(&results[index])};
        PYCO_SCRIPT_CHECK(context, call(running, turn, one, 2, {.work_budget = _PLENTY}) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, spent(running).work > entered);
        each[index + 1] = each[index] + spent(running).work - entered;
    }
    int32_t given[COUNT] = {};
    const batch_value_t spans[] = {{.value = _of(&values[0]), .stride = sizeof(int32_t)}, {.value = _of(&given[0]), .stride = sizeof(int32_t)}};
    PYCO_SCRIPT_CHECK(context, run_batch(running, turn, COUNT, spans, 2, {.work_budget = _PLENTY}) == call_status_t::returned && elements_done(running) == COUNT);
    PYCO_SCRIPT_CHECK(context, spent(running).work == each[COUNT] && memcmp(given, results, sizeof(given)) == 0);
    for (uint32_t done = 0; done < COUNT; done++)
    {
        // With what the first `done` cost and one more, it ends in the element after them, or before it starts.
        memset(given, 0xFF, sizeof(given));
        PYCO_SCRIPT_CHECK(context, run_batch(running, turn, COUNT, spans, 2, {.work_budget = each[done] + 1}) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted && elements_done(running) == done);
        PYCO_SCRIPT_CHECK(context, memcmp(given, results, done * sizeof(int32_t)) == 0 && given[done] == -1 && trap(running).has_element && trap(running).element == done);
    }
    destroy(running);
    destroy(program);
    destroy(host);
}

void what_a_host_makes_is_worked_for(test::context_t *context)
{
    // A text of the host's becomes a string of the script's: its bytes cost, though no step shows it, and the host's
    // own time doesn't. By hand: the bytes past the shorter's at the rate of a byte copied.
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
    uint64_t costs[2] = {};
    for (uint32_t turn = 0; turn < 2; turn++)
    {
        int32_t gave = 0;
        const int32_t length = turn == 0 ? 100 : 1 << 20;
        PYCO_SCRIPT_CHECK(context, _call(running, program, "told", length, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == length);
        costs[turn] = spent(running).work;
    }
    const uint64_t bytes = (uint64_t{1} << 20) - 100;
    const uint64_t wanted = bytes * bytecode::CHARGES.byte / 1024;
    printf("pyco-script-api-tests: a host's text of 100 bytes and of a megabyte: work of %llu and %llu\n", static_cast<unsigned long long>(costs[0]), static_cast<unsigned long long>(costs[1]));
    PYCO_SCRIPT_CHECK(context, costs[1] - costs[0] >= wanted && costs[1] - costs[0] <= wanted + 1);
    destroy(running);
    destroy(program);
    destroy(host);
}

// A row over a whole array is charged before it works (008/06 W13): at each budget under what the entry costs, the
// host's own elements are all as they were or all written, never some of them, and written only where the budget ends
// it in the few steps after the row.
void a_row_over_a_whole_array_stops_before_it_writes(test::context_t *context)
{
    struct three_t
    {
        int32_t x;
        int32_t y;
        int32_t z;
    };
    constexpr uint32_t COUNT = 1024;
    int32_t numbers[COUNT];
    three_t values[COUNT];
    three_t into[1];
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
    for (uint32_t index = 0; index < COUNT; index++)
    {
        values[index] = {.x = static_cast<int32_t>(index), .y = 1, .z = -2};
    }
    const int32_t nine = 9;
    const span_t<int32_t> all = {.first = numbers, .count = COUNT, .stride = sizeof(int32_t)};
    const span_t<three_t> from = {.first = values, .count = COUNT, .stride = sizeof(three_t)};
    const span_t<three_t> to = {.first = into, .count = 1, .stride = sizeof(three_t)};
    const argument_t fill[] = {_of(&all), _of(&nine)};
    const argument_t sum[] = {_of(&to), _of(&from)};
    for (uint32_t which = 0; which < 2; which++)
    {
        const bool fills = which == 0;
        const function_t entry = fills ? find(program, "filled", "function(&mutable values span[int], value int)")
                                       : find(program, "summed", "function(&mutable into span[ivec3], &values span[ivec3])");
        PYCO_SCRIPT_REQUIRE(context, entry._of != nullptr);
        uint64_t budget = _PLENTY;
        uint32_t whole = 0;
        uint32_t untouched = 0;
        bool held = true;
        do
        {
            for (uint32_t index = 0; index < COUNT; index++)
            {
                numbers[index] = -1 - static_cast<int32_t>(index);
            }
            into[0] = {.x = 7, .y = 7, .z = 7};
            const call_status_t status = call(running, entry, fills ? fill : sum, 2, {.work_budget = budget});
            uint32_t written = 0;
            for (uint32_t index = 0; index < COUNT; index++)
            {
                written += numbers[index] == nine ? 1 : 0;
            }
            const bool summed = into[0].x == 523776 && into[0].y == 1024 && into[0].z == -2048;
            const bool now = fills ? written == COUNT : summed;
            const bool before = fills ? written == 0 && numbers[0] == -1 && numbers[COUNT - 1] == -1024 : into[0].x == 7 && into[0].y == 7 && into[0].z == 7;
            held &= now != before && (budget == _PLENTY ? status == call_status_t::returned && now
                                                       : status == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
            whole += now ? 1 : 0;
            untouched += before ? 1 : 0;
            budget = budget == _PLENTY ? spent(running).work - 1 : budget - 1;
        } while (held && budget > 0);
        printf("pyco-script-api-tests: %s over %u elements: written at %u of its budgets, untouched at %u\n", fills ? "a fill" : "a sum", COUNT, whole, untouched);
        PYCO_SCRIPT_CHECK(context, held && whole > 0 && whole < 64 && untouched > 300);
    }
    destroy(running);
    destroy(program);
    destroy(host);
}

void a_text_of_separators_ends_within_a_piece(test::context_t *context)
{
    // Its pieces are all empty, so none makes a block, and how many there are is known only as they are found (AQ787):
    // each is charged there, so a budget that ends among them ends within one of them.
    constexpr uint32_t COUNT = 1u << 22;
    static char separators[COUNT];
    memset(separators, ',', sizeof(separators));
    host_t *host = _host(context->allocator);
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &work});
    const function_t pieces = find(program, "pieces", "function(text string) int");
    const text_t text = {.data = separators, .length = COUNT};
    int32_t gave = 0;
    argument_t values[] = {_of(&text), _of(&gave)};
    values[0].kind = argument_kind_t::text;
    PYCO_SCRIPT_CHECK(context, call(running, pieces, values, 2, {.work_budget = _PLENTY}) == call_status_t::returned && gave == static_cast<int32_t>(COUNT + 1));
    const uint64_t whole = spent(running).work;
    const uint64_t found = bytecode::steps_of(COUNT + 1, bytecode::CHARGES.piece);
    const uint64_t piece = bytecode::CHARGES.piece / 1024 + 1;
    PYCO_SCRIPT_REQUIRE(context, whole > found && whole - found < found);
    // The rest, before the search and after it, costs less than all the pieces, so each of these ends among them.
    const uint64_t rest = whole - found;
    for (uint32_t part = 0; part < 8; part++)
    {
        const uint64_t budget = rest + (found - rest) / 8 * part;
        PYCO_SCRIPT_CHECK(context, call(running, pieces, values, 2, {.work_budget = budget}) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
        PYCO_SCRIPT_CHECK(context, spent(running).work > budget && spent(running).work <= budget + piece);
    }
    printf("pyco-script-api-tests: %u separators split: work of %llu, their pieces' %llu\n", COUNT, static_cast<unsigned long long>(whole), static_cast<unsigned long long>(found));
    destroy(running);
    destroy(program);
    destroy(host);
}

// Refuses the first request of the size of the table of pages, and gives the rest.
static void *_no_table(void *user_data, size_t size, size_t alignment)
{
    refusing_table_t *refusing = static_cast<refusing_table_t *>(user_data);
    const bool table = size == sizeof(vm::far_pages_t);
    refusing->asked += table ? 1 : 0;
    return table && refusing->asked == 1 ? nullptr : refusing->from->allocate(refusing->from->user_data, size, alignment);
}

static void _give_back(void *user_data, void *memory, size_t size, size_t alignment)
{
    const refusing_table_t *refusing = static_cast<const refusing_table_t *>(user_data);
    refusing->from->free(refusing->from->user_data, memory, size, alignment);
}

void a_refused_table_of_pages_ends_what_it_is_for(test::context_t *context)
{
    // Work is the same in every run (20), so no run goes on without the table that tells its far reads: a compile whose
    // table is refused is refused, and an entry traps, as for any other allocation (AQ792).
    const char *const CONSTANT = "reads :: function(n int) int {\n    held := []int64{}\n    held.reserve(n)\n    for index in 0 ..< 8 { held.push(int64(index)) }\n    total := 0\n    for index in 0 ..< 8 { total += int(held[index]) }\n    return total\n}\n\n"
                                 "READ :: reads(600000)\n\nexport read :: function() int { return READ }\n";
    refusing_table_t refusing = {.from = context->allocator, .asked = 0};
    const allocator_t refused = {.allocate = _no_table, .reallocate = nullptr, .free = _give_back, .user_data = &refusing};
    compiler_t *compiler = create_compiler({.allocator = &refused});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *constant = nullptr;
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of(CONSTANT), {}, &constant) == compiled_t::refused && constant == nullptr && refusing.asked == 1);
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of(CONSTANT), {}, &constant) == compiled_t::compiled && constant != nullptr && refusing.asked == 2);
    destroy(constant);
    destroy(compiler);

    // An entry that reads a block past 4 MB, each of its context's allocations refused in turn: it gives what it gives
    // and costs what it costs, or it traps for memory, and then does both once there is some.
    host_t *host = _host(context->allocator);
    for (uint32_t level = 0; level < 2; level++)
    {
        program_t *program = _compiled(context, host, true, level == 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        uint64_t whole = 0;
        uint32_t without_table = 0;
        uint32_t trapped = 0;
        for (uint64_t at = 0; at < 64; at++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
            work_t work = {.program = program};
            context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &work});
            PYCO_SCRIPT_CHECK(context, running != nullptr || at > 0);
            if (running != nullptr)
            {
                int32_t gave = 0;
                const call_status_t ended = _call(running, program, "far", 600000, &gave, {.work_budget = _PLENTY});
                const bool out = ended == call_status_t::trapped && trap(running).kind == trap_kind_t::out_of_memory;
                whole = at == 0 ? spent(running).work : whole;
                PYCO_SCRIPT_CHECK(context, out ? at > 0 : ended == call_status_t::returned && gave == 28 && spent(running).work == whole);
                trapped += out ? 1 : 0;
                without_table += running->far == nullptr ? 1 : 0;
                PYCO_SCRIPT_CHECK(context, out || (running->far != nullptr && running->far->numbers == 1));
                tracking.fail_at = 0;
                PYCO_SCRIPT_CHECK(context, _call(running, program, "far", 600000, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && gave == 28 && spent(running).work == whole);
                destroy(running);
            }
            const bool reached = at == 0 || at <= core::allocation_count(&tracking);
            PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
            core::destroy(&tracking);
            if (!reached)
            {
                break;
            }
            PYCO_SCRIPT_CHECK(context, at < 63);
        }
        PYCO_SCRIPT_CHECK(context, without_table == 1 && trapped > without_table);
        destroy(program);
    }

    // A batch refused it has done none of its elements. A context has one table: an entry inside another that has it
    // asks for none, whosever budget it runs on, and one that starts the count inside an entry without asks once.
    program_t *program = _compiled(context, host, true, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    work_t work = {.program = program};
    refusing.asked = 0;
    context_t *running = create_context({.allocator = &refused, .user_data = &work});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    const function_t turn = find(program, "turn", "function(value int) int");
    const int32_t taken[] = {3, 4, 5};
    int32_t given[] = {-1, -1, -1};
    const batch_value_t spans[] = {{.value = _of(&taken[0]), .stride = sizeof(int32_t)}, {.value = _of(&given[0]), .stride = sizeof(int32_t)}};
    PYCO_SCRIPT_CHECK(context, run_batch(running, turn, 3, spans, 2, {.work_budget = _PLENTY}) == call_status_t::trapped && trap(running).kind == trap_kind_t::out_of_memory);
    PYCO_SCRIPT_CHECK(context, elements_done(running) == 0 && given[0] == -1 && given[1] == -1 && given[2] == -1 && refusing.asked == 1);
    PYCO_SCRIPT_CHECK(context, run_batch(running, turn, 3, spans, 2, {.work_budget = _PLENTY}) == call_status_t::returned && elements_done(running) == 3);
    PYCO_SCRIPT_CHECK(context, given[0] == 3 && given[1] == 6 && given[2] == 10 && refusing.asked == 2);
    int32_t gave = 0;
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && work.calls == 3 && refusing.asked == 2);
    work.given = {.work_budget = _PLENTY};
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave, {.work_budget = _PLENTY}) == call_status_t::returned && work.calls == 6 && refusing.asked == 2);
    destroy(running);
    refusing.asked = 1; // so none is refused from here on
    running = create_context({.allocator = &refused, .user_data = &work});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    PYCO_SCRIPT_CHECK(context, _call(running, program, "outer", 3, &gave) == call_status_t::returned && work.calls == 9 && refusing.asked == 2);
    destroy(running);
    destroy(program);
    destroy(host);
}
