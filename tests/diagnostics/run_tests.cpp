// tests/diagnostics/run_tests.cpp - pyco-diagnostics-tests: the code table against docs/language/diagnostics.md, the
// list's reporting and finishing, and the text and JSON renderers, the JSON against the docs/language README's own
// example. The documents are read from PYCO_DOCS_DIRECTORY, which CMake sets.
//
// `pyco-diagnostics-tests --deliberate-overlapping-edits` gives one fix two overlapping edits, which the builder's
// assert refuses; a ctest entry runs it under lldb.

#include "test/test.h"

#include <pyco/src/diagnostics/diagnostics.h>

#include <stdio.h>
#include <string.h>

using namespace pyco;

#if !defined(PYCO_DOCS_DIRECTORY)
#error "PYCO_DOCS_DIRECTORY must name docs/language (tests/CMakeLists.txt)"
#endif

// A whole file in an array the caller destroys; false when it can't be read.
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

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// ---- codes ----------------------------------------------------------------------------------------------------------

static void codes_match_the_catalogue(test::context_t *context)
{
    // diagnostics.md's tables, row by row: `| E0201 | meaning ...`. A row whose meaning begins "Retired" is a retired
    // code, which the table must not have; every other row's code must be in the table, and every table code in the
    // catalogue (plans/003 01 R3).
    core::array_t<char> catalogue = {.allocator = context->allocator};
    PYCO_REQUIRE(context, _read_file("diagnostics.md", &catalogue));
    core::array_t<diagnostics::code_t> listed = {.allocator = context->allocator};
    uint32_t retired_count = 0;
    bool all_known = true;
    bool none_retired = true;
    for (uint32_t at = 0; at < catalogue.count;)
    {
        uint32_t end = at;
        while (end < catalogue.count && catalogue.data[end] != '\n')
        {
            end++;
        }
        core::string_view_t line = {.data = catalogue.data + at, .length = end - at};
        at = end + 1;
        if (line.length < 10 || line.data[0] != '|' || line.data[1] != ' ' || (line.data[2] != 'E' && line.data[2] != 'W') || line.data[7] != ' ')
        {
            continue;
        }
        core::string_view_t text = core::slice(line, 2, 7);
        bool digits = true;
        for (uint32_t index = 1; index < 5; index++)
        {
            digits = digits && text.data[index] >= '0' && text.data[index] <= '9';
        }
        if (!digits)
        {
            continue;
        }
        diagnostics::code_t code = diagnostics::code_t::none;
        bool known = diagnostics::code_from_text(text, &code);
        if (core::starts_with(core::slice(line, 8, line.length), core::text("| Retired")))
        {
            retired_count++;
            none_retired = none_retired && !known;
            continue;
        }
        all_known = all_known && known;
        if (!known)
        {
            test::_check(context, false, __FILE__, __LINE__, "a catalogue code the table does not have");
        }
        else
        {
            PYCO_REQUIRE(context, core::push(&listed, code));
        }
    }
    PYCO_CHECK(context, all_known && none_retired && retired_count == 1);
    // The reverse: every table code is a catalogue row, once.
    bool all_listed = true;
    for (uint32_t index = 0; index < diagnostics::code_count(); index++)
    {
        diagnostics::code_t code = diagnostics::code_at(index);
        uint32_t seen = 0;
        for (uint32_t row = 0; row < listed.count; row++)
        {
            seen += listed.data[row] == code;
        }
        all_listed = all_listed && seen == 1;
    }
    PYCO_CHECK(context, all_listed && listed.count == diagnostics::code_count());
    core::destroy(&listed);
    core::destroy(&catalogue);
}

