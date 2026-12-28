// tests/api/range_tests.cpp - what an entry is lent beside what it writes (docs/language/20, "What an entry is given",
// plans/007-boundary 03-2 section 5): the call's ranges against a map of the host's bytes, which counts who reads and
// who writes each, at up to 40 values a call; and the same for an entry inside another, against what that one holds
// and what the script lent to the host's function between them.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct spot_t
    {
        int32_t x;
        int32_t y;
    };

    // How a value of a drawn function crosses.
    enum class lent_t : uint32_t
    {
        by_value = 0,
        read,
        written,
        read_span,
        written_span,
        number_written,
        result,
        number_result,
    };

    constexpr uint32_t _LENT_KINDS = 8;
    constexpr uint32_t _VALUES_MOST = 40;
    constexpr uint32_t _FUNCTIONS = 12;
    constexpr uint32_t _FEW = 6; // from it on, functions of 2 to 5 values, which an entry inside another calls
    constexpr uint32_t _WORDS = 1024; // the host's memory, which every value is given from

    struct drawn_t
    {
        lent_t kinds[_VALUES_MOST];
        uint32_t count;
        function_t found;
    };

    // One value's part of the host's memory, in words.
    struct part_t
    {
        uint32_t first;
        uint32_t count;
        bool writes;
    };

    // What is lent and written of each word, as an entry's values say.
    struct bytes_map_t
    {
        uint8_t reads[_WORDS];
        uint8_t writes[_WORDS];
    };

    // A host's function that starts an entry drawn for it.
    struct inside_t
    {
        test::random_t *random;
        const drawn_t *functions;
        const bytes_map_t *held;     // the outer entry's
        const part_t *written; // what the script lent it by `&mutable` and by `&`
        const part_t *read;
        uint32_t wrong;
        uint32_t refused;
        uint32_t ran;
    };
} // namespace

static int32_t _memory[_WORDS];

static const char HEAD[] = "import scene\n\nspot :: struct { x int, y int }\n\n"
                           "outer :: function(&mutable a scene.spot, &b scene.spot, &mutable c span[spot], &d span[spot], e scene.spot) {\n    scene.start(&mutable a, b)\n}\n\n";

static const char *_type_of(lent_t kind)
{
    static const char *const TYPES[_LENT_KINDS] = {"spot", "spot", "spot", "span[spot]", "span[spot]", "int", "spot", "int"};
    return TYPES[static_cast<uint32_t>(kind)];
}

static bool _is_result(lent_t kind)
{
    return kind == lent_t::result || kind == lent_t::number_result;
}

static bool _writes(lent_t kind)
{
    return kind == lent_t::written || kind == lent_t::written_span || kind == lent_t::number_written || _is_result(kind);
}

// `function(&mutable a0 spot, a1 spot) (int, spot)`: parameters in their order, then the results in theirs.
static bool _signature(core::string_builder_t *out, const drawn_t &drawn)
{
    bool kept = core::append(out, core::text("function("));
    bool several = drawn.count > 1 && _is_result(drawn.kinds[drawn.count - 2]);
    uint32_t results = 0;
    for (uint32_t index = 0; index < drawn.count && kept; index++)
    {
        lent_t kind = drawn.kinds[index];
        if (_is_result(kind))
        {
            kept = core::append(out, core::text(results++ > 0 ? ", " : several ? ") (" : ") "));
        }
        else
        {
            kept = core::append(out, core::text(index == 0 ? "" : ", ")) && core::append(out, core::text(kind == lent_t::by_value ? "" : _writes(kind) ? "&mutable " : "&")) && core::append_byte(out, 'a') && core::append_unsigned(out, index) && core::append_byte(out, ' ');
        }
        kept = kept && core::append(out, core::text(_type_of(kind)));
    }
    return kept && core::append(out, core::text(several ? ")" : ""));
}

