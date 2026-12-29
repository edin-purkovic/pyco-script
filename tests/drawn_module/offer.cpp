// drawn_module/offer.cpp - a drawn table's module as a game declares its own (drawn_module.h): how its types lie in the
// host's memory, how a script writes them, and its rows, by text or by parts, in a drawn order.

#include "drawn_module.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace drawn_module
    {
        // ---- a type in memory ---------------------------------------------------------------------------------------

        static uint32_t _aligned(uint32_t at, uint32_t alignment)
        {
            return (at + alignment - 1) / alignment * alignment;
        }

        // The bytes of a number, a bool or a handle; 0 for any other type.
        static uint32_t _scalar_size(kind_t kind)
        {
            switch (kind)
            {
            case kind_t::boolean:
            case kind_t::int8:
            case kind_t::uint8:
                return 1;
            case kind_t::int16:
            case kind_t::uint16:
                return 2;
            case kind_t::int32:
            case kind_t::uint32:
            case kind_t::float32:
                return 4;
            case kind_t::int64:
            case kind_t::uint64:
            case kind_t::float64:
            case kind_t::handle:
                return 8;
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
            case kind_t::matrix:
            case kind_t::text:
            case kind_t::structure:
            case kind_t::enumeration:
            case kind_t::optional:
            case kind_t::fixed:
            case kind_t::array:
            case kind_t::map:
            case kind_t::function:
            case kind_t::result:
                return 0;
            }
            return 0;
        }

        uint32_t part_count(const table_t *table, uint32_t type)
        {
            const type_t &row = table->types[type];
            const bool has = row.kind == kind_t::fixed || row.kind == kind_t::vector || row.kind == kind_t::integer_vector || row.kind == kind_t::quaternion || row.kind == kind_t::matrix;
            return row.kind == kind_t::structure ? table->structures[row.index].count : has ? row.length : 0;
        }

        // Where a struct's field stands, its gap after the first; past the last, where its fields end.
        uint32_t field_offset(const table_t *table, uint32_t structure, uint32_t field)
        {
            const structure_t &row = table->structures[structure];
            uint32_t at = 0;
            for (uint32_t index = 0; index < row.count; index++)
            {
                const layout_t layout = layout_of_type(table, table->fields[row.first + index]);
                at = _aligned(at, layout.alignment);
                if (index == field)
                {
                    return at;
                }
                at += layout.size + (index == 0 ? row.gap : 0);
            }
            return at;
        }

        uint32_t result_offset(const table_t *table, uint32_t type)
        {
            const uint32_t held = layout_of_type(table, table->types[type].element).alignment;
            const uint32_t failed = layout_of_type(table, table->types[type].key).alignment;
            const uint32_t most = held > failed ? held : failed;
            return most > alignof(uint32_t) ? most : static_cast<uint32_t>(alignof(uint32_t));
        }

        layout_t layout_of_type(const table_t *table, uint32_t type)
        {
            const type_t &row = table->types[type];
            switch (row.kind)
            {
            case kind_t::boolean:
            case kind_t::int8:
            case kind_t::int16:
            case kind_t::int32:
            case kind_t::int64:
            case kind_t::uint8:
            case kind_t::uint16:
            case kind_t::uint32:
            case kind_t::uint64:
            case kind_t::float32:
            case kind_t::float64:
            case kind_t::handle:
                return {.size = _scalar_size(row.kind), .alignment = _scalar_size(row.kind)};
            case kind_t::enumeration:
            {
                const uint32_t size = _scalar_size(table->enumerations[row.index].integer);
                return {.size = size, .alignment = size};
            }
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
                return {.size = static_cast<uint32_t>(sizeof(float32_t)) * row.length, .alignment = alignof(float32_t)};
            case kind_t::matrix:
                return {.size = static_cast<uint32_t>(sizeof(float32_t)) * row.length * row.length, .alignment = alignof(float32_t)};
            case kind_t::text:
            case kind_t::array:
            case kind_t::map:
                return {.size = sizeof(string_t), .alignment = alignof(string_t)};
            case kind_t::optional:
            {
                const layout_t held = layout_of_type(table, row.element);
                return {.size = _aligned(held.size + 1, held.alignment), .alignment = held.alignment};
            }
            case kind_t::fixed:
            {
                const layout_t held = layout_of_type(table, row.element);
                return {.size = held.size * row.length, .alignment = held.alignment};
            }
            case kind_t::structure:
            {
                const structure_t &structure = table->structures[row.index];
                uint32_t alignment = 1;
                for (uint32_t index = 0; index < structure.count; index++)
                {
                    const uint32_t each = layout_of_type(table, table->fields[structure.first + index]).alignment;
                    alignment = each > alignment ? each : alignment;
                }
                return {.size = _aligned(field_offset(table, row.index, structure.count) + structure.spare, alignment), .alignment = alignment};
            }
            case kind_t::result: // `result_t`, its tag and then the two over each other
            {
                const layout_t held = layout_of_type(table, row.element);
                const layout_t failed = layout_of_type(table, row.key);
                const uint32_t size = held.size > failed.size ? held.size : failed.size;
                const uint32_t alignment = result_offset(table, type);
                return {.size = _aligned(alignment + size, alignment), .alignment = alignment};
            }
            case kind_t::function: // which lies in no memory
                break;
            }
            return {};
        }

        // ---- a type as text -----------------------------------------------------------------------------------------

        void spell(const table_t *table, uint32_t type, char *text, uint32_t room)
        {
            static const char *const NAMES[] = {"bool", "int8", "int16", "int", "int64", "uint8", "uint16", "uint32", "uint64", "float", "float64"};
            const type_t &row = table->types[type];
            char element[SPELLED_MOST] = "";
            char key[SPELLED_MOST] = "";
            switch (row.kind)
            {
            case kind_t::boolean:
            case kind_t::int8:
            case kind_t::int16:
            case kind_t::int32:
            case kind_t::int64:
            case kind_t::uint8:
            case kind_t::uint16:
            case kind_t::uint32:
            case kind_t::uint64:
            case kind_t::float32:
            case kind_t::float64:
                snprintf(text, room, "%s", NAMES[static_cast<uint32_t>(row.kind)]);
                break;
            case kind_t::vector:
                snprintf(text, room, "vec%u", row.length);
                break;
            case kind_t::integer_vector:
                snprintf(text, room, "ivec%u", row.length);
                break;
            case kind_t::quaternion:
                snprintf(text, room, "quat");
                break;
            case kind_t::matrix:
                snprintf(text, room, "mat%u", row.length);
                break;
            case kind_t::text:
                snprintf(text, room, "string");
                break;
            case kind_t::structure:
                snprintf(text, room, "game.s_%u", row.index);
                break;
            case kind_t::enumeration:
                snprintf(text, room, "game.e_%u", row.index);
                break;
            case kind_t::handle:
                snprintf(text, room, "game.thing");
                break;
            case kind_t::optional:
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "?%s", element);
                break;
            case kind_t::fixed:
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "[%u]%s", row.length, element);
                break;
            case kind_t::array:
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "[]%s", element);
                break;
            case kind_t::map:
                spell(table, row.key, key, sizeof(key));
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "[%s: %s]", key, element);
                break;
            case kind_t::function:
                spell(table, row.key, key, sizeof(key));
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "function(%s%s%s) %s", key, row.length > 1 ? ", " : "", row.length > 1 ? key : "", element);
                break;
            case kind_t::result:
                spell(table, row.key, key, sizeof(key));
                spell(table, row.element, element, sizeof(element));
                snprintf(text, room, "%s or %s", element, key);
                break;
            }
        }

        // ---- the rows -----------------------------------------------------------------------------------------------

        namespace
        {
            // What the rows point at while they are read: each type by its text and by its parts, a span's beside its
            // array's.
            struct rows_t
            {
                const table_t *table;
                offered_t *offered;
                module_t module;
                char spelled[TYPES_MOST][SPELLED_MOST];
                shared_type_t parts[TYPES_MOST];
                shared_type_t spans[TYPES_MOST];
                char span_texts[TYPES_MOST][SPELLED_MOST + 8];
                parameter_row_t takes[TYPES_MOST][2]; // a function's type's, by its parts
                function_type_t functions[TYPES_MOST];
            };

            // A declaration of the module, in the order they are added.
            enum class declares_t : uint32_t
            {
                structure = 0,
                enumeration,
                handle,
                trap,
                constant,
                function,
            };

            struct declaration_row_t
            {
                declares_t declares;
                uint32_t index;
            };
        } // namespace

        static value_type_t _value_type(kind_t kind)
        {
            static constexpr value_type_t TYPES[] = {value_type_t::boolean, value_type_t::int8, value_type_t::int16, value_type_t::int32, value_type_t::int64, value_type_t::uint8,
                                                     value_type_t::uint16, value_type_t::uint32, value_type_t::uint64, value_type_t::float32, value_type_t::float64};
            return static_cast<uint32_t>(kind) < sizeof(TYPES) / sizeof(TYPES[0]) ? TYPES[static_cast<uint32_t>(kind)] : value_type_t::none;
        }

        static void _spell_all(rows_t *rows)
        {
            const table_t *table = rows->table;
            for (uint32_t type = 0; type < table->type_count; type++)
            {
                const type_t &row = table->types[type];
                spell(table, type, rows->spelled[type], SPELLED_MOST);
                shared_type_t *parts = &rows->parts[type];
                *parts = {.text = rows->spelled[type]};
                switch (row.kind)
                {
                case kind_t::boolean:
                case kind_t::int8:
                case kind_t::int16:
                case kind_t::int32:
                case kind_t::int64:
                case kind_t::uint8:
                case kind_t::uint16:
                case kind_t::uint32:
                case kind_t::uint64:
                case kind_t::float32:
                case kind_t::float64:
                case kind_t::vector:
                case kind_t::integer_vector:
                case kind_t::quaternion:
                case kind_t::matrix:
                case kind_t::text:
                    break;
                case kind_t::structure:
                    *parts = {.text = "its own", .form = shared_form_t::declared, .identity = &table->structures[row.index]};
                    break;
                case kind_t::enumeration:
                    *parts = {.text = "its own", .form = shared_form_t::declared, .identity = &table->enumerations[row.index]};
                    break;
                case kind_t::handle:
                    *parts = {.text = "its own", .form = shared_form_t::declared, .identity = table};
                    break;
                case kind_t::optional:
                    *parts = {.text = nullptr, .form = shared_form_t::optional, .element = &rows->parts[row.element]};
                    break;
                case kind_t::fixed:
                    *parts = {.text = nullptr, .form = shared_form_t::fixed, .length = row.length, .element = &rows->parts[row.element]};
                    break;
                case kind_t::array:
                    *parts = {.text = nullptr, .form = shared_form_t::array, .element = &rows->parts[row.element]};
                    rows->spans[type] = {.text = nullptr, .form = shared_form_t::span, .element = &rows->parts[row.element]};
                    snprintf(rows->span_texts[type], sizeof(rows->span_texts[type]), "span[%s]", rows->spelled[row.element]);
                    break;
                case kind_t::map:
                    *parts = {.text = nullptr, .form = shared_form_t::map, .element = &rows->parts[row.key], .value = &rows->parts[row.element]};
                    break;
                case kind_t::function:
                    for (parameter_row_t &takes : rows->takes[type])
                    {
                        takes = {.name = nullptr, .type = rows->parts[row.key], .mode = parameter_mode_t::value, .in_place = false};
                    }
                    rows->functions[type] = {.parameters = rows->takes[type], .parameter_count = row.length, .results = &rows->parts[row.element], .result_count = 1};
                    *parts = {.text = nullptr, .form = shared_form_t::function, .identity = &rows->functions[type]};
                    break;
                case kind_t::result:
                    *parts = {.text = nullptr, .form = shared_form_t::result, .element = &rows->parts[row.element], .value = &rows->parts[row.key]};
                    break;
                }
            }
        }

        static bool _add_structure(rows_t *rows, uint32_t index)
        {
            const table_t *table = rows->table;
            const structure_t &structure = table->structures[index];
            char names[FIELDS_MOST][16];
            field_row_t fields[FIELDS_MOST];
            uint32_t type = 0;
            while (table->types[type].kind != kind_t::structure || table->types[type].index != index)
            {
                type++;
            }
            for (uint32_t field = 0; field < structure.count; field++)
            {
                // Named last first, since a struct's fields are in the order they lie in, whatever its rows' is.
                const uint32_t at = structure.count - 1 - field;
                const uint32_t of = table->fields[structure.first + field];
                snprintf(names[at], sizeof(names[at]), "a_%u", field);
                fields[at] = {.name = names[at], .type = index % 2 == 0 ? rows->parts[of] : shared_type_t{.text = rows->spelled[of]}, .offset = field_offset(table, index, field), .size = field % 2 == 0 ? layout_of_type(table, of).size : 0};
            }
            char name[16];
            snprintf(name, sizeof(name), "s_%u", index);
            const layout_t layout = layout_of_type(table, type);
            const type_row_t row = {.name = name, .size = layout.size, .alignment = layout.alignment, .fields = fields, .field_count = structure.count, .identity = &structure, .spelling = "a drawn struct"};
            return add_type(rows->module, &row);
        }

        static bool _add_enumeration(rows_t *rows, uint32_t index)
        {
            const enumeration_t &enumeration = rows->table->enumerations[index];
            char names[CASES_MOST][16];
            case_row_t cases[CASES_MOST];
            for (uint32_t each = 0; each < enumeration.count; each++)
            {
                snprintf(names[each], sizeof(names[each]), "c_%u", each);
                cases[each] = {.name = names[each], .value = static_cast<uint64_t>(rows->table->cases[enumeration.first + each])};
            }
            char name[16];
            snprintf(name, sizeof(name), "e_%u", index);
            const enum_row_t row = {.name = name, .integer = _value_type(enumeration.integer), .cases = cases, .case_count = enumeration.count, .identity = &enumeration, .spelling = nullptr};
            return pyco_script::add_enum(rows->module, &row);
        }

        static bool _add_constant(rows_t *rows, uint32_t index)
        {
            const constant_t &constant = rows->table->constants[index];
            alignas(16) uint8_t bytes[CONSTANT_BYTES_MOST] = {};
            const bool text = rows->table->types[constant.type].kind == kind_t::text;
            const uint64_t size = constant_bytes(rows->table, constant, bytes, sizeof(bytes));
            char name[16];
            snprintf(name, sizeof(name), "C_%u", index);
            const constant_row_t row = {.name = name, .type = index % 2 == 0 ? rows->parts[constant.type] : shared_type_t{.text = rows->spelled[constant.type]}, .value = bytes, .size = size};
            return (text || size > 0) && pyco_script::add_constant(rows->module, &row);
        }

        // The rows of a function's parameters and results, and its signature as text.
        static function_row_t _function_row(rows_t *rows, uint32_t index, const char *name, char *signature, uint32_t room, char (*names)[16], parameter_row_t *parameters, shared_type_t *results)
        {
            const function_t &function = rows->table->functions[index];
            static const char *const MODES[] = {"", "&", "&mutable "};
            int32_t length = snprintf(signature, room, "function(");
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                const parameter_t &parameter = function.parameters[at];
                const char *type = parameter.span ? rows->span_texts[parameter.type] : rows->spelled[parameter.type];
                snprintf(names[at], sizeof(names[at]), "a_%u", at);
                length += snprintf(signature + length, room - static_cast<uint32_t>(length), "%s%s%s %s", at > 0 ? ", " : "", MODES[static_cast<uint32_t>(parameter.mode)], names[at], type);
                const shared_type_t shared = function.spelled == spelled_t::texts ? shared_type_t{.text = type} : parameter.span ? rows->spans[parameter.type] : rows->parts[parameter.type];
                parameters[at] = {.name = names[at], .type = shared, .mode = parameter.mode, .in_place = parameter.writing == writing_t::in_place && parameter.mode == parameter_mode_t::mutable_reference && !parameter.span && is_plain(rows->table, parameter.type)};
            }
            length += snprintf(signature + length, room - static_cast<uint32_t>(length), ")%s", function.result_count > 1 ? " (" : function.result_count > 0 ? " " : "");
            for (uint32_t at = 0; at < function.result_count; at++)
            {
                length += snprintf(signature + length, room - static_cast<uint32_t>(length), "%s%s%s", at > 0 ? ", " : "", rows->spelled[function.results[at]], function.result_count > 1 && at + 1 == function.result_count ? ")" : "");
                results[at] = function.spelled == spelled_t::texts ? shared_type_t{.text = rows->spelled[function.results[at]]} : rows->parts[function.results[at]];
            }
            serving_t *serving = &rows->offered->serving[index];
            *serving = {.offered = rows->offered, .function = index};
            const bool texts = function.spelled == spelled_t::signature;
            return {.name = name, .signature = texts ? signature : nullptr, .parameters = texts ? nullptr : parameters, .parameter_count = texts ? 0 : function.parameter_count, .results = texts ? nullptr : results,
                    .result_count = texts ? 0 : function.result_count, .called = serve, .function_data = serving, .effect = function.effect, .traps = function.raises ? &rows->offered->trap : nullptr, .trap_count = function.raises ? 1u : 0u};
        }

        static bool _add_function(rows_t *rows, uint32_t index)
        {
            const function_t &function = rows->table->functions[index];
            constexpr uint32_t ROOM = SPELLED_MOST * (PARAMETERS_MOST + RESULTS_MOST);
            char signatures[2][ROOM];
            char names[2][PARAMETERS_MOST][16];
            parameter_row_t parameters[2][PARAMETERS_MOST];
            shared_type_t results[2][RESULTS_MOST];
            char name[16];
            snprintf(name, sizeof(name), function.role == role_t::getter ? "p_%u" : "f_%u", index);
            const function_row_t row = _function_row(rows, index, name, signatures[0], ROOM, names[0], parameters[0], results[0]);
            switch (function.role)
            {
            case role_t::function:
            case role_t::raiser:
            case role_t::maker:
            case role_t::reader:
                return add_function(rows->module, &row);
            case role_t::method:
                return add_method(rows->module, &row);
            case role_t::event:
            {
                const event_row_t event = {.name = name, .signature = row.signature, .parameters = row.parameters, .parameter_count = row.parameter_count, .received = serve, .function_data = row.function_data};
                return add_event(rows->module, &event);
            }
            case role_t::getter:
            {
                const bool written = index + 1 < rows->table->function_count && rows->table->functions[index + 1].role == role_t::setter;
                property_row_t property = {.name = name, .get = row, .set = {}};
                if (written)
                {
                    property.set = _function_row(rows, index + 1, name, signatures[1], ROOM, names[1], parameters[1], results[1]);
                }
                return add_property(rows->module, &property);
            }
            case role_t::setter:
                return true; // with its getter
            }
            return false;
        }

        // Whether everything a type is made of is declared already, `done` a bit for each struct, enum and the handle.
        static bool _is_declared(const table_t *table, uint32_t type, uint32_t done)
        {
            const type_t &row = table->types[type];
            switch (row.kind)
            {
            case kind_t::boolean:
            case kind_t::int8:
            case kind_t::int16:
            case kind_t::int32:
            case kind_t::int64:
            case kind_t::uint8:
            case kind_t::uint16:
            case kind_t::uint32:
            case kind_t::uint64:
            case kind_t::float32:
            case kind_t::float64:
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
            case kind_t::matrix:
            case kind_t::text:
                return true;
            case kind_t::structure:
                return (done & 1u << row.index) != 0;
            case kind_t::enumeration:
                return (done & 1u << (8 + row.index)) != 0;
            case kind_t::handle:
                return (done & 1u << 16) != 0;
            case kind_t::optional:
            case kind_t::fixed:
            case kind_t::array:
                return _is_declared(table, row.element, done);
            case kind_t::map:
            case kind_t::function:
            case kind_t::result:
                return _is_declared(table, row.element, done) && _is_declared(table, row.key, done);
            }
            return false;
        }

        // Whether a declaration can be added after what is there: a type a row names is declared before it, and so is a
        // trap.
        static bool _is_ready(const table_t *table, const declaration_row_t &row, uint32_t done)
        {
            bool ready = true;
            switch (row.declares)
            {
            case declares_t::handle:
            case declares_t::enumeration:
            case declares_t::trap:
                return true;
            case declares_t::structure:
                for (uint32_t field = 0; field < table->structures[row.index].count && ready; field++)
                {
                    ready = _is_declared(table, table->fields[table->structures[row.index].first + field], done);
                }
                return ready;
            case declares_t::constant:
                return _is_declared(table, table->constants[row.index].type, done);
            case declares_t::function:
                for (uint32_t index = row.index; index < row.index + 2 && index < table->function_count; index++)
                {
                    const function_t &function = table->functions[index];
                    if (index > row.index && function.role != role_t::setter)
                    {
                        break;
                    }
                    ready = ready && (!function.raises || (done & 1u << 17) != 0);
                    for (uint32_t at = 0; at < function.parameter_count && ready; at++)
                    {
                        ready = _is_declared(table, function.parameters[at].type, done);
                    }
                    for (uint32_t at = 0; at < function.result_count && ready; at++)
                    {
                        ready = _is_declared(table, function.results[at], done);
                    }
                }
                return ready;
            }
            return false;
        }

        // The next number of a sequence of its own (splitmix64), so an order is the table's alone.
        static uint64_t _next(uint64_t *state)
        {
            *state += 0x9E3779B97F4A7C15ull;
            uint64_t mixed = (*state ^ (*state >> 30)) * 0xBF58476D1CE4E5B9ull;
            mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
            return mixed ^ (mixed >> 31);
        }

        static bool _add(rows_t *rows, const declaration_row_t &row, uint32_t *done)
        {
            switch (row.declares)
            {
            case declares_t::structure:
                *done |= 1u << row.index;
                return _add_structure(rows, row.index);
            case declares_t::enumeration:
                *done |= 1u << (8 + row.index);
                return _add_enumeration(rows, row.index);
            case declares_t::handle:
            {
                *done |= 1u << 16;
                const handle_row_t handle = {.name = "thing", .identity = rows->table, .spelling = "a drawn handle"};
                return add_handle(rows->module, &handle);
            }
            case declares_t::trap:
                *done |= 1u << 17;
                rows->offered->trap = add_trap(rows->module, "stopped");
                return rows->offered->trap._name != 0;
            case declares_t::constant:
                return _add_constant(rows, row.index);
            case declares_t::function:
                return _add_function(rows, row.index);
            }
            return false;
        }

        bool offer(const table_t *table, const allocator_t *allocator, bool named_alone, offered_t *offered)
        {
            *offered = {.table = table, .host = create_host(allocator)};
            rows_t *rows = static_cast<rows_t *>(allocator->allocate(allocator->user_data, sizeof(rows_t), alignof(rows_t)));
            if (offered->host == nullptr || rows == nullptr)
            {
                return false;
            }
            memset(static_cast<void *>(rows), 0, sizeof(rows_t));
            rows->table = table;
            rows->offered = offered;
            rows->module = add_module(offered->host, "game");
            _spell_all(rows);
            declaration_row_t listed[STRUCTURES_MOST + ENUMERATIONS_MOST + CONSTANTS_MOST + FUNCTIONS_MOST + 2];
            uint32_t count = 0;
            listed[count++] = {.declares = declares_t::handle, .index = 0};
            listed[count++] = {.declares = declares_t::trap, .index = 0};
            for (uint32_t index = 0; index < table->enumeration_count; index++)
            {
                listed[count++] = {.declares = declares_t::enumeration, .index = index};
            }
            for (uint32_t index = 0; index < table->structure_count; index++)
            {
                listed[count++] = {.declares = declares_t::structure, .index = index};
            }
            for (uint32_t index = 0; index < table->constant_count; index++)
            {
                listed[count++] = {.declares = declares_t::constant, .index = index};
            }
            for (uint32_t index = 0; index < table->function_count; index++)
            {
                if (table->functions[index].role != role_t::setter)
                {
                    listed[count++] = {.declares = declares_t::function, .index = index};
                }
            }
            uint64_t state = table->order;
            for (uint32_t last = count; last > 1; last--)
            {
                const uint32_t other = static_cast<uint32_t>(_next(&state) % last);
                const declaration_row_t moved = listed[last - 1];
                listed[last - 1] = listed[other];
                listed[other] = moved;
            }
            // Each as soon as what it names stands, in the order drawn; what no program names passed over where asked,
            // so the rest stand as they do beside it.
            bool added[sizeof(listed) / sizeof(listed[0])] = {};
            uint32_t done = 0;
            bool taken = true;
            for (uint32_t left = count, turn = 0; left > 0 && turn <= count && taken; turn++)
            {
                for (uint32_t at = 0; at < count && taken; at++)
                {
                    const declaration_row_t &row = listed[at];
                    const bool named = row.declares == declares_t::structure ? table->structure_named[row.index] : row.declares == declares_t::constant ? table->constants[row.index].named : row.declares != declares_t::function || table->functions[row.index].named;
                    if (named_alone && !named)
                    {
                        left -= added[at] ? 0 : 1;
                        added[at] = true;
                    }
                    if (!added[at] && _is_ready(table, row, done))
                    {
                        taken = _add(rows, row, &done);
                        added[at] = true;
                        left--;
                    }
                }
            }
            for (uint32_t type = 0; type < table->type_count; type++)
            {
                const kind_t kind = table->types[type].kind;
                if ((kind == kind_t::array || kind == kind_t::map) && _is_declared(table, type, done))
                {
                    offered->arrays[type] = type_of(offered->host, &rows->parts[type]);
                }
            }
            allocator->free(allocator->user_data, rows, sizeof(rows_t), alignof(rows_t));
            return taken && is_valid(offered->host);
        }

        void destroy(offered_t *offered)
        {
            pyco_script::destroy(offered->host);
            *offered = {};
        }
    } // namespace drawn_module
} // namespace pyco_script