static void codes_give_their_text_severity_and_pattern(test::context_t *context)
{
    diagnostics::code_t code = diagnostics::code_t::none;
    PYCO_REQUIRE(context, diagnostics::code_from_text(core::text("E0201"), &code));
    PYCO_CHECK(context, code == diagnostics::code_t::e0201);
    PYCO_CHECK(context, _is(diagnostics::code_text(code), "E0201"));
    PYCO_CHECK(context, diagnostics::code_severity(code) == diagnostics::severity_t::error);
    PYCO_CHECK(context, _is(diagnostics::code_pattern(code), "`{0}` is already declared"));
    PYCO_CHECK_EQUAL(context, diagnostics::code_argument_count(code), 1u);
    PYCO_CHECK(context, diagnostics::code_severity(diagnostics::code_t::w0201) == diagnostics::severity_t::warning);
    PYCO_CHECK_EQUAL(context, diagnostics::code_argument_count(diagnostics::code_t::e0121), 2u);
    PYCO_CHECK_EQUAL(context, diagnostics::code_argument_count(diagnostics::code_t::e0124), 0u); // `{{` is a brace
    PYCO_CHECK(context, !diagnostics::code_from_text(core::text("E0602"), &code));               // retired
    PYCO_CHECK(context, !diagnostics::code_from_text(core::text("E9999"), &code));
}

// ---- reporting and finishing ----------------------------------------------------------------------------------------

// 02's shadowing example, which the README's JSON example is "for", saved as player.pyco.
static const char SHADOWING[] = "main :: function() int {\n"
                                "    count := 1\n"
                                "    if count > 0 {\n"
                                "        count := 2   # expect error E0201 at \"count\"\n"
                                "    }\n"
                                "    return count\n"
                                "}\n";

static source::range_t _range(const source::registry_t *registry, uint32_t file, uint32_t start, uint32_t end)
{
    return {.start = source::location(registry, file, start), .end = source::location(registry, file, end)};
}

// The README's diagnostic: E0201 at the second `count`, a label at the first, a note, and a manual fix with one edit.
static bool _report_shadowing(diagnostics::list_t *list, const source::registry_t *registry, uint32_t file)
{
    return diagnostics::report(list, diagnostics::code_t::e0201, _range(registry, file, 67, 72), core::text("count")) &&
           diagnostics::label(list, _range(registry, file, 29, 34), core::text("first declared here")) &&
           diagnostics::note(list, core::text("Pyco does not allow a name to be declared again while it is visible.")) &&
           diagnostics::fix(list, diagnostics::applicability_t::manual, core::text("assign to the existing `count` instead")) &&
           diagnostics::edit(list, _range(registry, file, 73, 75), core::text("="));
}

