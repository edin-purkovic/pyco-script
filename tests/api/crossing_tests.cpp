// tests/api/crossing_tests.cpp - a value of every type through every mode of an entry (docs/language/20, "What an
// entry is given", plans/007-boundary 03-2 section 9): made by the script, held by the host, given back, written by
// the script where the host holds it, exchanged, returned beside another, and viewed in a span; each time read as the
// script reads a twin that never left it. The types are listed, and then drawn, made of one another.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>
#include <pyco-script/src/host/host.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // A type, two values of it as a script writes them, and what it is declared by.
    struct crossed_t
    {
        const char *type;
        const char *first;
        const char *second;
    };

    struct drawing_t
    {
        test::random_t random;
        core::string_builder_t declared; // the structs, enums and distinct types drawn so far
        uint32_t count;
        bool kept;
    };

    // A type being written, with its two values.
    struct written_t
    {
        core::string_builder_t type;
        core::string_builder_t values[2];
    };

    constexpr uint32_t _BYTES_MOST = 2048;
} // namespace

static const char DECLARED[] = "tag :: enum { low, high = 7 }\n"
                               "wide :: enum uint64 { zero, last = 18000000000000000000 }\n"
                               "meters :: distinct float\n"
                               "spot :: struct { x float, count int = 3 }\n"
                               "note :: enum { empty, said(text string), placed(at spot, on bool) }\n"
                               "bag :: struct { on bool, name string, items []int, level tag, maybe ?string }\n"
                               "nested :: struct { bags [2]bag, notes []note, spots [tag: spot], at vec3, sure bool }\n"
                               "label :: distinct bag\n"
                               "fault :: enum { bad, code(n int), told(text string) }\n"
                               "settled :: struct { what int or fault, also []int }\n"
                               "outcome :: enum { waiting, came(how string or int, on bool) }\n"
                               "both :: struct { inner ?(int or fault), outer ?int or fault, many [](int or fault), one []int or fault }\n\n"
                               "digit :: function(n int) int or fault {\n    if n < 0 {\n        fail fault.told(\"below {n}\")\n    }\n    return n\n}\n"
                               "named :: function(n int) string or int {\n    if n < 0 {\n        fail n\n    }\n    return \"n{n}\"\n}\n"
                               "bagged :: function(n int) bag or string {\n    if n < 0 {\n        fail \"no bag\"\n    }\n    return bag { .name = \"n{n}\", .items = [n] }\n}\n"
                               "perhaps :: function(n ?int) ?int or fault { return n }\n"
                               "twice :: function(n int) (int or fault) or string {\n    if n > 9 {\n        fail \"far\"\n    }\n    return digit(n)\n}\n\n";

static const crossed_t LISTED[] = {
    {"bool", "true", "false"},
    {"int8", "int8(-5)", "int8(127)"},
    {"int16", "int16(-300)", "int16(300)"},
    {"int", "7", "-7"},
    {"int64", "int64(-9000000000)", "int64(1)"},
    {"uint8", "uint8(200)", "uint8(1)"},
    {"uint16", "uint16(60000)", "uint16(1)"},
    {"uint32", "uint32(4000000000)", "uint32(1)"},
    {"uint64", "uint64(12000000000)", "uint64(1)"},
    {"float", "1.5", "-0.0"},
    {"float64", "float64(2.25)", "float64(-1.0)"},
    {"tag", "tag.high", "tag.low"},
    {"wide", "wide.last", "wide.zero"},
    {"meters", "meters(1.5)", "meters(2.0)"},
    {"string", "\"abc\"", "\"\""},
    {"vec2", "vec2(1.0, 2.0)", "vec2(0.5)"},
    {"vec3", "vec3(1.0, 2.0, 3.0)", "vec3(0.5)"},
    {"vec4", "vec4(1.0, 2.0, 3.0, 4.0)", "vec4(0.5)"},
    {"ivec3", "ivec3(1, 2, 3)", "ivec3(-1)"},
    {"quat", "quat{}", "quat(0.0, 1.0, 0.0, 0.0)"},
    {"mat3", "mat3{}", "mat3(vec3(2.0), vec3(1.0), vec3(3.0))"},
    {"mat4", "mat4{}", "mat4(vec4(2.0), vec4(1.0), vec4(3.0), vec4(4.0))"},
    {"spot", "spot { .x = 1.5 }", "spot { .x = 2.5, .count = 9 }"},
    {"note", "note.said(\"a text {1 + 2}\")", "note.placed(spot { .x = 1.0 }, true)"},
    {"bag", "bag { .on = true, .name = \"a bag\", .items = [1, 2], .maybe = \"m\" }", "bag { .level = tag.high }"},
    {"nested", "nested { .bags = [bag { .name = \"in\" }, bag{}], .notes = [note.said(\"n\"), note.empty], .spots = [tag.high: spot { .x = 2.0 }], .at = vec3(1.0), .sure = true }", "nested { .notes = [note.placed(spot{}, true)] }"},
    {"label", "label(bag { .name = \"labelled\" })", "label(bag { .items = [4] })"},
    {"?int", "5", "none"},
    {"?string", "\"held\"", "none"},
    {"?bag", "bag { .name = \"held\", .items = [3] }", "none"},
    {"?tag", "tag.high", "none"},
    {"[3]int", "[1, 2, 3]", "[4, 5, 6]"},
    {"[2]string", "[\"one\", \"two\"]", "[\"\", \"three\"]"},
    {"[]int", "[1, 2, 3]", "[]int{}"},
    {"[]bool", "[true, false]", "[true]"},
    {"[]string", "[\"a\", \"b\"]", "[\"c\"]"},
    {"[][]string", "[[\"a\", \"b\"], []string{}]", "[[\"c\"]]"},
    {"[]bag", "[bag { .name = \"one\" }, bag{}]", "[bag { .items = [1] }]"},
    {"[string: int]", "[\"ana\": 1, \"bo\": 2]", "[\"ana\": 3]"},
    {"[tag: []string]", "[tag.high: [\"a\"], tag.low: [\"b\", \"c\"]]", "[tag.low: [\"d\"]]"},
    {"[int: bag]", "[1: bag { .name = \"first\" }]", "[2: bag{}, 3: bag { .name = \"third\" }]"},
    {"int or fault", "digit(5)", "digit(-1)"},
    {"bag or string", "bagged(1)", "bagged(-1)"},
    {"(int or fault) or string", "twice(-5)", "twice(10)"},
    {"?(int or fault)", "digit(-5)", "none"},
    {"[](int or fault)", "[digit(5), digit(-1)]", "[digit(-2)]"},
    {"[2](string or int)", "[named(1), named(-1)]", "[named(-2), named(3)]"},
    {"[string: string or int]", "[\"one\": named(1)]", "[\"two\": named(-1), \"three\": named(2)]"},
    {"settled", "settled { .what = digit(-3), .also = [1] }", "settled { .what = digit(3) }"},
    {"outcome", "outcome.came(named(1), true)", "outcome.came(named(-1), false)"},
    {"both", "both { .inner = digit(5), .many = [digit(1), digit(-1)], .one = [1, 2] }", "both { .inner = digit(-5), .outer = perhaps(4) }"},
};

static void _destroy(written_t *written)
{
    core::destroy(&written->type);
    core::destroy(&written->values[0]);
    core::destroy(&written->values[1]);
}

static bool _append(core::string_builder_t *out, const char *text)
{
    return core::append(out, core::text(text));
}

