// tests/api/function_tests.cpp - the functions, methods, properties and traps a host offers (docs/language/20, "Host
// functions", plans/007-boundary 02), by the plain rows any language fills in: what is taken, and each refusal with its
// reason, whole.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>

using namespace pyco_script;

namespace
{
    struct thing_t
    {
        uint64_t bits;
    };

    struct other_t
    {
        uint64_t bits;
    };

    struct spot_t
    {
        float32_t x;
        float32_t y;
    };

    struct pack_t
    {
        array_t<float32_t> weights;
    };

    enum class level_t : uint8_t
    {
        low,
        high,
    };
} // namespace

static void _nothing(host_call_t *, void *)
{
}

static function_row_t _row(const char *name, const char *signature, effect_t effect = effect_t::writes)
{
    return {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _nothing, .function_data = nullptr, .effect = effect, .traps = nullptr, .trap_count = 0};
}

static bool _function(module_t module, const char *name, const char *signature, effect_t effect = effect_t::writes)
{
    const function_row_t row = _row(name, signature, effect);
    return add_function(module, &row);
}

static bool _method(module_t module, const char *name, const char *signature)
{
    const function_row_t row = _row(name, signature);
    return add_method(module, &row);
}

static bool _property(module_t module, const char *name, const char *get, const char *set = nullptr)
{
    property_row_t row = {.name = name, .get = _row(nullptr, get, effect_t::reads), .set = _row(nullptr, set)};
    row.set.called = set == nullptr ? nullptr : _nothing;
    return add_property(module, &row);
}

static shared_type_t _written(const char *text)
{
    return {.text = text, .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
}

// A host with the types the rows below name.
static host_t *_made(test::context_t *context, module_t *scene)
{
    host_t *host = create_host(context->allocator);
    *scene = add_module(host, "scene");
    bool taken = add_enum<level_t>(*scene, "level", {{"low", level_t::low}, {"high", level_t::high}}) && add_handle<thing_t>(*scene, "thing") && add_type(*scene, "spot", {field("x", &spot_t::x), field("y", &spot_t::y)}) &&
                 add_constant(*scene, "LIMIT", 5);
    PYCO_SCRIPT_CHECK(context, taken && is_valid(host));
    return host;
}

void a_host_offers_functions_by_plain_rows(test::context_t *context)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    host_trap_t lost = add_trap(scene, "lost");
    host_trap_t refused = add_trap(scene, "refused");
    const host_trap_t traps[] = {refused, lost};
    static const char *const SIGNATURES[] = {
        "function()",
        "function() int",
        "function(count int)",
        "function(count int, &mutable near scene.spot, &name string,) (int, bool)",
        "function(&values span[int]) ?scene.thing",
        "function(&mutable values span[scene.spot]) scene.level",
        "function(names []string, ages [string: int], grid [4]vec3) [4]vec3",
        "function(at vec3) scene.spot or scene.level",
        "function( count  int ) # how many\n",
        "function() (int)",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(SIGNATURES); index++)
    {
        char name[16];
        snprintf(name, sizeof(name), "taken_%u", index);
        function_row_t row = _row(name, SIGNATURES[index]);
        row.traps = traps;
        row.trap_count = index % 3;
        bool taken = add_function(scene, &row);
        if (!taken)
        {
            text_t errors = host_errors(host);
            printf("%s: %.*s", SIGNATURES[index], static_cast<int>(errors.length), errors.data);
        }
        PYCO_SCRIPT_CHECK(context, taken);
    }
    // What takes a function's value may call script, and one that may call script needs no such value.
    PYCO_SCRIPT_CHECK(context, _function(scene, "each", "function(called function(int, &string) (int, bool), count int)", effect_t::may_call_script) && _function(scene, "started", "function()", effect_t::may_call_script));
    // By its parts, with a name for a parameter or none.
    const shared_type_t number = _written("int");
    const shared_type_t numbers = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &number, .value = nullptr};
    const shared_type_t level = _written("scene.level");
    const shared_type_t either = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &number, .value = &level};
    const parameter_row_t parameters[] = {{.name = "values", .type = numbers, .mode = parameter_mode_t::reference}, {.name = nullptr, .type = number, .mode = parameter_mode_t::mutable_reference}};
    function_row_t parts = _row("parts", nullptr);
    parts.parameters = parameters;
    parts.parameter_count = 2;
    parts.results = &either;
    parts.result_count = 1;
    PYCO_SCRIPT_CHECK(context, add_function(scene, &parts));
    // Methods and properties, of a handle and of a struct; a type's member may have a module function's name.
    PYCO_SCRIPT_CHECK(context, _method(scene, "each", "function(this_thing scene.thing, count int) int") && _method(scene, "moved", "function(&mutable at scene.spot, shift vec2)") && _method(scene, "length", "function(&at scene.spot) float"));
    PYCO_SCRIPT_CHECK(context, _property(scene, "position", "function(of scene.thing) vec3", "function(of scene.thing, &to vec3)") && _property(scene, "serial", "function(of scene.thing) uint64"));
    text_t errors = host_errors(host);
    if (errors.length > 0)
    {
        printf("%.*s", static_cast<int>(errors.length), errors.data);
    }
    PYCO_SCRIPT_CHECK(context, is_valid(host) && errors.length == 0);
    destroy(host);
}

// The host being offered what it must refuse, and how much of its refusals was read already.
struct refusing_t
{
    test::context_t *context;
    host_t *host;
    uint32_t read;
};

// Whether an `add_*` that answered `taken` refused, in one line that is `expected`, whole.
static void _refuses(refusing_t *refusing, bool taken, const char *expected, int32_t line)
{
    core::string_view_t errors = api::view(host_errors(refusing->host));
    core::string_view_t said = core::slice(errors, refusing->read, errors.length);
    uint32_t length = core::text(expected).length;
    if (taken || is_valid(refusing->host) || said.length != length + 1 || !core::equal(core::slice(said, 0, length), core::text(expected)) || said.data[length] != '\n')
    {
        printf("%s: `%.*s`, not `%s`\n", taken ? "taken" : "refused", static_cast<int>(said.length), said.data, expected);
        test::fail_at(refusing->context, __FILE__, line, expected);
    }
    refusing->read = errors.length;
}
#define REFUSES(taken, expected) _refuses(&refusing, (taken), (expected), __LINE__)

#define NO_SIGNATURE " is no signature a host's function has: one is written `function(count int, &near scene.node) int`, each parameter's name before its type"

namespace
{
    // A function by its whole signature, by a row for each part as text, and by the parts of each.
    struct thrice_t
    {
        const char *signature;
        effect_t effect;
        parameter_row_t texts[3];
        parameter_row_t parts[3];
        uint32_t parameter_count;
        shared_type_t result_texts[2];
        shared_type_t result_parts[2];
        uint32_t result_count;
    };
} // namespace

// Whether two hosts' functions of one place are of one type: each parameter's and result's, and how each is passed.
static bool _is_same_function(const host_t *one, const host_t *other, uint32_t index)
{
    const host_t *hosts[2] = {one, other};
    const host::function_t functions[2] = {one->registry.functions.data[index], other->registry.functions.data[index]};
    bool same = functions[0].parameter_count == functions[1].parameter_count && functions[0].result_count == functions[1].result_count;
    for (uint32_t at = 0; at < functions[0].parameter_count + functions[0].result_count && same; at++)
    {
        core::string_view_t names[2] = {};
        bytecode::parameter_mode_t modes[2] = {};
        for (uint32_t which = 0; which < 2; which++)
        {
            const host::registry_t &registry = hosts[which]->registry;
            const bool result = at >= functions[which].parameter_count;
            const uint32_t place = result ? functions[which].first_result + at - functions[which].parameter_count : functions[which].first_parameter + at;
            names[which] = registry.types.data[result ? registry.results.data[place] : registry.parameters.data[place].type].name;
            modes[which] = result ? bytecode::parameter_mode_t::value : registry.parameters.data[place].mode;
        }
        same = names[0].length > 0 && core::equal(names[0], names[1]) && modes[0] == modes[1];
        if (!same)
        {
            printf("function %u, part %u: `%.*s` and `%.*s`\n", index, at, static_cast<int>(names[0].length), names[0].data, static_cast<int>(names[1].length), names[1].data);
        }
    }
    return same;
}

