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
        // A member's, a field's or a case's, may be one of the universe's, which is another namespace.
        static const char *_misnamed(core::string_view_t name, bool constant, bool member)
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
            for (uint32_t kind = 0; kind < syntax::token_kind_count(); kind++)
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
            if (core::find(&registry->type_names, *kept) != nullptr || core::find(&registry->constant_names, *kept) != nullptr)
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

        // A type's row added under its name, which it is known by from then on; UINT32_MAX when the allocator refuses.
        static uint32_t _add_type(registry_t *registry, const type_t &type)
        {
            uint32_t index = registry->types.count;
            if (!core::push(&registry->types, type))
            {
                _no_memory(registry);
                return UINT32_MAX;
            }
            if (!core::insert(&registry->type_names, type.name, index))
            {
                registry->types.count = index;
                _no_memory(registry);
                return UINT32_MAX;
            }
            return index;
        }

        uint32_t made_type(registry_t *registry, type_kind_t kind, uint32_t element, uint32_t value, uint32_t length, core::string_builder_t *reason, bool *refused)
        {
            // Copies, since the row added moves them.
            const type_t held = registry->types.data[element];
            const type_t second = kind == type_kind_t::map ? registry->types.data[value] : type_t{};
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
            case type_kind_t::scalar:
            case type_kind_t::string:
            case type_kind_t::vector:
            case type_kind_t::enumeration:
            case type_kind_t::handle:
            case type_kind_t::structure:
                PYCO_SCRIPT_ASSERT(false, "a type made of others");
                break;
            }
            kept = kept && (kind == type_kind_t::map || core::append(&name, held.name));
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
                              .of_handles = held.of_handles || second.of_handles};
                kept = _keep(registry, core::view(&name), &own);
                row.name = own;
                made = kept ? _add_type(registry, row) : UINT32_MAX;
                kept = made != UINT32_MAX;
            }
            core::destroy(&name);
            *refused = *refused || !kept;
            return made;
        }

        // The type a row gives (shared_type_t); UINT32_MAX with the reason.
        static uint32_t _given_type(registry_t *registry, const shared_type_t &given, uint32_t level, core::string_builder_t *reason, bool *refused)
        {
            uint32_t form = static_cast<uint32_t>(given.form);
            if (form > static_cast<uint32_t>(shared_form_t::map))
            {
                *refused = *refused || !(core::append(reason, core::text("its type's form is ")) && core::append_unsigned(reason, form) && core::append(reason, core::text(", past the last, 5")));
                return UINT32_MAX;
            }
            if (given.form == shared_form_t::written)
            {
                if (given.text == nullptr)
                {
                    *refused = *refused || !core::append(reason, core::text("its type has no text"));
                    return UINT32_MAX;
                }
                return read_type(registry, core::text(given.text), reason, refused);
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
            if (given.element == nullptr || (given.form == shared_form_t::map && given.value == nullptr))
            {
                *refused = *refused || !core::append(reason, core::text("a part of its type is null"));
                return UINT32_MAX;
            }
            if (level == _PARTS_DEPTH_MAXIMUM)
            {
                *refused = *refused || !(core::append(reason, core::text("its type nests past ")) && core::append_unsigned(reason, _PARTS_DEPTH_MAXIMUM) && core::append(reason, core::text(" deep")));
                return UINT32_MAX;
            }
            uint32_t element = _given_type(registry, *given.element, level + 1, reason, refused);
            uint32_t value = given.form == shared_form_t::map && element != UINT32_MAX ? _given_type(registry, *given.value, level + 1, reason, refused) : 0;
            if (element == UINT32_MAX || value == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            type_kind_t kind = given.form == shared_form_t::optional ? type_kind_t::optional : given.form == shared_form_t::fixed ? type_kind_t::fixed : given.form == shared_form_t::array ? type_kind_t::array : type_kind_t::map;
            return made_type(registry, kind, element, value, given.length, reason, refused);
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
            bool made = row.kind == type_kind_t::optional || row.kind == type_kind_t::fixed || row.kind == type_kind_t::array || row.kind == type_kind_t::map;
            uint32_t value = row.kind == type_kind_t::map ? row.value : UINT32_MAX;
            kept = !made || _needed(registry, module, row.element);
            return kept && (value == UINT32_MAX || _needed(registry, module, value));
        }

        // A declared type's identity and spelling, by which its uses find it. A spelling that two types share names the
        // first, for a reason alone.
        static bool _identified(registry_t *registry, uint32_t type, const void *identity, const char *spelling)
        {
            core::string_view_t kept = {};
            bool named = spelling == nullptr || core::find(&registry->spellings, core::text(spelling)) != nullptr || (_keep(registry, core::text(spelling), &kept) && core::insert(&registry->spellings, kept, type));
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

        // The struct's fields read into `fields`, each one's own rules held (the names, the types, the places).
        static bool _read_fields(registry_t *registry, uint32_t module, const type_row_t &type, core::array_t<field_t> *fields)
        {
            names_t names = {.allocator = registry->allocator};
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool taken = true;
            for (uint32_t index = 0; index < type.field_count && taken; index++)
            {
                const field_row_t &row = type.fields[index];
                core::string_view_t name = row.name == nullptr ? core::string_view_t{} : core::text(row.name);
                const char *why = row.name == nullptr ? "it has no name" : _misnamed(name, false, true);
                why = why == nullptr && core::find(&names, name) != nullptr ? "two fields have its name" : why;
                bool refused = false;
                core::clear(&reason);
                uint32_t held = why == nullptr ? _given_type(registry, row.type, 0, &reason, &refused) : UINT32_MAX;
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
                    _say(&refusal, "the field `");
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
                        _say(&refusal, ", past the type's ");
                        _say_number(&refusal, type.size);
                        _say(&refusal, " bytes");
                    }
                    else
                    {
                        _say(&refusal, "`");
                        _say(&refusal, laid.name);
                        _say(&refusal, "` is aligned to ");
                        _say_number(&refusal, laid.alignment);
                        _say(&refusal, ", and the type to ");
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

        bool add_type(registry_t *registry, uint32_t module, const type_row_t *type)
        {
            core::string_view_t name = {};
            if (module == UINT32_MAX || !_present(registry, module, type, "a type") || !_declared(registry, module, type->name, "a type", false, &name) || !_identity_free(registry, module, type->name, "a type", type->identity))
            {
                return false;
            }
            bool power = type->alignment != 0 && (type->alignment & (type->alignment - 1)) == 0;
            const char *why = !power                                                  ? "its alignment is no power of two"
                              : type->alignment > bytecode::PLACE_ALIGNMENT           ? "it is aligned past 16"
                              : type->size == 0                                       ? "its size is 0"
                              : type->size > _BYTES_MAXIMUM                           ? "it takes 2^31 bytes or more"
                              : type->size % type->alignment != 0                     ? "its size is no multiple of its alignment"
                              : type->fields == nullptr && type->field_count > 0      ? "its fields are null"
                              : type->field_count > _MEMBERS_MAXIMUM                  ? "it has more than 65535 fields"
                                                                                      : nullptr;
            if (why != nullptr)
            {
                _refusal_t refusal = _begin(registry, module, type->name, "a type");
                _say(&refusal, why);
                return _end(&refusal);
            }
            core::array_t<field_t> fields = {.allocator = registry->allocator};
            bool taken = _read_fields(registry, module, *type, &fields);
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
                          .size = type->size,
                          .alignment = type->alignment,
                          .module = module,
                          .depth = 0,
                          .hashable = true,
                          .of_handles = false};
            for (uint32_t index = 0; index < fields.count && taken; index++)
            {
                const type_t &held = registry->types.data[fields.data[index].type];
                if (index > 0 && fields.data[index - 1].offset + registry->types.data[fields.data[index - 1].type].size > fields.data[index].offset)
                {
                    _refusal_t refusal = _begin(registry, module, type->name, "a type");
                    _say(&refusal, "the fields `");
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
            }
            row.depth++;
            if (taken && row.depth > bytecode::RECORD_DEPTH_MAXIMUM)
            {
                _refusal_t refusal = _begin(registry, module, type->name, "a type");
                _say(&refusal, "it nests past ");
                _say_number(&refusal, bytecode::RECORD_DEPTH_MAXIMUM);
                _say(&refusal, " deep");
                taken = _end(&refusal);
            }
            taken = taken && (core::reserve_grown(&registry->fields, uint64_t{registry->fields.count} + fields.count) || _no_memory(registry));
            uint32_t made = taken ? _add_type(registry, row) : UINT32_MAX;
            for (uint32_t index = 0; index < fields.count && made != UINT32_MAX; index++)
            {
                taken = core::push(&registry->fields, fields.data[index]) && taken; // the room is there
            }
            core::destroy(&fields);
            return made != UINT32_MAX && _identified(registry, made, type->identity, type->spelling) && taken;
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

        bool add_constant(registry_t *registry, uint32_t module, const constant_row_t *constant)
        {
            core::string_view_t name = {};
            if (module == UINT32_MAX || !_present(registry, module, constant, "a constant") || !_declared(registry, module, constant->name, "a constant", true, &name))
            {
                return false;
            }
            core::string_builder_t reason = {.bytes = {.allocator = registry->allocator}};
            bool refused = false;
            uint32_t type = _given_type(registry, constant->type, 0, &reason, &refused);
            if (refused)
            {
                core::destroy(&reason);
                return _no_memory(registry);
            }
            const type_t row = type == UINT32_MAX ? type_t{} : registry->types.data[type];
            const uint8_t *value = static_cast<const uint8_t *>(constant->value);
            bool text = type != UINT32_MAX && row.kind == type_kind_t::string;
            bool sized = type == UINT32_MAX || text || constant->size == row.size;
            const char *why = type == UINT32_MAX || !sized                                                              ? nullptr
                              : row.of_handles                                                                          ? "no constant holds a handle, which names something only while the host has it"
                              : value == nullptr && constant->size > 0                                                  ? "it has no value"
                              : text && constant->size > bytecode::STRING_BYTES_MAXIMUM                                 ? "it takes 2^31 bytes or more"
                              : text && core::valid_utf8_length(static_cast<const char *>(constant->value), static_cast<uint32_t>(constant->size)) != constant->size ? "its text is not UTF-8: "
                                                                                                                        : nullptr;
            constant_t made = {.name = name, .type = type, .bits = 0, .text = {}, .bytes = {}, .module = module};
            uint32_t in = type;
            uint8_t *bytes = nullptr;
            if (type != UINT32_MAX && sized && why == nullptr && !text)
            {
                bytes = static_cast<uint8_t *>(core::allocate(&registry->texts, row.size, bytecode::PLACE_ALIGNMENT));
                if (bytes == nullptr)
                {
                    core::destroy(&reason);
                    return _no_memory(registry);
                }
                memset(bytes, 0, row.size);
                const char *wrong = nullptr;
                why = _copy_value(registry, type, value, bytes, &wrong, &in) ? nullptr : wrong;
            }
            bool taken = type != UINT32_MAX && sized && why == nullptr;
            if (!taken)
            {
                _refusal_t refusal = _begin(registry, module, constant->name, "a constant");
                if (type == UINT32_MAX)
                {
                    _say(&refusal, core::view(&reason));
                }
                else if (!sized)
                {
                    _say(&refusal, "its value takes ");
                    _say_number(&refusal, constant->size);
                    _say(&refusal, " bytes, and `");
                    _say(&refusal, row.name);
                    _say(&refusal, "` takes ");
                    _say_number(&refusal, row.size);
                }
                else
                {
                    _say(&refusal, bytes != nullptr ? "it " : "");
                    _say(&refusal, why);
                    if (bytes != nullptr && registry->types.data[in].kind == type_kind_t::enumeration)
                    {
                        _say(&refusal, " in `");
                        _say(&refusal, registry->types.data[in].name);
                        _say(&refusal, "`");
                    }
                    if (text && value != nullptr && constant->size <= bytecode::STRING_BYTES_MAXIMUM)
                    {
                        _say(&refusal, "`");
                        _say_given(&refusal, {.data = static_cast<const char *>(constant->value), .length = static_cast<uint32_t>(constant->size)});
                        _say(&refusal, "`");
                    }
                }
                _end(&refusal);
            }
            core::destroy(&reason);
            if (taken && text)
            {
                taken = _keep(registry, {.data = static_cast<const char *>(constant->value), .length = static_cast<uint32_t>(constant->size)}, &made.text);
            }
            else if (taken && (row.kind == type_kind_t::scalar || row.kind == type_kind_t::enumeration))
            {
                made.bits = scalar_in(bytes, row.scalar);
            }
            else if (taken)
            {
                made.bytes = {.data = bytes, .count = row.size};
            }
            uint32_t index = registry->constants.count;
            return taken && _needed(registry, module, type) && ((core::reserve_grown(&registry->constants, uint64_t{index} + 1) && core::insert(&registry->constant_names, name, index) && core::push(&registry->constants, made)) || _no_memory(registry));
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
                         .later = {.allocator = allocator},
                         .module_paths = {.allocator = allocator},
                         .type_names = {.allocator = allocator},
                         .constant_names = {.allocator = allocator},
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
                                                            .of_handles = false})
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
            core::destroy(&registry->later);
            core::destroy(&registry->module_paths);
            core::destroy(&registry->type_names);
            core::destroy(&registry->constant_names);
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
                    .later = {.data = registry->later.data, .count = registry->later.count},
                    .module_paths = &registry->module_paths,
                    .type_names = &registry->type_names,
                    .constant_names = &registry->constant_names};
        }
    } // namespace host
} // namespace pyco_script
