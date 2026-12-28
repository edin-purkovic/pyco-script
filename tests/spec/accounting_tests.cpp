// tests/spec/accounting_tests.cpp - the accounting on fixtures, listed in run_tests.cpp's table: the reach's tables
// (plans/003 03 R3, 04 K1), an example compiled from its main.pyco by the standard resolver (03 R8, 04), the comparison
// within the reach and what lies beyond it (R3, R7, and 04 on 003-04-2's Q1), V16's verdicts and an example judged
// whole, what a model holds in error accounted for (V3), and the manifest: its hash and its lines read against the
// specification (R2).

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using code_t = diagnostics::code_t;

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

void reach_tables_are_disjoint(test::context_t *context)
{
    // No code is in two phases' tables, so each expectation belongs to one phase. The checker's grows with its stages
    // (K1): a code it will report beyond that table, as 23's E2303, is still the checker's, and not yet within the
    // reach. At 05's end the table was R7's 77 codes, the warnings and E0501 among them; 005/01-1 adds nine, 06's
    // struct codes, E1709, E9914 and E9915 (AQ63); 005/01-2 adds E9918 (R21); 005/02-1 seven, 06's codes for methods
    // and `this` (E0608 to E0611, E0613, E0614) and E1708; 005/02-2 two, E1601 and E1602; 005/03-1 ten, 07's (E0701 to
    // E0706, E0708, E0710, W0701) and E9919; 005/03-2 two, E0709 and E0711; 005/04-1 seven, 08's E0801 to E0807;
    // 005/04-2 five, E0712 (R15) and 08's E0808 to E0811; 005/05-1 three, 10's E1001 and E1006 and E9920 (R17, R18);
    // 005/05-1b one, E1802 (R24); 005/05-2 three, 10's E1002 and E1003 and E9921 (R7, R26); 005/06-1 six, 06-2 one,
    // and 06-2b three, the fixed arrays' E0901, E0902 and E0913 (R2, R8, R34).
    uint32_t lexer = 0;
    uint32_t parser = 0;
    uint32_t checker = 0;
    bool disjoint = true;
    for (uint32_t index = 0; index < diagnostics::code_count(); index++)
    {
        code_t code = diagnostics::code_at(index);
        bool lexes = spec::reports(spec::phase_t::lexer, code);
        bool parses = spec::reports(spec::phase_t::parser, code);
        bool checks = spec::reports(spec::phase_t::checker, code);
        disjoint = disjoint && lexes + parses + checks <= 1 && !spec::reports(spec::phase_t::run, code) && spec::reached(code) == (lexes || parses || checks);
        lexer += lexes;
        parser += parses;
        checker += checks;
    }
    PYCO_SCRIPT_CHECK(context, disjoint);
    PYCO_SCRIPT_CHECK_EQUAL(context, lexer, 20u);
    PYCO_SCRIPT_CHECK_EQUAL(context, parser, 34u);
    PYCO_SCRIPT_CHECK_EQUAL(context, checker, 187u); // 007/05-2: E1901, E1902, E1905 to E1909; 007/05-1: E2003 to E2005; 007/02-2: E1801, E2001, E2002; 006/04-3: E0917; 006/04-1: E9903; 006/03-2: E1407; 006/03-1: E1401 to E1404, E1408, E1409, E9923, E9924; 006/02-2: E9922, E0615, E1803; 006/02: E1301, E1302, E1303, E2312; 006/01-2b: E1203; 006/01-2: E1004, E1201, E1202; 005/06-1: E0903, E0907, E0910, E0911, E0912, E1005; 06-2: E0908; 06-2b: E0901, E0902, E0913; 06-2b-b: E0914; 06-2c: E9920 retired; 06-3: E0909, E0915, E1101; 07-1: E0904, E0905, E0906; 07-2: E0916; 07-3: E1102, E1103, E1405, E1406; 08-1: E1501 to E1504
    PYCO_SCRIPT_CHECK(context, spec::phase_of(code_t::e0101) == spec::phase_t::lexer && spec::phase_of(code_t::e0106) == spec::phase_t::parser);
    PYCO_SCRIPT_CHECK(context, spec::phase_of(code_t::e0210) == spec::phase_t::checker && spec::reached(code_t::e0210) && spec::reached(code_t::e2006));
    PYCO_SCRIPT_CHECK(context, spec::reached(code_t::e0201) && spec::reached(code_t::e1713) && spec::reached(code_t::e0416) && spec::reached(code_t::e9902));
    PYCO_SCRIPT_CHECK(context, spec::reached(code_t::e0501) && spec::reached(code_t::w0201) && spec::reached(code_t::w0401) && spec::reached(code_t::w0501) && spec::reached(code_t::w1702));
    PYCO_SCRIPT_CHECK(context, spec::reached(code_t::e0607) && spec::reached(code_t::e1709) && spec::reached(code_t::e9915) && spec::reached(code_t::e9918) && spec::reached(code_t::e0608) && spec::reached(code_t::e1708) && spec::reached(code_t::e1601) && spec::reached(code_t::e1602) && spec::phase_of(code_t::e2303) == spec::phase_t::checker && spec::reached(code_t::e1801) && spec::reached(code_t::e1301) && !spec::reached(code_t::e2303));
    PYCO_SCRIPT_CHECK(context, spec::built(spec::phase_t::lexer) && spec::built(spec::phase_t::parser) && spec::built(spec::phase_t::checker) && spec::built(spec::phase_t::run));
}

