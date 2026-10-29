// tests/source/run_tests.cpp - pyco-script-source-tests: the source registry (pyco-script/src/source/source.h): files
// and their modules, line tables, locations and positions, the 2^31 limit and refusals.

#include "test/test.h"

#include <pyco-script/src/source/source.h>

#include <string.h>

using namespace pyco_script;

static source::location_t _at(const source::registry_t *registry, uint32_t file, uint32_t offset)
{
    return source::location(registry, file, offset);
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

static void registry_zero_value_is_empty(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 7;
    PYCO_SCRIPT_CHECK_EQUAL(context, source::file_count(&registry), 0u);
    PYCO_SCRIPT_CHECK(context, !source::file_of(&registry, {._value = 1}, &file) && file == 7);
    PYCO_SCRIPT_CHECK(context, !source::file_of(&registry, {}, &file));
    source::destroy(&registry);
}

static void line_tables_follow_every_line_ending(test::context_t *context)
{
    // A line feed, a carriage return and a line feed, a carriage return alone (E0103's, read as a line ending), and a
    // file that ends with a line ending, which leaves an empty last line.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("lines.pyco"), core::text("a\nbc\r\nd\re\n"), 0, &file) == source::add_result_t::added);
    core::view_t<const uint32_t> starts = source::line_starts(&registry, file);
    PYCO_SCRIPT_REQUIRE(context, starts.count == 5);
    const uint32_t expected[] = {0, 2, 6, 8, 10};
    for (uint32_t line = 0; line < 5; line++)
    {
        PYCO_SCRIPT_CHECK_EQUAL(context, starts.data[line], expected[line]);
    }
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 1), "a"));
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 2), "bc"));
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 3), "d"));
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 4), "e"));
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 5), ""));
    source::position_t position = source::position(&registry, _at(&registry, file, 8));
    PYCO_SCRIPT_CHECK(context, position.line == 4 && position.column == 1 && position.offset == 8);
    // The carriage return of a pair belongs to its line's ending: the line feed is still on line 2.
    position = source::position(&registry, _at(&registry, file, 5));
    PYCO_SCRIPT_CHECK(context, position.line == 2 && position.column == 4);
    // line_of gives position's line at every offset, its end included, without counting the column.
    for (uint32_t offset = 0; offset <= 10; offset++)
    {
        PYCO_SCRIPT_CHECK_EQUAL(context, source::line_of(&registry, _at(&registry, file, offset)), source::position(&registry, _at(&registry, file, offset)).line);
    }
    source::destroy(&registry);
}

static void an_empty_file_has_one_line_and_its_end(test::context_t *context)
{
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("empty.pyco"), core::text(""), 0, &file) == source::add_result_t::added);
    PYCO_SCRIPT_CHECK_EQUAL(context, source::line_starts(&registry, file).count, 1u);
    source::position_t end = source::position(&registry, source::end_of(&registry, file));
    PYCO_SCRIPT_CHECK(context, end.line == 1 && end.column == 1 && end.offset == 0);
    PYCO_SCRIPT_CHECK(context, _is(source::line_text(&registry, file, 1), ""));
    source::destroy(&registry);
}

static void columns_count_code_points(test::context_t *context)
{
    // A tab counts one, a code point of any size counts one, and a byte of invalid UTF-8 counts one.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    const char text[] = "\tx \xC3\xA9\xF0\x9F\x98\x80z\xFF!";
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("columns.pyco"), core::text(text), 0, &file) == source::add_result_t::added);
    const uint32_t offsets[] = {0, 1, 2, 3, 5, 9, 10, 11, 12};
    const uint32_t columns[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(offsets); index++)
    {
        source::position_t position = source::position(&registry, _at(&registry, file, offsets[index]));
        PYCO_SCRIPT_CHECK_EQUAL(context, position.column, columns[index]);
        PYCO_SCRIPT_CHECK_EQUAL(context, position.line, 1u);
    }
    source::destroy(&registry);
}

// The column `position` counts from a line's start, the reference its marks must agree with.
static uint32_t _reference_column(core::string_view_t text, uint32_t line_start, uint32_t offset)
{
    uint32_t column = 1;
    for (uint32_t at = line_start; at < offset; column++)
    {
        uint32_t code_point = 0;
        uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
        at += size ? size : 1;
    }
    return column;
}

static const uint32_t COLUMN_LINE_FIRST = source::COLUMN_MARK_SPACING - 1;
static const uint32_t COLUMN_LINE_SECOND = source::COLUMN_MARK_SPACING - 2;

