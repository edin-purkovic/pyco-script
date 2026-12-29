// generator/host_module.cpp - a host's module drawn with a program (host_module.h): its table, then the text of the
// script's side of it. Each expression the table has is one the script can write that traps for no value, so a call of
// a function and one of its twin end alike, or something is wrong.

#include "host_module.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace generator
    {
        using namespace drawn_module;
        using drawn_module::function_t; // not the public header's, a handle to one
        using drawn_module::kind_t;

        // The number a function that may trap does so for, which nothing drawn here gives it unless it is to.
        static constexpr uint32_t _FUSE = 7919;

        static const char *const _FORMS[] = {"locals", "temporaries", "fields", "elements", "looped", "deferred", "lent_on", "inlined", "valued", "generic", "method", "interface"};
        static_assert(PYCO_SCRIPT_COUNT_OF(_FORMS) == HOST_FORM_COUNT, "a name for each form");

        const char *host_form_name(uint32_t form)
        {
            return _FORMS[form];
        }

        static const char *const _ROLES[] = {"function", "method", "getter", "setter", "event", "raiser", "maker", "reader"};
        static_assert(PYCO_SCRIPT_COUNT_OF(_ROLES) == HOST_ROLE_COUNT, "a name for each role");

        const char *host_role_name(uint32_t role)
        {
            return _ROLES[role];
        }

        // ---- drawing: types -----------------------------------------------------------------------------------------

        namespace
        {
            struct draw_t
            {
                test::random_t *random;
                table_t *table;
                const function_t *scope; // whose parameters an expression may read; null for none
                uint32_t expressions_most; // past which only leaves are drawn
                bool fits;
                uint32_t by_elements; // a bit for each parameter of `scope` that is written by its elements alone
            };

            // What an expression looks for among a function's parameters and their parts.
            enum class want_t : uint32_t
            {
                itself = 0, // a value of the type
                elements,   // an array, a span or a fixed array of it
                entries,    // a map to it
                held,       // an optional of it
                measured,   // anything with a length
                ints,       // an array, a span or a fixed array of ints
            };

            struct found_t
            {
                uint32_t seen;
                uint32_t parameter;
                uint32_t path[PATH_MOST];
                uint32_t count;
                uint32_t type;
            };
        } // namespace

        static uint32_t _below(draw_t *draw, uint32_t bound)
        {
            return test::below(draw->random, bound);
        }

        // The table's row of a type, added where it has none.
        static uint32_t _type(draw_t *draw, const type_t &type)
        {
            table_t *table = draw->table;
            for (uint32_t index = 0; index < table->type_count; index++)
            {
                const type_t &row = table->types[index];
                if (row.kind == type.kind && row.index == type.index && row.length == type.length && row.element == type.element && row.key == type.key)
                {
                    return index;
                }
            }
            if (table->type_count == TYPES_MOST)
            {
                draw->fits = false;
                return 0;
            }
            table->types[table->type_count] = type;
            return table->type_count++;
        }

        static uint32_t _type(draw_t *draw, kind_t kind)
        {
            return _type(draw, type_t{.kind = kind});
        }

        static bool _is_integer(kind_t kind)
        {
            return static_cast<uint32_t>(kind) >= static_cast<uint32_t>(kind_t::int8) && static_cast<uint32_t>(kind) <= static_cast<uint32_t>(kind_t::uint64);
        }

        static uint32_t _draw_scalar(draw_t *draw)
        {
            return _type(draw, _below(draw, 3) == 0 ? kind_t::int32 : static_cast<kind_t>(_below(draw, static_cast<uint32_t>(kind_t::float64) + 1)));
        }

        // A type a map's key may be (09, "Keys").
        static uint32_t _draw_key(draw_t *draw)
        {
            static constexpr kind_t KEYS[] = {kind_t::int32, kind_t::int64, kind_t::uint8, kind_t::boolean, kind_t::text};
            const uint32_t drawn = _below(draw, 7);
            if (drawn == 5)
            {
                return _type(draw, {.kind = kind_t::integer_vector, .length = 2});
            }
            if (drawn == 6 && draw->table->enumeration_count > 0)
            {
                return _type(draw, {.kind = kind_t::enumeration, .index = _below(draw, draw->table->enumeration_count)});
            }
            return _type(draw, KEYS[drawn % PYCO_SCRIPT_COUNT_OF(KEYS)]);
        }

        // The type of a function that a host's function is given: of one or two values, to one.
        static uint32_t _draw_type(draw_t *draw, uint32_t depth);
        static uint32_t _draw_function_type(draw_t *draw)
        {
            const uint32_t key = _draw_type(draw, 1);
            const uint32_t element = _draw_type(draw, 1);
            return _type(draw, {.kind = kind_t::function, .length = 1 + _below(draw, 2), .element = element, .key = key});
        }

        // The type of one part of a value that has a fixed number of them (`part_count`).
        static uint32_t _part_type(draw_t *draw, const type_t &row, uint32_t part)
        {
            const bool holds = row.kind == kind_t::fixed || row.kind == kind_t::matrix;
            return row.kind == kind_t::structure ? draw->table->fields[draw->table->structures[row.index].first + part] : holds ? row.element : _type(draw, row.kind == kind_t::integer_vector ? kind_t::int32 : kind_t::float32);
        }

        // A type of at most `depth` levels, of what the table has declared so far.
        static uint32_t _draw_type(draw_t *draw, uint32_t depth)
        {
            table_t *table = draw->table;
            const uint32_t drawn = _below(draw, depth > 0 ? 20 : 13);
            if (drawn == 7 && _below(draw, 3) == 0) // `quat`, `mat3` and `mat4`
            {
                const uint32_t length = 2 + _below(draw, 3);
                return length == 2 ? _type(draw, {.kind = kind_t::quaternion, .length = 4}) : _type(draw, {.kind = kind_t::matrix, .length = length, .element = _type(draw, {.kind = kind_t::vector, .length = length})});
            }
            if (drawn == 7 || drawn == 8)
            {
                return _type(draw, {.kind = drawn == 7 ? kind_t::vector : kind_t::integer_vector, .length = 2 + _below(draw, 3)});
            }
            if (drawn == 9)
            {
                return _type(draw, kind_t::text);
            }
            if (drawn == 10 && table->structure_count > 0)
            {
                return _type(draw, {.kind = kind_t::structure, .index = _below(draw, table->structure_count)});
            }
            if (drawn == 11 && table->enumeration_count > 0)
            {
                return _type(draw, {.kind = kind_t::enumeration, .index = _below(draw, table->enumeration_count)});
            }
            if (drawn == 12)
            {
                return _type(draw, kind_t::handle);
            }
            if (drawn < 13)
            {
                return _draw_scalar(draw);
            }
            uint32_t element = _draw_type(draw, depth - 1);
            if (drawn == 13 || drawn == 14 || drawn == 19)
            {
                while (table->types[element].kind == kind_t::optional) // whose value `??` could not tell from none
                {
                    element = _draw_type(draw, depth - 1);
                }
            }
            if (drawn == 19)
            {
                const uint32_t key = _draw_key(draw);
                return _type(draw, {.kind = kind_t::map, .element = element, .key = key});
            }
            return drawn < 15 ? _type(draw, {.kind = kind_t::optional, .element = element}) : drawn < 16 ? _type(draw, {.kind = kind_t::fixed, .length = 1 + _below(draw, 4), .element = element}) : _type(draw, {.kind = kind_t::array, .element = element});
        }

        // ---- drawing: expressions -----------------------------------------------------------------------------------

        static uint32_t _add(draw_t *draw, node_t node, uint32_t type, uint64_t bits, const uint32_t *parts, uint32_t count)
        {
            table_t *table = draw->table;
            if (table->expression_count == EXPRESSIONS_MOST)
            {
                draw->fits = false;
                return 0;
            }
            expression_t *made = &table->expressions[table->expression_count];
            *made = {.node = node, .type = type, .count = count, .parts = {}, .bits = bits};
            for (uint32_t at = 0; at < count; at++)
            {
                made->parts[at] = parts[at];
            }
            return table->expression_count++;
        }

        static bool _is_wanted(const draw_t *draw, want_t want, uint32_t type, uint32_t at, bool span)
        {
            const table_t *table = draw->table;
            const type_t &row = table->types[at];
            const bool elements = span || row.kind == kind_t::array || row.kind == kind_t::fixed;
            switch (want)
            {
            case want_t::itself:
                return at == type && !span;
            case want_t::elements:
                return elements && row.element == type;
            case want_t::entries:
                return row.kind == kind_t::map && row.element == type;
            case want_t::held:
                return row.kind == kind_t::optional && row.element == type;
            case want_t::measured:
                return elements || row.kind == kind_t::map || row.kind == kind_t::text;
            case want_t::ints:
                return elements && table->types[row.element].kind == kind_t::int32;
            }
            return false;
        }

        // Each place under `at` that is wanted, one of them kept, each alike.
        static void _seek(draw_t *draw, want_t want, uint32_t type, found_t *here, bool span, found_t *kept)
        {
            const table_t *table = draw->table;
            if (_is_wanted(draw, want, type, here->type, span))
            {
                const uint32_t seen = kept->seen + 1;
                if (_below(draw, seen) == 0)
                {
                    *kept = *here;
                }
                kept->seen = seen;
            }
            const type_t row = table->types[here->type];
            const uint32_t parts = span || here->count == PATH_MOST ? 0 : part_count(table, here->type);
            for (uint32_t part = 0; part < parts; part++)
            {
                found_t inner = *here;
                inner.path[inner.count++] = part;
                inner.type = _part_type(draw, row, part);
                _seek(draw, want, type, &inner, false, kept);
            }
        }

        static bool _find(draw_t *draw, want_t want, uint32_t type, found_t *found)
        {
            *found = {};
            for (uint32_t at = 0; draw->scope != nullptr && at < draw->scope->parameter_count; at++)
            {
                found_t here = {.seen = 0, .parameter = at, .path = {}, .count = 0, .type = draw->scope->parameters[at].type};
                _seek(draw, want, type, &here, draw->scope->parameters[at].span, found);
            }
            return found->seen > 0;
        }

        // The place found, as an expression.
        static uint32_t _read(draw_t *draw, const found_t &found)
        {
            const table_t *table = draw->table;
            uint32_t type = draw->scope->parameters[found.parameter].type;
            uint32_t made = _add(draw, node_t::parameter, type, found.parameter, nullptr, 0);
            for (uint32_t step = 0; step < found.count; step++)
            {
                const type_t row = table->types[type];
                const uint32_t part = found.path[step];
                type = _part_type(draw, row, part);
                made = _add(draw, row.kind == kind_t::structure ? node_t::field : node_t::part, type, part, &made, 1);
            }
            return made;
        }

        static uint64_t _float_bits(kind_t kind, int32_t quarters)
        {
            uint64_t bits = 0;
            if (kind == kind_t::float64)
            {
                const float64_t value = quarters / 4.0;
                memcpy(&bits, &value, sizeof(value));
                return bits;
            }
            const float32_t value = static_cast<float32_t>(quarters) / 4.0f;
            memcpy(&bits, &value, sizeof(value));
            return bits;
        }

        static uint32_t _width(kind_t kind)
        {
            static constexpr uint8_t WIDTHS[] = {8, 8, 16, 32, 64, 8, 16, 32, 64, 32, 64};
            return WIDTHS[static_cast<uint32_t>(kind)];
        }

        static bool _is_signed(kind_t kind)
        {
            return static_cast<uint32_t>(kind) >= static_cast<uint32_t>(kind_t::int8) && static_cast<uint32_t>(kind) <= static_cast<uint32_t>(kind_t::int64);
        }

        // A number, a bool, an enum's case or a text of the table's.
        static uint32_t _literal(draw_t *draw, uint32_t type)
        {
            static constexpr int64_t EDGES[] = {0, 1, 2, 3, 5, 7, -1, -2, 100, 127, -128, 255, 32767, 65535, INT32_MAX, INT32_MIN, INT64_MAX, INT64_MIN};
            const type_t row = draw->table->types[type];
            uint64_t bits = 0;
            if (row.kind == kind_t::text)
            {
                bits = _below(draw, draw->table->text_count);
            }
            else if (row.kind == kind_t::enumeration)
            {
                bits = _below(draw, draw->table->enumerations[row.index].count);
            }
            else if (row.kind == kind_t::boolean)
            {
                bits = _below(draw, 2);
            }
            else if (_is_integer(row.kind))
            {
                bits = _below(draw, 4) == 0 ? test::next(draw->random) : static_cast<uint64_t>(EDGES[_below(draw, PYCO_SCRIPT_COUNT_OF(EDGES))]);
                const uint32_t unused = 64 - _width(row.kind);
                bits = _is_signed(row.kind) ? static_cast<uint64_t>(static_cast<int64_t>(bits << unused) >> unused) : (bits << unused) >> unused;
            }
            else
            {
                bits = _float_bits(row.kind, static_cast<int32_t>(_below(draw, 257)) - 128);
            }
            return _add(draw, node_t::literal, type, bits, nullptr, 0);
        }

        static uint32_t _expression(draw_t *draw, uint32_t type, uint32_t depth);

        // How many parts a value of a type is made of; an array's and a map's as many as are drawn.
        static uint32_t _draw_parts(draw_t *draw, uint32_t type, uint32_t *types)
        {
            const table_t *table = draw->table;
            const type_t row = table->types[type];
            uint32_t count = 0;
            switch (row.kind)
            {
            case kind_t::structure:
                count = table->structures[row.index].count;
                for (uint32_t at = 0; at < count; at++)
                {
                    types[at] = table->fields[table->structures[row.index].first + at];
                }
                return count;
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
            case kind_t::matrix:
            case kind_t::fixed:
            case kind_t::optional:
            case kind_t::array:
                count = row.kind == kind_t::optional ? 1 : row.kind == kind_t::array ? 1 + _below(draw, 3) : row.length;
                for (uint32_t at = 0; at < count; at++)
                {
                    types[at] = row.kind == kind_t::optional || row.kind == kind_t::array ? row.element : _part_type(draw, row, at);
                }
                return count;
            case kind_t::map:
                count = 2 * (1 + _below(draw, PARTS_MOST / 2));
                for (uint32_t at = 0; at < count; at += 2)
                {
                    types[at] = row.key;
                    types[at + 1] = row.element;
                }
                return count;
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
            case kind_t::text:
            case kind_t::enumeration:
            case kind_t::handle:
            case kind_t::function:
            case kind_t::result:
                return 0;
            }
            return 0;
        }

        // Whether a map's key drawn at `made` is one of the literals before it, which a script may not write (E0906).
        static bool _is_key_again(const table_t *table, uint32_t made, const uint32_t *parts, uint32_t count)
        {
            for (uint32_t at = 0; at < count; at += 2)
            {
                const expression_t &one = table->expressions[made];
                const expression_t &other = table->expressions[parts[at]];
                bool same = one.bits == other.bits;
                for (uint32_t part = 0; part < one.count && same; part++)
                {
                    same = table->expressions[one.parts[part]].bits == table->expressions[other.parts[part]].bits;
                }
                if (same)
                {
                    return true;
                }
            }
            return false;
        }

        // A value made of its parts, or the type's default.
        static uint32_t _made(draw_t *draw, uint32_t type, uint32_t depth)
        {
            const kind_t kind = draw->table->types[type].kind;
            const bool can_stand = kind != kind_t::vector && kind != kind_t::integer_vector;
            if (can_stand && _below(draw, depth > 0 ? 6 : 3) == 0)
            {
                return _add(draw, node_t::standing, type, 0, nullptr, 0);
            }
            uint32_t types[PARTS_MOST] = {};
            const uint32_t count = _draw_parts(draw, type, types);
            uint32_t parts[PARTS_MOST] = {};
            uint32_t made = 0;
            for (uint32_t at = 0; at < count; at++)
            {
                if (kind == kind_t::map && at % 2 == 0)
                {
                    // Keys are literals, each once; where too many come up again, as `bool`s do, the map is shorter.
                    uint32_t key = 0;
                    bool again = true;
                    for (uint32_t turn = 0; turn < 8 && again; turn++)
                    {
                        const function_t *scope = draw->scope;
                        draw->scope = nullptr;
                        key = _expression(draw, types[at], 0);
                        draw->scope = scope;
                        again = _is_key_again(draw->table, key, parts, at);
                    }
                    if (again)
                    {
                        break;
                    }
                    parts[at] = key;
                    continue;
                }
                parts[at] = _expression(draw, types[at], depth > 0 ? depth - 1 : 0);
                made = at + 1;
            }
            return _add(draw, node_t::made, type, 0, parts, made);
        }

        // A value of the type that reads nothing.
        static uint32_t _leaf(draw_t *draw, uint32_t type)
        {
            const kind_t kind = draw->table->types[type].kind;
            if (kind == kind_t::handle)
            {
                return _add(draw, node_t::standing, type, 0, nullptr, 0);
            }
            const bool plain = static_cast<uint32_t>(kind) <= static_cast<uint32_t>(kind_t::float64) || kind == kind_t::text || kind == kind_t::enumeration;
            return plain ? _literal(draw, type) : _made(draw, type, 0);
        }

        // An index near the first few elements: a literal, or an int of the function's masked to 0 to 3. A fixed
        // array's is always one that it has where it is a literal, since another is an error of the script's. `inside`,
        // for one of 1 to 3 elements, is a literal three times in four, and 0 half of those times.
        static uint32_t _index(draw_t *draw, const type_t &of, bool inside)
        {
            const uint32_t integer = _type(draw, kind_t::int32);
            const uint32_t most = of.kind == kind_t::fixed ? of.length : inside ? 3 : 5;
            const uint32_t literal = inside && _below(draw, 2) == 0 ? 0 : _below(draw, most);
            found_t found;
            uint32_t index = _add(draw, node_t::literal, integer, literal, nullptr, 0);
            if (_below(draw, inside ? 4 : 2) == 0 && _find(draw, want_t::itself, integer, &found))
            {
                const uint32_t read = _read(draw, found);
                const uint32_t mask = _add(draw, node_t::literal, integer, 3, nullptr, 0);
                const uint32_t parts[2] = {read, mask};
                index = _below(draw, 4) == 0 ? read : _add(draw, node_t::bit_and, integer, 0, parts, 2);
            }
            return index;
        }

        static uint32_t _two(draw_t *draw, node_t node, uint32_t type, uint32_t of, uint32_t depth)
        {
            uint32_t parts[2] = {};
            parts[0] = _expression(draw, of, depth);
            parts[1] = _expression(draw, of, depth);
            return _add(draw, node, type, 0, parts, 2);
        }

        // Of a condition, a bool from what is not one.
        static uint32_t _condition(draw_t *draw, uint32_t type, uint32_t depth)
        {
            const uint32_t drawn = _below(draw, 7);
            if (drawn == 0)
            {
                const uint32_t part = _expression(draw, type, depth);
                return _add(draw, node_t::opposite, type, 0, &part, 1);
            }
            if (drawn < 3)
            {
                return _two(draw, drawn == 1 ? node_t::both : node_t::either, type, type, depth);
            }
            if (drawn < 5)
            {
                uint32_t of = _draw_scalar(draw);
                of = draw->table->types[of].kind == kind_t::boolean ? _type(draw, kind_t::int32) : of;
                return _two(draw, node_t::less, type, of, depth);
            }
            const uint32_t parameters = draw->scope != nullptr ? draw->scope->parameter_count : 0;
            const uint32_t at = parameters > 0 ? _below(draw, parameters) : 0;
            const bool compared = parameters > 0 && !draw->scope->parameters[at].span && draw->table->types[draw->scope->parameters[at].type].kind != kind_t::function;
            const bool of_parameter = compared && _below(draw, 3) > 0;
            return _two(draw, node_t::equal, type, of_parameter ? draw->scope->parameters[at].type : _draw_scalar(draw), depth);
        }

        static uint32_t _integer(draw_t *draw, uint32_t type, uint32_t depth)
        {
            static constexpr node_t NODES[] = {node_t::wrapping_add, node_t::wrapping_subtract, node_t::wrapping_multiply, node_t::bit_and, node_t::bit_or, node_t::bit_xor, node_t::least, node_t::most};
            const kind_t kind = draw->table->types[type].kind;
            const uint32_t drawn = _below(draw, 14);
            found_t found;
            if (kind == kind_t::int32 && drawn == 0 && _find(draw, want_t::measured, 0, &found))
            {
                const uint32_t part = _read(draw, found);
                return _add(draw, node_t::length, type, 0, &part, 1);
            }
            if (kind == kind_t::int32 && drawn == 1 && _find(draw, want_t::ints, 0, &found))
            {
                uint32_t parts[2] = {_read(draw, found), 0};
                parts[1] = _expression(draw, type, 0);
                return _add(draw, node_t::sum, type, 0, parts, 2);
            }
            if (kind == kind_t::int32 && drawn == 2 && _find(draw, want_t::itself, _type(draw, kind_t::handle), &found))
            {
                const uint32_t part = _read(draw, found);
                return _add(draw, node_t::numbered, type, 0, &part, 1);
            }
            if (drawn == 3)
            {
                const uint32_t part = _expression(draw, type, depth);
                return _add(draw, node_t::inverted, type, 0, &part, 1);
            }
            if (drawn < 6 && _width(kind) > 8)
            {
                // From a narrower one of its own sign, or of none.
                const uint32_t narrower = _width(kind) == 16 ? 0 : _below(draw, _width(kind) == 32 ? 2 : 3);
                const bool to_signed = _is_signed(kind) && _below(draw, 2) == 0;
                const uint32_t first = static_cast<uint32_t>(to_signed ? kind_t::int8 : kind_t::uint8);
                const uint32_t part = _expression(draw, _type(draw, static_cast<kind_t>(first + narrower)), depth);
                return _add(draw, node_t::converted, type, 0, &part, 1);
            }
            return _two(draw, NODES[_below(draw, PYCO_SCRIPT_COUNT_OF(NODES))], type, type, depth);
        }

        // A call of a function the one being written was given that gives the type, or NONE.
        static uint32_t _call_given(draw_t *draw, uint32_t type, uint32_t depth)
        {
            for (uint32_t at = 0; draw->scope != nullptr && at < draw->scope->parameter_count; at++)
            {
                const type_t given = draw->table->types[draw->scope->parameters[at].type];
                if (given.kind == kind_t::function && given.element == type)
                {
                    uint32_t parts[2] = {};
                    for (uint32_t part = 0; part < given.length; part++)
                    {
                        parts[part] = _expression(draw, given.key, depth - 1);
                    }
                    return _add(draw, node_t::called, type, at, parts, given.length);
                }
            }
            return NONE;
        }

        static uint32_t _expression(draw_t *draw, uint32_t type, uint32_t depth)
        {
            depth = draw->table->expression_count > draw->expressions_most ? 0 : depth;
            found_t found;
            if (_below(draw, 2) == 0 && _find(draw, want_t::itself, type, &found))
            {
                return _read(draw, found);
            }
            if (depth == 0)
            {
                return _leaf(draw, type);
            }
            const uint32_t called = _below(draw, 3) == 0 ? _call_given(draw, type, depth) : NONE;
            if (called != NONE)
            {
                return called;
            }
            const type_t row = draw->table->types[type];
            const uint32_t drawn = _below(draw, 9);
            uint32_t parts[PARTS_MOST] = {};
            if (drawn == 0 && _find(draw, want_t::elements, type, &found))
            {
                parts[0] = _read(draw, found);
                parts[1] = _index(draw, draw->table->types[found.type], false);
                parts[2] = _expression(draw, type, depth - 1);
                return _add(draw, node_t::element_or, type, 0, parts, 3);
            }
            if (drawn == 1 && _find(draw, want_t::entries, type, &found))
            {
                parts[0] = _read(draw, found);
                parts[1] = _expression(draw, draw->table->types[found.type].key, 0);
                parts[2] = _expression(draw, type, depth - 1);
                return _add(draw, node_t::entry_or, type, 0, parts, 3);
            }
            if (drawn == 2 && _find(draw, want_t::held, type, &found))
            {
                parts[0] = _read(draw, found);
                parts[1] = _expression(draw, type, depth - 1);
                return _add(draw, node_t::value_or, type, 0, parts, 2);
            }
            if (drawn == 3)
            {
                parts[0] = _condition(draw, _type(draw, kind_t::boolean), depth - 1);
                parts[1] = _expression(draw, type, depth - 1);
                parts[2] = _expression(draw, type, depth - 1);
                return _add(draw, node_t::chosen, type, 0, parts, 3);
            }
            switch (row.kind)
            {
            case kind_t::boolean:
                return _condition(draw, type, depth - 1);
            case kind_t::int8:
            case kind_t::int16:
            case kind_t::int32:
            case kind_t::int64:
            case kind_t::uint8:
            case kind_t::uint16:
            case kind_t::uint32:
            case kind_t::uint64:
                return _integer(draw, type, depth - 1);
            case kind_t::float32:
            case kind_t::float64:
                if (_below(draw, 4) == 0)
                {
                    // From one whose every value it holds (03, "Conversions").
                    static constexpr kind_t FROM[] = {kind_t::int8, kind_t::uint8, kind_t::int16, kind_t::uint16, kind_t::int32, kind_t::uint32, kind_t::float32};
                    parts[0] = _expression(draw, _type(draw, FROM[_below(draw, row.kind == kind_t::float32 ? 4 : 7)]), depth - 1);
                    return _add(draw, node_t::converted, type, 0, parts, 1);
                }
                return _two(draw, static_cast<node_t>(static_cast<uint32_t>(node_t::add) + _below(draw, 3)), type, type, depth - 1);
            case kind_t::vector:
                return _below(draw, 2) == 0 ? _made(draw, type, depth) : _two(draw, static_cast<node_t>(static_cast<uint32_t>(node_t::add) + _below(draw, 3)), type, type, depth - 1);
            case kind_t::text:
                // One side a literal, so a text a loop of calls joins to itself grows by a few bytes at a time.
                parts[0] = _expression(draw, type, depth - 1);
                parts[1] = _literal(draw, type);
                if (_below(draw, 2) == 0)
                {
                    const uint32_t first = parts[0];
                    parts[0] = parts[1];
                    parts[1] = first;
                }
                return _add(draw, node_t::joined, type, 0, parts, 2);
            case kind_t::handle:
                parts[0] = _expression(draw, _type(draw, kind_t::int32), depth - 1);
                return _add(draw, node_t::handled, type, 0, parts, 1);
            case kind_t::enumeration:
                return _literal(draw, type);
            case kind_t::quaternion: // whose product is another (15)
                return _below(draw, 2) == 0 ? _made(draw, type, depth) : _two(draw, _below(draw, 2) == 0 ? node_t::add : node_t::subtract, type, type, depth - 1);
            case kind_t::integer_vector:
            case kind_t::matrix:
            case kind_t::structure:
            case kind_t::optional:
            case kind_t::fixed:
            case kind_t::array:
            case kind_t::map:
                return _made(draw, type, depth);
            case kind_t::function:
            case kind_t::result:
                break; // no expression of the table's gives one
            }
            return 0;
        }

        // ---- drawing: a function ------------------------------------------------------------------------------------

        // One statement that writes a `&mutable` parameter.
        static void _draw_writing(draw_t *draw, const function_t *function, uint32_t parameter)
        {
            table_t *table = draw->table;
            const parameter_t &of = function->parameters[parameter];
            const type_t row = table->types[of.type];
            statement_t made = {.step = step_t::write, .parameter = parameter};
            const uint32_t drawn = _below(draw, 4);
            const bool alone = (draw->by_elements >> parameter & 1) != 0;
            if (row.kind == kind_t::map && drawn > 0)
            {
                made.step = drawn == 1 ? step_t::remove : step_t::insert;
                made.at = _expression(draw, row.key, 0);
                made.value = drawn == 1 ? 0 : _expression(draw, row.element, 2);
            }
            else if (row.kind == kind_t::array && !of.span && !alone && drawn < 2)
            {
                made.step = step_t::push;
                made.value = _expression(draw, row.element, 2);
            }
            else if (of.span || alone || ((row.kind == kind_t::array || row.kind == kind_t::fixed) && drawn == 2))
            {
                made.step = step_t::write_element;
                made.at = _index(draw, of.span ? type_t{.kind = kind_t::array} : row, of.span || alone);
                made.value = _expression(draw, row.element, 2);
            }
            else
            {
                uint32_t type = of.type;
                while (made.path_count < PATH_MOST && _below(draw, 3) > 0)
                {
                    const type_t at = table->types[type];
                    const uint32_t parts = part_count(table, type);
                    if (parts == 0)
                    {
                        break;
                    }
                    const uint32_t part = _below(draw, parts);
                    made.path[made.path_count++] = part;
                    type = _part_type(draw, at, part);
                }
                made.value = _expression(draw, type, 2);
            }
            if (table->statement_count == STATEMENTS_MOST)
            {
                draw->fits = false;
                return;
            }
            table->statements[table->statement_count++] = made;
        }

        static void _add_raise(draw_t *draw, uint32_t value)
        {
            if (draw->table->statement_count == STATEMENTS_MOST)
            {
                draw->fits = false;
                return;
            }
            draw->table->statements[draw->table->statement_count++] = {.step = step_t::raise, .value = value};
        }

        static parameter_t _draw_parameter(draw_t *draw, uint32_t type)
        {
            static constexpr parameter_mode_t MODES[] = {parameter_mode_t::value, parameter_mode_t::value, parameter_mode_t::reference, parameter_mode_t::mutable_reference, parameter_mode_t::mutable_reference};
            parameter_t made = {.type = type, .mode = MODES[_below(draw, PYCO_SCRIPT_COUNT_OF(MODES))], .span = false, .writing = static_cast<writing_t>(_below(draw, 3)), .held = _below(draw, 3) == 0};
            if (made.mode == parameter_mode_t::mutable_reference && _below(draw, 3) == 0)
            {
                made.type = _type(draw, {.kind = kind_t::array, .element = _draw_type(draw, 1)}); // what a host writes most ways
            }
            made.span = draw->table->types[made.type].kind == kind_t::array && made.mode != parameter_mode_t::value && _below(draw, 2) == 0;
            made.held = made.held && !made.span && made.writing != writing_t::in_place;
            return made;
        }

        // What a function does, once its parameters and results stand: its statements, then what it gives.
        static void _draw_body(draw_t *draw, function_t *function, uint32_t fuse)
        {
            table_t *table = draw->table;
            draw->scope = function;
            function->first = table->statement_count;
            uint32_t written = 0;
            draw->by_elements = 0;
            for (uint32_t at = 0; at < function->parameter_count; at++)
            {
                parameter_t *parameter = &function->parameters[at];
                const bool writes = parameter->mode == parameter_mode_t::mutable_reference;
                written += writes ? 1 : 0;
                if (writes && !parameter->span && table->types[parameter->type].kind == kind_t::array && _below(draw, 2) == 0)
                {
                    // By its elements alone, so the block it stands in is written, which another variable may share
                    // (AQ775: among pushes and whole writes, hardly one was).
                    draw->by_elements |= 1u << at;
                    parameter->writing = is_numbers(table, table->types[parameter->type].element) && _below(draw, 3) > 0 ? writing_t::in_place : writing_t::by_element;
                    parameter->held = parameter->held && parameter->writing != writing_t::in_place;
                }
            }
            const uint32_t steps = written == 0 ? 0 : 1 + _below(draw, 4);
            const uint32_t raises_at = function->raises ? _below(draw, steps + 1) : NONE;
            for (uint32_t step = 0; step <= steps; step++)
            {
                if (step == raises_at)
                {
                    const uint32_t integer = _type(draw, kind_t::int32);
                    uint32_t parts[2] = {_add(draw, node_t::parameter, integer, fuse, nullptr, 0), 0};
                    parts[1] = _add(draw, node_t::literal, integer, _FUSE, nullptr, 0);
                    _add_raise(draw, _add(draw, node_t::equal, _type(draw, kind_t::boolean), 0, parts, 2));
                }
                if (step == steps)
                {
                    break;
                }
                uint32_t chosen = _below(draw, written);
                for (uint32_t at = 0; at < function->parameter_count; at++)
                {
                    if (function->parameters[at].mode == parameter_mode_t::mutable_reference && chosen-- == 0)
                    {
                        _draw_writing(draw, function, at);
                        break;
                    }
                }
            }
            function->count = table->statement_count - function->first;
            for (uint32_t at = 0; at < function->result_count; at++)
            {
                const type_t type = table->types[function->results[at]];
                if (type.kind != kind_t::result)
                {
                    function->gives[at] = _expression(draw, function->results[at], 2);
                    continue;
                }
                uint32_t parts[3] = {};
                parts[0] = _condition(draw, _type(draw, kind_t::boolean), 1);
                parts[1] = _expression(draw, type.element, 2);
                parts[2] = _expression(draw, type.key, 1);
                function->gives[at] = _add(draw, node_t::settled, function->results[at], 0, parts, 3);
            }
            draw->scope = nullptr;
        }

        static void _add_function(draw_t *draw, const function_t &function)
        {
            if (draw->table->function_count == FUNCTIONS_MOST)
            {
                draw->fits = false;
                return;
            }
            draw->table->functions[draw->table->function_count++] = function;
        }

        static void _draw_function(draw_t *draw)
        {
            table_t *table = draw->table;
            const uint32_t drawn = _below(draw, 16);
            function_t made = {.role = drawn < 11 ? role_t::function : drawn < 13 ? role_t::method : drawn < 15 ? role_t::getter : role_t::event, .named = true, .spelled = static_cast<spelled_t>(_below(draw, 3))};
            const uint32_t handle = _type(draw, kind_t::handle);
            if (made.role == role_t::getter)
            {
                made.effect = _below(draw, 2) == 0 ? effect_t::pure : effect_t::reads;
                made.parameter_count = 1;
                made.parameters[0] = {.type = handle, .mode = parameter_mode_t::value, .span = false, .writing = writing_t::whole, .held = _below(draw, 2) == 0};
                made.result_count = 1;
                made.results[0] = _draw_type(draw, 1);
                _draw_body(draw, &made, NONE);
                _add_function(draw, made);
                if (_below(draw, 2) == 0)
                {
                    function_t setter = {.role = role_t::setter, .effect = effect_t::writes, .named = true, .spelled = static_cast<spelled_t>(_below(draw, 3)), .parameter_count = 2, .parameters = {made.parameters[0], made.parameters[0]}};
                    setter.parameters[1].type = made.results[0];
                    _add_function(draw, setter);
                }
                return;
            }
            const bool event = made.role == role_t::event;
            made.parameter_count = _below(draw, 5);
            for (uint32_t at = 0; at < made.parameter_count; at++)
            {
                made.parameters[at] = _draw_parameter(draw, _draw_type(draw, 2));
                if (event)
                {
                    made.parameters[at].mode = parameter_mode_t::value;
                    made.parameters[at].span = false;
                }
            }
            if (made.role == role_t::method)
            {
                made.parameter_count = made.parameter_count == 0 ? 1 : made.parameter_count;
                parameter_t receiver = {.type = handle, .mode = parameter_mode_t::value, .span = false, .writing = static_cast<writing_t>(_below(draw, 3)), .held = false};
                if (table->structure_count > 0 && _below(draw, 2) == 0)
                {
                    receiver.type = _type(draw, {.kind = kind_t::structure, .index = _below(draw, table->structure_count)});
                    receiver.mode = _below(draw, 2) == 0 ? parameter_mode_t::reference : parameter_mode_t::mutable_reference;
                }
                made.parameters[0] = receiver;
            }
            bool writes = false;
            for (uint32_t at = 0; at < made.parameter_count; at++)
            {
                writes = writes || made.parameters[at].mode == parameter_mode_t::mutable_reference;
            }
            made.result_count = event ? 0 : writes ? _below(draw, RESULTS_MOST + 1) : 1 + _below(draw, RESULTS_MOST);
            for (uint32_t at = 0; at < made.result_count; at++)
            {
                made.results[at] = _draw_type(draw, 2);
            }
            if (made.result_count == 1 && _below(draw, 4) == 0)
            {
                // One that can fail, `T or E`, of two types that differ.
                const uint32_t failed = _draw_type(draw, 1);
                made.results[0] = failed != made.results[0] ? _type(draw, {.kind = kind_t::result, .element = made.results[0], .key = failed}) : made.results[0];
            }
            const uint32_t effect = _below(draw, 10);
            made.effect = effect == 0 ? effect_t::may_call_script : writes || event || effect < 4 ? effect_t::writes : effect < 7 ? effect_t::reads : effect_t::pure;
            // One in five takes a function of the script's, which it may call; it names the trap it ends by where that
            // one traps, as a limit of the oracle's makes it.
            const bool takes = !event && made.parameter_count + 2 <= PARAMETERS_MOST && _below(draw, 5) == 0;
            if (takes)
            {
                const uint32_t type = _draw_function_type(draw);
                made.parameters[made.parameter_count++] = {.type = type, .mode = parameter_mode_t::value, .span = false, .writing = writing_t::whole, .held = false};
                made.effect = effect_t::may_call_script;
                const bool fails = made.result_count == 1 && table->types[made.results[0]].kind == kind_t::result;
                if (made.result_count == 0 || (!fails && _below(draw, 2) == 0)) // so something is worked out by it
                {
                    made.result_count = made.result_count == 0 ? 1 : made.result_count;
                    made.results[0] = draw->table->types[type].element;
                }
            }
            made.raises = takes || (!event && _below(draw, 4) == 0);
            if (made.raises)
            {
                made.parameters[made.parameter_count++] = {.type = _type(draw, kind_t::int32), .mode = parameter_mode_t::value, .span = false, .writing = writing_t::whole, .held = false};
            }
            _draw_body(draw, &made, made.parameter_count - 1);
            _add_function(draw, made);
        }

        // ---- drawing: the module ------------------------------------------------------------------------------------

        static void _draw_enumeration(draw_t *draw)
        {
            static constexpr kind_t INTEGERS[] = {kind_t::int8, kind_t::int16, kind_t::int32, kind_t::int64, kind_t::uint8, kind_t::uint16, kind_t::uint32, kind_t::uint64};
            table_t *table = draw->table;
            enumeration_t made = {.integer = INTEGERS[_below(draw, PYCO_SCRIPT_COUNT_OF(INTEGERS))], .first = table->case_count, .count = 1 + _below(draw, 5)};
            const bool negative = _is_signed(made.integer) && _below(draw, 2) == 0;
            int64_t value = negative ? -static_cast<int64_t>(_below(draw, 100)) : static_cast<int64_t>(_below(draw, 3));
            for (uint32_t at = 0; at < made.count; at++)
            {
                table->cases[table->case_count++] = value;
                value += 1 + static_cast<int64_t>(_below(draw, 4) == 0 ? _below(draw, 20) : 0);
            }
            if (made.count > 1 && _below(draw, 2) == 0) // so its first case is not its least
            {
                const int64_t first = table->cases[made.first];
                table->cases[made.first] = table->cases[made.first + made.count - 1];
                table->cases[made.first + made.count - 1] = first;
            }
            table->enumerations[table->enumeration_count++] = made;
        }

        static void _draw_structure(draw_t *draw, bool named)
        {
            table_t *table = draw->table;
            structure_t made = {.first = table->field_count, .count = 1 + _below(draw, 5), .gap = _below(draw, 3) == 0 ? 1 + _below(draw, 12) : 0, .spare = _below(draw, 4) == 0 ? 1 + _below(draw, 9) : 0};
            uint32_t fields[5];
            for (uint32_t at = 0; at < made.count; at++)
            {
                fields[at] = _draw_type(draw, 1);
            }
            for (uint32_t at = 0; at < made.count; at++)
            {
                table->fields[table->field_count++] = fields[at];
            }
            table->structure_named[table->structure_count] = named;
            table->structures[table->structure_count++] = made;
            _type(draw, {.kind = kind_t::structure, .index = table->structure_count - 1}); // which its row is made by
        }

        // Whether a constant can be of the type, and hold what is drawn for it (20): no handle, and in what is made of
        // others nothing that holds a block.
        static bool _is_constant(const table_t *table, uint32_t type, bool inside)
        {
            const type_t &row = table->types[type];
            bool held = row.kind != kind_t::handle && row.kind != kind_t::array && row.kind != kind_t::map && !(inside && row.kind == kind_t::text);
            if (row.kind == kind_t::optional || row.kind == kind_t::fixed)
            {
                return _is_constant(table, row.element, true);
            }
            for (uint32_t field = 0; row.kind == kind_t::structure && field < table->structures[row.index].count && held; field++)
            {
                held = _is_constant(table, table->fields[table->structures[row.index].first + field], true);
            }
            return held;
        }

        static void _set_texts(table_t *table);

        bool draw_module(test::random_t *random, uint32_t functions, table_t *table)
        {
            *table = {};
            _set_texts(table);
            draw_t draw = {.random = random, .table = table, .scope = nullptr, .expressions_most = 0, .fits = true};
            const uint32_t integer = _type(&draw, kind_t::int32);
            const uint32_t handle = _type(&draw, kind_t::handle);
            // The three each module has, which its twins and its values are written by.
            const uint32_t literal = _add(&draw, node_t::literal, _type(&draw, kind_t::boolean), 1, nullptr, 0);
            _add_raise(&draw, literal);
            _add_function(&draw, {.role = role_t::raiser, .effect = effect_t::pure, .raises = true, .named = true, .first = 0, .count = 1});
            const uint32_t number = _add(&draw, node_t::parameter, integer, 0, nullptr, 0);
            _add_function(&draw, {.role = role_t::maker, .effect = effect_t::pure, .named = true, .spelled = spelled_t::parts, .parameter_count = 1, .parameters = {{.type = integer}}, .result_count = 1, .results = {handle}, .gives = {_add(&draw, node_t::handled, handle, 0, &number, 1)}});
            const uint32_t thing = _add(&draw, node_t::parameter, handle, 0, nullptr, 0);
            _add_function(&draw, {.role = role_t::reader, .effect = effect_t::pure, .named = true, .spelled = spelled_t::texts, .parameter_count = 1, .parameters = {{.type = handle}}, .result_count = 1, .results = {integer}, .gives = {_add(&draw, node_t::numbered, integer, 0, &thing, 1)}});
            for (uint32_t left = _below(&draw, ENUMERATIONS_MOST); left > 0; left--)
            {
                _draw_enumeration(&draw);
            }
            const uint32_t structures = _below(&draw, STRUCTURES_MOST);
            for (uint32_t index = 0; index < structures; index++)
            {
                _draw_structure(&draw, true);
            }
            for (uint32_t index = 0; index < functions && draw.fits; index++)
            {
                // A share of the table each, so one deep function leaves the others room.
                draw.expressions_most = table->expression_count + (EXPRESSIONS_MOST / 2) / functions;
                _draw_function(&draw);
            }
            draw.expressions_most = EXPRESSIONS_MOST / 4 * 3;
            for (uint32_t index = 0; index < CONSTANTS_MOST && draw.fits; index++)
            {
                uint32_t type = _draw_type(&draw, 1);
                type = _is_constant(table, type, false) ? type : _draw_scalar(&draw);
                table->constants[table->constant_count++] = {.type = type, .value = _leaf(&draw, type), .named = index + 1 < CONSTANTS_MOST};
            }
            // What the program names nowhere: a struct, and a function over it.
            const uint32_t spare = table->structure_count;
            _draw_structure(&draw, false);
            const uint32_t type = _type(&draw, {.kind = kind_t::structure, .index = spare});
            _add_function(&draw, {.role = role_t::function, .effect = effect_t::pure, .named = false, .spelled = static_cast<spelled_t>(_below(&draw, 3)), .parameter_count = 1, .parameters = {{.type = type, .mode = parameter_mode_t::reference}}, .result_count = 1, .results = {integer}, .gives = {_add(&draw, node_t::literal, integer, 1, nullptr, 0)}});
            table->order = test::next(random);
            return draw.fits;
        }

        // A value of the type that depends on how often the module was written.
        static uint32_t _counting(draw_t *draw, uint32_t type)
        {
            const uint32_t integer = _type(draw, kind_t::int32);
            const uint32_t boolean = _type(draw, kind_t::boolean);
            uint32_t parts[3] = {_add(draw, node_t::counted, integer, 0, nullptr, 0), 0, 0};
            if (type == integer)
            {
                parts[1] = _expression(draw, type, 1);
                return _add(draw, node_t::wrapping_add, type, 0, parts, 2);
            }
            parts[1] = _add(draw, node_t::literal, integer, 1 + _below(draw, 12), nullptr, 0);
            const uint32_t before = _add(draw, node_t::less, boolean, 0, parts, 2);
            if (type == boolean)
            {
                return before;
            }
            parts[0] = before;
            parts[1] = _expression(draw, type, 1);
            parts[2] = _expression(draw, type, 1);
            return _add(draw, node_t::chosen, type, 0, parts, 3);
        }

        bool add_mixed(test::random_t *random, const kind_t *kinds, uint32_t kind_count, table_t *table, mixed_t *mixed)
        {
            *mixed = {};
            draw_t draw = {.random = random, .table = table, .scope = nullptr, .expressions_most = table->expression_count + 150, .fits = true};
            const uint32_t count = 2 + _below(&draw, MIXED_MOST - 1);
            for (uint32_t index = 0; index < count; index++)
            {
                // One of each effect at least where there are three: what a read gives moves only by a write.
                const effect_t EFFECTS[] = {effect_t::writes, effect_t::reads, effect_t::pure};
                function_t made = {.role = role_t::function, .effect = EFFECTS[index < 3 ? index : _below(&draw, 3)], .named = true, .apart = true, .spelled = static_cast<spelled_t>(_below(&draw, 3)), .parameter_count = 1 + _below(&draw, 3)};
                for (uint32_t at = 0; at < made.parameter_count; at++)
                {
                    const uint32_t mode = _below(&draw, made.effect == effect_t::writes ? 4 : 3);
                    made.parameters[at] = {.type = _type(&draw, kinds[_below(&draw, kind_count)]), .mode = mode < 2 ? parameter_mode_t::value : mode == 2 ? parameter_mode_t::reference : parameter_mode_t::mutable_reference, .span = false, .writing = writing_t::whole, .held = _below(&draw, 3) == 0};
                }
                made.result_count = 1;
                made.results[0] = _type(&draw, kinds[_below(&draw, kind_count)]);
                made.first = table->statement_count;
                draw.scope = &made;
                for (uint32_t at = 0; at < made.parameter_count; at++)
                {
                    if (made.parameters[at].mode == parameter_mode_t::mutable_reference)
                    {
                        _draw_writing(&draw, &made, at);
                    }
                }
                made.count = table->statement_count - made.first;
                made.gives[0] = made.effect == effect_t::pure ? _expression(&draw, made.results[0], 2) : _counting(&draw, made.results[0]);
                draw.scope = nullptr;
                mixed->functions[mixed->count++] = table->function_count;
                _add_function(&draw, made);
            }
            const uint32_t handle = _type(&draw, kind_t::handle);
            const uint32_t integer = _type(&draw, kind_t::int32);
            function_t getter = {.role = role_t::getter, .effect = effect_t::reads, .named = true, .apart = true, .spelled = static_cast<spelled_t>(_below(&draw, 3)), .parameter_count = 1, .parameters = {{.type = handle}}, .result_count = 1, .results = {integer}};
            draw.scope = &getter;
            getter.gives[0] = _counting(&draw, integer);
            draw.scope = nullptr;
            mixed->property = table->function_count;
            _add_function(&draw, getter);
            _add_function(&draw, {.role = role_t::setter, .effect = effect_t::writes, .named = true, .apart = true, .spelled = static_cast<spelled_t>(_below(&draw, 3)), .parameter_count = 2, .parameters = {{.type = handle}, {.type = integer}}});
            function_t event = {.role = role_t::event, .effect = effect_t::writes, .named = true, .apart = true, .spelled = static_cast<spelled_t>(_below(&draw, 3)), .parameter_count = 1 + _below(&draw, 3)};
            for (uint32_t at = 0; at < event.parameter_count; at++)
            {
                event.parameters[at].type = _type(&draw, kinds[_below(&draw, kind_count)]);
            }
            mixed->event = table->function_count;
            _add_function(&draw, event);
            return draw.fits;
        }

        // ---- the script's text --------------------------------------------------------------------------------------

        namespace
        {
            struct writer_t
            {
                core::string_builder_t *out;
                module_text_t *text;
                const table_t *table;
                const char *prefix; // of the parameters' names, `a` for `a0`; null in `h_<n>`, whose one is `n`
                bool kept;
                uint32_t captured = NONE; // in an inline function given to the host's, the one that is `n`, which it captures
            };
        } // namespace

        __attribute__((format(printf, 2, 3))) static void _say(writer_t *writer, const char *format, ...)
        {
            char text[512];
            va_list values;
            va_start(values, format);
            const int32_t length = vsnprintf(text, sizeof(text), format, values);
            va_end(values);
            PYCO_SCRIPT_ASSERT(length >= 0 && length < static_cast<int32_t>(sizeof(text)), "a line of the module's text in its room");
            writer->kept = writer->kept && core::append(writer->out, {.data = text, .length = static_cast<uint32_t>(length)});
        }

        // A type as the script names it. The host's rows are named by code of their own (`drawn_module::spell`).
        static void _write_type(writer_t *writer, uint32_t type)
        {
            const type_t &row = writer->table->types[type];
            switch (row.kind)
            {
            case kind_t::boolean:
                _say(writer, "bool");
                return;
            case kind_t::int8:
            case kind_t::int16:
            case kind_t::int64:
                _say(writer, "int%u", _width(row.kind));
                return;
            case kind_t::int32:
                _say(writer, "int");
                return;
            case kind_t::uint8:
            case kind_t::uint16:
            case kind_t::uint32:
            case kind_t::uint64:
                _say(writer, "uint%u", _width(row.kind));
                return;
            case kind_t::float32:
                _say(writer, "float");
                return;
            case kind_t::float64:
                _say(writer, "float64");
                return;
            case kind_t::vector:
                _say(writer, "vec%u", row.length);
                return;
            case kind_t::integer_vector:
                _say(writer, "ivec%u", row.length);
                return;
            case kind_t::quaternion:
                _say(writer, "quat");
                return;
            case kind_t::matrix:
                _say(writer, "mat%u", row.length);
                return;
            case kind_t::text:
                _say(writer, "string");
                return;
            case kind_t::structure:
                _say(writer, "game.s_%u", row.index);
                return;
            case kind_t::enumeration:
                _say(writer, "game.e_%u", row.index);
                return;
            case kind_t::handle:
                _say(writer, "game.thing");
                return;
            case kind_t::optional:
                _say(writer, "?");
                _write_type(writer, row.element);
                return;
            case kind_t::fixed:
                _say(writer, "[%u]", row.length);
                _write_type(writer, row.element);
                return;
            case kind_t::array:
                _say(writer, "[]");
                _write_type(writer, row.element);
                return;
            case kind_t::map:
                _say(writer, "[");
                _write_type(writer, row.key);
                _say(writer, ": ");
                _write_type(writer, row.element);
                _say(writer, "]");
                return;
            case kind_t::function:
                _say(writer, "function(");
                _write_type(writer, row.key);
                if (row.length > 1)
                {
                    _say(writer, ", ");
                    _write_type(writer, row.key);
                }
                _say(writer, ") ");
                _write_type(writer, row.element);
                return;
            case kind_t::result:
                _write_type(writer, row.element);
                _say(writer, " or ");
                _write_type(writer, row.key);
                return;
            }
        }

        static uint32_t _role_of(const table_t *table, role_t role)
        {
            uint32_t at = 0;
            while (table->functions[at].role != role)
            {
                at++;
            }
            return at;
        }

        static void _write_literal(writer_t *writer, const expression_t &row)
        {
            const type_t &type = writer->table->types[row.type];
            if (type.kind == kind_t::boolean)
            {
                _say(writer, "%s", row.bits != 0 ? "true" : "false");
            }
            else if (type.kind == kind_t::text)
            {
                _say(writer, "\"%s\"", writer->table->texts[row.bits]);
            }
            else if (type.kind == kind_t::enumeration)
            {
                _say(writer, "game.e_%u.c_%u", type.index, static_cast<uint32_t>(row.bits));
            }
            else if (_is_integer(type.kind))
            {
                _write_type(writer, row.type);
                if (_is_signed(type.kind))
                {
                    _say(writer, "(%lld)", static_cast<long long>(row.bits));
                }
                else
                {
                    _say(writer, "(%llu)", static_cast<unsigned long long>(row.bits));
                }
            }
            else
            {
                float64_t value = 0.0;
                float32_t single = 0.0f;
                memcpy(&single, &row.bits, sizeof(single));
                memcpy(&value, &row.bits, sizeof(value));
                _write_type(writer, row.type);
                _say(writer, "(%.2f)", type.kind == kind_t::float64 ? value : static_cast<float64_t>(single));
            }
        }

        // The infix operator or the function of an operation on two values; null for any other.
        static const char *_operator(node_t node, const char **function)
        {
            *function = nullptr;
            switch (node)
            {
            case node_t::add:
            case node_t::joined:
                return "+";
            case node_t::subtract:
                return "-";
            case node_t::multiply:
                return "*";
            case node_t::bit_and:
                return "&";
            case node_t::bit_or:
                return "|";
            case node_t::bit_xor:
                return "^";
            case node_t::equal:
                return "==";
            case node_t::less:
                return "<";
            case node_t::both:
                return "&&";
            case node_t::either:
                return "||";
            case node_t::value_or:
                return "??";
            case node_t::wrapping_add:
                *function = "wrapping_add";
                return nullptr;
            case node_t::wrapping_subtract:
                *function = "wrapping_sub";
                return nullptr;
            case node_t::wrapping_multiply:
                *function = "wrapping_mul";
                return nullptr;
            case node_t::least:
                *function = "min";
                return nullptr;
            case node_t::most:
                *function = "max";
                return nullptr;
            case node_t::literal:
            case node_t::parameter:
            case node_t::field:
            case node_t::part:
            case node_t::length:
            case node_t::element_or:
            case node_t::entry_or:
            case node_t::sum:
            case node_t::opposite:
            case node_t::inverted:
            case node_t::converted:
            case node_t::chosen:
            case node_t::made:
            case node_t::standing:
            case node_t::handled:
            case node_t::numbered:
            case node_t::counted:
            case node_t::called:
            case node_t::settled:
                return nullptr;
            }
            return nullptr;
        }

        // A part of a value of `kind`: an element, a column or a component.
        static void _write_part(writer_t *writer, kind_t kind, uint32_t part)
        {
            if (kind == kind_t::fixed || kind == kind_t::matrix)
            {
                _say(writer, kind == kind_t::fixed ? "[%u]" : ".c%u", part);
                return;
            }
            _say(writer, ".%c", "xyzw"[part]);
        }

        // An expression, each operation in parentheses. A literal of an array, a map, a fixed array or an optional is
        // given its type by its type's helper, but where it stands in another literal, which gives it one.
        static void _write_expression(writer_t *writer, uint32_t index, bool inside)
        {
            const table_t *table = writer->table;
            const expression_t &row = table->expressions[index];
            const type_t &type = table->types[row.type];
            const char *function = nullptr;
            const char *infix = _operator(row.node, &function);
            if (infix != nullptr || function != nullptr)
            {
                _say(writer, "%s(", function != nullptr ? function : "");
                _write_expression(writer, row.parts[0], false);
                if (infix != nullptr)
                {
                    _say(writer, " %s ", infix);
                }
                else
                {
                    _say(writer, ", ");
                }
                _write_expression(writer, row.parts[1], false);
                _say(writer, ")");
                return;
            }
            switch (row.node)
            {
            case node_t::literal:
                _write_literal(writer, row);
                return;
            case node_t::parameter:
                if (writer->prefix == nullptr || row.bits == writer->captured)
                {
                    _say(writer, "n");
                    return;
                }
                _say(writer, "%s%u", writer->prefix, static_cast<uint32_t>(row.bits));
                return;
            case node_t::field:
                _write_expression(writer, row.parts[0], false);
                _say(writer, ".a_%u", static_cast<uint32_t>(row.bits));
                return;
            case node_t::part:
                _write_expression(writer, row.parts[0], false);
                _write_part(writer, table->types[table->expressions[row.parts[0]].type].kind, static_cast<uint32_t>(row.bits));
                return;
            case node_t::length:
                _write_expression(writer, row.parts[0], false);
                _say(writer, ".length()");
                return;
            case node_t::element_or:
                _say(writer, "(if ");
                _write_expression(writer, row.parts[1], false);
                _say(writer, " >= 0 && ");
                _write_expression(writer, row.parts[1], false);
                _say(writer, " < ");
                _write_expression(writer, row.parts[0], false);
                _say(writer, ".length() then ");
                _write_expression(writer, row.parts[0], false);
                _say(writer, "[");
                _write_expression(writer, row.parts[1], false);
                _say(writer, "] else ");
                _write_expression(writer, row.parts[2], false);
                _say(writer, ")");
                return;
            case node_t::entry_or:
                _say(writer, "(");
                _write_expression(writer, row.parts[0], false);
                _say(writer, "[");
                _write_expression(writer, row.parts[1], false);
                _say(writer, "] ?? ");
                _write_expression(writer, row.parts[2], false);
                _say(writer, ")");
                return;
            case node_t::sum:
                writer->text->sums = true;
                _say(writer, "own_sum(");
                _write_expression(writer, row.parts[0], false);
                _say(writer, ", ");
                _write_expression(writer, row.parts[1], false);
                _say(writer, ")");
                return;
            case node_t::opposite:
            case node_t::inverted:
                _say(writer, "(%c", row.node == node_t::opposite ? '!' : '~');
                _write_expression(writer, row.parts[0], false);
                _say(writer, ")");
                return;
            case node_t::converted:
                _write_type(writer, row.type);
                _say(writer, "(");
                _write_expression(writer, row.parts[0], false);
                _say(writer, ")");
                return;
            case node_t::chosen:
                _say(writer, "(if ");
                _write_expression(writer, row.parts[0], false);
                _say(writer, " then ");
                _write_expression(writer, row.parts[1], false);
                _say(writer, " else ");
                _write_expression(writer, row.parts[2], false);
                _say(writer, ")");
                return;
            case node_t::handled:
            case node_t::numbered:
                _say(writer, "game.f_%u(", _role_of(table, row.node == node_t::handled ? role_t::maker : role_t::reader));
                _write_expression(writer, row.parts[0], false);
                _say(writer, ")");
                return;
            case node_t::standing:
                if (type.kind == kind_t::text)
                {
                    _say(writer, "\"\"");
                    return;
                }
                _write_type(writer, row.type);
                _say(writer, "{}");
                return;
            case node_t::called:
                _say(writer, "%s%u(", writer->prefix, static_cast<uint32_t>(row.bits));
                for (uint32_t at = 0; at < row.count; at++)
                {
                    _say(writer, "%s", at > 0 ? ", " : "");
                    _write_expression(writer, row.parts[at], false);
                }
                _say(writer, ")");
                return;
            case node_t::made:
                break;
            case node_t::settled: // a `return`'s and a `fail`'s, by who writes the function
                return;
            case node_t::value_or:
            case node_t::add:
            case node_t::subtract:
            case node_t::multiply:
            case node_t::wrapping_add:
            case node_t::wrapping_subtract:
            case node_t::wrapping_multiply:
            case node_t::bit_and:
            case node_t::bit_or:
            case node_t::bit_xor:
            case node_t::least:
            case node_t::most:
            case node_t::equal:
            case node_t::less:
            case node_t::both:
            case node_t::either:
            case node_t::joined:
                return; // above
            case node_t::counted:
                PYCO_SCRIPT_ASSERT(false, "a function that counts its host's writes has no twin");
                return;
            }
            const bool list = type.kind == kind_t::fixed || type.kind == kind_t::array || type.kind == kind_t::map;
            if (row.count == 0)
            {
                _write_type(writer, row.type);
                _say(writer, "{}");
                return;
            }
            const bool helped = !inside && (list || type.kind == kind_t::optional);
            if (helped)
            {
                writer->text->needed[row.type] = true;
                _say(writer, "own_t%u(", row.type);
            }
            if (!list && type.kind != kind_t::optional)
            {
                _write_type(writer, row.type);
            }
            _say(writer, "%s", type.kind == kind_t::structure ? " { " : list ? "[" : type.kind == kind_t::optional ? "" : "(");
            for (uint32_t at = 0; at < row.count; at++)
            {
                _say(writer, "%s", at == 0 ? "" : type.kind == kind_t::map && at % 2 == 1 ? ": " : ", ");
                if (type.kind == kind_t::structure)
                {
                    _say(writer, ".a_%u = ", at);
                }
                _write_expression(writer, row.parts[at], true);
            }
            _say(writer, "%s%s", type.kind == kind_t::structure ? " }" : list ? "]" : type.kind == kind_t::optional ? "" : ")", helped ? ")" : "");
        }

        // ---- a twin -------------------------------------------------------------------------------------------------

        static const char *_marker(const parameter_t &parameter)
        {
            return parameter.mode == parameter_mode_t::reference ? "&" : parameter.mode == parameter_mode_t::mutable_reference ? "&mutable " : "";
        }

        static void _write_parameter_type(writer_t *writer, const parameter_t &parameter)
        {
            if (!parameter.span)
            {
                _write_type(writer, parameter.type);
                return;
            }
            _say(writer, "span[");
            _write_type(writer, writer->table->types[parameter.type].element);
            _say(writer, "]");
        }

        // A function's parameters from the `first` on, named or as its type has them, without their parentheses.
        static void _write_parameters(writer_t *writer, const function_t &function, uint32_t first, bool named, const char *prefix = "a")
        {
            for (uint32_t at = first; at < function.parameter_count; at++)
            {
                _say(writer, "%s%s", at > first ? ", " : "", _marker(function.parameters[at]));
                if (named)
                {
                    _say(writer, "%s%u ", prefix, at);
                }
                _write_parameter_type(writer, function.parameters[at]);
            }
        }

        // Its results, after a space, or nothing.
        static void _write_results(writer_t *writer, const function_t &function)
        {
            _say(writer, "%s", function.result_count > 1 ? " (" : function.result_count == 1 ? " " : "");
            for (uint32_t at = 0; at < function.result_count; at++)
            {
                _say(writer, "%s", at > 0 ? ", " : "");
                _write_type(writer, function.results[at]);
            }
            _say(writer, "%s", function.result_count > 1 ? ")" : "");
        }

        static void _write_statement(writer_t *writer, const function_t &function, const statement_t &row, uint32_t number)
        {
            const table_t *table = writer->table;
            uint32_t type = function.parameters[row.parameter].type;
            switch (row.step)
            {
            case step_t::write:
                _say(writer, "    a%u", row.parameter);
                for (uint32_t step = 0; step < row.path_count; step++)
                {
                    const type_t &at = table->types[type];
                    if (at.kind == kind_t::structure)
                    {
                        _say(writer, ".a_%u", row.path[step]);
                        type = table->fields[table->structures[at.index].first + row.path[step]];
                    }
                    else
                    {
                        _write_part(writer, at.kind, row.path[step]);
                        type = at.element; // read on only in a fixed array and a matrix, whose parts have parts
                    }
                }
                _say(writer, " = ");
                _write_expression(writer, row.value, false);
                _say(writer, "\n");
                return;
            case step_t::write_element:
                _say(writer, "    at%u := ", number);
                _write_expression(writer, row.at, false);
                _say(writer, "\n    if at%u >= 0 && at%u < a%u.length() {\n        a%u[at%u] = ", number, number, row.parameter, row.parameter, number);
                _write_expression(writer, row.value, false);
                _say(writer, "\n    }\n");
                return;
            case step_t::push:
                _say(writer, "    a%u.push(", row.parameter);
                _write_expression(writer, row.value, false);
                _say(writer, ")\n");
                return;
            case step_t::insert:
                _say(writer, "    a%u[", row.parameter);
                _write_expression(writer, row.at, false);
                _say(writer, "] = ");
                _write_expression(writer, row.value, false);
                _say(writer, "\n");
                return;
            case step_t::remove:
                _say(writer, "    _ = a%u.remove(", row.parameter);
                _write_expression(writer, row.at, false);
                _say(writer, ")\n");
                return;
            case step_t::raise:
                _say(writer, "    if ");
                _write_expression(writer, row.value, false);
                _say(writer, " {\n        game.f_%u()\n    }\n", _role_of(table, role_t::raiser));
                return;
            }
        }

        static bool _has_twin(const function_t &function)
        {
            return function.named && !function.apart && (function.role == role_t::function || function.role == role_t::method || function.role == role_t::getter);
        }

        bool write_twins(core::string_builder_t *out, module_text_t *text)
        {
            const table_t *table = text->table;
            writer_t writer = {.out = out, .text = text, .table = table, .prefix = "a", .kept = true};
            for (uint32_t index = 0; index < table->function_count; index++)
            {
                const function_t &function = table->functions[index];
                if (!_has_twin(function))
                {
                    continue;
                }
                _say(&writer, "own_%u :: function(", index);
                _write_parameters(&writer, function, 0, true);
                _say(&writer, ")");
                _write_results(&writer, function);
                _say(&writer, " {\n");
                for (uint32_t at = 0; at < function.count; at++)
                {
                    _write_statement(&writer, function, table->statements[function.first + at], at);
                }
                for (uint32_t at = 0; at < function.result_count; at++)
                {
                    const expression_t &gives = table->expressions[function.gives[at]];
                    const bool settles = gives.node == node_t::settled;
                    if (settles)
                    {
                        _say(&writer, "    if (");
                        _write_expression(&writer, gives.parts[0], false);
                        _say(&writer, ") {\n        fail ");
                        _write_expression(&writer, gives.parts[2], false);
                        _say(&writer, "\n    }\n");
                    }
                    _say(&writer, "%s", at == 0 ? "    return " : ", ");
                    _write_expression(&writer, settles ? gives.parts[1] : function.gives[at], false);
                }
                _say(&writer, "%s}\n\n", function.result_count > 0 ? "\n" : "");
            }
            _say(&writer, "own_constants :: function() int {\n");
            for (uint32_t index = 0; index < table->constant_count; index++)
            {
                if (table->constants[index].named)
                {
                    _say(&writer, "    if (game.C_%u != ", index);
                    _write_expression(&writer, table->constants[index].value, false);
                    _say(&writer, ") {\n        return %u\n    }\n", index + 1);
                }
            }
            _say(&writer, "    return 0\n}\n\n");
            return writer.kept;
        }

        bool write_helpers(core::string_builder_t *out, const module_text_t *text)
        {
            module_text_t copied = *text;
            writer_t writer = {.out = out, .text = &copied, .table = text->table, .prefix = "a", .kept = true};
            for (uint32_t type = 0; type < text->table->type_count; type++)
            {
                if (text->needed[type])
                {
                    _say(&writer, "own_t%u :: function(value ", type);
                    _write_type(&writer, type);
                    _say(&writer, ") ");
                    _write_type(&writer, type);
                    _say(&writer, " {\n    return value\n}\n\n");
                }
            }
            if (text->sums)
            {
                _say(&writer, "own_sum :: function(&values span[int], first int) int {\n    total := first\n    for value in values {\n        total = wrapping_add(total, value)\n    }\n    return total\n}\n\n");
            }
            return writer.kept;
        }

        // ---- a pair of calls ----------------------------------------------------------------------------------------

        bool form_fits(const table_t *table, uint32_t index, uint32_t form)
        {
            const function_t &function = table->functions[index];
            const host_form_t of = static_cast<host_form_t>(form);
            if (function.role == role_t::event)
            {
                return !function.apart && (of == host_form_t::locals || of == host_form_t::fields || of == host_form_t::elements || of == host_form_t::looped);
            }
            bool writes = false;
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                writes = writes || function.parameters[at].mode == parameter_mode_t::mutable_reference;
            }
            const bool of_handle = function.role == role_t::method && table->types[function.parameters[0].type].kind == kind_t::handle;
            bool takes = false; // a function, which no field, element or variable holds and no value of a function takes
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                takes = takes || table->types[function.parameters[at].type].kind == kind_t::function;
            }
            if (takes && of != host_form_t::locals && of != host_form_t::temporaries && of != host_form_t::looped && of != host_form_t::lent_on && of != host_form_t::generic && of != host_form_t::deferred)
            {
                return false;
            }
            return _has_twin(function) && (of != host_form_t::deferred || writes) && (of != host_form_t::valued || function.role == role_t::function) && (of != host_form_t::interface || of_handle) && (of != host_form_t::fields || function.parameter_count > 0);
        }

        // How the arguments of a call are written: `<before><n><after>`, as `held.a_<n>` or `x_<n>[0]`.
        struct arguments_t
        {
            const char *before;
            const char *after;
            const uint32_t *written; // or by an expression of the table's, for each that isn't NONE
        };

        static void _write_argument(writer_t *writer, const parameter_t &parameter, uint32_t at, const arguments_t &arguments, bool marked)
        {
            const type_t &given = writer->table->types[parameter.type];
            if (given.kind == kind_t::function && arguments.written != nullptr)
            {
                // The script's function, written where the call stands: of its own parameters, and of `n`, captured.
                _say(writer, "function(c0 ");
                _write_type(writer, given.key);
                if (given.length > 1)
                {
                    _say(writer, ", c1 ");
                    _write_type(writer, given.key);
                }
                _say(writer, ") ");
                _write_type(writer, given.element);
                _say(writer, " { return ");
                const char *prefix = writer->prefix;
                writer->prefix = "c";
                writer->captured = given.length;
                _write_expression(writer, arguments.written[at], false);
                writer->prefix = prefix;
                writer->captured = NONE;
                _say(writer, " }");
                return;
            }
            if (arguments.written != nullptr && arguments.written[at] != NONE)
            {
                _write_expression(writer, arguments.written[at], false);
                return;
            }
            _say(writer, "%s%s%u%s", marked && parameter.mode == parameter_mode_t::mutable_reference ? "&mutable " : "", arguments.before, at, arguments.after);
        }

        // The arguments from the `first` on, in parentheses.
        static void _write_arguments(writer_t *writer, const function_t &function, uint32_t first, const arguments_t &arguments, const char *before = "")
        {
            _say(writer, "(%s", before);
            for (uint32_t at = first; at < function.parameter_count; at++)
            {
                _say(writer, "%s", at > first || before[0] != 0 ? ", " : "");
                _write_argument(writer, function.parameters[at], at, arguments, true);
            }
            _say(writer, ")");
        }

        // A call of the module's function, or of its twin.
        static void _write_call(writer_t *writer, uint32_t index, bool own, const arguments_t &arguments)
        {
            const function_t &function = writer->table->functions[index];
            if (own || function.role == role_t::function || function.role == role_t::event)
            {
                _say(writer, "%s%u", own ? "own_" : "game.f_", index);
                _write_arguments(writer, function, 0, arguments);
                return;
            }
            _write_argument(writer, function.parameters[0], 0, arguments, false);
            _say(writer, ".%s%u", function.role == role_t::getter ? "p_" : "f_", index);
            if (function.role == role_t::method)
            {
                _write_arguments(writer, function, 1, arguments);
            }
        }

        static void _write_names(writer_t *writer, const char *prefix, uint32_t count)
        {
            for (uint32_t at = 0; at < count; at++)
            {
                _say(writer, "%s%s%u", at > 0 ? ", " : "", prefix, at);
            }
        }

        // The declarations a form stands on, for one side: what holds the call, `w_<number>` or `v_<number>`.
        static void _write_form(writer_t *writer, uint32_t number, uint32_t index, host_form_t form, bool own)
        {
            const function_t &function = writer->table->functions[index];
            const char name = own ? 'v' : 'w';
            const char *gives = function.result_count > 0 ? "return " : "";
            constexpr arguments_t PARAMETERS = {.before = "a", .after = "", .written = nullptr};
            switch (form)
            {
            case host_form_t::locals:
            case host_form_t::temporaries:
            case host_form_t::elements:
            case host_form_t::looped:
            case host_form_t::count:
                return;
            case host_form_t::fields:
            case host_form_t::method:
                if (!own)
                {
                    _say(writer, "g_%u :: struct {\n", number);
                    for (uint32_t at = 0; at < function.parameter_count; at++)
                    {
                        _say(writer, "    a%u ", at);
                        _write_type(writer, function.parameters[at].type);
                        _say(writer, ",\n");
                    }
                    _say(writer, "}\n\n");
                }
                if (form == host_form_t::method)
                {
                    constexpr arguments_t FIELDS = {.before = "this.a", .after = "", .written = nullptr};
                    _say(writer, "g_%u.%s :: mutable function()", number, own ? "own" : "go");
                    _write_results(writer, function);
                    _say(writer, " {\n    %s", gives);
                    _write_call(writer, index, own, FIELDS);
                    _say(writer, "\n}\n\n");
                }
                return;
            case host_form_t::deferred:
                _say(writer, "%c_%u :: function(", name, number);
                _write_parameters(writer, function, 0, true);
                _say(writer, ") {\n    defer {\n        ");
                for (uint32_t at = 0; at < function.result_count; at++)
                {
                    _say(writer, "_%s", at + 1 < function.result_count ? ", " : " = ");
                }
                _write_call(writer, index, own, PARAMETERS);
                _say(writer, "\n    }\n}\n\n");
                return;
            case host_form_t::lent_on:
            case host_form_t::generic:
                _say(writer, "%c_%u :: function%s(%s", name, number, form == host_form_t::generic ? "[Z]" : "", form == host_form_t::generic ? function.parameter_count > 0 ? "_z Z, " : "_z Z" : "");
                _write_parameters(writer, function, 0, true);
                _say(writer, ")");
                _write_results(writer, function);
                _say(writer, " {\n    %s", gives);
                _write_call(writer, index, own, PARAMETERS);
                _say(writer, "\n}\n\n");
                return;
            case host_form_t::inlined:
            case host_form_t::valued:
                if (!own) // one for both sides
                {
                    _say(writer, "w_%u :: function(go function(", number);
                    _write_parameters(writer, function, 0, false);
                    _say(writer, ")");
                    _write_results(writer, function);
                    _say(writer, "%s", function.parameter_count > 0 ? ", " : "");
                    _write_parameters(writer, function, 0, true);
                    _say(writer, ")");
                    _write_results(writer, function);
                    _say(writer, " {\n    %sgo", gives);
                    _write_arguments(writer, function, 0, PARAMETERS);
                    _say(writer, "\n}\n\n");
                }
                return;
            case host_form_t::interface:
                if (own)
                {
                    return;
                }
                _say(writer, "i_%u :: interface {\n    f_%u :: function(", number, index);
                _write_parameters(writer, function, 1, true);
                _say(writer, ")");
                _write_results(writer, function);
                _say(writer, ",\n}\n\nw_%u :: function(who i_%u%s", number, number, function.parameter_count > 1 ? ", " : "");
                _write_parameters(writer, function, 1, true);
                _say(writer, ")");
                _write_results(writer, function);
                _say(writer, " {\n    %swho.f_%u", gives, index);
                _write_arguments(writer, function, 1, PARAMETERS);
                _say(writer, "\n}\n\n");
                return;
            }
        }

        // The call of a form, on one side's arguments: those of the locals `a_<n>`, or of `b_<n>` for the twin's.
        static void _write_through(writer_t *writer, uint32_t number, uint32_t index, host_form_t form, bool own, const uint32_t *written)
        {
            const function_t &function = writer->table->functions[index];
            const arguments_t locals = {.before = own ? "b" : "a", .after = "", .written = written};
            switch (form)
            {
            case host_form_t::locals:
            case host_form_t::temporaries:
            case host_form_t::looped:
            case host_form_t::count:
                _write_call(writer, index, own, locals);
                return;
            case host_form_t::fields:
                _write_call(writer, index, own, {.before = own ? "kept.a" : "held.a", .after = "", .written = nullptr});
                return;
            case host_form_t::elements:
                _write_call(writer, index, own, {.before = own ? "y" : "x", .after = "[0]", .written = nullptr});
                return;
            case host_form_t::method:
                _say(writer, own ? "kept.own()" : "held.go()");
                return;
            case host_form_t::deferred:
            case host_form_t::lent_on:
            case host_form_t::generic:
                _say(writer, "%c_%u", own ? 'v' : 'w', number);
                _write_arguments(writer, function, 0, locals, form == host_form_t::generic ? "n" : "");
                return;
            case host_form_t::inlined:
            case host_form_t::valued:
                _say(writer, "w_%u(", number);
                if (form == host_form_t::valued)
                {
                    _say(writer, "%s%u", own ? "own_" : "game.f_", index);
                }
                else
                {
                    _say(writer, "function(");
                    _write_parameters(writer, function, 0, true, "c");
                    _say(writer, ")");
                    _write_results(writer, function);
                    _say(writer, " { %s", function.result_count > 0 ? "return " : "");
                    _write_call(writer, index, own, {.before = "c", .after = "", .written = nullptr});
                    _say(writer, " }");
                }
                for (uint32_t at = 0; at < function.parameter_count; at++)
                {
                    _say(writer, ", ");
                    _write_argument(writer, function.parameters[at], at, locals, true);
                }
                _say(writer, ")");
                return;
            case host_form_t::interface:
                if (own)
                {
                    _write_call(writer, index, own, locals);
                    return;
                }
                _say(writer, "w_%u", number);
                {
                    // The handle becomes the interface's value here.
                    _write_arguments(writer, function, 0, locals);
                }
                return;
            }
        }

        // `r_0, r_1 := `, `r_0, r_1 = `, or `_, _ = ` before a call that gives results.
        static void _write_taken(writer_t *writer, const function_t &function, const char *prefix, const char *assigned)
        {
            if (function.result_count > 0)
            {
                _write_names(writer, prefix, function.result_count);
                _say(writer, " %s ", assigned);
            }
        }

        // Whether an array or a span is written by its elements alone, so it is worth having some.
        static bool _is_written_by_elements(const table_t *table, const function_t &function, uint32_t parameter)
        {
            uint32_t elements = 0;
            uint32_t others = 0;
            for (uint32_t at = function.first; at < function.first + function.count; at++)
            {
                const statement_t &row = table->statements[at];
                const bool writes = row.step != step_t::raise && row.parameter == parameter;
                elements += writes && row.step == step_t::write_element ? 1 : 0;
                others += writes && row.step != step_t::write_element ? 1 : 0;
            }
            return table->types[function.parameters[parameter].type].kind == kind_t::array && elements > 0 && others == 0;
        }

        bool write_host_pair(core::string_builder_t *out, test::random_t *random, module_text_t *text, table_t *table, uint32_t number, uint32_t index, uint32_t form, bool raises)
        {
            const uint32_t type_count = table->type_count;
            const uint32_t expression_count = table->expression_count;
            // What a value is drawn from: the function's own int, `n`.
            function_t given = {.parameter_count = 1};
            draw_t draw = {.random = random, .table = table, .scope = &given, .expressions_most = expression_count + 60, .fits = true};
            given.parameters[0].type = _type(&draw, kind_t::int32);
            const function_t function = table->functions[index];
            const host_form_t of = static_cast<host_form_t>(form);
            const bool event = function.role == role_t::event;
            writer_t writer = {.out = out, .text = text, .table = table, .prefix = "a", .kept = true};
            _write_form(&writer, number, index, of, false);
            if (!event)
            {
                _write_form(&writer, number, index, of, true);
            }
            // The arguments' values, and those a call writes where it stands.
            uint32_t values[PARAMETERS_MOST] = {};
            uint32_t written[PARAMETERS_MOST];
            bool takes = false;
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                const parameter_t &parameter = function.parameters[at];
                const bool fuse = function.raises && at + 1 == function.parameter_count;
                const type_t type = table->types[parameter.type];
                if (type.kind == kind_t::function)
                {
                    function_t inner = {.parameter_count = type.length + 1};
                    for (uint32_t part = 0; part < type.length; part++)
                    {
                        inner.parameters[part].type = type.key;
                    }
                    inner.parameters[type.length].type = given.parameters[0].type;
                    draw.scope = &inner;
                    values[at] = _expression(&draw, type.element, 2);
                    draw.scope = &given;
                    written[at] = values[at];
                    takes = true;
                    continue;
                }
                values[at] = fuse ? _add(&draw, node_t::literal, parameter.type, raises ? _FUSE : _below(&draw, 9), nullptr, 0) : _expression(&draw, parameter.type, 2);
                while (draw.fits && _is_written_by_elements(table, function, at) && table->expressions[values[at]].node != node_t::made)
                {
                    values[at] = _made(&draw, parameter.type, 2);
                }
                const bool receiver = at == 0 && (function.role == role_t::method || function.role == role_t::getter);
                written[at] = of == host_form_t::temporaries && parameter.mode != parameter_mode_t::mutable_reference && !parameter.span && !receiver ? values[at] : NONE;
            }
            const uint32_t *temporaries = of == host_form_t::temporaries || takes ? written : nullptr;
            writer.prefix = nullptr;
            _say(&writer, "h_%u :: function(n int) int {\n", number);
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                if (written[at] != NONE)
                {
                    continue;
                }
                _say(&writer, "    a%u := ", at);
                _write_expression(&writer, values[at], false);
                _say(&writer, "\n");
                if (!event)
                {
                    // The twin's is the same value: made again, or a copy that shares what it holds until one is
                    // written.
                    const bool copied = _below(&draw, 2) == 0;
                    _say(&writer, "    b%u := ", at);
                    if (copied)
                    {
                        _say(&writer, "a%u", at);
                    }
                    else
                    {
                        _write_expression(&writer, values[at], false);
                    }
                    _say(&writer, "\n");
                }
            }
            // What a `&mutable` argument holds in a block is shared with a third variable before the calls (AQ770): a
            // write that went into the block, and not into a copy of it, is one the twin makes as well.
            for (uint32_t at = 0; at < function.parameter_count && !raises; at++)
            {
                if (function.parameters[at].mode == parameter_mode_t::mutable_reference && !is_plain(table, function.parameters[at].type))
                {
                    _say(&writer, "    d%u := a%u\n", at, at);
                }
            }
            const char *const sides[2] = {"a", "b"};
            for (uint32_t side = 0; side < (event ? 1u : 2u); side++)
            {
                if (of == host_form_t::fields || of == host_form_t::method)
                {
                    _say(&writer, "    %s := g_%u {", side == 0 ? "held" : "kept", number);
                    for (uint32_t at = 0; at < function.parameter_count; at++)
                    {
                        _say(&writer, "%s .a%u = %s%u", at > 0 ? "," : "", at, sides[side], at);
                    }
                    _say(&writer, "%s}\n", function.parameter_count > 0 ? " " : "");
                }
                for (uint32_t at = 0; at < function.parameter_count && of == host_form_t::elements; at++)
                {
                    _say(&writer, "    %s%u := [%s%u]\n", side == 0 ? "x" : "y", at, sides[side], at);
                }
            }
            if (raises)
            {
                // The program ends in the call, the module's own or the twin's that raises the module's trap.
                const bool own = _below(&draw, 2) == 0;
                _say(&writer, "    ");
                for (uint32_t at = 0; at < function.result_count && of != host_form_t::deferred; at++)
                {
                    _say(&writer, "_%s", at + 1 < function.result_count ? ", " : " = ");
                }
                _write_through(&writer, number, index, of, own, temporaries);
                _say(&writer, "\n    return 1\n}\n\n");
            }
            else
            {
                const bool gives = function.result_count > 0 && of != host_form_t::deferred;
                const function_t none = {};
                const function_t &taken = gives ? function : none;
                for (uint32_t side = 0; side < (event ? 1u : 2u); side++)
                {
                    const char *names = side == 0 ? "r" : "s";
                    _say(&writer, "    ");
                    _write_taken(&writer, taken, names, ":=");
                    _say(&writer, "%s", event ? "emit " : "");
                    _write_through(&writer, number, index, of, side == 1, temporaries);
                    _say(&writer, "\n");
                    if (of == host_form_t::looped)
                    {
                        _say(&writer, "    for turn in 0 ..< 2 {\n        _ = turn\n        ");
                        _write_taken(&writer, taken, names, "=");
                        _say(&writer, "%s", event ? "emit " : "");
                        _write_through(&writer, number, index, of, side == 1, temporaries);
                        _say(&writer, "\n    }\n");
                    }
                }
                if (function.role == role_t::getter && index + 1 < table->function_count && table->functions[index + 1].role == role_t::setter)
                {
                    _say(&writer, "    set := ");
                    _write_argument(&writer, function.parameters[0], 0, {.before = "a", .after = "", .written = written}, false);
                    _say(&writer, "\n    set.p_%u = r0\n", index);
                }
                // What each gave and wrote, held alike by `==`, or by their text where one holds a NaN, which equals
                // nothing and is written as every other (AQ783: a function called over and over grows a float past
                // its type); and one time in four by their text alone, which tells `-0.0` from `0.0` and one order of
                // a map's entries from another.
                for (uint32_t at = 0; at < taken.result_count; at++)
                {
                    const bool as_text = _below(&draw, 4) == 0;
                    if (!as_text)
                    {
                        _say(&writer, "    if r%u != s%u && (r%u == r%u || \"{r%u}\" != \"{s%u}\") {\n        return %u\n    }\n", at, at, at, at, at, at, at + 1);
                        continue;
                    }
                    _say(&writer, "    if \"{r%u}\" != \"{s%u}\" {\n        return %u\n    }\n", at, at, at + 1);
                }
                for (uint32_t at = 0; at < function.parameter_count && !event; at++)
                {
                    if (written[at] != NONE)
                    {
                        continue;
                    }
                    const bool as_text = _below(&draw, 4) == 0;
                    const char *one = of == host_form_t::fields || of == host_form_t::method ? "held.a" : of == host_form_t::elements ? "x" : "a";
                    const char *other = of == host_form_t::fields || of == host_form_t::method ? "kept.a" : of == host_form_t::elements ? "y" : "b";
                    if (!as_text)
                    {
                        _say(&writer, "    if %s%u != %s%u && (%s%u == %s%u || \"{%s%u}\" != \"{%s%u}\") {\n        return %u\n    }\n", one, at, other, at, one, at, one, at, one, at, other, at, at + 10);
                        continue;
                    }
                    _say(&writer, "    if \"{%s%u}\" != \"{%s%u}\" {\n        return %u\n    }\n", one, at, other, at, at + 10);
                }
                for (uint32_t at = 0; at < function.parameter_count; at++)
                {
                    if (function.parameters[at].mode == parameter_mode_t::mutable_reference && !is_plain(table, function.parameters[at].type))
                    {
                        _say(&writer, "    e%u := ", at);
                        _write_expression(&writer, values[at], false);
                        _say(&writer, "\n    if d%u != e%u && (d%u == d%u || \"{d%u}\" != \"{e%u}\") {\n        return %u\n    }\n", at, at, at, at, at, at, at + 20);
                    }
                }
                _say(&writer, "    return 0\n}\n\n");
            }
            table->type_count = type_count;
            table->expression_count = expression_count;
            return writer.kept && draw.fits;
        }

        // ---- the table as text --------------------------------------------------------------------------------------

        namespace
        {
            // A table on its way out, each number appended, or in, each read from the text's rest.
            struct numbers_t
            {
                core::string_builder_t *out; // null on the way in
                core::string_view_t rest;
                bool kept;
            };
        } // namespace

        static uint64_t _number(numbers_t *numbers, uint64_t value)
        {
            if (numbers->out != nullptr)
            {
                numbers->kept = numbers->kept && core::append_unsigned(numbers->out, value) && core::append_byte(numbers->out, ' ');
                return value;
            }
            uint64_t read = 0;
            uint32_t at = 0;
            for (; at < numbers->rest.length && numbers->rest.data[at] >= '0' && numbers->rest.data[at] <= '9'; at++)
            {
                read = read * 10 + static_cast<uint64_t>(numbers->rest.data[at] - '0');
            }
            numbers->kept = numbers->kept && at > 0 && at < numbers->rest.length && numbers->rest.data[at] == ' ';
            numbers->rest = core::slice(numbers->rest, at < numbers->rest.length ? at + 1 : at, numbers->rest.length);
            return numbers->kept ? read : 0;
        }

        static void _pass(numbers_t *numbers, uint32_t *value, uint32_t most = UINT32_MAX)
        {
            *value = static_cast<uint32_t>(_number(numbers, *value));
            numbers->kept = numbers->kept && *value <= most;
            *value = numbers->kept ? *value : 0;
        }

        static void _pass(numbers_t *numbers, bool *value)
        {
            *value = _number(numbers, *value ? 1 : 0) != 0;
        }

        static void _pass(numbers_t *numbers, uint64_t *value)
        {
            *value = _number(numbers, *value);
        }

        // Each member of the table, in its order, both ways.
        static void _pass_table(numbers_t *numbers, table_t *table)
        {
            _pass(numbers, &table->type_count, TYPES_MOST);
            for (uint32_t index = 0; index < table->type_count; index++)
            {
                type_t &row = table->types[index];
                uint32_t kind = static_cast<uint32_t>(row.kind);
                _pass(numbers, &kind, static_cast<uint32_t>(kind_t::result));
                row.kind = static_cast<kind_t>(kind);
                _pass(numbers, &row.index);
                _pass(numbers, &row.length);
                _pass(numbers, &row.element, TYPES_MOST);
                _pass(numbers, &row.key, TYPES_MOST);
            }
            _pass(numbers, &table->structure_count, STRUCTURES_MOST);
            for (uint32_t index = 0; index < table->structure_count; index++)
            {
                structure_t &row = table->structures[index];
                _pass(numbers, &row.first, FIELDS_MOST);
                _pass(numbers, &row.count, FIELDS_MOST);
                _pass(numbers, &row.gap);
                _pass(numbers, &row.spare);
                _pass(numbers, &table->structure_named[index]);
            }
            _pass(numbers, &table->enumeration_count, ENUMERATIONS_MOST);
            for (uint32_t index = 0; index < table->enumeration_count; index++)
            {
                enumeration_t &row = table->enumerations[index];
                uint32_t kind = static_cast<uint32_t>(row.integer);
                _pass(numbers, &kind, static_cast<uint32_t>(kind_t::uint64));
                row.integer = static_cast<kind_t>(kind);
                _pass(numbers, &row.first, CASES_MOST);
                _pass(numbers, &row.count, CASES_MOST);
            }
            _pass(numbers, &table->field_count, FIELDS_MOST);
            for (uint32_t index = 0; index < table->field_count; index++)
            {
                _pass(numbers, &table->fields[index], TYPES_MOST);
            }
            _pass(numbers, &table->case_count, CASES_MOST);
            for (uint32_t index = 0; index < table->case_count; index++)
            {
                table->cases[index] = static_cast<int64_t>(_number(numbers, static_cast<uint64_t>(table->cases[index])));
            }
            _pass(numbers, &table->function_count, FUNCTIONS_MOST);
            for (uint32_t index = 0; index < table->function_count; index++)
            {
                function_t &row = table->functions[index];
                uint32_t role = static_cast<uint32_t>(row.role);
                uint32_t effect = static_cast<uint32_t>(row.effect);
                uint32_t spelled = static_cast<uint32_t>(row.spelled);
                _pass(numbers, &role, HOST_ROLE_COUNT - 1);
                _pass(numbers, &effect, static_cast<uint32_t>(effect_t::may_call_script));
                _pass(numbers, &spelled, static_cast<uint32_t>(spelled_t::parts));
                row.role = static_cast<role_t>(role);
                row.effect = static_cast<effect_t>(effect);
                row.spelled = static_cast<spelled_t>(spelled);
                _pass(numbers, &row.raises);
                _pass(numbers, &row.named);
                _pass(numbers, &row.apart);
                _pass(numbers, &row.parameter_count, PARAMETERS_MOST);
                for (uint32_t at = 0; at < row.parameter_count; at++)
                {
                    parameter_t &parameter = row.parameters[at];
                    uint32_t mode = static_cast<uint32_t>(parameter.mode);
                    uint32_t writing = static_cast<uint32_t>(parameter.writing);
                    _pass(numbers, &parameter.type, TYPES_MOST);
                    _pass(numbers, &mode, static_cast<uint32_t>(parameter_mode_t::mutable_reference));
                    _pass(numbers, &writing, static_cast<uint32_t>(writing_t::by_element));
                    parameter.mode = static_cast<parameter_mode_t>(mode);
                    parameter.writing = static_cast<writing_t>(writing);
                    _pass(numbers, &parameter.span);
                    _pass(numbers, &parameter.held);
                }
                _pass(numbers, &row.result_count, RESULTS_MOST);
                for (uint32_t at = 0; at < row.result_count; at++)
                {
                    _pass(numbers, &row.results[at], TYPES_MOST);
                    _pass(numbers, &row.gives[at], EXPRESSIONS_MOST);
                }
                _pass(numbers, &row.first, STATEMENTS_MOST);
                _pass(numbers, &row.count, STATEMENTS_MOST);
            }
            _pass(numbers, &table->constant_count, CONSTANTS_MOST);
            for (uint32_t index = 0; index < table->constant_count; index++)
            {
                _pass(numbers, &table->constants[index].type, TYPES_MOST);
                _pass(numbers, &table->constants[index].value, EXPRESSIONS_MOST);
                _pass(numbers, &table->constants[index].named);
            }
            _pass(numbers, &table->expression_count, EXPRESSIONS_MOST);
            for (uint32_t index = 0; index < table->expression_count; index++)
            {
                expression_t &row = table->expressions[index];
                uint32_t node = static_cast<uint32_t>(row.node);
                _pass(numbers, &node, static_cast<uint32_t>(node_t::settled));
                row.node = static_cast<node_t>(node);
                _pass(numbers, &row.type, TYPES_MOST);
                _pass(numbers, &row.bits);
                _pass(numbers, &row.count, PARTS_MOST);
                for (uint32_t at = 0; at < row.count; at++)
                {
                    _pass(numbers, &row.parts[at], EXPRESSIONS_MOST);
                }
            }
            _pass(numbers, &table->statement_count, STATEMENTS_MOST);
            for (uint32_t index = 0; index < table->statement_count; index++)
            {
                statement_t &row = table->statements[index];
                uint32_t step = static_cast<uint32_t>(row.step);
                _pass(numbers, &step, static_cast<uint32_t>(step_t::raise));
                row.step = static_cast<step_t>(step);
                _pass(numbers, &row.parameter, PARAMETERS_MOST);
                _pass(numbers, &row.at, EXPRESSIONS_MOST);
                _pass(numbers, &row.value, EXPRESSIONS_MOST);
                _pass(numbers, &row.path_count, PATH_MOST);
                for (uint32_t at = 0; at < row.path_count; at++)
                {
                    _pass(numbers, &row.path[at]);
                }
            }
            _pass(numbers, &table->order);
        }

        // The texts a table's literals name, the same in each.
        static void _set_texts(table_t *table)
        {
            static const char *const TEXTS[] = {"", "a", "zebra", "h\xC3\xA9llo", "\xE2\x82\xAC 5", "0", "-7", "x y", "a text past the short"};
            for (const char *text : TEXTS)
            {
                snprintf(table->texts[table->text_count++], TEXT_MOST, "%s", text);
            }
        }

        bool write_module(core::string_builder_t *out, const table_t *table, bool raises)
        {
            numbers_t numbers = {.out = out, .rest = {}, .kept = true};
            _pass(&numbers, &raises);
            _pass_table(&numbers, const_cast<table_t *>(table)); // which it only reads on the way out
            return numbers.kept;
        }

        bool read_module(core::string_view_t text, table_t *table, bool *raises)
        {
            *table = {};
            numbers_t numbers = {.out = nullptr, .rest = text, .kept = true};
            _pass(&numbers, raises);
            _pass_table(&numbers, table);
            _set_texts(table);
            return numbers.kept && numbers.rest.length == 0;
        }
    } // namespace generator
} // namespace pyco_script