void examples_are_resolved_from_main(test::context_t *context)
{
    // An example's program is what the standard resolver finds from main.pyco (17, R8): each file it reads registered
    // under its path, in the order read, and a diagnostic the file's, at its offsets there. A file nothing imports is
    // not read, and `main` is required (K5).
    static const char CHAPTER[] = "```pyco\n"
                                  "import shapes\n"
                                  "\n"
                                  "main :: function() int {\n"
                                  "    return shapes.ONE\n"
                                  "}\n"
                                  "# file: unread.pyco\n"
                                  "Y :: (2\n"
                                  "# file: shapes.pyco\n"
                                  "export ONE :: 1\n"
                                  "X :: (1\n"
                                  "```\n"
                                  "\n"
                                  "```pyco\n"
                                  "start :: function() int {\n"
                                  "    return 1\n"
                                  "}\n"
                                  "```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == 0 && specification.examples.count == 2);
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    PYCO_SCRIPT_CHECK_EQUAL(context, source::file_count(&compiled.registry), 2u);
    PYCO_SCRIPT_CHECK(context, _is(source::file(&compiled.registry, 0).path, "main.pyco") && _is(source::file(&compiled.registry, 1).path, "shapes.pyco"));
    PYCO_SCRIPT_CHECK(context, compiled.example_files.count == 2 && compiled.example_files.data[1] == specification.examples.data[0].first_file + 2);
    PYCO_SCRIPT_REQUIRE(context, compiled.reported.count == 1);
    const spec::reported_t &reported = compiled.reported.data[0];
    PYCO_SCRIPT_CHECK(context, reported.file == specification.examples.data[0].first_file + 2 && reported.code == code_t::e0121 && reported.severity == diagnostics::severity_t::error);
    PYCO_SCRIPT_CHECK(context, reported.start == 24 && reported.end == 24); // the end of shapes.pyco, offsets of its own: nothing closes `(`
    PYCO_SCRIPT_CHECK(context, compiled.unsupported.length == 0);
    spec::destroy(&compiled);
    // Without `main`, E2006 at the end of main.pyco.
    compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 1, &compiled));
    PYCO_SCRIPT_REQUIRE(context, compiled.reported.count == 1);
    PYCO_SCRIPT_CHECK(context, compiled.reported.data[0].code == code_t::e2006 && compiled.reported.data[0].start == specification.files.data[specification.examples.data[1].first_file].text.length);
    spec::destroy(&compiled);
    spec::destroy(&specification);
}

