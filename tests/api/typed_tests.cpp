// tests/api/typed_tests.cpp - a host's functions by C++'s own types (plans/007-boundary 02, U1, N6, N7): what each type
// says to a script, each value's way through a call, what a function writes and then raises, and the arrays and maps it
// makes by their C++ types alone.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    enum class level_t : uint8_t
    {
        low = 1,
        high = 4,
    };

    enum class sign_t : int8_t
    {
        minus = -1,
        plus = 1,
    };

    struct thing_t
    {
        uint64_t bits;
    };

    struct spot_t
    {
        float32_t x;
        int32_t count;
    };

    struct pack_t
    {
        string_t name;
        array_t<int32_t> items;
        map_t<string_t, int32_t> ages;
    };

    // The host's own vector, and an array of three, which C++ gives and takes by value inside a struct alone.
    struct own_vector_t
    {
        float32_t x, y, z;
    };

    struct three_t
    {
        int32_t at[3];
    };

    struct undeclared_t
    {
        int32_t number;
    };
} // namespace

template <> struct pyco_script::stands_for<own_vector_t>
{
    using type = vector3_t;
};

template <> struct pyco_script::stands_for<three_t>
{
    using type = int32_t[3];
};

static bool _has(text_t text, const char *part)
{
    uint32_t length = static_cast<uint32_t>(strlen(part));
    bool found = false;
    for (uint32_t at = 0; at + length <= text.length && !found; at++)
    {
        found = memcmp(text.data + at, part, length) == 0;
    }
    return found;
}

// ---- what a type says -----------------------------------------------------------------------------------------------

static void _nothing()
{
}

static int32_t _numbers(bool, int8_t, uint16_t, unsigned long long, float32_t, double, level_t) noexcept
{
    return 0;
}

static text_t _references(host_call_t *, const text_t &, const spot_t &, const thing_t &, const float32_t &, const int32_t (&)[3], const array_t<string_t> &)
{
    return {};
}

static values_t<thing_t, optional_t<level_t>, text_t, three_t> _written(level_t &, spot_t &, string_t &, int32_t (&)[3], pack_t &, thing_t &)
{
    return {};
}

static result_t<own_vector_t, level_t> _spans(span_t<const spot_t>, span_t<int32_t>, const span_t<const string_t> &, map_t<string_t, int32_t>, optional_t<own_vector_t>)
{
    return {};
}

static void _unknown(undeclared_t)
{
}

static void _filled(span_t<pack_t>)
{
}

static int32_t _whole(thing_t)
{
    return 0;
}

static void _set_real(thing_t, float32_t)
{
}

static host_t *_made(test::context_t *context, module_t *scene)
{
    host_t *host = create_host(context->allocator);
    *scene = add_module(host, "scene");
    bool taken = add_enum<level_t>(*scene, "level", {{"low", level_t::low}, {"high", level_t::high}}) && add_handle<thing_t>(*scene, "thing") && add_type(*scene, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)}) &&
                 add_type(*scene, "pack", {field("name", &pack_t::name), field("items", &pack_t::items), field("ages", &pack_t::ages)});
    PYCO_SCRIPT_CHECK(context, taken);
    return host;
}

