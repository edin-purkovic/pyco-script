// host/registry.cpp - what a host registers, checked and kept (registry.h). Each refusal is one line of the host's
// errors: the declaration's name with its module's path, a colon, and what is wrong with it.

#include "registry.h"

#include "../core/atomic.h"
#include "../syntax/syntax.h"

#include <string.h>

namespace pyco_script
{
    namespace host
    {
        // How deep a type's parts nest, which every record under them does too.
        constexpr uint32_t _PARTS_DEPTH_MAXIMUM = bytecode::RECORD_DEPTH_MAXIMUM;
        // A type's bytes stay below 2^31, as every record's do (the verifier's record_size, E9915), and a struct's
        // fields and an enum's cases below the checker's limits for a script's own (E9914, E9919).
        constexpr uint64_t _BYTES_MAXIMUM = (1ull << 31) - 1;
        constexpr uint32_t _MEMBERS_MAXIMUM = 65535;

        // The allocator refused: what is being registered is not taken, and the reason can't be written.
        static bool _no_memory(registry_t *registry)
        {
            registry->out_of_memory = true;
            core::store_relaxed(&registry->refused, 1);
            return false;
        }

        // ---- a refusal's line ---------------------------------------------------------------------------------------

        struct _refusal_t
        {
            registry_t *registry;
            uint32_t first; // where its line begins, which a refused allocation takes back
            bool kept;
        };

        static void _say(_refusal_t *refusal, core::string_view_t text)
        {
            refusal->kept = refusal->kept && core::append(&refusal->registry->errors, text);
        }

        static void _say(_refusal_t *refusal, const char *text)
        {
            _say(refusal, core::text(text));
        }

        static void _say_number(_refusal_t *refusal, uint64_t number)
        {
            refusal->kept = refusal->kept && core::append_unsigned(&refusal->registry->errors, number);
        }

        bool append_given(core::string_builder_t *out, core::string_view_t text, uint32_t most)
        {
            uint32_t shown = text.length;
            if (shown > most)
            {
                shown = most;
                while (shown > 0 && (static_cast<uint8_t>(text.data[shown]) & 0xC0) == 0x80)
                {
                    shown--;
                }
            }
            // Each run up to a control byte, which no character of more bytes than one holds, then that byte.
            bool kept = true;
            uint32_t first = 0;
            for (uint32_t at = 0; at <= shown && kept; at++)
            {
                uint8_t byte = at < shown ? static_cast<uint8_t>(text.data[at]) : uint8_t{0};
                if (at < shown && byte >= 0x20 && byte != 0x7F)
                {
                    continue;
                }
                core::string_view_t run = core::slice(text, first, at);
                uint32_t before = out->bytes.count;
                kept = core::resize(&out->bytes, before + static_cast<uint32_t>(core::spell_utf8(run, nullptr)));
                if (kept)
                {
                    core::spell_utf8(run, out->bytes.data + before);
                }
                if (at < shown)
                {
                    const char *digits = "0123456789ABCDEF";
                    kept = kept && core::append(out, core::text("\\x")) && core::append_byte(out, digits[byte >> 4]) && core::append_byte(out, digits[byte & 0xF]);
                }
                first = at + 1;
            }
            return kept && (shown == text.length || core::append(out, core::text("...")));
        }

        static void _say_given(_refusal_t *refusal, core::string_view_t text)
        {
            refusal->kept = refusal->kept && append_given(&refusal->registry->errors, text);
        }

        // A line begun for `name` of a module, or of none; a null name says what has none.
        static _refusal_t _begin(registry_t *registry, uint32_t module, const char *name, const char *what)
        {
            _refusal_t refusal = {.registry = registry, .first = registry->errors.bytes.count, .kept = true};
            if (module != NO_MODULE)
            {
                _say(&refusal, registry->modules.data[module].path);
            }
            if (name != nullptr)
            {
                _say(&refusal, module != NO_MODULE ? "." : "");
                _say_given(&refusal, core::text(name));
            }
            else
            {
                _say(&refusal, module != NO_MODULE ? ": " : "");
                _say(&refusal, what);
                _say(&refusal, " with no name");
            }
            _say(&refusal, ": ");
            return refusal;
        }

        // The line ended, and the declaration refused by it.
        static bool _end(_refusal_t *refusal)
        {
            registry_t *registry = refusal->registry;
            if (!refusal->kept || !core::append_byte(&registry->errors, '\n'))
            {
                registry->errors.bytes.count = refusal->first;
                return _no_memory(registry);
            }
            core::store_relaxed(&registry->refused, 1);
            return false;
        }

        // ---- names --------------------------------------------------------------------------------------------------

        static bool _is_letter(char byte, bool upper)
        {
            return upper ? byte >= 'A' && byte <= 'Z' : byte >= 'a' && byte <= 'z';
        }

        // Why `name` can't be declared, or null: as 01 and 02 hold a script's own names (E0119, E0201, E0206 to E0208).
        // A member's, a field's or a case's, may be one of the universe's, which is another namespace; and an
        // annotation's, which its `@` marks, a word of the language too (19).
        static const char *_misnamed(core::string_view_t name, bool constant, bool member, bool annotation = false)
        {
            bool identifier = name.length > 0 && !(name.data[0] >= '0' && name.data[0] <= '9') && !(name.length == 1 && name.data[0] == '_');
            bool spelled = true;
            for (uint32_t at = 0; at < name.length; at++)
            {
                char byte = name.data[at];
                bool other = byte == '_' || (byte >= '0' && byte <= '9');
                identifier = identifier && (other || _is_letter(byte, true) || _is_letter(byte, false));
                spelled = spelled && (other || _is_letter(byte, constant));
            }
            // Its first letter, past one `_`: `_4` is no name of either case.
            uint32_t first = name.length > 0 && name.data[0] == '_' ? 1 : 0;
            spelled = spelled && first < name.length && _is_letter(name.data[first], constant);
            uint32_t doubled = 0;
            if (!identifier)
            {
                return "a name is ASCII letters, digits and `_`, and begins with no digit";
            }
            for (uint32_t kind = 0; kind < syntax::token_kind_count() && !annotation; kind++)
            {
                core::string_view_t quoted = syntax::token_spelling(static_cast<syntax::token_kind_t>(kind)); // 'if'
                if ((syntax::token_flags(static_cast<syntax::token_kind_t>(kind)) & syntax::TOKEN_KEYWORD) && core::equal(core::slice(quoted, 1, quoted.length - 1), name))
                {
                    return "a word of the language names nothing";
                }
            }
            if (core::find(name, core::text("__"), &doubled))
            {
                return "`__` is kept for names the compiler makes";
            }
            if (!spelled)
            {
                return constant ? "a constant's name is in upper case, as `MAX_SPEED`" : "its name is in lower case, as `max_speed`";
            }
            static const char *const UNIVERSE[] = {
#define PYCO_SCRIPT_UNIVERSE(name, kind, type, built_in, flags) #name,
#include "../syntax/universe.inc"
#undef PYCO_SCRIPT_UNIVERSE
            };
            for (const char *universal : UNIVERSE)
            {
                if (!member && core::equal(core::text(universal), name))
                {
                    return "every script has a name like it already, of the language's own";
                }
            }
            return nullptr;
        }

        // A text kept with the registry; false when the allocator refuses.
        static bool _keep(registry_t *registry, core::string_view_t text, core::string_view_t *kept)
        {
            char *bytes = text.length == 0 ? nullptr : static_cast<char *>(core::allocate(&registry->texts, text.length, 1));
            if (text.length > 0 && bytes == nullptr)
            {
                return _no_memory(registry);
            }
            if (text.length > 0)
            {
                memcpy(bytes, text.data, text.length);
            }
            *kept = {.data = bytes, .length = text.length};
            return true;
        }

        // `name` of `module` with its path, kept.
        static bool _keep_name(registry_t *registry, uint32_t module, const char *name, core::string_view_t *kept)
        {
            core::string_view_t path = registry->modules.data[module].path;
            uint32_t length = core::text(name).length;
            char *bytes = static_cast<char *>(core::allocate(&registry->texts, size_t{path.length} + 1 + length, 1));
            if (bytes == nullptr)
            {
                return _no_memory(registry);
            }
            memcpy(bytes, path.data, path.length);
            bytes[path.length] = '.';
            memcpy(bytes + path.length + 1, name, length);
            *kept = {.data = bytes, .length = path.length + 1 + length};
            return true;
        }

        // A kept name without its module's path.
        static core::string_view_t _own(const registry_t *registry, uint32_t module, core::string_view_t name)
        {
            return core::slice(name, registry->modules.data[module].path.length + 1, name.length);
        }

