// tests/syntax/run_tests.cpp - pyco-syntax-tests: the lexer (pyco/src/syntax/syntax.h), rule by rule of
// docs/language 01, its recovery, and a fuzz smoke. One case lexes every example of docs/language, read from
// PYCO_DOCS_DIRECTORY, and requires the lexer's diagnostics to be exactly the lexical ones its tags name, line by line.
// The parser's cases are in parser_tests.cpp (cases.h), and this table lists them too.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco;

#if !defined(PYCO_DOCS_DIRECTORY)
#error "PYCO_DOCS_DIRECTORY must name docs/language (tests/CMakeLists.txt)"
#endif

// One file lexed, with everything it needs, so a case reads its tokens and diagnostics.
struct _lexed_t
{
    source::registry_t registry;
    core::interner_t interner;
    diagnostics::list_t diagnostics;
    syntax::tokens_t tokens;
    uint32_t file;
    bool lexed;
};

static void _lex(test::context_t *context, core::string_view_t text, _lexed_t *lexed)
{
    *lexed = {
        .registry = {.allocator = context->allocator},
        .interner = {.allocator = context->allocator},
        .diagnostics = {.allocator = context->allocator},
        .tokens = {.allocator = context->allocator},
        .file = 0,
        .lexed = false,
    };
    bool added = source::add_file(&lexed->registry, core::text("test.pyco"), text, 0, &lexed->file) == source::add_result_t::added;
    lexed->lexed = added && syntax::lex(&lexed->registry, lexed->file, &lexed->interner, &lexed->diagnostics, &lexed->tokens) && diagnostics::finish(&lexed->diagnostics, &lexed->registry);
}

static void _lex(test::context_t *context, const char *text, _lexed_t *lexed)
{
    _lex(context, core::text(text), lexed);
}

static void _destroy(_lexed_t *lexed)
{
    syntax::destroy(&lexed->tokens);
    diagnostics::destroy(&lexed->diagnostics);
    core::destroy(&lexed->interner);
    source::destroy(&lexed->registry);
}

static const syntax::token_t &_token(const _lexed_t *lexed, uint32_t index)
{
    return core::at(&lexed->tokens.tokens, index);
}

static core::string_view_t _text_of(const _lexed_t *lexed, uint32_t index)
{
    return source::text(&lexed->registry, syntax::range(_token(lexed, index)));
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// The tokens' kinds are exactly `kinds`, the `end` token included.
static bool _kinds_are(const _lexed_t *lexed, const syntax::token_kind_t *kinds, uint32_t count)
{
    if (lexed->tokens.tokens.count != count)
    {
        return false;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        if (syntax::kind(_token(lexed, index)) != kinds[index])
        {
            return false;
        }
    }
    return true;
}

// The diagnostics' codes are exactly `codes`, in the final order.
static bool _codes_are(const _lexed_t *lexed, const diagnostics::code_t *codes, uint32_t count)
{
    if (diagnostics::count(&lexed->diagnostics) != count)
    {
        return false;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        if (diagnostics::diagnostic(&lexed->diagnostics, index).code != codes[index])
        {
            return false;
        }
    }
    return true;
}

// The one diagnostic covers exactly `text` of the source.
static bool _one_at(const _lexed_t *lexed, diagnostics::code_t code, const char *text)
{
    if (diagnostics::count(&lexed->diagnostics) != 1)
    {
        return false;
    }
    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&lexed->diagnostics, 0);
    return shown.code == code && _is(source::text(&lexed->registry, shown.range), text);
}

using kind_t = syntax::token_kind_t;
using code_t = diagnostics::code_t;

// ---- tokens ---------------------------------------------------------------------------------------------------------

static void tokens_have_their_kinds_text_and_line_breaks(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "main :: function() int {\n    return 1 + 2\n}\n", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    const kind_t kinds[] = {kind_t::identifier, kind_t::colon_colon, kind_t::keyword_function, kind_t::left_parenthesis, kind_t::right_parenthesis, kind_t::identifier, kind_t::left_brace, kind_t::keyword_return, kind_t::integer, kind_t::plus, kind_t::integer, kind_t::right_brace, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    PYCO_CHECK_EQUAL(context, diagnostics::count(&lexed.diagnostics), 0u);
    PYCO_CHECK(context, _is(_text_of(&lexed, 0), "main") && _is(_text_of(&lexed, 5), "int"));
    // A line ending before `return` and before `}`, none elsewhere.
    bool flags = true;
    for (uint32_t index = 0; index < lexed.tokens.tokens.count - 1; index++)
    {
        bool broken = (_token(&lexed, index).flags & syntax::TOKEN_LINE_BREAK_BEFORE) != 0;
        flags = flags && broken == (index == 7 || index == 11);
    }
    PYCO_CHECK(context, flags);
    // Names are interned: both `int`s would share a name; `main`'s text comes back from the interner.
    PYCO_CHECK(context, _is(core::text_of(&lexed.interner, {._value = _token(&lexed, 0).payload}), "main"));
    // The end token sits at the file's end, after the last line ending.
    PYCO_CHECK_EQUAL(context, _token(&lexed, 12).start._value, source::end_of(&lexed.registry, lexed.file)._value);
    _destroy(&lexed);
}

static void punctuation_takes_the_longest_match(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "a <<= b >>= c ..< d ..= e ?? f ?. g => h -> i ** j .. k && l || m != n :: o := p ++ -- ~ ! @ ? %= ^= &= |=", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    const kind_t kinds[] = {
        kind_t::identifier,
        kind_t::shift_left_equal,
        kind_t::identifier,
        kind_t::shift_right_equal,
        kind_t::identifier,
        kind_t::dot_dot_less,
        kind_t::identifier,
        kind_t::dot_dot_equal,
        kind_t::identifier,
        kind_t::question_question,
        kind_t::identifier,
        kind_t::question_dot,
        kind_t::identifier,
        kind_t::fat_arrow,
        kind_t::identifier,
        kind_t::arrow,
        kind_t::identifier,
        kind_t::star_star,
        kind_t::identifier,
        kind_t::dot_dot,
        kind_t::identifier,
        kind_t::and_and,
        kind_t::identifier,
        kind_t::bar_bar,
        kind_t::identifier,
        kind_t::bang_equal,
        kind_t::identifier,
        kind_t::colon_colon,
        kind_t::identifier,
        kind_t::colon_equal,
        kind_t::identifier,
        kind_t::plus_plus,
        kind_t::minus_minus,
        kind_t::tilde,
        kind_t::bang,
        kind_t::at,
        kind_t::question,
        kind_t::percent_equal,
        kind_t::caret_equal,
        kind_t::ampersand_equal,
        kind_t::bar_equal,
        kind_t::end,
    };
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    _destroy(&lexed);
    // A `.` before another `.` is never a number's: `0..<5` is three tokens (01 "Float literals").
    _lex(context, "0..<5", &lexed);
    const kind_t range[] = {kind_t::integer, kind_t::dot_dot_less, kind_t::integer, kind_t::end};
    PYCO_CHECK(context, lexed.lexed && _kinds_are(&lexed, range, PYCO_COUNT_OF(range)) && diagnostics::count(&lexed.diagnostics) == 0);
    _destroy(&lexed);
}

static void keywords_and_reserved_words(test::context_t *context)
{
    // Every keyword of the token table lexes as itself, and a longer or other-case word is a name.
    bool all = true;
    char text[32];
    for (uint32_t index = 0; index < syntax::token_kind_count() && all; index++)
    {
        kind_t expected = static_cast<kind_t>(index);
        if (!(syntax::token_flags(expected) & syntax::TOKEN_KEYWORD))
        {
            continue;
        }
        core::string_view_t spelling = syntax::token_spelling(expected); // with its backquotes
        snprintf(text, sizeof(text), "%.*s %.*sx", static_cast<int>(spelling.length - 2), spelling.data + 1, static_cast<int>(spelling.length - 2), spelling.data + 1);
        _lexed_t lexed = {};
        _lex(context, text, &lexed);
        const kind_t kinds[] = {expected, kind_t::identifier, kind_t::end};
        all = lexed.lexed && _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds));
        _destroy(&lexed);
    }
    PYCO_CHECK(context, all);
    _lexed_t lexed = {};
    _lex(context, "_ _x x_ async await and not or Match", &lexed);
    const kind_t kinds[] = {kind_t::blank, kind_t::identifier, kind_t::identifier, kind_t::keyword_async, kind_t::keyword_await, kind_t::keyword_and, kind_t::keyword_not, kind_t::keyword_or, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, lexed.lexed && _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    _destroy(&lexed);
}

