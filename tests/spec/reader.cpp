// spec/reader.cpp - docs/language read into spec.h's model (plans/003 03 R1, R6): the README's chapter table and the
// order it gives the files, each file's fences and headings, each example's files and tags, and diagnostics.md's
// rows. What the text gets wrong is a problem at its line, never a silent skip, since the runner can't compare what it
// could not read.

#include "spec.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace spec
    {
        bool read_file(const char *path, core::array_t<char> *bytes)
        {
            FILE *file = test::open_input(path, "rb");
            bool read = file != nullptr;
            char chunk[4096];
            for (size_t got = sizeof(chunk); read && got == sizeof(chunk);)
            {
                got = fread(chunk, 1, sizeof(chunk), file);
                for (size_t index = 0; index < got && read; index++)
                {
                    read = core::push(bytes, chunk[index]);
                }
            }
            if (file)
            {
                read = read && !ferror(file);
                fclose(file);
            }
            return read;
        }

        bool keep(core::arena_t *arena, core::string_view_t text, core::string_view_t *kept)
        {
            *kept = {};
            if (text.length == 0)
            {
                return true;
            }
            char *bytes = static_cast<char *>(core::allocate(arena, text.length, 1));
            if (!bytes)
            {
                return false;
            }
            memcpy(bytes, text.data, text.length);
            *kept = {.data = bytes, .length = text.length};
            return true;
        }

        bool add_problem(core::array_t<problem_t> *problems, core::arena_t *arena, core::string_view_t path, uint32_t line, uint32_t example, core::string_view_t message)
        {
            problem_t problem = {.path = path, .line = line, .example = example, .message = {}};
            return keep(arena, message, &problem.message) && core::push(problems, problem);
        }

        // ---- text -------------------------------------------------------------------------------------------------

        // The line of `text` that starts at `start`, without its line feed.
        static core::string_view_t _line_at(core::string_view_t text, uint32_t start)
        {
            uint32_t end = start;
            while (end < text.length && text.data[end] != '\n')
            {
                end++;
            }
            return core::slice(text, start, end);
        }

        static bool _is_space(char byte)
        {
            return byte == ' ' || byte == '\t' || byte == '\r';
        }

        static core::string_view_t _trimmed(core::string_view_t text)
        {
            uint32_t start = 0;
            uint32_t end = text.length;
            while (start < end && _is_space(text.data[start]))
            {
                start++;
            }
            while (end > start && _is_space(text.data[end - 1]))
            {
                end--;
            }
            return core::slice(text, start, end);
        }

        static bool _is_digit(char byte)
        {
            return byte >= '0' && byte <= '9';
        }

        static bool _is(core::string_view_t text, const char *expected)
        {
            return core::equal(text, core::text(expected));
        }

        // A number of at most nine digits, so it can't overflow; false for anything else.
        static bool _number(core::string_view_t text, uint32_t *number)
        {
            *number = 0;
            bool digits = text.length > 0 && text.length <= 9;
            for (uint32_t index = 0; index < text.length && digits; index++)
            {
                digits = _is_digit(text.data[index]);
                *number = *number * 10 + static_cast<uint32_t>(text.data[index] - '0');
            }
            return digits;
        }

        // The anchor GitHub makes of a heading (README "Reading this specification" links them): its title in lower
        // case, with letters, digits, `_` and `-` kept, each space made `-`, and other ASCII dropped. A byte beyond
        // ASCII is kept, as GitHub keeps letters beyond ASCII; no heading has one yet.
        static bool _append_anchor(core::string_builder_t *out, core::string_view_t heading)
        {
            uint32_t start = 0;
            while (start < heading.length && heading.data[start] == '#')
            {
                start++;
            }
            core::string_view_t title = _trimmed(core::slice(heading, start, heading.length));
            bool built = true;
            for (uint32_t index = 0; index < title.length && built; index++)
            {
                char byte = title.data[index];
                if (byte >= 'A' && byte <= 'Z')
                {
                    built = core::append_byte(out, static_cast<char>(byte - 'A' + 'a'));
                }
                else if ((byte >= 'a' && byte <= 'z') || _is_digit(byte) || byte == '_' || byte == '-' || static_cast<uint8_t>(byte) >= 0x80)
                {
                    built = core::append_byte(out, byte);
                }
                else if (byte == ' ')
                {
                    built = core::append_byte(out, '-');
                }
            }
            return built;
        }

        // A problem whose message is `first`, `second` and `third` in turn.
        static bool _problem(specification_t *specification, core::string_view_t path, uint32_t line, uint32_t example, core::string_view_t first, core::string_view_t second = {}, core::string_view_t third = {})
        {
            core::string_builder_t message = {.bytes = {.allocator = specification->allocator}};
            bool kept = core::append(&message, first) && core::append(&message, second) && core::append(&message, third) &&
                        add_problem(&specification->problems, &specification->_text, path, line, example, core::view(&message));
            core::destroy(&message);
            return kept;
        }

        // ---- the chapter table -----------------------------------------------------------------------------------

        struct _table_entry_t
        {
            core::string_view_t name;
            uint32_t line;
        };

        // The files the README's chapter table lists, in its order: each row of the table under `## Chapters` links
        // one, `[title](file.md)`, in its second cell.
        static bool _chapter_table(core::string_view_t readme, core::array_t<_table_entry_t> *table)
        {
            bool in_fence = false;
            bool in_chapters = false;
            bool listed = true;
            uint32_t line_number = 1;
            for (uint32_t start = 0; start < readme.length && listed; line_number++)
            {
                core::string_view_t line = _line_at(readme, start);
                start += line.length + 1;
                if (core::starts_with(line, core::text("```")))
                {
                    in_fence = !in_fence;
                    continue;
                }
                if (in_fence)
                {
                    continue;
                }
                if (core::starts_with(line, core::text("#")))
                {
                    in_chapters = _is(_trimmed(line), "## Chapters");
                    continue;
                }
                uint32_t link = 0;
                if (!in_chapters || !core::starts_with(line, core::text("|")) || !core::find(line, core::text("]("), &link))
                {
                    continue;
                }
                uint32_t end = link + 2;
                while (end < line.length && line.data[end] != ')')
                {
                    end++;
                }
                core::string_view_t target = core::slice(line, link + 2, end);
                uint32_t unused = 0;
                bool local = target.length > 3 && core::ends_with(target, core::text(".md")) && !core::find(target, core::text("/"), &unused) && !core::find(target, core::text("#"), &unused);
                if (local)
                {
                    listed = core::push(table, _table_entry_t{.name = target, .line = line_number});
                }
            }
            return listed;
        }

        // ---- examples -------------------------------------------------------------------------------------------

        // A hexadecimal digit's value, in either case; 16 for any other byte.
        static uint32_t _nibble(char byte)
        {
            if (_is_digit(byte))
            {
                return static_cast<uint32_t>(byte - '0');
            }
            if (byte >= 'a' && byte <= 'f')
            {
                return static_cast<uint32_t>(byte - 'a' + 10);
            }
            if (byte >= 'A' && byte <= 'F')
            {
                return static_cast<uint32_t>(byte - 'A' + 10);
            }
            return 16;
        }

        // A `pyco-bytes` block's text (README "Bytes a file cannot hold"): `\xNN` is the byte NN and `\\` a backslash;
        // any other backslash is a problem, and is kept as it is. Records where each line of the body starts in the
        // decoded text, since `\x0A` and a lone `\x0D` make the two count lines differently.
        static bool _decode(specification_t *specification, uint32_t example, core::string_view_t body, core::string_view_t *decoded)
        {
            const example_t &shown = specification->examples.data[example];
            const fence_t &fence = specification->fences.data[shown.fence];
            core::string_view_t path = specification->documents.data[fence.document].path;
            char *bytes = body.length ? static_cast<char *>(core::allocate(&specification->_text, body.length, 1)) : nullptr;
            if (body.length && !bytes)
            {
                return false;
            }
            uint32_t length = 0;
            uint32_t raw_line = fence.line + 1;
            bool kept = body.length == 0 || core::push(&specification->line_starts, 0u);
            for (uint32_t at = 0; at < body.length && kept;)
            {
                char byte = body.data[at];
                if (byte == '\\' && at + 1 < body.length && body.data[at + 1] == '\\')
                {
                    bytes[length++] = '\\';
                    at += 2;
                    continue;
                }
                if (byte == '\\' && at + 3 < body.length && body.data[at + 1] == 'x')
                {
                    uint32_t high = _nibble(body.data[at + 2]);
                    uint32_t low = _nibble(body.data[at + 3]);
                    if (high < 16 && low < 16)
                    {
                        bytes[length++] = static_cast<char>(high * 16 + low);
                        at += 4;
                        continue;
                    }
                }
                if (byte == '\\')
                {
                    kept = _problem(specification, path, raw_line, example + 1, core::text("a backslash that is neither `\\\\` nor `\\xNN`"));
                }
                bytes[length++] = byte;
                at++;
                if (byte == '\n')
                {
                    raw_line++;
                    kept = kept && (at == body.length || core::push(&specification->line_starts, length));
                }
            }
            *decoded = {.data = bytes, .length = length};
            return kept;
        }

        // A path a marker may name: snake_case names joined by `/`, ending `.pyco` (README, 17's standard resolver).
        static bool _is_marker_path(core::string_view_t path)
        {
            if (!core::ends_with(path, core::text(".pyco")))
            {
                return false;
            }
            core::string_view_t names = core::slice(path, 0, path.length - 5);
            bool starts_name = true;
            bool valid = names.length > 0;
            for (uint32_t index = 0; index < names.length && valid; index++)
            {
                char byte = names.data[index];
                if (byte == '/')
                {
                    valid = !starts_name;
                    starts_name = true;
                    continue;
                }
                bool letter = (byte >= 'a' && byte <= 'z') || byte == '_';
                valid = letter || (!starts_name && _is_digit(byte));
                starts_name = false;
            }
            return valid && !starts_name;
        }

        // The `occurrence`-th place `needle` starts in `text`, overlapping ones counted, or false; `*count` is how many
        // there are.
        static bool _occurrence(core::string_view_t text, core::string_view_t needle, uint32_t occurrence, uint32_t *offset, uint32_t *count)
        {
            *count = 0;
            bool found = false;
            for (uint32_t at = 0; at + needle.length <= text.length; at++)
            {
                if (core::equal(core::slice(text, at, at + needle.length), needle))
                {
                    (*count)++;
                    if (*count == occurrence)
                    {
                        *offset = at;
                        found = true;
                    }
                }
            }
            return found;
        }

        // A diagnostic tag's place (README "Quoted text", `at column N`, `at end`), resolved to its range in the file:
        // False, with `problem` the text of what is malformed, or empty when a part of that text was refused, which the
        // caller reads as a refusal.
        static bool _malformed(core::string_builder_t *problem, bool written)
        {
            if (!written)
            {
                core::clear(problem);
            }
            return false;
        }

        // `source` is the tag's line before the tag, starting at `line_start`. False, with `problem` set, when it names
        // nothing there.
        static bool _place(core::string_view_t place, core::string_view_t source, uint32_t line_start, uint32_t file_length, tag_t *tag, core::string_builder_t *problem)
        {
            if (_is(place, "end"))
            {
                tag->start = file_length;
                tag->end = file_length;
                return true;
            }
            uint32_t column = 0;
            if (core::starts_with(place, core::text("column ")) && _number(core::slice(place, 7, place.length), &column) && column > 0)
            {
                uint32_t at = 0;
                uint32_t characters = 0;
                uint32_t width = 0;
                while (at < source.length)
                {
                    uint32_t code_point = 0;
                    uint32_t taken = core::decode_utf8(source.data + at, source.length - at, &code_point);
                    width = taken ? taken : 1; // a byte of invalid UTF-8 is one column, as source/ counts them
                    characters++;
                    if (characters == column)
                    {
                        tag->start = line_start + at;
                        tag->end = tag->start + width;
                        return true;
                    }
                    at += width;
                }
                return _malformed(problem, core::append(problem, core::text("column ")) && core::append_unsigned(problem, column) && core::append(problem, core::text(" is past the line's source, which has ")) && core::append_unsigned(problem, characters) && core::append(problem, core::text(" characters")));
            }
            char quote = place.length ? place.data[0] : 0;
            core::string_view_t quoted = place;
            uint32_t occurrence = 1;
            uint32_t open = 0;
            for (uint32_t at = 0; at + 1 < place.length; at++)
            {
                open = place.data[at] == ' ' && place.data[at + 1] == '(' ? at : open;
            }
            if (core::ends_with(place, core::text(")")) && open > 0 && place.data[open - 1] == quote && _number(core::slice(place, open + 2, place.length - 1), &occurrence))
            {
                quoted = core::slice(place, 0, open);
            }
            if ((quote != '"' && quote != '\'') || quoted.length < 3 || quoted.data[quoted.length - 1] != quote || occurrence == 0)
            {
                return _malformed(problem, core::append(problem, core::text("malformed place: `at ")) && core::append(problem, place) && core::append(problem, core::text("`")));
            }
            core::string_view_t needle = core::slice(quoted, 1, quoted.length - 1);
            uint32_t offset = 0;
            uint32_t count = 0;
            if (!_occurrence(source, needle, occurrence, &offset, &count))
            {
                return _malformed(problem, core::append(problem, core::text("`")) && core::append(problem, needle) && core::append(problem, core::text("` occurs ")) && core::append_unsigned(problem, count) && core::append(problem, core::text(" times in the line's source, and the tag names occurrence ")) && core::append_unsigned(problem, occurrence));
            }
            tag->start = line_start + offset;
            tag->end = tag->start + needle.length;
            return true;
        }

        // A trap's name: snake_case, and a host trap's module before a dot (`test.refused`).
        static bool _is_trap_name(core::string_view_t name)
        {
            bool valid = name.length > 0;
            uint32_t dots = 0;
            for (uint32_t index = 0; index < name.length && valid; index++)
            {
                char byte = name.data[index];
                bool dot = byte == '.' && index > 0 && index + 1 < name.length && dots++ == 0;
                valid = dot || (byte >= 'a' && byte <= 'z') || byte == '_';
            }
            return valid;
        }

        // The tag `rest` of a line, what follows its `# expect`, read into `tag`; false, with `problem` set, when it is
        // malformed or names nothing.
        static bool _tag(core::string_view_t rest, core::string_view_t source, uint32_t line_start, uint32_t file_length, tag_t *tag, core::string_builder_t *problem)
        {
            if (core::starts_with(rest, core::text(": ")) && rest.length > 2)
            {
                tag->kind = tag_kind_t::value;
                tag->text = core::slice(rest, 2, rest.length);
                return true;
            }
            if (core::starts_with(rest, core::text(" trap ")))
            {
                // The trap's name, then its message when it has one: `: "..."` (005/05 R28).
                core::string_view_t named = core::slice(rest, 6, rest.length);
                uint32_t colon = 0;
                core::string_view_t message = {};
                if (core::find(named, core::text(": \""), &colon) && named.data[named.length - 1] == '"' && named.length >= colon + 4)
                {
                    message = core::slice(named, colon + 2, named.length);
                    named = core::slice(named, 0, colon);
                }
                if (_is_trap_name(named))
                {
                    tag->kind = tag_kind_t::trap;
                    tag->text = named;
                    tag->message = message;
                    return true;
                }
            }
            if (core::starts_with(rest, core::text(" emitted: ")) && rest.length > 10)
            {
                tag->kind = tag_kind_t::emitted;
                tag->text = core::slice(rest, 10, rest.length);
                return true;
            }
            if (core::starts_with(rest, core::text(" log: \"")) && rest.length >= 8 && rest.data[rest.length - 1] == '"')
            {
                tag->kind = tag_kind_t::log;
                tag->text = core::slice(rest, 6, rest.length);
                return true;
            }
            bool error = core::starts_with(rest, core::text(" error "));
            bool warning = core::starts_with(rest, core::text(" warning "));
            uint32_t kind_length = error ? 7 : 0;    // " error "
            kind_length = warning ? 9 : kind_length; // " warning "
            core::string_view_t after = core::slice(rest, kind_length, rest.length);
            if ((!error && !warning) || after.length < 10 || !core::starts_with(core::slice(after, 5, after.length), core::text(" at ")))
            {
                return _malformed(problem, core::append(problem, core::text("malformed tag: `# expect")) && core::append(problem, rest) && core::append(problem, core::text("`")));
            }
            core::string_view_t code = core::slice(after, 0, 5);
            if (!diagnostics::code_from_text(code, &tag->code))
            {
                return _malformed(problem, core::append(problem, core::text("`")) && core::append(problem, code) && core::append(problem, core::text("` is no code of the compiler's table (diagnostics.md)")));
            }
            if (error != (diagnostics::code_severity(tag->code) == diagnostics::severity_t::error))
            {
                return _malformed(problem, core::append(problem, core::text(error ? "an `error` tag with the warning code `" : "a `warning` tag with the error code `")) && core::append(problem, code) && core::append(problem, core::text("`")));
            }
            tag->kind = error ? tag_kind_t::error : tag_kind_t::warning;
            return _place(core::slice(after, 9, after.length), source, line_start, file_length, tag, problem);
        }

        // Each tag of one file of an example: the text from `# expect` to the end of its line, wherever it stands on
        // the line (README "Finding tags"). Lines end at line feeds, as the README's lines do: a lone carriage return,
        // which the compiler reads as a line ending (E0103), is part of its line here.
        static bool _read_tags(specification_t *specification, uint32_t file)
        {
            const example_file_t shown = specification->files.data[file];
            const example_t &example = specification->examples.data[shown.example];
            core::string_view_t path = specification->documents.data[specification->fences.data[example.fence].document].path;
            bool kept = true;
            for (uint32_t start = 0; start < shown.text.length && kept;)
            {
                core::string_view_t line = _line_at(shown.text, start);
                uint32_t found = 0;
                if (core::find(line, core::text("# expect"), &found))
                {
                    tag_t tag = {.file = file, .at = start + found};
                    core::string_builder_t problem = {.bytes = {.allocator = specification->allocator}};
                    if (_tag(core::slice(line, found + 8, line.length), core::slice(line, 0, found), start, shown.text.length, &tag, &problem))
                    {
                        kept = core::push(&specification->tags, tag);
                        specification->examples.data[shown.example].tag_count++;
                    }
                    else
                    {
                        // An empty problem is one whose text was refused (`_malformed`).
                        kept = problem.bytes.count > 0 && add_problem(&specification->problems, &specification->_text, path, markdown_line(specification, shown.example, shown.offset + start), shown.example + 1, core::view(&problem));
                    }
                    core::destroy(&problem);
                }
                start += line.length + 1;
            }
            return kept;
        }

        static bool _add_file(specification_t *specification, uint32_t example, core::string_view_t path, uint32_t start, uint32_t end)
        {
            example_t &shown = specification->examples.data[example];
            example_file_t file = {.example = example, .path = path, .text = core::slice(shown.text, start, end), .offset = start};
            shown.file_count++;
            return core::push(&specification->files, file) && _read_tags(specification, specification->files.count - 1);
        }

        // An example's files (README "Programs of several files") and each one's tags.
        static bool _read_files(specification_t *specification, uint32_t example)
        {
            core::string_view_t text = specification->examples.data[example].text;
            core::string_view_t document = specification->documents.data[specification->fences.data[specification->examples.data[example].fence].document].path;
            core::string_view_t path = core::text("main.pyco");
            uint32_t file_start = 0;
            bool kept = true;
            for (uint32_t start = 0; start < text.length && kept;)
            {
                core::string_view_t line = _line_at(text, start);
                uint32_t next = start + line.length + 1 < text.length ? start + line.length + 1 : text.length;
                if (core::starts_with(line, core::text("# file:")))
                {
                    kept = _add_file(specification, example, path, file_start, start);
                    uint32_t line_number = markdown_line(specification, example, start);
                    bool well_formed = core::starts_with(line, core::text("# file: ")) && _is_marker_path(core::slice(line, 8, line.length));
                    path = _trimmed(core::slice(line, 7, line.length));
                    if (kept && !well_formed)
                    {
                        kept = _problem(specification, document, line_number, example + 1, core::text("malformed file marker: `"), line, core::text("`"));
                    }
                    const example_t &shown = specification->examples.data[example];
                    bool twice = _is(path, "main.pyco");
                    for (uint32_t index = 0; index < shown.file_count && !twice; index++)
                    {
                        twice = core::equal(specification->files.data[shown.first_file + index].path, path);
                    }
                    if (kept && twice)
                    {
                        kept = _problem(specification, document, line_number, example + 1, core::text("the file `"), path, core::text("` is in the example twice"));
                    }
                    file_start = next;
                }
                start = next;
            }
            return kept && _add_file(specification, example, path, file_start, text.length);
        }

        static bool _read_example(specification_t *specification, uint32_t fence, core::string_view_t anchor)
        {
            core::string_view_t body = specification->fences.data[fence].body;
            example_t example = {
                .fence = fence,
                .bytes = _is(specification->fences.data[fence].info, "pyco-bytes"),
                .anchor = anchor,
                .text = body,
                .hash = manifest_hash(body),
                .first_file = specification->files.count,
                .file_count = 0,
                .first_tag = specification->tags.count,
                .tag_count = 0,
                .first_line_start = specification->line_starts.count,
                .line_start_count = 0,
            };
            uint32_t index = specification->examples.count;
            bool kept = core::push(&specification->examples, example);
            if (kept && example.bytes)
            {
                kept = _decode(specification, index, body, &specification->examples.data[index].text);
            }
            for (uint32_t at = 0; kept && !example.bytes && at < body.length; at++)
            {
                if (at == 0 || body.data[at - 1] == '\n')
                {
                    kept = core::push(&specification->line_starts, at);
                }
            }
            specification->examples.data[index].line_start_count = specification->line_starts.count - example.first_line_start;
            return kept && _read_files(specification, index);
        }

        // ---- documents ------------------------------------------------------------------------------------------

        // A catalogue row's code: `| E0201 |` at the start of a line.
        static bool _catalogue_code(core::string_view_t line)
        {
            bool row = line.length >= 9 && line.data[0] == '|' && line.data[1] == ' ' && (line.data[2] == 'E' || line.data[2] == 'W') && line.data[7] == ' ' && line.data[8] == '|';
            for (uint32_t index = 3; index < 7 && row; index++)
            {
                row = _is_digit(line.data[index]);
            }
            return row;
        }

        // A catalogue code's row whose meaning ends in the words that say no example can show it (E9904, E9905).
        static bool _shown_by_library_tests(core::string_view_t line)
        {
            uint32_t end = 0;
            core::string_view_t rest = core::slice(line, 10, line.length);
            return line.length > 10 && core::find(rest, core::text(" |"), &end) && core::ends_with(core::slice(rest, 0, end), core::text("Shown by the library's tests, not by an example"));
        }

        // A trap's row: `| `name` |` at the start of a line, the name in snake_case.
        static bool _catalogue_trap(core::string_view_t line, core::string_view_t *name)
        {
            uint32_t end = 3;
            while (end < line.length && ((line.data[end] >= 'a' && line.data[end] <= 'z') || line.data[end] == '_'))
            {
                end++;
            }
            *name = core::slice(line, 3 < line.length ? 3 : line.length, end < line.length ? end : line.length);
            return core::starts_with(line, core::text("| `")) && end > 3 && core::starts_with(core::slice(line, end, line.length), core::text("` |"));
        }

        // The files of docs/language end their lines with a line feed alone (AG4): a carriage return in one makes every
        // tag on its line malformed and changes every hash, so it is one problem, at its file's first, that says why.
        static bool _line_feeds_alone(specification_t *specification, const document_t &document)
        {
            uint32_t line = 1;
            for (uint32_t at = 0; at < document.text.length; at++)
            {
                if (document.text.data[at] == '\r')
                {
                    return _problem(specification, document.path, line, 0, core::text("a carriage return: the files of docs/language end their lines with a line feed alone, and a `pyco-bytes` block writes the byte as `\\x0D`"));
                }
                line += document.text.data[at] == '\n';
            }
            return true;
        }

        // One document, line by line: its fences, its headings and, in diagnostics.md, the catalogue's rows. A line
        // starting with three backquotes opens a fence, whose info string is the rest of the line, and a line of just
        // three backquotes closes it.
        static bool _read_document(specification_t *specification, uint32_t document)
        {
            const document_t shown = specification->documents.data[document];
            bool catalogue = _is(shown.name, "diagnostics.md");
            core::string_view_t trap = {};
            bool in_traps = false; // under the catalogue's `## Traps` heading, until the next heading (AH3)
            bool in_fence = false;
            uint32_t fence_line = 0;
            uint32_t body_start = 0;
            core::string_view_t info = {};
            core::string_view_t anchor = {};
            bool kept = _line_feeds_alone(specification, shown);
            uint32_t line_number = 1;
            for (uint32_t start = 0; start < shown.text.length && kept; line_number++)
            {
                core::string_view_t line = _line_at(shown.text, start);
                uint32_t next = start + line.length + 1 < shown.text.length ? start + line.length + 1 : shown.text.length;
                if (!in_fence && core::starts_with(line, core::text("```")))
                {
                    in_fence = true;
                    fence_line = line_number;
                    body_start = next;
                    info = _trimmed(core::slice(line, 3, line.length));
                }
                else if (in_fence && _is(_trimmed(line), "```"))
                {
                    fence_t fence = {.document = document, .line = fence_line, .info = info, .body = core::slice(shown.text, body_start, start)};
                    kept = core::push(&specification->fences, fence);
                    if (kept && (_is(info, "pyco") || _is(info, "pyco-bytes")))
                    {
                        kept = _read_example(specification, specification->fences.count - 1, anchor);
                    }
                    in_fence = false;
                }
                else if (!in_fence && core::starts_with(line, core::text("#")))
                {
                    in_traps = catalogue && _is(_trimmed(line), "## Traps");
                    core::string_builder_t built = {.bytes = {.allocator = specification->allocator}};
                    kept = _append_anchor(&built, line) && keep(&specification->_text, core::view(&built), &anchor) &&
                           core::push(&specification->headings, heading_t{.document = document, .line = line_number, .anchor = anchor});
                    core::destroy(&built);
                }
                else if (!in_fence && catalogue && _catalogue_code(line))
                {
                    catalogue_row_t row = {
                        .line = line_number,
                        .code = core::slice(line, 2, 7),
                        .retired = core::starts_with(core::slice(line, 8, line.length), core::text("| Retired")),
                        .shown_by_library_tests = _shown_by_library_tests(line),
                    };
                    kept = core::push(&specification->catalogue, row);
                }
                else if (!in_fence && in_traps && _catalogue_trap(line, &trap))
                {
                    kept = core::push(&specification->traps, catalogue_trap_t{.line = line_number, .name = trap});
                }
                start = next;
            }
            if (kept && in_fence)
            {
                kept = _problem(specification, shown.path, fence_line, 0, core::text("a fence that never closes"));
            }
            return kept;
        }

        static void _begin(specification_t *specification)
        {
            const allocator_t *allocator = specification->allocator;
            specification->documents = {.allocator = allocator};
            specification->fences = {.allocator = allocator};
            specification->examples = {.allocator = allocator};
            specification->files = {.allocator = allocator};
            specification->tags = {.allocator = allocator};
            specification->line_starts = {.allocator = allocator};
            specification->headings = {.allocator = allocator};
            specification->catalogue = {.allocator = allocator};
            specification->traps = {.allocator = allocator};
            specification->problems = {.allocator = allocator};
            specification->_text = {.parent = allocator};
        }

        // Adds the document `source`, kept with its path, and reads it.
        static bool _add_document(specification_t *specification, const document_source_t &source, bool listed)
        {
            document_t document = {.listed = listed};
            core::string_builder_t path = {.bytes = {.allocator = specification->allocator}};
            bool kept = core::append(&path, core::text("docs/language/")) && core::append(&path, source.name) && keep(&specification->_text, core::view(&path), &document.path) &&
                        keep(&specification->_text, source.name, &document.name) && keep(&specification->_text, source.text, &document.text) && core::push(&specification->documents, document);
            core::destroy(&path);
            return kept && _read_document(specification, specification->documents.count - 1);
        }

        static bool _name_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const document_source_t *sources = static_cast<const document_source_t *>(user_data);
            return core::compare(sources[first].name, sources[second].name) < 0;
        }

        bool read(specification_t *specification, core::view_t<const document_source_t> sources)
        {
            _begin(specification);
            uint32_t readme = sources.count;
            for (uint32_t index = 0; index < sources.count; index++)
            {
                readme = _is(sources.data[index].name, "README.md") ? index : readme;
            }
            core::string_view_t readme_path = core::text("docs/language/README.md");
            core::array_t<_table_entry_t> table = {.allocator = specification->allocator};
            core::array_t<uint32_t> order = {.allocator = specification->allocator};
            core::array_t<bool> placed = {.allocator = specification->allocator};
            bool kept = core::resize(&placed, sources.count);
            if (readme == sources.count)
            {
                kept = kept && _problem(specification, readme_path, 1, 0, core::text("docs/language has no README.md, whose chapter table orders its files"));
            }
            else
            {
                kept = kept && core::push(&order, readme) && _chapter_table(sources.data[readme].text, &table);
                placed.data[readme] = kept;
            }
            // The table's files, in its order.
            for (uint32_t entry = 0; entry < table.count && kept; entry++)
            {
                uint32_t found = sources.count;
                for (uint32_t index = 0; index < sources.count; index++)
                {
                    found = core::equal(sources.data[index].name, table.data[entry].name) ? index : found;
                }
                if (found == sources.count)
                {
                    kept = _problem(specification, readme_path, table.data[entry].line, 0, core::text("the chapter table lists `"), table.data[entry].name, core::text("`, which docs/language does not have"));
                }
                else if (placed.data[found])
                {
                    kept = _problem(specification, readme_path, table.data[entry].line, 0, core::text("the chapter table lists `"), table.data[entry].name, core::text("` twice"));
                }
                else
                {
                    placed.data[found] = true;
                    kept = core::push(&order, found);
                }
            }
            // Then every other file, by name, each a problem: the table must list them all (R1).
            uint32_t listed_count = order.count;
            for (uint32_t index = 0; index < sources.count && kept; index++)
            {
                kept = placed.data[index] || core::push(&order, index);
            }
            kept = kept && core::stable_sort(core::view_t<uint32_t>{.data = order.data + listed_count, .count = order.count - listed_count}, _name_before, const_cast<document_source_t *>(sources.data), specification->allocator);
            for (uint32_t position = 0; position < order.count && kept; position++)
            {
                const document_source_t &source = sources.data[order.data[position]];
                kept = _add_document(specification, source, position < listed_count);
                if (kept && position >= listed_count)
                {
                    kept = _problem(specification, specification->documents.data[position].path, 1, 0, core::text("`"), source.name, core::text("` is in docs/language, but the README's chapter table does not list it"));
                }
            }
            // The manifest keys an example by its text's hash, so no two may share one.
            for (uint32_t later = 0; later < specification->examples.count && kept; later++)
            {
                for (uint32_t earlier = 0; earlier < later && kept; earlier++)
                {
                    if (specification->examples.data[earlier].hash != specification->examples.data[later].hash)
                    {
                        continue;
                    }
                    const fence_t &fence = specification->fences.data[specification->examples.data[later].fence];
                    const fence_t &other = specification->fences.data[specification->examples.data[earlier].fence];
                    core::string_builder_t message = {.bytes = {.allocator = specification->allocator}};
                    kept = core::append(&message, core::text("this example's text hashes as the example's at ")) && core::append(&message, specification->documents.data[other.document].path) &&
                           core::append_byte(&message, ':') && core::append_unsigned(&message, other.line) &&
                           add_problem(&specification->problems, &specification->_text, specification->documents.data[fence.document].path, fence.line, later + 1, core::view(&message));
                    core::destroy(&message);
                }
            }
            core::destroy(&placed);
            core::destroy(&order);
            core::destroy(&table);
            return kept;
        }

        bool read_directory(specification_t *specification, const char *directory, core::string_view_t names)
        {
            // Each file whole, in an arena of its own that `read` copies from.
            core::arena_t scratch = {.parent = specification->allocator};
            core::array_t<document_source_t> sources = {.allocator = specification->allocator};
            bool kept = true;
            for (uint32_t start = 0; start < names.length && kept;)
            {
                uint32_t end = start;
                while (end < names.length && names.data[end] != ' ')
                {
                    end++;
                }
                core::string_view_t name = core::slice(names, start, end);
                start = end + 1;
                if (name.length == 0)
                {
                    continue;
                }
                char path[1024];
                snprintf(path, sizeof(path), "%s/%.*s", directory, static_cast<int>(name.length), name.data);
                core::array_t<char> bytes = {.allocator = specification->allocator};
                document_source_t source = {.name = name, .text = {}};
                kept = read_file(path, &bytes) && keep(&scratch, {.data = bytes.data, .length = bytes.count}, &source.text) && core::push(&sources, source);
                core::destroy(&bytes);
            }
            kept = kept && read(specification, {.data = sources.data, .count = sources.count});
            core::destroy(&sources);
            core::destroy(&scratch);
            return kept;
        }

        void destroy(specification_t *specification)
        {
            core::destroy(&specification->documents);
            core::destroy(&specification->fences);
            core::destroy(&specification->examples);
            core::destroy(&specification->files);
            core::destroy(&specification->tags);
            core::destroy(&specification->line_starts);
            core::destroy(&specification->headings);
            core::destroy(&specification->catalogue);
            core::destroy(&specification->traps);
            core::destroy(&specification->problems);
            core::destroy(&specification->_text);
        }

        uint32_t markdown_line(const specification_t *specification, uint32_t example, uint32_t offset)
        {
            const example_t &shown = specification->examples.data[example];
            uint32_t first = specification->fences.data[shown.fence].line + 1;
            uint32_t line = first;
            for (uint32_t index = 0; index < shown.line_start_count && specification->line_starts.data[shown.first_line_start + index] <= offset; index++)
            {
                line = first + index;
            }
            return line;
        }

        bool find_example(const specification_t *specification, core::string_view_t document, core::string_view_t anchor, uint32_t ordinal, uint32_t *example)
        {
            uint32_t seen = 0;
            for (uint32_t index = 0; index < specification->examples.count; index++)
            {
                const example_t &shown = specification->examples.data[index];
                bool here = core::equal(specification->documents.data[specification->fences.data[shown.fence].document].name, document) && core::equal(shown.anchor, anchor);
                if (here && seen++ == ordinal)
                {
                    *example = index;
                    return true;
                }
            }
            return false;
        }
    } // namespace spec
} // namespace pyco_script
