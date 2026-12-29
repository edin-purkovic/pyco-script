// tests/api/reflection_tests.cpp - what a host reads of a program's declarations (docs/language/20 "Reflection", 19,
// plans/007-boundary 05-3): a program with every kind of them told whole; drawn programs, each told as it was drawn,
// with the sizes and offsets worked out here; every entry found and called by its declaration; questions about nothing;
// and the block's list broken a word at a time, each refused by its rule.
#include "cases.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/bytecode/block.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    struct near_t
    {
        int32_t low;
        int32_t high = 2;
    };
    struct note_t
    {
        string_t text;
        int32_t rank = 3;
    };
} // namespace

static host_t *_reading_host(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    const bool kept = add_annotation<near_t>(host, "near", {field("low", &near_t::low), optional_field("high", &near_t::high)}, {.targets = 0, .repeatable = true}) &&
                      add_annotation<note_t>(host, "note", {field("text", &note_t::text), optional_field("rank", &note_t::rank)}) && add_annotation(host, "on_hit");
    PYCO_SCRIPT_CHECK(context, kept && is_valid(host));
    return host;
}

// ---- what is told of a program, in lines
// ------------------------------------------------------------------------------

static void _say(core::string_builder_t *out, const char *text)
{
    PYCO_SCRIPT_UNUSED(core::append(out, core::text(text)));
}

static void _say(core::string_builder_t *out, text_t text)
{
    PYCO_SCRIPT_UNUSED(core::append(out, core::string_view_t{.data = text.data, .length = text.length}));
}

static void _say_number(core::string_builder_t *out, int64_t number)
{
    PYCO_SCRIPT_UNUSED(core::append_integer(out, number));
}

// ` {text}`, a line feed in it written `/`; nothing for none.
static void _say_comment(core::string_builder_t *out, text_t text)
{
    if (text.data == nullptr)
    {
        return;
    }
    _say(out, " {");
    for (uint32_t at = 0; at < text.length; at++)
    {
        PYCO_SCRIPT_UNUSED(core::append_byte(out, text.data[at] == '\n' ? '/' : text.data[at]));
    }
    _say(out, "}");
}

template <typename holder> static void _say_notes(test::context_t *context, core::string_builder_t *out, const program_t *program, const holder &on)
{
    uint32_t nears = 0;
    for (uint32_t index = 0; index < annotation_count(program, on); index++)
    {
        const annotation_t note = annotation_at(program, on, index);
        _say(out, " @");
        _say(out, note.name);
        if (same_text(note.name, "near"))
        {
            const near_t *values = find_annotation<near_t>(program, on, "near", nears++);
            PYCO_SCRIPT_CHECK(context, values != nullptr && values == note.values && note.size == sizeof(near_t));
            _say(out, "(");
            _say_number(out, values->low);
            _say(out, " ");
            _say_number(out, values->high);
            _say(out, ")");
        }
        else if (same_text(note.name, "note"))
        {
            const note_t *values = find_annotation<note_t>(program, on, "note");
            PYCO_SCRIPT_CHECK(context, values != nullptr && values == note.values);
            _say(out, "(");
            _say(out, text_of(values->text));
            _say(out, " ");
            _say_number(out, values->rank);
            _say(out, ")");
        }
        else
        {
            PYCO_SCRIPT_CHECK(context, note.values == nullptr && note.size == 0 && find_annotation<near_t>(program, on, "on_hit") == nullptr && has_annotation(program, on, "on_hit"));
        }
    }
    PYCO_SCRIPT_CHECK(context, find_annotation<near_t>(program, on, "near", nears) == nullptr && !has_annotation(program, on, "nothing") && has_annotation(program, on, "near") == (nears > 0));
}

static const char *const KINDS[] = {"nothing", "function", "method", "constant", "struct", "enum", "interface", "type"};
static const char *const MEMBERS[] = {"nothing", "field", "case", "payload", "parameter", "result", "member", "type_parameter"};
static const char *const MODES[] = {"", " &", " &mutable"};

template <typename holder> static void _say_members(test::context_t *context, core::string_builder_t *out, const program_t *program, const holder &on, const char *indent)
{
    for (uint32_t index = 0; index < on.member_count; index++)
    {
        const member_t member = member_at(program, on, index);
        _say(out, indent);
        _say(out, MEMBERS[static_cast<uint32_t>(member.kind)]);
        _say(out, " ");
        _say(out, member.name);
        _say(out, MODES[static_cast<uint32_t>(member.mode)]);
        _say(out, " `");
        _say(out, member.written);
        _say(out, "`");
        if (member.kind == member_kind_t::enum_case)
        {
            _say(out, " = ");
            _say_number(out, static_cast<int64_t>(member.value));
        }
        const type_info_t type = type_info(program, member.type);
        if (type.kind != type_kind_t::none)
        {
            _say(out, " ");
            _say(out, type.name);
            _say(out, " ");
            _say_number(out, member.offset);
            _say(out, "+");
            _say_number(out, type.size);
        }
        _say_comment(out, member.documentation);
        _say_notes(context, out, program, member);
        _say(out, "\n");
        _say_members(context, out, program, member, "    ");
    }
    PYCO_SCRIPT_CHECK(context, member_at(program, on, on.member_count).kind == member_kind_t::none);
}

// Every declaration in a line, and each of its members in one under it.
static void _tell(test::context_t *context, const program_t *program, core::string_builder_t *out)
{
    text_t module = {};
    for (uint32_t index = 0; index < declaration_count(program); index++)
    {
        const declaration_t declared = declaration_at(program, index);
        if (module.data != declared.module.data)
        {
            module = declared.module;
            _say(out, "in ");
            _say(out, module);
            _say(out, "\n");
        }
        _say(out, KINDS[static_cast<uint32_t>(declared.kind)]);
        _say(out, " ");
        _say(out, declared.name);
        _say(out, declared.exported ? " exported" : "");
        _say(out, declared.entry ? " entry" : "");
        _say(out, declared.generic ? " generic" : "");
        _say(out, declared.instance ? " instance" : "");
        const type_info_t type = type_info(program, declared.type);
        if (type.kind != type_kind_t::none)
        {
            _say(out, " ");
            _say(out, type.name);
            _say(out, " ");
            _say_number(out, type.size);
            _say(out, "/");
            _say_number(out, type.alignment);
            _say(out, type.has_default ? type.zero_is_default ? " zero" : " default" : "");
            const bool made = declared.kind == declared_t::structure || declared.kind == declared_t::enumeration || declared.kind == declared_t::interface;
            PYCO_SCRIPT_CHECK(context, !made || declaration_of(program, declared.type)._index == declared._index);
        }
        if (const void *value = value_of(program, declared))
        {
            _say(out, " = ");
            if (type.kind == type_kind_t::string)
            {
                _say(out, text_of(*static_cast<const string_t *>(value)));
            }
            else if (type.kind == type_kind_t::array)
            {
                const span_t<const int32_t> each = elements_of(*static_cast<const array_t<int32_t> *>(value));
                for (uint32_t at = 0; at < each.count; at++)
                {
                    _say(out, "[");
                    _say_number(out, each.first[at]);
                    _say(out, "]");
                }
            }
            else
            {
                int32_t number = 0;
                memcpy(&number, value, type.size < sizeof(number) ? type.size : sizeof(number));
                _say_number(out, number);
            }
        }
        _say_comment(out, declared.documentation);
        _say_notes(context, out, program, declared);
        _say(out, "\n");
        _say_members(context, out, program, declared, "  ");
    }
    PYCO_SCRIPT_CHECK(context, declaration_at(program, declaration_count(program)).kind == declared_t::none);
}

// ---- drawn programs
// ---------------------------------------------------------------------------------------------------

namespace
{
    // A type a member may have: as its own module writes it, as the root does, and what it takes.
    struct known_t
    {
        char written[40];
        char abroad[48];
        uint32_t size;
        uint32_t alignment;
        bool hidden; // the root's own, not exported, which nothing exported may name (E1709)
    };

    constexpr uint32_t KNOWN_MOST = 64;

    struct drawing_t
    {
        test::random_t random;
        core::string_builder_t source[2]; // the root module's and `gfx`'s
        core::string_builder_t wanted[2]; // what is told of each
        core::string_builder_t made;      // of `gfx`'s generics' instances, after its last
        known_t known[KNOWN_MOST];
        uint32_t known_count;
        uint32_t next;          // a name's number
        uint32_t boxes[4];      // `gfx`'s generics
        uint32_t box_count;
        bool boxed[4][3];       // which instances the root has met
        core::string_builder_t structs; // the module's own, by number, a byte each
    };
} // namespace

static const known_t SCALARS[] = {{"bool", "bool", 1, 1, false}, {"int8", "int8", 1, 1, false}, {"int16", "int16", 2, 2, false}, {"int", "int", 4, 4, false}, {"int64", "int64", 8, 8, false}, {"uint8", "uint8", 1, 1, false}, {"float", "float", 4, 4, false}, {"float64", "float64", 8, 8, false},
                                  {"string", "string", 8, 8, false}, {"vec3", "vec3", 12, 4, false}, {"[]int", "[]int", 8, 8, false}, {"[string: int]", "[string: int]", 8, 8, false}, {"[3]int16", "[3]int16", 6, 2, false}, {"?int64", "?int64", 16, 8, false}, {"?bool", "?bool", 2, 1, false}};
static const known_t FILLS[] = {{"int", "int", 4, 4, false}, {"string", "string", 8, 8, false}, {"int8", "int8", 1, 1, false}};

static void _write(core::string_builder_t *out, const char *text)
{
    PYCO_SCRIPT_UNUSED(core::append(out, core::text(text)));
}