// ---- numbers --------------------------------------------------------------------------------------------------------

static void integer_literals_and_their_errors(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "0 1_000 0xFF_ff 0b1010 340282366920938463463374607431768211455", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    const uint64_t lows[] = {0, 1000, 0xFFFF, 10, UINT64_MAX};
    bool values = true;
    for (uint32_t index = 0; index < 5; index++)
    {
        const syntax::token_t &token = _token(&lexed, index);
        core::uint128_t value = core::at(&lexed.tokens.integers, token.payload);
        values = values && syntax::kind(token) == kind_t::integer && value.low == lows[index] && value.high == (index == 4 ? UINT64_MAX : 0);
    }
    PYCO_CHECK(context, values);
    _destroy(&lexed);
    struct case_t
    {
        const char *source;
        code_t code;
        const char *at;
    };
    const case_t cases[] = {
        {"017", code_t::e0107, "017"},
        {"1_000_", code_t::e0108, "_"},
        {"0b102", code_t::e0109, "0b102"},
        {"12px", code_t::e0109, "12px"},
        {"0x", code_t::e0109, "0x"},
        {"0XFF", code_t::e0110, "0X"},
        {"340282366920938463463374607431768211456", code_t::e9901, "340282366920938463463374607431768211456"},
    };
    bool caught = true;
    for (const case_t &item : cases)
    {
        _lex(context, item.source, &lexed);
        // One diagnostic, at the text 01's example tags, and one integer token with TOKEN_ERROR in the literal's place.
        caught = caught && lexed.lexed && _one_at(&lexed, item.code, item.at) && lexed.tokens.tokens.count == 2 && (_token(&lexed, 0).flags & syntax::TOKEN_ERROR);
        if (!caught)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        _destroy(&lexed);
    }
    PYCO_CHECK(context, caught);
    // In hex, `E` is a digit, so the sign after it is an operator: `0x1E+5` is three tokens.
    _lex(context, "0x1E+5", &lexed);
    const kind_t hex[] = {kind_t::integer, kind_t::plus, kind_t::integer, kind_t::end};
    PYCO_CHECK(context, lexed.lexed && _kinds_are(&lexed, hex, PYCO_COUNT_OF(hex)) && diagnostics::count(&lexed.diagnostics) == 0);
    _destroy(&lexed);
    // The fixes: a machine one where it is certain, a manual one for the leading zero.
    _lex(context, "1__0", &lexed);
    diagnostics::diagnostic_t separator = diagnostics::diagnostic(&lexed.diagnostics, 0);
    PYCO_CHECK(context, separator.fixes.count == 1 && separator.fixes.data[0].applicability == diagnostics::applicability_t::machine && _is(separator.fixes.data[0].edits.data[0].replacement, ""));
    _destroy(&lexed);
    _lex(context, "0XFF", &lexed);
    diagnostics::diagnostic_t upper = diagnostics::diagnostic(&lexed.diagnostics, 0);
    PYCO_CHECK(context, upper.fixes.count == 1 && _is(upper.fixes.data[0].edits.data[0].replacement, "0x"));
    _destroy(&lexed);
    // The leading zeros' fix takes them with the separators among and after them, and leaves at least one digit:
    // what it leaves is `fixed`, which lexes clean.
    struct zero_case_t
    {
        const char *source;
        const char *removed; // the edit's range, from the literal's start
        const char *replacement;
        const char *fixed;
    };
    const zero_case_t zeros[] = {
        {"0017", "00", "", "17"},
        {"017", "0", "", "17"},
        {"0_1", "0_", "", "1"},
        {"0_000_1", "0_000_", "", "1"},
        {"0_1_000", "0_", "", "1_000"},
        {"0_0", "0_", "", "0"},
        {"00", "0", "", "0"},
        {"0_", "0_", "0", "0"},
        {"0_0_", "0_0_", "0", "0"},
        {"00.5", "0", "", "0.5"},
        {"0_0.5", "0_", "", "0.5"},
        {"00_1.5", "00_", "", "1.5"},
    };
    bool fixed = true;
    for (const zero_case_t &item : zeros)
    {
        _lex(context, item.source, &lexed);
        bool right = lexed.lexed && diagnostics::count(&lexed.diagnostics) == 1;
        if (right)
        {
            diagnostics::diagnostic_t zero = diagnostics::diagnostic(&lexed.diagnostics, 0);
            right = zero.code == code_t::e0107 && zero.fixes.count == 1 && zero.fixes.data[0].applicability == diagnostics::applicability_t::manual && zero.fixes.data[0].edits.count == 1;
            if (right)
            {
                const diagnostics::edit_t &edit = zero.fixes.data[0].edits.data[0];
                right = source::position(&lexed.registry, edit.range.start).offset == 0 && _is(source::text(&lexed.registry, edit.range), item.removed) && _is(edit.replacement, item.replacement);
            }
        }
        _destroy(&lexed);
        char applied[32];
        snprintf(applied, sizeof(applied), "%s%s", item.replacement, item.source + strlen(item.removed));
        _lex(context, applied, &lexed);
        right = right && _is(core::text(applied), item.fixed) && lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0;
        _destroy(&lexed);
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        fixed = fixed && right;
    }
    PYCO_CHECK(context, fixed);
}