static void columns_hold_on_long_lines(test::context_t *context)
{
    // Long lines of ASCII, characters of two, three and four bytes, invalid bytes and tabs, with every kind of line
    // ending, so the column marks (003-05-2's AL5) fall inside characters, at line starts and past a line's end: at
    // every offset, the end included, `position` gives the line and column of a count from the line's start.
    const char *pieces[] = {"a", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "\xFF", "\t", "bc"};
    const char *endings[] = {"\n", "\r\n", "\r"};
    char *text = static_cast<char *>(core::allocate(context->allocator, 40000, 1));
    PYCO_SCRIPT_REQUIRE(context, text != nullptr);
    // A line of 511 bytes and its line feed, then one of 510 and its carriage return and line feed: each next line
    // starts exactly at a multiple of the spacing, where its own mark must count from 0.
    memset(text, 'x', COLUMN_LINE_FIRST);
    text[COLUMN_LINE_FIRST] = '\n';
    memset(text + COLUMN_LINE_FIRST + 1, 'y', COLUMN_LINE_SECOND);
    memcpy(text + COLUMN_LINE_FIRST + 1 + COLUMN_LINE_SECOND, "\r\n", 2);
    uint32_t length = 2 * source::COLUMN_MARK_SPACING;
    uint32_t seed = 7;
    for (uint32_t line = 0; line < 12; line++)
    {
        uint32_t bytes = line % 3 == 0 ? 3000 : (line % 3 == 1 ? 511 : 1);
        for (uint32_t written = 0; written < bytes && length < 39000;)
        {
            seed = seed * 1103515245u + 12345u;
            const char *piece = pieces[(seed >> 16) % PYCO_SCRIPT_COUNT_OF(pieces)];
            uint32_t size = static_cast<uint32_t>(strlen(piece));
            memcpy(text + length, piece, size);
            length += size;
            written += size;
        }
        const char *ending = endings[line % PYCO_SCRIPT_COUNT_OF(endings)];
        memcpy(text + length, ending, strlen(ending));
        length += static_cast<uint32_t>(strlen(ending));
    }
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t file = 0;
    core::string_view_t view = {.data = text, .length = length};
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("long.pyco"), view, 0, &file) == source::add_result_t::added);
    core::view_t<const uint32_t> starts = source::line_starts(&registry, file);
    uint32_t line = 1;
    uint32_t wrong = 0;
    for (uint32_t offset = 0; offset <= length; offset++)
    {
        while (line < starts.count && starts.data[line] <= offset)
        {
            line++;
        }
        source::position_t position = source::position(&registry, _at(&registry, file, offset));
        wrong += position.line != line || position.column != _reference_column(view, starts.data[line - 1], offset) ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
    source::destroy(&registry);
    core::free(context->allocator, text, 40000, 1);
}

static void locations_are_one_space_across_files(test::context_t *context)
{
    // Each file takes its bytes and one more for its end, and the next file starts after that; 0 is no location.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t first = 0;
    uint32_t second = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("first.pyco"), core::text("abc"), 0, &first) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("second.pyco"), core::text("de\nf"), 0, &second) == source::add_result_t::added);
    PYCO_SCRIPT_CHECK(context, first == 0 && second == 1);
    PYCO_SCRIPT_CHECK_EQUAL(context, source::file(&registry, first).base, 1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, source::end_of(&registry, first)._value, 4u);
    PYCO_SCRIPT_CHECK_EQUAL(context, source::file(&registry, second).base, 5u);
    uint32_t found = 99;
    PYCO_SCRIPT_CHECK(context, source::file_of(&registry, {._value = 4}, &found) && found == first);  // the first file's end
    PYCO_SCRIPT_CHECK(context, source::file_of(&registry, {._value = 5}, &found) && found == second); // the second's start
    PYCO_SCRIPT_CHECK(context, source::file_of(&registry, {._value = 9}, &found) && found == second); // the second's end
    PYCO_SCRIPT_CHECK(context, !source::file_of(&registry, {._value = 10}, &found));
    source::position_t position = source::position(&registry, _at(&registry, second, 3));
    PYCO_SCRIPT_CHECK(context, position.file == second && position.line == 2 && position.column == 1 && position.offset == 3);
    PYCO_SCRIPT_CHECK(context, _is(source::text(&registry, {.start = _at(&registry, second, 1), .end = _at(&registry, second, 4)}), "e\nf"));
    PYCO_SCRIPT_CHECK(context, _is(source::text(&registry, {.start = source::end_of(&registry, first), .end = source::end_of(&registry, first)}), ""));
    PYCO_SCRIPT_CHECK(context, _is(source::file(&registry, second).path, "second.pyco"));
    source::destroy(&registry);
}

