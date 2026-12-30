// tests/api/batch_tests.cpp - one function over many elements of its host's memory (docs/language/20, "Batches",
// plans/007-boundary 04): a batch held to the loop of calls it stands for, over drawn functions, memory and strides;
// what it may lie over, against a map of the host's bytes; what it is refused for; and where it ends.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    // The types that cross here, none with a count: each with two ways to make one of others, `$` and `@` two values in
    // reach.
    struct kind_t
    {
        const char *type;
        uint32_t size;
        uint32_t alignment;
        const char *constant;
        const char *made[2];
    };

    constexpr uint32_t _MEMORY = 1u << 18;
    constexpr uint32_t _PARAMETERS_MOST = 7; // `id` the first
    constexpr uint32_t _RESULTS_MOST = 3;
    constexpr uint32_t _FUNCTIONS = 10; // in one program
    constexpr uint32_t _ELEMENTS_MOST = 260;

    struct crossed_t
    {
        uint32_t kind; // among KINDS
        uint32_t mode; // by value, by `&`, by `&mutable`; a result's 2
        bool spanned;
    };
    struct drawn_t
    {
        crossed_t values[_PARAMETERS_MOST + _RESULTS_MOST];
        uint32_t parameters;
        uint32_t results;
        uint32_t traps_at; // the element that divides by zero, or past them all
        function_t found;
    };

    // What a host's function was told, in order.
    struct log_t
    {
        uint64_t hash;
        uint32_t count;
    };
} // namespace

static const kind_t KINDS[] = {
    {"int", 4, 4, "7", {"($ + @) % 1000", "$ % 13 + 3"}},
    {"bool", 1, 1, "true", {"$ != @", "!$"}},
    {"int8", 1, 1, "int8(5)", {"$", "int8(-7)"}},
    {"uint64", 8, 8, "uint64(9000000000)", {"$ % uint64(977) + @ % uint64(31)", "@"}},
    {"float", 4, 4, "1.5", {"$ * 0.5 + @", "@ - 1.0"}},
    {"float64", 8, 8, "float64(2.25)", {"$ * float64(0.5) + @", "@"}},
    {"vec3", 12, 4, "vec3(1.0, 2.0, 3.0)", {"$ + @ * 0.5", "@"}},
    {"vec4", 16, 4, "vec4(1.0, 0.0, 2.0, 0.0)", {"$ * 0.25 + @", "$"}},
    {"mat4", 64, 4, "mat4{}", {"$ * 0.5", "@"}},
    {"tag", 4, 4, "tag.high", {"$", "tag.low"}},
    {"spot", 8, 4, "spot { .count = 4 }", {"spot { .x = $.x + 1.0, .count = @.count % 100 + 1 }", "@"}},
    {"?int", 8, 4, "none", {"$", "@"}},
    {"[3]int", 12, 4, "[4, 5, 6]", {"$", "[@[2], $[0] % 50, 1]"}},
    {"wide", 80, 8, "wide { .on = true }", {"wide { .at = $.at, .on = !@.on, .sum = $.sum * float64(0.5) }", "@"}},
};
constexpr uint32_t _KINDS = PYCO_SCRIPT_COUNT_OF(KINDS);

static const char DECLARED[] = "import scene\n\ntag :: enum { low, high = 7 }\nspot :: struct { x float, count int }\nwide :: struct { at mat4, on bool, sum float64 }\n\n";

// A value of a kind that its type has, small enough for its arithmetic.
static void _put(test::random_t *random, uint32_t kind, uint8_t *at)
{
    float32_t numbers[16];
    for (float32_t &number : numbers)
    {
        number = static_cast<float32_t>(test::below(random, 64)) * 0.25f;
    }
    int32_t whole[3] = {static_cast<int32_t>(test::below(random, 900)), static_cast<int32_t>(test::below(random, 900)), static_cast<int32_t>(test::below(random, 900))};
    const float64_t doubled = static_cast<float64_t>(numbers[0]);
    const uint64_t large = test::next(random) >> 8;
    const uint8_t on = static_cast<uint8_t>(test::below(random, 2));
    switch (kind)
    {
    case 1:
        *at = on;
        return;
    case 2:
        *at = static_cast<uint8_t>(whole[0]);
        return;
    case 3:
        memcpy(at, &large, sizeof(large));
        return;
    case 5:
        memcpy(at, &doubled, sizeof(doubled));
        return;
    case 9:
        whole[0] = on != 0 ? 7 : 0;
        memcpy(at, whole, sizeof(int32_t));
        return;
    case 10:
        memcpy(at, numbers, sizeof(float32_t));
        memcpy(at + 4, whole, sizeof(int32_t));
        return;
    case 11:
        memcpy(at, whole, sizeof(int32_t));
        at[4] = on;
        return;
    case 0:
    case 12:
        memcpy(at, whole, KINDS[kind].size);
        return;
    case 13:
        memcpy(at, numbers, 64);
        at[64] = on;
        memcpy(at + 72, &doubled, sizeof(doubled));
        return;
    default:
        memcpy(at, numbers, KINDS[kind].size);
        return;
    }
}

static bool _append(core::string_builder_t *out, const char *text)
{
    return core::append(out, core::text(text));
}

// The name of a parameter of the kind whose value is right to read, or its constant.
static void _source(test::random_t *random, const drawn_t &drawn, uint32_t kind, char *name, uint32_t capacity)
{
    uint32_t from = test::below(random, drawn.parameters);
    for (uint32_t turn = 0; turn < drawn.parameters; turn++)
    {
        uint32_t index = (from + turn) % drawn.parameters;
        if (drawn.values[index].kind == kind)
        {
            snprintf(name, capacity, index == 0 ? "id" : "p%u", index);
            return;
        }
    }
    snprintf(name, capacity, "%s", KINDS[kind].constant);
}

static bool _made(core::string_builder_t *out, test::random_t *random, const drawn_t &drawn, uint32_t kind)
{
    char names[2][64];
    _source(random, drawn, kind, names[0], sizeof(names[0]));
    _source(random, drawn, kind, names[1], sizeof(names[1]));
    bool kept = true;
    for (const char *at = KINDS[kind].made[test::below(random, 2)]; *at != 0 && kept; at++)
    {
        kept = *at == '$' ? _append(out, names[0]) : *at == '@' ? _append(out, names[1]) : core::append_byte(out, *at);
    }
    return kept;
}

// A function of an element's number, up to six values more and up to three results: it keeps a string of its own, tells
// the host, writes what it may, and may divide by zero at one element.
static bool _draw(core::string_builder_t *out, test::random_t *random, drawn_t *drawn, uint32_t number)
{
    *drawn = {};
    drawn->values[0] = {.kind = 0, .mode = 0, .spanned = true};
    drawn->parameters = 1 + test::below(random, _PARAMETERS_MOST);
    drawn->results = test::below(random, _RESULTS_MOST + 1);
    drawn->traps_at = test::below(random, 3) == 0 ? test::below(random, _ELEMENTS_MOST) : UINT32_MAX;
    for (uint32_t index = 1; index < drawn->parameters + drawn->results; index++)
    {
        bool result = index >= drawn->parameters;
        drawn->values[index] = {.kind = test::below(random, _KINDS), .mode = result ? 2 : test::below(random, 3), .spanned = result || test::below(random, 4) != 0};
    }
    static const char *const MODES[] = {"", "&", "&mutable "};
    char text[160];
    snprintf(text, sizeof(text), "f%u :: function(id int", number);
    bool kept = _append(out, text);
    for (uint32_t index = 1; index < drawn->parameters; index++)
    {
        snprintf(text, sizeof(text), ", %sp%u %s", MODES[drawn->values[index].mode], index, KINDS[drawn->values[index].kind].type);
        kept = kept && _append(out, text);
    }
    kept = kept && _append(out, drawn->results == 0 ? ")" : drawn->results == 1 ? ") " : ") (");
    for (uint32_t index = 0; index < drawn->results; index++)
    {
        kept = kept && _append(out, index == 0 ? "" : ", ") && _append(out, KINDS[drawn->values[drawn->parameters + index].kind].type);
    }
    kept = kept && _append(out, drawn->results > 1 ? ") {\n    said := \"at {id}\"\n" : " {\n    said := \"at {id}\"\n") && _append(out, "    said += \"!\"\n    scene.mark(id * 7 + said.length())\n");
    for (uint32_t index = 1; index < drawn->parameters; index++)
    {
        if (drawn->values[index].mode == 2 && test::below(random, 5) != 0)
        {
            snprintf(text, sizeof(text), "    p%u = ", index);
            kept = kept && _append(out, text) && _made(out, random, *drawn, drawn->values[index].kind) && _append(out, "\n");
        }
    }
    if (drawn->traps_at != UINT32_MAX)
    {
        snprintf(text, sizeof(text), "    scene.mark(100 / (id - %u))\n", drawn->traps_at);
        kept = kept && _append(out, text);
    }
    for (uint32_t index = 0; index < drawn->results; index++)
    {
        kept = kept && _append(out, index == 0 ? "    return " : ", ") && _made(out, random, *drawn, drawn->values[drawn->parameters + index].kind);
    }
    return kept && _append(out, drawn->results > 0 ? "\n}\n" : "}\n");
}

static void _mark(host_call_t *call, int32_t number)
{
    log_t *log = static_cast<log_t *>(user_data(call));
    log->hash = (log->hash ^ static_cast<uint32_t>(number)) * 1099511628211u;
    log->count++;
}

// The signature as `find` has it, from what was drawn.
static function_t _found(const program_t *program, const drawn_t &drawn, uint32_t number)
{
    static const char *const MODES[] = {"", "&", "&mutable "};
    char name[16];
    char signature[512];
    snprintf(name, sizeof(name), "f%u", number);
    int length = snprintf(signature, sizeof(signature), "function(");
    for (uint32_t index = 0; index < drawn.parameters; index++)
    {
        length += snprintf(signature + length, sizeof(signature) - static_cast<size_t>(length), "%s%sv %s", index == 0 ? "" : ", ", MODES[drawn.values[index].mode], KINDS[drawn.values[index].kind].type);
    }
    length += snprintf(signature + length, sizeof(signature) - static_cast<size_t>(length), drawn.results == 0 ? ")" : drawn.results == 1 ? ") " : ") (");
    for (uint32_t index = 0; index < drawn.results; index++)
    {
        length += snprintf(signature + length, sizeof(signature) - static_cast<size_t>(length), "%s%s", index == 0 ? "" : ", ", KINDS[drawn.values[drawn.parameters + index].kind].type);
    }
    snprintf(signature + length, sizeof(signature) - static_cast<size_t>(length), drawn.results > 1 ? ")" : "");
    reason_t why = {};
    function_t found = find(program, name, signature, &why);
    if (found._of == nullptr)
    {
        printf("%.*s\n", static_cast<int>(why.length), why.text);
    }
    return found;
}