void a_functions_type_is_its_signature(test::context_t *context)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    const host_trap_t traps[] = {add_trap(scene, "lost"), add_trap(scene, "refused")};
    bool taken = add_function(scene, "nothing", _nothing) && add_function(scene, "numbers", _numbers, {.effect = effect_t::pure, .traps = {.first = traps, .count = 2, .stride = 0}}) &&
                 add_function(scene, "references", _references, {.effect = effect_t::reads, .traps = {}}) && add_function(scene, "written", _written) && add_function(scene, "spans", _spans) &&
                 add_function(scene, "inline", +[](int32_t value) { return value; });
    PYCO_SCRIPT_CHECK(context, taken && is_valid(host));
    static const char *const SIGNATURES[] = {
        "function()",
        "function(bool, int8, uint16, uint64, float, float64, scene.level) int",
        "function(&string, &scene.spot, &scene.thing, &float, &[3]int, &[]string) string",
        "function(&mutable scene.level, &mutable scene.spot, &mutable string, &mutable [3]int, &mutable scene.pack, &mutable scene.thing) (scene.thing, ?scene.level, string, [3]int)",
        "function(&span[scene.spot], &mutable span[int], &span[string], [string: int], ?vec3) vec3 or scene.level",
        "function(int) int",
    };
    const host::declarations_t declared = host::declarations(&host->registry);
    PYCO_SCRIPT_CHECK(context, declared.functions.count == PYCO_SCRIPT_COUNT_OF(SIGNATURES) && declared.functions.data[1].trap_count == 2 && declared.functions.data[1].effect == bytecode::host_effect_t::pure);
    for (uint32_t index = 0; index < declared.functions.count; index++)
    {
        core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_CHECK(context, host::append_signature(&said, &declared, index));
        if (!core::equal(core::view(&said), core::text(SIGNATURES[index])))
        {
            printf("%.*s, not %s\n", static_cast<int>(said.bytes.count), said.bytes.data, SIGNATURES[index]);
            PYCO_SCRIPT_CHECK(context, false);
        }
        core::destroy(&said.bytes);
    }
    // What only the host knows is refused where it is offered, by its C++ name; and a list of traps with gaps, and
    // none.
    PYCO_SCRIPT_CHECK(context, !add_function(scene, "unknown", _unknown) && !add_method(scene, "numbers", _numbers) && !add_function(scene, "apart", _nothing, {.effect = effect_t::writes, .traps = {.first = traps, .count = 1, .stride = 64}}));
    // A setter of another C++ type than its getter's, a span whose elements only the host knows to hold a string, and
    // an array called what another type's name is in a script.
    const shared_type_t reals = {.text = "float", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    const shared_type_t misnamed = {.text = "[]int", .form = shared_form_t::array, .length = 0, .identity = nullptr, .element = &reals, .value = nullptr};
    PYCO_SCRIPT_CHECK(context, !add_property(scene, "whole", _whole, _set_real) && !add_function(scene, "filled", _filled) && type_of(host, &misnamed)._name == 0);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    static const char *const REASONS[] = {"undeclared_t` was never declared", "a method's first parameter", "scene.apart", "scene.thing.whole: its `set` takes the handle and a value of the type its `get` gives", "scene.filled: the parameter `0`: it holds a string, an array or a map, which no function writes where it stands", "`[]int` names another type in a script"};
    for (const char *reason : REASONS)
    {
        PYCO_SCRIPT_CHECK(context, _has(errors, reason));
    }
    destroy(host);
}

// ---- each value's way -----------------------------------------------------------------------------------------------

static host_trap_t _lost;

static values_t<int64_t, bool> _mixed(bool flag, int8_t small, const uint16_t &middle, double wide, level_t level, const own_vector_t &at, thing_t thing)
{
    return {.first = (flag ? 1 : 0) + int64_t{small} * 10 + int64_t{middle} * 1000 + static_cast<int64_t>(wide * 2.0) + static_cast<int64_t>(level) * 100000000 + static_cast<int64_t>(at.y) + static_cast<int64_t>(thing.bits), .second = !flag};
}

static thing_t _rewritten(level_t &level, spot_t &spot, float32_t &number, int32_t (&grid)[3], thing_t &thing, bool &flag)
{
    thing_t held = thing;
    level = level == level_t::low ? level_t::high : level_t::low;
    spot = {.x = spot.x + 1.0f, .count = spot.count * 2};
    number *= 3.0f;
    grid[1] = grid[0] + grid[2];
    thing = {.bits = 77};
    flag = !flag;
    return held;
}

static void _then_raises(host_call_t *call, spot_t &spot, int32_t &number, pack_t &pack, bool raises)
{
    spot.count = 99;
    number = 99;
    const int32_t items[] = {9, 9, 9};
    if (make_array(call, items, 3, &pack.items) && raises)
    {
        raise(call, _lost);
    }
}

