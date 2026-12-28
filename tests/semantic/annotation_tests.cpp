// tests/semantic/annotation_tests.cpp - annotations in the checker (docs/language/19, plans/007-boundary 05-2): every
// target by every kind of declaration; every type a parameter may have, given in every way, its value read back; each
// mistake at its place, told once, with its note and its fix; and what an annotation counts as a use of.

#include "programs.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    enum class rank_t : uint8_t
    {
        low = 1,
        high = 4,
    };

    struct spot_t
    {
        float32_t x;
        int32_t steps[2];
    };

    struct number_t
    {
        int32_t value = 7;
    };

    struct ranked_t
    {
        rank_t value = rank_t::high;
    };

    struct range_t
    {
        float32_t high = 20.0f; // before `low`, so a parameter's place in the struct is not its place in the list
        float32_t low = 0.0f;
        string_t unit = {};
        int32_t step = 1;
    };
} // namespace

// What an annotation stands on, 19's eleven in their order, as E1902's note names each.
static const char *const TARGETS[] = {"a function", "a method", "a constant", "a struct", "an enum", "an enum's case", "an interface", "an interface's member", "a type definition", "a field", "a parameter"};
static const char *const TARGET_NAMES[] = {"on_function", "on_method", "on_constant", "on_struct", "on_enum", "on_case", "on_interface", "on_member", "on_type", "on_field", "on_parameter"};

// A program with a place for an annotation before each kind of declaration, `$` and a letter.
static const char *const PLACES_TEXT = R"($A
export step :: function($K amount int) int {
    return amount
}
$B export kept.more :: function(
    $L n int, m int) int {
    return this.count + n + m
}
$C
export LIMIT :: 5
$D export kept :: struct {
    $J count int = 1,
    other int
}
$E export level :: enum {
    $F low,
    high
}
export shape :: enum { round(
    $M radius float), flat }
$G export sized :: interface {
    $H size :: function(
        $N times int) int }
$I
export metres :: distinct int
$O export other :: kept
$P export called :: function(int) int
$Q
export largest :: function[T]($R a T) T { return a }
export box[T] :: struct {
    $S held T }
)";

struct place_t
{
    char letter;
    uint32_t target; // its place among the eleven
};
static const place_t PLACES[] = {{'A', 0}, {'B', 1}, {'C', 2}, {'D', 3}, {'E', 4}, {'F', 5}, {'G', 6}, {'H', 7}, {'I', 8}, {'J', 9}, {'K', 10}, {'L', 10}, {'M', 9}, {'N', 10}, {'O', 8}, {'P', 8}, {'Q', 0}, {'R', 10}, {'S', 9}};

// PLACES_TEXT with `written` at the place of `letter` and nothing at the others; the line it stands on, from 1.
static uint32_t _placed(char letter, const char *written, char *out, uint32_t capacity)
{
    uint32_t length = 0;
    uint32_t line = 1;
    uint32_t found = 0;
    for (const char *at = PLACES_TEXT; *at != 0; at++)
    {
        if (*at == '$')
        {
            at++;
            const bool here = *at == letter;
            found = here ? line : found;
            length += static_cast<uint32_t>(snprintf(out + length, capacity - length, "%s", here ? written : ""));
            continue;
        }
        line += *at == '\n' ? 1 : 0;
        out[length++] = *at;
    }
    out[length] = 0;
    return found;
}

static host_t *_marking_host(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    bool kept = add_annotation(host, "anywhere", {.targets = 0, .repeatable = true}) && add_annotation(host, "on_two", {.targets = ON_PARAMETER | ON_FIELD, .repeatable = false}) &&
                add_annotation(host, "on_three", {.targets = ON_TYPE | ON_FUNCTION | ON_CASE, .repeatable = false});
    for (uint32_t target = 0; target < PYCO_SCRIPT_COUNT_OF(TARGETS); target++)
    {
        kept = add_annotation(host, TARGET_NAMES[target], {.targets = 1u << target, .repeatable = false}) && kept;
    }
    PYCO_SCRIPT_CHECK(context, kept && is_valid(host));
    host::close(&host->registry);
    return host;
}

