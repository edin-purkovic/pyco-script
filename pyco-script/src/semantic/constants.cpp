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
//
// **So are an enum's cases' values** (07, 18, 005/03 R1): a case depends on what its value names, and a name of a case,
// `priority.high`, and an enum's `T{}`, its first case, depend on that case.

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

        // A case's value after `=`: its last child when that is none of its annotations, its name and its payload
        // fields; 0 for a case without one (07).
        static uint32_t _case_value_node(const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            if (count < 2)
            {
                return 0;
            }
            uint32_t last = syntax::child(context.tree, node, count - 1);
            syntax::node_kind_t kind = _kind(context, last);
            bool annotated = _kind(context, syntax::child(context.tree, node, count - 2)) == syntax::node_kind_t::annotation;
            return kind == syntax::node_kind_t::payload_field || kind == syntax::node_kind_t::annotation || (annotated && kind == syntax::node_kind_t::name) ? 0 : last;
        }

        // A node of the walk (R34): a value node is its symbol; a type node its symbol with _TYPE_NODE, its state in
        // `type_declared`.
        static bool _is_type_node(symbol_t node)
        {
            return (node._value & _TYPE_NODE) != 0;
        }

        static symbol_t _node_symbol(symbol_t node)
        {
            return {node._value & ~_TYPE_NODE};
        }

        static _declared_t &_node_declared(_checker_t *checker, symbol_t node)
        {
            return _is_type_node(node) ? core::at(&checker->type_declared, node._value & ~_TYPE_NODE) : core::at(&checker->declared, node._value);
        }

        // What an alias or a distinct type names at the end of its chain, by its syntax (R34), so the walk's gathering
        // needs no type resolved: a name's symbol, an alias or a distinct type followed to its target or base, 0 for a
        // target of any other form. A chain that meets itself, E1601's, ends at 0.
        static symbol_t _shape_final(_checker_t *checker, symbol_t symbol)
        {
            checker->shape_walks++;
            while (symbol._value != 0 && symbol._value < checker->shape_marks.count && (_row(checker, symbol).kind == symbol_kind_t::alias || _row(checker, symbol).kind == symbol_kind_t::distinct_type))
            {
                if (checker->shape_marks.data[symbol._value] == checker->shape_walks)
                {
                    return {0};
                }
                checker->shape_marks.data[symbol._value] = checker->shape_walks;
                const symbol_row_t &row = _row(checker, symbol);
                _context_t context = _context(checker, row.file);
                uint32_t right = _right_of(checker, row);
                symbol_t module = {0};
                syntax::node_kind_t kind = _kind(context, right);
                if (kind == syntax::node_kind_t::name)
                {
                    symbol = _meaning(checker, _lookup(checker, context, _name(context, right)));
                }
                else if (kind == syntax::node_kind_t::postfix && syntax::child_count(context.tree, right) == 2 && _is_qualified(checker, context, right, &module))
                {
                    symbol = _meaning(checker, _export(checker, context, right, module, false));
                }
                else
                {
                    return {0};
                }
            }
            return symbol;
        }

        static void _push_dependency(_checker_t *checker, symbol_t node)
        {
            if (!core::push(&checker->dependencies, node))
            {
                _refused(checker);
            }
        }

        // A dependency on what `symbol` names: a constant, a field's default, a case, or every case of an enum, by the
        // enum, which an alias or a distinct type over one names too; and an alias's or a distinct type's type node
        // (R34), so its target is resolved first, a length in it naming a constant this one may need.
        static void _depend(_checker_t *checker, symbol_t symbol)
        {
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            if ((kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type) && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
            {
                _push_dependency(checker, {symbol._value | _TYPE_NODE});
                symbol = _shape_final(checker, symbol);
                bool enumeration = symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::enumeration;
                symbol = enumeration ? symbol : symbol_t{0};
                kind = enumeration ? symbol_kind_t::enumeration : symbol_kind_t::none;
            }
            bool member = kind == symbol_kind_t::constant || kind == symbol_kind_t::field || kind == symbol_kind_t::enum_case || (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));
            if (member && !core::push(&checker->dependencies, symbol))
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

        // A dependency on a type's default by its syntax (R34), so it is found before the type is resolved: through a
        // fixed array's element (`[4]tile{}` is `tile`'s default four times) to a struct's every field, or an enum by
        // its cases; any other default needs none (an optional's `none`, an array's empty one).
        static symbol_t _named_definition(_checker_t *checker, const _context_t &context, uint32_t type_node);

        // A dependency on a type's default by the type, once resolved (03 R8): a field's whose type names a generic
        // type's instance, or a parameter an instance binds, has a default its syntax can't name. Through fixed arrays
        // and distinct types to a struct's every field, or an enum by its cases, as by the syntax below.
        static void _depend_on_default_of(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t held = representation(types, type);
            while (is_fixed(types, held))
            {
                held = representation(types, fixed_element(types, held));
            }
            if (is_structure(types, held))
            {
                _depend_on_fields(checker, _structure_of(checker, held));
            }
            else if (is_enumeration(types, held))
            {
                _depend(checker, {enumeration_symbol(types, held)});
            }
        }

        static void _depend_on_type_default(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            // Through fixed arrays and the aliases and distinct types it names, each alias once (an alias cycle,
            // E1601's, ends), file by file.
            _context_t at = context;
            uint32_t node = type_node;
            symbol_t named = {0};
            checker->shape_walks++;
            for (;;)
            {
                if (_kind(at, node) == syntax::node_kind_t::fixed_array_type)
                {
                    node = syntax::child(at.tree, node, 1);
                    continue;
                }
                named = _named_definition(checker, at, node);
                symbol_kind_t reached = named._value != 0 ? _row(checker, named).kind : symbol_kind_t::none;
                if ((reached != symbol_kind_t::alias && reached != symbol_kind_t::distinct_type) || named._value >= checker->shape_marks.count || checker->shape_marks.data[named._value] == checker->shape_walks)
                {
                    break;
                }
                checker->shape_marks.data[named._value] = checker->shape_walks;
                const symbol_row_t &row = _row(checker, named);
                at = _context(checker, row.file);
                node = _right_of(checker, row);
            }
            symbol_kind_t kind = named._value != 0 ? _row(checker, named).kind : symbol_kind_t::none;
            if (kind == symbol_kind_t::structure)
            {
                _depend_on_fields(checker, named);
            }
            else if (kind == symbol_kind_t::enumeration)
            {
                _depend(checker, named);
            }
        }

        // A dependency on the layout a value of a type needs, by its syntax (AQ271): the field type nodes (R34) of
        // every struct and enum with payloads the type holds by value, through optionals, fixed arrays, results, the
        // fields and payloads themselves, and the aliases and distinct types it names, each definition once a walk, so
        // a length in one naming a constant this one needs is a cycle (E0210) and never a type resolved in error with
        // nothing reported. An array, a map, a span and a function value hold their parts apart, a word each, so the
        // walk stops at them. An explicit stack, its depth no type's (06 R46). A name of anything but a type adds
        // nothing.
        static void _depend_on_type_layout(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            struct pending_t
            {
                _context_t at;
                uint32_t node;
            };
            core::array_t<pending_t> pending = {.allocator = checker->allocator};
            uint32_t symbols = static_cast<uint32_t>(checker->model->symbols.count);
            if (checker->shape_marks.count < symbols && !core::resize(&checker->shape_marks, symbols))
            {
                _refused(checker);
                return;
            }
            uint32_t walk = ++checker->shape_walks;
            bool kept = core::push(&pending, pending_t{.at = context, .node = type_node});
            while (kept && pending.count > 0)
            {
                pending_t top = pending.data[--pending.count];
                syntax::node_kind_t kind = _kind(top.at, top.node);
                if (kind == syntax::node_kind_t::optional_type)
                {
                    kept = core::push(&pending, pending_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, 0)});
                    continue;
                }
                if (kind == syntax::node_kind_t::fixed_array_type)
                {
                    kept = core::push(&pending, pending_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, 1)});
                    continue;
                }
                if (kind == syntax::node_kind_t::result_type || kind == syntax::node_kind_t::results)
                {
                    for (uint32_t index = 0; index < syntax::child_count(top.at.tree, top.node) && kept; index++)
                    {
                        kept = core::push(&pending, pending_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, index)});
                    }
                    continue;
                }
                if (kind != syntax::node_kind_t::name && kind != syntax::node_kind_t::postfix)
                {
                    continue; // an array's, a map's, a span's or a function's parts are held apart
                }
                symbol_t named = _named_definition(checker, top.at, top.node);
                if (named._value == 0 || checker->shape_marks.data[named._value] == walk || (_row(checker, named).flags & SYMBOL_ERRONEOUS))
                {
                    continue;
                }
                checker->shape_marks.data[named._value] = walk;
                const symbol_row_t &row = _row(checker, named);
                _context_t defined = _context(checker, row.file);
                if (row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type)
                {
                    _push_dependency(checker, {named._value | _TYPE_NODE});
                    kept = core::push(&pending, pending_t{.at = defined, .node = _right_of(checker, row)});
                    continue;
                }
                // A struct's fields, or an enum's every case's payload fields: each one's type node, and its type.
                bool structure = row.kind == symbol_kind_t::structure;
                uint32_t groups = structure ? 1 : (row.kind == symbol_kind_t::enumeration ? row.field_count : 0);
                for (uint32_t group = 0; group < groups && kept; group++)
                {
                    const symbol_row_t &holder = structure ? row : _row(checker, {named._value + 1 + group});
                    uint32_t first = structure ? named._value + 1 : holder.first_field;
                    for (uint32_t field = first; field < first + holder.field_count && kept; field++)
                    {
                        _push_dependency(checker, {field | _TYPE_NODE});
                        kept = core::push(&pending, pending_t{.at = defined, .node = _field_type_node(checker, defined, _row(checker, {field}).node)});
                    }
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&pending);
        }

        // The definition a type's name names, by a name or a qualified name; 0 for any other.
        static symbol_t _named_definition(_checker_t *checker, const _context_t &context, uint32_t type_node)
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
            return symbol;
        }

        // The struct a literal's type names; 0 for any other.
        static symbol_t _literal_structure(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            symbol_t symbol = _named_definition(checker, context, type_node);
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::structure ? symbol : symbol_t{0};
        }

        // The enum a type's name names, through an alias or a distinct type, resolved before the constants are; 0 for
        // any other.
        static symbol_t _named_enumeration(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            symbol_t symbol = _named_definition(checker, context, type_node);
            if (symbol._value == 0 || (_row(checker, symbol).flags & SYMBOL_ERRONEOUS) || !(_row(checker, symbol).flags & SYMBOL_TYPE))
            {
                return {0};
            }
            // By its shape, so an alias of an enum is followed before any type is resolved (R34).
            symbol = _shape_final(checker, symbol);
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::enumeration ? symbol : symbol_t{0};
        }

        // The case a postfix names, `priority.high` or `shapes.kind.square`, and the suffix after its selector; 0 for
        // any other postfix.
        static symbol_t _named_case(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t *after)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            symbol_t module = {0};
            uint32_t at = _is_qualified(checker, context, node, &module) ? 2 : 1;
            symbol_t enumeration = {0};
            if (at == 2 && count >= 3)
            {
                symbol_t reached = _export(checker, context, node, module, false);
                bool typed = reached._value != 0 && !(_row(checker, reached).flags & SYMBOL_ERRONEOUS) && (_row(checker, reached).flags & SYMBOL_TYPE);
                symbol_t final = typed ? _shape_final(checker, reached) : symbol_t{0};
                enumeration = final._value != 0 && _row(checker, final).kind == symbol_kind_t::enumeration ? final : symbol_t{0};
            }
            else if (at == 1 && count >= 2)
            {
                enumeration = _named_enumeration(checker, context, syntax::child(context.tree, node, 0));
            }
            uint32_t selector = at < count ? syntax::child(context.tree, node, at) : 0;
            if (enumeration._value == 0 || selector == 0 || _kind(context, selector) != syntax::node_kind_t::selector)
            {
                return {0};
            }
            core::name_t name = {core::at(&context.tree->tokens.tokens, _node(context, selector).last_token).payload};
            symbol_t member = _member(checker, enumeration, name);
            *after = at + 1;
            return member._value != 0 && _row(checker, member).kind == symbol_kind_t::enum_case ? member : symbol_t{0};
        }

        // A literal of a struct depends on the default of each field it leaves out (06); an enum's `T{}` on its enum,
        // by its type's name, as every name of an enum does.
        static void _gather_literal(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            symbol_t structure = _literal_structure(checker, context, syntax::child(context.tree, node, 0));
            if (structure._value == 0)
            {
                return;
            }
            uint32_t count = _row(checker, structure).field_count;
            // Every field's type node (R34): a literal checks each value it gives against its field's type, and makes
            // its default from them all, a length among them naming a constant that may need this one.
            for (uint32_t field = structure._value + 1; field <= structure._value + count; field++)
            {
                _push_dependency(checker, {field | _TYPE_NODE});
            }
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

        // A constant's expression makes a value of the type a postfix's operand names, a conversion's (`pair(...)`) or
        // a case's (`wrap.empty`), and of each type argument its brackets give (`checked_convert[T](...)`,
        // `shapes.first[T](...)`), so it depends on each one's layout as on a literal's type (AQ280). A name of
        // anything but a type adds nothing, so an index's constant is passed over. A qualified operand's type is
        // another module's, checked before this one (17: imports are acyclic), so its layout needs no constant of this
        // one.
        static void _depend_on_named_layouts(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            symbol_t module = {0};
            if (!_is_qualified(checker, context, node, &module))
            {
                _depend_on_type_layout(checker, context, syntax::child(context.tree, node, 0));
            }
            for (uint32_t index = 1; index < syntax::child_count(context.tree, node); index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                for (uint32_t argument = 0; _kind(context, suffix) == syntax::node_kind_t::bracket && argument < syntax::child_count(context.tree, suffix); argument++)
                {
                    _depend_on_type_layout(checker, context, syntax::child(context.tree, suffix, argument));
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
            uint32_t after = 0;
            symbol_t named = kind == syntax::node_kind_t::postfix ? _named_case(checker, context, node, &after) : symbol_t{0};
            if (kind == syntax::node_kind_t::postfix)
            {
                _depend_on_named_layouts(checker, context, node);
            }
            if (named._value != 0)
            {
                // A case by its name depends on its enum, every case of it, as anything that may compare or fold its
                // value does; in a case's own value, on that case alone, so a case may name another of its enum.
                _depend(checker, _row(checker, named).target._value == checker->gathered_enumeration._value ? named : _row(checker, named).target);
                for (uint32_t index = after; index < syntax::child_count(context.tree, node); index++)
                {
                    _gather(checker, context, syntax::child(context.tree, node, index));
                }
                return;
            }
            if (kind == syntax::node_kind_t::postfix && _is_qualified(checker, context, node, &module))
            {
                _depend(checker, _export(checker, context, node, module, false));
            }
            if (kind == syntax::node_kind_t::struct_literal)
            {
                // Its value's layout, and its default when its type is no struct named (`?holder{}`, `[2]holder{}`:
                // AQ271, a cycle through them was missed); a struct named, its fields' defaults and types.
                uint32_t type_node = syntax::child(context.tree, node, 0);
                _depend_on_type_layout(checker, context, type_node);
                if (_literal_structure(checker, context, type_node)._value == 0)
                {
                    _depend_on_type_default(checker, context, type_node);
                }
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
            _declared_t &declared = _node_declared(checker, constant);
            checker->visits++;
            declared.index = checker->visits;
            declared.lowlink = checker->visits;
            declared.on_stack = true;
            declared.state = _resolution_state_t::visiting;
            const symbol_row_t &row = _row(checker, _node_symbol(constant));
            _context_t context = _context(checker, row.file);
            uint32_t first = checker->dependencies.count;
            if (_is_type_node(constant))
            {
                // A type node (R34): the constants its lengths name and the aliases and distinct types it names, by
                // its syntax, a field's type or an alias's target or a distinct type's base.
                _gather(checker, context, row.kind == symbol_kind_t::field ? _field_type_node(checker, context, row.node) : _right_of(checker, row));
            }
            else if (row.kind == symbol_kind_t::field)
            {
                // Its own type first (R34): its default is checked against it.
                _push_dependency(checker, {constant._value | _TYPE_NODE});
                // Its default's names, or its type's default: a struct's every field. A field of a struct in error
                // (E0603) depends on nothing, so no cycle runs through it (Q-R2): its default is quiet.
                bool quiet = (row.flags & SYMBOL_ERRONEOUS) != 0;
                uint32_t value = quiet ? 0 : _default_node(checker, constant);
                if (value != 0)
                {
                    _gather(checker, context, value);
                }
                else if (!quiet && _node_declared(checker, {constant._value | _TYPE_NODE}).state == _resolution_state_t::resolved)
                {
                    _depend_on_default_of(checker, row.type); // its type resolved, by its type (03 R8)
                }
                else if (!quiet)
                {
                    _depend_on_type_default(checker, context, _field_type_node(checker, context, row.node));
                }
            }
            else if (row.kind == symbol_kind_t::enumeration)
            {
                // Its cases, and its first case's payload fields, whose types' defaults its own is (005/03 R2). An enum
                // of no case has no first case: its symbol may be the program's last (AQ106).
                uint32_t payload = row.field_count > 0 ? _row(checker, {constant._value + 1}).field_count : 0;
                uint32_t first_field = row.field_count > 0 ? _row(checker, {constant._value + 1}).first_field : 0;
                for (uint32_t index = 0; index < row.field_count + payload; index++)
                {
                    symbol_t dependency = index < row.field_count ? symbol_t{constant._value + 1 + index} : symbol_t{first_field + index - row.field_count};
                    if (!core::push(&checker->dependencies, dependency))
                    {
                        _refused(checker);
                    }
                }
            }
            else if (row.kind == symbol_kind_t::enum_case)
            {
                uint32_t value = _case_value_node(context, row.node);
                checker->gathered_enumeration = row.target;
                if (value != 0)
                {
                    _gather(checker, context, value);
                }
                checker->gathered_enumeration = {0};
            }
            else
            {
                // A typed definition's type too, E0211's form, which its check resolves.
                if (_kind(context, row.node) == syntax::node_kind_t::typed_definition)
                {
                    _gather(checker, context, syntax::child(context.tree, row.node, syntax::child_count(context.tree, row.node) - 2));
                }
                _gather(checker, context, _value_node(context, row.node));
            }
            _declared_t &gathered = _node_declared(checker, constant);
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
            bool certain = is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)) && is_untyped(&checker->model->types, value.type);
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
                if (is_untyped(&checker->model->types, operand.type) && is_numeric(&checker->model->types, operand_representation(&checker->model->types, written)))
                {
                    operand = _constant_to_distinct(checker, context, value_node, written, &operand) ? _convert(checker, written, operand, _range(context, value_node), _range(context, value_node)) : ERROR_OPERAND;
                }
                return same(operand.type, written) && operand.value._value != 0 ? operand : ERROR_OPERAND;
            }
            uint32_t right = _value_node(context, definition);
            _operand_t operand = _expression(checker, context, right, TYPE_NONE);
            // A function value stored in a constant is E1103 before any other code (12, plans/006-abstraction 01 R10).
            if (_escapes(checker, context, right, &operand, "stored in a constant"))
            {
                return ERROR_OPERAND;
            }
            if (!same(operand.type, TYPE_ERROR) && operand.value._value == 0)
            {
                // An interface value, or one held in the value, has no constant form (18, AQ436): E1803, its note
                // naming the place; any other value that is not constant E0209.
                if (!_interface_held(checker, operand.type, code_t::e1803, _range(context, right), core::text("constant form")))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, right));
                }
                return ERROR_OPERAND;
            }
            return operand;
        }

        static value_t _ok_value(_checker_t *checker, type_t result, bool zero);

        // A value of `type` whose every bit is zero, as an empty optional holds it (005/04 R5): a scalar's 0, a
        // struct's every field's zero, an enum with payloads' first case, tag 0, with its payload's zeros, a result's
        // `ok` of zeros, a string's `""` and an array's empty array (005/05 R1, 005/06 R1), an enum without payloads' 0
        // of its underlying type, as a case's value is typed, which no case need have, since nothing reads an empty
        // optional's value, an optional's `none`; 0 for a type in error. A field's type nests at most E9918's depth,
        // and an optional's the parser's. Each type's once (AQ181): a record's members are its fields' zero values,
        // shared, so `s_k`'s is k values, not 2^k, as `_default_value`'s are.
        // A value of 15's types (005/08 R4): a vector's every component zero; a `quat`'s and a matrix's zero too, or
        // with `identity` the identity, a `quat`'s `w` 1 and a matrix's diagonal 1. A matrix's members are its columns,
        // each a `vec` value; 0 when a value could not be made.
        static value_t _math_value(_checker_t *checker, type_t type, bool identity)
        {
            const type_table_t *types = &checker->model->types;
            if (is_vector(types, type))
            {
                value_t zero = _typed_value(checker, vector_component(types, type), 0);
                const value_t members[4] = {zero, zero, zero, zero};
                return zero._value == 0 ? value_t{0} : _structure_value(checker, type, {.data = members, .count = vector_count(types, type)});
            }
            value_t zero = _typed_value(checker, TYPE_FLOAT32, 0);
            value_t one = identity ? _typed_value(checker, TYPE_FLOAT32, core::bits_of(1.0f)) : zero;
            if (zero._value == 0 || one._value == 0)
            {
                return {0};
            }
            if (is_quaternion(types, type))
            {
                const value_t members[4] = {zero, zero, zero, one};
                return _structure_value(checker, type, {.data = members, .count = 4});
            }
            uint32_t count = matrix_count(types, type);
            value_t columns[4] = {};
            for (uint32_t column = 0; column < count; column++)
            {
                value_t components[4] = {zero, zero, zero, zero};
                components[column] = one;
                columns[column] = _structure_value(checker, matrix_column(types, type), {.data = components, .count = count});
                if (columns[column]._value == 0)
                {
                    return {0};
                }
            }
            return _structure_value(checker, type, {.data = columns, .count = count});
        }

        static value_t _zero_value_of(_checker_t *checker, type_t type);

        static value_t _zero_value(_checker_t *checker, type_t type)
        {
            type = representation(&checker->model->types, type);
            if (const uint32_t *known = core::find(&checker->zero_values, type._value))
            {
                return {*known};
            }
            value_t value = _zero_value_of(checker, type);
            if (value._value != 0 && !core::insert(&checker->zero_values, type._value, value._value))
            {
                _refused(checker);
            }
            return value;
        }

        static value_t _zero_value_of(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            if (is_optional(types, type))
            {
                return _none_value(checker, type);
            }
            if (is_result(types, type))
            {
                return _ok_value(checker, type, true);
            }
            if (same(type, TYPE_STRING))
            {
                return _string_value(checker, core::text("")); // its word all zero bits (20, 005/05 R1)
            }
            if (is_array(types, type))
            {
                return _array_value(checker, type, {}); // the empty array, its word all zero bits (005/06 R1)
            }
            if (is_map(types, type))
            {
                return _map_value(checker, type, {}); // the empty map (005/07 R1)
            }
            if (is_interface(types, type))
            {
                // A zero slot, no value (plans/006-abstraction 02 R2): what an absent `?shape` holds, never read as a
                // value, as a `quat`'s zero is not its default.
                return _structure_value(checker, type, {});
            }
            if (is_fixed(types, type))
            {
                // Its element's zero repeated (005/06 R35); none for `[0]T`.
                if (fixed_length(types, type) == 0)
                {
                    return _array_value(checker, type, {});
                }
                value_t element = _zero_value(checker, fixed_element(types, type));
                return element._value == 0 ? value_t{0} : _array_value(checker, type, {.data = &element, .count = 1});
            }
            if (is_enumeration(types, type) && !has_payloads(types, type))
            {
                return _typed_value(checker, enumeration_underlying(types, type), 0);
            }
            if (is_math_type(types, type))
            {
                // Every component zero (005/08 R4; AQ278: none was made, so `?vec2`'s `none` was an error operand
                // with nothing reported). A `quat`'s and a matrix's too: zero bytes standing for no value, never read
                // as one, unlike their default, the identity (`_default_value`).
                return _math_value(checker, type, false);
            }
            // An enum is no scalar to ask: one with payloads is a record, below (AQ120: is_scalar asserted on it).
            if (!is_enumeration(types, type) && is_scalar(types, type))
            {
                return _typed_value(checker, type, 0);
            }
            uint32_t first = 0;
            uint32_t count = 0;
            value_t tag = {0};
            if (is_structure(types, type))
            {
                symbol_t structure = _structure_of(checker, type);
                if (_row(checker, structure).flags & SYMBOL_ERRONEOUS)
                {
                    return {0};
                }
                first = structure._value + 1;
                count = _row(checker, structure).field_count;
            }
            else if (is_enumeration(types, type))
            {
                symbol_t enumeration = {enumeration_symbol(types, type)};
                const symbol_row_t &taken = _row(checker, {enumeration._value + 1});
                if (_row(checker, enumeration).field_count == 0 || (taken.flags & SYMBOL_ERRONEOUS))
                {
                    return {0};
                }
                if (taken.field_count == 0)
                {
                    return taken.value;
                }
                tag = taken.value; // a case with a payload: its own value is its tag
                first = taken.first_field;
                count = taken.field_count;
            }
            else
            {
                return {0};
            }
            core::array_t<value_t> members = {.allocator = checker->allocator};
            bool kept = tag._value == 0 || core::push(&members, tag);
            for (uint32_t index = 0; index < count && kept; index++)
            {
                const symbol_row_t &field = _row(checker, {first + index});
                value_t value = (field.flags & SYMBOL_ERRONEOUS) ? value_t{0} : _zero_value(checker, field.type);
                if (value._value == 0)
                {
                    core::destroy(&members);
                    return {0};
                }
                kept = core::push(&members, value);
            }
            if (!kept)
            {
                _refused(checker);
            }
            value_t value = kept ? _structure_value(checker, type, {.data = members.data, .count = members.count}) : value_t{0};
            core::destroy(&members);
            return value;
        }

        value_t _none_value(_checker_t *checker, type_t optional)
        {
            value_t zero = _zero_value(checker, optional_value(&checker->model->types, optional));
            if (zero._value == 0)
            {
                return {0};
            }
            const value_t members[] = {zero, _typed_value(checker, TYPE_BOOL, 0)};
            return _structure_value(checker, optional, {.data = members, .count = 2});
        }

        // A result's `ok` (005/04 R2, R5): its tag, 0, then each success value's default, `T{}`, or with `zero` each's
        // zero value; 0 when one has none.
        static value_t _ok_value(_checker_t *checker, type_t result, bool zero)
        {
            const type_table_t *types = &checker->model->types;
            type_t success = result_success(types, result);
            bool several = kind_of(types, success) == type_kind_t::results;
            uint32_t count = several ? result_count(types, success) : 1;
            core::array_t<value_t> members = {.allocator = checker->allocator};
            bool kept = core::push(&members, _typed_value(checker, TYPE_UINT32, RESULT_OK));
            for (uint32_t index = 0; index < count && kept; index++)
            {
                type_t held = several ? result_at(types, success, index) : success;
                value_t value = zero ? _zero_value(checker, held) : _default_value(checker, held);
                if (value._value == 0)
                {
                    core::destroy(&members);
                    return {0};
                }
                kept = core::push(&members, value);
            }
            if (!kept)
            {
                _refused(checker);
            }
            value_t value = kept ? _structure_value(checker, result, {.data = members.data, .count = members.count}) : value_t{0};
            core::destroy(&members);
            return value;
        }

        static bool _lacking_default(_checker_t *checker, type_t type, core::array_t<uint32_t> *met, core::string_builder_t *path, type_t *found);

        // One step of `_lacking_default`'s walk: the path cut back to `mark`, `first` and `second` written after it,
        // then `inner` walked.
        static bool _lacking_step(_checker_t *checker, uint32_t mark, core::string_view_t first, core::string_view_t second, type_t inner, core::array_t<uint32_t> *met, core::string_builder_t *path,
                                  type_t *found)
        {
            path->bytes.count = mark;
            if (!core::append(path, first) || !core::append(path, second))
            {
                _refused(checker);
                return false;
            }
            return _lacking_default(checker, inner, met, path, found);
        }

        // Whether a value of `type` has no default (plans/006-abstraction 02 R10, AQ428): an interface value, or a type
        // that holds one by value, through a struct's field without a default of its own, a fixed array's element (of
        // a length past 0), an enum's first case's payload, a result's success values and a distinct type's base. An
        // optional, an array and a map keep theirs, `none` and empty. The first such place's path is written to
        // `path`, `.field` for a field, `.case.field` for a payload's and `[_]` for an element, and its interface to
        // `*found`.
        static bool _lacking_default(_checker_t *checker, type_t type, core::array_t<uint32_t> *met, core::string_builder_t *path, type_t *found)
        {
            const type_table_t *types = &checker->model->types;
            if (same(type, TYPE_ERROR) || type._value < BUILT_IN_TYPE_COUNT || checker->refused)
            {
                return false;
            }
            // A type parameter has a default under `defaulted` alone (14, plans/006-abstraction 03 R7), and its caller
            // reports E1404 for one that lacks it.
            if (is_interface(types, type) || (is_parameter(types, type) && !_parameter_has(checker, type, CONSTRAINT_DEFAULTED)))
            {
                *found = type;
                return true;
            }
            if (is_parameter(types, type))
            {
                return false;
            }
            for (uint32_t index = 0; index < met->count; index++)
            {
                if (met->data[index] == type._value)
                {
                    return false;
                }
            }
            if (!core::push(met, type._value))
            {
                _refused(checker);
                return false;
            }
            uint32_t mark = path->bytes.count;
            switch (kind_of(types, type))
            {
            case type_kind_t::distinct:
                return _lacking_step(checker, mark, {}, {}, distinct_base(types, type), met, path, found);
            case type_kind_t::fixed:
                return fixed_length(types, type) > 0 && _lacking_step(checker, mark, core::text("[_]"), {}, fixed_element(types, type), met, path, found);
            case type_kind_t::result:
            {
                type_t success = result_success(types, type);
                bool several = kind_of(types, success) == type_kind_t::results;
                uint32_t count = several ? result_count(types, success) : 1;
                for (uint32_t index = 0; index < count; index++)
                {
                    if (_lacking_step(checker, mark, {}, {}, several ? result_at(types, success, index) : success, met, path, found))
                    {
                        return true;
                    }
                }
                return false;
            }
            case type_kind_t::structure:
            {
                symbol_t structure = _structure_of(checker, type);
                uint32_t fields = _row(checker, structure).field_count;
                for (uint32_t index = 0; index < fields; index++)
                {
                    symbol_t field = {structure._value + 1 + index};
                    const symbol_row_t &row = _row(checker, field);
                    if (_default_node(checker, field) == 0 && _lacking_step(checker, mark, core::text("."), core::text_of(checker->interner, row.name), row.type, met, path, found))
                    {
                        return true;
                    }
                }
                return false;
            }
            case type_kind_t::enumeration:
            {
                symbol_t enumeration = {enumeration_symbol(types, type)};
                if (_row(checker, enumeration).field_count == 0)
                {
                    return false;
                }
                const symbol_row_t &first = _row(checker, {enumeration._value + 1});
                if (!core::append(path, core::text(".")) || !core::append(path, core::text_of(checker->interner, first.name)))
                {
                    _refused(checker);
                    return false;
                }
                uint32_t named = path->bytes.count;
                for (uint32_t field = first.first_field; field < first.first_field + first.field_count; field++)
                {
                    const symbol_row_t &payload = _row(checker, {field});
                    if (_lacking_step(checker, named, core::text("."), core::text_of(checker->interner, payload.name), payload.type, met, path, found))
                    {
                        return true;
                    }
                }
                return false;
            }
            default:
                return false;
            }
        }

        bool _lacks_default(_checker_t *checker, type_t type)
        {
            core::array_t<uint32_t> met = {.allocator = checker->allocator};
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            type_t found = TYPE_NONE;
            bool lacking = _lacking_default(checker, type, &met, &path, &found);
            core::destroy(&met);
            core::destroy(&path);
            return lacking;
        }

        bool _no_default(_checker_t *checker, type_t type, source::range_t range, core::view_t<const symbol_t> fields)
        {
            const type_table_t *types = &checker->model->types;
            core::array_t<uint32_t> met = {.allocator = checker->allocator};
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            core::string_builder_t name = {.bytes = {.allocator = checker->allocator}};
            bool reported = false;
            // The type's own place, or each field a literal leaves out that has no default, a note each.
            uint32_t count = fields.count == 0 ? 1 : fields.count;
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                type_t found = TYPE_NONE;
                core::clear(&met);
                path.bytes.count = 0;
                bool lacking = false;
                if (fields.count == 0)
                {
                    lacking = _lacking_default(checker, type, &met, &path, &found);
                }
                else
                {
                    // A refused append is the compile's refusal, never a field found to have a default (l0620,
                    // bc7bba2's checker fuzz: the walk was skipped and the compile ended failed).
                    const symbol_row_t &row = _row(checker, fields.data[index]);
                    if (!core::append(&path, core::text(".")) || !core::append(&path, core::text_of(checker->interner, row.name)))
                    {
                        _refused(checker);
                        break;
                    }
                    lacking = _lacking_default(checker, row.type, &met, &path, &found);
                }
                if (!lacking)
                {
                    continue;
                }
                if (is_parameter(types, found))
                {
                    // A type parameter without `defaulted` (03 R7): E1404 with its fix, once.
                    if (!reported)
                    {
                        _parameter_lacks(checker, found, CONSTRAINT_DEFAULTED, range);
                        reported = true;
                    }
                    continue;
                }
                if (!reported)
                {
                    name.bytes.count = 0;
                    if (!append_type_name(&name, types, type))
                    {
                        _refused(checker);
                        break;
                    }
                    diagnostics::report(checker->diagnostics, code_t::e0615, range, core::view(&name));
                    diagnostics::label(checker->diagnostics, range, core::text("a default value is needed here"));
                    reported = true;
                }
                core::string_builder_t *note = _scratch(checker);
                bool written = path.bytes.count == 0
                                   ? core::append(note, core::text("`")) && append_type_name(note, types, found) && core::append(note, core::text("` is an interface, which has no default value: a value converts to it"))
                                   : core::append(note, core::text("`")) && core::append(note, core::view(&name)) && core::append(note, core::view(&path)) && core::append(note, core::text("` is `")) &&
                                         append_type_name(note, types, found) && core::append(note, core::text("`, an interface, which has no default value"));
                if (!written)
                {
                    _refused(checker);
                    break;
                }
                diagnostics::note(checker->diagnostics, core::view(note));
            }
            core::destroy(&met);
            core::destroy(&path);
            core::destroy(&name);
            return reported;
        }

        value_t _default_value(_checker_t *checker, type_t type)
        {
            // A distinct type's is its representation's, a value of the representation's type (005/02 R4).
            type = representation(&checker->model->types, type);
            if (is_optional(&checker->model->types, type))
            {
                return _none_value(checker, type); // `?T{}` is `none` (08)
            }
            if (is_result(&checker->model->types, type))
            {
                return _ok_value(checker, type, false); // `T{}` of a result is `.ok(T{})` (005/04 R2)
            }
            if (same(type, TYPE_STRING))
            {
                return _string_value(checker, core::text("")); // `string{}` is `""` (06)
            }
            if (is_array(&checker->model->types, type))
            {
                return _array_value(checker, type, {}); // `[]T{}` is the empty array (09)
            }
            if (is_map(&checker->model->types, type))
            {
                return _map_value(checker, type, {}); // `[K: V]{}` is the empty map (09)
            }
            if (is_fixed(&checker->model->types, type))
            {
                // `[N]T{}` is N of its element's default (09), held once, the repeated form (005/06 R35): one member
                // stands for every element, so its length never sets a compile's memory. `[0]T{}` holds none.
                if (fixed_length(&checker->model->types, type) == 0)
                {
                    return _array_value(checker, type, {});
                }
                value_t element = _default_value(checker, fixed_element(&checker->model->types, type));
                return element._value == 0 ? value_t{0} : _array_value(checker, type, {.data = &element, .count = 1});
            }
            if (is_enumeration(&checker->model->types, type))
            {
                // Its first case (07), resolved already: `T{}` and a field without a default depend on its enum. One
                // with payloads: the first case, each payload field at its type's default (005/03 R2).
                symbol_t enumeration = {enumeration_symbol(&checker->model->types, type)};
                symbol_t first = {enumeration._value + 1};
                if (_row(checker, enumeration).field_count == 0 || (_row(checker, first).flags & SYMBOL_ERRONEOUS))
                {
                    return {0};
                }
                const symbol_row_t &taken = _row(checker, first);
                if (taken.field_count == 0)
                {
                    return taken.value;
                }
                core::array_t<value_t> members = {.allocator = checker->allocator};
                bool kept = core::push(&members, taken.value); // a case with a payload: its own value is its tag
                for (uint32_t index = 0; index < taken.field_count && kept; index++)
                {
                    const symbol_row_t &field = _row(checker, {taken.first_field + index});
                    value_t value = (field.flags & SYMBOL_ERRONEOUS) ? value_t{0} : _default_value(checker, field.type);
                    if (value._value == 0)
                    {
                        core::destroy(&members);
                        return {0};
                    }
                    kept = core::push(&members, value);
                }
                if (!kept)
                {
                    _refused(checker);
                }
                value_t value = kept ? _structure_value(checker, type, {.data = members.data, .count = members.count}) : value_t{0};
                core::destroy(&members);
                return value;
            }
            if (is_scalar(&checker->model->types, type))
            {
                return _typed_value(checker, type, 0);
            }
            if (is_math_type(&checker->model->types, type))
            {
                // A vector's every component zero; `quat{}`, `mat3{}` and `mat4{}` the identity (06 "Default values",
                // 15; 005/08 R4).
                return _math_value(checker, type, true);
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
                    diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, row.type, code_t::e0316), _range(context, node));
                }
                else if (adapted == _adapted_t::adapted && operand.value._value == 0)
                {
                    // A default holding an interface value has no constant form (06, 18, AQ436): E1803.
                    if (!_interface_held(checker, operand.type, code_t::e1803, _range(context, node), core::text("constant form")))
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
                    }
                }
                else if (adapted == _adapted_t::adapted)
                {
                    value = operand.value;
                }
            }
            symbol_row_t &resolved = _row(checker, field);
            resolved.value = value;
            // A field whose type has no default (R10, AQ428) has none and is no error: a literal gives it, and `T{}`
            // and a literal leaving it out are E0615. Nor has one whose type mentions a type parameter, in its
            // generic's own code: its default is its instance's type's, if any (plans/006-abstraction 03 R3, R7).
            bool lacking = node == 0 && value._value == 0 && (mentions_parameter(&checker->model->types, row.type) || _lacks_default(checker, row.type));
            _row(checker, field).flags |= value._value == 0 && !lacking ? SYMBOL_ERRONEOUS : 0u;
        }

        // A case's value (07): its position from 0, or the constant integer after its `=`, of its enum's underlying
        // type, an untyped constant taking it. E0703 at the value for one that is not constant, not an integer of that
        // type, or does not fit it, and at the case's name for a position that does not fit. Whether the values differ
        // is checked once every case is resolved (_check_case_values). An enum with payloads has no integer (R9): each
        // case's value is its tag, its position as a uint32, and a value after `=` is E0703 at it.
        static void _check_case(_checker_t *checker, symbol_t member)
        {
            const symbol_row_t row = _row(checker, member);
            const symbol_row_t &enumeration = _row(checker, row.target);
            const type_table_t *types = &checker->model->types;
            if ((row.flags & SYMBOL_ERRONEOUS) || (enumeration.flags & SYMBOL_ERRONEOUS) || !is_enumeration(types, enumeration.type))
            {
                _row(checker, member).flags |= SYMBOL_ERRONEOUS;
                return;
            }
            bool payloads = has_payloads(types, enumeration.type);
            type_t underlying = payloads ? TYPE_UINT32 : enumeration_underlying(types, enumeration.type);
            _context_t context = _context(checker, row.file);
            uint32_t node = _case_value_node(context, row.node);
            uint64_t bits = 0;
            bool fits = false;
            if (payloads)
            {
                bits = member._value - row.target._value - 1;
                fits = node == 0;
                if (!fits)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node));
                }
            }
            else if (node == 0)
            {
                fits = core::fits(core::exact_from_unsigned(member._value - row.target._value - 1), bit_width(types, underlying), is_signed(types, underlying), &bits);
                if (!fits)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, row.name_node));
                }
            }
            else
            {
                context.requires_constant = true;
                symbol_t owner = checker->owner;
                checker->owner = row.target;
                _operand_t operand = _expression(checker, context, node, underlying);
                checker->owner = owner;
                if (!same(operand.type, TYPE_ERROR))
                {
                    if (operand.value._value != 0 && same(operand.type, TYPE_UNTYPED_INTEGER))
                    {
                        fits = core::fits(_constant(checker, operand.value).integer, bit_width(types, underlying), is_signed(types, underlying), &bits);
                    }
                    else if (operand.value._value != 0 && same(operand.type, underlying))
                    {
                        fits = true;
                        bits = _constant(checker, operand.value).bits;
                    }
                    if (!fits)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node));
                    }
                }
            }
            symbol_row_t &resolved = _row(checker, member);
            if (fits && payloads)
            {
                // R9: a value of an enum with payloads is a record, its members its tag and then its case's payload
                // fields. A case without a payload is such a value, its tag alone; one with a payload is no value until
                // it is given one, so its own is its tag, a uint32.
                value_t tag = _typed_value(checker, TYPE_UINT32, bits);
                resolved.value = tag._value != 0 && row.field_count == 0 ? _structure_value(checker, enumeration.type, {.data = &tag, .count = 1}) : tag;
            }
            else
            {
                resolved.value = fits ? _typed_value(checker, underlying, bits) : value_t{0};
            }
            resolved.flags |= resolved.value._value == 0 ? SYMBOL_ERRONEOUS : 0u;
        }

        // Checks one constant's expression, every constant it names already resolved or erroneous, and every use in it
        // the constant's, even when a body's use started its resolution.
        static void _check_constant(_checker_t *checker, symbol_t constant)
        {
            if (_is_type_node(constant))
            {
                _resolve_node_type(checker, _node_symbol(constant));
                return;
            }
            if (_row(checker, constant).kind == symbol_kind_t::field)
            {
                _check_default(checker, constant);
                return;
            }
            if (_row(checker, constant).kind == symbol_kind_t::enum_case)
            {
                _check_case(checker, constant);
                return;
            }
            if (_row(checker, constant).kind == symbol_kind_t::enumeration)
            {
                return; // its cases are its members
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

        // Program order: by symbol, a field's type node before its value node (R34).
        static bool _earlier(const symbol_t &first, const symbol_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // ids alone order symbols
            uint32_t left = _node_symbol(first)._value;
            uint32_t right = _node_symbol(second)._value;
            return left < right || (left == right && _is_type_node(first) && !_is_type_node(second));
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
            bool values = false; // a value node among its members: a cycle through it is E0210 (R34)
            for (uint32_t index = start; index < checker->components.count; index++)
            {
                _declared_t &declared = _node_declared(checker, core::at(&checker->components, index));
                declared.on_stack = false;
                declared.state = _resolution_state_t::resolved;
                values = values || !_is_type_node(core::at(&checker->components, index));
            }
            // In id order, which is path and source order, so the report and the checks come out the same however the
            // walk reached the component (V13).
            core::view_t<symbol_t> component = {.data = checker->components.data + start, .count = members};
            if (members > 1 && !core::stable_sort(component, _earlier, nullptr, checker->allocator))
            {
                _refused(checker);
            }
            bool cycle = members > 1 || _node_declared(checker, root).self_dependent;
            // An enum is a member only for its cases: the report is at the first constant, default or case, and the
            // enum itself stays as it is, its other cases' uses its own (005/03 R1). Type nodes alone are an alias
            // cycle, which `_definition_type` reports as E1601 when its members are checked (R34).
            uint32_t first = 0;
            while (first < members && !_is_type_node(component.data[first]) && _row(checker, component.data[first]).kind == symbol_kind_t::enumeration)
            {
                first++;
            }
            cycle = cycle && first < members && values;
            if (cycle)
            {
                const symbol_row_t &head = _row(checker, _node_symbol(component.data[first]));
                source::range_t range = _range(_context(checker, head.file), head.name_node);
                // A field is written with its struct, `b_type.x` (06), and a case with its enum, `priority.low` (07).
                bool qualified = head.kind == symbol_kind_t::field || head.kind == symbol_kind_t::enum_case;
                core::string_builder_t *named = _scratch(checker);
                bool written = !qualified || (core::append(named, core::text_of(checker->interner, _row(checker, head.target).name)) && core::append(named, core::text(".")) && core::append(named, _text(checker, range)));
                if (!written)
                {
                    _refused(checker);
                }
                diagnostics::report(checker->diagnostics, code_t::e0210, range, qualified ? core::view(named) : _text(checker, range));
                for (uint32_t index = first + 1; index < members; index++)
                {
                    // A field's type node and its value node label one place once.
                    symbol_t node = component.data[index];
                    const symbol_row_t &other = _row(checker, _node_symbol(node));
                    bool repeated = _node_symbol(node)._value == _node_symbol(component.data[index - 1])._value;
                    if ((_is_type_node(node) || other.kind != symbol_kind_t::enumeration) && !repeated && _node_symbol(node)._value != _node_symbol(component.data[first])._value)
                    {
                        diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text("in the cycle"));
                    }
                }
                for (uint32_t index = first; index < members; index++)
                {
                    symbol_t node = component.data[index];
                    symbol_row_t &member = _row(checker, _node_symbol(node));
                    if (_is_type_node(node) || member.kind != symbol_kind_t::enumeration)
                    {
                        member.flags |= SYMBOL_ERRONEOUS;
                        member.type = member.kind == symbol_kind_t::enum_case ? member.type : TYPE_ERROR;
                    }
                    if (_is_type_node(node))
                    {
                        // Its type resolved, in error: neither its check nor `_definition_type` resolves it again.
                        core::at(&checker->declared, _node_symbol(node)._value).type_state = _resolution_state_t::resolved;
                    }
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
            if (_node_declared(checker, constant).state != _resolution_state_t::unresolved)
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
                _declared_t &declared = _node_declared(checker, current);
                if (frame.next < declared.dependency_count)
                {
                    symbol_t dependency = core::at(&checker->dependencies, declared.first_dependency + frame.next);
                    frame.next++;
                    _declared_t &other = _node_declared(checker, dependency);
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
                    _declared_t &parent = _node_declared(checker, core::at(&checker->frames, checker->frames.count - 1).symbol);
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

        void _check_case_values(_checker_t *checker, symbol_t enumeration)
        {
            if (is_enumeration(&checker->model->types, _row(checker, enumeration).type) && has_payloads(&checker->model->types, _row(checker, enumeration).type))
            {
                return; // its cases' tags are their positions, distinct by construction (R9)
            }
            uint32_t count = _row(checker, enumeration).field_count;
            core::hash_map_t<uint64_t, uint32_t> seen = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                symbol_t member = {enumeration._value + 1 + index};
                const symbol_row_t &row = _row(checker, member);
                if (row.flags & SYMBOL_ERRONEOUS)
                {
                    continue;
                }
                uint64_t bits = _constant(checker, row.value).bits;
                const uint32_t *earlier = core::find(&seen, bits);
                if (!earlier)
                {
                    if (!core::insert(&seen, bits, member._value))
                    {
                        _refused(checker);
                    }
                    continue;
                }
                _context_t context = _context(checker, row.file);
                uint32_t node = _case_value_node(context, row.node);
                diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node != 0 ? node : row.name_node));
                const symbol_row_t &other = _row(checker, {*earlier});
                diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text("this case has the value first"));
            }
            core::destroy(&seen);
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
