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
//
// **A struct's fields' defaults are members of the same walk** (06, 005/01 R2): a literal, and `T{}`, depend on the
// default of each field they leave out, a field without a default on its struct type's fields, and a default on what
// its expression names, so a cycle through defaults and constants, or defaults alone, is one E0210 like any other.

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
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            if ((kind == symbol_kind_t::constant || kind == symbol_kind_t::field) && !core::push(&checker->dependencies, symbol))
            {
                _refused(checker);
            }
        }

        // Every field of `structure`, as the dependencies of its default value.
        static void _depend_on_fields(_checker_t *checker, symbol_t structure)
        {
            uint32_t count = _row(checker, structure).field_count;
            for (uint32_t field = structure._value + 1; field <= structure._value + count; field++)
            {
                _depend(checker, {field});
            }
        }

        // The struct a literal's type names, by a name or a qualified name; 0 for any other.
        static symbol_t _literal_structure(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            symbol_t symbol = {0};
            symbol_t module = {0};
            if (_kind(context, type_node) == syntax::node_kind_t::name)
            {
                symbol = _meaning(checker, _lookup(checker, context, _name(context, type_node)));
            }
            else if (_kind(context, type_node) == syntax::node_kind_t::postfix && syntax::child_count(context.tree, type_node) == 2 && _is_qualified(checker, context, type_node, &module))
            {
                symbol = _export(checker, context, type_node, module, false);
            }
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::structure ? symbol : symbol_t{0};
        }

        // A literal of a struct depends on the default of each field it leaves out (06).
        static void _gather_literal(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            symbol_t structure = _literal_structure(checker, context, syntax::child(context.tree, node, 0));
            if (structure._value == 0)
            {
                return;
            }
            uint32_t count = _row(checker, structure).field_count;
            uint32_t values = syntax::child_count(context.tree, node);
            for (uint32_t field = structure._value + 1; field <= structure._value + count; field++)
            {
                bool named = false;
                for (uint32_t index = 1; index < values && !named; index++)
                {
                    uint32_t value = syntax::child(context.tree, node, index);
                    syntax::node_kind_t kind = _kind(context, value);
                    // `.name = value`, whose name is its second token, or E0606's `name = value`, its first.
                    if (kind == syntax::node_kind_t::field_value || kind == syntax::node_kind_t::undotted_field_value)
                    {
                        uint32_t token = _node(context, value).first_token + (kind == syntax::node_kind_t::field_value ? 1 : 0);
                        named = core::at(&context.tree->tokens.tokens, token).payload == _row(checker, {field}).name._value;
                    }
                }
                if (!named)
                {
                    _depend(checker, {field});
                }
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
            if (kind == syntax::node_kind_t::struct_literal)
            {
                _gather_literal(checker, context, node);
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
            if (row.kind == symbol_kind_t::field)
            {
                // Its default's names, or its type's default: a struct's every field. A field of a struct in error
                // (E0603) depends on nothing, so no cycle runs through it (Q-R2): its default is quiet.
                bool quiet = (row.flags & SYMBOL_ERRONEOUS) != 0;
                uint32_t value = quiet ? 0 : _default_node(checker, constant);
                if (value != 0)
                {
                    _gather(checker, context, value);
                }
                else if (!quiet && is_structure(&checker->model->types, representation(&checker->model->types, row.type)))
                {
                    _depend_on_fields(checker, _structure_of(checker, representation(&checker->model->types, row.type)));
                }
            }
            else
            {
                _gather(checker, context, _value_node(context, row.node));
            }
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
            bool certain = is_scalar(&checker->model->types, representation(&checker->model->types, type)) && is_untyped(&checker->model->types, value.type);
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
                if (is_untyped(&checker->model->types, operand.type) && is_numeric(&checker->model->types, representation(&checker->model->types, written)))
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

        value_t _default_value(_checker_t *checker, type_t type)
        {
            // A distinct type's is its representation's, a value of the representation's type (005/02 R4).
            type = representation(&checker->model->types, type);
            if (is_scalar(&checker->model->types, type))
            {
                return _typed_value(checker, type, 0);
            }
            if (!is_structure(&checker->model->types, type))
            {
                return {0};
            }
            symbol_t structure = _structure_of(checker, type);
            const symbol_row_t &row = _row(checker, structure);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return {0};
            }
            if (row.value._value != 0)
            {
                return row.value; // made once, by the first use of it
            }
            core::array_t<value_t> fields = {.allocator = checker->allocator};
            bool kept = core::resize(&fields, row.field_count);
            for (uint32_t index = 0; index < fields.count && kept; index++)
            {
                const symbol_row_t &field = _row(checker, {structure._value + 1 + index});
                fields.data[index] = (field.flags & SYMBOL_ERRONEOUS) ? value_t{0} : field.value;
                if (fields.data[index]._value == 0)
                {
                    core::destroy(&fields);
                    return {0};
                }
            }
            value_t value = kept ? _structure_value(checker, type, {.data = fields.data, .count = fields.count}) : value_t{0};
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&fields);
            _row(checker, structure).value = value;
            return value;
        }

        // A field's default (06): a constant expression of the field's type (E0316 for another type, E0209 for one that
        // is not constant), or its type's default without one. Checked where the struct is, as its use.
        static void _check_default(_checker_t *checker, symbol_t field)
        {
            const symbol_row_t row = _row(checker, field);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return; // its struct's E0603, its own E0601, or its type in error, or a cycle's: quiet
            }
            uint32_t node = _default_node(checker, field);
            value_t value = {0};
            if (node == 0)
            {
                value = _default_value(checker, row.type);
            }
            else
            {
                _context_t context = _context(checker, row.file);
                context.requires_constant = true;
                symbol_t owner = checker->owner;
                checker->owner = row.target;
                _operand_t operand = _expression(checker, context, node, row.type);
                checker->owner = owner;
                _adapted_t adapted = same(operand.type, TYPE_ERROR) ? _adapted_t::failed : _adapt(checker, context, node, _range(context, node), &operand, row.type);
                if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, row.type)))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0316, _range(context, node));
                }
                else if (adapted == _adapted_t::adapted && operand.value._value == 0)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
                }
                else if (adapted == _adapted_t::adapted)
                {
                    value = operand.value;
                }
            }
            symbol_row_t &resolved = _row(checker, field);
            resolved.value = value;
            resolved.flags |= value._value == 0 ? SYMBOL_ERRONEOUS : 0u;
        }

        // Checks one constant's expression, every constant it names already resolved or erroneous, and every use in it
        // the constant's, even when a body's use started its resolution.
        static void _check_constant(_checker_t *checker, symbol_t constant)
        {
            if (_row(checker, constant).kind == symbol_kind_t::field)
            {
                _check_default(checker, constant);
                return;
            }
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
                // A field is written with its struct, `b_type.x` (06).
                core::string_builder_t *named = _scratch(checker);
                bool written = head.kind != symbol_kind_t::field ||
                               (core::append(named, core::text_of(checker->interner, _row(checker, head.target).name)) && core::append(named, core::text(".")) && core::append(named, _text(checker, range)));
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::report(checker->diagnostics, code_t::e0210, range, head.kind == symbol_kind_t::field ? core::view(named) : _text(checker, range));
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