void an_annotation_goes_where_its_host_says(test::context_t *context)
{
    host_t *host = _marking_host(context);
    const host::declarations_t declared = host::declarations(&host->registry);
    uint32_t rows = 0;
    uint32_t wrong = 0;
    for (const place_t &place : PLACES)
    {
        for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(TARGETS) + 3; which++)
        {
            const bool single = which < PYCO_SCRIPT_COUNT_OF(TARGETS);
            const char *const name = single ? TARGET_NAMES[which] : which == PYCO_SCRIPT_COUNT_OF(TARGETS) ? "anywhere" : which == PYCO_SCRIPT_COUNT_OF(TARGETS) + 1 ? "on_two" : "on_three";
            const bool right = single ? which == place.target
                                      : which == PYCO_SCRIPT_COUNT_OF(TARGETS) || (which == PYCO_SCRIPT_COUNT_OF(TARGETS) + 1 ? place.target == 9 || place.target == 10 : place.target == 8 || place.target == 0 || place.target == 5);
            // Alone, twice, and beside another that is right anywhere.
            for (uint32_t way = 0; way < 3; way++)
            {
                char written[96];
                char text[2048];
                char expected[512];
                snprintf(written, sizeof(written), way == 0 ? "@%s" : way == 1 ? "@%s @%s" : "@anywhere @%s @anywhere", name, name);
                const uint32_t line = _placed(place.letter, written, text, sizeof(text));
                char error[192] = "";
                if (!right)
                {
                    snprintf(error, sizeof(error), "E1902 main.pyco:%u `@%s`\n  note `@%s` goes on %s\n", line, name, name, single ? TARGETS[which] : which == PYCO_SCRIPT_COUNT_OF(TARGETS) + 1 ? "a field or a parameter" : "a function, an enum's case or a type definition");
                }
                const bool twice = right && way == 1 && which != PYCO_SCRIPT_COUNT_OF(TARGETS);
                snprintf(expected, sizeof(expected), "%s%s", error, way == 1 && !right ? error : "");
                if (twice)
                {
                    snprintf(expected, sizeof(expected), "E1909 main.pyco:%u `@%s`\n", line, name);
                }
                const program_file_t file = {"main.pyco", text};
                compiled_program_t compiled = {};
                compile_hosted(context->allocator, context->allocator, &file, 1, nullptr, &declared, &compiled);
                const uint32_t kept = compiled.model.annotations.count;
                const uint32_t wanted = (right && !twice ? (way == 1 ? 2u : 1u) : twice ? 1u : 0u) + (way == 2 ? 2u : 0u);
                if (!lists_as(context, &compiled, expected, name) || kept != wanted)
                {
                    printf("%s at %c, way %u: %u uses kept of %u\n", name, place.letter, way, kept, wanted);
                    wrong++;
                }
                rows++;
                destroy_program(&compiled);
            }
        }
    }
    printf("pyco-script-semantic-tests: annotations by their targets: %u programs, %u wrong\n", rows, wrong);
    PYCO_SCRIPT_CHECK(context, wrong == 0 && rows == PYCO_SCRIPT_COUNT_OF(PLACES) * (PYCO_SCRIPT_COUNT_OF(TARGETS) + 3) * 3);
    destroy(host);
}

// ---- arguments ------------------------------------------------------------------------------------------------------

namespace
{
    // A type a parameter may have: how a script writes it, two values of it, the second what a script's function gives,
    // and the text the checker's constant of each has.
    struct given_type_t
    {
        const char *id;
        const char *type;
        const char *literal;
        const char *other;
        uint32_t size;
        uint32_t alignment;
    };
} // namespace