static bool _append(core::string_builder_t *out, const core::string_builder_t *text)
{
    return core::append(out, core::view(text));
}

// A type where a script writes an operand, beside `?`, `[]`, `[2]` or `or`: a result in parentheses.
static bool _append_operand(core::string_builder_t *out, const core::string_builder_t *type)
{
    bool result = false;
    uint32_t open = 0;
    for (uint32_t at = 0; at + 4 <= type->bytes.count; at++)
    {
        char byte = type->bytes.data[at];
        open += byte == '(' || byte == '[' ? 1 : 0;
        open -= byte == ')' || byte == ']' ? 1 : 0;
        result = result || (open == 0 && memcmp(type->bytes.data + at, " or ", 4) == 0);
    }
    return _append(out, result ? "(" : "") && _append(out, type) && _append(out, result ? ")" : "");
}

// A type drawn, `depth` more of them inside one another at most, and two values of it.
static void _draw(drawing_t *drawing, uint32_t depth, const allocator_t *allocator, written_t *out)
{
    *out = {.type = {.bytes = {.allocator = allocator}}, .values = {{.bytes = {.allocator = allocator}}, {.bytes = {.allocator = allocator}}}};
    uint32_t kind = depth == 0 ? 0 : test::below(&drawing->random, 10);
    if (kind == 0) // one of the listed, no distinct value of which a container can't hold
    {
        const crossed_t &listed = LISTED[test::below(&drawing->random, depth == 0 ? 23 : 27)];
        drawing->kept = drawing->kept && _append(&out->type, listed.type) && _append(&out->values[0], listed.first) && _append(&out->values[1], listed.second);
        return;
    }
    written_t inside = {};
    _draw(drawing, depth - 1, allocator, &inside);
    bool optional = inside.type.bytes.count > 0 && inside.type.bytes.data[0] == '?';
    kind = kind == 1 && optional ? 2 : kind;
    bool kept = drawing->kept;
    switch (kind)
    {
    case 1:
        kept = kept && _append(&out->type, "?") && _append_operand(&out->type, &inside.type) && _append(&out->values[0], &inside.values[0]) && _append(&out->values[1], test::below(&drawing->random, 2) == 0 ? "none" : "") &&
               (out->values[1].bytes.count > 0 || _append(&out->values[1], &inside.values[1]));
        break;
    case 2:
    case 3:
        kept = kept && _append(&out->type, "[]") && _append_operand(&out->type, &inside.type) && _append(&out->values[0], "[") && _append(&out->values[0], &inside.values[0]) && _append(&out->values[0], ", ") &&
               _append(&out->values[0], &inside.values[1]) && _append(&out->values[0], "]") && _append(&out->values[1], "[") && _append(&out->values[1], &inside.values[1]) && _append(&out->values[1], "]");
        break;
    case 4:
        kept = kept && _append(&out->type, "[2]") && _append_operand(&out->type, &inside.type) && _append(&out->values[0], "[") && _append(&out->values[0], &inside.values[0]) && _append(&out->values[0], ", ") &&
               _append(&out->values[0], &inside.values[1]) && _append(&out->values[0], "]") && _append(&out->values[1], "[") && _append(&out->values[1], &inside.values[1]) && _append(&out->values[1], ", ") &&
               _append(&out->values[1], &inside.values[1]) && _append(&out->values[1], "]");
        break;
    case 5:
        kept = kept && _append(&out->type, "[string: ") && _append(&out->type, &inside.type) && _append(&out->type, "]") && _append(&out->values[0], "[\"one\": ") && _append(&out->values[0], &inside.values[0]) &&
               _append(&out->values[0], ", \"two\": ") && _append(&out->values[0], &inside.values[1]) && _append(&out->values[0], "]") && _append(&out->values[1], "[\"three\": ") && _append(&out->values[1], &inside.values[0]) &&
               _append(&out->values[1], "]");
        break;
    case 9:
    {
        // A result, its two halves drawn, whose values a function gives: no expression makes a failure, and a half that
        // is converted to its own type first is given by a function of its own.
        written_t error = {};
        drawing->kept = kept;
        _draw(drawing, depth - 1, allocator, &error);
        kept = drawing->kept;
        char name[16];
        snprintf(name, sizeof(name), "tried_%u", drawing->count++);
        kept = kept && _append_operand(&out->type, &inside.type) && _append(&out->type, " or ") && _append_operand(&out->type, &error.type);
        const core::string_builder_t *const halves[][2] = {{&inside.type, &inside.values[0]}, {&error.type, &error.values[0]}};
        for (uint32_t half = 0; half < 2; half++)
        {
            kept = kept && _append(&drawing->declared, name) && _append(&drawing->declared, half == 0 ? "_ok :: function() " : "_failed :: function() ") && _append(&drawing->declared, halves[half][0]) &&
                   _append(&drawing->declared, " { return ") && _append(&drawing->declared, halves[half][1]) && _append(&drawing->declared, " }\n");
        }
        kept = kept && _append(&drawing->declared, name) && _append(&drawing->declared, " :: function(n int) ") && _append(&drawing->declared, &out->type) && _append(&drawing->declared, " {\n    if n < 0 {\n        fail ") &&
               _append(&drawing->declared, name) && _append(&drawing->declared, "_failed()\n    }\n    return ") && _append(&drawing->declared, name) && _append(&drawing->declared, "_ok()\n}\n");
        kept = kept && _append(&out->values[0], name) && _append(&out->values[0], "(1)") && _append(&out->values[1], name) && _append(&out->values[1], "(-1)");
        _destroy(&error);
        break;
    }
    default:
    {
        // A struct of two, or an enum whose cases carry them.
        written_t other = {};
        drawing->kept = kept;
        _draw(drawing, depth - 1, allocator, &other);
        kept = drawing->kept;
        char name[16];
        snprintf(name, sizeof(name), "made_%u", drawing->count++);
        bool structure = kind != 8;
        kept = kept && _append(&drawing->declared, name) && _append(&drawing->declared, structure ? " :: struct { a " : " :: enum { empty, one(a ") && _append(&drawing->declared, &inside.type) &&
               _append(&drawing->declared, structure ? ", on bool, b " : "), two(b ") && _append(&drawing->declared, &other.type) && _append(&drawing->declared, structure ? " }\n" : ", on bool) }\n");
        kept = kept && _append(&out->type, name) && _append(&out->values[0], name) && _append(&out->values[0], structure ? " { .a = " : ".one(") && _append(&out->values[0], &inside.values[0]) &&
               (!structure || (_append(&out->values[0], ", .on = true, .b = ") && _append(&out->values[0], &other.values[1]))) && _append(&out->values[0], structure ? " }" : ")");
        kept = kept && _append(&out->values[1], name) && _append(&out->values[1], structure ? " { .a = " : ".two(") && _append(&out->values[1], structure ? &inside.values[1] : &other.values[0]) &&
               (!structure || (_append(&out->values[1], ", .b = ") && _append(&out->values[1], &other.values[0]))) && _append(&out->values[1], structure ? " }" : ", true)");
        _destroy(&other);
        break;
    }
    }
    drawing->kept = kept;
    _destroy(&inside);
}