static void a_report_formats_its_pattern(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_REQUIRE(context, _report_shadowing(&list, &registry, file));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0121, _range(&registry, file, 0, 4), core::text("`)`"), core::text("`{`")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0115, _range(&registry, file, 0, 1)));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    PYCO_REQUIRE(context, diagnostics::count(&list) == 3);
    diagnostics::diagnostic_t first = diagnostics::diagnostic(&list, 0);
    diagnostics::diagnostic_t second = diagnostics::diagnostic(&list, 1);
    diagnostics::diagnostic_t third = diagnostics::diagnostic(&list, 2);
    // At one position, emission order decides: E0121 then E0115, both at offset 0, before E0201 at offset 67.
    PYCO_CHECK(context, second.code == diagnostics::code_t::e0115 && third.code == diagnostics::code_t::e0201);
    PYCO_CHECK(context, _is(first.message, "expected `)`, found `{`"));
    PYCO_CHECK(context, _is(second.message, "`}` closes no interpolation")); // `}}` is one brace
    PYCO_CHECK(context, _is(third.message, "`count` is already declared"));
    PYCO_CHECK(context, third.labels.count == 1 && _is(third.labels.data[0].message, "first declared here"));
    PYCO_CHECK(context, third.notes.count == 1 && third.fixes.count == 1 && third.fixes.data[0].edits.count == 1);
    PYCO_CHECK(context, first.labels.count == 0 && first.notes.count == 0 && first.fixes.count == 0);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void additions_need_a_kept_report(test::context_t *context)
{
    // A label, note or fix with no report before it has nothing to go on, and an edit needs a fix.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("abc"), 0, &file) == source::add_result_t::added);
    PYCO_CHECK(context, !diagnostics::label(&list, _range(&registry, file, 0, 1), core::text("x")));
    PYCO_CHECK(context, !diagnostics::note(&list, core::text("x")));
    PYCO_CHECK(context, !diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("x")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, file, 0, 1)));
    PYCO_CHECK(context, !diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("")));
    PYCO_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("remove it")));
    PYCO_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("")));
    PYCO_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 2, 3), core::text("z")));
    // A second fix starts its own edits.
    PYCO_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::manual, core::text("or this")));
    PYCO_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 1, 1), core::text("y")));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, 0);
    PYCO_REQUIRE(context, shown.fixes.count == 2);
    PYCO_CHECK(context, shown.fixes.data[0].edits.count == 2 && _is(shown.fixes.data[0].edits.data[1].replacement, "z"));
    PYCO_CHECK(context, shown.fixes.data[1].edits.count == 1 && _is(shown.fixes.data[1].edits.data[0].replacement, "y"));
    PYCO_CHECK(context, shown.fixes.data[0].applicability == diagnostics::applicability_t::machine);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void finish_orders_by_path_then_position_then_emission(test::context_t *context)
{
    // Files registered out of path order, and reports out of position order: the final order is a.pyco's first, by
    // path, then each file's by start, then by emission at one start.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t b = 0;
    uint32_t a = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("b.pyco"), core::text("0123456789"), 0, &b) == source::add_result_t::added);
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("0123456789"), 0, &a) == source::add_result_t::added);
    struct report_t
    {
        uint32_t file;
        uint32_t offset;
        diagnostics::code_t code;
    };
    const report_t reports[] = {
        {b, 5, diagnostics::code_t::e0106},
        {a, 7, diagnostics::code_t::e0106},
        {b, 1, diagnostics::code_t::e0106},
        {a, 7, diagnostics::code_t::e0123},
        {a, 2, diagnostics::code_t::e0106},
    };
    for (const report_t &item : reports)
    {
        PYCO_REQUIRE(context, diagnostics::report(&list, item.code, _range(&registry, item.file, item.offset, item.offset + 1)));
    }
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    const report_t expected[] = {
        {a, 2, diagnostics::code_t::e0106},
        {a, 7, diagnostics::code_t::e0106}, // emitted before the E0123 at the same start
        {a, 7, diagnostics::code_t::e0123},
        {b, 1, diagnostics::code_t::e0106},
        {b, 5, diagnostics::code_t::e0106},
    };
    PYCO_REQUIRE(context, diagnostics::count(&list) == PYCO_COUNT_OF(expected));
    bool ordered = true;
    for (uint32_t index = 0; index < PYCO_COUNT_OF(expected); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, index);
        source::position_t position = source::position(&registry, shown.range.start);
        ordered = ordered && position.file == expected[index].file && position.offset == expected[index].offset && shown.code == expected[index].code;
    }
    PYCO_CHECK(context, ordered);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void warnings_go_when_an_error_remains(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("0123456789"), 0, &file) == source::add_result_t::added);
    // Warnings alone stay; with an error they go.
    diagnostics::list_t warnings = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&warnings, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_REQUIRE(context, diagnostics::finish(&warnings, &registry));
    PYCO_CHECK(context, diagnostics::count(&warnings) == 1 && !diagnostics::has_errors(&warnings));
    PYCO_CHECK(context, diagnostics::diagnostic(&warnings, 0).severity == diagnostics::severity_t::warning);
    diagnostics::list_t mixed = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&mixed, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_REQUIRE(context, diagnostics::report(&mixed, diagnostics::code_t::e0106, _range(&registry, file, 5, 6)));
    PYCO_REQUIRE(context, diagnostics::finish(&mixed, &registry));
    PYCO_CHECK(context, diagnostics::count(&mixed) == 1 && diagnostics::diagnostic(&mixed, 0).code == diagnostics::code_t::e0106);
    // Treated as errors, warnings stay, with their W code and the severity `error`.
    diagnostics::list_t strict = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&strict, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_REQUIRE(context, diagnostics::report(&strict, diagnostics::code_t::e0106, _range(&registry, file, 5, 6)));
    PYCO_REQUIRE(context, diagnostics::finish(&strict, &registry, {.warnings_as_errors = true}));
    PYCO_REQUIRE(context, diagnostics::count(&strict) == 2);
    diagnostics::diagnostic_t treated = diagnostics::diagnostic(&strict, 0);
    PYCO_CHECK(context, treated.code == diagnostics::code_t::w0201 && treated.severity == diagnostics::severity_t::error);
    diagnostics::destroy(&warnings);
    diagnostics::destroy(&mixed);
    diagnostics::destroy(&strict);
    source::destroy(&registry);
}

