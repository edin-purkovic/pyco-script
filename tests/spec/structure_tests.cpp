// tests/spec/structure_tests.cpp - the structural checks (structure.cpp) on fixtures, listed in run_tests.cpp's table
// (plans/003 03 R5): each check given a chapter that breaks it, and required to find exactly the problems it should, at
// their lines, and nothing in a chapter that keeps its rule. The carriage-return rule (AG4) is the reader's and the
// manifest's.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco;

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

struct _expected_t
{
    const char *path;
    uint32_t line;
    const char *message;
};

typedef bool (*_check_t)(const spec::specification_t *specification, spec::findings_t *findings);

// Whether `problems` are exactly `expected`, in order; when not, what was found is printed under `name`.
static bool _same_problems(const char *name, core::view_t<const spec::problem_t> problems, const _expected_t *expected, uint32_t count)
{
    bool same = problems.count == count;
    for (uint32_t index = 0; index < count && same; index++)
    {
        same = _is(problems.data[index].path, expected[index].path) && problems.data[index].line == expected[index].line && _is(problems.data[index].message, expected[index].message);
    }
    if (!same)
    {
        printf("%s: %u problems\n", name, problems.count);
        for (uint32_t index = 0; index < problems.count; index++)
        {
            const spec::problem_t &problem = problems.data[index];
            printf("  %.*s:%u: %.*s\n", static_cast<int>(problem.path.length), problem.path.data, problem.line, static_cast<int>(problem.message.length), problem.message.data);
        }
    }
    return same;
}

// What `check` finds in `specification` is exactly `expected`.
static bool _finds(test::context_t *context, const char *name, const spec::specification_t *specification, _check_t check, const _expected_t *expected, uint32_t count)
{
    spec::findings_t findings = {.allocator = context->allocator};
    bool same = check(specification, &findings) && _same_problems(name, {.data = findings.problems.data, .count = findings.problems.count}, expected, count);
    spec::destroy(&findings);
    return same;
}

// One example, the fence at line 3 and the body's first line at 4, read and checked.
static bool _example_finds(test::context_t *context, const char *body, _check_t check, const _expected_t *expected, uint32_t count)
{
    char chapter[1024];
    snprintf(chapter, sizeof(chapter), "# Fixture\n\n```pyco\n%s```\n", body);
    spec::specification_t specification = {};
    bool read = read_fixture(context, chapter, &specification) && specification.problems.count == 0;
    bool same = read && _finds(context, body, &specification, check, expected, count);
    spec::destroy(&specification);
    return same;
}

static const char FIXTURE[] = "docs/language/fixture.md";