// AQ765: a text in a row is read as a signature reads what stands at its place, so the three ways of declaring a
// function give one, spans, function types and `T or E` with the rest.
void a_rows_text_is_read_as_a_signatures(test::context_t *context)
{
    const shared_type_t number = _written("int");
    const shared_type_t text = _written("string");
    const shared_type_t level = _written("scene.level");
    const shared_type_t numbers = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &number, .value = nullptr};
    const shared_type_t texts = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &text, .value = nullptr};
    const shared_type_t either = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &number, .value = &level};
    const parameter_row_t inner_parts[] = {{.name = nullptr, .type = number, .mode = parameter_mode_t::mutable_reference}, {.name = nullptr, .type = numbers, .mode = parameter_mode_t::reference}};
    const parameter_row_t inner_texts[] = {{.name = nullptr, .type = number, .mode = parameter_mode_t::mutable_reference}, {.name = nullptr, .type = _written("span[int]"), .mode = parameter_mode_t::reference}};
    const shared_type_t either_text = _written("int or scene.level");
    const function_type_t called_parts = {.parameters = inner_parts, .parameter_count = 2, .results = &either, .result_count = 1};
    const function_type_t called_texts = {.parameters = inner_texts, .parameter_count = 2, .results = &either_text, .result_count = 1};
    const shared_type_t by_parts = {.text = nullptr, .form = shared_form_t::function, .length = 0, .identity = &called_parts, .element = nullptr, .value = nullptr};
    const shared_type_t by_texts = {.text = nullptr, .form = shared_form_t::function, .length = 0, .identity = &called_texts, .element = nullptr, .value = nullptr};
    const char *const CALLED = "function(&mutable int, &span[int]) int or scene.level";
    const thrice_t THRICE[] = {
        {"function(&values span[int], &mutable into span[string], count int) int", effect_t::writes,
         {{"values", _written("span[int]"), parameter_mode_t::reference, false}, {"into", _written("span[string]"), parameter_mode_t::mutable_reference, false}, {"count", number, parameter_mode_t::value, false}},
         {{"values", numbers, parameter_mode_t::reference, false}, {"into", texts, parameter_mode_t::mutable_reference, false}, {"count", number, parameter_mode_t::value, false}}, 3, {number}, {number}, 1},
        {"function(go function(&mutable int, &span[int]) int or scene.level, count int) (int, string)", effect_t::may_call_script,
         {{"go", _written(CALLED), parameter_mode_t::value, false}, {"count", number, parameter_mode_t::value, false}}, {{"go", by_parts, parameter_mode_t::value, false}, {"count", number, parameter_mode_t::value, false}}, 2, {number, text}, {number, text}, 2},
        // A function's type by its parts, whose own rows are texts.
        {"function(go function(&mutable int, &span[int]) int or scene.level)", effect_t::may_call_script, {{"go", by_texts, parameter_mode_t::value, false}}, {{"go", by_parts, parameter_mode_t::value, false}}, 1, {}, {}, 0},
        {"function(count int) int or scene.level", effect_t::reads, {{"count", number, parameter_mode_t::value, false}}, {{"count", number, parameter_mode_t::value, false}}, 1, {either_text}, {either}, 1},
        {"function() ?scene.thing or scene.level", effect_t::reads, {}, {}, 0, {_written(" ?scene.thing  or scene.level # a comment")}, {_written("?scene.thing or scene.level")}, 1},
    };
    module_t scenes[3] = {};
    host_t *hosts[3] = {_made(context, &scenes[0]), _made(context, &scenes[1]), _made(context, &scenes[2])};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(THRICE); index++)
    {
        const thrice_t &thrice = THRICE[index];
        char name[16];
        snprintf(name, sizeof(name), "one_%u", index);
        bool taken = _function(scenes[0], name, thrice.signature, thrice.effect);
        for (uint32_t way = 1; way < 3; way++)
        {
            function_row_t row = _row(name, nullptr, thrice.effect);
            row.parameters = way == 1 ? thrice.texts : thrice.parts;
            row.parameter_count = thrice.parameter_count;
            row.results = way == 1 ? thrice.result_texts : thrice.result_parts;
            row.result_count = thrice.result_count;
            taken = add_function(scenes[way], &row) && taken;
        }
        for (const host_t *host : hosts)
        {
            const text_t errors = host_errors(host);
            printf("%.*s", static_cast<int>(errors.length), errors.data);
        }
        PYCO_SCRIPT_REQUIRE(context, taken);
        PYCO_SCRIPT_CHECK(context, _is_same_function(hosts[0], hosts[1], index) && _is_same_function(hosts[0], hosts[2], index));
    }
    // An entry point's rows are written into its signature, and take the same.
    const parameter_row_t update_takes[] = {{"values", _written("span[int]"), parameter_mode_t::reference, false}};
    const entry_row_t update = {.name = "update", .signature = nullptr, .parameters = update_takes, .parameter_count = 1, .results = &either_text, .result_count = 1, .any_results = false, .optional = false};
    PYCO_SCRIPT_CHECK(context, expect_entry(hosts[1], &update) && is_valid(hosts[1]));

    // What its place doesn't allow is refused in the words a signature has for it, and inside another type nothing new
    // is.
    refusing_t refusing = {.context = context, .host = hosts[2], .read = 0};
    struct wrong_t
    {
        parameter_row_t takes;
        shared_type_t gives[2];
        uint32_t give_count;
        const char *said;
    };
    const shared_type_t span_text = _written("span[int]");
    const shared_type_t held = {.text = nullptr, .form = shared_form_t::optional, .length = 0, .identity = nullptr, .element = &span_text, .value = nullptr};
#define NOT_SHARED " is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them"
    const wrong_t WRONG[] = {
        {{"values", span_text, parameter_mode_t::value, false}, {number}, 1, "scene.one: the parameter `values`: a span is passed by `&` or by `&mutable`"},
        {{"value", either_text, parameter_mode_t::value, false}, {number}, 1, "scene.one: the parameter `value`: `T or E` is what a function gives back, and nothing it takes"},
        {{"go", _written("function(int)"), parameter_mode_t::reference, false}, {number}, 1, "scene.one: the parameter `go`: a function is passed by value"},
        {{"value", _written("int or bool or bool"), parameter_mode_t::value, false}, {number}, 1, "scene.one: the parameter `value`: `int or bool or bool` fails with one error and succeeds with one value: several of either are a struct's or an enum's"},
        {{"value", held, parameter_mode_t::value, false}, {number}, 1, "scene.one: the parameter `value`: `span[int]`" NOT_SHARED},
        {{"value", _written("?span[int]"), parameter_mode_t::value, false}, {number}, 1, "scene.one: the parameter `value`: `?span[int]`" NOT_SHARED},
        {{"value", number, parameter_mode_t::value, false}, {either_text, number}, 2, "scene.one: a function that may fail gives one value, `T or E`"},
        {{"value", number, parameter_mode_t::value, false}, {span_text}, 1, "scene.one: it gives back a span or a function, which outlives no call"},
    };
    for (const wrong_t &wrong : WRONG)
    {
        function_row_t row = _row("one", nullptr, effect_t::may_call_script);
        row.parameters = &wrong.takes;
        row.parameter_count = 1;
        row.results = wrong.gives;
        row.result_count = wrong.give_count;
        REFUSES(add_function(scenes[2], &row), wrong.said);
    }
    const parameter_row_t emitted = {"values", span_text, parameter_mode_t::reference, false};
    const event_row_t event = {.name = "one", .signature = nullptr, .parameters = &emitted, .parameter_count = 1, .received = _nothing, .function_data = nullptr};
    REFUSES(add_event(scenes[2], &event), "scene.one: the parameter `values`: an event takes each of its parameters by value, and none that is a span or a function");
#undef NOT_SHARED
    for (host_t *host : hosts)
    {
        destroy(host);
    }
}