void comparison_is_exact_within_the_reach(test::context_t *context)
{
    // Code, severity, file and the whole range, each diagnostic matched to one tag (R7); a diagnostic beyond the reach
    // that no tag expects exactly fails (04, on 003-04-2's Q1); and what lies beyond the reach waits, under the first
    // phase it waits for, met or not (R3).
    static const char CHAPTER[] = "```pyco\n"
                                  "X :: 1 +   # expect error E0122 at \"+\"\n"
                                  "Y :: 2   # expect error E2303 at \"Y\"\n"
                                  "# expect: 1\n"
                                  "```\n"
                                  "\n"
                                  "```pyco\n"
                                  "# expect trap integer_overflow\n"
                                  "```\n"
                                  "\n"
                                  "```pyco\n"
                                  "main\n"
                                  "```\n"
                                  "\n"
                                  "```pyco\n"
                                  "X :: 1 +   # expect error E0122 at \"+\"\n"
                                  "Y :: 2   # expect error E2006 at \"Y\"\n"
                                  "```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == 0 && specification.examples.count == 4 && specification.examples.data[0].tag_count == 3);
    const spec::tag_t &plus = specification.tags.data[0];
    const spec::tag_t &name = specification.tags.data[1];
    using severity_t = diagnostics::severity_t;
    spec::reported_t matching = {.file = plus.file, .start = plus.start, .end = plus.end, .code = code_t::e0122, .severity = severity_t::error};
    struct row_t
    {
        spec::reported_t reported[2];
        uint32_t count;
        spec::mismatch_kind_t kinds[2];
        uint32_t mismatches;
    };
    using kind_t = spec::mismatch_kind_t;
    spec::reported_t longer = matching;
    longer.end++;
    spec::reported_t earlier = matching;
    earlier.start--;
    spec::reported_t warning = matching;
    warning.severity = severity_t::warning;
    spec::reported_t other_code = matching;
    other_code.code = code_t::e0121;
    spec::reported_t other_file = matching;
    other_file.file = plus.file + 1;
    spec::reported_t semantic = {.file = name.file, .start = name.start, .end = name.end, .code = code_t::e2303, .severity = severity_t::error};
    spec::reported_t semantic_elsewhere = semantic;
    semantic_elsewhere.start = plus.start;
    semantic_elsewhere.end = plus.end;
    const row_t ROWS[] = {
        {{matching}, 1, {}, 0},
        {{}, 0, {kind_t::unreported}, 1},
        {{longer}, 1, {kind_t::untagged, kind_t::unreported}, 2},
        {{earlier}, 1, {kind_t::untagged, kind_t::unreported}, 2},
        {{warning}, 1, {kind_t::untagged, kind_t::unreported}, 2},
        {{other_code}, 1, {kind_t::untagged, kind_t::unreported}, 2},
        {{other_file}, 1, {kind_t::untagged, kind_t::unreported}, 2},
        {{matching, matching}, 2, {kind_t::untagged}, 1},
        {{matching, semantic}, 2, {}, 0},                            // beyond the reach, matching its tag exactly
        {{matching, semantic_elsewhere}, 2, {kind_t::unreached}, 1}, // beyond the reach, and no tag expects it
    };
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(ROWS); row++)
    {
        spec::comparison_t comparison = {.mismatches = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 0, {.data = ROWS[row].reported, .count = ROWS[row].count}, false, &comparison));
        bool same = comparison.mismatches.count == ROWS[row].mismatches;
        for (uint32_t index = 0; index < comparison.mismatches.count && same; index++)
        {
            same = comparison.mismatches.data[index].kind == ROWS[row].kinds[index];
        }
        if (!same)
        {
            printf("row %u: %u mismatches\n", row, comparison.mismatches.count);
        }
        PYCO_SCRIPT_CHECK(context, same);
        // E2303 and the value wait whatever else happened; the checker comes first.
        PYCO_SCRIPT_CHECK(context, comparison.waits_for == spec::phase_t::checker);
        spec::destroy(&comparison);
    }
    // An unreported tag names its tag, and an untagged diagnostic its index in `reported`.
    spec::comparison_t comparison = {.mismatches = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 0, {.data = &longer, .count = 1}, false, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 2 && comparison.mismatches.data[0].index == 0 && comparison.mismatches.data[1].index == specification.examples.data[0].first_tag);
    // A trap is the run's to judge (compare_run), so it waits for nothing here; nor does an example with nothing to
    // expect and nothing reported.
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 1, {.data = nullptr, .count = 0}, false, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 0 && comparison.waits_for == spec::phase_t::none);
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 2, {.data = nullptr, .count = 0}, false, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 0 && comparison.waits_for == spec::phase_t::none);
    // A syntax diagnostic where none is tagged.
    spec::reported_t stray = {.file = specification.examples.data[2].first_file, .start = 0, .end = 4, .code = code_t::e0121, .severity = severity_t::error};
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 2, {.data = &stray, .count = 1}, false, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 1 && comparison.mismatches.data[0].kind == kind_t::untagged);
    // The subset rule (04 R5): in a compilation that ended `unsupported`, a tag of the checker's table may go unmet,
    // since it may stand in what was not checked, and waits; a syntax tag stays exact.
    const spec::tag_t &missing = specification.tags.data[specification.examples.data[3].first_tag + 1];
    spec::reported_t syntax = {.file = specification.tags.data[specification.examples.data[3].first_tag].file, .start = specification.tags.data[specification.examples.data[3].first_tag].start, .end = specification.tags.data[specification.examples.data[3].first_tag].end, .code = code_t::e0122, .severity = severity_t::error};
    PYCO_SCRIPT_CHECK(context, missing.code == code_t::e2006);
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 3, {.data = &syntax, .count = 1}, false, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 1 && comparison.mismatches.data[0].kind == kind_t::unreported);
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 3, {.data = &syntax, .count = 1}, true, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 0 && comparison.waits_for == spec::phase_t::checker);
    PYCO_SCRIPT_REQUIRE(context, spec::compare(&specification, 3, {.data = nullptr, .count = 0}, true, &comparison));
    PYCO_SCRIPT_CHECK(context, comparison.mismatches.count == 1 && comparison.mismatches.data[0].kind == kind_t::unreported);
    spec::destroy(&comparison);
    spec::destroy(&specification);
}

