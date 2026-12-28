// host/type_text.cpp - a type a host writes as text (registry.h), `?scene.level` or `[4]physics.shapes.layer`: read
// through the script's own lexer, so its names, its numbers and its comments are the language's, and made of the types
// its registry holds. A name stands with its module's whole path, as a type's text form writes it (10). It stands on
// syntax/ and nothing above it, so a library without the checker reads one too.

#include "registry.h"

#include "../syntax/syntax.h"

namespace pyco_script
{
    namespace host
    {
        // How deep a type's text nests, as its parts do.
        constexpr uint32_t _NESTING_MAXIMUM = bytecode::RECORD_DEPTH_MAXIMUM;

        // One text being read, `at` its next token.
        struct _reading_t
        {
            registry_t *host;
            const source::registry_t *registry;
            const syntax::tokens_t *tokens;
            core::string_view_t text;
            uint32_t at;
            core::string_builder_t *reason;
            bool *refused;
        };

        static syntax::token_kind_t _kind(const _reading_t *reading, uint32_t at)
        {
            return syntax::kind(core::at(&reading->tokens->tokens, at)); // the last is the text's end, which nothing passes
        }

        static uint32_t _no_type(_reading_t *reading, core::string_view_t written, const char *why)
        {
            core::string_builder_t *reason = reading->reason;
            *reading->refused = *reading->refused || !(core::append_byte(reason, '`') && append_given(reason, written) && core::append(reason, core::text("` ")) && core::append(reason, core::text(why)));
            return UINT32_MAX;
        }

