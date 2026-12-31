// tests/vm/host_tests.cpp - a call of a host's function on the VM (plans/007-boundary 02): every type in every way it
// is passed, each value a host may give and each byte it may not, what it breaks and how the entry then ends, and what
// it makes and what becomes of it. The programs are built by hand, each function of theirs a relay: its parameters are
// the host's function's, already where the call wants them, and it returns what the call gave.

#include "../bytecode/host_types.h"
#include "cases.h"

#include "differential/drawn_host.h"
#include "differential/host_bridge.h"

#include <pyco-script/src/core/float_environment.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;
using namespace host_types;
using bytecode::instruction_t;
using bytecode::opcode_t;
using passing_t = bytecode::parameter_mode_t;
using bytecode::slot_kind_t;

namespace
{
    // ---- the functions ----

    // A host's function of a program: a form and a mode for each parameter, a form for each result.
    struct shape_t
    {
        const char *name;
        uint32_t parameter_count;
        uint32_t parameters[3];
        passing_t modes[3];
        uint32_t result_count;
        uint32_t results[3];
        uint32_t trap_count; // of `test.lost` and `test.refused`, the first ones
        bytecode::host_effect_t effect;
    };

    constexpr uint32_t SHAPES_MAXIMUM = 160;
    constexpr uint32_t VALUES_MAXIMUM = 8;

    // A program whose function `index` calls the host's function `index` with its own parameters and returns its
    // results. Its rows point into itself, so it does not move.
    struct relays_t
    {
        char names[SHAPES_MAXIMUM][8];
        type_t types[SHAPES_MAXIMUM][VALUES_MAXIMUM];
        type_t results[SHAPES_MAXIMUM][VALUES_MAXIMUM];
        passing_t modes[SHAPES_MAXIMUM][VALUES_MAXIMUM];
        bytecode::slot_t slots[SHAPES_MAXIMUM][VALUES_MAXIMUM];
        uint32_t forms[SHAPES_MAXIMUM][VALUES_MAXIMUM];
        instruction_t code[SHAPES_MAXIMUM][2];
        hand_function_t functions[SHAPES_MAXIMUM];
        bytecode::signature_t signatures[SHAPES_MAXIMUM];
        uint32_t signature_count;
        bytecode::host_function_t called[SHAPES_MAXIMUM];
        uint32_t count;
        bytecode::verified_program_t program;
    };

    const uint32_t EACH_TRAP[] = {0, 1};
    const bytecode::host_trap_t TRAPS[] = {{.module = core::text("test"), .name = core::text("lost"), .whole = {}}, {.module = core::text("test"), .name = core::text("refused"), .whole = {}}};
} // namespace

static bool _views_equal(core::view_t<const type_t> first, core::view_t<const type_t> second)
{
    return first.count == second.count && (first.count == 0 || memcmp(first.data, second.data, first.count * sizeof(type_t)) == 0);
}

// The signature's index among the program's, whose equal ones are one.
static uint32_t _signature_of(relays_t *relays, const bytecode::signature_t &wanted)
{
    for (uint32_t index = 0; index < relays->signature_count; index++)
    {
        const bytecode::signature_t &held = relays->signatures[index];
        bool same = _views_equal(held.parameters, wanted.parameters) && _views_equal(held.results, wanted.results) && held.write_back_count == wanted.write_back_count && held.slots.count == wanted.slots.count &&
                    memcmp(held.modes.data, wanted.modes.data, wanted.modes.count * sizeof(passing_t)) == 0;
        for (uint32_t slot = 0; slot < wanted.slots.count && same; slot++)
        {
            same = held.slots.data[slot].kind == wanted.slots.data[slot].kind && held.slots.data[slot].record == wanted.slots.data[slot].record;
        }
        if (same)
        {
            return index;
        }
    }
    relays->signatures[relays->signature_count] = wanted;
    return relays->signature_count++;
}

static uint32_t _type_of_form(uint32_t form)
{
    const hand_text_form_t &row = FORMS[form];
    bool scalar = row.kind == text_kind_t::scalar || row.kind == text_kind_t::enumeration || row.kind == text_kind_t::handle;
    return scalar ? row.operand : R + row.operand;
}

// `relays` made of `shapes`, verified and each function given `called` and `data`. The shapes' names rise.
static bool _make_relays(test::context_t *context, relays_t *relays, const shape_t *shapes, uint32_t count, void (*called)(host_call_t *call, void *function_data), void *data)
{
    relays->count = count;
    relays->signature_count = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        const shape_t &shape = shapes[index];
        uint32_t taken = 0;
        uint32_t given = 0;
        uint32_t back = 0;
        uint32_t slots = 0;
        uint32_t places[2] = {};
        for (uint32_t at = 0; at < shape.parameter_count; at++)
        {
            uint32_t type = _type_of_form(shape.parameters[at]);
            relays->forms[index][at] = shape.parameters[at];
            relays->modes[index][taken] = shape.modes[at];
            relays->types[index][taken++] = type < bytecode::TYPE_COUNT ? static_cast<type_t>(type) : type_t::address;
            if (type >= bytecode::TYPE_COUNT)
            {
                relays->slots[index][slots++] = {.kind = slot_kind_t::parameter, .record = type - R, .place = places[0]++};
            }
        }
        for (uint32_t at = 0; at < shape.result_count; at++)
        {
            uint32_t type = _type_of_form(shape.results[at]);
            relays->forms[index][shape.parameter_count + at] = shape.results[at];
            if (type < bytecode::TYPE_COUNT)
            {
                relays->results[index][given++] = static_cast<type_t>(type);
                continue;
            }
            relays->modes[index][taken] = passing_t::value;
            relays->types[index][taken++] = type_t::address;
            relays->slots[index][slots++] = {.kind = slot_kind_t::result, .record = type - R, .place = places[1]++};
        }
        for (uint32_t at = 0; at < shape.parameter_count; at++)
        {
            uint32_t type = _type_of_form(shape.parameters[at]);
            if (type < bytecode::TYPE_COUNT && shape.modes[at] == passing_t::mutable_reference)
            {
                relays->results[index][given + back++] = static_cast<type_t>(type);
            }
        }
        uint32_t results = given + back;
        snprintf(relays->names[index], sizeof(relays->names[index]), "r%u", index);
        relays->code[index][0] = {.opcode = opcode_t::host_call, .a = 0, .b = static_cast<uint8_t>(taken), .c = static_cast<uint8_t>(results), .d = 0, .word = index};
        relays->code[index][1] = {.opcode = opcode_t::return_values, .a = 0, .b = static_cast<uint8_t>(results), .c = 0, .d = 0, .word = 0};
        relays->functions[index] = {.name = relays->names[index], .parameters = {relays->types[index], taken}, .results = {relays->results[index], results}, .write_back_count = back, .frame_size = taken > results ? taken : results, .constants = {},
                                    .table = {}, .table_low = 0, .table_default = 0, .code = {relays->code[index], 2}, .name_range = {}, .modes = {relays->modes[index], taken}, .slots = {relays->slots[index], slots}, .memory_size = 0,
                                    .counted_first = 0, .counted_count = 0};
        const bytecode::signature_t signature = {.parameters = {relays->types[index], taken}, .modes = {relays->modes[index], taken}, .results = {relays->results[index], results}, .write_back_count = back, .slots = {relays->slots[index], slots}};
        relays->called[index] = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text(shape.name), .signature = _signature_of(relays, signature), .effect = shape.effect,
                                 .forms = {relays->forms[index], shape.parameter_count + shape.result_count}, .traps = {EACH_TRAP, shape.trap_count}};
    }
    const hand_memory_t memory = {.records = {RECORDS, PYCO_SCRIPT_COUNT_OF(RECORDS)}, .constants = {}, .strings = {}, .text_forms = {FORMS, FORM_COUNT}, .text_formats = {}, .arrays = {}, .maps = {},
                                  .signatures = {relays->signatures, relays->signature_count}, .method_tables = {}, .host_types = {HOST_TYPES, PYCO_SCRIPT_COUNT_OF(HOST_TYPES)}, .host_constants = {},
                                  .host_functions = {relays->called, count}, .host_traps = {TRAPS, 2}};
    if (!verify_hand(context->allocator, relays->functions, count, true, &relays->program, &memory))
    {
        return false;
    }
    PYCO_SCRIPT_CHECK(context, !bytecode::host_functions_given(&relays->program));
    for (uint32_t index = 0; index < count; index++)
    {
        bytecode::set_host_function(&relays->program, index, called, data);
    }
    PYCO_SCRIPT_CHECK(context, bytecode::host_functions_given(&relays->program));
    return true;
}

