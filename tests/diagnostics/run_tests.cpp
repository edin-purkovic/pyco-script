// tests/diagnostics/run_tests.cpp - pyco-script-diagnostics-tests: the code table, the list's reporting and finishing,
// and the text and JSON renderers. The code table against the catalogue and the JSON against the README's own example
// are the spec suite's, which reads docs/language (tests/spec/, plans/003 03 R6).
//
// `pyco-script-diagnostics-tests --deliberate-overlapping-edits` gives one fix two overlapping edits, which the
// builder's assert refuses; a ctest entry runs it under lldb.

#include "test/test.h"

#include <pyco-script/src/diagnostics/diagnostics.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// ---- codes ----------------------------------------------------------------------------------------------------------

static void codes_give_their_text_severity_and_pattern(test::context_t *context)
{
    diagnostics::code_t code = diagnostics::code_t::none;
    PYCO_SCRIPT_REQUIRE(context, diagnostics::code_from_text(core::text("E0201"), &code));
    PYCO_SCRIPT_CHECK(context, code == diagnostics::code_t::e0201);
    PYCO_SCRIPT_CHECK(context, _is(diagnostics::code_text(code), "E0201"));
    PYCO_SCRIPT_CHECK(context, diagnostics::code_severity(code) == diagnostics::severity_t::error);
    PYCO_SCRIPT_CHECK(context, _is(diagnostics::code_pattern(code), "`{0}` is already declared"));
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::code_argument_count(code), 1u);
    PYCO_SCRIPT_CHECK(context, diagnostics::code_severity(diagnostics::code_t::w0201) == diagnostics::severity_t::warning);
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::code_argument_count(diagnostics::code_t::e0121), 2u);
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::code_argument_count(diagnostics::code_t::e0124), 0u); // `{{` is a brace
    PYCO_SCRIPT_CHECK(context, !diagnostics::code_from_text(core::text("E0602"), &code));               // retired
    PYCO_SCRIPT_CHECK(context, !diagnostics::code_from_text(core::text("E9999"), &code));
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
           diagnostics::note(list, core::text("Pyco Script does not allow a name to be declared again while it is visible.")) &&
           diagnostics::fix(list, diagnostics::applicability_t::manual, core::text("assign to the existing `count` instead")) &&
           diagnostics::edit(list, _range(registry, file, 73, 75), core::text("="));
}