static void float_literals_and_their_errors(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "1.5e-3 2_000.0 1e9", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    PYCO_CHECK(context, syntax::kind(_token(&lexed, 0)) == kind_t::floating && core::round_to_float64(core::at(&lexed.tokens.floats, _token(&lexed, 0).payload)) == 1.5e-3);
    PYCO_CHECK(context, core::round_to_float64(core::at(&lexed.tokens.floats, _token(&lexed, 1).payload)) == 2000.0);
    PYCO_CHECK(context, core::round_to_float32(core::at(&lexed.tokens.floats, _token(&lexed, 2).payload)) == 1e9f);
    _destroy(&lexed);
    struct case_t
    {
        const char *source;
        code_t code;
        const char *at;
        const char *replacement; // the machine fix's, or 0 for none
    };
    const case_t cases[] = {
        {"x := .5", code_t::e0111, ".5", "0"},
        {"x := 5.", code_t::e0111, "5.", "0"},
        {"x := 5.x", code_t::e0111, "5.x", nullptr},
        {"x := 1e", code_t::e0111, "1e", nullptr},
        {"x := 1e+", code_t::e0111, "1e+", nullptr},
        {"x := 0x1.8p1", code_t::e0111, "0x1.8p1", nullptr},
        {"x := 1.5E3", code_t::e0110, "E", "e"},
        {"x := 01.5", code_t::e0107, "01.5", nullptr},
        {"x := 1.5f", code_t::e0109, "1.5f", nullptr},
        {"x := 1._5", code_t::e0108, "_", ""},
    };
    bool caught = true;
    for (const case_t &item : cases)
    {
        _lex(context, item.source, &lexed);
        caught = caught && lexed.lexed && _one_at(&lexed, item.code, item.at);
        if (caught && item.replacement)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&lexed.diagnostics, 0);
            caught = shown.fixes.count == 1 && shown.fixes.data[0].applicability == diagnostics::applicability_t::machine && _is(shown.fixes.data[0].edits.data[0].replacement, item.replacement);
        }
        else if (caught && item.code == code_t::e0111)
        {
            caught = diagnostics::diagnostic(&lexed.diagnostics, 0).fixes.count == 0;
        }
        if (!caught)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        _destroy(&lexed);
    }
    PYCO_CHECK(context, caught);
    // After a name or a closer, `.` is a member's: `a.5` is a name, a dot and a number.
    _lex(context, "a.5", &lexed);
    const kind_t member[] = {kind_t::identifier, kind_t::dot, kind_t::integer, kind_t::end};
    PYCO_CHECK(context, lexed.lexed && _kinds_are(&lexed, member, PYCO_COUNT_OF(member)));
    _destroy(&lexed);
}

// ---- strings --------------------------------------------------------------------------------------------------------

static core::string_view_t _string_value(const _lexed_t *lexed, uint32_t index)
{
    return core::at(&lexed->tokens.strings, _token(lexed, index).payload);
}

static void strings_and_their_escapes(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "\"tab:\\t, quote:\\\", \\x41\\u{2603}\\0\\\\ \t raw\"", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    PYCO_CHECK(context, syntax::kind(_token(&lexed, 0)) == kind_t::string);
    core::string_view_t value = _string_value(&lexed, 0);
    const char expected[] = "tab:\t, quote:\", A\xE2\x98\x83\0\\ \t raw";
    PYCO_CHECK(context, core::equal(value, {.data = expected, .length = sizeof(expected) - 1}));
    _destroy(&lexed);
    struct case_t
    {
        const char *source;
        code_t code;
        const char *at;
    };
    const case_t cases[] = {
        {"\"c:\\data\"", code_t::e0113, "\\d"},
        {"\"\\'\"", code_t::e0113, "\\'"},
        {"\"\\x80\"", code_t::e0114, "\\x80"},
        {"\"\\u{D800}\"", code_t::e0114, "\\u{D800}"},
        {"\"\\u{110000}\"", code_t::e0114, "\\u{110000}"},
        {"\"\\u{}\"", code_t::e0114, "\\u{}"},
        {"\"\\u{1234567}\"", code_t::e0114, "\\u{1234567}"},
        {"\"\\u41\"", code_t::e0114, "\\u"},
        {"\"a } b\"", code_t::e0115, "}"},
    };
    bool caught = true;
    for (const case_t &item : cases)
    {
        _lex(context, item.source, &lexed);
        // One diagnostic, and the string still one token, marked as an error.
        caught = caught && lexed.lexed && _one_at(&lexed, item.code, item.at) && lexed.tokens.tokens.count == 2 && (_token(&lexed, 0).flags & syntax::TOKEN_ERROR);
        if (!caught)
        {
            test::_check(context, false, __FILE__, __LINE__, item.source);
        }
        _destroy(&lexed);
    }
    PYCO_CHECK(context, caught);
    // An unterminated string: E0112 at its quote, the string ends at the line, and the next line lexes as before.
    _lex(context, "name := \"player\nreturn name\n", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    PYCO_CHECK(context, _one_at(&lexed, code_t::e0112, "\""));
    const kind_t kinds[] = {kind_t::identifier, kind_t::colon_equal, kind_t::string, kind_t::keyword_return, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)) && (_token(&lexed, 2).flags & syntax::TOKEN_ERROR) && (_token(&lexed, 3).flags & syntax::TOKEN_LINE_BREAK_BEFORE));
    PYCO_CHECK(context, _is(_string_value(&lexed, 2), "player"));
    _destroy(&lexed);
}

