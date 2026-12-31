// semantic/semantic_dump.cpp - the model as text (semantic.h, plans/003 04 K6), for golden tests: the program's
// symbols, then each file's tree as syntax::dump writes it with what the checker learned of each node after its range,
// then the status. Everything comes out in id order or source order, so the dump is the same on every run (V13).
//
//   symbols
//     #57 constant LIMIT main.pyco 3:1-3:6 : untyped integer = 21 used 1
//   module main
//   file main.pyco
//   (module 1:1-4:1
//     (definition 3:1-3:12
//       (name LIMIT 3:1-3:6 -> #57 LIMIT)
//       (integer 21 3:10-3:12 : untyped integer = 21)))
//   status compiled

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        struct _semantic_dump_t
        {
            const model_t *model;
            const program_t *program;
            const source::registry_t *registry;
            const core::interner_t *interner;
            uint32_t file;
        };

        static bool _position(core::string_builder_t *out, const source::registry_t *registry, source::range_t range)
        {
            source::position_t start = source::position(registry, range.start);
            source::position_t end = source::position(registry, range.end);
            return core::append_unsigned(out, start.line) && core::append_byte(out, ':') && core::append_unsigned(out, start.column) && core::append_byte(out, '-') && core::append_unsigned(out, end.line) &&
                   core::append_byte(out, ':') && core::append_unsigned(out, end.column);
        }

        // An exact integer in decimal: its magnitude taken apart in base 10^19, the most significant part first.
        static bool _append_exact(core::string_builder_t *out, const core::exact_integer_t &value)
        {
            constexpr uint64_t BASE = 10000000000000000000ull;
            uint64_t parts[3] = {};
            uint32_t count = 0;
            core::exact_integer_t rest = core::exact_integer(value.magnitude, false);
            core::exact_integer_t base = core::exact_from_unsigned(BASE);
            do
            {
                parts[count++] = core::remainder(rest, base).magnitude.low;
                rest = core::divide(rest, base);
            } while (!core::is_zero(rest) && count < 3);
            bool written = !value.negative || core::append_byte(out, '-');
            written = written && core::append_unsigned(out, parts[count - 1]);
            for (uint32_t index = count - 1; index-- > 0 && written;)
            {
                written = core::append_unsigned(out, parts[index], {.base = 10, .width = 19, .zero_pad = true});
            }
            return written;
        }

        static bool _append_scalar(core::string_builder_t *out, const model_t *model, value_t value);

        // Whether a value is a record's: a struct's, an enum's with payloads (005/03 R9), an optional's or a result's
        // (005/04 R8).
        static bool _record_value(const model_t *model, value_t value)
        {
            type_t type = constant(model, value).type;
            return is_structure(&model->types, type) || (is_enumeration(&model->types, type) && has_payloads(&model->types, type)) || is_optional(&model->types, type) ||
                   is_result(&model->types, type) || is_math_type(&model->types, type);
        }

        // A record value's members: a struct's fields, an enum's tag and then its case's payload fields, a result's
        // tag and then its case's values, an optional's value and then its presence, or a vector's components.
        static uint32_t _record_members(const model_t *model, value_t value)
        {
            type_t type = constant(model, value).type;
            if (is_math_type(&model->types, type))
            {
                return math_members(&model->types, type); // its components, or a matrix's columns (005/08 R2)
            }
            if (is_structure(&model->types, type))
            {
                return symbol(model, {structure_symbol(&model->types, type)}).field_count;
            }
            if (is_optional(&model->types, type))
            {
                return 2;
            }
            uint64_t tag = constant(model, member(model, value, 0)).bits;
            if (is_result(&model->types, type))
            {
                type_t success = result_success(&model->types, type);
                bool several = tag == RESULT_OK && kind_of(&model->types, success) == type_kind_t::results;
                return 1 + (several ? result_count(&model->types, success) : 1);
            }
            return 1 + symbol(model, {enumeration_symbol(&model->types, type) + 1 + static_cast<uint32_t>(tag)}).field_count;
        }

        // A struct's value, `point { 0, 2 }`, its fields in declaration order by their values alone, a struct field's
        // in braces of its own; an enum's with payloads, `shape { 0, 2.0 }`, its tag and then its payload: on a stack
        // of the value and the next field (K3), whatever the nesting's depth.
        static bool _append_structure(core::string_builder_t *out, const model_t *model, value_t value)
        {
            struct open_t
            {
                value_t value;
                uint32_t next;
            };
            core::array_t<open_t> open = {.allocator = model->allocator};
            bool written = core::push(&open, {.value = value, .next = 0});
            while (written && open.count > 0)
            {
                open_t &top = open.data[open.count - 1];
                const constant_t &shown = constant(model, top.value);
                uint32_t fields = _record_members(model, top.value);
                if (top.next == 0)
                {
                    written = append_type_name(out, &model->types, shown.type) && core::append(out, core::text(" {"));
                }
                if (written && top.next == fields)
                {
                    written = core::append(out, fields == 0 ? core::text("}") : core::text(" }"));
                    open.count--;
                    continue;
                }
                value_t field = member(model, top.value, top.next);
                written = written && core::append(out, top.next == 0 ? core::text(" ") : core::text(", "));
                top.next++;
                if (written && _record_value(model, field))
                {
                    written = core::push(&open, {.value = field, .next = 0});
                }
                else
                {
                    written = written && _append_scalar(out, model, field);
                }
            }
            core::destroy(&open);
            return written;
        }

        bool append_constant(core::string_builder_t *out, const model_t *model, value_t value)
        {
            if (_record_value(model, value))
            {
                return _append_structure(out, model, value);
            }
            return _append_scalar(out, model, value);
        }

        static bool _append_scalar(core::string_builder_t *out, const model_t *model, value_t value)
        {
            const constant_t &shown = constant(model, value);
            type_t type = shown.type;
            if (same(type, TYPE_UNTYPED_INTEGER))
            {
                return _append_exact(out, shown.integer);
            }
            if (same(type, TYPE_UNTYPED_FLOAT))
            {
                return core::append_float(out, shown.as_float32) && core::append(out, core::text(" | ")) && core::append_float(out, shown.as_float64);
            }
            if (same(type, TYPE_BOOL))
            {
                return core::append(out, shown.bits ? core::text("true") : core::text("false"));
            }
            if (same(type, TYPE_STRING))
            {
                // Its quoted literal, as the text form writes a string inside a value (10).
                return core::append_byte(out, '"') && core::append_escaped(out, string_constant(model, value)) && core::append_byte(out, '"');
            }
            if (same(type, TYPE_FLOAT32))
            {
                return core::append_float(out, core::float32_of(static_cast<uint32_t>(shown.bits)));
            }
            if (same(type, TYPE_FLOAT64))
            {
                return core::append_float(out, core::float64_of(shown.bits));
            }
            if (is_signed(&model->types, type))
            {
                return core::append_integer(out, static_cast<int64_t>(shown.bits));
            }
            return core::append_unsigned(out, shown.bits);
        }

        static core::string_view_t _kind_name(symbol_kind_t kind)
        {
            switch (kind)
            {
            case symbol_kind_t::none:
                return core::text("none");
            case symbol_kind_t::constant:
                return core::text("constant");
            case symbol_kind_t::function:
                return core::text("function");
            case symbol_kind_t::parameter:
                return core::text("parameter");
            case symbol_kind_t::module_declaration:
                return core::text("module_declaration");
            case symbol_kind_t::unreadable_definition:
                return core::text("unreadable_definition");
            case symbol_kind_t::unsupported_definition:
                return core::text("unsupported_definition");
            case symbol_kind_t::structure:
                return core::text("structure");
            case symbol_kind_t::field:
                return core::text("field");
            case symbol_kind_t::method:
                return core::text("method");
            case symbol_kind_t::property:
                return core::text("property");
            case symbol_kind_t::alias:
                return core::text("alias");
            case symbol_kind_t::distinct_type:
                return core::text("distinct");
            case symbol_kind_t::enumeration:
                return core::text("enum");
            case symbol_kind_t::enum_case:
                return core::text("case");
            case symbol_kind_t::built_in_type:
                return core::text("built_in_type");
            case symbol_kind_t::built_in_function:
                return core::text("built_in_function");
            case symbol_kind_t::unsupported_built_in:
                return core::text("unsupported_built_in");
            case symbol_kind_t::span_type:
                return core::text("span_type");
            case symbol_kind_t::optional_type:
                return core::text("optional_type");
            case symbol_kind_t::module_name:
                return core::text("module_name");
            case symbol_kind_t::imported_name:
                return core::text("imported_name");
            case symbol_kind_t::local:
                return core::text("local");
            case symbol_kind_t::local_constant:
                return core::text("local_constant");
            case symbol_kind_t::length:
                return core::text("length");
            case symbol_kind_t::annotation_argument:
                return core::text("annotation_argument");
            case symbol_kind_t::loop_variable:
                return core::text("loop_variable");
            case symbol_kind_t::binding:
                return core::text("binding");
            case symbol_kind_t::label:
                return core::text("label");
            case symbol_kind_t::constraint:
                return core::text("constraint");
            case symbol_kind_t::generic_type:
                return core::text("generic_type");
            case symbol_kind_t::type_parameter:
                return core::text("type_parameter");
            case symbol_kind_t::capture:
                return core::text("capture");
            case symbol_kind_t::interface_type:
                return core::text("interface");
            case symbol_kind_t::member:
                return core::text("member");
            }
            return {};
        }

        static core::string_view_t _resolution_name(resolution_t resolution)
        {
            switch (resolution)
            {
            case resolution_t::none:
                return {};
            case resolution_t::conversion:
                return core::text("conversion");
            case resolution_t::vector_make:
                return core::text("vector_make");
            case resolution_t::vector_component:
                return core::text("vector_component");
            case resolution_t::vector_swizzle:
                return core::text("vector_swizzle");
            case resolution_t::built_in_call:
                return core::text("built_in_call");
            case resolution_t::type_argument:
                return core::text("type_argument");
            case resolution_t::limit:
                return core::text("limit");
            case resolution_t::export_name:
                return core::text("export_name");
            case resolution_t::method_call:
                return core::text("method_call");
            case resolution_t::call:
                return core::text("call");
            case resolution_t::call_through:
                return core::text("call_through");
            case resolution_t::case_value:
                return core::text("case_value");
            case resolution_t::string_length:
                return core::text("string_length");
            case resolution_t::string_byte:
                return core::text("string_byte");
            case resolution_t::string_find:
                return core::text("string_find");
            case resolution_t::string_contains:
                return core::text("string_contains");
            case resolution_t::string_starts_with:
                return core::text("string_starts_with");
            case resolution_t::string_ends_with:
                return core::text("string_ends_with");
            case resolution_t::string_trim:
                return core::text("string_trim");
            case resolution_t::string_split:
                return core::text("string_split");
            case resolution_t::array_length:
                return core::text("array_length");
            case resolution_t::array_push:
                return core::text("array_push");
            case resolution_t::array_pop:
                return core::text("array_pop");
            case resolution_t::array_last:
                return core::text("array_last");
            case resolution_t::array_insert:
                return core::text("array_insert");
            case resolution_t::array_remove:
                return core::text("array_remove");
            case resolution_t::array_clear:
                return core::text("array_clear");
            case resolution_t::array_reserve:
                return core::text("array_reserve");
            case resolution_t::array_contains:
                return core::text("array_contains");
            case resolution_t::array_index_of:
                return core::text("array_index_of");
            case resolution_t::array_sort:
                return core::text("array_sort");
            case resolution_t::array_sort_by:
                return core::text("array_sort_by");
            case resolution_t::array_reversed:
                return core::text("array_reversed");
            case resolution_t::array_sum:
                return core::text("array_sum");
            case resolution_t::array_least:
                return core::text("array_least");
            case resolution_t::array_greatest:
                return core::text("array_greatest");
            case resolution_t::array_fill:
                return core::text("array_fill");
            case resolution_t::array_swap:
                return core::text("array_swap");
            case resolution_t::fixed_walk_in_place:
                return core::text("fixed_walk_in_place");
            case resolution_t::held_beside_write:
                return core::text("held_beside_write");
            case resolution_t::map_length:
                return core::text("map_length");
            case resolution_t::map_contains:
                return core::text("map_contains");
            case resolution_t::map_remove:
                return core::text("map_remove");
            case resolution_t::map_clear:
                return core::text("map_clear");
            case resolution_t::map_keys:
                return core::text("map_keys");
            case resolution_t::map_values:
                return core::text("map_values");
            }
            return {};
        }

        static bool _symbol_reference(core::string_builder_t *out, const _semantic_dump_t *dump, symbol_t referenced)
        {
            const symbol_row_t &row = symbol(dump->model, referenced);
            return core::append_byte(out, '#') && core::append_unsigned(out, referenced._value) && core::append_byte(out, ' ') && core::append(out, core::text_of(dump->interner, row.name));
        }

        static bool _annotate(void *user_data, uint32_t node, core::string_builder_t *out)
        {
            const _semantic_dump_t *dump = static_cast<const _semantic_dump_t *>(user_data);
            symbol_t referenced = symbol_of(dump->model, dump->file, node);
            type_t type = type_of(dump->model, dump->file, node);
            value_t value = value_of(dump->model, dump->file, node);
            resolution_t resolution = resolution_of(dump->model, dump->file, node);
            bool written = true;
            if (referenced._value != 0)
            {
                written = core::append(out, core::text(" -> ")) && _symbol_reference(out, dump, referenced);
            }
            if (written && type._value != 0)
            {
                written = core::append(out, core::text(" : ")) && append_type_name(out, &dump->model->types, type);
            }
            if (written && value._value != 0)
            {
                written = core::append(out, core::text(" = ")) && append_constant(out, dump->model, value);
            }
            if (written && resolution != resolution_t::none)
            {
                written = core::append(out, core::text(" ~ ")) && core::append(out, _resolution_name(resolution));
            }
            value_t prefix = prefix_of(dump->model, dump->file, node);
            if (written && prefix._value != 0)
            {
                written = core::append(out, core::text(" prefix = ")) && append_constant(out, dump->model, prefix);
            }
            type_t cast = cast_of(dump->model, dump->file, node);
            if (written && !same(cast, TYPE_NONE))
            {
                written = core::append(out, core::text(" from ")) && append_type_name(out, &dump->model->types, cast);
            }
            return written;
        }

        bool dump(const model_t *model, const program_t *program, const source::registry_t *registry, const core::interner_t *interner, core::string_builder_t *out)
        {
            _semantic_dump_t state = {.model = model, .program = program, .registry = registry, .interner = interner, .file = 0};
            bool written = core::append(out, core::text("symbols\n"));
            for (uint32_t index = model->first_declared; index < model->symbols.count && written; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                const syntax::tree_t *tree = core::at(&program->files, place_of(row).file);
                written = core::append(out, core::text("  #")) && core::append_unsigned(out, index) && core::append_byte(out, ' ') && core::append(out, _kind_name(row.kind)) && core::append_byte(out, ' ') &&
                          core::append(out, core::text_of(interner, row.name)) && core::append_byte(out, ' ') && core::append(out, source::file(registry, tree->file).path) && core::append_byte(out, ' ') &&
                          _position(out, registry, syntax::range(tree, place_of(row).name_node));
                // What an import's name reaches: a module, or a definition of one.
                if (written && row.kind == symbol_kind_t::module_name && !(row.flags & SYMBOL_ERRONEOUS))
                {
                    written = core::append(out, core::text(" -> module ")) && core::append(out, core::at(&program->modules, row.target_module).path);
                }
                if (written && (row.kind == symbol_kind_t::imported_name || row.kind == symbol_kind_t::field) && row.target._value != 0)
                {
                    written = core::append(out, core::text(" -> #")) && core::append_unsigned(out, row.target._value);
                }
                if (written && row.kind == symbol_kind_t::structure)
                {
                    written = core::append(out, core::text(" fields ")) && core::append_unsigned(out, row.field_count);
                }
                if (written && row.type._value != 0)
                {
                    written = core::append(out, core::text(" : ")) && append_type_name(out, &model->types, row.type);
                }
                if (written && row.kind == symbol_kind_t::parameter && row.mode != parameter_mode_t::value)
                {
                    written = core::append(out, row.mode == parameter_mode_t::reference ? core::text(" by &") : core::text(" by &mutable"));
                }
                if (written && row.value._value != 0)
                {
                    written = core::append(out, core::text(" = ")) && append_constant(out, model, row.value);
                }
                if (written && row.feature != feature_t::none)
                {
                    written = core::append(out, core::text(" unsupported ")) && core::append(out, feature_name(row.feature));
                }
                if (written && (row.flags & SYMBOL_EXPORTED))
                {
                    written = core::append(out, core::text(" exported"));
                }
                if (written && (row.flags & SYMBOL_ERRONEOUS))
                {
                    written = core::append(out, core::text(" erroneous"));
                }
                if (written && row.uses != 0)
                {
                    written = core::append(out, core::text(" used ")) && core::append_unsigned(out, row.uses);
                }
                if (written && row.writes != 0)
                {
                    written = core::append(out, core::text(" written ")) && core::append_unsigned(out, row.writes);
                }
                written = written && core::append_byte(out, '\n');
            }
            for (uint32_t module = 0; module < program->modules.count && written; module++)
            {
                const module_t &shown = core::at(&program->modules, module);
                if (shown.kind != module_kind_t::script)
                {
                    continue; // no file of its own to show
                }
                written = core::append(out, core::text("module ")) && core::append(out, shown.path) && core::append_byte(out, '\n');
                for (uint32_t file = shown.first_file; file < shown.first_file + shown.file_count && written; file++)
                {
                    const syntax::tree_t *tree = core::at(&program->files, file);
                    state.file = file;
                    written = core::append(out, core::text("file ")) && core::append(out, source::file(registry, tree->file).path) && core::append_byte(out, '\n') &&
                              syntax::dump(tree, registry, out, {.annotate = _annotate, .user_data = &state});
                }
            }
            if (!written)
            {
                return false;
            }
            switch (model->status)
            {
            case status_t::compiled:
                return core::append(out, core::text("status compiled\n"));
            case status_t::failed:
                return core::append(out, core::text("status failed\n"));
            case status_t::faulted:
                return core::append(out, core::text("status faulted\n"));
            case status_t::unsupported:
            {
                const syntax::tree_t *tree = core::at(&program->files, model->feature_file);
                return core::append(out, core::text("status unsupported ")) && core::append(out, feature_name(model->feature)) && core::append_byte(out, ' ') && core::append(out, source::file(registry, tree->file).path) &&
                       core::append_byte(out, ' ') && _position(out, registry, model->feature_range) && core::append_byte(out, '\n');
            }
            }
            return false;
        }
    } // namespace semantic
} // namespace pyco_script