void a_host_refuses_what_no_function_is(test::context_t *context)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    module_t physics = add_module(host, "physics");
    host_t *stranger = create_host(context->allocator);
    host_trap_t foreign = add_trap(add_module(stranger, "scene"), "gone");
    host_trap_t lost = add_trap(scene, "lost");
    PYCO_SCRIPT_CHECK(context, _function(scene, "square", "function(value int) int", effect_t::pure) && _method(scene, "child", "function(of scene.thing) ?scene.thing") && _property(scene, "value", "function(of scene.thing) int", "function(of scene.thing, to int)"));
    refusing_t refusing = {.context = context, .host = host, .read = 0};

    // A signature that is none, or of a type there is not.
    REFUSES(_function(scene, "one", ""), "scene.one: ``" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "int"), "scene.one: `int`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function"), "scene.one: `function`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(int) int"), "scene.one: `function(int) int`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(scene.thing)"), "scene.one: `function(scene.thing)`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(count int) int int"), "scene.one: `function(count int) int int`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(count int; other int)"), "scene.one: `function(count int; other int)`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(count int) (int, bool"), "scene.one: `function(count int) (int, bool`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function[T](value T) T"), "scene.one: `function[T](value T) T`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "async function() int"), "scene.one: `async function() int`" NO_SIGNATURE);
    REFUSES(_function(scene, "one", "function(count int\xFF)"), "scene.one: its signature's text is not UTF-8");
    REFUSES(_function(scene, "one", "function(count $)"), "scene.one: `function(count $)` is no signature: `$` starts no token");
    REFUSES(_function(scene, "one", "function(count thing)"), "scene.one: `thing` is no type: one of the host's own is written with its module's path, as `scene.level`");
    REFUSES(_function(scene, "one", "function() scene.later"), "scene.one: `scene.later` is no type of this host: declare it before what uses it");
    REFUSES(_function(scene, "one", "function(values []span[int])"), "scene.one: `function(values []span[int])` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    REFUSES(_function(scene, "one", "function(ages [float: int])"), "scene.one: a map's key can't be of type `float`: only `bool`, integers, `string`, integer vectors, enums, handles and structs of these are");
    REFUSES(_function(scene, "one", "function() int or bool or bool"), "scene.one: `function() int or bool or bool` fails with one error and succeeds with one value: several of either are a struct's or an enum's");
    REFUSES(_function(scene, "one", "function() (int, bool) or scene.level"), "scene.one: `function() (int, bool) or scene.level` fails with one error and succeeds with one value: several of either are a struct's or an enum's");

    // A parameter that is none: its name, how it is passed, what it is.
    REFUSES(_function(scene, "one", "function(count int, count bool)"), "scene.one: the parameter `count`: two parameters have its name");
    REFUSES(_function(scene, "one", "function(Count int)"), "scene.one: the parameter `Count`: its name is in lower case, as `max_speed`");
    REFUSES(_function(scene, "one", "function(values span[int])"), "scene.one: the parameter `values`: a span is passed by `&` or by `&mutable`");
    REFUSES(_function(scene, "one", "function(called function(int) int)"), "scene.one: the parameter `called`: a host's function given a script's may call it: declare it `may_call_script`");
    REFUSES(_function(scene, "one", "function(&called function())", effect_t::may_call_script), "scene.one: the parameter `called`: a function is passed by value");
    REFUSES(_function(scene, "one", "function(called function(function(int)))", effect_t::may_call_script), "scene.one: a function that a host is given takes none itself, which no host gives");
    REFUSES(_function(scene, "one", "function(called function(span[int]))", effect_t::may_call_script), "scene.one: a span is passed by `&` or by `&mutable`");
    // What a signature's text can't say, by a function's parts.
    const shared_type_t whole_number = _written("int");
    const shared_type_t one_or_other = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &whole_number, .value = &whole_number};
    const shared_type_t view = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &whole_number, .value = nullptr};
    const shared_type_t two_of_them[] = {one_or_other, one_or_other};
    const parameter_row_t failing = {.name = nullptr, .type = one_or_other, .mode = parameter_mode_t::value};
    const parameter_row_t astray = {.name = nullptr, .type = whole_number, .mode = static_cast<parameter_mode_t>(3)};
    struct parted_t
    {
        function_type_t type;
        const char *said;
    };
    const parted_t PARTED[] = {{{.parameters = nullptr, .parameter_count = 0, .results = &view, .result_count = 1}, "scene.one: the parameter `called`: a function gives back no span and no function, which outlive no call"},
                               {{.parameters = nullptr, .parameter_count = 0, .results = two_of_them, .result_count = 2}, "scene.one: the parameter `called`: a function that may fail gives one value, `T or E`"},
                               {{.parameters = &failing, .parameter_count = 1, .results = nullptr, .result_count = 0}, "scene.one: the parameter `called`: `T or E` is what a function gives back, and nothing it takes"},
                               {{.parameters = &astray, .parameter_count = 1, .results = nullptr, .result_count = 0}, "scene.one: the parameter `called`: a parameter of its type is passed in no way a parameter is"},
                               {{.parameters = nullptr, .parameter_count = 1, .results = nullptr, .result_count = 0}, "scene.one: the parameter `called`: a part of its type is null"}};
    for (const parted_t &parted : PARTED)
    {
        const parameter_row_t takes = {.name = "called", .type = {.text = nullptr, .form = shared_form_t::function, .length = 0, .identity = &parted.type, .element = nullptr, .value = nullptr}, .mode = parameter_mode_t::value};
        function_row_t row = _row("one", nullptr, effect_t::may_call_script);
        row.parameters = &takes;
        row.parameter_count = 1;
        REFUSES(add_function(scene, &row), parted.said);
    }
    REFUSES(_function(scene, "one", "function(&mutable count int) int", effect_t::pure), "scene.one: the parameter `count`: the function writes it, and one declared `pure` or `reads` writes nothing");
    REFUSES(_function(scene, "one", "function(&mutable values span[int])", effect_t::reads), "scene.one: the parameter `values`: the function writes it, and one declared `pure` or `reads` writes nothing");

    // The row beside its signature.
    function_row_t row = _row("one", "function() int");
    row.called = nullptr;
    REFUSES(add_function(scene, &row), "scene.one: it has no function to call");
    row = _row("one", "function() int", static_cast<effect_t>(4));
    REFUSES(add_function(scene, &row), "scene.one: its effect is past the last, `may_call_script`");
    row = _row("one", "function() int");
    const host_trap_t foreigners[] = {lost, foreign};
    row.traps = foreigners;
    row.trap_count = 2;
    REFUSES(add_function(scene, &row), "scene.one: it names a trap this host doesn't declare");
    const host_trap_t none[] = {{}};
    row.traps = none;
    row.trap_count = 1;
    REFUSES(add_function(scene, &row), "scene.one: it names a trap this host doesn't declare");
    const host_trap_t twice[] = {lost, lost};
    row.traps = twice;
    row.trap_count = 2;
    REFUSES(add_function(scene, &row), "scene.one: it names the trap `lost` twice");
    row.traps = nullptr;
    REFUSES(add_function(scene, &row), "scene.one: its traps are null");
    REFUSES(add_function(scene, nullptr), "scene: a function with no name: its row is null");
    REFUSES(_function(scene, nullptr, "function()"), "scene: a function with no name: a declaration needs one");
    REFUSES(_function(scene, "Square", "function()"), "scene.Square: its name is in lower case, as `max_speed`");
    REFUSES(_function(scene, "square", "function()"), "scene.square: it is declared already");
    REFUSES(_function(scene, "spot", "function()"), "scene.spot: it is declared already");
    REFUSES(add_handle<other_t>(scene, "square"), "scene.square: it is declared already");

    // The same by its parts.
    const shared_type_t number = _written("int");
    const shared_type_t numbers = {.text = nullptr, .form = shared_form_t::span, .length = 0, .identity = nullptr, .element = &number, .value = nullptr};
    const shared_type_t half = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &number, .value = nullptr};
    const shared_type_t listed = {.text = nullptr, .form = shared_form_t::array, .length = 0, .identity = nullptr, .element = &numbers, .value = nullptr};
    const shared_type_t either = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &number, .value = &number};
    parameter_row_t parameter = {.name = "values", .type = numbers, .mode = parameter_mode_t::value};
    function_row_t parts = _row("one", nullptr);
    parts.parameters = &parameter;
    parts.parameter_count = 1;
    REFUSES(add_function(scene, &parts), "scene.one: the parameter `values`: a span is passed by `&` or by `&mutable`");
    parameter = {.name = nullptr, .type = listed, .mode = parameter_mode_t::reference};
    REFUSES(add_function(scene, &parts), "scene.one: the parameter `0`: `span[int]` stands by itself in a function's signature, in no other type");
    parameter = {.name = "either", .type = either, .mode = parameter_mode_t::value};
    REFUSES(add_function(scene, &parts), "scene.one: the parameter `either`: `T or E` is what a function gives back, and nothing it takes");
    parameter = {.name = "count", .type = number, .mode = static_cast<parameter_mode_t>(3)};
    REFUSES(add_function(scene, &parts), "scene.one: the parameter `count`: it is passed in no way a parameter is");
    parts.signature = "function(count int)";
    REFUSES(add_function(scene, &parts), "scene.one: its signature is given both as text and by its parts");
    parts = _row("one", nullptr);
    parts.parameter_count = 1;
    REFUSES(add_function(scene, &parts), "scene.one: its signature's rows are null");
    parts = _row("one", nullptr);
    parts.results = &half;
    parts.result_count = 1;
    REFUSES(add_function(scene, &parts), "scene.one: a part of its type is null");
    parts.results = &numbers;
    REFUSES(add_function(scene, &parts), "scene.one: it gives back a span or a function, which outlives no call");
    const shared_type_t two[] = {number, either};
    parts.results = two;
    parts.result_count = 2;
    REFUSES(add_function(scene, &parts), "scene.one: a function that may fail gives one value, `T or E`");
    static shared_type_t many[256];
    for (shared_type_t &one : many)
    {
        one = number;
    }
    parts.results = many;
    parts.result_count = 255;
    parameter = {.name = "count", .type = number, .mode = parameter_mode_t::value};
    parts.parameters = &parameter;
    parts.parameter_count = 1;
    REFUSES(add_function(scene, &parts), "scene.one: it takes and gives back more than 255 values");
    const field_row_t field = {.name = "values", .type = numbers, .offset = 0, .size = 0};
    const type_row_t holder = {.name = "holder", .size = 16, .alignment = 8, .fields = &field, .field_count = 1, .identity = nullptr, .spelling = nullptr};
    REFUSES(add_type(scene, &holder), "scene.holder: the field `values`: `span[int]` lies in no memory: a function's signature alone has it");

    // Methods.
    const char *const RECEIVER = "scene.go: a method's first parameter is what it is called on: a handle or a struct of this host's";
    REFUSES(_method(scene, "go", "function()"), RECEIVER);
    REFUSES(_method(scene, "go", "function(count int)"), RECEIVER);
    REFUSES(_method(scene, "go", "function(at scene.level)"), RECEIVER);
    REFUSES(_method(scene, "go", "function(at ?scene.thing)"), RECEIVER);
    REFUSES(_method(scene, "go", "function(&of scene.thing)"), "scene.thing.go: a method takes its handle by value");
    REFUSES(_method(scene, "go", "function(at scene.spot)"), "scene.spot.go: a method takes its struct by `&` or by `&mutable`");
    REFUSES(_method(physics, "go", "function(of scene.thing)"), "physics.go: its type is another module's: a type's methods stand in its own");
    REFUSES(_method(scene, "child", "function(of scene.thing)"), "scene.thing.child: the type has a method or a property of its name already");
    REFUSES(_method(scene, "value", "function(of scene.thing)"), "scene.thing.value: the type has a method or a property of its name already");
    REFUSES(_method(scene, "x", "function(&of scene.spot)"), "scene.spot.x: the type has a field of its name");
    REFUSES(_method(scene, nullptr, "function(of scene.thing)"), "scene: a method with no name: a declaration needs one");
    REFUSES(_method(scene, "Go", "function(of scene.thing)"), "scene.Go: its name is in lower case, as `max_speed`");

    // Properties.
    const char *const GETS = "scene.speed: its `get` takes one thing, a handle of this host's, by value: a struct has fields, and nothing else has properties";
    REFUSES(_property(scene, "speed", "function() int"), GETS);
    REFUSES(_property(scene, "speed", "function(&at scene.spot) float"), GETS);
    REFUSES(_property(scene, "speed", "function(&of scene.thing) float"), GETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing, count int) float"), GETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing)"), "scene.thing.speed: its `get` gives back one value, of the property's type");
    REFUSES(_property(scene, "speed", "function(of scene.thing) (int, int)"), "scene.thing.speed: its `get` gives back one value, of the property's type");
    REFUSES(_property(scene, "speed", "function(of scene.thing) int or scene.level"), "scene.thing.speed: its `get` gives back one value, of the property's type");
    const char *const SETS = "scene.thing.speed: its `set` takes the handle and a value of the type its `get` gives, and gives nothing back";
    REFUSES(_property(scene, "speed", "function(of scene.thing) int", "function(of scene.thing)"), SETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing) int", "function(of scene.thing, to float)"), SETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing) int", "function(to int, of scene.thing)"), SETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing) int", "function(of scene.thing, &mutable to int)"), SETS);
    REFUSES(_property(scene, "speed", "function(of scene.thing) int", "function(of scene.thing, to int) bool"), SETS);
    REFUSES(_property(scene, "child", "function(of scene.thing) int"), "scene.thing.child: the type has a method or a property of its name already");
    REFUSES(_property(physics, "speed", "function(of scene.thing) int"), "physics.speed: its handle is another module's: a type's properties stand in its own");
    REFUSES(add_property(scene, nullptr), "scene: a property with no name: its row is null");
    // A `set` is none where it is all zero alone (AQ716).
    property_row_t unset = {.name = "half", .get = _row(nullptr, "function(of scene.thing) int"), .set = _row(nullptr, "function(of scene.thing, to int)")};
    unset.set.called = nullptr;
    REFUSES(add_property(scene, &unset), "scene.half: its `set` has no function to call");
    unset.set = {};
    unset.set.function_data = &unset;
    REFUSES(add_property(scene, &unset), "scene.half: its `set` has no function to call");
    unset.set = {};
    unset.get.called = nullptr;
    REFUSES(add_property(scene, &unset), "scene.half: its `get` has no function to call");

    // Traps, and a module that was refused.
    REFUSES(add_trap(scene, "lost")._name != 0, "scene.lost: it is declared already");
    REFUSES(add_trap(scene, "No_parent")._name != 0, "scene.No_parent: its name is in lower case, as `max_speed`");
    REFUSES(add_trap(scene, nullptr)._name != 0, "scene: a trap with no name: a declaration needs one");
    PYCO_SCRIPT_CHECK(context, !_function({}, "one", "function()") && !_method({}, "one", "function()") && !_property({}, "one", "function()") && add_trap({}, "one")._name == 0 && host_errors(host).length == refusing.read);
    destroy(stranger);
    destroy(host);
}

