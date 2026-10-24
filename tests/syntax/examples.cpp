// tests/syntax/examples.cpp - every example of docs/language, read from PYCO_DOCS_DIRECTORY, for the cases that hold
// the lexer (run_tests.cpp) and the parser (parser_tests.cpp) to the examples' tags. cases.h declares what they share.

#include "cases.h"

#include <stdio.h>

using namespace pyco;

#if !defined(PYCO_DOCS_DIRECTORY)
#error "PYCO_DOCS_DIRECTORY must name docs/language (tests/CMakeLists.txt)"
#endif

static bool _read_file(const char *name, core::array_t<char> *bytes)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", PYCO_DOCS_DIRECTORY, name);
    FILE *file = fopen(path, "rb");
    if (!file)
    {
        return false;
    }
    char chunk[4096];
    bool read = true;
    while (read)
    {
        size_t got = fread(chunk, 1, sizeof(chunk), file);
        for (size_t index = 0; index < got && read; index++)
        {
            read = core::push(bytes, chunk[index]);
        }
        if (got < sizeof(chunk))
        {
            break;
        }
    }
    fclose(file);
    return read;
}

// A `pyco-bytes` block's text: `\xNN` is the byte NN and `\\` a backslash (docs/language README).
static void _decode_bytes(core::string_view_t text, core::array_t<char> *out)
{
    for (uint32_t at = 0; at < text.length;)
    {
        if (text.data[at] == '\\' && at + 1 < text.length && text.data[at + 1] == '\\')
        {
            core::push(out, '\\');
            at += 2;
            continue;
        }
        if (text.data[at] == '\\' && at + 3 < text.length && text.data[at + 1] == 'x')
        {
            char hex[3] = {text.data[at + 2], text.data[at + 3], 0};
            uint32_t value = 0;
            for (uint32_t index = 0; index < 2; index++)
            {
                char digit = hex[index];
                value = value * 16 + static_cast<uint32_t>(digit >= 'A' ? (digit & ~0x20) - 'A' + 10 : digit - '0');
            }
            core::push(out, static_cast<char>(value));
            at += 4;
            continue;
        }
        core::push(out, text.data[at]);
        at++;
    }
}

// The README and every file of docs/language its table links: the chapters, the grammar and the catalogue.
static bool _chapters(core::string_view_t readme, core::array_t<core::string_view_t> *chapters)
{
    bool listed = core::push(chapters, core::text("README.md"));
    for (uint32_t at = 0; at + 4 < readme.length && listed; at++)
    {
        if (readme.data[at] != ']' || readme.data[at + 1] != '(')
        {
            continue;
        }
        uint32_t end = at + 2;
        while (end < readme.length && readme.data[end] != ')' && readme.data[end] != '#')
        {
            end++;
        }
        core::string_view_t target = core::slice(readme, at + 2, end);
        bool local = core::ends_with(target, core::text(".md")) && target.length > 3;
        for (uint32_t index = 0; index < target.length; index++)
        {
            local = local && target.data[index] != '/';
        }
        bool seen = false;
        for (uint32_t index = 0; index < chapters->count; index++)
        {
            seen = seen || core::equal(chapters->data[index], target);
        }
        if (local && !seen)
        {
            listed = core::push(chapters, target);
        }
    }
    return listed;
}

// Each file of one example: the parts between `# file:` lines, each without its marker line.
static void _visit_files(test::context_t *context, const char *chapter, core::string_view_t whole, example_visit_t visit, void *state)
{
    for (uint32_t part_start = 0; part_start < whole.length || part_start == 0;)
    {
        uint32_t marker = 0;
        core::string_view_t rest = core::slice(whole, part_start, whole.length);
        uint32_t part_end = core::find(rest, core::text("\n# file: "), &marker) ? part_start + marker + 1 : whole.length;
        core::string_view_t part = core::slice(whole, part_start, part_end);
        if (core::starts_with(part, core::text("# file: ")))
        {
            uint32_t newline = 0;
            core::find(part, core::text("\n"), &newline);
            part = core::slice(part, newline + 1, part.length);
        }
        example_t example = {.chapter = chapter, .text = part};
        visit(context, &example, state);
        if (part_end >= whole.length)
        {
            break;
        }
        part_start = part_end;
    }
}