void verdicts_follow_v16(test::context_t *context)
{
    // A failure fails, listed or not; `unsupported` is listed only with its line's feature; a listed example that does
    // not end `unsupported` fails, pending or not; pending is never a pass of what failed (V16, R3); and an error left
    // unreported is named whatever the comparison found, unless the reader could not read the example.
    spec::manifest_entry_t generics = {.line = 1, .file = core::text("fixture.md"), .anchor = {}, .hash = 0, .feature = core::text("generics"), .example = 1};
    spec::manifest_entry_t interfaces = generics;
    interfaces.feature = core::text("interfaces");
    spec::mismatch_t mismatch = {.kind = spec::mismatch_kind_t::unreported, .index = 0};
    struct row_t
    {
        bool read;
        bool accounted;
        bool mismatched;
        spec::phase_t waits_for;
        const char *unsupported;
        const spec::manifest_entry_t *entry;
        spec::verdict_t verdict;
    };
    using verdict_t = spec::verdict_t;
    using phase_t = spec::phase_t;
    const row_t ROWS[] = {
        {true, true, false, phase_t::none, "", nullptr, verdict_t::passed},
        {true, true, false, phase_t::checker, "", nullptr, verdict_t::pending},
        {true, true, false, phase_t::run, "", nullptr, verdict_t::pending},
        {true, true, true, phase_t::checker, "", nullptr, verdict_t::failed},
        {true, true, true, phase_t::none, "", nullptr, verdict_t::failed},
        {false, true, false, phase_t::none, "", nullptr, verdict_t::failed},
        {true, true, false, phase_t::none, "generics", nullptr, verdict_t::unlisted},
        {true, true, false, phase_t::checker, "generics", &generics, verdict_t::listed},
        {true, true, false, phase_t::none, "generics", &interfaces, verdict_t::other_feature},
        {true, true, false, phase_t::none, "", &generics, verdict_t::listed_supported},
        {true, true, false, phase_t::checker, "", &generics, verdict_t::listed_supported},
        {true, true, true, phase_t::none, "generics", &generics, verdict_t::failed},
        {false, true, false, phase_t::none, "generics", &generics, verdict_t::failed},
        {true, false, false, phase_t::none, "", nullptr, verdict_t::unaccounted},
        {true, false, true, phase_t::none, "", nullptr, verdict_t::unaccounted},
        {true, false, false, phase_t::checker, "", &generics, verdict_t::unaccounted},
        {false, false, false, phase_t::none, "", nullptr, verdict_t::failed},
    };
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(ROWS); row++)
    {
        spec::comparison_t comparison = {.mismatches = {.allocator = context->allocator}, .waits_for = ROWS[row].waits_for};
        PYCO_SCRIPT_REQUIRE(context, !ROWS[row].mismatched || core::push(&comparison.mismatches, mismatch));
        verdict_t verdict = spec::verdict(ROWS[row].read, ROWS[row].accounted, &comparison, core::text(ROWS[row].unsupported), ROWS[row].entry);
        if (verdict != ROWS[row].verdict)
        {
            printf("row %u: verdict %u\n", row, static_cast<uint32_t>(verdict));
        }
        PYCO_SCRIPT_CHECK(context, verdict == ROWS[row].verdict);
        spec::destroy(&comparison);
    }
    PYCO_SCRIPT_CHECK(context, !spec::fails(verdict_t::passed) && !spec::fails(verdict_t::pending) && !spec::fails(verdict_t::listed));
    PYCO_SCRIPT_CHECK(context, spec::fails(verdict_t::failed) && spec::fails(verdict_t::unlisted) && spec::fails(verdict_t::listed_supported) && spec::fails(verdict_t::other_feature) && spec::fails(verdict_t::none));
    PYCO_SCRIPT_CHECK(context, spec::fails(verdict_t::unaccounted));
}