        // Whether a declaration `name` may be made in `module`, whose own words for it `what` is; `*kept` is its name
        // with its module's path.
        static bool _declared(registry_t *registry, uint32_t module, const char *name, const char *what, bool constant, core::string_view_t *kept)
        {
            if (core::load_relaxed(&registry->closed) != 0)
            {
                _refusal_t refusal = _begin(registry, module, name, what);
                _say(&refusal, "it was added after a program was compiled with this host");
                return _end(&refusal);
            }
            const char *why = name == nullptr ? "a declaration needs one" : _misnamed(core::text(name), constant, false);
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, module, name, what);
                _say(&refusal, why);
                return _end(&refusal);
            }
            if (!_keep_name(registry, module, name, kept))
            {
                return false;
            }
            if (core::find(&registry->type_names, *kept) != nullptr || core::find(&registry->constant_names, *kept) != nullptr || core::find(&registry->function_names, *kept) != nullptr)
            {
                _refusal_t refusal = _begin(registry, module, name, what);
                _say(&refusal, "it is declared already");
                return _end(&refusal);
            }
            return true;
        }

        // A row a plain form was given, which no compiler looked at (Y11): one that is null is refused as any is.
        static bool _present(registry_t *registry, uint32_t module, const void *row, const char *what)
        {
            if (row == nullptr)
            {
                _refusal_t refusal = _begin(registry, module, nullptr, what);
                _say(&refusal, "its row is null");
                return _end(&refusal);
            }
            return true;
        }

        // ---- types --------------------------------------------------------------------------------------------------

        // A name whose hash is no name's or another's, `known`, refused, since a handle is that hash alone (AQ714).
        static bool _refuse_hash(registry_t *registry, const char *what, core::string_view_t name, core::string_view_t known)
        {
            _refusal_t refusal = {.registry = registry, .first = registry->errors.bytes.count, .kept = true};
            _say(&refusal, what);
            _say(&refusal, " `");
            _say(&refusal, name);
            _say(&refusal, "`: its name has the hash of ");
            _say(&refusal, known.length > 0 ? "`" : "none");
            _say(&refusal, known);
            _say(&refusal, known.length > 0 ? "`, and each is known by it alone: give one of them another name" : ", and it is known by it alone: give it another name");
            return _end(&refusal);
        }

        // A type's row added under its name, which it is known by from then on; UINT32_MAX when the allocator refuses,
        // and for a name whose hash is another's.
        static uint32_t _add_type(registry_t *registry, const type_t &type)
        {
            uint32_t index = registry->types.count;
            uint64_t hash = bytecode::name_hash(type.name);
            const uint32_t *same = core::find(&registry->type_hashes, hash);
            const uint32_t *spelled = core::find(&registry->asked_places, hash); // of a type that is not there yet
            same = same == nullptr && spelled != nullptr ? &registry->asked.data[*spelled].type : same;
            if (hash == 0 || same != nullptr)
            {
                _refuse_hash(registry, "a type", type.name, same != nullptr ? registry->types.data[*same].name : core::string_view_t{});
                return UINT32_MAX;
            }
            bool named = core::push(&registry->types, type) && core::insert(&registry->type_names, type.name, index);
            if (named && core::insert(&registry->type_hashes, hash, index))
            {
                return index;
            }
            if (named)
            {
                core::remove(&registry->type_names, type.name);
            }
            registry->types.count = index;
            _no_memory(registry);
            return UINT32_MAX;
        }

        bool in_signatures_alone(type_kind_t kind)
        {
            return kind == type_kind_t::span || kind == type_kind_t::result || kind == type_kind_t::function;
        }

        // `function(&mutable int, []string) (int, bool)`, a function's type as a script writes it, no parameter named.
        static bool _append_function(core::string_builder_t *out, const registry_t *registry, core::view_t<const parameter_t> parameters, core::view_t<const uint32_t> results)
        {
            static const char *const MODES[] = {"", "&", "&mutable "}; // by the bytecode's numbers
            bool kept = core::append(out, core::text("function("));
            for (uint32_t at = 0; at < parameters.count && kept; at++)
            {
                kept = core::append(out, core::text(at == 0 ? "" : ", ")) && core::append(out, core::text(MODES[static_cast<uint32_t>(parameters.data[at].mode)])) && core::append(out, registry->types.data[parameters.data[at].type].name);
            }
            kept = kept && core::append(out, core::text(results.count == 0 ? ")" : results.count == 1 ? ") " : ") ("));
            for (uint32_t at = 0; at < results.count && kept; at++)
            {
                kept = core::append(out, core::text(at == 0 ? "" : ", ")) && core::append(out, registry->types.data[results.data[at]].name);
            }
            return kept && core::append(out, core::text(results.count > 1 ? ")" : ""));
        }

        uint32_t function_type(registry_t *registry, core::view_t<const parameter_t> parameters, core::view_t<const uint32_t> results, core::string_builder_t *reason, bool *refused)
        {
            // What no script can write is no type of a function's.
            const char *why = nullptr;
            for (uint32_t at = 0; at < parameters.count && why == nullptr; at++)
            {
                const type_kind_t kind = registry->types.data[parameters.data[at].type].kind;
                why = kind == type_kind_t::function ? "a function that a host is given takes none itself, which no host gives"
                      : kind == type_kind_t::result ? "`T or E` is what a function gives back, and nothing it takes"
                      : kind == type_kind_t::span && parameters.data[at].mode == bytecode::parameter_mode_t::value ? "a span is passed by `&` or by `&mutable`"
                                                                                                                   : nullptr;
            }
            for (uint32_t at = 0; at < results.count && why == nullptr; at++)
            {
                const type_kind_t kind = registry->types.data[results.data[at]].kind;
                why = kind == type_kind_t::span || kind == type_kind_t::function ? "a function gives back no span and no function, which outlive no call"
                      : kind == type_kind_t::result && results.count > 1 ? "a function that may fail gives one value, `T or E`"
                                                                         : nullptr;
            }
            if (why != nullptr)
            {
                *refused = *refused || !core::append(reason, core::text(why));
                return UINT32_MAX;
            }
            core::string_builder_t name = {.bytes = {.allocator = registry->allocator}};
            core::string_view_t kept = {};
            uint32_t made = UINT32_MAX;
            bool named = _append_function(&name, registry, parameters, results);
            const uint32_t *known = named ? core::find(&registry->type_names, core::view(&name)) : nullptr;
            if (known != nullptr)
            {
                made = *known;
            }
            else if (named && _keep(registry, core::view(&name), &kept))
            {
                const uint32_t first = registry->given_parameters.count;
                const uint32_t given = registry->given_results.count;
                bool listed = true;
                for (uint32_t at = 0; at < parameters.count && listed; at++)
                {
                    listed = core::push(&registry->given_parameters, {.name = {}, .type = parameters.data[at].type, .mode = parameters.data[at].mode});
                }
                for (uint32_t at = 0; at < results.count && listed; at++)
                {
                    listed = core::push(&registry->given_results, results.data[at]);
                }
                made = !listed ? UINT32_MAX
                               : _add_type(registry, {.kind = type_kind_t::function,
                                                      .name = kept,
                                                      .scalar = {},
                                                      .element = given,
                                                      .value = 0,
                                                      .length = results.count,
                                                      .first = first,
                                                      .count = parameters.count,
                                                      .size = 16,
                                                      .alignment = 8,
                                                      .module = NO_MODULE,
                                                      .depth = 1,
                                                      .hashable = false,
                                                      .of_handles = false});
                registry->given_parameters.count = made == UINT32_MAX ? first : registry->given_parameters.count;
                registry->given_results.count = made == UINT32_MAX ? given : registry->given_results.count;
            }
            core::destroy(&name);
            *refused = *refused || made == UINT32_MAX;
            return made;
        }

        uint32_t made_type(registry_t *registry, type_kind_t kind, uint32_t element, uint32_t value, uint32_t length, core::string_builder_t *reason, bool *refused)
        {
            // Copies, since the row added moves them.
            bool pair = kind == type_kind_t::map || kind == type_kind_t::result;
            const type_t held = registry->types.data[element];
            const type_t second = pair ? registry->types.data[value] : type_t{};
            if (in_signatures_alone(held.kind) || (pair && in_signatures_alone(second.kind)))
            {
                const type_t &alone = in_signatures_alone(held.kind) ? held : second;
                *refused = *refused || !(core::append_byte(reason, '`') && append_given(reason, alone.name) && core::append(reason, core::text("` stands by itself in a function's signature, in no other type")));
                return UINT32_MAX;
            }
            core::string_builder_t name = {.bytes = {.allocator = registry->allocator}};
            bool kept = true;
            bytecode::layout_t layout = {.size = 8, .alignment = 8, .depth = 1}; // an array's word or a map's
            const bytecode::layout_t inside = {.size = held.size, .alignment = held.alignment, .depth = held.depth};
            switch (kind)
            {
            case type_kind_t::optional:
                kept = core::append_byte(&name, '?');
                layout = bytecode::lay_out_optional(inside, nullptr);
                break;
            case type_kind_t::fixed:
                kept = core::append_byte(&name, '[') && core::append_unsigned(&name, length) && core::append_byte(&name, ']');
                layout = bytecode::lay_out_fixed(inside, length);
                break;
            case type_kind_t::array:
                kept = core::append(&name, core::text("[]"));
                break;
            case type_kind_t::map:
                kept = core::append_byte(&name, '[') && core::append(&name, held.name) && core::append(&name, core::text(": ")) && core::append(&name, second.name) && core::append_byte(&name, ']');
                break;
            case type_kind_t::span:
                kept = core::append(&name, core::text("span[")) && core::append(&name, held.name) && core::append_byte(&name, ']');
                layout = {.size = sizeof(bytecode::span_slot_t), .alignment = alignof(bytecode::span_slot_t), .depth = held.depth + 1};
                break;
            case type_kind_t::result:
            {
                // An enum of two cases, each a struct of the one value it carries (20 "Host layouts").
                const bytecode::layout_t payloads[] = {{.size = held.size, .alignment = held.alignment, .depth = held.depth + 1}, {.size = second.size, .alignment = second.alignment, .depth = second.depth + 1}};
                kept = core::append(&name, held.name) && core::append(&name, core::text(" or ")) && core::append(&name, second.name);
                layout = bytecode::lay_out_enumeration({.data = payloads, .count = 2}, nullptr);
                break;
            }
            case type_kind_t::scalar:
            case type_kind_t::string:
            case type_kind_t::vector:
            case type_kind_t::enumeration:
            case type_kind_t::handle:
            case type_kind_t::structure:
            case type_kind_t::function:
                PYCO_SCRIPT_ASSERT(false, "a type made of others");
                break;
            }
            kept = kept && (pair || kind == type_kind_t::span || core::append(&name, held.name));
            uint32_t made = UINT32_MAX;
            const uint32_t *known = kept ? core::find(&registry->type_names, core::view(&name)) : nullptr;
            if (known != nullptr)
            {
                made = *known;
            }
            else if (kept && kind == type_kind_t::map && !held.hashable)
            {
                kept = core::append(reason, core::text("a map's key can't be of type `")) && core::append(reason, held.name) && core::append(reason, core::text("`: only `bool`, integers, `string`, integer vectors, enums, handles and structs of these are"));
            }
            else if (kept && layout.size > _BYTES_MAXIMUM)
            {
                kept = core::append_byte(reason, '`') && append_given(reason, core::view(&name)) && core::append(reason, core::text("` takes 2^31 bytes or more"));
            }
            else if (kept && layout.depth > bytecode::RECORD_DEPTH_MAXIMUM)
            {
                kept = core::append_byte(reason, '`') && append_given(reason, core::view(&name)) && core::append(reason, core::text("` nests past ")) && core::append_unsigned(reason, bytecode::RECORD_DEPTH_MAXIMUM) && core::append(reason, core::text(" deep"));
            }
            else if (kept)
            {
                core::string_view_t own = {};
                type_t row = {.kind = kind,
                              .name = {},
                              .scalar = {},
                              .element = element,
                              .value = value,
                              .length = length,
                              .first = 0,
                              .count = 0,
                              .size = static_cast<uint32_t>(layout.size),
                              .alignment = layout.alignment,
                              .module = NO_MODULE,
                              .depth = layout.depth,
                              .hashable = false,
                              .of_handles = held.of_handles || second.of_handles,
                              .counted = kind == type_kind_t::array || kind == type_kind_t::map || held.counted || second.counted};
                kept = _keep(registry, core::view(&name), &own);
                row.name = own;
                made = kept ? _add_type(registry, row) : UINT32_MAX;
                kept = made != UINT32_MAX;
            }
            core::destroy(&name);
            *refused = *refused || !kept;
            return made;
        }

        // A type a function may make values of, kept by the hash it is asked for by; a second type of that hash beside
        // the first.
        static bool _ask(registry_t *registry, uint64_t hash, uint32_t type, bool made = true)
        {
            const uint32_t *known = core::find(&registry->asked_places, hash);
            if (known != nullptr)
            {
                asked_t &asked = registry->asked.data[*known];
                asked.other = asked.type != type && asked.other == UINT32_MAX ? type : asked.other;
                asked.asked = asked.asked || made;
                return true;
            }
            uint32_t place = registry->asked.count;
            return core::reserve_grown(&registry->asked, uint64_t{place} + 1) && core::insert(&registry->asked_places, hash, place) && core::push(&registry->asked, asked_t{.hash = hash, .type = type, .other = UINT32_MAX, .asked = made});
        }

        // An array's or a map's type and what its row's own language calls it, by which a function that makes one finds
        // it: kept, or UINT32_MAX with the reason where that is another type's name in a script.
        static uint32_t _spelled(registry_t *registry, core::string_view_t spelling, uint32_t type, core::string_builder_t *reason, bool *refused)
        {
            uint64_t hash = bytecode::name_hash(spelling);
            const uint32_t *known = core::find(&registry->type_hashes, hash);
            if (hash == 0 || (known != nullptr && *known != type))
            {
                *refused = *refused || !(core::append_byte(reason, '`') && append_given(reason, spelling) && core::append(reason, core::text("` names another type in a script, by which a function would make that one: give it another `text`, or none")));
                return UINT32_MAX;
            }
            bool kept = _ask(registry, hash, type);
            *refused = *refused || !kept;
            return kept ? type : UINT32_MAX;
        }

        static uint32_t _given_type(registry_t *registry, const shared_type_t &given, uint32_t level, bool in_signature, core::string_builder_t *reason, bool *refused);

        // A function's type by its rows (function_type_t).
        static uint32_t _given_function(registry_t *registry, const function_type_t *given, uint32_t level, core::string_builder_t *reason, bool *refused)
        {
            const char *why = given == nullptr || (given->parameters == nullptr && given->parameter_count > 0) || (given->results == nullptr && given->result_count > 0) ? "a part of its type is null"
                              : level == _PARTS_DEPTH_MAXIMUM                                                                                                             ? "its type nests too deep"
                                                                                                                                                                          : nullptr;
            core::array_t<parameter_t> parameters = {.allocator = registry->allocator};
            core::array_t<uint32_t> results = {.allocator = registry->allocator};
            bool read = why == nullptr;
            for (uint32_t at = 0; read && at < given->parameter_count; at++)
            {
                const parameter_row_t &row = given->parameters[at];
                why = static_cast<uint32_t>(row.mode) < bytecode::PARAMETER_MODE_COUNT ? nullptr : "a parameter of its type is passed in no way a parameter is";
                const uint32_t type = why == nullptr ? _given_type(registry, row.type, level + 1, true, reason, refused) : UINT32_MAX;
                read = type != UINT32_MAX && core::push(&parameters, {.name = {}, .type = type, .mode = static_cast<bytecode::parameter_mode_t>(row.mode)});
                *refused = *refused || (type != UINT32_MAX && !read);
            }
            for (uint32_t at = 0; read && at < given->result_count; at++)
            {
                const uint32_t type = _given_type(registry, given->results[at], level + 1, true, reason, refused);
                read = type != UINT32_MAX && core::push(&results, type);
                *refused = *refused || (type != UINT32_MAX && !read);
            }
            *refused = *refused || (why != nullptr && !core::append(reason, core::text(why)));
            const uint32_t made = read ? function_type(registry, {.data = parameters.data, .count = parameters.count}, {.data = results.data, .count = results.count}, reason, refused) : UINT32_MAX;
            core::destroy(&parameters);
            core::destroy(&results);
            return made;
        }

        // The type a row gives (shared_type_t); UINT32_MAX with the reason. Its text is read as a signature's part
        // where it stands for one, a parameter's or a result's row (`in_signature`), and nowhere inside another type.
        static uint32_t _given_type(registry_t *registry, const shared_type_t &given, uint32_t level, bool in_signature, core::string_builder_t *reason, bool *refused)
        {
            uint32_t form = static_cast<uint32_t>(given.form);
            if (form > static_cast<uint32_t>(shared_form_t::function))
            {
                *refused = *refused || !(core::append(reason, core::text("its type's form is ")) && core::append_unsigned(reason, form) && core::append(reason, core::text(", past the last, ")) && core::append_unsigned(reason, static_cast<uint32_t>(shared_form_t::function)));
                return UINT32_MAX;
            }
            if (given.form == shared_form_t::written)
            {
                if (given.text == nullptr)
                {
                    *refused = *refused || !core::append(reason, core::text("its type has no text"));
                    return UINT32_MAX;
                }
                return read_type(registry, core::text(given.text), in_signature, reason, refused);
            }
            core::string_view_t written = given.text == nullptr ? core::text("its type") : core::text(given.text);
            if (given.form == shared_form_t::declared)
            {
                const uint32_t *known = given.identity == nullptr ? nullptr : core::find(&registry->identities, uint64_t{reinterpret_cast<uintptr_t>(given.identity)});
                if (known != nullptr)
                {
                    return *known;
                }
                // Q5: one spelling at two identities is another library's copy of a type, or another type of that name.
                const uint32_t *spelled = given.text == nullptr ? nullptr : core::find(&registry->spellings, written);
                bool kept = core::append_byte(reason, '`') && append_given(reason, written) && core::append_byte(reason, '`');
                if (spelled != nullptr)
                {
                    kept = kept && core::append(reason, core::text(" here isn't the one declared as `")) && core::append(reason, registry->types.data[*spelled].name) &&
                           core::append(reason, core::text("`: it is another library's copy of that type, or another file's own type of the same name. For the first, declare it and use it in one library, or export the type; for the second, give one of them "
                                                           "another name"));
                }
                else
                {
                    kept = kept && core::append(reason, core::text(" was never declared: add it to a module first"));
                }
                *refused = *refused || !kept;
                return UINT32_MAX;
            }
            if (given.form == shared_form_t::function)
            {
                return _given_function(registry, static_cast<const function_type_t *>(given.identity), level, reason, refused);
            }
            bool pair = given.form == shared_form_t::map || given.form == shared_form_t::result;
            if (given.element == nullptr || (pair && given.value == nullptr))
            {
                *refused = *refused || !core::append(reason, core::text("a part of its type is null"));
                return UINT32_MAX;
            }
            if (level == _PARTS_DEPTH_MAXIMUM)
            {
                *refused = *refused || !(core::append(reason, core::text("its type nests past ")) && core::append_unsigned(reason, _PARTS_DEPTH_MAXIMUM) && core::append(reason, core::text(" deep")));
                return UINT32_MAX;
            }
            uint32_t element = _given_type(registry, *given.element, level + 1, false, reason, refused);
            uint32_t value = pair && element != UINT32_MAX ? _given_type(registry, *given.value, level + 1, false, reason, refused) : 0;
            if (element == UINT32_MAX || value == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            type_kind_t kind = given.form == shared_form_t::optional ? type_kind_t::optional
                               : given.form == shared_form_t::fixed  ? type_kind_t::fixed
                               : given.form == shared_form_t::array  ? type_kind_t::array
                               : given.form == shared_form_t::map    ? type_kind_t::map
                               : given.form == shared_form_t::span   ? type_kind_t::span
                                                                     : type_kind_t::result;
            uint32_t made = made_type(registry, kind, element, value, given.length, reason, refused);
            bool spelled = made != UINT32_MAX && given.text != nullptr && (kind == type_kind_t::array || kind == type_kind_t::map);
            return spelled ? _spelled(registry, core::text(given.text), made, reason, refused) : made;
        }

        // The same of a type that lies in memory, a field's or a constant's: not one a function's signature has alone.
        static uint32_t _shared_type(registry_t *registry, const shared_type_t &given, core::string_builder_t *reason, bool *refused)
        {
            uint32_t type = _given_type(registry, given, 0, false, reason, refused);
            if (type == UINT32_MAX || !in_signatures_alone(registry->types.data[type].kind))
            {
                return type;
            }
            *refused = *refused || !(core::append_byte(reason, '`') && append_given(reason, registry->types.data[type].name) && core::append(reason, core::text("` lies in no memory: a function's signature alone has it")));
            return UINT32_MAX;
        }

        // Whether `module`'s declarations need no other module for `type`, or the need kept.
        static bool _needed(registry_t *registry, uint32_t module, uint32_t type)
        {
            const type_t &row = registry->types.data[type];
            bool kept = true;
            if (row.module != NO_MODULE)
            {
                bool known = row.module == module;
                for (uint32_t index = 0; index < registry->needs.count && !known; index++)
                {
                    known = registry->needs.data[index].module == module && registry->needs.data[index].needed == row.module;
                }
                return known || core::push(&registry->needs, need_t{.module = module, .needed = row.module}) || _no_memory(registry);
            }
            bool pair = row.kind == type_kind_t::map || row.kind == type_kind_t::result;
            bool made = pair || row.kind == type_kind_t::optional || row.kind == type_kind_t::fixed || row.kind == type_kind_t::array || row.kind == type_kind_t::span;
            uint32_t value = pair ? row.value : UINT32_MAX;
            kept = !made || _needed(registry, module, row.element);
            return kept && (value == UINT32_MAX || _needed(registry, module, value));
        }

        // A declared type's identity and spelling, by which its uses find it. A spelling that two types share names the
        // first, for a reason alone.
        static bool _identified(registry_t *registry, uint32_t type, const void *identity, const char *spelling)
        {
            core::string_view_t kept = {};
            bool named = spelling == nullptr || core::find(&registry->spellings, core::text(spelling)) != nullptr || (_keep(registry, core::text(spelling), &kept) && core::insert(&registry->spellings, kept, type));
            named = named && (spelling == nullptr || _ask(registry, bytecode::name_hash(core::text(spelling)), type, false)); // for a host's own struct (03-3)
            return (named && (identity == nullptr || core::insert(&registry->identities, uint64_t{reinterpret_cast<uintptr_t>(identity)}, type))) || _no_memory(registry);
        }

        // Whether `identity` is no other type's yet.
        static bool _identity_free(registry_t *registry, uint32_t module, const char *name, const char *what, const void *identity)
        {
            const uint32_t *known = identity == nullptr ? nullptr : core::find(&registry->identities, uint64_t{reinterpret_cast<uintptr_t>(identity)});
            if (known == nullptr)
            {
                return true;
            }
            _refusal_t refusal = _begin(registry, module, name, what);
            _say(&refusal, "its type is declared as `");
            _say(&refusal, registry->types.data[*known].name);
            _say(&refusal, "` already: give this one a type of its own");
            return _end(&refusal);
        }

        // ---- modules ------------------------------------------------------------------------------------------------

        uint32_t add_module(registry_t *registry, const char *path)
        {
            const char *why = path == nullptr ? "a script imports a module by its path" : nullptr;
            core::string_view_t given = path == nullptr ? core::string_view_t{} : core::text(path);
            uint32_t first = 0;
            for (uint32_t at = 0; at <= given.length && why == nullptr; at++)
            {
                if (at == given.length || given.data[at] == '.')
                {
                    why = _misnamed(core::slice(given, first, at), false, true);
                    first = at + 1;
                }
            }
            why = why != nullptr                                                                               ? why
                  : core::equal(given, core::text("math")) || core::equal(given, core::text("strings"))       ? "it is one of the language's own modules"
                  : core::find(&registry->module_paths, given) != nullptr                                      ? "it is registered already"
                  : core::load_relaxed(&registry->closed) != 0                                                 ? "it was added after a program was compiled with this host"
                                                                                                               : nullptr;
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, NO_MODULE, path, "a module");
                _say(&refusal, why);
                _end(&refusal);
                return UINT32_MAX;
            }
            core::string_view_t kept = {};
            uint32_t module = registry->modules.count;
            if (!_keep(registry, given, &kept) || !core::push(&registry->modules, module_t{.path = kept}))
            {
                _no_memory(registry);
                return UINT32_MAX;
            }
            if (!core::insert(&registry->module_paths, kept, module))
            {
                registry->modules.count = module;
                _no_memory(registry);
                return UINT32_MAX;
            }
            return module;
        }

        // ---- value types --------------------------------------------------------------------------------------------

        static bool _offset_before(const field_t &first, const field_t &second, void *)
        {
            return first.offset < second.offset;
        }

        // The struct's fields read into `fields`, each one's own rules held (the names, the types, the places). An
        // annotation's are its parameters.
        static bool _read_fields(registry_t *registry, uint32_t module, const type_row_t &type, core::array_t<field_t> *fields, bool parameters = false)
        {
            names_t names = {.allocator = registry->allocator};
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool taken = true;
            for (uint32_t index = 0; index < type.field_count && taken; index++)
            {
                const field_row_t &row = type.fields[index];
                core::string_view_t name = row.name == nullptr ? core::string_view_t{} : core::text(row.name);
                const char *why = row.name == nullptr ? "it has no name" : _misnamed(name, false, true);
                why = why == nullptr && core::find(&names, name) != nullptr ? (parameters ? "two parameters have its name" : "two fields have its name") : why;
                bool refused = false;
                core::clear(&reason);
                uint32_t held = why == nullptr ? _shared_type(registry, row.type, &reason, &refused) : UINT32_MAX;
                const type_t laid = held == UINT32_MAX ? type_t{} : registry->types.data[held];
                uint64_t end = uint64_t{row.offset} + laid.size;
                bool sized = held == UINT32_MAX || row.size == 0 || row.size == laid.size;
                bool placed = held == UINT32_MAX || (row.offset % laid.alignment == 0 && end <= type.size && laid.alignment <= type.alignment);
                if (refused)
                {
                    taken = _no_memory(registry);
                    continue;
                }
                if (held == UINT32_MAX || !sized || !placed)
                {
                    _refusal_t refusal = _begin(registry, module, type.name, "a type");
                    _say(&refusal, parameters ? "the parameter `" : "the field `");
                    if (row.name == nullptr)
                    {
                        _say_number(&refusal, index);
                    }
                    _say_given(&refusal, name);
                    _say(&refusal, "`: ");
                    if (held == UINT32_MAX)
                    {
                        _say(&refusal, why != nullptr ? core::text(why) : core::view(&reason));
                    }
                    else if (!sized)
                    {
                        _say(&refusal, "it takes ");
                        _say_number(&refusal, row.size);
                        _say(&refusal, " bytes, and `");
                        _say(&refusal, laid.name);
                        _say(&refusal, "` takes ");
                        _say_number(&refusal, laid.size);
                    }
                    else if (row.offset % laid.alignment != 0)
                    {
                        _say(&refusal, "it stands at ");
                        _say_number(&refusal, row.offset);
                        _say(&refusal, ", and `");
                        _say(&refusal, laid.name);
                        _say(&refusal, "` stands at a multiple of ");
                        _say_number(&refusal, laid.alignment);
                    }
                    else if (end > type.size)
                    {
                        _say(&refusal, "it ends at ");
                        _say_number(&refusal, end);
                        _say(&refusal, parameters ? ", past the struct's " : ", past the type's ");
                        _say_number(&refusal, type.size);
                        _say(&refusal, " bytes");
                    }
                    else
                    {
                        _say(&refusal, "`");
                        _say(&refusal, laid.name);
                        _say(&refusal, "` is aligned to ");
                        _say_number(&refusal, laid.alignment);
                        _say(&refusal, parameters ? ", and the struct to " : ", and the type to ");
                        _say_number(&refusal, type.alignment);
                    }
                    taken = _end(&refusal);
                    continue;
                }
                core::string_view_t kept = {};
                taken = _keep(registry, name, &kept) && _needed(registry, module, held) && ((core::insert(&names, kept, index) && core::push(fields, field_t{.name = kept, .type = held, .offset = row.offset})) || _no_memory(registry));
            }
            core::destroy(&names);
            core::destroy(&reason);
            return taken;
        }

        static bool _add_structure(registry_t *registry, uint32_t module, const type_row_t &type, core::string_view_t name, const annotation_row_t *annotation, uint32_t *made);
        static bool _read_parameters(registry_t *registry, const annotation_row_t &row, const type_row_t &structure, core::view_t<const field_t> fields);

        bool add_type(registry_t *registry, uint32_t module, const type_row_t *type)
        {
            core::string_view_t name = {};
            uint32_t made = UINT32_MAX;
            if (module == UINT32_MAX || !_present(registry, module, type, "a type") || !_declared(registry, module, type->name, "a type", false, &name) || !_identity_free(registry, module, type->name, "a type", type->identity))
            {
                return false;
            }
            return _add_structure(registry, module, *type, name, nullptr, &made);
        }

        // A struct of the host's kept under `name`, its fields by their offsets: a value type, or what an annotation's
        // arguments lie in.
        static bool _add_structure(registry_t *registry, uint32_t module, const type_row_t &type, core::string_view_t name, const annotation_row_t *annotation, uint32_t *made_type)
        {
            const char *const what = annotation != nullptr ? "an annotation" : "a type";
            bool power = type.alignment != 0 && (type.alignment & (type.alignment - 1)) == 0;
            const char *why = !power                                                  ? "its alignment is no power of two"
                              : type.alignment > bytecode::PLACE_ALIGNMENT           ? "it is aligned past 16"
                              : type.size == 0                                       ? "its size is 0"
                              : type.size > _BYTES_MAXIMUM                           ? "it takes 2^31 bytes or more"
                              : type.size % type.alignment != 0                     ? "its size is no multiple of its alignment"
                              : type.fields == nullptr && type.field_count > 0      ? (annotation != nullptr ? "its parameters are null" : "its fields are null")
                              : type.field_count > _MEMBERS_MAXIMUM                  ? (annotation != nullptr ? "it has more than 65535 parameters" : "it has more than 65535 fields")
                                                                                      : nullptr;
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, module, type.name, what);
                _say(&refusal, why);
                return _end(&refusal);
            }
            core::array_t<field_t> fields = {.allocator = registry->allocator};
            bool taken = _read_fields(registry, module, type, &fields, annotation != nullptr);
            // By their offsets, whatever order the host lists them in (H11).
            taken = taken && (core::stable_sort<field_t>({.data = fields.data, .count = fields.count}, _offset_before, nullptr, registry->allocator) || _no_memory(registry));
            type_t row = {.kind = type_kind_t::structure,
                          .name = name,
                          .scalar = {},
                          .element = 0,
                          .value = 0,
                          .length = 0,
                          .first = registry->fields.count,
                          .count = fields.count,
                          .size = type.size,
                          .alignment = type.alignment,
                          .module = module,
                          .depth = 0,
                          .hashable = true,
                          .of_handles = false};
            for (uint32_t index = 0; index < fields.count && taken; index++)
            {
                const type_t &held = registry->types.data[fields.data[index].type];
                if (index > 0 && fields.data[index - 1].offset + registry->types.data[fields.data[index - 1].type].size > fields.data[index].offset)
                {
                    _refusal_t refusal = _begin(registry, module, type.name, what);
                    _say(&refusal, annotation != nullptr ? "the parameters `" : "the fields `");
                    _say(&refusal, fields.data[index - 1].name);
                    _say(&refusal, "` and `");
                    _say(&refusal, fields.data[index].name);
                    _say(&refusal, "` both hold byte ");
                    _say_number(&refusal, fields.data[index].offset);
                    taken = _end(&refusal);
                }
                row.depth = held.depth > row.depth ? held.depth : row.depth;
                row.hashable = row.hashable && held.hashable;
                row.of_handles = row.of_handles || held.of_handles;
                row.counted = row.counted || held.counted;
            }
            row.depth++;
            if (taken && row.depth > bytecode::RECORD_DEPTH_MAXIMUM)
            {
                _refusal_t refusal = _begin(registry, module, type.name, what);
                _say(&refusal, "it nests past ");
                _say_number(&refusal, bytecode::RECORD_DEPTH_MAXIMUM);
                _say(&refusal, " deep");
                taken = _end(&refusal);
            }
            taken = taken && (annotation == nullptr || _read_parameters(registry, *annotation, type, {.data = fields.data, .count = fields.count}));
            taken = taken && (core::reserve_grown(&registry->fields, uint64_t{registry->fields.count} + fields.count) || _no_memory(registry));
            uint32_t made = taken ? _add_type(registry, row) : UINT32_MAX;
            for (uint32_t index = 0; index < fields.count && made != UINT32_MAX; index++)
            {
                taken = core::push(&registry->fields, fields.data[index]) && taken; // the room is there
            }
            core::destroy(&fields);
            *made_type = made;
            return made != UINT32_MAX && _identified(registry, made, type.identity, type.spelling) && taken;
        }

        // ---- enums and handles --------------------------------------------------------------------------------------

        // The enum's cases read into `cases`.
        static bool _read_cases(registry_t *registry, uint32_t module, const enum_row_t &enumeration, bytecode::type_t integer, core::array_t<case_t> *cases)
        {
            names_t names = {.allocator = registry->allocator};
            core::hash_map_t<uint64_t, uint32_t> values = {.allocator = registry->allocator};
            bool taken = true;
            for (uint32_t index = 0; index < enumeration.case_count && taken; index++)
            {
                const case_row_t &row = enumeration.cases[index];
                core::string_view_t name = row.name == nullptr ? core::string_view_t{} : core::text(row.name);
                const char *why = row.name == nullptr ? "it has no name" : _misnamed(name, false, true);
                const uint32_t *same = why == nullptr ? core::find(&values, row.value) : nullptr;
                why = why != nullptr ? why : core::find(&names, name) != nullptr ? "two cases have its name" : !bytecode::is_canonical(integer, row.value) ? "its value is past what the enum's integer holds" : nullptr;
                if (why != nullptr || same != nullptr)
                {
                    _refusal_t refusal = _begin(registry, module, enumeration.name, "an enum");
                    _say(&refusal, "the case `");
                    if (row.name == nullptr)
                    {
                        _say_number(&refusal, index);
                    }
                    _say_given(&refusal, name);
                    _say(&refusal, "`: ");
                    if (why != nullptr)
                    {
                        _say(&refusal, why);
                    }
                    else
                    {
                        _say(&refusal, "its value is `");
                        _say(&refusal, cases->data[*same].name);
                        _say(&refusal, "`'s too");
                    }
                    taken = _end(&refusal);
                    continue;
                }
                core::string_view_t kept = {};
                taken = _keep(registry, name, &kept) && ((core::insert(&names, kept, index) && core::insert(&values, row.value, index) && core::push(cases, case_t{.name = kept, .value = row.value})) || _no_memory(registry));
            }
            core::destroy(&names);
            core::destroy(&values);
            return taken;
        }

        bool add_enum(registry_t *registry, uint32_t module, const enum_row_t *enumeration)
        {
            core::string_view_t name = {};
            if (module == UINT32_MAX || !_present(registry, module, enumeration, "an enum") || !_declared(registry, module, enumeration->name, "an enum", false, &name) || !_identity_free(registry, module, enumeration->name, "an enum", enumeration->identity))
            {
                return false;
            }
            uint32_t given = static_cast<uint32_t>(enumeration->integer);
            bool integral = given >= static_cast<uint32_t>(value_type_t::int8) && given <= static_cast<uint32_t>(value_type_t::uint64);
            const char *why = !integral                                                       ? "its integer is one of int8 to uint64"
                              : enumeration->case_count == 0                                  ? "it has no case"
                              : enumeration->cases == nullptr                                 ? "its cases are null"
                              : enumeration->case_count > _MEMBERS_MAXIMUM                    ? "it has more than 65535 cases"
                                                                                              : nullptr;
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, module, enumeration->name, "an enum");
                _say(&refusal, why);
                return _end(&refusal);
            }
            bytecode::type_t integer = static_cast<bytecode::type_t>(given - 1); // the header's types are the bytecode's, one on
            core::array_t<case_t> cases = {.allocator = registry->allocator};
            bool taken = _read_cases(registry, module, *enumeration, integer, &cases) && (core::reserve_grown(&registry->cases, uint64_t{registry->cases.count} + cases.count) || _no_memory(registry));
            const bytecode::layout_t layout = bytecode::scalar_layout(integer);
            uint32_t made = !taken ? UINT32_MAX
                                   : _add_type(registry, {.kind = type_kind_t::enumeration,
                                                          .name = name,
                                                          .scalar = integer,
                                                          .element = 0,
                                                          .value = 0,
                                                          .length = 0,
                                                          .first = registry->cases.count,
                                                          .count = cases.count,
                                                          .size = static_cast<uint32_t>(layout.size),
                                                          .alignment = layout.alignment,
                                                          .module = module,
                                                          .depth = 0,
                                                          .hashable = true,
                                                          .of_handles = false});
            for (uint32_t index = 0; index < cases.count && made != UINT32_MAX; index++)
            {
                taken = core::push(&registry->cases, cases.data[index]) && taken; // the room is there
            }
            core::destroy(&cases);
            return made != UINT32_MAX && _identified(registry, made, enumeration->identity, enumeration->spelling) && taken;
        }

        bool add_handle(registry_t *registry, uint32_t module, const handle_row_t *handle)
        {
            core::string_view_t name = {};
            if (module == UINT32_MAX || !_present(registry, module, handle, "a handle") || !_declared(registry, module, handle->name, "a handle", false, &name) || !_identity_free(registry, module, handle->name, "a handle", handle->identity))
            {
                return false;
            }
            uint32_t made = _add_type(registry, {.kind = type_kind_t::handle,
                                                 .name = name,
                                                 .scalar = bytecode::type_t::uint64,
                                                 .element = 0,
                                                 .value = 0,
                                                 .length = 0,
                                                 .first = 0,
                                                 .count = 0,
                                                 .size = 8,
                                                 .alignment = 8,
                                                 .module = module,
                                                 .depth = 0,
                                                 .hashable = true,
                                                 .of_handles = true});
            return made != UINT32_MAX && _identified(registry, made, handle->identity, handle->spelling);
        }

        // ---- constants ----------------------------------------------------------------------------------------------

        // A scalar of the host's as the model holds it: a NaN its type's one (03 tells no two apart, so a program's
        // bytes don't either).
        static uint64_t _canonical(uint64_t bits, bytecode::type_t type)
        {
            bool narrow = type == bytecode::type_t::float32 && (bits & 0x7FFFFFFFull) > 0x7F800000ull;
            bool wide = type == bytecode::type_t::float64 && (bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
            return narrow ? 0x7FC00000ull : wide ? 0x7FF8000000000000ull : bits;
        }

        // The value of `type` at `from` copied to `to`, whose bytes are zero: its named parts alone, each one a value
        // the type has. The reason of one it hasn't is `*why`, and the type it is of `*in`.
        static bool _copy_value(const registry_t *registry, uint32_t type, const uint8_t *from, uint8_t *to, const char **why, uint32_t *in)
        {
            const type_t &row = registry->types.data[type];
            *in = type;
            switch (row.kind)
            {
            case type_kind_t::scalar:
            case type_kind_t::enumeration:
            {
                uint64_t bits = scalar_in(from, row.scalar);
                bool known = row.kind == type_kind_t::scalar;
                for (uint32_t index = 0; index < row.count && !known; index++)
                {
                    known = registry->cases.data[row.first + index].value == bits;
                }
                if (!known || (row.scalar == bytecode::type_t::boolean && bits > 1))
                {
                    *why = known ? "holds a `bool` that is neither 0 nor 1" : "holds a value no case has";
                    return false;
                }
                bits = _canonical(bits, row.scalar);
                memcpy(to, &bits, row.size); // little-endian on every target (D18), so the low bytes first
                return true;
            }
            case type_kind_t::vector:
                for (uint32_t at = 0; at < row.size; at += 4)
                {
                    uint64_t bits = _canonical(scalar_in(from + at, row.scalar), row.scalar);
                    memcpy(to + at, &bits, 4);
                }
                return true;
            case type_kind_t::string:
            case type_kind_t::array:
            case type_kind_t::map:
            {
                uint64_t word = 0;
                memcpy(&word, from, sizeof(word));
                *why = "holds a block that a run made, and a constant's string, array or map inside a struct is empty";
                return word == 0;
            }
            case type_kind_t::handle:
                *why = "holds a handle, which names something only while the host has it";
                return false;
            case type_kind_t::optional:
            {
                const type_t &held = registry->types.data[row.element];
                uint64_t presence = 0;
                bytecode::lay_out_optional({.size = held.size, .alignment = held.alignment, .depth = held.depth}, &presence);
                if (from[presence] > 1)
                {
                    *why = "holds an optional whose `present` is neither 0 nor 1";
                    return false;
                }
                to[presence] = from[presence];
                return from[presence] == 0 || _copy_value(registry, row.element, from, to, why, in);
            }
            case type_kind_t::fixed:
            {
                uint64_t stride = registry->types.data[row.element].size;
                for (uint32_t index = 0; index < row.length; index++)
                {
                    if (!_copy_value(registry, row.element, from + index * stride, to + index * stride, why, in))
                    {
                        return false;
                    }
                }
                return true;
            }
            case type_kind_t::span:
            case type_kind_t::result:
            case type_kind_t::function:
                break; // in no memory (`_shared_type`)
            case type_kind_t::structure:
                for (uint32_t index = 0; index < row.count; index++)
                {
                    const field_t &field = registry->fields.data[row.first + index];
                    if (!_copy_value(registry, field.type, from + field.offset, to + field.offset, why, in))
                    {
                        return false;
                    }
                }
                return true;
            }
            return false;
        }

        // The value a row gives of a type written so, kept in `made` with its type; false with what is wrong of it in
        // `reason`, or with `*refused` when the allocator refuses.
        static bool _read_value(registry_t *registry, const shared_type_t &written, const void *given, uint64_t size, constant_t *made, core::string_builder_t *reason, bool *refused)
        {
            uint32_t type = _shared_type(registry, written, reason, refused);
            if (type == UINT32_MAX)
            {
                return false;
            }
            const type_t row = registry->types.data[type];
            const uint8_t *value = static_cast<const uint8_t *>(given);
            bool text = row.kind == type_kind_t::string;
            made->type = type;
            if (!text && size != row.size)
            {
                *refused = !(core::append(reason, core::text("its value takes ")) && core::append_unsigned(reason, size) && core::append(reason, core::text(" bytes, and `")) && core::append(reason, row.name) &&
                             core::append(reason, core::text("` takes ")) && core::append_unsigned(reason, row.size));
                return false;
            }
            bool utf8 = !text || value == nullptr || size > bytecode::STRING_BYTES_MAXIMUM || core::valid_utf8_length(static_cast<const char *>(given), static_cast<uint32_t>(size)) == size;
            const char *why = row.of_handles                                          ? "no constant holds a handle, which names something only while the host has it"
                              : value == nullptr && size > 0                          ? "it has no value"
                              : text && size > bytecode::STRING_BYTES_MAXIMUM         ? "it takes 2^31 bytes or more"
                              : !utf8                                                 ? "its text is not UTF-8: "
                                                                                      : nullptr;
            uint32_t in = type;
            uint8_t *bytes = nullptr;
            if (why == nullptr && !text)
            {
                bytes = static_cast<uint8_t *>(core::allocate(&registry->texts, row.size, bytecode::PLACE_ALIGNMENT));
                *refused = bytes == nullptr;
                if (*refused)
                {
                    return false;
                }
                memset(bytes, 0, row.size);
                const char *wrong = nullptr;
                why = _copy_value(registry, type, value, bytes, &wrong, &in) ? nullptr : wrong;
            }
            if (why != nullptr)
            {
                bool kept = core::append(reason, core::text(bytes != nullptr ? "it " : "")) && core::append(reason, core::text(why));
                if (bytes != nullptr && registry->types.data[in].kind == type_kind_t::enumeration)
                {
                    kept = kept && core::append(reason, core::text(" in `")) && core::append(reason, registry->types.data[in].name) && core::append_byte(reason, '`');
                }
                if (!utf8)
                {
                    kept = kept && core::append_byte(reason, '`') && append_given(reason, {.data = static_cast<const char *>(given), .length = static_cast<uint32_t>(size)}) && core::append_byte(reason, '`');
                }
                *refused = !kept;
                return false;
            }
            if (text)
            {
                return _keep(registry, {.data = static_cast<const char *>(given), .length = static_cast<uint32_t>(size)}, &made->text);
            }
            bool scalar = row.kind == type_kind_t::scalar || row.kind == type_kind_t::enumeration;
            made->bits = scalar ? scalar_in(bytes, row.scalar) : 0;
            made->bytes = scalar ? core::view_t<const uint8_t>{} : core::view_t<const uint8_t>{.data = bytes, .count = row.size};
            return true;
        }

        bool add_constant(registry_t *registry, uint32_t module, const constant_row_t *constant)
        {
            core::string_view_t name = {};
            if (module == UINT32_MAX || !_present(registry, module, constant, "a constant") || !_declared(registry, module, constant->name, "a constant", true, &name))
            {
                return false;
            }
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool refused = false;
            constant_t made = {.name = name, .type = 0, .bits = 0, .text = {}, .bytes = {}, .module = module};
            bool taken = _read_value(registry, constant->type, constant->value, constant->size, &made, &reason, &refused);
            if (refused)
            {
                _no_memory(registry);
            }
            else if (!taken && reason.bytes.count > 0) // none where a text could not be kept, which `_no_memory` said
            {
                _refusal_t refusal = _begin(registry, module, constant->name, "a constant");
                _say(&refusal, core::view(&reason));
                _end(&refusal);
            }
            core::destroy(&reason);
            uint32_t index = registry->constants.count;
            return taken && _needed(registry, module, made.type) &&
                   ((core::reserve_grown(&registry->constants, uint64_t{index} + 1) && core::insert(&registry->constant_names, name, index) && core::push(&registry->constants, made)) || _no_memory(registry));
        }

        // ---- functions, methods, properties and traps ---------------------------------------------------------------

        // A line begun for a member of a type, `scene.node.child: `.
        static _refusal_t _begin_member(registry_t *registry, uint32_t type, core::string_view_t name)
        {
            _refusal_t refusal = {.registry = registry, .first = registry->errors.bytes.count, .kept = true};
            _say(&refusal, registry->types.data[type].name);
            _say(&refusal, ".");
            _say_given(&refusal, name);
            _say(&refusal, ": ");
            return refusal;
        }

        // What a line is begun for: a module's own function, trap or property by its name there, until the type a
        // member is of is known.
        struct _declaring_t
        {
            uint32_t module;
            uint32_t type; // or NO_TYPE
            const char *name;
            const char *what;
        };

        static _refusal_t _begin(registry_t *registry, const _declaring_t &declaring)
        {
            return declaring.type != NO_TYPE ? _begin_member(registry, declaring.type, core::text(declaring.name)) : _begin(registry, declaring.module, declaring.name, declaring.what);
        }

        static bool _refuse(registry_t *registry, const _declaring_t &declaring, const char *why)
        {
            _refusal_t refusal = _begin(registry, declaring);
            _say(&refusal, why);
            return _end(&refusal);
        }

        // A refusal at one parameter, by its name or its place, `the parameter `near`: `.
        static _refusal_t _begin_parameter(registry_t *registry, const _declaring_t &declaring, const parameter_t &parameter, uint32_t index)
        {
            _refusal_t refusal = _begin(registry, declaring);
            _say(&refusal, "the parameter `");
            if (parameter.name.length == 0)
            {
                _say_number(&refusal, index);
            }
            _say(&refusal, parameter.name);
            _say(&refusal, "`: ");
            return refusal;
        }

        static bool _index_before(const uint32_t &first, const uint32_t &second, void *)
        {
            return first < second;
        }

        // A function's row held to what 20 lets one be, and kept in `made`, its parameters, its results and its traps
        // each at the end of the registry's lists. What is refused leaves the lists as they were. An event's row says
        // no effect, and is kept as one.
        static bool _read_function(registry_t *registry, const _declaring_t &declaring, const function_row_t &row, function_t *made, bool event = false)
        {
            uint32_t effect = static_cast<uint32_t>(row.effect);
            const char *why = row.called == nullptr                                                                                          ? "it has no function to call"
                              : effect > static_cast<uint32_t>(effect_t::may_call_script)                                                    ? "its effect is past the last, `may_call_script`"
                              : row.signature != nullptr && (row.parameter_count > 0 || row.result_count > 0)                                ? "its signature is given both as text and by its parts"
                              : (row.parameters == nullptr && row.parameter_count > 0) || (row.results == nullptr && row.result_count > 0) ? "its signature's rows are null"
                              : row.traps == nullptr && row.trap_count > 0                                                                   ? "its traps are null"
                                                                                                                                             : nullptr;
            if (why != nullptr)
            {
                return _refuse(registry, declaring, why);
            }
            *made = {.name = {},
                     .module = declaring.module,
                     .type = declaring.type,
                     .first_parameter = registry->parameters.count,
                     .parameter_count = 0,
                     .first_result = registry->results.count,
                     .result_count = 0,
                     .effect = event ? bytecode::host_effect_t::event : static_cast<bytecode::host_effect_t>(effect), // the header's are the bytecode's by their numbers
                     .first_trap = registry->raised.count,
                     .trap_count = 0,
                     .of_property = false,
                     .called = row.called,
                     .function_data = row.function_data};
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool refused = false;
            bool read = row.signature == nullptr || read_signature(registry, core::text(row.signature), &registry->parameters, &registry->results, &reason, &refused);
            for (uint32_t index = 0; index < row.parameter_count && read; index++)
            {
                const parameter_row_t &given = row.parameters[index];
                parameter_t parameter = {.name = {}, .type = _given_type(registry, given.type, 0, true, &reason, &refused), .mode = static_cast<bytecode::parameter_mode_t>(given.mode)};
                bool moded = static_cast<uint32_t>(given.mode) < bytecode::PARAMETER_MODE_COUNT;
                refused = refused || (moded && parameter.type != UINT32_MAX && given.name != nullptr && !_keep(registry, core::text(given.name), &parameter.name));
                refused = refused || (!moded && !core::append(&reason, core::text("it is passed in no way a parameter is")));
                if (refused || !moded || parameter.type == UINT32_MAX)
                {
                    read = false;
                    if (!refused)
                    {
                        parameter.name = given.name == nullptr ? core::string_view_t{} : core::text(given.name);
                        _refusal_t refusal = _begin_parameter(registry, declaring, parameter, index);
                        _say(&refusal, core::view(&reason));
                        _end(&refusal);
                        core::clear(&reason);
                    }
                    continue;
                }
                read = core::push(&registry->parameters, parameter);
                refused = !read;
            }
            for (uint32_t index = 0; index < row.result_count && read; index++)
            {
                uint32_t type = _given_type(registry, row.results[index], 0, true, &reason, &refused);
                read = type != UINT32_MAX && core::push(&registry->results, type);
                refused = refused || (type != UINT32_MAX && !read);
            }
            if (refused)
            {
                _no_memory(registry);
            }
            else if (!read && reason.bytes.count > 0)
            {
                _refusal_t refusal = _begin(registry, declaring);
                _say(&refusal, core::view(&reason));
                _end(&refusal);
            }
            core::destroy(&reason);
            made->parameter_count = registry->parameters.count - made->first_parameter;
            made->result_count = registry->results.count - made->first_result;
            uint32_t values = made->parameter_count;
            for (uint32_t index = 0; index < made->parameter_count && read; index++)
            {
                const parameter_t &parameter = registry->parameters.data[made->first_parameter + index];
                const type_t &type = registry->types.data[parameter.type];
                bool writes = parameter.mode == bytecode::parameter_mode_t::mutable_reference;
                bool quiet = made->effect == bytecode::host_effect_t::pure || made->effect == bytecode::host_effect_t::reads;
                bool in_place = row.signature == nullptr && row.parameters[index].in_place;
                const char *misnamed = parameter.name.length == 0 ? nullptr : _misnamed(parameter.name, false, true);
                for (uint32_t before = 0; before < index && misnamed == nullptr; before++)
                {
                    misnamed = parameter.name.length > 0 && core::equal(registry->parameters.data[made->first_parameter + before].name, parameter.name) ? "two parameters have its name" : nullptr;
                }
                bool alone = parameter.mode == bytecode::parameter_mode_t::value && type.kind != type_kind_t::span && type.kind != type_kind_t::function;
                const char *wrong = misnamed != nullptr                                                                                ? misnamed
                                    : event && !alone                                                                                  ? "an event takes each of its parameters by value, and none that is a span or a function"
                                    : type.kind == type_kind_t::result                                                                 ? "`T or E` is what a function gives back, and nothing it takes"
                                    : type.kind == type_kind_t::span && parameter.mode == bytecode::parameter_mode_t::value            ? "a span is passed by `&` or by `&mutable`"
                                    : type.kind == type_kind_t::function && parameter.mode != bytecode::parameter_mode_t::value        ? "a function is passed by value"
                                    : type.kind == type_kind_t::function && made->effect != bytecode::host_effect_t::may_call_script   ? "a host's function given a script's may call it: declare it `may_call_script`"
                                    : in_place && type.counted                                                                         ? "it holds a string, an array or a map, which no function writes where it stands: offer the function by a row that takes the call, and write what it is lent by `write_element` or `write_bytes`"
                                    : writes && quiet                                                                                  ? "the function writes it, and one declared `pure` or `reads` writes nothing"
                                                                                                                                       : nullptr;
                values += writes && (type.kind == type_kind_t::scalar || type.kind == type_kind_t::enumeration || type.kind == type_kind_t::handle) ? 1 : 0;
                if (wrong != nullptr)
                {
                    _refusal_t refusal = _begin_parameter(registry, declaring, parameter, index);
                    _say(&refusal, wrong);
                    read = _end(&refusal);
                }
            }
            if (read && event && made->result_count > 0)
            {
                read = _refuse(registry, declaring, "it gives something back, and nothing is there to take it");
            }
            for (uint32_t index = 0; index < made->result_count && read; index++)
            {
                type_kind_t kind = registry->types.data[registry->results.data[made->first_result + index]].kind;
                bool stays = kind == type_kind_t::span || kind == type_kind_t::function;
                read = !stays && (kind != type_kind_t::result || made->result_count == 1);
                if (!read)
                {
                    _refuse(registry, declaring, stays ? "it gives back a span or a function, which outlives no call" : "a function that may fail gives one value, `T or E`");
                }
            }
            if (read && values + made->result_count > bytecode::RESULTS_MAXIMUM)
            {
                read = _refuse(registry, declaring, "it takes and gives back more than 255 values");
            }
            for (uint32_t index = 0; index < row.trap_count && read; index++)
            {
                const uint32_t *trap = core::find(&registry->trap_hashes, row.traps[index]._name);
                read = trap != nullptr ? core::push(&registry->raised, *trap) || _no_memory(registry) : _refuse(registry, declaring, "it names a trap this host doesn't declare");
            }
            made->trap_count = registry->raised.count - made->first_trap;
            core::view_t<uint32_t> raised = {.data = registry->raised.data + made->first_trap, .count = made->trap_count};
            read = read && (core::stable_sort<uint32_t>(raised, _index_before, nullptr, registry->allocator) || _no_memory(registry));
            for (uint32_t index = 1; index < raised.count && read; index++)
            {
                if (raised.data[index - 1] == raised.data[index])
                {
                    _refusal_t refusal = _begin(registry, declaring);
                    _say(&refusal, "it names the trap `");
                    _say(&refusal, registry->traps.data[raised.data[index]].name);
                    _say(&refusal, "` twice");
                    read = _end(&refusal);
                }
            }
            for (uint32_t index = 0; index < made->parameter_count && read; index++)
            {
                read = _needed(registry, declaring.module, registry->parameters.data[made->first_parameter + index].type);
            }
            for (uint32_t index = 0; index < made->result_count && read; index++)
            {
                read = _needed(registry, declaring.module, registry->results.data[made->first_result + index]);
            }
            if (!read)
            {
                registry->parameters.count = made->first_parameter;
                registry->results.count = made->first_result;
                registry->raised.count = made->first_trap;
            }
            return read;
        }

        // The function kept under `key` in `names`. False when the allocator refuses.
        static bool _add_function(registry_t *registry, names_t *names, core::string_view_t key, const function_t &made)
        {
            uint32_t index = registry->functions.count;
            return (core::reserve_grown(&registry->functions, uint64_t{index} + 1) && core::insert(names, key, index) && core::push(&registry->functions, made)) || _no_memory(registry);
        }

        bool add_function(registry_t *registry, uint32_t module, const function_row_t *function)
        {
            core::string_view_t name = {};
            function_t made = {};
            if (module == UINT32_MAX || !_present(registry, module, function, "a function") || !_declared(registry, module, function->name, "a function", false, &name) ||
                !_read_function(registry, {.module = module, .type = NO_TYPE, .name = function->name, .what = "a function"}, *function, &made))
            {
                return false;
            }
            made.name = _own(registry, module, name);
            return _add_function(registry, &registry->function_names, name, made);
        }

        // What the event of a host that doesn't listen calls.
        static void _unheard(host_call_t *, void *)
        {
        }

        bool add_event(registry_t *registry, uint32_t module, const event_row_t *event)
        {
            core::string_view_t name = {};
            function_t made = {};
            if (module == UINT32_MAX || !_present(registry, module, event, "an event") || !_declared(registry, module, event->name, "an event", false, &name))
            {
                return false;
            }
            const function_row_t row = {.name = event->name,
                                        .signature = event->signature,
                                        .parameters = event->parameters,
                                        .parameter_count = event->parameter_count,
                                        .results = nullptr,
                                        .result_count = 0,
                                        .called = event->received != nullptr ? event->received : _unheard,
                                        .function_data = event->function_data,
                                        .effect = effect_t::writes,
                                        .traps = nullptr,
                                        .trap_count = 0};
            if (!_read_function(registry, {.module = module, .type = NO_TYPE, .name = event->name, .what = "an event"}, row, &made, true))
            {
                return false;
            }
            made.name = _own(registry, module, name);
            return _add_function(registry, &registry->function_names, name, made);
        }

        // ---- annotations (19) ---------------------------------------------------------------------------------------

        static_assert(ON_FUNCTION == TARGET_FUNCTION && ON_METHOD == TARGET_METHOD && ON_CONSTANT == TARGET_CONSTANT && ON_STRUCT == TARGET_STRUCT && ON_ENUM == TARGET_ENUM && ON_CASE == TARGET_CASE &&
                          ON_INTERFACE == TARGET_INTERFACE && ON_MEMBER == TARGET_MEMBER && ON_TYPE == TARGET_TYPE && ON_FIELD == TARGET_FIELD && ON_PARAMETER == TARGET_PARAMETER,
                      "the header's targets are these by their numbers");

        // Whether a constant of a type is a parameter's: any but one that holds a map (19) or a handle (01).
        static bool _holds_map(const registry_t *registry, uint32_t type)
        {
            const type_t &row = registry->types.data[type];
            bool made = row.kind == type_kind_t::optional || row.kind == type_kind_t::fixed || row.kind == type_kind_t::array;
            bool held = row.kind == type_kind_t::map || (made && _holds_map(registry, row.element));
            for (uint32_t index = 0; index < row.count && row.kind == type_kind_t::structure && !held; index++)
            {
                held = _holds_map(registry, registry->fields.data[row.first + index].type);
            }
            return held;
        }

        // An annotation's parameters in the row's order, each its place among its struct's `fields` and its default,
        // read before the struct is a type, so one that is refused leaves none. False when one is.
        static bool _read_parameters(registry_t *registry, const annotation_row_t &row, const type_row_t &structure, core::view_t<const field_t> fields)
        {
            bool taken = true;
            for (uint32_t index = 0; index < row.parameter_count && taken; index++)
            {
                const annotation_parameter_row_t &given = row.parameters[index];
                annotation_parameter_t parameter = {.field = 0, .left_out = NO_DEFAULT};
                while (fields.data[parameter.field].offset != given.offset)
                {
                    parameter.field++; // no two stand at one byte
                }
                const uint32_t held = fields.data[parameter.field].type;
                const type_t &of = registry->types.data[held];
                core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
                bool refused = false;
                constant_t left_out = {.name = {}, .type = held, .bits = 0, .text = {}, .bytes = {}, .module = NO_MODULE};
                const char *why = of.of_handles              ? "no constant holds a handle, which names something only while the host has it"
                                  : _holds_map(registry, held) ? "no annotation takes a map"
                                                               : nullptr;
                bool right = why == nullptr && (given.left_out == nullptr || _read_value(registry, structure.fields[index].type, given.left_out, given.left_out_size, &left_out, &reason, &refused));
                refused = refused || (!right && why == nullptr && reason.bytes.count == 0);
                if (right && given.left_out != nullptr)
                {
                    parameter.left_out = registry->left_out.count;
                    refused = !core::push(&registry->left_out, left_out);
                }
                if (!right && !refused)
                {
                    _refusal_t refusal = _begin(registry, NO_MODULE, structure.name, "an annotation");
                    _say(&refusal, "the parameter `");
                    _say(&refusal, core::text(given.name));
                    _say(&refusal, why != nullptr ? "`: " : "`: where it is left out, ");
                    _say(&refusal, why != nullptr ? core::text(why) : core::view(&reason));
                    _end(&refusal);
                }
                refused = refused || (right && !core::push(&registry->annotation_parameters, parameter));
                core::destroy(&reason);
                taken = refused ? _no_memory(registry) : right;
            }
            return taken;
        }

        bool add_annotation(registry_t *registry, const annotation_row_t *annotation)
        {
            if (!_present(registry, NO_MODULE, annotation, "an annotation"))
            {
                return false;
            }
            const core::string_view_t given = core::text(annotation->name == nullptr ? "" : annotation->name);
            // Named as a script writes it, `@range`, in the refusals and as its struct, so no type of a script's is it.
            char shown[SHOWN_MOST + 2] = "@";
            const uint32_t length = given.length < SHOWN_MOST ? given.length : SHOWN_MOST;
            memcpy(shown + 1, given.data, length);
            shown[length + 1] = 0;
            const uint32_t every = ON_FUNCTION | ON_METHOD | ON_CONSTANT | ON_STRUCT | ON_ENUM | ON_CASE | ON_INTERFACE | ON_MEMBER | ON_TYPE | ON_FIELD | ON_PARAMETER;
            const char *why = core::load_relaxed(&registry->closed) != 0                                    ? "it was added after a program was compiled with this host"
                              : annotation->name == nullptr                                                 ? "a declaration needs one"
                                                                                                            : _misnamed(given, false, true, true);
            why = why != nullptr                                                                            ? why
                  : given.length > SHOWN_MOST                                                               ? "its name is longer than 96 letters"
                  : core::find(&registry->annotation_names, given) != nullptr                               ? "it is registered already"
                  : (annotation->targets & ~every) != 0                                                     ? "it stands on something past the last, `ON_PARAMETER`"
                  : annotation->parameters == nullptr && annotation->parameter_count > 0                    ? "its parameters are null"
                                                                                                            : nullptr;
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, NO_MODULE, annotation->name == nullptr ? nullptr : shown, "an annotation");
                _say(&refusal, why);
                return _end(&refusal);
            }
            core::array_t<field_row_t> fields = {.allocator = registry->allocator};
            bool taken = core::resize(&fields, annotation->parameter_count) || _no_memory(registry);
            for (uint32_t index = 0; index < annotation->parameter_count && taken; index++)
            {
                const annotation_parameter_row_t &row = annotation->parameters[index];
                fields.data[index] = {.name = row.name, .type = row.type, .offset = row.offset, .size = row.size};
            }
            core::string_view_t name = {};
            uint32_t type = UINT32_MAX;
            const uint32_t first_parameter = registry->annotation_parameters.count;
            const uint32_t first_left_out = registry->left_out.count;
            // One with no parameter is a mark: its struct is a byte nobody reads.
            const type_row_t structure = {.name = shown, .size = annotation->parameter_count == 0 ? 1 : annotation->size, .alignment = annotation->parameter_count == 0 ? 1 : annotation->alignment, .fields = fields.data, .field_count = annotation->parameter_count, .identity = nullptr, .spelling = nullptr};
            taken = taken && _keep(registry, core::text(shown), &name) && _add_structure(registry, NO_MODULE, structure, name, annotation, &type);
            const annotation_t made = {.name = core::slice(name, 1, name.length), .type = type, .first_parameter = first_parameter, .parameter_count = annotation->parameter_count, .targets = annotation->targets == 0 ? every : annotation->targets, .repeatable = annotation->repeatable};
            core::destroy(&fields);
            if (!taken)
            {
                registry->annotation_parameters.count = first_parameter;
                registry->left_out.count = first_left_out;
                return false;
            }
            const uint32_t index = registry->annotations.count;
            return (core::reserve_grown(&registry->annotations, uint64_t{index} + 1) && core::insert(&registry->annotation_names, made.name, index) && core::push(&registry->annotations, made)) || _no_memory(registry);
        }

        // ---- the entry points a host expects (03 T14) ---------------------------------------------------------------

        // A type the host declared, by where its row said it is.
        static bool _say_declared(const void *of, const shared_type_t &type, core::clipped_t *out, core::clipped_t *said)
        {
            const registry_t *registry = static_cast<const registry_t *>(of);
            const uint32_t *known = type.identity == nullptr ? nullptr : core::find(&registry->identities, uint64_t{reinterpret_cast<uintptr_t>(type.identity)});
            if (known == nullptr)
            {
                core::append(said, "`");
                core::append_shown(said, core::text(type.text));
                core::append(said, "` was never declared: add it to a module first, or give the name of the script's type it stands for");
                return false;
            }
            core::append(out, registry->types.data[*known].name);
            return true;
        }

        bool expect_entry(registry_t *registry, const entry_row_t *entry, const char *annotation)
        {
            if (!_present(registry, NO_MODULE, entry, "an entry point"))
            {
                return false;
            }
            const char *const called = annotation != nullptr ? annotation : entry->name;
            const _declaring_t declaring = {.module = NO_MODULE, .type = NO_TYPE, .name = called, .what = "an entry point"};
            const core::string_view_t name = core::text(called == nullptr ? "" : called);
            uint32_t dot = 0;
            while (dot < name.length && name.data[dot] != '.')
            {
                dot++;
            }
            bool parted = entry->parameter_count > 0 || entry->result_count > 0;
            const char *why = core::load_relaxed(&registry->closed) != 0                                                                               ? "it was added after a program was compiled with this host"
                              : annotation != nullptr                                                                                                  ? (core::find(&registry->annotation_names, name) == nullptr ? "no annotation of its name is registered: register it first" : entry->name != nullptr ? "an entry point is known by its name or by its annotation, not by both" : nullptr)
                              : called == nullptr                                                                                                      ? "a declaration needs one"
                                                                                                                                                       : _misnamed(core::slice(name, 0, dot), false, false);
            why = why == nullptr && annotation == nullptr && dot < name.length ? _misnamed(core::slice(name, dot + 1, name.length), false, true) : why;
            why = why != nullptr                                                                                                               ? why
                  : entry->signature != nullptr && parted                                                                                      ? "its signature is given both as text and by its parts"
                  : (entry->parameters == nullptr && entry->parameter_count > 0) || (entry->results == nullptr && entry->result_count > 0) ? "its signature's rows are null"
                                                                                                                                               : nullptr;
            for (uint32_t index = 0; index < registry->expected.count && why == nullptr; index++)
            {
                why = registry->expected.data[index].annotated == (annotation != nullptr) && core::equal(registry->expected.data[index].name, name) ? "it is expected already" : nullptr;
            }
            if (why != nullptr)
            {
                return _refuse(registry, declaring, why);
            }
            char written[SIGNATURE_MOST];
            char reason[512];
            core::clipped_t out = {.bytes = written, .capacity = sizeof(written), .length = 0, .cut = false};
            core::clipped_t said = {.bytes = reason, .capacity = sizeof(reason), .length = 0, .cut = false};
            bool right = true;
            if (entry->signature != nullptr)
            {
                core::append(&out, entry->signature);
            }
            else
            {
                right = write_signature(&out, {.of = registry, .say = _say_declared}, *entry, false, &said);
            }
            const core::string_view_t text = {.data = out.bytes, .length = out.length};
            const signed_t nothing = {};
            if (right && (out.cut || held_to_signature(nothing, text, false) == signed_as_t::none))
            {
                core::append(&said, out.cut ? "its signature is longer than 4,096 bytes" : "its signature is none: one is written `function(count int, &near scene.node) int`, each parameter's name before its type");
                right = false;
            }
            else if (right && entry->any_results && names_results(text))
            {
                core::append(&said, "it may give any results, and its signature names some");
                right = false;
            }
            if (!right)
            {
                _refusal_t refusal = _begin(registry, declaring);
                refusal.kept = refusal.kept && append_given(&registry->errors, core::string_view_t{.data = said.bytes, .length = said.length}, said.length); // whole, a name's bytes spelled
                return _end(&refusal);
            }
            expected_t kept = {.name = {}, .signature = {}, .shown = {}, .any_results = entry->any_results, .required = !entry->optional && annotation == nullptr, .annotated = annotation != nullptr};
            if (!_keep(registry, name, &kept.name) || !_keep(registry, text, &kept.signature))
            {
                return false;
            }
            kept.shown = kept.signature;
            if (entry->signature == nullptr)
            {
                out.length = 0;
                right = write_signature(&out, {.of = registry, .say = _say_declared}, *entry, true, &said); // as it was a moment ago
                if (!right || !_keep(registry, core::string_view_t{.data = out.bytes, .length = out.length}, &kept.shown))
                {
                    return false;
                }
            }
            return core::push(&registry->expected, kept) || _no_memory(registry);
        }

        // Whether a type may have the member `name`, as 06 lets a script's: no other member and no field has it.
        // `*kept` is its name with its type's.
        static bool _member_free(registry_t *registry, const _declaring_t &declaring, core::string_view_t *kept)
        {
            const type_t &type = registry->types.data[declaring.type];
            core::string_view_t name = core::text(declaring.name);
            char *bytes = static_cast<char *>(core::allocate(&registry->texts, size_t{type.name.length} + 1 + name.length, 1));
            if (bytes == nullptr)
            {
                return _no_memory(registry);
            }
            memcpy(bytes, type.name.data, type.name.length);
            bytes[type.name.length] = '.';
            memcpy(bytes + type.name.length + 1, name.data, name.length);
            *kept = {.data = bytes, .length = type.name.length + 1 + name.length};
            if (core::find(&registry->member_names, *kept) != nullptr)
            {
                return _refuse(registry, declaring, "the type has a method or a property of its name already");
            }
            for (uint32_t index = 0; index < type.count && type.kind == type_kind_t::structure; index++)
            {
                if (core::equal(registry->fields.data[type.first + index].name, name))
                {
                    return _refuse(registry, declaring, "the type has a field of its name");
                }
            }
            return true;
        }

        // A member's name, which is known before the type it is of.
        static bool _member_named(registry_t *registry, uint32_t module, const char *name, const char *what)
        {
            const char *why = core::load_relaxed(&registry->closed) != 0 ? "it was added after a program was compiled with this host" : name == nullptr ? "a declaration needs one" : _misnamed(core::text(name), false, true);
            return why == nullptr || _refuse(registry, {.module = module, .type = NO_TYPE, .name = name, .what = what}, why);
        }

        bool add_method(registry_t *registry, uint32_t module, const function_row_t *method)
        {
            function_t made = {};
            if (module == UINT32_MAX || !_present(registry, module, method, "a method") || !_member_named(registry, module, method->name, "a method"))
            {
                return false;
            }
            _declaring_t declaring = {.module = module, .type = NO_TYPE, .name = method->name, .what = "a method"};
            if (!_read_function(registry, declaring, *method, &made))
            {
                return false;
            }
            const parameter_t first = made.parameter_count > 0 ? registry->parameters.data[made.first_parameter] : parameter_t{};
            const type_t *type = made.parameter_count > 0 ? &registry->types.data[first.type] : nullptr;
            bool handle = type != nullptr && type->kind == type_kind_t::handle;
            bool own = handle || (type != nullptr && type->kind == type_kind_t::structure);
            const char *why = !own                                                                    ? "a method's first parameter is what it is called on: a handle or a struct of this host's"
                              : handle && first.mode != bytecode::parameter_mode_t::value             ? "a method takes its handle by value"
                              : !handle && first.mode == bytecode::parameter_mode_t::value            ? "a method takes its struct by `&` or by `&mutable`"
                              : type->module != module                                                ? "its type is another module's: a type's methods stand in its own"
                                                                                                      : nullptr;
            core::string_view_t kept = {};
            declaring.type = own && type->module == module ? first.type : NO_TYPE;
            bool taken = why == nullptr ? _member_free(registry, declaring, &kept) : _refuse(registry, declaring, why);
            if (!taken)
            {
                registry->parameters.count = made.first_parameter;
                registry->results.count = made.first_result;
                registry->raised.count = made.first_trap;
                return false;
            }
            made.type = first.type;
            made.name = core::slice(kept, type->name.length + 1, kept.length);
            return _add_function(registry, &registry->member_names, kept, made);
        }

        bool add_property(registry_t *registry, uint32_t module, const property_row_t *property)
        {
            if (module == UINT32_MAX || !_present(registry, module, property, "a property") || !_member_named(registry, module, property->name, "a property"))
            {
                return false;
            }
            const uint32_t before[] = {registry->parameters.count, registry->results.count, registry->raised.count};
            _declaring_t declaring = {.module = module, .type = NO_TYPE, .name = property->name, .what = "a property"};
            const function_row_t &given = property->set;
            bool written = given.called != nullptr;
            bool part = given.name != nullptr || given.signature != nullptr || given.parameters != nullptr || given.parameter_count != 0 || given.results != nullptr || given.result_count != 0 || given.function_data != nullptr ||
                        given.effect != effect_t::writes || given.traps != nullptr || given.trap_count != 0;
            if (property->get.called == nullptr || (part && !written))
            {
                return _refuse(registry, declaring, property->get.called == nullptr ? "its `get` has no function to call" : "its `set` has no function to call"); // AQ716
            }
            function_t get = {};
            function_t set = {};
            if (!_read_function(registry, declaring, property->get, &get) || (written && !_read_function(registry, declaring, property->set, &set)))
            {
                registry->parameters.count = before[0];
                registry->results.count = before[1];
                registry->raised.count = before[2];
                return false;
            }
            const parameter_t *read = registry->parameters.data + get.first_parameter;
            const parameter_t *wrote = registry->parameters.data + set.first_parameter;
            uint32_t handle = get.parameter_count == 1 ? read[0].type : UINT32_MAX;
            uint32_t value = get.result_count == 1 ? registry->results.data[get.first_result] : UINT32_MAX;
            bool of_handle = handle != UINT32_MAX && registry->types.data[handle].kind == type_kind_t::handle && read[0].mode == bytecode::parameter_mode_t::value;
            bool gets = of_handle && value != UINT32_MAX && !in_signatures_alone(registry->types.data[value].kind);
            bool sets = !written || (set.parameter_count == 2 && set.result_count == 0 && wrote[0].type == handle && wrote[0].mode == bytecode::parameter_mode_t::value && wrote[1].type == value && wrote[1].mode != bytecode::parameter_mode_t::mutable_reference);
            const char *why = !of_handle                                     ? "its `get` takes one thing, a handle of this host's, by value: a struct has fields, and nothing else has properties"
                              : !gets                                        ? "its `get` gives back one value, of the property's type"
                              : !sets                                        ? "its `set` takes the handle and a value of the type its `get` gives, and gives nothing back"
                              : registry->types.data[handle].module != module ? "its handle is another module's: a type's properties stand in its own"
                                                                             : nullptr;
            core::string_view_t kept = {};
            declaring.type = of_handle && registry->types.data[handle].module == module ? handle : NO_TYPE;
            bool taken = why == nullptr ? _member_free(registry, declaring, &kept) : _refuse(registry, declaring, why);
            // Its setter's name in a program, `value=`, which no script can write, so a method never has it.
            core::string_view_t setter = {};
            if (taken && written)
            {
                char *bytes = static_cast<char *>(core::allocate(&registry->texts, size_t{kept.length} + 1, 1));
                taken = bytes != nullptr || _no_memory(registry);
                if (taken)
                {
                    memcpy(bytes, kept.data, kept.length);
                    bytes[kept.length] = '=';
                    setter = {.data = bytes, .length = kept.length + 1};
                }
            }
            if (!taken)
            {
                registry->parameters.count = before[0];
                registry->results.count = before[1];
                registry->raised.count = before[2];
                return false;
            }
            uint32_t skipped = registry->types.data[handle].name.length + 1;
            get.of_property = true;
            set.of_property = true;
            get.type = handle;
            get.name = core::slice(kept, skipped, kept.length);
            set.type = handle;
            set.name = written ? core::slice(setter, skipped, setter.length) : core::string_view_t{};
            uint32_t first = registry->functions.count;
            const property_t made = {.name = get.name, .type = handle, .value = value, .get = first, .set = written ? first + 1 : NO_FUNCTION};
            return (core::reserve_grown(&registry->properties, uint64_t{registry->properties.count} + 1) || _no_memory(registry)) && _add_function(registry, &registry->member_names, kept, get) &&
                   (!written || _add_function(registry, &registry->member_names, setter, set)) && (core::push(&registry->properties, made) || _no_memory(registry));
        }

        uint64_t add_trap(registry_t *registry, uint32_t module, const char *name)
        {
            core::string_view_t kept = {};
            uint32_t index = registry->traps.count;
            if (module == UINT32_MAX || !_member_named(registry, module, name, "a trap") || !_keep_name(registry, module, name, &kept))
            {
                return 0;
            }
            if (core::find(&registry->trap_names, kept) != nullptr)
            {
                _refuse(registry, {.module = module, .type = NO_TYPE, .name = name, .what = "a trap"}, "it is declared already");
                return 0;
            }
            uint64_t hash = bytecode::name_hash(kept);
            const uint32_t *same = core::find(&registry->trap_hashes, hash);
            if (hash == 0 || same != nullptr)
            {
                _refuse_hash(registry, "a trap", kept, same != nullptr ? registry->traps.data[*same].name : core::string_view_t{});
                return 0;
            }
            bool added = core::reserve_grown(&registry->traps, uint64_t{index} + 1) && core::insert(&registry->trap_names, kept, index) && core::insert(&registry->trap_hashes, hash, index) && core::push(&registry->traps, trap_t{.name = _own(registry, module, kept), .module = module});
            return added || _no_memory(registry) ? hash : 0;
        }

        uint64_t type_of(registry_t *registry, const shared_type_t *type)
        {
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool refused = false;
            bool closed = core::load_relaxed(&registry->closed) != 0;
            uint32_t found = closed || type == nullptr ? UINT32_MAX : _shared_type(registry, *type, &reason, &refused);
            if (refused)
            {
                _no_memory(registry);
            }
            else if (found == UINT32_MAX)
            {
                _refusal_t refusal = {.registry = registry, .first = registry->errors.bytes.count, .kept = true};
                _say(&refusal, "a type asked for: ");
                _say(&refusal, closed ? "it was asked for after a program was compiled with this host" : type == nullptr ? "its row is null" : "");
                _say(&refusal, core::view(&reason));
                _end(&refusal);
            }
            core::destroy(&reason);
            if (refused || found == UINT32_MAX)
            {
                return 0;
            }
            uint64_t hash = bytecode::name_hash(registry->types.data[found].name);
            return _ask(registry, hash, found) || _no_memory(registry) ? hash : 0;
        }

        bool add_later(registry_t *registry, uint32_t module, uint32_t type, const char *name, later_kind_t kind)
        {
            core::string_view_t kept = {};
            return (_keep(registry, core::text(name), &kept) && core::push(&registry->later, later_t{.name = kept, .module = module, .type = type, .kind = kind})) || _no_memory(registry);
        }

        // ---- the registry -------------------------------------------------------------------------------------------

        bool create(const allocator_t *allocator, registry_t *registry)
        {
            *registry = {.allocator = allocator,
                         .texts = {.parent = allocator},
                         .modules = {.allocator = allocator},
                         .needs = {.allocator = allocator},
                         .types = {.allocator = allocator},
                         .fields = {.allocator = allocator},
                         .cases = {.allocator = allocator},
                         .constants = {.allocator = allocator},
                         .traps = {.allocator = allocator},
                         .functions = {.allocator = allocator},
                         .parameters = {.allocator = allocator},
                         .results = {.allocator = allocator},
                         .given_parameters = {.allocator = allocator},
                         .given_results = {.allocator = allocator},
                         .raised = {.allocator = allocator},
                         .properties = {.allocator = allocator},
                         .later = {.allocator = allocator},
                         .expected = {.allocator = allocator},
                         .annotations = {.allocator = allocator},
                         .annotation_parameters = {.allocator = allocator},
                         .left_out = {.allocator = allocator},
                         .asked = {.allocator = allocator},
                         .asked_places = {.allocator = allocator},
                         .module_paths = {.allocator = allocator},
                         .type_names = {.allocator = allocator},
                         .constant_names = {.allocator = allocator},
                         .function_names = {.allocator = allocator},
                         .member_names = {.allocator = allocator},
                         .trap_names = {.allocator = allocator},
                         .annotation_names = {.allocator = allocator},
                         .type_hashes = {.allocator = allocator},
                         .trap_hashes = {.allocator = allocator},
                         .identities = {.allocator = allocator},
                         .spellings = {.allocator = allocator},
                         .errors = {.bytes = {.allocator = allocator}},
                         .refused = 0,
                         .closed = 0,
                         .out_of_memory = false};
            // Each by the name a type's text gives it (10): `int` for int32 and `float` for float32, whose other names
            // a host may write as a script does.
            struct _built_in_t
            {
                const char *name;
                const char *other;
                type_kind_t kind;
                bytecode::type_t scalar;
                uint32_t rows;    // a vector's numbers, or a matrix's in a column
                uint32_t columns; // a matrix's, 0 for a vector
            };
            using bytecode::type_t;
            static const _built_in_t BUILT_IN[] = {
                {"bool", nullptr, type_kind_t::scalar, type_t::boolean, 0, 0},
                {"int8", nullptr, type_kind_t::scalar, type_t::int8, 0, 0},
                {"int16", nullptr, type_kind_t::scalar, type_t::int16, 0, 0},
                {"int", "int32", type_kind_t::scalar, type_t::int32, 0, 0},
                {"int64", nullptr, type_kind_t::scalar, type_t::int64, 0, 0},
                {"uint8", nullptr, type_kind_t::scalar, type_t::uint8, 0, 0},
                {"uint16", nullptr, type_kind_t::scalar, type_t::uint16, 0, 0},
                {"uint32", nullptr, type_kind_t::scalar, type_t::uint32, 0, 0},
                {"uint64", nullptr, type_kind_t::scalar, type_t::uint64, 0, 0},
                {"float", "float32", type_kind_t::scalar, type_t::float32, 0, 0},
                {"float64", nullptr, type_kind_t::scalar, type_t::float64, 0, 0},
                {"string", nullptr, type_kind_t::string, type_t{}, 0, 0},
                {"vec2", nullptr, type_kind_t::vector, type_t::float32, 2, 0},
                {"vec3", nullptr, type_kind_t::vector, type_t::float32, 3, 0},
                {"vec4", nullptr, type_kind_t::vector, type_t::float32, 4, 0},
                {"ivec2", nullptr, type_kind_t::vector, type_t::int32, 2, 0},
                {"ivec3", nullptr, type_kind_t::vector, type_t::int32, 3, 0},
                {"ivec4", nullptr, type_kind_t::vector, type_t::int32, 4, 0},
                {"quat", nullptr, type_kind_t::vector, type_t::float32, 4, 0},
                {"mat3", nullptr, type_kind_t::vector, type_t::float32, 3, 3},
                {"mat4", nullptr, type_kind_t::vector, type_t::float32, 4, 4},
            };
            bool kept = true;
            for (const _built_in_t &row : BUILT_IN)
            {
                bool floats = row.scalar == type_t::float32 || row.scalar == type_t::float64;
                bytecode::layout_t scalar = row.kind == type_kind_t::string ? bytecode::layout_t{.size = 8, .alignment = 8, .depth = 1} : bytecode::scalar_layout(row.scalar);
                uint32_t numbers = row.kind != type_kind_t::vector ? 1 : row.rows * (row.columns == 0 ? 1 : row.columns);
                uint32_t made = kept ? _add_type(registry, {.kind = row.kind,
                                                            .name = core::text(row.name),
                                                            .scalar = row.scalar,
                                                            .element = 0,
                                                            .value = 0,
                                                            .length = 0,
                                                            .first = 0,
                                                            .count = 0,
                                                            .size = static_cast<uint32_t>(scalar.size * numbers),
                                                            .alignment = scalar.alignment,
                                                            .module = NO_MODULE,
                                                            .depth = row.kind != type_kind_t::vector ? scalar.depth : row.columns == 0 ? 1u : 2u,
                                                            .hashable = row.kind == type_kind_t::string || !floats,
                                                            .of_handles = false,
                                                            .counted = row.kind == type_kind_t::string})
                                     : UINT32_MAX;
                kept = made != UINT32_MAX && (row.other == nullptr || core::insert(&registry->type_names, core::text(row.other), made));
            }
            if (!kept)
            {
                destroy(registry);
            }
            return kept;
        }

        void destroy(registry_t *registry)
        {
            core::destroy(&registry->modules);
            core::destroy(&registry->needs);
            core::destroy(&registry->types);
            core::destroy(&registry->fields);
            core::destroy(&registry->cases);
            core::destroy(&registry->constants);
            core::destroy(&registry->traps);
            core::destroy(&registry->functions);
            core::destroy(&registry->parameters);
            core::destroy(&registry->results);
            core::destroy(&registry->given_parameters);
            core::destroy(&registry->given_results);
            core::destroy(&registry->raised);
            core::destroy(&registry->properties);
            core::destroy(&registry->later);
            core::destroy(&registry->expected);
            core::destroy(&registry->annotations);
            core::destroy(&registry->annotation_parameters);
            core::destroy(&registry->left_out);
            core::destroy(&registry->asked);
            core::destroy(&registry->asked_places);
            core::destroy(&registry->module_paths);
            core::destroy(&registry->type_names);
            core::destroy(&registry->constant_names);
            core::destroy(&registry->function_names);
            core::destroy(&registry->member_names);
            core::destroy(&registry->trap_names);
            core::destroy(&registry->annotation_names);
            core::destroy(&registry->type_hashes);
            core::destroy(&registry->trap_hashes);
            core::destroy(&registry->identities);
            core::destroy(&registry->spellings);
            core::destroy(&registry->errors.bytes);
            core::destroy(&registry->texts);
        }

        void close(registry_t *registry)
        {
            if (core::load_relaxed(&registry->closed) == 0)
            {
                core::store_relaxed(&registry->closed, 1);
            }
        }

        bool is_valid(const registry_t *registry)
        {
            return core::load_relaxed(&registry->refused) == 0;
        }

        core::string_view_t errors(const registry_t *registry)
        {
            bool unsaid = registry->out_of_memory && registry->errors.bytes.count == 0;
            return unsaid ? core::text("the allocator refused memory while something was added to this host\n") : core::view(&registry->errors);
        }

        declarations_t declarations(const registry_t *registry)
        {
            return {.modules = {.data = registry->modules.data, .count = registry->modules.count},
                    .needs = {.data = registry->needs.data, .count = registry->needs.count},
                    .types = {.data = registry->types.data, .count = registry->types.count},
                    .fields = {.data = registry->fields.data, .count = registry->fields.count},
                    .cases = {.data = registry->cases.data, .count = registry->cases.count},
                    .constants = {.data = registry->constants.data, .count = registry->constants.count},
                    .traps = {.data = registry->traps.data, .count = registry->traps.count},
                    .functions = {.data = registry->functions.data, .count = registry->functions.count},
                    .parameters = {.data = registry->parameters.data, .count = registry->parameters.count},
                    .results = {.data = registry->results.data, .count = registry->results.count},
                    .given_parameters = {.data = registry->given_parameters.data, .count = registry->given_parameters.count},
                    .given_results = {.data = registry->given_results.data, .count = registry->given_results.count},
                    .raised = {.data = registry->raised.data, .count = registry->raised.count},
                    .properties = {.data = registry->properties.data, .count = registry->properties.count},
                    .later = {.data = registry->later.data, .count = registry->later.count},
                    .module_paths = &registry->module_paths,
                    .type_names = &registry->type_names,
                    .constant_names = &registry->constant_names,
                    .function_names = &registry->function_names,
                    .member_names = &registry->member_names,
                    .trap_names = &registry->trap_names,
                    .asked = {.data = registry->asked.data, .count = registry->asked.count},
                    .expected = {.data = registry->expected.data, .count = registry->expected.count},
                    .annotations = {.data = registry->annotations.data, .count = registry->annotations.count},
                    .annotation_parameters = {.data = registry->annotation_parameters.data, .count = registry->annotation_parameters.count},
                    .left_out = {.data = registry->left_out.data, .count = registry->left_out.count},
                    .annotation_names = &registry->annotation_names};
        }
    } // namespace host
} // namespace pyco_script