uint32_t for_each_example(test::context_t *context, example_visit_t visit, void *state)
{
    core::array_t<char> readme = {.allocator = context->allocator};
    core::array_t<core::string_view_t> chapters = {.allocator = context->allocator};
    uint32_t examples = 0;
    bool read = _read_file("README.md", &readme) && _chapters({.data = readme.data, .length = readme.count}, &chapters);
    char name[64];
    for (uint32_t chapter = 0; read && chapter < chapters.count; chapter++)
    {
        snprintf(name, sizeof(name), "%.*s", static_cast<int>(chapters.data[chapter].length), chapters.data[chapter].data);
        core::array_t<char> markdown = {.allocator = context->allocator};
        read = _read_file(name, &markdown);
        core::string_view_t whole = {.data = markdown.data, .length = markdown.count};
        // Each ```pyco and ```pyco-bytes block.
        for (uint32_t at = 0; read && at < whole.length;)
        {
            uint32_t found = 0;
            if (!core::find(core::slice(whole, at, whole.length), core::text("\n```pyco"), &found))
            {
                break;
            }
            uint32_t info = at + found + 4;
            uint32_t body = info;
            while (body < whole.length && whole.data[body] != '\n')
            {
                body++;
            }
            core::string_view_t kind = core::slice(whole, info, body);
            bool bytes = core::equal(kind, core::text("pyco-bytes"));
            bool plain = core::equal(kind, core::text("pyco"));
            body++;
            uint32_t close = 0;
            if (!core::find(core::slice(whole, body, whole.length), core::text("\n```"), &close))
            {
                break;
            }
            core::string_view_t block = core::slice(whole, body, body + close + 1);
            at = body + close + 4;
            if (!bytes && !plain)
            {
                continue;
            }
            examples++;
            core::array_t<char> decoded = {.allocator = context->allocator};
            if (bytes)
            {
                _decode_bytes(block, &decoded);
            }
            else
            {
                for (uint32_t index = 0; index < block.length; index++)
                {
                    core::push(&decoded, block.data[index]);
                }
            }
            _visit_files(context, name, {.data = decoded.data, .length = decoded.count}, visit, state);
            core::destroy(&decoded);
        }
        core::destroy(&markdown);
    }
    bool whole = read && chapters.count >= 26; // the README, chapters 01 to 23, the grammar and the catalogue
    core::destroy(&chapters);
    core::destroy(&readme);
    return whole ? examples : 0;
}

// The column of byte `offset` of `line`, from 1 in code points, a tab and each byte of invalid UTF-8 counting one, as
// source/ counts columns.
static uint32_t _column(core::string_view_t line, uint32_t offset)
{
    uint32_t column = 1;
    for (uint32_t at = 0; at < offset && at < line.length; column++)
    {
        uint32_t code_point = 0;
        uint32_t taken = core::decode_utf8(line.data + at, line.length - at, &code_point);
        at += taken ? taken : 1;
    }
    return column;
}

// The column a tag's place names on its line, whose source is `source` (README "Quoted text"): the `n`-th occurrence
// of its quoted text, `at column N`, or 0 when it names nothing there.
static uint32_t _tagged_column(core::string_view_t source, core::string_view_t place)
{
    if (core::starts_with(place, core::text(" at column ")))
    {
        uint32_t column = 0;
        for (uint32_t at = 11; at < place.length && place.data[at] >= '0' && place.data[at] <= '9'; at++)
        {
            column = column * 10 + static_cast<uint32_t>(place.data[at] - '0');
        }
        return column;
    }
    if (place.length < 6 || !core::starts_with(place, core::text(" at ")) || (place.data[4] != '"' && place.data[4] != '\''))
    {
        return 0;
    }
    char quote = place.data[4];
    uint32_t close = 5;
    while (close < place.length && place.data[close] != quote)
    {
        close++;
    }
    core::string_view_t quoted = core::slice(place, 5, close);
    uint32_t occurrence = 1;
    if (close + 3 < place.length && place.data[close + 1] == ' ' && place.data[close + 2] == '(')
    {
        occurrence = 0;
        for (uint32_t at = close + 3; at < place.length && place.data[at] >= '0' && place.data[at] <= '9'; at++)
        {
            occurrence = occurrence * 10 + static_cast<uint32_t>(place.data[at] - '0');
        }
    }
    for (uint32_t at = 0; quoted.length && at + quoted.length <= source.length; at++)
    {
        if (core::equal(core::slice(source, at, at + quoted.length), quoted) && --occurrence == 0)
        {
            return _column(source, at);
        }
    }
    return 0;
}