static bool _make_context(test::context_t *context, vm::context_t *machine, bool moving)
{
    return vm::create({.allocator = context->allocator, .recursion_limit = 8, .step_budget = 100, .register_capacity = moving ? 1u : 0u, .relocate_at_every_call = moving, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = false}, machine);
}

// ---- every value, in every way it is passed ----

namespace
{
    // A value of a form: a scalar's bits, or a record's bytes; whether its type holds it; and its bytes as a script
    // then has them, the same but where `settled` is given. A number's bits are widened by its type before they come
    // here (plans/008-speed 04 U8), so only a `bool`'s and an enum's may be no value.
    struct sample_t
    {
        uint32_t form;
        bool held;
        uint64_t bits;
        uint8_t bytes[16];
        bool settles;
        uint8_t settled[16];
    };

#define SCALAR(form, held, bits) {form, held, static_cast<uint64_t>(bits), {}, false, {}}
    const sample_t SAMPLES[] = {
        SCALAR(0, true, 0),
        SCALAR(0, true, 1),
        SCALAR(0, false, 2),
        SCALAR(0, false, 0x100),
        SCALAR(1, true, -128),
        SCALAR(2, true, -32768),
        SCALAR(3, true, -7),
        SCALAR(4, true, INT64_MIN),
        SCALAR(5, true, 255),
        SCALAR(6, true, 65535),
        SCALAR(7, true, 0xFFFFFFFF),
        SCALAR(8, true, UINT64_MAX),
        SCALAR(9, true, 0x7FC00001), // a NaN
        SCALAR(10, true, 0xFFF8000000000001),
        SCALAR(LEVEL, true, 1),
        SCALAR(LEVEL, true, 5),
        SCALAR(LEVEL, false, 0),
        SCALAR(LEVEL, false, 3),
        SCALAR(LEVEL, false, 6),
        SCALAR(LEVEL, false, 0x101),
        SCALAR(OBJECT, true, UINT64_MAX),
        {MAYBE, true, 0, {2, 1}, false, {}},
        {MAYBE, true, 0, {0, 0}, false, {}},
        {MAYBE, true, 0, {3, 0}, true, {0, 0}},
        {MAYBE, false, 0, {3, 1}, false, {}},
        {MAYBE, false, 0, {2, 2}, false, {}},
        {MAYBE, false, 0, {0, 255}, false, {}},
        {FLAGS, true, 0, {1, 0, 1}, false, {}},
        {FLAGS, false, 0, {2, 0, 1}, false, {}},
        {FLAGS, false, 0, {1, 255, 1}, false, {}},
        {FLAGS, false, 0, {1, 0, 3}, false, {}},
        {SPOT, true, 0, {1, 2, 0xAA, 0xBB, 7, 0, 0, 0, 5, 1, 0xCC, 0xDD}, false, {}},
        {SPOT, true, 0, {0, 1, 0xAA, 0xBB, 7, 0, 0, 0, 9, 0, 0xCC, 0xDD}, true, {0, 1, 0xAA, 0xBB, 7, 0, 0, 0, 0, 0, 0xCC, 0xDD}},
        {SPOT, false, 0, {2, 2, 0, 0, 7, 0, 0, 0, 5, 1}, false, {}},
        {SPOT, false, 0, {1, 0, 0, 0, 7, 0, 0, 0, 5, 1}, false, {}},
        {SPOT, false, 0, {1, 2, 0, 0, 7, 0, 0, 0, 4, 1}, false, {}},
        {SPOT, false, 0, {1, 2, 0, 0, 7, 0, 0, 0, 5, 7}, false, {}},
        {INT_OR, true, 0, {0, 0, 0, 0, 0xFB, 0xFF, 0xFF, 0xFF}, false, {}},
        {INT_OR, true, 0, {1, 0, 0, 0, 2, 0xAA, 0xBB, 0xCC}, true, {1, 0, 0, 0, 2, 0, 0, 0}},
        {INT_OR, false, 0, {2, 0, 0, 0, 2, 0, 0, 0}, false, {}},
        {INT_OR, false, 0, {0, 0, 0, 1, 2, 0, 0, 0}, false, {}},
        {INT_OR, false, 0, {1, 0, 0, 0, 3, 0, 0, 0}, false, {}},
        {VEC3, true, 0, {0, 0, 0xC0, 0x7F, 0, 0, 0x80, 0x3F, 1, 2, 3, 4}, false, {}},
    };
#undef SCALAR

    // What the host's function does with its value in the call at hand, and what it saw.
    struct play_t
    {
        const sample_t *given; // the value its parameter should have
        const sample_t *gives; // what it writes there or gives as its result, null for nothing
        uint32_t size;         // a record's
        uint32_t calls;
        uint32_t wrong; // the calls whose parameter was not `given`
    };
} // namespace

static uint32_t _size_of(uint32_t form)
{
    switch (form)
    {
    case MAYBE:
        return 2;
    case FLAGS:
        return 3;
    case SPOT:
    case VEC3:
        return 12;
    case INT_OR:
        return 8;
    default:
        return 0; // a scalar's
    }
}

// A result given as the API gives one: its place asked for, and then its value.
static void _give_scalar(host_call_t *call, uint32_t index, uint64_t bits)
{
    if (vm::result_place(call, index, false) != nullptr)
    {
        vm::give_scalar(call, index, bits);
    }
}

static void _give_record(host_call_t *call, uint32_t index, const uint8_t *value)
{
    if (vm::result_place(call, index, true) != nullptr)
    {
        vm::give_record(call, index, value);
    }
}

static void _play(host_call_t *call, void *function_data)
{
    play_t *play = static_cast<play_t *>(function_data);
    play->calls++;
    const bytecode::host_callee_t &callee = *call->callee;
    const uint64_t *arguments = vm::arguments_of(call);
    for (uint32_t index = 0; index < callee.parameter_count; index++)
    {
        const bytecode::host_place_t &place = callee.places[index];
        bool scalar = place.record == bytecode::NO_RECORD;
        bool same = scalar ? arguments[place.at] == play->given->bits : memcmp(reinterpret_cast<const void *>(arguments[place.at]), play->given->bytes, play->size) == 0;
        play->wrong += same ? 0 : 1;
        if (place.writes && play->gives != nullptr)
        {
            if (scalar)
            {
                call->results[place.back] = play->gives->bits;
            }
            else
            {
                memcpy(reinterpret_cast<void *>(arguments[place.at]), play->gives->bytes, play->size);
            }
        }
    }
    for (uint32_t index = 0; index < callee.declared_count && play->gives != nullptr; index++)
    {
        if (callee.places[callee.parameter_count + index].record == bytecode::NO_RECORD)
        {
            _give_scalar(call, index, play->gives->bits);
        }
        else
        {
            _give_record(call, index, play->gives->bytes);
        }
    }
}

