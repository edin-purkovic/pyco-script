// syntax/lexer.cpp - the lexer (syntax.h): one file's bytes into tokens, every rule of docs/language 01 that the bytes
// alone decide, and each lexical error reported once with a token the parser takes in its place (plans/003 01 R7).
//
// The lexer reads in one of two modes, kept on an explicit stack rather than by recursion, so its depth is bounded
// (E9906): an interpolation's code, and a string's text. A string with interpolations is a head, the tokens of each
// interpolation and the middles between them, and a tail (R5).

#include "syntax.h"

#include <string.h>

namespace pyco_script
{
    namespace syntax
    {
        // ---- the token table ----------------------------------------------------------------------------------------

        struct _token_row_t
        {
            const char *spelling;
            uint32_t flags;
        };

        static const _token_row_t _TOKENS[] = {
#define PYCO_SCRIPT_TOKEN(name, spelling, flags) {spelling, flags},
#include "tokens.inc"
#undef PYCO_SCRIPT_TOKEN
        };

        core::string_view_t token_spelling(token_kind_t kind)
        {
            return core::text(_TOKENS[static_cast<uint32_t>(kind)].spelling);
        }

        uint32_t token_flags(token_kind_t kind)
        {
            return _TOKENS[static_cast<uint32_t>(kind)].flags;
        }

        uint32_t token_kind_count()
        {
            return PYCO_SCRIPT_COUNT_OF(_TOKENS);
        }

        void destroy(tokens_t *tokens)
        {
            core::destroy(&tokens->tokens);
            core::destroy(&tokens->integers);
            core::destroy(&tokens->floats);
            core::destroy(&tokens->strings);
            core::destroy(&tokens->documentation);
            core::destroy(&tokens->errors);
            core::destroy(&tokens->_text);
            *tokens = {.allocator = tokens->allocator};
        }

        // ---- the lexer's state --------------------------------------------------------------------------------------

        constexpr uint32_t _NONE = UINT32_MAX;

        enum class _mode_t : uint32_t
        {
            string = 0,    // a string's text
            interpolation, // an interpolation's code, inside a string
        };

        struct _frame_t
        {
            _mode_t mode;
            uint32_t opening;     // a string's opening quote, or an interpolation's `{`
            uint32_t first_token; // a string's first token, where an E0116 collapses the string back to
            bool interpolated;    // a string that has had an interpolation, so its parts are a head, middles and a tail
            bool error;           // a lexical error inside the string, reported: its last token is TOKEN_ERROR
            uint32_t part_start;  // where a string's current text part began: after the quote, or after a `}`
            uint32_t depth;       // brackets open inside an interpolation
            uint32_t comment;     // a `#` inside an interpolation, which made it unclosed; _NONE before one
        };

        struct _lexer_t
        {
            core::string_view_t text;
            uint32_t base;
            core::interner_t *interner;
            diagnostics::list_t *diagnostics;
            tokens_t *tokens;
            uint32_t at;
            bool line_break;       // a line ending since the last token
            bool blank_line;       // a line of whitespace alone since the last token
            bool line_has_content; // the current line has had a token or a comment
            bool comment_run;      // the lines just read were comment lines, documentation for what follows
            uint32_t run_start;    // the first comment line's `#`
            uint32_t run_end;      // the end of the last comment line
            uint32_t errors;       // the errors reported when the last token was made
            bool refused;          // an allocator refused: the tokens are incomplete
            core::array_t<_frame_t> frames;
            core::string_builder_t decoded; // the current string part's text, as it decodes
        };

        static source::range_t _range(const _lexer_t *lexer, uint32_t start, uint32_t end)
        {
            return {.start = {._value = lexer->base + start}, .end = {._value = lexer->base + end}};
        }

        static core::string_view_t _slice(const _lexer_t *lexer, uint32_t start, uint32_t end)
        {
            return {.data = lexer->text.data + start, .length = end - start};
        }

        static bool _is_letter(char character)
        {
            return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
        }

        static bool _is_digit(char character)
        {
            return character >= '0' && character <= '9';
        }

        static bool _is_word(char character)
        {
            return _is_letter(character) || _is_digit(character) || character == '_';
        }

        static char _byte(const _lexer_t *lexer, uint32_t offset)
        {
            return offset < lexer->text.length ? lexer->text.data[offset] : '\0';
        }

        static bool _at_end(const _lexer_t *lexer)
        {
            return lexer->at >= lexer->text.length;
        }

        static bool _is_line_ending(const _lexer_t *lexer, uint32_t offset)
        {
            char character = _byte(lexer, offset);
            return offset < lexer->text.length && (character == '\n' || character == '\r');
        }

        static _frame_t *_top(_lexer_t *lexer)
        {
            return lexer->frames.count ? &lexer->frames.data[lexer->frames.count - 1] : nullptr;
        }

        // How many interpolations are open: the frames that are interpolations.
        static uint32_t _interpolation_depth(const _lexer_t *lexer)
        {
            uint32_t depth = 0;
            for (uint32_t index = 0; index < lexer->frames.count; index++)
            {
                depth += lexer->frames.data[index].mode == _mode_t::interpolation;
            }
            return depth;
        }

        // ---- emitting -----------------------------------------------------------------------------------------------

        static void _emit(_lexer_t *lexer, token_kind_t kind, uint32_t start, uint32_t end, uint32_t payload, uint8_t flags)
        {
            if (lexer->refused)
            {
                return;
            }
            flags |= lexer->line_break ? TOKEN_LINE_BREAK_BEFORE : 0;
            flags |= lexer->blank_line ? TOKEN_BLANK_LINE_BEFORE : 0;
            if (lexer->comment_run)
            {
                // A run of comment lines directly above the token, with no blank line between, documents it.
                documentation_t run = {.token = lexer->tokens->tokens.count, .range = _range(lexer, lexer->run_start, lexer->run_end)};
                if (!core::push(&lexer->tokens->documentation, run))
                {
                    lexer->refused = true;
                    return;
                }
                flags |= TOKEN_DOCUMENTED;
                lexer->comment_run = false;
            }
            token_t token = {
                ._kind = static_cast<uint8_t>(kind),
                .flags = flags,
                ._reserved = 0,
                .start = {._value = lexer->base + start},
                .length = end - start,
                .payload = payload,
            };
            uint32_t errors = diagnostics::errors_reported(lexer->diagnostics);
            if ((errors != lexer->errors && !core::push(&lexer->tokens->errors, lexer->tokens->tokens.count)) || !core::push(&lexer->tokens->tokens, token))
            {
                lexer->refused = true;
                return;
            }
            lexer->errors = errors;
            lexer->line_break = false;
            lexer->blank_line = false;
            lexer->line_has_content = true;
        }