void a_refusal_while_functions_are_offered_ends_clean(test::context_t *context)
{
    // Each allocation refused in turn while a host offers one of each: nothing leaks, and the host says that it isn't
    // valid.
    uint64_t refused = 1;
    bool clean = true;
    for (; refused < 1000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        host_t *host = create_host(core::allocator_of(&tracking));
        if (host != nullptr)
        {
            module_t scene = add_module(host, "scene");
            add_handle<thing_t>(scene, "thing");
            host_trap_t lost = add_trap(scene, "lost");
            function_row_t row = _row("near", "function(of scene.thing, &mutable found span[scene.thing], called function(int) int) int or bool", effect_t::may_call_script);
            row.traps = &lost;
            row.trap_count = 1;
            add_function(scene, &row);
            _method(scene, "child", "function(of scene.thing, name string) ?scene.thing");
            _property(scene, "value", "function(of scene.thing) int", "function(of scene.thing, to int)");
        }
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        bool valid = is_valid(host);
        bool said = host == nullptr || valid || host_errors(host).length > 0;
        destroy(host);
        tracking.fail_at = 0;
        clean = valid != reached && said && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!clean)
        {
            printf("allocation %llu refused: valid %u, said %u\n", static_cast<unsigned long long>(refused), valid, said);
        }
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-api-tests: a host's functions: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    PYCO_SCRIPT_CHECK(context, clean && refused > 10 && refused < 1000);
}

// ---- inside a call --------------------------------------------------------------------------------------------------

namespace
{
    // What the functions below keep: the types they make values of, asked for as they are registered, and a trap of
    // another host's, which they may not raise.
    struct kit_t
    {
        host_type_t texts;
        host_type_t numbers;
        host_type_t counts;
        host_type_t weights; // `[]float`, which a struct's field alone is of
        host_type_t unused;  // `[]float64`, which none of the functions called has to do with
        host_type_t others;  // `[]int64`, which another host alone was asked for
        host_trap_t foreign;
        uint32_t calls;
        uint64_t left; // the bits set in what `argument` answered of another type, which is 0 (AQ834)
    };
} // namespace

static kit_t *_kit(host_call_t *call)
{
    kit_t *kit = static_cast<kit_t *>(user_data(call));
    kit->calls++;
    return kit;
}

static void _give_number(host_call_t *call, uint32_t index, int32_t number)
{
    give(call, index, {.type = value_type_t::int32, .as = {.int32 = number}});
}

// `words(text string) []string`: the text's words, and an empty one for one that is no UTF-8 alone.
static void _words(host_call_t *call, void *)
{
    kit_t *kit = _kit(call);
    string_t given = {};
    memcpy(&given, argument_bytes(call, 0, sizeof(given)), sizeof(given));
    text_t text = text_of(given);
    string_t words[16] = {};
    uint32_t count = 0;
    bool made = true;
    for (uint32_t at = 0, first = 0; at <= text.length && count < 16; at++)
    {
        if (at == text.length || text.data[at] == ' ')
        {
            made = make_text(call, {.data = text.data + first, .length = at - first}, &words[count++]) && made;
            first = at + 1;
        }
    }
    string_t untouched = words[0];
    made = made && !make_text(call, {.data = "\xC3", .length = 1}, &words[0]) && words[0]._block == untouched._block;
    array_t<string_t> all = {};
    if (made && make_array(call, kit->texts, words, count, sizeof(string_t), &all))
    {
        give_bytes(call, 0, &all, sizeof(all));
    }
}

// `counted(words []string) [string: int]`: how often each word stands there.
static void _counted(host_call_t *call, void *)
{
    kit_t *kit = _kit(call);
    array_t<string_t> given = {};
    memcpy(&given, argument_bytes(call, 0, sizeof(given)), sizeof(given));
    uint32_t count = 0;
    const string_t *words = static_cast<const string_t *>(elements_of(&given, &count));
    map_t<string_t, int32_t> counts = {};
    bool made = true;
    for (uint32_t at = 0; at < count && made; at++)
    {
        int32_t times = 1;
        for (uint32_t before = 0; before < at; before++)
        {
            text_t one = text_of(words[before]);
            text_t other = text_of(words[at]);
            times += one.length == other.length && memcmp(one.data, other.data, one.length) == 0 ? 1 : 0;
        }
        made = insert_entry(call, kit->counts, &words[at], sizeof(string_t), &times, sizeof(times), &counts);
    }
    if (made)
    {
        give_bytes(call, 0, &counts, sizeof(counts));
    }
}

// `summed(counts [string: int]) (int, int, int)`: how many keys, their bytes and the values' sum.
static void _summed(host_call_t *call, void *)
{
    map_t<string_t, int32_t> counts = {};
    memcpy(&counts, argument_bytes(call, 0, sizeof(counts)), sizeof(counts));
    uint64_t position = 0;
    const void *key = nullptr;
    const void *value = nullptr;
    int32_t bytes = 0;
    int32_t sum = 0;
    while (next_entry(&counts, &position, &key, &value))
    {
        bytes += static_cast<int32_t>(text_of(*static_cast<const string_t *>(key)).length);
        sum += *static_cast<const int32_t *>(value);
    }
    _give_number(call, 0, static_cast<int32_t>(entry_count(&counts)));
    _give_number(call, 1, bytes);
    _give_number(call, 2, sum);
}

// `doubled(&mutable values []int)`, each where it stands.
static void _doubled(host_call_t *call, void *)
{
    uint32_t count = 0;
    int32_t *values = static_cast<int32_t *>(lent_elements(call, 0, sizeof(int32_t), &count));
    for (uint32_t at = 0; at < count; at++)
    {
        values[at] *= 2;
    }
}

// `replaced(&mutable values []int, &mutable spot scene.spot, &mutable near span[int], &mutable flag bool)`: an array of
// one's own, a struct and a span's elements in place, and a scalar.
static void _replaced(host_call_t *call, void *)
{
    kit_t *kit = _kit(call);
    const int32_t numbers[3] = {7, 8, 9};
    array_t<int32_t> made = {};
    if (make_array(call, kit->numbers, numbers, 3, sizeof(int32_t), &made))
    {
        write_bytes(call, 0, &made, sizeof(made));
    }
    spot_t *spot = static_cast<spot_t *>(lent_bytes(call, 1, sizeof(spot_t)));
    spot->x += 0.5f;
    span_t<int32_t> near = {};
    memcpy(&near, argument_bytes(call, 2, sizeof(near)), sizeof(near));
    for (uint32_t at = 0; at < near.count; at++)
    {
        near.first[at] = static_cast<int32_t>(at) + 20;
    }
    write(call, 3, {.type = value_type_t::boolean, .as = {.boolean = !argument(call, 3, value_type_t::boolean).boolean}});
}