static void interpolations_are_template_tokens(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "\"a {b + c:.2} d {e} {{x}}\"", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    const kind_t kinds[] = {kind_t::string_head, kind_t::identifier, kind_t::plus, kind_t::identifier, kind_t::format_specifier, kind_t::string_middle, kind_t::identifier, kind_t::string_tail, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    PYCO_CHECK(context, _is(_string_value(&lexed, 0), "a ") && _is(_string_value(&lexed, 5), " d ") && _is(_string_value(&lexed, 7), " {x}"));
    PYCO_CHECK(context, _is(_text_of(&lexed, 4), ".2"));
    _destroy(&lexed);
    // Brackets and braces inside an interpolation are counted, and a string inside one may interpolate too.
    _lex(context, "\"{point { .x = [1, 2][0] }} {\"in {n}\"}\"", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    const kind_t nested[] = {
        kind_t::string_head,
        kind_t::identifier,
        kind_t::left_brace,
        kind_t::dot,
        kind_t::identifier,
        kind_t::equal,
        kind_t::left_bracket,
        kind_t::integer,
        kind_t::comma,
        kind_t::integer,
        kind_t::right_bracket,
        kind_t::left_bracket,
        kind_t::integer,
        kind_t::right_bracket,
        kind_t::right_brace,
        kind_t::string_middle,
        kind_t::string_head,
        kind_t::identifier,
        kind_t::string_tail,
        kind_t::string_tail,
        kind_t::end,
    };
    PYCO_CHECK(context, _kinds_are(&lexed, nested, PYCO_COUNT_OF(nested)));
    _destroy(&lexed);
    // A `:` inside brackets is a map literal's, not the start of a format specifier.
    _lex(context, "\"{[\"a\": 1][\"a\"]:3}\"", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    const kind_t mapped[] = {
        kind_t::string_head,
        kind_t::left_bracket,
        kind_t::string,
        kind_t::colon,
        kind_t::integer,
        kind_t::right_bracket,
        kind_t::left_bracket,
        kind_t::string,
        kind_t::right_bracket,
        kind_t::format_specifier,
        kind_t::string_tail,
        kind_t::end,
    };
    PYCO_CHECK(context, _kinds_are(&lexed, mapped, PYCO_COUNT_OF(mapped)) && _is(_text_of(&lexed, 9), "3"));
    _destroy(&lexed);
    // An empty interpolation: E0116 at both braces, and the string stays one token.
    _lex(context, "\"value: {}\"", &lexed);
    PYCO_CHECK(context, lexed.lexed && _one_at(&lexed, code_t::e0116, "{}") && lexed.tokens.tokens.count == 2);
    _destroy(&lexed);
    // Unclosed on its line: E0116 at the `{`, and the whole string folds into one error token, so the parser sees
    // no half expression; the next line is untouched.
    _lex(context, "x := \"a {b + \nreturn x\n", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    PYCO_CHECK(context, _one_at(&lexed, code_t::e0116, "{"));
    const kind_t folded[] = {kind_t::identifier, kind_t::colon_equal, kind_t::string, kind_t::keyword_return, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, folded, PYCO_COUNT_OF(folded)) && (_token(&lexed, 2).flags & syntax::TOKEN_ERROR));
    _destroy(&lexed);
    // A `#` inside an interpolation starts a comment (R5): E0116, with a note and a label naming the `#`.
    _lex(context, "\"count: {count # how many}\"", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && _one_at(&lexed, code_t::e0116, "{"));
    diagnostics::diagnostic_t comment = diagnostics::diagnostic(&lexed.diagnostics, 0);
    PYCO_CHECK(context, comment.notes.count == 1 && comment.labels.count == 1 && _is(source::text(&lexed.registry, comment.labels.data[0].range), "#"));
    _destroy(&lexed);
    // An unterminated string inside an interpolation: E0112 says why, and the interpolation folds without an E0116.
    _lex(context, "\"a {\"b\nnext\n", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    const code_t codes[] = {code_t::e0112};
    PYCO_CHECK(context, _codes_are(&lexed, codes, 1));
    const kind_t after[] = {kind_t::string, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, after, PYCO_COUNT_OF(after)));
    _destroy(&lexed);
}

static void interpolations_nest_sixteen_deep(test::context_t *context)
{
    // 16 nested interpolations are fine; the 17th `{` is E9906, and the string folds to one error token.
    char text[256];
    for (uint32_t depth = 16; depth <= 17; depth++)
    {
        uint32_t length = 0;
        for (uint32_t level = 0; level < depth; level++)
        {
            text[length++] = '"';
            text[length++] = '{';
        }
        text[length++] = '1';
        for (uint32_t level = 0; level < depth; level++)
        {
            text[length++] = '}';
            text[length++] = '"';
        }
        text[length] = 0;
        _lexed_t lexed = {};
        _lex(context, text, &lexed);
        PYCO_REQUIRE(context, lexed.lexed);
        if (depth == 16)
        {
            PYCO_CHECK_EQUAL(context, diagnostics::count(&lexed.diagnostics), 0u);
        }
        else
        {
            PYCO_CHECK(context, diagnostics::count(&lexed.diagnostics) == 1 && diagnostics::diagnostic(&lexed.diagnostics, 0).code == code_t::e9906);
            if (diagnostics::count(&lexed.diagnostics) == 1)
            {
                source::position_t position = source::position(&lexed.registry, diagnostics::diagnostic(&lexed.diagnostics, 0).range.start);
                PYCO_CHECK_EQUAL(context, position.offset, 33u); // the 17th `{`: offsets 1, 3, ..., 33
            }
            const kind_t folded[] = {kind_t::string, kind_t::end};
            PYCO_CHECK(context, _kinds_are(&lexed, folded, PYCO_COUNT_OF(folded)));
        }
        _destroy(&lexed);
    }
}

// A string folded into one error token, by an unclosed interpolation (E0116), an unterminated string inside one
// (E0112) or E9906, keeps the line break, the blank line and the documentation before it, so the parser still sees
// its statement begin there. The line endings of a `/*` comment inside it are not a break before it.
static void a_folded_string_keeps_what_came_before_it(test::context_t *context)
{
    char deep[128] = "x := 1\n\n# The string.\n";
    uint32_t length = static_cast<uint32_t>(strlen(deep));
    for (uint32_t level = 0; level <= syntax::INTERPOLATION_MAXIMUM_DEPTH; level++)
    {
        deep[length++] = '"';
        deep[length++] = '{';
    }
    memcpy(deep + length, "1\nnext\n", 8);
    struct case_t
    {
        const char *name;
        const char *source;
        code_t code;
    };
    const case_t cases[] = {
        {"E0116", "x := 1\n\n# The string.\n\"a {b + \nnext\n", code_t::e0116},
        {"E0112", "x := 1\n\n# The string.\n\"a {\"b\nnext\n", code_t::e0112},
        {"E9906", deep, code_t::e9906},
    };
    const kind_t kinds[] = {kind_t::identifier, kind_t::colon_equal, kind_t::integer, kind_t::string, kind_t::identifier, kind_t::end};
    const uint8_t before = syntax::TOKEN_LINE_BREAK_BEFORE | syntax::TOKEN_BLANK_LINE_BEFORE | syntax::TOKEN_DOCUMENTED;
    bool kept = true;
    for (const case_t &item : cases)
    {
        _lexed_t lexed = {};
        _lex(context, item.source, &lexed);
        bool right = lexed.lexed && diagnostics::count(&lexed.diagnostics) == 1 && diagnostics::diagnostic(&lexed.diagnostics, 0).code == item.code && _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds));
        right = right && _token(&lexed, 3).flags == (before | syntax::TOKEN_ERROR) && (_token(&lexed, 4).flags & syntax::TOKEN_LINE_BREAK_BEFORE);
        right = right && lexed.tokens.documentation.count == 1 && lexed.tokens.documentation.data[0].token == 3 && _is(source::text(&lexed.registry, lexed.tokens.documentation.data[0].range), "# The string.");
        if (!right)
        {
            test::_check(context, false, __FILE__, __LINE__, item.name);
        }
        kept = kept && right;
        _destroy(&lexed);
    }
    PYCO_CHECK(context, kept);
    // The string starts after `:=` on its line, so no break before it, though the comment inside ends a line.
    _lexed_t lexed = {};
    _lex(context, "x := \"a {b /*\n*/\nnext\n", &lexed);
    PYCO_REQUIRE(context, lexed.lexed);
    const code_t codes[] = {code_t::e0116, code_t::e0120};
    const kind_t inside[] = {kind_t::identifier, kind_t::colon_equal, kind_t::string, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _codes_are(&lexed, codes, PYCO_COUNT_OF(codes)) && _kinds_are(&lexed, inside, PYCO_COUNT_OF(inside)));
    PYCO_CHECK(context, lexed.tokens.tokens.count == 5 && _token(&lexed, 2).flags == syntax::TOKEN_ERROR && (_token(&lexed, 3).flags & syntax::TOKEN_LINE_BREAK_BEFORE));
    _destroy(&lexed);
}

static void character_literals(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "'A' '\\n' '\xC3\xA9' '\\'' '\"'", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    const uint32_t values[] = {'A', '\n', 0xE9, '\'', '"'};
    bool all = true;
    for (uint32_t index = 0; index < 5; index++)
    {
        all = all && syntax::kind(_token(&lexed, index)) == kind_t::character && _token(&lexed, index).payload == values[index];
    }
    PYCO_CHECK(context, all);
    _destroy(&lexed);
    _lex(context, "answer := 'yes'", &lexed);
    PYCO_CHECK(context, lexed.lexed && _one_at(&lexed, code_t::e0117, "'yes'"));
    diagnostics::diagnostic_t many = diagnostics::diagnostic(&lexed.diagnostics, 0);
    PYCO_CHECK(context, many.fixes.count == 1 && many.fixes.data[0].edits.count == 2 && many.fixes.data[0].applicability == diagnostics::applicability_t::manual);
    _destroy(&lexed);
    _lex(context, "x := ''", &lexed);
    PYCO_CHECK(context, lexed.lexed && _one_at(&lexed, code_t::e0118, "''"));
    _destroy(&lexed);
    _lex(context, "x := 'a\ny", &lexed);
    PYCO_CHECK(context, lexed.lexed && _one_at(&lexed, code_t::e0118, "'a"));
    const kind_t kinds[] = {kind_t::identifier, kind_t::colon_equal, kind_t::character, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    _destroy(&lexed);
}

// ---- comments and documentation -------------------------------------------------------------------------------------

static void documentation_runs_attach_to_what_follows(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context,
         "# The square.\n"
         "# Of a value.\n"
         "square :: 1 # a trailing comment documents nothing\n"
         "# Separated by a blank line: nothing.\n"
         "\n"
         "cube :: 2 # a trailing comment, which joins no run\n"
         "# Above an annotation.\n"
         "@note\n"
         "# At the end of the file: nothing.\n",
         &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    PYCO_REQUIRE(context, lexed.tokens.documentation.count == 2);
    const syntax::documentation_t &first = lexed.tokens.documentation.data[0];
    const syntax::documentation_t &second = lexed.tokens.documentation.data[1];
    PYCO_CHECK(context, first.token == 0 && _is(source::text(&lexed.registry, first.range), "# The square.\n# Of a value."));
    PYCO_CHECK(context, syntax::kind(_token(&lexed, second.token)) == kind_t::at && _is(source::text(&lexed.registry, second.range), "# Above an annotation."));
    PYCO_CHECK(context, (_token(&lexed, 0).flags & syntax::TOKEN_DOCUMENTED) && !(_token(&lexed, 3).flags & syntax::TOKEN_DOCUMENTED));
    // `cube` has a blank line before it, and so no documentation, but the flag says the blank line was there.
    PYCO_CHECK(context, syntax::kind(_token(&lexed, 3)) == kind_t::identifier && (_token(&lexed, 3).flags & syntax::TOKEN_BLANK_LINE_BEFORE));
    _destroy(&lexed);
}

static void other_languages_comments(test::context_t *context)
{
    _lexed_t lexed = {};
    _lex(context, "a // the C spelling\nb", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && _one_at(&lexed, code_t::e0120, "//"));
    diagnostics::diagnostic_t line = diagnostics::diagnostic(&lexed.diagnostics, 0);
    PYCO_CHECK(context, line.fixes.count == 1 && _is(line.fixes.data[0].edits.data[0].replacement, "#"));
    const kind_t kinds[] = {kind_t::identifier, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, kinds, PYCO_COUNT_OF(kinds)));
    _destroy(&lexed);
    // On one line with nothing after it, `/* */` is fixed to `#`; over lines, it is read to its end, with no fix.
    _lex(context, "a /* one */\nb /* over\nlines */ c", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 2);
    PYCO_CHECK(context, diagnostics::diagnostic(&lexed.diagnostics, 0).fixes.count == 1 && diagnostics::diagnostic(&lexed.diagnostics, 0).fixes.data[0].edits.count == 2);
    PYCO_CHECK(context, diagnostics::diagnostic(&lexed.diagnostics, 1).fixes.count == 0);
    const kind_t block[] = {kind_t::identifier, kind_t::identifier, kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, _kinds_are(&lexed, block, PYCO_COUNT_OF(block)) && (_token(&lexed, 2).flags & syntax::TOKEN_LINE_BREAK_BEFORE));
    _destroy(&lexed);
}

// ---- source text ----------------------------------------------------------------------------------------------------

static void source_text_errors_are_one_each(test::context_t *context)
{
    _lexed_t lexed = {};
    // A byte order mark at the start is skipped.
    _lex(context, "\xEF\xBB\xBFx", &lexed);
    const kind_t bom[] = {kind_t::identifier, kind_t::end};
    PYCO_CHECK(context, lexed.lexed && _kinds_are(&lexed, bom, PYCO_COUNT_OF(bom)) && diagnostics::count(&lexed.diagnostics) == 0);
    _destroy(&lexed);
    struct case_t
    {
        core::string_view_t source;
        code_t code;
        core::string_view_t at;
    };
    const case_t cases[] = {
        {core::text("x # \xFF\xFE\xFD"), code_t::e0101, core::text("\xFF\xFE\xFD")},   // one run of invalid bytes, in a comment
        {core::text("\"\xFF\""), code_t::e0101, core::text("\xFF")},                   // in a string
        {{.data = "x \0 y", .length = 5}, code_t::e0102, {.data = "\0", .length = 1}}, // a NUL
        {core::text("count := 1\r"), code_t::e0103, core::text("\r")},                 // a lone carriage return
        {core::text("na\xC3\xAFve := 1"), code_t::e0104, core::text("\xC3\xAF")},      // non-ASCII in a name
        {core::text("$$$ count"), code_t::e0105, core::text("$$$")},                   // one run of unexpected characters
        {core::text("x \x0C y"), code_t::e0105, core::text("\x0C")},                   // a control character
    };
    bool caught = true;
    for (const case_t &item : cases)
    {
        _lex(context, item.source, &lexed);
        caught = caught && lexed.lexed && diagnostics::count(&lexed.diagnostics) == 1;
        if (caught)
        {
            diagnostics::diagnostic_t shown = diagnostics::diagnostic(&lexed.diagnostics, 0);
            caught = shown.code == item.code && core::equal(source::text(&lexed.registry, shown.range), item.at);
        }
        if (!caught)
        {
            test::_check(context, false, __FILE__, __LINE__, "a source text case");
        }
        _destroy(&lexed);
    }
    PYCO_CHECK(context, caught);
    // A name with non-ASCII in it keeps it, so its declaration and its use still agree.
    _lex(context, "na\xC3\xAFve := na\xC3\xAFve", &lexed);
    PYCO_CHECK(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 2 && _token(&lexed, 0).payload == _token(&lexed, 2).payload);
    _destroy(&lexed);
    // `;` is a token with no diagnostic of the lexer's: E0106, or E0411 in a C-style `for` header, is the parser's.
    _lex(context, "first := 1; second := 2", &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 0);
    PYCO_CHECK(context, syntax::kind(_token(&lexed, 3)) == kind_t::semicolon);
    _destroy(&lexed);
    // A lone carriage return ends a line, with a machine fix to a line feed.
    _lex(context, "a\rb", &lexed);
    PYCO_CHECK(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == 1 && (_token(&lexed, 1).flags & syntax::TOKEN_LINE_BREAK_BEFORE) && _is(diagnostics::diagnostic(&lexed.diagnostics, 0).fixes.data[0].edits.data[0].replacement, "\n"));
    _destroy(&lexed);
}

static void the_ten_thousand_first_lexical_error_is_e9905(test::context_t *context)
{
    // E9905 from a generated source: 10,001 separate runs of an unexpected character, `$ $ $ ...`.
    const uint32_t runs = diagnostics::DIAGNOSTIC_MAXIMUM_COUNT + 1;
    char *text = static_cast<char *>(core::allocate(context->allocator, 2 * runs, 1));
    PYCO_REQUIRE(context, text != nullptr);
    for (uint32_t index = 0; index < runs; index++)
    {
        text[2 * index] = '$';
        text[2 * index + 1] = ' ';
    }
    _lexed_t lexed = {};
    _lex(context, {.data = text, .length = 2 * runs}, &lexed);
    PYCO_REQUIRE(context, lexed.lexed && diagnostics::count(&lexed.diagnostics) == runs);
    diagnostics::diagnostic_t last_kept = diagnostics::diagnostic(&lexed.diagnostics, runs - 2);
    diagnostics::diagnostic_t limit = diagnostics::diagnostic(&lexed.diagnostics, runs - 1);
    PYCO_CHECK(context, last_kept.code == code_t::e0105 && source::position(&lexed.registry, last_kept.range.start).offset == 2 * (runs - 2));
    PYCO_CHECK(context, limit.code == code_t::e9905 && source::position(&lexed.registry, limit.range.start).offset == 2 * (runs - 1));
    _destroy(&lexed);
    core::free(context->allocator, text, 2 * runs, 1);
}

static void lexer_refusal_is_reported(test::context_t *context)
{
    // Under a refusal sweep, lex either succeeds with the same tokens or says it was refused, and leaks nothing.
    const char *source = "main :: function() string {\n    # doc\n    return \"a {b:.2} c {\"d {e}\"}\" + 'x' + 1.5\n}\n";
    _lexed_t reference = {};
    _lex(context, source, &reference);
    PYCO_REQUIRE(context, reference.lexed);
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 60; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        const allocator_t *allocator = core::allocator_of(&tracking);
        source::registry_t registry = {};
        uint32_t file = 0;
        PYCO_REQUIRE(context, source::add_file(&registry, core::text("test.pyco"), core::text(source), 0, &file) == source::add_result_t::added);
        core::interner_t interner = {.allocator = allocator};
        diagnostics::list_t list = {};
        syntax::tokens_t tokens = {.allocator = allocator};
        bool lexed = syntax::lex(&registry, file, &interner, &list, &tokens);
        if (lexed)
        {
            clean = clean && tokens.tokens.count == reference.tokens.tokens.count;
        }
        syntax::destroy(&tokens);
        core::destroy(&interner);
        diagnostics::destroy(&list);
        source::destroy(&registry);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (lexed)
        {
            break;
        }
    }
    PYCO_CHECK(context, clean && fail_at > 3 && fail_at < 60);
    _destroy(&reference);
}