        // A copy of `text` in the tokens' arena, as a string literal's value; its index in `strings`.
        static uint32_t _add_string(_lexer_t *lexer, core::string_view_t text)
        {
            core::string_view_t copy = {.data = "", .length = 0};
            if (text.length)
            {
                char *bytes = static_cast<char *>(core::allocate(&lexer->tokens->_text, text.length, 1));
                if (!bytes)
                {
                    lexer->refused = true;
                    return 0;
                }
                memcpy(bytes, text.data, text.length);
                copy = {.data = bytes, .length = text.length};
            }
            if (!core::push(&lexer->tokens->strings, copy))
            {
                lexer->refused = true;
                return 0;
            }
            return lexer->tokens->strings.count - 1;
        }

        // ---- whitespace, line endings and comments ------------------------------------------------------------------

        // A line ending of `size` bytes at the current position.
        static void _line_ending(_lexer_t *lexer, uint32_t size)
        {
            if (!lexer->line_has_content)
            {
                lexer->blank_line = true;
                lexer->comment_run = false; // a blank line between a comment run and what follows: no documentation
            }
            lexer->line_break = true;
            lexer->line_has_content = false;
            lexer->at += size;
        }

        // The bytes of a comment or a string that are not valid UTF-8: one E0101 per maximal run, which the caller
        // skips. Returns the run's end.
        static uint32_t _invalid_run(_lexer_t *lexer, uint32_t start)
        {
            uint32_t end = start;
            uint32_t code_point = 0;
            while (end < lexer->text.length && lexer->text.data[end] != '\0' && core::decode_utf8(lexer->text.data + end, lexer->text.length - end, &code_point) == 0)
            {
                end++;
            }
            diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0101, _range(lexer, start, end));
            return end;
        }

