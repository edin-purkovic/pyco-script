#pragma once
// syntax/syntax.h - tokens and the lexer (docs/language 01), the first stage of the compiler. It builds on source/ and
// diagnostics/ (plans/003 V1); the parser (stage 02) will join it here.
//
// A file is lexed whole into an array of tokens (plans/003 01 R6). Each lexical error gives one diagnostic and a token
// the parser accepts where it stands, so nothing cascades (R7): an unterminated string is a string, a malformed number
// a number, both with TOKEN_ERROR. Line endings are not tokens: each token says whether one came before it, and the
// parser applies 01's "How statements end" from that and the token table (R4).

#include "../diagnostics/diagnostics.h"

namespace pyco
{
    namespace syntax
    {
        // ---- tokens (tokens.inc) ------------------------------------------------------------------------------------

        constexpr uint32_t TOKEN_ENDS_LINE = 1u << 0; // a line ending after it ends a statement (01 rule 2)
        constexpr uint32_t TOKEN_BINARY = 1u << 1;    // a binary operator, which a line can't start with (rule 3)
        constexpr uint32_t TOKEN_KEYWORD = 1u << 2;   // a reserved word, which can't name anything (E0119)

        enum class token_kind_t : uint32_t
        {
#define PYCO_TOKEN(name, spelling, flags) name,
#include "tokens.inc"
#undef PYCO_TOKEN
        };

        // The token's text, or how a diagnostic names a token whose text varies: "`)`", "a name".
        core::string_view_t token_spelling(token_kind_t kind);
        uint32_t token_flags(token_kind_t kind); // TOKEN_*
        uint32_t token_kind_count();

        // What a token says about itself, beyond its kind.
        constexpr uint8_t TOKEN_LINE_BREAK_BEFORE = 1u << 0; // a line ending came between it and the token before
        constexpr uint8_t TOKEN_BLANK_LINE_BEFORE = 1u << 1; // a line of whitespace alone came between them
        constexpr uint8_t TOKEN_ERROR = 1u << 2;             // a literal with a lexical error, already reported
        constexpr uint8_t TOKEN_DOCUMENTED = 1u << 3;        // a documentation run stands directly above it

        // A token: 16 bytes (R6). The payload is the token's value:
        // - an identifier's name in the compilation's interner;
        // - an integer's, a float's or a string part's index in its file's literal table;
        // - a character literal's Unicode scalar value itself.
        struct token_t
        {
            uint8_t _kind; // a token_kind_t, kept in one byte
            uint8_t flags; // TOKEN_LINE_BREAK_BEFORE and the rest
            uint16_t _reserved;
            source::location_t start;
            uint32_t length;
            uint32_t payload;
        };

        inline token_kind_t kind(const token_t &token)
        {
            return static_cast<token_kind_t>(token._kind);
        }

        inline source::range_t range(const token_t &token)
        {
            return {.start = token.start, .end = {._value = token.start._value + token.length}};
        }

        // A run of comment lines directly above a token, with no blank line between (01 "Comments"): the parser gives
        // it to the declaration that token begins, past its annotations (19).
        struct documentation_t
        {
            uint32_t token; // the token's index
            source::range_t range;
        };

        // One file's tokens, its literals' values and its documentation. Literal text lives in the arena; the source
        // text a float's digits point into is the registry's, which outlives this.
        struct tokens_t
        {
            const allocator_t *allocator;  // 0 = the heap
            core::array_t<token_t> tokens; // ends with one `end` token, at the file's end
            core::array_t<core::uint128_t> integers;
            core::array_t<core::decimal_number_t> floats; // rounded once, to the type they take, by the checker
            core::array_t<core::string_view_t> strings;   // each string part's decoded text, valid UTF-8
            core::array_t<documentation_t> documentation; // in token order
            core::arena_t _text;
        };

        // Interpolations nested deeper than this, `"{ "{ ... }" }"`, are E9906, so the lexer's mode stack is bounded
        // whatever its input (plans/003 01 K9).
        constexpr uint32_t INTERPOLATION_MAXIMUM_DEPTH = 16;

        // ---- the lexer (lexer.cpp) ----------------------------------------------------------------------------------

        // Lexes one file of `registry` into `tokens`, names into `interner`, and its lexical errors into `diagnostics`:
        // E0101 to E0105, E0107 to E0118, E0120, E9901 and E9906. A `;` is a token: E0106 is the parser's, since in a
        // C-style `for` header the error is E0411 instead. False when an allocator refuses, with `tokens` incomplete; the
        // diagnostics list then says it is out of memory too, or the lexer's own allocation failed.
        bool lex(const source::registry_t *registry, uint32_t file, core::interner_t *interner, diagnostics::list_t *diagnostics, tokens_t *tokens);
        void destroy(tokens_t *tokens);
    } // namespace syntax
} // namespace pyco