static uint32_t _aligned(uint32_t offset, uint32_t alignment)
{
    return (offset + alignment - 1) / alignment * alignment;
}

// Where each value's first element stands, and how far apart they are: arrays of their own, each with a gap drawn, or
// fields of one struct. What isn't spanned stands behind them; one by value, at times, in the midst of an array that
// is written, which it is no part of (04: a copy, made once).
static bool _lay(test::random_t *random, const drawn_t &drawn, uint32_t count, uint32_t *offsets, uint32_t *strides)
{
    const uint32_t values = drawn.parameters + drawn.results;
    bool fields = test::below(random, 2) == 0;
    uint32_t end = 0;
    uint32_t inside = 0;
    for (uint32_t index = 0; index < values && fields; index++)
    {
        const kind_t &kind = KINDS[drawn.values[index].kind];
        inside = drawn.values[index].spanned ? _aligned(inside, kind.alignment) : inside;
        offsets[index] = inside;
        inside += drawn.values[index].spanned ? kind.size + 4 * test::below(random, 2) : 0;
    }
    const uint32_t whole = _aligned(inside, 8);
    end = fields ? whole * count : 0;
    for (uint32_t index = 0; index < values; index++)
    {
        const kind_t &kind = KINDS[drawn.values[index].kind];
        strides[index] = !drawn.values[index].spanned ? 0 : fields ? whole : _aligned(kind.size, kind.alignment) + kind.alignment * test::below(random, 4);
        if (strides[index] == 0 || !fields)
        {
            offsets[index] = _aligned(end, 8);
            end = offsets[index] + (strides[index] == 0 ? kind.size : strides[index] * count);
        }
    }
    for (uint32_t index = 1; index < drawn.parameters && count > 0; index++)
    {
        uint32_t other = 1 + test::below(random, drawn.parameters);
        bool taken = drawn.values[index].mode == 0 && !drawn.values[index].spanned && other < drawn.parameters && drawn.values[other].kind == drawn.values[index].kind && drawn.values[other].spanned;
        offsets[index] = taken ? offsets[other] + strides[other] * test::below(random, count) : offsets[index];
    }
    return end <= _MEMORY;
}

// Whether two reports say the same, but for the element, which the loop's has none of.
static bool _same_trap(const context_t *batch, const context_t *loop, uint32_t element)
{
    bool same = trap_frame_count(batch) == trap_frame_count(loop);
    for (uint32_t index = 0; index < trap_frame_count(batch) && same; index++)
    {
        const trap_t one = trap_frame(batch, index);
        const trap_t other = trap_frame(loop, index);
        bool entry = index + 1 == trap_frame_count(batch);
        same = one.kind == other.kind && one.offset == other.offset && one.position.line == other.position.line && one.position.column == other.position.column && core::equal(api::view(one.function), api::view(other.function)) && one.has_element == entry &&
               one.element == (entry ? element : 0) && !other.has_element;
    }
    return same;
}

void a_batch_is_a_loop_of_calls(test::context_t *context)
{
    // 20: "A batch is exactly a loop calling the function once per index." Each drawn function run over an array of its
    // host's as a batch, and over a copy of it a call at a time (B7): the memory, the results in it, the steps, what
    // the host was told, and a trap with its frames, at the element where the loop stopped.
    test::random_t random = {.state = test::seed(context)};
    uint8_t *memory[2] = {static_cast<uint8_t *>(core::allocate(context->allocator, _MEMORY, MAXIMUM_ALIGNMENT)), static_cast<uint8_t *>(core::allocate(context->allocator, _MEMORY, MAXIMUM_ALIGNMENT))};
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_function(add_module(host, "scene"), "mark", _mark, {.effect = effect_t::writes, .traps = {}}) && is_valid(host));
    uint32_t elements = 0;
    uint32_t trapped = 0;
    for (uint32_t turn = 0; turn < 24; turn++)
    {
        drawn_t functions[_FUNCTIONS] = {};
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool kept = _append(&text, DECLARED);
        for (uint32_t number = 0; number < _FUNCTIONS; number++)
        {
            kept = kept && _draw(&text, &random, &functions[number], number);
        }
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {.host = host};
        options.unoptimized = turn % 2 == 0;
        compiled_t compiled = kept ? compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, options, &program) : compiled_t::none;
        if (compiled != compiled_t::compiled)
        {
            printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
        }
        destroy(compiler);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        log_t logs[2] = {};
        context_t *running[2] = {};
        for (uint32_t which = 0; which < 2; which++)
        {
            running[which] = create_context({.allocator = context->allocator, .user_data = &logs[which]});
            running[which]->machine.relocate_at_every_call = turn % 4 < 2;
        }
        for (uint32_t number = 0; number < 4 * _FUNCTIONS; number++)
        {
            drawn_t &drawn = functions[number % _FUNCTIONS];
            drawn.found = number < _FUNCTIONS ? _found(program, drawn, number) : drawn.found;
            const uint32_t values = drawn.parameters + drawn.results;
            const uint32_t count = number / _FUNCTIONS == 0 ? test::below(&random, 3) : test::below(&random, _ELEMENTS_MOST) + 1;
            uint32_t offsets[_PARAMETERS_MOST + _RESULTS_MOST] = {};
            uint32_t strides[_PARAMETERS_MOST + _RESULTS_MOST] = {};
            if (!_lay(&random, drawn, count, offsets, strides))
            {
                continue;
            }
            memset(memory[0], 0, _MEMORY);
            for (uint32_t index = 0; index < values; index++)
            {
                for (uint32_t element = 0; element < (strides[index] != 0 ? count : 1); element++)
                {
                    _put(&random, drawn.values[index].kind, memory[0] + offsets[index] + element * strides[index]);
                }
            }
            for (int32_t element = 0; element < static_cast<int32_t>(count); element++)
            {
                memcpy(memory[0] + offsets[0] + static_cast<uint32_t>(element) * strides[0], &element, sizeof(element));
            }
            memcpy(memory[1], memory[0], _MEMORY);
            // One by value that is the same for every element is read once by the batch: the calls get what it was.
            alignas(MAXIMUM_ALIGNMENT) uint8_t given[_PARAMETERS_MOST][80];
            batch_value_t spans[_PARAMETERS_MOST + _RESULTS_MOST] = {};
            for (uint32_t index = 0; index < values; index++)
            {
                spans[index] = {.value = {.address = memory[0] + offsets[index], .size = KINDS[drawn.values[index].kind].size, .kind = argument_kind_t::value}, .stride = strides[index]};
                if (index < drawn.parameters)
                {
                    memcpy(given[index], memory[0] + offsets[index], KINDS[drawn.values[index].kind].size);
                }
            }
            logs[0] = {};
            logs[1] = {};
            const call_status_t status = run_batch(running[0], drawn.found, count, spans, values);
            const uint64_t steps = running[0]->machine.steps;
            uint64_t counted = 0;
            uint32_t done = 0;
            call_status_t last = call_status_t::returned;
            for (; done < count && last == call_status_t::returned; done += last == call_status_t::returned ? 1 : 0)
            {
                argument_t each[_PARAMETERS_MOST + _RESULTS_MOST] = {};
                for (uint32_t index = 0; index < values; index++)
                {
                    bool copied = index < drawn.parameters && drawn.values[index].mode == 0 && strides[index] == 0;
                    each[index] = {.address = copied ? given[index] : memory[1] + offsets[index] + done * strides[index], .size = KINDS[drawn.values[index].kind].size, .kind = argument_kind_t::value};
                }
                last = call(running[1], drawn.found, each, values);
                counted += running[1]->machine.steps;
            }
            bool right = status == last && elements_done(running[0]) == done && (count == 0 || steps == counted) && logs[0].hash == logs[1].hash && logs[0].count == logs[1].count && memcmp(memory[0], memory[1], _MEMORY) == 0 && (last != call_status_t::trapped || _same_trap(running[0], running[1], done));
            elements += done;
            trapped += last == call_status_t::trapped ? 1 : 0;
            if (!right)
            {
                printf("f%u over %u elements: %u, %u done; the loop %u, %u; steps %llu and %llu, told %u and %u, memory %s; `%.*s`\n%s", number % _FUNCTIONS, count, static_cast<uint32_t>(status), elements_done(running[0]), static_cast<uint32_t>(last), done, static_cast<unsigned long long>(steps),
                       static_cast<unsigned long long>(counted), logs[0].count, logs[1].count, memcmp(memory[0], memory[1], _MEMORY) == 0 ? "alike" : "apart", static_cast<int>(trap_message(running[0]).length), trap_message(running[0]).data, core::c_string(&text));
            }
            PYCO_SCRIPT_REQUIRE(context, right);
        }
        destroy(running[0]);
        destroy(running[1]);
        destroy(program);
        core::destroy(&text);
    }
    printf("pyco-script-api-tests: batches: %u elements as a loop has them, %u of them ended by a trap\n", elements, trapped);
    PYCO_SCRIPT_CHECK(context, trapped > 20);
    destroy(host);
    core::free(context->allocator, memory[0], _MEMORY, MAXIMUM_ALIGNMENT);
    core::free(context->allocator, memory[1], _MEMORY, MAXIMUM_ALIGNMENT);
}

namespace
{
    constexpr uint32_t _WORDS = 512; // of the host's memory that a drawn batch is lent from
    constexpr uint32_t _LAID_MOST = 6;
    constexpr uint32_t _LAID_FUNCTIONS = 12;

    struct pair_t
    {
        int32_t x;
        int32_t y;
    };