void examples_are_judged_whole(test::context_t *context)
{
    // judge: an example compiled, compared and given its verdict against the manifest, as
    // every_example_agrees_with_its_tags counts them. An example the reader could not read fails, whatever its
    // compilation does. A run's value and trap tags are met by what the interpreter's run of `main` does (R10): its
    // value in its text form, and its trap's name on the tag's line.
    static const char CHAPTER[] = "```pyco\nmain :: function() int {\n    return 1\n}\n\nX :: (1   # expect error E0121 at end\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return 1\n}\n# expect: 1\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    count := 1   # expect error E2303 at \"count\"\n    return count\n}\n```\n"
                                  "\n"
                                  "```pyco\nX :: (1\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return 1\n}\n# expect error E0201\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return 2\n}\n# expect: 2\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return 2\n}\n# expect: 3\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    zero := 0\n    return 7 / zero   # expect trap division_by_zero\n}\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    zero := 0   # expect trap division_by_zero\n    return 7 / zero\n}\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    test.log(\"one\")\n    test.log(\"a \\\"b\\\"\")\n}\n# expect log: \"one\"\n# expect log: \"a \\\"b\\\"\"\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    test.log(\"one\")\n    test.log(\"two\")\n}\n# expect log: \"one\"\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    test.log(\"one\")\n}\n# expect log: \"one\"\n# expect log: \"two\"\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    test.log(\"one\")\n    test.refuse()   # expect trap test.refused\n}\n# expect log: \"one\"\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    emit test.happened(1)\n    emit test.happened(-2)\n}\n# expect emitted: test.happened(1), test.happened(-2)\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() {\n    emit test.happened(1)\n    emit test.happened(2)\n}\n# expect emitted: test.happened(1)\n```\n"
                                  "\n"
                                  "```pyco\nimport test\n\nmain :: function() int {\n    emit test.happened(1)\n    return 2\n}\n# expect: 2\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return 2\n}\n# expect emitted: test.happened(1)\n# expect: 2\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 17 && specification.problems.count == 1 && specification.problems.data[0].example == 5);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, spec::append_manifest_line(&text, &specification, 5, core::text("generics")) && core::append_byte(&text, '\n'));
    spec::manifest_t manifest = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::view(&text)) && manifest.problems.count == 0);
    using verdict_t = spec::verdict_t;
    static const verdict_t VERDICTS[] = {verdict_t::passed, verdict_t::passed, verdict_t::pending, verdict_t::failed, verdict_t::failed, verdict_t::listed_supported, verdict_t::failed, verdict_t::passed, verdict_t::failed, verdict_t::passed, verdict_t::failed, verdict_t::failed, verdict_t::passed, verdict_t::passed, verdict_t::failed, verdict_t::failed, verdict_t::failed};
    static const spec::phase_t WAITS_FOR[] = {spec::phase_t::none, spec::phase_t::none, spec::phase_t::checker, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none, spec::phase_t::none};
    for (uint32_t example = 0; example < PYCO_SCRIPT_COUNT_OF(VERDICTS); example++)
    {
        spec::judgement_t judgement = {};
        PYCO_SCRIPT_REQUIRE(context, spec::judge(context->allocator, &specification, &manifest, example, &judgement));
        if (judgement.verdict != VERDICTS[example] || judgement.comparison.waits_for != WAITS_FOR[example])
        {
            printf("example %u: verdict %u, waits for %u\n", example, static_cast<uint32_t>(judgement.verdict), static_cast<uint32_t>(judgement.comparison.waits_for));
        }
        PYCO_SCRIPT_CHECK(context, judgement.verdict == VERDICTS[example] && judgement.comparison.waits_for == WAITS_FOR[example]);
        PYCO_SCRIPT_CHECK(context, judgement.read == (example != 4) && (judgement.entry != nullptr) == (example == 5));
        // The wrong value, the trap a line off, the line never logged and the events not as listed are each one unmet
        // tag; a line no tag names is one of its own, and so are events that no tag lists.
        bool unmet = example == 6 || example == 8 || example == 11 || example == 14 || example == 16;
        PYCO_SCRIPT_CHECK(context, example != 15 || (judgement.comparison.mismatches.count == 1 && judgement.comparison.mismatches.data[0].kind == spec::mismatch_kind_t::unemitted));
        PYCO_SCRIPT_CHECK(context, example != 10 || (judgement.comparison.mismatches.count == 1 && judgement.comparison.mismatches.data[0].kind == spec::mismatch_kind_t::unlogged && judgement.comparison.mismatches.data[0].index == 1));
        PYCO_SCRIPT_CHECK(context, !unmet || (judgement.comparison.mismatches.count == 1 && judgement.comparison.mismatches.data[0].kind == spec::mismatch_kind_t::unmet));
        spec::destroy(&judgement);
    }
    spec::destroy(&manifest);
    core::destroy(&text);
    spec::destroy(&specification);
}

void a_refused_judgement_is_no_mismatch(test::context_t *context)
{
    // D8, on 06-2's audit: an example built, verified, run, optimized with the verifier after each pass and run again,
    // judged under a refusal sweep. A judgement refused anywhere is `judge`'s false, in the passes and the verifier as
    // in any phase before them, and never a mismatch, `internal` or other; a whole one passes. Nothing leaks.
    static const char CHAPTER[] = "```pyco\ntwice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    small := 3\n    total := 0\n    {\n"
                                  "        defer { total += 1 }\n        for index in 0 ..< small {\n            total += twice(index)\n        }\n    }\n    return total\n}\n# expect: 7\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 1 && specification.problems.count == 0);
    spec::manifest_t manifest = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::text("")) && manifest.problems.count == 0);
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 40000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        spec::judgement_t judgement = {};
        tracking.fail_at = refused;
        bool judged = spec::judge(core::allocator_of(&tracking), &specification, &manifest, 0, &judgement);
        bool whole = tracking.fail_at > core::allocation_count(&tracking);
        tracking.fail_at = 0;
        clean = judged == whole && (!judged || (judgement.verdict == spec::verdict_t::passed && judgement.comparison.mismatches.count == 0));
        if (!clean)
        {
            printf("refusing allocation %llu: judged %u, whole %u, verdict %u, %u mismatches, internal: %.*s\n", static_cast<unsigned long long>(refused), judged, whole, static_cast<uint32_t>(judgement.verdict),
                   judgement.comparison.mismatches.count, static_cast<int>(judgement.compiled.internal.bytes.count), judgement.compiled.internal.bytes.data);
        }
        spec::destroy(&judgement);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (whole)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 40000);
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

// Whether a file's side arrays hold the error type as some node's type.
static bool _types_hold_error(const semantic::model_t *model)
{
    bool held = false;
    for (uint32_t file = 0; file < model->files.count; file++)
    {
        const core::array_t<semantic::type_t> &types = model->files.data[file].types;
        for (uint32_t node = 0; node < types.count; node++)
        {
            held = held || semantic::same(types.data[node], semantic::TYPE_ERROR);
        }
    }
    return held;
}