        // A comment from `start` to the end of its line; the line ending is left for the caller. A comment's text may
        // be any UTF-8, but not invalid UTF-8 or a NUL, which 01 forbids anywhere.
        static void _comment(_lexer_t *lexer, uint32_t start)
        {
            bool comment_line = !lexer->line_has_content;
            uint32_t at = start;
            while (at < lexer->text.length && !_is_line_ending(lexer, at))
            {
                unsigned char byte = static_cast<unsigned char>(lexer->text.data[at]);
                if (byte == 0)
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0102, _range(lexer, at, at + 1));
                    at++;
                    continue;
                }
                uint32_t code_point = 0;
                uint32_t size = byte < 0x80 ? 1 : core::decode_utf8(lexer->text.data + at, lexer->text.length - at, &code_point);
                at = size ? at + size : _invalid_run(lexer, at);
            }
            if (comment_line)
            {
                if (!lexer->comment_run)
                {
                    lexer->run_start = start;
                }
                lexer->comment_run = true;
                lexer->run_end = at;
            }
            lexer->line_has_content = true;
            lexer->at = at;
        }

        // ---- an interpolation that can't close ----------------------------------------------------------------------

        // The innermost interpolation is unclosed on its line or in its file. Every string still open is folded back
        // into one string token, an error from its outermost quote to here, so the parser never sees half an
        // expression. `report` is false when an E0112 already said why.
        static void _collapse(_lexer_t *lexer, bool report)
        {
            _frame_t *innermost = nullptr;
            for (uint32_t index = lexer->frames.count; index-- > 0;)
            {
                if (lexer->frames.data[index].mode == _mode_t::interpolation)
                {
                    innermost = &lexer->frames.data[index];
                    break;
                }
            }
            if (report && innermost)
            {
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0116, _range(lexer, innermost->opening, innermost->opening + 1));
                if (innermost->comment != _NONE)
                {
                    diagnostics::note(lexer->diagnostics, core::text("A `#` inside an interpolation starts a comment, which runs to the end of the line, so the interpolation is not closed on it."));
                    diagnostics::label(lexer->diagnostics, _range(lexer, innermost->comment, innermost->comment + 1), core::text("this `#` starts a comment"));
                }
            }
            // The string's first token took the line break, the blank line and the documentation before the string:
            // the token in its place takes them over, so the parser still sees where its statement begins, and the
            // documentation entry already names the index it takes. The line endings of a `/*` comment inside the
            // string are the string's now, not a break before it. No comment run begins inside a string, whose lines
            // all have content.
            const _frame_t &outermost = lexer->frames.data[0];
            const core::array_t<documentation_t> &documentation = lexer->tokens->documentation;
            uint8_t carried = 0;
            if (outermost.first_token < lexer->tokens->tokens.count)
            {
                carried = lexer->tokens->tokens.data[outermost.first_token].flags & (TOKEN_LINE_BREAK_BEFORE | TOKEN_BLANK_LINE_BEFORE | TOKEN_DOCUMENTED);
                lexer->line_break = false;
                lexer->blank_line = false;
                PYCO_SCRIPT_ASSERT(!lexer->comment_run && (documentation.count == 0 || documentation.data[documentation.count - 1].token <= outermost.first_token), "nothing inside a string is documented");
            }
            lexer->tokens->tokens.count = outermost.first_token;
            lexer->frames.count = 0;
            uint32_t payload = _add_string(lexer, {.data = "", .length = 0});
            _emit(lexer, token_kind_t::string, outermost.opening, lexer->at, payload, TOKEN_ERROR | carried);
        }

        // ---- strings ------------------------------------------------------------------------------------------------

        // A string's text part, from where it began to `end`, as the token `kind`.
        static void _emit_part(_lexer_t *lexer, token_kind_t kind, uint32_t end, bool last)
        {
            _frame_t *frame = _top(lexer);
            uint32_t payload = _add_string(lexer, core::view(&lexer->decoded));
            uint8_t flags = last && frame->error ? TOKEN_ERROR : 0;
            uint32_t start = frame->part_start == frame->opening + 1 ? frame->opening : frame->part_start - 1;
            _emit(lexer, kind, start, end, payload, flags);
            core::clear(&lexer->decoded);
        }

        static void _append_decoded(_lexer_t *lexer, core::string_view_t bytes)
        {
            if (!core::append(&lexer->decoded, bytes))
            {
                lexer->refused = true;
            }
        }

        static uint32_t _hex_value(char character)
        {
            if (_is_digit(character))
            {
                return static_cast<uint32_t>(character - '0');
            }
            if (character >= 'a' && character <= 'f')
            {
                return static_cast<uint32_t>(character - 'a' + 10);
            }
            if (character >= 'A' && character <= 'F')
            {
                return static_cast<uint32_t>(character - 'A' + 10);
            }
            return 16;
        }

        // An escape at `start`, its backslash: its value appended to the decoded text, or E0113 or E0114. `quote` is
        // the escape the literal's own quote takes, `\"` in a string and `\'` in a character literal. Returns its end.
        static uint32_t _escape(_lexer_t *lexer, uint32_t start, char quote, uint32_t *code_point, bool *valid)
        {
            char letter = _byte(lexer, start + 1);
            *valid = true;
            switch (letter)
            {
            case 'n':
                *code_point = '\n';
                return start + 2;
            case 't':
                *code_point = '\t';
                return start + 2;
            case 'r':
                *code_point = '\r';
                return start + 2;
            case '0':
                *code_point = 0;
                return start + 2;
            case '\\':
                *code_point = '\\';
                return start + 2;
            case 'x':
            {
                uint32_t high = _hex_value(_byte(lexer, start + 2));
                uint32_t low = high < 16 ? _hex_value(_byte(lexer, start + 3)) : 16;
                if (high < 16 && low < 16)
                {
                    *code_point = high * 16 + low;
                    if (*code_point < 0x80)
                    {
                        return start + 4;
                    }
                    *valid = false;
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0114, _range(lexer, start, start + 4), _slice(lexer, start, start + 4));
                    return start + 4;
                }
                break;
            }
            case 'u':
            {
                // `\u{` one to six hex digits `}`, a Unicode scalar value. Anything else after `\u` is E0114.
                uint32_t at = start + 2;
                uint32_t value = 0;
                uint32_t digits = 0;
                bool braced = _byte(lexer, at) == '{';
                if (braced)
                {
                    at++;
                    while (at < lexer->text.length && _hex_value(lexer->text.data[at]) < 16 && digits < 7)
                    {
                        value = value * 16 + _hex_value(lexer->text.data[at]);
                        digits++;
                        at++;
                    }
                }
                bool closed = braced && _byte(lexer, at) == '}';
                uint32_t end = closed ? at + 1 : at;
                if (closed && digits >= 1 && digits <= 6 && value <= 0x10FFFF && (value < 0xD800 || value > 0xDFFF))
                {
                    *code_point = value;
                    return end;
                }
                *valid = false;
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0114, _range(lexer, start, end), _slice(lexer, start, end));
                return end;
            }
            default:
                if (letter == quote)
                {
                    *code_point = static_cast<uint32_t>(quote);
                    return start + 2;
                }
                break;
            }
            // An unknown escape: the backslash and the one character after it, whole if it is UTF-8.
            uint32_t end = start + 1;
            if (end < lexer->text.length && !_is_line_ending(lexer, end))
            {
                uint32_t ignored = 0;
                uint32_t size = core::decode_utf8(lexer->text.data + end, lexer->text.length - end, &ignored);
                end += size ? size : 1;
            }
            *valid = false;
            diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0113, _range(lexer, start, end), _slice(lexer, start, end));
            return end;
        }

        // Reads a string's text until it ends, an interpolation begins, or the line ends.
        static void _string_part(_lexer_t *lexer)
        {
            while (!lexer->refused)
            {
                _frame_t *frame = _top(lexer);
                uint32_t at = lexer->at;
                if (at >= lexer->text.length || _is_line_ending(lexer, at))
                {
                    // Unterminated (E0112), reported at the opening quote. The token ends before the line ending, which
                    // is then read as usual. Inside an interpolation, the interpolation is unclosed for the same
                    // reason, so it folds up without a second diagnostic.
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0112, _range(lexer, frame->opening, frame->opening + 1));
                    frame->error = true;
                    if (lexer->frames.count > 1)
                    {
                        _collapse(lexer, false);
                        return;
                    }
                    _emit_part(lexer, frame->interpolated ? token_kind_t::string_tail : token_kind_t::string, at, true);
                    lexer->frames.count--;
                    return;
                }
                char character = lexer->text.data[at];
                if (character == '"')
                {
                    _emit_part(lexer, frame->interpolated ? token_kind_t::string_tail : token_kind_t::string, at + 1, true);
                    lexer->frames.count--;
                    lexer->at = at + 1;
                    return;
                }
                if (character == '{' && _byte(lexer, at + 1) == '{')
                {
                    _append_decoded(lexer, core::text("{"));
                    lexer->at = at + 2;
                    continue;
                }
                if (character == '}' && _byte(lexer, at + 1) == '}')
                {
                    _append_decoded(lexer, core::text("}"));
                    lexer->at = at + 2;
                    continue;
                }
                if (character == '{' && _byte(lexer, at + 1) == '}')
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0116, _range(lexer, at, at + 2));
                    frame->error = true;
                    lexer->at = at + 2;
                    continue;
                }
                if (character == '{')
                {
                    if (_interpolation_depth(lexer) >= INTERPOLATION_MAXIMUM_DEPTH)
                    {
                        // E9906: the string folds up to its line's end, as an unclosed interpolation does.
                        diagnostics::report(lexer->diagnostics, diagnostics::code_t::e9906, _range(lexer, at, at + 1));
                        while (!_at_end(lexer) && !_is_line_ending(lexer, lexer->at))
                        {
                            lexer->at++;
                        }
                        _collapse(lexer, false);
                        return;
                    }
                    _emit_part(lexer, frame->interpolated ? token_kind_t::string_middle : token_kind_t::string_head, at + 1, false);
                    frame = _top(lexer);
                    frame->interpolated = true;
                    _frame_t interpolation = {.mode = _mode_t::interpolation, .opening = at, .first_token = 0, .interpolated = false, .error = false, .part_start = 0, .depth = 0, .comment = _NONE};
                    if (!core::push(&lexer->frames, interpolation))
                    {
                        lexer->refused = true;
                        return;
                    }
                    lexer->at = at + 1;
                    return;
                }
                if (character == '}')
                {
                    // A `}` that closes nothing (E0115): read as the brace it was probably meant to be.
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0115, _range(lexer, at, at + 1));
                    diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::machine, core::text("write it `}}`"));
                    diagnostics::edit(lexer->diagnostics, _range(lexer, at, at + 1), core::text("}}"));
                    frame->error = true;
                    _append_decoded(lexer, core::text("}"));
                    lexer->at = at + 1;
                    continue;
                }
                if (character == '\\')
                {
                    uint32_t code_point = 0;
                    bool valid = true;
                    lexer->at = _escape(lexer, at, '"', &code_point, &valid);
                    if (valid)
                    {
                        char bytes[4] = {};
                        uint32_t size = core::encode_utf8(code_point, bytes);
                        _append_decoded(lexer, {.data = bytes, .length = size});
                    }
                    frame->error = frame->error || !valid;
                    continue;
                }
                if (character == '\0')
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0102, _range(lexer, at, at + 1));
                    frame->error = true;
                    lexer->at = at + 1;
                    continue;
                }
                uint32_t code_point = 0;
                uint32_t size = static_cast<unsigned char>(character) < 0x80 ? 1 : core::decode_utf8(lexer->text.data + at, lexer->text.length - at, &code_point);
                if (size == 0)
                {
                    lexer->at = _invalid_run(lexer, at);
                    _append_decoded(lexer, core::text("\xEF\xBF\xBD"));
                    frame->error = true;
                    continue;
                }
                _append_decoded(lexer, _slice(lexer, at, at + size));
                lexer->at = at + size;
            }
        }

        // A string's opening quote: a frame for its text.
        static void _string(_lexer_t *lexer)
        {
            _frame_t frame = {.mode = _mode_t::string, .opening = lexer->at, .first_token = lexer->tokens->tokens.count, .interpolated = false, .error = false, .part_start = lexer->at + 1, .depth = 0, .comment = _NONE};
            if (!core::push(&lexer->frames, frame))
            {
                lexer->refused = true;
                return;
            }
            core::clear(&lexer->decoded);
            lexer->at++;
        }

        // A raw string's fence (005/05 R22): at `at`, a whole `r` followed at once by `"`, or by `#`s and then `"`,
        // gives the count of `#`s; anything else is no raw string, so `r` is a name and a `#` after a space a comment.
        static bool _raw_opening(const _lexer_t *lexer, uint32_t at, uint32_t *hashes)
        {
            uint32_t next = at + 1;
            while (_byte(lexer, next) == '#' && next < lexer->text.length)
            {
                next++;
            }
            *hashes = next - at - 1;
            return next < lexer->text.length && _byte(lexer, next) == '"';
        }

        // `r"..."` and `r#"..."#` (005/05 R22): the text between the quotes as written, no escape and no interpolation,
        // closed by a quote and as many `#` as the opening, so a quote with fewer is text. It may span lines, each line
        // ending (`\n` or `\r\n`, 01's two) one line feed, so its value never depends on a checkout's endings; a lone
        // `\r` is E0103 there as anywhere, with its fix, and read as a line ending (AQ143). The end of the file before
        // its close is E0112, at the `r`; a NUL is E0102 and a malformed byte E0101, as in a string.
        static void _raw_string(_lexer_t *lexer, uint32_t hashes)
        {
            uint32_t start = lexer->at;
            uint32_t at = start + hashes + 2;
            bool error = false;
            core::clear(&lexer->decoded);
            while (!lexer->refused)
            {
                if (at >= lexer->text.length)
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0112, _range(lexer, start, start + 1));
                    error = true;
                    break;
                }
                char character = lexer->text.data[at];
                if (character == '"')
                {
                    uint32_t fence = 0;
                    while (fence < hashes && _byte(lexer, at + 1 + fence) == '#' && at + 1 + fence < lexer->text.length)
                    {
                        fence++;
                    }
                    if (fence == hashes)
                    {
                        at += 1 + hashes;
                        break;
                    }
                    _append_decoded(lexer, core::text("\""));
                    at++;
                    continue;
                }
                if (character == '\r' || character == '\n')
                {
                    bool pair = character == '\r' && _byte(lexer, at + 1) == '\n' && at + 1 < lexer->text.length;
                    if (character == '\r' && !pair)
                    {
                        diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0103, _range(lexer, at, at + 1));
                        diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::machine, core::text("end the line with a line feed"));
                        diagnostics::edit(lexer->diagnostics, _range(lexer, at, at + 1), core::text("\n"));
                    }
                    _append_decoded(lexer, core::text("\n"));
                    at += pair ? 2 : 1;
                    continue;
                }
                if (character == '\0')
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0102, _range(lexer, at, at + 1));
                    error = true;
                    at++;
                    continue;
                }
                uint32_t code_point = 0;
                uint32_t size = static_cast<unsigned char>(character) < 0x80 ? 1 : core::decode_utf8(lexer->text.data + at, lexer->text.length - at, &code_point);
                if (size == 0)
                {
                    at = _invalid_run(lexer, at);
                    _append_decoded(lexer, core::text("\xEF\xBF\xBD"));
                    error = true;
                    continue;
                }
                _append_decoded(lexer, _slice(lexer, at, at + size));
                at += size;
            }
            uint32_t payload = _add_string(lexer, core::view(&lexer->decoded));
            _emit(lexer, token_kind_t::string, start, at, payload, error ? TOKEN_ERROR : 0);
            core::clear(&lexer->decoded);
            lexer->at = at;
        }

        // ---- character literals -------------------------------------------------------------------------------------

        static void _character(_lexer_t *lexer)
        {
            uint32_t start = lexer->at;
            uint32_t at = start + 1;
            if (_byte(lexer, at) == '\'')
            {
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0118, _range(lexer, start, at + 1));
                _emit(lexer, token_kind_t::character, start, at + 1, 0, TOKEN_ERROR);
                lexer->at = at + 1;
                return;
            }
            uint32_t value = 0;
            bool valid = true;
            if (at < lexer->text.length && !_is_line_ending(lexer, at))
            {
                if (lexer->text.data[at] == '\\')
                {
                    at = _escape(lexer, at, '\'', &value, &valid);
                }
                else
                {
                    uint32_t size = core::decode_utf8(lexer->text.data + at, lexer->text.length - at, &value);
                    if (size == 0)
                    {
                        at = _invalid_run(lexer, at);
                        valid = false;
                    }
                    else
                    {
                        at += size;
                    }
                }
            }
            if (_byte(lexer, at) == '\'' && at < lexer->text.length)
            {
                _emit(lexer, token_kind_t::character, start, at + 1, valid ? value : 0, valid ? 0 : TOKEN_ERROR);
                lexer->at = at + 1;
                return;
            }
            // More than one character before a closing quote on the line (E0117), or no closing quote (E0118).
            uint32_t close = at;
            while (close < lexer->text.length && !_is_line_ending(lexer, close) && lexer->text.data[close] != '\'')
            {
                close++;
            }
            if (close < lexer->text.length && lexer->text.data[close] == '\'')
            {
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0117, _range(lexer, start, close + 1));
                diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::manual, core::text("a string is written in double quotes"));
                diagnostics::edit(lexer->diagnostics, _range(lexer, start, start + 1), core::text("\""));
                diagnostics::edit(lexer->diagnostics, _range(lexer, close, close + 1), core::text("\""));
                _emit(lexer, token_kind_t::character, start, close + 1, 0, TOKEN_ERROR);
                lexer->at = close + 1;
                return;
            }
            diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0118, _range(lexer, start, close));
            _emit(lexer, token_kind_t::character, start, close, 0, TOKEN_ERROR);
            lexer->at = close;
        }

        // ---- numbers ------------------------------------------------------------------------------------------------

        // Whether a `.` here begins a number, `.5`: only where an operand is expected, after a token that can't end
        // one. After a name, a literal or a closer it is the `.` of a member.
        static bool _dot_starts_number(const _lexer_t *lexer)
        {
            if (!_is_digit(_byte(lexer, lexer->at + 1)))
            {
                return false;
            }
            const core::array_t<token_t> &tokens = lexer->tokens->tokens;
            if (tokens.count == 0 || lexer->line_break)
            {
                return true;
            }
            switch (kind(tokens.data[tokens.count - 1]))
            {
            case token_kind_t::identifier:
            case token_kind_t::integer:
            case token_kind_t::floating:
            case token_kind_t::string:
            case token_kind_t::string_tail:
            case token_kind_t::character:
            case token_kind_t::right_parenthesis:
            case token_kind_t::right_bracket:
            case token_kind_t::right_brace:
            case token_kind_t::keyword_this:
                return false;
            default:
                return true;
            }
        }

        // A number's extent (plans/003 01 K5): digits, letters and `_`, so `12px` and `0b102` are one token each; a `.`
        // when a digit, a letter or `_` follows it, never a second `.`, so `0..<5` is three tokens; and in a decimal,
        // the sign after an `e` or `E`. A `.` before anything else ends the number, inside it: `5.` is one token.
        static uint32_t _number_end(const _lexer_t *lexer, uint32_t start, bool *prefixed)
        {
            uint32_t at = start;
            char second = _byte(lexer, start + 1);
            *prefixed = lexer->text.data[start] == '0' && (second == 'x' || second == 'X' || second == 'b' || second == 'B');
            if (*prefixed)
            {
                at += 2;
            }
            while (at < lexer->text.length)
            {
                char character = lexer->text.data[at];
                if (_is_word(character))
                {
                    at++;
                    if (!*prefixed && (character == 'e' || character == 'E') && (_byte(lexer, at) == '+' || _byte(lexer, at) == '-'))
                    {
                        at++;
                    }
                    continue;
                }
                if (character == '.' && _byte(lexer, at + 1) != '.')
                {
                    at++;
                    if (!_is_word(_byte(lexer, at)) || at >= lexer->text.length)
                    {
                        break; // `5.`, which E0111 then fixes to `5.0`
                    }
                    continue;
                }
                break;
            }
            return at;
        }

        static void _number(_lexer_t *lexer)
        {
            uint32_t start = lexer->at;
            bool prefixed = false;
            uint32_t end = _number_end(lexer, start, &prefixed);
            core::string_view_t text = _slice(lexer, start, end);
            bool is_float = false;
            for (uint32_t index = 0; index < text.length; index++)
            {
                char character = text.data[index];
                is_float = is_float || character == '.' || (!prefixed && (character == 'e' || character == 'E'));
            }
            lexer->at = end;
            core::number_error_t error = core::number_error_t::none;
            uint32_t offset = 0;
            uint32_t payload = 0;
            token_kind_t kind_made = is_float ? token_kind_t::floating : token_kind_t::integer;
            if (is_float)
            {
                core::decimal_number_t number = {};
                error = core::scan_float_literal(text, &number, &offset);
                if (error == core::number_error_t::none)
                {
                    if (!core::push(&lexer->tokens->floats, number))
                    {
                        lexer->refused = true;
                        return;
                    }
                    payload = lexer->tokens->floats.count - 1;
                }
            }
            else
            {
                core::uint128_t value = {};
                error = core::scan_integer_literal(text, &value, &offset);
                if (error == core::number_error_t::none)
                {
                    if (!core::push(&lexer->tokens->integers, value))
                    {
                        lexer->refused = true;
                        return;
                    }
                    payload = lexer->tokens->integers.count - 1;
                }
            }
            if (error == core::number_error_t::none)
            {
                _emit(lexer, kind_made, start, end, payload, 0);
                return;
            }
            diagnostics::list_t *list = lexer->diagnostics;
            switch (error)
            {
            case core::number_error_t::leading_zero:
            {
                // The zeros, and the separators among and after them, before the first other digit: `0_1` is `1`.
                // With no other digit after them, one digit stays: the run's last zero, or a `0` in place of a run
                // that ends in a separator, so `0_0` and `00` are `0`, and `0_` is `0` too.
                uint32_t run = 0;
                while (run < text.length && (text.data[run] == '0' || text.data[run] == '_'))
                {
                    run++;
                }
                core::string_view_t replacement = core::text("");
                if (run == text.length || !_is_digit(text.data[run]))
                {
                    if (text.data[run - 1] == '0')
                    {
                        run--;
                    }
                    else
                    {
                        replacement = core::text("0");
                    }
                }
                diagnostics::report(list, diagnostics::code_t::e0107, _range(lexer, start, end), text);
                diagnostics::fix(list, diagnostics::applicability_t::manual, core::text("remove the leading zeros"));
                diagnostics::edit(list, _range(lexer, start, start + run), replacement);
                break;
            }
            case core::number_error_t::misplaced_separator:
                diagnostics::report(list, diagnostics::code_t::e0108, _range(lexer, start + offset, start + offset + 1));
                diagnostics::fix(list, diagnostics::applicability_t::machine, core::text("remove it"));
                diagnostics::edit(list, _range(lexer, start + offset, start + offset + 1), core::text(""));
                break;
            case core::number_error_t::upper_case:
            {
                // `0X` or `0B` at the start, or an exponent's `E` at `offset`.
                uint32_t at = text.data[offset] == '0' ? offset + 1 : offset;
                uint32_t width = text.data[offset] == '0' ? 2 : 1;
                char lower = static_cast<char>(text.data[at] - 'A' + 'a');
                char replacement[2] = {'0', lower};
                core::string_view_t spelled = width == 2 ? core::string_view_t{.data = replacement, .length = 2} : core::string_view_t{.data = replacement + 1, .length = 1};
                diagnostics::report(list, diagnostics::code_t::e0110, _range(lexer, start + offset, start + offset + width), _slice(lexer, start + offset, start + offset + width));
                diagnostics::fix(list, diagnostics::applicability_t::machine, core::text("write it in lower case"));
                diagnostics::edit(list, _range(lexer, start + offset, start + offset + width), spelled);
                break;
            }
            case core::number_error_t::malformed:
                // `.5` and `5.` say what they mean (R10); `5.x`, `1e`, `1e+` and hex floats do not.
                diagnostics::report(list, diagnostics::code_t::e0111, _range(lexer, start, end), text);
                if (text.data[0] == '.')
                {
                    diagnostics::fix(list, diagnostics::applicability_t::machine, core::text("write `0` before the point"));
                    diagnostics::edit(list, _range(lexer, start, start), core::text("0"));
                }
                else if (text.data[text.length - 1] == '.' && !prefixed)
                {
                    diagnostics::fix(list, diagnostics::applicability_t::machine, core::text("write `0` after the point"));
                    diagnostics::edit(list, _range(lexer, end, end), core::text("0"));
                }
                break;
            case core::number_error_t::out_of_range:
                diagnostics::report(list, diagnostics::code_t::e9901, _range(lexer, start, end));
                break;
            case core::number_error_t::empty:
            case core::number_error_t::bad_digit:
            case core::number_error_t::none:
                diagnostics::report(list, diagnostics::code_t::e0109, _range(lexer, start, end), text);
                break;
            }
            _emit(lexer, kind_made, start, end, 0, TOKEN_ERROR);
        }

        // ---- names --------------------------------------------------------------------------------------------------

        // The keywords, from the token table's spellings without their backquotes.
        static bool _keyword(core::string_view_t text, token_kind_t *found)
        {
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_TOKENS); index++)
            {
                if (!(_TOKENS[index].flags & TOKEN_KEYWORD))
                {
                    continue;
                }
                core::string_view_t spelling = core::text(_TOKENS[index].spelling);
                if (spelling.length == text.length + 2 && memcmp(spelling.data + 1, text.data, text.length) == 0)
                {
                    *found = static_cast<token_kind_t>(index);
                    return true;
                }
            }
            return false;
        }

        // A name's text with each byte that is no part of valid UTF-8 written `\xFF`, which no other name can hold:
        // what reads a name after the lexer, a message or a constant's text form (10), takes it for UTF-8 (AQ696), and
        // `diagnostics::writable` knows the spelling. False when the allocator refuses.
        [[nodiscard]] static bool _spelled(core::string_view_t text, core::string_builder_t *out)
        {
            static const char DIGITS[] = "0123456789ABCDEF";
            uint32_t at = 0;
            while (at < text.length)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
                if (size == 0)
                {
                    unsigned char byte = static_cast<unsigned char>(text.data[at]);
                    const char spelling[] = {'\\', 'x', DIGITS[byte >> 4], DIGITS[byte & 15]};
                    if (!core::append(out, {.data = spelling, .length = sizeof(spelling)}))
                    {
                        return false;
                    }
                    at++;
                    continue;
                }
                if (!core::append(out, {.data = text.data + at, .length = size}))
                {
                    return false;
                }
                at += size;
            }
            return true;
        }

        // A run of letters, digits, `_` and anything not ASCII. With an ASCII letter, digit or `_` in it, it is a name,
        // its non-ASCII runs reported (E0104, or E0101 for invalid bytes) and kept in the name, so a name declared and
        // used the same way still agrees (01 "Source text"). With none, it is reported and skipped.
        static void _word(_lexer_t *lexer)
        {
            uint32_t start = lexer->at;
            uint32_t at = start;
            bool ascii = false;
            bool bytes_invalid = false;
            while (at < lexer->text.length)
            {
                unsigned char byte = static_cast<unsigned char>(lexer->text.data[at]);
                if (byte < 0x80)
                {
                    if (!_is_word(static_cast<char>(byte)))
                    {
                        break;
                    }
                    ascii = true;
                    at++;
                    continue;
                }
                uint32_t run_end = at;
                bool invalid = false;
                while (run_end < lexer->text.length && static_cast<unsigned char>(lexer->text.data[run_end]) >= 0x80)
                {
                    uint32_t code_point = 0;
                    uint32_t size = core::decode_utf8(lexer->text.data + run_end, lexer->text.length - run_end, &code_point);
                    if (size == 0)
                    {
                        invalid = true;
                        break;
                    }
                    run_end += size;
                }
                if (invalid)
                {
                    if (run_end > at)
                    {
                        diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0104, _range(lexer, at, run_end), _slice(lexer, at, run_end));
                    }
                    at = _invalid_run(lexer, run_end);
                    bytes_invalid = true;
                    continue;
                }
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0104, _range(lexer, at, run_end), _slice(lexer, at, run_end));
                at = run_end;
            }
            lexer->at = at;
            if (!ascii)
            {
                return;
            }
            core::string_view_t text = _slice(lexer, start, at);
            if (text.length == 1 && text.data[0] == '_')
            {
                _emit(lexer, token_kind_t::blank, start, at, 0, 0);
                return;
            }
            token_kind_t keyword = token_kind_t::end;
            bool is_keyword = _keyword(text, &keyword);
            // A keyword directly after `@` is an annotation's name (19), so it carries its name as an identifier does.
            const core::array_t<token_t> &tokens = lexer->tokens->tokens;
            bool named = !is_keyword || (tokens.count > 0 && kind(tokens.data[tokens.count - 1]) == token_kind_t::at);
            core::name_t name = {};
            core::string_builder_t spelled = {.bytes = {.allocator = lexer->decoded.bytes.allocator}};
            bool kept = !named || ((!bytes_invalid || _spelled(text, &spelled)) && core::intern(lexer->interner, bytes_invalid ? core::view(&spelled) : text, &name));
            core::destroy(&spelled);
            if (!kept)
            {
                lexer->refused = true;
                return;
            }
            _emit(lexer, is_keyword ? keyword : token_kind_t::identifier, start, at, name._value, 0);
        }

        // ---- punctuation --------------------------------------------------------------------------------------------

        struct _punctuation_t
        {
            const char *text;
            token_kind_t kind;
        };

        // Longest first, so `<<=` is one token and not `<<` and `=` (01 "Tokens").
        static const _punctuation_t _PUNCTUATION[] = {
            {"<<=", token_kind_t::shift_left_equal},
            {">>=", token_kind_t::shift_right_equal},
            {"..<", token_kind_t::dot_dot_less},
            {"..=", token_kind_t::dot_dot_equal},
            {"<<", token_kind_t::shift_left},
            {">>", token_kind_t::shift_right},
            {"&&", token_kind_t::and_and},
            {"||", token_kind_t::bar_bar},
            {"==", token_kind_t::equal_equal},
            {"!=", token_kind_t::bang_equal},
            {"<=", token_kind_t::less_equal},
            {">=", token_kind_t::greater_equal},
            {"::", token_kind_t::colon_colon},
            {":=", token_kind_t::colon_equal},
            {"+=", token_kind_t::plus_equal},
            {"-=", token_kind_t::minus_equal},
            {"*=", token_kind_t::star_equal},
            {"/=", token_kind_t::slash_equal},
            {"%=", token_kind_t::percent_equal},
            {"&=", token_kind_t::ampersand_equal},
            {"|=", token_kind_t::bar_equal},
            {"^=", token_kind_t::caret_equal},
            {"++", token_kind_t::plus_plus},
            {"--", token_kind_t::minus_minus},
            {"??", token_kind_t::question_question},
            {"?.", token_kind_t::question_dot},
            {"=>", token_kind_t::fat_arrow},
            {"**", token_kind_t::star_star},
            {"..", token_kind_t::dot_dot},
            {"->", token_kind_t::arrow},
            {"+", token_kind_t::plus},
            {"-", token_kind_t::minus},
            {"*", token_kind_t::star},
            {"/", token_kind_t::slash},
            {"%", token_kind_t::percent},
            {"&", token_kind_t::ampersand},
            {"|", token_kind_t::bar},
            {"^", token_kind_t::caret},
            {"~", token_kind_t::tilde},
            {"!", token_kind_t::bang},
            {"<", token_kind_t::less},
            {">", token_kind_t::greater},
            {"=", token_kind_t::equal},
            {"(", token_kind_t::left_parenthesis},
            {")", token_kind_t::right_parenthesis},
            {"{", token_kind_t::left_brace},
            {"}", token_kind_t::right_brace},
            {"[", token_kind_t::left_bracket},
            {"]", token_kind_t::right_bracket},
            {",", token_kind_t::comma},
            {":", token_kind_t::colon},
            {".", token_kind_t::dot},
            {"?", token_kind_t::question},
            {"@", token_kind_t::at},
            {";", token_kind_t::semicolon},
        };

        static bool _punctuation(const _lexer_t *lexer, token_kind_t *found, uint32_t *length)
        {
            for (const _punctuation_t &entry : _PUNCTUATION)
            {
                core::string_view_t text = core::text(entry.text);
                if (lexer->at + text.length <= lexer->text.length && memcmp(lexer->text.data + lexer->at, text.data, text.length) == 0)
                {
                    *found = entry.kind;
                    *length = text.length;
                    return true;
                }
            }
            return false;
        }

        // ---- code ---------------------------------------------------------------------------------------------------

        // Whether a byte starts no token: control characters other than whitespace, and the ASCII characters no rule
        // uses (`$`, `` ` ``, `\`). Bytes from 0x80 are E0104's or E0101's, and NUL is E0102's.
        static bool _is_unexpected(unsigned char byte)
        {
            return (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r' && byte != 0) || byte == 0x7F || byte == '$' || byte == '`' || byte == '\\';
        }

        // `//` and `/*`, which other languages comment with (E0120): read as comments, with a fix to `#` where one is
        // sure to be right.
        static void _c_comment(_lexer_t *lexer)
        {
            uint32_t start = lexer->at;
            bool block = _byte(lexer, start + 1) == '*';
            diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0120, _range(lexer, start, start + 2), _slice(lexer, start, start + 2));
            if (!block)
            {
                diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::machine, core::text("comment with `#`"));
                diagnostics::edit(lexer->diagnostics, _range(lexer, start, start + 2), core::text("#"));
                _comment(lexer, start);
                return;
            }
            // Everything to the next `*/`, over line endings too, which still end lines.
            uint32_t at = start + 2;
            bool one_line = true;
            while (at < lexer->text.length && !(lexer->text.data[at] == '*' && _byte(lexer, at + 1) == '/'))
            {
                if (_is_line_ending(lexer, at))
                {
                    one_line = false;
                    lexer->at = at;
                    uint32_t size = lexer->text.data[at] == '\r' && _byte(lexer, at + 1) == '\n' ? 2 : 1;
                    lexer->line_has_content = true;
                    _line_ending(lexer, size);
                    at = lexer->at;
                    continue;
                }
                at++;
            }
            uint32_t end = at < lexer->text.length ? at + 2 : at;
            // On one line with nothing after it, `#` in place of `/*` and nothing in place of `*/` is the same comment.
            uint32_t after = end;
            while (after < lexer->text.length && (lexer->text.data[after] == ' ' || lexer->text.data[after] == '\t'))
            {
                after++;
            }
            if (one_line && at < lexer->text.length && (after >= lexer->text.length || _is_line_ending(lexer, after)))
            {
                diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::machine, core::text("comment with `#`"));
                diagnostics::edit(lexer->diagnostics, _range(lexer, start, start + 2), core::text("#"));
                diagnostics::edit(lexer->diagnostics, _range(lexer, at, end), core::text(""));
            }
            lexer->line_has_content = true;
            lexer->at = end;
        }

        // One step in code: whitespace, a line ending, a comment, or one token.
        static void _code(_lexer_t *lexer)
        {
            _frame_t *interpolation = _top(lexer);
            uint32_t at = lexer->at;
            if (at >= lexer->text.length || _is_line_ending(lexer, at))
            {
                if (interpolation)
                {
                    _collapse(lexer, true); // unclosed on its line, or in its file
                    return;
                }
                if (at >= lexer->text.length)
                {
                    return;
                }
                char ending = lexer->text.data[at];
                if (ending == '\r' && _byte(lexer, at + 1) == '\n')
                {
                    _line_ending(lexer, 2);
                    return;
                }
                if (ending == '\r')
                {
                    diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0103, _range(lexer, at, at + 1));
                    diagnostics::fix(lexer->diagnostics, diagnostics::applicability_t::machine, core::text("end the line with a line feed"));
                    diagnostics::edit(lexer->diagnostics, _range(lexer, at, at + 1), core::text("\n"));
                }
                _line_ending(lexer, 1);
                return;
            }
            unsigned char byte = static_cast<unsigned char>(lexer->text.data[at]);
            char character = static_cast<char>(byte);
            if (character == ' ' || character == '\t')
            {
                lexer->at = at + 1;
                return;
            }
            if (character == '#')
            {
                if (interpolation && interpolation->comment == _NONE)
                {
                    interpolation->comment = at;
                }
                _comment(lexer, at);
                return;
            }
            if (character == '/' && (_byte(lexer, at + 1) == '/' || _byte(lexer, at + 1) == '*'))
            {
                _c_comment(lexer);
                return;
            }
            if (byte == 0)
            {
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0102, _range(lexer, at, at + 1));
                lexer->at = at + 1;
                return;
            }
            if (_is_unexpected(byte))
            {
                // One E0105 for each run of them (plans/003 01 R7).
                uint32_t end = at;
                while (end < lexer->text.length && _is_unexpected(static_cast<unsigned char>(lexer->text.data[end])))
                {
                    end++;
                }
                diagnostics::report(lexer->diagnostics, diagnostics::code_t::e0105, _range(lexer, at, end), _slice(lexer, at, end));
                lexer->at = end;
                return;
            }
            if (character == '"')
            {
                _string(lexer);
                return;
            }
            uint32_t hashes = 0;
            if (character == 'r' && _raw_opening(lexer, at, &hashes))
            {
                _raw_string(lexer, hashes);
                return;
            }
            if (character == '\'')
            {
                _character(lexer);
                return;
            }
            if (_is_digit(character) || (character == '.' && _dot_starts_number(lexer)))
            {
                _number(lexer);
                return;
            }
            if (_is_word(character) || byte >= 0x80)
            {
                _word(lexer);
                return;
            }
            token_kind_t found = token_kind_t::end;
            uint32_t length = 0;
            bool matched = _punctuation(lexer, &found, &length);
            PYCO_SCRIPT_ASSERT(matched, "every printable ASCII character starts a token or is unexpected");
            PYCO_SCRIPT_UNUSED(matched); // checked by the assert only
            if (interpolation)
            {
                // In an interpolation, brackets are counted, and at depth 0 a `}` ends it and a `:` begins its format
                // specifier (01 "Interpolation", 10 "Format specifiers").
                if (interpolation->depth == 0 && found == token_kind_t::right_brace)
                {
                    lexer->frames.count--;
                    _frame_t *string = _top(lexer);
                    string->part_start = at + 1;
                    core::clear(&lexer->decoded);
                    lexer->at = at + 1;
                    return;
                }
                if (interpolation->depth == 0 && found == token_kind_t::colon)
                {
                    uint32_t end = at + 1;
                    while (end < lexer->text.length && lexer->text.data[end] != '}' && !_is_line_ending(lexer, end))
                    {
                        end++;
                    }
                    _emit(lexer, token_kind_t::format_specifier, at + 1, end, 0, 0);
                    lexer->at = end;
                    return;
                }
                if (found == token_kind_t::left_parenthesis || found == token_kind_t::left_bracket || found == token_kind_t::left_brace)
                {
                    interpolation->depth++;
                }
                else if ((found == token_kind_t::right_parenthesis || found == token_kind_t::right_bracket || found == token_kind_t::right_brace) && interpolation->depth > 0)
                {
                    interpolation->depth--;
                }
            }
            _emit(lexer, found, at, at + length, 0, 0);
            lexer->at = at + length;
        }

        bool lex(const source::registry_t *registry, uint32_t file, core::interner_t *interner, diagnostics::list_t *diagnostics, tokens_t *tokens)
        {
            tokens->tokens.allocator = tokens->allocator;
            tokens->integers.allocator = tokens->allocator;
            tokens->floats.allocator = tokens->allocator;
            tokens->strings.allocator = tokens->allocator;
            tokens->documentation.allocator = tokens->allocator;
            tokens->errors.allocator = tokens->allocator;
            tokens->_text.parent = tokens->_text.parent ? tokens->_text.parent : tokens->allocator;
            const source::file_t &source = source::file(registry, file);
            _lexer_t lexer = {
                .text = source.text,
                .base = source.base,
                .interner = interner,
                .diagnostics = diagnostics,
                .tokens = tokens,
                .at = 0,
                .line_break = false,
                .blank_line = false,
                .line_has_content = false,
                .comment_run = false,
                .run_start = 0,
                .run_end = 0,
                .errors = diagnostics::errors_reported(diagnostics),
                .refused = false,
                .frames = {.allocator = tokens->allocator},
                .decoded = {.bytes = {.allocator = tokens->allocator}},
            };
            // A byte order mark at the very start is not part of the text (01 "Source text").
            if (lexer.text.length >= 3 && memcmp(lexer.text.data, "\xEF\xBB\xBF", 3) == 0)
            {
                lexer.at = 3;
            }
            while (!lexer.refused)
            {
                _frame_t *top = _top(&lexer);
                if (!top && _at_end(&lexer))
                {
                    break;
                }
                // Every step reads at least one byte, opens or closes a frame, or makes a token, so the lexer ends on
                // any input; a step that did none of these would be a hang, which the fuzz smoke would find here.
                uint32_t at_before = lexer.at;
                uint32_t frames_before = lexer.frames.count;
                uint32_t tokens_before = tokens->tokens.count;
                if (top && top->mode == _mode_t::string)
                {
                    _string_part(&lexer);
                }
                else
                {
                    _code(&lexer);
                }
                PYCO_SCRIPT_ASSERT(lexer.refused || lexer.at != at_before || lexer.frames.count != frames_before || tokens->tokens.count != tokens_before, "each step of the lexer makes progress");
                PYCO_SCRIPT_UNUSED(at_before); // read by the assert only, like the two below
                PYCO_SCRIPT_UNUSED(frames_before);
                PYCO_SCRIPT_UNUSED(tokens_before);
            }
            lexer.comment_run = false; // a comment run at the end of a file documents nothing
            _emit(&lexer, token_kind_t::end, lexer.text.length, lexer.text.length, 0, 0);
            core::destroy(&lexer.frames);
            core::destroy(&lexer.decoded);
            return !lexer.refused;
        }
    } // namespace syntax
} // namespace pyco_script
