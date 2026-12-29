// semantic/host_modules.cpp - the modules a host declares (docs/language/20 "Host modules", plans/007-boundary 01) as
// the checker's symbols: made whole before any declared one, their types, their values and their layouts resolved, and
// with no place, since a host's declaration stands in no file (H2). What is checked after them meets them as it meets a
// script's own, and what would point at a declaration writes it out instead (H3).

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        // ---- the symbols --------------------------------------------------------------------------------------------

        // The host's modules being made.
        struct _host_build_t
        {
            const host::declarations_t *host;
            core::array_t<uint32_t> modules; // each of the host's modules' row in the program, UINT32_MAX for one it doesn't meet
            core::array_t<type_t> types;     // each of the host's types' as the checker has it, TYPE_NONE before it is asked
            run_values_t values;             // a constant's, as a run would give it
        };

        // A symbol of the host's, resolved in every way one can be, under its name in its module or among its owner's
        // members; 0 when the allocator refuses.
        static symbol_t _made_symbol(_checker_t *checker, uint32_t module, core::string_view_t spelling, symbol_row_t row, symbol_t owner)
        {
            core::name_t name = {};
            if (!core::intern(checker->interner, spelling, &name))
            {
                return {0};
            }
            row.name = name;
            row.module = module;
            row._place = NO_PLACE;
            row.target = owner;
            symbol_t symbol = _add_symbol(checker, row);
            if (symbol._value == 0)
            {
                return {0};
            }
            _declared_t &declared = core::at(&checker->declared, symbol._value);
            declared.state = _resolution_state_t::resolved;
            declared.type_state = _resolution_state_t::resolved;
            core::at(&checker->type_declared, symbol._value).state = _resolution_state_t::resolved;
            core::at(&checker->signature_declared, symbol._value).state = _resolution_state_t::resolved;
            core::at(&checker->body_declared, symbol._value).state = _resolution_state_t::resolved;
            // One with no spelling is reached through another symbol alone, a property's functions through it.
            bool named = spelling.length == 0 || (owner._value != 0 ? core::insert(&checker->members, _member_key(owner, name), symbol) : core::insert(&core::at(&checker->scopes, module).names, name, symbol));
            // A type's members but its fields and its cases, each with the one before it, for E0604's nearest.
            if (spelling.length > 0 && (row.kind == symbol_kind_t::method || row.kind == symbol_kind_t::property))
            {
                const uint32_t *last = core::find(&checker->last_method, owner._value);
                named = named && (last == nullptr || core::insert(&checker->earlier_method, symbol._value, *last)) && core::insert(&checker->last_method, owner._value, symbol._value);
            }
            return named ? symbol : symbol_t{0};
        }

        static type_t _signed_type(_checker_t *checker, _host_build_t *build, core::view_t<const host::parameter_t> parameters, core::view_t<const uint32_t> results);

        // One of the host's types as the checker has it, a type made of others from those, which stand before it; the
        // host's own were made with their symbols. TYPE_NONE when the allocator refuses.
        static type_t _shared_type(_checker_t *checker, _host_build_t *build, uint32_t index)
        {
            type_t known = core::at(&build->types, index);
            if (!same(known, TYPE_NONE))
            {
                return known;
            }
            const host::type_t &row = build->host->types.data[index];
            type_table_t *types = &checker->model->types;
            bool pair = row.kind == host::type_kind_t::map || row.kind == host::type_kind_t::result;
            bool made_of = pair || row.kind == host::type_kind_t::optional || row.kind == host::type_kind_t::fixed || row.kind == host::type_kind_t::array || row.kind == host::type_kind_t::span;
            type_t element = made_of ? _shared_type(checker, build, row.element) : TYPE_ERROR;
            type_t value = pair ? _shared_type(checker, build, row.value) : TYPE_ERROR;
            bool kept = !same(element, TYPE_NONE) && !same(value, TYPE_NONE);
            type_t made = TYPE_NONE;
            switch (row.kind)
            {
            case host::type_kind_t::scalar:
            case host::type_kind_t::string:
            case host::type_kind_t::vector:
            {
                // By its name in the universe, which the host's rows are named by.
                core::name_t name = {};
                kept = kept && core::intern(checker->interner, row.name, &name);
                const symbol_t *universal = kept ? core::find(&checker->universe, name) : nullptr;
                PYCO_SCRIPT_ASSERT(!kept || universal != nullptr, "a type every host has is a name every script has");
                made = universal == nullptr ? TYPE_NONE : _row(checker, *universal).type;
                break;
            }
            case host::type_kind_t::optional:
                kept = kept && intern_optional(types, element, &made);
                break;
            case host::type_kind_t::fixed:
                kept = kept && intern_fixed(types, element, row.length, &made);
                break;
            case host::type_kind_t::array:
                kept = kept && intern_array(types, element, &made);
                break;
            case host::type_kind_t::map:
                kept = kept && intern_map(types, element, value, &made);
                break;
            case host::type_kind_t::span:
                kept = kept && intern_span(types, element, &made);
                break;
            case host::type_kind_t::result:
                kept = kept && intern_result(types, element, value, &made);
                break;
            case host::type_kind_t::function: // the type a script's function of its parameters and results has (12)
                made = _signed_type(checker, build, {.data = build->host->given_parameters.data + row.first, .count = row.count}, {.data = build->host->given_results.data + row.element, .count = row.length});
                kept = !same(made, TYPE_NONE);
                break;
            case host::type_kind_t::enumeration:
            case host::type_kind_t::handle:
            case host::type_kind_t::structure:
                PYCO_SCRIPT_ASSERT(false, "a declared type is made with its symbol, before what is made of it");
                break;
            }
            core::at(&build->types, index) = kept ? made : TYPE_NONE;
            return kept ? made : TYPE_NONE;
        }

        // An enum's symbol, then its cases', each its integer's value.
        static bool _made_enumeration(_checker_t *checker, _host_build_t *build, uint32_t index, uint32_t module, core::string_view_t name)
        {
            const host::type_t &row = build->host->types.data[index];
            type_t underlying = {TYPE_BOOL._value + static_cast<uint32_t>(row.scalar)}; // the scalars' order is the bytecode's
            symbol_t made = _made_symbol(checker, module, name, {.kind = symbol_kind_t::enumeration, .type = TYPE_ERROR, .flags = SYMBOL_EXPORTED | SYMBOL_TYPE, .field_count = row.count}, {0});
            type_t type = TYPE_NONE;
            bool kept = made._value != 0 && intern_enumeration(&checker->model->types, made._value, underlying, name, &type);
            for (uint32_t at = 0; at < row.count && kept; at++)
            {
                const host::case_t &named = build->host->cases.data[row.first + at];
                value_t value = _typed_value(checker, underlying, named.value);
                kept = value._value != 0 && _made_symbol(checker, module, named.name, {.kind = symbol_kind_t::enum_case, .type = type, .value = value}, made)._value != 0;
            }
            if (kept)
            {
                _row(checker, made).type = type;
                _row(checker, made).first_field = checker->model->symbols.count; // no case has a payload
                core::at(&build->types, index) = type;
            }
            return kept;
        }

        // A value type's symbol with the layout the host gave it, then its fields' in the order of their offsets, each
        // field's default its type's.
        // An annotation's struct has no name a script can write, so nothing is bound to its own, `@range`.
        static bool _name_annotation(_checker_t *checker, symbol_t structure, core::string_view_t name)
        {
            core::string_builder_t *written = _scratch(checker);
            core::name_t own = {};
            const bool kept = core::append_byte(written, '@') && core::append(written, name) && core::intern(checker->interner, core::view(written), &own);
            _row(checker, structure).name = kept ? own : _row(checker, structure).name;
            return kept;
        }

        static bool _made_structure(_checker_t *checker, _host_build_t *build, uint32_t index, uint32_t module, core::string_view_t name, bool bound = true)
        {
            const host::type_t &row = build->host->types.data[index];
            core::array_t<uint32_t> *words = &checker->model->layout_words;
            uint32_t declared = words->count + 1;
            bool kept = core::reserve_grown(words, uint64_t{words->count} + bytecode::DECLARED_LAYOUT_WORDS + row.count) && core::push(words, row.size) && core::push(words, row.alignment);
            for (uint32_t at = 0; at < row.count && kept; at++)
            {
                kept = core::push(words, build->host->fields.data[row.first + at].offset);
            }
            symbol_t made = !kept ? symbol_t{0} : _made_symbol(checker, module, bound ? name : core::string_view_t{}, {.kind = symbol_kind_t::structure, .type = TYPE_ERROR, .flags = SYMBOL_EXPORTED | SYMBOL_TYPE, .field_count = row.count, .declared = declared}, {0});
            type_t type = TYPE_NONE;
            kept = made._value != 0 && (bound || _name_annotation(checker, made, name)) && intern_structure(&checker->model->types, made._value, name, &type);
            for (uint32_t at = 0; at < row.count && kept; at++)
            {
                const host::field_t &named = build->host->fields.data[row.first + at];
                type_t held = _shared_type(checker, build, named.type);
                value_t value = same(held, TYPE_NONE) ? value_t{0} : _default_value(checker, held);
                kept = value._value != 0 && _made_symbol(checker, module, named.name, {.kind = symbol_kind_t::field, .type = held, .value = value}, made)._value != 0;
            }
            if (kept)
            {
                // Its default at once, as each struct of the program's own has it (`_check_phases`), and never
                // only where another type of the host's holds it: a literal of it starts from that, so a program would
                // be compiled another way over a type it doesn't name (AQ773).
                _row(checker, made).type = type;
                core::at(&build->types, index) = type;
                kept = _default_value(checker, type)._value != 0;
            }
            return kept;
        }

        static bool _made_handle(_checker_t *checker, _host_build_t *build, uint32_t index, uint32_t module, core::string_view_t name)
        {
            symbol_t made = _made_symbol(checker, module, name, {.kind = symbol_kind_t::built_in_type, .type = TYPE_ERROR, .flags = SYMBOL_EXPORTED | SYMBOL_TYPE}, {0});
            type_t type = TYPE_NONE;
            if (made._value == 0 || !intern_handle(&checker->model->types, made._value, name, &type))
            {
                return false;
            }
            _row(checker, made).type = type;
            core::at(&build->types, index) = type;
            return true;
        }

        // ---- a constant's value -------------------------------------------------------------------------------------

        // The value of a type of the host's at `bytes`, as a run gives one back (run_values_t), written to `node`: its
        // parts a run of nodes made here. A string, an array and a map inside a struct are empty ones, as the registry
        // holds them. False when the allocator refuses.
        static bool _host_nodes(_host_build_t *build, uint32_t type, const uint8_t *bytes, uint32_t node)
        {
            const host::type_t &row = build->host->types.data[type];
            core::array_t<run_value_t> *nodes = &build->values.nodes;
            uint32_t first = nodes->count;
            uint32_t count = 0;
            uint32_t element = row.element;
            uint64_t stride = 0;
            switch (row.kind)
            {
            case host::type_kind_t::scalar:
            case host::type_kind_t::enumeration:
            case host::type_kind_t::handle:
                core::at(nodes, node) = {.kind = run_kind_t::scalar, .bits = host::scalar_in(bytes, row.scalar), .first = 0, .count = 0};
                return true;
            case host::type_kind_t::string:
                core::at(nodes, node) = {.kind = run_kind_t::string, .bits = 0, .first = 0, .count = 0};
                return true;
            case host::type_kind_t::array:
                core::at(nodes, node) = {.kind = run_kind_t::array, .bits = 0, .first = 0, .count = 0};
                return true;
            case host::type_kind_t::map:
                core::at(nodes, node) = {.kind = run_kind_t::map, .bits = 0, .first = 0, .count = 0};
                return true;
            case host::type_kind_t::span:
            case host::type_kind_t::result:
            case host::type_kind_t::function:
                return true; // no constant's (registry.cpp's `_shared_type`)
            case host::type_kind_t::vector:
            {
                // Its numbers, or a matrix's columns, each a vector's numbers (15).
                uint32_t numbers = row.size / 4;
                uint32_t columns = row.depth == 2 ? (numbers == 9 ? 3u : 4u) : 0u;
                uint32_t rows = columns == 0 ? numbers : columns;
                if (!core::resize(nodes, first + columns + numbers))
                {
                    return false;
                }
                for (uint32_t column = 0; column < columns; column++)
                {
                    core::at(nodes, first + column) = {.kind = run_kind_t::record, .bits = 0, .first = first + columns + column * rows, .count = rows};
                }
                for (uint32_t number = 0; number < numbers; number++)
                {
                    core::at(nodes, first + columns + number) = {.kind = run_kind_t::scalar, .bits = host::scalar_in(bytes + size_t{4} * number, row.scalar), .first = 0, .count = 0};
                }
                core::at(nodes, node) = {.kind = run_kind_t::record, .bits = 0, .first = first, .count = rows};
                return true;
            }
            case host::type_kind_t::optional:
            {
                const host::type_t &held = build->host->types.data[row.element];
                uint64_t presence = 0;
                bytecode::lay_out_optional({.size = held.size, .alignment = held.alignment, .depth = held.depth}, &presence);
                count = bytes[presence];
                core::at(nodes, node) = {.kind = run_kind_t::optional, .bits = 0, .first = first, .count = count};
                break;
            }
            case host::type_kind_t::fixed:
                count = row.length;
                stride = build->host->types.data[row.element].size;
                core::at(nodes, node) = {.kind = run_kind_t::array, .bits = 0, .first = first, .count = count};
                break;
            case host::type_kind_t::structure:
                count = row.count;
                core::at(nodes, node) = {.kind = run_kind_t::record, .bits = 0, .first = first, .count = count};
                break;
            }
            bool kept = core::resize(nodes, first + count);
            for (uint32_t index = 0; index < count && kept; index++)
            {
                bool field = row.kind == host::type_kind_t::structure;
                const host::field_t named = field ? build->host->fields.data[row.first + index] : host::field_t{};
                kept = _host_nodes(build, field ? named.type : element, bytes + (field ? named.offset : index * stride), first + index);
            }
            return kept;
        }

        // The value of a constant of the host's, or of what an annotation's use leaves out, of `*made`; 0 when the
        // allocator refuses.
        static value_t _host_constant_value(_checker_t *checker, _host_build_t *build, const host::constant_t &constant, type_t *made)
        {
            const host::type_t &row = build->host->types.data[constant.type];
            type_t type = _shared_type(checker, build, constant.type);
            value_t value = {0};
            *made = type;
            if (same(type, TYPE_NONE))
            {
                return {0};
            }
            if (row.kind == host::type_kind_t::string)
            {
                value = _string_value(checker, constant.text);
            }
            else if (row.kind == host::type_kind_t::scalar || row.kind == host::type_kind_t::enumeration)
            {
                value = _typed_value(checker, lowered(&checker->model->types, type), constant.bits);
            }
            else
            {
                core::clear(&build->values.nodes);
                value = core::resize(&build->values.nodes, 1) && _host_nodes(build, constant.type, constant.bytes.data, 0) ? _value_of_run(checker, type, build->values) : value_t{0};
            }
            return value;
        }

        static bool _made_constant(_checker_t *checker, _host_build_t *build, const host::constant_t &constant, uint32_t module, core::string_view_t name)
        {
            type_t type = TYPE_NONE;
            const value_t value = _host_constant_value(checker, build, constant, &type);
            return value._value != 0 && _made_symbol(checker, module, name, {.kind = symbol_kind_t::constant, .type = type, .value = value, .flags = SYMBOL_EXPORTED}, {0})._value != 0;
        }

        // The type of a function of the host's, or of those it is given, as a script's own has one (12): its parameters
        // in their order, a method's receiver the first of them, and its result, none or several. TYPE_NONE when the
        // allocator refuses.
        static type_t _signed_type(_checker_t *checker, _host_build_t *build, core::view_t<const host::parameter_t> taken, core::view_t<const uint32_t> given)
        {
            static_assert(static_cast<uint32_t>(parameter_mode_t::mutable_reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference) &&
                              static_cast<uint32_t>(parameter_mode_t::reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::reference),
                          "the checker's modes are the bytecode's by their numbers");
            core::array_t<type_t> parameters = {.allocator = checker->allocator};
            core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
            core::array_t<type_t> results = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t at = 0; at < taken.count && kept; at++)
            {
                const host::parameter_t &parameter = taken.data[at];
                type_t type = _shared_type(checker, build, parameter.type);
                kept = !same(type, TYPE_NONE) && core::push(&parameters, type) && core::push(&modes, static_cast<parameter_mode_t>(parameter.mode));
            }
            for (uint32_t at = 0; at < given.count && kept; at++)
            {
                type_t type = _shared_type(checker, build, given.data[at]);
                kept = !same(type, TYPE_NONE) && core::push(&results, type);
            }
            type_t result = kept && results.count == 1 ? results.data[0] : TYPE_NONE;
            type_t signature = TYPE_NONE;
            kept = kept && (results.count == 1 || intern_results(&checker->model->types, {.data = results.data, .count = results.count}, &result)) &&
                   intern_signature(&checker->model->types, {.data = parameters.data, .count = parameters.count}, {.data = modes.data, .count = modes.count}, result, &signature);
            core::destroy(&parameters);
            core::destroy(&modes);
            core::destroy(&results);
            return kept ? signature : TYPE_NONE;
        }

        // The symbol of a type of the host's, which its methods and its properties are members of.
        static symbol_t _type_symbol(_checker_t *checker, const _host_build_t *build, uint32_t type)
        {
            const type_table_t *types = &checker->model->types;
            type_t owner = core::at(&build->types, type);
            return is_handle(types, owner) ? symbol_t{handle_symbol(types, owner)} : symbol_t{structure_symbol(types, owner)};
        }

        // A function or a method, of the kind a script's is: what calls it, passes it or names it meets it as it meets
        // a script's, and only what reads a body or a place asks whose it is.
        static bool _made_function(_checker_t *checker, _host_build_t *build, uint32_t index, uint32_t module)
        {
            const host::function_t &function = build->host->functions.data[index];
            bool method = function.type != host::NO_TYPE;
            symbol_t owner = method ? _type_symbol(checker, build, function.type) : symbol_t{0};
            type_t signature = _signed_type(checker, build, {.data = build->host->parameters.data + function.first_parameter, .count = function.parameter_count}, {.data = build->host->results.data + function.first_result, .count = function.result_count});
            bool writes = method && build->host->parameters.data[function.first_parameter].mode == bytecode::parameter_mode_t::mutable_reference;
            symbol_t made = same(signature, TYPE_NONE) ? symbol_t{0}
                                                       : _made_symbol(checker, module, function.of_property ? core::string_view_t{} : function.name,
                                                                      {.kind = method ? symbol_kind_t::method : symbol_kind_t::function, .type = signature, .flags = SYMBOL_EXPORTED | (function.effect == bytecode::host_effect_t::event ? SYMBOL_EVENT : 0u) | (writes ? SYMBOL_MUTABLE : 0u), .first_field = index}, owner);
            if (made._value != 0)
            {
                _signed_apart(checker, made);
            }
            return made._value != 0;
        }

        // A property, then its getter and its setter, each a method the host declared.
        static bool _made_property(_checker_t *checker, _host_build_t *build, const host::property_t &property, uint32_t module)
        {
            type_t type = _shared_type(checker, build, property.value);
            bool written = property.set != host::NO_FUNCTION;
            symbol_t made = same(type, TYPE_NONE) ? symbol_t{0} : _made_symbol(checker, module, property.name, {.kind = symbol_kind_t::property, .type = type, .flags = SYMBOL_EXPORTED, .field_count = written ? 2u : 1u}, _type_symbol(checker, build, property.type));
            if (made._value == 0)
            {
                return false;
            }
            _row(checker, made).first_field = made._value + 1;
            return _made_function(checker, build, property.get, module) && (!written || _made_function(checker, build, property.set, module));
        }

        // A name this version can't use yet, which ends the compile that reaches it (01 Q7).
        static bool _made_later(_checker_t *checker, _host_build_t *build, const host::later_t &later, uint32_t module)
        {
            const type_table_t *types = &checker->model->types;
            type_t owner = later.type == UINT32_MAX ? TYPE_NONE : core::at(&build->types, later.type);
            symbol_t member_of = same(owner, TYPE_NONE) ? symbol_t{0} : is_handle(types, owner) ? symbol_t{handle_symbol(types, owner)} : symbol_t{structure_symbol(types, owner)};
            return _made_symbol(checker, module, later.name, {.kind = symbol_kind_t::unsupported_definition, .type = TYPE_ERROR, .feature = feature_t::coroutines, .flags = member_of._value == 0 ? SYMBOL_EXPORTED : 0u}, member_of)._value != 0;
        }

        bool _build_host(_checker_t *checker)
        {
            const program_t *program = checker->program;
            const host::declarations_t *host = program->source.host;
            const allocator_t *allocator = checker->allocator;
            _host_build_t build = {.host = host, .modules = {.allocator = allocator}, .types = {.allocator = allocator}, .values = {.nodes = {.allocator = allocator}, .bytes = {.allocator = allocator}}};
            bool met = false;
            bool kept = host == nullptr || (core::resize(&build.modules, host->modules.count) && core::resize(&build.types, host->types.count));
            for (uint32_t module = 0; module < build.modules.count; module++)
            {
                build.modules.data[module] = UINT32_MAX;
            }
            for (uint32_t row = 0; row < program->modules.count && kept; row++)
            {
                const module_t &described = core::at(&program->modules, row);
                if (described.kind == module_kind_t::host)
                {
                    core::at(&build.modules, described.declared) = row;
                    met = true;
                }
            }
            // The host's own types in its order, so what a type is made of has its symbol; then the constants.
            for (uint32_t index = 0; met && kept && index < host->types.count; index++)
            {
                const host::type_t &row = host->types.data[index];
                uint32_t module = row.module == host::NO_MODULE ? UINT32_MAX : build.modules.data[row.module];
                if (module == UINT32_MAX)
                {
                    continue;
                }
                core::string_view_t name = host::own_name(host, row.name, row.module);
                kept = row.kind == host::type_kind_t::enumeration ? _made_enumeration(checker, &build, index, module, name)
                       : row.kind == host::type_kind_t::structure ? _made_structure(checker, &build, index, module, name)
                                                                  : _made_handle(checker, &build, index, module, name);
            }
            // Then what the annotations' arguments lie in, whatever the program imports, and what they leave out.
            const bool annotated = host != nullptr && program->annotated;
            for (uint32_t index = 0; annotated && kept && index < host->annotations.count; index++)
            {
                const host::annotation_t &annotation = host->annotations.data[index];
                kept = _made_structure(checker, &build, annotation.type, 0, annotation.name, false) && core::push(&checker->model->annotation_types, core::at(&build.types, annotation.type));
            }
            for (uint32_t index = 0; annotated && kept && index < host->left_out.count; index++)
            {
                type_t type = TYPE_NONE;
                const value_t value = _host_constant_value(checker, &build, host->left_out.data[index], &type);
                kept = value._value != 0 && core::push(&checker->annotation_defaults, value);
            }
            for (uint32_t index = 0; met && kept && index < host->constants.count; index++)
            {
                const host::constant_t &constant = host->constants.data[index];
                uint32_t module = build.modules.data[constant.module];
                kept = module == UINT32_MAX || _made_constant(checker, &build, constant, module, host::own_name(host, constant.name, constant.module));
            }
            for (uint32_t index = 0; met && kept && index < host->functions.count; index++)
            {
                const host::function_t &function = host->functions.data[index];
                uint32_t module = build.modules.data[function.module];
                kept = module == UINT32_MAX || function.of_property || _made_function(checker, &build, index, module);
            }
            for (uint32_t index = 0; met && kept && index < host->properties.count; index++)
            {
                const host::property_t &property = host->properties.data[index];
                uint32_t module = build.modules.data[host->functions.data[property.get].module];
                kept = module == UINT32_MAX || _made_property(checker, &build, property, module);
            }
            for (uint32_t index = 0; met && kept && index < host->later.count; index++)
            {
                const host::later_t &later = host->later.data[index];
                uint32_t module = build.modules.data[later.module];
                kept = module == UINT32_MAX || _made_later(checker, &build, later, module);
            }
            core::destroy(&build.modules);
            core::destroy(&build.types);
            core::destroy(&build.values.nodes);
            core::destroy(&build.values.bytes);
            return kept && !checker->refused;
        }

        // ---- a declaration in a diagnostic (H3) ---------------------------------------------------------------------

        // The most fields or cases a note writes, past which it says how many more there are.
        constexpr uint32_t _MEMBERS_SHOWN = 8;

        // A host's function as a note writes it, `test.square` and its signature with its parameters' names.
        static bool _append_host_function(const host::declarations_t *host, uint32_t index, core::string_builder_t *out)
        {
            const host::function_t &function = host->functions.data[index];
            return core::append_byte(out, '`') && core::append(out, function.type == host::NO_TYPE ? host->modules.data[function.module].path : host->types.data[function.type].name) && core::append_byte(out, '.') &&
                   core::append(out, function.name) && core::append(out, core::text("` is the host's: `")) && host::append_signature(out, host, index) && core::append_byte(out, '`');
        }

        void _label_declared(_checker_t *checker, const symbol_row_t &row, core::string_view_t text)
        {
            if (has_place(row))
            {
                diagnostics::label(checker->diagnostics, _range(_context(checker, place_of(row).file), place_of(row).name_node), text);
                return;
            }
            if (row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method)
            {
                core::string_builder_t *signed_as = _scratch(checker);
                if (!_append_host_function(checker->program->source.host, row.first_field, signed_as))
                {
                    _refused(checker);
                    return;
                }
                diagnostics::note(checker->diagnostics, core::view(signed_as));
                return;
            }
            // A member's declaration is its type's: `test.level` is the host's: `enum uint8 { low, high }`.
            symbol_t declared = row.target;
            const symbol_row_t &type = _row(checker, declared);
            const type_table_t *types = &checker->model->types;
            bool enumeration = type.kind == symbol_kind_t::enumeration;
            core::string_builder_t *note = _scratch(checker);
            bool kept = core::append_byte(note, '`') && append_written_type(note, checker->model, checker->program, type.type) && core::append(note, core::text("` is the host's: `")) && core::append(note, core::text(enumeration ? "enum " : "struct")) &&
                        (!enumeration || append_written_type(note, checker->model, checker->program, enumeration_underlying(types, type.type))) && core::append(note, core::text(" { "));
            for (uint32_t member = 0; member < type.field_count && member < _MEMBERS_SHOWN && kept; member++)
            {
                const symbol_row_t &shown = _row(checker, {declared._value + 1 + member});
                kept = core::append(note, core::text(member == 0 ? "" : ", ")) && core::append(note, core::text_of(checker->interner, shown.name)) && (enumeration || (core::append_byte(note, ' ') && append_written_type(note, checker->model, checker->program, shown.type)));
            }
            if (kept && type.field_count > _MEMBERS_SHOWN)
            {
                kept = core::append(note, core::text(", and ")) && core::append_unsigned(note, type.field_count - _MEMBERS_SHOWN) && core::append(note, core::text(" more"));
            }
            if (!kept || !core::append(note, core::text(" }`")))
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
        }

        // ---- properties (20) ----------------------------------------------------------------------------------------

        uint32_t _property_before(const _checker_t *checker, const _context_t &context, uint32_t node, uint32_t end)
        {
            for (uint32_t index = _kind(context, node) == syntax::node_kind_t::postfix ? end : 0; index > 1; index--)
            {
                uint32_t suffix = syntax::child(context.tree, node, index - 1);
                symbol_t named = _kind(context, suffix) == syntax::node_kind_t::selector ? core::at(&context.side->symbols, _place(context, suffix)) : symbol_t{0};
                if (named._value != 0 && core::at(&checker->model->symbols, named._value).kind == symbol_kind_t::property)
                {
                    return index - 1;
                }
            }
            return 0;
        }

        void _property_lent(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t at, source::range_t range)
        {
            diagnostics::report(checker->diagnostics, diagnostics::code_t::e2002, range);
            core::string_builder_t *note = _scratch(checker);
            core::string_view_t name = core::text_of(checker->interner, _row(checker, core::at(&context.side->symbols, _place(context, syntax::child(context.tree, node, at)))).name);
            if (!core::append(note, core::text("each read of `")) || !core::append(note, name) || !core::append(note, core::text("` is a value the host gives: read it into a local, change that, and assign it back")))
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("change it through a local"));
        }

        void _use_property(_checker_t *checker, symbol_t property, bool written)
        {
            symbol_t called = {_row(checker, property).first_field + (written ? 1u : 0u)};
            _use(checker, property);
            _use(checker, called);
        }

        // ---- what a program uses of its host (Y3, Q6) ---------------------------------------------------------------

        // The host's own types that `type` is made of, each marked.
        static bool _mark_type(_checker_t *checker, type_t type, core::array_t<type_t> *pending)
        {
            const type_table_t *types = &checker->model->types;
            core::clear(pending);
            bool kept = core::push(pending, type);
            while (pending->count > 0 && kept)
            {
                type_t next = pending->data[--pending->count];
                symbol_t declared = is_handle(types, next) ? symbol_t{handle_symbol(types, next)} : is_enumeration(types, next) ? symbol_t{enumeration_symbol(types, next)} : is_structure(types, next) ? symbol_t{structure_symbol(types, next)} : symbol_t{0};
                if (declared._value != 0)
                {
                    _row(checker, declared).flags |= SYMBOL_HOST_USED;
                }
                else if (is_optional(types, next))
                {
                    kept = core::push(pending, optional_value(types, next));
                }
                else if (is_fixed(types, next))
                {
                    kept = core::push(pending, fixed_element(types, next));
                }
                else if (is_array(types, next))
                {
                    kept = core::push(pending, array_element(types, next));
                }
                else if (is_map(types, next))
                {
                    kept = core::push(pending, map_key(types, next)) && core::push(pending, map_value(types, next));
                }
                else if (is_span(types, next))
                {
                    kept = core::push(pending, span_element(types, next));
                }
                else if (is_result(types, next))
                {
                    kept = core::push(pending, result_success(types, next)) && core::push(pending, result_error(types, next));
                }
                else if (kind_of(types, next) == type_kind_t::signature) // of the functions that one of the host's takes
                {
                    const type_t result = result_type(types, next);
                    const bool several = kind_of(types, result) == type_kind_t::results;
                    for (uint32_t at = 0; at < parameter_count(types, next) && kept; at++)
                    {
                        kept = core::push(pending, parameter_type(types, next, at));
                    }
                    for (uint32_t at = 0; at < (several ? result_count(types, result) : same(result, TYPE_NONE) ? 0 : 1) && kept; at++)
                    {
                        kept = core::push(pending, several ? result_at(types, result, at) : result);
                    }
                }
            }
            return kept;
        }

        bool _mark_host_uses(_checker_t *checker)
        {
            core::array_t<type_t> pending = {.allocator = checker->allocator};
            bool kept = true;
            // From the last down: a constant stands after the types, and a type after those it is made of.
            for (uint32_t symbol = checker->model->first_declared; symbol > checker->model->first_host && kept; symbol--)
            {
                const symbol_row_t row = _row(checker, {symbol - 1});
                if (!(row.flags & SYMBOL_HOST_USED))
                {
                    continue;
                }
                kept = row.kind != symbol_kind_t::constant || _mark_type(checker, row.type, &pending);
                if (row.kind == symbol_kind_t::function || row.kind == symbol_kind_t::method)
                {
                    // Every type it takes and gives, one no value of the script's is of among them, since the program
                    // is held to the function's whole signature (02 N1).
                    const type_table_t *types = &checker->model->types;
                    type_t result = result_type(types, row.type);
                    bool several = kind_of(types, result) == type_kind_t::results;
                    for (uint32_t at = 0; at < parameter_count(types, row.type) && kept; at++)
                    {
                        kept = _mark_type(checker, parameter_type(types, row.type, at), &pending);
                    }
                    for (uint32_t at = 0; several && at < result_count(types, result) && kept; at++)
                    {
                        kept = _mark_type(checker, result_at(types, result, at), &pending);
                    }
                    kept = kept && (several || _mark_type(checker, result, &pending));
                }
                for (uint32_t field = 0; row.kind == symbol_kind_t::structure && field < row.field_count && kept; field++)
                {
                    kept = _mark_type(checker, _row(checker, {symbol + field}).type, &pending);
                }
            }
            core::destroy(&pending);
            return kept;
        }
    } // namespace semantic
} // namespace pyco_script