static void warnings_go_only_where_their_module_has_an_error(test::context_t *context)
{
    // "A module that has an error reports no warnings" is about the module (AC1): an error in one module leaves another
    // module's warnings, and drops those of every file of its own. A diagnostic with no location is in no module.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t alpha = 0;
    uint32_t zeta = 0;
    uint32_t first_part = 0;
    uint32_t second_part = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("alpha.pyco"), core::text("0123456789"), 1, &alpha) == source::add_result_t::added);
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("zeta.pyco"), core::text("0123456789"), 2, &zeta) == source::add_result_t::added);
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("parts/one.pyco"), core::text("0123456789"), 3, &first_part) == source::add_result_t::added);
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("parts/two.pyco"), core::text("0123456789"), 3, &second_part) == source::add_result_t::added);
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, _range(&registry, alpha, 1, 2), core::text("kept")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0201, _range(&registry, zeta, 1, 2), core::text("error")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, first_part, 1, 2)));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, _range(&registry, second_part, 1, 2), core::text("dropped")));
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, source::range_t{}, core::text("nowhere")));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    // Kept: the no-location warning (first in the order), alpha's warning, zeta's error and parts/one's error.
    PYCO_REQUIRE(context, diagnostics::count(&list) == 4);
    PYCO_CHECK(context, diagnostics::diagnostic(&list, 0).code == diagnostics::code_t::w0201 && _is(diagnostics::diagnostic(&list, 0).message, "`nowhere` is never used"));
    PYCO_CHECK(context, diagnostics::diagnostic(&list, 1).code == diagnostics::code_t::w0201 && _is(diagnostics::diagnostic(&list, 1).message, "`kept` is never used"));
    PYCO_CHECK(context, diagnostics::diagnostic(&list, 2).code == diagnostics::code_t::e0106); // parts/one.pyco, before zeta by path
    PYCO_CHECK(context, diagnostics::diagnostic(&list, 3).code == diagnostics::code_t::e0201);
    // An error with no location drops nothing.
    diagnostics::list_t nowhere = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&nowhere, diagnostics::code_t::e9905, source::range_t{}));
    PYCO_REQUIRE(context, diagnostics::report(&nowhere, diagnostics::code_t::w0201, _range(&registry, alpha, 1, 2), core::text("kept")));
    PYCO_REQUIRE(context, diagnostics::finish(&nowhere, &registry));
    PYCO_CHECK_EQUAL(context, diagnostics::count(&nowhere), 2u);
    diagnostics::destroy(&list);
    diagnostics::destroy(&nowhere);
    source::destroy(&registry);
}

