// semantic/text_forms.cpp - interpolated strings (10, plans/005-data/05 R7, R9, R26): each interpolation's value and
// its format specifier checked, and a string whose every part is constant folded through the checker's writer of a
// constant's text form, one of the three writers 005/05 R25 compares.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using diagnostics::code_t;

        // ---- the writer ---------------------------------------------------------------------------------------------

        // A string inside another value is written 64 KiB at a time, so the limit is checked with the builder never
        // more than a piece past it, however long the string (R26).
        constexpr uint32_t _QUOTED_PIECE = 1u << 16;

        // What an open value still writes: its children, one after another, separated by `, `, then its closing.
        enum class _open_form_t : uint32_t
        {
            distinct,  // `meters(` its base `)`
            structure, // `point { .x = ` each field ` }`
            payload,   // `shape.circle(` each payload field `)`
            wrapped,   // `some(`, `ok(` or `failed(` its one value `)`
            several,   // `ok(` each success value `)`
            array,     // `[` each element `]` (10, 005/06 R12)
            map,       // `[` each key `: ` its value `]`, a key and its value two children (10, 005/07)
            vector,    // `vec3(` each component `)` (10, 15, 005/08)
        };

        struct _open_value_t
        {
            _open_form_t form;
            type_t type;  // the open value's type; a wrapped value's is its child's
            value_t value;
            uint32_t next;  // its next child
            uint32_t count; // its children
            uint32_t first; // a struct's or a payload's first field symbol
        };

        struct _text_writer_t
        {
            core::string_builder_t *out;
            const model_t *model;
            const program_t *program;
            const core::interner_t *interner;
            uint64_t limit;
            core::array_t<_open_value_t> open;
            bool too_long;
        };

        static bool _fits(_text_writer_t *writer)
        {
            writer->too_long = writer->too_long || writer->out->bytes.count > writer->limit;
            return !writer->too_long;
        }

        static bool _write(_text_writer_t *writer, core::string_view_t text)
        {
            return core::append(writer->out, text) && _fits(writer);
        }

        static bool _write_name(_text_writer_t *writer, core::name_t name)
        {
            return _write(writer, core::text_of(writer->interner, name));
        }

        // A struct's, an enum's or a distinct type's name, with its module's path when it is not the root module's.
        static bool _write_type_name(_text_writer_t *writer, uint32_t definition)
        {
            const symbol_row_t &row = symbol(writer->model, {definition});
            if (row.module != 0 && (!_write(writer, core::at(&writer->program->modules, row.module).path) || !_write(writer, core::text("."))))
            {
                return false;
            }
            // A generic type's instance by its name with its arguments, `stack[int]` (plans/006-abstraction 03 R8).
            if ((row.flags & SYMBOL_INSTANCE) != 0 && (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration))
            {
                return _write(writer, core::at(&writer->model->types.names, row.type._value));
            }
            return _write_name(writer, row.name);
        }

        bool append_written_operand(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type)
        {
            bool grouped = kind_of(&model->types, type) == type_kind_t::result;
            return (!grouped || core::append_byte(out, '(')) && append_written_type(out, model, program, type) && (!grouped || core::append_byte(out, ')'));
        }

        bool append_written_type(core::string_builder_t *out, const model_t *model, const program_t *program, type_t type)
        {
            const type_table_t *table = &model->types;
            type_t whole = type;
            bool written = true;
            for (type_kind_t kind = kind_of(table, type); written && (kind == type_kind_t::optional || kind == type_kind_t::array || kind == type_kind_t::fixed); kind = kind_of(table, type))
            {
                if (kind == type_kind_t::fixed)
                {
                    // `[N]` (005/06 R12).
                    written = core::append(out, core::text("[")) && core::append_unsigned(out, fixed_length(table, type)) && core::append(out, core::text("]"));
                    type = fixed_element(table, type);
                    continue;
                }
                written = core::append(out, core::text(kind == type_kind_t::optional ? "?" : "[]"));
                type = kind == type_kind_t::optional ? optional_value(table, type) : array_element(table, type);
            }
            type_kind_t kind = kind_of(table, type);
            if (written && kind == type_kind_t::result && !same(whole, type))
            {
                return append_written_operand(out, model, program, type);
            }
            if (written && kind == type_kind_t::map)
            {
                // `[K: V]`, each written as a type is; a type's nesting is the parser's, which bounds the recursion.
                return core::append_byte(out, '[') && append_written_type(out, model, program, map_key(table, type)) && core::append(out, core::text(": ")) &&
                       append_written_type(out, model, program, map_value(table, type)) && core::append_byte(out, ']');
            }
            if (written && (kind == type_kind_t::structure || kind == type_kind_t::distinct || kind == type_kind_t::enumeration))
            {
                uint32_t definition = kind == type_kind_t::structure ? structure_symbol(table, type) : kind == type_kind_t::distinct ? distinct_symbol(table, type) : enumeration_symbol(table, type);
                uint32_t module = symbol(model, {definition}).module;
                written = module == 0 || (core::append(out, core::at(&program->modules, module).path) && core::append_byte(out, '.'));
                return written && core::append(out, core::at(&table->names, type._value));
            }
            if (written && kind == type_kind_t::result)
            {
                // `(layout, gfx.point) or parse_error`: its success as a signature writes its results; a result's
                // nesting is the parser's, which bounds the recursion.
                type_t success = result_success(table, type);
                bool several = kind_of(table, success) == type_kind_t::results;
                uint32_t count = several ? result_count(table, success) : 1;
                written = !several || core::append_byte(out, '(');
                for (uint32_t index = 0; index < count && written; index++)
                {
                    written = (index == 0 || core::append(out, core::text(", "))) && (several ? append_written_type(out, model, program, result_at(table, success, index)) : append_written_operand(out, model, program, success));
                }
                written = written && (!several || core::append_byte(out, ')'));
                return written && core::append(out, core::text(" or ")) && append_written_operand(out, model, program, result_error(table, type));
            }
            return written && append_type_name(out, table, type);
        }

        // A string inside another value: its quoted literal, a piece at a time.
        static bool _write_quoted(_text_writer_t *writer, core::string_view_t text)
        {
            bool written = _write(writer, core::text("\""));
            for (uint32_t at = 0; written && at < text.length; at += _QUOTED_PIECE)
            {
                uint32_t length = text.length - at < _QUOTED_PIECE ? text.length - at : _QUOTED_PIECE;
                written = core::append_escaped(writer->out, {.data = text.data + at, .length = length}) && _fits(writer);
            }
            return written && _write(writer, core::text("\""));
        }

        // A scalar of `type`: 03's form, or the specifier's for an integer or a float written directly.
        static bool _write_scalar(_text_writer_t *writer, type_t type, uint64_t bits, const core::format_specifier_t *specifier)
        {
            core::string_builder_t *out = writer->out;
            bool written = false;
            switch (kind_of(&writer->model->types, type))
            {
            case type_kind_t::boolean:
                written = core::append(out, bits ? core::text("true") : core::text("false"));
                break;
            case type_kind_t::int8:
            case type_kind_t::int16:
            case type_kind_t::int32:
            case type_kind_t::int64:
                written = core::append_integer(out, static_cast<int64_t>(bits), specifier ? core::integer_format(*specifier) : core::integer_format_t{});
                break;
            case type_kind_t::uint8:
            case type_kind_t::uint16:
            case type_kind_t::uint32:
            case type_kind_t::uint64:
                written = core::append_unsigned(out, bits, specifier ? core::integer_format(*specifier) : core::integer_format_t{});
                break;
            case type_kind_t::float32:
                written = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)), specifier ? core::float_format(*specifier) : core::float_format_t{});
                break;
            case type_kind_t::float64:
                written = core::append_float(out, core::float64_of(bits), specifier ? core::float_format(*specifier) : core::float_format_t{});
                break;
            default:
                PYCO_SCRIPT_ASSERT(false, "a scalar type");
                break;
            }
            return written && _fits(writer);
        }

        static bool _push(_text_writer_t *writer, const _open_value_t &value)
        {
            return core::push(&writer->open, value);
        }

        // Writes a value, or its opening, leaving it open for its children. `direct` for the value interpolated, which
        // alone writes a string as its text and takes the specifier.
        static bool _write_value(_text_writer_t *writer, type_t type, value_t value, bool direct, const core::format_specifier_t *specifier)
        {
            const model_t *model = writer->model;
            const type_table_t *types = &model->types;
            for (;;)
            {
                switch (kind_of(types, type))
                {
                case type_kind_t::string:
                {
                    core::string_view_t text = string_constant(model, value);
                    if (!direct)
                    {
                        return _write_quoted(writer, text);
                    }
                    if (!joined_string_fits(writer->out->bytes.count, text.length) || writer->out->bytes.count + uint64_t{text.length} > writer->limit)
                    {
                        writer->too_long = true;
                        return false;
                    }
                    return _write(writer, text);
                }
                case type_kind_t::distinct:
                {
                    uint32_t definition = distinct_symbol(types, type);
                    return _write_type_name(writer, definition) && _write(writer, core::text("(")) && _push(writer, {.form = _open_form_t::distinct, .type = type, .value = value, .next = 0, .count = 1, .first = 0});
                }
                case type_kind_t::structure:
                {
                    uint32_t definition = structure_symbol(types, type);
                    uint32_t fields = symbol(model, {definition}).field_count;
                    if (!_write_type_name(writer, definition))
                    {
                        return false;
                    }
                    if (fields == 0)
                    {
                        return _write(writer, core::text(" {}"));
                    }
                    return _write(writer, core::text(" { ")) && _push(writer, {.form = _open_form_t::structure, .type = type, .value = value, .next = 0, .count = fields, .first = definition + 1});
                }
                case type_kind_t::enumeration:
                {
                    uint32_t definition = enumeration_symbol(types, type);
                    const symbol_row_t &enumeration = symbol(model, {definition});
                    if (!has_payloads(types, type))
                    {
                        // A case found by its value, which a constant of the enum always holds; a tag of no case is
                        // written as its integer (R25), which only bytecode made by hand can hold.
                        uint64_t bits = constant(model, value).bits;
                        for (uint32_t index = 0; index < enumeration.field_count; index++)
                        {
                            const symbol_row_t &candidate = symbol(model, {definition + 1 + index});
                            if (candidate.value._value != 0 && constant(model, candidate.value).bits == bits)
                            {
                                return _write_type_name(writer, definition) && _write(writer, core::text(".")) && _write_name(writer, candidate.name);
                            }
                        }
                        return _write_scalar(writer, enumeration_underlying(types, type), bits, nullptr);
                    }
                    uint64_t tag = constant(model, member(model, value, 0)).bits;
                    PYCO_SCRIPT_ASSERT(tag < enumeration.field_count, "a constant's case is one of its enum's");
                    const symbol_row_t &found = symbol(model, {definition + 1 + static_cast<uint32_t>(tag)});
                    if (!_write_type_name(writer, definition) || !_write(writer, core::text(".")) || !_write_name(writer, found.name))
                    {
                        return false;
                    }
                    if (found.field_count == 0)
                    {
                        return true;
                    }
                    return _write(writer, core::text("(")) && _push(writer, {.form = _open_form_t::payload, .type = type, .value = value, .next = 0, .count = found.field_count, .first = found.first_field});
                }
                case type_kind_t::optional:
                {
                    if (constant(model, member(model, value, 1)).bits == 0)
                    {
                        return _write(writer, core::text("none"));
                    }
                    type_t held = optional_value(types, type);
                    if (is_optional(types, held))
                    {
                        return _write(writer, core::text("some(")) && _push(writer, {.form = _open_form_t::wrapped, .type = held, .value = member(model, value, 0), .next = 0, .count = 1, .first = 0});
                    }
                    // Its value's text form, inside the optional: a string quoted.
                    type = held;
                    value = member(model, value, 0);
                    direct = false;
                    specifier = nullptr;
                    continue;
                }
                case type_kind_t::array:
                case type_kind_t::fixed:
                {
                    // `[1, 2, 3]`, its strings quoted; the empty one written with its type, `[]int{}` or `[0]int{}`
                    // (10, R12). A fixed array's length is its type's, its repeated form one member for all (005/06
                    // R35).
                    uint32_t length = kind_of(&model->types, type) == type_kind_t::fixed ? fixed_length(&model->types, type) : array_length(model, value);
                    if (length == 0)
                    {
                        return append_written_type(writer->out, model, writer->program, type) && _write(writer, core::text("{}"));
                    }
                    return _write(writer, core::text("[")) && _push(writer, {.form = _open_form_t::array, .type = type, .value = value, .next = 0, .count = length, .first = 0});
                }
                case type_kind_t::map:
                {
                    // `["ana": 4, "cy": 1]` in insertion order, its strings quoted; the empty one written with its
                    // type, `[string: int]{}` (10, 005/07).
                    uint32_t length = array_length(model, value);
                    if (length == 0)
                    {
                        return append_written_type(writer->out, model, writer->program, type) && _write(writer, core::text("{}"));
                    }
                    return _write(writer, core::text("[")) && _push(writer, {.form = _open_form_t::map, .type = type, .value = value, .next = 0, .count = 2 * length, .first = 0});
                }
                case type_kind_t::vector:
                case type_kind_t::quaternion:
                case type_kind_t::matrix:
                    // `vec3(1.0, 2.0, 3.0)`, `ivec2(6, 8)`, `quat(0.0, 0.0, 0.0, 1.0)`, each component as its scalar is
                    // written; a matrix by its columns, `mat3(vec3(1.0, 0.0, 0.0), ...)` (10, 15).
                    return append_type_name(writer->out, types, type) && _write(writer, core::text("(")) &&
                           _push(writer, {.form = _open_form_t::vector, .type = type, .value = value, .next = 0, .count = math_members(types, type), .first = 0});
                case type_kind_t::result:
                {
                    if (constant(model, member(model, value, 0)).bits != RESULT_OK)
                    {
                        return _write(writer, core::text("failed(")) && _push(writer, {.form = _open_form_t::wrapped, .type = result_error(types, type), .value = member(model, value, 1), .next = 0, .count = 1, .first = 0});
                    }
                    type_t success = result_success(types, type);
                    if (kind_of(types, success) == type_kind_t::results)
                    {
                        return _write(writer, core::text("ok(")) && _push(writer, {.form = _open_form_t::several, .type = success, .value = value, .next = 0, .count = result_count(types, success), .first = 0});
                    }
                    return _write(writer, core::text("ok(")) && _push(writer, {.form = _open_form_t::wrapped, .type = success, .value = member(model, value, 1), .next = 0, .count = 1, .first = 0});
                }
                default:
                    return _write_scalar(writer, type, constant(model, value).bits, direct ? specifier : nullptr);
                }
            }
        }

        text_form_t append_text_form(core::string_builder_t *out, const model_t *model, const program_t *program, const core::interner_t *interner, type_t type, value_t value,
                                     const core::format_specifier_t *specifier, uint64_t limit)
        {
            uint32_t count_before = out->bytes.count;
            _text_writer_t writer = {.out = out, .model = model, .program = program, .interner = interner, .limit = limit, .open = {.allocator = model->allocator}, .too_long = false};
            // On the writer's own stack of open values (K3), so a value nested however deep is written in constant
            // native stack.
            bool written = _write_value(&writer, type, value, true, specifier);
            while (written && writer.open.count > 0)
            {
                _open_value_t &top = writer.open.data[writer.open.count - 1];
                if (top.next == top.count)
                {
                    written = _write(&writer, top.form == _open_form_t::structure ? core::text(" }") : top.form == _open_form_t::array || top.form == _open_form_t::map ? core::text("]") : core::text(")"));
                    writer.open.count--;
                    continue;
                }
                uint32_t index = top.next++;
                written = index == 0 || _write(&writer, top.form == _open_form_t::map && index % 2 == 1 ? core::text(": ") : core::text(", "));
                type_t child = TYPE_NONE;
                value_t held = {0};
                switch (top.form)
                {
                case _open_form_t::distinct:
                    child = distinct_base(&model->types, top.type);
                    held = top.value;
                    break;
                case _open_form_t::structure:
                {
                    const symbol_row_t &field = symbol(model, {top.first + index});
                    written = written && _write(&writer, core::text(".")) && _write_name(&writer, field.name) && _write(&writer, core::text(" = "));
                    child = field.type;
                    held = member(model, top.value, index);
                    break;
                }
                case _open_form_t::payload:
                    child = symbol(model, {top.first + index}).type;
                    held = member(model, top.value, 1 + index);
                    break;
                case _open_form_t::wrapped:
                    child = top.type;
                    held = top.value;
                    break;
                case _open_form_t::several:
                    child = result_at(&model->types, top.type, index);
                    held = member(model, top.value, 1 + index);
                    break;
                case _open_form_t::array:
                    child = is_fixed(&model->types, top.type) ? fixed_element(&model->types, top.type) : array_element(&model->types, top.type);
                    held = member(model, top.value, array_length(model, top.value) == 1 ? 0 : index);
                    break;
                case _open_form_t::map:
                    child = index % 2 == 0 ? map_key(&model->types, top.type) : map_value(&model->types, top.type);
                    held = member(model, top.value, index);
                    break;
                case _open_form_t::vector:
                    child = is_matrix(&model->types, top.type) ? matrix_column(&model->types, top.type) : is_quaternion(&model->types, top.type) ? TYPE_FLOAT32 : vector_component(&model->types, top.type);
                    held = member(model, top.value, index);
                    break;
                }
                // `top` may move as the stack grows: nothing reads it past here.
                written = written && _write_value(&writer, child, held, false, nullptr);
            }
            core::destroy(&writer.open);
            if (written)
            {
                return text_form_t::written;
            }
            out->bytes.count = count_before; // as it was
            return writer.too_long ? text_form_t::too_long : text_form_t::refused;
        }

        // ---- the checker --------------------------------------------------------------------------------------------

        // A specifier's part, from `start` to `end` of its text, as a range of the source.
        static source::range_t _part(source::range_t specifier, uint32_t start, uint32_t end)
        {
            return {.start = {specifier.start._value + start}, .end = {specifier.start._value + end}};
        }

        // What a specifier's parts suit (10's table): the padding and the width integers and floats, the precision and
        // `e` floats, `x` and `b` integers. A distinct type, an enum, `bool` and a string suit none: 10 names integers
        // and floats, and a distinct value's text form is its conversion, `meters(2.5)`, which no part can pad as one.
        enum class _formats_t : uint32_t
        {
            none = 0,
            integer,
            floating,
        };

        static _formats_t _formats(const _checker_t *checker, type_t type)
        {
            switch (kind_of(&checker->model->types, type))
            {
            case type_kind_t::int8:
            case type_kind_t::int16:
            case type_kind_t::int32:
            case type_kind_t::int64:
            case type_kind_t::uint8:
            case type_kind_t::uint16:
            case type_kind_t::uint32:
            case type_kind_t::uint64:
                return _formats_t::integer;
            case type_kind_t::float32:
            case type_kind_t::float64:
                return _formats_t::floating;
            default:
                return _formats_t::none;
            }
        }

        // An interpolation's specifier, the token after its `:`: E1002 for one not of 10's grammar, with a fix for
        // Python's last `f` or `d`; E9921 at a width or a precision past 65,535, each its own; E1003 at the first other
        // part that does not suit `type` (TYPE_ERROR: none is checked). False when it is in error.
        static bool _check_specifier(_checker_t *checker, const _context_t &context, uint32_t token, type_t type)
        {
            source::range_t range = _token_range(context, token);
            core::string_view_t text = _text(checker, range);
            core::format_specifier_t specifier = {};
            core::specifier_error_t error = core::parse_format_specifier(text, &specifier);
            if (error != core::specifier_error_t::none)
            {
                diagnostics::report(checker->diagnostics, code_t::e1002, range, text);
                if (error == core::specifier_error_t::python_form)
                {
                    // Its spelling without the letter; with nothing left, the `:` goes too.
                    core::string_view_t kept = {.data = text.data, .length = text.length - 1};
                    source::range_t replaced = kept.length > 0 ? range : source::range_t{.start = {range.start._value - 1}, .end = range.end};
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("drop the last letter"));
                    diagnostics::edit(checker->diagnostics, replaced, kept);
                }
                return false;
            }
            bool wide = specifier.has_width && specifier.width > core::FORMAT_FIELD_MAXIMUM;
            bool precise = specifier.has_precision && specifier.precision > core::FORMAT_FIELD_MAXIMUM;
            if (wide)
            {
                diagnostics::report(checker->diagnostics, code_t::e9921, _part(range, 0, specifier.padding_end));
            }
            if (precise)
            {
                diagnostics::report(checker->diagnostics, code_t::e9921, _part(range, specifier.padding_end, specifier.precision_end));
            }
            if (same(type, TYPE_ERROR))
            {
                return !wide && !precise;
            }
            // No constraint gives a type parameter's value a specifier, nor a value whose type mentions one: every
            // type a constraint admits takes it by hand, a distinct type among them, which takes none (plans/
            // 006-abstraction 03 R21, AQ455). E1404 with no fix, as a conversion's.
            if (mentions_parameter(&checker->model->types, type))
            {
                _no_constraint_allows(checker, range, "a format specifier is an integer's or a float's, and a type parameter may be a distinct type, whose value takes none (10, 16)");
                return false;
            }
            _formats_t formats = _formats(checker, type);
            bool padded = specifier.zero_pad || specifier.has_width;
            bool lettered = specifier.letter != core::specifier_letter_t::none;
            bool letter_suits = specifier.letter == core::specifier_letter_t::scientific ? formats == _formats_t::floating : formats == _formats_t::integer;
            // The first part that does not suit, one already past its limit (E9921) left as it was reported.
            if (padded && formats == _formats_t::none && !wide)
            {
                diagnostics::report(checker->diagnostics, code_t::e1003, _part(range, 0, specifier.padding_end));
                return false;
            }
            if (specifier.has_precision && formats != _formats_t::floating && !precise)
            {
                diagnostics::report(checker->diagnostics, code_t::e1003, _part(range, specifier.padding_end, specifier.precision_end));
                return false;
            }
            if (lettered && !letter_suits)
            {
                diagnostics::report(checker->diagnostics, code_t::e1003, _part(range, specifier.precision_end, static_cast<uint32_t>(text.length)));
                return false;
            }
            return !wide && !precise;
        }

        // Folds an interpolated string whose every part is constant and checked: its pieces in order, each held to the
        // memory compile-time evaluation has left (R38), so a text form never writes far past it, a fixed array's
        // repeated form's of any length among them (R35); past it E9903 at the string, and after E9903 nothing.
        static _operand_t _fold(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            if (checker->fold_limited)
            {
                return ERROR_OPERAND;
            }
            uint64_t left = FOLD_MEMORY_MOST - checker->folded_bytes;
            core::string_builder_t text = {};
            text.bytes.allocator = checker->allocator;
            text_form_t result = text_form_t::written;
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = 0; index < count && result == text_form_t::written; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                if (_kind(context, part) == syntax::node_kind_t::string_part)
                {
                    const syntax::token_t &token = core::at(&context.tree->tokens.tokens, _node(context, part).first_token);
                    core::string_view_t piece = core::at(&context.tree->tokens.strings, token.payload);
                    if (uint64_t{text.bytes.count} + piece.length > left)
                    {
                        result = text_form_t::too_long;
                    }
                    else if (!core::append(&text, piece))
                    {
                        result = text_form_t::refused;
                    }
                    continue;
                }
                uint32_t expression = syntax::child(context.tree, part, 0);
                core::format_specifier_t specifier = {};
                bool formatted = (_node(context, part).flags & syntax::NODE_FORMATTED) != 0;
                if (formatted)
                {
                    core::specifier_error_t error = core::parse_format_specifier(_text(checker, _token_range(context, _node(context, part).last_token)), &specifier);
                    PYCO_SCRIPT_ASSERT(error == core::specifier_error_t::none, "a folded interpolation's specifier is checked");
                    PYCO_SCRIPT_UNUSED(error); // checked by the assert only
                }
                // The part as the table being checked records it: an instance's own, where its `T` is its argument,
                // never the generic's, where a `T`'s part holds no value.
                type_t type = core::at(&context.side->types, _place(context, expression));
                value_t value = core::at(&context.side->values, _place(context, expression));
                result = append_text_form(&text, checker->model, checker->program, checker->interner, type, value, formatted ? &specifier : nullptr, left);
            }
            _operand_t folded = ERROR_OPERAND;
            if (result == text_form_t::too_long || (result == text_form_t::written && !_fold_within(checker, _fold_limit_t::memory, text.bytes.count, _range(context, node))))
            {
                // Past the memory left: E9903 at the string, once a compile (R38).
                PYCO_SCRIPT_UNUSED(result == text_form_t::too_long && _fold_within(checker, _fold_limit_t::memory, left + 1, _range(context, node)));
                result = text_form_t::too_long;
            }
            else if (result == text_form_t::refused)
            {
                _refused(checker);
            }
            else
            {
                value_t value = _string_value(checker, core::view(&text));
                folded = value._value != 0 ? _operand_t{.type = TYPE_STRING, .value = value} : ERROR_OPERAND;
            }
            core::destroy(&text);
            return folded;
        }

        _operand_t _interpolated_string(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            bool failed = false;
            bool constant = true;
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                if (_kind(context, part) != syntax::node_kind_t::interpolation)
                {
                    continue;
                }
                uint32_t expression = syntax::child(context.tree, part, 0);
                _operand_t operand = _defaulted(checker, context, expression, _expression(checker, context, expression, TYPE_NONE));
                if (!same(operand.type, TYPE_ERROR) && kind_of(&checker->model->types, operand.type) == type_kind_t::signature)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1004, _range(context, expression));
                    operand = ERROR_OPERAND;
                }
                else if (!same(operand.type, TYPE_ERROR) && _interface_held(checker, operand.type, code_t::e1004, _range(context, expression), core::text("text form")))
                {
                    // An interface value, or a value that holds one, has no text form (10, plans/006-abstraction 02
                    // R20, AQ431), its note naming the place.
                    operand = ERROR_OPERAND;
                }
                else if (!same(operand.type, TYPE_ERROR) && !_held_cases_needed(checker, operand.type))
                {
                    operand = ERROR_OPERAND; // in a cycle with a case it writes by its value (AQ521), E0210 at its end
                }
                failed = failed || same(operand.type, TYPE_ERROR);
                constant = constant && operand.value._value != 0;
                if ((_node(context, part).flags & syntax::NODE_FORMATTED) != 0 && !_check_specifier(checker, context, _node(context, part).last_token, operand.type))
                {
                    failed = true;
                }
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            if (constant)
            {
                return _fold(checker, context, node);
            }
            // Made at run time (R7): each literal piece a constant of its own at its part, which the IR's builder
            // appends.
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                if (_kind(context, part) != syntax::node_kind_t::string_part)
                {
                    continue;
                }
                const syntax::token_t &token = core::at(&context.tree->tokens.tokens, _node(context, part).first_token);
                value_t piece = _string_value(checker, core::at(&context.tree->tokens.strings, token.payload));
                if (piece._value == 0)
                {
                    return ERROR_OPERAND;
                }
                _record(context, part, TYPE_STRING, piece);
            }
            return {.type = TYPE_STRING, .value = {0}};
        }
    } // namespace semantic
} // namespace pyco_script
