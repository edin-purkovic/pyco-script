// semantic/waiting.cpp - constants, and literals, that wait for a type (03 "Untyped constants", 04, 07, 09; AQ683,
// AQ685, AQ686, AQ691).
//
// An untyped constant is folded, and takes its type where it is used. Some expressions of untyped constants alone have
// no value to fold: a ternary's or a `match`'s arms, a constant shifted by a count that is not one, an operation on any
// of these, and an array or a map literal, whose value has a type of its own. **Such an expression waits:** its operand
// has an untyped type, by its parts as a constant's is, and no value; a literal's type is an array's or a map's of
// untyped parts. An array literal's length waits whatever its elements are, since its place alone makes it a `[]T` or
// a `[N]T`. What waits goes where a constant goes, and every place that gives a constant a type gives it one the same
// way, by `_adapt`, which hands the type to its parts: each constant takes it at its own node, where what the type
// refuses is said, and each operation's rule for typed operands then runs. Where nothing gives it a type its parts take
// their default (`_default_type`), an integer beside a float as a float, and a literal is a `[]T`.
//
// **A node is given its type once,** so an expression is walked twice in all, whatever its length and its depth.
//
// **An operation on two integers is integer arithmetic,** whatever its constants are given: `/`, `%`, the shifts and
// the bitwise operators of integers that wait would mean another operation in a float's place, or none, so there each
// is an error (E0302), and for a type parameter each needs `integer`, since `numeric` admits floats.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- the types constants wait with --------------------------------------------------------------------------

        type_t _unwrapped(const type_table_t *types, type_t type)
        {
            return is_optional(types, type) ? optional_value(types, type) : is_result(types, type) ? result_success(types, type) : type;
        }

        bool _takes_constants(const _checker_t *checker, type_t type, bool floating)
        {
            const type_table_t *types = &checker->model->types;
            type = _unwrapped(types, type);
            if (is_parameter(types, type))
            {
                return !floating && _parameter_has(checker, type, CONSTRAINT_NUMERIC);
            }
            type_t held = operand_representation(types, type);
            return floating ? is_float(types, held) : is_numeric(types, held);
        }

        bool _literal_waits(const type_table_t *types, type_t type)
        {
            return mentions_untyped(types, type) && !is_untyped(types, type);
        }

        type_t _literal_type(_checker_t *checker, type_t element)
        {
            type_t literal = TYPE_ERROR;
            if (!same(element, TYPE_ERROR) && !intern_literal(&checker->model->types, element, &literal))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return literal;
        }

        // Whether a literal's part of type `held`, which may wait, is one of `target`.
        static bool _part_taken(const _checker_t *checker, type_t target, type_t held, bool kinds)
        {
            return mentions_untyped(&checker->model->types, held) ? _takes_waiting(checker, target, held, kinds) : same(target, held);
        }

        bool _takes_waiting(const _checker_t *checker, type_t target, type_t waiting, bool kinds)
        {
            const type_table_t *types = &checker->model->types;
            type_t given = _unwrapped(types, target);
            if (is_untyped(types, waiting))
            {
                return _takes_constants(checker, target, kinds && same(waiting, TYPE_UNTYPED_FLOAT)) || (!kinds && is_parameter(types, given));
            }
            if (is_map(types, waiting))
            {
                return is_map(types, given) && _part_taken(checker, map_key(types, given), map_key(types, waiting), kinds) && _part_taken(checker, map_value(types, given), map_value(types, waiting), kinds);
            }
            bool fixed = is_fixed(types, given);
            return (fixed || is_array(types, given)) && _part_taken(checker, fixed ? fixed_element(types, given) : array_element(types, given), array_element(types, waiting), kinds);
        }

        // A map's type of these parts, TYPE_ERROR when the allocator refuses.
        static type_t _map_of(_checker_t *checker, type_t key, type_t value)
        {
            type_t map = TYPE_ERROR;
            if (!intern_map(&checker->model->types, key, value, &map))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return map;
        }

        type_t _joined_waiting(_checker_t *checker, type_t first, type_t second)
        {
            const type_table_t *types = &checker->model->types;
            if (same(first, second))
            {
                return first;
            }
            bool first_waits = mentions_untyped(types, first);
            bool second_waits = mentions_untyped(types, second);
            if (!first_waits || !second_waits)
            {
                type_t typed = first_waits ? second : first;
                return (first_waits || second_waits) && _takes_waiting(checker, typed, first_waits ? first : second, true) ? typed : TYPE_ERROR;
            }
            if (is_untyped(types, first) && is_untyped(types, second))
            {
                return TYPE_UNTYPED_FLOAT; // one of each kind
            }
            if (is_map(types, first) && is_map(types, second))
            {
                type_t key = _joined_waiting(checker, map_key(types, first), map_key(types, second));
                type_t value = _joined_waiting(checker, map_value(types, first), map_value(types, second));
                return same(key, TYPE_ERROR) || same(value, TYPE_ERROR) ? TYPE_ERROR : _map_of(checker, key, value);
            }
            if (is_array(types, first) && is_array(types, second))
            {
                type_t element = _joined_waiting(checker, array_element(types, first), array_element(types, second));
                return _literal_type(checker, element);
            }
            return TYPE_ERROR;
        }

        type_t _default_type(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            if (!mentions_untyped(types, type))
            {
                return type;
            }
            if (is_untyped(types, type))
            {
                return same(type, TYPE_UNTYPED_FLOAT) ? TYPE_FLOAT32 : TYPE_INT32;
            }
            return is_map(types, type) ? _map_of(checker, _default_type(checker, map_key(types, type)), _default_type(checker, map_value(types, type))) : _array_type(checker, _default_type(checker, array_element(types, type)));
        }

        // ---- a type given to what waits -----------------------------------------------------------------------------

        _operand_t _recorded(const _context_t &context, uint32_t node)
        {
            uint32_t place = _place(context, node);
            return {.type = core::at(&context.side->types, place), .value = core::at(&context.side->values, place)};
        }

        bool _integers_taken(_checker_t *checker, type_t target, source::range_t range, bool division)
        {
            const type_table_t *types = &checker->model->types;
            if (is_parameter(types, target))
            {
                return _parameter_allows(checker, target, CONSTRAINT_INTEGER, range);
            }
            if (!is_float(types, operand_representation(types, target)))
            {
                return true;
            }
            diagnostics::report(checker->diagnostics, code_t::e0302, range);
            diagnostics::note(checker->diagnostics, division ? core::text("its constants are integers, so it is integer arithmetic, and a float is expected here: write one as a float, `7.0`, or convert the result, `float(...)`")
                                                             : core::text("its constants are integers, and a float is expected here: convert the result, `float(...)`"));
            return false;
        }

        _operand_t _settled(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand)
        {
            return operand.value._value == 0 ? _defaulted(checker, context, node, operand) : operand;
        }

        _operand_t _typed_part(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken)
        {
            _operand_t operand = _recorded(context, node);
            if (!mentions_untyped(&checker->model->types, operand.type))
            {
                return operand; // in error, or of a type of its own
            }
            if (taken == _giving_t::given)
            {
                return _adapt(checker, context, node, _range(context, node), &operand, target) == _adapted_t::failed ? ERROR_OPERAND : operand;
            }
            if (operand.value._value == 0)
            {
                return _typed_waiting(checker, context, node, target, taken);
            }
            source::range_t range = _range(context, node);
            operand = _convert(checker, target, operand, range, range);
            _record(context, node, operand.type, operand.value);
            return operand;
        }

        // An operation that waits, under a conversion to `target`: computed in that type where it is of the operation's
        // own kind, and else in the operation's default type, then converted, `*own` that type.
        static _operand_t _operation_converted(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, type_t *own)
        {
            const type_table_t *types = &checker->model->types;
            _operand_t operand = _recorded(context, node);
            bool floating = same(operand.type, TYPE_UNTYPED_FLOAT);
            *own = (floating ? is_float(types, target) : !is_enumeration(types, target) && is_integer(types, target)) ? target : _default_type(checker, operand.type);
            return _typed_waiting(checker, context, node, *own, _giving_t::given);
        }

        // The node of an expression inside its parentheses.
        static uint32_t _inside(const _context_t &context, uint32_t node)
        {
            while (_kind(context, node) == syntax::node_kind_t::parenthesized || _kind(context, node) == syntax::node_kind_t::mutable_argument || _kind(context, node) == syntax::node_kind_t::reference_argument)
            {
                node = syntax::child(context.tree, node, 0);
            }
            return node;
        }

        static bool _chooses(const _context_t &context, uint32_t node)
        {
            return _kind(context, node) == syntax::node_kind_t::ternary || _kind(context, node) == syntax::node_kind_t::match;
        }

        PYCO_SCRIPT_NOINLINE _operand_t _typed_waiting(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken)
        {
            if (checker->refused)
            {
                return ERROR_OPERAND; // a constant whose value the allocator refused has none either
            }
            _operand_t result = ERROR_OPERAND;
            syntax::node_kind_t kind = _kind(context, node);
            switch (kind)
            {
            case syntax::node_kind_t::parenthesized:
            case syntax::node_kind_t::mutable_argument: // E0509's and E0522's, read as the value it marks
            case syntax::node_kind_t::reference_argument:
                result = _typed_part(checker, context, syntax::child(context.tree, node, 0), target, taken);
                break;
            case syntax::node_kind_t::ternary:
                result = _typed_ternary(checker, context, node, target, taken);
                break;
            case syntax::node_kind_t::match:
                result = _typed_match(checker, context, node, target, taken);
                break;
            case syntax::node_kind_t::array_literal:
                result = _typed_array(checker, context, node, target);
                break;
            case syntax::node_kind_t::map_literal:
                result = _typed_map(checker, context, node, target);
                break;
            default:
                if (taken == _giving_t::converted)
                {
                    // An arm that is an operation, whose own type is kept for the builder where it is not the arm's.
                    type_t own = TYPE_ERROR;
                    result = _operation_converted(checker, context, node, target, &own);
                    if (!same(result.type, TYPE_ERROR) && !same(own, target))
                    {
                        source::range_t range = _range(context, node);
                        result = _convert(checker, target, result, range, range);
                        _record_cast(checker, context, node, own);
                    }
                    break;
                }
                result = _typed_operation(checker, context, node, target);
                break;
            }
            _record(context, node, result.type, result.value);
            return result;
        }

        _operand_t _converted_waiting(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _operand_t operand)
        {
            const type_table_t *types = &checker->model->types;
            if (!is_untyped(types, operand.type) || operand.value._value != 0 || is_distinct(types, target))
            {
                return operand; // a distinct type gives its root's, as a value given would (`_constant_to_distinct`)
            }
            bool reaches = is_enumeration(types, target) ? !has_payloads(types, target) : is_numeric(types, target);
            if (!reaches)
            {
                return _defaulted(checker, context, node, operand);
            }
            if (_chooses(context, _inside(context, node)))
            {
                return _typed_waiting(checker, context, node, target, _giving_t::converted);
            }
            // The conversion's own operation, so it converts what this gives.
            type_t own = TYPE_ERROR;
            return _operation_converted(checker, context, node, target, &own);
        }
    } // namespace semantic
} // namespace pyco_script
