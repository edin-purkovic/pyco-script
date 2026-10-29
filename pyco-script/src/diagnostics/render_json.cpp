// diagnostics/render_json.cpp - diagnostics as JSON, in exactly the shape and the layout of the docs/language README's
// "Diagnostics" section (diagnostics.h), which the diagnostics suite compares byte for byte:
// - two spaces per level;
// - a position as one line, `{ "offset": 67, "line": 4, "column": 9 }`;
// - an array of strings on one line, and an array of objects with one object per line;
// - an empty array as `[]`;
// - the keys in the README's order;
// - strings escaped as JSON requires: `\"`, `\\`, `\n`, `\r`, `\t`, any other control character as `\u00XX`, and
//   bytes that are not valid UTF-8 as `�`, so the output is always valid JSON.
//
// A diagnostic with no location, which no stage reports today, has an empty file and every position 0.

#include "diagnostics.h"

namespace pyco_script
{
    namespace diagnostics
    {
        struct _json_t
        {
            core::string_builder_t *out;
            bool written;
        };

        static void _append(_json_t *json, core::string_view_t text)
        {
            json->written = json->written && core::append(json->out, text);
        }

        static void _append(_json_t *json, const char *text)
        {
            _append(json, core::text(text));
        }

        static void _append_number(_json_t *json, uint64_t value)
        {
            json->written = json->written && core::append_unsigned(json->out, value, {});
        }

        static void _indent(_json_t *json, uint32_t level)
        {
            json->written = json->written && core::append_repeated(json->out, ' ', 2 * level);
        }

        static void _append_string(_json_t *json, core::string_view_t text)
        {
            static const char HEX[] = "0123456789abcdef";
            _append(json, "\"");
            for (uint32_t at = 0; at < text.length;)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
                if (size == 0)
                {
                    _append(json, "\\ufffd");
                    at++;
                    continue;
                }
                if (code_point == '"' || code_point == '\\')
                {
                    _append(json, code_point == '"' ? "\\\"" : "\\\\");
                }
                else if (code_point == '\n' || code_point == '\r' || code_point == '\t')
                {
                    _append(json, code_point == '\n' ? "\\n" : code_point == '\r' ? "\\r"
                                                                                  : "\\t");
                }
                else if (code_point < 0x20)
                {
                    char escape[] = {'\\', 'u', '0', '0', HEX[code_point >> 4], HEX[code_point & 0xF]};
                    _append(json, {.data = escape, .length = sizeof(escape)});
                }
                else
                {
                    _append(json, {.data = text.data + at, .length = size});
                }
                at += size;
            }
            _append(json, "\"");
        }

        static void _append_position(_json_t *json, const source::registry_t *registry, source::location_t location)
        {
            source::position_t position = {};
            if (location._value != 0)
            {
                position = source::position(registry, location);
            }
            _append(json, "{ \"offset\": ");
            _append_number(json, position.offset);
            _append(json, ", \"line\": ");
            _append_number(json, position.line);
            _append(json, ", \"column\": ");
            _append_number(json, position.column);
            _append(json, " }");
        }

        // `"file": ...,` and `"range": { ... }` at `level`, as the diagnostic, its labels and its edits each begin.
        static void _append_file_and_range(_json_t *json, const source::registry_t *registry, source::range_t range, uint32_t level)
        {
            uint32_t file_index = 0;
            core::string_view_t path = source::file_of(registry, range.start, &file_index) ? source::file(registry, file_index).path : core::text("");
            _indent(json, level);
            _append(json, "\"file\": ");
            _append_string(json, path);
            _append(json, ",\n");
            _indent(json, level);
            _append(json, "\"range\": {\n");
            _indent(json, level + 1);
            _append(json, "\"start\": ");
            _append_position(json, registry, range.start);
            _append(json, ",\n");
            _indent(json, level + 1);
            _append(json, "\"end\": ");
            _append_position(json, registry, range.end);
            _append(json, "\n");
            _indent(json, level);
            _append(json, "}");
        }

