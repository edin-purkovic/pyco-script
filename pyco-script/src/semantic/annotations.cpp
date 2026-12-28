// semantic/annotations.cpp - annotations (docs/language/19, plans/007-boundary 05-2): every use held to what its host
// registered, once everything it may name is checked and before what is unused is reported, since an argument is a use.
// No declaration depends on its own annotations, so none of them stands in the constants' walk but by its arguments,
// each a constant with no name (`annotation_argument`), made here.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // What an annotation may stand on, by its bit in a registration's `targets`, in 19's order and words.
        static const char *const TARGETS[] = {"a function", "a method", "a constant", "a struct", "an enum", "an enum's case", "an interface", "an interface's member", "a type definition", "a field", "a parameter"};

        // A declaration whose annotations are held: its node, what it is, the definition that owns what they name, and
        // the definition's node whose type parameters they stand among, a parameter's its function's parameters too.
        struct _annotated_t
        {
            uint32_t node;
            uint32_t target; // a host::TARGET_*
            symbol_t owner;
            uint32_t generic;    // 0 for none
            uint32_t parameters; // the list a parameter stands in, 0 for any other declaration
        };

        // ---- the nearest name (T12) ---------------------------------------------------------------------------------

        // The edits that make one name another: a letter written over, left out or put in, or two side by side
        // exchanged. `rows` holds the last three of the table's.
        static uint32_t _distance(core::string_view_t first, core::string_view_t second, uint32_t *rows)
        {
            const uint32_t width = second.length + 1;
            uint32_t *row = rows;
            uint32_t *previous = rows + width;
            uint32_t *before = previous + width;
            for (uint32_t at = 0; at < width; at++)
            {
                previous[at] = at;
            }
            for (uint32_t index = 1; index <= first.length; index++)
            {
                row[0] = index;
                for (uint32_t at = 1; at < width; at++)
                {
                    const bool same = first.data[index - 1] == second.data[at - 1];
                    uint32_t best = previous[at - 1] + (same ? 0 : 1);
                    best = previous[at] + 1 < best ? previous[at] + 1 : best;
                    best = row[at - 1] + 1 < best ? row[at - 1] + 1 : best;
                    const bool turned = index > 1 && at > 1 && first.data[index - 1] == second.data[at - 2] && first.data[index - 2] == second.data[at - 1];
                    row[at] = turned && before[at - 2] + 1 < best ? before[at - 2] + 1 : best;
                }
                uint32_t *last = before;
                before = previous;
                previous = row;
                row = last;
            }
            return previous[second.length];
        }

        bool _nearer(_checker_t *checker, core::string_view_t name, core::string_view_t known, uint32_t place, _nearest_t *nearest)
        {
            if (!core::resize(&nearest->rows, 3 * (known.length + 1)))
            {
                _refused(checker);
                return false;
            }
            const uint32_t distance = _distance(name, known, nearest->rows.data);
            if (3 * uint64_t{distance} > known.length || distance > nearest->least)
            {
                return true; // more than a third of it is another's
            }
            nearest->tied = distance == nearest->least;
            nearest->least = distance;
            nearest->place = place;
            return true;
        }

        // ---- a use
        // ---------------------------------------------------------------------------------------------------

        static const host::annotation_t &_registered(const _checker_t *checker, uint32_t annotation)
        {
            return checker->program->source.host->annotations.data[annotation];
        }

        // `@name`, which every error of the whole use stands at, and `name` of `name = value`.
        static source::range_t _name_range(const _context_t &context, uint32_t annotation)
        {
            return _span(_token_range(context, _node(context, annotation).first_token), _range(context, syntax::child(context.tree, annotation, 0)));
        }

        static core::string_view_t _argument_name(_checker_t *checker, const _context_t &context, uint32_t argument)
        {
            return _text(checker, _token_range(context, _node(context, argument).first_token));
        }

        // Whether an argument names a parameter of the function its annotation stands in, or a type parameter of its
        // definition's (T9): E0209 at the first, since the annotation is the definition's and no call's or instance's.
        static bool _names_parameter(_checker_t *checker, const _context_t &context, const _annotated_t &declaration, uint32_t node)
        {
            if (_kind(context, node) == syntax::node_kind_t::name)
            {
                const core::name_t name = _name(context, node);
                if (_lookup(checker, context, name)._value != 0)
                {
                    return false;
                }
                const uint32_t lists[] = {declaration.generic, declaration.parameters};
                for (uint32_t list : lists)
                {
                    for (uint32_t index = 0; list != 0 && index < syntax::child_count(context.tree, list); index++)
                    {
                        const uint32_t parameter = syntax::child(context.tree, list, index);
                        const uint32_t name_index = _past_annotations(context, parameter);
                        const uint32_t named = name_index < syntax::child_count(context.tree, parameter) ? syntax::child(context.tree, parameter, name_index) : 0;
                        if (named != 0 && _kind(context, named) == syntax::node_kind_t::name && _name(context, named)._value == name._value)
                        {
                            diagnostics::report(checker->diagnostics, code_t::e0209, _range(context, node));
                            diagnostics::note(checker->diagnostics, core::text("an annotation is its definition's, whatever a call gives it: its arguments are constants"));
                            return true;
                        }
                    }
                }
                return false;
            }
            bool named = false;
            for (uint32_t index = 0; index < syntax::child_count(context.tree, node) && !named; index++)
            {
                named = _names_parameter(checker, context, declaration, syntax::child(context.tree, node, index));
            }
            return named;
        }

        // An argument's value, a constant of `type`, or of any where none is asked of it; 0 where it is in error, which
        // was said.
        static value_t _argument_value(_checker_t *checker, const _context_t &context, const _annotated_t &declaration, uint32_t node, type_t type)
        {
            if (_names_parameter(checker, context, declaration, node))
            {
                return {0};
            }
            const symbol_t argument = _add_symbol(checker, {.kind = symbol_kind_t::annotation_argument, .name = {0}, .module = context.module, ._place = {.file = context.file, .node = node, .name_node = node}, .type = type,
                                                            .target = declaration.owner});
            if (argument._value == 0)
            {
                _refused(checker);
                return {0};
            }
            _resolve_constant(checker, argument);
            const symbol_row_t &row = _row(checker, argument);
            return checker->refused || (row.flags & SYMBOL_ERRONEOUS) ? value_t{0} : row.value;
        }

        // The name no host registered (E1901), with the nearest registered one where one is near enough.
        static void _unregistered(_checker_t *checker, const _context_t &context, uint32_t annotation)
        {
            const host::declarations_t *host = checker->program->source.host;
            const uint32_t name_node = syntax::child(context.tree, annotation, 0);
            const core::string_view_t name = _text(checker, _range(context, name_node));
            _nearest_t nearest = {.rows = {.allocator = checker->allocator}};
            bool kept = true;
            for (uint32_t index = 0; host != nullptr && index < host->annotations.count && kept; index++)
            {
                kept = _nearer(checker, name, host->annotations.data[index].name, index, &nearest);
            }
            core::destroy(&nearest.rows);
            diagnostics::report(checker->diagnostics, code_t::e1901, _name_range(context, annotation), name);
            if (kept && nearest.place != UINT32_MAX && !nearest.tied)
            {
                const core::string_view_t near = host->annotations.data[nearest.place].name;
                core::string_builder_t *said = _scratch(checker);
                if (!core::append(said, core::text("the nearest is `@")) || !core::append(said, near) || !core::append(said, core::text("`")))
                {
                    _refused(checker);
                }
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::view(said));
                diagnostics::edit(checker->diagnostics, _range(context, name_node), near);
            }
        }

        // E1902 at a use of `annotation` on what it was not registered for, the note listing what it was.
        static void _misplaced(_checker_t *checker, const _context_t &context, uint32_t node, const host::annotation_t &annotation)
        {
            diagnostics::report(checker->diagnostics, code_t::e1902, _name_range(context, node));
            core::string_builder_t *note = _scratch(checker);
            bool kept = core::append(note, core::text("`@")) && core::append(note, annotation.name) && core::append(note, core::text("` goes on "));
            uint32_t left = annotation.targets;
            for (uint32_t bit = 0; left != 0 && kept; bit++)
            {
                if ((left & 1u << bit) == 0)
                {
                    continue;
                }
                const bool first = left == annotation.targets;
                left &= ~(1u << bit);
                kept = core::append(note, core::text(first ? "" : left == 0 ? " or " : ", ")) && core::append(note, core::text(TARGETS[bit]));
            }
            if (!kept)
            {
                _refused(checker);
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        // The arguments of a registered annotation's use matched to its parameters, each checked and, all right, its
        // value: its struct's, what is left out the host's own.
        static value_t _arguments_value(_checker_t *checker, const _context_t &context, const _annotated_t &declaration, uint32_t node, uint32_t annotation)
        {
            const host::declarations_t *host = checker->program->source.host;
            const host::annotation_t &registered = _registered(checker, annotation);
            const host::type_t &structure = host->types.data[registered.type];
            const host::annotation_parameter_t *parameters = host->annotation_parameters.data + registered.first_parameter;
            const type_t type = core::at(&checker->model->annotation_types, annotation);
            core::array_t<value_t> values = {.allocator = checker->allocator}; // by the struct's fields
            core::array_t<bool> given = {.allocator = checker->allocator};     // by the parameters
            bool right = core::resize(&values, structure.count) && core::resize(&given, registered.parameter_count);
            if (!right)
            {
                _refused(checker);
            }
            bool named_right = true;
            for (uint32_t index = 1; index < syntax::child_count(context.tree, node) && !checker->refused; index++)
            {
                const uint32_t argument = syntax::child(context.tree, node, index);
                const bool named = _kind(context, argument) == syntax::node_kind_t::named_argument;
                const uint32_t value = named ? syntax::child(context.tree, argument, 0) : argument;
                uint32_t parameter = named ? 0 : index - 1;
                while (named && parameter < registered.parameter_count && !core::equal(host->fields.data[structure.first + parameters[parameter].field].name, _argument_name(checker, context, argument)))
                {
                    parameter++;
                }
                const bool known = parameter < registered.parameter_count;
                const bool twice = known && core::at(&given, parameter);
                // One given twice is of its parameter's type all the same (AQ742); of an unknown name's nothing is
                // known.
                const uint32_t field = known ? parameters[parameter].field : 0;
                const type_t wanted = known ? _row(checker, {_structure_of(checker, type)._value + 1 + field}).type : TYPE_NONE;
                if (!known || twice)
                {
                    const source::range_t at = named ? _token_range(context, _node(context, argument).first_token) : _range(context, argument);
                    if (named)
                    {
                        diagnostics::report(checker->diagnostics, twice ? code_t::e1907 : code_t::e1906, at, _argument_name(checker, context, argument));
                    }
                    else if (parameter == registered.parameter_count) // the first past the last, and not those after it
                    {
                        diagnostics::report(checker->diagnostics, code_t::e1908, at);
                    }
                    PYCO_SCRIPT_UNUSED(_argument_value(checker, context, declaration, value, wanted));
                    named_right = named_right && !(named && !known);
                    right = false;
                    continue;
                }
                const value_t made = _argument_value(checker, context, declaration, value, wanted);
                core::at(&given, parameter) = true;
                core::at(&values, field) = made;
                right = right && made._value != 0;
            }
            for (uint32_t parameter = 0; parameter < registered.parameter_count && !checker->refused; parameter++)
            {
                const uint32_t left_out = parameters[parameter].left_out;
                if (core::at(&given, parameter))
                {
                    continue;
                }
                if (left_out != host::NO_DEFAULT)
                {
                    core::at(&values, parameters[parameter].field) = core::at(&checker->annotation_defaults, left_out);
                    continue;
                }
                if (named_right) // a name that is no parameter's may be this one's, misspelled
                {
                    diagnostics::report(checker->diagnostics, code_t::e1905, _range(context, node), host->fields.data[structure.first + parameters[parameter].field].name);
                }
                right = false;
            }
            value_t made = {0};
            if (right && !checker->refused)
            {
                made = _structure_value(checker, type, {.data = values.data, .count = values.count});
                if (made._value == 0)
                {
                    _refused(checker);
                }
            }
            core::destroy(&values);
            core::destroy(&given);
            return made;
        }

        // Each annotation of one declaration, in the order they are written.
        static void _check_uses_of(_checker_t *checker, const _context_t &context, const _annotated_t &declaration)
        {
            const host::declarations_t *host = checker->program->source.host;
            const uint32_t count = _past_annotations(context, declaration.node);
            const symbol_t owner = checker->owner;
            checker->owner = declaration.owner;
            for (uint32_t index = 0; index < count && !checker->refused; index++)
            {
                const uint32_t node = syntax::child(context.tree, declaration.node, index);
                const core::string_view_t name = _text(checker, _range(context, syntax::child(context.tree, node, 0)));
                const uint32_t annotation = host == nullptr ? UINT32_MAX : host::find_annotation(host, name);
                if (annotation == UINT32_MAX)
                {
                    _unregistered(checker, context, node);
                    for (uint32_t argument = 1; argument < syntax::child_count(context.tree, node) && !checker->refused; argument++)
                    {
                        const uint32_t given = syntax::child(context.tree, node, argument);
                        const bool named = _kind(context, given) == syntax::node_kind_t::named_argument;
                        PYCO_SCRIPT_UNUSED(_argument_value(checker, context, declaration, named ? syntax::child(context.tree, given, 0) : given, TYPE_NONE));
                    }
                    continue;
                }
                const host::annotation_t &registered = _registered(checker, annotation);
                bool stands = (registered.targets & declaration.target) != 0;
                if (!stands)
                {
                    _misplaced(checker, context, node, registered);
                }
                bool again = false;
                for (uint32_t earlier = 0; earlier < index && !again; earlier++)
                {
                    again = core::equal(_text(checker, _range(context, syntax::child(context.tree, syntax::child(context.tree, declaration.node, earlier), 0))), name);
                }
                if (stands && again && !registered.repeatable)
                {
                    diagnostics::report(checker->diagnostics, code_t::e1909, _name_range(context, node));
                    stands = false;
                }
                const value_t value = _arguments_value(checker, context, declaration, node, annotation);
                if (stands && value._value != 0 && registered.parameter_count > 0 && !checker->options->unlisted)
                {
                    // Its values are the program's, which is then held to their struct as to any type of its host's
                    // that it uses.
                    _row(checker, {structure_symbol(&checker->model->types, core::at(&checker->model->annotation_types, annotation))}).flags |= SYMBOL_HOST_USED;
                }
                if (stands && value._value != 0 && !core::push(&checker->model->annotations, annotation_use_t{.annotation = annotation, .file = context.file, .node = node, .declaration = declaration.node, .value = value}))
                {
                    _refused(checker);
                }
            }
            checker->owner = owner;
        }

        // ---- the declarations
        // ----------------------------------------------------------------------------------------

        // The parameters of a list, each a declaration of its own.
        static void _check_parameters_of(_checker_t *checker, const _context_t &context, uint32_t list, symbol_t owner, uint32_t generic)
        {
            for (uint32_t index = 0; index < syntax::child_count(context.tree, list) && !checker->refused; index++)
            {
                _check_uses_of(checker, context, {.node = syntax::child(context.tree, list, index), .target = host::TARGET_PARAMETER, .owner = owner, .generic = generic, .parameters = list});
            }
        }

        // One of the module's definitions, and what it declares inside it.
        static void _check_definition(_checker_t *checker, const _context_t &context, uint32_t item)
        {
            const uint32_t past = _past_annotations(context, item);
            const uint32_t count = syntax::child_count(context.tree, item);
            const syntax::node_kind_t kind = _kind(context, item);
            uint32_t target = 0;
            uint32_t part = past + 1; // after its name
            switch (kind)
            {
            case syntax::node_kind_t::function_definition:
                target = host::TARGET_FUNCTION;
                break;
            case syntax::node_kind_t::method_definition:
                target = host::TARGET_METHOD;
                part = past + 1 < count && _kind(context, syntax::child(context.tree, item, past + 1)) == syntax::node_kind_t::type_parameters ? past + 1 : past + 2; // the type's, or its own name's end
                break;
            case syntax::node_kind_t::struct_definition:
                target = host::TARGET_STRUCT;
                break;
            case syntax::node_kind_t::enum_definition:
                target = host::TARGET_ENUM;
                break;
            case syntax::node_kind_t::interface_definition:
                target = host::TARGET_INTERFACE;
                break;
            case syntax::node_kind_t::distinct_definition:
                target = host::TARGET_TYPE;
                break;
            case syntax::node_kind_t::definition:
            case syntax::node_kind_t::typed_definition:
            {
                const symbol_t defined = symbol_of(checker->model, context.file, syntax::child(context.tree, item, past));
                target = defined._value != 0 && _row(checker, defined).kind != symbol_kind_t::constant ? host::TARGET_TYPE : host::TARGET_CONSTANT;
                break;
            }
            default:
                return; // an import, a statement or an error node: nothing an annotation stands on
            }
            const symbol_t owner = symbol_of(checker->model, context.file, syntax::child(context.tree, item, kind == syntax::node_kind_t::method_definition && _kind(context, syntax::child(context.tree, item, past + 1)) != syntax::node_kind_t::type_parameters ? past + 1 : kind == syntax::node_kind_t::method_definition ? past + 2 : past));
            const uint32_t generic = part < count && _kind(context, syntax::child(context.tree, item, part)) == syntax::node_kind_t::type_parameters ? syntax::child(context.tree, item, part) : 0;
            _check_uses_of(checker, context, {.node = item, .target = target, .owner = owner, .generic = generic, .parameters = 0});
            for (uint32_t index = past; index < count && !checker->refused; index++)
            {
                const uint32_t child = syntax::child(context.tree, item, index);
                switch (_kind(context, child))
                {
                case syntax::node_kind_t::parameters:
                    _check_parameters_of(checker, context, child, owner, generic);
                    break;
                case syntax::node_kind_t::struct_field:
                    _check_uses_of(checker, context, {.node = child, .target = host::TARGET_FIELD, .owner = owner, .generic = generic, .parameters = 0});
                    break;
                case syntax::node_kind_t::enum_case:
                    _check_uses_of(checker, context, {.node = child, .target = host::TARGET_CASE, .owner = owner, .generic = generic, .parameters = 0});
                    for (uint32_t held = 0; held < syntax::child_count(context.tree, child) && !checker->refused; held++)
                    {
                        const uint32_t field = syntax::child(context.tree, child, held);
                        if (_kind(context, field) == syntax::node_kind_t::payload_field)
                        {
                            _check_uses_of(checker, context, {.node = field, .target = host::TARGET_FIELD, .owner = owner, .generic = generic, .parameters = 0});
                        }
                    }
                    break;
                case syntax::node_kind_t::interface_member:
                    _check_uses_of(checker, context, {.node = child, .target = host::TARGET_MEMBER, .owner = owner, .generic = 0, .parameters = 0});
                    for (uint32_t held = 0; held < syntax::child_count(context.tree, child) && !checker->refused; held++)
                    {
                        if (_kind(context, syntax::child(context.tree, child, held)) == syntax::node_kind_t::parameters)
                        {
                            _check_parameters_of(checker, context, syntax::child(context.tree, child, held), owner, 0);
                        }
                    }
                    break;
                default:
                    break; // its name, its types, its value or its body, which holds no declaration of the module's
                }
            }
        }

        void _check_annotations(_checker_t *checker)
        {
            for (uint32_t file = 0; file < checker->program->files.count && !checker->refused; file++)
            {
                _context_t context = _context(checker, file);
                context.requires_constant = true;
                const uint32_t count = syntax::child_count(context.tree, 0);
                for (uint32_t index = 0; index < count && !checker->refused; index++)
                {
                    _check_definition(checker, context, syntax::child(context.tree, 0, index));
                }
            }
        }

        // Whether a function carries an annotation the host marks its entry points by.
        bool _carries(_checker_t *checker, const _context_t &context, uint32_t definition, core::string_view_t name)
        {
            const uint32_t count = _past_annotations(context, definition);
            bool carried = false;
            for (uint32_t index = 0; index < count && !carried; index++)
            {
                carried = core::equal(_text(checker, _range(context, syntax::child(context.tree, syntax::child(context.tree, definition, index), 0))), name);
            }
            return carried;
        }
    } // namespace semantic
} // namespace pyco_script