// `packed() scene.pack`: an array no function takes or gives by itself, in the struct that holds it.
static void _packed(host_call_t *call, void *)
{
    const float32_t weights[2] = {0.5f, 2.0f};
    pack_t pack = {};
    if (make_array(call, _kit(call)->weights, weights, 2, sizeof(float32_t), &pack.weights))
    {
        give_bytes(call, 0, &pack, sizeof(pack));
    }
}

// `said(text string) string`: its text given back, made anew.
static void _said(host_call_t *call, void *)
{
    give_text(call, 0, text_of(*static_cast<const string_t *>(argument_bytes(call, 0, sizeof(string_t)))));
}

// `listed(count int) []int`: an array it can't do without.
static void _listed(host_call_t *call, void *)
{
    const int32_t numbers[4] = {4, 3, 2, 1};
    array_t<int32_t> made = {};
    if (!make_array(call, _kit(call)->numbers, numbers, 4, sizeof(int32_t), &made))
    {
        raise_out_of_memory(call);
        return;
    }
    give_bytes(call, 0, &made, sizeof(made));
}

static void _where(host_call_t *call, void *)
{
    position_t at = called_from(call);
    _give_number(call, 0, static_cast<int32_t>(at.line));
    _give_number(call, 1, static_cast<int32_t>(at.column));
}

// ---- the functions that break their promise, each as `which` says ---------------------------------------------------

// Leaves ones where the next call's frame has its first locals, so what that call leaves unset is seen.
static uint64_t _stand_on_ones()
{
    volatile uint64_t first = ~uint64_t{0};
    volatile uint64_t second = first;
    volatile uint64_t third = second;
    volatile uint64_t fourth = third;
    volatile uint64_t fifth = fourth;
    volatile uint64_t sixth = fifth;
    return sixth;
}

static void _broken(host_call_t *call, void *)
{
    int32_t which = argument(call, 0, value_type_t::int32).int32;
    uint32_t count = 0;
    array_t<int32_t> numbers = {};
    switch (which)
    {
    case 0:
        PYCO_SCRIPT_UNUSED(_stand_on_ones());
        _kit(call)->left |= argument(call, 0, value_type_t::float32).uint64;
        break;
    case 1:
        PYCO_SCRIPT_UNUSED(argument_bytes(call, 1, 4));
        break;
    case 2:
        write(call, 2, {.type = value_type_t::boolean, .as = {.uint8 = 2}});
        break;
    case 3:
        PYCO_SCRIPT_UNUSED(lent_bytes(call, 1, sizeof(string_t)));
        break;
    case 4:
        PYCO_SCRIPT_UNUSED(lent_elements(call, 3, 1, &count));
        break;
    case 5:
        PYCO_SCRIPT_UNUSED(lent_elements(call, 1, 1, &count));
        break;
    case 6:
        write_bytes(call, 0, &numbers, 4);
        break;
    case 7:
        raise(call, _kit(call)->foreign);
        break;
    case 8:
        PYCO_SCRIPT_UNUSED(_stand_on_ones());
        _kit(call)->left |= argument(call, 9, value_type_t::int32).uint64;
        break;
    case 15:
        PYCO_SCRIPT_UNUSED(lent_bytes(call, 2, 1));
        break;
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
    {
        const kit_t *kit = _kit(call);
        const host_type_t types[] = {kit->others, {}, kit->unused, kit->numbers, kit->numbers, kit->counts};
        array_t<int32_t> made = {};
        const int32_t one = 1;
        bool taken = which == 13 ? insert_entry(call, types[which - 9], &one, 4, &one, 4, &made) : make_array(call, types[which - 9], &one, 1, which == 12 ? 2 : 4, &made);
        if (taken || made._block != nullptr)
        {
            return;
        }
        break;
    }
    default:
        return; // no result at all
    }
    _give_number(call, 0, 1);
}

// `told(which int) string`: a text that is no UTF-8, and one for a result past the last.
static void _told(host_call_t *call, void *)
{
    bool past = argument(call, 0, value_type_t::int32).int32 != 0;
    give_text(call, past ? 1 : 0, {.data = "a\xFF", .length = past ? 1u : 2u});
}

namespace
{
    // A function of the case below, offered to its host.
    struct offered_t
    {
        const char *name;
        const char *signature;
        void (*called)(host_call_t *call, void *function_data);
    };

    // An entry of its program, and the four numbers it gives.
    struct four_t
    {
        const char *name;
        int32_t gives[4];
    };
} // namespace

static bool _type(host_t *host, const shared_type_t &type, host_type_t *found)
{
    *found = type_of(host, &type);
    return found->_name != 0;
}

void a_hosts_function_makes_and_reads_values(test::context_t *context)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    host_t *other = create_host();
    kit_t kit = {};
    bool offered = _type(host, _written("[]string"), &kit.texts) && _type(host, _written("[]int"), &kit.numbers) && _type(host, _written("[string: int]"), &kit.counts) && _type(host, _written("[]float"), &kit.weights) && _type(host, _written("[]float64"), &kit.unused) && add_type(scene, "pack", {field("weights", &pack_t::weights)}) && _type(other, _written("[]int64"), &kit.others);
    kit.foreign = add_trap(add_module(other, "scene"), "gone");
    const host_trap_t lost = add_trap(scene, "lost"); // the first of its host's, as the other's is of its own
    const offered_t FUNCTIONS[] = {
        {"words", "function(text string) []string", _words},
        {"counted", "function(words []string) [string: int]", _counted},
        {"summed", "function(counts [string: int]) (int, int, int)", _summed},
        {"doubled", "function(&mutable values []int)", _doubled},
        {"replaced", "function(&mutable values []int, &mutable spot scene.spot, &mutable near span[int], &mutable flag bool)", _replaced},
        {"where", "function() (int, int)", _where},
        {"packed", "function() scene.pack", _packed},
        {"said", "function(text string) string", _said},
        {"listed", "function(count int) []int", _listed},
        {"broken", "function(which int, &mutable text string, &mutable flag bool, &mutable flags []bool) int", _broken},
        {"told", "function(which int) string", _told},
    };
    for (const offered_t &function : FUNCTIONS)
    {
        function_row_t row = _row(function.name, function.signature);
        row.called = function.called;
        row.traps = &lost;
        row.trap_count = function.called == _broken ? 1 : 0;
        offered = add_function(scene, &row) && offered;
    }
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));

    static const char TEXT[] = R"(import scene

export words :: function() (int, int, int, int) {
    pieces := scene.words("a bee a bee cee a")
    counts := scene.counted(pieces)
    keys, bytes, sum := scene.summed(counts)
    return keys * 100 + pieces.length(), bytes, sum, (counts["a"] ?? 0) * 100 + (counts["bee"] ?? 0) * 10 + (counts["cee"] ?? 0)
}

export numbers :: function() (int, int, int, int) {
    values := [1, 2, 3]
    before := values
    scene.doubled(&mutable values)
    doubled := values[0] * 100 + values[1] * 10 + values[2] + before[2] * 1000
    spot := scene.spot { .x = 1.0 }
    near := [0, 0, 0]
    flag := false
    scene.replaced(&mutable values, &mutable spot, &mutable near[1 ..< 3], &mutable flag)
    return doubled, values[0] * 100 + values[1] * 10 + values[2], near[0] * 10000 + near[1] * 100 + near[2], int(spot.x * 2.0) + (if flag then 10 else 0)
}

export empty :: function() (int, int, int, int) {
    values := []int{}
    scene.doubled(&mutable values)
    keys, bytes, sum := scene.summed([string: int]{})
    line, column := scene.where()
    weights := scene.packed().weights
    return values.length() + keys + bytes + sum, line, column, scene.words("").length() * 100 + int(weights[0] * 10.0 + weights[1])
}

export kept :: function() (int, int, int, int) {
    text := scene.said("made anew")
    given := scene.listed(4)
    return text.length(), given.length(), given[0], (if text == "made anew" then 1 else 0)
}

export broken :: function(which int) int {
    text := "text"
    flag := true
    flags := [true]
    return scene.broken(which, &mutable text, &mutable flag, &mutable flags)
}