// A run of comment lines above what comes next, or none, and what must be told of it.
static void _draw_comment(drawing_t *drawing, uint32_t in, const char *indent, core::string_builder_t *wanted)
{
    static const char *const LINES[][2] = {{"# above it", "above it"}, {"#close", "close"}, {"#", ""}, {"#   three", "  three"}, {"# a # in it", "a # in it"}};
    const uint32_t count = test::below(&drawing->random, 3) == 0 ? 1 + test::below(&drawing->random, 3) : 0;
    if (test::below(&drawing->random, 6) == 0 && indent[0] == 0)
    {
        _write(&drawing->source[in], "# of nothing below\n\n");
    }
    if (count == 0)
    {
        return;
    }
    char told[96] = "";
    uint32_t length = 0;
    for (uint32_t line = 0; line < count; line++)
    {
        const uint32_t which = test::below(&drawing->random, PYCO_SCRIPT_COUNT_OF(LINES));
        _write(&drawing->source[in], indent);
        _write(&drawing->source[in], LINES[which][0]);
        _write(&drawing->source[in], "\n");
        length += static_cast<uint32_t>(snprintf(told + length, sizeof(told) - length, "%s%s", line == 0 ? "" : "/", LINES[which][1]));
    }
    if (length > 0) // a run of one empty line says nothing
    {
        _write(wanted, " {");
        _write(wanted, told);
        _write(wanted, "}");
    }
}

// Annotations before what comes next, up to three, and what must be told of them.
static void _draw_notes(drawing_t *drawing, uint32_t in, core::string_builder_t *wanted)
{
    const uint32_t nears = test::below(&drawing->random, 4) == 0 ? 1 + test::below(&drawing->random, 2) : 0;
    char text[96];
    for (uint32_t index = 0; index < nears; index++)
    {
        const int32_t low = static_cast<int32_t>(test::below(&drawing->random, 200)) - 100;
        const bool high = test::below(&drawing->random, 2) == 0;
        snprintf(text, sizeof(text), high ? "@near(high = %d + 1, low = %d) " : "@near(%d) ", low, low); // the second is the first's too
        _write(&drawing->source[in], text);
        snprintf(text, sizeof(text), " @near(%d %d)", low, high ? low + 1 : 2);
        _write(wanted, text);
    }
    if (test::below(&drawing->random, 6) == 0)
    {
        const uint32_t rank = test::below(&drawing->random, 9);
        snprintf(text, sizeof(text), "@note(\"n{%u}\", %u) ", rank, rank);
        _write(&drawing->source[in], text);
        snprintf(text, sizeof(text), " @note(n%u %u)", rank, rank);
        _write(wanted, text);
    }
    if (test::below(&drawing->random, 6) == 0)
    {
        _write(&drawing->source[in], "@on_hit ");
        _write(wanted, " @on_hit");
    }
}

// A type for a member: one of the language's, or one declared before, `gfx`'s from the root too.
static known_t _draw_type(drawing_t *drawing, bool exported)
{
    if (drawing->known_count > 0 && test::below(&drawing->random, 3) == 0)
    {
        const known_t &known = drawing->known[test::below(&drawing->random, drawing->known_count)];
        if (!exported || !known.hidden)
        {
            return known;
        }
    }
    return SCALARS[test::below(&drawing->random, PYCO_SCRIPT_COUNT_OF(SCALARS))];
}

static void _know(drawing_t *drawing, uint32_t in, const char *name, uint32_t size, uint32_t alignment, bool exported)
{
    if (drawing->known_count < KNOWN_MOST)
    {
        known_t *made = &drawing->known[drawing->known_count++];
        *made = {.written = {}, .abroad = {}, .size = size, .alignment = alignment, .hidden = !exported};
        snprintf(made->written, sizeof(made->written), "%s%s", in == 1 ? "gfx." : "", name); // as the root writes it
        snprintf(made->abroad, sizeof(made->abroad), "%s", name);
    }
}

// A type as the module being drawn writes it: `gfx`'s own there without its module's name.
static const char *_in(const known_t &type, uint32_t in)
{
    return in == 1 && strncmp(type.written, "gfx.", 4) == 0 ? type.abroad : type.written;
}

// Fields at C's places: from `at`, the end and the alignment so far.
static uint32_t _placed(uint32_t *at, uint32_t *alignment, const known_t &type)
{
    const uint32_t offset = (*at + type.alignment - 1) / type.alignment * type.alignment;
    *at = offset + type.size;
    *alignment = type.alignment > *alignment ? type.alignment : *alignment;
    return offset;
}

static uint32_t _rounded(uint32_t size, uint32_t alignment)
{
    return (size + alignment - 1) / alignment * alignment;
}

// A type declared by one of `gfx`'s generics with its parameter filled in, told once, the first time the root has it.
static known_t _draw_instance(drawing_t *drawing)
{
    const uint32_t box = test::below(&drawing->random, drawing->box_count);
    const uint32_t which = test::below(&drawing->random, PYCO_SCRIPT_COUNT_OF(FILLS));
    const known_t &fill = FILLS[which];
    uint32_t at = 0;
    uint32_t alignment = 1;
    const uint32_t held = _placed(&at, &alignment, fill);
    const uint32_t beside = _placed(&at, &alignment, {"[]", "[]", 8, 8, false});
    known_t type = {.written = {}, .abroad = {}, .size = _rounded(at, alignment), .alignment = alignment, .hidden = false};
    snprintf(type.written, sizeof(type.written), "gfx.b_%u[%s]", drawing->boxes[box], fill.written);
    if (!drawing->boxed[box][which])
    {
        drawing->boxed[box][which] = true;
        char text[360];
        snprintf(text, sizeof(text), "struct b_%u[%s] exported instance %s %u/%u zero {the box} @near(4 2)\n  field held `%s` %s %u+%u {what it holds} @near(5 2)\n  field beside `[]%s` []%s %u+8\n", drawing->boxes[box], fill.written, type.written, type.size,
                 type.alignment, fill.written, fill.written, held, fill.size, fill.written, fill.written, beside);
        _write(&drawing->made, text);
    }
    return type;
}

