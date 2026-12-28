// semantic/declarations.cpp - check() and the module level's pass (semantic.h, plans/003 04 R2): every definition of
// every file of every module collected into its module's scope before anything resolves, so a use is one lookup and
// the module level is order-independent (02). Then each `NAME :: right` is classified as a constant or an alias,
// functions' signatures are resolved, constants are resolved in dependency order (constants.cpp), the statements that
// stand at the module level are refused (E0213), and every function body is checked (bodies.cpp).
//
// Names are checked where they are declared: their case (E0206, E0207) and `__` (E0208), and the shadowing ban (D12,
// E0201) against everything visible there. A name that breaks a rule still declares, so its uses are quiet (V3). The
// rename fixes need every use, other modules' included, so they come once every body is checked (05 R11).

#include "checker.h"

#include "../bytecode/bytecode.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // E1705's and E1713's note, for a name the module has but keeps private (17).
        static void _not_exported(_checker_t *checker, core::string_view_t written)
        {
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("`")) || !core::append(note, written) || !core::append(note, core::text("` exists but is not exported")))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        // ---- the seams (checker.h) ----------------------------------------------------------------------------------

        _context_t _context(_checker_t *checker, uint32_t file)
        {
            // While an instance is checked, its file's nodes are recorded in its table (plans/006-abstraction 03 R3).
            file_model_t *side = checker->instance_table != nullptr && checker->instance_table->file == file ? checker->instance_table : &core::at(&checker->model->files, file);
            return {.file = file, .module = core::at(&checker->file_modules, file), .tree = core::at(&checker->program->files, file), .side = side};
        }

        source::range_t _range(const _context_t &context, uint32_t node)
        {
            return syntax::range(context.tree, node);
        }

        source::range_t _token_range(const _context_t &context, uint32_t token)
        {
            return syntax::range(core::at(&context.tree->tokens.tokens, token));
        }

        bool _function_by_reference(_checker_t *checker, const _context_t &context, type_t type, parameter_mode_t mode, uint32_t next)
        {
            if (mode == parameter_mode_t::value || !is_signature(&checker->model->types, type))
            {
                return false;
            }
            uint32_t first = mode == parameter_mode_t::mutable_reference ? next - 2 : next - 1;
            source::range_t marker = {.start = _token_range(context, first).start, .end = _token_range(context, next - 1).end};
            diagnostics::report(checker->diagnostics, code_t::e1203, marker);
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("pass it by value"));
            diagnostics::edit(checker->diagnostics, {.start = marker.start, .end = _token_range(context, next).start}, core::text(""));
            return true;
        }

        source::range_t _span(source::range_t first, source::range_t last)
        {
            return {.start = first.start, .end = last.end};
        }

        core::string_view_t _text(const _checker_t *checker, source::range_t range)
        {
            return source::text(checker->registry, range);
        }

        core::name_t _name(const _context_t &context, uint32_t name_node)
        {
            const syntax::node_t &node = core::at(&context.tree->nodes, name_node);
            return {core::at(&context.tree->tokens.tokens, node.first_token).payload};
        }

        const syntax::node_t &_node(const _context_t &context, uint32_t node)
        {
            return core::at(&context.tree->nodes, node);
        }

        syntax::node_kind_t _kind(const _context_t &context, uint32_t node)
        {
            return syntax::kind(_node(context, node));
        }

        // The capture `body`, an inline function's, makes of `outer`, its parent's variable, `this` or capture (12, 01
        // R6): with its variable's file and name node, so a diagnostic that names it points there. `outside` says the
        // variable is declared outside the constant's expression `body` is written in, and a capture of a capture
        // that is stays so (AQ601).
        static symbol_t _captured(_checker_t *checker, _body_t *body, symbol_t outer, bool outside)
        {
            const symbol_row_t variable = _row(checker, outer);
            const symbol_row_t &inline_function = _row(checker, body->function);
            uint32_t flags = (variable.flags & (SYMBOL_ERRONEOUS | SYMBOL_OUTSIDE_CONSTANT)) | (outside ? SYMBOL_OUTSIDE_CONSTANT : 0u);
            symbol_t capture = _add_symbol(checker, {.kind = symbol_kind_t::capture, .name = variable.name, .module = variable.module, ._place = {.file = place_of(variable).file, .node = place_of(inline_function).node, .name_node = place_of(variable).name_node},
                                                      .type = variable.type, .flags = flags, .mode = parameter_mode_t::value, .target = outer});
            if (capture._value == 0 || !core::push(&body->captures, capture))
            {
                _refused(checker);
                return {0};
            }
            _row(checker, outer).uses++; // a capture is a read of its variable, for 02's warnings (R6)
            return capture;
        }

        // A name of `body`, or of a body around it (12, plans/006-abstraction 01 R6): a variable of an enclosing body,
        // a local, a parameter, a loop's variable, a binding or a capture of its own, is captured by the inline
        // function `body` is and by each one between, so each body reads a capture of its own, in the order of its
        // first use. Anything else of an enclosing body, a local constant, is its own. 0 when no body has the name.
        static symbol_t _body_lookup(_checker_t *checker, _body_t *body, core::name_t name)
        {
            const symbol_t *found = core::find(&body->names, name);
            if (found)
            {
                return *found;
            }
            if (body->parent == nullptr)
            {
                return {0};
            }
            symbol_t outer = _body_lookup(checker, body->parent, name);
            if (outer._value == 0 || checker->refused)
            {
                return outer;
            }
            const symbol_row_t variable = _row(checker, outer);
            if (variable.kind != symbol_kind_t::local && variable.kind != symbol_kind_t::parameter && variable.kind != symbol_kind_t::loop_variable && variable.kind != symbol_kind_t::binding &&
                variable.kind != symbol_kind_t::capture)
            {
                return outer;
            }
            // What the parent's names hold is declared outside a constant's expression `body` is written in (AQ601): an
            // arm's binding inside one is in no body's names.
            symbol_t capture = _captured(checker, body, outer, body->in_constant);
            if (capture._value != 0 && !core::insert(&body->names, name, capture))
            {
                _refused(checker);
                return {0};
            }
            return capture;
        }

        // A constant expression's arm's binding read in an inline function inside the arm (R23, 12): captured by it and
        // by each inline function between, as an enclosing body's variable is (`_body_lookup`), down from `home`, the
        // body the binding was declared in; a capture made already is the body's name.
        static symbol_t _arm_capture(_checker_t *checker, _body_t *body, const _body_t *home, symbol_t binding)
        {
            core::name_t name = _row(checker, binding).name;
            const symbol_t *found = core::find(&body->names, name);
            if (found)
            {
                return *found;
            }
            symbol_t outer = body->parent == home || body->parent == nullptr ? binding : _arm_capture(checker, body->parent, home, binding);
            if (outer._value == 0 || checker->refused)
            {
                return outer;
            }
            symbol_t capture = _captured(checker, body, outer, false); // inside the constant whose arm it is
            if (capture._value != 0 && !core::insert(&body->names, name, capture))
            {
                _refused(checker);
                return {0};
            }
            return capture;
        }

        bool _outside_constant(const _checker_t *checker, symbol_t binding)
        {
            for (uint32_t index = checker->arms_from; index < checker->arms_own; index++)
            {
                if (checker->arm_bindings.data[index].symbol._value == binding._value)
                {
                    return true;
                }
            }
            return false;
        }

        symbol_t _lookup(_checker_t *checker, const _context_t &context, core::name_t name)
        {
            // An open arm's binding this check sees (R23), its innermost scope but for an inline function's own names
            // inside the arm. One the run alone knows is captured there; one with a value is read as the constant it
            // is; and one of a constant around this one is itself, for its use to report (AQ602).
            for (uint32_t index = checker->arm_bindings.count; index > checker->arms_from; index--)
            {
                const _arm_binding_t &held = checker->arm_bindings.data[index - 1];
                if (_row(checker, held.symbol).name._value != name._value)
                {
                    continue;
                }
                if (context.body == held.body)
                {
                    return held.symbol;
                }
                symbol_t own = context.body != nullptr ? _body_lookup(checker, context.body, name) : symbol_t{0};
                bool outside = index <= checker->arms_own;
                if (own._value != 0 && !(outside && _row(checker, own).kind == symbol_kind_t::capture))
                {
                    return own;
                }
                return outside || _row(checker, held.symbol).value._value != 0 || context.body == nullptr ? held.symbol : _arm_capture(checker, context.body, held.body, held.symbol);
            }
            symbol_t held = context.body ? _body_lookup(checker, context.body, name) : symbol_t{0};
            if (held._value != 0)
            {
                return held;
            }
            // A generic's type parameters, after its body's names and before the module's (03 R2): a few, so a scan.
            if (context.generic._value != 0)
            {
                const symbol_row_t &generic = _row(checker, context.generic);
                for (uint32_t parameter = generic.first_field; parameter < generic.first_field + generic.field_count; parameter++)
                {
                    if (_row(checker, {parameter}).name._value == name._value)
                    {
                        // Found for the generic's own constant being checked, in the generic's own check (U5, R21).
                        bool watched = checker->parameters_watched._value == context.generic._value && checker->binding._value == 0;
                        checker->parameter_named = watched && checker->parameter_named._value == 0 ? symbol_t{parameter} : checker->parameter_named;
                        return {parameter};
                    }
                }
            }
            const symbol_t *found = core::find(&core::at(&checker->file_scopes, context.file).names, name);
            if (found)
            {
                return *found;
            }
            found = core::find(&core::at(&checker->scopes, context.module).names, name);
            if (found)
            {
                return *found;
            }
            found = core::find(&checker->universe, name);
            return found ? *found : symbol_t{0};
        }

        // The method whose body is checked, its own or an inline function's inside it (12), or 0.
        static symbol_t _enclosing_method(const _checker_t *checker, const _context_t &context)
        {
            const _body_t *outer = context.body;
            while (outer != nullptr && outer->parent != nullptr)
            {
                outer = outer->parent;
            }
            symbol_t method = outer ? outer->function : symbol_t{0};
            return method._value != 0 && core::at(&checker->model->symbols, method._value).kind == symbol_kind_t::method ? method : symbol_t{0};
        }

        // `this` as `body` reads it: the method's receiver in its own body, and in an inline function's a capture of
        // it, made through every inline body between in the order of first use, as a variable's is (12: `this` is
        // captured as a copy, plans/006-abstraction 01 R6).
        static symbol_t _receiver_in(_checker_t *checker, _body_t *body, symbol_t receiver)
        {
            if (body->parent == nullptr)
            {
                return receiver;
            }
            symbol_t outer = _receiver_in(checker, body->parent, receiver);
            if (outer._value == 0 || checker->refused)
            {
                return outer;
            }
            for (uint32_t index = 0; index < body->captures.count; index++)
            {
                if (_row(checker, body->captures.data[index]).target._value == outer._value)
                {
                    return body->captures.data[index];
                }
            }
            return _captured(checker, body, outer, body->in_constant);
        }

        symbol_t _receiver(_checker_t *checker, const _context_t &context)
        {
            symbol_t method = _enclosing_method(checker, context);
            return method._value != 0 && !context.requires_constant ? _receiver_in(checker, context.body, {method._value + 1}) : symbol_t{0};
        }

        _operand_t _this(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            source::range_t range = _range(context, node);
            symbol_t method = _enclosing_method(checker, context);
            if (method._value == 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0613, range);
                return ERROR_OPERAND;
            }
            symbol_t receiver = _receiver(checker, context);
            if (context.requires_constant || (receiver._value != 0 && (_row(checker, receiver).flags & SYMBOL_OUTSIDE_CONSTANT)))
            {
                // A constant in the method's body, or an inline function inside its expression (AQ601): `this` is no
                // constant expression (02), as a parameter is not.
                diagnostics::report(checker->diagnostics, code_t::e0209, range);
                return ERROR_OPERAND;
            }
            if (receiver._value == 0)
            {
                return ERROR_OPERAND; // refused
            }
            _record_symbol(context, node, receiver);
            _use(checker, receiver);
            const symbol_row_t &row = _row(checker, receiver);
            return (row.flags & SYMBOL_ERRONEOUS) ? ERROR_OPERAND : _operand_t{.type = row.type, .value = {0}};
        }

        symbol_t _base_variable(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            if (_kind(context, node) == syntax::node_kind_t::receiver)
            {
                return _receiver(checker, context);
            }
            return _kind(context, node) == syntax::node_kind_t::name ? _meaning(checker, _lookup(checker, context, _name(context, node))) : symbol_t{0};
        }

        symbol_t _meaning(const _checker_t *checker, symbol_t symbol)
        {
            if (symbol._value == 0)
            {
                return symbol;
            }
            const symbol_row_t &row = core::at(&checker->model->symbols, symbol._value);
            return row.kind == symbol_kind_t::imported_name && row.target._value != 0 ? row.target : symbol;
        }

        bool _is_qualified(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t *module)
        {
            *module = {0};
            uint32_t operand = syntax::child(context.tree, postfix, 0);
            if (_kind(context, operand) != syntax::node_kind_t::name || syntax::child_count(context.tree, postfix) < 2)
            {
                return false;
            }
            uint32_t selector = syntax::child(context.tree, postfix, 1);
            symbol_t symbol = _lookup(checker, context, _name(context, operand));
            if (symbol._value == 0 || _row(checker, symbol).kind != symbol_kind_t::module_name || _kind(context, selector) != syntax::node_kind_t::selector)
            {
                return false;
            }
            *module = symbol;
            return syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, selector).first_token)) == syntax::token_kind_t::dot;
        }

        // The names a module name reaches: a script module's scope's, or `math`'s or `strings`' table (09 Q1, 10 R3).
        static const core::hash_map_t<core::name_t, symbol_t> *_module_names(const _checker_t *checker, uint32_t module)
        {
            return &core::at(&checker->scopes, module).names;
        }

        symbol_t _export(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t module, bool report)
        {
            const symbol_row_t reached = _row(checker, module);
            if (reached.flags & SYMBOL_ERRONEOUS)
            {
                return {0}; // its import was reported, or ended the compilation `unsupported`
            }
            uint32_t selector = syntax::child(context.tree, postfix, 1);
            uint32_t member = _node(context, selector).last_token;
            core::name_t name = {core::at(&context.tree->tokens.tokens, member).payload};
            const symbol_t *found = core::find(_module_names(checker, reached.target_module), name);
            if (found && (_row(checker, *found).flags & SYMBOL_EXPORTED))
            {
                return *found;
            }
            if (report)
            {
                // At the whole name, `shapes.scale`, which is what has no meaning (17).
                source::range_t range = _span(_range(context, syntax::child(context.tree, postfix, 0)), _range(context, selector));
                core::string_view_t written = _text(checker, _token_range(context, member));
                diagnostics::report(checker->diagnostics, code_t::e1713, range, written);
                if (found)
                {
                    _not_exported(checker, written);
                }
            }
            return {0};
        }

        void _module_used(_checker_t *checker, const _context_t &context, uint32_t name_node)
        {
            source::range_t range = _range(context, name_node);
            core::string_view_t written = _text(checker, range);
            diagnostics::report(checker->diagnostics, code_t::e1715, range, written);
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("a module is reached through its exports, as `")) || !core::append(note, written) || !core::append(note, core::text(".name`")))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        symbol_t _add_symbol(_checker_t *checker, const symbol_row_t &row)
        {
            // The checker goes on to its phase's end after a refusal, and reads the five by one index (AQ576). Copied:
            // the row may be one of the table's own, which the room asked for moves.
            const symbol_row_t added = row;
            model_t *model = checker->model;
            uint64_t rows = uint64_t{model->symbols.count} + 1;
            if (!core::reserve_each(rows, &model->symbols, &checker->declared, &checker->type_declared, &checker->signature_declared, &checker->body_declared) || !core::push(&model->symbols, added) ||
                !core::push(&checker->declared, {}) || !core::push(&checker->type_declared, {}) || !core::push(&checker->signature_declared, {}) || !core::push(&checker->body_declared, {}))
            {
                _refused(checker);
                return {0};
            }
            if (checker->instance_table != nullptr)
            {
                model->symbols.data[model->symbols.count - 1].flags |= SYMBOL_IN_INSTANCE; // 03 R3
            }
            return {model->symbols.count - 1};
        }

        symbol_row_t &_row(_checker_t *checker, symbol_t symbol)
        {
            return core::at(&checker->model->symbols, symbol._value);
        }

        void _record(const _context_t &context, uint32_t node, type_t type, value_t value)
        {
            core::at(&context.side->types, _place(context, node)) = type;
            // A value already there stays when the node, checked again, has none: an adaptation records its own.
            if (value._value != 0)
            {
                core::at(&context.side->values, _place(context, node)) = value;
            }
        }

        uint32_t _map_index_suffix(const _checker_t *checker, const _context_t &context, uint32_t postfix, uint32_t end)
        {
            if (_kind(context, postfix) != syntax::node_kind_t::postfix)
            {
                return 0;
            }
            uint32_t count = syntax::child_count(context.tree, postfix);
            for (uint32_t index = 1; index < count && index < end; index++)
            {
                uint32_t suffix = syntax::child(context.tree, postfix, index);
                if (_kind(context, suffix) == syntax::node_kind_t::bracket && is_map(&checker->model->types, core::at(&context.side->types, _place(context, suffix))))
                {
                    return index;
                }
            }
            return 0;
        }

        void _written_through_map(_checker_t *checker, source::range_t range)
        {
            diagnostics::report(checker->diagnostics, code_t::e0905, range);
            // The binding changes the value in place (07 R20), where reading it out and assigning it back copies it.
            diagnostics::note(checker->diagnostics, core::text("a map's index reads a copy of its value as an optional: change the value where the map holds it with "
                                                               "`if &mutable value := scores[key] { ... }`"));
        }

        void _record_symbol(const _context_t &context, uint32_t node, symbol_t symbol)
        {
            core::at(&context.side->symbols, _place(context, node)) = symbol;
        }

        void _record_resolution(const _context_t &context, uint32_t node, resolution_t resolution)
        {
            core::at(&context.side->resolutions, _place(context, node)) = resolution;
        }

        void _record_prefix(_checker_t *checker, const _context_t &context, uint32_t chain, value_t value)
        {
            if (!core::insert(&context.side->prefixes, chain, value))
            {
                _refused(checker);
            }
        }

        void _record_wrap(_checker_t *checker, const _context_t &context, uint32_t node, type_t value)
        {
            if (!core::insert(&context.side->wraps, node, value))
            {
                _refused(checker);
            }
        }

        void _record_cast(_checker_t *checker, const _context_t &context, uint32_t node, type_t own)
        {
            if (!core::insert(&context.side->casts, node, own))
            {
                _refused(checker);
            }
        }

        void _owned(_checker_t *checker, symbol_t owner, _owned_t kind, uint32_t item)
        {
            PYCO_SCRIPT_ASSERT(item >> 30 == 0, "an index into one of the model's tables, below the kind's two bits");
            uint64_t key = uint64_t{owner._value} << 32 | uint64_t{static_cast<uint32_t>(kind)} << 30 | item;
            if (owner._value == 0 || core::find(&checker->owned_seen, key) != nullptr)
            {
                return;
            }
            uint64_t chain = uint64_t{owner._value} << 2 | static_cast<uint32_t>(kind);
            const uint32_t *first = core::find(&checker->owned_first, chain);
            uint32_t next = first != nullptr ? *first : 0;
            uint32_t place = checker->owned_items.count;
            if (!core::insert(&checker->owned_seen, key, true) || !core::push(&checker->owned_items, item) || !core::push(&checker->owned_items, next) || !core::insert(&checker->owned_first, chain, place + 1))
            {
                _refused(checker);
            }
        }

        void _record_conversion(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t held, type_t interface)
        {
            if (!core::insert(&context.side->conversions, node, converted_t{.type = held.type, .value = held.value, .interface = interface}))
            {
                _refused(checker);
                return;
            }
            // The pair's methods, once, each member's in the interface's order (02 R3): what satisfied it.
            uint64_t key = uint64_t{held.type._value} << 32 | interface._value;
            const uint32_t *recorded = core::find(&checker->conversions, key);
            if (recorded != nullptr)
            {
                // Its methods are edges of the code that converts, each time it converts (006/04 R14): a run's
                // closure holds them.
                _owned(checker, checker->owner, _owned_t::conversion, *recorded);
                const conversion_t &pair = core::at(&checker->model->conversions, *recorded);
                uint32_t members = core::at(&checker->model->symbols, interface_symbol(&checker->model->types, interface)).field_count;
                for (uint32_t index = 0; index < members; index++)
                {
                    symbol_t method = core::at(&checker->model->conversion_methods, pair.first_method + index).method;
                    if (method._value != 0)
                    {
                        _found(checker, {method._value | _BODY_NODE});
                    }
                }
                return;
            }
            model_t *model = checker->model;
            uint32_t definition = interface_symbol(&model->types, interface);
            uint32_t members = core::at(&model->symbols, definition).field_count;
            conversion_t pair = {.held = held.type, .interface = interface, .first_method = model->conversion_methods.count};
            _owned(checker, checker->owner, _owned_t::conversion, model->conversions.count);
            // The pair and its methods' run have room before the pair is known, so one met again after a refusal is
            // whole or not known (AQ576).
            bool kept = core::reserve_grown(&model->conversions, uint64_t{model->conversions.count} + 1) && core::reserve_grown(&model->conversion_methods, uint64_t{pair.first_method} + members) &&
                        core::insert(&checker->conversions, key, model->conversions.count) && core::push(&model->conversions, pair);
            for (uint32_t member = definition + 1; member <= definition + members && kept; member++)
            {
                // A script's method, or a built-in type's by its resolution (R16), which its made function lowers.
                core::name_t name = core::at(&model->symbols, member).name;
                symbol_t method = _type_member(checker, held.type, name);
                method = method._value != 0 && core::at(&model->symbols, method._value).kind == symbol_kind_t::method ? method : symbol_t{0};
                // A generic type's instance's table holds its methods' instances (03 R8, AQ467), made where
                // satisfaction was judged.
                method = _instance_member(checker, held.type, method, _range(context, node));
                resolution_t built_in = method._value == 0 ? _built_in_method_of(checker, held.type, name) : resolution_t::none;
                kept = core::push(&model->conversion_methods, conversion_method_t{.method = method, .built_in = built_in});
                if (method._value != 0)
                {
                    _found(checker, {method._value | _BODY_NODE}); // the pair's methods, edges of the code that converts (R14)
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
        }

        // The status names the earliest construct beyond the subset in program order, whichever pass meets it (05 R9):
        // the program's files are in its order, and a file's constructs by their place.
        void _unsupported(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range)
        {
            model_t *model = checker->model;
            bool earlier = model->feature == feature_t::none || file < model->feature_file || (file == model->feature_file && range.start._value < model->feature_range.start._value);
            if (earlier)
            {
                model->feature = feature;
                model->feature_file = file;
                model->feature_range = range;
            }
        }

        void _unbuilt(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range)
        {
            bool earlier = checker->unbuilt == feature_t::none || file < checker->unbuilt_file || (file == checker->unbuilt_file && range.start._value < checker->unbuilt_range.start._value);
            if (earlier)
            {
                checker->unbuilt = feature;
                checker->unbuilt_file = file;
                checker->unbuilt_range = range;
            }
        }

        // Whether a model holds the error type anywhere (V3): a node's type, a declared symbol's type or flag, or a
        // part of a signature or of several results. With no error reported, that is the checker's own fault (AQ271:
        // a cycle through a composed type left a constant in error, and the builder was handed it), so the compilation
        // ends `faulted` and nothing is built. The tests' oracle, errors_accounted_for, is the same walk kept apart.
        static bool _error_held(const model_t *model)
        {
            for (uint32_t table = 0; table < model->files.count + model->instance_tables.count; table++)
            {
                const core::array_t<type_t> &types = table < model->files.count ? model->files.data[table].types : model->instance_tables.data[table - model->files.count].types;
                for (uint32_t node = 0; node < types.count; node++)
                {
                    if (same(types.data[node], TYPE_ERROR))
                    {
                        return true;
                    }
                }
            }
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count; symbol++)
            {
                const symbol_row_t &row = model->symbols.data[symbol];
                if ((row.flags & SYMBOL_ERRONEOUS) || same(row.type, TYPE_ERROR))
                {
                    return true;
                }
            }
            const type_table_t *table = &model->types;
            for (uint32_t row = BUILT_IN_TYPE_COUNT; row < table->rows.count; row++)
            {
                type_t type = {row};
                type_kind_t kind = kind_of(table, type);
                uint32_t parts = kind == type_kind_t::signature ? parameter_count(table, type) : (kind == type_kind_t::results ? result_count(table, type) : 0);
                if (kind == type_kind_t::signature && same(result_type(table, type), TYPE_ERROR))
                {
                    return true;
                }
                for (uint32_t index = 0; index < parts; index++)
                {
                    if (same(kind == type_kind_t::signature ? parameter_type(table, type, index) : result_at(table, type, index), TYPE_ERROR))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        void _built_in_type_used(_checker_t *checker, const _context_t &context, const symbol_row_t &row, source::range_t range)
        {
            if (row.kind == symbol_kind_t::built_in_type && row.feature != feature_t::none)
            {
                _unsupported(checker, row.feature, context.file, range);
            }
        }

        void _undefined(_checker_t *checker, const _context_t &context, uint32_t name_node)
        {
            if (context.body)
            {
                _body_undefined(checker, context, name_node, false);
                return;
            }
            core::name_t name = _name(context, name_node);
            _module_scope_t &scope = core::at(&checker->scopes, context.module);
            if (core::find(&scope.undefined, name))
            {
                return;
            }
            if (!core::insert(&scope.undefined, name, true))
            {
                _refused(checker);
            }
            source::range_t range = _range(context, name_node);
            diagnostics::report(checker->diagnostics, code_t::e0202, range, _text(checker, range));
            _sibling_note(checker, context, name);
        }

        // A directory's name, as `sibling_names` keys it.
        static uint64_t _sibling_key(uint32_t directory, core::name_t name)
        {
            return (static_cast<uint64_t>(directory) << 32) | name._value;
        }

        // The name each module-level definition of `tree` declares, kept for `directory` from `path` unless a file
        // before it in path order declares it already (V13).
        static void _keep_definitions(_checker_t *checker, const syntax::tree_t *tree, uint32_t directory, core::string_view_t path)
        {
            uint32_t count = syntax::child_count(tree, 0);
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                uint32_t item = syntax::child(tree, 0, index);
                switch (syntax::kind(core::at(&tree->nodes, item)))
                {
                case syntax::node_kind_t::definition:
                case syntax::node_kind_t::typed_definition:
                case syntax::node_kind_t::distinct_definition:
                case syntax::node_kind_t::function_definition:
                case syntax::node_kind_t::struct_definition:
                case syntax::node_kind_t::enum_definition:
                case syntax::node_kind_t::interface_definition:
                    break;
                default:
                    continue; // an import, a method, which names no definition of its own, or anything in error
                }
                uint32_t first = 0;
                uint32_t children = syntax::child_count(tree, item);
                while (first < children && syntax::kind(core::at(&tree->nodes, syntax::child(tree, item, first))) == syntax::node_kind_t::annotation)
                {
                    first++;
                }
                const syntax::node_t *name = first < children ? &core::at(&tree->nodes, syntax::child(tree, item, first)) : nullptr;
                if (!name || syntax::kind(*name) != syntax::node_kind_t::name)
                {
                    continue;
                }
                uint64_t key = _sibling_key(directory, {core::at(&tree->tokens.tokens, name->first_token).payload});
                if (!core::find(&checker->sibling_names, key) && !core::insert(&checker->sibling_names, key, path))
                {
                    _refused(checker);
                }
            }
        }

        // A sibling directory's files, read through the program's source for their definitions' names, once per
        // compilation (003-05-2's AL1). Each is parsed into a scratch registry, with a scratch diagnostics list, both
        // discarded, so nothing it holds is reported and none of its places enter the compilation; a file that can't be
        // read gives none.
        static void _read_siblings(_checker_t *checker, uint32_t directory)
        {
            const program_t *program = checker->program;
            const sibling_directory_t &described = core::at(&program->sibling_directories, directory);
            const allocator_t *allocator = checker->allocator;
            for (uint32_t index = 0; index < described.file_count && !checker->refused; index++)
            {
                core::string_view_t path = core::at(&program->sibling_files, described.first_file + index);
                core::string_view_t text = {};
                if (!program->source.read(program->source.user_data, path, &text))
                {
                    continue;
                }
                source::registry_t scratch = {.allocator = allocator};
                diagnostics::list_t quiet = {.allocator = allocator};
                syntax::tree_t tree = {.allocator = allocator};
                uint32_t registered = 0;
                // The scratch list is discarded, so a refusal it remembers is the checker's too (AQ37).
                if (source::add_file(&scratch, path, text, 0, &registered) == source::add_result_t::refused || !syntax::parse(&scratch, registered, checker->interner, &quiet, &tree) ||
                    diagnostics::out_of_memory(&quiet))
                {
                    _refused(checker);
                }
                else
                {
                    _keep_definitions(checker, &tree, directory, path);
                }
                syntax::destroy(&tree);
                diagnostics::destroy(&quiet);
                source::destroy(&scratch);
            }
        }

        void _sibling_note(_checker_t *checker, const _context_t &context, core::name_t name)
        {
            const program_t *program = checker->program;
            uint32_t siblings = core::at(&program->modules, context.module).siblings;
            if (siblings == 0 || !program->source.read)
            {
                return; // no directory's files beside it, or a program built by hand
            }
            uint32_t directory = siblings - 1;
            if (!core::at(&checker->siblings_read, directory))
            {
                core::at(&checker->siblings_read, directory) = true;
                _read_siblings(checker, directory);
            }
            const core::string_view_t *found = core::find(&checker->sibling_names, _sibling_key(directory, name));
            if (!found)
            {
                return;
            }
            // `gfx/scale.pyco` beside the module `gfx.mesh`: the directory `gfx/`, which is the module `gfx`.
            core::string_view_t path = *found;
            core::string_view_t module = core::at(&program->modules, context.module).path;
            uint32_t dot = module.length;
            while (dot > 0 && module.data[dot - 1] != '.')
            {
                dot--;
            }
            uint32_t slash = path.length;
            while (slash > 0 && path.data[slash - 1] != '/')
            {
                slash--;
            }
            core::string_builder_t *note = _scratch(checker);
            if (!core::append(note, core::text("`")) || !core::append(note, core::text_of(checker->interner, name)) || !core::append(note, core::text("` is defined in ")) || !core::append(note, path) ||
                !core::append(note, core::text(", another file of the directory ")) || !core::append(note, core::slice(path, 0, slash)) || !core::append(note, core::text("; import `")) ||
                !core::append(note, core::slice(module, 0, dot > 0 ? dot - 1 : 0)) || !core::append(note, core::text("` to use the directory as one module")))
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        void _refused(_checker_t *checker)
        {
            checker->refused = true;
            checker->ended = false;
        }

        bool _ended(_checker_t *checker)
        {
            // The user's own, whatever hidden list an instance's reports go to meanwhile (`_check_instance`).
            const diagnostics::list_t *shown = checker->reported != nullptr ? checker->reported : checker->diagnostics;
            if (!checker->refused && diagnostics::closed(shown))
            {
                checker->refused = true;
                checker->ended = true;
            }
            return checker->ended;
        }

        core::string_builder_t *_scratch(_checker_t *checker)
        {
            core::clear(&checker->text);
            return &checker->text;
        }

        // ---- names --------------------------------------------------------------------------------------------------

        static bool _is_lower(char letter)
        {
            return letter >= 'a' && letter <= 'z';
        }

        static bool _is_upper(char letter)
        {
            return letter >= 'A' && letter <= 'Z';
        }

        static bool _is_digit(char letter)
        {
            return letter >= '0' && letter <= '9';
        }

        // 02's patterns: snake_case `[a-z_][a-z0-9_]*`, and a constant's UPPER_SNAKE `_?[A-Z][A-Z0-9_]*`.
        static bool _is_snake_case(core::string_view_t name)
        {
            if (name.length == 0 || !(_is_lower(name.data[0]) || name.data[0] == '_'))
            {
                return false;
            }
            for (uint32_t at = 1; at < name.length; at++)
            {
                char letter = name.data[at];
                if (!(_is_lower(letter) || _is_digit(letter) || letter == '_'))
                {
                    return false;
                }
            }
            return true;
        }

        static bool _is_upper_snake_case(core::string_view_t name)
        {
            uint32_t at = name.length > 0 && name.data[0] == '_' ? 1 : 0;
            if (at >= name.length || !_is_upper(name.data[at]))
            {
                return false;
            }
            for (at++; at < name.length; at++)
            {
                char letter = name.data[at];
                if (!(_is_upper(letter) || _is_digit(letter) || letter == '_'))
                {
                    return false;
                }
            }
            return true;
        }

        // A name's case and `__`, one diagnostic a name: E0208 first, since renaming fixes the case as well; otherwise
        // the case's code, or none.
        static code_t _misspelled(_checker_t *checker, source::range_t range, bool constant)
        {
            core::string_view_t name = _text(checker, range);
            for (uint32_t at = 0; at < name.length; at++)
            {
                if (static_cast<unsigned char>(name.data[at]) >= 0x80)
                {
                    return code_t::none; // the lexer's E0104 stands at the character: one mistake once
                }
            }
            uint32_t doubled = 0;
            if (core::find(name, core::text("__"), &doubled))
            {
                diagnostics::report(checker->diagnostics, code_t::e0208, range, name);
                return code_t::none;
            }
            if (constant && !_is_upper_snake_case(name))
            {
                return code_t::e0206;
            }
            return !constant && !_is_snake_case(name) ? code_t::e0207 : code_t::none;
        }

        void _check_name(_checker_t *checker, const _context_t &context, uint32_t node, bool constant)
        {
            source::range_t range = _token_range(context, _node(context, node).first_token);
            code_t code = _misspelled(checker, range, constant);
            if (code != code_t::none && !core::push(&checker->renames, {.code = code, .file = context.file, .node = node, .range = range}))
            {
                _refused(checker);
            }
        }

        void _check_spelling(_checker_t *checker, source::range_t range, bool constant)
        {
            code_t code = _misspelled(checker, range, constant);
            if (code != code_t::none)
            {
                diagnostics::report(checker->diagnostics, code, range, _text(checker, range));
            }
        }

        void _use(_checker_t *checker, symbol_t symbol)
        {
            symbol_row_t &row = _row(checker, symbol);
            row.uses++;
            row.flags |= _is_host(checker, symbol) ? SYMBOL_HOST_USED : 0u; // what it's made of is marked at the end (Q6)
            bool definition = row.kind == symbol_kind_t::constant || row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::method ||
                              row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::interface_type ||
                              row.kind == symbol_kind_t::generic_type;
            // A body's own constant's uses are its body's definition's (Q10), a field's default's its struct's and a
            // case's value's its enum's (006/04 Q10): each owns what its run sends, and its definition is what a reach
            // from the entry meets (W0203).
            symbol_t from = checker->owner;
            symbol_kind_t owner_kind = from._value != 0 ? _row(checker, from).kind : symbol_kind_t::constant;
            bool member = owner_kind == symbol_kind_t::local_constant || owner_kind == symbol_kind_t::field || owner_kind == symbol_kind_t::enum_case || is_nameless(owner_kind);
            from = member ? _row(checker, from).target : from;
            // A generic type's instance's fields and defaults are its generic's, which its uses reach (03 R8, W0203).
            if (from._value != 0 && (_row(checker, from).flags & SYMBOL_INSTANCE) && _row(checker, _row(checker, from).target).kind == symbol_kind_t::generic_type)
            {
                from = _row(checker, from).target;
            }
            if (definition && !core::push(&checker->definition_uses, {.from = from, .to = symbol}))
            {
                _refused(checker);
            }
            // A function or a method the check resolved, a method by its owner, an instance as a node of its own
            // (006/04 R14): its body is an edge of the node being checked at its visit.
            if ((row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method) && !(row.flags & (SYMBOL_INLINE | SYMBOL_ERRONEOUS)))
            {
                _found(checker, {symbol._value | _BODY_NODE});
            }
        }

        // The shadowing ban (D12) at a declaration of the module level: E0201 at the later of two, labelled at the
        // other, and for a universe name, noted. True when the name is free in the module, so it may be bound there.
        static bool _free_in_module(_checker_t *checker, const _context_t &context, uint32_t name_node)
        {
            core::name_t name = _name(context, name_node);
            source::range_t range = _range(context, name_node);
            const symbol_t *earlier = core::find(&core::at(&checker->scopes, context.module).names, name);
            if (earlier)
            {
                const symbol_row_t &other = _row(checker, *earlier);
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("declared here first"));
                return false;
            }
            if (core::find(&checker->universe, name))
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                diagnostics::note(checker->diagnostics, core::text("it is a built-in name of the universe scope, which no declaration may reuse"));
            }
            return true;
        }

        static void _bind(_checker_t *checker, const _context_t &context, symbol_t symbol)
        {
            if (!core::insert(&core::at(&checker->scopes, context.module).names, _row(checker, symbol).name, symbol))
            {
                _refused(checker);
            }
        }

        // ---- collection ---------------------------------------------------------------------------------------------

        uint32_t _past_annotations(const _context_t &context, uint32_t node)
        {
            return syntax::past_annotations(context.tree, node);
        }

        uint64_t _member_key(symbol_t type, core::name_t name)
        {
            return (static_cast<uint64_t>(type._value) << 32) | name._value;
        }

        symbol_t _member(const _checker_t *checker, symbol_t type, core::name_t name)
        {
            const symbol_t *found = core::find(&checker->members, _member_key(type, name));
            return found ? *found : symbol_t{0};
        }

        // A member a check reads, its type resolved when it is a field's: by need before the records are laid out,
        // where a value may be of a record no walk has come to (an instance's, a call's result's).
        static symbol_t _read(_checker_t *checker, symbol_t member)
        {
            if (!checker->instances_laid_out && member._value != 0 && _row(checker, member).kind == symbol_kind_t::field)
            {
                PYCO_SCRIPT_UNUSED(_field_type_walked(checker, member));
            }
            return member;
        }

        symbol_t _field(_checker_t *checker, symbol_t structure, core::name_t name)
        {
            symbol_t found = _member(checker, structure, name);
            return found._value != 0 && _row(checker, found).kind == symbol_kind_t::field ? _read(checker, found) : symbol_t{0};
        }

        symbol_t _structure_of(const _checker_t *checker, type_t type)
        {
            return {structure_symbol(&checker->model->types, type)};
        }

        symbol_t _type_member(_checker_t *checker, type_t type, core::name_t name)
        {
            const type_table_t *types = &checker->model->types;
            if (is_distinct(types, type))
            {
                symbol_t own = _member(checker, {distinct_symbol(types, type)}, name);
                type_t base = representation(types, type);
                return own._value != 0 ? own : (is_structure(types, base) ? _field(checker, _structure_of(checker, base), name) : symbol_t{0});
            }
            symbol_t record = is_handle(types, type) ? symbol_t{handle_symbol(types, type)} : is_enumeration(types, type) ? symbol_t{enumeration_symbol(types, type)} : is_structure(types, type) ? _structure_of(checker, type) : symbol_t{0};
            if (record._value == 0)
            {
                return {0};
            }
            symbol_t member = _member(checker, record, name);
            // A generic type's instance's methods are its generic's (14, plans/006-abstraction 03 R8), each
            // instantiated where it is called (`_instance_member`).
            const symbol_row_t &row = core::at(&checker->model->symbols, record._value);
            if (member._value == 0 && (row.flags & SYMBOL_INSTANCE))
            {
                member = _member(checker, row.target, name);
            }
            // A value's members are its enum's methods; a case is named through the type (07).
            bool method = member._value != 0 && core::at(&checker->model->symbols, member._value).kind == symbol_kind_t::method;
            return is_enumeration(types, type) && !method ? symbol_t{0} : _read(checker, member);
        }

        uint32_t _default_node(const _checker_t *checker, symbol_t field)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, field._value);
            if (!has_place(row))
            {
                return 0; // a host's field, whose value is made with it
            }
            const syntax::tree_t *tree = core::at(&checker->program->files, place_of(row).file);
            uint32_t count = syntax::child_count(tree, place_of(row).node);
            // Its annotations, its name and its type, then its default.
            uint32_t name = 0;
            while (name < count && syntax::kind(core::at(&tree->nodes, syntax::child(tree, place_of(row).node, name))) == syntax::node_kind_t::annotation)
            {
                name++;
            }
            return name + 2 < count ? syntax::child(tree, place_of(row).node, name + 2) : 0;
        }

        // A member of E0604's type met as one that its misspelled name may have meant.
        static bool _nearer_member(_checker_t *checker, core::string_view_t name, symbol_t member, _nearest_t *nearest)
        {
            return _nearer(checker, name, core::text_of(checker->interner, _row(checker, member).name), member._value, nearest);
        }

        bool _distinct_conversion_note(_checker_t *checker, type_t type, core::string_view_t written)
        {
            const type_table_t *types = &checker->model->types;
            type_t base = representation(types, type);
            if (!is_distinct(types, type) || !(is_array(types, base) || is_fixed(types, base)))
            {
                return false;
            }
            const symbol_row_t &row = _row(checker, {distinct_symbol(types, type)});
            _context_t context = _context(checker, place_of(row).file);
            uint32_t right = _right_of(checker, row);
            syntax::node_kind_t kind = _kind(context, right);
            bool named = kind == syntax::node_kind_t::name || kind == syntax::node_kind_t::postfix;
            core::string_view_t base_text = _text(checker, _range(context, right));
            core::string_builder_t *note = _scratch(checker);
            bool kept = core::append(note, core::text("`")) && core::append(note, core::text_of(checker->interner, row.name)) &&
                        core::append(note, core::text("` keeps none of its base's elements or methods, only its operators: "));
            if (named)
            {
                kept = kept && core::append(note, core::text("convert it to its base first, `")) && core::append(note, base_text) &&
                       (written.length == 0 || (core::append(note, core::text("(")) && core::append(note, written) && core::append(note, core::text(")")))) && core::append(note, core::text("`"));
            }
            else
            {
                kept = kept && core::append(note, core::text("convert it through an alias of `")) && core::append(note, base_text) && core::append(note, core::text("`, written as `base :: ")) &&
                       core::append(note, base_text) && core::append(note, core::text("`"));
            }
            if (!kept)
            {
                _refused(checker);
                return true;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            return true;
        }

        void _no_member(_checker_t *checker, uint32_t file, type_t type, core::string_view_t name, source::range_t range)
        {
            PYCO_SCRIPT_UNUSED(file);
            diagnostics::report(checker->diagnostics, code_t::e0604, range, name);
            const type_table_t *types = &checker->model->types;
            type_t base = representation(types, type);
            symbol_t owner = is_distinct(types, type) ? symbol_t{distinct_symbol(types, type)}
                                                      : (is_structure(types, type) ? _structure_of(checker, type) : (is_enumeration(types, type) ? symbol_t{enumeration_symbol(types, type)} : symbol_t{0}));
            owner = is_interface(types, type) ? symbol_t{interface_symbol(types, type)} : is_handle(types, type) ? symbol_t{handle_symbol(types, type)} : owner;
            if (owner._value == 0)
            {
                return;
            }
            // The nearest member, where one is near enough (T12): of the fields, a distinct struct's its base's, or an
            // enum's cases, a distinct enum's its base's (005/03 R1), and the methods (005/02 R4). A walk made only
            // when the error is reported (005/01 R1, 02 R1), each comparison of two names' lengths.
            symbol_t structure = is_structure(types, base) ? _structure_of(checker, base) : (is_enumeration(types, base) ? symbol_t{enumeration_symbol(types, base)} : symbol_t{0});
            structure = is_interface(types, type) ? owner : structure; // an interface's members, right after it (13)
            uint32_t field_count = structure._value != 0 ? _row(checker, structure).field_count : 0;
            _nearest_t near = {.rows = {.allocator = checker->allocator}};
            bool kept = true;
            for (uint32_t index = 0; index < field_count && kept; index++)
            {
                kept = _nearer_member(checker, name, {structure._value + 1 + index}, &near);
            }
            const uint32_t *method = core::find(&checker->last_method, owner._value);
            for (uint32_t at = method ? *method : 0; at != 0 && kept;)
            {
                kept = _nearer_member(checker, name, {at}, &near);
                const uint32_t *earlier = core::find(&checker->earlier_method, at);
                at = earlier ? *earlier : 0;
            }
            core::destroy(&near.rows);
            const symbol_t nearest = {near.place == UINT32_MAX || near.tied ? 0 : near.place};
            if (nearest._value == 0 || !kept)
            {
                // R39: a distinct array's base's methods, which it keeps none of, through a conversion.
                PYCO_SCRIPT_UNUSED(kept && _distinct_conversion_note(checker, type, {}));
                return;
            }
            core::string_builder_t *note = _scratch(checker);
            symbol_kind_t kind = _row(checker, nearest).kind;
            core::string_view_t lead = kind == symbol_kind_t::field ? core::text("the nearest field is `")
                                       : kind == symbol_kind_t::enum_case ? core::text("the nearest case is `")
                                       : kind == symbol_kind_t::member ? core::text("the nearest member is `")
                                       : kind == symbol_kind_t::property ? core::text("the nearest property is `")
                                                                       : core::text("the nearest method is `");
            if (!core::append(note, lead) || !core::append(note, core::text_of(checker->interner, _row(checker, nearest).name)) || !core::append(note, core::text("`")))
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            // R39: and a distinct array's base's methods, which it keeps none of, through a conversion.
            PYCO_SCRIPT_UNUSED(_distinct_conversion_note(checker, type, {}));
        }

        // A struct's fields (06), each a symbol of its own right after the struct's, in declaration order: its name's
        // case, two of one name E0601, and its type and default left for _check_structures and the constants' walk.
        static void _collect_fields(_checker_t *checker, const _context_t &context, symbol_t structure, uint32_t first)
        {
            uint32_t count = syntax::child_count(context.tree, place_of(_row(checker, structure)).node);
            uint32_t fields = 0;
            for (uint32_t index = first; index < count && !checker->refused; index++)
            {
                uint32_t node = syntax::child(context.tree, place_of(_row(checker, structure)).node, index);
                if (_kind(context, node) != syntax::node_kind_t::struct_field)
                {
                    continue;
                }
                uint32_t name_node = syntax::child(context.tree, node, _past_annotations(context, node));
                core::name_t name = _name(context, name_node);
                _check_name(checker, context, name_node, false);
                symbol_t field = _add_symbol(checker, {.kind = symbol_kind_t::field, .name = name, .module = context.module, ._place = {.file = context.file, .node = node, .name_node = name_node}, .type = TYPE_ERROR, .target = structure});
                if (field._value == 0)
                {
                    return;
                }
                PYCO_SCRIPT_ASSERT(field._value == structure._value + 1 + fields, "a struct's fields follow it");
                fields++;
                _record_symbol(context, name_node, field);
                symbol_t earlier = _member(checker, structure, name); // a field, the one kind it holds yet
                if (earlier._value != 0)
                {
                    source::range_t range = _range(context, name_node);
                    diagnostics::report(checker->diagnostics, code_t::e0601, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, earlier)).name_node), core::text("declared here first"));
                    _row(checker, field).flags |= SYMBOL_ERRONEOUS;
                }
                else if (!core::insert(&checker->members, _member_key(structure, name), field))
                {
                    _refused(checker);
                }
            }
            _row(checker, structure).field_count = fields;
            if (fields > STRUCT_FIELDS_MAXIMUM)
            {
                const symbol_row_t &row = _row(checker, structure);
                diagnostics::report(checker->diagnostics, code_t::e9914, _range(context, place_of(row).name_node));
                _row(checker, structure).flags |= SYMBOL_ERRONEOUS;
            }
        }

        // An interface's members (13, plans/006-abstraction 02 R9), each a symbol of its own right after the
        // interface's, in declaration order, `mutable` as written: its name's case, two of one name E1302 at the second
        // labelled at the first, an async one E2312 at `async`, and its signature left for _member_types, since it may
        // name the interface itself or a later type. A field is no member (E1303 at it) and gets no symbol, so the
        // interface is in error: it may be left with no member at all, which no program holds (AQ655).
        static void _collect_members(_checker_t *checker, const _context_t &context, symbol_t interface_symbol, uint32_t first)
        {
            uint32_t count = syntax::child_count(context.tree, place_of(_row(checker, interface_symbol)).node);
            uint32_t members = 0;
            for (uint32_t index = first; index < count && !checker->refused; index++)
            {
                uint32_t node = syntax::child(context.tree, place_of(_row(checker, interface_symbol)).node, index);
                if (_kind(context, node) == syntax::node_kind_t::interface_field)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1303, _range(context, node));
                    _row(checker, interface_symbol).flags |= SYMBOL_ERRONEOUS;
                    continue;
                }
                if (_kind(context, node) != syntax::node_kind_t::interface_member)
                {
                    continue;
                }
                uint32_t name_node = syntax::child(context.tree, node, _past_annotations(context, node));
                core::name_t name = _name(context, name_node);
                _check_name(checker, context, name_node, false);
                uint8_t node_flags = _node(context, node).flags;
                symbol_t member = _add_symbol(checker, {.kind = symbol_kind_t::member, .name = name, .module = context.module, ._place = {.file = context.file, .node = node, .name_node = name_node}, .type = TYPE_ERROR, .target = interface_symbol, .flags = (node_flags & syntax::NODE_MUTABLE) ? SYMBOL_MUTABLE : 0u});
                if (member._value == 0)
                {
                    return;
                }
                PYCO_SCRIPT_ASSERT(member._value == interface_symbol._value + 1 + members, "an interface's members follow it");
                members++;
                _record_symbol(context, name_node, member);
                if (node_flags & syntax::NODE_ASYNC)
                {
                    // `NAME :: [mutable] async function`: the name is one token, `::` the next.
                    uint32_t async_token = _node(context, name_node).first_token + ((node_flags & syntax::NODE_MUTABLE) ? 3 : 2);
                    diagnostics::report(checker->diagnostics, code_t::e2312, _token_range(context, async_token));
                    _row(checker, member).flags |= SYMBOL_ERRONEOUS;
                }
                symbol_t earlier = _member(checker, interface_symbol, name); // a member, the one kind an interface holds
                if (earlier._value != 0)
                {
                    source::range_t range = _range(context, name_node);
                    diagnostics::report(checker->diagnostics, code_t::e1302, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, earlier)).name_node), core::text("declared here first"));
                    _row(checker, member).flags |= SYMBOL_ERRONEOUS;
                }
                else if (!core::insert(&checker->members, _member_key(interface_symbol, name), member))
                {
                    _refused(checker);
                }
            }
            _row(checker, interface_symbol).field_count = members;
            // E9922 (R15): a member call names its member by a byte (bytecode.h), so an interface holds at most
            // MEMBERS_MAXIMUM; one past it is in error, reported at its name.
            if (members > bytecode::MEMBERS_MAXIMUM)
            {
                diagnostics::report(checker->diagnostics, code_t::e9922, _range(context, place_of(_row(checker, interface_symbol)).name_node));
                _row(checker, interface_symbol).flags |= SYMBOL_ERRONEOUS;
            }
        }

        // A case's payload fields (07), each a `field` symbol whose `target` is its case, after every case of its enum,
        // a case's after the case before's (005/03 R1): its name's case, and two of one name in one case E0201, since
        // a payload is declared like a parameter list. A payload field is positional, so it is in no member table, and
        // its type is left for _field_types.
        static void _collect_payload(_checker_t *checker, const _context_t &context, symbol_t member)
        {
            uint32_t node = place_of(_row(checker, member)).node;
            uint32_t count = syntax::child_count(context.tree, node);
            uint32_t fields = 0;
            symbol_t first = {static_cast<uint32_t>(checker->model->symbols.count)};
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                uint32_t field_node = syntax::child(context.tree, node, index);
                if (_kind(context, field_node) != syntax::node_kind_t::payload_field)
                {
                    continue;
                }
                uint32_t name_node = syntax::child(context.tree, field_node, _past_annotations(context, field_node));
                core::name_t name = _name(context, name_node);
                _check_name(checker, context, name_node, false);
                symbol_t field = _add_symbol(checker, {.kind = symbol_kind_t::field, .name = name, .module = context.module, ._place = {.file = context.file, .node = field_node, .name_node = name_node}, .type = TYPE_ERROR, .target = member});
                if (field._value == 0)
                {
                    return;
                }
                PYCO_SCRIPT_ASSERT(field._value == first._value + fields, "a case's fields follow one another");
                fields++;
                _record_symbol(context, name_node, field);
                for (uint32_t earlier = first._value; earlier < field._value; earlier++)
                {
                    if (_row(checker, {earlier}).name._value == name._value)
                    {
                        source::range_t range = _range(context, name_node);
                        diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                        diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, {earlier})).name_node), core::text("declared here first"));
                        _row(checker, field).flags |= SYMBOL_ERRONEOUS;
                        break;
                    }
                }
            }
            _row(checker, member).first_field = first._value;
            _row(checker, member).field_count = fields;
            if (fields > STRUCT_FIELDS_MAXIMUM)
            {
                diagnostics::report(checker->diagnostics, code_t::e9914, _range(context, place_of(_row(checker, member)).name_node));
                _row(checker, member).flags |= SYMBOL_ERRONEOUS;
            }
        }

        // An enum's cases (07), each a symbol of its own right after the enum's, in declaration order, and the
        // payloads' fields after them (005/03 R1, _collect_payload): its name's case, two of one name E0701, and its
        // value left for the constants' walk.
        static void _collect_cases(_checker_t *checker, const _context_t &context, symbol_t enumeration, uint32_t first)
        {
            uint32_t count = syntax::child_count(context.tree, place_of(_row(checker, enumeration)).node);
            uint32_t cases = 0;
            for (uint32_t index = first; index < count && !checker->refused; index++)
            {
                uint32_t node = syntax::child(context.tree, place_of(_row(checker, enumeration)).node, index);
                if (_kind(context, node) != syntax::node_kind_t::enum_case)
                {
                    continue;
                }
                uint32_t name_node = syntax::child(context.tree, node, _past_annotations(context, node));
                core::name_t name = _name(context, name_node);
                _check_name(checker, context, name_node, false);
                symbol_t member = _add_symbol(checker, {.kind = symbol_kind_t::enum_case, .name = name, .module = context.module, ._place = {.file = context.file, .node = node, .name_node = name_node}, .type = TYPE_ERROR, .target = enumeration});
                if (member._value == 0)
                {
                    return;
                }
                PYCO_SCRIPT_ASSERT(member._value == enumeration._value + 1 + cases, "an enum's cases follow it");
                cases++;
                _record_symbol(context, name_node, member);
                symbol_t earlier = _member(checker, enumeration, name);
                if (earlier._value != 0)
                {
                    source::range_t range = _range(context, name_node);
                    diagnostics::report(checker->diagnostics, code_t::e0701, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, earlier)).name_node), core::text("declared here first"));
                    _row(checker, member).flags |= SYMBOL_ERRONEOUS;
                }
                else if (!core::insert(&checker->members, _member_key(enumeration, name), member))
                {
                    _refused(checker);
                }
            }
            _row(checker, enumeration).field_count = cases;
            _row(checker, enumeration).first_field = static_cast<uint32_t>(checker->model->symbols.count);
            for (uint32_t index = 0; index < cases && !checker->refused; index++)
            {
                _collect_payload(checker, context, {enumeration._value + 1 + index});
            }
            if (cases > ENUM_CASES_MAXIMUM)
            {
                diagnostics::report(checker->diagnostics, code_t::e9919, _range(context, place_of(_row(checker, enumeration)).name_node));
                _row(checker, enumeration).flags |= SYMBOL_ERRONEOUS;
            }
        }

        // Whether an enum definition's cases carry a payload: any case with a payload field (07).
        static bool _has_payload(const _context_t &context, uint32_t item)
        {
            uint32_t count = syntax::child_count(context.tree, item);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t node = syntax::child(context.tree, item, index);
                if (_kind(context, node) != syntax::node_kind_t::enum_case)
                {
                    continue;
                }
                uint32_t parts = syntax::child_count(context.tree, node);
                for (uint32_t part = 0; part < parts; part++)
                {
                    if (_kind(context, syntax::child(context.tree, node, part)) == syntax::node_kind_t::payload_field)
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        // A generic struct or enum (14, plans/006-abstraction 03 R8): its type parameters, right after it, and its own
        // instance, the generic at those parameters, whose fields or cases are collected from the definition here, so
        // what they report is the generic's, once. Every other instance copies them (`_type_instance`).
        static void _collect_generic_type(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t list)
        {
            if (!_type_parameter_symbols(checker, context, generic, list))
            {
                return;
            }
            const symbol_row_t row = _row(checker, generic);
            core::array_t<type_t> own = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < row.field_count && kept; index++)
            {
                kept = core::push(&own, _row(checker, {row.first_field + index}).type);
            }
            symbol_t instance = {0};
            kept = kept && _own_instance(checker, generic, {.data = own.data, .count = own.count}, &instance);
            core::destroy(&own);
            if (!kept)
            {
                _refused(checker);
                return;
            }
            uint32_t first = _past_annotations(context, place_of(row).node) + 2; // past the name and the parameters
            if (_kind(context, place_of(row).node) == syntax::node_kind_t::struct_definition)
            {
                _collect_fields(checker, context, instance, first);
            }
            else
            {
                _collect_cases(checker, context, instance, first);
            }
        }

        static void _collect_definition(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            uint32_t name_index = _past_annotations(context, item);
            uint32_t name_node = syntax::child(context.tree, item, name_index);
            symbol_row_t row = {.name = _name(context, name_node), .module = context.module, ._place = {.file = context.file, .node = item, .name_node = name_node}};
            row.flags = (_node(context, item).flags & syntax::NODE_EXPORTED) ? SYMBOL_EXPORTED : 0;
            bool named_now = true; // a `NAME :: right` is named once it is classified, below
            bool constant_case = false;
            uint32_t count = syntax::child_count(context.tree, item);
            syntax::node_kind_t made = _kind(context, item);
            uint32_t after = name_index + 1 < count ? syntax::child(context.tree, item, name_index + 1) : 0;
            // A function's own follow `function` (14); ones before its `::` are its head's, which no function takes. A
            // method's head is its type's, a generic type's method (03-2's).
            bool head = after != 0 && _kind(context, after) == syntax::node_kind_t::type_parameters &&
                        syntax::kind(core::at(&context.tree->tokens.tokens, _node(context, after).last_token + 1)) == syntax::token_kind_t::colon_colon;
            bool function = made == syntax::node_kind_t::function_definition;
            bool generic_head = (made == syntax::node_kind_t::struct_definition || made == syntax::node_kind_t::enum_definition) && after != 0 &&
                                _kind(context, after) == syntax::node_kind_t::type_parameters;
            if (after != 0 && _kind(context, after) == syntax::node_kind_t::type_parameters && made != syntax::node_kind_t::struct_definition && made != syntax::node_kind_t::enum_definition &&
                made != syntax::node_kind_t::method_definition && (!function || head))
            {
                // Type parameters on a definition this version gives none (14, plans/006-abstraction 03 R8): one code
                // at them, the definition declared as unreadable so its uses are quiet.
                diagnostics::report(checker->diagnostics, code_t::e1409, _range(context, after));
                diagnostics::note(checker->diagnostics, core::text("a function, a struct and an enum take type parameters; an alias, a function type, a distinct type, an interface and a constant do not in this version"));
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::unreadable_definition, .name = row.name, .module = context.module, ._place = {.file = context.file, .node = item, .name_node = name_node}, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});
                if (symbol._value != 0)
                {
                    _record_symbol(context, name_node, symbol);
                    if (_free_in_module(checker, context, name_node))
                    {
                        _bind(checker, context, symbol);
                    }
                }
                return;
            }
            switch (made)
            {
            case syntax::node_kind_t::definition:
                row.kind = symbol_kind_t::constant;
                named_now = false;
                break;
            case syntax::node_kind_t::typed_definition:
                row.kind = symbol_kind_t::constant;
                constant_case = true;
                break;
            case syntax::node_kind_t::function_definition:
                row.kind = symbol_kind_t::function;
                break;
            case syntax::node_kind_t::struct_definition:
                // A generic struct (14, plans/006-abstraction 03 R8) is no type itself: its instances are, its own one
                // made below.
                row.kind = generic_head ? symbol_kind_t::generic_type : symbol_kind_t::structure;
                row.type = generic_head ? TYPE_NONE : TYPE_ERROR; // a generic has no type of its own; a struct's is interned below
                row.flags |= SYMBOL_TYPE;
                break;
            case syntax::node_kind_t::enum_definition:
                if (generic_head)
                {
                    row.kind = symbol_kind_t::generic_type;
                    row.type = TYPE_NONE;
                    row.flags |= SYMBOL_TYPE;
                    break;
                }
                row.kind = symbol_kind_t::enumeration;
                row.type = TYPE_ERROR; // until its underlying type is resolved (_enumeration_type)
                row.flags |= SYMBOL_TYPE;
                break;
            case syntax::node_kind_t::interface_definition:
                row.kind = symbol_kind_t::interface_type;
                row.type = TYPE_ERROR; // until it is interned, below
                row.flags |= SYMBOL_TYPE;
                break;
            case syntax::node_kind_t::distinct_definition:
                row.kind = symbol_kind_t::distinct_type;
                row.type = TYPE_ERROR; // until its base is resolved, on demand (_definition_type)
                row.flags |= SYMBOL_TYPE;
                break;
            default:
                PYCO_SCRIPT_ASSERT(false, "a definition");
                return;
            }
            if (row.kind == symbol_kind_t::unsupported_definition)
            {
                _unsupported(checker, row.feature, context.file, _range(context, item));
            }
            if (named_now)
            {
                _check_name(checker, context, name_node, constant_case);
            }
            symbol_t symbol = _add_symbol(checker, row);
            if (symbol._value == 0)
            {
                return;
            }
            _record_symbol(context, name_node, symbol);
            if (_free_in_module(checker, context, name_node))
            {
                _bind(checker, context, symbol);
            }
            if (row.kind == symbol_kind_t::generic_type)
            {
                _collect_generic_type(checker, context, symbol, after);
            }
            else if (row.kind == symbol_kind_t::structure)
            {
                type_t type = TYPE_ERROR;
                if (!intern_structure(&checker->model->types, symbol._value, core::text_of(checker->interner, row.name), &type))
                {
                    _refused(checker);
                    return;
                }
                _row(checker, symbol).type = type;
                _collect_fields(checker, context, symbol, name_index + 1);
            }
            else if (row.kind == symbol_kind_t::interface_type)
            {
                type_t type = TYPE_ERROR;
                if (!intern_interface(&checker->model->types, symbol._value, core::text_of(checker->interner, row.name), &type))
                {
                    _refused(checker);
                    return;
                }
                _row(checker, symbol).type = type;
                _collect_members(checker, context, symbol, name_index + 1);
            }
            else if (row.kind == symbol_kind_t::enumeration)
            {
                _collect_cases(checker, context, symbol, name_index + 1);
            }
        }

        // A `:=` at the module level declares its names, so uses of them are quiet: E0213 itself is reported once the
        // module's scope is complete, by _module_statements.
        static void _collect_statement(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            syntax::node_kind_t kind = _kind(context, item);
            uint32_t names = 0;
            uint32_t count = 0;
            if (kind == syntax::node_kind_t::declaration)
            {
                names = syntax::child(context.tree, item, 0);
                count = syntax::child_count(context.tree, names);
            }
            else if (kind == syntax::node_kind_t::typed_declaration)
            {
                names = item;
                count = 1;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t name_node = syntax::child(context.tree, names, index);
                if (_kind(context, name_node) != syntax::node_kind_t::name)
                {
                    continue;
                }
                core::name_t name = _name(context, name_node);
                if (core::find(&core::at(&checker->scopes, context.module).names, name))
                {
                    continue;
                }
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::module_declaration, .name = name, .module = context.module, ._place = {.file = context.file, .node = item, .name_node = name_node}, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});
                if (symbol._value != 0)
                {
                    _record_symbol(context, name_node, symbol);
                    _bind(checker, context, symbol);
                }
            }
        }

        // A module-level item the parser could not read, which a syntax error reported, still declares the name it
        // begins with, `NAME ::` or `export NAME ::`, in error, so its uses are quiet (V3, K4): a `main` whose body is
        // unclosed is still the entry point, and `Y :: X` beside an unreadable `X :: 1 +` is no E0202.
        static void _collect_unreadable(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            const core::array_t<syntax::token_t> &tokens = context.tree->tokens.tokens;
            const syntax::node_t &node = _node(context, item);
            uint32_t first = node.first_token;
            if (first < node.last_token && syntax::kind(core::at(&tokens, first)) == syntax::token_kind_t::keyword_export)
            {
                first++;
            }
            if (first + 1 > node.last_token || syntax::kind(core::at(&tokens, first)) != syntax::token_kind_t::identifier || syntax::kind(core::at(&tokens, first + 1)) != syntax::token_kind_t::colon_colon)
            {
                return;
            }
            core::name_t name = {core::at(&tokens, first).payload};
            if (core::find(&core::at(&checker->scopes, context.module).names, name))
            {
                return; // a second one, which the shadowing ban would report if it could be read
            }
            symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::unreadable_definition, .name = name, .module = context.module, ._place = {.file = context.file, .node = item, .name_node = item}, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});
            if (symbol._value != 0)
            {
                _bind(checker, context, symbol);
            }
        }

        static bool _is_statement(syntax::node_kind_t kind)
        {
            switch (kind)
            {
            case syntax::node_kind_t::declaration:
            case syntax::node_kind_t::guard_declaration:
            case syntax::node_kind_t::typed_declaration:
            case syntax::node_kind_t::assignment:
            case syntax::node_kind_t::compound_assignment:
            case syntax::node_kind_t::increment:
            case syntax::node_kind_t::expression_statement:
            case syntax::node_kind_t::if_statement:
            case syntax::node_kind_t::while_statement:
            case syntax::node_kind_t::for_statement:
            case syntax::node_kind_t::c_style_for:
            case syntax::node_kind_t::break_statement:
            case syntax::node_kind_t::continue_statement:
            case syntax::node_kind_t::return_statement:
            case syntax::node_kind_t::fail_statement:
            case syntax::node_kind_t::defer_statement:
            case syntax::node_kind_t::block:
                return true;
            default:
                return false;
            }
        }

        static void _collect(_checker_t *checker, const _context_t &context)
        {
            uint32_t count = syntax::child_count(context.tree, 0);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t item = syntax::child(context.tree, 0, index);
                syntax::node_kind_t kind = _kind(context, item);
                switch (kind)
                {
                case syntax::node_kind_t::definition:
                case syntax::node_kind_t::typed_definition:
                case syntax::node_kind_t::function_definition:
                case syntax::node_kind_t::struct_definition:
                case syntax::node_kind_t::enum_definition:
                case syntax::node_kind_t::interface_definition:
                case syntax::node_kind_t::distinct_definition:
                    _collect_definition(checker, context, item);
                    break;
                case syntax::node_kind_t::method_definition:
                    // A method is reached through its type, never by its name alone (02), so it declares nothing in a
                    // scope. It is collected once every type is (_collect_methods), since it may stand before its type.
                    if (!core::push(&checker->method_items, (static_cast<uint64_t>(context.file) << 32) | item))
                    {
                        _refused(checker);
                    }
                    break;
                case syntax::node_kind_t::import:
                    // Its names are bound once every module's scope is complete, by _collect_imports.
                    break;
                case syntax::node_kind_t::error:
                    _collect_unreadable(checker, context, item);
                    break;
                default:
                    if (_is_statement(kind))
                    {
                        _collect_statement(checker, context, item);
                    }
                    break;
                }
            }
        }

        // ---- imports ------------------------------------------------------------------------------------------------

        // Whether `first` was declared before `second`, in path and source order: the program's file order, then the
        // place in the file.
        static bool _declared_before(_checker_t *checker, const symbol_row_t &first, const symbol_row_t &second)
        {
            if (place_of(first).file != place_of(second).file)
            {
                return place_of(first).file < place_of(second).file;
            }
            source::range_t one = _range(_context(checker, place_of(first).file), place_of(first).name_node);
            source::range_t other = _range(_context(checker, place_of(second).file), place_of(second).name_node);
            return one.start._value < other.start._value;
        }

        // The shadowing ban (D12) at a name an import binds (17 "Imports"): against another import's in the file, any
        // module-level definition of the module, and the universe. E0201 stands at the later of two, labelled at the
        // other. True when the import's name is the one that binds.
        static bool _free_in_file(_checker_t *checker, const _context_t &context, symbol_t symbol)
        {
            const symbol_row_t row = _row(checker, symbol);
            source::range_t range = _range(context, place_of(row).name_node);
            const symbol_t *earlier = core::find(&core::at(&checker->file_scopes, context.file).names, row.name);
            if (earlier)
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, *earlier)).name_node), core::text("declared here first"));
                return false;
            }
            const symbol_t *defined = core::find(&core::at(&checker->scopes, context.module).names, row.name);
            if (defined)
            {
                const symbol_row_t other = _row(checker, *defined);
                _context_t other_context = _context(checker, place_of(other).file);
                if (_declared_before(checker, other, row))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(other_context, place_of(other).name_node), core::text("declared here first"));
                    return false;
                }
                source::range_t later = _range(other_context, place_of(other).name_node);
                diagnostics::report(checker->diagnostics, code_t::e0201, later, _text(checker, later));
                diagnostics::label(checker->diagnostics, range, core::text("declared here first"));
                // The file's name is the import's, but which of the two a use meant is not known: its uses are quiet.
                symbol_row_t &bound = _row(checker, symbol);
                bound.flags |= SYMBOL_ERRONEOUS;
                bound.target = {0};
                return true;
            }
            if (core::find(&checker->universe, row.name))
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                diagnostics::note(checker->diagnostics, core::text("it is a built-in name of the universe scope, which no declaration may reuse"));
            }
            return true;
        }

        static void _bind_import(_checker_t *checker, const _context_t &context, const symbol_row_t &row)
        {
            symbol_t symbol = _add_symbol(checker, row);
            if (symbol._value == 0)
            {
                return;
            }
            _record_symbol(context, place_of(row).name_node, symbol);
            if (_free_in_file(checker, context, symbol) && !core::insert(&core::at(&checker->file_scopes, context.file).names, row.name, symbol))
            {
                _refused(checker);
            }
        }

        // A file's imports as collection meets them, so a repeated import finds an earlier one by lookup, never by a
        // scan of the file's imports (003-05-2's AL2 sweep). Two imports of a file name one module when their paths
        // are one, name for name, so each path of a file has a slot: `first_of_file << 32` beside the dotted path,
        // interned as a name, keys it. A slot keeps its first import in each form, and each name it binds in each form
        // its earliest name node. An import's own entries go in once it is collected, so a lookup sees only earlier
        // imports.
        struct _seen_t
        {
            core::hash_map_t<uint64_t, uint32_t> slots;
            core::array_t<uint32_t> first_qualified; // per slot: 1 + the earliest qualified import's index, 0 for none
            core::array_t<uint32_t> first_selective;
            core::hash_map_t<uint64_t, uint32_t> qualified; // a slot and a name it binds, to its earliest name node
            core::hash_map_t<uint64_t, uint32_t> selective;
            core::hash_map_t<uint64_t, bool> listed; // an import's index and a name its list holds
            core::string_builder_t dotted;
        };

        static uint64_t _pair(uint32_t high, uint32_t low)
        {
            return (static_cast<uint64_t>(high) << 32) | low;
        }

        // The slot of an import's path in its file.
        static uint32_t _slot(_checker_t *checker, _seen_t *seen, const _context_t &context, uint32_t first_of_file, uint32_t import)
        {
            uint32_t path = syntax::child(context.tree, import, 0);
            uint32_t count = syntax::child_count(context.tree, path);
            core::clear(&seen->dotted);
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = (index == 0 || core::append_byte(&seen->dotted, '.')) && core::append(&seen->dotted, core::text_of(checker->interner, _name(context, syntax::child(context.tree, path, index))));
            }
            core::name_t dotted = {};
            kept = kept && core::intern(checker->interner, core::view(&seen->dotted), &dotted);
            const uint32_t *known = kept ? core::find(&seen->slots, _pair(first_of_file, dotted._value)) : nullptr;
            if (known)
            {
                return *known;
            }
            uint32_t slot = seen->first_qualified.count;
            if (!kept || !core::reserve_each(uint64_t{slot} + 1, &seen->first_qualified, &seen->first_selective) || !core::insert(&seen->slots, _pair(first_of_file, dotted._value), slot) ||
                !core::push(&seen->first_qualified, 0u) || !core::push(&seen->first_selective, 0u))
            {
                _refused(checker);
                return 0;
            }
            return slot;
        }

        // What a collected import adds for the imports after it: its form's first, and each name it binds.
        static void _seen(_checker_t *checker, _seen_t *seen, const _context_t &context, uint32_t slot, uint32_t index, uint32_t import)
        {
            if (checker->refused)
            {
                return;
            }
            uint32_t alias = 0;
            uint32_t names = 0;
            _import_forms(context, import, &alias, &names);
            if (alias == 0 || names == 0)
            {
                // E1714's, with both, takes part in no comparison of forms (_repeated).
                uint32_t &first = names == 0 ? core::at(&seen->first_qualified, slot) : core::at(&seen->first_selective, slot);
                first = first != 0 ? first : index + 1;
            }
            bool kept = true;
            if (alias != 0 || names == 0)
            {
                uint32_t bound = _bound_name(context, import, alias);
                uint64_t key = _pair(slot, _name(context, bound)._value);
                kept = core::find(&seen->qualified, key) || core::insert(&seen->qualified, key, bound);
            }
            uint32_t count = names != 0 ? syntax::child_count(context.tree, names) : 0;
            for (uint32_t listed = 0; listed < count && kept; listed++)
            {
                uint32_t name_node = syntax::child(context.tree, names, listed);
                uint64_t key = _pair(slot, _name(context, name_node)._value);
                kept = _kind(context, name_node) != syntax::node_kind_t::name || core::find(&seen->selective, key) || core::insert(&seen->selective, key, name_node);
            }
            if (!kept)
            {
                _refused(checker);
            }
        }

        // The selective names' forms and the qualified form an import has: an alias or no list is qualified, a list is
        // selective, and E1714's both are both.
        void _import_forms(const _context_t &context, uint32_t import, uint32_t *alias, uint32_t *names)
        {
            *alias = 0;
            *names = 0;
            uint32_t count = syntax::child_count(context.tree, import);
            for (uint32_t index = 1; index < count; index++)
            {
                uint32_t part = syntax::child(context.tree, import, index);
                if (_kind(context, part) == syntax::node_kind_t::name)
                {
                    *alias = part;
                }
                else if (_kind(context, part) == syntax::node_kind_t::import_names)
                {
                    *names = part;
                }
            }
        }

        // The name a qualified import binds: its `as` name, or its path's last.
        uint32_t _bound_name(const _context_t &context, uint32_t import, uint32_t alias)
        {
            uint32_t path = syntax::child(context.tree, import, 0);
            return alias != 0 ? alias : syntax::child(context.tree, path, syntax::child_count(context.tree, path) - 1);
        }

        bool _append_written(_checker_t *checker, const _context_t &context, symbol_t definition, core::string_builder_t *out, bool *written)
        {
            *written = false;
            const symbol_row_t row = _row(checker, definition); // a copy: a lookup may add a capture's row
            core::string_view_t name = core::text_of(checker->interner, row.name);
            if (_meaning(checker, _lookup(checker, context, row.name))._value == definition._value)
            {
                *written = true;
                return core::append(out, name);
            }
            // A qualified import of its module, the file's first in source order.
            const program_t *program = checker->program;
            for (uint32_t index = 0; index < program->imports.count; index++)
            {
                const import_t &import = core::at(&program->imports, index);
                if (import.file != context.file || import.kind != import_kind_t::module || import.module != row.module)
                {
                    continue;
                }
                uint32_t alias = 0;
                uint32_t names = 0;
                _import_forms(context, import.node, &alias, &names);
                if (names != 0)
                {
                    continue;
                }
                uint32_t bound = _bound_name(context, import.node, alias);
                symbol_t module = _meaning(checker, _lookup(checker, context, _name(context, bound)));
                if (module._value != 0 && _row(checker, module).kind == symbol_kind_t::module_name && _row(checker, module).target_module == row.module)
                {
                    *written = true;
                    return core::append(out, core::text_of(checker->interner, _name(context, bound))) && core::append(out, core::text(".")) && core::append(out, name);
                }
            }
            return true;
        }

        // The name node of an earlier import of the file that names the same module and binds `name` in the same form,
        // or 0. A name two imports bind is bound once, by the earlier: the later import's mistake is the repetition
        // (E1706, or E1714's), so nothing more is reported at its name.
        static uint32_t _bound_before(const _seen_t *seen, uint32_t slot, bool selective, core::name_t name)
        {
            const uint32_t *found = core::find(selective ? &seen->selective : &seen->qualified, _pair(slot, name._value));
            return found ? *found : 0;
        }

        // Whether an earlier import binds the name at `name_node` already (_bound_before), which then means what the
        // earlier's does.
        static bool _bound_once(const _seen_t *seen, uint32_t slot, const _context_t &context, bool selective, uint32_t name_node)
        {
            uint32_t earlier = _bound_before(seen, slot, selective, _name(context, name_node));
            if (earlier != 0)
            {
                _record_symbol(context, name_node, core::at(&context.side->symbols, _place(context, earlier)));
            }
            return earlier != 0;
        }

        // What removing an import takes: its lines, line endings and trailing comments included, when it stands on
        // lines of its own, as E1701's move does; its text alone when it shares a line.
        source::range_t _removal(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            source::range_t written = _range(context, node);
            const core::array_t<syntax::token_t> &tokens = context.tree->tokens.tokens;
            uint32_t first = _node(context, node).first_token;
            uint32_t after = _node(context, node).last_token + 1;
            bool starts_line = first == 0 || (core::at(&tokens, first).flags & syntax::TOKEN_LINE_BREAK_BEFORE);
            bool ends_line = after >= tokens.count || syntax::kind(core::at(&tokens, after)) == syntax::token_kind_t::end || (core::at(&tokens, after).flags & syntax::TOKEN_LINE_BREAK_BEFORE);
            if (!starts_line || !ends_line)
            {
                return written;
            }
            uint32_t file = context.tree->file;
            core::view_t<const uint32_t> starts = source::line_starts(checker->registry, file);
            // Lines alone, never columns, so a removal costs nothing for a long line (003-05-2's AL2 sweep).
            uint32_t start = source::line_of(checker->registry, written.start);
            uint32_t end = source::line_of(checker->registry, written.end);
            uint32_t next = end < starts.count ? starts.data[end] : source::file(checker->registry, file).text.length;
            return {.start = source::location(checker->registry, file, starts.data[start - 1]), .end = source::location(checker->registry, file, next)};
        }

        // E1706 for a second qualified import (17 "Imports"). One that binds the module's name as an earlier one does
        // binds nothing new, and removing it is a machine fix. One under a name of its own is removed by writing the
        // first's name at each use of its own, which the shadowing ban keeps correct; that needs every use, so it is
        // reported once every body is checked (uses.cpp).
        static void _repeated_qualified(_checker_t *checker, const _seen_t *seen, uint32_t slot, const _context_t &context, uint32_t index, uint32_t first, uint32_t alias)
        {
            uint32_t node = core::at(&checker->program->imports, index).node;
            uint32_t bound = _bound_name(context, node, alias);
            if (_bound_before(seen, slot, false, _name(context, bound)) != 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e1706, _range(context, node));
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove it"));
                diagnostics::edit(checker->diagnostics, _removal(checker, context, node), {});
                return;
            }
            if (!core::push(&checker->repetitions, {.file = context.file, .node = node, .first = first, .bound = bound}))
            {
                _refused(checker);
            }
        }

        // E1706's fix for a second selective import: the names no earlier list has, if any, go into the first's list,
        // and the import is removed, a machine fix either way.
        static void _repeated_selective(_checker_t *checker, _seen_t *seen, uint32_t slot, const _context_t &context, uint32_t index, uint32_t first, uint32_t names)
        {
            uint32_t node = core::at(&checker->program->imports, index).node;
            core::string_builder_t *added = _scratch(checker);
            uint32_t count = syntax::child_count(context.tree, names);
            for (uint32_t listed = 0; listed < count; listed++)
            {
                uint32_t name_node = syntax::child(context.tree, names, listed);
                if (_kind(context, name_node) != syntax::node_kind_t::name)
                {
                    continue;
                }
                // A name the list holds twice is added once.
                uint64_t key = _pair(index, _name(context, name_node)._value);
                bool again = core::find(&seen->listed, key) != nullptr;
                if (!again && !core::insert(&seen->listed, key, true))
                {
                    _refused(checker);
                }
                if (again || _bound_before(seen, slot, true, _name(context, name_node)) != 0)
                {
                    continue;
                }
                if (!core::append(added, core::text(", ")) || !core::append(added, _text(checker, _range(context, name_node))))
                {
                    _refused(checker);
                }
            }
            if (added->bytes.count == 0)
            {
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove it"));
                diagnostics::edit(checker->diagnostics, _removal(checker, context, node), {});
                return;
            }
            // After the first list's last name, a trailing comma staying after the names added.
            uint32_t first_alias = 0;
            uint32_t first_names = 0;
            _import_forms(context, first, &first_alias, &first_names);
            uint32_t first_count = syntax::child_count(context.tree, first_names);
            PYCO_SCRIPT_ASSERT(first_count > 0, "a list holds a name at least, or the parser reported E0121 and dropped it");
            source::location_t after = _range(context, syntax::child(context.tree, first_names, first_count - 1)).end;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("list its names in the first import"));
            diagnostics::edit(checker->diagnostics, {.start = after, .end = after}, core::view(added));
            diagnostics::edit(checker->diagnostics, _removal(checker, context, node), {});
        }

        // E1706 at a second import of one module in one form in a file. An import with both `as` and a list (E1714)
        // takes part in no comparison, earlier or later, since its form is what fixing E1714 decides.
        static void _repeated(_checker_t *checker, _seen_t *seen, uint32_t slot, const _context_t &context, uint32_t index)
        {
            const program_t *program = checker->program;
            uint32_t node = core::at(&program->imports, index).node;
            uint32_t alias = 0;
            uint32_t names = 0;
            _import_forms(context, node, &alias, &names);
            uint32_t earlier = names == 0 ? core::at(&seen->first_qualified, slot) : core::at(&seen->first_selective, slot);
            if ((alias != 0 && names != 0) || earlier == 0)
            {
                return;
            }
            uint32_t first = core::at(&program->imports, earlier - 1).node;
            if (names == 0)
            {
                _repeated_qualified(checker, seen, slot, context, index, first, alias);
            }
            else
            {
                diagnostics::report(checker->diagnostics, code_t::e1706, _range(context, node));
                _repeated_selective(checker, seen, slot, context, index, first, names);
            }
        }

        // The names a file's imports bind, in its file scope (17 "Imports"): a qualified import binds its module's
        // name, the path's last name or its `as` name, and a selective one each name it lists, which must be an export
        // of the module (E1705). A repeated import (E1706) binds its names as well, so their uses are quiet, and a name
        // an earlier import binds is bound once. An import the resolver could not use binds its names in error, so
        // their uses are quiet, as does one of a module beyond M3, which collection ended `unsupported`.
        static void _collect_imports(_checker_t *checker)
        {
            const program_t *program = checker->program;
            const allocator_t *allocator = checker->allocator;
            uint64_t seed = checker->options->map_seed;
            _seen_t seen = {
                .slots = {.allocator = allocator, .seed = seed},
                .first_qualified = {.allocator = allocator},
                .first_selective = {.allocator = allocator},
                .qualified = {.allocator = allocator, .seed = seed},
                .selective = {.allocator = allocator, .seed = seed},
                .listed = {.allocator = allocator, .seed = seed},
                .dotted = {.bytes = {.allocator = allocator}},
            };
            uint32_t first_of_file = 0;
            for (uint32_t index = 0; index < program->imports.count && !checker->refused; index++)
            {
                const import_t import = core::at(&program->imports, index);
                if (index == 0 || core::at(&program->imports, index - 1).file != import.file)
                {
                    first_of_file = index;
                }
                _context_t context = _context(checker, import.file);
                uint32_t path = syntax::child(context.tree, import.node, 0);
                uint32_t path_count = syntax::child_count(context.tree, path);
                for (uint32_t name = 0; name < path_count; name++)
                {
                    _check_spelling(checker, _range(context, syntax::child(context.tree, path, name)), false); // E0207's module paths
                }
                uint32_t slot = _slot(checker, &seen, context, first_of_file, import.node);
                if (checker->refused)
                {
                    break; // the model is incomplete, and no slot stands for this import
                }
                _repeated(checker, &seen, slot, context, index);
                bool reached = import.kind == import_kind_t::module;
                uint32_t flags = reached ? 0 : SYMBOL_ERRONEOUS;
                uint32_t alias = 0;
                uint32_t names = 0;
                _import_forms(context, import.node, &alias, &names);
                if (alias != 0 || names == 0)
                {
                    uint32_t name_node = _bound_name(context, import.node, alias);
                    if (alias != 0)
                    {
                        _check_name(checker, context, alias, false);
                    }
                    if (!_bound_once(&seen, slot, context, false, name_node))
                    {
                        uint32_t target_module = import.module;
                        _bind_import(checker, context, {.kind = symbol_kind_t::module_name, .name = _name(context, name_node), .module = context.module, ._place = {.file = context.file, .node = import.node, .name_node = name_node}, .flags = flags, .target_module = target_module});
                    }
                }
                uint32_t count = names != 0 ? syntax::child_count(context.tree, names) : 0;
                for (uint32_t listed = 0; listed < count; listed++)
                {
                    uint32_t name_node = syntax::child(context.tree, names, listed);
                    if (_kind(context, name_node) != syntax::node_kind_t::name || _bound_once(&seen, slot, context, true, name_node))
                    {
                        continue;
                    }
                    core::name_t name = _name(context, name_node);
                    symbol_t target = {0};
                    if (reached)
                    {
                        const symbol_t *found = core::find(_module_names(checker, import.module), name);
                        if (found && ((_row(checker, *found).flags & SYMBOL_EXPORTED) || (_row(checker, *found).flags & SYMBOL_ERRONEOUS)))
                        {
                            target = *found;
                        }
                        else
                        {
                            source::range_t range = _range(context, name_node);
                            diagnostics::report(checker->diagnostics, code_t::e1705, range, _text(checker, range));
                            if (found)
                            {
                                _not_exported(checker, _text(checker, range));
                            }
                        }
                    }
                    uint32_t listed_flags = target._value != 0 ? 0 : SYMBOL_ERRONEOUS;
                    _bind_import(checker, context, {.kind = symbol_kind_t::imported_name, .name = name, .module = context.module, ._place = {.file = context.file, .node = import.node, .name_node = name_node}, .flags = listed_flags, .target = target});
                }
                _seen(checker, &seen, context, slot, index, import.node);
            }
            core::destroy(&seen.slots);
            core::destroy(&seen.first_qualified);
            core::destroy(&seen.first_selective);
            core::destroy(&seen.qualified);
            core::destroy(&seen.selective);
            core::destroy(&seen.listed);
            core::destroy(&seen.dotted);
        }

        // ---- the entry points (20 "Entry points", plans/007-boundary 03 T14) ----------------------------------------

        // The function or the method of the root module's that `name` names, `update` or `mover.update`, or what else
        // is of its name there; 0 for none, and when an allocator refuses.
        static symbol_t _entry_named(_checker_t *checker, core::string_view_t name)
        {
            uint32_t dot = 0;
            while (dot < name.length && name.data[dot] != '.')
            {
                dot++;
            }
            core::name_t first = {};
            core::name_t second = {};
            if (!core::intern(checker->interner, core::slice(name, 0, dot), &first) || (dot < name.length && !core::intern(checker->interner, core::slice(name, dot + 1, name.length), &second)))
            {
                _refused(checker);
                return {0};
            }
            const symbol_t *found = core::find(&core::at(&checker->scopes, 0).names, first);
            if (found == nullptr || dot == name.length)
            {
                return found == nullptr ? symbol_t{0} : *found;
            }
            // Of a type declared there: one that an alias or an import names has its methods by its own name alone,
            // which is how `find` has them too. A generic one's stand on it, none of them there to call (AQ731).
            const symbol_row_t &type = _row(checker, *found);
            bool generic = type.kind == symbol_kind_t::generic_type;
            bool own = type.kind == symbol_kind_t::structure || type.kind == symbol_kind_t::enumeration || type.kind == symbol_kind_t::distinct_type;
            symbol_t member = generic ? _member(checker, *found, second) : own ? _type_member(checker, type.type, second) : symbol_t{0};
            bool method = member._value != 0 && _row(checker, member).kind == symbol_kind_t::method && _row(checker, member).module == 0;
            return method ? member : symbol_t{0};
        }

        // Whether the function's signature is the one expected of it. One in error already, an async one among them
        // until M7, says no more.
        static bool _is_expected(_checker_t *checker, const symbol_row_t &row, const host::expected_t &expected)
        {
            bool generic = (row.flags & SYMBOL_GENERIC) != 0 || (row.kind == symbol_kind_t::method && _row(checker, row.target).kind == symbol_kind_t::generic_type);
            if ((row.kind != symbol_kind_t::function && row.kind != symbol_kind_t::method) || generic)
            {
                return false; // no instance of a generic one is there to call
            }
            if (same(row.type, TYPE_ERROR))
            {
                return true;
            }
            const type_table_t *types = &checker->model->types;
            core::array_t<uint32_t> held = {.allocator = checker->allocator};
            core::array_t<bytecode::parameter_mode_t> modes = {.allocator = checker->allocator};
            uint32_t parameters = parameter_count(types, row.type);
            bool kept = true;
            for (uint32_t index = 0; index < parameters && kept; index++)
            {
                kept = core::push(&held, parameter_type(types, row.type, index)._value) && core::push(&modes, static_cast<bytecode::parameter_mode_t>(parameter_mode(types, row.type, index)));
            }
            type_t result = result_type(types, row.type);
            bool several = kind_of(types, result) == type_kind_t::results;
            uint32_t results = several ? result_count(types, result) : same(result, TYPE_NONE) ? 0 : 1;
            for (uint32_t index = 0; index < results && kept; index++)
            {
                kept = core::push(&held, (several ? result_at(types, result, index) : result)._value);
            }
            bool right = true;
            if (kept)
            {
                const signed_by_t by = {.model = checker->model, .program = checker->program};
                const host::signed_t function = {.types = signed_types(&by), .parameters = {.data = held.data, .count = parameters}, .modes = {.data = modes.data, .count = parameters}, .results = {.data = held.data + parameters, .count = results}};
                right = host::held_to_signature(function, expected.signature, expected.any_results) == host::signed_as_t::same;
            }
            else
            {
                _refused(checker);
            }
            core::destroy(&held);
            core::destroy(&modes);
            return right;
        }

        // One function or method held to an entry point the host expects by its name or by an annotation it carries: of
        // another signature, or no function to call, it is E2007, whose note shows the one expected; so is an annotated
        // one outside the root module, which no host ever calls. It is used (W0203). False when the allocator refuses.
        static bool _held_as_entry(_checker_t *checker, symbol_t found, const host::expected_t &entry)
        {
            symbol_row_t &row = _row(checker, found);
            const bool own = !entry.annotated || row.module == 0;
            row.flags |= SYMBOL_ENTRY;
            if ((row.flags & SYMBOL_ERRONEOUS) || (own && _is_expected(checker, row, entry)) || checker->refused)
            {
                return !checker->refused;
            }
            diagnostics::report(checker->diagnostics, code_t::e2007, _range(_context(checker, place_of(row).file), place_of(row).name_node));
            core::string_builder_t *note = _scratch(checker);
            const char *const registered = entry.annotated ? "`@" : "the host registered `";
            bool kept = core::append(note, core::text(registered)) && core::append(note, entry.name) &&
                        core::append(note, core::text(entry.annotated ? "` marks an entry point of the root module's, and the host registered it as `" : " :: ")) && core::append(note, entry.shown) &&
                        core::append(note, core::text(entry.any_results ? "`, with any results, async or not" : "`"));
            if (!kept)
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            return !checker->refused;
        }

        // Every function and every method that carries the annotation of `entry`, in the program's order.
        static void _check_annotated_entries(_checker_t *checker, const host::expected_t &entry)
        {
            const host::declarations_t *host = checker->program->source.host;
            const uint32_t annotation = host == nullptr ? UINT32_MAX : host::find_annotation(host, entry.name);
            const uint32_t targets = annotation == UINT32_MAX ? 0 : host->annotations.data[annotation].targets;
            for (uint32_t file = 0; file < checker->program->files.count && !checker->refused; file++)
            {
                const _context_t context = _context(checker, file);
                for (uint32_t index = 0; index < syntax::child_count(context.tree, 0) && !checker->refused; index++)
                {
                    const uint32_t item = syntax::child(context.tree, 0, index);
                    const syntax::node_kind_t kind = _kind(context, item);
                    const uint32_t stands = kind == syntax::node_kind_t::function_definition ? host::TARGET_FUNCTION : kind == syntax::node_kind_t::method_definition ? host::TARGET_METHOD : 0u;
                    if ((targets & stands) == 0 || !_carries(checker, context, item, entry.name))
                    {
                        continue;
                    }
                    const uint32_t name = _past_annotations(context, item) + _head_parts(context, item, kind == syntax::node_kind_t::method_definition) - 1;
                    const symbol_t found = core::at(&context.side->symbols, _place(context, syntax::child(context.tree, item, name)));
                    PYCO_SCRIPT_UNUSED(found._value == 0 || _held_as_entry(checker, found, entry)); // the loop reads `refused`
                }
            }
        }

        // Each entry point the host expects held to the root module: a required one that is missing is E2006 at the end
        // of its last file, and one that is there is held to its signature.
        static void _check_entries(_checker_t *checker)
        {
            const core::view_t<const host::expected_t> expected = checker->options->expected;
            for (uint32_t index = 0; index < expected.count && checker->program->modules.count > 0 && !checker->refused; index++)
            {
                const host::expected_t &entry = expected.data[index];
                if (entry.annotated)
                {
                    _check_annotated_entries(checker, entry);
                    continue;
                }
                symbol_t found = _entry_named(checker, entry.name);
                if (checker->refused || (found._value == 0 && !entry.required))
                {
                    continue;
                }
                if (found._value == 0)
                {
                    const module_t &root = core::at(&checker->program->modules, 0);
                    const syntax::tree_t *last = core::at(&checker->program->files, root.first_file + root.file_count - 1);
                    source::location_t end = source::end_of(checker->registry, last->file);
                    diagnostics::report(checker->diagnostics, code_t::e2006, {.start = end, .end = end}, entry.name);
                    continue;
                }
                const uint32_t before = diagnostics::errors_reported(checker->diagnostics);
                if (!_held_as_entry(checker, found, entry))
                {
                    return;
                }
                // The model names the first for what runs it (06's Found 1), when its signature can be called.
                const symbol_row_t &row = _row(checker, found);
                const bool right = before == diagnostics::errors_reported(checker->diagnostics) && !(row.flags & SYMBOL_ERRONEOUS) && !same(row.type, TYPE_ERROR);
                symbol_t *first = &checker->model->entry;
                *first = first->_value == 0 && right ? found : *first;
            }
        }

        // ---- classification -----------------------------------------------------------------------------------------

        // What a definition whose right side is `symbol` alone is: an alias of a type, or a constant, or, for another
        // `NAME :: right`, what that one is, followed as `next`.
        static _definition_class_t _class_of_symbol(_checker_t *checker, symbol_t symbol, symbol_t *next)
        {
            if (symbol._value == 0)
            {
                return _definition_class_t::constant;
            }
            const symbol_row_t &row = _row(checker, symbol);
            if (row.flags & SYMBOL_TYPE)
            {
                return _definition_class_t::alias;
            }
            if (row.kind == symbol_kind_t::constant && has_place(row) && _kind(_context(checker, place_of(row).file), place_of(row).node) == syntax::node_kind_t::definition)
            {
                *next = symbol;
                return _definition_class_t::unknown;
            }
            return _definition_class_t::constant;
        }

        bool _side_declared(_checker_t *checker, const _context_t &context, uint32_t side)
        {
            syntax::node_kind_t kind = _kind(context, side);
            if (kind != syntax::node_kind_t::name && kind != syntax::node_kind_t::postfix)
            {
                return true; // a type's form
            }
            symbol_t module = {0};
            if (kind == syntax::node_kind_t::postfix && _is_qualified(checker, context, side, &module))
            {
                return _export(checker, context, side, module, false)._value != 0;
            }
            // A postfix with a type's shape starts with a name (syntax::type_shaped).
            return _lookup(checker, context, _name(context, kind == syntax::node_kind_t::name ? side : syntax::child(context.tree, side, 0)))._value != 0;
        }

        static _definition_class_t _class_of_right(_checker_t *checker, const _context_t &context, uint32_t right, symbol_t *next);

        // The class of a right side read by what its two sides denote: a constant's when one names a value, and else as
        // the first side that is another `NAME :: right`, `next`, turns out. A side nothing declares says nothing, and
        // `undeclared` is the class when neither says anything.
        static _definition_class_t _class_of_sides(_checker_t *checker, const _context_t &context, uint32_t first, uint32_t second, _definition_class_t undeclared, symbol_t *next)
        {
            _definition_class_t made = undeclared;
            for (uint32_t index = 0; index < 2; index++)
            {
                uint32_t side = index == 0 ? first : second;
                if (!_side_declared(checker, context, side))
                {
                    continue;
                }
                symbol_t named = {0};
                _definition_class_t found = _class_of_right(checker, context, side, &named);
                if (found == _definition_class_t::constant)
                {
                    *next = {0};
                    return found;
                }
                *next = next->_value == 0 ? named : *next;
                made = _definition_class_t::alias;
            }
            return next->_value != 0 ? _definition_class_t::unknown : made;
        }

        // Whether `right` denotes a type, which makes `name :: right` an alias (02 R8): a type's form, or a name of
        // one, or a generic type's instance. A name of another `NAME :: right` is followed, as `next`. `a or b` and
        // `[a: b]` go by what their sides denote (AQ539, AQ571).
        static _definition_class_t _class_of_right(_checker_t *checker, const _context_t &context, uint32_t right, symbol_t *next)
        {
            *next = {0};
            switch (_kind(context, right))
            {
            case syntax::node_kind_t::array_type:
            case syntax::node_kind_t::fixed_array_type:
            case syntax::node_kind_t::map_type:
            case syntax::node_kind_t::optional_type:
            case syntax::node_kind_t::function_type:
            case syntax::node_kind_t::task_type:
                return _definition_class_t::alias;
            case syntax::node_kind_t::result_type:
                if ((_node(context, right).flags & syntax::NODE_JOINED) == 0)
                {
                    return _definition_class_t::alias;
                }
                return _class_of_sides(checker, context, syntax::child(context.tree, right, 0), syntax::child(context.tree, right, 1), _definition_class_t::alias, next);
            case syntax::node_kind_t::map_literal:
                // `[K: V]` stands here as the literal it could be (syntax::type_kind).
                if (syntax::type_kind(context.tree, right) != syntax::node_kind_t::map_type)
                {
                    return _definition_class_t::constant;
                }
                return _class_of_sides(checker, context, syntax::map_type_part(context.tree, right, 0), syntax::map_type_part(context.tree, right, 1), _definition_class_t::constant, next);
            case syntax::node_kind_t::name:
                return _class_of_symbol(checker, _meaning(checker, _lookup(checker, context, _name(context, right))), next);
            case syntax::node_kind_t::postfix:
            {
                // A qualified name means the export it reaches, `shapes.circle`; after it, or after a name, a bracket
                // makes a generic type's instance of a type. What follows the bracket makes a value of that instance,
                // `outcome[int].done(3)` or `maybe[int].nothing` (14), so the definition is a constant (AQ520).
                symbol_t module = {0};
                bool qualified = _is_qualified(checker, context, right, &module);
                uint32_t after = qualified ? 2 : 1;
                uint32_t count = syntax::child_count(context.tree, right);
                uint32_t operand = syntax::child(context.tree, right, 0);
                symbol_t symbol = qualified ? _export(checker, context, right, module, false) : (_kind(context, operand) == syntax::node_kind_t::name ? _meaning(checker, _lookup(checker, context, _name(context, operand))) : symbol_t{0});
                if (qualified && count == 2)
                {
                    return _class_of_symbol(checker, symbol, next);
                }
                bool bracket = after + 1 == count && _kind(context, syntax::child(context.tree, right, after)) == syntax::node_kind_t::bracket;
                return symbol._value != 0 && (_row(checker, symbol).flags & SYMBOL_TYPE) && bracket ? _definition_class_t::alias : _definition_class_t::constant;
            }
            default:
                return _definition_class_t::constant;
            }
        }

        bool _joins_values(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            bool values = false;
            for (uint32_t index = 0; index < 2 && (_node(context, node).flags & syntax::NODE_JOINED) != 0; index++)
            {
                uint32_t side = syntax::child(context.tree, node, index);
                values = values || (_side_declared(checker, context, side) && !_denotes_type(checker, context, side));
            }
            return values;
        }

        bool _denotes_type(_checker_t *checker, const _context_t &context, uint32_t right)
        {
            if (_kind(context, right) == syntax::node_kind_t::result_type)
            {
                return !_joins_values(checker, context, right);
            }
            symbol_t next = {0};
            _definition_class_t found = _class_of_right(checker, context, right, &next);
            if (found == _definition_class_t::unknown)
            {
                found = core::at(&checker->declared, next._value).definition_class; // classified at the module level
            }
            return found == _definition_class_t::alias;
        }

        type_t _no_results(_checker_t *checker)
        {
            if (checker->no_results._value == 0 && !intern_results(&checker->model->types, {.data = nullptr, .count = 0}, &checker->no_results))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return checker->no_results;
        }

        uint32_t _right_of(_checker_t *checker, const symbol_row_t &row)
        {
            _context_t context = _context(checker, place_of(row).file);
            return syntax::child(context.tree, place_of(row).node, syntax::child_count(context.tree, place_of(row).node) - 1);
        }

        // Classifies a `NAME :: right` and every such definition its right side names in turn, along one path, so a
        // chain of them is followed once. A path that meets itself, definitions naming one another and nothing else,
        // denotes neither a type nor a value, so the cycle's first member in source order says by its name which was
        // meant (02 "Names"): snake_case is a cycle of types (16's E1601, M4's), anything else a cycle of constants
        // (E0210). What leads into the cycle denotes what it does. The walk's starting point never decides.
        static void _classify(_checker_t *checker, symbol_t first, core::array_t<symbol_t> *path)
        {
            core::clear(path);
            symbol_t current = first;
            _definition_class_t found = _definition_class_t::constant;
            while (current._value != 0)
            {
                _declared_t &declared = core::at(&checker->declared, current._value);
                if (declared.definition_class == _definition_class_t::constant || declared.definition_class == _definition_class_t::alias)
                {
                    found = declared.definition_class;
                    break;
                }
                if (declared.definition_class == _definition_class_t::classifying)
                {
                    // The cycle is the path from `current` on; its lowest id is its first in path and source order.
                    symbol_t head = current;
                    bool in_cycle = false;
                    for (uint32_t index = 0; index < path->count; index++)
                    {
                        symbol_t member = core::at(path, index);
                        in_cycle = in_cycle || member._value == current._value;
                        head = in_cycle && member._value < head._value ? member : head;
                    }
                    const symbol_row_t &row = _row(checker, head);
                    bool type_name = _is_snake_case(_text(checker, _range(_context(checker, place_of(row).file), place_of(row).name_node)));
                    found = type_name ? _definition_class_t::alias : _definition_class_t::constant;
                    break;
                }
                declared.definition_class = _definition_class_t::classifying;
                if (!core::push(path, current))
                {
                    _refused(checker);
                    break;
                }
                const symbol_row_t &row = _row(checker, current);
                symbol_t next = {0};
                found = _class_of_right(checker, _context(checker, place_of(row).file), _right_of(checker, row), &next);
                current = next;
            }
            for (uint32_t index = 0; index < path->count; index++)
            {
                symbol_t member = core::at(path, index);
                core::at(&checker->declared, member._value).definition_class = found;
                symbol_row_t &row = _row(checker, member);
                _context_t context = _context(checker, place_of(row).file);
                if (_kind(context, _right_of(checker, row)) != syntax::node_kind_t::result_type)
                {
                    _check_name(checker, context, place_of(row).name_node, found == _definition_class_t::constant);
                }
                if (found == _definition_class_t::alias)
                {
                    row.kind = symbol_kind_t::alias;
                    row.type = TYPE_ERROR; // until its target is resolved, on demand (_definition_type)
                    row.flags |= SYMBOL_TYPE;
                }
            }
        }

        // ---- aliases and distinct types (16) -----------------------------------------------------------------------

        // E1601 for the cycle on the definitions path from `from` on: at its first member in path and source order, its
        // lowest id, each other member labelled; every member in error, its type the error type.
        static void _definition_cycle(_checker_t *checker, uint32_t from)
        {
            core::array_t<symbol_t> &path = checker->definitions_path;
            symbol_t head = core::at(&path, from);
            for (uint32_t index = from; index < path.count; index++)
            {
                head = core::at(&path, index)._value < head._value ? core::at(&path, index) : head;
            }
            const symbol_row_t &first = _row(checker, head);
            source::range_t range = _range(_context(checker, place_of(first).file), place_of(first).name_node);
            diagnostics::report(checker->diagnostics, code_t::e1601, range, _text(checker, range));
            for (uint32_t index = from; index < path.count; index++)
            {
                symbol_t member = core::at(&path, index);
                symbol_row_t &row = _row(checker, member);
                if (member._value != head._value)
                {
                    diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(row).file), place_of(row).name_node), core::text("in the cycle"));
                }
                row.flags |= SYMBOL_ERRONEOUS;
                row.type = TYPE_ERROR;
                core::at(&checker->declared, member._value).type_state = _resolution_state_t::resolved;
            }
        }

        type_t _definition_type(_checker_t *checker, symbol_t definition)
        {
            _declared_t &declared = core::at(&checker->declared, definition._value);
            if (declared.type_state == _resolution_state_t::resolved)
            {
                return _row(checker, definition).type;
            }
            core::array_t<symbol_t> &path = checker->definitions_path;
            if (declared.type_state == _resolution_state_t::visiting)
            {
                uint32_t from = path.count;
                while (from > 0 && core::at(&path, from - 1)._value != definition._value)
                {
                    from--;
                }
                // Off the path only past a refusal, whose push left it visiting: nothing more is reported then.
                if (from > 0)
                {
                    _definition_cycle(checker, from - 1);
                }
                return TYPE_ERROR;
            }
            declared.type_state = _resolution_state_t::visiting;
            if (!core::push(&path, definition))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            const symbol_row_t &row = _row(checker, definition);
            _context_t context = _context(checker, place_of(row).file);
            uint32_t right = _right_of(checker, row);
            bool distinct = row.kind == symbol_kind_t::distinct_type;
            // The definition owns what its right side names, for W0203: an unused alias leaves its target unused.
            symbol_t owner = checker->owner;
            checker->owner = definition;
            type_t type = TYPE_ERROR;
            // E1602 for a right side that is a value: a literal, an expression, a name of a constant or a function, a
            // call, a qualified name of a constant or a function (AQ100). A name nothing defines, a qualified name no
            // module exports, any other postfix (a generic type's instance) and `a or b` of values are the type
            // resolver's to report (E0315, E1713, generics, E0313).
            syntax::node_kind_t right_kind = _kind(context, right);
            bool unknown = right_kind == syntax::node_kind_t::name && _lookup(checker, context, _name(context, right))._value == 0;
            bool value = right_kind != syntax::node_kind_t::postfix && right_kind != syntax::node_kind_t::result_type ? !unknown && !_denotes_type(checker, context, right) : false;
            bool qualified = false;
            if (right_kind == syntax::node_kind_t::postfix)
            {
                uint32_t count = syntax::child_count(context.tree, right);
                symbol_t module = {0};
                qualified = _is_qualified(checker, context, right, &module) && count == 2;
                if (qualified)
                {
                    symbol_t reached = _export(checker, context, right, module, false);
                    symbol_kind_t reached_kind = reached._value != 0 ? _row(checker, reached).kind : symbol_kind_t::none;
                    value = reached_kind == symbol_kind_t::constant || reached_kind == symbol_kind_t::function;
                }
                else
                {
                    value = _kind(context, syntax::child(context.tree, right, count - 1)) == syntax::node_kind_t::arguments;
                }
            }
            if (distinct && value)
            {
                diagnostics::report(checker->diagnostics, code_t::e1602, _range(context, right));
            }
            else
            {
                // An alias's right side may be a function type, for the parameters that take one (16, R19), or a name
                // of such an alias, plain or qualified, since an alias names its type wherever it may be written
                // (AQ397). A span's type is a postfix of its own, never either, so it stays a parameter's alone.
                checker->span_parameter = !distinct && (right_kind == syntax::node_kind_t::function_type || right_kind == syntax::node_kind_t::name || qualified);
                type = _resolve_type(checker, context, right);
                checker->span_parameter = false;
            }
            checker->owner = owner;
            // A cycle through it reported meanwhile left it resolved, in error.
            if (core::at(&checker->declared, definition._value).type_state == _resolution_state_t::visiting)
            {
                symbol_row_t &resolved = _row(checker, definition);
                if (distinct && !same(type, TYPE_ERROR))
                {
                    type_t interned = TYPE_ERROR;
                    if (!intern_distinct(&checker->model->types, definition._value, type, core::text_of(checker->interner, resolved.name), &interned))
                    {
                        _refused(checker);
                    }
                    type = interned;
                }
                _row(checker, definition).type = type;
                if (same(type, TYPE_ERROR))
                {
                    _row(checker, definition).flags |= SYMBOL_ERRONEOUS;
                }
                core::at(&checker->declared, definition._value).type_state = _resolution_state_t::resolved;
            }
            path.count--;
            return _row(checker, definition).type;
        }

        // ---- enums --------------------------------------------------------------------------------------------------

        type_t _optional_type(_checker_t *checker, type_t value)
        {
            if (same(value, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            type_t optional = TYPE_ERROR;
            if (!intern_optional(&checker->model->types, value, &optional))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return optional;
        }

        type_t _array_type(_checker_t *checker, type_t element)
        {
            if (same(element, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            type_t array = TYPE_ERROR;
            if (!intern_array(&checker->model->types, element, &array))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return array;
        }

        // ---- map types (005/07 R1, R3) ------------------------------------------------------------------------------

        // A part of a key's type that is not hashable, and why (R3's list, closed as 09 has it).
        static const char *_unhashable_reason(const type_table_t *types, type_t part)
        {
            switch (kind_of(types, part))
            {
            case type_kind_t::float32:
            case type_kind_t::float64:
                return "a float is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably";
            case type_kind_t::vector: // an integer vector is hashable (09), so a vector here is a float one
                return "a float vector is not hashable: NaN is unequal to itself and -0.0 equal to 0.0, so neither could be found again reliably";
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
                return "a quaternion or a matrix is not hashable: its components are floats, NaN unequal to itself and -0.0 equal to 0.0, so none could be found again reliably";
            case type_kind_t::optional:
                return "an optional is not hashable: `scores[key]` already gives `none` for a key that is absent";
            case type_kind_t::result:
                return "a result is not hashable";
            case type_kind_t::interface:
                return "an interface value is not hashable: it has no `==`";
            case type_kind_t::parameter:
                return "a type parameter is hashable only under `hashable` (14)";
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::span:
                return "a container is not hashable: its hash and its comparison would cost its whole length at every lookup";
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::boolean:
            case type_kind_t::int8:
            case type_kind_t::int16:
            case type_kind_t::int32:
            case type_kind_t::int64:
            case type_kind_t::uint8:
            case type_kind_t::uint16:
            case type_kind_t::uint32:
            case type_kind_t::uint64:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::string:
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::handle:
                break;
            }
            return "a function is not hashable";
        }

        // One part of a key's walk: its type, the path's length before it, the field that names it (0 for the key) and,
        // for a payload's field, its case (0 otherwise).
        struct _key_part_t
        {
            type_t type;
            uint32_t above;
            symbol_t field;
            symbol_t case_symbol;
        };

        // The first part of `key` that is not hashable (R3), walking by value in declaration order through structs'
        // fields and an enum's payloads, a distinct type to its base: that part's type, and the path to it in `path`,
        // the key's type's name then each field's (`point.coordinates.x`, a payload's under its case,
        // `shape.circle.r`). TYPE_NONE when every part is hashable, and for a part in error. A record is walked once a
        // walk, so a cycle of records by value (E0603's) ends it. An explicit stack, so no type's depth reaches the C++
        // stack (06 R46).
        static type_t _unhashable_part(_checker_t *checker, type_t key, core::string_builder_t *path)
        {
            const type_table_t *types = &checker->model->types;
            uint32_t symbols = static_cast<uint32_t>(checker->model->symbols.count);
            if (checker->key_marks.count < symbols && (!core::reserve_grown(&checker->key_marks, symbols) || !core::resize(&checker->key_marks, symbols)))
            {
                _refused(checker);
                return TYPE_NONE;
            }
            uint32_t walk = ++checker->key_walks;
            core::array_t<_key_part_t> stack = {.allocator = checker->allocator};
            type_t found = TYPE_NONE;
            bool kept = core::push(&stack, _key_part_t{.type = key, .above = 0, .field = {0}, .case_symbol = {0}});
            while (kept && stack.count > 0 && same(found, TYPE_NONE))
            {
                _key_part_t part = stack.data[--stack.count];
                path->bytes.count = part.above;
                if (part.field._value == 0)
                {
                    kept = append_type_name(path, types, part.type);
                }
                else
                {
                    kept = (part.case_symbol._value == 0 || (core::append_byte(path, '.') && core::append(path, core::text_of(checker->interner, _row(checker, part.case_symbol).name)))) &&
                           core::append_byte(path, '.') && core::append(path, core::text_of(checker->interner, _row(checker, part.field).name));
                }
                uint32_t here = path->bytes.count;
                type_t type = part.type;
                while (is_distinct(types, type))
                {
                    type = distinct_base(types, type);
                }
                type_kind_t kind = kind_of(types, type);
                bool record = kind == type_kind_t::structure || (kind == type_kind_t::enumeration && has_payloads(types, type));
                if (kind == type_kind_t::parameter)
                {
                    // A type parameter under `hashable` alone (14, plans/006-abstraction 03 R2).
                    found = _parameter_has(checker, type, CONSTRAINT_HASHABLE) ? TYPE_NONE : type;
                    continue;
                }
                if (!record)
                {
                    // The integer vectors too, `ivec2` to `ivec4` (09, 005/08 R1: hashed by their components in order).
                    bool hashable = kind == type_kind_t::error || kind == type_kind_t::boolean || kind == type_kind_t::string || kind == type_kind_t::enumeration || kind == type_kind_t::handle || is_integer(types, type) ||
                                    (kind == type_kind_t::vector && same(vector_component(types, type), TYPE_INT32));
                    found = hashable ? TYPE_NONE : type;
                    continue;
                }
                symbol_t symbol = kind == type_kind_t::structure ? _structure_of(checker, type) : symbol_t{enumeration_symbol(types, type)};
                if (symbol._value >= symbols || checker->key_marks.data[symbol._value] == walk || (_row(checker, symbol).flags & SYMBOL_ERRONEOUS))
                {
                    continue;
                }
                checker->key_marks.data[symbol._value] = walk;
                const symbol_row_t &row = _row(checker, symbol);
                // Pushed last first, so the first case's first field is walked first.
                bool enumeration = kind == type_kind_t::enumeration;
                uint32_t groups = enumeration ? row.field_count : 1;
                for (uint32_t group = groups; group > 0 && kept; group--)
                {
                    symbol_t case_symbol = enumeration ? symbol_t{symbol._value + group} : symbol_t{0};
                    const symbol_row_t &holder = enumeration ? _row(checker, case_symbol) : row;
                    uint32_t first = enumeration ? holder.first_field : symbol._value + 1;
                    for (uint32_t field = first + holder.field_count; field > first && kept; field--)
                    {
                        kept = core::push(&stack, _key_part_t{.type = _row(checker, {field - 1}).type, .above = here, .field = {field - 1}, .case_symbol = case_symbol});
                    }
                }
            }
            core::destroy(&stack);
            if (!kept)
            {
                _refused(checker);
                return TYPE_NONE;
            }
            return found;
        }

        bool _is_hashable(_checker_t *checker, type_t key)
        {
            return same(_unhashable_part(checker, key, _scratch(checker)), TYPE_NONE);
        }

        bool _key_is_hashable(_checker_t *checker, type_t key, source::range_t range)
        {
            core::string_builder_t *path = _scratch(checker);
            type_t part = _unhashable_part(checker, key, path);
            if (same(part, TYPE_NONE) || checker->refused)
            {
                return true;
            }
            if (is_parameter(&checker->model->types, part))
            {
                _parameter_lacks(checker, part, CONSTRAINT_HASHABLE, range); // 14, plans/006-abstraction 03 R2
                return false;
            }
            diagnostics::report(checker->diagnostics, code_t::e0904, range);
            core::string_builder_t note = {.bytes = {.allocator = checker->allocator}};
            bool whole = same(part, key);
            bool written = whole || (core::append(&note, core::text("`")) && core::append(&note, core::view(path)) && core::append(&note, core::text("` is `")) && append_type_name(&note, &checker->model->types, part) &&
                                     core::append(&note, core::text("`, and ")));
            written = written && core::append(&note, core::text(_unhashable_reason(&checker->model->types, part)));
            if (!written)
            {
                core::destroy(&note.bytes);
                _refused(checker);
                return false;
            }
            diagnostics::note(checker->diagnostics, core::view(&note));
            core::destroy(&note.bytes);
            return false;
        }

        type_t _map_type(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t key_node = syntax::map_type_part(context.tree, node, 0);
            type_t key = _resolve_type(checker, context, key_node);
            type_t value = _resolve_type(checker, context, syntax::map_type_part(context.tree, node, 1));
            if (same(key, TYPE_ERROR) || same(value, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            type_t map = TYPE_ERROR;
            if (!intern_map(&checker->model->types, key, value, &map))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            source::range_t range = _range(context, key_node);
            if (!checker->keys_at_once)
            {
                // Before containment a struct's fields may not have their types yet: checked once they do.
                if (!core::push(&checker->pending_keys, _pending_key_t{.key = key, .range = range}))
                {
                    _refused(checker);
                }
                return map;
            }
            PYCO_SCRIPT_UNUSED(_key_is_hashable(checker, key, range));
            return map;
        }

        // The keys written before containment, each checked as `_map_type` checks one after it (R3).
        static void _check_pending_keys(_checker_t *checker)
        {
            for (uint32_t index = 0; index < checker->pending_keys.count && !checker->refused; index++)
            {
                const _pending_key_t &pending = checker->pending_keys.data[index];
                PYCO_SCRIPT_UNUSED(_key_is_hashable(checker, pending.key, pending.range));
            }
            core::clear(&checker->pending_keys);
            checker->keys_at_once = true;
        }

        // The most a fixed array's length is held as: 2^31, past which its size reaches E9915's 2^31 bytes whatever its
        // element (each at least a byte), so a length beyond it is held there and reported by the size.
        constexpr uint64_t _LENGTH_HELD_MOST = uint64_t{1} << 31;

        // Whether a length's expression holds a call, by its syntax: an arguments suffix anywhere in its subtree, which
        // stands from its first leaf to itself, since a node's children are made before it. A conversion's counts too,
        // and folds at its check.
        static bool _holds_call(const _context_t &context, uint32_t node)
        {
            uint32_t first = node;
            while (syntax::child_count(context.tree, first) > 0)
            {
                first = syntax::child(context.tree, first, 0);
            }
            for (uint32_t index = first; index <= node; index++)
            {
                if (_kind(context, index) == syntax::node_kind_t::arguments)
                {
                    return true;
                }
            }
            return false;
        }

        // A length that calls (18, 04-2): its node of the walk, one a (file, node), made at its first reading and
        // resolved nested there in the type's context (R15), as a body's constant is; a type resolved again, an
        // instance's among them, reads the same node, computed once (R21). 0 when refused.
        static symbol_t _length_symbol(_checker_t *checker, const _context_t &context, uint32_t length_node)
        {
            uint64_t key = (uint64_t{context.file} << 32) | length_node;
            const symbol_t *found = core::find(&checker->lengths, key);
            symbol_t length = found != nullptr ? *found : symbol_t{0};
            if (length._value == 0)
            {
                length = _add_symbol(checker, {.kind = symbol_kind_t::length, .name = {0}, .module = context.module, ._place = {.file = context.file, .node = length_node, .name_node = length_node}, .type = TYPE_ERROR,
                                               .target = checker->owner});
                if (length._value == 0 || !core::insert(&checker->lengths, key, length))
                {
                    _refused(checker);
                    return {0};
                }
            }
            // Asked for again, a need's edge or a node already resolved (`_resolve_constant`); first, resolved now.
            const _context_t *outer = checker->local_context;
            checker->local_context = &context;
            _resolve_constant(checker, length);
            checker->local_context = outer;
            return checker->refused ? symbol_t{0} : length;
        }

        type_t _fixed_type(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            type_t element = _resolve_type(checker, context, syntax::child(context.tree, node, 1));
            uint32_t length_node = syntax::child(context.tree, node, 0);
            // A length that calls is a node of the walk (04-2), its value its run's: in error, or still open in a cycle
            // whose E0210 follows, it gives the error type quietly. Any other folds where it stands.
            bool calls = _holds_call(context, length_node);
            _operand_t length = ERROR_OPERAND;
            if (calls)
            {
                symbol_t made = _length_symbol(checker, context, length_node);
                const symbol_row_t *row = made._value != 0 ? &_row(checker, made) : nullptr;
                length = row != nullptr && !(row->flags & SYMBOL_ERRONEOUS) ? _operand_t{.type = row->type, .value = row->value} : ERROR_OPERAND;
            }
            else
            {
                length = _length_operand(checker, context, length_node);
            }
            // Any integer type, an untyped constant as it stands: a distinct type's or an enum's is no integer here
            // (16, R34), asked before the predicates, which take neither.
            const type_table_t *types = &checker->model->types;
            bool untyped = same(length.type, TYPE_UNTYPED_INTEGER);
            bool integer = untyped || (!is_distinct(types, length.type) && !is_enumeration(types, length.type) && is_integer(types, length.type));
            if (same(length.type, TYPE_ERROR))
            {
                return TYPE_ERROR; // reported
            }
            if (!integer)
            {
                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node)); // valued or not (AQ542)
                return TYPE_ERROR;
            }
            if (length.value._value == 0)
            {
                // A call's run that did not end is reported where it trapped; any other with no value is no constant.
                if (!calls)
                {
                    diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, length_node));
                }
                return TYPE_ERROR;
            }
            const constant_t &value = _constant(checker, length.value);
            if (untyped ? value.integer.negative && !core::is_zero(value.integer) : is_signed(types, length.type) && static_cast<int64_t>(value.bits) < 0)
            {
                diagnostics::report(checker->diagnostics, code_t::e0913, _range(context, length_node));
                return TYPE_ERROR;
            }
            uint64_t held = untyped ? (value.integer.magnitude.high != 0 || value.integer.magnitude.low > _LENGTH_HELD_MOST ? _LENGTH_HELD_MOST : value.integer.magnitude.low) : (value.bits > _LENGTH_HELD_MOST ? _LENGTH_HELD_MOST : value.bits);
            if (same(element, TYPE_ERROR))
            {
                return TYPE_ERROR;
            }
            type_t fixed = TYPE_ERROR;
            if (!intern_fixed(&checker->model->types, element, static_cast<uint32_t>(held), &fixed))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            return fixed;
        }

        type_t _enumeration_type(_checker_t *checker, symbol_t enumeration)
        {
            _declared_t &declared = core::at(&checker->declared, enumeration._value);
            if (declared.type_state == _resolution_state_t::resolved)
            {
                return _row(checker, enumeration).type;
            }
            core::array_t<symbol_t> &path = checker->definitions_path;
            if (declared.type_state == _resolution_state_t::visiting)
            {
                // Its underlying type names itself through an alias (`e :: enum a`, `a :: e`); off the path only past a
                // refusal, which reports nothing more.
                uint32_t from = path.count;
                while (from > 0 && core::at(&path, from - 1)._value != enumeration._value)
                {
                    from--;
                }
                if (from > 0)
                {
                    _definition_cycle(checker, from - 1);
                }
                return TYPE_ERROR;
            }
            declared.type_state = _resolution_state_t::visiting;
            if (!core::push(&path, enumeration))
            {
                _refused(checker);
                return TYPE_ERROR;
            }
            const symbol_row_t &row = _row(checker, enumeration);
            _context_t context = _context(checker, place_of(row).file);
            // The underlying type: a name after the enum's, `int` without one; E0710 for one that is not an integer
            // type, the enum then `int`'s so its cases are still checked (V3). An enum with payloads has none (R9): a
            // name there is E0710 too, its cases unnumbered.
            uint32_t name_index = _past_annotations(context, place_of(row).node);
            // A generic enum's instance (03 R8): its underlying type after the type parameters.
            uint32_t at = name_index + 1;
            at += at < syntax::child_count(context.tree, place_of(row).node) && _kind(context, syntax::child(context.tree, place_of(row).node, at)) == syntax::node_kind_t::type_parameters ? 1 : 0;
            uint32_t written = at < syntax::child_count(context.tree, place_of(row).node) ? syntax::child(context.tree, place_of(row).node, at) : 0;
            bool payloads = _has_payload(context, place_of(row).node);
            type_t underlying = payloads ? TYPE_NONE : TYPE_INT32;
            if (payloads && written != 0 && _kind(context, written) == syntax::node_kind_t::name)
            {
                diagnostics::report(checker->diagnostics, code_t::e0710, _range(context, written));
            }
            else if (written != 0 && _kind(context, written) == syntax::node_kind_t::name)
            {
                symbol_t owner = checker->owner;
                checker->owner = enumeration;
                type_t resolved = _resolve_type(checker, context, written);
                checker->owner = owner;
                const type_table_t *types = &checker->model->types;
                bool integer = !is_distinct(types, resolved) && !is_enumeration(types, resolved) && is_integer(types, resolved);
                if (integer)
                {
                    underlying = resolved;
                }
                else if (!same(resolved, TYPE_ERROR))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0710, _range(context, written));
                }
            }
            if (core::at(&checker->declared, enumeration._value).type_state == _resolution_state_t::visiting)
            {
                type_t interned = TYPE_ERROR;
                core::view_t<const type_t> arguments = _instance_arguments(checker, enumeration);
                bool kept = arguments.count == 0 ? intern_enumeration(&checker->model->types, enumeration._value, underlying, core::text_of(checker->interner, _row(checker, enumeration).name), &interned)
                                                 : _intern_enumeration_instance(checker, enumeration, underlying, arguments, &interned);
                if (!kept)
                {
                    _refused(checker);
                }
                _row(checker, enumeration).type = interned;
                uint32_t cases = _row(checker, enumeration).field_count;
                for (uint32_t index = 0; index < cases; index++)
                {
                    _row(checker, {enumeration._value + 1 + index}).type = interned;
                }
                core::at(&checker->declared, enumeration._value).type_state = _resolution_state_t::resolved;
            }
            path.count--;
            return _row(checker, enumeration).type;
        }

        // ---- structs ------------------------------------------------------------------------------------------------

        // One past an enum's last payload field: its last case's fields' end (each case's `first_field` is set, its
        // fields or none), or its own first field when it has no case.
        uint32_t _payload_end(_checker_t *checker, symbol_t enumeration)
        {
            const symbol_row_t &row = _row(checker, enumeration);
            if (row.field_count == 0)
            {
                return row.first_field;
            }
            const symbol_row_t &last = _row(checker, {enumeration._value + row.field_count});
            return last.first_field + last.field_count;
        }

        // A field's type node: past its annotations and its name.
        uint32_t _field_type_node(const _context_t &context, uint32_t field)
        {
            return syntax::child(context.tree, field, _past_annotations(context, field) + 1);
        }

        // Each struct's fields typed (06), and each enum's payload fields (07), the struct or the enum the owner of
        // what a field's type names, for W0203. A field of a type in error is in error itself, so its uses are quiet. A
        // payload field's type follows its name (`radius float`), as a struct field's does.
        static symbol_t _owner_record(_checker_t *checker, symbol_t field);

        static void _field_types(_checker_t *checker, uint32_t collected)
        {
            for (uint32_t index = checker->model->first_declared; index < collected && !checker->refused; index++)
            {
                symbol_kind_t kind = core::at(&checker->model->symbols, index).kind;
                if (kind != symbol_kind_t::structure && kind != symbol_kind_t::enumeration)
                {
                    continue;
                }
                const symbol_row_t structure = core::at(&checker->model->symbols, index);
                uint32_t first = kind == symbol_kind_t::structure ? index + 1 : structure.first_field;
                uint32_t last = kind == symbol_kind_t::structure ? index + structure.field_count : _payload_end(checker, {index}) - 1;
                for (uint32_t field = first; field <= last && field >= first && !checker->refused; field++)
                {
                    PYCO_SCRIPT_UNUSED(_field_type_walked(checker, {field}));
                }
            }
        }

        type_t _field_type_walked(_checker_t *checker, symbol_t field)
        {
            _resolve_constant(checker, {field._value | _TYPE_NODE});
            return _row(checker, field).type;
        }

        type_t _definition_type_walked(_checker_t *checker, symbol_t definition)
        {
            _resolve_constant(checker, {definition._value | _TYPE_NODE});
            // A walk the allocator stopped leaves its nodes unfinished, which nothing reads past it (the refusal sweep:
            // a definition left visiting off the path).
            return checker->refused ? TYPE_ERROR : _definition_type(checker, definition);
        }

        // A type node's resolution (R34), its dependencies resolved first by the walk: an alias's or a distinct type's
        // by `_definition_type`, whose own path still finds an alias cycle (E1601); a field's, a struct's or a
        // payload's, the struct or the enum the owner of what its type names (W0203). A field of a type in error is in
        // error itself, so its uses are quiet. Each once: a field's `type_state` marks it, as an alias's does.
        void _resolve_node_type(_checker_t *checker, symbol_t symbol)
        {
            symbol_kind_t kind = _row(checker, symbol).kind;
            if (kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type)
            {
                PYCO_SCRIPT_UNUSED(_definition_type(checker, symbol));
                return;
            }
            _declared_t &declared = core::at(&checker->declared, symbol._value);
            if (kind != symbol_kind_t::field || declared.type_state == _resolution_state_t::resolved)
            {
                return;
            }
            declared.type_state = _resolution_state_t::resolved;
            const symbol_row_t row = _row(checker, symbol);
            _context_t context = _context(checker, place_of(row).file);
            // A field of a generic type's instance names its generic's parameters, bound to the instance's arguments
            // where `_type_instance` resolves it (03 R8).
            const symbol_row_t &record = _row(checker, _owner_record(checker, symbol));
            context.generic = (record.flags & SYMBOL_INSTANCE) ? record.target : symbol_t{0};
            symbol_t owner = checker->owner;
            checker->owner = _owner_record(checker, symbol);
            type_t type = _resolve_type(checker, context, _field_type_node(context, place_of(row).node));
            checker->owner = owner;
            symbol_row_t &resolved = _row(checker, symbol);
            resolved.type = type;
            resolved.flags |= same(type, TYPE_ERROR) ? SYMBOL_ERRONEOUS : 0u;
        }

        // A record's fields by value, the symbols from `*first` (005/03 R1): a struct's, right after it, and an enum's,
        // every case's payload fields, after its cases, the first case's first.
        static uint32_t _record_fields(_checker_t *checker, symbol_t record, uint32_t *first)
        {
            const symbol_row_t &row = _row(checker, record);
            if (row.kind == symbol_kind_t::structure)
            {
                *first = record._value + 1;
                return row.field_count;
            }
            *first = row.first_field;
            return _payload_end(checker, record) - row.first_field;
        }

        // The record a field is one of: a struct, or a payload field's case's enum.
        static symbol_t _owner_record(_checker_t *checker, symbol_t field)
        {
            symbol_t target = _row(checker, field).target;
            return _row(checker, target).kind == symbol_kind_t::enum_case ? _row(checker, target).target : target;
        }

        // An edge of containment: a record's field, and a record it holds by value. A dynamic array holds its elements
        // elsewhere, so no edge passes through one (06 R25): a type that holds an array of itself has no cycle, and its
        // array is laid out as a word whatever the element.
        struct _containment_edge_t
        {
            symbol_t field;
            symbol_t held;
        };

        // Whether a symbol is a generic type's own instance, the one at its own parameters, made right after them
        // (03 R8).
        static bool _is_own_instance(_checker_t *checker, uint32_t index)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, index);
            if (!(row.flags & SYMBOL_INSTANCE) || row.target._value == 0)
            {
                return false;
            }
            const symbol_row_t &generic = _row(checker, row.target);
            return generic.kind == symbol_kind_t::generic_type && generic.field_count > 0 && generic.first_field + generic.field_count == index;
        }

        // Whether a symbol is an instance's copy of its generic, a function's, a method's or any type's but the own
        // instance's: what its generic's code breaks is reported at the generic, once, so no pass over the module's
        // symbols judges it (AQ547: one an alias's length asks for is made before those passes).
        static bool _is_copy(_checker_t *checker, uint32_t index)
        {
            return (core::at(&checker->model->symbols, index).flags & SYMBOL_INSTANCE) != 0 && !_is_own_instance(checker, index);
        }

        // Whether a symbol is a record, a struct or an enum with payloads (005/03 R1).
        // By its syntax, so containment by shape knows it before any type is resolved (R34).
        static bool _is_record(_checker_t *checker, uint32_t index)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, index);
            // Any other instance of a generic type is laid out on demand from its types (`_instance_layout`, 03 R8),
            // held where it is written; its generic's own instance stands for the generic in the walks by shape, its
            // fields' shapes with the parameters free, so a generic that holds itself by value is E0603's.
            if (_is_copy(checker, index))
            {
                return false;
            }
            return row.kind == symbol_kind_t::structure || (row.kind == symbol_kind_t::enumeration && has_place(row) && _has_payload(_context(checker, place_of(row).file), place_of(row).node));
        }

        // The generic type whose own instance a field is of, whose parameters its type names (03 R8); 0 for any other.
        static symbol_t _field_generic(_checker_t *checker, symbol_t field)
        {
            symbol_t owner = _owner_record(checker, field);
            return owner._value != 0 && _is_own_instance(checker, owner._value) ? _row(checker, owner).target : symbol_t{0};
        }

        // The records a field holds by value, each an edge from it: a struct or an enum with payloads, through an
        // optional's value, a result's success values and error (005/04 R1) and a fixed array's element (005/06 R2), by
        // a stack of the types still to open (K3). The walk stops at a dynamic array's word (06 R25): its element is
        // elsewhere, held by no edge, and laid out on its own record's turn. False when it is refused.
        static bool _held_records(_checker_t *checker, symbol_t field, core::array_t<type_t> *pending, core::array_t<_containment_edge_t> *edges)
        {
            const symbol_row_t &row = _row(checker, field);
            const type_table_t *types = &checker->model->types;
            if (_field_in_error(row))
            {
                return true;
            }
            core::clear(pending);
            bool kept = _type_walk(checker) && core::push(pending, row.type);
            while (kept && pending->count > 0)
            {
                type_t held = representation(types, pending->data[--pending->count]); // a distinct struct holds its base
                if (held._value < BUILT_IN_TYPE_COUNT || _type_met(checker, held))
                {
                    continue; // opened once a field, however many places share it
                }
                if (is_optional(types, held))
                {
                    kept = core::push(pending, optional_value(types, held));
                }
                else if (is_fixed(types, held))
                {
                    kept = core::push(pending, fixed_element(types, held));
                }
                else if (is_result(types, held))
                {
                    type_t success = result_success(types, held);
                    kept = core::push(pending, result_error(types, held));
                    if (kind_of(types, success) != type_kind_t::results)
                    {
                        kept = kept && core::push(pending, success);
                        continue;
                    }
                    for (uint32_t index = result_count(types, success); index > 0 && kept; index--)
                    {
                        kept = core::push(pending, result_at(types, success, index - 1));
                    }
                }
                else if (is_structure(types, held) || (is_enumeration(types, held) && has_payloads(types, held)))
                {
                    // A generic type's instance is opened where it is held, its fields' types in its place (03 R8),
                    // so the field reaches the records its arguments are; the shapes' walk found no cycle by value
                    // through it, so the opening ends.
                    symbol_t record = is_structure(types, held) ? _structure_of(checker, held) : symbol_t{enumeration_symbol(types, held)};
                    if (_is_host(checker, record))
                    {
                        continue; // its layout is given
                    }
                    if (!(_row(checker, record).flags & SYMBOL_INSTANCE))
                    {
                        kept = core::push(edges, _containment_edge_t{.field = field, .held = record});
                        continue;
                    }
                    uint32_t from = 0;
                    uint32_t count = _record_fields(checker, record, &from);
                    for (uint32_t member = from; member < from + count && kept; member++)
                    {
                        const symbol_row_t &opened = _row(checker, {member});
                        kept = _field_in_error(opened) || core::push(pending, opened.type);
                    }
                }
            }
            return kept;
        }

        // A type's layout as a field holds it: a scalar's, an earlier record's, or an optional's around its value's
        // (005/04 R5), alignment 0 when it has none (R12). An optional is laid out as bytecode lays it out, around its
        // `some` payload, a struct of its value, so it is two levels deeper than its value (R17), as an enum with
        // payloads is. An optional's nesting is the parser's, which bounds it.
        //
        // With no `layouts` it is measured by the types alone (AQ583), every one of them typed, as a run's closure
        // holds them: no instance is completed, no record asked for by need and no limit said, so the answer never
        // turns on how far the check has come. One past E9918 or E9915 is none then, which ends the measure at once.
        static bytecode::layout_t _instance_layout(_checker_t *checker, symbol_t record, core::array_t<bytecode::layout_t> *layouts);
        static bytecode::layout_t _record_layout_needed(_checker_t *checker, symbol_t record);
        static bytecode::layout_t _record_measured(_checker_t *checker, symbol_t record);

        // A layout past E9918's depth or E9915's size. One in error, of no bytes, is past neither, its report made.
        static bool _past_limits(const bytecode::layout_t &layout)
        {
            return layout.alignment != 0 && (layout.depth > bytecode::RECORD_DEPTH_MAXIMUM || layout.size > STRUCT_BYTES_MAXIMUM);
        }

        static bytecode::layout_t _type_layout_made(_checker_t *checker, type_t held, core::array_t<bytecode::layout_t> *layouts);

        // Made once a type (AQ564: `r2 :: r1 or r1` made each side's anew, twice the work a line). One that is none is
        // made again, since a record it holds may be laid out yet. A type past E9918's depth by its own levels is that
        // deep with nothing under it laid out, so no chain of names is followed further than that (K3).
        static bytecode::layout_t _type_layout(_checker_t *checker, type_t type, core::array_t<bytecode::layout_t> *layouts)
        {
            const type_table_t *types = &checker->model->types;
            type_t held = lowered(types, type); // a distinct type's is its base's, a plain enum's its integer's
            if (!is_optional(types, held) && !is_result(types, held) && !is_fixed(types, held))
            {
                return _type_layout_made(checker, held, layouts);
            }
            bytecode::layout_t layout = {.size = 1, .alignment = 1, .depth = levels_of(types, held)};
            if (layout.depth <= bytecode::RECORD_DEPTH_MAXIMUM)
            {
                const bytecode::layout_t *known = core::find(&checker->type_layouts, held._value);
                layout = known != nullptr ? *known : _type_layout_made(checker, held, layouts);
                if (known == nullptr && layout.alignment != 0 && !core::insert(&checker->type_layouts, held._value, layout))
                {
                    _refused(checker);
                }
            }
            return layouts == nullptr && _past_limits(layout) ? bytecode::layout_t{.size = 0, .alignment = 0} : layout;
        }

        static bytecode::layout_t _type_layout_made(_checker_t *checker, type_t held, core::array_t<bytecode::layout_t> *layouts)
        {
            const type_table_t *types = &checker->model->types;
            if (is_optional(types, held))
            {
                bytecode::layout_t value = _type_layout(checker, optional_value(types, held), layouts);
                return value.alignment == 0 ? value : bytecode::lay_out_optional(bytecode::lay_out({.data = &value, .count = 1}, nullptr), nullptr);
            }
            if (is_result(types, held))
            {
                // An enum with payloads of two cases (005/04 R5), `ok` its success values as a struct and `failed` its
                // error, so two levels deeper than what it holds, as an enum is (R17).
                type_t success = result_success(types, held);
                bool several = kind_of(types, success) == type_kind_t::results;
                uint32_t count = several ? result_count(types, success) : 1;
                core::array_t<bytecode::layout_t> values = {.allocator = checker->allocator};
                for (uint32_t index = 0; index < count; index++)
                {
                    bytecode::layout_t value = _type_layout(checker, several ? result_at(types, success, index) : success, layouts);
                    if (value.alignment == 0 || !core::push(&values, value))
                    {
                        if (value.alignment != 0)
                        {
                            _refused(checker);
                        }
                        core::destroy(&values);
                        return {.size = 0, .alignment = 0};
                    }
                }
                bytecode::layout_t error = _type_layout(checker, result_error(types, held), layouts);
                bytecode::layout_t laid = error;
                if (error.alignment != 0)
                {
                    const bytecode::layout_t payloads[2] = {bytecode::lay_out({.data = values.data, .count = values.count}, nullptr), bytecode::lay_out({.data = &error, .count = 1}, nullptr)};
                    laid = bytecode::lay_out_enumeration({.data = payloads, .count = 2}, nullptr);
                }
                core::destroy(&values);
                return laid;
            }
            if (is_structure(types, held) || is_enumeration(types, held))
            {
                symbol_t record = is_structure(types, held) ? _structure_of(checker, held) : symbol_t{enumeration_symbol(types, held)};
                if (layouts == nullptr || _is_host(checker, record))
                {
                    return _record_measured(checker, record);
                }
                if (core::at(&checker->model->symbols, record._value).flags & SYMBOL_INSTANCE)
                {
                    return _instance_layout(checker, record, layouts);
                }
                if (layouts == &checker->layouts && !checker->instances_laid_out)
                {
                    return _record_layout_needed(checker, record); // before containment's end, by need (006/04 R17)
                }
                return core::at(layouts, record._value);
            }
            if (same(held, TYPE_STRING))
            {
                return {.size = 8, .alignment = 8, .depth = 0}; // one word, its bytes elsewhere (20, 005/05 R1)
            }
            if (is_array(types, held))
            {
                // One word, its elements elsewhere (005/06 R1), one level deep whatever its element (06 R25, E9918), as
                // the block's array record is: the element's record is laid out on its own turn, which a type that
                // holds an array of itself puts after this one. (AQ166: a struct's array field fell to the scalar arm,
                // whose fallback lays it out in no bytes.)
                return {.size = 8, .alignment = 8, .depth = 1};
            }
            if (is_map(types, held))
            {
                // One word, its keys and values in its block (005/07 R1), one level deep whatever they are, as the
                // block's map record is and as the shape walk counts a map type (AQ166's lesson: a struct's map field
                // fell to the scalar arm).
                return {.size = 8, .alignment = 8, .depth = 1};
            }
            if (is_vector(types, held))
            {
                // Its components as a struct's fields, as the block lays its record out (005/08 R2; AQ278: it fell to
                // the scalar arm, whose fallback lays it out in no bytes, as AQ166's array did).
                bytecode::layout_t component = bytecode::scalar_layout(static_cast<bytecode::type_t>(vector_component(types, held)._value - TYPE_BOOL._value));
                const bytecode::layout_t components[4] = {component, component, component, component};
                return bytecode::lay_out({.data = components, .count = vector_count(types, held)}, nullptr);
            }
            if (is_quaternion(types, held) || is_matrix(types, held))
            {
                // A `quat`'s four `float`s as a vector's components; a matrix's columns, each a `vec` of its count
                // laid out as above, so it is a level deeper (005/08-2, R2).
                bytecode::layout_t component = bytecode::scalar_layout(static_cast<bytecode::type_t>(TYPE_FLOAT32._value - TYPE_BOOL._value));
                const bytecode::layout_t components[4] = {component, component, component, component};
                bytecode::layout_t column = bytecode::lay_out({.data = components, .count = is_matrix(types, held) ? matrix_count(types, held) : 4}, nullptr);
                if (is_quaternion(types, held))
                {
                    return column;
                }
                const bytecode::layout_t columns[4] = {column, column, column, column};
                return bytecode::lay_out({.data = columns, .count = matrix_count(types, held)}, nullptr);
            }
            if (is_fixed(types, held))
            {
                // Inline (005/06 R2), as bytecode lays it out; none while its element has none.
                bytecode::layout_t element = _type_layout(checker, fixed_element(types, held), layouts);
                return element.alignment == 0 ? element : bytecode::lay_out_fixed(element, fixed_length(types, held));
            }
            // The rest by kind, every kind named with no fallback (AQ295's way), so a kind added is a compile error
            // here and never falls to the scalar arm, whose layout has no bytes (AQ166's array, AQ278's vector, AQ439's
            // interface: a field of none judged E9915 and E9918 on nothing).
            switch (kind_of(types, held))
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
                return bytecode::scalar_layout(static_cast<bytecode::type_t>(held._value - TYPE_BOOL._value));
            case type_kind_t::interface:
                // Two words, its block's address and its table's, one level deep whatever it holds, as the block's
                // interface record is (006/02 R1, layout.cpp).
                return {.size = 16, .alignment = 8, .depth = 1};
            case type_kind_t::handle:
                return bytecode::scalar_layout(bytecode::type_t::uint64); // 64 bits, whatever the host keeps in them (20)
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::span:
            case type_kind_t::parameter: // laid out per instance, never in its generic (03 R8)
                // No field's type: a function value and a span are no field's (E1103), the rest no value's.
                return {.size = 0, .alignment = 0};
            case type_kind_t::string:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
                PYCO_SCRIPT_ASSERT(false, "a kind laid out above");
                return {.size = 0, .alignment = 0};
            }
            return {.size = 0, .alignment = 0};
        }

        // A record's layout from its fields' (R12), each a scalar's or an earlier record's; false when a field is in
        // error or holds a record that has none, so a record around an error is not reported again. An enum's is 20's
        // (005/03 R9): each case's payload laid out as a struct, then `lay_out_enumeration` over them.
        static bool _layout(_checker_t *checker, symbol_t record, core::array_t<bytecode::layout_t> *layouts, bytecode::layout_t *layout, core::array_t<bytecode::layout_t> *fields);

        // A generic type's instance's layout (03 R8), from its fields' types, once, kept in `layouts` at its symbol:
        // none for one whose arguments mention a parameter, or that holds itself by value. E9915 and E9918 past their
        // limits, at the place that asked for it, its note naming it (R4, AQ453).
        static bytecode::layout_t _instance_layout(_checker_t *checker, symbol_t record, core::array_t<bytecode::layout_t> *layouts)
        {
            // Its fields typed first, by need (AQ472, condition d); one still being typed is in its own cycle by value,
            // containment's error, laid out in no bytes quietly.
            if (!_instance_completed(checker, record))
            {
                return {.size = 0, .alignment = 0};
            }
            const symbol_row_t row = _row(checker, record);
            if (mentions_parameter(&checker->model->types, row.type) || same(row.type, TYPE_ERROR))
            {
                return {.size = 0, .alignment = 0};
            }
            uint32_t needed = checker->model->symbols.count;
            if ((layouts->count < needed && (!core::reserve_grown(layouts, needed) || !core::resize(layouts, needed))) || (checker->laid.count < needed && (!core::reserve_grown(&checker->laid, needed) || !core::resize(&checker->laid, needed))))
            {
                _refused(checker);
                return {.size = 0, .alignment = 0};
            }
            if (checker->laid.data[record._value] != _laid_t::none)
            {
                // One being laid out holds itself.
                return checker->laid.data[record._value] == _laid_t::done ? layouts->data[record._value] : bytecode::layout_t{.size = 0, .alignment = 0};
            }
            checker->laid.data[record._value] = _laid_t::started;
            core::array_t<bytecode::layout_t> fields = {.allocator = checker->allocator};
            bytecode::layout_t layout = {.size = 0, .alignment = 0};
            bool laid = _layout(checker, record, layouts, &layout, &fields);
            core::destroy(&fields);
            bool deep = laid && layout.depth > bytecode::RECORD_DEPTH_MAXIMUM;
            bool limited = laid && (deep || layout.size > STRUCT_BYTES_MAXIMUM);
            if (limited)
            {
                _instance_limit(checker, record, deep ? code_t::e9918 : code_t::e9915);
                layout = {.size = 0, .alignment = 0};
            }
            layouts->data[record._value] = layout;
            checker->laid.data[record._value] = limited ? _laid_t::limited : _laid_t::done;
            return layout;
        }

        // A record's layout before containment has laid the records out (006/04 R17): its fields typed through the walk
        // first, then laid out as containment lays it, once. A record holding itself, or deeper than E9918 allows,
        // is laid out in no bytes quietly: containment reports it at its own end, where it stands. Bounded past
        // E9918's depth, so the recursion is too (K3).
        static bytecode::layout_t _record_layout_needed(_checker_t *checker, symbol_t record)
        {
            uint32_t needed = checker->model->symbols.count;
            if ((checker->layouts.count < needed && (!core::reserve_grown(&checker->layouts, needed) || !core::resize(&checker->layouts, needed))) || (checker->laid.count < needed && (!core::reserve_grown(&checker->laid, needed) || !core::resize(&checker->laid, needed))))
            {
                _refused(checker);
                return {.size = 0, .alignment = 0};
            }
            if (checker->laid.data[record._value] != _laid_t::none)
            {
                // One being laid out holds itself.
                return checker->laid.data[record._value] == _laid_t::done ? checker->layouts.data[record._value] : bytecode::layout_t{.size = 0, .alignment = 0};
            }
            if ((_row(checker, record).flags & SYMBOL_ERRONEOUS) || checker->laying_depth > bytecode::RECORD_DEPTH_MAXIMUM + 1)
            {
                return {.size = 0, .alignment = 0};
            }
            checker->laid.data[record._value] = _laid_t::started;
            checker->laying_depth++;
            uint32_t from = 0;
            uint32_t count = _record_fields(checker, record, &from);
            for (uint32_t field = from; field < from + count && !checker->refused; field++)
            {
                PYCO_SCRIPT_UNUSED(_field_type_walked(checker, {field}));
            }
            core::array_t<bytecode::layout_t> fields = {.allocator = checker->allocator};
            bytecode::layout_t layout = {.size = 0, .alignment = 0};
            bool laid = !checker->refused && _layout(checker, record, &checker->layouts, &layout, &fields);
            core::destroy(&fields);
            checker->laying_depth--;
            if (!laid || _past_limits(layout))
            {
                layout = {.size = 0, .alignment = 0};
            }
            checker->layouts.data[record._value] = layout;
            checker->laid.data[record._value] = _laid_t::done;
            return layout;
        }

        // A record's layout by the types alone, kept once found (`_type_layout` with no `layouts`). Followed no deeper
        // than E9918 allows, past which it's none, so the recursion is bounded (K3) and one that holds itself ends.
        static bytecode::layout_t _record_measured(_checker_t *checker, symbol_t record)
        {
            if (const bytecode::layout_t *known = core::find(&checker->measured, record._value))
            {
                return *known;
            }
            bytecode::layout_t layout = {.size = 0, .alignment = 0};
            if (checker->measuring_depth <= bytecode::RECORD_DEPTH_MAXIMUM)
            {
                checker->measuring_depth++;
                core::array_t<bytecode::layout_t> fields = {.allocator = checker->allocator};
                bool laid = _layout(checker, record, nullptr, &layout, &fields);
                core::destroy(&fields);
                checker->measuring_depth--;
                layout = laid && !_past_limits(layout) ? layout : bytecode::layout_t{.size = 0, .alignment = 0};
                if (layout.alignment != 0 && !core::insert(&checker->measured, record._value, layout))
                {
                    _refused(checker);
                }
            }
            return layout;
        }

        void _lay_out_instance(_checker_t *checker, symbol_t instance)
        {
            if (checker->instances_laid_out)
            {
                PYCO_SCRIPT_UNUSED(_instance_layout(checker, instance, &checker->layouts));
            }
        }

        // A struct's layout as it is given (plans/007-boundary 01 H5), `laid` the one its fields' types give, whose
        // depth stays: its row names the words, a test's door asked for them where it has none yet. False when an
        // allocator refuses.
        static bool _given_layout(_checker_t *checker, symbol_t record, core::view_t<const bytecode::layout_t> fields, bytecode::layout_t *laid)
        {
            core::array_t<uint32_t> *words = &checker->model->layout_words;
            const layout_giver_t &giver = checker->options->layouts;
            if (_row(checker, record).declared == 0 && giver.give != nullptr)
            {
                uint32_t first = words->count;
                if (!giver.give(giver.user_data, checker->model, record, fields, words))
                {
                    _refused(checker);
                    return false;
                }
                PYCO_SCRIPT_ASSERT(words->count == first || words->count == first + bytecode::DECLARED_LAYOUT_WORDS + fields.count, "a size, an alignment and an offset for each field, or nothing");
                _row(checker, record).declared = words->count == first ? 0 : first + 1;
            }
            uint32_t declared = _row(checker, record).declared;
            if (declared != 0)
            {
                laid->size = core::at(words, declared - 1);
                laid->alignment = core::at(words, declared);
            }
            return true;
        }

        static bool _layout(_checker_t *checker, symbol_t record, core::array_t<bytecode::layout_t> *layouts, bytecode::layout_t *layout, core::array_t<bytecode::layout_t> *fields)
        {
            const symbol_row_t &row = _row(checker, record);
            bool enumeration = row.kind == symbol_kind_t::enumeration;
            uint32_t groups = enumeration ? row.field_count : 1;
            core::array_t<bytecode::layout_t> payloads = {.allocator = checker->allocator};
            bool laid_out = true;
            for (uint32_t group = 0; group < groups && laid_out; group++)
            {
                // A copy: a part laid out by need types its own fields, which may make an instance, and so move the
                // symbols (AQ587).
                const symbol_row_t holder = enumeration ? _row(checker, {record._value + 1 + group}) : row;
                uint32_t first = enumeration ? holder.first_field : record._value + 1;
                core::clear(fields);
                for (uint32_t field = first; field < first + holder.field_count && laid_out; field++)
                {
                    const symbol_row_t &member = _row(checker, {field});
                    bytecode::layout_t own = _field_in_error(member) ? bytecode::layout_t{.size = 0, .alignment = 0} : _type_layout(checker, member.type, layouts);
                    laid_out = own.alignment != 0;
                    if (laid_out && !core::push(fields, own))
                    {
                        _refused(checker);
                        laid_out = false;
                    }
                }
                bytecode::layout_t laid = bytecode::lay_out({.data = fields->data, .count = fields->count}, nullptr);
                if (laid_out && enumeration && holder.field_count > 0 && !core::push(&payloads, laid))
                {
                    _refused(checker);
                    laid_out = false;
                }
                if (laid_out && !enumeration)
                {
                    laid_out = _given_layout(checker, record, {.data = fields->data, .count = fields->count}, &laid);
                    *layout = laid;
                }
            }
            if (laid_out && enumeration)
            {
                *layout = bytecode::lay_out_enumeration({.data = payloads.data, .count = payloads.count}, nullptr);
            }
            core::destroy(&payloads);
            return laid_out;
        }

        // A record's edges of containment, its fields' held records in field order (`_held_records`), from `first` on.
        struct _edges_t
        {
            const _containment_edge_t *edges;
            const uint32_t *first; // a record's first edge, and the next record's after its last
        };

        // Containment's two walks (`_check_containment`): by value alone, for E0603, then through dynamic arrays too,
        // over the records the first left sound, for each record's layout after every record it holds.
        enum class _walk_t : uint8_t
        {
            by_value,
            shaped,   // by shape, every edge to a record not in error: R25 and E9918's depth (R34)
            laid_out, // by the types, once resolved: the layouts and E9915
        };

        // ---- containment by shape (005/06 R34) -------------------------------------------------------------------

        // A step of a type's shape: its syntax at `node` of `file`, and the levels of depth its holders add above it,
        // as `_type_layout` counts them: two for `?T` and `T or E`, one for `[N]T`.
        struct _shape_item_t
        {
            uint32_t file;
            uint32_t node;
            uint32_t added;
            uint32_t generic; // the generic type whose fields it is part of, whose parameters its names name; 0 for none
            // The levels above the first alias, distinct type or instance on the way to it, plus 1; 0 for none. That
            // one is judged where it stands, so when it is past E9918's depth by itself, what holds it is quiet
            // (AQ569). An instance in a generic's own fields is none: it may name a parameter, and then it has no
            // layout of its own.
            uint32_t judged;
        };

        // A record a shape reaches by value, the levels above it, and its step's `judged`.
        struct _shape_reach_t
        {
            symbol_t held;
            uint32_t added;
            uint32_t judged;
        };

        // `levels` of depth reached through `judged`: whether the type that begins there is past E9918's by itself.
        static bool _judged_past(uint32_t judged, uint32_t levels)
        {
            return judged != 0 && levels - (judged - 1) > bytecode::RECORD_DEPTH_MAXIMUM;
        }

        // Anything but a record at a step's end, `levels` deep: the most of them in `*leaf`, or UINT32_MAX.
        static void _shape_leaf(const _shape_item_t &item, uint32_t levels, uint32_t *leaf)
        {
            uint32_t reached = _judged_past(item.judged, levels) ? UINT32_MAX : levels;
            *leaf = reached > *leaf ? reached : *leaf;
        }

        // What a type's name names, a name's or a qualified name's; 0 for any other form, a generic's instance among
        // them.
        static symbol_t _shape_named(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            syntax::node_kind_t kind = _kind(context, node);
            if (kind == syntax::node_kind_t::name)
            {
                return _meaning(checker, _lookup(checker, context, _name(context, node)));
            }
            symbol_t module = {0};
            if (kind == syntax::node_kind_t::postfix && syntax::child_count(context.tree, node) == 2 && _is_qualified(checker, context, node, &module))
            {
                return _meaning(checker, _export(checker, context, node, module, false));
            }
            return {0};
        }

        // A written instance's generic and its type arguments (03 R8, R13): `stack[int]`, `collections.stack[score]`,
        // or `optional[int]`, `?int` written out. False for any other form.
        static bool _shape_instance(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t *generic, uint32_t *bracket)
        {
            uint32_t count = _kind(context, node) == syntax::node_kind_t::postfix ? syntax::child_count(context.tree, node) : 0;
            if (count < 2 || _kind(context, syntax::child(context.tree, node, count - 1)) != syntax::node_kind_t::bracket)
            {
                return false;
            }
            uint32_t operand = syntax::child(context.tree, node, 0);
            symbol_t module = {0};
            symbol_t named = {0};
            if (count == 2 && _kind(context, operand) == syntax::node_kind_t::name)
            {
                named = _meaning(checker, _lookup(checker, context, _name(context, operand)));
            }
            else if (count == 3 && _is_qualified(checker, context, node, &module))
            {
                named = _meaning(checker, _export(checker, context, node, module, false));
            }
            if (named._value == 0 || (_row(checker, named).kind != symbol_kind_t::generic_type && _row(checker, named).kind != symbol_kind_t::optional_type))
            {
                return false;
            }
            *generic = named;
            *bracket = syntax::child(context.tree, node, count - 1);
            return true;
        }

        // A type's shape followed to what it holds by value, on `stack` (K3), with no type interned and no length
        // evaluated: each record it reaches into `reached`, and the most levels above anything else it holds, a scalar,
        // a string, an enum without payloads, a dynamic array's word (06 R25: its element is elsewhere, never opened
        // here) or a vector's one level of components, into `*leaf`, or UINT32_MAX past a type judged where it stands.
        // An alias's target and a distinct type's base are followed in their own files, again only by a road deeper
        // than any the walk has followed it by (AQ189: once a walk, an alias reached at two depths counted at whichever
        // came first), and never past E9918's depth, which such a road's levels already pass: so an alias cycle,
        // E1601's, ends here, and a diamond of names costs each name at most that many roads. False when refused.
        static bool _shape_reach(_checker_t *checker, uint32_t file, uint32_t node, symbol_t generic, core::array_t<_shape_item_t> *stack, core::array_t<_shape_reach_t> *reached, uint32_t *leaf)
        {
            checker->shape_walks++;
            core::clear(stack);
            core::clear(reached);
            *leaf = 0;
            bool kept = core::push(stack, _shape_item_t{.file = file, .node = node, .added = 0, .generic = generic._value, .judged = 0});
            while (kept && stack->count > 0)
            {
                _shape_item_t item = stack->data[--stack->count];
                _context_t context = _context(checker, item.file);
                context.generic = {item.generic};
                switch (syntax::type_kind(context.tree, item.node))
                {
                case syntax::node_kind_t::optional_type:
                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 0), .added = item.added + 2, .generic = item.generic, .judged = item.judged});
                    continue;
                case syntax::node_kind_t::array_type:
                case syntax::node_kind_t::map_type:
                    // A word, its elements elsewhere (06 R25; a map's keys and values too, 07's): one level, whatever
                    // it holds, which is walked on its own records' turns.
                    _shape_leaf(item, item.added + 1, leaf);
                    continue;
                case syntax::node_kind_t::fixed_array_type:
                    kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, 1), .added = item.added + 1, .generic = item.generic, .judged = item.judged});
                    continue;
                case syntax::node_kind_t::result_type:
                case syntax::node_kind_t::results:
                {
                    // A result's success values and error two levels down, as an enum of two payloads; a results
                    // node's each where it stands.
                    uint32_t added = item.added + (_kind(context, item.node) == syntax::node_kind_t::results ? 0u : 2u);
                    for (uint32_t child = 0; child < syntax::child_count(context.tree, item.node) && kept; child++)
                    {
                        kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, item.node, child), .added = added, .generic = item.generic, .judged = item.judged});
                    }
                    continue;
                }
                case syntax::node_kind_t::name:
                case syntax::node_kind_t::postfix:
                {
                    symbol_t instance_of = {0};
                    uint32_t bracket = 0;
                    if (_shape_instance(checker, context, item.node, &instance_of, &bracket))
                    {
                        // `optional[T]` is `?T` (03 R13). A generic type's instance reaches its generic's own instance,
                        // which gives its depth with the arguments as scalars, and each argument its generic holds by
                        // value, as deep as its fields hold it (R8); a wrong count of arguments is E1405's.
                        const symbol_row_t &made = _row(checker, instance_of);
                        uint32_t written = syntax::child_count(context.tree, bracket);
                        if (made.kind == symbol_kind_t::optional_type)
                        {
                            kept = written != 1 || core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, bracket, 0), .added = item.added + 2, .generic = item.generic, .judged = item.judged});
                            continue;
                        }
                        uint32_t own = made.first_field + made.field_count;
                        if ((made.flags & SYMBOL_ERRONEOUS) || made.field_count == 0 || own >= checker->shape_depths.count || !_is_record(checker, own))
                        {
                            _shape_leaf(item, item.added, leaf);
                            continue;
                        }
                        uint32_t judged = item.judged != 0 || item.generic != 0 ? item.judged : item.added + 1;
                        kept = core::push(reached, _shape_reach_t{.held = {own}, .added = item.added, .judged = judged});
                        for (uint32_t place = 0; place < made.field_count && place < written && kept; place++)
                        {
                            uint32_t offset = checker->shape_offsets.data[made.first_field + place];
                            if (offset != UINT32_MAX)
                            {
                                kept = core::push(stack, _shape_item_t{.file = item.file, .node = syntax::child(context.tree, bracket, place), .added = item.added + offset, .generic = item.generic, .judged = judged});
                            }
                        }
                        continue;
                    }
                    symbol_t named = _shape_named(checker, context, item.node);
                    const symbol_row_t *row = named._value != 0 ? &_row(checker, named) : nullptr;
                    if (row && named._value >= checker->model->first_declared && named._value < checker->shape_depths.count && _is_record(checker, named._value))
                    {
                        kept = core::push(reached, _shape_reach_t{.held = named, .added = item.added, .judged = item.judged});
                        continue;
                    }
                    if (row && _is_host(checker, named) && row->kind == symbol_kind_t::structure)
                    {
                        _shape_leaf(item, item.added + _record_measured(checker, named).depth, leaf);
                        continue;
                    }
                    if (row && row->kind == symbol_kind_t::type_parameter && row->target._value == item.generic && item.generic != 0)
                    {
                        // A generic type's parameter in its own fields (R8): what holds it, kept for its offset.
                        kept = core::push(reached, _shape_reach_t{.held = named, .added = item.added, .judged = item.judged});
                        continue;
                    }
                    if (row && named._value < checker->shape_road_walks.count && (row->kind == symbol_kind_t::alias || row->kind == symbol_kind_t::distinct_type))
                    {
                        uint32_t road = named._value;
                        bool deeper = checker->shape_road_walks.data[road] != checker->shape_walks || item.added > checker->shape_road_added.data[road];
                        if (deeper && item.added > bytecode::RECORD_DEPTH_MAXIMUM)
                        {
                            // Past E9918's depth already: what it holds can only add to it.
                            _shape_leaf(item, item.added, leaf);
                        }
                        else if (deeper)
                        {
                            checker->shape_road_walks.data[road] = checker->shape_walks;
                            checker->shape_road_added.data[road] = item.added;
                            kept = core::push(stack, _shape_item_t{.file = place_of(*row).file, .node = _right_of(checker, *row), .added = item.added, .generic = 0, .judged = item.judged != 0 ? item.judged : item.added + 1});
                        }
                        continue;
                    }
                    if (row && row->kind == symbol_kind_t::built_in_type && is_math_type(&checker->model->types, row->type))
                    {
                        // A vector's or a `quat`'s components as a struct's fields, one level, and a matrix's columns
                        // two, as `_type_layout` and the block lay their records out (005/08 R2).
                        uint32_t level = item.added + (is_matrix(&checker->model->types, row->type) ? 2 : 1);
                        _shape_leaf(item, level, leaf);
                        continue;
                    }
                    if (row && row->kind == symbol_kind_t::interface_type)
                    {
                        // An interface value's two words, one level whatever it holds, which its block holds by its
                        // count, as `_type_layout` and the block lay its record out (006/02 R1, AQ439).
                        _shape_leaf(item, item.added + 1, leaf);
                        continue;
                    }
                    _shape_leaf(item, item.added, leaf);
                    continue;
                }
                default:
                    _shape_leaf(item, item.added, leaf);
                    continue;
                }
            }
            return kept;
        }

        // A field's depth by its shape, as `_type_layout` gives it: the deepest of what it holds, a record's depth and
        // the levels above it. UINT32_MAX when it holds a record with none, past E9918's or in error, as a layout of
        // none is, or a type judged where it stands that is past it (AQ569): its holder is not reported again. A
        // generic type's parameter counts as a scalar there, and with `level` the levels its record adds above its
        // fields (03 R8), the deepest place it is held at, plus that, is kept as its offset.
        static uint32_t _shape_field_depth(_checker_t *checker, symbol_t field, core::array_t<_shape_item_t> *stack, core::array_t<_shape_reach_t> *reached, uint32_t level)
        {
            const symbol_row_t &row = _row(checker, field);
            _context_t context = _context(checker, place_of(row).file);
            uint32_t depth = 0;
            if (!_shape_reach(checker, place_of(row).file, _field_type_node(context, place_of(row).node), _field_generic(checker, field), stack, reached, &depth))
            {
                _refused(checker);
                return UINT32_MAX;
            }
            if (depth == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            for (uint32_t index = 0; index < reached->count; index++)
            {
                const _shape_reach_t &reach = reached->data[index];
                if (_row(checker, reach.held).kind == symbol_kind_t::type_parameter)
                {
                    uint32_t &offset = checker->shape_offsets.data[reach.held._value];
                    offset = offset == UINT32_MAX || reach.added + level > offset ? reach.added + level : offset;
                    depth = reach.added > depth ? reach.added : depth;
                    continue;
                }
                uint32_t held = checker->shape_depths.data[reach.held._value];
                if (held == 0 || held == UINT32_MAX || _judged_past(reach.judged, held - 1 + reach.added))
                {
                    return UINT32_MAX;
                }
                uint32_t reaching = held - 1 + reach.added;
                depth = reaching > depth ? reaching : depth;
            }
            return depth;
        }

        // A record's depth by its shape (R34): a struct one more than its deepest field, an enum two more than its
        // deepest payload's field (each case's payload a struct), as `lay_out` and `lay_out_enumeration` give them. A
        // generic type's own instance's is its instances' with every argument a scalar, and each parameter's offset
        // is found on the way (03 R8).
        static uint32_t _shape_record_depth(_checker_t *checker, symbol_t record, core::array_t<_shape_item_t> *stack, core::array_t<_shape_reach_t> *reached)
        {
            const symbol_row_t &row = _row(checker, record);
            bool enumeration = row.kind == symbol_kind_t::enumeration;
            uint32_t groups = enumeration ? row.field_count : 1;
            uint32_t level = 0;
            if (_is_own_instance(checker, record._value))
            {
                const symbol_row_t &generic = _row(checker, row.target);
                for (uint32_t parameter = generic.first_field; parameter < generic.first_field + generic.field_count; parameter++)
                {
                    checker->shape_offsets.data[parameter] = UINT32_MAX;
                }
                level = enumeration ? 2 : 1;
            }
            uint32_t deepest = 0;
            for (uint32_t group = 0; group < groups; group++)
            {
                const symbol_row_t &holder = enumeration ? _row(checker, {record._value + 1 + group}) : row;
                uint32_t first = enumeration ? holder.first_field : record._value + 1;
                uint32_t fields = 0;
                for (uint32_t field = first; field < first + holder.field_count; field++)
                {
                    uint32_t depth = _shape_field_depth(checker, {field}, stack, reached, level);
                    if (depth == UINT32_MAX)
                    {
                        return UINT32_MAX;
                    }
                    fields = depth > fields ? depth : fields;
                }
                uint32_t group_depth = enumeration ? (holder.field_count > 0 ? fields + 1 : 0) : fields;
                deepest = group_depth > deepest ? group_depth : deepest;
            }
            return deepest + 1;
        }

        // The records a field holds by value by its shape, each an edge from it (R34): as `_held_records` finds them
        // from its type, before its type is resolved. False when refused.
        static bool _held_records_by_shape(_checker_t *checker, symbol_t field, core::array_t<_shape_item_t> *stack, core::array_t<_shape_reach_t> *reached, core::array_t<_containment_edge_t> *edges)
        {
            const symbol_row_t &row = _row(checker, field);
            _context_t context = _context(checker, place_of(row).file);
            uint32_t leaf = 0;
            bool kept = _shape_reach(checker, place_of(row).file, _field_type_node(context, place_of(row).node), _field_generic(checker, field), stack, reached, &leaf);
            for (uint32_t index = 0; index < reached->count && kept; index++)
            {
                if (_row(checker, reached->data[index].held).kind != symbol_kind_t::type_parameter) // a parameter is no record (03 R8)
                {
                    kept = core::push(edges, _containment_edge_t{.field = field, .held = reached->data[index].held});
                }
            }
            return kept;
        }

        // Whether `walk` follows `edge`: the first walk every edge; the others any edge to a record not in error, so
        // a cycle's members, in error after the first, are never entered again and no cycle is met twice.
        static bool _follows(_checker_t *checker, _walk_t walk, const _containment_edge_t &edge)
        {
            return walk == _walk_t::by_value || !(_row(checker, edge.held).flags & SYMBOL_ERRONEOUS); // shaped and laid_out alike
        }

        // Each member of a component in error, with its fields, so nothing reports it again.
        static void _component_in_error(_checker_t *checker, core::view_t<symbol_t> component)
        {
            for (uint32_t member = 0; member < component.count; member++)
            {
                symbol_t structure = component.data[member];
                uint32_t from = 0;
                uint32_t count = _record_fields(checker, structure, &from);
                _row(checker, structure).flags |= SYMBOL_ERRONEOUS;
                if (_is_own_instance(checker, structure._value))
                {
                    _row(checker, _row(checker, structure).target).flags |= SYMBOL_ERRONEOUS; // every instance of it is (03 R8)
                }
                for (uint32_t field = from; field < from + count; field++)
                {
                    symbol_row_t &row = _row(checker, {field});
                    row.flags = (row.flags | SYMBOL_ERRONEOUS) & ~SYMBOL_DEFAULT_ERRONEOUS; // by its type, whatever its default
                }
            }
        }

        // A finished component of a containment walk. By value: E0603 once when it holds a cycle (R1), at its first
        // field in program order that is on it, labelled at each other struct's first such field, each member then in
        // error with its fields. Shaped and laid out, over the records the first walk left sound, so no cycle is left
        // (containment is by value alone: a type that holds an array of itself has no edge to itself, 06 R25): one
        // record, its depth by shape and E9918 when it nests past the limit (R21), then its layout after every record
        // it holds and E9915 when its size reaches it (R12), its holders quiet. `stacked` marks Tarjan's stack, whose
        // marks an edge of a member reaches only on the component itself, since any other record it holds is finished:
        // so an edge is tested in constant time, and a cycle of n structs costs n, not n squared (005/04-1's R13 case
        // found the scan).
        static void _finish_structures(_checker_t *checker, _walk_t walk, core::view_t<symbol_t> component, const _edges_t &edges, const core::array_t<bool> *stacked, core::array_t<bytecode::layout_t> *layouts, core::array_t<bytecode::layout_t> *fields,
                                       core::array_t<_shape_item_t> *shape_stack, core::array_t<_shape_reach_t> *shape_reached)
        {
            bool cycle = component.count > 1;
            symbol_t first = {UINT32_MAX};
            for (uint32_t member = 0; member < component.count; member++)
            {
                uint32_t record = component.data[member]._value;
                for (uint32_t edge = edges.first[record]; edge < edges.first[record + 1]; edge++)
                {
                    symbol_t held = edges.edges[edge].held;
                    symbol_t field = edges.edges[edge].field;
                    bool inside = _follows(checker, walk, edges.edges[edge]) && stacked->data[held._value];
                    cycle = cycle || (inside && held._value == record);
                    first = inside && field._value < first._value ? field : first;
                }
            }
            if (walk == _walk_t::by_value && !cycle)
            {
                return; // laid out by the second walk
            }
            PYCO_SCRIPT_ASSERT(!cycle || walk == _walk_t::by_value, "a cycle of records is by value, and the first walk's");
            if (walk == _walk_t::shaped)
            {
                // Its depth by its shape (R34), E9918 past RECORD_DEPTH_MAXIMUM, before any length is evaluated, so
                // no default value of a record nested past it is ever made.
                symbol_t structure = component.data[0];
                uint32_t depth = _shape_record_depth(checker, structure, shape_stack, shape_reached);
                if (depth != UINT32_MAX && depth > bytecode::RECORD_DEPTH_MAXIMUM)
                {
                    const symbol_row_t &row = _row(checker, structure);
                    diagnostics::report(checker->diagnostics, code_t::e9918, _range(_context(checker, place_of(row).file), place_of(row).name_node));
                    depth = UINT32_MAX;
                }
                checker->shape_depths.data[structure._value] = depth == UINT32_MAX ? UINT32_MAX : depth + 1;
                return;
            }
            if (walk == _walk_t::laid_out)
            {
                // Laid out by its types, E9915 past STRUCT_BYTES_MAXIMUM; one with no depth by its shape, past E9918 or
                // holding one, laid out as none, so its holders are not reported again.
                symbol_t structure = component.data[0];
                uint32_t shaped = checker->shape_depths.data[structure._value];
                bytecode::layout_t layout = {.size = 0, .alignment = 0};
                if (shaped == UINT32_MAX || !_layout(checker, structure, layouts, &layout, fields))
                {
                    core::at(layouts, structure._value).alignment = 0;
                    return;
                }
                core::at(layouts, structure._value) = layout;
                // Two derivations of one fact agree (the auditor's hold on R34): the depth by shape, and the layout's.
                PYCO_SCRIPT_ASSERT(shaped != 0 && layout.depth == shaped - 1, "a record's depth by its shape is its layout's");
                if (layout.size > STRUCT_BYTES_MAXIMUM)
                {
                    const symbol_row_t &row = _row(checker, structure);
                    diagnostics::report(checker->diagnostics, code_t::e9915, _range(_context(checker, place_of(row).file), place_of(row).name_node));
                    core::at(layouts, structure._value).alignment = 0;
                }
                return;
            }
            const symbol_row_t &reported = _row(checker, first);
            _context_t context = _context(checker, place_of(reported).file);
            symbol_t reported_owner = _owner_record(checker, first);
            const symbol_row_t &owner = _row(checker, reported_owner);
            diagnostics::report(checker->diagnostics, code_t::e0603, _range(context, _field_type_node(context, place_of(reported).node)), core::text_of(checker->interner, owner.name));
            for (uint32_t member = 0; member < component.count; member++)
            {
                symbol_t structure = component.data[member];
                for (uint32_t edge = edges.first[structure._value]; edge < edges.first[structure._value + 1] && structure._value != reported_owner._value; edge++)
                {
                    if (stacked->data[edges.edges[edge].held._value])
                    {
                        const symbol_row_t &labelled = _row(checker, edges.edges[edge].field);
                        _context_t at = _context(checker, place_of(labelled).file);
                        diagnostics::label(checker->diagnostics, _range(at, _field_type_node(at, place_of(labelled).node)), core::text("in the cycle"));
                        break;
                    }
                }
            }
            _component_in_error(checker, component);
        }

        static bool _symbol_less(const symbol_t &first, const symbol_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // ids alone order symbols
            return first._value < second._value;
        }

        // A record of a containment walk, and the next of its edges to look at.
        struct _containment_frame_t
        {
            symbol_t structure;
            uint32_t next;
        };

        // Tarjan's state for a containment walk: each record's index from 1 and its low link, its mark on the stack,
        // the stack, and the frames of the walk in progress.
        struct _tarjan_t
        {
            core::array_t<uint32_t> order;
            core::array_t<uint32_t> low;
            core::array_t<bool> stacked;
            core::array_t<symbol_t> stack;
            core::array_t<_containment_frame_t> frames;
            core::array_t<_shape_item_t> shape_stack; // the shaped walk's scratch
            core::array_t<_shape_reach_t> shape_reached;
        };

        // One walk of Tarjan's algorithm over the records `walk` reaches by the edges it follows (`_follows`), on
        // explicit stacks (K3), each component finished after every one it reaches. False when it is refused.
        static bool _walk_containment(_checker_t *checker, uint32_t collected, _walk_t walk, const _edges_t &edges, _tarjan_t *tarjan, core::array_t<bytecode::layout_t> *layouts, core::array_t<bytecode::layout_t> *fields)
        {
            for (uint32_t record = 0; record < collected; record++)
            {
                tarjan->order.data[record] = 0;
                tarjan->low.data[record] = 0;
                tarjan->stacked.data[record] = false;
            }
            core::clear(&tarjan->stack);
            core::clear(&tarjan->frames);
            uint32_t *order = tarjan->order.data;
            uint32_t *low = tarjan->low.data;
            bool *stacked = tarjan->stacked.data;
            bool kept = true;
            uint32_t visits = 0;
            for (uint32_t start = checker->model->first_declared; start < collected && kept && !checker->refused; start++)
            {
                bool walked = _is_record(checker, start) && !(walk == _walk_t::laid_out && (_row(checker, {start}).flags & (SYMBOL_ERRONEOUS | SYMBOL_INSTANCE)));
                if (!walked || order[start] != 0)
                {
                    continue;
                }
                order[start] = low[start] = ++visits;
                stacked[start] = true;
                kept = core::push(&tarjan->stack, {start}) && core::push(&tarjan->frames, {.structure = {start}, .next = 0});
                while (tarjan->frames.count > 0 && kept)
                {
                    _containment_frame_t &frame = tarjan->frames.data[tarjan->frames.count - 1];
                    uint32_t current = frame.structure._value;
                    if (edges.first[current] + frame.next < edges.first[current + 1])
                    {
                        const _containment_edge_t &edge = edges.edges[edges.first[current] + frame.next];
                        symbol_t held = edge.held;
                        frame.next++;
                        if (!_follows(checker, walk, edge))
                        {
                            continue;
                        }
                        if (order[held._value] == 0)
                        {
                            order[held._value] = low[held._value] = ++visits;
                            stacked[held._value] = true;
                            kept = core::push(&tarjan->stack, held) && core::push(&tarjan->frames, {.structure = held, .next = 0});
                        }
                        else if (stacked[held._value])
                        {
                            low[current] = order[held._value] < low[current] ? order[held._value] : low[current];
                        }
                        continue;
                    }
                    tarjan->frames.count--;
                    if (low[current] == order[current])
                    {
                        uint32_t base = tarjan->stack.count;
                        while (base > 0 && tarjan->stack.data[base - 1]._value != current)
                        {
                            base--;
                        }
                        base--;
                        core::view_t<symbol_t> component = {.data = tarjan->stack.data + base, .count = tarjan->stack.count - base};
                        kept = component.count < 2 || core::stable_sort(component, _symbol_less, nullptr, checker->allocator);
                        if (kept)
                        {
                            _finish_structures(checker, walk, component, edges, &tarjan->stacked, layouts, fields, &tarjan->shape_stack, &tarjan->shape_reached);
                        }
                        for (uint32_t member = 0; member < component.count; member++)
                        {
                            stacked[component.data[member]._value] = false;
                        }
                        tarjan->stack.count = base;
                    }
                    if (tarjan->frames.count > 0)
                    {
                        uint32_t parent = tarjan->frames.data[tarjan->frames.count - 1].structure._value;
                        low[parent] = low[current] < low[parent] ? low[current] : low[parent];
                    }
                }
            }
            return kept;
        }

        // E0603, E9915 and E9918 (06, 005/01 R1, R12 and R21): Tarjan's algorithm over the records, the structs and
        // the enums with payloads (005/03 R1), a record reaching each record a field holds by value, an enum's fields
        // its payloads', through optionals, results (005/04 R1) and fixed arrays, on explicit stacks (K3), so it is
        // linear in the fields however deep the nesting: each record's edges are found once, before the walks. A
        // dynamic array holds its elements elsewhere, so it is no edge and counts one level, its word (06 R25): a type
        // that holds an array of itself is legal and finite, its element laid out on its own turn. The first walk
        // follows every edge, for E0603; the others the edges between records the first left sound, so each record
        // is laid out after the records it holds, and an enum and an array each count as a level of depth (E9918, R3).
        static void _destroy(_tarjan_t *tarjan)
        {
            core::destroy(&tarjan->order);
            core::destroy(&tarjan->low);
            core::destroy(&tarjan->stacked);
            core::destroy(&tarjan->stack);
            core::destroy(&tarjan->frames);
            core::destroy(&tarjan->shape_stack);
            core::destroy(&tarjan->shape_reached);
        }

        // Which parameters each generic type's instances hold by value (03 R8): those its fields' shapes reach outside
        // every dynamic array and map, directly or as an argument another generic's instance holds by value, kept as
        // an offset of 0 until the shaped walk finds each one's (`_shape_record_depth`), so the edges a written
        // instance gives reach its arguments' records. A generic is walked after the generics its by-value instances
        // name, on an explicit stack (K3), again once those it met unwalked are done, so each walk meets at least one
        // more done; one met while it waits holds a cycle by value with it, which is E0603's and stands for none here.
        static bool _generic_shapes(_checker_t *checker, uint32_t collected, core::array_t<_shape_item_t> *stack, core::array_t<_shape_reach_t> *reached)
        {
            core::array_t<uint8_t> states = {.allocator = checker->allocator}; // by symbol: 0 unwalked, 1 waiting, 2 done
            core::array_t<symbol_t> waiting = {.allocator = checker->allocator};
            core::array_t<bool> held = {.allocator = checker->allocator};
            bool kept = core::resize(&states, collected);
            for (uint32_t start = checker->model->first_declared; start < collected && kept; start++)
            {
                if (states.data[start] != 0 || !_is_own_instance(checker, start) || !_is_record(checker, start))
                {
                    continue;
                }
                states.data[start] = 1;
                kept = core::push(&waiting, {start});
                while (kept && waiting.count > 0)
                {
                    symbol_t own = waiting.data[waiting.count - 1];
                    const symbol_row_t generic = _row(checker, _row(checker, own).target);
                    uint32_t count = waiting.count;
                    core::clear(&held);
                    kept = core::resize(&held, generic.field_count);
                    uint32_t from = 0;
                    uint32_t fields = _record_fields(checker, own, &from);
                    for (uint32_t field = from; field < from + fields && kept; field++)
                    {
                        const symbol_row_t &row = _row(checker, {field});
                        uint32_t leaf = 0;
                        kept = _field_in_error(row) ||
                               _shape_reach(checker, place_of(row).file, _field_type_node(_context(checker, place_of(row).file), place_of(row).node), _row(checker, own).target, stack, reached, &leaf);
                        for (uint32_t index = 0; index < reached->count && kept && !_field_in_error(row); index++)
                        {
                            uint32_t reach = reached->data[index].held._value;
                            if (_row(checker, {reach}).kind == symbol_kind_t::type_parameter)
                            {
                                held.data[reach - generic.first_field] = true;
                            }
                            else if (reach < collected && states.data[reach] == 0 && _is_own_instance(checker, reach))
                            {
                                states.data[reach] = 1;
                                kept = core::push(&waiting, {reach});
                            }
                        }
                    }
                    if (kept && waiting.count == count)
                    {
                        for (uint32_t place = 0; place < generic.field_count; place++)
                        {
                            checker->shape_offsets.data[generic.first_field + place] = held.data[place] ? 0 : UINT32_MAX;
                        }
                        states.data[own._value] = 2;
                        waiting.count--;
                    }
                }
            }
            core::destroy(&states);
            core::destroy(&waiting);
            core::destroy(&held);
            return kept;
        }

        // Containment by the types' shapes (R34), before any length is evaluated, so no constant a length names ever
        // makes a record's default value through a cycle by value or past E9918's depth: each record's fields' edges
        // from their syntax (`_held_records_by_shape`), then the walk by value (E0603) and the shaped walk (E9918),
        // each record's depth by shape kept for the layouts' walk to be held to.
        static void _check_containment_shapes(_checker_t *checker, uint32_t collected)
        {
            _tarjan_t tarjan = {
                .order = {.allocator = checker->allocator},
                .low = {.allocator = checker->allocator},
                .stacked = {.allocator = checker->allocator},
                .stack = {.allocator = checker->allocator},
                .frames = {.allocator = checker->allocator},
                .shape_stack = {.allocator = checker->allocator},
                .shape_reached = {.allocator = checker->allocator},
            };
            core::array_t<bytecode::layout_t> layouts = {.allocator = checker->allocator};
            core::array_t<bytecode::layout_t> fields = {.allocator = checker->allocator};
            core::array_t<uint32_t> first_edge = {.allocator = checker->allocator};
            core::array_t<_containment_edge_t> held_edges = {.allocator = checker->allocator};
            bool kept = core::resize(&tarjan.order, collected) && core::resize(&tarjan.low, collected) && core::resize(&tarjan.stacked, collected) && core::resize(&first_edge, collected + 1) &&
                        core::resize(&checker->shape_marks, collected) && core::resize(&checker->shape_depths, collected) &&
                        core::resize(&checker->shape_road_walks, collected) && core::resize(&checker->shape_road_added, collected) && core::resize(&checker->shape_offsets, collected);
            for (uint32_t index = 0; index < checker->shape_offsets.count && kept; index++)
            {
                checker->shape_offsets.data[index] = UINT32_MAX;
            }
            kept = kept && _generic_shapes(checker, collected, &tarjan.shape_stack, &tarjan.shape_reached);
            for (uint32_t record = checker->model->first_declared; record < collected && kept; record++)
            {
                first_edge.data[record] = held_edges.count;
                uint32_t from = 0;
                uint32_t count = _is_record(checker, record) ? _record_fields(checker, {record}, &from) : 0;
                for (uint32_t field = from; field < from + count && kept; field++)
                {
                    kept = _held_records_by_shape(checker, {field}, &tarjan.shape_stack, &tarjan.shape_reached, &held_edges);
                }
            }
            if (kept)
            {
                first_edge.data[collected] = held_edges.count;
            }
            const _edges_t edges = {.edges = held_edges.data, .first = first_edge.data};
            kept = kept && _walk_containment(checker, collected, _walk_t::by_value, edges, &tarjan, &layouts, &fields);
            kept = kept && _walk_containment(checker, collected, _walk_t::shaped, edges, &tarjan, &layouts, &fields);
            if (!kept)
            {
                _refused(checker);
            }
            _destroy(&tarjan);
            core::destroy(&layouts);
            core::destroy(&fields);
            core::destroy(&first_edge);
            core::destroy(&held_edges);
        }

        // The records laid out by their types, once resolved: each after the records it holds, E9915 by its size, its
        // depth held to its shape's (`_check_containment_shapes`, which found E0603 and E9918 first).
        static void _check_containment(_checker_t *checker, uint32_t collected)
        {
            _tarjan_t tarjan = {
                .order = {.allocator = checker->allocator},
                .low = {.allocator = checker->allocator},
                .stacked = {.allocator = checker->allocator},
                .stack = {.allocator = checker->allocator},
                .frames = {.allocator = checker->allocator},
                .shape_stack = {.allocator = checker->allocator},
                .shape_reached = {.allocator = checker->allocator},
            };
            core::array_t<bytecode::layout_t> layouts = {.allocator = checker->allocator};
            core::array_t<bytecode::layout_t> fields = {.allocator = checker->allocator};
            core::array_t<uint32_t> first_edge = {.allocator = checker->allocator};
            core::array_t<_containment_edge_t> held_edges = {.allocator = checker->allocator};
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            core::clear(&checker->type_layouts); // those made by need, before every field was typed
            bool kept = core::resize(&tarjan.order, collected) && core::resize(&tarjan.low, collected) && core::resize(&tarjan.stacked, collected) && core::resize(&layouts, collected) && core::resize(&first_edge, collected + 1);
            for (uint32_t record = checker->model->first_declared; record < collected && kept; record++)
            {
                first_edge.data[record] = held_edges.count;
                uint32_t from = 0;
                // A generic's own instance is laid out by none of its fields' types, which name its parameters (03 R8).
                uint32_t count = _is_record(checker, record) && !(_row(checker, {record}).flags & SYMBOL_INSTANCE) ? _record_fields(checker, {record}, &from) : 0;
                for (uint32_t field = from; field < from + count && kept; field++)
                {
                    kept = _held_records(checker, {field}, &pending, &held_edges);
                }
            }
            if (kept)
            {
                first_edge.data[collected] = held_edges.count;
            }
            // An instance laid out by need keeps its layout, its limit said once: a record holding it is laid out here
            // (AQ582: its layout stayed behind in the array this one replaces, so its holder had none and its E9915 was
            // never said). One laid out as none for a record then in error or unfinished is laid out again.
            for (uint32_t index = 0; index < checker->instances.count && kept; index++)
            {
                uint32_t made = checker->instances.data[index].function._value;
                if (made < checker->laid.count && checker->laid.data[made] == _laid_t::done)
                {
                    const bytecode::layout_t layout = core::at(&checker->layouts, made);
                    checker->laid.data[made] = layout.alignment != 0 ? _laid_t::done : _laid_t::none;
                    kept = layouts.count > made || (core::reserve_grown(&layouts, made + 1) && core::resize(&layouts, made + 1));
                    if (kept)
                    {
                        layouts.data[made] = layout;
                    }
                }
            }
            const _edges_t edges = {.edges = held_edges.data, .first = first_edge.data};
            kept = kept && _walk_containment(checker, collected, _walk_t::laid_out, edges, &tarjan, &layouts, &fields);
            if (!kept)
            {
                _refused(checker);
            }
            _destroy(&tarjan);
            core::destroy(&fields);
            core::destroy(&first_edge);
            core::destroy(&held_edges);
            core::destroy(&pending);
            // Kept for the optional and result types written after containment (R17).
            core::destroy(&checker->layouts);
            checker->layouts = layouts;
            // Every type instance made so far laid out now, and each one made after as it is made (`_type_instance`):
            // its depth and size are its own, judged where it was asked for (E9918, E9915; 03 R4, AQ453), whether a
            // record holds it or a body names it alone (AQ468).
            checker->instances_laid_out = true;
            for (uint32_t index = 0; index < checker->instances.count && !checker->refused; index++)
            {
                symbol_t made = checker->instances.data[index].function;
                symbol_kind_t kind = _row(checker, made).kind;
                if (kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration)
                {
                    PYCO_SCRIPT_UNUSED(_instance_layout(checker, made, &checker->layouts));
                }
            }
        }

        // Whether a type it holds by value, written where it is, is past them itself, and was reported there.
        static bool _part_past_limits(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t held = lowered(types, type);
            if (is_result(types, held))
            {
                type_t success = result_success(types, held);
                bool several = kind_of(types, success) == type_kind_t::results;
                bool past = _past_limits(_type_layout(checker, result_error(types, held), &checker->layouts));
                for (uint32_t index = 0; index < (several ? result_count(types, success) : 1) && !past; index++)
                {
                    past = _past_limits(_type_layout(checker, several ? result_at(types, success, index) : success, &checker->layouts));
                }
                return past;
            }
            bool one = is_optional(types, held) || is_fixed(types, held);
            return one && _past_limits(_type_layout(checker, is_fixed(types, held) ? fixed_element(types, held) : optional_value(types, held), &checker->layouts));
        }

        bool _optional_fits(_checker_t *checker, type_t optional)
        {
            if (!checker->instances_laid_out || same(optional, TYPE_ERROR))
            {
                return !same(optional, TYPE_ERROR) && levels_of(&checker->model->types, optional) <= bytecode::RECORD_DEPTH_MAXIMUM;
            }
            bytecode::layout_t layout = _type_layout(checker, optional, &checker->layouts);
            return layout.alignment != 0 && !_past_limits(layout);
        }

        bool _lays_out(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t held = lowered(types, type);
            bool record = is_structure(types, held) || is_enumeration(types, held);
            if ((!record && !is_optional(types, held) && !is_result(types, held) && !is_fixed(types, held)) || mentions_parameter(types, held))
            {
                return true; // no value's size counts, or a generic's own, which nothing builds
            }
            return _type_layout(checker, held, nullptr).alignment != 0;
        }

        // A written type past a limit reported at `range`. In an instance, `?T` or `[N]T` past one at its argument
        // alone: at the call that asked (AQ453). The note's text is its own, since the report's note is written in the
        // scratch.
        static void _limit_reported(_checker_t *checker, type_t type, bool deep, source::range_t range)
        {
            core::string_builder_t what = {.bytes = {.allocator = checker->allocator}};
            bool written = core::append(&what, core::text("`")) && append_type_name(&what, &checker->model->types, type) &&
                           core::append(&what, core::text(deep ? "` nests more than 64 deep" : "` reaches 2^31 bytes"));
            if (written)
            {
                _limit_passed(checker, deep ? code_t::e9918 : code_t::e9915, range, {}, core::view(&what));
            }
            else
            {
                _refused(checker);
            }
            core::destroy(&what);
        }

        type_t _held_optional(_checker_t *checker, type_t optional, source::range_t range)
        {
            const type_table_t *types = &checker->model->types;
            if (!is_optional(types, optional) && !is_result(types, optional) && !is_fixed(types, optional))
            {
                return optional;
            }
            // Judged once the records are laid out. Before, in a body's or a signature's check, by need (006/04 R17):
            // a run of the body reaches every record its types name all the same (AQ548), and it is made before they
            // are laid out. Any other is owed: a field's, an alias's, and a constant's, whose value folds without a
            // size (its run, when it owes one, is made once they are judged).
            if (!checker->instances_laid_out)
            {
                symbol_kind_t owner = checker->owner._value != 0 ? _row(checker, checker->owner).kind : symbol_kind_t::none;
                bool record = owner == symbol_kind_t::structure || owner == symbol_kind_t::enumeration;
                if (!record && levels_of(types, optional) > bytecode::RECORD_DEPTH_MAXIMUM)
                {
                    // Too deep whatever it holds: refused here, so no type written of it is any deeper. A field's is
                    // its record's report.
                    _limit_reported(checker, optional, true, range);
                    return TYPE_ERROR;
                }
                bool value = owner == symbol_kind_t::constant || owner == symbol_kind_t::local_constant || owner == symbol_kind_t::field || owner == symbol_kind_t::enum_case || is_nameless(owner);
                bool instance = checker->reported != nullptr && checker->binding._value != 0;
                if (checker->checks_open == 0 || checker->checking_type || value)
                {
                    if (!core::push(&checker->limits_owed, _limit_owed_t{.type = optional, .range = range, .owner = checker->owner, .instance = instance ? checker->instance_index + 1 : 0}))
                    {
                        _refused(checker);
                    }
                    return optional;
                }
            }
            bytecode::layout_t layout = _type_layout(checker, optional, &checker->layouts);
            if (!_past_limits(layout))
            {
                return optional;
            }
            _limit_reported(checker, optional, layout.depth > bytecode::RECORD_DEPTH_MAXIMUM, range);
            return TYPE_ERROR;
        }

        static bool _begins_first(const source::range_t &first, const source::range_t &second, void *)
        {
            return first.start._value != second.start._value ? first.start._value < second.start._value : first.end._value > second.end._value;
        }

        // The ranges of `limits_passed` from `first` on put in order, each one written inside another left out. They
        // are types' own, so two of them meet only where one holds the other, and a type is inside one of those kept
        // only when it is inside the last that begins no later than it does.
        static void _passed_in_order(_checker_t *checker, uint32_t first)
        {
            core::array_t<source::range_t> *passed = &checker->limits_passed;
            if (!core::stable_sort(core::view_t<source::range_t>{.data = passed->data + first, .count = passed->count - first}, _begins_first, nullptr, checker->allocator))
            {
                _refused(checker);
                return;
            }
            uint32_t kept = first;
            for (uint32_t index = first; index < passed->count; index++)
            {
                const source::range_t range = passed->data[index];
                if (kept == first || range.end._value > passed->data[kept - 1].end._value)
                {
                    passed->data[kept] = range;
                    kept++;
                }
            }
            passed->count = kept;
        }

        // Whether `range` is inside one of them.
        static bool _inside_a_passed(const _checker_t *checker, uint32_t first, source::range_t range)
        {
            uint32_t low = first;
            uint32_t high = checker->limits_passed.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                bool begun = checker->limits_passed.data[middle].start._value <= range.start._value;
                low = begun ? middle + 1 : low;
                high = begun ? high : middle;
            }
            return low > first && range.end._value <= checker->limits_passed.data[low - 1].end._value;
        }

        bool _limits_judged(_checker_t *checker, uint32_t first, uint32_t first_passed, symbol_t owner)
        {
            // Each laid out first, which may report an instance past a limit; so what is said of one never turns on
            // which was judged before it. One within its limits is done with.
            for (uint32_t index = first; index < checker->limits_owed.count && !checker->refused; index++)
            {
                const _limit_owed_t owed = checker->limits_owed.data[index];
                bool judged = !same(owed.type, TYPE_NONE) && (owner._value == 0 || owed.owner._value == owner._value);
                if (judged && !_past_limits(_type_layout(checker, owed.type, &checker->layouts)))
                {
                    checker->limits_owed.data[index].type = TYPE_NONE;
                }
            }
            _passed_in_order(checker, first_passed);
            bool within = true;
            for (uint32_t index = first; index < checker->limits_owed.count && !checker->refused; index++)
            {
                const _limit_owed_t owed = checker->limits_owed.data[index];
                if (same(owed.type, TYPE_NONE) || (owner._value != 0 && owed.owner._value != owner._value))
                {
                    continue;
                }
                checker->limits_owed.data[index].type = TYPE_NONE;
                bytecode::layout_t layout = _type_layout(checker, owed.type, &checker->layouts);
                // Reported once, at the first that holds it: a record past the limit with it, or an instance asked for
                // at it, was reported there.
                symbol_kind_t kind = owed.owner._value != 0 ? _row(checker, owed.owner).kind : symbol_kind_t::none;
                bool record = (kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration) && owed.owner._value < checker->layouts.count;
                if ((record && checker->layouts.data[owed.owner._value].alignment == 0) || _part_past_limits(checker, owed.type) || _inside_a_passed(checker, first_passed, owed.range))
                {
                    continue;
                }
                within = false;
                bool deep = layout.depth > bytecode::RECORD_DEPTH_MAXIMUM;
                if (owed.instance == 0)
                {
                    _limit_reported(checker, owed.type, deep, owed.range);
                    continue;
                }
                // Written in an instance, at the type that asked for it, once an instance (AQ453).
                diagnostics::list_t *reports = checker->reported;
                uint32_t place = checker->instance_index;
                bool limited = checker->instance_limited;
                checker->reported = checker->diagnostics;
                checker->instance_index = owed.instance - 1;
                checker->instance_limited = checker->instances.data[owed.instance - 1].limited;
                checker->instances.data[owed.instance - 1].limited = true;
                _limit_reported(checker, owed.type, deep, owed.range);
                checker->reported = reports;
                checker->instance_index = place;
                checker->instance_limited = limited;
            }
            return within;
        }

        // ---- signatures ---------------------------------------------------------------------------------------------

        // A parameter's name against what is visible where it is declared: the file's imports, the module, the universe
        // and the function's earlier parameters (05: "a parameter and a module-level definition never share a name").
        // An earlier parameter is one lookup, never a scan of the others (003-05-2's AL2 sweep).
        static void _check_parameter_name(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t name_node)
        {
            core::name_t name = _name(context, name_node);
            source::range_t range = _range(context, name_node);
            _check_name(checker, context, name_node, false);
            const _parameter_name_t *earlier = core::find(&checker->parameter_names, name);
            if (earlier && earlier->function._value == function._value)
            {
                diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                diagnostics::label(checker->diagnostics, _range(context, place_of(_row(checker, earlier->parameter)).name_node), core::text("declared here first"));
                return;
            }
            symbol_t visible = _lookup(checker, context, name);
            if (visible._value == 0)
            {
                return;
            }
            const symbol_row_t &other = _row(checker, visible);
            diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
            if (visible._value < checker->model->first_declared)
            {
                diagnostics::note(checker->diagnostics, core::text("it is a built-in name of the universe scope, which no declaration may reuse"));
            }
            else
            {
                diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("declared here first"));
            }
        }

        // Whether a member's signature passes a function's limits (E9910, R15) once the receiver its table's function
        // takes is counted: 255 parameters, and 255 results with the write-backs of its scalar `&mutable` parameters, a
        // scalar there being anything the IR holds as one value, an enum without payloads and a distinct type over a
        // scalar among them.
        static bool _member_past_e9910(_checker_t *checker, const core::array_t<type_t> *types, const core::array_t<parameter_mode_t> *modes, type_t result)
        {
            const type_table_t *table = &checker->model->types;
            if (types->count + 1 > 255)
            {
                return true;
            }
            uint32_t results = kind_of(table, result) == type_kind_t::results ? result_count(table, result) : 1;
            for (uint32_t index = 0; index < types->count; index++)
            {
                type_t held = representation(table, types->data[index]);
                bool scalar = is_enumeration(table, held) ? !has_payloads(table, held) : is_scalar(table, held) || is_handle(table, held);
                results += modes->data[index] == parameter_mode_t::mutable_reference && scalar ? 1 : 0;
            }
            return results > 255;
        }

        // An interface member's signature (13, plans/006-abstraction 02 R8), without a receiver: its parameters' types
        // and modes, by a method's rules (a span by value E1102, a function type by reference R25, two parameters of
        // one name E0201), and its results. Its parameters get no symbols, since no body uses them, and their names
        // are no part of it. A part in error leaves the member in error, so nothing is judged against it.
        void _member_signature(_checker_t *checker, symbol_t member, core::array_t<type_t> *types, core::array_t<parameter_mode_t> *modes)
        {
            _context_t context = _context(checker, place_of(_row(checker, member)).file);
            uint32_t definition = place_of(_row(checker, member)).node;
            uint32_t index = _past_annotations(context, definition) + 1;
            uint32_t list = syntax::child(context.tree, definition, index);
            core::clear(types);
            core::clear(modes);
            // The interface owns what its members' signatures name, for W0203, as a struct owns its fields' types.
            symbol_t owner = checker->owner;
            checker->owner = _row(checker, member).target;
            bool erroneous = false;
            uint32_t count = syntax::child_count(context.tree, list);
            for (uint32_t parameter_index = 0; parameter_index < count && !checker->refused; parameter_index++)
            {
                uint32_t parameter = syntax::child(context.tree, list, parameter_index);
                uint32_t name_index = _past_annotations(context, parameter);
                uint32_t name_node = syntax::child(context.tree, parameter, name_index);
                uint32_t parts = syntax::child_count(context.tree, parameter);
                checker->span_parameter = true;
                type_t type = name_index + 1 < parts ? _resolve_type(checker, context, syntax::child(context.tree, parameter, name_index + 1)) : TYPE_ERROR;
                checker->span_parameter = false;
                uint8_t flags = _node(context, parameter).flags;
                parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : ((flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value);
                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));
                    type = TYPE_ERROR;
                }
                type = _function_by_reference(checker, context, type, mode, _node(context, name_node).first_token) ? TYPE_ERROR : type;
                _check_name(checker, context, name_node, false);
                core::name_t name = _name(context, name_node);
                for (uint32_t earlier_index = 0; earlier_index < parameter_index; earlier_index++)
                {
                    uint32_t earlier = syntax::child(context.tree, list, earlier_index);
                    uint32_t earlier_name = syntax::child(context.tree, earlier, _past_annotations(context, earlier));
                    if (_name(context, earlier_name)._value == name._value)
                    {
                        source::range_t range = _range(context, name_node);
                        diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                        diagnostics::label(checker->diagnostics, _range(context, earlier_name), core::text("declared here first"));
                        break;
                    }
                }
                erroneous = erroneous || same(type, TYPE_ERROR);
                if (!core::push(types, type) || !core::push(modes, mode))
                {
                    _refused(checker);
                }
            }
            // The results: none is a call with no value, one is its type, several are a `results` type (05).
            type_t result = {0};
            uint32_t results = index + 1 < syntax::child_count(context.tree, definition) ? syntax::child(context.tree, definition, index + 1) : 0;
            if (results != 0 && _kind(context, results) == syntax::node_kind_t::results && syntax::child_count(context.tree, results) == 1)
            {
                result = _resolve_type(checker, context, syntax::child(context.tree, results, 0));
            }
            else
            {
                core::array_t<type_t> listed = {.allocator = checker->allocator};
                uint32_t result_count = results != 0 && _kind(context, results) == syntax::node_kind_t::results ? syntax::child_count(context.tree, results) : 0;
                for (uint32_t result_index = 0; result_index < result_count; result_index++)
                {
                    if (!core::push(&listed, _resolve_type(checker, context, syntax::child(context.tree, results, result_index))))
                    {
                        _refused(checker);
                    }
                }
                // A refused push leaves the list short, which no type is made of (AQ32's class).
                if (!checker->refused && !intern_results(&checker->model->types, {.data = listed.data, .count = listed.count}, &result))
                {
                    _refused(checker);
                }
                core::destroy(&listed);
            }
            erroneous = erroneous || same(result, TYPE_ERROR);
            // A refusal can leave the types a parameter longer than the modes: nothing more is judged of them (the spec
            // suite's mutated examples, at a refused push).
            if (!erroneous && !checker->refused && _member_past_e9910(checker, types, modes, result))
            {
                diagnostics::report(checker->diagnostics, code_t::e9910, _range(context, place_of(_row(checker, member)).name_node));
                erroneous = true;
            }
            type_t signature = TYPE_ERROR;
            if (!erroneous && !checker->refused && !intern_signature(&checker->model->types, {.data = types->data, .count = types->count}, {.data = modes->data, .count = modes->count}, result, &signature))
            {
                _refused(checker);
            }
            checker->owner = owner;
            symbol_row_t &row = _row(checker, member);
            row.type = signature;
            row.flags |= same(signature, TYPE_ERROR) ? SYMBOL_ERRONEOUS : 0u;
        }

        // E9922 (R15): the program's interfaces' members hold at most MEMBER_SIGNATURES_MAXIMUM distinct signatures
        // between them, what a member call's word names (bytecode.h), each counted once in the order the interfaces are
        // defined; the first interface whose members pass it is reported at its name, and is in error.
        static void _member_signatures_held(_checker_t *checker, uint32_t collected)
        {
            core::hash_map_t<uint32_t, bool> seen = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            uint32_t distinct = 0;
            for (uint32_t index = checker->model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&checker->model->symbols, index);
                if (row.kind != symbol_kind_t::interface_type)
                {
                    continue;
                }
                for (uint32_t member = index + 1; member <= index + row.field_count && !checker->refused; member++)
                {
                    type_t signature = core::at(&checker->model->symbols, member).type;
                    if (same(signature, TYPE_ERROR) || core::find(&seen, signature._value) != nullptr)
                    {
                        continue;
                    }
                    if (!core::insert(&seen, signature._value, true))
                    {
                        _refused(checker);
                    }
                    distinct++;
                }
                if (distinct > bytecode::MEMBER_SIGNATURES_MAXIMUM)
                {
                    _context_t context = _context(checker, place_of(row).file);
                    diagnostics::report(checker->diagnostics, code_t::e9922, _range(context, place_of(row).name_node));
                    core::at(&checker->model->symbols, index).flags |= SYMBOL_ERRONEOUS;
                    break;
                }
            }
            core::destroy(&seen);
        }

        uint32_t _head_parts(const _context_t &context, uint32_t definition, bool method)
        {
            if (!method)
            {
                return 1;
            }
            uint32_t past = _past_annotations(context, definition);
            return past + 1 < syntax::child_count(context.tree, definition) && _kind(context, syntax::child(context.tree, definition, past + 1)) == syntax::node_kind_t::type_parameters ? 3 : 2;
        }

        uint32_t _parameters_node(const _context_t &context, uint32_t definition, bool method)
        {
            uint32_t at = _past_annotations(context, definition) + _head_parts(context, definition, method);
            uint32_t part = syntax::child(context.tree, definition, at);
            return _kind(context, part) == syntax::node_kind_t::type_parameters ? syntax::child(context.tree, definition, at + 1) : part;
        }

        type_t _bound_type(const _checker_t *checker, symbol_t parameter)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, parameter._value);
            if (checker->binding._value != 0 && row.target._value == checker->binding._value)
            {
                uint32_t place = parameter._value - core::at(&checker->model->symbols, checker->binding._value).first_field;
                return place < checker->bound.count ? checker->bound.data[place] : TYPE_ERROR;
            }
            return row.type;
        }

        // E1408 at a constraint, its note saying why (plans/006-abstraction 03 R6).
        static void _not_a_constraint(_checker_t *checker, const _context_t &context, uint32_t node, const char *why)
        {
            source::range_t range = _range(context, node);
            diagnostics::report(checker->diagnostics, code_t::e1408, range, _text(checker, range));
            diagnostics::note(checker->diagnostics, core::text(why));
        }

        // A generic's type parameters (14, 03 R2, R6): each a symbol of its own kind, its type a parameter type, its
        // name in upper case as a constant's and visible wherever no other name of it is. Its constraints are each one
        // of the seven built-in ones, whose bits it gathers with what each includes, or an interface, gathered in the
        // model's run; anything else, or one named twice, is E1408. The symbols are made first, so they follow one
        // another, and the constraints resolved after.
        //
        // The symbols are `_type_parameter_symbols`', the names and constraints `_type_parameter_constraints`': a
        // generic function's both where its signature is made, a generic type's symbols at collection, since its own
        // instance's fields name them, and its constraints once every module's names are bound (03 R8).
        bool _type_parameter_symbols(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t list)
        {
            uint32_t count = syntax::child_count(context.tree, list);
            symbol_t first = {0};
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t parameter = syntax::child(context.tree, list, index);
                uint32_t name_node = syntax::child(context.tree, parameter, 0);
                core::name_t name = _name(context, name_node);
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::type_parameter, .name = name, .module = context.module, ._place = {.file = context.file, .node = parameter, .name_node = name_node}, .type = TYPE_ERROR, .flags = SYMBOL_TYPE, .target = function});
                if (symbol._value == 0)
                {
                    _refused(checker);
                    return false;
                }
                first = index == 0 ? symbol : first;
                type_t type = TYPE_ERROR;
                if (!intern_parameter(&checker->model->types, symbol._value, _text(checker, _range(context, name_node)), &type))
                {
                    _refused(checker);
                    return false;
                }
                _row(checker, symbol).type = type;
                _record_symbol(context, name_node, symbol);
            }
            symbol_row_t &row = _row(checker, function);
            row.first_field = first._value;
            row.field_count = count;
            row.flags |= SYMBOL_GENERIC;
            return true;
        }

        void _type_parameter_constraints(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t list)
        {
            uint32_t count = syntax::child_count(context.tree, list);
            symbol_t first = {_row(checker, function).first_field};
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                symbol_t symbol = {first._value + index};
                uint32_t parameter = syntax::child(context.tree, list, index);
                uint32_t name_node = syntax::child(context.tree, parameter, 0);
                // Upper case, as a constant (14); and no name visible where it is declared, nor an earlier parameter's.
                _check_name(checker, context, name_node, true);
                core::name_t name = _name(context, name_node);
                symbol_t earlier = {0};
                for (uint32_t before = first._value; before < symbol._value && earlier._value == 0; before++)
                {
                    earlier = _row(checker, {before}).name._value == name._value ? symbol_t{before} : earlier;
                }
                _context_t outside = context;
                outside.generic = {0};
                symbol_t visible = earlier._value != 0 ? earlier : _lookup(checker, outside, name);
                if (visible._value != 0)
                {
                    source::range_t range = _range(context, name_node);
                    diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                    if (visible._value < checker->model->first_declared)
                    {
                        diagnostics::note(checker->diagnostics, core::text("it is a built-in name of the universe scope, which no declaration may reuse"));
                    }
                    else
                    {
                        const symbol_row_t &other = _row(checker, visible);
                        diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), core::text("declared here first"));
                    }
                }
                uint32_t constraints = 0;
                uint32_t written = 0; // the built-in ones written, each once
                uint32_t first_interface = checker->model->constraint_interfaces.count;
                uint32_t parts = syntax::child_count(context.tree, parameter);
                for (uint32_t part = 1; part < parts && !checker->refused; part++)
                {
                    uint32_t node = syntax::child(context.tree, parameter, part);
                    symbol_t named = _kind(context, node) == syntax::node_kind_t::name ? _lookup(checker, outside, _name(context, node)) : symbol_t{0};
                    if (named._value != 0 && _row(checker, named).kind == symbol_kind_t::constraint)
                    {
                        _record_symbol(context, node, named);
                        _use(checker, named);
                        uint32_t bit = _row(checker, named).constraints;
                        if (written & bit)
                        {
                            _not_a_constraint(checker, context, node, "the type parameter names it twice");
                            continue;
                        }
                        written |= bit;
                        constraints |= constraint_closure(bit);
                        continue;
                    }
                    type_t interface = _resolve_type(checker, outside, node);
                    if (same(interface, TYPE_ERROR))
                    {
                        continue; // reported where it was resolved
                    }
                    if (!is_interface(&checker->model->types, interface))
                    {
                        _not_a_constraint(checker, context, node, "a constraint is one of the seven built-in ones (`comparable`, `ordered`, `numeric`, `integer`, `hashable`, `defaulted`, `printable`) or an interface");
                        continue;
                    }
                    bool twice = false;
                    for (uint32_t at = first_interface; at < checker->model->constraint_interfaces.count && !twice; at++)
                    {
                        twice = same(checker->model->constraint_interfaces.data[at], interface);
                    }
                    if (twice)
                    {
                        _not_a_constraint(checker, context, node, "the type parameter names it twice");
                        continue;
                    }
                    if (!core::push(&checker->model->constraint_interfaces, interface))
                    {
                        _refused(checker);
                        return;
                    }
                }
                symbol_row_t &made = _row(checker, symbol);
                made.constraints = constraints;
                made.first_field = first_interface;
                made.field_count = checker->model->constraint_interfaces.count - first_interface;
            }
        }

        static bool _type_parameters(_checker_t *checker, const _context_t &context, symbol_t function, uint32_t list)
        {
            if (!_type_parameter_symbols(checker, context, function, list))
            {
                return false;
            }
            _type_parameter_constraints(checker, context, function, list);
            return !checker->refused;
        }

        // The generic an inline function is written in, through the inline functions around it, whose type parameters
        // its signature names as its body does (14, plans/006-abstraction 03 R2, AQ458); 0 in no generic's body.
        static symbol_t _enclosing_generic(_checker_t *checker, symbol_t function)
        {
            symbol_t around = function;
            while (around._value != 0 && (_row(checker, around).flags & SYMBOL_INLINE))
            {
                around = _row(checker, around).target;
            }
            // Held by a body's constant or a length, the definition it is written in; by a default or a case's value,
            // its record's, a generic type's own instance's (006/04 Q10, R21), so a type parameter it names is its
            // generic's.
            while (around._value != 0 && (_row(checker, around).kind == symbol_kind_t::local_constant || is_nameless(_row(checker, around).kind)))
            {
                around = _row(checker, around).target;
            }
            symbol_kind_t holder = around._value != 0 ? _row(checker, around).kind : symbol_kind_t::none;
            around = holder == symbol_kind_t::field || holder == symbol_kind_t::enum_case ? _owner_record(checker, around) : around;
            const symbol_row_t &row = _row(checker, around);
            return (row.flags & SYMBOL_GENERIC) ? around : (row.flags & SYMBOL_INSTANCE) ? row.target : symbol_t{0};
        }

        void _signature(_checker_t *checker, symbol_t function, core::array_t<symbol_t> *parameters, core::array_t<type_t> *types, core::array_t<parameter_mode_t> *modes)
        {
            symbol_row_t &row = _row(checker, function);
            // The error type until the signature is made, so a refusal on the way leaves no type that is none (AQ32).
            row.type = TYPE_ERROR;
            _context_t context = _context(checker, place_of(row).file);
            if (row.flags & SYMBOL_INLINE)
            {
                context.generic = _enclosing_generic(checker, function);
            }
            uint32_t definition = place_of(row).node;
            // A method's parameters follow its type's name and its own; its receiver is its first parameter (02 R2). An
            // inline function's come first, with no name before them (12, plans/006-abstraction 01).
            bool method = row.kind == symbol_kind_t::method;
            uint32_t index = _kind(context, definition) == syntax::node_kind_t::inline_function ? 0 : _past_annotations(context, definition) + _head_parts(context, definition, method);
            if (_node(context, definition).flags & syntax::NODE_ASYNC)
            {
                _unsupported(checker, feature_t::coroutines, context.file, _range(context, definition));
                _row(checker, function).type = TYPE_ERROR;
                return;
            }
            // A generic type's method names its head's parameters, and its instance them bound (03 R8).
            if (method && (row.flags & SYMBOL_GENERIC))
            {
                context.generic = function;
            }
            else if (method && (row.flags & SYMBOL_INSTANCE))
            {
                context.generic = row.target;
            }
            uint32_t part = syntax::child(context.tree, definition, index);
            if (_kind(context, part) == syntax::node_kind_t::type_parameters)
            {
                // A generic function (14, plans/006-abstraction 03): its type parameters, visible in the rest of its
                // signature and in its body. A method's own are not in this version (R8): E1409, the method kept
                // without them.
                if (method)
                {
                    // In error from here, so its signature's names of them and its body report nothing more, and its
                    // uses are quiet.
                    diagnostics::report(checker->diagnostics, code_t::e1409, _range(context, part));
                    diagnostics::note(checker->diagnostics, core::text("a method takes its type's type parameters, and has none of its own in this version"));
                    _row(checker, function).flags |= SYMBOL_ERRONEOUS;
                    return;
                }
                else if (_row(checker, function).flags & SYMBOL_INSTANCE)
                {
                    context.generic = _row(checker, function).target; // its generic's parameters, bound (03 R3)
                }
                else if (!_type_parameters(checker, context, function, part))
                {
                    return;
                }
                else
                {
                    context.generic = function;
                }
                part = syntax::child(context.tree, definition, ++index);
            }
            uint32_t list = part;
            core::clear(parameters);
            core::clear(types);
            core::clear(modes);
            if (method)
            {
                // A distinct type's or an enum's receiver typed by need: its methods may be collected while it is
                // still being resolved, at the first check that needs them (006/04 R17).
                symbol_t owner = _row(checker, function).target;
                symbol_kind_t owner_kind = _row(checker, owner).kind;
                if (owner_kind == symbol_kind_t::distinct_type || owner_kind == symbol_kind_t::enumeration)
                {
                    type_t owned = owner_kind == symbol_kind_t::distinct_type ? _definition_type_walked(checker, owner) : _enumeration_type(checker, owner);
                    _row(checker, {function._value + 1}).type = owned;
                }
                const symbol_row_t &receiver = _row(checker, {function._value + 1});
                if (!core::push(types, receiver.type) || !core::push(modes, receiver.mode))
                {
                    _refused(checker);
                    return;
                }
            }
            uint32_t count = syntax::child_count(context.tree, list);
            for (uint32_t parameter_index = 0; parameter_index < count; parameter_index++)
            {
                uint32_t parameter = syntax::child(context.tree, list, parameter_index);
                uint32_t name_index = _past_annotations(context, parameter);
                uint32_t name_node = syntax::child(context.tree, parameter, name_index);
                uint32_t parts = syntax::child_count(context.tree, parameter);
                // A parameter without a type is E0513, the parser's: its type is unknown, so nothing depends on it. Its
                // own type may be a span (11), passed by reference alone (E1102 at the type for a by-value one).
                checker->span_parameter = true;
                type_t type = name_index + 1 < parts ? _resolve_type(checker, context, syntax::child(context.tree, parameter, name_index + 1)) : TYPE_ERROR;
                checker->span_parameter = false;
                uint8_t flags = _node(context, parameter).flags;
                parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : ((flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value);
                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));
                    type = TYPE_ERROR;
                }
                // A parameter of a function type is passed by value alone (R25): its type in error after, so nothing
                // follows from it.
                type = _function_by_reference(checker, context, type, mode, _node(context, name_node).first_token) ? TYPE_ERROR : type;
                _check_parameter_name(checker, context, function, name_node);
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::parameter, .name = _name(context, name_node), .module = context.module, ._place = {.file = context.file, .node = parameter, .name_node = name_node}, .type = type, .mode = mode});
                if (symbol._value == 0 || !core::push(parameters, symbol) || !core::push(types, type) || !core::push(modes, mode))
                {
                    _refused(checker);
                    return;
                }
                // The first of the function's parameters to take the name is the one a later clash names.
                const _parameter_name_t *taken = core::find(&checker->parameter_names, _name(context, name_node));
                if (!(taken && taken->function._value == function._value) && !core::insert(&checker->parameter_names, _name(context, name_node), {.function = function, .parameter = symbol}))
                {
                    _refused(checker);
                    return;
                }
                _record_symbol(context, parameter, symbol);
                _record_symbol(context, name_node, symbol);
            }
            // The results: none is a call with no value, one is its type, several are a `results` type (05).
            type_t result = {0};
            uint32_t results = syntax::child(context.tree, definition, index + 1);
            if (_kind(context, results) == syntax::node_kind_t::results && syntax::child_count(context.tree, results) == 1)
            {
                result = _resolve_type(checker, context, syntax::child(context.tree, results, 0));
            }
            else
            {
                core::array_t<type_t> listed = {.allocator = checker->allocator};
                uint32_t result_count = _kind(context, results) == syntax::node_kind_t::results ? syntax::child_count(context.tree, results) : 0;
                for (uint32_t result_index = 0; result_index < result_count; result_index++)
                {
                    if (!core::push(&listed, _resolve_type(checker, context, syntax::child(context.tree, results, result_index))))
                    {
                        _refused(checker);
                    }
                }
                if (!intern_results(&checker->model->types, {.data = listed.data, .count = listed.count}, &result))
                {
                    _refused(checker);
                }
                core::destroy(&listed);
            }
            type_t signature = TYPE_ERROR;
            if (!intern_signature(&checker->model->types, {.data = types->data, .count = types->count}, {.data = modes->data, .count = modes->count}, result, &signature))
            {
                _refused(checker);
            }
            _row(checker, function).type = signature;
            // A generic's parameters, its receiver among them, are as many in every instance: past E9910's 255 it is
            // the generic's, reported once by its own check, at its name (03 R4, AQ463). Its results' count, a
            // `&mutable` parameter's write-back among them, is its instance's, since only a scalar's is written back.
            if ((_row(checker, function).flags & SYMBOL_GENERIC) && types->count > 255)
            {
                diagnostics::report(checker->diagnostics, code_t::e9910, _range(context, place_of(_row(checker, function)).name_node));
            }
        }

        // ---- public faces -------------------------------------------------------------------------------------------

        // `symbol` where it is a type of its own its module does not export (17 "Export"), 0 for any other: a built-in
        // type, a type parameter, or a name in error, reported where it stands.
        static symbol_t _private_definition(_checker_t *checker, symbol_t symbol)
        {
            if (symbol._value == 0)
            {
                return symbol;
            }
            const symbol_row_t &row = _row(checker, symbol);
            bool defined = row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type ||
                           row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::generic_type;
            return defined && !(row.flags & SYMBOL_EXPORTED) ? symbol : symbol_t{0};
        }

        // The first definition its module does not export that a written type names, in the order it is written, at any
        // depth and in every form (17 "Export", AQ534). An alias counts by its own name, its right side being its own
        // public face; a fixed array's length names no type; and a name through a module is one it exports. 0 when
        // every one it names is exported. A written type's nesting is the parser's, which bounds this recursion.
        static symbol_t _private_written(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t first = 0;
            switch (syntax::type_kind(context.tree, node))
            {
            case syntax::node_kind_t::name:
                return _private_definition(checker, _meaning(checker, _lookup(checker, context, _name(context, node))));
            case syntax::node_kind_t::map_type:
            {
                symbol_t key = _private_written(checker, context, syntax::map_type_part(context.tree, node, 0));
                return key._value != 0 ? key : _private_written(checker, context, syntax::map_type_part(context.tree, node, 1));
            }
            case syntax::node_kind_t::postfix:
            {
                // A generic type's instance, `box[size]`, or a type a module exports, `shapes.box[size]`.
                symbol_t module = {0};
                first = _is_qualified(checker, context, node, &module) ? 2u : 0u;
                break;
            }
            case syntax::node_kind_t::fixed_array_type:
                first = 1;
                break;
            case syntax::node_kind_t::optional_type:
            case syntax::node_kind_t::array_type:
            case syntax::node_kind_t::result_type: // its success values, then its error
            case syntax::node_kind_t::results:
            case syntax::node_kind_t::function_type: // its parameters, then its results
            case syntax::node_kind_t::parameter_type:
            case syntax::node_kind_t::bracket:
            case syntax::node_kind_t::task_type:
                break;
            case syntax::node_kind_t::error:
                return {0}; // the parser's, which it reported
            default:
                // Every form a type is written in is above, so one added stops here and is never passed over quietly.
                PYCO_SCRIPT_ASSERT(false, "a written type's form");
                return {0};
            }
            symbol_t found = {0};
            for (uint32_t index = first; index < syntax::child_count(context.tree, node) && found._value == 0; index++)
            {
                found = _private_written(checker, context, syntax::child(context.tree, node, index));
            }
            return found;
        }

        // The first of a type's own row, `first` to `end` its operands' that are types, in the order they are written.
        static symbol_t _private_among(const _checker_t *checker, const type_row_t &row, uint32_t first, uint32_t end, uint32_t step)
        {
            symbol_t found = {0};
            for (uint32_t index = first; index < end && found._value == 0; index += step)
            {
                found = checker->private_names.data[checker->model->types.operands.data[row.first + index]];
            }
            return found;
        }

        // The same of a type no source writes, a constant's, from the type (AQ534): its aliases are not to be seen in
        // it. Read for each row of the table in turn, once a program: a type's parts are earlier rows, so each is known
        // by then, and a part shared by many is opened once (AQ563). Every kind named with no fallback, so a kind added
        // is a compile error here.
        static symbol_t _private_in_row(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            const type_row_t &row = core::at(&types->rows, type._value);
            switch (row.kind)
            {
            case type_kind_t::none:
            case type_kind_t::error:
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
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::string:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
            case type_kind_t::parameter:
            case type_kind_t::handle: // a host's, exported
                return {0};
            case type_kind_t::distinct:
                return _private_definition(checker, {distinct_symbol(types, type)});
            case type_kind_t::interface:
                return _private_definition(checker, {interface_symbol(types, type)});
            case type_kind_t::structure:
            case type_kind_t::enumeration:
            {
                symbol_t definition = is_structure(types, type) ? _structure_of(checker, type) : symbol_t{enumeration_symbol(types, type)};
                if (!(_row(checker, definition).flags & SYMBOL_INSTANCE))
                {
                    return _private_definition(checker, definition);
                }
                // A generic type's instance: its generic, then its arguments, after its symbol and an enum's integer.
                symbol_t generic = _private_definition(checker, _row(checker, definition).target);
                return generic._value != 0 ? generic : _private_among(checker, row, row.kind == type_kind_t::enumeration ? 2 : 1, row.count, 1);
            }
            case type_kind_t::fixed:
                return _private_among(checker, row, 0, 1, 1); // its element, then its length
            case type_kind_t::optional:
            case type_kind_t::array:
            case type_kind_t::span:
            case type_kind_t::map:
            case type_kind_t::result:
            case type_kind_t::results:
                return _private_among(checker, row, 0, row.count, 1);
            case type_kind_t::signature:
            {
                // Each parameter's type and mode, then its result.
                symbol_t parameter = _private_among(checker, row, 0, row.count - 1, 2);
                return parameter._value != 0 ? parameter : _private_among(checker, row, row.count - 1, row.count, 1);
            }
            }
            return {0};
        }

        static symbol_t _private_held(_checker_t *checker, type_t type)
        {
            while (checker->private_names.count <= type._value)
            {
                if (!core::push(&checker->private_names, _private_in_row(checker, {checker->private_names.count})))
                {
                    _refused(checker);
                    return {0};
                }
            }
            return checker->private_names.data[type._value];
        }

        // E1709 (17 "Export") at `node`, a place in an exported definition's public face, for `owner`, a definition
        // its module does not export, with the machine fix that exports it. False when there is none.
        static bool _private_reported(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t owner)
        {
            if (owner._value == 0)
            {
                return false;
            }
            const symbol_row_t &row = _row(checker, owner);
            diagnostics::report(checker->diagnostics, code_t::e1709, _range(context, node));
            _context_t defined = _context(checker, place_of(row).file);
            source::location_t start = _range(defined, place_of(row).node).start;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("export the type"));
            diagnostics::edit(checker->diagnostics, {.start = start, .end = start}, core::text("export "));
            return true;
        }

        // The same at a type node, once, for the first private name in it; `type` is the node's, and one in error is
        // quiet, its own report the user's.
        static bool _public_type(_checker_t *checker, const _context_t &context, uint32_t node, type_t type)
        {
            return !same(type, TYPE_ERROR) && _private_reported(checker, context, node, _private_written(checker, context, node));
        }

        // An exported definition's public face (17): a function's parameters and results, whose calls are then quiet,
        // as its signature is in error; a constant's type, at its name; a struct's fields' types; an alias's or a
        // distinct type's right side (005/02 R5).
        static void _check_public_faces(_checker_t *checker, uint32_t collected)
        {
            for (uint32_t index = checker->model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t row = core::at(&checker->model->symbols, index);
                if (!(row.flags & SYMBOL_EXPORTED) || (row.flags & SYMBOL_ERRONEOUS) || _is_copy(checker, index))
                {
                    continue;
                }
                _context_t context = _context(checker, place_of(row).file);
                if ((row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method) && !same(row.type, TYPE_ERROR))
                {
                    // A method's face is its parameters and results; its receiver's type is E1708's (17).
                    uint32_t at = _past_annotations(context, place_of(row).node) + _head_parts(context, place_of(row).node, row.kind == symbol_kind_t::method);
                    at += _kind(context, syntax::child(context.tree, place_of(row).node, at)) == syntax::node_kind_t::type_parameters ? 1 : 0;
                    uint32_t parameters = syntax::child(context.tree, place_of(row).node, at);
                    bool private_face = false;
                    // A generic's constraints are part of its face (plans/006-abstraction 03 R9): a caller must name
                    // what it meets, so a private interface there is E1709 at the constraint, with its fix.
                    for (uint32_t parameter = row.first_field; (row.flags & SYMBOL_GENERIC) && parameter < row.first_field + row.field_count; parameter++)
                    {
                        const symbol_row_t &held = _row(checker, {parameter});
                        for (uint32_t part = 1; part < syntax::child_count(context.tree, place_of(held).node); part++)
                        {
                            uint32_t node = syntax::child(context.tree, place_of(held).node, part);
                            symbol_t named = _kind(context, node) == syntax::node_kind_t::name ? _meaning(checker, _lookup(checker, context, _name(context, node))) : symbol_t{0};
                            if (named._value != 0 && _row(checker, named).kind == symbol_kind_t::interface_type)
                            {
                                PYCO_SCRIPT_UNUSED(_public_type(checker, context, node, _row(checker, named).type));
                            }
                        }
                    }
                    for (uint32_t parameter = 0; parameter < syntax::child_count(context.tree, parameters); parameter++)
                    {
                        uint32_t node = syntax::child(context.tree, parameters, parameter);
                        uint32_t parts = syntax::child_count(context.tree, node);
                        uint32_t type_node = parts > 0 ? syntax::child(context.tree, node, parts - 1) : 0;
                        private_face = (type_node != 0 && _public_type(checker, context, type_node, core::at(&context.side->types, _place(context, type_node)))) || private_face;
                    }
                    uint32_t results = syntax::child(context.tree, place_of(row).node, at + 1);
                    uint32_t count = _kind(context, results) == syntax::node_kind_t::results ? syntax::child_count(context.tree, results) : 0;
                    for (uint32_t result = 0; result < count; result++)
                    {
                        uint32_t type_node = syntax::child(context.tree, results, result);
                        private_face = _public_type(checker, context, type_node, core::at(&context.side->types, _place(context, type_node))) || private_face;
                    }
                    if (private_face)
                    {
                        _row(checker, {index}).flags |= SYMBOL_ERRONEOUS;
                    }
                }
                else if (row.kind == symbol_kind_t::constant)
                {
                    PYCO_SCRIPT_UNUSED(_private_reported(checker, context, place_of(row).name_node, _private_held(checker, row.type)));
                }
                else if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration)
                {
                    // A struct's fields, and an enum's payload fields, which its cases export with it (17, 005/03).
                    uint32_t first = 0;
                    uint32_t count = _record_fields(checker, {index}, &first);
                    for (uint32_t field = first; field < first + count; field++)
                    {
                        const symbol_row_t &member = _row(checker, {field});
                        PYCO_SCRIPT_UNUSED(_public_type(checker, context, _field_type_node(context, place_of(member).node), member.type));
                    }
                }
                else if (row.kind == symbol_kind_t::interface_type)
                {
                    // Each member's parameters and results, as a function's are (02 R11).
                    for (uint32_t member = index + 1; member <= index + row.field_count; member++)
                    {
                        uint32_t definition = place_of(_row(checker, {member})).node;
                        uint32_t at = _past_annotations(context, definition) + 1;
                        uint32_t parameters = syntax::child(context.tree, definition, at);
                        for (uint32_t parameter = 0; parameter < syntax::child_count(context.tree, parameters); parameter++)
                        {
                            uint32_t node = syntax::child(context.tree, parameters, parameter);
                            uint32_t parts = syntax::child_count(context.tree, node);
                            uint32_t name_index = _past_annotations(context, node);
                            uint32_t type_node = name_index + 1 < parts ? syntax::child(context.tree, node, name_index + 1) : 0;
                            PYCO_SCRIPT_UNUSED(type_node != 0 && _public_type(checker, context, type_node, core::at(&context.side->types, _place(context, type_node))));
                        }
                        uint32_t results = at + 1 < syntax::child_count(context.tree, definition) ? syntax::child(context.tree, definition, at + 1) : 0;
                        uint32_t count = results != 0 && _kind(context, results) == syntax::node_kind_t::results ? syntax::child_count(context.tree, results) : 0;
                        for (uint32_t result = 0; result < count; result++)
                        {
                            uint32_t type_node = syntax::child(context.tree, results, result);
                            PYCO_SCRIPT_UNUSED(_public_type(checker, context, type_node, core::at(&context.side->types, _place(context, type_node))));
                        }
                    }
                }
                else if (row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type)
                {
                    uint32_t right = _right_of(checker, row);
                    type_t written = row.kind == symbol_kind_t::alias ? row.type : distinct_base(&checker->model->types, row.type);
                    PYCO_SCRIPT_UNUSED(_public_type(checker, context, right, written));
                }
            }
        }

        // ---- module-level statements --------------------------------------------------------------------------------

        // E0213 at what a statement declares, or at the statement. A `name := value` whose value is a constant
        // expression gets the fix to a constant, which is manual: the name's uses keep their spelling.
        static void _module_statement(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            syntax::node_kind_t kind = _kind(context, item);
            source::range_t range = _range(context, item);
            uint32_t names = 0;
            if (kind == syntax::node_kind_t::declaration)
            {
                names = syntax::child(context.tree, item, 0);
                range = _range(context, names);
            }
            else if (kind == syntax::node_kind_t::typed_declaration)
            {
                range = _range(context, syntax::child(context.tree, item, 0));
            }
            bool constant = false;
            uint32_t name_node = 0;
            if (names != 0)
            {
                uint32_t values = syntax::child(context.tree, item, 1);
                if (syntax::child_count(context.tree, names) == 1 && syntax::child_count(context.tree, values) == 1 && _kind(context, syntax::child(context.tree, names, 0)) == syntax::node_kind_t::name)
                {
                    name_node = syntax::child(context.tree, names, 0);
                    _context_t module_level = context;
                    module_level.requires_constant = true;
                    _operand_t value = _expression(checker, module_level, syntax::child(context.tree, values, 0), TYPE_NONE);
                    constant = value.value._value != 0;
                }
            }
            diagnostics::report(checker->diagnostics, code_t::e0213, range);
            if (!constant)
            {
                return;
            }
            // `name := value` becomes `NAME :: value`.
            core::string_builder_t *upper = _scratch(checker);
            core::string_view_t name = _text(checker, _range(context, name_node));
            for (uint32_t at = 0; at < name.length; at++)
            {
                char letter = name.data[at];
                if (!core::append_byte(upper, _is_lower(letter) ? static_cast<char>(letter - 'a' + 'A') : letter))
                {
                    _refused(checker);
                }
            }
            uint32_t define = _node(context, names).last_token + 1;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("define a constant"));
            diagnostics::edit(checker->diagnostics, _range(context, name_node), core::view(upper));
            diagnostics::edit(checker->diagnostics, _token_range(context, define), core::text("::"));
        }

        // ---- check() ------------------------------------------------------------------------------------------------

        // The phases in order, each begun only while nothing was refused, and each one's loop stopped by a refusal:
        // past one the model is incomplete, and a later phase would read what it left unmade (AQ32).
        // ---- methods ------------------------------------------------------------------------------------------------

        // E0611 (06 "Methods") at `range`, with its note when there is one.
        static void _no_method_here(_checker_t *checker, source::range_t range, core::string_view_t note)
        {
            diagnostics::report(checker->diagnostics, code_t::e0611, range);
            if (note.length > 0)
            {
                diagnostics::note(checker->diagnostics, note);
            }
        }

        // The type a method definition's type name names, a struct or a distinct type of the method's own module (06,
        // 16, 17 "Modules together"), or 0 once what it names is reported: E0611 for a built-in type, a name that is no
        // type, a type of another module, an interface (02 R9) and an alias, whose note names its target (005/02 R5);
        // `unsupported` for M4's other kinds; E0202 for a name nothing declares.
        static symbol_t _method_type(_checker_t *checker, const _context_t &context, uint32_t type_name, source::range_t head)
        {
            if (_kind(context, type_name) != syntax::node_kind_t::name)
            {
                _no_method_here(checker, _range(context, type_name), {});
                return {0};
            }
            symbol_t found = _lookup(checker, context, _name(context, type_name));
            if (found._value == 0)
            {
                _undefined(checker, context, type_name);
                return {0};
            }
            symbol_t symbol = _meaning(checker, found);
            const symbol_row_t &row = _row(checker, symbol);
            if (row.flags & SYMBOL_ERRONEOUS)
            {
                return {0};
            }
            if ((row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::generic_type) && row.module == context.module)
            {
                _record_symbol(context, type_name, symbol);
                return symbol;
            }
            if (row.kind == symbol_kind_t::alias)
            {
                // A method is its type's, never a spelling's: one type's members never depend on the name written. Its
                // target by need, the methods being collected before the aliases' phase when a check needs them (R17).
                PYCO_SCRIPT_UNUSED(_definition_type_walked(checker, symbol));
                if (_row(checker, symbol).flags & SYMBOL_ERRONEOUS)
                {
                    return {0};
                }
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`")) && core::append(note, _text(checker, _range(context, type_name))) && core::append(note, core::text("` is another name of `")) &&
                               append_type_name(note, &checker->model->types, _row(checker, symbol).type) && core::append(note, core::text("`: a method is defined on the type itself"));
                if (!written)
                {
                    _refused(checker);
                }
                _no_method_here(checker, _range(context, type_name), core::view(note));
                return {0};
            }
            if (row.kind == symbol_kind_t::unsupported_definition && (row.flags & SYMBOL_TYPE) && row.module == context.module)
            {
                _unsupported(checker, row.feature, context.file, head);
                return {0};
            }
            if (row.kind == symbol_kind_t::interface_type)
            {
                // An interface's members are signatures, which its satisfying types' methods meet (06, 13; plans/
                // 006-abstraction 02 R9).
                _record_symbol(context, type_name, symbol);
                _no_method_here(checker, _range(context, type_name), core::text("an interface has no methods of its own: a method is defined on a type that satisfies it"));
                return {0};
            }
            if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::generic_type || ((row.flags & SYMBOL_TYPE) && found._value != symbol._value))
            {
                _no_method_here(checker, head, core::text("a method is defined in the module that defines its type"));
                return {0};
            }
            _no_method_here(checker, _range(context, type_name), row.kind == symbol_kind_t::built_in_type ? core::text("a built-in type has no methods a script defines") : core::text("a method is defined on a type"));
            return {0};
        }

        // Whether a generic type's method's head restates its type's parameters (14, 03 R8): as many, each a name
        // alone, written after the type's name; E1407 at the head otherwise, its machine fix writing the type's own.
        static bool _restates_parameters(_checker_t *checker, const _context_t &context, symbol_t type, uint32_t type_name, uint32_t list, source::range_t head)
        {
            const symbol_row_t &row = _row(checker, type);
            bool restated = list != 0 && syntax::child_count(context.tree, list) == row.field_count;
            for (uint32_t index = 0; restated && index < row.field_count; index++)
            {
                restated = syntax::child_count(context.tree, syntax::child(context.tree, list, index)) == 1; // a name, no constraint
            }
            if (restated)
            {
                return true;
            }
            diagnostics::report(checker->diagnostics, code_t::e1407, head);
            core::string_builder_t *written = _scratch(checker);
            bool kept = core::append(written, core::text("["));
            for (uint32_t index = 0; index < row.field_count && kept; index++)
            {
                kept = (index == 0 || core::append(written, core::text(", "))) && core::append(written, core::text_of(checker->interner, _row(checker, {row.first_field + index}).name));
            }
            if (!kept || !core::append(written, core::text("]")))
            {
                _refused(checker);
                return false;
            }
            source::range_t at = _range(context, type_name);
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("restate the type's parameters"));
            diagnostics::edit(checker->diagnostics, list != 0 ? _range(context, list) : source::range_t{.start = at.end, .end = at.end}, core::view(written));
            return false;
        }

        // A generic type's method (03 R8): a generic over its head's parameters, which take the type's constraints by
        // place, its receiver the type's instance at them; checked once, and instantiated at each instance it is
        // called on.
        static bool _generic_method(_checker_t *checker, const _context_t &context, symbol_t method, symbol_t type, uint32_t list)
        {
            if (!_type_parameter_symbols(checker, context, method, list))
            {
                return false;
            }
            _type_parameter_constraints(checker, context, method, list);
            const symbol_row_t &row = _row(checker, method);
            core::array_t<type_t> parameters = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < row.field_count && kept; index++)
            {
                const symbol_row_t &own = _row(checker, {_row(checker, type).first_field + index});
                symbol_row_t &restated = _row(checker, {_row(checker, method).first_field + index});
                restated.constraints = own.constraints;
                restated.first_field = own.first_field;
                restated.field_count = own.field_count;
                kept = core::push(&parameters, restated.type);
            }
            type_t receiver = TYPE_ERROR;
            if (kept)
            {
                PYCO_SCRIPT_UNUSED(_type_instance(checker, _range(context, list), type, {.data = parameters.data, .count = parameters.count}, &receiver));
            }
            core::destroy(&parameters);
            if (!kept)
            {
                _refused(checker);
                return false;
            }
            _row(checker, {method._value + 1}).type = receiver;
            return !checker->refused;
        }

        // Each method definition (06 "Methods"), in the module's path and source order, once every type and field is
        // collected: a `method` symbol under its type's member table, with its receiver, the `this` parameter, right
        // after it (02 R1, R2). E0610 at the method for a name its type has already, labelled at the field or the
        // earlier method; E1708 for an exported method of a private type.
        static void _collect_methods(_checker_t *checker)
        {
            core::name_t receiver_name = {0};
            if (checker->method_items.count > 0 && !core::intern(checker->interner, core::text("this"), &receiver_name))
            {
                _refused(checker);
                return;
            }
            for (uint32_t index = 0; index < checker->method_items.count && !checker->refused; index++)
            {
                uint64_t entry = core::at(&checker->method_items, index);
                _context_t context = _context(checker, static_cast<uint32_t>(entry >> 32));
                uint32_t item = static_cast<uint32_t>(entry);
                uint32_t first = _past_annotations(context, item);
                uint32_t type_name = syntax::child(context.tree, item, first);
                uint32_t next = first + 1;
                bool generic = _kind(context, syntax::child(context.tree, item, next)) == syntax::node_kind_t::type_parameters;
                uint32_t name_node = syntax::child(context.tree, item, generic ? next + 1 : next);
                source::range_t head = _span(_range(context, type_name), _range(context, name_node));
                symbol_t type = _method_type(checker, context, type_name, head);
                if (type._value == 0)
                {
                    continue;
                }
                uint8_t flags = _node(context, item).flags;
                // A generic type's method restates its type's parameters on the receiver, their names alone (14, 03
                // R8): E1407 where it does not, its machine fix the type's own; a head with parameters on a type of
                // none is E1409's.
                bool generic_type = _row(checker, type).kind == symbol_kind_t::generic_type;
                uint32_t list = generic ? syntax::child(context.tree, item, next) : 0;
                if (generic && !generic_type)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1409, _range(context, list));
                    diagnostics::note(checker->diagnostics, core::text("a method's head restates its type's type parameters, and this type has none"));
                    continue;
                }
                if (generic_type && !_restates_parameters(checker, context, type, type_name, list, head))
                {
                    continue;
                }
                if (flags & syntax::NODE_ASYNC)
                {
                    _unsupported(checker, feature_t::coroutines, context.file, _range(context, item));
                    continue;
                }
                core::name_t name = _name(context, name_node);
                _check_name(checker, context, name_node, false);
                uint32_t symbol_flags = ((flags & syntax::NODE_EXPORTED) ? SYMBOL_EXPORTED : 0) | ((flags & syntax::NODE_MUTABLE) ? SYMBOL_MUTABLE : 0);
                symbol_t method = _add_symbol(checker, {.kind = symbol_kind_t::method, .name = name, .module = context.module, ._place = {.file = context.file, .node = item, .name_node = name_node}, .type = TYPE_ERROR, .flags = symbol_flags, .target = type});
                parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : parameter_mode_t::reference;
                symbol_t receiver = method._value != 0 ? _add_symbol(checker, {.kind = symbol_kind_t::parameter, .name = receiver_name, .module = context.module, ._place = {.file = context.file, .node = item, .name_node = name_node}, .type = _row(checker, type).type, .flags = SYMBOL_RECEIVER, .mode = mode}) : symbol_t{0};
                if (receiver._value == 0)
                {
                    return;
                }
                PYCO_SCRIPT_ASSERT(receiver._value == method._value + 1, "a method's receiver follows it");
                _record_symbol(context, name_node, method);
                if (generic_type && !_generic_method(checker, context, method, type, list))
                {
                    return;
                }
                // A generic type's fields are its instances', its own one's here (03 R8).
                symbol_t earlier = _member(checker, type, name);
                earlier = earlier._value == 0 && generic_type ? _member(checker, _own_instance_of(checker, type), name) : earlier;
                if (earlier._value != 0)
                {
                    source::range_t range = _range(context, name_node);
                    const symbol_row_t &other = _row(checker, earlier);
                    diagnostics::report(checker->diagnostics, code_t::e0610, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(other).file), place_of(other).name_node), other.kind == symbol_kind_t::field ? core::text("the field") : core::text("the method defined first"));
                    _row(checker, method).flags |= SYMBOL_ERRONEOUS;
                    continue;
                }
                const uint32_t *last = core::find(&checker->last_method, type._value);
                if (!core::insert(&checker->members, _member_key(type, name), method) || (last && !core::insert(&checker->earlier_method, method._value, *last)) || !core::insert(&checker->last_method, type._value, method._value))
                {
                    _refused(checker);
                    return;
                }
                if ((symbol_flags & SYMBOL_EXPORTED) && !(_row(checker, type).flags & SYMBOL_EXPORTED))
                {
                    diagnostics::report(checker->diagnostics, code_t::e1708, head);
                }
            }
        }

        // Whether `name` is a component or a swizzle of a vector's or a `quat`'s `base`, or a column of a matrix (15).
        static bool _names_components(const type_table_t *types, type_t base, core::string_view_t name)
        {
            uint32_t indices[4] = {};
            if (is_matrix(types, base))
            {
                return name.length == 2 && name.data[0] == 'c' && component_index(name, &indices[0]) && indices[0] < matrix_count(types, base);
            }
            type_t component = TYPE_NONE;
            bool mixed = false;
            uint32_t count = math_components(types, base, &component);
            uint32_t letters = vector_letters(name, indices, &mixed);
            bool colored = is_quaternion(types, base) && letters != 0 && (name.data[0] == 'r' || name.data[0] == 'g' || name.data[0] == 'b' || name.data[0] == 'a');
            bool named = letters != 0 && !mixed && !colored;
            for (uint32_t at = 0; at < letters && at < 4; at++)
            {
                named = named && indices[at] < count;
            }
            return named;
        }

        // A distinct type's methods against what it keeps of its base (16), which is its member before any method is
        // written (06 "One namespace for members", AQ639): a struct's fields, an enum's cases, a string's own methods,
        // and a vector's, a `quat`'s and a matrix's components, columns and swizzles; E0610 at the method. It keeps no
        // method a script gave its base, and nothing of an array, a fixed array, a map, an optional or an interface.
        // Once every definition has its type, since a method may be collected before its type's base is known.
        static void _check_kept_members(_checker_t *checker, uint32_t collected)
        {
            const type_table_t *types = &checker->model->types;
            for (uint32_t index = checker->model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t method = _row(checker, {index});
                if (method.kind != symbol_kind_t::method || (method.flags & SYMBOL_ERRONEOUS) || _row(checker, method.target).kind != symbol_kind_t::distinct_type || !is_distinct(types, _row(checker, method.target).type))
                {
                    continue;
                }
                type_t base = representation(types, _row(checker, method.target).type);
                symbol_t kept = is_structure(types, base) ? _type_member(checker, base, method.name) : is_enumeration(types, base) ? _member(checker, {enumeration_symbol(types, base)}, method.name) : symbol_t{0};
                symbol_kind_t kind = kept._value != 0 ? _row(checker, kept).kind : symbol_kind_t::none;
                bool word = is_string(types, base) && _built_in_method_of(checker, base, method.name) != resolution_t::none;
                bool part = is_math_type(types, base) && _names_components(types, base, core::text_of(checker->interner, method.name));
                if (kind != symbol_kind_t::field && kind != symbol_kind_t::enum_case && !word && !part)
                {
                    continue;
                }
                source::range_t range = _range(_context(checker, place_of(method).file), place_of(method).name_node);
                diagnostics::report(checker->diagnostics, code_t::e0610, range, _text(checker, range));
                if (word || part)
                {
                    diagnostics::note(checker->diagnostics, word ? core::text("a distinct string keeps a string's own methods") : core::text("a distinct type over a vector, a `quat` or a matrix keeps its components, columns and swizzles"));
                }
                else
                {
                    _label_declared(checker, _row(checker, kept), kind == symbol_kind_t::field ? core::text("the field its base has") : core::text("the case its base has"));
                }
                _row(checker, {index}).flags |= SYMBOL_ERRONEOUS;
            }
        }

        void _methods_needed(_checker_t *checker)
        {
            if (!checker->methods_collected)
            {
                checker->methods_collected = true;
                _collect_methods(checker);
            }
        }

        static void _check_phases(_checker_t *checker)
        {
            model_t *model = checker->model;
            const program_t *program = checker->program;
            // Collection: every module's definitions, in path and source order, before anything resolves; then each
            // file's imports, which reach the modules' scopes.
            for (uint32_t file = 0; file < program->files.count && !checker->refused; file++)
            {
                _collect(checker, _context(checker, file));
            }
            if (checker->refused)
            {
                return;
            }
            _collect_imports(checker);
            // A generic type's parameters' names and constraints (03 R8), once every module's names are bound and
            // before any type is resolved, so its own instance's fields, and every instance, meet them.
            for (uint32_t index = model->first_declared; index < model->symbols.count && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if (row.kind == symbol_kind_t::generic_type)
                {
                    _context_t context = _context(checker, place_of(row).file);
                    _type_parameter_constraints(checker, context, {index}, syntax::child(context.tree, place_of(row).node, _past_annotations(context, place_of(row).node) + 1));
                }
            }
            core::array_t<symbol_t> symbols = {.allocator = checker->allocator};
            // Each `NAME :: right` classified, so constants and aliases are named by their own rules, before the
            // methods, so a method on an alias is E0611 (005/02 R5).
            uint32_t collected = model->symbols.count;
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if (row.kind == symbol_kind_t::constant && _kind(_context(checker, place_of(row).file), place_of(row).node) == syntax::node_kind_t::definition)
                {
                    _classify(checker, {index}, &symbols);
                }
            }
            // `NAME :: a or b` is named once both its sides are classified: a constant when either names a value
            // (AQ539).
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if ((row.kind == symbol_kind_t::constant || row.kind == symbol_kind_t::alias) && _kind(_context(checker, place_of(row).file), place_of(row).node) == syntax::node_kind_t::definition)
                {
                    _context_t context = _context(checker, place_of(row).file);
                    uint32_t right = _right_of(checker, row);
                    if (_kind(context, right) == syntax::node_kind_t::result_type)
                    {
                        _check_name(checker, context, place_of(row).name_node, _joins_values(checker, context, right));
                    }
                }
            }
            // Containment by the types' shapes, before any type that may hold a length is resolved (R34).
            _check_containment_shapes(checker, collected);
            // Every alias's target, distinct type's base and enum's underlying type, in path and source order, so E1601
            // stands at a cycle's first definition whichever use meets it first.
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                symbol_kind_t kind = core::at(&model->symbols, index).kind;
                if (kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type)
                {
                    PYCO_SCRIPT_UNUSED(_definition_type_walked(checker, {index}));
                }
                else if (kind == symbol_kind_t::enumeration)
                {
                    PYCO_SCRIPT_UNUSED(_enumeration_type(checker, {index}));
                }
            }
            _methods_needed(checker);
            collected = model->symbols.count;
            // The structs' fields' types, then containment by value and sizes (06), which signatures and constants use.
            _field_types(checker, collected);
            _instances_typed(checker);
            _check_kept_members(checker, collected);
            if (!checker->refused)
            {
                _check_containment(checker, collected);
            }
            _check_pending_keys(checker);
            // Every optional, result and fixed array written before the records were laid out (R17), a field's, an
            // alias's or a constant's; and an alias or a distinct type of one past a limit in error, its uses quiet.
            bool limited = !checker->refused && !_limits_judged(checker, 0, 0, {0});
            for (uint32_t index = model->first_declared; index < collected && limited && !checker->refused; index++)
            {
                const symbol_row_t row = core::at(&model->symbols, index); // a copy: a layout may complete an instance
                bool named = (row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type) && !(row.flags & SYMBOL_ERRONEOUS);
                if (named && _past_limits(_type_layout(checker, lowered(&model->types, row.type), &checker->layouts)))
                {
                    core::at(&model->symbols, index).type = TYPE_ERROR;
                    core::at(&model->symbols, index).flags |= SYMBOL_ERRONEOUS;
                }
            }
            // Signatures, then constants in dependency order, then the module level's statements.
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                symbol_kind_t kind = core::at(&model->symbols, index).kind;
                if (kind == symbol_kind_t::function || (kind == symbol_kind_t::method && !(core::at(&model->symbols, index).flags & SYMBOL_ERRONEOUS)))
                {
                    _resolve_constant(checker, {index | _SIGNATURE_NODE}); // made once, here or where it was first needed (006/04 R1)
                }
                else if (kind == symbol_kind_t::member && !(core::at(&model->symbols, index).flags & SYMBOL_ERRONEOUS))
                {
                    _resolve_constant(checker, {index | _SIGNATURE_NODE}); // by need too, as a function's (006/04 R17)
                }
            }
            checker->types_resolved = true;
            _member_signatures_held(checker, collected);
            core::destroy(&symbols);
            if (checker->refused)
            {
                return;
            }
            _check_entries(checker);
            // Constants, fields' defaults and enums' cases, in one dependency walk (06, 07, 005/01 R2, 005/03 R1); then
            // whether each enum's values differ.
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                symbol_kind_t kind = core::at(&model->symbols, index).kind;
                if (kind == symbol_kind_t::constant || kind == symbol_kind_t::field || kind == symbol_kind_t::enum_case || kind == symbol_kind_t::enumeration)
                {
                    _resolve_constant(checker, {index});
                }
            }
            _instances_defaulted(checker);
            checker->cases_resolved = true;
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if (row.kind == symbol_kind_t::enumeration && !(row.flags & SYMBOL_ERRONEOUS) && !_is_copy(checker, index))
                {
                    _check_case_values(checker, {index});
                }
            }
            // Each struct's default value, which a literal starts from and the IR copies (005/01 R7).
            for (uint32_t index = model->first_declared; index < collected && !checker->refused; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if (row.kind == symbol_kind_t::structure && !(row.flags & SYMBOL_ERRONEOUS))
                {
                    PYCO_SCRIPT_UNUSED(_default_value(checker, row.type));
                }
            }
            if (!checker->refused)
            {
                _check_public_faces(checker, collected);
            }
            for (uint32_t file = 0; file < program->files.count && !checker->refused; file++)
            {
                _context_t context = _context(checker, file);
                uint32_t count = syntax::child_count(context.tree, 0);
                for (uint32_t index = 0; index < count && !checker->refused; index++)
                {
                    uint32_t item = syntax::child(context.tree, 0, index);
                    if (_is_statement(_kind(context, item)))
                    {
                        checker->checks_open++; // an open check at level 0 for a need in it (006/04 R15)
                        _module_statement(checker, context, item);
                        checker->checks_open--;
                    }
                }
            }
            if (checker->refused)
            {
                return;
            }
            _check_bodies(checker);
            // An unused untyped float's default type stands in for a use only once every use is known: with every body
            // checked, when nothing was skipped as `unsupported` (05 R6). A missed diagnostic is allowed there, as a
            // tag left unmet is (R5); a false one is not.
            if (model->feature == feature_t::none && !checker->refused)
            {
                _finish_untyped_floats(checker);
            }
            if (!checker->refused)
            {
                _check_annotations(checker);
            }
            if (!checker->refused)
            {
                _check_uses(checker);
            }
        }

        static bool _start(_checker_t *checker)
        {
            model_t *model = checker->model;
            const program_t *program = checker->program;
            model->types.allocator = model->allocator;
            model->interner = checker->interner;
            model->symbols.allocator = model->allocator;
            model->constants.allocator = model->allocator;
            model->members.allocator = model->allocator;
            model->captures.allocator = model->allocator;
            model->built_in_values.allocator = model->allocator;
            model->conversions.allocator = model->allocator;
            model->conversion_methods.allocator = model->allocator;
            model->constraint_interfaces.allocator = model->allocator;
            model->string_bytes.allocator = model->allocator;
            model->layout_words.allocator = model->allocator;
            model->annotations.allocator = model->allocator;
            model->annotation_types.allocator = model->allocator;
            model->files.allocator = model->allocator;
            model->instance_tables.allocator = model->allocator;
            model->instance_boxes = nullptr;
            model->instance_names.allocator = model->allocator;
            // The model's maps take the check's seed while they are empty (V13, plans/003 10 R8).
            uint64_t seed = checker->options->map_seed;
            model->types._by_hash.seed = model->types._by_hash._capacity == 0 ? seed : model->types._by_hash.seed;
            if (!add_built_in_types(&model->types) || !core::push(&model->symbols, {}) || !core::push(&checker->declared, {}) || !core::push(&checker->type_declared, {}) ||
                !core::push(&checker->signature_declared, {}) || !core::push(&checker->body_declared, {}) || !core::push(&model->constants, {}) ||
                !core::push(&checker->floats, {}) || !core::resize(&model->files, program->files.count) || !core::resize(&checker->file_modules, program->files.count) ||
                !core::resize(&checker->scopes, program->modules.count) || !core::resize(&checker->file_scopes, program->files.count) ||
                !core::resize(&checker->siblings_read, program->sibling_directories.count))
            {
                return false;
            }
            for (uint32_t file = 0; file < program->files.count; file++)
            {
                file_model_t &side = core::at(&model->files, file);
                uint32_t nodes = core::at(&program->files, file)->nodes.count;
                side = {.first_node = 0,
                        .file = file,
                        .symbols = {.allocator = model->allocator}, .types = {.allocator = model->allocator}, .values = {.allocator = model->allocator}, .resolutions = {.allocator = model->allocator}, .prefixes = {.allocator = model->allocator, .seed = seed}, .wraps = {.allocator = model->allocator, .seed = seed},
                        .conversions = {.allocator = model->allocator, .seed = seed},
                        .casts = {.allocator = model->allocator, .seed = seed}};
                if (!core::resize(&side.symbols, nodes) || !core::resize(&side.types, nodes) || !core::resize(&side.values, nodes) || !core::resize(&side.resolutions, nodes))
                {
                    return false;
                }
            }
            for (uint32_t module = 0; module < program->modules.count; module++)
            {
                const module_t &described = core::at(&program->modules, module);
                for (uint32_t file = described.first_file; file < described.first_file + described.file_count; file++)
                {
                    core::at(&checker->file_modules, file) = module;
                    core::at(&checker->file_scopes, file).names.allocator = checker->allocator;
                    core::at(&checker->file_scopes, file).names.seed = seed;
                }
                _module_scope_t &scope = core::at(&checker->scopes, module);
                scope.names.allocator = checker->allocator;
                scope.names.seed = seed;
                scope.undefined.allocator = checker->allocator;
                scope.undefined.seed = seed;
            }
            if (!_build_universe(checker))
            {
                return false;
            }
            bool made = true;
            for (uint32_t module = 0; module < program->modules.count && made; module++)
            {
                switch (core::at(&program->modules, module).kind)
                {
                case module_kind_t::script:
                case module_kind_t::host: // together below: a host's module may name another's types
                    break;
                case module_kind_t::math:
                    made = _build_math(checker, module);
                    break;
                case module_kind_t::strings:
                    made = _build_strings(checker, module);
                    break;
                }
            }
            model->first_host = model->symbols.count;
            if (!made || !_build_host(checker))
            {
                return false;
            }
            model->first_declared = model->symbols.count;
            return true;
        }

        // A body's own arrays and maps given back (006/01 R8, 006/04 R14: the base's and each state past it by depth).
        static void _destroy_body(_body_t *body)
        {
            core::destroy(&body->names);
            core::destroy(&body->declared);
            core::destroy(&body->blocks);
            core::destroy(&body->loops);
            core::destroy(&body->fixed_walks);
            core::destroy(&body->loop_holds);
            core::destroy(&body->loop_steps);
            core::destroy(&body->undefined);
            core::destroy(&body->indexed);
            core::destroy(&body->declarations);
            core::destroy(&body->captures);
        }

        static void _finish(_checker_t *checker)
        {
            for (uint32_t module = 0; module < checker->scopes.count; module++)
            {
                core::destroy(&core::at(&checker->scopes, module).names);
                core::destroy(&core::at(&checker->scopes, module).undefined);
            }
            core::destroy(&checker->scopes);
            for (uint32_t file = 0; file < checker->file_scopes.count; file++)
            {
                core::destroy(&core::at(&checker->file_scopes, file).names);
            }
            core::destroy(&checker->file_scopes);
            core::destroy(&checker->universe);
            core::destroy(&checker->file_modules);
            core::destroy(&checker->declared);
            core::destroy(&checker->type_declared);
            core::destroy(&checker->signature_declared);
            core::destroy(&checker->body_declared);
            for (uint32_t index = 0; index < checker->instance_boxes.count; index++)
            {
                // Left only when the check stopped before its end moved them (`_start` refused).
                if (checker->instance_boxes.data[index] != nullptr)
                {
                    core::free(checker->allocator, checker->instance_boxes.data[index], sizeof(file_model_t), alignof(file_model_t));
                }
            }
            core::destroy(&checker->instance_boxes);
            core::destroy(&checker->dependencies);
            core::destroy(&checker->frames);
            core::destroy(&checker->components);
            core::destroy(&checker->found);
            core::destroy(&checker->floats);
            core::destroy(&checker->computations);
            core::destroy(&checker->text);
            _destroy_body(&checker->body);
            for (uint32_t depth = 0; depth < checker->bodies.count; depth++)
            {
                _destroy_body(checker->bodies.data[depth]);
                core::free(checker->allocator, checker->bodies.data[depth], sizeof(_body_t), alignof(_body_t));
            }
            core::destroy(&checker->bodies);
            core::destroy(&checker->built_in_values);
            core::destroy(&checker->conversions);
            core::destroy(&checker->arms_taken);
            core::destroy(&checker->misplaced);
            core::destroy(&checker->arm_bindings);
            core::destroy(&checker->bound);
            core::destroy(&checker->instances);
            core::destroy(&checker->instance_arguments);
            core::destroy(&checker->instance_by_hash);
            core::destroy(&checker->instance_same_hash);
            core::destroy(&checker->instance_places);
            core::destroy(&checker->generic_constants);
            core::destroy(&checker->run_sent);
            core::destroy(&checker->run_types);
            core::destroy(&checker->run_pairs);
            core::destroy(&checker->run_built_ins);
            core::destroy(&checker->bodies_in_error);
            core::destroy(&checker->inline_first);
            core::destroy(&checker->inline_next);
            core::destroy(&checker->owned_first);
            core::destroy(&checker->owned_items);
            core::destroy(&checker->owned_seen);
            core::destroy(&checker->laid);
            core::destroy(&checker->instance_completions);
            core::destroy(&checker->limits_owed);
            core::destroy(&checker->limits_passed);
            core::destroy(&checker->instance_completed);
            core::destroy(&checker->held);
            core::destroy(&checker->held_fields);
            core::destroy(&checker->held_last);
            core::destroy(&checker->members);
            core::destroy(&checker->lengths);
            core::destroy(&checker->method_items);
            core::destroy(&checker->last_method);
            core::destroy(&checker->earlier_method);
            core::destroy(&checker->zero_values);
            core::destroy(&checker->default_values);
            core::destroy(&checker->type_layouts);
            core::destroy(&checker->measured);
            core::destroy(&checker->private_names);
            core::destroy(&checker->cycles_met);
            core::destroy(&checker->definitions_path);
            core::destroy(&checker->layouts);
            core::destroy(&checker->shape_marks);
            core::destroy(&checker->type_marks);
            core::destroy(&checker->shape_depths);
            core::destroy(&checker->shape_road_walks);
            core::destroy(&checker->shape_road_added);
            core::destroy(&checker->shape_offsets);
            core::destroy(&checker->pending_keys);
            core::destroy(&checker->key_marks);
            core::destroy(&checker->key_string_hashes);
            core::destroy(&checker->parameter_names);
            core::destroy(&checker->definition_uses);
            core::destroy(&checker->unreachable);
            core::destroy(&checker->renames);
            core::destroy(&checker->repetitions);
            core::destroy(&checker->siblings_read);
            core::destroy(&checker->sibling_names);
        }

        bool check(const program_t *program, const source::registry_t *registry, core::interner_t *interner, diagnostics::list_t *diagnostics, model_t *model, const check_options_t &options)
        {
            const allocator_t *allocator = model->allocator;
            _checker_t checker = {
                .program = program,
                .registry = registry,
                .interner = interner,
                .diagnostics = diagnostics,
                .model = model,
                .options = &options,
                .allocator = allocator,
                .refused = false,
                .ended = false,
                .universe = {.allocator = allocator, .seed = options.map_seed},
                .scopes = {.allocator = allocator},
                .file_scopes = {.allocator = allocator},
                .file_modules = {.allocator = allocator},
                .declared = {.allocator = allocator},
                .type_declared = {.allocator = allocator},
                .signature_declared = {.allocator = allocator},
                .body_declared = {.allocator = allocator},
                .dependencies = {.allocator = allocator},
                .frames = {.allocator = allocator},
                .components = {.allocator = allocator},
                .found = {.allocator = allocator},
                .finding = false,
                .opening_at_root = false,
                .local_context = nullptr,
                .parameters_watched = {0},
                .parameter_named = {0},
                .run_owed = false,
                .run_capable = false,
                .run_faulted = false,
                .run_sent = {.allocator = allocator, .seed = options.map_seed},
                .run_types = {.allocator = allocator, .seed = options.map_seed},
                .run_pairs = {.allocator = allocator, .seed = options.map_seed},
                .run_built_ins = {.allocator = allocator, .seed = options.map_seed},
                .bodies_in_error = {.allocator = allocator, .seed = options.map_seed},
                .inline_first = {.allocator = allocator, .seed = options.map_seed},
                .inline_next = {.allocator = allocator, .seed = options.map_seed},
                .owned_first = {.allocator = allocator, .seed = options.map_seed},
                .owned_items = {.allocator = allocator},
                .owned_seen = {.allocator = allocator, .seed = options.map_seed},
                .run_file = 0,
                .run_range = {},
                .at = {},
                .check_base = 0,
                .checks_open = 0,
                .floats = {.allocator = allocator},
                .computations = {.allocator = allocator},
                .text = {.bytes = {.allocator = allocator}},
                .body = {.function = {0},
                         .depth = 0,
                         .parent = nullptr,
                         .in_constant = false,
                         .names = {.allocator = allocator, .seed = options.map_seed},
                         .declared = {.allocator = allocator},
                         .blocks = {.allocator = allocator},
                         .loops = {.allocator = allocator},
                         .fixed_walks = {.allocator = allocator},
                         .loop_holds = {.allocator = allocator},
                         .loop_steps = {.allocator = allocator},
                         .path_checked = 0,
                         .defers = 0,
                         .undefined = {.allocator = allocator, .seed = options.map_seed},
                         .dead = false,
                         .set_alone = 0,
                         .writing_target = false,
                         .map_insert = false,
                         .indexed = {.allocator = allocator, .seed = options.map_seed},
                         .declarations = {.allocator = allocator, .seed = options.map_seed},
                         .captures = {.allocator = allocator}},
                .current = nullptr,
                .bodies = {.allocator = allocator},
                .body_checks = 0,
                .built_in_values = {.allocator = allocator, .seed = options.map_seed},
                .conversions = {.allocator = allocator, .seed = options.map_seed},
                .arms_taken = {.allocator = allocator, .seed = options.map_seed},
                .misplaced = {.allocator = allocator},
                .arm_bindings = {.allocator = allocator},
                .arms_from = 0,
                .arms_own = 0,
                .binding = {0},
                .bound = {.allocator = allocator},
                .held_needs = 0,
                .instances = {.allocator = allocator},
                .instance_arguments = {.allocator = allocator},
                .instance_by_hash = {.allocator = allocator, .seed = options.map_seed},
                .instance_same_hash = {.allocator = allocator},
                .instance_places = {.allocator = allocator, .seed = options.map_seed},
                .generic_constants = {.allocator = allocator, .seed = options.map_seed},
                .laid = {.allocator = allocator},
                .instance_completions = {.allocator = allocator},
                .limits_owed = {.allocator = allocator},
                .limits_passed = {.allocator = allocator},
                .instance_completed = {.allocator = allocator},
                .instance_draining = 0,
                .deferring_instances = false,
                .instances_laid_out = false,
                .cases_resolved = false,
                .checking_type = false,
                .laying_depth = 0,
                .measuring_depth = 0,
                .instance_bytes = 0,
                .instance_budget = 0,
                .instance_depth = 0,
                .instance_origin = {},
                .substituting_at = {},
                .instance_index = 0,
                .instance_limited = false,
                .instance_table = nullptr,
                .instance_boxes = {.allocator = allocator},
                .reported = nullptr,
                .instance_failed = false,
                .no_results = {0},
                .owner = {0},
                .definition_uses = {.allocator = allocator},
                .unreachable = {.allocator = allocator},
                .renames = {.allocator = allocator},
                .repetitions = {.allocator = allocator},
                .siblings_read = {.allocator = allocator},
                .sibling_names = {.allocator = allocator, .seed = options.map_seed},
                .parameter_names = {.allocator = allocator, .seed = options.map_seed},
                .calls = 0,
                .held = {.allocator = allocator},
                .held_fields = {.allocator = allocator},
                .held_last = {.allocator = allocator, .seed = options.map_seed},
                .lengths = {.allocator = allocator, .seed = options.map_seed},
                .members = {.allocator = allocator, .seed = options.map_seed},
                .method_items = {.allocator = allocator},
                .last_method = {.allocator = allocator, .seed = options.map_seed},
                .earlier_method = {.allocator = allocator, .seed = options.map_seed},
                .zero_values = {.allocator = allocator, .seed = options.map_seed},
                .default_values = {.allocator = allocator, .seed = options.map_seed},
                .type_layouts = {.allocator = allocator, .seed = options.map_seed},
                .measured = {.allocator = allocator, .seed = options.map_seed},
                .private_names = {.allocator = allocator},
                .cycles_met = {.allocator = allocator, .seed = options.map_seed},
                .definitions_path = {.allocator = allocator},
                .gathered_enumeration = {0},
                .layouts = {.allocator = allocator},
                .shape_marks = {.allocator = allocator},
                .shape_walks = 0,
                .shape_depths = {.allocator = allocator},
                .type_marks = {.allocator = allocator},
                .type_walks = 0,
                .shape_road_walks = {.allocator = allocator},
                .shape_road_added = {.allocator = allocator},
                .shape_offsets = {.allocator = allocator},
                .pending_keys = {.allocator = allocator},
                .key_marks = {.allocator = allocator},
                .key_walks = 0,
                .key_string_hashes = {.allocator = allocator, .seed = options.map_seed},
                .keys_at_once = false,
                .methods_collected = false,
                .folded_bytes = 0,
                .folded_pairs = 0,
                .fold_limited = false,
                .folded_compared = 0,
                .keys_compared = 0,
            };
            checker.current = &checker.body;
            if (!_start(&checker))
            {
                _finish(&checker);
                return false;
            }
            _check_phases(&checker);
            _instance_tables_moved(&checker);
            if (!checker.refused && !_mark_host_uses(&checker))
            {
                _refused(&checker);
            }
            // What the checker checked whole but nothing below it builds yet ends a program with no error `unsupported`
            // (plans/006-abstraction 02); a program with an error is `failed` by its own diagnostics.
            if (model->feature == feature_t::none && checker.unbuilt != feature_t::none && !diagnostics::has_errors(diagnostics))
            {
                model->feature = checker.unbuilt;
                model->feature_file = checker.unbuilt_file;
                model->feature_range = checker.unbuilt_range;
            }
            // A run's fault is ours, whatever else the program is, an error or a construct beyond the subset beside it
            // (AQ577, AQ648).
            model->run_faulted = checker.run_faulted;
            if (checker.run_faulted)
            {
                model->status = status_t::faulted;
            }
            else if (model->feature != feature_t::none)
            {
                model->status = status_t::unsupported;
            }
            else if (diagnostics::has_errors(diagnostics))
            {
                model->status = status_t::failed;
            }
            else
            {
                // An instance's report, never shown, is a fault as a held error type is (plans/006-abstraction 03 R3).
                model->status = _error_held(model) || checker.instance_failed ? status_t::faulted : status_t::compiled;
            }
            bool complete = !checker.refused || checker.ended;
            _finish(&checker);
            return complete;
        }
    } // namespace semantic
} // namespace pyco_script