// The functions a type crosses through, `$` the type and `@` a value.
static const char FUNCTIONS[] = "make_0 :: function() $ { return @0 }\n"
                                "make_1 :: function() $ { return @1 }\n"
                                "init_0 :: function(&mutable v $) { v = @0 }\n"
                                "init_1 :: function(&mutable v $) { v = @1 }\n"
                                "show :: function(v $) string { return \"{v}\" }\n"
                                "read :: function(&v $) string { return \"{v}\" }\n"
                                "fresh :: struct { v $ }\ntext_new :: function() string { return show(fresh{}.v) }\n"
                                "text_0 :: function() string { return show(make_0()) }\n"
                                "text_1 :: function() string { return show(make_1()) }\n"
                                "set :: function(&mutable v $, from $) { v = from }\n"
                                "swap :: function(&mutable v $, &mutable w $) { v, w = w, v }\n"
                                "first :: function(v $, &w $) ($, int, $) { return w, 7, v }\n"
                                "all :: function(&v span[$]) string {\n    out := \"\"\n    for x in v {\n        out += \"{x};\"\n    }\n    return out\n}\n"
                                "fill :: function(&mutable v span[$], from $) {\n    for &mutable x in v {\n        x = from\n    }\n}\n"
                                "each :: function(id int, v $, &w $, &mutable x $, name string, until int) ($, string, $) {\n    said := \"{name}{id}:{v};{w};{x}\"\n    x = v\n    outside.look(id)\n"
                                "    left := 100 / (until - id)\n    return w, if left > 1000 then \"\" else said, v\n}\n"
                                "whole :: function(&v span[$], &s span[string], &w span[$]) string {\n    out := \"\"\n    for index in 0 ..< v.length() {\n        out += \"{v[index]}|{s[index]}|{w[index]}/\"\n    }\n    return out\n}\n"
                                "stays :: function(v $) bool {\n    before := \"{v}\"\n    outside.write_over()\n    return \"{v}\" == before\n}\n";

static bool _written(core::string_builder_t *out, const char *text, const crossed_t &crossed)
{
    bool kept = true;
    for (const char *at = text; *at != 0 && kept; at++)
    {
        if (*at == '$')
        {
            kept = _append(out, crossed.type);
        }
        else if (*at == '@')
        {
            kept = _append(out, at[1] == '0' ? crossed.first : crossed.second);
            at++;
        }
        else
        {
            kept = core::append_byte(out, *at);
        }
    }
    return kept;
}

namespace
{
    // A type's program with its functions found, and the context they are called on.
    struct crossing_t
    {
        const crossed_t *crossed;
        const program_t *program;
        context_t *running;
        uint32_t size;
        core::string_builder_t signature;
        void *standing = nullptr; // what `_write_over` writes
        bool written = false;     // and whether it did
        uint8_t *lent[3] = {};    // what a batch is lent, and its texts so far, for `_look`
        const string_t *said = nullptr;
        const char *expected = nullptr; // the first of them
        bool looked = false;
    };
} // namespace

static function_t _find(crossing_t *crossing, const char *name, const char *signature)
{
    core::clear(&crossing->signature);
    const char *written = _written(&crossing->signature, signature, *crossing->crossed) ? core::c_string(&crossing->signature) : nullptr;
    reason_t why = {};
    function_t found = find(crossing->program, name, written, &why);
    if (found._of == nullptr)
    {
        printf("%s: %.*s\n", name, static_cast<int>(why.length), why.text);
    }
    return found;
}

static argument_t _at(const crossing_t *crossing, const void *address, argument_kind_t kind = argument_kind_t::value)
{
    return {.address = address, .size = crossing->size, .kind = kind};
}