static three_t _summed(span_t<const spot_t> spots, span_t<int32_t> numbers)
{
    three_t sums = {};
    for (uint32_t at = 0; at < spots.count; at++)
    {
        sums.at[0] += spots.first[at].count;
    }
    for (uint32_t at = 0; at < numbers.count; at++)
    {
        sums.at[1] += numbers.first[at];
        numbers.first[at] = -numbers.first[at];
    }
    sums.at[2] = static_cast<int32_t>(numbers.count);
    return sums;
}

static text_t _tail(text_t text)
{
    return text.length < 2 ? text_t{} : text_t{.data = text.data + 1, .length = text.length - 1};
}

static text_t _no_text()
{
    return {.data = "a\xFF", .length = 2};
}

// `T or E` of parts of every size beside each other: the first where `succeeds`.
static result_t<int64_t, level_t> _wide_or(bool succeeds)
{
    result_t<int64_t, level_t> given = {.tag = succeeds ? 0u : 1u, .held = 0};
    if (succeeds)
    {
        given.held = 9000000000;
    }
    else
    {
        given.failed = level_t::high;
    }
    return given;
}

static result_t<level_t, own_vector_t> _narrow_or(bool succeeds)
{
    result_t<level_t, own_vector_t> given = {.tag = succeeds ? 0u : 1u, .held = level_t::low};
    if (!succeeds)
    {
        given.failed = {.x = 1.0f, .y = 2.0f, .z = 3.0f};
    }
    return given;
}

static result_t<string_t, int8_t> _text_or(host_call_t *call, bool succeeds)
{
    result_t<string_t, int8_t> given = {.tag = succeeds ? 0u : 1u, .held = {}};
    if (!succeeds)
    {
        given.failed = -7;
    }
    else if (!make_text(call, {.data = "made", .length = 4}, &given.held))
    {
        raise_out_of_memory(call);
    }
    return given;
}

// A pack of its own parts, each made by its C++ type alone.
static pack_t _packed(host_call_t *call, int32_t count)
{
    pack_t pack = {};
    int32_t items[8] = {};
    string_t key = {};
    for (int32_t at = 0; at < count && at < 8; at++)
    {
        items[at] = at * at;
    }
    bool made = make_text(call, {.data = "a pack", .length = 6}, &pack.name) && make_array(call, items, static_cast<uint32_t>(count), &pack.items) && make_text(call, {.data = "ana", .length = 3}, &key) && insert_entry(call, &pack.ages, key, count);
    if (!made)
    {
        raise_out_of_memory(call);
    }
    return pack;
}

static int32_t _held_in(const pack_t &pack)
{
    int32_t sum = static_cast<int32_t>(text_of(pack.name).length) * 100;
    const span_t<const int32_t> items = elements_of(pack.items);
    for (uint32_t at = 0; at < items.count; at++)
    {
        sum += items.first[at];
    }
    return sum;
}

// An array of a type no function of this host names.
static int32_t _of_no_type(host_call_t *call)
{
    array_t<float64_t> made = {};
    const float64_t one = 1.0;
    return make_array(call, &one, 1, &made) ? 1 : 0;
}

static int32_t _doubled(thing_t thing)
{
    return static_cast<int32_t>(thing.bits) * 2;
}

static int32_t _seen(const thing_t &thing, const own_vector_t &at)
{
    return static_cast<int32_t>(thing.bits) + static_cast<int32_t>(at.z);
}

// Every narrow scalar through its bytes alone: copied, and given as copied.
static void _copied(host_call_t *call, void *)
{
    const uint32_t SIZES[] = {1, 1, 2, 1, 1, 8, 4};
    for (uint32_t at = 0; at < 7; at++)
    {
        unsigned char bytes[8] = {};
        if (copy_argument(call, at, bytes, SIZES[at]))
        {
            give_bytes(call, at, bytes, SIZES[at]);
        }
    }
}

// A `bool` of 2, given and written by its byte.
static void _given_two(host_call_t *call, void *)
{
    const unsigned char two = 2;
    give_bytes(call, 0, &two, 1);
}

static void _written_two(host_call_t *call, void *)
{
    const unsigned char two = 2;
    write_bytes(call, 0, &two, 1);
}