static void _draw_declaration(drawing_t *drawing, uint32_t in)
{
    core::string_builder_t *source = &drawing->source[in];
    core::string_builder_t *wanted = &drawing->wanted[in];
    const allocator_t *allocator = source->bytes.allocator;
    core::string_builder_t after = {.bytes = {.allocator = allocator}}; // the comment's and the annotations' words, which end the line
    core::string_builder_t members = {.bytes = {.allocator = allocator}};
    char text[400];
    const uint32_t number = drawing->next++;
    const uint32_t kind = test::below(&drawing->random, in == 1 && drawing->box_count < 4 ? 8 : 7);
    _draw_comment(drawing, in, "", &after);
    const uint32_t before = after.bytes.count;
    if (kind != 7)
    {
        _draw_notes(drawing, in, &after);
    }
    const bool exported = in == 1 || test::below(&drawing->random, 2) == 0; // what the root may name of `gfx`
    const char *const shown = exported ? " exported" : "";
    _write(source, exported ? "export " : "");
    switch (kind)
    {
    case 0: // a constant, whose value is told where it is annotated
    {
        const int32_t value = static_cast<int32_t>(test::below(&drawing->random, 1000));
        snprintf(text, sizeof(text), "C_%u :: %d * 2\n\n", number, value);
        _write(source, text);
        const bool noted = after.bytes.count > before;
        snprintf(text, sizeof(text), noted ? "constant C_%u%s int 4/4 zero = %d" : "constant C_%u%s int 4/4 zero", number, shown, value * 2);
        _write(wanted, text);
        break;
    }
    case 1:
    case 2: // a struct, with a method now and then
    {
        snprintf(text, sizeof(text), "s_%u :: struct {\n", number);
        _write(source, text);
        uint32_t at = 0;
        uint32_t alignment = 1;
        const uint32_t count = 1 + test::below(&drawing->random, 4);
        bool zero = true;
        for (uint32_t index = 0; index < count; index++)
        {
            core::string_builder_t noted = {.bytes = {.allocator = allocator}};
            _draw_comment(drawing, in, "    ", &noted);
            _write(source, "    ");
            _draw_notes(drawing, in, &noted);
            const known_t type = in == 0 && drawing->box_count > 0 && test::below(&drawing->random, 4) == 0 ? _draw_instance(drawing) : _draw_type(drawing, exported);
            const bool given = strcmp(type.written, "int") == 0 && test::below(&drawing->random, 2) == 0;
            zero = zero && !given;
            snprintf(text, sizeof(text), "f_%u %s%s,\n", index, _in(type, in), given ? " = 7" : "");
            _write(source, text);
            snprintf(text, sizeof(text), "  field f_%u `%s` %s %u+%u", index, _in(type, in), type.written, _placed(&at, &alignment, type), type.size);
            _write(&members, text);
            PYCO_SCRIPT_UNUSED(core::append(&members, core::view(&noted)));
            _write(&members, "\n");
            core::destroy(&noted.bytes);
        }
        _write(source, "}\n\n");
        snprintf(text, sizeof(text), "s_%u", number);
        PYCO_SCRIPT_UNUSED(zero); // a field's own type may hold a default, so the word is compared without it
        snprintf(text, sizeof(text), "struct s_%u%s %ss_%u %u/%u ?", number, shown, in == 1 ? "gfx." : "", number, _rounded(at, alignment), alignment);
        _write(wanted, text);
        snprintf(text, sizeof(text), "s_%u", number);
        _know(drawing, in, text, _rounded(at, alignment), alignment, exported);
        break;
    }
    case 3: // an enum, of numbers or with payloads
    {
        const bool payloads = test::below(&drawing->random, 2) == 0;
        const uint32_t under = test::below(&drawing->random, 3);
        static const known_t UNDER[] = {{"", "", 4, 4, false}, {"uint8 ", "", 1, 1, false}, {"int64 ", "", 8, 8, false}};
        snprintf(text, sizeof(text), "e_%u :: enum %s{\n", number, payloads ? "" : UNDER[under].written);
        _write(source, text);
        const uint32_t count = 1 + test::below(&drawing->random, 4);
        uint32_t value = 0;
        uint32_t most = 0;
        uint32_t alignment = 4; // its tag's, a uint32
        known_t fields[4][2] = {};
        uint32_t held[4] = {};
        for (uint32_t index = 0; index < count && payloads; index++)
        {
            held[index] = index == 0 ? 1 : test::below(&drawing->random, 3);
            uint32_t end = 0;
            uint32_t least = 1;
            for (uint32_t field = 0; field < held[index]; field++)
            {
                fields[index][field] = _draw_type(drawing, exported);
                PYCO_SCRIPT_UNUSED(_placed(&end, &least, fields[index][field]));
            }
            most = _rounded(end, least) > most ? _rounded(end, least) : most;
            alignment = least > alignment ? least : alignment;
        }
        const uint32_t union_at = _rounded(4, alignment);
        for (uint32_t index = 0; index < count; index++)
        {
            core::string_builder_t noted = {.bytes = {.allocator = allocator}};
            _draw_comment(drawing, in, "    ", &noted);
            _write(source, "    ");
            _draw_notes(drawing, in, &noted);
            value += payloads || index == 0 ? 0 : 1 + test::below(&drawing->random, 9);
            snprintf(text, sizeof(text), payloads ? "c_%u" : "c_%u = %u", index, value);
            _write(source, text);
            snprintf(text, sizeof(text), "  case c_%u `` = %u", index, payloads ? index : value);
            _write(&members, text);
            PYCO_SCRIPT_UNUSED(core::append(&members, core::view(&noted)));
            _write(&members, "\n");
            uint32_t end = 0;
            uint32_t least = 1;
            for (uint32_t field = 0; field < held[index]; field++)
            {
                const known_t &type = fields[index][field];
                snprintf(text, sizeof(text), "%sp_%u %s", field == 0 ? "(" : ", ", field, _in(type, in));
                _write(source, text);
                snprintf(text, sizeof(text), "    payload p_%u `%s` %s %u+%u\n", field, _in(type, in), type.written, union_at + _placed(&end, &least, type), type.size);
                _write(&members, text);
            }
            _write(source, held[index] > 0 ? "),\n" : ",\n");
            core::destroy(&noted.bytes);
        }
        _write(source, "}\n\n");
        const uint32_t size = payloads ? _rounded(union_at + most, alignment) : UNDER[under].size;
        const uint32_t aligned = payloads ? alignment : UNDER[under].alignment;
        snprintf(text, sizeof(text), "enum e_%u%s %se_%u %u/%u ?", number, shown, in == 1 ? "gfx." : "", number, size, aligned);
        _write(wanted, text);
        snprintf(text, sizeof(text), "e_%u", number);
        _know(drawing, in, text, size, aligned, exported);
        break;
    }
    case 4: // an interface
    {
        const known_t type = _draw_type(drawing, exported);
        const char *const whole = in == 1 ? "gfx." : "";
        snprintf(text, sizeof(text), "i_%u :: interface {\n    # its one\n    @near(9) one :: function(a %s, &mutable b int) (bool, int),\n    two :: mutable function(),\n}\n\n", number, _in(type, in));
        _write(source, text);
        snprintf(text, sizeof(text), "interface i_%u%s %si_%u 16/8", number, shown, whole, number);
        _write(wanted, text);
        snprintf(text, sizeof(text),
                 "  member one `` {its one} @near(9 2)\n    parameter this & `` %si_%u 0+16\n    parameter a `%s` %s 0+%u\n    parameter b &mutable `int` int 0+4\n    result  `bool` bool 0+1\n    result  `int` int 0+4\n  member two ``\n    parameter this &mutable `` %si_%u 0+16\n",
                 whole, number, _in(type, in), type.written, type.size, whole, number);
        _write(&members, text);
        break;
    }
    case 5: // a function, by every mode, and one that takes a function
    {
        if (test::below(&drawing->random, 4) == 0)
        {
            const known_t drawn = _draw_type(drawing, exported);
            snprintf(text, sizeof(text), "g_%u :: function(turn function(%s, &mutable int) %s, over function(function(&%s))) {\n}\n\n", number, _in(drawn, in), _in(drawn, in), _in(drawn, in));
            _write(source, text);
            snprintf(text, sizeof(text), "function g_%u%s", number, shown);
            _write(wanted, text);
            snprintf(text, sizeof(text), "  parameter turn `function(%s, &mutable int) %s` function(%s, &mutable int) %s 0+0\n  parameter over `function(function(&%s))` function(function(&%s)) 0+0\n", _in(drawn, in), _in(drawn, in), drawn.written, drawn.written, _in(drawn, in),
                     drawn.written);
            _write(&members, text);
            break;
        }
        const known_t taken = _draw_type(drawing, exported);
        const known_t given = _draw_type(drawing, exported);
        const uint32_t results = test::below(&drawing->random, 3);
        snprintf(text, sizeof(text), results == 0 ? "g_%u :: function(a %s, &b %s, @near(8) &mutable c int) {\n" : results == 1 ? "g_%u :: function(a %s, &b %s, @near(8) &mutable c int) int {\n" : "g_%u :: function(a %s, &b %s, @near(8) &mutable c int) (int, bool) {\n", number,
                 _in(taken, in), _in(given, in));
        _write(source, text);
        _write(source, results == 0 ? "    c = 1\n}\n\n" : results == 1 ? "    return c\n}\n\n" : "    return c, true\n}\n\n");
        snprintf(text, sizeof(text), "function g_%u%s%s", number, shown, in == 0 ? " entry" : "");
        _write(wanted, text);
        snprintf(text, sizeof(text), "  parameter a `%s` %s 0+%u\n  parameter b & `%s` %s 0+%u\n  parameter c &mutable `int` int 0+4 @near(8 2)\n", _in(taken, in), taken.written, taken.size, _in(given, in), given.written, given.size);
        _write(&members, text);
        _write(&members, results > 0 ? "  result  `int` int 0+4\n" : "");
        _write(&members, results > 1 ? "  result  `bool` bool 0+1\n" : "");
        break;
    }
    case 6: // a distinct type and another name
    {
        const known_t type = _draw_type(drawing, exported);
        const bool distinct = test::below(&drawing->random, 2) == 0;
        snprintf(text, sizeof(text), "d_%u :: %s%s\n\n", number, distinct ? "distinct " : "", _in(type, in));
        _write(source, text);
        char own[40];
        snprintf(own, sizeof(own), "%sd_%u", in == 1 ? "gfx." : "", number);
        snprintf(text, sizeof(text), "type d_%u%s %s %u/%u ?", number, shown, distinct ? own : type.written, type.size, type.alignment);
        _write(wanted, text);
        break;
    }
    default: // a generic of `gfx`'s
        drawing->boxes[drawing->box_count++] = number;
        snprintf(text, sizeof(text), "HELD_%u :: 1\n\n# the box\n@near(4) export b_%u[T: defaulted] :: struct {\n    # what it holds\n    @near(5) held T,\n    beside []T,\n}\n\n", number, number);
        _write(source, text);
        snprintf(text, sizeof(text), "constant HELD_%u exported int 4/4 zero", number);
        _write(wanted, text);
        break;
    }
    PYCO_SCRIPT_UNUSED(core::append(wanted, core::view(&after)));
    _write(wanted, "\n");
    PYCO_SCRIPT_UNUSED(core::append(wanted, core::view(&members)));
    if (kind == 7)
    {
        snprintf(text, sizeof(text), "struct b_%u exported generic {the box} @near(4 2)\n  type_parameter T `defaulted`\n  field held `T` {what it holds} @near(5 2)\n  field beside `[]T`\n", number);
        _write(wanted, text);
    }
    core::destroy(&after.bytes);
    core::destroy(&members.bytes);
}

// Whether what is told is what was drawn, where a struct's or an enum's default is `?`, any of the words for it.
static bool _told_right(core::string_view_t told, core::string_view_t wanted, uint32_t *line)
{
    uint32_t at = 0;
    *line = 1;
    for (uint32_t index = 0; index < wanted.length; index++)
    {
        if (wanted.data[index] == '?' && index > 0 && wanted.data[index - 1] == ' ' && (index + 1 == wanted.length || wanted.data[index + 1] == '\n' || wanted.data[index + 1] == ' '))
        {
            while (at < told.length && told.data[at] >= 'a' && told.data[at] <= 'z')
            {
                at++;
            }
            continue;
        }
        if (at >= told.length || told.data[at] != wanted.data[index])
        {
            return false;
        }
        *line += wanted.data[index] == '\n' ? 1 : 0;
        at++;
    }
    return at == told.length;
}

