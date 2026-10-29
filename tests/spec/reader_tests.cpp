// tests/spec/reader_tests.cpp - the reader (reader.cpp) on fixtures in memory, listed in run_tests.cpp's table: the
// order the chapter table gives the files, examples split into their files, every kind of tag and place, `pyco-bytes`
// blocks, and each problem the reader reports, at its line.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char FIXTURE_README[] = "# Fixture\n"
                                     "\n"
                                     "## Chapters\n"
                                     "\n"
                                     "| # | Chapter | What it covers |\n"
                                     "|---|---|---|\n"
                                     "| 01 | [Fixture](fixture.md) | The case's chapter |\n";

bool read_fixture(test::context_t *context, const char *chapter, spec::specification_t *specification)
{
    const spec::document_source_t sources[] = {
        {.name = core::text("README.md"), .text = core::text(FIXTURE_README)},
        {.name = core::text("fixture.md"), .text = core::text(chapter)},
    };
    *specification = {.allocator = context->allocator};
    return spec::read(specification, {.data = sources, .count = PYCO_SCRIPT_COUNT_OF(sources)});
}

bool read_documents(test::context_t *context, const spec::document_source_t *chapters, uint32_t count, const char *readme_extra, spec::specification_t *specification)
{
    // The README's chapter table lists every chapter, in the order given; `readme_extra` follows the table.
    core::string_builder_t readme = {.bytes = {.allocator = context->allocator}};
    core::array_t<spec::document_source_t> sources = {.allocator = context->allocator};
    bool built = core::append(&readme, core::text("# Fixture\n\n## Chapters\n\n| # | Chapter |\n|---|---|\n"));
    for (uint32_t index = 0; index < count && built; index++)
    {
        built = core::append(&readme, core::text("| | [A chapter](")) && core::append(&readme, chapters[index].name) && core::append(&readme, core::text(") |\n"));
    }
    built = built && core::append(&readme, core::text("\n")) && core::append(&readme, core::text(readme_extra)) &&
            core::push(&sources, spec::document_source_t{.name = core::text("README.md"), .text = core::view(&readme)});
    for (uint32_t index = 0; index < count && built; index++)
    {
        built = core::push(&sources, chapters[index]);
    }
    *specification = {.allocator = context->allocator};
    bool read = built && spec::read(specification, {.data = sources.data, .count = sources.count});
    core::destroy(&sources);
    core::destroy(&readme);
    return read;
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// The offset of the `occurrence`-th `needle` in `text`, from 1; the text's length when there is none.
static uint32_t _offset_of(core::string_view_t text, const char *needle, uint32_t occurrence = 1)
{
    uint32_t start = 0;
    for (uint32_t seen = 0; seen < occurrence; seen++)
    {
        uint32_t found = 0;
        if (!core::find(core::slice(text, start, text.length), core::text(needle), &found))
        {
            return text.length;
        }
        start += found + (seen + 1 < occurrence ? 1 : 0);
    }
    return start;
}

void reader_orders_files_by_the_chapter_table(test::context_t *context)
{
    // README.md, then the table's files in its order, then the rest by name, each of those a problem; a file the table
    // lists that is missing, or lists twice, is a problem at the table's row (R1, and R2's order).
    static const char README[] = "# Pyco Script\n"
                                 "\n"
                                 "## Chapters\n"
                                 "\n"
                                 "| # | Chapter |\n"
                                 "|---|---|\n"
                                 "| 01 | [Bee](b.md) |\n"
                                 "| 02 | [Ay](a.md) |\n"
                                 "| 03 | [Missing](missing.md) |\n"
                                 "| 04 | [Bee again](b.md#a-section) |\n"
                                 "\n"
                                 "A link in prose to [Ay](a.md) is no row.\n";
    const spec::document_source_t sources[] = {
        {.name = core::text("zeta.md"), .text = core::text("# Zeta\n")},
        {.name = core::text("b.md"), .text = core::text("# Bee\n")},
        {.name = core::text("README.md"), .text = core::text(README)},
        {.name = core::text("a.md"), .text = core::text("# Ay\n")},
        {.name = core::text("alpha.md"), .text = core::text("# Alpha\n")},
    };
    spec::specification_t specification = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read(&specification, {.data = sources, .count = PYCO_SCRIPT_COUNT_OF(sources)}));
    static const char *const ORDER[] = {"README.md", "b.md", "a.md", "alpha.md", "zeta.md"};
    PYCO_SCRIPT_REQUIRE(context, specification.documents.count == PYCO_SCRIPT_COUNT_OF(ORDER));
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ORDER); index++)
    {
        PYCO_SCRIPT_CHECK(context, _is(specification.documents.data[index].name, ORDER[index]));
        PYCO_SCRIPT_CHECK(context, specification.documents.data[index].listed == (index < 3));
    }
    PYCO_SCRIPT_CHECK(context, _is(specification.documents.data[1].path, "docs/language/b.md"));
    // The row `b.md#a-section` links a section, not a file, so it is no row; `missing.md` is, at line 9.
    struct problem_row_t
    {
        const char *path;
        uint32_t line;
        const char *message;
    };
    static const problem_row_t PROBLEMS[] = {
        {"docs/language/README.md", 9, "the chapter table lists `missing.md`, which docs/language does not have"},
        {"docs/language/alpha.md", 1, "`alpha.md` is in docs/language, but the README's chapter table does not list it"},
        {"docs/language/zeta.md", 1, "`zeta.md` is in docs/language, but the README's chapter table does not list it"},
    };
    PYCO_SCRIPT_REQUIRE(context, specification.problems.count == PYCO_SCRIPT_COUNT_OF(PROBLEMS));
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROBLEMS); index++)
    {
        const spec::problem_t &problem = specification.problems.data[index];
        PYCO_SCRIPT_CHECK(context, _is(problem.path, PROBLEMS[index].path) && problem.line == PROBLEMS[index].line && _is(problem.message, PROBLEMS[index].message));
    }
    spec::destroy(&specification);

    // A file the table lists twice.
    static const char TWICE[] = "## Chapters\n\n| 01 | [Bee](b.md) |\n| 02 | [Bee](b.md) |\n";
    const spec::document_source_t twice[] = {
        {.name = core::text("README.md"), .text = core::text(TWICE)},
        {.name = core::text("b.md"), .text = core::text("# Bee\n")},
    };
    specification = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read(&specification, {.data = twice, .count = PYCO_SCRIPT_COUNT_OF(twice)}));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 1 && specification.problems.data[0].line == 4 && _is(specification.problems.data[0].message, "the chapter table lists `b.md` twice"));
    spec::destroy(&specification);

    // No README: every file by name, and the one problem.
    specification = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::read(&specification, {.data = sources, .count = 2}));
    PYCO_SCRIPT_CHECK(context, specification.documents.count == 2 && _is(specification.documents.data[0].name, "b.md") && _is(specification.documents.data[1].name, "zeta.md"));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 3 && _is(specification.problems.data[0].message, "docs/language has no README.md, whose chapter table orders its files"));
    spec::destroy(&specification);
}