static constexpr given_type_t ARGUMENTS[] = {
    {"bool", "bool", "true", "3 > 4", 1, 1},
    {"int8", "int8", "-5", "int8(12)", 1, 1},
    {"int16", "int16", "300", "int16(-4)", 2, 2},
    {"int", "int", "7", "3 * 4", 4, 4},
    {"int64", "int64", "9000000000", "int64(5) * 9000000000", 8, 8},
    {"uint8", "uint8", "200", "uint8(3)", 1, 1},
    {"uint16", "uint16", "60000", "uint16(1)", 2, 2},
    {"uint32", "uint32", "4000000000", "uint32(9)", 4, 4},
    {"uint64", "uint64", "12000000000", "uint64(1)", 8, 8},
    {"float", "float", "1.5", "2.0 * 0.25", 4, 4},
    {"float64", "float64", "2.25", "float64(3)", 8, 8},
    {"rank", "game.rank", "game.rank.high", "if 1 > 2 then game.rank.high else game.rank.low", 1, 1},
    {"string", "string", "\"shown\"", "\"{1 + 2} of {3}\"", 8, 8},
    {"vec3", "vec3", "vec3(1.0, 2.0, 3.0)", "vec3(0.5) * 2.0", 12, 4},
    {"mat3", "mat3", "mat3{}", "mat3(vec3(1.0, 0.0, 1.0), vec3(1.0, 2.0, 0.0), vec3(0.0, 0.0, 3.0))", 36, 4},
    {"spot", "game.spot", "game.spot { .x = 1.5, .steps = [3, 4] }", "game.spot{}", 12, 4},
    {"maybe", "?int", "none", "2 + 3", 8, 4},
    {"maybe_text", "?string", "\"held\"", "?string{}", 16, 8},
    {"three", "[3]int", "[1, 2, 3]", "[3]int{}", 12, 4},
    {"ints", "[]int", "[1, 2, 3]", "[]int{}", 8, 8},
    {"texts", "[]string", "[\"a\", \"b\"]", "[\"n {1 + 1}\"]", 8, 8},
    {"spots", "[]game.spot", "[game.spot { .x = 1.0 }]", "[game.spot{}, game.spot { .steps = [1, 2] }]", 8, 8},
};