    // A value of a function drawn for what it is lent: how many words it has, how it crosses, and whether each element
    // has one of its own.
    struct laid_t
    {
        uint32_t words;
        uint32_t mode; // by value, by `&`, by `&mutable`; a result's 3
        bool spanned;
    };
    struct laying_t
    {
        laid_t values[_LAID_MOST];
        uint32_t parameters;
        uint32_t count;
        function_t found;
    };

    // Where a value's elements stand in the host's memory, in words: `stride` 0 for one place, no element for a copy.
    struct part_t
    {
        uint32_t first;
        uint32_t words;
        uint32_t stride;
        uint32_t elements;
        bool writes;
    };

    // What a batch started inside another's element stands beside: what that one holds, and what it lent on.
    struct around_t
    {
        test::random_t *random;
        const laying_t *functions;
        part_t held[2];
        uint32_t wrong;
        uint32_t ran;
        uint32_t refused;
        part_t lent;
    };
} // namespace

static int32_t _words[_WORDS];

// Whether an element of one has a word that an element of the other has.
static bool _meet(const part_t &one, const part_t &other)
{
    bool meet = false;
    for (uint32_t each = 0; each < one.elements; each++)
    {
        for (uint32_t which = 0; which < other.elements; which++)
        {
            const uint32_t from = one.first + each * one.stride;
            const uint32_t to = other.first + which * other.stride;
            meet = meet || (from < to + other.words && to < from + one.words);
        }
    }
    return meet;
}

static uint32_t _end(const part_t &part)
{
    return part.elements == 0 ? part.first : part.first + (part.elements - 1) * part.stride + part.words;
}

// Whether both may be lent at once: neither is written, or no word is in both. Two of different strides are held to
// lie apart from the first's beginning to its end (04).
static bool _may_both(const part_t &one, const part_t &other)
{
    bool strides = one.stride != 0 && other.stride != 0 && one.stride != other.stride;
    bool meet = strides ? one.elements > 0 && other.elements > 0 && one.first < _end(other) && other.first < _end(one) : _meet(one, other);
    return !meet || !(one.writes || other.writes);
}

static bool _laid_signature(core::string_builder_t *out, const laying_t &laying)
{
    static const char *const MODES[] = {"", "&", "&mutable "};
    const uint32_t results = laying.count - laying.parameters;
    char text[48];
    bool kept = _append(out, "function(");
    for (uint32_t index = 0; index < laying.count; index++)
    {
        const laid_t &value = laying.values[index];
        const char *type = value.words == 1 ? "int" : value.words == 2 ? "pair" : "five";
        bool first = index == 0 || index == laying.parameters;
        snprintf(text, sizeof(text), "%s", !first ? ", " : index < laying.parameters ? "" : results > 1 ? ") (" : ") ");
        kept = kept && _append(out, text);
        snprintf(text, sizeof(text), "%sa%u ", value.mode == 3 ? "" : MODES[value.mode], index);
        kept = kept && (value.mode == 3 || _append(out, text)) && _append(out, type);
    }
    return kept && _append(out, results == 1 ? "" : ")");
}

static program_t *_laid_program(test::context_t *context, test::random_t *random, host_t *host, laying_t *functions)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = _append(&text, "import scene\n\npair :: struct { x int, y int }\nfive :: struct { a pair, b pair, c int }\n\nouter :: function(&mutable a scene.pair, &b scene.pair) { scene.start(&mutable a) }\n\n");
    for (uint32_t which = 0; which < _LAID_FUNCTIONS; which++)
    {
        laying_t &laying = functions[which];
        laying = {.values = {}, .parameters = 1 + test::below(random, _LAID_MOST - 1), .count = 0, .found = {}};
        laying.count = laying.parameters + test::below(random, _LAID_MOST - laying.parameters + 1);
        for (uint32_t index = 0; index < laying.count; index++)
        {
            const uint32_t WORDS[] = {1, 2, 5};
            bool result = index >= laying.parameters;
            laying.values[index] = {.words = WORDS[test::below(random, 3)], .mode = result ? 3 : test::below(random, 3), .spanned = result || test::below(random, 4) != 0};
        }
        char name[16];
        snprintf(name, sizeof(name), "laid_%u :: ", which);
        kept = kept && _append(&text, name) && _laid_signature(&text, laying) && _append(&text, " {\n");
        for (uint32_t index = laying.parameters; index < laying.count; index++)
        {
            const char *type = laying.values[index].words == 1 ? "0" : laying.values[index].words == 2 ? "pair{}" : "five{}";
            kept = kept && _append(&text, index == laying.parameters ? "    return " : ", ") && _append(&text, type);
        }
        kept = kept && _append(&text, laying.count > laying.parameters ? "\n}\n\n" : "}\n\n");
    }
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    compiled_t compiled = kept ? compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, options, &program) : compiled_t::none;
    if (compiled != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    for (uint32_t which = 0; which < _LAID_FUNCTIONS && compiled == compiled_t::compiled; which++)
    {
        char name[16];
        snprintf(name, sizeof(name), "laid_%u", which);
        core::clear(&text);
        const char *signature = _laid_signature(&text, functions[which]) ? core::c_string(&text) : nullptr;
        functions[which].found = find(program, name, signature);
        PYCO_SCRIPT_CHECK(context, functions[which].found._of == program);
    }
    core::destroy(&text);
    return program;
}

// A batch of a drawn function from drawn places, in the first `most` words, and whether it ran just when no byte that
// it writes is lent twice, and none stands in what is `around` it.
static bool _lies(test::random_t *random, context_t *running, const laying_t &laying, uint32_t most, const around_t *around, bool *ran)
{
    part_t parts[_LAID_MOST] = {};
    batch_value_t spans[_LAID_MOST] = {};
    const uint32_t count = test::below(random, 7);
    const uint32_t shared = 5 + test::below(random, 8); // the stride that most of them have, an array of structs
    bool may = true;
    for (uint32_t index = 0; index < laying.count; index++)
    {
        const laid_t &value = laying.values[index];
        const uint32_t stride = !value.spanned ? 0 : test::below(random, 5) != 0 ? shared : value.words + test::below(random, 6);
        const uint32_t whole = stride == 0 || count == 0 ? value.words : (count - 1) * stride + value.words;
        part_t &part = parts[index];
        part = {.first = test::below(random, most - whole + 1), .words = value.words, .stride = stride, .elements = stride == 0 ? 1 : count, .writes = value.mode >= 2};
        if (around != nullptr && test::below(random, 2) == 0)
        {
            part.first = around->lent.first + test::below(random, 3);
            part.first = part.first + whole > _WORDS ? _WORDS - whole : part.first;
        }
        spans[index] = {.value = {.address = &_words[part.first], .size = value.words * static_cast<uint32_t>(sizeof(int32_t)), .kind = argument_kind_t::value}, .stride = stride * static_cast<uint32_t>(sizeof(int32_t))};
        part.elements = value.mode == 0 && stride == 0 ? 0 : part.elements; // copied before the first
        for (uint32_t other = 0; other < index; other++)
        {
            may = may && _may_both(part, parts[other]);
        }
        if (around != nullptr && part.elements > 0 && _meet(part, around->lent))
        {
            may = may && part.first >= around->lent.first && _end(part) <= _end(around->lent);
        }
        else if (around != nullptr)
        {
            may = may && _may_both(part, around->held[0]) && _may_both(part, around->held[1]);
        }
    }
    const call_status_t status = run_batch(running, laying.found, count, spans, laying.count);
    *ran = status == call_status_t::returned;
    bool right = status == (may ? call_status_t::returned : call_status_t::mismatched) && elements_done(running) == (may ? count : 0);
    if (!right)
    {
        const text_t said = trap_message(running);
        printf("%u elements: status %u, %u done, their words are %s: `%.*s`\n", count, static_cast<uint32_t>(status), elements_done(running), may ? "apart" : "not", static_cast<int>(said.length), said.data);
        for (uint32_t index = 0; index < laying.count; index++)
        {
            printf("    value %u: %u words at %u, each %u on, %u of them%s\n", index, parts[index].words, parts[index].first, parts[index].stride, parts[index].elements, parts[index].writes ? ", written" : "");
        }
    }
    return right;
}

static void _start_batch(host_call_t *call, void *)
{
    around_t *around = static_cast<around_t *>(user_data(call));
    const int32_t *lent = static_cast<const int32_t *>(argument_bytes(call, 0, sizeof(pair_t)));
    around->lent = {.first = static_cast<uint32_t>(lent - _words), .words = 2, .stride = 0, .elements = 1, .writes = true};
    for (uint32_t turn = 0; turn < 3; turn++)
    {
        bool ran = false;
        around->wrong += _lies(around->random, context_of(call), around->functions[test::below(around->random, _LAID_FUNCTIONS)], _WORDS, around, &ran) ? 0 : 1;
        around->ran += ran ? 1 : 0;
        around->refused += ran ? 0 : 1;
    }
}