        static uint32_t _not_shared(_reading_t *reading)
        {
            return _no_type(reading, reading->text, "is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
        }

        static uint32_t _made(_reading_t *reading, type_kind_t kind, uint32_t element, uint32_t value, uint32_t length)
        {
            return element == UINT32_MAX || value == UINT32_MAX ? UINT32_MAX : made_type(reading->host, kind, element, value, length, reading->reason, reading->refused);
        }

        // Whether the brackets that open before `at` hold a map's `:`, one of their own and of none inside them.
        static bool _is_map(const _reading_t *reading, uint32_t at)
        {
            uint32_t open = 1;
            while (_kind(reading, at) != syntax::token_kind_t::end)
            {
                syntax::token_kind_t kind = _kind(reading, at++);
                open += kind == syntax::token_kind_t::left_bracket ? 1 : 0;
                open -= kind == syntax::token_kind_t::right_bracket ? 1 : 0;
                if (open == 0 || (open == 1 && kind == syntax::token_kind_t::colon))
                {
                    return open == 1;
                }
            }
            return false;
        }

        // The type from the next token on, read past its last; UINT32_MAX with the reason of one that is none.
        static uint32_t _type(_reading_t *reading, uint32_t level)
        {
            if (level > _NESTING_MAXIMUM)
            {
                return _no_type(reading, reading->text, "nests past 64 deep");
            }
            syntax::token_kind_t kind = _kind(reading, reading->at);
            if (kind == syntax::token_kind_t::end)
            {
                return _no_type(reading, reading->text, "is no type: it ends before its type does");
            }
            if (kind == syntax::token_kind_t::question)
            {
                reading->at++;
                return _made(reading, type_kind_t::optional, _type(reading, level + 1), 0, 0);
            }
            if (kind == syntax::token_kind_t::question_question)
            {
                reading->at++;
                return _made(reading, type_kind_t::optional, _made(reading, type_kind_t::optional, _type(reading, level + 2), 0, 0), 0, 0);
            }
            if (kind == syntax::token_kind_t::left_bracket)
            {
                uint32_t inside = ++reading->at;
                if (_kind(reading, inside) == syntax::token_kind_t::right_bracket)
                {
                    reading->at++;
                    return _made(reading, type_kind_t::array, _type(reading, level + 1), 0, 0);
                }
                if (_is_map(reading, inside))
                {
                    uint32_t key = _type(reading, level + 1);
                    if (key != UINT32_MAX && _kind(reading, reading->at) != syntax::token_kind_t::colon)
                    {
                        return _not_shared(reading);
                    }
                    reading->at += key == UINT32_MAX ? 0 : 1;
                    uint32_t value = key == UINT32_MAX ? UINT32_MAX : _type(reading, level + 1);
                    if (value != UINT32_MAX && _kind(reading, reading->at) != syntax::token_kind_t::right_bracket)
                    {
                        return _not_shared(reading);
                    }
                    reading->at += value == UINT32_MAX ? 0 : 1;
                    return _made(reading, type_kind_t::map, key, value, 0);
                }
                bool number = _kind(reading, inside) == syntax::token_kind_t::integer && _kind(reading, inside + 1) == syntax::token_kind_t::right_bracket;
                core::uint128_t count = number ? core::at(&reading->tokens->integers, core::at(&reading->tokens->tokens, inside).payload) : core::uint128_t{};
                if (!number || count.high != 0 || count.low >= (1ull << 31))
                {
                    return _no_type(reading, reading->text, "has no length a host's array has: a number below 2^31");
                }
                reading->at += 2;
                return _made(reading, type_kind_t::fixed, _type(reading, level + 1), 0, static_cast<uint32_t>(count.low));
            }
            if (kind != syntax::token_kind_t::identifier)
            {
                return _not_shared(reading);
            }
            // A name, with every one before it that a dot joins to it.
            source::range_t named = syntax::range(core::at(&reading->tokens->tokens, reading->at));
            bool dotted = false;
            reading->at++;
            while (_kind(reading, reading->at) == syntax::token_kind_t::dot && _kind(reading, reading->at + 1) == syntax::token_kind_t::identifier)
            {
                named.end = syntax::range(core::at(&reading->tokens->tokens, reading->at + 1)).end;
                dotted = true;
                reading->at += 2;
            }
            if (_kind(reading, reading->at) == syntax::token_kind_t::left_bracket)
            {
                return _not_shared(reading); // `span[int]`, or a generic's instance
            }
            core::string_view_t written = source::text(reading->registry, named);
            const uint32_t *known = core::find(&reading->host->type_names, written);
            return known != nullptr ? *known : _no_type(reading, written, dotted ? "is no type of this host: declare it before what uses it" : "is no type: one of the host's own is written with its module's path, as `scene.level`");
        }

        uint32_t read_type(registry_t *registry, core::string_view_t text, core::string_builder_t *reason, bool *refused)
        {
            const uint32_t *known = core::find(&registry->type_names, text);
            if (known != nullptr)
            {
                return *known;
            }
            if (core::valid_utf8_length(text.data, text.length) != text.length)
            {
                *refused = *refused || !core::append(reason, core::text("its type's text is not UTF-8"));
                return UINT32_MAX;
            }
            const allocator_t *allocator = registry->allocator;
            source::registry_t files = {.allocator = allocator};
            core::interner_t interner = {.allocator = allocator};
            diagnostics::list_t diagnostics = {.allocator = allocator};
            syntax::tokens_t tokens = {.allocator = allocator};
            uint32_t file = 0;
            source::add_result_t added = source::add_file(&files, core::text("a host's type"), text, 0, &file);
            bool kept = added != source::add_result_t::refused && syntax::lex(&files, file, &interner, &diagnostics, &tokens) && diagnostics::finish(&diagnostics, &files) && !diagnostics::out_of_memory(&diagnostics);
            uint32_t type = UINT32_MAX;
            *refused = *refused || !kept;
            if (kept && diagnostics::has_errors(&diagnostics))
            {
                *refused = *refused || !(core::append_byte(reason, '`') && append_given(reason, text) && core::append(reason, core::text("` is no type: ")) && append_given(reason, diagnostics::diagnostic(&diagnostics, 0).message, 4 * SHOWN_MOST));
            }
            else if (kept)
            {
                _reading_t reading = {.host = registry, .registry = &files, .tokens = &tokens, .text = text, .at = 0, .reason = reason, .refused = refused};
                type = _type(&reading, 0);
                if (type != UINT32_MAX && _kind(&reading, reading.at) != syntax::token_kind_t::end)
                {
                    type = _kind(&reading, reading.at) == syntax::token_kind_t::keyword_or ? _not_shared(&reading) : _no_type(&reading, text, "is more than one type");
                }
            }
            syntax::destroy(&tokens);
            diagnostics::destroy(&diagnostics);
            core::destroy(&interner);
            source::destroy(&files);
            return type;
        }
    } // namespace host
} // namespace pyco_script