void an_annotations_arguments_are_held_to_its_parameters(test::context_t *context)
{
    // Each type by position and by its name, before and after an argument by name, as a literal, a module's constant,
    // a script's call and nothing at all; the value the model has against the same constant's own.
    host_t *host = create_host(context->allocator);
    const module_t game = add_module(host, "game");
    PYCO_SCRIPT_REQUIRE(context, add_enum<rank_t>(game, "rank", {{"low", rank_t::low}, {"high", rank_t::high}}) && add_type(game, "spot", {field("x", &spot_t::x), field("steps", &spot_t::steps)}));
    const int32_t seven = 7;
    alignas(16) static const uint8_t zeros[64] = {};
    for (const given_type_t &argument : ARGUMENTS)
    {
        // `value T, other int = 7`, and `@optional_...` whose value may be left out.
        char name[40];
        const shared_type_t type = {.text = argument.type, .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
        const shared_type_t number = {.text = "int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
        const bool text = strcmp(argument.id, "string") == 0;
        annotation_parameter_row_t parameters[] = {{.name = "value", .type = type, .offset = 16, .size = argument.size, .left_out = nullptr, .left_out_size = 0}, {.name = "other", .type = number, .offset = 4, .size = 4, .left_out = &seven, .left_out_size = 4}};
        for (uint32_t optional = 0; optional < 2; optional++)
        {
            snprintf(name, sizeof(name), "%s_%s", optional == 0 ? "holds" : "may_hold", argument.id);
            parameters[0].left_out = optional == 0 ? nullptr : strcmp(argument.id, "rank") == 0 ? static_cast<const void *>("\4") : zeros;
            parameters[0].left_out_size = optional == 0 || text ? 0 : argument.size;
            const annotation_row_t row = {.name = name, .size = 64, .alignment = 16, .parameters = parameters, .parameter_count = 2, .targets = 0, .repeatable = false};
            PYCO_SCRIPT_CHECK(context, add_annotation(host, &row));
        }
    }
    const text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    // `$V` the value written out, `$O` another of the type; `@$` the use, and `EXPECTED` what it is to hold.
    struct way_t
    {
        const char *use;
        const char *expected; // of `value`
        const char *other;
    };
    static const char TWICE[] = "@holds_$I($V, value = $O)"; // one mistake, whatever the type asks of its values (AQ742)
    static const way_t WAYS[] = {
        {"@holds_$I($V)", "$V", "7"},          {"@holds_$I(value = $V)", "$V", "7"},       {"@holds_$I($V, 3)", "$V", "3"},          {"@holds_$I($V, other = 3)", "$V", "3"},  {"@holds_$I(other = 3, value = $O)", "$O", "3"},
        {"@holds_$I(HELD)", "$O", "7"},        {"@holds_$I(given())", "$O", "7"},          {"@holds_$I(lib.HELD, 1 + 2)", "$V", "3"}, {"@holds_$I(lib.given(), 3,)", "$V", "3"}, {"@may_hold_$I($O)", "$O", "7"},
        {"@may_hold_$I", nullptr, "7"},        {"@may_hold_$I(other = -2)", nullptr, "-2"},    {TWICE, "$V", "7"},
    };
    uint32_t rows = 0;
    uint32_t wrong = 0;
    for (const given_type_t &argument : ARGUMENTS)
    {
        for (const way_t &way : WAYS)
        {
            char written[3][256];
            const char *const patterns[] = {way.use, way.expected != nullptr ? way.expected : strcmp(argument.id, "rank") == 0 ? "game.rank.high" : "$D", way.other};
            for (uint32_t part = 0; part < 3; part++)
            {
                uint32_t length = 0;
                for (const char *at = patterns[part]; *at != 0; at++)
                {
                    const bool marked = *at == '$';
                    at += marked ? 1 : 0;
                    char zero[64]; // what the host leaves out is all zeros, and `mat3{}` is the identity
                    snprintf(zero, sizeof(zero), strcmp(argument.id, "mat3") == 0 ? "mat3(vec3(0.0), vec3(0.0), vec3(0.0))" : "%s{}", argument.type);
                    const char *const put = *at == 'I' ? argument.id : *at == 'V' ? argument.literal : *at == 'O' ? argument.other : zero;
                    length += static_cast<uint32_t>(marked ? snprintf(written[part] + length, sizeof(written[part]) - length, "%s", put) : snprintf(written[part] + length, sizeof(written[part]) - length, "%c", *at));
                }
            }
            char text[2048];
            char library[1024];
            const bool imports = strstr(way.use, "lib.") != nullptr;
            const bool named = strstr(argument.type, "game.") != nullptr;
            snprintf(text, sizeof(text),
                     "%s%s\nexport HELD :: hold(%s)\nexport EXPECTED :: hold(%s)\nexport OTHER :: %s\ngiven :: function() %s { return %s }\nhold :: function(value %s) %s { return value }\nexport used :: function() %s { return given() }\n\n%s\nexport step :: function() {\n}\n",
                     named ? "import game\n" : "", imports ? "import lib\n" : "", argument.other, written[1], written[2], argument.type, argument.other, argument.type, argument.type, argument.type, written[0]);
            snprintf(library, sizeof(library), "%s\nexport HELD :: hold(%s)\nhold :: function(value %s) %s { return value }\nexport given :: function() %s { return %s }\n", named ? "import game\n" : "", argument.literal, argument.type, argument.type, argument.type,
                     argument.literal);
            const program_file_t files[] = {{"main.pyco", text}, {"lib.pyco", library}};
            compiled_program_t compiled = {};
            compile_hosted(context->allocator, context->allocator, files, imports ? 2 : 1, nullptr, &declared, &compiled);
            const bool twice = way.use == TWICE;
            char told[48];
            snprintf(told, sizeof(told), "E1907 main.pyco:%u `value`\n", named ? 10u : 9u);
            bool right = lists_as(context, &compiled, twice ? told : "", way.use) && (twice || compiled.model.annotations.count == 1);
            if (right && !twice)
            {
                // Its struct's fields in their places: `other`, then `value`.
                const semantic::value_t value = compiled.model.annotations.data[0].value;
                semantic::value_t wanted[2] = {};
                semantic::type_t type = semantic::TYPE_NONE; // of `value`
                for (uint32_t index = compiled.model.first_declared; index < compiled.model.symbols.count; index++)
                {
                    const semantic::symbol_row_t &row = compiled.model.symbols.data[index];
                    const core::string_view_t called = core::text_of(&compiled.interner, row.name);
                    wanted[0] = row.kind == semantic::symbol_kind_t::constant && core::equal(called, core::text("OTHER")) ? row.value : wanted[0];
                    if (row.kind == semantic::symbol_kind_t::constant && core::equal(called, core::text("EXPECTED")))
                    {
                        wanted[1] = row.value;
                        type = row.type;
                    }
                }
                for (uint32_t field = 0; field < 2; field++)
                {
                    core::string_builder_t shown[2] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
                    bool said = true;
                    for (uint32_t side = 0; side < 2 && said; side++)
                    {
                        const semantic::value_t held = side == 0 ? semantic::member(&compiled.model, value, field) : wanted[field];
                        said = held._value != 0 && (field == 0 ? semantic::append_constant(&shown[side], &compiled.model, held)
                                                               : semantic::append_text_form(&shown[side], &compiled.model, &compiled.program, &compiled.interner, type, held, nullptr, UINT64_MAX) == semantic::text_form_t::written);
                    }
                    if (!said || !core::equal(core::view(&shown[0]), core::view(&shown[1])) || (shown[0].bytes.count == 0 && strcmp(argument.id, "string") != 0))
                    {
                        printf("%s holds `%.*s`, not `%.*s`\n%s\n", field == 0 ? "`other`" : "`value`", static_cast<int>(shown[0].bytes.count), shown[0].bytes.data, static_cast<int>(shown[1].bytes.count), shown[1].bytes.data, text);
                        right = false;
                    }
                    core::destroy(&shown[0].bytes);
                    core::destroy(&shown[1].bytes);
                }
            }
            wrong += right ? 0 : 1;
            rows++;
            destroy_program(&compiled);
        }
    }
    printf("pyco-script-semantic-tests: annotations' arguments: %u programs, %u wrong\n", rows, wrong);
    PYCO_SCRIPT_CHECK(context, wrong == 0 && rows == PYCO_SCRIPT_COUNT_OF(ARGUMENTS) * PYCO_SCRIPT_COUNT_OF(WAYS));
    destroy(host);
}

// ---- mistakes -------------------------------------------------------------------------------------------------------

namespace
{
    struct mistake_t
    {
        const char *name;
        const char *text;
        const char *listed;
    };
} // namespace

void an_annotations_mistakes_are_each_told_once(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    const module_t game = add_module(host, "game");
    PYCO_SCRIPT_REQUIRE(context, add_enum<rank_t>(game, "rank", {{"low", rank_t::low}, {"high", rank_t::high}}));
    PYCO_SCRIPT_REQUIRE(context, add_annotation<range_t>(host, "range", {field("low", &range_t::low), optional_field("high", &range_t::high), optional_field("step", &range_t::step), optional_field("unit", &range_t::unit, "m")}, {.targets = ON_FIELD | ON_PARAMETER, .repeatable = false}));
    PYCO_SCRIPT_REQUIRE(context, add_annotation<number_t>(host, "count", {optional_field("value", &number_t::value)}, {.targets = 0, .repeatable = true}) && add_annotation(host, "mark", {.targets = 0, .repeatable = false}) && add_annotation(host, "mart", {.targets = 0, .repeatable = false}) &&
                                     add_annotation<ranked_t>(host, "ranked", {optional_field("value", &ranked_t::value)}, {.targets = 0, .repeatable = false}) && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const mistake_t MISTAKES[] = {
#define FIELD(use) "export kept :: struct {\n    " use " speed float\n}\n"
        {"right", FIELD("@range(1.0) @count @count(3) @mark"), ""},
        {"of a type that nothing imports", FIELD("@ranked"), ""},
        {"nothing given", FIELD("@range"), "E1905 main.pyco:2 `@range`\n"},
        {"only what may be left out", FIELD("@range(high = 2.0)"), "E1905 main.pyco:2 `@range(high = 2.0)`\n"},
        {"twice, by its place and its name", FIELD("@range(1.0, low = 2.0)"), "E1907 main.pyco:2 `low`\n"},
        {"twice, by its name", FIELD("@range(low = 1.0, low = 2.0)"), "E1907 main.pyco:2 `low`\n"},
        {"no such parameter", FIELD("@range(1.0, highest = 2.0)"), "E1906 main.pyco:2 `highest`\n"},
        {"one misspelled, and the same left out", FIELD("@range(lo = 1.0)"), "E1906 main.pyco:2 `lo`\n"},
        {"too many", FIELD("@range(1.0, 2.0, 1, \"m\", 4, 5)"), "E1908 main.pyco:2 `4`\n"},
        {"one to a mark", FIELD("@mark(1)"), "E1908 main.pyco:2 `1`\n"},
        {"another type", FIELD("@range(\"1\", 2.0)"), "E0506 main.pyco:2 `\"1\"`\n"},
        {"another type, by name", FIELD("@range(low = 1.0, step = 1.5)"), "E0305 main.pyco:2 `1.5`\n"},
        {"past its type", FIELD("@range(1.0, step = 3000000000)"), "E0304 main.pyco:2 `3000000000`\n"},
        {"a second positional after a named one", FIELD("@range(low = 1.0, 2.0)"), "E1904 main.pyco:2 `2.0`\n"},
        {"an unknown name in one", FIELD("@range(MISSING)"), "E0202 main.pyco:2 `MISSING`\n"},
        {"no constant", "count :: 1\nexport kept :: struct {\n    @range(float(random)) speed float\n}\n", "E0206 main.pyco:1 `count`\nE0202 main.pyco:3 `random`\n"},
        {"a trap in one", FIELD("@range(1.0 / float(1 - 1)) @count(1 / (1 - 1))"), "E0309 main.pyco:2 `1.0 / float(1 - 1)`\nE0306 main.pyco:2 `(1 - 1)`\n"},
        {"not registered", FIELD("@inspect"), "E1901 main.pyco:2 `@inspect`\n"},
        {"not registered, its arguments' own mistakes", FIELD("@inspect(MISSING, a = \"b\" + 1)"), "E1901 main.pyco:2 `@inspect`\nE0202 main.pyco:2 `MISSING`\nE0301 main.pyco:2 `\"b\" + 1`\n  label main.pyco:2 `\"b\"` this is `string`\n  label main.pyco:2 `1` this is `untyped integer`\n"},
        {"twice where it may not repeat", FIELD("@range(1.0) @range(2.0) @range(3.0)"), "E1909 main.pyco:2 `@range`\nE1909 main.pyco:2 `@range`\n"},
        {"twice where it doesn't stand", "@range(1.0) @range(2.0)\nexport step :: function() {\n}\n", "E1902 main.pyco:1 `@range`\n  note `@range` goes on a field or a parameter\nE1902 main.pyco:1 `@range`\n  note `@range` goes on a field or a parameter\n"},
        // What an argument may name (T9, T10, T11).
        {"a parameter of its function's", "export step :: function(limit float, @range(0.0, limit) amount float) float {\n    return limit + amount\n}\n", "E0209 main.pyco:1 `limit`\n  note an annotation is its definition's, whatever a call gives it: its arguments are constants\n"},
        {"a type parameter", "@count(int(T{}))\nexport step :: function[T: numeric](amount T) T {\n    return amount\n}\n", "E0209 main.pyco:1 `T`\n  note an annotation is its definition's, whatever a call gives it: its arguments are constants\n"},
        {"a type parameter of a struct's", "export box[T: numeric] :: struct {\n    @count(int(T{})) held T\n}\n", "E0209 main.pyco:2 `T`\n  note an annotation is its definition's, whatever a call gives it: its arguments are constants\n"},
        {"its own constant", "@count(LIMIT)\nexport LIMIT :: 5\n", ""},
        {"its own function", "@count(next())\nexport next :: function() int {\n    return 3\n}\n", ""},
        {"its own struct's default", "export kept :: struct {\n    @range(kept{}.speed) speed float = 2.0\n}\n", ""},
        {"its own enum's case", "@count(int(level.high))\nexport level :: enum { low, high = 3 }\n", ""},
        {"an import used by it alone", "import game { rank }\n\n@count(int(rank.high))\nexport step :: function() {\n}\n", ""},
        {"an import nobody uses", "import game\n\nexport step :: function() {\n}\n", "W1701 main.pyco:1 `game`\n"},
        {"a constant used by an unused one's", "LOW :: 1\n\n@count(LOW)\nhidden :: function() {\n}\n", "W0203 main.pyco:1 `LOW`\nW0203 main.pyco:4 `hidden`\n"},
        {"it makes nothing used", "@mark\nhidden :: function() {\n}\n", "W0203 main.pyco:2 `hidden`\n"},
        {"a map, a handle or an interface in one", FIELD("@count([\"a\": 1])"), "E0506 main.pyco:2 `[\"a\": 1]`\n"},
#undef FIELD
        // Where none may stand, one error each (A5), and the order beside `export` (A6).
        {"a local", "export step :: function() int {\n    @mark value := 1\n    return value\n}\n", "E1910 main.pyco:2 `@mark`\n"},
        {"a result", "export step :: function() @mark int {\n    return 1\n}\n", "E1910 main.pyco:1 `@mark`\n"},
        {"one of several results", "export step :: function() (int, @count(1) bool) {\n    return 1, true\n}\n", "E1910 main.pyco:1 `@count(1)`\n"},
        {"a type", "export step :: function(amount @mark int) int {\n    return amount\n}\n", "E1910 main.pyco:1 `@mark`\n"},
        {"a field's, after its name", "export kept :: struct {\n    speed @mark float\n}\n", "E1910 main.pyco:2 `@mark`\n"},
        {"an element's, a key's and an optional's", "export step :: function(some []@mark int, by_name [@mark string: @count int], perhaps ?@mark int) {\n}\n",
         "E1910 main.pyco:1 `@mark`\nE1910 main.pyco:1 `@mark`\nE1910 main.pyco:1 `@count`\nE1910 main.pyco:1 `@mark`\n"},
        {"an error's", "export step :: function(text int or @mark string) {\n}\n", "E1910 main.pyco:1 `@mark`\n"},
        {"a value", "export LIMIT :: @mark 5\n", "E1910 main.pyco:1 `@mark`\n"},
        {"a type parameter's own", "export step :: function[@mark T](amount T) T {\n    return amount\n}\n", "E1910 main.pyco:1 `@mark`\n"},
        {"a function type's parameter", "export called :: function(@mark int, @mark &string) int\n", "E1910 main.pyco:1 `@mark`\nE1910 main.pyco:1 `@mark`\n"},
        {"an inline function's parameter", "apply :: function(work function(int) int) int {\n    return work(1)\n}\n\nexport step :: function() int {\n    return apply(function(@mark a int) int { return a })\n}\n", "E1910 main.pyco:6 `@mark`\n"},
        {"after `export`", "export @mark step :: function() {\n}\n", "E0121 main.pyco:1 `@`\n  note annotations come first: `@name export update :: ...`\n"},
        {"a function type's end, and the next definition's", "export called :: function(int)\n@mark\nexport step :: function() {\n}\n", ""},
        {"the end of the file", "export step :: function() {\n}\n@mark\n", "E1910 main.pyco:3 `@mark`\n"},
    };
    uint32_t rows = 0;
    for (const mistake_t &mistake : MISTAKES)
    {
        const program_file_t file = {"main.pyco", mistake.text};
        compiled_program_t compiled = {};
        compile_hosted(context->allocator, context->allocator, &file, 1, nullptr, &declared, &compiled);
        if (!lists_as(context, &compiled, mistake.listed, mistake.name))
        {
            test::fail_at(context, __FILE__, __LINE__, mistake.name);
        }
        rows++;
        destroy_program(&compiled);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(MISTAKES));
    // The nearest registered name, where one is near enough and no other as near (T12).
    static const mistake_t NEAREST[] = {
        {"@rang(1.0)", "manual `the nearest is `@range``", "@range(1.0)"}, {"@ragne(1.0)", "manual `the nearest is `@range``", "@range(1.0)"}, {"@coumt", "manual `the nearest is `@count``", "@count"},
        {"@marked", "manual `the nearest is `@ranked``", "@ranked"},                                       {"@inspect", nullptr, nullptr},                                      {"@mar", nullptr, nullptr}, // as near to two
    };
    for (const mistake_t &nearest : NEAREST)
    {
        char text[128];
        char wanted[256] = "";
        snprintf(text, sizeof(text), "export kept :: struct {\n    %s speed float\n}\n", nearest.name);
        if (nearest.text != nullptr)
        {
            snprintf(wanted, sizeof(wanted), "%s\nexport kept :: struct {\n    %s speed float\n}\n", nearest.text, nearest.listed);
        }
        const program_file_t file = {"main.pyco", text};
        compiled_program_t compiled = {};
        compile_hosted(context->allocator, context->allocator, &file, 1, nullptr, &declared, &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        const bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && fixed_text(&compiled, 0, &out) && same_text(core::view(&out), wanted);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", nearest.name, static_cast<int>(out.bytes.count), out.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&out);
        destroy_program(&compiled);
    }
    // With no host at all, every name is unknown.
    const program_file_t file = {"main.pyco", "@mark\nexport step :: function() {\n}\n"};
    host_t *none = create_host(context->allocator);
    host::close(&none->registry);
    const host::declarations_t nothing = host::declarations(&none->registry);
    compiled_program_t compiled = {};
    compile_hosted(context->allocator, context->allocator, &file, 1, nullptr, &nothing, &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "E1901 main.pyco:1 `@mark`\n", "a host with no annotation"));
    destroy_program(&compiled);
    destroy(none);
    destroy(host);
}
