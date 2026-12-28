// tests/api/each_tests.cpp - batches by C++'s own types (docs/language/20, "Batches", plans/007-boundary 04-2): an
// `each` over an array of the host's own structs and over arrays of its own, by every way a parameter is passed, as
// results alone and beside others, with a text for each element; and the counts that make no batch.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace each_tests
{
    enum class level_t : int32_t
    {
        low = 0,
        high = 7,
    };
    // The host's own, whose members a batch takes one by one.
    struct body_t
    {
        uint64_t serial;
        vector3_t position;
        vector3_t velocity;
        bool on;
        int32_t hits;
    };
    // The script's `mover`, by plain types, and by one that says whose its name and tags are.
    struct mover_t
    {
        float32_t speed;
        string_t name;
        array_t<int32_t> tags;
    };
    struct own_mover_t
    {
        float32_t speed;
        owned_t<string_t> name;
        owned_t<array_t<int32_t>> tags;
    };
} // namespace each_tests

using namespace each_tests;

template <> struct pyco_script::script_type<mover_t>
{
    static constexpr const char *NAME = "mover";
    static bool has_layout(const layout_check_t &check)
    {
        return has_fields(check, {field("speed", &mover_t::speed), field("name", &mover_t::name), field("tags", &mover_t::tags)});
    }
};
template <> struct pyco_script::script_type<own_mover_t>
{
    static constexpr const char *NAME = "mover";
    static bool has_layout(const layout_check_t &check)
    {
        return has_fields(check, {field("speed", &own_mover_t::speed), field("name", &own_mover_t::name), field("tags", &own_mover_t::tags)});
    }
};

static const char SCRIPT[] = R"(import scene

mover :: struct { speed float, name string, tags []int }

step :: function(&mutable position vec3, &velocity vec3, on bool, dt float) {
    position += if on then velocity * dt else vec3(0.0)
}
mover.update :: mutable function(id int, dt float) (float, string) {
    this.speed += dt
    this.name += "{id}"
    this.tags.push(id * 10)
    return this.speed, "{this.name}:{this.tags.length()}"
}
length :: function(v vec3) float { return v.x + v.y + v.z }
shown :: function(name string, kind scene.level, &m mover, big uint64) string { return "{name}/{kind}/{m.name}/{big}" }
tally :: function(&mutable hits int, &mutable total int, &all span[int], names []string) {
    hits += all.length() + names.length()
    total += hits
}
joined :: function(&mutable text string, more string) { text += more }
)";