void example_tags(core::string_view_t text, bool (*counted)(diagnostics::code_t code), core::array_t<uint32_t> *tags)
{
    // `at end` is the end of the file: its last line, after its last character.
    uint32_t last_line = 1;
    uint32_t last_start = 0;
    for (uint32_t at = 0; at < text.length; at++)
    {
        if (text.data[at] == '\n')
        {
            last_line++;
            last_start = at + 1;
        }
    }
    uint32_t end_column = _column(core::slice(text, last_start, text.length), text.length - last_start);
    uint32_t line = 1;
    for (uint32_t at = 0; at < text.length;)
    {
        uint32_t end = at;
        while (end < text.length && text.data[end] != '\n')
        {
            end++;
        }
        core::string_view_t whole = core::slice(text, at, end);
        core::string_view_t rest = whole;
        uint32_t found = 0;
        while (core::find(rest, core::text("# expect error "), &found))
        {
            core::string_view_t source = core::slice(whole, 0, static_cast<uint32_t>(rest.data - whole.data) + found);
            rest = core::slice(rest, found + 15, rest.length);
            diagnostics::code_t code = diagnostics::code_t::none;
            if (rest.length >= 5 && diagnostics::code_from_text(core::slice(rest, 0, 5), &code) && counted(code))
            {
                core::string_view_t place = core::slice(rest, 5, rest.length);
                bool at_end = core::starts_with(place, core::text(" at end"));
                core::push(tags, at_end ? last_line : line);
                core::push(tags, at_end ? end_column : _tagged_column(source, place));
                core::push(tags, static_cast<uint32_t>(code));
            }
        }
        line++;
        at = end + 1;
    }
}

bool lexer_reports(diagnostics::code_t code)
{
    using code_t = diagnostics::code_t;
    uint32_t value = static_cast<uint32_t>(code);
    bool first_ones = value >= static_cast<uint32_t>(code_t::e0101) && value <= static_cast<uint32_t>(code_t::e0118) && code != code_t::e0106;
    return first_ones || code == code_t::e0120 || code == code_t::e9901 || code == code_t::e9906;
}

bool parser_reports(diagnostics::code_t code)
{
    using code_t = diagnostics::code_t;
    switch (code)
    {
    case code_t::e0106:
    case code_t::e0119:
    case code_t::e0121:
    case code_t::e0122:
    case code_t::e0123:
    case code_t::e0124:
    case code_t::e0125:
    case code_t::e0311:
    case code_t::e0312:
    case code_t::e0313:
    case code_t::e0314:
    case code_t::e0410:
    case code_t::e0411:
    case code_t::e0412:
    case code_t::e0414:
    case code_t::e0415:
    case code_t::e0417:
    case code_t::e0513:
    case code_t::e0516:
    case code_t::e0517:
    case code_t::e0518:
    case code_t::e0519:
    case code_t::e0520:
    case code_t::e0523:
    case code_t::e0612:
    case code_t::e0707:
    case code_t::e1701:
    case code_t::e1707:
    case code_t::e1710:
    case code_t::e1714:
    case code_t::e1903:
    case code_t::e1904:
    case code_t::e1910:
    case code_t::e9907:
        return true;
    default:
        return false;
    }
}