void a_host_takes_and_gives_every_value_in_every_way(test::context_t *context)
{
    // Each form in five functions: by value, by `&`, by `&mutable`, as a result, and by value and as a result. A value
    // its type holds goes through whole, but for what an empty optional or a case leaves over, zeroed; any other ends
    // the entry with the breach at the call, the value named, in every way a host can give one (T6, N1, N4).
    static relays_t relays;
    static shape_t shapes[SHAPES_MAXIMUM];
    static char names[SHAPES_MAXIMUM][8];
    const uint32_t passed[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, LEVEL, OBJECT, MAYBE, FLAGS, SPOT, INT_OR, VEC3};
    constexpr uint32_t WAYS = 5;
    uint32_t count = 0;
    for (uint32_t form : passed)
    {
        for (uint32_t way = 0; way < WAYS; way++, count++)
        {
            snprintf(names[count], sizeof(names[count]), "f%03u", count);
            shapes[count] = {.name = names[count], .parameter_count = way == 3 ? 0u : 1u, .parameters = {form}, .modes = {way == 1 ? passing_t::reference : way == 2 ? passing_t::mutable_reference : passing_t::value},
                             .result_count = way >= 3 ? 1u : 0u, .results = {form}, .trap_count = 0, .effect = bytecode::host_effect_t::writes};
        }
    }
    play_t play = {};
    PYCO_SCRIPT_REQUIRE(context, _make_relays(context, &relays, shapes, count, _play, &play));
    uint32_t held = 0;
    uint32_t refused = 0;
    for (uint32_t moving = 0; moving < 2; moving++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, _make_context(context, &machine, moving == 1));
        for (const sample_t &sample : SAMPLES)
        {
            uint32_t at = 0;
            while (passed[at] != sample.form)
            {
                at++;
            }
            // What stands before the call: the form's first value, which its type holds.
            const sample_t *first = &sample;
            while (first > SAMPLES && (first - 1)->form == sample.form)
            {
                first--;
            }
            uint32_t size = _size_of(sample.form);
            for (uint32_t way = 0; way < WAYS; way++)
            {
                if (way < 2 && !sample.held)
                {
                    continue; // a script holds no such value to pass
                }
                alignas(16) uint8_t given[16] = {};
                alignas(16) uint8_t area[16] = {};
                const sample_t *passes = way == 2 ? first : &sample;
                passes = way == 4 && !sample.held ? first : passes;
                memcpy(given, passes->bytes, sizeof(given));
                play = {.given = passes, .gives = way < 2 ? nullptr : &sample, .size = size, .calls = 0, .wrong = 0};
                uint64_t arguments[2] = {};
                uint32_t arguments_count = 0;
                if (way != 3)
                {
                    arguments[arguments_count++] = size == 0 ? passes->bits : reinterpret_cast<uintptr_t>(given);
                }
                if (way >= 3 && size != 0)
                {
                    arguments[arguments_count++] = reinterpret_cast<uintptr_t>(area);
                }
                uint64_t results[1] = {};
                vm::ran_t ran = vm::run(&machine, &relays.program, WAYS * at + way, {arguments, arguments_count}, results);
                const uint8_t *settled = sample.settles ? sample.settled : sample.bytes;
                const uint8_t *left = way == 2 ? given : area;
                bool right = play.calls == 1 && play.wrong == 0 && machine.entry == nullptr && machine.host_call == nullptr;
                if (sample.held)
                {
                    right = right && ran == vm::ran_t::returned && (way < 2 || (size == 0 ? results[0] == sample.bits : memcmp(left, settled, size) == 0));
                    held++;
                }
                else
                {
                    right = right && ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::host_breach && machine.breach == (way == 2 ? vm::breach_t::wrong_value : vm::breach_t::wrong_result) && machine.breach_value == 0 &&
                            machine.breach_function == WAYS * at + way && machine.trap_offset == 0;
                    refused++;
                }
                if (!right)
                {
                    printf("form %u, sample %u, way %u%s: ran %u, trap %u, breach %u of %u, %u calls, %u wrong\n", sample.form, static_cast<uint32_t>(&sample - SAMPLES), way, moving == 1 ? ", moving" : "", static_cast<uint32_t>(ran),
                           static_cast<uint32_t>(machine.trap), static_cast<uint32_t>(machine.breach), machine.breach_value, play.calls, play.wrong);
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
        }
        vm::destroy(&machine);
    }
    printf("a host's values: %u held and %u refused\n", held, refused);
    bytecode::destroy(&relays.program);
}

// ---- what a host breaks (T7) ----------------------------------------------------------------------------------------

namespace
{
    // What the host's function `pair`, (int32, &mutable int32) (int32, ?level) with the trap `test.lost`, does, and the
    // end the entry then has.
    enum class deed_t : uint32_t
    {
        nothing_wrong = 0,
        gives_no_first,
        gives_no_second,
        gives_nothing,
        gives_a_record_first,
        gives_a_scalar_second,
        gives_past_the_last,
        raises_its_trap,
        raises_anothers,
        raises_and_starts_an_entry,
        starts_an_entry,
        asks_for_destruction,
        rounds_toward_zero,
        reads_past_its_arguments,
        breaks_twice,
        runs_out_of_memory,
        breaks_and_runs_out_of_memory,
    };

    struct ending_t
    {
        const char *name;
        deed_t deed;
        bytecode::trap_t trap;
        vm::breach_t breach;
        uint32_t value;
    };
    const ending_t ENDINGS[] = {
        {"nothing wrong", deed_t::nothing_wrong, bytecode::trap_t::none, vm::breach_t::none, 0},
        {"its first result not given", deed_t::gives_no_first, bytecode::trap_t::host_breach, vm::breach_t::missing_result, 0},
        {"its second result not given", deed_t::gives_no_second, bytecode::trap_t::host_breach, vm::breach_t::missing_result, 1},
        {"no result given", deed_t::gives_nothing, bytecode::trap_t::host_breach, vm::breach_t::missing_result, 0},
        {"a scalar result given as a record", deed_t::gives_a_record_first, bytecode::trap_t::host_breach, vm::breach_t::result, 0},
        {"a record's result given as a scalar", deed_t::gives_a_scalar_second, bytecode::trap_t::host_breach, vm::breach_t::result, 1},
        {"a result past the last", deed_t::gives_past_the_last, bytecode::trap_t::host_breach, vm::breach_t::result, 2},
        {"its trap raised", deed_t::raises_its_trap, bytecode::trap_t::host_trap, vm::breach_t::none, 0},
        {"another function's trap raised", deed_t::raises_anothers, bytecode::trap_t::host_breach, vm::breach_t::unnamed_trap, 0},
        {"its trap raised and an entry started", deed_t::raises_and_starts_an_entry, bytecode::trap_t::host_breach, vm::breach_t::entry, 0},
        {"an entry started", deed_t::starts_an_entry, bytecode::trap_t::host_breach, vm::breach_t::entry, 0},
        {"the context's destruction asked for", deed_t::asks_for_destruction, bytecode::trap_t::host_breach, vm::breach_t::destroyed_context, 0},
        {"the rounding changed", deed_t::rounds_toward_zero, bytecode::trap_t::host_breach, vm::breach_t::float_environment, 0},
        {"an argument past the last read", deed_t::reads_past_its_arguments, bytecode::trap_t::host_breach, vm::breach_t::argument, 2},
        {"two promises broken, the first said", deed_t::breaks_twice, bytecode::trap_t::host_breach, vm::breach_t::destroyed_context, 0},
        {"no memory for what it makes", deed_t::runs_out_of_memory, bytecode::trap_t::out_of_memory, vm::breach_t::none, 0},
        {"a promise broken with no memory left", deed_t::breaks_and_runs_out_of_memory, bytecode::trap_t::host_breach, vm::breach_t::destroyed_context, 0},
    };

    struct doing_t
    {
        deed_t deed;
        const relays_t *relays;
        vm::ran_t inner;
        vm::trap_place_t place;
    };
} // namespace

static void _pair(host_call_t *call, void *function_data)
{
    doing_t *doing = static_cast<doing_t *>(function_data);
    const uint64_t *arguments = vm::arguments_of(call);
    const uint8_t two[] = {2, 1};
    uint64_t sum = static_cast<uint64_t>(static_cast<int64_t>(arguments[0]) + static_cast<int64_t>(arguments[1]));
    doing->place = vm::host_call_place(call->context);
    call->results[call->callee->places[1].back] = arguments[0];
    bool first = doing->deed != deed_t::gives_no_first && doing->deed != deed_t::gives_nothing && doing->deed != deed_t::gives_a_record_first;
    bool second = doing->deed != deed_t::gives_no_second && doing->deed != deed_t::gives_nothing && doing->deed != deed_t::gives_a_scalar_second;
    if (first)
    {
        _give_scalar(call, 0, sum);
    }
    if (second)
    {
        _give_record(call, 1, two);
    }
    switch (doing->deed)
    {
    case deed_t::nothing_wrong:
    case deed_t::gives_no_first:
    case deed_t::gives_no_second:
    case deed_t::gives_nothing:
        break;
    case deed_t::gives_a_record_first:
        _give_record(call, 0, two);
        break;
    case deed_t::gives_a_scalar_second:
        _give_scalar(call, 1, 2);
        break;
    case deed_t::gives_past_the_last:
        _give_scalar(call, 2, 2);
        break;
    case deed_t::raises_its_trap:
        call->raised = 1;
        break;
    case deed_t::raises_anothers:
        call->raised = 2;
        break;
    case deed_t::raises_and_starts_an_entry:
        call->raised = 1;
        [[fallthrough]];
    case deed_t::starts_an_entry:
    {
        const uint64_t passed[] = {1, 1, 0};
        uint64_t results[2] = {};
        doing->inner = vm::run(call->context, &doing->relays->program, 0, {passed, 3}, results);
        break;
    }
    case deed_t::asks_for_destruction:
        vm::breach(call->context, vm::breach_t::destroyed_context);
        break;
    case deed_t::rounds_toward_zero:
        core::set_float_control(core::float_control() | core::FLOAT_CONTROL_TOWARD_ZERO);
        break;
    case deed_t::reads_past_its_arguments:
        vm::breach(call->context, vm::breach_t::argument, 2);
        break;
    case deed_t::breaks_twice:
        vm::breach(call->context, vm::breach_t::destroyed_context);
        _give_scalar(call, 7, 0);
        break;
    case deed_t::breaks_and_runs_out_of_memory:
        vm::breach(call->context, vm::breach_t::destroyed_context);
        call->raised = vm::RAISED_OUT_OF_MEMORY;
        break;
    case deed_t::runs_out_of_memory:
        call->raised = vm::RAISED_OUT_OF_MEMORY;
        break;
    }
}

void what_a_host_breaks_ends_the_entry(test::context_t *context)
{
    // Each ends the entry at its call, by the breach alone or by the trap the function names, whatever else it did; the
    // host's own float environment is back after; and the context's next entry runs as if nothing had been.
    static relays_t relays;
    const shape_t PAIR[] = {{.name = "pair", .parameter_count = 2, .parameters = {INT32, INT32}, .modes = {passing_t::value, passing_t::mutable_reference}, .result_count = 2, .results = {INT32, MAYBE}, .trap_count = 1, .effect = bytecode::host_effect_t::writes},
                            {.name = "quit", .parameter_count = 0, .parameters = {}, .modes = {}, .result_count = 0, .results = {}, .trap_count = 2, .effect = bytecode::host_effect_t::writes}};
    doing_t doing = {.deed = deed_t::nothing_wrong, .relays = &relays, .inner = vm::ran_t::returned, .place = {}};
    PYCO_SCRIPT_REQUIRE(context, _make_relays(context, &relays, PAIR, 2, _pair, &doing));
    uint64_t own = core::float_control();
    for (uint32_t moving = 0; moving < 2; moving++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, _make_context(context, &machine, moving == 1));
        for (const ending_t &ending : ENDINGS)
        {
            for (uint32_t after = 0; after < 2; after++) // the deed, then nothing wrong on the same context
            {
                doing.deed = after == 0 ? ending.deed : deed_t::nothing_wrong;
                doing.inner = vm::ran_t::returned;
                bytecode::trap_t trap = after == 0 ? ending.trap : bytecode::trap_t::none;
                alignas(16) uint8_t area[2] = {};
                const uint64_t arguments[] = {static_cast<uint64_t>(int64_t{-3}), 5, reinterpret_cast<uintptr_t>(area)};
                uint64_t results[2] = {};
                vm::ran_t ran = vm::run(&machine, &relays.program, 0, {arguments, 3}, results);
                bool right = machine.trap == trap && machine.breach == (after == 0 ? ending.breach : vm::breach_t::none) && machine.entry == nullptr && machine.host_call == nullptr && machine.steps == 1 && machine.deepest == 1 &&
                             core::float_control() == own && doing.place.function == 0 && doing.place.offset == 0 && doing.place.range.start._value == 10;
                right = right && (trap == bytecode::trap_t::none ? ran == vm::ran_t::returned && results[0] == 2 && static_cast<int64_t>(results[1]) == -3 && area[0] == 2 && area[1] == 1
                                                                 : ran == vm::ran_t::trapped && machine.trap_function == 0 && machine.trap_offset == 0 && machine.trap_range.start._value == 10);
                right = right && (trap != bytecode::trap_t::host_breach || (machine.breach_value == ending.value && machine.breach_function == 0)) && (trap != bytecode::trap_t::host_trap || machine.host_trap == 0);
                bool entered = after == 0 && (ending.deed == deed_t::starts_an_entry || ending.deed == deed_t::raises_and_starts_an_entry);
                right = right && doing.inner == (entered ? vm::ran_t::busy : vm::ran_t::returned);
                if (!right)
                {
                    printf("%s%s%s: ran %u, trap %u, breach %u of %u\n", ending.name, after == 1 ? ", then nothing" : "", moving == 1 ? ", moving" : "", static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap),
                           static_cast<uint32_t>(machine.breach), machine.breach_value);
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
        }
        vm::destroy(&machine);
    }
    core::set_float_control(own);
    bytecode::destroy(&relays.program);
}

// ---- as many values as a call has ----

namespace
{
    constexpr uint32_t MOST = 255; // scalars and records each: PARAMETERS_MAXIMUM and RESULTS_MAXIMUM

    struct most_t
    {
        type_t types[MOST];
        type_t results[MOST];
        passing_t modes[MOST];
        bytecode::slot_t slots[MOST];
        uint32_t forms[2 * MOST];
        uint64_t areas[MOST];
        uint64_t arguments[MOST];
        uint64_t given[MOST];
        uint32_t left; // the one result never given, or UINT32_MAX
    };
} // namespace

// Gives every result but one, the records first, so a bit of theirs kept among the scalars would be written over.
static void _gives_the_most(host_call_t *call, void *function_data)
{
    const most_t *most = static_cast<const most_t *>(function_data);
    const uint8_t level[2] = {2, 1};
    for (uint32_t index = 2 * MOST; index-- > 0;)
    {
        if (index == most->left)
        {
            continue;
        }
        if (index >= MOST)
        {
            _give_record(call, index, level);
        }
        else
        {
            _give_scalar(call, index, UINT64_MAX); // -1
        }
    }
}

void a_host_gives_as_many_results_as_a_call_has(test::context_t *context)
{
    // 255 numbers and 255 records, the most a signature has of each: every one given, all arrive; any one left out,
    // that one is named, whatever the bits of the others are.
    static most_t most;
    most = {};
    for (uint32_t index = 0; index < MOST; index++)
    {
        most.types[index] = type_t::address;
        most.results[index] = type_t::int32;
        most.modes[index] = passing_t::value;
        most.slots[index] = {.kind = slot_kind_t::result, .record = FORMS[MAYBE].operand, .place = index};
        most.forms[index] = static_cast<uint32_t>(type_t::int32);
        most.forms[MOST + index] = MAYBE;
        most.arguments[index] = reinterpret_cast<uintptr_t>(&most.areas[index]);
    }
    const instruction_t code[] = {{.opcode = opcode_t::host_call, .a = 0, .b = MOST, .c = MOST, .d = 0, .word = 0}, {.opcode = opcode_t::return_values, .a = 0, .b = MOST, .c = 0, .d = 0, .word = 0}};
    const hand_function_t relay = {.name = "relay", .parameters = {most.types, MOST}, .results = {most.results, MOST}, .write_back_count = 0, .frame_size = MOST, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                   .code = {code, 2}, .name_range = {}, .modes = {most.modes, MOST}, .slots = {most.slots, MOST}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
    const bytecode::signature_t signature = {.parameters = {most.types, MOST}, .modes = {most.modes, MOST}, .results = {most.results, MOST}, .write_back_count = 0, .slots = {most.slots, MOST}};
    const bytecode::host_function_t called = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("most"), .signature = 0, .effect = bytecode::host_effect_t::writes, .forms = {most.forms, 2 * MOST}, .traps = {}};
    const hand_memory_t memory = {.records = {RECORDS, PYCO_SCRIPT_COUNT_OF(RECORDS)}, .constants = {}, .strings = {}, .text_forms = {FORMS, FORM_COUNT}, .text_formats = {}, .arrays = {}, .maps = {},
                                  .signatures = {&signature, 1}, .method_tables = {}, .host_types = {HOST_TYPES, PYCO_SCRIPT_COUNT_OF(HOST_TYPES)}, .host_constants = {},
                                  .host_functions = {&called, 1}, .host_traps = {}};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, &relay, 1, true, &program, &memory));
    bytecode::set_host_function(&program, 0, _gives_the_most, &most);
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, _make_context(context, &machine, false));
    const uint32_t LEFT[] = {UINT32_MAX, 0, 63, 64, 254, 255, 256, 300, 509};
    for (uint32_t left : LEFT)
    {
        most.left = left;
        memset(most.areas, 0, sizeof(most.areas));
        vm::ran_t ran = vm::run(&machine, &program, 0, {most.arguments, MOST}, most.given);
        bool held = left == UINT32_MAX ? ran == vm::ran_t::returned : ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::host_breach && machine.breach == vm::breach_t::missing_result && machine.breach_value == left;
        for (uint32_t index = 0; index < MOST && left == UINT32_MAX; index++)
        {
            held = held && most.given[index] == UINT64_MAX && most.areas[index] == 0x0102;
        }
        if (!held)
        {
            printf("the most results, %u left out: ran %u, trap %u, breach %u of %u\n", left, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), static_cast<uint32_t>(machine.breach), machine.breach_value);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

// ---- what a host makes ----------------------------------------------------------------------------------------------

static bytecode::string_header_t *_string_at(uint64_t word)
{
    return reinterpret_cast<bytecode::string_header_t *>(static_cast<uintptr_t>(word));
}

static bytecode::array_header_t *_array_at(uint64_t word)
{
    return reinterpret_cast<bytecode::array_header_t *>(static_cast<uintptr_t>(word));
}

static const bytecode::map_header_t *_map_at(uint64_t word)
{
    return reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(word));
}

