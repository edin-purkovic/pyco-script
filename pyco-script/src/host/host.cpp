// host/host.cpp - a program held against what a host declares (host.h).

#include "host.h"

#include <string.h>

namespace pyco_script
{
    namespace host
    {
        static uint32_t _find(const names_t *names, core::string_view_t name)
        {
            const uint32_t *found = names == nullptr ? nullptr : core::find(names, name);
            return found == nullptr ? UINT32_MAX : *found;
        }

        uint32_t find_module(const declarations_t *declarations, core::string_view_t path)
        {
            return _find(declarations->module_paths, path);
        }

        uint32_t find_type(const declarations_t *declarations, core::string_view_t name)
        {
            uint32_t type = _find(declarations->type_names, name);
            return type != UINT32_MAX && declarations->types.data[type].module != NO_MODULE ? type : UINT32_MAX;
        }

        uint32_t find_constant(const declarations_t *declarations, core::string_view_t name)
        {
            return _find(declarations->constant_names, name);
        }

        uint32_t find_function(const declarations_t *declarations, core::string_view_t scope, bool member, core::string_view_t name, const allocator_t *scratch, bool *refused)
        {
            core::string_builder_t whole = {.bytes = {.allocator = scratch}};
            bool kept = core::append(&whole, scope) && core::append_byte(&whole, '.') && core::append(&whole, name);
            uint32_t found = kept ? _find(member ? declarations->member_names : declarations->function_names, core::view(&whole)) : UINT32_MAX;
            core::destroy(&whole.bytes);
            *refused = *refused || !kept;
            return found;
        }

        static const char *_passed(bytecode::parameter_mode_t mode)
        {
            return mode == bytecode::parameter_mode_t::value ? "" : mode == bytecode::parameter_mode_t::reference ? "&" : "&mutable ";
        }

        bool append_signature(core::string_builder_t *out, const declarations_t *declarations, uint32_t function)
        {
            const function_t &row = declarations->functions.data[function];
            bool kept = core::append(out, core::text("function("));
            for (uint32_t at = 0; at < row.parameter_count && kept; at++)
            {
                const parameter_t &parameter = declarations->parameters.data[row.first_parameter + at];
                kept = core::append(out, core::text(at == 0 ? "" : ", ")) && core::append(out, core::text(_passed(parameter.mode))) && core::append(out, parameter.name) && core::append(out, core::text(parameter.name.length == 0 ? "" : " ")) &&
                       core::append(out, declarations->types.data[parameter.type].name);
            }
            kept = kept && core::append(out, core::text(row.result_count == 0 ? ")" : row.result_count == 1 ? ") " : ") ("));
            for (uint32_t at = 0; at < row.result_count && kept; at++)
            {
                kept = core::append(out, core::text(at == 0 ? "" : ", ")) && core::append(out, declarations->types.data[declarations->results.data[row.first_result + at]].name);
            }
            return kept && core::append(out, core::text(row.result_count > 1 ? ")" : ""));
        }

        core::string_view_t own_name(const declarations_t *declarations, core::string_view_t name, uint32_t module)
        {
            uint32_t before = declarations->modules.data[module].path.length + 1; // the path and its dot
            return core::slice(name, before, name.length);
        }

        uint64_t scalar_in(const uint8_t *bytes, bytecode::type_t type)
        {
            uint64_t bits = 0;
            uint64_t size = bytecode::scalar_layout(type).size;
            for (uint64_t byte = 0; byte < size; byte++)
            {
                bits |= uint64_t{bytes[byte]} << (8 * byte);
            }
            // Canonical: a signed integer's sign carried over the bits above it.
            uint32_t above = static_cast<uint32_t>(64 - 8 * size);
            return bytecode::is_signed(type) && above > 0 ? static_cast<uint64_t>(static_cast<int64_t>(bits << above) >> above) : bits;
        }

        // ---- the sentence -------------------------------------------------------------------------------------------

        // Text past this many bytes is cut in a sentence, which a host shows whole.
        constexpr uint32_t _SHOWN_MOST = 64;

        struct _held_t
        {
            const bytecode::verified_program_t *verified;
            const bytecode::program_t *program;
            const declarations_t *host;
            const allocator_t *scratch;
            core::string_builder_t *difference;
            bool refused;
        };

        static void _say(_held_t *held, core::string_view_t text)
        {
            held->refused = held->refused || !core::append(held->difference, text);
        }

        static void _say(_held_t *held, const char *text)
        {
            _say(held, core::text(text));
        }

        static void _say_number(_held_t *held, uint64_t number)
        {
            held->refused = held->refused || !core::append_unsigned(held->difference, number);
        }

        // A sentence begun: the declaration it is of, and `: `.
        static void _begin(_held_t *held, core::string_view_t name)
        {
            _say(held, name);
            _say(held, ": ");
        }