static void a_report_formats_its_pattern(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, _report_shadowing(&list, &registry, file));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0121, _range(&registry, file, 0, 4), core::text("`)`"), core::text("`{`")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0115, _range(&registry, file, 0, 1)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::count(&list) == 3);
    diagnostics::diagnostic_t first = diagnostics::diagnostic(&list, 0);
    diagnostics::diagnostic_t second = diagnostics::diagnostic(&list, 1);
    diagnostics::diagnostic_t third = diagnostics::diagnostic(&list, 2);
    // At one position, emission order decides: E0121 then E0115, both at offset 0, before E0201 at offset 67.
    PYCO_SCRIPT_CHECK(context, second.code == diagnostics::code_t::e0115 && third.code == diagnostics::code_t::e0201);
    PYCO_SCRIPT_CHECK(context, _is(first.message, "expected `)`, found `{`"));
    PYCO_SCRIPT_CHECK(context, _is(second.message, "`}` closes no interpolation")); // `}}` is one brace
    PYCO_SCRIPT_CHECK(context, _is(third.message, "`count` is already declared"));
    PYCO_SCRIPT_CHECK(context, third.labels.count == 1 && _is(third.labels.data[0].message, "first declared here"));
    PYCO_SCRIPT_CHECK(context, third.notes.count == 1 && third.fixes.count == 1 && third.fixes.data[0].edits.count == 1);
    PYCO_SCRIPT_CHECK(context, first.labels.count == 0 && first.notes.count == 0 && first.fixes.count == 0);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void additions_need_a_kept_report(test::context_t *context)
{
    // A label, note or fix with no report before it has nothing to go on, and an edit needs a fix.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("abc"), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_CHECK(context, !diagnostics::label(&list, _range(&registry, file, 0, 1), core::text("x")));
    PYCO_SCRIPT_CHECK(context, !diagnostics::note(&list, core::text("x")));
    PYCO_SCRIPT_CHECK(context, !diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("x")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, file, 0, 1)));
    PYCO_SCRIPT_CHECK(context, !diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("")));
    PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("remove it")));
    PYCO_SCRIPT_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("")));
    PYCO_SCRIPT_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 2, 3), core::text("z")));
    // A second fix starts its own edits.
    PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::manual, core::text("or this")));
    PYCO_SCRIPT_CHECK(context, diagnostics::edit(&list, _range(&registry, file, 1, 1), core::text("y")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, 0);
    PYCO_SCRIPT_REQUIRE(context, shown.fixes.count == 2);
    PYCO_SCRIPT_CHECK(context, shown.fixes.data[0].edits.count == 2 && _is(shown.fixes.data[0].edits.data[1].replacement, "z"));
    PYCO_SCRIPT_CHECK(context, shown.fixes.data[1].edits.count == 1 && _is(shown.fixes.data[1].edits.data[0].replacement, "y"));
    PYCO_SCRIPT_CHECK(context, shown.fixes.data[0].applicability == diagnostics::applicability_t::machine);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void a_fix_writes_only_what_a_source_can_hold(test::context_t *context)
{
    // Once a source with invalid bytes was reported (E0101), a fix that would write some, or a name the lexer spelled
    // `\xFF` for them, is taken back whole, its edits before that one with it, and the fixes around it stand (AQ696).
    // With no E0101 the same characters are a string's own.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("abcdef"), 0, &file) == source::add_result_t::added);
    const core::string_view_t KEPT[] = {core::text("na\xC3\xAFve"), core::text("\"\\x7F\""), core::text("\\xF"), core::text("\\xFG"), core::text("\\x8a"), core::text("")};
    const core::string_view_t LEFT_OUT[] = {core::text("lo\xFFw"), core::text("lo\\xFFw"), core::text("\\x80"), core::text("a(\\xC3"), core::text("\xC3")};
    for (uint32_t pass = 0; pass < 2; pass++)
    {
        for (core::string_view_t text : KEPT)
        {
            PYCO_SCRIPT_CHECK(context, diagnostics::writable(&list, text));
        }
        for (core::string_view_t text : LEFT_OUT)
        {
            PYCO_SCRIPT_CHECK(context, diagnostics::writable(&list, text) == (pass == 0));
        }
        PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, pass == 0 ? diagnostics::code_t::e0101 : diagnostics::code_t::e0106, _range(&registry, file, pass, pass + 1)));
    }
    for (core::string_view_t text : LEFT_OUT)
    {
        PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("before")) && diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("b")));
        PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("taken back")) && diagnostics::edit(&list, _range(&registry, file, 0, 1), core::text("c")));
        PYCO_SCRIPT_CHECK(context, !diagnostics::edit(&list, _range(&registry, file, 2, 3), text) && !diagnostics::edit(&list, _range(&registry, file, 4, 5), core::text("d")));
    }
    PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::manual, core::text("after")) && diagnostics::edit(&list, _range(&registry, file, 3, 4), core::text("e")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry) && diagnostics::count(&list) == 2);
    core::view_t<const diagnostics::fix_t> fixes = diagnostics::diagnostic(&list, 1).fixes;
    PYCO_SCRIPT_REQUIRE(context, fixes.count == PYCO_SCRIPT_COUNT_OF(LEFT_OUT) + 1);
    for (uint32_t index = 0; index < fixes.count; index++)
    {
        bool last = index + 1 == fixes.count;
        PYCO_SCRIPT_CHECK(context, _is(fixes.data[index].message, last ? "after" : "before") && fixes.data[index].edits.count == 1 && _is(fixes.data[index].edits.data[0].replacement, last ? "e" : "b"));
    }
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void its_words_spell_an_invalid_byte(test::context_t *context)
{
    // A message, a label, a note and a fix quote a source whose bytes may not be UTF-8: each such byte is `\xFF` in
    // them, as in a name the compiler writes (01, AQ697), so a host that reads the list reads UTF-8. The list's
    // length limit counts them as they are written.
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("f\xFFlags"), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0202, _range(&registry, file, 0, 6), core::text("f\xFFlags")));
    PYCO_SCRIPT_CHECK(context, diagnostics::label(&list, _range(&registry, file, 0, 1), core::text("\xC3")) && diagnostics::note(&list, core::text("na\xC3\xAFve \xE2\x82")));
    PYCO_SCRIPT_CHECK(context, diagnostics::fix(&list, diagnostics::applicability_t::manual, core::text("drop \x80")) && diagnostics::edit(&list, _range(&registry, file, 1, 2), core::text("")));
    PYCO_SCRIPT_CHECK(context, list._text_length == core::text("`f\\xFFlags` is not declared").length + 4 + 15 + 9);
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry) && diagnostics::count(&list) == 1);
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, 0);
    PYCO_SCRIPT_CHECK(context, _is(shown.message, "`f\\xFFlags` is not declared"));
    PYCO_SCRIPT_CHECK(context, shown.labels.count == 1 && _is(shown.labels.data[0].message, "\\xC3"));
    PYCO_SCRIPT_CHECK(context, shown.notes.count == 1 && _is(shown.notes.data[0], "na\xC3\xAFve \\xE2\\x82"));
    PYCO_SCRIPT_CHECK(context, shown.fixes.count == 1 && _is(shown.fixes.data[0].message, "drop \\x80"));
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
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("b.pyco"), core::text("0123456789"), 0, &b) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("0123456789"), 0, &a) == source::add_result_t::added);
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
        PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, item.code, _range(&registry, item.file, item.offset, item.offset + 1)));
    }
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    const report_t expected[] = {
        {a, 2, diagnostics::code_t::e0106},
        {a, 7, diagnostics::code_t::e0106}, // emitted before the E0123 at the same start
        {a, 7, diagnostics::code_t::e0123},
        {b, 1, diagnostics::code_t::e0106},
        {b, 5, diagnostics::code_t::e0106},
    };
    PYCO_SCRIPT_REQUIRE(context, diagnostics::count(&list) == PYCO_SCRIPT_COUNT_OF(expected));
    bool ordered = true;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(expected); index++)
    {
        diagnostics::diagnostic_t shown = diagnostics::diagnostic(&list, index);
        source::position_t position = source::position(&registry, shown.range.start);
        ordered = ordered && position.file == expected[index].file && position.offset == expected[index].offset && shown.code == expected[index].code;
    }
    PYCO_SCRIPT_CHECK(context, ordered);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void warnings_go_when_an_error_remains(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("a.pyco"), core::text("0123456789"), 0, &file) == source::add_result_t::added);
    // Warnings alone stay; with an error they go.
    diagnostics::list_t warnings = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&warnings, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&warnings, &registry));
    PYCO_SCRIPT_CHECK(context, diagnostics::count(&warnings) == 1 && !diagnostics::has_errors(&warnings));
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&warnings, 0).severity == diagnostics::severity_t::warning);
    diagnostics::list_t mixed = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&mixed, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&mixed, diagnostics::code_t::e0106, _range(&registry, file, 5, 6)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&mixed, &registry));
    PYCO_SCRIPT_CHECK(context, diagnostics::count(&mixed) == 1 && diagnostics::diagnostic(&mixed, 0).code == diagnostics::code_t::e0106);
    // Treated as errors, warnings stay, with their W code and the severity `error`.
    diagnostics::list_t strict = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&strict, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("unused")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&strict, diagnostics::code_t::e0106, _range(&registry, file, 5, 6)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&strict, &registry, {.warnings_as_errors = true}));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::count(&strict) == 2);
    diagnostics::diagnostic_t treated = diagnostics::diagnostic(&strict, 0);
    PYCO_SCRIPT_CHECK(context, treated.code == diagnostics::code_t::w0201 && treated.severity == diagnostics::severity_t::error);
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
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("alpha.pyco"), core::text("0123456789"), 1, &alpha) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("zeta.pyco"), core::text("0123456789"), 2, &zeta) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("parts/one.pyco"), core::text("0123456789"), 3, &first_part) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("parts/two.pyco"), core::text("0123456789"), 3, &second_part) == source::add_result_t::added);
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, _range(&registry, alpha, 1, 2), core::text("kept")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0201, _range(&registry, zeta, 1, 2), core::text("error")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, first_part, 1, 2)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, _range(&registry, second_part, 1, 2), core::text("dropped")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::w0201, source::range_t{}, core::text("nowhere")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    // Kept: the no-location warning (first in the order), alpha's warning, zeta's error and parts/one's error.
    PYCO_SCRIPT_REQUIRE(context, diagnostics::count(&list) == 4);
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&list, 0).code == diagnostics::code_t::w0201 && _is(diagnostics::diagnostic(&list, 0).message, "`nowhere` is never used"));
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&list, 1).code == diagnostics::code_t::w0201 && _is(diagnostics::diagnostic(&list, 1).message, "`kept` is never used"));
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&list, 2).code == diagnostics::code_t::e0106); // parts/one.pyco, before zeta by path
    PYCO_SCRIPT_CHECK(context, diagnostics::diagnostic(&list, 3).code == diagnostics::code_t::e0201);
    // An error with no location drops nothing.
    diagnostics::list_t nowhere = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&nowhere, diagnostics::code_t::e9905, source::range_t{}, core::text("10000 diagnostics")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&nowhere, diagnostics::code_t::w0201, _range(&registry, alpha, 1, 2), core::text("kept")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&nowhere, &registry));
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::count(&nowhere), 2u);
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
    PYCO_SCRIPT_REQUIRE(context, text != nullptr);
    memset(text, '$', size);
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("many.pyco"), {.data = text, .length = size}, 0, &file) == source::add_result_t::added);
    bool kept = true;
    for (uint32_t index = 0; index < diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 2; index++)
    {
        kept = kept && diagnostics::report(&list, diagnostics::code_t::e0105, _range(&registry, file, 2 * index, 2 * index + 1), core::text("$"));
        // A note goes on every report kept as it was made, and nowhere from the limit on: not on E9905, which is not
        // what the caller reported, and not on the reports dropped after it.
        bool noted = diagnostics::note(&list, core::text("a note"));
        kept = kept && noted == (index < diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    }
    PYCO_SCRIPT_CHECK(context, kept);
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::count(&list) == diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1);
    diagnostics::diagnostic_t last_kept = diagnostics::diagnostic(&list, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT - 1);
    diagnostics::diagnostic_t limit = diagnostics::diagnostic(&list, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    PYCO_SCRIPT_CHECK(context, last_kept.code == diagnostics::code_t::e0105 && source::position(&registry, last_kept.range.start).offset == 2 * (diagnostics::DIAGNOSTIC_MAXIMUM_COUNT - 1));
    PYCO_SCRIPT_CHECK(context, limit.code == diagnostics::code_t::e9905 && source::position(&registry, limit.range.start).offset == 2 * diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    PYCO_SCRIPT_CHECK(context, limit.notes.count == 0 && last_kept.notes.count == 1);
    diagnostics::destroy(&list);
    source::destroy(&registry);
    core::free(context->allocator, text, size, 1);
}

// `warnings` reports of W0201 in warned.pyco, module 1, then `errors` of E0202 in wrong.pyco, module 2, each at its own
// offset of `text`, two bytes a report, into `list`, finished. The error's module is another, so `finish` keeps the
// warnings (diagnostics.md, "Errors and warnings together"), and the caller's `text` outlives the registry.
static bool _warnings_then_errors(source::registry_t *registry, diagnostics::list_t *list, core::string_view_t text, uint32_t warnings, uint32_t errors)
{
    uint32_t warned = 0;
    uint32_t wrong = 0;
    bool kept = source::add_file(registry, core::text("warned.pyco"), core::slice(text, 0, 2 * warnings), 1, &warned) == source::add_result_t::added &&
                source::add_file(registry, core::text("wrong.pyco"), core::slice(text, 2 * warnings, text.length), 2, &wrong) == source::add_result_t::added;
    for (uint32_t index = 0; index < warnings && kept; index++)
    {
        kept = diagnostics::report(list, diagnostics::code_t::w0201, _range(registry, warned, 2 * index, 2 * index + 1), core::text("a"));
    }
    for (uint32_t index = 0; index < errors && kept; index++)
    {
        kept = diagnostics::report(list, diagnostics::code_t::e0202, _range(registry, wrong, 2 * index, 2 * index + 1), core::text("a"));
    }
    return kept && diagnostics::finish(list, registry);
}

static void warnings_past_the_limit_are_dropped(test::context_t *context)
{
    // A warning never stops a module compiling (diagnostics.md), so past the limit one is dropped with no report, and
    // the list stays free of errors (05 on 003-05-2's AL3): 10,001 warnings keep 10,000.
    const uint32_t warnings = diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1;
    const uint32_t size = 2 * warnings;
    char *text = static_cast<char *>(core::allocate(context->allocator, size, 1));
    PYCO_SCRIPT_REQUIRE(context, text != nullptr);
    memset(text, 'a', size);
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, _warnings_then_errors(&registry, &list, {.data = text, .length = size}, warnings, 0));
    PYCO_SCRIPT_CHECK_EQUAL(context, diagnostics::count(&list), diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
    PYCO_SCRIPT_CHECK(context, !diagnostics::has_errors(&list));
    diagnostics::destroy(&list);
    source::destroy(&registry);
    core::free(context->allocator, text, size, 1);
}

static void an_error_past_the_limit_is_e9905(test::context_t *context)
{
    // 10,000 warnings fill the list, and the error after them is E9905 at its own range, last (05 on 003-05-2's AL3).
    const uint32_t warnings = diagnostics::DIAGNOSTIC_MAXIMUM_COUNT;
    const uint32_t size = 2 * (warnings + 1);
    char *text = static_cast<char *>(core::allocate(context->allocator, size, 1));
    PYCO_SCRIPT_REQUIRE(context, text != nullptr);
    memset(text, 'a', size);
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, _warnings_then_errors(&registry, &list, {.data = text, .length = size}, warnings, 1));
    bool counted = diagnostics::count(&list) == diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1;
    PYCO_SCRIPT_CHECK(context, counted && diagnostics::has_errors(&list));
    if (counted)
    {
        diagnostics::diagnostic_t first = diagnostics::diagnostic(&list, 0);
        diagnostics::diagnostic_t last = diagnostics::diagnostic(&list, diagnostics::DIAGNOSTIC_MAXIMUM_COUNT);
        PYCO_SCRIPT_CHECK(context, first.code == diagnostics::code_t::w0201 && last.code == diagnostics::code_t::e9905 && source::position(&registry, last.range.start).offset == 0);
    }
    diagnostics::destroy(&list);
    source::destroy(&registry);
    core::free(context->allocator, text, size, 1);
}