void reader_splits_examples_into_files(test::context_t *context)
{
    // The text before the first marker is main.pyco; each marker starts the next file and is in none (README "Programs
    // of several files"). Each example knows its section's anchor, its fence and its Markdown lines.
    static const char CHAPTER[] = "# Fixture\n"                           // 1
                                  "\n"                                    // 2
                                  "## First section\n"                    // 3
                                  "\n"                                    // 4
                                  "```pyco\n"                             // 5
                                  "main :: function() int {\n"            // 6
                                  "    return shapes.area()\n"            // 7
                                  "}\n"                                   // 8
                                  "# file: shapes.pyco\n"                 // 9
                                  "export area :: function() int {\n"     // 10
                                  "    return 1\n"                        // 11
                                  "}\n"                                   // 12
                                  "# file: gfx/mesh.pyco\n"               // 13
                                  "x :: 1\n"                              // 14
                                  "```\n"                                 // 15
                                  "\n"                                    // 16
                                  "### Second, more: `code`\n"            // 17
                                  "\n"                                    // 18
                                  "```json\n"                             // 19
                                  "{}\n"                                  // 20
                                  "```\n"                                 // 21
                                  "\n"                                    // 22
                                  "```pyco\n"                             // 23
                                  "main :: function() int { return 1 }\n" // 24
                                  "# expect: 1\n"                         // 25
                                  "```\n";                                // 26
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_CHECK_EQUAL(context, specification.problems.count, 0u);
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 2 && specification.fences.count == 3);
    PYCO_SCRIPT_CHECK(context, _is(specification.fences.data[1].info, "json") && specification.fences.data[1].line == 19 && _is(specification.fences.data[1].body, "{}\n"));
    const spec::example_t &first = specification.examples.data[0];
    PYCO_SCRIPT_CHECK(context, _is(first.anchor, "first-section") && specification.fences.data[first.fence].line == 5 && !first.bytes);
    PYCO_SCRIPT_REQUIRE(context, first.file_count == 3);
    const spec::example_file_t *files = specification.files.data + first.first_file;
    PYCO_SCRIPT_CHECK(context, _is(files[0].path, "main.pyco") && _is(files[0].text, "main :: function() int {\n    return shapes.area()\n}\n") && files[0].offset == 0);
    PYCO_SCRIPT_CHECK(context, _is(files[1].path, "shapes.pyco") && _is(files[1].text, "export area :: function() int {\n    return 1\n}\n"));
    PYCO_SCRIPT_CHECK(context, _is(files[2].path, "gfx/mesh.pyco") && _is(files[2].text, "x :: 1\n"));
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 0, files[1].offset), 10u);
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 0, files[2].offset + 2), 14u);
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 0, first.text.length), 14u); // `at end`: the last line
    const spec::example_t &second = specification.examples.data[1];
    PYCO_SCRIPT_CHECK(context, _is(second.anchor, "second-more-code") && second.file_count == 1 && second.tag_count == 1);
    PYCO_SCRIPT_CHECK(context, second.hash == spec::manifest_hash(core::text("main :: function() int { return 1 }\n# expect: 1\n")));
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 1, specification.tags.data[second.first_tag].at), 25u);
    uint32_t found = 0;
    PYCO_SCRIPT_CHECK(context, spec::find_example(&specification, core::text("fixture.md"), core::text("second-more-code"), 0, &found) && found == 1);
    PYCO_SCRIPT_CHECK(context, !spec::find_example(&specification, core::text("fixture.md"), core::text("first-section"), 1, &found));
    // The README's two headings come first.
    PYCO_SCRIPT_REQUIRE(context, specification.headings.count == 5);
    PYCO_SCRIPT_CHECK(context, _is(specification.headings.data[2].anchor, "fixture") && specification.headings.data[2].line == 1 && specification.headings.data[2].document == 1);
    spec::destroy(&specification);
}

