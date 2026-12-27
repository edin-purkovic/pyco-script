#pragma once
// diagnostics/diagnostics.h - diagnostics: the codes, the model the compiler's stages report into, and its text and
// JSON forms (docs/language README, "Diagnostics"). It builds on source/ for locations, and syntax/ and every later
// stage build on it (plans/003 V1).
//
// A stage reports into a list_t: `report` starts a diagnostic, and `label`, `note`, `fix` and `edit` add to the one it
// started. `finish` then puts the list in its final order, after which it is read and rendered and changes no more.

#include "../source/source.h"

namespace pyco_script
{
    namespace diagnostics
    {
        // ---- codes (codes.inc, codes.cpp) ---------------------------------------------------------------------------

        enum class code_t : uint32_t
        {
            none = 0,
#define PYCO_SCRIPT_CODE(name, pattern) name,
#include "codes.inc"
#undef PYCO_SCRIPT_CODE
        };

        enum class severity_t : uint32_t
        {
            error = 0,
            warning,
        };

        // Every code but `none`, in the table's order.
        uint32_t code_count();
        code_t code_at(uint32_t index);
        core::string_view_t code_text(code_t code); // "E0201"
        severity_t code_severity(code_t code);      // from the code's letter
        core::string_view_t code_pattern(code_t code);
        uint32_t code_argument_count(code_t code);
        // The code a text such as "E0201" names; false when no code of the table has it.
        bool code_from_text(core::string_view_t text, code_t *code);

        // ---- the model ----------------------------------------------------------------------------------------------

        // More diagnostics than this in one compilation, or more bytes of their text, and the next error is E9905 and
        // the rest are dropped, a warning past it with no report (plans/003 01 R2, 05 on 003-05-2's AL3), so hostile
        // input can't make the list grow without end: it never holds more than this count and one, nor more text than
        // this and one report's. The text is every message, label, note, fix and replacement (AQ595): a report holds a
        // declared name or an enum's missing cases whole, as long as the source is, and a source has as many reports as
        // it has lines, so their count alone bounds nothing.
        constexpr uint32_t DIAGNOSTIC_MAXIMUM_COUNT = 10000;
        constexpr uint64_t DIAGNOSTIC_MAXIMUM_TEXT = uint64_t{4} << 20;

        enum class applicability_t : uint32_t
        {
            manual = 0, // a suggestion a person or an author must check
            machine,    // always correct to apply as it is
        };

        struct label_t
        {
            source::range_t range;
            core::string_view_t message;
        };

        struct edit_t
        {
            source::range_t range; // in any file of the compilation
            core::string_view_t replacement;
        };

        struct fix_t
        {
            core::string_view_t message;
            applicability_t applicability;
            core::view_t<const edit_t> edits; // never overlapping
        };

        struct diagnostic_t
        {
            code_t code;
            severity_t severity; // the code's, or `error` for a warning treated as one
            source::range_t range;
            core::string_view_t message;
            core::view_t<const label_t> labels;
            core::view_t<const core::string_view_t> notes;
            core::view_t<const fix_t> fixes;
        };

        struct _entry_t
        {
            code_t code;
            severity_t severity;
            source::range_t range;
            core::string_view_t message;
            uint32_t sequence; // emission order, the last key of the final order
            uint32_t first_label;
            uint32_t label_count;
            uint32_t first_note;
            uint32_t note_count;
            uint32_t first_fix;
            uint32_t fix_count;
        };

        // The diagnostics of one compilation. Their text lives in the list's arena; `list_t list = {}` is an empty list
        // over the heap.
        struct list_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint64_t map_seed;            // the seed of each map `finish` makes (plan 003's V13, 10 R8)
            uint32_t count_maximum;       // 0 = DIAGNOSTIC_MAXIMUM_COUNT, and a test's below it
            uint64_t text_maximum;        // 0 = DIAGNOSTIC_MAXIMUM_TEXT, likewise
            core::arena_t _text;
            core::array_t<_entry_t> _entries;
            core::array_t<label_t> _labels;
            core::array_t<core::string_view_t> _notes;
            core::array_t<fix_t> _fixes;  // each fix's edits are pointed at by finish, once they stop moving
            core::array_t<edit_t> _edits; // fix by fix, in the order the fixes were made
            uint32_t _reported;           // every report made until the list closed
            uint64_t _text_length;        // the bytes of the text it holds
            uint32_t _errors;             // every error reported, kept, refused or dropped, counted first (AQ31)
            bool _closed;                 // E9905 was reported: every later report is dropped
            bool _open;                   // the last report was kept: label, note and fix add to it
            bool _fix_open;               // the last fix was kept: edit adds to it
            bool _bytes_invalid;          // E0101 was reported: some text and some names hold what is not UTF-8
            bool _out_of_memory;
            bool _finished;
        };