export told :: function(which int) int {
    return scene.told(which).length()
}
)";
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {.host = host}, &program);
    text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
    // The program keeps what it needs of its host, and nothing here reads one that is gone (P1).
    destroy(host);
    destroy(other);
    context_t *running = create_context({.user_data = &kit});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    const value_type_t FOUR[4] = {value_type_t::int32, value_type_t::int32, value_type_t::int32, value_type_t::int32};
    const four_t ENTRIES[] = {
        {"words", {306, 7, 6, 321}},
        {"numbers", {3246, 789, 2021, 13}},
        {"empty", {0, 26, 21, 107}},
        {"kept", {9, 4, 4, 1}},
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
    static const char *const BROKEN[] = {
        "scene.broken read argument 0, `which`, as another type than its own",
        "scene.broken read argument 1, `text`, as another type than its own",
        "scene.broken left a value its type doesn't have in argument 2, `flag`",
        "scene.broken asked to write in place argument 1, `text`, which is written whole, by `write_bytes`",
        "scene.broken asked to write in place argument 3, `flags`, which is written whole, by `write_bytes`",
        "scene.broken read argument 1, `text`, as another type than its own",
        "scene.broken read argument 0, `which`, as another type than its own",
        "scene.broken raised a trap its declaration doesn't name",
        "scene.broken read argument 9 as another type than its own",
        "scene.broken made a value of a type that no function this program calls takes, gives or holds",
        "scene.broken made a value of a type that no function this program calls takes, gives or holds",
        "scene.broken made a value of `[]float64`, a type that no function this program calls takes, gives or holds",
        "scene.broken made a value of `[]int` from parts of another type",
        "scene.broken made a value of `[]int` from parts of another type",
        "scene.broken made a value of `[string: int]` from parts of another type",
        "scene.broken asked to write in place argument 2, `flag`, which is written by `write`",
        "scene.broken returned without giving result 0",
    };
    const parameter_t which_type = {.type = value_type_t::int32, .mode = parameter_mode_t::value};
    function_t broken = find(program, {.data = "broken", .length = 6}, {.parameters = &which_type, .parameter_count = 1, .results = FOUR, .result_count = 1});
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(BROKEN); which++)
    {
        const value_t given = {.type = value_type_t::int32, .as = {.int32 = static_cast<int32_t>(which)}};
        value_t result = {};
        call_status_t status = call(running, broken, &given, 1, &result, 1);
        text_t message = trap_message(running);
        bool right = status == call_status_t::broken_promise && message.length == strlen(BROKEN[which]) && memcmp(message.data, BROKEN[which], message.length) == 0 && trap(running).kind == trap_kind_t::broken_promise && trap(running).position.line == 41;
        if (!right)
        {
            printf("broken %u: status %u at line %u, `%.*s`\n", which, static_cast<uint32_t>(status), trap(running).position.line, static_cast<int>(message.length), message.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    PYCO_SCRIPT_CHECK(context, kit.left == 0);
    static const char *const TOLD[] = {"scene.told gave a value its type doesn't have as result 0", "scene.told gave result 1 as another type than its own"};
    function_t told = find(program, {.data = "told", .length = 4}, {.parameters = &which_type, .parameter_count = 1, .results = FOUR, .result_count = 1});
    for (uint32_t which = 0; which < 2; which++)
    {
        const value_t given = {.type = value_type_t::int32, .as = {.int32 = static_cast<int32_t>(which)}};
        value_t result = {};
        call_status_t status = call(running, told, &given, 1, &result, 1);
        PYCO_SCRIPT_CHECK(context, status == call_status_t::broken_promise && same_text(trap_message(running), TOLD[which]));
    }
    // Each allocation of a run refused in turn: a value its function can't do without ends the entry `out_of_memory`,
    // as a script's own string does, and nothing is left of the run's.
    function_t kept = find(program, {.data = "kept", .length = 4}, {.parameters = nullptr, .parameter_count = 0, .results = FOUR, .result_count = 4});
    uint32_t ended = 0;
    bool right = true;
    for (uint64_t refused = 1; refused < 100 && right; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        value_t results[4] = {};
        call_status_t status = call(running, kept, nullptr, 0, results, 4, {.run_allocator = core::allocator_of(&tracking), .step_budget = 0});
        bool reached = core::refused_count(&tracking) > 0;
        right = (status == call_status_t::returned && !reached && results[0].as.int32 == 9) || (status == call_status_t::trapped && reached && trap(running).kind == trap_kind_t::out_of_memory && trap(running).position.line >= 32 && trap(running).position.line <= 34);
        right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!right)
        {
            printf("allocation %llu refused: status %u, trap %u at line %u\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(status), static_cast<uint32_t>(trap(running).kind), trap(running).position.line);
        }
        if (!reached)
        {
            break;
        }
        ended++;
    }
    printf("pyco-script-api-tests: a host's values: %u allocations of a run refused in turn\n", ended);
    PYCO_SCRIPT_CHECK(context, right && ended >= 2);
    PYCO_SCRIPT_CHECK(context, kit.calls > 0);
    destroy(running);
    destroy(program);
    destroy(compiler);
}

// ---- a program held to another host's functions --------------------------------------------------------------------

namespace
{
    // One host of a family: a function, a method, a property and a trap as the program was compiled with, but for what
    // `name` is given here in its place, or leaves out with a null signature. The property's signature is its value's
    // type, and `value=` its `set`.
    struct variant_t
    {
        const char *name;
        const char *signature;
        effect_t effect;
        uint32_t traps; // how many of `lost`, `refused`
        const char *difference;
    };
} // namespace

static host_t *_varied(test::context_t *context, const variant_t &variant)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    const host_trap_t traps[] = {add_trap(scene, "lost"), add_trap(scene, "refused")};
    const variant_t BASE[] = {
        {"near", "function(of scene.thing, &mutable found span[int], count int) (int, bool)", effect_t::writes, 1, nullptr},
        {"parsed", "function(text string) int or scene.level", effect_t::pure, 0, nullptr},
        {"child", "function(of scene.thing, name string) ?scene.thing", effect_t::reads, 0, nullptr},
        {"value", "int", effect_t::reads, 0, nullptr},
        {"each", "function(called function(int, &string) (int, bool), count int) int", effect_t::may_call_script, 0, nullptr},
    };
    for (const variant_t &base : BASE)
    {
        const variant_t &given = strcmp(base.name, variant.name) == 0 ? variant : base;
        if (given.signature == nullptr)
        {
            continue;
        }
        function_row_t row = _row(given.name, given.signature, given.effect);
        row.traps = traps;
        row.trap_count = given.traps;
        if (strcmp(base.name, "value") == 0)
        {
            char get[64] = {};
            char set[64] = {};
            snprintf(get, sizeof(get), "function(of scene.thing) %s", given.signature);
            snprintf(set, sizeof(set), "function(of scene.thing, to %s)", given.signature);
            PYCO_SCRIPT_CHECK(context, _property(scene, "value", get, strcmp(variant.name, "value=") == 0 ? nullptr : set));
            continue;
        }
        PYCO_SCRIPT_CHECK(context, strcmp(base.name, "child") == 0 ? add_method(scene, &row) : add_function(scene, &row));
    }
    host::close(&host->registry);
    return host;
}

void a_program_is_held_to_its_hosts_functions(test::context_t *context)
{
    // What a program calls of its host is there in the host it is given to, of the same signature, effect and traps,
    // or the first difference is said in one sentence; and what it never calls is no difference.
    static const char TEXT[] = "import scene\n\nexport main :: function(which int) int {\n    thing := scene.thing{}\n    found := [0, 0]\n    count, more := scene.near(thing, &mutable found, which)\n    thing.value = count\n"
                               "    child := thing.child(\"a\")\n    return count + thing.value + (if more then 1 else 0) + (if child == none then 1 else 0) + (scene.parsed(\"1\") ?? 0) +\n           scene.each(function(n int, &word string) (int, bool) { return n + word.length(), true }, 3)\n}\n";
    static const char *const NEAR = "function(of scene.thing, &mutable found span[int], count int) (int, bool)";
    const variant_t VARIANTS[] = {
        {"", nullptr, effect_t::writes, 0, ""},
        {"near", nullptr, effect_t::writes, 0, "scene.near: this host declares no such function"},
        {"near", "function(of scene.thing, &mutable found span[int], count int64) (int, bool)", effect_t::writes, 1,
         "scene.near: it is `function(scene.thing, &mutable span[int], int) (int, bool)`, and `function(of scene.thing, &mutable found span[int], count int64) (int, bool)` in this host"},
        {"near", "function(of scene.thing, &found span[int], count int) (int, bool)", effect_t::writes, 1,
         "scene.near: it is `function(scene.thing, &mutable span[int], int) (int, bool)`, and `function(of scene.thing, &found span[int], count int) (int, bool)` in this host"},
        {"near", "function(of scene.thing, &mutable found span[int], count int) int", effect_t::writes, 1,
         "scene.near: it is `function(scene.thing, &mutable span[int], int) (int, bool)`, and `function(of scene.thing, &mutable found span[int], count int) int` in this host"},
        {"near", "function(of scene.thing, &mutable found []int, count int) (int, bool)", effect_t::writes, 1,
         "scene.near: it is `function(scene.thing, &mutable span[int], int) (int, bool)`, and `function(of scene.thing, &mutable found []int, count int) (int, bool)` in this host"},
        {"near", NEAR, effect_t::writes, 0, "scene.near: it may raise `scene.lost`, and may not in this host"},
        {"near", NEAR, effect_t::writes, 2, "scene.near: it may raise `scene.refused` in this host, and might not when the program was compiled"},
        {"parsed", "function(text string) int or bool", effect_t::pure, 0, "scene.parsed: it is `function(string) int or scene.level`, and `function(text string) int or bool` in this host"},
        {"parsed", "function(text string) int or scene.level", effect_t::reads, 0, "scene.parsed: its effect is `pure`, and `reads` in this host"},
        {"child", "function(of scene.thing, name string) scene.thing", effect_t::reads, 0, "scene.thing.child: it is `function(scene.thing, string) ?scene.thing`, and `function(of scene.thing, name string) scene.thing` in this host"},
        {"value", nullptr, effect_t::writes, 0, "scene.thing.value: this host declares no such function"},
        {"value", "float", effect_t::reads, 0, "scene.thing.value: it is `function(scene.thing) int`, and `function(of scene.thing) float` in this host"},
        {"value=", nullptr, effect_t::writes, 0, "scene.thing.value's `set`: this host declares no such function"},
        // A function's own type: how it is passed each value, each value's type, its results and how many it has.
        {"each", "function(called function(int, string) (int, bool), count int) int", effect_t::may_call_script, 0,
         "scene.each: it is `function(function(int, &string) (int, bool), int) int`, and `function(called function(int, string) (int, bool), count int) int` in this host"},
        {"each", "function(called function(int, &[]int) (int, bool), count int) int", effect_t::may_call_script, 0,
         "scene.each: it is `function(function(int, &string) (int, bool), int) int`, and `function(called function(int, &[]int) (int, bool), count int) int` in this host"},
        {"each", "function(called function(int, &string) (int, int), count int) int", effect_t::may_call_script, 0,
         "scene.each: it is `function(function(int, &string) (int, bool), int) int`, and `function(called function(int, &string) (int, int), count int) int` in this host"},
        {"each", "function(called function(int, &string, int) bool, count int) int", effect_t::may_call_script, 0,
         "scene.each: it is `function(function(int, &string) (int, bool), int) int`, and `function(called function(int, &string, int) bool, count int) int` in this host"},
        {"each", "function(called int, count int) int", effect_t::may_call_script, 0, "scene.each: it is `function(function(int, &string) (int, bool), int) int`, and `function(called int, count int) int` in this host"},
    };
    host_t *host = _varied(context, VARIANTS[0]);
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {.host = host}, &program);
    text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
    destroy(host);
    for (const variant_t &variant : VARIANTS)
    {
        host_t *other = _varied(context, variant);
        text_t errors = host_errors(other);
        printf("%.*s", static_cast<int>(errors.length), errors.data);
        const host::declarations_t declared = host::declarations(&other->registry);
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        host::held_t held = host::held_against(&program->verified, &declared, context->allocator, &difference);
        bool right = held == (variant.difference[0] == 0 ? host::held_t::alike : host::held_t::different) && core::equal(core::view(&difference), core::text(variant.difference));
        if (!right)
        {
            printf("%s: held %u, `%.*s`\n", variant.name, static_cast<uint32_t>(held), static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&difference.bytes);
        destroy(other);
    }
    destroy(program);
    destroy(compiler);
}

// ---- what a handle names (AQ714) ------------------------------------------------------------------------------------

namespace
{
    // The handles a game keeps in its globals, which each host it makes fills in anew.
    struct globals_t
    {
        host_type_t texts;
        host_type_t things;
        host_trap_t lost;
        host_trap_t refused;
    };
} // namespace

static globals_t _globals;

// `names(which int) []string`: two texts; or, of 1 and 2, the traps `lost` and `refused`.
static void _names(host_call_t *call, void *)
{
    int32_t which = argument(call, 0, value_type_t::int32).int32;
    string_t made[2] = {};
    array_t<string_t> all = {};
    if (which != 0)
    {
        raise(call, which == 1 ? _globals.lost : _globals.refused);
    }
    if (make_text(call, {.data = "a first name of a length", .length = 24}, &made[0]) && make_text(call, {.data = "a second name of a length", .length = 25}, &made[1]) && make_array(call, _globals.texts, made, 2, sizeof(string_t), &all))
    {
        give_bytes(call, 0, &all, sizeof(all));
    }
}

// `things(count int) []thing`
static void _things(host_call_t *call, void *)
{
    const thing_t made[3] = {{7}, {8}, {9}};
    array_t<thing_t> all = {};
    if (make_array(call, _globals.things, made, 3, sizeof(thing_t), &all))
    {
        give_bytes(call, 0, &all, sizeof(all));
    }
}

// A host with both functions, its types and its traps in the order `order` gives.
static host_t *_ordered(test::context_t *context, uint32_t order)
{
    module_t scene = {};
    host_t *host = _made(context, &scene);
    for (uint32_t at = 0; at < 4; at++)
    {
        switch ((at + order) % 4)
        {
        case 0:
            PYCO_SCRIPT_CHECK(context, _type(host, _written("[]string"), &_globals.texts));
            break;
        case 1:
            PYCO_SCRIPT_CHECK(context, _type(host, _written("[]scene.thing"), &_globals.things));
            break;
        case 2:
            _globals.lost = add_trap(scene, "lost");
            break;
        default:
            _globals.refused = add_trap(scene, "refused");
            break;
        }
    }
    const host_trap_t traps[] = {_globals.refused, _globals.lost};
    function_row_t row = _row("names", "function(which int) []string");
    row.called = _names;
    row.traps = traps;
    row.trap_count = 2;
    PYCO_SCRIPT_CHECK(context, add_function(scene, &row));
    row = _row("things", "function(count int) []scene.thing");
    row.called = _things;
    PYCO_SCRIPT_CHECK(context, add_function(scene, &row) && is_valid(host));
    return host;
}

static program_t *_compiled_with(test::context_t *context, host_t *host, const char *text)
{
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, {.host = host}, &program);
    text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

void a_handle_names_by_name(test::context_t *context)
{
    // AQ714: a reload. Each program outlives its host, the next host stands where that one stood as often as not, with
    // its types and its traps in another order, and its handles in the globals the functions read. Every program still
    // makes what its functions say, and raises the trap they name.
    static const char TEXT[] = "import scene\n\nexport main :: function(which int) int {\n    names := scene.names(which)\n    things := scene.things(3)\n    if things[2] == (scene.thing{}) {\n        return 0\n    }\n    return names[0].length() + names[1].length() * 10 + things.length() * 1000\n}\n";
    program_t *programs[4] = {};
    for (uint32_t order = 0; order < 4; order++)
    {
        host_t *host = _ordered(context, order);
        programs[order] = _compiled_with(context, host, TEXT);
        destroy(host);
        context_t *running = create_context();
        PYCO_SCRIPT_REQUIRE(context, running != nullptr && programs[order] != nullptr);
        for (uint32_t earlier = 0; earlier <= order; earlier++)
        {
            const parameter_t which = {.type = value_type_t::int32, .mode = parameter_mode_t::value};
            const value_type_t gives = value_type_t::int32;
            function_t main = find(programs[earlier], {.data = "main", .length = 4}, {.parameters = &which, .parameter_count = 1, .results = &gives, .result_count = 1});
            for (int32_t given = 0; given < 3; given++)
            {
                const value_t argument = {.type = value_type_t::int32, .as = {.int32 = given}};
                value_t result = {};
                call_status_t status = call(running, main, &argument, 1, &result, 1);
                bool right = given == 0 ? status == call_status_t::returned && result.as.int32 == 3274 : status == call_status_t::trapped && same_text(trap(running).name, given == 1 ? "scene.lost" : "scene.refused");
                if (!right)
                {
                    text_t message = trap_message(running);
                    printf("program %u under host %u, %d: status %u, %d, %.*s\n", earlier, order, given, static_cast<uint32_t>(status), result.as.int32, static_cast<int>(message.length), message.data);
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
        }
        destroy(running);
    }
    for (program_t *program : programs)
    {
        destroy(program);
    }
    // Two names of one hash, which no text is known to have, planted: the second is refused, a type and a trap.
    module_t scene = {};
    host_t *host = _made(context, &scene);
    add_trap(scene, "lost");
    PYCO_SCRIPT_CHECK(context, core::insert(&host->registry.type_hashes, bytecode::name_hash(core::text("scene.other")), 0u) && core::insert(&host->registry.trap_hashes, bytecode::name_hash(core::text("scene.gone")), 0u));
    refusing_t refusing = {.context = context, .host = host, .read = 0};
    REFUSES(add_handle<other_t>(scene, "other"), "a type `scene.other`: its name has the hash of `bool`, and each is known by it alone: give one of them another name");
    REFUSES(add_trap(scene, "gone")._name != 0, "a trap `scene.gone`: its name has the hash of `lost`, and each is known by it alone: give one of them another name");
    destroy(host);
}

// ---- an element written (AQ715) -------------------------------------------------------------------------------------

// `rename(&mutable names span[string], at int, other int)`: one string made, put at both; `names` is of any of the
// three kinds a script lends.
static void _rename(host_call_t *call, void *)
{
    string_t made = {};
    if (make_text(call, {.data = "a name the host wrote", .length = 21}, &made))
    {
        write_element(call, 0, static_cast<uint32_t>(argument(call, 1, value_type_t::int32).int32), &made, sizeof(made));
        write_element(call, 0, static_cast<uint32_t>(argument(call, 2, value_type_t::int32).int32), &made, sizeof(made));
        return;
    }
    raise_out_of_memory(call);
}

// `given_first(&mutable names []string) []string`: the names as they were, and then the first of them another.
static void _given_first(host_call_t *call, void *)
{
    give_bytes(call, 0, argument_bytes(call, 0, sizeof(array_t<string_t>)), sizeof(array_t<string_t>));
    string_t made = {};
    if (!make_text(call, {.data = "another", .length = 7}, &made))
    {
        raise_out_of_memory(call);
        return;
    }
    write_element(call, 0, 0, &made, sizeof(made));
}

// `relisted(&mutable lists span[[]int])`: each list the one before it, and the first a new one.
static void _relisted(host_call_t *call, void *data)
{
    span_t<array_t<int32_t>> lists = {};
    memcpy(&lists, argument_bytes(call, 0, sizeof(lists)), sizeof(lists));
    for (uint32_t at = lists.count; at > 1; at--)
    {
        write_element(call, 0, at - 1, &lists.first[at - 2], sizeof(array_t<int32_t>));
    }
    const int32_t numbers[] = {7, 8};
    array_t<int32_t> made = {};
    if (make_array(call, *static_cast<const host_type_t *>(data), numbers, 2, sizeof(int32_t), &made))
    {
        write_element(call, 0, 0, &made, sizeof(made));
        return;
    }
    raise_out_of_memory(call);
}

// `marked(which int, &mutable flags span[bool], &mutable numbers []int, &fixed span[string])`, and how it breaks.
static void _marked(host_call_t *call, void *)
{
    const uint8_t two = 2;
    const uint8_t one = 1;
    const int32_t nine = 9;
    const string_t none = {};
    switch (argument(call, 0, value_type_t::int32).int32)
    {
    case 0:
        write_element(call, 1, 1, &one, 1);
        write_element(call, 2, 2, &nine, 4);
        break;
    case 1:
        write_element(call, 1, 0, &two, 1);
        break;
    case 2:
        write_element(call, 1, 2, &one, 1);
        break;
    case 3:
        write_element(call, 2, 3, &nine, 4);
        break;
    case 4:
        write_element(call, 2, 0, &one, 1);
        break;
    case 5:
        write_element(call, 3, 0, &none, sizeof(none));
        break;
    case 6:
        write_element(call, 0, 0, &nine, 4);
        break;
    default:
        write_element(call, 9, 0, &nine, 4);
        break;
    }
}

void a_hosts_function_writes_an_element(test::context_t *context)
{
    // A string and an array put over an element of a span of an array, of a fixed array and of a slice, and of an array
    // and a fixed array lent whole: the old element's only count let go, one string in two elements, a variable that
    // shared the array left as it was, nothing leaked; and each thing asked that can't be, a breach.
    module_t scene = {};
    host_t *host = _made(context, &scene);
    host_type_t numbers = {};
    bool offered = _type(host, _written("[]int"), &numbers);
    static const char *const LENT[][2] = {{"rename", "function(&mutable names span[string], at int, other int)"}, {"rename_all", "function(&mutable names []string, at int, other int)"}, {"rename_three", "function(&mutable names [3]string, at int, other int)"}};
    for (const char *const(&lent)[2] : LENT)
    {
        function_row_t row = _row(lent[0], lent[1]);
        row.called = _rename;
        offered = add_function(scene, &row) && offered;
    }
    function_row_t row = _row("relisted", "function(&mutable lists span[[]int])");
    row.called = _relisted;
    row.function_data = &numbers;
    offered = add_function(scene, &row) && offered;
    row = _row("given_first", "function(&mutable names []string) []string");
    row.called = _given_first;
    offered = add_function(scene, &row) && offered;
    row = _row("marked", "function(which int, &mutable flags span[bool], &mutable numbers []int, &kept span[string])");
    row.called = _marked;
    offered = add_function(scene, &row) && offered;
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    static const char TEXT[] = R"(import scene

show :: function(&names span[string]) int {
    sum := 0
    for name in names {
        sum = sum * 100 + name.length()
    }
    return sum
}

export strings :: function(n int) (int, int, int, int, int) {
    first := ["one {n}", "two of {n}", "three is {n}"]
    kept := first
    scene.rename(&mutable first, 0, 2)
    three := [3]string{}
    three[1] = "fixed {n}"
    scene.rename(&mutable three, 1, 1)
    scene.rename(&mutable first[1 ..< 3], 0, 0)
    all := kept
    scene.rename_all(&mutable all, 2, 1)
    scene.rename_three(&mutable three, 0, 2)
    return show(first), show(kept), show(three), show(all), show([kept[0], first[0]])
}

export lists :: function(n int) (int, int, int, int, int) {
    held := [[n, 1, 2], [n, 3], [n, 4, 5, 6]]
    kept := held
    scene.relisted(&mutable held)
    return held[0].length() * 100 + held[1].length() * 10 + held[2].length(), held[1][0], held[0][1], kept[2].length(), kept[0][2]
}

export given :: function(n int) (int, int, int, int, int) {
    names := ["one {n}", "two of {n}"]
    old := scene.given_first(&mutable names)
    again := scene.given_first(&mutable old)
    return show(names), show(old), show(again), 0, 0
}

export marks :: function(which int) (int, int, int, int, int) {
    flags := [false, false]
    numbers := [1, 2, 3]
    kept := numbers
    scene.marked(which, &mutable flags, &mutable numbers, ["text"])
    return (if flags[1] then 1 else 0), numbers[2], kept[2], 0, 0
}
)";
    program_t *program = _compiled_with(context, host, TEXT);
    destroy(host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    struct ending_t
    {
        const char *name;
        int32_t given;
        int32_t gives[5];
        const char *broken; // the breach it ends by, null for none
    };
    const ending_t ENDINGS[] = {
        {"strings", 5, {212121, 50810, 212121, 52121, 521}, nullptr},
        {"lists", 5, {232, 5, 8, 4, 2}, nullptr},
        {"given", 5, {708, 708, 508, 0, 0}, nullptr},
        {"marks", 0, {1, 9, 3, 0, 0}, nullptr},
        {"marks", 1, {}, "scene.marked left a value its type doesn't have in argument 1, `flags`"},
        {"marks", 2, {}, "scene.marked wrote past the last element of argument 1, `flags`"},
        {"marks", 3, {}, "scene.marked wrote past the last element of argument 2, `numbers`"},
        {"marks", 4, {}, "scene.marked read argument 2, `numbers`, as another type than its own"},
        {"marks", 5, {}, "scene.marked read argument 3, `kept`, as another type than its own"},
        {"marks", 6, {}, "scene.marked read argument 0, `which`, as another type than its own"},
        {"marks", 7, {}, "scene.marked read argument 9 as another type than its own"},
        {"strings", 12345, {212121, 91214, 212121, 92121, 921}, nullptr},
    };
    context_t *running = create_context();
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    const parameter_t number = {.type = value_type_t::int32, .mode = parameter_mode_t::value};
    const value_type_t FIVE[5] = {value_type_t::int32, value_type_t::int32, value_type_t::int32, value_type_t::int32, value_type_t::int32};
    uint32_t refusals = 0;
    for (const ending_t &ending : ENDINGS)
    {
        function_t function = find(program, {.data = ending.name, .length = static_cast<uint32_t>(strlen(ending.name))}, {.parameters = &number, .parameter_count = 1, .results = FIVE, .result_count = 5});
        const value_t given = {.type = value_type_t::int32, .as = {.int32 = ending.given}};
        // Whole, and then with each allocation of the run refused in turn, which ends it `out_of_memory` and no other
        // way: an array whose storage could not be made its own is written nowhere in silence.
        for (uint64_t refused = 0; refused < 200; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
            value_t results[5] = {};
            call_status_t status = call(running, function, &given, 1, results, 5, {.run_allocator = core::allocator_of(&tracking), .step_budget = 0});
            bool reached = core::refused_count(&tracking) > 0;
            text_t message = trap_message(running);
            bool right = reached ? status == call_status_t::trapped && trap(running).kind == trap_kind_t::out_of_memory : ending.broken != nullptr ? status == call_status_t::broken_promise && same_text(message, ending.broken)
                                                                                                                                                  : status == call_status_t::returned;
            for (uint32_t at = 0; at < 5 && !reached && ending.broken == nullptr; at++)
            {
                right = right && results[at].as.int32 == ending.gives[at];
            }
            right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
            core::destroy(&tracking);
            if (!right)
            {
                printf("%s(%d), allocation %llu refused: status %u, %d, %d, %d, %d, %d %.*s\n", ending.name, ending.given, static_cast<unsigned long long>(refused), static_cast<uint32_t>(status), results[0].as.int32, results[1].as.int32, results[2].as.int32,
                       results[3].as.int32, results[4].as.int32, static_cast<int>(message.length), message.data);
            }
            PYCO_SCRIPT_CHECK(context, right);
            refusals += reached ? 1 : 0;
            if (!right || (refused > 0 && !reached))
            {
                break;
            }
        }
    }
    printf("pyco-script-api-tests: an element written: %u allocations refused in turn\n", refusals);
    PYCO_SCRIPT_CHECK(context, refusals > 10);
    destroy(running);
    destroy(program);
}

// ---- another file's own type of one name
// -----------------------------------------------------------------------------

// `other_spots() []other_spot`, of this file's `spot_t`, which C++ calls what it calls typed_tests.cpp's.
static host_type_t _other_spots_type;

static array_t<spot_t> _other_spots(host_call_t *call)
{
    const spot_t made = {};
    array_t<spot_t> spots = {};
    if (!make_array(call, _other_spots_type, &made, 1, sizeof(spot_t), &spots))
    {
        raise_out_of_memory(call);
    }
    return spots;
}

bool offer_another_spot(module_t scene)
{
    const shared_type_t type = _written("[]scene.other_spot");
    bool declared = add_type(scene, "other_spot", {field("x", &spot_t::x), field("y", &spot_t::y)});
    _other_spots_type = type_of(scene._host, &type);
    return declared && add_function(scene, "other_spots", _other_spots);
}