void reader_reads_every_kind_of_tag(test::context_t *context)
{
    // Each tag kind, and each place resolved to the range it names: the n-th occurrence of a quoted text, in either
    // quote; the one character at a column, counted in code points; and the empty range after the file at `at end`.
    static const char CHAPTER[] = "```pyco\n"
                                  "main :: function() int {\n"
                                  "    a := \"x\" + \"x\"   # expect error E0201 at \"x\" (2)\n"
                                  "    \xC3\xA9 := 1   # expect error E0105 at column 5\n"
                                  "    b := 'q\"'   # expect warning W0201 at 'q\"'\n"
                                  "}\n"
                                  "# expect error E0121 at end\n"
                                  "# expect: 1, \"two\"\n"
                                  "# expect trap integer_overflow\n"
                                  "# expect trap test.refused\n"
                                  "# expect emitted: test.happened(3)\n"
                                  "# expect log: \"text\"\n"
                                  "```\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_CHECK_EQUAL(context, specification.problems.count, 0u);
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 1 && specification.examples.data[0].tag_count == 9);
    core::string_view_t text = specification.files.data[0].text;
    const spec::tag_t *tags = specification.tags.data;
    using code_t = diagnostics::code_t;
    uint32_t second_x = _offset_of(text, "x", 2); // `main`'s line has none, and `expect` holds the third
    PYCO_SCRIPT_CHECK(context, tags[0].kind == spec::tag_kind_t::error && tags[0].code == code_t::e0201);
    PYCO_SCRIPT_CHECK(context, tags[0].start == second_x && tags[0].end == second_x + 1);
    uint32_t e_acute = _offset_of(text, "\xC3\xA9");
    PYCO_SCRIPT_CHECK(context, tags[1].code == code_t::e0105 && tags[1].start == e_acute && tags[1].end == e_acute + 2);
    uint32_t quoted = _offset_of(text, "q\"");
    PYCO_SCRIPT_CHECK(context, tags[2].kind == spec::tag_kind_t::warning && tags[2].code == code_t::w0201 && tags[2].start == quoted && tags[2].end == quoted + 2);
    PYCO_SCRIPT_CHECK(context, tags[3].code == code_t::e0121 && tags[3].start == text.length && tags[3].end == text.length);
    PYCO_SCRIPT_CHECK(context, tags[4].kind == spec::tag_kind_t::value && _is(tags[4].text, "1, \"two\""));
    PYCO_SCRIPT_CHECK(context, tags[5].kind == spec::tag_kind_t::trap && _is(tags[5].text, "integer_overflow"));
    PYCO_SCRIPT_CHECK(context, tags[6].kind == spec::tag_kind_t::trap && _is(tags[6].text, "test.refused"));
    PYCO_SCRIPT_CHECK(context, tags[7].kind == spec::tag_kind_t::emitted && _is(tags[7].text, "test.happened(3)"));
    PYCO_SCRIPT_CHECK(context, tags[8].kind == spec::tag_kind_t::log && _is(tags[8].text, "\"text\""));
    PYCO_SCRIPT_CHECK_EQUAL(context, tags[0].at, _offset_of(text, "# expect"));
    spec::destroy(&specification);

    // Overlapping occurrences count (README "Quoted text"): in `aaa` the second `aa` starts at the second `a`. Counted
    // without overlaps, `aaa` would hold one `aa`, and the tag would name nothing.
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "```pyco\nX :: \"aaa\"   # expect error E0201 at \"aa\" (2)\n```\n", &specification));
    PYCO_SCRIPT_CHECK_EQUAL(context, specification.problems.count, 0u);
    PYCO_SCRIPT_REQUIRE(context, specification.tags.count == 1);
    uint32_t aaa = _offset_of(specification.files.data[0].text, "aaa");
    PYCO_SCRIPT_CHECK(context, specification.tags.data[0].start == aaa + 1 && specification.tags.data[0].end == aaa + 3);
    spec::destroy(&specification);
}