// One report of `length` bytes of text in `list`, all but its pattern's in the part `part` names: its message, a label,
// a note, a fix's message or an edit's replacement.
static bool _worded_report(diagnostics::list_t *list, source::range_t range, core::string_view_t text, uint32_t part)
{
    const core::string_view_t short_one = core::text("a");
    bool kept = diagnostics::report(list, diagnostics::code_t::e0202, range, part == 0 ? text : short_one);
    if (part == 1)
    {
        kept = kept && diagnostics::label(list, range, text);
    }
    else if (part == 2)
    {
        kept = kept && diagnostics::note(list, text);
    }
    else if (part >= 3)
    {
        kept = kept && diagnostics::fix(list, diagnostics::applicability_t::manual, part == 3 ? text : short_one) && diagnostics::edit(list, range, part == 4 ? text : short_one);
    }
    return kept;
}

static void text_past_the_limit_is_e9905(test::context_t *context)
{
    // The list's text is bounded too (AQ595), each part of a report's counted: a list whose text is at the limit keeps
    // the next report, one a byte past it closes at the next error, E9905 at its own range, with no report added after
    // it; the warning before that error is dropped with no report. By a limit a test lowers, then at the limit itself.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("worded.pyco"), core::text("abcdefgh"), 0, &file) == source::add_result_t::added);
    const char *const PARTS[] = {"message", "label", "note", "fix", "replacement"};
    char bytes[64] = {};
    memset(bytes, 'x', sizeof(bytes));
    for (uint32_t part = 0; part < PYCO_SCRIPT_COUNT_OF(PARTS); part++)
    {
        // What a report of the part's 64 bytes holds in all, from a list that never closes.
        diagnostics::list_t whole = {.allocator = context->allocator, .count_maximum = UINT32_MAX, .text_maximum = UINT64_MAX};
        PYCO_SCRIPT_REQUIRE(context, _worded_report(&whole, _range(&registry, file, 0, 1), {.data = bytes, .length = 64}, part));
        uint64_t held = whole._text_length;
        diagnostics::destroy(&whole);
        PYCO_SCRIPT_CHECK(context, held > 64);
        for (uint32_t past = 0; past < 2; past++)
        {
            diagnostics::list_t list = {.allocator = context->allocator, .text_maximum = held - past};
            bool kept = _worded_report(&list, _range(&registry, file, 0, 1), {.data = bytes, .length = 64}, part);
            kept = kept && diagnostics::report(&list, diagnostics::code_t::w0201, _range(&registry, file, 1, 2), core::text("b"));
            kept = kept && diagnostics::report(&list, diagnostics::code_t::e0202, _range(&registry, file, 2, 3), core::text("c"));
            kept = kept && diagnostics::report(&list, diagnostics::code_t::e0202, _range(&registry, file, 3, 4), core::text("d"));
            // At the limit the warning is kept and passes it; a byte past it the warning is dropped. Either way the
            // error after it closes the list, and the last error is counted and dropped.
            bool right = kept && diagnostics::closed(&list) && diagnostics::errors_reported(&list) == 3 && list._entries.count == (past == 0 ? 3u : 2u) && !diagnostics::note(&list, core::text("e"));
            const diagnostics::_entry_t &last = list._entries.data[list._entries.count - 1];
            right = right && last.code == diagnostics::code_t::e9905 && source::position(&registry, last.range.start).offset == 2 && core::equal(last.message, core::text("more than 4 MiB of diagnostics: the rest are not reported"));
            if (!right)
            {
                printf("the text's limit, by a %s, %s: %u entries, %u errors, closed %u\n", PARTS[part], past == 0 ? "at it" : "a byte past it", list._entries.count, diagnostics::errors_reported(&list), diagnostics::closed(&list) ? 1u : 0u);
            }
            PYCO_SCRIPT_CHECK(context, right);
            diagnostics::destroy(&list);
        }
    }
    // The limit itself: notes of 64 KiB, the first past 4 MiB the last kept, so the list holds no more than that and
    // one report's text.
    uint32_t length = 1u << 16;
    char *text = static_cast<char *>(core::allocate(context->allocator, length, 1));
    PYCO_SCRIPT_REQUIRE(context, text != nullptr);
    memset(text, 'x', length);
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t reports = 0;
    bool kept = true;
    for (; reports < 100 && kept && !diagnostics::closed(&list); reports++)
    {
        kept = diagnostics::report(&list, diagnostics::code_t::e0202, _range(&registry, file, 0, 1), core::text("a"));
        PYCO_SCRIPT_UNUSED(diagnostics::note(&list, {.data = text, .length = length}));
    }
    PYCO_SCRIPT_CHECK(context, kept && list._text_length > diagnostics::DIAGNOSTIC_MAXIMUM_TEXT && list._text_length < diagnostics::DIAGNOSTIC_MAXIMUM_TEXT + length + 200);
    PYCO_SCRIPT_CHECK_EQUAL(context, reports, 65u); // 64 notes and their messages pass 4 MiB, and the 65th report is E9905
    diagnostics::destroy(&list);
    core::free(context->allocator, text, length, 1);
    source::destroy(&registry);
}

