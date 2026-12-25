// semantic/types.cpp - the type table (semantic.h, plans/003 04 R1): every type of a compilation interned once, so a
// type is a handle and two types are the same exactly when their handles are. The built-ins sit at fixed handles; a
// composite type is a row of operands, found again through a hash of its kind and operands. The hash map is only ever
// looked up, never iterated, so the handles follow first-use order (V13).

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        // The structural hash of a row: its kind and its operands.
        static uint64_t _row_hash(type_kind_t kind, core::view_t<const uint32_t> operands)
        {
            uint64_t hash = core::mix64(static_cast<uint64_t>(kind) + 1);
            for (uint32_t index = 0; index < operands.count; index++)
            {
                hash = core::mix64(hash ^ (static_cast<uint64_t>(operands.data[index]) + 0x9E3779B97F4A7C15ull * (index + 1)));
            }
            return hash;
        }

        // The row of `kind` with these operands: the one already there, or a new one.
        // The type of `kind` and `operands` interned already, or 0.
        static uint32_t _found(const type_table_t *table, type_kind_t kind, core::view_t<const uint32_t> operands)
        {
            const uint32_t *last = core::find(&table->_by_hash, _row_hash(kind, operands));
            for (uint32_t candidate = last ? *last : 0; candidate != 0; candidate = core::at(&table->_same_hash, candidate))
            {
                const type_row_t &row = core::at(&table->rows, candidate);
                bool equal = row.kind == kind && row.count == operands.count;
                for (uint32_t index = 0; index < operands.count && equal; index++)
                {
                    equal = core::at(&table->operands, row.first + index) == operands.data[index];
                }
                if (equal)
                {
                    return candidate;
                }
            }
            return 0;
        }

        // Whether a row's operand `index` of `count` is a type's handle, not a symbol, a mode or a length.
        static bool _type_operand(type_kind_t kind, uint32_t index, uint32_t count)
        {
            switch (kind)
            {
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::map:
            case type_kind_t::span:
            case type_kind_t::results:
                return true;
            case type_kind_t::fixed:
                return index == 0;
            case type_kind_t::distinct:
                return index == 1;
            // A generic type's instance (plans/006-abstraction 03 R8): its type arguments after its symbol, and an
            // enum's after its underlying type too, so one whose arguments mention a parameter mentions it.
            case type_kind_t::structure:
                return index >= 1;
            case type_kind_t::enumeration:
                return index >= 2;
            case type_kind_t::signature:
                return index % 2 == 0 || index + 1 == count;
            default:
                return false;
            }
        }

        // The levels a type adds by itself, an optional's two, a fixed array's one, over the most of what it holds by
        // value, its operands' own (E9918, as `_type_layout` counts them): a struct's or an enum's are its fields',
        // which no row holds, so they count none here. Known with no record laid out.
        static uint8_t _levels(const type_table_t *table, type_kind_t kind, core::view_t<const uint32_t> operands)
        {
            uint32_t added = 0;
            uint32_t held = 0; // the operands held by value
            switch (kind)
            {
            case type_kind_t::optional:
            case type_kind_t::result:
                added = 2;
                held = operands.count;
                break;
            case type_kind_t::results:
                held = operands.count;
                break;
            case type_kind_t::fixed:
                added = 1;
                held = 1;
                break;
            case type_kind_t::distinct:
                return operands.data[1] < table->rows.count ? core::at(&table->rows, operands.data[1]).levels : uint8_t{0};
            case type_kind_t::array:
            case type_kind_t::map:
            case type_kind_t::interface:
                added = 1; // a word or two, what it holds elsewhere
                break;
            default:
                return 0;
            }
            uint32_t most = 0;
            for (uint32_t index = 0; index < held; index++)
            {
                uint32_t levels = operands.data[index] < table->rows.count ? core::at(&table->rows, operands.data[index]).levels : 0u;
                most = levels > most ? levels : most;
            }
            return most + added > UINT8_MAX ? uint8_t{UINT8_MAX} : static_cast<uint8_t>(most + added);
        }

        uint32_t levels_of(const type_table_t *table, type_t type)
        {
            return type._value < table->rows.count ? core::at(&table->rows, type._value).levels : 0u;
        }

        static bool _intern(type_table_t *table, type_kind_t kind, core::view_t<const uint32_t> operands, type_t *type)
        {
            uint64_t hash = _row_hash(kind, operands);
            const uint32_t *last = core::find(&table->_by_hash, hash);
            // Read now: inserting below may move the map's entries.
            uint32_t previous = last ? *last : 0;
            for (uint32_t candidate = previous; candidate != 0; candidate = core::at(&table->_same_hash, candidate))
            {
                const type_row_t &row = core::at(&table->rows, candidate);
                if (row.kind != kind || row.count != operands.count)
                {
                    continue;
                }
                bool equal = true;
                for (uint32_t index = 0; index < operands.count && equal; index++)
                {
                    equal = core::at(&table->operands, row.first + index) == operands.data[index];
                }
                if (equal)
                {
                    *type = {candidate};
                    return true;
                }
            }
            uint32_t handle = table->rows.count;
            uint32_t first = table->operands.count;
            // Grown as push grows, so a program of many types interns them in linear time.
            if (!core::reserve_grown(&table->operands, uint64_t{first} + operands.count) || !core::reserve_each(uint64_t{handle} + 1, &table->rows, &table->_same_hash) || !core::insert(&table->_by_hash, hash, handle))
            {
                return false;
            }
            for (uint32_t index = 0; index < operands.count; index++)
            {
                if (!core::push(&table->operands, operands.data[index]))
                {
                    return false; // reserved above, so never
                }
            }
            // Every operand is an earlier row, so whether this one mentions a parameter is a look at each (03 R2).
            bool mentions = kind == type_kind_t::parameter;
            for (uint32_t index = 0; index < operands.count && !mentions; index++)
            {
                mentions = _type_operand(kind, index, operands.count) && operands.data[index] < handle && core::at(&table->rows, operands.data[index]).mentions;
            }
            uint8_t levels = _levels(table, kind, operands);
            if (!core::push(&table->rows, {.kind = kind, .first = first, .count = operands.count, .mentions = mentions, .levels = levels}) || !core::push(&table->_same_hash, previous))
            {
                return false; // reserved above, so never
            }
            *type = {handle};
            return true;
        }

        // Operands are built in a small buffer, then grown on the heap only for a signature longer than it.
        constexpr uint32_t _INLINE_OPERANDS = 32;

        bool intern_signature(type_table_t *table, core::view_t<const type_t> parameters, core::view_t<const parameter_mode_t> modes, type_t result, type_t *signature)
        {
            PYCO_SCRIPT_ASSERT(parameters.count == modes.count, "a mode for each parameter");
            uint32_t inline_operands[_INLINE_OPERANDS];
            core::array_t<uint32_t> grown = {.allocator = table->allocator};
            uint32_t needed = parameters.count * 2 + 1;
            uint32_t *operands = inline_operands;
            if (needed > _INLINE_OPERANDS)
            {
                if (!core::resize(&grown, needed))
                {
                    return false;
                }
                operands = grown.data;
            }
            for (uint32_t index = 0; index < parameters.count; index++)
            {
                operands[index * 2] = parameters.data[index]._value;
                operands[index * 2 + 1] = static_cast<uint32_t>(modes.data[index]);
            }
            operands[needed - 1] = result._value;
            bool interned = _intern(table, type_kind_t::signature, {.data = operands, .count = needed}, signature);
            core::destroy(&grown);
            return interned;
        }

        bool intern_results(type_table_t *table, core::view_t<const type_t> types, type_t *results)
        {
            static_assert(sizeof(type_t) == sizeof(uint32_t), "a type's operands are its handles");
            core::view_t<const uint32_t> operands = {.data = reinterpret_cast<const uint32_t *>(types.data), .count = types.count};
            return _intern(table, type_kind_t::results, operands, results);
        }

        // A nominal type and its name by its row, the rows before it with none. The name's room is taken first, so a
        // refusal leaves no nominal type without one: the check goes on to its phase's end, and writes it (AQ588).
        static bool _intern_named(type_table_t *table, type_kind_t kind, core::view_t<const uint32_t> operands, core::string_view_t name, type_t *type)
        {
            if (!core::reserve_grown(&table->names, uint64_t{table->rows.count} + 1) || !_intern(table, kind, operands, type))
            {
                return false;
            }
            while (table->names.count < table->rows.count)
            {
                if (!core::push(&table->names, core::string_view_t{}))
                {
                    return false; // reserved above, so never
                }
            }
            core::at(&table->names, type->_value) = name;
            return true;
        }

        bool intern_structure(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *structure)
        {
            return _intern_named(table, type_kind_t::structure, {.data = &symbol, .count = 1}, name, structure);
        }

        // An instance's operands: its symbol, an enum's underlying type, then its type arguments. Its symbol alone
        // makes it nominal, as any struct's and enum's does; the arguments are there for `mentions` (03 R8).
        static bool _intern_instance(type_table_t *table, type_kind_t kind, uint32_t symbol, type_t underlying, core::view_t<const type_t> arguments, core::string_view_t name, type_t *type)
        {
            uint32_t inline_operands[_INLINE_OPERANDS];
            core::array_t<uint32_t> grown = {.allocator = table->allocator};
            uint32_t first = kind == type_kind_t::enumeration ? 2 : 1;
            uint32_t needed = first + arguments.count;
            uint32_t *operands = inline_operands;
            if (needed > _INLINE_OPERANDS)
            {
                if (!core::resize(&grown, needed))
                {
                    return false;
                }
                operands = grown.data;
            }
            operands[0] = symbol;
            operands[1] = underlying._value; // overwritten by the first argument for a struct
            for (uint32_t index = 0; index < arguments.count; index++)
            {
                operands[first + index] = arguments.data[index]._value;
            }
            bool interned = _intern_named(table, kind, {.data = operands, .count = needed}, name, type);
            core::destroy(&grown);
            return interned;
        }

        bool intern_structure_instance(type_table_t *table, uint32_t symbol, core::view_t<const type_t> arguments, core::string_view_t name, type_t *structure)
        {
            return _intern_instance(table, type_kind_t::structure, symbol, TYPE_NONE, arguments, name, structure);
        }

        bool intern_enumeration_instance(type_table_t *table, uint32_t symbol, type_t underlying, core::view_t<const type_t> arguments, core::string_view_t name, type_t *enumeration)
        {
            return _intern_instance(table, type_kind_t::enumeration, symbol, underlying, arguments, name, enumeration);
        }

        bool intern_distinct(type_table_t *table, uint32_t symbol, type_t base, core::string_view_t name, type_t *distinct)
        {
            const uint32_t operands[] = {symbol, base._value};
            return _intern_named(table, type_kind_t::distinct, {.data = operands, .count = 2}, name, distinct);
        }

        bool intern_interface(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *interface_type)
        {
            return _intern_named(table, type_kind_t::interface, {.data = &symbol, .count = 1}, name, interface_type);
        }

        bool intern_parameter(type_table_t *table, uint32_t symbol, core::string_view_t name, type_t *parameter)
        {
            return _intern_named(table, type_kind_t::parameter, {.data = &symbol, .count = 1}, name, parameter);
        }

        bool intern_enumeration(type_table_t *table, uint32_t symbol, type_t underlying, core::string_view_t name, type_t *enumeration)
        {
            const uint32_t operands[] = {symbol, underlying._value};
            return _intern_named(table, type_kind_t::enumeration, {.data = operands, .count = 2}, name, enumeration);
        }

        bool intern_optional(type_table_t *table, type_t value, type_t *optional)
        {
            const uint32_t operands[] = {value._value};
            return _intern(table, type_kind_t::optional, {.data = operands, .count = 1}, optional);
        }

        bool intern_result(type_table_t *table, type_t success, type_t error, type_t *result)
        {
            const uint32_t operands[] = {success._value, error._value};
            return _intern(table, type_kind_t::result, {.data = operands, .count = 2}, result);
        }

        bool intern_array(type_table_t *table, type_t element, type_t *array)
        {
            const uint32_t operands[] = {element._value};
            return _intern(table, type_kind_t::array, {.data = operands, .count = 1}, array);
        }

        bool intern_span(type_table_t *table, type_t element, type_t *span)
        {
            const uint32_t operands[] = {element._value};
            return _intern(table, type_kind_t::span, {.data = operands, .count = 1}, span);
        }

        bool find_optional(const type_table_t *table, type_t value, type_t *optional)
        {
            const uint32_t operands[] = {value._value};
            *optional = {_found(table, type_kind_t::optional, {.data = operands, .count = 1})};
            return optional->_value != 0;
        }

        bool find_array(const type_table_t *table, type_t element, type_t *array)
        {
            const uint32_t operands[] = {element._value};
            *array = {_found(table, type_kind_t::array, {.data = operands, .count = 1})};
            return array->_value != 0;
        }

        bool intern_fixed(type_table_t *table, type_t element, uint32_t length, type_t *fixed)
        {
            const uint32_t operands[] = {element._value, length};
            return _intern(table, type_kind_t::fixed, {.data = operands, .count = 2}, fixed);
        }

        bool intern_map(type_table_t *table, type_t key, type_t value, type_t *map)
        {
            const uint32_t operands[] = {key._value, value._value};
            return _intern(table, type_kind_t::map, {.data = operands, .count = 2}, map);
        }

        bool find_map(const type_table_t *table, type_t key, type_t value, type_t *map)
        {
            const uint32_t operands[] = {key._value, value._value};
            *map = {_found(table, type_kind_t::map, {.data = operands, .count = 2})};
            return map->_value != 0;
        }

        type_kind_t kind_of(const type_table_t *table, type_t type)
        {
            return core::at(&table->rows, type._value).kind;
        }

        static uint32_t _operand(const type_table_t *table, type_t type, uint32_t index)
        {
            const type_row_t &row = core::at(&table->rows, type._value);
            PYCO_SCRIPT_ASSERT(index < row.count, "an operand of the type");
            return core::at(&table->operands, row.first + index);
        }

        bool add_built_in_types(type_table_t *table)
        {
            PYCO_SCRIPT_ASSERT(table->rows.count == 0, "the built-ins come first, at their fixed handles");
            table->rows.allocator = table->allocator;
            table->operands.allocator = table->allocator;
            table->_by_hash.allocator = table->allocator;
            table->_same_hash.allocator = table->allocator;
            table->names.allocator = table->allocator;
            if (!core::reserve(&table->rows, BUILT_IN_TYPE_COUNT) || !core::reserve(&table->_same_hash, BUILT_IN_TYPE_COUNT))
            {
                return false;
            }
            for (uint32_t kind = 0; kind < BUILT_IN_TYPE_COUNT; kind++)
            {
                if (!core::push(&table->rows, {.kind = static_cast<type_kind_t>(kind), .first = 0, .count = 0, .mentions = false, .levels = 0}) || !core::push(&table->_same_hash, 0u))
                {
                    return false; // reserved above, so never
                }
            }
            // The vectors at their fixed handles (005/08 R2), interned so a vector is found by its operands like any
            // type.
            for (uint32_t index = 0; index < 6; index++)
            {
                const uint32_t operands[] = {index < 3 ? TYPE_FLOAT32._value : TYPE_INT32._value, 2 + index % 3};
                type_t vector = {};
                if (!_intern(table, type_kind_t::vector, {.data = operands, .count = 2}, &vector))
                {
                    return false;
                }
                PYCO_SCRIPT_ASSERT(vector._value == TYPE_VEC2._value + index, "the vectors at their fixed handles");
            }
            // `quat`, `mat3` and `mat4` after them (005/08-2).
            type_t quaternion = {};
            if (!_intern(table, type_kind_t::quaternion, {.data = nullptr, .count = 0}, &quaternion))
            {
                return false;
            }
            PYCO_SCRIPT_ASSERT(quaternion._value == TYPE_QUAT._value, "`quat` at its fixed handle");
            for (uint32_t count = 3; count <= 4; count++)
            {
                const uint32_t operands[] = {count};
                type_t matrix = {};
                if (!_intern(table, type_kind_t::matrix, {.data = operands, .count = 1}, &matrix))
                {
                    return false;
                }
                PYCO_SCRIPT_ASSERT(matrix._value == TYPE_MAT3._value + count - 3, "the matrices at their fixed handles");
            }
            return true;
        }

        type_t vector_of(type_t component, uint32_t count)
        {
            PYCO_SCRIPT_ASSERT(count >= 2 && count <= 4 && (component._value == TYPE_FLOAT32._value || component._value == TYPE_INT32._value), "a vector's shape");
            return {(component._value == TYPE_FLOAT32._value ? TYPE_VEC2._value : TYPE_IVEC2._value) + count - 2};
        }

        uint32_t vector_letters(core::string_view_t name, uint32_t indices[4], bool *mixed)
        {
            static const char POSITIONS[] = "xyzw";
            static const char COLORS[] = "rgba";
            *mixed = false;
            uint32_t set = 2; // neither yet
            for (uint32_t at = 0; at < name.length; at++)
            {
                uint32_t found = 4;
                uint32_t found_set = 2;
                for (uint32_t index = 0; index < 4; index++)
                {
                    found_set = name.data[at] == POSITIONS[index] ? 0 : (name.data[at] == COLORS[index] ? 1 : found_set);
                    found = found_set != 2 && found == 4 ? index : found;
                }
                if (found == 4)
                {
                    return 0;
                }
                *mixed = *mixed || (set != 2 && set != found_set);
                set = found_set;
                if (at < 4)
                {
                    indices[at] = found;
                }
            }
            return *mixed || name.length > 4 ? 0 : name.length;
        }

        bool component_index(core::string_view_t name, uint32_t *index)
        {
            if (name.length == 2 && name.data[0] == 'c' && name.data[1] >= '0' && name.data[1] <= '3')
            {
                *index = static_cast<uint32_t>(name.data[1] - '0');
                return true;
            }
            uint32_t indices[4] = {};
            bool mixed = false;
            bool one = vector_letters(name, indices, &mixed) == 1;
            *index = indices[0];
            return one;
        }

        bool is_vector(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::vector;
        }

        type_t vector_component(const type_table_t *table, type_t vector)
        {
            PYCO_SCRIPT_ASSERT(is_vector(table, vector), "a vector");
            return {_operand(table, vector, 0)};
        }

        uint32_t vector_count(const type_table_t *table, type_t vector)
        {
            PYCO_SCRIPT_ASSERT(is_vector(table, vector), "a vector");
            return _operand(table, vector, 1);
        }

        bool is_quaternion(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::quaternion;
        }

        bool is_matrix(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::matrix;
        }

        uint32_t matrix_count(const type_table_t *table, type_t matrix)
        {
            PYCO_SCRIPT_ASSERT(is_matrix(table, matrix), "a matrix");
            return _operand(table, matrix, 0);
        }

        type_t matrix_column(const type_table_t *table, type_t matrix)
        {
            return vector_of(TYPE_FLOAT32, matrix_count(table, matrix));
        }

        bool is_math_type(const type_table_t *table, type_t type)
        {
            return is_vector(table, type) || is_quaternion(table, type) || is_matrix(table, type);
        }

        uint32_t math_members(const type_table_t *table, type_t type)
        {
            return is_matrix(table, type) ? matrix_count(table, type) : is_quaternion(table, type) ? 4 : vector_count(table, type);
        }

        uint32_t math_components(const type_table_t *table, type_t type, type_t *component)
        {
            if (is_vector(table, type))
            {
                *component = vector_component(table, type);
                return vector_count(table, type);
            }
            *component = TYPE_FLOAT32;
            if (is_quaternion(table, type))
            {
                return 4;
            }
            if (is_matrix(table, type))
            {
                return matrix_count(table, type) * matrix_count(table, type);
            }
            *component = TYPE_NONE;
            return 0;
        }

        uint32_t structure_symbol(const type_table_t *table, type_t structure)
        {
            PYCO_SCRIPT_ASSERT(kind_of(table, structure) == type_kind_t::structure, "a struct");
            return _operand(table, structure, 0);
        }

        bool is_structure(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::structure;
        }

        uint32_t interface_symbol(const type_table_t *table, type_t interface_type)
        {
            PYCO_SCRIPT_ASSERT(kind_of(table, interface_type) == type_kind_t::interface, "an interface");
            return _operand(table, interface_type, 0);
        }

        bool is_interface(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::interface;
        }

        uint32_t parameter_symbol(const type_table_t *table, type_t parameter)
        {
            PYCO_SCRIPT_ASSERT(kind_of(table, parameter) == type_kind_t::parameter, "a type parameter");
            return _operand(table, parameter, 0);
        }

        bool is_parameter(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::parameter;
        }

        bool mentions_parameter(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && type._value < table->rows.count && core::at(&table->rows, type._value).mentions;
        }

        bool is_distinct(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::distinct;
        }

        uint32_t distinct_symbol(const type_table_t *table, type_t distinct)
        {
            PYCO_SCRIPT_ASSERT(is_distinct(table, distinct), "a distinct type");
            return _operand(table, distinct, 0);
        }

        type_t distinct_base(const type_table_t *table, type_t distinct)
        {
            PYCO_SCRIPT_ASSERT(is_distinct(table, distinct), "a distinct type");
            return {_operand(table, distinct, 1)};
        }

        type_t representation(const type_table_t *table, type_t type)
        {
            // A base is interned before the type defined over it, so the chain ends.
            while (is_distinct(table, type))
            {
                type = distinct_base(table, type);
            }
            return type;
        }

        bool is_enumeration(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::enumeration;
        }

        uint32_t enumeration_symbol(const type_table_t *table, type_t enumeration)
        {
            PYCO_SCRIPT_ASSERT(is_enumeration(table, enumeration), "an enum");
            return _operand(table, enumeration, 0);
        }

        type_t enumeration_underlying(const type_table_t *table, type_t enumeration)
        {
            PYCO_SCRIPT_ASSERT(is_enumeration(table, enumeration), "an enum");
            return {_operand(table, enumeration, 1)};
        }

        bool has_payloads(const type_table_t *table, type_t enumeration)
        {
            return same(enumeration_underlying(table, enumeration), TYPE_NONE);
        }

        bool is_optional(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::optional;
        }

        type_t optional_value(const type_table_t *table, type_t optional)
        {
            PYCO_SCRIPT_ASSERT(is_optional(table, optional), "an optional");
            return {_operand(table, optional, 0)};
        }

        bool is_array(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::array;
        }

        bool is_span(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::span;
        }

        bool is_signature(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::signature;
        }

        type_t span_element(const type_table_t *table, type_t span)
        {
            PYCO_SCRIPT_ASSERT(is_span(table, span), "a span");
            return {_operand(table, span, 0)};
        }

        type_t array_element(const type_table_t *table, type_t array)
        {
            PYCO_SCRIPT_ASSERT(is_array(table, array), "an array");
            return {_operand(table, array, 0)};
        }

        bool is_fixed(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::fixed;
        }

        type_t fixed_element(const type_table_t *table, type_t fixed)
        {
            PYCO_SCRIPT_ASSERT(is_fixed(table, fixed), "a fixed array");
            return {_operand(table, fixed, 0)};
        }

        uint32_t fixed_length(const type_table_t *table, type_t fixed)
        {
            PYCO_SCRIPT_ASSERT(is_fixed(table, fixed), "a fixed array");
            return _operand(table, fixed, 1);
        }

        bool is_map(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::map;
        }

        type_t map_key(const type_table_t *table, type_t map)
        {
            PYCO_SCRIPT_ASSERT(is_map(table, map), "a map");
            return {_operand(table, map, 0)};
        }

        type_t map_value(const type_table_t *table, type_t map)
        {
            PYCO_SCRIPT_ASSERT(is_map(table, map), "a map");
            return {_operand(table, map, 1)};
        }

        bool is_result(const type_table_t *table, type_t type)
        {
            return type._value >= BUILT_IN_TYPE_COUNT && kind_of(table, type) == type_kind_t::result;
        }

        type_t result_success(const type_table_t *table, type_t result)
        {
            PYCO_SCRIPT_ASSERT(is_result(table, result), "a result");
            return {_operand(table, result, 0)};
        }

        type_t result_error(const type_table_t *table, type_t result)
        {
            PYCO_SCRIPT_ASSERT(is_result(table, result), "a result");
            return {_operand(table, result, 1)};
        }

        type_t lowered(const type_table_t *table, type_t type)
        {
            type = representation(table, type);
            return is_enumeration(table, type) && !has_payloads(table, type) ? enumeration_underlying(table, type) : type;
        }

        type_t operand_representation(const type_table_t *table, type_t type)
        {
            type = representation(table, type);
            return is_enumeration(table, type) ? TYPE_NONE : type;
        }

        uint32_t parameter_count(const type_table_t *table, type_t signature)
        {
            PYCO_SCRIPT_ASSERT(kind_of(table, signature) == type_kind_t::signature, "a signature");
            return (core::at(&table->rows, signature._value).count - 1) / 2;
        }

        type_t parameter_type(const type_table_t *table, type_t signature, uint32_t index)
        {
            return {_operand(table, signature, index * 2)};
        }

        parameter_mode_t parameter_mode(const type_table_t *table, type_t signature, uint32_t index)
        {
            return static_cast<parameter_mode_t>(_operand(table, signature, index * 2 + 1));
        }

        type_t result_type(const type_table_t *table, type_t signature)
        {
            return {_operand(table, signature, core::at(&table->rows, signature._value).count - 1)};
        }

        uint32_t result_count(const type_table_t *table, type_t results)
        {
            PYCO_SCRIPT_ASSERT(kind_of(table, results) == type_kind_t::results, "several results");
            return core::at(&table->rows, results._value).count;
        }

        type_t result_at(const type_table_t *table, type_t results, uint32_t index)
        {
            return {_operand(table, results, index)};
        }

        // A predicate's handle, which is never a distinct type's (005/02 R4) or an enum's (005/03 R1): the table is
        // read only to check it.
        static type_t _asked(const type_table_t *table, type_t type)
        {
            PYCO_SCRIPT_ASSERT(!is_distinct(table, type), "a distinct type's representation asked for before its kind");
            PYCO_SCRIPT_ASSERT(!is_enumeration(table, type), "an enum asked for as a number: its underlying type is enumeration_underlying's");
            return type;
        }

        bool is_integer(const type_table_t *table, type_t type)
        {
            type = _asked(table, type);
            return type._value >= TYPE_INT8._value && type._value <= TYPE_UINT64._value;
        }

        bool is_signed(const type_table_t *table, type_t type)
        {
            type = _asked(table, type);
            return type._value >= TYPE_INT8._value && type._value <= TYPE_INT64._value;
        }

        bool is_float(const type_table_t *table, type_t type)
        {
            type = _asked(table, type);
            return same(type, TYPE_FLOAT32) || same(type, TYPE_FLOAT64);
        }

        bool is_numeric(const type_table_t *table, type_t type)
        {
            return is_integer(table, type) || is_float(table, type);
        }

        bool is_scalar(const type_table_t *table, type_t type)
        {
            return is_numeric(table, type) || same(type, TYPE_BOOL);
        }

        bool is_string(const type_table_t *table, type_t type)
        {
            return same(representation(table, type), TYPE_STRING);
        }

        bool is_untyped(const type_table_t *table, type_t type)
        {
            // A distinct type is never untyped, and no rule takes it for its base by asking this, so it need not
            // assert.
            PYCO_SCRIPT_UNUSED(table);
            return same(type, TYPE_UNTYPED_INTEGER) || same(type, TYPE_UNTYPED_FLOAT);
        }

        uint32_t bit_width(const type_table_t *table, type_t type)
        {
            type = _asked(table, type);
            switch (static_cast<type_kind_t>(type._value))
            {
            case type_kind_t::boolean:
            case type_kind_t::int8:
            case type_kind_t::uint8:
                return 8;
            case type_kind_t::int16:
            case type_kind_t::uint16:
                return 16;
            case type_kind_t::int32:
            case type_kind_t::uint32:
            case type_kind_t::float32:
                return 32;
            case type_kind_t::int64:
            case type_kind_t::uint64:
            case type_kind_t::float64:
                return 64;
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::string:
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::span:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
            case type_kind_t::interface:
            case type_kind_t::parameter:
                return 0;
            }
            return 0;
        }

        // The built-ins' names; `int` and `float` are how diagnostics write int32 and float32 (03).
        static core::string_view_t _built_in_name(type_kind_t kind)
        {
            switch (kind)
            {
            case type_kind_t::none:
                return core::text("none");
            case type_kind_t::error:
                return core::text("error");
            case type_kind_t::boolean:
                return core::text("bool");
            case type_kind_t::int8:
                return core::text("int8");
            case type_kind_t::int16:
                return core::text("int16");
            case type_kind_t::int32:
                return core::text("int");
            case type_kind_t::int64:
                return core::text("int64");
            case type_kind_t::uint8:
                return core::text("uint8");
            case type_kind_t::uint16:
                return core::text("uint16");
            case type_kind_t::uint32:
                return core::text("uint32");
            case type_kind_t::uint64:
                return core::text("uint64");
            case type_kind_t::float32:
                return core::text("float");
            case type_kind_t::float64:
                return core::text("float64");
            case type_kind_t::untyped_integer:
                return core::text("untyped integer");
            case type_kind_t::untyped_float:
                return core::text("untyped float");
            case type_kind_t::string:
                return core::text("string");
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::span:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
            case type_kind_t::interface:
            case type_kind_t::parameter:
                return {};
            }
            return {};
        }

        // A result list as a signature writes it: nothing, one type, or several in parentheses.
        static bool _append_results(core::string_builder_t *out, const type_table_t *table, type_t result)
        {
            if (kind_of(table, result) != type_kind_t::results)
            {
                return core::append(out, core::text(" ")) && append_type_name(out, table, result);
            }
            uint32_t count = result_count(table, result);
            if (count == 0)
            {
                return true;
            }
            bool written = core::append(out, core::text(" ("));
            for (uint32_t index = 0; index < count && written; index++)
            {
                written = (index == 0 || core::append(out, core::text(", "))) && append_type_name(out, table, result_at(table, result, index));
            }
            return written && core::append(out, core::text(")"));
        }

        bool append_operand_name(core::string_builder_t *out, const type_table_t *table, type_t type)
        {
            bool grouped = kind_of(table, type) == type_kind_t::result;
            return (!grouped || core::append(out, core::text("("))) && append_type_name(out, table, type) && (!grouped || core::append(out, core::text(")")));
        }

        bool append_type_name(core::string_builder_t *out, const type_table_t *table, type_t type)
        {
            type_kind_t kind = kind_of(table, type);
            if (kind == type_kind_t::results)
            {
                // A call's results on their own: `()` for none, `(int, int)` for several.
                bool written = core::append(out, core::text("("));
                uint32_t count = result_count(table, type);
                for (uint32_t index = 0; index < count && written; index++)
                {
                    written = (index == 0 || core::append(out, core::text(", "))) && append_type_name(out, table, result_at(table, type, index));
                }
                return written && core::append(out, core::text(")"));
            }
            if (kind == type_kind_t::structure || kind == type_kind_t::distinct || kind == type_kind_t::enumeration || kind == type_kind_t::interface || kind == type_kind_t::parameter)
            {
                return core::append(out, core::at(&table->names, type._value));
            }
            if (kind == type_kind_t::optional)
            {
                return core::append(out, core::text("?")) && append_operand_name(out, table, optional_value(table, type));
            }
            if (kind == type_kind_t::array)
            {
                return core::append(out, core::text("[]")) && append_operand_name(out, table, array_element(table, type));
            }
            if (kind == type_kind_t::span)
            {
                return core::append(out, core::text("span[")) && append_type_name(out, table, span_element(table, type)) && core::append(out, core::text("]"));
            }
            if (kind == type_kind_t::vector)
            {
                // `vec3`, `ivec2` (15).
                return core::append(out, core::text(vector_component(table, type)._value == TYPE_INT32._value ? "ivec" : "vec")) && core::append_unsigned(out, vector_count(table, type));
            }
            if (kind == type_kind_t::quaternion)
            {
                return core::append(out, core::text("quat"));
            }
            if (kind == type_kind_t::matrix)
            {
                return core::append(out, core::text("mat")) && core::append_unsigned(out, matrix_count(table, type));
            }
            if (kind == type_kind_t::fixed)
            {
                return core::append(out, core::text("[")) && core::append_unsigned(out, fixed_length(table, type)) && core::append(out, core::text("]")) && append_operand_name(out, table, fixed_element(table, type));
            }
            if (kind == type_kind_t::map)
            {
                return core::append(out, core::text("[")) && append_type_name(out, table, map_key(table, type)) && core::append(out, core::text(": ")) && append_type_name(out, table, map_value(table, type)) &&
                       core::append(out, core::text("]"));
            }
            if (kind == type_kind_t::result)
            {
                // `int or parse_error`, `(layout, int) or parse_error`: its success as a signature writes its results.
                return append_operand_name(out, table, result_success(table, type)) && core::append(out, core::text(" or ")) && append_operand_name(out, table, result_error(table, type));
            }
            if (kind != type_kind_t::signature)
            {
                return core::append(out, _built_in_name(kind));
            }
            bool written = core::append(out, core::text("function("));
            uint32_t count = parameter_count(table, type);
            for (uint32_t index = 0; index < count && written; index++)
            {
                written = index == 0 || core::append(out, core::text(", "));
                switch (parameter_mode(table, type, index))
                {
                case parameter_mode_t::value:
                    break;
                case parameter_mode_t::reference:
                    written = written && core::append(out, core::text("&"));
                    break;
                case parameter_mode_t::mutable_reference:
                    written = written && core::append(out, core::text("&mutable "));
                    break;
                }
                written = written && append_type_name(out, table, parameter_type(table, type, index));
            }
            return written && core::append(out, core::text(")")) && _append_results(out, table, result_type(table, type));
        }
    } // namespace semantic
} // namespace pyco_script