static bool _is_text(uint64_t word, const char *text)
{
    uint32_t length = static_cast<uint32_t>(strlen(text));
    return length == 0 ? word == 0 : word != 0 && _string_at(word)->length == length && memcmp(_string_at(word) + 1, text, length) == 0;
}

// A maker refused, by the allocator or for its bytes: the function ends the entry with its own trap.
static bool _or_lost(host_call_t *call, bool made)
{
    if (!made)
    {
        call->raised = 1;
    }
    return made;
}

static bool _text(host_call_t *call, const char *text, uint64_t *word)
{
    return _or_lost(call, vm::make_string(call->context, text, strlen(text), word));
}

// () string
static void _gives_a_string(host_call_t *call, void *)
{
    uint64_t made = 0;
    uint64_t dropped = 0;
    if (_text(call, "never returned", &dropped) && _text(call, "héllo", &made))
    {
        _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
    }
}

// () (string, string), one string twice
static void _gives_one_string_twice(host_call_t *call, void *)
{
    uint64_t made = 0;
    if (_text(call, "shared", &made))
    {
        _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
        _give_record(call, 1, reinterpret_cast<const uint8_t *>(&made));
        _give_record(call, 1, reinterpret_cast<const uint8_t *>(&made)); // written over itself
    }
}

// (string) string, the one it was given
static void _gives_its_argument(host_call_t *call, void *)
{
    _give_record(call, 0, reinterpret_cast<const uint8_t *>(vm::arguments_of(call)[0]));
}