// ---- fuzz smoke -----------------------------------------------------------------------------------------------------

// What every lexed file keeps, whatever its input: tokens in order, inside the file, ending in one `end` at its end.
static bool _tokens_are_sound(const _lexed_t *lexed)
{
    const core::array_t<syntax::token_t> &tokens = lexed->tokens.tokens;
    if (tokens.count == 0 || syntax::kind(tokens.data[tokens.count - 1]) != kind_t::end)
    {
        return false;
    }
    const source::file_t &file = source::file(&lexed->registry, lexed->file);
    uint32_t previous_end = file.base;
    for (uint32_t index = 0; index < tokens.count; index++)
    {
        const syntax::token_t &token = tokens.data[index];
        uint32_t start = token.start._value;
        uint32_t end = start + token.length;
        if (start < previous_end || end > file.base + file.text.length || (syntax::kind(token) == kind_t::end) != (index == tokens.count - 1))
        {
            return false;
        }
        previous_end = end;
    }
    return true;
}

static void lexer_survives_random_input(test::context_t *context)
{
    // Random bytes, drawn mostly from the characters the lexer's rules turn on, and every one possible.
    static const char INTERESTING[] = "\"'{}{}\\#\n\r\t :;=.0123456789eExXbB_abcz/*$`@+-<>?!&|^~()[],";
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 3000);
    char text[512];
    bool sound = true;
    for (uint32_t step = 0; step < count && sound; step++)
    {
        uint32_t length = test::below(&random, sizeof(text));
        for (uint32_t index = 0; index < length; index++)
        {
            uint32_t pick = test::below(&random, 4);
            text[index] = pick == 0 ? static_cast<char>(test::below(&random, 256)) : INTERESTING[test::below(&random, sizeof(INTERESTING) - 1)];
        }
        _lexed_t lexed = {};
        _lex(context, {.data = text, .length = length}, &lexed);
        sound = lexed.lexed && _tokens_are_sound(&lexed);
        if (!sound)
        {
            test::_check(context, false, __FILE__, __LINE__, "random input lexed unsoundly");
        }
        _destroy(&lexed);
    }
    PYCO_CHECK(context, sound);
}

