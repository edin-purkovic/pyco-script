// diagnostics/list.cpp - reporting into a list of diagnostics, and finishing it into its final order (diagnostics.h).

#include "diagnostics.h"

#include <string.h>

namespace pyco_script
{
    namespace diagnostics
    {
        // The parts allocate from the list's allocator, whatever it was when they began.
        static void _prepare(list_t *list)
        {
            list->_text.parent = list->_text.parent ? list->_text.parent : list->allocator;
            list->_entries.allocator = list->allocator;
            list->_labels.allocator = list->allocator;
            list->_notes.allocator = list->allocator;
            list->_fixes.allocator = list->allocator;
            list->_edits.allocator = list->allocator;
        }

        // A copy of `text` in the list's arena, each byte in it that is no part of valid UTF-8 spelled `\xFF`
        // (AQ697); false when the arena refuses.
        static bool _copy(list_t *list, core::string_view_t text, core::string_view_t *copy)
        {
            if (text.length == 0)
            {
                *copy = {.data = "", .length = 0};
                return true;
            }
            uint64_t length = core::spell_utf8(text, nullptr);
            char *bytes = length <= UINT32_MAX ? static_cast<char *>(core::allocate(&list->_text, length, 1)) : nullptr;
            if (!bytes)
            {
                return false;
            }
            core::spell_utf8(text, bytes);
            *copy = {.data = bytes, .length = static_cast<uint32_t>(length)};
            list->_text_length += length;
            return true;
        }

        // `pattern` with each `{n}` replaced by arguments[n], spelled as `_copy` spells, and `{{` and `}}` by one
        // brace, in the list's arena: the length first, then the bytes, so the message takes exactly its size.
        static bool _format(list_t *list, core::string_view_t pattern, core::view_t<const core::string_view_t> arguments, core::string_view_t *message)
        {
            uint64_t length = 0;
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                char *out = nullptr;
                if (pass == 1)
                {
                    if (length > UINT32_MAX)
                    {
                        return false;
                    }
                    out = static_cast<char *>(core::allocate(&list->_text, length ? length : 1, 1));
                    if (!out)
                    {
                        return false;
                    }
                }
                uint64_t written = 0;
                for (uint32_t at = 0; at < pattern.length; at++)
                {
                    char character = pattern.data[at];
                    if ((character == '{' || character == '}') && at + 1 < pattern.length && pattern.data[at + 1] == character)
                    {
                        if (out)
                        {
                            out[written] = character;
                        }
                        written++;
                        at++;
                        continue;
                    }
                    if (character == '{')
                    {
                        core::string_view_t argument = core::at(arguments, static_cast<uint32_t>(pattern.data[at + 1] - '0'));
                        written += core::spell_utf8(argument, out ? out + written : nullptr);
                        at += 2;
                        continue;
                    }
                    if (out)
                    {
                        out[written] = character;
                    }
                    written++;
                }
                length = written;
                if (out)
                {
                    *message = {.data = out, .length = static_cast<uint32_t>(length)};
                    list->_text_length += length;
                }
            }
            return true;
        }

        // The list's text as it was before a part the allocator refused, which the list remembers.
        static void _taken_back(list_t *list, core::arena_marker_t before, uint64_t length)
        {
            core::rewind(&list->_text, before);
            list->_text_length = length;
            list->_out_of_memory = true;
        }

        static _entry_t *_open_entry(list_t *list)
        {
            return list->_open ? &list->_entries.data[list->_entries.count - 1] : nullptr;
        }