static void list_refusal_changes_nothing(test::context_t *context)
{
    bool clean = true;
    uint64_t fail_at = 1;
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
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
        // The text it counts is the text it holds, a refused part's taken back.
        uint64_t held = 0;
        for (uint32_t index = 0; index < list._entries.count; index++)
        {
            held += list._entries.data[index].message.length;
        }
        for (uint32_t index = 0; index < list._labels.count; index++)
        {
            held += list._labels.data[index].message.length;
        }
        for (uint32_t index = 0; index < list._notes.count; index++)
        {
            held += list._notes.data[index].length;
        }
        for (uint32_t index = 0; index < list._fixes.count; index++)
        {
            held += list._fixes.data[index].message.length;
        }
        for (uint32_t index = 0; index < list._edits.count; index++)
        {
            held += list._edits.data[index].replacement.length;
        }
        clean = clean && held == list._text_length;
        diagnostics::destroy(&list);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && fail_at > 3 && fail_at < 80);
    source::destroy(&registry);
}

// AQ31: an error the list refused still counts, so a compile can never pass for clean with its only error lost. The
// report's first allocation is its message's, in the arena, and its second its entry's; a warning refused counts as
// no error, and both leave the list out of memory.
static void a_refused_error_still_counts(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text("max_health\n"), 0, &file) == source::add_result_t::added);
    struct _refusal_t
    {
        diagnostics::code_t code;
        uint64_t fail_at;
        bool error;
    };
    static const _refusal_t REFUSALS[] = {
        {diagnostics::code_t::e0202, 1, true},  // at its message
        {diagnostics::code_t::e0202, 2, true},  // at its entry
        {diagnostics::code_t::w0201, 1, false}, // a warning, at its message
        {diagnostics::code_t::w0201, 2, false}, // a warning, at its entry
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(REFUSALS); index++)
    {
        const _refusal_t &refusal = REFUSALS[index];
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refusal.fail_at};
        diagnostics::list_t list = {.allocator = core::allocator_of(&tracking)};
        bool kept = diagnostics::report(&list, refusal.code, _range(&registry, file, 0, 10), core::text("max_health"));
        PYCO_SCRIPT_CHECK(context, !kept && diagnostics::count(&list) == 0 && core::allocation_count(&tracking) == refusal.fail_at);
        PYCO_SCRIPT_CHECK(context, diagnostics::has_errors(&list) == refusal.error && diagnostics::out_of_memory(&list));
        diagnostics::destroy(&list);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
    }
    // One allocation past them, the report is kept: the two refused were its message's and its entry's.
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = 3};
    diagnostics::list_t list = {.allocator = core::allocator_of(&tracking)};
    PYCO_SCRIPT_CHECK(context, diagnostics::report(&list, diagnostics::code_t::e0202, _range(&registry, file, 0, 10), core::text("max_health")) && diagnostics::count(&list) == 1);
    PYCO_SCRIPT_CHECK(context, diagnostics::has_errors(&list) && !diagnostics::out_of_memory(&list));
    diagnostics::destroy(&list);
    core::destroy(&tracking);
    source::destroy(&registry);
}

