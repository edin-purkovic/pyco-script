// semantic/type_names.cpp - how a type is written: by its own name, in a diagnostic or a dump, and with its module's
// path, where a text form or an instance's name writes it (10, 14, 17). A type may be made of others that each hold the
// one before twice, `r2 :: r1 or r1`, so its text can double with every line: what is longer than TYPE_NAME_BYTES is
// cut, each part that no longer fits written as `...` (AQ562), and no walk here goes further than the bytes it may
// write.

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        // The built-ins' names; `int` and `float` are how diagnostics write int32 and float32 (03).
        static core::string_view_t _built_in_name(type_kind_t kind)
        {
            switch (kind)
            {
            case type_kind_t::none:
                return core::text("none");
            case type_kind_t::error:
                return core::text("error");
            case type_kind_t::boolean:
                return core::text("bool");
            case type_kind_t::int8:
                return core::text("int8");
            case type_kind_t::int16:
                return core::text("int16");
            case type_kind_t::int32:
                return core::text("int");
            case type_kind_t::int64:
                return core::text("int64");
            case type_kind_t::uint8:
                return core::text("uint8");
            case type_kind_t::uint16:
                return core::text("uint16");
            case type_kind_t::uint32:
                return core::text("uint32");
            case type_kind_t::uint64:
                return core::text("uint64");
            case type_kind_t::float32:
                return core::text("float");
            case type_kind_t::float64:
                return core::text("float64");
            case type_kind_t::untyped_integer:
                return core::text("untyped integer");
            case type_kind_t::untyped_float:
                return core::text("untyped float");
            case type_kind_t::string:
                return core::text("string");
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::span:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
            case type_kind_t::interface:
            case type_kind_t::parameter:
            case type_kind_t::handle:
                return {};
            }
            return {};
        }

        namespace
        {
            // A type being written: its next piece, and whether it stands in parentheses.
            struct _level_t
            {
                type_t type;
                uint32_t step;
                bool grouped;
            };

            struct _type_writer_t
            {
                core::string_builder_t *out; // 0 to measure alone
                const type_table_t *table;
                const model_t *model; // 0 where a type is written by its own name, with no module's path
                const program_t *program;
                core::array_t<_level_t> *levels; // the types open, the innermost's last: a type may nest as deep as a source is long
                uint64_t room;                   // the bytes it may still write
                bool full;                       // it met a piece longer than its room, and stopped there
                bool kept;                       // false once the allocator refused
            };

            enum class _piece_kind_t : uint32_t
            {
                text,
                number,
                part, // a type inside this one
                end,
            };

            // One step of a type's own form.
            struct _piece_t
            {
                _piece_kind_t kind;
                core::string_view_t text;
                uint32_t number;
                type_t part;
                bool operand;       // the part stands where an operand of `?`, `[]`, `[N]` or `or` goes (grammar.md)
                uint32_t list_ends; // the step after the list the part is in, 0 for a part of no list
            };
        } // namespace

        static _piece_t _text_piece(const char *text)
        {
            return {.kind = _piece_kind_t::text, .text = core::text(text), .number = 0, .part = TYPE_NONE, .operand = false, .list_ends = 0};
        }

        static _piece_t _number_piece(uint32_t number)
        {
            return {.kind = _piece_kind_t::number, .text = {}, .number = number, .part = TYPE_NONE, .operand = false, .list_ends = 0};
        }

        static _piece_t _part_piece(type_t part, bool operand, uint32_t list_ends = 0)
        {
            return {.kind = _piece_kind_t::part, .text = {}, .number = 0, .part = part, .operand = operand, .list_ends = list_ends};
        }

        static _piece_t _end_piece()
        {
            return {.kind = _piece_kind_t::end, .text = {}, .number = 0, .part = TYPE_NONE, .operand = false, .list_ends = 0};
        }

        // A list's step from its first, `list` steps in all: a separator and then a part for each.
        static _piece_t _result_piece(const type_table_t *table, type_t results, uint32_t step, uint32_t list_ends)
        {
            return step % 2 == 0 ? _text_piece(step == 0 ? "" : ", ") : _part_piece(result_at(table, results, step / 2), false, list_ends);
        }

        // `function(int, &mutable float) (int, int)`: its parameters, each after its separator and its mode, then what
        // it returns, several in parentheses and none written as nothing.
        static _piece_t _signature_piece(const type_table_t *table, type_t type, uint32_t step)
        {
            uint32_t parameters = parameter_count(table, type) * 2;
            type_t result = result_type(table, type);
            bool several = kind_of(table, result) == type_kind_t::results;
            uint32_t results = several ? result_count(table, result) * 2 : 0;
            if (step == 0)
            {
                return _text_piece("function(");
            }
            step--;
            if (step < parameters && step % 2 == 0)
            {
                parameter_mode_t mode = parameter_mode(table, type, step / 2);
                return mode == parameter_mode_t::reference           ? _text_piece(step == 0 ? "&" : ", &")
                       : mode == parameter_mode_t::mutable_reference ? _text_piece(step == 0 ? "&mutable " : ", &mutable ")
                                                                     : _text_piece(step == 0 ? "" : ", ");
            }
            if (step < parameters)
            {
                return _part_piece(parameter_type(table, type, step / 2), false, 1 + parameters);
            }
            step -= parameters;
            if (step == 0)
            {
                return _text_piece(!several ? ") " : results > 0 ? ") (" : ")");
            }
            step--;
            if (!several)
            {
                return step == 0 ? _part_piece(result, false) : _end_piece();
            }
            return step < results ? _result_piece(table, result, step, 2 + parameters + results) : step == results && results > 0 ? _text_piece(")") : _end_piece();
        }

        // The symbol a named type's definition has; 0 for a type parameter, which no other module names.
        static uint32_t _definition_of(const type_table_t *table, type_t type)
        {
            switch (kind_of(table, type))
            {
            case type_kind_t::structure:
                return structure_symbol(table, type);
            case type_kind_t::distinct:
                return distinct_symbol(table, type);
            case type_kind_t::enumeration:
                return enumeration_symbol(table, type);
            case type_kind_t::interface:
                return interface_symbol(table, type);
            case type_kind_t::handle:
                return handle_symbol(table, type);
            default:
                return 0;
            }
        }

        // A named type's module's path, where one is asked for and it is not the root module's; empty otherwise.
        static core::string_view_t _path_of(const _type_writer_t *writer, type_t type)
        {
            uint32_t definition = _definition_of(writer->table, type);
            uint32_t module = writer->model != nullptr && definition != 0 ? symbol(writer->model, {definition}).module : 0;
            return module != 0 ? core::at(&writer->program->modules, module).path : core::string_view_t{};
        }

        static bool _named(type_kind_t kind)
        {
            return kind == type_kind_t::structure || kind == type_kind_t::distinct || kind == type_kind_t::enumeration || kind == type_kind_t::interface || kind == type_kind_t::parameter ||
                   kind == type_kind_t::handle;
        }

        // Step `step` of `type`'s own form.
        static _piece_t _piece_of(const _type_writer_t *writer, type_t type, uint32_t step)
        {
            const type_table_t *table = writer->table;
            type_kind_t kind = kind_of(table, type);
            if (_named(kind))
            {
                core::string_view_t path = step < 2 ? _path_of(writer, type) : core::string_view_t{};
                _piece_t piece = step < 3 ? _text_piece(step == 1 && path.length > 0 ? "." : "") : _end_piece();
                piece.text = step == 0 ? path : step == 2 ? core::at(&table->names, type._value) : piece.text;
                return piece;
            }
            switch (kind)
            {
            case type_kind_t::results:
            {
                // A call's results on their own: `()` for none, `(int, int)` for several.
                uint32_t list = result_count(table, type) * 2;
                return step == 0 ? _text_piece("(") : step <= list ? _result_piece(table, type, step - 1, 1 + list) : step == list + 1 ? _text_piece(")") : _end_piece();
            }
            case type_kind_t::optional:
                return step == 0 ? _text_piece("?") : step == 1 ? _part_piece(optional_value(table, type), true) : _end_piece();
            case type_kind_t::array:
                return step == 0 ? _text_piece("[]") : step == 1 ? _part_piece(array_element(table, type), true) : _end_piece();
            case type_kind_t::fixed:
                return step == 0 ? _text_piece("[") : step == 1 ? _number_piece(fixed_length(table, type)) : step == 2 ? _text_piece("]") : step == 3 ? _part_piece(fixed_element(table, type), true) : _end_piece();
            case type_kind_t::span:
                return step == 0 ? _text_piece("span[") : step == 1 ? _part_piece(span_element(table, type), false) : step == 2 ? _text_piece("]") : _end_piece();
            case type_kind_t::map:
                return step == 0   ? _text_piece("[")
                       : step == 1 ? _part_piece(map_key(table, type), false)
                       : step == 2 ? _text_piece(": ")
                       : step == 3 ? _part_piece(map_value(table, type), false)
                       : step == 4 ? _text_piece("]")
                                   : _end_piece();
            case type_kind_t::result:
                // `int or parse_error`, `(layout, int) or parse_error`: its success as a signature writes its results.
                return step == 0 ? _part_piece(result_success(table, type), true) : step == 1 ? _text_piece(" or ") : step == 2 ? _part_piece(result_error(table, type), true) : _end_piece();
            case type_kind_t::vector:
                // `vec3`, `ivec2` (15).
                return step == 0 ? _text_piece(same(vector_component(table, type), TYPE_INT32) ? "ivec" : "vec") : step == 1 ? _number_piece(vector_count(table, type)) : _end_piece();
            case type_kind_t::matrix:
                return step == 0 ? _text_piece("mat") : step == 1 ? _number_piece(matrix_count(table, type)) : _end_piece();
            case type_kind_t::quaternion:
                return step == 0 ? _text_piece("quat") : _end_piece();
            case type_kind_t::signature:
                return _signature_piece(table, type, step);
            default:
            {
                _piece_t piece = step == 0 ? _text_piece("") : _end_piece();
                piece.text = step == 0 ? _built_in_name(kind) : piece.text;
                return piece;
            }
            }
        }

        // A piece of the text where the room holds it; else nothing, and the writer is full.
        static void _put(_type_writer_t *writer, core::string_view_t piece)
        {
            writer->full = writer->full || piece.length > writer->room;
            if (writer->full || !writer->kept)
            {
                return;
            }
            writer->room -= piece.length;
            writer->kept = writer->out == nullptr || core::append(writer->out, piece);
        }

        // A cut type's own mark, `, `, `)` or ` or `, written whatever its parts took.
        static void _put_mark(_type_writer_t *writer, core::string_view_t mark)
        {
            writer->room = writer->room < mark.length ? mark.length : writer->room;
            _put(writer, mark);
        }

        static core::string_view_t _digits(uint32_t number, char (&digits)[10])
        {
            uint32_t first = sizeof(digits);
            do
            {
                digits[--first] = static_cast<char>('0' + number % 10);
                number /= 10;
            } while (number != 0);
            return {.data = digits + first, .length = static_cast<uint32_t>(sizeof(digits)) - first};
        }

        // Opens `type`, where an operand goes a result in its parentheses.
        static void _open(_type_writer_t *writer, type_t type, bool operand)
        {
            bool grouped = operand && kind_of(writer->table, type) == type_kind_t::result;
            _put(writer, core::text(grouped ? "(" : ""));
            writer->kept = writer->kept && core::push(writer->levels, {.type = type, .step = 0, .grouped = grouped});
        }

        // A type whole, its parts as they come. The walk keeps its own stack, so no nesting costs native stack (AQ574),
        // and ends at the first piece the room does not hold.
        static void _put_whole(_type_writer_t *writer, type_t type, bool operand)
        {
            uint32_t base = writer->levels->count;
            _open(writer, type, operand);
            while (writer->levels->count > base && !writer->full && writer->kept)
            {
                _level_t *level = &core::at(writer->levels, writer->levels->count - 1);
                _piece_t piece = _piece_of(writer, level->type, level->step++);
                char digits[10];
                switch (piece.kind)
                {
                case _piece_kind_t::text:
                    _put(writer, piece.text);
                    break;
                case _piece_kind_t::number:
                    _put(writer, _digits(piece.number, digits));
                    break;
                case _piece_kind_t::part:
                    _open(writer, piece.part, piece.operand);
                    break;
                case _piece_kind_t::end:
                    _put(writer, core::text(level->grouped ? ")" : ""));
                    writer->levels->count--;
                    break;
                }
            }
            writer->levels->count = base;
        }

        // Whether the room holds `type` whole.
        static bool _fits(_type_writer_t *writer, type_t type, bool operand)
        {
            _type_writer_t measured = *writer;
            measured.out = nullptr;
            _put_whole(&measured, type, operand);
            writer->kept = measured.kept;
            return !measured.full;
        }

        // A part of a cut type: whole, or `...` when it no longer fits; false then, since a list ends at its first such
        // part, one `...` for the rest.
        static bool _put_part(_type_writer_t *writer, type_t type, bool operand)
        {
            if (!_fits(writer, type, operand))
            {
                _put_mark(writer, core::text("..."));
                return false;
            }
            _put_whole(writer, type, operand);
            return true;
        }

        // A cut named type. An instance's name was written whole when it was made; its arguments are taken from it as
        // they stand there, up to the first that no longer fits: `box[int, ...]`. A name of its own is written whole.
        static void _put_cut_name(_type_writer_t *writer, type_t type)
        {
            core::string_view_t path = _path_of(writer, type);
            _put_mark(writer, path);
            _put_mark(writer, core::text(path.length > 0 ? "." : ""));
            core::string_view_t name = core::at(&writer->table->names, type._value);
            uint32_t first = 0;
            while (first < name.length && name.data[first] != '[')
            {
                first++;
            }
            first += first < name.length ? 1 : 0;
            _put_mark(writer, {.data = name.data, .length = first});
            uint32_t open = 0;
            for (uint32_t at = first; at < name.length; at++)
            {
                char byte = name.data[at];
                if (at - first > writer->room)
                {
                    _put_mark(writer, core::text("...]"));
                    return;
                }
                if (open == 0 && (byte == ',' || byte == ']'))
                {
                    uint32_t next = byte == ',' ? at + 2 : at + 1; // after its `, ` or `]`
                    _put_mark(writer, {.data = name.data + first, .length = next - first});
                    first = next;
                    at = next - 1;
                    continue;
                }
                open += byte == '(' || byte == '[' ? 1 : 0;
                open -= byte == ')' || byte == ']' ? 1 : 0;
            }
        }

        // A type longer than its room by its own form, each part whole or `...`.
        static void _put_cut(_type_writer_t *writer, type_t type, bool operand)
        {
            if (_named(kind_of(writer->table, type)))
            {
                _put_cut_name(writer, type);
                return;
            }
            bool grouped = operand && kind_of(writer->table, type) == type_kind_t::result;
            _put_mark(writer, core::text(grouped ? "(" : ""));
            uint32_t step = 0;
            for (_piece_t piece = _piece_of(writer, type, step); piece.kind != _piece_kind_t::end && writer->kept; piece = _piece_of(writer, type, step))
            {
                char digits[10];
                bool whole = true;
                if (piece.kind == _piece_kind_t::part)
                {
                    whole = _put_part(writer, piece.part, piece.operand);
                }
                else
                {
                    _put_mark(writer, piece.kind == _piece_kind_t::number ? _digits(piece.number, digits) : piece.text);
                }
                step = !whole && piece.list_ends != 0 ? piece.list_ends : step + 1;
            }
            _put_mark(writer, core::text(grouped ? ")" : ""));
        }

        // A type whole when it is no longer than TYPE_NAME_BYTES, else cut. The walk's stack is the text's allocator's,
        // since who writes a type may only read the model: a dump, a run's text.
        static bool _append_type(core::string_builder_t *out, const type_table_t *table, const model_t *model, const program_t *program, type_t type, bool operand)
        {
            core::array_t<_level_t> levels = {.allocator = out->bytes.allocator};
            _type_writer_t writer = {.out = out, .table = table, .model = model, .program = program, .levels = &levels, .room = TYPE_NAME_BYTES, .full = false, .kept = true};
            if (_fits(&writer, type, operand))
            {
                _put_whole(&writer, type, operand);
            }
            else if (writer.kept)
            {
                _put_cut(&writer, type, operand);
            }
            core::destroy(&levels);
            return writer.kept;
        }

        bool append_type_name(core::string_builder_t *out, const type_table_t *table, type_t type)
        {
            return _append_type(out, table, nullptr, nullptr, type, false);
        }

        bool append_operand_name(core::string_builder_t *out, const type_table_t *table, type_t type)
        {
            return _append_type(out, table, nullptr, nullptr, type, true);
        }

        bool append_written_type(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type)
        {
            return _append_type(out, &model->types, model, program, type, false);
        }

        bool append_written_operand(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type)
        {
            return _append_type(out, &model->types, model, program, type, true);
        }

        bool type_name_fits(const type_table_t *table, type_t type, bool *fits)
        {
            core::array_t<_level_t> levels = {.allocator = table->allocator};
            _type_writer_t writer = {.out = nullptr, .table = table, .model = nullptr, .program = nullptr, .levels = &levels, .room = TYPE_NAME_BYTES, .full = false, .kept = true};
            *fits = _fits(&writer, type, false);
            core::destroy(&levels);
            return writer.kept;
        }

        // An instance's name, `box[int, ...]`: its generic's own and its arguments, whole where `cut` is false, up to
        // the first piece past the room.
        static void _put_instance(_type_writer_t *writer, core::string_view_t generic, core::view_t<const type_t> arguments, bool cut)
        {
            bool more = true;
            cut ? _put_mark(writer, generic) : _put(writer, generic);
            cut ? _put_mark(writer, core::text("[")) : _put(writer, core::text("["));
            for (uint32_t index = 0; index < arguments.count && more; index++)
            {
                core::string_view_t separator = core::text(index == 0 ? "" : ", ");
                cut ? _put_mark(writer, separator) : _put(writer, separator);
                if (cut)
                {
                    more = _put_part(writer, arguments.data[index], false);
                    continue;
                }
                _put_whole(writer, arguments.data[index], false);
                more = !writer->full && writer->kept;
            }
            cut ? _put_mark(writer, core::text("]")) : _put(writer, core::text("]"));
        }

        // instance_name_bytes with the allocator its walk's stack is on.
        static bool _instance_bytes(const allocator_t *allocator, const model_t *model, const program_t *program, core::string_view_t generic, core::view_t<const type_t> arguments, uint64_t most, uint64_t *bytes)
        {
            core::array_t<_level_t> levels = {.allocator = allocator};
            _type_writer_t writer = {.out = nullptr, .table = &model->types, .model = model, .program = program, .levels = &levels, .room = most, .full = false, .kept = true};
            _put_instance(&writer, generic, arguments, false);
            core::destroy(&levels);
            *bytes = writer.full ? UINT64_MAX : most - writer.room;
            return writer.kept;
        }

        bool instance_name_bytes(const model_t *model, const program_t *program, core::string_view_t generic, core::view_t<const type_t> arguments, uint64_t most, uint64_t *bytes)
        {
            return _instance_bytes(model->types.allocator, model, program, generic, arguments, most, bytes);
        }

        bool append_instance_name(core::string_builder_t *out, const model_t *model, const program_t *program, core::string_view_t generic, core::view_t<const type_t> arguments, bool whole)
        {
            uint64_t bytes = 0;
            if (!whole && !_instance_bytes(out->bytes.allocator, model, program, generic, arguments, TYPE_NAME_BYTES, &bytes))
            {
                return false;
            }
            core::array_t<_level_t> levels = {.allocator = out->bytes.allocator};
            _type_writer_t writer = {.out = out, .table = &model->types, .model = model, .program = program, .levels = &levels, .room = whole ? UINT64_MAX : TYPE_NAME_BYTES, .full = false, .kept = true};
            _put_instance(&writer, generic, arguments, bytes == UINT64_MAX);
            core::destroy(&levels);
            return writer.kept;
        }

        // ---- a signature's types (host.h `signed_types_t`) ----------------------------------------------------------

        static const type_table_t *_types_of(const void *of)
        {
            return &static_cast<const signed_by_t *>(of)->model->types;
        }

        static bytecode::text_kind_t _signed_kind(const void *of, uint32_t type)
        {
            switch (kind_of(_types_of(of), {type}))
            {
            case type_kind_t::boolean:
            case type_kind_t::int8:
            case type_kind_t::int16:
            case type_kind_t::int32:
            case type_kind_t::int64:
            case type_kind_t::uint8:
            case type_kind_t::uint16:
            case type_kind_t::uint32:
            case type_kind_t::uint64:
            case type_kind_t::float32:
            case type_kind_t::float64:
                return bytecode::text_kind_t::scalar;
            case type_kind_t::string:
                return bytecode::text_kind_t::string;
            case type_kind_t::structure:
                return bytecode::text_kind_t::structure;
            case type_kind_t::distinct:
                return bytecode::text_kind_t::distinct;
            case type_kind_t::enumeration:
                return bytecode::text_kind_t::enumeration;
            case type_kind_t::optional:
                return bytecode::text_kind_t::optional;
            case type_kind_t::result:
                return bytecode::text_kind_t::result;
            case type_kind_t::array:
                return bytecode::text_kind_t::array;
            case type_kind_t::fixed:
                return bytecode::text_kind_t::fixed;
            case type_kind_t::map:
                return bytecode::text_kind_t::map;
            case type_kind_t::span:
                return bytecode::text_kind_t::span;
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
                return bytecode::text_kind_t::vector;
            case type_kind_t::interface:
                return bytecode::text_kind_t::interface;
            case type_kind_t::handle:
                return bytecode::text_kind_t::handle;
            case type_kind_t::none: // what no text names
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::parameter:
                return bytecode::text_kind_t::payload;
            }
            return bytecode::text_kind_t::payload;
        }

        static uint32_t _signed_part_count(const void *of, uint32_t type)
        {
            const type_table_t *types = _types_of(of);
            if (kind_of(types, {type}) != type_kind_t::result)
            {
                return kind_of(types, {type}) == type_kind_t::map ? 2 : 1;
            }
            type_t success = result_success(types, {type});
            return 1 + (kind_of(types, success) == type_kind_t::results ? result_count(types, success) : 1);
        }

        static uint32_t _signed_part(const void *of, uint32_t type, uint32_t part)
        {
            const type_table_t *types = _types_of(of);
            switch (kind_of(types, {type}))
            {
            case type_kind_t::optional:
                return optional_value(types, {type})._value;
            case type_kind_t::array:
                return array_element(types, {type})._value;
            case type_kind_t::fixed:
                return fixed_element(types, {type})._value;
            case type_kind_t::span:
                return span_element(types, {type})._value;
            case type_kind_t::map:
                return (part == 0 ? map_key(types, {type}) : map_value(types, {type}))._value;
            case type_kind_t::result:
            {
                type_t success = result_success(types, {type});
                bool several = kind_of(types, success) == type_kind_t::results;
                return (part + 1 == _signed_part_count(of, type) ? result_error(types, {type}) : several ? result_at(types, success, part) : success)._value;
            }
            default:
                PYCO_SCRIPT_ASSERT(false, "a type of parts, which the reader asked its kind first");
                return TYPE_ERROR._value;
            }
        }

        static uint64_t _signed_length(const void *of, uint32_t type)
        {
            return fixed_length(_types_of(of), {type});
        }

        static bool _is_signed_name(const void *of, uint32_t type, core::string_view_t name)
        {
            const signed_by_t *by = static_cast<const signed_by_t *>(of);
            const type_table_t *types = &by->model->types;
            type_kind_t kind = kind_of(types, {type});
            if (_named(kind) && kind != type_kind_t::parameter)
            {
                core::string_view_t own = core::at(&types->names, type);
                uint32_t module = symbol(by->model, {_definition_of(types, {type})}).module;
                core::string_view_t path = core::at(&by->program->modules, module).path;
                bool whole = name.length == path.length + 1 + own.length && core::equal(core::slice(name, 0, path.length), path) && name.data[path.length] == '.' && core::equal(core::slice(name, path.length + 1, name.length), own);
                return whole || (module == 0 && host::is_type_name(own, path, name));
            }
            if (kind == type_kind_t::vector || kind == type_kind_t::matrix)
            {
                core::string_view_t word = core::text(kind == type_kind_t::matrix ? "mat" : same(vector_component(types, {type}), TYPE_INT32) ? "ivec" : "vec");
                uint32_t count = kind == type_kind_t::matrix ? matrix_count(types, {type}) : vector_count(types, {type});
                return name.length == word.length + 1 && core::equal(core::slice(name, 0, word.length), word) && name.data[word.length] == static_cast<char>('0' + count);
            }
            return core::equal(name, kind == type_kind_t::quaternion ? core::text("quat") : _built_in_name(kind)) || (kind == type_kind_t::int32 && core::equal(name, core::text("int32"))) ||
                   (kind == type_kind_t::float32 && core::equal(name, core::text("float32")));
        }

        host::signed_types_t signed_types(const signed_by_t *by)
        {
            return {.of = by, .kind = _signed_kind, .part_count = _signed_part_count, .part = _signed_part, .length = _signed_length, .is_named = _is_signed_name};
        }
    } // namespace semantic
} // namespace pyco_script