        bool report(list_t *list, code_t code, source::range_t range, core::view_t<const core::string_view_t> arguments)
        {
            PYCO_SCRIPT_ASSERT(!list->_finished, "a list that is not finished");
            PYCO_SCRIPT_ASSERT(code != code_t::none && arguments.count == code_argument_count(code), "as many arguments as the code's pattern has placeholders");
            _prepare(list);
            list->_open = false;
            list->_fix_open = false;
            // An error counts once it is reported, before anything is allocated for it, so one the list could not keep
            // still fails the compile (AQ31): `has_errors` reads this. One past the limit counts too, since a reader of
            // `errors_reported` asks whether its part of the work found one, not whether it is shown.
            list->_errors += code_severity(code) == severity_t::error ? 1 : 0;
            list->_bytes_invalid = list->_bytes_invalid || code == code_t::e0101;
            bool counted = list->_reported >= (list->count_maximum != 0 ? list->count_maximum : DIAGNOSTIC_MAXIMUM_COUNT);
            bool worded = list->_text_length > (list->text_maximum != 0 ? list->text_maximum : DIAGNOSTIC_MAXIMUM_TEXT);
            const core::string_view_t past[] = {counted ? core::text("10000 diagnostics") : core::text("4 MiB of diagnostics")};
            if (list->_closed || counted || worded)
            {
                // Past either limit a warning is dropped with no report, since a warning never stops a module compiling
                // (diagnostics.md, plans/003 05 on 003-05-2's AL3). The first error past it becomes E9905, at its own
                // range, and takes none of the labels, notes and fixes the caller goes on to add for what it reported;
                // every later report is dropped.
                if (list->_closed || code_severity(code) != severity_t::error)
                {
                    return true;
                }
                list->_closed = true;
                code = code_t::e9905;
                arguments = {.data = past, .count = 1};
            }
            else
            {
                list->_reported++;
            }
            core::arena_marker_t before = core::mark(&list->_text);
            uint64_t length_before = list->_text_length;
            core::string_view_t message = {};
            _entry_t entry = {
                .code = code,
                .severity = code_severity(code),
                .range = range,
                .message = {},
                .sequence = list->_entries.count,
                .first_label = list->_labels.count,
                .label_count = 0,
                .first_note = list->_notes.count,
                .note_count = 0,
                .first_fix = list->_fixes.count,
                .fix_count = 0,
            };
            bool kept = _format(list, code_pattern(code), arguments, &message);
            entry.message = message;
            kept = kept && core::push(&list->_entries, entry);
            if (!kept)
            {
                _taken_back(list, before, length_before);
                return false;
            }
            list->_open = !list->_closed;
            return true;
        }

        bool report(list_t *list, code_t code, source::range_t range)
        {
            return report(list, code, range, core::view_t<const core::string_view_t>{});
        }

        bool report(list_t *list, code_t code, source::range_t range, core::string_view_t first)
        {
            const core::string_view_t arguments[] = {first};
            return report(list, code, range, core::view_t<const core::string_view_t>{.data = arguments, .count = 1});
        }

        bool report(list_t *list, code_t code, source::range_t range, core::string_view_t first, core::string_view_t second)
        {
            const core::string_view_t arguments[] = {first, second};
            return report(list, code, range, core::view_t<const core::string_view_t>{.data = arguments, .count = 2});
        }

        bool label(list_t *list, source::range_t range, core::string_view_t message)
        {
            _entry_t *entry = _open_entry(list);
            if (!entry)
            {
                return false;
            }
            core::arena_marker_t before = core::mark(&list->_text);
            uint64_t length = list->_text_length;
            label_t added = {.range = range, .message = {}};
            if (!_copy(list, message, &added.message) || !core::push(&list->_labels, added))
            {
                _taken_back(list, before, length);
                return false;
            }
            entry->label_count++;
            return true;
        }

        bool note(list_t *list, core::string_view_t text)
        {
            _entry_t *entry = _open_entry(list);
            if (!entry)
            {
                return false;
            }
            core::arena_marker_t before = core::mark(&list->_text);
            uint64_t length = list->_text_length;
            core::string_view_t copy = {};
            if (!_copy(list, text, &copy) || !core::push(&list->_notes, copy))
            {
                _taken_back(list, before, length);
                return false;
            }
            entry->note_count++;
            return true;
        }