// () []level
static void _gives_levels(host_call_t *call, void *)
{
    const uint8_t levels[] = {5, 9, 1, 9, 2, 9}; // every second one, `stride` apart
    uint64_t made = 0;
    if (_or_lost(call, vm::make_array(call->context, call->context->program, LEVELS, levels, 3, 2, &made)))
    {
        _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
    }
}

// () []string, each of its own and one twice
static void _gives_strings(host_call_t *call, void *)
{
    uint64_t words[3] = {};
    uint64_t made = 0;
    if (_text(call, "one", &words[0]) && _text(call, "two", &words[1]))
    {
        words[2] = words[0];
        if (_or_lost(call, vm::make_array(call->context, call->context->program, STRINGS, reinterpret_cast<const uint8_t *>(words), 3, sizeof(uint64_t), &made)))
        {
            _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
        }
    }
}

// () [string: level], ten keys, one of them twice
static void _gives_a_map(host_call_t *call, void *)
{
    uint64_t made = 0;
    for (uint32_t index = 0; index < 11; index++)
    {
        char name[8] = {};
        snprintf(name, sizeof(name), "k%u", index % 10);
        uint64_t key = 0;
        const uint8_t level = index == 10 ? 5 : 1;
        if (!_text(call, name, &key) || !_or_lost(call, vm::insert_entry(call->context, call->context->program, BY_NAME, reinterpret_cast<const uint8_t *>(&key), &level, &made)))
        {
            return;
        }
    }
    _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
}

// ([string: level]) [string: level], its argument with a key more, the argument as it was
static void _gives_a_longer_map(host_call_t *call, void *)
{
    uint64_t made = 0;
    memcpy(&made, reinterpret_cast<const void *>(vm::arguments_of(call)[0]), sizeof(made));
    const uint64_t given = made;
    const uint32_t length = given == 0 ? 0 : _map_at(given)->length;
    uint64_t key = 0;
    const uint8_t two = 2;
    if (_text(call, "more", &key) && _or_lost(call, vm::insert_entry(call->context, call->context->program, BY_NAME, reinterpret_cast<const uint8_t *>(&key), &two, &made)) && _or_lost(call, given != made && (given == 0 || _map_at(given)->length == length)))
    {
        _give_record(call, 0, reinterpret_cast<const uint8_t *>(&made));
    }
}

// (&mutable named), its name written over
static void _renames(host_call_t *call, void *)
{
    uint8_t *named = reinterpret_cast<uint8_t *>(vm::arguments_of(call)[0]);
    uint64_t made = 0;
    if (_text(call, "renamed", &made))
    {
        PYCO_SCRIPT_UNUSED(vm::store_value(call->context, STRING, named, reinterpret_cast<const uint8_t *>(&made)));
        const uint8_t none[] = {4, 0};
        PYCO_SCRIPT_UNUSED(vm::store_value(call->context, MAYBE, named + 9, none));
    }
}

// (&mutable []level), its first element written
static void _changes_an_element(host_call_t *call, void *)
{
    uint8_t *elements = nullptr;
    if (_or_lost(call, vm::own_elements(call->context, LEVELS, reinterpret_cast<uint8_t *>(vm::arguments_of(call)[0]), &elements) && elements != nullptr))
    {
        elements[0] = 2;
    }
}

// () (string or level), the string
static void _gives_a_string_or(host_call_t *call, void *)
{
    alignas(8) uint8_t value[16] = {};
    uint64_t made = 0;
    if (_text(call, "either", &made))
    {
        memcpy(value + 8, &made, sizeof(made));
        _give_record(call, 0, value);
    }
}

namespace
{
    struct maker_t
    {
        shape_t shape;
        void (*called)(host_call_t *call, void *function_data);
    };

#define MAKER(NAME, TAKEN, FIRST, MODE, GIVEN, FORM, SECOND) {.name = NAME, .parameter_count = TAKEN, .parameters = {FIRST}, .modes = {MODE}, .result_count = GIVEN, .results = {FORM, SECOND}, .trap_count = 1, .effect = bytecode::host_effect_t::writes}
    // Their names rise. The ones that take a value are given what the one named beside them made.
    const maker_t MAKERS[] = {
        {MAKER("a_string", 0, 0, passing_t::value, 1, STRING, 0), _gives_a_string},
        {MAKER("b_twice", 0, 0, passing_t::value, 2, STRING, STRING), _gives_one_string_twice},
        {MAKER("c_same", 1, STRING, passing_t::value, 1, STRING, 0), _gives_its_argument},
        {MAKER("d_levels", 0, 0, passing_t::value, 1, LEVELS, 0), _gives_levels},
        {MAKER("e_strings", 0, 0, passing_t::value, 1, STRINGS, 0), _gives_strings},
        {MAKER("f_map", 0, 0, passing_t::value, 1, BY_NAME, 0), _gives_a_map},
        {MAKER("g_longer", 1, BY_NAME, passing_t::reference, 1, BY_NAME, 0), _gives_a_longer_map},
        {MAKER("h_rename", 1, NAMED, passing_t::mutable_reference, 0, 0, 0), _renames},
        {MAKER("i_element", 1, LEVELS, passing_t::mutable_reference, 0, 0, 0), _changes_an_element},
        {MAKER("j_either", 0, 0, passing_t::value, 1, STRING_OR, 0), _gives_a_string_or},
    };
#undef MAKER
    enum maker_index_t : uint32_t
    {
        A_STRING = 0,
        TWICE,
        SAME,
        SOME_LEVELS,
        SOME_STRINGS,
        A_MAP,
        LONGER,
        RENAME,
        ELEMENT,
        EITHER,
    };
} // namespace

static bool _make_makers(test::context_t *context, relays_t *relays)
{
    shape_t shapes[PYCO_SCRIPT_COUNT_OF(MAKERS)] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MAKERS); index++)
    {
        shapes[index] = MAKERS[index].shape;
    }
    bool made = _make_relays(context, relays, shapes, PYCO_SCRIPT_COUNT_OF(MAKERS), _gives_a_string, nullptr);
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MAKERS) && made; index++)
    {
        bytecode::set_host_function(&relays->program, index, MAKERS[index].called, nullptr);
    }
    return made;
}

// One entry of a maker's relay, its values' addresses its arguments.
static vm::ran_t _makes(vm::context_t *machine, const relays_t *relays, uint32_t maker, const allocator_t *values, void *first, void *second = nullptr)
{
    const uint64_t arguments[] = {reinterpret_cast<uintptr_t>(first), reinterpret_cast<uintptr_t>(second)};
    uint64_t results[1] = {};
    return vm::run(machine, &relays->program, maker, {arguments, second == nullptr ? 1u : 2u}, results, values);
}

static void _release(const vm::context_t *machine, uint32_t form, void *area)
{
    vm::release_area(machine, FORMS[form].operand, static_cast<uint8_t *>(area));
}