// Whether `function`, one of a value and a text's, reads the value as `wanted`.
static bool _reads(crossing_t *crossing, bool by_reference, const void *value, const text_t &wanted)
{
    string_t text = {};
    const argument_t values[] = {_at(crossing, value), {.address = &text, .size = sizeof(text), .kind = argument_kind_t::value}};
    call_status_t status = call(crossing->running, by_reference ? _find(crossing, "read", "function(&v $) string") : _find(crossing, "show", "function(v $) string"), values, 2);
    text_t read = text_of(text);
    bool right = status == call_status_t::returned && read.length == wanted.length && memcmp(read.data, wanted.data, read.length) == 0;
    if (!right)
    {
        text_t said = trap_message(crossing->running);
        printf("read as `%.*s`, not `%.*s`: status %u, `%.*s`\n", static_cast<int>(read.length), read.data, static_cast<int>(wanted.length), wanted.data, static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
    }
    return right;
}

static bool _returns(crossing_t *crossing, function_t function, const argument_t *values, uint32_t count)
{
    call_status_t status = call(crossing->running, function, values, count);
    if (status != call_status_t::returned)
    {
        text_t said = trap_message(crossing->running);
        printf("status %u, `%.*s`\n", static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
    }
    return status == call_status_t::returned;
}

// A text of the script's own, kept past the next entry.
static bool _keeps_text(crossing_t *crossing, const char *name, char *kept, text_t *text)
{
    string_t given = {};
    const argument_t values[] = {{.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}};
    bool right = _returns(crossing, _find(crossing, name, "function() string"), values, 1) && text_of(given).length <= _BYTES_MOST;
    if (right)
    {
        *text = {.data = kept, .length = text_of(given).length};
        memcpy(kept, text_of(given).data, text->length);
    }
    return right;
}

// Whether each type of the program has a name of its own, and each function's signature, as the library says it with a
// name put before each parameter's type, finds that function.
static bool _is_named_once(const crossing_t *crossing)
{
    const bytecode::program_t *block = bytecode::program(&crossing->program->verified);
    bool right = true;
    uint32_t known = 0;
    char text[_BYTES_MOST];
    for (uint32_t form = 0; form < bytecode::text_form_count(block) && right; form++)
    {
        core::clipped_t name = {.bytes = text, .capacity = sizeof(text), .length = 0, .cut = false};
        host::append_type(&name, block, form);
        if (bytecode::text_form(block, form).kind == bytecode::text_kind_t::payload || name.cut)
        {
            continue;
        }
        uint32_t found = bytecode::host_type_form(&crossing->program->verified, bytecode::name_hash({.data = name.bytes, .length = name.length}));
        known += found == form ? 1 : 0;
        right = found == form || found == bytecode::NO_TYPE_FORM; // one that no value a host lends holds
        if (!right)
        {
            printf("two types are `%.*s`\n", static_cast<int>(name.length), name.bytes);
        }
    }
    for (uint32_t index = 0; index < bytecode::callable_count(block) && right; index++)
    {
        const core::string_view_t function = bytecode::function(block, bytecode::callable(block, index).function).name;
        char name[128];
        snprintf(name, sizeof(name), "%.*s", static_cast<int>(function.length), function.data);
        reason_t why = {};
        function_t none = find(crossing->program, name, "function(", &why);
        const char *from = none._of == nullptr ? strstr(why.text, "` is `function(") : nullptr;
        const char *until = from == nullptr ? nullptr : strstr(from, "`, and what");
        if (until == nullptr)
        {
            continue; // longer than the reason's room
        }
        uint32_t length = 0;
        uint32_t open = 0;
        bool parameters = true;
        bool begins = false; // a parameter does
        for (const char *at = from + 6; at < until && length + 12 < sizeof(text); at++)
        {
            if (begins && *at != ' ' && *at != ')')
            {
                uint32_t mode = strncmp(at, "&mutable ", 9) == 0 ? 9 : *at == '&' ? 1 : 0;
                memcpy(text + length, at, mode);
                memcpy(text + length + mode, "v ", 2);
                length += mode + 2;
                at += mode;
                begins = false;
            }
            text[length++] = *at;
            open += *at == '(' || *at == '[' ? 1 : 0;
            open -= *at == ')' || *at == ']' ? 1 : 0;
            begins = open > 0 && (begins || (parameters && open == 1 && (*at == '(' || *at == ',')));
            parameters = parameters && open > 0 ? true : length < 9; // `function` stands before the first
        }
        text[length] = 0;
        right = find(crossing->program, name, text, &why)._of != nullptr;
        if (!right)
        {
            printf("`%s` isn't found by `%s`: %.*s\n", name, text, static_cast<int>(why.length), why.text);
        }
    }
    return right && known > 0;
}

// An allocator whose freed blocks read as nothing a value holds.
static void *_scribbling_allocate(void *user_data, size_t size, size_t alignment)
{
    const allocator_t *parent = static_cast<const allocator_t *>(user_data);
    return parent->allocate(parent->user_data, size, alignment);
}

static void _scribbling_free(void *user_data, void *block, size_t size, size_t alignment)
{
    const allocator_t *parent = static_cast<const allocator_t *>(user_data);
    if (block != nullptr)
    {
        memset(block, 0xDD, size);
    }
    parent->free(parent->user_data, block, size, alignment);
}

// The host's function that `stays` calls: the host's own value, which that entry was given by value, written over by
// an entry inside it.
static void _write_over(host_call_t *call, void *function_data)
{
    crossing_t *crossing = *static_cast<crossing_t **>(function_data);
    const argument_t value[] = {_at(crossing, crossing->standing, argument_kind_t::owned)};
    crossing->written = pyco_script::call(context_of(call), _find(crossing, "init_1", "function(&mutable v $)"), value, 1) == call_status_t::returned;
}

// The host's function that each element of a batch calls. In the third, the first's result is in the host's memory, and
// nothing the batch was lent may be let go, of an element that is done, of one to come or of one it only reads.
static void _look(host_call_t *call, void *function_data)
{
    crossing_t *crossing = *static_cast<crossing_t **>(function_data);
    if (argument(call, 0, value_type_t::int32).int32 != 2 || crossing->said == nullptr)
    {
        return;
    }
    const host_type_t type = type_spelled(crossing->crossed->type);
    const text_t first = text_of(crossing->said[0]);
    bool right = first.length == strlen(crossing->expected) && memcmp(first.data, crossing->expected, first.length) == 0;
    for (uint8_t *lent : crossing->lent)
    {
        right = right && !destroy(context_of(call), crossing->program, type, lent, crossing->size) && !destroy(context_of(call), crossing->program, type, lent + 4 * crossing->size, crossing->size);
    }
    crossing->looked = right;
}

// Which of the type's two values an element has of what a batch takes by value, by `&` and by `&mutable`.
static uint32_t _which(uint32_t of, uint32_t element)
{
    return of == 2 ? element / 2 % 2 : (of + element) % 2;
}

// A batch of five over the type, each value of an element's own, ended by a trap at each element in turn and by none.
static bool _batches(crossing_t *crossing, const uint8_t *const *made, const text_t *wanted)
{
    constexpr uint32_t COUNT = 5;
    static uint8_t lent[3][COUNT * _BYTES_MOST];
    static uint8_t given[2][COUNT * _BYTES_MOST];
    static char expected[COUNT * 8 * _BYTES_MOST];
    static char first[4 * _BYTES_MOST];
    static const text_t NAMES[COUNT] = {{.data = "one ", .length = 4}, {.data = nullptr, .length = 0}, {.data = "a longer name than fits ", .length = 24}, {.data = "", .length = 0}, {.data = "last ", .length = 5}};
    const host_type_t type = type_spelled(crossing->crossed->type);
    const function_t each = _find(crossing, "each", "function(id int, v $, &w $, &mutable x $, name string, until int) ($, string, $)");
    const function_t whole = _find(crossing, "whole", "function(&v span[$], &s span[string], &w span[$]) string");
    const uint32_t size = crossing->size;
    int32_t ids[COUNT] = {0, 1, 2, 3, 4};
    bool right = true;
    for (uint32_t ends = 0; ends <= COUNT && right; ends++)
    {
        for (uint32_t element = 0; element < COUNT; element++)
        {
            for (uint32_t of = 0; of < 3; of++)
            {
                right = copy(crossing->program, type, lent[of] + element * size, made[_which(of, element)], size) && right;
            }
        }
        memset(given, 0, sizeof(given));
        string_t said[COUNT] = {};
        int32_t until = ends < COUNT ? static_cast<int32_t>(ends) : 50;
        const text_t *const texts[3] = {&wanted[_which(0, 0)], &wanted[_which(1, 0)], &wanted[_which(2, 0)]};
        snprintf(first, sizeof(first), "one 0:%.*s;%.*s;%.*s", static_cast<int>(texts[0]->length), texts[0]->data, static_cast<int>(texts[1]->length), texts[1]->data, static_cast<int>(texts[2]->length), texts[2]->data);
        crossing->lent[0] = lent[0];
        crossing->lent[1] = lent[1];
        crossing->lent[2] = lent[2];
        crossing->said = said;
        crossing->expected = first;
        crossing->looked = false;
        const argument_kind_t value = argument_kind_t::value;
        const batch_value_t values[] = {{.value = {.address = ids, .size = sizeof(int32_t), .kind = value}, .stride = sizeof(int32_t)},
                                        {.value = {.address = lent[0], .size = size, .kind = value}, .stride = size},
                                        {.value = {.address = lent[1], .size = size, .kind = value}, .stride = size},
                                        {.value = {.address = lent[2], .size = size, .kind = argument_kind_t::owned}, .stride = size},
                                        {.value = {.address = NAMES, .size = sizeof(text_t), .kind = argument_kind_t::text}, .stride = sizeof(text_t)},
                                        {.value = {.address = &until, .size = sizeof(until), .kind = value}, .stride = 0},
                                        {.value = {.address = given[0], .size = size, .kind = value}, .stride = size},
                                        {.value = {.address = said, .size = sizeof(string_t), .kind = value}, .stride = sizeof(string_t)},
                                        {.value = {.address = given[1], .size = size, .kind = value}, .stride = size}};
        const call_status_t status = run_batch(crossing->running, each, COUNT, values, 9);
        bool ended = status == (ends < COUNT ? call_status_t::trapped : call_status_t::returned) && elements_done(crossing->running) == ends && (ends < 2 || crossing->looked);
        if (!ended)
        {
            const text_t why = trap_message(crossing->running);
            printf("a batch that ends at %u: status %u, %u done, %s: `%.*s`\n", ends, static_cast<uint32_t>(status), elements_done(crossing->running), crossing->looked ? "looked at" : "not looked at", static_cast<int>(why.length), why.data);
        }
        crossing->said = nullptr;
        // What the elements that are done gave, all of it by one entry, since it stands until the next has ended.
        uint32_t length = 0;
        for (uint32_t element = 0; element < ends; element++)
        {
            const text_t *const of[3] = {&wanted[_which(0, element)], &wanted[_which(1, element)], &wanted[_which(2, element)]};
            length += static_cast<uint32_t>(snprintf(expected + length, sizeof(expected) - length, "%.*s|%.*s%u:%.*s;%.*s;%.*s|%.*s/", static_cast<int>(of[1]->length), of[1]->data, static_cast<int>(NAMES[element].length), NAMES[element].length > 0 ? NAMES[element].data : "", element,
                                                   static_cast<int>(of[0]->length), of[0]->data, static_cast<int>(of[1]->length), of[1]->data, static_cast<int>(of[2]->length), of[2]->data, static_cast<int>(of[0]->length), of[0]->data));
        }
        const span_t<uint8_t> gave[] = {{.first = given[0], .count = ends, .stride = size}, {.first = given[1], .count = ends, .stride = size}};
        const span_t<string_t> texts_given = {.first = said, .count = ends, .stride = sizeof(string_t)};
        string_t all = {};
        const argument_t reading[] = {{.address = &gave[0], .size = sizeof(gave[0]), .kind = value}, {.address = &texts_given, .size = sizeof(texts_given), .kind = value}, {.address = &gave[1], .size = sizeof(gave[1]), .kind = value}, {.address = &all, .size = sizeof(all), .kind = value}};
        right = ended && right && _returns(crossing, whole, reading, 4);
        if (right && (text_of(all).length != length || memcmp(text_of(all).data, expected, length) != 0))
        {
            printf("a batch that ends at %u gave `%.*s`\nnot `%.*s`\n", ends, static_cast<int>(text_of(all).length), text_of(all).data, static_cast<int>(length), expected);
            right = false;
        }
        // What it wrote, and what it hadn't come to; what it only read is as it was.
        for (uint32_t element = 0; element < COUNT; element++)
        {
            const uint32_t wrote = element < ends ? _which(0, element) : _which(2, element);
            right = right && (element == ends || _reads(crossing, element % 2 == 0, lent[2] + element * size, wanted[wrote])) && _reads(crossing, true, lent[0] + element * size, wanted[_which(0, element)]) &&
                    _reads(crossing, true, lent[1] + element * size, wanted[_which(1, element)]);
            for (uint8_t (&of)[COUNT * _BYTES_MOST] : lent)
            {
                right = destroy(crossing->running, crossing->program, type, of + element * size, size) && right;
            }
        }
        for (uint32_t byte = ends * size; byte < COUNT * size && right; byte++)
        {
            right = given[0][byte] == 0 && given[1][byte] == 0;
        }
    }
    return right;
}

static bool _crosses(crossing_t *crossing)
{
    static char texts[3][_BYTES_MOST];
    text_t wanted[3] = {}; // the third its type's default
    bool right = _keeps_text(crossing, "text_0", texts[0], &wanted[0]) && _keeps_text(crossing, "text_1", texts[1], &wanted[1]) && _keeps_text(crossing, "text_new", texts[2], &wanted[2]);
    const host_type_t type = type_spelled(crossing->crossed->type);
    right = right && layout_of(crossing->program, type).size == crossing->size;
    alignas(16) uint8_t own[2 * _BYTES_MOST] = {}; // two values of the host's own, side by side, as a span views them
    alignas(16) uint8_t given[_BYTES_MOST] = {};
    alignas(16) uint8_t other[_BYTES_MOST] = {};
    uint8_t *const first = own;
    uint8_t *const second = own + crossing->size;
    const span_t<uint8_t> both = {.first = own, .count = 2, .stride = crossing->size};
    const argument_t owning[] = {_at(crossing, first, argument_kind_t::owned), _at(crossing, second, argument_kind_t::owned)};
    // Its default over whatever stood there, a copy of it, and both given back.
    memset(own, 0xAB, sizeof(own));
    reason_t why = {};
    right = right && initialize(crossing->program, type, first, crossing->size, &why) && copy(crossing->program, type, second, first, crossing->size, &why);
    right = right && _reads(crossing, true, first, wanted[2]) && destroy(crossing->running, crossing->program, type, first, crossing->size, &why) && _reads(crossing, false, second, wanted[2]) &&
            destroy(crossing->running, crossing->program, type, second, crossing->size, &why);
    if (why.length > 0)
    {
        printf("%.*s\n", static_cast<int>(why.length), why.text);
    }
    memset(own, 0, sizeof(own)); // all zero already but for its padding
    // Written by the script into the host's own memory, from zero.
    function_t init = _find(crossing, "init_0", "function(&mutable v $)");
    right = right && _returns(crossing, init, owning, 1) && _returns(crossing, _find(crossing, "init_1", "function(&mutable v $)"), owning + 1, 1);
    right = right && _reads(crossing, false, first, wanted[0]) && _reads(crossing, true, first, wanted[0]) && _reads(crossing, false, second, wanted[1]) && _reads(crossing, true, second, wanted[1]);
    // Given as a result, read at once, and written as the context's.
    const argument_t giving[] = {_at(crossing, given)};
    right = right && _returns(crossing, _find(crossing, "make_1", "function() $"), giving, 1) && _reads(crossing, true, given, wanted[1]);
    const argument_t setting[] = {_at(crossing, given), _at(crossing, second)};
    function_t set = _find(crossing, "set", "function(&mutable v $, from $)");
    right = right && _returns(crossing, _find(crossing, "make_0", "function() $"), giving, 1) && _returns(crossing, set, setting, 2) && _reads(crossing, false, given, wanted[1]);
    // Kept past the entry that ends its time, in place of what the host held.
    right = right && _returns(crossing, _find(crossing, "make_1", "function() $"), giving, 1) && assign(crossing->running, crossing->program, type, first, given, crossing->size) && _reads(crossing, false, second, wanted[1]) && _reads(crossing, true, first, wanted[1]);
    right = right && _returns(crossing, init, owning, 1);
    const uint8_t *const made[] = {first, second};
    right = right && _batches(crossing, made, wanted);
    // Exchanged where they stand, and back.
    function_t swap = _find(crossing, "swap", "function(&mutable v $, &mutable w $)");
    right = right && _returns(crossing, swap, owning, 2) && _reads(crossing, false, first, wanted[1]) && _reads(crossing, false, second, wanted[0]) && _returns(crossing, swap, owning, 2);
    // Two results with a number between them, each read as the next entry's argument.
    int32_t seven = 0;
    const argument_t beside[] = {_at(crossing, first), _at(crossing, second), _at(crossing, given), {.address = &seven, .size = sizeof(seven), .kind = argument_kind_t::value}, _at(crossing, other)};
    function_t returned = _find(crossing, "first", "function(v $, &w $) ($, int, $)");
    right = right && _returns(crossing, returned, beside, 5) && seven == 7 && _reads(crossing, false, given, wanted[1]);
    right = right && _returns(crossing, returned, beside, 5) && _reads(crossing, true, other, wanted[0]);
    // A result written over what it was read from, by value: the entry read it as it was.
    const argument_t over[] = {_at(crossing, given), _at(crossing, second), _at(crossing, given), {.address = &seven, .size = sizeof(seven), .kind = argument_kind_t::value}, _at(crossing, other)};
    right = right && _returns(crossing, _find(crossing, "make_0", "function() $"), giving, 1) && _returns(crossing, returned, over, 5) && _reads(crossing, true, other, wanted[0]);
    // Given by value and written over while the entry runs, which reads it as it was (AQ727); and back.
    bool stayed = false;
    const argument_t staying[] = {_at(crossing, first), {.address = &stayed, .size = sizeof(stayed), .kind = argument_kind_t::value}};
    crossing->standing = first;
    right = right && _returns(crossing, _find(crossing, "stays", "function(v $) bool"), staying, 2) && crossing->written && _reads(crossing, false, first, wanted[1]);
    if (right && !stayed)
    {
        printf("what an entry was given by value changed under it\n");
    }
    right = right && stayed && _returns(crossing, init, owning, 1);
    // Both viewed in a span, and both written through one.
    string_t text = {};
    const argument_t viewed[] = {{.address = &both, .size = sizeof(both), .kind = argument_kind_t::value}, {.address = &text, .size = sizeof(text), .kind = argument_kind_t::value}};
    const argument_t filled[] = {{.address = &both, .size = sizeof(both), .kind = argument_kind_t::owned}, _at(crossing, given)};
    function_t all = _find(crossing, "all", "function(&v span[$]) string");
    right = right && _returns(crossing, all, viewed, 2) && text_of(text).length == wanted[0].length + wanted[1].length + 2 && memcmp(text_of(text).data, wanted[0].data, wanted[0].length) == 0;
    right = right && _returns(crossing, _find(crossing, "make_1", "function() $"), giving, 1) && _returns(crossing, _find(crossing, "fill", "function(&mutable v span[$], from $)"), filled, 2) &&
            _reads(crossing, false, first, wanted[1]) && _reads(crossing, true, second, wanted[1]);
    return destroy(crossing->running, crossing->program, type, first, crossing->size) && destroy(crossing->running, crossing->program, type, second, crossing->size) && right;
}

// One type through every mode at both levels, the stacks moved at every call on one; what it left is nothing.
static bool _crossed(test::context_t *context, const char *declared, const crossed_t &crossed)
{
    bool right = true;
    for (uint32_t turn = 0; turn < 4 && right; turn++) // each level, and then the same with its entries' work counted
    {
        const uint32_t level = turn & 1;
        const bool counted = turn >= 2;
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool kept = _append(&text, "import outside\n\n") && _append(&text, declared) && _written(&text, FUNCTIONS, crossed);
        crossing_t *standing = nullptr;
        host_t *host = create_host(context->allocator);
        module_t outside = add_module(host, "outside");
        const function_row_t over = {.name = "write_over", .signature = "function()", .called = _write_over, .function_data = &standing, .effect = effect_t::may_call_script};
        const function_row_t look = {.name = "look", .signature = "function(id int)", .called = _look, .function_data = &standing, .effect = effect_t::may_call_script};
        kept = kept && add_function(outside, &over) && add_function(outside, &look);
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {};
        options.unoptimized = level == 0;
        options.work_budgets = counted;
        options.host = host;
        compiled_t compiled = kept ? compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, options, &program) : compiled_t::none;
        if (compiled != compiled_t::compiled)
        {
            text_t listed = diagnostics_text(compiler);
            text_t broken = fault(compiler);
            printf("%.*s%.*s", static_cast<int>(listed.length), listed.data, static_cast<int>(broken.length), broken.data);
        }
        destroy(compiler);
        allocator_t scribbling = {.allocate = _scribbling_allocate, .reallocate = nullptr, .free = _scribbling_free, .user_data = const_cast<allocator_t *>(context->allocator)};
        core::tracking_allocator_t tracking = {.parent = &scribbling};
        crossing_t crossing = {.crossed = &crossed, .program = program, .running = create_context({.allocator = core::allocator_of(&tracking), .work_budget = counted ? UINT64_MAX : 0}), .size = 0, .signature = {.bytes = {.allocator = context->allocator}}};
        standing = &crossing;
        right = compiled == compiled_t::compiled && crossing.running != nullptr;
        if (right)
        {
            crossing.running->machine.relocate_at_every_call = level == 0;
            const bytecode::host_place_t &place = bytecode::entry_callee(&program->verified, _find(&crossing, "show", "function(v $) string")._index).places[0];
            crossing.size = static_cast<uint32_t>((place.record == bytecode::NO_RECORD ? bytecode::scalar_layout(place.type) : bytecode::record_layout(&program->verified, place.record)).size);
            right = _is_named_once(&crossing) && (crossing.size > _BYTES_MOST || _crosses(&crossing));
        }
        destroy(crossing.running);
        right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!right)
        {
            printf("`%s`, %s%s: values `%s` and `%s`, %llu left\n%s", crossed.type, level == 0 ? "at O0" : "optimized", counted ? ", its work counted" : "", crossed.first, crossed.second, static_cast<unsigned long long>(core::live_count(&tracking)), declared == DECLARED ? "" : declared);
        }
        core::destroy(&tracking);
        core::destroy(&crossing.signature);
        core::destroy(&text);
        destroy(program);
        destroy(host);
    }
    return right;
}