static void the_report_past_the_limit_is_e9905(test::context_t *context)
{
    // 10,002 reports, each at its own offset: the first 10,000 kept as they were, the 10,001st replaced by E9905 at
    // its own range, the 10,002nd dropped.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    const uint32_t size = 2 * (diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 2); // two bytes for each report
    char *text = static_cast<char *>(core::allocate(context->allocator, size, 1));
    PYCO_REQUIRE(context, text != nullptr);
    memset(text, '$', size);
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("many.pyco"), {.data = text, .length = size}, 0, &file) == source::add_result_t::added);
    bool kept = true;
    for (uint32_t index = 0; index < diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 2; index++)
    {
        kept = kept && diagnostics::report(&list, diagnostics::code_t::e0105, _range(&registry, file, 2 * index, 2 * index + 1), core::text("$"));
        // A note goes on every report kept as it was made, and nowhere from the limit on: not on E9905, which is not
        // what the caller reported, and not on the reports dropped after it.
        bool noted = diagnostics::note(&list, core::text("a note"));
        kept = kept && noted == (index < diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    }
    PYCO_CHECK(context, kept);
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    PYCO_REQUIRE(context, diagnostics::count(&list) == diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1);
    diagnostics::diagnostic_t last_kept = diagnostics::diagnostic(&list, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT - 1);
    diagnostics::diagnostic_t limit = diagnostics::diagnostic(&list, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    PYCO_CHECK(context, last_kept.code == diagnostics::code_t::e0105 && source::position(&registry, last_kept.range.start).offset == 2 * (diagnostics::DIAGNOSTIC_MAXIMUM_COUNT - 1));
    PYCO_CHECK(context, limit.code == diagnostics::code_t::e9905 && source::position(&registry, limit.range.start).offset == 2 * diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    PYCO_CHECK(context, limit.notes.count == 0 && last_kept.notes.count == 1);
    diagnostics::destroy(&list);
    source::destroy(&registry);
    core::free(context->allocator, text, size, 1);
}

static void list_refusal_changes_nothing(test::context_t *context)
{
    bool clean = true;
    uint64_t fail_at = 1;
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    for (; fail_at < 80; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        diagnostics::list_t list = {.allocator = core::allocator_of(&tracking)};
        bool refused = false;
        for (uint32_t round = 0; round < 40; round++)
        {
            uint32_t entries = list._entries.count;
            uint32_t labels = list._labels.count;
            if (_report_shadowing(&list, &registry, file))
            {
                continue;
            }
            refused = true;
            // Whatever was refused added nothing: the report's entry is there only if the report itself was kept, and
            // each part added before the refusal is the report's own.
            clean = clean && (list._entries.count == entries || list._entries.count == entries + 1) && list._labels.count <= labels + 1;
            clean = clean && diagnostics::out_of_memory(&list);
        }
        diagnostics::destroy(&list);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_CHECK(context, clean && fail_at > 3 && fail_at < 80);
    source::destroy(&registry);
}

// ---- rendering ------------------------------------------------------------------------------------------------------

// The README's ```json block, the one example of its "Diagnostics" section, with the line ending that ends the output.
static bool _readme_json(core::array_t<char> *readme, core::string_view_t *json)
{
    core::string_view_t whole = {.data = readme->data, .length = readme->count};
    uint32_t start = 0;
    uint32_t end = 0;
    if (!core::find(whole, core::text("```json\n"), &start))
    {
        return false;
    }
    start += 8;
    if (!core::find(core::slice(whole, start, whole.length), core::text("\n```"), &end))
    {
        return false;
    }
    *json = {.data = whole.data + start, .length = end + 1};
    return true;
}

static void json_is_the_readmes_example(test::context_t *context)
{
    core::array_t<char> readme = {.allocator = context->allocator};
    PYCO_REQUIRE(context, _read_file("README.md", &readme));
    core::string_view_t expected = {};
    PYCO_REQUIRE(context, _readme_json(&readme, &expected));
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_REQUIRE(context, _report_shadowing(&list, &registry, file));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t json = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, diagnostics::render_json(&list, &registry, &json));
    bool same = core::equal(core::view(&json), expected);
    PYCO_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\nexpected:\n%.*s\n", static_cast<int>(json.bytes.count), json.bytes.data, static_cast<int>(expected.length), expected.data);
    }
    core::destroy(&json);
    diagnostics::destroy(&list);
    source::destroy(&registry);
    core::destroy(&readme);
}

static void json_escapes_and_lays_out_every_field(test::context_t *context)
{
    // No diagnostics; then one with no labels or fixes, two notes, and a message that needs every kind of escape.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("dir/a \"b\".pyco"), core::text("x\n"), 0, &file) == source::add_result_t::added);
    diagnostics::list_t empty = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::finish(&empty, &registry));
    core::string_builder_t json = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, diagnostics::render_json(&empty, &registry, &json));
    PYCO_CHECK(context, _is(core::view(&json), "{\n  \"version\": 1,\n  \"diagnostics\": []\n}\n"));
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0105, _range(&registry, file, 0, 1), core::text("q\"\\\n\t\x01\x1B\xFF\xC3\xA9")));
    PYCO_REQUIRE(context, diagnostics::note(&list, core::text("one")));
    PYCO_REQUIRE(context, diagnostics::note(&list, core::text("two")));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::clear(&json);
    PYCO_REQUIRE(context, diagnostics::render_json(&list, &registry, &json));
    const char *expected = "{\n"
                           "  \"version\": 1,\n"
                           "  \"diagnostics\": [\n"
                           "    {\n"
                           "      \"code\": \"E0105\",\n"
                           "      \"severity\": \"error\",\n"
                           "      \"message\": \"`q\\\"\\\\\\n\\t\\u0001\\u001b\\ufffd\xC3\xA9` starts no token\",\n"
                           "      \"file\": \"dir/a \\\"b\\\".pyco\",\n"
                           "      \"range\": {\n"
                           "        \"start\": { \"offset\": 0, \"line\": 1, \"column\": 1 },\n"
                           "        \"end\": { \"offset\": 1, \"line\": 1, \"column\": 2 }\n"
                           "      },\n"
                           "      \"labels\": [],\n"
                           "      \"notes\": [\"one\", \"two\"],\n"
                           "      \"fixes\": []\n"
                           "    }\n"
                           "  ]\n"
                           "}\n";
    bool same = _is(core::view(&json), expected);
    PYCO_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\n", static_cast<int>(json.bytes.count), json.bytes.data);
    }
    core::destroy(&json);
    diagnostics::destroy(&empty);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void text_shows_the_source_and_carets(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    uint32_t tabbed = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("tabbed.pyco"), core::text("\tx\xFF := y"), 0, &tabbed) == source::add_result_t::added);
    PYCO_REQUIRE(context, _report_shadowing(&list, &registry, file));
    // A tab before the range stays a tab under it; the invalid byte shows as U+FFFD and counts one column.
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, tabbed, 4, 6)));
    PYCO_REQUIRE(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("fix both")));
    PYCO_REQUIRE(context, diagnostics::edit(&list, _range(&registry, tabbed, 0, 0), core::text("a\tb\n")));
    PYCO_REQUIRE(context, diagnostics::edit(&list, _range(&registry, tabbed, 7, 8), core::text("")));
    // At the end of a file: one caret after the last character.
    PYCO_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0121, {.start = source::end_of(&registry, tabbed), .end = source::end_of(&registry, tabbed)}, core::text("`}`"), core::text("the end")));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, diagnostics::render_text(&list, &registry, &text));
    const char *expected = "player.pyco:4:9: error E0201: `count` is already declared\n"
                           " 4 |         count := 2   # expect error E0201 at \"count\"\n"
                           "   |         ^^^^^\n"
                           "player.pyco:2:5: note: first declared here\n"
                           " 2 |     count := 1\n"
                           "   |     ^^^^^\n"
                           "note: Pyco does not allow a name to be declared again while it is visible.\n"
                           "fix (manual): assign to the existing `count` instead\n"
                           "  player.pyco:4:15: replace `:=` with `=`\n"
                           "tabbed.pyco:1:5: error E0106: `;` does not end a statement in Pyco: a line ending does\n"
                           " 1 | \tx\xEF\xBF\xBD := y\n"
                           "   | \t   ^^\n"
                           "fix (machine): fix both\n"
                           "  tabbed.pyco:1:1: insert `a\\tb\\n`\n"
                           "  tabbed.pyco:1:8: remove `y`\n"
                           "tabbed.pyco:1:9: error E0121: expected `}`, found the end\n"
                           " 1 | \tx\xEF\xBF\xBD := y\n"
                           "   | \t       ^\n";
    bool same = _is(core::view(&text), expected);
    PYCO_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\n", static_cast<int>(text.bytes.count), text.bytes.data);
    }
    core::destroy(&text);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void renderer_refusal_leaves_the_output_as_it_was(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_REQUIRE(context, _report_shadowing(&list, &registry, file));
    PYCO_REQUIRE(context, diagnostics::finish(&list, &registry));
    // Each renderer under a refusal sweep: refused, the builder holds only what it held before.
    bool clean = true;
    uint32_t sweeps = 0;
    for (uint32_t renderer = 0; renderer < 2; renderer++)
    {
        uint64_t fail_at = 2; // allocation 1 is the builder's own text before the render
        for (; fail_at < 20; fail_at++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
            core::string_builder_t out = {.bytes = {.allocator = core::allocator_of(&tracking)}};
            bool before = core::append(&out, core::text("before "));
            bool rendered = renderer == 0 ? diagnostics::render_text(&list, &registry, &out) : diagnostics::render_json(&list, &registry, &out);
            clean = clean && before && (rendered || _is(core::view(&out), "before "));
            core::destroy(&out);
            clean = clean && core::live_count(&tracking) == 0;
            core::destroy(&tracking);
            if (rendered)
            {
                break;
            }
        }
        sweeps += fail_at > 2 && fail_at < 20;
    }
    PYCO_CHECK(context, clean && sweeps == 2);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

// What `--deliberate-overlapping-edits` runs: one fix with two edits over the same bytes. The return is reached only
// in a build with asserts off.
static int32_t _deliberate_overlapping_edits()
{
    source::registry_t registry = {};
    diagnostics::list_t list = {};
    uint32_t file = 0;
    source::add_file(&registry, core::text("overlap.pyco"), core::text("abcdef"), 0, &file);
    diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, file, 1, 2));
    diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("two edits"));
    diagnostics::edit(&list, _range(&registry, file, 1, 4), core::text("x"));
    diagnostics::edit(&list, _range(&registry, file, 3, 5), core::text("y"));
    diagnostics::destroy(&list);
    source::destroy(&registry);
    return 0;
}