void what_a_host_makes_lasts_as_long_as_its_call(test::context_t *context)
{
    // What it returns or stores is held once for each place it stands in, what it made and left is given back at the
    // call's end, and what it was given is as it was (02's second draft): counted by the run's allocator, which holds
    // nothing once the areas are released.
    static relays_t relays;
    PYCO_SCRIPT_REQUIRE(context, _make_makers(context, &relays));
    for (uint32_t moving = 0; moving < 2; moving++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        const allocator_t *values = core::allocator_of(&tracking);
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, _make_context(context, &machine, moving == 1));
        const vm::ran_t returned = vm::ran_t::returned;

        uint64_t text = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, A_STRING, values, &text) == returned && _is_text(text, "héllo") && _string_at(text)->count == 1 && core::live_count(&tracking) == 1);
        uint64_t same = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, SAME, values, &text, &same) == returned && same == text && _string_at(text)->count == 2 && core::live_count(&tracking) == 1);
        // A result over what its place held: the old value released, once.
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, A_STRING, values, &same) == returned && same != text && _string_at(text)->count == 1 && core::live_count(&tracking) == 2);
        _release(&machine, STRING, &same);
        _release(&machine, STRING, &text);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0);

        uint64_t twice[2] = {};
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, TWICE, values, &twice[0], &twice[1]) == returned && twice[0] == twice[1] && _is_text(twice[0], "shared") && _string_at(twice[0])->count == 2);
        _release(&machine, STRING, &twice[0]);
        _release(&machine, STRING, &twice[1]);

        uint64_t levels = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, SOME_LEVELS, values, &levels) == returned && levels != 0 && _array_at(levels)->count == 1 && _array_at(levels)->length == 3 && memcmp(_array_at(levels)->elements, "\5\1\2", 3) == 0);
        // An element changed through a place whose array another holds: that one's copied first.
        uint64_t held = levels;
        _array_at(levels)->count = 2;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, ELEMENT, values, &held) == returned && held != levels && _array_at(held)->elements[0] == 2 && _array_at(levels)->elements[0] == 5 && _array_at(levels)->count == 1);
        uint64_t own = held;
        // Beside its count, the mark of what a reference was made into (plans/008-speed 02 AQ816).
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, ELEMENT, values, &held) == returned && held == own && _array_at(held)->count == (1u << 31 | 1));
        _release(&machine, LEVELS, &held);
        _release(&machine, LEVELS, &levels);

        uint64_t strings = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, SOME_STRINGS, values, &strings) == returned && _array_at(strings)->length == 3);
        const uint64_t *words = strings == 0 ? nullptr : reinterpret_cast<const uint64_t *>(_array_at(strings)->elements);
        PYCO_SCRIPT_CHECK(context, words != nullptr && _is_text(words[0], "one") && _is_text(words[1], "two") && words[2] == words[0] && _string_at(words[0])->count == 2 && _string_at(words[1])->count == 1);
        _release(&machine, STRINGS, &strings);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0);

        uint64_t map = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, A_MAP, values, &map) == returned);
        uint64_t longer = 0;
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, LONGER, values, &map, &longer) == returned && longer != map);
        // A map that an outer call made and lends to an inner one stays the outer's, as it was (AQ707): here the
        // outer's part of the list is what is made between entries, which goes once the entry it was made for ends.
        uint64_t outer = 0;
        uint64_t mine = 0;
        uint64_t inner = 0;
        const uint8_t one = 1;
        PYCO_SCRIPT_CHECK(context, vm::make_string(&machine, "mine", 4, &mine) && vm::insert_entry(&machine, machine.program, BY_NAME, reinterpret_cast<const uint8_t *>(&mine), &one, &outer) && machine.made_count == 2);
        // The entry's values are the context's allocator's too: one that shares a key with what it was lent outlives
        // it.
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, LONGER, nullptr, &outer, &inner) == returned && inner != outer && machine.made_count == 0 && _map_at(inner)->length == 2);
        _release(&machine, BY_NAME, &inner);
        machine.run_allocator = values; // whose what is left is
        // Each map read in the order its keys were inserted, `k0` first and written last.
        for (uint32_t which = 0; which < 2; which++)
        {
            uint64_t position = 0;
            const uint8_t *key = nullptr;
            const uint8_t *value = nullptr;
            uint32_t count = 0;
            bool right = true;
            for (; vm::next_entry(which == 0 ? map : longer, &position, &key, &value); count++)
            {
                char name[8] = {};
                snprintf(name, sizeof(name), "k%u", count);
                uint64_t word = 0;
                memcpy(&word, key, sizeof(word));
                right = right && _is_text(word, count == 10 ? "more" : name) && *value == (count == 0 ? 5 : count == 10 ? 2 : 1);
            }
            PYCO_SCRIPT_CHECK(context, right && count == 10 + which);
        }
        _release(&machine, BY_NAME, &map);
        _release(&machine, BY_NAME, &longer);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0);

        alignas(16) uint8_t named[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 5, 1};
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, A_STRING, values, named) == returned && _makes(&machine, &relays, RENAME, values, named) == returned);
        uint64_t name = 0;
        memcpy(&name, named, sizeof(name));
        PYCO_SCRIPT_CHECK(context, _is_text(name, "renamed") && _string_at(name)->count == 1 && core::live_count(&tracking) == 1 && named[8] == 1 && named[9] == 0 && named[10] == 0);
        _release(&machine, NAMED, named);

        alignas(16) uint8_t either[16] = {};
        PYCO_SCRIPT_CHECK(context, _makes(&machine, &relays, EITHER, values, either) == returned);
        memcpy(&name, either + 8, sizeof(name));
        PYCO_SCRIPT_CHECK(context, either[0] == 0 && _is_text(name, "either") && _string_at(name)->count == 1);
        _release(&machine, STRING_OR, either);

        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0 && machine.made_count == 0);
        core::destroy(&tracking);
        vm::destroy(&machine);
    }
    bytecode::destroy(&relays.program);
}

// ---- what a call costs ----

// () ([string: level], [string: level]), an entry put into each in turns, its key made just before it.
static void _fills_two_maps(host_call_t *call, void *function_data)
{
    uint32_t count = *static_cast<const uint32_t *>(function_data);
    uint64_t maps[2] = {};
    const uint8_t level = 1;
    bool kept = true;
    for (uint32_t index = 0; index < count && kept; index++)
    {
        char text[16];
        uint64_t key = 0;
        int length = snprintf(text, sizeof(text), "%u", index);
        kept = vm::make_string(call->context, text, static_cast<uint64_t>(length), &key) && vm::insert_entry(call->context, call->context->program, BY_NAME, reinterpret_cast<const uint8_t *>(&key), &level, &maps[index % 2]);
    }
    if (_or_lost(call, kept))
    {
        _give_record(call, 0, reinterpret_cast<const uint8_t *>(&maps[0]));
        _give_record(call, 1, reinterpret_cast<const uint8_t *>(&maps[1]));
    }
}

static bool _measure_filled_maps(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    relays_t *relays = static_cast<relays_t *>(user_data);
    bytecode::set_host_function(&relays->program, 0, _fills_two_maps, &count);
    vm::context_t machine = {};
    if (!_make_context(context, &machine, false))
    {
        return false;
    }
    uint64_t maps[2] = {};
    clock_t started = clock();
    bool kept = _makes(&machine, relays, 0, nullptr, &maps[0], &maps[1]) == vm::ran_t::returned && maps[0] != 0 && maps[1] != 0;
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    kept = kept && _map_at(maps[0])->length == (count + 1) / 2 && _map_at(maps[1])->length == count / 2;
    _release(&machine, BY_NAME, &maps[0]);
    _release(&machine, BY_NAME, &maps[1]);
    vm::destroy(&machine);
    return kept;
}

static void _leaves_it(host_call_t *, void *)
{
}