void a_batchs_elements_are_apart_as_their_bytes_are(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t start = {.name = "start", .signature = "function(&mutable a scene.pair)", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _start_batch, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_CHECK(context, add_type(scene, "pair", {field("x", &pair_t::x), field("y", &pair_t::y)}) && add_function(scene, &start) && is_valid(host));
    uint32_t outcomes[2] = {};
    around_t around = {.random = &random, .functions = nullptr, .held = {}, .wrong = 0, .ran = 0, .refused = 0, .lent = {}};
    for (uint32_t drawn = 0; drawn < 6; drawn++)
    {
        laying_t functions[_LAID_FUNCTIONS] = {};
        program_t *program = _laid_program(context, &random, host, functions);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        around.functions = functions;
        context_t *running = create_context({.allocator = context->allocator, .user_data = &around});
        for (uint32_t turn = 0; turn < 3000; turn++)
        {
            bool ran = false;
            const uint32_t most = test::below(&random, 2) == 0 ? 96 : _WORDS;
            PYCO_SCRIPT_REQUIRE(context, _lies(&random, running, functions[test::below(&random, _LAID_FUNCTIONS)], most, nullptr, &ran));
            outcomes[ran ? 1 : 0]++;
        }
        // Inside another batch's elements: over what it holds, between its elements, and in what it lent on.
        const function_t outer = find(program, "outer", "function(&mutable a scene.pair, &b scene.pair)");
        for (uint32_t turn = 0; turn < 60 && around.wrong == 0; turn++)
        {
            const uint32_t count = 1 + test::below(&random, 6);
            for (uint32_t index = 0; index < 2; index++)
            {
                const uint32_t stride = test::below(&random, 4) == 0 && index == 1 ? 0 : 2 + test::below(&random, 11);
                const uint32_t whole = (count - 1) * stride + 2;
                around.held[index] = {.first = index * _WORDS / 2 + test::below(&random, _WORDS / 2 - whole + 1), .words = 2, .stride = stride, .elements = stride == 0 ? 1 : count, .writes = index == 0};
            }
            const batch_value_t spans[] = {{.value = {.address = &_words[around.held[0].first], .size = sizeof(pair_t), .kind = argument_kind_t::value}, .stride = around.held[0].stride * static_cast<uint32_t>(sizeof(int32_t))},
                                           {.value = {.address = &_words[around.held[1].first], .size = sizeof(pair_t), .kind = argument_kind_t::value}, .stride = around.held[1].stride * static_cast<uint32_t>(sizeof(int32_t))}};
            PYCO_SCRIPT_CHECK(context, run_batch(running, outer, count, spans, 2) == call_status_t::returned && elements_done(running) == count);
        }
        PYCO_SCRIPT_REQUIRE(context, around.wrong == 0);
        destroy(running);
        destroy(program);
    }
    printf("pyco-script-api-tests: batches lent: %u apart and %u not; inside another's elements %u and %u\n", outcomes[1], outcomes[0], around.ran, around.refused);
    PYCO_SCRIPT_CHECK(context, outcomes[0] > 1000 && outcomes[1] > 1000 && around.ran > 200 && around.refused > 200);
    destroy(host);
}

namespace
{
    // What the host's function does at the element whose number is `at`.
    enum class told_t : uint32_t
    {
        nothing = 0,
        interrupts,
        batches,  // starts a batch of its own, which traps
        assigns,  // writes over a pair that the batch was lent, and one between its elements
        promises, // starts one though it is not declared to
    };
    struct telling_t
    {
        told_t told;
        int32_t at;
        const program_t *program;
        int32_t *words;
        uint32_t right;
        reason_t why;
    };
} // namespace

static const char ENDING[] = R"(import scene

tag :: enum { low, high = 7 }
pair :: struct { x int, y int }

divide :: function(&mutable value int, under int) {
    value = deeper(value, under) + 1
}

deeper :: function(value int, under int) int {
    return value / under
}

sum :: function(&mutable total int, value int) {
    total += value * (12 / (value - 13))
}

marks :: function(&mutable number int, kind tag, on bool) {
    number += if on then 1 else 0
    number += if kind == tag.high then 10 else 0
}

tell :: function(&mutable at pair) {
    at.y = at.x + 1
    scene.tell(at.x)
}

hush :: function(&mutable at pair) {
    at.y = at.x + 1
    scene.hush(at.x)
}

over :: function(&numbers span[int], &mutable total int) { total += numbers[0] }
idle :: function() {
}
# Frames of 80,000 and of 40,000 bytes: past a chunk of the frames' memory, and two of them past one. What `half`
# writes in its own is read by `vast` in its own, where nothing was written (AQ801).
vast :: function(&mutable value int) {
    held := [20000]int{}
    held[value] = value
    value = held[value] + half(value) + held[value + 5]
}

half :: function(value int) int {
    held := [10000]int{}
    held[value + 5] = 10
    return held[value + 5] + held[value]
}

joined :: function(&mutable all string, value int) {
    all += "{value};"
    all += if 10 / (value - 3) > 100 then "never" else ""
}

far :: function(position vec3, &mutable to vec3) float {
    to = position * 2.0
    return position.x
}

many :: function(a int, b int, c int, d int, e int, f int, g int, h int, i int, j int, k int, l int, m int, n int, o int, p int, q int, &mutable total int) {
    total += a + b * 2 + c * 3 + d + e + f + g + h + i + j + k + l + m + n + o + p * 4 + q * 5
}
)";

template <typename type> static batch_value_t _from(type *first, uint32_t stride)
{
    return {.value = {.address = first, .size = static_cast<uint32_t>(sizeof(type)), .kind = argument_kind_t::value}, .stride = stride};
}

static void _tells(host_call_t *call, int32_t at)
{
    telling_t *telling = static_cast<telling_t *>(user_data(call));
    context_t *context = context_of(call);
    if (at != telling->at)
    {
        return;
    }
    switch (telling->told)
    {
    case told_t::nothing:
        return;
    case told_t::interrupts:
        interrupt(context);
        return;
    case told_t::batches:
    case told_t::promises:
    {
        int32_t values[] = {8, 9, 10, 11};
        int32_t under[] = {2, 3, 0, 4};
        const batch_value_t spans[] = {_from(&values[0], 4), _from(&under[0], 4)};
        const call_status_t status = run_batch(context, find(telling->program, "divide", "function(&mutable value int, under int)"), 4, spans, 2);
        if (telling->told == told_t::promises)
        {
            telling->right += status == call_status_t::busy ? 1 : 0;
            return;
        }
        const trap_t inner = trap_frame(context, 1);
        bool right = status == call_status_t::trapped && elements_done(context) == 2 && trap_frame_count(context) == 2 && inner.has_element && inner.element == 2 && !trap_frame(context, 0).has_element;
        telling->right += right && values[0] == 5 && values[1] == 4 && values[2] == 10 && values[3] == 11 ? 1 : 0;
        return;
    }
    case told_t::assigns:
    {
        // The batch's pairs stand two apart, with one of nobody's between them.
        const pair_t given = {.x = 40, .y = 41};
        const host_type_t type = type_spelled("main.pair");
        bool refused = !assign(context, telling->program, type, &telling->words[4 * at], &given, sizeof(given), &telling->why);
        telling->right += refused && assign(context, telling->program, type, &telling->words[4 * at + 2], &given, sizeof(given)) ? 1 : 0;
        return;
    }
    }
}

static program_t *_ending_program(test::context_t *context, host_t *host)
{
    module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_function(scene, "tell", _tells, {.effect = effect_t::may_call_script, .traps = {}}) && add_function(scene, "hush", _tells, {.effect = effect_t::writes, .traps = {}}) && is_valid(host));
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    if (compile_text(compiler, {.data = ENDING, .length = sizeof(ENDING) - 1}, options, &program) != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    return program;
}

static bool _says(text_t text, const char *expected)
{
    bool same = same_text(text, expected);
    if (!same)
    {
        printf("said `%.*s`\nnot  `%s`\n", static_cast<int>(text.length), text.data, expected);
    }
    return same;
}

static void _interrupt_soon(void *argument)
{
    test::sleep_microseconds(20 * 1000);
    interrupt(static_cast<context_t *>(argument));
}