static void files_keep_the_module_they_are_given(test::context_t *context)
{
    // A file's module is the caller's identity, given when it is added and changed only by set_module, which a resolver
    // calls once its program is assembled. Nothing else about the file moves.
    source::registry_t registry = {.allocator = context->allocator};
    uint32_t first = 0;
    uint32_t second = 0;
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("first.pyco"), core::text("a\nb"), 3, &first) == source::add_result_t::added);
    PYCO_SCRIPT_REQUIRE(context, source::add_file(&registry, core::text("second.pyco"), core::text("c"), 3, &second) == source::add_result_t::added);
    PYCO_SCRIPT_CHECK(context, source::file(&registry, first).module == 3 && source::file(&registry, second).module == 3);
    source::set_module(&registry, first, 1);
    PYCO_SCRIPT_CHECK(context, source::file(&registry, first).module == 1 && source::file(&registry, second).module == 3);
    const source::file_t &moved = source::file(&registry, first);
    PYCO_SCRIPT_CHECK(context, _is(moved.path, "first.pyco") && _is(moved.text, "a\nb") && moved.base == 1 && moved.line_count == 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, source::file(&registry, second).base, 5u);
    source::destroy(&registry);
}

static void registry_refusal_changes_nothing(test::context_t *context)
{
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 40; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        source::registry_t registry = {.allocator = core::allocator_of(&tracking)};
        bool refused = false;
        uint32_t added = 0;
        for (uint32_t index = 0; index < 20; index++)
        {
            uint32_t file = 0;
            uint32_t used_before = registry._used;
            source::add_result_t result = source::add_file(&registry, core::text("many.pyco"), core::text("a\nb\nc\nd\ne\nf\ng\nh\ni\n"), 0, &file);
            if (result == source::add_result_t::refused)
            {
                refused = true;
                clean = clean && source::file_count(&registry) == added && registry._used == used_before && registry._line_starts.count == 10 * added;
            }
            else
            {
                added++;
                clean = clean && result == source::add_result_t::added && file == added - 1;
            }
        }
        source::destroy(&registry);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && fail_at > 2 && fail_at < 40);
}

static void sources_stay_below_two_to_the_31(test::context_t *context)
{
    // E9904's limit with real bytes: one MiB of zeros, registered again and again (the registry keeps views, so this
    // takes one MiB), with each file counting one byte more for its end. 2047 files of 2^20 bytes and one of 2^20 -
    // 2049 total exactly 2^31 - 1, which fits; any one byte more is refused.
    const uint32_t size = 1u << 20;
    char *zeros = static_cast<char *>(core::allocate(context->allocator, size, 1));
    PYCO_SCRIPT_REQUIRE(context, zeros != nullptr);
    memset(zeros, 0, size);
    core::string_view_t whole = {.data = zeros, .length = size};
    for (uint32_t remainder_extra = 0; remainder_extra < 2; remainder_extra++)
    {
        source::registry_t registry = {.allocator = context->allocator};
        bool all_added = true;
        uint32_t file = 0;
        for (uint32_t index = 0; index < 2047 && all_added; index++)
        {
            all_added = source::add_file(&registry, core::text("big.pyco"), whole, 0, &file) == source::add_result_t::added;
        }
        PYCO_SCRIPT_REQUIRE(context, all_added);
        // 2047 * (2^20 + 1) + (2^20 - 2049 + 1) = 2^31 - 1; one more byte in the last file makes it 2^31.
        core::string_view_t remainder = {.data = zeros, .length = size - 2049 + remainder_extra};
        source::add_result_t result = source::add_file(&registry, core::text("last.pyco"), remainder, 0, &file);
        if (remainder_extra == 0)
        {
            PYCO_SCRIPT_CHECK(context, result == source::add_result_t::added);
            PYCO_SCRIPT_CHECK_EQUAL(context, source::end_of(&registry, file)._value, source::SOURCES_MAXIMUM_SIZE - 1);
            // The space is full: even an empty file, which needs its end, is one byte too many.
            result = source::add_file(&registry, core::text("empty.pyco"), core::text(""), 0, &file);
        }
        PYCO_SCRIPT_CHECK(context, result == source::add_result_t::too_large);
        // A refused file is still there, with no text, so its diagnostic has a file and a position to point at.
        PYCO_SCRIPT_CHECK(context, source::file(&registry, file).text.length == 0);
        source::position_t position = source::position(&registry, source::end_of(&registry, file));
        PYCO_SCRIPT_CHECK(context, position.file == file && position.line == 1 && position.column == 1);
        source::destroy(&registry);
    }
    core::free(context->allocator, zeros, size, 1);
}

static const test::case_t CASES[] = {
    {"registry_zero_value_is_empty", registry_zero_value_is_empty},
    {"line_tables_follow_every_line_ending", line_tables_follow_every_line_ending},
    {"an_empty_file_has_one_line_and_its_end", an_empty_file_has_one_line_and_its_end},
    {"columns_count_code_points", columns_count_code_points},
    {"columns_hold_on_long_lines", columns_hold_on_long_lines},
    {"locations_are_one_space_across_files", locations_are_one_space_across_files},
    {"files_keep_the_module_they_are_given", files_keep_the_module_they_are_given},
    {"registry_refusal_changes_nothing", registry_refusal_changes_nothing},
    {"sources_stay_below_two_to_the_31", sources_stay_below_two_to_the_31},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
