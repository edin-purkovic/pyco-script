// semantic/listing.cpp - what a program declares, listed for its host to read (20 "Reflection", 19, plans/007-boundary
// 05-3): every definition of every module of its own, with its members, its documentation and its annotations, in the
// order they are written, and after a module's last the instances of its generics that a listed type holds. A type is
// the checker's here, an annotation the host's and its value the model's: the IR's builder and codegen put their own in
// their place (bytecode::listing_t).

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        namespace
        {
            // A definition to list: a script's symbol, or an instance's of a generic one.
            struct _definition_t
            {
                uint32_t file;
                uint32_t node;
                symbol_t symbol;
            };

            struct _lister_t
            {
                const model_t *model;
                const program_t *program;
                const source::registry_t *registry;
                const allocator_t *allocator;
                bytecode::listing_t *listing;
                core::string_builder_t text;                       // the listing's
                core::array_t<_definition_t> definitions;          // a script's, in their order
                core::array_t<symbol_t> instances;                 // in the order the types met hold them
                core::hash_map_t<uint32_t, bool> met;              // the types walked for instances
                core::array_t<type_t> waiting;                     // and those to walk
                core::hash_map_t<uint64_t, uint32_t> uses;         // a declaration's first annotation in the model, by its file and node
                core::hash_map_t<uint32_t, uint32_t> places;       // a generic's declaration, by its symbol
                core::array_t<bytecode::member_t> inner;           // the members of members, which follow all the others
                core::array_t<bytecode::annotation_t> outer_notes; // the members' annotations, after the declarations'
                core::array_t<bytecode::annotation_t> inner_notes; // and theirs
                bool kept;                                         // false when the allocator refused
            };
        } // namespace

        // ---- what a definition's tree says
        // ----------------------------------------------------------------------------

        static const syntax::tree_t *_tree(const _lister_t *lister, uint32_t file)
        {
            return core::at(&lister->program->files, file);
        }

        static syntax::node_kind_t _kind_at(const syntax::tree_t *tree, uint32_t node)
        {
            return syntax::kind(core::at(&tree->nodes, node));
        }

        // A node's next child of a kind from its `*at`-th on, `*at` then past it; 0 for none, no child of anything. So
        // a walk over an enum's cases looks at each child once.
        static uint32_t _next_of_kind(const syntax::tree_t *tree, uint32_t node, syntax::node_kind_t kind, uint32_t *at)
        {
            const uint32_t count = node == 0 ? 0 : syntax::child_count(tree, node);
            while (*at < count)
            {
                const uint32_t child = syntax::child(tree, node, (*at)++);
                if (_kind_at(tree, child) == kind)
                {
                    return child;
                }
            }
            return 0;
        }

        // A declaration's child past its annotations and `past` more: a field's type past its name.
        static uint32_t _part(const syntax::tree_t *tree, uint32_t node, uint32_t past)
        {
            return syntax::child(tree, node, syntax::past_annotations(tree, node) + past);
        }

        // ---- text ---------------------------------------------------------------------------------------------------

        static bytecode::text_place_t _placed_from(const _lister_t *lister, uint32_t first)
        {
            return {.first = first, .length = lister->text.bytes.count - first};
        }

        static bytecode::text_place_t _said(_lister_t *lister, core::string_view_t text)
        {
            const uint32_t first = lister->text.bytes.count;
            lister->kept = lister->kept && core::append(&lister->text, text);
            return _placed_from(lister, first);
        }

        static bytecode::text_place_t _source(_lister_t *lister, source::range_t range)
        {
            return _said(lister, source::text(lister->registry, range));
        }

        // A declaration's comment lines, each what follows its `#` and one blank, joined by line feeds.
        static bytecode::text_place_t _documented(_lister_t *lister, const syntax::tree_t *tree, uint32_t node)
        {
            const uint32_t first = lister->text.bytes.count;
            syntax::documentation_t run = {};
            if (!syntax::documentation(tree, node, &run))
            {
                return {.first = 0, .length = 0};
            }
            const core::string_view_t text = source::text(lister->registry, run.range);
            uint32_t at = 0;
            for (uint32_t line = 0; at < text.length; line++)
            {
                while (at < text.length && text.data[at] != '#')
                {
                    at++; // the blanks before it, and the line ending of the line before
                }
                at++;
                at += at < text.length && text.data[at] == ' ' ? 1 : 0;
                const uint32_t from = at;
                while (at < text.length && text.data[at] != '\n' && text.data[at] != '\r')
                {
                    at++;
                }
                lister->kept = lister->kept && (line == 0 || core::append_byte(&lister->text, '\n')) && core::append(&lister->text, core::slice(text, from < text.length ? from : text.length, at < text.length ? at : text.length));
                while (at < text.length && (text.data[at] == '\n' || text.data[at] == '\r'))
                {
                    at++;
                }
            }
            return _placed_from(lister, first);
        }

        // A type parameter's constraints as they are written, `numeric + shapes.sized`; none when it has none.
        static bytecode::text_place_t _constraints(_lister_t *lister, const syntax::tree_t *tree, uint32_t node)
        {
            const uint32_t count = syntax::child_count(tree, node);
            if (count < 2)
            {
                return {.first = 0, .length = 0};
            }
            return _source(lister, {.start = syntax::range(tree, syntax::child(tree, node, 1)).start, .end = syntax::range(tree, syntax::child(tree, node, count - 1)).end});
        }

        // ---- annotations --------------------------------------------------------------------------------------------

        static uint64_t _use_key(uint32_t file, uint32_t node)
        {
            return uint64_t{file} << 32 | node;
        }

        // The annotations of one declaration, in their order, onto `notes`: each its name, the host's index of it, and
        // the model's value. How many there are.
        static uint32_t _annotated(_lister_t *lister, uint32_t file, uint32_t node, core::array_t<bytecode::annotation_t> *notes)
        {
            const uint32_t *first = core::find(&lister->uses, _use_key(file, node));
            uint32_t count = 0;
            for (uint32_t at = first == nullptr ? lister->model->annotations.count : *first; at < lister->model->annotations.count && lister->kept; at++)
            {
                const annotation_use_t &use = lister->model->annotations.data[at];
                if (use.file != file || use.declaration != node)
                {
                    break;
                }
                const host::annotation_t &registered = lister->program->source.host->annotations.data[use.annotation];
                lister->kept = core::push(notes, bytecode::annotation_t{.name = _said(lister, registered.name), .array = use.annotation, .element = use.value._value}) && lister->kept;
                count++;
            }
            return count;
        }

        // ---- the instances the types hold ---------------------------------------------------------------------------

        static void _wait(_lister_t *lister, type_t type)
        {
            const type_table_t *types = &lister->model->types;
            if (!lister->kept || same(type, TYPE_NONE) || mentions_parameter(types, type) || core::find(&lister->met, type._value) != nullptr)
            {
                return;
            }
            lister->kept = core::insert(&lister->met, type._value, true) && core::push(&lister->waiting, type);
        }

        // An instance met, once: what its own fields hold is met after it.
        static void _meet_instance(_lister_t *lister, uint32_t symbol)
        {
            const symbol_row_t &row = semantic::symbol(lister->model, {symbol});
            if ((row.flags & SYMBOL_INSTANCE) != 0)
            {
                lister->kept = lister->kept && core::push(&lister->instances, symbol_t{symbol});
            }
        }

        // The types a type is made of, its instances listed; a struct's and an enum's own parts are met where their
        // declaration's or their instance's members are.
        static void _meet_types(_lister_t *lister)
        {
            const type_table_t *types = &lister->model->types;
            while (lister->kept && lister->waiting.count > 0)
            {
                const type_t type = lister->waiting.data[--lister->waiting.count];
                switch (kind_of(types, type))
                {
                case type_kind_t::structure:
                    _meet_instance(lister, structure_symbol(types, type));
                    break;
                case type_kind_t::enumeration:
                    _meet_instance(lister, enumeration_symbol(types, type));
                    break;
                case type_kind_t::optional:
                    _wait(lister, optional_value(types, type));
                    break;
                case type_kind_t::result:
                    _wait(lister, result_error(types, type));
                    _wait(lister, result_success(types, type));
                    break;
                case type_kind_t::array:
                    _wait(lister, array_element(types, type));
                    break;
                case type_kind_t::fixed:
                    _wait(lister, fixed_element(types, type));
                    break;
                case type_kind_t::span:
                    _wait(lister, span_element(types, type));
                    break;
                case type_kind_t::map:
                    _wait(lister, map_value(types, type));
                    _wait(lister, map_key(types, type));
                    break;
                case type_kind_t::distinct:
                    _wait(lister, distinct_base(types, type));
                    break;
                case type_kind_t::results:
                    for (uint32_t index = result_count(types, type); index-- > 0;)
                    {
                        _wait(lister, result_at(types, type, index));
                    }
                    break;
                case type_kind_t::signature:
                    _wait(lister, result_type(types, type));
                    for (uint32_t index = parameter_count(types, type); index-- > 0;)
                    {
                        _wait(lister, parameter_type(types, type, index));
                    }
                    break;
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
                case type_kind_t::interface:
                case type_kind_t::parameter:
                case type_kind_t::handle:
                    break;
                }
            }
        }

        // The types of a definition's members, met in their order, or an instance's.
        static void _meet_members(_lister_t *lister, symbol_t symbol)
        {
            const symbol_row_t &row = semantic::symbol(lister->model, symbol);
            const bool parts = row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::interface_type;
            if (!parts)
            {
                _wait(lister, row.type);
                _meet_types(lister);
                return;
            }
            for (uint32_t index = 0; index < row.field_count && lister->kept; index++)
            {
                const symbol_row_t &member = semantic::symbol(lister->model, {symbol._value + 1 + index});
                if (row.kind != symbol_kind_t::enumeration)
                {
                    _wait(lister, member.type);
                    _meet_types(lister);
                    continue;
                }
                for (uint32_t field = 0; field < member.field_count && lister->kept; field++)
                {
                    _wait(lister, semantic::symbol(lister->model, {member.first_field + field}).type);
                    _meet_types(lister);
                }
            }
        }

        // ---- rows ---------------------------------------------------------------------------------------------------

        static uint32_t _listed_type(const _lister_t *lister, type_t type)
        {
            return same(type, TYPE_NONE) || mentions_parameter(&lister->model->types, type) ? bytecode::NOT_LISTED : type._value;
        }

        // A member's row, its own members and its annotations none yet.
        static bytecode::member_t _member_row(_lister_t *lister, bytecode::member_kind_t kind, bytecode::text_place_t name, type_t type, bytecode::text_place_t written)
        {
            return {.name = name,
                    .kind = kind,
                    .mode = bytecode::parameter_mode_t::value,
                    .form = _listed_type(lister, type),
                    .written = written,
                    .documentation = {.first = 0, .length = 0},
                    .value = 0,
                    .first_member = lister->inner.count,
                    .member_count = 0,
                    .first_annotation = 0,
                    .annotation_count = 0};
        }

        // A row's documentation and annotations, from the declaration it stands for, and the row added.
        static void _add_member(_lister_t *lister, bytecode::member_t row, const syntax::tree_t *tree, uint32_t file, uint32_t node, bool outer)
        {
            core::array_t<bytecode::annotation_t> *notes = outer ? &lister->outer_notes : &lister->inner_notes;
            row.first_annotation = notes->count;
            if (node != 0)
            {
                row.documentation = _documented(lister, tree, node);
                row.annotation_count = _annotated(lister, file, node, notes);
            }
            lister->kept = lister->kept && core::push(outer ? &lister->listing->members : &lister->inner, row);
        }

        // Its first child of a kind, or 0.
        static uint32_t _child_of_kind(const syntax::tree_t *tree, uint32_t node, syntax::node_kind_t kind)
        {
            uint32_t at = 0;
            return _next_of_kind(tree, node, kind, &at);
        }

        static bytecode::parameter_mode_t _mode(uint8_t flags)
        {
            return (flags & syntax::NODE_MUTABLE) != 0 ? bytecode::parameter_mode_t::mutable_reference : (flags & syntax::NODE_REFERENCE) != 0 ? bytecode::parameter_mode_t::reference : bytecode::parameter_mode_t::value;
        }

        // The parameters and the results of a signature, a function's in its row and an interface's member's in its
        // own: the receiver first, `this`, where it has one. A generic's have no type, whatever they name.
        static void _list_signature(_lister_t *lister, const syntax::tree_t *tree, uint32_t file, uint32_t node, type_t signature, bool generic, type_t receiver, bool received, bool changes, bool outer)
        {
            const type_table_t *types = &lister->model->types;
            const bool typed = !generic && !mentions_parameter(types, signature);
            uint32_t at = 0;
            if (received)
            {
                bytecode::member_t row = _member_row(lister, bytecode::member_kind_t::parameter, _said(lister, core::text("this")), receiver, {.first = 0, .length = 0});
                row.mode = changes ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference;
                _add_member(lister, row, tree, file, 0, outer);
                at = outer ? 1 : 0; // a method's signature has its receiver, and an interface's member's doesn't
            }
            const uint32_t list = _child_of_kind(tree, node, syntax::node_kind_t::parameters);
            for (uint32_t index = 0; index < syntax::child_count(tree, list) && lister->kept; index++)
            {
                const uint32_t parameter = syntax::child(tree, list, index);
                const type_t type = typed ? parameter_type(types, signature, at + index) : TYPE_NONE;
                bytecode::member_t row = _member_row(lister, bytecode::member_kind_t::parameter, _source(lister, syntax::range(tree, _part(tree, parameter, 0))), type, _source(lister, syntax::range(tree, _part(tree, parameter, 1))));
                row.mode = _mode(core::at(&tree->nodes, parameter).flags);
                _add_member(lister, row, tree, file, parameter, outer);
            }
            const uint32_t results = _child_of_kind(tree, node, syntax::node_kind_t::results);
            const uint32_t count = results == 0 ? 0 : syntax::child_count(tree, results);
            const type_t given = typed ? result_type(types, signature) : TYPE_NONE;
            const bool several = kind_of(types, given) == type_kind_t::results;
            for (uint32_t index = 0; index < count && lister->kept; index++)
            {
                const type_t type = !typed ? TYPE_NONE : several ? result_at(types, given, index) : given;
                _add_member(lister, _member_row(lister, bytecode::member_kind_t::result, {.first = 0, .length = 0}, type, _source(lister, syntax::range(tree, syntax::child(tree, results, index)))), tree, file, 0, outer);
            }
        }

        static void _list_type_parameters(_lister_t *lister, const syntax::tree_t *tree, uint32_t file, uint32_t node)
        {
            const uint32_t list = _child_of_kind(tree, node, syntax::node_kind_t::type_parameters);
            for (uint32_t index = 0; list != 0 && index < syntax::child_count(tree, list) && lister->kept; index++)
            {
                const uint32_t parameter = syntax::child(tree, list, index);
                const bytecode::text_place_t name = _source(lister, syntax::range(tree, syntax::child(tree, parameter, 0)));
                _add_member(lister, _member_row(lister, bytecode::member_kind_t::type_parameter, name, TYPE_NONE, _constraints(lister, tree, parameter)), tree, file, 0, true);
            }
        }

        // A type's text in an instance's member, whole, since its author's names a parameter.
        static bytecode::text_place_t _whole_type(_lister_t *lister, type_t type)
        {
            const uint32_t first = lister->text.bytes.count;
            lister->kept = lister->kept && append_written_type(&lister->text, lister->model, lister->program, type);
            return _placed_from(lister, first);
        }

        // A struct's fields: by the tree alone in a generic, `symbol` 0, by the tree and the symbols in a struct, and
        // by the symbols alone in an instance, `node` 0.
        static void _list_fields(_lister_t *lister, const syntax::tree_t *tree, uint32_t file, uint32_t node, symbol_t symbol)
        {
            uint32_t at = 0;
            for (uint32_t index = 0; lister->kept; index++)
            {
                const uint32_t field = node == 0 ? 0 : _next_of_kind(tree, node, syntax::node_kind_t::struct_field, &at);
                if (node == 0 ? index >= semantic::symbol(lister->model, symbol).field_count : field == 0)
                {
                    break;
                }
                const symbol_row_t *row = symbol._value == 0 ? nullptr : &semantic::symbol(lister->model, {symbol._value + 1 + index});
                const bytecode::text_place_t name = field != 0 ? _source(lister, syntax::range(tree, _part(tree, field, 0))) : _said(lister, core::text_of(lister->model->interner, row->name));
                const bytecode::text_place_t written = field != 0 ? _source(lister, syntax::range(tree, _part(tree, field, 1))) : _whole_type(lister, row->type);
                _add_member(lister, _member_row(lister, bytecode::member_kind_t::field, name, row == nullptr ? TYPE_NONE : row->type, written), tree, file, field, true);
            }
        }

        // An enum's cases, each with its payload's fields, by what `_list_fields` goes by: a case's value is its enum's
        // integer's, or its place where a case has a payload, which its tag holds.
        static void _list_cases(_lister_t *lister, const syntax::tree_t *tree, uint32_t file, uint32_t node, symbol_t symbol)
        {
            const model_t *model = lister->model;
            const bool payloads = symbol._value != 0 && has_payloads(&model->types, semantic::symbol(model, symbol).type);
            uint32_t at = 0;
            for (uint32_t index = 0; lister->kept; index++)
            {
                const uint32_t written = node == 0 ? 0 : _next_of_kind(tree, node, syntax::node_kind_t::enum_case, &at);
                if (node == 0 ? index >= semantic::symbol(model, symbol).field_count : written == 0)
                {
                    break;
                }
                const symbol_row_t *row = symbol._value == 0 ? nullptr : &semantic::symbol(model, {symbol._value + 1 + index});
                const bytecode::text_place_t name = written != 0 ? _source(lister, syntax::range(tree, _part(tree, written, 0))) : _said(lister, core::text_of(model->interner, row->name));
                bytecode::member_t made = _member_row(lister, bytecode::member_kind_t::enum_case, name, TYPE_NONE, {.first = 0, .length = 0});
                made.value = payloads || row == nullptr ? (payloads ? index : 0) : constant(model, row->value).bits;
                uint32_t at_field = 0;
                for (uint32_t field = 0; lister->kept; field++)
                {
                    const uint32_t held = written == 0 ? 0 : _next_of_kind(tree, written, syntax::node_kind_t::payload_field, &at_field);
                    if (written == 0 ? field >= row->field_count : held == 0)
                    {
                        break;
                    }
                    const symbol_row_t *part = row == nullptr ? nullptr : &semantic::symbol(model, {row->first_field + field});
                    const bytecode::text_place_t called = held != 0 ? _source(lister, syntax::range(tree, _part(tree, held, 0))) : _said(lister, core::text_of(model->interner, part->name));
                    const bytecode::text_place_t type = held != 0 ? _source(lister, syntax::range(tree, _part(tree, held, 1))) : _whole_type(lister, part->type);
                    _add_member(lister, _member_row(lister, bytecode::member_kind_t::payload_field, called, part == nullptr ? TYPE_NONE : part->type, type), tree, file, held, false);
                    made.member_count++;
                }
                _add_member(lister, made, tree, file, written, true);
            }
        }

        static void _list_interface(_lister_t *lister, const syntax::tree_t *tree, uint32_t file, uint32_t node, symbol_t symbol)
        {
            const type_t type = semantic::symbol(lister->model, symbol).type;
            uint32_t at = 0;
            for (uint32_t index = 0; lister->kept; index++)
            {
                const uint32_t member = _next_of_kind(tree, node, syntax::node_kind_t::interface_member, &at);
                if (member == 0)
                {
                    break;
                }
                const symbol_row_t &row = semantic::symbol(lister->model, {symbol._value + 1 + index});
                bytecode::member_t made = _member_row(lister, bytecode::member_kind_t::member, _source(lister, syntax::range(tree, _part(tree, member, 0))), TYPE_NONE, {.first = 0, .length = 0});
                _list_signature(lister, tree, file, member, row.type, false, type, true, (row.flags & SYMBOL_MUTABLE) != 0, false);
                made.member_count = lister->inner.count - made.first_member;
                _add_member(lister, made, tree, file, member, true);
            }
        }

        static bytecode::declared_kind_t _declared_kind(symbol_kind_t kind, bool structure)
        {
            switch (kind)
            {
            case symbol_kind_t::function:
                return bytecode::declared_kind_t::function;
            case symbol_kind_t::method:
                return bytecode::declared_kind_t::method;
            case symbol_kind_t::constant:
                return bytecode::declared_kind_t::constant;
            case symbol_kind_t::structure:
                return bytecode::declared_kind_t::structure;
            case symbol_kind_t::enumeration:
                return bytecode::declared_kind_t::enumeration;
            case symbol_kind_t::interface_type:
                return bytecode::declared_kind_t::interface;
            case symbol_kind_t::generic_type:
                return structure ? bytecode::declared_kind_t::structure : bytecode::declared_kind_t::enumeration;
            case symbol_kind_t::alias:
            case symbol_kind_t::distinct_type:
                return bytecode::declared_kind_t::type;
            case symbol_kind_t::none:
            case symbol_kind_t::parameter:
            case symbol_kind_t::module_declaration:
            case symbol_kind_t::unreadable_definition:
            case symbol_kind_t::unsupported_definition:
            case symbol_kind_t::field:
            case symbol_kind_t::property:
            case symbol_kind_t::enum_case:
            case symbol_kind_t::built_in_type:
            case symbol_kind_t::built_in_function:
            case symbol_kind_t::unsupported_built_in:
            case symbol_kind_t::span_type:
            case symbol_kind_t::optional_type:
            case symbol_kind_t::module_name:
            case symbol_kind_t::imported_name:
            case symbol_kind_t::local:
            case symbol_kind_t::local_constant:
            case symbol_kind_t::loop_variable:
            case symbol_kind_t::binding:
            case symbol_kind_t::label:
            case symbol_kind_t::constraint:
            case symbol_kind_t::type_parameter:
            case symbol_kind_t::capture:
            case symbol_kind_t::member:
            case symbol_kind_t::length:
            case symbol_kind_t::annotation_argument:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a symbol that is no definition of a module's");
            return bytecode::declared_kind_t::type;
        }

        static bool _is_definition(symbol_kind_t kind)
        {
            return kind == symbol_kind_t::function || kind == symbol_kind_t::method || kind == symbol_kind_t::constant || kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration || kind == symbol_kind_t::interface_type ||
                   kind == symbol_kind_t::generic_type || kind == symbol_kind_t::alias || kind == symbol_kind_t::distinct_type;
        }

        // A constant's type: an untyped one's is what it takes where nothing asks for another, `int` or `float`, or the
        // least wider integer that holds it; none past those.
        static type_t _constant_type(const _lister_t *lister, const symbol_row_t &row)
        {
            if (same(row.type, TYPE_UNTYPED_FLOAT))
            {
                return TYPE_FLOAT32;
            }
            if (!same(row.type, TYPE_UNTYPED_INTEGER))
            {
                return row.type;
            }
            const core::exact_integer_t &value = constant(lister->model, row.value).integer;
            uint64_t bits = 0;
            return core::fits(value, 32, true, &bits) ? TYPE_INT32 : core::fits(value, 64, true, &bits) ? TYPE_INT64 : core::fits(value, 64, false, &bits) ? TYPE_UINT64 : TYPE_NONE;
        }

        // One declaration and its members, from its definition's tree, or an instance's from its symbols.
        static void _list_definition(_lister_t *lister, const _definition_t &definition, bool instance)
        {
            const model_t *model = lister->model;
            const symbol_row_t &row = semantic::symbol(model, definition.symbol);
            const syntax::tree_t *tree = _tree(lister, definition.file);
            const uint32_t node = instance ? 0 : definition.node;
            const bool generic = row.kind == symbol_kind_t::generic_type || (row.flags & SYMBOL_GENERIC) != 0;
            const bool called = row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method;
            const bool structure = _kind_at(tree, definition.node) == syntax::node_kind_t::struct_definition;
            const uint32_t name = lister->text.bytes.count;
            if (row.kind == symbol_kind_t::method)
            {
                lister->kept = lister->kept && core::append(&lister->text, core::text_of(model->interner, semantic::symbol(model, row.target).name)) && core::append_byte(&lister->text, '.');
            }
            lister->kept = lister->kept && core::append(&lister->text, core::text_of(model->interner, row.name));
            bytecode::declaration_t made = {.name = _placed_from(lister, name),
                                            .kind = _declared_kind(row.kind, structure),
                                            .flags = ((row.flags & SYMBOL_EXPORTED) != 0 ? bytecode::DECLARED_EXPORTED : 0u) | (generic ? bytecode::DECLARED_GENERIC : 0u) | (instance ? bytecode::DECLARED_INSTANCE : 0u),
                                            .form = called || generic ? bytecode::NOT_LISTED : _listed_type(lister, row.kind == symbol_kind_t::constant ? _constant_type(lister, row) : row.type),
                                            .documentation = {.first = 0, .length = 0},
                                            .first_member = lister->listing->members.count,
                                            .member_count = 0,
                                            .first_annotation = lister->listing->annotations.count,
                                            .annotation_count = 0,
                                            .origin = bytecode::NOT_LISTED,
                                            .held = called ? definition.symbol._value : bytecode::NOT_LISTED,
                                            .range = syntax::range(tree, place_of(row).name_node)};
            if (instance)
            {
                const uint32_t *origin = core::find(&lister->places, row.target._value);
                PYCO_SCRIPT_ASSERT(origin != nullptr, "an instance's generic, listed before it");
                made.origin = origin == nullptr ? bytecode::NOT_LISTED : *origin;
            }
            else
            {
                made.documentation = _documented(lister, tree, node);
                made.annotation_count = _annotated(lister, definition.file, node, &lister->listing->annotations);
            }
            if (made.kind == bytecode::declared_kind_t::constant && made.annotation_count > 0 && row.value._value != 0 && made.form != bytecode::NOT_LISTED)
            {
                made.held = row.value._value; // what a tool shows beside its annotation (05-3 V7)
            }
            if (generic && row.kind != symbol_kind_t::method)
            {
                _list_type_parameters(lister, tree, definition.file, node);
            }
            const symbol_t typed = generic ? symbol_t{0} : definition.symbol;
            switch (made.kind)
            {
            case bytecode::declared_kind_t::function:
            case bytecode::declared_kind_t::method:
            {
                const bool received = made.kind == bytecode::declared_kind_t::method;
                const type_t receiver = received && !generic ? parameter_type(&model->types, row.type, 0) : TYPE_NONE;
                _list_signature(lister, tree, definition.file, node, row.type, generic, receiver, received, (row.flags & SYMBOL_MUTABLE) != 0, true);
                break;
            }
            case bytecode::declared_kind_t::structure:
                _list_fields(lister, tree, definition.file, node, typed);
                break;
            case bytecode::declared_kind_t::enumeration:
                _list_cases(lister, tree, definition.file, node, typed);
                break;
            case bytecode::declared_kind_t::interface:
                _list_interface(lister, tree, definition.file, node, typed);
                break;
            case bytecode::declared_kind_t::constant:
            case bytecode::declared_kind_t::type:
                break;
            }
            made.member_count = lister->listing->members.count - made.first_member;
            lister->kept = lister->kept && (!generic || core::insert(&lister->places, definition.symbol._value, lister->listing->declarations.count)) && core::push(&lister->listing->declarations, made);
        }

        // ---- the program --------------------------------------------------------------------------------------------

        static bool _written_before(const _definition_t &first, const _definition_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first.file < second.file || (first.file == second.file && first.node < second.node);
        }

        // The members of members after all the others, and their annotations after those, each run moved by what now
        // stands before it.
        static void _join_lists(_lister_t *lister)
        {
            bytecode::listing_t *listing = lister->listing;
            const uint32_t outer = listing->members.count;
            const uint32_t outer_notes = listing->annotations.count;
            const uint32_t inner_notes = outer_notes + lister->outer_notes.count;
            for (uint32_t index = 0; index < outer; index++)
            {
                listing->members.data[index].first_member += outer;
                listing->members.data[index].first_annotation += outer_notes;
            }
            for (uint32_t index = 0; index < lister->inner.count && lister->kept; index++)
            {
                bytecode::member_t row = lister->inner.data[index];
                row.first_member = outer + lister->inner.count; // it has none, so its run is where the last one ended
                row.first_annotation += inner_notes;
                lister->kept = core::push(&listing->members, row);
            }
            const core::array_t<bytecode::annotation_t> *const all[] = {&lister->outer_notes, &lister->inner_notes};
            for (const core::array_t<bytecode::annotation_t> *notes : all)
            {
                for (uint32_t index = 0; index < notes->count && lister->kept; index++)
                {
                    lister->kept = core::push(&listing->annotations, notes->data[index]);
                }
            }
        }

        bool list_declarations(const model_t *model, const program_t *program, const source::registry_t *registry, const allocator_t *allocator, bytecode::listing_t *listing)
        {
            *listing = bytecode::listing(allocator);
            _lister_t lister = {.model = model,
                                .program = program,
                                .registry = registry,
                                .allocator = allocator,
                                .listing = listing,
                                .text = {.bytes = {.allocator = allocator}},
                                .definitions = {.allocator = allocator},
                                .instances = {.allocator = allocator},
                                .met = {.allocator = allocator},
                                .waiting = {.allocator = allocator},
                                .uses = {.allocator = allocator},
                                .places = {.allocator = allocator},
                                .inner = {.allocator = allocator},
                                .outer_notes = {.allocator = allocator},
                                .inner_notes = {.allocator = allocator},
                                .kept = true};
            // An instance's and an inline function's symbols are no definition's, and a copy's in an instance neither.
            constexpr uint32_t MADE = SYMBOL_INSTANCE | SYMBOL_INLINE | SYMBOL_IN_INSTANCE;
            for (uint32_t index = model->first_declared; index < model->symbols.count && lister.kept; index++)
            {
                const symbol_row_t &row = model->symbols.data[index];
                if (_is_definition(row.kind) && has_place(row) && (row.flags & MADE) == 0)
                {
                    lister.kept = core::push(&lister.definitions, _definition_t{.file = place_of(row).file, .node = place_of(row).node, .symbol = {index}});
                }
            }
            lister.kept = lister.kept && core::stable_sort<_definition_t>({.data = lister.definitions.data, .count = lister.definitions.count}, _written_before, nullptr, allocator);
            for (uint32_t index = 0; index < model->annotations.count && lister.kept; index++)
            {
                const annotation_use_t &use = model->annotations.data[index];
                const uint64_t key = _use_key(use.file, use.declaration);
                lister.kept = core::find(&lister.uses, key) != nullptr || core::insert(&lister.uses, key, index);
            }
            for (uint32_t index = 0; index < lister.definitions.count && lister.kept; index++)
            {
                const symbol_row_t &row = semantic::symbol(model, lister.definitions.data[index].symbol);
                if (row.kind != symbol_kind_t::generic_type && (row.flags & SYMBOL_GENERIC) == 0) // whose members have no type
                {
                    _meet_members(&lister, lister.definitions.data[index].symbol);
                }
            }
            for (uint32_t index = 0; index < lister.instances.count && lister.kept; index++)
            {
                _meet_members(&lister, lister.instances.data[index]);
            }
            uint32_t next = 0;
            for (uint32_t module = 0; module < program->modules.count && lister.kept; module++)
            {
                const module_t &described = core::at(&program->modules, module);
                if (described.kind != module_kind_t::script)
                {
                    continue;
                }
                lister.kept = core::push(&listing->modules, bytecode::declared_module_t{.path = _said(&lister, described.path), .first = listing->declarations.count}) && lister.kept;
                for (; next < lister.definitions.count && lister.definitions.data[next].file < described.first_file + described.file_count && lister.kept; next++)
                {
                    _list_definition(&lister, lister.definitions.data[next], false);
                }
                for (uint32_t index = 0; index < lister.instances.count && lister.kept; index++)
                {
                    const symbol_row_t &row = semantic::symbol(model, lister.instances.data[index]);
                    if (row.module == module)
                    {
                        _list_definition(&lister, {.file = place_of(row).file, .node = place_of(row).node, .symbol = lister.instances.data[index]}, true);
                    }
                }
            }
            _join_lists(&lister);
            listing->text = lister.text.bytes;
            core::destroy(&lister.definitions);
            core::destroy(&lister.instances);
            core::destroy(&lister.met);
            core::destroy(&lister.waiting);
            core::destroy(&lister.uses);
            core::destroy(&lister.places);
            core::destroy(&lister.inner);
            core::destroy(&lister.outer_notes);
            core::destroy(&lister.inner_notes);
            return lister.kept;
        }
    } // namespace semantic
} // namespace pyco_script