void a_batch_ends_at_its_element(test::context_t *context)
{
    // 04: at a trap, in the function or in one it called; at a budget; at a wrong byte, looked at before the element's
    // step is counted; at an interrupt; and at a promise broken inside an element. Those before it are done, those from
    // it on are as they were, the report names it, and a batch of the rest goes on after it.
    host_t *host = create_host(context->allocator);
    program_t *program = _ending_program(context, host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    telling_t telling = {.told = told_t::nothing, .at = -1, .program = program, .words = nullptr, .right = 0, .why = {}};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &telling});
    const function_t divide = find(program, "divide", "function(&mutable value int, under int)");
    int32_t values[10] = {10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
    int32_t under[10] = {1, 2, 3, 4, 5, 0, 7, 8, 9, 10};
    const batch_value_t dividing[] = {_from(&values[0], 4), _from(&under[0], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, divide, 10, dividing, 2) == call_status_t::trapped && elements_done(running) == 5);
    PYCO_SCRIPT_CHECK(context, values[4] == 3 && values[5] == 15 && values[6] == 16 && trap(running).kind == trap_kind_t::division_by_zero);
    PYCO_SCRIPT_CHECK(context, trap_frame_count(running) == 2 && !trap_frame(running, 0).has_element && trap_frame(running, 1).has_element && trap_frame(running, 1).element == 5);
    PYCO_SCRIPT_CHECK(context, _says(render_trap(running), "division_by_zero in deeper at main.pyco:11:18\n  called from divide at main.pyco:7:13, element 5\n"));
    const batch_value_t rest[] = {_from(&values[6], 4), _from(&under[6], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, divide, 4, rest, 2) == call_status_t::returned && elements_done(running) == 4 && values[9] == 2 && trap_frame_count(running) == 0);
    // In the function itself; the sum has what the elements before it left.
    const function_t sum = find(program, "sum", "function(&mutable total int, value int)");
    int32_t total = 5;
    int32_t given[] = {12, 14, 13, 14};
    const batch_value_t summing[] = {_from(&total, 0), _from(&given[0], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, sum, 4, summing, 2) == call_status_t::trapped && elements_done(running) == 2 && total == 5 - 144 + 168);
    PYCO_SCRIPT_CHECK(context, _says(render_trap(running), "division_by_zero in sum at main.pyco:15:26, element 2\n"));
    // A plain call has no element.
    const argument_t alone[] = {summing[0].value, {.address = &given[2], .size = sizeof(int32_t), .kind = argument_kind_t::value}};
    PYCO_SCRIPT_CHECK(context, call(running, sum, alone, 2) == call_status_t::trapped && elements_done(running) == 0 && !trap(running).has_element);
    // A budget of each size: an element of `sum` is one step.
    given[2] = 14;
    for (uint64_t budget = 1; budget <= 5; budget++)
    {
        total = 0;
        const uint32_t done = budget < 4 ? static_cast<uint32_t>(budget) : 4;
        const call_status_t status = run_batch(running, sum, 4, summing, 2, {.run_allocator = nullptr, .step_budget = budget});
        PYCO_SCRIPT_CHECK(context, status == (budget < 4 ? call_status_t::trapped : call_status_t::returned) && elements_done(running) == done && total == -144 + 168 * static_cast<int32_t>(done - 1));
        PYCO_SCRIPT_CHECK(context, budget >= 4 || (trap(running).kind == trap_kind_t::budget_exhausted && trap(running).element == done && trap_frame_count(running) == 1));
    }
    // A wrong byte in an enum's value, and in a `bool`'s, with a step left for its element and with none.
    const function_t marks = find(program, "marks", "function(&mutable number int, kind main.tag, on bool)");
    for (uint32_t which = 0; which < 4; which++)
    {
        int32_t numbers[4] = {1, 2, 3, 4};
        int32_t kinds[4] = {0, 7, 7, 0};
        uint8_t on[4] = {1, 0, 1, 1};
        kinds[2] = which % 2 == 0 ? 3 : 7;
        on[2] = which % 2 == 0 ? 1 : 2;
        const batch_value_t marking[] = {_from(&numbers[0], 4), _from(&kinds[0], 4), {.value = {.address = &on[0], .size = 1, .kind = argument_kind_t::value}, .stride = 1}};
        const call_status_t status = run_batch(running, marks, 4, marking, 3, {.run_allocator = nullptr, .step_budget = which < 2 ? 0u : 2u});
        PYCO_SCRIPT_CHECK(context, status == call_status_t::mismatched && elements_done(running) == 2 && numbers[0] == 2 && numbers[1] == 12 && numbers[2] == 3 && numbers[3] == 4 && trap_frame_count(running) == 0);
        PYCO_SCRIPT_CHECK(context, _says(trap_message(running), which % 2 == 0 ? "`marks`: argument 1 holds 3, which is no case of `tag`, at element 2" : "`marks`: argument 2 holds 2, and a `bool` is 0 or 1, at element 2"));
        kinds[0] = 3;
        PYCO_SCRIPT_CHECK(context, run_batch(running, marks, 4, marking, 3) == call_status_t::mismatched && elements_done(running) == 0 && _says(trap_message(running), "`marks`: argument 1 holds 3, which is no case of `tag`, at element 0"));
    }
    // A string of the host's own that every element writes: the elements that are done are in it, after a trap too, but
    // so may be a part of the one that trapped, as after a call.
    const function_t joined = find(program, "joined", "function(&mutable all string, value int)");
    string_t all = {};
    int32_t parts[4] = {1, 2, 3, 4};
    batch_value_t joining[] = {_from(&all, 0), _from(&parts[0], 4)};
    joining[0].value.kind = argument_kind_t::owned;
    PYCO_SCRIPT_CHECK(context, run_batch(running, joined, 4, joining, 2) == call_status_t::trapped && elements_done(running) == 2 && _says(text_of(all), "1;2;3;"));
    parts[2] = 5;
    PYCO_SCRIPT_CHECK(context, run_batch(running, joined, 4, joining, 2) == call_status_t::returned && elements_done(running) == 4 && _says(text_of(all), "1;2;3;1;2;5;4;"));
    PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("string"), &all, sizeof(all)));
    // An element whose frame needs a chunk of its own, and calls one that needs another, in each element anew.
    int32_t wide[300] = {};
    for (int32_t index = 0; index < 300; index++)
    {
        wide[index] = index;
    }
    const batch_value_t widely[] = {_from(&wide[0], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "vast", "function(&mutable value int)"), 300, widely, 1) == call_status_t::returned && elements_done(running) == 300);
    bool right = true;
    for (int32_t index = 0; index < 300; index++)
    {
        right = right && wide[index] == index + 10;
    }
    PYCO_SCRIPT_CHECK(context, right);
    // Another thread's interrupt, met at an element: more of them than run in that time, so the batch hasn't ended.
    test::thread_t thread = {};
    PYCO_SCRIPT_REQUIRE(context, test::start_thread(&thread, _interrupt_soon, running));
    const call_status_t stopped = run_batch(running, find(program, "idle", "function()"), INT32_MAX, nullptr, 0);
    test::join_thread(&thread);
    PYCO_SCRIPT_CHECK(context, stopped == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted && trap(running).has_element && trap(running).element == elements_done(running) && elements_done(running) > 0);
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "idle", "function()"), 100, nullptr, 0) == call_status_t::returned);
    // What a host's function does inside an element.
    const function_t tell = find(program, "tell", "function(&mutable at main.pair)");
    int32_t words[4 * 6] = {};
    for (uint32_t told = 0; told < 5; told++)
    {
        for (int32_t index = 0; index < 24; index++)
        {
            words[index] = index % 4 == 0 ? index / 4 : -1;
        }
        telling = {.told = static_cast<told_t>(told), .at = 3, .program = program, .words = words, .right = 0, .why = {}};
        const batch_value_t pairs[] = {{.value = {.address = words, .size = sizeof(pair_t), .kind = argument_kind_t::value}, .stride = 16}};
        const function_t told_by = telling.told == told_t::promises ? find(program, "hush", "function(&mutable at main.pair)") : tell;
        const call_status_t status = run_batch(running, told_by, 6, pairs, 1);
        const uint32_t done = telling.told == told_t::interrupts ? 4 : telling.told == told_t::promises ? 3 : 6;
        const call_status_t expected = telling.told == told_t::interrupts ? call_status_t::trapped : telling.told == told_t::promises ? call_status_t::broken_promise : call_status_t::returned;
        PYCO_SCRIPT_CHECK(context, status == expected && elements_done(running) == done && telling.right == (told < 2 ? 0 : 1));
        PYCO_SCRIPT_CHECK(context, status == call_status_t::returned || (trap_frame(running, trap_frame_count(running) - 1).element == done && trap_frame(running, trap_frame_count(running) - 1).has_element));
        PYCO_SCRIPT_CHECK(context, telling.told != told_t::interrupts || trap(running).kind == trap_kind_t::budget_exhausted);
        PYCO_SCRIPT_CHECK(context, words[4 * 5 + 1] == (done == 6 ? 6 : -1) && words[14] == (telling.told == told_t::assigns ? 40 : -1));
        PYCO_SCRIPT_CHECK(context, telling.told != told_t::assigns || _says({.data = telling.why.text, .length = telling.why.length}, "it is lent to `tell`, which still runs: write it over once that has returned"));
    }
    destroy(running);
    destroy(program);
    destroy(host);
}

namespace
{
    struct triple_t
    {
        float32_t x;
        float32_t y;
        float32_t z;
    };

    // One batch that is refused before its first element, and why.
    struct refusal_t
    {
        const char *name;
        const char *signature;
        uint32_t count;
        batch_value_t values[3];
        uint32_t value_count;
        const char *said;
    };
} // namespace

