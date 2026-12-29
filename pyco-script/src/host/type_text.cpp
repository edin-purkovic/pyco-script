// host/type_text.cpp - a type a host writes as text (registry.h), `?scene.level` or `[4]physics.shapes.layer`: read
// through the script's own lexer, so its names, its numbers and its comments are the language's, and made of the types
// its registry holds. A name stands with its module's whole path, as a type's text form writes it (10). It stands on
// syntax/ and nothing above it, so a library without the checker reads one too.

#include "registry.h"

#include "../syntax/syntax.h"

#include <string.h>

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

        // ---- a signature ----

        static bool _no_signature(_reading_t *reading)
        {
            _no_type(reading, reading->text, "is no signature a host's function has: one is written `function(count int, &near scene.node) int`, each parameter's name before its type");
            return false;
        }

        static bool _function(_reading_t *reading, uint32_t level, bool named, core::array_t<parameter_t> *parameters, core::array_t<uint32_t> *results);

        // A parameter's type: any that is shared, or one of the two that a signature alone has beside a result's, a
        // span and a function's type.
        static uint32_t _parameter_type(_reading_t *reading, uint32_t level)
        {
            uint32_t first = reading->at;
            if (_kind(reading, first) == syntax::token_kind_t::keyword_function)
            {
                const allocator_t *allocator = reading->host->allocator;
                core::array_t<parameter_t> parameters = {.allocator = allocator};
                core::array_t<uint32_t> results = {.allocator = allocator};
                reading->at++;
                bool read = level < _NESTING_MAXIMUM ? _function(reading, level + 1, false, &parameters, &results) : _no_signature(reading);
                const uint32_t made = read ? function_type(reading->host, {.data = parameters.data, .count = parameters.count}, {.data = results.data, .count = results.count}, reading->reason, reading->refused) : UINT32_MAX;
                core::destroy(&parameters);
                core::destroy(&results);
                return made;
            }
            bool span = _kind(reading, first) == syntax::token_kind_t::identifier && _kind(reading, first + 1) == syntax::token_kind_t::left_bracket &&
                        core::equal(source::text(reading->registry, syntax::range(core::at(&reading->tokens->tokens, first))), core::text("span"));
            if (!span)
            {
                return _type(reading, level);
            }
            reading->at += 2;
            uint32_t element = _type(reading, level + 1);
            if (element != UINT32_MAX && _kind(reading, reading->at) != syntax::token_kind_t::right_bracket)
            {
                return _not_shared(reading);
            }
            reading->at += element == UINT32_MAX ? 0 : 1;
            return _made(reading, type_kind_t::span, element, 0, 0);
        }

        // The type of a parameter's row or of a result's: with its `or`, which a signature has after a result alone.
        static uint32_t _row_type(_reading_t *reading)
        {
            const uint32_t type = _parameter_type(reading, 0);
            if (type == UINT32_MAX || _kind(reading, reading->at) != syntax::token_kind_t::keyword_or)
            {
                return type;
            }
            reading->at++;
            return _made(reading, type_kind_t::result, type, _type(reading, 0), 0);
        }

        // A function's parameters and results, from its `(` on, each parameter's name before its type where `named`.
        static bool _function(_reading_t *reading, uint32_t level, bool named, core::array_t<parameter_t> *parameters, core::array_t<uint32_t> *results)
        {
            if (_kind(reading, reading->at) != syntax::token_kind_t::left_parenthesis)
            {
                return _no_signature(reading); // a generic's `[`, among the rest
            }
            reading->at++;
            while (_kind(reading, reading->at) != syntax::token_kind_t::right_parenthesis)
            {
                parameter_t made = {.name = {}, .type = 0, .mode = bytecode::parameter_mode_t::value};
                if (_kind(reading, reading->at) == syntax::token_kind_t::ampersand)
                {
                    bool written = _kind(reading, ++reading->at) == syntax::token_kind_t::keyword_mutable;
                    made.mode = written ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference;
                    reading->at += written ? 1 : 0;
                }
                if (named)
                {
                    syntax::token_kind_t after = _kind(reading, reading->at) == syntax::token_kind_t::identifier ? _kind(reading, reading->at + 1) : syntax::token_kind_t::end;
                    if (after == syntax::token_kind_t::end || after == syntax::token_kind_t::comma || after == syntax::token_kind_t::dot || after == syntax::token_kind_t::right_parenthesis)
                    {
                        return _no_signature(reading);
                    }
                    core::string_view_t name = source::text(reading->registry, syntax::range(core::at(&reading->tokens->tokens, reading->at++)));
                    char *kept = static_cast<char *>(core::allocate(&reading->host->texts, name.length, 1));
                    if (kept == nullptr)
                    {
                        *reading->refused = true;
                        return false;
                    }
                    memcpy(kept, name.data, name.length);
                    made.name = {.data = kept, .length = name.length};
                }
                made.type = _parameter_type(reading, level);
                if (made.type == UINT32_MAX || !core::push(parameters, made))
                {
                    *reading->refused = *reading->refused || made.type != UINT32_MAX;
                    return false;
                }
                if (_kind(reading, reading->at) == syntax::token_kind_t::comma)
                {
                    reading->at++;
                }
                else if (_kind(reading, reading->at) != syntax::token_kind_t::right_parenthesis)
                {
                    return _no_signature(reading);
                }
            }
            reading->at++;
            syntax::token_kind_t kind = _kind(reading, reading->at);
            if (kind == syntax::token_kind_t::end || (!named && (kind == syntax::token_kind_t::comma || kind == syntax::token_kind_t::right_parenthesis)))
            {
                return true; // it gives nothing
            }
            bool several = kind == syntax::token_kind_t::left_parenthesis;
            reading->at += several ? 1 : 0;
            for (;;)
            {
                uint32_t type = _type(reading, level);
                if (type != UINT32_MAX && !several && _kind(reading, reading->at) == syntax::token_kind_t::keyword_or)
                {
                    reading->at++;
                    type = _made(reading, type_kind_t::result, type, _type(reading, level), 0);
                }
                if (type == UINT32_MAX || !core::push(results, type))
                {
                    *reading->refused = *reading->refused || type != UINT32_MAX;
                    return false;
                }
                if (!several)
                {
                    return true;
                }
                bool more = _kind(reading, reading->at) == syntax::token_kind_t::comma;
                reading->at += more ? 1 : 0;
                if (_kind(reading, reading->at) == syntax::token_kind_t::right_parenthesis)
                {
                    reading->at++;
                    return true;
                }
                if (!more)
                {
                    return _no_signature(reading);
                }
            }
        }

        // ---- a text ----

        constexpr const char *_SECOND_FAILURE = "fails with one error and succeeds with one value: several of either are a struct's or an enum's";

        // A text's tokens, by the script's own lexer.
        struct _lexed_t
        {
            source::registry_t files;
            core::interner_t interner;
            diagnostics::list_t diagnostics;
            syntax::tokens_t tokens;
        };

        static void _destroy(_lexed_t *lexed)
        {
            syntax::destroy(&lexed->tokens);
            diagnostics::destroy(&lexed->diagnostics);
            core::destroy(&lexed->interner);
            source::destroy(&lexed->files);
        }

        // `text` read into tokens; false with the reason when it has none, `what` it then isn't.
        static bool _lex(const allocator_t *allocator, core::string_view_t text, const char *what, _lexed_t *lexed, core::string_builder_t *reason, bool *refused)
        {
            *lexed = {.files = {.allocator = allocator}, .interner = {.allocator = allocator}, .diagnostics = {.allocator = allocator}, .tokens = {.allocator = allocator}};
            if (core::valid_utf8_length(text.data, text.length) != text.length)
            {
                *refused = *refused || !(core::append(reason, core::text("its ")) && core::append(reason, core::text(what)) && core::append(reason, core::text("'s text is not UTF-8")));
                return false;
            }
            uint32_t file = 0;
            source::add_result_t added = source::add_file(&lexed->files, core::text("a host's type"), text, 0, &file);
            bool kept = added != source::add_result_t::refused && syntax::lex(&lexed->files, file, &lexed->interner, &lexed->diagnostics, &lexed->tokens) && diagnostics::finish(&lexed->diagnostics, &lexed->files) && !diagnostics::out_of_memory(&lexed->diagnostics);
            *refused = *refused || !kept;
            if (kept && diagnostics::has_errors(&lexed->diagnostics))
            {
                *refused = *refused || !(core::append_byte(reason, '`') && append_given(reason, text) && core::append(reason, core::text("` is no ")) && core::append(reason, core::text(what)) && core::append(reason, core::text(": ")) &&
                                         append_given(reason, diagnostics::diagnostic(&lexed->diagnostics, 0).message, 4 * SHOWN_MOST));
                return false;
            }
            return kept;
        }

        uint32_t read_type(registry_t *registry, core::string_view_t text, bool in_signature, core::string_builder_t *reason, bool *refused)
        {
            const uint32_t *known = core::find(&registry->type_names, text);
            if (known != nullptr && (in_signature || !in_signatures_alone(registry->types.data[*known].kind)))
            {
                return *known;
            }
            _lexed_t lexed = {};
            uint32_t type = UINT32_MAX;
            if (_lex(registry->allocator, text, "type", &lexed, reason, refused))
            {
                _reading_t reading = {.host = registry, .registry = &lexed.files, .tokens = &lexed.tokens, .text = text, .at = 0, .reason = reason, .refused = refused};
                type = in_signature ? _row_type(&reading) : _type(&reading, 0);
                if (type != UINT32_MAX && _kind(&reading, reading.at) != syntax::token_kind_t::end)
                {
                    const bool fails = _kind(&reading, reading.at) == syntax::token_kind_t::keyword_or;
                    type = fails && !in_signature ? _not_shared(&reading) : _no_type(&reading, text, fails ? _SECOND_FAILURE : "is more than one type");
                }
            }
            _destroy(&lexed);
            return type;
        }

        bool read_signature(registry_t *registry, core::string_view_t text, core::array_t<parameter_t> *parameters, core::array_t<uint32_t> *results, core::string_builder_t *reason, bool *refused)
        {
            _lexed_t lexed = {};
            bool read = _lex(registry->allocator, text, "signature", &lexed, reason, refused);
            if (read)
            {
                _reading_t reading = {.host = registry, .registry = &lexed.files, .tokens = &lexed.tokens, .text = text, .at = 1, .reason = reason, .refused = refused};
                read = _kind(&reading, 0) == syntax::token_kind_t::keyword_function ? _function(&reading, 0, true, parameters, results) : _no_signature(&reading);
                if (read && _kind(&reading, reading.at) != syntax::token_kind_t::end)
                {
                    read = _kind(&reading, reading.at) == syntax::token_kind_t::keyword_or ? (_no_type(&reading, text, _SECOND_FAILURE), false) : _no_signature(&reading);
                }
            }
            _destroy(&lexed);
            return read;
        }
    } // namespace host
} // namespace pyco_script
