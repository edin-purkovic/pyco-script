// ir/ir.cpp - the IR's types, traps and operation table (ir.h, operations.inc), and a program's lifetime.

#include "ir.h"

#include <string.h>

namespace pyco_script
{
    namespace ir
    {
        // ---- types --------------------------------------------------------------------------------------------------

        static const char *const TYPE_NAMES[] = {"none", "bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64"};
        static_assert(PYCO_SCRIPT_COUNT_OF(TYPE_NAMES) == TYPE_COUNT, "a name for each type (AQ470's class)");
        static const uint32_t BIT_WIDTHS[] = {0, 8, 8, 16, 32, 64, 8, 16, 32, 64, 32, 64};
        static_assert(PYCO_SCRIPT_COUNT_OF(BIT_WIDTHS) == TYPE_COUNT, "a width for each type (AQ470's class)");

        bool is_scalar(type_t type)
        {
            return type._value >= TYPE_BOOL._value && type._value <= TYPE_FLOAT64._value;
        }

        bool is_structure(type_t type)
        {
            return type._value >= TYPE_COUNT;
        }

        bool is_integer(type_t type)
        {
            return type._value >= TYPE_INT8._value && type._value <= TYPE_UINT64._value;
        }

        bool is_signed(type_t type)
        {
            return type._value >= TYPE_INT8._value && type._value <= TYPE_INT64._value;
        }

        bool is_float(type_t type)
        {
            return same(type, TYPE_FLOAT32) || same(type, TYPE_FLOAT64);
        }

        uint32_t bit_width(type_t type)
        {
            return type._value < TYPE_COUNT ? BIT_WIDTHS[type._value] : 0;
        }

        core::scalar_kind_t scalar_kind(type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_scalar(type), "a scalar type");
            // The scalar types follow core's kinds' order, from bool on.
            return static_cast<core::scalar_kind_t>(type._value - TYPE_BOOL._value);
        }

        static_assert(static_cast<uint32_t>(core::scalar_kind_t::float64) == TYPE_FLOAT64._value - TYPE_BOOL._value, "the IR's scalar types follow core's kinds");
        static_assert(static_cast<uint32_t>(core::scalar_kind_t::uint8) == TYPE_UINT8._value - TYPE_BOOL._value, "the IR's scalar types follow core's kinds");

        core::string_view_t type_name(type_t type)
        {
            return core::text(type._value < TYPE_COUNT ? TYPE_NAMES[type._value] : "?");
        }

        type_t type_of(semantic::type_t type)
        {
            // The checker's scalar handles follow the IR's, one place on.
            static_assert(semantic::TYPE_FLOAT64._value - semantic::TYPE_BOOL._value == TYPE_FLOAT64._value - TYPE_BOOL._value, "the checker's scalar types follow the IR's");
            // A scalar's handle, by its range: the builder lowers a distinct type to its representation first (005/02
            // R6), so no other handle is a scalar's.
            if (type._value < semantic::TYPE_BOOL._value || type._value > semantic::TYPE_FLOAT64._value)
            {
                return TYPE_NONE;
            }
            return {type._value - semantic::TYPE_BOOL._value + TYPE_BOOL._value};
        }

        // ---- traps --------------------------------------------------------------------------------------------------

        static const char *const TRAP_NAMES[] = {"none", "integer_overflow", "division_by_zero", "shift_out_of_range", "conversion_out_of_range", "assertion_failed", "budget_exhausted", "stack_overflow", "out_of_memory", "none_unwrapped", "failure_unwrapped", "index_out_of_bounds", "string_boundary", "array_empty", "empty_separator", "invalid_step", "negative_count", "empty_interface", "host_trap", "host_breach", "no_host"};
        static_assert(PYCO_SCRIPT_COUNT_OF(TRAP_NAMES) == TRAP_COUNT, "a name for each trap (AQ470's class)");

        core::string_view_t trap_name(trap_t trap)
        {
            uint32_t index = static_cast<uint32_t>(trap);
            return core::text(index < PYCO_SCRIPT_COUNT_OF(TRAP_NAMES) ? TRAP_NAMES[index] : "?");
        }

        trap_t trap_of(core::scalar_trap_t trap)
        {
            switch (trap)
            {
            case core::scalar_trap_t::none:
                return trap_t::none;
            case core::scalar_trap_t::integer_overflow:
                return trap_t::integer_overflow;
            case core::scalar_trap_t::division_by_zero:
                return trap_t::division_by_zero;
            case core::scalar_trap_t::shift_out_of_range:
                return trap_t::shift_out_of_range;
            case core::scalar_trap_t::conversion_out_of_range:
                return trap_t::conversion_out_of_range;
            }
            PYCO_SCRIPT_ASSERT(false, "a scalar trap");
            return trap_t::none;
        }

        // ---- operations ---------------------------------------------------------------------------------------------

        // The table's last column names one of core's operations, or `none`, which is none of them.
        namespace _evaluations
        {
            using enum core::operation_t;
            constexpr core::operation_t none = static_cast<core::operation_t>(UINT32_MAX);
        } // namespace _evaluations