// ---- rendering ------------------------------------------------------------------------------------------------------

static void json_escapes_and_lays_out_every_field(test::context_t *context)
{
    // No diagnostics; then one with no labels or fixes, two notes, a message that needs every kind of escape, its
    // invalid byte spelled as the list keeps it (AQ697), and a file's path, whose own is shown as U+FFFD.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("dir/a \"b\"\xFF.pyco"), core::text("x\n"), 0, &file) == source::add_result_t::added);
    diagnostics::list_t empty = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&empty, &registry));
    core::string_builder_t json = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::render_json(&empty, &registry, &json));
    PYCO_SCRIPT_CHECK(context, _is(core::view(&json), "{\n  \"version\": 1,\n  \"diagnostics\": []\n}\n"));
    diagnostics::list_t list = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0105, _range(&registry, file, 0, 1), core::text("q\"\\\n\t\x01\x1B\xFF\xC3\xA9")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::note(&list, core::text("one")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::note(&list, core::text("two")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::clear(&json);
    PYCO_SCRIPT_REQUIRE(context, diagnostics::render_json(&list, &registry, &json));
    const char *expected = "{\n"
                           "  \"version\": 1,\n"
                           "  \"diagnostics\": [\n"
                           "    {\n"
                           "      \"code\": \"E0105\",\n"
                           "      \"severity\": \"error\",\n"
                           "      \"message\": \"`q\\\"\\\\\\n\\t\\u0001\\u001b\\\\xFF\xC3\xA9` starts no token\",\n"
                           "      \"file\": \"dir/a \\\"b\\\"\\ufffd.pyco\",\n"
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
    PYCO_SCRIPT_CHECK(context, same);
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
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("tabbed.pyco"), core::text("\tx\xFF := y"), 0, &tabbed) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, _report_shadowing(&list, &registry, file));
    // A tab before the range stays a tab under it; the invalid byte shows as U+FFFD and counts one column.
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, tabbed, 4, 6)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("fix both")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::edit(&list, _range(&registry, tabbed, 0, 0), core::text("a\tb\n")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::edit(&list, _range(&registry, tabbed, 7, 8), core::text("")));
    // At the end of a file: one caret after the last character.
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0121, {.start = source::end_of(&registry, tabbed), .end = source::end_of(&registry, tabbed)}, core::text("`}`"), core::text("the end")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::render_text(&list, &registry, &text));
    const char *expected = "player.pyco:4:9: error E0201: `count` is already declared\n"
                           " 4 |         count := 2   # expect error E0201 at \"count\"\n"
                           "   |         ^^^^^\n"
                           "player.pyco:2:5: note: first declared here\n"
                           " 2 |     count := 1\n"
                           "   |     ^^^^^\n"
                           "note: Pyco Script does not allow a name to be declared again while it is visible.\n"
                           "fix (manual): assign to the existing `count` instead\n"
                           "  player.pyco:4:15: replace `:=` with `=`\n"
                           "tabbed.pyco:1:5: error E0106: `;` does not end a statement in Pyco Script: a line ending does\n"
                           " 1 | \tx\xEF\xBF\xBD := y\n"
                           "   | \t   ^^\n"
                           "fix (machine): fix both\n"
                           "  tabbed.pyco:1:1: insert `a\\tb\\n`\n"
                           "  tabbed.pyco:1:8: remove `y`\n"
                           "tabbed.pyco:1:9: error E0121: expected `}`, found the end\n"
                           " 1 | \tx\xEF\xBF\xBD := y\n"
                           "   | \t       ^\n";
    bool same = _is(core::view(&text), expected);
    PYCO_SCRIPT_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\n", static_cast<int>(text.bytes.count), text.bytes.data);
    }
    core::destroy(&text);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void text_shows_a_window_of_a_long_line(test::context_t *context)
{
    // A long line's excerpt is 64 bytes on each side of the range's start, `…` where the line goes on, and an edit's
    // text past 64 bytes its first 64 and `…`, so each diagnostic's text is bounded whatever its line (003-05-2's AL5).
    char line[208];
    memset(line, 'a', 100);
    memcpy(line + 100, "target", 6);
    memset(line + 106, 'b', 100);
    line[206] = '\n';
    line[207] = '\0';
    char inserted[101];
    memset(inserted, 'c', 100);
    inserted[100] = '\0';
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("long.pyco"), core::text(line), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, file, 100, 106)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::fix(&list, diagnostics::applicability_t::manual, core::text("rewrite it")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::edit(&list, _range(&registry, file, 0, 0), core::text(inserted)));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::edit(&list, _range(&registry, file, 1, 206), core::text("")));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, diagnostics::render_text(&list, &registry, &text));
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    bool built = core::append(&expected, core::text("long.pyco:1:101: error E0106: `;` does not end a statement in Pyco Script: a line ending does\n 1 | \xE2\x80\xA6")) &&
                 core::append_repeated(&expected, 'a', 64) && core::append(&expected, core::text("target")) && core::append_repeated(&expected, 'b', 58) &&
                 core::append(&expected, core::text("\xE2\x80\xA6\n   |  ")) && core::append_repeated(&expected, ' ', 64) && core::append(&expected, core::text("^^^^^^\nfix (manual): rewrite it\n  long.pyco:1:1: insert `")) &&
                 core::append_repeated(&expected, 'c', 64) && core::append(&expected, core::text("\xE2\x80\xA6`\n  long.pyco:1:2: remove `")) && core::append_repeated(&expected, 'a', 64) &&
                 core::append(&expected, core::text("\xE2\x80\xA6`\n"));
    PYCO_SCRIPT_REQUIRE(context, built);
    bool same = core::equal(core::view(&text), core::view(&expected));
    PYCO_SCRIPT_CHECK(context, same);
    if (!same)
    {
        fprintf(stderr, "rendered:\n%.*s\n", static_cast<int>(text.bytes.count), text.bytes.data);
    }
    core::destroy(&expected);
    core::destroy(&text);
    diagnostics::destroy(&list);
    source::destroy(&registry);
}

