// api/reflection.cpp - what a program declares, read in place for its host (20 "Reflection", plans/007-boundary 05-3):
// the block's listing by the public header's types, each type by its name's hash, which `type_of` gives too. Nothing
// here allocates or writes, so any number of threads read one program.

#include "api.h"

namespace pyco_script
{
    static_assert(static_cast<uint32_t>(declared_t::function) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::function) && static_cast<uint32_t>(declared_t::method) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::method) &&
                      static_cast<uint32_t>(declared_t::constant) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::constant) && static_cast<uint32_t>(declared_t::structure) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::structure) &&
                      static_cast<uint32_t>(declared_t::enumeration) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::enumeration) && static_cast<uint32_t>(declared_t::interface) == 1 + static_cast<uint32_t>(bytecode::declared_kind_t::interface) &&
                      static_cast<uint32_t>(declared_t::type) == bytecode::DECLARED_KIND_COUNT,
                  "the header's kinds are the block's, after none");
    static_assert(static_cast<uint32_t>(member_kind_t::field) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::field) && static_cast<uint32_t>(member_kind_t::enum_case) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::enum_case) &&
                      static_cast<uint32_t>(member_kind_t::payload_field) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::payload_field) && static_cast<uint32_t>(member_kind_t::parameter) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::parameter) &&
                      static_cast<uint32_t>(member_kind_t::result) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::result) && static_cast<uint32_t>(member_kind_t::member) == 1 + static_cast<uint32_t>(bytecode::member_kind_t::member) &&
                      static_cast<uint32_t>(member_kind_t::type_parameter) == bytecode::MEMBER_KIND_COUNT,
                  "and its members'");
    static_assert(static_cast<uint32_t>(parameter_mode_t::reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::reference) && static_cast<uint32_t>(parameter_mode_t::mutable_reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference), "and its modes");

    // ---- types ------------------------------------------------------------------------------------------------------

    static host_type_t _type_of_form(const program_t *program, uint32_t form)
    {
        return {._name = form == bytecode::NOT_LISTED ? 0 : bytecode::form_type_kept(&program->verified, form).type};
    }

    // The form a type names, or NOT_LISTED.
    static uint32_t _form_of(const program_t *program, host_type_t type)
    {
        const uint32_t form = program == nullptr ? bytecode::NO_TYPE_FORM : bytecode::host_type_form(&program->verified, type._name);
        return form == bytecode::NO_TYPE_FORM || form == bytecode::TWO_TYPE_FORMS ? bytecode::NOT_LISTED : form;
    }

    static value_type_t _scalar_of(uint32_t type)
    {
        return type < bytecode::TYPE_COUNT ? static_cast<value_type_t>(type + 1) : value_type_t::none; // the header's types are the bytecode's, one on
    }

    static type_kind_t _type_kind(bytecode::text_kind_t kind)
    {
        switch (kind)
        {
        case bytecode::text_kind_t::scalar:
            return type_kind_t::scalar;
        case bytecode::text_kind_t::string:
            return type_kind_t::string;
        case bytecode::text_kind_t::structure:
            return type_kind_t::structure;
        case bytecode::text_kind_t::enumeration:
        case bytecode::text_kind_t::cases:
            return type_kind_t::enumeration;
        case bytecode::text_kind_t::optional:
            return type_kind_t::optional;
        case bytecode::text_kind_t::result:
            return type_kind_t::result;
        case bytecode::text_kind_t::distinct:
            return type_kind_t::distinct;
        case bytecode::text_kind_t::array:
            return type_kind_t::array;
        case bytecode::text_kind_t::fixed:
            return type_kind_t::fixed_array;
        case bytecode::text_kind_t::map:
            return type_kind_t::map;
        case bytecode::text_kind_t::span:
            return type_kind_t::span;
        case bytecode::text_kind_t::vector:
            return type_kind_t::vector;
        case bytecode::text_kind_t::handle:
            return type_kind_t::handle;
        case bytecode::text_kind_t::interface:
            return type_kind_t::interface;
        case bytecode::text_kind_t::function:
            return type_kind_t::function;
        case bytecode::text_kind_t::payload:
            return type_kind_t::none; // no type of a script's
        }
        return type_kind_t::none;
    }

    type_info_t type_info(const program_t *program, host_type_t type)
    {
        type_info_t info = {};
        const uint32_t form = _form_of(program, type);
        if (form == bytecode::NOT_LISTED)
        {
            return info;
        }
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::text_form_t &shown = bytecode::text_form(block, form);
        const uint32_t held = bytecode::form_type(block, form);
        const bytecode::layout_t layout = held < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(held)) : bytecode::record_layout(&program->verified, held - bytecode::RECORD_BASE);
        info.name = api::text(bytecode::form_type_name(&program->verified, form));
        info.kind = _type_kind(shown.kind);
        const bool placed = shown.kind != bytecode::text_kind_t::function; // a function value is never in memory (20)
        info.size = placed ? static_cast<uint32_t>(layout.size) : 0;
        info.alignment = placed ? layout.alignment : 0;
        info.has_default = api::has_default(program, form);
        info.zero_is_default = info.has_default && api::is_zero_default(program, form);
        switch (shown.kind)
        {
        case bytecode::text_kind_t::scalar:
        case bytecode::text_kind_t::enumeration:
            info.scalar = _scalar_of(shown.operand);
            break;
        case bytecode::text_kind_t::distinct:
            info.parts[0] = _type_of_form(program, shown.operand);
            break;
        case bytecode::text_kind_t::fixed:
            info.length = bytecode::fixed_shape(&program->verified, shown.operand).length;
            info.parts[0] = _type_of_form(program, bytecode::text_child(block, shown.first_child).form);
            break;
        case bytecode::text_kind_t::vector:
        {
            // Its components, or a matrix's columns.
            const uint32_t component = bytecode::text_child(block, shown.first_child).form;
            const bool number = bytecode::text_form(block, component).kind == bytecode::text_kind_t::scalar;
            info.length = shown.child_count;
            info.scalar = _scalar_of(bytecode::text_form(block, number ? component : bytecode::text_child(block, bytecode::text_form(block, component).first_child).form).operand);
            info.parts[0] = number ? host_type_t{} : _type_of_form(program, component);
            break;
        }
        case bytecode::text_kind_t::array:
        case bytecode::text_kind_t::span:
        case bytecode::text_kind_t::optional:
            info.parts[0] = _type_of_form(program, bytecode::text_child(block, shown.first_child).form);
            break;
        case bytecode::text_kind_t::map:
            info.parts[0] = _type_of_form(program, bytecode::text_child(block, shown.first_child).form);
            info.parts[1] = _type_of_form(program, bytecode::text_child(block, shown.first_child + 1).form);
            break;
        case bytecode::text_kind_t::result:
        {
            // Its two payloads, the success's one value or none or several, the error's always one.
            const bytecode::text_form_t &success = bytecode::text_form(block, bytecode::text_child(block, shown.first_child).form);
            const bytecode::text_form_t &error = bytecode::text_form(block, bytecode::text_child(block, shown.first_child + 1).form);
            info.parts[0] = success.child_count == 1 ? _type_of_form(program, bytecode::text_child(block, success.first_child).form) : host_type_t{};
            info.parts[1] = _type_of_form(program, bytecode::text_child(block, error.first_child).form);
            break;
        }
        case bytecode::text_kind_t::string:
        case bytecode::text_kind_t::structure:
        case bytecode::text_kind_t::cases:
        case bytecode::text_kind_t::payload:
        case bytecode::text_kind_t::handle:
        case bytecode::text_kind_t::interface:
        case bytecode::text_kind_t::function:
            break;
        }
        return info;
    }

    // ---- declarations -----------------------------------------------------------------------------------------------

    static text_t _listed_text(const bytecode::program_t *block, bytecode::text_place_t place)
    {
        return place.length == 0 ? text_t{} : api::text(bytecode::declared_text(block, place));
    }

    uint32_t declaration_count(const program_t *program)
    {
        return program == nullptr ? 0 : bytecode::declaration_count(bytecode::program(&program->verified));
    }

    // The module a declaration is of, by halves of their first ones, rising.
    static text_t _module_of(const bytecode::program_t *block, uint32_t index)
    {
        uint32_t low = 0;
        uint32_t high = bytecode::declared_module_count(block);
        while (high - low > 1)
        {
            const uint32_t middle = low + (high - low) / 2;
            low = bytecode::declared_module(block, middle).first <= index ? middle : low;
            high = low == middle ? high : middle;
        }
        // One that declares nothing begins where the next does, which `low` is the last of.
        return _listed_text(block, bytecode::declared_module(block, low).path);
    }

    declaration_t declaration_at(const program_t *program, uint32_t index)
    {
        if (index >= declaration_count(program))
        {
            return {};
        }
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::declaration_t row = bytecode::declaration(block, index);
        const bool called = row.kind == bytecode::declared_kind_t::function || row.kind == bytecode::declared_kind_t::method;
        return {.name = _listed_text(block, row.name),
                .module = _module_of(block, index),
                .documentation = _listed_text(block, row.origin == bytecode::NOT_LISTED ? row.documentation : bytecode::declaration(block, row.origin).documentation),
                .kind = static_cast<declared_t>(static_cast<uint32_t>(row.kind) + 1),
                .exported = (row.flags & bytecode::DECLARED_EXPORTED) != 0,
                .entry = called && row.held != bytecode::NOT_LISTED,
                .generic = (row.flags & bytecode::DECLARED_GENERIC) != 0,
                .instance = (row.flags & bytecode::DECLARED_INSTANCE) != 0,
                .type = _type_of_form(program, row.form),
                .member_count = row.member_count,
                ._index = index + 1};
    }

    // A declaration's row, one of this program's; false for none.
    static bool _declared(const program_t *program, const declaration_t &declaration, bytecode::declaration_t *row)
    {
        if (declaration._index == 0 || declaration._index > declaration_count(program))
        {
            return false;
        }
        *row = bytecode::declaration(bytecode::program(&program->verified), declaration._index - 1);
        return true;
    }

    declaration_t declaration_of(const program_t *program, host_type_t type)
    {
        const uint32_t form = _form_of(program, type);
        const uint32_t index = form == bytecode::NOT_LISTED ? form : bytecode::form_type_kept(&program->verified, form).declaration;
        return index == bytecode::NOT_LISTED ? declaration_t{} : declaration_at(program, index);
    }

    position_t declared_at(const program_t *program, const declaration_t &declaration)
    {
        bytecode::declaration_t row = {};
        if (!_declared(program, declaration, &row))
        {
            return {};
        }
        const bytecode::program_t *block = bytecode::program(&program->verified);
        return api::shown_position(block, bytecode::declared_place(block, declaration._index - 1));
    }

    const void *value_of(const program_t *program, const declaration_t &declaration)
    {
        bytecode::declaration_t row = {};
        const bool held = _declared(program, declaration, &row) && row.kind == bytecode::declared_kind_t::constant && row.held != bytecode::NOT_LISTED;
        return held ? bytecode::array_elements(&program->verified, row.held) : nullptr;
    }

    // ---- members ----------------------------------------------------------------------------------------------------

    // Where a field stands in a value of `form`, a struct's, or a payload's from the start of its enum's, whose
    // `which`-th case it is of.
    static uint32_t _field_offset(const program_t *program, uint32_t form, uint32_t which, uint32_t field, bool payload)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::text_form_t &shown = bytecode::text_form(block, form);
        if (!payload)
        {
            return bytecode::field_offset(&program->verified, shown.operand, field);
        }
        const bytecode::text_form_t &held = bytecode::text_form(block, bytecode::text_child(block, shown.first_child + which).form);
        return bytecode::field_offset(&program->verified, shown.operand, which) + bytecode::field_offset(&program->verified, held.operand, field);
    }

    static member_t _member(const program_t *program, uint32_t index, uint32_t noted, uint32_t offset)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::member_t row = bytecode::member(block, index);
        return {.name = _listed_text(block, row.name),
                .written = _listed_text(block, row.written),
                .documentation = _listed_text(block, bytecode::member(block, noted).documentation),
                .kind = static_cast<member_kind_t>(static_cast<uint32_t>(row.kind) + 1),
                .type = _type_of_form(program, row.form),
                .offset = offset,
                .value = row.value,
                .mode = static_cast<parameter_mode_t>(row.mode),
                .member_count = row.member_count,
                ._index = index + 1,
                ._noted = noted + 1};
    }

    // The declaration a member is of, by halves: the last whose members begin at it or before.
    static uint32_t _holder(const bytecode::program_t *block, uint32_t member)
    {
        uint32_t low = 0;
        uint32_t high = bytecode::declaration_count(block);
        while (high - low > 1)
        {
            const uint32_t middle = low + (high - low) / 2;
            low = bytecode::declaration(block, middle).first_member <= member ? middle : low;
            high = low == middle ? high : middle;
        }
        return low;
    }

    member_t member_at(const program_t *program, const declaration_t &declaration, uint32_t index)
    {
        bytecode::declaration_t row = {};
        if (!_declared(program, declaration, &row) || index >= row.member_count)
        {
            return {};
        }
        const bytecode::program_t *block = bytecode::program(&program->verified);
        // An instance's are read beside its generic's, which stand after that one's type parameters.
        uint32_t noted = row.first_member + index;
        if (row.origin != bytecode::NOT_LISTED)
        {
            const bytecode::declaration_t origin = bytecode::declaration(block, row.origin);
            noted = origin.first_member + (origin.member_count - row.member_count) + index;
        }
        const bool field = row.kind == bytecode::declared_kind_t::structure && row.form != bytecode::NOT_LISTED;
        return _member(program, row.first_member + index, noted, field ? _field_offset(program, row.form, 0, index, false) : 0);
    }

    member_t member_at(const program_t *program, const member_t &member, uint32_t index)
    {
        const bytecode::program_t *block = program == nullptr ? nullptr : bytecode::program(&program->verified);
        if (block == nullptr || member._index == 0 || member._index > bytecode::member_count(block) || member._noted == 0 || member._noted > bytecode::member_count(block))
        {
            return {};
        }
        const bytecode::member_t row = bytecode::member(block, member._index - 1);
        if (index >= row.member_count)
        {
            return {};
        }
        uint32_t offset = 0;
        if (row.kind == bytecode::member_kind_t::enum_case)
        {
            const bytecode::declaration_t holder = bytecode::declaration(block, _holder(block, member._index - 1));
            offset = holder.form == bytecode::NOT_LISTED ? 0 : _field_offset(program, holder.form, member._index - 1 - holder.first_member, index, true);
        }
        return _member(program, row.first_member + index, bytecode::member(block, member._noted - 1).first_member + index, offset);
    }

    // ---- annotations ------------------------------------------------------------------------------------------------

    // The run of a declaration's or a member's annotations, an instance's its generic's; empty for none.
    struct _noted_t
    {
        uint32_t first;
        uint32_t count;
    };

    static _noted_t _notes(const program_t *program, const declaration_t &declaration)
    {
        bytecode::declaration_t row = {};
        if (!_declared(program, declaration, &row))
        {
            return {};
        }
        row = row.origin == bytecode::NOT_LISTED ? row : bytecode::declaration(bytecode::program(&program->verified), row.origin);
        return {.first = row.first_annotation, .count = row.annotation_count};
    }

    static _noted_t _notes(const program_t *program, const member_t &member)
    {
        if (program == nullptr || member._noted == 0 || member._noted > bytecode::member_count(bytecode::program(&program->verified)))
        {
            return {};
        }
        const bytecode::member_t row = bytecode::member(bytecode::program(&program->verified), member._noted - 1);
        return {.first = row.first_annotation, .count = row.annotation_count};
    }

    static annotation_t _annotation(const program_t *program, uint32_t index)
    {
        const bytecode::program_t *block = bytecode::program(&program->verified);
        const bytecode::annotation_t row = bytecode::annotation(block, index);
        annotation_t made = {.name = _listed_text(block, row.name), .values = nullptr, .size = 0};
        if (row.array != bytecode::NOT_LISTED)
        {
            made.size = static_cast<uint32_t>(bytecode::record_layout(&program->verified, bytecode::array_constant(block, row.array).element - bytecode::RECORD_BASE).size);
            made.values = bytecode::array_elements(&program->verified, row.array) + uint64_t{made.size} * row.element;
        }
        return made;
    }

    static annotation_t _named(const program_t *program, const _noted_t &notes, const char *name, uint32_t which)
    {
        for (uint32_t at = 0; name != nullptr && at < notes.count; at++)
        {
            const annotation_t found = _annotation(program, notes.first + at);
            if (core::equal({.data = found.name.data, .length = found.name.length}, core::text(name)) && which-- == 0)
            {
                return found;
            }
        }
        return {};
    }

    uint32_t annotation_count(const program_t *program, const declaration_t &declaration)
    {
        return _notes(program, declaration).count;
    }

    uint32_t annotation_count(const program_t *program, const member_t &member)
    {
        return _notes(program, member).count;
    }

    annotation_t annotation_at(const program_t *program, const declaration_t &declaration, uint32_t index)
    {
        const _noted_t notes = _notes(program, declaration);
        return index < notes.count ? _annotation(program, notes.first + index) : annotation_t{};
    }

    annotation_t annotation_at(const program_t *program, const member_t &member, uint32_t index)
    {
        const _noted_t notes = _notes(program, member);
        return index < notes.count ? _annotation(program, notes.first + index) : annotation_t{};
    }

    annotation_t annotation_named(const program_t *program, const declaration_t &declaration, const char *name, uint32_t which)
    {
        return _named(program, _notes(program, declaration), name, which);
    }

    annotation_t annotation_named(const program_t *program, const member_t &member, const char *name, uint32_t which)
    {
        return _named(program, _notes(program, member), name, which);
    }
} // namespace pyco_script