        static const operation_info_t OPERATIONS[] = {
#define PYCO_SCRIPT_OPERATION(name, dump_name, form, operand_types, traps, evaluated, destination) {core::text(dump_name), form_t::form, operand_types_t::operand_types, traps, _evaluations::evaluated != _evaluations::none, _evaluations::evaluated, destination_t::destination},
#include "operations.inc"
#undef PYCO_SCRIPT_OPERATION
        };

        const operation_info_t &operation_info(opcode_t opcode)
        {
            uint32_t index = static_cast<uint32_t>(opcode);
            PYCO_SCRIPT_ASSERT(index < PYCO_SCRIPT_COUNT_OF(OPERATIONS), "an opcode");
            return OPERATIONS[index];
        }

        core::operation_t tested_operation(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::add_overflows:
                return core::operation_t::add;
            case opcode_t::subtract_overflows:
                return core::operation_t::subtract;
            case opcode_t::multiply_overflows:
                return core::operation_t::multiply;
            case opcode_t::convert_fits:
                return core::operation_t::convert;
            default:
                PYCO_SCRIPT_ASSERT(false, "an overflow or a fit test");
                return core::operation_t::add;
            }
        }

        uint32_t opcode_count()
        {
            return PYCO_SCRIPT_COUNT_OF(OPERATIONS);
        }

        bool is_terminator(opcode_t opcode)
        {
            switch (operation_info(opcode).form)
            {
            case form_t::jump:
            case form_t::branch:
            case form_t::switch_branch:
            case form_t::return_values:
            case form_t::trap:
            case form_t::trap_message:
                return true;
            default:
                return false;
            }
        }

        bool is_call(form_t form)
        {
            return form == form_t::call || form == form_t::call_indirect || form == form_t::member_call || form == form_t::host_call;
        }

        bool has_effect(opcode_t opcode)
        {
            const operation_info_t &info = operation_info(opcode);
            return info.traps != 0 || info.form == form_t::step || info.form == form_t::call || info.form == form_t::store || info.form == form_t::copy || info.form == form_t::copy_constant || info.form == form_t::zero || info.form == form_t::make_case || info.form == form_t::make_case_of || info.form == form_t::unpack_case || info.form == form_t::append || info.form == form_t::join || info.form == form_t::slice || info.form == form_t::move || info.form == form_t::text || info.form == form_t::find || info.form == form_t::trim ||
                   info.form == form_t::array_store || info.form == form_t::array_push || info.form == form_t::array_pop || info.form == form_t::array_slice || info.form == form_t::array_record_load ||
                   info.form == form_t::array_record_store || info.form == form_t::array_record_push || info.form == form_t::array_record_pop || info.form == form_t::array_split || info.form == form_t::fixed_store ||
                   info.form == form_t::fixed_record_load || info.form == form_t::fixed_record_store || info.form == form_t::fixed_fill || info.form == form_t::fixed_record_fill ||
                   info.form == form_t::fixed_slice || info.form == form_t::array_call || info.form == form_t::element_reference || info.form == form_t::map_call ||
                   info.form == form_t::span_call || (info.form == form_t::vector_call && opcode != opcode_t::vector_equal) ||
                   // A function value's make writes its slot, which only a callee may read; a call through one calls
                   // (006/01 R14).
                   info.form == form_t::function_make || info.form == form_t::call_indirect ||
                   // An interface value's make writes its slot and may refuse its block; a member call calls (006/02
                   // R12).
                   info.form == form_t::interface_make || info.form == form_t::member_call;
        }

        type_t scalar_payload(const program_t *program, type_t type, uint64_t which)
        {
            if (!is_structure(type))
            {
                return TYPE_NONE;
            }
            const structure_t &made = structure(program, type);
            type_t payload = TYPE_NONE;
            if (made.kind == structure_kind_t::optional)
            {
                payload = which == OPTIONAL_SOME ? optional_payload(type) : TYPE_NONE;
            }
            else if (made.kind == structure_kind_t::enumeration)
            {
                payload = which < CASES_IN_PLACE && which + 1 < made.field_count ? program->fields.data[made.first_field + 1 + which] : TYPE_NONE;
            }
            if (!is_structure(payload) || structure(program, payload).field_count != 1)
            {
                return TYPE_NONE;
            }
            const type_t field = program->fields.data[structure(program, payload).first_field];
            return is_scalar(field) ? field : TYPE_NONE;
        }

        // A specifier's fields, each at a place of its own: its width's 16 bits, its precision's 16 above them, then
        // its `0`, whether it has a width and a precision, and its letter's two bits.
        uint64_t pack_specifier(const core::format_specifier_t &specifier)
        {
            PYCO_SCRIPT_ASSERT(specifier.width <= core::FORMAT_FIELD_MAXIMUM && specifier.precision <= core::FORMAT_FIELD_MAXIMUM, "a specifier within E9921's limit");
            return uint64_t{specifier.width} | uint64_t{specifier.precision} << 16 | uint64_t{specifier.zero_pad} << 32 | uint64_t{specifier.has_width} << 33 | uint64_t{specifier.has_precision} << 34 |
                   uint64_t{static_cast<uint32_t>(specifier.letter)} << 35;
        }

        core::format_specifier_t unpack_specifier(uint64_t packed)
        {
            return {.zero_pad = ((packed >> 32) & 1) != 0,
                    .has_width = ((packed >> 33) & 1) != 0,
                    .has_precision = ((packed >> 34) & 1) != 0,
                    .letter = static_cast<core::specifier_letter_t>((packed >> 35) & 3),
                    .width = static_cast<uint32_t>(packed & 0xFFFF),
                    .precision = static_cast<uint32_t>((packed >> 16) & 0xFFFF),
                    .padding_end = 0,
                    .precision_end = 0};
        }

        // Whether `to` holds every value of the integer type `from`: the same signedness and at least its width, or
        // an unsigned type into a wider signed one.
        static bool _holds(type_t to, type_t from)
        {
            if (is_signed(to) == is_signed(from))
            {
                return bit_width(to) >= bit_width(from);
            }
            return is_signed(to) && bit_width(to) > bit_width(from);
        }

        bool converts(opcode_t opcode, type_t from, type_t to)
        {
            if (!is_scalar(from) || !is_scalar(to) || same(from, to))
            {
                return false; // the same type is the value itself, which builds nothing
            }
            switch (opcode)
            {
            case opcode_t::convert:
                // 03's table where nothing traps: a bool to a number, an integer to one that holds it or to a float,
                // and a float to the other float.
                if (same(to, TYPE_BOOL))
                {
                    return false;
                }
                if (same(from, TYPE_BOOL) || (is_integer(from) && is_float(to)) || (is_float(from) && is_float(to)))
                {
                    return true;
                }
                return is_integer(from) && is_integer(to) && _holds(to, from);
            case opcode_t::convert_checked:
                // Where it may trap: an integer to one that may not hold it, and a float to an integer.
                return is_integer(to) && ((is_integer(from) && !_holds(to, from)) || is_float(from));
            case opcode_t::saturating_convert:
                // To an integer from an integer or a float, or float64 to float32 (03 "Deliberate conversions").
                return (is_integer(to) && (is_integer(from) || is_float(from))) || (same(to, TYPE_FLOAT32) && same(from, TYPE_FLOAT64));
            case opcode_t::wrapping_convert:
                return is_integer(to) && is_integer(from);
            case opcode_t::bit_cast:
                return !same(to, TYPE_BOOL) && !same(from, TYPE_BOOL) && bit_width(to) == bit_width(from);
            default:
                return false;
            }
        }

        // ---- programs -----------------------------------------------------------------------------------------------

        uint32_t inlined_levels(const function_t *function, uint32_t inlined)
        {
            uint32_t levels = 0;
            for (uint32_t at = inlined; at != 0; at = function->inlined.data[at].around)
            {
                levels++;
            }
            return levels;
        }

        uint32_t reported_in(const program_t *program, uint32_t index, uint32_t inlined, source::range_t *range)
        {
            const function_t *function = &program->functions.data[index];
            uint32_t at = inlined;
            while (at != 0 && program->functions.data[function->inlined.data[at].callee].no_source)
            {
                *range = function->inlined.data[at].range;
                at = function->inlined.data[at].around;
            }
            return at == 0 ? index : function->inlined.data[at].callee;
        }

        void _empty_body(function_t *function, const allocator_t *allocator, uint64_t map_seed)
        {
            function->values = {.allocator = allocator};
            function->blocks = {.allocator = allocator};
            function->instructions = {.allocator = allocator};
            function->operands = {.allocator = allocator};
            function->edges = {.allocator = allocator};
            function->arguments = {.allocator = allocator};
            function->regions = {.allocator = allocator};
            function->slots = {.allocator = allocator};
            function->accesses = {.allocator = allocator};
            function->path = {.allocator = allocator};
            function->inlined = {.allocator = allocator};
            function->_constants = {.allocator = allocator, .seed = map_seed};
        }

        bool copy_function(function_t *to, const function_t *from, const allocator_t *allocator)
        {
            *to = *from;
            _empty_body(to, allocator, 0);
            bool kept = core::resize(&to->values, from->values.count) && core::resize(&to->blocks, from->blocks.count) && core::resize(&to->instructions, from->instructions.count) &&
                        core::resize(&to->operands, from->operands.count) && core::resize(&to->edges, from->edges.count) && core::resize(&to->arguments, from->arguments.count) &&
                        core::resize(&to->regions, from->regions.count) && core::resize(&to->slots, from->slots.count) && core::resize(&to->accesses, from->accesses.count) &&
                        core::resize(&to->path, from->path.count) && core::resize(&to->inlined, from->inlined.count);
            if (!kept)
            {
                _destroy_body(to);
                return false;
            }
            memcpy(to->values.data, from->values.data, sizeof(value_row_t) * from->values.count);
            memcpy(to->blocks.data, from->blocks.data, sizeof(block_t) * from->blocks.count);
            memcpy(to->instructions.data, from->instructions.data, sizeof(instruction_t) * from->instructions.count);
            memcpy(to->operands.data, from->operands.data, sizeof(value_t) * from->operands.count);
            memcpy(to->edges.data, from->edges.data, sizeof(edge_t) * from->edges.count);
            memcpy(to->arguments.data, from->arguments.data, sizeof(value_t) * from->arguments.count);
            memcpy(to->regions.data, from->regions.data, sizeof(region_t) * from->regions.count);
            memcpy(to->slots.data, from->slots.data, sizeof(slot_t) * from->slots.count);
            memcpy(to->accesses.data, from->accesses.data, sizeof(access_t) * from->accesses.count);
            memcpy(to->path.data, from->path.data, sizeof(uint32_t) * from->path.count);
            memcpy(to->inlined.data, from->inlined.data, sizeof(inlined_t) * from->inlined.count);
            return true;
        }

        void _destroy_body(function_t *function)
        {
            core::destroy(&function->values);
            core::destroy(&function->blocks);
            core::destroy(&function->instructions);
            core::destroy(&function->operands);
            core::destroy(&function->edges);
            core::destroy(&function->arguments);
            core::destroy(&function->regions);
            core::destroy(&function->slots);
            core::destroy(&function->accesses);
            core::destroy(&function->path);
            core::destroy(&function->inlined);
            core::destroy(&function->_constants);
        }

        void destroy(program_t *program)
        {
            core::destroy(&program->signatures);
            core::destroy(&program->members);
            core::destroy(&program->method_tables);
            core::destroy(&program->method_table_functions);
            core::destroy(&program->names);
            core::destroy(&program->_by_captures);
            core::destroy(&program->_by_made);
            core::destroy(&program->_by_host);
            core::destroy(&program->_by_wrap);
            core::destroy(&program->_by_table);
            core::destroy(&program->_by_built_in);
            for (uint32_t index = 0; index < program->functions.count; index++)
            {
                _destroy_body(&program->functions.data[index]);
            }
            core::destroy(&program->functions);
            core::destroy(&program->types);
            core::destroy(&program->modes);
            core::destroy(&program->module_paths);
            core::destroy(&program->_file_modules);
            core::destroy(&program->_path_firsts);
            core::destroy(&program->_by_symbol);
            core::destroy(&program->structures);
            core::destroy(&program->equatable);
            core::destroy(&program->fields);
            core::destroy(&program->field_leaves);
            core::destroy(&program->layout_words);
            core::destroy(&program->host_types);
            core::destroy(&program->host_constants);
            core::destroy(&program->host_functions);
            core::destroy(&program->host_function_texts);
            core::destroy(&program->entry_texts);
            core::destroy(&program->type_defaults);
            bytecode::destroy(&program->listing);
            core::destroy(&program->root_path);
            core::destroy(&program->host_function_traps);
            core::destroy(&program->host_traps);
            core::destroy(&program->host_names);
            core::destroy(&program->constants);
            core::destroy(&program->leaves);
            core::destroy(&program->constant_references);
            core::destroy(&program->strings);
            core::destroy(&program->string_bytes);
            core::destroy(&program->_by_structure);
            core::destroy(&program->_by_constant);
            core::destroy(&program->_by_array);
            core::destroy(&program->_by_map);
            core::destroy(&program->_past_tables);
            core::destroy(&program->_visited);
            core::destroy(&program->_by_string);
            core::destroy(&program->arrays);
            core::destroy(&program->maps);
            core::destroy(&program->_by_optional);
            core::destroy(&program->text_types);
            core::destroy(&program->text_children);
            core::destroy(&program->text_names);
            core::destroy(&program->_by_text);
            core::destroy(&program->_formats);
        }

        const text_type_t &text_type(const program_t *program, uint32_t index)
        {
            return core::at(&program->text_types, index);
        }

        const text_child_t &text_child(const program_t *program, const text_type_t &type, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < type.child_count, "a child of the text type");
            return core::at(&program->text_children, type.first_child + index);
        }

        core::string_view_t text_name(const program_t *program, uint32_t first, uint32_t length)
        {
            PYCO_SCRIPT_ASSERT(uint64_t{first} + length <= program->text_names.count, "a text name of the program");
            return {.data = program->text_names.data + first, .length = length};
        }

        type_t type_in(const program_t *program, semantic::type_t type)
        {
            const uint32_t *found = core::find(&program->_by_structure, type._value);
            return found ? type_t{*found} : type_of(type);
        }

        const structure_t &structure(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_structure(type), "a struct type");
            return core::at(&program->structures, type._value - TYPE_COUNT);
        }

        type_t field_type(const program_t *program, type_t type, uint32_t index)
        {
            const structure_t &row = structure(program, type);
            PYCO_SCRIPT_ASSERT(index < row.field_count, "a field of the struct");
            return core::at(&program->fields, row.first_field + index);
        }

        bool is_optional(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::optional;
        }

        bool is_string(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::string;
        }

        bool holds_strings(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).strings;
        }

        bool is_array(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::array;
        }

        type_t array_element(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_array(program, type), "an array's structure");
            return field_type(program, type, 0);
        }

        bool is_map(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::map;
        }

        type_t map_key(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_map(program, type), "a map's structure");
            return field_type(program, type, 0);
        }

        type_t map_value(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_map(program, type), "a map's structure");
            return field_type(program, type, 1);
        }

        bool is_span(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::span;
        }

        bool is_function_value(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::function;
        }

        uint32_t function_value_signature(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_function_value(program, type), "a function value's structure");
            return structure(program, type).signature;
        }

        bool same_signature(const program_t *program, const signature_t &first, const signature_t &second)
        {
            if (first.parameter_count != second.parameter_count || first.result_count != second.result_count || first.write_back_count != second.write_back_count)
            {
                return false;
            }
            for (uint32_t index = 0; index < first.parameter_count + first.result_count; index++)
            {
                if (!same(program->types.data[first.first_type + index], program->types.data[second.first_type + index]))
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < first.parameter_count; index++)
            {
                if (program->modes.data[first.first_mode + index] != program->modes.data[second.first_mode + index])
                {
                    return false;
                }
            }
            return true;
        }

        grown_t counts(const program_t *program)
        {
            return {.functions = program->functions.count,
                    .structures = program->structures.count,
                    .members = program->members.count,
                    .method_tables = program->method_tables.count,
                    .method_table_functions = program->method_table_functions.count,
                    .constants = program->constants.count,
                    .arrays = program->arrays.count,
                    .maps = program->maps.count,
                    .leaves = program->leaves.count};
        }

        bool equality_marks(const program_t *program, core::array_t<bool> *marks, uint32_t first_structure)
        {
            PYCO_SCRIPT_ASSERT(first_structure <= program->structures.count && (first_structure == 0 || marks->count >= first_structure), "the standing structs' marks made");
            uint32_t count = program->structures.count - first_structure;
            uint32_t base = first_structure;
            core::array_t<uint32_t> first = {.allocator = marks->allocator};
            core::array_t<uint32_t> dependents = {.allocator = marks->allocator};
            core::array_t<uint32_t> queue = {.allocator = marks->allocator};
            // The marks grown geometrically, since a compile's growths each add a few (R19).
            bool kept = core::reserve_grown(marks, uint64_t{base} + count) && core::resize(marks, base + count) && core::resize(&first, count + 1) && core::reserve(&queue, count);
            for (uint32_t index = 0; index <= count && kept; index++)
            {
                first.data[index] = 0;
            }
            // Each struct's dependents, the structs whose fields name it, in CSR form: counted, then placed. A struct
            // past `base` names one before it only as a standing one, whose mark is made.
            for (uint32_t pass = 0; pass < 2 && kept; pass++)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    const structure_t &row = program->structures.data[base + index];
                    for (uint32_t field = 0; field < row.field_count && row.first_field + field < program->fields.count; field++)
                    {
                        type_t type = program->fields.data[row.first_field + field];
                        if (!is_structure(type) || type._value - TYPE_COUNT < base || type._value - TYPE_COUNT >= base + count)
                        {
                            continue;
                        }
                        uint32_t named = type._value - TYPE_COUNT - base;
                        if (pass == 0)
                        {
                            first.data[named + 1]++;
                        }
                        else
                        {
                            dependents.data[first.data[named]++] = index;
                        }
                    }
                }
                if (pass == 0)
                {
                    for (uint32_t index = 0; index < count; index++)
                    {
                        first.data[index + 1] += first.data[index];
                    }
                    kept = core::resize(&dependents, first.data[count]);
                }
                else
                {
                    for (uint32_t index = count; index > 0; index--)
                    {
                        first.data[index] = first.data[index - 1];
                    }
                    first.data[0] = 0;
                }
            }
            for (uint32_t index = 0; index < count && kept; index++)
            {
                const structure_t &row = program->structures.data[base + index];
                bool own = row.kind != structure_kind_t::interface && row.kind != structure_kind_t::function;
                // A standing struct it names that no equality may compare.
                for (uint32_t field = 0; field < row.field_count && row.first_field + field < program->fields.count && own; field++)
                {
                    type_t type = program->fields.data[row.first_field + field];
                    own = !is_structure(type) || type._value - TYPE_COUNT >= base || marks->data[type._value - TYPE_COUNT];
                }
                marks->data[base + index] = own;
                if (!own)
                {
                    queue.data[queue.count++] = index;
                }
            }
            for (uint32_t at = 0; at < queue.count && kept; at++)
            {
                uint32_t named = queue.data[at];
                for (uint32_t dependent = first.data[named]; dependent < first.data[named + 1]; dependent++)
                {
                    uint32_t index = dependents.data[dependent];
                    if (marks->data[base + index])
                    {
                        marks->data[base + index] = false;
                        queue.data[queue.count++] = index;
                    }
                }
            }
            core::destroy(&first);
            core::destroy(&dependents);
            core::destroy(&queue);
            return kept;
        }

        bool is_interface(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::interface;
        }

        const interface_member_t &interface_member(const program_t *program, type_t type, uint32_t member)
        {
            PYCO_SCRIPT_ASSERT(is_interface(program, type) && member < structure(program, type).member_count, "an interface's member");
            return program->members.data[structure(program, type).first_member + member];
        }

        uint32_t captures_slot(const function_t *function)
        {
            for (uint32_t slot = 1; slot < function->slots.count; slot++)
            {
                if (function->slots.data[slot].kind == slot_kind_t::captures)
                {
                    return slot;
                }
            }
            return 0;
        }

        core::string_view_t function_name(const program_t *program, const source::registry_t *registry, const function_t *function)
        {
            if (function->own_name_length > 0)
            {
                return {.data = program->names.data + function->own_name_first, .length = function->own_name_length};
            }
            return source::text(registry, function->name);
        }

        void report_limit(diagnostics::list_t *diagnostics, const program_t *program, const function_t *function, diagnostics::code_t code)
        {
            source::range_t at = function->limited_at;
            bool placed = at.start._value != 0 || at.end._value != 0;
            diagnostics::report(diagnostics, code, placed ? at : function->name);
            if (function->limit_note_length > 0)
            {
                diagnostics::note(diagnostics, {.data = program->names.data + function->limit_note_first, .length = function->limit_note_length});
            }
        }

        type_t captures_type(const program_t *program, semantic::symbol_t function)
        {
            const uint32_t *found = core::find(&program->_by_captures, function._value);
            return found ? type_t{*found} : TYPE_NONE;
        }

        type_t span_element(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_span(program, type), "a span's structure");
            return field_type(program, type, 0);
        }

        bool is_fixed(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::fixed;
        }

        type_t fixed_element(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_fixed(program, type), "a fixed array's structure");
            return field_type(program, type, 0);
        }

        bool is_vector(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::vector;
        }

        type_t vector_component(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_vector(program, type), "a vector's structure");
            return field_type(program, type, 0);
        }

        uint32_t vector_count(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_vector(program, type), "a vector's structure");
            return structure(program, type).field_count;
        }

        bool is_quaternion(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::quaternion;
        }

        bool is_matrix(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::matrix;
        }

        uint32_t matrix_count(const program_t *program, type_t type)
        {
            PYCO_SCRIPT_ASSERT(is_matrix(program, type), "a matrix's structure");
            return structure(program, type).field_count;
        }

        uint32_t math_components(const program_t *program, type_t type)
        {
            if (is_vector(program, type))
            {
                return vector_count(program, type);
            }
            if (is_quaternion(program, type))
            {
                return 4;
            }
            return is_matrix(program, type) ? matrix_count(program, type) * matrix_count(program, type) : 0;
        }

        bool is_whole_method(opcode_t opcode)
        {
            return opcode == opcode_t::array_sum || opcode == opcode_t::array_least || opcode == opcode_t::array_greatest || opcode == opcode_t::array_fill;
        }

        bool is_math_operation(opcode_t opcode)
        {
            return (opcode >= opcode_t::math_floor && opcode <= opcode_t::mod_euclid) || (opcode >= opcode_t::vector_math && opcode <= opcode_t::matrix_determinant);
        }

        vector_shape_t vector_shape(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::vector_scale:
            case opcode_t::vector_divide_scalar:
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_scalar_remainder:
                return vector_shape_t::scalar;
            case opcode_t::vector_negate:
            case opcode_t::vector_absolute:
            case opcode_t::ivector_negate:
            case opcode_t::ivector_absolute:
                return vector_shape_t::unary;
            case opcode_t::vector_clamp:
            case opcode_t::ivector_clamp:
                return vector_shape_t::clamp;
            case opcode_t::vector_equal:
                return vector_shape_t::equal;
            case opcode_t::vector_to_ivector:
            case opcode_t::ivector_to_vector:
                return vector_shape_t::convert;
            case opcode_t::swizzle_read:
                return vector_shape_t::swizzle_read;
            case opcode_t::swizzle_write:
                return vector_shape_t::swizzle_write;
            case opcode_t::quaternion_multiply:
            case opcode_t::quaternion_rotate:
            case opcode_t::matrix_vector:
            case opcode_t::matrix_multiply:
                return vector_shape_t::product;
            case opcode_t::matrix_resize:
                return vector_shape_t::resize;
            case opcode_t::vector_math:
                return vector_shape_t::math;
            case opcode_t::vector_dot:
            case opcode_t::vector_length:
            case opcode_t::vector_distance:
                return vector_shape_t::reduce;
            case opcode_t::vector_normalize:
                return vector_shape_t::unary;
            case opcode_t::matrix_math:
            case opcode_t::matrix_determinant:
                return vector_shape_t::matrix;
            default:
                return vector_shape_t::binary;
            }
        }

        bool vector_has_destination(opcode_t opcode)
        {
            const vector_shape_t shape = vector_shape(opcode);
            return shape != vector_shape_t::equal && shape != vector_shape_t::reduce && opcode != opcode_t::matrix_determinant;
        }

        core::product_t vector_product(const program_t *program, opcode_t opcode, type_t first)
        {
            bool four = is_matrix(program, first) && matrix_count(program, first) == 4;
            switch (opcode)
            {
            case opcode_t::quaternion_rotate:
                return core::product_t::quaternion_rotate;
            case opcode_t::matrix_vector:
                return four ? core::product_t::matrix4_vector : core::product_t::matrix3_vector;
            case opcode_t::matrix_multiply:
                return four ? core::product_t::matrix4_multiply : core::product_t::matrix3_multiply;
            case opcode_t::matrix_resize:
                return four ? core::product_t::matrix3_from_matrix4 : core::product_t::matrix4_from_matrix3; // by the source's size
            default:
                return core::product_t::quaternion_multiply;
            }
        }

        bool vector_operation_is_integer(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::ivector_add:
            case opcode_t::ivector_subtract:
            case opcode_t::ivector_multiply:
            case opcode_t::ivector_divide:
            case opcode_t::ivector_remainder:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_scalar_remainder:
            case opcode_t::ivector_negate:
            case opcode_t::ivector_absolute:
            case opcode_t::ivector_minimum:
            case opcode_t::ivector_maximum:
            case opcode_t::ivector_clamp:
            case opcode_t::ivector_to_vector:
                return true;
            default:
                return false;
            }
        }

        core::vector_operation_t vector_operation(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::vector_subtract:
            case opcode_t::ivector_subtract:
                return core::vector_operation_t::subtract;
            case opcode_t::vector_multiply:
            case opcode_t::ivector_multiply:
                return core::vector_operation_t::multiply;
            case opcode_t::vector_divide:
            case opcode_t::ivector_divide:
                return core::vector_operation_t::divide;
            case opcode_t::ivector_remainder:
                return core::vector_operation_t::remainder;
            case opcode_t::vector_scale:
            case opcode_t::ivector_scale:
                return core::vector_operation_t::scale;
            case opcode_t::vector_divide_scalar:
            case opcode_t::ivector_divide_scalar:
                return core::vector_operation_t::divide_scalar;
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_scalar_divide:
                return core::vector_operation_t::scalar_divide;
            case opcode_t::ivector_remainder_scalar:
                return core::vector_operation_t::remainder_scalar;
            case opcode_t::ivector_scalar_remainder:
                return core::vector_operation_t::scalar_remainder;
            case opcode_t::vector_negate:
            case opcode_t::ivector_negate:
                return core::vector_operation_t::negate;
            case opcode_t::vector_absolute:
            case opcode_t::ivector_absolute:
                return core::vector_operation_t::absolute;
            case opcode_t::vector_minimum:
            case opcode_t::ivector_minimum:
                return core::vector_operation_t::minimum;
            case opcode_t::vector_maximum:
            case opcode_t::ivector_maximum:
                return core::vector_operation_t::maximum;
            case opcode_t::vector_clamp:
            case opcode_t::ivector_clamp:
                return core::vector_operation_t::clamp;
            case opcode_t::vector_equal:
                return core::vector_operation_t::equal;
            default:
                return core::vector_operation_t::add;
            }
        }

        bool is_result(const program_t *program, type_t type)
        {
            return is_structure(type) && type._value - TYPE_COUNT < program->structures.count && structure(program, type).kind == structure_kind_t::enumeration && structure(program, type).checker_type._value != 0;
        }

        uint32_t success_count(const program_t *program, type_t result)
        {
            return structure(program, program->fields.data[structure(program, result).first_field + 1 + semantic::RESULT_OK]).field_count;
        }

        type_t optional_payload(type_t optional)
        {
            return {optional._value - 1};
        }

        type_t optional_value(const program_t *program, type_t optional)
        {
            return field_type(program, optional_payload(optional), 0);
        }

        core::view_t<const uint32_t> given_layout(const program_t *program, const structure_t &row)
        {
            if (row.declared == 0)
            {
                return {};
            }
            uint32_t count = bytecode::DECLARED_LAYOUT_WORDS + row.field_count;
            PYCO_SCRIPT_ASSERT(row.kind == structure_kind_t::structure && uint64_t{row.declared} - 1 + count <= program->layout_words.count, "a struct's given layout, a run of the program's");
            return {.data = program->layout_words.data + row.declared - 1, .count = count};
        }

        uint32_t leaf_count(const program_t *program, type_t type)
        {
            return is_structure(type) ? structure(program, type).leaves : 1;
        }

        bool held_apart(const program_t *program, type_t type)
        {
            return is_structure(type) && structure(program, type).bytes > CONSTANT_INLINE_BYTES;
        }

        uint32_t table_leaves(const program_t *program, type_t type)
        {
            return held_apart(program, type) ? 1 : leaf_count(program, type);
        }

        type_t constant_listed(const program_t *program, const structure_constant_t &constant)
        {
            return (constant.marks & CONSTANT_REPEATED) != 0 ? fixed_element(program, constant.type) : constant.type;
        }

        uint64_t own_leaves(const program_t *program, const structure_constant_t &constant)
        {
            if ((constant.marks & CONSTANT_ZEROS) != 0)
            {
                return 0;
            }
            uint64_t own = leaf_count(program, constant_listed(program, constant));
            for (uint32_t index = 0; index < constant.reference_count; index++)
            {
                own -= leaf_count(program, program->constant_references.data[constant.first_reference + index].type);
            }
            return own;
        }

        bool node_is_whole(const program_t *program, const structure_constant_t &constant)
        {
            const structure_t &row = structure(program, constant.type);
            if ((constant.marks & (CONSTANT_REPEATED | CONSTANT_ZEROS)) != 0)
            {
                return false;
            }
            if (!row.parts_apart)
            {
                return true;
            }
            if (row.kind != structure_kind_t::enumeration)
            {
                return false;
            }
            // 20's layout: the tag, its first leaf, then every payload at the union's offset, which is the enum's
            // alignment.
            uint32_t tag = static_cast<uint32_t>(program->leaves.data[constant.first_leaf]);
            uint64_t payload = structure(program, program->fields.data[row.first_field + 1 + tag]).bytes;
            return payload <= CONSTANT_INLINE_BYTES && row.bytes - row.alignment - payload <= CONSTANT_INLINE_BYTES;
        }

        bool paths_meet(uint32_t first_slot, core::view_t<const uint32_t> first_path, uint32_t second_slot, core::view_t<const uint32_t> second_path)
        {
            if (first_slot != second_slot)
            {
                return false;
            }
            uint32_t shorter = first_path.count < second_path.count ? first_path.count : second_path.count;
            for (uint32_t index = 0; index < shorter; index++)
            {
                if (first_path.data[index] != second_path.data[index])
                {
                    return false;
                }
            }
            return true;
        }

        bool meets_chain(const function_t *function, uint32_t source_slot, core::view_t<const uint32_t> source_path, uint32_t slot, core::view_t<const uint32_t> path, core::view_t<const uint32_t> binding)
        {
            for (uint32_t hops = 0; hops <= function->slots.count; hops++)
            {
                if (paths_meet(source_slot, source_path, slot, path))
                {
                    return true;
                }
                if (slot >= function->slots.count || function->slots.data[slot].kind != slot_kind_t::element || slot >= binding.count || binding.data[slot] >= function->instructions.count)
                {
                    return false;
                }
                const instruction_t &bound = function->instructions.data[binding.data[slot]];
                if (bound.access_count < 2 || uint64_t{bound.first_access} + 2 > function->accesses.count)
                {
                    return false; // a binding out of range: the verifier's own range checks fail the function
                }
                const access_t &at = function->accesses.data[bound.first_access + 1];
                if (uint64_t{at.first_index} + at.index_count > function->path.count)
                {
                    return false;
                }
                slot = at.slot;
                path = {.data = function->path.data + at.first_index, .count = at.index_count};
            }
            return false;
        }

        type_t access_type(const program_t *program, const function_t *function, const access_t &access, uint32_t *leaf)
        {
            *leaf = 0;
            if (access.slot == 0 || access.slot >= function->slots.count)
            {
                return TYPE_NONE;
            }
            type_t type = function->slots.data[access.slot].type;
            for (uint32_t index = 0; index < access.index_count; index++)
            {
                uint32_t field = function->path.data[access.first_index + index];
                // An array's one field is its element's type, no place in its slot: no path enters one (005/06 R4).
                if (!is_structure(type) || type._value - TYPE_COUNT >= program->structures.count || field >= structure(program, type).field_count || structure(program, type).kind == structure_kind_t::array)
                {
                    return TYPE_NONE;
                }
                const structure_t &row = structure(program, type);
                *leaf += program->field_leaves.data[row.first_field + field];
                type = program->fields.data[row.first_field + field];
            }
            return type;
        }

        const signature_t &call_signature(const program_t *program, const function_t *function, const instruction_t &row)
        {
            switch (operation_info(row.opcode).form)
            {
            case form_t::call_indirect:
                return program->signatures.data[row.immediate];
            case form_t::member_call:
            {
                uint32_t leaf = 0;
                type_t value = access_type(program, function, function->accesses.data[row.first_access], &leaf);
                return program->signatures.data[interface_member(program, value, row.immediate).signature];
            }
            case form_t::host_call:
                return program->host_functions.data[row.immediate].signature;
            default:
                PYCO_SCRIPT_ASSERT(operation_info(row.opcode).form == form_t::call, "a call's form");
                return program->functions.data[row.immediate].signature;
            }
        }

        bool made_function_of(const program_t *program, semantic::symbol_t symbol, semantic::type_t form, uint32_t *index)
        {
            const uint32_t *found = core::find(&program->_by_made, uint64_t{symbol._value} << 32 | form._value);
            if (found != nullptr)
            {
                *index = *found;
            }
            return found != nullptr;
        }

        bool function_of(const program_t *program, semantic::symbol_t symbol, uint32_t *index)
        {
            const uint32_t *found = core::find(&program->_by_symbol, symbol._value);
            if (!found)
            {
                return false;
            }
            *index = *found;
            return true;
        }
    } // namespace ir
} // namespace pyco_script