void drawn_declarations_are_told_as_written(test::context_t *context)
{
    host_t *host = _reading_host(context);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    test::random_t random = {.state = test::seed(context)};
    const uint32_t programs = test::iterations(context, 400);
    uint32_t wrong = 0;
    uint64_t declarations = 0;
    for (uint32_t index = 0; index < programs; index++)
    {
        drawing_t drawing = {};
        drawing.random = {.state = test::next(&random)};
        core::string_builder_t *const all[] = {&drawing.source[0], &drawing.source[1], &drawing.wanted[0], &drawing.wanted[1], &drawing.made, &drawing.structs};
        for (core::string_builder_t *builder : all)
        {
            builder->bytes.allocator = context->allocator;
        }
        const uint32_t of_gfx = test::below(&drawing.random, 10);
        for (uint32_t made = 0; made < of_gfx; made++)
        {
            _draw_declaration(&drawing, 1);
        }
        _write(&drawing.source[0], "import gfx\n\n");
        const uint32_t of_root = 1 + test::below(&drawing.random, 14);
        for (uint32_t made = 0; made < of_root; made++)
        {
            _draw_declaration(&drawing, 0);
        }
        _write(&drawing.source[0], "main :: function() {\n}\n");
        core::string_builder_t wanted = {.bytes = {.allocator = context->allocator}};
        _write(&wanted, "in main\n");
        PYCO_SCRIPT_UNUSED(core::append(&wanted, core::view(&drawing.wanted[0])));
        _write(&wanted, "function main entry\n");
        _write(&wanted, of_gfx > 0 ? "in gfx\n" : "");
        PYCO_SCRIPT_UNUSED(core::append(&wanted, core::view(&drawing.wanted[1])));
        PYCO_SCRIPT_UNUSED(core::append(&wanted, core::view(&drawing.made)));
        PYCO_SCRIPT_UNUSED(core::append_byte(&drawing.source[0], '\0'));
        PYCO_SCRIPT_UNUSED(core::append_byte(&drawing.source[1], '\0'));
        const api_file_t files[] = {{"main.pyco", drawing.source[0].bytes.data}, {"gfx.pyco", drawing.source[1].bytes.data}};
        const api_files_t given = {files, 2};
        for (uint32_t option = 0; option < 2; option++)
        {
            compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(&given), .host = host};
            options.unoptimized = option == 0;
            program_t *program = nullptr;
            const compiled_t compiled = compile(compiler, options, &program);
            core::string_builder_t told = {.bytes = {.allocator = context->allocator}};
            uint32_t line = 0;
            if (compiled == compiled_t::compiled)
            {
                _tell(context, program, &told);
                declarations += declaration_count(program);
            }
            if (compiled != compiled_t::compiled || !_told_right(core::view(&told), core::view(&wanted), &line))
            {
                if (wrong++ < 2)
                {
                    const text_t said = diagnostics_text(compiler);
                    const text_t broke = fault(compiler);
                    printf("program %u at level %u, line %u, ended %u: %.*s%.*s\n%s---\n%s---\nit is told as\n%.*s---\nand not\n%.*s", index, option, line, static_cast<uint32_t>(compiled), static_cast<int>(said.length), said.data, static_cast<int>(broke.length), broke.data,
                           files[0].text, files[1].text, static_cast<int>(told.bytes.count), told.bytes.data, static_cast<int>(wanted.bytes.count), wanted.bytes.data);
                }
            }
            core::destroy(&told.bytes);
            destroy(program);
        }
        core::destroy(&wanted.bytes);
        for (core::string_builder_t *builder : all)
        {
            core::destroy(&builder->bytes);
        }
    }
    printf("pyco-script-api-tests: drawn declarations: %u programs at two levels, %llu declarations told, %u wrong\n", programs, static_cast<unsigned long long>(declarations), wrong);
    PYCO_SCRIPT_CHECK(context, wrong == 0 && declarations > programs);
    destroy(compiler);
    destroy(host);
}

// ---- a program with every kind of declaration
// -------------------------------------------------------------------------

static const char MAIN[] = R"(import gfx

# How far it falls in a second.
#   In metres.
@near(0, 20)
export GRAVITY :: 9.8

@note("limit") LIMIT :: 5
WIDE :: 5000000000
@note("name", 7) NAME :: "a{1 + 1}"
@note("many") MANY :: [1, 2, 3]

# A mover.
# It moves.
export mover :: struct {
    # where it is
    @near(low = -1) at gfx.point,
    speed float = 1.5,   # how fast
    # its box
    held gfx.box[int],
    all []gfx.box[gfx.box[string]]
}

@on_hit
export mover.update :: mutable function(@near(0) step float, &mutable count int) (int, string) {
    this.speed += step
    count += 1
    return count, NAME
}

mover.rest :: function() float {
    return this.speed
}

level :: enum uint8 { low = 3, @note("top") high = 200 }

shape :: enum {
    # round
    circle(@near(1) radius float, at gfx.point),
    empty,
    tagged(name string, size int8)
}

sized :: interface {
    # how large
    size :: function() float,
    grow :: mutable function(more float, &seen gfx.point) (bool, int)
}

seconds :: distinct float
number :: int
other :: mover
export feet :: gfx.feet

drive :: function(how function(function(int) int, int) int, turn function(&gfx.point, &mutable []int) (int, string), each function(&mutable span[mover]), may function(?int) int or string) int {
    return how(function(n int) int { return n }, 1)
}
turner :: function(shape, vec3) gfx.point

largest :: function[T: ordered + defaulted](values []T, @near(3) limit int) T or string {
    if values.length() == 0 || limit == 0 {
        fail "none"
    }
    return values[0]
}

@on_hit
main :: function() int {
    all := mover{}
    count := LIMIT + int(GRAVITY)
    _, _ = all.update(1.0, &mutable count)
    _ = all.rest()
    _ = largest([1], 2)
    return count
}
)";
static const char GFX[] = R"(export point :: struct { x float, y float }
# A box of one.
@note("boxed") export box[T] :: struct {
    # what it holds
    @near(5) held T,
    beside []T
}
export box[T].get :: function() T {
    return this.held
}
export either[T, E: printable] :: enum { one(held T), other(problem E, n int) }
export kept :: struct { which either[int, string], at ?box[point] }
export counted :: function[T: defaulted](n int, &at point, unlisted box[int8]) int {
    return n
}
export feet :: distinct float
main :: function() {
}
)";
static const char TOLD[] = R"(in main
constant GRAVITY exported float 4/4 zero = 1092406477 {How far it falls in a second./  In metres.} @near(0 20)
constant LIMIT int 4/4 zero = 5 @note(limit 3)
constant WIDE int64 8/8 zero
constant NAME string 8/8 zero = a2 @note(name 7)
constant MANY []int 8/8 zero = [1][2][3] @note(many 3)
struct mover exported mover 40/8 default {A mover./It moves.}
  field at `gfx.point` gfx.point 0+8 {where it is} @near(-1 2)
  field speed `float` float 8+4
  field held `gfx.box[int]` gfx.box[int] 16+16 {its box}
  field all `[]gfx.box[gfx.box[string]]` []gfx.box[gfx.box[string]] 32+8
method mover.update exported entry @on_hit
  parameter this &mutable `` mover 0+40
  parameter step `float` float 0+4 @near(0 2)
  parameter count &mutable `int` int 0+4
  result  `int` int 0+4
  result  `string` string 0+8
method mover.rest entry
  parameter this & `` mover 0+40
  result  `float` float 0+4
enum level level 1/1 default
  case low `` = 3
  case high `` = 200 @note(top 3)
enum shape shape 24/8 zero
  case circle `` = 0 {round}
    payload radius `float` float 8+4 @near(1 2)
    payload at `gfx.point` gfx.point 12+8
  case empty `` = 1
  case tagged `` = 2
    payload name `string` string 8+8
    payload size `int8` int8 16+1
interface sized sized 16/8
  member size `` {how large}
    parameter this & `` sized 0+16
    result  `float` float 0+4
  member grow ``
    parameter this &mutable `` sized 0+16
    parameter more `float` float 0+4
    parameter seen & `gfx.point` gfx.point 0+8
    result  `bool` bool 0+1
    result  `int` int 0+4
type seconds seconds 4/4 zero
type number int 4/4 zero
type other mover 40/8 default
type feet exported gfx.feet 4/4 zero
function drive
  parameter how `function(function(int) int, int) int` function(function(int) int, int) int 0+0
  parameter turn `function(&gfx.point, &mutable []int) (int, string)` function(&gfx.point, &mutable []int) (int, string) 0+0
  parameter each `function(&mutable span[mover])` function(&mutable span[mover]) 0+0
  parameter may `function(?int) int or string` function(?int) int or string 0+0
  result  `int` int 0+4
type turner function(shape, vec3) gfx.point 0/0
function largest generic
  type_parameter T `ordered + defaulted`
  parameter values `[]T`
  parameter limit `int` @near(3 2)
  result  `T or string`
function main entry @on_hit
  result  `int` int 0+4
in gfx
struct point exported gfx.point 8/4 zero
  field x `float` float 0+4
  field y `float` float 4+4
struct box exported generic {A box of one.} @note(boxed 3)
  type_parameter T ``
  field held `T` {what it holds} @near(5 2)
  field beside `[]T`
method box.get exported generic
  parameter this & ``
  result  `T`
enum either exported generic
  type_parameter T ``
  type_parameter E `printable`
  case one `` = 0
    payload held `T`
  case other `` = 0
    payload problem `E`
    payload n `int`
struct kept exported gfx.kept 48/8 zero
  field which `either[int, string]` gfx.either[int, string] 0+24
  field at `?box[point]` ?gfx.box[gfx.point] 24+24
function counted exported generic
  type_parameter T `defaulted`
  parameter n `int`
  parameter at & `point`
  parameter unlisted `box[int8]`
  result  `int`
type feet exported gfx.feet 4/4 zero
function main
struct box[int] exported instance gfx.box[int] 16/8 zero {A box of one.} @note(boxed 3)
  field held `int` int 0+4 {what it holds} @near(5 2)
  field beside `[]int` []int 8+8
struct box[gfx.box[string]] exported instance gfx.box[gfx.box[string]] 24/8 zero {A box of one.} @note(boxed 3)
  field held `gfx.box[string]` gfx.box[string] 0+16 {what it holds} @near(5 2)
  field beside `[]gfx.box[string]` []gfx.box[string] 16+8
enum either[int, string] exported instance gfx.either[int, string] 24/8 zero
  case one `` = 0
    payload held `int` int 8+4
  case other `` = 1
    payload problem `string` string 8+8
    payload n `int` int 16+4
struct box[gfx.point] exported instance gfx.box[gfx.point] 16/8 zero {A box of one.} @note(boxed 3)
  field held `gfx.point` gfx.point 0+8 {what it holds} @near(5 2)
  field beside `[]gfx.point` []gfx.point 8+8
struct box[string] exported instance gfx.box[string] 16/8 zero {A box of one.} @note(boxed 3)
  field held `string` string 0+8 {what it holds} @near(5 2)
  field beside `[]string` []string 8+8
)";

static program_t *_compiled(test::context_t *context, compiler_t *compiler, host_t *host, bool debug)
{
    const api_file_t files[] = {{"main.pyco", MAIN}, {"gfx.pyco", GFX}};
    const api_files_t given = {files, 2};
    compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(&given), .host = host};
    options.without_debug_info = !debug;
    program_t *program = nullptr;
    const compiled_t compiled = compile(compiler, options, &program);
    if (compiled != compiled_t::compiled)
    {
        const text_t said = diagnostics_text(compiler);
        const text_t broke = fault(compiler);
        printf("ended %u: %.*s%.*s\n", static_cast<uint32_t>(compiled), static_cast<int>(said.length), said.data, static_cast<int>(broke.length), broke.data);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    return program;
}