static const test::case_t CASES[] = {
    {"codes_match_the_catalogue", codes_match_the_catalogue},
    {"codes_give_their_text_severity_and_pattern", codes_give_their_text_severity_and_pattern},
    {"a_report_formats_its_pattern", a_report_formats_its_pattern},
    {"additions_need_a_kept_report", additions_need_a_kept_report},
    {"finish_orders_by_path_then_position_then_emission", finish_orders_by_path_then_position_then_emission},
    {"warnings_go_when_an_error_remains", warnings_go_when_an_error_remains},
    {"warnings_go_only_where_their_module_has_an_error", warnings_go_only_where_their_module_has_an_error},
    {"the_report_past_the_limit_is_e9905", the_report_past_the_limit_is_e9905},
    {"list_refusal_changes_nothing", list_refusal_changes_nothing},
    {"json_is_the_readmes_example", json_is_the_readmes_example},
    {"json_escapes_and_lays_out_every_field", json_escapes_and_lays_out_every_field},
    {"text_shows_the_source_and_carets", text_shows_the_source_and_carets},
    {"renderer_refusal_leaves_the_output_as_it_was", renderer_refusal_leaves_the_output_as_it_was},
};

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-overlapping-edits") == 0)
    {
        return _deliberate_overlapping_edits();
    }
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