void a_batch_is_refused_before_its_first_element(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    program_t *program = _ending_program(context, host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = create_context({.allocator = context->allocator});
    alignas(16) static int32_t words[64];
    static float32_t numbers[64];
    int32_t *const none = nullptr;
    int32_t *const last = reinterpret_cast<int32_t *>(UINTPTR_MAX - 7);
    const triple_t *vectors = reinterpret_cast<const triple_t *>(numbers);
    int32_t *const highest = reinterpret_cast<int32_t *>(UINTPTR_MAX - 3);
    const string_t *const held = reinterpret_cast<const string_t *>(UINTPTR_MAX - 7);
    const span_t<int32_t> all = {.first = words, .count = 4, .stride = 4};
    const span_t<int32_t> past = {.first = last, .count = 4, .stride = 4};
    const string_t empty = {};
    const char *const SUM = "function(&mutable total int, value int)";
    const char *const FAR = "function(position vec3, &mutable to vec3) float";
    const refusal_t REFUSALS[] = {
        {"sum", SUM, 3, {_from(&words[0], 0), _from(&words[8], 2)}, 2, "`sum`: argument 1 has its elements 2 bytes apart, and one takes 4 at a multiple of 4"},
        {"sum", SUM, 3, {_from(&words[0], 0), _from(&words[8], 1)}, 2, "`sum`: argument 1 has its elements 1 byte apart, and one takes 4 at a multiple of 4"},
        {"sum", SUM, 0, {_from(&words[0], 0), _from(&words[8], 6)}, 2, "`sum`: argument 1 has its elements 6 bytes apart, and one takes 4 at a multiple of 4"},
        {"sum", SUM, 3, {_from(&words[0], 0), _from(none, 4)}, 2, "`sum`: argument 1 has no address"},
        {"sum", SUM, 0, {_from(none, 0), _from(none, 4)}, 2, "`sum`: argument 0 has no address"},
        {"sum", SUM, 1, {_from(&words[0], 0), _from(reinterpret_cast<int32_t *>(reinterpret_cast<uint8_t *>(words) + 34), 4)}, 2, "`sum`: argument 1 stands at no multiple of 4, its type's alignment"},
        {"sum", SUM, 3, {_from(&words[0], 0), _from(last, 4)}, 2, "`sum`: argument 1 has elements past the end of the address space"},
        // What stands at the end of the address space, before anything else is said of where it stands (AQ751).
        {"sum", SUM, 3, {_from(&words[0], 0), _from(last, 2)}, 2, "`sum`: argument 1 has elements past the end of the address space"},
        {"sum", SUM, 3, {_from(highest, 0), _from(&words[8], 4)}, 2, "`sum`: argument 0 runs past the end of the address space"},
        {"joined", "function(&mutable all string, value int)", 2, {_from(held, 16), _from(&words[8], 4)}, 2, "`joined`: argument 0 has elements past the end of the address space"},
        {"over", "function(&numbers span[int], &mutable total int)", 2, {_from(&past, 0), _from(&words[8], 4)}, 2, "`over`: argument 0 is a span that runs past the end of the address space"},
        {"sum", SUM, 1u << 31, {_from(&words[0], 0), _from(&words[8], 4)}, 2, "a batch has at most 2,147,483,647 elements"},
        {"sum", SUM, 3, {_from(&words[0], 0), _from(reinterpret_cast<int64_t *>(&words[8]), 8)}, 2, "`sum`: argument 1 takes 4 bytes, and is given 8"},
        {"sum", SUM, 3, {_from(&words[0], 0)}, 1, "`sum`: it takes 2 arguments and gives 0 results, and was given 1 value for them"},
        {"sum", SUM, 3, {_from(&words[0], 4), _from(&words[2], 4)}, 2, "`sum`: argument 0 is written, and lies over argument 1"},
        {"sum", SUM, 3, {_from(&words[4], 0), _from(&words[2], 4)}, 2, "`sum`: argument 0 is written, and lies over argument 1"},
        {"no such", SUM, 3, {_from(&words[4], 0), _from(&words[2], 4)}, 2, "the handle names no function: `find` gave none"},
        {"over", "function(&numbers span[int], &mutable total int)", 2, {_from(&all, 16), _from(&words[8], 4)}, 2, "`over`: argument 0 is a span for each element, which a batch has none of: give one that is the same for all"},
        {"joined", "function(&mutable all string, value int)", 2, {_from(&empty, 0), _from(&words[8], 4)}, 2, "`joined`: argument 0 holds a string, an array, a map or an interface's value and is written: a batch writes the host's own alone, which `owned` lends"},
        {"far", FAR, 2, {_from(&vectors[0], 12), _from(&vectors[4], 12), _from(&numbers[40], 0)}, 3, "`far`: result 0 has one place for every element: give it one each, or have the function write a `&mutable`"},
        {"far", FAR, 2, {_from(&vectors[0], 12), _from(&vectors[0], 12), _from(&numbers[40], 4)}, 3, "`far`: argument 1 is written, and lies over argument 0"},
        {"far", FAR, 2, {_from(&vectors[0], 12), _from(&vectors[4], 12), _from(&numbers[14], 4)}, 3, "`far`: argument 1 is written, and lies over result 0"},
    };
    for (const refusal_t &refusal : REFUSALS)
    {
        const function_t found = find(program, refusal.name, refusal.signature);
        const call_status_t status = run_batch(running, found, refusal.count, refusal.values, refusal.value_count);
        PYCO_SCRIPT_CHECK(context, status == call_status_t::mismatched && elements_done(running) == 0 && trap_frame_count(running) == 0 && _says(trap_message(running), refusal.said));
    }
    // A batch of none has no element to be wrong, and one lies over nothing.
    const batch_value_t of_none[] = {_from(&words[0], 0), _from(none, 4)};
    words[0] = 7;
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "sum", SUM), 0, of_none, 2) == call_status_t::returned && elements_done(running) == 0 && words[0] == 7 && trap_message(running).length == 0);
    // Two fields of one struct lie apart, and a place in a gap of an array it is no part of.
    const batch_value_t apart[] = {_from(&words[1], 8), _from(&words[2], 8)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "sum", SUM), 4, apart, 2) == call_status_t::returned && elements_done(running) == 4);
    const batch_value_t between[] = {_from(&words[5], 0), _from(&words[2], 8)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "sum", SUM), 4, between, 2) == call_status_t::returned && elements_done(running) == 4);
    // A function of no parameter and no result, with no list of values: one step an element, and none past the budget.
    const function_t idle = find(program, "idle", "function()");
    PYCO_SCRIPT_CHECK(context, run_batch(running, idle, 1000, nullptr, 0) == call_status_t::returned && elements_done(running) == 1000 && running->machine.steps == 1000);
    PYCO_SCRIPT_CHECK(context, run_batch(running, idle, 1000, nullptr, 0, {.run_allocator = nullptr, .step_budget = 50}) == call_status_t::trapped && elements_done(running) == 50);
    PYCO_SCRIPT_CHECK(context, run_batch(running, idle, 0, nullptr, 0) == call_status_t::returned && elements_done(running) == 0);
    // More values than `run_batch` keeps on its own stack.
    int32_t given[17][3] = {};
    batch_value_t many[18] = {};
    for (uint32_t index = 0; index < 17; index++)
    {
        for (uint32_t element = 0; element < 3; element++)
        {
            given[index][element] = static_cast<int32_t>(index * 10 + element);
        }
        many[index] = _from(&given[index][0], 4);
    }
    int32_t total = 0;
    many[17] = _from(&total, 0);
    const function_t wide = find(program, "many", "function(a int, b int, c int, d int, e int, f int, g int, h int, i int, j int, k int, l int, m int, n int, o int, p int, q int, &mutable total int)");
    PYCO_SCRIPT_CHECK(context, run_batch(running, wide, 3, many, 18) == call_status_t::returned && elements_done(running) == 3);
    int32_t expected = 0;
    for (int32_t element = 0; element < 3; element++)
    {
        for (int32_t index = 0; index < 17; index++)
        {
            expected += (index * 10 + element) * (index == 1 ? 2 : index == 2 ? 3 : index == 15 ? 4 : index == 16 ? 5 : 1);
        }
    }
    PYCO_SCRIPT_CHECK(context, total == expected);
    destroy(running);
    destroy(program);
    destroy(host);
}

namespace
{
    struct state_t
    {
        string_t name;
        array_t<string_t> tags;
        int32_t turns;
    };
    struct running_t
    {
        const program_t *program;
        call_status_t status;
        uint32_t done;
        uint32_t past; // how many more than it was lent the host's function asks for
        string_t *tag;        // in an array of a state's, which the host's function writes over, or tries to
        string_t *own;        // two of the host's own, which its function starts a batch over
        bool said;            // whether that batch was refused for the entry's own allocator
        uint32_t written;     // how often it could
    };
} // namespace

static const char HOLDING[] = R"(import scene

state :: struct { name string, tags []string, turns int }

update :: function(id int, &mutable s state, suffix string) string {
    s.name += suffix
    s.tags.push("tag {id}")
    s.turns += 1
    return "{s.name}/{s.tags.length()}"
}

count :: function(&names []string, &mutable total int) { total += names.length() }

rename :: function(&mutable name string, suffix string) { name += suffix }
all :: function(&mutable names span[string]) { scene.run(&mutable names) }

touched :: function(id int, &mutable s state) {
    scene.touch(id)
    s.turns += 10
}

spelled :: function(id int, &mutable length int) {
    text := "{id}/{length}"
    assert(length > 0, "none for {text}")
    length = text.length()
}

begins :: function() { scene.begin() }
)";

static const char *const UPDATE = "function(id int, &mutable s main.state, suffix string) string";
static const text_t SUFFIXES[4] = {{.data = "a!", .length = 2}, {.data = "", .length = 0}, {.data = "a suffix longer than the rest", .length = 29}, {.data = "d", .length = 1}};
static const char *const UPDATED[4] = {"a!/1", "/1", "a suffix longer than the rest/1", "d/1"};
static int32_t _ids[4] = {0, 1, 2, 3};

static call_status_t _update(context_t *running, const program_t *program, state_t *states, uint32_t first, string_t *given, argument_kind_t kind, const text_t *suffixes)
{
    batch_value_t values[] = {_from(&_ids[first], 4), _from(&states[first], sizeof(state_t)), _from(&suffixes[first], sizeof(text_t)), _from(&given[first], sizeof(string_t))};
    values[1].value.kind = kind;
    values[2].value.kind = argument_kind_t::text;
    return run_batch(running, find(program, "update", UPDATE), 4 - first, values, 4);
}

// Whether the first `done` states have been updated once, and those past the next are as they began.
static bool _is_updated(const state_t *states, const string_t *given, uint32_t done)
{
    bool right = true;
    for (uint32_t index = 0; index < 4; index++)
    {
        const span_t<const string_t> tags = elements_of(states[index].tags);
        const text_t name = text_of(states[index].name);
        bool updated = states[index].turns == 1 && tags.count == 1 && text_of(tags.first[0]).length == 5 && text_of(tags.first[0]).data[4] == '0' + static_cast<char>(index) && name.length == SUFFIXES[index].length &&
                       same_text(text_of(given[index]), UPDATED[index]);
        right = right && (index < done ? updated : index == done || (states[index].turns == 0 && tags.count == 0 && name.length == 0 && text_of(given[index]).length == 0));
    }
    return right;
}

static void _run_lent(host_call_t *call, void *)
{
    running_t *asked = static_cast<running_t *>(user_data(call));
    const span_t<string_t> lent = *static_cast<const span_t<string_t> *>(argument_bytes(call, 0, sizeof(span_t<string_t>)));
    batch_value_t values[] = {_from(lent.first, sizeof(string_t)), _from(&SUFFIXES[0], sizeof(text_t))};
    values[1].value.kind = argument_kind_t::text;
    asked->status = run_batch(context_of(call), find(asked->program, "rename", "function(&mutable name string, suffix string)"), lent.count + asked->past, values, 2);
    asked->done = elements_done(context_of(call));
}

static void _run_own(host_call_t *call, void *)
{
    running_t *asked = static_cast<running_t *>(user_data(call));
    batch_value_t values[] = {_from(asked->own, sizeof(string_t)), _from(&SUFFIXES[0], sizeof(text_t))};
    values[0].value.kind = argument_kind_t::owned;
    values[1].value.kind = argument_kind_t::text;
    asked->status = run_batch(context_of(call), find(asked->program, "rename", "function(&mutable name string, suffix string)"), 2, values, 2);
    asked->done = elements_done(context_of(call));
    asked->said = same_text(trap_message(context_of(call)), "`rename`: argument 0 is the host's own, and the entry this one would stand inside has an allocator of its own, whose memory it would keep");
}

static void _touch(host_call_t *call, int32_t)
{
    running_t *asked = static_cast<running_t *>(user_data(call));
    asked->written += assign(context_of(call), asked->tag, {.data = "written over", .length = 12}) ? 1 : 0;
}

static program_t *_holding(test::context_t *context, host_t *host, const char *text)
{
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    if (compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program) != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    return program;
}