        // ---- reporting (list.cpp) -----------------------------------------------------------------------------------

        // Starts a diagnostic: `code` at `range` with its pattern's placeholders replaced by `arguments`, as many as
        // the pattern has. False when the allocator refuses, with the list as it was; it then remembers that it is
        // incomplete. Past DIAGNOSTIC_MAXIMUM_COUNT or DIAGNOSTIC_MAXIMUM_TEXT a warning is dropped, since a warning
        // never stops a module compiling; the first error is E9905, at its range, with no additions, and every later
        // report is dropped.
        // Its result and its additions' may be dropped, unlike every other fallible call's ([[nodiscard]]): a refusal
        // is remembered by the list (`out_of_memory`), which the compile reads before it builds past the checker.
        bool report(list_t *list, code_t code, source::range_t range, core::view_t<const core::string_view_t> arguments);
        bool report(list_t *list, code_t code, source::range_t range);
        bool report(list_t *list, code_t code, source::range_t range, core::string_view_t first);
        bool report(list_t *list, code_t code, source::range_t range, core::string_view_t first, core::string_view_t second);
        // Each adds to the diagnostic the last report started, and does nothing when that one was not kept.
        bool label(list_t *list, source::range_t range, core::string_view_t message);
        bool note(list_t *list, core::string_view_t text);
        bool fix(list_t *list, applicability_t applicability, core::string_view_t message);
        // Adds to the last fix. One whose replacement is not `writable` takes the whole fix back, so no fix is applied
        // in part or writes what the source doesn't hold; the diagnostic stands without it.
        bool edit(list_t *list, source::range_t range, core::string_view_t replacement);
        // Whether a source may be given `text`: false, once E0101 was reported, for text with invalid bytes in it and
        // for a name's spelled `\xFF` by the lexer in their place, which is no name to write (AQ696).
        bool writable(const list_t *list, core::string_view_t text);

        struct finish_options_t
        {
            bool warnings_as_errors; // a warning keeps its code and takes the severity `error`
        };

        // Puts the list in its final order, after which it changes no more (docs/language README and diagnostics.md,
        // "Errors and warnings together"):
        // - a module with an error reports no warnings, so a warning is dropped when its own module, the one its file
        //   belongs to (source::file_t::module), has an error;
        // - by the primary range's file in path order, then its start, then emission order, so the order depends
        //   neither on the order files were found in nor on the order stages ran in (plans/003 V13).
        // False when the allocator refuses; the list is then left in emission order, with its warnings.
        [[nodiscard]] bool finish(list_t *list, const source::registry_t *registry, const finish_options_t &options = {});
        // Every report dropped and the list finished, at any point of it, with no allocation: a refused compile's list
        // (AQ580), since what was reported before the refusal may be short or may follow from it.
        void finish_empty(list_t *list);

        uint32_t count(const list_t *list);
        diagnostic_t diagnostic(const list_t *list, uint32_t index); // after finish
        // Whether an error was reported, kept or refused (AQ31), or a warning `finish` made one is kept.
        bool has_errors(const list_t *list);
        // Every error reported so far, kept, refused (AQ31) or dropped, whatever `finish` makes of a warning: a count a
        // reader compares before and after a part of the work, to know whether that part reported one.
        uint32_t errors_reported(const list_t *list);
        // Whether E9905 was reported, so nothing reported from now on is seen: work whose reports alone would be read
        // may end (AQ595).
        bool closed(const list_t *list);
        bool out_of_memory(const list_t *list); // an allocation was refused, so diagnostics may be missing
        void destroy(list_t *list);

        // ---- rendering (render_text.cpp, render_json.cpp) -----------------------------------------------------------

        // Text for people: a header with the file, line, column, severity, code and message; the source line with
        // carets under the range; each label the same way; then the notes and the fixes. Not normative.
        [[nodiscard]] bool render_text(const list_t *list, const source::registry_t *registry, core::string_builder_t *out);
        // JSON in exactly the README's shape and layout, with its version (docs/language README, "Diagnostics").
        [[nodiscard]] bool render_json(const list_t *list, const source::registry_t *registry, core::string_builder_t *out);
    } // namespace diagnostics
} // namespace pyco_script