void fences_have_known_info_strings(test::context_t *context)
{
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "```\n"
                                  "x\n"
                                  "```\n"
                                  "\n"
                                  "```python\n"
                                  "x\n"
                                  "```\n"
                                  "\n"
                                  "```json\n"
                                  "{}\n"
                                  "```\n"
                                  "\n"
                                  "```notation\n"
                                  "x = y .\n"
                                  "```\n";
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    static const _expected_t EXPECTED[] = {
        {FIXTURE, 3, "a fence without an info string"},
        {FIXTURE, 7, "a fence whose info string `python` is none of pyco, pyco-bytes, grammar, json and notation"},
    };
    PYCO_CHECK(context, _finds(context, "fences", &specification, spec::check_fences, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
}

void outcome_tags_stand_where_they_must(test::context_t *context)
{
    // Where each tag stands, and one outcome (docs/language README "One outcome"), each at its line.
    struct row_t
    {
        const char *body;
        _expected_t problem; // a zero line when the example keeps every rule
    };
    static const char *const OWN_LINE = "a `# expect emitted:` or `# expect log:` tag stands on a line of its own";
    static const char *const ERRORS = "an example with error tags has no outcome, emitted or log tag";
    static const row_t ROWS[] = {
        {"x := 1   # expect: 1\n", {FIXTURE, 4, "a `# expect:` tag stands on a line of its own"}},
        {"x := 1\n# expect trap integer_overflow\n", {FIXTURE, 5, "a `# expect trap` tag stands on the line of the code that traps"}},
        {"x := 1   # expect emitted: test.happened(1)\n# expect: 1\n", {FIXTURE, 4, OWN_LINE}},
        {"x := 1   # expect log: \"a\"\n# expect: 1\n", {FIXTURE, 4, OWN_LINE}},
        {"main\n", {FIXTURE, 3, "an example without a tag"}},
        {"x   # expect error E0121 at \"x\"\n# expect: 1\n", {FIXTURE, 3, ERRORS}},
        {"x   # expect error E0121 at \"x\"\n# expect emitted: test.happened(1)\n", {FIXTURE, 3, ERRORS}},
        {"main\n# expect log: \"a\"\n", {FIXTURE, 3, "an example without error tags has exactly one outcome tag, `# expect:` or `# expect trap`; this one has 0"}},
        {"main\n# expect: 1\n# expect: 2\n", {FIXTURE, 3, "an example without error tags has exactly one outcome tag, `# expect:` or `# expect trap`; this one has 2"}},
        {"x   # expect error E0121 at \"x\"\ny   # expect warning W0201 at \"y\"\n",
         {FIXTURE, 3, "an example with error tags has no warning tag, since a module that has an error reports no warnings"}},
        {"main\n# expect: 1\n# expect emitted: test.happened(1)\n# expect emitted: test.happened(2)\n",
         {FIXTURE, 3, "an example has one `# expect emitted:` tag at most, listing every event it emits; this one has 2"}},
        {"main\n# expect: 1\n# expect emitted: test.happened(1), test.happened(2)\n# expect log: \"a\"\n# expect log: \"b\"\n", {}},
        {"x := 1   # expect trap integer_overflow\n", {}},
        {"main\n    # expect: 1\n", {}},
        {"x   # expect warning W0201 at \"x\"\n# expect: 1\n# expect emitted: test.happened(1)\n# expect log: \"a\"\n", {}},
    };
    for (uint32_t row = 0; row < PYCO_COUNT_OF(ROWS); row++)
    {
        PYCO_CHECK(context, _example_finds(context, ROWS[row].body, spec::check_outcomes, &ROWS[row].problem, ROWS[row].problem.line ? 1 : 0));
    }
}

void every_example_has_main(test::context_t *context)
{
    // On main.pyco's tree: a function definition named `main`, after any annotations, async or generic, or an error
    // item the parser made of one it could not read, which begins `main :: function`; `main :: 1 +`, an error item
    // too, is no function (AH2). Only E2006's example may lack it.
    static const _expected_t LACKS[] = {{FIXTURE, 3, "an example whose main.pyco defines no function `main`, which only E2006's example may lack"}};
    struct row_t
    {
        const char *body;
        bool lacks;
    };
    static const row_t ROWS[] = {
        {"x :: 1\n# expect: 1\n", true},
        {"main :: 1\n# expect: 1\n", true},
        {"helper :: function() int {\n    return 1\n}\n# expect: 1\n", true},
        {"import shapes\n# expect: 1\n# file: shapes.pyco\nmain :: function() int {\n    return 1\n}\n", true},
        {"main :: function() int {\n    return 1\n}\n# expect: 1\n", false},
        {"@test_entry\nmain :: async function() {\n}\n# expect: 1\n", false},
        {"main :: function[T]() int {\n    return 1\n}\n# expect: 1\n", false},
        {"x := 1   # expect error E2006 at \"x\"\n", false},
        {"main :: function() int {\n    return 1\n# expect error E0121 at end\n", false},
        {"main :: async function() {\n# expect error E0121 at end\n", false},
        {"x :: function() int {\n    return 1\n# expect error E0121 at end\n", true},
        {"main :: 1 +\n# expect error E0121 at end\n", true},
    };
    for (uint32_t row = 0; row < PYCO_COUNT_OF(ROWS); row++)
    {
        PYCO_CHECK(context, _example_finds(context, ROWS[row].body, spec::check_main, LACKS, ROWS[row].lacks ? 1 : 0));
    }
}

void catalogue_and_tags_agree(test::context_t *context)
{
    // Every catalogue code tagged, a retired one or one the library's tests show by none, every tagged code in the
    // catalogue, and every code the docs mention, once per file at its first mention.
    static const char CATALOGUE[] = "# Diagnostics\n"
                                    "\n"
                                    "| Code | Meaning | Where |\n"
                                    "|---|---|---|\n"
                                    "| E0201 | A name declared twice | here |\n"
                                    "| E0202 | Retired in 001/03: an undefined name | here |\n"
                                    "| E0203 | Never tagged | here |\n"
                                    "| E9904 | A compilation too large. Shown by the library's tests, not by an example | here |\n";
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "```pyco\n"
                                  "x := 1   # expect error E0201 at \"x\"\n"
                                  "y := 1   # expect error E0202 at \"y\"\n"
                                  "z := 1   # expect error E9904 at \"z\"\n"
                                  "w := 1   # expect error E0204 at \"w\"\n"
                                  "```\n"
                                  "\n"
                                  "E0299 is mentioned here, and so is E0201, and E0204 again.\n";
    const spec::document_source_t chapters[] = {
        {.name = core::text("fixture.md"), .text = core::text(CHAPTER)},
        {.name = core::text("diagnostics.md"), .text = core::text(CATALOGUE)},
    };
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_documents(context, chapters, PYCO_COUNT_OF(chapters), "", &specification) && specification.problems.count == 0);
    PYCO_REQUIRE(context, specification.catalogue.count == 4 && specification.catalogue.data[1].retired && specification.catalogue.data[3].shown_by_library_tests);
    static const char DIAGNOSTICS[] = "docs/language/diagnostics.md";
    static const _expected_t EXPECTED[] = {
        {DIAGNOSTICS, 6, "the retired code `E0202` has an example tag"},
        {DIAGNOSTICS, 7, "the catalogue code `E0203` has no example tag"},
        {DIAGNOSTICS, 8, "the code `E9904` is one the library's tests show, and has an example tag"},
        {FIXTURE, 7, "the tagged code `E0204` is not in the catalogue"},
        {FIXTURE, 7, "`E0204` is mentioned, and is not in the catalogue"},
        {FIXTURE, 10, "`E0299` is mentioned, and is not in the catalogue"},
    };
    PYCO_CHECK(context, _finds(context, "codes", &specification, spec::check_codes, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
}

void traps_are_tagged_and_known(test::context_t *context)
{
    // Trap rows are read under `## Traps` alone (AH3): the row of the same form under `## Other` is no trap.
    static const char CATALOGUE[] = "# Diagnostics\n"
                                    "\n"
                                    "## Traps\n"
                                    "\n"
                                    "| Trap | Meaning |\n"
                                    "|---|---|\n"
                                    "| `integer_overflow` | Overflow |\n"
                                    "| `division_by_zero` | By zero |\n"
                                    "\n"
                                    "## Other\n"
                                    "\n"
                                    "| `not_a_trap` | A table of another section |\n";
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "```pyco\n"
                                  "a := 1   # expect trap integer_overflow\n"
                                  "b := 1   # expect trap shift_out_of_range\n"
                                  "c := 1   # expect trap test.refused\n"
                                  "d := 1   # expect trap test.missing\n"
                                  "```\n";
    const spec::document_source_t chapters[] = {
        {.name = core::text("fixture.md"), .text = core::text(CHAPTER)},
        {.name = core::text("diagnostics.md"), .text = core::text(CATALOGUE)},
    };
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_documents(context, chapters, PYCO_COUNT_OF(chapters), "The test host traps with `test.refused`.\n", &specification) && specification.problems.count == 0);
    PYCO_REQUIRE(context, specification.traps.count == 2 && _is(specification.traps.data[1].name, "division_by_zero") && specification.traps.data[1].line == 8);
    static const _expected_t EXPECTED[] = {
        {"docs/language/diagnostics.md", 8, "the catalogue trap `division_by_zero` has no example tag"},
        {FIXTURE, 5, "the tagged trap `shift_out_of_range` is not in the catalogue"},
        {FIXTURE, 7, "the host trap `test.missing` is not one the README's test host defines"},
    };
    PYCO_CHECK(context, _finds(context, "traps", &specification, spec::check_traps, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
}

void grammar_agrees_with_its_chapters(test::context_t *context)
{
    // A grammar that keeps every rule (001/05), then each rule broken by one edit, with exactly the problems it makes.
    static const char GRAMMAR[] = "# Grammar\n"                                // 1
                                  "\n"                                         // 2
                                  "```grammar\n"                               // 3
                                  "module = { item } .\n"                      // 4
                                  "item   = name\n"                            // 5
                                  "       | number .\n"                        // 6
                                  "name   = letter_character .\n"              // 7
                                  "number = digit_character .\n"               // 8
                                  "```\n"                                      // 9
                                  "\n"                                         // 10
                                  "- `module`, `item`: [01](01-one.md#one).\n" // 11
                                  "- `name`,\n"                                // 12
                                  "  `number`: [01](01-one.md#one).\n";        // 13, a name on the next line
    static const char ONE[] = "# One\n"
                              "\n"
                              "```grammar\n"
                              "item = name | number .\n"
                              "```\n";
    static const char G[] = "docs/language/grammar.md";
    static const char C[] = "docs/language/01-one.md";
    struct row_t
    {
        bool in_grammar; // the edit is to grammar.md, else to 01-one.md
        const char *old_text;
        const char *new_text;
        _expected_t problems[2];
        uint32_t count;
    };
    static const row_t ROWS[] = {
        {true, "", "", {}, 0},
        {true, "number = digit_character .\n```", "number = digit_character .\nItem = name .\n```", {{G, 9, "a grammar line that is neither a production nor its continuation"}}, 1},
        {true, "number = digit_character .\n", "number = digit_character\n", {{G, 8, "production `number` does not end with ` .`"}}, 1},
        {true, "number = digit_character .\n", "number = digit_character .\nname = digit_character .\n", {{G, 9, "production `name` is defined twice"}}, 1},
        {true, "number = digit_character .\n", "number = digit .\n", {{G, 8, "production `number` uses `digit`, which grammar.md does not define"}}, 1},
        {true, "number = digit_character .\n```\n\n- `module`, `item`: [01](01-one.md#one).\n- `name`,\n  `number`: [01](01-one.md#one).\n", "number = digit_character .\norphan = name .\n```\n\n- `module`, `item`: [01](01-one.md#one).\n- `name`,\n  `number`: [01](01-one.md#one).\n- `orphan`: [01](01-one.md#one).\n", {{G, 9, "production `orphan` is not reached from `module`"}}, 1},
        {false, "item = name | number .", "item = number | name .", {{C, 4, "production `item` differs from grammar.md's: number | name ."}}, 1},
        {false, "item = name | number .\n", "item = name | number .\nghost = name .\n", {{C, 5, "production `ghost` is not in grammar.md"}}, 1},
        {true, "- `name`,\n  `number`: [01](01-one.md#one).\n", "", {{G, 7, "production `name` has no bullet naming its chapter"}, {G, 8, "production `number` has no bullet naming its chapter"}}, 2},
        {true, "- `name`,\n  `number`: [01](01-one.md#one).\n", "- `name`,\n  `number`: [01](01-one.md#one).\n- `name`: [01](01-one.md#one).\n", {{G, 14, "production `name` has two bullets"}}, 1},
        {true, "- `module`, `item`: [01](01-one.md#one).\n", "- `module`, `item`: the start.\n", {{G, 11, "the bullet of `module` links no chapter"}, {G, 11, "the bullet of `item` links no chapter"}}, 2},
        {true, "- `module`, `item`: [01](01-one.md#one).\n", "- `module`, `item`: [02](02-two.md#two).\n", {{G, 11, "the bullet of `item` links none of the chapters that write it"}}, 1},
    };
    for (uint32_t row = 0; row < PYCO_COUNT_OF(ROWS); row++)
    {
        char grammar[1024];
        char one[512];
        snprintf(grammar, sizeof(grammar), "%s", GRAMMAR);
        snprintf(one, sizeof(one), "%s", ONE);
        char *edited = ROWS[row].in_grammar ? grammar : one;
        size_t size = ROWS[row].in_grammar ? sizeof(grammar) : sizeof(one);
        char *found = ROWS[row].old_text[0] ? strstr(edited, ROWS[row].old_text) : nullptr;
        PYCO_REQUIRE(context, !ROWS[row].old_text[0] || found);
        if (found)
        {
            char after[1024];
            snprintf(after, sizeof(after), "%s", found + strlen(ROWS[row].old_text));
            snprintf(found, size - static_cast<size_t>(found - edited), "%s%s", ROWS[row].new_text, after);
        }
        const spec::document_source_t chapters[] = {
            {.name = core::text("01-one.md"), .text = core::text(one)},
            {.name = core::text("02-two.md"), .text = core::text("# Two\n")},
            {.name = core::text("grammar.md"), .text = core::text(grammar)},
        };
        spec::specification_t specification = {};
        PYCO_REQUIRE(context, read_documents(context, chapters, PYCO_COUNT_OF(chapters), "", &specification) && specification.problems.count == 0);
        char name[32];
        snprintf(name, sizeof(name), "grammar row %u", row);
        PYCO_CHECK(context, _finds(context, name, &specification, spec::check_grammar, ROWS[row].problems, ROWS[row].count));
        spec::destroy(&specification);
    }
}

void links_and_anchors_resolve(test::context_t *context)
{
    // Links to a file of docs/language and to an anchor in one, outside fences; links out of docs/language are not
    // this check's.
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "See [a](fixture.md#fixture), [b](#fixture) and [c](missing.md).\n"
                                  "See [d](fixture.md#nowhere), [e](#nowhere) and [f](https://example.com/x.md).\n"
                                  "See [g](../claude/layout.md) and [h](README.md#chapters).\n"
                                  "\n"
                                  "```json\n"
                                  "[i](missing-too.md)\n"
                                  "```\n";
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_fixture(context, CHAPTER, &specification) && specification.problems.count == 0);
    static const _expected_t EXPECTED[] = {
        {FIXTURE, 3, "a link to `missing.md`, which docs/language does not have"},
        {FIXTURE, 4, "a link to `fixture.md#nowhere`, an anchor fixture.md does not have"},
        {FIXTURE, 4, "a link to `#nowhere`, an anchor fixture.md does not have"},
    };
    PYCO_CHECK(context, _finds(context, "links", &specification, spec::check_links, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
}

void anchors_are_unique_in_a_file(test::context_t *context)
{
    // Two headings that make one anchor, in one file; the README's `# Fixture` and the chapter's are in two (K5).
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_fixture(context, "# Fixture\n\n## Same\n\n## Same!\n\n## Other\n", &specification));
    static const _expected_t EXPECTED[] = {{FIXTURE, 5, "the heading's anchor `same` is also line 3's, so a link cannot tell them apart"}};
    PYCO_CHECK(context, _finds(context, "anchors", &specification, spec::check_anchors, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
}

void prose_fits_120_columns(test::context_t *context)
{
    // Code points, not bytes; a table row and a fenced line may be longer.
    core::string_builder_t chapter = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, core::append(&chapter, core::text("# Fixture\n\n")));                                                                                             // 1, 2
    PYCO_REQUIRE(context, core::append_repeated(&chapter, 'a', 121) && core::append(&chapter, core::text("\n\n")));                                                         // 3, 4
    PYCO_REQUIRE(context, core::append_repeated(&chapter, 'b', 120) && core::append(&chapter, core::text("\n\n")));                                                         // 5, 6
    PYCO_REQUIRE(context, core::append(&chapter, core::text("| ")) && core::append_repeated(&chapter, 'c', 130) && core::append(&chapter, core::text(" |\n\n")));           // 7, 8
    PYCO_REQUIRE(context, core::append(&chapter, core::text("```json\n")) && core::append_repeated(&chapter, 'd', 130) && core::append(&chapter, core::text("\n```\n\n"))); // 9-12
    for (uint32_t index = 0; index < 120; index++)
    {
        PYCO_REQUIRE(context, core::append(&chapter, core::text("\xC3\xA9"))); // 13: 120 code points in 240 bytes
    }
    PYCO_REQUIRE(context, core::append(&chapter, core::text("\n")) && core::append_byte(&chapter, '\0'));
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_fixture(context, chapter.bytes.data, &specification));
    static const _expected_t EXPECTED[] = {{FIXTURE, 3, "a prose line of 121 columns, past the 120 that prose keeps to"}};
    PYCO_CHECK(context, _finds(context, "prose", &specification, spec::check_prose, EXPECTED, PYCO_COUNT_OF(EXPECTED)));
    spec::destroy(&specification);
    core::destroy(&chapter);
}

void files_end_lines_with_line_feeds(test::context_t *context)
{
    // AG4: a carriage return is one problem per file, at its first, that names the rule; a `pyco-bytes` block writes
    // the byte as `\x0D`, which is no carriage return in the file.
    static const char RULE[] = "a carriage return: the files of docs/language end their lines with a line feed alone, and a `pyco-bytes` block writes the byte as `\\x0D`";
    struct row_t
    {
        const char *chapter;
        uint32_t line; // 0 when the file has no carriage return
    };
    static const row_t ROWS[] = {
        {"# Fixture\r\n\r\nText.\r\n", 1},
        {"# Fixture\n\nText.\r\nMore.\r\n", 3},
        {"# Fixture\n\n```pyco-bytes\nmain\\x0D\n# expect: 1\n```\n", 0},
    };
    for (uint32_t row = 0; row < PYCO_COUNT_OF(ROWS); row++)
    {
        spec::specification_t specification = {};
        PYCO_REQUIRE(context, read_fixture(context, ROWS[row].chapter, &specification));
        _expected_t expected = {FIXTURE, ROWS[row].line, RULE};
        PYCO_CHECK(context, _same_problems("line feeds", {.data = specification.problems.data, .count = specification.problems.count}, &expected, ROWS[row].line ? 1 : 0));
        spec::destroy(&specification);
    }
    // The manifest's lines end the same way: the carriage return's problem comes first, at its line.
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_fixture(context, "# Fixture\n", &specification));
    spec::manifest_t manifest = {.allocator = context->allocator};
    PYCO_REQUIRE(context, spec::read_manifest(&manifest, &specification, core::text("tests/spec/unsupported.txt"), core::text("# a header\r\nfixture.md#fixture 0000000000000000 generics\r\n")));
    PYCO_CHECK(context, manifest.problems.count >= 1 && manifest.problems.data[0].line == 1 && _is(manifest.problems.data[0].message, "a carriage return: the manifest ends its lines with a line feed alone"));
    spec::destroy(&manifest);
    spec::destroy(&specification);
}

void structure_counts_count_each_kind(test::context_t *context)
{
    // The counts the structural checks' case prints, as check_spec.py printed them (R5's agreement row).
    static const char CHAPTER[] = "# Fixture\n"
                                  "\n"
                                  "```pyco\nmain\n# expect: 1\n# file: a.pyco\nx\n# file: b.pyco\ny\n```\n"
                                  "\n"
                                  "```pyco\nx := 1   # expect trap integer_overflow\n```\n"
                                  "\n"
                                  "```pyco-bytes\nx   # expect error E0201 at \"x\"\n```\n"
                                  "\n"
                                  "```grammar\nitem = name .\n```\n"
                                  "\n"
                                  "```json\n{}\n```\n";
    static const char CATALOGUE[] = "# Diagnostics\n"
                                    "\n"
                                    "| E0201 | Twice | here |\n"
                                    "| E0202 | Retired in 001/03: gone | here |\n"
                                    "| E9904 | Large. Shown by the library's tests, not by an example | here |\n"
                                    "\n"
                                    "## Traps\n"
                                    "\n"
                                    "| `integer_overflow` | Overflow |\n"
                                    "| `division_by_zero` | By zero |\n";
    static const char GRAMMAR[] = "# Grammar\n\n```grammar\nmodule = { item } .\nitem = name .\nname = letter_character .\n```\n";
    const spec::document_source_t chapters[] = {
        {.name = core::text("fixture.md"), .text = core::text(CHAPTER)},
        {.name = core::text("diagnostics.md"), .text = core::text(CATALOGUE)},
        {.name = core::text("grammar.md"), .text = core::text(GRAMMAR)},
    };
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_documents(context, chapters, PYCO_COUNT_OF(chapters), "", &specification) && specification.problems.count == 0);
    spec::structure_counts_t counts = {};
    PYCO_REQUIRE(context, spec::count_structure(&specification, &counts));
    PYCO_CHECK(context, counts.pyco_blocks == 2 && counts.bytes_blocks == 1 && counts.grammar_blocks == 2 && counts.other_blocks == 1);
    PYCO_CHECK(context, counts.example_files == 5 && counts.file_markers == 2);
    PYCO_CHECK(context, counts.grammar_productions == 3 && counts.other_productions == 1);
    PYCO_CHECK(context, counts.codes == 3 && counts.retired_codes == 1 && counts.library_codes == 1 && counts.traps == 2);
    PYCO_CHECK(context, counts.tagged_codes == 1 && counts.tagged_traps == 1);
    spec::destroy(&specification);
}
