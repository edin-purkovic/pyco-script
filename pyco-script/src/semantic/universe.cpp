// semantic/universe.cpp - the universe scope (docs/language 02 "The universe scope"): the built-in names every module
// sees, as symbols, in the table's order, so their ids come first and are the same in every compilation.
//
// **The names M3 does not support are symbols too** (04 R2), whose use ends `unsupported` with their feature, so the
// shadowing ban sees every one of them now: a script can't declare `vec3` today either.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        struct _universe_row_t
        {
            const char *spelling;
            symbol_kind_t kind;
            type_t type;         // a type's
            built_in_t built_in; // a function's
            feature_t feature;   // an unsupported name's, or a type's not yet built below the checker
            uint32_t flags;      // SYMBOL_TYPE for a type
        };

        static const _universe_row_t UNIVERSE[] = {
#define PYCO_SCRIPT_UNIVERSE(name, kind, type, built_in, flags) {#name, symbol_kind_t::kind, type, built_in_t::built_in, feature_t::none, flags},
#include "../syntax/universe.inc"
#undef PYCO_SCRIPT_UNIVERSE
        };

        // `math`'s names (math.inc): each function a built-in function, each constant an untyped float, every one
        // exported, so a qualified import reaches it and a selective one lists it (09 Q1).
        struct _math_row_t
        {
            const char *spelling;
            built_in_t built_in; // a function's; none for a constant
            uint32_t float32_bits;
            uint64_t float64_bits;
        };

        static const _math_row_t MATH[] = {
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) {#name, built_in_t::math_##name, 0, 0},
#define PYCO_SCRIPT_MATH_CONSTANT(name, single, double) {#name, built_in_t::none, single, double},
#include "math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
        };

        bool _build_math(_checker_t *checker, uint32_t module)
        {
            core::hash_map_t<core::name_t, symbol_t> *names = &core::at(&checker->scopes, module).names;
            if (!core::reserve(names, PYCO_SCRIPT_COUNT_OF(MATH)))
            {
                return false;
            }
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MATH); index++)
            {
                const _math_row_t &row = MATH[index];
                core::name_t name = {};
                if (!core::intern(checker->interner, core::text(row.spelling), &name))
                {
                    return false;
                }
                symbol_row_t made = {.kind = symbol_kind_t::built_in_function, .name = name, .type = TYPE_NONE, .built_in = row.built_in, .flags = SYMBOL_EXPORTED};
                if (row.built_in == built_in_t::none)
                {
                    value_t value = _float_value(checker, core::float32_of(row.float32_bits), core::float64_of(row.float64_bits), {});
                    if (value._value == 0)
                    {
                        return false;
                    }
                    made = {.kind = symbol_kind_t::constant, .name = name, .type = TYPE_UNTYPED_FLOAT, .value = value, .flags = SYMBOL_EXPORTED};
                }
                symbol_t symbol = _add_symbol(checker, made);
                if (symbol._value == 0 || !core::insert(names, name, symbol))
                {
                    return false;
                }
                // A constant's value is given, never resolved from a definition it has not.
                core::at(&checker->declared, symbol._value).state = _resolution_state_t::resolved;
            }
            return true;
        }

        // `strings`' functions (strings.inc): each a built-in function, every one exported (10 R3).
        static const char *const STRINGS[] = {
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) #name,
#include "strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
        };

        bool _build_strings(_checker_t *checker, uint32_t module)
        {
            core::hash_map_t<core::name_t, symbol_t> *names = &core::at(&checker->scopes, module).names;
            if (!core::reserve(names, PYCO_SCRIPT_COUNT_OF(STRINGS)))
            {
                return false;
            }
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(STRINGS); index++)
            {
                core::name_t name = {};
                if (!core::intern(checker->interner, core::text(STRINGS[index]), &name))
                {
                    return false;
                }
                built_in_t built_in = static_cast<built_in_t>(static_cast<uint32_t>(built_in_t::strings_parse_int) + index);
                symbol_t symbol = _add_symbol(checker, {.kind = symbol_kind_t::built_in_function, .name = name, .type = TYPE_NONE, .built_in = built_in, .flags = SYMBOL_EXPORTED});
                if (symbol._value == 0 || !core::insert(names, name, symbol))
                {
                    return false;
                }
                _declared_t &declared = core::at(&checker->declared, symbol._value);
                declared.state = _resolution_state_t::resolved; // a built-in function, resolved from no definition
            }
            return true;
        }

        core::string_view_t built_in_name(built_in_t built_in)
        {
            for (const _universe_row_t &row : UNIVERSE)
            {
                if (row.built_in == built_in && row.kind == symbol_kind_t::built_in_function)
                {
                    return core::text(row.spelling);
                }
            }
            for (const _math_row_t &row : MATH)
            {
                if (row.built_in == built_in && built_in != built_in_t::none)
                {
                    return core::text(row.spelling);
                }
            }
            if (is_strings_function(built_in))
            {
                return core::text(STRINGS[static_cast<uint32_t>(built_in) - static_cast<uint32_t>(built_in_t::strings_parse_int)]);
            }
            return {};
        }

        bool _build_universe(_checker_t *checker)
        {
            checker->universe.allocator = checker->allocator;
            if (!core::reserve(&checker->universe, PYCO_SCRIPT_COUNT_OF(UNIVERSE)))
            {
                return false;
            }
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(UNIVERSE); index++)
            {
                const _universe_row_t &row = UNIVERSE[index];
                core::name_t name = {};
                if (!core::intern(checker->interner, core::text(row.spelling), &name))
                {
                    return false;
                }
                // A constraint's bit by its place among the seven, in CONSTRAINT_*'s order.
                static const char *const CONSTRAINTS[] = {"comparable", "ordered", "numeric", "integer", "hashable", "defaulted", "printable"};
                static_assert(PYCO_SCRIPT_COUNT_OF(CONSTRAINTS) == CONSTRAINT_COUNT, "a name for each constraint (AQ470's class)");
                uint32_t constraints = 0;
                for (uint32_t bit = 0; bit < CONSTRAINT_COUNT && row.kind == symbol_kind_t::constraint; bit++)
                {
                    constraints = core::equal(core::text(row.spelling), core::text(CONSTRAINTS[bit])) ? (1u << bit) : constraints;
                }
                PYCO_SCRIPT_ASSERT(row.kind != symbol_kind_t::constraint || constraints != 0, "a constraint's bit by its name");
                symbol_t symbol = _add_symbol(checker, {.kind = row.kind, .name = name, .type = row.type, .built_in = row.built_in, .feature = row.feature, .flags = row.flags, .constraints = constraints});
                if (symbol._value == 0 || !core::insert(&checker->universe, name, symbol))
                {
                    return false;
                }
            }
            return true;
        }
    } // namespace semantic
} // namespace pyco_script
