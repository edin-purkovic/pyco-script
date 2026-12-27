// semantic/generics.cpp - generics (docs/language 14, plans/006-abstraction 03): what a type parameter allows, the
// one table that gives each class of operation the constraint it needs (R2), and E1404 with its fix where a body asks
// for more than its constraints give.
//
// **A body is checked once, against its constraints.** A type parameter is a type of its own kind (`parameter`), and no
// predicate of a kind of value answers true for it, so a routine that decides by type reaches a parameter only after it
// has asked here. Where an operand's type mentions a parameter (`[]T`, `?T`), the routine's own walk (R20's for `==`
// and a text form, R10's for a default, the key's for a map) answers with the parameter whose constraint is missing,
// and E1404 is reported in place of the routine's own code (R2).

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // The built-in constraints by their bits' order, as 14 writes them.
        static const char *const _CONSTRAINT_NAMES[] = {"comparable", "ordered", "numeric", "integer", "hashable", "defaulted", "printable"};
        static_assert(PYCO_SCRIPT_COUNT_OF(_CONSTRAINT_NAMES) == CONSTRAINT_COUNT, "a name for each constraint (AQ470's class)");

        core::string_view_t constraint_name(uint32_t bit)
        {
            for (uint32_t index = 0; index < CONSTRAINT_COUNT; index++)
            {
                if (bit == (1u << index))
                {
                    return core::text(_CONSTRAINT_NAMES[index]);
                }
            }
            return {};
        }

        bool _parameter_has(const _checker_t *checker, type_t parameter, uint32_t needed)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, parameter_symbol(&checker->model->types, parameter));
            return (row.constraints & needed) == needed;
        }

        void _parameter_lacks(_checker_t *checker, type_t parameter, uint32_t needed, source::range_t range)
        {
            _parameter_lacks_named(checker, parameter, constraint_name(needed), range);
        }

        bool _parameter_has_interface(const _checker_t *checker, type_t parameter, type_t interface)
        {
            const symbol_row_t &row = core::at(&checker->model->symbols, parameter_symbol(&checker->model->types, parameter));
            for (uint32_t at = row.first_field; at < row.first_field + row.field_count; at++)
            {
                if (same(checker->model->constraint_interfaces.data[at], interface))
                {
                    return true;
                }
            }
            return false;
        }

        void _parameter_lacks_named(_checker_t *checker, type_t parameter, core::string_view_t name, source::range_t range)
        {
            const type_table_t *types = &checker->model->types;
            symbol_t symbol = {parameter_symbol(types, parameter)};
            const symbol_row_t &row = _row(checker, symbol);
            diagnostics::report(checker->diagnostics, code_t::e1404, range);
            core::string_builder_t *note = _scratch(checker);
            core::string_view_t parameter_name = core::text_of(checker->interner, row.name);
            bool written = core::append(note, core::text("`")) && core::append(note, parameter_name) && core::append(note, core::text("` needs `")) && core::append(note, name) &&
                           core::append(note, core::text("`"));
            if (!written)
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->diagnostics, core::view(note));
            // The fix adds the constraint after the parameter's last part: `T` becomes `T: name`, `T: ordered` becomes
            // `T: ordered + name`.
            const _context_t context = _context(checker, row.file);
            source::range_t declared = _range(context, row.node);
            core::string_builder_t *added = _scratch(checker);
            bool alone = syntax::child_count(context.tree, row.node) == 1;
            if (!core::append(added, core::text(alone ? ": " : " + ")) || !core::append(added, name))
            {
                _refused(checker);
                return;
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("add the constraint"));
            diagnostics::edit(checker->diagnostics, {.start = declared.end, .end = declared.end}, core::view(added));
        }

        bool _parameter_allows(_checker_t *checker, type_t type, uint32_t needed, source::range_t range)
        {
            const type_table_t *types = &checker->model->types;
            if (!is_parameter(types, type))
            {
                return true;
            }
            if (_parameter_has(checker, type, needed))
            {
                return true;
            }
            _parameter_lacks(checker, type, needed, range);
            return false;
        }

        void _constraints_agree(_checker_t *checker, symbol_t generic)
        {
            const type_table_t *types = &checker->model->types;
            const symbol_row_t &row = _row(checker, generic);
            const _context_t context = _context(checker, row.file);
            for (uint32_t parameter = row.first_field; parameter < row.first_field + row.field_count && !checker->refused; parameter++)
            {
                const symbol_row_t &held = _row(checker, {parameter});
                for (uint32_t second = held.first_field + 1; second < held.first_field + held.field_count; second++)
                {
                    uint32_t later = interface_symbol(types, checker->model->constraint_interfaces.data[second]);
                    bool clash = false;
                    for (uint32_t first = held.first_field; first < second && !clash; first++)
                    {
                        uint32_t earlier = interface_symbol(types, checker->model->constraint_interfaces.data[first]);
                        for (uint32_t member = later + 1; member <= later + _row(checker, {later}).field_count && !clash; member++)
                        {
                            const symbol_row_t &one = _row(checker, {member});
                            for (uint32_t other = earlier + 1; other <= earlier + _row(checker, {earlier}).field_count && !clash; other++)
                            {
                                const symbol_row_t &two = _row(checker, {other});
                                clash = one.name._value == two.name._value && (!same(one.type, two.type) || (one.flags & SYMBOL_MUTABLE) != (two.flags & SYMBOL_MUTABLE));
                            }
                        }
                    }
                    if (!clash)
                    {
                        continue;
                    }
                    // At the second interface's name among the parameter's constraints, found by what each names.
                    uint32_t at = held.name_node;
                    uint32_t interfaces = 0;
                    for (uint32_t part = 1; part < syntax::child_count(context.tree, held.node); part++)
                    {
                        uint32_t node = syntax::child(context.tree, held.node, part);
                        symbol_t named = _kind(context, node) == syntax::node_kind_t::name ? _lookup(checker, context, _name(context, node)) : symbol_t{0};
                        if (named._value != 0 && _row(checker, named).kind == symbol_kind_t::constraint)
                        {
                            continue;
                        }
                        if (held.first_field + interfaces++ == second)
                        {
                            at = node;
                            break;
                        }
                    }
                    source::range_t range = _range(context, at);
                    diagnostics::report(checker->diagnostics, code_t::e1408, range, _text(checker, range));
                    diagnostics::note(checker->diagnostics, core::text("two of the type parameter's interfaces have a member of one name with different signatures, so a call of it would have no one meaning"));
                }
            }
        }

        // ---- substitution and matching (03 R3, R5) ------------------------------------------------------------------

        // A view's types appended to `out`, which owns them: an instance's arguments copied before anything makes
        // another instance, which moves the run they are in.
        static bool _copied(core::array_t<type_t> *out, core::view_t<const type_t> view)
        {
            bool kept = true;
            for (uint32_t index = 0; index < view.count && kept; index++)
            {
                kept = core::push(out, view.data[index]);
            }
            return kept;
        }

        // The place of a generic's type parameter `type` among its parameters, or UINT32_MAX for any other type.
        static uint32_t _parameter_place(const _checker_t *checker, symbol_t generic, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            if (!is_parameter(types, type))
            {
                return UINT32_MAX;
            }
            const symbol_row_t &row = core::at(&checker->model->symbols, generic._value);
            uint32_t symbol = parameter_symbol(types, type);
            return symbol >= row.first_field && symbol < row.first_field + row.field_count ? symbol - row.first_field : UINT32_MAX;
        }

        bool _substitute(_checker_t *checker, symbol_t generic, core::view_t<const type_t> bound, type_t type, type_t *out)
        {
            type_table_t *types = &checker->model->types;
            *out = type;
            if (!mentions_parameter(types, type))
            {
                return true;
            }
            uint32_t place = _parameter_place(checker, generic, type);
            if (place != UINT32_MAX)
            {
                *out = place < bound.count && !same(bound.data[place], TYPE_NONE) ? bound.data[place] : type;
                return true;
            }
            type_t first = TYPE_NONE;
            type_t second = TYPE_NONE;
            switch (kind_of(types, type))
            {
            case type_kind_t::optional:
                return _substitute(checker, generic, bound, optional_value(types, type), &first) && intern_optional(types, first, out);
            case type_kind_t::result:
                return _substitute(checker, generic, bound, result_success(types, type), &first) && _substitute(checker, generic, bound, result_error(types, type), &second) &&
                       intern_result(types, first, second, out);
            case type_kind_t::array:
                return _substitute(checker, generic, bound, array_element(types, type), &first) && intern_array(types, first, out);
            case type_kind_t::fixed:
                return _substitute(checker, generic, bound, fixed_element(types, type), &first) && intern_fixed(types, first, fixed_length(types, type), out);
            case type_kind_t::map:
                return _substitute(checker, generic, bound, map_key(types, type), &first) && _substitute(checker, generic, bound, map_value(types, type), &second) &&
                       intern_map(types, first, second, out);
            case type_kind_t::span:
                return _substitute(checker, generic, bound, span_element(types, type), &first) && intern_span(types, first, out);
            case type_kind_t::results:
            {
                core::array_t<type_t> each = {.allocator = checker->allocator};
                bool kept = true;
                for (uint32_t index = 0; index < result_count(types, type) && kept; index++)
                {
                    kept = _substitute(checker, generic, bound, result_at(types, type, index), &first) && core::push(&each, first);
                }
                kept = kept && intern_results(types, {.data = each.data, .count = each.count}, out);
                core::destroy(&each);
                return kept;
            }
            case type_kind_t::signature:
            {
                core::array_t<type_t> parameters = {.allocator = checker->allocator};
                core::array_t<parameter_mode_t> modes = {.allocator = checker->allocator};
                uint32_t count = parameter_count(types, type);
                bool kept = true;
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    kept = _substitute(checker, generic, bound, parameter_type(types, type, index), &first) && core::push(&parameters, first) && core::push(&modes, parameter_mode(types, type, index));
                }
                kept = kept && _substitute(checker, generic, bound, result_type(types, type), &second) &&
                       intern_signature(types, {.data = parameters.data, .count = parameters.count}, {.data = modes.data, .count = modes.count}, second, out);
                core::destroy(&parameters);
                core::destroy(&modes);
                return kept;
            }
            case type_kind_t::structure:
            case type_kind_t::enumeration:
            {
                // A generic type's instance (R8): its arguments substituted, then the instance at them.
                // Its arguments copied first: an instance a substitution makes moves the run they are in.
                symbol_t instance = {kind_of(types, type) == type_kind_t::structure ? structure_symbol(types, type) : enumeration_symbol(types, type)};
                core::array_t<type_t> each = {.allocator = checker->allocator};
                bool kept = _copied(&each, _instance_arguments(checker, instance));
                for (uint32_t index = 0; index < each.count && kept; index++)
                {
                    kept = _substitute(checker, generic, bound, each.data[index], &first);
                    each.data[index] = first;
                }
                if (!kept)
                {
                    core::destroy(&each);
                    return false;
                }
                if (!_type_instance(checker, checker->substituting_at, _row(checker, instance).target, {.data = each.data, .count = each.count}, out))
                {
                    *out = TYPE_ERROR; // past R12's limits, reported, or a generic in error
                }
                core::destroy(&each);
                return !checker->refused;
            }
            default:
                return true; // a parameter of another generic's, which this one's arguments do not bind
            }
        }

        bool _names_open(_checker_t *checker, symbol_t generic, core::view_t<const type_t> bound, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            if (!mentions_parameter(types, type))
            {
                return false;
            }
            uint32_t place = _parameter_place(checker, generic, type);
            if (place != UINT32_MAX)
            {
                return place >= bound.count || same(bound.data[place], TYPE_NONE);
            }
            bool open = false;
            switch (kind_of(types, type))
            {
            case type_kind_t::optional:
                return _names_open(checker, generic, bound, optional_value(types, type));
            case type_kind_t::result:
                return _names_open(checker, generic, bound, result_success(types, type)) || _names_open(checker, generic, bound, result_error(types, type));
            case type_kind_t::array:
                return _names_open(checker, generic, bound, array_element(types, type));
            case type_kind_t::fixed:
                return _names_open(checker, generic, bound, fixed_element(types, type));
            case type_kind_t::map:
                return _names_open(checker, generic, bound, map_key(types, type)) || _names_open(checker, generic, bound, map_value(types, type));
            case type_kind_t::span:
                return _names_open(checker, generic, bound, span_element(types, type));
            case type_kind_t::results:
                for (uint32_t index = 0; index < result_count(types, type) && !open; index++)
                {
                    open = _names_open(checker, generic, bound, result_at(types, type, index));
                }
                return open;
            case type_kind_t::signature:
                for (uint32_t index = 0; index < parameter_count(types, type) && !open; index++)
                {
                    open = _names_open(checker, generic, bound, parameter_type(types, type, index));
                }
                return open || _names_open(checker, generic, bound, result_type(types, type));
            case type_kind_t::structure:
            case type_kind_t::enumeration:
            {
                symbol_t instance = {kind_of(types, type) == type_kind_t::structure ? structure_symbol(types, type) : enumeration_symbol(types, type)};
                core::view_t<const type_t> each = _instance_arguments(checker, instance);
                for (uint32_t index = 0; index < each.count && !open; index++)
                {
                    open = _names_open(checker, generic, bound, each.data[index]);
                }
                return open;
            }
            default:
                return false; // a parameter of another generic's
            }
        }

        bool _match(_checker_t *checker, _inference_t *inference, type_t pattern, type_t actual)
        {
            const type_table_t *types = &checker->model->types;
            if (!mentions_parameter(types, pattern) || same(actual, TYPE_ERROR))
            {
                return true;
            }
            uint32_t at = _parameter_place(checker, inference->generic, pattern);
            if (at != UINT32_MAX && at < inference->count)
            {
                if (mentions_untyped(types, actual))
                {
                    return true; // it waits for what another argument binds (`_match_waiting`)
                }
                if (same(inference->bound[at], TYPE_NONE))
                {
                    inference->bound[at] = actual;
                    inference->origins[at] = inference->argument;
                    return true;
                }
                inference->place = at;
                inference->here = actual;
                return same(inference->bound[at], actual);
            }
            // By shape, each operand against its own: no conversion and no wrap (14, R5); a shape that differs binds
            // nothing here, and the argument's own check against the signature, once bound, reports it.
            type_kind_t kind = kind_of(types, pattern);
            bool span_given = kind == type_kind_t::span && (is_array(types, actual) || is_fixed(types, actual) || is_span(types, actual));
            bool length_waits = kind == type_kind_t::fixed && is_array(types, actual) && mentions_untyped(types, actual); // a literal's (AQ691)
            if (kind != kind_of(types, actual) && !span_given && !length_waits)
            {
                return true;
            }
            switch (kind)
            {
            case type_kind_t::optional:
                return _match(checker, inference, optional_value(types, pattern), optional_value(types, actual));
            case type_kind_t::array:
                return _match(checker, inference, array_element(types, pattern), array_element(types, actual));
            case type_kind_t::fixed:
                if (length_waits)
                {
                    return _match(checker, inference, fixed_element(types, pattern), array_element(types, actual));
                }
                return fixed_length(types, pattern) != fixed_length(types, actual) || _match(checker, inference, fixed_element(types, pattern), fixed_element(types, actual));
            case type_kind_t::span:
            {
                type_t element = is_array(types, actual) ? array_element(types, actual) : is_fixed(types, actual) ? fixed_element(types, actual) : span_element(types, actual);
                return _match(checker, inference, span_element(types, pattern), element);
            }
            case type_kind_t::result:
                return _match(checker, inference, result_success(types, pattern), result_success(types, actual)) &&
                       _match(checker, inference, result_error(types, pattern), result_error(types, actual));
            case type_kind_t::map:
                return _match(checker, inference, map_key(types, pattern), map_key(types, actual)) &&
                       _match(checker, inference, map_value(types, pattern), map_value(types, actual));
            case type_kind_t::structure:
            case type_kind_t::enumeration:
            {
                // Two instances of one generic type (R8): their arguments, each against its own.
                symbol_t wanted = {kind == type_kind_t::structure ? structure_symbol(types, pattern) : enumeration_symbol(types, pattern)};
                symbol_t given = {kind == type_kind_t::structure ? structure_symbol(types, actual) : enumeration_symbol(types, actual)};
                core::view_t<const type_t> patterns = _instance_arguments(checker, wanted);
                core::view_t<const type_t> actuals = _instance_arguments(checker, given);
                bool agrees = true;
                bool one_generic = patterns.count == actuals.count && _row(checker, wanted).target._value == _row(checker, given).target._value;
                for (uint32_t index = 0; index < patterns.count && one_generic && agrees; index++)
                {
                    agrees = _match(checker, inference, patterns.data[index], actuals.data[index]);
                }
                return agrees;
            }
            case type_kind_t::results:
            {
                // Several results, a function value's or a result's success values, each against its own.
                bool agrees = true;
                bool as_many = result_count(types, pattern) == result_count(types, actual);
                for (uint32_t index = 0; index < result_count(types, pattern) && as_many && agrees; index++)
                {
                    agrees = _match(checker, inference, result_at(types, pattern, index), result_at(types, actual, index));
                }
                return agrees;
            }
            case type_kind_t::signature:
            {
                // Each parameter against its own, then the results.
                bool agrees = true;
                bool as_many = parameter_count(types, pattern) == parameter_count(types, actual);
                for (uint32_t index = 0; index < parameter_count(types, pattern) && as_many && agrees; index++)
                {
                    agrees = _match(checker, inference, parameter_type(types, pattern, index), parameter_type(types, actual, index));
                }
                return agrees && (!as_many || _match(checker, inference, result_type(types, pattern), result_type(types, actual)));
            }
            default:
                return true;
            }
        }

        void _match_waiting(_checker_t *checker, symbol_t generic, uint32_t place, type_t pattern, type_t actual, type_t *waiting, type_t *type)
        {
            const type_table_t *types = &checker->model->types;
            if (!mentions_untyped(types, actual) || !mentions_parameter(types, pattern))
            {
                return;
            }
            if (is_parameter(types, pattern))
            {
                if (_parameter_place(checker, generic, pattern) == place)
                {
                    _arm_waits(checker, actual, waiting, type);
                }
                return;
            }
            // By shape, as `_match`: a literal of constants is an array or a map.
            if (is_map(types, pattern) && is_map(types, actual))
            {
                _match_waiting(checker, generic, place, map_key(types, pattern), map_key(types, actual), waiting, type);
                _match_waiting(checker, generic, place, map_value(types, pattern), map_value(types, actual), waiting, type);
            }
            else if (is_array(types, actual) && (is_array(types, pattern) || is_fixed(types, pattern) || is_span(types, pattern)))
            {
                type_t element = is_array(types, pattern) ? array_element(types, pattern) : is_fixed(types, pattern) ? fixed_element(types, pattern) : span_element(types, pattern);
                _match_waiting(checker, generic, place, element, array_element(types, actual), waiting, type);
            }
        }

        // ---- instances (03 R3, R12)
        // -----------------------------------------------------------------------------------

        // An instance's key: its generic and its arguments' handles, mixed.
        static uint64_t _instance_hash(symbol_t generic, core::view_t<const type_t> arguments)
        {
            uint64_t hash = core::mix64(generic._value + 1ull);
            for (uint32_t index = 0; index < arguments.count; index++)
            {
                hash = core::mix64(hash ^ (arguments.data[index]._value + 0x9E3779B97F4A7C15ull * (index + 1)));
            }
            return hash;
        }

        // A generic's charge (R12): its source from its name to its closing brace, in bytes.
        static uint64_t _source_bytes(_checker_t *checker, symbol_t generic)
        {
            const symbol_row_t &row = _row(checker, generic);
            const _context_t context = _context(checker, row.file);
            return _range(context, row.node).end._value - _range(context, row.name_node).start._value;
        }

        // E9924's bound (R12): 1,048,576 bytes and 256 for each byte of the program's source.
        static uint64_t _instance_budget(_checker_t *checker)
        {
            uint64_t source = 0;
            for (uint32_t file = 0; file < checker->program->files.count; file++)
            {
                source::range_t whole = syntax::range(core::at(&checker->program->files, file), 0);
                source += whole.end._value - whole.start._value;
            }
            return INSTANCE_BYTES_FLOOR + INSTANCE_BYTES_PER_SOURCE_BYTE * source;
        }

        bool _type_name_fits(_checker_t *checker, type_t type)
        {
            bool fits = false;
            if (!type_name_fits(&checker->model->types, type, &fits))
            {
                _refused(checker);
            }
            return fits && !checker->refused;
        }

        bool _append_instance_name(_checker_t *checker, core::string_builder_t *out, symbol_t generic, core::view_t<const type_t> arguments, bool whole)
        {
            return append_instance_name(out, checker->model, checker->program, core::text_of(checker->interner, _row(checker, generic).name), arguments, whole);
        }

        // The generic with the most instances, and their count: E9924's note (R12).
        static symbol_t _most_instances(_checker_t *checker, uint32_t *most)
        {
            core::hash_map_t<uint32_t, uint32_t> counts = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            symbol_t generic = {0};
            *most = 0;
            for (uint32_t index = 0; index < checker->instances.count; index++)
            {
                uint32_t symbol = checker->instances.data[index].generic._value;
                uint32_t *count = core::find(&counts, symbol);
                uint32_t now = count ? *count + 1 : 1;
                if (!core::insert(&counts, symbol, now))
                {
                    _refused(checker);
                    break;
                }
                if (now > *most)
                {
                    *most = now;
                    generic = {symbol};
                }
            }
            core::destroy(&counts);
            return generic;
        }

        // The instance the program has of `generic` at `arguments`, its place in `instances` plus 1, or 0; `*last` the
        // last instance of its hash, which a new one's record chains to.
        static uint32_t _instance_found(_checker_t *checker, symbol_t generic, core::view_t<const type_t> arguments, uint64_t hash, uint32_t *last)
        {
            const uint32_t *found = core::find(&checker->instance_by_hash, hash);
            *last = found ? *found : 0;
            for (uint32_t candidate = *last; candidate != 0; candidate = checker->instance_same_hash.data[candidate - 1])
            {
                const _instance_t &made = checker->instances.data[candidate - 1];
                bool equal = made.generic._value == generic._value;
                for (uint32_t index = 0; index < arguments.count && equal; index++)
                {
                    equal = same(checker->instance_arguments.data[made.first_argument + index], arguments.data[index]);
                }
                if (equal)
                {
                    return candidate;
                }
            }
            return 0;
        }

        // R12's two limits for a new instance asked for at `asked`: false past either, reported; else its charge taken,
        // `*depth` its depth and `*origin` the use its chain began at.
        static bool _instance_admitted(_checker_t *checker, source::range_t asked, symbol_t generic, core::view_t<const type_t> arguments, uint32_t *depth_out, source::range_t *origin_out)
        {
            // The two limits (R12), each reported to the user's own list at the call or type that asked, whether that
            // is in an instance's body or not: an instance first asked for by an instance is one deeper than it.
            diagnostics::list_t *list = checker->reported ? checker->reported : checker->diagnostics;
            uint32_t depth = checker->instance_depth + 1;
            source::range_t origin = checker->instance_depth == 0 ? asked : checker->instance_origin;
            *depth_out = depth;
            *origin_out = origin;
            if (depth > INSTANCE_DEPTH_MAXIMUM)
            {
                // Its note the instance and how deep, and its label the use the chain began at (R12, AQ451).
                diagnostics::report(list, code_t::e9923, asked);
                core::string_builder_t *note = _scratch(checker);
                bool written = core::append(note, core::text("`")) && _append_instance_name(checker, note, generic, arguments, false) && core::append(note, core::text("` would be ")) &&
                               core::append_unsigned(note, depth) &&
                               core::append(note, core::text(" deep: each instance asked for by an instance's own code is one deeper than it, and one asked for by code in no instance is at depth 1"));
                if (!written)
                {
                    _refused(checker);
                    return false;
                }
                diagnostics::note(list, core::view(note));
                diagnostics::label(list, origin, core::text("the chain began at this use"));
                return false;
            }
            if (checker->instance_budget == 0)
            {
                checker->instance_budget = _instance_budget(checker);
            }
            if (checker->instance_budget == UINT64_MAX)
            {
                return false; // E9924 reported once already: no instance after it, quietly (R12)
            }
            // Its generic's source, and its own name, which is written whole and whose length is known before it is
            // (AQ562): an argument's text can be longer than any budget.
            uint64_t source = _source_bytes(checker, generic);
            uint64_t left = checker->instance_budget - checker->instance_bytes;
            uint64_t name = 0;
            if (source <= left && !instance_name_bytes(checker->model, checker->program, core::text_of(checker->interner, _row(checker, generic).name), arguments, left - source, &name))
            {
                _refused(checker);
                return false;
            }
            if (source > left || name == UINT64_MAX)
            {
                checker->instance_budget = UINT64_MAX;
                diagnostics::report(list, code_t::e9924, asked);
                // Its note the count of instances and the generic with the most (R12, AQ451).
                uint32_t most = 0;
                symbol_t largest = _most_instances(checker, &most);
                core::string_builder_t *note = _scratch(checker);
                bool written = !checker->refused && core::append(note, core::text("the program's ")) && core::append_unsigned(note, checker->instances.count) &&
                               core::append(note, core::text(" instances are charged their generics' source and their names, and this one passes 1,048,576 bytes and 256 for each byte of the program's source; `")) &&
                               (largest._value == 0 || core::append(note, core::text_of(checker->interner, _row(checker, largest).name))) && core::append(note, core::text("` has the most, ")) &&
                               core::append_unsigned(note, most);
                if (!written)
                {
                    _refused(checker);
                    return false;
                }
                diagnostics::note(list, core::view(note));
                return false;
            }
            checker->instance_bytes += source + name;
            return true;
        }

        // A new instance's record: its arguments, its place, its hash's chain (03 R3).
        static bool _instance_recorded(_checker_t *checker, symbol_t generic, symbol_t made, core::view_t<const type_t> arguments, uint32_t depth, source::range_t asked, source::range_t origin, uint64_t hash, uint32_t last)
        {
            uint32_t first = checker->instance_arguments.count;
            bool kept = true;
            for (uint32_t index = 0; index < arguments.count && kept; index++)
            {
                kept = core::push(&checker->instance_arguments, arguments.data[index]);
            }
            kept = kept && core::reserve_each(uint64_t{checker->instances.count} + 1, &checker->instances, &checker->instance_same_hash); // read by one index (AQ576)
            kept = kept && core::push(&checker->instances, _instance_t{.generic = generic, .function = made, .first_argument = first, .depth = depth, .asked = asked, .origin = origin, .limited = false}) &&
                   core::push(&checker->instance_same_hash, last) && core::insert(&checker->instance_by_hash, hash, checker->instances.count);
            if (!kept)
            {
                _refused(checker);
            }
            return kept;
        }

        bool _instance_of(_checker_t *checker, source::range_t asked, symbol_t generic, core::view_t<const type_t> arguments, symbol_t *instance)
        {
            *instance = {0};
            uint64_t hash = _instance_hash(generic, arguments);
            uint32_t last = 0;
            uint32_t found = _instance_found(checker, generic, arguments, hash, &last);
            if (found != 0)
            {
                *instance = checker->instances.data[found - 1].function;
                _use(checker, *instance);
                return true;
            }
            uint32_t depth = 0;
            source::range_t origin = {};
            if (!_instance_admitted(checker, asked, generic, arguments, &depth, &origin))
            {
                return false;
            }
            const symbol_row_t row = _row(checker, generic);
            type_t signature = TYPE_ERROR;
            source::range_t substituting_at = checker->substituting_at;
            checker->substituting_at = asked;
            bool substituted = _substitute(checker, generic, arguments, row.type, &signature);
            checker->substituting_at = substituting_at;
            if (!substituted)
            {
                _refused(checker);
                return false;
            }
            // A generic type's method's instance (R8) is a method, its receiver right after it, of the instance's type.
            bool method = row.kind == symbol_kind_t::method;
            const symbol_row_t receiver = method ? _row(checker, {generic._value + 1}) : symbol_row_t{};
            uint32_t table = checker->model->files.count + checker->instances.count;
            symbol_t made = _add_symbol(checker, {.kind = method ? symbol_kind_t::method : symbol_kind_t::function, .name = row.name, .module = row.module, .file = row.file, .node = row.node, .name_node = row.name_node,
                                                  .type = signature, .flags = (row.flags & ~SYMBOL_GENERIC) | SYMBOL_INSTANCE, .target = generic, .first_field = table});
            if (made._value == 0)
            {
                return false;
            }
            if (method)
            {
                type_t held = TYPE_ERROR;
                checker->substituting_at = asked;
                substituted = _substitute(checker, generic, arguments, receiver.type, &held);
                checker->substituting_at = substituting_at;
                symbol_t made_receiver = substituted ? _add_symbol(checker, {.kind = symbol_kind_t::parameter, .name = receiver.name, .module = receiver.module, .file = receiver.file, .node = receiver.node,
                                                                            .name_node = receiver.name_node, .type = held, .flags = SYMBOL_RECEIVER, .mode = receiver.mode})
                                                 : symbol_t{0};
                if (made_receiver._value == 0)
                {
                    _refused(checker);
                    return false;
                }
            }
            core::at(&checker->declared, made._value).state = _resolution_state_t::resolved;
            _signed_apart(checker, made);
            if (!_instance_recorded(checker, generic, made, arguments, depth, asked, origin, hash, last))
            {
                return false;
            }
            _use(checker, generic); // a generic type's method is used where its instance is (W0203)
            *instance = made;
            _use(checker, made);
            return true;
        }

        // ---- generic types' instances (03 R8)
        // ----------------------------------------------------------------------------------------

        // A type instance's name, `stack[int]`, each argument as a program writes it, `geometry.point` for another
        // module's type (17), interned, so its row, the table and a text form name it alike.
        static bool _instance_type_name(_checker_t *checker, symbol_t generic, core::view_t<const type_t> arguments, core::name_t *name)
        {
            core::string_builder_t written = {.bytes = {.allocator = checker->allocator}};
            bool kept = _append_instance_name(checker, &written, generic, arguments, true) && core::intern(checker->interner, core::view(&written), name);
            core::destroy(&written.bytes);
            return kept;
        }

        bool _intern_enumeration_instance(_checker_t *checker, symbol_t instance, type_t underlying, core::view_t<const type_t> arguments, type_t *type)
        {
            return intern_enumeration_instance(&checker->model->types, instance._value, underlying, arguments, core::text_of(checker->interner, _row(checker, instance).name), type);
        }

        core::view_t<const type_t> _instance_arguments(const _checker_t *checker, symbol_t instance)
        {
            const uint32_t *place = core::find(&checker->instance_places, instance._value);
            if (place == nullptr)
            {
                return {};
            }
            const _instance_t &made = checker->instances.data[*place - 1];
            return {.data = checker->instance_arguments.data + made.first_argument, .count = core::at(&checker->model->symbols, made.generic._value).field_count};
        }

        // A type instance's row, interned at once for a struct, an enum's when its underlying type is
        // (`_enumeration_type`).
        static bool _type_instance_row(_checker_t *checker, symbol_t generic, symbol_kind_t kind, core::view_t<const type_t> arguments, symbol_t *made)
        {
            const symbol_row_t row = _row(checker, generic);
            core::name_t name = {0};
            if (!_instance_type_name(checker, generic, arguments, &name))
            {
                _refused(checker);
                return false;
            }
            *made = _add_symbol(checker, {.kind = kind, .name = name, .module = row.module, .file = row.file, .node = row.node, .name_node = row.name_node, .type = TYPE_ERROR,
                                          .flags = SYMBOL_TYPE | SYMBOL_INSTANCE | (row.flags & SYMBOL_EXPORTED), .target = generic});
            if (made->_value == 0)
            {
                return false;
            }
            if (kind != symbol_kind_t::structure)
            {
                return true;
            }
            type_t type = TYPE_ERROR;
            if (!intern_structure_instance(&checker->model->types, made->_value, arguments, core::text_of(checker->interner, name), &type))
            {
                _refused(checker);
                return false;
            }
            _row(checker, *made).type = type;
            return true;
        }

        bool _own_instance(_checker_t *checker, symbol_t generic, core::view_t<const type_t> parameters, symbol_t *instance)
        {
            const _context_t context = _context(checker, _row(checker, generic).file);
            bool structure = _kind(context, _row(checker, generic).node) == syntax::node_kind_t::struct_definition;
            uint64_t hash = _instance_hash(generic, parameters);
            uint32_t last = 0;
            PYCO_SCRIPT_ASSERT(_instance_found(checker, generic, parameters, hash, &last) == 0, "one own instance a generic type");
            return _type_instance_row(checker, generic, structure ? symbol_kind_t::structure : symbol_kind_t::enumeration, parameters, instance) &&
                   _instance_recorded(checker, generic, *instance, parameters, 0, {}, {}, hash, last) && core::insert(&checker->instance_places, instance->_value, checker->instances.count);
        }

        symbol_t _own_instance_of(_checker_t *checker, symbol_t generic)
        {
            const symbol_row_t &row = _row(checker, generic);
            core::array_t<type_t> own = {.allocator = checker->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < row.field_count && kept; index++)
            {
                kept = core::push(&own, core::at(&checker->model->symbols, row.first_field + index).type);
            }
            uint32_t last = 0;
            uint32_t found = kept ? _instance_found(checker, generic, {.data = own.data, .count = own.count}, _instance_hash(generic, {.data = own.data, .count = own.count}), &last) : 0;
            core::destroy(&own);
            if (!kept)
            {
                _refused(checker);
            }
            return found != 0 ? checker->instances.data[found - 1].function : symbol_t{0};
        }

        // A copy of the own instance's field or case `from` for `owner`, an instance's struct, enum or case: its name,
        // its place and its being in error, a member of `record` by its name, a payload's field of none (0); its type
        // and its default resolved later, as the instance's. A member by its name exactly when the own's is: a name's
        // repeat (E0601, E0701) is none, and one whose value or type met an error after its declaration still is, so
        // its uses are quiet, not E0604 (AQ493).
        static symbol_t _copied_field(_checker_t *checker, symbol_t from, symbol_t owner, symbol_t record)
        {
            const symbol_row_t row = _row(checker, from);
            symbol_t made = _add_symbol(checker, {.kind = row.kind, .name = row.name, .module = row.module, .file = row.file, .node = row.node, .name_node = row.name_node, .type = TYPE_ERROR,
                                                  .flags = row.flags & (SYMBOL_ERRONEOUS | SYMBOL_DEFAULT_ERRONEOUS), .target = owner});
            bool named = record._value != 0 && _member(checker, row.target, row.name)._value == from._value;
            if (made._value != 0 && named && !core::insert(&checker->members, _member_key(record, row.name), made))
            {
                _refused(checker);
                return {0};
            }
            return made;
        }

        static bool _enter_type_instance(_checker_t *checker, uint32_t place, _instance_scope_t *scope)
        {
            const _instance_t made = checker->instances.data[place];
            uint32_t count = _row(checker, made.generic).field_count;
            *scope = {.binding = checker->binding, .bound = {.allocator = checker->allocator}, .diagnostics = checker->diagnostics, .reported = checker->reported,
                      .hidden = {.allocator = checker->allocator}, .depth = checker->instance_depth, .index = checker->instance_index, .origin = checker->instance_origin,
                      .limited = checker->instance_limited, .table = checker->instance_table};
            bool kept = core::resize(&scope->bound, checker->bound.count);
            for (uint32_t index = 0; index < checker->bound.count && kept; index++)
            {
                scope->bound.data[index] = checker->bound.data[index];
            }
            core::clear(&checker->bound);
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = core::push(&checker->bound, checker->instance_arguments.data[made.first_argument + index]);
            }
            if (!kept)
            {
                core::destroy(&scope->bound);
                _refused(checker);
                return false;
            }
            checker->binding = made.generic;
            checker->reported = scope->reported ? scope->reported : scope->diagnostics;
            checker->diagnostics = &scope->hidden;
            checker->instance_table = nullptr; // its fields' nodes are its generic's definition's, in their file's table
            checker->instance_depth = made.depth;
            checker->instance_index = place;
            checker->instance_origin = made.origin;
            checker->instance_limited = false;
            return true;
        }

        void _leave_type_instance(_checker_t *checker, _instance_scope_t *scope)
        {
            checker->instance_failed = checker->instance_failed || (!checker->instance_limited && diagnostics::has_errors(&scope->hidden));
            if (diagnostics::out_of_memory(&scope->hidden))
            {
                _refused(checker); // a report the hidden list could not keep is the compile's refusal
            }
            checker->diagnostics = scope->diagnostics;
            checker->reported = scope->reported;
            diagnostics::destroy(&scope->hidden);
            checker->instance_depth = scope->depth;
            checker->instance_index = scope->index;
            checker->instance_origin = scope->origin;
            checker->instance_limited = scope->limited;
            checker->instance_table = scope->table;
            checker->binding = scope->binding;
            core::clear(&checker->bound);
            for (uint32_t index = 0; index < scope->bound.count && !checker->refused; index++)
            {
                if (!core::push(&checker->bound, scope->bound.data[index]))
                {
                    _refused(checker);
                }
            }
            core::destroy(&scope->bound);
        }

        bool _type_instance_entered(_checker_t *checker, symbol_t instance, _instance_scope_t *scope)
        {
            const uint32_t *found = core::find(&checker->instance_places, instance._value);
            if (found == nullptr)
            {
                return false;
            }
            uint32_t place = *found - 1;
            bool inside = checker->binding._value != 0 && checker->instance_index == place && checker->instance_table == nullptr;
            return !inside && _enter_type_instance(checker, place, scope);
        }

        // A type instance's defaults and an enum's cases' values (06, 07, 03 R8), each a node of the walk as a declared
        // type's is, and in its order. Whatever needs one while the module's walk runs has it by need, so an instance
        // only named makes none, and no default is in a cycle the type written out would not be in (AQ540).
        static void _instance_defaults(_checker_t *checker, symbol_t made)
        {
            uint32_t last = _row(checker, made).kind == symbol_kind_t::enumeration ? _payload_end(checker, made) : made._value + 1 + _row(checker, made).field_count;
            for (uint32_t member = made._value + 1; member < last && !checker->refused; member++)
            {
                _resolve_constant(checker, {member});
            }
        }

        void _instances_defaulted(_checker_t *checker)
        {
            // One asked for by another's default is made after it, and met here in its turn.
            for (uint32_t place = 0; place < checker->instances.count && !checker->refused; place++)
            {
                symbol_t made = checker->instances.data[place].function;
                symbol_kind_t kind = _row(checker, made).kind;
                if ((kind == symbol_kind_t::structure || kind == symbol_kind_t::enumeration) && _instance_completed(checker, made))
                {
                    _instance_defaults(checker, made);
                }
            }
        }

        // A type instance's completion's states (AQ472), by its place in `instances`.
        constexpr uint8_t _PENDING = 0;
        constexpr uint8_t _TYPING = 1; // its fields being typed, in its scope
        constexpr uint8_t _TYPED = 2;  // its fields typed: its layout once what they asked for is complete
        constexpr uint8_t _COMPLETE = 3;
        constexpr uint8_t _WAITING = 4; // typed, what its fields reach pushed above it once (AQ475), made next it is met
        // Its layout being made, and after the module's walk its defaults, at its drain's top: complete to every
        // reader, its own layout's first (`_instance_layout` keeps its own state for a record that holds itself).
        constexpr uint8_t _FINISHING = 5;

        // A new instance's completion pushed, its state pending.
        static bool _completion_owed(_checker_t *checker, uint32_t place)
        {
            // The states grown geometrically, one an instance (AQ487: an exact resize at each copied the table each
            // time, quadratic where the allocator moves the block, as sanitize's does).
            uint32_t count = checker->instance_completed.count;
            if ((count <= place && (!core::reserve_grown(&checker->instance_completed, uint64_t{place} + 1) || !core::resize(&checker->instance_completed, place + 1))) ||
                (checker->instances_laid_out && !core::push(&checker->instance_completions, place)))
            {
                _refused(checker);
                return false;
            }
            for (uint32_t at = count; at <= place; at++)
            {
                checker->instance_completed.data[at] = at == place ? _PENDING : _COMPLETE;
            }
            return true;
        }

        // Its fields' types, from the definition with the parameters bound, as an instance's check is (R3): each an
        // instance it asks for pushed above it, not made here.
        static void _type_instance_fields(_checker_t *checker, uint32_t place)
        {
            symbol_t made = checker->instances.data[place].function;
            _instance_scope_t scope = {};
            if (!_enter_type_instance(checker, place, &scope))
            {
                return;
            }
            // Its own fields alone, a struct's after it, an enum's cases' payloads' from their first: an instance
            // made after it, deferred to the drain (AQ472), has its fields after these, typed in its own scope, never
            // in this one (AQ475: the range ran to the table's end, and typed a later instance's field at a parameter
            // this scope does not bind, as resolved).
            const symbol_row_t row = _row(checker, made);
            bool enumeration = row.kind == symbol_kind_t::enumeration;
            uint32_t groups = enumeration ? row.field_count : 1;
            for (uint32_t group = 0; group < groups && !checker->refused; group++)
            {
                const symbol_row_t holder = enumeration ? _row(checker, {made._value + 1 + group}) : row;
                uint32_t first = enumeration ? holder.first_field : made._value + 1;
                for (uint32_t field = first; field < first + holder.field_count && !checker->refused; field++)
                {
                    if (_row(checker, {field}).kind == symbol_kind_t::field && _row(checker, {field}).target._value != 0)
                    {
                        PYCO_SCRIPT_UNUSED(_field_type_walked(checker, {field}));
                    }
                }
            }
            _leave_type_instance(checker, &scope);
        }

        // The instances `made`'s fields reach by value, through structs, payloads, optionals and fixed arrays (never an
        // array's or a map's element, a word in it), not yet complete, each pushed above it on the drain's stack
        // (AQ475): an instance asked for as a type argument is made before the instance that takes it, and so stands
        // below it, where its layout, which `made`'s reads, would wait. One whose fields are being typed is the
        // cycle's (AQ473), passed. Whether any was pushed; false when refused, too.
        static bool _reached_pushed(_checker_t *checker, symbol_t made)
        {
            const type_table_t *types = &checker->model->types;
            core::array_t<uint32_t> pending = {.allocator = checker->allocator};
            core::hash_map_t<uint32_t, bool> met = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            uint32_t floor = checker->instance_completions.count;
            const symbol_row_t &row = _row(checker, made);
            bool kept = core::push(&pending, (row.kind == symbol_kind_t::enumeration ? _enumeration_type(checker, made) : row.type)._value);
            while (kept && pending.count > 0)
            {
                type_t at = {pending.data[--pending.count]};
                if (at._value < BUILT_IN_TYPE_COUNT || at._value >= types->rows.count || core::find(&met, at._value) != nullptr)
                {
                    continue;
                }
                kept = core::insert(&met, at._value, true);
                if (!kept)
                {
                    break;
                }
                const type_row_t &type_row = core::at(&types->rows, at._value);
                const uint32_t *operands = types->operands.data + type_row.first;
                if (type_row.kind == type_kind_t::structure || type_row.kind == type_kind_t::enumeration)
                {
                    symbol_t definition = {operands[0]};
                    // Its place in `instances`, the map's value less 1.
                    const uint32_t *found = core::find(&checker->instance_places, definition._value);
                    uint32_t place = found != nullptr ? *found - 1 : UINT32_MAX;
                    uint8_t state = place < checker->instance_completed.count ? checker->instance_completed.data[place] : _COMPLETE;
                    state = state == _FINISHING ? _COMPLETE : state;
                    if (definition._value != made._value && (state == _PENDING || state == _TYPED))
                    {
                        kept = core::push(&checker->instance_completions, place);
                        continue; // what it reaches, its own drain's
                    }
                    if ((state == _TYPING || state == _WAITING) && definition._value != made._value)
                    {
                        continue; // the cycle's (AQ473), or one by value, containment's
                    }
                    const symbol_row_t &defined = _row(checker, definition);
                    for (uint32_t member = 0; member < defined.field_count && kept; member++)
                    {
                        const symbol_row_t &named = _row(checker, {definition._value + 1 + member});
                        kept = type_row.kind == type_kind_t::enumeration || core::push(&pending, named.type._value);
                        for (uint32_t field = 0; type_row.kind == type_kind_t::enumeration && field < named.field_count && kept; field++)
                        {
                            kept = core::push(&pending, _row(checker, {named.first_field + field}).type._value);
                        }
                    }
                }
                else if (type_row.kind == type_kind_t::optional || type_row.kind == type_kind_t::fixed || type_row.kind == type_kind_t::result || type_row.kind == type_kind_t::results)
                {
                    // By value: an optional's value, a fixed array's element (then its count), a result's.
                    for (uint32_t operand = 0; operand < (type_row.kind == type_kind_t::fixed ? 1 : type_row.count) && kept; operand++)
                    {
                        kept = core::push(&pending, operands[operand]);
                    }
                }
                else if (type_row.kind == type_kind_t::distinct)
                {
                    kept = core::push(&pending, operands[1]);
                }
            }
            core::destroy(&pending);
            core::destroy(&met);
            if (!kept)
            {
                _refused(checker);
            }
            return checker->instance_completions.count > floor;
        }

        // The completions above `floor` made, in post-order, on this stack rather than the compiler's (AQ472, K3): the
        // top's fields typed, which may push more above it; then, with what its fields reach by value complete (pushed
        // above it first when one stands below, AQ475), its layout. A place met complete, pushed twice by a need, is
        // passed. Its defaults are the module's walk's while it runs (AQ540); after it, every value they are made of
        // is known, and they are made here.
        static void _drain_completions(_checker_t *checker, uint32_t floor)
        {
            checker->instance_draining++;
            while (checker->instance_completions.count > floor && !checker->refused)
            {
                uint32_t place = checker->instance_completions.data[checker->instance_completions.count - 1];
                uint8_t &state = checker->instance_completed.data[place];
                if (state == _COMPLETE || state == _FINISHING)
                {
                    checker->instance_completions.count--; // met again, its own making further down
                }
                else if (state == _PENDING)
                {
                    checker->instance_completed.data[place] = _TYPING;
                    _type_instance_fields(checker, place);
                    checker->instance_completed.data[place] = _TYPED;
                }
                else
                {
                    PYCO_SCRIPT_ASSERT(state == _TYPED || state == _WAITING, "an instance being typed is never the top of its own drain");
                    symbol_t made = checker->instances.data[place].function;
                    if (state == _TYPED)
                    {
                        // What its layout reads, made first, once: met again, it is made whatever came back (a cycle by
                        // value is containment's error).
                        checker->instance_completed.data[place] = _WAITING;
                        if (_reached_pushed(checker, made))
                        {
                            continue;
                        }
                    }
                    checker->instance_completed.data[place] = _FINISHING;
                    if (checker->cases_resolved)
                    {
                        _instance_defaults(checker, made);
                    }
                    _lay_out_instance(checker, made);
                    checker->instance_completed.data[place] = _COMPLETE;
                    checker->instance_completions.count--;
                }
            }
            checker->instance_draining--;
        }

        void _instances_typed(_checker_t *checker)
        {
            // One a field of another names is made after it, and met here in its turn.
            for (uint32_t place = 0; place < checker->instance_completed.count && !checker->refused; place++)
            {
                if (checker->instance_completed.data[place] == _PENDING)
                {
                    PYCO_SCRIPT_UNUSED(_instance_completed(checker, checker->instances.data[place].function));
                }
            }
        }

        bool _type_instance_made(_checker_t *checker, symbol_t generic, core::view_t<const type_t> arguments)
        {
            uint32_t last = 0;
            return _instance_found(checker, generic, arguments, _instance_hash(generic, arguments), &last) != 0;
        }

        bool _type_instance(_checker_t *checker, source::range_t asked, symbol_t generic, core::view_t<const type_t> arguments, type_t *type)
        {
            *type = TYPE_ERROR;
            if (_row(checker, generic).flags & SYMBOL_ERRONEOUS)
            {
                return false;
            }
            uint64_t hash = _instance_hash(generic, arguments);
            uint32_t last = 0;
            uint32_t found = _instance_found(checker, generic, arguments, hash, &last);
            if (found != 0)
            {
                symbol_t instance = checker->instances.data[found - 1].function;
                *type = _row(checker, instance).kind == symbol_kind_t::enumeration ? _enumeration_type(checker, instance) : _row(checker, instance).type;
                return !same(*type, TYPE_ERROR);
            }
            symbol_t own = _own_instance_of(checker, generic);
            if (own._value == 0)
            {
                return false;
            }
            uint32_t depth = 0;
            source::range_t origin = {};
            if (!_instance_admitted(checker, asked, generic, arguments, &depth, &origin))
            {
                // A type that asks for itself at an ever larger type can have no instance at all: its generic is in
                // error from here, so every later use of it is quiet (R12's E9923 reported once).
                _row(checker, generic).flags |= checker->instance_depth + 1 > INSTANCE_DEPTH_MAXIMUM ? SYMBOL_ERRONEOUS : 0u;
                return false;
            }
            const symbol_row_t own_row = _row(checker, own);
            symbol_t made = {0};
            if (!_type_instance_row(checker, generic, own_row.kind, arguments, &made))
            {
                return false;
            }
            // Its fields, or its cases and then their payloads' fields, right after it as the own instance's are.
            uint32_t members = own_row.field_count;
            for (uint32_t index = 0; index < members && !checker->refused; index++)
            {
                PYCO_SCRIPT_UNUSED(_copied_field(checker, {own._value + 1 + index}, made, made));
            }
            _row(checker, made).field_count = members;
            if (own_row.kind == symbol_kind_t::enumeration)
            {
                _row(checker, made).first_field = checker->model->symbols.count;
                for (uint32_t index = 0; index < members && !checker->refused; index++)
                {
                    const symbol_row_t from = _row(checker, {own._value + 1 + index});
                    uint32_t first = checker->model->symbols.count;
                    for (uint32_t field = from.first_field; field < from.first_field + from.field_count && !checker->refused; field++)
                    {
                        PYCO_SCRIPT_UNUSED(_copied_field(checker, {field}, {made._value + 1 + index}, {0}));
                    }
                    symbol_row_t &copied = _row(checker, {made._value + 1 + index});
                    copied.first_field = first;
                    copied.field_count = from.field_count;
                }
            }
            if (checker->refused || !_instance_recorded(checker, generic, made, arguments, depth, asked, origin, hash, last) || !core::insert(&checker->instance_places, made._value, checker->instances.count))
            {
                _refused(checker);
                return false;
            }
            uint32_t place = checker->instances.count - 1;
            type_t made_type = own_row.kind == symbol_kind_t::enumeration ? _enumeration_type(checker, made) : _row(checker, made).type;
            // Its completion owed (AQ472). Before the records are laid out it is only named, as a struct written out
            // is: its members' types are nodes of the walk like any struct's, each resolved by whoever reads it, and
            // all of them at the end of the fields' phase (`_instances_typed`). Completed where it was named, a length
            // in a field of it that read what named it was a cycle, which the type written out is none of (AQ540).
            // After, it is made now when no drain is open, else by the open one, in post-order, so the instances its
            // fields ask for are complete before its layout, and no chain of them nests.
            if (!_completion_owed(checker, place))
            {
                return false;
            }
            if (checker->instances_laid_out && (checker->instance_draining == 0 || !checker->deferring_instances))
            {
                // Made now, its chain on the drain's stack: no drain open, or a reader outside an instance's field's
                // type, which reads what it asked for at once (condition a).
                _drain_completions(checker, checker->instance_completions.count - 1);
            }
            *type = made_type;
            return !same(made_type, TYPE_ERROR);
        }

        bool _instance_completed(_checker_t *checker, symbol_t instance)
        {
            // Its place in `instances`, the map's value less 1 (AQ475: read as the place itself, the next instance's
            // state was read).
            const uint32_t *found = core::find(&checker->instance_places, instance._value);
            if (found == nullptr || *found - 1 >= checker->instance_completed.count)
            {
                return true; // no type instance of a generic, or one complete before any drain kept a state
            }
            uint32_t place = *found - 1;
            uint8_t state = checker->instance_completed.data[place];
            if (state == _COMPLETE || state == _FINISHING)
            {
                return true;
            }
            if (!checker->instances_laid_out)
            {
                // Its members' types, all there is of it yet, each a node of the walk: one still being visited is in
                // the cycle of whoever asks, which that node's edge makes, as a struct's written out is.
                _type_instance_fields(checker, place);
                checker->instance_completed.data[place] = _COMPLETE;
                return !checker->refused;
            }
            if (state == _TYPING || state == _WAITING)
            {
                return false; // its own fields being typed, or it waiting on what it reaches, further down: a cycle's
            }
            // A drain of its own from it (condition d): what its completion asks for is pushed above it and made first.
            uint32_t floor = checker->instance_completions.count;
            if (!core::push(&checker->instance_completions, place))
            {
                _refused(checker);
                return false;
            }
            _drain_completions(checker, floor);
            return checker->instance_completed.data[place] == _COMPLETE;
        }

        bool _instances_completed(_checker_t *checker, type_t type)
        {
            const type_table_t *types = &checker->model->types;
            core::array_t<uint32_t> pending = {.allocator = checker->allocator};
            core::hash_map_t<uint32_t, bool> met = {.allocator = checker->allocator, .seed = checker->options->map_seed};
            bool completed = true;
            bool kept = core::push(&pending, type._value);
            while (kept && completed && pending.count > 0)
            {
                type_t at = {pending.data[--pending.count]};
                if (at._value < BUILT_IN_TYPE_COUNT || at._value >= types->rows.count || core::find(&met, at._value) != nullptr)
                {
                    continue;
                }
                kept = core::insert(&met, at._value, true);
                if (!kept)
                {
                    break;
                }
                const type_row_t row = core::at(&types->rows, at._value); // copied: completing an instance interns types
                const uint32_t *operands = types->operands.data + row.first;
                if (row.kind == type_kind_t::structure || row.kind == type_kind_t::enumeration)
                {
                    // An instance completed by need (condition a), then what its fields' and payloads' types reach.
                    symbol_t definition = {operands[0]};
                    completed = _instance_completed(checker, definition);
                    const symbol_row_t &defined = _row(checker, definition);
                    for (uint32_t member = 0; member < defined.field_count && completed && kept; member++)
                    {
                        const symbol_row_t &named = _row(checker, {definition._value + 1 + member});
                        kept = core::push(&pending, named.type._value);
                        for (uint32_t field = 0; row.kind == type_kind_t::enumeration && field < named.field_count && kept; field++)
                        {
                            kept = core::push(&pending, _row(checker, {named.first_field + field}).type._value);
                        }
                    }
                }
                else if (row.kind == type_kind_t::fixed || row.kind == type_kind_t::vector)
                {
                    // Its element or component alone: operand 1 is a count, never a type (AQ484: read as one, a count
                    // that was some instance's type number answered "not complete", and a constraint passed quietly).
                    kept = core::push(&pending, operands[0]);
                }
                else if (row.kind != type_kind_t::signature && row.kind != type_kind_t::interface && row.kind != type_kind_t::parameter && row.kind != type_kind_t::distinct)
                {
                    // An optional, a result, several results, an array, a map, a span: each operand a type.
                    for (uint32_t operand = 0; operand < row.count && kept; operand++)
                    {
                        kept = core::push(&pending, operands[operand]);
                    }
                }
                else if (row.kind == type_kind_t::distinct)
                {
                    kept = core::push(&pending, operands[1]);
                }
            }
            core::destroy(&pending);
            core::destroy(&met);
            if (!kept)
            {
                _refused(checker);
            }
            return kept && completed;
        }

        symbol_t _instance_member(_checker_t *checker, type_t type, symbol_t member, source::range_t asked)
        {
            const type_table_t *types = &checker->model->types;
            if (member._value == 0 || _row(checker, member).kind != symbol_kind_t::method || !(_row(checker, member).flags & SYMBOL_GENERIC))
            {
                return member;
            }
            symbol_t record = is_enumeration(types, type) ? symbol_t{enumeration_symbol(types, type)} : is_structure(types, type) ? symbol_t{structure_symbol(types, type)} : symbol_t{0};
            core::view_t<const type_t> arguments = record._value != 0 ? _instance_arguments(checker, record) : core::view_t<const type_t>{};
            if (arguments.count == 0)
            {
                return member;
            }
            // Its instance is made from the generic method's signature, made by need as any (006/04 R17, AQ474): read
            // in a field's type, the signatures' phase is still to come. One in the cycle being checked is given back
            // as it is, its E0210 the report.
            if (!_signature_needed(checker, member))
            {
                return member;
            }
            arguments = _instance_arguments(checker, record); // read again: the need may have moved the run
            // Copied: the instance's record moves the run they are in.
            core::array_t<type_t> held = {.allocator = checker->allocator};
            symbol_t instance = {0};
            bool copied = _copied(&held, arguments);
            if (!copied)
            {
                _refused(checker);
            }
            bool made = copied && _instance_of(checker, asked, member, {.data = held.data, .count = held.count}, &instance);
            core::destroy(&held);
            return made ? instance : symbol_t{0};
        }

        void _instance_limit(_checker_t *checker, symbol_t instance, code_t code)
        {
            const uint32_t *place = core::find(&checker->instance_places, instance._value);
            if (place == nullptr)
            {
                return;
            }
            const _instance_t &made = checker->instances.data[*place - 1];
            diagnostics::list_t *list = checker->reported ? checker->reported : checker->diagnostics;
            diagnostics::report(list, code, made.asked);
            core::string_builder_t *note = _scratch(checker);
            bool written = core::append(note, core::text("the instance `")) && append_type_name(note, &checker->model->types, _row(checker, instance).type) &&
                           core::append(note, core::text(code == code_t::e9918 ? "` nests more than 64 deep" : "` reaches 2^31 bytes"));
            if (!written)
            {
                _refused(checker);
                return;
            }
            diagnostics::note(list, core::view(note));
            checker->instance_limited = checker->reported != nullptr || checker->instance_limited;
            if (!core::push(&checker->limits_passed, made.asked))
            {
                _refused(checker);
            }
        }

        void _limit_passed(_checker_t *checker, code_t code, source::range_t range, core::string_view_t argument, core::string_view_t what)
        {
            if (checker->reported == nullptr)
            {
                PYCO_SCRIPT_UNUSED(argument.length > 0 ? diagnostics::report(checker->diagnostics, code, range, argument) : diagnostics::report(checker->diagnostics, code, range));
                return;
            }
            if (checker->instance_limited)
            {
                return; // one report an instance, at its first (AQ453)
            }
            checker->instance_limited = true;
            const _instance_t &instance = checker->instances.data[checker->instance_index];
            PYCO_SCRIPT_UNUSED(argument.length > 0 ? diagnostics::report(checker->reported, code, instance.asked, argument) : diagnostics::report(checker->reported, code, instance.asked));
            core::string_builder_t *note = _scratch(checker);
            bool written = core::append(note, core::text("in its instance `")) &&
                           _append_instance_name(checker, note, instance.generic, {.data = checker->instance_arguments.data + instance.first_argument, .count = _row(checker, instance.generic).field_count}, false) &&
                           core::append(note, core::text("`, ")) && core::append(note, what);
            if (!written)
            {
                _refused(checker);
                return;
            }
            diagnostics::note(checker->reported, core::view(note));
        }

        // E1404 with no fix: an operation no constraint gives (a conversion, `!`, a text form of a function value).
        void _no_constraint_allows(_checker_t *checker, source::range_t range, const char *why)
        {
            diagnostics::report(checker->diagnostics, code_t::e1404, range);
            diagnostics::note(checker->diagnostics, core::text(why));
        }
    } // namespace semantic
} // namespace pyco_script