void a_batch_holds_what_a_call_does(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t runs = {.name = "run", .signature = "function(&mutable names span[string])", .called = _run_lent, .effect = effect_t::may_call_script};
    const function_row_t begins = {.name = "begin", .signature = "function()", .called = _run_own, .effect = effect_t::may_call_script};
    PYCO_SCRIPT_CHECK(context, add_function(scene, &runs) && add_function(scene, &begins) && add_function(scene, "touch", _touch, {.effect = effect_t::writes, .traps = {}}) && is_valid(host));
    program_t *program = _holding(context, host, HOLDING);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const host_type_t type = type_spelled("main.state");
    // Each allocation refused in turn: the batch ends at an element, those before it done and given.
    uint32_t refused = 0;
    uint32_t ended[5] = {};
    for (uint64_t at = 1; at < 400; at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        state_t states[4] = {};
        string_t given[4] = {};
        bool right = true;
        bool whole = false;
        if (running != nullptr)
        {
            const call_status_t status = _update(running, program, states, 0, given, argument_kind_t::owned, SUFFIXES);
            const uint32_t done = elements_done(running);
            whole = status == call_status_t::returned;
            right = whole != (core::refused_count(&tracking) > 0); // one that `destroy` below asks for may be refused after
            right = right && _is_updated(states, given, done) && (whole ? done == 4 : done < 4 && (status == call_status_t::mismatched || trap(running).kind == trap_kind_t::out_of_memory));
            ended[done]++;
            for (state_t &state : states)
            {
                right = destroy(running, program, type, &state, sizeof(state)) && right;
            }
        }
        bool reached = core::refused_count(&tracking) > 0;
        destroy(running);
        right = right && (reached || whole) && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!right)
        {
            printf("allocation %llu refused: %s, %llu left, %llu errors\n", static_cast<unsigned long long>(at), whole ? "whole" : "not whole", static_cast<unsigned long long>(core::live_count(&tracking)), static_cast<unsigned long long>(core::error_count(&tracking)));
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&tracking);
        refused += reached ? 1 : 0;
        if (!reached || !right)
        {
            break;
        }
    }
    printf("pyco-script-api-tests: a batch over states: %u allocations refused in turn, %u, %u, %u and %u with 0 to 3 elements done\n", refused, ended[0], ended[1], ended[2], ended[3]);
    PYCO_SCRIPT_CHECK(context, refused > 10 && ended[1] > 0 && ended[2] > 0 && ended[3] > 0);

    core::tracking_allocator_t tracking = {.parent = context->allocator};
    running_t asked = {.program = program, .status = call_status_t::none, .done = 0, .past = 0, .tag = nullptr, .own = nullptr, .said = false, .written = 0};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &asked});
    state_t states[4] = {};
    string_t given[4] = {};
    // What the context alone holds, lent as the host's own by one element: nothing runs. Given back by it, it is taken.
    string_t made = {};
    PYCO_SCRIPT_CHECK(context, make_text(running, {.data = "the context's", .length = 13}, &made));
    states[2].name = made;
    PYCO_SCRIPT_CHECK(context, _update(running, program, states, 0, given, argument_kind_t::owned, SUFFIXES) == call_status_t::mismatched && elements_done(running) == 0 && states[0].turns == 0 &&
                                   _says(trap_message(running), "`update`: argument 1 holds a string that the context alone holds, and gives back: copy it into memory of your own first"));
    states[2].name = {};
    PYCO_SCRIPT_CHECK(context, _update(running, program, states, 0, given, argument_kind_t::value, SUFFIXES) == call_status_t::mismatched &&
                                   _says(trap_message(running), "`update`: argument 1 holds a string, an array, a map or an interface's value and is written: a batch writes the host's own alone, which `owned` lends"));
    // A text that is none, by its bytes and by its address, ends the batch at its element; the rest is a batch.
    text_t suffixes[4] = {SUFFIXES[0], SUFFIXES[1], SUFFIXES[2], SUFFIXES[3]};
    suffixes[2] = {.data = "\xFF", .length = 1};
    PYCO_SCRIPT_CHECK(context, _update(running, program, states, 0, given, argument_kind_t::owned, suffixes) == call_status_t::mismatched && elements_done(running) == 2 && states[2].turns == 0 &&
                                   _says(trap_message(running), "`update`: argument 2 is a text that is no UTF-8, at element 2") && same_text(text_of(given[1]), UPDATED[1]));
    suffixes[2] = {.data = nullptr, .length = 1};
    PYCO_SCRIPT_CHECK(context, _update(running, program, states, 2, given, argument_kind_t::owned, suffixes) == call_status_t::mismatched && elements_done(running) == 0 && _says(trap_message(running), "`update`: argument 2 is a text of no address"));
    PYCO_SCRIPT_CHECK(context, _update(running, program, states, 2, given, argument_kind_t::owned, SUFFIXES) == call_status_t::returned && elements_done(running) == 2 && _says(text_of(given[3]), UPDATED[3]) && _says(text_of(states[1].name), "") && states[3].turns == 1);
    // A string in the array of the last state's: no element's own bytes, and held while any of them runs, where a build
    // looks. Once none does, it is the host's to write over.
    asked.tag = const_cast<string_t *>(elements_of(states[3].tags).first);
    const batch_value_t touching[] = {_from(&_ids[0], 4), {.value = {.address = states, .size = sizeof(state_t), .kind = argument_kind_t::owned}, .stride = sizeof(state_t)}};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "touched", "function(id int, &mutable s main.state)"), 4, touching, 2) == call_status_t::returned && states[3].turns == 11 && asked.written == (PYCO_SCRIPT_ASSERTS != 0 ? 0 : 4));
    PYCO_SCRIPT_CHECK(context, assign(running, asked.tag, {.data = "written over", .length = 12}) && _says(text_of(*asked.tag), "written over"));
    // Another program's array, whose types are numbered otherwise, by one element.
    program_t *other = _holding(context, nullptr, "first :: struct { a ?int, b [2]float, c [int: bool] }\nsecond :: struct { d []first }\nmain :: function(names []string, &s second) int { return names.length() + s.d.length() }\n");
    PYCO_SCRIPT_REQUIRE(context, other != nullptr);
    array_t<string_t> names[3] = {};
    const string_t none[2] = {};
    PYCO_SCRIPT_CHECK(context, make_array(running, program, type_spelled("[]string"), none, 2, sizeof(string_t), &names[0]) && make_array(running, other, type_spelled("[]string"), none, 2, sizeof(string_t), &names[1]) &&
                                   make_array(running, program, type_spelled("[]string"), none, 1, sizeof(string_t), &names[2]));
    int32_t total = 0;
    const batch_value_t counting[] = {_from(&names[0], sizeof(names[0])), _from(&total, 0)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "count", "function(&names []string, &mutable total int)"), 3, counting, 2) == call_status_t::mismatched && elements_done(running) == 1 && total == 2 &&
                                   _says(trap_message(running), "`count`: argument 0 is an array of another program's: make it one of this program's by `make_array`, at element 1"));
    for (state_t &state : states)
    {
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &state, sizeof(state)));
    }
    // An allocator of the batch's own: every element's memory is of it, and all of it back by the end, a trap's too.
    core::tracking_allocator_t run = {.parent = context->allocator};
    const call_options_t options = {.run_allocator = core::allocator_of(&run), .step_budget = 0};
    const function_t spelled = find(program, "spelled", "function(id int, &mutable length int)");
    int32_t lengths[4] = {10, 2000, 0, 4};
    const batch_value_t spelling[] = {_from(&_ids[0], 4), _from(&lengths[0], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, spelled, 4, spelling, 2, options) == call_status_t::trapped && elements_done(running) == 2 && _says(trap_message(running), "none for 2/0"));
    PYCO_SCRIPT_CHECK(context, lengths[0] == 4 && lengths[1] == 6 && lengths[3] == 4 && core::allocation_count(&run) >= 3 && core::live_count(&run) == 0);
    lengths[2] = 1;
    PYCO_SCRIPT_CHECK(context, run_batch(running, spelled, 4, spelling, 2, options) == call_status_t::returned && lengths[1] == 3 && lengths[2] == 3 && core::allocation_count(&run) >= 7 && core::live_count(&run) == 0);
    // What outlives the batch takes none: a string of the host's own, also inside an entry that has such an allocator.
    const uint64_t made_before = core::allocation_count(&run);
    string_t outlives[2] = {};
    batch_value_t renaming[] = {_from(&outlives[0], sizeof(string_t)), _from(&SUFFIXES[0], sizeof(text_t))};
    renaming[0].value.kind = argument_kind_t::owned;
    renaming[1].value.kind = argument_kind_t::text;
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "rename", "function(&mutable name string, suffix string)"), 2, renaming, 2, options) == call_status_t::mismatched && elements_done(running) == 0 &&
                                   _says(trap_message(running), "`rename`: it leaves its host a string, an array or a map, which may outlive the call: it takes no allocator of its own"));
    PYCO_SCRIPT_CHECK(context, core::allocation_count(&run) == made_before && text_of(outlives[0]).length == 0);
    asked.own = outlives;
    for (uint32_t given_one = 0; given_one < 2; given_one++)
    {
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "begins", "function()"), nullptr, 0, given_one == 1 ? options : call_options_t{}) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, asked.status == (given_one == 1 ? call_status_t::mismatched : call_status_t::returned) && asked.done == (given_one == 1 ? 0 : 2) && asked.said == (given_one == 1) && _says(text_of(outlives[0]), "a!"));
    }
    PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("string"), &outlives[0], sizeof(string_t)) && core::live_count(&run) == 0 && core::error_count(&run) == 0);
    core::destroy(&run);
    // A batch that a host's function starts over what the script lent it, which the script holds whoever owns it.
    string_t own[4] = {};
    for (uint32_t turn = 0; turn < 3; turn++)
    {
        asked.past = turn == 1 ? 1 : 0;
        const span_t<string_t> all = {.first = own, .count = 3, .stride = sizeof(string_t)};
        const argument_t lending[] = {{.address = &all, .size = sizeof(all), .kind = argument_kind_t::owned}};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "all", "function(&mutable names span[string])"), lending, 1) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, asked.status == (turn == 1 ? call_status_t::mismatched : call_status_t::returned) && asked.done == (turn == 1 ? 0 : 3));
    }
    PYCO_SCRIPT_CHECK(context, _says(text_of(own[0]), "a!a!") && _says(text_of(own[1]), "") && _says(text_of(own[2]), "a suffix longer than the resta suffix longer than the rest") && _says(text_of(own[3]), ""));
    for (string_t &text : own)
    {
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("string"), &text, sizeof(text)));
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(other);
    destroy(program);
    destroy(host);
}

