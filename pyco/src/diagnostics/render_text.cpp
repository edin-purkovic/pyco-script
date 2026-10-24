// diagnostics/render_text.cpp - diagnostics as text for people (diagnostics.h). The layout is not normative; the
// diagnostics suite pins it with golden texts. Each diagnostic is:
//
//     player.pyco:4:9: error E0201: `count` is already declared
//      4 |     count := 2
//        |     ^^^^^
//     player.pyco:2:5: note: first declared here
//      2 |     count := 1
//        |     ^^^^^
//     note: Pyco does not allow a name to be declared again while it is visible.
//     fix (manual): assign to the existing `count` instead
//       player.pyco:4:15: replace `:=` with `=`
//
// The caret line keeps the source line's tabs, so it lines up under any tab width. Bytes that are not valid UTF-8,
// and control characters other than the tab, are shown as U+FFFD, so the output is always valid UTF-8 text.

#include "diagnostics.h"

namespace pyco
{
    namespace diagnostics
    {
        // The builder and whether every append so far succeeded, so rendering is a straight run of appends.
        struct _writer_t
        {
            core::string_builder_t *out;
            bool written;
        };

        static void _append(_writer_t *writer, core::string_view_t text)
        {
            writer->written = writer->written && core::append(writer->out, text);
        }

        static void _append(_writer_t *writer, const char *text)
        {
            _append(writer, core::text(text));
        }

        static void _append_number(_writer_t *writer, uint64_t value)
        {
            writer->written = writer->written && core::append_unsigned(writer->out, value, {});
        }

        static void _append_repeated(_writer_t *writer, char byte, uint32_t count)
        {
            writer->written = writer->written && core::append_repeated(writer->out, byte, count);
        }

        // Source text as it can be shown: valid UTF-8 as it is, a tab as a tab, and anything else as U+FFFD.
        static void _append_shown(_writer_t *writer, core::string_view_t text)
        {
            for (uint32_t at = 0; at < text.length;)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
                if (size == 0 || (code_point < 0x20 && code_point != '\t') || code_point == 0x7F)
                {
                    _append(writer, "\xEF\xBF\xBD");
                    at += size ? size : 1;
                    continue;
                }
                _append(writer, {.data = text.data + at, .length = size});
                at += size;
            }
        }

        // An edit's text, with its line endings and tabs written as escapes, so it stays on one line.
        static void _append_escaped(_writer_t *writer, core::string_view_t text)
        {
            uint32_t start = 0;
            for (uint32_t at = 0; at < text.length; at++)
            {
                const char *escape = text.data[at] == '\n' ? "\\n" : text.data[at] == '\r' ? "\\r"
                                                                 : text.data[at] == '\t'   ? "\\t"
                                                                                           : nullptr;
                if (escape)
                {
                    _append_shown(writer, {.data = text.data + start, .length = at - start});
                    _append(writer, escape);
                    start = at + 1;
                }
            }
            _append_shown(writer, {.data = text.data + start, .length = text.length - start});
        }

        static void _append_place(_writer_t *writer, const source::registry_t *registry, source::location_t location)
        {
            source::position_t position = source::position(registry, location);
            _append(writer, source::file(registry, position.file).path);
            _append(writer, ":");
            _append_number(writer, position.line);
            _append(writer, ":");
            _append_number(writer, position.column);
        }

        static uint32_t _digit_count(uint64_t value)
        {
            uint32_t count = 1;
            for (; value >= 10; value /= 10)
            {
                count++;
            }
            return count;
        }

        // The range's first line, then carets under the range, to the line's end when the range goes past it, and one
        // caret at least, for an empty range.
        static void _append_excerpt(_writer_t *writer, const source::registry_t *registry, source::range_t range)
        {
            source::position_t start = source::position(registry, range.start);
            core::string_view_t line = source::line_text(registry, start.file, start.line);
            uint32_t line_offset = source::line_starts(registry, start.file).data[start.line - 1];
            uint32_t digits = _digit_count(start.line);
            _append(writer, " ");
            _append_number(writer, start.line);
            _append(writer, " | ");
            _append_shown(writer, line);
            _append(writer, "\n ");
            _append_repeated(writer, ' ', digits);
            _append(writer, " | ");
            uint32_t before = start.offset - line_offset;
            uint32_t carets = 0;
            uint32_t end_offset = range.end._value > range.start._value ? start.offset + (range.end._value - range.start._value) : start.offset;
            for (uint32_t at = 0; at < line.length;)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(line.data + at, line.length - at, &code_point);
                size = size ? size : 1;
                if (at < before)
                {
                    _append(writer, line.data[at] == '\t' ? "\t" : " ");
                }
                else if (line_offset + at < end_offset)
                {
                    carets++;
                }
                at += size;
            }
            _append_repeated(writer, '^', carets ? carets : 1);
            _append(writer, "\n");
        }

        bool render_text(const list_t *list, const source::registry_t *registry, core::string_builder_t *out)
        {
            uint32_t count_before = out->bytes.count;
            _writer_t writer = {.out = out, .written = true};
            for (uint32_t index = 0; index < count(list); index++)
            {
                diagnostic_t shown = diagnostic(list, index);
                bool located = shown.range.start._value != 0;
                if (located)
                {
                    _append_place(&writer, registry, shown.range.start);
                    _append(&writer, ": ");
                }
                _append(&writer, shown.severity == severity_t::error ? "error " : "warning ");
                _append(&writer, code_text(shown.code));
                _append(&writer, ": ");
                _append_shown(&writer, shown.message);
                _append(&writer, "\n");
                if (located)
                {
                    _append_excerpt(&writer, registry, shown.range);
                }
                for (uint32_t label_index = 0; label_index < shown.labels.count; label_index++)
                {
                    const label_t &label = shown.labels.data[label_index];
                    _append_place(&writer, registry, label.range.start);
                    _append(&writer, ": note: ");
                    _append_shown(&writer, label.message);
                    _append(&writer, "\n");
                    _append_excerpt(&writer, registry, label.range);
                }
                for (uint32_t note_index = 0; note_index < shown.notes.count; note_index++)
                {
                    _append(&writer, "note: ");
                    _append_shown(&writer, shown.notes.data[note_index]);
                    _append(&writer, "\n");
                }
                for (uint32_t fix_index = 0; fix_index < shown.fixes.count; fix_index++)
                {
                    const fix_t &fix = shown.fixes.data[fix_index];
                    _append(&writer, fix.applicability == applicability_t::machine ? "fix (machine): " : "fix (manual): ");
                    _append_shown(&writer, fix.message);
                    _append(&writer, "\n");
                    for (uint32_t edit_index = 0; edit_index < fix.edits.count; edit_index++)
                    {
                        const edit_t &edit = fix.edits.data[edit_index];
                        core::string_view_t old_text = source::text(registry, edit.range);
                        _append(&writer, "  ");
                        _append_place(&writer, registry, edit.range.start);
                        if (old_text.length == 0)
                        {
                            _append(&writer, ": insert `");
                            _append_escaped(&writer, edit.replacement);
                        }
                        else if (edit.replacement.length == 0)
                        {
                            _append(&writer, ": remove `");
                            _append_escaped(&writer, old_text);
                        }
                        else
                        {
                            _append(&writer, ": replace `");
                            _append_escaped(&writer, old_text);
                            _append(&writer, "` with `");
                            _append_escaped(&writer, edit.replacement);
                        }
                        _append(&writer, "`\n");
                    }
                }
            }
            if (!writer.written)
            {
                out->bytes.count = count_before; // as it was
            }
            return writer.written;
        }
    } // namespace diagnostics
} // namespace pyco