// Whether a model holds the error type in a node's type or an erroneous declared symbol.
static bool _model_holds_error(const semantic::model_t *model)
{
    bool held = _types_hold_error(model);
    for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && !held; symbol++)
    {
        held = (model->symbols.data[symbol].flags & semantic::SYMBOL_ERRONEOUS) != 0;
    }
    return held;
}

void errors_are_accounted_for(test::context_t *context)
{
    // A compilation that ends `compiled`, so with no error reported, holds the error type nowhere and no erroneous
    // symbol (V3; 05, on 003-05-1's AK2), as every example and every mutated one is held to. Each place an error could
    // hide is found in a model made wrong by hand; one that failed with an error, or ended `unsupported`, is accounted
    // for whatever it holds.
    static const char CHAPTER[] = "```pyco\nmain :: function() int {\n    count := 2\n    return count\n}\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    return missing   # expect error E0202 at \"missing\"\n}\n```\n"
                                  "\n"
                                  "```pyco\nmain :: function() int {\n    step := async[int]{}\n    return 0\n}\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == 0 && specification.examples.count == 3);
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    semantic::model_t *model = &compiled.model;
    PYCO_SCRIPT_REQUIRE(context, model->status == semantic::status_t::compiled && compiled.reported.count == 0);
    PYCO_SCRIPT_CHECK(context, errors_accounted_for(model));
    // A node's type.
    core::array_t<semantic::type_t> *types = &model->files.data[0].types;
    uint32_t typed = 0;
    for (uint32_t node = 1; node < types->count && typed == 0; node++)
    {
        typed = types->data[node]._value != 0 ? node : 0;
    }
    PYCO_SCRIPT_REQUIRE(context, typed != 0);
    semantic::type_t kept = types->data[typed];
    types->data[typed] = semantic::TYPE_ERROR;
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(model));
    types->data[typed] = kept;
    // A declared symbol's type, and its flag.
    semantic::symbol_row_t *row = &model->symbols.data[model->first_declared];
    kept = row->type;
    row->type = semantic::TYPE_ERROR;
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(model));
    row->type = kept;
    row->flags |= semantic::SYMBOL_ERRONEOUS;
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(model));
    row->flags &= ~semantic::SYMBOL_ERRONEOUS;
    PYCO_SCRIPT_CHECK(context, errors_accounted_for(model));
    // A part of a type the table interned: a parameter's type, a result, and a `results` type's type.
    const semantic::type_t parts[] = {semantic::TYPE_INT32, semantic::TYPE_ERROR};
    const semantic::parameter_mode_t modes[] = {semantic::parameter_mode_t::value, semantic::parameter_mode_t::value};
    semantic::type_t made = {0};
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&model->types, {.data = parts, .count = 2}, {.data = modes, .count = 2}, semantic::TYPE_INT32, &made));
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(model));
    spec::destroy(&compiled);
    compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_signature(&compiled.model.types, {.data = parts, .count = 1}, {.data = modes, .count = 1}, semantic::TYPE_ERROR, &made));
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(&compiled.model));
    spec::destroy(&compiled);
    compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    PYCO_SCRIPT_REQUIRE(context, semantic::intern_results(&compiled.model.types, {.data = parts, .count = 2}, &made));
    PYCO_SCRIPT_CHECK(context, !errors_accounted_for(&compiled.model));
    spec::destroy(&compiled);
    // An error reported, and `unsupported` (a task value, M7's; a field's default's call until 006/04-2 ran it,
    // a module constant's until 04-1, a function as a value until 006/01 made it one, and a map's literal until 07-1
    // typed it), each with the error type or an erroneous symbol in the model.
    for (uint32_t example = 1; example < 3; example++)
    {
        compiled = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, example, &compiled));
        semantic::status_t status = example == 1 ? semantic::status_t::failed : semantic::status_t::unsupported;
        PYCO_SCRIPT_CHECK(context, compiled.model.status == status && _model_holds_error(&compiled.model));
        PYCO_SCRIPT_CHECK(context, errors_accounted_for(&compiled.model));
        spec::destroy(&compiled);
    }
    spec::destroy(&specification);
}