void every_type_crosses_by_every_mode(test::context_t *context)
{
    for (const crossed_t &crossed : LISTED)
    {
        PYCO_SCRIPT_CHECK(context, _crossed(context, DECLARED, crossed));
    }
}

void drawn_types_cross_by_every_mode(test::context_t *context)
{
    drawing_t drawing = {.random = {.state = test::seed(context)}, .declared = {.bytes = {.allocator = context->allocator}}, .count = 0, .kept = true};
    for (uint32_t turn = 0; turn < 60; turn++)
    {
        core::clear(&drawing.declared);
        drawing.kept = _append(&drawing.declared, DECLARED);
        written_t drawn = {};
        _draw(&drawing, 3, context->allocator, &drawn);
        const crossed_t crossed = {.type = core::c_string(&drawn.type), .first = core::c_string(&drawn.values[0]), .second = core::c_string(&drawn.values[1])};
        const char *declared = core::c_string(&drawing.declared);
        bool right = drawing.kept && crossed.type != nullptr && crossed.first != nullptr && crossed.second != nullptr && declared != nullptr && _crossed(context, declared, crossed);
        PYCO_SCRIPT_CHECK(context, right);
        _destroy(&drawn);
        if (!right)
        {
            break;
        }
    }
    core::destroy(&drawing.declared);
}