void reader_decodes_pyco_bytes(test::context_t *context)
{
    // `\xNN` is a byte and `\\` a backslash, and the Markdown lines are kept: `\x0A` makes a line the Markdown file
    // does not have, and a lone carriage return stays inside its line, so a tag after it is on the line it is on.
    static const char CHAPTER[] = "# Bytes\n"                                               // 1
                                  "\n"                                                      // 2
                                  "```pyco-bytes\n"                                         // 3
                                  "a\\x00b\\\\c\\x0Dd   # expect error E0102 at column 2\n" // 4
                                  "e\\x0af\n"                                               // 5
                                  "g\n"                                                     // 6
                                  "```\n";                                                  // 7
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, CHAPTER, &specification));
    PYCO_SCRIPT_CHECK_EQUAL(context, specification.problems.count, 0u);
    PYCO_SCRIPT_REQUIRE(context, specification.examples.count == 1);
    const spec::example_t &example = specification.examples.data[0];
    static const char DECODED[] = "a\0b\\c\rd   # expect error E0102 at column 2\ne\nf\ng\n";
    PYCO_SCRIPT_CHECK(context, example.bytes && core::equal(example.text, {.data = DECODED, .length = sizeof(DECODED) - 1}));
    PYCO_SCRIPT_REQUIRE(context, example.tag_count == 1);
    PYCO_SCRIPT_CHECK(context, specification.tags.data[example.first_tag].start == 1 && specification.tags.data[example.first_tag].end == 2);
    uint32_t f = static_cast<uint32_t>(strchr(DECODED + 3, 'f') - DECODED);
    uint32_t g = static_cast<uint32_t>(strchr(DECODED + 3, 'g') - DECODED);
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 0, f), 5u);
    PYCO_SCRIPT_CHECK_EQUAL(context, spec::markdown_line(&specification, 0, g), 6u);
    // The hash is of the block as written, not as decoded.
    PYCO_SCRIPT_CHECK(context, example.hash == spec::manifest_hash(core::text("a\\x00b\\\\c\\x0Dd   # expect error E0102 at column 2\ne\\x0af\ng\n")));
    spec::destroy(&specification);
}