void a_host_reads_what_a_program_declares(test::context_t *context)
{
    host_t *host = _reading_host(context);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        program_t *program = _compiled(context, compiler, host, debug == 1);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::string_builder_t told = {.bytes = {.allocator = context->allocator}};
        _tell(context, program, &told);
        const bool right = core::equal(core::view(&told), core::text(TOLD));
        if (!right)
        {
            printf("it is told as\n%.*s", static_cast<int>(told.bytes.count), told.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&told.bytes);
        // Each where it stands, with debug information; and every entry found by its declaration, and no other.
        uint32_t entries = 0;
        for (uint32_t index = 0; index < declaration_count(program); index++)
        {
            const declaration_t declared = declaration_at(program, index);
            const position_t at = declared_at(program, declared);
            PYCO_SCRIPT_CHECK(context, debug == 1 ? at.line > 0 && at.column > 0 && at.file.length > 0 : at.line == 0 && at.file.length == 0);
            if (same_text(declared.name, "GRAVITY"))
            {
                PYCO_SCRIPT_CHECK(context, debug == 0 || (same_text(at.file, "main.pyco") && at.line == 6 && at.column == 8 && at.end_line == 6 && at.end_column == 15));
            }
            reason_t why = {};
            const function_t found = find(program, declared, "function()", &why);
            PYCO_SCRIPT_CHECK(context, found._of == nullptr && why.length > 0); // none has that signature
            entries += declared.entry ? 1 : 0;
            if (declared.entry && same_text(declared.name, "main"))
            {
                const entry_t<int32_t()> called = find_entry<int32_t()>(program, declared, &why);
                context_t *running = create_context({.allocator = context->allocator});
                int32_t gave = 0;
                PYCO_SCRIPT_CHECK(context, call(running, called, &gave) == call_status_t::returned && gave == 15 && same_text(declared.module, "main"));
                destroy(running);
            }
            if (!declared.entry && same_text(declared.name, "main")) // `gfx`'s, no entry by the name of the root's
            {
                PYCO_SCRIPT_CHECK(context, find_entry<int32_t()>(program, declared, &why).function._of == nullptr && strstr(why.text, "no entry point") != nullptr);
            }
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, entries, 3u);
        // From a type to what made it, and what it is made of.
        const shared_type_t boxes = {.text = "[]gfx.box[gfx.box[string]]", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
        const type_info_t list = type_info(program, type_of(program, &boxes));
        const type_info_t box = type_info(program, list.parts[0]);
        const declaration_t made = declaration_of(program, list.parts[0]);
        PYCO_SCRIPT_CHECK(context, list.kind == type_kind_t::array && list.size == 8 && box.kind == type_kind_t::structure && same_text(box.name, "gfx.box[gfx.box[string]]") && made.instance && same_text(made.name, "box[gfx.box[string]]") && same_text(made.module, "gfx"));
        PYCO_SCRIPT_CHECK(context, declaration_of(program, type_of(program, &boxes)).kind == declared_t::none);
        // Another name of a distinct type, in a module before its own, is not what declared it (AQ741).
        const declaration_t feet = declaration_of(program, type_spelled("gfx.feet"));
        PYCO_SCRIPT_CHECK(context, same_text(feet.name, "feet") && same_text(feet.module, "gfx") && same_text(declaration_of(program, type_spelled("main.seconds")).module, "main"));
        destroy(program);
    }
    destroy(compiler);
    destroy(host);
}

void a_type_named_once_is_told(test::context_t *context)
{
    // Each kind of type where one definition names it and nothing else in the program does, in every place that may: a
    // type that no value has is lowered for the list alone. What a place refuses is an error, and never a fault.
    static const char DECLARED[] = "point :: struct { x float }\ntag :: enum { a, b }\nshape :: enum { none_yet, c(n int) }\nsized :: interface { size :: function() int }\nmeters :: distinct float\n";
    static const char *const TYPES[] = {"bool", "int8", "uint64", "float64", "string", "vec3", "ivec2", "quat", "mat4", "[]int", "[string: int]", "[3]int", "?int", "int or string", "&span[int]", "function(int) int", "function(function(int))",
                                        "function(&point) (int, string)", "function(tag, vec4) shape", "point", "tag", "shape", "sized", "meters", "[2]mat3", "?vec4", "[tag: []string]"};
    static const char *const PLACES[][2] = {{"alone :: ", ""}, {"alone :: distinct ", ""}, {"alone :: function(a ", ") {\n}"}, {"alone :: function(&a ", ") {\n}"}, {"alone :: struct { a ", " }"}, {"alone :: enum { a(n ", "), b }"},
                                            {"alone :: interface { run :: function(a ", ") }"}, {"alone :: function(w function(", ")) {\n}"}, {"alone :: []", ""}};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    uint32_t told = 0;
    uint32_t refused = 0;
    for (const char *type : TYPES)
    {
        for (uint32_t place = 0; place < PYCO_SCRIPT_COUNT_OF(PLACES); place++)
        {
            // A span is passed by reference, its `&` before the parameter's name.
            const bool span = type[0] == '&';
            const bool named = place == 2 || place == 3 || place == 6;
            char text[640];
            snprintf(text, sizeof(text), "%s%s%s%s\nmain :: function() {\n}\n", DECLARED, span && place == 2 ? PLACES[3][0] : span && place == 6 ? "alone :: interface { run :: function(&a " : PLACES[place][0], span && (named || place != 7) ? type + 1 : type, PLACES[place][1]);
            for (uint32_t bare = 0; bare < 2; bare++)
            {
                compile_options_t options = {};
                options.without_declarations = bare == 1;
                program_t *program = nullptr;
                const compiled_t compiled = compile_text(compiler, text_of(text), options, &program);
                bool right = compiled == compiled_t::failed || compiled == compiled_t::compiled;
                for (uint32_t index = 0; index < declaration_count(program); index++)
                {
                    const declaration_t declared = declaration_at(program, index);
                    if (!same_text(declared.name, "alone") || declared.kind == declared_t::enumeration)
                    {
                        continue;
                    }
                    // The definition's own type, or its one member's.
                    const member_t member = member_at(program, declared, 0);
                    const type_info_t info = type_info(program, declared.kind == declared_t::type ? declared.type : declared.kind == declared_t::interface ? member_at(program, member, 1).type : member.type);
                    right = right && info.name.length > 0 && info.kind != type_kind_t::none;
                    told++;
                }
                refused += compiled == compiled_t::failed && bare == 0 ? 1 : 0;
                if (!right)
                {
                    const text_t broke = fault(compiler);
                    printf("ended %u: %.*s\n%s\n", static_cast<uint32_t>(compiled), static_cast<int>(broke.length), broke.data, text);
                }
                PYCO_SCRIPT_CHECK(context, right);
                destroy(program);
            }
        }
    }
    printf("pyco-script-api-tests: types named once: %u told, %u refused by their place\n", told, refused);
    PYCO_SCRIPT_CHECK(context, told > 170);
    destroy(compiler);
}

void a_default_no_program_holds_is_said(test::context_t *context)
{
    // A field's default that a few lines write and a program may not hold whole (`whole_limits_t`): a script's code
    // makes it, and the host is told that it can't have it, by the struct that gives it (AQ749).
    char text[1024];
    int length = snprintf(text, sizeof(text), "big :: struct { cells [65536]int }\nitem :: struct { n int = 3, below int64 = -1, most uint64 = uint64(18446744073709551615), table []big = [");
    for (uint32_t index = 0; index < 20; index++)
    {
        length += snprintf(text + length, sizeof(text) - static_cast<uint32_t>(length), "%sbig{}", index == 0 ? "" : ", ");
    }
    snprintf(text + length, sizeof(text) - static_cast<uint32_t>(length), "] }\nholder :: struct { first int, one item }\ntake :: function(v item, h holder, b big) int {\n    return v.n + h.first + b.cells[0]\n}\nmade :: function() int {\n    v := item{}\n    return v.table.length() + v.n\n}\n");
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (uint32_t form = 0; form < 4; form++)
    {
        compile_options_t options = {};
        options.without_declarations = form % 2 == 1;
        options.unoptimized = form < 2;
        program_t *program = nullptr;
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of(text), options, &program) == compiled_t::compiled);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        static const char *const NAMES[] = {"main.item", "main.holder", "main.big"};
        for (uint32_t which = 0; which < 3; which++)
        {
            const host_type_t type = type_spelled(NAMES[which]);
            const type_info_t info = type_info(program, type);
            void *memory = core::allocate(context->allocator, info.size, MAXIMUM_ALIGNMENT);
            reason_t why = {};
            const bool begun = initialize(program, type, memory, info.size, &why);
            static const char *const SAID[] = {"`item` has no default a host may have: one that `item` gives a field is more than a program holds whole", "`holder` has no default a host may have: one that `item` gives a field is more than a program holds whole", ""};
            PYCO_SCRIPT_CHECK(context, begun == (which == 2) && info.has_default == begun && info.zero_is_default == begun && same_text({.data = why.text, .length = why.length}, SAID[which]));
            core::free(context->allocator, memory, info.size, MAXIMUM_ALIGNMENT);
        }
        context_t *running = create_context({.allocator = context->allocator});
        int32_t gave = 0;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "made"), &gave) == call_status_t::returned && gave == 23);
        destroy(running);
        destroy(program);
    }
    destroy(compiler);
}

namespace
{
    struct wide_t
    {
        int64_t cells[600000];
        int32_t last;
    };
} // namespace