// ---- the bytes no value names
// -----------------------------------------------------------------------------------------

namespace
{
    // `main.shape` and `main.state` as a host has them: a union's bytes past the case's payload, and an empty
    // optional's value, say nothing.
    struct shape_t
    {
        uint32_t tag;
        int32_t parts[3];
    };

    struct state_t
    {
        optional_t<uint8_t> x;
        optional_t<uint8_t> y;
        shape_t s;
        shape_t t;
        int32_t n;
    };
} // namespace

static const char UNSET[] = "shape :: enum { dot(a int), box(a int, b int, c int) }\n"
                            "state :: struct { x ?uint8, y ?uint8, s shape, t shape, n int }\n"
                            "optionals :: function(&v state) bool {\n    return v.x == v.y\n}\n"
                            "nothing :: function() ?uint8 {\n    return none\n}\n"
                            "against_none :: function(&v state) bool {\n    return v.x == nothing()\n}\n"
                            "cases :: function(&v state) bool {\n    return v.s == v.t\n}\n"
                            "against_made :: function(&v state) bool {\n    return v.s == shape.dot(v.n)\n}\n"
                            "whole :: function(&v state) bool {\n    w := v\n    w.x = none\n    w.s = shape.dot(v.n)\n    return v == w\n}\n"
                            "by_value :: function(v state) bool {\n    return v == state { .x = none, .y = none, .s = shape.dot(v.n), .t = shape.dot(v.n), .n = v.n }\n}\n"
                            "listed :: function(&v state) bool {\n    return [v.x] == [v.y] && [v.s, v.t] == [v.t, v.s]\n}\n"
                            "found :: function(&v state) bool {\n    return [v.x].contains(v.y) && ([v.s].index_of(v.t) ?? 9) == 0\n}\n"
                            "keyed :: function(&v state) bool {\n    held := [v.s: 1]\n    return held.contains(v.t) && held.contains(shape.dot(v.n))\n}\n"
                            "mapped :: function(&v state) bool {\n    return [v.s: v.x] == [v.t: v.y]\n}\n"
                            "narrowed :: function(large bool) shape {\n    made := shape.box(4, 5, 6)\n    made = if large then made else shape.dot(3)\n    return made\n}\n";

