// tests/fuzzer/dictionary.cpp - Pyco Script's words for the source target (fuzzer.h, plans/003 10 R18): every token the
// lexer's table (pyco-script/src/syntax/tokens.inc) spells in backquotes, a keyword, an operator or a piece of
// punctuation, without the backquotes. The table is read through its own macro, so a token the table gains is a word
// here, and the fuzzer suite's case holds the words to the syntax module's `token_spelling` of every kind. Then the
// universe's names no token spells that a stage's forms rest on: `must` and the `checked_*` functions, which give an
// optional (plans/005-data 04 R10; `none`, `??`, `?.`, `?`, `try`, `fail` and `or` are tokens); and a raw string's
// openings and closes, fences of none to two (005/05 R22), which no token spells, a raw string being a string token.

#include "fuzzer.h"

namespace pyco_script
{
    namespace fuzzer
    {
        namespace
        {
            const char *const _SPELLINGS[] = {
#define PYCO_SCRIPT_TOKEN(name, spelling, flags) spelling,
#include <pyco-script/src/syntax/tokens.inc>
#undef PYCO_SCRIPT_TOKEN
            };

            const char *const _NAMES[] = {"must", "checked_add", "checked_sub", "checked_mul", "checked_neg", "checked_convert", "r\"", "r#\"", "\"#", "r##\"", "\"##"};

            core::string_view_t _words[PYCO_SCRIPT_COUNT_OF(_SPELLINGS) + PYCO_SCRIPT_COUNT_OF(_NAMES)];
            uint32_t _word_count = 0;
            bool _made = false;
        } // namespace

        const core::string_view_t *pyco_dictionary(uint32_t *count)
        {
            if (!_made)
            {
                for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_SPELLINGS); index++)
                {
                    core::string_view_t spelling = core::text(_SPELLINGS[index]);
                    if (spelling.length >= 3 && spelling.data[0] == '`' && spelling.data[spelling.length - 1] == '`')
                    {
                        _words[_word_count++] = {.data = spelling.data + 1, .length = spelling.length - 2};
                    }
                }
                for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_NAMES); index++)
                {
                    _words[_word_count++] = core::text(_NAMES[index]);
                }
                _made = true;
            }
            *count = _word_count;
            return _words;
        }
    } // namespace fuzzer
} // namespace pyco_script