void typed_batches_run_over_each(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_enum<level_t>(add_module(host, "scene"), "level", {{"low", level_t::low}, {"high", level_t::high}}) && is_valid(host));
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    if (compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, options, &program) != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    reason_t why = {};

    // Members of an array of the host's structs beside an array of its own, and one step for all.
    const entry_t<void(vector3_t &, const vector3_t &, bool, float32_t)> step = find_entry<void(vector3_t &, const vector3_t &, bool, float32_t)>(program, "step", &why);
    PYCO_SCRIPT_CHECK(context, step && why.length == 0);
    body_t bodies[5] = {};
    bool ons[5] = {true, false, true, true, false};
    for (uint32_t index = 0; index < 5; index++)
    {
        float32_t number = static_cast<float32_t>(index);
        bodies[index] = {.serial = 100 + index, .position = {.x = number, .y = 0.0f, .z = 1.0f}, .velocity = {.x = 2.0f, .y = number, .z = -2.0f}, .on = !ons[index], .hits = static_cast<int32_t>(index)};
    }
    PYCO_SCRIPT_CHECK(context, run_batch(running, step, each(&bodies[0].position, 5, sizeof(body_t)), each(&bodies[0].velocity, 5, sizeof(body_t)), each(ons), 0.5f) == call_status_t::returned && elements_done(running) == 5);
    bool right = true;
    for (uint32_t index = 0; index < 5; index++)
    {
        float32_t number = static_cast<float32_t>(index);
        float32_t moved = ons[index] ? 0.5f : 0.0f;
        right = right && bodies[index].position.x == number + 2.0f * moved && bodies[index].position.y == number * moved && bodies[index].position.z == 1.0f - 2.0f * moved && bodies[index].serial == 100 + index && bodies[index].hits == static_cast<int32_t>(index);
    }
    PYCO_SCRIPT_CHECK(context, right);

    // A method over states of the host's own, each kind of them, with two results; twice, the second over the rest.
    const entry_t<values_t<float32_t, string_t>(own_mover_t &, int32_t, float32_t)> update = find_entry<values_t<float32_t, string_t>(own_mover_t &, int32_t, float32_t)>(program, "mover.update", &why);
    const entry_t<values_t<float32_t, string_t>(mover_t &, int32_t, float32_t)> plainly = find_entry<values_t<float32_t, string_t>(mover_t &, int32_t, float32_t)>(program, "mover.update", &why);
    PYCO_SCRIPT_CHECK(context, update && plainly);
    own_mover_t movers[4] = {};
    mover_t plain[4] = {};
    for (uint32_t index = 0; index < 4; index++)
    {
        PYCO_SCRIPT_CHECK(context, initialize(program, &movers[index], &why) && initialize(program, &plain[index], &why));
    }
    const int32_t ids[4] = {3, 4, 5, 6};
    values_t<float32_t, string_t> gave[4] = {};
    PYCO_SCRIPT_CHECK(context, run_batch(running, update, each(gave), each(movers), each(ids), 0.25f) == call_status_t::returned && gave[3].first == 0.25f && same_text(text_of(gave[0].second), "3:1") && same_text(text_of(gave[3].second), "6:1"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, {.run_allocator = nullptr, .step_budget = 2}, plainly, each(gave), owned(each(plain)), each(ids), 0.5f) == call_status_t::trapped && elements_done(running) == 2 && same_text(text_of(gave[1].second), "4:1"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, plainly, each(gave + 2, 2), owned(each(plain + 2, 2)), each(ids + 2, 2), 0.5f) == call_status_t::returned && elements_done(running) == 2 && same_text(text_of(gave[3].second), "6:1") && gave[2].first == 0.5f);
    PYCO_SCRIPT_CHECK(context, run_batch(running, plainly, each(gave), each(plain), each(ids), 0.5f) == call_status_t::mismatched && elements_done(running) == 0 &&
                                   same_text(trap_message(running), "`mover.update`: argument 0 holds a string, an array, a map or an interface's value and is written: a batch writes the host's own alone, which `owned` lends"));

    // Texts, an enum's values, structs read and a wide number, and a string for each.
    const entry_t<string_t(text_t, level_t, const mover_t &, uint64_t)> shown = find_entry<string_t(text_t, level_t, const mover_t &, uint64_t)>(program, "shown", &why);
    PYCO_SCRIPT_CHECK(context, shown && why.length == 0);
    const text_t names[3] = {{.data = "one", .length = 3}, {.data = "", .length = 0}, {.data = "three", .length = 5}};
    const level_t kinds[3] = {level_t::high, level_t::low, level_t::high};
    string_t said[3] = {};
    PYCO_SCRIPT_CHECK(context, run_batch(running, shown, each(said), each(names), each(kinds), each(plain, 3), each(&bodies[0].serial, 3, sizeof(body_t))) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, same_text(text_of(said[0]), "one/scene.level.high/3/100") && same_text(text_of(said[1]), "/scene.level.low/4/101") && same_text(text_of(said[2]), "three/scene.level.high/5/102"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, shown, each(said), "all", level_t::low, plain[3], each(&bodies[0].serial, 3, sizeof(body_t))) == call_status_t::returned && same_text(text_of(said[2]), "all/scene.level.low/6/102"));

    // A sum, a span and an array that are the same for all.
    const entry_t<void(int32_t &, int32_t &, span_t<const int32_t>, const array_t<string_t> &)> tally = find_entry<void(int32_t &, int32_t &, span_t<const int32_t>, const array_t<string_t> &)>(program, "tally", &why);
    const entry_t<void(int32_t &, int32_t &, span_t<const int32_t>, array_t<string_t>)> tallied = find_entry<void(int32_t &, int32_t &, span_t<const int32_t>, array_t<string_t>)>(program, "tally", &why);
    PYCO_SCRIPT_CHECK(context, !tally && tallied);
    int32_t total = 0;
    const array_t<string_t> none = {};
    PYCO_SCRIPT_CHECK(context, run_batch(running, tallied, each(&bodies[0].hits, 5, sizeof(body_t)), total, span_t<const int32_t>{.first = ids, .count = 4, .stride = sizeof(int32_t)}, none) == call_status_t::returned && total == 0 + 1 + 2 + 3 + 4 + 5 * 4);

    // Strings of the host's own, by the type that says so.
    const entry_t<void(string_t &, text_t)> joined = find_entry<void(string_t &, text_t)>(program, "joined", &why);
    owned_t<string_t> texts[3] = {};
    PYCO_SCRIPT_CHECK(context, joined && run_batch(running, joined, each(texts), each(names)) == call_status_t::returned && run_batch(running, joined, each(texts), "!") == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, same_text(text_of(texts[0]), "one!") && same_text(text_of(texts[1]), "!") && same_text(text_of(texts[2]), "three!"));

    // What makes no batch: two counts, a result's among them, and elements that stand on one another.
    const entry_t<float32_t(vector3_t)> length = find_entry<float32_t(vector3_t)>(program, "length", &why);
    float32_t lengths[8] = {};
    PYCO_SCRIPT_CHECK(context, run_batch(running, step, each(&bodies[0].position, 5, sizeof(body_t)), each(&bodies[0].velocity, 5, sizeof(body_t)), each(ons, 4), 0.5f) == call_status_t::mismatched && same_text(trap_message(running), "argument 2 has 4 elements, and argument 0 has 5"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, step, each(&bodies[0].position, 1, sizeof(body_t)), bodies[1].velocity, each(ons), 0.5f) == call_status_t::mismatched && same_text(trap_message(running), "argument 2 has 5 elements, and argument 0 has 1"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, length, each(lengths), each(&bodies[0].position, 5, sizeof(body_t))) == call_status_t::mismatched && same_text(trap_message(running), "result 0 has 8 elements, and argument 0 has 5") && elements_done(running) == 0);
    PYCO_SCRIPT_CHECK(context, run_batch(running, length, each(lengths, 5), each(&bodies[0].position, 5, 0)) == call_status_t::mismatched && same_text(trap_message(running), "argument 0 is an `each` whose elements stand 0 bytes apart: give the value itself where it is the same for every element"));
    PYCO_SCRIPT_CHECK(context, run_batch(running, length, each(lengths, 5), each(&bodies[0].position, 5, sizeof(body_t))) == call_status_t::returned && lengths[4] == bodies[4].position.x + bodies[4].position.y + bodies[4].position.z && lengths[5] == 0.0f);
    PYCO_SCRIPT_CHECK(context, run_batch(running, length, each(lengths, 3), vector3_t{.x = 1.0f, .y = 2.0f, .z = 4.0f}) == call_status_t::returned && lengths[0] == 7.0f && lengths[2] == 7.0f);
    // By the plain form, of which none has a count: what stands past the list isn't read for one (AQ735).
    const vector3_t one = {.x = 1.0f, .y = 2.0f, .z = 4.0f};
    const batch_value_t length_of_all = {.value = {.address = &lengths[0], .size = sizeof(float32_t), .kind = argument_kind_t::value}, .stride = 0};
    const counted_value_t uncounted[] = {{.value = {.value = {.address = &one, .size = sizeof(one), .kind = argument_kind_t::value}, .stride = 0}, .count = SAME_FOR_ALL}, {.value = length_of_all, .count = SAME_FOR_ALL}, {.value = length_of_all, .count = 1}};
    for (uint32_t given = 0; given < 3; given++)
    {
        PYCO_SCRIPT_CHECK(context, run_counted(running, length.function, uncounted, given) == call_status_t::mismatched && elements_done(running) == 0 &&
                                       same_text(trap_message(running), "no value says how many elements the batch has: give one its count, or the count to `run_batch`"));
    }
    // None at all, with no address for any.
    float32_t *const nowhere = nullptr;
    vector3_t *const no_place = nullptr;
    values_t<float32_t, string_t> *const no_values = nullptr;
    PYCO_SCRIPT_CHECK(context, run_batch(running, length, each(nowhere, 0), each(no_place, 0)) == call_status_t::returned && elements_done(running) == 0);
    PYCO_SCRIPT_CHECK(context, run_batch(running, update, each(no_values, 0), each(movers, 0), each(ids, 0), 0.5f) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, run_batch(running, update, each(no_values, 4), each(movers), each(ids), 0.5f) == call_status_t::mismatched && same_text(trap_message(running), "`mover.update`: result 0 has no address"));

    for (uint32_t index = 0; index < 4; index++)
    {
        PYCO_SCRIPT_CHECK(context, destroy(running, program, &movers[index], &why) && destroy(running, program, &plain[index], &why));
    }
    for (owned_t<string_t> &text : texts)
    {
        PYCO_SCRIPT_CHECK(context, destroy(running, program, &text, &why));
    }
    if (why.length > 0)
    {
        printf("%.*s\n", static_cast<int>(why.length), why.text);
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}