        // `10, and 12 in this host`, after what the two numbers are.
        static void _say_numbers(_held_t *held, const char *before, uint64_t program, uint64_t host, const char *after = "")
        {
            _say(held, before);
            _say_number(held, program);
            _say(held, after);
            _say(held, ", and ");
            _say_number(held, host);
            _say(held, after);
            _say(held, " in this host");
        }

        // A scalar's value as a script writes it.
        static void _say_scalar(_held_t *held, bytecode::type_t type, uint64_t bits)
        {
            core::string_builder_t *out = held->difference;
            bool said = false;
            if (type == bytecode::type_t::boolean)
            {
                said = core::append(out, core::text(bits != 0 ? "true" : "false"));
            }
            else if (type == bytecode::type_t::float32)
            {
                said = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)));
            }
            else if (type == bytecode::type_t::float64)
            {
                said = core::append_float(out, core::float64_of(bits));
            }
            else if (bytecode::is_signed(type))
            {
                said = core::append_integer(out, static_cast<int64_t>(bits));
            }
            else
            {
                said = core::append_unsigned(out, bits);
            }
            held->refused = held->refused || !said;
        }

        // A string's text quoted, cut at a character past _SHOWN_MOST bytes.
        static void _say_quoted(_held_t *held, core::string_view_t text)
        {
            uint32_t shown = text.length;
            if (shown > _SHOWN_MOST)
            {
                shown = _SHOWN_MOST;
                while (shown > 0 && (static_cast<uint8_t>(text.data[shown]) & 0xC0) == 0x80)
                {
                    shown--;
                }
            }
            _say(held, "\"");
            held->refused = held->refused || !core::append_escaped(held->difference, core::slice(text, 0, shown));
            _say(held, shown < text.length ? "...\"" : "\"");
        }

        // A type the program holds, as a script writes it: a form's own name where it has one, but a span's, which its
        // empty value's text needs and is an array's; `?` before an optional's value's, whose form is always an
        // earlier one.
        static void _say_form(_held_t *held, uint32_t index)
        {
            const bytecode::text_form_t *form = &bytecode::text_form(held->program, index);
            bool span = false;
            while (form->kind == bytecode::text_kind_t::optional || form->kind == bytecode::text_kind_t::span)
            {
                span = span || form->kind == bytecode::text_kind_t::span;
                _say(held, form->kind == bytecode::text_kind_t::span ? "span[" : "?");
                form = &bytecode::text_form(held->program, bytecode::text_child(held->program, form->first_child).form);
            }
            if (form->kind == bytecode::text_kind_t::scalar)
            {
                bytecode::type_t type = static_cast<bytecode::type_t>(form->operand);
                _say(held, type == bytecode::type_t::int32 ? core::text("int") : type == bytecode::type_t::float32 ? core::text("float") : bytecode::type_name(type));
            }
            else
            {
                _say(held, form->kind == bytecode::text_kind_t::string ? core::text("string") : bytecode::text_name(held->program, form->name_first, form->name_length));
            }
            _say(held, span ? "]" : ""); // no span is held by a type, so there is one at most
        }

        // `type is vec3, and vec4 in this host`, after whose it is.
        static void _say_types(_held_t *held, uint32_t form, uint32_t type)
        {
            _say(held, "type is ");
            _say_form(held, form);
            _say(held, ", and ");
            _say(held, held->host->types.data[type].name);
            _say(held, " in this host");
        }

        // ---- a type -------------------------------------------------------------------------------------------------

        // Whether the program's form is the host's type, by what each is made of, never by a name a form only shows:
        // walked over the host's type, whose parts are all made before it, and the form beside it. A type of the host's
        // own is held by its name and its kind here, and by its definition where the program lists it, which it does
        // each one a listed struct holds (the verifier's `host_type`).
        static bool _same_type(_held_t *held, uint32_t form, uint32_t type, bool *same)
        {
            core::array_t<uint32_t> pairs = {.allocator = held->scratch};
            bool kept = core::push(&pairs, form) && core::push(&pairs, type);
            *same = true;
            while (kept && *same && pairs.count > 0)
            {
                const type_t &host = held->host->types.data[pairs.data[pairs.count - 1]];
                const bytecode::text_form_t &own = bytecode::text_form(held->program, pairs.data[pairs.count - 2]);
                pairs.count -= 2;
                core::string_view_t name = bytecode::text_name(held->program, own.name_first, own.name_length);
                uint32_t parts = 0; // of `element`, then `value`
                switch (host.kind)
                {
                case type_kind_t::scalar:
                    *same = own.kind == bytecode::text_kind_t::scalar && own.operand == static_cast<uint32_t>(host.scalar);
                    break;
                case type_kind_t::string:
                    *same = own.kind == bytecode::text_kind_t::string;
                    break;
                case type_kind_t::vector:
                    *same = own.kind == bytecode::text_kind_t::vector && core::equal(name, host.name);
                    break;
                case type_kind_t::enumeration:
                    *same = own.kind == bytecode::text_kind_t::enumeration && core::equal(name, host.name);
                    break;
                case type_kind_t::handle:
                    *same = own.kind == bytecode::text_kind_t::handle && core::equal(name, host.name);
                    break;
                case type_kind_t::structure:
                    *same = own.kind == bytecode::text_kind_t::structure && core::equal(name, host.name);
                    break;
                case type_kind_t::optional:
                    *same = own.kind == bytecode::text_kind_t::optional;
                    parts = 1;
                    break;
                case type_kind_t::fixed:
                    *same = own.kind == bytecode::text_kind_t::fixed && bytecode::record(held->program, own.operand).length == host.length;
                    parts = 1;
                    break;
                case type_kind_t::array:
                    *same = own.kind == bytecode::text_kind_t::array;
                    parts = 1;
                    break;
                case type_kind_t::map:
                    *same = own.kind == bytecode::text_kind_t::map;
                    parts = 2;
                    break;
                case type_kind_t::span:
                    *same = own.kind == bytecode::text_kind_t::span;
                    parts = 1;
                    break;
                case type_kind_t::result:
                    *same = own.kind == bytecode::text_kind_t::result; // each of its two a payload's form of one value
                    parts = 2;
                    break;
                case type_kind_t::function:
                    *same = false; // no program calls what takes one (03)
                    break;
                }
                for (uint32_t part = 0; part < parts && *same && kept; part++)
                {
                    uint32_t child = bytecode::text_child(held->program, own.first_child + part).form;
                    const bytecode::text_form_t &payload = bytecode::text_form(held->program, child);
                    *same = host.kind != type_kind_t::result || payload.child_count == 1;
                    kept = !*same || (core::push(&pairs, host.kind == type_kind_t::result ? bytecode::text_child(held->program, payload.first_child).form : child) && core::push(&pairs, part == 0 ? host.element : host.value));
                }
            }
            core::destroy(&pairs);
            held->refused = held->refused || !kept;
            return kept;
        }

        static core::string_view_t _child_name(const _held_t *held, const bytecode::text_form_t &form, uint32_t child)
        {
            const bytecode::text_child_t &row = bytecode::text_child(held->program, form.first_child + child);
            return bytecode::text_name(held->program, row.name_first, row.name_length);
        }

        // The names of an enum's cases or a struct's fields, the program's in its form and the host's in its rows, in
        // their order: true when they are the same. Else one the host has no more, one it has besides, or, of the same
        // names, the first that stands elsewhere.
        static bool _same_names(_held_t *held, const bytecode::text_form_t &form, const type_t &type, const char *what)
        {
            bool cases = type.kind == type_kind_t::enumeration;
            bool same = form.child_count == type.count;
            uint32_t at = 0;
            for (; at < form.child_count && at < type.count; at++)
            {
                if (!core::equal(_child_name(held, form, at), cases ? held->host->cases.data[type.first + at].name : held->host->fields.data[type.first + at].name))
                {
                    same = false;
                    break;
                }
            }
            if (same)
            {
                return true;
            }
            // Up to `at` the two are alike, so what one lacks of the other stands from there on.
            _begin(held, bytecode::text_name(held->program, form.name_first, form.name_length));
            core::string_view_t own = at < form.child_count ? _child_name(held, form, at) : core::string_view_t{};
            uint32_t there = UINT32_MAX;
            for (uint32_t child = at; child < type.count && at < form.child_count; child++)
            {
                there = core::equal(own, cases ? held->host->cases.data[type.first + child].name : held->host->fields.data[type.first + child].name) ? child : there;
            }
            if (at < form.child_count && there == UINT32_MAX)
            {
                _say(held, "this host has no ");
                _say(held, what);
                _say(held, " `");
                _say(held, own);
                _say(held, "`");
                return false;
            }
            core::string_view_t other = cases ? held->host->cases.data[type.first + at].name : held->host->fields.data[type.first + at].name;
            bool besides = true;
            for (uint32_t child = at; child < form.child_count; child++)
            {
                besides = besides && !core::equal(other, _child_name(held, form, child));
            }
            if (besides)
            {
                _say(held, "this host has a ");
                _say(held, what);
                _say(held, " more, `");
                _say(held, other);
                _say(held, "`");
                return false;
            }
            _say(held, own);
            _say(held, " is its ");
            _say(held, what);
            _say_numbers(held, " ", at + 1, there + 1);
            return false;
        }

        // An enum's definition: its integer, its cases and their values.
        static bool _same_enumeration(_held_t *held, const bytecode::text_form_t &form, const type_t &type)
        {
            if (form.operand != static_cast<uint32_t>(type.scalar))
            {
                _begin(held, type.name);
                _say(held, "its cases are ");
                _say(held, bytecode::type_name(static_cast<bytecode::type_t>(form.operand)));
                _say(held, ", and ");
                _say(held, bytecode::type_name(type.scalar));
                _say(held, " in this host");
                return false;
            }
            if (!_same_names(held, form, type, "case"))
            {
                return false;
            }
            for (uint32_t child = 0; child < form.child_count; child++)
            {
                const bytecode::text_child_t &row = bytecode::text_child(held->program, form.first_child + child);
                uint64_t value = uint64_t{row.value_high} << 32 | row.value_low;
                const case_t &found = held->host->cases.data[type.first + child];
                if (value != found.value)
                {
                    _begin(held, type.name);
                    _say(held, found.name);
                    _say(held, " is ");
                    _say_scalar(held, type.scalar, value);
                    _say(held, ", and ");
                    _say_scalar(held, type.scalar, found.value);
                    _say(held, " in this host");
                    return false;
                }
            }
            return true;
        }

        // A value type's definition: its fields, their types and where they stand, its size and its alignment.
        static bool _same_structure(_held_t *held, const bytecode::text_form_t &form, const type_t &type)
        {
            if (!_same_names(held, form, type, "field"))
            {
                return false;
            }
            for (uint32_t child = 0; child < form.child_count; child++)
            {
                const field_t &field = held->host->fields.data[type.first + child];
                uint32_t own = bytecode::text_child(held->program, form.first_child + child).form;
                bool same = false;
                if (!_same_type(held, own, field.type, &same))
                {
                    return false;
                }
                if (!same)
                {
                    _begin(held, type.name);
                    _say(held, field.name);
                    _say(held, "'s ");
                    _say_types(held, own, field.type);
                    return false;
                }
            }
            core::view_t<const uint32_t> layout = bytecode::declared_layout(held->program, bytecode::record(held->program, form.operand));
            for (uint32_t child = 0; child < form.child_count; child++)
            {
                const field_t &field = held->host->fields.data[type.first + child];
                if (layout.data[bytecode::DECLARED_LAYOUT_WORDS + child] != field.offset)
                {
                    _begin(held, type.name);
                    _say(held, field.name);
                    _say(held, " stands at ");
                    _say_number(held, layout.data[bytecode::DECLARED_LAYOUT_WORDS + child]);
                    _say(held, ", and at ");
                    _say_number(held, field.offset);
                    _say(held, " in this host");
                    return false;
                }
            }
            if (layout.data[0] != type.size)
            {
                _begin(held, type.name);
                _say_numbers(held, "it takes ", layout.data[0], type.size, " bytes");
                return false;
            }
            if (layout.data[1] != type.alignment)
            {
                _begin(held, type.name);
                _say(held, "it is aligned to ");
                _say_number(held, layout.data[1]);
                _say(held, ", and to ");
                _say_number(held, type.alignment);
                _say(held, " in this host");
                return false;
            }
            return true;
        }

        static const char *_kind_said(type_kind_t kind)
        {
            return kind == type_kind_t::enumeration ? "an enum" : kind == type_kind_t::handle ? "a handle" : "a struct";
        }

        static bool _same_used_type(_held_t *held, uint32_t index)
        {
            const bytecode::text_form_t &form = bytecode::text_form(held->program, index);
            core::string_view_t name = bytecode::text_name(held->program, form.name_first, form.name_length);
            uint32_t found = find_type(held->host, name);
            if (found == UINT32_MAX)
            {
                _begin(held, name);
                _say(held, "this host declares no such type");
                return false;
            }
            const type_t &type = held->host->types.data[found];
            // The verifier lists an enum's, a handle's and a struct's form alone (`host_type`).
            type_kind_t own = form.kind == bytecode::text_kind_t::enumeration ? type_kind_t::enumeration : form.kind == bytecode::text_kind_t::handle ? type_kind_t::handle : type_kind_t::structure;
            if (own != type.kind)
            {
                _begin(held, name);
                _say(held, _kind_said(own));
                _say(held, ", and ");
                _say(held, _kind_said(type.kind));
                _say(held, " in this host");
                return false;
            }
            return own == type_kind_t::handle || (own == type_kind_t::enumeration ? _same_enumeration(held, form, type) : _same_structure(held, form, type));
        }

        // ---- a constant ---------------------------------------------------------------------------------------------

        // A struct constant's value whole into `bytes`, its record's size and zero: a node's own bytes around its
        // references, then each reference's node in its place (bytecode::memory_constant_t), waiting on `scratch`.
        static bool _whole(const _held_t *held, uint32_t constant, core::array_t<uint8_t> *bytes)
        {
            core::array_t<uint32_t> waiting = {.allocator = held->scratch};
            bool kept = core::push(&waiting, constant) && core::push(&waiting, 0u);
            while (kept && waiting.count > 0)
            {
                uint32_t base = waiting.data[waiting.count - 1];
                bytecode::memory_constant_t node = bytecode::memory_constant(held->program, waiting.data[waiting.count - 2]);
                waiting.count -= 2;
                uint32_t at = 0;   // where the node stands in its record
                uint32_t read = 0; // and in its own bytes
                for (uint32_t reference = 0; reference < node.references.count && kept; reference += 3)
                {
                    const uint32_t *entry = node.references.data + reference;
                    bool zero = entry[1] == bytecode::MEMORY_CONSTANT_ZERO;
                    memcpy(bytes->data + base + at, node.bytes.data + read, entry[0] - at);
                    read += entry[0] - at;
                    at = entry[0] + (zero ? entry[2] : static_cast<uint32_t>(bytecode::record_layout(held->verified, entry[2]).size));
                    kept = zero || (core::push(&waiting, entry[1]) && core::push(&waiting, base + entry[0]));
                }
                memcpy(bytes->data + base + at, node.bytes.data + read, node.bytes.count - read);
            }
            core::destroy(&waiting);
            return kept;
        }

        // An enum's case of a value: `.low`, or the value where no case has it.
        static void _say_case(_held_t *held, const bytecode::text_form_t &form, uint64_t value)
        {
            for (uint32_t child = 0; child < form.child_count; child++)
            {
                const bytecode::text_child_t &row = bytecode::text_child(held->program, form.first_child + child);
                if ((uint64_t{row.value_high} << 32 | row.value_low) == value)
                {
                    _say(held, ".");
                    _say(held, _child_name(held, form, child));
                    return;
                }
            }
            _say_scalar(held, static_cast<bytecode::type_t>(form.operand), value);
        }

        // Where two values of one type first differ, at `byte`: the path to the field or the element there, then the
        // two where it ends at a number or an enum's case. `position.x is 1.0, and 2.0 in this host`.
        static void _say_values(_held_t *held, uint32_t index, const uint8_t *own, const uint8_t *host, uint32_t byte)
        {
            uint32_t base = 0;
            const char *before = "";
            for (;;)
            {
                const bytecode::text_form_t &form = bytecode::text_form(held->program, index);
                if (form.kind == bytecode::text_kind_t::structure || form.kind == bytecode::text_kind_t::vector)
                {
                    // The last field that begins at or before the byte, which is in it, since no field's end is
                    // followed by anything but zeros.
                    uint32_t child = 0;
                    while (child + 1 < form.child_count && base + bytecode::field_offset(held->verified, form.operand, child + 1) <= byte)
                    {
                        child++;
                    }
                    core::string_view_t name = _child_name(held, form, child);
                    if (name.length > 0)
                    {
                        _say(held, before);
                        _say(held, name);
                    }
                    else if (form.child_count <= 4 && bytecode::text_form(held->program, bytecode::text_child(held->program, form.first_child + child).form).kind == bytecode::text_kind_t::scalar)
                    {
                        _say(held, before);
                        _say(held, core::slice(core::text("xyzw"), child, child + 1));
                    }
                    else
                    {
                        _say(held, "[");
                        _say_number(held, child);
                        _say(held, "]");
                    }
                    base += bytecode::field_offset(held->verified, form.operand, child);
                    index = bytecode::text_child(held->program, form.first_child + child).form;
                    before = ".";
                    continue;
                }
                if (form.kind == bytecode::text_kind_t::fixed)
                {
                    uint32_t element = bytecode::text_child(held->program, form.first_child).form;
                    uint32_t length = bytecode::record(held->program, form.operand).length;
                    uint32_t size = static_cast<uint32_t>(bytecode::record_layout(held->verified, form.operand).size) / (length == 0 ? 1 : length);
                    uint32_t at = (byte - base) / size;
                    _say(held, "[");
                    _say_number(held, at);
                    _say(held, "]");
                    base += at * size;
                    index = element;
                    before = ".";
                    continue;
                }
                if (form.kind == bytecode::text_kind_t::scalar || form.kind == bytecode::text_kind_t::enumeration)
                {
                    bytecode::type_t type = static_cast<bytecode::type_t>(form.operand);
                    uint64_t values[2] = {scalar_in(own + base, type), scalar_in(host + base, type)};
                    _say(held, " is ");
                    for (uint32_t side = 0; side < 2; side++)
                    {
                        _say(held, side == 0 ? "" : ", and ");
                        if (form.kind == bytecode::text_kind_t::enumeration)
                        {
                            _say_case(held, form, values[side]);
                        }
                        else
                        {
                            _say_scalar(held, type, values[side]);
                        }
                    }
                    _say(held, " in this host");
                    return;
                }
                // An optional's value or its absence, or a string, an array or a map.
                _say(held, base == 0 && before[0] == '\0' ? "its value is another in this host" : " is another in this host");
                return;
            }
        }

        // A constant's value, its type the host's already.
        static bool _same_value(_held_t *held, const bytecode::host_constant_t &used, const constant_t &constant)
        {
            const bytecode::text_form_t &form = bytecode::text_form(held->program, used.form);
            if (form.kind == bytecode::text_kind_t::scalar || form.kind == bytecode::text_kind_t::enumeration)
            {
                uint64_t value = used.value;
                if (form.kind == bytecode::text_kind_t::enumeration)
                {
                    const bytecode::text_child_t &row = bytecode::text_child(held->program, form.first_child + static_cast<uint32_t>(used.value));
                    value = uint64_t{row.value_high} << 32 | row.value_low;
                }
                if (value == constant.bits)
                {
                    return true;
                }
                _begin(held, used.name);
                if (form.kind == bytecode::text_kind_t::enumeration)
                {
                    _say_case(held, form, value);
                    _say(held, ", and ");
                    _say_case(held, form, constant.bits);
                }
                else
                {
                    _say_scalar(held, static_cast<bytecode::type_t>(form.operand), value);
                    _say(held, ", and ");
                    _say_scalar(held, static_cast<bytecode::type_t>(form.operand), constant.bits);
                }
                _say(held, " in this host");
                return false;
            }
            if (form.kind == bytecode::text_kind_t::string)
            {
                const bytecode::string_header_t *string = bytecode::string(held->verified, static_cast<uint32_t>(used.value));
                core::string_view_t text = {.data = reinterpret_cast<const char *>(string + 1), .length = string->length};
                if (core::equal(text, constant.text))
                {
                    return true;
                }
                _begin(held, used.name);
                _say_quoted(held, text);
                _say(held, ", and ");
                _say_quoted(held, constant.text);
                _say(held, " in this host");
                return false;
            }
            core::array_t<uint8_t> bytes = {.allocator = held->scratch};
            uint32_t size = static_cast<uint32_t>(bytecode::record_layout(held->verified, form.operand).size);
            PYCO_SCRIPT_ASSERT(constant.bytes.count == size, "a host's constant its type's size, which the program's is");
            bool kept = core::resize(&bytes, size) && _whole(held, static_cast<uint32_t>(used.value), &bytes);
            uint32_t at = 0;
            while (kept && at < size && bytes.data[at] == constant.bytes.data[at])
            {
                at++;
            }
            if (kept && at < size)
            {
                _begin(held, used.name);
                _say_values(held, used.form, bytes.data, constant.bytes.data, at);
            }
            core::destroy(&bytes);
            held->refused = held->refused || !kept;
            return kept && at == size;
        }

        static bool _same_used_constant(_held_t *held, uint32_t index)
        {
            const bytecode::host_constant_t used = bytecode::host_constant(held->program, index);
            uint32_t found = find_constant(held->host, used.name);
            if (found == UINT32_MAX)
            {
                _begin(held, used.name);
                _say(held, "this host declares no such constant");
                return false;
            }
            const constant_t &constant = held->host->constants.data[found];
            bool same = false;
            if (!_same_type(held, used.form, constant.type, &same))
            {
                return false;
            }
            if (!same)
            {
                _begin(held, used.name);
                _say(held, "its ");
                _say_types(held, used.form, constant.type);
                return false;
            }
            return _same_value(held, used, constant);
        }

        // ---- a function ---------------------------------------------------------------------------------------------

        // A type a signature has, as a script writes it: `int or test.level` among them, which has no name of its own.
        static void _say_signed(_held_t *held, uint32_t index)
        {
            const bytecode::text_form_t &form = bytecode::text_form(held->program, index);
            if (form.kind != bytecode::text_kind_t::result)
            {
                _say_form(held, index);
                return;
            }
            for (uint32_t part = 0; part < 2; part++)
            {
                const bytecode::text_form_t &payload = bytecode::text_form(held->program, bytecode::text_child(held->program, form.first_child + part).form);
                _say(held, part == 0 ? "" : " or ");
                _say_form(held, bytecode::text_child(held->program, payload.first_child).form);
            }
        }

        // Where a function the program calls stands in the host, `test.object.` or `test.`, and its own name.
        static core::string_view_t _scope_of(const _held_t *held, const bytecode::host_function_t &called)
        {
            if (called.type_form == bytecode::NO_TYPE_FORM)
            {
                return called.module;
            }
            const bytecode::text_form_t &type = bytecode::text_form(held->program, called.type_form);
            return bytecode::text_name(held->program, type.name_first, type.name_length);
        }

        // A property's `set` is `value=` in the program alone.
        static void _begin_function(_held_t *held, const bytecode::host_function_t &called)
        {
            bool sets = called.name.data[called.name.length - 1] == '=';
            _say(held, _scope_of(held, called));
            _say(held, ".");
            _say(held, core::string_view_t{.data = called.name.data, .length = called.name.length - (sets ? 1 : 0)});
            _say(held, sets ? "'s `set`: " : ": ");
        }

        // The traps of one side that the other's function does not name: the first is said.
        static bool _same_traps(_held_t *held, const bytecode::host_function_t &called, const function_t &function)
        {
            for (uint32_t at = 0; at < called.traps.count + function.trap_count; at++)
            {
                bool own = at < called.traps.count;
                bool both = false;
                const bytecode::host_trap_t used = own ? bytecode::host_trap(held->program, called.traps.data[at]) : bytecode::host_trap_t{};
                const trap_t *declared = own ? nullptr : &held->host->traps.data[held->host->raised.data[function.first_trap + at - called.traps.count]];
                for (uint32_t other = 0; other < (own ? function.trap_count : called.traps.count) && !both; other++)
                {
                    const bytecode::host_trap_t named = own ? used : bytecode::host_trap(held->program, called.traps.data[other]);
                    const trap_t &row = own ? held->host->traps.data[held->host->raised.data[function.first_trap + other]] : *declared;
                    both = core::equal(named.name, row.name) && core::equal(named.module, held->host->modules.data[row.module].path);
                }
                if (!both)
                {
                    _begin_function(held, called);
                    _say(held, "it may raise `");
                    _say(held, own ? used.whole : held->host->modules.data[declared->module].path);
                    if (!own)
                    {
                        _say(held, ".");
                        _say(held, declared->name);
                    }
                    _say(held, own ? "`, and may not in this host" : "` in this host, and might not when the program was compiled");
                    return false;
                }
            }
            return true;
        }

        static bool _same_used_function(_held_t *held, uint32_t index)
        {
            const bytecode::host_function_t called = bytecode::host_function(held->program, index);
            const bytecode::signature_t taken = bytecode::signature(held->program, called.signature);
            uint32_t found = find_function(held->host, _scope_of(held, called), called.type_form != bytecode::NO_TYPE_FORM, called.name, held->scratch, &held->refused);
            if (found == UINT32_MAX)
            {
                _begin_function(held, called);
                _say(held, "this host declares no such function");
                return false;
            }
            const function_t &function = held->host->functions.data[found];
            bool same = called.forms.count == function.parameter_count + function.result_count;
            for (uint32_t at = 0; at < called.forms.count && same; at++)
            {
                bool parameter = at < function.parameter_count;
                uint32_t type = parameter ? held->host->parameters.data[function.first_parameter + at].type : held->host->results.data[function.first_result + at - function.parameter_count];
                same = (!parameter || taken.modes.data[at] == held->host->parameters.data[function.first_parameter + at].mode) && _same_type(held, called.forms.data[at], type, &same) && same;
            }
            if (held->refused)
            {
                return false;
            }
            if (!same)
            {
                // The program's by its forms, a result's among them the first past its parameters, whose addresses the
                // signature lists last.
                uint32_t records = 0;
                for (uint32_t slot = 0; slot < taken.slots.count; slot++)
                {
                    records += taken.slots.data[slot].kind == bytecode::slot_kind_t::result ? 1 : 0;
                }
                uint32_t parameters = taken.parameters.count - records;
                uint32_t results = called.forms.count - parameters;
                _begin_function(held, called);
                _say(held, "it is `function(");
                for (uint32_t at = 0; at < called.forms.count; at++)
                {
                    _say(held, at == parameters ? (results > 1 ? ") (" : ") ") : at == 0 ? "" : ", ");
                    _say(held, at < parameters ? _passed(taken.modes.data[at]) : "");
                    _say_signed(held, called.forms.data[at]);
                }
                _say(held, results == 1 ? "`, and `" : ")`, and `");
                held->refused = held->refused || !append_signature(held->difference, held->host, found);
                _say(held, "` in this host");
                return false;
            }
            if (called.effect != function.effect)
            {
                _begin_function(held, called);
                _say(held, "its effect is `");
                _say(held, bytecode::host_effect_name(called.effect));
                _say(held, "`, and `");
                _say(held, bytecode::host_effect_name(function.effect));
                _say(held, "` in this host");
                return false;
            }
            return _same_traps(held, called, function);
        }

        // Each type of the host's that `form` and `type`, one type to both, are made of, its form kept by its name:
        // a value of it is what a function may have to make, an array of a struct's field's type included. Each type is
        // gone into once, so a struct that names another many times costs its fields.
        static bool _keep_forms(bytecode::verified_program_t *program, const declarations_t *declarations, uint32_t form, uint32_t type, core::array_t<uint32_t> *pairs)
        {
            const bytecode::program_t *block = bytecode::program(program);
            core::clear(pairs);
            bool kept = core::push(pairs, form) && core::push(pairs, type);
            while (kept && pairs->count > 0)
            {
                uint32_t number = pairs->data[pairs->count - 1];
                uint32_t own = pairs->data[pairs->count - 2];
                pairs->count -= 2;
                const type_t &host = declarations->types.data[number];
                uint64_t known = bytecode::name_hash(host.name);
                if (bytecode::host_type_form(program, known) != bytecode::NO_TYPE_FORM)
                {
                    continue;
                }
                kept = bytecode::set_host_type_form(program, known, own);
                const bytecode::text_form_t shown = bytecode::text_form(block, own);
                bool structure = host.kind == type_kind_t::structure;
                for (uint32_t child = 0; structure && child < shown.child_count && kept; child++)
                {
                    kept = core::push(pairs, bytecode::text_child(block, shown.first_child + child).form) && core::push(pairs, declarations->fields.data[host.first + child].type);
                }
                const uint32_t parts[2] = {host.element, host.value};
                bool pair = host.kind == type_kind_t::map || host.kind == type_kind_t::result;
                bool made = pair || host.kind == type_kind_t::optional || host.kind == type_kind_t::fixed || host.kind == type_kind_t::array || host.kind == type_kind_t::span;
                for (uint32_t part = 0; made && part < (pair ? 2u : 1u) && kept; part++)
                {
                    uint32_t child = bytecode::text_child(block, shown.first_child + part).form;
                    child = host.kind == type_kind_t::result ? bytecode::text_child(block, bytecode::text_form(block, child).first_child).form : child; // a payload's one value
                    kept = core::push(pairs, child) && core::push(pairs, parts[part]);
                }
            }
            return kept;
        }

        bool give_functions(bytecode::verified_program_t *program, const declarations_t *declarations, const allocator_t *scratch)
        {
            const bytecode::program_t *block = bytecode::program(program);
            uint32_t functions = bytecode::host_function_count(block);
            bool refused = false;
            bytecode::forget_host(program);
            core::array_t<uint32_t> pairs = {.allocator = scratch};
            for (uint32_t index = 0; index < functions && !refused; index++)
            {
                const bytecode::host_function_t called = bytecode::host_function(block, index);
                bool member = called.type_form != bytecode::NO_TYPE_FORM;
                const bytecode::text_form_t type = member ? bytecode::text_form(block, called.type_form) : bytecode::text_form_t{};
                uint32_t found = find_function(declarations, member ? bytecode::text_name(block, type.name_first, type.name_length) : called.module, member, called.name, scratch, &refused);
                if (found != UINT32_MAX)
                {
                    const function_t &function = declarations->functions.data[found];
                    bytecode::set_host_function(program, index, function.called, function.function_data);
                    for (uint32_t at = 0; at < called.forms.count && !refused; at++)
                    {
                        uint32_t taken = at < function.parameter_count ? declarations->parameters.data[function.first_parameter + at].type : declarations->results.data[function.first_result + at - function.parameter_count];
                        core::string_view_t name = at < function.parameter_count ? declarations->parameters.data[function.first_parameter + at].name : core::string_view_t{};
                        refused = !_keep_forms(program, declarations, called.forms.data[at], taken, &pairs) || !bytecode::keep_host_name(program, name);
                    }
                }
            }
            core::destroy(&pairs);
            // The names of the types its functions make values of, for a breach that says which one it was.
            for (uint32_t at = 0; at < declarations->asked.count && functions > 0 && !refused; at++)
            {
                const asked_t &asked = declarations->asked.data[at];
                core::string_view_t name = declarations->types.data[asked.type].name;
                bool alike = asked.other != UINT32_MAX;
                uint32_t form = alike ? bytecode::TWO_TYPE_FORMS : bytecode::host_type_form(program, bytecode::name_hash(name));
                refused = !bytecode::keep_asked_type(program, asked.hash, name) || (alike && !bytecode::keep_asked_type(program, 0, declarations->types.data[asked.other].name)) ||
                          (form != bytecode::NO_TYPE_FORM && !bytecode::set_host_type_form(program, asked.hash, form));
            }
            PYCO_SCRIPT_ASSERT(refused || bytecode::host_functions_given(program), "a program held to a host has each function it calls there");
            return !refused;
        }

        held_t held_against(const bytecode::verified_program_t *program, const declarations_t *declarations, const allocator_t *scratch, core::string_builder_t *difference)
        {
            _held_t held = {.verified = program, .program = bytecode::program(program), .host = declarations, .scratch = scratch, .difference = difference, .refused = false};
            // The types first, so a constant's value is read only where its type is the host's.
            bool same = true;
            for (uint32_t index = 0; index < bytecode::host_type_count(held.program) && same; index++)
            {
                same = _same_used_type(&held, bytecode::host_type(held.program, index));
            }
            for (uint32_t index = 0; index < bytecode::host_constant_count(held.program) && same; index++)
            {
                same = _same_used_constant(&held, index);
            }
            for (uint32_t index = 0; index < bytecode::host_function_count(held.program) && same; index++)
            {
                same = _same_used_function(&held, index);
            }
            return held.refused ? held_t::refused : same ? held_t::alike : held_t::different;
        }
    } // namespace host
} // namespace pyco_script