// AQ756: values of a few lines and of more bytes than a program holds whole, a fixed array's among them, each a field's
// default, its struct a constant that is read by an element, by a field and whole. With its declarations told as
// without, the program compiles, is as small, and gives the same; and a host has the defaults that no struct writes
// larger than that: one that only writes out its type's own is no default of its own.
void what_no_program_holds_whole_is_listed_small(test::context_t *context)
{
    static const char TEXT[] = "unit :: struct { x int = 7 }\n"
                               "holder :: struct { cells [1048577]unit = [1048577]unit{}, last int = 5 }\n"
                               "outer :: struct { inner holder = holder{ .last = 6 }, n int = 2 }\n"
                               "zeros :: struct { cells [1300000]int = [1300000]int{}, last int = 3 }\n"
                               "big :: struct { cells [65536]int }\n"
                               "listed :: struct { table []big = [big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}, big{}], n int = 4 }\n"
                               "HELD :: holder{}\nOUTER :: outer{}\nZEROS :: zeros{}\nLISTED :: listed{}\n"
                               "lent :: function(&h holder, &o outer, &z zeros, &l listed) int {\n    return h.last + o.n + z.last + l.n\n}\n"
                               "element :: function(n int) int {\n    return HELD.cells[n].x * 1000 + OUTER.inner.cells[n].x * 100 + ZEROS.cells[n] + LISTED.table[n].cells[n]\n}\n"
                               "field :: function(n int) int {\n    return HELD.last * 1000 + OUTER.inner.last * 100 + ZEROS.last * 10 + LISTED.table.length() + n\n}\n"
                               "whole :: function(n int) int {\n    h := HELD\n    o := OUTER\n    z := ZEROS\n    l := LISTED\n    return h.cells[n].x * 1000 + o.inner.last * 100 + z.last * 10 + l.n\n}\n"
                               "made :: function(n int) int {\n    h := holder{}\n    o := outer{}\n    return h.cells[n].x * 1000 + o.inner.cells[n].x * 100 + o.inner.last * 10 + o.n\n}\n";
    static const struct
    {
        const char *name;
        int32_t gives;
    } ASKED[] = {{"element", 7700}, {"field", 5653}, {"whole", 7634}, {"made", 7762}};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (uint32_t form = 0; form < 4; form++)
    {
        compile_options_t options = {};
        options.without_declarations = form % 2 == 1;
        options.unoptimized = form < 2;
        program_t *program = nullptr;
        const bool compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program) == compiled_t::compiled;
        if (!compiled)
        {
            const text_t said = diagnostics_text(compiler);
            const text_t broken = fault(compiler);
            printf("form %u: %.*s%.*s\n", form, static_cast<int>(said.length), said.data, static_cast<int>(broken.length), broken.data);
        }
        PYCO_SCRIPT_REQUIRE(context, compiled);
        const uint64_t size = bytecode::program(&program->verified)->size;
        PYCO_SCRIPT_CHECK(context, size < 32768);
        context_t *running = create_context({.allocator = context->allocator});
        for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(ASKED); which++)
        {
            int32_t gave = 0;
            const bool right = call(running, find_entry<int32_t(int32_t)>(program, ASKED[which].name), &gave, 3) == call_status_t::returned && gave == ASKED[which].gives;
            if (!right)
            {
                printf("form %u, `%s`: %d, and not %d; the program is %llu bytes\n", form, ASKED[which].name, gave, ASKED[which].gives, static_cast<unsigned long long>(size));
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
        destroy(running);
        static const char *const TYPES[] = {"main.holder", "main.zeros", "main.outer", "main.listed"};
        static const char *const SAID[] = {"", "", "`outer` has no default a host may have: one that `outer` gives a field is more than a program holds whole", "`listed` has no default a host may have: one that `listed` gives a field is more than a program holds whole"};
        for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(TYPES); which++)
        {
            const host_type_t type = type_spelled(TYPES[which]);
            const type_info_t info = type_info(program, type);
            uint8_t *memory = static_cast<uint8_t *>(core::allocate(context->allocator, info.size, MAXIMUM_ALIGNMENT));
            reason_t why = {};
            const bool begun = initialize(program, type, memory, info.size, &why);
            PYCO_SCRIPT_CHECK(context, begun == (which < 2) && info.has_default == begun && !info.zero_is_default && same_text({.data = why.text, .length = why.length}, SAID[which]));
            if (which < 2 && begun)
            {
                const uint32_t cells = which == 0 ? 1048577 : 1300000;
                int32_t held[2] = {}; // the last element, and `last` after it
                memcpy(held, memory + (cells - 1) * sizeof(int32_t), sizeof(held));
                PYCO_SCRIPT_CHECK(context, held[0] == (which == 0 ? 7 : 0) && held[1] == (which == 0 ? 5 : 3));
            }
            core::free(context->allocator, memory, info.size, MAXIMUM_ALIGNMENT);
        }
        destroy(program);
    }
    destroy(compiler);
}

// A host's own constant is held whole whatever its size, one that a script reads by its parts first among them.
void a_large_constant_of_a_hosts_is_read_by_its_parts(test::context_t *context)
{
    static wide_t wide;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(wide.cells); index++)
    {
        wide.cells[index] = int64_t{index} * 3 + 1;
    }
    wide.last = 9;
    host_t *host = create_host(context->allocator);
    module_t test_module = add_module(host, "test");
    PYCO_SCRIPT_CHECK(context, add_type<wide_t>(test_module, "wide", {field("cells", &wide_t::cells), field("last", &wide_t::last)}) && add_constant(test_module, "WIDE", wide));
    static const char TEXT[] = "import test\n\nread :: function(n int) int64 {\n    return test.WIDE.cells[n] + int64(test.WIDE.last)\n}\n";
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        compile_options_t options = {.host = host};
        options.without_declarations = form % 2 == 1;
        options.unoptimized = form < 2;
        program_t *program = nullptr;
        const bool compiled = compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program) == compiled_t::compiled;
        if (!compiled)
        {
            const text_t said = diagnostics_text(compiler);
            const text_t broken = fault(compiler);
            printf("form %u: %.*s%.*s\n", form, static_cast<int>(said.length), said.data, static_cast<int>(broken.length), broken.data);
        }
        PYCO_SCRIPT_REQUIRE(context, compiled);
        destroy(compiler);
        context_t *running = create_context({.allocator = context->allocator});
        int64_t gave = 0;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int64_t(int32_t)>(program, "read"), &gave, 599999) == call_status_t::returned && gave == int64_t{599999} * 3 + 1 + 9);
        destroy(running);
        destroy(program);
    }
    destroy(host);
}

void a_program_may_leave_its_declarations_out(test::context_t *context)
{
    host_t *host = _reading_host(context);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    const api_file_t files[] = {{"main.pyco", MAIN}, {"gfx.pyco", GFX}};
    const api_files_t given = {files, 2};
    uint32_t sizes[2] = {};
    for (uint32_t without = 0; without < 2; without++)
    {
        compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(&given), .host = host};
        options.without_declarations = without == 1;
        program_t *program = nullptr;
        PYCO_SCRIPT_CHECK(context, compile(compiler, options, &program) == compiled_t::compiled);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        sizes[without] = static_cast<uint32_t>(bytecode::program(&program->verified)->size);
        const host_type_t mover = type_spelled("main.mover");
        const type_info_t info = type_info(program, mover); // which its methods take
        const declaration_t first = declaration_at(program, 0);
        PYCO_SCRIPT_CHECK(context, info.kind == type_kind_t::structure && info.size == 40 && info.has_default && !info.zero_is_default && same_text(info.name, "mover"));
        PYCO_SCRIPT_CHECK(context, (declaration_count(program) == 0) == (without == 1) && (first.kind == declared_t::none) == (without == 1) && (declaration_of(program, mover).kind == declared_t::none) == (without == 1) && (value_of(program, first) == nullptr) == (without == 1) && has_annotation(program, first, "near") == (without == 0));
        context_t *running = create_context({.allocator = context->allocator});
        int32_t gave = 0;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "main"), &gave) == call_status_t::returned && gave == 15);
        destroy(running);
        destroy(program);
    }
    PYCO_SCRIPT_CHECK(context, sizes[1] < sizes[0]);
    // Nothing of an annotation's is left either: the same bytes as of the program that has none (AQ748).
    core::array_t<uint8_t> blocks[2] = {{.allocator = context->allocator}, {.allocator = context->allocator}};
    for (uint32_t plain = 0; plain < 2; plain++)
    {
        char text[256];
        snprintf(text, sizeof(text), "%s\nmover :: struct { %s x float }\n%s\nmover.hit :: function(n int) int {\n    return n + int(this.x)\n}\n", plain == 0 ? "@note(\"a\")" : "", plain == 0 ? "@near(1)" : "", plain == 0 ? "@on_hit" : "");
        compile_options_t options = {.host = host};
        options.without_declarations = true;
        options.without_debug_info = true;
        program_t *program = nullptr;
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of(text), options, &program) == compiled_t::compiled);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        const bytecode::program_t *block = bytecode::program(&program->verified);
        PYCO_SCRIPT_CHECK(context, core::resize(&blocks[plain], static_cast<uint32_t>(block->size)));
        memcpy(blocks[plain].data, block->block, block->size);
        destroy(program);
    }
    PYCO_SCRIPT_CHECK(context, blocks[0].count == blocks[1].count && memcmp(blocks[0].data, blocks[1].data, blocks[0].count) == 0);
    core::destroy(&blocks[0]);
    core::destroy(&blocks[1]);
    destroy(compiler);
    destroy(host);
}

namespace
{
    enum class gait_t : int32_t
    {
        walking = 3,
        running = 5,
    };
    struct stride_t
    {
        gait_t gait = gait_t::walking;
        int32_t steps;
        float length;
        float height;
    };
    struct journey_t
    {
        stride_t first;
        int32_t days;
    };
} // namespace