// ---- every example of the specification -----------------------------------------------------------------------------

// The codes the lexer reports; an example's tags of these must be exactly what the lexer reports, line by line.
static bool _lexical(code_t code)
{
    uint32_t value = static_cast<uint32_t>(code);
    bool first_ones = value >= static_cast<uint32_t>(code_t::e0101) && value <= static_cast<uint32_t>(code_t::e0118) && code != code_t::e0106;
    return first_ones || code == code_t::e0120 || code == code_t::e9901 || code == code_t::e9906;
}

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

// A `pyco-bytes` block's text: `\xNN` is the byte NN and `\\` a backslash (docs/language README).
static void _decode_bytes(core::string_view_t text, core::array_t<char> *out)
{
    for (uint32_t at = 0; at < text.length;)
    {
        if (text.data[at] == '\\' && at + 1 < text.length && text.data[at + 1] == '\\')
        {
            core::push(out, '\\');
            at += 2;
            continue;
        }
        if (text.data[at] == '\\' && at + 3 < text.length && text.data[at + 1] == 'x')
        {
            char hex[3] = {text.data[at + 2], text.data[at + 3], 0};
            uint32_t value = 0;
            for (uint32_t index = 0; index < 2; index++)
            {
                char digit = hex[index];
                value = value * 16 + static_cast<uint32_t>(digit >= 'A' ? (digit & ~0x20) - 'A' + 10 : digit - '0');
            }
            core::push(out, static_cast<char>(value));
            at += 4;
            continue;
        }
        core::push(out, text.data[at]);
        at++;
    }
}