// A call that is lent `count` values of an enum of `count` cases, none at its value's place, and writes none.
static bool _measure_lent_cases(test::context_t *context, void *, uint32_t count, double *seconds)
{
    core::array_t<bytecode::text_child_input_t> cases = {.allocator = context->allocator};
    core::array_t<int32_t> lent = {.allocator = context->allocator};
    bool kept = core::resize(&cases, count) && core::resize(&lent, count);
    for (uint32_t index = 0; index < count && kept; index++)
    {
        cases.data[index] = {core::text("c"), 0, 1000 + 2 * uint64_t{count - index}}; // falling, so ordered by the load
        lent.data[index] = static_cast<int32_t>(1000 + 2 * (1 + index));
    }
    const uint32_t element[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t span = {{element, 1}, bytecode::record_kind_t::span};
    const bytecode::text_child_input_t of_enum[] = {{{}, 0, 0}};
    const hand_text_form_t forms[] = {{text_kind_t::enumeration, core::text("test.many"), static_cast<uint32_t>(type_t::int32), {cases.data, count}}, {text_kind_t::span, core::text("span[test.many]"), 0, {of_enum, 1}}};
    const type_t taken[] = {type_t::address};
    const passing_t modes[] = {passing_t::mutable_reference};
    const bytecode::slot_t slots[] = {{.kind = slot_kind_t::parameter, .record = 0, .place = 0}};
    const uint32_t listed[] = {0};
    const uint32_t passed[] = {1};
    const instruction_t code[] = {{.opcode = opcode_t::host_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}, {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t relay = {.name = "relay", .parameters = {taken, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                   .code = {code, 2}, .name_range = {}, .modes = {modes, 1}, .slots = {slots, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0};
    const bytecode::signature_t signature = {.parameters = {taken, 1}, .modes = {modes, 1}, .results = {}, .write_back_count = 0, .slots = {slots, 1}};
    const bytecode::host_function_t called = {.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("lent"), .signature = 0, .effect = bytecode::host_effect_t::writes, .forms = {passed, 1}, .traps = {}};
    const hand_memory_t memory = {.records = {&span, 1}, .constants = {}, .strings = {}, .text_forms = {forms, 2}, .text_formats = {}, .arrays = {}, .maps = {},
                                  .signatures = {&signature, 1}, .method_tables = {}, .host_types = {listed, 1}, .host_constants = {}, .host_functions = {&called, 1}, .host_traps = {}};
    bytecode::verified_program_t program = {};
    vm::context_t machine = {};
    kept = kept && verify_hand(context->allocator, &relay, 1, false, &program, &memory);
    bool made = kept && _make_context(context, &machine, false);
    if (made)
    {
        bytecode::set_host_function(&program, 0, _leaves_it, nullptr);
        bytecode::span_slot_t slot = {.address = reinterpret_cast<uint8_t *>(lent.data), .length = count, .size = sizeof(int32_t)};
        const uint64_t argument[] = {reinterpret_cast<uintptr_t>(&slot)};
        uint64_t results[1] = {};
        clock_t started = clock();
        kept = vm::run(&machine, &program, 0, {argument, 1}, results) == vm::ran_t::returned;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        vm::destroy(&machine);
    }
    if (program._program.block != nullptr)
    {
        bytecode::destroy(&program);
    }
    core::destroy(&lent);
    core::destroy(&cases);
    return made && kept;
}

void a_hosts_call_grows_with_what_crosses_it(test::context_t *context)
{
    // AQ705: a map filled by a host, each key a string made just before its insertion and two maps filled in turns, so
    // the last thing the call made is never the map. AQ706: a span lent for writing of an enum whose cases don't count
    // from 0, as many as the span has elements, each looked for in the walk after the call. Each linear in its items.
    static relays_t relays;
    const shape_t filled = {.name = "filled", .parameter_count = 0, .parameters = {}, .modes = {}, .result_count = 2, .results = {BY_NAME, BY_NAME}, .trap_count = 1, .effect = bytecode::host_effect_t::reads};
    PYCO_SCRIPT_REQUIRE(context, _make_relays(context, &relays, &filled, 1, _fills_two_maps, nullptr));
    const char *const maps[1] = {"two maps filled in turns by a host"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, maps, 1, _measure_filled_maps, &relays, 200000));
    bytecode::destroy(&relays.program);
    const char *const cases[1] = {"a span of an enum's values lent to a host"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, cases, 1, _measure_lent_cases, nullptr, 64000));
}

void a_refusal_inside_a_hosts_call_ends_clean(test::context_t *context)
{
    // Each allocation of each maker's call refused in turn, the run's and then the context's: the maker says so, the
    // function raises its trap, and nothing is held once the areas are released.
    static relays_t relays;
    PYCO_SCRIPT_REQUIRE(context, _make_makers(context, &relays));
    uint32_t refused = 0;
    for (uint32_t maker = 0; maker < PYCO_SCRIPT_COUNT_OF(MAKERS); maker++)
    {
        for (uint32_t whose = 0; whose < 2; whose++) // the values' allocator, then the context's
        {
            bool whole = false;
            for (uint64_t at = 1; at < 1000 && !whole; at++)
            {
                core::tracking_allocator_t run = {.parent = context->allocator};
                core::tracking_allocator_t own = {.parent = context->allocator};
                const allocator_t *values = core::allocator_of(&run);
                vm::context_t machine = {};
                PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&own), .recursion_limit = 8, .step_budget = 100, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = false}, &machine));
                // What the relays that take a value are given, made first.
                alignas(16) uint8_t given[16] = {};
                alignas(16) uint8_t results[2][16] = {};
                bool takes = MAKERS[maker].shape.parameter_count > 0;
                uint32_t form = MAKERS[maker].shape.parameters[0];
                given[8] = maker == RENAME ? 1 : 0;
                uint32_t before = maker == SAME || maker == RENAME ? static_cast<uint32_t>(A_STRING) : maker == LONGER ? static_cast<uint32_t>(A_MAP) : static_cast<uint32_t>(SOME_LEVELS);
                PYCO_SCRIPT_CHECK(context, !takes || _makes(&machine, &relays, before, values, given) == vm::ran_t::returned);
                if (maker == ELEMENT)
                {
                    uint64_t word = 0;
                    memcpy(&word, given, sizeof(word));
                    _array_at(word)->count++; // so its elements are copied, which allocates
                }
                core::tracking_allocator_t *refusing = whose == 0 ? &run : &own;
                refusing->fail_at = core::allocation_count(refusing) + at;
                void *first = takes ? static_cast<void *>(given) : results[0];
                bool second = takes ? MAKERS[maker].shape.result_count == 1 : MAKERS[maker].shape.result_count == 2;
                vm::ran_t ran = _makes(&machine, &relays, maker, values, first, second ? static_cast<void *>(results[1]) : nullptr);
                whole = refusing->fail_at > core::allocation_count(refusing);
                bool right = whole ? ran == vm::ran_t::returned : ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::host_trap && machine.host_trap == 0;
                refused += whole ? 0 : 1;
                refusing->fail_at = 0;
                if (maker == ELEMENT)
                {
                    // The other holder's count, lowered: by the copy already where one was made.
                    uint64_t word = 0;
                    memcpy(&word, given, sizeof(word));
                    if (!whole)
                    {
                        _array_at(word)->count--;
                    }
                }
                if (takes)
                {
                    _release(&machine, form, given);
                }
                for (uint32_t index = 0; index < MAKERS[maker].shape.result_count; index++)
                {
                    _release(&machine, MAKERS[maker].shape.results[index], takes ? results[1] : results[index]);
                }
                uint64_t left = maker == ELEMENT && whole ? 1 : 0; // the other holder's own array
                right = right && core::live_count(&run) == left && core::error_count(&run) == 0 && machine.made_count == 0;
                if (!right)
                {
                    printf("%s, allocation %llu of the %s: ran %u, trap %u, %llu live\n", MAKERS[maker].shape.name, static_cast<unsigned long long>(at), whose == 0 ? "run's" : "context's", static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap),
                           static_cast<unsigned long long>(core::live_count(&run)));
                }
                PYCO_SCRIPT_CHECK(context, right);
                vm::destroy(&machine);
                PYCO_SCRIPT_CHECK(context, core::live_count(&own) == 0 && core::error_count(&own) == 0);
                core::destroy(&run);
                core::destroy(&own);
            }
            PYCO_SCRIPT_CHECK(context, whole);
        }
    }
    printf("a host's makers: %u allocations refused\n", refused);
    PYCO_SCRIPT_CHECK(context, refused > 30);
    bytecode::destroy(&relays.program);
}

// ---- a context that runs an entry (B5) ------------------------------------------------------------------------------

namespace
{
    struct asking_t
    {
        const relays_t *relays;
        bool interrupts;
        uint32_t recursion_limit;
        uint64_t step_budget;
    };
} // namespace

static void _asks(host_call_t *call, void *function_data)
{
    asking_t *asking = static_cast<asking_t *>(function_data);
    vm::set_limits(call->context, 3, 7);
    asking->recursion_limit = call->context->recursion_limit;
    asking->step_budget = call->context->step_budget;
    if (asking->interrupts)
    {
        vm::interrupt(call->context);
    }
}

void a_running_context_answers_its_host(test::context_t *context)
{
    // The limits asked for inside a call are the next entry's, both; an interrupt sent there stops what the context
    // runs next, here the next entry, which consumes it.
    static relays_t relays;
    asking_t asking = {.relays = &relays, .interrupts = false, .recursion_limit = 0, .step_budget = 0};
    const shape_t ASK[] = {{.name = "ask", .parameter_count = 0, .parameters = {}, .modes = {}, .result_count = 0, .results = {}, .trap_count = 0, .effect = bytecode::host_effect_t::writes}};
    PYCO_SCRIPT_REQUIRE(context, _make_relays(context, &relays, ASK, 1, _asks, &asking));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, _make_context(context, &machine, false));
    uint64_t results[1] = {};
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &relays.program, 0, {}, results) == vm::ran_t::returned && asking.recursion_limit == 8 && asking.step_budget == 100);
    PYCO_SCRIPT_CHECK(context, machine.recursion_limit == 3 && machine.step_budget == 7 && !machine.limits_waiting);
    asking.interrupts = true;
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &relays.program, 0, {}, results) == vm::ran_t::returned && asking.recursion_limit == 3 && asking.step_budget == 7);
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &relays.program, 0, {}, results) == vm::ran_t::trapped && machine.trap == bytecode::trap_t::budget_exhausted && machine.trap_at_entry && machine.entry == nullptr);
    asking.interrupts = false;
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &relays.program, 0, {}, results) == vm::ran_t::returned);
    vm::destroy(&machine);
    bytecode::destroy(&relays.program);
}