void a_program_is_the_same_over_what_it_does_not_name(test::context_t *context)
{
    // A host that offers more than the program names gives it the same block, here a struct that holds the one it uses
    // (AQ773: a literal of it was written from its default only over the host that had the other struct).
    static const char TEXT[] = "import test\n\nstarted :: function(steps int, length float) test.stride {\n    return test.stride { .steps = steps, .gait = test.gait.running, .length = length, .height = length * 2 }\n}\n\n"
                               "half :: function(steps int) test.stride {\n    return test.stride { .steps = steps }\n}\n";
    core::array_t<uint8_t> blocks[2] = {{.allocator = context->allocator}, {.allocator = context->allocator}};
    for (uint32_t more = 0; more < 2; more++)
    {
        host_t *host = create_host(context->allocator);
        module_t offered = add_module(host, "test");
        bool taken = add_enum<gait_t>(offered, "gait", {{"walking", gait_t::walking}, {"running", gait_t::running}}) &&
                     add_type<stride_t>(offered, "stride", {field("gait", &stride_t::gait), field("steps", &stride_t::steps), field("length", &stride_t::length), field("height", &stride_t::height)});
        taken = taken && (more == 0 || add_type<journey_t>(offered, "journey", {field("first", &journey_t::first), field("days", &journey_t::days)}));
        PYCO_SCRIPT_REQUIRE(context, taken && is_valid(host));
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        program_t *program = nullptr;
        if (compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, {.host = host}, &program) != compiled_t::compiled)
        {
            const text_t said = diagnostics_text(compiler);
            printf("%.*s\n", static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        const bytecode::program_t *block = bytecode::program(&program->verified);
        PYCO_SCRIPT_CHECK(context, core::resize(&blocks[more], static_cast<uint32_t>(block->size)));
        memcpy(blocks[more].data, block->block, block->size);
        context_t *running = create_context({.allocator = context->allocator});
        stride_t whole = {};
        stride_t part = {};
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<stride_t(int32_t, float)>(program, "started"), &whole, 7, 1.5f) == call_status_t::returned && whole.gait == gait_t::running && whole.steps == 7 && whole.length == 1.5f && whole.height == 3.0f);
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<stride_t(int32_t)>(program, "half"), &part, 4) == call_status_t::returned && part.gait == gait_t::walking && part.steps == 4 && part.length == 0.0f && part.height == 0.0f);
        destroy(running);
        destroy(program);
        destroy(compiler);
        destroy(host);
    }
    PYCO_SCRIPT_CHECK(context, blocks[0].count == blocks[1].count && memcmp(blocks[0].data, blocks[1].data, blocks[0].count) == 0);
    core::destroy(&blocks[0]);
    core::destroy(&blocks[1]);
}

namespace
{
    struct growing_t
    {
        compiler_t *compiler;
        core::string_builder_t text;
        uint32_t kind; // an enum's cases, or a struct's fields
    };
} // namespace

// A program of one declaration of `count` members, compiled with its declarations; and each member read.
static bool _lists_many(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    static const char *const OPENED[] = {"many :: enum {\n", "many :: struct {\n"};
    growing_t *growing = static_cast<growing_t *>(user_data);
    PYCO_SCRIPT_UNUSED(context);
    core::clear(&growing->text);
    _write(&growing->text, OPENED[growing->kind]);
    for (uint32_t index = 0; index < count; index++)
    {
        char member[40];
        snprintf(member, sizeof(member), "m%u%s,\n", index, growing->kind == 0 ? "" : " int8");
        _write(&growing->text, member);
    }
    _write(&growing->text, "}\nmain :: function() {\n}\n");
    program_t *program = nullptr;
    clock_t started = clock();
    const bool compiled = compile_text(growing->compiler, {.data = growing->text.bytes.data, .length = growing->text.bytes.count}, {}, &program) == compiled_t::compiled;
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    started = clock();
    const declaration_t many = declaration_at(program, 0);
    uint32_t read = 0;
    for (uint32_t index = 0; index < many.member_count; index++)
    {
        read += member_at(program, many, index).name.length > 1 ? 1 : 0;
    }
    seconds[1] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    destroy(program);
    return compiled && read == count;
}

void a_listing_grows_with_what_it_lists(test::context_t *context)
{
    // AQ739: each member found by a walk from its declaration's first cost the square of them.
    static const char *const PHASES[][2] = {{"an enum's cases compiled and listed", "an enum's cases read"}, {"a struct's fields compiled and listed", "a struct's fields read"}};
    growing_t growing = {.compiler = create_compiler({.allocator = context->allocator}), .text = {.bytes = {.allocator = context->allocator}}, .kind = 0};
    for (; growing.kind < 2; growing.kind++)
    {
        PYCO_SCRIPT_UNUSED(test::grows_linearly(context, PHASES[growing.kind], 2, _lists_many, &growing, 32000));
    }
    core::destroy(&growing.text);
    destroy(growing.compiler);
}