static void renderer_refusal_leaves_the_output_as_it_was(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    diagnostics::list_t list = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("player.pyco"), core::text(SHADOWING), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, _report_shadowing(&list, &registry, file));
    PYCO_SCRIPT_REQUIRE(context, diagnostics::finish(&list, &registry));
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
    PYCO_SCRIPT_CHECK(context, clean && sweeps == 2);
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
    bool added = source::add_file(&registry, core::text("overlap.pyco"), core::text("abcdef"), 0, &file) == source::add_result_t::added;
    if (added)
    {
        diagnostics::report(&list, diagnostics::code_t::e0106, _range(&registry, file, 1, 2));
        diagnostics::fix(&list, diagnostics::applicability_t::machine, core::text("two edits"));
        diagnostics::edit(&list, _range(&registry, file, 1, 4), core::text("x"));
        diagnostics::edit(&list, _range(&registry, file, 3, 5), core::text("y"));
    }
    bool finished = added && diagnostics::finish(&list, &registry); // where the edits are checked, once, against each other
    diagnostics::destroy(&list);
    source::destroy(&registry);
    return finished ? 0 : 1;
}

static const test::case_t CASES[] = {
    {"codes_give_their_text_severity_and_pattern", codes_give_their_text_severity_and_pattern},
    {"a_report_formats_its_pattern", a_report_formats_its_pattern},
    {"additions_need_a_kept_report", additions_need_a_kept_report},
    {"a_fix_writes_only_what_a_source_can_hold", a_fix_writes_only_what_a_source_can_hold},
    {"its_words_spell_an_invalid_byte", its_words_spell_an_invalid_byte},
    {"finish_orders_by_path_then_position_then_emission", finish_orders_by_path_then_position_then_emission},
    {"warnings_go_when_an_error_remains", warnings_go_when_an_error_remains},
    {"warnings_go_only_where_their_module_has_an_error", warnings_go_only_where_their_module_has_an_error},
    {"the_report_past_the_limit_is_e9905", the_report_past_the_limit_is_e9905},
    {"warnings_past_the_limit_are_dropped", warnings_past_the_limit_are_dropped},
    {"an_error_past_the_limit_is_e9905", an_error_past_the_limit_is_e9905},
    {"text_past_the_limit_is_e9905", text_past_the_limit_is_e9905},
    {"list_refusal_changes_nothing", list_refusal_changes_nothing},
    {"a_refused_error_still_counts", a_refused_error_still_counts},
    {"json_escapes_and_lays_out_every_field", json_escapes_and_lays_out_every_field},
    {"text_shows_the_source_and_carets", text_shows_the_source_and_carets},
    {"text_shows_a_window_of_a_long_line", text_shows_a_window_of_a_long_line},
    {"renderer_refusal_leaves_the_output_as_it_was", renderer_refusal_leaves_the_output_as_it_was},
};

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-overlapping-edits") == 0)
    {
        return _deliberate_overlapping_edits();
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