// The narrow ones' properties, each kept as C++ has it.
static int8_t _small;
static int16_t _middle;
static uint8_t _byte;
static sign_t _sign;

template <typename type, type *kept> static type _held_of(thing_t)
{
    return *kept;
}

template <typename type, type *kept> static void _hold(thing_t, type value)
{
    *kept = value;
}

static int8_t _negated(int8_t value)
{
    return static_cast<int8_t>(-value);
}

static sign_t _turned(const sign_t &value)
{
    return value == sign_t::minus ? sign_t::plus : sign_t::minus;
}

// An array of this file's own `spot_t`, by its C++ type, or by the type its host gave for it.
static host_type_t _own_spots;

static array_t<spot_t> _spots(host_call_t *call, bool told)
{
    const spot_t made[] = {{1.0f, 2}, {3.0f, 4}};
    array_t<spot_t> spots = {};
    bool kept = told ? make_array(call, _own_spots, made, 2, sizeof(spot_t), &spots) : make_array(call, made, 2, &spots);
    static_cast<void>(kept); // the breach says it
    return spots;
}

static int32_t _kept; // the property `kept`'s

static int32_t _kept_of(thing_t)
{
    return _kept;
}

static void _keep(thing_t, const int32_t &value)
{
    _kept = value;
}

void typed_functions_take_and_give_every_value(test::context_t *context)
{
    // With another host beside it that knows the same C++ types by other numbers, and both gone before the program
    // runs.
    module_t scene = {};
    module_t unused = {};
    host_t *other = create_host(context->allocator);
    unused = add_module(other, "other");
    PYCO_SCRIPT_CHECK(context, add_type(unused, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)}));
    host_t *host = _made(context, &scene);
    _lost = add_trap(scene, "lost");
    bool offered = add_function(unused, "summed", _summed) && add_function(scene, "mixed", _mixed, {.effect = effect_t::pure, .traps = {}}) && add_function(scene, "rewritten", _rewritten) &&
                   add_function(scene, "then_raises", _then_raises, {.effect = effect_t::writes, .traps = {.first = &_lost, .count = 1, .stride = 0}}) && add_function(scene, "summed", _summed) && add_function(scene, "tail", _tail) &&
                   add_function(scene, "no_text", _no_text) && add_function(scene, "wide_or", _wide_or) && add_function(scene, "narrow_or", _narrow_or) && add_function(scene, "text_or", _text_or) && add_function(scene, "packed", _packed) &&
                   add_function(scene, "held_in", _held_in) && add_function(scene, "seen", _seen) && add_function(scene, "of_no_type", _of_no_type) && add_method(scene, "doubled", _doubled, {.effect = effect_t::pure, .traps = {}}) && add_property(scene, "kept", _kept_of, _keep) &&
                   add_property(scene, "seen", _kept_of) && add_enum<sign_t>(scene, "sign", {{"minus", sign_t::minus}, {"plus", sign_t::plus}}) && add_property(scene, "small", _held_of<int8_t, &_small>, _hold<int8_t, &_small>) &&
                   add_property(scene, "middle", _held_of<int16_t, &_middle>, _hold<int16_t, &_middle>) && add_property(scene, "byte", _held_of<uint8_t, &_byte>, _hold<uint8_t, &_byte>) &&
                   add_property(scene, "sign", _held_of<sign_t, &_sign>, _hold<sign_t, &_sign>) && add_function(scene, "negated", _negated) && add_function(scene, "turned", _turned) && add_function(scene, "spots", _spots) && offer_another_spot(scene);
    const shared_type_t own_spots = {.text = "[]scene.spot", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    _own_spots = type_of(host, &own_spots);
    static const char *const BY_BYTES[][2] = {{"copied", "function(flag bool, small int8, middle int16, byte uint8, sign scene.sign, thing scene.thing, real float) (bool, int8, int16, uint8, scene.sign, scene.thing, float)"},
                                              {"given_two", "function() bool"},
                                              {"written_two", "function(&mutable flag bool)"}};
    void (*const BY_BYTES_CALLED[])(host_call_t *, void *) = {_copied, _given_two, _written_two};
    for (uint32_t at = 0; at < 3; at++)
    {
        const function_row_t row = {.name = BY_BYTES[at][0], .signature = BY_BYTES[at][1], .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = BY_BYTES_CALLED[at], .function_data = nullptr, .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
        offered = add_function(scene, &row) && offered;
    }
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host) && is_valid(other));
    static const char TEXT[] = R"(import scene

