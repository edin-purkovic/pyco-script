// semantic/declarations.cpp - check() and the module level's pass (semantic.h, plans/003 04 R2): every definition of
// every file of every module collected into its module's scope before anything resolves, so a use is one lookup and
// the module level is order-independent (02). Then each `NAME :: right` is classified as a constant or an alias,
// functions' signatures are resolved, constants are resolved in dependency order (constants.cpp), and the statements
// that stand at the module level are refused (E0213).
//
// Names are checked where they are declared: their case (E0206, E0207) and `__` (E0208), and the shadowing ban (D12,
// E0201) against everything visible there. A name that breaks a rule still declares, so its uses are quiet (V3). The
// rename fixes need every use in the module, bodies' included, so they land with stage 05 (04 C, 2026-10-24).

#include "checker.h"

namespace pyco
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- the seams (checker.h) ----------------------------------------------------------------------------------

        _context_t _context(_checker_t *checker, uint32_t file)
        {
            return {.file = file, .module = core::at(&checker->file_modules, file), .tree = core::at(&checker->program->files, file), .side = &core::at(&checker->model->files, file)};
        }

        source::range_t _range(const _context_t &context, uint32_t node)
        {
            return syntax::range(context.tree, node);
        }

        source::range_t _token_range(const _context_t &context, uint32_t token)
        {
            return syntax::range(core::at(&context.tree->tokens.tokens, token));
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

        symbol_t _lookup(_checker_t *checker, uint32_t module, core::name_t name)
        {
            const symbol_t *found = core::find(&core::at(&checker->scopes, module).names, name);
            if (found)
            {
                return *found;
            }
            found = core::find(&checker->universe, name);
            return found ? *found : symbol_t{0};
        }

        symbol_t _add_symbol(_checker_t *checker, const symbol_row_t &row)
        {
            if (!core::push(&checker->model->symbols, row) || !core::push(&checker->declared, {}))
            {
                _refused(checker);
                return {0};
            }
            return {checker->model->symbols.count - 1};
        }

        symbol_row_t &_row(_checker_t *checker, symbol_t symbol)
        {
            return core::at(&checker->model->symbols, symbol._value);
        }

        void _record(const _context_t &context, uint32_t node, type_t type, value_t value)
        {
            core::at(&context.side->types, node) = type;
            // A value already there stays when the node, checked again, has none: an adaptation records its own.
            if (value._value != 0)
            {
                core::at(&context.side->values, node) = value;
            }
        }

        void _record_symbol(const _context_t &context, uint32_t node, symbol_t symbol)
        {
            core::at(&context.side->symbols, node) = symbol;
        }

        void _record_resolution(const _context_t &context, uint32_t node, resolution_t resolution)
        {
            core::at(&context.side->resolutions, node) = resolution;
        }

        void _unsupported(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range)
        {
            model_t *model = checker->model;
            if (model->feature == feature_t::none)
            {
                model->feature = feature;
                model->feature_file = file;
                model->feature_range = range;
            }
        }

        void _undefined(_checker_t *checker, const _context_t &context, uint32_t name_node)
        {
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
        }

        void _refused(_checker_t *checker)
        {
            checker->refused = true;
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

        // A name's case and `__`, one diagnostic a name: E0208 first, since renaming fixes the case as well.
        static void _check_name(_checker_t *checker, const _context_t &context, uint32_t name_node, bool constant)
        {
            source::range_t range = _range(context, name_node);
            core::string_view_t name = _text(checker, range);
            uint32_t doubled = 0;
            if (core::find(name, core::text("__"), &doubled))
            {
                diagnostics::report(checker->diagnostics, code_t::e0208, range, name);
                return;
            }
            if (constant && !_is_upper_snake_case(name))
            {
                diagnostics::report(checker->diagnostics, code_t::e0206, range, name);
            }
            else if (!constant && !_is_snake_case(name))
            {
                diagnostics::report(checker->diagnostics, code_t::e0207, range, name);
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
                diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text("declared here first"));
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

        // The first child of a definition that is not an annotation: its name.
        static uint32_t _past_annotations(_checker_t *checker, const _context_t &context, uint32_t node)
        {
            uint32_t index = 0;
            uint32_t count = syntax::child_count(context.tree, node);
            while (index < count && _kind(context, syntax::child(context.tree, node, index)) == syntax::node_kind_t::annotation)
            {
                if (index == 0)
                {
                    _unsupported(checker, feature_t::annotations, context.file, _range(context, syntax::child(context.tree, node, index)));
                }
                index++;
            }
            return index;
        }

        static void _collect_definition(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            uint32_t name_index = _past_annotations(checker, context, item);
            uint32_t name_node = syntax::child(context.tree, item, name_index);
            symbol_row_t row = {.name = _name(context, name_node), .module = context.module, .file = context.file, .node = item, .name_node = name_node};
            row.flags = (_node(context, item).flags & syntax::NODE_EXPORTED) ? SYMBOL_EXPORTED : 0;
            bool named_now = true; // a `NAME :: right` is named once it is classified, below
            bool constant_case = false;
            switch (_kind(context, item))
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
                row = {.kind = symbol_kind_t::unsupported_definition, .name = row.name, .module = row.module, .file = row.file, .node = item, .name_node = name_node, .type = TYPE_ERROR, .feature = feature_t::structs, .flags = row.flags | SYMBOL_TYPE};
                break;
            case syntax::node_kind_t::enum_definition:
                row = {.kind = symbol_kind_t::unsupported_definition, .name = row.name, .module = row.module, .file = row.file, .node = item, .name_node = name_node, .type = TYPE_ERROR, .feature = feature_t::enums, .flags = row.flags | SYMBOL_TYPE};
                break;
            case syntax::node_kind_t::interface_definition:
                row = {.kind = symbol_kind_t::unsupported_definition, .name = row.name, .module = row.module, .file = row.file, .node = item, .name_node = name_node, .type = TYPE_ERROR, .feature = feature_t::interfaces, .flags = row.flags | SYMBOL_TYPE};
                break;
            case syntax::node_kind_t::distinct_definition:
                row = {.kind = symbol_kind_t::unsupported_definition, .name = row.name, .module = row.module, .file = row.file, .node = item, .name_node = name_node, .type = TYPE_ERROR, .feature = feature_t::type_definitions, .flags = row.flags | SYMBOL_TYPE};
                break;
            default:
                PYCO_ASSERT(false, "a definition");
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
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::module_declaration, .name = name, .module = context.module, .file = context.file, .node = item, .name_node = name_node, .type = TYPE_ERROR, .flags = SYMBOL_ERRONEOUS});
                if (symbol._value != 0)
                {
                    _record_symbol(context, name_node, symbol);
                    _bind(checker, context, symbol);
                }
            }
        }

        static bool _is_statement(syntax::node_kind_t kind)
        {
            switch (kind)
            {
            case syntax::node_kind_t::declaration:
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
            case syntax::node_kind_t::defer_statement:
            case syntax::node_kind_t::emit:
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
                    // A method is reached through its type, never by its name alone (02), so it declares nothing here.
                    _unsupported(checker, feature_t::methods, context.file, _range(context, item));
                    break;
                case syntax::node_kind_t::import:
                    // 003-04-2's: the resolver, the file scope and the import graph.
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

        // ---- classification -----------------------------------------------------------------------------------------

        // Whether `right` denotes a type, which makes `name :: right` an alias (02 R8): a type's form, or a name of one,
        // or a generic type's instance. A name of another `NAME :: right` is followed, as `next`.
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
            case syntax::node_kind_t::name:
            {
                symbol_t symbol = _lookup(checker, context.module, _name(context, right));
                if (symbol._value == 0)
                {
                    return _definition_class_t::constant;
                }
                const symbol_row_t &row = _row(checker, symbol);
                if (row.flags & SYMBOL_TYPE)
                {
                    return _definition_class_t::alias;
                }
                if (row.kind == symbol_kind_t::constant && _kind(_context(checker, row.file), row.node) == syntax::node_kind_t::definition)
                {
                    *next = symbol;
                    return _definition_class_t::unknown;
                }
                return _definition_class_t::constant;
            }
            case syntax::node_kind_t::postfix:
            {
                uint32_t operand = syntax::child(context.tree, right, 0);
                if (_kind(context, operand) != syntax::node_kind_t::name || syntax::child_count(context.tree, right) < 2)
                {
                    return _definition_class_t::constant;
                }
                symbol_t symbol = _lookup(checker, context.module, _name(context, operand));
                bool bracket = _kind(context, syntax::child(context.tree, right, 1)) == syntax::node_kind_t::bracket;
                return symbol._value != 0 && (_row(checker, symbol).flags & SYMBOL_TYPE) && bracket ? _definition_class_t::alias : _definition_class_t::constant;
            }
            default:
                return _definition_class_t::constant;
            }
        }

        static uint32_t _right_of(_checker_t *checker, const symbol_row_t &row)
        {
            _context_t context = _context(checker, row.file);
            return syntax::child(context.tree, row.node, syntax::child_count(context.tree, row.node) - 1);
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
                    bool type_name = _is_snake_case(_text(checker, _range(_context(checker, row.file), row.name_node)));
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
                found = _class_of_right(checker, _context(checker, row.file), _right_of(checker, row), &next);
                current = next;
            }
            for (uint32_t index = 0; index < path->count; index++)
            {
                symbol_t member = core::at(path, index);
                core::at(&checker->declared, member._value).definition_class = found;
                symbol_row_t &row = _row(checker, member);
                _context_t context = _context(checker, row.file);
                _check_name(checker, context, row.name_node, found == _definition_class_t::constant);
                if (found == _definition_class_t::alias)
                {
                    row.kind = symbol_kind_t::unsupported_definition;
                    row.feature = feature_t::type_definitions;
                    row.type = TYPE_ERROR;
                    row.flags |= SYMBOL_TYPE;
                    _unsupported(checker, feature_t::type_definitions, row.file, _range(context, row.node));
                }
            }
        }

        // ---- signatures ---------------------------------------------------------------------------------------------

        // A parameter's name against what is visible where it is declared: the module, the universe and the function's
        // earlier parameters (05: "a parameter and a module-level definition never share a name").
        static void _check_parameter_name(_checker_t *checker, const _context_t &context, uint32_t name_node, core::view_t<const symbol_t> earlier)
        {
            core::name_t name = _name(context, name_node);
            source::range_t range = _range(context, name_node);
            _check_name(checker, context, name_node, false);
            for (uint32_t index = 0; index < earlier.count; index++)
            {
                const symbol_row_t &other = _row(checker, earlier.data[index]);
                if (core::equal(other.name, name))
                {
                    diagnostics::report(checker->diagnostics, code_t::e0201, range, _text(checker, range));
                    diagnostics::label(checker->diagnostics, _range(context, other.name_node), core::text("declared here first"));
                    return;
                }
            }
            symbol_t visible = _lookup(checker, context.module, name);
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
                diagnostics::label(checker->diagnostics, _range(_context(checker, other.file), other.name_node), core::text("declared here first"));
            }
        }

        static void _signature(_checker_t *checker, symbol_t function, core::array_t<symbol_t> *parameters, core::array_t<type_t> *types, core::array_t<parameter_mode_t> *modes)
        {
            symbol_row_t &row = _row(checker, function);
            _context_t context = _context(checker, row.file);
            uint32_t definition = row.node;
            uint32_t index = _past_annotations(checker, context, definition) + 1;
            if (_node(context, definition).flags & syntax::NODE_ASYNC)
            {
                _unsupported(checker, feature_t::coroutines, context.file, _range(context, definition));
                _row(checker, function).type = TYPE_ERROR;
                return;
            }
            uint32_t part = syntax::child(context.tree, definition, index);
            if (_kind(context, part) == syntax::node_kind_t::type_parameters)
            {
                _unsupported(checker, feature_t::generics, context.file, _range(context, part));
                _row(checker, function).type = TYPE_ERROR;
                return;
            }
            uint32_t list = part;
            core::clear(parameters);
            core::clear(types);
            core::clear(modes);
            uint32_t count = syntax::child_count(context.tree, list);
            for (uint32_t parameter_index = 0; parameter_index < count; parameter_index++)
            {
                uint32_t parameter = syntax::child(context.tree, list, parameter_index);
                uint32_t name_index = _past_annotations(checker, context, parameter);
                uint32_t name_node = syntax::child(context.tree, parameter, name_index);
                uint32_t parts = syntax::child_count(context.tree, parameter);
                // A parameter without a type is E0513, the parser's: its type is unknown, so nothing depends on it.
                type_t type = name_index + 1 < parts ? _resolve_type(checker, context, syntax::child(context.tree, parameter, name_index + 1)) : TYPE_ERROR;
                uint8_t flags = _node(context, parameter).flags;
                parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : ((flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value);
                _check_parameter_name(checker, context, name_node, {.data = parameters->data, .count = parameters->count});
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::parameter, .name = _name(context, name_node), .module = context.module, .file = context.file, .node = parameter, .name_node = name_node, .type = type});
                if (symbol._value == 0 || !core::push(parameters, symbol) || !core::push(types, type) || !core::push(modes, mode))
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

        static bool _start(_checker_t *checker)
        {
            model_t *model = checker->model;
            const program_t *program = checker->program;
            model->types.allocator = model->allocator;
            model->symbols.allocator = model->allocator;
            model->constants.allocator = model->allocator;
            model->files.allocator = model->allocator;
            if (!add_built_in_types(&model->types) || !core::push(&model->symbols, {}) || !core::push(&checker->declared, {}) || !core::push(&model->constants, {}) ||
                !core::push(&checker->floats, {}) || !core::resize(&model->files, program->files.count) || !core::resize(&checker->file_modules, program->files.count) ||
                !core::resize(&checker->scopes, program->modules.count))
            {
                return false;
            }
            for (uint32_t file = 0; file < program->files.count; file++)
            {
                file_model_t &side = core::at(&model->files, file);
                uint32_t nodes = core::at(&program->files, file)->nodes.count;
                side = {.symbols = {.allocator = model->allocator}, .types = {.allocator = model->allocator}, .values = {.allocator = model->allocator}, .resolutions = {.allocator = model->allocator}};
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
                }
                _module_scope_t &scope = core::at(&checker->scopes, module);
                scope.names.allocator = checker->allocator;
                scope.undefined.allocator = checker->allocator;
            }
            if (!_build_universe(checker))
            {
                return false;
            }
            model->first_declared = model->symbols.count;
            return true;
        }

        static void _finish(_checker_t *checker)
        {
            for (uint32_t module = 0; module < checker->scopes.count; module++)
            {
                core::destroy(&core::at(&checker->scopes, module).names);
                core::destroy(&core::at(&checker->scopes, module).undefined);
            }
            core::destroy(&checker->scopes);
            core::destroy(&checker->universe);
            core::destroy(&checker->file_modules);
            core::destroy(&checker->declared);
            core::destroy(&checker->dependencies);
            core::destroy(&checker->frames);
            core::destroy(&checker->components);
            core::destroy(&checker->floats);
            core::destroy(&checker->computations);
            core::destroy(&checker->text);
        }

        bool check(const program_t *program, const source::registry_t *registry, core::interner_t *interner, diagnostics::list_t *diagnostics, model_t *model, const check_options_t &options)
        {
            PYCO_UNUSED(options); // 003-04-2 gives it the required entry point
            const allocator_t *allocator = model->allocator;
            _checker_t checker = {
                .program = program,
                .registry = registry,
                .interner = interner,
                .diagnostics = diagnostics,
                .model = model,
                .allocator = allocator,
                .universe = {.allocator = allocator},
                .scopes = {.allocator = allocator},
                .file_modules = {.allocator = allocator},
                .declared = {.allocator = allocator},
                .dependencies = {.allocator = allocator},
                .frames = {.allocator = allocator},
                .components = {.allocator = allocator},
                .floats = {.allocator = allocator},
                .computations = {.allocator = allocator},
                .text = {.bytes = {.allocator = allocator}},
            };
            if (!_start(&checker))
            {
                _finish(&checker);
                return false;
            }
            // Collection: every module's definitions, in path and source order, before anything resolves.
            for (uint32_t file = 0; file < program->files.count; file++)
            {
                _collect(&checker, _context(&checker, file));
            }
            core::array_t<symbol_t> symbols = {.allocator = allocator};
            core::array_t<type_t> types = {.allocator = allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = allocator};
            // Each `NAME :: right` classified, so constants and aliases are named by their own rules.
            uint32_t collected = model->symbols.count;
            for (uint32_t index = model->first_declared; index < collected; index++)
            {
                const symbol_row_t &row = core::at(&model->symbols, index);
                if (row.kind == symbol_kind_t::constant && _kind(_context(&checker, row.file), row.node) == syntax::node_kind_t::definition)
                {
                    _classify(&checker, {index}, &symbols);
                }
            }
            // Signatures, then constants in dependency order, then the module level's statements.
            for (uint32_t index = model->first_declared; index < collected; index++)
            {
                if (core::at(&model->symbols, index).kind == symbol_kind_t::function)
                {
                    _signature(&checker, {index}, &symbols, &types, &modes);
                }
            }
            for (uint32_t index = model->first_declared; index < collected; index++)
            {
                if (core::at(&model->symbols, index).kind == symbol_kind_t::constant)
                {
                    _resolve_constant(&checker, {index});
                }
            }
            for (uint32_t file = 0; file < program->files.count; file++)
            {
                _context_t context = _context(&checker, file);
                uint32_t count = syntax::child_count(context.tree, 0);
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t item = syntax::child(context.tree, 0, index);
                    if (_is_statement(_kind(context, item)))
                    {
                        _module_statement(&checker, context, item);
                    }
                }
            }
            // An unused untyped float's default type stands in for a use only once every use is known: when no body is
            // left unchecked, which stage 05's walk of bodies makes always so, and when nothing was skipped as
            // `unsupported`. Until then a diagnostic missed is allowed, as a tag left unmet is (R5); a false one is not.
            bool bodies_checked = true;
            for (uint32_t index = model->first_declared; index < collected && bodies_checked; index++)
            {
                bodies_checked = core::at(&model->symbols, index).kind != symbol_kind_t::function;
            }
            if (bodies_checked && model->feature == feature_t::none)
            {
                _finish_untyped_floats(&checker);
            }
            core::destroy(&symbols);
            core::destroy(&types);
            core::destroy(&modes);
            if (model->feature != feature_t::none)
            {
                model->status = status_t::unsupported;
            }
            else
            {
                model->status = diagnostics::has_errors(diagnostics) ? status_t::failed : status_t::compiled;
            }
            bool complete = !checker.refused;
            _finish(&checker);
            return complete;
        }
    } // namespace semantic
} // namespace pyco