void questions_about_nothing_have_no_answer(test::context_t *context)
{
    const program_t *const none = nullptr;
    PYCO_SCRIPT_CHECK(context, declaration_count(none) == 0 && declaration_at(none, 0).kind == declared_t::none && declaration_of(none, {}).kind == declared_t::none && type_info(none, {}).kind == type_kind_t::none);
    PYCO_SCRIPT_CHECK(context, member_at(none, declaration_t{}, 0).kind == member_kind_t::none && member_at(none, member_t{}, 0).kind == member_kind_t::none && annotation_count(none, declaration_t{}) == 0 && annotation_count(none, member_t{}) == 0);
    PYCO_SCRIPT_CHECK(context, value_of(none, {}) == nullptr && declared_at(none, {}).line == 0 && annotation_at(none, declaration_t{}, 0).name.length == 0 && !has_annotation(none, member_t{}, "near"));
    reason_t why = {};
    PYCO_SCRIPT_CHECK(context, find(none, declaration_t{}, "function()", &why)._of == nullptr && why.length > 0);
    host_t *host = _reading_host(context);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = _compiled(context, compiler, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    declaration_t past = declaration_at(program, 0);
    past._index = declaration_count(program) + 1; // another program's, longer
    PYCO_SCRIPT_CHECK(context, member_at(program, past, 0).kind == member_kind_t::none && annotation_count(program, past) == 0 && value_of(program, past) == nullptr && declared_at(program, past).line == 0);
    PYCO_SCRIPT_CHECK(context, find(program, past, "function()", &why)._of == nullptr && strstr(why.text, "none of the program's") != nullptr && find(program, declaration_t{}, static_cast<const entry_row_t *>(nullptr), &why)._of == nullptr);
    const declaration_t first = declaration_at(program, 0);
    PYCO_SCRIPT_CHECK(context, annotation_at(program, first, 1).name.length == 0 && annotation_named(program, first, nullptr).name.length == 0 && find_annotation<int32_t>(program, first, "near") == nullptr); // another struct's size
    PYCO_SCRIPT_CHECK(context, declaration_at(program, UINT32_MAX).kind == declared_t::none && type_info(program, {._name = 1}).kind == type_kind_t::none);
    destroy(program);
    destroy(compiler);
    destroy(host);
}

// ---- the block's list, broken
// -----------------------------------------------------------------------------------------

namespace
{
    // One word of one row made another, and the rule that finds it: the row by its name, null for the first; the value
    // itself, or added to what stands there, or what the same word of the row `from` holds.
    struct breach_t
    {
        const char *what;
        bytecode::_section_t section;
        const char *row;
        uint32_t word;
        uint32_t value;
        bool added;
        const char *from;
        bytecode::rule_t rule;
    };
} // namespace

static uint32_t *_words_of(uint8_t *block, bytecode::_section_t section)
{
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(block);
    return reinterpret_cast<uint32_t *>(block + header->sections[static_cast<uint32_t>(section)].offset);
}

// The first row of a section of its name, a declaration's place's by its declaration's; or a declaration's own member,
// `kept/at`, or a member's own, `either/one/held`.
static uint32_t _row_named(const bytecode::program_t *program, bytecode::_section_t section, const char *name)
{
    const char *const within = name == nullptr ? nullptr : strchr(name, '/');
    if (within != nullptr)
    {
        char owner[32] = "";
        snprintf(owner, sizeof(owner), "%.*s", static_cast<int>(within - name), name);
        const bytecode::declaration_t row = bytecode::declaration(program, _row_named(program, bytecode::_section_t::declarations, owner));
        const char *const inner = strchr(within + 1, '/');
        const core::string_view_t outer = {.data = within + 1, .length = inner == nullptr ? static_cast<uint32_t>(strlen(within + 1)) : static_cast<uint32_t>(inner - within - 1)};
        for (uint32_t at = row.first_member; at < row.first_member + row.member_count; at++)
        {
            const bytecode::member_t held = bytecode::member(program, at);
            if (!core::equal(bytecode::declared_text(program, held.name), outer))
            {
                continue;
            }
            for (uint32_t own = held.first_member; inner != nullptr && own < held.first_member + held.member_count; own++)
            {
                if (core::equal(bytecode::declared_text(program, bytecode::member(program, own).name), core::text(inner + 1)))
                {
                    return own;
                }
            }
            return at;
        }
        return 0;
    }
    const uint32_t count = section == bytecode::_section_t::modules ? bytecode::declared_module_count(program) : section == bytecode::_section_t::members ? bytecode::member_count(program) : section == bytecode::_section_t::annotations ? bytecode::annotation_count(program) : bytecode::declaration_count(program);
    for (uint32_t row = 0; row < count && name != nullptr; row++)
    {
        const bytecode::text_place_t place = section == bytecode::_section_t::modules ? bytecode::declared_module(program, row).path : section == bytecode::_section_t::members ? bytecode::member(program, row).name : section == bytecode::_section_t::annotations ? bytecode::annotation(program, row).name : bytecode::declaration(program, row).name;
        if (place.length > 0 && core::equal(bytecode::declared_text(program, place), core::text(name)))
        {
            return row;
        }
    }
    return 0;
}

void a_listing_broken_is_refused(test::context_t *context)
{
    using section_t = bytecode::_section_t;
    using rule_t = bytecode::rule_t;
    constexpr uint32_t NONE = bytecode::NOT_LISTED;
    constexpr uint32_t PAST = 1u << 20;
    static const breach_t BREACHES[] = {
        {"a module with no path", section_t::modules, "gfx", 0, NONE, false, nullptr, rule_t::module_row},
        {"the first module's declarations past the first", section_t::modules, "main", 1, 1, true, nullptr, rule_t::module_row},
        {"a module's past the last", section_t::modules, "gfx", 1, PAST, false, nullptr, rule_t::module_row},
        {"a declaration with no name", section_t::declarations, "mover", 0, NONE, false, nullptr, rule_t::declaration_row},
        {"a kind past the last", section_t::declarations, "mover", 1, 7, false, nullptr, rule_t::declaration_row},
        {"a flag of no meaning", section_t::declarations, "mover", 1, 8u << 8, true, nullptr, rule_t::declaration_row},
        {"a struct said to be generic", section_t::declarations, "mover", 1, 2u << 8, true, nullptr, rule_t::declaration_row},
        {"a constant said to be generic", section_t::declarations, "LIMIT", 1, 2u << 8, true, nullptr, rule_t::declaration_row},
        {"a struct said to be an instance", section_t::declarations, "point", 1, 4u << 8, true, nullptr, rule_t::declaration_row},
        {"a form past the forms", section_t::declarations, "mover", 2, PAST, false, nullptr, rule_t::declaration_row},
        {"no form of a struct's", section_t::declarations, "mover", 2, NONE, false, nullptr, rule_t::declaration_row},
        {"a form of a function's", section_t::declarations, "main", 2, 0, false, nullptr, rule_t::declaration_row},
        {"another struct's form", section_t::declarations, "point", 2, 0, false, "mover", rule_t::declaration_row},
        {"an enum's form of a struct's", section_t::declarations, "level", 2, 0, false, "mover", rule_t::declaration_row},
        {"an interface's form of a struct's", section_t::declarations, "sized", 2, 0, false, "mover", rule_t::declaration_row},
        {"members past the next one's", section_t::declarations, "mover", 3, PAST, false, nullptr, rule_t::declaration_row},
        {"the first members past the first", section_t::declarations, "GRAVITY", 3, 1, false, nullptr, rule_t::declaration_row},
        {"a member of the next one's, a constant's", section_t::declarations, "mover", 3, 1, true, nullptr, rule_t::member_row},
        {"an origin of what is no instance", section_t::declarations, "mover", 4, 0, false, nullptr, rule_t::declaration_row},
        {"an instance with no origin", section_t::declarations, "box[int]", 4, NONE, false, nullptr, rule_t::declaration_row},
        {"an instance of what is no generic", section_t::declarations, "box[int]", 4, 1, true, nullptr, rule_t::declaration_row},
        {"another function called", section_t::declarations, "main", 4, 0, false, "mover.rest", rule_t::declaration_row},
        {"a generic called", section_t::declarations, "largest", 4, 0, false, "main", rule_t::declaration_row},
        {"a value past the arrays", section_t::declarations, "GRAVITY", 4, PAST, false, nullptr, rule_t::declaration_row},
        {"a value of another type", section_t::declarations, "GRAVITY", 4, 0, false, "NAME", rule_t::declaration_row},
        {"a value of what is no constant", section_t::declarations, "seconds", 4, 0, false, "GRAVITY", rule_t::declaration_row},
        {"a field with no name", section_t::members, "speed", 0, NONE, false, nullptr, rule_t::member_row},
        {"a member's kind past the last", section_t::members, "speed", 1, 7, false, nullptr, rule_t::member_row},
        {"a field said to be a case", section_t::members, "speed", 1, 1, false, nullptr, rule_t::member_row},
        {"a payload's field said to be a parameter", section_t::members, "radius", 1, 3, false, nullptr, rule_t::member_row},
        {"a field with a mode", section_t::members, "speed", 1, 1u << 8, true, nullptr, rule_t::member_row},
        {"a mode past the last", section_t::members, "step", 1, 3u << 8, true, nullptr, rule_t::member_row},
        {"a member's form past the forms", section_t::members, "speed", 2, PAST, false, nullptr, rule_t::member_row},
        {"another type's field", section_t::members, "speed", 2, 0, false, "at", rule_t::declaration_row},
        {"another type's payload", section_t::members, "radius", 2, 0, false, "at", rule_t::declaration_row},
        {"another type's parameter", section_t::members, "step", 2, 0, false, "at", rule_t::declaration_row},
        {"no type of a field's", section_t::members, "speed", 2, NONE, false, nullptr, rule_t::declaration_row},
        {"a type written past the texts", section_t::members, "speed", 3, PAST, false, nullptr, rule_t::member_row},
        {"another value of a case's", section_t::members, "low", 2, 1, true, nullptr, rule_t::declaration_row},
        {"a case's value past its integer", section_t::members, "low", 3, 1, false, nullptr, rule_t::declaration_row},
        {"a value of a generic's case", section_t::members, "either/one", 2, 1, false, nullptr, rule_t::declaration_row},
        {"a type of a generic's payload's", section_t::members, "either/other/n", 2, 0, false, nullptr, rule_t::declaration_row},
        {"another place of a case's with a payload", section_t::members, "circle", 2, 1, true, nullptr, rule_t::declaration_row},
        {"a field's own members", section_t::members, "speed", 4, 1, true, nullptr, rule_t::member_row},
        {"a payload a field short", section_t::members, "empty", 4, UINT32_MAX, true, nullptr, rule_t::declaration_row},
        {"a member's own past the next one's", section_t::members, "speed", 4, PAST, false, nullptr, rule_t::member_row},
        {"the members' own begun one late", section_t::members, nullptr, 4, 1, true, nullptr, rule_t::member_row},
        {"another field's name", section_t::members, "kept/at", 0, 0, false, "mover/speed", rule_t::declaration_row},
        {"a comment of nothing", section_t::documentation, nullptr, 0, PAST, false, nullptr, rule_t::documentation_row},
        {"two comments of one", section_t::documentation, nullptr, 0, 5, false, nullptr, rule_t::documentation_row},
        {"a comment with no text", section_t::documentation, nullptr, 1, NONE, false, nullptr, rule_t::documentation_row},
        {"an annotation of nothing", section_t::annotations, "near", 0, PAST, false, nullptr, rule_t::annotation_row},
        {"an annotation of one past the next one's", section_t::annotations, "near", 0, 60, false, nullptr, rule_t::annotation_row},
        {"an annotation with no name", section_t::annotations, "near", 1, NONE, false, nullptr, rule_t::annotation_row},
        {"an annotation's array past the last", section_t::annotations, "near", 2, PAST, false, nullptr, rule_t::annotation_row},
        {"another annotation's array", section_t::annotations, "near", 2, 0, false, "note", rule_t::annotation_row},
        {"an element that isn't the next", section_t::annotations, "near", 3, 1, true, nullptr, rule_t::annotation_row},
        {"an element of no array", section_t::annotations, "on_hit", 3, 0, false, nullptr, rule_t::annotation_row},
        {"no texts, said of some", section_t::declared_text, nullptr, 0, 0, false, nullptr, rule_t::declared_text},
        {"more texts than the section holds", section_t::declared_text, nullptr, 0, PAST, false, nullptr, rule_t::declared_text},
        {"an empty text", section_t::declared_text, nullptr, 1, 0, false, nullptr, rule_t::declared_text},
        {"a text past its bytes", section_t::declared_text, nullptr, 1, PAST, false, nullptr, rule_t::declared_text},
        {"a place in no file", section_t::declaration_places, "mover", 0, PAST, false, nullptr, rule_t::declaration_place},
        {"a place on no line", section_t::declaration_places, "mover", 1, 0, false, nullptr, rule_t::declaration_place},
        {"a place that starts past its end", section_t::declaration_places, "mover", 3, 1, false, nullptr, rule_t::declaration_place},
    };
    host_t *host = _reading_host(context);
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = _compiled(context, compiler, host, true);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const bytecode::program_t *whole = bytecode::program(&program->verified);
    uint8_t *block = static_cast<uint8_t *>(core::allocate(context->allocator, whole->size, bytecode::PLACE_ALIGNMENT));
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    const uint32_t count = PYCO_SCRIPT_COUNT_OF(BREACHES);
    for (uint32_t index = 0; index < count + 3; index++)
    {
        memcpy(block, whole->block, whole->size);
        const char *what = "as it was built";
        rule_t rule = rule_t::declared_text;
        uint32_t *texts = _words_of(block, section_t::declared_text);
        char *bytes = reinterpret_cast<char *>(texts + 1 + texts[0]);
        if (index < count)
        {
            const breach_t &breach = BREACHES[index];
            const uint32_t words = breach.section == section_t::modules ? bytecode::_MODULE_WORDS : breach.section == section_t::declarations ? bytecode::_DECLARATION_WORDS : breach.section == section_t::members ? bytecode::_MEMBER_WORDS : breach.section == section_t::documentation ? bytecode::_DOCUMENTATION_WORDS : breach.section == section_t::annotations ? bytecode::_ANNOTATION_WORDS : breach.section == section_t::declaration_places ? bytecode::_DECLARATION_PLACE_WORDS : 1;
            uint32_t *section = _words_of(block, breach.section);
            uint32_t *word = section + words * _row_named(whole, breach.section, breach.row) + breach.word;
            *word = breach.from != nullptr ? section[words * _row_named(whole, breach.section, breach.from) + breach.word] : breach.added ? *word + breach.value : breach.value;
            what = breach.what;
            rule = breach.rule;
        }
        else if (index == count)
        {
            bytes[0] = '\xFF';
            what = "a text that isn't UTF-8";
        }
        else if (index == count + 1)
        {
            // `x` and `y`, the fields of `gfx.point`, made one.
            const bytecode::text_place_t second = bytecode::member(whole, _row_named(whole, section_t::members, "y")).name;
            *(reinterpret_cast<char *>(texts) + second.first) = 'x';
            what = "a text there twice";
        }
        bytecode::program_t broken = {.allocator = context->allocator, .block = block, .size = whole->size};
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &broken, &rejection);
        const bool right = index == count + 2 ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == rule;
        if (!right)
        {
            const core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s\n", what, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    core::free(context->allocator, block, whole->size, bytecode::PLACE_ALIGNMENT);
    destroy(program);
    destroy(compiler);
    destroy(host);
}
