// ir/ir_dump.cpp - the IR as text (ir.h), for golden tests (K6). A function's header line, its regions, then each block
// with its parameters and instructions, in the function's order:
//
//     function 1 main () -> (int32) @5:1
//       region 1 loop in 0, header b1, body b2, continue b1, merge b3
//       b1(%3 int32) in 1:
//         %4 bool = less %3, int32 10 @6:11
//         branch %4, b2, b3(%3)
//
// A value is `%n`, and a constant is its type and its value as 03's text form writes it. A struct's type is its name,
// a function's slots are listed after its regions, and a slot access is `s<n>` and its path's field indices,
// `s2.0.1` (005/01 R3). Each instruction that may trap, and each call, ends with its range's start. The format is
// stable: tests compare it byte for byte.

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        struct _dump_t
        {
            const program_t *program;
            const semantic::model_t *model;
            const core::interner_t *interner;
            const source::registry_t *registry;
            const function_t *function;
            core::string_builder_t *out;
        };

        static bool _append(const _dump_t *dump, const char *text)
        {
            return core::append(dump->out, core::text(text));
        }

        static bool _number(const _dump_t *dump, uint64_t value)
        {
            return core::append_unsigned(dump->out, value);
        }

        static bool _position(const _dump_t *dump, source::range_t range)
        {
            if (range.start._value == 0)
            {
                return _append(dump, "@?");
            }
            source::position_t position = source::position(dump->registry, range.start);
            return _append(dump, "@") && _number(dump, position.line) && _append(dump, ":") && _number(dump, position.column);
        }

        static bool _function_text(const _dump_t *dump, uint32_t index);

        // A type's name: a scalar's, a struct's as its definition names it, an optional's as its type is written,
        // `?int`, its payload's `?int.some` (005/04 U5), or an array's, `[]int`.
        static bool _type(const _dump_t *dump, type_t type)
        {
            if (is_structure(type) && type._value - TYPE_COUNT < dump->program->structures.count)
            {
                const structure_t &row = structure(dump->program, type);
                if (row.checker_type._value != 0 && semantic::is_result(&dump->model->types, row.checker_type))
                {
                    // `(int or parse_error)`, its payloads `.ok` and `.failed` after it (005/04 U5).
                    bool whole = row.kind == structure_kind_t::enumeration;
                    return _append(dump, "(") && semantic::append_type_name(dump->out, &dump->model->types, row.checker_type) && _append(dump, ")") &&
                           (whole || _append(dump, row.which == semantic::RESULT_FAILED ? ".failed" : ".ok"));
                }
                if (row.kind == structure_kind_t::array || row.kind == structure_kind_t::fixed || row.kind == structure_kind_t::string || row.kind == structure_kind_t::map ||
                    row.kind == structure_kind_t::vector || row.kind == structure_kind_t::quaternion || row.kind == structure_kind_t::matrix || row.kind == structure_kind_t::function ||
                    row.kind == structure_kind_t::interface)
                {
                    // `[]int` and `[4]int` (005/06), `[string: int]` (005/07), `string`; `vec3`, `quat` and `mat4` by
                    // their names (005/08: they were named as an optional's payload, `vec3.some`).
                    return semantic::append_type_name(dump->out, &dump->model->types, row.checker_type);
                }
                if (row.checker_type._value != 0)
                {
                    return semantic::append_type_name(dump->out, &dump->model->types, row.checker_type) && (row.kind == structure_kind_t::optional || _append(dump, ".some"));
                }
                // An inline function's captures (006/01 R6): its function's name, then `.captures`.
                uint32_t function = 0;
                if ((semantic::symbol(dump->model, row.symbol).flags & semantic::SYMBOL_INLINE) != 0 && function_of(dump->program, row.symbol, &function))
                {
                    return _function_text(dump, function) && _append(dump, ".captures");
                }
                return core::append(dump->out, core::text_of(dump->interner, semantic::symbol(dump->model, row.symbol).name));
            }
            return core::append(dump->out, type_name(type));
        }

        // What a copied constant's marks say, after its number: ` whole`, the block holding its bytes once more, and
        // its form when no node lists it, ` repeated`, ` zeros`, or ` filled` for one that holds a repeated one.
        static bool _constant_marks(const _dump_t *dump, uint32_t constant)
        {
            uint32_t marks = constant < dump->program->constants.count ? dump->program->constants.data[constant].marks : 0;
            const char *form = (marks & CONSTANT_ZEROS) != 0 ? " zeros" : (marks & CONSTANT_REPEATED) != 0 ? " repeated" : (marks & CONSTANT_FILLED) != 0 ? " filled" : "";
            return _append(dump, form) && ((marks & CONSTANT_WHOLE) == 0 || _append(dump, " whole"));
        }

        static bool _constant(const _dump_t *dump, type_t type, uint64_t bits)
        {
            bool written = core::append(dump->out, type_name(type)) && _append(dump, " ");
            if (!written)
            {
                return false;
            }
            if (same(type, TYPE_BOOL))
            {
                return _append(dump, bits ? "true" : "false");
            }
            if (same(type, TYPE_FLOAT32))
            {
                return core::append_float(dump->out, core::float32_of(static_cast<uint32_t>(bits)));
            }
            if (same(type, TYPE_FLOAT64))
            {
                return core::append_float(dump->out, core::float64_of(bits));
            }
            if (is_signed(type))
            {
                return core::append_integer(dump->out, static_cast<int64_t>(bits));
            }
            return core::append_unsigned(dump->out, bits);
        }

        static bool _value(const _dump_t *dump, value_t value)
        {
            if (value._value == 0 || value._value >= dump->function->values.count)
            {
                return _append(dump, "%?");
            }
            const value_row_t &row = dump->function->values.data[value._value];
            if (row.kind == value_kind_t::constant)
            {
                return _constant(dump, row.type, row.bits);
            }
            return _append(dump, "%") && _number(dump, value._value);
        }

        static bool _values(const _dump_t *dump, const value_t *values, uint32_t count)
        {
            bool written = true;
            for (uint32_t index = 0; index < count && written; index++)
            {
                written = (index == 0 || _append(dump, ", ")) && _value(dump, values[index]);
            }
            return written;
        }

        static bool _types(const _dump_t *dump, const type_t *types, uint32_t count)
        {
            bool written = _append(dump, "(");
            for (uint32_t index = 0; index < count && written; index++)
            {
                written = (index == 0 || _append(dump, ", ")) && _type(dump, types[index]);
            }
            return written && _append(dump, ")");
        }

        // An instruction's access at `index`: `s<n>` and its path.
        static bool _access(const _dump_t *dump, const instruction_t &row, uint32_t index)
        {
            const function_t *function = dump->function;
            const access_t &access = function->accesses.data[row.first_access + index];
            bool written = _append(dump, "s") && _number(dump, access.slot);
            for (uint32_t at = 0; at < access.index_count && written; at++)
            {
                written = _append(dump, ".") && _number(dump, function->path.data[access.first_index + at]);
            }
            return written;
        }

        static bool _accesses(const _dump_t *dump, const instruction_t &row, uint32_t first)
        {
            bool written = true;
            for (uint32_t index = first; index < row.access_count && written; index++)
            {
                written = (index == first || _append(dump, ", ")) && _access(dump, row, index);
            }
            return written;
        }

        static bool _block_name(const _dump_t *dump, uint32_t block)
        {
            return block == NO_BLOCK ? _append(dump, "none") : (_append(dump, "b") && _number(dump, block));
        }

        static bool _edge(const _dump_t *dump, uint32_t edge)
        {
            const function_t *function = dump->function;
            const edge_t &row = function->edges.data[edge];
            bool written = _block_name(dump, row.target);
            if (written && row.argument_count > 0)
            {
                written = _append(dump, "(") && _values(dump, function->arguments.data + row.first_argument, row.argument_count) && _append(dump, ")");
            }
            return written;
        }

        // A function's name: its own when it has one (006/01 R7, R22), else its symbol's.
        static bool _function_text(const _dump_t *dump, uint32_t index)
        {
            const function_t &function = dump->program->functions.data[index];
            if (function.own_name_length > 0)
            {
                return core::append(dump->out, function_name(dump->program, dump->registry, &function));
            }
            return core::append(dump->out, core::text_of(dump->interner, semantic::symbol(dump->model, function.symbol).name));
        }

        static bool _function_name(const _dump_t *dump, uint32_t index)
        {
            return _number(dump, index) && _append(dump, " ") && _function_text(dump, index);
        }

        static bool _host_function_name(const _dump_t *dump, uint32_t index)
        {
            const program_t *program = dump->program;
            if (index >= program->host_functions.count)
            {
                return _append(dump, "?");
            }
            const host_function_t &row = program->host_functions.data[index];
            const char *names = program->host_names.data + row.names_first;
            core::string_view_t scope = {.data = names, .length = row.module_length};
            if (row.type_text < program->text_types.count)
            {
                const text_type_t &type = program->text_types.data[row.type_text];
                scope = {.data = program->text_names.data + type.name_first, .length = type.name_length};
            }
            return core::append(dump->out, scope) && _append(dump, ".") && core::append(dump->out, {.data = names + row.module_length, .length = row.name_length});
        }

        static bool _instruction(const _dump_t *dump, uint32_t instruction)
        {
            const function_t *function = dump->function;
            const instruction_t &row = function->instructions.data[instruction];
            const operation_info_t &info = operation_info(row.opcode);
            const value_t *operands = function->operands.data + row.first_operand;
            bool written = _append(dump, "    ");
            for (uint32_t index = 0; index < row.result_count && written; index++)
            {
                value_t result = {row.first_result + index};
                written = (index == 0 || _append(dump, ", ")) && _value(dump, result) && _append(dump, " ") && _type(dump, function->values.data[result._value].type);
            }
            if (written && row.result_count > 0)
            {
                written = _append(dump, " = ");
            }
            written = written && core::append(dump->out, info.name);
            written = written && (row.opcode != opcode_t::call_inlined || (_append(dump, " i") && _number(dump, row.immediate)));
            switch (info.form)
            {
            case form_t::call:
                written = written && _append(dump, " ") && _function_name(dump, row.immediate) && _append(dump, "(") && _values(dump, operands, row.operand_count);
                written = written && (row.access_count == 0 || (_append(dump, "; ") && _accesses(dump, row, 0))) && _append(dump, ")");
                break;
            // `call_indirect signature 0 s3(v4; s5)` and `function_make main.function@7:22 s3, s5` (006/01 R14): the
            // value's slot, then the call's arguments; the function, then the value's slot and its captures'.
            case form_t::call_indirect:
                written = written && _append(dump, " signature ") && _number(dump, row.immediate) && _append(dump, " ") && row.access_count > 0 && _access(dump, row, 0) && _append(dump, "(") &&
                          _values(dump, operands, row.operand_count);
                written = written && (row.access_count < 2 || (_append(dump, "; ") && _accesses(dump, row, 1))) && _append(dump, ")");
                break;
            case form_t::function_make:
                written = written && _append(dump, " ") && _function_name(dump, row.immediate) && _append(dump, " ") && _accesses(dump, row, 0);
                break;
            // `interface_make table 2 s3, s5`, `interface_make_value table 0 s3, v4` and `member_call member 1 s3(v4;
            // s5)` (006/02 R12): the table, then the value's slot and the held value; the member, then the value's
            // slot and the call's arguments.
            case form_t::interface_make:
                written = written && _append(dump, " table ") && _number(dump, row.immediate) && _append(dump, " ") && _accesses(dump, row, 0) &&
                          (row.operand_count == 0 || (_append(dump, ", ") && _values(dump, operands, row.operand_count)));
                break;
            // `host_call test.square(v4; s5)`, a method's by its type, `test.object.doubled` (007-boundary 02).
            case form_t::host_call:
                written = written && _append(dump, " ") && _host_function_name(dump, row.immediate) && _append(dump, "(") && _values(dump, operands, row.operand_count);
                written = written && (row.access_count == 0 || (_append(dump, "; ") && _accesses(dump, row, 0))) && _append(dump, ")");
                break;
            case form_t::member_call:
                written = written && _append(dump, " member ") && _number(dump, row.immediate) && _append(dump, " ") && row.access_count > 0 && _access(dump, row, 0) && _append(dump, "(") &&
                          _values(dump, operands, row.operand_count);
                written = written && (row.access_count < 2 || (_append(dump, "; ") && _accesses(dump, row, 1))) && _append(dump, ")");
                break;
            case form_t::load:
            case form_t::copy:
            case form_t::zero:
            case form_t::compare:
            case form_t::append:
            case form_t::join:
            case form_t::measure:
            case form_t::move:
            case form_t::find:
            case form_t::trim:
                written = written && _append(dump, " ") && _accesses(dump, row, 0);
                break;
            case form_t::byte:
            case form_t::decode:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _value(dump, operands[0]);
                break;
            case form_t::slice:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _value(dump, operands[0]) && _append(dump, row.immediate == 1 ? " ..= " : " ..< ") && _value(dump, operands[1]);
                break;
            // Arrays (005/06): their accesses, then an index and a value, or a slice's bounds.
            case form_t::array_measure:
            case form_t::array_pop:
            case form_t::array_record_push:
            case form_t::array_record_pop:
            case form_t::array_split:
                written = written && _append(dump, " ") && _accesses(dump, row, 0);
                break;
            case form_t::map_measure:
                written = written && _append(dump, " ") && _accesses(dump, row, 0);
                break;
            case form_t::strings_call:
            {
                // Its function by 22's name, then its accesses and its operands (005-data 10 R5).
                static const char *const FUNCTIONS[] = {"to_upper", "to_lower", "repeat", "join", "pad_left", "pad_right", "from_bytes", "to_bytes", "parse_int", "parse_float"};
                static_assert(PYCO_SCRIPT_COUNT_OF(FUNCTIONS) == core::STRINGS_FUNCTION_COUNT, "a name for every strings function");
                const char *name = row.immediate < core::STRINGS_FUNCTION_COUNT ? FUNCTIONS[row.immediate] : "past_the_table";
                written = written && _append(dump, " ") && _append(dump, name) && _append(dump, " ") && _accesses(dump, row, 0) &&
                          (row.operand_count == 0 || (_append(dump, ", ") && _values(dump, operands, row.operand_count)));
                break;
            }
            case form_t::array_call:
            case form_t::map_call:
            case form_t::span_call:
            case form_t::vector_call: // a swizzle's lanes in its immediate (005/08 R5)
                // Its accesses, then its operands, each by its method (005/06-2c) or its opcode (005/07).
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && (row.operand_count == 0 || (_append(dump, ", ") && _values(dump, operands, row.operand_count)));
                break;
            case form_t::array_load:
            case form_t::array_store:
            case form_t::array_push:
            case form_t::array_record_load:
            case form_t::array_record_store:
            case form_t::fixed_load:
            case form_t::fixed_store:
            case form_t::fixed_record_load:
            case form_t::fixed_record_store:
            case form_t::fixed_fill:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _values(dump, operands, row.operand_count);
                break;
            case form_t::fixed_record_fill:
                written = written && _append(dump, " ") && _accesses(dump, row, 0);
                break;
            case form_t::array_slice:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _value(dump, operands[0]) && _append(dump, row.immediate == 1 ? " ..= " : " ..< ") && _value(dump, operands[1]);
                break;
            case form_t::fixed_slice:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _value(dump, operands[0]) && _append(dump, " ..< ") && _value(dump, operands[1]);
                break;
            case form_t::make_case_of:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", case ") && _number(dump, row.immediate) && _append(dump, " of ") && _value(dump, operands[0]);
                break;
            case form_t::element_reference:
                if (row.opcode == opcode_t::case_reference)
                {
                    written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", case ") && _number(dump, row.immediate);
                    break;
                }
                // An optional's value has no index (006/05, AQ626).
                written = written && _append(dump, row.immediate != 0 ? " mutable " : " ") && _accesses(dump, row, 0) && (row.operand_count == 0 || (_append(dump, ", ") && _values(dump, operands, row.operand_count)));
                break;
            case form_t::store:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", ") && _value(dump, operands[0]);
                break;
            case form_t::copy_constant:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", constant ") && _number(dump, row.immediate) && _constant_marks(dump, row.immediate);
                break;
            case form_t::make_case:
            case form_t::unpack_case:
                written = written && _append(dump, " ") && _accesses(dump, row, 0) && _append(dump, ", case ") && _number(dump, row.immediate);
                break;
            case form_t::jump:
                written = written && _append(dump, " ") && _edge(dump, row.first_edge);
                break;
            case form_t::branch:
                written = written && _append(dump, " ") && _value(dump, operands[0]) && _append(dump, ", ") && _edge(dump, row.first_edge) && _append(dump, ", ") && _edge(dump, row.first_edge + 1);
                break;
            case form_t::switch_branch:
                written = written && _append(dump, " ") && _value(dump, operands[0]);
                for (uint32_t index = 0; index < row.edge_count && written; index++)
                {
                    written = _append(dump, ", ") && (index + 1 < row.edge_count ? _value(dump, operands[1 + index]) : _append(dump, "else")) && _append(dump, ": ") && _edge(dump, row.first_edge + index);
                }
                break;
            case form_t::trap:
                written = written && _append(dump, " ") && core::append(dump->out, trap_name(static_cast<trap_t>(row.immediate)));
                break;
            case form_t::trap_message:
                written = written && _append(dump, " ") && core::append(dump->out, trap_name(static_cast<trap_t>(row.immediate))) && _append(dump, ", ") && _accesses(dump, row, 0);
                break;
            case form_t::fits:
                written = written && _append(dump, " ") && _values(dump, operands, row.operand_count) && _append(dump, " to ") && _type(dump, type_t{row.immediate});
                break;
            case form_t::text:
            {
                // Its destination, its value, then its text type, by its name or kind, and its specifier (005/05 R27).
                // A name for each kind, from the one list (text_kinds.inc), so no kind reads past it (06-2b's fixed
                // array and 07-1's map each did, UBSan's finds; AQ249).
                static const char *const KINDS[] = {
#define PYCO_SCRIPT_TEXT_KIND(name, written) written,
#include "../bytecode/text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
                };
                static_assert(PYCO_SCRIPT_COUNT_OF(KINDS) == bytecode::TEXT_KIND_COUNT, "a name for each text kind");
                const text_type_t &written_type = text_type(dump->program, row.immediate);
                written = written && _append(dump, " ") && _accesses(dump, row, 0);
                written = written && (row.operand_count == 0 || (_append(dump, ", ") && _value(dump, operands[0])));
                written = written && _append(dump, ", text ") && _append(dump, KINDS[static_cast<uint32_t>(written_type.kind)]);
                if (written && written_type.name_length > 0)
                {
                    written = _append(dump, " ") && core::append(dump->out, text_name(dump->program, written_type.name_first, written_type.name_length));
                }
                core::format_specifier_t specifier = unpack_specifier(row.specifier);
                if (written && row.specifier != 0)
                {
                    static const char *const LETTERS[] = {"", "x", "b", "e"};
                    static_assert(PYCO_SCRIPT_COUNT_OF(LETTERS) == static_cast<uint32_t>(core::specifier_letter_t::scientific) + 1, "a letter for each specifier letter");
                    written = _append(dump, " :") && (!specifier.zero_pad || _append(dump, "0")) && (!specifier.has_width || core::append_unsigned(dump->out, specifier.width)) &&
                              (!specifier.has_precision || (_append(dump, ".") && core::append_unsigned(dump->out, specifier.precision))) && _append(dump, LETTERS[static_cast<uint32_t>(specifier.letter)]);
                }
                break;
            }
            default:
                if (row.operand_count > 0)
                {
                    written = written && _append(dump, " ") && _values(dump, operands, row.operand_count);
                }
                break;
            }
            if (written && (info.traps != 0 || is_call(info.form)))
            {
                written = _append(dump, " ") && _position(dump, row.range);
            }
            return written && _append(dump, "\n");
        }

        static const char *const REGION_KINDS[] = {"function", "selection", "loop"};
        static_assert(PYCO_SCRIPT_COUNT_OF(REGION_KINDS) == static_cast<uint32_t>(region_kind_t::loop) + 1, "a name for each region kind");

        static bool _region(const _dump_t *dump, uint32_t index)
        {
            const region_t &row = dump->function->regions.data[index];
            bool written = _append(dump, "  region ") && _number(dump, index) && _append(dump, " ") && _append(dump, REGION_KINDS[static_cast<uint32_t>(row.kind)]);
            if (written && index != 0)
            {
                written = _append(dump, " in ") && _number(dump, row.parent);
            }
            written = written && _append(dump, ", header ") && _block_name(dump, row.header);
            if (written && row.kind == region_kind_t::loop)
            {
                written = _append(dump, ", body ") && _block_name(dump, row.body) && _append(dump, ", continue ") && _block_name(dump, row.continue_target);
            }
            if (written && index != 0)
            {
                written = _append(dump, ", merge ") && _block_name(dump, row.merge);
            }
            if (written && row.exits != 0)
            {
                written = _append(dump, ", exits");
                written = written && (!(row.exits & REGION_EXIT_RETURN) || _append(dump, " return"));
                written = written && (!(row.exits & REGION_EXIT_JUMP) || _append(dump, " jump"));
                written = written && (!(row.exits & REGION_EXIT_DEFER) || _append(dump, " defer"));
            }
            return written && _append(dump, "\n");
        }

        static bool _block(const _dump_t *dump, uint32_t block)
        {
            const function_t *function = dump->function;
            const block_t &row = function->blocks.data[block];
            bool written = _append(dump, "  ") && _block_name(dump, block);
            if (written && row.parameter_count > 0)
            {
                written = _append(dump, "(");
                for (uint32_t index = 0; index < row.parameter_count && written; index++)
                {
                    value_t parameter = {row.first_parameter + index};
                    written = (index == 0 || _append(dump, ", ")) && _value(dump, parameter) && _append(dump, " ") && _type(dump, function->values.data[parameter._value].type);
                }
                written = written && _append(dump, ")");
            }
            written = written && _append(dump, " in ") && _number(dump, row.region);
            written = written && (!(row.flags & BLOCK_CLEANUP) || _append(dump, ", cleanup"));
            written = written && (!(row.flags & BLOCK_DISPATCH) || _append(dump, ", dispatch"));
            written = written && _append(dump, ":\n");
            for (uint32_t index = 0; index < row.instruction_count && written; index++)
            {
                written = _instruction(dump, row.first_instruction + index);
            }
            return written;
        }

        bool dump_function(const program_t *program, const semantic::model_t *model, const core::interner_t *interner, const source::registry_t *registry, uint32_t index, core::string_builder_t *out)
        {
            const function_t *function = &program->functions.data[index];
            _dump_t dump = {.program = program, .model = model, .interner = interner, .registry = registry, .function = function, .out = out};
            const signature_t &signature = function->signature;
            const type_t *types = program->types.data + signature.first_type;
            bool written = _append(&dump, "function ") && _function_name(&dump, index) && _append(&dump, " ") && _types(&dump, types, signature.parameter_count) && _append(&dump, " -> ") &&
                           _types(&dump, types + signature.parameter_count, signature.result_count);
            if (written && signature.write_back_count > 0)
            {
                written = _append(&dump, ", write-backs ") && _number(&dump, signature.write_back_count);
            }
            written = written && _append(&dump, " ") && _position(&dump, function->name);
            if (!written)
            {
                return false;
            }
            if (!function->built)
            {
                return _append(&dump, ", not built\n");
            }
            written = _append(&dump, "\n");
            for (uint32_t region = 0; region < function->regions.count && written; region++)
            {
                written = _region(&dump, region);
            }
            static const char *const SLOT_KINDS[] = {"none", "local", "temporary", "parameter", "result", "element", "captures"};
            static_assert(PYCO_SCRIPT_COUNT_OF(SLOT_KINDS) == static_cast<uint32_t>(slot_kind_t::captures) + 1, "a name for every slot kind");
            for (uint32_t slot = 1; slot < function->slots.count && written; slot++)
            {
                const slot_t &row = function->slots.data[slot];
                written = _append(&dump, "  slot s") && _number(&dump, slot) && _append(&dump, " ") && _append(&dump, SLOT_KINDS[static_cast<uint32_t>(row.kind)]) && _append(&dump, " ") && _type(&dump, row.type);
                written = written && (!(row.kind == slot_kind_t::parameter || row.kind == slot_kind_t::result) || (_append(&dump, " ") && _number(&dump, row.index))) && _append(&dump, "\n");
            }
            for (uint32_t call = 1; call < function->inlined.count && written; call++)
            {
                const inlined_t &row = function->inlined.data[call];
                written = _append(&dump, "  inlined i") && _number(&dump, call) && _append(&dump, " ") && _function_name(&dump, row.callee) && _append(&dump, " ") && _position(&dump, row.range) &&
                          (row.around == 0 || (_append(&dump, " in i") && _number(&dump, row.around))) && _append(&dump, "\n");
            }
            for (uint32_t block = 0; block < function->blocks.count && written; block++)
            {
                written = _block(&dump, block);
            }
            return written;
        }

        bool dump(const program_t *program, const semantic::model_t *model, const core::interner_t *interner, const source::registry_t *registry, core::string_builder_t *out)
        {
            bool written = true;
            for (uint32_t index = 0; index < program->functions.count && written; index++)
            {
                written = dump_function(program, model, interner, registry, index, out);
            }
            return written;
        }
    } // namespace ir
} // namespace pyco_script