        static void _append_diagnostic(_json_t *json, const source::registry_t *registry, const diagnostic_t &shown)
        {
            _indent(json, 2);
            _append(json, "{\n");
            _indent(json, 3);
            _append(json, "\"code\": ");
            _append_string(json, code_text(shown.code));
            _append(json, ",\n");
            _indent(json, 3);
            _append(json, "\"severity\": ");
            _append_string(json, core::text(shown.severity == severity_t::error ? "error" : "warning"));
            _append(json, ",\n");
            _indent(json, 3);
            _append(json, "\"message\": ");
            _append_string(json, shown.message);
            _append(json, ",\n");
            _append_file_and_range(json, registry, shown.range, 3);
            _append(json, ",\n");
            _indent(json, 3);
            _append(json, "\"labels\": [");
            for (uint32_t index = 0; index < shown.labels.count; index++)
            {
                const label_t &label = shown.labels.data[index];
                _append(json, index ? ",\n" : "\n");
                _indent(json, 4);
                _append(json, "{\n");
                _append_file_and_range(json, registry, label.range, 5);
                _append(json, ",\n");
                _indent(json, 5);
                _append(json, "\"message\": ");
                _append_string(json, label.message);
                _append(json, "\n");
                _indent(json, 4);
                _append(json, "}");
            }
            if (shown.labels.count)
            {
                _append(json, "\n");
                _indent(json, 3);
            }
            _append(json, "],\n");
            _indent(json, 3);
            _append(json, "\"notes\": [");
            for (uint32_t index = 0; index < shown.notes.count; index++)
            {
                _append(json, index ? ", " : "");
                _append_string(json, shown.notes.data[index]);
            }
            _append(json, "],\n");
            _indent(json, 3);
            _append(json, "\"fixes\": [");
            for (uint32_t index = 0; index < shown.fixes.count; index++)
            {
                const fix_t &fix = shown.fixes.data[index];
                _append(json, index ? ",\n" : "\n");
                _indent(json, 4);
                _append(json, "{\n");
                _indent(json, 5);
                _append(json, "\"message\": ");
                _append_string(json, fix.message);
                _append(json, ",\n");
                _indent(json, 5);
                _append(json, "\"applicability\": ");
                _append_string(json, core::text(fix.applicability == applicability_t::machine ? "machine" : "manual"));
                _append(json, ",\n");
                _indent(json, 5);
                _append(json, "\"edits\": [");
                for (uint32_t edit_index = 0; edit_index < fix.edits.count; edit_index++)
                {
                    const edit_t &edit = fix.edits.data[edit_index];
                    _append(json, edit_index ? ",\n" : "\n");
                    _indent(json, 6);
                    _append(json, "{\n");
                    _append_file_and_range(json, registry, edit.range, 7);
                    _append(json, ",\n");
                    _indent(json, 7);
                    _append(json, "\"replacement\": ");
                    _append_string(json, edit.replacement);
                    _append(json, "\n");
                    _indent(json, 6);
                    _append(json, "}");
                }
                if (fix.edits.count)
                {
                    _append(json, "\n");
                    _indent(json, 5);
                }
                _append(json, "]\n");
                _indent(json, 4);
                _append(json, "}");
            }
            if (shown.fixes.count)
            {
                _append(json, "\n");
                _indent(json, 3);
            }
            _append(json, "]\n");
            _indent(json, 2);
            _append(json, "}");
        }

        bool render_json(const list_t *list, const source::registry_t *registry, core::string_builder_t *out)
        {
            uint32_t count_before = out->bytes.count;
            _json_t json = {.out = out, .written = true};
            _append(&json, "{\n");
            _indent(&json, 1);
            _append(&json, "\"version\": 1,\n");
            _indent(&json, 1);
            _append(&json, "\"diagnostics\": [");
            for (uint32_t index = 0; index < count(list); index++)
            {
                _append(&json, index ? ",\n" : "\n");
                _append_diagnostic(&json, registry, diagnostic(list, index));
            }
            if (count(list))
            {
                _append(&json, "\n");
                _indent(&json, 1);
            }
            _append(&json, "]\n}\n");
            if (!json.written)
            {
                out->bytes.count = count_before; // as it was
            }
            return json.written;
        }
    } // namespace diagnostics
} // namespace pyco_script