void an_element_leaves_nothing_in_its_frame(test::context_t *context)
{
    // A struct with a string stands in the function's own memory by its first element's end; the second traps before it
    // has one, and what it lets go of is what it made, nothing of the first's. By the short turn, and by the whole one,
    // whose elements have a text each.
    static const char LEAVING[] = "part :: struct { name string, count int }\nfill :: function(&mutable at part, n int) {\n    at.name = \"part {n}\"\n    at.count = n\n}\n"
                                  "plain :: function(&mutable out int, n int) {\n    share := 100 / (n - 1)\n    held := part{}\n    fill(&mutable held, n)\n    out = share + held.name.length()\n}\n"
                                  "texts :: function(&mutable out int, n int, text string) {\n    share := 100 / (n - 1)\n    held := part{}\n    fill(&mutable held, n)\n    out = share + held.name.length() + text.length()\n}\n";
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {};
        options.unoptimized = form % 2 == 0;
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = LEAVING, .length = sizeof(LEAVING) - 1}, options, &program) == compiled_t::compiled);
        destroy(compiler);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        const bool texts = form >= 2;
        const function_t leaving = texts ? find(program, "texts", "function(&mutable out int, n int, text string)") : find(program, "plain", "function(&mutable out int, n int)");
        int32_t outs[4] = {};
        int32_t numbers[4] = {0, 1, 2, 3};
        const text_t given[4] = {{.data = "a", .length = 1}, {.data = "bc", .length = 2}, {.data = "def", .length = 3}, {.data = "", .length = 0}};
        batch_value_t values[] = {_from(&outs[0], 4), _from(&numbers[0], 4), _from(&given[0], sizeof(text_t))};
        values[2].value.kind = argument_kind_t::text;
        PYCO_SCRIPT_CHECK(context, run_batch(running, leaving, 4, values, texts ? 3 : 2) == call_status_t::trapped && elements_done(running) == 1 && trap(running).kind == trap_kind_t::division_by_zero && outs[0] == (texts ? -93 : -94) && outs[1] == 0);
        batch_value_t rest[] = {_from(&outs[2], 4), _from(&numbers[2], 4), _from(&given[2], sizeof(text_t))};
        rest[2].value.kind = argument_kind_t::text;
        PYCO_SCRIPT_CHECK(context, run_batch(running, leaving, 2, rest, texts ? 3 : 2) == call_status_t::returned && outs[2] == (texts ? 109 : 106) && outs[3] == 56);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
}

// An allocator whose freed blocks are written over and never given out again: what reads one reads that.
static void *_allocate_once(void *arena, size_t size, size_t alignment)
{
    const allocator_t *from = allocator_of(static_cast<arena_t *>(arena));
    return from->allocate(from->user_data, size, alignment);
}

static void _spoil(void *, void *pointer, size_t size, size_t)
{
    memset(pointer, 0xDD, size);
}

// AQ755: the elements of a batch stand in an array that an entry gave, which the context holds until the next one ends;
// and the reason that element 2 is refused is read from it all the same.
void a_batch_says_why_while_all_of_it_stands(test::context_t *context)
{
    static const char TEXT[] = "tag :: enum { low, high = 7 }\n"
                               "mark :: function(kind tag) int {\n    return int(kind)\n}\n"
                               "kinds :: function(n int) []int {\n    return [n, 0, 3, n]\n}\n";
    static uint8_t memory[1 << 18];
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    arena_t arena;
    initialize(&arena, memory, sizeof(memory));
    const allocator_t once = {.allocate = _allocate_once, .reallocate = nullptr, .free = _spoil, .user_data = &arena};
    context_t *running = create_context({.allocator = &once});
    array_t<int32_t> kinds = {};
    const int32_t n = 7;
    const argument_t giving[] = {{.address = &n, .size = sizeof(n), .kind = argument_kind_t::value}, {.address = &kinds, .size = sizeof(kinds), .kind = argument_kind_t::value}};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "kinds", "function(n int) []int"), giving, 2) == call_status_t::returned);
    const span_t<const int32_t> given = elements_of(kinds);
    int32_t marks[4] = {};
    const batch_value_t marking[] = {_from(const_cast<int32_t *>(given.first), 4), _from(&marks[0], 4)};
    PYCO_SCRIPT_CHECK(context, given.count == 4 && run_batch(running, find(program, "mark", "function(kind main.tag) int"), 4, marking, 2) == call_status_t::mismatched && elements_done(running) == 2 && marks[0] == 7 && marks[1] == 0);
    PYCO_SCRIPT_CHECK(context, _says(trap_message(running), "`mark`: argument 0 holds 3, which is no case of `tag`, at element 2"));
    PYCO_SCRIPT_CHECK(context, given.first[0] == static_cast<int32_t>(0xDDDDDDDD)); // and it is gone with the entry
    destroy(running);
    destroy(program);
}

namespace
{
    // `main.note` and `main.held` as a host has them.
    struct note_t
    {
        uint32_t tag;
        string_t text;
    };

    struct held_t
    {
        note_t what;
        optional_t<note_t> maybe;
        int32_t n;
    };
} // namespace

static const char HELD[] = "note :: enum { empty, said(text string), placed(at int) }\n"
                           "held :: struct { what note, maybe ?note, n int }\n"
                           "step :: function(&mutable s held) int {\n    s.n += 1\n    return s.n\n}\n"
                           "named :: function(n int) string {\n    return \"a name of its own, {n}\"\n}\n";

// AQ754: what a batch is lent as its host's own is asked who holds it before the first element runs, where the context
// has something of its own to tell it from. An element that is no value of its type ends the batch at its turn, so
// neither its tag nor a word in it is read before, nor anything after it.
void a_batch_reads_no_element_before_its_turn(test::context_t *context)
{
    static const char *const SAID[] = {"`step`: argument 0, its field `what` has a tag of 77, which is no case of `note`, at element 2",
                                       "`step`: argument 0, its field `maybe` is `none`, and holds something still: `destroy` what it holds, or begin it from `{}`, at element 2",
                                       "`step`: argument 0, its field `maybe` is `none`, and holds something still: `destroy` what it holds, or begin it from `{}`, at element 2"};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = HELD, .length = sizeof(HELD) - 1}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, layout_of(program, type_spelled("main.held")).size == sizeof(held_t));
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    const function_t step = find(program, "step", "function(&mutable s main.held) int");
    for (uint32_t which = 0; which < 6; which++)
    {
        // With nothing the context alone holds, and with a string an entry gave.
        string_t given = {};
        int32_t one = 1;
        const argument_t naming[] = {{.address = &one, .size = sizeof(one), .kind = argument_kind_t::value}, {.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}};
        release_results(running);
        PYCO_SCRIPT_CHECK(context, which % 2 == 0 || call(running, find(program, "named", "function(n int) string"), naming, 2) == call_status_t::returned);
        held_t states[4];
        memset(&states[0], 0, sizeof(states));
        memset(&states[3], 0xA5, sizeof(states[3]));
        const bool named = assign(running, &states[0].what.text, {.data = "the first one's own", .length = 19});
        states[0].what.tag = 1;
        states[2].what.tag = which / 2 == 0 ? 77 : 0;
        states[2].maybe.held.tag = which / 2 == 1 ? 77 : which / 2 == 2 ? 1 : 0;
        memset(&states[2].maybe.held.text, which / 2 == 2 ? 0xA5 : 0, sizeof(string_t));
        int32_t counts[4] = {};
        const batch_value_t stepping[] = {{.value = {.address = &states[0], .size = sizeof(held_t), .kind = argument_kind_t::owned}, .stride = sizeof(held_t)}, _from(&counts[0], 4)};
        const call_status_t status = run_batch(running, step, 4, stepping, 2);
        const bool right = named && status == call_status_t::mismatched && elements_done(running) == 2 && counts[0] == 1 && counts[1] == 1 && states[1].n == 1 && _says(trap_message(running), SAID[which / 2]);
        if (!right)
        {
            printf("%u: status %u, %u done, `%.*s`\n", which, static_cast<uint32_t>(status), elements_done(running), static_cast<int>(trap_message(running).length), trap_message(running).data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        PYCO_SCRIPT_CHECK(context, run_batch(running, step, 2, stepping, 2) == call_status_t::returned && counts[1] == 2 && _says(text_of(states[0].what.text), "the first one's own"));
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("main.held"), &states[0], sizeof(held_t)));
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
}

namespace
{
    struct stepping_t
    {
        const program_t *program;
        context_t *running;
        core::array_t<held_t> states;
        core::array_t<int32_t> counts;
    };
} // namespace

// `count` states of the host's own in one batch, beside a string that the context alone holds.
static bool _steps(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    stepping_t *stepping = static_cast<stepping_t *>(user_data);
    PYCO_SCRIPT_UNUSED(context);
    string_t given = {};
    const int32_t one = 1;
    const argument_t naming[] = {{.address = &one, .size = sizeof(one), .kind = argument_kind_t::value}, {.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}};
    bool made = core::resize(&stepping->states, count) && core::resize(&stepping->counts, count);
    if (!made)
    {
        return false;
    }
    memset(stepping->states.data, 0, sizeof(held_t) * size_t{count});
    made = call(stepping->running, find(stepping->program, "named", "function(n int) string"), naming, 2) == call_status_t::returned;
    const batch_value_t values[] = {{.value = {.address = stepping->states.data, .size = sizeof(held_t), .kind = argument_kind_t::owned}, .stride = sizeof(held_t)}, _from(stepping->counts.data, 4)};
    clock_t started = clock();
    made = made && run_batch(stepping->running, find(stepping->program, "step", "function(&mutable s main.held) int"), count, values, 2) == call_status_t::returned;
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    return made && stepping->counts.data[count - 1] == 1;
}

void a_batch_grows_with_what_it_is_lent(test::context_t *context)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = HELD, .length = sizeof(HELD) - 1}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    stepping_t stepping = {.program = program, .running = create_context({.allocator = context->allocator}), .states = {.allocator = context->allocator}, .counts = {.allocator = context->allocator}};
    const char *const PHASES[1] = {"states of the host's own, each with an enum and an optional, in one batch"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, PHASES, 1, _steps, &stepping, 20000));
    core::destroy(&stepping.states);
    core::destroy(&stepping.counts);
    destroy(stepping.running);
    destroy(program);
}