void manifest_hash_is_fnv1a_of_the_block_as_written(test::context_t *context)
{
    // FNV-1a 64's published values, and a block's bytes as tests/spec/unsupported.txt's header defines them: from the
    // line after the opening fence to the closing fence's line, the last line feed included, `pyco-bytes` undecoded.
    // The expected hashes were computed apart from this code.
    PYCO_SCRIPT_CHECK(context, spec::manifest_hash(core::text("")) == 0xcbf29ce484222325u);
    PYCO_SCRIPT_CHECK(context, spec::manifest_hash(core::text("a")) == 0xaf63dc4c8601ec8cu);
    PYCO_SCRIPT_CHECK(context, spec::manifest_hash(core::text("foobar")) == 0x85944171f73967e8u);
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "# Fixture\n\n```pyco-bytes\nmain\\x41\n```\n\n```pyco\nmain 0\n```\n", &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == 0 && specification.examples.count == 2);
    uint64_t hash = specification.examples.data[0].hash;
    PYCO_SCRIPT_CHECK(context, hash == 0x9fa8d789a374ab43u); // `main\x41` and its line feed
    PYCO_SCRIPT_CHECK(context, hash != 0x75ffa238d01e483bu); // not without the line feed
    PYCO_SCRIPT_CHECK(context, hash != 0xa9105273e88cfaf3u); // nor decoded, `mainA`
    core::string_builder_t line = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, spec::append_manifest_line(&line, &specification, 0, core::text("generics")));
    PYCO_SCRIPT_CHECK(context, _is(core::view(&line), "fixture.md#fixture 9fa8d789a374ab43 generics"));
    // A hash below 2^60 keeps its leading zero: always 16 digits.
    core::clear(&line);
    PYCO_SCRIPT_REQUIRE(context, spec::append_manifest_line(&line, &specification, 1, core::text("generics")));
    PYCO_SCRIPT_CHECK(context, _is(core::view(&line), "fixture.md#fixture 0a1a88f5f9382a16 generics"));
    core::destroy(&line);
    spec::destroy(&specification);
}

void manifest_lines_are_read_against_the_specification(test::context_t *context)
{
    // Each problem at its line, and a manifest without them read into its entries (R2).
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "## First\n"
                                  "\n"
                                  "```pyco\nmain\n```\n"
                                  "\n"
                                  "## Second\n"
                                  "\n"
                                  "```pyco\none\n```\n"
                                  "\n"
                                  "```pyco\ntwo\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == 0 && specification.examples.count == 3);
    char lines[3][96];
    for (uint32_t example = 0; example < 3; example++)
    {
        core::string_builder_t line = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, spec::append_manifest_line(&line, &specification, example, core::text("generics")));
        snprintf(lines[example], sizeof(lines[example]), "%.*s", static_cast<int>(line.bytes.count), line.bytes.data);
        core::destroy(&line);
    }
    PYCO_SCRIPT_CHECK(context, core::starts_with(core::text(lines[1]), core::text("fixture.md#second ")));
    // `fixture.md#first ` is 17 characters, and the hash the 16 after them.
    char hash_of_first[17];
    snprintf(hash_of_first, sizeof(hash_of_first), "%.16s", lines[0] + 17);
    static const char MALFORMED[] = "a line is `<file>#<anchor> <hash> <feature>`, with a hash of 16 lower-case hexadecimal digits";
    struct row_t
    {
        char text[256];
        uint32_t line;
        char message[192];
    };
    row_t rows[7] = {};
    snprintf(rows[0].text, sizeof(rows[0].text), "fixture.md#first 123 generics\n");
    snprintf(rows[1].text, sizeof(rows[1].text), "# a comment\n\nfixture.md#first %s Generics\n", hash_of_first);
    snprintf(rows[2].text, sizeof(rows[2].text), "fixture.md#first 0000000000000000 generics\n");
    snprintf(rows[3].text, sizeof(rows[3].text), "fixture.md#second %s generics\n", hash_of_first);
    snprintf(rows[4].text, sizeof(rows[4].text), "%s\n%s\n", lines[0], lines[0]);
    snprintf(rows[5].text, sizeof(rows[5].text), "%s\n%s\n", lines[2], lines[1]);
    snprintf(rows[6].text, sizeof(rows[6].text), "%s  \n", lines[0]);
    snprintf(rows[0].message, sizeof(rows[0].message), "%s", MALFORMED);
    snprintf(rows[1].message, sizeof(rows[1].message), "`Generics` is not a feature's name, which is a snake_case word");
    snprintf(rows[2].message, sizeof(rows[2].message), "the line names no example: no example's text hashes to 0000000000000000");
    snprintf(rows[3].message, sizeof(rows[3].message), "the example of this hash is in another file or section; correct the line to: %s", lines[0]);
    snprintf(rows[4].message, sizeof(rows[4].message), "the line lists the same example as line 1");
    snprintf(rows[5].message, sizeof(rows[5].message), "the line is out of the specification's order: its example comes before line 1's");
    snprintf(rows[6].message, sizeof(rows[6].message), "%s", MALFORMED);
    static const uint32_t LINES[] = {1, 3, 1, 1, 2, 2, 1};
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(rows); row++)
    {
        rows[row].line = LINES[row];
    }
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(rows); row++)
    {
        spec::manifest_t manifest = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::text(rows[row].text)));
        bool reported = manifest.problems.count == 1 && manifest.problems.data[0].line == rows[row].line && _is(manifest.problems.data[0].message, rows[row].message) &&
                        _is(manifest.problems.data[0].path, "tests/spec/unsupported.txt");
        if (!reported)
        {
            printf("row %u: %u problems", row, manifest.problems.count);
            for (uint32_t index = 0; index < manifest.problems.count; index++)
            {
                printf("; at %u: %.*s", manifest.problems.data[index].line, static_cast<int>(manifest.problems.data[index].message.length), manifest.problems.data[index].message.data);
            }
            printf("\n");
        }
        PYCO_SCRIPT_CHECK(context, reported);
        spec::destroy(&manifest);
    }
    // A good one: comments, an empty line, and two lines in order, read from text gone once it is read, as the
    // suite's file is.
    char good[256];
    snprintf(good, sizeof(good), "# the header\n\n%s\n%s\n", lines[0], lines[2]);
    core::string_builder_t copy = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append(&copy, core::text(good)));
    spec::manifest_t manifest = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::view(&copy)));
    memset(copy.bytes.data, 'x', copy.bytes.count);
    core::destroy(&copy);
    PYCO_SCRIPT_CHECK(context, manifest.problems.count == 0 && manifest.entries.count == 2);
    const spec::manifest_entry_t *first = spec::entry_for(&manifest, 0);
    PYCO_SCRIPT_CHECK(context, first && first->line == 3 && _is(first->feature, "generics") && _is(first->anchor, "first") && _is(first->file, "fixture.md"));
    PYCO_SCRIPT_CHECK(context, !spec::entry_for(&manifest, 1) && spec::entry_for(&manifest, 2) && spec::entry_for(&manifest, 2)->line == 4);
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

