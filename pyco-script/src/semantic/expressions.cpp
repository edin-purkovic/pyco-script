// semantic/expressions.cpp - the expression checker (checker.h, plans/003 04 R3): every form a constant or a body can
// hold, typed by 03's operand rules and folded when its operands are constant. The rules never ask whether an operand
// is constant, so bodies are checked by the same code (05 R3), their locals and parameters typed values that are not
// constant.
//
// An untyped constant stays untyped while it meets only other untyped constants, exactly (integers, V11) or in both
// float types at once (floats, 02 and 04 C4), and takes a type where it is used: beside a typed operand, in a
// conversion, or by 03's other rules (_adapt). A chain such as `1 + 2 + x` is one node, read left to right as the tree
// a left-associative grammar gives, so its leading untyped operands fold together before they meet `x`.
//
// One mistake is one diagnostic (V3): an operand of the error type makes its expression the error type, quietly.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- untyped values -----------------------------------------------------------------------------------------

        // An untyped integer constant in a float type, for float arithmetic or a float's place: exact, or a fit error.
        static bool _integer_as_float(const core::exact_integer_t &integer, uint32_t slot, uint64_t *bits)
        {
            bool exact = false;
            if (slot == 0)
            {
                bool finite = false;
                float32_t value = core::to_float32(integer, &exact, &finite);
                *bits = core::bits_of(value);
                return exact && finite;
            }
            *bits = core::bits_of(core::to_float64(integer, &exact));
            return exact;
        }

        // An operand of an untyped float operation in one float type: its bits, or its error. An operand that does not
        // fit the type (E0304) is an error at the operand, not at the use that gave the type (AI1): `record` is its
        // record, made at the first type it fails and shared by both.
        static _float_error_t _operand_in(_checker_t *checker, const _context_t &context, const _side_t &side, uint32_t slot, uint32_t *record, uint64_t *bits)
        {
            const constant_t &constant = _constant(checker, side.operand.value);
            _float_error_t error = {};
            if (same(constant.type, TYPE_UNTYPED_INTEGER))
            {
                if (!_integer_as_float(constant.integer, slot, bits))
                {
                    error = {.code = code_t::e0304, .computation = 0};
                }
            }
            else
            {
                *bits = slot == 0 ? core::bits_of(constant.as_float32) : core::bits_of(constant.as_float64);
                error = _float_detail(checker, side.operand.value).errors[slot];
            }
            if (error.code != code_t::none && error.computation == 0)
            {
                if (*record == 0)
                {
                    *record = _computation(checker, error.code, context.file, side.range);
                }
                error.computation = *record;
            }
            return error;
        }

        static type_t _slot_type(uint32_t slot)
        {
            return slot == 0 ? TYPE_FLOAT32 : TYPE_FLOAT64;
        }

        // An untyped float operation, computed in each float type (C4): each type's error is its operands' first, or
        // E0309 where this operation makes an infinity or NaN from finite operands (C2), one computation for both.
        static _operand_t _untyped_float_binary(_checker_t *checker, const _context_t &context, _operator_t operation, const _side_t &left, const _side_t &right, source::range_t range)
        {
            _float_detail_t detail = {};
            uint64_t results[2] = {};
            uint32_t computation = 0;
            uint32_t records[2] = {}; // each operand's E0304
            for (uint32_t slot = 0; slot < 2; slot++)
            {
                uint64_t first = 0;
                uint64_t second = 0;
                _float_error_t error = _operand_in(checker, context, left, slot, &records[0], &first);
                if (error.code == code_t::none)
                {
                    error = _operand_in(checker, context, right, slot, &records[1], &second);
                }
                if (error.code != code_t::none)
                {
                    detail.errors[slot] = error;
                    continue;
                }
                type_t type = _slot_type(slot);
                PYCO_SCRIPT_UNUSED(_fold_binary(type, operation, first, second, &results[slot])); // floats never trap
                if (_is_finite(type, first) && _is_finite(type, second) && !_is_finite(type, results[slot]))
                {
                    if (computation == 0)
                    {
                        computation = _computation(checker, code_t::e0309, context.file, range);
                    }
                    detail.errors[slot] = {.code = code_t::e0309, .computation = computation};
                }
            }
            value_t value = _float_value(checker, core::float32_of(static_cast<uint32_t>(results[0])), core::float64_of(results[1]), detail);
            return {.type = TYPE_UNTYPED_FLOAT, .value = value};
        }

        // A constant ternary's chosen arm as the untyped float its arms make: an integer arm in each float type, and an
        // arm that does not fit one an error at the arm (AI1). The value is not a literal's, so a conversion to an
        // integer type computes it as a `float` first (C1).
        static value_t _arm_as_untyped_float(_checker_t *checker, const _context_t &context, const _side_t &arm)
        {
            _float_detail_t detail = {};
            uint64_t bits[2] = {};
            uint32_t record = 0;
            for (uint32_t slot = 0; slot < 2; slot++)
            {
                detail.errors[slot] = _operand_in(checker, context, arm, slot, &record, &bits[slot]);
            }
            return _float_value(checker, core::float32_of(static_cast<uint32_t>(bits[0])), core::float64_of(bits[1]), detail);
        }

        // ---- adaptation ---------------------------------------------------------------------------------------------

        // A member's signature written as its interface has it, `mutable ` first where it is (E1301's notes).
        static bool _append_member(_checker_t *checker, core::string_builder_t *out, symbol_t member)
        {
            const symbol_row_t &row = _row(checker, member);
            return ((row.flags & SYMBOL_MUTABLE) == 0 || core::append(out, core::text("mutable "))) && append_type_name(out, &checker->model->types, row.type);
        }

        // A method's signature without its receiver, as a member would be written, `mutable ` first where it is.
        static bool _append_method(_checker_t *checker, core::string_builder_t *out, symbol_t method)
        {
            type_table_t *types = &checker->model->types;
            type_t signature = _row(checker, method).type;
            core::array_t<type_t> parameters = {.allocator = checker->allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 1; index < parameter_count(types, signature) && kept; index++)
            {
                kept = core::push(&parameters, parameter_type(types, signature, index)) && core::push(&modes, parameter_mode(types, signature, index));
            }
            type_t tail = TYPE_ERROR;
            kept = kept && intern_signature(types, {.data = parameters.data, .count = parameters.count}, {.data = modes.data, .count = modes.count}, result_type(types, signature), &tail);
            core::destroy(&parameters);
            core::destroy(&modes);
            return kept && ((_row(checker, method).flags & SYMBOL_MUTABLE) == 0 || core::append(out, core::text("mutable "))) && append_type_name(out, types, tail);
        }

        // Whether a method meets a member (13, plans/006-abstraction 02 R8): its parameters after the receiver the
        // member's, each by type and mode, the same result, and `mutable` exactly where the member is.
        static bool _meets(_checker_t *checker, symbol_t method, symbol_t member)
        {
            if (!_signature_needed(checker, method) || !_signature_needed(checker, member))
            {
                return true; // in the cycle of the node being checked, its E0210 the report (006/04 R17)
            }
            const type_table_t *types = &checker->model->types;
            const symbol_row_t &own = _row(checker, method);
            const symbol_row_t &wanted = _row(checker, member);
            if ((own.flags & SYMBOL_MUTABLE) != (wanted.flags & SYMBOL_MUTABLE) || parameter_count(types, own.type) != parameter_count(types, wanted.type) + 1 ||
                !same(result_type(types, own.type), result_type(types, wanted.type)))
            {
                return false;
            }
            for (uint32_t index = 0; index < parameter_count(types, wanted.type); index++)
            {
                if (!same(parameter_type(types, own.type, index + 1), parameter_type(types, wanted.type, index)) || parameter_mode(types, own.type, index + 1) != parameter_mode(types, wanted.type, index))
                {
                    return false;
                }
            }
            return true;
        }

        bool _type_walk(_checker_t *checker)
        {
            uint32_t types = static_cast<uint32_t>(checker->model->types.rows.count);
            if (checker->type_marks.count < types && (!core::reserve_grown(&checker->type_marks, types) || !core::resize(&checker->type_marks, types)))
            {
                _refused(checker);
                return false;
            }
            checker->type_walks++;
            return true;
        }

        bool _type_met(_checker_t *checker, type_t type)
        {
            uint32_t &mark = core::at(&checker->type_marks, type._value);
            bool met = mark == checker->type_walks;
            mark = checker->type_walks;
            return met;
        }

        // A part of a value's type that `_held_interface` has yet to open: its type, and how the part that holds it
        // reaches it, a field, a case's field, an element or a key.
        struct _held_part_t
        {
            type_t type;
            uint32_t above;    // the part that holds it, by its place among the walk's, itself for the first
            symbol_t one;      // the case of a payload's field
            symbol_t field;    // a struct's field, or a payload's
            const char *place; // `[_]` for an element or a map's value, `{key}` for a map's key
        };

        static bool _part_held(core::array_t<_held_part_t> *parts, _held_part_t part)
        {
            return part.type._value < BUILT_IN_TYPE_COUNT || core::push(parts, part); // a scalar, a string and the error type hold none
        }

        // The parts `type` holds, in their order, added to `parts`; `above` is its own place there.
        static bool _parts_held(_checker_t *checker, type_t type, uint32_t above, core::array_t<_held_part_t> *parts)
        {
            const type_table_t *types = &checker->model->types;
            switch (kind_of(types, type))
            {
            case type_kind_t::distinct:
                return _part_held(parts, {.type = distinct_base(types, type), .above = above, .one = {0}, .field = {0}, .place = ""});
            case type_kind_t::optional:
                return _part_held(parts, {.type = optional_value(types, type), .above = above, .one = {0}, .field = {0}, .place = ""});
            case type_kind_t::array:
                return _part_held(parts, {.type = array_element(types, type), .above = above, .one = {0}, .field = {0}, .place = "[_]"});
            case type_kind_t::fixed:
                return _part_held(parts, {.type = fixed_element(types, type), .above = above, .one = {0}, .field = {0}, .place = "[_]"});
            case type_kind_t::map:
                return _part_held(parts, {.type = map_key(types, type), .above = above, .one = {0}, .field = {0}, .place = "{key}"}) &&
                       _part_held(parts, {.type = map_value(types, type), .above = above, .one = {0}, .field = {0}, .place = "[_]"});
            case type_kind_t::result:
            {
                type_t success = result_success(types, type);
                bool several = kind_of(types, success) == type_kind_t::results;
                uint32_t count = several ? result_count(types, success) : 1;
                bool kept = true;
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    kept = _part_held(parts, {.type = several ? result_at(types, success, index) : success, .above = above, .one = {0}, .field = {0}, .place = ""});
                }
                return kept && _part_held(parts, {.type = result_error(types, type), .above = above, .one = {0}, .field = {0}, .place = ""});
            }
            case type_kind_t::structure:
            {
                uint32_t definition = structure_symbol(types, type);
                uint32_t fields = _row(checker, {definition}).field_count;
                bool kept = true;
                for (uint32_t field = definition + 1; field <= definition + fields && kept; field++)
                {
                    kept = _part_held(parts, {.type = _row(checker, {field}).type, .above = above, .one = {0}, .field = {field}, .place = ""});
                }
                return kept;
            }
            case type_kind_t::enumeration:
            {
                uint32_t definition = enumeration_symbol(types, type);
                uint32_t cases = _row(checker, {definition}).field_count;
                bool kept = true;
                for (uint32_t one = definition + 1; one <= definition + cases && kept; one++)
                {
                    const symbol_row_t &row = _row(checker, {one});
                    for (uint32_t field = row.first_field; field < row.first_field + row.field_count && kept; field++)
                    {
                        kept = _part_held(parts, {.type = _row(checker, {field}).type, .above = above, .one = {one}, .field = {field}, .place = ""});
                    }
                }
                return kept;
            }
            default:
                return true;
            }
        }

        bool _held_step_written(_checker_t *checker, symbol_t one, symbol_t field, core::string_view_t place, core::string_builder_t *path)
        {
            bool kept = one._value == 0 || (core::append(path, core::text(".")) && core::append(path, core::text_of(checker->interner, _row(checker, one).name)));
            kept = kept && (field._value == 0 || (core::append(path, core::text(".")) && core::append(path, core::text_of(checker->interner, _row(checker, field).name))));
            return kept && core::append(path, place);
        }

        // The path to the part at `at`, from the walk's first.
        static bool _path_written(_checker_t *checker, const core::array_t<_held_part_t> *parts, uint32_t at, core::string_builder_t *path)
        {
            core::array_t<uint32_t> steps = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t step = at; parts->data[step].above != step && kept; step = parts->data[step].above)
            {
                kept = core::push(&steps, step);
            }
            for (uint32_t index = steps.count; index > 0 && kept; index--)
            {
                const _held_part_t &part = parts->data[steps.data[index - 1]];
                kept = _held_step_written(checker, part.one, part.field, core::text(part.place), path);
            }
            core::destroy(&steps);
            return kept;
        }

        // The first place a value of `type` holds an interface value by value (plans/006-abstraction 02 R20), through
        // every kind in order: a struct's fields, an enum's payload fields in case order, an array's, a fixed array's
        // and a map's elements, a map's key, an optional's value, a result's success values and its error, a distinct
        // type's base. Its path is written to `path`, `.field` for a field, `.case.field` for a payload's, `[_]` for an
        // element or a map's value and `{key}` for a map's key, and the interface to `*found`. A type met before on the
        // way, as a struct holding an array of itself is, holds nothing more there. An explicit stack, its depth no
        // type's: arrays hold types as deep as a program writes them (AQ523, once a call a type).
        static bool _held_interface(_checker_t *checker, type_t type, core::string_builder_t *path, type_t *found)
        {
            const type_table_t *types = &checker->model->types;
            core::array_t<_held_part_t> parts = {.allocator = checker->allocator};
            core::array_t<uint32_t> pending = {.allocator = checker->allocator};
            bool kept = _part_held(&parts, {.type = type, .above = 0, .one = {0}, .field = {0}, .place = ""});
            kept = kept && (parts.count == 0 || core::push(&pending, 0u));
            bool held = false;
            while (kept && !held && pending.count > 0 && !checker->refused)
            {
                uint32_t at = pending.data[--pending.count];
                type_t opened = parts.data[at].type;
                // A type parameter holds what its constraints say it may (plans/006-abstraction 03 R2): it blocks
                // unless it has the constraint the walk's caller needs, `held_needs`, and the caller reports E1404.
                if (is_interface(types, opened) || (is_parameter(types, opened) && !_parameter_has(checker, opened, checker->held_needs)))
                {
                    *found = opened;
                    held = true;
                    kept = _path_written(checker, &parts, at, path);
                }
                else if (!is_parameter(types, opened) && !_type_met(checker, opened))
                {
                    // Its parts are opened before what is pending, the first of them next.
                    uint32_t first = parts.count;
                    kept = _parts_held(checker, opened, at, &parts);
                    for (uint32_t part = parts.count; part > first && kept; part--)
                    {
                        kept = core::push(&pending, part - 1);
                    }
                }
            }
            core::destroy(&parts);
            core::destroy(&pending);
            if (!kept)
            {
                _refused(checker);
            }
            return held && kept;
        }

        // Whether R20's walk finds nothing in `type` that refuses, a parameter it meets asked for `needs`.
        static bool _walk_holds_nothing(_checker_t *checker, type_t type, uint32_t needs)
        {
            checker->held_needs = needs;
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            type_t found = TYPE_NONE;
            bool held = _type_walk(checker) && _held_interface(checker, type, &path, &found);
            core::destroy(&path);
            return !held;
        }

        bool _has_equality(_checker_t *checker, type_t type)
        {
            return _walk_holds_nothing(checker, type, CONSTRAINT_COMPARABLE);
        }

        bool _has_text_form(_checker_t *checker, type_t type)
        {
            return _walk_holds_nothing(checker, type, CONSTRAINT_PRINTABLE);
        }

        void _report_interface_held(_checker_t *checker, type_t type, type_t found, core::string_view_t path, code_t code, source::range_t range, core::string_view_t lacking)
        {
            const type_table_t *types = &checker->model->types;
            diagnostics::report(checker->diagnostics, code, range);
            core::string_builder_t *note = _scratch(checker);
            bool written = core::append(note, core::text("`")) && append_type_name(note, types, type);
            written = written && (path.length == 0 ? core::append(note, core::text("` is an interface value, which has no "))
                                                   : core::append(note, core::text("` holds `")) && append_type_name(note, types, found) && core::append(note, core::text("` at `")) && core::append(note, path) &&
                                                         core::append(note, core::text("`, and an interface value has no ")));
            if (!written || !core::append(note, lacking))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        bool _interface_held(_checker_t *checker, type_t type, code_t code, source::range_t range, core::string_view_t lacking)
        {
            const type_table_t *types = &checker->model->types;
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            type_t found = TYPE_NONE;
            // What a parameter needs here (03 R2, R15): `==` comparable, a text form printable; a constant's form none,
            // since no value of a parameter's type is constant.
            uint32_t needs = code == code_t::e0302 ? CONSTRAINT_COMPARABLE : code == code_t::e1004 ? CONSTRAINT_PRINTABLE : 0;
            checker->held_needs = needs;
            bool held = _type_walk(checker) && _held_interface(checker, type, &path, &found);
            if (held && is_parameter(types, found))
            {
                _parameter_lacks(checker, found, needs, range);
            }
            else if (held)
            {
                _report_interface_held(checker, type, found, core::view(&path), code, range, lacking);
            }
            core::destroy(&path);
            return held;
        }

        // Each member of `target` the type's visible methods do not meet (13, 17 "Modules together"), one E1301 at the
        // value labelled with its type, a note for each: missing, different (both signatures), or not exported. True
        // when it satisfies. A member or a method in error is met quietly, its error reported where it is.
        bool _satisfies(_checker_t *checker, const _context_t &context, source::range_t range, type_t given, type_t target, code_t code)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t definition = interface_symbol(types, target);
            uint32_t members = _row(checker, {definition}).field_count;
            bool reported = false;
            for (uint32_t member = definition + 1; member <= definition + members && !checker->refused; member++)
            {
                // The member's signature made by need, as a method's is, before a note writes it (AQ474).
                if (!_signature_needed(checker, {member}))
                {
                    continue; // in the cycle of the node being checked, its E0210 the report (006/04 R17)
                }
                const symbol_row_t wanted = _row(checker, {member}); // a copy: the method's instance made below moves the rows (AQ561)
                symbol_t method = _type_member(checker, given, wanted.name);
                method = method._value != 0 && _row(checker, method).kind == symbol_kind_t::method ? method : symbol_t{0};
                // A generic type's instance is satisfied by its methods' instances at its arguments, whose signatures
                // name them (14, plans/006-abstraction 03 R8, AQ467).
                method = _instance_member(checker, given, method, range);
                if ((wanted.flags & SYMBOL_ERRONEOUS) || (method._value != 0 && (_row(checker, method).flags & SYMBOL_ERRONEOUS)))
                {
                    continue;
                }
                // A built-in type's own method, where a script's is none (R16, U1): a string's, a distinct string's,
                // an array's, a fixed array's, a map's, by the one table their calls are checked by.
                resolution_t built_in = method._value == 0 ? _built_in_method_of(checker, given, wanted.name) : resolution_t::none;
                _built_in_met_t met = built_in != resolution_t::none ? _built_in_meets(checker, given, built_in, {member}) : _built_in_met_t::differs;
                if (met == _built_in_met_t::meets)
                {
                    continue;
                }
                bool visible = method._value != 0 && (_row(checker, method).module == context.module || (_row(checker, method).flags & SYMBOL_EXPORTED));
                if (visible && _meets(checker, method, {member}))
                {
                    continue;
                }
                if (!reported)
                {
                    diagnostics::report(checker->diagnostics, code, range);
                    core::string_builder_t *label = _scratch(checker);
                    if (!core::append(label, core::text("this is `")) || !append_type_name(label, types, given) || !core::append(label, core::text("`, which does not satisfy `")) ||
                        !append_type_name(label, types, target) || !core::append(label, core::text("`")))
                    {
                        _refused(checker);
                    }
                    diagnostics::label(checker->diagnostics, range, core::view(label));
                    reported = true;
                }
                core::string_builder_t *note = _scratch(checker);
                core::string_view_t name = core::text_of(checker->interner, wanted.name);
                bool written = core::append(note, core::text("`"));
                if (built_in != resolution_t::none)
                {
                    written = written && append_type_name(note, types, given) && core::append(note, core::text(".")) && core::append(note, name) && core::append(note, core::text("` is `")) &&
                              _append_built_in_method(checker, note, given, built_in) &&
                              core::append(note, met == _built_in_met_t::unordered ? core::text("`, which needs its elements or its keys ordered")
                                                 : met == _built_in_met_t::unequal ? core::text("`, which needs its elements' `==`")
                                                 : met == _built_in_met_t::unadded ? core::text("`, which needs elements that `+` adds")
                                                 : met == _built_in_met_t::unbounded ? core::text("`, which needs elements that `min(a, b)` takes")
                                                                                   : core::text("`, and the member is `")) &&
                              (met != _built_in_met_t::differs || (_append_member(checker, note, {member}) && core::append(note, core::text("`"))));
                }
                else if (method._value == 0)
                {
                    written = written && append_type_name(note, types, given) && core::append(note, core::text("` has no method `")) && core::append(note, name) &&
                              core::append(note, core::text("`, which is `")) && _append_member(checker, note, {member}) && core::append(note, core::text("`"));
                }
                else if (!visible)
                {
                    written = written && append_type_name(note, types, given) && core::append(note, core::text(".")) && core::append(note, name) && core::append(note, core::text("` exists but is not exported"));
                }
                else
                {
                    written = written && append_type_name(note, types, given) && core::append(note, core::text(".")) && core::append(note, name) && core::append(note, core::text("` is `")) &&
                              _append_method(checker, note, method) && core::append(note, core::text("`, and the member is `")) && _append_member(checker, note, {member}) && core::append(note, core::text("`"));
                }
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
            }
            return !reported;
        }

        void _converts_to_nothing(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand, type_t target)
        {
            _operand_t typed = _defaulted(checker, context, node, operand);
            if (!same(typed.type, TYPE_ERROR))
            {
                PYCO_SCRIPT_UNUSED(_satisfies(checker, context, _range(context, node), typed.type, target, code_t::e1301));
            }
        }

        // A value where an interface is expected, of another type: the conversion (13). Satisfaction is judged by the
        // type's methods, a script's or a built-in type's (E1301, `failed`; R16), and a satisfied value is converted:
        // its own type kept at the node for the builder, the pair's methods kept once for its table, and each script
        // method used, since the table calls it (no W0203). An interface value of another interface is E1301 with 13's
        // note (U2); a span or a function value is E1103, since the conversion would store it. A node of none is
        // unbuilt: the value in error with nothing reported, so no code a valid program does not have follows from it.
        PYCO_SCRIPT_NOINLINE _converted_t _converted(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target)
        {
            const type_table_t *types = &checker->model->types;
            // An optional, a result and an untyped constant convert to nothing: each is the place's own mismatch
            // (E0802, E0316), never E1301's, since none has methods that could satisfy.
            if (!is_interface(types, target) || same(operand->type, TYPE_ERROR) || same(operand->type, target) || is_optional(types, operand->type) || is_result(types, operand->type) ||
                is_untyped(types, operand->type))
            {
                return _converted_t::none;
            }
            if (is_interface(types, operand->type))
            {
                // U2: the table of the value's own type for the other interface is not known where it converts.
                diagnostics::report(checker->diagnostics, code_t::e1301, range);
                core::string_builder_t *label = _scratch(checker);
                if (!core::append(label, core::text("this is `")) || !append_type_name(label, types, operand->type) || !core::append(label, core::text("`, which does not satisfy `")) ||
                    !append_type_name(label, types, target) || !core::append(label, core::text("`")))
                {
                    _refused(checker);
                }
                diagnostics::label(checker->diagnostics, range, core::view(label));
                diagnostics::note(checker->diagnostics, core::text("an interface value converts to no other interface in this version"));
                *operand = ERROR_OPERAND;
                return _converted_t::failed;
            }
            if (is_parameter(types, operand->type))
            {
                // A type parameter converts to its own interface constraints alone (14, plans/006-abstraction 03 R4):
                // its argument meets them where it is given, so the instance's conversion never fails; to any other
                // interface E1404, its fix adding it. A value of a parameter's type is never constant.
                if (!_parameter_has_interface(checker, operand->type, target))
                {
                    // Its own builder: the report below writes its note into the checker's scratch.
                    core::string_builder_t name = {.bytes = {.allocator = checker->allocator}};
                    if (!append_type_name(&name, types, target))
                    {
                        _refused(checker);
                    }
                    _parameter_lacks_named(checker, operand->type, core::view(&name), range);
                    core::destroy(&name);
                    *operand = ERROR_OPERAND;
                    return _converted_t::failed;
                }
                *operand = {.type = target, .value = {0}};
                if (node != 0)
                {
                    _record(context, node, target, {0});
                }
                return _converted_t::converted;
            }
            if (is_distinct(types, operand->type) && same(representation(types, operand->type), target))
            {
                // A distinct type over this interface converts to it by its written conversion alone, its own methods
                // satisfying no interface it is defined over (R21): E1301, its note the conversion.
                diagnostics::report(checker->diagnostics, code_t::e1301, range);
                core::string_builder_t *label = _scratch(checker);
                if (!core::append(label, core::text("this is `")) || !append_type_name(label, types, operand->type) || !core::append(label, core::text("`, which does not satisfy `")) ||
                    !append_type_name(label, types, target) || !core::append(label, core::text("`")))
                {
                    _refused(checker);
                }
                diagnostics::label(checker->diagnostics, range, core::view(label));
                core::string_builder_t *note = _scratch(checker);
                if (!core::append(note, core::text("`")) || !append_type_name(note, types, operand->type) || !core::append(note, core::text("` is defined over `")) ||
                    !append_type_name(note, types, target) || !core::append(note, core::text("` and becomes one by its conversion, `")) || !append_type_name(note, types, target) ||
                    !core::append(note, core::text("(value)`")))
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                *operand = ERROR_OPERAND;
                return _converted_t::failed;
            }
            // A span converts to no interface: its value would be stored (R16, 11's E1103).
            if (node != 0 && _escapes(checker, context, node, operand, "converted to an interface"))
            {
                *operand = ERROR_OPERAND;
                return _converted_t::failed;
            }
            if (!_satisfies(checker, context, range, operand->type, target, code_t::e1301))
            {
                *operand = ERROR_OPERAND;
                return _converted_t::failed;
            }
            // The methods a member is satisfied by are used by the conversion, as its table calls them, so none is
            // W0203's.
            uint32_t definition = interface_symbol(types, target);
            uint32_t members = _row(checker, {definition}).field_count;
            for (uint32_t member = definition + 1; member <= definition + members; member++)
            {
                symbol_t method = _type_member(checker, operand->type, _row(checker, {member}).name);
                if (method._value != 0 && _row(checker, method).kind == symbol_kind_t::method)
                {
                    _use(checker, method);
                }
            }
            if (node == 0)
            {
                _unbuilt(checker, feature_t::interfaces, context.file, range);
                *operand = ERROR_OPERAND;
                return _converted_t::failed;
            }
            // A type that names a type parameter is converted in its generic's own code, which is never built: its
            // pair is its instances' (03 R3), so none is kept for it (AQ467).
            if (!mentions_parameter(types, operand->type))
            {
                _record_conversion(checker, context, node, *operand, target);
            }
            *operand = {.type = target, .value = {0}};
            // The node's value is the interface value's, never a constant (E1803): the held value's constant, which the
            // node's own check recorded, is the conversion's alone, and `_record` keeps a value it is not given.
            _record(context, node, target, {0});
            core::at(&context.side->values, _place(context, node)) = {0};
            return _converted_t::converted;
        }

        // A `T` where a `?T` is expected (08, 005/04 R2): wrapped once, never twice, an untyped constant taking `T`
        // first, so an `int` for a `??int` is left as it is, for the caller's E0316. A constant's wrapping is a
        // constant, its value then its presence (R8).
        static _adapted_t _wrap(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target)
        {
            const type_table_t *types = &checker->model->types;
            type_t value = optional_value(types, target);
            if (!is_optional(types, operand->type) && _converted(checker, context, node, range, operand, value) == _converted_t::failed)
            {
                return _adapted_t::failed;
            }
            bool untyped = is_untyped(types, operand->type);
            if (!(untyped && !is_optional(types, value)) && !same(operand->type, value))
            {
                return untyped ? _adapted_t::mismatch : _adapted_t::adapted;
            }
            // What waits is typed at its parts, and a constant's value is the wrapped one's alone.
            _adapted_t adapted = untyped ? _adapt(checker, context, operand->value._value == 0 ? node : 0, range, operand, value) : _adapted_t::adapted;
            if (adapted != _adapted_t::adapted)
            {
                return adapted;
            }
            value_t wrapped = {0};
            if (operand->value._value != 0)
            {
                const value_t members[] = {operand->value, _typed_value(checker, TYPE_BOOL, 1)};
                wrapped = _structure_value(checker, target, {.data = members, .count = 2});
            }
            *operand = {.type = target, .value = wrapped};
            if (node != 0)
            {
                _record(context, node, target, wrapped);
                _record_wrap(checker, context, node, value);
            }
            return _adapted_t::adapted;
        }

        // A `T` where a `T or E` of one success value is expected (08, 005/04 R2): wrapped once into `ok`, an untyped
        // constant taking `T` first, never a `?T` (a `5` for a `?int or E` is E0316); a success of several values wraps
        // only at a `return` of them (bodies.cpp). A constant's wrapping is a constant, its tag 0 then its value, as an
        // enum with payloads' case (R8).
        static _adapted_t _wrap_result(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target)
        {
            const type_table_t *types = &checker->model->types;
            type_t success = result_success(types, target);
            if (kind_of(types, success) == type_kind_t::results)
            {
                return _adapted_t::mismatch;
            }
            if (!is_optional(types, operand->type) && !is_result(types, operand->type) && _converted(checker, context, node, range, operand, success) == _converted_t::failed)
            {
                return _adapted_t::failed;
            }
            bool untyped = is_untyped(types, operand->type);
            if (!(untyped && !is_optional(types, success) && !is_result(types, success)) && !same(operand->type, success))
            {
                return untyped ? _adapted_t::mismatch : _adapted_t::adapted; // the caller's E0316, once only (R2)
            }
            _adapted_t adapted = untyped ? _adapt(checker, context, operand->value._value == 0 ? node : 0, range, operand, success) : _adapted_t::adapted;
            if (adapted != _adapted_t::adapted)
            {
                return adapted;
            }
            value_t wrapped = {0};
            if (operand->value._value != 0)
            {
                const value_t members[] = {_typed_value(checker, TYPE_UINT32, RESULT_OK), operand->value};
                wrapped = _structure_value(checker, target, {.data = members, .count = 2});
            }
            *operand = {.type = target, .value = wrapped};
            if (node != 0)
            {
                _record(context, node, target, wrapped);
                _record_wrap(checker, context, node, success);
            }
            return _adapted_t::adapted;
        }

        // Whether what waits, no literal, can be given `target`, a number's or a type parameter's: E1404 at `range` for
        // a parameter that takes no constant (14), once for all its parts.
        static _adapted_t _waiting_taken(_checker_t *checker, source::range_t range, type_t target)
        {
            const type_table_t *types = &checker->model->types;
            if (is_parameter(types, target))
            {
                return _parameter_allows(checker, target, CONSTRAINT_NUMERIC, range) ? _adapted_t::adapted : _adapted_t::failed;
            }
            return is_numeric(types, operand_representation(types, target)) ? _adapted_t::adapted : _adapted_t::mismatch;
        }

        // `_adapt` of what waits at `node` (AQ685).
        PYCO_SCRIPT_NOINLINE static _adapted_t _adapt_waiting(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target)
        {
            PYCO_SCRIPT_ASSERT(node != 0, "what waits stands at a node, or is a chain's prefix (`_adapt_side`)");
            const type_table_t *types = &checker->model->types;
            if (_literal_waits(types, operand->type))
            {
                target = _unwrapped(types, target);
                target = _takes_waiting(checker, target, operand->type, false) ? target : _default_type(checker, operand->type);
            }
            else
            {
                _adapted_t taken = _waiting_taken(checker, range, target);
                if (taken != _adapted_t::adapted)
                {
                    *operand = taken == _adapted_t::failed ? ERROR_OPERAND : *operand;
                    return taken;
                }
            }
            *operand = same(target, TYPE_ERROR) ? ERROR_OPERAND : _typed_waiting(checker, context, node, target, _giving_t::given);
            return same(operand->type, TYPE_ERROR) ? _adapted_t::failed : _adapted_t::adapted;
        }

        _adapted_t _adapt(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target)
        {
            // A literal takes its type first, the value's where it is wrapped, and is a typed operand from here on.
            if (_literal_waits(&checker->model->types, operand->type) && _adapt_waiting(checker, context, node, range, operand, target) == _adapted_t::failed)
            {
                return _adapted_t::failed;
            }
            _converted_t converted = _converted(checker, context, node, range, operand, target);
            if (converted != _converted_t::none)
            {
                return converted == _converted_t::converted ? _adapted_t::adapted : _adapted_t::failed;
            }
            if (is_optional(&checker->model->types, target) && !same(operand->type, TYPE_ERROR) && !same(operand->type, target))
            {
                return _wrap(checker, context, node, range, operand, target);
            }
            if (is_result(&checker->model->types, target) && !same(operand->type, TYPE_ERROR) && !same(operand->type, target))
            {
                return _wrap_result(checker, context, node, range, operand, target);
            }
            if (!is_untyped(&checker->model->types, operand->type) || same(target, TYPE_NONE) || same(target, TYPE_ERROR))
            {
                return _adapted_t::adapted;
            }
            if (operand->value._value == 0)
            {
                return _adapt_waiting(checker, context, node, range, operand, target);
            }
            // An untyped constant given to a type parameter (14, plans/006-abstraction 03 R4) takes every type its
            // constraint admits, so it is checked here, at the generic, never in an instance: under `numeric` or
            // `integer` an integer from 0 to 127 (int8's and uint8's alike), never a float constant; under no numeric
            // constraint none. It is then a value of the parameter's type, which no fold reads.
            if (is_parameter(&checker->model->types, target))
            {
                if (!_parameter_allows(checker, target, CONSTRAINT_NUMERIC, range))
                {
                    *operand = ERROR_OPERAND;
                    return _adapted_t::failed;
                }
                const constant_t constant = _constant(checker, operand->value);
                uint64_t bits = 0;
                if (!same(constant.type, TYPE_UNTYPED_INTEGER))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0305, range);
                    diagnostics::note(checker->diagnostics, core::text("the type parameter admits integer types, so a float constant can't be given to it"));
                    *operand = ERROR_OPERAND;
                    return _adapted_t::failed;
                }
                if (!core::fits(constant.integer, 8, true, &bits) || !core::fits(constant.integer, 8, false, &bits))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0304, range);
                    diagnostics::note(checker->diagnostics, core::text("a constant given to a type parameter fits every type it admits, `int8` and `uint8` among them: 0 to 127"));
                    *operand = ERROR_OPERAND;
                    return _adapted_t::failed;
                }
                *operand = {.type = target, .value = {0}};
                if (node != 0)
                {
                    _record(context, node, operand->type, operand->value);
                }
                return _adapted_t::adapted;
            }
            // An untyped constant takes a distinct type as it takes its representation, and is that type then, its
            // value the representation's (16, 005/02 R4: constants fold on the representation).
            type_t written = target;
            target = operand_representation(&checker->model->types, target);
            if (!is_numeric(&checker->model->types, target))
            {
                return _adapted_t::mismatch;
            }
            const constant_t constant = _constant(checker, operand->value);
            uint64_t bits = 0;
            if (same(constant.type, TYPE_UNTYPED_INTEGER))
            {
                // In an integer type within its range, and in a float type exactly (03).
                bool fits = is_integer(&checker->model->types, target) ? core::fits(constant.integer, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits) : _integer_as_float(constant.integer, same(target, TYPE_FLOAT32) ? 0 : 1, &bits);
                if (!fits)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0304, range);
                    *operand = ERROR_OPERAND;
                    return _adapted_t::failed;
                }
            }
            else if (is_integer(&checker->model->types, target))
            {
                // A float constant is never an integer, even when it is whole (03).
                diagnostics::report(checker->diagnostics, code_t::e0305, range);
                *operand = ERROR_OPERAND;
                return _adapted_t::failed;
            }
            else if (!_take_float(checker, operand->value, target, range, true, &bits))
            {
                *operand = ERROR_OPERAND;
                return _adapted_t::failed;
            }
            *operand = {.type = written, .value = _typed_value(checker, target, bits)};
            if (node != 0)
            {
                _record(context, node, operand->type, operand->value);
            }
            return _adapted_t::adapted;
        }

        code_t _mismatch_code(const _checker_t *checker, type_t given, type_t wanted, code_t otherwise)
        {
            const type_table_t *types = &checker->model->types;
            bool optional = is_optional(types, given) && same(optional_value(types, given), wanted);
            return optional || (is_result(types, given) && same(result_success(types, given), wanted)) ? code_t::e0802 : otherwise;
        }

        _operand_t _valued(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand)
        {
            const type_table_t *types = &checker->model->types;
            bool result = is_result(types, operand.type);
            if (!is_optional(types, operand.type) && !result)
            {
                return operand;
            }
            source::range_t range = _range(context, node);
            diagnostics::report(checker->diagnostics, code_t::e0802, range);
            type_t value = result ? result_success(types, operand.type) : optional_value(types, operand.type);
            if (kind_of(types, value) == type_kind_t::results || is_result(types, value) || !_type_name_fits(checker, value))
            {
                // A success of several values, which `??` does not take (E0811), a value that is a result itself, whose
                // default no expression writes: before braces `or` is an operator (grammar.md), or a type no diagnostic
                // writes whole (AQ562).
                return ERROR_OPERAND;
            }
            core::string_builder_t *fallback = _scratch(checker);
            if (!core::append(fallback, _text(checker, range)) || !core::append(fallback, core::text(" ?? ")) || !append_type_name(fallback, types, value) ||
                !core::append(fallback, core::text("{}")))
            {
                _refused(checker);
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("give a value for when there is none"));
            diagnostics::edit(checker->diagnostics, range, core::view(fallback));
            return ERROR_OPERAND;
        }

        // ---- leaves -------------------------------------------------------------------------------------------------

        // E0607's fix for a type with a default that an expression can write (06): `T{}`, or `(T{})` where a `{`
        // follows on the line, since that one opens a header's body and a literal before it stands in parentheses
        // (E0612, AQ541).
        static void _default_value_fix(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            source::range_t range = _range(context, node);
            const core::array_t<syntax::token_t> *tokens = &context.tree->tokens.tokens;
            uint32_t after = _node(context, node).last_token + 1;
            bool header = after < tokens->count && syntax::kind(core::at(tokens, after)) == syntax::token_kind_t::left_brace && !(core::at(tokens, after).flags & syntax::TOKEN_LINE_BREAK_BEFORE);
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("the type's default value"));
            if (header)
            {
                diagnostics::edit(checker->diagnostics, {.start = range.start, .end = range.start}, core::text("("));
            }
            diagnostics::edit(checker->diagnostics, {.start = range.end, .end = range.end}, core::text(header ? "{})" : "{}"));
        }

        static const syntax::token_t &_first_token(const _context_t &context, uint32_t node)
        {
            return core::at(&context.tree->tokens.tokens, _node(context, node).first_token);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _literal(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            const syntax::token_t &token = _first_token(context, node);
            if (token.flags & syntax::TOKEN_ERROR)
            {
                return ERROR_OPERAND; // reported by the lexer
            }
            switch (_kind(context, node))
            {
            case syntax::node_kind_t::integer:
                return {.type = TYPE_UNTYPED_INTEGER, .value = _integer_value(checker, core::exact_integer(core::at(&context.tree->tokens.integers, token.payload), false))};
            case syntax::node_kind_t::character:
                // A character literal is an integer constant, its scalar value (01).
                return {.type = TYPE_UNTYPED_INTEGER, .value = _integer_value(checker, core::exact_from_unsigned(token.payload))};
            case syntax::node_kind_t::floating:
            {
                // Rounded once, straight from the decimal, to each type it may take (01, 03).
                const core::decimal_number_t *decimal = &core::at(&context.tree->tokens.floats, token.payload);
                float32_t as_float32 = core::round_to_float32(*decimal);
                float64_t as_float64 = core::round_to_float64(*decimal);
                _float_detail_t detail = {.decimal = decimal, .negated = false};
                if (!_is_finite(TYPE_FLOAT32, core::bits_of(as_float32)))
                {
                    detail.errors[0] = {.code = code_t::e0304, .computation = 0};
                }
                if (!_is_finite(TYPE_FLOAT64, core::bits_of(as_float64)))
                {
                    detail.errors[1] = {.code = code_t::e0304, .computation = 0};
                }
                return {.type = TYPE_UNTYPED_FLOAT, .value = _float_value(checker, as_float32, as_float64, detail)};
            }
            case syntax::node_kind_t::boolean:
                return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, syntax::kind(token) == syntax::token_kind_t::keyword_true ? 1 : 0)};
            default:
                PYCO_SCRIPT_ASSERT(false, "a literal");
                return ERROR_OPERAND;
            }
        }

        _operand_t _symbol_operand(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t symbol, type_t expected)
        {
            _record_symbol(context, node, symbol);
            source::range_t range = _range(context, node);
            _use(checker, symbol);
            if (node != checker->current->path_checked)
            {
                _loop_use(checker, context, node); // a postfix's base is its whole path's, checked at its end
            }
            symbol_row_t &row = _row(checker, symbol);
            switch (row.kind)
            {
            case symbol_kind_t::constant:
            {
                _declared_t &declared = core::at(&checker->declared, symbol._value);
                if (checker->refused)
                {
                    return ERROR_OPERAND; // a resolution refused may have left this one, or its walk, unfinished (AQ32)
                }
                if (declared.state == _resolution_state_t::visiting)
                {
                    // Still being visited, so in the cycle of the node being checked (006/04 R14): read quietly as
                    // not known, its E0210 reported at the cycle's end.
                    return ERROR_OPERAND;
                }
                if (declared.state == _resolution_state_t::unresolved)
                {
                    // A node's names are resolved first, by the dependency walk, before its check (006/04 R15); this
                    // is a use outside any resolution, whose frames and component would otherwise be open. A
                    // resolution started from inside another's check by a name would recurse on the compiler's stack,
                    // which K3 rules out.
                    PYCO_SCRIPT_ASSERT(checker->frames.count == 0 && checker->components.count == 0, "a constant resolved outside another's resolution");
                    _resolve_constant(checker, symbol);
                    if (checker->refused)
                    {
                        return ERROR_OPERAND;
                    }
                }
                const symbol_row_t &resolved = _row(checker, symbol);
                if (resolved.flags & SYMBOL_ERRONEOUS)
                {
                    return ERROR_OPERAND;
                }
                return {.type = resolved.type, .value = resolved.value};
            }
            case symbol_kind_t::function:
                // A module function's name is a value of its signature (12), which only a parameter keeps: a store of
                // it is E1103 where it is stored (`_escapes`, plans/006-abstraction 01 R10). A generic's, bare, has its
                // type parameters unbound: E1401 with its fix (14, plans/006-abstraction 03 R17).
                if (row.flags & SYMBOL_GENERIC)
                {
                    _not_inferred(checker, context, symbol, 0, node, range);
                    return ERROR_OPERAND;
                }
                if (row.flags & SYMBOL_EVENT)
                {
                    // Over its module's name too, where it is named by it, the token before its selector.
                    bool qualified = _kind(context, node) == syntax::node_kind_t::selector;
                    diagnostics::report(checker->diagnostics, code_t::e2005, qualified ? _span(_token_range(context, _node(context, node).first_token - 1), range) : range);
                    return ERROR_OPERAND;
                }
                if (!has_place(row))
                {
                    _host_function_value(checker, symbol);
                }
                return {.type = row.type, .value = {0}};
            case symbol_kind_t::built_in_function:
                // A built-in is a value only where a function type is expected, which chooses its form (R18, R21).
                return _built_in_function_value(checker, context, node, symbol, TYPE_NONE, expected);
            case symbol_kind_t::alias:
            case symbol_kind_t::distinct_type:
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    return ERROR_OPERAND; // reported at its definition
                }
                [[fallthrough]];
            case symbol_kind_t::enumeration:
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    return ERROR_OPERAND; // reported at its definition
                }
                [[fallthrough]];
            case symbol_kind_t::built_in_type:
            case symbol_kind_t::structure:
                // A type where a value goes is E0607, whose fix writes the default value `T{}` (06).
                diagnostics::report(checker->diagnostics, code_t::e0607, range);
                _default_value_fix(checker, context, node);
                return ERROR_OPERAND;
            case symbol_kind_t::field: // in a namespace of its own, which only a selector or a literal reaches
            case symbol_kind_t::method:
            case symbol_kind_t::property:
            case symbol_kind_t::enum_case:
            case symbol_kind_t::member:
                return ERROR_OPERAND;
            case symbol_kind_t::interface_type:
                // An interface has no default value (006's U1, plans/006-abstraction 02 R9), so E0607 has no fix to
                // write.
                diagnostics::report(checker->diagnostics, code_t::e0607, range);
                return ERROR_OPERAND;
            case symbol_kind_t::type_parameter:
                // A type parameter where a value goes (14): its default is `T{}` only under `defaulted`, so no fix.
                diagnostics::report(checker->diagnostics, code_t::e0607, range);
                return ERROR_OPERAND;
            case symbol_kind_t::constraint:
                diagnostics::report(checker->diagnostics, code_t::e0607, range);
                diagnostics::note(checker->diagnostics, core::text("a constraint names what a type parameter allows, and is no value"));
                return ERROR_OPERAND;
            case symbol_kind_t::generic_type:
                // A generic type where a value goes (14, plans/006-abstraction 03 R8): no default without its
                // arguments.
                diagnostics::report(checker->diagnostics, code_t::e0607, range);
                return ERROR_OPERAND;
            case symbol_kind_t::unsupported_built_in:
                _unsupported(checker, row.feature, context.file, range);
                return ERROR_OPERAND;
            case symbol_kind_t::span_type:
                diagnostics::report(checker->diagnostics, code_t::e0607, range); // no default value to write: a span is a view
                return ERROR_OPERAND;
            case symbol_kind_t::optional_type:
                diagnostics::report(checker->diagnostics, code_t::e0607, range); // `optional` alone, its value's type unsaid (03 R13)
                return ERROR_OPERAND;
            case symbol_kind_t::module_name:
                if (!(row.flags & SYMBOL_ERRONEOUS))
                {
                    _module_used(checker, context, node);
                }
                return ERROR_OPERAND;
            case symbol_kind_t::binding:
                if (row.flags & SYMBOL_CONSTANT_BINDING)
                {
                    // A constant expression's arm's binding (R23): a typed constant, its value where its arm is taken,
                    // but for a length or a constant written inside the arm, which needs its own before that one is
                    // evaluated, whichever arm is taken and whether or not its value is known by then (AQ602).
                    if (!(row.flags & SYMBOL_ERRONEOUS) && _outside_constant(checker, symbol))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0209, range);
                        diagnostics::note(checker->diagnostics, core::text("a binding of a `match` is known when its constant is evaluated: a length or a constant in the arm needs it before"));
                        return ERROR_OPERAND;
                    }
                    return !(row.flags & SYMBOL_ERRONEOUS) ? _operand_t{.type = row.type, .value = row.value} : ERROR_OPERAND;
                }
                [[fallthrough]];
            case symbol_kind_t::local:
            case symbol_kind_t::loop_variable:
            case symbol_kind_t::parameter:
                if (context.requires_constant)
                {
                    // A variable is no constant (02), so a local constant naming one is in error at it.
                    diagnostics::report(checker->diagnostics, code_t::e0209, range);
                    return ERROR_OPERAND;
                }
                return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = {0}};
            case symbol_kind_t::capture:
                if (context.requires_constant || (row.flags & SYMBOL_OUTSIDE_CONSTANT))
                {
                    // A copy of a variable declared outside the constant's expression, in the inline function the
                    // constant is in or around one inside the expression: no constant there, as a local is not (02,
                    // 18; AQ601).
                    diagnostics::report(checker->diagnostics, code_t::e0209, range);
                    return ERROR_OPERAND;
                }
                // An inline function's copy of an enclosing variable (12, plans/006-abstraction 01 R6); a function
                // value or a span is no capture's, since it would outlive its call (11, E1103, R10, Q4).
                if (is_signature(&checker->model->types, row.type) || is_span(&checker->model->types, row.type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e1103, range);
                    diagnostics::label(checker->diagnostics, range, core::text("captured"));
                    return ERROR_OPERAND;
                }
                return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = {0}};
            case symbol_kind_t::local_constant:
                return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = row.value};
            case symbol_kind_t::unsupported_definition: // a host's name this version can't use yet (plans/007-boundary 01 Q7)
                _unsupported(checker, row.feature, context.file, range);
                return ERROR_OPERAND;
            case symbol_kind_t::label:  // in a namespace of its own, which no name reaches
            case symbol_kind_t::length: // no name, so none reaches it
            case symbol_kind_t::annotation_argument:
            case symbol_kind_t::module_declaration:
            case symbol_kind_t::unreadable_definition:
            case symbol_kind_t::imported_name: // one whose import is in error, which was reported
            case symbol_kind_t::none:
                return ERROR_OPERAND;
            }
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _name_expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected = TYPE_NONE)
        {
            symbol_t symbol = _lookup(checker, context, _name(context, node));
            if (symbol._value == 0)
            {
                _undefined(checker, context, node);
                return ERROR_OPERAND;
            }
            symbol_t meaning = _meaning(checker, symbol);
            if (meaning._value != symbol._value)
            {
                _use(checker, symbol); // the import's own use, for 05's W1702
            }
            return _symbol_operand(checker, context, node, meaning, expected);
        }

        // ---- unary operators ----------------------------------------------------------------------------------------

        static uint32_t _flat_bits(_checker_t *checker, type_t type, value_t value, uint64_t bits[core::VECTOR_COMPONENTS_MAXIMUM]);
        static value_t _from_flat_bits(_checker_t *checker, type_t type, const uint64_t *bits);

        // `_adapt` of one side of an operator: a chain's prefix has no node of its own, so its value is recorded at the
        // chain, folded, and what waits in it is typed operand by operand (AQ685).
        static _operand_t _typed_chain(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t operands, type_t target);

        PYCO_SCRIPT_NOINLINE static _adapted_t _adapt_side(_checker_t *checker, const _context_t &context, _side_t *side, type_t target)
        {
            if (side->chain == 0 || !is_untyped(&checker->model->types, side->operand.type))
            {
                return _adapt(checker, context, side->node, side->range, &side->operand, target);
            }
            bool waits = side->operand.value._value == 0;
            _adapted_t adapted = waits ? _waiting_taken(checker, side->range, target) : _adapt(checker, context, 0, side->range, &side->operand, target);
            if (adapted != _adapted_t::adapted)
            {
                side->operand = adapted == _adapted_t::failed ? ERROR_OPERAND : side->operand;
                return adapted;
            }
            if (!waits)
            {
                _record_prefix(checker, context, side->chain, side->operand.value);
                return adapted;
            }
            side->operand = _typed_chain(checker, context, side->chain, side->operands, target);
            return same(side->operand.type, TYPE_ERROR) ? _adapted_t::failed : _adapted_t::adapted;
        }

        // The operator of `node` on its operand, checked and folded.
        PYCO_SCRIPT_NOINLINE static _operand_t _unary_operation(_checker_t *checker, const _context_t &context, uint32_t node, syntax::token_kind_t written, uint32_t inner, _operand_t operand)
        {
            source::range_t range = _range(context, node);
            // A type parameter's (14, plans/006-abstraction 03 R2): `-` needs `numeric` and `~` `integer`; `!` takes a
            // `bool`, which no parameter is. Nothing folds.
            if (is_parameter(&checker->model->types, operand.type))
            {
                if (written == syntax::token_kind_t::bang)
                {
                    _no_constraint_allows(checker, range, "`!` takes a `bool`, and no constraint makes a type parameter one");
                    return ERROR_OPERAND;
                }
                if (!_parameter_allows(checker, operand.type, written == syntax::token_kind_t::minus ? CONSTRAINT_NUMERIC : CONSTRAINT_INTEGER, range))
                {
                    return ERROR_OPERAND;
                }
                return {.type = operand.type, .value = {0}};
            }
            // A distinct type's operators are its representation's, giving it (16, 005/02 R4).
            type_t scalar = operand_representation(&checker->model->types, operand.type);
            if (is_math_type(&checker->model->types, scalar))
            {
                // A vector's, a `quat`'s and a matrix's unary `-`, component by component, an integer vector's
                // smallest component trapping (005/08 R6); `!` and `~` have no row for them (E0302).
                if (written != syntax::token_kind_t::minus)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return operand;
                }
                type_t component = TYPE_NONE;
                uint32_t count = math_components(&checker->model->types, scalar, &component);
                uint64_t bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
                PYCO_SCRIPT_UNUSED(_flat_bits(checker, scalar, operand.value, bits));
                for (uint32_t index = 0; index < count; index++)
                {
                    if (_fold_negate(component, bits[index], &bits[index]) != core::scalar_trap_t::none)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0308, range);
                        return ERROR_OPERAND;
                    }
                }
                return {.type = operand.type, .value = _from_flat_bits(checker, scalar, bits)};
            }
            if (written == syntax::token_kind_t::bang)
            {
                if (!same(scalar, TYPE_BOOL))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    if (is_integer(&checker->model->types, scalar) || same(operand.type, TYPE_UNTYPED_INTEGER))
                    {
                        core::string_builder_t *note = _scratch(checker);
                        bool written_note = core::append(note, core::text("`!` takes a `bool`: `")) && core::append(note, _text(checker, _range(context, inner))) && core::append(note, core::text(" == 0` tests an integer for zero"));
                        if (!written_note)
                        {
                            _refused(checker);
                        }
                        diagnostics::note(checker->diagnostics, core::view(note));
                    }
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return operand;
                }
                return {.type = operand.type, .value = _typed_value(checker, TYPE_BOOL, _constant(checker, operand.value).bits ? 0 : 1)};
            }
            if (same(operand.type, TYPE_UNTYPED_INTEGER))
            {
                if (operand.value._value == 0)
                {
                    return operand; // it waits, and so does its negation (AQ685)
                }
                const constant_t constant = _constant(checker, operand.value);
                core::exact_integer_t result = {};
                if (written == syntax::token_kind_t::minus)
                {
                    result = core::negate(constant.integer);
                }
                else if (!core::bit_not(constant.integer, &result))
                {
                    diagnostics::report(checker->diagnostics, code_t::e9902, range);
                    return ERROR_OPERAND;
                }
                return {.type = TYPE_UNTYPED_INTEGER, .value = _integer_value(checker, result)};
            }
            if (same(operand.type, TYPE_UNTYPED_FLOAT))
            {
                if (written == syntax::token_kind_t::tilde)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return operand;
                }
                // A sign flip is exact in both types, and keeps a literal's exact value (C1).
                const constant_t constant = _constant(checker, operand.value);
                _float_detail_t detail = _float_detail(checker, operand.value);
                detail.negated = !detail.negated;
                return {.type = TYPE_UNTYPED_FLOAT, .value = _float_value(checker, -constant.as_float32, -constant.as_float64, detail)};
            }
            if (written == syntax::token_kind_t::tilde)
            {
                if (!is_integer(&checker->model->types, scalar))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return operand;
                }
                return {.type = operand.type, .value = _typed_value(checker, scalar, _fold_bit_not(scalar, _constant(checker, operand.value).bits))};
            }
            // Unary `-`.
            if (!is_numeric(&checker->model->types, scalar))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            if (is_integer(&checker->model->types, scalar) && !is_signed(&checker->model->types, scalar) && checker->instance_table != nullptr)
            {
                // In an instance at an unsigned type (plans/006-abstraction 03 R16): `0 - x`, 0 for 0 and a trap of
                // `integer_overflow` otherwise, E0303's own reason, never folded; the builder lowers it so.
                return {.type = operand.type, .value = {0}};
            }
            if (is_integer(&checker->model->types, scalar) && !is_signed(&checker->model->types, scalar))
            {
                // It could only give 0 or trap (03): the fixes say which was meant.
                core::string_view_t written_operand = _text(checker, _range(context, inner));
                diagnostics::report(checker->diagnostics, code_t::e0303, range);
                core::string_builder_t *replacement = _scratch(checker);
                bool built = core::append(replacement, core::text("0 - ")) && core::append(replacement, written_operand);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("subtract from zero, which traps unless the value is 0"));
                diagnostics::edit(checker->diagnostics, range, core::view(replacement));
                replacement = _scratch(checker);
                built = built && core::append(replacement, core::text("wrapping_neg(")) && core::append(replacement, written_operand) && core::append(replacement, core::text(")"));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("negate modulo 2^width"));
                diagnostics::edit(checker->diagnostics, range, core::view(replacement));
                if (!built)
                {
                    _refused(checker);
                }
                return ERROR_OPERAND;
            }
            if (operand.value._value == 0)
            {
                return operand;
            }
            uint64_t bits = 0;
            if (_fold_negate(scalar, _constant(checker, operand.value).bits, &bits) != core::scalar_trap_t::none)
            {
                if (checker->instance_table != nullptr)
                {
                    return {.type = operand.type, .value = {0}}; // left to run, quietly (03 R3)
                }
                diagnostics::report(checker->diagnostics, code_t::e0308, range);
                return ERROR_OPERAND;
            }
            return {.type = operand.type, .value = _typed_value(checker, scalar, bits)};
        }

        // Each frame that stays live across a recursion is kept small, and what follows the recursion is a function of
        // its own (K3): here the operand, then the operator.
        PYCO_SCRIPT_NOINLINE static _operand_t _unary(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            syntax::token_kind_t written = syntax::kind(_first_token(context, node));
            written = written == syntax::token_kind_t::keyword_not ? syntax::token_kind_t::bang : written; // E0313's, read as `!`
            uint32_t inner = syntax::child(context.tree, node, 0);
            _operand_t operand = _valued(checker, context, inner, _expression(checker, context, inner, written == syntax::token_kind_t::bang ? TYPE_NONE : expected));
            if (same(operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            return _unary_operation(checker, context, node, written, inner, operand);
        }

        // ---- binary operators ---------------------------------------------------------------------------------------

        void _different_types(_checker_t *checker, const _side_t &left, const _side_t &right, source::range_t range)
        {
            diagnostics::report(checker->diagnostics, code_t::e0301, range);
            const _side_t *sides[2] = {&left, &right};
            for (uint32_t index = 0; index < 2; index++)
            {
                core::string_builder_t *label = _scratch(checker);
                bool built = core::append(label, core::text("this is `")) && append_type_name(label, &checker->model->types, sides[index]->operand.type) && core::append(label, core::text("`"));
                if (!built)
                {
                    _refused(checker);
                }
                diagnostics::label(checker->diagnostics, sides[index]->range, core::view(label));
            }
        }

        static bool _is_constant_zero(const _checker_t *checker, _operand_t operand)
        {
            if (operand.value._value == 0)
            {
                return false;
            }
            const constant_t &constant = _constant(checker, operand.value);
            return same(constant.type, TYPE_UNTYPED_INTEGER) ? core::is_zero(constant.integer) : (is_integer(&checker->model->types, constant.type) && constant.bits == 0);
        }

        // `+ - * / %` and `& | ^`, after 03's operand rules.
        // `a + b` of two strings (10, 005/05): a string, every other operator E0302, and a string beside another type
        // E0301; two constants joined, their bytes held to compile-time evaluation's memory (R38: E9903).
        PYCO_SCRIPT_NOINLINE static _operand_t _joined(_checker_t *checker, _operator_t operation, const _side_t &left, const _side_t &right, source::range_t range)
        {
            if (same(left.operand.type, TYPE_ERROR) || same(right.operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            if (!same(left.operand.type, right.operand.type))
            {
                _different_types(checker, left, right, range);
                return ERROR_OPERAND;
            }
            if (operation != _operator_t::add)
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                return {.type = left.operand.type, .value = {0}};
            }
            core::string_view_t first = string_constant(checker->model, left.operand.value);
            core::string_view_t second = string_constant(checker->model, right.operand.value);
            // Its bytes counted against compile-time evaluation's memory before any is made (R38): past it E9903, so no
            // folded string nears 2^31 bytes (E9920, retired).
            if (!_fold_text_within(checker, uint64_t{first.length} + second.length, range))
            {
                return ERROR_OPERAND;
            }
            PYCO_SCRIPT_ASSERT(joined_string_fits(first.length, second.length), "a folded string within the fold's memory");
            core::string_builder_t *joined = _scratch(checker);
            if (!core::append(joined, first) || !core::append(joined, second))
            {
                _refused(checker);
                return ERROR_OPERAND;
            }
            value_t value = _string_value(checker, core::view(joined));
            return value._value != 0 ? _operand_t{.type = left.operand.type, .value = value} : ERROR_OPERAND;
        }

        // A constant of 15's types as its scalar components' bits, a matrix's columns' in order; their count.
        static uint32_t _flat_bits(_checker_t *checker, type_t type, value_t value, uint64_t bits[core::VECTOR_COMPONENTS_MAXIMUM])
        {
            const type_table_t *types = &checker->model->types;
            if (is_matrix(types, type))
            {
                uint32_t count = matrix_count(types, type);
                for (uint32_t column = 0; column < count; column++)
                {
                    value_t held = member(checker->model, value, column);
                    for (uint32_t row = 0; row < count; row++)
                    {
                        bits[column * count + row] = _constant(checker, member(checker->model, held, row)).bits;
                    }
                }
                return count * count;
            }
            type_t component = TYPE_NONE;
            uint32_t count = math_components(types, type, &component);
            for (uint32_t index = 0; index < count; index++)
            {
                bits[index] = _constant(checker, member(checker->model, value, index)).bits;
            }
            return count;
        }

        // A constant of 15's types from its scalar components' bits, as `_flat_bits` reads them.
        static value_t _from_flat_bits(_checker_t *checker, type_t type, const uint64_t *bits)
        {
            const type_table_t *types = &checker->model->types;
            type_t component = TYPE_NONE;
            uint32_t count = math_components(types, type, &component);
            if (is_matrix(types, type))
            {
                uint32_t columns = matrix_count(types, type);
                value_t held[4] = {};
                for (uint32_t column = 0; column < columns; column++)
                {
                    value_t members[4] = {};
                    for (uint32_t row = 0; row < columns; row++)
                    {
                        members[row] = _typed_value(checker, TYPE_FLOAT32, bits[column * columns + row]);
                    }
                    held[column] = _structure_value(checker, matrix_column(types, type), {.data = members, .count = columns});
                }
                return _structure_value(checker, type, {.data = held, .count = columns});
            }
            value_t members[4] = {};
            for (uint32_t index = 0; index < count && index < 4; index++)
            {
                members[index] = _typed_value(checker, component, bits[index]);
            }
            return _structure_value(checker, type, {.data = members, .count = count});
        }

        // A product of 15 (005/08-2): `q * r`, `q * v` of a `vec3`, `a * b` of two matrices of one size and `m * v` of
        // a vector of its size, each by the routine's one formula (R10), folded when both are constant (E0309 for an
        // infinity or NaN from finite operands). Its result is the type of the operand whose row type it is (R9): the
        // left's for `q * r` and `a * b`, the vector's for `q * v` and `m * v`. False when the pair is no product's.
        static bool _product(_checker_t *checker, const _side_t &left, const _side_t &right, source::range_t range, _operand_t *made)
        {
            const type_table_t *types = &checker->model->types;
            type_t first = representation(types, left.operand.type);
            type_t second = representation(types, right.operand.type);
            core::product_t product = core::product_t::quaternion_multiply;
            type_t result = TYPE_NONE;
            if (is_quaternion(types, first) && is_quaternion(types, second))
            {
                result = left.operand.type;
            }
            else if (is_quaternion(types, first) && same(second, TYPE_VEC3))
            {
                product = core::product_t::quaternion_rotate;
                result = right.operand.type;
            }
            else if (is_matrix(types, first) && same(first, second))
            {
                product = matrix_count(types, first) == 3 ? core::product_t::matrix3_multiply : core::product_t::matrix4_multiply;
                result = left.operand.type;
            }
            else if (is_matrix(types, first) && same(second, matrix_column(types, first)))
            {
                product = matrix_count(types, first) == 3 ? core::product_t::matrix3_vector : core::product_t::matrix4_vector;
                result = right.operand.type;
            }
            else
            {
                return false;
            }
            bool alike = product == core::product_t::quaternion_multiply || product == core::product_t::matrix3_multiply || product == core::product_t::matrix4_multiply;
            if (alike && !same(left.operand.type, right.operand.type))
            {
                _different_types(checker, left, right, range); // two of one row type are of one type (R9)
                *made = ERROR_OPERAND;
                return true;
            }
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                *made = {.type = result, .value = {0}};
                return true;
            }
            uint64_t first_bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            uint64_t second_bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            uint64_t bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            uint32_t first_count = _flat_bits(checker, first, left.operand.value, first_bits);
            uint32_t second_count = _flat_bits(checker, second, right.operand.value, second_bits);
            core::evaluate_product(product, first_bits, second_bits, bits);
            bool finite = true;
            for (uint32_t index = 0; index < first_count; index++)
            {
                finite = finite && _is_finite(TYPE_FLOAT32, first_bits[index]);
            }
            for (uint32_t index = 0; index < second_count; index++)
            {
                finite = finite && _is_finite(TYPE_FLOAT32, second_bits[index]);
            }
            for (uint32_t index = 0; index < core::product_result_count(product) && finite; index++)
            {
                if (!_is_finite(TYPE_FLOAT32, bits[index]))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0309, range);
                    *made = ERROR_OPERAND;
                    return true;
                }
            }
            *made = {.type = result, .value = _from_flat_bits(checker, representation(types, result), bits)};
            return true;
        }

        // The arithmetic of 15's types (15, 005/08 R6 to R9), component by component: `+ - * /` between two vectors
        // of one type, `%` too between integer vectors; `*`, `/` and an integer vector's `%` with a scalar of the
        // component's type on either side, an untyped constant taking it. A `quat`'s and a matrix's: `+` and `-`
        // between two of one type, `*` with a `float` on either side and `/` by one, each component by component;
        // their products by `_product`. An operator with no row for the left operand's type is E0302 (`%` on a float
        // vector, a `quat` or a matrix, the bit operators); one whose rows take no such pair E0301 (`v + 1.0`, `vec3
        // + vec4`, `v * 2.0` with `v` an `ivec3`, `f / q`), and `v * m` with its note. Folded when both are constant,
        // each component as its scalar's operation folds (E0308, E0309), and a constant integer divisor with a zero
        // component E0306 in any expression (R15). A distinct type's operand is its base's row, and the result the
        // distinct operand's type (R9).
        PYCO_SCRIPT_NOINLINE static _operand_t _vector_arithmetic(_checker_t *checker, const _context_t &context, _operator_t operation, _side_t left, _side_t right, source::range_t range)
        {
            const type_table_t *types = &checker->model->types;
            if (same(left.operand.type, TYPE_ERROR) || same(right.operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            type_t left_base = representation(types, left.operand.type);
            type_t right_base = representation(types, right.operand.type);
            bool left_vector = is_math_type(types, left_base);
            bool right_vector = is_math_type(types, right_base);
            bool bitwise = operation == _operator_t::bit_and || operation == _operator_t::bit_or || operation == _operator_t::bit_xor;
            if (operation == _operator_t::multiply && left_vector && right_vector && !bitwise)
            {
                _operand_t made = {};
                if (_product(checker, left, right, range, &made))
                {
                    return made;
                }
                if (is_vector(types, left_base) && is_matrix(types, right_base))
                {
                    _different_types(checker, left, right, range);
                    diagnostics::note(checker->diagnostics, core::text("`v * m` has no meaning here: write `m * v`, or `math.transpose(m) * v` for the row vector's product"));
                    return ERROR_OPERAND;
                }
            }
            type_t written = left_vector ? left.operand.type : right.operand.type;
            type_t vector = representation(types, written);
            type_t component = TYPE_NONE;
            uint32_t count = math_components(types, vector, &component);
            bool integer = same(component, TYPE_INT32);
            bool composite = !is_vector(types, vector); // a `quat`'s or a matrix's rows
            bool scaling = operation == _operator_t::multiply || operation == _operator_t::divide || operation == _operator_t::remainder;
            if (bitwise || (operation == _operator_t::remainder && !integer && left_vector))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            _side_t *scalar = left_vector && right_vector ? nullptr : (left_vector ? &right : &left);
            if (scalar && is_untyped(types, scalar->operand.type) && scaling)
            {
                // An untyped constant beside a vector takes the component's type (R8), a chain's constants before it
                // recorded in it for the builder's chain (AQ687).
                if (_adapt_side(checker, context, scalar, component) == _adapted_t::failed)
                {
                    return ERROR_OPERAND;
                }
            }
            // A `quat`'s and a matrix's rows: `+` and `-` of two, `*` with a scalar on either side, `/` by one on the
            // right.
            bool composite_row = !composite || (scalar ? operation == _operator_t::multiply || (operation == _operator_t::divide && scalar == &right) : operation == _operator_t::add || operation == _operator_t::subtract);
            bool paired = scalar ? scaling && same(scalar->operand.type, component) && (operation != _operator_t::remainder || integer) : same(left.operand.type, right.operand.type);
            if (!paired || !composite_row)
            {
                _different_types(checker, left, right, range);
                return ERROR_OPERAND;
            }
            bool division = operation == _operator_t::divide || operation == _operator_t::remainder;
            if (division && integer && right.operand.value._value != 0)
            {
                bool zero = false;
                for (uint32_t index = 0; index < (right_vector ? count : 1); index++)
                {
                    zero = zero || _constant(checker, right_vector ? member(checker->model, right.operand.value, index) : right.operand.value).bits == 0;
                }
                if (zero)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0306, right.range);
                    return ERROR_OPERAND;
                }
            }
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                return {.type = written, .value = {0}};
            }
            uint64_t first_bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            uint64_t second_bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            uint64_t bits[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            if (left_vector)
            {
                PYCO_SCRIPT_UNUSED(_flat_bits(checker, left_base, left.operand.value, first_bits));
            }
            if (right_vector)
            {
                PYCO_SCRIPT_UNUSED(_flat_bits(checker, right_base, right.operand.value, second_bits));
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint64_t first = left_vector ? first_bits[index] : _constant(checker, left.operand.value).bits;
                uint64_t second = right_vector ? second_bits[index] : _constant(checker, right.operand.value).bits;
                if (_fold_binary(component, operation, first, second, &bits[index]) != core::scalar_trap_t::none)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0308, range);
                    return ERROR_OPERAND;
                }
                if (_is_finite(component, first) && _is_finite(component, second) && !_is_finite(component, bits[index]))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0309, range);
                    return ERROR_OPERAND;
                }
            }
            return {.type = written, .value = _from_flat_bits(checker, vector, bits)};
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _arithmetic(_checker_t *checker, const _context_t &context, _operator_t operation, _side_t left, _side_t right, source::range_t range)
        {
            if (is_string(&checker->model->types, left.operand.type) || is_string(&checker->model->types, right.operand.type))
            {
                return _joined(checker, operation, left, right, range);
            }
            if (is_math_type(&checker->model->types, representation(&checker->model->types, left.operand.type)) || is_math_type(&checker->model->types, representation(&checker->model->types, right.operand.type)))
            {
                return _vector_arithmetic(checker, context, operation, left, right, range);
            }
            bool bitwise = operation == _operator_t::bit_and || operation == _operator_t::bit_or || operation == _operator_t::bit_xor;
            bool division = operation == _operator_t::divide || operation == _operator_t::remainder;
            if (same(left.operand.type, TYPE_BOOL) || same(right.operand.type, TYPE_BOOL))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            bool left_untyped = is_untyped(&checker->model->types, left.operand.type);
            bool right_untyped = is_untyped(&checker->model->types, right.operand.type);
            if (left_untyped && right_untyped)
            {
                bool integers = same(left.operand.type, TYPE_UNTYPED_INTEGER) && same(right.operand.type, TYPE_UNTYPED_INTEGER);
                if (!integers && bitwise)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    if (operation == _operator_t::bit_xor)
                    {
                        diagnostics::note(checker->diagnostics, core::text("`^` is exclusive or, of integers: `math.pow` raises to a power"));
                    }
                    return ERROR_OPERAND;
                }
                if (integers && division && right.operand.value._value != 0 && core::is_zero(_constant(checker, right.operand.value).integer))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0306, right.range);
                    return ERROR_OPERAND;
                }
                if (left.operand.value._value == 0 || right.operand.value._value == 0)
                {
                    // One side waits, and so does what they make, an integer or a float as two constants make one
                    // (AQ685). The constants before it, folded, are kept for when the chain takes its type.
                    if (left.chain != 0 && left.operand.value._value != 0)
                    {
                        _record_prefix(checker, context, left.chain, left.operand.value);
                    }
                    return {.type = integers ? TYPE_UNTYPED_INTEGER : TYPE_UNTYPED_FLOAT, .value = {0}};
                }
                if (!integers)
                {
                    return _untyped_float_binary(checker, context, operation, left, right, range);
                }
                const constant_t first = _constant(checker, left.operand.value);
                const constant_t second = _constant(checker, right.operand.value);
                core::exact_integer_t result = {};
                bool kept = true;
                switch (operation)
                {
                case _operator_t::add:
                    kept = core::add(first.integer, second.integer, &result);
                    break;
                case _operator_t::subtract:
                    kept = core::subtract(first.integer, second.integer, &result);
                    break;
                case _operator_t::multiply:
                    kept = core::multiply(first.integer, second.integer, &result);
                    break;
                case _operator_t::divide:
                    result = core::divide(first.integer, second.integer);
                    break;
                case _operator_t::remainder:
                    result = core::remainder(first.integer, second.integer);
                    break;
                case _operator_t::bit_and:
                    kept = core::bit_and(first.integer, second.integer, &result);
                    break;
                case _operator_t::bit_or:
                    kept = core::bit_or(first.integer, second.integer, &result);
                    break;
                case _operator_t::bit_xor:
                    kept = core::bit_xor(first.integer, second.integer, &result);
                    break;
                default:
                    PYCO_SCRIPT_ASSERT(false, "an arithmetic or bitwise operator");
                    break;
                }
                if (!kept)
                {
                    diagnostics::report(checker->diagnostics, code_t::e9902, range);
                    return ERROR_OPERAND;
                }
                return {.type = TYPE_UNTYPED_INTEGER, .value = _integer_value(checker, result)};
            }
            // One type for both: an untyped side takes the other's.
            if (!left_untyped && !right_untyped && !same(left.operand.type, right.operand.type))
            {
                _different_types(checker, left, right, range);
                return ERROR_OPERAND;
            }
            // An untyped zero divisor, read before it takes a type parameter's type, which leaves it no value (03 R4).
            bool zero_divisor = same(right.operand.type, TYPE_UNTYPED_INTEGER) && right.operand.value._value != 0 && core::is_zero(_constant(checker, right.operand.value).integer);
            // An untyped side that can't take the other's type, a struct's (06), is no error of its own: the typed
            // side's type is then the operands', which E0302 refuses below (AQ104: it ended in an error unreported).
            _adapted_t left_adapted = left_untyped ? _adapt_side(checker, context, &left, right.operand.type) : _adapted_t::adapted;
            if (left_adapted == _adapted_t::failed)
            {
                return ERROR_OPERAND;
            }
            _adapted_t right_adapted = right_untyped ? _adapt(checker, context, right.node, right.range, &right.operand, left.operand.type) : _adapted_t::adapted;
            if (right_adapted == _adapted_t::failed)
            {
                return ERROR_OPERAND;
            }
            // The operands' one type, which a distinct type's operators give, on its representation (16, 005/02 R4).
            type_t type = left_adapted == _adapted_t::mismatch ? right.operand.type : left.operand.type;
            // A type parameter's (14, plans/006-abstraction 03 R2, R4): `+ - * /` need `numeric`, `%` and the bitwise
            // operators `integer`; a constant zero divisor is E0306 here, since every numeric constraint admits an
            // integer type; and nothing folds.
            if (is_parameter(&checker->model->types, type))
            {
                if (!_parameter_allows(checker, type, bitwise || operation == _operator_t::remainder ? CONSTRAINT_INTEGER : CONSTRAINT_NUMERIC, range))
                {
                    return ERROR_OPERAND;
                }
                if (division && (zero_divisor || _is_constant_zero(checker, right.operand)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0306, right.range);
                    return ERROR_OPERAND;
                }
                return {.type = type, .value = {0}};
            }
            type_t scalar = operand_representation(&checker->model->types, type);
            if (!is_numeric(&checker->model->types, scalar))
            {
                // A struct's value has no arithmetic (06): only `==` and `!=`.
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            if (bitwise && !is_integer(&checker->model->types, scalar))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                if (operation == _operator_t::bit_xor && is_float(&checker->model->types, scalar))
                {
                    diagnostics::note(checker->diagnostics, core::text("`^` is exclusive or, of integers: `math.pow` raises to a power"));
                }
                return ERROR_OPERAND;
            }
            // A constant zero divisor is an error in any expression, constant or not (03 "Integers"); in an instance,
            // where only a parameter's limits can make one, it is left to run and trap, quietly (03 R3).
            if (division && is_integer(&checker->model->types, scalar) && _is_constant_zero(checker, right.operand))
            {
                if (checker->instance_table != nullptr)
                {
                    return {.type = type, .value = {0}};
                }
                diagnostics::report(checker->diagnostics, code_t::e0306, right.range);
                return ERROR_OPERAND;
            }
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                return {.type = type, .value = {0}};
            }
            uint64_t first = _constant(checker, left.operand.value).bits;
            uint64_t second = _constant(checker, right.operand.value).bits;
            uint64_t bits = 0;
            // In an instance a fold that would report is left to run, quietly (03 R3): a twin's E0308 is its trap.
            bool trapped = _fold_binary(scalar, operation, first, second, &bits) != core::scalar_trap_t::none;
            bool infinite = !trapped && _is_finite(scalar, first) && _is_finite(scalar, second) && !_is_finite(scalar, bits);
            if ((trapped || infinite) && checker->instance_table != nullptr)
            {
                return {.type = type, .value = {0}};
            }
            if (trapped)
            {
                diagnostics::report(checker->diagnostics, code_t::e0308, range);
                return ERROR_OPERAND;
            }
            if (infinite)
            {
                diagnostics::report(checker->diagnostics, code_t::e0309, range);
                return ERROR_OPERAND;
            }
            return {.type = type, .value = _typed_value(checker, scalar, bits)};
        }

        // `&&` and `||` take two `bool`s, the only truth values (03 "Logic").
        PYCO_SCRIPT_NOINLINE static _operand_t _logic(_checker_t *checker, _operator_t operation, _side_t left, _side_t right, source::range_t range)
        {
            // A distinct `bool`'s are its own, between two of it, giving it (16, 005/02 R4); beside another type,
            // E0301.
            const type_table_t *types = &checker->model->types;
            bool truths = same(operand_representation(types, left.operand.type), TYPE_BOOL) && same(operand_representation(types, right.operand.type), TYPE_BOOL);
            if (truths && !same(left.operand.type, right.operand.type))
            {
                _different_types(checker, left, right, range);
                return ERROR_OPERAND;
            }
            if (!truths)
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            type_t type = left.operand.type;
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                return {.type = type, .value = {0}};
            }
            uint64_t bits = 0;
            PYCO_SCRIPT_UNUSED(_fold_binary(TYPE_BOOL, operation, _constant(checker, left.operand.value).bits, _constant(checker, right.operand.value).bits, &bits));
            return {.type = type, .value = _typed_value(checker, TYPE_BOOL, bits)};
        }

        // A chain's operand `index` applied to what the operands before it made, the chain read as a left-associative
        // tree.
        PYCO_SCRIPT_NOINLINE static _operand_t _chain_step(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, _operand_t accumulated, _operand_t right)
        {
            if (same(accumulated.type, TYPE_ERROR) || same(right.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            uint32_t first = syntax::child(context.tree, node, 0);
            uint32_t operand_node = syntax::child(context.tree, node, index);
            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, index))));
            source::range_t start = _range(context, first);
            source::range_t right_range = _range(context, operand_node);
            // Operands before this one that are all untyped constants folded into one, which no node holds, so the
            // chain keeps it for the IR builder when this operand gives it a type.
            _side_t left_side = {.operand = accumulated, .node = index == 1 ? first : 0, .range = _span(start, _range(context, syntax::child(context.tree, node, index - 1))), .chain = index == 1 ? 0 : node, .operands = index};
            _side_t right_side = {.operand = right, .node = operand_node, .range = right_range};
            source::range_t whole = _span(start, right_range);
            if (operation == _operator_t::logic_and || operation == _operator_t::logic_or)
            {
                return _logic(checker, operation, left_side, right_side, whole);
            }
            return _arithmetic(checker, context, operation, left_side, right_side, whole);
        }

        // A chain of one operator kind, left to right: `a + b - c`, `x & y & z`, `p && q && r`. Its frame, live across
        // each operand's checking, keeps the operands alone (K3).
        PYCO_SCRIPT_NOINLINE static _operand_t _chain(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t first = syntax::child(context.tree, node, 0);
            _operand_t accumulated = _valued(checker, context, first, _expression(checker, context, first, expected));
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                _operand_t right = _valued(checker, context, part, _expression(checker, context, part, expected));
                accumulated = _chain_step(checker, context, node, index, accumulated, right);
            }
            return accumulated;
        }

        // A shift: its count of any integer type, constant out of range E0307, and on untyped constants exact (03).
        PYCO_SCRIPT_NOINLINE static _operand_t _shift_step(_checker_t *checker, const _context_t &context, _operator_t operation, _side_t left, _side_t count, source::range_t range)
        {
            if (same(count.operand.type, TYPE_UNTYPED_FLOAT))
            {
                diagnostics::report(checker->diagnostics, code_t::e0305, count.range);
                return ERROR_OPERAND;
            }
            const type_table_t *types = &checker->model->types;
            // An untyped constant shifted by a count that is not one takes the type it would take if the shift were its
            // left operand alone (03's fifth rule), so the shift waits for it (AQ685), its count judged beside it then.
            bool counts = same(count.operand.type, TYPE_UNTYPED_INTEGER) || is_parameter(types, count.operand.type) || is_integer(types, operand_representation(types, count.operand.type));
            if (same(left.operand.type, TYPE_UNTYPED_INTEGER) && (left.operand.value._value == 0 || count.operand.value._value == 0) && counts)
            {
                return {.type = TYPE_UNTYPED_INTEGER, .value = {0}};
            }
            // A count that waits is an `int` as a constant one is, and beside a distinct type or a type parameter,
            // whose counts are its own (R4a, R21), of that type.
            if (same(count.operand.type, TYPE_UNTYPED_INTEGER) && count.operand.value._value == 0)
            {
                type_t taken = is_parameter(types, left.operand.type) || is_distinct(types, left.operand.type) ? left.operand.type : TYPE_INT32;
                if (_adapt(checker, context, count.node, count.range, &count.operand, taken) != _adapted_t::adapted)
                {
                    return ERROR_OPERAND;
                }
            }
            // A type parameter's shift (14, plans/006-abstraction 03 R2, R4, R21) needs `integer`; its count is of the
            // parameter's own type, or a constant below 8, since the same count traps at run time on the narrowest type
            // `integer` admits. A count of another type, and a `T` as another type's count, is E0301, as 16 has it for
            // a distinct type, which `integer` admits (U1, AQ459). Nothing folds.
            if (is_parameter(types, left.operand.type) || is_parameter(types, count.operand.type))
            {
                type_t parameter = is_parameter(types, left.operand.type) ? left.operand.type : count.operand.type;
                if (!_parameter_allows(checker, parameter, CONSTRAINT_INTEGER, range))
                {
                    return ERROR_OPERAND;
                }
                bool constant_count = count.operand.value._value != 0 && same(_constant(checker, count.operand.value).type, TYPE_UNTYPED_INTEGER);
                if (!is_parameter(types, left.operand.type) || (!constant_count && !same(count.operand.type, left.operand.type)))
                {
                    _different_types(checker, left, count, range);
                    diagnostics::note(checker->diagnostics, core::text("a type parameter's shift takes a count of its own type or a constant from 0 to 7, since a distinct type `integer` admits takes no other (16)"));
                    return ERROR_OPERAND;
                }
                if (constant_count)
                {
                    const core::exact_integer_t by = _constant(checker, count.operand.value).integer;
                    if (by.negative || by.magnitude.high != 0 || by.magnitude.low >= 8)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0307, count.range);
                        diagnostics::note(checker->diagnostics, core::text("a count given to a type parameter's shift is below the narrowest width `integer` admits, 8"));
                        return ERROR_OPERAND;
                    }
                }
                return {.type = left.operand.type, .value = {0}};
            }
            if (!is_integer(types, operand_representation(types, count.operand.type)) && !same(count.operand.type, TYPE_UNTYPED_INTEGER))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            // The count's value as an exact integer, when it is constant.
            bool constant_count = count.operand.value._value != 0;
            core::exact_integer_t by = {};
            if (constant_count)
            {
                const constant_t constant = _constant(checker, count.operand.value);
                by = same(constant.type, TYPE_UNTYPED_INTEGER) ? constant.integer : (is_signed(&checker->model->types, constant.type) ? core::exact_from_signed(static_cast<int64_t>(constant.bits)) : core::exact_from_unsigned(constant.bits));
            }
            if (same(left.operand.type, TYPE_UNTYPED_FLOAT))
            {
                diagnostics::report(checker->diagnostics, code_t::e0305, left.range);
                return ERROR_OPERAND;
            }
            if (same(left.operand.type, TYPE_UNTYPED_INTEGER)) // its count is constant, since it waits for its type
            {
                if (by.negative)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0307, count.range);
                    return ERROR_OPERAND;
                }
                const constant_t value = _constant(checker, left.operand.value);
                uint64_t amount = by.magnitude.high != 0 ? UINT64_MAX : by.magnitude.low;
                core::exact_integer_t result = {};
                if (operation == _operator_t::shift_left)
                {
                    if (!core::shift_left(value.integer, amount, &result))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e9902, range);
                        return ERROR_OPERAND;
                    }
                }
                else
                {
                    result = core::shift_right(value.integer, amount);
                }
                return {.type = TYPE_UNTYPED_INTEGER, .value = _integer_value(checker, result)};
            }
            // A distinct type's shift is its own: its count of its type or an untyped constant, and beside a built-in
            // integer, either side, E0301 (005/02 R4a).
            type_t type = left.operand.type;
            type_t scalar = operand_representation(types, type);
            bool typed_count = !same(count.operand.type, TYPE_UNTYPED_INTEGER);
            if (typed_count && (is_distinct(types, type) || is_distinct(types, count.operand.type)) && !same(type, count.operand.type))
            {
                _different_types(checker, left, count, range);
                return ERROR_OPERAND;
            }
            if (!is_integer(types, scalar))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            if (!constant_count)
            {
                return {.type = type, .value = {0}};
            }
            if (by.negative || by.magnitude.high != 0 || by.magnitude.low >= bit_width(types, scalar))
            {
                if (checker->instance_table != nullptr)
                {
                    return {.type = type, .value = {0}}; // left to run, quietly (03 R3)
                }
                diagnostics::report(checker->diagnostics, code_t::e0307, count.range);
                return ERROR_OPERAND;
            }
            // An untyped count takes its default type, `int` (03), which holds any count in range.
            if (same(count.operand.type, TYPE_UNTYPED_INTEGER) && _adapt(checker, context, count.node, count.range, &count.operand, TYPE_INT32) != _adapted_t::adapted)
            {
                return ERROR_OPERAND;
            }
            if (left.operand.value._value == 0)
            {
                return {.type = type, .value = {0}};
            }
            uint64_t bits = 0;
            PYCO_SCRIPT_UNUSED(_fold_shift(scalar, operation, _constant(checker, left.operand.value).bits, TYPE_INT64, by.magnitude.low, &bits)); // the count is in range
            return {.type = type, .value = _typed_value(checker, scalar, bits)};
        }

        _operand_t _binary(_checker_t *checker, const _context_t &context, _operator_t operation, const _side_t &left, const _side_t &right, source::range_t range)
        {
            if (operation == _operator_t::shift_left || operation == _operator_t::shift_right)
            {
                return _shift_step(checker, context, operation, left, right, range);
            }
            return _arithmetic(checker, context, operation, left, right, range);
        }

        // A shift's count `index` applied to what came before it (_chain_step's rule).
        PYCO_SCRIPT_NOINLINE static _operand_t _shift_next(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, _operand_t accumulated, _operand_t by)
        {
            if (same(accumulated.type, TYPE_ERROR) || same(by.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            uint32_t first = syntax::child(context.tree, node, 0);
            uint32_t count_node = syntax::child(context.tree, node, index);
            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, index))));
            source::range_t start = _range(context, first);
            _side_t left = {.operand = accumulated, .node = index == 1 ? first : 0, .range = _span(start, _range(context, syntax::child(context.tree, node, index - 1)))};
            _side_t right = {.operand = by, .node = count_node, .range = _range(context, count_node)};
            return _shift_step(checker, context, operation, left, right, _span(start, right.range));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _shift(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            // Two operands; more is E0312, the parser's, and the chain is read left to right as C does.
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t first = syntax::child(context.tree, node, 0);
            _operand_t accumulated = _valued(checker, context, first, _expression(checker, context, first, expected));
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                _operand_t by = _valued(checker, context, part, _expression(checker, context, part, TYPE_NONE));
                accumulated = _shift_next(checker, context, node, index, accumulated, by);
            }
            return accumulated;
        }

        // ---- an operation that waits, given its type (AQ685) -------------------------------------------------------

        // A chain's first `operands` operands: the constants it starts with, folded, then each operand after them typed
        // as beside a value of `target`, which what is before it is by then. An integer operation is held to what
        // integers that wait can be given (AQ686) while both its sides are integers.
        static _operand_t _typed_chain(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t operands, type_t target)
        {
            uint32_t first = syntax::child(context.tree, node, 0);
            _operand_t accumulated = _recorded(context, first);
            uint32_t next = 1;
            while (accumulated.value._value != 0 && next < operands && _recorded(context, syntax::child(context.tree, node, next)).value._value != 0)
            {
                next++;
            }
            source::range_t start = _range(context, first);
            const value_t *folded = next > 1 ? core::find(&context.side->prefixes, node) : nullptr;
            if (folded != nullptr)
            {
                accumulated = {.type = _constant(checker, *folded).type, .value = *folded};
            }
            bool integers = same(accumulated.type, TYPE_UNTYPED_INTEGER);
            if (folded != nullptr)
            {
                source::range_t range = _span(start, _range(context, syntax::child(context.tree, node, next - 1)));
                if (_adapt(checker, context, 0, range, &accumulated, target) != _adapted_t::adapted)
                {
                    return ERROR_OPERAND;
                }
                _record_prefix(checker, context, node, accumulated.value);
            }
            else
            {
                accumulated = _typed_part(checker, context, first, target, _giving_t::given);
            }
            for (uint32_t index = next; index < operands && !same(accumulated.type, TYPE_ERROR); index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                _operand_t right = _recorded(context, part);
                _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, index))));
                bool division = operation == _operator_t::divide || operation == _operator_t::remainder;
                bool any = operation == _operator_t::add || operation == _operator_t::subtract || operation == _operator_t::multiply;
                integers = integers && same(right.type, TYPE_UNTYPED_INTEGER);
                if (integers && !any && !_integers_taken(checker, target, _span(start, _range(context, part)), division))
                {
                    return ERROR_OPERAND;
                }
                accumulated = _chain_step(checker, context, node, index, accumulated, right);
            }
            return accumulated;
        }

        _operand_t _typed_operation(_checker_t *checker, const _context_t &context, uint32_t node, type_t target)
        {
            syntax::node_kind_t kind = _kind(context, node);
            uint32_t first = syntax::child(context.tree, node, 0);
            uint32_t count = syntax::child_count(context.tree, node);
            if (kind != syntax::node_kind_t::unary && kind != syntax::node_kind_t::shift)
            {
                PYCO_SCRIPT_ASSERT(count > 1, "a chain of operands, the last form that can wait");
                return _typed_chain(checker, context, node, count, target);
            }
            syntax::token_kind_t written = syntax::kind(_first_token(context, node));
            bool integers = kind == syntax::node_kind_t::shift || written == syntax::token_kind_t::tilde;
            if (integers && !_integers_taken(checker, target, _range(context, node), false))
            {
                return ERROR_OPERAND;
            }
            _operand_t operand = _typed_part(checker, context, first, target, _giving_t::given);
            if (same(operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            if (kind == syntax::node_kind_t::unary)
            {
                return _unary_operation(checker, context, node, written, first, operand);
            }
            for (uint32_t index = 1; index < count; index++)
            {
                operand = _shift_next(checker, context, node, index, operand, _recorded(context, syntax::child(context.tree, node, index)));
            }
            return operand;
        }

        // Whether two struct values are equal (11 "Equality"): field by field in declaration order, each float as IEEE
        // compares it, so a NaN in a field makes the two unequal; an enum with payloads by case, then its case's
        // payload, field by field (005/03 R9). Nested records are walked on a stack of their own (K3), whatever their
        // depth, each level's pairs pushed last first so they are compared in order, as a run compares them, stopping
        // at the first difference. Each pair of an array's or a fixed array's elements counts one of compile-time
        // evaluation's steps when it is compared (R38: a repeated form's pair once, R35), and two strings' bytes when
        // their lengths agree, both read (006/04 R24, `_fold_compared`), past the limit E9903 at `range` and `*within`
        // false.
        bool _equal_values(_checker_t *checker, value_t first, value_t second, source::range_t range, bool *within)
        {
            const model_t *model = checker->model;
            struct pair_t
            {
                value_t left;
                value_t right;
                bool counted; // a pair of an array's elements, a step (R38)
            };
            core::array_t<pair_t> pending = {.allocator = checker->allocator};
            bool kept = core::push(&pending, pair_t{.left = first, .right = second, .counted = false});
            bool equal = true;
            *within = true;
            while (kept && equal && pending.count > 0)
            {
                pair_t pair = pending.data[--pending.count];
                if (pair.counted && !_fold_within(checker, _fold_limit_t::steps, 1, range))
                {
                    *within = false;
                    equal = false;
                    break;
                }
                value_t left = pair.left;
                value_t right = pair.right;
                const constant_t &constant = model->constants.data[left._value];
                if (is_optional(&model->types, constant.type))
                {
                    // Its members: its value, then its presence; equal when both are empty, or both hold equal values
                    // (08, 005/04 R6).
                    uint64_t present = model->constants.data[member(model, left, 1)._value].bits;
                    equal = present == model->constants.data[member(model, right, 1)._value].bits;
                    kept = !equal || present == 0 || core::push(&pending, pair_t{.left = member(model, left, 0), .right = member(model, right, 0), .counted = false});
                    continue;
                }
                if (is_result(&model->types, constant.type))
                {
                    // Its members: the tag, then its case's values, `ok`'s success values or `failed`'s error (R6).
                    uint64_t tag = model->constants.data[member(model, left, 0)._value].bits;
                    equal = tag == model->constants.data[member(model, right, 0)._value].bits;
                    type_t success = result_success(&model->types, constant.type);
                    bool several = tag == RESULT_OK && kind_of(&model->types, success) == type_kind_t::results;
                    uint32_t fields = equal ? (several ? result_count(&model->types, success) : 1) : 0;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, left, 1 + index), .right = member(model, right, 1 + index), .counted = false});
                    }
                    continue;
                }
                if (is_enumeration(&model->types, constant.type) && has_payloads(&model->types, constant.type))
                {
                    // Its members: the tag, then its case's payload fields.
                    uint64_t tag = model->constants.data[member(model, left, 0)._value].bits;
                    equal = tag == model->constants.data[member(model, right, 0)._value].bits;
                    uint32_t fields = equal ? _row(checker, {enumeration_symbol(&model->types, constant.type) + 1 + static_cast<uint32_t>(tag)}).field_count : 0;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, left, 1 + index), .right = member(model, right, 1 + index), .counted = false});
                    }
                    continue;
                }
                if (is_string(&model->types, constant.type))
                {
                    core::string_view_t one = string_constant(model, left);
                    core::string_view_t other = string_constant(model, right);
                    if (one.length == other.length && !_fold_compared(checker, 2 * uint64_t{one.length}, range))
                    {
                        *within = false;
                        equal = false;
                        break;
                    }
                    equal = core::equal(one, other); // by its bytes (005/05)
                    continue;
                }
                if (is_fixed(&model->types, constant.type))
                {
                    // Element by element, its length its type's (005/06 R2); a repeated form (R35) holds one member for
                    // every element, and two of them compare by their elements once.
                    uint32_t length = fixed_length(&model->types, constant.type);
                    bool left_repeated = length > 1 && array_length(model, left) == 1;
                    bool right_repeated = length > 1 && array_length(model, right) == 1;
                    uint32_t walked = left_repeated && right_repeated ? 1 : length;
                    for (uint32_t index = walked; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, left, left_repeated ? 0 : index), .right = member(model, right, right_repeated ? 0 : index), .counted = true});
                    }
                    continue;
                }
                if (is_map(&model->types, constant.type))
                {
                    // By length, then each key of the left looked up in the right, its value compared with the one
                    // found (11, 005/07 R9): in any order, as a run compares them. Each key compared is a step (R38). A
                    // key holds no map (E0904), so comparing two keys walks no further than this one level.
                    uint32_t length = array_length(model, left);
                    equal = length == array_length(model, right);
                    for (uint32_t entry = equal ? length : 0; entry-- > 0 && kept && equal;)
                    {
                        value_t key = member(model, left, 2 * entry);
                        bool found = false;
                        for (uint32_t other = 0; other < length && !found && *within; other++)
                        {
                            if (!_fold_within(checker, _fold_limit_t::steps, 1, range))
                            {
                                *within = false;
                                break;
                            }
                            bool keys_within = true;
                            found = _equal_values(checker, key, member(model, right, 2 * other), range, &keys_within);
                            *within = *within && keys_within;
                            if (found)
                            {
                                kept = core::push(&pending, pair_t{.left = member(model, left, 2 * entry + 1), .right = member(model, right, 2 * other + 1), .counted = false});
                            }
                        }
                        equal = found;
                    }
                    if (!*within)
                    {
                        equal = false;
                        break;
                    }
                    continue;
                }
                if (is_array(&model->types, constant.type))
                {
                    // By length, then element by element (11, 005/06).
                    uint32_t length = array_length(model, left);
                    equal = length == array_length(model, right);
                    for (uint32_t index = equal ? length : 0; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, left, index), .right = member(model, right, index), .counted = true});
                    }
                    continue;
                }
                if (is_math_type(&model->types, constant.type))
                {
                    // Component by component, each as its scalar compares (11, 005/08 R1); a matrix column by column.
                    for (uint32_t index = math_members(&model->types, constant.type); index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, left, index), .right = member(model, right, index), .counted = false});
                    }
                    continue;
                }
                if (!is_structure(&model->types, constant.type))
                {
                    equal = _fold_comparison(constant.type, _operator_t::equal, constant.bits, model->constants.data[right._value].bits);
                    continue;
                }
                uint32_t fields = _row(checker, _structure_of(checker, constant.type)).field_count;
                for (uint32_t index = fields; index-- > 0 && kept;)
                {
                    kept = core::push(&pending, pair_t{.left = member(model, left, index), .right = member(model, right, index), .counted = false});
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&pending);
            return equal;
        }

        // A comparison gives a `bool` of two values of one type (03 "Comparisons"); two untyped constants compare
        // exactly as integers, and with a float on either side, both in the default type, `float` (C3).
        PYCO_SCRIPT_NOINLINE static _operand_t _compared(_checker_t *checker, const _context_t &context, uint32_t node, _operator_t operation, _side_t left, _side_t right)
        {
            uint32_t first = left.node;
            uint32_t second = right.node;
            source::range_t range = _range(context, node);
            if (same(left.operand.type, TYPE_ERROR) || same(right.operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            // Two with no type between them take the default of the two together (03, AQ685): `float` where one is a
            // float, and a literal's so, part by part. Two of two forms are of two types: a literal's default is its
            // own.
            type_t joined = TYPE_NONE;
            if (mentions_untyped(&checker->model->types, left.operand.type) && mentions_untyped(&checker->model->types, right.operand.type))
            {
                joined = _joined_waiting(checker, left.operand.type, right.operand.type);
                for (uint32_t index = 0; index < 2 && same(joined, TYPE_ERROR); index++)
                {
                    _side_t *side = index == 0 ? &left : &right;
                    side->operand = _literal_waits(&checker->model->types, side->operand.type) ? _defaulted(checker, context, side->node, side->operand) : side->operand;
                    if (same(side->operand.type, TYPE_ERROR))
                    {
                        return ERROR_OPERAND;
                    }
                }
            }
            bool left_untyped = mentions_untyped(&checker->model->types, left.operand.type);
            bool right_untyped = mentions_untyped(&checker->model->types, right.operand.type);
            if (left_untyped && right_untyped)
            {
                bool constants = left.operand.value._value != 0 && right.operand.value._value != 0;
                if (constants && same(left.operand.type, TYPE_UNTYPED_INTEGER) && same(right.operand.type, TYPE_UNTYPED_INTEGER))
                {
                    const constant_t first_value = _constant(checker, left.operand.value);
                    const constant_t second_value = _constant(checker, right.operand.value);
                    int32_t order = core::compare(first_value.integer, second_value.integer);
                    bool result = false;
                    switch (operation)
                    {
                    case _operator_t::equal:
                        result = order == 0;
                        break;
                    case _operator_t::not_equal:
                        result = order != 0;
                        break;
                    case _operator_t::less:
                        result = order < 0;
                        break;
                    case _operator_t::less_equal:
                        result = order <= 0;
                        break;
                    case _operator_t::greater:
                        result = order > 0;
                        break;
                    case _operator_t::greater_equal:
                        result = order >= 0;
                        break;
                    default:
                        PYCO_SCRIPT_ASSERT(false, "a comparison operator");
                        break;
                    }
                    return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, result ? 1 : 0)};
                }
                type_t type = _default_type(checker, joined);
                if (_adapt(checker, context, first, left.range, &left.operand, type) != _adapted_t::adapted || _adapt(checker, context, second, right.range, &right.operand, type) != _adapted_t::adapted)
                {
                    return ERROR_OPERAND;
                }
            }
            else if (left_untyped || right_untyped)
            {
                _side_t *untyped = left_untyped ? &left : &right;
                type_t target = left_untyped ? right.operand.type : left.operand.type;
                _adapted_t adapted = _adapt(checker, context, untyped->node, untyped->range, &untyped->operand, target);
                if (adapted == _adapted_t::failed)
                {
                    return ERROR_OPERAND;
                }
                if (adapted == _adapted_t::mismatch || !same(untyped->operand.type, target))
                {
                    _different_types(checker, left, right, range);
                    return ERROR_OPERAND;
                }
            }
            else if (!same(left.operand.type, right.operand.type))
            {
                // A `T` beside a `?T` or a `T or E` is wrapped (005/04 R2), and anything else is of another type.
                const type_table_t *types = &checker->model->types;
                bool optional = is_optional(types, left.operand.type) || is_result(types, left.operand.type);
                _side_t *wrapped = optional ? &right : &left;
                type_t target = optional ? left.operand.type : right.operand.type;
                if (!(is_optional(types, target) || is_result(types, target)) || _adapt(checker, context, wrapped->node, wrapped->range, &wrapped->operand, target) != _adapted_t::adapted ||
                    !same(wrapped->operand.type, target))
                {
                    _different_types(checker, left, right, range);
                    return ERROR_OPERAND;
                }
            }
            bool equality = operation == _operator_t::equal || operation == _operator_t::not_equal;
            // A type that holds an interface value has no `==` (11, plans/006-abstraction 02 R20, AQ431): E0302, its
            // note naming the place it holds one. An optional compared with `none` asks whether it is empty (08),
            // which any optional answers.
            bool against_none = _kind(context, first) == syntax::node_kind_t::none || _kind(context, second) == syntax::node_kind_t::none;
            if (equality && !against_none && _interface_held(checker, left.operand.type, code_t::e0302, range, core::text("`==`")))
            {
                return ERROR_OPERAND;
            }
            // A type parameter's own (14, plans/006-abstraction 03 R2): `==` needs `comparable` and an order `ordered`,
            // and a value of one is never constant, so nothing folds. A type that only mentions one, `[]T`, is compared
            // by its own kind below, R20's walk having asked for `comparable` above.
            if (is_parameter(&checker->model->types, left.operand.type))
            {
                if (!_parameter_allows(checker, left.operand.type, equality ? CONSTRAINT_COMPARABLE : CONSTRAINT_ORDERED, range))
                {
                    return ERROR_OPERAND;
                }
                return {.type = TYPE_BOOL, .value = {0}};
            }
            if (is_optional(&checker->model->types, left.operand.type) || is_result(&checker->model->types, left.operand.type))
            {
                // By `==` and `!=` alone (08): an optional's order is its value's, which E0802 asks to take out first,
                // and a result's alike (R6), its constants compared by tag, then value.
                if (!equality)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0802, left.range);
                    return ERROR_OPERAND;
                }
                if (left.operand.value._value == 0 || right.operand.value._value == 0)
                {
                    return {.type = TYPE_BOOL, .value = {0}};
                }
                bool within = true;
                bool alike = _equal_values(checker, left.operand.value, right.operand.value, range, &within);
                if (!within)
                {
                    return ERROR_OPERAND; // E9903 (R38)
                }
                return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, alike == (operation == _operator_t::equal) ? 1 : 0)};
            }
            // A string by its bytes in order, which for UTF-8 is the code points' (10, 005/05), every order allowed;
            // two constants folded by those bytes (R9).
            if (is_string(&checker->model->types, left.operand.type))
            {
                if (left.operand.value._value == 0 || right.operand.value._value == 0)
                {
                    return {.type = TYPE_BOOL, .value = {0}};
                }
                core::string_view_t first_text = string_constant(checker->model, left.operand.value);
                core::string_view_t second_text = string_constant(checker->model, right.operand.value);
                size_t shorter = first_text.length < second_text.length ? first_text.length : second_text.length;
                if (!_fold_compared(checker, 2 * uint64_t{shorter}, range))
                {
                    return ERROR_OPERAND; // E9903 (006/04 R24)
                }
                int order = shorter == 0 ? 0 : memcmp(first_text.data, second_text.data, shorter);
                order = order != 0 ? order : (first_text.length < second_text.length ? -1 : (first_text.length > second_text.length ? 1 : 0));
                bool result = false;
                switch (operation)
                {
                case _operator_t::equal:
                    result = order == 0;
                    break;
                case _operator_t::not_equal:
                    result = order != 0;
                    break;
                case _operator_t::less:
                    result = order < 0;
                    break;
                case _operator_t::less_equal:
                    result = order <= 0;
                    break;
                case _operator_t::greater:
                    result = order > 0;
                    break;
                case _operator_t::greater_equal:
                    result = order >= 0;
                    break;
                default:
                    PYCO_SCRIPT_ASSERT(false, "a comparison operator");
                    break;
                }
                return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, result ? 1 : 0)};
            }
            // An array by `==` and `!=` alone, by length and then element by element (11, 005/06), every element type
            // having `==` so far; two constants folded so. A fixed array likewise, its length its type's (06-2). A
            // distinct one's are its base's (16, R39: E0302 there was the checker's).
            type_t compared_base = representation(&checker->model->types, left.operand.type);
            // A map likewise, by its keys and their values in any order (11, 005/07 R9), and a span as an array (R11).
            // A vector component by component, a float one as IEEE compares each (11, 005/08 R1), and a `quat` and a
            // matrix likewise, by `==` and `!=` alone (R6: `<` and its kin are E0302).
            if (is_array(&checker->model->types, compared_base) || is_fixed(&checker->model->types, compared_base) || is_map(&checker->model->types, compared_base) ||
                is_span(&checker->model->types, compared_base) || is_math_type(&checker->model->types, compared_base))
            {
                if (!equality)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    return ERROR_OPERAND;
                }
                if (left.operand.value._value == 0 || right.operand.value._value == 0)
                {
                    return {.type = TYPE_BOOL, .value = {0}};
                }
                bool within = true;
                bool alike = _equal_values(checker, left.operand.value, right.operand.value, range, &within);
                if (!within)
                {
                    return ERROR_OPERAND; // E9903 (R38)
                }
                return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, alike == (operation == _operator_t::equal) ? 1 : 0)};
            }
            // A distinct type compares as its representation, giving `bool` (16, 005/02 R4); an enum by `==` and `!=`
            // alone, by case (11, 005/03 R1), so as its integer, and one with payloads by case and then payload (R9).
            if (is_enumeration(&checker->model->types, representation(&checker->model->types, left.operand.type)) || is_handle(&checker->model->types, representation(&checker->model->types, left.operand.type)))
            {
                if (!equality)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, range);
                    return ERROR_OPERAND;
                }
                if (left.operand.value._value == 0 || right.operand.value._value == 0)
                {
                    return {.type = TYPE_BOOL, .value = {0}};
                }
                type_t compared = representation(&checker->model->types, left.operand.type);
                bool within = true;
                bool alike = is_enumeration(&checker->model->types, compared) && has_payloads(&checker->model->types, compared) ? _equal_values(checker, left.operand.value, right.operand.value, range, &within)
                                                                            : _constant(checker, left.operand.value).bits == _constant(checker, right.operand.value).bits;
                if (!within)
                {
                    return ERROR_OPERAND; // E9903 (R38)
                }
                return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, alike == (operation == _operator_t::equal) ? 1 : 0)};
            }
            type_t type = operand_representation(&checker->model->types, left.operand.type);
            bool structure = is_structure(&checker->model->types, type);
            if ((!is_scalar(&checker->model->types, type) && !structure) || ((same(type, TYPE_BOOL) || structure) && !equality))
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, range);
                return ERROR_OPERAND;
            }
            if (left.operand.value._value == 0 || right.operand.value._value == 0)
            {
                return {.type = TYPE_BOOL, .value = {0}};
            }
            bool within = true;
            bool result = structure ? _equal_values(checker, left.operand.value, right.operand.value, range, &within) == (operation == _operator_t::equal)
                                    : _fold_comparison(type, operation, _constant(checker, left.operand.value).bits, _constant(checker, right.operand.value).bits);
            if (!within)
            {
                return ERROR_OPERAND; // E9903 (R38)
            }
            return {.type = TYPE_BOOL, .value = _typed_value(checker, TYPE_BOOL, result ? 1 : 0)};
        }

        // A comparison's two operands, then the comparison (K3: _unary's rule).
        PYCO_SCRIPT_NOINLINE static _operand_t _comparison(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t first = syntax::child(context.tree, node, 0);
            uint32_t second = syntax::child(context.tree, node, 1);
            _operator_t operation = _operator_of(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, 1))));
            // `none` takes its type from the other side (08), so a side that is one is checked after the other.
            bool none_first = _kind(context, first) == syntax::node_kind_t::none && _kind(context, second) != syntax::node_kind_t::none;
            _side_t left = {.operand = ERROR_OPERAND, .node = first, .range = _range(context, first)};
            _side_t right = {.operand = ERROR_OPERAND, .node = second, .range = _range(context, second)};
            if (none_first)
            {
                right.operand = _expression(checker, context, second, TYPE_NONE);
                left.operand = _expression(checker, context, first, right.operand.type);
            }
            else
            {
                // A literal waits for the other side's type (AQ685), but beside `none`, which takes the literal's.
                bool none = _kind(context, second) == syntax::node_kind_t::none;
                left.operand = _expression(checker, context, first, TYPE_NONE, !none);
                right.operand = _expression(checker, context, second, none ? left.operand.type : TYPE_NONE, !none);
            }
            return _compared(checker, context, node, operation, left, right);
        }

        // ---- the ternary --------------------------------------------------------------------------------------------

        // `if c then a else if d then b else e` (04 "The ternary"): each condition a `bool` (E0401), the arms of one
        // type (E0418), untyped arms adapting as beside an operator. Constant when its conditions and arms are.
        PYCO_SCRIPT_NOINLINE void _not_a_condition(_checker_t *checker, const _context_t &context, uint32_t part, _operand_t operand)
        {
            if (is_optional(&checker->model->types, operand.type) || is_result(&checker->model->types, operand.type))
            {
                _valued(checker, context, part, operand); // an optional's presence is `maybe != none` (08)
                return;
            }
            source::range_t written = _range(context, part);
            diagnostics::report(checker->diagnostics, code_t::e0401, written);
            type_t scalar = operand_representation(&checker->model->types, operand.type);
            if (same(scalar, TYPE_BOOL) && !same(operand.type, TYPE_BOOL))
            {
                // A distinct `bool` is no `bool` (005/02 R4a): its conversion is the fix.
                core::string_builder_t *replacement = _scratch(checker);
                if (!core::append(replacement, core::text("bool(")) || !core::append(replacement, _text(checker, written)) || !core::append(replacement, core::text(")")))
                {
                    _refused(checker);
                }
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("convert it to `bool`"));
                diagnostics::edit(checker->diagnostics, written, core::view(replacement));
            }
            else if (is_integer(&checker->model->types, scalar) || same(operand.type, TYPE_UNTYPED_INTEGER))
            {
                core::string_builder_t *replacement = _scratch(checker);
                if (!core::append(replacement, _text(checker, written)) || !core::append(replacement, core::text(" != 0")))
                {
                    _refused(checker);
                }
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("compare with zero"));
                diagnostics::edit(checker->diagnostics, written, core::view(replacement));
            }
        }

        // Whether every one of a ternary's parts is constant, its conditions and its arms.
        static bool _all_constant(const core::array_t<_operand_t> &parts)
        {
            bool constant = true;
            for (uint32_t index = 0; index < parts.count && constant; index++)
            {
                constant = parts.data[index].value._value != 0;
            }
            return constant;
        }

        // What a ternary's checked parts make: the arms take the first typed arm's type, and with none they stay an
        // untyped constant when the ternary is constant, a constant ternary being its chosen arm, and wait for a type
        // when it is not (03, AQ685).
        PYCO_SCRIPT_NOINLINE static _operand_t _ternary_value(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<_operand_t> *parts, type_t type, type_t waiting, bool failed, type_t expected, _giving_t taken)
        {
            uint32_t count = parts->count;
            // An interface expected reaches the arms (plans/006-abstraction 02 R19): each converts to it as an argument
            // does, so arms of two satisfying types are one interface's, never E0418 (AQ426).
            if (is_interface(&checker->model->types, expected) && !failed)
            {
                type = expected;
            }
            bool constant = _all_constant(*parts);
            if (same(type, TYPE_NONE) && !constant && !failed)
            {
                return {.type = waiting, .value = {0}}; // arms of untyped constants alone wait for a type (AQ685)
            }
            for (uint32_t index = 1; index < count && !same(type, TYPE_NONE) && !same(type, TYPE_ERROR); index += (index + 2 < count ? 2 : 1))
            {
                uint32_t part = syntax::child(context.tree, node, index);
                _operand_t *arm = &core::at(parts, index);
                if (same(arm->type, TYPE_ERROR))
                {
                    continue;
                }
                if (taken == _giving_t::converted)
                {
                    *arm = _typed_part(checker, context, part, type, taken);
                    failed = failed || same(arm->type, TYPE_ERROR);
                    continue;
                }
                _adapted_t adapted = _adapt(checker, context, part, _range(context, part), arm, type);
                if (adapted == _adapted_t::failed)
                {
                    failed = true;
                }
                else if (adapted == _adapted_t::mismatch || !same(arm->type, type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0418, _range(context, part));
                    failed = true;
                }
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            _operand_t result = {.type = same(type, TYPE_NONE) ? waiting : type, .value = {0}};
            if (_all_constant(*parts)) // a literal's arm is one once it has its type
            {
                uint32_t chosen = count - 1;
                for (uint32_t index = 0; index + 1 < count; index += 2)
                {
                    if (_constant(checker, core::at(parts, index).value).bits)
                    {
                        chosen = index + 1;
                        break;
                    }
                }
                uint32_t arm = syntax::child(context.tree, node, chosen);
                _side_t side = {.operand = core::at(parts, chosen), .node = arm, .range = _range(context, arm)};
                result.value = same(result.type, TYPE_UNTYPED_FLOAT) ? _arm_as_untyped_float(checker, context, side) : side.operand.value;
            }
            return result;
        }

        bool _defers_none(const _checker_t *checker, const _context_t &context, uint32_t arm, type_t expected)
        {
            while (_kind(context, arm) == syntax::node_kind_t::parenthesized)
            {
                arm = syntax::child(context.tree, arm, 0);
            }
            // A place whose type is in error is no arm's fault, so its `none` waits for nothing (AQ570).
            return _kind(context, arm) == syntax::node_kind_t::none && !is_optional(&checker->model->types, expected) && !same(expected, TYPE_ERROR);
        }

        void _arm_waits(_checker_t *checker, type_t arm, type_t *waiting, type_t *type)
        {
            const type_table_t *types = &checker->model->types;
            type_t joined = same(*waiting, TYPE_NONE) ? arm : _joined_waiting(checker, *waiting, arm);
            if (same(joined, TYPE_ERROR))
            {
                // A number beside a literal, or two of two forms: the literal's own type, the first one's, and the
                // other arm is the one of another type.
                *type = same(*type, TYPE_NONE) ? _default_type(checker, is_untyped(types, *waiting) ? arm : *waiting) : *type;
                return;
            }
            *waiting = joined;
        }

        // A ternary's arm, which is a value: a call that returns nothing is E0419 (04), and one of several results
        // E0514.
        PYCO_SCRIPT_NOINLINE static _operand_t _arm(_checker_t *checker, const _context_t &context, uint32_t part, type_t expected)
        {
            _operand_t operand = _results_or_value(checker, context, part, expected, true);
            if (!_is_results(checker, operand.type))
            {
                return operand;
            }
            bool none = result_count(&checker->model->types, operand.type) == 0;
            diagnostics::report(checker->diagnostics, none ? code_t::e0419 : code_t::e0514, _range(context, part));
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _ternary(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            core::array_t<_operand_t> parts = {.allocator = checker->allocator};
            if (!core::resize(&parts, count))
            {
                _refused(checker);
                return ERROR_OPERAND;
            }
            bool failed = false;
            type_t type = TYPE_NONE;
            type_t optional = TYPE_NONE; // the first arm's type that is an optional, which the others take (005/04 R2)
            type_t waiting = TYPE_NONE;  // the arms' that wait for one, together (AQ685)
            bool deferred = false;
            bool unknown = false; // an arm is in error, whose type might have been a `none`'s
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                bool condition = index % 2 == 0 && index + 1 < count;
                if (!condition && _defers_none(checker, context, part, expected))
                {
                    deferred = true; // checked once the arms give it a type
                    continue;
                }
                _operand_t operand = condition ? _expression(checker, context, part, TYPE_NONE) : _arm(checker, context, part, expected);
                // A function value is never chosen by an expression (U2, R20): E1103 at the arm that gives one.
                PYCO_SCRIPT_UNUSED(!condition && _escapes(checker, context, part, &operand, "chosen by an expression"));
                core::at(&parts, index) = operand;
                optional = !condition && same(optional, TYPE_NONE) && is_optional(&checker->model->types, operand.type) ? operand.type : optional;
                if (same(operand.type, TYPE_ERROR))
                {
                    failed = true;
                    unknown = unknown || !condition;
                    continue;
                }
                if (condition && !same(operand.type, TYPE_BOOL))
                {
                    _not_a_condition(checker, context, part, operand);
                    failed = true;
                }
                else if (!condition && mentions_untyped(&checker->model->types, operand.type))
                {
                    _arm_waits(checker, operand.type, &waiting, &type);
                }
                else if (!condition && same(type, TYPE_NONE))
                {
                    type = operand.type;
                }
            }
            type = same(optional, TYPE_NONE) ? type : optional;
            type = deferred && same(type, TYPE_NONE) && _literal_waits(&checker->model->types, waiting) ? _default_type(checker, waiting) : type; // what a `none` beside it takes
            for (uint32_t index = 1; index < count && deferred; index += (index + 2 < count ? 2 : 1))
            {
                uint32_t part = syntax::child(context.tree, node, index);
                if (_defers_none(checker, context, part, expected))
                {
                    core::at(&parts, index) = _expression(checker, context, part, same(type, TYPE_NONE) && unknown ? TYPE_ERROR : type);
                    failed = failed || same(core::at(&parts, index).type, TYPE_ERROR);
                }
            }
            _operand_t result = _ternary_value(checker, context, node, &parts, type, waiting, failed, expected, _giving_t::given);
            core::destroy(&parts);
            return result;
        }

        _operand_t _typed_ternary(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken)
        {
            core::array_t<_operand_t> parts = {.allocator = checker->allocator};
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node); index++)
            {
                if (!core::push(&parts, _recorded(context, syntax::child(context.tree, node, index))))
                {
                    _refused(checker);
                    core::destroy(&parts);
                    return ERROR_OPERAND;
                }
            }
            _operand_t result = _ternary_value(checker, context, node, &parts, target, TYPE_NONE, false, TYPE_NONE, taken);
            core::destroy(&parts);
            return result;
        }

        // ---- types --------------------------------------------------------------------------------------------------

        struct _spelling_t
        {
            const char *written;
            const char *meant;
        };

        // Other languages' type names (03 "Type names"), for E0315's fix.
        static const _spelling_t SPELLINGS[] = {
            {"uint", "uint32"},
            {"unsigned", "uint32"},
            {"double", "float64"},
            {"long", "int64"},
            {"short", "int16"},
            {"i8", "int8"},
            {"i16", "int16"},
            {"i32", "int32"},
            {"i64", "int64"},
            {"u8", "uint8"},
            {"u16", "uint16"},
            {"u32", "uint32"},
            {"u64", "uint64"},
            {"f32", "float32"},
            {"f64", "float64"},
            {"Vector2", "vec2"},
            {"Vector3", "vec3"},
            {"Vector4", "vec4"},
            {"Vec2", "vec2"},
            {"Vec3", "vec3"},
            {"Vec4", "vec4"},
            {"float2", "vec2"},
            {"float3", "vec3"},
            {"float4", "vec4"},
            {"Quaternion", "quat"},
            {"Quat", "quat"},
        };

        static void _not_a_type(_checker_t *checker, const _context_t &context, uint32_t node, bool known)
        {
            source::range_t range = _range(context, node);
            core::string_view_t written = _text(checker, range);
            diagnostics::report(checker->diagnostics, code_t::e0315, range, written);
            if (known)
            {
                return;
            }
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(SPELLINGS); index++)
            {
                if (core::equal(written, core::text(SPELLINGS[index].written)))
                {
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("Pyco Script's name for it"));
                    diagnostics::edit(checker->diagnostics, range, core::text(SPELLINGS[index].meant));
                    return;
                }
            }
            // 16: neither is built in, and a module that wants one defines it.
            if (core::equal(written, core::text("byte")))
            {
                diagnostics::note(checker->diagnostics, core::text("`byte` is not built in: a module that wants one defines it, `byte :: uint8`"));
            }
            else if (core::equal(written, core::text("rune")))
            {
                diagnostics::note(checker->diagnostics, core::text("`rune` is not built in: a module that wants one defines it, `rune :: uint32`"));
            }
        }

        // `a or b` where a type or a value could stand and a side names a value (AQ539, grammar.md): E0313 at the `or`,
        // its fix `||`, as the parser gives it where no type could stand. An undeclared name beside the value is an
        // error of its own.
        PYCO_SCRIPT_NOINLINE static void _or_of_values(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t word = _node(context, syntax::child(context.tree, node, 0)).last_token + 1;
            while (syntax::kind(core::at(&context.tree->tokens.tokens, word)) != syntax::token_kind_t::keyword_or)
            {
                word++; // past what closes the left side
            }
            source::range_t range = _token_range(context, word);
            diagnostics::report(checker->diagnostics, code_t::e0313, range, _text(checker, range));
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write the operator"));
            diagnostics::edit(checker->diagnostics, range, core::text("||"));
            for (uint32_t index = 0; index < 2; index++)
            {
                uint32_t side = syntax::child(context.tree, node, index);
                symbol_t module = {0};
                if (_side_declared(checker, context, side))
                {
                    continue;
                }
                if (_kind(context, side) == syntax::node_kind_t::postfix && _is_qualified(checker, context, side, &module))
                {
                    PYCO_SCRIPT_UNUSED(_export(checker, context, side, module, true));
                }
                else
                {
                    _undefined(checker, context, _kind(context, side) == syntax::node_kind_t::name ? side : syntax::child(context.tree, side, 0));
                }
            }
        }

        // `T or E` (08, 005/04 R1): its success, one type or, in a signature, a `results` type of several values
        // (`(layout, int) or parse_error`), and its error; the error type in error or either part's makes the whole.
        static type_t _result_type(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t success_node = syntax::child(context.tree, node, 0);
            type_t success = TYPE_ERROR;
            if (_kind(context, success_node) == syntax::node_kind_t::results && syntax::child_count(context.tree, success_node) != 1)
            {
                core::array_t<type_t> listed = {.allocator = checker->allocator};
                bool failed = false;
                for (uint32_t index = 0; index < syntax::child_count(context.tree, success_node); index++)
                {
                    type_t one = _resolve_type(checker, context, syntax::child(context.tree, success_node, index));
                    failed = failed || same(one, TYPE_ERROR);
                    if (!core::push(&listed, one))
                    {
                        _refused(checker);
                    }
                }
                if (!failed && !intern_results(&checker->model->types, {.data = listed.data, .count = listed.count}, &success))
                {
                    _refused(checker);
                    success = TYPE_ERROR;
                }
                core::destroy(&listed);
            }
            else
            {
                success = _resolve_type(checker, context, _kind(context, success_node) == syntax::node_kind_t::results ? syntax::child(context.tree, success_node, 0) : success_node);
            }
            type_t error = _resolve_type(checker, context, syntax::child(context.tree, node, 1));
            if (same(success, TYPE_ERROR) || same(error, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            type_t result = TYPE_ERROR;
            if (!intern_result(&checker->model->types, success, error, &result))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return _held_optional(checker, result, _range(context, node)); // E9918 and E9915 at it (R17)
        }

        // `span[T]` (11, 005/07 R11): one type argument (E1405 otherwise), a `&` or `&mutable` parameter's own type
        // alone. Anywhere else, inside another type included, it escapes (E1103 at it); its element is still resolved.
        static type_t _span_type(_checker_t *checker, const _context_t &context, uint32_t node, bool parameter)
        {
            uint32_t bracket = syntax::child_count(context.tree, node) == 2 ? syntax::child(context.tree, node, 1) : 0;
            if (bracket == 0 || _kind(context, bracket) != syntax::node_kind_t::bracket || syntax::child_count(context.tree, bracket) != 1)
            {
                diagnostics::report(checker->diagnostics, code_t::e1405, _range(context, node));
                return TYPE_ERROR;
            }
            type_t element = _resolve_type(checker, context, syntax::child(context.tree, bracket, 0));
            if (!parameter)
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, _range(context, node));
                return TYPE_ERROR;
            }
            type_t span = TYPE_ERROR;
            if (!same(element, TYPE_ERROR) && !intern_span(&checker->model->types, element, &span))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return span;
        }

        // A function type (12, plans/006-abstraction 01 R19): its parameters' types and modes and its result, interned
        // as a signature, so two writings of it are one type. Each of its parameters' types is a parameter's own, so a
        // span or a function type may stand there; its result is no parameter's. Written only as a parameter's own
        // type, as a span's is; anywhere else, inside another type included, it escapes (E1103 at it), its parts still
        // resolved.
        static type_t _function_type(_checker_t *checker, const _context_t &context, uint32_t node, bool parameter)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t results = count > 0 && _kind(context, syntax::child(context.tree, node, count - 1)) == syntax::node_kind_t::results ? syntax::child(context.tree, node, count - 1) : 0;
            uint32_t parameters = results != 0 ? count - 1 : count;
            core::array_t<type_t> types = {.allocator = checker->allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
            bool erroneous = false;
            for (uint32_t index = 0; index < parameters; index++)
            {
                uint32_t entry = syntax::child(context.tree, node, index);
                uint32_t typed = entry;
                parameter_mode_t mode = parameter_mode_t::value;
                if (_kind(context, entry) == syntax::node_kind_t::parameter_type)
                {
                    uint8_t flags = _node(context, entry).flags;
                    mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : parameter_mode_t::reference;
                    typed = syntax::child(context.tree, entry, 0);
                }
                checker->span_parameter = true;
                type_t type = _resolve_type(checker, context, typed);
                checker->span_parameter = false;
                // A span by value is E1102, as a parameter's is (11).
                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, typed));
                    type = TYPE_ERROR;
                }
                // A function type's parameter of a function type is passed by value alone (R25).
                type = _function_by_reference(checker, context, type, mode, _node(context, typed).first_token) ? TYPE_ERROR : type;
                erroneous = erroneous || same(type, TYPE_ERROR);
                if (!core::push(&types, type) || !core::push(&modes, mode))
                {
                    _refused(checker);
                }
            }
            type_t result = TYPE_ERROR;
            uint32_t result_count = results != 0 ? syntax::child_count(context.tree, results) : 0;
            if (result_count == 1)
            {
                result = _resolve_type(checker, context, syntax::child(context.tree, results, 0));
            }
            else
            {
                core::array_t<type_t> listed = {.allocator = checker->allocator};
                for (uint32_t index = 0; index < result_count; index++)
                {
                    if (!core::push(&listed, _resolve_type(checker, context, syntax::child(context.tree, results, index))))
                    {
                        _refused(checker);
                    }
                }
                // A refused push leaves the lists short, which no type is made of (AQ32's class).
                if (!checker->refused && !intern_results(&checker->model->types, {.data = listed.data, .count = listed.count}, &result))
                {
                    _refused(checker);
                }
                core::destroy(&listed);
            }
            erroneous = erroneous || same(result, TYPE_ERROR);
            type_t signature = TYPE_ERROR;
            if (!erroneous && !checker->refused && !intern_signature(&checker->model->types, {.data = types.data, .count = types.count}, {.data = modes.data, .count = modes.count}, result, &signature))
            {
                _refused(checker);
            }
            core::destroy(&types);
            core::destroy(&modes);
            if (!parameter)
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, _range(context, node));
                diagnostics::label(checker->diagnostics, _range(context, node), core::text("a function type is written only as a parameter's own type"));
                return TYPE_ERROR;
            }
            return signature;
        }

        // An inline function (12, plans/006-abstraction 01 R6 to R9): written only where a function type is expected,
        // an argument of a parameter of one (U2, R20: anywhere else E1103 at it). Its signature is the one it writes,
        // which its parameter's type is held to as any argument's is (E0506 at the call). Its body is checked as a
        // function's in a body of its own, the enclosing one waiting as it was (R8), and its captures are the enclosing
        // variables it reads, in the order of their first use (R6).
        _operand_t _inline_function(_checker_t *checker, const _context_t &context, uint32_t node, bool function_expected)
        {
            source::range_t range = _range(context, node);
            if (!function_expected)
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, range);
                diagnostics::label(checker->diagnostics, range, core::text("an inline function stands only as an argument of a function type"));
                return ERROR_OPERAND;
            }
            // In a body it stands in that body's function; in a constant's expression, a module's where no body is open
            // or a body's own, in the constant, whose made function holds it (04 R4, AQ480, Q10).
            symbol_kind_t owner_kind = _row(checker, checker->owner).kind;
            bool held = context.body == nullptr || owner_kind == symbol_kind_t::local_constant || is_nameless(owner_kind);
            symbol_t holder = held ? checker->owner : checker->current->function;
            const symbol_row_t &enclosing = _row(checker, holder);
            symbol_t function = _add_symbol(checker, {.kind = symbol_kind_t::function, .name = enclosing.name, .module = context.module, ._place = {.file = context.file, .node = node, .name_node = node}, .type = TYPE_ERROR,
                                                       .flags = SYMBOL_INLINE, .target = holder});
            if (function._value == 0)
            {
                _refused(checker);
                return ERROR_OPERAND;
            }
            _signed_apart(checker, function);
            _record_symbol(context, node, function);
            _use(checker, function); // its enclosing definition's, so what it uses is reached from there (W0203)
            // Its holder's inline functions, a chain, so a run's closure finds them without a pass over every symbol
            // (04 R3 (b)).
            const uint32_t *first = core::find(&checker->inline_first, holder._value);
            if (!core::insert(&checker->inline_next, function._value, first != nullptr ? *first : 0u) || !core::insert(&checker->inline_first, holder._value, function._value))
            {
                _refused(checker);
                return ERROR_OPERAND;
            }
            core::array_t<symbol_t> parameters = {.allocator = checker->allocator};
            core::array_t<type_t> types = {.allocator = checker->allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
            _signature(checker, function, &parameters, &types, &modes);
            // A parameter's type in error (E1102, E1203, ...) was reported at it: the value is in error, so no E0506
            // follows at the argument, and the body is still checked for its own errors.
            bool erroneous = false;
            for (uint32_t index = 0; index < types.count; index++)
            {
                erroneous = erroneous || same(types.data[index], TYPE_ERROR);
            }
            core::destroy(&types);
            core::destroy(&modes);
            if (!checker->refused && !same(_row(checker, function).type, TYPE_ERROR))
            {
                _check_inline_body(checker, context, function, {.data = parameters.data, .count = parameters.count});
            }
            core::destroy(&parameters);
            return erroneous ? ERROR_OPERAND : _operand_t{.type = _row(checker, function).type, .value = {0}};
        }

        static type_t _resolve_type_form(_checker_t *checker, const _context_t &context, uint32_t node);

        type_t _resolve_type(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _at_t at = checker->at; // where a need met inside stands (006/04 R15)
            checker->at = {.file = context.file, .node = node, .level = _node(context, node).level};
            type_t type = _resolve_type_form(checker, context, node);
            checker->at = at;
            return type;
        }

        static type_t _resolve_type_form(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            type_t type = TYPE_ERROR;
            source::range_t range = _range(context, node);
            bool span_parameter = checker->span_parameter;
            checker->span_parameter = false;
            switch (syntax::type_kind(context.tree, node))
            {
            case syntax::node_kind_t::name:
            {
                symbol_t found = _lookup(checker, context, _name(context, node));
                if (found._value == 0)
                {
                    _not_a_type(checker, context, node, false);
                    break;
                }
                symbol_t symbol = _meaning(checker, found);
                if (symbol._value != found._value)
                {
                    _use(checker, found);
                }
                _record_symbol(context, node, symbol);
                _use(checker, symbol);
                symbol_row_t &row = _row(checker, symbol);
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    break; // reported where it was declared
                }
                if (row.kind == symbol_kind_t::module_name)
                {
                    _module_used(checker, context, node);
                }
                else if (row.kind == symbol_kind_t::built_in_type || row.kind == symbol_kind_t::structure)
                {
                    _built_in_type_used(checker, context, row, range);
                    type = row.type;
                }
                else if (row.kind == symbol_kind_t::interface_type)
                {
                    type = row.type; // its own type, interned where it is defined (13)
                }
                else if (row.kind == symbol_kind_t::type_parameter)
                {
                    // Its parameter type in the generic, its argument in an instance (03 R3).
                    type = _bound_type(checker, symbol);
                }
                else if (row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type)
                {
                    type = _definition_type_walked(checker, symbol); // an alias is its target's handle (005/02 R5); its lengths' constants first (R34)
                }
                else if (row.kind == symbol_kind_t::enumeration)
                {
                    type = _enumeration_type(checker, symbol);
                }
                else if (row.kind == symbol_kind_t::span_type || row.kind == symbol_kind_t::generic_type || row.kind == symbol_kind_t::optional_type)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1406, range); // `span`, `optional` or `stack` alone, its arguments unsaid (14)
                }
                else if (row.kind == symbol_kind_t::unsupported_built_in && (row.flags & SYMBOL_TYPE))
                {
                    _unsupported(checker, row.feature, context.file, range);
                }
                else if (row.kind != symbol_kind_t::unsupported_definition && row.kind != symbol_kind_t::module_declaration)
                {
                    _not_a_type(checker, context, node, true);
                }
                break;
            }
            case syntax::node_kind_t::array_type:
                // `[]T` (09, 005/06 R1).
                type = _array_type(checker, _resolve_type(checker, context, syntax::child(context.tree, node, 0)));
                break;
            case syntax::node_kind_t::fixed_array_type:
                // `[N]T` (09, 005/06 R2), E9918 and E9915 at it once the records are laid out.
                type = _held_optional(checker, _fixed_type(checker, context, node), range);
                break;
            case syntax::node_kind_t::map_type:
            {
                // `[K: V]` (09, 005/07 R1), checked whole; `[count: ready or done]` is a map of values, not one
                // (E0313).
                uint32_t value = syntax::map_type_part(context.tree, node, 1);
                if (_kind(context, value) == syntax::node_kind_t::result_type && _joins_values(checker, context, value))
                {
                    _or_of_values(checker, context, value);
                    break;
                }
                type = _map_type(checker, context, node);
                break;
            }
            case syntax::node_kind_t::optional_type:
                type = _held_optional(checker, _optional_type(checker, _resolve_type(checker, context, syntax::child(context.tree, node, 0))), range);
                break;
            case syntax::node_kind_t::result_type:
                if (_joins_values(checker, context, node))
                {
                    _or_of_values(checker, context, node);
                    break;
                }
                type = _result_type(checker, context, node);
                break;
            case syntax::node_kind_t::function_type:
                // An async function type is E2311 (23), no value of this version; any other, its signature (12).
                if (_node(context, node).flags & syntax::NODE_ASYNC)
                {
                    _unsupported(checker, feature_t::coroutines, context.file, range);
                    break;
                }
                type = _function_type(checker, context, node, span_parameter);
                break;
            case syntax::node_kind_t::task_type:
                _unsupported(checker, feature_t::coroutines, context.file, range);
                break;
            case syntax::node_kind_t::postfix:
            {
                // A generic type's instance, `span[int]`, or a type a module exports, `shapes.circle`.
                uint32_t operand = syntax::child(context.tree, node, 0);
                symbol_t module = {0};
                if (_is_qualified(checker, context, node, &module))
                {
                    _use(checker, module);
                    _record_symbol(context, operand, module);
                    symbol_t reached = _export(checker, context, node, module, true);
                    if (reached._value == 0)
                    {
                        break; // E1713, or a module name in error
                    }
                    _record_symbol(context, syntax::child(context.tree, node, 1), reached);
                    _record_resolution(context, syntax::child(context.tree, node, 1), resolution_t::export_name);
                    _use(checker, reached);
                    const symbol_row_t &exported = _row(checker, reached);
                    if ((exported.kind == symbol_kind_t::structure || exported.kind == symbol_kind_t::interface_type || exported.kind == symbol_kind_t::built_in_type) && !(exported.flags & SYMBOL_ERRONEOUS))
                    {
                        type = exported.type;
                    }
                    else if ((exported.kind == symbol_kind_t::alias || exported.kind == symbol_kind_t::distinct_type) && !(exported.flags & SYMBOL_ERRONEOUS))
                    {
                        type = _definition_type_walked(checker, reached);
                    }
                    else if (exported.kind == symbol_kind_t::enumeration && !(exported.flags & SYMBOL_ERRONEOUS))
                    {
                        type = _enumeration_type(checker, reached);
                    }
                    else if (exported.kind == symbol_kind_t::generic_type && !(exported.flags & SYMBOL_ERRONEOUS))
                    {
                        type = _instance_type(checker, context, reached, syntax::child_count(context.tree, node) == 3 ? syntax::child(context.tree, node, 2) : 0, range);
                    }
                    else if (exported.kind == symbol_kind_t::unsupported_definition)
                    {
                        _unsupported(checker, exported.feature, context.file, range);
                    }
                    else if (!(exported.flags & SYMBOL_ERRONEOUS))
                    {
                        _not_a_type(checker, context, node, true);
                    }
                    break;
                }
                symbol_t symbol = _kind(context, operand) == syntax::node_kind_t::name ? _meaning(checker, _lookup(checker, context, _name(context, operand))) : symbol_t{0};
                if (symbol._value == 0)
                {
                    _not_a_type(checker, context, operand, false);
                    break;
                }
                const symbol_row_t &row = _row(checker, symbol);
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    break;
                }
                if (row.kind == symbol_kind_t::module_name)
                {
                    _module_used(checker, context, operand); // `shapes[int]`, or `shapes?.circle`
                }
                else if (row.kind == symbol_kind_t::generic_type && syntax::child_count(context.tree, node) == 2)
                {
                    _record_symbol(context, operand, symbol);
                    _use(checker, symbol);
                    type = _instance_type(checker, context, symbol, syntax::child(context.tree, node, 1), range);
                }
                else if (row.kind == symbol_kind_t::span_type)
                {
                    type = _span_type(checker, context, node, span_parameter);
                }
                else if (row.kind == symbol_kind_t::optional_type)
                {
                    // `optional[T]`, `?T` written out (08, plans/006-abstraction 03 R13): one type argument, E1405 at
                    // the name with its arguments otherwise.
                    uint32_t bracket = syntax::child_count(context.tree, node) == 2 ? syntax::child(context.tree, node, 1) : 0;
                    if (bracket == 0 || _kind(context, bracket) != syntax::node_kind_t::bracket || syntax::child_count(context.tree, bracket) != 1)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e1405, range);
                    }
                    else
                    {
                        _record_symbol(context, operand, symbol);
                        _record_resolution(context, bracket, resolution_t::type_argument);
                        type_t value = _resolve_type(checker, context, syntax::child(context.tree, bracket, 0));
                        type = same(value, TYPE_ERROR) ? TYPE_ERROR : _held_optional(checker, _optional_type(checker, value), range);
                    }
                }
                else if (row.kind == symbol_kind_t::unsupported_built_in)
                {
                    _unsupported(checker, row.feature, context.file, range);
                }
                else if (row.kind == symbol_kind_t::built_in_type || row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::alias ||
                         row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1405, range); // type arguments on a type of none (03 R13)
                }
                else if (row.kind != symbol_kind_t::unsupported_definition && row.kind != symbol_kind_t::module_declaration)
                {
                    _not_a_type(checker, context, operand, true);
                }
                break;
            }
            case syntax::node_kind_t::error:
                break;
            default:
                _not_a_type(checker, context, node, true);
                break;
            }
            // An alias of a function type (16) is one only where a function type can be written (R19): a parameter's
            // own type; anywhere else E1103 at the name, as at the type itself.
            if (_kind(context, node) != syntax::node_kind_t::function_type && !span_parameter && is_signature(&checker->model->types, type))
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, range);
                diagnostics::label(checker->diagnostics, range, core::text("an alias of a function type is written only as a parameter's own type"));
                type = TYPE_ERROR;
            }
            _record(context, node, type, {0});
            return type;
        }

        type_t _instance_type(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t bracket, source::range_t range)
        {
            const symbol_row_t row = _row(checker, generic);
            if (bracket == 0 || _kind(context, bracket) != syntax::node_kind_t::bracket || syntax::child_count(context.tree, bracket) != row.field_count)
            {
                diagnostics::report(checker->diagnostics, code_t::e1405, range);
                return TYPE_ERROR;
            }
            _record_resolution(context, bracket, resolution_t::type_argument);
            core::array_t<type_t> arguments = {.allocator = checker->allocator};
            bool failed = !core::resize(&arguments, row.field_count);
            if (failed)
            {
                _refused(checker);
            }
            for (uint32_t place = 0; place < row.field_count && !failed; place++)
            {
                uint32_t written = syntax::child(context.tree, bracket, place);
                arguments.data[place] = _resolve_type(checker, context, written);
                failed = same(arguments.data[place], TYPE_ERROR) || !_meets_constraints(checker, context, arguments.data[place], {row.first_field + place}, _range(context, written));
            }
            type_t type = TYPE_ERROR;
            if (!failed)
            {
                PYCO_SCRIPT_UNUSED(_type_instance(checker, range, generic, {.data = arguments.data, .count = arguments.count}, &type));
            }
            core::destroy(&arguments);
            return type;
        }

        // ---- cases --------------------------------------------------------------------------------------------------

        // `.low` where a value goes (07): E0702, whose fix writes the enum's name before it, from the enum type
        // expected there, as the file writes it (005/03 R1); no fix where nothing gives an enum that has the case.
        PYCO_SCRIPT_NOINLINE static void _implicit_case(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            source::range_t range = _range(context, node);
            diagnostics::report(checker->diagnostics, code_t::e0702, range);
            const type_table_t *types = &checker->model->types;
            type_t enumeration = same(expected, TYPE_NONE) || same(expected, TYPE_ERROR) ? TYPE_NONE : representation(types, expected);
            if (!is_enumeration(types, enumeration))
            {
                return;
            }
            core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, node).last_token).payload};
            symbol_t member = _member(checker, {enumeration_symbol(types, enumeration)}, name);
            if (member._value == 0 || _row(checker, member).kind != symbol_kind_t::enum_case)
            {
                return;
            }
            symbol_t named = is_distinct(types, expected) ? symbol_t{distinct_symbol(types, expected)} : symbol_t{enumeration_symbol(types, enumeration)};
            core::string_builder_t *fixed = _scratch(checker);
            bool written = false;
            if (!_append_written(checker, context, named, fixed, &written) || !core::append(fixed, _text(checker, range)))
            {
                _refused(checker);
                return;
            }
            if (written)
            {
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("name the case's enum"));
                diagnostics::edit(checker->diagnostics, range, core::view(fixed));
            }
        }

        // ---- the dispatch -------------------------------------------------------------------------------------------

        // The parts of a construct beyond the subset that are expressions in their own right (05 R9): checked with no
        // expected type, so their names resolve and their own errors are found, while an untyped constant among them
        // takes no type that the construct might have given it.
        PYCO_SCRIPT_NOINLINE static void _unsupported_parts(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            syntax::node_kind_t kind = _kind(context, node);
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t first = kind == syntax::node_kind_t::struct_literal ? 1 : 0; // after its type
            if (kind == syntax::node_kind_t::inline_function)
            {
                return; // its block sees its own parameters
            }
            for (uint32_t index = first; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                switch (_kind(context, part))
                {
                case syntax::node_kind_t::map_entry:
                    _expression(checker, context, syntax::child(context.tree, part, 0), TYPE_NONE);
                    _expression(checker, context, syntax::child(context.tree, part, 1), TYPE_NONE);
                    break;
                case syntax::node_kind_t::field_value:
                case syntax::node_kind_t::undotted_field_value:
                case syntax::node_kind_t::unnamed_field_value:
                    _expression(checker, context, syntax::child(context.tree, part, 0), TYPE_NONE);
                    break;
                default:
                    // What `await`, `async` or `emit` starts is a call, whose results are what the construct takes.
                    _results_or_value(checker, context, part, TYPE_NONE);
                    break;
                }
            }
        }

        // `T{}` of a scalar type (06 "Default values", 05's F3): its default value, `0`, `0.0` or `false`, a constant
        // expression as a literal whose field values are all constant is, so E0205's fix `x := T{}` compiles in M3.
        // Any other `T{...}` is beyond M3's subset.
        static bool _scalar_default(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t *value)
        {
            uint32_t type_node = syntax::child(context.tree, node, 0);
            if (syntax::child_count(context.tree, node) != 1 || _kind(context, type_node) != syntax::node_kind_t::name)
            {
                return false;
            }
            symbol_t found = _lookup(checker, context, _name(context, type_node));
            symbol_t symbol = _meaning(checker, found);
            // A scalar type's, or an alias's or a distinct type's of one: its representation's zero (16, 005/02 R4).
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            bool named = kind == symbol_kind_t::built_in_type || ((kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type) && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));
            if (!named || !is_scalar(&checker->model->types, operand_representation(&checker->model->types, _row(checker, symbol).type)))
            {
                return false;
            }
            if (symbol._value != found._value)
            {
                _use(checker, found);
            }
            _record_symbol(context, type_node, symbol);
            _use(checker, symbol);
            type_t type = _row(checker, symbol).type;
            *value = {.type = type, .value = _typed_value(checker, representation(&checker->model->types, type), 0)};
            return true;
        }

        // E0606's machine fix: `.name` for the field the value is meant for, written before it.
        static void _name_the_field(_checker_t *checker, core::string_view_t field, source::location_t at, bool dotted)
        {
            core::string_builder_t *written = _scratch(checker);
            bool built = core::append(written, core::text(".")) && (dotted || (core::append(written, field) && core::append(written, core::text(" = "))));
            if (!built)
            {
                _refused(checker);
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("name the field"));
            diagnostics::edit(checker->diagnostics, {.start = at, .end = at}, core::view(written));
        }

        // One value of a struct literal (06 "Struct literals"): the field it names, E0604 when the struct has none,
        // E0605 when an earlier value named it, E0606 for one written without `.name =`; then its value, checked with
        // the field's type, E0316 for another. The field is recorded at the value's node, and its value, when constant,
        // is `*folded`; 0 when it names none.
        PYCO_SCRIPT_NOINLINE static symbol_t _field_value(_checker_t *checker, const _context_t &context, type_t type, uint32_t part, uint32_t position, core::array_t<bool> *given, value_t *folded)
        {
            symbol_t structure = _structure_of(checker, type);
            const symbol_row_t &row = _row(checker, structure);
            syntax::node_kind_t kind = _kind(context, part);
            const syntax::node_t &written = _node(context, part);
            symbol_t field = {0};
            if (kind == syntax::node_kind_t::unnamed_field_value)
            {
                // A value with no name: the field in its place, when the struct has one there.
                source::range_t range = _range(context, part);
                diagnostics::report(checker->diagnostics, code_t::e0606, range);
                field = position < row.field_count ? symbol_t{structure._value + 1 + position} : symbol_t{0};
                if (field._value != 0)
                {
                    _name_the_field(checker, core::text_of(checker->interner, _row(checker, field).name), range.start, false);
                }
            }
            else
            {
                uint32_t token = written.first_token + (kind == syntax::node_kind_t::field_value ? 1 : 0);
                core::name_t name = {core::at(&context.tree->tokens.tokens, token).payload};
                source::range_t named = _span(_token_range(context, written.first_token), _token_range(context, token));
                field = _field(checker, structure, name);
                if (kind == syntax::node_kind_t::undotted_field_value)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0606, _range(context, part));
                    _name_the_field(checker, {}, named.start, true);
                }
                else if (field._value == 0)
                {
                    _no_member(checker, context.file, type, core::text_of(checker->interner, name), _token_range(context, token));
                }
                else if (core::at(given, field._value - structure._value - 1))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0605, named, core::text_of(checker->interner, name));
                    field = {0};
                }
            }
            uint32_t value_node = syntax::child(context.tree, part, 0);
            type_t wanted = field._value != 0 ? _row(checker, field).type : TYPE_NONE;
            _operand_t value = _expression(checker, context, value_node, wanted);
            if (field._value == 0 || same(value.type, TYPE_ERROR) || same(wanted, TYPE_ERROR))
            {
                return {0};
            }
            _record_symbol(context, part, field);
            _use(checker, field);
            core::at(given, field._value - structure._value - 1) = true;
            _adapted_t adapted = _adapt(checker, context, value_node, _range(context, value_node), &value, wanted);
            if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(value.type, wanted)))
            {
                diagnostics::report(checker->diagnostics, _mismatch_code(checker, value.type, wanted, code_t::e0316), _range(context, value_node));
                return {0};
            }
            *folded = value.value;
            return adapted == _adapted_t::adapted ? field : symbol_t{0};
        }

        // `vec3 { .y = 1.0 }` and `vec3{}` (15, 005/08 R3): each value a component named by one letter of `xyzw` or of
        // `rgba`, of the component's type, the others zero; a name twice E0605, a swizzle's name or a component past
        // the count E1503, the two sets in one literal E1502 at the later name, any other name E0604, a value without
        // a name E0606. Constant when every value is. A `quat`'s names are `x y z w` alone (U3: `.r` E1503 with that
        // note), a matrix's its columns `c0` to `c3`, each a `vec` of its count; the others the identity's (15:
        // `quat { .x = 0.5 }` has `w` 1, `mat3 { .c0 = ... }` the identity's other columns; 005/08-2).
        PYCO_SCRIPT_NOINLINE static _operand_t _vector_literal(_checker_t *checker, const _context_t &context, uint32_t node, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t vector = representation(types, type);
            bool quaternion = is_quaternion(types, vector);
            bool matrix = is_matrix(types, vector);
            type_t component = TYPE_NONE;
            uint32_t components = math_components(types, vector, &component);
            components = matrix ? matrix_count(types, vector) : components;
            component = matrix ? matrix_column(types, vector) : component;
            uint32_t count = syntax::child_count(context.tree, node);
            value_t initial = _default_value(checker, vector);
            value_t members[4] = {};
            for (uint32_t index = 0; index < components && initial._value != 0; index++)
            {
                members[index] = member(checker->model, initial, index);
            }
            bool given[4] = {};
            uint32_t set = 2; // the first name's set, 0 for `xyzw` and 1 for `rgba`
            bool failed = false;
            bool constant = initial._value != 0;
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                syntax::node_kind_t kind = _kind(context, part);
                const syntax::node_t &written = _node(context, part);
                uint32_t value_node = syntax::child(context.tree, part, 0);
                _operand_t value = _expression(checker, context, value_node, component);
                if (kind != syntax::node_kind_t::field_value)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0606, _range(context, part));
                    failed = true;
                    continue;
                }
                source::range_t name = _token_range(context, written.first_token + 1);
                core::string_view_t text = _text(checker, name);
                uint32_t indices[4] = {};
                bool mixed = false;
                uint32_t letters = matrix ? 0 : vector_letters(text, indices, &mixed);
                if (matrix && text.length == 2 && text.data[0] == 'c' && component_index(text, &indices[0]))
                {
                    letters = 1; // a column, `c0` to `c3`
                }
                bool lettered = letters != 0 || mixed || (!matrix && text.length > 4);
                if (!lettered)
                {
                    _no_member(checker, context.file, type, text, name);
                    failed = true;
                    continue;
                }
                uint32_t this_set = matrix || text.data[0] == 'x' || text.data[0] == 'y' || text.data[0] == 'z' || text.data[0] == 'w' ? 0 : 1;
                if (letters != 1 || indices[0] >= components || (quaternion && this_set == 1))
                {
                    diagnostics::report(checker->diagnostics, code_t::e1503, name, text);
                    if (quaternion && this_set == 1 && letters == 1)
                    {
                        diagnostics::note(checker->diagnostics, core::text("a `quat`'s components are `x y z w`: a quaternion is no color"));
                    }
                    failed = true;
                    continue;
                }
                if (set != 2 && set != this_set)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1502, name);
                    failed = true;
                    continue;
                }
                set = this_set;
                if (given[indices[0]])
                {
                    diagnostics::report(checker->diagnostics, code_t::e0605, _span(_token_range(context, written.first_token), name), text);
                    failed = true;
                    continue;
                }
                given[indices[0]] = true;
                if (same(value.type, TYPE_ERROR))
                {
                    failed = true;
                    continue;
                }
                _adapted_t adapted = _adapt(checker, context, value_node, _range(context, value_node), &value, component);
                if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(value.type, component)))
                {
                    diagnostics::report(checker->diagnostics, _mismatch_code(checker, value.type, component, code_t::e0316), _range(context, value_node));
                    failed = true;
                    continue;
                }
                failed = failed || adapted == _adapted_t::failed;
                constant = constant && value.value._value != 0;
                members[indices[0]] = value.value;
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            return {.type = type, .value = constant ? _structure_value(checker, vector, {.data = members, .count = components}) : value_t{0}};
        }

        // `T{}` where its type's default is its value (06): the default, or E0615 where the type has none (plans/006-
        // abstraction 02 R10, AQ428); any other error is reported where it is.
        static _operand_t _default_of(_checker_t *checker, const _context_t &context, uint32_t node, type_t type)
        {
            // A type that mentions a parameter (14, plans/006-abstraction 03 R2, R7): its default asks `defaulted` of
            // each parameter R10's walk reaches (`[2]T{}`, `T{}`; never `[]T{}` or `?T{}`), E1404 where one lacks it,
            // and is a value of its type, which no fold reads.
            if (mentions_parameter(&checker->model->types, type))
            {
                if (_lacks_default(checker, type))
                {
                    _no_default(checker, type, _range(context, node), {});
                    return ERROR_OPERAND;
                }
                return {.type = type, .value = {0}};
            }
            if (!_default_needed(checker, type))
            {
                return ERROR_OPERAND; // read quietly, in this node's cycle (AQ494)
            }
            value_t value = _default_value(checker, type);
            if (value._value != 0)
            {
                return {.type = type, .value = value};
            }
            _no_default(checker, type, _range(context, node), {});
            return ERROR_OPERAND;
        }

        // `point { .x = 1 }` and `point{}` (06): each value its field's, every field it leaves out at its default, and
        // constant when every value is; a field left out whose type has no default is E0615 (R10). A literal of a
        // struct in error, or with a value in error, is the error.
        PYCO_SCRIPT_NOINLINE static _operand_t _struct_literal(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t type_node = syntax::child(context.tree, node, 0);
            type_t type = _resolve_type(checker, context, type_node);
            uint32_t count = syntax::child_count(context.tree, node);
            // A distinct struct's literal is written with its name and has its base's fields (16, 005/02 R4).
            type_t base = representation(&checker->model->types, type);
            if ((is_optional(&checker->model->types, base) || is_result(&checker->model->types, base)) && count == 1)
            {
                // `?T{}` is `none` (08), and a result's `T{}` its `.ok(T{})` (005/04 R2); with values it is a type with
                // no fields, below.
                return _default_of(checker, context, node, type);
            }
            if (is_enumeration(&checker->model->types, base) && count == 1)
            {
                // An enum's default is its first case (07), resolved already: a constant's `T{}` depends on it.
                return _default_of(checker, context, node, type);
            }
            if (is_parameter(&checker->model->types, base))
            {
                // `T{}`, a type parameter's default (03 R7); with values, none, since a parameter has no fields.
                if (count == 1)
                {
                    return _default_of(checker, context, node, type);
                }
                _no_constraint_allows(checker, _range(context, node), "a type parameter has no fields: its default is `T{}`, under `defaulted`");
                return ERROR_OPERAND;
            }
            if (is_math_type(&checker->model->types, base))
            {
                return _vector_literal(checker, context, node, type);
            }
            if (is_interface(&checker->model->types, base) && count == 1)
            {
                // `shape{}`: an interface has no default value (R10), E0615.
                _no_default(checker, type, _range(context, node), {});
                return ERROR_OPERAND;
            }
            if (!is_structure(&checker->model->types, base) && count == 1)
            {
                // `string{}`, which is `""` (06, AQ130); an array's or a fixed array's `T{}` named by an alias or a
                // distinct type, `row{}` as `[4]int{}` (09, AQ186); and a scalar type's default reached by a type
                // parameter's name, `T{}` in an instance at `int` (14, plans/006-abstraction 03 R3): what `int{}`
                // written by hand is.
                return _default_of(checker, context, node, type);
            }
            if (!is_structure(&checker->model->types, base))
            {
                // A scalar type's literal with values, `int { .x = 1 }`: a type with no fields, so a named value is
                // E0604 and a value without a name E0606, with no field to name.
                for (uint32_t index = 1; index < count && !same(type, TYPE_ERROR); index++)
                {
                    uint32_t part = syntax::child(context.tree, node, index);
                    const syntax::node_t &written = _node(context, part);
                    syntax::node_kind_t kind = _kind(context, part);
                    uint32_t token = written.first_token + (kind == syntax::node_kind_t::field_value ? 1 : 0);
                    if (kind == syntax::node_kind_t::unnamed_field_value)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0606, _range(context, part));
                    }
                    else
                    {
                        _no_member(checker, context.file, type, _text(checker, _token_range(context, token)), _token_range(context, token));
                    }
                    _expression(checker, context, syntax::child(context.tree, part, 0), TYPE_NONE);
                }
                return ERROR_OPERAND;
            }
            symbol_t structure = _structure_of(checker, base);
            uint32_t fields = _row(checker, structure).field_count;
            core::array_t<bool> given = {.allocator = checker->allocator};
            core::array_t<value_t> values = {.allocator = checker->allocator};
            bool failed = !core::resize(&given, fields) || !core::resize(&values, fields);
            if (failed)
            {
                _refused(checker);
            }
            for (uint32_t index = 1; index < count && !checker->refused; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                value_t folded = {0};
                symbol_t field = _field_value(checker, context, base, part, index - 1, &given, &folded);
                if (field._value == 0)
                {
                    failed = true;
                    continue;
                }
                core::at(&values, field._value - structure._value - 1) = folded;
            }
            // Every field left out takes its default, resolved by need, as a constant's expression depends on it (06,
            // AQ494): a body is checked inside the walk, which may not have reached it. One still being visited is in
            // this node's cycle and quiet, its E0210 at the cycle's end; one in error is quiet; one whose type has
            // none is E0615, a note for each such field (R10, AQ428). A field given needs no default.
            // A field whose type mentions a type parameter has no constant default in its generic's own code (03 R3),
            // only the default its instance's type has: it fails only where its parameter lacks `defaulted` (R7).
            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};
            bool open_defaults = false;
            for (uint32_t index = 0; index < fields && !checker->refused; index++)
            {
                symbol_t field = {structure._value + 1 + index};
                if (!core::at(&given, index) && !_field_needed(checker, field))
                {
                    failed = true;
                    continue;
                }
                const symbol_row_t &row = _row(checker, field);
                if (!core::at(&given, index))
                {
                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;
                    if (none && !core::push(&lacking, field))
                    {
                        _refused(checker);
                    }
                    bool open = none && mentions_parameter(&checker->model->types, row.type);
                    open_defaults = open_defaults || open;
                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || (row.value._value == 0 && !open);
                    core::at(&values, index) = row.value;
                }
            }
            if (lacking.count > 0 && _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count}))
            {
                failed = failed || open_defaults;
            }
            core::destroy(&lacking);
            // A refusal on either loop's way leaves fields unvisited, so the literal fails, and it is a constant only
            // when every field's value is one, counted after both (AQ446: a refusal left members of no value in a
            // constant, which `==` then folded).
            failed = failed || checker->refused;
            bool constant = !failed;
            for (uint32_t index = 0; index < fields && constant; index++)
            {
                constant = core::at(&values, index)._value != 0;
            }
            _operand_t result = failed ? ERROR_OPERAND : _operand_t{.type = type, .value = constant ? _structure_value(checker, base, {.data = values.data, .count = values.count}) : value_t{0}};
            core::destroy(&given);
            core::destroy(&values);
            return result;
        }

        // `[]T{}`, the empty array (09's default value): a constant, the program's (005/06 R1). With values in its
        // braces it is a type with no fields, as a scalar's literal is (E0604, E0606).
        PYCO_SCRIPT_NOINLINE static _operand_t _array_default(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            if (syntax::child_count(context.tree, node) > 1)
            {
                return _struct_literal(checker, context, node);
            }
            type_t type = _resolve_type(checker, context, syntax::child(context.tree, node, 0));
            if (same(type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            // `[]T{}` the empty array; `[N]T{}` N of its element's default, the repeated form (005/06 R35), or E0615
            // where its element has none (R10).
            return _default_of(checker, context, node, type);
        }

        // A literal's elements' type where the context gives none (09, R23): the first typed element's that every
        // untyped element before it can take (an integer constant any numeric type, a float constant a float type), so
        // `[1, x]` of an `int8` `x` is `[]int8`; else, with untyped constants alone, theirs as an operator's operands
        // take one (03), so `[1, 2.5]` and `[2.5, 1]` are `[]float`; else the first element's own, an untyped one's
        // default, so `[1, "two"]` is `[]int`, its E0903 at `"two"` (09). A map literal's keys take theirs so, and its
        // values theirs (005/07). An element that is a literal itself is untyped as its own elements are (AQ685), and
        // with untyped elements alone the type is theirs, which waits. TYPE_ERROR when every element is in error.
        static type_t _common_type(_checker_t *checker, core::view_t<const _operand_t> operands)
        {
            const type_table_t *types = &checker->model->types;
            type_t waiting = TYPE_NONE;
            for (uint32_t index = 0; index < operands.count; index++)
            {
                type_t type = operands.data[index].type;
                if (same(type, TYPE_ERROR))
                {
                    continue;
                }
                bool waits = mentions_untyped(types, type);
                type_t joined = same(waiting, TYPE_NONE) ? type : _joined_waiting(checker, waiting, type);
                if (!waits && (index == 0 || (same(waiting, TYPE_NONE) ? _takes_constants(checker, type, false) : same(joined, type))))
                {
                    return type;
                }
                if (!waits || same(joined, TYPE_ERROR))
                {
                    return _default_type(checker, operands.data[0].type); // the first's, and this one is not of it
                }
                waiting = joined;
            }
            return same(waiting, TYPE_NONE) ? TYPE_ERROR : waiting;
        }

        // An array literal (09, 005/06): `[a, b, c]` is a `[]T` of the expected array's element where the context
        // gives one, else of its first typed element's, else of its untyped elements' type as an operator's operands
        // take one, `float` beside a float constant and `int` otherwise (R23); each element takes it, one that can't is
        // E0903 at it. `[]` is E0912, its fix `[]T{}` where the context gives `T`.
        // A literal of constants is a constant, the program's (18, W5).
        // E1103 by one routine (plans/006-abstraction 01 R10): a span's or a function value's store, its label naming
        // the escape, `escape` ("stored in a variable", "returned", ...).
        bool _escapes(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t *operand, const char *escape)
        {
            if (!is_span(&checker->model->types, operand->type) && !is_signature(&checker->model->types, operand->type))
            {
                return false;
            }
            diagnostics::report(checker->diagnostics, code_t::e1103, _range(context, node));
            diagnostics::label(checker->diagnostics, _range(context, node), core::text(escape));
            *operand = ERROR_OPERAND;
            return true;
        }

        // The element's type of an array literal where `expected` is, TYPE_NONE where that is no array's.
        static type_t _expected_element(const type_table_t *types, type_t expected)
        {
            return is_array(types, expected) ? array_element(types, expected) : is_fixed(types, expected) ? fixed_element(types, expected) : TYPE_NONE;
        }

        // An array literal's value of checked elements, each given the type `element`; `expected` where that is a fixed
        // array of them, whose length the literal has exactly (09, 005/06 R2). Its length waits, and so its value,
        // where no array is expected (AQ691).
        static _operand_t _array_of(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<_operand_t> *operands, type_t element, type_t expected, bool failed)
        {
            const type_table_t *types = &checker->model->types;
            bool fixed = is_fixed(types, expected);
            bool waits = !fixed && !is_array(types, expected);
            core::array_t<value_t> values = {.allocator = checker->allocator};
            bool constant = !failed && !waits;
            for (uint32_t index = 0; index < operands->count && !same(element, TYPE_ERROR); index++)
            {
                _operand_t &operand = core::at(operands, index);
                if (same(operand.type, TYPE_ERROR))
                {
                    continue;
                }
                uint32_t child = syntax::child(context.tree, node, index);
                _adapted_t adapted = _adapt(checker, context, child, _range(context, child), &operand, element);
                if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, element)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0903, _range(context, child));
                    failed = true;
                }
                failed = failed || adapted == _adapted_t::failed;
                constant = constant && operand.value._value != 0;
                if (constant && !core::push(&values, operand.value))
                {
                    _refused(checker);
                    failed = true;
                }
            }
            if (fixed && !failed && operands->count != fixed_length(types, expected))
            {
                diagnostics::report(checker->diagnostics, code_t::e0902, _range(context, node));
                failed = true;
            }
            type_t array = failed || same(element, TYPE_ERROR) ? TYPE_ERROR : fixed ? expected : waits ? _literal_type(checker, element) : _array_type(checker, element);
            value_t value = !same(array, TYPE_ERROR) && constant ? _array_value(checker, array, {.data = values.data, .count = values.count}) : value_t{0};
            core::destroy(&values);
            return same(array, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = array, .value = value};
        }

        _operand_t _typed_array(_checker_t *checker, const _context_t &context, uint32_t node, type_t target)
        {
            core::array_t<_operand_t> operands = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node) && kept; index++)
            {
                kept = core::push(&operands, _recorded(context, syntax::child(context.tree, node, index)));
            }
            if (!kept)
            {
                _refused(checker);
            }
            _operand_t result = kept ? _array_of(checker, context, node, &operands, _expected_element(&checker->model->types, target), target, false) : ERROR_OPERAND;
            core::destroy(&operands);
            return result;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _array_literal(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            const type_table_t *types = &checker->model->types;
            source::range_t range = _range(context, node);
            uint32_t count = syntax::child_count(context.tree, node);
            expected = _unwrapped(types, expected); // an optional's or a result's value, which the place then wraps (AQ690)
            type_t element = _expected_element(types, expected);
            if (count == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0912, range);
                if (!same(element, TYPE_NONE) && _type_name_fits(checker, expected))
                {
                    core::string_builder_t *written = _scratch(checker);
                    if (!append_type_name(written, types, expected) || !core::append(written, core::text("{}")))
                    {
                        _refused(checker);
                    }
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("the empty array of its type"));
                    diagnostics::edit(checker->diagnostics, range, core::view(written));
                }
                return ERROR_OPERAND;
            }
            core::array_t<_operand_t> operands = {.allocator = checker->allocator};
            bool failed = false;
            type_t given = same(expected, TYPE_ERROR) ? TYPE_ERROR : element; // the place's type in error is no element's fault (AQ570)
            for (uint32_t index = 0; index < count; index++)
            {
                _operand_t operand = _expression(checker, context, syntax::child(context.tree, node, index), given, true);
                PYCO_SCRIPT_UNUSED(_escapes(checker, context, syntax::child(context.tree, node, index), &operand, "stored in an element"));
                failed = failed || same(operand.type, TYPE_ERROR);
                if (!core::push(&operands, operand))
                {
                    _refused(checker);
                    core::destroy(&operands);
                    return ERROR_OPERAND;
                }
            }
            if (same(element, TYPE_NONE))
            {
                element = _common_type(checker, {.data = operands.data, .count = operands.count});
                if (mentions_untyped(types, element) && !failed)
                {
                    core::destroy(&operands);
                    type_t literal = _literal_type(checker, element);
                    return same(literal, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = literal, .value = {0}}; // its elements wait too
                }
                element = _default_type(checker, element);
            }
            _operand_t result = _array_of(checker, context, node, &operands, element, expected, failed);
            core::destroy(&operands);
            return result;
        }

        // A string constant's hash, by its bits once a compile (AQ250): its bytes read the first time alone.
        static uint64_t _key_string_hash(_checker_t *checker, value_t value)
        {
            const model_t *model = checker->model;
            uint64_t bits = model->constants.data[value._value].bits;
            const uint64_t *found = core::find(&checker->key_string_hashes, bits);
            if (found != nullptr)
            {
                return *found;
            }
            uint64_t hash = core::hash(string_constant(model, value), 0);
            if (!core::insert(&checker->key_string_hashes, bits, hash))
            {
                _refused(checker);
            }
            return hash;
        }

        // A constant key's hash, for E0906's order alone (never a run's, R3): its scalars' bits and its strings' hashes
        // in one walk, by value through a struct's fields and an enum's tag and payload, so two keys
        // `_constant_key_order` finds equal hash alike. An explicit stack, whatever the key's depth (K3).
        static uint64_t _constant_key_hash(_checker_t *checker, value_t key)
        {
            const model_t *model = checker->model;
            core::array_t<value_t> pending = {.allocator = checker->allocator};
            uint64_t running = 0;
            bool kept = core::push(&pending, key);
            while (kept && pending.count > 0)
            {
                value_t value = pending.data[--pending.count];
                const constant_t &constant = model->constants.data[value._value];
                if (is_string(&model->types, constant.type))
                {
                    running = core::mix64(running ^ _key_string_hash(checker, value));
                    continue;
                }
                if (is_enumeration(&model->types, constant.type) && has_payloads(&model->types, constant.type))
                {
                    uint64_t tag = model->constants.data[member(model, value, 0)._value].bits;
                    running = core::mix64(running ^ tag);
                    uint32_t fields = _row(checker, {enumeration_symbol(&model->types, constant.type) + 1 + static_cast<uint32_t>(tag)}).field_count;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, member(model, value, 1 + index));
                    }
                    continue;
                }
                if (is_structure(&model->types, constant.type))
                {
                    uint32_t fields = _row(checker, _structure_of(checker, constant.type)).field_count;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, member(model, value, index));
                    }
                    continue;
                }
                running = core::mix64(running ^ constant.bits);
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&pending);
            return running;
        }

        // Two constant keys' order (AQ250), a total order whose 0 is equality (11) on the kinds a key may be (R3): part
        // by part on an explicit stack (K3), a scalar's bits as unsigned; a string's by its length, its kept hash
        // (AQ252), then its bytes, two of one run in the pool equal without reading them; an enum's tag, then its
        // case's fields; a struct's fields in order.
        static int32_t _constant_key_order(_checker_t *checker, value_t first, value_t second)
        {
            const model_t *model = checker->model;
            struct pair_t
            {
                value_t left;
                value_t right;
            };
            core::array_t<pair_t> pending = {.allocator = checker->allocator};
            bool kept = core::push(&pending, pair_t{.left = first, .right = second});
            int32_t order = 0;
            while (kept && order == 0 && pending.count > 0)
            {
                pair_t pair = pending.data[--pending.count];
                const constant_t &left = model->constants.data[pair.left._value];
                const constant_t &right = model->constants.data[pair.right._value];
                if (is_string(&model->types, left.type))
                {
                    if (left.bits == right.bits)
                    {
                        continue;
                    }
                    core::string_view_t one = string_constant(model, pair.left);
                    core::string_view_t other = string_constant(model, pair.right);
                    if (one.length != other.length)
                    {
                        order = one.length < other.length ? -1 : 1;
                        continue;
                    }
                    // Two of one length by their kept hashes first (AQ252), so keys naming two long constants of one
                    // length read no byte; their bytes only when the hashes are equal.
                    uint64_t hash = _key_string_hash(checker, pair.left);
                    uint64_t other_hash = _key_string_hash(checker, pair.right);
                    checker->keys_compared += hash == other_hash ? 2 * uint64_t{one.length} : 0; // charged by the sort's caller (R28)
                    int compared = hash != other_hash ? (hash < other_hash ? -1 : 1) : (one.length > 0 ? memcmp(one.data, other.data, one.length) : 0);
                    order = compared < 0 ? -1 : compared > 0 ? 1 : 0;
                    continue;
                }
                if (is_enumeration(&model->types, left.type) && has_payloads(&model->types, left.type))
                {
                    uint64_t tag = model->constants.data[member(model, pair.left, 0)._value].bits;
                    uint64_t other_tag = model->constants.data[member(model, pair.right, 0)._value].bits;
                    order = tag < other_tag ? -1 : tag > other_tag ? 1 : 0;
                    uint32_t fields = order == 0 ? _row(checker, {enumeration_symbol(&model->types, left.type) + 1 + static_cast<uint32_t>(tag)}).field_count : 0;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, pair.left, 1 + index), .right = member(model, pair.right, 1 + index)});
                    }
                    continue;
                }
                if (is_structure(&model->types, left.type))
                {
                    uint32_t fields = _row(checker, _structure_of(checker, left.type)).field_count;
                    for (uint32_t index = fields; index-- > 0 && kept;)
                    {
                        kept = core::push(&pending, pair_t{.left = member(model, pair.left, index), .right = member(model, pair.right, index)});
                    }
                    continue;
                }
                order = left.bits < right.bits ? -1 : left.bits > right.bits ? 1 : 0;
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&pending);
            return order;
        }

        // A map literal's constant key: its hash, its value and its entry's place in the literal.
        struct _keyed_t
        {
            uint64_t hash;
            value_t value;
            uint32_t entry;
        };

        static bool _keyed_before(const _keyed_t &first, const _keyed_t &second, void *user_data)
        {
            if (first.hash != second.hash)
            {
                return first.hash < second.hash;
            }
            return _constant_key_order(static_cast<_checker_t *>(user_data), first.value, second.value) < 0;
        }

        // E0906 at each constant key equal to an earlier one in the literal (09), at the later (AQ250): the keys sorted
        // stably by their hashes and then their own order, so equal keys are neighbours in a run in their order, and
        // each held against the one before it. A literal of n keys costs n log n comparisons, whatever the keys hash
        // to, each string's bytes hashed once a compile and compared only against a string of its length.
        static void _check_written_twice(_checker_t *checker, const _context_t &context, uint32_t node, core::view_t<const _operand_t> keys)
        {
            core::array_t<_keyed_t> keyed = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < keys.count && kept; index++)
            {
                if (keys.data[index].value._value != 0)
                {
                    kept = core::push(&keyed, _keyed_t{.hash = _constant_key_hash(checker, keys.data[index].value), .value = keys.data[index].value, .entry = index});
                }
            }
            kept = kept && core::stable_sort<_keyed_t>({.data = keyed.data, .count = keyed.count}, _keyed_before, checker, checker->allocator);
            core::array_t<bool> twice = {.allocator = checker->allocator};
            kept = kept && core::resize(&twice, keys.count);
            for (uint32_t at = 1; at < keyed.count && kept; at++)
            {
                const _keyed_t &earlier = keyed.data[at - 1];
                const _keyed_t &later = keyed.data[at];
                twice.data[later.entry] = earlier.hash == later.hash && _constant_key_order(checker, earlier.value, later.value) == 0;
            }
            // The bytes the sort and the neighbours' test compared, charged after them (R28's after kind: a literal's
            // string keys are its constants, each under 18's memory, and the sort reads at most 2 x ceil(log2 n) x
            // their bytes); past the limit E9903 at the literal, and no E0906 then.
            uint64_t compared = checker->keys_compared;
            checker->keys_compared = 0;
            bool within = !kept || _fold_compared(checker, compared, _range(context, node));
            for (uint32_t index = 0; index < keys.count && kept && within; index++)
            {
                if (twice.data[index])
                {
                    uint32_t key = syntax::child(context.tree, syntax::child(context.tree, node, index), 0);
                    diagnostics::report(checker->diagnostics, code_t::e0906, _range(context, key));
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&keyed);
            core::destroy(&twice);
        }

        // A map literal's value of its checked keys and values, each given its type.
        static _operand_t _map_of(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<_operand_t> *keys, core::array_t<_operand_t> *values, type_t key, type_t value, bool failed);

        // A map literal (09, 005/07): `["ana": 3, "bo": 5]` is a `[K: V]` of the expected map's key and value types
        // where the context gives them, else its keys' type and its values' as an array literal's elements take theirs
        // (`_common_type`); each key and value takes its type, one that can't is E0903 at it. A key type that is not
        // hashable is E0904 at the first key (R3); a constant key written twice E0906 at the later (R10: equal keys
        // that are not constants keep the later value in the earlier's place, no error). A literal of constants is a
        // constant, the program's (18, W5): its entries in their order, a key and its value each.
        PYCO_SCRIPT_NOINLINE static _operand_t _map_literal(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t count = syntax::child_count(context.tree, node);
            expected = _unwrapped(types, expected); // as an array literal's (AQ690)
            bool typed = is_map(types, expected);
            type_t key = typed ? map_key(types, expected) : TYPE_NONE;
            type_t value = typed ? map_value(types, expected) : TYPE_NONE;
            core::array_t<_operand_t> keys = {.allocator = checker->allocator};
            core::array_t<_operand_t> values = {.allocator = checker->allocator};
            bool failed = false;
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                uint32_t entry = syntax::child(context.tree, node, index);
                // In a place whose type is in error, neither is blamed for having no type of its own (AQ570).
                _operand_t written_key = _expression(checker, context, syntax::child(context.tree, entry, 0), same(expected, TYPE_ERROR) ? TYPE_ERROR : key, true);
                _operand_t written_value = _expression(checker, context, syntax::child(context.tree, entry, 1), same(expected, TYPE_ERROR) ? TYPE_ERROR : value, true);
                PYCO_SCRIPT_UNUSED(_escapes(checker, context, syntax::child(context.tree, entry, 0), &written_key, "stored in an element"));
                PYCO_SCRIPT_UNUSED(_escapes(checker, context, syntax::child(context.tree, entry, 1), &written_value, "stored in an element"));
                failed = failed || same(written_key.type, TYPE_ERROR) || same(written_value.type, TYPE_ERROR);
                kept = core::push(&keys, written_key) && core::push(&values, written_value);
            }
            if (!kept || count == 0)
            {
                // No entry: the parser gives none to a map literal, but a refusal ends it alike.
                if (!kept)
                {
                    _refused(checker);
                }
                core::destroy(&keys);
                core::destroy(&values);
                return ERROR_OPERAND;
            }
            if (same(key, TYPE_NONE))
            {
                key = _common_type(checker, {.data = keys.data, .count = keys.count});
            }
            if (same(value, TYPE_NONE))
            {
                value = _common_type(checker, {.data = values.data, .count = values.count});
            }
            if ((mentions_untyped(types, key) || mentions_untyped(types, value)) && !same(key, TYPE_ERROR) && !same(value, TYPE_ERROR) && !failed)
            {
                core::destroy(&keys);
                core::destroy(&values);
                type_t map = TYPE_ERROR;
                if (!intern_map(&checker->model->types, key, value, &map))
                {
                    _refused(checker);
                    return ERROR_OPERAND;
                }
                return {.type = map, .value = {0}}; // it waits
            }
            _operand_t result = _map_of(checker, context, node, &keys, &values, _default_type(checker, key), _default_type(checker, value), failed);
            core::destroy(&keys);
            core::destroy(&values);
            return result;
        }

        _operand_t _typed_map(_checker_t *checker, const _context_t &context, uint32_t node, type_t target)
        {
            const type_table_t *types = &checker->model->types;
            core::array_t<_operand_t> keys = {.allocator = checker->allocator};
            core::array_t<_operand_t> values = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node) && kept; index++)
            {
                uint32_t entry = syntax::child(context.tree, node, index);
                kept = core::push(&keys, _recorded(context, syntax::child(context.tree, entry, 0))) && core::push(&values, _recorded(context, syntax::child(context.tree, entry, 1)));
            }
            if (!kept)
            {
                _refused(checker);
            }
            _operand_t result = kept ? _map_of(checker, context, node, &keys, &values, map_key(types, target), map_value(types, target), false) : ERROR_OPERAND;
            core::destroy(&keys);
            core::destroy(&values);
            return result;
        }

        static _operand_t _map_of(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<_operand_t> *keys, core::array_t<_operand_t> *values, type_t key, type_t value, bool failed)
        {
            bool constant = !failed;
            core::array_t<value_t> entries = {.allocator = checker->allocator};
            for (uint32_t index = 0; index < keys->count && !same(key, TYPE_ERROR) && !same(value, TYPE_ERROR); index++)
            {
                uint32_t entry = syntax::child(context.tree, node, index);
                for (uint32_t side = 0; side < 2; side++)
                {
                    _operand_t &operand = side == 0 ? keys->data[index] : values->data[index];
                    if (same(operand.type, TYPE_ERROR))
                    {
                        continue;
                    }
                    uint32_t child = syntax::child(context.tree, entry, side);
                    type_t wanted = side == 0 ? key : value;
                    _adapted_t adapted = _adapt(checker, context, child, _range(context, child), &operand, wanted);
                    if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, wanted)))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0903, _range(context, child));
                        failed = true;
                    }
                    failed = failed || adapted == _adapted_t::failed;
                    constant = constant && operand.value._value != 0;
                    if (constant && !core::push(&entries, operand.value))
                    {
                        _refused(checker);
                        failed = true;
                    }
                }
            }
            type_t map = TYPE_ERROR;
            if (!same(key, TYPE_ERROR) && !same(value, TYPE_ERROR))
            {
                if (!intern_map(&checker->model->types, key, value, &map))
                {
                    _refused(checker);
                    map = TYPE_ERROR;
                }
            }
            if (!same(map, TYPE_ERROR))
            {
                uint32_t first_key = syntax::child(context.tree, syntax::child(context.tree, node, 0), 0);
                if (_key_is_hashable(checker, key, _range(context, first_key)))
                {
                    _check_written_twice(checker, context, node, {.data = keys->data, .count = keys->count});
                }
            }
            value_t made = !failed && !same(map, TYPE_ERROR) && constant ? _map_value(checker, map, {.data = entries.data, .count = entries.count}) : value_t{0};
            core::destroy(&entries);
            return failed || same(map, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = map, .value = made};
        }

        // Every form that does not recurse: the leaves, `_`, and the constructs beyond M3's subset, each ended
        // `unsupported` with its feature (R5) and its parts checked.
        PYCO_SCRIPT_NOINLINE static _operand_t _other_expression(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            source::range_t range = _range(context, node);
            switch (_kind(context, node))
            {
            case syntax::node_kind_t::integer:
            case syntax::node_kind_t::character:
            case syntax::node_kind_t::floating:
            case syntax::node_kind_t::boolean:
                return _literal(checker, context, node);
            case syntax::node_kind_t::name:
                return _name_expression(checker, context, node);
            case syntax::node_kind_t::blank:
                diagnostics::report(checker->diagnostics, code_t::e0404, range);
                break;
            case syntax::node_kind_t::string:
            {
                // Its decoded bytes, valid UTF-8 by the lexer (01), a constant of the program's (005/05 R1).
                const syntax::token_t &token = core::at(&context.tree->tokens.tokens, _node(context, node).first_token);
                value_t value = _string_value(checker, core::at(&context.tree->tokens.strings, token.payload));
                return value._value != 0 ? _operand_t{.type = TYPE_STRING, .value = value} : ERROR_OPERAND;
            }
            case syntax::node_kind_t::interpolated_string:
                return _interpolated_string(checker, context, node);
            case syntax::node_kind_t::struct_literal:
            {
                // `T { ... }` goes by its type (06): a scalar's default value, a struct's or an optional's literal,
                // and an array's or a map's theirs.
                _operand_t value = ERROR_OPERAND;
                if (_scalar_default(checker, context, node, &value))
                {
                    return value;
                }
                syntax::node_kind_t type = _kind(context, syntax::child(context.tree, node, 0));
                if (type == syntax::node_kind_t::array_type || type == syntax::node_kind_t::fixed_array_type)
                {
                    return _array_default(checker, context, node);
                }
                if (type == syntax::node_kind_t::map_type)
                {
                    return _array_default(checker, context, node); // `[K: V]{}` the empty map (09), its type unsupported below the checker
                }
                return _struct_literal(checker, context, node);
            }

            case syntax::node_kind_t::await:
            case syntax::node_kind_t::start:
                _unsupported(checker, feature_t::coroutines, context.file, range);
                break;
            case syntax::node_kind_t::receiver:
                return _this(checker, context, node);
            case syntax::node_kind_t::emit:
                _emit(checker, context, node, false);
                return ERROR_OPERAND;
            case syntax::node_kind_t::optional_type:
            case syntax::node_kind_t::array_type:
            case syntax::node_kind_t::fixed_array_type:
                // `?int` where a value goes, `?int(5)` among them: a type there is E0607, whose fix writes its default
                // value `?int{}` (06, 08); a type in error is reported already (005/04-1: the spec's checker fuzz met
                // `?int(5)` quiet, then the builder's unresolved suffix). `items := []int` likewise, its fix `[]int{}`,
                // the empty array (06, 09; 005/06-1), and `[4]int` its `[4]int{}` (06-2).
                if (!same(_resolve_type(checker, context, node), TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0607, range);
                    _default_value_fix(checker, context, node);
                }
                return ERROR_OPERAND;
            case syntax::node_kind_t::function_type:
                // `step := function(int) int`: a function type where a value goes is E0607, with no fix, since a
                // function type has no value to write (plans/006-abstraction 01 Q12). Its parts are resolved as a
                // parameter's, so R19's E1103 does not stand beside it; an async one is E2311 alone.
                checker->span_parameter = true;
                if (!same(_resolve_type(checker, context, node), TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0607, range);
                }
                return ERROR_OPERAND;
            case syntax::node_kind_t::map_type:
            case syntax::node_kind_t::result_type:
                // Types where a value goes (AQ538), E0607 as an array's. A map's is one only before a header's `{`:
                // with none after it `[string: int]` is a map literal, its parts reported (grammar.md). A result's has
                // no fix, since no expression writes its default. A type in error is reported already.
                if (!same(_resolve_type(checker, context, node), TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0607, range);
                    if (_kind(context, node) == syntax::node_kind_t::map_type)
                    {
                        _default_value_fix(checker, context, node);
                    }
                }
                return ERROR_OPERAND;
            case syntax::node_kind_t::task_type:
                // `async[int]` marks its feature wherever it stands, so the compilation ends unsupported by it.
                _resolve_type(checker, context, node);
                return ERROR_OPERAND;
            default:
                // An error node, quiet (K4); nothing else stands where a value goes, since the parser builds statements
                // only in their places.
                return ERROR_OPERAND;
            }
            _unsupported_parts(checker, context, node);
            return ERROR_OPERAND;
        }

        // `none` (08): the empty optional of the optional type the context expects; E0801 where nothing gives one, its
        // fix writing an optional's empty value in its place.
        PYCO_SCRIPT_NOINLINE static _operand_t _none(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            if (is_optional(&checker->model->types, expected) && mentions_parameter(&checker->model->types, expected))
            {
                return {.type = expected, .value = {0}}; // a `?T`'s: no value of a parameter's type is constant (03 R3)
            }
            if (is_optional(&checker->model->types, expected))
            {
                value_t value = _none_value(checker, expected);
                return value._value != 0 ? _operand_t{.type = expected, .value = value} : ERROR_OPERAND;
            }
            if (!same(expected, TYPE_ERROR))
            {
                diagnostics::report(checker->diagnostics, code_t::e0801, _range(context, node));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("write the optional's type"));
                diagnostics::edit(checker->diagnostics, _range(context, node), core::text("?int{}"));
            }
            return ERROR_OPERAND;
        }

        // `a ?? b ?? 0` (08), which groups to the right: each link's left an optional or a result, E0804 at its `??`
        // otherwise and E0811 for a success of several values, whose value's type every link's must be and the rest
        // must give (E0316); the last operand takes it, and an optional there is E0802. Checked left to right as one
        // list, never along it by recursion (K3, 005/04 U6); constant when the operands it reads are, the first
        // present one's value or the last operand's.
        PYCO_SCRIPT_NOINLINE static _operand_t _fallback(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t count = syntax::child_count(context.tree, node);
            type_t type = TYPE_NONE;
            bool failed = false;
            bool deciding = true; // folding: every left so far a constant `none`
            value_t chosen = {0};
            for (uint32_t index = 0; index + 1 < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                _operand_t left = _expression(checker, context, part, TYPE_NONE);
                if (same(left.type, TYPE_ERROR))
                {
                    failed = true;
                    deciding = false;
                    continue;
                }
                value_t held = {0};
                type_t value = _held_value(checker, left.type, left.value, &held);
                bool several = !same(value, TYPE_NONE) && kind_of(types, value) == type_kind_t::results;
                if (same(value, TYPE_NONE) || several)
                {
                    diagnostics::report(checker->diagnostics, several ? code_t::e0811 : code_t::e0804, _token_range(context, syntax::operator_token(context.tree, node, index + 1)));
                    if (several)
                    {
                        diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("take the values with the `else` guard"));
                    }
                    failed = true;
                    deciding = false;
                    continue;
                }
                if (same(type, TYPE_NONE))
                {
                    type = value;
                }
                else if (!same(value, type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0316, _span(_range(context, part), _range(context, syntax::child(context.tree, node, count - 1))));
                    failed = true;
                }
                if (deciding && left.value._value != 0)
                {
                    if (held._value != 0)
                    {
                        chosen = held;
                        deciding = false;
                    }
                }
                else
                {
                    deciding = false;
                }
            }
            uint32_t last = syntax::child(context.tree, node, count - 1);
            _operand_t fallback = _expression(checker, context, last, same(type, TYPE_NONE) ? TYPE_NONE : type);
            if (failed || same(type, TYPE_NONE) || same(fallback.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            _adapted_t adapted = _adapt(checker, context, last, _range(context, last), &fallback, type);
            if (adapted == _adapted_t::failed)
            {
                return ERROR_OPERAND;
            }
            if (adapted == _adapted_t::mismatch || !same(fallback.type, type))
            {
                bool optional = is_optional(types, fallback.type) && same(optional_value(types, fallback.type), type);
                diagnostics::report(checker->diagnostics, optional ? code_t::e0802 : code_t::e0316, _range(context, last));
                return ERROR_OPERAND;
            }
            return {.type = type, .value = deciding ? fallback.value : chosen};
        }

        // `try maybe` (08): an optional's value, or `none` returned from the enclosing function, whose result must then
        // be an optional; a result's success, one value or several (005/04 R3), or its failure returned, the enclosing
        // result's error the same type. E0808 at the `try` for an enclosing function that can't return what it would,
        // E0804 for an operand that is neither, and E0416 in a deferred block, which is already leaving.
        PYCO_SCRIPT_NOINLINE static _operand_t _try(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            const type_table_t *types = &checker->model->types;
            source::range_t range = _range(context, node);
            source::range_t keyword = _token_range(context, _node(context, node).first_token);
            _operand_t operand = _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE);
            if (context.body && context.body->defers > 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0416, range, _text(checker, keyword));
                return ERROR_OPERAND;
            }
            if (same(operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            value_t held = {0};
            type_t value = _held_value(checker, operand.type, {0}, &held);
            if (same(value, TYPE_NONE))
            {
                diagnostics::report(checker->diagnostics, code_t::e0804, keyword);
                return ERROR_OPERAND;
            }
            type_t signature = context.body ? _row(checker, context.body->function).type : TYPE_NONE;
            if (same(signature, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            type_t returned = same(signature, TYPE_NONE) ? TYPE_NONE : result_type(types, signature);
            bool returns = false;
            if (is_optional(types, operand.type))
            {
                returns = !same(returned, TYPE_NONE) && is_optional(types, returned);
            }
            else
            {
                returns = !same(returned, TYPE_NONE) && is_result(types, returned) && same(result_error(types, returned), result_error(types, operand.type));
            }
            if (!returns)
            {
                diagnostics::report(checker->diagnostics, code_t::e0808, range);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("convert the error with a `match`"));
                return ERROR_OPERAND;
            }
            return {.type = value, .value = {0}};
        }

        // A call's several results or none where one value goes (E0514).
        PYCO_SCRIPT_NOINLINE static _operand_t _one_value(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand)
        {
            if (!_is_results(checker, operand.type))
            {
                return operand;
            }
            diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, node));
            return ERROR_OPERAND;
        }

        type_t _held_value(const _checker_t *checker, type_t type, value_t constant, value_t *value)
        {
            const type_table_t *types = &checker->model->types;
            *value = {0};
            if (is_optional(types, type))
            {
                if (constant._value != 0 && semantic::constant(checker->model, member(checker->model, constant, 1)).bits != 0)
                {
                    *value = member(checker->model, constant, 0);
                }
                return optional_value(types, type);
            }
            if (is_result(types, type))
            {
                // A result's constant is `ok`'s, its tag then its one value, as the wrapping makes it.
                if (constant._value != 0 && semantic::constant(checker->model, member(checker->model, constant, 0)).bits == RESULT_OK)
                {
                    *value = member(checker->model, constant, 1);
                }
                return result_success(types, type);
            }
            return TYPE_NONE;
        }

        bool _is_results(const _checker_t *checker, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(&checker->model->types, type) == type_kind_t::results;
        }

        _operand_t _results_or_value(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, bool waits)
        {
            // A call, or a `try` of a result's several success values (005/04 R3).
            syntax::node_kind_t kind = _kind(context, node);
            if (kind != syntax::node_kind_t::postfix && kind != syntax::node_kind_t::try_expression)
            {
                return _expression(checker, context, node, expected, waits);
            }
            _operand_t result = kind == syntax::node_kind_t::postfix ? _postfix(checker, context, node, expected) : _try(checker, context, node);
            _record(context, node, result.type, result.value);
            return result;
        }

        // ---- the forms' table (AQ427) ----------------------------------------------------------------------------
        //
        // Every level of an expression passes through `_expression`, so its frame is on the nesting limit's stack once
        // a level. Without optimization each call site keeps its own arguments' and result's slots, so a switch with a
        // call per form grew that frame with every form added (384 bytes on debug at 006-02-1, with one local). The
        // forms are reached through a table of one signature instead: one call site, whatever their number. A form
        // whose own function takes other arguments has an adapter here, which stands on the stack only for its own
        // form.

        using _form_t = _operand_t (*)(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);

        // A span in parentheses, whole as in part (11, AQ632): what they hold is a value, and a span is none outside a
        // parameter, so it is the escaping error at them (E1103), whose fix drops them.
        PYCO_SCRIPT_NOINLINE static _operand_t _span_in_parentheses(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            source::range_t range = _range(context, node);
            source::range_t inner = _range(context, syntax::child(context.tree, node, 0));
            diagnostics::report(checker->diagnostics, code_t::e1103, range);
            diagnostics::label(checker->diagnostics, range, core::text("in parentheses it would be a value"));
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove the parentheses"));
            diagnostics::edit(checker->diagnostics, {.start = range.start, .end = inner.start}, core::text(""));
            diagnostics::edit(checker->diagnostics, {.start = inner.end, .end = range.end}, core::text(""));
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _parenthesized_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            _operand_t value = _expression(checker, context, syntax::child(context.tree, node, 0), expected, true);
            if (is_span(&checker->model->types, value.type))
            {
                return _span_in_parentheses(checker, context, node);
            }
            return value;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _comparison_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t)
        {
            return _comparison(checker, context, node);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _postfix_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            return _one_value(checker, context, node, _postfix(checker, context, node, expected));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _implicit_case_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            _implicit_case(checker, context, node, expected);
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _is_test_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t)
        {
            return _is_test(checker, context, node);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _fallback_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t)
        {
            return _fallback(checker, context, node);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _try_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t)
        {
            return _one_value(checker, context, node, _try(checker, context, node));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _inline_function_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            // An argument of a call in error already has no place to be judged against (AQ570): its body's errors
            // alone.
            return _inline_function(checker, context, node, is_signature(&checker->model->types, expected) || same(expected, TYPE_ERROR));
        }

        // A built-in's name takes its form from a function type expected there (R18).
        PYCO_SCRIPT_NOINLINE static _operand_t _name_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            return _name_expression(checker, context, node, expected);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _other_form(_checker_t *checker, const _context_t &context, uint32_t node, type_t)
        {
            return _other_expression(checker, context, node);
        }

        struct _forms_t
        {
            _form_t forms[syntax::NODE_KIND_COUNT];
        };

        static constexpr _forms_t _expression_forms()
        {
            _forms_t table = {};
            for (uint32_t kind = 0; kind < syntax::NODE_KIND_COUNT; kind++)
            {
                table.forms[kind] = _other_form;
            }
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::parenthesized)] = _parenthesized_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::array_literal)] = _array_literal;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::map_literal)] = _map_literal;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::unary)] = _unary;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::sum)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::product)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::bit_and)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::bit_or)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::bit_xor)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::logic_and)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::logic_or)] = _chain;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::shift)] = _shift;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::comparison)] = _comparison_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::ternary)] = _ternary;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::postfix)] = _postfix_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::implicit_case)] = _implicit_case_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::match)] = _match_expression;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::is_test)] = _is_test_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::none)] = _none;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::fallback)] = _fallback_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::try_expression)] = _try_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::inline_function)] = _inline_function_form;
            table.forms[static_cast<uint32_t>(syntax::node_kind_t::name)] = _name_form;
            return table;
        }

        static constexpr _forms_t _EXPRESSION_FORMS = _expression_forms();

        // The dispatch, which every level of an expression passes through: one call, through the forms' table, and
        // nothing else in its frame (K3, AQ427).
        _operand_t _expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, bool waits)
        {
            if (_ended(checker))
            {
                _record(context, node, TYPE_ERROR, value_t{0});
                return ERROR_OPERAND;
            }
            uint64_t place = uint64_t{context.file} << 32 | node;
            if (checker->binding._value != 0 && context.side == checker->instance_table)
            {
                // In an instance's check, what its generic's own check folded is the generic's (006/04 R22), computed
                // and charged there once: its value is taken, neither folded nor charged again, and the builder reads
                // a folded node alone. It is taken as the generic's check got it, an untyped constant untyped (AQ682),
                // so each rule that asks for one meets here what it met there, and types it again to the same type. A
                // value whose type mentions a parameter is no generic's, so it is folded here.
                const _operand_t *folded = core::find(&checker->generic_constants, place);
                if (folded != nullptr && !mentions_parameter(&checker->model->types, folded->type))
                {
                    _operand_t constant = *folded;
                    _record(context, node, constant.type, constant.value);
                    return constant;
                }
            }
            _at_t at = checker->at; // where a need met inside stands (006/04 R15)
            checker->at = {.file = context.file, .node = node, .level = _node(context, node).level};
            uint32_t asked = checker->runs_asked;
            _operand_t result = _EXPRESSION_FORMS.forms[static_cast<uint32_t>(_kind(context, node))](checker, context, node, expected);
            checker->at = at;
            if (checker->runs_asked != asked)
            {
                // A call stands in it, so its value is its run's, whatever its parts fold to: `KH.i ?? n()` is `KH.i`'s
                // where there is one, and a ternary over it took its type by that (18, AQ613).
                result.value = {0};
            }
            _record(context, node, result.type, result.value);
            PYCO_SCRIPT_ASSERT(result.value._value == 0 || !_literal_waits(&checker->model->types, result.type), "a literal that waits has no value yet");
            if (!waits && _literal_waits(&checker->model->types, result.type))
            {
                result = _defaulted(checker, context, node, result);
            }
            if (result.value._value != 0 && context.generic._value != 0 && checker->binding._value == 0 && !core::insert(&checker->generic_constants, place, result))
            {
                _refused(checker);
            }
            return result;
        }
    } // namespace semantic
} // namespace pyco_script