// ---- the evaluator's calls (B9) -------------------------------------------------------------------------------------

// Whether the evaluator, calling the host through a bridge of its own, ends `function`'s entry as the VM does, its
// struct arguments zero.
static bool _evaluates_alike(test::context_t *context, const relays_t *relays, uint32_t function, core::view_t<const uint64_t> arguments, const char *name)
{
    differential::host_bridge_t bridge = {};
    if (!differential::make_bridge(context->allocator, &relays->program, &bridge))
    {
        return false;
    }
    const evaluator::limits_t limits = {.recursion_limit = 8, .step_budget = 100, .unpaid = nullptr, .unpaid_limit = 0, .host = &bridge.caller};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&relays->program), function, arguments, limits, &outcome, evaluator::mode_t::checking);
    bool alike = ran == evaluator::ran_t::ran && bridge.calls == 1 && differential::vm_alike(context->allocator, &relays->program, function, arguments, limits, &outcome, 0, &difference) == differential::compared_t::alike;
    if (!alike)
    {
        printf("%s, function %u: the evaluator ran %u, broken %u, trap %u, %u calls; %.*s\n", name, function, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.broken), static_cast<uint32_t>(outcome.trap), bridge.calls,
               static_cast<int>(difference.bytes.count), difference.bytes.data);
    }
    core::destroy(&difference.bytes);
    evaluator::destroy(&outcome);
    differential::destroy(&bridge);
    return alike;
}

void the_evaluator_calls_a_host_as_the_vm_does(test::context_t *context)
{
    // Every value given and lent, by the evaluator's own representation and back, a wrong one's breach among them; then
    // what the makers make, their strings, arrays and maps read out alike.
    static relays_t relays;
    static shape_t shapes[SHAPES_MAXIMUM];
    static char names[SHAPES_MAXIMUM][8];
    // By `&mutable`, as a result, and by value and as a result; a struct argument is zero, so a type whose zero a
    // script can't hold is a result alone.
    const uint32_t passed[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, LEVEL, OBJECT, MAYBE, FLAGS, SPOT, INT_OR, VEC3};
    uint32_t count = 0;
    for (uint32_t form : passed)
    {
        for (uint32_t way = 0; way < 3; way++, count++)
        {
            snprintf(names[count], sizeof(names[count]), "f%03u", count);
            shapes[count] = {.name = names[count], .parameter_count = way == 1 ? 0u : 1u, .parameters = {form}, .modes = {way == 0 ? passing_t::mutable_reference : passing_t::value}, .result_count = way >= 1 ? 1u : 0u, .results = {form},
                             .trap_count = 0, .effect = bytecode::host_effect_t::writes};
        }
    }
    play_t play = {};
    PYCO_SCRIPT_REQUIRE(context, _make_relays(context, &relays, shapes, count, _play, &play));
    const sample_t zero = {0, true, 0, {}, false, {}};
    uint32_t alike = 0;
    for (const sample_t &sample : SAMPLES)
    {
        uint32_t at = 0;
        while (passed[at] != sample.form)
        {
            at++;
        }
        uint32_t size = _size_of(sample.form);
        for (uint32_t way = 0; way < 3; way++)
        {
            if (sample.form == SPOT && way != 1)
            {
                continue;
            }
            // A scalar argument is the form's first value, which its type holds.
            const sample_t *first = &sample;
            while (first > SAMPLES && (first - 1)->form == sample.form)
            {
                first--;
            }
            play = {.given = size == 0 ? first : &zero, .gives = &sample, .size = size, .calls = 0, .wrong = 0};
            uint64_t arguments[2] = {size == 0 && way != 1 ? first->bits : 0, 0};
            uint32_t given = (way == 1 ? 0u : 1u) + (way >= 1 && size != 0 ? 1u : 0u);
            bool same = _evaluates_alike(context, &relays, 3 * at + way, {arguments, given}, "a value");
            PYCO_SCRIPT_CHECK(context, same && play.wrong == 0);
            alike += same ? 1 : 0;
        }
    }
    bytecode::destroy(&relays.program);
    PYCO_SCRIPT_REQUIRE(context, _make_makers(context, &relays));
    for (uint32_t maker = 0; maker < PYCO_SCRIPT_COUNT_OF(MAKERS); maker++)
    {
        if (maker == RENAME)
        {
            continue; // `named`'s zero holds no level
        }
        const shape_t &shape = MAKERS[maker].shape;
        const uint64_t arguments[3] = {};
        bool same = _evaluates_alike(context, &relays, maker, {arguments, shape.parameter_count + shape.result_count}, shape.name);
        PYCO_SCRIPT_CHECK(context, same);
        alike += same ? 1 : 0;
    }
    printf("a host's calls: %u alike on the evaluator and the VM\n", alike);
    bytecode::destroy(&relays.program);
}

void a_host_that_answers_anything_is_met_alike(test::context_t *context)
{
    // The bytecode suite's program that calls a host (programs.cpp), its host's answers drawn from each run's seed:
    // right ones; then a wrong value one time in sixteen and a call broken otherwise one in eight. The evaluator and
    // the VM end alike, and every end is met.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, HOST_CALL_FUNCTIONS, 1, true, &program, &HOST_CALL_MEMORY));
    test::random_t random = {.state = test::seed(context)};
    uint32_t ended[3] = {}; // returned, a trap of the host's, a breach
    uint32_t kinds = 0;     // the breaches met, a bit each
    bool alike = true;
    constexpr uint32_t RUNS = 3000;
    for (uint32_t run = 0; run < RUNS && alike; run++)
    {
        const differential::drawn_host_t host = {.seed = test::next(&random), .wrong_values = run % 2 == 0 ? 0u : 16u, .broken_calls = run % 2 == 0 ? 0u : 32u};
        differential::give_drawn_host(&program, &host);
        differential::host_bridge_t bridge = {};
        PYCO_SCRIPT_REQUIRE(context, differential::make_bridge(context->allocator, &program, &bridge));
        const evaluator::limits_t limits = {.recursion_limit = 8, .step_budget = 100, .unpaid = nullptr, .unpaid_limit = 0, .host = &bridge.caller};
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::trusting);
        alike = ran == evaluator::ran_t::ran && differential::vm_alike(context->allocator, &program, 0, {}, limits, &outcome, 0, &difference) == differential::compared_t::alike;
        bool named = outcome.trap == bytecode::trap_t::none || outcome.trap == bytecode::trap_t::host_trap || outcome.trap == bytecode::trap_t::host_breach || outcome.trap == bytecode::trap_t::out_of_memory;
        alike = alike && named && (run % 2 == 1 || outcome.trap == bytecode::trap_t::none);
        ended[outcome.trap == bytecode::trap_t::none ? 0 : outcome.trap == bytecode::trap_t::host_breach ? 2 : 1]++;
        kinds |= outcome.trap == bytecode::trap_t::host_breach ? 1u << static_cast<uint32_t>(bridge.breach) : 0u;
        if (!alike)
        {
            printf("run %u, host seed %llu: the evaluator ran %u, broken %u, trap %u; %.*s\n", run, static_cast<unsigned long long>(host.seed), static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.broken),
                   static_cast<uint32_t>(outcome.trap), static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        core::destroy(&difference.bytes);
        evaluator::destroy(&outcome);
        differential::destroy(&bridge);
    }
    PYCO_SCRIPT_CHECK(context, alike);
    const uint32_t every = 1u << static_cast<uint32_t>(vm::breach_t::result) | 1u << static_cast<uint32_t>(vm::breach_t::missing_result) | 1u << static_cast<uint32_t>(vm::breach_t::wrong_result) | 1u << static_cast<uint32_t>(vm::breach_t::wrong_value) |
                           1u << static_cast<uint32_t>(vm::breach_t::unnamed_trap) | 1u << static_cast<uint32_t>(vm::breach_t::entry) | 1u << static_cast<uint32_t>(vm::breach_t::destroyed_context);
    printf("a drawn host: %u returned, %u trapped, %u broke a promise, of kinds 0x%x\n", ended[0], ended[1], ended[2], kinds);
    PYCO_SCRIPT_CHECK(context, ended[0] >= RUNS / 2 && ended[1] > 0 && (kinds & every) == every);
    bytecode::destroy(&program);
}