// Each line's lexical tags, `# expect error E0101 ...`, as (line, code) in a flat list: line, then code.
static void _tags(core::string_view_t text, core::array_t<uint32_t> *tags)
{
    uint32_t line = 1;
    for (uint32_t at = 0; at < text.length;)
    {
        uint32_t end = at;
        while (end < text.length && text.data[end] != '\n')
        {
            end++;
        }
        core::string_view_t rest = core::slice(text, at, end);
        uint32_t found = 0;
        while (core::find(rest, core::text("# expect error "), &found))
        {
            rest = core::slice(rest, found + 15, rest.length);
            diagnostics::code_t code = diagnostics::code_t::none;
            if (rest.length >= 5 && diagnostics::code_from_text(core::slice(rest, 0, 5), &code) && _lexical(code))
            {
                core::push(tags, line);
                core::push(tags, static_cast<uint32_t>(code));
            }
        }
        line++;
        at = end + 1;
    }
}

static void lexer_agrees_with_every_example(test::context_t *context)
{
    // The files are the README and every file of docs/language its table links: the chapters, the grammar and the
    // catalogue.
    core::array_t<char> readme = {.allocator = context->allocator};
    PYCO_REQUIRE(context, _read_file("README.md", &readme));
    core::string_view_t readme_text = {.data = readme.data, .length = readme.count};
    core::array_t<core::string_view_t> chapters = {.allocator = context->allocator};
    PYCO_REQUIRE(context, core::push(&chapters, core::text("README.md")));
    for (uint32_t at = 0; at + 4 < readme_text.length; at++)
    {
        if (readme_text.data[at] == ']' && readme_text.data[at + 1] == '(')
        {
            uint32_t end = at + 2;
            while (end < readme_text.length && readme_text.data[end] != ')' && readme_text.data[end] != '#')
            {
                end++;
            }
            core::string_view_t target = core::slice(readme_text, at + 2, end);
            bool local = core::ends_with(target, core::text(".md")) && target.length > 3;
            for (uint32_t index = 0; index < target.length; index++)
            {
                local = local && target.data[index] != '/';
            }
            bool seen = false;
            for (uint32_t index = 0; index < chapters.count; index++)
            {
                seen = seen || core::equal(chapters.data[index], target);
            }
            if (local && !seen)
            {
                PYCO_REQUIRE(context, core::push(&chapters, target));
            }
        }
    }
    PYCO_CHECK(context, chapters.count >= 26); // the README, chapters 01 to 23, the grammar and the catalogue
    uint32_t examples = 0;
    bool agrees = true;
    char name[64];
    for (uint32_t chapter = 0; chapter < chapters.count; chapter++)
    {
        snprintf(name, sizeof(name), "%.*s", static_cast<int>(chapters.data[chapter].length), chapters.data[chapter].data);
        core::array_t<char> markdown = {.allocator = context->allocator};
        PYCO_REQUIRE(context, _read_file(name, &markdown));
        core::string_view_t whole = {.data = markdown.data, .length = markdown.count};
        // Each ```pyco and ```pyco-bytes block, split into files at `# file:` lines.
        for (uint32_t at = 0; at < whole.length;)
        {
            uint32_t found = 0;
            if (!core::find(core::slice(whole, at, whole.length), core::text("\n```pyco"), &found))
            {
                break;
            }
            uint32_t info = at + found + 4;
            uint32_t body = info;
            while (body < whole.length && whole.data[body] != '\n')
            {
                body++;
            }
            bool bytes = _is(core::slice(whole, info, body), "pyco-bytes");
            bool plain = _is(core::slice(whole, info, body), "pyco");
            body++;
            uint32_t close = 0;
            if (!core::find(core::slice(whole, body, whole.length), core::text("\n```"), &close))
            {
                break;
            }
            core::string_view_t block = core::slice(whole, body, body + close + 1);
            at = body + close + 4;
            if (!bytes && !plain)
            {
                continue;
            }
            examples++;
            core::array_t<char> decoded = {.allocator = context->allocator};
            if (bytes)
            {
                _decode_bytes(block, &decoded);
            }
            else
            {
                for (uint32_t index = 0; index < block.length; index++)
                {
                    core::push(&decoded, block.data[index]);
                }
            }
            core::string_view_t example = {.data = decoded.data, .length = decoded.count};
            for (uint32_t part_start = 0; part_start < example.length || part_start == 0;)
            {
                uint32_t marker = 0;
                core::string_view_t rest = core::slice(example, part_start, example.length);
                uint32_t part_end = core::find(rest, core::text("\n# file: "), &marker) ? part_start + marker + 1 : example.length;
                core::string_view_t part = core::slice(example, part_start, part_end);
                // The file's own text starts after its marker line.
                if (core::starts_with(part, core::text("# file: ")))
                {
                    uint32_t newline = 0;
                    core::find(part, core::text("\n"), &newline);
                    part = core::slice(part, newline + 1, part.length);
                }
                _lexed_t lexed = {};
                _lex(context, part, &lexed);
                core::array_t<uint32_t> expected = {.allocator = context->allocator};
                _tags(part, &expected);
                core::array_t<uint32_t> reported = {.allocator = context->allocator};
                for (uint32_t index = 0; lexed.lexed && index < diagnostics::count(&lexed.diagnostics); index++)
                {
                    diagnostics::diagnostic_t shown = diagnostics::diagnostic(&lexed.diagnostics, index);
                    core::push(&reported, source::position(&lexed.registry, shown.range.start).line);
                    core::push(&reported, static_cast<uint32_t>(shown.code));
                }
                bool same = lexed.lexed && expected.count == reported.count;
                for (uint32_t index = 0; same && index < expected.count; index++)
                {
                    same = expected.data[index] == reported.data[index];
                }
                if (!same)
                {
                    char where[160];
                    snprintf(where, sizeof(where), "%s: an example whose lexical diagnostics differ from its tags, at its line %u", name, expected.count ? expected.data[0] : (reported.count ? reported.data[0] : 0));
                    test::_check(context, false, __FILE__, __LINE__, where);
                    agrees = false;
                }
                core::destroy(&expected);
                core::destroy(&reported);
                _destroy(&lexed);
                if (part_end >= example.length)
                {
                    break;
                }
                part_start = part_end;
            }
            core::destroy(&decoded);
        }
        core::destroy(&markdown);
    }
    PYCO_CHECK(context, agrees);
    PYCO_CHECK(context, examples > 400);
    core::destroy(&chapters);
    core::destroy(&readme);
}