export values :: function() (int, int, int, int) {
    thing := scene.thing{}
    wide, flag := scene.mixed(true, int8(-3), uint16(7), float64(2.5), scene.level.high, vec3(0.0, 4.0, 0.0), thing)
    level := scene.level.low
    spot := scene.spot { .x = 1.0, .count = 21 }
    number := 1.5
    grid := [3]int{}
    grid[0] = 1
    grid[2] = 3
    held := scene.rewritten(&mutable level, &mutable spot, &mutable number, &mutable grid, &mutable thing, &mutable flag)
    again := scene.rewritten(&mutable level, &mutable spot, &mutable number, &mutable grid, &mutable thing, &mutable flag)
    return int(wide - int64(400000000)), spot.count * 100 + grid[1] * 10 + int(number), (if level == scene.level.low then 1 else 0) + (if flag then 10 else 20), held.doubled() + again.doubled() + scene.seen(thing, vec3(0.0, 0.0, 77.0))
}

export lent :: function() (int, int, int, int) {
    spots := [scene.spot { .count = 1 }, scene.spot { .count = 2 }, scene.spot { .count = 4 }]
    numbers := [1, 2, 3, 4]
    sums := scene.summed(spots[1 ..< 3], &mutable numbers[0 ..< 3])
    return sums[0], sums[1] * 10 + sums[2], numbers[0] * 100 + numbers[3], scene.tail("héllo").length()
}

export either :: function() (int, int, int, int) {
    wide := scene.wide_or(true) ?? int64(0)
    first := match scene.wide_or(false) {
        .ok(value) => int(value)
        .failed(why) => int(why)
    }
    second := match scene.narrow_or(false) {
        .ok(value) => int(value)
        .failed(why) => int(why.x + why.y * 10.0 + why.z * 100.0)
    }
    third := match scene.text_or(false) {
        .ok(value) => value.length()
        .failed(why) => int(why)
    }
    narrow := match scene.narrow_or(true) {
        .ok(value) => int(value)
        .failed(why) => int(why.x)
    }
    return int(wide / int64(1000000)), first * 10 + narrow, second, third * 100 + (scene.text_or(true) ?? "").length()
}

export packs :: function() (int, int, int, int) {
    pack := scene.packed(4)
    thing := scene.thing{}
    thing.kept = 5
    thing.kept += 6
    return scene.held_in(pack), pack.items[3], pack.ages["ana"] ?? 0, thing.kept * 100 + thing.seen
}

turned_twice :: function(called function(&scene.sign) scene.sign, sign scene.sign) scene.sign { return called(called(sign)) }
negated_by :: function(called function(int8) int8, small int8) int8 { return called(small) }

export narrows :: function() (int, int, int, int) {
    thing := scene.thing{}
    flag, small, middle, byte, sign, other, real := scene.copied(true, int8(-100), int16(-30000), uint8(200), scene.sign.minus, thing, -2.5)
    held := scene.thing{}
    held.small = small
    held.small += int8(-28)
    held.middle = middle
    held.middle -= int16(2768)
    held.byte = byte
    held.byte += uint8(55)
    held.sign = sign
    turned := turned_twice(scene.turned, held.sign)
    same := flag && other == thing && real == -2.5 && turned == scene.sign.minus && held.sign == sign && scene.turned(held.sign) == scene.sign.plus
    return int(held.small), int(held.middle), int(held.byte), (if same then 1 else 0) + int(negated_by(scene.negated, int8(-7))) * 10
}

export two :: function(given bool) int {
    flag := true
    if given {
        return if scene.given_two() then 1 else 0
    }
    scene.written_two(&mutable flag)
    return if flag then 1 else 0
}

