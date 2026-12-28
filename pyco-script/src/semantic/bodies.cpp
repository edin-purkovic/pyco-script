// semantic/bodies.cpp - function bodies (plans/003 05 R1, R2): each walked once, in program order, its blocks scopes
// of their own and its statements checked by 02's, 04's and 05's rules, every expression in them by the expression
// checker (expressions.cpp, semantic_calls.cpp). A body's scope is one map from name to symbol, since the shadowing
// ban lets at most one symbol of a name be visible (D12), with the names each open block declared, which its end
// removes.
//
// Flow is decided in the same walk (R4): each statement's check answers whether the code after it can run, by 04's and
// 05's structural rules alone, so what can never run (W0401) and a function that can reach its end (E0501) come from
// one answer, and no constant's value changes either.
//
// Statements recurse with the blocks they hold, within the parser's nesting bound, so each handler keeps little in its
// frame across the recursion and what follows it is a function of its own (K3).

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- scopes -------------------------------------------------------------------------------------------------

        static void _open_block(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _body_t *body = context.body;
            if (!core::push(&body->blocks, {.node = node, .first_name = body->declared.count, .statement = 0}))
            {
                _refused(checker);
            }
        }

        static void _close_block(_checker_t *checker, const _context_t &context)
        {
            _body_t *body = context.body;
            if (body->blocks.count == 0)
            {
                return; // its opening was refused
            }
            uint32_t first = core::at(&body->blocks, body->blocks.count - 1).first_name;
            for (uint32_t index = first; index < body->declared.count; index++)
            {
                core::remove(&body->names, _row(checker, core::at(&body->declared, index)).name);
            }
            body->declared.count = first;
            body->blocks.count--;
        }

        // The statement of the innermost open block being checked, for E0203's search.
        static void _at_statement(const _context_t &context, uint32_t index)
        {
            core::at(&context.body->blocks, context.body->blocks.count - 1).statement = index;
        }

        // The shadowing ban (D12, 02) at a body's declaration: E0201 against anything visible where it stands, a local
        // of an enclosing block, a parameter, an import, a module-level definition or a universe name, labelled at it.
        // For a local, `define` (a `:=`, or 0) gets the manual fix that assigns it instead. True when the name is free.
        static bool _free_in_body(_checker_t *checker, const _context_t &context, uint32_t name_node, uint32_t define)
        {
            symbol_t visible = _lookup(checker, context, _name(context, name_node));
            if (visible._value == 0)
            {
                return true;
            }
            source::range_t range = _range(context, name_node);
            diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
            if (visible._value < checker->model->first_declared)
            {
                diagnostics::note(checker->diagnostics, core::text("it is a built-in name of the universe scope, which no declaration may reuse"));
                return false;
            }
            const symbol_row_t &other = _row(checker, visible);
            diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("declared here first"));
            if (define != 0 && other.kind == symbol_kind_t::local)
            {
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("assign the local instead"));
                diagnostics::edit(checker->diagnostics, _token_range(context, define), core::text("="));
            }
            return false;
        }

        // A name declared in a body: its case (E0206 for a constant, E0207 otherwise, E0208) and the ban, then bound in
        // the innermost open block. A name the ban refuses still declares, unbound, so its uses keep what was visible.
        // The type of `this` in the method whose body is being checked, or 0 outside one.
        static symbol_t _receiver_type(_checker_t *checker, const _context_t &context)
        {
            symbol_t method = context.body ? context.body->function : symbol_t{0};
            if (method._value == 0 || _row(checker, method).kind != symbol_kind_t::method)
            {
                return {0};
            }
            return _row(checker, method).target;
        }

        // E0614 (06 "Methods"): a `:=` local of a name that is a member of `this`'s type, at its name. Its machine fix
        // writes `this.name =` for a declaration of one name. Without it the rest of the method would read the local
        // where the field was meant (L7).
        static void _member_local(_checker_t *checker, const _context_t &context, uint32_t name_node, const symbol_row_t &row)
        {
            symbol_t type = row.kind == symbol_kind_t::local || row.kind == symbol_kind_t::binding ? _receiver_type(checker, context) : symbol_t{0};
            if (type._value == 0 || _member(checker, type, row.name)._value == 0)
            {
                return;
            }
            source::range_t range = _range(context, name_node);
            diagnostics::report(checker->diagnostics, code_t::e0614, range, _text(checker, range));
            uint32_t names = _kind(context, place_of(row).node) == syntax::node_kind_t::declaration ? syntax::child(context.tree, place_of(row).node, 0) : 0;
            if (names != 0 && syntax::child_count(context.tree, names) == 1)
            {
                source::range_t declare = _token_range(context, _node(context, names).last_token + 1);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write the member"));
                diagnostics::edit(checker->diagnostics, {.start = range.start, .end = range.start}, core::text("this."));
                diagnostics::edit(checker->diagnostics, declare, core::text("="));
            }
        }

        // A symbol made already given its name in the body: its name checked, recorded at its node, and taken in the
        // body's scope.
        static symbol_t _named_in_body(_checker_t *checker, const _context_t &context, uint32_t name_node, symbol_t symbol, uint32_t define)
        {
            const symbol_row_t &row = _row(checker, symbol);
            _check_name(checker, context, name_node, row.kind == symbol_kind_t::local_constant && !(row.flags & SYMBOL_TYPE));
            _member_local(checker, context, name_node, row);
            _record_symbol(context, name_node, symbol);
            // Refused against a name outside the body, the local still takes the name in it, so its uses read the
            // local; against an enclosing local or a parameter, that one keeps the name (V3).
            bool free = _free_in_body(checker, context, name_node, define);
            core::name_t name = _row(checker, symbol).name;
            if ((free || !core::find(&context.body->names, name)) && (!core::insert(&context.body->names, name, symbol) || !core::push(&context.body->declared, symbol)))
            {
                _refused(checker);
            }
            return symbol;
        }

        static symbol_t _declare(_checker_t *checker, const _context_t &context, uint32_t name_node, const symbol_row_t &row, uint32_t define)
        {
            symbol_t symbol = _add_symbol(checker, row);
            return symbol._value == 0 ? symbol : _named_in_body(checker, context, name_node, symbol, define);
        }

        static symbol_row_t _local_row(const _context_t &context, symbol_kind_t kind, uint32_t node, uint32_t name_node, _operand_t operand)
        {
            return {.kind = kind, .name = _name(context, name_node), .module = context.module, ._place = {.file = context.file, .node = node, .name_node = name_node}, .type = operand.type, .value = operand.value, .flags = same(operand.type, TYPE_ERROR) ? SYMBOL_ERRONEOUS : 0u};
        }

        static uint64_t _in_block(uint32_t block, core::name_t name)
        {
            return (static_cast<uint64_t>(block) << 32) | name._value;
        }

        // A name `statement`, the block's child `index`, declares directly in it, kept unless an earlier one does.
        static void _index_name(_checker_t *checker, const _context_t &context, uint32_t block, uint32_t index, uint32_t name_node)
        {
            uint64_t key = _in_block(block, _name(context, name_node));
            if (_kind(context, name_node) == syntax::node_kind_t::name && !core::find(&context.body->declarations, key) && !core::insert(&context.body->declarations, key, {.statement = index, .name_node = name_node}))
            {
                _refused(checker);
            }
        }

        // The names a block's statements declare directly in it, read once (003-05-2's AL2 sweep): a declaration's
        // bindings, a typed declaration's name, and a local constant's.
        static void _index_block(_checker_t *checker, const _context_t &context, uint32_t block)
        {
            uint32_t count = syntax::child_count(context.tree, block);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t statement = syntax::child(context.tree, block, index);
                switch (_kind(context, statement))
                {
                case syntax::node_kind_t::declaration:
                {
                    uint32_t bindings = syntax::child(context.tree, statement, 0);
                    for (uint32_t binding = 0; binding < syntax::child_count(context.tree, bindings); binding++)
                    {
                        _index_name(checker, context, block, index, syntax::child(context.tree, bindings, binding));
                    }
                    break;
                }
                case syntax::node_kind_t::typed_declaration:
                case syntax::node_kind_t::definition:
                case syntax::node_kind_t::typed_definition:
                    _index_name(checker, context, block, index, syntax::child(context.tree, statement, 0));
                    break;
                default:
                    break;
                }
            }
            if (!core::insert(&context.body->indexed, block, true))
            {
                _refused(checker);
            }
        }

        // E0203's search (05 R1): a declaration of `name` directly in an open block, from the statement being checked
        // on, that one included for its own initializer, the innermost block first; 0 when there is none. A lookup
        // fails only when no open block declares the name before its statement being checked, since such a
        // declaration would be visible, so a block's first declaration of the name is the one, when it stands at or
        // after that statement. The open blocks are as many as the nesting, at most 256.
        static uint32_t _declared_further_down(_checker_t *checker, const _context_t &context, core::name_t name)
        {
            const _body_t *body = context.body;
            for (uint32_t open = body->blocks.count; open > 0 && !checker->refused; open--)
            {
                const _block_t &block = core::at(&body->blocks, open - 1);
                if (!core::find(&body->indexed, block.node))
                {
                    _index_block(checker, context, block.node);
                }
                const _declaration_t *found = core::find(&body->declarations, _in_block(block.node, name));
                if (found && found->statement >= block.statement)
                {
                    return found->name_node;
                }
            }
            return 0;
        }

        void _body_undefined(_checker_t *checker, const _context_t &context, uint32_t name_node, uint32_t assignment)
        {
            core::name_t name = _name(context, name_node);
            _body_t *body = context.body;
            if (core::find(&body->undefined, name))
            {
                return;
            }
            if (!core::insert(&body->undefined, name, true))
            {
                _refused(checker);
            }
            source::range_t range = _range(context, name_node);
            uint32_t later = _declared_further_down(checker, context, name);
            if (later != 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0203, range, _text(checker, range));
                diagnostics::label(checker->diagnostics, _range(context, later), core::text("declared here"));
                return;
            }
            diagnostics::report(checker->diagnostics, code_t::e0202, range, _text(checker, range));
            _sibling_note(checker, context, name);
            symbol_t type = _receiver_type(checker, context);
            if (type._value != 0 && _member(checker, type, name)._value != 0)
            {
                // A bare name is never a member (06, D11).
                // So no `:=` is offered, which would be E0614, nor a name with an invalid byte in it, which no source
                // holds as it is spelled.
                if (!diagnostics::writable(checker->diagnostics, core::text_of(checker->interner, name)))
                {
                    return;
                }
                core::string_builder_t *note = _scratch(checker);
                if (!core::append(note, core::text("did you mean `this.")) || !core::append(note, core::text_of(checker->interner, name)) || !core::append(note, core::text("`?")))
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return;
            }
            if (assignment != 0)
            {
                // `=` where `:=` was meant (02, D12).
                diagnostics::note(checker->diagnostics, core::text("`:=` declares a new local"));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("declare it"));
                diagnostics::edit(checker->diagnostics, _token_range(context, assignment), core::text(":="));
            }
        }

        // ---- values -------------------------------------------------------------------------------------------------

        // An untyped constant where nothing gives it a type takes its default, `int` or `float` (03).
        _operand_t _defaulted(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand)
        {
            if (!mentions_untyped(&checker->model->types, operand.type))
            {
                return operand;
            }
            return _adapt(checker, context, node, _range(context, node), &operand, _default_type(checker, operand.type)) == _adapted_t::adapted ? operand : ERROR_OPERAND;
        }

        // A value given to something of `type`, an assigned or returned one: an untyped constant takes the type (03),
        // and anything else of another type is E0316.
        static void _given(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand, type_t type)
        {
            if (same(operand.type, TYPE_ERROR) || same(type, TYPE_ERROR) || same(type, TYPE_NONE))
            {
                PYCO_SCRIPT_UNUSED(_settled(checker, context, node, operand)); // discarded, `_ = 1 << n`, or beside an error
                return;
            }
            _adapted_t adapted = _adapt(checker, context, node, _range(context, node), &operand, type);
            if (adapted == _adapted_t::mismatch || (adapted == _adapted_t::adapted && !same(operand.type, type)))
            {
                diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, type, code_t::e0316), _range(context, node));
            }
        }

        // One value for several names or targets (02, 05 "Multiple results"): a call of as many results gives each its
        // type in `types`; one of another count is E0515 at `names`, none E0514, and any other value E0420.
        static void _destructure(_checker_t *checker, const _context_t &context, uint32_t names, uint32_t value, core::array_t<type_t> *types)
        {
            _operand_t operand = _results_or_value(checker, context, value, TYPE_NONE);
            if (same(operand.type, TYPE_ERROR))
            {
                return;
            }
            if (!_is_results(checker, operand.type))
            {
                diagnostics::report(checker->diagnostics, code_t::e0420, _range(context, value));
                return;
            }
            uint32_t count = result_count(&checker->model->types, operand.type);
            if (count == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, value));
                return;
            }
            if (count != types->count)
            {
                diagnostics::report(checker->diagnostics, code_t::e0515, _range(context, names));
                return;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                core::at(types, index) = result_at(&checker->model->types, operand.type, index);
            }
        }

        // ---- declarations -------------------------------------------------------------------------------------------

        // Whether `_` drops the value at `index` of `count` (04 "Discarding a result"): it is kept nowhere, so a span
        // or a function's name escapes by none (11, 12, AQ720).
        static bool _dropped(const _context_t &context, uint32_t targets, uint32_t index, uint32_t count)
        {
            return count == syntax::child_count(context.tree, targets) && _kind(context, syntax::child(context.tree, targets, index)) == syntax::node_kind_t::blank;
        }

        // `a, b := x, y` (02 "Local declarations"): every value first, left to right, an untyped one at its default
        // type, then each name a local of its value's type. `_` drops its value, and a declaration of `_` alone is
        // E0404.
        PYCO_SCRIPT_NOINLINE static void _declaration(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t bindings = syntax::child(context.tree, node, 0);
            uint32_t values = syntax::child(context.tree, node, 1);
            uint32_t names = syntax::child_count(context.tree, bindings);
            uint32_t count = syntax::child_count(context.tree, values);
            uint32_t define = _node(context, bindings).last_token + 1;
            core::array_t<type_t> types = {.allocator = checker->allocator};
            if (!core::resize(&types, names))
            {
                _refused(checker);
                return;
            }
            for (uint32_t index = 0; index < names; index++)
            {
                core::at(&types, index) = TYPE_ERROR;
            }
            if (count == 1 && names > 1)
            {
                _destructure(checker, context, bindings, syntax::child(context.tree, values, 0), &types);
            }
            else
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t value = syntax::child(context.tree, values, index);
                    _operand_t operand = _expression(checker, context, value, TYPE_NONE);
                    operand = _defaulted(checker, context, value, operand);
                    if (!_dropped(context, bindings, index, count))
                    {
                        PYCO_SCRIPT_UNUSED(_escapes(checker, context, value, &operand, "stored in a variable")); // `view := values` (11)
                    }
                    if (index < names && count == names)
                    {
                        core::at(&types, index) = operand.type;
                    }
                }
                if (count != names)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0420, _range(context, values));
                }
            }
            bool blanks = names > 0;
            for (uint32_t index = 0; index < names; index++)
            {
                blanks = blanks && _kind(context, syntax::child(context.tree, bindings, index)) == syntax::node_kind_t::blank;
            }
            if (blanks)
            {
                // `_` is never declared (04): `_ = value` drops a value.
                diagnostics::report(checker->diagnostics, code_t::e0404, _range(context, syntax::child(context.tree, bindings, 0)));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("drop the value"));
                diagnostics::edit(checker->diagnostics, _token_range(context, define), core::text("="));
            }
            for (uint32_t index = 0; index < names; index++)
            {
                uint32_t binding = syntax::child(context.tree, bindings, index);
                if (_kind(context, binding) == syntax::node_kind_t::name)
                {
                    _declare(checker, context, binding, _local_row(context, symbol_kind_t::local, node, binding, {.type = core::at(&types, index), .value = {0}}), names == 1 ? define : 0);
                }
            }
            core::destroy(&types);
        }

        // E0205's fix (02): `x := T{}` for `x: T`; for `x: T = value`, `x := T(value)` when `T` is scalar and the value
        // an untyped constant, `x := value` when it already is a `T`, both machine, and `x := T(value)` by hand
        // otherwise. None that would write a result's type.
        static void _typed_declaration_fix(_checker_t *checker, const _context_t &context, uint32_t node, type_t type, _operand_t value, bool untyped)
        {
            uint32_t name_node = syntax::child(context.tree, node, 0);
            uint32_t type_node = syntax::child(context.tree, node, 1);
            bool valued = syntax::child_count(context.tree, node) > 2;
            core::string_view_t written_name = _text(checker, _range(context, name_node));
            core::string_view_t written_type = _text(checker, _range(context, type_node));
            core::string_view_t written_value = valued ? _text(checker, _range(context, syntax::child(context.tree, node, 2))) : core::string_view_t{};
            bool already = valued && !untyped && same(value.type, type) && !same(type, TYPE_ERROR);
            if (!valued && _lacks_default(checker, type))
            {
                // A type with no default (plans/006-abstraction 02 R10): no `T{}` to offer, so no fix, and a note.
                core::string_builder_t *note = _scratch(checker);
                if (!core::append(note, core::text("`")) || !append_type_name(note, &checker->model->types, type) ||
                    !core::append(note, core::text("` has no default value, so the local is declared with one: `")) || !core::append(note, written_name) ||
                    !core::append(note, core::text(" := value`")))
                {
                    _refused(checker);
                }
                diagnostics::note(checker->diagnostics, core::view(note));
                return;
            }
            if (!already && _written_as_type_alone(checker, context, type_node))
            {
                return; // no `T{}` or `T(value)` to offer
            }
            bool certain = !valued || already || (is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)) && untyped);
            core::string_builder_t *replacement = _scratch(checker);
            bool built = core::append(replacement, written_name) && core::append(replacement, core::text(" := "));
            if (!valued)
            {
                built = built && core::append(replacement, written_type) && core::append(replacement, core::text("{}"));
            }
            else if (already)
            {
                built = built && core::append(replacement, written_value);
            }
            else
            {
                built = built && core::append(replacement, written_type) && core::append(replacement, core::text("(")) && core::append(replacement, written_value) && core::append(replacement, core::text(")"));
            }
            if (!built)
            {
                _refused(checker);
            }
            diagnostics::fix(checker->diagnostics, certain ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, !valued ? core::text("the type's default value") : core::text("let the value give the type"));
            diagnostics::edit(checker->diagnostics, _range(context, node), core::view(replacement));
        }

        // `x: T = value` or `x: T` (E0205), read as its fix reads it: a local of type `T`, an untyped value converted
        // to it, and a typed value of another type not reported again, since the manual fix converts it (V3).
        PYCO_SCRIPT_NOINLINE static void _typed_declaration(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t name_node = syntax::child(context.tree, node, 0);
            uint32_t type_node = syntax::child(context.tree, node, 1);
            type_t type = _resolve_type(checker, context, type_node);
            _operand_t value = {.type = type, .value = {0}};
            bool untyped = false;
            if (syntax::child_count(context.tree, node) > 2)
            {
                uint32_t value_node = syntax::child(context.tree, node, 2);
                value = _expression(checker, context, value_node, type);
                untyped = is_untyped(&checker->model->types, value.type);
                if (untyped && is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)))
                {
                    _operand_t taken = value;
                    _operand_t converted = _constant_to_distinct(checker, context, value_node, type, &taken) ? _convert(checker, type, taken, _range(context, value_node), _range(context, value_node)) : ERROR_OPERAND;
                    if (!same(converted.type, TYPE_ERROR))
                    {
                        _record(context, value_node, converted.type, converted.value);
                    }
                }
            }
            diagnostics::report(checker->diagnostics, code_t::e0205, _span(_range(context, name_node), _range(context, type_node)));
            _typed_declaration_fix(checker, context, node, type, value, untyped);
            _declare(checker, context, name_node, _local_row(context, symbol_kind_t::local, node, name_node, {.type = type, .value = {0}}), 0);
        }

        // A definition in a body (02, 05 R1): a constant, checked at its statement through 04's checker and visible
        // from there on; or, as a function or a type, E0212 at its name, which declares in error so its uses are quiet.
        // A misplaced function's body is checked in a scope of its own, as the fix that moves it would have it, and a
        // misplaced type ends the compilation `unsupported`, since its parts are M4's.
        PYCO_SCRIPT_NOINLINE static void _misplaced(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t name_node = syntax::child(context.tree, node, _past_annotations(checker, context, node));
            source::range_t range = _range(context, name_node);
            diagnostics::report(checker->diagnostics, code_t::e0212, range);
            feature_t feature = feature_t::none;
            switch (_kind(context, node))
            {
            case syntax::node_kind_t::function_definition:
            {
                symbol_row_t row = _local_row(context, symbol_kind_t::function, node, name_node, ERROR_OPERAND);
                symbol_t function = _declare(checker, context, name_node, row, 0);
                if (function._value == 0)
                {
                    return;
                }
                _signed_apart(checker, function);
                core::array_t<symbol_t> parameters = {.allocator = checker->allocator};
                core::array_t<type_t> types = {.allocator = checker->allocator};
                core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
                _signature(checker, function, &parameters, &types, &modes);
                core::destroy(&parameters);
                core::destroy(&types);
                core::destroy(&modes);
                if (!core::push(&checker->misplaced, function))
                {
                    _refused(checker);
                }
                return;
            }
            case syntax::node_kind_t::method_definition:
                return; // E0212 alone: a method belongs to its type's module level (06), and its body is no one's
            case syntax::node_kind_t::struct_definition:
            case syntax::node_kind_t::enum_definition:
                break; // E0212 alone: its fields or cases are no one's (005/03 R1)
            case syntax::node_kind_t::interface_definition:
                feature = feature_t::interfaces;
                break;
            default:
                break; // an alias or a distinct type (16), E0212 alone as a struct is, since stage 02-2 has them
            }
            if (feature != feature_t::none)
            {
                _unsupported(checker, feature, context.file, _range(context, node));
            }
            symbol_row_t row = _local_row(context, symbol_kind_t::local_constant, node, name_node, ERROR_OPERAND);
            row.flags |= SYMBOL_TYPE; // named as a type is
            _declare(checker, context, name_node, row, 0);
        }

        // The value of a generic's own constant, for an instance's check (R21): the symbol its generic's check made
        // at the name, that body checked before the instance's (`_check_instance`). One in error there, or not yet
        // made since that body's check is open below this one (E0210 when a run reached it), is in error here,
        // quietly: the generic's check reports it.
        static _operand_t _generic_constant(_checker_t *checker, const _context_t &context, uint32_t name_node)
        {
            symbol_t made = core::at(&core::at(&checker->model->files, context.file).symbols, name_node);
            if (made._value == 0 || checker->refused)
            {
                return ERROR_OPERAND;
            }
            const symbol_row_t &row = _row(checker, made);
            return row.flags & SYMBOL_ERRONEOUS ? ERROR_OPERAND : _operand_t{.type = row.type, .value = row.value};
        }

        PYCO_SCRIPT_NOINLINE static void _local_constant(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t name_node = syntax::child(context.tree, node, 0);
            uint32_t right = syntax::child(context.tree, node, syntax::child_count(context.tree, node) - 1);
            if (_kind(context, node) == syntax::node_kind_t::definition && _denotes_type(checker, context, right))
            {
                _misplaced(checker, context, node);
                return;
            }
            if (checker->binding._value != 0)
            {
                // In an instance's check: its generic's constant, computed once at the generic, its value read here
                // with nothing folded, run or charged (U5, R21).
                _declare(checker, context, name_node, _local_row(context, symbol_kind_t::local_constant, node, name_node, _generic_constant(checker, context, name_node)), 0);
                return;
            }
            // A node of the walk, resolved nested at its place (Q10, R15, R16): made first, in error until its value
            // is set, its name not yet the body's, so its expression meets no name of its own; its expression's
            // names visited, then its check, as a constant expression in this body's context, then its edges, and at
            // its component's end its run, or E0210 by the one rule where its run would reach a body still open (R20).
            // Named after it.
            symbol_row_t row = _local_row(context, symbol_kind_t::local_constant, node, name_node, ERROR_OPERAND);
            row.flags &= ~SYMBOL_ERRONEOUS; // its check sets its value, or marks it in error
            row.target = checker->owner;    // the definition it is written in, whose uses its own are (W0203)
            symbol_t symbol = _add_symbol(checker, row);
            if (symbol._value == 0)
            {
                return;
            }
            const _context_t *outer = checker->local_context;
            checker->local_context = &context;
            _resolve_constant(checker, symbol);
            checker->local_context = outer;
            _named_in_body(checker, context, name_node, symbol, 0);
        }

        // ---- assignment ---------------------------------------------------------------------------------------------

        // E0507's and E0512's manual fix: make the parameter `&mutable`, in its function's signature.
        static void _make_mutable(_checker_t *checker, const symbol_row_t &parameter)
        {
            _context_t defined = _context(checker, place_of(parameter).file);
            uint32_t first = _node(defined, place_of(parameter).name_node).first_token;
            if (parameter.mode == parameter_mode_t::reference)
            {
                // `&name type`: `mutable` after the `&` before the name.
                source::location_t after = _token_range(defined, first - 1).end;
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("make it `&mutable`"));
                diagnostics::edit(checker->diagnostics, {.start = after, .end = after}, core::text("mutable "));
                return;
            }
            source::location_t start = _range(defined, place_of(parameter).name_node).start;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("make it `&mutable`"));
            diagnostics::edit(checker->diagnostics, {.start = start, .end = start}, core::text("&mutable "));
        }

        // What an assignment's target names and whether it can be written (04 "Assignment"): its type, or the error
        // type when it can't, reported; TYPE_NONE for `_`, which drops its value. `assignment` is the `=` of a lone
        // target, for E0202's fix, or 0.
        PYCO_SCRIPT_NOINLINE static type_t _named_target(_checker_t *checker, const _context_t &context, uint32_t target, uint32_t assignment)
        {
            symbol_t found = _lookup(checker, context, _name(context, target));
            if (found._value == 0)
            {
                _body_undefined(checker, context, target, assignment);
                return TYPE_ERROR;
            }
            symbol_t symbol = _meaning(checker, found);
            if (symbol._value != found._value)
            {
                _use(checker, found); // the import's own use
            }
            _record_symbol(context, target, symbol);
            _row(checker, symbol).writes++; // a write alone, never a use (05 R5)
            _element_written(checker, symbol); // but a reference loop's element's, which its array keeps (06 R4)
            _wrote_in_place(checker, context, target, symbol);
            const symbol_row_t &row = _row(checker, symbol);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return TYPE_ERROR;
            }
            source::range_t range = _range(context, target);
            switch (row.kind)
            {
            case symbol_kind_t::local:
                _record(context, target, row.type, {0});
                return row.type;
            case symbol_kind_t::parameter:
                if (row.mode == parameter_mode_t::mutable_reference)
                {
                    _record(context, target, row.type, {0});
                    return row.type;
                }
                diagnostics::report(checker->diagnostics, row.mode == parameter_mode_t::reference ? code_t::e0512 : code_t::e0507, range);
                if (row.mode == parameter_mode_t::value)
                {
                    diagnostics::note(checker->diagnostics, core::text("a by-value parameter is the caller's value, copied: make it `&mutable` for the caller's variable to change, or copy it into a local"));
                }
                else
                {
                    diagnostics::note(checker->diagnostics, core::text("a `&` parameter only reads the caller's value: make it `&mutable` for the caller's variable to change"));
                }
                _make_mutable(checker, row);
                return TYPE_ERROR;
            case symbol_kind_t::loop_variable:
            case symbol_kind_t::binding:
                diagnostics::report(checker->diagnostics, code_t::e0408, range);
                return TYPE_ERROR;
            case symbol_kind_t::capture:
                // A capture is read-only (12, plans/006-abstraction 01 R9): the inline function holds a copy.
                diagnostics::report(checker->diagnostics, code_t::e1201, range);
                diagnostics::note(checker->diagnostics, core::text("an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable"));
                return TYPE_ERROR;
            case symbol_kind_t::constant:
            case symbol_kind_t::local_constant:
                diagnostics::report(checker->diagnostics, code_t::e0204, range, _text(checker, range));
                return TYPE_ERROR;
            default:
                diagnostics::report(checker->diagnostics, code_t::e0413, range);
                return TYPE_ERROR;
            }
        }

        // A written path's type (`operand`, its read as an expression): a map's index as its last suffix inserts or
        // replaces its key (005/07 R4), a value of the map's value type; one before it was E0905 where it was met, in
        // the suffixes' walk. Shared by a variable's path and `this`'s (AQ260).
        static type_t _written_type(_checker_t *checker, const _context_t &context, uint32_t target, type_t operand)
        {
            if (_kind(context, target) != syntax::node_kind_t::postfix || same(operand, TYPE_ERROR))
            {
                return operand;
            }
            uint32_t count = syntax::child_count(context.tree, target);
            uint32_t indexed = _map_index_suffix(checker, context, target, count);
            if (indexed != 0 && indexed == count - 1)
            {
                checker->current->map_insert = true;
                return map_value(&checker->model->types, core::at(&context.side->types, _place(context, syntax::child(context.tree, target, indexed))));
            }
            return operand;
        }

        static bool _through_handle(_checker_t *checker, const _context_t &context, uint32_t target, type_t type, uint32_t first = 1);
        static type_t _handle_target(_checker_t *checker, const _context_t &context, uint32_t target, bool plain);

        // A write through `this`, of `this` itself or of a path from it (06 "Methods"): its type, when the method is
        // `mutable`; else E0608 at the target, whose machine fix makes the method `mutable function`. E0613 outside a
        // method, as a read of it is. The receiver is written, never used (05 R5). The path is checked as a variable's
        // is, as a target (E0905 through a map's element), and a map's index as its last suffix inserts (AQ260).
        PYCO_SCRIPT_NOINLINE static type_t _this_target(_checker_t *checker, const _context_t &context, uint32_t target, uint32_t written, bool plain)
        {
            symbol_t receiver = _receiver(checker, context);
            if (receiver._value == 0)
            {
                _results_or_value(checker, context, written, TYPE_NONE);
                return TYPE_ERROR;
            }
            if (_kind(context, written) == syntax::node_kind_t::postfix && _through_handle(checker, context, written, _row(checker, receiver).type))
            {
                return _handle_target(checker, context, written, plain); // writes nothing of `this` (20)
            }
            if (_row(checker, receiver).kind == symbol_kind_t::capture)
            {
                // `this` in an inline function is its copy, read-only (12, plans/006-abstraction 01 R9).
                diagnostics::report(checker->diagnostics, code_t::e1201, _range(context, target));
                diagnostics::note(checker->diagnostics, core::text("an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable"));
                _results_or_value(checker, context, written, TYPE_NONE);
                return TYPE_ERROR;
            }
            symbol_t method = {receiver._value - 1};
            if (!(_row(checker, method).flags & SYMBOL_MUTABLE))
            {
                diagnostics::report(checker->diagnostics, code_t::e0608, _range(context, target));
                const symbol_row_t &row = _row(checker, method);
                _context_t defined = _context(checker, place_of(row).file);
                uint32_t first = _past_annotations(checker, defined, place_of(row).node) + _head_parts(checker, defined, place_of(row).node, true);
                uint32_t parameters = syntax::child(defined.tree, place_of(row).node, first);
                // `function` is the token before the parameters' `(`.
                source::location_t at = _token_range(defined, _node(defined, parameters).first_token - 1).start;
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("make the method `mutable function`"));
                diagnostics::edit(checker->diagnostics, {.start = at, .end = at}, core::text("mutable "));
                _results_or_value(checker, context, written, TYPE_NONE);
                return TYPE_ERROR;
            }
            uint32_t uses = _row(checker, receiver).uses;
            bool writing = checker->current->writing_target;
            checker->current->writing_target = true;
            _operand_t operand = _results_or_value(checker, context, written, TYPE_NONE);
            checker->current->writing_target = writing;
            symbol_row_t &row = _row(checker, receiver);
            row.uses = uses;
            row.writes++;
            _wrote_in_place(checker, context, written, receiver);
            return _written_type(checker, context, written, operand.type);
        }

        // Whether a postfix is a name and the plain field selectors after it, `player.position.x`, which 06 lets an
        // assignment write; or `this` and the selectors after it.
        static bool _field_path(const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            syntax::node_kind_t base = _kind(context, syntax::child(context.tree, node, 0));
            if (base != syntax::node_kind_t::name && base != syntax::node_kind_t::receiver)
            {
                return false;
            }
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                if (_kind(context, suffix) != syntax::node_kind_t::selector || syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) != syntax::token_kind_t::dot)
                {
                    return false;
                }
            }
            return true;
        }

        // An array's element as a target, `items[i] = value` (09, 005/06 R4): the array's place, a variable or a field
        // path of one, then one index, the last suffix. A store takes the array's place and the index, so 06-1 needs
        // no element's address. Any other path through an element, `cells[i].height` or `grid[i][j]`, writes through
        // the element: 06-3's (element_references).
        static bool _element_path(const _context_t &context, uint32_t node, bool *through)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            syntax::node_kind_t base = _kind(context, syntax::child(context.tree, node, 0));
            *through = false;
            bool element = false;
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, node, index);
                syntax::node_kind_t kind = _kind(context, suffix);
                bool dot = kind == syntax::node_kind_t::selector && syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, suffix).first_token)) == syntax::token_kind_t::dot;
                if (kind == syntax::node_kind_t::bracket)
                {
                    *through = *through || element;
                    element = true;
                    continue;
                }
                if (!dot)
                {
                    return false;
                }
                *through = *through || element;
            }
            return element && (base == syntax::node_kind_t::name || base == syntax::node_kind_t::receiver);
        }

        // A swizzle in an assignment's target (15, 005/08 R5): its last suffix alone, the components it names each
        // written once (E1501 at the swizzle for a name repeated); a swizzle before another suffix is a value, so the
        // target is no variable (E0413). True when the target holds none, or one it may write.
        static bool _swizzle_written(_checker_t *checker, const _context_t &context, uint32_t target)
        {
            uint32_t count = syntax::child_count(context.tree, target);
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, target, index);
                if (core::at(&context.side->resolutions, _place(context, suffix)) != resolution_t::vector_swizzle)
                {
                    continue;
                }
                if (index + 1 < count)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0413, _range(context, target));
                    return false;
                }
                source::range_t name = _token_range(context, _node(context, suffix).last_token);
                uint32_t indices[4] = {};
                bool mixed = false;
                uint32_t letters = vector_letters(_text(checker, name), indices, &mixed);
                bool repeated = false;
                for (uint32_t first = 0; first < letters; first++)
                {
                    for (uint32_t second = first + 1; second < letters; second++)
                    {
                        repeated = repeated || indices[first] == indices[second];
                    }
                }
                if (repeated)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1501, name);
                    return false;
                }
            }
            return true;
        }

        // Whether a path of fields and elements from suffix `first`, on a variable of `type`, passes through a handle,
        // whose member is the host's object's (20 "Properties"): a write of it writes no variable, so a constant or a
        // by-value parameter takes one, and what the variable holds is read, a use of it.
        static bool _through_handle(_checker_t *checker, const _context_t &context, uint32_t target, type_t type, uint32_t first)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t count = syntax::child_count(context.tree, target);
            for (uint32_t index = first; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, target, index);
                if (is_handle(types, representation(types, type)))
                {
                    return true;
                }
                if (_kind(context, suffix) == syntax::node_kind_t::bracket && (is_array(types, type) || is_fixed(types, type) || is_span(types, type)))
                {
                    type = is_array(types, type) ? array_element(types, type) : is_fixed(types, type) ? fixed_element(types, type) : span_element(types, type);
                    continue;
                }
                if (_kind(context, suffix) != syntax::node_kind_t::selector || !is_structure(types, representation(types, type)))
                {
                    return false;
                }
                symbol_t field = _type_member(checker, type, {core::at(&context.tree->tokens.tokens, _node(context, suffix).last_token).payload});
                if (field._value == 0 || _row(checker, field).kind != symbol_kind_t::field)
                {
                    return false;
                }
                type = _row(checker, field).type;
            }
            return false;
        }

        // What the last property a target's path names is written with (20 "Properties"): its type, or that of the part
        // past it, which is got, changed and set. E2001 for one without a setter; E2002 where the part is an element of
        // a dynamic array or a map's key, whose write would copy the host's whole array; E0413 for a target that names
        // no property, or reaches one through `?.`, which reads and names no place (08, AQ713). The path is checked
        // already, as a value.
        static type_t _property_target(_checker_t *checker, const _context_t &context, uint32_t target, type_t type)
        {
            uint32_t count = syntax::child_count(context.tree, target);
            uint32_t at = _property_before(checker, context, target, count);
            if (same(type, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            bool stepped = false;
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, target, index);
                stepped = stepped || (_kind(context, suffix) == syntax::node_kind_t::selector && _is_step(context, suffix));
            }
            if (at == 0 || stepped)
            {
                diagnostics::report(checker->diagnostics, code_t::e0413, _range(context, target));
                return TYPE_ERROR;
            }
            symbol_t property = core::at(&context.side->symbols, _place(context, syntax::child(context.tree, target, at)));
            if (_row(checker, property).field_count < 2)
            {
                diagnostics::report(checker->diagnostics, code_t::e2001, at + 1 == count ? _range(context, target) : _through(context, target, at));
                return TYPE_ERROR;
            }
            for (uint32_t index = at + 1; index < count; index++)
            {
                uint32_t suffix = syntax::child(context.tree, target, index);
                bool element = _kind(context, suffix) == syntax::node_kind_t::bracket;
                if (element && !is_fixed(&checker->model->types, core::at(&context.side->types, _place(context, suffix))))
                {
                    _property_lent(checker, context, target, at, _range(context, target));
                    return TYPE_ERROR;
                }
                if (!element && _kind(context, suffix) != syntax::node_kind_t::selector)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0413, _range(context, target));
                    return TYPE_ERROR;
                }
            }
            if (!_swizzle_written(checker, context, target))
            {
                return TYPE_ERROR;
            }
            _use_property(checker, property, true);
            return type;
        }

        // A target whose path goes through a handle, checked as the value it reads: up to its last property it is one,
        // and `plain`, an `=`, does not read what it writes whole.
        static type_t _handle_target(_checker_t *checker, const _context_t &context, uint32_t target, bool plain)
        {
            uint32_t set_alone = checker->current->set_alone;
            checker->current->set_alone = plain ? syntax::child(context.tree, target, syntax::child_count(context.tree, target) - 1) : 0;
            _operand_t operand = _results_or_value(checker, context, target, TYPE_NONE);
            checker->current->set_alone = set_alone;
            return _property_target(checker, context, target, operand.type);
        }

        // A field of a variable, or of a field of one, to any depth (06 "Fields"): its type, read as an expression,
        // when its variable can be written, which is then written, never used (S4); the variable's own error
        // otherwise, as `_named_target` gives it: E0204 for a constant's, E0507 and E0512 for a parameter's. A
        // vector's swizzle in it as `_swizzle_written` allows (005/08 R5).
        PYCO_SCRIPT_NOINLINE static type_t _field_target(_checker_t *checker, const _context_t &context, uint32_t target, bool plain)
        {
            uint32_t name = syntax::child(context.tree, target, 0);
            if (_kind(context, name) == syntax::node_kind_t::receiver)
            {
                return _this_target(checker, context, target, target, plain);
            }
            symbol_t found = _lookup(checker, context, _name(context, name));
            symbol_t symbol = _meaning(checker, found);
            symbol_kind_t kind = symbol._value != 0 ? _row(checker, symbol).kind : symbol_kind_t::none;
            if (symbol._value != 0 && !same(_row(checker, symbol).type, TYPE_ERROR) && _through_handle(checker, context, target, _row(checker, symbol).type))
            {
                return _handle_target(checker, context, target, plain);
            }
            bool writable = kind == symbol_kind_t::local || (kind == symbol_kind_t::parameter && _row(checker, symbol).mode == parameter_mode_t::mutable_reference);
            if (!writable)
            {
                // The variable's own error, as its name alone would be written, which `_named_target` reports for every
                // kind but these two, and only when its type is known: one in error (a host's type, M5's) is quiet. The
                // fields after it are still checked, as a read.
                bool known = symbol._value != 0 && !same(_row(checker, symbol).type, TYPE_ERROR);
                if (known || symbol._value == 0)
                {
                    PYCO_SCRIPT_UNUSED(_named_target(checker, context, name, 0));
                }
                _results_or_value(checker, context, target, TYPE_NONE);
                return TYPE_ERROR;
            }
            uint32_t uses = _row(checker, symbol).uses;
            bool writing = checker->current->writing_target;
            checker->current->writing_target = true;
            checker->current->in_place = target;
            _operand_t operand = _results_or_value(checker, context, target, TYPE_NONE);
            checker->current->writing_target = writing;
            // A write alone, never a use (05 R5): the read the expression counted is taken back.
            symbol_row_t &row = _row(checker, symbol);
            row.uses = uses;
            row.writes++;
            _wrote_in_place(checker, context, target, symbol);
            if (!same(operand.type, TYPE_ERROR) && !_swizzle_written(checker, context, target))
            {
                return TYPE_ERROR;
            }
            return _written_type(checker, context, target, operand.type);
        }

        static type_t _target_checked(_checker_t *checker, const _context_t &context, uint32_t target, uint32_t assignment, bool plain);

        // An assignment's target, then its path's use, a write, which a reference loop over it refuses (E1101). A
        // postfix target is checked as an expression, whose own end checks its path (`_postfix`), so only another
        // target's is checked here: once, where checking it here as well reported E1101 twice (AQ256). `plain` for an
        // `=`, which reads nothing of what it writes whole.
        PYCO_SCRIPT_NOINLINE static type_t _target(_checker_t *checker, const _context_t &context, uint32_t target, uint32_t assignment, bool plain)
        {
            uint32_t saved = checker->current->path_checked;
            bool postfix = _kind(context, target) == syntax::node_kind_t::postfix;
            checker->current->path_checked = postfix ? syntax::child(context.tree, target, 0) : target;
            type_t type = _target_checked(checker, context, target, assignment, plain);
            checker->current->path_checked = saved;
            if (!postfix)
            {
                _loop_use(checker, context, target);
            }
            return type;
        }

        static type_t _target_checked(_checker_t *checker, const _context_t &context, uint32_t target, uint32_t assignment, bool plain)
        {
            switch (_kind(context, target))
            {
            case syntax::node_kind_t::blank:
                return TYPE_NONE;
            case syntax::node_kind_t::error:
                return TYPE_ERROR;
            case syntax::node_kind_t::name:
                return _named_target(checker, context, target, assignment);
            case syntax::node_kind_t::receiver:
                return _this_target(checker, context, target, target, plain);
            default:
                break;
            }
            // A handle that a call gives has its properties written (20), whatever module the call's function is in.
            bool called = false;
            uint32_t count = _kind(context, target) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, target) : 0;
            for (uint32_t index = 1; index + 1 < count; index++)
            {
                called = called || _kind(context, syntax::child(context.tree, target, index)) == syntax::node_kind_t::arguments;
            }
            if (called && _kind(context, syntax::child(context.tree, target, count - 1)) != syntax::node_kind_t::arguments)
            {
                return _handle_target(checker, context, target, plain);
            }
            symbol_t module = {0};
            if (_kind(context, target) == syntax::node_kind_t::postfix && _is_qualified(checker, context, target, &module))
            {
                symbol_t constant = _meaning(checker, _export(checker, context, target, module, false));
                if (constant._value != 0 && _row(checker, constant).kind == symbol_kind_t::constant && !same(_row(checker, constant).type, TYPE_ERROR) && _through_handle(checker, context, target, _row(checker, constant).type, 2))
                {
                    return _handle_target(checker, context, target, plain); // `scene.ROOT.value = 1`
                }
                // `shapes.LIMIT = 1`, or a field of one, `shapes.ORIGIN.x = 1`: an export, which no assignment reaches.
                _use(checker, module);
                _record_symbol(context, syntax::child(context.tree, target, 0), module);
                symbol_t reached = _export(checker, context, target, module, true);
                if (reached._value == 0)
                {
                    return TYPE_ERROR;
                }
                const symbol_row_t &row = _row(checker, reached);
                source::range_t range = _range(context, target);
                if (row.kind == symbol_kind_t::constant)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0204, range, _text(checker, range));
                }
                else if (!(row.flags & SYMBOL_ERRONEOUS))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0413, range);
                }
                return TYPE_ERROR;
            }
            if (_kind(context, target) == syntax::node_kind_t::postfix && _field_path(context, target))
            {
                return _field_target(checker, context, target, plain);
            }
            bool through = false;
            if (_kind(context, target) == syntax::node_kind_t::postfix && _element_path(context, target, &through))
            {
                // Written as a field is, through its elements too, each an element reference (06 R4): the variable's
                // own error if it can't be, else the element's type.
                return _field_target(checker, context, target, plain);
            }
            // A call, a parenthesized expression, an element (M4's), anything else: checked as an expression, then not
            // a variable. A handle in parentheses has its properties written all the same (20).
            if (count > 1 && _kind(context, syntax::child(context.tree, target, count - 1)) != syntax::node_kind_t::arguments)
            {
                return _handle_target(checker, context, target, plain);
            }
            _operand_t operand = _results_or_value(checker, context, target, TYPE_NONE);
            if (!same(operand.type, TYPE_ERROR))
            {
                diagnostics::report(checker->diagnostics, code_t::e0413, _range(context, target));
            }
            return TYPE_ERROR;
        }

        // `t1, t2 = v1, v2` (04 "Assignment"): the targets, then each value with its target's type, an untyped one
        // taking it (03). `_ = value` drops any value but a call's none (E0514).
        PYCO_SCRIPT_NOINLINE static void _assignment(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t targets = syntax::child(context.tree, node, 0);
            uint32_t values = syntax::child(context.tree, node, 1);
            uint32_t target_count = syntax::child_count(context.tree, targets);
            uint32_t count = syntax::child_count(context.tree, values);
            uint32_t assignment = target_count == 1 ? _node(context, targets).last_token + 1 : 0;
            core::array_t<type_t> types = {.allocator = checker->allocator};
            if (!core::resize(&types, target_count))
            {
                _refused(checker);
                return;
            }
            for (uint32_t index = 0; index < target_count; index++)
            {
                core::at(&types, index) = _target(checker, context, syntax::child(context.tree, targets, index), assignment, true);
            }
            if (count == 1 && target_count == 1 && same(core::at(&types, 0), TYPE_NONE))
            {
                // A discard (04 "Discarding a result").
                uint32_t value = syntax::child(context.tree, values, 0);
                _operand_t operand = _settled(checker, context, value, _results_or_value(checker, context, value, TYPE_NONE));
                if (_is_results(checker, operand.type) && result_count(&checker->model->types, operand.type) == 0)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0514, _range(context, value));
                }
            }
            else if (count == 1 && target_count > 1)
            {
                core::array_t<type_t> results = {.allocator = checker->allocator};
                bool kept = core::resize(&results, target_count);
                for (uint32_t index = 0; index < target_count && kept; index++)
                {
                    core::at(&results, index) = TYPE_ERROR;
                }
                uint32_t value = syntax::child(context.tree, values, 0);
                if (kept)
                {
                    _destructure(checker, context, targets, value, &results);
                }
                for (uint32_t index = 0; index < target_count && kept; index++)
                {
                    type_t given = core::at(&results, index);
                    type_t wanted = core::at(&types, index);
                    if (!same(given, TYPE_ERROR) && !same(wanted, TYPE_ERROR) && !same(wanted, TYPE_NONE) && !same(given, wanted))
                    {
                        diagnostics::report(checker->diagnostics, _mismatch_code(checker, given, wanted, code_t::e0316), _range(context, value));
                        break;
                    }
                }
                if (!kept)
                {
                    _refused(checker);
                }
                core::destroy(&results);
            }
            else
            {
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t value = syntax::child(context.tree, values, index);
                    type_t wanted = index < target_count && count == target_count ? core::at(&types, index) : TYPE_NONE;
                    _operand_t operand = _expression(checker, context, value, wanted);
                    // A span assigned whole, `values = other`, would keep it (11): E1103 at the value.
                    if (!_dropped(context, targets, index, count) && _escapes(checker, context, value, &operand, "stored in a variable"))
                    {
                        continue;
                    }
                    _given(checker, context, value, operand, wanted);
                }
                if (count != target_count)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0420, _range(context, values));
                }
            }
            core::destroy(&types);
        }

        static _operator_t _compound_operator(syntax::token_kind_t kind)
        {
            switch (kind)
            {
            case syntax::token_kind_t::plus_equal:
                return _operator_t::add;
            case syntax::token_kind_t::minus_equal:
                return _operator_t::subtract;
            case syntax::token_kind_t::star_equal:
                return _operator_t::multiply;
            case syntax::token_kind_t::slash_equal:
                return _operator_t::divide;
            case syntax::token_kind_t::percent_equal:
                return _operator_t::remainder;
            case syntax::token_kind_t::ampersand_equal:
                return _operator_t::bit_and;
            case syntax::token_kind_t::bar_equal:
                return _operator_t::bit_or;
            case syntax::token_kind_t::caret_equal:
                return _operator_t::bit_xor;
            case syntax::token_kind_t::shift_left_equal:
                return _operator_t::shift_left;
            case syntax::token_kind_t::shift_right_equal:
                return _operator_t::shift_right;
            default:
                return _operator_t::none;
            }
        }

        // E0905 at a compound assignment or an increment of a map's element (09, 005/07 R4): its fix writes the
        // assignment of the value read with a default, `scores["ana"] = (scores["ana"] ?? 0) + 1`, the default the
        // value type's zero as a literal writes it (`0`, `0.0`, `false`, `""`) or its type's `{}`; an increment adds
        // or takes 1. `value` is 0 for an increment.
        static void _compound_on_map(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t target, uint32_t value, type_t type)
        {
            source::range_t range = _range(context, node);
            diagnostics::report(checker->diagnostics, code_t::e0905, range);
            const type_table_t *types = &checker->model->types;
            if (is_result(types, type) || !_type_name_fits(checker, type))
            {
                // No expression writes a result's default (grammar.md), and it has no operator to read it for; and no
                // diagnostic writes a type past the bound whole (AQ562).
                return;
            }
            type_t held = operand_representation(types, type);
            core::string_builder_t *written = _scratch(checker);
            core::string_view_t place = _text(checker, _range(context, target));
            bool spelled = core::append(written, place) && core::append(written, core::text(" = (")) && core::append(written, place) && core::append(written, core::text(" ?? "));
            if (is_float(types, held))
            {
                spelled = spelled && core::append(written, core::text("0.0"));
            }
            else if (is_numeric(types, held) || (is_parameter(types, held) && _takes_constants(checker, held, false)))
            {
                spelled = spelled && core::append(written, core::text("0"));
            }
            else if (same(held, TYPE_BOOL))
            {
                spelled = spelled && core::append(written, core::text("false"));
            }
            else if (is_string(types, held))
            {
                spelled = spelled && core::append(written, core::text("\"\""));
            }
            else
            {
                spelled = spelled && append_type_name(written, types, type) && core::append(written, core::text("{}"));
            }
            spelled = spelled && core::append(written, core::text(") "));
            if (value != 0)
            {
                core::string_view_t written_operator = _text(checker, _token_range(context, syntax::operator_token(context.tree, node, 1)));
                // `+=` writes `+`: the operator without its `=`.
                spelled = spelled && written_operator.length > 1 && core::append(written, {.data = written_operator.data, .length = written_operator.length - 1}) && core::append(written, core::text(" ")) &&
                          core::append(written, _text(checker, _range(context, value)));
            }
            else
            {
                bool up = syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, node).last_token)) == syntax::token_kind_t::plus_plus;
                spelled = spelled && core::append(written, core::text(up ? "+ 1" : "- 1"));
            }
            if (!spelled)
            {
                _refused(checker);
                return;
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("assign the value read with a default"));
            diagnostics::edit(checker->diagnostics, range, core::view(written));
        }

        // `target op= value` (04): `target = target op value` with the target read once, by the operator's rules, so
        // its traps are the operator's. A shift's count keeps a type of its own.
        PYCO_SCRIPT_NOINLINE static void _compound_assignment(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t target = syntax::child(context.tree, node, 0);
            uint32_t value = syntax::child(context.tree, node, 1);
            if (_kind(context, target) == syntax::node_kind_t::blank)
            {
                // `_` read, though it holds nothing.
                diagnostics::report(checker->diagnostics, code_t::e0404, _range(context, target));
                _expression(checker, context, value, TYPE_NONE);
                return;
            }
            checker->current->map_insert = false;
            type_t type = _target(checker, context, target, 0, false);
            _operator_t operation = _compound_operator(syntax::kind(core::at(&context.tree->tokens.tokens, syntax::operator_token(context.tree, node, 1))));
            if (checker->current->map_insert)
            {
                // `scores["ana"] += 1` reads an optional (005/07 R4): E0905, its fix the read with a default.
                _expression(checker, context, value, TYPE_NONE);
                _compound_on_map(checker, context, node, target, value, type);
                return;
            }
            bool shift = operation == _operator_t::shift_left || operation == _operator_t::shift_right;
            _operand_t operand = _expression(checker, context, value, shift || same(type, TYPE_ERROR) ? TYPE_NONE : type);
            if (same(type, TYPE_ERROR) || same(operand.type, TYPE_ERROR) || operation == _operator_t::none)
            {
                return;
            }
            _side_t left = {.operand = {.type = type, .value = {0}}, .node = 0, .range = _range(context, target)};
            _side_t right = {.operand = operand, .node = value, .range = _range(context, value)};
            _operand_t result = _binary(checker, context, operation, left, right, _range(context, node));
            if (!same(result.type, TYPE_ERROR) && !same(result.type, type))
            {
                // A compound assignment follows only a row whose result is its left operand's type (005/08 R6, AQ289):
                // `m *= v` gives a `vec3` and `q *= v` a `vec3`, so no row takes the pair here, E0301 (R7).
                _different_types(checker, left, right, _range(context, node));
                _record(context, node, TYPE_ERROR, {0});
                return;
            }
            _record(context, node, same(result.type, TYPE_ERROR) ? TYPE_ERROR : type, {0});
        }

        // `count++` and `count--` (04): `+= 1` and `-= 1`, on a variable of a numeric type.
        PYCO_SCRIPT_NOINLINE static void _increment(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t target = syntax::child(context.tree, node, 0);
            if (_kind(context, target) == syntax::node_kind_t::blank)
            {
                diagnostics::report(checker->diagnostics, code_t::e0404, _range(context, target));
                return;
            }
            checker->current->map_insert = false;
            type_t type = _target(checker, context, target, 0, false);
            if (same(type, TYPE_ERROR))
            {
                return;
            }
            if (checker->current->map_insert)
            {
                _compound_on_map(checker, context, node, target, 0, type);
                return;
            }
            if (is_parameter(&checker->model->types, type))
            {
                // By its constraint, as `+= 1` is (14): E1404 where `T` isn't `numeric`, which `integer` is too.
                if (!_parameter_allows(checker, type, CONSTRAINT_NUMERIC, _range(context, node)))
                {
                    return;
                }
            }
            else if (!is_numeric(&checker->model->types, operand_representation(&checker->model->types, type))) // a distinct number's too
            {
                diagnostics::report(checker->diagnostics, code_t::e0302, _range(context, node));
                return;
            }
            _record(context, node, type, {0});
        }

        // ---- expression statements ----------------------------------------------------------------------------------

        // Only an expression that does something stands alone (04): a call. A call that drops a value is E0403, whose
        // fix discards it, and a conversion is no call (03), so it is E0402 with any other expression.
        PYCO_SCRIPT_NOINLINE static void _expression_statement(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t expression = syntax::child(context.tree, node, 0);
            if (_kind(context, expression) == syntax::node_kind_t::emit)
            {
                _emit(checker, context, expression, true);
                return;
            }
            _body_t *body = checker->current;
            uint32_t outer = body->stated;
            body->stated = _kind(context, expression) == syntax::node_kind_t::postfix ? syntax::child(context.tree, expression, syntax::child_count(context.tree, expression) - 1) : 0;
            _operand_t operand = _results_or_value(checker, context, expression, TYPE_NONE);
            body->stated = outer;
            if (same(operand.type, TYPE_ERROR))
            {
                return;
            }
            source::range_t range = _range(context, expression);
            if (_kind(context, expression) == syntax::node_kind_t::postfix)
            {
                uint32_t last = syntax::child(context.tree, expression, syntax::child_count(context.tree, expression) - 1);
                resolution_t resolution = core::at(&context.side->resolutions, _place(context, last));
                bool array_method = (resolution >= resolution_t::array_length && resolution <= resolution_t::array_swap) || resolution == resolution_t::string_split ||
                                    (resolution >= resolution_t::map_length && resolution <= resolution_t::map_values);
                if (_kind(context, last) == syntax::node_kind_t::arguments && (resolution == resolution_t::call || resolution == resolution_t::call_through || resolution == resolution_t::method_call || resolution == resolution_t::built_in_call ||
                                                                                    array_method))
                {
                    if (_is_results(checker, operand.type) && result_count(&checker->model->types, operand.type) == 0)
                    {
                        return;
                    }
                    diagnostics::report(checker->diagnostics, code_t::e0403, range);
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("drop it on purpose"));
                    diagnostics::edit(checker->diagnostics, {.start = range.start, .end = range.start}, core::text("_ = "));
                    return;
                }
            }
            diagnostics::report(checker->diagnostics, code_t::e0402, range);
            if (_kind(context, expression) == syntax::node_kind_t::comparison)
            {
                uint32_t written = syntax::operator_token(context.tree, expression, 1);
                if (syntax::kind(core::at(&context.tree->tokens.tokens, written)) == syntax::token_kind_t::equal_equal)
                {
                    diagnostics::note(checker->diagnostics, core::text("`==` compares, and `=` assigns"));
                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("assign"));
                    diagnostics::edit(checker->diagnostics, _token_range(context, written), core::text("="));
                }
            }
        }

        // ---- control ------------------------------------------------------------------------------------------------

        static bool _statement(_checker_t *checker, const _context_t &context, uint32_t node);

        // W0401 at a block's first statement that can never run (04 "Unreachable code"), once per block and never
        // inside code that can't run already, kept until the warnings are wanted (uses.cpp).
        static void _unreachable(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            context.body->dead = true;
            if (!core::push(&checker->unreachable, {.file = context.file, .node = node}))
            {
                _refused(checker);
            }
        }

        // The statements of the innermost open block, each the one being checked in turn, for E0203's search, and every
        // one checked in full whether it can run or not. Whether the code after the block can run: once a statement
        // ends what follows it, nothing after it in the block runs.
        static bool _statements(_checker_t *checker, const _context_t &context, uint32_t block)
        {
            uint32_t count = syntax::child_count(context.tree, block);
            bool dead = context.body->dead;
            bool runs = true;
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                uint32_t statement = syntax::child(context.tree, block, index);
                if (!runs && !context.body->dead)
                {
                    _unreachable(checker, context, statement);
                }
                _at_statement(context, index);
                runs = _statement(checker, context, statement) && runs;
            }
            context.body->dead = dead;
            return runs;
        }

        static bool _block(_checker_t *checker, const _context_t &context, uint32_t block)
        {
            _open_block(checker, context, block);
            bool runs = checker->refused || _statements(checker, context, block);
            _close_block(checker, context);
            return runs;
        }

        // A condition (04): a `bool`, E0401 otherwise.
        static void _condition(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _operand_t operand = _expression(checker, context, node, TYPE_NONE);
            if (!same(operand.type, TYPE_ERROR) && !same(operand.type, TYPE_BOOL))
            {
                _not_a_condition(checker, context, node, operand);
            }
        }

        // What an `if :=` or a guard takes out (08): an optional's value, or a result's success, one value or several
        // (005/04 R3), E0803 at the value for anything else, and a name for each value (E0515 at the names otherwise);
        // the value's type, a `results` type for several, or the error type. A result's error is discarded.
        static type_t _taken_value(_checker_t *checker, const _context_t &context, uint32_t bindings, uint32_t value)
        {
            const type_table_t *types = &checker->model->types;
            _operand_t operand = _expression(checker, context, value, TYPE_NONE);
            if (same(operand.type, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            if (!is_optional(types, operand.type) && !is_result(types, operand.type))
            {
                diagnostics::report(checker->diagnostics, code_t::e0803, _range(context, value));
                return TYPE_ERROR;
            }
            type_t taken = is_optional(types, operand.type) ? optional_value(types, operand.type) : result_success(types, operand.type);
            uint32_t wanted = kind_of(types, taken) == type_kind_t::results ? result_count(types, taken) : 1;
            if (syntax::child_count(context.tree, bindings) != wanted)
            {
                diagnostics::report(checker->diagnostics, code_t::e0515, _range(context, bindings));
                return TYPE_ERROR;
            }
            return taken;
        }

        // The names an `if :=` or a guard at `node` declares, each a local as `:=` makes one (R3): assignable, of the
        // value's type, under the shadowing ban, E0614 in a method; a `_` declares nothing.
        static void _declare_taken(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t bindings, type_t type)
        {
            uint32_t define = _node(context, bindings).last_token + 1;
            for (uint32_t index = 0; index < syntax::child_count(context.tree, bindings) && !checker->refused; index++)
            {
                uint32_t binding = syntax::child(context.tree, bindings, index);
                if (_kind(context, binding) == syntax::node_kind_t::name)
                {
                    // Each of a result's several success values its own (005/04 R3).
                    type_t own = kind_of(&checker->model->types, type) == type_kind_t::results ? result_at(&checker->model->types, type, index) : type;
                    _declare(checker, context, binding, _local_row(context, symbol_kind_t::local, node, binding, {.type = own, .value = {0}}), define);
                }
            }
        }

        // `if names := value { }` (08), its `else if` too: the value of an optional bound in the block alone, a copy
        // taken as the block begins (11).
        static bool _reference_binding_block(_checker_t *checker, const _context_t &context, uint32_t condition, uint32_t block);
        static void _held_place(_checker_t *checker, const _context_t &context, uint32_t subject, source::range_t at, bool writable);

        PYCO_SCRIPT_NOINLINE static bool _binding_block(_checker_t *checker, const _context_t &context, uint32_t condition, uint32_t block)
        {
            if ((_node(context, condition).flags & syntax::NODE_REFERENCE) != 0)
            {
                return _reference_binding_block(checker, context, condition, block);
            }
            uint32_t bindings = syntax::child(context.tree, condition, 0);
            type_t type = _taken_value(checker, context, bindings, syntax::child(context.tree, condition, 1));
            _open_block(checker, context, block);
            if (checker->refused)
            {
                return true;
            }
            _declare_taken(checker, context, condition, bindings, type);
            bool runs = _statements(checker, context, block);
            _close_block(checker, context);
            return runs;
        }

        // How a pattern's names are declared: in the open block, as a body's are, or in a constant expression's arm
        // (R23), each a typed constant, `subject` the match's constant value and `taken` the pattern of the arm's that
        // it matched (0 when none, or the subject is no constant).
        struct _binder_t
        {
            bool constant;
            value_t subject;
            uint32_t taken;
        };

        // A binding of a constant expression's arm (R23): a typed constant, no local, checked as a body's binding is
        // (its name's case, E0201, E0614 in a method) and taken in the arm alone, through `arm_bindings`. A
        // name the ban refuses still declares, so its uses read it (V3).
        static void _declare_binding(_checker_t *checker, const _context_t &context, uint32_t binding, symbol_row_t row, const _binder_t &binder)
        {
            if (!binder.constant)
            {
                PYCO_SCRIPT_UNUSED(_declare(checker, context, binding, row, 0));
                return;
            }
            row.flags |= SYMBOL_CONSTANT_BINDING;
            symbol_t symbol = _add_symbol(checker, row);
            if (symbol._value == 0)
            {
                return;
            }
            _check_name(checker, context, binding, false);
            _member_local(checker, context, binding, row);
            _record_symbol(context, binding, symbol);
            PYCO_SCRIPT_UNUSED(_free_in_body(checker, context, binding, 0));
            if (!core::push(&checker->arm_bindings, _arm_binding_t{.symbol = symbol, .body = context.body}))
            {
                _refused(checker);
            }
        }

        // The part of a constant subject a taken case pattern's binding at `index` names (R23): a case's payload field,
        // or a result's success or error value, each the record's member past its tag (005/03 R9, 005/04 R5).
        static value_t _bound_part(_checker_t *checker, value_t subject, uint32_t index)
        {
            const constant_t &held = _constant(checker, subject);
            return core::at(&checker->model->members, static_cast<uint32_t>(held.bits) + 1 + index);
        }

        // A pattern's names (005/03 R5), each a binding of its case's payload field at its place: read-only, of the
        // field's type, declared in the open block as a local is (E0201, and E0614 in a method, with no fix), or in a
        // constant expression as a typed constant of the arm (`_declare_binding`). A `_` binds nothing. When the
        // pattern is in error (E0705, a case in error, its subject's error) each is declared in error, so its uses are
        // quiet.
        static void _bind(_checker_t *checker, const _context_t &context, uint32_t pattern, const _binder_t &binder)
        {
            if (_kind(context, pattern) == syntax::node_kind_t::alternatives)
            {
                // The first alternative's names are declared; each other's binding of one of them is that symbol, so
                // the builder writes one variable from whichever matched, and a name the first lacks (E0712's) is
                // declared in error, so its uses are quiet (005/04 R15).
                uint32_t first = syntax::child(context.tree, pattern, 0);
                _bind(checker, context, first, binder);
                core::hash_map_t<uint32_t, symbol_t> names = {.allocator = checker->allocator, .seed = checker->options->map_seed};
                bool kept = true;
                for (uint32_t index = 0; _kind(context, first) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, first) && kept; index++)
                {
                    uint32_t binding = syntax::child(context.tree, first, index);
                    symbol_t declared = _kind(context, binding) == syntax::node_kind_t::name ? core::at(&context.side->symbols, _place(context, binding)) : symbol_t{0};
                    kept = declared._value == 0 || core::insert(&names, _name(context, binding)._value, declared);
                }
                for (uint32_t alternative = 1; alternative < syntax::child_count(context.tree, pattern) && kept && !checker->refused; alternative++)
                {
                    uint32_t other = syntax::child(context.tree, pattern, alternative);
                    for (uint32_t index = 0; _kind(context, other) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, other) && kept; index++)
                    {
                        uint32_t binding = syntax::child(context.tree, other, index);
                        if (_kind(context, binding) != syntax::node_kind_t::name)
                        {
                            continue;
                        }
                        const symbol_t *declared = core::find(&names, _name(context, binding)._value);
                        if (declared)
                        {
                            _record_symbol(context, binding, *declared);
                            continue;
                        }
                        symbol_row_t row = _local_row(context, symbol_kind_t::binding, binding, binding, {.type = TYPE_ERROR, .value = {0}});
                        _declare_binding(checker, context, binding, row, binder);
                        symbol_t made = core::at(&context.side->symbols, _place(context, binding));
                        kept = made._value == 0 || core::insert(&names, _name(context, binding)._value, made);
                    }
                }
                // A constant subject matched by another alternative than the first: each name its part there.
                uint32_t taken = binder.taken;
                for (uint32_t index = 0; taken != 0 && taken != first && _kind(context, taken) == syntax::node_kind_t::case_pattern && index < syntax::child_count(context.tree, taken) && kept; index++)
                {
                    uint32_t binding = syntax::child(context.tree, taken, index);
                    const symbol_t *declared = _kind(context, binding) == syntax::node_kind_t::name ? core::find(&names, _name(context, binding)._value) : nullptr;
                    if (declared && !(_row(checker, *declared).flags & SYMBOL_ERRONEOUS))
                    {
                        _row(checker, *declared).value = _bound_part(checker, binder.subject, index);
                    }
                }
                if (!kept)
                {
                    _refused(checker);
                }
                core::destroy(&names);
                return;
            }
            uint32_t count = _kind(context, pattern) == syntax::node_kind_t::case_pattern ? syntax::child_count(context.tree, pattern) : 0;
            symbol_t found = count > 0 ? core::at(&context.side->symbols, _place(context, pattern)) : symbol_t{0};
            bool sound = found._value != 0 && _row(checker, found).kind == symbol_kind_t::enum_case && _row(checker, found).field_count == count && !(_row(checker, found).flags & SYMBOL_ERRONEOUS);
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                uint32_t binding = syntax::child(context.tree, pattern, index);
                if (_kind(context, binding) != syntax::node_kind_t::name)
                {
                    continue;
                }
                symbol_t field = sound ? symbol_t{_row(checker, found).first_field + index} : symbol_t{0};
                type_t of_result = found._value == 0 ? _result_field(checker, context, pattern, index) : TYPE_NONE; // R3
                type_t type = !same(of_result, TYPE_NONE) ? of_result : (sound ? _field_type_walked(checker, field) : TYPE_ERROR);
                bool part = binder.constant && binder.taken == pattern && !same(type, TYPE_ERROR);
                symbol_row_t row = _local_row(context, symbol_kind_t::binding, binding, binding, {.type = type, .value = part ? _bound_part(checker, binder.subject, index) : value_t{0}});
                row.target = field;
                _declare_binding(checker, context, binding, row, binder);
            }
        }

        // A condition within any parentheses around it (005/03 R7, U8: `if (e is .case(n))` is still the whole
        // condition).
        static uint32_t _unparenthesized(const _context_t &context, uint32_t node)
        {
            while (_kind(context, node) == syntax::node_kind_t::parenthesized)
            {
                node = syntax::child(context.tree, node, 0);
            }
            return node;
        }

        // `if value is .case(names) { }`, and a `while` whose whole condition is one (07), whose pattern's names exist
        // in the block (_bind).
        PYCO_SCRIPT_NOINLINE static bool _pattern_block(_checker_t *checker, const _context_t &context, uint32_t condition, uint32_t block)
        {
            uint32_t test = _unparenthesized(context, condition);
            uint32_t outer = checker->binding_test;
            checker->binding_test = test;
            _condition(checker, context, condition);
            checker->binding_test = outer;
            _open_block(checker, context, block);
            if (checker->refused)
            {
                return true;
            }
            _bind(checker, context, syntax::child(context.tree, test, 1), {.constant = false, .subject = {0}, .taken = 0});
            bool runs = _statements(checker, context, block);
            _close_block(checker, context);
            return runs;
        }

        uint32_t _open_arm(_checker_t *checker, const _context_t &context, uint32_t arm, value_t subject, uint32_t taken)
        {
            uint32_t mark = checker->arm_bindings.count;
            if (context.requires_constant)
            {
                // A constant expression's (R23), a module's or a body's: its bindings typed constants of the arm.
                _bind(checker, context, syntax::child(context.tree, arm, 0), {.constant = true, .subject = subject, .taken = subject._value != 0 ? taken : 0});
                return mark;
            }
            if (context.body == nullptr)
            {
                return mark;
            }
            _open_block(checker, context, arm);
            if (!checker->refused)
            {
                _bind(checker, context, syntax::child(context.tree, arm, 0), {.constant = false, .subject = {0}, .taken = 0});
            }
            return mark;
        }

        void _close_arm(_checker_t *checker, const _context_t &context, uint32_t mark)
        {
            if (context.requires_constant)
            {
                checker->arm_bindings.count = mark; // the arm's bindings, the innermost (R23)
                return;
            }
            if (context.body != nullptr)
            {
                _close_block(checker, context);
            }
        }

        // A `match` statement (07, 005/03 R5, R6): its subject once, then each arm's pattern and its statement or
        // block, in a block of the arm's own, so a declaration there ends with it. Its end is reached exactly when some
        // arm's is, since every match is exhaustive (E0704); one in error claims nothing, ending what follows quietly,
        // as its module's warnings are dropped.
        PYCO_SCRIPT_NOINLINE static bool _match_statement(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            _match_t match = {};
            _match_open(checker, context, node, &match, _expression(checker, context, syntax::child(context.tree, node, 0), TYPE_NONE));
            bool runs = false;
            for (uint32_t index = 1; index < count && !checker->refused; index++)
            {
                uint32_t arm = syntax::child(context.tree, node, index);
                if (_kind(context, arm) != syntax::node_kind_t::match_arm)
                {
                    match.failed = true; // an arm the parser could not read, which it reported
                    continue;
                }
                _match_pattern(checker, context, &match, index, syntax::child(context.tree, arm, 0));
                uint32_t result = syntax::child(context.tree, arm, 1);
                uint32_t mark = _open_arm(checker, context, arm, {0}, 0);
                bool block = _kind(context, result) == syntax::node_kind_t::block;
                runs = (checker->refused || (block ? _block(checker, context, result) : _statement(checker, context, result))) || runs;
                _close_arm(checker, context, mark);
            }
            bool whole = _match_close(checker, context, &match, TYPE_NONE, true, true);
            return whole && runs;
        }

        // `if`, its `else if`s and its `else` (04): a condition and its block, in turn, then the last block alone. It
        // ends what follows it when it has an `else` and every branch ends (R4); its conditions' values never count.
        PYCO_SCRIPT_NOINLINE static bool _if(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            bool otherwise = false;
            bool runs = false;
            for (uint32_t index = 0; index < count;)
            {
                uint32_t part = syntax::child(context.tree, node, index);
                if (_kind(context, part) == syntax::node_kind_t::block)
                {
                    otherwise = true;
                    runs = _block(checker, context, part) || runs;
                    index++;
                    continue;
                }
                if (index + 1 < count && _kind(context, part) == syntax::node_kind_t::binding_condition)
                {
                    runs = _binding_block(checker, context, part, syntax::child(context.tree, node, index + 1)) || runs;
                }
                else if (index + 1 < count && _kind(context, _unparenthesized(context, part)) == syntax::node_kind_t::is_test)
                {
                    runs = _pattern_block(checker, context, part, syntax::child(context.tree, node, index + 1)) || runs;
                }
                else
                {
                    _condition(checker, context, part);
                    if (index + 1 < count)
                    {
                        runs = _block(checker, context, syntax::child(context.tree, node, index + 1)) || runs;
                    }
                }
                index += 2;
            }
            return runs || !otherwise;
        }

        // A loop's label (04 "Labels"): snake_case, in a namespace of its own, never one an enclosing loop has (E0407).
        static symbol_t _label(_checker_t *checker, const _context_t &context, uint32_t loop, uint32_t label)
        {
            uint32_t token = _node(context, label).first_token;
            source::range_t range = _token_range(context, token);
            core::name_t name = {core::at(&context.tree->tokens.tokens, token).payload};
            const _body_t *body = context.body;
            for (uint32_t index = body->loops.count; index > 0; index--)
            {
                symbol_t other = core::at(&body->loops, index - 1).label;
                if (other._value != 0 && core::equal(_row(checker, other).name, name))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0407, range, _text(checker, range));
                    break;
                }
            }
            symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::label, .name = name, .module = context.module, ._place = {.file = context.file, .node = loop, .name_node = label}});
            if (symbol._value != 0)
            {
                _record_symbol(context, label, symbol);
                _check_name(checker, context, label, false);
            }
            return symbol;
        }

        static void _push_loop(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t label)
        {
            if (!core::push(&context.body->loops, {.node = node, .label = label, .defers = context.body->defers, .left = false}))
            {
                _refused(checker);
            }
        }

        // Pops the innermost loop: whether a `break` left it.
        static bool _pop_loop(const _context_t &context)
        {
            if (context.body->loops.count == 0)
            {
                return true; // its push was refused
            }
            bool left = core::at(&context.body->loops, context.body->loops.count - 1).left;
            context.body->loops.count--;
            return left;
        }

        // Whether a `while`'s condition is the literal `true`, which with none makes an endless loop (04): a constant
        // that holds `true`, or anything folded to it, makes none (R4). Parentheses change no expression.
        static bool _is_true(const _context_t &context, uint32_t node)
        {
            while (_kind(context, node) == syntax::node_kind_t::parenthesized)
            {
                node = syntax::child(context.tree, node, 0);
            }
            return _kind(context, node) == syntax::node_kind_t::boolean && syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, node).first_token)) == syntax::token_kind_t::keyword_true;
        }

        // `[label:] while [condition] { }` (04). An endless one, `while { }` or `while true { }`, ends what follows it
        // unless a `break` leaves it.
        PYCO_SCRIPT_NOINLINE static bool _while(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t index = 0;
            symbol_t label = {0};
            if (_kind(context, syntax::child(context.tree, node, 0)) == syntax::node_kind_t::label)
            {
                label = _label(checker, context, node, syntax::child(context.tree, node, 0));
                index = 1;
            }
            bool endless = true;
            uint32_t condition = index + 1 < count ? syntax::child(context.tree, node, index) : 0;
            bool pattern = condition != 0 && _kind(context, _unparenthesized(context, condition)) == syntax::node_kind_t::is_test;
            if (condition != 0 && !pattern)
            {
                _condition(checker, context, condition);
                endless = _is_true(context, condition);
            }
            endless = endless && !pattern;
            _push_loop(checker, context, node, label);
            if (pattern)
            {
                PYCO_SCRIPT_UNUSED(_pattern_block(checker, context, condition, syntax::child(context.tree, node, count - 1)));
            }
            else
            {
                _block(checker, context, syntax::child(context.tree, node, count - 1));
            }
            bool left = _pop_loop(context);
            return !endless || left;
        }

        // 04's rule for a range's two bounds, shared by a `for` range and a slice (005/06 R24). A range's bounds are of
        // the integer family, which a distinct type is not one of (005/02 R4a), nor an enum (005/03 R3: its integer is
        // by its conversion).
        type_t _integer_bounds(_checker_t *checker, const _context_t &context, uint32_t first, uint32_t last, source::range_t range, _operand_t *bounds)
        {
            _side_t left = {.operand = _expression(checker, context, first, TYPE_NONE), .node = first, .range = _range(context, first)};
            _side_t right = {.operand = _expression(checker, context, last, TYPE_NONE), .node = last, .range = _range(context, last)};
            if (same(left.operand.type, TYPE_ERROR) || same(right.operand.type, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            const type_table_t *types = &checker->model->types;
            bool integers = (is_integer(types, operand_representation(types, left.operand.type)) && same(operand_representation(types, left.operand.type), left.operand.type)) || same(left.operand.type, TYPE_UNTYPED_INTEGER);
            integers = integers && ((is_integer(types, operand_representation(types, right.operand.type)) && same(operand_representation(types, right.operand.type), right.operand.type)) || same(right.operand.type, TYPE_UNTYPED_INTEGER));
            if (!integers)
            {
                diagnostics::report(checker->diagnostics, code_t::e0409, range);
                return TYPE_ERROR;
            }
            bool left_untyped = is_untyped(types, left.operand.type);
            bool right_untyped = is_untyped(types, right.operand.type);
            if (!left_untyped && !right_untyped && !same(left.operand.type, right.operand.type))
            {
                _different_types(checker, left, right, range);
                return TYPE_ERROR;
            }
            type_t type = left_untyped ? (right_untyped ? TYPE_INT32 : right.operand.type) : left.operand.type;
            if (_adapt(checker, context, first, left.range, &left.operand, type) != _adapted_t::adapted || _adapt(checker, context, last, right.range, &right.operand, type) != _adapted_t::adapted)
            {
                return TYPE_ERROR;
            }
            bounds[0] = left.operand;
            bounds[1] = right.operand;
            return type;
        }

        // A `for` range's bounds (04 "for"), by `_integer_bounds`, and its `by` step (09, 005/06 R13): of the bounds'
        // type, an untyped constant adapting to it; E0301 for a step of another type, E0908 for a constant zero, and
        // E0304 for a negative constant on unsigned bounds, its note saying how to count down, since an unsigned range
        // does not.
        PYCO_SCRIPT_NOINLINE static type_t _range_type(_checker_t *checker, const _context_t &context, uint32_t range)
        {
            _operand_t bounds[2] = {};
            type_t type = _integer_bounds(checker, context, syntax::child(context.tree, range, 0), syntax::child(context.tree, range, 1), _range(context, range), bounds);
            bool stepped = syntax::child_count(context.tree, range) > 2;
            if (stepped)
            {
                uint32_t step = syntax::child(context.tree, range, 2);
                _operand_t by = _expression(checker, context, step, same(type, TYPE_ERROR) ? TYPE_NONE : type);
                if (same(type, TYPE_ERROR) || same(by.type, TYPE_ERROR))
                {
                    return TYPE_ERROR;
                }
                const type_table_t *types = &checker->model->types;
                if (same(by.type, TYPE_UNTYPED_INTEGER) && by.value._value != 0 && !is_signed(types, type) && _constant(checker, by.value).integer.negative)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0304, _range(context, step));
                    diagnostics::note(checker->diagnostics, core::text("an unsigned range does not count down: count a signed range down instead"));
                    return TYPE_ERROR;
                }
                _adapted_t adapted = _adapt(checker, context, step, _range(context, step), &by, type);
                if (adapted == _adapted_t::failed)
                {
                    return TYPE_ERROR;
                }
                if (adapted == _adapted_t::mismatch || !same(by.type, type))
                {
                    _side_t bound = {.operand = bounds[0], .node = syntax::child(context.tree, range, 0), .range = _range(context, syntax::child(context.tree, range, 0))};
                    _side_t side = {.operand = by, .node = step, .range = _range(context, step)};
                    _different_types(checker, bound, side, _range(context, range));
                    return TYPE_ERROR;
                }
                if (by.value._value != 0 && _constant(checker, by.value).bits == 0)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0908, _range(context, step));
                    return TYPE_ERROR;
                }
            }
            if (same(type, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            _record(context, range, type, {0});
            return type;
        }

        // The variable a fixed walk's subject starts at: a postfix's base, a name's or `this`'s; 0 for anything else,
        // whose walk is copied as before (005/06 R6, AQ188).
        static symbol_t _walk_root(_checker_t *checker, const _context_t &context, uint32_t subject)
        {
            uint32_t base = subject;
            if (_property_before(checker, context, subject, _kind(context, subject) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, subject) : 0) != 0)
            {
                return {0}; // a value of the host's (20)
            }
            while (_kind(context, base) == syntax::node_kind_t::postfix)
            {
                base = syntax::child(context.tree, base, 0);
            }
            symbol_t root = _base_variable(checker, context, base);
            symbol_kind_t kind = root._value != 0 ? _row(checker, root).kind : symbol_kind_t::none;
            return kind == symbol_kind_t::local || kind == symbol_kind_t::parameter || kind == symbol_kind_t::loop_variable || kind == symbol_kind_t::binding || kind == symbol_kind_t::capture ? root : symbol_t{0};
        }

        // The module's constant a reference loop's subject starts at (09, AQ253): a constant's own name, or a module's
        // exported one (`shapes.ORIGIN`), before any field or element of it; 0 for anything else. A constant names a
        // place, read in place, which can't be assigned.
        static symbol_t _constant_root(_checker_t *checker, const _context_t &context, uint32_t subject)
        {
            symbol_t module = {0};
            symbol_t root = {0};
            if (_kind(context, subject) == syntax::node_kind_t::postfix && _is_qualified(checker, context, subject, &module))
            {
                root = _meaning(checker, _export(checker, context, subject, module, false));
            }
            else
            {
                uint32_t base = subject;
                while (_kind(context, base) == syntax::node_kind_t::postfix)
                {
                    base = syntax::child(context.tree, base, 0);
                }
                root = _base_variable(checker, context, base);
            }
            return root._value != 0 && _row(checker, root).kind == symbol_kind_t::constant ? root : symbol_t{0};
        }

        // Whether a reference loop's subject is a place (09, E0909): a variable or a module's constant, or a field or
        // an element of one, each suffix a field's plain selector or an index.
        static bool _reference_subject(_checker_t *checker, const _context_t &context, uint32_t subject)
        {
            uint32_t end = _kind(context, subject) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, subject) : 0;
            if (path_name(context.tree, subject, end) == 0)
            {
                return false;
            }
            return _walk_root(checker, context, subject)._value != 0 || _constant_root(checker, context, subject)._value != 0;
        }

        // A write of the path `node` names or starts with, from `variable`, whichever form writes it: an assignment's
        // target, a `&mutable` argument, a `&mutable` loop's or binding's collection, or the receiver of a method that
        // writes it. Its path is checked already. Every by-value walk of a fixed array from the variable is then no
        // walk in place (AQ188), and each open hold is told (`_loop_write`).
        void _wrote_in_place(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t variable)
        {
            _loop_write(checker, context, node, true);
            for (uint32_t index = 0; index < checker->current->fixed_walks.count; index++)
            {
                _fixed_walk_t &walk = checker->current->fixed_walks.data[index];
                walk.written = walk.written || walk.root._value == variable._value;
            }
        }

        // What a reference loop's collection or a reference binding's map (`subject`, the binding's whole index) must
        // be (09, R20): a place, since a temporary has none to hold (E0909); and for `&mutable`, which writes it,
        // assignable as a mutable method's receiver is (E0915), its variable then written in place for any by-value
        // walk of it around the loop (AQ188, AQ211). Both are reported `at` the collection or the map, never at the
        // binding's index (AQ259).
        static void _held_place(_checker_t *checker, const _context_t &context, uint32_t subject, source::range_t at, bool writable)
        {
            uint32_t property = _property_before(checker, context, subject, _kind(context, subject) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, subject) : 0);
            if (property != 0)
            {
                // A value its host gave (20): read where it stands for the whole of the block, and never lent to it.
                if (writable)
                {
                    _property_lent(checker, context, subject, property, at);
                }
                return;
            }
            if (!_reference_subject(checker, context, subject))
            {
                diagnostics::report(checker->diagnostics, code_t::e0909, at);
            }
            if (!writable)
            {
                return;
            }
            symbol_t written = _walk_root(checker, context, subject);
            uint32_t base = subject;
            while (_kind(context, base) == syntax::node_kind_t::postfix)
            {
                base = syntax::child(context.tree, base, 0);
            }
            bool assignable = false;
            if (written._value != 0 && _kind(context, base) == syntax::node_kind_t::receiver)
            {
                assignable = (_row(checker, {written._value - 1}).flags & SYMBOL_MUTABLE) != 0; // `this` in a mutable method
            }
            else if (written._value != 0)
            {
                const symbol_row_t &written_row = _row(checker, written);
                assignable = written_row.kind == symbol_kind_t::local || (written_row.kind == symbol_kind_t::parameter && written_row.mode == parameter_mode_t::mutable_reference);
            }
            if ((written._value != 0 && !assignable) || (written._value == 0 && _constant_root(checker, context, subject)._value != 0))
            {
                // A constant names a place that can't be assigned (09, AQ253): E0915 at it, as at a `&` parameter; a
                // capture's write is E1201 (R9).
                if (!_capture_written(checker, written, at))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0915, at);
                }
            }
            else if (written._value != 0)
            {
                _wrote_in_place(checker, context, subject, written);
            }
        }

        // `if &name := map[key] { }` and `if &mutable name := map[key] { }` (09, 07 R20), its `else if` too: the
        // present key's value bound where the map holds it, one lookup and no copy, in the block alone; the `else` runs
        // when the key is absent. The value must be a map's index (E0916 otherwise), its map a place (E0909) and, for
        // `&mutable`, assignable (E0915), as a reference loop's collection; the block holds the map as such a loop
        // holds it (E1101). A `&` binding is read-only as a `&` loop's variable is (E0408), and a `&mutable` one the
        // value itself, written through.
        PYCO_SCRIPT_NOINLINE static bool _reference_binding_block(_checker_t *checker, const _context_t &context, uint32_t condition, uint32_t block)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t bindings = syntax::child(context.tree, condition, 0);
            uint32_t value = syntax::child(context.tree, condition, 1);
            bool writable = (_node(context, condition).flags & syntax::NODE_MUTABLE) != 0;
            checker->current->in_place = value;
            _operand_t operand = _expression(checker, context, value, TYPE_NONE);
            uint32_t count = _kind(context, value) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, value) : 0;
            uint32_t last = count > 1 ? syntax::child(context.tree, value, count - 1) : 0;
            bool indexed = last != 0 && _kind(context, last) == syntax::node_kind_t::bracket && is_map(types, core::at(&context.side->types, _place(context, last)));
            type_t type = TYPE_ERROR;
            if (!same(operand.type, TYPE_ERROR) && !indexed)
            {
                diagnostics::report(checker->diagnostics, code_t::e0916, _range(context, value));
            }
            else if (indexed)
            {
                type = map_value(types, core::at(&context.side->types, _place(context, last)));
                // The map is the value less its last index: `scores`, `make()` or `this.counts` (AQ259).
                source::range_t map = _span(_range(context, syntax::child(context.tree, value, 0)), _range(context, syntax::child(context.tree, value, count - 2)));
                _held_place(checker, context, value, map, writable);
            }
            // The block holds the map's path, the index's own step taken off, pushed after the value's own use.
            uint32_t holds = checker->current->loop_holds.count;
            uint32_t hold_steps = checker->current->loop_steps.count;
            if (indexed)
            {
                uint32_t spanned = 0;
                symbol_t held = _use_path(checker, context, value, &checker->current->loop_steps, &spanned);
                if (held._value != 0 && spanned == count - 1)
                {
                    checker->current->loop_steps.count--;
                    if (!core::push(&checker->current->loop_holds, _loop_hold_t{.variable = held, .first_step = hold_steps, .step_count = checker->current->loop_steps.count - hold_steps, .subject = value, .element = {0}, .binding = true, .writes_only = false}))
                    {
                        _refused(checker);
                    }
                }
                else
                {
                    checker->current->loop_steps.count = hold_steps;
                }
            }
            _open_block(checker, context, block);
            bool runs = true;
            if (!checker->refused)
            {
                uint32_t name_node = syntax::child(context.tree, bindings, 0);
                if (_kind(context, name_node) == syntax::node_kind_t::name)
                {
                    uint32_t define = _node(context, bindings).last_token + 1;
                    _declare(checker, context, name_node, _local_row(context, writable ? symbol_kind_t::local : symbol_kind_t::loop_variable, condition, name_node, {.type = type, .value = {0}}), define);
                    symbol_t declared = _lookup(checker, context, _name(context, name_node));
                    if (writable && declared._value != 0 && !checker->refused)
                    {
                        // Its writes change the map (09), so they are uses of it (02's W0202), as a loop's element's.
                        _row(checker, declared).flags |= SYMBOL_ELEMENT;
                    }
                    if (checker->current->loop_holds.count > holds)
                    {
                        checker->current->loop_holds.data[checker->current->loop_holds.count - 1].element = declared;
                    }
                }
                runs = _statements(checker, context, block);
            }
            _close_block(checker, context);
            checker->current->loop_holds.count = holds;
            checker->current->loop_steps.count = hold_steps;
            return runs;
        }

        // What a `for` walks: a range, a string's characters (10, 005/05), or a collection, 09's.
        static type_t _iterable(_checker_t *checker, const _context_t &context, uint32_t iterable)
        {
            switch (_kind(context, iterable))
            {
            case syntax::node_kind_t::error:
                return TYPE_ERROR; // reported by the parser, such as E0410's `..`
            case syntax::node_kind_t::range:
                return _range_type(checker, context, iterable);
            default:
            {
                _operand_t operand = _results_or_value(checker, context, iterable, TYPE_NONE);
                if (is_string(&checker->model->types, operand.type) || is_array(&checker->model->types, operand.type) || is_fixed(&checker->model->types, operand.type) ||
                    is_map(&checker->model->types, operand.type) || is_span(&checker->model->types, operand.type))
                {
                    return operand.type;
                }
                // Nothing else is iterable (09): E0907.
                if (!same(operand.type, TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0907, _range(context, iterable));
                    PYCO_SCRIPT_UNUSED(_distinct_conversion_note(checker, operand.type, _text(checker, _range(context, iterable)))); // R39
                }
                return TYPE_ERROR;
            }
            }
        }

        // `[label:] for name in first ..< last { }` (04): its variable a read-only local of the bounds' type, new for
        // each iteration and visible in the body only; over a string, each code point an `int`, and with two names its
        // byte offset first, an `int` too (10, 005/05); over an array, each element, and with two names its position
        // first (09, 005/06). Over a range, `&` is E0909 and a second name E0917 (AQ504).
        PYCO_SCRIPT_NOINLINE static bool _for(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t index = 0;
            symbol_t label = {0};
            if (_kind(context, syntax::child(context.tree, node, 0)) == syntax::node_kind_t::label)
            {
                label = _label(checker, context, node, syntax::child(context.tree, node, 0));
                index = 1;
            }
            uint32_t bindings = syntax::child(context.tree, node, index);
            uint32_t block = syntax::child(context.tree, node, count - 1);
            uint32_t names = syntax::child_count(context.tree, bindings);
            checker->current->in_place = (_node(context, node).flags & syntax::NODE_REFERENCE) != 0 ? syntax::child(context.tree, node, index + 1) : 0;
            type_t type = _iterable(checker, context, syntax::child(context.tree, node, index + 1));
            bool text = is_string(&checker->model->types, type);
            // A fixed array iterates as an array does (09, 005/06 R6), and so does a span (11, 005/07 R11).
            bool fixed = is_fixed(&checker->model->types, type);
            bool span = is_span(&checker->model->types, type);
            bool array = is_array(&checker->model->types, type) || fixed || span;
            // A map iterates as a collection (09, 005/07): its values, or with two names its keys and its values, in
            // insertion order, and with `&` or `&mutable` before the value by reference, as an array's elements.
            bool map = is_map(&checker->model->types, type);
            bool collection = array || map;
            bool reference = (_node(context, node).flags & syntax::NODE_REFERENCE) != 0;
            if (text && reference)
            {
                // A string can't be changed, so its characters have no reference form (10, 005/05 R18): E1006 at the
                // `&`, whose machine fix drops it and any `mutable` after it.
                uint32_t last = _node(context, bindings).last_token;
                uint32_t ampersand = _node(context, node).first_token;
                while (ampersand < last && syntax::kind(core::at(&context.tree->tokens.tokens, ampersand)) != syntax::token_kind_t::ampersand)
                {
                    ampersand++;
                }
                uint32_t after = ampersand + 1;
                after += syntax::kind(core::at(&context.tree->tokens.tokens, after)) == syntax::token_kind_t::keyword_mutable ? 1 : 0;
                source::range_t at = _token_range(context, ampersand);
                diagnostics::report(checker->diagnostics, code_t::e1006, at);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("drop the `&`"));
                diagnostics::edit(checker->diagnostics, {.start = at.start, .end = _token_range(context, after).start}, core::text(""));
            }
            uint32_t subject = syntax::child(context.tree, node, index + 1);
            bool counted = !text && !collection && !same(type, TYPE_ERROR);
            if (counted && reference)
            {
                // A range's values are made as it counts and live nowhere, so there is no place to refer to (09,
                // AQ504): E0909, as for any other subject that is not a variable, or a field or element of one.
                diagnostics::report(checker->diagnostics, code_t::e0909, _range(context, subject));
            }
            if (counted && names == 2)
            {
                // A range's value is its own position (09, AQ504): E0917 at the first name, whose machine fix drops
                // it and its comma.
                uint32_t first = syntax::child(context.tree, bindings, 0);
                source::range_t at = _range(context, first);
                diagnostics::report(checker->diagnostics, code_t::e0917, at);
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("drop the first name"));
                diagnostics::edit(checker->diagnostics, {.start = at.start, .end = _range(context, syntax::child(context.tree, bindings, 1)).start}, core::text(""));
            }
            if (collection && reference)
            {
                bool writable = (_node(context, node).flags & syntax::NODE_MUTABLE) != 0;
                _held_place(checker, context, subject, _range(context, subject), writable);
                if (!writable)
                {
                    _loop_write(checker, context, subject, false);
                }
            }
            // A by-value walk of a fixed array from a variable is watched for writes of that variable in place: with
            // none, the loop walks the array where it is (005/06 R6, AQ188).
            symbol_t root = fixed && !reference ? _walk_root(checker, context, subject) : symbol_t{0};
            uint32_t walk = checker->current->fixed_walks.count;
            if (root._value != 0 && !core::push(&checker->current->fixed_walks, _fixed_walk_t{.root = root, .written = false}))
            {
                _refused(checker);
            }
            // A reference loop holds its subject's path while its body runs (E1101), pushed after the subject's own
            // use; a by-value loop over a span holds it against writes alone, since a span has no storage to share and
            // the walk is in place (07 R24).
            uint32_t holds = checker->current->loop_holds.count;
            uint32_t hold_steps = checker->current->loop_steps.count;
            if (collection && (reference || span))
            {
                uint32_t spanned = 0;
                symbol_t held = _use_path(checker, context, subject, &checker->current->loop_steps, &spanned);
                bool property = _property_before(checker, context, subject, _kind(context, subject) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, subject) : 0) != 0;
                held = property ? symbol_t{0} : held; // a value of its own, which no write in the block reaches (20)
                if (held._value != 0 && !core::push(&checker->current->loop_holds, _loop_hold_t{.variable = held, .first_step = hold_steps, .step_count = checker->current->loop_steps.count - hold_steps, .subject = subject, .element = {0}, .binding = false, .writes_only = !reference}))
                {
                    _refused(checker);
                }
                if (held._value == 0)
                {
                    checker->current->loop_steps.count = hold_steps;
                }
            }
            _push_loop(checker, context, node, label);
            _open_block(checker, context, block);
            if (!checker->refused)
            {
                for (uint32_t binding = 0; binding < names; binding++)
                {
                    uint32_t name_node = syntax::child(context.tree, bindings, binding);
                    if (_kind(context, name_node) == syntax::node_kind_t::name)
                    {
                        // Over an array (09, 005/06 R6): each element a copy of its type, and with two names its
                        // position first, an `int`; both read-only.
                        type_t element = fixed ? fixed_element(&checker->model->types, type) : span ? span_element(&checker->model->types, type) : array ? array_element(&checker->model->types, type) : map ? map_value(&checker->model->types, type) : TYPE_NONE;
                        type_t position = map ? map_key(&checker->model->types, type) : TYPE_INT32;
                        type_t own = text ? TYPE_INT32 : collection ? (names == 2 && binding == 0 ? position : element) : (names == 1 ? type : TYPE_ERROR);
                        // A `&mutable` loop's element is the element itself, written through (09); its loop is 06-3's,
                        // but its body is checked as one, so its writes are no E0408. Over a range, already E0909, its
                        // value is checked as written too, so its writes are no second error (AQ504).
                        bool mutable_value = (_node(context, node).flags & syntax::NODE_MUTABLE) != 0 && binding + 1 == names;
                        bool written = collection && mutable_value;
                        bool declared_written = written || (counted && reference && mutable_value);
                        _declare(checker, context, name_node, _local_row(context, declared_written ? symbol_kind_t::local : symbol_kind_t::loop_variable, node, name_node, {.type = own, .value = {0}}), 0);
                        if (written && !checker->refused)
                        {
                            // Its writes, whole or through a path, change the collection (09), so they are uses of it
                            // (02's W0202, AQ229).
                            _row(checker, _lookup(checker, context, _name(context, name_node))).flags |= SYMBOL_ELEMENT;
                        }
                        if (collection && reference && binding + 1 == names && checker->current->loop_holds.count > holds)
                        {
                            checker->current->loop_holds.data[checker->current->loop_holds.count - 1].element = _lookup(checker, context, _name(context, name_node));
                        }
                    }
                }
                _statements(checker, context, block);
            }
            _close_block(checker, context);
            _pop_loop(context);
            checker->current->loop_holds.count = holds;
            checker->current->loop_steps.count = hold_steps;
            if (root._value != 0 && checker->current->fixed_walks.count > walk)
            {
                if (!checker->current->fixed_walks.data[walk].written)
                {
                    _record_resolution(context, node, resolution_t::fixed_walk_in_place);
                }
                checker->current->fixed_walks.count = walk;
            }
            return true; // its range may be empty
        }

        // E0411's loop, read as the parser keeps it: its init declared in a scope around a `while condition` whose body
        // ends with its step (04).
        PYCO_SCRIPT_NOINLINE static bool _c_style_for(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t index = 0;
            symbol_t label = {0};
            if (_kind(context, syntax::child(context.tree, node, 0)) == syntax::node_kind_t::label)
            {
                label = _label(checker, context, node, syntax::child(context.tree, node, 0));
                index = 1;
            }
            if (count < index + 4)
            {
                return false; // the parser kept less than a loop: init, condition, step and block; quiet (K4)
            }
            _open_block(checker, context, node);
            if (checker->refused)
            {
                return true;
            }
            _at_statement(context, index);
            _statement(checker, context, syntax::child(context.tree, node, index));
            _at_statement(context, index + 1);
            _condition(checker, context, syntax::child(context.tree, node, index + 1));
            _push_loop(checker, context, node, label);
            _block(checker, context, syntax::child(context.tree, node, count - 1));
            _pop_loop(context);
            _at_statement(context, index + 2);
            _statement(checker, context, syntax::child(context.tree, node, index + 2));
            _close_block(checker, context);
            return true; // it has a condition
        }

        // `break` and `continue` (04): the innermost loop, or the one their label names (E0406), from no further than
        // the deferred block around them (E0416); outside every loop, E0405. A `break` that may leave its loop leaves
        // it, so an endless one ends nothing: one in error never runs, and is held to nothing more.
        PYCO_SCRIPT_NOINLINE static void _jump(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            _body_t *body = context.body;
            source::range_t keyword = _token_range(context, _node(context, node).first_token);
            _loop_t *target = nullptr;
            if (syntax::child_count(context.tree, node) > 0)
            {
                uint32_t label = syntax::child(context.tree, node, 0);
                core::name_t name = _name(context, label);
                for (uint32_t index = body->loops.count; index > 0 && !target; index--)
                {
                    _loop_t &loop = core::at(&body->loops, index - 1);
                    target = loop.label._value != 0 && core::equal(_row(checker, loop.label).name, name) ? &loop : nullptr;
                }
                if (!target)
                {
                    source::range_t range = _range(context, label);
                    diagnostics::report(checker->diagnostics, code_t::e0406, range, _text(checker, range));
                    return;
                }
                _record_symbol(context, label, target->label);
                _use(checker, target->label);
            }
            else if (body->loops.count > 0)
            {
                target = &core::at(&body->loops, body->loops.count - 1);
            }
            if (!target)
            {
                diagnostics::report(checker->diagnostics, code_t::e0405, keyword, _text(checker, keyword));
                return;
            }
            if (body->defers > target->defers)
            {
                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));
                return;
            }
            target->left = target->left || _kind(context, node) == syntax::node_kind_t::break_statement;
        }

        // Each value of a `return` that can't be one, checked for its own errors; `expected` is TYPE_ERROR where the
        // function's result is in error, so that a `none` is not blamed for having no type (AQ570), else TYPE_NONE.
        static void _unwanted(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected)
        {
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node); index++)
            {
                _results_or_value(checker, context, syntax::child(context.tree, node, index), expected);
            }
        }

        // `return` (05 "Returns"): a value for each result (E0502, E0503, E0504), each of its type (E0316), an untyped
        // one taking it; or one call whose result list is the function's, forwarded. It never leaves a deferred block
        // (E0416), and one that would is held to nothing more: removing it, E0416's one remedy, takes its count and
        // its types with it, so only its values' own errors stand. A result in error says nothing of how many values it
        // takes, since a result type's success may be several (08's `(layout, int) or parse_error`), so only the
        // values' own errors stand then too.
        PYCO_SCRIPT_NOINLINE static void _return(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            const type_table_t *types = &checker->model->types;
            source::range_t keyword = _token_range(context, _node(context, node).first_token);
            if (context.body->defers > 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));
                _unwanted(checker, context, node, TYPE_NONE);
                return;
            }
            type_t signature = _row(checker, context.body->function).type;
            uint32_t count = syntax::child_count(context.tree, node);
            if (same(signature, TYPE_ERROR))
            {
                _unwanted(checker, context, node, TYPE_ERROR);
                return;
            }
            type_t result = result_type(types, signature);
            // A result of several success values counts its `return`'s values against those (R4's E0504), and they wrap
            // into its `ok` together, the return node recorded as the wrapping.
            type_t whole = result;
            bool wrapped = is_result(types, result) && _is_results(checker, result_success(types, result));
            result = wrapped ? result_success(types, result) : result;
            bool several = _is_results(checker, result);
            uint32_t wanted = several ? result_count(types, result) : 1;
            if (count == 0)
            {
                if (wanted > 0)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0502, keyword);
                }
                return;
            }
            if (same(result, TYPE_ERROR))
            {
                _unwanted(checker, context, node, TYPE_ERROR);
                return;
            }
            if (wanted == 0)
            {
                _unwanted(checker, context, node, TYPE_NONE);
                diagnostics::report(checker->diagnostics, code_t::e0503, _span(_range(context, syntax::child(context.tree, node, 0)), _range(context, syntax::child(context.tree, node, count - 1))));
                return;
            }
            if (count == 1 && wanted > 1)
            {
                uint32_t value = syntax::child(context.tree, node, 0);
                _operand_t operand = _results_or_value(checker, context, value, TYPE_NONE);
                if (same(operand.type, TYPE_ERROR) || same(operand.type, whole))
                {
                    return; // in error, or the whole result forwarded
                }
                if (wrapped && same(operand.type, result))
                {
                    _record_wrap(checker, context, node, result); // a call's success values, wrapped
                    return;
                }
                if (!_is_results(checker, operand.type) || result_count(types, operand.type) != wanted)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0504, _range(context, node));
                    return;
                }
                diagnostics::report(checker->diagnostics, code_t::e0316, _range(context, value));
                return;
            }
            if (count != wanted)
            {
                _unwanted(checker, context, node, TYPE_NONE);
                diagnostics::report(checker->diagnostics, code_t::e0504, _range(context, node));
                return;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t value = syntax::child(context.tree, node, index);
                type_t type = several ? result_at(types, result, index) : result;
                _operand_t returned = _expression(checker, context, value, type);
                // A function value returned is E1103 before any other code (12, plans/006-abstraction 01 R10).
                if (!_escapes(checker, context, value, &returned, "returned"))
                {
                    _given(checker, context, value, returned, type);
                }
            }
            if (wrapped)
            {
                _record_wrap(checker, context, node, result);
            }
        }

        // `fail error` (08, 005/04 R4): the function returns a result (E0809 otherwise, at `fail`), its error of the
        // result's error type, an untyped constant taking it (E0316), never from a deferred block (E0416). It ends the
        // code after it, as `return` does.
        PYCO_SCRIPT_NOINLINE static void _fail(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            const type_table_t *types = &checker->model->types;
            source::range_t keyword = _token_range(context, _node(context, node).first_token);
            uint32_t error = syntax::child(context.tree, node, 0);
            if (context.body->defers > 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0416, keyword, _text(checker, keyword));
                _expression(checker, context, error, TYPE_NONE);
                return;
            }
            type_t signature = _row(checker, context.body->function).type;
            type_t result = same(signature, TYPE_ERROR) ? TYPE_ERROR : result_type(types, signature);
            if (same(result, TYPE_ERROR))
            {
                _expression(checker, context, error, TYPE_NONE);
                return;
            }
            if (!is_result(types, result))
            {
                diagnostics::report(checker->diagnostics, code_t::e0809, keyword);
                _expression(checker, context, error, TYPE_NONE);
                return;
            }
            type_t wanted = result_error(types, result);
            _given(checker, context, error, _expression(checker, context, error, wanted), wanted);
        }

        // `defer { }` (04): its block a scope of its own, which a jump may not leave (E0416).
        PYCO_SCRIPT_NOINLINE static void _defer(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            context.body->defers++;
            _block(checker, context, syntax::child(context.tree, node, 0));
            context.body->defers--;
        }

        // `names := value else { }`, the `else` guard (08): the value, then the block, where the names are not yet
        // visible, which may not reach its end (E0807 at its `}`, by 003/05's flow), and then the names, visible to
        // the end of the enclosing block. The code after it runs, on the value's path.
        PYCO_SCRIPT_NOINLINE static void _guard(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t declaration = syntax::child(context.tree, node, 0);
            uint32_t bindings = syntax::child(context.tree, declaration, 0);
            type_t type = _taken_value(checker, context, bindings, syntax::child(context.tree, syntax::child(context.tree, declaration, 1), 0));
            uint32_t block = syntax::child(context.tree, node, 1);
            if (_block(checker, context, block))
            {
                diagnostics::report(checker->diagnostics, code_t::e0807, _token_range(context, _node(context, block).last_token));
            }
            _declare_taken(checker, context, node, bindings, type);
        }

        // One statement, checked: whether the code after it can run. `return`, `break` and `continue` end it, as do an
        // `if` and an endless `while` that end, and a block that does; nothing else does (04, 05 R4). A `match`, M4's,
        // may end it, and a statement the parser could not read may have, so neither makes the code after it a
        // mistake: what can't be judged claims nothing (V3).
        static bool _statement_form(_checker_t *checker, const _context_t &context, uint32_t node);

        static bool _statement(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            if (_ended(checker))
            {
                return true;
            }
            _at_t at = checker->at; // where a need met inside stands (006/04 R15)
            checker->at = {.file = context.file, .node = node, .level = _node(context, node).level};
            bool kept = _statement_form(checker, context, node);
            checker->at = at;
            return kept;
        }

        static bool _statement_form(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            switch (_kind(context, node))
            {
            case syntax::node_kind_t::declaration:
                _declaration(checker, context, node);
                break;
            case syntax::node_kind_t::typed_declaration:
                _typed_declaration(checker, context, node);
                break;
            case syntax::node_kind_t::definition:
            case syntax::node_kind_t::typed_definition:
                _local_constant(checker, context, node);
                break;
            case syntax::node_kind_t::function_definition:
            case syntax::node_kind_t::method_definition:
            case syntax::node_kind_t::struct_definition:
            case syntax::node_kind_t::enum_definition:
            case syntax::node_kind_t::interface_definition:
            case syntax::node_kind_t::distinct_definition:
                _misplaced(checker, context, node);
                break;
            case syntax::node_kind_t::assignment:
                _assignment(checker, context, node);
                break;
            case syntax::node_kind_t::compound_assignment:
                _compound_assignment(checker, context, node);
                break;
            case syntax::node_kind_t::increment:
                _increment(checker, context, node);
                break;
            case syntax::node_kind_t::expression_statement:
                if (_kind(context, syntax::child(context.tree, node, 0)) == syntax::node_kind_t::match)
                {
                    return _match_statement(checker, context, syntax::child(context.tree, node, 0));
                }
                _expression_statement(checker, context, node);
                return true;
            case syntax::node_kind_t::if_statement:
                return _if(checker, context, node);
            case syntax::node_kind_t::while_statement:
                return _while(checker, context, node);
            case syntax::node_kind_t::for_statement:
                return _for(checker, context, node);
            case syntax::node_kind_t::c_style_for:
                return _c_style_for(checker, context, node);
            case syntax::node_kind_t::break_statement:
            case syntax::node_kind_t::continue_statement:
                _jump(checker, context, node);
                return false;
            case syntax::node_kind_t::return_statement:
                _return(checker, context, node);
                return false;
            case syntax::node_kind_t::defer_statement:
                _defer(checker, context, node);
                break;
            case syntax::node_kind_t::block:
                return _block(checker, context, node);
            case syntax::node_kind_t::guard_declaration:
                _guard(checker, context, node);
                break;
            case syntax::node_kind_t::fail_statement:
                _fail(checker, context, node);
                return false;
            default:
                return false; // an error node, which the parser reported (K4)
            }
            return true;
        }

        // ---- bodies -------------------------------------------------------------------------------------------------

        // E0501 at a body's closing `}` (05 "Returns") when the function has results and the end of its body can be
        // reached: by reachability, so code after a `return` is W0401's, not this. A result in error was reported
        // where it is written.
        static void _falls_off(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t block)
        {
            const type_table_t *types = &checker->model->types;
            type_t result = result_type(types, _row(checker, function).type);
            bool several = _is_results(checker, result);
            bool quiet = same(result, TYPE_ERROR) || (several && result_count(types, result) == 0);
            for (uint32_t index = 0; several && index < result_count(types, result) && !quiet; index++)
            {
                quiet = same(result_at(types, result, index), TYPE_ERROR);
            }
            if (quiet)
            {
                return;
            }
            diagnostics::report(checker->diagnostics, code_t::e0501, _token_range(context, _node(context, block).last_token));
        }

        // A function's body: its parameters in its own scope, visible everywhere in it (02), then its block, every use
        // in it the function's.
        // The body state at `depth` (006/01 R8, 006/04 R14), made once and reused, emptied for a body of `function`
        // inside `parent` (null for a function's own body) at the cost of what it last held, not of its capacity, so
        // one large body costs the bodies after it nothing (003-05-2's AL2 sweep); null when it could not be made.
        _body_t *_body_at(_checker_t *checker, uint32_t depth, symbol_t function, _body_t *parent)
        {
            if (depth > 0 && depth - 1 == checker->bodies.count)
            {
                _body_t *made = static_cast<_body_t *>(core::allocate(checker->allocator, sizeof(_body_t), alignof(_body_t)));
                uint64_t seed = checker->body.names.seed;
                const allocator_t *allocator = checker->allocator;
                if (made == nullptr)
                {
                    _refused(checker);
                    return nullptr;
                }
                *made = {.function = {0},
                         .depth = depth,
                         .parent = nullptr,
                         .in_constant = false,
                         .names = {.allocator = allocator, .seed = seed},
                         .declared = {.allocator = allocator},
                         .blocks = {.allocator = allocator},
                         .loops = {.allocator = allocator},
                         .fixed_walks = {.allocator = allocator},
                         .loop_holds = {.allocator = allocator},
                         .loop_steps = {.allocator = allocator},
                         .path_checked = 0,
                         .defers = 0,
                         .undefined = {.allocator = allocator, .seed = seed},
                         .dead = false,
                         .set_alone = 0,
                         .writing_target = false,
                         .map_insert = false,
                         .indexed = {.allocator = allocator, .seed = seed},
                         .declarations = {.allocator = allocator, .seed = seed},
                         .captures = {.allocator = allocator}};
                if (!core::push(&checker->bodies, made))
                {
                    core::free(checker->allocator, made, sizeof(_body_t), alignof(_body_t));
                    _refused(checker);
                    return nullptr;
                }
            }
            _body_t *body = depth == 0 ? &checker->body : checker->bodies.data[depth - 1];
            core::reset(&body->names);
            core::clear(&body->declared);
            core::clear(&body->blocks);
            core::clear(&body->loops);
            core::clear(&body->fixed_walks);
            core::clear(&body->loop_holds);
            core::clear(&body->loop_steps);
            core::reset(&body->undefined);
            core::reset(&body->indexed);
            core::reset(&body->declarations);
            core::clear(&body->captures);
            body->defers = 0;
            body->dead = false;
            body->writing_target = false;
            body->map_insert = false;
            body->span_argument = 0;
            body->in_place = 0;
            body->index_wrote = 0;
            body->path_checked = 0;
            body->function = function;
            body->parent = parent;
            body->in_constant = false;
            return body;
        }

        // A function's body. A check opened while another's waits on a constant (006/04 R14: a body node visited by
        // the constants' walk) takes the state past the waiting one's innermost, and the checker's state a body's check
        // sets is kept and given back, so the waiting check goes on as it was.
        // A body's check that reported an error since `errors`, noted for the runs (R1): a closure holding the function
        // is in error.
        static void _body_errors_noted(_checker_t *checker, symbol_t function, uint32_t errors)
        {
            if (diagnostics::errors_reported(checker->diagnostics) > errors && !core::insert(&checker->bodies_in_error, function._value, true))
            {
                _refused(checker);
            }
        }

        static void _check_body(_checker_t *checker, symbol_t function)
        {
            const symbol_row_t row = _row(checker, function);
            _body_t *outer = checker->current;
            _body_t *body = _body_at(checker, checker->body_checks == 0 ? 0 : outer->depth + 1, function, nullptr);
            if (body == nullptr)
            {
                return;
            }
            _context_t context = _context(checker, place_of(row).file);
            context.body = body;
            uint32_t count = syntax::child_count(context.tree, place_of(row).node);
            uint32_t block = syntax::child(context.tree, place_of(row).node, count - 1);
            context.generic = (row.flags & SYMBOL_GENERIC) ? function : (row.flags & SYMBOL_INSTANCE) ? row.target : symbol_t{0};
            uint32_t parameters = _parameters_node(checker, context, place_of(row).node, row.kind == symbol_kind_t::method);
            if (_kind(context, block) != syntax::node_kind_t::block || _kind(context, parameters) != syntax::node_kind_t::parameters)
            {
                return;
            }
            for (uint32_t index = 0; index < syntax::child_count(context.tree, parameters); index++)
            {
                symbol_t parameter = core::at(&context.side->symbols, _place(context, syntax::child(context.tree, parameters, index)));
                if (parameter._value != 0 && !core::find(&body->names, _row(checker, parameter).name) && !core::insert(&body->names, _row(checker, parameter).name, parameter))
                {
                    _refused(checker);
                }
            }
            symbol_t owner = checker->owner;
            uint32_t binding_test = checker->binding_test;
            bool span_parameter = checker->span_parameter;
            bool key_result_open = checker->key_result_open;
            checker->current = body;
            checker->owner = function;
            checker->binding_test = 0;
            checker->span_parameter = false;
            checker->key_result_open = false;
            checker->body_checks++;
            uint32_t errors = diagnostics::errors_reported(checker->diagnostics);
            if (_block(checker, context, block) && !checker->refused)
            {
                _falls_off(checker, context, function, block);
            }
            _body_errors_noted(checker, function, errors);
            checker->body_checks--;
            checker->current = outer;
            checker->owner = owner;
            checker->binding_test = binding_test;
            checker->span_parameter = span_parameter;
            checker->key_result_open = key_result_open;
        }

        void _check_inline_body(_checker_t *checker, const _context_t &context, symbol_t function, core::view_t<const symbol_t> parameters)
        {
            _body_t *outer = checker->current;
            // In a module constant's expression no body is open (AQ480): its body is a top one of its own, with no
            // enclosing names to shadow or capture, past any body waiting on the constant (R14).
            bool top = context.body == nullptr;
            _body_t *body = _body_at(checker, top && checker->body_checks == 0 ? 0 : outer->depth + 1, function, top ? nullptr : outer);
            if (body == nullptr)
            {
                return;
            }
            body->in_constant = context.requires_constant;
            for (uint32_t index = 0; index < parameters.count; index++)
            {
                symbol_t parameter = parameters.data[index];
                // A parameter named as an enclosing body's variable shadows it (D12, 02; plans/006-abstraction 01 R7):
                // E0201, found by the enclosing bodies' names alone, so no capture is made of what it names.
                const symbol_row_t &declared = _row(checker, parameter);
                for (const _body_t *enclosing = top ? nullptr : outer; enclosing != nullptr; enclosing = enclosing->parent)
                {
                    const symbol_t *visible = core::find(&enclosing->names, declared.name);
                    if (visible != nullptr)
                    {
                        source::range_t range = _range(context, place_of(declared).name_node);
                        diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                        const symbol_row_t &other = _row(checker, *visible);
                        diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("declared here first"));
                        break;
                    }
                }
                if (!core::find(&body->names, declared.name) && !core::insert(&body->names, declared.name, parameter))
                {
                    _refused(checker);
                    return;
                }
            }
            const symbol_row_t &row = _row(checker, function);
            uint32_t count = syntax::child_count(context.tree, place_of(row).node);
            uint32_t block = syntax::child(context.tree, place_of(row).node, count - 1);
            _context_t inner = context;
            inner.body = body;
            inner.requires_constant = false; // a function's body, even one a constant's expression holds (AQ480)
            symbol_t owner = checker->owner;
            checker->current = body;
            checker->owner = function;
            uint32_t errors = diagnostics::errors_reported(checker->diagnostics);
            if (_kind(inner, block) == syntax::node_kind_t::block && _block(checker, inner, block) && !checker->refused)
            {
                _falls_off(checker, inner, function, block);
            }
            _body_errors_noted(checker, function, errors);
            checker->current = outer;
            checker->owner = owner;
            // Its captures, the model's from here, in the order of their first use (R6).
            symbol_row_t &made = _row(checker, function);
            made.first_field = checker->model->captures.count;
            made.field_count = body->captures.count;
            for (uint32_t index = 0; index < body->captures.count && !checker->refused; index++)
            {
                if (!core::push(&checker->model->captures, body->captures.data[index]))
                {
                    _refused(checker);
                }
            }
        }

        static bool _has_body(_checker_t *checker, symbol_t function)
        {
            const symbol_row_t &row = _row(checker, function);
            return (row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method) && !same(row.type, TYPE_ERROR) && kind_of(&checker->model->types, row.type) == type_kind_t::signature;
        }

        // The first node of a definition's subtree, which its table's entries start at: a node's children are made
        // before it, so its subtree is the nodes from its first leaf to itself.
        static uint32_t _first_node(const syntax::tree_t *tree, uint32_t node)
        {
            uint32_t first = node;
            while (syntax::child_count(tree, first) > 0)
            {
                first = syntax::child(tree, first, 0);
            }
            return first;
        }

        // A table's arrays and maps given back, one never moved to the model.
        static void _destroy_table(file_model_t *table)
        {
            core::destroy(&table->symbols);
            core::destroy(&table->types);
            core::destroy(&table->values);
            core::destroy(&table->resolutions);
            core::destroy(&table->prefixes);
            core::destroy(&table->wraps);
            core::destroy(&table->conversions);
            core::destroy(&table->casts);
        }

        // An instance's table at its place, its index in the queue (03 R3), boxed while the check runs: an instance is
        // checked when the walk first needs it (006/04 R14) or in queue order at phase 13, so one may be checked inside
        // another's check, and a table a context holds must never move. The boxes' table grows geometrically, one an
        // instance (AQ487: an exact resize at each copied it whole, quadratic where the allocator moves the block).
        // Null when it could not be kept.
        static file_model_t *_instance_table_at(_checker_t *checker, uint32_t index, const file_model_t &table)
        {
            uint32_t count = checker->instance_boxes.count;
            if (count <= index && (!core::reserve_grown(&checker->instance_boxes, uint64_t{index} + 1) || !core::resize(&checker->instance_boxes, index + 1)))
            {
                return nullptr;
            }
            for (uint32_t place = count; place < index; place++)
            {
                checker->instance_boxes.data[place] = nullptr;
            }
            file_model_t *box = static_cast<file_model_t *>(core::allocate(checker->allocator, sizeof(file_model_t), alignof(file_model_t)));
            if (box == nullptr)
            {
                return nullptr;
            }
            *box = table;
            checker->instance_boxes.data[index] = box;
            return box;
        }

        void _instance_tables_lent(_checker_t *checker)
        {
            checker->model->instance_boxes = &checker->instance_boxes;
        }

        void _instance_tables_taken_back(_checker_t *checker)
        {
            checker->model->instance_boxes = nullptr;
        }

        void _instance_tables_moved(_checker_t *checker)
        {
            model_t *model = checker->model;
            uint32_t count = checker->instance_boxes.count;
            bool kept = core::resize(&model->instance_tables, count);
            for (uint32_t index = 0; index < count; index++)
            {
                file_model_t *box = checker->instance_boxes.data[index];
                if (kept)
                {
                    model->instance_tables.data[index] = box != nullptr ? *box : file_model_t{.first_node = 0, .file = 0};
                }
                else if (box != nullptr)
                {
                    _destroy_table(box);
                }
                if (box != nullptr)
                {
                    core::free(checker->allocator, box, sizeof(file_model_t), alignof(file_model_t));
                }
            }
            core::destroy(&checker->instance_boxes);
            if (!kept)
            {
                _refused(checker);
            }
        }

        bool _instance_state_kept(_checker_t *checker, _instance_state_t *kept)
        {
            kept->binding = checker->binding;
            kept->depth = checker->instance_depth;
            kept->origin = checker->instance_origin;
            kept->index = checker->instance_index;
            kept->limited = checker->instance_limited;
            kept->table = checker->instance_table;
            kept->reported = checker->reported;
            for (uint32_t place = 0; place < checker->bound.count; place++)
            {
                if (!core::push(&kept->bound, checker->bound.data[place]))
                {
                    return false;
                }
            }
            return true;
        }

        void _instance_state_given_back(_checker_t *checker, _instance_state_t *kept)
        {
            checker->binding = kept->binding;
            checker->instance_depth = kept->depth;
            checker->instance_origin = kept->origin;
            checker->instance_index = kept->index;
            checker->instance_limited = kept->limited;
            checker->instance_table = kept->table;
            checker->reported = kept->reported;
            core::clear(&checker->bound);
            for (uint32_t place = 0; place < kept->bound.count; place++)
            {
                if (!core::push(&checker->bound, kept->bound.data[place]))
                {
                    _refused(checker); // within the room it had, so only a build that moves storage can be refused here
                }
            }
            core::destroy(&kept->bound);
        }

        // A body phase 13 checks, an open check at level 0, so a walk a need in it opens starts past where it stands
        // (006/04 R15).
        static void _check_top_body(_checker_t *checker, symbol_t function)
        {
            checker->checks_open++;
            _check_body(checker, function);
            checker->checks_open--;
        }

        // An instance's check (14, plans/006-abstraction 03 R3): its table, the generic's definition's nodes alone;
        // its generic's parameters bound to its arguments; its signature made again, its parameters' rows its own; its
        // body checked by the same routine. A report made meanwhile is not shown: it ends the compile `faulted`
        // (`instance_failed`), since a generic checked once must never fail in an instance. No warning comes of it.
        static void _check_instance(_checker_t *checker, uint32_t index)
        {
            const _instance_t instance = checker->instances.data[index];
            const symbol_row_t generic = _row(checker, instance.generic);
            model_t *model = checker->model;
            // A method's instance in a generic's own code, its signature that code's parameters' (03 R8), has no body
            // to check again: its generic's was checked once.
            if (generic.kind == symbol_kind_t::generic_type || mentions_parameter(&model->types, _row(checker, instance.function).type))
            {
                // A generic type's instance (03 R8): its rows are made with it, and it has no body; its table, empty,
                // keeps every function instance's at its place.
                file_model_t none = {.first_node = 0, .file = place_of(generic).file};
                if (_instance_table_at(checker, index, none) == nullptr)
                {
                    _refused(checker);
                }
                return;
            }
            // Its generic's own body first, by need when no walk has checked it yet (R15, R20): what that check folds
            // and its constants are the generic's, which this check takes (R21, R22).
            if (generic.kind == symbol_kind_t::function || generic.kind == symbol_kind_t::method)
            {
                _resolve_constant(checker, {instance.generic._value | _BODY_NODE});
                if (checker->refused)
                {
                    return;
                }
            }
            const syntax::tree_t *tree = core::at(&checker->program->files, place_of(generic).file);
            uint32_t first = _first_node(tree, place_of(generic).node);
            uint32_t nodes = place_of(generic).node + 1 - first;
            uint64_t seed = core::at(&model->files, place_of(generic).file).prefixes.seed;
            // Its name as a diagnostic writes it, where a limit its function passes is reported (AQ453).
            core::string_builder_t name = {.bytes = {.allocator = checker->allocator}};
            uint32_t name_first = model->instance_names.count;
            bool named = _append_instance_name(checker, &name, instance.generic, {.data = checker->instance_arguments.data + instance.first_argument, .count = generic.field_count}, true);
            for (uint32_t at = 0; at < name.bytes.count && named; at++)
            {
                named = core::push(&model->instance_names, name.bytes.data[at]);
            }
            core::destroy(&name.bytes);
            if (!named)
            {
                _refused(checker);
                return;
            }
            file_model_t made = {.first_node = first,
                                 .file = place_of(generic).file,
                                 .symbols = {.allocator = model->allocator},
                                 .types = {.allocator = model->allocator},
                                 .values = {.allocator = model->allocator},
                                 .resolutions = {.allocator = model->allocator},
                                 .prefixes = {.allocator = model->allocator, .seed = seed},
                                 .wraps = {.allocator = model->allocator, .seed = seed},
                                 .conversions = {.allocator = model->allocator, .seed = seed},
                                 .casts = {.allocator = model->allocator, .seed = seed},
                                 .asked = instance.asked,
                                 .name_first = name_first,
                                 .name_length = model->instance_names.count - name_first};
            file_model_t *table = _instance_table_at(checker, index, made);
            if (table == nullptr)
            {
                _destroy_table(&made);
                _refused(checker);
                return;
            }
            // The instance state of a check this one's need interrupted (006/04 R14: an instance is a node of the
            // walk, checked at its visit), kept and given back as it was.
            _instance_state_t outer = {.bound = {.allocator = checker->allocator}};
            if (!_instance_state_kept(checker, &outer))
            {
                core::destroy(&outer.bound);
                _refused(checker);
                return;
            }
            core::clear(&checker->bound);
            bool kept = core::resize(&table->symbols, nodes) && core::resize(&table->types, nodes) && core::resize(&table->values, nodes) && core::resize(&table->resolutions, nodes);
            for (uint32_t argument = 0; argument < generic.field_count && kept; argument++)
            {
                kept = core::push(&checker->bound, checker->instance_arguments.data[instance.first_argument + argument]);
            }
            if (!kept)
            {
                _instance_state_given_back(checker, &outer);
                _refused(checker);
                return;
            }
            checker->binding = instance.generic;
            checker->instance_depth = instance.depth;
            checker->instance_origin = instance.origin;
            checker->instance_index = index;
            checker->instance_limited = false;
            checker->instance_table = table;
            diagnostics::list_t reports = {.allocator = checker->allocator};
            // The user's list stays the user's in an instance another's check needed, whose own list hides its reports.
            diagnostics::list_t *shown = checker->diagnostics;
            checker->reported = outer.reported != nullptr ? outer.reported : shown;
            checker->diagnostics = &reports;
            core::array_t<symbol_t> parameters = {.allocator = checker->allocator};
            core::array_t<type_t> types = {.allocator = checker->allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
            _signature(checker, instance.function, &parameters, &types, &modes);
            if (!checker->refused && _has_body(checker, instance.function))
            {
                _check_top_body(checker, instance.function);
            }
            if (index == 0 && checker->options->plant_instance_report)
            {
                diagnostics::report(checker->diagnostics, diagnostics::code_t::e1404, _range(_context(checker, place_of(generic).file), place_of(generic).name_node)); // the test's plant (R3)
            }
            core::destroy(&parameters);
            core::destroy(&types);
            core::destroy(&modes);
            // A limit its arguments alone passed was reported at its call, and what the check found after it is quiet
            // (AQ453); any other report is the fault R3 names.
            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&reports));
            checker->instance_limited = false;
            // A report the hidden list could not keep is the compile's refusal, as one the user's list could not keep
            // is (l0631: the checker fuzz on fedb2af, a refused allocation that ended the compile failed).
            if (diagnostics::out_of_memory(&reports))
            {
                _refused(checker);
            }
            checker->diagnostics = shown;
            diagnostics::destroy(&reports);
            _instance_state_given_back(checker, &outer);
        }

        // A body phase 13 opens, the walk's root loop in the queue's order (006/04 R16, R20, AQ482): a node on the
        // walk's stack from before its check to its end, so a need inside its check that reaches it again meets it
        // there, an edge back, and its component's end reports E0210 by the one rule; never resolved before its check
        // has ended. It gathers nothing first. One a need resolved already is skipped. A function's, a method's, or a
        // function instance's, whose row names its table since it was made.
        static void _body_opened(_checker_t *checker, symbol_t function)
        {
            if (core::at(&checker->body_declared, function._value).state != _resolution_state_t::unresolved)
            {
                return;
            }
            checker->opening_at_root = true;
            _resolve_constant(checker, {function._value | _BODY_NODE});
            checker->opening_at_root = false;
        }

        // Whether phase 13 is still to check a generic type's instance, which has no body a need could reach back: one
        // the constants' walk reached is checked at its visit (006/04 R14); one checked here is marked so.
        static bool _body_owed(_checker_t *checker, symbol_t function)
        {
            _declared_t &declared = core::at(&checker->body_declared, function._value);
            if (declared.state != _resolution_state_t::unresolved)
            {
                return false;
            }
            declared.state = _resolution_state_t::resolved;
            declared.checked = true;
            return true;
        }

        void _check_body_node(_checker_t *checker, symbol_t function)
        {
            const symbol_row_t &row = _row(checker, function);
            if (row.flags & SYMBOL_INSTANCE)
            {
                // An instance, a node of its own (R14): its signature and body checked as phase 13's queue would.
                _check_instance(checker, row.first_field - checker->model->files.count);
                return;
            }
            if (_has_body(checker, function))
            {
                _check_body(checker, function);
            }
        }

        void _check_bodies(_checker_t *checker)
        {
            const program_t *program = checker->program;
            for (uint32_t file = 0; file < program->files.count && !checker->refused; file++)
            {
                _context_t context = _context(checker, file);
                uint32_t count = syntax::child_count(context.tree, 0);
                for (uint32_t index = 0; index < count && !checker->refused; index++)
                {
                    uint32_t item = syntax::child(context.tree, 0, index);
                    syntax::node_kind_t kind = _kind(context, item);
                    if (kind != syntax::node_kind_t::function_definition && kind != syntax::node_kind_t::method_definition)
                    {
                        continue;
                    }
                    // A method's symbol is recorded at its own name, after its type's (02 R1).
                    uint32_t name = _past_annotations(checker, context, item) + (kind == syntax::node_kind_t::method_definition ? _head_parts(checker, context, item, true) - 1 : 0);
                    symbol_t function = core::at(&context.side->symbols, _place(context, syntax::child(context.tree, item, name)));
                    if (function._value != 0 && (_row(checker, function).flags & SYMBOL_GENERIC))
                    {
                        _constraints_agree(checker, function); // 14, plans/006-abstraction 03 R6
                    }
                    if (function._value != 0 && _has_body(checker, function))
                    {
                        _body_opened(checker, function);
                    }
                }
            }
            // The misplaced ones queue as they are met, and may queue more.
            for (uint32_t index = 0; index < checker->misplaced.count && !checker->refused; index++)
            {
                symbol_t function = core::at(&checker->misplaced, index);
                if (_has_body(checker, function))
                {
                    _body_opened(checker, function);
                }
            }
            // The instances (plans/006-abstraction 03 R3), in the order they were first asked for, each of which may
            // ask for more: checked from this queue, so each body starts at a top-level body's depth (AQ427).
            for (uint32_t index = 0; index < checker->instances.count && !checker->refused; index++)
            {
                symbol_t made = checker->instances.data[index].function;
                symbol_kind_t kind = _row(checker, made).kind;
                if (kind == symbol_kind_t::function || kind == symbol_kind_t::method)
                {
                    _body_opened(checker, made); // a node of its own (R14)
                }
                else if (_body_owed(checker, made))
                {
                    _check_instance(checker, index); // a generic type's, its table at its place
                }
            }
        }
    } // namespace semantic
} // namespace pyco_script