static const test::case_t CASES[] = {
    {"tokens_have_their_kinds_text_and_line_breaks", tokens_have_their_kinds_text_and_line_breaks},
    {"punctuation_takes_the_longest_match", punctuation_takes_the_longest_match},
    {"keywords_and_reserved_words", keywords_and_reserved_words},
    {"integer_literals_and_their_errors", integer_literals_and_their_errors},
    {"float_literals_and_their_errors", float_literals_and_their_errors},
    {"strings_and_their_escapes", strings_and_their_escapes},
    {"interpolations_are_template_tokens", interpolations_are_template_tokens},
    {"interpolations_nest_sixteen_deep", interpolations_nest_sixteen_deep},
    {"a_folded_string_keeps_what_came_before_it", a_folded_string_keeps_what_came_before_it},
    {"character_literals", character_literals},
    {"documentation_runs_attach_to_what_follows", documentation_runs_attach_to_what_follows},
    {"other_languages_comments", other_languages_comments},
    {"source_text_errors_are_one_each", source_text_errors_are_one_each},
    {"the_ten_thousand_first_lexical_error_is_e9905", the_ten_thousand_first_lexical_error_is_e9905},
    {"lexer_refusal_is_reported", lexer_refusal_is_reported},
    {"lexer_survives_random_input", lexer_survives_random_input},
    {"lexer_agrees_with_every_example", lexer_agrees_with_every_example},
    {"parser_builds_each_constructs_tree", parser_builds_each_constructs_tree},
    {"parser_tree_reads_through_its_layout", parser_tree_reads_through_its_layout},
    {"parser_reads_line_endings_as_01_says", parser_reads_line_endings_as_01_says},
    {"parser_reports_each_of_its_diagnostics", parser_reports_each_of_its_diagnostics},
    {"parser_words_for_operators_fix_together", parser_words_for_operators_fix_together},
    {"parser_mixes_read_as_c_reads_them", parser_mixes_read_as_c_reads_them},
    {"parser_reports_one_error_per_definition", parser_reports_one_error_per_definition},
    {"parser_bounds_nesting_but_not_flat_code", parser_bounds_nesting_but_not_flat_code},
    {"parser_stack_at_the_nesting_limit", parser_stack_at_the_nesting_limit},
    {"parser_refusal_is_reported", parser_refusal_is_reported},
    {"parser_survives_random_expressions", parser_survives_random_expressions},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