static program_t *_drawn_program(test::context_t *context, test::random_t *random, host_t *host, drawn_t *functions)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = core::append(&text, core::text(HEAD));
    for (uint32_t which = 0; which < _FUNCTIONS && kept; which++)
    {
        drawn_t &drawn = functions[which];
        drawn = {.kinds = {}, .count = which == 0 ? _VALUES_MOST : 2 + test::below(random, which < _FEW ? _VALUES_MOST - 1 : 4), .found = {}};
        uint32_t results = 1 + test::below(random, drawn.count < 6 ? 1 : 5);
        for (uint32_t index = 0; index < drawn.count; index++)
        {
            bool result = index >= drawn.count - results;
            drawn.kinds[index] = static_cast<lent_t>(result ? static_cast<uint32_t>(lent_t::result) + test::below(random, 2) : test::below(random, static_cast<uint32_t>(lent_t::result)));
        }
        kept = core::append(&text, core::text("drawn_")) && core::append_unsigned(&text, which) && core::append(&text, core::text(" :: ")) && _signature(&text, drawn) && core::append(&text, core::text(" {\n    return "));
        for (uint32_t index = drawn.count - results; index < drawn.count && kept; index++)
        {
            kept = core::append(&text, core::text(index == drawn.count - results ? "" : ", ")) && core::append(&text, core::text(drawn.kinds[index] == lent_t::result ? "spot{}" : "0"));
        }
        kept = kept && core::append(&text, core::text("\n}\n"));
    }
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    compiled_t compiled = kept ? compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, options, &program) : compiled_t::none;
    for (uint32_t index = 0; index < diagnostic_count(compiler) && compiled != compiled_t::compiled; index++)
    {
        text_t said = diagnostic(compiler, index).message;
        printf("%s%.*s\n", index == 0 ? text.bytes.data : "", static_cast<int>(said.length), said.data);
    }
    destroy(compiler);
    for (uint32_t which = 0; which < _FUNCTIONS && compiled == compiled_t::compiled; which++)
    {
        char name[16];
        snprintf(name, sizeof(name), "drawn_%u", which);
        core::clear(&text);
        const char *signature = _signature(&text, functions[which]) ? core::c_string(&text) : nullptr;
        functions[which].found = find(program, name, signature);
        PYCO_SCRIPT_CHECK(context, functions[which].found._program == program);
    }
    core::destroy(&text);
    return program;
}

static void _mark(bytes_map_t *map, const part_t &part)
{
    for (uint32_t word = part.first; word < part.first + part.count; word++)
    {
        uint8_t &count = part.writes ? map->writes[word] : map->reads[word];
        count++;
    }
}

// Whether no word is written by one value and lent to another.
static bool _is_apart(const bytes_map_t &map)
{
    bool apart = true;
    for (uint32_t word = 0; word < _WORDS; word++)
    {
        apart = apart && map.writes[word] <= 1 && (map.writes[word] == 0 || map.reads[word] == 0);
    }
    return apart;
}

static bool _meets(const part_t &one, const part_t &other)
{
    return one.count > 0 && other.count > 0 && one.first < other.first + other.count && other.first < one.first + one.count;
}

// Whether an entry inside another may have `part`, by what that one holds and was lent on (T6).
static bool _is_free(const inside_t &inside, const part_t &part)
{
    const part_t *const both[] = {inside.written, inside.read};
    for (const part_t *lent : both)
    {
        if (_meets(part, *lent))
        {
            return part.first >= lent->first && part.first + part.count <= lent->first + lent->count && (lent->writes || !part.writes);
        }
    }
    bool free = true;
    for (uint32_t word = part.first; word < part.first + part.count; word++)
    {
        free = free && inside.held->writes[word] == 0 && (!part.writes || inside.held->reads[word] == 0);
    }
    return free;
}

// A drawn function called with each value from a drawn place of the host's memory, `most` words of it, and whether it
// ran just when the map says it may. `inside` is what it stands in, or null.
static bool _asks(test::random_t *random, context_t *running, const drawn_t &drawn, uint32_t most, const inside_t *inside, bool *ran)
{
    bytes_map_t map = {};
    argument_t values[_VALUES_MOST] = {};
    span_t<spot_t> spans[_VALUES_MOST] = {};
    bool free = true;
    for (uint32_t index = 0; index < drawn.count; index++)
    {
        lent_t kind = drawn.kinds[index];
        bool span = kind == lent_t::read_span || kind == lent_t::written_span;
        bool number = kind == lent_t::number_written || kind == lent_t::number_result;
        uint32_t words = span ? 2 * test::below(random, 5) : number ? 1 : 2;
        part_t part = {.first = test::below(random, most - words + 1), .count = words, .writes = _writes(kind)};
        // Half of what an entry inside another is given stands on or beside what the script lent.
        if (inside != nullptr && test::below(random, 2) == 0)
        {
            const part_t *lent = test::below(random, 2) == 0 ? inside->written : inside->read;
            part.first = lent->first + test::below(random, lent->count + 1);
        }
        void *at = &_memory[part.first];
        spans[index] = {.first = static_cast<spot_t *>(at), .count = words / 2, .stride = sizeof(spot_t)};
        values[index] = {.address = span ? static_cast<const void *>(&spans[index]) : at, .size = static_cast<uint32_t>(span ? sizeof(spans[index]) : number ? sizeof(int32_t) : sizeof(spot_t)), .kind = argument_kind_t::value};
        if (kind != lent_t::by_value)
        {
            _mark(&map, part);
            free = free && (inside == nullptr || _is_free(*inside, part));
        }
    }
    bool may = free && _is_apart(map);
    call_status_t status = call(running, drawn.found, values, drawn.count);
    *ran = status == call_status_t::returned;
    bool right = status == (may ? call_status_t::returned : call_status_t::mismatched);
    if (!right)
    {
        text_t said = trap_message(running);
        printf("%u values from %u words: status %u, the map says %s: `%.*s`\n", drawn.count, most, static_cast<uint32_t>(status), may ? "apart" : "not", static_cast<int>(said.length), said.data);
    }
    return right;
}

