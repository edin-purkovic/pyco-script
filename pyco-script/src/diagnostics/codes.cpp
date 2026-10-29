// diagnostics/codes.cpp - the code table: each code of codes.inc with its text ("E0201"), its severity, its pattern
// and how many arguments the pattern takes. The patterns' placeholders are checked when the library is compiled.

#include "diagnostics.h"

namespace pyco_script
{
    namespace diagnostics
    {
        struct _code_row_t
        {
            char text[6];            // "E0201" and its NUL
            const char *pattern;     //
            uint32_t argument_count; // UINT32_MAX for a pattern that breaks the placeholder rules
        };

        // How many arguments `pattern` takes: its placeholders are `{0}` to `{n-1}`, each used at least once and none
        // skipped, and `{{` and `}}` are literal braces. Any other brace breaks the rules: UINT32_MAX.
        constexpr uint32_t _argument_count(const char *pattern)
        {
            uint32_t used = 0; // one bit per placeholder number
            for (uint32_t at = 0; pattern[at]; at++)
            {
                char character = pattern[at];
                if (character == '{' && pattern[at + 1] == '{')
                {
                    at++;
                }
                else if (character == '}' && pattern[at + 1] == '}')
                {
                    at++;
                }
                else if (character == '{' && pattern[at + 1] >= '0' && pattern[at + 1] <= '9' && pattern[at + 2] == '}')
                {
                    used |= 1u << (pattern[at + 1] - '0');
                    at += 2;
                }
                else if (character == '{' || character == '}')
                {
                    return UINT32_MAX;
                }
            }
            // `used` must be the low bits only: 0b0111 for three placeholders, never 0b0101.
            if ((used & (used + 1)) != 0)
            {
                return UINT32_MAX;
            }
            uint32_t count = 0;
            for (; used; used >>= 1)
            {
                count++;
            }
            return count;
        }

        // A row from the X-macro's name (`e0201`) and pattern: the text is the name with its letter in upper case.
        constexpr _code_row_t _row(const char *name, const char *pattern)
        {
            _code_row_t row = {.text = {}, .pattern = pattern, .argument_count = _argument_count(pattern)};
            for (uint32_t at = 0; at < 5 && name[at]; at++)
            {
                char character = name[at];
                row.text[at] = at == 0 && character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
            }
            return row;
        }

        constexpr _code_row_t _CODES[] = {
            _row("", ""), // code_t::none
#define PYCO_SCRIPT_CODE(name, pattern) _row(#name, pattern),
#include "codes.inc"
#undef PYCO_SCRIPT_CODE
        };

        // Every row is a code of an `E` or a `W` and four digits, with a pattern that keeps the placeholder rules.
        constexpr bool _rows_are_valid()
        {
            for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(_CODES); index++)
            {
                const _code_row_t &row = _CODES[index];
                bool letter = row.text[0] == 'E' || row.text[0] == 'W';
                bool digits = true;
                for (uint32_t at = 1; at < 5; at++)
                {
                    digits = digits && row.text[at] >= '0' && row.text[at] <= '9';
                }
                if (!letter || !digits || row.text[5] != 0 || row.argument_count == UINT32_MAX || !row.pattern[0])
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(_rows_are_valid(), "every code in codes.inc is E or W and four digits, with a pattern whose placeholders are {0} to {n-1}");

        static const _code_row_t &_code_row(code_t code)
        {
            uint32_t index = static_cast<uint32_t>(code);
            PYCO_SCRIPT_ASSERT(index > 0 && index < PYCO_SCRIPT_COUNT_OF(_CODES), "a code of the table");
            return _CODES[index];
        }

        uint32_t code_count()
        {
            return PYCO_SCRIPT_COUNT_OF(_CODES) - 1;
        }

        code_t code_at(uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < code_count(), "an index of the code table");
            return static_cast<code_t>(index + 1);
        }

        core::string_view_t code_text(code_t code)
        {
            return {.data = _code_row(code).text, .length = 5};
        }

        severity_t code_severity(code_t code)
        {
            return _code_row(code).text[0] == 'W' ? severity_t::warning : severity_t::error;
        }

        core::string_view_t code_pattern(code_t code)
        {
            return core::text(_code_row(code).pattern);
        }

        uint32_t code_argument_count(code_t code)
        {
            return _code_row(code).argument_count;
        }

        bool code_from_text(core::string_view_t text, code_t *code)
        {
            for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(_CODES); index++)
            {
                if (core::equal(text, {.data = _CODES[index].text, .length = 5}))
                {
                    *code = static_cast<code_t>(index);
                    return true;
                }
            }
            return false;
        }
    } // namespace diagnostics
} // namespace pyco_script
