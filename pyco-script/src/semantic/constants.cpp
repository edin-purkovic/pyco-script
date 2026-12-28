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
        // `type_declared`; a function's signature its symbol with _SIGNATURE_NODE, its state in `signature_declared`
        // (006/04 R1); its body its symbol with _BODY_NODE, both bits, its state in `body_declared` (R14). None but the
        // value node is a value: a cycle of them alone is no constant's.
        static uint32_t _node_kind(symbol_t node)
        {
            return node._value & _BODY_NODE;
        }

        static bool _is_type_node(symbol_t node)
        {
            return _node_kind(node) == _TYPE_NODE;
        }

        static bool _is_signature_node(symbol_t node)
        {
            return _node_kind(node) == _SIGNATURE_NODE;
        }

        static bool _is_body_node(symbol_t node)
        {
            return _node_kind(node) == _BODY_NODE;
        }

        static bool _is_value_node(symbol_t node)
        {
            return _node_kind(node) == 0;
        }

        static symbol_t _node_symbol(symbol_t node)
        {
            return {node._value & ~_BODY_NODE};
        }

        // A record's own nodes, told from a definition's by what their symbol is, a struct, an enum or an interface,
        // which has no signature and writes no type: its layout (with _TYPE_NODE), what laying a value of it out needs,
        // and its reach (with _SIGNATURE_NODE), what a run that meets its values does (AQ548). Neither has a check:
        // each stands for its edges, so what names a record depends on one node, however much the record holds.
        static bool _is_record_node(_checker_t *checker, symbol_t node)
        {
            symbol_kind_t kind = _is_type_node(node) || _is_signature_node(node) ? _row(checker, _node_symbol(node)).kind : symbol_kind_t::none;
            return kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration || kind == symbol_kind_t::interface_type;
        }

        static _declared_t &_node_declared(_checker_t *checker, symbol_t node)
        {
            uint32_t symbol = _node_symbol(node)._value;
            core::array_t<_declared_t> *states = _is_type_node(node) ? &checker->type_declared : _is_signature_node(node) ? &checker->signature_declared : _is_body_node(node) ? &checker->body_declared : &checker->declared;
            return core::at(states, symbol);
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
                _context_t context = _context(checker, place_of(row).file);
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
                    checker->instance_met = checker->instance_met || kind == syntax::node_kind_t::postfix;
                    return {0};
                }
            }
            return symbol;
        }

        static symbol_t _instance_record(_checker_t *checker, type_t type);
        static type_t _definition_written(_checker_t *checker, symbol_t named, bool make);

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
                symbol_t named = symbol;
                symbol = _shape_final(checker, symbol);
                if (symbol._value == 0 && checker->gathering_by_type)
                {
                    symbol = _instance_record(checker, _definition_written(checker, named, false)); // an alias of an instance (AQ604)
                }
                bool enumeration = symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::enumeration;
                symbol = enumeration ? symbol : symbol_t{0};
                kind = enumeration ? symbol_kind_t::enumeration : symbol_kind_t::none;
            }
            bool member = kind == symbol_kind_t::constant || kind == symbol_kind_t::field || kind == symbol_kind_t::enum_case || (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));
            if (member && !core::push(&checker->dependencies, symbol))
            {
                _refused(checker);
            }
            if (kind == symbol_kind_t::function && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
            {
                // A function named, called or as a value (006/04 R14, R15): its signature and its body, which a name
                // gives exactly (the shadowing ban), so they are visited on the walk's stack before the check.
                _push_dependency(checker, {symbol._value | _SIGNATURE_NODE});
                _push_dependency(checker, {symbol._value | _BODY_NODE});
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

        // The first case of an enum, whose payload fields' defaults its own is made of (07, 005/03 R2). An enum of no
        // case has none, its symbol the program's last perhaps (AQ106), and one in error is made of nothing (Q-R2).
        static symbol_row_t _first_case(_checker_t *checker, symbol_t enumeration)
        {
            const symbol_row_t &row = _row(checker, enumeration);
            return row.field_count > 0 && !(row.flags & SYMBOL_ERRONEOUS) ? _row(checker, {enumeration._value + 1}) : symbol_row_t{};
        }

        // The nodes an enum's default is made of: its cases, and its first case's payload fields.
        static void _depend_on_enumeration(_checker_t *checker, symbol_t enumeration)
        {
            const symbol_row_t first = _first_case(checker, enumeration);
            _depend(checker, enumeration);
            for (uint32_t field = 0; field < first.field_count; field++)
            {
                _depend(checker, {first.first_field + field});
            }
        }

        static symbol_t _named_definition(_checker_t *checker, const _context_t &context, uint32_t type_node);
        static symbol_t _instance_named(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t *bracket);
        static type_t _written_type(_checker_t *checker, const _context_t &context, uint32_t node, bool make);
        static type_t _written_instance(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t generic, uint32_t bracket, bool make);
        static bool _needed(_checker_t *checker, symbol_t node);

        // The struct or enum a member is of: a field's or a case's, a payload field's its case's; any other symbol.
        static symbol_t _record_of(_checker_t *checker, symbol_t member)
        {
            for (uint32_t step = 0; step < 2 && (_row(checker, member).kind == symbol_kind_t::field || _row(checker, member).kind == symbol_kind_t::enum_case); step++)
            {
                member = _row(checker, member).target;
            }
            return member;
        }

        // The member of its generic's own instance that an instance's field, case or payload field was copied from
        // (`_copied_field`), itself for the own instance's; none for any other symbol.
        static symbol_t _own_member_of(_checker_t *checker, symbol_t member)
        {
            symbol_t record = _record_of(checker, member);
            const symbol_row_t &held = _row(checker, record);
            if (record._value == member._value || !(held.flags & SYMBOL_INSTANCE) || held.target._value == 0 || _row(checker, held.target).kind != symbol_kind_t::generic_type)
            {
                return {0};
            }
            const symbol_row_t &generic = _row(checker, held.target);
            uint32_t own = generic.first_field + generic.field_count;
            symbol_t holder = _row(checker, member).target;
            if (holder._value == record._value)
            {
                return {own + (member._value - record._value)};
            }
            // A payload's field: at its place in its own case's.
            return {_row(checker, {own + (holder._value - record._value)}).first_field + (member._value - _row(checker, holder).first_field)};
        }

        // The generic type a struct or an enum is an instance of, its own instance among them, or itself.
        static symbol_t _generic_of(_checker_t *checker, symbol_t record)
        {
            const symbol_row_t &row = _row(checker, record);
            return (row.flags & SYMBOL_INSTANCE) && row.target._value != 0 && _row(checker, row.target).kind == symbol_kind_t::generic_type ? row.target : record;
        }

        // The generic whose own instance holds `member`, a field of its struct or a case of its enum, or none: such a
        // default or case's value is the generic's own code (03 R3, 006/04 R21), checked once, apart from any
        // instance, its generic's parameters named in it and refused there; an instance's is copied from it
        // (`_copied_value`).
        static symbol_t _own_generic_of(_checker_t *checker, symbol_t member)
        {
            return _own_member_of(checker, member)._value == member._value ? _row(checker, _record_of(checker, member)).target : symbol_t{0};
        }

        // What a record's default is made of, resolved by need: a struct's every field, or an enum by its cases and its
        // first case's payload. False when one is still being visited, an instance whose fields are being typed further
        // down, a cycle's, among them.
        static bool _record_default_known(_checker_t *checker, symbol_t record)
        {
            if (!_instance_completed(checker, record))
            {
                return false;
            }
            bool enumeration = _row(checker, record).kind == symbol_kind_t::enumeration;
            bool known = !enumeration || _needed(checker, record);
            const symbol_row_t held = enumeration ? _first_case(checker, record) : _row(checker, record);
            uint32_t first = enumeration ? held.first_field : record._value + 1;
            for (uint32_t field = first; field < first + held.field_count && !checker->refused; field++)
            {
                known = _needed(checker, {field}) && known;
            }
            return known;
        }

        // What a type's default is made of (06, 07, 08), by the type, once it is resolved: through distinct types,
        // fixed arrays and a result's success values (`T{}` of a result is `.ok(T{})`, 005/04 R2) to a struct's every
        // field, or an enum by its cases, its first case's payload among them. Any other default is made of nothing:
        // `none`, an empty array or map, a scalar's zero; and a result's error is no part of it. The one list for both
        // who ask (AQ532: a dependency stopped at a result, so its default was made of fields with no value yet, and
        // the field was in error with nothing reported): `now`, each is resolved by need, false when one is still being
        // visited; else each is a dependency of the node being visited. Each type is opened once, however many of a
        // result's success values share it, and the records asked for after them all, since a need may begin a walk of
        // the types itself.
        static bool _default_made_of(_checker_t *checker, type_t type, bool now)
        {
            const type_table_t *types = &checker->model->types;
            if (now && core::find(&checker->default_values, representation(types, type)._value) != nullptr)
            {
                return true; // made already, of every part's
            }
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            core::array_t<symbol_t> records = {.allocator = checker->allocator};
            bool kept = _type_walk(checker) && core::push(&pending, type);
            while (kept && pending.count > 0)
            {
                type_t held = representation(types, pending.data[--pending.count]);
                if (held._value < BUILT_IN_TYPE_COUNT || _type_met(checker, held))
                {
                    continue;
                }
                if (is_fixed(types, held))
                {
                    kept = core::push(&pending, fixed_element(types, held));
                }
                else if (is_result(types, held))
                {
                    // Its success values, the first on top.
                    type_t success = result_success(types, held);
                    bool several = kind_of(types, success) == type_kind_t::results;
                    for (uint32_t index = several ? result_count(types, success) : 1; index > 0 && kept; index--)
                    {
                        kept = core::push(&pending, several ? result_at(types, success, index - 1) : success);
                    }
                }
                else if (is_enumeration(types, held) || is_structure(types, held))
                {
                    kept = core::push(&records, is_enumeration(types, held) ? symbol_t{enumeration_symbol(types, held)} : _structure_of(checker, held));
                }
            }
            core::destroy(&pending);
            if (!kept)
            {
                _refused(checker);
            }
            bool known = kept;
            for (uint32_t index = 0; index < records.count && !checker->refused; index++)
            {
                symbol_t record = records.data[index];
                bool enumeration = _row(checker, record).kind == symbol_kind_t::enumeration;
                if (!now && enumeration)
                {
                    _depend_on_enumeration(checker, record);
                }
                else if (!now)
                {
                    _depend_on_fields(checker, record);
                }
                else if (enumeration || _row(checker, record).value._value == 0) // a struct's whole default made already
                {
                    known = _record_default_known(checker, record) && known;
                }
            }
            core::destroy(&records);
            return known && !checker->refused;
        }

        // A type node on a walk's own stack, in the file it is written in.
        struct _pending_type_t
        {
            _context_t at;
            uint32_t node;
        };

        // A dependency on what a type's default is made of by its syntax (R34), so it is found before the type is
        // resolved: `_default_made_of`'s list, `[4]tile{}` being `tile`'s default four times and `size or fault`'s
        // `size`'s. A generic type's instance is no name: its defaults are its type's, when the node that names it is
        // gathered again (AQ540).
        static void _depend_on_type_default(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            // Through the aliases and distinct types it names, each once (an alias cycle, E1601's, ends), file by file.
            // An explicit stack, for a result of several values: through aliases its depth is no type's (06 R46).
            core::array_t<_pending_type_t> pending = {.allocator = checker->allocator};
            checker->shape_walks++;
            bool kept = core::push(&pending, _pending_type_t{.at = context, .node = type_node});
            while (kept && pending.count > 0)
            {
                _pending_type_t top = pending.data[--pending.count];
                syntax::node_kind_t kind = _kind(top.at, top.node);
                if (kind == syntax::node_kind_t::fixed_array_type || kind == syntax::node_kind_t::result_type)
                {
                    // Its element, after its length; its success, before its error.
                    uint32_t part = kind == syntax::node_kind_t::fixed_array_type ? 1u : 0u;
                    kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, part)});
                    continue;
                }
                if (kind == syntax::node_kind_t::results)
                {
                    // Several success values, or one in parentheses: the first on top, so each in its order.
                    for (uint32_t index = syntax::child_count(top.at.tree, top.node); index > 0 && kept; index--)
                    {
                        kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, index - 1)});
                    }
                    continue;
                }
                symbol_t named = _named_definition(checker, top.at, top.node);
                symbol_kind_t reached = named._value != 0 ? _row(checker, named).kind : symbol_kind_t::none;
                if (named._value == 0 && kind == syntax::node_kind_t::postfix)
                {
                    checker->instance_met = true;
                    type_t written = checker->gathering_by_type ? _written_type(checker, top.at, top.node, false) : TYPE_ERROR;
                    PYCO_SCRIPT_UNUSED(same(written, TYPE_ERROR) || _default_made_of(checker, written, false));
                }
                if (reached == symbol_kind_t::structure)
                {
                    _depend_on_fields(checker, named);
                }
                else if (reached == symbol_kind_t::enumeration)
                {
                    _depend_on_enumeration(checker, named);
                }
                else if ((reached == symbol_kind_t::alias || reached == symbol_kind_t::distinct_type) && named._value < checker->shape_marks.count && checker->shape_marks.data[named._value] != checker->shape_walks)
                {
                    checker->shape_marks.data[named._value] = checker->shape_walks;
                    const symbol_row_t &row = _row(checker, named);
                    kept = core::push(&pending, _pending_type_t{.at = _context(checker, place_of(row).file), .node = _right_of(checker, row)});
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&pending);
        }

        static void _records_met(_checker_t *checker, core::array_t<type_t> *pending, uint32_t node, core::array_t<symbol_t> *nodes);

        // A dependency on the layout of a type, resolved: each record it holds by value, as its layout's node.
        static void _depend_on_layout(_checker_t *checker, type_t type)
        {
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            if (!core::push(&pending, type))
            {
                _refused(checker);
            }
            _records_met(checker, &pending, _TYPE_NODE, &checker->dependencies);
            core::destroy(&pending);
        }

        // A dependency on the layout a value of a type needs, by its syntax (AQ271): the layout of each record the type
        // holds by value, through optionals, fixed arrays, results, and the aliases and distinct types it names, each
        // definition once a walk, so a length in one naming a constant this one needs is a cycle (E0210) and never a
        // type resolved in error with nothing reported. An array, a map, a span and a function value hold their parts
        // apart, a word each, so the walk stops at them. A generic type's instance by its type, when the node that
        // names it is gathered again (AQ540). An explicit stack, its depth no type's (06 R46). A name of anything but a
        // type adds nothing.
        static void _depend_on_type_layout(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            core::array_t<_pending_type_t> pending = {.allocator = checker->allocator};
            uint32_t symbols = static_cast<uint32_t>(checker->model->symbols.count);
            if (checker->shape_marks.count < symbols && (!core::reserve_grown(&checker->shape_marks, symbols) || !core::resize(&checker->shape_marks, symbols)))
            {
                _refused(checker);
                return;
            }
            uint32_t walk = ++checker->shape_walks;
            bool kept = core::push(&pending, _pending_type_t{.at = context, .node = type_node});
            while (kept && pending.count > 0)
            {
                _pending_type_t top = pending.data[--pending.count];
                syntax::node_kind_t kind = _kind(top.at, top.node);
                if (kind == syntax::node_kind_t::optional_type)
                {
                    kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, 0)});
                    continue;
                }
                if (kind == syntax::node_kind_t::fixed_array_type)
                {
                    kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, 1)});
                    continue;
                }
                if (kind == syntax::node_kind_t::result_type || kind == syntax::node_kind_t::results)
                {
                    for (uint32_t index = 0; index < syntax::child_count(top.at.tree, top.node) && kept; index++)
                    {
                        kept = core::push(&pending, _pending_type_t{.at = top.at, .node = syntax::child(top.at.tree, top.node, index)});
                    }
                    continue;
                }
                if (kind != syntax::node_kind_t::name && kind != syntax::node_kind_t::postfix)
                {
                    continue; // an array's, a map's, a span's or a function's parts are held apart
                }
                symbol_t named = _named_definition(checker, top.at, top.node);
                uint32_t bracket = 0;
                symbol_t generic = named._value == 0 ? _instance_named(checker, top.at, top.node, &bracket) : symbol_t{0};
                if (generic._value != 0)
                {
                    checker->instance_met = true;
                    if (checker->gathering_by_type)
                    {
                        _depend_on_layout(checker, _written_instance(checker, top.at, top.node, generic, bracket, false));
                    }
                    continue;
                }
                if (named._value == 0 || checker->shape_marks.data[named._value] == walk || (_row(checker, named).flags & SYMBOL_ERRONEOUS))
                {
                    continue;
                }
                checker->shape_marks.data[named._value] = walk;
                const symbol_row_t &row = _row(checker, named);
                if (row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type)
                {
                    _push_dependency(checker, {named._value | _TYPE_NODE});
                    kept = core::push(&pending, _pending_type_t{.at = _context(checker, place_of(row).file), .node = _right_of(checker, row)});
                    continue;
                }
                if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration)
                {
                    _push_dependency(checker, {named._value | _TYPE_NODE});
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

        // ---- the generic types' instances a node names (AQ540) -----------------------------------------------------
        //
        // A node is gathered by its names, before any type it writes is resolved, and a generic type's instance is no
        // name: which one it is, and so what a literal or a case of it needs, is known once its arguments are. So a
        // node that names one is gathered again before its check, once every node its names give is visited: its
        // instances made, as its check would make them, and then known by their types, so their defaults and cases are
        // visited on the walk's stack as a plain struct's are. Left to the check, each was a need nested in the check
        // before it, and a chain of some fifteen passed E9925's levels where the same types written out compile.

        // The generic type a postfix gives type arguments to, `stack[int]` or `shapes.outcome[int].done`, and its
        // bracket's place among the postfix's parts; 0 for any other form, and for a generic in error.
        static symbol_t _instance_named(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t *bracket)
        {
            uint32_t count = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, node) : 0;
            symbol_t module = {0};
            uint32_t at = count >= 3 && _is_qualified(checker, context, node, &module) ? 2 : 1;
            if (at >= count || _kind(context, syntax::child(context.tree, node, at)) != syntax::node_kind_t::bracket)
            {
                return {0};
            }
            uint32_t operand = syntax::child(context.tree, node, 0);
            symbol_t named = at == 2                                                      ? _export(checker, context, node, module, false)
                             : _kind(context, operand) == syntax::node_kind_t::name ? _lookup(checker, context, _name(context, operand))
                                                                                          : symbol_t{0};
            named = _meaning(checker, named);
            *bracket = at;
            return named._value != 0 && _row(checker, named).kind == symbol_kind_t::generic_type && !(_row(checker, named).flags & SYMBOL_ERRONEOUS) ? named : symbol_t{0};
        }

        // The type of a definition a written type names, resolved already, its node visited before; TYPE_ERROR for one
        // in error, one still being visited in the gathered node's cycle, and anything but a type.
        static type_t _definition_written(_checker_t *checker, symbol_t named, bool make)
        {
            const symbol_row_t &row = _row(checker, named);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return TYPE_ERROR;
            }
            switch (row.kind)
            {
            case symbol_kind_t::built_in_type:
            case symbol_kind_t::structure:
            case symbol_kind_t::interface_type:
                return row.type;
            case symbol_kind_t::type_parameter:
                return _bound_type(checker, named); // a generic's own code's, its parameter type
            case symbol_kind_t::enumeration:
                return make ? _enumeration_type(checker, named) : row.type;
            case symbol_kind_t::alias:
            case symbol_kind_t::distinct_type:
                return _node_declared(checker, {named._value | _TYPE_NODE}).state == _resolution_state_t::resolved ? row.type : TYPE_ERROR;
            default:
                return TYPE_ERROR;
            }
        }

        // A written instance's type, its generic and bracket `_instance_named`'s: made with `make`, as the check that
        // resolves it makes it, else one made already. TYPE_ERROR where it is not, or where the check has something to
        // report of it: a constraint not met, a count of arguments not its generic's.
        static type_t _written_instance(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t generic, uint32_t bracket, bool make)
        {
            const symbol_row_t row = _row(checker, generic);
            uint32_t list = syntax::child(context.tree, node, bracket);
            core::array_t<type_t> arguments = {.allocator = checker->allocator};
            bool plain = syntax::child_count(context.tree, list) == row.field_count;
            for (uint32_t place = 0; place < row.field_count && plain; place++)
            {
                uint32_t written = syntax::child(context.tree, list, place);
                type_t argument = _written_type(checker, context, written, make);
                plain = !same(argument, TYPE_ERROR) && (!make || _meets_constraints(checker, context, argument, {row.first_field + place}, _range(context, written)));
                if (plain && !core::push(&arguments, argument))
                {
                    _refused(checker);
                    plain = false;
                }
            }
            type_t type = TYPE_ERROR;
            core::view_t<const type_t> given = {.data = arguments.data, .count = arguments.count};
            if (plain && (make || _type_instance_made(checker, generic, given)))
            {
                source::range_t asked = {.start = _range(context, node).start, .end = _range(context, list).end};
                PYCO_SCRIPT_UNUSED(_type_instance(checker, asked, generic, given, &type));
            }
            core::destroy(&arguments);
            return type;
        }

        // The type a written type gives when nothing is left to say of it: a name's, a generic type's instance's, and
        // an array or an optional of one. TYPE_ERROR for any other form, whose own judgement (a length, a map's key, a
        // result's error) is its check's: an instance at one is made there, and what it needs is asked for by need.
        static type_t _written_type(_checker_t *checker, const _context_t &context, uint32_t node, bool make)
        {
            syntax::node_kind_t kind = syntax::type_kind(context.tree, node);
            if (kind == syntax::node_kind_t::array_type)
            {
                return _array_type(checker, _written_type(checker, context, syntax::child(context.tree, node, 0), make));
            }
            if (kind == syntax::node_kind_t::optional_type)
            {
                type_t optional = _optional_type(checker, _written_type(checker, context, syntax::child(context.tree, node, 0), make));
                return !make || _optional_fits(checker, optional) ? optional : TYPE_ERROR;
            }
            uint32_t bracket = 0;
            symbol_t generic = _instance_named(checker, context, node, &bracket);
            if (generic._value != 0)
            {
                return bracket + 1 == syntax::child_count(context.tree, node) ? _written_instance(checker, context, node, generic, bracket, make) : TYPE_ERROR;
            }
            symbol_t named = _meaning(checker, _named_definition(checker, context, node));
            return named._value != 0 ? _definition_written(checker, named, make) : TYPE_ERROR;
        }

        // The struct or enum a type is, through distinct types; 0 for any other type.
        static symbol_t _instance_record(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t held = same(type, TYPE_ERROR) ? type : representation(types, type);
            return is_structure(types, held) ? _structure_of(checker, held) : is_enumeration(types, held) ? symbol_t{enumeration_symbol(types, held)} : symbol_t{0};
        }

        // Makes every instance a node's subtree names. The subtree is an expression or a body, which the parser bounds
        // at NESTING_MAXIMUM_DEPTH levels, so this recursion is bounded too.
        static void _make_instances(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t bracket = 0;
            symbol_t generic = _instance_named(checker, context, node, &bracket);
            if (generic._value != 0)
            {
                PYCO_SCRIPT_UNUSED(_written_instance(checker, context, node, generic, bracket, true));
            }
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node) && !checker->refused; index++)
            {
                _make_instances(checker, context, syntax::child(context.tree, node, index));
            }
        }

        // Makes every instance the lengths a type writes name, its fixed arrays' expressions; one the type itself names
        // is its own check's. The parser bounds a type's nesting as it does an expression's.
        static void _make_lengths_instances(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            bool fixed = _kind(context, node) == syntax::node_kind_t::fixed_array_type;
            if (fixed)
            {
                _make_instances(checker, context, syntax::child(context.tree, node, 0));
            }
            for (uint32_t index = fixed ? 1 : 0; index < syntax::child_count(context.tree, node) && !checker->refused; index++)
            {
                _make_lengths_instances(checker, context, syntax::child(context.tree, node, index));
            }
        }

        // The struct a literal's type names, through an alias or a distinct type by its syntax (R34); 0 for any other.
        // Followed, so a literal through an alias depends on the defaults it leaves out alone, as one naming the struct
        // does (06): its type's default would make it depend on every field's, a cycle where it gives the one whose
        // default runs it.
        static symbol_t _literal_structure(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            symbol_t symbol = _shape_final(checker, _named_definition(checker, context, type_node));
            if (symbol._value == 0 && checker->gathering_by_type)
            {
                symbol = _instance_record(checker, _written_type(checker, context, type_node, false)); // an instance's (AQ540)
            }
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::structure ? symbol : symbol_t{0};
        }

        // The enum a type's name names, through an alias or a distinct type, resolved before the constants are; 0 for
        // any other.
        static symbol_t _named_enumeration(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            symbol_t named = _named_definition(checker, context, type_node);
            if (named._value == 0 || (_row(checker, named).flags & SYMBOL_ERRONEOUS) || !(_row(checker, named).flags & SYMBOL_TYPE))
            {
                return {0};
            }
            // By its shape, so an alias of an enum is followed before any type is resolved (R34).
            symbol_t symbol = _shape_final(checker, named);
            if (symbol._value == 0 && checker->gathering_by_type)
            {
                symbol = _instance_record(checker, _definition_written(checker, named, false)); // an alias of an instance (AQ540)
            }
            return symbol._value != 0 && _row(checker, symbol).kind == symbol_kind_t::enumeration ? symbol : symbol_t{0};
        }

        // The case a postfix names, `priority.high`, `shapes.kind.square` or `state[int].ready`, and the suffix after
        // its selector; 0 for any other postfix.
        static symbol_t _named_case(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t *after)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            symbol_t module = {0};
            uint32_t at = _is_qualified(checker, context, node, &module) ? 2 : 1;
            symbol_t enumeration = {0};
            uint32_t bracket = 0;
            symbol_t generic = _instance_named(checker, context, node, &bracket);
            if (generic._value != 0)
            {
                checker->instance_met = true;
                enumeration = checker->gathering_by_type ? _instance_record(checker, _written_instance(checker, context, node, generic, bracket, false)) : symbol_t{0};
                enumeration = enumeration._value != 0 && _row(checker, enumeration).kind == symbol_kind_t::enumeration ? enumeration : symbol_t{0};
                at = bracket + 1;
            }
            else if (at == 2 && count >= 3)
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

        // A literal of a struct depends on the default of each field it leaves out (06), one of any other type on none.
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

        static void _gather_type(_checker_t *checker, const _context_t &context, uint32_t node);
        static void _gather_arguments(_checker_t *checker, const _context_t &context, uint32_t bracket);

        // A constant's expression makes a value of the type a postfix's operand names, a conversion's (`pair(...)`) or
        // a case's (`wrap.empty`), and of each type argument its brackets give (`checked_convert[T](...)`,
        // `shapes.first[T](...)`), so it depends on each one's layout as on a literal's type (AQ280). A name of
        // anything but a type adds nothing, so an index's constant is passed over. A qualified operand's type is
        // another module's, checked before this one (17: imports are acyclic), so its layout needs no constant of this
        // one. A generic type's argument is no value of its own: what an instance holds by value its type says
        // (`stack[tile]` holds a word, AQ549), its layout the operand's.
        static void _depend_on_named_layouts(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            symbol_t module = {0};
            uint32_t bracket = 0;
            symbol_t generic = _instance_named(checker, context, node, &bracket);
            if (generic._value != 0)
            {
                checker->instance_met = true;
                if (checker->gathering_by_type)
                {
                    _depend_on_layout(checker, _written_instance(checker, context, node, generic, bracket, false));
                }
                return;
            }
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
            uint32_t bracket = 0; // an instance's type arguments, 0 for a postfix that names none
            symbol_t generic = _instance_named(checker, context, node, &bracket);
            bracket = generic._value != 0 ? bracket : 0;
            symbol_t named = kind == syntax::node_kind_t::postfix ? _named_case(checker, context, node, &after) : symbol_t{0};
            if (kind == syntax::node_kind_t::postfix)
            {
                _depend_on_named_layouts(checker, context, node);
            }
            if (named._value != 0)
            {
                // A case by its name depends on its enum, every case of it, as anything that may compare or fold its
                // value does; in a case's own value, on that case alone, so a case may name another of its enum. Its
                // generic's own case stands for each instance's (R21), so one of an instance is its enum's own too.
                symbol_t enumeration = _row(checker, named).target;
                bool own = checker->gathered_enumeration._value != 0 && _generic_of(checker, enumeration)._value == _generic_of(checker, checker->gathered_enumeration)._value;
                _depend(checker, own ? named : enumeration);
                // What follows the case is its payload's values.
                _gather_arguments(checker, context, bracket == 0 ? 0 : syntax::child(context.tree, node, bracket));
                for (uint32_t index = after; index < syntax::child_count(context.tree, node); index++)
                {
                    _gather(checker, context, syntax::child(context.tree, node, index));
                }
                return;
            }
            if (bracket != 0 && checker->gathering_by_type)
            {
                // An enum's instance named with no case of it, a conversion's `state[int](1)` or a type argument: every
                // case, as an enum's own name gives (AQ604).
                symbol_t instance = _instance_record(checker, _written_instance(checker, context, node, generic, bracket, false));
                if (instance._value != 0 && _row(checker, instance).kind == symbol_kind_t::enumeration)
                {
                    _depend(checker, instance);
                }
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
                _gather_type(checker, context, type_node); // what else it names, as any written type's (AQ549)
            }
            uint32_t count = syntax::child_count(context.tree, node);
            for (uint32_t index = kind == syntax::node_kind_t::struct_literal ? 1 : 0; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                bracket != 0 && index == bracket ? _gather_arguments(checker, context, part) : _gather(checker, context, part);
            }
        }

        // A generic type's arguments in its bracket (0 for none), wherever an expression names an instance: what any
        // written type names. Read as an expression's, `state[box[tile]].ready` asked for the layout of `box[tile]`,
        // which no value there has, and a length reached through it was a cycle that is none (AQ575).
        static void _gather_arguments(_checker_t *checker, const _context_t &context, uint32_t bracket)
        {
            for (uint32_t argument = 0; bracket != 0 && argument < syntax::child_count(context.tree, bracket); argument++)
            {
                _gather_type(checker, context, syntax::child(context.tree, bracket, argument));
            }
        }

        // What a written type names (R34), by its syntax: the constants its lengths name, as an expression's, and the
        // type node of each alias and distinct type; of an enum nothing, its cases being values no type needs. What
        // reads a case's value asks for the case: by its enum's name (`_gather`), or where its check meets a value of
        // the enum, by `_cases_needed` and `_held_cases_needed`. Read as an expression's, an alias's type node asked
        // for its enum's cases before the enum had a type (AQ521), and a case whose value reached a field of its own
        // enum's array was a cycle that is none.
        static void _gather_type(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            syntax::node_kind_t kind = _kind(context, node);
            symbol_t module = {0};
            uint32_t first = 0;
            if (kind == syntax::node_kind_t::fixed_array_type)
            {
                _gather(checker, context, syntax::child(context.tree, node, 0));
                first = 1;
            }
            else if (kind == syntax::node_kind_t::postfix)
            {
                first = _is_qualified(checker, context, node, &module) ? 2 : 0;
            }
            if (kind == syntax::node_kind_t::name || first == 2)
            {
                symbol_t symbol = _meaning(checker, first == 2 ? _export(checker, context, node, module, false) : _lookup(checker, context, _name(context, node)));
                symbol_kind_t named = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
                if ((named == symbol_kind_t::alias || named == symbol_kind_t::distinct_type) && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
                {
                    _push_dependency(checker, {symbol._value | _TYPE_NODE});
                }
                else if (named != symbol_kind_t::alias && named != symbol_kind_t::distinct_type && named != symbol_kind_t::enumeration)
                {
                    _depend(checker, symbol);
                }
            }
            for (uint32_t index = first; kind != syntax::node_kind_t::name && index < syntax::child_count(context.tree, node); index++)
            {
                _gather_type(checker, context, syntax::child(context.tree, node, index));
            }
        }

        // ---- a record's nodes: its layout, and its reach (AQ548) ----------------------------------------------------

        // Each record a type holds, as its node of the kind `node`, appended to `nodes`: its layout's (_TYPE_NODE) for
        // what the type holds by value, no record in error (E0603) among them; its reach's (_SIGNATURE_NODE) for what
        // it holds through any of its parts, an array's element or a map's value too. `pending`, the types still to
        // open, is emptied. A type is opened once.
        static void _records_met(_checker_t *checker, core::array_t<type_t> *pending, uint32_t node, core::array_t<symbol_t> *nodes)
        {
            const type_table_t *types = &checker->model->types;
            core::hash_map_t<uint32_t, bool> met = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            bool by_value = node == _TYPE_NODE;
            bool kept = true;
            while (kept && pending->count > 0)
            {
                type_t type = pending->data[--pending->count];
                if (type._value < BUILT_IN_TYPE_COUNT || type._value >= types->rows.count || core::find(&met, type._value) != nullptr)
                {
                    continue;
                }
                kept = core::insert(&met, type._value, true);
                const type_row_t &row = core::at(&types->rows, type._value);
                const uint32_t *operands = types->operands.data + row.first;
                switch (row.kind)
                {
                case type_kind_t::structure:
                case type_kind_t::enumeration:
                    kept = kept && ((by_value && (_row(checker, {operands[0]}).flags & SYMBOL_ERRONEOUS)) || core::push(nodes, symbol_t{operands[0] | node}));
                    break;
                case type_kind_t::interface:
                    kept = kept && (by_value || core::push(nodes, symbol_t{operands[0] | node})); // a slot, its value apart
                    break;
                case type_kind_t::signature:
                    // Each parameter's type and mode, then its result.
                    for (uint32_t operand = 0; operand + 1 < row.count && kept && !by_value; operand += 2)
                    {
                        kept = core::push(pending, type_t{operands[operand]});
                    }
                    kept = kept && (by_value || core::push(pending, type_t{operands[row.count - 1]}));
                    break;
                case type_kind_t::distinct:
                    kept = kept && core::push(pending, type_t{operands[1]});
                    break;
                case type_kind_t::fixed:
                case type_kind_t::vector:
                    kept = kept && core::push(pending, type_t{operands[0]}); // its element or component, then a count
                    break;
                case type_kind_t::handle: // its operand a symbol
                case type_kind_t::parameter:
                    break; // a generic's own code's, of no one layout, which no run reaches
                case type_kind_t::optional:
                case type_kind_t::result:
                case type_kind_t::results:
                    for (uint32_t operand = 0; operand < row.count && kept; operand++)
                    {
                        kept = core::push(pending, type_t{operands[operand]});
                    }
                    break;
                default:
                    // An array, a map, a span: every operand a type, held apart.
                    for (uint32_t operand = 0; operand < row.count && kept && !by_value; operand++)
                    {
                        kept = core::push(pending, type_t{operands[operand]});
                    }
                    break;
                }
            }
            core::destroy(&met);
            if (!kept)
            {
                _refused(checker);
            }
        }

        // A record's node's dependencies: its members' type nodes, an interface's members' signatures, and, gathered
        // again once those are resolved, the same node of each record their types hold.
        static void _gather_record(_checker_t *checker, symbol_t node)
        {
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            symbol_t record = _node_symbol(node);
            const symbol_row_t held = _row(checker, record);
            bool kept = true;
            checker->instance_met = true;
            for (uint32_t index = 0; index < held.field_count && kept; index++)
            {
                symbol_t member = {record._value + 1 + index};
                const symbol_row_t &row = _row(checker, member);
                bool enumeration = held.kind == symbol_kind_t::enumeration;
                uint32_t first = enumeration ? row.first_field : member._value;
                uint32_t count = enumeration ? row.field_count : 1u;
                for (uint32_t field = first; field < first + count && kept; field++)
                {
                    _push_dependency(checker, {field | (held.kind == symbol_kind_t::interface_type ? _SIGNATURE_NODE : _TYPE_NODE)});
                    kept = !checker->gathering_by_type || core::push(&pending, _row(checker, {field}).type);
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            _records_met(checker, &pending, _node_kind(node), &checker->dependencies);
            core::destroy(&pending);
        }

        // What a run of `node`'s code reaches, an edge each found by its check (AQ548): every record of a type its
        // nodes were given, its signature's, its captures' and its literals' among them. Asked until the module's types
        // are resolved, of a body, or a constant a run is owed for.
        static void _run_reach_found(_checker_t *checker, symbol_t node)
        {
            symbol_t symbol = _node_symbol(node);
            const symbol_row_t &row = _row(checker, symbol);
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            core::array_t<uint32_t> nodes = {.allocator = checker->allocator};
            // A function's instance's nodes have their types in its own table, which its check made; one whose check
            // had no body, or never came to it, has none.
            bool instance = _is_body_node(node) && (row.flags & SYMBOL_INSTANCE) != 0;
            uint32_t file = instance ? row.first_field : place_of(row).file;
            uint32_t table = instance ? file - checker->model->files.count : 0;
            bool typed = !instance || (table < checker->instance_boxes.count && checker->instance_boxes.data[table] != nullptr);
            const syntax::tree_t *tree = _context(checker, place_of(row).file).tree;
            bool kept = core::push(&pending, row.type) && (!typed || core::push(&nodes, place_of(row).node));
            _instance_tables_lent(checker);
            while (kept && nodes.count > 0)
            {
                uint32_t at = nodes.data[--nodes.count];
                type_t type = type_of(checker->model, file, at);
                kept = type._value < BUILT_IN_TYPE_COUNT || core::push(&pending, type);
                for (uint32_t child = 0; child < syntax::child_count(tree, at) && kept; child++)
                {
                    kept = core::push(&nodes, syntax::child(tree, at, child));
                }
            }
            _instance_tables_taken_back(checker);
            if (!kept)
            {
                _refused(checker);
            }
            _records_met(checker, &pending, _SIGNATURE_NODE, &checker->found);
            core::destroy(&pending);
            core::destroy(&nodes);
        }

        // The type a type node's definition writes: a field's, an alias's target or a distinct type's base.
        static uint32_t _written_by(_checker_t *checker, const _context_t &context, const symbol_row_t &row)
        {
            return row.kind == symbol_kind_t::field ? _field_type_node(context, place_of(row).node) : _right_of(checker, row);
        }

        // The dependencies a node's syntax gives, appended to the checker's, in the order the walk visits them: by its
        // names, and, gathered again (`gathering_by_type`), by the types of the instances it names (AQ540). A body
        // phase 13 opens at the walk's root has none.
        static void _gather_node(_checker_t *checker, symbol_t constant, bool at_root)
        {
            const symbol_row_t &row = _row(checker, _node_symbol(constant));
            _context_t context = _context(checker, place_of(row).file);
            context.generic = checker->gathering_by_type && _is_value_node(constant) ? _own_generic_of(checker, constant) : symbol_t{0};
            if (_is_body_node(constant))
            {
                // A function's body (006/04 R14, R15): its signature, and what its block names, by its syntax, as a
                // constant's expression's; what its check resolves besides is found by the check, at its visit.
                // An instance's signature is made by its own check, its generic's parameters bound (R14).
                if (!(row.flags & SYMBOL_INSTANCE) && !at_root)
                {
                    _push_dependency(checker, {_node_symbol(constant)._value | _SIGNATURE_NODE});
                }
                // One phase 13 opens at the walk's root gathers nothing (R20), its signature included: every node its
                // names give is resolved by then, and a misplaced function's signature is made by its body's check,
                // as phase 13 made it; so its check comes first, in the queue's order.
                uint32_t count = syntax::child_count(context.tree, place_of(row).node);
                uint32_t block = count > 0 ? syntax::child(context.tree, place_of(row).node, count - 1) : 0;
                if (!at_root && block != 0 && _kind(context, block) == syntax::node_kind_t::block)
                {
                    _gather(checker, context, block);
                }
            }
            else if (_is_record_node(checker, constant))
            {
                _gather_record(checker, constant);
            }
            else if (_is_signature_node(constant))
            {
                // A function's signature (006/04 R1): the constants its parameters' and results' types name, and the
                // aliases and distinct types they name, by their syntax, as a type node's; its name, its head's type
                // parameters and its body name none of them. The error type from its visit, as `_signature` holds it
                // until made, so a check in its cycle that reads it before its own check finds no type that is none
                // (AQ492).
                bool signed_here = (row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method) && !(row.flags & SYMBOL_INSTANCE);
                _row(checker, _node_symbol(constant)).type = signed_here ? TYPE_ERROR : _row(checker, _node_symbol(constant)).type;
                for (uint32_t index = 0; index < syntax::child_count(context.tree, place_of(row).node); index++)
                {
                    uint32_t part = syntax::child(context.tree, place_of(row).node, index);
                    syntax::node_kind_t kind = _kind(context, part);
                    if (kind != syntax::node_kind_t::name && kind != syntax::node_kind_t::type_parameters && kind != syntax::node_kind_t::block && kind != syntax::node_kind_t::annotation)
                    {
                        _gather_type(checker, context, part);
                    }
                }
            }
            else if (_is_type_node(constant))
            {
                // A type node (R34): the constants its lengths name and the aliases and distinct types it names, by
                // its syntax.
                _gather_type(checker, context, _written_by(checker, context, row));
            }
            else if (row.kind == symbol_kind_t::field)
            {
                // Its own type first (R34): its default is checked against it.
                _push_dependency(checker, {constant._value | _TYPE_NODE});
                // Its default's names, or its type's default: a struct's every field. A field of a struct in error
                // (E0603) depends on nothing, so no cycle runs through it (Q-R2): its default is quiet.
                bool quiet = (row.flags & SYMBOL_ERRONEOUS) != 0;
                uint32_t value = quiet ? 0 : _default_node(checker, constant);
                symbol_t own = _own_member_of(checker, constant);
                if (value != 0 && own._value != 0 && own._value != constant._value)
                {
                    _push_dependency(checker, own); // an instance's: its generic's own, copied (R3)
                }
                else if (value != 0)
                {
                    _gather(checker, context, value);
                }
                else if (!quiet && _node_declared(checker, {constant._value | _TYPE_NODE}).state == _resolution_state_t::resolved)
                {
                    PYCO_SCRIPT_UNUSED(_default_made_of(checker, row.type, false)); // its type resolved, by its type (03 R8)
                }
                else if (!quiet)
                {
                    // An instance's names its generic's parameters: by its type, gathered again once that is resolved.
                    checker->instance_met = checker->instance_met || own._value != 0;
                    _depend_on_type_default(checker, context, _field_type_node(context, place_of(row).node));
                }
            }
            else if (row.kind == symbol_kind_t::enumeration)
            {
                // Its cases alone: what names it, or one of them, reads no payload, and its default asks for its first
                // case's (`_depend_on_enumeration`), which a name of a case made a cycle of (AQ544).
                for (uint32_t index = 0; index < row.field_count; index++)
                {
                    if (!core::push(&checker->dependencies, symbol_t{constant._value + 1 + index}))
                    {
                        _refused(checker);
                    }
                }
            }
            else if (row.kind == symbol_kind_t::enum_case)
            {
                uint32_t value = _case_value_node(context, place_of(row).node);
                symbol_t own = _own_member_of(checker, constant);
                checker->gathered_enumeration = row.target;
                if (own._value != 0 && own._value != constant._value)
                {
                    _push_dependency(checker, own); // an instance's: its generic's own, copied (R3)
                }
                else if (value != 0)
                {
                    _gather(checker, context, value);
                }
                checker->gathered_enumeration = {0};
            }
            else if (is_nameless(row.kind))
            {
                _gather(checker, context, place_of(row).node); // its expression is its node (04-2)
            }
            else
            {
                // A typed definition's type too, E0211's form, which its check resolves.
                if (_kind(context, place_of(row).node) == syntax::node_kind_t::typed_definition)
                {
                    _gather(checker, context, syntax::child(context.tree, place_of(row).node, syntax::child_count(context.tree, place_of(row).node) - 2));
                }
                _gather(checker, context, _value_node(context, place_of(row).node));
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
            uint32_t first = checker->dependencies.count;
            bool at_root = checker->opening_at_root;
            checker->opening_at_root = false;
            checker->instance_met = false;
            _gather_node(checker, constant, at_root);
            _declared_t &gathered = _node_declared(checker, constant);
            gathered.first_dependency = first;
            gathered.dependency_count = checker->dependencies.count - first;
            // A function's instance's body is not: its own check binds what its code names (03 R3), so what it needs is
            // asked for there.
            bool own_code = _is_body_node(constant) && !(_row(checker, _node_symbol(constant)).flags & SYMBOL_INSTANCE);
            gathered.names_instance = checker->instance_met && (_is_value_node(constant) || own_code || _is_type_node(constant) || _is_record_node(checker, constant));
            if (!core::push(&checker->components, constant) || !core::push(&checker->frames, {.symbol = constant, .next = 0, .at_root = at_root}))
            {
                _refused(checker);
            }
        }

        // A body checked at the walk's root, its closure open (R20), met by a walk: on the walk's stack again, its
        // edges the ones its check recorded, gathered and checked no more, so the walk follows every edge it found
        // until each body it reaches is closed, once a body.
        static void _revisit(_checker_t *checker, symbol_t node)
        {
            _declared_t &declared = _node_declared(checker, node);
            declared.closure_open = false;
            checker->visits++;
            declared.index = checker->visits;
            declared.lowlink = checker->visits;
            declared.on_stack = true;
            declared.state = _resolution_state_t::visiting;
            if (!core::push(&checker->components, node) || !core::push(&checker->frames, {.symbol = node, .next = 0, .at_root = false}))
            {
                _refused(checker);
            }
        }

        // Whether a type as written is `T or E`, which a fix for E0205 or E0211 can't use: before braces or parentheses
        // `or` is an operator (grammar.md), so no expression writes the type. Its note then stands in the fix's place.
        bool _written_as_type_alone(_checker_t *checker, const _context_t &context, uint32_t type_node)
        {
            if (_kind(context, type_node) != syntax::node_kind_t::result_type)
            {
                return false;
            }
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("`")) || !core::append(note, _text(checker, _range(context, type_node))) ||
                !core::append(note, core::text("` is written only where a type goes: an alias gives it a name an expression can use")))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            return true;
        }

        // E0211's fix (02, as E0205's): `T(value)` for a scalar type and an untyped constant, the value alone when it
        // has the type already, both machine, and `T(value)` by hand otherwise. None that would write a result's type.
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
            if (_written_as_type_alone(checker, context, type_node))
            {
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

        static bool _no_constant_form(_checker_t *checker, type_t type, bool runs, source::range_t range);

        // What a constant, a default and a case's value in a generic take in place of a parameter's value (U5).
        static const char *const _CONSTANT_RULE = "a constant in a generic names none, and a variable (`:=`) holds it";
        static const char *const _DEFAULT_RULE = "a default in a generic names none";
        static const char *const _CASE_RULE = "a case's value in a generic names none";
        static const char *const _LENGTH_RULE = "a length in a generic names none";

        // The note where a generic's own constant expression names one of its type parameters (006/04 U5): its value
        // would differ by instance, so it is no constant there; `rule` says what the place takes instead.
        static void _parameter_named_note(_checker_t *checker, symbol_t parameter, const char *rule)
        {
            if (parameter._value == 0)
            {
                return;
            }
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("it names the type parameter `")) || !core::append(note, core::text_of(checker->interner, _row(checker, parameter).name)) ||
                !core::append(note, core::text("`, so its value would differ by instance: ")) || !core::append(note, core::text(rule)))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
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
            // What waits has no value until it runs, so the constant is no untyped one (02): its default type's
            // (AQ685).
            operand = _settled(checker, context, right, operand);
            // A function value stored in a constant is E1103 before any other code (12, plans/006-abstraction 01 R10).
            if (_escapes(checker, context, right, &operand, "stored in a constant"))
            {
                return ERROR_OPERAND;
            }
            if (!same(operand.type, TYPE_ERROR) && operand.value._value == 0)
            {
                // An interface value, or one held in the value, has no constant form (18, AQ436): E1803, its note
                // naming the place; before any run when every value of the type holds one (AQ531), else by the value
                // the run gives. Any other value that is not constant E0209, unless the expression calls, when its
                // value is its run's.
                bool runs = checker->run_owed && checker->parameter_named._value == 0;
                if (_no_constant_form(checker, operand.type, runs, _range(context, right)))
                {
                    return ERROR_OPERAND;
                }
                // Nor a result (`T or E`, U4): its author unwraps it, by `??` or `must`; E1803 too, before any run.
                if (is_result(&checker->model->types, operand.type))
                {
                    diagnostics::report(checker->diagnostics, code_t::e1803, _range(context, right));
                    core::string_builder_t *note = _scratch(checker);
                    if (!core::append(note, core::text("`")) || !append_type_name(note, &checker->model->types, operand.type) ||
                        !core::append(note, core::text("` is a result, which a constant does not hold: unwrap it with `??` or `must`")))
                    {
                        _refused(checker);
                    }
                    diagnostics::note(checker->diagnostics, core::view(note));
                    return ERROR_OPERAND;
                }
                if (runs)
                {
                    return operand;
                }
                diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, right));
                _parameter_named_note(checker, checker->parameter_named, _CONSTANT_RULE);
                return ERROR_OPERAND;
            }
            if (!same(operand.type, TYPE_ERROR) && checker->parameter_named._value != 0)
            {
                // Folded though it names a type parameter, in a type or a type argument: no constant expression in
                // its generic all the same (U5), so no instance's value differs from its generic's.
                diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, right));
                _parameter_named_note(checker, checker->parameter_named, _CONSTANT_RULE);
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

        bool _field_in_error(const symbol_row_t &field)
        {
            return (field.flags & SYMBOL_ERRONEOUS) && !(field.flags & SYMBOL_DEFAULT_ERRONEOUS);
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

        value_t _payload_case_value(_checker_t *checker, symbol_t member)
        {
            const symbol_row_t row = _row(checker, member);
            if (row.value._value != 0)
            {
                return row.value;
            }
            const symbol_row_t &enumeration = _row(checker, row.target);
            PYCO_SCRIPT_ASSERT(row.kind == symbol_kind_t::enum_case && has_payloads(&checker->model->types, enumeration.type), "a case of an enum with payloads");
            type_t type = enumeration.type;
            value_t tag = _typed_value(checker, TYPE_UINT32, member._value - row.target._value - 1);
            value_t value = tag._value != 0 && row.field_count == 0 ? _structure_value(checker, type, {.data = &tag, .count = 1}) : tag;
            _row(checker, member).value = value;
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
            if (is_handle(types, type))
            {
                return _typed_value(checker, TYPE_UINT64, 0);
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
                const symbol_row_t taken = _row(checker, {enumeration._value + 1});
                if (_row(checker, enumeration).field_count == 0 || (taken.flags & SYMBOL_ERRONEOUS))
                {
                    return {0};
                }
                // Its first case's own value, which nothing may have asked for yet: `none` names no case (AQ528).
                tag = _payload_case_value(checker, {enumeration._value + 1});
                if (tag._value == 0 || taken.field_count == 0)
                {
                    return tag; // the whole value of a case with no payload
                }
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
                // Its field's type by need: an optional's `none` is made of the zero of what it holds, whose record a
                // walk may not have come to (a plain one by its literal's type's layout; an instance's fields alone
                // name none of it).
                type_t held = _field_type_walked(checker, {first + index});
                value_t value = _field_in_error(_row(checker, {first + index})) ? value_t{0} : _zero_value(checker, held);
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

        // Which of a type's values `_lacking_default`'s walk asks about: its default, or every one.
        enum class _values_t : uint8_t
        {
            its_default,
            every,
        };

        static bool _lacking_default(_checker_t *checker, type_t type, core::string_builder_t *path, type_t *found, _values_t values = _values_t::its_default);

        // One step of `_lacking_default`'s walk: the path cut back to `mark`, `first` and `second` written after it,
        // then `inner` walked.
        static bool _lacking_step(_checker_t *checker, uint32_t mark, core::string_view_t first, core::string_view_t second, type_t inner, core::string_builder_t *path,
                                  type_t *found, _values_t values)
        {
            path->bytes.count = mark;
            if (!core::append(path, first) || !core::append(path, second))
            {
                _refused(checker);
                return false;
            }
            return _lacking_default(checker, inner, path, found, values);
        }

        // Whether a value of `type` has no default (plans/006-abstraction 02 R10, AQ428): an interface value, or a type
        // that holds one by value, through a struct's field without a default of its own, a fixed array's element (of
        // a length past 0), an enum's first case's payload, a result's success values and a distinct type's base. An
        // optional, an array and a map keep theirs, `none` and empty. The first such place's path is written to
        // `path`, `.field` for a field, `.case.field` for a payload's and `[_]` for an element, and its interface to
        // `*found`.
        //
        // Or, asked of `every` value (18, AQ531), whether each of them holds an interface value: the same walk, through
        // a struct's every field, an enum's every case and a result's error as well as its success. A type met before
        // in the walk, as two cases may hold one, is taken not to: the answer may be no where it is yes, never yes
        // where it is no, and a value a run makes is then judged itself (`_run_value`).
        static bool _lacking_default(_checker_t *checker, type_t type, core::string_builder_t *path, type_t *found, _values_t values)
        {
            bool every = values == _values_t::every;
            const type_table_t *types = &checker->model->types;
            if (same(type, TYPE_ERROR) || type._value < BUILT_IN_TYPE_COUNT || checker->refused)
            {
                return false;
            }
            // A type parameter has a default under `defaulted` alone (14, plans/006-abstraction 03 R7), and its caller
            // reports E1404 for one that lacks it.
            if (is_interface(types, type) || (is_parameter(types, type) && !every && !_parameter_has(checker, type, CONSTRAINT_DEFAULTED)))
            {
                *found = type;
                return true;
            }
            if (is_parameter(types, type))
            {
                return false;
            }
            if (_type_met(checker, type))
            {
                return false; // opened once a walk
            }
            uint32_t mark = path->bytes.count;
            switch (kind_of(types, type))
            {
            case type_kind_t::distinct:
                return _lacking_step(checker, mark, {}, {}, distinct_base(types, type), path, found, values);
            case type_kind_t::fixed:
                return fixed_length(types, type) > 0 && _lacking_step(checker, mark, core::text("[_]"), {}, fixed_element(types, type), path, found, values);
            case type_kind_t::result:
            {
                type_t success = result_success(types, type);
                bool several = kind_of(types, success) == type_kind_t::results;
                uint32_t count = several ? result_count(types, success) : 1;
                // Every value's: the error asked first, so the place named is the success's.
                if (every && !_lacking_step(checker, mark, {}, {}, result_error(types, type), path, found, values))
                {
                    return false;
                }
                for (uint32_t index = 0; index < count; index++)
                {
                    if (_lacking_step(checker, mark, {}, {}, several ? result_at(types, success, index) : success, path, found, values))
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
                    if ((every || _default_node(checker, field) == 0) && _lacking_step(checker, mark, core::text("."), core::text_of(checker->interner, row.name), row.type, path, found, values))
                    {
                        return true;
                    }
                }
                return false;
            }
            case type_kind_t::enumeration:
            {
                // Its first case, the default's; or each, from the last, so the place named is the first's.
                symbol_t enumeration = {enumeration_symbol(types, type)};
                uint32_t cases = _row(checker, enumeration).field_count;
                bool lacking = cases > 0;
                for (uint32_t one = every || cases == 0 ? cases : 1; one > 0 && lacking; one--)
                {
                    const symbol_row_t &taken = _row(checker, {enumeration._value + one});
                    path->bytes.count = mark;
                    if (!core::append(path, core::text(".")) || !core::append(path, core::text_of(checker->interner, taken.name)))
                    {
                        _refused(checker);
                        return false;
                    }
                    uint32_t named = path->bytes.count;
                    lacking = false;
                    for (uint32_t field = taken.first_field; field < taken.first_field + taken.field_count && !lacking; field++)
                    {
                        const symbol_row_t &payload = _row(checker, {field});
                        lacking = _lacking_step(checker, named, core::text("."), core::text_of(checker->interner, payload.name), payload.type, path, found, values);
                    }
                }
                return lacking;
            }
            default:
                return false;
            }
        }

        // Whether a constant or a default of `type` whose value is not known is refused for the interface value it
        // holds, E1803 reported at `range`: by the type, where every value of it holds one or its expression makes no
        // call, or, with `runs`, left to the value its run gives (18, AQ531).
        static bool _no_constant_form(_checker_t *checker, type_t type, bool runs, source::range_t range)
        {
            if (!runs)
            {
                return _interface_held(checker, type, code_t::e1803, range, core::text("constant form"));
            }
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            type_t found = TYPE_NONE;
            bool held = _type_walk(checker) && _lacking_default(checker, type, &path, &found, _values_t::every);
            if (held)
            {
                _report_interface_held(checker, type, found, core::view(&path), code_t::e1803, range, core::text("constant form"));
            }
            core::destroy(&path);
            return held;
        }

        bool _lacks_default(_checker_t *checker, type_t type)
        {
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            type_t found = TYPE_NONE;
            bool lacking = _type_walk(checker) && _lacking_default(checker, type, &path, &found);
            core::destroy(&path);
            return lacking;
        }

        bool _no_default(_checker_t *checker, type_t type, source::range_t range, core::view_t<const symbol_t> fields)
        {
            const type_table_t *types = &checker->model->types;
            core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
            core::string_builder_t name = {.bytes = {.allocator = checker->allocator}};
            bool reported = false;
            // The type's own place, or each field a literal leaves out that has no default, a note each.
            uint32_t count = fields.count == 0 ? 1 : fields.count;
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                type_t found = TYPE_NONE;
                path.bytes.count = 0;
                bool lacking = false;
                if (fields.count == 0)
                {
                    lacking = _type_walk(checker) && _lacking_default(checker, type, &path, &found);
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
                    lacking = _type_walk(checker) && _lacking_default(checker, row.type, &path, &found);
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
            core::destroy(&path);
            core::destroy(&name);
            return reported;
        }

        // A node of the walk resolved by need, false when still being visited or refused.
        static bool _needed(_checker_t *checker, symbol_t node)
        {
            _resolve_constant(checker, node);
            return !checker->refused && _node_declared(checker, node).state != _resolution_state_t::visiting;
        }

        bool _field_needed(_checker_t *checker, symbol_t field)
        {
            return _needed(checker, field);
        }

        bool _cases_needed(_checker_t *checker, symbol_t enumeration)
        {
            // One need for them all, the enum's own node, which depends on each, so a match costs one however many.
            return checker->cases_resolved || has_payloads(&checker->model->types, _row(checker, enumeration).type) || _needed(checker, enumeration);
        }

        // A part of a value's type, kept to be opened in its turn unless the walk has met it or it holds nothing.
        static bool _part_met(_checker_t *checker, core::array_t<type_t> *met, type_t part)
        {
            return part._value < BUILT_IN_TYPE_COUNT || _type_met(checker, part) || core::push(met, part);
        }

        bool _held_cases_needed(_checker_t *checker, type_t type)
        {
            if (checker->cases_resolved || type._value < BUILT_IN_TYPE_COUNT)
            {
                return true;
            }
            // Its types first, each opened once, and then the enums' needs, since a need may begin such a walk itself.
            const type_table_t *types = &checker->model->types;
            core::array_t<type_t> met = {.allocator = checker->allocator};
            core::array_t<symbol_t> enumerations = {.allocator = checker->allocator};
            bool kept = _type_walk(checker) && _part_met(checker, &met, type);
            for (uint32_t at = 0; at < met.count && kept; at++)
            {
                type_t held = representation(types, met.data[at]);
                if (is_optional(types, held))
                {
                    kept = _part_met(checker, &met, optional_value(types, held));
                }
                else if (is_array(types, held) || is_fixed(types, held))
                {
                    kept = _part_met(checker, &met, is_array(types, held) ? array_element(types, held) : fixed_element(types, held));
                }
                else if (is_map(types, held))
                {
                    kept = _part_met(checker, &met, map_key(types, held)) && _part_met(checker, &met, map_value(types, held));
                }
                else if (is_result(types, held))
                {
                    type_t success = result_success(types, held);
                    kept = _part_met(checker, &met, result_error(types, held));
                    bool several = kind_of(types, success) == type_kind_t::results;
                    uint32_t count = several ? result_count(types, success) : 1;
                    for (uint32_t index = 0; index < count && kept; index++)
                    {
                        kept = _part_met(checker, &met, several ? result_at(types, success, index) : success);
                    }
                }
                else if (is_structure(types, held))
                {
                    symbol_t structure = _structure_of(checker, held);
                    uint32_t count = _row(checker, structure).field_count;
                    for (uint32_t index = 0; index < count && kept; index++)
                    {
                        kept = _part_met(checker, &met, _row(checker, {structure._value + 1 + index}).type);
                    }
                }
                else if (is_enumeration(types, held) && has_payloads(types, held))
                {
                    symbol_t enumeration = {enumeration_symbol(types, held)};
                    uint32_t cases = _row(checker, enumeration).field_count;
                    for (uint32_t index = 0; index < cases && kept; index++)
                    {
                        const symbol_row_t &one = _row(checker, {enumeration._value + 1 + index});
                        for (uint32_t field = one.first_field; field < one.first_field + one.field_count && kept; field++)
                        {
                            kept = _part_met(checker, &met, _row(checker, {field}).type);
                        }
                    }
                }
                else if (is_enumeration(types, held))
                {
                    kept = core::push(&enumerations, symbol_t{enumeration_symbol(types, held)});
                }
            }
            core::destroy(&met);
            if (!kept)
            {
                _refused(checker);
            }
            bool known = true;
            for (uint32_t index = 0; index < enumerations.count && !checker->refused; index++)
            {
                known = _cases_needed(checker, enumerations.data[index]) && known;
            }
            core::destroy(&enumerations);
            return known && !checker->refused;
        }

        bool _default_needed(_checker_t *checker, type_t type)
        {
            return _default_made_of(checker, type, true);
        }

        static value_t _default_value_of(_checker_t *checker, type_t type);

        // Made once a type, as its zero is: a result's or a payload's that holds one twice made it anew at each.
        value_t _default_value(_checker_t *checker, type_t type)
        {
            // A distinct type's is its representation's, a value of the representation's type (005/02 R4).
            type = representation(&checker->model->types, type);
            if (const uint32_t *known = core::find(&checker->default_values, type._value))
            {
                return {*known};
            }
            value_t value = _default_value_of(checker, type);
            if (value._value != 0 && !core::insert(&checker->default_values, type._value, value._value))
            {
                _refused(checker);
            }
            return value;
        }

        static value_t _default_value_of(_checker_t *checker, type_t type)
        {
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
            if (is_handle(&checker->model->types, type))
            {
                return _typed_value(checker, TYPE_UINT64, 0); // the zero handle (20)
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
                const symbol_row_t taken = _row(checker, first);
                // An enum with payloads by its case's position (AQ528); any other's case is resolved.
                value_t own = has_payloads(&checker->model->types, type) ? _payload_case_value(checker, first) : taken.value;
                if (own._value == 0 || taken.field_count == 0)
                {
                    return own;
                }
                core::array_t<value_t> members = {.allocator = checker->allocator};
                bool kept = core::push(&members, own); // a case with a payload: its own value is its tag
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

        // An instance's member `made`, a field whose default its definition writes or a case, takes its own instance's
        // `own`'s value as resolved, its dependency, and its being in error with it. A payload enum's case is no copy:
        // its value is made for the instance's own case (`_payload_case_value`), the generic's being of the generic's
        // type where it has no payload (AQ519). Any other value copied is of a type no parameter is in, a written
        // default naming none (U5).
        static void _copied_value(_checker_t *checker, symbol_t own, symbol_t made)
        {
            const symbol_row_t given = _row(checker, own);
            value_t value = given.value;
            // A case's row has no type: its enum's is its target's.
            if (value._value != 0 && given.kind == symbol_kind_t::enum_case && has_payloads(&checker->model->types, _row(checker, given.target).type))
            {
                value = _payload_case_value(checker, made);
            }
            else
            {
                PYCO_SCRIPT_ASSERT(value._value == 0 || !mentions_parameter(&checker->model->types, _constant(checker, value).type), "a value copied as it is names no parameter's type");
            }
            symbol_row_t &row = _row(checker, made);
            row.value = value;
            row.flags |= given.flags & (SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS);
        }

        // The run state a constant expression's check sets (04 R4, R9): whether it calls, its first call's place, and
        // whether a call may run. Kept around the check, which starts with no call met and a call able to run.
        struct _run_state_t
        {
            bool owed;
            uint32_t file;
            source::range_t range;
            bool capable;
            uint32_t asked;
        };

        static _run_state_t _run_state_kept(_checker_t *checker)
        {
            _run_state_t kept = {.owed = checker->run_owed, .file = checker->run_file, .range = checker->run_range, .capable = checker->run_capable, .asked = checker->runs_asked};
            checker->run_owed = false;
            checker->run_capable = true;
            return kept;
        }

        // The state the check left, the state kept put back.
        static _run_state_t _run_state_given_back(_checker_t *checker, const _run_state_t &kept)
        {
            _run_state_t inner = {.owed = checker->run_owed, .file = checker->run_file, .range = checker->run_range, .capable = checker->run_capable, .asked = checker->runs_asked};
            checker->run_owed = kept.owed;
            checker->run_file = kept.file;
            checker->run_range = kept.range;
            checker->run_capable = kept.capable;
            checker->runs_asked = kept.asked;
            return inner;
        }

        // A value node whose value is its run's, made at its component's end (04 R4, R16).
        static void _run_marked_owed(_checker_t *checker, symbol_t node, const _run_state_t &inner)
        {
            _declared_t &declared = core::at(&checker->declared, node._value);
            declared.run_owed = true;
            declared.run_file = inner.file;
            declared.run_range = inner.range;
        }

        // A default that only writes out what its type begins as, `[4]unit{}`, says nothing of its own: it is the
        // type's one value, kept (`_default_value`), and no other default is told by that (AQ756).
        static void _settle_own_default(_checker_t *checker, symbol_t field)
        {
            symbol_row_t &row = _row(checker, field);
            const uint32_t *begins = core::find(&checker->default_values, representation(&checker->model->types, row.type)._value);
            row.flags &= begins != nullptr && *begins == row.value._value ? ~SYMBOL_OWN_DEFAULT : UINT32_MAX;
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
            if (_node_declared(checker, {field._value | _TYPE_NODE}).state == _resolution_state_t::visiting)
            {
                return; // its own type's length needs it: no type is known to check it against, and the cycle's E0210 is its report
            }
            uint32_t node = _default_node(checker, field);
            _row(checker, field).flags |= node != 0 ? SYMBOL_OWN_DEFAULT : 0u;
            symbol_t own = _own_member_of(checker, field);
            if (node != 0 && own._value != 0 && own._value != field._value)
            {
                _copied_value(checker, own, field);
                _settle_own_default(checker, field);
                return;
            }
            value_t value = {0};
            if (node == 0)
            {
                // What it is made of is resolved: its node depends on it, by its type's syntax, and by its type where
                // that names an instance (AQ540). A part still being visited is in a cycle with it, E0210's, and has
                // no value.
                value = _default_value(checker, row.type);
            }
            else
            {
                _context_t context = _context(checker, place_of(row).file);
                context.requires_constant = true;
                // Its own, as a constant's (006/04 Q10): it owns what its expression makes, and a call in it runs at
                // its component's end.
                // A generic type's own default names its parameters, and one that does is E0209 with U5's note.
                symbol_t owner = checker->owner;
                _run_state_t run = _run_state_kept(checker);
                checker->owner = field;
                context.generic = _own_generic_of(checker, field);
                checker->parameters_watched = context.generic;
                checker->parameter_named = {0};
                _operand_t operand = _expression(checker, context, node, row.type);
                symbol_t parameter = checker->parameter_named;
                checker->parameters_watched = {0};
                checker->parameter_named = {0};
                checker->owner = owner;
                _run_state_t inner = _run_state_given_back(checker, run);
                bool run_owed = inner.owed;
                bool named = parameter._value != 0 && !same(operand.type, TYPE_ERROR);
                _adapted_t adapted = same(operand.type, TYPE_ERROR) || named ? _adapted_t::failed : _adapt(checker, context, node, _range(context, node), &operand, row.type);
                if (named)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
                    _parameter_named_note(checker, parameter, _DEFAULT_RULE);
                }
                else if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, row.type)))
                {
                    diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, row.type, code_t::e0316), _range(context, node));
                }
                else if (adapted == _adapted_t::adapted && operand.value._value == 0 && run_owed && !_no_constant_form(checker, operand.type, true, _range(context, node)))
                {
                    // Its value is its run's, at its component's end; set there (R4, R16).
                    _run_marked_owed(checker, field, inner);
                    return;
                }
                else if (adapted == _adapted_t::adapted && operand.value._value == 0 && run_owed)
                {
                    // E1803 reported: no run.
                }
                else if (adapted == _adapted_t::adapted && operand.value._value == 0)
                {
                    // A default holding an interface value has no constant form (06, 18, AQ436): E1803.
                    if (!_no_constant_form(checker, operand.type, false, _range(context, node)))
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
            _settle_own_default(checker, field);
            // A field whose type has no default (R10, AQ428) has none and is no error: a literal gives it, and `T{}`
            // and a literal leaving it out are E0615. Nor has one whose type mentions a type parameter, in its
            // generic's own code: its default is its instance's type's, if any (plans/006-abstraction 03 R3, R7).
            bool lacking = node == 0 && value._value == 0 && (mentions_parameter(&checker->model->types, row.type) || _lacks_default(checker, row.type));
            _row(checker, field).flags |= value._value == 0 && !lacking ? SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS : 0u;
        }

        // A case's value (07): its position from 0, or the constant integer after its `=`, of its enum's underlying
        // type, an untyped constant taking it. E0703 at the value for one that is not constant, not an integer of that
        // type, or does not fit it, and at the case's name for a position that does not fit. Whether the values differ
        // is checked once every case is resolved (_check_case_values). An enum with payloads has no integer (R9): each
        // case's value is its tag, its position as a uint32, and a value after `=` is E0703 at it.
        static void _check_case(_checker_t *checker, symbol_t member)
        {
            const symbol_row_t row = _row(checker, member);
            // Its enum's type first: a length in an alias's target may need a case before the enums have their types
            // (AQ521: the case was then in error with nothing reported).
            PYCO_SCRIPT_UNUSED(_enumeration_type(checker, row.target));
            const symbol_row_t &enumeration = _row(checker, row.target);
            const type_table_t *types = &checker->model->types;
            if ((row.flags & SYMBOL_ERRONEOUS) || (enumeration.flags & SYMBOL_ERRONEOUS) || !is_enumeration(types, enumeration.type))
            {
                _row(checker, member).flags |= SYMBOL_ERRONEOUS;
                return;
            }
            symbol_t own = _own_member_of(checker, member);
            if (own._value != 0 && own._value != member._value)
            {
                _copied_value(checker, own, member);
                return;
            }
            bool payloads = has_payloads(types, enumeration.type);
            type_t underlying = payloads ? TYPE_UINT32 : enumeration_underlying(types, enumeration.type);
            _context_t context = _context(checker, place_of(row).file);
            uint32_t node = _case_value_node(context, place_of(row).node);
            uint64_t bits = 0;
            bool fits = false;
            if (payloads)
            {
                fits = node == 0; // its value is its position's (`_payload_case_value`)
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
                    diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, place_of(row).name_node));
                }
            }
            else
            {
                context.requires_constant = true;
                // Its own, as a constant's (006/04 Q10): it owns what its expression makes, and a call in it runs at
                // its component's end, its value of the underlying type then (`_run_constant`).
                // A generic enum's own case names its parameters, and one that does is E0703 with U5's note.
                symbol_t owner = checker->owner;
                _run_state_t run = _run_state_kept(checker);
                checker->owner = member;
                context.generic = _own_generic_of(checker, member);
                checker->parameters_watched = context.generic;
                checker->parameter_named = {0};
                _operand_t operand = _expression(checker, context, node, underlying);
                if (operand.value._value == 0 && same(operand.type, TYPE_UNTYPED_INTEGER) && _adapt(checker, context, node, _range(context, node), &operand, underlying) != _adapted_t::adapted)
                {
                    operand = ERROR_OPERAND; // a constant in what its run chooses, reported at it (AQ685)
                }
                symbol_t parameter = checker->parameter_named;
                checker->parameters_watched = {0};
                checker->parameter_named = {0};
                checker->owner = owner;
                _run_state_t inner = _run_state_given_back(checker, run);
                if (parameter._value != 0 && !same(operand.type, TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node));
                    _parameter_named_note(checker, parameter, _CASE_RULE);
                }
                else if (!same(operand.type, TYPE_ERROR))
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
                    else if (operand.value._value == 0 && inner.owed && same(operand.type, underlying))
                    {
                        _run_marked_owed(checker, member, inner);
                        return;
                    }
                    if (!fits)
                    {
                        diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node));
                    }
                }
            }
            value_t value = !fits ? value_t{0} : payloads ? _payload_case_value(checker, member) : _typed_value(checker, underlying, bits);
            symbol_row_t &resolved = _row(checker, member);
            resolved.value = value;
            resolved.flags |= resolved.value._value == 0 ? SYMBOL_ERRONEOUS : 0u;
        }

        _operand_t _length_operand(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _context_t constant = context;
            constant.requires_constant = true;
            // It watches for itself, also inside a constant's, a default's or another length's expression that does:
            // reported here, it is an error there, which is quiet.
            symbol_t watched = checker->parameters_watched;
            symbol_t named = checker->parameter_named;
            uint32_t arms_own = checker->arms_own;
            checker->parameters_watched = checker->binding._value == 0 ? context.generic : symbol_t{0};
            checker->parameter_named = {0};
            checker->arms_own = checker->arm_bindings.count; // an arm around it binds no constant of its own (AQ602)
            _operand_t operand = _settled(checker, constant, node, _expression(checker, constant, node, TYPE_NONE));
            checker->arms_own = arms_own;
            symbol_t parameter = checker->parameter_named;
            checker->parameters_watched = watched;
            checker->parameter_named = named;
            if (parameter._value == 0 || same(operand.type, TYPE_ERROR))
            {
                return operand;
            }
            diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
            _parameter_named_note(checker, parameter, _LENGTH_RULE);
            return ERROR_OPERAND;
        }

        // A fixed array's length that calls (18, 04-2): its expression in its type's context, the one `_fixed_type`
        // gave, as a constant expression whose call runs at its component's end when it is an integer's; the value
        // `_fixed_type` reads, which reports what is no length (E0913).
        static void _check_length(_checker_t *checker, symbol_t length)
        {
            const symbol_row_t row = _row(checker, length);
            symbol_t owner = checker->owner;
            _run_state_t run = _run_state_kept(checker);
            checker->owner = length;
            _operand_t operand = _length_operand(checker, *checker->local_context, place_of(row).node);
            checker->owner = owner;
            _run_state_t inner = _run_state_given_back(checker, run);
            symbol_row_t &resolved = _row(checker, length);
            const type_table_t *types = &checker->model->types;
            bool integer = !same(operand.type, TYPE_ERROR) && !is_distinct(types, operand.type) && !is_enumeration(types, operand.type) && is_integer(types, operand.type);
            if (integer && operand.value._value == 0 && inner.owed)
            {
                _run_marked_owed(checker, length, inner); // its value is its run's
            }
            else if (integer && operand.value._value == 0)
            {
                // No value and no run owed: no constant expression, said here since `_fixed_type` takes a length that
                // calls and has no value for one whose run was reported (AQ605).
                diagnostics::report(checker->diagnostics, code_t::e0209, _range(*checker->local_context, place_of(row).node));
                operand = ERROR_OPERAND;
            }
            resolved.type = operand.type;
            resolved.value = operand.value;
            resolved.flags |= same(operand.type, TYPE_ERROR) ? SYMBOL_ERRONEOUS : 0u;
        }

        // An argument of an annotation's use (19): a constant expression of its parameter's type, as an argument of a
        // call is (E0506), whose call runs at its component's end. One that nothing is asked of, an unregistered
        // annotation's or one past the last parameter, is checked for its own mistakes, and none of its calls is run.
        static void _check_annotation_argument(_checker_t *checker, symbol_t argument)
        {
            const symbol_row_t row = _row(checker, argument);
            const bool asked = !same(row.type, TYPE_NONE);
            _context_t context = _context(checker, place_of(row).file);
            context.requires_constant = true;
            const uint32_t node = place_of(row).node;
            const symbol_t owner = checker->owner;
            _run_state_t run = _run_state_kept(checker);
            checker->owner = argument;
            _operand_t operand = _expression(checker, context, node, row.type);
            checker->owner = owner;
            _run_state_t inner = _run_state_given_back(checker, run);
            const _adapted_t adapted = same(operand.type, TYPE_ERROR) || !asked ? _adapted_t::failed : _adapt(checker, context, node, _range(context, node), &operand, row.type);
            if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, row.type)))
            {
                diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, node));
            }
            else if (adapted == _adapted_t::adapted && operand.value._value != 0)
            {
                _row(checker, argument).value = operand.value;
                return;
            }
            else if (adapted == _adapted_t::adapted && !_no_constant_form(checker, operand.type, inner.owed, _range(context, node)))
            {
                if (inner.owed)
                {
                    _run_marked_owed(checker, argument, inner); // its value is its run's
                    return;
                }
                diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
            }
            _row(checker, argument).flags |= SYMBOL_ERRONEOUS;
        }

        // Checks one node at its visit (006/04 R16), every node its syntax names already resolved, or still being
        // visited in its own cycle, which it reads quietly as not known; every use in it the node's, even when a body's
        // use started its resolution.
        static void _check_constant(_checker_t *checker, symbol_t constant)
        {
            if (_is_record_node(checker, constant))
            {
                return; // its members' own nodes hold every check it has
            }
            if (_is_type_node(constant))
            {
                _resolve_node_type(checker, _node_symbol(constant));
                return;
            }
            if (_is_signature_node(constant))
            {
                // Made once (006/04 R1); in an E0210 cycle its function is put in error at the component's end.
                core::array_t<symbol_t> parameters = {.allocator = checker->allocator};
                core::array_t<type_t> types = {.allocator = checker->allocator};
                core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
                if (_row(checker, _node_symbol(constant)).kind == symbol_kind_t::member)
                {
                    _member_signature(checker, _node_symbol(constant), &types, &modes); // an interface's (R17)
                }
                else
                {
                    _signature(checker, _node_symbol(constant), &parameters, &types, &modes);
                }
                core::destroy(&parameters);
                core::destroy(&types);
                core::destroy(&modes);
                return;
            }
            if (_is_body_node(constant))
            {
                _check_body_node(checker, _node_symbol(constant));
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
            if (_row(checker, constant).kind == symbol_kind_t::length)
            {
                _check_length(checker, constant);
                return;
            }
            if (_row(checker, constant).kind == symbol_kind_t::annotation_argument)
            {
                _check_annotation_argument(checker, constant);
                return;
            }
            const symbol_row_t row = _row(checker, constant);
            // A body's own constant in its body's context (Q10, R15), a module constant in its file's.
            bool local = row.kind == symbol_kind_t::local_constant && checker->local_context != nullptr;
            _context_t context = local ? *checker->local_context : _context(checker, place_of(row).file);
            context.requires_constant = true;
            symbol_t owner = checker->owner;
            _run_state_t run = _run_state_kept(checker);
            checker->owner = constant;
            // A generic's own constant, in its own check, names none of its type parameters (U5): it is computed
            // here once, and each instance reads its value (R21).
            checker->parameters_watched = local && checker->binding._value == 0 ? context.generic : symbol_t{0};
            checker->parameter_named = {0};
            _operand_t operand = _constant_value(checker, context, place_of(row).node);
            checker->parameters_watched = {0};
            _run_state_t inner = _run_state_given_back(checker, run);
            if (inner.owed && !same(operand.type, TYPE_ERROR))
            {
                _run_marked_owed(checker, constant, inner); // its value is its run's
            }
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

        // The expression, or the body's block, whose names a value or a body node's dependencies are; 0 for none, an
        // instance's member's among them, its generic's own copied.
        static uint32_t _gathered_syntax(_checker_t *checker, symbol_t node)
        {
            const symbol_row_t &row = _row(checker, _node_symbol(node));
            _context_t context = _context(checker, place_of(row).file);
            symbol_t own = _is_value_node(node) ? _own_member_of(checker, node) : symbol_t{0};
            if (own._value != 0 && own._value != node._value)
            {
                return 0;
            }
            if (_is_body_node(node))
            {
                uint32_t count = syntax::child_count(context.tree, place_of(row).node);
                return count > 0 ? syntax::child(context.tree, place_of(row).node, count - 1) : 0;
            }
            switch (row.kind)
            {
            case symbol_kind_t::field:
                return _default_node(checker, node);
            case symbol_kind_t::enum_case:
                return _case_value_node(context, place_of(row).node);
            case symbol_kind_t::length:
            case symbol_kind_t::annotation_argument:
                return place_of(row).node;
            case symbol_kind_t::enumeration:
                return 0;
            default:
                return _value_node(context, place_of(row).node);
            }
        }

        // A node that names a generic type's instance gathered again (AQ540), every node its names give visited: the
        // instances made, their edges the node's, and what they need of it by their types, its dependencies in place
        // of the first gathering's, which they hold. Nothing is said here: an instance its check would refuse is left
        // to it, but R12's limits, once a program, are the user's wherever they are met.
        static void _gather_by_type(_checker_t *checker, symbol_t node)
        {
            const symbol_row_t &row = _row(checker, _node_symbol(node));
            _context_t context = _context(checker, place_of(row).file);
            context.generic = _is_value_node(node) ? _own_generic_of(checker, node) : symbol_t{0};
            bool record = _is_record_node(checker, node);
            bool typed = !record && _is_type_node(node);
            uint32_t written = record ? 0 : typed ? _written_by(checker, context, row) : _gathered_syntax(checker, node);
            uint32_t mark = checker->found.count;
            diagnostics::list_t hidden = {.allocator = checker->allocator};
            diagnostics::list_t *diagnostics = checker->diagnostics;
            diagnostics::list_t *reported = checker->reported;
            checker->reported = reported != nullptr ? reported : diagnostics;
            checker->diagnostics = &hidden;
            if (typed)
            {
                _make_lengths_instances(checker, context, written);
            }
            else if (written != 0)
            {
                _make_instances(checker, context, written);
            }
            checker->diagnostics = diagnostics;
            checker->reported = reported;
            if (diagnostics::out_of_memory(&hidden))
            {
                _refused(checker);
            }
            diagnostics::destroy(&hidden);
            uint32_t first = checker->dependencies.count;
            for (uint32_t index = mark; index < checker->found.count && !checker->refused; index++)
            {
                _push_dependency(checker, core::at(&checker->found, index));
            }
            checker->gathering_by_type = true;
            _gather_node(checker, node, false);
            checker->gathering_by_type = false;
            _declared_t &gathered = _node_declared(checker, node);
            gathered.first_dependency = first;
            gathered.dependency_count = checker->dependencies.count - first;
        }

        // The deepest nesting level of a node's definition (R15), the parser's count: the most of its subtree's nodes,
        // which stand from its first leaf to itself, since a node's children are made before it.
        static uint32_t _deepest_level(_checker_t *checker, symbol_t node)
        {
            const symbol_row_t &row = _row(checker, _node_symbol(node));
            const syntax::tree_t *tree = core::at(&checker->program->files, place_of(row).file);
            uint32_t first = place_of(row).node;
            while (syntax::child_count(tree, first) > 0)
            {
                first = syntax::child(tree, first, 0);
            }
            uint32_t deepest = 0;
            for (uint32_t index = first; index <= place_of(row).node; index++)
            {
                uint32_t level = tree->nodes.data[index].level;
                deepest = level > deepest ? level : deepest;
            }
            return deepest;
        }

        // The innermost value node the walk is resolving, the constant being computed, or 0.
        static symbol_t _computing(_checker_t *checker)
        {
            for (uint32_t index = checker->frames.count; index > 0; index--)
            {
                symbol_t node = core::at(&checker->frames, index - 1).symbol;
                if (_is_value_node(node))
                {
                    return node;
                }
            }
            return {0};
        }

        // A walk's need (R15): the check it opens starts at `start` levels, the place that needed it `need`.
        struct _need_t
        {
            uint32_t start;
            _at_t need;
            bool reported;
        };

        // A node's check at its visit (R16). One a need opened starts at the need's levels, and is refused with E9925
        // at the need's place when its deepest node would pass E9907's 256 (R15), its symbol in error quietly after.
        // A node other than a body checked while a body's check waits on a need takes a body state of its own past
        // the waiting one's, so its uses read none of the waiting body's.
        // `gathering` gathers the node again by its instances' types in its check's place (AQ540), in the same state.
        static void _check_node(_checker_t *checker, symbol_t node, _need_t *need, bool gathering)
        {
            // A body's or a value's check is what a need nests (R15); a type node's or a signature's resolution is
            // bounded by its own limits, E9923's chain of instances among them, and starts no level of its own.
            bool counted = _is_value_node(node) || _is_body_node(node);
            if (counted && need->start > 0 && need->start + _deepest_level(checker, node) > syntax::NESTING_MAXIMUM_DEPTH)
            {
                if (!need->reported)
                {
                    need->reported = true;
                    // The user's list, as R12's limits are, whether the need is in an instance's code or not.
                    diagnostics::list_t *list = checker->reported != nullptr ? checker->reported : checker->diagnostics;
                    diagnostics::report(list, code_t::e9925, _range(_context(checker, need->need.file), need->need.node));
                    symbol_t computing = _computing(checker);
                    if (computing._value != 0)
                    {
                        // A length has no name: its expression says which (04-2).
                        const symbol_row_t &constant = _row(checker, computing);
                        bool length = is_nameless(constant.kind);
                        core::string_view_t named = length ? _text(checker, _range(_context(checker, place_of(constant).file), place_of(constant).node)) : core::text_of(checker->interner, constant.name);
                        core::string_builder_t *note = _scratch(checker);
                        if (!core::append(note, core::text(constant.kind == symbol_kind_t::length ? "while computing the length `" : length ? "while computing the argument `" : "while computing `")) || !core::append(note, named) || !core::append(note, core::text("`")))
                        {
                            _refused(checker);
                        }
                        diagnostics::note(list, core::view(note));
                    }
                }
                symbol_row_t &row = _row(checker, _node_symbol(node));
                row.flags |= SYMBOL_ERRONEOUS;
                row.type = _is_value_node(node) || _is_body_node(node) || _is_signature_node(node) ? TYPE_ERROR : row.type;
                return;
            }
            if (_is_value_node(node) || _is_body_node(node))
            {
                _methods_needed(checker); // a check that may call before the methods' phase finds them (R17)
            }
            // A node checked inside an instance's check that is no part of an instance, a constant or another record's
            // member, is checked as outside it: its reports are the user's, and no type parameter is bound in it
            // (R14). A type instance's member's type is resolved in the instance's scope, and a generic's own type,
            // default or case's value, its own code (R21), in none, whoever needs it first (AQ540).
            symbol_t record = _record_of(checker, _node_symbol(node));
            bool own_code = _own_generic_of(checker, _node_symbol(node))._value != 0;
            bool in_instance = record._value != 0 && (_row(checker, record).flags & SYMBOL_INSTANCE) && !own_code;
            // A body's own constant is checked in its waiting body's state, its scope's (Q10, R15), and a length in its
            // type's (04-2).
            symbol_kind_t node_kind = _row(checker, _node_symbol(node)).kind;
            bool local = (node_kind == symbol_kind_t::local_constant || node_kind == symbol_kind_t::length) && checker->local_context != nullptr;
            bool apart = !local && !in_instance && (checker->binding._value != 0 || checker->reported != nullptr);
            _instance_state_t instance = {.bound = {.allocator = checker->allocator}};
            if (apart && !_instance_state_kept(checker, &instance))
            {
                core::destroy(&instance.bound);
                _refused(checker);
                return;
            }
            diagnostics::list_t *diagnostics = checker->diagnostics;
            if (apart)
            {
                checker->diagnostics = checker->reported != nullptr ? checker->reported : checker->diagnostics;
                checker->reported = nullptr;
                checker->binding = {0};
                core::clear(&checker->bound);
                checker->instance_depth = 0;
                checker->instance_origin = {};
                checker->instance_limited = false;
                checker->instance_table = nullptr;
            }
            _instance_scope_t scope = {};
            bool typed = _is_type_node(node) && !_is_record_node(checker, node);
            bool entered = in_instance && typed && _type_instance_entered(checker, record, &scope);
            uint32_t base = checker->check_base;
            _at_t at = checker->at;
            bool checking_type = checker->checking_type;
            bool deferring = checker->deferring_instances;
            checker->deferring_instances = typed && in_instance; // AQ472: an instance's field's type
            checker->check_base = counted ? need->start : checker->check_base;
            checker->at = counted ? _at_t{} : checker->at;
            checker->checking_type = typed;
            // A generic's own constant watches for its parameters' names, and a node checked inside it for none of
            // them (U5, R21): its own check sets its own.
            symbol_t watched = checker->parameters_watched;
            symbol_t named = checker->parameter_named;
            checker->parameters_watched = {0};
            checker->parameter_named = {0};
            checker->checks_open++;
            // A constant or a length written inside an open arm sees its bindings, none of them its own (AQ602); any
            // other node is written elsewhere, and sees none.
            uint32_t arms_from = checker->arms_from;
            uint32_t arms_own = checker->arms_own;
            checker->arms_from = local ? arms_from : checker->arm_bindings.count;
            checker->arms_own = checker->arm_bindings.count;
            uint32_t limits = checker->limits_owed.count;
            uint32_t passed = checker->limits_passed.count;
            if (gathering)
            {
                _gather_by_type(checker, node);
            }
            else if (_is_body_node(node) || checker->body_checks == 0 || local)
            {
                _check_constant(checker, node);
            }
            else
            {
                _body_t *outer = checker->current;
                _body_t *own = _body_at(checker, outer->depth + 1, {0}, nullptr);
                if (own != nullptr)
                {
                    checker->current = own;
                    _check_constant(checker, node);
                    checker->current = outer;
                }
            }
            if (!gathering && _is_value_node(node) && _node_declared(checker, node).run_owed && !_limits_judged(checker, limits, passed, node))
            {
                // Its run makes values of the types it writes, whose layouts it reaches: one past a limit has no run.
                _node_declared(checker, node).run_owed = false;
                _row(checker, node).flags |= SYMBOL_ERRONEOUS;
                _row(checker, node).type = node_kind == symbol_kind_t::enum_case ? _row(checker, node).type : TYPE_ERROR;
            }
            checker->checks_open--;
            checker->arms_from = arms_from;
            checker->arms_own = arms_own;
            checker->parameters_watched = watched;
            checker->parameter_named = named;
            checker->deferring_instances = deferring;
            checker->checking_type = checking_type;
            checker->check_base = base;
            checker->at = at;
            if (entered)
            {
                _leave_type_instance(checker, &scope);
            }
            if (apart)
            {
                checker->diagnostics = diagnostics;
                _instance_state_given_back(checker, &instance);
            }
        }

        // A node's place in program order (V13, 18): files in path order, each in source order, by its name's first
        // token. An instance's function or member keeps its generic's file and name, so it stands at its generic's
        // place (AQ473), and a method stands where it is written, though its symbol is made after every function's.
        static uint64_t _program_place(_checker_t *checker, symbol_t node)
        {
            const symbol_row_t &row = _row(checker, _node_symbol(node));
            uint32_t token = place_of(row).name_node != 0 ? _node(_context(checker, place_of(row).file), place_of(row).name_node).first_token : 0;
            return (uint64_t{place_of(row).file} << 32) | token;
        }

        // Program order: by place, a field's type node before its value node (R34).
        static bool _earlier(const symbol_t &first, const symbol_t &second, void *user_data)
        {
            _checker_t *checker = static_cast<_checker_t *>(user_data);
            uint64_t left = _program_place(checker, first);
            uint64_t right = _program_place(checker, second);
            return left < right || (left == right && !_is_value_node(first) && _is_value_node(second));
        }

        // What a constant's run adds to the compile-time program (R3 (b), R19): its new functions, records, types and
        // conversions, and the sets that say so, counted sent once the runner keeps them.
        struct _growth_t
        {
            core::array_t<symbol_t> functions;
            core::array_t<symbol_t> records;
            core::array_t<type_t> types;
            core::array_t<uint32_t> conversions;
            core::array_t<uint32_t> built_ins;
            core::hash_map_t<uint32_t, bool> met;   // its functions
            core::hash_map_t<uint32_t, bool> seen;  // its types
            core::hash_map_t<uint64_t, bool> items; // its conversions and built-in values, by `_owned_t` and index
        };

        // The functions a constant's run adds (R14, R18, R3 (b)): the body nodes the walk found from its value node,
        // each checked, by their found edges, and the inline functions each holds and the constant's expression holds
        // (the builder's own functions, AQ480), by each holder's chain. The walk stops at a function an earlier run
        // sent, whose closure went with it, so its cost is what is new.
        static bool _run_closure(_checker_t *checker, symbol_t constant, _growth_t *growth)
        {
            core::array_t<symbol_t> pending = {.allocator = checker->allocator};
            bool kept = core::push(&pending, constant);
            while (kept && pending.count > 0)
            {
                symbol_t node = pending.data[--pending.count];
                const _declared_t &declared = _node_declared(checker, node);
                for (uint32_t at = 0; at < declared.dependency_count && kept; at++)
                {
                    symbol_t edge = core::at(&checker->dependencies, declared.first_dependency + at);
                    uint32_t function = _node_symbol(edge)._value;
                    if (!_is_body_node(edge) || core::find(&checker->run_sent, function) != nullptr || core::find(&growth->met, function) != nullptr)
                    {
                        continue;
                    }
                    kept = core::insert(&growth->met, function, true) && core::push(&growth->functions, symbol_t{function}) && core::push(&pending, edge);
                }
            }
            core::destroy(&pending);
            // Each holder's inline functions, the constant's first and then each new function's, those it adds held
            // in turn: an inline function is its own function in the IR, under the function it stands in (006/01 R7).
            for (uint32_t at = 0; at <= growth->functions.count && kept; at++)
            {
                symbol_t holder = at == 0 ? constant : growth->functions.data[at - 1];
                const uint32_t *first = core::find(&checker->inline_first, holder._value);
                for (uint32_t inner = first != nullptr ? *first : 0; inner != 0 && kept; inner = *core::find(&checker->inline_next, inner))
                {
                    kept = core::insert(&growth->met, inner, true) && core::push(&growth->functions, symbol_t{inner});
                }
            }
            return kept;
        }

        // A run's reach (`_closure_reached`): the types met, those whose operands are still to be read, and the nodes
        // of a function's tree still to be read.
        struct _reach_t
        {
            const core::hash_map_t<uint32_t, bool> *sent; // the types earlier runs met
            _growth_t *growth;
            core::array_t<uint32_t> pending;
            core::array_t<uint32_t> nodes;
            bool sound;
            bool kept;
        };

        static void _meet(_reach_t *reach, const type_table_t *types, type_t type)
        {
            reach->sound = reach->sound && !same(type, TYPE_ERROR);
            if (reach->kept && type._value >= BUILT_IN_TYPE_COUNT && type._value < types->rows.count && core::find(reach->sent, type._value) == nullptr && core::find(&reach->growth->seen, type._value) == nullptr)
            {
                reach->kept = core::insert(&reach->growth->seen, type._value, true) && core::push(&reach->pending, type._value) && core::push(&reach->growth->types, type);
            }
        }

        static bool _ascending(const type_t &first, const type_t &second, void *)
        {
            return first._value < second._value;
        }

        // A run's closure (R1, R4, R18, R3 (b)): whether what it adds holds no error, and the structs, enums and
        // interfaces it reaches, each by its definition's symbol in `records`, the types it meets in `types`, and the
        // conversions its new functions make, each what no earlier run sent. Its types are those of every node of its
        // new functions (an instance's read in its table) and of the constant's definition, the optionals their steps
        // take apart, their signatures and captures, closed over fields, cases' payloads, members and every operand; a
        // type an earlier run met was closed over then. It holds an error when a function of it is erroneous, the lexer
        // or the parser reported one in its text (AQ566), a node or a member is typed in error, which every error the
        // check reported and every construct beyond the subset leaves there, or a record it reaches is erroneous or not
        // typed whole (an instance E9923 cut off), or a map it meets has a key E0904 refuses (AQ655): the constant is
        // then in error quietly, the error's own report where it stands, since the builder takes a compiled program's
        // code alone (AQ89). What an earlier run sent held none, or it was not kept. False when refused, or when it
        // holds an error.
        static bool _closure_reached(_checker_t *checker, symbol_t constant, _growth_t *growth)
        {
            const model_t *model = checker->model;
            const type_table_t *types = &model->types;
            core::array_t<symbol_t> *records = &growth->records;
            _reach_t reach = {.sent = &checker->run_types, .growth = growth, .pending = {.allocator = checker->allocator}, .nodes = {.allocator = checker->allocator}, .sound = true, .kept = true};
            for (uint32_t at = 0; at <= growth->functions.count && reach.sound && reach.kept; at++)
            {
                symbol_t function = at < growth->functions.count ? growth->functions.data[at] : constant;
                const symbol_row_t &row = _row(checker, function);
                reach.sound = !(row.flags & SYMBOL_ERRONEOUS) && core::find(&checker->bodies_in_error, function._value) == nullptr;
                _meet(&reach, types, row.type);
                if (row.kind == symbol_kind_t::function && (row.flags & SYMBOL_INLINE))
                {
                    for (uint32_t capture = 0; capture < row.field_count; capture++)
                    {
                        _meet(&reach, types, _row(checker, core::at(&model->captures, row.first_field + capture)).type);
                    }
                }
                if (!has_place(row))
                {
                    continue; // a function of the host's, whose call ends the run (E1801)
                }
                symbol_t outer = function;
                while (_row(checker, outer).flags & SYMBOL_INLINE)
                {
                    outer = _row(checker, outer).target;
                }
                uint32_t file = (_row(checker, outer).flags & SYMBOL_INSTANCE) ? _row(checker, outer).first_field : place_of(row).file;
                const syntax::tree_t *tree = _context(checker, place_of(row).file).tree;
                reach.kept = reach.kept && core::push(&reach.nodes, place_of(row).node);
                while (reach.kept && reach.sound && reach.nodes.count > 0)
                {
                    uint32_t node = reach.nodes.data[--reach.nodes.count];
                    reach.sound = !(core::at(&tree->nodes, node).flags & syntax::NODE_IN_ERROR);
                    _meet(&reach, types, type_of(model, file, node));
                    for (uint32_t child = 0; child < syntax::child_count(tree, node) && reach.kept; child++)
                    {
                        reach.kept = core::push(&reach.nodes, syntax::child(tree, node, child));
                    }
                }
                reach.nodes.count = 0;
                // The conversions and built-in values its code makes that no run sent (R14: a pair's methods are its
                // edges).
                for (uint32_t kind = 0; kind < 2; kind++)
                {
                    const core::hash_map_t<uint32_t, bool> *sent = kind == 0 ? &checker->run_pairs : &checker->run_built_ins;
                    core::array_t<uint32_t> *added = kind == 0 ? &growth->conversions : &growth->built_ins;
                    const uint32_t *chain = core::find(&checker->owned_first, uint64_t{function._value} << 2 | kind);
                    for (uint32_t place = chain != nullptr ? *chain : 0; place != 0 && reach.kept; place = checker->owned_items.data[place])
                    {
                        uint32_t item = checker->owned_items.data[place - 1];
                        uint64_t key = uint64_t{kind} << 32 | item;
                        if (core::find(sent, item) == nullptr && core::find(&growth->items, key) == nullptr)
                        {
                            reach.kept = core::insert(&growth->items, key, true) && core::push(added, item);
                        }
                    }
                }
                // The optionals its `?.` steps take apart (AQ608).
                const uint32_t *stepped = core::find(&checker->owned_first, uint64_t{function._value} << 2 | static_cast<uint32_t>(_owned_t::stepped));
                for (uint32_t place = stepped != nullptr ? *stepped : 0; place != 0 && reach.kept; place = checker->owned_items.data[place])
                {
                    _meet(&reach, types, {checker->owned_items.data[place - 1]});
                }
            }
            while (reach.kept && reach.sound && reach.pending.count > 0)
            {
                type_t type = {reach.pending.data[--reach.pending.count]};
                const type_row_t &row = core::at(&types->rows, type._value);
                const uint32_t *operands = types->operands.data + row.first;
                switch (row.kind)
                {
                case type_kind_t::structure:
                case type_kind_t::enumeration:
                case type_kind_t::interface:
                {
                    // Its definition, then its fields' types, each case's payload's, or each member's signature, every
                    // one typed; a case by its enum, and in error with no value of its own (E0701, E0703).
                    symbol_t definition = {operands[0]};
                    const symbol_row_t &defined = _row(checker, definition);
                    reach.sound = !(defined.flags & SYMBOL_ERRONEOUS);
                    reach.kept = reach.kept && core::push(records, definition);
                    for (uint32_t member = 0; member < defined.field_count && reach.sound && reach.kept; member++)
                    {
                        const symbol_row_t &named = _row(checker, {definition._value + 1 + member});
                        reach.sound = !_field_in_error(named) && (row.kind == type_kind_t::enumeration || !same(named.type, TYPE_NONE));
                        _meet(&reach, types, named.type);
                        for (uint32_t field = 0; row.kind == type_kind_t::enumeration && field < named.field_count && reach.sound; field++)
                        {
                            const symbol_row_t &payload = _row(checker, {named.first_field + field});
                            reach.sound = !_field_in_error(payload) && !same(payload.type, TYPE_NONE);
                            _meet(&reach, types, payload.type);
                        }
                    }
                    if (row.kind == type_kind_t::enumeration)
                    {
                        _meet(&reach, types, {operands[1]});
                    }
                    break;
                }
                case type_kind_t::signature:
                    // Each parameter's type and mode, then its result.
                    for (uint32_t operand = 0; operand + 1 < row.count; operand += 2)
                    {
                        _meet(&reach, types, {operands[operand]});
                    }
                    _meet(&reach, types, {operands[row.count - 1]});
                    break;
                case type_kind_t::distinct:
                    _meet(&reach, types, {operands[1]});
                    break;
                case type_kind_t::fixed:
                case type_kind_t::vector:
                    _meet(&reach, types, {operands[0]}); // its element or component, then a count
                    break;
                case type_kind_t::handle: // its operand a symbol
                case type_kind_t::parameter:
                    break; // a generic's own code, which no run reaches
                case type_kind_t::map:
                    // Its key one that can be a map's: a type whose key E0904 refuses, now or once the keys written
                    // before containment are checked, stands all the same, so that nothing else is reported of it.
                    reach.sound = _is_hashable(checker, {operands[0]});
                    _meet(&reach, types, {operands[0]});
                    _meet(&reach, types, {operands[1]});
                    break;
                default:
                    // An optional, a result, several results, an array, a span: every operand a type.
                    for (uint32_t operand = 0; operand < row.count; operand++)
                    {
                        _meet(&reach, types, {operands[operand]});
                    }
                    break;
                }
            }
            core::destroy(&reach.pending);
            core::destroy(&reach.nodes);
            // Ascending, so each type's operands, interned before it, come first.
            reach.kept = reach.kept && core::stable_sort<type_t>({.data = growth->types.data, .count = growth->types.count}, _ascending, nullptr, checker->allocator);
            if (!reach.kept)
            {
                _refused(checker);
            }
            return reach.kept && reach.sound;
        }

        // What a kept run added, counted sent (R3 (b)): no later run sends it again.
        static void _growth_kept(_checker_t *checker, const _growth_t &growth)
        {
            bool kept = true;
            for (uint32_t at = 0; at < growth.functions.count && kept; at++)
            {
                kept = core::insert(&checker->run_sent, growth.functions.data[at]._value, true);
            }
            for (uint32_t at = 0; at < growth.types.count && kept; at++)
            {
                kept = core::insert(&checker->run_types, growth.types.data[at]._value, true);
            }
            for (uint32_t at = 0; at < growth.conversions.count && kept; at++)
            {
                kept = core::insert(&checker->run_pairs, growth.conversions.data[at], true);
            }
            for (uint32_t at = 0; at < growth.built_ins.count && kept; at++)
            {
                kept = core::insert(&checker->run_built_ins, growth.built_ins.data[at], true);
            }
            if (!kept)
            {
                _refused(checker);
            }
        }

        // One step from a run's value into the part of it that holds an interface value (`_held_step_written`).
        struct _held_step_t
        {
            symbol_t one;
            symbol_t field;
            const char *place;
        };

        // How `_run_value` ended when it gave no value: a fault of ours; an interface value met, its interface and the
        // steps to it, the innermost first (E1803, AQ531); or neither, an allocator's refusal.
        struct _run_way_t
        {
            bool faulted;
            type_t interface;
            core::array_t<_held_step_t> steps;
        };

        // Room for the values a run's tree becomes, one a node and an optional's presence or a case's tag besides,
        // taken at once: the tables that hold them would grow by doubling, and a long list's old and new rooms beside
        // each other are most of what it costs the compile (AQ664). A sixteenth more is taken with them, since the
        // values of what comes after the constant would otherwise double the full tables at once. False, the checker's
        // refusal set, when it was refused.
        static bool _run_values_room(_checker_t *checker, const run_values_t &values)
        {
            model_t *model = checker->model;
            uint64_t count = values.nodes.count;
            for (uint32_t node = 0; node < values.nodes.count; node++)
            {
                run_kind_t kind = values.nodes.data[node].kind;
                count += kind == run_kind_t::optional || kind == run_kind_t::variant ? 1 : 0;
            }
            count += count / 16 + 64;
            if (!core::reserve_long(&model->constants, model->constants.count + count) || !core::reserve_long(&checker->floats, checker->floats.count + count) || !core::reserve_long(&model->members, model->members.count + count) ||
                (values.bytes.count > 0 && !core::reserve_long(&model->string_bytes, uint64_t{model->string_bytes.count} + values.bytes.count)))
            {
                _refused(checker);
                return false;
            }
            return true;
        }

        // The model's value of a run's (R4's way back, R18 (1)): the tree held to the type it expects, its kind, its
        // count and a case's or an optional's presence, a mismatch a fault of ours behind an assert (false,
        // `way->faulted` set). The first interface value it meets, in the value's order, ends it (`way->interface`). A
        // struct, a payload enum's case, an optional, a result, an array, a fixed array, a map and a vector, `quat` or
        // matrix are made as a literal of them is; a distinct type's value is its representation's (005/02 R4). Its
        // recursion is the tree's nesting, which the walk out bounds at E9907's 256 levels (R18 (2)). False when
        // refused too.
        static bool _run_value(_checker_t *checker, type_t type, const run_values_t &values, uint32_t node, value_t *value, _run_way_t *way)
        {
            bool *faulted = &way->faulted;
            const type_table_t *types = &checker->model->types;
            const run_value_t &made = core::at(&values.nodes, node);
            type_t held = lowered(types, type);
            *value = {0};
            if (same(held, TYPE_STRING))
            {
                *faulted = made.kind != run_kind_t::string;
                PYCO_SCRIPT_ASSERT(!*faulted, "a string comes back as a string");
                *value = *faulted ? value_t{0} : _string_value(checker, {.data = reinterpret_cast<const char *>(values.bytes.data + made.first), .length = made.count});
                return value->_value != 0;
            }
            if (!(is_enumeration(types, held) && has_payloads(types, held)) && is_scalar(types, held))
            {
                // A scalar's value is its lowered type's, a distinct type's its representation's and an enum's its
                // underlying integer's, as a fold makes it (AQ479).
                *faulted = made.kind != run_kind_t::scalar;
                PYCO_SCRIPT_ASSERT(!*faulted, "a scalar comes back as a scalar");
                *value = *faulted ? value_t{0} : _typed_value(checker, held, made.bits);
                return value->_value != 0;
            }
            if (is_interface(types, representation(types, held)))
            {
                *faulted = made.kind != run_kind_t::interface;
                PYCO_SCRIPT_ASSERT(!*faulted, "an interface value comes back as its place");
                way->interface = *faulted ? TYPE_NONE : representation(types, held);
                return false;
            }
            held = representation(types, held);
            // Each member's type, and the members' first value before them (a case's tag), by the kind expected.
            core::array_t<value_t> members = {.allocator = checker->allocator};
            run_kind_t expected = run_kind_t::record;
            uint32_t count = 0;
            symbol_t first_field = {0};
            type_t carried = TYPE_NONE; // a result's case's, its success or its error
            if (is_optional(types, held))
            {
                expected = run_kind_t::optional;
                count = made.count;
                *faulted = made.kind != expected || made.count > 1;
            }
            else if (is_structure(types, held))
            {
                symbol_t structure = _structure_of(checker, held);
                count = _row(checker, structure).field_count;
                first_field = {structure._value + 1};
            }
            else if (is_enumeration(types, held))
            {
                expected = run_kind_t::variant;
                symbol_t enumeration = {enumeration_symbol(types, held)};
                *faulted = made.kind != expected || made.bits >= _row(checker, enumeration).field_count;
                const symbol_row_t &taken = _row(checker, {enumeration._value + 1 + static_cast<uint32_t>(*faulted ? 0 : made.bits)});
                count = taken.field_count;
                first_field = {taken.first_field};
            }
            else if (is_result(types, held))
            {
                // Its tag, then `ok`'s success values or the failure's error, an enum's of two cases (005/04 R6).
                // Held in a struct, an array, a map or an optional, where it is data: a constant is no result itself
                // (U4), so none comes back at the root (AQ530).
                expected = run_kind_t::variant;
                *faulted = made.kind != expected || made.bits > RESULT_FAILED;
                carried = made.bits == RESULT_OK ? result_success(types, held) : result_error(types, held);
                count = kind_of(types, carried) == type_kind_t::results ? result_count(types, carried) : 1;
            }
            else if (is_array(types, held) || is_fixed(types, held))
            {
                expected = run_kind_t::array;
                count = is_fixed(types, held) ? fixed_length(types, held) : made.count;
            }
            else if (is_map(types, held))
            {
                expected = run_kind_t::map;
                count = 2 * made.count;
                *faulted = made.kind != expected;
            }
            else if (is_vector(types, held) || is_quaternion(types, held) || is_matrix(types, held))
            {
                count = is_vector(types, held) ? vector_count(types, held) : is_quaternion(types, held) ? 4 : matrix_count(types, held);
            }
            else
            {
                // A function value: refused by its type before any run (R4).
                *faulted = true;
            }
            *faulted = *faulted || made.kind != expected || (expected != run_kind_t::map && made.count != count);
            PYCO_SCRIPT_ASSERT(!*faulted, "a run's value comes back as its type is (04 R18 (1))");
            // A case's tag is its position, made here and not read from the case, whose own value is its tag only where
            // it has a payload (AQ518) and which nothing may have asked for (AQ521).
            bool kept = !*faulted && core::reserve(&members, count + (expected == run_kind_t::variant ? 1u : 0u)) && (expected != run_kind_t::variant || core::push(&members, _typed_value(checker, TYPE_UINT32, made.bits)));
            for (uint32_t index = 0; index < count && kept; index++)
            {
                type_t member = TYPE_NONE;
                if (expected == run_kind_t::optional)
                {
                    member = optional_value(types, held);
                }
                else if (expected == run_kind_t::array)
                {
                    member = is_fixed(types, held) ? fixed_element(types, held) : array_element(types, held);
                }
                else if (expected == run_kind_t::map)
                {
                    member = index % 2 == 0 ? map_key(types, held) : map_value(types, held);
                }
                else if (first_field._value != 0)
                {
                    member = _row(checker, {first_field._value + index}).type;
                }
                else if (is_result(types, held))
                {
                    member = kind_of(types, carried) == type_kind_t::results ? result_at(types, carried, index) : carried;
                }
                else
                {
                    member = is_vector(types, held) ? vector_component(types, held) : is_quaternion(types, held) ? TYPE_FLOAT32 : matrix_column(types, held);
                }
                value_t made_member = {0};
                kept = _run_value(checker, member, values, made.first + index, &made_member, way) && core::push(&members, made_member);
                if (!same(way->interface, TYPE_NONE))
                {
                    bool payload = expected == run_kind_t::variant && first_field._value != 0;
                    const _held_step_t step = {.one = {payload ? enumeration_symbol(types, held) + 1 + static_cast<uint32_t>(made.bits) : 0},
                                               .field = {first_field._value != 0 ? first_field._value + index : 0},
                                               .place = expected == run_kind_t::array ? "[_]" : expected != run_kind_t::map ? "" : index % 2 == 0 ? "{key}" : "[_]"};
                    if (!core::push(&way->steps, step))
                    {
                        _refused(checker);
                    }
                }
            }
            if (kept)
            {
                if (expected == run_kind_t::optional)
                {
                    value_t some = count == 1 ? members.data[0] : value_t{0};
                    const value_t present[] = {some, _typed_value(checker, TYPE_BOOL, 1)};
                    *value = count == 0 ? _none_value(checker, held) : _structure_value(checker, held, {.data = present, .count = 2});
                }
                else if (expected == run_kind_t::array)
                {
                    *value = _array_value(checker, held, {.data = members.data, .count = members.count});
                }
                else if (expected == run_kind_t::map)
                {
                    *value = _map_value(checker, held, {.data = members.data, .count = members.count});
                }
                else
                {
                    *value = _structure_value(checker, held, {.data = members.data, .count = members.count});
                }
            }
            else if (!*faulted && same(way->interface, TYPE_NONE))
            {
                _refused(checker);
            }
            core::destroy(&members);
            return value->_value != 0;
        }

        value_t _value_of_run(_checker_t *checker, type_t type, const run_values_t &values)
        {
            _run_way_t way = {.faulted = false, .interface = TYPE_NONE, .steps = {.allocator = checker->allocator}};
            value_t value = {0};
            bool made = _run_values_room(checker, values) && _run_value(checker, type, values, 0, &value, &way);
            PYCO_SCRIPT_ASSERT(!way.faulted && same(way.interface, TYPE_NONE), "a value of the type it is given with, which no interface is");
            core::destroy(&way.steps);
            return made ? value : value_t{0};
        }

        // Whether every type a run's closure adds can be laid out: the builder takes a program whose every record has a
        // layout, and a length's run is made before containment has judged them (AQ583).
        static bool _closure_lays_out(_checker_t *checker, const _growth_t &growth)
        {
            bool laid = true;
            for (uint32_t index = 0; index < growth.types.count && laid; index++)
            {
                laid = _lays_out(checker, growth.types.data[index]);
            }
            return laid && !checker->refused;
        }

        // What a run of a value node gives (04 R4, Q10): a constant's type and a field's default's, which its node is
        // recorded adapted to; a case's value, of its enum's underlying type.
        static type_t _run_type(_checker_t *checker, symbol_t constant)
        {
            const symbol_row_t &row = _row(checker, constant);
            return row.kind == symbol_kind_t::enum_case ? enumeration_underlying(&checker->model->types, _row(checker, row.target).type) : row.type;
        }

        // An error a run's stack stands under, at `range` (R8, said exactly): E1802 for a trap, and E1801 for a host's
        // function's call and, once they can be met, `emit` and a coroutine (X11), each by this one routine. A label
        // for each frame the runner kept, innermost first, naming its function, and the function with no source a call
        // through a value reached; the trap's own message in a note, the same text a run's trap carries; the count of
        // frames left out in one. What the list doesn't keep, closed or out of memory, it remembers itself (AQ738).
        static void _report_run_stack(_checker_t *checker, code_t code, source::range_t range, core::string_view_t what, const run_report_t &report)
        {
            diagnostics::report(checker->diagnostics, code, range, what);
            bool kept = true;
            for (uint32_t index = 0; index < report.label_count && kept; index++)
            {
                const run_label_t &label = report.labels[index];
                core::string_builder_t *text = _scratch(checker);
                if (label.trapped)
                {
                    kept = core::append(text, core::text(report.host_name.length > 0 ? "called here, in `" : "trapped here, in `"));
                }
                else if (label.through.length > 0)
                {
                    kept = core::append(text, core::text("`")) && core::append(text, label.through) && core::append(text, core::text("` called here, in `"));
                }
                else
                {
                    kept = core::append(text, core::text("called here, in `"));
                }
                kept = kept && core::append(text, label.function) && core::append(text, core::text("`"));
                if (kept)
                {
                    diagnostics::label(checker->diagnostics, label.range, core::view(text));
                }
            }
            if (kept && report.message.length > 0)
            {
                core::string_builder_t *text = _scratch(checker);
                kept = core::append(text, core::text("its message: ")) && core::append(text, report.message);
                if (kept)
                {
                    diagnostics::note(checker->diagnostics, core::view(text));
                }
            }
            if (kept && report.labels_left_out > 0)
            {
                core::string_builder_t *text = _scratch(checker);
                kept = core::append_unsigned(text, report.labels_left_out) && core::append(text, core::text(report.labels_left_out == 1 ? " call between the eighth label and the ninth is left out" : " calls between the eighth label and the ninth are left out"));
                if (kept)
                {
                    diagnostics::note(checker->diagnostics, core::view(text));
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
        }

        // Whether the check has met a construct this version doesn't support, which the program then ends by: it may
        // stand in what a run would build, as an annotation before a function's parameters does (AQ648).
        static bool _beyond_subset(const _checker_t *checker)
        {
            return checker->model->feature != feature_t::none || checker->unbuilt != feature_t::none;
        }

        // A constant's run (R4, R18): its request (its made function's signature, its closure and the compile's memory
        // so far), the instances' tables lent to the model for it, and its end: its value, E1802 for a trap, E9903 for
        // a limit at the constant's expression, once a compile, the compile refused, a fault of ours, or the constant
        // in error quietly (R1).
        static void _run_constant(_checker_t *checker, symbol_t constant)
        {
            symbol_row_t &row = _row(checker, constant);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return;
            }
            const runner_t &runner = checker->options->runner;
            type_t signature = TYPE_ERROR;
            const allocator_t *allocator = checker->allocator;
            uint64_t seed = checker->options->map_seed;
            _growth_t growth = {.functions = {.allocator = allocator}, .records = {.allocator = allocator}, .types = {.allocator = allocator}, .conversions = {.allocator = allocator},
                                .built_ins = {.allocator = allocator}, .met = {.allocator = allocator, .seed = seed}, .seen = {.allocator = allocator, .seed = seed},
                                .items = {.allocator = allocator, .seed = seed}};
            run_values_t values = {.nodes = {.allocator = checker->allocator}, .bytes = {.allocator = checker->allocator}};
            run_report_t report = {};
            // Every driver of the check passes a runner (R18): a check with none is no mode of the language, and a run
            // owed there is a fault of ours, with no diagnostic.
            PYCO_SCRIPT_ASSERT(runner.run != nullptr, "every driver of the check passes a runner (04 R18)");
            run_end_t end = run_end_t::faulted;
            if (runner.run != nullptr)
            {
                _instance_tables_lent(checker);
                if (!intern_signature(&checker->model->types, {}, {}, _run_type(checker, constant), &signature) || !_run_closure(checker, constant, &growth))
                {
                    end = run_end_t::refused;
                }
                else if (checker->fold_limited || _beyond_subset(checker) || !_closure_reached(checker, constant, &growth) || !_closure_lays_out(checker, growth))
                {
                    // Past a limit's E9903, once a compile, nothing is made (18), and nothing once a construct beyond
                    // the subset is met (AQ648): the constant in error quietly, as one whose closure holds an error is.
                    end = checker->refused ? run_end_t::refused : run_end_t::erroneous;
                }
                else
                {
                    end = runner.run(runner.user_data, checker->model,
                                     {.constant = constant,
                                      .signature = signature,
                                      .functions = {.data = growth.functions.data, .count = growth.functions.count},
                                      .records = {.data = growth.records.data, .count = growth.records.count},
                                      .types = {.data = growth.types.data, .count = growth.types.count},
                                      .conversions = {.data = growth.conversions.data, .count = growth.conversions.count},
                                      .built_ins = {.data = growth.built_ins.data, .count = growth.built_ins.count},
                                      .memory = checker->folded_bytes,
                                      .diagnostics = checker->diagnostics},
                                     &values, &report);
                    if (end == run_end_t::ran || end == run_end_t::trapped || end == run_end_t::called_host || end == run_end_t::limited)
                    {
                        _growth_kept(checker, growth); // the runner kept what it added (R3 (b))
                    }
                }
                _instance_tables_taken_back(checker);
            }
            const symbol_row_t &defined = _row(checker, constant);
            _context_t context = _context(checker, place_of(defined).file);
            source::range_t expression = _range(context, run_expression(context.tree, defined));
            _run_way_t way = {.faulted = false, .interface = TYPE_NONE, .steps = {.allocator = checker->allocator}};
            value_t value = {0};
            if (end == run_end_t::ran && !_run_values_room(checker, values))
            {
                end = run_end_t::refused;
            }
            if (end == run_end_t::ran && !_run_value(checker, _run_type(checker, constant), values, 0, &value, &way))
            {
                bool held = !same(way.interface, TYPE_NONE) && !checker->refused;
                end = way.faulted ? run_end_t::faulted : held ? run_end_t::erroneous : run_end_t::refused;
                core::string_builder_t path = {.bytes = {.allocator = checker->allocator}};
                for (uint32_t step = way.steps.count; step > 0 && held; step--)
                {
                    const _held_step_t &taken = core::at(&way.steps, step - 1);
                    held = _held_step_written(checker, taken.one, taken.field, core::text(taken.place), &path);
                }
                if (held)
                {
                    // The value holds an interface value (18, AQ531): what the type alone could not say.
                    _report_interface_held(checker, _run_type(checker, constant), way.interface, core::view(&path), code_t::e1803, expression, core::text("constant form"));
                }
                else if (end == run_end_t::erroneous)
                {
                    end = run_end_t::refused;
                }
                core::destroy(&path);
            }
            core::destroy(&way.steps);
            if (end == run_end_t::ran)
            {
                _row(checker, constant).value = value;
                // Its value held from here on, in the compile's memory (U1), the run's own storage given back.
                PYCO_SCRIPT_ASSERT(report.memory >= checker->folded_bytes, "a run's value adds to the compile's memory");
                checker->folded_bytes = report.memory;
            }
            else
            {
                if (end == run_end_t::trapped)
                {
                    _report_run_stack(checker, code_t::e1802, report.at.end._value != 0 ? report.at : expression, bytecode::trap_name(static_cast<bytecode::trap_t>(report.trap)), report);
                }
                else if (end == run_end_t::called_host)
                {
                    // 18, 02 B8: at the constant, naming the host's function, each call of the stack a label.
                    // A property's setter is the property here, as a script names it, and never its row's `value=`.
                    core::string_builder_t *called = _scratch(checker);
                    core::string_view_t name = report.host_name;
                    name.length -= core::ends_with(name, core::text("=")) ? 1 : 0;
                    if (core::append(called, report.host_scope) && core::append(called, core::text(".")) && core::append(called, name))
                    {
                        _report_run_stack(checker, code_t::e1801, report.at.end._value != 0 ? report.at : expression, core::view(called), report);
                    }
                    else
                    {
                        _refused(checker);
                    }
                }
                else if (end == run_end_t::limited)
                {
                    // Once a compile, by the folds' own rule, at the constant's expression (18, R18).
                    static const char *const LIMITS[] = {"step limit", "depth limit", "memory limit", "nesting limit"};
                    static_assert(PYCO_SCRIPT_COUNT_OF(LIMITS) == static_cast<uint32_t>(run_limit_t::nesting) + 1, "a name for each of 18's limits a run passes");
                    checker->fold_limited = true;
                    core::string_builder_t *what = _scratch(checker);
                    bool written = core::append(what, core::text("a constant's computation passes compile-time evaluation's ")) && core::append(what, core::text(LIMITS[static_cast<uint32_t>(report.limit)]));
                    if (!written)
                    {
                        _refused(checker);
                    }
                    _limit_passed(checker, code_t::e9903, expression, core::text(LIMITS[static_cast<uint32_t>(report.limit)]), core::view(what));
                }
                else if (end == run_end_t::refused)
                {
                    _refused(checker);
                }
                else if (end == run_end_t::faulted)
                {
                    checker->run_faulted = true;
                }
                else
                {
                    // Quiet (`erroneous`): the closure's error is reported where it stands, its construct is the
                    // compile's feature (R1), the run reported a limit beneath it (R18), or E1803 is reported above.
                    PYCO_SCRIPT_ASSERT(end == run_end_t::erroneous, "every end of a run named");
                }
                // A constant's type is its value's, in error with it; a field's and a case's are their definition's,
                // the member in error alone, as a default or a case value reported at its check leaves it.
                symbol_row_t &failed = _row(checker, constant);
                failed.flags |= SYMBOL_ERRONEOUS;
                bool member = failed.kind == symbol_kind_t::field || failed.kind == symbol_kind_t::enum_case;
                failed.flags |= failed.kind == symbol_kind_t::field ? SYMBOL_DEFAULT_ERRONEOUS : 0u;
                failed.type = member ? failed.type : TYPE_ERROR;
            }
            core::destroy(&growth.functions);
            core::destroy(&growth.records);
            core::destroy(&growth.types);
            core::destroy(&growth.conversions);
            core::destroy(&growth.built_ins);
            core::destroy(&growth.met);
            core::destroy(&growth.seen);
            core::destroy(&growth.items);
            core::destroy(&values.nodes);
            core::destroy(&values.bytes);
        }

        // E0210 at the head of `component`, a cycle in program order, with a label at each other member.
        static void _report_cycle(_checker_t *checker, core::view_t<symbol_t> component, symbol_t head_node)
        {
            const symbol_row_t &head = _row(checker, _node_symbol(head_node));
            source::range_t range = _range(_context(checker, place_of(head).file), place_of(head).name_node);
            // A field is written with its struct, `b_type.x` (06), and a case with its enum, `priority.low` (07).
            bool qualified = head.kind == symbol_kind_t::field || head.kind == symbol_kind_t::enum_case;
            core::string_builder_t *named = _scratch(checker);
            bool written = !qualified || (core::append(named, core::text_of(checker->interner, _row(checker, head.target).name)) && core::append(named, core::text(".")) && core::append(named, _text(checker, range)));
            if (!written)
            {
                _refused(checker);
            }
            diagnostics::report(checker->diagnostics, code_t::e0210, range, qualified ? core::view(named) : _text(checker, range));
            for (uint32_t index = 0; index < component.count; index++)
            {
                // One label a definition, at its place: a field's type node and its value node, a function's
                // signature and body, and a generic's body and its instances' each stand at one place.
                symbol_t node = component.data[index];
                const symbol_row_t &other = _row(checker, _node_symbol(node));
                uint64_t place = _program_place(checker, node);
                bool repeated = index > 0 && place == _program_place(checker, component.data[index - 1]);
                bool defined = !_is_record_node(checker, node) && (!_is_value_node(node) || other.kind != symbol_kind_t::enumeration);
                if (defined && !repeated && place != _program_place(checker, head_node))
                {
                    diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("in the cycle"));
                }
            }
        }

        // A finished component: its members off Tarjan's stack, each checked at its visit, and E0210 when it holds a
        // cycle through a value. What it reports, a cycle's or a run's, is the user's, though an instance's check,
        // whose own reports are hidden, may have needed it first (AQ543: a trap hidden so ended the compile faulted).
        // A cycle among an instance's copies alone that stands in its generic too was reported there, its generic's own
        // values resolved before them, and is quiet here; one of its own, through a length that names an instance
        // (`box[T] :: struct { cells [box[int]{}.n]int, n int = 3 }`), has this one report.
        static void _finish_component(_checker_t *checker, symbol_t root)
        {
            diagnostics::list_t *diagnostics = checker->diagnostics;
            diagnostics::list_t *reported = checker->reported;
            checker->diagnostics = reported != nullptr ? reported : diagnostics;
            checker->reported = nullptr;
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
            // A value node among its members, or a record's layout, which only a length's expression asks for of a type
            // node: a cycle through it is E0210 (R34). `s :: struct { cells [(if ?s{} == none then 2 else 3)]int }`
            // names no value, and its length is its own field's.
            bool values = false;
            bool copies = true; // every member an instance's copy of its generic's own
            for (uint32_t index = start; index < checker->components.count; index++)
            {
                _declared_t &declared = _node_declared(checker, core::at(&checker->components, index));
                declared.on_stack = false;
                declared.state = _resolution_state_t::resolved;
                symbol_t node = core::at(&checker->components, index);
                symbol_t own = _own_member_of(checker, _node_symbol(node));
                values = values || _is_value_node(node) || (_is_type_node(node) && _is_record_node(checker, node));
                // A record's node stands for its members', each judged for itself.
                copies = copies && (_is_record_node(checker, node) || (own._value != 0 && own._value != _node_symbol(node)._value));
            }
            // In id order, which is path and source order, so the report and the checks come out the same however the
            // walk reached the component (V13).
            core::view_t<symbol_t> component = {.data = checker->components.data + start, .count = members};
            if (members > 1 && !core::stable_sort(component, _earlier, checker, checker->allocator))
            {
                _refused(checker);
            }
            bool cycle = members > 1 || _node_declared(checker, root).self_dependent;
            // An enum is a member only for its cases: the report is at the first constant, default or case, and the
            // enum itself stays as it is, its other cases' uses its own (005/03 R1). Definitions' type nodes alone are
            // an alias cycle, which `_definition_type` reports as E1601 when its members are checked (R34).
            // A function's signature or body is no constant either (006/04 R14): the report is at the cycle's first
            // value, `LIMIT :: twice()` at `LIMIT` though `twice` stands before it, and the function is labelled.
            uint32_t first = 0;
            while (first < members && (_is_signature_node(component.data[first]) || _is_body_node(component.data[first]) || _is_record_node(checker, component.data[first]) ||
                                       (_is_value_node(component.data[first]) && _row(checker, component.data[first]).kind == symbol_kind_t::enumeration)))
            {
                first++;
            }
            cycle = cycle && first < members && values;
            if (cycle)
            {
                uint64_t place = _program_place(checker, component.data[first]);
                if (!copies || core::find(&checker->cycles_met, place) == nullptr)
                {
                    _report_cycle(checker, component, component.data[first]);
                    if (!core::insert(&checker->cycles_met, place, true))
                    {
                        _refused(checker);
                    }
                }
                // Every member in error, a field's default after the types: one whose default alone is in the cycle
                // keeps its type, which is sound.
                for (uint32_t turn = 0; turn < 2 * members; turn++)
                {
                    symbol_t node = component.data[turn % members];
                    symbol_row_t &member = _row(checker, _node_symbol(node));
                    bool field = _is_value_node(node) && member.kind == symbol_kind_t::field;
                    if (field != (turn >= members) || _is_record_node(checker, node) || (_is_value_node(node) && member.kind == symbol_kind_t::enumeration))
                    {
                        continue;
                    }
                    bool typed = field && !_field_in_error(member) && !same(member.type, TYPE_ERROR) && !same(member.type, TYPE_NONE);
                    member.flags |= typed ? SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS : SYMBOL_ERRONEOUS;
                    member.type = typed || member.kind == symbol_kind_t::enum_case ? member.type : TYPE_ERROR;
                    if (_is_type_node(node))
                    {
                        // Its type resolved, in error: neither its check nor `_definition_type` resolves it again.
                        core::at(&checker->declared, _node_symbol(node)._value).type_state = _resolution_state_t::resolved;
                    }
                }
            }
            for (uint32_t index = 0; index < members && !checker->refused; index++)
            {
                // A constant whose value is its run's, out of any cycle (R4, R16), run at its component's end, in
                // program order; one in a cycle has its E0210 and no run.
                symbol_t node = core::at(&checker->components, start + index); // a run may move the stack `component` views
                if (_is_value_node(node) && core::at(&checker->declared, node._value).run_owed)
                {
                    _run_constant(checker, node);
                }
            }
            checker->components.count = start; // each member was checked at its visit (R16)
            checker->diagnostics = diagnostics;
            checker->reported = reported;
        }

        void _run_owed(_checker_t *checker, uint32_t file, source::range_t range)
        {
            checker->runs_asked++;
            if (!checker->run_owed)
            {
                checker->run_owed = true;
                checker->run_file = file;
                checker->run_range = range;
            }
        }

        void _signed_apart(_checker_t *checker, symbol_t function)
        {
            _declared_t &declared = core::at(&checker->signature_declared, function._value);
            declared.state = _resolution_state_t::resolved;
            declared.checked = true;
        }

        bool _signature_needed(_checker_t *checker, symbol_t function)
        {
            const symbol_row_t &row = _row(checker, function);
            bool signed_kind = row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method || row.kind == symbol_kind_t::member;
            if (checker->refused)
            {
                return false; // it may not be made, and no one is to read it (AQ588)
            }
            // One in error has none to make by need; one made apart (`_signed_apart`) is resolved.
            if (!signed_kind || (row.flags & SYMBOL_ERRONEOUS))
            {
                return true;
            }
            symbol_t node = {function._value | _SIGNATURE_NODE};
            if (_node_declared(checker, node).state == _resolution_state_t::unresolved)
            {
                _resolve_constant(checker, node);
            }
            return _node_declared(checker, node).checked && !checker->refused;
        }

        void _found(_checker_t *checker, symbol_t node)
        {
            if (checker->finding && !core::push(&checker->found, node))
            {
                _refused(checker);
            }
        }

        void _resolve_constant(_checker_t *checker, symbol_t constant)
        {
            // Asked for with a check open, it is a need: its node is an edge of the node being checked, met resolved,
            // still being visited in its cycle, or walked now (R14, R17: a signature, a type node a layout reached).
            if (checker->checks_open > 0)
            {
                _found(checker, constant);
            }
            _declared_t &met = _node_declared(checker, constant);
            bool reopened = met.closure_open && !met.on_stack;
            if (met.state != _resolution_state_t::unresolved && !reopened)
            {
                return;
            }
            uint32_t base = checker->frames.count;
            uint32_t components = checker->components.count;
            // Entered with a check open, this walk is a need's (R15): its checks start past where that check stands.
            _need_t need = {.start = checker->checks_open > 0 ? checker->check_base + checker->at.level + _NEED_FRAMES : 0, .need = checker->at, .reported = false};
            if (reopened)
            {
                _revisit(checker, constant);
            }
            else
            {
                _visit(checker, constant);
            }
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
                    bool unwalked = other.state == _resolution_state_t::unresolved || (other.closure_open && !other.on_stack);
                    if (unwalked && frame.at_root)
                    {
                        // A root body leaves what no need walked to phase 13's order, its closure open (R20).
                        declared.closure_open = true;
                    }
                    else if (other.state == _resolution_state_t::unresolved)
                    {
                        _visit(checker, dependency);
                    }
                    else if (unwalked)
                    {
                        _revisit(checker, dependency);
                    }
                    else if (other.on_stack)
                    {
                        // Its lowlink, not its index: a node a nested walk left open, its frame gone, still reaches
                        // what its lowlink names (R15).
                        declared.lowlink = other.lowlink < declared.lowlink ? other.lowlink : declared.lowlink;
                        declared.self_dependent = declared.self_dependent || dependency._value == current._value;
                    }
                    continue;
                }
                if (!declared.checked)
                {
                    // Its syntax's edges visited (006/04 R16): one that names an instance gathered again (AQ540), and
                    // what that adds visited first; its check, then the edges the check resolved, in their place (a
                    // nested walk's own may have been pushed meanwhile).
                    bool gathering = declared.names_instance;
                    declared.names_instance = false;
                    declared.checked = !gathering;
                    uint32_t mark = checker->found.count;
                    bool finding = checker->finding;
                    checker->finding = true;
                    _check_node(checker, current, &need, gathering);
                    if (!gathering && !checker->refused && !checker->types_resolved && (_is_body_node(current) || (_is_value_node(current) && _node_declared(checker, current).run_owed)))
                    {
                        _run_reach_found(checker, current);
                    }
                    checker->finding = finding;
                    if (gathering)
                    {
                        checker->found.count = mark;
                        core::at(&checker->frames, checker->frames.count - 1).next = 0;
                        continue;
                    }
                    uint32_t first_found = checker->dependencies.count;
                    for (uint32_t index = mark; index < checker->found.count && !checker->refused; index++)
                    {
                        _push_dependency(checker, core::at(&checker->found, index));
                    }
                    checker->found.count = mark;
                    _declared_t &checked = _node_declared(checker, current);
                    checked.first_dependency = first_found;
                    checked.dependency_count = checker->dependencies.count - first_found;
                    core::at(&checker->frames, checker->frames.count - 1).next = 0;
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
                _context_t context = _context(checker, place_of(row).file);
                uint32_t node = _case_value_node(context, place_of(row).node);
                diagnostics::report(checker->diagnostics, code_t::e0703, _range(context, node != 0 ? node : place_of(row).name_node));
                const symbol_row_t &other = _row(checker, {*earlier});
                diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("this case has the value first"));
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
                _context_t context = _context(checker, place_of(row).file);
                uint64_t bits = 0;
                PYCO_SCRIPT_UNUSED(_take_float(checker, row.value, TYPE_FLOAT32, _range(context, _value_node(context, place_of(row).node)), false, &bits)); // an error is reported where it stands
            }
        }
    } // namespace semantic
} // namespace pyco_script