void bytes_of_no_value_change_no_answer(test::context_t *context)
{
    static const char *const ASKED[] = {"optionals", "against_none", "cases", "against_made", "whole", "by_value", "listed", "found", "keyed", "mapped"};
    for (uint32_t level = 0; level < 2; level++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {};
        options.unoptimized = level == 0;
        PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = UNSET, .length = sizeof(UNSET) - 1}, options, &program) == compiled_t::compiled);
        destroy(compiler);
        PYCO_SCRIPT_REQUIRE(context, layout_of(program, type_spelled("main.state")).size == sizeof(state_t));
        context_t *running = create_context({.allocator = context->allocator});
        // As a program leaves those bytes, then with something in each; and then with values that do differ.
        for (uint32_t left = 0; left < 3; left++)
        {
            state_t state;
            memset(&state, 0, sizeof(state));
            state.n = 1;
            state.s.parts[0] = 1;
            state.t.parts[0] = left == 2 ? 2 : 1;
            state.y.present = left == 2;
            if (left != 0)
            {
                state.x.held = 7;
                state.y.held = 9;
                state.s.parts[1] = 5;
                state.t.parts[2] = 6;
            }
            for (const char *const name : ASKED)
            {
                const bool by_value = strcmp(name, "by_value") == 0;
                bool answer = false;
                const argument_t values[] = {{.address = &state, .size = sizeof(state), .kind = argument_kind_t::value}, {.address = &answer, .size = sizeof(answer), .kind = argument_kind_t::value}};
                const bool returned = call(running, find(program, name, by_value ? "function(v main.state) bool" : "function(&v main.state) bool"), values, 2) == call_status_t::returned;
                // The third state's x is still none and its s still what is made of n.
                const bool alike = left != 2 || strcmp(name, "against_none") == 0 || strcmp(name, "against_made") == 0 || strcmp(name, "whole") == 0;
                if (!returned || answer != alike)
                {
                    printf("`%s`, %s, state %u: returned %u, equal %u\n", name, level == 0 ? "at O0" : "optimized", left, returned ? 1u : 0u, answer ? 1u : 0u);
                }
                PYCO_SCRIPT_CHECK(context, returned && answer == alike);
            }
        }
        // What a program gives has zeros there, a larger case written over by a smaller one among them.
        shape_t given;
        memset(&given, 0xA5, sizeof(given));
        const bool large = false;
        const argument_t values[] = {{.address = &large, .size = sizeof(large), .kind = argument_kind_t::value}, {.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "narrowed", "function(large bool) main.shape"), values, 2) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, given.tag == 0 && given.parts[0] == 3 && given.parts[1] == 0 && given.parts[2] == 0);
        destroy(running);
        destroy(program);
    }
}

namespace
{
    // `main.note`, `main.boxed`, `main.named` and `main.deep` as a host has them.
    struct note_t
    {
        uint32_t tag;
        string_t text;
    };

    struct boxed_t
    {
        uint32_t tag;
        optional_t<string_t> name;
    };

    struct named_t
    {
        optional_t<string_t> name;
        int32_t n;
    };

    struct tagged_t
    {
        string_t label;
        int32_t n;
    };

    struct deep_t
    {
        optional_t<note_t> notes[2];
        optional_t<tagged_t> tagged;
        int32_t n;
    };

    // What a host's function does with the `?string` it is given, its presence taken away.
    enum class leaving_t : uint32_t
    {
        given = 0,
        written,
        put,
        listed,
        entered,
    };

    // A value refused as an entry's argument, and where in it.
    struct unheld_t
    {
        const char *name;
        const char *signature;
        argument_t value;
        const char *where;
    };

    struct left_t
    {
        leaving_t how;
        bool made; // whether a maker took it
    };
} // namespace

static const char EMPTIED[] = "import test\n\n"
                              "note :: enum { empty, said(text string), placed(at int) }\n"
                              "boxed :: enum { bare(n int), held(name ?string) }\n"
                              "named :: struct { name ?string, n int }\n"
                              "tagged :: struct { label string, n int }\n"
                              "deep :: struct { notes [2]?note, tagged ?tagged, n int }\n"
                              "seen :: function(&v named) int {\n    return if v.name == none then v.n else 0\n}\n"
                              "copied :: function(v named) int {\n    w := v\n    return if w.name == v.name then v.n else 0\n}\n"
                              "emptied :: function(&mutable v named) {\n    v.name = none\n}\n"
                              "noted :: function(v deep) int {\n    w := v\n    return w.n\n}\n"
                              "cased :: function(v boxed) int {\n    return match v {\n        .bare(n) => n\n        .held(name) => (if name == none then 1 else 2)\n    }\n}\n"
                              "given :: function(text string) bool {\n    return test.give(text) == none\n}\n"
                              "maybe :: function(text string) ?string {\n    return text\n}\n"
                              "written :: function(text string) bool {\n    held := maybe(text)\n    test.write(&mutable held)\n    return held == none\n}\n"
                              "put :: function(text string) bool {\n    all := []?string{}\n    all.push(text)\n    test.put(&mutable all)\n    return all[0] == none\n}\n"
                              "listed :: function(text string) int {\n    return test.list(text).length()\n}\n"
                              "entered :: function(text string) int {\n    return test.enter(text).length()\n}\n";

static void _leave(host_call_t *call, void *data)
{
    left_t *left = static_cast<left_t *>(data);
    optional_t<string_t> emptied = {};
    array_t<optional_t<string_t>> all = {};
    map_t<int32_t, optional_t<string_t>> entries = {};
    const int32_t key = 1;
    if (left->how == leaving_t::put)
    {
        PYCO_SCRIPT_UNUSED(copy_argument(call, 0, &all, sizeof(all)));
        uint32_t count = 0;
        emptied = *static_cast<const optional_t<string_t> *>(elements_of(&all, &count));
    }
    else
    {
        PYCO_SCRIPT_UNUSED(copy_argument(call, 0, &emptied, sizeof(emptied)));
    }
    emptied.present = false;
    switch (left->how)
    {
    case leaving_t::given:
        give_bytes(call, 0, &emptied, sizeof(emptied));
        break;
    case leaving_t::written:
        write_bytes(call, 0, &emptied, sizeof(emptied));
        break;
    case leaving_t::put:
        write_element(call, 0, 0, &emptied, sizeof(emptied));
        break;
    case leaving_t::listed:
        left->made = make_array(call, type_spelled("[]?string"), &emptied, 1, sizeof(emptied), &all);
        give_bytes(call, 0, &all, sizeof(all));
        break;
    case leaving_t::entered:
        left->made = insert_entry(call, type_spelled("[int: ?string]"), &key, sizeof(key), &emptied, sizeof(emptied), &entries);
        give_bytes(call, 0, &entries, sizeof(entries));
        break;
    }
}

