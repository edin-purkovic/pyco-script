// drawn_module/serve.cpp - what a drawn module's functions do when a script calls them (drawn_module.h): each argument
// read into a value of this library's own, the function's statements run on those, and what it writes and gives made as
// a host makes it. What an operation comes to is written from docs/language, chapters 03, 08 to 11 and 15.

#include "drawn_module.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace drawn_module
    {
        namespace
        {
            // A value: the bits of a number, a bool, an enum or a handle, an integer's extended to 64 as its type says;
            // a text; or the parts of anything else, a map's keys and values in turn, an optional's one or none. It is
            // not written once made, so two values may share parts.
            struct known_t
            {
                uint64_t bits;
                const char *text;
                uint32_t length;
                uint32_t count;
                const known_t *parts;
            };

            // A call being served, and its room.
            struct served_t
            {
                const table_t *table;
                const offered_t *offered; // null for a constant's value, and so are the next two
                host_call_t *call;
                run_t *run;
                uint8_t *room;
                uint32_t capacity;
                uint32_t used;
                bool full;  // past its room: what it gave since is nothing's value, and the run says so
                bool ended; // a function of the script's that it called has trapped
                known_t arguments[PARAMETERS_MOST];
            };
        } // namespace

        constexpr uint32_t ROOM = 256u << 10;
        // Of an array and a text that come in; a drawn program keeps far below.
        constexpr uint32_t ELEMENTS_MOST = 1000;
        constexpr uint32_t TEXT_BYTES_MOST = 32u << 10;

        // Zeroed bytes of the call's room, from its start again once it is past it.
        static uint8_t *_take(served_t *served, uint32_t size)
        {
            const uint32_t taken = (size + 15) / 16 * 16;
            if (taken > served->capacity - served->used)
            {
                served->full = true;
                served->used = 0;
            }
            uint8_t *bytes = served->room + served->used;
            const uint32_t given = taken <= served->capacity ? taken : served->capacity;
            memset(bytes, 0, given);
            served->used += given;
            return bytes;
        }

        static known_t *_parts(served_t *served, uint32_t count)
        {
            return reinterpret_cast<known_t *>(_take(served, count * static_cast<uint32_t>(sizeof(known_t))));
        }

        // ---- numbers (03) -------------------------------------------------------------------------------------------

        // The kind whose bits a type's values are: an enum's integer, a handle's 64 bits, a number's own.
        static kind_t _number_kind(const table_t *table, const type_t &type)
        {
            return type.kind == kind_t::enumeration ? table->enumerations[type.index].integer : type.kind == kind_t::handle ? kind_t::uint64 : type.kind;
        }

        static uint32_t _bytes_of(kind_t kind)
        {
            static constexpr uint8_t BYTES[] = {1, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};
            return static_cast<uint32_t>(kind) < sizeof(BYTES) ? BYTES[static_cast<uint32_t>(kind)] : 0;
        }

        static bool _is_signed(kind_t kind)
        {
            return kind == kind_t::int8 || kind == kind_t::int16 || kind == kind_t::int32 || kind == kind_t::int64;
        }

        // An integer's low bits, as many as its type has, as its type reads them.
        static uint64_t _wrapped(kind_t kind, uint64_t bits)
        {
            const uint32_t unused = 64 - 8 * _bytes_of(kind);
            return _is_signed(kind) ? static_cast<uint64_t>(static_cast<int64_t>(bits << unused) >> unused) : (bits << unused) >> unused;
        }

        // The bits of 1.0f, a quaternion's `w` and a matrix's diagonal in their defaults (15).
        static constexpr uint64_t _ONE = 0x3F800000u;

        // Whether a type's parts are floats, held by their bits.
        static bool _is_floats(kind_t kind)
        {
            return kind == kind_t::vector || kind == kind_t::quaternion;
        }

        static float32_t _single(uint64_t bits)
        {
            const uint32_t low = static_cast<uint32_t>(bits);
            float32_t value;
            memcpy(&value, &low, sizeof(value));
            return value;
        }

        static uint64_t _bits(float32_t value)
        {
            uint32_t low;
            memcpy(&low, &value, sizeof(low));
            return low;
        }

        static float64_t _double(uint64_t bits)
        {
            float64_t value;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        static uint64_t _bits(float64_t value)
        {
            uint64_t bits;
            memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        static uint64_t _of_floats(node_t node, kind_t kind, uint64_t one, uint64_t other)
        {
            if (kind == kind_t::float64)
            {
                const float64_t a = _double(one);
                const float64_t b = _double(other);
                return _bits(node == node_t::add ? a + b : node == node_t::subtract ? a - b : a * b);
            }
            const float32_t a = _single(one);
            const float32_t b = _single(other);
            return _bits(node == node_t::add ? a + b : node == node_t::subtract ? a - b : a * b);
        }

        static uint64_t _of_integers(node_t node, kind_t kind, uint64_t one, uint64_t other)
        {
            const bool below = _is_signed(kind) ? static_cast<int64_t>(one) < static_cast<int64_t>(other) : one < other;
            uint64_t bits = 0;
            switch (node)
            {
            case node_t::wrapping_add:
                bits = one + other;
                break;
            case node_t::wrapping_subtract:
                bits = one - other;
                break;
            case node_t::wrapping_multiply:
                bits = one * other;
                break;
            case node_t::bit_and:
                bits = one & other;
                break;
            case node_t::bit_or:
                bits = one | other;
                break;
            case node_t::bit_xor:
                bits = one ^ other;
                break;
            case node_t::least:
                bits = below ? one : other;
                break;
            case node_t::most:
                bits = below ? other : one;
                break;
            case node_t::literal:
            case node_t::parameter:
            case node_t::field:
            case node_t::part:
            case node_t::length:
            case node_t::element_or:
            case node_t::entry_or:
            case node_t::value_or:
            case node_t::sum:
            case node_t::opposite:
            case node_t::inverted:
            case node_t::add:
            case node_t::subtract:
            case node_t::multiply:
            case node_t::equal:
            case node_t::less:
            case node_t::both:
            case node_t::either:
            case node_t::converted:
            case node_t::joined:
            case node_t::chosen:
            case node_t::made:
            case node_t::standing:
            case node_t::handled:
            case node_t::numbered:
            case node_t::counted:
            case node_t::called:
            case node_t::settled:
                break;
            }
            return _wrapped(kind, bits);
        }

        static bool _is_less(kind_t kind, uint64_t one, uint64_t other)
        {
            return kind == kind_t::float32 ? _single(one) < _single(other) : kind == kind_t::float64 ? _double(one) < _double(other) : _is_signed(kind) ? static_cast<int64_t>(one) < static_cast<int64_t>(other) : one < other;
        }

        // A number as one of another kind that holds each value it may have.
        static uint64_t _converted(kind_t from, kind_t to, uint64_t bits)
        {
            if (to == kind_t::float64 || to == kind_t::float32)
            {
                const float64_t value = from == kind_t::float64 ? _double(bits) : from == kind_t::float32 ? static_cast<float64_t>(_single(bits)) : _is_signed(from) ? static_cast<float64_t>(static_cast<int64_t>(bits)) : static_cast<float64_t>(bits);
                return to == kind_t::float64 ? _bits(value) : _bits(static_cast<float32_t>(value));
            }
            return _wrapped(to, bits);
        }

        // ---- a value read from the host's memory --------------------------------------------------------------------

        static known_t _load(served_t *served, uint32_t type, const uint8_t *from);

        // `count` elements side by side: a fixed array's, a dynamic one's or a span's.
        static known_t _load_elements(served_t *served, uint32_t element, const uint8_t *from, uint32_t count)
        {
            served->full = served->full || count > ELEMENTS_MOST;
            const uint32_t taken = count > ELEMENTS_MOST ? 0 : count;
            const uint32_t size = layout_of_type(served->table, element).size;
            known_t *parts = _parts(served, taken);
            for (uint32_t at = 0; at < taken; at++)
            {
                parts[at] = _load(served, element, from + at * size);
            }
            known_t value = {};
            value.count = taken;
            value.parts = parts;
            return value;
        }

        static known_t _load(served_t *served, uint32_t type, const uint8_t *from)
        {
            const table_t *table = served->table;
            const type_t &row = table->types[type];
            known_t value = {};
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
            case kind_t::enumeration:
            case kind_t::handle:
            {
                const kind_t kind = _number_kind(table, row);
                memcpy(&value.bits, from, _bytes_of(kind));
                value.bits = _wrapped(kind, value.bits);
                return value;
            }
            case kind_t::text:
            {
                string_t string;
                memcpy(static_cast<void *>(&string), from, sizeof(string));
                const text_t text = text_of(string);
                served->full = served->full || text.length > TEXT_BYTES_MOST;
                value.length = text.length > TEXT_BYTES_MOST ? 0 : text.length;
                // Copied: the parameter it stands in may be written over before what holds it is given (20).
                char *copied = reinterpret_cast<char *>(_take(served, value.length));
                memcpy(copied, text.length > 0 ? text.data : "", value.length);
                value.text = copied;
                return value;
            }
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
            {
                known_t *parts = _parts(served, row.length);
                for (uint32_t at = 0; at < row.length; at++)
                {
                    uint32_t low = 0;
                    memcpy(&low, from + 4 * at, sizeof(low));
                    parts[at].bits = row.kind == kind_t::integer_vector ? _wrapped(kind_t::int32, low) : low;
                }
                value.count = row.length;
                value.parts = parts;
                return value;
            }
            case kind_t::structure:
            {
                const structure_t &structure = table->structures[row.index];
                known_t *parts = _parts(served, structure.count);
                for (uint32_t field = 0; field < structure.count; field++)
                {
                    parts[field] = _load(served, table->fields[structure.first + field], from + field_offset(table, row.index, field));
                }
                value.count = structure.count;
                value.parts = parts;
                return value;
            }
            case kind_t::optional:
            {
                if (from[layout_of_type(table, row.element).size] != 0)
                {
                    known_t *held = _parts(served, 1);
                    *held = _load(served, row.element, from);
                    value.count = 1;
                    value.parts = held;
                }
                return value;
            }
            case kind_t::fixed:
            case kind_t::matrix:
            case kind_t::array:
            {
                uint32_t count = row.length;
                const uint8_t *elements = row.kind == kind_t::fixed || row.kind == kind_t::matrix ? from : static_cast<const uint8_t *>(elements_of(from, &count));
                return _load_elements(served, row.element, elements, count);
            }
            case kind_t::map:
            {
                const uint32_t entries = entry_count(from);
                served->full = served->full || entries > ELEMENTS_MOST;
                const uint32_t count = entries > ELEMENTS_MOST ? 0 : entries;
                known_t *parts = _parts(served, 2 * count);
                uint64_t position = 0;
                const void *key = nullptr;
                const void *held = nullptr;
                for (uint32_t at = 0; at < count && next_entry(from, &position, &key, &held); at++)
                {
                    parts[2 * at] = _load(served, row.key, static_cast<const uint8_t *>(key));
                    parts[2 * at + 1] = _load(served, row.element, static_cast<const uint8_t *>(held));
                }
                value.count = 2 * count;
                value.parts = parts;
                return value;
            }
            case kind_t::function: // read by a call of it alone
            case kind_t::result:   // and given back alone
                return value;
            }
            return value;
        }

        // ---- and made in it -----------------------------------------------------------------------------------------

        // The value into zeroed bytes, its strings, arrays and maps made for the call; false where one was refused.
        static bool _store(served_t *served, uint32_t type, const known_t &value, uint8_t *to)
        {
            const table_t *table = served->table;
            const type_t &row = table->types[type];
            bool stored = true;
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
            case kind_t::enumeration:
            case kind_t::handle:
                memcpy(to, &value.bits, _bytes_of(_number_kind(table, row)));
                return true;
            case kind_t::text:
            {
                string_t string = {};
                stored = value.length == 0 || (served->call != nullptr && make_text(served->call, {.data = value.text, .length = value.length}, &string));
                memcpy(to, static_cast<const void *>(&string), sizeof(string));
                return stored;
            }
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
                for (uint32_t at = 0; at < value.count; at++)
                {
                    memcpy(to + 4 * at, &value.parts[at].bits, 4);
                }
                return true;
            case kind_t::structure:
                for (uint32_t field = 0; field < value.count && stored; field++)
                {
                    stored = _store(served, table->fields[table->structures[row.index].first + field], value.parts[field], to + field_offset(table, row.index, field));
                }
                return stored;
            case kind_t::optional:
                if (value.count == 1)
                {
                    to[layout_of_type(table, row.element).size] = 1;
                    stored = _store(served, row.element, value.parts[0], to);
                }
                return stored;
            case kind_t::fixed:
            case kind_t::matrix:
            case kind_t::array:
            {
                const uint32_t size = layout_of_type(table, row.element).size;
                uint8_t *elements = row.kind == kind_t::fixed || row.kind == kind_t::matrix ? to : _take(served, value.count * size);
                for (uint32_t at = 0; at < value.count && stored; at++)
                {
                    stored = _store(served, row.element, value.parts[at], elements + at * size);
                }
                if (row.kind == kind_t::fixed || row.kind == kind_t::matrix || (served->call == nullptr && value.count == 0))
                {
                    return stored;
                }
                return stored && served->call != nullptr && make_array(served->call, served->offered->arrays[type], elements, value.count, size, to);
            }
            case kind_t::map:
            {
                const uint32_t sizes[2] = {layout_of_type(table, row.key).size, layout_of_type(table, row.element).size};
                for (uint32_t at = 0; at < value.count && stored; at += 2)
                {
                    uint8_t *key = _take(served, sizes[0]);
                    uint8_t *held = _take(served, sizes[1]);
                    stored = served->call != nullptr && _store(served, row.key, value.parts[at], key) && _store(served, row.element, value.parts[at + 1], held) &&
                             insert_entry(served->call, served->offered->arrays[type], key, sizes[0], held, sizes[1], to);
                }
                return stored;
            }
            case kind_t::result: // its tag, and past it the value or the failure
                memcpy(to, &value.bits, sizeof(uint32_t));
                return _store(served, value.bits == 0 ? row.element : row.key, value.parts[0], to + result_offset(table, type));
            case kind_t::function:
                return false;
            }
            return false;
        }

        // ---- what a value is ----------------------------------------------------------------------------------------

        static uint32_t _entry_of(const table_t *table, uint32_t type, const known_t &map, const known_t &key);

        // `==` (11, "Equality").
        static bool _is_equal(const table_t *table, uint32_t type, const known_t &one, const known_t &other)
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
            case kind_t::enumeration:
            case kind_t::handle:
                return one.bits == other.bits;
            case kind_t::float32:
                return _single(one.bits) == _single(other.bits);
            case kind_t::float64:
                return _double(one.bits) == _double(other.bits);
            case kind_t::text:
                return one.length == other.length && (one.length == 0 || memcmp(one.text, other.text, one.length) == 0);
            case kind_t::vector:
            case kind_t::integer_vector:
            case kind_t::quaternion:
            case kind_t::structure:
            case kind_t::optional:
            case kind_t::fixed:
            case kind_t::matrix:
            case kind_t::array:
            {
                bool equal = one.count == other.count;
                for (uint32_t at = 0; at < one.count && equal; at++)
                {
                    const known_t &left = one.parts[at];
                    const known_t &right = other.parts[at];
                    equal = _is_floats(row.kind)                 ? _single(left.bits) == _single(right.bits)
                            : row.kind == kind_t::integer_vector ? left.bits == right.bits
                                                                 : _is_equal(table, row.kind == kind_t::structure ? table->fields[table->structures[row.index].first + at] : row.element, left, right);
                }
                return equal;
            }
            case kind_t::map: // its entries in any order
            {
                bool equal = one.count == other.count;
                for (uint32_t at = 0; at < one.count && equal; at += 2)
                {
                    const uint32_t found = _entry_of(table, type, other, one.parts[at]);
                    equal = found != NONE && _is_equal(table, row.element, one.parts[at + 1], other.parts[found + 1]);
                }
                return equal;
            }
            case kind_t::function:
            case kind_t::result:
                return false;
            }
            return false;
        }

        // Where a map's entry of a key stands among its parts, or NONE.
        static uint32_t _entry_of(const table_t *table, uint32_t type, const known_t &map, const known_t &key)
        {
            for (uint32_t at = 0; at < map.count; at += 2)
            {
                if (_is_equal(table, table->types[type].key, map.parts[at], key))
                {
                    return at;
                }
            }
            return NONE;
        }

        // A type's default (03, 06 to 09, 15): an enum's its first case, a struct's and a fixed array's those of its
        // parts, a quaternion's and a matrix's the identity.
        static known_t _default(served_t *served, uint32_t type)
        {
            const table_t *table = served->table;
            const type_t &row = table->types[type];
            known_t value = {};
            if (row.kind == kind_t::enumeration)
            {
                value.bits = static_cast<uint64_t>(table->cases[table->enumerations[row.index].first]);
            }
            const uint32_t count = part_count(table, type);
            if (count > 0)
            {
                known_t *parts = _parts(served, count);
                for (uint32_t at = 0; at < count; at++)
                {
                    parts[at] = row.kind == kind_t::structure ? _default(served, table->fields[table->structures[row.index].first + at]) : row.kind == kind_t::fixed ? _default(served, row.element) : known_t{};
                }
                for (uint32_t at = 0; at < count && row.kind == kind_t::matrix; at++)
                {
                    known_t *column = _parts(served, count);
                    column[at].bits = _ONE;
                    parts[at].count = count;
                    parts[at].parts = column;
                }
                parts[count - 1].bits = row.kind == kind_t::quaternion ? _ONE : parts[count - 1].bits;
                value.count = count;
                value.parts = parts;
            }
            return value;
        }

        static known_t _value(served_t *served, uint32_t index);

        // What a function of the script's gives, called inside the call it was given to (20, "Nested entries"). One
        // that traps gives nothing, and the call then ends by the module's trap, which each function that takes one
        // names.
        static known_t _from_script(served_t *served, const expression_t &row)
        {
            const table_t *table = served->table;
            const uint32_t given = static_cast<uint32_t>(row.bits);
            argument_t rows[3] = {};
            for (uint32_t at = 0; at < row.count; at++)
            {
                const uint32_t type = table->expressions[row.parts[at]].type;
                const uint32_t size = layout_of_type(table, type).size;
                uint8_t *bytes = _take(served, size);
                served->full = !_store(served, type, _value(served, row.parts[at]), bytes) || served->full;
                rows[at] = {.address = bytes, .size = size, .kind = argument_kind_t::value};
            }
            const uint32_t size = layout_of_type(table, row.type).size;
            uint8_t *result = _take(served, size);
            rows[row.count] = {.address = result, .size = size, .kind = argument_kind_t::value};
            if (!served->ended && call(context_of(served->call), argument_function(served->call, given), rows, row.count + 1) != call_status_t::returned)
            {
                served->ended = true;
            }
            return served->ended ? _default(served, row.type) : _load(served, row.type, result);
        }

        // ---- an expression ------------------------------------------------------------------------------------------

        static known_t _value(served_t *served, uint32_t index)
        {
            const table_t *table = served->table;
            const expression_t &row = table->expressions[index];
            const type_t &type = table->types[row.type];
            known_t value = {};
            switch (row.node)
            {
            case node_t::literal:
                if (type.kind == kind_t::text)
                {
                    value.text = table->texts[row.bits];
                    value.length = static_cast<uint32_t>(strlen(value.text));
                }
                else
                {
                    value.bits = type.kind == kind_t::enumeration ? static_cast<uint64_t>(table->cases[table->enumerations[type.index].first + row.bits]) : row.bits;
                }
                return value;
            case node_t::parameter:
                return served->arguments[row.bits];
            case node_t::field:
            case node_t::part:
                return _value(served, row.parts[0]).parts[row.bits];
            case node_t::length:
            {
                const known_t of = _value(served, row.parts[0]);
                const kind_t kind = table->types[table->expressions[row.parts[0]].type].kind;
                value.bits = kind == kind_t::text ? of.length : kind == kind_t::map ? of.count / 2 : of.count;
                return value;
            }
            case node_t::element_or:
            {
                const known_t of = _value(served, row.parts[0]);
                const int64_t at = static_cast<int64_t>(_value(served, row.parts[1]).bits);
                return at >= 0 && at < static_cast<int64_t>(of.count) ? of.parts[at] : _value(served, row.parts[2]);
            }
            case node_t::entry_or:
            {
                const known_t map = _value(served, row.parts[0]);
                const uint32_t found = _entry_of(table, table->expressions[row.parts[0]].type, map, _value(served, row.parts[1]));
                return found != NONE ? map.parts[found + 1] : _value(served, row.parts[2]);
            }
            case node_t::value_or:
            {
                const known_t optional = _value(served, row.parts[0]);
                return optional.count == 1 ? optional.parts[0] : _value(served, row.parts[1]);
            }
            case node_t::sum:
            {
                const known_t of = _value(served, row.parts[0]);
                value = _value(served, row.parts[1]);
                for (uint32_t at = 0; at < of.count; at++)
                {
                    value.bits = _wrapped(kind_t::int32, value.bits + of.parts[at].bits);
                }
                return value;
            }
            case node_t::opposite:
                value.bits = _value(served, row.parts[0]).bits == 0 ? 1 : 0;
                return value;
            case node_t::inverted:
                value.bits = _wrapped(type.kind, ~_value(served, row.parts[0]).bits);
                return value;
            case node_t::add:
            case node_t::subtract:
            case node_t::multiply:
            {
                const known_t one = _value(served, row.parts[0]);
                const known_t other = _value(served, row.parts[1]);
                if (!_is_floats(type.kind))
                {
                    value.bits = _of_floats(row.node, type.kind, one.bits, other.bits);
                    return value;
                }
                known_t *parts = _parts(served, one.count);
                for (uint32_t at = 0; at < one.count; at++)
                {
                    parts[at].bits = _of_floats(row.node, kind_t::float32, one.parts[at].bits, other.parts[at].bits);
                }
                value.count = one.count;
                value.parts = parts;
                return value;
            }
            case node_t::wrapping_add:
            case node_t::wrapping_subtract:
            case node_t::wrapping_multiply:
            case node_t::bit_and:
            case node_t::bit_or:
            case node_t::bit_xor:
            case node_t::least:
            case node_t::most:
                value.bits = _of_integers(row.node, type.kind, _value(served, row.parts[0]).bits, _value(served, row.parts[1]).bits);
                return value;
            case node_t::equal:
                value.bits = _is_equal(table, table->expressions[row.parts[0]].type, _value(served, row.parts[0]), _value(served, row.parts[1])) ? 1 : 0;
                return value;
            case node_t::less:
                value.bits = _is_less(table->types[table->expressions[row.parts[0]].type].kind, _value(served, row.parts[0]).bits, _value(served, row.parts[1]).bits) ? 1 : 0;
                return value;
            case node_t::both:
                value.bits = _value(served, row.parts[0]).bits != 0 && _value(served, row.parts[1]).bits != 0 ? 1 : 0;
                return value;
            case node_t::either:
                value.bits = _value(served, row.parts[0]).bits != 0 || _value(served, row.parts[1]).bits != 0 ? 1 : 0;
                return value;
            case node_t::converted:
                value.bits = _converted(table->types[table->expressions[row.parts[0]].type].kind, type.kind, _value(served, row.parts[0]).bits);
                return value;
            case node_t::joined:
            {
                const known_t one = _value(served, row.parts[0]);
                const known_t other = _value(served, row.parts[1]);
                char *text = reinterpret_cast<char *>(_take(served, one.length + other.length));
                memcpy(text, one.length > 0 ? one.text : "", one.length);
                memcpy(text + one.length, other.length > 0 ? other.text : "", other.length);
                value.text = text;
                value.length = one.length + other.length;
                return value;
            }
            case node_t::chosen:
                return _value(served, row.parts[_value(served, row.parts[0]).bits != 0 ? 1 : 2]);
            case node_t::made:
            {
                known_t *parts = _parts(served, row.count);
                value.parts = parts;
                if (type.kind != kind_t::map)
                {
                    for (uint32_t at = 0; at < row.count; at++)
                    {
                        parts[at] = _value(served, row.parts[at]);
                    }
                    value.count = row.count;
                    return value;
                }
                // Of two entries of one key, the first's place and the last's value.
                for (uint32_t at = 0; at < row.count; at += 2)
                {
                    const known_t key = _value(served, row.parts[at]);
                    uint32_t found = _entry_of(table, row.type, value, key);
                    if (found == NONE)
                    {
                        found = value.count;
                        parts[found] = key;
                        value.count += 2;
                    }
                    parts[found + 1] = _value(served, row.parts[at + 1]);
                }
                return value;
            }
            case node_t::standing:
                return _default(served, row.type);
            case node_t::handled:
                value.bits = _wrapped(kind_t::uint32, _value(served, row.parts[0]).bits);
                return value;
            case node_t::numbered:
                value.bits = _wrapped(kind_t::int32, _value(served, row.parts[0]).bits);
                return value;
            case node_t::counted:
                value.bits = served->run->written;
                return value;
            case node_t::called:
                return _from_script(served, row);
            case node_t::settled:
            {
                known_t *held = _parts(served, 1);
                value.bits = _value(served, row.parts[0]).bits != 0 ? 1 : 0;
                *held = _value(served, row.parts[value.bits != 0 ? 2 : 1]);
                value.count = 1;
                value.parts = held;
                return value;
            }
            }
            return value;
        }

        // ---- a statement --------------------------------------------------------------------------------------------

        // `value` with its part at `path` written over, and the parts on the way made anew.
        static known_t _with(served_t *served, const known_t &value, const uint32_t *path, uint32_t count, const known_t &written)
        {
            if (count == 0)
            {
                return written;
            }
            known_t *parts = _parts(served, value.count);
            memcpy(static_cast<void *>(parts), value.parts, sizeof(known_t) * value.count);
            parts[path[0]] = _with(served, value.parts[path[0]], path + 1, count - 1, written);
            known_t made = value;
            made.parts = parts;
            return made;
        }

        // `value` with `added` after its parts.
        static known_t _longer(served_t *served, const known_t &value, const known_t *added, uint32_t count)
        {
            known_t *parts = _parts(served, value.count + count);
            if (value.count > 0)
            {
                memcpy(static_cast<void *>(parts), value.parts, sizeof(known_t) * value.count);
            }
            memcpy(static_cast<void *>(parts + value.count), added, sizeof(known_t) * count);
            known_t made = value;
            made.parts = parts;
            made.count = value.count + count;
            return made;
        }

        // Whether the function goes on after the statement.
        static bool _run(served_t *served, const function_t &function, const statement_t &statement)
        {
            const table_t *table = served->table;
            if (statement.step == step_t::raise)
            {
                const bool raises = _value(served, statement.value).bits != 0;
                if (raises)
                {
                    raise(served->call, served->offered->trap);
                }
                return !raises;
            }
            known_t *written = &served->arguments[statement.parameter];
            const uint32_t type = function.parameters[statement.parameter].type;
            const known_t value = statement.step == step_t::remove ? known_t{} : _value(served, statement.value);
            switch (statement.step)
            {
            case step_t::write:
                *written = _with(served, *written, statement.path, statement.path_count, value);
                break;
            case step_t::write_element:
            {
                const int64_t at = static_cast<int64_t>(_value(served, statement.at).bits);
                if (at >= 0 && at < static_cast<int64_t>(written->count))
                {
                    const uint32_t path = static_cast<uint32_t>(at);
                    *written = _with(served, *written, &path, 1, value);
                }
                break;
            }
            case step_t::push:
                *written = _longer(served, *written, &value, 1);
                break;
            case step_t::insert:
            {
                const known_t entry[2] = {_value(served, statement.at), value};
                const uint32_t found = _entry_of(table, type, *written, entry[0]);
                const uint32_t path = found + 1;
                *written = found == NONE ? _longer(served, *written, entry, 2) : _with(served, *written, &path, 1, value);
                break;
            }
            case step_t::remove:
            {
                const uint32_t found = _entry_of(table, type, *written, _value(served, statement.at));
                if (found != NONE)
                {
                    known_t *parts = _parts(served, written->count);
                    memcpy(static_cast<void *>(parts), written->parts, sizeof(known_t) * found);
                    memcpy(static_cast<void *>(parts + found), written->parts + found + 2, sizeof(known_t) * (written->count - found - 2));
                    written->parts = parts;
                    written->count -= 2;
                }
                break;
            }
            case step_t::raise:
                break; // above
            }
            return true;
        }

        // ---- what a run is told -------------------------------------------------------------------------------------

        static void _tell(run_t *run, const char *text, uint32_t length)
        {
            if (length > run->told_room - run->told_length)
            {
                const uint32_t room = 2 * run->told_room + length + 256;
                char *told = static_cast<char *>(run->allocator->allocate(run->allocator->user_data, room, 1));
                run->refused = run->refused || told == nullptr;
                if (told == nullptr)
                {
                    return;
                }
                if (run->told != nullptr)
                {
                    memcpy(told, run->told, run->told_length);
                    run->allocator->free(run->allocator->user_data, run->told, run->told_room, 1);
                }
                run->told = told;
                run->told_room = room;
            }
            memcpy(run->told + run->told_length, text, length);
            run->told_length += length;
        }

        // A value's text, whose form is this library's own: two are alike where the values are, bit for bit.
        static void _tell_value(served_t *served, uint32_t type, const known_t &value)
        {
            const type_t &row = served->table->types[type];
            char text[32];
            if (row.kind == kind_t::text)
            {
                _tell(served->run, "\"", 1);
                _tell(served->run, value.text, value.length);
                _tell(served->run, "\"", 1);
            }
            else if (_is_floats(row.kind) || row.kind == kind_t::integer_vector || row.kind == kind_t::matrix || row.kind == kind_t::structure || row.kind == kind_t::optional || row.kind == kind_t::fixed || row.kind == kind_t::array || row.kind == kind_t::map)
            {
                _tell(served->run, "{", 1);
                for (uint32_t at = 0; at < value.count; at++)
                {
                    if (_is_floats(row.kind) || row.kind == kind_t::integer_vector)
                    {
                        _tell(served->run, text, static_cast<uint32_t>(snprintf(text, sizeof(text), "%llx", static_cast<unsigned long long>(value.parts[at].bits))));
                    }
                    else
                    {
                        const uint32_t of = row.kind == kind_t::structure ? served->table->fields[served->table->structures[row.index].first + at] : row.kind == kind_t::map && at % 2 == 0 ? row.key : row.element;
                        _tell_value(served, of, value.parts[at]);
                    }
                    _tell(served->run, " ", 1);
                }
                _tell(served->run, "}", 1);
            }
            else
            {
                _tell(served->run, text, static_cast<uint32_t>(snprintf(text, sizeof(text), "%llx", static_cast<unsigned long long>(value.bits))));
            }
        }

        // ---- a call -------------------------------------------------------------------------------------------------

        static bool _is_scalar(kind_t kind)
        {
            return static_cast<uint32_t>(kind) <= static_cast<uint32_t>(kind_t::float64) || kind == kind_t::enumeration || kind == kind_t::handle;
        }

        // A number, a bool, an enum's value or a handle as the public header holds one.
        static value_t _scalar(const table_t *table, uint32_t type, uint64_t bits)
        {
            static constexpr value_type_t TYPES[] = {value_type_t::boolean, value_type_t::int8, value_type_t::int16, value_type_t::int32, value_type_t::int64, value_type_t::uint8,
                                                     value_type_t::uint16, value_type_t::uint32, value_type_t::uint64, value_type_t::float32, value_type_t::float64};
            const kind_t kind = _number_kind(table, table->types[type]);
            value_t value = {.type = TYPES[static_cast<uint32_t>(kind)], .as = {}};
            memcpy(static_cast<void *>(&value.as), &bits, _bytes_of(kind));
            return value;
        }

        static known_t _argument(served_t *served, const parameter_t &parameter, uint32_t index)
        {
            const table_t *table = served->table;
            const type_t &row = table->types[parameter.type];
            if (row.kind == kind_t::function)
            {
                return {};
            }
            if (parameter.span)
            {
                const span_t<const uint8_t> *span = static_cast<const span_t<const uint8_t> *>(argument_bytes(served->call, index, sizeof(span_t<const uint8_t>)));
                return span == nullptr ? known_t{} : _load_elements(served, row.element, span->first, span->count);
            }
            const layout_t layout = layout_of_type(table, parameter.type);
            if (!parameter.held && _is_scalar(row.kind))
            {
                known_t value = {};
                const kind_t kind = _number_kind(table, row);
                const scalar_t given = argument(served->call, index, _scalar(table, parameter.type, 0).type);
                memcpy(&value.bits, static_cast<const void *>(&given), _bytes_of(kind));
                value.bits = _wrapped(kind, value.bits);
                return value;
            }
            const uint8_t *bytes = nullptr;
            if (!parameter.held)
            {
                bytes = static_cast<const uint8_t *>(argument_bytes(served->call, index, layout.size));
            }
            else
            {
                uint8_t *copied = _take(served, layout.size);
                const bool taken = parameter.mode == parameter_mode_t::mutable_reference ? hold_argument(served->call, index, copied, layout.size) : copy_argument(served->call, index, copied, layout.size);
                bytes = taken ? copied : nullptr;
            }
            served->full = served->full || bytes == nullptr; // said as the room's end is: neither should ever be
            return bytes == nullptr ? _default(served, parameter.type) : _load(served, parameter.type, bytes);
        }

        // The value over bytes that held another: made whole first, so nothing of the old one stands in it.
        static bool _store_over(served_t *served, uint32_t type, const known_t &value, uint8_t *to)
        {
            const uint32_t size = layout_of_type(served->table, type).size;
            uint8_t *bytes = _take(served, size);
            const bool stored = _store(served, type, value, bytes);
            memcpy(to, bytes, stored ? size : 0);
            return stored;
        }

        bool is_numbers(const table_t *table, uint32_t type)
        {
            const type_t &row = table->types[type];
            bool numbers = (static_cast<uint32_t>(row.kind) >= static_cast<uint32_t>(kind_t::int8) && static_cast<uint32_t>(row.kind) <= static_cast<uint32_t>(kind_t::float64)) || _is_floats(row.kind) || row.kind == kind_t::integer_vector || row.kind == kind_t::matrix || row.kind == kind_t::structure;
            for (uint32_t field = 0; row.kind == kind_t::structure && field < table->structures[row.index].count && numbers; field++)
            {
                numbers = is_numbers(table, table->fields[table->structures[row.index].first + field]);
            }
            return numbers;
        }

        // Whether no statement wrote a part: it is still the very value that was read, not only an equal one.
        static bool _is_as_read(const known_t &before, const known_t &after)
        {
            return memcmp(static_cast<const void *>(&before), static_cast<const void *>(&after), sizeof(known_t)) == 0;
        }

        static uint32_t *_wrote(served_t *served, writing_t writing, kind_t kind)
        {
            return &served->run->wrote.count[static_cast<uint32_t>(writing)][static_cast<uint32_t>(kind)];
        }

        // What a `&mutable` parameter came to, written where the script lent it.
        static bool _write_back(served_t *served, const parameter_t &parameter, uint32_t index, const known_t &before, const known_t &after)
        {
            const table_t *table = served->table;
            const type_t &row = table->types[parameter.type];
            const layout_t layout = layout_of_type(table, parameter.type);
            const bool plain = is_plain(table, parameter.type);
            const bool elements = parameter.span || row.kind == kind_t::fixed || row.kind == kind_t::array;
            const uint32_t size = elements ? layout_of_type(table, row.element).size : 0;
            uint32_t changed = elements ? 0 : 1;
            for (uint32_t at = 0; at < after.count && elements && before.count == after.count; at++)
            {
                changed += _is_as_read(before.parts[at], after.parts[at]) ? 0 : 1;
            }
            uint32_t count = 0;
            uint8_t *lent = nullptr;
            bool stored = true;
            if (parameter.writing == writing_t::in_place && !parameter.span && plain && !_is_scalar(row.kind)) // a number stands in no bytes
            {
                *_wrote(served, writing_t::in_place, row.kind) += changed;
                lent = static_cast<uint8_t *>(lent_bytes(served->call, index, layout.size));
                return lent != nullptr && _store_over(served, parameter.type, after, lent);
            }
            if (parameter.writing == writing_t::in_place && elements && is_numbers(table, row.element) && before.count == after.count)
            {
                *_wrote(served, writing_t::in_place, row.kind) += changed;
                if (parameter.span)
                {
                    const span_t<uint8_t> *span = static_cast<const span_t<uint8_t> *>(argument_bytes(served->call, index, sizeof(span_t<uint8_t>)));
                    lent = span->first;
                    count = span->count;
                }
                else
                {
                    lent = static_cast<uint8_t *>(lent_elements(served->call, index, size, &count));
                }
                for (uint32_t at = 0; at < count && stored; at++)
                {
                    stored = _store_over(served, row.element, after.parts[at], lent + at * size);
                }
                return stored && count == after.count;
            }
            if (parameter.span || (parameter.writing == writing_t::by_element && elements && before.count == after.count))
            {
                *_wrote(served, writing_t::by_element, row.kind) += changed;
                for (uint32_t at = 0; at < after.count && stored; at++)
                {
                    uint8_t *bytes = _take(served, size);
                    stored = _store(served, row.element, after.parts[at], bytes);
                    if (stored && !_is_as_read(before.parts[at], after.parts[at]))
                    {
                        write_element(served->call, index, at, bytes, size);
                    }
                }
                return stored;
            }
            *_wrote(served, writing_t::whole, row.kind) += 1;
            if (_is_scalar(row.kind))
            {
                write(served->call, index, _scalar(table, parameter.type, after.bits));
                return true;
            }
            uint8_t *bytes = _take(served, layout.size);
            stored = _store(served, parameter.type, after, bytes);
            if (stored)
            {
                write_bytes(served->call, index, bytes, layout.size);
            }
            return stored;
        }

        static bool _give(served_t *served, uint32_t type, uint32_t index, const known_t &value)
        {
            const kind_t kind = served->table->types[type].kind;
            if (_is_scalar(kind))
            {
                give(served->call, index, _scalar(served->table, type, value.bits));
                return true;
            }
            if (kind == kind_t::text && index % 2 == 0)
            {
                give_text(served->call, index, {.data = value.text, .length = value.length});
                return true;
            }
            const uint32_t size = layout_of_type(served->table, type).size;
            uint8_t *bytes = _take(served, size);
            const bool stored = _store(served, type, value, bytes);
            if (stored)
            {
                give_bytes(served->call, index, bytes, size);
            }
            return stored;
        }

        void serve(host_call_t *call, void *data)
        {
            const serving_t *serving = static_cast<const serving_t *>(data);
            const table_t *table = serving->offered->table;
            const function_t &function = table->functions[serving->function];
            run_t *run = static_cast<run_t *>(user_data(call));
            served_t served = {.table = table, .offered = serving->offered, .call = call, .run = run, .room = static_cast<uint8_t *>(run->allocator->allocate(run->allocator->user_data, ROOM, 16)), .capacity = ROOM};
            if (served.room == nullptr)
            {
                run->refused = true;
                raise_out_of_memory(call);
                return;
            }
            known_t before[PARAMETERS_MOST] = {};
            for (uint32_t at = 0; at < function.parameter_count; at++)
            {
                before[at] = _argument(&served, function.parameters[at], at);
                served.arguments[at] = before[at];
            }
            const bool told = function.effect == effect_t::writes || function.effect == effect_t::may_call_script || function.role == role_t::event;
            if (told)
            {
                char name[16];
                _tell(run, name, static_cast<uint32_t>(snprintf(name, sizeof(name), "f_%u", serving->function)));
                for (uint32_t at = 0; at < function.parameter_count; at++)
                {
                    _tell(run, " ", 1);
                    _tell_value(&served, function.parameters[at].type, before[at]);
                }
                _tell(run, "\n", 1);
            }
            bool going = true;
            for (uint32_t at = 0; at < function.count && going; at++)
            {
                going = _run(&served, function, table->statements[function.first + at]) && !served.ended;
            }
            bool stored = true;
            known_t gives[RESULTS_MOST] = {};
            for (uint32_t at = 0; at < function.result_count && going; at++)
            {
                gives[at] = _value(&served, function.gives[at]);
                going = !served.ended;
            }
            if (served.ended && trap(context_of(call)).kind == trap_kind_t::out_of_memory)
            {
                raise_out_of_memory(call); // the script's function had none, and no more has this one (20)
            }
            else if (served.ended)
            {
                raise(call, serving->offered->trap);
            }
            for (uint32_t at = 0; at < function.parameter_count && going && stored; at++)
            {
                stored = function.parameters[at].mode != parameter_mode_t::mutable_reference || _write_back(&served, function.parameters[at], at, before[at], served.arguments[at]);
            }
            for (uint32_t at = 0; at < function.result_count && going && stored; at++)
            {
                stored = _give(&served, function.results[at], at, gives[at]);
            }
            run->written += told ? 1 : 0;
            if (!stored || served.full)
            {
                run->refused = true;
                raise_out_of_memory(call);
            }
            run->allocator->free(run->allocator->user_data, served.room, ROOM, 16);
        }

        uint64_t constant_bytes(const table_t *table, const constant_t &constant, void *bytes, uint64_t room)
        {
            alignas(16) uint8_t taken[8192];
            served_t served = {.table = table, .room = taken, .capacity = sizeof(taken)};
            const known_t value = _value(&served, constant.value);
            const bool text = table->types[constant.type].kind == kind_t::text;
            const uint64_t size = text ? value.length : layout_of_type(table, constant.type).size;
            if (size > room || served.full)
            {
                return 0;
            }
            if (text)
            {
                memcpy(bytes, value.text, value.length);
                return size;
            }
            memset(bytes, 0, static_cast<size_t>(size));
            return _store(&served, constant.type, value, static_cast<uint8_t *>(bytes)) ? size : 0;
        }

        bool is_plain(const table_t *table, uint32_t type)
        {
            const type_t &row = table->types[type];
            bool plain = row.kind != kind_t::text && row.kind != kind_t::array && row.kind != kind_t::map;
            if (row.kind == kind_t::optional || row.kind == kind_t::fixed)
            {
                return is_plain(table, row.element);
            }
            for (uint32_t field = 0; row.kind == kind_t::structure && field < table->structures[row.index].count && plain; field++)
            {
                plain = is_plain(table, table->fields[table->structures[row.index].first + field]);
            }
            return plain;
        }

        // ---- a run --------------------------------------------------------------------------------------------------

        void begin(run_t *run, const allocator_t *allocator)
        {
            destroy(run);
            run->allocator = allocator;
        }

        void destroy(run_t *run)
        {
            if (run->told != nullptr)
            {
                run->allocator->free(run->allocator->user_data, run->told, run->told_room, 1);
            }
            *run = {};
        }

        bool same(const run_t *one, const run_t *other)
        {
            return one->written == other->written && one->refused == other->refused && one->told_length == other->told_length && (one->told_length == 0 || memcmp(one->told, other->told, one->told_length) == 0);
        }
    } // namespace drawn_module
} // namespace pyco_script
