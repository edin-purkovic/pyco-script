// semantic/constants.cpp - module-level constants, resolved lazily in dependency order (V15, plans/003 04 R4), and the
// check every constant's expression takes, a body's local constants' included (05 R1). A constant is checked only
// once every constant it names is: its dependencies are found first, by a walk over its expression that looks names
// up as the checker will, and are resolved before it. The walk is Tarjan's, on the resolution's own stack rather than
// the compiler's (K3), so a chain of ten thousand constants costs no native stack.
//
// **E0210 is one report per strongly connected component** that holds a cycle (04 C, 2026-10-24): at its first member
// in path and source order, which is its lowest symbol id, with a label on each other member. A constant that names
// itself is a component with a cycle too. Every member is erroneous, so its uses are quiet (V3), and each is still
// checked, so the rest of its expression is.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // The constant's own expression: a definition's right side, or a typed definition's value.
        static uint32_t _value_node(const _context_t &context, uint32_t definition)
        {
            return syntax::child(context.tree, definition, syntax::child_count(context.tree, definition) - 1);
        }

        static void _depend(_checker_t *checker, symbol_t symbol)
        {
            if (symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::constant && !core::push(&checker->dependencies, symbol))
            {
                _refused(checker);
            }
        }

        // The module-level constants `node`'s subtree names, appended to the checker's dependencies: by name, through
        // the file's imports, and by a qualified name into another module (17). The subtree is an expression, which the
        // parser bounds at NESTING_MAXIMUM_DEPTH levels, so this recursion is bounded too.
        static void _gather(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            syntax::node_kind_t kind = _kind(context, node);
            if (kind == syntax::node_kind_t::name)
            {
                _depend(checker, _meaning(checker, _lookup(checker, context, _name(context, node))));
                return;
            }
            symbol_t module = {0};
            if (kind == syntax::node_kind_t::postfix && _is_qualified(checker, context, node, &module))
            {
                _depend(checker, _export(checker, context, node, module, false));
            }
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = 0; index < count; index++)
            {
                _gather(checker, context, syntax::child(context.tree, node, index));
            }
        }

        static void _visit(_checker_t *checker, symbol_t constant)
        {
            _declared_t &declared = core::at(&checker->declared, constant._value);
            checker->visits++;
            declared.index = checker->visits;
            declared.lowlink = checker->visits;
            declared.on_stack = true;
            declared.state = _resolution_state_t::visiting;
            const symbol_row_t &row = _row(checker, constant);
            _context_t context = _context(checker, row.file);
            uint32_t first = checker->dependencies.count;
            _gather(checker, context, _value_node(context, row.node));
            _declared_t &gathered = core::at(&checker->declared, constant._value);
            gathered.first_dependency = first;
            gathered.dependency_count = checker->dependencies.count - first;
            if (!core::push(&checker->components, constant) || !core::push(&checker->frames, {.symbol = constant, .next = 0}))
            {
                _refused(checker);
            }
        }

        // E0211's fix (02, as E0205's): `T(value)` for a scalar type and an untyped constant, the value alone when it
        // has the type already, both machine, and `T(value)` by hand otherwise.
        static void _typed_definition_fix(_checker_t *checker, const _context_t &context, uint32_t type_node, uint32_t value_node, type_t type, _operand_t value, source::range_t range)
        {
            core::string_view_t written_type = _text(checker, _range(context, type_node));
            core::string_view_t written_value = _text(checker, _range(context, value_node));
            if (same(value.type, type) && !same(type, TYPE_ERROR))
            {
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("the value has the type already"));
                diagnostics::edit(checker->diagnostics, range, written_value);
                return;
            }
            core::string_builder_t *converted = _scratch(checker);
            if (!core::append(converted, written_type) || !core::append(converted, core::text("(")) || !core::append(converted, written_value) || !core::append(converted, core::text(")")))
            {
                _refused(checker);
            }
            bool certain = is_scalar(type) && is_untyped(value.type);
            diagnostics::fix(checker->diagnostics, certain ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, core::text("convert the value"));
            diagnostics::edit(checker->diagnostics, range, core::view(converted));
        }

        _operand_t _constant_value(_checker_t *checker, const _context_t &context, uint32_t definition)
        {
            if (_kind(context, definition) == syntax::node_kind_t::typed_definition)
            {
                // `NAME :: T = value` is E0211, read as its fix reads it: `NAME :: T(value)` (04 R8).
                uint32_t count = syntax::child_count(context.tree, definition);
                uint32_t type_node = syntax::child(context.tree, definition, count - 2);
                uint32_t value_node = syntax::child(context.tree, definition, count - 1);
                type_t written = _resolve_type(checker, context, type_node);
                _operand_t operand = _expression(checker, context, value_node, written);
                source::range_t range = _span(_range(context, type_node), _range(context, value_node));
                diagnostics::report(checker->diagnostics, code_t::e0211, range);
                _typed_definition_fix(checker, context, type_node, value_node, written, operand, range);
                if (is_untyped(operand.type) && is_numeric(written))
                {
                    operand = _convert(checker, written, operand, _range(context, value_node), _range(context, value_node));
                }
                return same(operand.type, written) && operand.value._value != 0 ? operand : ERROR_OPERAND;
            }
            uint32_t right = _value_node(context, definition);
            _operand_t operand = _expression(checker, context, right, TYPE_NONE);
            if (!same(operand.type, TYPE_ERROR) && operand.value._value == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, right));
                return ERROR_OPERAND;
            }
            return operand;
        }

        // Checks one constant's expression, every constant it names already resolved or erroneous, and every use in it
        // the constant's, even when a body's use started its resolution.
        static void _check_constant(_checker_t *checker, symbol_t constant)
        {
            const symbol_row_t row = _row(checker, constant);
            _context_t context = _context(checker, row.file);
            context.requires_constant = true;
            symbol_t owner = checker->owner;
            checker->owner = constant;
            _operand_t operand = _constant_value(checker, context, row.node);
            checker->owner = owner;
            symbol_row_t &resolved = _row(checker, constant);
            if (resolved.flags & SYMBOL_ERRONEOUS)
            {
                return; // in a cycle: its type stays the error type
            }
            resolved.type = operand.type;
            resolved.value = operand.value;
            if (same(operand.type, TYPE_ERROR))
            {
                resolved.flags |= SYMBOL_ERRONEOUS;
            }
        }

        static bool _earlier(const symbol_t &first, const symbol_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // ids alone order symbols
            return first._value < second._value;
        }

        // A finished component: its members off Tarjan's stack, E0210 when it holds a cycle, then each checked.
        static void _finish_component(_checker_t *checker, symbol_t root)
        {
            uint32_t start = checker->components.count;
            while (start > 0)
            {
                start--;
                if (core::at(&checker->components, start)._value == root._value)
                {
                    break;
                }
            }
            uint32_t members = checker->components.count - start;
            for (uint32_t index = start; index < checker->components.count; index++)
            {
                _declared_t &declared = core::at(&checker->declared, core::at(&checker->components, index)._value);
                declared.on_stack = false;
                declared.state = _resolution_state_t::resolved;
            }
            // In id order, which is path and source order, so the report and the checks come out the same however the
            // walk reached the component (V13).
            core::view_t<symbol_t> component = {.data = checker->components.data + start, .count = members};
            if (members > 1 && !core::stable_sort(component, _earlier, nullptr, checker->allocator))
            {
                _refused(checker);
            }
            bool cycle = members > 1 || core::at(&checker->declared, root._value).self_dependent;
            if (cycle)
            {
                const symbol_row_t &head = _row(checker, component.data[0]);
                source::range_t range = _range(_context(checker, head.file), head.name_node);
                diagnostics::report(checker->diagnostics, code_t::e0210, range, _text(checker, range));
                for (uint32_t index = 1; index < members; index++)
                {
                    const symbol_row_t &other = _row(checker, component.data[index]);
                    diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text("in the cycle"));
                }
                for (uint32_t index = 0; index < members; index++)
                {
                    symbol_row_t &member = _row(checker, component.data[index]);
                    member.flags |= SYMBOL_ERRONEOUS;
                    member.type = TYPE_ERROR;
                }
            }
            for (uint32_t index = 0; index < members; index++)
            {
                // Read from the stack each time: checking a member never pushes to it, since its dependencies are done.
                _check_constant(checker, core::at(&checker->components, start + index));
            }
            checker->components.count = start;
        }

        void _resolve_constant(_checker_t *checker, symbol_t constant)
        {
            if (core::at(&checker->declared, constant._value).state != _resolution_state_t::unresolved)
            {
                return;
            }
            uint32_t base = checker->frames.count;
            uint32_t components = checker->components.count;
            _visit(checker, constant);
            while (checker->frames.count > base && !checker->refused)
            {
                _resolution_frame_t &frame = core::at(&checker->frames, checker->frames.count - 1);
                symbol_t current = frame.symbol;
                _declared_t &declared = core::at(&checker->declared, current._value);
                if (frame.next < declared.dependency_count)
                {
                    symbol_t dependency = core::at(&checker->dependencies, declared.first_dependency + frame.next);
                    frame.next++;
                    _declared_t &other = core::at(&checker->declared, dependency._value);
                    if (other.state == _resolution_state_t::unresolved)
                    {
                        _visit(checker, dependency);
                    }
                    else if (other.on_stack)
                    {
                        declared.lowlink = other.index < declared.lowlink ? other.index : declared.lowlink;
                        declared.self_dependent = declared.self_dependent || dependency._value == current._value;
                    }
                    continue;
                }
                checker->frames.count--;
                uint32_t lowlink = declared.lowlink;
                if (lowlink == declared.index)
                {
                    _finish_component(checker, current);
                }
                if (checker->frames.count > base)
                {
                    _declared_t &parent = core::at(&checker->declared, core::at(&checker->frames, checker->frames.count - 1).symbol._value);
                    parent.lowlink = lowlink < parent.lowlink ? lowlink : parent.lowlink;
                }
            }
            if (checker->refused)
            {
                // The walk stopped with its frames open: none is left for a later resolution to find. Each constant
                // it visited stays unfinished, which nothing reads: a use past a refusal is the error operand, and
                // check() stops at this phase.
                checker->frames.count = base;
                checker->components.count = components;
            }
        }

        void _finish_untyped_floats(_checker_t *checker)
        {
            model_t *model = checker->model;
            for (uint32_t index = model->first_declared; index < model->symbols.count; index++)
            {
                const symbol_row_t row = core::at(&model->symbols, index);
                bool constant = row.kind == symbol_kind_t::constant || row.kind == symbol_kind_t::local_constant;
                if (!constant || (row.flags & SYMBOL_ERRONEOUS) || !same(row.type, TYPE_UNTYPED_FLOAT) || row.uses != 0)
                {
                    continue;
                }
                // Nothing gives it a type, so its default type stands in for a use, at its expression (C4), and no use
                // gave the type for an operand's error to be labelled at (AI1).
                _context_t context = _context(checker, row.file);
                uint64_t bits = 0;
                PYCO_SCRIPT_UNUSED(_take_float(checker, row.value, TYPE_FLOAT32, _range(context, _value_node(context, row.node)), false, &bits)); // an error is reported where it stands
            }
        }
    } // namespace semantic
} // namespace pyco_script