void reader_reports_what_it_cannot_read(test::context_t *context)
{
    // Each is one problem at its Markdown line, with its exact message: the runner can't compare what it could not
    // read, so nothing is skipped silently. Each example is the fence at line 3 and its first line at 4.
    struct row_t
    {
        const char *body;
        uint32_t line;
        const char *message;
    };
    static const row_t ROWS[] = {
        {"x := 1   # expect error E0201\n", 4, "malformed tag: `# expect error E0201`"},
        {"x := 1   # expect error E9999 at \"x\"\n", 4, "`E9999` is no code of the compiler's table (diagnostics.md)"},
        {"x := 1   # expect error E0602 at \"x\"\n", 4, "`E0602` is no code of the compiler's table (diagnostics.md)"},
        {"x := 1   # expect warning E0201 at \"x\"\n", 4, "a `warning` tag with the error code `E0201`"},
        {"x := 1   # expect error W0201 at \"x\"\n", 4, "an `error` tag with the warning code `W0201`"},
        {"x := 1   # expect error E0201 at \"y\"\n", 4, "`y` occurs 0 times in the line's source, and the tag names occurrence 1"},
        {"main\nx := 1   # expect error E0201 at \"x\" (2)\n", 5, "`x` occurs 1 times in the line's source, and the tag names occurrence 2"},
        {"x := 1   # expect error E0201 at column 12\n", 4, "column 12 is past the line's source, which has 9 characters"},
        {"x := 1   # expect error E0201 at x\n", 4, "malformed place: `at x`"},
        {"x := 1   # expect error E0201 at \"x\" (0)\n", 4, "malformed place: `at \"x\" (0)`"},
        {"x := 1   # expect error E0201 at \"x\n", 4, "malformed place: `at \"x`"},
        {"# expect:\n", 4, "malformed tag: `# expect:`"},
        {"# expect trap Integer_overflow\n", 4, "malformed tag: `# expect trap Integer_overflow`"},
        {"# expect log: text\n", 4, "malformed tag: `# expect log: text`"},
        {"# expect emitted:\n", 4, "malformed tag: `# expect emitted:`"},
        {"# expect  error E0201 at \"x\"\n", 4, "malformed tag: `# expect  error E0201 at \"x\"`"},
        {"main\n# file: Shapes.pyco\n", 5, "malformed file marker: `# file: Shapes.pyco`"},
        {"main\n# file:shapes.pyco\n", 5, "malformed file marker: `# file:shapes.pyco`"},
        {"main\n# file: shapes\n", 5, "malformed file marker: `# file: shapes`"},
        {"main\n# file: main.pyco\n", 5, "the file `main.pyco` is in the example twice"},
        {"main\n# file: a.pyco\nx\n# file: a.pyco\n", 7, "the file `a.pyco` is in the example twice"},
    };
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(ROWS); row++)
    {
        char chapter[512];
        snprintf(chapter, sizeof(chapter), "# Fixture\n\n```pyco\n%s```\n", ROWS[row].body);
        spec::specification_t specification = {};
        PYCO_SCRIPT_REQUIRE(context, read_fixture(context, chapter, &specification));
        bool reported = specification.problems.count == 1 && specification.problems.data[0].line == ROWS[row].line && _is(specification.problems.data[0].message, ROWS[row].message) &&
                        specification.problems.data[0].example == 1 && _is(specification.problems.data[0].path, "docs/language/fixture.md");
        if (!reported)
        {
            printf("row %u: %u problems", row, specification.problems.count);
            for (uint32_t index = 0; index < specification.problems.count; index++)
            {
                const spec::problem_t &problem = specification.problems.data[index];
                printf("; at %u: %.*s", problem.line, static_cast<int>(problem.message.length), problem.message.data);
            }
            printf("\n");
        }
        PYCO_SCRIPT_CHECK(context, reported);
        spec::destroy(&specification);
    }

    // A backslash a `pyco-bytes` block can't decode, at its own line, and kept as it is.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "# Fixture\n\n```pyco-bytes\nmain\na \\q b\n```\n", &specification));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 1 && specification.problems.data[0].line == 5 && _is(specification.problems.data[0].message, "a backslash that is neither `\\\\` nor `\\xNN`"));
    PYCO_SCRIPT_CHECK(context, specification.examples.count == 1 && _is(specification.examples.data[0].text, "main\na \\q b\n"));
    spec::destroy(&specification);
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "# Fixture\n\n```pyco-bytes\na \\x4g\n```\n", &specification));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 1 && specification.problems.data[0].line == 4);
    spec::destroy(&specification);

    // A fence that never closes, at its opening line, and two examples of the same text, at the second.
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "# Fixture\n\n```pyco\nmain\n", &specification));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 1 && specification.problems.data[0].line == 3 && _is(specification.problems.data[0].message, "a fence that never closes"));
    spec::destroy(&specification);
    PYCO_SCRIPT_REQUIRE(context, read_fixture(context, "# Fixture\n\n```pyco\nmain\n```\n\n```pyco\nmain\n```\n", &specification));
    PYCO_SCRIPT_CHECK(context, specification.problems.count == 1 && specification.problems.data[0].line == 7 && specification.problems.data[0].example == 2 &&
                                   _is(specification.problems.data[0].message, "this example's text hashes as the example's at docs/language/fixture.md:3"));
    spec::destroy(&specification);
}