// AQ752 and AQ753: a host empties a `?string` by its presence alone, or never writes what is under a presence of false.
// What stands there would be counted, by whatever tag stands there too, so it is refused at every way in, with nothing
// lost and nothing counted; and `destroy` gives back a string left so, given the string itself.
void an_optional_without_a_value_holds_nothing(test::context_t *context)
{
    static const text_t NAME = {.data = "a name of more letters than a word", .length = 34};
    static const char *const STILL = " is `none`, and holds something still: `destroy` what it holds, or begin it from `{}`";
    left_t leaving[] = {{leaving_t::given, false}, {leaving_t::written, false}, {leaving_t::put, false}, {leaving_t::listed, false}, {leaving_t::entered, false}};
    host_t *host = create_host(context->allocator);
    module_t test_module = add_module(host, "test");
    static const char *const ROWS[][2] = {{"give", "function(v ?string) ?string"}, {"write", "function(&mutable v ?string)"}, {"put", "function(&mutable all []?string)"}, {"list", "function(v ?string) []?string"}, {"enter", "function(v ?string) [int: ?string]"}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        const function_row_t row = {.name = ROWS[index][0], .signature = ROWS[index][1], .called = _leave, .function_data = &leaving[index], .effect = effect_t::writes};
        PYCO_SCRIPT_CHECK(context, add_function(test_module, &row));
    }
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    for (uint32_t level = 0; level < 2; level++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        compile_options_t options = {.host = host};
        options.unoptimized = level == 0;
        const bool compiled = compile_text(compiler, {.data = EMPTIED, .length = sizeof(EMPTIED) - 1}, options, &program) == compiled_t::compiled;
        if (!compiled)
        {
            const text_t said = diagnostics_text(compiler);
            printf("%.*s", static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_REQUIRE(context, compiled);
        destroy(compiler);
        PYCO_SCRIPT_REQUIRE(context, layout_of(program, type_spelled("main.deep")).size == sizeof(deep_t) && layout_of(program, type_spelled("main.boxed")).size == sizeof(boxed_t));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
        // The string left there, and bytes nobody wrote.
        for (uint32_t left = 0; left < 2; left++)
        {
            named_t named = {};
            boxed_t boxed = {};
            deep_t deep;
            memset(&deep, 0, sizeof(deep));
            named.n = 3;
            boxed.tag = 1;
            deep.n = 4;
            if (left == 0)
            {
                PYCO_SCRIPT_CHECK(context, assign(running, &named.name.held, NAME) && assign(running, &boxed.name.held, NAME) && assign(running, &deep.notes[1].held.text, NAME));
                deep.notes[1].held.tag = 1;
            }
            else
            {
                memset(&named.name.held, 0xA5, sizeof(named.name.held));
                memset(&boxed.name.held, 0xA5, sizeof(boxed.name.held));
                memset(&deep.notes[1].held, 0xA5, sizeof(deep.notes[1].held));
            }
            int32_t answer = 0;
            const unheld_t refusals[] = {{"seen", "function(&v main.named) int", {.address = &named, .size = sizeof(named), .kind = argument_kind_t::value}, ", its field `name`"},
                            {"copied", "function(v main.named) int", {.address = &named, .size = sizeof(named), .kind = argument_kind_t::value}, ", its field `name`"},
                            {"emptied", "function(&mutable v main.named)", {.address = &named, .size = sizeof(named), .kind = argument_kind_t::owned}, ", its field `name`"},
                            {"noted", "function(v main.deep) int", {.address = &deep, .size = sizeof(deep), .kind = argument_kind_t::value}, ", its field `notes`, element 1"},
                            {"cased", "function(v main.boxed) int", {.address = &boxed, .size = sizeof(boxed), .kind = argument_kind_t::value}, ", its case's value 0"}};
            for (const unheld_t &refusal : refusals)
            {
                const argument_t values[] = {refusal.value, {.address = &answer, .size = sizeof(answer), .kind = argument_kind_t::value}};
                const function_t function = find(program, refusal.name, refusal.signature);
                char expected[256];
                snprintf(expected, sizeof(expected), "`%s`: argument 0%s%s", refusal.name, refusal.where, STILL);
                const call_status_t status = call(running, function, values, refusal.value.kind == argument_kind_t::owned ? 1 : 2);
                const bool right = status == call_status_t::mismatched && same_text(trap_message(running), expected);
                if (!right)
                {
                    printf("`%s`, left %u: status %u, `%.*s`\n", refusal.name, left, static_cast<uint32_t>(status), static_cast<int>(trap_message(running).length), trap_message(running).data);
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
            named_t other = {};
            PYCO_SCRIPT_CHECK(context, !copy(program, type_spelled("main.named"), &other, &named, sizeof(named)) && !assign(running, program, type_spelled("main.named"), &other, &named, sizeof(named)) && other.name.held._block == nullptr);
            if (left == 0)
            {
                // `destroy` can't tell a string from bytes never written, so it takes what is held by its own type.
                PYCO_SCRIPT_CHECK(context, !destroy(running, program, type_spelled("main.named"), &named, sizeof(named)) && named.name.held._block != nullptr);
                PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("string"), &named.name.held, sizeof(string_t)) && destroy(running, program, type_spelled("string"), &boxed.name.held, sizeof(string_t)) && destroy(running, program, type_spelled("main.note"), &deep.notes[1].held, sizeof(note_t)));
                PYCO_SCRIPT_CHECK(context, named.name.held._block == nullptr && deep.notes[1].held.text._block == nullptr && destroy(running, program, type_spelled("main.named"), &named, sizeof(named)));
            }
        }
        // What nothing is counted of says nothing: the bytes between two members, a field beside an empty string, and
        // what stands past the payload of the case whose tag is there.
        deep_t junk;
        memset(&junk, 0, sizeof(junk));
        junk.n = 4;
        memset(reinterpret_cast<uint8_t *>(&junk.notes[0].held) + sizeof(uint32_t), 0xA5, sizeof(note_t) - sizeof(uint32_t));
        junk.tagged.held.n = 5;
        int32_t n = 0;
        const argument_t junks[] = {{.address = &junk, .size = sizeof(junk), .kind = argument_kind_t::value}, {.address = &n, .size = sizeof(n), .kind = argument_kind_t::value}};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "noted", "function(v main.deep) int"), junks, 2) == call_status_t::returned && n == 4);
        // And what a host's function leaves so: twice each, and nothing is left over.
        static const char *const GIVING[] = {"given", "written", "put", "listed", "entered"};
        for (uint32_t index = 0; index < 2 * PYCO_SCRIPT_COUNT_OF(GIVING); index++)
        {
            const uint32_t which = index / 2;
            bool boolean = false;
            int32_t number = -1;
            const bool maker = which > 2;
            const argument_t values[] = {{.address = &NAME, .size = sizeof(NAME), .kind = argument_kind_t::text}, {.address = maker ? static_cast<const void *>(&number) : &boolean, .size = maker ? 4u : 1u, .kind = argument_kind_t::value}};
            leaving[which].made = maker;
            const call_status_t status = call(running, find(program, GIVING[which], maker ? "function(text string) int" : "function(text string) bool"), values, 2);
            const bool right = maker ? status == call_status_t::returned && number == 0 && !leaving[which].made : status == call_status_t::broken_promise;
            if (!right)
            {
                printf("`%s`: status %u, %d, `%.*s`\n", GIVING[which], static_cast<uint32_t>(status), number, static_cast<int>(trap_message(running).length), trap_message(running).data);
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
    destroy(host);
}
