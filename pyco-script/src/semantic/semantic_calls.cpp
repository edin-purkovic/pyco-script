// semantic/semantic_calls.cpp - the postfix forms (checker.h, plans/003 04 R3, 05 R3): calls of script functions with
// D15's checks, conversions `T(x)`, limits `T.MAXIMUM`, the universe's scalar functions, `assert`, and its deliberate
// conversions `saturating_convert[T](x)`. A suffix goes by what it resolves to (Q5), and its resolution is recorded at
// its node for the IR builder (V2). A call of a script function in a constant expression is V15's compile-time call,
// which M3's evaluator does not run: it ends `unsupported`. Fields, indexing, methods and type arguments of generics
// are M4's.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // The text of a range followed by more, for a fix's replacement.
        static core::string_view_t _joined(_checker_t *checker, core::string_view_t first, core::string_view_t second)
        {
            core::string_builder_t *built = _scratch(checker);
            if (!core::append(built, first) || !core::append(built, second))
            {
                _refused(checker);
            }
            return core::view(built);
        }

        // An argument of a built-in, whose parameters are all by value: a `&mutable` marker is E0509 and a bare `&` is
        // E0522, each with the fix that removes it (05), and the value is checked as written.
        PYCO_SCRIPT_NOINLINE static void _marked_argument(_checker_t *checker, const _context_t &context, uint32_t node, syntax::node_kind_t kind, uint32_t inner)
        {
            uint32_t marker = _node(context, node).first_token;
            source::range_t written = kind == syntax::node_kind_t::mutable_argument ? _span(_token_range(context, marker), _token_range(context, marker + 1)) : _token_range(context, marker);
            diagnostics::report(checker->diagnostics, kind == syntax::node_kind_t::mutable_argument ? code_t::e0509 : code_t::e0522, written);
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove it: the parameter takes a value"));
            diagnostics::edit(checker->diagnostics, {.start = written.start, .end = _range(context, inner).start}, {});
        }

        // Each frame that stays live across a recursion keeps little, and what follows the recursion is a function of
        // its own (K3, as the expression checker's are).
        static _operand_t _argument(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, bool waits = false)
        {
            syntax::node_kind_t kind = _kind(context, node);
            if (kind == syntax::node_kind_t::named_argument)
            {
                return ERROR_OPERAND; // E0517, the parser's
            }
            if (kind != syntax::node_kind_t::mutable_argument && kind != syntax::node_kind_t::reference_argument)
            {
                return _expression(checker, context, node, expected, waits);
            }
            uint32_t inner = syntax::child(context.tree, node, 0);
            _marked_argument(checker, context, node, kind, inner);
            return _expression(checker, context, inner, expected, waits);
        }

        // ---- conversions --------------------------------------------------------------------------------------------

        // A distinct type's conversion (16, 005/02 R4): to and from its base alone, at no cost, its value its
        // representation's. An untyped constant has taken the base's type before this (R30, `_conversion`), so one that
        // reaches here is of a kind the base takes none of. Any other pairing is E0310, its note writing the
        // conversion through the base.
        // The type a distinct type is defined over at the end of its chain of distinct types (16).
        static type_t _distinct_root(const type_table_t *types, type_t type)
        {
            while (is_distinct(types, type))
            {
                type = distinct_base(types, type);
            }
            return type;
        }

        // Whether a distinct type's root is a record below the checker, which no scalar conversion makes: an optional,
        // a result, a string, an array, a map (AQ612), a struct, an enum with payloads or an interface (AQ163: an
        // untyped constant converted to a distinct `?float` was folded as a scalar of no width; 006/02 R9:
        // `handle(item)`'s type is recorded at its arguments as a struct's is).
        static bool _record_rooted(const type_table_t *types, type_t type)
        {
            type_t root = _distinct_root(types, type);
            return is_optional(types, root) || is_result(types, root) || is_string(types, root) || is_array(types, root) || is_fixed(types, root) || is_map(types, root) || is_structure(types, root) ||
                   (is_enumeration(types, root) && has_payloads(types, root)) || is_interface(types, root);
        }

        bool _constant_to_distinct(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _operand_t *operand)
        {
            const type_table_t *types = &checker->model->types;
            if (!is_distinct(types, target) || !mentions_untyped(types, operand->type))
            {
                return true;
            }
            bool literal = _literal_waits(types, operand->type); // typed from here on, by its default where not the root's
            type_t root = _distinct_root(types, target);
            _operand_t constant = *operand;
            _adapted_t adapted = _adapt(checker, context, node, _range(context, node), operand, root);
            if (adapted == _adapted_t::failed)
            {
                return false;
            }
            bool taken = adapted == _adapted_t::adapted && same(operand->type, root);
            *operand = taken ? _operand_t{.type = distinct_base(types, target), .value = operand->value} : literal ? *operand : constant;
            return true;
        }

        static _operand_t _convert_distinct(_checker_t *checker, type_t target, _operand_t operand, source::range_t call)
        {
            const type_table_t *types = &checker->model->types;
            if (same(operand.type, target))
            {
                return operand;
            }
            bool to_distinct = is_distinct(types, target);
            if (to_distinct && same(operand.type, distinct_base(types, target)))
            {
                return {.type = target, .value = operand.value};
            }
            if (is_distinct(types, operand.type) && same(target, distinct_base(types, operand.type)))
            {
                return {.type = target, .value = operand.value};
            }
            diagnostics::report(checker->diagnostics, code_t::e0310, call);
            type_t distinct = is_distinct(types, operand.type) ? operand.type : target;
            core::string_builder_t *note = _scratch(checker);
            bool written = core::append(note, core::text("`")) && append_type_name(note, types, distinct) && core::append(note, core::text("` converts to and from `")) &&
                           append_type_name(note, types, distinct_base(types, distinct)) && core::append(note, core::text("` alone: convert through it"));
            if (!written)
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            return ERROR_OPERAND;
        }

        // E1404 of a conversion between a type parameter itself and another type (14, plans/006-abstraction 03 R4),
        // with no fix, since no constraint gives one and none could be checked once.
        static void _parameter_converted(_checker_t *checker, source::range_t call)
        {
            _no_constraint_allows(checker, call, "no constraint gives a type parameter a conversion: a value of another type can't be made a `T`, nor a `T` another type's, in this version");
        }

        // A constant's conversion that would trap: E0304 at `call`, or, given `trapped`, no error but `*trapped` set.
        static _operand_t _would_trap(_checker_t *checker, type_t target, source::range_t call, bool *trapped)
        {
            if (trapped)
            {
                *trapped = true;
                return {.type = target, .value = {0}};
            }
            diagnostics::report(checker->diagnostics, code_t::e0304, call);
            return ERROR_OPERAND;
        }

        // An enum's conversion (07, 005/03 R3): to an integer type, its underlying integer's, checked as that one is;
        // from an integer, `priority(n)`, a constant to its case or E0304 when no case has it, and anything else at run
        // time, trapping there (the IR's). Any other pairing, a float's, a `bool`'s or another enum's, is E0310.
        static _operand_t _convert_enumeration(_checker_t *checker, type_t target, _operand_t operand, source::range_t argument, source::range_t call, bool *trapped)
        {
            const type_table_t *types = &checker->model->types;
            if (same(operand.type, target))
            {
                return operand;
            }
            if (is_enumeration(types, target) && has_payloads(types, target))
            {
                // An enum with payloads has no integer conversion (07); from a value made at run time it compiled,
                // found by AQ176's matrix.
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            if (is_enumeration(types, operand.type))
            {
                if (is_enumeration(types, target) || !is_integer(types, target))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0310, call);
                    return ERROR_OPERAND;
                }
                return _convert(checker, target, {.type = enumeration_underlying(types, operand.type), .value = operand.value}, argument, call, trapped);
            }
            bool integer = same(operand.type, TYPE_UNTYPED_INTEGER) || (!is_enumeration(types, operand.type) && is_integer(types, operand.type));
            if (!integer)
            {
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            // Its cases' values, which a constant's case is found by here and any other's by the conversion's code: an
            // instance's name gives the walk its generic's alone (AQ604). In a cycle with one, its E0210 is the report.
            symbol_t enumeration = {enumeration_symbol(types, target)};
            if (!_cases_needed(checker, enumeration))
            {
                return ERROR_OPERAND;
            }
            if (operand.value._value == 0)
            {
                return {.type = target, .value = {0}};
            }
            // A constant: in the underlying type first, then the case that has it.
            type_t underlying = enumeration_underlying(types, target);
            _operand_t based = _convert(checker, underlying, operand, argument, call, trapped);
            if (same(based.type, TYPE_ERROR) || based.value._value == 0)
            {
                return same(based.type, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = target, .value = {0}};
            }
            uint64_t bits = _constant(checker, based.value).bits;
            uint32_t cases = _row(checker, enumeration).field_count;
            for (uint32_t index = 0; index < cases; index++)
            {
                const symbol_row_t &member = _row(checker, {enumeration._value + 1 + index});
                if (!(member.flags & SYMBOL_ERRONEOUS) && member.value._value != 0 && _constant(checker, member.value).bits == bits)
                {
                    return {.type = target, .value = member.value};
                }
            }
            return _would_trap(checker, target, call, trapped);
        }

        PYCO_SCRIPT_NOINLINE _operand_t _convert(_checker_t *checker, type_t target, _operand_t operand, source::range_t argument, source::range_t call, bool *trapped)
        {
            if (same(operand.type, TYPE_ERROR) || same(target, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            // A type that only mentions a type parameter, `state[T]`, converts as its instances do, judged here once:
            // an enum's cases have the same values at every argument (AQ609).
            if ((is_parameter(&checker->model->types, operand.type) || is_parameter(&checker->model->types, target)) && !same(operand.type, target))
            {
                _parameter_converted(checker, call);
                return ERROR_OPERAND;
            }
            // A distinct type at either end first: to or from its base, an optional's or a result's whole value among
            // them (16, AQ163).
            if (is_distinct(&checker->model->types, target) || is_distinct(&checker->model->types, operand.type))
            {
                return _convert_distinct(checker, target, operand, call);
            }
            const type_table_t *types = &checker->model->types;
            if (!is_enumeration(types, target) && !is_scalar(types, target))
            {
                // No conversion covers an optional, a result, a struct, a string or an array, which only an alias can
                // name here: 03's conversions are to a scalar type, an enum's are 07's, and a value is wrapped where an
                // optional is wanted, never by a call (08). AQ176: `reading :: ?float` then `reading(level)` faulted
                // the IR.
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            if (is_optional(&checker->model->types, operand.type) || is_result(&checker->model->types, operand.type))
            {
                // An optional's or a result's value is taken out first (08): E0802 at the argument.
                diagnostics::report(checker->diagnostics, code_t::e0802, argument);
                return ERROR_OPERAND;
            }
            if (is_enumeration(&checker->model->types, target) || is_enumeration(&checker->model->types, operand.type))
            {
                return _convert_enumeration(checker, target, operand, argument, call, trapped);
            }
            if (same(target, TYPE_BOOL))
            {
                if (same(operand.type, TYPE_BOOL))
                {
                    return operand;
                }
                // A number is not a truth value (03): the fix writes the comparison.
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("compare with zero"));
                diagnostics::edit(checker->diagnostics, call, _joined(checker, _text(checker, argument), core::text(" != 0")));
                return ERROR_OPERAND;
            }
            if (!is_scalar(&checker->model->types, operand.type) && !is_untyped(&checker->model->types, operand.type))
            {
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            if (operand.value._value == 0)
            {
                return {.type = target, .value = {0}};
            }
            const constant_t constant = _constant(checker, operand.value);
            uint64_t bits = 0;
            if (same(constant.type, TYPE_UNTYPED_INTEGER))
            {
                // To an integer type within its range; to a float, rounded, which only a float32 can overflow.
                bool converted = true;
                if (is_integer(&checker->model->types, target))
                {
                    converted = core::fits(constant.integer, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits);
                }
                else if (same(target, TYPE_FLOAT32))
                {
                    bool exact = false;
                    bool finite = false;
                    bits = core::bits_of(core::to_float32(constant.integer, &exact, &finite));
                    converted = finite;
                }
                else
                {
                    bool exact = false;
                    bits = core::bits_of(core::to_float64(constant.integer, &exact));
                }
                if (!converted)
                {
                    return _would_trap(checker, target, call, trapped);
                }
                return {.type = target, .value = _typed_value(checker, target, bits)};
            }
            if (same(constant.type, TYPE_UNTYPED_FLOAT))
            {
                if (is_float(&checker->model->types, target))
                {
                    if (!_take_float(checker, operand.value, target, call, true, &bits))
                    {
                        return ERROR_OPERAND;
                    }
                    return {.type = target, .value = _typed_value(checker, target, bits)};
                }
                const _float_detail_t detail = _float_detail(checker, operand.value);
                if (detail.decimal)
                {
                    // A literal's exact value, truncated, with no float type in between (03, C1).
                    core::exact_integer_t truncated = {};
                    if (!core::truncate(*detail.decimal, &truncated) || !core::fits(detail.negated ? core::negate(truncated) : truncated, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits))
                    {
                        return _would_trap(checker, target, call, trapped);
                    }
                    return {.type = target, .value = _typed_value(checker, target, bits)};
                }
                // Any other untyped float is computed in its default type first (C1).
                uint64_t single = 0;
                if (!_take_float(checker, operand.value, TYPE_FLOAT32, call, true, &single))
                {
                    return ERROR_OPERAND;
                }
                if (_fold_convert(target, TYPE_FLOAT32, single, &bits) != core::scalar_trap_t::none)
                {
                    return _would_trap(checker, target, call, trapped);
                }
                return {.type = target, .value = _typed_value(checker, target, bits)};
            }
            // A typed constant, converted by the table, as the conversion runs (03).
            if (_fold_convert(target, constant.type, constant.bits, &bits) != core::scalar_trap_t::none)
            {
                return _would_trap(checker, target, call, trapped);
            }
            if (_is_finite(constant.type, constant.bits) && !_is_finite(target, bits))
            {
                // float64 beyond float32's range: a conversion is an operation here (C2).
                diagnostics::report(checker->diagnostics, code_t::e0309, call);
                return ERROR_OPERAND;
            }
            return {.type = target, .value = _typed_value(checker, target, bits)};
        }

        // A vector constant's component `index`, a typed scalar value (its members are its components in order).
        static value_t _vector_member(const _checker_t *checker, value_t vector, uint32_t index)
        {
            return core::at(&checker->model->members, static_cast<uint32_t>(_constant(checker, vector).bits) + index);
        }

        // E0506 at a constructor's argument that is neither a component nor a vector of the component's type.
        static void _not_a_component(_checker_t *checker, type_t vector, type_t given, source::range_t argument)
        {
            const type_table_t *types = &checker->model->types;
            diagnostics::report(checker->diagnostics, code_t::e0506, argument);
            core::string_builder_t *note = _scratch(checker);
            type_t component = TYPE_NONE;
            PYCO_SCRIPT_UNUSED(math_components(types, vector, &component));
            bool written = core::append(note, core::text("`")) && append_type_name(note, types, vector) && core::append(note, core::text("` takes `")) && append_type_name(note, types, component) &&
                           core::append(note, core::text("` components and vectors of them, not `")) && append_type_name(note, types, given) && core::append(note, core::text("`"));
            if (!written)
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        // A vector's constructor (15, 005/08 R3): one rule for every form. Its arguments are scalars of the component's
        // type and vectors of it, their components counted in order, the sum the vector's count (E1504 at the call, its
        // note the counts); one scalar alone is the splat; one vector of the same count and the other component type is
        // converted component by component, as 03 converts a scalar, a constant's first trapping component giving the
        // error. An untyped constant takes the component's type (03: E0304, E0305); any other argument is E0506. A
        // constant when every argument is: its components, as a struct constant holds its fields, of the vector's type
        // (a distinct type's value its representation's, as a case's payload is). A `quat` by the same rule, four
        // `float`s (`quat(axis, w)`, `quat(v4)`), but with no splat (E1504), and from a `quat` a copy; a `quat` or a
        // matrix as a vector's argument is E0310, its note the swizzle that reads its components (005/08 R3).
        PYCO_SCRIPT_NOINLINE static _operand_t _vector_construction(_checker_t *checker, const _context_t &context, type_t target, uint32_t arguments, source::range_t call)
        {
            const type_table_t *types = &checker->model->types;
            type_t vector = representation(types, target);
            type_t component = TYPE_NONE;
            uint32_t wanted = math_components(types, vector, &component);
            bool quaternion = is_quaternion(types, vector);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _record_resolution(context, arguments, resolution_t::vector_make);
            _operand_t only = {};
            if (count == 1)
            {
                // The one argument that is a vector of the same count and the other component: a conversion.
                uint32_t argument = syntax::child(context.tree, arguments, 0);
                _operand_t operand = _argument(checker, context, argument, TYPE_NONE);
                only = operand;
                type_t held = representation(types, operand.type);
                if (!quaternion && is_vector(types, held) && vector_count(types, held) == wanted && !same(vector_component(types, held), component))
                {
                    if (operand.value._value == 0)
                    {
                        return {.type = target, .value = {0}};
                    }
                    value_t members[4] = {};
                    for (uint32_t index = 0; index < wanted; index++)
                    {
                        _operand_t converted = _convert(checker, component, {.type = vector_component(types, held), .value = _vector_member(checker, operand.value, index)}, _range(context, argument), call);
                        if (same(converted.type, TYPE_ERROR))
                        {
                            return ERROR_OPERAND; // the first trapping component's error (R3)
                        }
                        members[index] = converted.value;
                    }
                    return {.type = target, .value = _structure_value(checker, vector, {.data = members, .count = wanted})};
                }
                if (same(operand.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                if (quaternion && is_quaternion(types, held))
                {
                    return {.type = target, .value = operand.value}; // a copy, as `vec3(v)` of a `vec3` is
                }
                if (!is_vector(types, held) && !is_quaternion(types, held) && !is_matrix(types, held) && !quaternion)
                {
                    // The splat: one scalar for every component.
                    if (_adapt(checker, context, argument, _range(context, argument), &operand, component) == _adapted_t::failed)
                    {
                        return ERROR_OPERAND;
                    }
                    if (!same(operand.type, component))
                    {
                        _not_a_component(checker, vector, operand.type, _range(context, argument));
                        return ERROR_OPERAND;
                    }
                    if (operand.value._value == 0)
                    {
                        return {.type = target, .value = {0}};
                    }
                    const value_t members[4] = {operand.value, operand.value, operand.value, operand.value};
                    return {.type = target, .value = _structure_value(checker, vector, {.data = members, .count = wanted})};
                }
            }
            uint32_t given = 0;
            bool failed = false;
            bool constant = true;
            value_t members[4] = {};
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, index);
                source::range_t range = _range(context, argument);
                _operand_t operand = count == 1 ? only : _argument(checker, context, argument, TYPE_NONE);
                if (same(operand.type, TYPE_ERROR))
                {
                    failed = true;
                    continue;
                }
                if (_adapt(checker, context, argument, range, &operand, component) == _adapted_t::failed)
                {
                    failed = true;
                    continue;
                }
                type_t held = representation(types, operand.type);
                if (same(operand.type, component))
                {
                    constant = constant && operand.value._value != 0;
                    if (given < 4)
                    {
                        members[given] = operand.value;
                    }
                    given++;
                }
                else if (is_vector(types, held) && same(vector_component(types, held), component))
                {
                    uint32_t components = vector_count(types, held);
                    constant = constant && operand.value._value != 0;
                    for (uint32_t at = 0; at < components && constant; at++)
                    {
                        if (given + at < 4)
                        {
                            members[given + at] = _vector_member(checker, operand.value, at);
                        }
                    }
                    given += components;
                }
                else if (is_quaternion(types, held) || is_matrix(types, held))
                {
                    // A `quat`'s or a matrix's components are no vector's (15's table keeps them apart): E0310, its
                    // note the swizzle or the column that reads them.
                    diagnostics::report(checker->diagnostics, code_t::e0310, range);
                    core::string_builder_t *note = _scratch(checker);
                    bool written = core::append(note, core::text(is_quaternion(types, held) ? "a `quat` is no argument of a constructor; read its components as `q.xyzw`" : "a matrix is no argument of a vector's constructor; read a column as `m.c0`"));
                    if (!written)
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    failed = true;
                }
                else
                {
                    _not_a_component(checker, vector, operand.type, range);
                    failed = true;
                }
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            if (given != wanted)
            {
                diagnostics::report(checker->diagnostics, code_t::e1504, call);
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`")) && append_type_name(note, types, target) && core::append(note, core::text("` takes ")) && core::append_unsigned(note, wanted) &&
                               core::append(note, core::text(quaternion ? " components (no one value for all of them), or a `quat`; " : " components, one value for all of them, or a vector of its length; ")) && core::append_unsigned(note, given) &&
                               core::append(note, core::text(given == 1 ? " is given" : " are given"));
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return ERROR_OPERAND;
            }
            return {.type = target, .value = constant ? _structure_value(checker, vector, {.data = members, .count = wanted}) : value_t{0}};
        }

        // A matrix's constructor (15, 005/08 R3, U6): its columns in order, each a `vec` of its count (E1504 for
        // another count of arguments, its note the counts; E0506 at an argument that is no such column); a matrix of
        // its own type, a copy; or of the other size, `mat3(m4)` its upper left (each column's `xyz`) and `mat4(m3)`
        // `m3`'s columns with a fourth component 0.0 and a fourth column `vec4(0.0, 0.0, 0.0, 1.0)`, copies of
        // components, so no rounding is in them. One scalar is no splat (E1504, as GLSL's diagonal is not 15's). A
        // constant when every argument is: its columns' values, each a vector's.
        PYCO_SCRIPT_NOINLINE static _operand_t _matrix_construction(_checker_t *checker, const _context_t &context, type_t target, uint32_t arguments, source::range_t call)
        {
            const type_table_t *types = &checker->model->types;
            type_t matrix = representation(types, target);
            uint32_t wanted = matrix_count(types, matrix);
            type_t column = matrix_column(types, matrix);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _record_resolution(context, arguments, resolution_t::vector_make);
            _operand_t only = {};
            bool scalar = false;
            if (count == 1)
            {
                only = _argument(checker, context, syntax::child(context.tree, arguments, 0), TYPE_NONE);
                if (same(only.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                type_t held = representation(types, only.type);
                if (is_matrix(types, held))
                {
                    uint32_t from = matrix_count(types, held);
                    if (only.value._value == 0 || from == wanted)
                    {
                        return {.type = target, .value = from == wanted ? only.value : value_t{0}};
                    }
                    value_t zero = _typed_value(checker, TYPE_FLOAT32, 0);
                    value_t one = _typed_value(checker, TYPE_FLOAT32, core::bits_of(1.0f));
                    value_t columns[4] = {};
                    for (uint32_t at = 0; at < wanted; at++)
                    {
                        value_t components[4] = {};
                        for (uint32_t row = 0; row < wanted; row++)
                        {
                            components[row] = at < from && row < from ? _vector_member(checker, _vector_member(checker, only.value, at), row) : at == row ? one : zero;
                        }
                        columns[at] = _structure_value(checker, column, {.data = components, .count = wanted});
                    }
                    return {.type = target, .value = _structure_value(checker, matrix, {.data = columns, .count = wanted})};
                }
                scalar = !is_math_type(types, held) && !is_quaternion(types, held);
            }
            bool failed = false;
            bool constant = true;
            value_t columns[4] = {};
            for (uint32_t index = 0; index < count && !scalar; index++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, index);
                _operand_t operand = count == 1 ? only : _argument(checker, context, argument, TYPE_NONE);
                if (same(operand.type, TYPE_ERROR))
                {
                    failed = true;
                    continue;
                }
                if (!same(representation(types, operand.type), column))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, argument));
                    core::string_builder_t *note = _scratch(checker);
                    bool written = core::append(note, core::text("`")) && append_type_name(note, types, matrix) && core::append(note, core::text("` takes `")) && append_type_name(note, types, column) &&
                                   core::append(note, core::text("` columns, not `")) && append_type_name(note, types, operand.type) && core::append(note, core::text("`"));
                    if (!written)
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    failed = true;
                    continue;
                }
                constant = constant && operand.value._value != 0;
                columns[index < 4 ? index : 3] = operand.value;
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            if (count != wanted || scalar)
            {
                diagnostics::report(checker->diagnostics, code_t::e1504, call);
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`")) && append_type_name(note, types, target) && core::append(note, core::text("` takes ")) && core::append_unsigned(note, wanted) &&
                               core::append(note, core::text(" columns of `")) && append_type_name(note, types, column) && core::append(note, core::text("`, or a matrix (no one value for all of them); ")) &&
                               core::append_unsigned(note, count) && core::append(note, core::text(count == 1 ? " is given" : " are given"));
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return ERROR_OPERAND;
            }
            return {.type = target, .value = constant ? _structure_value(checker, matrix, {.data = columns, .count = wanted}) : value_t{0}};
        }

        // `T(x)`: exactly one argument (E0505), an untyped constant taking `T` directly (03).
        PYCO_SCRIPT_NOINLINE static _operand_t _conversion(_checker_t *checker, const _context_t &context, type_t target, uint32_t arguments, source::range_t call)
        {
            bool matrix = is_matrix(&checker->model->types, representation(&checker->model->types, target));
            if (matrix || is_math_type(&checker->model->types, representation(&checker->model->types, target)))
            {
                // A vector's, a `quat`'s or a matrix's construction is no node of its own before a selector either
                // (`vec4(a).w`, `quat(q).xyz`): its type is recorded at its arguments, which the IR reads (AQ294, as
                // AQ163 for a record's conversion).
                _operand_t made = matrix ? _matrix_construction(checker, context, target, arguments, call) : _vector_construction(checker, context, target, arguments, call);
                if (!same(made.type, TYPE_ERROR))
                {
                    _record(context, arguments, made.type, made.value);
                }
                return made;
            }
            _record_resolution(context, arguments, resolution_t::conversion);
            uint32_t count = syntax::child_count(context.tree, arguments);
            if (count != 1)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            uint32_t argument = syntax::child(context.tree, arguments, 0);
            const type_table_t *types = &checker->model->types;
            // R22: an argument with no type of its own takes the base's, a distinct type over a record's root giving
            // it: `none` (08) and a literal, which take theirs from where they go (09). A literal that is a part of the
            // argument, an arm's, waits for it (AQ693).
            uint32_t plain = argument;
            while (_kind(context, plain) == syntax::node_kind_t::parenthesized)
            {
                plain = syntax::child(context.tree, plain, 0);
            }
            syntax::node_kind_t form = _kind(context, plain);
            bool typeless = form == syntax::node_kind_t::none || form == syntax::node_kind_t::array_literal || form == syntax::node_kind_t::map_literal;
            bool given = typeless && is_distinct(types, target) && _record_rooted(types, target);
            type_t root = given ? _distinct_root(types, target) : target;
            _operand_t operand = _argument(checker, context, argument, root, is_distinct(types, target));
            if (given && !same(operand.type, TYPE_ERROR))
            {
                // Over an optional a literal is the value it holds, as a constant is.
                if (_adapt(checker, context, argument, _range(context, argument), &operand, root) == _adapted_t::failed)
                {
                    return ERROR_OPERAND;
                }
                operand.type = same(operand.type, root) ? distinct_base(types, target) : operand.type;
            }
            operand = _converted_waiting(checker, context, argument, target, operand);
            if (!_constant_to_distinct(checker, context, argument, target, &operand))
            {
                return ERROR_OPERAND;
            }
            _operand_t result = _convert(checker, target, operand, _range(context, argument), call);
            if (_record_rooted(types, result.type))
            {
                // A record's conversion (a distinct struct's, optional's, string's, array's or map's) is no node of
                // its own before a step: its type is recorded at its arguments, which the IR reads (005/02 R4, AQ163).
                _record(context, arguments, result.type, result.value);
            }
            return result;
        }

        // ---- limits -------------------------------------------------------------------------------------------------

        struct _limit_t
        {
            const char *name;
            bool floats_only;
            uint64_t float32_bits;
            uint64_t float64_bits;
        };

        // 03 "Limits": an integer type's MINIMUM and MAXIMUM come from core's traits; the rest are floats' alone.
        static const _limit_t LIMITS[] = {
            {"MINIMUM", false, 0xFF7FFFFFu, 0xFFEFFFFFFFFFFFFFull},
            {"MAXIMUM", false, 0x7F7FFFFFu, 0x7FEFFFFFFFFFFFFFull},
            {"SMALLEST_NORMAL", true, 0x00800000u, 0x0010000000000000ull},
            {"EPSILON", true, 0x34000000u, 0x3CB0000000000000ull},
            {"INFINITY", true, 0x7F800000u, 0x7FF0000000000000ull},
            {"NAN", true, 0x7FC00000u, 0x7FF8000000000000ull}, // the canonical quiet NaN
        };

        // Other languages' names for the two limits every numeric type has (E0317's fix).
        static const char *const MAXIMUM_SPELLINGS[] = {"MAX", "MAX_VALUE", "max", "max_value", "maximum", "Maximum", "MaxValue"};
        static const char *const MINIMUM_SPELLINGS[] = {"MIN", "MIN_VALUE", "min", "min_value", "minimum", "Minimum", "MinValue"};

        static bool _integer_limit(const _checker_t *checker, type_t type, bool maximum, uint64_t *bits)
        {
            uint32_t width = bit_width(&checker->model->types, type);
            if (is_signed(&checker->model->types, type))
            {
                uint64_t largest = (1ull << (width - 1)) - 1;
                *bits = maximum ? largest : ~largest; // the smallest is the largest's complement, sign-extended
            }
            else
            {
                *bits = maximum ? (width == 64 ? UINT64_MAX : (1ull << width) - 1) : 0;
            }
            return true;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _limit(_checker_t *checker, const _context_t &context, type_t type, uint32_t selector)
        {
            const syntax::node_t &node = _node(context, selector);
            if (syntax::kind(core::at(&context.tree->tokens.tokens, node.first_token)) == syntax::token_kind_t::question_dot)
            {
                diagnostics::report(checker->diagnostics, code_t::e0804, _token_range(context, node.first_token)); // a type is no optional (08)
                return ERROR_OPERAND;
            }
            source::range_t member = _token_range(context, node.last_token);
            core::string_view_t name = _text(checker, member);
            // A distinct type's limits are its representation's, in the distinct type.
            type_t written = type;
            type = representation(&checker->model->types, type);
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(LIMITS) && is_numeric(&checker->model->types, type); index++)
            {
                const _limit_t &limit = LIMITS[index];
                if (!core::equal(name, core::text(limit.name)) || (limit.floats_only && !is_float(&checker->model->types, type)))
                {
                    continue;
                }
                uint64_t bits = 0;
                if (is_integer(&checker->model->types, type))
                {
                    _integer_limit(checker, type, index == 1, &bits);
                }
                else
                {
                    bits = same(type, TYPE_FLOAT32) ? limit.float32_bits : limit.float64_bits;
                }
                _record_resolution(context, selector, resolution_t::limit);
                return {.type = written, .value = _typed_value(checker, type, bits)};
            }
            diagnostics::report(checker->diagnostics, code_t::e0317, member);
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MAXIMUM_SPELLINGS) && is_numeric(&checker->model->types, type); index++)
            {
                bool to_maximum = core::equal(name, core::text(MAXIMUM_SPELLINGS[index]));
                if (to_maximum || core::equal(name, core::text(MINIMUM_SPELLINGS[index])))
                {
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("Pyco Script's name for the limit"));
                    diagnostics::edit(checker->diagnostics, member, to_maximum ? core::text("MAXIMUM") : core::text("MINIMUM"));
                    break;
                }
            }
            return ERROR_OPERAND;
        }

        // ---- the scalar functions -----------------------------------------------------------------------------------

        // ---- 21's `math` module (plans/005-data 09 Q2, R11 to R14) --------------------------------------------------

        // Each function's closed table of shapes, its note and its spelling, in math.inc's order.
        struct _math_shapes_t
        {
            const char *spelling;
            const char *shapes;
            const char *note;
        };

        static const _math_shapes_t _MATH_SHAPES[] = {
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) {#name, shapes, note},
#define PYCO_SCRIPT_MATH_CONSTANT(name, float32_bits, float64_bits)
#include "math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
        };

        static const _math_shapes_t &_math_shapes(built_in_t built_in)
        {
            uint32_t index = static_cast<uint32_t>(built_in) - static_cast<uint32_t>(built_in_t::must) - 1;
            PYCO_SCRIPT_ASSERT(index < PYCO_SCRIPT_COUNT_OF(_MATH_SHAPES), "a math function");
            return _MATH_SHAPES[index];
        }

        // How many arguments a math function takes: its first shape's length, every shape's.
        static uint32_t _math_arity(built_in_t built_in)
        {
            const char *shapes = _math_shapes(built_in).shapes;
            uint32_t count = 0;
            while (shapes[count] != '\0' && shapes[count] != '|')
            {
                count++;
            }
            return count;
        }

        static uint32_t _arity(built_in_t built_in)
        {
            if (is_math_function(built_in))
            {
                return _math_arity(built_in);
            }
            switch (built_in)
            {
            case built_in_t::abs:
            case built_in_t::wrapping_neg:
            case built_in_t::checked_neg:
            case built_in_t::saturating_neg:
                return 1;
            case built_in_t::clamp:
                return 3;
            case built_in_t::min:
            case built_in_t::max:
            case built_in_t::wrapping_add:
            case built_in_t::wrapping_sub:
            case built_in_t::wrapping_mul:
            case built_in_t::checked_add:
            case built_in_t::checked_sub:
            case built_in_t::checked_mul:
            case built_in_t::saturating_add:
            case built_in_t::saturating_sub:
            case built_in_t::saturating_mul:
            case built_in_t::rotate_left:
            case built_in_t::rotate_right:
                return 2;
            case built_in_t::none:
            case built_in_t::checked_convert:
            case built_in_t::saturating_convert:
            case built_in_t::wrapping_convert:
            case built_in_t::bit_cast:
            case built_in_t::assertion:
            case built_in_t::must:
                return 1;
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) case built_in_t::math_##name:
#define PYCO_SCRIPT_MATH_CONSTANT(name, float32_bits, float64_bits)
#include "math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
                break; // above
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) case built_in_t::strings_##name:
#include "strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
                break; // `_strings_call` checks these by their signatures (10 R3)
            }
            return 1;
        }

        constexpr uint32_t _MAXIMUM_ARITY = 3;

        // Whether an argument of type `written` fits a shape's kind `kind`, given what the shape's arguments before it
        // bound: `bound[0]` the type every `S` has, `bound[1]` every `V`'s, `bound[2]` every `I`'s (TYPE_NONE while
        // none). An untyped constant fits a scalar's kind (`S`, `f`) and an untyped integer an integer's (`I`); it
        // binds nothing, so the typed arguments decide, and with none `S` is `float` (R12) and `I` is `int`.
        static bool _math_fits(const type_table_t *types, char kind, type_t written, type_t *bound)
        {
            if (same(written, TYPE_UNTYPED_FLOAT) || same(written, TYPE_UNTYPED_INTEGER))
            {
                return kind == 'S' || kind == 'f' || (kind == 'I' && same(written, TYPE_UNTYPED_INTEGER));
            }
            if (is_distinct(types, written))
            {
                return false; // 16: a library function's parameter takes its base, converted (R13)
            }
            switch (kind)
            {
            case 'S':
                if (!is_float(types, written) || (!same(bound[0], TYPE_NONE) && !same(bound[0], written)))
                {
                    return false;
                }
                bound[0] = written;
                return true;
            case 'f':
                return same(written, TYPE_FLOAT32);
            case 'V':
                if (!is_vector(types, written) || !same(vector_component(types, written), TYPE_FLOAT32) || (!same(bound[1], TYPE_NONE) && !same(bound[1], written)))
                {
                    return false;
                }
                bound[1] = written;
                return true;
            case 'Q':
                return same(written, TYPE_QUAT);
            case '3':
                return same(written, TYPE_VEC3);
            case 'M':
                return same(written, TYPE_MAT3);
            case 'N':
                return same(written, TYPE_MAT4);
            case 'I':
                if (!is_integer(types, written) || (!same(bound[2], TYPE_NONE) && !same(bound[2], written)))
                {
                    return false;
                }
                bound[2] = written;
                return true;
            default:
                return false;
            }
        }

        // The type an argument of kind `kind` takes, given what its shape bound.
        static type_t _math_kind_type(char kind, const type_t *bound)
        {
            switch (kind)
            {
            case 'S':
                return same(bound[0], TYPE_NONE) ? TYPE_FLOAT32 : bound[0];
            case 'f':
                return TYPE_FLOAT32;
            case 'V':
                return bound[1];
            case 'Q':
                return TYPE_QUAT;
            case '3':
                return TYPE_VEC3;
            case 'M':
                return TYPE_MAT3;
            case 'N':
                return TYPE_MAT4;
            default:
                return same(bound[2], TYPE_NONE) ? TYPE_INT32 : bound[2];
            }
        }

        // A math function's result: `dot`'s, `length`'s and `distance`'s a `float`; `determinant`'s a `float`;
        // `translation`'s, `scaling`'s and `rotation`'s a `mat4`, `rotation3`'s a `mat3`, `quat_axis_angle`'s a `quat`;
        // every other the type of its last argument that is not a stand-in scalar (`f`), the one its shape is of.
        static type_t _math_result(built_in_t built_in, const char *shape, uint32_t arity, const type_t *bound)
        {
            switch (built_in)
            {
            case built_in_t::math_dot:
            case built_in_t::math_length:
            case built_in_t::math_distance:
            case built_in_t::math_determinant:
                return TYPE_FLOAT32;
            case built_in_t::math_translation:
            case built_in_t::math_scaling:
            case built_in_t::math_rotation:
                return TYPE_MAT4;
            case built_in_t::math_rotation3:
                return TYPE_MAT3;
            case built_in_t::math_quat_axis_angle:
                return TYPE_QUAT;
            default:
                break;
            }
            for (uint32_t index = arity; index > 0; index--)
            {
                if (shape[index - 1] != 'f')
                {
                    return _math_kind_type(shape[index - 1], bound);
                }
            }
            return TYPE_FLOAT32;
        }

        // A math function's call on its checked arguments (R11): each argument fits the shapes its predecessors left,
        // the first that fits none E0506 at it, its note the function's shapes, a distinct value's its conversion
        // (R13). Each untyped constant then takes its kind's type (R12: `float` where nothing typed says otherwise;
        // 03's E0304 for an integer constant no float holds exactly), an integer function's constant zero divisor is
        // E0306 (R14). A call is never constant outside the places a constant is required (18), which are M4b's (V15),
        // so nothing is folded.
        PYCO_SCRIPT_NOINLINE static _operand_t _math_value(_checker_t *checker, const _context_t &context, built_in_t built_in, _operand_t *operands, const uint32_t *nodes)
        {
            const type_table_t *types = &checker->model->types;
            const _math_shapes_t &table = _math_shapes(built_in);
            uint32_t arity = _math_arity(built_in);
            constexpr uint32_t SHAPES_MOST = 4;
            const char *shapes[SHAPES_MOST] = {};
            type_t bound[SHAPES_MOST][3] = {};
            bool alive[SHAPES_MOST] = {};
            uint32_t count = 0;
            for (const char *at = table.shapes; *at != '\0' && count < SHAPES_MOST; count++)
            {
                shapes[count] = at;
                alive[count] = true;
                for (type_t &each : bound[count])
                {
                    each = TYPE_NONE;
                }
                while (*at != '\0' && *at != '|')
                {
                    at++;
                }
                at += *at == '|' ? 1 : 0;
            }
            for (uint32_t index = 0; index < arity; index++)
            {
                bool any = false;
                for (uint32_t shape = 0; shape < count; shape++)
                {
                    alive[shape] = alive[shape] && _math_fits(types, shapes[shape][index], operands[index].type, bound[shape]);
                    any = any || alive[shape];
                }
                if (!any)
                {
                    core::string_view_t written = _text(checker, _range(context, nodes[index]));
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, nodes[index]));
                    // A distinct value's note is its conversion to its base (R13); any other's, the shapes.
                    core::string_builder_t *note = _scratch(checker);
                    bool kept = true;
                    if (is_distinct(types, operands[index].type))
                    {
                        kept = core::append(note, core::text("a library function takes a distinct value converted to its base first, `")) &&
                               append_type_name(note, types, representation(types, operands[index].type)) && core::append(note, core::text("(")) && core::append(note, written) &&
                               core::append(note, core::text(")`"));
                    }
                    else
                    {
                        kept = core::append(note, core::text("`math.")) && core::append(note, core::text(table.spelling)) && core::append(note, core::text("` takes ")) &&
                               core::append(note, core::text(table.note));
                    }
                    if (!kept)
                    {
                        _refused(checker);
                        return ERROR_OPERAND;
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    return ERROR_OPERAND;
                }
            }
            uint32_t chosen = 0;
            while (!alive[chosen])
            {
                chosen++;
            }
            for (uint32_t index = 0; index < arity; index++)
            {
                type_t target = _math_kind_type(shapes[chosen][index], bound[chosen]);
                if (_adapt(checker, context, nodes[index], _range(context, nodes[index]), &operands[index], target) != _adapted_t::adapted)
                {
                    if (operands[index].type._value != TYPE_ERROR._value)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, nodes[index]));
                    }
                    return ERROR_OPERAND;
                }
            }
            bool integer = shapes[chosen][0] == 'I';
            if (integer && operands[1].value._value != 0 && _constant(checker, operands[1].value).bits == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0306, _range(context, nodes[1]));
                return ERROR_OPERAND;
            }
            return {.type = _math_result(built_in, shapes[chosen], arity, bound[chosen]), .value = {0}};
        }

        // `min`, `max`, `clamp` and `abs` of vectors (15, 005/08), component by component: every vector argument of one
        // type, the result's; in the first three a scalar of the component's type, or an untyped constant taking it,
        // stands for every component. Any other argument is E0506 at it. Folded when every argument is constant, each
        // component as its scalar's function folds (`abs` of an integer component's smallest value E0308).
        PYCO_SCRIPT_NOINLINE static _operand_t _vector_built_in_value(_checker_t *checker, const _context_t &context, built_in_t built_in, _operand_t *operands, const uint32_t *nodes, source::range_t call)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t arity = _arity(built_in);
            type_t written = TYPE_NONE;
            for (uint32_t index = 0; index < arity && same(written, TYPE_NONE); index++)
            {
                written = is_vector(types, representation(types, operands[index].type)) ? operands[index].type : written;
            }
            type_t vector = representation(types, written);
            type_t component = vector_component(types, vector);
            uint32_t count = vector_count(types, vector);
            bool constant = true;
            for (uint32_t index = 0; index < arity; index++)
            {
                _operand_t &operand = operands[index];
                bool scalar = !is_vector(types, representation(types, operand.type));
                if (scalar && _adapt(checker, context, nodes[index], _range(context, nodes[index]), &operand, component) == _adapted_t::failed)
                {
                    return ERROR_OPERAND;
                }
                if (scalar ? !same(operand.type, component) || built_in == built_in_t::abs : !same(operand.type, written))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, nodes[index]));
                    return ERROR_OPERAND;
                }
                constant = constant && operand.value._value != 0;
            }
            if (!constant)
            {
                return {.type = written, .value = {0}};
            }
            value_t members[4] = {};
            for (uint32_t at = 0; at < count; at++)
            {
                uint64_t bits[_MAXIMUM_ARITY] = {};
                for (uint32_t index = 0; index < arity; index++)
                {
                    bool scalar = !is_vector(types, representation(types, operands[index].type));
                    bits[index] = _constant(checker, scalar ? operands[index].value : member(checker->model, operands[index].value, at)).bits;
                }
                uint64_t result = 0;
                if (_fold_built_in(built_in, component, {.data = bits, .count = arity}, TYPE_NONE, &result) != core::scalar_trap_t::none)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0308, call);
                    return ERROR_OPERAND;
                }
                members[at] = _typed_value(checker, component, result);
            }
            return {.type = written, .value = _structure_value(checker, vector, {.data = members, .count = count})};
        }

        // A built-in scalar function (03 "Built-in functions"): checked like any call (E0505, E0506), values of "one
        // type" adapting untyped constants to the typed ones and, when all are untyped, taking the default of their
        // kind. The integer functions refuse floats (E0302) and two types (E0301).
        // The value of a call of `built_in` on its checked arguments, as many as it takes.
        PYCO_SCRIPT_NOINLINE static _operand_t _built_in_value(_checker_t *checker, const _context_t &context, built_in_t built_in, _operand_t *operands, const uint32_t *nodes, source::range_t call)
        {
            uint32_t arity = _arity(built_in);
            bool one_type = built_in == built_in_t::min || built_in == built_in_t::max || built_in == built_in_t::clamp || built_in == built_in_t::abs;
            bool rotation = built_in == built_in_t::rotate_left || built_in == built_in_t::rotate_right;
            for (uint32_t index = 0; index < arity && one_type; index++)
            {
                if (is_vector(&checker->model->types, representation(&checker->model->types, operands[index].type)))
                {
                    return _vector_built_in_value(checker, context, built_in, operands, nodes, call);
                }
            }
            // The values that share one type: every argument, or a rotation's value alone.
            uint32_t shared = rotation ? 1 : arity;
            // A distinct type's own operations (005/02 R4a): the values of one distinct type in and out, on its
            // representation, as an operator's are.
            const type_table_t *types = &checker->model->types;
            type_t type = TYPE_NONE;
            bool any_float = false;
            for (uint32_t index = 0; index < shared; index++)
            {
                type_t written = operands[index].type;
                type_t scalar = operand_representation(types, written);
                any_float = any_float || is_float(types, scalar) || same(written, TYPE_UNTYPED_FLOAT);
                if (is_untyped(types, written))
                {
                    continue;
                }
                if (one_type && (!is_numeric(types, scalar) || (!same(type, TYPE_NONE) && !same(type, written))))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, nodes[index]));
                    return ERROR_OPERAND;
                }
                if (!one_type && (!is_numeric(types, scalar) || is_float(types, scalar)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, call);
                    return ERROR_OPERAND;
                }
                if (!one_type && !same(type, TYPE_NONE) && !same(type, written))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0301, call);
                    return ERROR_OPERAND;
                }
                type = written;
            }
            if (!one_type && any_float)
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, call);
                return ERROR_OPERAND;
            }
            if (same(type, TYPE_NONE))
            {
                type = any_float ? TYPE_FLOAT32 : TYPE_INT32;
            }
            type_t count_type = TYPE_NONE;
            if (rotation)
            {
                // A rotation's count is of any integer type, its own; an untyped one takes the default, `int`. A
                // distinct value's count is of its type, or untyped and taking it; a distinct count beside a built-in
                // value, or another type's beside a distinct one, is E0301 (R4a).
                bool distinct = is_distinct(types, type);
                count_type = is_untyped(types, operands[1].type) ? (distinct ? type : TYPE_INT32) : operands[1].type;
                if ((distinct || is_distinct(types, count_type)) && !same(count_type, type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0301, call);
                    return ERROR_OPERAND;
                }
                if (!is_integer(types, operand_representation(types, count_type)) && !same(operands[1].type, TYPE_UNTYPED_INTEGER))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, call);
                    return ERROR_OPERAND;
                }
            }
            bool constant = true;
            uint64_t bits[_MAXIMUM_ARITY] = {};
            for (uint32_t index = 0; index < arity; index++)
            {
                type_t target = rotation && index == 1 ? count_type : type;
                if (_adapt(checker, context, nodes[index], _range(context, nodes[index]), &operands[index], target) != _adapted_t::adapted)
                {
                    if (operands[index].type._value != TYPE_ERROR._value)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, nodes[index]));
                    }
                    return ERROR_OPERAND;
                }
                constant = constant && operands[index].value._value != 0;
                bits[index] = constant ? _constant(checker, operands[index].value).bits : 0;
            }
            // A checked form gives `?T` (005/04 R7).
            bool checked = built_in == built_in_t::checked_add || built_in == built_in_t::checked_sub || built_in == built_in_t::checked_mul || built_in == built_in_t::checked_neg;
            type_t optional = checked ? _optional_type(checker, type) : TYPE_NONE;
            if (checked && same(optional, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            if (!constant)
            {
                return {.type = checked ? optional : type, .value = {0}};
            }
            uint64_t result = 0;
            type_t scalar = operand_representation(types, type);
            if (checked)
            {
                // The exact result, or `none` where the operator would trap; an unsigned `checked_neg(a)` is
                // `checked_sub(0, a)`, `none` but for 0 (03).
                bool unsigned_negation = built_in == built_in_t::checked_neg && !is_signed(types, scalar);
                const uint64_t negated[] = {0, bits[0]};
                core::scalar_trap_t trap = unsigned_negation ? _fold_built_in(built_in_t::checked_sub, scalar, {.data = negated, .count = 2}, TYPE_NONE, &result)
                                                             : _fold_built_in(built_in, scalar, {.data = bits, .count = arity}, TYPE_NONE, &result);
                if (trap != core::scalar_trap_t::none)
                {
                    return {.type = optional, .value = _none_value(checker, optional)};
                }
                const value_t members[] = {_typed_value(checker, scalar, result), _typed_value(checker, TYPE_BOOL, 1)};
                return {.type = optional, .value = _structure_value(checker, optional, {.data = members, .count = 2})};
            }
            if (_fold_built_in(built_in, scalar, {.data = bits, .count = arity}, operand_representation(types, count_type), &result) != core::scalar_trap_t::none)
            {
                if (checker->instance_table != nullptr)
                {
                    return {.type = operands[0].type, .value = {0}}; // `abs(T.MINIMUM)`: left to run, quietly (03 R3)
                }
                diagnostics::report(checker->diagnostics, code_t::e0308, call);
                return ERROR_OPERAND;
            }
            return {.type = type, .value = _typed_value(checker, scalar, result)};
        }

        static void _held_to_form(_checker_t *checker, built_in_t built_in, type_t argument, core::view_t<const type_t> parameters, type_t result);

        // A built-in call's typed arguments held to its form (R21), out of line, so the call check's frame, which the
        // nesting limit's stack is counted in, stays as it was.
        PYCO_SCRIPT_NOINLINE static void _call_held_to_form(_checker_t *checker, built_in_t built_in, const _operand_t *operands, uint32_t count, type_t result)
        {
            type_t typed[_MAXIMUM_ARITY] = {};
            for (uint32_t index = 0; index < count && index < _MAXIMUM_ARITY; index++)
            {
                typed[index] = operands[index].type;
            }
            _held_to_form(checker, built_in, TYPE_NONE, {.data = typed, .count = count < _MAXIMUM_ARITY ? count : _MAXIMUM_ARITY}, result);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _built_in_call(_checker_t *checker, const _context_t &context, built_in_t built_in, uint32_t arguments, source::range_t call)
        {
            _record_resolution(context, arguments, resolution_t::built_in_call);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _operand_t operands[_MAXIMUM_ARITY] = {};
            uint32_t nodes[_MAXIMUM_ARITY] = {};
            bool failed = false;
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, index);
                _operand_t operand = _argument(checker, context, argument, TYPE_NONE);
                failed = failed || same(operand.type, TYPE_ERROR);
                if (index < _MAXIMUM_ARITY)
                {
                    operands[index] = operand;
                    // A marked argument's value is its inner node, where an adaptation is recorded.
                    syntax::node_kind_t kind = _kind(context, argument);
                    nodes[index] = kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument ? syntax::child(context.tree, argument, 0) : argument;
                }
            }
            if (count != _arity(built_in))
            {
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            // A type parameter's argument (14, plans/006-abstraction 03 R2): `numeric` gives `min`, `max`, `clamp` and
            // `abs`, every argument of the one parameter's type or a constant given to it (R4); no constraint gives any
            // other built-in. Nothing folds.
            type_t parameter = TYPE_NONE;
            for (uint32_t index = 0; index < count && index < _MAXIMUM_ARITY; index++)
            {
                parameter = mentions_parameter(&checker->model->types, operands[index].type) ? operands[index].type : parameter;
            }
            if (!same(parameter, TYPE_NONE))
            {
                bool numeric = built_in == built_in_t::min || built_in == built_in_t::max || built_in == built_in_t::clamp || built_in == built_in_t::abs;
                if (!numeric || !is_parameter(&checker->model->types, parameter))
                {
                    _no_constraint_allows(checker, call, "of the built-in functions, a type parameter is given to `min`, `max`, `clamp` and `abs` alone, under `numeric`");
                    return ERROR_OPERAND;
                }
                if (!_parameter_allows(checker, parameter, CONSTRAINT_NUMERIC, call))
                {
                    return ERROR_OPERAND;
                }
                for (uint32_t index = 0; index < count && index < _MAXIMUM_ARITY; index++)
                {
                    uint32_t argument = syntax::child(context.tree, arguments, index);
                    if (is_untyped(&checker->model->types, operands[index].type))
                    {
                        if (_adapt(checker, context, nodes[index], _range(context, argument), &operands[index], parameter) != _adapted_t::adapted)
                        {
                            return ERROR_OPERAND;
                        }
                    }
                    else if (!same(operands[index].type, parameter))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0301, call);
                        return ERROR_OPERAND;
                    }
                }
                _record(context, arguments, parameter, {0});
                return {.type = parameter, .value = {0}};
            }
            // Its type recorded at its arguments, which the IR reads where a selector follows (`min(a, b).y`, AQ294).
            _operand_t result = is_math_function(built_in) ? _math_value(checker, context, built_in, operands, nodes) : _built_in_value(checker, context, built_in, operands, nodes, call);
            if (!same(result.type, TYPE_ERROR) && !same(result.type, TYPE_NONE))
            {
                _record(context, arguments, result.type, result.value);
                _call_held_to_form(checker, built_in, operands, count, result.type);
            }
            return result;
        }

        // ---- the deliberate conversions -----------------------------------------------------------------------------

        // `saturating_convert[T](x)`, `wrapping_convert[T](x)` and `bit_cast[T](x)` (03 "Deliberate conversions"): each
        // takes its target as a type argument, and covers only the conversions its table names (E0310, E0318).
        PYCO_SCRIPT_NOINLINE static _operand_t _deliberate_value(_checker_t *checker, const _context_t &context, built_in_t built_in, type_t target, uint32_t value_node, _operand_t operand, source::range_t call);

        // Its result, recorded at its arguments, which the IR reads where a step follows (`bit_cast[words](line)[0]`,
        // AQ612), and held to its form (R21, AQ606), each as any built-in call's is; out of line as
        // `_call_held_to_form` is. An untyped constant takes no form, having no type of its own.
        PYCO_SCRIPT_NOINLINE static _operand_t _deliberate_held(_checker_t *checker, const _context_t &context, built_in_t built_in, type_t target, type_t from, uint32_t arguments, _operand_t result)
        {
            if (same(result.type, TYPE_ERROR))
            {
                return result;
            }
            _record(context, arguments, result.type, result.value);
            if (!is_untyped(&checker->model->types, from))
            {
                _held_to_form(checker, built_in, target, {.data = &from, .count = 1}, result.type);
            }
            return result;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _deliberate(_checker_t *checker, const _context_t &context, built_in_t built_in, uint32_t bracket, uint32_t arguments, source::range_t written, source::range_t call)
        {
            _record_resolution(context, bracket, resolution_t::type_argument);
            _record_resolution(context, arguments, resolution_t::built_in_call);
            if (syntax::child_count(context.tree, bracket) != 1)
            {
                // A wrong number of type arguments is 14's E1405, at the name with its arguments (03 R13, AQ452).
                diagnostics::report(checker->diagnostics, code_t::e1405, written);
                for (uint32_t index = 0; index < syntax::child_count(context.tree, arguments); index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                return ERROR_OPERAND;
            }
            type_t target = _resolve_type(checker, context, syntax::child(context.tree, bracket, 0));
            uint32_t count = syntax::child_count(context.tree, arguments);
            if (count != 1)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            uint32_t argument = syntax::child(context.tree, arguments, 0);
            uint32_t value_node = _kind(context, argument) == syntax::node_kind_t::mutable_argument || _kind(context, argument) == syntax::node_kind_t::reference_argument ? syntax::child(context.tree, argument, 0) : argument;
            _operand_t operand = _argument(checker, context, argument, TYPE_NONE);
            operand = _settled(checker, context, value_node, operand); // what waits takes its default first (AQ685)
            if (same(operand.type, TYPE_ERROR) || same(target, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            return _deliberate_held(checker, context, built_in, target, operand.type, arguments, _deliberate_value(checker, context, built_in, target, value_node, operand, call));
        }

        // A deliberate conversion of its checked argument to `target`.
        static _operand_t _deliberate_value(_checker_t *checker, const _context_t &context, built_in_t built_in, type_t target, uint32_t value_node, _operand_t operand, source::range_t call)
        {
            source::range_t value_range = _range(context, value_node);
            uint64_t bits = 0;
            if (built_in != built_in_t::checked_convert && (is_parameter(&checker->model->types, target) || is_parameter(&checker->model->types, operand.type)))
            {
                _parameter_converted(checker, call); // `checked_convert`'s is `T(x)`'s, below
                return ERROR_OPERAND;
            }
            // A constant given to a distinct type takes its base's type first, as in `T(x)` (R30).
            if (!_constant_to_distinct(checker, context, value_node, target, &operand))
            {
                return ERROR_OPERAND;
            }
            if (built_in == built_in_t::checked_convert)
            {
                // `T(x)` as a `?T`, and `none` where `T(x)` would trap (03): checked as `T(x)` is, a constant's trap
                // `none` (005/04 R7).
                bool trapped = false;
                _operand_t converted = _convert(checker, target, operand, value_range, call, &trapped);
                type_t optional = same(converted.type, TYPE_ERROR) ? TYPE_ERROR : _optional_type(checker, target);
                if (same(optional, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                if (trapped)
                {
                    return {.type = optional, .value = _none_value(checker, optional)};
                }
                if (converted.value._value == 0)
                {
                    return {.type = optional, .value = {0}};
                }
                const value_t members[] = {converted.value, _typed_value(checker, TYPE_BOOL, 1)};
                return {.type = optional, .value = _structure_value(checker, optional, {.data = members, .count = 2})};
            }
            // A distinct type at either end converts only where `T(x)` would: to or from its base, at no cost, any
            // other pairing E0310 (005/02 R4).
            if (is_distinct(&checker->model->types, target) || is_distinct(&checker->model->types, operand.type))
            {
                return _convert_distinct(checker, target, operand, call);
            }
            if (is_enumeration(&checker->model->types, target) || is_enumeration(&checker->model->types, operand.type) || is_handle(&checker->model->types, target) || is_handle(&checker->model->types, operand.type))
            {
                // An enum converts by `T(x)` alone, where no case is lost (005/03 R3).
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            if (built_in == built_in_t::bit_cast)
            {
                // A target or an operand that is no scalar is E0318, as its row and 03 say: a vector, a struct, a
                // string, an array, a fixed array, a map, an optional or a result (AQ279: E0310 since 005/01); an
                // enum's is E0310, above, and a scalar's that no size pairs, `bool`'s, E0310 below.
                if (!is_scalar(&checker->model->types, target) || !(is_scalar(&checker->model->types, operand.type) || is_untyped(&checker->model->types, operand.type)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0318, call);
                    return ERROR_OPERAND;
                }
                // An untyped constant takes its default type first, so `bit_cast[uint32](1.0)` reads a float's bits.
                type_t default_type = same(operand.type, TYPE_UNTYPED_FLOAT) ? TYPE_FLOAT32 : TYPE_INT32;
                if (_adapt(checker, context, value_node, value_range, &operand, default_type) != _adapted_t::adapted)
                {
                    return ERROR_OPERAND;
                }
                if (!is_numeric(&checker->model->types, target) || !is_numeric(&checker->model->types, operand.type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0310, call);
                    return ERROR_OPERAND;
                }
                if (bit_width(&checker->model->types, target) != bit_width(&checker->model->types, operand.type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0318, call);
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return {.type = target, .value = {0}};
                }
                return {.type = target, .value = _typed_value(checker, target, _fold_bit_cast(target, operand.type, _constant(checker, operand.value).bits))};
            }
            if (built_in == built_in_t::wrapping_convert)
            {
                // Between integer types alone: an untyped integer's own low bits, however large it is.
                if (!is_integer(&checker->model->types, target) || !(is_integer(&checker->model->types, operand.type) || same(operand.type, TYPE_UNTYPED_INTEGER)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0310, call);
                    return ERROR_OPERAND;
                }
                if (operand.value._value == 0)
                {
                    return {.type = target, .value = {0}};
                }
                const constant_t constant = _constant(checker, operand.value);
                bits = same(constant.type, TYPE_UNTYPED_INTEGER) ? _fold_wrapping_convert(target, TYPE_UINT64, core::low_bits(constant.integer)) : _fold_wrapping_convert(target, constant.type, constant.bits);
                return {.type = target, .value = _typed_value(checker, target, bits)};
            }
            // saturating_convert: to an integer type from an integer or a float, or float64 to float32.
            bool covered = is_integer(&checker->model->types, target) ? (is_numeric(&checker->model->types, operand.type) || is_untyped(&checker->model->types, operand.type)) : (same(target, TYPE_FLOAT32) && (same(operand.type, TYPE_FLOAT64) || same(operand.type, TYPE_UNTYPED_FLOAT)));
            if (!covered)
            {
                diagnostics::report(checker->diagnostics, code_t::e0310, call);
                return ERROR_OPERAND;
            }
            if (operand.value._value == 0)
            {
                return {.type = target, .value = {0}};
            }
            const constant_t constant = _constant(checker, operand.value);
            if (same(constant.type, TYPE_UNTYPED_INTEGER))
            {
                // The exact value, clamped.
                if (!core::fits(constant.integer, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits))
                {
                    _integer_limit(checker, target, !constant.integer.negative, &bits);
                }
                return {.type = target, .value = _typed_value(checker, target, bits)};
            }
            if (same(constant.type, TYPE_UNTYPED_FLOAT))
            {
                const _float_detail_t detail = _float_detail(checker, operand.value);
                if (detail.decimal && is_integer(&checker->model->types, target))
                {
                    // A literal keeps its exact value (C1): truncated, then clamped.
                    core::exact_integer_t truncated = {};
                    if (!core::truncate(*detail.decimal, &truncated) || !core::fits(detail.negated ? core::negate(truncated) : truncated, bit_width(&checker->model->types, target), is_signed(&checker->model->types, target), &bits))
                    {
                        _integer_limit(checker, target, !detail.negated, &bits);
                    }
                    return {.type = target, .value = _typed_value(checker, target, bits)};
                }
                if (detail.decimal)
                {
                    // To float32: the exact value clamped to float32's finite range, then rounded once.
                    constexpr float64_t largest = 3.4028234663852886e+38;
                    float64_t wide = detail.negated ? -core::round_to_float64(*detail.decimal) : core::round_to_float64(*detail.decimal);
                    float32_t single = wide > largest ? static_cast<float32_t>(largest) : (wide < -largest ? static_cast<float32_t>(-largest) : (detail.negated ? -core::round_to_float32(*detail.decimal) : core::round_to_float32(*detail.decimal)));
                    return {.type = target, .value = _typed_value(checker, target, core::bits_of(single))};
                }
                if (!is_integer(&checker->model->types, target))
                {
                    // Anything else is a `float` first (C1), and float32 to float32 is not in the table.
                    diagnostics::report(checker->diagnostics, code_t::e0310, call);
                    return ERROR_OPERAND;
                }
                uint64_t single = 0;
                if (!_take_float(checker, operand.value, TYPE_FLOAT32, value_range, true, &single))
                {
                    return ERROR_OPERAND;
                }
                return {.type = target, .value = _typed_value(checker, target, _fold_saturating_convert(target, TYPE_FLOAT32, single))};
            }
            return {.type = target, .value = _typed_value(checker, target, _fold_saturating_convert(target, constant.type, constant.bits))};
        }

        // ---- calls of script functions (05 "Calls", D15)
        // -------------------------------------------------------------

        // Whether a written type names a type parameter (14), whose text leaves unsaid what it is in a call. A node's
        // children are made before it, so the type's nodes are those from its first leaf to itself. Its names are read
        // from the file's own table, an instance's holding its generic's nodes alone.
        static bool _names_type_parameter(_checker_t *checker, const _context_t &defined, uint32_t type_node)
        {
            uint32_t first = type_node;
            while (syntax::child_count(defined.tree, first) > 0)
            {
                first = syntax::child(defined.tree, first, 0);
            }
            for (uint32_t node = first; node <= type_node; node++)
            {
                symbol_t named = _kind(defined, node) == syntax::node_kind_t::name ? symbol_of(checker->model, defined.file, node) : symbol_t{0};
                if (named._value != 0 && _row(checker, named).kind == symbol_kind_t::type_parameter)
                {
                    return true;
                }
            }
            return false;
        }

        // E0506 at an argument, labelled at its parameter with the type it takes, as its type node writes it: an alias
        // by its own name (005/02 R5), and a type that names a type parameter with what it is here too (AQ694).
        static void _wrong_argument(_checker_t *checker, symbol_t function, uint32_t index, type_t type, type_t given, source::range_t argument)
        {
            diagnostics::report(checker->diagnostics, _mismatch_code(checker, given, type, code_t::e0506), argument);
            if (is_signature(&checker->model->types, type) || is_signature(&checker->model->types, given))
            {
                // Two function types are one only when their parameters, modes and results are (12): both spelled
                // (plans/006-abstraction 01 R11).
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("the parameter takes `")) && append_type_name(note, &checker->model->types, type) && core::append(note, core::text("`, and this is `")) &&
                               append_type_name(note, &checker->model->types, given) && core::append(note, core::text("`"));
                if (!written)
                {
                    _refused(checker);
                    return;
                }
                diagnostics::note(checker->diagnostics, core::view(note));
            }
            const symbol_row_t &row = _row(checker, function);
            if (!has_place(row))
            {
                _label_declared(checker, row, {}); // the host's, whose signature a note writes (20)
                return;
            }
            _context_t defined = _context(checker, place_of(row).file);
            // A call through a function value (12, plans/006-abstraction 01): the value's name labelled with the type
            // its function type's parameter takes, which no parameter list writes.
            if (row.kind == symbol_kind_t::parameter)
            {
                core::string_builder_t *taken = _scratch(checker);
                if (!core::append(taken, core::text("its function type's parameter takes `")) || !append_type_name(taken, &checker->model->types, type) || !core::append(taken, core::text("`")))
                {
                    _refused(checker);
                }
                diagnostics::label(checker->diagnostics, _range(defined, place_of(row).name_node), core::view(taken));
                return;
            }
            // A method's parameters follow its type's name and its own, and its receiver, parameter 0, is none of them;
            // a case's are its payload's fields (07), each declared like a parameter.
            bool method = row.kind == symbol_kind_t::method;
            uint32_t parameter = 0;
            if (row.kind == symbol_kind_t::enum_case)
            {
                parameter = place_of(_row(checker, {row.first_field + index})).node;
            }
            else
            {
                uint32_t parameters = _parameters_node(defined, place_of(row).node, method);
                parameter = syntax::child(defined.tree, parameters, method ? index - 1 : index);
            }
            uint32_t parts = syntax::child_count(defined.tree, parameter);
            uint32_t type_node = parts > 1 ? syntax::child(defined.tree, parameter, parts - 1) : 0;
            core::string_builder_t *label = _scratch(checker);
            bool written = core::append(label, core::text("this parameter takes `")) &&
                           (type_node != 0 ? core::append(label, _text(checker, _range(defined, type_node))) : append_type_name(label, &checker->model->types, type)) && core::append(label, core::text("`"));
            if (type_node != 0 && _names_type_parameter(checker, defined, type_node))
            {
                // Not where the caller's own parameter is spelled alike, `T` for `T`, which would say nothing.
                core::string_builder_t here = {.bytes = {.allocator = checker->allocator}};
                written = written && append_type_name(&here, &checker->model->types, type) &&
                          (core::equal(core::view(&here), _text(checker, _range(defined, type_node))) || (core::append(label, core::text(", here `")) && core::append(label, core::view(&here)) && core::append(label, core::text("`"))));
                core::destroy(&here);
            }
            if (!written)
            {
                _refused(checker);
            }
            diagnostics::label(checker->diagnostics, _range(defined, syntax::child(defined.tree, parameter, _past_annotations(defined, parameter))), core::view(label));
        }

        // A by-value or `&` argument: any expression of the parameter's type, an untyped constant taking it (03), and
        // no marker (E0509 and E0522, each removed by its fix).
        // Whether an argument of type `given` binds to a span parameter of type `span` (11, 005/07 R11): an array, a
        // fixed array or a span of its element, a slice of any of them included, which binds as a view of that part.
        static bool _binds_span(const type_table_t *types, type_t span, type_t given)
        {
            type_t element = span_element(types, span);
            return (is_array(types, given) && same(array_element(types, given), element)) || (is_fixed(types, given) && same(fixed_element(types, given), element)) || same(given, span);
        }

        PYCO_SCRIPT_NOINLINE static bool _value_argument(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t index, type_t type, uint32_t argument, value_t *folded = nullptr)
        {
            syntax::node_kind_t kind = _kind(context, argument);
            uint32_t inner = argument;
            if (kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument)
            {
                inner = syntax::child(context.tree, argument, 0);
                _marked_argument(checker, context, argument, kind, inner);
            }
            // A `&` span's argument is checked as a `[]T` is, so an array literal's elements take its element type.
            bool span = is_span(&checker->model->types, type);
            uint32_t span_argument = checker->current->span_argument;
            checker->current->span_argument = span ? inner : 0;
            _operand_t operand = _expression(checker, context, inner, span ? _array_type(checker, span_element(&checker->model->types, type)) : type);
            checker->current->span_argument = span_argument;
            if (same(operand.type, TYPE_ERROR) || same(type, TYPE_ERROR))
            {
                return false;
            }
            if (span)
            {
                if (!_binds_span(&checker->model->types, type, operand.type))
                {
                    _wrong_argument(checker, function, index, type, operand.type, _range(context, inner));
                    return false;
                }
                return true;
            }
            _adapted_t adapted = _adapt(checker, context, inner, _range(context, inner), &operand, type);
            if (adapted == _adapted_t::failed)
            {
                return false;
            }
            if (adapted == _adapted_t::mismatch || !same(operand.type, type))
            {
                _wrong_argument(checker, function, index, type, operand.type, _range(context, inner));
                return false;
            }
            if (folded)
            {
                *folded = operand.value;
            }
            return true;
        }

        // A checked selector's step in a path (11 "Exclusivity"): a field's index, or a vector's component's (005/08
        // R2: `v.x` and `v.r` one step); UINT32_MAX for any other selector, a swizzle's among them, which is a value.
        static uint32_t _selector_step(_checker_t *checker, const _context_t &context, uint32_t suffix)
        {
            if (core::at(&context.side->resolutions, _place(context, suffix)) == resolution_t::vector_component)
            {
                uint32_t index = 0;
                PYCO_SCRIPT_UNUSED(component_index(_text(checker, _token_range(context, _node(context, suffix).last_token)), &index));
                return index;
            }
            symbol_t field = core::at(&context.side->symbols, _place(context, suffix));
            return field._value != 0 && _row(checker, field).kind == symbol_kind_t::field ? field_index(checker->model, field) : UINT32_MAX;
        }

        // Whether a suffix is a `?.` step's selector (08).
        bool _is_step(const _context_t &context, uint32_t suffix)
        {
            return _kind(context, suffix) == syntax::node_kind_t::selector && syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) == syntax::token_kind_t::question_dot;
        }

        // The variable a path starts at (11 "Exclusivity"): a name, or a name and the field selectors and indexes after
        // it, `cells[i].height` (06 R4), and for a span's argument (`view`) a slice last, a view of that part of the
        // path (11, 005/07 R11); 0 for any other argument, which is a value of its own and overlaps nothing.
        static symbol_t _path_variable(_checker_t *checker, const _context_t &context, uint32_t node, bool view = false)
        {
            uint32_t end = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, node) : 0;
            if (_property_before(checker, context, node, end) != 0)
            {
                return {0}; // a value its host gave (20)
            }
            bool part = view && end > 1 && _kind(context, syntax::child(context.tree, node, end - 1)) == syntax::node_kind_t::slice;
            uint32_t name = path_name(context.tree, node, part ? end - 1 : end);
            symbol_t symbol = name != 0 ? _base_variable(checker, context, name) : symbol_t{0};
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            return kind == symbol_kind_t::local || kind == symbol_kind_t::parameter || kind == symbol_kind_t::loop_variable || kind == symbol_kind_t::binding || kind == symbol_kind_t::capture ? symbol : symbol_t{0};
        }

        // The variable a method's receiver starts at (02 R3): the path's postfix `node` holds before `suffixes`, each
        // selector of it a field's (06 R4: `grid[i].push(5)`); 0 for a temporary, a call's result or anything no path
        // reaches.
        static symbol_t _prefix_variable(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t suffixes)
        {
            for (uint32_t index = 1; index < suffixes; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                symbol_t field = _kind(context, suffix) == syntax::node_kind_t::selector ? core::at(&context.side->symbols, _place(context, suffix)) : symbol_t{0};
                if (_kind(context, suffix) == syntax::node_kind_t::selector && (field._value == 0 || _row(checker, field).kind != symbol_kind_t::field))
                {
                    return {0};
                }
            }
            uint32_t name = path_name(context.tree, node, suffixes);
            symbol_t symbol = name != 0 ? _base_variable(checker, context, name) : symbol_t{0};
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            return kind == symbol_kind_t::local || kind == symbol_kind_t::parameter || kind == symbol_kind_t::loop_variable || kind == symbol_kind_t::binding || kind == symbol_kind_t::capture ? symbol : symbol_t{0};
        }

        // The variable a reading method's receiver starts at: `_prefix_variable`'s, gone on through the fields of the
        // `?.` steps before the method's own, since a chain is read where it stands, one path from its variable to the
        // value (08, 11). A writing method's stays `_prefix_variable`'s: a step's result is no place to write.
        static symbol_t _receiver_variable(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t suffixes)
        {
            uint32_t first = suffixes;
            for (uint32_t index = suffixes; index > 1; index--)
            {
                uint32_t suffix = syntax::child(context.tree, node, index - 1);
                first = _is_step(context, suffix) ? index - 1 : first;
            }
            for (uint32_t index = first; index < suffixes; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                if (!_is_step(context, suffix) || _selector_step(checker, context, suffix) == UINT32_MAX)
                {
                    return {0};
                }
            }
            return _prefix_variable(checker, context, node, first);
        }

        // Whether a path's variable can be written through it: a local, or a `&mutable` parameter of the caller.
        static bool _writable(_checker_t *checker, symbol_t variable)
        {
            const symbol_row_t &row = _row(checker, variable);
            return row.kind == symbol_kind_t::local || (row.kind == symbol_kind_t::parameter && row.mode == parameter_mode_t::mutable_reference);
        }

        // A write of a capture (12, plans/006-abstraction 01 R9): E1201 at `range`, its note, and true; false for any
        // other variable, whose own code the caller reports.
        bool _capture_written(_checker_t *checker, symbol_t variable, source::range_t range)
        {
            if (variable._value == 0 || _row(checker, variable).kind != symbol_kind_t::capture)
            {
                return false;
            }
            diagnostics::report(checker->diagnostics, code_t::e1201, range);
            diagnostics::note(checker->diagnostics, core::text("an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable"));
            return true;
        }

        // A checked path's held form (11): its variable, then the field each selector after it records, as indices.
        static _held_t _held(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t variable, uint32_t serial, bool mutable_reference)
        {
            _held_t path = {.variable = variable, .first_field = checker->held_fields.count, .field_count = 0, .node = node, .serial = serial, .mutable_reference = mutable_reference, .previous = 0, .indexed = false, .written = 0};
            uint32_t count = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, node) : 0;
            for (uint32_t index = 1; index < count; index++)
            {
                // A field's index, or an element's step, every element of one array the same (11: two element accesses
                // of one array always overlap), and a span's part of one an element's (07 R25: two parts of one array
                // overlap whatever their bounds).
                uint32_t suffix = syntax::child(context.tree, node, index);
                bool element = _kind(context, suffix) == syntax::node_kind_t::bracket || _kind(context, suffix) == syntax::node_kind_t::slice;
                uint32_t step = element ? _ELEMENT_STEP : _selector_step(checker, context, suffix);
                if (!core::push(&checker->held_fields, step))
                {
                    _refused(checker);
                    break; // the path counts the steps it has, since `_overlaps` reads each
                }
                path.field_count++;
            }
            return path;
        }

        // A receiver's held form (02 R3): the path of postfix `node`'s base and its first `suffixes - 1` selectors,
        // labelled at the base.
        static _held_t _held_receiver(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t suffixes, symbol_t variable, uint32_t serial, bool mutable_reference)
        {
            uint32_t base = syntax::child(context.tree, node, 0);
            _held_t path = {.variable = variable, .first_field = checker->held_fields.count, .field_count = 0, .node = base, .serial = serial, .mutable_reference = mutable_reference, .previous = 0, .indexed = false, .written = 0};
            for (uint32_t index = 1; index < suffixes; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                uint32_t step = _kind(context, suffix) == syntax::node_kind_t::bracket ? _ELEMENT_STEP : _selector_step(checker, context, suffix);
                if (!core::push(&checker->held_fields, step))
                {
                    _refused(checker);
                    break; // the path counts the steps it has, since `_overlaps` reads each
                }
                path.field_count++;
            }
            return path;
        }

        // Whether two held paths of one variable overlap: one is a prefix of the other (11 "Exclusivity").
        static bool _overlaps(const _checker_t *checker, const _held_t &first, const _held_t &second)
        {
            uint32_t shorter = first.field_count < second.field_count ? first.field_count : second.field_count;
            for (uint32_t index = 0; index < shorter; index++)
            {
                if (core::at(&checker->held_fields, first.first_field + index) != core::at(&checker->held_fields, second.first_field + index))
                {
                    return false;
                }
            }
            return true;
        }

        // E0511 (05 and 11 "Exclusivity", AQ60), for an argument of call `serial` passing `path` by reference: a
        // `&mutable` one may overlap no path held by its own call or by a call around it, whose earlier argument it
        // would change under the callee; a `&` one no `&mutable` path of its own call. A by-value argument holds
        // nothing and is never compared. Reported at the later argument, labelled at the earliest overlap; the path is
        // held when it passes.
        static bool _exclusive(_checker_t *checker, const _context_t &context, uint32_t serial, _held_t path)
        {
            const uint32_t *last = core::find(&checker->held_last, path.variable._value);
            const _held_t *clash = nullptr;
            for (uint32_t at = last ? *last : 0; at != 0;)
            {
                const _held_t &earlier = core::at(&checker->held, at - 1);
                bool compared = path.mutable_reference || (earlier.serial == serial && earlier.mutable_reference);
                if (compared && _overlaps(checker, path, earlier))
                {
                    _held_t &met = core::at(&checker->held, at - 1);
                    clash = met.indexed ? clash : &earlier;
                    met.written = met.indexed && met.written == 0 ? path.node : met.written;
                }
                at = earlier.previous;
            }
            if (clash)
            {
                diagnostics::report(checker->diagnostics, code_t::e0511, _range(context, path.node), core::text("overlaps another argument passed by reference"));
                diagnostics::label(checker->diagnostics, _range(context, clash->node), clash->serial == serial ? core::text("passed here too") : core::text("passed by reference here, earlier in the call"));
                checker->held_fields.count = path.first_field;
                return false;
            }
            path.previous = last ? *last : 0;
            if (!core::push(&checker->held, path) || !core::insert(&checker->held_last, path.variable._value, checker->held.count))
            {
                _refused(checker);
            }
            return true;
        }

        // A reading built-in method's receiver held while its arguments are checked, as a user's method's is (11,
        // AQ640): its path a `&` argument of a call of its own, so an argument that writes it is E0511. A value holds
        // nothing, and neither does a method of no arguments. `_release` lets it go.
        static void _hold_receiver(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index)
        {
            symbol_t variable = _receiver_variable(checker, context, node, index);
            if (variable._value != 0)
            {
                uint32_t serial = ++checker->calls;
                PYCO_SCRIPT_UNUSED(_exclusive(checker, context, serial, _held_receiver(checker, context, node, index, variable, serial, false))); // a call of its own, so it meets none of its own
            }
        }

        static void _release(_checker_t *checker, uint32_t first, uint32_t first_field);
        static _operand_t _array_access(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value, source::range_t indexed);

        // A span's element, `values[i]` (11): an array's, the span held while its index is checked, and where the index
        // writes it kept for the postfix's end, which knows whether the element is read (AQ635). A name or a number
        // writes nothing.
        PYCO_SCRIPT_NOINLINE static _operand_t _span_element(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, _operand_t value, source::range_t indexed)
        {
            uint32_t suffix = syntax::child(context.tree, node, index);
            syntax::node_kind_t position = syntax::child_count(context.tree, suffix) > 0 ? _kind(context, syntax::child(context.tree, suffix, 0)) : syntax::node_kind_t::name;
            symbol_t span = position == syntax::node_kind_t::name || position == syntax::node_kind_t::integer ? symbol_t{0} : _prefix_variable(checker, context, node, index);
            if (span._value == 0)
            {
                return _array_access(checker, context, suffix, value, indexed);
            }
            uint32_t first = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            uint32_t serial = ++checker->calls;
            _held_t held = _held_receiver(checker, context, node, index, span, serial, false);
            held.indexed = true;
            PYCO_SCRIPT_UNUSED(_exclusive(checker, context, serial, held)); // a call of its own, so it meets none of its own
            _operand_t element = _array_access(checker, context, suffix, value, indexed);
            uint32_t written = checker->held.count > first ? core::at(&checker->held, first).written : 0;
            _release(checker, first, first_field);
            checker->current->index_wrote = written;
            return element;
        }

        // Postfix `node` checked, whose span's element's index writes the span at `written` (11, AQ635): E0511 there
        // when the element, or a part of it, is read, since a span has no storage to keep it as it was, where an
        // array's index reads the element it had. Not when its place is taken, which an array finds after its index as
        // well: a target's, a reference argument's (`in_place`), or a method's receiver, through the fields of the `?.`
        // steps before it (AQ626).
        PYCO_SCRIPT_NOINLINE static _operand_t _index_wrote(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t written, bool in_place, _operand_t value)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t at = 2; // the suffix after the span's index, its name's first
            for (; at < count; at++)
            {
                uint32_t suffix = syntax::child(context.tree, node, at);
                bool part = _kind(context, suffix) == syntax::node_kind_t::bracket || _kind(context, suffix) == syntax::node_kind_t::slice;
                bool plain = _kind(context, suffix) == syntax::node_kind_t::selector && syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) == syntax::token_kind_t::dot;
                if (!part && !(plain && _selector_step(checker, context, suffix) != UINT32_MAX))
                {
                    break;
                }
            }
            uint32_t method = at;
            while (method + 1 < count && _is_step(context, syntax::child(context.tree, node, method)) && _kind(context, syntax::child(context.tree, node, method + 1)) != syntax::node_kind_t::arguments)
            {
                method++; // a field's step before the method's own
            }
            bool receiver = method + 1 < count && _kind(context, syntax::child(context.tree, node, method + 1)) == syntax::node_kind_t::arguments;
            in_place = receiver || (in_place && at == count);
            if (in_place)
            {
                return value;
            }
            diagnostics::report(checker->diagnostics, code_t::e0511, _range(context, written), core::text("writes the span whose element its index reads"));
            diagnostics::label(checker->diagnostics, _range(context, syntax::child(context.tree, node, 0)), core::text("the element read here is found once its index is evaluated"));
            return ERROR_OPERAND;
        }

        // A call's held paths, from `first` on, let go once its arguments are checked: each variable's chain back to
        // what it held before.
        static void _release(_checker_t *checker, uint32_t first, uint32_t first_field)
        {
            for (uint32_t at = checker->held.count; at > first; at--)
            {
                const _held_t &path = core::at(&checker->held, at - 1);
                if (path.previous != 0)
                {
                    if (!core::insert(&checker->held_last, path.variable._value, path.previous))
                    {
                        _refused(checker);
                    }
                }
                else
                {
                    core::remove(&checker->held_last, path.variable._value);
                }
            }
            checker->held.count = first;
            checker->held_fields.count = first_field;
        }

        // Whether a `&mutable` argument, checked, is a property's value or a part of it (20): E2002, reported at it.
        static bool _property_argument(_checker_t *checker, const _context_t &context, uint32_t inner)
        {
            uint32_t property = _property_before(checker, context, inner, _kind(context, inner) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, inner) : 0);
            if (property != 0)
            {
                _property_lent(checker, context, inner, property, _range(context, inner));
            }
            return property != 0;
        }

        // A writing method's receiver, the postfix before the selector at `index` of `node`, that can't be written
        // (R2): E2002 where a property gave it, E1201 for a capture's, else E0609.
        static void _receiver_refused(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, symbol_t variable)
        {
            source::range_t receiver = index > 1 ? _through(context, node, index - 1) : _range(context, syntax::child(context.tree, node, 0));
            uint32_t property = _property_before(checker, context, node, index);
            if (property != 0)
            {
                _property_lent(checker, context, node, property, receiver);
            }
            else if (!_capture_written(checker, variable, receiver))
            {
                diagnostics::report(checker->diagnostics, code_t::e0609, receiver);
            }
        }

        // A `&mutable` argument: `&mutable variable`, or a field of one, a path (E0508 without the marker, E0522 for a
        // bare `&`), the variable a local or a `&mutable` parameter of the caller (E0510 for anything else), of the
        // parameter's type exactly.
        PYCO_SCRIPT_NOINLINE static bool _mutable_argument(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t index, type_t type, uint32_t argument, uint32_t serial, type_t *passed_out = nullptr)
        {
            syntax::node_kind_t kind = _kind(context, argument);
            uint32_t inner = kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument ? syntax::child(context.tree, argument, 0) : argument;
            if (_kind(context, inner) == syntax::node_kind_t::name && _lookup(checker, context, _name(context, inner))._value == 0)
            {
                _undefined(checker, context, inner);
                return false;
            }
            symbol_t variable = _path_variable(checker, context, inner, is_span(&checker->model->types, type));
            if (variable._value == 0 || !_writable(checker, variable))
            {
                _operand_t operand = _expression(checker, context, inner, TYPE_NONE);
                if (!same(operand.type, TYPE_ERROR) && _property_argument(checker, context, inner))
                {
                    return false;
                }
                if (!same(operand.type, TYPE_ERROR) && !_capture_written(checker, variable, _range(context, inner)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0510, _range(context, inner));
                }
                return false;
            }
            if (kind == syntax::node_kind_t::reference_argument)
            {
                source::range_t marker = _token_range(context, _node(context, argument).first_token);
                diagnostics::report(checker->diagnostics, code_t::e0522, marker);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("the parameter is `&mutable`"));
                diagnostics::edit(checker->diagnostics, {.start = marker.end, .end = marker.end}, core::text("mutable "));
            }
            else if (kind != syntax::node_kind_t::mutable_argument)
            {
                source::range_t written = _range(context, argument);
                diagnostics::report(checker->diagnostics, code_t::e0508, written);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("mark it"));
                diagnostics::edit(checker->diagnostics, {.start = written.start, .end = written.start}, core::text("&mutable "));
            }
            type_t passed = TYPE_ERROR;
            if (_kind(context, inner) == syntax::node_kind_t::name)
            {
                // Its operand's type, the error type where a constant may not name it (E0209), so the call is in error
                // too: the row's type let the constant's run go on behind the report (AQ600).
                passed = _symbol_operand(checker, context, inner, variable).type;
            }
            else
            {
                uint32_t span_argument = checker->current->span_argument;
                checker->current->span_argument = is_span(&checker->model->types, type) ? inner : 0;
                checker->current->in_place = inner;
                passed = _expression(checker, context, inner, TYPE_NONE).type;
                checker->current->span_argument = span_argument;
                if (!same(passed, TYPE_ERROR) && _property_argument(checker, context, inner))
                {
                    return false;
                }
                // `&mutable v.xy` passes no place: a swizzle is a value (005/08 R5).
                for (uint32_t at = 1; at < syntax::child_count(context.tree, inner) && !same(passed, TYPE_ERROR); at++)
                {
                    if (core::at(&context.side->resolutions, _place(context, syntax::child(context.tree, inner, at))) == resolution_t::vector_swizzle)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0510, _range(context, inner));
                        return false;
                    }
                }
                // `&mutable scores[key]` passes no place: the index reads a copy (005/07 R4).
                if (!same(passed, TYPE_ERROR) && _map_index_suffix(checker, context, inner, syntax::child_count(context.tree, inner)) != 0)
                {
                    _written_through_map(checker, _range(context, inner));
                    return false;
                }
            }
            _wrote_in_place(checker, context, inner, variable);
            if (same(passed, TYPE_ERROR) || same(type, TYPE_ERROR))
            {
                return false;
            }
            // A generic's call (14, plans/006-abstraction 03 R5) takes the type to bind its parameters with, and holds
            // it to the signature once they are bound.
            if (passed_out == nullptr && !same(passed, type) && !(is_span(&checker->model->types, type) && _binds_span(&checker->model->types, type, passed)))
            {
                _wrong_argument(checker, function, index, type, passed, _range(context, inner));
                return false;
            }
            if (passed_out != nullptr)
            {
                *passed_out = passed;
            }
            _record(context, inner, passed, {0});
            return _exclusive(checker, context, serial, _held(checker, context, inner, variable, serial, true));
        }

        // A method call's receiver (02 R3): the path a postfix's base and its selectors before the method's make, held
        // for the call as a `&mutable` argument for a mutable method and a `&` one for a plain method. Its variable is
        // 0 for a temporary, which holds nothing.
        struct _receiver_path_t
        {
            uint32_t node;     // the postfix
            uint32_t suffixes; // the method's selector's place in it
            symbol_t variable;
            bool mutable_reference;
        };

        // The arguments of a call of a script function or method (05 "Calls", D15): their count (E0505, labelled at the
        // definition), each one's type (E0506, labelled at the parameter) and mode, and the call's result: one type, or
        // a `results` type for none or several, which only a statement, a discard, a destructuring or a forwarding
        // `return` takes (E0514). A method's receiver is its parameter 0, held before the arguments.
        PYCO_SCRIPT_NOINLINE static _operand_t _arguments_of(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t arguments, source::range_t call, const _receiver_path_t *receiver)
        {
            const symbol_row_t row = _row(checker, function);
            uint32_t count = syntax::child_count(context.tree, arguments);
            const type_table_t *types = &checker->model->types;
            // An interface member's signature has no receiver (13): its value is held, and its arguments are its all.
            uint32_t skipped = receiver && row.kind != symbol_kind_t::member ? 1 : 0;
            bool known = !same(row.type, TYPE_ERROR) && !(row.flags & SYMBOL_ERRONEOUS);
            if (!known || count + skipped != parameter_count(types, row.type))
            {
                // Each argument checked as a value, its marker whatever its parameter would have wanted.
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t argument = syntax::child(context.tree, arguments, index);
                    syntax::node_kind_t kind = _kind(context, argument);
                    bool marked = kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument;
                    if (kind != syntax::node_kind_t::named_argument)
                    {
                        _expression(checker, context, marked ? syntax::child(context.tree, argument, 0) : argument, TYPE_NONE);
                    }
                }
                if (known)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0505, call);
                    _label_declared(checker, row, core::text("defined here"));
                }
                return ERROR_OPERAND;
            }
            uint32_t serial = ++checker->calls;
            uint32_t first_held = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            bool failed = false;
            if (receiver && receiver->variable._value != 0)
            {
                failed = !_exclusive(checker, context, serial, _held_receiver(checker, context, receiver->node, receiver->suffixes, receiver->variable, serial, receiver->mutable_reference));
            }
            for (uint32_t written = 0; written < count; written++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, written);
                uint32_t index = written + skipped;
                type_t type = parameter_type(types, row.type, index);
                parameter_mode_t mode = parameter_mode(types, row.type, index);
                if (_kind(context, argument) == syntax::node_kind_t::named_argument)
                {
                    failed = true; // E0517, the parser's
                    continue;
                }
                checker->current->in_place = mode == parameter_mode_t::reference ? argument : 0;
                bool passed = mode == parameter_mode_t::mutable_reference ? _mutable_argument(checker, context, function, index, type, argument, serial) : _value_argument(checker, context, function, index, type, argument);
                symbol_t variable = mode == parameter_mode_t::reference && passed ? _path_variable(checker, context, argument, is_span(types, type)) : symbol_t{0};
                if (variable._value != 0)
                {
                    passed = _exclusive(checker, context, serial, _held(checker, context, argument, variable, serial, false));
                }
                failed = failed || !passed;
            }
            _release(checker, first_held, first_field);
            if (failed)
            {
                return ERROR_OPERAND;
            }
            return {.type = result_type(types, row.type), .value = {0}};
        }

        // ---- a generic's call (14, plans/006-abstraction 03 R5, R6)
        // ---------------------------------------------------

        static bool _ordered(const type_table_t *types, type_t type);
        static bool _built_in_form(_checker_t *checker, built_in_t built_in, type_t argument, core::view_t<const type_t> parameters, type_t *result);

        // Whether a type argument meets one type parameter's constraints (14, R6), E1403 at `range` where it does not,
        // naming what is missing. A type parameter given as the argument, a generic's call inside another's body, meets
        // what its own constraints give; a span or a function type is no type argument (E1103, R6).
        bool _meets_constraints(_checker_t *checker, const _context_t &context, type_t argument, symbol_t parameter, source::range_t range)
        {
            const type_table_t *types = &checker->model->types;
            const symbol_row_t row = _row(checker, parameter); // a copy: the argument completed below may move the rows (AQ565)
            if (is_span(types, argument) || is_signature(types, argument))
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, range);
                diagnostics::note(checker->diagnostics, core::text("a type argument may be stored, and a span or a function value can't be"));
                return false;
            }
            // What each constraint reads of the argument, its instances' fields, defaults and methods, made first
            // (AQ475); one in a cycle is the cycle's E0210, quietly met here.
            if (row.constraints != 0 && !is_parameter(types, argument) && !_instances_completed(checker, argument))
            {
                return !checker->refused;
            }
            for (uint32_t bit = 0; bit < CONSTRAINT_COUNT; bit++)
            {
                uint32_t needed = 1u << bit;
                if (!(row.constraints & needed))
                {
                    continue;
                }
                bool met = false;
                type_t scalar = operand_representation(types, argument);
                if (is_parameter(types, argument))
                {
                    met = _parameter_has(checker, argument, needed);
                }
                else if (needed == CONSTRAINT_COMPARABLE)
                {
                    met = _has_equality(checker, argument);
                }
                else if (needed == CONSTRAINT_ORDERED)
                {
                    met = _ordered(types, argument);
                }
                else if (needed == CONSTRAINT_NUMERIC)
                {
                    met = is_numeric(types, scalar);
                }
                else if (needed == CONSTRAINT_INTEGER)
                {
                    met = is_integer(types, scalar);
                }
                else if (needed == CONSTRAINT_HASHABLE)
                {
                    met = _is_hashable(checker, argument);
                }
                else if (needed == CONSTRAINT_DEFAULTED)
                {
                    met = !_lacks_default(checker, argument);
                }
                else
                {
                    met = _has_text_form(checker, argument); // a text form's: R20's routine, a parameter in it asked for `printable` (R15, AQ450)
                }
                if (!met)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1403, range);
                    core::string_builder_t *note = _scratch(checker);
                    bool written = is_parameter(types, argument)
                                       ? core::append(note, core::text("the type parameter given here has no `")) && core::append(note, constraint_name(needed)) && core::append(note, core::text("` constraint, which the call asks for"))
                                       : core::append(note, core::text("`")) && append_type_name(note, types, argument) && core::append(note, core::text("` is not `")) && core::append(note, constraint_name(needed)) &&
                                             core::append(note, core::text("`, which `")) && core::append(note, core::text_of(checker->interner, row.name)) && core::append(note, core::text("` asks for"));
                    if (!written)
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    return false;
                }
            }
            for (uint32_t at = row.first_field; at < row.first_field + row.field_count; at++)
            {
                type_t interface = checker->model->constraint_interfaces.data[at];
                if (is_parameter(types, argument))
                {
                    if (!_parameter_has_interface(checker, argument, interface))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e1403, range);
                        diagnostics::note(checker->diagnostics, core::text("the type parameter given here has no such interface constraint"));
                        return false;
                    }
                    continue;
                }
                // An interface type meets an interface constraint by its members (U2); a distinct type over the
                // constraint's own interface does not (02 R21); any other type by its visible methods (13, 17).
                if (same(argument, interface))
                {
                    continue;
                }
                if (is_distinct(types, argument) && same(representation(types, argument), interface))
                {
                    diagnostics::report(checker->diagnostics, code_t::e1403, range);
                    diagnostics::note(checker->diagnostics, core::text("a distinct type of an interface meets no constraint that is its own base: its conversion to the base gives one"));
                    return false;
                }
                if (!_satisfies(checker, context, range, argument, interface, code_t::e1403))
                {
                    return false;
                }
            }
            return true;
        }

        // Whether an argument takes its type from where it goes, so it is checked once the parameters it meets are
        // bound (R5): `none`, an empty `[]` or `[:]`, a built-in function's name. An inline function is written with
        // its whole signature (12), so it is a typed argument, matched by it as a named function is (AQ449).
        static bool _needs_expected(_checker_t *checker, const _context_t &context, uint32_t argument)
        {
            syntax::node_kind_t kind = _kind(context, argument);
            if (kind == syntax::node_kind_t::none)
            {
                return true;
            }
            if ((kind == syntax::node_kind_t::array_literal || kind == syntax::node_kind_t::map_literal) && syntax::child_count(context.tree, argument) == 0)
            {
                return true;
            }
            if (kind == syntax::node_kind_t::name)
            {
                symbol_t found = _meaning(checker, _lookup(checker, context, _name(context, argument)));
                return found._value != 0 && _row(checker, found).kind == symbol_kind_t::built_in_function;
            }
            return false;
        }

        // E1401 at `range` for the generic's parameter `place` (14): no argument's type gives it, so its fix writes the
        // type arguments after the name, each its parameter's name for the program to fill in (R5, R17), a `manual`
        // fix, since the compiler cannot know the types it could not infer (R18).
        void _not_inferred(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t place, uint32_t callee_node, source::range_t range)
        {
            const symbol_row_t &row = _row(checker, generic);
            diagnostics::report(checker->diagnostics, code_t::e1401, range, core::text_of(checker->interner, _row(checker, {row.first_field + place}).name));
            diagnostics::note(checker->diagnostics, core::text("no argument's type gives it, so the type arguments are written after the function's name"));
            core::string_builder_t *written = _scratch(checker);
            bool kept = core::append(written, core::text("["));
            for (uint32_t parameter = 0; parameter < row.field_count && kept; parameter++)
            {
                kept = (parameter == 0 || core::append(written, core::text(", "))) && core::append(written, core::text_of(checker->interner, _row(checker, {row.first_field + parameter}).name));
            }
            if (!kept || !core::append(written, core::text("]")))
            {
                _refused(checker);
                return;
            }
            source::location_t end = _range(context, callee_node).end;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("write the type arguments"));
            diagnostics::edit(checker->diagnostics, {.start = end, .end = end}, core::view(written));
        }


        // A generic function named as a value (14, plans/006-abstraction 03 R17): with its type arguments written,
        // `largest[int]`, its instance's function value, asked for where it is named, E1405 and E1403 at the written
        // arguments as at a call; bare, E1401 with its fix, since no expected function type infers them in this
        // version.
        PYCO_SCRIPT_NOINLINE static _operand_t _generic_value(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t generic, uint32_t callee_index, uint32_t callee_node, uint32_t *next)
        {
            const symbol_row_t row = _row(checker, generic);
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t bracket = callee_index < count ? syntax::child(context.tree, node, callee_index) : 0;
            *next = callee_index;
            if (bracket == 0 || _kind(context, bracket) != syntax::node_kind_t::bracket)
            {
                _not_inferred(checker, context, generic, 0, callee_node, _range(context, callee_node));
                return ERROR_OPERAND;
            }
            *next = callee_index + 1;
            _record_resolution(context, bracket, resolution_t::type_argument);
            if (syntax::child_count(context.tree, bracket) != row.field_count)
            {
                diagnostics::report(checker->diagnostics, code_t::e1405, _span(_range(context, callee_node), _range(context, bracket))); // the name with its arguments, as 14 has it (AQ452)
                return ERROR_OPERAND;
            }
            core::array_t<type_t> bound = {.allocator = checker->allocator};
            bool failed = !core::resize(&bound, row.field_count);
            if (failed)
            {
                _refused(checker);
            }
            for (uint32_t place = 0; place < row.field_count && !failed; place++)
            {
                uint32_t written = syntax::child(context.tree, bracket, place);
                bound.data[place] = _resolve_type(checker, context, written);
                failed = same(bound.data[place], TYPE_ERROR) || !_meets_constraints(checker, context, bound.data[place], {row.first_field + place}, _range(context, written));
            }
            bool abstract = false;
            for (uint32_t place = 0; place < row.field_count && !failed; place++)
            {
                abstract = abstract || mentions_parameter(&checker->model->types, bound.data[place]);
            }
            _operand_t result = ERROR_OPERAND;
            if (!failed && !abstract)
            {
                symbol_t instance = {0};
                if (_instance_of(checker, _span(_range(context, callee_node), _range(context, bracket)), generic, {.data = bound.data, .count = bound.count}, &instance))
                {
                    result = _symbol_operand(checker, context, callee_node, instance, TYPE_NONE);
                }
            }
            else if (!failed)
            {
                // Inside another generic's body, with that one's parameters: its signature with them, no instance.
                type_t signature = TYPE_ERROR;
                if (_substitute(checker, generic, {.data = bound.data, .count = bound.count}, row.type, &signature))
                {
                    result = {.type = signature, .value = {0}};
                }
                else
                {
                    _refused(checker);
                }
            }
            core::destroy(&bound);
            return result;
        }

        // A generic function's call (14, R5): its type arguments written, all or none (E1405), or inferred from the
        // arguments, each argument checked once. Typed arguments first, matched by shape and exactly (E1402 at one
        // that disagrees); then each that takes its type from where it goes, a built-in's form chosen from what is
        // bound (01 R21); untyped constants last, a parameter they alone give their kind's default type. A parameter
        // left unbound is E1401; a type argument that does not meet a constraint E1403 at the first argument it was
        // inferred from (R6). Its instance, where no argument is itself a parameter, is recorded at the callee.
        PYCO_SCRIPT_NOINLINE static _operand_t _generic_call(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t generic, uint32_t callee_index, uint32_t callee_node, uint32_t *next)
        {
            const symbol_row_t row = _row(checker, generic);
            uint32_t at = callee_index;
            uint32_t suffix = syntax::child(context.tree, node, at);
            uint32_t written_types = 0;
            if (_kind(context, suffix) == syntax::node_kind_t::bracket)
            {
                written_types = suffix;
                suffix = syntax::child(context.tree, node, ++at);
            }
            *next = at + 1;
            uint32_t arguments = suffix;
            source::range_t call = _through(context, node, at);
            _record_resolution(context, arguments, resolution_t::call);
            uint32_t count = syntax::child_count(context.tree, arguments);
            uint32_t parameters = row.field_count;
            const type_table_t *types = &checker->model->types;
            bool known = !same(row.type, TYPE_ERROR) && !(row.flags & SYMBOL_ERRONEOUS);
            uint32_t wanted = known ? parameter_count(types, row.type) : 0;
            core::array_t<type_t> bound = {.allocator = checker->allocator};
            core::array_t<uint32_t> origins = {.allocator = checker->allocator};
            core::array_t<_operand_t> operands = {.allocator = checker->allocator};
            core::array_t<uint32_t> inners = {.allocator = checker->allocator};
            core::array_t<uint8_t> states = {.allocator = checker->allocator}; // 0 done, 1 a value, 2 an untyped constant, 3 `&mutable`, 4 waiting
            bool failed = !core::resize(&bound, parameters) || !core::resize(&origins, parameters) || !core::resize(&operands, count) || !core::resize(&inners, count) || !core::resize(&states, count);
            if (failed)
            {
                _refused(checker);
            }
            if (!failed && written_types != 0)
            {
                _record_resolution(context, written_types, resolution_t::type_argument);
                if (syntax::child_count(context.tree, written_types) != parameters)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1405, _span(_range(context, callee_node), _range(context, written_types))); // the name with its arguments (AQ452)
                    failed = true;
                }
                for (uint32_t index = 0; index < parameters && !failed; index++)
                {
                    uint32_t written = syntax::child(context.tree, written_types, index);
                    bound.data[index] = _resolve_type(checker, context, written);
                    origins.data[index] = written;
                    failed = same(bound.data[index], TYPE_ERROR);
                }
            }
            if (failed || !known || count != wanted)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t argument = syntax::child(context.tree, arguments, index);
                    syntax::node_kind_t kind = _kind(context, argument);
                    bool marked = kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument;
                    if (kind != syntax::node_kind_t::named_argument)
                    {
                        _expression(checker, context, marked ? syntax::child(context.tree, argument, 0) : argument, TYPE_NONE);
                    }
                }
                if (!failed && known)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0505, call);
                    diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(row).file), place_of(row).name_node), core::text("defined here"));
                }
                core::destroy(&bound);
                core::destroy(&origins);
                core::destroy(&operands);
                core::destroy(&inners);
                core::destroy(&states);
                return ERROR_OPERAND;
            }
            uint32_t serial = ++checker->calls;
            uint32_t first_held = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            // Binds a parameter by an argument's type, E1402 where one bound before disagrees.
            auto bind = [&](uint32_t index, type_t pattern, type_t actual, uint32_t argument) {
                _inference_t inference = {.generic = generic, .bound = bound.data, .origins = origins.data, .count = parameters, .argument = argument, .place = 0, .here = TYPE_NONE};
                if (!_match(checker, &inference, pattern, actual))
                {
                    const symbol_row_t &named = _row(checker, {row.first_field + inference.place});
                    diagnostics::report(checker->diagnostics, code_t::e1402, _range(context, argument), core::text_of(checker->interner, named.name));
                    core::string_builder_t *note = _scratch(checker);
                    // Type arguments are written all or none, so the one before was written where any is (AQ694).
                    bool written = core::append(note, written_types != 0 ? core::text("written as `") : core::text("inferred as `")) && append_type_name(note, types, bound.data[inference.place]) &&
                                   core::append(note, written_types != 0 ? core::text("`, and inferred as `") : core::text("` before, and as `")) &&
                                   append_type_name(note, types, inference.here) && core::append(note, core::text("` here"));
                    if (!written)
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    failed = true;
                }
                PYCO_SCRIPT_UNUSED(index);
            };
            // Typed arguments, and each one whose parameter's type is known whole, the ordinary way.
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, index);
                type_t pattern = parameter_type(types, row.type, index);
                parameter_mode_t mode = parameter_mode(types, row.type, index);
                if (_kind(context, argument) == syntax::node_kind_t::named_argument)
                {
                    failed = true; // E0517, the parser's
                    continue;
                }
                type_t substituted = TYPE_ERROR;
                if (!_substitute(checker, generic, {.data = bound.data, .count = bound.count}, pattern, &substituted))
                {
                    _refused(checker);
                    break;
                }
                // A parameter whose written type names no type parameter is checked the ordinary way; one that names
                // one is matched, even once bound, so a disagreement is E1402's and never E0506's.
                if (!mentions_parameter(types, pattern))
                {
                    checker->current->in_place = mode == parameter_mode_t::reference ? argument : 0;
                    bool passed = mode == parameter_mode_t::mutable_reference ? _mutable_argument(checker, context, generic, index, substituted, argument, serial) : _value_argument(checker, context, generic, index, substituted, argument);
                    symbol_t variable = mode == parameter_mode_t::reference && passed ? _path_variable(checker, context, argument, is_span(types, substituted)) : symbol_t{0};
                    passed = variable._value != 0 ? _exclusive(checker, context, serial, _held(checker, context, argument, variable, serial, false)) : passed;
                    failed = failed || !passed;
                    continue;
                }
                if (mode == parameter_mode_t::mutable_reference)
                {
                    type_t passed = TYPE_ERROR;
                    if (!_mutable_argument(checker, context, generic, index, substituted, argument, serial, &passed))
                    {
                        failed = true;
                        continue;
                    }
                    operands.data[index] = {.type = passed, .value = {0}};
                    states.data[index] = 3;
                    bind(index, pattern, passed, argument);
                    continue;
                }
                if (_needs_expected(checker, context, argument))
                {
                    states.data[index] = 4;
                    continue;
                }
                syntax::node_kind_t kind = _kind(context, argument);
                uint32_t inner = argument;
                if (kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument)
                {
                    inner = syntax::child(context.tree, argument, 0);
                    _marked_argument(checker, context, argument, kind, inner);
                }
                inners.data[index] = inner;
                // Checked with what is bound already as its expected type, so a literal takes it, and then matched. An
                // inline function writes its whole signature (12): checked where its function type goes, open or not,
                // and its own type matched as a named function's is (AQ449).
                bool written_signature = _kind(context, inner) == syntax::node_kind_t::inline_function && is_signature(types, substituted);
                checker->current->in_place = mode == parameter_mode_t::reference ? inner : 0;
                bool open = _names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern);
                type_t expected = open && !written_signature ? TYPE_NONE : is_span(types, substituted) ? _array_type(checker, span_element(types, substituted)) : substituted;
                _operand_t operand = _expression(checker, context, inner, expected, open);
                if (same(operand.type, TYPE_ERROR))
                {
                    failed = true;
                    continue;
                }
                operands.data[index] = operand;
                // A path passed by reference held from here on, as a plain call's is, so a later argument's write of it
                // is E0511 (AQ636).
                symbol_t variable = mode == parameter_mode_t::reference ? _path_variable(checker, context, argument, is_span(types, pattern)) : symbol_t{0};
                if (variable._value != 0 && !_exclusive(checker, context, serial, _held(checker, context, argument, variable, serial, false)))
                {
                    failed = true;
                    continue;
                }
                states.data[index] = mentions_untyped(types, operand.type) ? 2 : 1;
                bind(index, pattern, operand.type, argument); // a map's typed keys, where its values wait
            }
            // Untyped constants, and what waits as they do (AQ685): a parameter they alone give takes their kind's
            // default, `int`, or `float` where they are of the two kinds (14), and a literal's of them.
            for (uint32_t place = 0; place < parameters && !failed; place++)
            {
                type_t waiting = TYPE_NONE;
                type_t type = TYPE_NONE;
                for (uint32_t index = 0; index < count && same(bound.data[place], TYPE_NONE); index++)
                {
                    if (states.data[index] == 2)
                    {
                        _match_waiting(checker, generic, place, parameter_type(types, row.type, index), operands.data[index].type, &waiting, &type);
                        origins.data[place] = same(waiting, TYPE_NONE) || origins.data[place] != 0 ? origins.data[place] : syntax::child(context.tree, arguments, index);
                    }
                }
                if (!same(waiting, TYPE_NONE))
                {
                    bound.data[place] = same(type, TYPE_NONE) ? _default_type(checker, waiting) : type;
                }
            }
            // The arguments that take their type from where they go, a built-in's form from what is bound (01 R21).
            for (uint32_t index = 0; index < count && !failed && !checker->refused; index++)
            {
                if (states.data[index] != 4)
                {
                    continue;
                }
                uint32_t argument = syntax::child(context.tree, arguments, index);
                type_t pattern = parameter_type(types, row.type, index);
                type_t substituted = TYPE_ERROR;
                if (!_substitute(checker, generic, {.data = bound.data, .count = bound.count}, pattern, &substituted))
                {
                    _refused(checker);
                    break;
                }
                if (_names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern) && is_signature(types, substituted) && _kind(context, argument) == syntax::node_kind_t::name)
                {
                    // A built-in given for a function type whose parameters are bound: its form by them, its result
                    // binding what is left (01 R21).
                    symbol_t built_in = _meaning(checker, _lookup(checker, context, _name(context, argument)));
                    core::array_t<type_t> given = {.allocator = checker->allocator};
                    bool ready = true;
                    for (uint32_t parameter = 0; parameter < parameter_count(types, substituted) && ready && !checker->refused; parameter++)
                    {
                        type_t taken = parameter_type(types, substituted, parameter);
                        ready = !_names_open(checker, generic, {.data = bound.data, .count = bound.count}, parameter_type(types, pattern, parameter));
                        if (ready && !core::push(&given, taken))
                        {
                            _refused(checker);
                        }
                    }
                    type_t formed = TYPE_ERROR;
                    if (ready && !checker->refused && _built_in_form(checker, _row(checker, built_in).built_in, TYPE_NONE, {.data = given.data, .count = given.count}, &formed))
                    {
                        bind(index, result_type(types, pattern), formed, argument);
                    }
                    core::destroy(&given);
                    if (!_substitute(checker, generic, {.data = bound.data, .count = bound.count}, pattern, &substituted))
                    {
                        _refused(checker);
                        break;
                    }
                }
                if (_names_open(checker, generic, {.data = bound.data, .count = bound.count}, pattern))
                {
                    continue; // E1401, below
                }
                states.data[index] = 0;
                failed = !_value_argument(checker, context, generic, index, substituted, argument) || failed;
            }
            // A parameter left unbound: E1401, its fix the arguments written.
            for (uint32_t place = 0; place < parameters && !failed; place++)
            {
                if (same(bound.data[place], TYPE_NONE))
                {
                    _not_inferred(checker, context, generic, place, callee_node, call);
                    failed = true;
                    break;
                }
            }
            // Each argument checked against its bound type, as any call's is: an untyped constant takes it, a `T` wraps
            // to a `?T` and converts to an interface (R19), and a `&mutable` argument's type is the parameter's
            // exactly.
            for (uint32_t index = 0; index < count && !failed && !checker->refused; index++)
            {
                if (states.data[index] == 0 || states.data[index] == 4)
                {
                    continue;
                }
                uint32_t argument = syntax::child(context.tree, arguments, index);
                type_t substituted = TYPE_ERROR;
                if (!_substitute(checker, generic, {.data = bound.data, .count = bound.count}, parameter_type(types, row.type, index), &substituted))
                {
                    _refused(checker);
                    break;
                }
                if (states.data[index] == 3)
                {
                    if (!same(operands.data[index].type, substituted) && !(is_span(types, substituted) && _binds_span(types, substituted, operands.data[index].type)))
                    {
                        _wrong_argument(checker, generic, index, substituted, operands.data[index].type, _range(context, argument));
                        failed = true;
                    }
                    continue;
                }
                uint32_t inner = inners.data[index];
                _operand_t operand = operands.data[index];
                if (is_span(types, substituted))
                {
                    if (mentions_untyped(types, operand.type) && !is_untyped(types, operand.type) && _adapt(checker, context, inner, _range(context, inner), &operand, _array_type(checker, span_element(types, substituted))) == _adapted_t::failed)
                    {
                        failed = true;
                        continue;
                    }
                    if (!_binds_span(types, substituted, operand.type))
                    {
                        _wrong_argument(checker, generic, index, substituted, operand.type, _range(context, inner));
                        failed = true;
                    }
                }
                else
                {
                    _adapted_t adapted = _adapt(checker, context, inner, _range(context, inner), &operand, substituted);
                    if (adapted == _adapted_t::failed)
                    {
                        failed = true;
                        continue;
                    }
                    if (adapted == _adapted_t::mismatch || !same(operand.type, substituted))
                    {
                        _wrong_argument(checker, generic, index, substituted, operand.type, _range(context, inner));
                        failed = true;
                        continue;
                    }
                }
            }
            // The constraints, each at the first argument its parameter was inferred from (R6).
            bool abstract = false; // an argument that is itself a parameter: a generic's call in another's body
            for (uint32_t place = 0; place < parameters && !failed; place++)
            {
                source::range_t range = origins.data[place] != 0 ? _range(context, origins.data[place]) : call;
                failed = !_meets_constraints(checker, context, bound.data[place], {row.first_field + place}, range);
                abstract = abstract || mentions_parameter(types, bound.data[place]);
            }
            _release(checker, first_held, first_field);
            type_t result = TYPE_ERROR;
            if (!failed && !_substitute(checker, generic, {.data = bound.data, .count = bound.count}, result_type(types, row.type), &result))
            {
                _refused(checker);
                failed = true;
            }
            symbol_t instance = {0};
            if (!failed && !abstract)
            {
                // One already in error, in a cycle reported, makes its call quiet in error as a plain function's does:
                // its body is no edge of the caller, whose run would be built with it (AQ577).
                failed = !_instance_of(checker, call, generic, {.data = bound.data, .count = bound.count}, &instance) || (_row(checker, instance).flags & SYMBOL_ERRONEOUS) != 0;
                if (!failed)
                {
                    _record_symbol(context, callee_node, instance);
                }
            }
            core::destroy(&bound);
            core::destroy(&origins);
            core::destroy(&operands);
            core::destroy(&inners);
            core::destroy(&states);
            if (failed)
            {
                return ERROR_OPERAND;
            }
            return {.type = result, .value = {0}};
        }

        // A call of a script function (05 "Calls", D15), or of a host's. An event is called after `emit` alone (20,
        // E2003): the fix writes one where the call is a whole statement, and nowhere else, since an event is no value.
        PYCO_SCRIPT_NOINLINE static _operand_t _script_call(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t arguments, source::range_t call)
        {
            _record_resolution(context, arguments, resolution_t::call);
            bool event = _row(checker, function).flags & SYMBOL_EVENT;
            bool plain = event && checker->current->emitted != arguments;
            if (plain)
            {
                diagnostics::report(checker->diagnostics, code_t::e2003, call);
                if (checker->current->stated == arguments)
                {
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("emit it"));
                    diagnostics::edit(checker->diagnostics, {.start = call.start, .end = call.start}, core::text("emit "));
                }
            }
            if (event && !plain)
            {
                checker->current->emitted = 0; // the `emit` has its event; one among the arguments has none
            }
            _operand_t given = _arguments_of(checker, context, function, arguments, call, nullptr);
            return plain ? ERROR_OPERAND : given;
        }

        // `assert(condition)` and `assert(condition, message)` (04): the condition a `bool` (E0401, with its fix, 05
        // R2), the message a `string`, 005/05-2's, and no value.
        PYCO_SCRIPT_NOINLINE static _operand_t _assertion(_checker_t *checker, const _context_t &context, uint32_t arguments, source::range_t call)
        {
            _record_resolution(context, arguments, resolution_t::built_in_call);
            uint32_t count = syntax::child_count(context.tree, arguments);
            if (count < 1 || count > 2)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            uint32_t condition = syntax::child(context.tree, arguments, 0);
            _operand_t operand = _argument(checker, context, condition, TYPE_NONE);
            uint32_t written = _kind(context, condition) == syntax::node_kind_t::mutable_argument || _kind(context, condition) == syntax::node_kind_t::reference_argument ? syntax::child(context.tree, condition, 0) : condition;
            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL))
            {
                _not_a_condition(checker, context, written, operand);
            }
            if (count == 2)
            {
                // A string, the trap's message (005/05 R28), evaluated on the failing path alone; any other type is
                // E0506.
                uint32_t message = syntax::child(context.tree, arguments, 1);
                _operand_t text = _argument(checker, context, message, TYPE_NONE);
                if (!is_string(&checker->model->types, text.type) && !same(text.type, TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, message));
                }
            }
            return {.type = _no_results(checker), .value = {0}};
        }

        // `must(maybe)` and `must(maybe, message)` (08): an optional's value or a result's success, one value or
        // several (005/04 R3), E0804 for anything else, and a trap at run time when there is none; the message a
        // `string`, as `assert`'s is (005/05 R28). Constant when its operand is a constant that holds a value.
        PYCO_SCRIPT_NOINLINE static _operand_t _must(_checker_t *checker, const _context_t &context, uint32_t arguments, source::range_t call)
        {
            _record_resolution(context, arguments, resolution_t::built_in_call);
            uint32_t count = syntax::child_count(context.tree, arguments);
            if (count < 1 || count > 2)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            _operand_t operand = _argument(checker, context, syntax::child(context.tree, arguments, 0), TYPE_NONE);
            if (count == 2)
            {
                // A string, the trap's message (005/05 R28), evaluated on the failing path alone; any other type is
                // E0506.
                uint32_t message = syntax::child(context.tree, arguments, 1);
                _operand_t text = _argument(checker, context, message, TYPE_NONE);
                if (!is_string(&checker->model->types, text.type) && !same(text.type, TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, message));
                }
            }
            if (same(operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            value_t held = {0};
            type_t value = _held_value(checker, operand.type, operand.value, &held);
            if (same(value, TYPE_NONE))
            {
                diagnostics::report(checker->diagnostics, code_t::e0804, call);
                return ERROR_OPERAND;
            }
            return {.type = value, .value = held};
        }

        // ---- postfix chains -----------------------------------------------------------------------------------------

        source::range_t _through(const _context_t &context, uint32_t node, uint32_t suffix)
        {
            return _span(_range(context, node), _range(context, syntax::child(context.tree, node, suffix)));
        }

        static void _suffix_parts(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t first);

        // A method named and not called (12, E1202): a script's or a built-in type's, no value for any type
        // (plans/006-abstraction 01 R18). The rest of the postfix is checked for its own errors.
        static _operand_t _method_value(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index)
        {
            diagnostics::report(checker->diagnostics, code_t::e1202, _through(context, node, index));
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("call it inside an inline function"));
            _suffix_parts(checker, context, node, index + 1);
            return ERROR_OPERAND;
        }

        // The path a name or a postfix names (11 "Exclusivity"): its variable, a local, a parameter, a loop's or a
        // pattern's binding or `this`, then each step after it, a field's or a vector component's index or
        // _ELEMENT_STEP, into `steps`, up to the first suffix that is neither, its count in `*last` (the suffixes the
        // path spans). 0 for no variable.
        symbol_t _use_path(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<uint32_t> *steps, uint32_t *last)
        {
            uint32_t base = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child(context.tree, node, 0) : node;
            *last = 0;
            symbol_t variable = _base_variable(checker, context, base);
            symbol_kind_t kind = variable._value != 0 ? _row(checker, variable).kind : symbol_kind_t::none;
            if (kind != symbol_kind_t::local && kind != symbol_kind_t::parameter && kind != symbol_kind_t::loop_variable && kind != symbol_kind_t::binding && kind != symbol_kind_t::capture)
            {
                return {0};
            }
            uint32_t count = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, node) : 0;
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                uint32_t step = UINT32_MAX;
                if (_kind(context, suffix) == syntax::node_kind_t::bracket)
                {
                    step = _ELEMENT_STEP;
                }
                else if (_kind(context, suffix) == syntax::node_kind_t::selector && syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) == syntax::token_kind_t::dot)
                {
                    step = _selector_step(checker, context, suffix);
                }
                if (step == UINT32_MAX)
                {
                    break;
                }
                if (!core::push(steps, step))
                {
                    _refused(checker);
                    return {0};
                }
                *last = index;
            }
            return variable;
        }

        void _element_written(_checker_t *checker, symbol_t symbol)
        {
            for (uint32_t index = 0; index < checker->current->loop_holds.count; index++)
            {
                if (checker->current->loop_holds.data[index].element._value == symbol._value)
                {
                    _row(checker, symbol).uses++;
                    return;
                }
            }
        }

        // How many steps from their variable a hold's path and a use's, its steps after it `steps`, have in common:
        // the two overlap when that is every step of either.
        static uint32_t _steps_shared(const _body_t &body, const _loop_hold_t &hold, const uint32_t *steps, uint32_t count)
        {
            uint32_t shared = 0;
            while (shared < hold.step_count && shared < count && body.loop_steps.data[hold.first_step + shared] == steps[shared])
            {
                shared++;
            }
            return shared;
        }

        // The first of `body`'s holds whose path a use of `variable` overlaps, the use's steps after it `steps`, or
        // null: of those that hold it against writes alone, a span's by-value loop's, for a write (`writes_only`), and
        // of the others for any use (07 R24).
        static const _loop_hold_t *_loop_clash(const _body_t &body, symbol_t variable, const uint32_t *steps, uint32_t count, bool writes_only)
        {
            for (uint32_t index = 0; index < body.loop_holds.count && variable._value != 0; index++)
            {
                const _loop_hold_t &hold = body.loop_holds.data[index];
                if (hold.variable._value != variable._value || hold.writes_only != writes_only)
                {
                    continue;
                }
                uint32_t shared = _steps_shared(body, hold, steps, count);
                if (shared == hold.step_count || shared == count)
                {
                    return &hold;
                }
            }
            return nullptr;
        }

        // E1101 at the part of `node` that names a path, its first `last` suffixes, which `clash` holds.
        static void _held_reported(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t last, const _loop_hold_t &clash)
        {
            source::range_t at = last > 0 ? _through(context, node, last) : _range(context, _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child(context.tree, node, 0) : node);
            diagnostics::report(checker->diagnostics, code_t::e1101, at);
            core::string_view_t label = clash.binding ? core::text("the reference binding holds it here") : clash.writes_only ? core::text("the loop over the span holds it here") : core::text("the reference loop holds it here");
            diagnostics::label(checker->diagnostics, _range(context, clash.subject), label);
        }

        // A write of the path `node` names or starts with, told to every open hold of the body (`_wrote_in_place`):
        // E1101 where a by-value loop over a span holds it (07 R24; any other hold refuses the path's use, in
        // `_loop_use`), and where a hold's path leaves it past an index of both, that index's bracket in the hold's
        // path marked: the two are in one element, which the hold must then bind for writing too (AQ630). A `&` loop's
        // collection, which a span's loop holds as a write (07 R24) and nothing writes, `shares` no element so.
        void _loop_write(_checker_t *checker, const _context_t &context, uint32_t node, bool shares)
        {
            _body_t &body = *checker->current;
            if (body.loop_holds.count == 0)
            {
                return;
            }
            uint32_t first = body.loop_steps.count;
            uint32_t last = 0;
            symbol_t variable = _use_path(checker, context, node, &body.loop_steps, &last);
            uint32_t count = body.loop_steps.count - first;
            const _loop_hold_t *clash = _loop_clash(body, variable, body.loop_steps.data + first, count, true);
            if (clash != nullptr)
            {
                _held_reported(checker, context, node, last, *clash);
            }
            for (uint32_t index = 0; index < body.loop_holds.count && variable._value != 0 && shares; index++)
            {
                const _loop_hold_t &hold = body.loop_holds.data[index];
                uint32_t shared = hold.variable._value == variable._value ? _steps_shared(body, hold, body.loop_steps.data + first, count) : 0;
                for (uint32_t step = 0; step < shared; step++)
                {
                    if (body.loop_steps.data[hold.first_step + step] == _ELEMENT_STEP)
                    {
                        _record_resolution(context, syntax::child(context.tree, hold.subject, step + 1), resolution_t::held_beside_write);
                    }
                }
            }
            body.loop_steps.count = first;
        }

        void _loop_use(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _body_t &body = *checker->current;
            if (body.loop_holds.count == 0 && body.parent == nullptr)
            {
                return;
            }
            uint32_t first = body.loop_steps.count;
            uint32_t last = 0;
            symbol_t variable = _use_path(checker, context, node, &body.loop_steps, &last);
            const _loop_hold_t *clash = _loop_clash(body, variable, body.loop_steps.data + first, body.loop_steps.count - first, false);
            body.loop_steps.count = first;
            // A capture is a copy of its variable, made where its inline function is (12, plans/006-abstraction 01 R6,
            // AQ393): a read of the whole variable there, so in each body between it overlaps every loop of that body
            // that holds any path of the variable, as a direct read of the variable would. Its note says so, since a
            // direct read of another part of the variable there is legal.
            bool captured = false;
            for (const _body_t *outer = body.parent; clash == nullptr && outer != nullptr && variable._value != 0 && _row(checker, variable).kind == symbol_kind_t::capture; outer = outer->parent)
            {
                variable = _row(checker, variable).target;
                clash = _loop_clash(*outer, variable, nullptr, 0, false);
                captured = clash != nullptr;
            }
            if (clash != nullptr)
            {
                _held_reported(checker, context, node, last, *clash);
                if (captured)
                {
                    core::string_builder_t *note = _scratch(checker);
                    if (!core::append(note, core::text("the inline function captures a copy of all of `")) || !core::append(note, core::text_of(checker->interner, _row(checker, variable).name)) ||
                        !core::append(note, core::text("` where it is made: read the part it needs into a local before it")))
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                }
            }
        }

        // A postfix whose callee is the built-in type `type`, at `callee_node`, with its first suffix at `callee`: a
        // conversion, a limit, or a generic type's instance. `*next` is the suffix after what it took.
        PYCO_SCRIPT_NOINLINE static _operand_t _type_postfix(_checker_t *checker, const _context_t &context, uint32_t node, type_t type, uint32_t callee, uint32_t callee_node, uint32_t *next)
        {
            uint32_t first_suffix = syntax::child(context.tree, node, callee);
            syntax::node_kind_t suffix_kind = _kind(context, first_suffix);
            _record(context, callee_node, type, {0});
            *next = callee + 1;
            if (suffix_kind == syntax::node_kind_t::arguments)
            {
                return _conversion(checker, context, type, first_suffix, _through(context, node, callee));
            }
            if (suffix_kind == syntax::node_kind_t::selector)
            {
                return _limit(checker, context, type, first_suffix);
            }
            // Type arguments on a type that takes none: E1405 at its name with them (14, plans/006-abstraction 03 R13).
            diagnostics::report(checker->diagnostics, code_t::e1405, _through(context, node, callee));
            _suffix_parts(checker, context, node, callee + 1);
            return ERROR_OPERAND;
        }

        static void _suffix_parts(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t first);

        // A case with a payload, `shape.circle(2.0)` (07), its selector the postfix's suffix `callee`: the payload's
        // values positional and all required, E0505 for none or another count, labelled at the case, and each value of
        // its field's type, E0506 labelled at the field. Constant when every value is, as a struct literal is: the
        // record of its tag and its payload's values (005/03 R3, C2), which the lowering lays out with its union
        // zeroed.
        PYCO_SCRIPT_NOINLINE static _operand_t _case_value(_checker_t *checker, const _context_t &context, uint32_t node, type_t type, symbol_t member, uint32_t callee, uint32_t *next)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            const symbol_row_t row = _row(checker, member);
            bool called = callee + 1 < count && _kind(context, syntax::child(context.tree, node, callee + 1)) == syntax::node_kind_t::arguments;
            uint32_t arguments = called ? syntax::child(context.tree, node, callee + 1) : 0;
            uint32_t given = called ? syntax::child_count(context.tree, arguments) : 0;
            *next = called ? callee + 2 : callee + 1;
            if (given != row.field_count)
            {
                for (uint32_t index = 0; index < given; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, _through(context, node, *next - 1));
                _label_declared(checker, row, core::text("the case is declared here"));
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("the case `")) && core::append(note, core::text_of(checker->interner, row.name)) && core::append(note, core::text("` takes ")) && core::append_unsigned(note, row.field_count) &&
                               core::append(note, core::text(row.field_count == 1 ? " value" : " values"));
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return ERROR_OPERAND;
            }
            _record_resolution(context, arguments, resolution_t::case_value);
            bool failed = (row.flags & SYMBOL_ERRONEOUS) != 0;
            core::array_t<value_t> members = {.allocator = checker->allocator};
            bool constant = core::push(&members, _payload_case_value(checker, member)); // its own value, its tag (C2)
            if (!constant)
            {
                _refused(checker);
            }
            for (uint32_t index = 0; index < given && !checker->refused; index++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, index);
                if (_kind(context, argument) == syntax::node_kind_t::named_argument)
                {
                    failed = true; // E0517, the parser's
                    continue;
                }
                value_t folded = {0};
                type_t type_of_field = _field_type_walked(checker, {row.first_field + index}); // by need, as a field read
                failed = !_value_argument(checker, context, member, index, type_of_field, argument, &folded) || failed;
                constant = constant && folded._value != 0;
                if (constant && !core::push(&members, folded))
                {
                    _refused(checker);
                }
            }
            value_t value = !failed && constant && members.count == given + 1 ? _structure_value(checker, representation(&checker->model->types, type), {.data = members.data, .count = members.count}) : value_t{0};
            core::destroy(&members);
            return failed ? ERROR_OPERAND : _operand_t{.type = type, .value = value};
        }

        // A postfix whose callee names the enum type `type`, an alias's or a distinct enum's included (07, 005/03 R1,
        // R8): `priority(n)`, its conversion; `priority.high`, a case, recorded at its selector too, since a method's
        // receiver there is no node of its own; or E0505 for a case given a payload it has not, E0607 for a method
        // named through the type, and E0604, naming the nearest case or method, for any other name.
        PYCO_SCRIPT_NOINLINE static _operand_t _enum_postfix(_checker_t *checker, const _context_t &context, uint32_t node, type_t type, uint32_t callee, uint32_t callee_node, uint32_t *next)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t first_suffix = syntax::child(context.tree, node, callee);
            syntax::node_kind_t suffix_kind = _kind(context, first_suffix);
            _record(context, callee_node, type, {0});
            *next = callee + 1;
            if (suffix_kind == syntax::node_kind_t::arguments)
            {
                return _conversion(checker, context, type, first_suffix, _through(context, node, callee));
            }
            if (suffix_kind != syntax::node_kind_t::selector)
            {
                diagnostics::report(checker->diagnostics, code_t::e1405, _through(context, node, callee)); // type arguments on a type of none (03 R13)
                _suffix_parts(checker, context, node, callee + 1);
                return ERROR_OPERAND;
            }
            const syntax::node_t &selector = _node(context, first_suffix);
            if (syntax::kind(core::at(&context.tree->tokens.tokens, selector.first_token)) == syntax::token_kind_t::question_dot)
            {
                diagnostics::report(checker->diagnostics, code_t::e0804, _token_range(context, selector.first_token)); // a type is no optional (08)
                _suffix_parts(checker, context, node, callee + 1);
                return ERROR_OPERAND;
            }
            const type_table_t *types = &checker->model->types;
            core::name_t name = {core::at(&context.tree->tokens.tokens, selector.last_token).payload};
            source::range_t written = _token_range(context, selector.last_token);
            // A case is its base enum's, and a method the type's own: a distinct enum has its base's cases and only its
            // own methods (16, 005/03 R8).
            symbol_t found = _member(checker, {enumeration_symbol(types, representation(types, type))}, name);
            symbol_t own = is_distinct(types, type) ? _member(checker, {distinct_symbol(types, type)}, name) : found;
            bool called = callee + 1 < count && _kind(context, syntax::child(context.tree, node, callee + 1)) == syntax::node_kind_t::arguments;
            if (found._value != 0 && _row(checker, found).kind == symbol_kind_t::enum_case && _row(checker, found).field_count > 0)
            {
                _record_symbol(context, first_suffix, found);
                return _case_value(checker, context, node, type, found, callee, next);
            }
            if (found._value != 0 && _row(checker, found).kind == symbol_kind_t::enum_case)
            {
                _record_symbol(context, first_suffix, found);
                const symbol_row_t &member = _row(checker, found);
                if (called)
                {
                    // A case without a payload is written without parentheses, as its pattern is (005/03 R1).
                    uint32_t arguments = syntax::child(context.tree, node, callee + 1);
                    diagnostics::report(checker->diagnostics, code_t::e0505, _through(context, node, callee + 1));
                    _label_declared(checker, member, core::text("the case is declared here"));
                    core::string_builder_t *note = _scratch(checker);
                    if (!core::append(note, core::text("the case `")) || !core::append(note, core::text_of(checker->interner, name)) || !core::append(note, core::text("` takes no payload")))
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    for (uint32_t index = 0; index < syntax::child_count(context.tree, arguments); index++)
                    {
                        _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                    }
                    *next = callee + 2;
                    return ERROR_OPERAND;
                }
                if (core::at(&checker->declared, found._value).state == _resolution_state_t::unresolved)
                {
                    // A constant expression's cases were resolved first, by the dependency walk, as its constants are;
                    // this is a use outside any resolution (_symbol_operand's rule), or an instance's case, which no
                    // syntax names, by need (AQ540).
                    PYCO_SCRIPT_ASSERT((_row(checker, member.target).flags & SYMBOL_INSTANCE) || (checker->frames.count == 0 && checker->components.count == 0), "a case resolved outside another's resolution");
                    _resolve_constant(checker, found);
                }
                if (core::at(&checker->declared, found._value).state == _resolution_state_t::visiting)
                {
                    return ERROR_OPERAND; // in the cycle of the node being checked, read quietly (006/04 R14)
                }
                const symbol_row_t &resolved = _row(checker, found);
                if (checker->refused || (resolved.flags & SYMBOL_ERRONEOUS) || resolved.value._value == 0)
                {
                    return ERROR_OPERAND; // its value's error, reported at the case
                }
                _operand_t value = {.type = type, .value = resolved.value};
                _record(context, first_suffix, value.type, value.value);
                return value;
            }
            if (own._value != 0 && _row(checker, own).kind == symbol_kind_t::method)
            {
                // `priority.label()`: a function of a type, which this version has not (06, 02 R1), as for a struct.
                diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, syntax::child(context.tree, node, callee - 1)));
                diagnostics::note(checker->diagnostics, core::text("a type has no functions of its own in this version: a plain function does that"));
                _suffix_parts(checker, context, node, callee);
                *next = count;
                return ERROR_OPERAND;
            }
            _no_member(checker, context.file, type, core::text_of(checker->interner, name), written);
            _suffix_parts(checker, context, node, callee + 1);
            *next = count;
            return ERROR_OPERAND;
        }

        // A postfix whose callee is `function`, of the script or built in (`built_in`, none for the script's): a call,
        // a deliberate conversion with its type argument, or what M3 does not have of the rest.
        // ---- 22's `strings` module (plans/005-data 10 R2, R3) -------------------------------------------------------

        // Each function's type argument, parameters, result and signature (strings.inc).
        struct _strings_row_t
        {
            const char *kind;
            const char *parameters;
            const char *result;
            const char *signature;
        };

        static const _strings_row_t _STRINGS_ROWS[] = {
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) {kind, parameters, result, signature},
#include "strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
        };

        static const _strings_row_t &_strings_row(built_in_t built_in)
        {
            return _STRINGS_ROWS[static_cast<uint32_t>(built_in) - static_cast<uint32_t>(built_in_t::strings_parse_int)];
        }

        // A parameter's type, strings.inc's letter: `s` a `string`, `i` an `int`, `S` a `[]string`, `B` a `[]uint8`.
        static type_t _strings_parameter(_checker_t *checker, char letter)
        {
            switch (letter)
            {
            case 's':
                return TYPE_STRING;
            case 'i':
                return TYPE_INT32;
            case 'S':
                return _array_type(checker, TYPE_STRING);
            default:
                return _array_type(checker, TYPE_UINT8);
            }
        }

        // ---- a built-in's forms (plans/006-abstraction 01 R18, R21) -------------------------------------------------

        // Whether `T(x)` takes a value of type `from` (03, 07), as `_convert` judges one, neither a distinct type: an
        // enum or a scalar to itself, an integer to an enum without payloads and back, and any scalar to a number. An
        // enum is asked for before any predicate of numbers, which takes none (AQ606).
        static bool _conversion_covers(const type_table_t *types, type_t target, type_t from)
        {
            bool enumeration = is_enumeration(types, target);
            if (enumeration || is_enumeration(types, from))
            {
                return same(target, from) || (enumeration ? !has_payloads(types, target) && !is_enumeration(types, from) && is_integer(types, from) : !has_payloads(types, from) && is_integer(types, target));
            }
            return is_scalar(types, from) && (is_numeric(types, target) || same(target, from));
        }

        // Whether `built_in` called with arguments of exactly `parameters`' types, each by value, is a call it takes,
        // and its result's type then: its form, chosen by types alone, with `argument` its written type argument
        // (`parse_int[int]`, `checked_convert[int8]`), TYPE_NONE for none. A function value of a built-in is made of
        // the form its expected type chooses (R18); and each call check holds its own choice to it once its arguments
        // are typed (`_held_to_form`), so a call and a value can't choose differently (R21).
        static bool _built_in_form(_checker_t *checker, built_in_t built_in, type_t argument, core::view_t<const type_t> parameters, type_t *result)
        {
            type_table_t *types = &checker->model->types;
            *result = TYPE_ERROR;
            for (uint32_t index = 0; index < parameters.count; index++)
            {
                if (same(parameters.data[index], TYPE_ERROR) || is_untyped(types, parameters.data[index]))
                {
                    return false;
                }
            }
            if (is_math_function(built_in))
            {
                if (parameters.count != _math_arity(built_in) || !same(argument, TYPE_NONE))
                {
                    return false;
                }
                const _math_shapes_t &table = _math_shapes(built_in);
                for (const char *shape = table.shapes; *shape != '\0';)
                {
                    type_t bound[3] = {TYPE_NONE, TYPE_NONE, TYPE_NONE};
                    bool fits = true;
                    for (uint32_t index = 0; index < parameters.count && fits; index++)
                    {
                        fits = shape[index] != '\0' && shape[index] != '|' && _math_fits(types, shape[index], parameters.data[index], bound);
                    }
                    if (fits)
                    {
                        *result = _math_result(built_in, shape, parameters.count, bound);
                        return true;
                    }
                    while (*shape != '\0' && *shape != '|')
                    {
                        shape++;
                    }
                    shape += *shape == '|' ? 1 : 0;
                }
                return false;
            }
            if (is_strings_function(built_in))
            {
                const _strings_row_t &row = _strings_row(built_in);
                bool typed = row.kind[0] != 0;
                uint32_t count = 0;
                while (row.parameters[count] != '\0')
                {
                    count++;
                }
                if (parameters.count != count || typed != !same(argument, TYPE_NONE))
                {
                    return false;
                }
                if (typed && !(row.kind[0] == 'I' ? is_integer(types, argument) && !is_distinct(types, argument) : same(argument, TYPE_FLOAT32) || same(argument, TYPE_FLOAT64)))
                {
                    return false;
                }
                for (uint32_t index = 0; index < count; index++)
                {
                    if (!same(parameters.data[index], _strings_parameter(checker, row.parameters[index])))
                    {
                        return false;
                    }
                }
                *result = row.result[0] == 'o' ? _optional_type(checker, TYPE_STRING) : row.result[0] == 'B' ? _array_type(checker, TYPE_UINT8) : row.result[0] == 'T' ? _optional_type(checker, argument) : TYPE_STRING;
                return !same(*result, TYPE_ERROR);
            }
            switch (built_in)
            {
            case built_in_t::assertion:
                // A condition, and a message after it.
                if ((parameters.count != 1 && parameters.count != 2) || !same(parameters.data[0], TYPE_BOOL) || (parameters.count == 2 && !is_string(types, parameters.data[1])))
                {
                    return false;
                }
                *result = _no_results(checker);
                return true;
            case built_in_t::must:
            {
                // An optional's value or a result's success, a message after it.
                if ((parameters.count != 1 && parameters.count != 2) || (parameters.count == 2 && !is_string(types, parameters.data[1])))
                {
                    return false;
                }
                value_t held = {0};
                type_t value = _held_value(checker, parameters.data[0], {0}, &held);
                if (same(value, TYPE_NONE) || same(value, TYPE_ERROR))
                {
                    return false;
                }
                *result = value;
                return true;
            }
            case built_in_t::checked_convert:
            case built_in_t::saturating_convert:
            case built_in_t::wrapping_convert:
            case built_in_t::bit_cast:
            {
                // A deliberate conversion's form is its type argument's, from one value its table covers (03): a
                // distinct type to or from its base alone (005/02 R4).
                if (parameters.count != 1 || same(argument, TYPE_NONE))
                {
                    return false;
                }
                type_t from = parameters.data[0];
                bool covered = false;
                if (is_distinct(types, argument) || is_distinct(types, from))
                {
                    covered = same(argument, from) || (is_distinct(types, argument) && same(distinct_base(types, argument), from)) || (is_distinct(types, from) && same(distinct_base(types, from), argument));
                }
                else if (built_in == built_in_t::checked_convert)
                {
                    covered = _conversion_covers(types, argument, from);
                }
                else if (is_enumeration(types, argument) || is_enumeration(types, from))
                {
                    covered = false;
                }
                else if (built_in == built_in_t::bit_cast)
                {
                    covered = is_numeric(types, argument) && is_numeric(types, from) && bit_width(types, argument) == bit_width(types, from);
                }
                else if (built_in == built_in_t::wrapping_convert)
                {
                    covered = is_integer(types, argument) && is_integer(types, from);
                }
                else
                {
                    covered = is_integer(types, argument) ? is_numeric(types, from) : same(argument, TYPE_FLOAT32) && same(from, TYPE_FLOAT64);
                }
                if (!covered)
                {
                    return false;
                }
                *result = built_in == built_in_t::checked_convert ? _optional_type(checker, argument) : argument;
                return !same(*result, TYPE_ERROR);
            }
            default:
                break;
            }
            if (!same(argument, TYPE_NONE) || parameters.count != _arity(built_in))
            {
                return false;
            }
            bool one_type = built_in == built_in_t::min || built_in == built_in_t::max || built_in == built_in_t::clamp || built_in == built_in_t::abs;
            bool rotation = built_in == built_in_t::rotate_left || built_in == built_in_t::rotate_right;
            type_t first = parameters.data[0];
            if (one_type)
            {
                // Values of one numeric type, or of one vector type with a scalar of its component standing for one
                // (15: not `abs`'s).
                type_t vector = TYPE_NONE;
                for (uint32_t index = 0; index < parameters.count; index++)
                {
                    vector = is_vector(types, representation(types, parameters.data[index])) ? parameters.data[index] : vector;
                }
                for (uint32_t index = 0; index < parameters.count; index++)
                {
                    type_t given = parameters.data[index];
                    // A type parameter's under `numeric` (14), in its generic's own code (AQ611).
                    bool number = is_parameter(types, given) ? _parameter_has(checker, given, CONSTRAINT_NUMERIC) : is_numeric(types, operand_representation(types, given));
                    bool fits = same(vector, TYPE_NONE) ? number && same(given, first)
                                                        : same(given, vector) || (built_in != built_in_t::abs && same(given, vector_component(types, representation(types, vector))));
                    if (!fits)
                    {
                        return false;
                    }
                }
                *result = same(vector, TYPE_NONE) ? first : vector;
                return true;
            }
            // The integer families: values of one integer type; a rotation's count of any integer type, a distinct
            // value's of its own type (005/02 R4a).
            type_t scalar = operand_representation(types, first);
            if (!is_integer(types, scalar))
            {
                return false;
            }
            if (rotation)
            {
                type_t count = parameters.data[1];
                bool distinct = is_distinct(types, first) || is_distinct(types, count);
                if (distinct ? !same(count, first) : !is_integer(types, operand_representation(types, count)))
                {
                    return false;
                }
            }
            else
            {
                for (uint32_t index = 1; index < parameters.count; index++)
                {
                    if (!same(parameters.data[index], first))
                    {
                        return false;
                    }
                }
            }
            bool checked = built_in == built_in_t::checked_add || built_in == built_in_t::checked_sub || built_in == built_in_t::checked_mul || built_in == built_in_t::checked_neg;
            *result = checked ? _optional_type(checker, first) : first;
            return !same(*result, TYPE_ERROR);
        }

        // A call check's choice held to its form (R21): its arguments' types once typed, and its result's.
        static void _held_to_form(_checker_t *checker, built_in_t built_in, type_t argument, core::view_t<const type_t> parameters, type_t result)
        {
            type_t formed = TYPE_ERROR;
            bool fits = _built_in_form(checker, built_in, argument, parameters, &formed);
            PYCO_SCRIPT_ASSERT(checker->refused || (fits && same(formed, result)), "a built-in's call chooses the form its types choose (R21)");
            PYCO_SCRIPT_UNUSED(fits);
        }

        // A built-in's forms, for E0506's note when none fits a function type (R18): math.inc's and strings.inc's own
        // words, and the universe's families'.
        static const char *_forms_note(built_in_t built_in)
        {
            switch (built_in)
            {
            case built_in_t::min:
            case built_in_t::max:
            case built_in_t::clamp:
                return "values of one number type, or of one vector type, a scalar of its component standing for one";
            case built_in_t::abs:
                return "a number or a vector";
            case built_in_t::rotate_left:
            case built_in_t::rotate_right:
                return "an integer and a count of any integer type";
            case built_in_t::assertion:
                return "a `bool`, and a `string` message";
            case built_in_t::must:
                return "an optional or a result, and a `string` message";
            case built_in_t::checked_convert:
            case built_in_t::saturating_convert:
            case built_in_t::wrapping_convert:
            case built_in_t::bit_cast:
                return "one value its table converts to its type argument";
            default:
                return "values of one integer type";
            }
        }

        // A function that is none of the program's, passed as a value: made once a program for each form (R22), in the
        // order the checker first meets them, and sent to a run of the code that names it (04 R3 (b)).
        static void _made_value(_checker_t *checker, symbol_t symbol, type_t form)
        {
            uint64_t key = uint64_t{symbol._value} << 32 | form._value;
            const uint32_t *made = core::find(&checker->built_in_values, key);
            uint32_t place = made != nullptr ? *made : checker->model->built_in_values.count;
            if (made == nullptr && (!core::reserve_grown(&checker->model->built_in_values, uint64_t{place} + 1) || !core::insert(&checker->built_in_values, key, place) ||
                                    !core::push(&checker->model->built_in_values, built_in_value_t{.symbol = symbol, .form = form})))
            {
                _refused(checker);
                return;
            }
            _owned(checker, checker->owner, _owned_t::built_in_value, place);
        }

        void _host_function_value(_checker_t *checker, symbol_t function)
        {
            _made_value(checker, function, _row(checker, function).type);
        }

        PYCO_SCRIPT_NOINLINE _operand_t _built_in_function_value(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t symbol, type_t argument, type_t expected)
        {
            type_table_t *types = &checker->model->types;
            source::range_t range = _range(context, node);
            if (!is_signature(types, expected))
            {
                diagnostics::report(checker->diagnostics, code_t::e1103, range);
                diagnostics::label(checker->diagnostics, range, core::text("a built-in function is a value only where a function type is expected"));
                return ERROR_OPERAND;
            }
            const symbol_row_t &row = _row(checker, symbol);
            built_in_t built_in = row.built_in;
            core::array_t<type_t> parameters = {.allocator = checker->allocator};
            bool fits = true;
            for (uint32_t index = 0; index < parameter_count(types, expected) && fits; index++)
            {
                fits = parameter_mode(types, expected, index) == parameter_mode_t::value;
                if (fits && !core::push(&parameters, parameter_type(types, expected, index)))
                {
                    _refused(checker);
                    core::destroy(&parameters);
                    return ERROR_OPERAND;
                }
            }
            type_t result = TYPE_ERROR;
            fits = fits && _built_in_form(checker, built_in, argument, {.data = parameters.data, .count = parameters.count}, &result);
            type_t form = expected;
            if (fits && checker->key_result_open)
            {
                // `sort_by`'s key: the form's own result, the key's (U4 holds it to what `sort` orders).
                core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
                for (uint32_t index = 0; index < parameters.count && !checker->refused; index++)
                {
                    if (!core::push(&modes, parameter_mode_t::value))
                    {
                        _refused(checker);
                    }
                }
                if (!checker->refused && !intern_signature(types, {.data = parameters.data, .count = parameters.count}, {.data = modes.data, .count = modes.count}, result, &form))
                {
                    _refused(checker);
                }
                core::destroy(&modes);
            }
            else
            {
                fits = fits && same(result, result_type(types, expected));
            }
            core::destroy(&parameters);
            if (checker->refused)
            {
                return ERROR_OPERAND;
            }
            if (!fits)
            {
                diagnostics::report(checker->diagnostics, code_t::e0506, range);
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`")) && core::append(note, _text(checker, range)) && core::append(note, core::text("` takes ")) &&
                               core::append(note, core::text(is_math_function(built_in) ? _math_shapes(built_in).note : is_strings_function(built_in) ? _strings_row(built_in).signature : _forms_note(built_in))) &&
                               core::append(note, core::text(", by value, and `")) && append_type_name(note, types, expected) && core::append(note, core::text("` is none of its forms"));
                if (!written)
                {
                    _refused(checker);
                    return ERROR_OPERAND;
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return ERROR_OPERAND;
            }
            if (mentions_parameter(types, form))
            {
                // A generic's own code is never built: its instances make the form at their types (AQ611).
                _record_symbol(context, node, symbol);
                return {.type = form, .value = {0}};
            }
            _made_value(checker, symbol, form);
            if (checker->refused)
            {
                return ERROR_OPERAND;
            }
            _record_symbol(context, node, symbol);
            return {.type = form, .value = {0}};
        }

        // The signature's note, `strings.repeat(text string, count int) string`.
        static void _strings_note(_checker_t *checker, const _strings_row_t &row)
        {
            core::string_builder_t *note = _scratch(checker);
            if (core::append(note, core::text("`strings.")) && core::append(note, core::text(row.signature)) && core::append(note, core::text("`")))
            {
                diagnostics::note(checker->diagnostics, core::view(note));
            }
            else
            {
                // The note's text refused (AQ361): the compile ends refused, not failed as if the source alone had
                // failed, as every other note's text does.
                _refused(checker);
            }
        }

        // An argument checked as a script function's parameter of `type` is (U3, 05): an untyped constant takes its
        // type, an array literal its element, a distinct value needs its conversion written; a marker is E0509 or
        // E0522.
        PYCO_SCRIPT_NOINLINE static bool _strings_argument(_checker_t *checker, const _context_t &context, const _strings_row_t &row, type_t type, uint32_t argument)
        {
            syntax::node_kind_t kind = _kind(context, argument);
            uint32_t inner = kind == syntax::node_kind_t::mutable_argument || kind == syntax::node_kind_t::reference_argument ? syntax::child(context.tree, argument, 0) : argument;
            _operand_t operand = _argument(checker, context, argument, type);
            if (same(operand.type, TYPE_ERROR) || same(type, TYPE_ERROR))
            {
                return false;
            }
            _adapted_t fitted = _adapt(checker, context, inner, _range(context, inner), &operand, type);
            if (fitted == _adapted_t::failed)
            {
                return false;
            }
            if (fitted == _adapted_t::mismatch || !same(operand.type, type))
            {
                diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, type, code_t::e0506), _range(context, inner));
                _strings_note(checker, row);
                return false;
            }
            return true;
        }

        // A call's arguments by the function's signature (E0505, E0506), and its result: `?T` of its type argument
        // `target` for a parser.
        PYCO_SCRIPT_NOINLINE static _operand_t _strings_call(_checker_t *checker, const _context_t &context, built_in_t built_in, type_t target, uint32_t arguments, source::range_t call)
        {
            const _strings_row_t &row = _strings_row(built_in);
            _record_resolution(context, arguments, resolution_t::built_in_call);
            uint32_t count = syntax::child_count(context.tree, arguments);
            uint32_t parameters = core::text(row.parameters).length;
            if (count != parameters)
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, index), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                _strings_note(checker, row);
                return ERROR_OPERAND;
            }
            bool failed = false;
            for (uint32_t index = 0; index < count; index++)
            {
                failed = !_strings_argument(checker, context, row, _strings_parameter(checker, row.parameters[index]), syntax::child(context.tree, arguments, index)) || failed;
            }
            if (failed)
            {
                return ERROR_OPERAND;
            }
            type_t result = TYPE_STRING;
            switch (row.result[0])
            {
            case 'o':
                result = _optional_type(checker, TYPE_STRING);
                break;
            case 'B':
                result = _array_type(checker, TYPE_UINT8);
                break;
            case 'T':
                // `?T` of the type argument (22: numbers from text), `none` for a text its grammar refuses.
                result = _optional_type(checker, target);
                break;
            default:
                break;
            }
            if (same(result, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            _record(context, arguments, result, {0});
            return {.type = result, .value = {0}};
        }

        // A `strings` function at a postfix (R3): its type argument, when it takes one, an integer type for `I` and
        // `float32` or `float64` for `F` (an alias is its type; a distinct type is refused, U5), and then its call. A
        // missing type argument is E1401; two, or one on a function of none, E1405; one of another kind E1403, its note
        // the kinds. Not called, it is a function used as a value (12, 09 R15); in a constant expression, a call at
        // compile time (18, V15): each `unsupported`, as `math`'s are.
        PYCO_SCRIPT_NOINLINE static _operand_t _strings_postfix(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t function, built_in_t built_in, uint32_t callee, uint32_t *next, type_t expected)
        {
            const _strings_row_t &row = _strings_row(built_in);
            uint32_t count = syntax::child_count(context.tree, node);
            source::range_t name = _through(context, node, callee - 1);
            uint32_t bracket = callee < count && _kind(context, syntax::child(context.tree, node, callee)) == syntax::node_kind_t::bracket ? syntax::child(context.tree, node, callee) : 0;
            uint32_t at = bracket != 0 ? callee + 1 : callee;
            bool called = at < count && _kind(context, syntax::child(context.tree, node, at)) == syntax::node_kind_t::arguments;
            bool typed = row.kind[0] != 0;
            if (bracket != 0 && (!typed || syntax::child_count(context.tree, bracket) != 1))
            {
                diagnostics::report(checker->diagnostics, code_t::e1405, _range(context, bracket));
                _suffix_parts(checker, context, node, callee + 1);
                return ERROR_OPERAND;
            }
            if (!called && !(typed && bracket != 0))
            {
                // Named as a value (R18), its form chosen by the function type expected there.
                *next = at;
                return _built_in_function_value(checker, context, node, function, TYPE_NONE, expected);
            }
            if (typed && bracket == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e1401, name, core::text("T")); // 22 writes `parse_int[T]`
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text(row.kind[0] == 'I' ? "write the type argument: `parse_int[int](text)`" : "write the type argument: `parse_float[float](text)`"));
                _suffix_parts(checker, context, node, callee);
                return ERROR_OPERAND;
            }
            type_t target = TYPE_NONE;
            if (typed)
            {
                _record_resolution(context, bracket, resolution_t::type_argument);
                uint32_t written = syntax::child(context.tree, bracket, 0);
                target = _resolve_type(checker, context, written);
                const type_table_t *types = &checker->model->types;
                // A distinct type is asked first: its kind is its own, never its base's (U5).
                bool fits = !same(target, TYPE_ERROR) && !is_distinct(types, target) && (row.kind[0] == 'I' ? is_integer(types, target) : (same(target, TYPE_FLOAT32) || same(target, TYPE_FLOAT64)));
                if (!same(target, TYPE_ERROR) && !fits)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1403, _range(context, written));
                    diagnostics::note(checker->diagnostics, core::text(row.kind[0] == 'I' ? "`parse_int` reads an integer type, `int8` to `uint64` or `int`; a distinct type's value is its base's converted, `meters(strings.parse_int[int](text) ?? 0)`"
                                                                                       : "`parse_float` reads `float32` or `float64`, or `float`; a distinct type's value is its base's converted"));
                    target = TYPE_ERROR;
                }
                if (same(target, TYPE_ERROR))
                {
                    _suffix_parts(checker, context, node, at);
                    return ERROR_OPERAND;
                }
            }
            if (!called)
            {
                // `parse_int[int]` named as a value (R18), its type argument its form's.
                *next = at;
                return _built_in_function_value(checker, context, node, function, target, expected);
            }
            if (context.requires_constant && !checker->run_capable)
            {
                _unsupported(checker, feature_t::compile_time_calls, context.file, _through(context, node, at));
                return ERROR_OPERAND;
            }
            if (context.requires_constant)
            {
                _run_owed(checker, context.file, _through(context, node, at)); // a module constant's runs (04 R9)
            }
            *next = at + 1;
            return _strings_call(checker, context, built_in, target, syntax::child(context.tree, node, at), _through(context, node, at));
        }

        // `checked_convert[int8]` named as a value (R18), its type argument its form's: out of line, so the call's
        // path, which the nesting limit's stack counts, keeps its frame.
        PYCO_SCRIPT_NOINLINE static _operand_t _conversion_value(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t function, uint32_t bracket, type_t expected)
        {
            _record_resolution(context, bracket, resolution_t::type_argument);
            type_t target = _resolve_type(checker, context, syntax::child(context.tree, bracket, 0));
            const type_table_t *types = &checker->model->types;
            if (same(target, TYPE_ERROR) || (is_enumeration(types, target) && !_cases_needed(checker, {enumeration_symbol(types, target)}))) // its code tells its cases apart (AQ604)
            {
                return ERROR_OPERAND;
            }
            return _built_in_function_value(checker, context, node, function, target, expected);
        }

        // ---- a postfix's callee (AQ427) -------------------------------------------------------------------------
        //
        // Every level of a call's nesting passes through `_postfix_checked`, so its frame is on the nesting limit's
        // stack once a level, and so was each function its branch called on the way to the arguments. Without
        // optimization each call site keeps its own arguments' and result's slots, so those branches, a call each, grew
        // the frames with every callee's form added (848 bytes on debug at 006-02-1, and 416 more in the function's
        // branches). The callee is found and classified first, out of line and before any part is checked
        // (`_callee_of`), and its form is then checked through a table of one signature: one call site, whatever the
        // forms' number. Each handler stands on the stack only for its own form.

        // What a postfix's callee is, in the order its tests are made.
        enum class _callee_form_t : uint32_t
        {
            finished,             // the whole postfix's value found with the callee: a module, `math.sqrt` as a value
            enumerated,           // an enum by its name, an alias's or a distinct enum's (005/03 R1, R8)
            defined_type,         // an alias or a distinct type: its conversion or limit (16, 005/02 R4, R5)
            built_in_type,        // a built-in type's conversion or limit
            script_call,          // a script function called
            script_value,         // a script function as a value, a suffix after it (12)
            script_unsupported,   // a script function's call in a constant expression (18), or its type arguments (14)
            strings_function,     // one of 22's `strings` functions
            conversion_value,     // `checked_convert[int8]` named as a value (R18)
            conversion_untyped,   // a deliberate conversion without its type argument (14's E1401)
            deliberate,           // a deliberate conversion called
            built_in_value,       // a built-in function as a value, a suffix after it (R18)
            constant_assertion,   // `assert` in a constant expression (E0209)
            assertion,            // `assert` called
            must,                 // `must` called
            constant_math,        // a `math` call in a constant expression (18, V15)
            built_in_call,        // any other built-in function called
            qualified,            // a module's export as a value, its suffixes after it
            type_function,        // `counter.zero()`: E0607
            interface_conversion, // `shape(value)` (plans/006-abstraction 02 R9)
            structure_conversion, // a struct's one conversion, from a distinct struct over it (16)
            type_parameter,       // a generic's type parameter: `T(7)`, `T.MAXIMUM` (14, plans/006-abstraction 03)
            generic_type,         // a generic struct's or enum's instance: `outcome[int].done(3)` (03 R8)
            value,                // any other operand
            count,
        };

        struct _callee_t
        {
            symbol_t symbol;
            symbol_t found; // what the name found, an import when it differs from `symbol`
            uint32_t operand_node;
            uint32_t callee;      // the first suffix after the callee
            uint32_t callee_node; // the callee's name, a qualified name's second part
            _callee_form_t form;
        };

        // A handler sets `next` to the first suffix it left, or to _NO_SUFFIXES when the postfix ends with it.
        using _callee_handler_t = _operand_t (*)(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t expected, uint32_t *next);

        constexpr uint32_t _NO_SUFFIXES = UINT32_MAX;

        // A callee named by its symbol: the import's use when it found the symbol through one, and its own.
        PYCO_SCRIPT_NOINLINE static void _callee_used(_checker_t *checker, const _context_t &context, const _callee_t &callee, uint32_t recorded)
        {
            if (callee.found._value != 0 && callee.found._value != callee.symbol._value)
            {
                _use(checker, callee.found); // the import's own use
            }
            _use(checker, callee.symbol);
            _record_symbol(context, recorded, callee.symbol);
        }

        // A built-in type, a built-in function or a script function as a callee: the name is what the suffix after it
        // means, never a value of its own.
        PYCO_SCRIPT_NOINLINE static void _function_named(_checker_t *checker, const _context_t &context, const _callee_t &callee)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            _built_in_type_used(checker, context, _row(checker, callee.symbol), _range(context, callee.callee_node));
        }

        // A function's form by its kind, its built-in and the suffixes after it, in the order of 02's rules: nothing
        // is checked or reported here.
        static _callee_form_t _function_form(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t function, uint32_t callee)
        {
            const symbol_row_t &row = _row(checker, function);
            built_in_t built_in = row.built_in;
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t first_suffix = syntax::child(context.tree, node, callee);
            syntax::node_kind_t suffix_kind = _kind(context, first_suffix);
            if (row.kind == symbol_kind_t::built_in_type)
            {
                return _callee_form_t::built_in_type;
            }
            if (row.kind == symbol_kind_t::function)
            {
                // A call, in a body or in a constant expression, where it runs at compile time (18, V15, plans/
                // 006-abstraction 04 R4): checked as a body's call either way.
                if (suffix_kind == syntax::node_kind_t::arguments)
                {
                    return _callee_form_t::script_call;
                }
                // A generic's type arguments written, then its arguments (14, plans/006-abstraction 03 R5).
                if ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && count > callee + 1 && _kind(context, syntax::child(context.tree, node, callee + 1)) == syntax::node_kind_t::arguments)
                {
                    return _callee_form_t::script_call;
                }
                // No call: a generic's type arguments make its instance a value (14, 03 R17), and any suffix but a
                // bracket follows the function as a value (12), which has no member and no element.
                return suffix_kind != syntax::node_kind_t::bracket || (row.flags & SYMBOL_GENERIC) ? _callee_form_t::script_value : _callee_form_t::script_unsupported;
            }
            if (is_strings_function(built_in))
            {
                return _callee_form_t::strings_function;
            }
            if (built_in == built_in_t::checked_convert || built_in == built_in_t::saturating_convert || built_in == built_in_t::wrapping_convert || built_in == built_in_t::bit_cast)
            {
                if (suffix_kind == syntax::node_kind_t::bracket && (count < callee + 2 || _kind(context, syntax::child(context.tree, node, callee + 1)) != syntax::node_kind_t::arguments) &&
                    syntax::child_count(context.tree, first_suffix) == 1)
                {
                    return _callee_form_t::conversion_value;
                }
                if (suffix_kind != syntax::node_kind_t::bracket || count < callee + 2 || _kind(context, syntax::child(context.tree, node, callee + 1)) != syntax::node_kind_t::arguments)
                {
                    return _callee_form_t::conversion_untyped;
                }
                return _callee_form_t::deliberate;
            }
            if (suffix_kind != syntax::node_kind_t::arguments)
            {
                return _callee_form_t::built_in_value;
            }
            if (built_in == built_in_t::assertion)
            {
                return context.requires_constant ? _callee_form_t::constant_assertion : _callee_form_t::assertion;
            }
            if (built_in == built_in_t::must)
            {
                return _callee_form_t::must;
            }
            if (is_math_function(built_in) && context.requires_constant)
            {
                return _callee_form_t::constant_math;
            }
            return _callee_form_t::built_in_call;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _built_in_type_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            return _type_postfix(checker, context, node, _row(checker, callee.symbol).type, callee.callee, callee.callee_node, next);
        }

        // A type parameter as a callee (14, plans/006-abstraction 03 R3, R4). In an instance it names its argument, a
        // type like any, whose conversion or limit it is, as in the code written by hand. In its generic: a limit needs
        // `numeric` and is a value of the parameter's type, `MAXIMUM` and `MINIMUM` alone, since `numeric` admits
        // integers; `T(7)` is the giving of the constant written out (R4); `T(value)` of a `T` is the value; any other
        // conversion between a `T` and another type is E1404 with no fix, as 14 gives `numeric` no conversion.
        PYCO_SCRIPT_NOINLINE static _operand_t _type_parameter_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            type_t type = _bound_type(checker, callee.symbol);
            if (!is_parameter(&checker->model->types, type))
            {
                return _type_postfix(checker, context, node, type, callee.callee, callee.callee_node, next);
            }
            uint32_t first_suffix = syntax::child(context.tree, node, callee.callee);
            syntax::node_kind_t suffix_kind = _kind(context, first_suffix);
            _record(context, callee.callee_node, type, {0});
            *next = callee.callee + 1;
            source::range_t through = _through(context, node, callee.callee);
            if (suffix_kind == syntax::node_kind_t::selector)
            {
                if (!_parameter_allows(checker, type, CONSTRAINT_NUMERIC, through))
                {
                    return ERROR_OPERAND;
                }
                core::string_view_t name = _text(checker, _token_range(context, _node(context, first_suffix).last_token));
                if (!core::equal(name, core::text("MAXIMUM")) && !core::equal(name, core::text("MINIMUM")))
                {
                    _no_constraint_allows(checker, through, "a type parameter under `numeric` has `MAXIMUM` and `MINIMUM` alone, since `numeric` admits integer types, which have no other limit");
                    return ERROR_OPERAND;
                }
                _record_resolution(context, first_suffix, resolution_t::limit);
                return {.type = type, .value = {0}};
            }
            if (suffix_kind != syntax::node_kind_t::arguments || syntax::child_count(context.tree, first_suffix) != 1)
            {
                diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, callee.callee_node));
                return ERROR_OPERAND;
            }
            uint32_t argument = syntax::child(context.tree, first_suffix, 0);
            _operand_t operand = _argument(checker, context, argument, type);
            if (same(operand.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            if (is_untyped(&checker->model->types, operand.type))
            {
                if (_adapt(checker, context, argument, _range(context, argument), &operand, type) != _adapted_t::adapted)
                {
                    return ERROR_OPERAND;
                }
            }
            else if (!same(operand.type, type))
            {
                _parameter_converted(checker, through);
                return ERROR_OPERAND;
            }
            _record(context, first_suffix, type, {0});
            return {.type = type, .value = {0}};
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _script_call_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            if (context.requires_constant)
            {
                // A call in a constant expression: a module constant's value is its run's (18, plans/006-abstraction
                // 04 R4, R9), the whole expression run, so nothing in it is folded for it; at any other place 04-2's.
                uint32_t call = syntax::child_count(context.tree, node) > callee.callee + 1 && _kind(context, syntax::child(context.tree, node, callee.callee)) == syntax::node_kind_t::bracket ? callee.callee + 1 : callee.callee;
                if (!checker->run_capable)
                {
                    _unsupported(checker, feature_t::compile_time_calls, context.file, _through(context, node, call));
                    return ERROR_OPERAND;
                }
                _run_owed(checker, context.file, _through(context, node, call));
            }
            if (_row(checker, callee.symbol).flags & SYMBOL_GENERIC)
            {
                return _generic_call(checker, context, node, callee.symbol, callee.callee, callee.callee_node, next); // 14, 03 R5
            }
            *next = callee.callee + 1;
            return _script_call(checker, context, callee.symbol, syntax::child(context.tree, node, callee.callee), _through(context, node, callee.callee));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _script_value_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee;
            if (_row(checker, callee.symbol).flags & SYMBOL_GENERIC)
            {
                return _generic_value(checker, context, node, callee.symbol, callee.callee, callee.callee_node, next);
            }
            return _symbol_operand(checker, context, callee.callee_node, callee.symbol);
        }

        // Whether a script function is written with type parameters. Its flag says so once its signature is made; a
        // constant that a type needs is checked before any signature is (the phases' order, until 04 makes them on
        // need, X9), so its definition says so there.
        static bool _written_generic(_checker_t *checker, symbol_t function)
        {
            const symbol_row_t &row = _row(checker, function);
            if (row.flags & SYMBOL_GENERIC)
            {
                return true;
            }
            if (row.kind != symbol_kind_t::function || (row.flags & (SYMBOL_INLINE | SYMBOL_INSTANCE)) || !has_place(row) || place_of(row).node == 0)
            {
                return false;
            }
            _context_t context = _context(checker, place_of(row).file);
            if (_kind(context, place_of(row).node) != syntax::node_kind_t::function_definition)
            {
                return false;
            }
            uint32_t at = _past_annotations(context, place_of(row).node) + _head_parts(context, place_of(row).node, false);
            return at < syntax::child_count(context.tree, place_of(row).node) && _kind(context, syntax::child(context.tree, place_of(row).node, at)) == syntax::node_kind_t::type_parameters;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _script_unsupported_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            uint32_t suffix = syntax::child(context.tree, node, callee.callee);
            bool generic = _written_generic(checker, callee.symbol);
            // A call is `script_call`'s, in a constant too (04 R4): here a bracket with no call after it.
            if (generic)
            {
                // A generic's instance as a value in a constant a type needs, before its signature is made: as any
                // function's value there, its type arguments resolved.
                _record_resolution(context, suffix, resolution_t::type_argument);
                for (uint32_t index = 0; index < syntax::child_count(context.tree, suffix); index++)
                {
                    PYCO_SCRIPT_UNUSED(_resolve_type(checker, context, syntax::child(context.tree, suffix, index)));
                }
                *next = callee.callee + 1;
                return _symbol_operand(checker, context, callee.callee_node, callee.symbol);
            }
            // Type arguments on a function of none: E1405 at its name with them (14, plans/006-abstraction 03 R13).
            diagnostics::report(checker->diagnostics, code_t::e1405, _through(context, node, callee.callee));
            _suffix_parts(checker, context, node, callee.callee + 1);
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _strings_function_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t expected, uint32_t *next)
        {
            _function_named(checker, context, callee);
            return _strings_postfix(checker, context, node, callee.symbol, _row(checker, callee.symbol).built_in, callee.callee, next, expected);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _conversion_value_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t expected, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee + 1;
            return _conversion_value(checker, context, node, callee.symbol, syntax::child(context.tree, node, callee.callee), expected);
        }

        // Without its type argument, which can't be inferred (14's E1401, 03 R13): at its name, as 22's `parse_int`'s
        // is, its manual fix writing the argument.
        PYCO_SCRIPT_NOINLINE static _operand_t _conversion_untyped_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *)
        {
            _function_named(checker, context, callee);
            diagnostics::report(checker->diagnostics, code_t::e1401, _range(context, callee.callee_node), core::text("T")); // 03 writes `saturating_convert[T]`
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("write the type argument after the conversion's name"));
            _suffix_parts(checker, context, node, callee.callee);
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _deliberate_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee + 2;
            return _deliberate(checker, context, _row(checker, callee.symbol).built_in, syntax::child(context.tree, node, callee.callee), syntax::child(context.tree, node, callee.callee + 1),
                               _through(context, node, callee.callee), _through(context, node, callee.callee + 1));
        }

        // Named as a value, a suffix after it (R18): a function value has no member and no element.
        PYCO_SCRIPT_NOINLINE static _operand_t _built_in_value_callee(_checker_t *checker, const _context_t &context, uint32_t, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee;
            return _built_in_function_value(checker, context, callee.callee_node, callee.symbol, TYPE_NONE, TYPE_NONE);
        }

        // A check, which gives no value: no constant expression holds one (02).
        PYCO_SCRIPT_NOINLINE static _operand_t _constant_assertion_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *)
        {
            _function_named(checker, context, callee);
            diagnostics::report(checker->diagnostics, code_t::e0209, _through(context, node, callee.callee));
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _assertion_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee + 1;
            return _assertion(checker, context, syntax::child(context.tree, node, callee.callee), _through(context, node, callee.callee));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _must_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee + 1;
            return _must(checker, context, syntax::child(context.tree, node, callee.callee), _through(context, node, callee.callee));
        }

        // A `math` call in a constant expression runs at compile time (18), as a script function's does (04 R9): a
        // module constant's owes its run and is checked as any call of it; at any other place 04-2's.
        PYCO_SCRIPT_NOINLINE static _operand_t _constant_math_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            if (!checker->run_capable)
            {
                _unsupported(checker, feature_t::compile_time_calls, context.file, _through(context, node, callee.callee));
                return ERROR_OPERAND;
            }
            _run_owed(checker, context.file, _through(context, node, callee.callee));
            *next = callee.callee + 1;
            return _built_in_call(checker, context, _row(checker, callee.symbol).built_in, syntax::child(context.tree, node, callee.callee), _through(context, node, callee.callee));
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _built_in_call_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _function_named(checker, context, callee);
            *next = callee.callee + 1;
            return _built_in_call(checker, context, _row(checker, callee.symbol).built_in, syntax::child(context.tree, node, callee.callee), _through(context, node, callee.callee));
        }

        // The arguments, indices and slice bounds of the suffixes from `first` on, after one beyond the subset: each
        // an expression in its own right, checked with no expected type (05 R9).
        PYCO_SCRIPT_NOINLINE static void _suffix_parts(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t first)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = first; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                syntax::node_kind_t kind = _kind(context, suffix);
                uint32_t parts = kind == syntax::node_kind_t::arguments || kind == syntax::node_kind_t::bracket || kind == syntax::node_kind_t::slice ? syntax::child_count(context.tree, suffix) : 0;
                for (uint32_t part = 0; part < parts; part++)
                {
                    uint32_t argument = syntax::child(context.tree, suffix, part);
                    syntax::node_kind_t argument_kind = _kind(context, argument);
                    bool marked = argument_kind == syntax::node_kind_t::mutable_argument || argument_kind == syntax::node_kind_t::reference_argument;
                    if (argument_kind != syntax::node_kind_t::named_argument)
                    {
                        _results_or_value(checker, context, marked ? syntax::child(context.tree, argument, 0) : argument, TYPE_ERROR); // no place to be judged against (AQ570)
                    }
                }
            }
        }

        // A vector's component or swizzle (15, 005/08 R5): one to four letters of `xyzw` or of `rgba`, one letter a
        // component of the component's type, more a swizzle, a vector of their count, in any order and with repeats;
        // constant when the vector is. A letter of the two sets mixed is E1502, a letter past the vector's count or a
        // name of more than four E1503, and any other name E0604. The selector records which it is (R5: a component
        // is a path, a field's step; a swizzle a value, or an assignment's target). A `quat`'s are `x y z w` alone,
        // `q.r` E1503 with that note (U3), its swizzles `vec`s (005/08-2).
        PYCO_SCRIPT_NOINLINE static _operand_t _vector_selector(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t token = _node(context, suffix).last_token;
            source::range_t range = _token_range(context, token);
            core::string_view_t name = _text(checker, range);
            type_t vector = representation(types, value.type);
            type_t component = TYPE_NONE;
            uint32_t count = math_components(types, vector, &component);
            bool quaternion = is_quaternion(types, vector);
            uint32_t indices[4] = {};
            bool mixed = false;
            uint32_t letters = vector_letters(name, indices, &mixed);
            bool lettered = letters != 0 || mixed || name.length > 4;
            for (uint32_t at = 0; at < name.length && lettered && !mixed; at++)
            {
                uint32_t ignored[4] = {};
                bool also = false;
                lettered = vector_letters({.data = name.data + at, .length = 1}, ignored, &also) == 1; // each a letter of a set
            }
            if (!lettered)
            {
                _no_member(checker, context.file, value.type, name, range);
                return ERROR_OPERAND;
            }
            if (mixed)
            {
                diagnostics::report(checker->diagnostics, code_t::e1502, range);
                return ERROR_OPERAND;
            }
            bool past = letters == 0; // more than four
            for (uint32_t at = 0; at < letters; at++)
            {
                past = past || indices[at] >= count;
            }
            bool colored = quaternion && letters != 0 && (name.data[0] == 'r' || name.data[0] == 'g' || name.data[0] == 'b' || name.data[0] == 'a');
            if (past || colored)
            {
                diagnostics::report(checker->diagnostics, code_t::e1503, range, name);
                if (letters == 0)
                {
                    diagnostics::note(checker->diagnostics, core::text("a swizzle names two to four components"));
                }
                else if (colored)
                {
                    diagnostics::note(checker->diagnostics, core::text("a `quat`'s components are `x y z w`: a quaternion is no color"));
                }
                return ERROR_OPERAND;
            }
            if (letters == 1)
            {
                _record_resolution(context, suffix, resolution_t::vector_component);
                value_t folded = value.value._value != 0 ? member(checker->model, value.value, indices[0]) : value_t{0};
                _record(context, suffix, component, folded);
                return {.type = component, .value = folded};
            }
            type_t swizzled = vector_of(component, letters);
            _record_resolution(context, suffix, resolution_t::vector_swizzle);
            value_t folded = {0};
            if (value.value._value != 0)
            {
                value_t members[4] = {};
                for (uint32_t at = 0; at < letters; at++)
                {
                    members[at] = member(checker->model, value.value, indices[at]);
                }
                folded = _structure_value(checker, swizzled, {.data = members, .count = letters});
            }
            _record(context, suffix, swizzled, folded);
            return {.type = swizzled, .value = folded};
        }

        // A matrix's column (15, 005/08-2): `c0` to `c2`, and `c3` of a `mat4`, a `vec` of its count, a path as a
        // field's (R2), constant when the matrix is. `c3` of a `mat3` is E1503; any other name E0604, with the
        // columns' names, since a matrix has no component letters.
        PYCO_SCRIPT_NOINLINE static _operand_t _matrix_selector(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t token = _node(context, suffix).last_token;
            source::range_t range = _token_range(context, token);
            core::string_view_t name = _text(checker, range);
            type_t matrix = representation(types, value.type);
            uint32_t index = 0;
            bool column = name.length == 2 && name.data[0] == 'c' && component_index(name, &index);
            if (!column)
            {
                _no_member(checker, context.file, value.type, name, range);
                diagnostics::note(checker->diagnostics, core::text(matrix_count(types, matrix) == 3 ? "a `mat3`'s columns are `c0`, `c1` and `c2`" : "a `mat4`'s columns are `c0` to `c3`"));
                return ERROR_OPERAND;
            }
            if (index >= matrix_count(types, matrix))
            {
                diagnostics::report(checker->diagnostics, code_t::e1503, range, name);
                diagnostics::note(checker->diagnostics, core::text("a `mat3`'s columns are `c0`, `c1` and `c2`"));
                return ERROR_OPERAND;
            }
            type_t vector = matrix_column(types, matrix);
            _record_resolution(context, suffix, resolution_t::vector_component);
            value_t folded = value.value._value != 0 ? member(checker->model, value.value, index) : value_t{0};
            _record(context, suffix, vector, folded);
            return {.type = vector, .value = folded};
        }

        // A property of a handle (20 "Properties"): a call of its getter, so a constant that reads one ends its run
        // there (E1801). One that a plain `=` writes whole is not read.
        static _operand_t _property_read(_checker_t *checker, const _context_t &context, uint32_t suffix, symbol_t property)
        {
            type_t type = _row(checker, property).type;
            _record_symbol(context, suffix, property);
            _record(context, suffix, type, {0});
            if (checker->current == nullptr || checker->current->set_alone != suffix)
            {
                _use_property(checker, property, false);
            }
            if (context.requires_constant && checker->run_capable)
            {
                _run_owed(checker, context.file, _range(context, suffix));
            }
            else if (context.requires_constant)
            {
                _unsupported(checker, feature_t::compile_time_calls, context.file, _range(context, suffix));
                return ERROR_OPERAND;
            }
            return {.type = type, .value = {0}};
        }

        // A field of a value (06 "Fields"): of a struct, by its name, and constant when the value is; E0604 for a name
        // the type does not have, a scalar's every name. The field is recorded at the selector, which names it. A
        // vector's are its components and swizzles (005/08 R5), a `quat`'s too, and a matrix's its columns.
        PYCO_SCRIPT_NOINLINE static _operand_t _field_read(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value)
        {
            if (is_matrix(&checker->model->types, representation(&checker->model->types, value.type)))
            {
                return _matrix_selector(checker, context, suffix, value);
            }
            if (is_math_type(&checker->model->types, representation(&checker->model->types, value.type)))
            {
                return _vector_selector(checker, context, suffix, value);
            }
            uint32_t token = _node(context, suffix).last_token;
            core::name_t name = {core::at(&context.tree->tokens.tokens, token).payload};
            symbol_t found = _type_member(checker, value.type, name);
            symbol_t field = found._value != 0 && _row(checker, found).kind == symbol_kind_t::field ? found : symbol_t{0};
            if (found._value != 0 && _row(checker, found).kind == symbol_kind_t::property)
            {
                return _property_read(checker, context, suffix, found);
            }
            if (found._value != 0 && _row(checker, found).kind == symbol_kind_t::unsupported_definition)
            {
                _unsupported(checker, _row(checker, found).feature, context.file, _token_range(context, token)); // a member of the host's this version can't use yet
                return ERROR_OPERAND;
            }
            if (field._value == 0)
            {
                _no_member(checker, context.file, value.type, core::text_of(checker->interner, name), _token_range(context, token));
                return ERROR_OPERAND;
            }
            _record_symbol(context, suffix, field);
            _use(checker, field);
            const symbol_row_t &row = _row(checker, field);
            if (_field_in_error(row))
            {
                return ERROR_OPERAND;
            }
            value_t folded = value.value._value != 0 ? member(checker->model, value.value, field_index(checker->model, field)) : value_t{0};
            _record(context, suffix, row.type, folded);
            return {.type = row.type, .value = folded};
        }

        // A built-in type's method called in a constant expression runs at compile time as a script's does (18, AQ605):
        // its owner owes the run. `length()` alone is folded, its receiver's value known or owed a run already. Where
        // no run can be had, the value stays unknown, and nothing asks for it as a constant's.
        static void _built_in_method_runs(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index)
        {
            if (context.requires_constant && checker->run_capable)
            {
                _run_owed(checker, context.file, _through(context, node, index + 1));
            }
        }

        // A method's call (06 "Methods"): its selector at suffix `index` of `node`, its arguments after it, the value
        // before the selector its receiver. A mutable method's receiver must be assignable (E0609 at it, R2), and is
        // written there; a declared method's call is a use of its receiver, mutable or not, as a `&mutable` argument
        // is (02, AQ261), so its read stays counted. Both kinds hold its path for E0511 (R3).
        PYCO_SCRIPT_NOINLINE static _operand_t _method_call(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, symbol_t method)
        {
            uint32_t suffix = syntax::child(context.tree, node, index);
            uint32_t arguments = syntax::child(context.tree, node, index + 1);
            if (!_signature_needed(checker, method))
            {
                // A method or a member found by its receiver's type, its signature made by need (006/04 R15, R17),
                // still being made in this node's cycle: quietly in error, the cycle's E0210 the report.
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (context.requires_constant)
            {
                // A method's call in a constant expression runs at compile time (18, 04 R4): a module constant's owes
                // its run; at any other place 04-2's.
                if (!checker->run_capable)
                {
                    _unsupported(checker, feature_t::compile_time_calls, context.file, _through(context, node, index + 1));
                    _suffix_parts(checker, context, node, index + 1);
                    return ERROR_OPERAND;
                }
                _run_owed(checker, context.file, _through(context, node, index + 1));
            }
            _record_symbol(context, suffix, method);
            _record_resolution(context, arguments, resolution_t::method_call);
            _use(checker, method);
            bool mutable_method = _row(checker, method).flags & SYMBOL_MUTABLE;
            symbol_t variable = mutable_method ? _prefix_variable(checker, context, node, index) : _receiver_variable(checker, context, node, index);
            if (mutable_method && _map_index_suffix(checker, context, node, index) != 0)
            {
                // `scores[key]?.raise()` would change the copy the index reads (09, AQ620).
                _written_through_map(checker, _through(context, node, index + 1));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (mutable_method && (variable._value == 0 || !_writable(checker, variable)))
            {
                _receiver_refused(checker, context, node, index, variable);
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (mutable_method)
            {
                // Written as well as used (AQ261): the base's read, counted as it was checked, stays.
                symbol_row_t &row = _row(checker, variable);
                row.writes++;
                _wrote_in_place(checker, context, node, variable);
            }
            _receiver_path_t receiver = {.node = node, .suffixes = index, .variable = variable, .mutable_reference = mutable_method};
            _operand_t result = _arguments_of(checker, context, method, arguments, _through(context, node, index + 1), &receiver);
            if (same(result.type, TYPE_ERROR))
            {
                _suffix_parts(checker, context, node, index + 2);
            }
            return result;
        }

        // A member of an interface value (13, plans/006-abstraction 02 R6, R8): E0604 for a name it does not have,
        // with the nearest member; a call's arguments checked against the member's signature, a `mutable` member on an
        // assignable value alone (E0609, E1201 on a capture), as a method's are, its selector recording the member and
        // its arguments `method_call`, which the builder tells from a method's by the symbol's kind. A member named and
        // not called is E1202, as a method is: 12's function values are of functions.
        PYCO_SCRIPT_NOINLINE static _operand_t _member_call(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t suffix = syntax::child(context.tree, node, index);
            symbol_t member = _member(checker, {interface_symbol(types, value.type)}, name);
            if (member._value == 0 || _row(checker, member).kind != symbol_kind_t::member)
            {
                uint32_t token = _node(context, suffix).last_token;
                _no_member(checker, context.file, value.type, core::text_of(checker->interner, name), _token_range(context, token));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (!called)
            {
                _record_symbol(context, suffix, member);
                _use(checker, member);
                return _method_value(checker, context, node, index);
            }
            return _method_call(checker, context, node, index, member);
        }

        // A member of a type parameter's interface constraints (14, plans/006-abstraction 03 R2, R15): found in each
        // constraint in order, and checked as an interface value's member call is, the receiver's `mutable` rule and
        // all; in an instance the argument's own method is called, with no dispatch (X7). No constraint giving the name
        // is E1404, since only a constraint gives a type parameter a method.
        PYCO_SCRIPT_NOINLINE static _operand_t _constraint_member_call(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            const symbol_row_t &parameter = _row(checker, {parameter_symbol(types, value.type)});
            symbol_t member = {0};
            for (uint32_t at = parameter.first_field; at < parameter.first_field + parameter.field_count && member._value == 0; at++)
            {
                symbol_t found = _member(checker, {interface_symbol(types, checker->model->constraint_interfaces.data[at])}, name);
                member = found._value != 0 && _row(checker, found).kind == symbol_kind_t::member ? found : member;
            }
            if (member._value == 0)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                _no_constraint_allows(checker, _token_range(context, _node(context, suffix).last_token), "a type parameter has the methods of its interface constraints alone, and none of them has this one");
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (!called)
            {
                _record_symbol(context, syntax::child(context.tree, node, index), member);
                _use(checker, member);
                return _method_value(checker, context, node, index);
            }
            return _method_call(checker, context, node, index, member);
        }

        // A plain `.` on an optional (08): `.unwrap()` is E0805, its machine fix `must(...)` around what it unwraps;
        // anything else E0802 at the optional, whose value is taken out first. The suffixes after it are checked.
        PYCO_SCRIPT_NOINLINE static void _optional_member(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name)
        {
            source::range_t prefix = index > 1 ? _through(context, node, index - 1) : _range(context, syntax::child(context.tree, node, 0));
            bool unwrap = called && core::equal(core::text_of(checker->interner, name), core::text("unwrap")) && syntax::child_count(context.tree, syntax::child(context.tree, node, index + 1)) == 0;
            if (unwrap)
            {
                source::range_t written = _span(_range(context, syntax::child(context.tree, node, index)), _range(context, syntax::child(context.tree, node, index + 1)));
                diagnostics::report(checker->diagnostics, code_t::e0805, written);
                core::string_builder_t *fixed = _scratch(checker);
                if (!core::append(fixed, core::text("must(")) || !core::append(fixed, _text(checker, prefix)) || !core::append(fixed, core::text(")")))
                {
                    _refused(checker);
                }
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `must`"));
                diagnostics::edit(checker->diagnostics, _span(prefix, written), core::view(fixed));
            }
            else
            {
                diagnostics::report(checker->diagnostics, code_t::e0802, prefix);
            }
            _suffix_parts(checker, context, node, index + 1);
        }

        static _operand_t _string_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value);
        static _operand_t _array_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value);
        static _operand_t _map_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value);
        static _operand_t _array_access(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value, source::range_t indexed);
        static bool _outside_fixed(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t at, uint64_t length);

        // Whether `name` on a value of `type` is one of a string's own methods (10): on a string, and on a distinct one
        // that has none of its own by that name, since it keeps its base's beside its own and no two share a name
        // (E0610, AQ639).
        static bool _of_a_string(_checker_t *checker, type_t type, core::name_t name)
        {
            return is_string(&checker->model->types, type) && _type_member(checker, type, name)._value == 0;
        }

        // A method that its module keeps to itself (17, AQ711), named by the selector at `suffix` in another: E0604 at
        // its name, whose note says that it is there. The module is the one the call is written in, so a generic's own
        // calls stand for whoever asked for the instance; and an instance is held to nothing here, its generic's code
        // being checked already, since what a constraint asks for is bound where the type arguments are given, a
        // private method of theirs too.
        static bool _private_method(_checker_t *checker, const _context_t &context, uint32_t suffix, type_t type, symbol_t method)
        {
            if (checker->instance_table != nullptr || method._value == 0 || _row(checker, method).kind != symbol_kind_t::method || (_row(checker, method).flags & SYMBOL_EXPORTED) || _row(checker, method).module == context.module)
            {
                return false;
            }
            core::string_view_t name = core::text_of(checker->interner, _row(checker, method).name);
            diagnostics::report(checker->diagnostics, code_t::e0604, _token_range(context, _node(context, suffix).last_token), name);
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("`")) || !append_type_name(note, &checker->model->types, type) || !core::append(note, core::text(".")) || !core::append(note, name) || !core::append(note, core::text("` exists but is not exported")))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            return true;
        }

        // `maybe?.field` and `maybe?.method()` (08): on an optional alone, E0804 at the `?.` otherwise; its own step,
        // its value's field read or method called, the result an optional of its type, kept at one level, so a method
        // giving `?int` gives `?int`. A method that returns nothing is a statement's (E0514 as a value), and one
        // returning several is E0514 here, having no one value to wrap. A constant's empty optional gives `none`. On a
        // `?string`, the string's own methods (AQ142); on an optional array, fixed array or map, its own (AQ614), a
        // writing one on an assignable optional.
        PYCO_SCRIPT_NOINLINE static _operand_t _optional_step(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t suffix = syntax::child(context.tree, node, index);
            uint32_t count = syntax::child_count(context.tree, node);
            bool called = index + 1 < count && _kind(context, syntax::child(context.tree, node, index + 1)) == syntax::node_kind_t::arguments;
            if (!is_optional(types, value.type))
            {
                diagnostics::report(checker->diagnostics, code_t::e0804, _token_range(context, _node(context, suffix).first_token));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            _owned(checker, checker->owner, _owned_t::stepped, value.type._value); // its type, which no node of its own records
            bool known = value.value._value != 0;
            bool present = known && constant(checker->model, member(checker->model, value.value, 1)).bits != 0;
            _operand_t inner = {.type = optional_value(types, value.type), .value = present ? member(checker->model, value.value, 0) : value_t{0}};
            core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, suffix).last_token).payload};
            symbol_t found = is_interface(types, inner.type) || is_parameter(types, inner.type) ? symbol_t{0} : _type_member(checker, inner.type, name);
            _operand_t result = ERROR_OPERAND;
            if (is_parameter(types, inner.type))
            {
                // A `?T`'s member through `?.` (03 R2): the constraint's member, its result wrapped as a method's is.
                if (called && index >= 2 && _kind(context, syntax::child(context.tree, node, index - 1)) == syntax::node_kind_t::arguments)
                {
                    _record(context, syntax::child(context.tree, node, index - 1), value.type, value.value);
                }
                result = _constraint_member_call(checker, context, node, index, called, name, inner);
                if (same(result.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
            }
            else if (is_interface(types, inner.type))
            {
                // A member's call through `?.` (plans/006-abstraction 02, ruled 2026-11-23 09:06): its checks a member
                // call's, the call made in place on the payload, its result wrapped as a method's is; its errors end
                // the postfix there.
                if (called && index >= 2 && _kind(context, syntax::child(context.tree, node, index - 1)) == syntax::node_kind_t::arguments)
                {
                    _record(context, syntax::child(context.tree, node, index - 1), value.type, value.value);
                }
                result = _member_call(checker, context, node, index, called, name, inner);
                if (same(result.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
            }
            else if (_of_a_string(checker, inner.type, name))
            {
                // A string's own methods, on the value when it is there (AQ142): `maybe?.find("b")` is a `?int`. Its
                // errors end the postfix there, as the method's own do on a string.
                result = _string_method(checker, context, node, index, called, name, inner);
                if (same(result.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
            }
            else if (is_array(types, inner.type) || is_fixed(types, inner.type) || is_map(types, inner.type))
            {
                // An array's or a map's own methods, on the value where the optional holds it (AQ614), a writing one's
                // receiver the optional's path. Its errors end the postfix there, as the method's own do.
                result = is_map(types, inner.type) ? _map_method(checker, context, node, index, called, name, inner) : _array_method(checker, context, node, index, called, name, inner);
                if (same(result.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
            }
            else if (_private_method(checker, context, suffix, inner.type, found))
            {
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            else if (found._value != 0 && _row(checker, found).kind == symbol_kind_t::method)
            {
                if (!called)
                {
                    return _method_value(checker, context, node, index);
                }
                if (index >= 2 && _kind(context, syntax::child(context.tree, node, index - 1)) == syntax::node_kind_t::arguments)
                {
                    _record(context, syntax::child(context.tree, node, index - 1), value.type, value.value);
                }
                found = _instance_member(checker, inner.type, found, _through(context, node, index + 1));
                result = found._value != 0 ? _method_call(checker, context, node, index, found) : ERROR_OPERAND;
            }
            else
            {
                result = _field_read(checker, context, suffix, inner);
            }
            if (same(result.type, TYPE_ERROR))
            {
                _suffix_parts(checker, context, node, index + (called ? 2 : 1));
                return ERROR_OPERAND;
            }
            if (_is_results(checker, result.type))
            {
                if (result_count(types, result.type) == 0)
                {
                    return result;
                }
                diagnostics::report(checker->diagnostics, code_t::e0514, _through(context, node, index + 1));
                return ERROR_OPERAND;
            }
            type_t type = is_step_optional(types, result.type) ? result.type : _optional_type(checker, result.type);
            // A refused interning makes no optional, which a fold below would read as one (AQ154: `none`'s value made
            // of an error type asserted, the generator's refused pass on a constant's `?.`). The refusal is reported.
            if (same(type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            value_t folded = {0};
            // A step that calls a method is constant only where a constant is required (18, AQ244), even through an
            // empty optional, whose call never runs: no check on a constant operand sees it in a body.
            if (known && !present && (!called || context.requires_constant))
            {
                folded = _none_value(checker, type);
            }
            else if (result.value._value != 0)
            {
                const value_t members[] = {result.value, _typed_value(checker, TYPE_BOOL, 1)};
                folded = is_step_optional(types, result.type) ? result.value : _structure_value(checker, type, {.data = members, .count = 2});
            }
            if (!called)
            {
                _record(context, suffix, type, folded);
            }
            return {.type = type, .value = folded};
        }

        // A map's methods (09, 005/07 R5): `length()` an `int`, folded on a constant where one is required;
        // `contains(key)` a `bool`; `remove(key)` a `?V` and `clear()`, each writing its receiver, a `&mutable`
        // argument as an array's writing methods' (assignable, E0609; written, held while its argument is checked,
        // E0511); `keys()` a `[]K` and `values()` a `[]V`, in insertion order. A key adapts to the map's key type
        // (E0316 otherwise). `len()`, `size()`, `count()` and `length` without parentheses are E0911, as an array's.
        PYCO_SCRIPT_NOINLINE static _operand_t _map_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t suffix = syntax::child(context.tree, node, index);
            uint32_t token = _node(context, suffix).last_token;
            core::string_view_t text = core::text_of(checker->interner, name);
            bool spelled = core::equal(text, core::text("len")) || core::equal(text, core::text("size")) || core::equal(text, core::text("count"));
            if (spelled || (!called && core::equal(text, core::text("length"))))
            {
                source::range_t written = called ? _span(_token_range(context, token), _range(context, syntax::child(context.tree, node, index + 1))) : _token_range(context, token);
                diagnostics::report(checker->diagnostics, code_t::e0911, _token_range(context, token));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `length()`"));
                diagnostics::edit(checker->diagnostics, written, core::text("length()"));
                _suffix_parts(checker, context, node, index + (called ? 2 : 1));
                return ERROR_OPERAND;
            }
            struct method_t
            {
                const char *name;
                resolution_t resolution;
                uint32_t arguments;
            };
            static const method_t METHODS[] = {
                {"length", resolution_t::map_length, 0}, {"contains", resolution_t::map_contains, 1}, {"remove", resolution_t::map_remove, 1},
                {"clear", resolution_t::map_clear, 0},   {"keys", resolution_t::map_keys, 0},         {"values", resolution_t::map_values, 0},
            };
            const method_t *method = nullptr;
            for (const method_t &candidate : METHODS)
            {
                method = method == nullptr && core::equal(text, core::text(candidate.name)) ? &candidate : method;
            }
            if (method == nullptr)
            {
                _no_member(checker, context.file, value.type, text, _token_range(context, token));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (!called)
            {
                return _method_value(checker, context, node, index);
            }
            resolution_t resolution = method->resolution;
            uint32_t arguments = syntax::child(context.tree, node, index + 1);
            source::range_t call = _through(context, node, index + 1);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _record_resolution(context, arguments, resolution);
            // The receiver's map type at the method's selector, which the IR builder reads, as an array's (005/06-1).
            _record(context, syntax::child(context.tree, node, index), value.type, {0});
            if (resolution != resolution_t::map_length)
            {
                _built_in_method_runs(checker, context, node, index);
            }
            type_t key = map_key(types, value.type);
            type_t held = map_value(types, value.type);
            if (count != method->arguments)
            {
                for (uint32_t at = 0; at < count; at++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, at), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            symbol_t variable = {0};
            uint32_t first_held = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            bool failed = false;
            if (writes_receiver(resolution))
            {
                variable = _prefix_variable(checker, context, node, index);
                if (_map_index_suffix(checker, context, node, index) != 0)
                {
                    _written_through_map(checker, call); // `scores[key]?.push(1)` would change the copy the index reads (09)
                    _suffix_parts(checker, context, node, index + 1);
                    return ERROR_OPERAND;
                }
                if (variable._value == 0 || !_writable(checker, variable))
                {
                    _receiver_refused(checker, context, node, index, variable);
                    _suffix_parts(checker, context, node, index + 2);
                    return ERROR_OPERAND;
                }
                symbol_row_t &row = _row(checker, variable);
                row.writes++;
                _wrote_in_place(checker, context, node, variable);
                uint32_t serial = ++checker->calls;
                failed = !_exclusive(checker, context, serial, _held_receiver(checker, context, node, index, variable, serial, true));
            }
            else if (count > 0)
            {
                _hold_receiver(checker, context, node, index);
            }
            if (count == 1)
            {
                uint32_t argument = syntax::child(context.tree, arguments, 0);
                _operand_t given = _argument(checker, context, argument, key);
                if (!same(given.type, TYPE_ERROR))
                {
                    _adapted_t adapted = _adapt(checker, context, argument, _range(context, argument), &given, key);
                    if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(given.type, key)))
                    {
                        diagnostics::report(checker->diagnostics, _mismatch_code(checker, given.type, key, code_t::e0316), _range(context, argument));
                        failed = true;
                    }
                    failed = failed || adapted == _adapted_t::failed;
                }
                failed = failed || same(given.type, TYPE_ERROR);
            }
            _release(checker, first_held, first_field);
            if (failed)
            {
                return ERROR_OPERAND;
            }
            switch (resolution)
            {
            case resolution_t::map_length:
            {
                // A method's call is constant only where a constant is required (18, AQ244).
                value_t folded = context.requires_constant && value.value._value != 0 ? _typed_value(checker, TYPE_INT32, array_length(checker->model, value.value)) : value_t{0};
                return {.type = TYPE_INT32, .value = folded};
            }
            case resolution_t::map_contains:
                return {.type = TYPE_BOOL, .value = {0}};
            case resolution_t::map_remove:
            {
                type_t removed = _optional_type(checker, held);
                return same(removed, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = removed, .value = {0}};
            }
            case resolution_t::map_keys:
            case resolution_t::map_values:
            {
                type_t listed = _array_type(checker, resolution == resolution_t::map_keys ? key : held);
                if (same(listed, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                _record(context, arguments, listed, {0}); // the array's type, which the IR builder will read
                return {.type = listed, .value = {0}};
            }
            default:
                return {.type = _no_results(checker), .value = {0}};
            }
        }

        // Whether a type is one `sort` orders (11): an integer, a float or a string, or a distinct type of one.
        static bool _ordered(const type_table_t *types, type_t type)
        {
            type_t ordered = operand_representation(types, type);
            return is_integer(types, ordered) || is_float(types, ordered) || is_string(types, ordered);
        }

        // Whether `+` adds two of a type, and gives it, so that an array of them has a `sum` (09, 15): a number, a
        // vector, a quaternion, a matrix, or a distinct type of one; a type parameter's under `numeric` (14).
        static bool _summed(const _checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            const type_t held = representation(types, type);
            return is_parameter(types, type) ? _parameter_has(checker, type, CONSTRAINT_NUMERIC) : is_numeric(types, operand_representation(types, type)) || is_vector(types, held) || is_quaternion(types, held) || is_matrix(types, held);
        }

        // Whether `min(a, b)` takes two of a type, so that an array of them has a least and a greatest (03, 15): a
        // number, a vector, or a distinct type of one; a type parameter's under `numeric`.
        static bool _bounded(const _checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            return is_parameter(types, type) ? _parameter_has(checker, type, CONSTRAINT_NUMERIC) : is_numeric(types, operand_representation(types, type)) || is_vector(types, representation(types, type));
        }

        // ---- built-in methods as members (plans/006-abstraction 02 R16, U1)
        // ------------------------------------------

        // A part of a built-in method's signature, by its receiver's types: `T` an array's or a fixed array's element,
        // `K` and `V` a map's key and value.
        enum class _part_t : uint8_t
        {
            none,             // no result
            int32,            // `int`
            integer,          // an index or a count of any integer type, the member's choosing (R16)
            uint8,            // `uint8`
            boolean,          // `bool`
            string,           // `string`
            element,          // `T`
            key,              // `K`
            key_function,     // `sort_by`'s key, `function(T) K` or `function(&T) K`, `K` ordered (01 R13)
            optional_int,     // `?int`
            string_array,     // `[]string`
            optional_element, // `?T`
            own,              // the receiver's own type, `reversed`'s
            key_array,        // `[]K`
            value_array,      // `[]V`
            optional_value,   // `?V`
        };

        enum class _owner_t : uint8_t
        {
            string,
            array,
            fixed,
            map,
        };

        enum class _need_t : uint8_t
        {
            none,
            equality, // its elements' `==` (R20)
            order,    // its elements ordered, as `sort` orders them (11)
            addition, // its elements added by `+` (`_summed`)
            bounds,   // its elements taken by `min(a, b)` (`_bounded`)
        };

        // A built-in method of 09 and 10 as a member sees it (the reading's U1 table): its receiver, its name, its
        // resolution, which says whether it writes its receiver (`mutable`), its parameters and result, and what it
        // needs.
        struct _built_in_method_t
        {
            _owner_t owner;
            const char *name;
            resolution_t resolution;
            uint8_t parameter_count;
            _part_t parameters[2];
            _part_t result;
            _need_t need;
        };

        static const _built_in_method_t _BUILT_IN_METHODS[] = {
            {_owner_t::string, "length", resolution_t::string_length, 0, {}, _part_t::int32, _need_t::none},
            {_owner_t::string, "byte", resolution_t::string_byte, 1, {_part_t::int32}, _part_t::uint8, _need_t::none},
            {_owner_t::string, "find", resolution_t::string_find, 1, {_part_t::string}, _part_t::optional_int, _need_t::none},
            {_owner_t::string, "contains", resolution_t::string_contains, 1, {_part_t::string}, _part_t::boolean, _need_t::none},
            {_owner_t::string, "starts_with", resolution_t::string_starts_with, 1, {_part_t::string}, _part_t::boolean, _need_t::none},
            {_owner_t::string, "ends_with", resolution_t::string_ends_with, 1, {_part_t::string}, _part_t::boolean, _need_t::none},
            {_owner_t::string, "trim", resolution_t::string_trim, 0, {}, _part_t::string, _need_t::none},
            {_owner_t::string, "split", resolution_t::string_split, 1, {_part_t::string}, _part_t::string_array, _need_t::none},
            {_owner_t::array, "length", resolution_t::array_length, 0, {}, _part_t::int32, _need_t::none},
            {_owner_t::array, "push", resolution_t::array_push, 1, {_part_t::element}, _part_t::none, _need_t::none},
            {_owner_t::array, "pop", resolution_t::array_pop, 0, {}, _part_t::element, _need_t::none},
            {_owner_t::array, "last", resolution_t::array_last, 0, {}, _part_t::optional_element, _need_t::none},
            {_owner_t::array, "insert", resolution_t::array_insert, 2, {_part_t::integer, _part_t::element}, _part_t::none, _need_t::none},
            {_owner_t::array, "remove", resolution_t::array_remove, 1, {_part_t::integer}, _part_t::element, _need_t::none},
            {_owner_t::array, "clear", resolution_t::array_clear, 0, {}, _part_t::none, _need_t::none},
            {_owner_t::array, "reserve", resolution_t::array_reserve, 1, {_part_t::integer}, _part_t::none, _need_t::none},
            {_owner_t::array, "contains", resolution_t::array_contains, 1, {_part_t::element}, _part_t::boolean, _need_t::equality},
            {_owner_t::array, "index_of", resolution_t::array_index_of, 1, {_part_t::element}, _part_t::optional_int, _need_t::equality},
            {_owner_t::array, "sort", resolution_t::array_sort, 0, {}, _part_t::none, _need_t::order},
            {_owner_t::array, "sort_by", resolution_t::array_sort_by, 1, {_part_t::key_function}, _part_t::none, _need_t::none},
            {_owner_t::array, "reversed", resolution_t::array_reversed, 0, {}, _part_t::own, _need_t::none},
            {_owner_t::array, "sum", resolution_t::array_sum, 0, {}, _part_t::element, _need_t::addition},
            {_owner_t::array, "min", resolution_t::array_least, 0, {}, _part_t::optional_element, _need_t::bounds},
            {_owner_t::array, "max", resolution_t::array_greatest, 0, {}, _part_t::optional_element, _need_t::bounds},
            {_owner_t::array, "fill", resolution_t::array_fill, 1, {_part_t::element}, _part_t::none, _need_t::none},
            {_owner_t::array, "swap", resolution_t::array_swap, 2, {_part_t::integer, _part_t::integer}, _part_t::none, _need_t::none},
            // A fixed array's, those that change no length (09, 005/06 R2).
            {_owner_t::fixed, "length", resolution_t::array_length, 0, {}, _part_t::int32, _need_t::none},
            {_owner_t::fixed, "contains", resolution_t::array_contains, 1, {_part_t::element}, _part_t::boolean, _need_t::equality},
            {_owner_t::fixed, "index_of", resolution_t::array_index_of, 1, {_part_t::element}, _part_t::optional_int, _need_t::equality},
            {_owner_t::fixed, "sort", resolution_t::array_sort, 0, {}, _part_t::none, _need_t::order},
            {_owner_t::fixed, "sort_by", resolution_t::array_sort_by, 1, {_part_t::key_function}, _part_t::none, _need_t::none},
            {_owner_t::fixed, "reversed", resolution_t::array_reversed, 0, {}, _part_t::own, _need_t::none},
            {_owner_t::fixed, "sum", resolution_t::array_sum, 0, {}, _part_t::element, _need_t::addition},
            {_owner_t::fixed, "min", resolution_t::array_least, 0, {}, _part_t::optional_element, _need_t::bounds},
            {_owner_t::fixed, "max", resolution_t::array_greatest, 0, {}, _part_t::optional_element, _need_t::bounds},
            {_owner_t::fixed, "fill", resolution_t::array_fill, 1, {_part_t::element}, _part_t::none, _need_t::none},
            {_owner_t::fixed, "swap", resolution_t::array_swap, 2, {_part_t::integer, _part_t::integer}, _part_t::none, _need_t::none},
            {_owner_t::map, "length", resolution_t::map_length, 0, {}, _part_t::int32, _need_t::none},
            {_owner_t::map, "contains", resolution_t::map_contains, 1, {_part_t::key}, _part_t::boolean, _need_t::none},
            {_owner_t::map, "remove", resolution_t::map_remove, 1, {_part_t::key}, _part_t::optional_value, _need_t::none},
            {_owner_t::map, "clear", resolution_t::map_clear, 0, {}, _part_t::none, _need_t::none},
            {_owner_t::map, "keys", resolution_t::map_keys, 0, {}, _part_t::key_array, _need_t::none},
            {_owner_t::map, "values", resolution_t::map_values, 0, {}, _part_t::value_array, _need_t::none},
        };

        // The owner a held type's built-in methods are of: a string's and a distinct string's (16 keeps its base's
        // methods), an array's, a fixed array's, a map's. A distinct array, fixed array or map keeps none (16), and a
        // span converts to no interface (E1103), so neither is any.
        static bool _owner_of(const type_table_t *types, type_t held, _owner_t *owner)
        {
            if (is_string(types, held))
            {
                *owner = _owner_t::string;
                return true;
            }
            switch (kind_of(types, held))
            {
            case type_kind_t::array:
                *owner = _owner_t::array;
                return true;
            case type_kind_t::fixed:
                *owner = _owner_t::fixed;
                return true;
            case type_kind_t::map:
                *owner = _owner_t::map;
                return true;
            default:
                return false;
            }
        }

        static const _built_in_method_t *_built_in_row(const type_table_t *types, type_t held, resolution_t resolution, core::string_view_t name)
        {
            _owner_t owner = _owner_t::string;
            if (!_owner_of(types, held, &owner))
            {
                return nullptr;
            }
            for (const _built_in_method_t &row : _BUILT_IN_METHODS)
            {
                if (row.owner == owner && (resolution != resolution_t::none ? row.resolution == resolution : core::equal(name, core::text(row.name))))
                {
                    return &row;
                }
            }
            return nullptr;
        }

        core::string_view_t built_in_method_name(resolution_t resolution)
        {
            for (const _built_in_method_t &row : _BUILT_IN_METHODS)
            {
                if (row.resolution == resolution)
                {
                    return core::text(row.name);
                }
            }
            return {};
        }

        resolution_t _built_in_method_of(const _checker_t *checker, type_t held, core::name_t name)
        {
            const _built_in_method_t *row = _built_in_row(&checker->model->types, held, resolution_t::none, core::text_of(checker->interner, name));
            return row != nullptr ? row->resolution : resolution_t::none;
        }

        // The receiver's element, key and value types, as its parts name them.
        struct _parts_of_t
        {
            type_t element;
            type_t key;
            type_t value;
        };

        static _parts_of_t _parts_of(const type_table_t *types, type_t held, _owner_t owner)
        {
            switch (owner)
            {
            case _owner_t::array:
                return {.element = array_element(types, held), .key = TYPE_NONE, .value = TYPE_NONE};
            case _owner_t::fixed:
                return {.element = fixed_element(types, held), .key = TYPE_NONE, .value = TYPE_NONE};
            case _owner_t::map:
                return {.element = TYPE_NONE, .key = map_key(types, held), .value = map_value(types, held)};
            case _owner_t::string:
                break;
            }
            return {.element = TYPE_NONE, .key = TYPE_NONE, .value = TYPE_NONE};
        }

        // Whether a member's result `type` is the method's `part`.
        static bool _result_is(const type_table_t *types, type_t type, _part_t part, type_t held, const _parts_of_t &parts)
        {
            switch (part)
            {
            case _part_t::none:
                return kind_of(types, type) == type_kind_t::results && result_count(types, type) == 0;
            case _part_t::int32:
                return same(type, TYPE_INT32);
            case _part_t::uint8:
                return same(type, TYPE_UINT8);
            case _part_t::boolean:
                return same(type, TYPE_BOOL);
            case _part_t::string:
                return same(type, TYPE_STRING);
            case _part_t::element:
                return same(type, parts.element);
            case _part_t::optional_int:
                return is_optional(types, type) && same(optional_value(types, type), TYPE_INT32);
            case _part_t::string_array:
                return is_array(types, type) && same(array_element(types, type), TYPE_STRING);
            case _part_t::optional_element:
                return is_optional(types, type) && same(optional_value(types, type), parts.element);
            case _part_t::own:
                return same(type, held);
            case _part_t::key_array:
                return is_array(types, type) && same(array_element(types, type), parts.key);
            case _part_t::value_array:
                return is_array(types, type) && same(array_element(types, type), parts.value);
            case _part_t::optional_value:
                return is_optional(types, type) && same(optional_value(types, type), parts.value);
            case _part_t::integer:
            case _part_t::key:
            case _part_t::key_function:
                return false; // no result's part
            }
            return false;
        }

        _built_in_met_t _built_in_meets(_checker_t *checker, type_t held, resolution_t resolution, symbol_t member)
        {
            type_table_t *types = &checker->model->types;
            const _built_in_method_t *row = _built_in_row(types, held, resolution, {});
            const symbol_row_t &wanted = _row(checker, member);
            if (row == nullptr || ((wanted.flags & SYMBOL_MUTABLE) != 0) != writes_receiver(row->resolution) || parameter_count(types, wanted.type) != row->parameter_count)
            {
                return _built_in_met_t::differs;
            }
            _parts_of_t parts = _parts_of(types, held, row->owner);
            type_t key_result = TYPE_NONE;
            for (uint32_t index = 0; index < row->parameter_count; index++)
            {
                type_t given = parameter_type(types, wanted.type, index);
                bool fits = parameter_mode(types, wanted.type, index) == parameter_mode_t::value;
                switch (row->parameters[index])
                {
                case _part_t::int32:
                    fits = fits && same(given, TYPE_INT32);
                    break;
                case _part_t::integer:
                    fits = fits && is_integer(types, operand_representation(types, given));
                    break;
                case _part_t::string:
                    fits = fits && is_string(types, given);
                    break;
                case _part_t::element:
                    fits = fits && same(given, parts.element);
                    break;
                case _part_t::key:
                    fits = fits && same(given, parts.key);
                    break;
                case _part_t::key_function:
                    // `function(T) K` or `function(&T) K` (01 R13), its form the member's types' alone (01 R21).
                    fits = fits && is_signature(types, given) && parameter_count(types, given) == 1 && same(parameter_type(types, given, 0), parts.element) &&
                           parameter_mode(types, given, 0) != parameter_mode_t::mutable_reference && kind_of(types, result_type(types, given)) != type_kind_t::results;
                    key_result = fits ? result_type(types, given) : TYPE_NONE;
                    break;
                default:
                    fits = false;
                    break;
                }
                if (!fits)
                {
                    return _built_in_met_t::differs;
                }
            }
            if (!_result_is(types, result_type(types, wanted.type), row->result, held, parts))
            {
                return _built_in_met_t::differs;
            }
            if (row->need == _need_t::order && !_ordered(types, parts.element))
            {
                return _built_in_met_t::unordered;
            }
            if (row->need == _need_t::equality && !_has_equality(checker, parts.element))
            {
                return _built_in_met_t::unequal;
            }
            if (row->need == _need_t::addition && !_summed(checker, parts.element))
            {
                return _built_in_met_t::unadded;
            }
            if (row->need == _need_t::bounds && !_bounded(checker, parts.element))
            {
                return _built_in_met_t::unbounded;
            }
            if (row->resolution == resolution_t::array_sort_by)
            {
                if (!_ordered(types, key_result))
                {
                    return _built_in_met_t::unordered;
                }
                // The keys' array its made function builds (01 R13), interned here, as a call's key interns it.
                type_t keys = TYPE_ERROR;
                if (!intern_array(types, key_result, &keys))
                {
                    _refused(checker);
                }
            }
            return _built_in_met_t::meets;
        }

        static bool _append_part(_checker_t *checker, core::string_builder_t *out, _part_t part, type_t held, const _parts_of_t &parts)
        {
            const type_table_t *types = &checker->model->types;
            switch (part)
            {
            case _part_t::none:
                return true;
            case _part_t::int32:
            case _part_t::integer:
                return core::append(out, core::text("int"));
            case _part_t::uint8:
                return core::append(out, core::text("uint8"));
            case _part_t::boolean:
                return core::append(out, core::text("bool"));
            case _part_t::string:
                return core::append(out, core::text("string"));
            case _part_t::element:
                return append_type_name(out, types, parts.element);
            case _part_t::key:
                return append_type_name(out, types, parts.key);
            case _part_t::key_function:
                return core::append(out, core::text("function(")) && append_type_name(out, types, parts.element) && core::append(out, core::text(") K"));
            case _part_t::optional_int:
                return core::append(out, core::text("?int"));
            case _part_t::string_array:
                return core::append(out, core::text("[]string"));
            case _part_t::optional_element:
                return core::append(out, core::text("?")) && append_operand_name(out, types, parts.element);
            case _part_t::own:
                return append_type_name(out, types, held);
            case _part_t::key_array:
                return core::append(out, core::text("[]")) && append_operand_name(out, types, parts.key);
            case _part_t::value_array:
                return core::append(out, core::text("[]")) && append_operand_name(out, types, parts.value);
            case _part_t::optional_value:
                return core::append(out, core::text("?")) && append_operand_name(out, types, parts.value);
            }
            return true;
        }

        bool _append_built_in_method(_checker_t *checker, core::string_builder_t *out, type_t held, resolution_t resolution)
        {
            const type_table_t *types = &checker->model->types;
            const _built_in_method_t *row = _built_in_row(types, held, resolution, {});
            if (row == nullptr)
            {
                return true;
            }
            _parts_of_t parts = _parts_of(types, held, row->owner);
            bool written = (!writes_receiver(row->resolution) || core::append(out, core::text("mutable "))) && core::append(out, core::text("function("));
            for (uint32_t index = 0; index < row->parameter_count && written; index++)
            {
                written = (index == 0 || core::append(out, core::text(", "))) && _append_part(checker, out, row->parameters[index], held, parts);
            }
            written = written && core::append(out, core::text(")"));
            return written && (row->result == _part_t::none || (core::append(out, core::text(" ")) && _append_part(checker, out, row->result, held, parts)));
        }

        // `sort_by`'s key (09, plans/006-abstraction 01 R13, U4): a function value of `function(T) K` or
        // `function(&T) K`, `T` the array's element and `K` any type `sort` orders, which the key gives itself: an
        // inline function's written signature, a function's type or a function parameter's. Anything else is E0506 at
        // it, its note naming both (R11). The key's type is then a parameter's, of `function(key)` interned for it, as
        // every function value's type is one (R19), so the IR holds a value of it; and the keys' array, `[]K`, which
        // the IR builder fills, is the type of the call's arguments.
        //
        // A key's result that is a type parameter is ordered under `ordered` (14, plans/006-abstraction 03 R2, AQ457),
        // E1404 at `method`, the method's name, else.
        static bool _sort_key(_checker_t *checker, const _context_t &context, uint32_t arguments, uint32_t argument, type_t element, source::range_t method)
        {
            type_table_t *types = &checker->model->types;
            // A function type is expected, `function(T)` by value, its result open: a built-in key takes its form by
            // its parameter alone (R18).
            const type_t taken[1] = {element};
            const parameter_mode_t taken_modes[1] = {parameter_mode_t::value};
            type_t expected = TYPE_ERROR;
            if (!same(element, TYPE_ERROR) && !intern_signature(types, {.data = taken, .count = 1}, {.data = taken_modes, .count = 1}, _no_results(checker), &expected))
            {
                _refused(checker);
                return false;
            }
            bool open = checker->key_result_open;
            checker->key_result_open = true;
            _operand_t key = _argument(checker, context, argument, expected);
            checker->key_result_open = open;
            if (same(key.type, TYPE_ERROR) || same(element, TYPE_ERROR))
            {
                return false;
            }
            bool shaped = is_signature(types, key.type) && parameter_count(types, key.type) == 1 && same(parameter_type(types, key.type, 0), element) &&
                          parameter_mode(types, key.type, 0) != parameter_mode_t::mutable_reference && kind_of(types, result_type(types, key.type)) != type_kind_t::results;
            if (shaped && is_parameter(types, result_type(types, key.type)))
            {
                if (!_parameter_allows(checker, result_type(types, key.type), CONSTRAINT_ORDERED, method))
                {
                    return false;
                }
            }
            else if (!shaped || !_ordered(types, result_type(types, key.type)))
            {
                diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, argument));
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`sort_by` takes a key `function(")) && append_type_name(note, types, element) && core::append(note, core::text(") K` or `function(&")) &&
                               append_type_name(note, types, element) && core::append(note, core::text(") K`, `K` a type `sort` orders, and this is `")) && append_type_name(note, types, key.type) &&
                               core::append(note, core::text("`"));
                if (!written)
                {
                    _refused(checker);
                    return false;
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return false;
            }
            const type_t held[1] = {key.type};
            const parameter_mode_t modes[1] = {parameter_mode_t::value};
            type_t form = TYPE_ERROR;
            if (!intern_signature(types, {.data = held, .count = 1}, {.data = modes, .count = 1}, _no_results(checker), &form))
            {
                _refused(checker);
                return false;
            }
            type_t keys = TYPE_ERROR;
            if (!intern_array(types, result_type(types, key.type), &keys))
            {
                _refused(checker);
                return false;
            }
            _record(context, arguments, keys, {0});
            return true;
        }

        // An array's methods (09, 005/06-1): `length()` an `int`, folded on a constant where one is required;
        // `push(value)`, the value taking the element's type, and `pop()`, the element. A changing method's receiver is
        // a `&mutable` argument (R14): assignable (E0609), written there and not used, and held while its argument is
        // checked, so `items.push(take(&mutable items))` is E0511. `len()`, `size()`, `count()` and `length` without
        // parentheses are E0911, the machine fix `length()`. 09's other methods are 06-2's, `sort_by` 006/01's (its key
        // by `_sort_key`) and `race` a coroutine's (`unsupported`).
        PYCO_SCRIPT_NOINLINE static _operand_t _array_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t suffix = syntax::child(context.tree, node, index);
            uint32_t token = _node(context, suffix).last_token;
            core::string_view_t text = core::text_of(checker->interner, name);
            bool spelled = core::equal(text, core::text("len")) || core::equal(text, core::text("size")) || core::equal(text, core::text("count"));
            if (spelled || (!called && core::equal(text, core::text("length"))))
            {
                source::range_t written = called ? _span(_token_range(context, token), _range(context, syntax::child(context.tree, node, index + 1))) : _token_range(context, token);
                diagnostics::report(checker->diagnostics, code_t::e0911, _token_range(context, token));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `length()`"));
                diagnostics::edit(checker->diagnostics, written, core::text("length()"));
                _suffix_parts(checker, context, node, index + (called ? 2 : 1));
                return ERROR_OPERAND;
            }
            // 09's array methods (005/06-2c): each its arguments, and whether a fixed array, which never changes
            // length, has it (`length()`, `contains`, `index_of`, `sort`, `reversed`, `swap` and the four over a whole
            // array), and whether a span has (11, 005/07 R11, plans/008-speed 06 V7): `length()` and those four, none
            // of which changes its length.
            struct method_t
            {
                const char *name;
                resolution_t resolution;
                uint32_t arguments;
                bool fixed_has;
                bool span_has;
            };
            static const method_t METHODS[] = {
                {"length", resolution_t::array_length, 0, true, true},
                {"push", resolution_t::array_push, 1, false, false},
                {"pop", resolution_t::array_pop, 0, false, false},
                {"last", resolution_t::array_last, 0, false, false},
                {"insert", resolution_t::array_insert, 2, false, false},
                {"remove", resolution_t::array_remove, 1, false, false},
                {"clear", resolution_t::array_clear, 0, false, false},
                {"reserve", resolution_t::array_reserve, 1, false, false},
                {"contains", resolution_t::array_contains, 1, true, false},
                {"index_of", resolution_t::array_index_of, 1, true, false},
                {"sort", resolution_t::array_sort, 0, true, false},
                {"reversed", resolution_t::array_reversed, 0, true, false},
                {"swap", resolution_t::array_swap, 2, true, false},
                {"sort_by", resolution_t::array_sort_by, 1, true, false},
                {"sum", resolution_t::array_sum, 0, true, true},
                {"min", resolution_t::array_least, 0, true, true},
                {"max", resolution_t::array_greatest, 0, true, true},
                {"fill", resolution_t::array_fill, 1, true, true},
            };
            bool fixed = is_fixed(types, value.type);
            bool span = is_span(types, value.type);
            const method_t *method = nullptr;
            for (const method_t &candidate : METHODS)
            {
                method = method == nullptr && core::equal(text, core::text(candidate.name)) && (!fixed || candidate.fixed_has) && (!span || candidate.span_has) ? &candidate : method;
            }
            bool coroutine = core::equal(text, core::text("race"));
            if (method == nullptr && !coroutine)
            {
                _no_member(checker, context.file, value.type, text, _token_range(context, token));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (coroutine)
            {
                _unsupported(checker, feature_t::coroutines, context.file, _range(context, suffix));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (!called)
            {
                return _method_value(checker, context, node, index); // a built-in type's method is no value (R18)
            }
            resolution_t resolution = method->resolution;
            uint32_t arguments = syntax::child(context.tree, node, index + 1);
            source::range_t call = _through(context, node, index + 1);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _record_resolution(context, arguments, resolution);
            // The receiver's array type at the method's selector, which the IR builder reads (005/06-1).
            _record(context, syntax::child(context.tree, node, index), value.type, {0});
            if (resolution != resolution_t::array_length)
            {
                _built_in_method_runs(checker, context, node, index);
            }
            if (count != method->arguments)
            {
                for (uint32_t at = 0; at < count; at++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, at), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            type_t element = fixed ? fixed_element(types, value.type) : span ? span_element(types, value.type) : array_element(types, value.type);
            if (resolution == resolution_t::array_length)
            {
                // A fixed array's is its type's, folded whatever its value (005/06 R2), and a constant array's its
                // length; each only where a constant is required, since a method's call is constant there alone (18,
                // AQ244: no check on a constant operand sees it in a body).
                value_t folded = !context.requires_constant ? value_t{0}
                                 : fixed                    ? _typed_value(checker, TYPE_INT32, fixed_length(types, value.type))
                                 : value.value._value != 0  ? _typed_value(checker, TYPE_INT32, array_length(checker->model, value.value))
                                                            : value_t{0};
                return {.type = TYPE_INT32, .value = folded};
            }
            if (resolution == resolution_t::array_sort)
            {
                // Its elements ordered (11: integers, floats, strings, a distinct type of one), E0302 at `sort`
                // otherwise, its note naming the element type.
                type_t ordered = operand_representation(types, element);
                // A type parameter's elements are ordered under `ordered` (14, plans/006-abstraction 03 R2), E1404
                // else.
                if (is_parameter(types, element))
                {
                    if (!_parameter_allows(checker, element, CONSTRAINT_ORDERED, _token_range(context, token)))
                    {
                        _suffix_parts(checker, context, node, index + 2);
                        return ERROR_OPERAND;
                    }
                }
                else if (!same(element, TYPE_ERROR) && !is_integer(types, ordered) && !is_float(types, ordered) && !is_string(types, ordered))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, _token_range(context, token));
                    core::string_builder_t *note = _scratch(checker);
                    if (!core::append(note, core::text("`sort` orders its elements, and `")) || !append_type_name(note, types, element) || !core::append(note, core::text("` has no order: 11 orders scalars and strings")))
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    _suffix_parts(checker, context, node, index + 2);
                    return ERROR_OPERAND;
                }
            }
            const bool summed = resolution == resolution_t::array_sum;
            if (summed || resolution == resolution_t::array_least || resolution == resolution_t::array_greatest)
            {
                // Elements that `+` adds, or that `min(a, b)` takes (09, plans/008-speed 06 V7): E0302 at the method's
                // name otherwise, its note naming the element type; E1404 for a type parameter without `numeric`.
                bool allowed = same(element, TYPE_ERROR) || (summed ? _summed(checker, element) : _bounded(checker, element));
                if (!allowed && is_parameter(types, element))
                {
                    _parameter_lacks(checker, element, CONSTRAINT_NUMERIC, _token_range(context, token));
                }
                else if (!allowed)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0302, _token_range(context, token));
                    core::string_builder_t *note = _scratch(checker);
                    const bool joined = summed && is_string(types, operand_representation(types, element));
                    if (!core::append(note, core::text("`")) || !core::append(note, text) || !core::append(note, summed ? core::text("` adds its elements, and `") : core::text("` compares its elements as `min(a, b)` does, and `")) ||
                        !append_type_name(note, types, element) ||
                        !core::append(note, joined ? core::text("` is joined by `+` and not added: `strings.join(parts, \"\")` joins an array of them")
                                            : summed ? core::text("` has no `+`: a number, a vector, a quaternion and a matrix have one")
                                                     : core::text("` is none that it takes: a number or a vector is")))
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                }
                if (!allowed)
                {
                    _suffix_parts(checker, context, node, index + 2);
                    return ERROR_OPERAND;
                }
            }
            // `contains` and `index_of` compare elements by `==`, which an element holding an interface value has not
            // (plans/006-abstraction 02 R20, AQ431): E0302 at the method's name, its note naming the place.
            if ((resolution == resolution_t::array_contains || resolution == resolution_t::array_index_of) &&
                _interface_held(checker, element, code_t::e0302, _token_range(context, token), core::text("`==`")))
            {
                _suffix_parts(checker, context, node, index + 2);
                return ERROR_OPERAND;
            }
            // A writing method changes its receiver: a `&mutable` argument, assignable and written; `push` and `fill`
            // do not use it, as `op=` does not (02's W0202), while the others read it.
            symbol_t variable = {0};
            uint32_t serial = 0;
            uint32_t first_held = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            bool failed = false;
            if (writes_receiver(resolution))
            {
                variable = _prefix_variable(checker, context, node, index);
                if (_map_index_suffix(checker, context, node, index) != 0)
                {
                    _written_through_map(checker, call); // `scores[key]?.push(1)` would change the copy the index reads (09)
                    _suffix_parts(checker, context, node, index + 1);
                    return ERROR_OPERAND;
                }
                if (variable._value == 0 || !_writable(checker, variable))
                {
                    _receiver_refused(checker, context, node, index, variable);
                    _suffix_parts(checker, context, node, index + 2);
                    return ERROR_OPERAND;
                }
                symbol_row_t &row = _row(checker, variable);
                row.uses -= row.uses > 0 && (resolution == resolution_t::array_push || resolution == resolution_t::array_fill) ? 1 : 0;
                row.writes++;
                _wrote_in_place(checker, context, node, variable);
                serial = ++checker->calls;
                failed = !_exclusive(checker, context, serial, _held_receiver(checker, context, node, index, variable, serial, true));
            }
            else if (count > 0)
            {
                _hold_receiver(checker, context, node, index);
            }
            // The arguments in order: an index or a count of any integer type (E0910 otherwise, R31), on a fixed array
            // a constant index outside it E0901; a value adapting to the element (E0316 otherwise).
            bool indexes = resolution == resolution_t::array_insert || resolution == resolution_t::array_remove || resolution == resolution_t::array_swap || resolution == resolution_t::array_reserve;
            for (uint32_t at = 0; at < count; at++)
            {
                uint32_t argument = syntax::child(context.tree, arguments, at);
                bool is_index = indexes && !(resolution == resolution_t::array_insert && at == 1);
                if (is_index)
                {
                    _operand_t position = _defaulted(checker, context, argument, _argument(checker, context, argument, TYPE_NONE));
                    if (same(position.type, TYPE_ERROR))
                    {
                        failed = true;
                        continue;
                    }
                    if (!is_integer(types, operand_representation(types, position.type)))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0910, _range(context, argument));
                        failed = true;
                        continue;
                    }
                    failed = failed || (fixed && _outside_fixed(checker, context, argument, position, fixed_length(types, value.type)));
                    continue;
                }
                if (resolution == resolution_t::array_sort_by)
                {
                    failed = !_sort_key(checker, context, arguments, argument, element, _token_range(context, token)) || failed;
                    continue;
                }
                _operand_t given = _argument(checker, context, argument, element);
                if (!same(given.type, TYPE_ERROR))
                {
                    _adapted_t adapted = _adapt(checker, context, argument, _range(context, argument), &given, element);
                    if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(given.type, element)))
                    {
                        diagnostics::report(checker->diagnostics, _mismatch_code(checker, given.type, element, code_t::e0316), _range(context, argument));
                        failed = true;
                    }
                    failed = failed || adapted == _adapted_t::failed;
                }
                failed = failed || same(given.type, TYPE_ERROR);
            }
            _release(checker, first_held, first_field);
            if (failed)
            {
                return ERROR_OPERAND;
            }
            switch (resolution)
            {
            case resolution_t::array_pop:
            case resolution_t::array_remove:
            case resolution_t::array_sum:
                return {.type = element, .value = {0}};
            case resolution_t::array_last:
            case resolution_t::array_least:
            case resolution_t::array_greatest:
                return {.type = _optional_type(checker, element), .value = {0}};
            case resolution_t::array_contains:
                return {.type = TYPE_BOOL, .value = {0}};
            case resolution_t::array_index_of:
                return {.type = _optional_type(checker, TYPE_INT32), .value = {0}};
            case resolution_t::array_reversed:
                return {.type = value.type, .value = {0}};
            default:
                return {.type = _no_results(checker), .value = {0}};
            }
        }

        // A slice's constant bound in 64 bits (005/06 R24): an integer of any type, held past any length a slice can
        // have (2^31 bytes) at most, so comparing it with a length or the other bound gives what its full value gives.
        static int64_t _slice_bound(const type_table_t *types, type_t type, uint64_t bits)
        {
            constexpr int64_t FAR = int64_t{1} << 40;
            if (is_signed(types, type))
            {
                int64_t value = static_cast<int64_t>(bits);
                return value < -FAR ? -FAR : (value > FAR ? FAR : value);
            }
            return bits > static_cast<uint64_t>(FAR) ? FAR : static_cast<int64_t>(bits);
        }

        // A constant array's element `index` (005/06 R35): a fixed array's repeated form holds one member for all.
        static value_t _element_member(const _checker_t *checker, value_t value, uint32_t index)
        {
            return member(checker->model, value, array_length(checker->model, value) == 1 ? 0 : index);
        }

        // A constant index outside a fixed array's length, E0901 at it wherever it stands (005/06 R8): below 0, or at
        // the length or past it, compared in full in its own type.
        static bool _outside_fixed(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t at, uint64_t length)
        {
            const type_table_t *types = &checker->model->types;
            if (at.value._value == 0)
            {
                return false;
            }
            type_t type = operand_representation(types, at.type);
            const constant_t &bits = _constant(checker, at.value);
            bool negative = is_signed(types, type) && static_cast<int64_t>(bits.bits) < 0;
            if (negative || bits.bits >= length)
            {
                diagnostics::report(checker->diagnostics, code_t::e0901, _range(context, node));
                return true;
            }
            return false;
        }

        // A fixed array's slice whose constant bounds trap on every run, E0901 (005/06 R8, made exact by R36): R20's
        // range `0 <= first <= end <= length`, `end` the last bound plus 1 for `..=`, each bound in full (R24). A
        // constant first bound below 0 or past the length, or a constant end below 0 or past it, traps whatever the
        // other bound, each at its bound; two constant bounds, the first past the end, at the slice. So `fixed[0 ..=
        // -1]` and `fixed[4 ..< 4]` over four elements are empty, as of a `[]T`.
        static bool _outside_fixed_slice(_checker_t *checker, const _context_t &context, uint32_t suffix, type_t bound_type, const _operand_t (&bounds)[2], uint64_t length)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t first_node = syntax::child(context.tree, suffix, 0);
            uint32_t last_node = syntax::child(context.tree, suffix, 1);
            bool inclusive = (_node(context, suffix).flags & syntax::NODE_INCLUSIVE) != 0;
            int64_t most = static_cast<int64_t>(length);
            int64_t first = bounds[0].value._value != 0 ? _slice_bound(types, bound_type, _constant(checker, bounds[0].value).bits) : 0;
            int64_t end = bounds[1].value._value != 0 ? _slice_bound(types, bound_type, _constant(checker, bounds[1].value).bits) + (inclusive ? 1 : 0) : most;
            bool outside = false;
            if (first < 0 || first > most)
            {
                diagnostics::report(checker->diagnostics, code_t::e0901, _range(context, first_node));
                outside = true;
            }
            if (end < 0 || end > most)
            {
                diagnostics::report(checker->diagnostics, code_t::e0901, _range(context, last_node));
                outside = true;
            }
            if (!outside && bounds[0].value._value != 0 && bounds[1].value._value != 0 && first > end)
            {
                diagnostics::report(checker->diagnostics, code_t::e0901, _span(_range(context, first_node), _range(context, last_node)));
                outside = true;
            }
            return outside;
        }

        // A map's value, `scores[key]` (09, 005/07 R4): a `?V`, `none` for a key that is absent, never a trap; its key
        // adapting to the map's key type (E0316 otherwise). A map has no slices (E0914). Where a constant is required a
        // constant map's value folds, its keys compared in their order, each a step of compile-time evaluation (R38).
        PYCO_SCRIPT_NOINLINE static _operand_t _map_access(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value, source::range_t indexed)
        {
            const type_table_t *types = &checker->model->types;
            type_t key = map_key(types, value.type);
            type_t optional = _optional_type(checker, map_value(types, value.type));
            uint32_t count = syntax::child_count(context.tree, suffix);
            if (_kind(context, suffix) != syntax::node_kind_t::bracket || count != 1)
            {
                for (uint32_t at = 0; at < count; at++)
                {
                    _expression(checker, context, syntax::child(context.tree, suffix, at), TYPE_NONE);
                }
                diagnostics::report(checker->diagnostics, code_t::e0914, indexed);
                return ERROR_OPERAND;
            }
            uint32_t position = syntax::child(context.tree, suffix, 0);
            _operand_t given = _expression(checker, context, position, key);
            if (same(given.type, TYPE_ERROR) || same(optional, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            _adapted_t adapted = _adapt(checker, context, position, _range(context, position), &given, key);
            if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(given.type, key)))
            {
                diagnostics::report(checker->diagnostics, _mismatch_code(checker, given.type, key, code_t::e0316), _range(context, position));
                return ERROR_OPERAND;
            }
            if (adapted == _adapted_t::failed)
            {
                return ERROR_OPERAND;
            }
            if (!context.requires_constant || value.value._value == 0 || given.value._value == 0)
            {
                return {.type = optional, .value = {0}};
            }
            const model_t *model = checker->model;
            uint32_t entries = array_length(model, value.value);
            for (uint32_t entry = 0; entry < entries; entry++)
            {
                if (!_fold_within(checker, _fold_limit_t::steps, 1, indexed))
                {
                    return ERROR_OPERAND;
                }
                bool within = true;
                if (_equal_values(checker, member(model, value.value, 2 * entry), given.value, indexed, &within))
                {
                    const value_t members[] = {member(model, value.value, 2 * entry + 1), _typed_value(checker, TYPE_BOOL, 1)};
                    value_t some = _structure_value(checker, optional, {.data = members, .count = 2});
                    return some._value == 0 ? ERROR_OPERAND : _operand_t{.type = optional, .value = some};
                }
                if (!within)
                {
                    return ERROR_OPERAND;
                }
            }
            value_t none = _none_value(checker, optional);
            return none._value == 0 ? ERROR_OPERAND : _operand_t{.type = optional, .value = none};
        }

        // An array's element, `items[i]`, or slice, `items[first ..< last]` and `..=` (09, 005/06 R8). An index is of
        // any integer type (E0910 otherwise), compared in full at run time; a slice's bounds are a range's (R24: one
        // integer type, E0301, E0409), compared in full, a new `[]T` of the same type. Where a constant is required a
        // constant's element or slice folds, one out of range E1802 at it naming `index_out_of_bounds` (R8, R11);
        // anywhere else it runs, trapping as 09 says. A span's (11, 005/07 R11) are an array's, its slice a span,
        // never a constant.
        PYCO_SCRIPT_NOINLINE static _operand_t _array_access(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value, source::range_t indexed)
        {
            const type_table_t *types = &checker->model->types;
            bool fixed = is_fixed(types, value.type);
            type_t element = fixed ? fixed_element(types, value.type) : is_span(types, value.type) ? span_element(types, value.type) : array_element(types, value.type);
            if (_kind(context, suffix) == syntax::node_kind_t::bracket)
            {
                uint32_t count = syntax::child_count(context.tree, suffix);
                if (count != 1)
                {
                    for (uint32_t at = 0; at < count; at++)
                    {
                        _expression(checker, context, syntax::child(context.tree, suffix, at), TYPE_NONE);
                    }
                    diagnostics::report(checker->diagnostics, code_t::e0910, _range(context, suffix));
                    return ERROR_OPERAND;
                }
                uint32_t position = syntax::child(context.tree, suffix, 0);
                _operand_t at = _defaulted(checker, context, position, _expression(checker, context, position, TYPE_NONE));
                if (same(at.type, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                if (!is_integer(types, operand_representation(types, at.type)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0910, _range(context, position));
                    return ERROR_OPERAND;
                }
                if (fixed && _outside_fixed(checker, context, position, at, fixed_length(types, value.type)))
                {
                    return ERROR_OPERAND;
                }
                if (!context.requires_constant || value.value._value == 0 || at.value._value == 0)
                {
                    return {.type = element, .value = {0}};
                }
                const constant_t &bits = _constant(checker, at.value);
                bool negative = is_signed(types, operand_representation(types, at.type)) && static_cast<int64_t>(bits.bits) < 0;
                uint64_t length = fixed ? fixed_length(types, value.type) : array_length(checker->model, value.value);
                if (negative || bits.bits >= length)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1802, indexed, core::text("index_out_of_bounds"));
                    return ERROR_OPERAND;
                }
                return {.type = element, .value = _element_member(checker, value.value, static_cast<uint32_t>(bits.bits))};
            }
            uint32_t first_node = syntax::child(context.tree, suffix, 0);
            uint32_t last_node = syntax::child(context.tree, suffix, 1);
            _operand_t bounds[2] = {};
            type_t bound_type = _integer_bounds(checker, context, first_node, last_node, _span(_range(context, first_node), _range(context, last_node)), bounds);
            if (same(bound_type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            // A slice of a fixed array is a new `[]T` of its elements, copied, since it can't share a frame's memory
            // (09).
            type_t sliced = fixed ? _array_type(checker, element) : value.type;
            if (fixed && (_outside_fixed_slice(checker, context, suffix, bound_type, bounds, fixed_length(types, value.type)) || same(sliced, TYPE_ERROR)))
            {
                return ERROR_OPERAND;
            }
            if (!context.requires_constant || value.value._value == 0 || bounds[0].value._value == 0 || bounds[1].value._value == 0)
            {
                return {.type = sliced, .value = {0}};
            }
            uint64_t length = fixed ? fixed_length(types, value.type) : array_length(checker->model, value.value);
            int64_t first = _slice_bound(types, bound_type, _constant(checker, bounds[0].value).bits);
            // The end in 64 bits before `..=`'s one is added (AQ146), each bound in full whatever its type (R24).
            int64_t end = _slice_bound(types, bound_type, _constant(checker, bounds[1].value).bits) + ((_node(context, suffix).flags & syntax::NODE_INCLUSIVE) != 0 ? 1 : 0);
            if (first < 0 || first > end || end > static_cast<int64_t>(length))
            {
                diagnostics::report(checker->diagnostics, code_t::e1802, indexed, core::text("index_out_of_bounds"));
                return ERROR_OPERAND;
            }
            // Its elements counted against compile-time evaluation's memory before any is kept (R38), a fixed array's
            // repeated form's of any length among them (R35).
            if (!_fold_values_within(checker, static_cast<uint64_t>(end - first), indexed))
            {
                return ERROR_OPERAND;
            }
            core::array_t<value_t> kept = {.allocator = checker->allocator};
            bool held = true;
            for (int64_t at = first; at < end && held; at++)
            {
                held = core::push(&kept, _element_member(checker, value.value, static_cast<uint32_t>(at)));
            }
            value_t folded = held ? _array_value(checker, sliced, {.data = kept.data, .count = kept.count}) : value_t{0};
            if (!held)
            {
                _refused(checker);
            }
            core::destroy(&kept);
            return folded._value != 0 ? _operand_t{.type = sliced, .value = folded} : ERROR_OPERAND;
        }

        // Whether `offset`, at most the text's length, falls inside a character: on a continuation byte (R20).
        static bool _inside_character(core::string_view_t text, int64_t offset)
        {
            return offset < static_cast<int64_t>(text.length) && (static_cast<uint8_t>(text.data[offset]) & 0xC0u) == 0x80u;
        }

        // A string's slice by two byte offsets, a range's bounds (005/06 R24), a string (10, 005/05); its index alone
        // is E1001, at the indexing from its value's start (`indexed`), whose note names `byte(i)` and the `for` loop.
        PYCO_SCRIPT_NOINLINE static _operand_t _string_slice(_checker_t *checker, const _context_t &context, uint32_t suffix, _operand_t value, source::range_t indexed)
        {
            if (_kind(context, suffix) == syntax::node_kind_t::bracket)
            {
                for (uint32_t at = 0; at < syntax::child_count(context.tree, suffix); at++)
                {
                    _expression(checker, context, syntax::child(context.tree, suffix, at), TYPE_NONE);
                }
                diagnostics::report(checker->diagnostics, code_t::e1001, indexed);
                diagnostics::note(checker->diagnostics, core::text("`byte(i)` gives a byte, and `for character in text` its characters"));
                return ERROR_OPERAND;
            }
            uint32_t first_node = syntax::child(context.tree, suffix, 0);
            uint32_t last_node = syntax::child(context.tree, suffix, 1);
            _operand_t offsets[2] = {};
            type_t offset_type = _integer_bounds(checker, context, first_node, last_node, _span(_range(context, first_node), _range(context, last_node)), offsets);
            if (same(offset_type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            if (!context.requires_constant || value.value._value == 0 || offsets[0].value._value == 0 || offsets[1].value._value == 0)
            {
                return {.type = value.type, .value = {0}}; // in a body a slice runs, trapping as 10 says
            }
            // In a constant expression a constant's slice folds by R20's bounds, and one that would trap is E1802 at
            // the slice, naming the trap (R24).
            const type_table_t *types = &checker->model->types;
            core::string_view_t text = string_constant(checker->model, value.value);
            int64_t first = _slice_bound(types, offset_type, _constant(checker, offsets[0].value).bits);
            // The end in 64 bits before `..=`'s one is added, so `..= 2147483647` is past the string, no overflow; each
            // offset in full whatever its type (005/06 R24).
            int64_t end = _slice_bound(types, offset_type, _constant(checker, offsets[1].value).bits) + ((_node(context, suffix).flags & syntax::NODE_INCLUSIVE) != 0 ? 1 : 0);
            if (first < 0 || first > end || end > static_cast<int64_t>(text.length))
            {
                diagnostics::report(checker->diagnostics, code_t::e1802, indexed, core::text("index_out_of_bounds"));
                return ERROR_OPERAND;
            }
            if (_inside_character(text, first) || _inside_character(text, end))
            {
                diagnostics::report(checker->diagnostics, code_t::e1802, indexed, core::text("string_boundary"));
                return ERROR_OPERAND;
            }
            if (!_fold_text_within(checker, static_cast<uint64_t>(end - first), indexed))
            {
                return ERROR_OPERAND; // E9903 (R38)
            }
            core::string_builder_t *sliced = _scratch(checker);
            if (!core::append(sliced, {.data = text.data + first, .length = static_cast<uint32_t>(end - first)}))
            {
                _refused(checker);
                return ERROR_OPERAND;
            }
            value_t folded = _string_value(checker, core::view(sliced));
            return folded._value != 0 ? _operand_t{.type = value.type, .value = folded} : ERROR_OPERAND;
        }

        // A string's method (10, 005/05), the selector at `index` of `node`, its arguments after it when `called`:
        // `length()`, an `int`, folded for a constant where one is required (R9, 18); `byte(i)`, a `uint8`, its index
        // an `int` (E0316 otherwise); `find(text)`, a `?int`; `contains(text)`, `starts_with(text)` and
        // `ends_with(text)`, each a `bool`, and `trim()`, a string (05-2), each argument a string (E0316 otherwise);
        // each recorded at its arguments for the IR. `split` is 06's (R8), unsupported until then; any other name is no
        // member (E0604), and a method not called a function value (12). Only `length()` folds: R9 names it and the
        // comparisons alone.
        PYCO_SCRIPT_NOINLINE static _operand_t _string_method(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name, _operand_t value)
        {
            uint32_t suffix = syntax::child(context.tree, node, index);
            uint32_t token = _node(context, suffix).last_token;
            core::string_view_t text = core::text_of(checker->interner, name);
            struct method_t
            {
                const char *name;
                resolution_t resolution;
                uint32_t arguments;
            };
            static const method_t METHODS[] = {
                {"length", resolution_t::string_length, 0},
                {"byte", resolution_t::string_byte, 1},
                {"find", resolution_t::string_find, 1},
                {"contains", resolution_t::string_contains, 1},
                {"starts_with", resolution_t::string_starts_with, 1},
                {"ends_with", resolution_t::string_ends_with, 1},
                {"trim", resolution_t::string_trim, 0},
                {"split", resolution_t::string_split, 1},
            };
            static_assert(PYCO_SCRIPT_COUNT_OF(METHODS) == STRING_METHOD_COUNT, "every method of a string");
            const method_t *method = nullptr;
            for (const method_t &candidate : METHODS)
            {
                method = method == nullptr && core::equal(text, core::text(candidate.name)) ? &candidate : method;
            }
            if (method == nullptr)
            {
                _no_member(checker, context.file, value.type, text, _token_range(context, token));
                _suffix_parts(checker, context, node, index + 1);
                return ERROR_OPERAND;
            }
            if (!called)
            {
                return _method_value(checker, context, node, index);
            }
            uint32_t arguments = syntax::child(context.tree, node, index + 1);
            source::range_t call = _through(context, node, index + 1);
            uint32_t count = syntax::child_count(context.tree, arguments);
            _record_resolution(context, arguments, method->resolution);
            if (method->resolution != resolution_t::string_length)
            {
                _built_in_method_runs(checker, context, node, index);
            }
            if (count != method->arguments)
            {
                for (uint32_t at = 0; at < count; at++)
                {
                    _argument(checker, context, syntax::child(context.tree, arguments, at), TYPE_ERROR);
                }
                diagnostics::report(checker->diagnostics, code_t::e0505, call);
                return ERROR_OPERAND;
            }
            switch (method->resolution)
            {
            case resolution_t::string_length:
            {
                // A method's call is constant only where a constant is required (18, AQ244).
                value_t folded = context.requires_constant && value.value._value != 0 ? _typed_value(checker, TYPE_INT32, string_constant(checker->model, value.value).length) : value_t{0};
                return {.type = TYPE_INT32, .value = folded};
            }
            case resolution_t::string_trim:
                return {.type = TYPE_STRING, .value = {0}};
            default:
                break;
            }
            // One argument: `byte`'s an `int`, every other method's a string.
            bool offset = method->resolution == resolution_t::string_byte;
            type_t wanted = offset ? TYPE_INT32 : TYPE_STRING;
            uint32_t argument = syntax::child(context.tree, arguments, 0);
            uint32_t first_held = checker->held.count;
            uint32_t first_field = checker->held_fields.count;
            _hold_receiver(checker, context, node, index);
            _operand_t at = _argument(checker, context, argument, wanted);
            _release(checker, first_held, first_field);
            if (same(at.type, TYPE_ERROR))
            {
                return ERROR_OPERAND;
            }
            _adapted_t adapted = offset ? _adapt(checker, context, argument, _range(context, argument), &at, TYPE_INT32) : _adapted_t::adapted;
            if (adapted == _adapted_t::failed)
            {
                return ERROR_OPERAND;
            }
            bool fits = offset ? adapted == _adapted_t::adapted && same(at.type, TYPE_INT32) : is_string(&checker->model->types, at.type);
            if (!fits)
            {
                diagnostics::report(checker->diagnostics, code_t::e0316, _range(context, argument));
                return ERROR_OPERAND;
            }
            switch (method->resolution)
            {
            case resolution_t::string_split:
            {
                // A constant empty separator is E1005 at it; one empty when the program runs traps with
                // `empty_separator` (10, 005/05 R8).
                if (at.value._value != 0 && string_constant(checker->model, at.value).length == 0)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1005, _range(context, argument));
                    return ERROR_OPERAND;
                }
                type_t parts = _array_type(checker, TYPE_STRING);
                if (same(parts, TYPE_ERROR))
                {
                    return ERROR_OPERAND;
                }
                _record(context, arguments, parts, {0}); // the pieces' array type, which the IR builder reads (005/06-1)
                return {.type = parts, .value = {0}};
            }
            case resolution_t::string_byte:
                return {.type = TYPE_UINT8, .value = {0}};
            case resolution_t::string_find:
            {
                type_t found = _optional_type(checker, TYPE_INT32);
                return same(found, TYPE_ERROR) ? ERROR_OPERAND : _operand_t{.type = found, .value = {0}};
            }
            default:
                return {.type = TYPE_BOOL, .value = {0}};
            }
        }

        // Whether suffix `index` of `node`, a selector after a map's index, writes through the map's element (005/07
        // R4): any field or method in an assignment's target, `scores[key].x = 1`, or a call of a method that writes
        // its receiver, `scores[key].push(1)` (an array's or a map's writing method, a struct's `mutable` one).
        static bool _writes_through_map(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t index, bool called, core::name_t name)
        {
            const type_table_t *types = &checker->model->types;
            if (index < 2 || _map_index_suffix(checker, context, node, index) != index - 1)
            {
                return false;
            }
            if (checker->current->writing_target)
            {
                return true;
            }
            if (!called)
            {
                return false;
            }
            type_t held = map_value(types, core::at(&context.side->types, _place(context, syntax::child(context.tree, node, index - 1))));
            if (is_array(types, held) || is_fixed(types, held) || is_map(types, held))
            {
                return writes_receiver(_built_in_method_of(checker, held, name));
            }
            symbol_t member = _type_member(checker, held, name);
            return member._value != 0 && _row(checker, member).kind == symbol_kind_t::method && (_row(checker, member).flags & SYMBOL_MUTABLE);
        }

        // What follows a value, from suffix `next` on: a struct's fields and methods, and nothing of a scalar's, which
        // has no fields, methods or elements and is not a function.
        PYCO_SCRIPT_NOINLINE static _operand_t _value_suffixes(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t next, _operand_t value)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = next; index < count && !same(value.type, TYPE_ERROR); index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                switch (_kind(context, suffix))
                {
                case syntax::node_kind_t::arguments:
                {
                    // A call through a function value (12, plans/006-abstraction 01): a parameter of a function type,
                    // called by its name, its arguments checked as a call's against its signature. A function value
                    // is only ever a parameter (R19), so nothing else of a function type is called.
                    uint32_t callee_node = syntax::child(context.tree, node, index - 1);
                    symbol_t held = index == 1 && _kind(context, callee_node) == syntax::node_kind_t::name ? core::at(&context.side->symbols, _place(context, callee_node)) : symbol_t{0};
                    if (held._value != 0 && _row(checker, held).kind == symbol_kind_t::parameter && is_signature(&checker->model->types, value.type))
                    {
                        _record_resolution(context, suffix, resolution_t::call_through);
                        value = _arguments_of(checker, context, held, suffix, _through(context, node, index), nullptr);
                        _record(context, suffix, value.type, value.value);
                        break;
                    }
                    diagnostics::report(checker->diagnostics, code_t::e0521, _through(context, node, index - 1));
                    return ERROR_OPERAND;
                }
                case syntax::node_kind_t::selector:
                {
                    // A field (06), or a method when it is called; `?.`'s on an optional (08).
                    bool optional = syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) == syntax::token_kind_t::question_dot;
                    bool called = index + 1 < count && _kind(context, syntax::child(context.tree, node, index + 1)) == syntax::node_kind_t::arguments;
                    if (optional)
                    {
                        value = _optional_step(checker, context, node, index, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, suffix).last_token).payload};
                    if (is_optional(&checker->model->types, value.type) && _writes_through_map(checker, context, node, index, called, name))
                    {
                        _written_through_map(checker, _through(context, node, index + (called ? 1 : 0)));
                        _suffix_parts(checker, context, node, index + 1);
                        return ERROR_OPERAND;
                    }
                    if (is_optional(&checker->model->types, value.type))
                    {
                        _optional_member(checker, context, node, index, called, name);
                        return ERROR_OPERAND;
                    }
                    if (is_interface(&checker->model->types, value.type))
                    {
                        value = _member_call(checker, context, node, index, called, name, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    if (is_parameter(&checker->model->types, value.type))
                    {
                        value = _constraint_member_call(checker, context, node, index, called, name, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    if (_of_a_string(checker, value.type, name))
                    {
                        value = _string_method(checker, context, node, index, called, name, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    if (is_array(&checker->model->types, value.type) || is_fixed(&checker->model->types, value.type) || is_span(&checker->model->types, value.type))
                    {
                        value = _array_method(checker, context, node, index, called, name, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    if (is_map(&checker->model->types, value.type))
                    {
                        value = _map_method(checker, context, node, index, called, name, value);
                        index += called ? 1 : 0; // its arguments
                        break;
                    }
                    symbol_t member = _type_member(checker, value.type, name);
                    if (_private_method(checker, context, suffix, value.type, member))
                    {
                        _suffix_parts(checker, context, node, index + 1);
                        return ERROR_OPERAND;
                    }
                    if (member._value != 0 && _row(checker, member).kind == symbol_kind_t::method)
                    {
                        if (!called)
                        {
                            return _method_value(checker, context, node, index);
                        }
                        member = _instance_member(checker, value.type, member, _through(context, node, index + 1));
                        if (member._value == 0)
                        {
                            _suffix_parts(checker, context, node, index + 1);
                            return ERROR_OPERAND;
                        }
                        // A receiver that a call or a conversion gives is no node of its own: its type and value are
                        // recorded at that suffix's arguments, which the IR reads (005/02 R2).
                        if (index >= 2 && _kind(context, syntax::child(context.tree, node, index - 1)) == syntax::node_kind_t::arguments)
                        {
                            _record(context, syntax::child(context.tree, node, index - 1), value.type, value.value);
                        }
                        // Its parts and the suffixes after it are checked even when it fails.
                        value = _method_call(checker, context, node, index, member);
                        index++; // its arguments
                        break;
                    }
                    // A property's handle that a call or a conversion gives, recorded as a method's receiver is.
                    if (member._value != 0 && _row(checker, member).kind == symbol_kind_t::property && index >= 2 && _kind(context, syntax::child(context.tree, node, index - 1)) == syntax::node_kind_t::arguments)
                    {
                        _record(context, syntax::child(context.tree, node, index - 1), value.type, value.value);
                    }
                    value = _field_read(checker, context, suffix, value);
                    if (same(value.type, TYPE_ERROR))
                    {
                        _suffix_parts(checker, context, node, index + 1);
                    }
                    break;
                }
                case syntax::node_kind_t::bracket:
                case syntax::node_kind_t::slice:
                    if (is_string(&checker->model->types, value.type))
                    {
                        value = _string_slice(checker, context, suffix, value, _through(context, node, index));
                        break;
                    }
                    // A part of a span is a span, so it stands only where a span parameter takes it, as the whole of
                    // its argument (11, AQ266): anywhere else it escapes, E1103 at the slice. A caller's own span is
                    // made, sliced and passed, never read (R27).
                    if (_kind(context, suffix) == syntax::node_kind_t::slice && is_span(&checker->model->types, value.type) &&
                        !(node == checker->current->span_argument && index + 1 == syntax::child_count(context.tree, node)))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e1103, _through(context, node, index));
                        _suffix_parts(checker, context, node, index);
                        return ERROR_OPERAND;
                    }
                    if (is_array(&checker->model->types, value.type) || is_fixed(&checker->model->types, value.type) || is_span(&checker->model->types, value.type))
                    {
                        // The array's type at its suffix, which the IR builder reads (005/06-1), or the span's (005/07
                        // R11).
                        _record(context, suffix, value.type, {0});
                        bool element = _kind(context, suffix) == syntax::node_kind_t::bracket && is_span(&checker->model->types, value.type);
                        value = element ? _span_element(checker, context, node, index, value, _through(context, node, index)) : _array_access(checker, context, suffix, value, _through(context, node, index));
                        break;
                    }
                    if (is_map(&checker->model->types, value.type))
                    {
                        // The map's type at its suffix, as an array's (005/07).
                        _record(context, suffix, value.type, {0});
                        value = _map_access(checker, context, suffix, value, _through(context, node, index));
                        break;
                    }
                    // An element of a map's value written, `scores[key][0] = 1` (005/07 R4): E0905.
                    if (checker->current->writing_target && is_optional(&checker->model->types, value.type) && index > 1 && _map_index_suffix(checker, context, node, index) == index - 1)
                    {
                        _written_through_map(checker, _range(context, node));
                        _suffix_parts(checker, context, node, index);
                        return ERROR_OPERAND;
                    }
                    // An element or a slice of a value with none (09, R39): E0914, a distinct type's over an array or a
                    // fixed array or a string with the conversion in its note.
                    if (!same(value.type, TYPE_ERROR))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0914, _through(context, node, index));
                        PYCO_SCRIPT_UNUSED(_distinct_conversion_note(checker, value.type, _text(checker, _through(context, node, index - 1))));
                    }
                    _suffix_parts(checker, context, node, index);
                    return ERROR_OPERAND;
                case syntax::node_kind_t::error:
                    return ERROR_OPERAND; // the parser's, which it reported (`x[1 .. 2]`'s E0410)
                default:
                    // Every suffix the parser makes is above, so a new kind fails here, never as an error unreported
                    // (AQ89: a slice fell here).
                    PYCO_SCRIPT_ASSERT(false, "a suffix the parser makes");
                    return ERROR_OPERAND;
                }
            }
            return value;
        }

        // A module's name where a value goes, `shapes()`, `shapes[0]` or `shapes?.area`: it is reached through its
        // exports alone (E1715).
        PYCO_SCRIPT_NOINLINE static void _module_called(_checker_t *checker, const _context_t &context, uint32_t operand_node, symbol_t symbol)
        {
            _use(checker, symbol);
            _record_symbol(context, operand_node, symbol);
            if (!(_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
            {
                _module_used(checker, context, operand_node);
            }
        }

        // `shape(value)`, the conversion written out (plans/006-abstraction 02 R9): a callee that is an interface's
        // name, with one argument.
        static bool _is_interface_conversion(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t callee, symbol_t symbol)
        {
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::interface_type && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS) &&
                   callee < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, callee)) == syntax::node_kind_t::arguments &&
                   syntax::child_count(context.tree, syntax::child(context.tree, node, callee)) == 1;
        }

        // The callee a postfix names, by a name or a qualified name, `shapes.area`, whose selector then stands for it,
        // and its form; the whole postfix's value in `value` when the form is `finished`. Nothing of the suffixes is
        // checked here, so this frame is gone before any part's checking begins.
        PYCO_SCRIPT_NOINLINE static void _callee_of(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, _callee_t *out, _operand_t *value)
        {
            uint32_t operand_node = syntax::child(context.tree, node, 0);
            _callee_t callee = {.symbol = {0}, .found = {0}, .operand_node = operand_node, .callee = 1, .callee_node = operand_node, .form = _callee_form_t::finished};
            symbol_t module = {0};
            *value = ERROR_OPERAND;
            if (_is_qualified(checker, context, node, &module))
            {
                _use(checker, module);
                _record_symbol(context, operand_node, module);
                callee.symbol = _export(checker, context, node, module, true);
                if (callee.symbol._value == 0)
                {
                    *out = callee;
                    return;
                }
                callee.callee = 2;
                callee.callee_node = syntax::child(context.tree, node, 1);
                _record_resolution(context, callee.callee_node, resolution_t::export_name);
                if (syntax::child_count(context.tree, node) == 2)
                {
                    // `math.sqrt` as a value, the whole postfix's (R18).
                    *value = _row(checker, callee.symbol).kind == symbol_kind_t::built_in_function ? _built_in_function_value(checker, context, node, callee.symbol, TYPE_NONE, expected)
                                                                                                   : _symbol_operand(checker, context, callee.callee_node, callee.symbol);
                    *out = callee;
                    return;
                }
            }
            else if (_kind(context, operand_node) == syntax::node_kind_t::name)
            {
                callee.found = _lookup(checker, context, _name(context, operand_node));
                callee.symbol = _meaning(checker, callee.found);
                if (callee.symbol._value != 0 && _row(checker, callee.symbol).kind == symbol_kind_t::module_name)
                {
                    _module_called(checker, context, operand_node, callee.symbol);
                    *out = callee;
                    return;
                }
            }
            symbol_t symbol = callee.symbol;
            uint32_t at = callee.callee;
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            // An alias or a distinct type named as a callee (16, 005/02 R4, R5): an alias of a struct is the struct,
            // converting a distinct struct over it and otherwise a type where a value goes; any other is its type's
            // conversion or limit, the type's own.
            bool defined_type = (kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type) && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS);
            // An enum by its name, an alias's or a distinct enum's (005/03 R1, R8): its cases, conversion and methods.
            bool enumerated = ((kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS)) || defined_type) &&
                              is_enumeration(&checker->model->types, representation(&checker->model->types, _row(checker, symbol).type)) && at < syntax::child_count(context.tree, node);
            bool type_call = at + 1 < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, at)) == syntax::node_kind_t::selector &&
                             _kind(context, syntax::child(context.tree, node, at + 1)) == syntax::node_kind_t::arguments;
            // A struct by its name or an alias's, which is its target's handle, its conversion too (R5; AQ99).
            bool structure = kind == symbol_kind_t::structure || (defined_type && kind == symbol_kind_t::alias && is_structure(&checker->model->types, _row(checker, symbol).type));
            if (enumerated)
            {
                callee.form = _callee_form_t::enumerated;
            }
            else if (kind == symbol_kind_t::generic_type)
            {
                callee.form = _callee_form_t::generic_type;
            }
            else if (defined_type && !type_call && !structure)
            {
                callee.form = _callee_form_t::defined_type;
            }
            else if (kind == symbol_kind_t::type_parameter)
            {
                callee.form = _callee_form_t::type_parameter;
            }
            else if (kind == symbol_kind_t::built_in_type || kind == symbol_kind_t::built_in_function || kind == symbol_kind_t::function)
            {
                callee.form = _function_form(checker, context, node, symbol, at);
            }
            else if ((kind == symbol_kind_t::structure || defined_type) && type_call)
            {
                callee.form = _callee_form_t::type_function;
            }
            else if (_is_interface_conversion(checker, context, node, at, symbol))
            {
                callee.form = _callee_form_t::interface_conversion;
            }
            else if (structure && at < syntax::child_count(context.tree, node) && _kind(context, syntax::child(context.tree, node, at)) == syntax::node_kind_t::arguments &&
                     syntax::child_count(context.tree, syntax::child(context.tree, node, at)) == 1)
            {
                callee.form = _callee_form_t::structure_conversion;
            }
            else
            {
                callee.form = at == 2 ? _callee_form_t::qualified : _callee_form_t::value; // after what a type's name begins (AQ710)
            }
            *out = callee;
        }

        static _operand_t _finished_callee(_checker_t *, const _context_t &, uint32_t, const _callee_t &, type_t, uint32_t *next)
        {
            *next = _NO_SUFFIXES;
            return ERROR_OPERAND; // never reached: `_postfix_checked` returns a finished callee's value itself
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _enumerated_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            return _enum_postfix(checker, context, node, _row(checker, callee.symbol).type, callee.callee, callee.callee_node, next);
        }

        // A generic struct's or enum's instance named as a callee (14, plans/006-abstraction 03 R8), its bracket the
        // instance's arguments: an enum's cases and methods then as any enum's, `outcome[int].done(3)`; E1406 at the
        // name without its arguments; anything else a type where a value goes (E0607).
        PYCO_SCRIPT_NOINLINE static _operand_t _generic_type_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t bracket = callee.callee < count ? syntax::child(context.tree, node, callee.callee) : 0;
            *next = _NO_SUFFIXES;
            if (bracket == 0 || _kind(context, bracket) != syntax::node_kind_t::bracket)
            {
                diagnostics::report(checker->diagnostics, code_t::e1406, _range(context, callee.callee_node));
                _suffix_parts(checker, context, node, callee.callee);
                return ERROR_OPERAND;
            }
            type_t type = _instance_type(checker, context, callee.symbol, bracket, _through(context, node, callee.callee));
            if (!same(type, TYPE_ERROR) && is_enumeration(&checker->model->types, type) && callee.callee + 1 < count)
            {
                return _enum_postfix(checker, context, node, type, callee.callee + 1, bracket, next);
            }
            if (!same(type, TYPE_ERROR))
            {
                diagnostics::report(checker->diagnostics, code_t::e0607, _through(context, node, callee.callee));
            }
            _suffix_parts(checker, context, node, callee.callee + 1);
            return ERROR_OPERAND;
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _defined_type_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            return _type_postfix(checker, context, node, _row(checker, callee.symbol).type, callee.callee, callee.callee_node, next);
        }

        // A module's export before a suffix, `shapes.TABLE[2]`: its type and value recorded at its selector, where the
        // builder reads the place of a prefix that ends there (AQ478: none was, so an index of an exported constant
        // array in a body read no place).
        PYCO_SCRIPT_NOINLINE static _operand_t _qualified_callee(_checker_t *checker, const _context_t &context, uint32_t, const _callee_t &callee, type_t, uint32_t *)
        {
            _operand_t operand = _symbol_operand(checker, context, callee.callee_node, callee.symbol);
            _record(context, callee.callee_node, operand.type, operand.value);
            return operand;
        }

        // `counter.zero()`: a function of a type, which this version has not (06, 02 R1). E0607, without its fix:
        // `counter{}.zero()` would call a method on a default value, which the source did not ask.
        PYCO_SCRIPT_NOINLINE static _operand_t _type_function_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _use(checker, callee.symbol);
            _record_symbol(context, callee.callee_node, callee.symbol);
            diagnostics::report(checker->diagnostics, code_t::e0607, callee.callee == 2 ? _through(context, node, 1) : _range(context, callee.operand_node));
            diagnostics::note(checker->diagnostics, core::text("a type has no functions of its own in this version: a plain function does that"));
            _suffix_parts(checker, context, node, callee.callee);
            *next = _NO_SUFFIXES;
            return ERROR_OPERAND;
        }

        // `shape(value)`: its value converted as an argument of the interface's type is, judged for satisfaction and
        // its conversion (`_converted`), never E0607 (AQ426).
        PYCO_SCRIPT_NOINLINE static _operand_t _interface_conversion_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            _callee_used(checker, context, callee, callee.callee_node);
            uint32_t arguments = syntax::child(context.tree, node, callee.callee);
            uint32_t argument = syntax::child(context.tree, arguments, 0);
            type_t target = _row(checker, callee.symbol).type;
            _operand_t value = _argument(checker, context, argument, target);
            const type_table_t *types = &checker->model->types;
            if (is_distinct(types, value.type) && same(representation(types, value.type), target))
            {
                // A distinct type over the interface, or over one its chain of distinct types reaches, converts to it
                // by 16's conversion alone, the value unchanged and nothing wrapped; its own methods never satisfy it
                // (R9, R21, AQ430).
                value.type = target;
            }
            if (!same(value.type, TYPE_ERROR) && !same(value.type, target))
            {
                _operand_t given = value;
                _converted_t converted = _converted(checker, context, argument, _range(context, argument), &value, target);
                if (converted == _converted_t::none)
                {
                    // An optional, a result or an untyped constant converts to nothing, and the conversion written
                    // out is its one place: E1301 (AQ433).
                    _converts_to_nothing(checker, context, argument, given, target);
                }
                value = converted == _converted_t::converted ? value : ERROR_OPERAND;
            }
            if (same(value.type, target))
            {
                // The argument converted, or an interface value written as its own conversion: the value, as a
                // distinct struct's is.
                _record_resolution(context, arguments, resolution_t::conversion);
                _record(context, arguments, value.type, value.value);
            }
            *next = callee.callee + 1;
            return value;
        }

        // A struct's one conversion is from a distinct struct over it (16, 005/02 R4); with any other argument,
        // checked first, its name is a type where a value goes (06's E0607).
        PYCO_SCRIPT_NOINLINE static _operand_t _structure_conversion_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t, uint32_t *next)
        {
            uint32_t arguments = syntax::child(context.tree, node, callee.callee);
            _operand_t operand = _argument(checker, context, syntax::child(context.tree, arguments, 0), TYPE_NONE);
            const type_table_t *types = &checker->model->types;
            if (is_distinct(types, operand.type) && same(distinct_base(types, operand.type), _row(checker, callee.symbol).type))
            {
                _callee_used(checker, context, callee, callee.callee_node);
                _record_resolution(context, arguments, resolution_t::conversion);
                _operand_t value = {.type = _row(checker, callee.symbol).type, .value = operand.value};
                _record(context, arguments, value.type, value.value);
                *next = callee.callee + 1;
                return value;
            }
            if (same(operand.type, TYPE_ERROR))
            {
                _use(checker, callee.symbol); // its argument's error is reported; the name is quiet
                return ERROR_OPERAND;
            }
            return callee.callee == 2 ? _symbol_operand(checker, context, callee.callee_node, callee.symbol) : _expression(checker, context, callee.operand_node, TYPE_NONE);
        }

        PYCO_SCRIPT_NOINLINE static _operand_t _value_callee(_checker_t *checker, const _context_t &context, uint32_t node, const _callee_t &callee, type_t expected, uint32_t *)
        {
            bool implicit = _kind(context, callee.operand_node) == syntax::node_kind_t::implicit_case;
            _operand_t value = _expression(checker, context, callee.operand_node, implicit ? expected : TYPE_NONE);
            if (implicit)
            {
                _suffix_parts(checker, context, node, 1); // its payload's values, checked in their own right
            }
            return value;
        }

        struct _callee_handlers_t
        {
            _callee_handler_t handlers[static_cast<uint32_t>(_callee_form_t::count)];
        };

        // Each form's handler, set by its form, so the table holds them in any order; every form has one.
        static constexpr _callee_handlers_t _callee_handlers()
        {
            _callee_handlers_t table = {};
            table.handlers[static_cast<uint32_t>(_callee_form_t::finished)] = _finished_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::enumerated)] = _enumerated_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::generic_type)] = _generic_type_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::defined_type)] = _defined_type_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::built_in_type)] = _built_in_type_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::script_call)] = _script_call_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::script_value)] = _script_value_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::script_unsupported)] = _script_unsupported_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::strings_function)] = _strings_function_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::conversion_value)] = _conversion_value_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::conversion_untyped)] = _conversion_untyped_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::deliberate)] = _deliberate_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::built_in_value)] = _built_in_value_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::constant_assertion)] = _constant_assertion_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::assertion)] = _assertion_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::must)] = _must_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::constant_math)] = _constant_math_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::built_in_call)] = _built_in_call_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::qualified)] = _qualified_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::type_function)] = _type_function_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::interface_conversion)] = _interface_conversion_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::structure_conversion)] = _structure_conversion_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::type_parameter)] = _type_parameter_callee;
            table.handlers[static_cast<uint32_t>(_callee_form_t::value)] = _value_callee;
            return table;
        }

        static constexpr _callee_handlers_t _CALLEE_HANDLERS = _callee_handlers();

        static constexpr bool _every_callee_handled()
        {
            for (uint32_t form = 0; form < static_cast<uint32_t>(_callee_form_t::count); form++)
            {
                if (_CALLEE_HANDLERS.handlers[form] == nullptr)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(_every_callee_handled(), "every callee form has its handler");


        // An `emit` of what is no event is E2004 at it, wherever it stands; one of an event where a value is expected
        // is E2005 over it and its call. What it calls and its arguments are checked either way, and a call that names
        // nothing has had its own error.
        void _emit(_checker_t *checker, const _context_t &context, uint32_t node, bool statement)
        {
            uint32_t call = syntax::child(context.tree, node, 0);
            uint32_t arguments = syntax::child(context.tree, call, syntax::child_count(context.tree, call) - 1);
            uint32_t outer = checker->current->emitted;
            checker->current->emitted = arguments;
            PYCO_SCRIPT_UNUSED(_postfix(checker, context, call, TYPE_NONE));
            bool event = checker->current->emitted != arguments;
            checker->current->emitted = outer;
            if (event && !statement)
            {
                diagnostics::report(checker->diagnostics, code_t::e2005, _range(context, node));
                diagnostics::note(checker->diagnostics, core::text("`emit` is a statement, and gives nothing back"));
            }
            if (event || core::at(&context.side->resolutions, _place(context, arguments)) == resolution_t::none)
            {
                return;
            }
            source::range_t written = _token_range(context, _node(context, node).first_token);
            diagnostics::report(checker->diagnostics, code_t::e2004, written);
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("call it without `emit`"));
            diagnostics::edit(checker->diagnostics, {.start = written.start, .end = _range(context, call).start}, {});
        }

        // A postfix, then its path's use (E1101), its base's own check left to it, since only the whole path says what
        // it overlaps: `pair.right` inside a loop over `pair.left` overlaps nothing.
        static _operand_t _postfix_checked(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);

        _operand_t _postfix(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            uint32_t saved = checker->current->path_checked;
            uint32_t wrote = checker->current->index_wrote;
            bool in_place = checker->current->in_place == node;
            checker->current->path_checked = syntax::child(context.tree, node, 0);
            checker->current->index_wrote = 0;
            _operand_t result = _postfix_checked(checker, context, node, expected);
            checker->current->path_checked = saved;
            result = checker->current->index_wrote != 0 && !same(result.type, TYPE_ERROR) ? _index_wrote(checker, context, node, checker->current->index_wrote, in_place, result) : result;
            checker->current->index_wrote = wrote;
            _loop_use(checker, context, node);
            return result;
        }

        // The callee's form found, then checked through its handler, then the suffixes it left. A postfix's value has
        // its own type, a conversion's, a limit's or a function's: `expected` is given only to a case without its
        // enum's name, `.circle(2.0)`, for E0702's fix (005/03 R1), and to a function's form (R18). Its frame, live
        // across the arguments' checking, keeps the callee alone (K3, AQ427).
        static _operand_t _postfix_checked(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            _callee_t callee;
            _operand_t value;
            _callee_of(checker, context, node, expected, &callee, &value);
            if (callee.form == _callee_form_t::finished)
            {
                return value;
            }
            uint32_t next = callee.callee;
            value = _CALLEE_HANDLERS.handlers[static_cast<uint32_t>(callee.form)](checker, context, node, callee, expected, &next);
            return next == _NO_SUFFIXES ? value : _value_suffixes(checker, context, node, next, value);
        }
    } // namespace semantic
} // namespace pyco_script