export made :: function(told bool) int {
    spots := scene.spots(told)
    others := scene.other_spots()
    return spots[0].count + spots[1].count * 10 + others.length() * 100
}

raising :: function(raises bool) (int, int, int) {
    spot := scene.spot { .count = 3 }
    number := 4
    pack := scene.packed(2)
    scene.then_raises(&mutable spot, &mutable number, &mutable pack, raises)
    return spot.count, number, pack.items.length()
}

export raised :: function(raises bool) int {
    count, number, items := raising(raises)
    return count * 10000 + number * 100 + items
}

export broken :: function(which bool) int {
    return if which then scene.no_text().length() else scene.of_no_type()
}
)";
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {.host = host}, &program);
    text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    destroy(host);
    destroy(other);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
    context_t *running = create_context();
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    const value_type_t FOUR[4] = {value_type_t::int32, value_type_t::int32, value_type_t::int32, value_type_t::int32};
    struct four_t
    {
        const char *name;
        int32_t gives[4];
    };
    const four_t ENTRIES[] = {
        {"values", {6980, 8453, 21, 308}},
        {"lent", {6, 63, -96, 5}},
        {"either", {9000, 41, 321, -696}},
        {"packs", {614, 9, 4, 1111}},
        {"narrows", {-128, -32768, 255, 71}},
    };
    for (const four_t &entry : ENTRIES)
    {
        value_t results[4] = {};
        function_t function = find(program, {.data = entry.name, .length = static_cast<uint32_t>(strlen(entry.name))}, {.parameters = nullptr, .parameter_count = 0, .results = FOUR, .result_count = 4});
        call_status_t status = call(running, function, nullptr, 0, results, 4);
        bool right = status == call_status_t::returned;
        for (uint32_t at = 0; at < 4; at++)
        {
            right = right && results[at].as.int32 == entry.gives[at];
        }
        if (!right)
        {
            text_t message = trap_message(running);
            printf("%s: status %u, %d, %d, %d, %d %.*s\n", entry.name, static_cast<uint32_t>(status), results[0].as.int32, results[1].as.int32, results[2].as.int32, results[3].as.int32, static_cast<int>(message.length), message.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    // What a function raised past leaves each variable as it was, which its trap's own entry shows no more than this:
    // nothing of a value it wrote is the script's, nothing leaks, and the next entry runs.
    struct ending_t
    {
        const char *name;
        bool given;
        call_status_t status;
        int32_t gives;
        const char *message;
    };
    const ending_t ENDINGS[] = {
        {"raised", false, call_status_t::returned, 999903, ""},
        {"raised", true, call_status_t::trapped, 0, "scene.lost"},
        {"raised", false, call_status_t::returned, 999903, ""},
        {"broken", true, call_status_t::broken_promise, 0, "scene.no_text gave a value its type doesn't have as result 0"},
        {"broken", false, call_status_t::broken_promise, 0, "scene.of_no_type made a value of a type that no function this program calls takes, gives or holds"},
        {"two", true, call_status_t::broken_promise, 0, "scene.given_two gave a value its type doesn't have as result 0"},
        {"two", false, call_status_t::broken_promise, 0, "scene.written_two left a value its type doesn't have in argument 0, `flag`"},
        {"made", true, call_status_t::returned, 142, ""},
        {"made", false, call_status_t::broken_promise, 0, "scene.spots made a value of `[]scene.spot` or `[]scene.other_spot`, which its own language calls alike: keep a `host_type_t` of the one it makes"},
    };
    const parameter_t FLAG[1] = {{.type = value_type_t::boolean, .mode = parameter_mode_t::value}};
    for (const ending_t &ending : ENDINGS)
    {
        value_t result = {};
        const value_t given = {.type = value_type_t::boolean, .as = {.boolean = ending.given}};
        function_t function = find(program, {.data = ending.name, .length = static_cast<uint32_t>(strlen(ending.name))}, {.parameters = FLAG, .parameter_count = 1, .results = FOUR, .result_count = 1});
        call_status_t status = call(running, function, &given, 1, &result, 1);
        text_t message = status == call_status_t::trapped ? trap(running).name : trap_message(running);
        bool right = status == ending.status && (status != call_status_t::returned || result.as.int32 == ending.gives) && (ending.message[0] == 0 || _has(message, ending.message));
        if (!right)
        {
            printf("%s(%u): status %u, %d, %.*s\n", ending.name, ending.given, static_cast<uint32_t>(status), result.as.int32, static_cast<int>(message.length), message.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    destroy(running);
    destroy(program);
    destroy(compiler);
}

// AQ760: a property of a handle raises the traps it was given, read, written, and read for a value nobody uses, since a
// call of a function that names a trap is never dropped (20, "Host traps"); one given none breaks its promise by the
// same.
namespace
{
    host_trap_t _gone;

    int32_t _kept_or_gone(host_call_t *call, thing_t thing)
    {
        if (thing.bits == 0)
        {
            raise(call, _gone);
        }
        return static_cast<int32_t>(thing.bits);
    }

    void _keep_or_gone(host_call_t *call, thing_t thing, int32_t)
    {
        if (thing.bits == 0)
        {
            raise(call, _gone);
        }
    }

    thing_t _thing(int32_t number)
    {
        return {.bits = static_cast<uint64_t>(number)};
    }
} // namespace

void a_property_raises_the_traps_it_is_given(test::context_t *context)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    _gone = add_trap(scene, "gone");
    const property_options_t options = {.traps = {.first = &_gone, .count = 1, .stride = 0}};
    PYCO_SCRIPT_CHECK(context, add_function(scene, "thing_of", _thing) && add_property(scene, "held", _kept_or_gone, _keep_or_gone, options) && add_property(scene, "seen", _kept_or_gone, options) &&
                                   add_property(scene, "quiet", _kept_or_gone, _keep_or_gone) && is_valid(host));
    static const char TEXT[] = R"(import scene

read :: function(number int) int {
    return scene.thing_of(number).held
}

wrote :: function(number int) int {
    thing := scene.thing_of(number)
    thing.held = 3
    return 5
}

saw :: function(number int) int {
    return scene.thing_of(number).seen
}

unused :: function(number int) int {
    _ = scene.thing_of(number).seen
    return 6
}

broke :: function(number int) int {
    return scene.thing_of(number).quiet
}
)";
    // `seen` was given with no setter, its traps after its getter: the form that a script only reads.
    static const char WRITES[] = "import scene\n\nmain :: function() int {\n    thing := scene.thing_of(1)\n    thing.seen = 3\n    return thing.held\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = WRITES, .length = sizeof(WRITES) - 1}, {.host = host}, &program) == compiled_t::failed && diagnostic_count(compiler) == 1 && same_text(diagnostic(compiler, 0).code, "E2001"));
    PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {.host = host}, &program) == compiled_t::compiled);
    destroy(compiler);
    destroy(host);
    context_t *running = create_context({.allocator = context->allocator});
    const struct
    {
        const char *name;
        int32_t gives; // for the thing of number 7
        call_status_t ends; // for the one of number 0
    } ASKED[] = {{"read", 7, call_status_t::trapped}, {"wrote", 5, call_status_t::trapped}, {"saw", 7, call_status_t::trapped}, {"unused", 6, call_status_t::trapped}, {"broke", 7, call_status_t::broken_promise}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ASKED); index++)
    {
        const entry_t<int32_t(int32_t)> entry = find_entry<int32_t(int32_t)>(program, ASKED[index].name);
        int32_t given = 0;
        PYCO_SCRIPT_CHECK(context, call(running, entry, &given, 7) == call_status_t::returned && given == ASKED[index].gives);
        PYCO_SCRIPT_CHECK(context, call(running, entry, &given, 0) == ASKED[index].ends);
        PYCO_SCRIPT_CHECK(context, ASKED[index].ends != call_status_t::trapped || (trap(running).kind == trap_kind_t::host_trap && same_text(trap(running).name, "scene.gone")));
    }
    destroy(running);
    destroy(program);
}