static void _start(host_call_t *call, void *)
{
    inside_t *inside = static_cast<inside_t *>(user_data(call));
    for (uint32_t turn = 0; turn < 8; turn++)
    {
        bool ran = false;
        uint32_t which = _FEW + test::below(inside->random, _FUNCTIONS - _FEW);
        inside->wrong += _asks(inside->random, context_of(call), inside->functions[which], _WORDS, inside, &ran) ? 0 : 1;
        inside->ran += ran ? 1 : 0;
        inside->refused += ran ? 0 : 1;
    }
}

void an_entrys_ranges_are_apart_as_their_bytes_are(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t start = {.name = "start", .signature = "function(&mutable a scene.spot, &b scene.spot)", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _start, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_CHECK(context, add_type(scene, "spot", {field("x", &spot_t::x), field("y", &spot_t::y)}) && add_function(scene, &start) && is_valid(host));
    drawn_t functions[_FUNCTIONS] = {};
    program_t *program = _drawn_program(context, &random, host, functions);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = create_context({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    uint32_t outcomes[2] = {};
    bool right = true;
    for (uint32_t turn = 0; turn < 3000 && right; turn++)
    {
        // As much memory as makes about half of the calls meet themselves, and more.
        const drawn_t &drawn = functions[test::below(&random, _FUNCTIONS)];
        const uint32_t MOST[] = {16, 128, _WORDS};
        bool ran = false;
        right = _asks(&random, running, drawn, MOST[test::below(&random, 3)], nullptr, &ran);
        PYCO_SCRIPT_CHECK(context, right);
        outcomes[ran ? 1 : 0]++;
    }
    destroy(running);
    // An entry that holds parts of the memory of every kind, and lends two of them on.
    bytes_map_t held = {};
    part_t lent[2] = {};
    inside_t inside = {.random = &random, .functions = functions, .held = &held, .written = &lent[0], .read = &lent[1], .wrong = 0, .refused = 0, .ran = 0};
    running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = &inside});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    function_t outer = find(program, "outer", "function(&mutable a scene.spot, &b scene.spot, &mutable c span[spot], &d span[spot], e scene.spot)");
    for (uint32_t turn = 0; turn < 200 && inside.wrong == 0; turn++)
    {
        // Each in a quarter of its own, so the outer entry itself is always one that runs.
        const uint32_t quarter = _WORDS / 4;
        part_t parts[4] = {};
        held = {};
        for (uint32_t index = 0; index < 4; index++)
        {
            uint32_t words = index < 2 ? 2 : 2 * test::below(&random, 20);
            parts[index] = {.first = index * quarter + test::below(&random, quarter - words + 1), .count = words, .writes = index % 2 == 0};
            _mark(&held, parts[index]);
        }
        lent[0] = parts[0];
        lent[1] = parts[1];
        const span_t<spot_t> spans[] = {{.first = reinterpret_cast<spot_t *>(&_memory[parts[2].first]), .count = parts[2].count / 2, .stride = sizeof(spot_t)}, {.first = reinterpret_cast<spot_t *>(&_memory[parts[3].first]), .count = parts[3].count / 2, .stride = sizeof(spot_t)}};
        const argument_t values[] = {{.address = &_memory[parts[0].first], .size = sizeof(spot_t), .kind = argument_kind_t::value},
                                     {.address = &_memory[parts[1].first], .size = sizeof(spot_t), .kind = argument_kind_t::value},
                                     {.address = &spans[0], .size = sizeof(spans[0]), .kind = argument_kind_t::value},
                                     {.address = &spans[1], .size = sizeof(spans[1]), .kind = argument_kind_t::value},
                                     {.address = &_memory[parts[0].first], .size = sizeof(spot_t), .kind = argument_kind_t::value}};
        PYCO_SCRIPT_CHECK(context, call(running, outer, values, 5) == call_status_t::returned);
    }
    printf("pyco-script-api-tests: drawn ranges: %u calls apart and %u not; inside another entry %u and %u\n", outcomes[1], outcomes[0], inside.ran, inside.refused);
    PYCO_SCRIPT_CHECK(context, inside.wrong == 0 && inside.ran > 20 && inside.refused > 20 && outcomes[0] > 100 && outcomes[1] > 100);
    destroy(running);
    destroy(program);
    destroy(host);
}