        bool fix(list_t *list, applicability_t applicability, core::string_view_t message)
        {
            _entry_t *entry = _open_entry(list);
            list->_fix_open = false;
            if (!entry)
            {
                return false;
            }
            core::arena_marker_t before = core::mark(&list->_text);
            uint64_t length = list->_text_length;
            fix_t added = {.message = {}, .applicability = applicability, .edits = {}};
            if (!_copy(list, message, &added.message) || !core::push(&list->_fixes, added))
            {
                _taken_back(list, before, length);
                return false;
            }
            entry->fix_count++;
            list->_fix_open = true;
            return true;
        }

        static bool _hex_digit(char character)
        {
            return (character >= '0' && character <= '9') || (character >= 'A' && character <= 'F');
        }

        // The lexer spells an invalid byte of a name `\x80` to `\xFF`, which no escape can be (E0114). A raw string can
        // hold the same characters, so its fix is left out too, only beside an E0101: a fix less, never one wrong.
        bool writable(const list_t *list, core::string_view_t text)
        {
            if (!list->_bytes_invalid)
            {
                return true;
            }
            uint32_t at = 0;
            while (at < text.length)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
                bool spelled = code_point == '\\' && text.length - at >= 4 && text.data[at + 1] == 'x' && _hex_digit(text.data[at + 2]) && text.data[at + 2] >= '8' && _hex_digit(text.data[at + 3]);
                if (size == 0 || spelled)
                {
                    return false;
                }
                at += size;
            }
            return true;
        }

        // The last fix taken back whole, with the edits it has. Its message stays in the list's text, which is let go
        // with the list, and counts against its limit.
        static void _fix_taken_back(list_t *list)
        {
            list->_edits.count -= list->_fixes.data[list->_fixes.count - 1].edits.count;
            list->_fixes.count--;
            _open_entry(list)->fix_count--;
            list->_fix_open = false;
        }

        // An edit of the last fix, counted only once it is kept, so finish's running count of each fix's edits never
        // passes the edits there are.
        bool edit(list_t *list, source::range_t range, core::string_view_t replacement)
        {
            if (!list->_fix_open)
            {
                return false;
            }
            if (!writable(list, replacement))
            {
                _fix_taken_back(list);
                return false;
            }
            fix_t *last = &list->_fixes.data[list->_fixes.count - 1];
            core::arena_marker_t before = core::mark(&list->_text);
            uint64_t length = list->_text_length;
            edit_t added = {.range = range, .replacement = {}};
            if (!_copy(list, replacement, &added.replacement) || !core::push(&list->_edits, added))
            {
                _taken_back(list, before, length);
                return false;
            }
            last->edits.count++;
            return true;
        }

        // ---- finishing ----------------------------------------------------------------------------------------------

        // The most edits of one fix _check_edits sorts in a buffer of its own, on the stack.
        constexpr uint32_t _EDITS_SORTED_MOST = 64;

        // Whether `ranges`, in order of their starts, never overlap: no two share a start, and none starts before the
        // furthest end before it.
        [[maybe_unused]] static bool _apart(const source::range_t *ranges, uint32_t count)
        {
            uint32_t furthest = ranges[0].end._value;
            for (uint32_t edit = 1; edit < count; edit++)
            {
                if (ranges[edit].start._value == ranges[edit - 1].start._value || ranges[edit].start._value < furthest)
                {
                    return false;
                }
                furthest = ranges[edit].end._value > furthest ? ranges[edit].end._value : furthest;
            }
            return true;
        }

        // A fix's edits never overlap (plans/003 01 R2), so applying them, last to first, is well defined. Checked once
        // at finish, and with no allocation, so a refusal never meets it and a debug build allocates as a release one
        // does (plans/003 10 R7): a fix of at most _EDITS_SORTED_MOST edits by an insertion sort of its ranges in a
        // buffer on the stack; a longer one in place when its edits come in order of their starts, as a rename's do,
        // and pairwise otherwise, never by each edit against the fix's others at every edit (003-05-2's AL2 sweep).
        [[maybe_unused]] static void _check_edits(const list_t *list)
        {
            for (uint32_t index = 0; index < list->_fixes.count; index++)
            {
                const fix_t &fix = list->_fixes.data[index];
                uint32_t count = fix.edits.count;
                if (count < 2)
                {
                    continue;
                }
                if (count <= _EDITS_SORTED_MOST)
                {
                    source::range_t sorted[_EDITS_SORTED_MOST];
                    for (uint32_t edit = 0; edit < count; edit++)
                    {
                        source::range_t held = fix.edits.data[edit].range;
                        uint32_t at = edit;
                        while (at > 0 && sorted[at - 1].start._value > held.start._value)
                        {
                            sorted[at] = sorted[at - 1];
                            at--;
                        }
                        sorted[at] = held;
                    }
                    PYCO_SCRIPT_ASSERT(_apart(sorted, count), "the edits of one fix never overlap");
                    continue;
                }
                bool ordered = true;
                for (uint32_t edit = 1; edit < count && ordered; edit++)
                {
                    ordered = fix.edits.data[edit - 1].range.start._value <= fix.edits.data[edit].range.start._value;
                }
                bool apart = true;
                if (ordered)
                {
                    uint32_t furthest = fix.edits.data[0].range.end._value;
                    for (uint32_t edit = 1; edit < count && apart; edit++)
                    {
                        const source::range_t &range = fix.edits.data[edit].range;
                        apart = range.start._value != fix.edits.data[edit - 1].range.start._value && range.start._value >= furthest;
                        furthest = range.end._value > furthest ? range.end._value : furthest;
                    }
                }
                for (uint32_t first = 0; first < count && apart && !ordered; first++)
                {
                    for (uint32_t second = first + 1; second < count && apart; second++)
                    {
                        const source::range_t &one = fix.edits.data[first].range;
                        const source::range_t &other = fix.edits.data[second].range;
                        apart = one.start._value != other.start._value && (one.end._value <= other.start._value || other.end._value <= one.start._value);
                    }
                }
                PYCO_SCRIPT_ASSERT(apart, "the edits of one fix never overlap");
            }
        }

        struct _order_t
        {
            const source::registry_t *registry;
            const uint32_t *ranks; // each file's place in path order
        };

        static bool _path_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const _order_t *order = static_cast<const _order_t *>(user_data);
            return core::compare(source::file(order->registry, first).path, source::file(order->registry, second).path) < 0;
        }

        // The primary range's file in path order (no location first), then its start, then emission order.
        static bool _entry_before(const _entry_t &first, const _entry_t &second, void *user_data)
        {
            const _order_t *order = static_cast<const _order_t *>(user_data);
            uint32_t first_file = 0;
            uint32_t second_file = 0;
            uint64_t first_rank = source::file_of(order->registry, first.range.start, &first_file) ? order->ranks[first_file] + 1 : 0;
            uint64_t second_rank = source::file_of(order->registry, second.range.start, &second_file) ? order->ranks[second_file] + 1 : 0;
            if (first_rank != second_rank)
            {
                return first_rank < second_rank;
            }
            if (first.range.start._value != second.range.start._value)
            {
                return first.range.start._value < second.range.start._value;
            }
            return first.sequence < second.sequence;
        }

        bool finish(list_t *list, const source::registry_t *registry, const finish_options_t &options)
        {
            PYCO_SCRIPT_ASSERT(!list->_finished, "a list finished once");
            _prepare(list);
            list->_finished = true;
            list->_open = false;
            list->_fix_open = false;
            // Each fix's edits follow the previous fix's, so a running count finds where they start.
            uint32_t first_edit = 0;
            for (uint32_t index = 0; index < list->_fixes.count; index++)
            {
                list->_fixes.data[index].edits.data = list->_edits.data + first_edit;
                first_edit += list->_fixes.data[index].edits.count;
            }
            if constexpr (PYCO_SCRIPT_ASSERTS != 0)
            {
                _check_edits(list);
            }
            // "A module that has an error reports no warnings": the modules with an error, by the module each file
            // belongs to. A diagnostic with no location is in no module, so it neither drops warnings nor is dropped.
            core::hash_map_t<uint32_t, uint32_t> erroneous = {.allocator = list->allocator, .seed = list->map_seed};
            bool mapped = true;
            for (uint32_t index = 0; index < list->_entries.count; index++)
            {
                _entry_t &entry = list->_entries.data[index];
                if (options.warnings_as_errors)
                {
                    entry.severity = severity_t::error;
                }
                uint32_t file_index = 0;
                if (entry.severity == severity_t::error && source::file_of(registry, entry.range.start, &file_index))
                {
                    mapped = mapped && core::insert(&erroneous, source::file(registry, file_index).module, 1u);
                }
            }
            if (mapped && erroneous.count)
            {
                uint32_t kept = 0;
                for (uint32_t index = 0; index < list->_entries.count; index++)
                {
                    const _entry_t &entry = list->_entries.data[index];
                    uint32_t file_index = 0;
                    bool dropped = entry.severity == severity_t::warning && source::file_of(registry, entry.range.start, &file_index) && core::find(&erroneous, source::file(registry, file_index).module);
                    if (!dropped)
                    {
                        list->_entries.data[kept++] = entry;
                    }
                }
                list->_entries.count = kept;
            }
            core::destroy(&erroneous);
            // Each file's rank in path order, then the entries by it.
            uint32_t file_count = source::file_count(registry);
            core::array_t<uint32_t> by_path = {.allocator = list->allocator};
            core::array_t<uint32_t> ranks = {.allocator = list->allocator};
            bool sorted = core::resize(&by_path, file_count) && core::resize(&ranks, file_count);
            for (uint32_t index = 0; sorted && index < file_count; index++)
            {
                by_path.data[index] = index;
            }
            _order_t order = {.registry = registry, .ranks = ranks.data};
            sorted = sorted && core::stable_sort(core::view(&by_path), _path_before, &order, list->allocator);
            for (uint32_t index = 0; sorted && index < file_count; index++)
            {
                ranks.data[by_path.data[index]] = index;
            }
            sorted = sorted && core::stable_sort(core::view(&list->_entries), _entry_before, &order, list->allocator);
            core::destroy(&by_path);
            core::destroy(&ranks);
            if (!sorted || !mapped)
            {
                list->_out_of_memory = true;
            }
            return sorted && mapped;
        }

        void finish_empty(list_t *list)
        {
            destroy(list);
            list->_finished = true;
        }

        uint32_t count(const list_t *list)
        {
            return list->_entries.count;
        }

        diagnostic_t diagnostic(const list_t *list, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(list->_finished, "a finished list");
            const _entry_t &entry = core::at(&list->_entries, index);
            return {
                .code = entry.code,
                .severity = entry.severity,
                .range = entry.range,
                .message = entry.message,
                .labels = {.data = list->_labels.data + entry.first_label, .count = entry.label_count},
                .notes = {.data = list->_notes.data + entry.first_note, .count = entry.note_count},
                .fixes = {.data = list->_fixes.data + entry.first_fix, .count = entry.fix_count},
            };
        }

        bool closed(const list_t *list)
        {
            return list->_closed;
        }

        uint32_t errors_reported(const list_t *list)
        {
            return list->_errors;
        }

        bool has_errors(const list_t *list)
        {
            if (list->_errors > 0)
            {
                return true;
            }
            // A warning `finish` made an error (`warnings_as_errors`) is counted where it is kept.
            for (uint32_t index = 0; index < list->_entries.count; index++)
            {
                if (list->_entries.data[index].severity == severity_t::error)
                {
                    return true;
                }
            }
            return false;
        }

        bool out_of_memory(const list_t *list)
        {
            return list->_out_of_memory;
        }

        void destroy(list_t *list)
        {
            core::destroy(&list->_entries);
            core::destroy(&list->_labels);
            core::destroy(&list->_notes);
            core::destroy(&list->_fixes);
            core::destroy(&list->_edits);
            core::destroy(&list->_text);
            *list = {.allocator = list->allocator, .map_seed = list->map_seed};
        }
    } // namespace diagnostics
} // namespace pyco_script