void an_example_past_the_interpreters_cap_fails(test::context_t *context)
{
    // AQ198: an example whose run the interpreter's cap ends (interpreter::RUN_BYTES_MOST: a `reserve` of 300,000,000
    // `int`s asks 4 GiB of it) fails with one `internal` mismatch, as one whose VM run passes the VM's cap does, never
    // passing unjudged. The mismatch is the plain run's, which is judged first (005-06-3d, AY3): the optimized run's
    // cap gives one `internal` mismatch too, so a count alone would pass a plain run passed on unjudged.
    static const char CHAPTER[] = "```pyco\nmain :: function() int {\n    values := []int{}\n    values.reserve(int64(300_000_000))   # expect trap out_of_memory\n    return values.length()\n}\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 1 && specification.problems.count == 0);
    spec::manifest_t manifest = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::text("")) && manifest.problems.count == 0);
    spec::judgement_t judgement = {};
    PYCO_SCRIPT_REQUIRE(context, spec::judge(context->allocator, &specification, &manifest, 0, &judgement));
    bool internal = judgement.comparison.mismatches.count == 1 && judgement.comparison.mismatches.data[0].kind == spec::mismatch_kind_t::internal &&
                    core::starts_with(core::view(&judgement.compiled.internal), core::text("the run passed the interpreter's cap"));
    if (judgement.verdict != spec::verdict_t::failed || !internal)
    {
        printf("an example past the interpreter's cap: verdict %u, %u mismatches\n", static_cast<uint32_t>(judgement.verdict), judgement.comparison.mismatches.count);
    }
    PYCO_SCRIPT_CHECK(context, judgement.verdict == spec::verdict_t::failed && internal);
    spec::destroy(&judgement);
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

void a_deep_tree_is_written_whole(test::context_t *context)
{
    // AQ231: the runner's result writer walks an array as a frame of its stack, so a tree as deep as its data (06 R25)
    // is written without the writer recursing: a tree 100,000 deep returned from `main`, whose VM run compile() writes
    // and compares, and whose plain run is written here, each in full against the text built below.
    static const char CHAPTER[] = "```pyco\nnode :: struct { value int, children []node }\n\nmain :: function() node {\n    tree := node{ .value = -1 }\n"
                                  "    for index in 0 ..< 100000 {\n        outer := node{ .value = index }\n        outer.children.push(tree)\n        tree = outer\n    }\n"
                                  "    return tree\n}\n```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 1 && specification.problems.count == 0);
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, 0, &compiled));
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    bool built = true;
    for (int32_t value = 99999; value >= 0 && built; value--)
    {
        built = core::append(&expected, core::text("node { .value = ")) && core::append_integer(&expected, value) && core::append(&expected, core::text(", .children = ["));
    }
    built = built && core::append(&expected, core::text("node { .value = -1, .children = []node{} }"));
    for (uint32_t level = 0; level < 100000 && built; level++)
    {
        built = core::append(&expected, core::text("] }"));
    }
    PYCO_SCRIPT_REQUIRE(context, built);
    core::string_builder_t written = {.bytes = {.allocator = context->allocator}};
    bool ran = compiled.internal.bytes.count == 0 && compiled.outcome.trap == ir::trap_t::none && spec::append_results(&written, &compiled, &compiled.outcome);
    bool same = ran && core::equal(core::view(&written), core::view(&expected));
    if (!same)
    {
        printf("a deep tree: ran %d, internal `%.*s`, %u bytes written of %u\n", ran ? 1 : 0, static_cast<int>(compiled.internal.bytes.count), compiled.internal.bytes.data, written.bytes.count,
               expected.bytes.count);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&written.bytes);
    core::destroy(&expected.bytes);
    spec::destroy(&compiled);
    spec::destroy(&specification);
}
