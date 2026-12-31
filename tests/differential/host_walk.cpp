// differential/host_walk.cpp - a host that calls everything a compiled program lets it (host_walk.h).

#include "host_walk.h"

#include "test/test.h"
#include "test_host/test_host.h"

#include <pyco-script/src/compile_time/compile_time.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace differential
    {
        namespace
        {
            constexpr size_t _ROOM = size_t(1) << 20; // the bytes of one call's values, a side
            constexpr uint32_t _PARAMETERS_MOST = 24;
            constexpr uint32_t _RESULTS_MOST = 8;
            constexpr uint32_t _ELEMENTS_MOST = 5; // of a batch
            constexpr uint32_t _KEPT_MOST = 16;
            constexpr uint32_t _DEEPEST = 4; // past which an array, a map and an optional are empty
            constexpr uint64_t _STEPS_MOST = 20'000;

            // One level's program, with a context, a test host's run and memory of its own.
            struct side_t
            {
                const program_t *program;
                context_t *context;
                test_host::run_t told;
                void *room;
                arena_t arena;
                test::random_t random;
                string_t text; // one that its program's own text holds, for the other side to refuse; or empty
            };

            // A parameter or a result: its type on each side, how it is passed, and for a span its element's.
            struct place_t
            {
                host_type_t types[2];
                layout_t layout;
                parameter_mode_t mode;
                bool span;
                host_type_t elements[2];
                layout_t element_layout;
                bool counted; // it holds a string, an array, a map or an interface's value
                bool string;  // it is a string itself
            };

            // A function the walk adds to a program, whose answer is what it was given (`walk_files`).
            enum class echo_t : uint32_t
            {
                none = 0,
                given, // `function(value T) T`
                put,   // `function(&mutable to T, value T)`
            };
            constexpr const char *_GIVEN = "walk_given_";
            constexpr const char *_PUT = "walk_put_";
            // And one that gives a text of the program's own.
            constexpr const char *_TEXT = "walk_text";

            struct entry_shape_t
            {
                echo_t echo;
                function_t functions[2];
                place_t places[_PARAMETERS_MOST + _RESULTS_MOST];
                uint32_t parameter_count;
                uint32_t result_count;
            };

            // A value an entry gave, kept past it by the host.
            struct kept_t
            {
                void *bytes[2];
                host_type_t types[2];
                layout_t layout;
            };

            constexpr uint32_t _HELD_MOST = 512;
            struct held_t
            {
                void *bytes;
                host_type_t type;
                uint32_t size;
                uint32_t side;
            };

            struct walk_t
            {
                const allocator_t *allocator;
                walk_report_t *report;
                side_t sides[2]; // unoptimized, optimized
                test::random_t random;
                kept_t kept[_KEPT_MOST];
                uint32_t kept_count;
                text_t entry; // the one in hand, and its round, for the report
                uint32_t round;
                bool past_room;
                // The values of the host's own that the call in hand made, given back once it is judged.
                held_t held[_HELD_MOST];
                uint32_t held_count;
            };

            bool _differs(walk_t *walk, const char *what, const char *more = "", uint32_t more_length = UINT32_MAX)
            {
                if (walk->report->difference.bytes.count == 0)
                {
                    char text[640];
                    snprintf(text, sizeof(text), "`%.*s`, round %u: %s%.*s", static_cast<int>(walk->entry.length), walk->entry.data, walk->round, what,
                             static_cast<int>(more_length == UINT32_MAX ? strlen(more) : more_length), more);
                    PYCO_SCRIPT_UNUSED(core::append(&walk->report->difference, core::text(text)));
                }
                return false;
            }

            // Zeroed bytes of the call in hand, aligned as asked; null once the room is taken.
            uint8_t *_take(walk_t *walk, side_t *side, uint64_t size, uint32_t alignment)
            {
                const allocator_t *allocator = allocator_of(&side->arena);
                void *bytes = allocator->allocate(allocator->user_data, static_cast<size_t>(size == 0 ? 1 : size), alignment == 0 ? 1 : alignment);
                if (bytes == nullptr)
                {
                    walk->past_room = true;
                    return nullptr;
                }
                memset(bytes, 0, static_cast<size_t>(size == 0 ? 1 : size));
                return static_cast<uint8_t *>(bytes);
            }

            // ---- what a type is -------------------------------------------------------------------------------------

            enum class holds_t : uint32_t
            {
                plain = 0,
                counted,   // a string, an array, a map, somewhere in it
                interface, // an interface's value that would have to be made
            };

            // The most of what a value of the type holds, in the order above. An array, a map and an optional can be
            // empty, so what they hold asks for no interface's value.
            holds_t _holds(const program_t *program, host_type_t type, uint32_t depth)
            {
                const type_info_t info = type_info(program, type);
                holds_t most = holds_t::plain;
                switch (info.kind)
                {
                case type_kind_t::none:
                case type_kind_t::interface:
                case type_kind_t::function:
                    return holds_t::interface;
                case type_kind_t::string:
                case type_kind_t::array:
                case type_kind_t::map:
                    return holds_t::counted;
                case type_kind_t::optional:
                case type_kind_t::distinct:
                case type_kind_t::fixed_array:
                case type_kind_t::span:
                {
                    if (depth > 24)
                    {
                        return holds_t::counted;
                    }
                    most = _holds(program, info.parts[0], depth + 1);
                    return info.kind == type_kind_t::optional && most == holds_t::interface ? holds_t::counted : most;
                }
                case type_kind_t::structure:
                case type_kind_t::enumeration:
                {
                    const declaration_t declared = declaration_of(program, type);
                    for (uint32_t index = 0; index < declared.member_count && depth <= 24; index++)
                    {
                        const member_t member = member_at(program, declared, index);
                        if (info.kind == type_kind_t::structure)
                        {
                            holds_t held = _holds(program, member.type, depth + 1);
                            most = held > most ? held : most;
                        }
                        for (uint32_t part = 0; part < member.member_count && info.kind == type_kind_t::enumeration; part++)
                        {
                            holds_t held = _holds(program, member_at(program, member, part).type, depth + 1);
                            held = held == holds_t::interface ? holds_t::counted : held; // another case is drawn
                            most = held > most ? held : most;
                        }
                    }
                    return most;
                }
                case type_kind_t::result:
                {
                    // Either of its two can be made alone; what several values are isn't said of the type.
                    const bool given = type_info(program, info.parts[0]).kind != type_kind_t::none && _holds(program, info.parts[0], depth + 1) != holds_t::interface;
                    return given || _holds(program, info.parts[1], depth + 1) != holds_t::interface ? holds_t::counted : holds_t::interface;
                }
                case type_kind_t::scalar:
                case type_kind_t::vector:
                case type_kind_t::handle:
                    return most;
                }
                return most;
            }

            // ---- drawing a value ------------------------------------------------------------------------------------

            constexpr const char *_TEXTS[] = {"", "a", "zebra", "h\xC3\xA9llo", "\xE2\x82\xAC 5", "a text longer than any short one is kept in place", "0", "-7"};

            void _draw_scalar(test::random_t *random, value_type_t type, uint8_t *to)
            {
                static constexpr int64_t EDGES[] = {0, 1, -1, 2, 7, 100, INT32_MAX, INT32_MIN, INT64_MAX, INT64_MIN, 127, -128, 255, 32767, 65535};
                static constexpr double FLOATS[] = {0.0, -0.0, 1.0, -1.5, 0.1, 3.25, 1e10, -1e-3, 16777217.0, 1e300, -1e300, 5e-324};
                const uint64_t drawn = test::below(random, 4) == 0 ? test::next(random) : static_cast<uint64_t>(EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(EDGES))]);
                const double real = test::below(random, 16) == 0 ? static_cast<double>(NAN) : test::below(random, 12) == 0 ? static_cast<double>(INFINITY) : FLOATS[test::below(random, PYCO_SCRIPT_COUNT_OF(FLOATS))];
                switch (type)
                {
                case value_type_t::none:
                    return;
                case value_type_t::boolean:
                    *to = drawn & 1;
                    return;
                case value_type_t::int8:
                case value_type_t::uint8:
                {
                    const uint8_t value = static_cast<uint8_t>(drawn);
                    memcpy(to, &value, sizeof(value));
                    return;
                }
                case value_type_t::int16:
                case value_type_t::uint16:
                {
                    const uint16_t value = static_cast<uint16_t>(drawn);
                    memcpy(to, &value, sizeof(value));
                    return;
                }
                case value_type_t::int32:
                case value_type_t::uint32:
                {
                    const uint32_t value = static_cast<uint32_t>(drawn);
                    memcpy(to, &value, sizeof(value));
                    return;
                }
                case value_type_t::int64:
                case value_type_t::uint64:
                    memcpy(to, &drawn, sizeof(drawn));
                    return;
                case value_type_t::float32:
                {
                    const float32_t value = static_cast<float32_t>(real);
                    memcpy(to, &value, sizeof(value));
                    return;
                }
                case value_type_t::float64:
                    memcpy(to, &real, sizeof(real));
                    return;
                }
            }

            // An integer's low bytes, as many as its type has.
            void _put_integer(uint8_t *to, uint64_t value, uint32_t size)
            {
                for (uint32_t byte = 0; byte < size; byte++)
                {
                    to[byte] = static_cast<uint8_t>(value >> (8 * byte));
                }
            }

            uint64_t _integer(const uint8_t *from, uint32_t size)
            {
                uint64_t value = 0;
                for (uint32_t byte = 0; byte < size; byte++)
                {
                    value |= static_cast<uint64_t>(from[byte]) << (8 * byte);
                }
                return value;
            }

            // Where what a `T or E` holds begins, past its tag.
            uint32_t _result_offset(const type_info_t &info)
            {
                return info.alignment < sizeof(uint32_t) ? static_cast<uint32_t>(sizeof(uint32_t)) : info.alignment;
            }

            // The case of a payload's enum whose tag is `tag`; its kind `none` for no case.
            member_t _case_of(const program_t *program, const declaration_t &declared, uint64_t tag)
            {
                for (uint32_t index = 0; index < declared.member_count; index++)
                {
                    const member_t each = member_at(program, declared, index);
                    if (each.value == tag)
                    {
                        return each;
                    }
                }
                return {};
            }

            // A value of the type into zeroed bytes, its strings, arrays and maps made for the side's next entry. False
            // when it was refused, said in the report, or past the walk's room.
            bool _draw(walk_t *walk, side_t *side, host_type_t type, uint8_t *to, uint32_t depth)
            {
                const program_t *program = side->program;
                const type_info_t info = type_info(program, type);
                reason_t why = {};
                switch (info.kind)
                {
                case type_kind_t::none:
                case type_kind_t::interface:
                case type_kind_t::function:
                case type_kind_t::span:
                    return _differs(walk, "a value asked of a type a host can't make");
                case type_kind_t::result:
                {
                    // Its tag, 0 for what a success gives, and past it the value, at the most aligned of the two.
                    const bool gives = type_info(program, info.parts[0]).kind != type_kind_t::none && _holds(program, info.parts[0], 0) != holds_t::interface;
                    const bool fails = _holds(program, info.parts[1], 0) != holds_t::interface && (!gives || test::below(&side->random, 2) == 0);
                    _put_integer(to, fails ? 1 : 0, sizeof(uint32_t));
                    return _draw(walk, side, info.parts[fails ? 1 : 0], to + _result_offset(info), depth + 1);
                }
                case type_kind_t::scalar:
                    _draw_scalar(&side->random, info.scalar, to);
                    return true;
                case type_kind_t::string:
                {
                    const char *text = _TEXTS[test::below(&side->random, PYCO_SCRIPT_COUNT_OF(_TEXTS))];
                    string_t made = {};
                    if (!make_text(side->context, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, &made, &why))
                    {
                        return _differs(walk, "a text was refused: ", why.text);
                    }
                    memcpy(to, &made, sizeof(made));
                    return true;
                }
                case type_kind_t::handle:
                    _put_integer(to, test::below(&side->random, 4), info.size);
                    return true;
                case type_kind_t::vector:
                {
                    const bool matrix = type_info(program, info.parts[0]).kind == type_kind_t::vector;
                    const uint32_t size = info.length == 0 ? 0 : info.size / info.length;
                    for (uint32_t index = 0; index < info.length; index++)
                    {
                        if (matrix && !_draw(walk, side, info.parts[0], to + index * size, depth))
                        {
                            return false;
                        }
                        if (!matrix)
                        {
                            _draw_scalar(&side->random, info.scalar, to + index * size);
                        }
                    }
                    return true;
                }
                case type_kind_t::distinct:
                    return _draw(walk, side, info.parts[0], to, depth);
                case type_kind_t::structure:
                {
                    const declaration_t declared = declaration_of(program, type);
                    if (declared.kind == declared_t::none)
                    {
                        // The host's own, whose fields its host knows: what its default is.
                        return initialize(program, type, to, info.size, &why) || _differs(walk, "a host's struct has no default: ", why.text);
                    }
                    for (uint32_t index = 0; index < declared.member_count; index++)
                    {
                        const member_t field = member_at(program, declared, index);
                        if (!_draw(walk, side, field.type, to + field.offset, depth + 1))
                        {
                            return false;
                        }
                    }
                    return true;
                }
                case type_kind_t::enumeration:
                {
                    const declaration_t declared = declaration_of(program, type);
                    if (declared.kind == declared_t::none || declared.member_count == 0)
                    {
                        return initialize(program, type, to, info.size, &why) || _differs(walk, "a host's enum has no default: ", why.text);
                    }
                    // A case whose payload a host can make; the first that is one, from the one drawn.
                    const uint32_t from = test::below(&side->random, declared.member_count);
                    for (uint32_t step = 0; step < declared.member_count; step++)
                    {
                        const member_t drawn = member_at(program, declared, (from + step) % declared.member_count);
                        bool made = depth <= _DEEPEST || drawn.member_count == 0 || step + 1 == declared.member_count;
                        for (uint32_t part = 0; part < drawn.member_count && made; part++)
                        {
                            made = _holds(program, member_at(program, drawn, part).type, 0) != holds_t::interface;
                        }
                        if (!made)
                        {
                            continue;
                        }
                        _put_integer(to, drawn.value, info.scalar == value_type_t::none ? sizeof(uint32_t) : info.size);
                        for (uint32_t part = 0; part < drawn.member_count; part++)
                        {
                            const member_t field = member_at(program, drawn, part);
                            if (!_draw(walk, side, field.type, to + field.offset, depth + 1))
                            {
                                return false;
                            }
                        }
                        return true;
                    }
                    return _differs(walk, "an enum with no case a host can make");
                }
                case type_kind_t::optional:
                {
                    const bool made = _holds(program, info.parts[0], 0) != holds_t::interface && depth <= _DEEPEST && test::below(&side->random, 3) != 0;
                    to[type_info(program, info.parts[0]).size] = made ? 1 : 0;
                    return !made || _draw(walk, side, info.parts[0], to, depth + 1);
                }
                case type_kind_t::fixed_array:
                {
                    const uint32_t size = info.length == 0 ? 0 : info.size / info.length;
                    for (uint32_t index = 0; index < info.length; index++)
                    {
                        if (!_draw(walk, side, info.parts[0], to + static_cast<uint64_t>(index) * size, depth + 1))
                        {
                            return false;
                        }
                    }
                    return true;
                }
                case type_kind_t::array:
                {
                    const type_info_t element = type_info(program, info.parts[0]);
                    const uint32_t count = depth > _DEEPEST || _holds(program, info.parts[0], 0) == holds_t::interface ? 0 : test::below(&side->random, 5);
                    uint8_t *elements = _take(walk, side, static_cast<uint64_t>(count) * element.size, element.alignment);
                    if (elements == nullptr)
                    {
                        return false;
                    }
                    for (uint32_t index = 0; index < count; index++)
                    {
                        if (!_draw(walk, side, info.parts[0], elements + static_cast<uint64_t>(index) * element.size, depth + 1))
                        {
                            return false;
                        }
                    }
                    return count == 0 || make_array(side->context, program, type, elements, count, element.size, to, &why) || _differs(walk, "an array was refused: ", why.text);
                }
                case type_kind_t::map:
                {
                    const type_info_t key = type_info(program, info.parts[0]);
                    const type_info_t value = type_info(program, info.parts[1]);
                    const uint32_t count = depth > _DEEPEST || _holds(program, info.parts[1], 0) == holds_t::interface ? 0 : test::below(&side->random, 5);
                    for (uint32_t index = 0; index < count; index++)
                    {
                        uint8_t *held_key = _take(walk, side, key.size, key.alignment);
                        uint8_t *held = _take(walk, side, value.size, value.alignment);
                        if (held_key == nullptr || held == nullptr || !_draw(walk, side, info.parts[0], held_key, depth + 1) || !_draw(walk, side, info.parts[1], held, depth + 1))
                        {
                            return false;
                        }
                        if (!insert_entry(side->context, program, type, held_key, key.size, held, value.size, to, &why))
                        {
                            return _differs(walk, "an entry was refused: ", why.text);
                        }
                    }
                    return true;
                }
                }
                return false;
            }

            // ---- two values, one on each side -----------------------------------------------------------------------

            bool _same_scalar(value_type_t type, const uint8_t *one, const uint8_t *other, uint32_t size)
            {
                if (type == value_type_t::float32)
                {
                    float32_t values[2];
                    memcpy(&values[0], one, sizeof(float32_t));
                    memcpy(&values[1], other, sizeof(float32_t));
                    return memcmp(one, other, sizeof(float32_t)) == 0 || (values[0] != values[0] && values[1] != values[1]);
                }
                if (type == value_type_t::float64)
                {
                    float64_t values[2];
                    memcpy(&values[0], one, sizeof(float64_t));
                    memcpy(&values[1], other, sizeof(float64_t));
                    return memcmp(one, other, sizeof(float64_t)) == 0 || (values[0] != values[0] && values[1] != values[1]);
                }
                return memcmp(one, other, size) == 0;
            }

            // Whether two values of one type, each of its own program, are the same part by part: a NaN any NaN, a map
            // in its own order, and an interface's value whatever it holds, which a host can't look into.
            bool _same(const program_t *const programs[2], const host_type_t types[2], const uint8_t *one, const uint8_t *other)
            {
                const type_info_t info = type_info(programs[0], types[0]);
                const type_info_t twin = type_info(programs[1], types[1]);
                if (info.kind != twin.kind || info.size != twin.size || info.length != twin.length)
                {
                    return false;
                }
                const host_type_t parts[2][2] = {{info.parts[0], twin.parts[0]}, {info.parts[1], twin.parts[1]}};
                switch (info.kind)
                {
                case type_kind_t::none:
                case type_kind_t::interface:
                case type_kind_t::function:
                case type_kind_t::span:
                    return true;
                case type_kind_t::scalar:
                    return _same_scalar(info.scalar, one, other, info.size);
                case type_kind_t::handle:
                    return memcmp(one, other, info.size) == 0;
                case type_kind_t::string:
                {
                    string_t texts[2];
                    memcpy(&texts[0], one, sizeof(string_t));
                    memcpy(&texts[1], other, sizeof(string_t));
                    const text_t first = text_of(texts[0]);
                    const text_t second = text_of(texts[1]);
                    return first.length == second.length && (first.length == 0 || memcmp(first.data, second.data, first.length) == 0);
                }
                case type_kind_t::vector:
                case type_kind_t::fixed_array:
                {
                    const bool scalars = info.kind == type_kind_t::vector && type_info(programs[0], info.parts[0]).kind != type_kind_t::vector;
                    const uint32_t size = info.length == 0 ? 0 : info.size / info.length;
                    bool same = true;
                    for (uint32_t index = 0; index < info.length && same; index++)
                    {
                        const uint64_t at = static_cast<uint64_t>(index) * size;
                        same = scalars ? _same_scalar(info.scalar, one + at, other + at, size) : _same(programs, parts[0], one + at, other + at);
                    }
                    return same;
                }
                case type_kind_t::distinct:
                    return _same(programs, parts[0], one, other);
                case type_kind_t::structure:
                {
                    const declaration_t declared[2] = {declaration_of(programs[0], types[0]), declaration_of(programs[1], types[1])};
                    if (declared[0].kind == declared_t::none)
                    {
                        return memcmp(one, other, info.size) == 0;
                    }
                    bool same = declared[0].member_count == declared[1].member_count;
                    for (uint32_t index = 0; index < declared[0].member_count && same; index++)
                    {
                        const member_t fields[2] = {member_at(programs[0], declared[0], index), member_at(programs[1], declared[1], index)};
                        const host_type_t of[2] = {fields[0].type, fields[1].type};
                        same = fields[0].offset == fields[1].offset && _same(programs, of, one + fields[0].offset, other + fields[1].offset);
                    }
                    return same;
                }
                case type_kind_t::enumeration:
                {
                    const uint32_t size = info.scalar == value_type_t::none ? sizeof(uint32_t) : info.size;
                    if (memcmp(one, other, size) != 0)
                    {
                        return false;
                    }
                    const uint64_t tag = _integer(one, size);
                    const member_t cases[2] = {_case_of(programs[0], declaration_of(programs[0], types[0]), tag), _case_of(programs[1], declaration_of(programs[1], types[1]), tag)};
                    bool same = cases[0].member_count == cases[1].member_count;
                    for (uint32_t part = 0; part < cases[0].member_count && same; part++)
                    {
                        const member_t fields[2] = {member_at(programs[0], cases[0], part), member_at(programs[1], cases[1], part)};
                        const host_type_t of[2] = {fields[0].type, fields[1].type};
                        same = _same(programs, of, one + fields[0].offset, other + fields[1].offset);
                    }
                    return same;
                }
                case type_kind_t::optional:
                {
                    const uint32_t present = type_info(programs[0], info.parts[0]).size;
                    return one[present] == other[present] && (one[present] == 0 || _same(programs, parts[0], one, other));
                }
                case type_kind_t::result:
                {
                    // Several values have no type of their own to look by.
                    const uint32_t offset = _result_offset(info);
                    const uint64_t tag = _integer(one, sizeof(uint32_t));
                    const bool looked = tag == 1 || type_info(programs[0], info.parts[0]).kind != type_kind_t::none;
                    return tag == _integer(other, sizeof(uint32_t)) && (!looked || _same(programs, parts[tag == 1 ? 1 : 0], one + offset, other + offset));
                }
                case type_kind_t::array:
                {
                    uint32_t counts[2] = {};
                    const uint8_t *first = static_cast<const uint8_t *>(elements_of(one, &counts[0]));
                    const uint8_t *second = static_cast<const uint8_t *>(elements_of(other, &counts[1]));
                    const uint32_t size = type_info(programs[0], info.parts[0]).size;
                    bool same = counts[0] == counts[1];
                    for (uint32_t index = 0; index < counts[0] && same; index++)
                    {
                        same = _same(programs, parts[0], first + static_cast<uint64_t>(index) * size, second + static_cast<uint64_t>(index) * size);
                    }
                    return same;
                }
                case type_kind_t::map:
                {
                    uint64_t positions[2] = {};
                    const void *keys[2] = {};
                    const void *values[2] = {};
                    bool same = entry_count(one) == entry_count(other);
                    while (same && next_entry(one, &positions[0], &keys[0], &values[0]))
                    {
                        same = next_entry(other, &positions[1], &keys[1], &values[1]) && _same(programs, parts[0], static_cast<const uint8_t *>(keys[0]), static_cast<const uint8_t *>(keys[1])) &&
                               _same(programs, parts[1], static_cast<const uint8_t *>(values[0]), static_cast<const uint8_t *>(values[1]));
                    }
                    return same;
                }
                }
                return false;
            }

            // ---- an entry's shape -----------------------------------------------------------------------------------

            void _add(core::string_builder_t *out, const char *text)
            {
                PYCO_SCRIPT_UNUSED(core::append(out, core::text(text)));
            }

            void _add(core::string_builder_t *out, text_t text)
            {
                PYCO_SCRIPT_UNUSED(core::append(out, core::string_view_t{.data = text.data, .length = text.length}));
            }

            // What the entry declared at `index` takes and gives, found on both sides by the signature written here
            // from what the program says of it. `*drawn` says whether a host can make all of its arguments.
            bool _shape(walk_t *walk, uint32_t index, entry_shape_t *shape, bool *drawn)
            {
                *shape = {};
                *drawn = true;
                const declaration_t declared[2] = {declaration_at(walk->sides[0].program, index), declaration_at(walk->sides[1].program, index)};
                if (declared[0].name.length != declared[1].name.length || memcmp(declared[0].name.data, declared[1].name.data, declared[0].name.length) != 0 || declared[0].member_count != declared[1].member_count)
                {
                    return _differs(walk, "the two levels declare unlike");
                }
                core::string_builder_t signature = {.bytes = {.allocator = walk->allocator}};
                _add(&signature, "function(");
                uint32_t place = 0;
                for (uint32_t part = 0; part < declared[0].member_count; part++)
                {
                    const member_t members[2] = {member_at(walk->sides[0].program, declared[0], part), member_at(walk->sides[1].program, declared[1], part)};
                    const bool result = members[0].kind == member_kind_t::result;
                    if (place == PYCO_SCRIPT_COUNT_OF(shape->places) || (!result && shape->parameter_count == _PARAMETERS_MOST) || (result && shape->result_count == _RESULTS_MOST))
                    {
                        *drawn = false; // past the walk's room for it
                        core::destroy(&signature.bytes);
                        return true;
                    }
                    place_t *to = &shape->places[place++];
                    const type_info_t info = type_info(walk->sides[0].program, members[0].type);
                    const type_info_t twin = type_info(walk->sides[1].program, members[1].type);
                    const holds_t holds = _holds(walk->sides[0].program, members[0].type, 0);
                    *to = {.types = {members[0].type, members[1].type}, .layout = {.size = info.size, .alignment = info.alignment}, .mode = members[0].mode, .span = info.kind == type_kind_t::span, .elements = {}, .element_layout = {},
                           .counted = holds != holds_t::plain, .string = info.kind == type_kind_t::string};
                    if (to->span)
                    {
                        const type_info_t element = type_info(walk->sides[0].program, info.parts[0]);
                        to->elements[0] = info.parts[0];
                        to->elements[1] = twin.parts[0];
                        to->element_layout = {.size = element.size, .alignment = element.alignment};
                    }
                    if (result)
                    {
                        _add(&signature, shape->result_count == 0 ? ")@" : ", ");
                        shape->result_count++;
                    }
                    else
                    {
                        *drawn = *drawn && holds != holds_t::interface;
                        _add(&signature, shape->parameter_count == 0 ? "" : ", ");
                        _add(&signature, members[0].mode == parameter_mode_t::reference ? "&" : members[0].mode == parameter_mode_t::mutable_reference ? "&mutable " : "");
                        _add(&signature, members[0].name);
                        _add(&signature, " ");
                        shape->parameter_count++;
                    }
                    _add(&signature, info.name);
                }
                _add(&signature, shape->result_count == 0 ? ")" : shape->result_count > 1 ? ")" : "");
                // One result stands by itself, and several in parentheses.
                for (uint32_t at = 0; at < signature.bytes.count; at++)
                {
                    if (signature.bytes.data[at] == '@')
                    {
                        signature.bytes.data[at] = ' ';
                        if (shape->result_count > 1)
                        {
                            PYCO_SCRIPT_UNUSED(core::insert(&signature.bytes, at + 1, '('));
                        }
                        break;
                    }
                }
                bool found = core::push(&signature.bytes, '\0');
                for (uint32_t side = 0; side < 2 && found; side++)
                {
                    reason_t why = {};
                    shape->functions[side] = find(walk->sides[side].program, declared[side], signature.bytes.data, &why);
                    found = shape->functions[side]._of != nullptr || _differs(walk, "an entry isn't found by what is said of it: ", why.text);
                }
                core::destroy(&signature.bytes);
                return found;
            }

            // ---- the values an entry is lent ------------------------------------------------------------------------

            // The values of one place for a call or a batch: `count` of them `stride` bytes apart, or one for all.
            struct lent_t
            {
                uint8_t *bytes[2];
                uint32_t stride;
                argument_kind_t kind;
                uint32_t size; // of one as it is given
            };

            // The value at `from` copied beside it, into memory of the host's own, which `_let_go` gives back.
            uint8_t *_own(walk_t *walk, uint32_t side, host_type_t type, const uint8_t *from, layout_t layout, uint8_t *to)
            {
                reason_t why = {};
                if (walk->held_count == _HELD_MOST)
                {
                    walk->past_room = true;
                    return nullptr;
                }
                if (!copy(walk->sides[side].context, walk->sides[side].program, type, to, from, layout.size, &why))
                {
                    PYCO_SCRIPT_UNUSED(_differs(walk, "a value was not copied: ", why.text));
                    return nullptr;
                }
                walk->held[walk->held_count++] = {.bytes = to, .type = type, .size = layout.size, .side = side};
                return to;
            }

            bool _let_go(walk_t *walk)
            {
                bool kept = true;
                while (walk->held_count > 0)
                {
                    const held_t &held = walk->held[--walk->held_count];
                    reason_t why = {};
                    side_t *side = &walk->sides[held.side];
                    kept = (destroy(side->context, side->program, held.type, held.bytes, held.size, &why) || _differs(walk, "a value of the host's own was not given back: ", why.text)) && kept;
                }
                return kept;
            }

            // One value of `type` at `to` on `side`, the host's own when `owned`.
            bool _put(walk_t *walk, uint32_t side, host_type_t type, layout_t layout, bool owned, uint8_t *to)
            {
                if (!owned)
                {
                    return _draw(walk, &walk->sides[side], type, to, 0);
                }
                uint8_t *made = _take(walk, &walk->sides[side], layout.size, layout.alignment);
                return made != nullptr && _draw(walk, &walk->sides[side], type, made, 0) && _own(walk, side, type, made, layout, to) != nullptr;
            }

            // `count` values for a place, alike on both sides, or one for all where `stride` is 0.
            bool _lend(walk_t *walk, const place_t &place, uint32_t count, bool same_for_all, bool owned, lent_t *lent)
            {
                const uint32_t made = same_for_all ? 1 : count;
                const uint64_t drawn = test::next(&walk->random);
                walk->sides[0].random = {.state = drawn};
                walk->sides[1].random = {.state = drawn};
                *lent = {.bytes = {}, .stride = same_for_all ? 0 : place.layout.size, .kind = argument_kind_t::value, .size = place.layout.size};
                const bool written = place.mode == parameter_mode_t::mutable_reference;
                // A text where a string is only read: what a host that keeps no strings gives.
                if (place.string && !written && test::below(&walk->random, 3) == 0)
                {
                    lent->kind = argument_kind_t::text;
                    lent->size = sizeof(text_t);
                    lent->stride = same_for_all ? 0 : static_cast<uint32_t>(sizeof(text_t));
                    for (uint32_t side = 0; side < 2; side++)
                    {
                        lent->bytes[side] = _take(walk, &walk->sides[side], static_cast<uint64_t>(made) * sizeof(text_t), alignof(text_t));
                        for (uint32_t index = 0; index < made && lent->bytes[side] != nullptr; index++)
                        {
                            const char *text = _TEXTS[test::below(&walk->sides[side].random, PYCO_SCRIPT_COUNT_OF(_TEXTS))];
                            const text_t given = {.data = text, .length = static_cast<uint32_t>(strlen(text))};
                            memcpy(lent->bytes[side] + index * sizeof(text_t), &given, sizeof(given));
                        }
                    }
                    return !walk->past_room;
                }
                if (place.span)
                {
                    const uint32_t elements = test::below(&walk->random, 5);
                    lent->stride = 0;
                    lent->kind = written && place.counted && owned ? argument_kind_t::owned : argument_kind_t::value;
                    for (uint32_t side = 0; side < 2; side++)
                    {
                        uint8_t *bytes = _take(walk, &walk->sides[side], static_cast<uint64_t>(elements) * place.element_layout.size, place.element_layout.alignment);
                        lent->bytes[side] = _take(walk, &walk->sides[side], sizeof(span_t<uint8_t>), alignof(span_t<uint8_t>));
                        if (bytes == nullptr || lent->bytes[side] == nullptr)
                        {
                            return false;
                        }
                        for (uint32_t index = 0; index < elements; index++)
                        {
                            if (!_put(walk, side, place.elements[side], place.element_layout, owned && place.counted, bytes + static_cast<uint64_t>(index) * place.element_layout.size))
                            {
                                return false;
                            }
                        }
                        const span_t<uint8_t> span = {.first = bytes, .count = elements, .stride = place.element_layout.size};
                        memcpy(lent->bytes[side], &span, sizeof(span));
                    }
                    lent->size = sizeof(span_t<uint8_t>);
                    return true;
                }
                lent->kind = written && place.counted && owned ? argument_kind_t::owned : argument_kind_t::value;
                for (uint32_t side = 0; side < 2; side++)
                {
                    lent->bytes[side] = _take(walk, &walk->sides[side], static_cast<uint64_t>(made) * place.layout.size, place.layout.alignment);
                    for (uint32_t index = 0; index < made; index++)
                    {
                        if (lent->bytes[side] == nullptr || !_put(walk, side, place.types[side], place.layout, owned && place.counted, lent->bytes[side] + static_cast<uint64_t>(index) * place.layout.size))
                        {
                            return false;
                        }
                    }
                }
                return true;
            }

            // A value kept from an earlier entry in place of one drawn, itself, so an entry that writes it writes what
            // the host keeps; false when none is of the place's type.
            bool _lend_kept(walk_t *walk, const place_t &place, lent_t *lent)
            {
                for (uint32_t step = 0; step < walk->kept_count && !place.span; step++)
                {
                    const kept_t &kept = walk->kept[(step + walk->round) % walk->kept_count];
                    if (is_one_type(walk->sides[0].program, kept.types[0], place.types[0]))
                    {
                        const bool owned = place.mode == parameter_mode_t::mutable_reference && place.counted;
                        *lent = {.bytes = {static_cast<uint8_t *>(kept.bytes[0]), static_cast<uint8_t *>(kept.bytes[1])}, .stride = 0, .kind = owned ? argument_kind_t::owned : argument_kind_t::value, .size = place.layout.size};
                        walk->report->given_again++;
                        return true;
                    }
                }
                return false;
            }

            argument_t _argument(const lent_t &lent, uint32_t side, uint32_t element)
            {
                return {.address = lent.bytes[side] + static_cast<uint64_t>(element) * lent.stride, .size = lent.size, .kind = lent.kind};
            }

            // Whether the elements of two spans, or two values, are the same after an entry wrote them.
            bool _same_lent(const walk_t *walk, const place_t &place, const lent_t &lent, uint32_t element)
            {
                const program_t *programs[2] = {walk->sides[0].program, walk->sides[1].program};
                const uint64_t at = static_cast<uint64_t>(element) * lent.stride;
                if (!place.span)
                {
                    return _same(programs, place.types, lent.bytes[0] + at, lent.bytes[1] + at);
                }
                span_t<uint8_t> spans[2];
                memcpy(&spans[0], lent.bytes[0], sizeof(spans[0]));
                memcpy(&spans[1], lent.bytes[1], sizeof(spans[1]));
                bool same = true;
                for (uint32_t index = 0; index < spans[0].count && same; index++)
                {
                    same = _same(programs, place.elements, spans[0].first + static_cast<uint64_t>(index) * spans[0].stride, spans[1].first + static_cast<uint64_t>(index) * spans[1].stride);
                }
                return same;
            }

            // Whether an echo gave back what it was given, part by part, on each side by itself: two levels that agree
            // may both be wrong.
            bool _echoes(walk_t *walk, const entry_shape_t &shape, const lent_t *lents, uint32_t element, bool batched)
            {
                const uint32_t came = shape.echo == echo_t::given ? shape.parameter_count : 0;
                const uint32_t gave = shape.echo == echo_t::given ? 0 : 1;
                bool same = true;
                for (uint32_t side = 0; side < 2 && same; side++)
                {
                    const program_t *programs[2] = {walk->sides[side].program, walk->sides[side].program};
                    const host_type_t types[2] = {shape.places[came].types[side], shape.places[gave].types[side]};
                    const uint8_t *back = lents[came].bytes[side] + static_cast<uint64_t>(element) * lents[came].stride;
                    const uint8_t *given = lents[gave].bytes[side] + static_cast<uint64_t>(element) * lents[gave].stride;
                    if (lents[gave].kind == argument_kind_t::text)
                    {
                        string_t string;
                        text_t text;
                        memcpy(&string, back, sizeof(string));
                        memcpy(&text, given, sizeof(text));
                        const text_t held = text_of(string);
                        same = held.length == text.length && (text.length == 0 || memcmp(held.data, text.data, text.length) == 0);
                    }
                    else
                    {
                        same = _same(programs, types, back, given);
                    }
                }
                walk->report->echoed += same ? 1 : 0;
                return same || _differs(walk, batched ? "what a batch was given isn't what came back" : "what it was given isn't what came back");
            }

            // Whether both sides ended alike: by one status, one trap, and what the test host was told.
            bool _ended_alike(walk_t *walk, call_status_t one, call_status_t other)
            {
                if (one != other)
                {
                    char said[192];
                    context_t *contexts[2] = {walk->sides[0].context, walk->sides[1].context};
                    const text_t messages[2] = {one == call_status_t::trapped ? trap(contexts[0]).name : trap_message(contexts[0]), other == call_status_t::trapped ? trap(contexts[1]).name : trap_message(contexts[1])};
                    snprintf(said, sizeof(said), "%u (%.*s) and %u (%.*s)", static_cast<uint32_t>(one), static_cast<int>(messages[0].length < 60 ? messages[0].length : 60), messages[0].data, static_cast<uint32_t>(other),
                             static_cast<int>(messages[1].length < 60 ? messages[1].length : 60), messages[1].data);
                    return _differs(walk, "it ends unlike: ", said);
                }
                if (one == call_status_t::trapped)
                {
                    const text_t traps[2] = {trap(walk->sides[0].context).name, trap(walk->sides[1].context).name};
                    if (traps[0].length != traps[1].length || memcmp(traps[0].data, traps[1].data, traps[0].length) != 0)
                    {
                        return _differs(walk, "it traps unlike");
                    }
                }
                return test_host::same(&walk->sides[0].told, &walk->sides[1].told) || _differs(walk, "the test host was told otherwise");
            }

            // A result of the entry that has just run, kept past it, for some of them.
            bool _keep(walk_t *walk, const place_t &place, uint8_t *const bytes[2])
            {
                if (walk->kept_count == _KEPT_MOST || place.span || place.layout.size == 0 || test::below(&walk->random, 3) != 0)
                {
                    return true;
                }
                kept_t kept = {.bytes = {}, .types = {place.types[0], place.types[1]}, .layout = place.layout};
                bool copied = true;
                for (uint32_t side = 0; side < 2 && copied; side++)
                {
                    reason_t why = {};
                    kept.bytes[side] = core::allocate(walk->allocator, place.layout.size, place.layout.alignment);
                    if (kept.bytes[side] == nullptr)
                    {
                        copied = _differs(walk, "the walk's own allocator refused");
                        break;
                    }
                    memset(kept.bytes[side], 0, place.layout.size);
                    copied = copy(walk->sides[side].context, walk->sides[side].program, place.types[side], kept.bytes[side], bytes[side], place.layout.size, &why) || _differs(walk, "a result was not kept: ", why.text);
                }
                walk->kept[walk->kept_count++] = kept;
                walk->report->kept += copied ? 1 : 0;
                return copied;
            }

            // ---- a value spoiled ------------------------------------------------------------------------------------

            // One byte of the value put where its type has none: a `bool` of 2, an enum's value or a tag of no case, an
            // optional that is neither there nor not. False where the value has no such byte.
            bool _spoil_byte(const program_t *program, host_type_t type, uint8_t *at)
            {
                const type_info_t info = type_info(program, type);
                switch (info.kind)
                {
                case type_kind_t::scalar:
                    *at = info.scalar == value_type_t::boolean ? 2 : *at;
                    return info.scalar == value_type_t::boolean;
                case type_kind_t::enumeration:
                {
                    const declaration_t declared = declaration_of(program, type);
                    const uint32_t size = info.scalar == value_type_t::none ? static_cast<uint32_t>(sizeof(uint32_t)) : info.size;
                    // The least number from 100 on that no case has.
                    uint64_t value = 100;
                    while (declared.member_count > 0 && _case_of(program, declared, value).kind != member_kind_t::none)
                    {
                        value++;
                    }
                    if (declared.member_count == 0 || (size == 1 && value > 127))
                    {
                        return false;
                    }
                    _put_integer(at, value, size);
                    return true;
                }
                case type_kind_t::optional:
                    at[type_info(program, info.parts[0]).size] = 2;
                    return true;
                case type_kind_t::distinct:
                    return _spoil_byte(program, info.parts[0], at);
                case type_kind_t::fixed_array:
                    return info.length > 0 && _spoil_byte(program, info.parts[0], at + (info.length - 1) * static_cast<uint64_t>(info.size / info.length));
                case type_kind_t::structure:
                {
                    const declaration_t declared = declaration_of(program, type);
                    for (uint32_t index = declared.member_count; index > 0; index--)
                    {
                        const member_t field = member_at(program, declared, index - 1);
                        if (_spoil_byte(program, field.type, at + field.offset))
                        {
                            return true;
                        }
                    }
                    return false;
                }
                case type_kind_t::none:
                case type_kind_t::string:
                case type_kind_t::array:
                case type_kind_t::map:
                case type_kind_t::result:
                case type_kind_t::vector:
                case type_kind_t::handle:
                case type_kind_t::interface:
                case type_kind_t::function:
                case type_kind_t::span:
                    return false;
                }
                return false;
            }

            // A text of another program's put over the first string that stands in the value itself, in no block of the
            // script's, whose count it would take. False where none does.
            bool _spoil_text(const program_t *program, host_type_t type, uint8_t *at, const string_t &text)
            {
                const type_info_t info = type_info(program, type);
                switch (info.kind)
                {
                case type_kind_t::string:
                    memcpy(at, &text, sizeof(text));
                    return true;
                case type_kind_t::distinct:
                    return _spoil_text(program, info.parts[0], at, text);
                case type_kind_t::optional:
                    return at[type_info(program, info.parts[0]).size] == 1 && _spoil_text(program, info.parts[0], at, text);
                case type_kind_t::fixed_array:
                    return info.length > 0 && _spoil_text(program, info.parts[0], at, text);
                case type_kind_t::structure:
                {
                    const declaration_t declared = declaration_of(program, type);
                    for (uint32_t index = 0; index < declared.member_count; index++)
                    {
                        const member_t field = member_at(program, declared, index);
                        if (_spoil_text(program, field.type, at + field.offset, text))
                        {
                            return true;
                        }
                    }
                    return false;
                }
                case type_kind_t::none:
                case type_kind_t::scalar:
                case type_kind_t::enumeration:
                case type_kind_t::array:
                case type_kind_t::map:
                case type_kind_t::result:
                case type_kind_t::vector:
                case type_kind_t::handle:
                case type_kind_t::interface:
                case type_kind_t::function:
                case type_kind_t::span:
                    return false;
                }
                return false;
            }

            // Whether what a parameter is lent has a place for such a text, which its call then refuses: a string
            // itself in every build, and one in a struct or an optional where the library asserts.
            bool _takes_text(walk_t *walk, const place_t &place, const lent_t &lent)
            {
                const string_t &text = walk->sides[1].text;
                uint8_t *copied = lent.kind == argument_kind_t::value && !place.span && place.counted && (place.string || PYCO_SCRIPT_ASSERTS != 0) && text_of(text).length > 0 ? _take(walk, &walk->sides[0], lent.size, 16) : nullptr;
                if (copied == nullptr)
                {
                    return false;
                }
                memcpy(copied, lent.bytes[0], lent.size);
                return _spoil_text(walk->sides[0].program, place.types[0], copied, text);
            }

            // The call in hand made with one argument wrong, on both sides alike: refused in the same words, with
            // nothing it was to write written, and nothing the test host is told. The arguments are left as they were.
            bool _refuses(walk_t *walk, const entry_shape_t &shape, const lent_t *lents, const argument_t rows[2][_PARAMETERS_MOST + _RESULTS_MOST], const call_options_t &options)
            {
                const uint32_t place_count = shape.parameter_count + shape.result_count;
                if (place_count == 0)
                {
                    return true;
                }
                uint32_t index = test::below(&walk->random, place_count);
                const uint32_t way = test::below(&walk->random, 4);
                // Another program's text where a string stands, every other time that one does: few places have one.
                bool anothers = false;
                for (uint32_t at = 0, asks = test::below(&walk->random, 2); at < shape.parameter_count && asks == 0 && !anothers; at++)
                {
                    anothers = _takes_text(walk, shape.places[at], lents[at]);
                    index = anothers ? at : index;
                }
                const place_t &place = shape.places[index];
                call_status_t statuses[2] = {};
                char messages[2][160] = {};
                bool whole = true;
                for (uint32_t side = 0; side < 2 && whole; side++)
                {
                    argument_t given[_PARAMETERS_MOST + _RESULTS_MOST];
                    memcpy(given, rows[side], sizeof(argument_t) * place_count);
                    // What stands there before, of every place the entry would write.
                    uint8_t *before[_PARAMETERS_MOST + _RESULTS_MOST] = {};
                    for (uint32_t at = 0; at < place_count; at++)
                    {
                        before[at] = _take(walk, &walk->sides[side], lents[at].size, 16);
                        if (before[at] == nullptr)
                        {
                            return true;
                        }
                        memcpy(before[at], given[at].address, lents[at].size);
                    }
                    static const text_t NO_TEXT = {.data = "\xC3(", .length = 2};
                    uint8_t *spoiled = _take(walk, &walk->sides[side], lents[index].size + 16u, 16);
                    if (spoiled == nullptr)
                    {
                        return true;
                    }
                    memcpy(spoiled, given[index].address, lents[index].size);
                    if (anothers)
                    {
                        PYCO_SCRIPT_UNUSED(_spoil_text(walk->sides[side].program, place.types[side], spoiled, walk->sides[1 - side].text));
                        given[index].address = spoiled;
                    }
                    else if (way == 0 && index < shape.parameter_count && lents[index].kind == argument_kind_t::text)
                    {
                        given[index].address = &NO_TEXT;
                    }
                    else if (way == 0 && index < shape.parameter_count && lents[index].kind == argument_kind_t::value && !place.span && !place.counted && _spoil_byte(walk->sides[side].program, place.types[side], spoiled))
                    {
                        given[index].address = spoiled;
                    }
                    else if (way == 1 && place.layout.alignment > 1 && !place.span && !place.counted)
                    {
                        given[index].address = spoiled + 1;
                    }
                    else if (way == 2)
                    {
                        given[index].address = nullptr;
                    }
                    else
                    {
                        given[index].size++;
                    }
                    statuses[side] = call(walk->sides[side].context, shape.functions[side], given, place_count, options);
                    const text_t message = trap_message(walk->sides[side].context);
                    snprintf(messages[side], sizeof(messages[side]), "%.*s", static_cast<int>(message.length < 150 ? message.length : 150), message.data);
                    for (uint32_t at = 0; at < place_count && whole; at++)
                    {
                        whole = memcmp(before[at], rows[side][at].address, lents[at].size) == 0;
                    }
                }
                if (!whole)
                {
                    return _differs(walk, "a call that was refused wrote something: ", messages[0]);
                }
                if (statuses[0] != call_status_t::mismatched || statuses[1] != call_status_t::mismatched || strcmp(messages[0], messages[1]) != 0 || messages[0][0] == 0)
                {
                    char said[420];
                    snprintf(said, sizeof(said), "way %u at place %u: %u `%s` and %u `%s`", way, index, static_cast<uint32_t>(statuses[0]), messages[0], static_cast<uint32_t>(statuses[1]), messages[1]);
                    return _differs(walk, "a wrong value isn't refused alike: ", said);
                }
                walk->report->spoiled++;
                walk->report->anothers += anothers ? 1 : 0;
                return test_host::same(&walk->sides[0].told, &walk->sides[1].told) || _differs(walk, "the test host was told of a refused call");
            }

            // ---- a call, and a batch --------------------------------------------------------------------------------

            bool _call(walk_t *walk, const entry_shape_t &shape)
            {
                const uint32_t place_count = shape.parameter_count + shape.result_count;
                lent_t lents[_PARAMETERS_MOST + _RESULTS_MOST] = {};
                argument_t rows[2][_PARAMETERS_MOST + _RESULTS_MOST] = {};
                const bool spoils = test::below(&walk->random, 8) == 0;
                const bool owned = spoils || test::below(&walk->random, 2) == 0; // a refused call may end what was made for it
                // A budget of a few steps for some, so a trap at a limit is met at the same place.
                const call_options_t options = {.run_allocator = nullptr, .step_budget = test::below(&walk->random, 8) == 0 ? 1 + test::below(&walk->random, 60) : 0};
                bool kept_lent = false;
                // What an echo is judged by past the call: what was made for the call alone is gone by then, so a value
                // of the host's own, drawn as that one was, stands for it (AQ829).
                const uint32_t gave = shape.echo == echo_t::put ? 1 : 0;
                lent_t given = {};
                for (uint32_t index = 0; index < shape.parameter_count; index++)
                {
                    const place_t &place = shape.places[index];
                    // One kept value at most, since two parameters lent the same one would lie over each other.
                    kept_lent = kept_lent || (test::below(&walk->random, 3) == 0 && _lend_kept(walk, place, &lents[index]));
                    const bool drawn = lents[index].bytes[0] == nullptr;
                    const test::random_t before = walk->random;
                    if (drawn && !_lend(walk, place, 1, true, owned, &lents[index]))
                    {
                        return false;
                    }
                    if (shape.echo != echo_t::none && index == gave)
                    {
                        walk->random = drawn && !owned ? before : walk->random;
                        given = lents[index];
                        if (drawn && !owned && !_lend(walk, place, 1, true, true, &given))
                        {
                            return false;
                        }
                    }
                }
                for (uint32_t index = shape.parameter_count; index < place_count; index++)
                {
                    const place_t &place = shape.places[index];
                    lents[index] = {.bytes = {_take(walk, &walk->sides[0], place.layout.size, place.layout.alignment), _take(walk, &walk->sides[1], place.layout.size, place.layout.alignment)}, .stride = 0, .kind = argument_kind_t::value, .size = place.layout.size};
                }
                if (walk->past_room)
                {
                    return false;
                }
                for (uint32_t side = 0; side < 2; side++)
                {
                    for (uint32_t index = 0; index < place_count; index++)
                    {
                        rows[side][index] = _argument(lents[index], side, 0);
                    }
                }
                if (spoils && !_refuses(walk, shape, lents, rows, options))
                {
                    return false;
                }
                call_status_t statuses[2] = {};
                for (uint32_t side = 0; side < 2; side++)
                {
                    statuses[side] = call(walk->sides[side].context, shape.functions[side], rows[side], place_count, options);
                }
                walk->report->calls++;
                walk->report->trapped += statuses[0] == call_status_t::trapped ? 1 : 0;
                if (!_ended_alike(walk, statuses[0], statuses[1]))
                {
                    return false;
                }
                if (statuses[0] == call_status_t::mismatched)
                {
                    const text_t message = trap_message(walk->sides[0].context);
                    return _differs(walk, "a right call was refused: ", message.data, message.length);
                }
                const spent_t costs[2] = {spent(walk->sides[0].context), spent(walk->sides[1].context)};
                if (costs[0].steps != costs[1].steps)
                {
                    char said[64];
                    snprintf(said, sizeof(said), "%llu and %llu", static_cast<unsigned long long>(costs[0].steps), static_cast<unsigned long long>(costs[1].steps));
                    return _differs(walk, "the two levels count other steps: ", said);
                }
                for (const spent_t &cost : costs)
                {
                    if (cost.work_counted ? cost.work <= cost.steps : cost.work != 0)
                    {
                        return _differs(walk, "an entry's work is counted as less than its steps, or not counted and given");
                    }
                    walk->report->charged += cost.work_counted ? 1 : 0;
                }
                // After a trap what was lent for writing holds a value of its type and nothing more is promised of it.
                for (uint32_t index = 0; index < place_count && statuses[0] == call_status_t::returned; index++)
                {
                    const place_t &place = shape.places[index];
                    const bool result = index >= shape.parameter_count;
                    if (!result && place.mode != parameter_mode_t::mutable_reference)
                    {
                        continue;
                    }
                    if (!_same_lent(walk, place, lents[index], 0))
                    {
                        char said[48];
                        snprintf(said, sizeof(said), "%s %u", result ? "result" : "parameter", result ? index - shape.parameter_count : index);
                        return _differs(walk, "the two levels give or write another value: ", said);
                    }
                    if (result && !_keep(walk, place, lents[index].bytes))
                    {
                        return false;
                    }
                }
                lents[gave] = shape.echo == echo_t::none ? lents[gave] : given;
                return shape.echo == echo_t::none || statuses[0] != call_status_t::returned || _echoes(walk, shape, lents, 0, false);
            }

            // `count` elements by `run_batch` on one side, and by as many calls on the other, one after another.
            bool _batch(walk_t *walk, const entry_shape_t &shape)
            {
                const uint32_t place_count = shape.parameter_count + shape.result_count;
                const uint32_t count = test::below(&walk->random, _ELEMENTS_MOST + 1);
                const uint32_t looped = test::below(&walk->random, 2);
                const uint32_t batched = 1 - looped;
                lent_t lents[_PARAMETERS_MOST + _RESULTS_MOST] = {};
                bool elements = shape.result_count > 0;
                for (uint32_t index = 0; index < shape.parameter_count; index++)
                {
                    const bool same_for_all = shape.places[index].span || test::below(&walk->random, 3) == 0;
                    elements = elements || !same_for_all;
                    if (!_lend(walk, shape.places[index], count, same_for_all, true, &lents[index]))
                    {
                        return false;
                    }
                }
                for (uint32_t index = shape.parameter_count; index < place_count; index++)
                {
                    const place_t &place = shape.places[index];
                    const uint64_t size = static_cast<uint64_t>(count) * place.layout.size;
                    lents[index] = {.bytes = {_take(walk, &walk->sides[0], size, place.layout.alignment), _take(walk, &walk->sides[1], size, place.layout.alignment)}, .stride = place.layout.size, .kind = argument_kind_t::value, .size = place.layout.size};
                }
                if (walk->past_room)
                {
                    return false;
                }
                call_status_t statuses[2] = {call_status_t::returned, call_status_t::returned};
                uint32_t done = 0;
                while (done < count && statuses[looped] == call_status_t::returned)
                {
                    argument_t row[_PARAMETERS_MOST + _RESULTS_MOST];
                    uint8_t *given[_RESULTS_MOST] = {};
                    for (uint32_t index = 0; index < place_count; index++)
                    {
                        row[index] = _argument(lents[index], looped, done);
                        if (index >= shape.parameter_count)
                        {
                            // A result stands until the next call alone, so each is copied from where the call gave it.
                            const layout_t layout = shape.places[index].layout;
                            given[index - shape.parameter_count] = _take(walk, &walk->sides[looped], layout.size, layout.alignment);
                            row[index].address = given[index - shape.parameter_count];
                        }
                    }
                    if (walk->past_room)
                    {
                        return false;
                    }
                    statuses[looped] = call(walk->sides[looped].context, shape.functions[looped], row, place_count);
                    for (uint32_t index = shape.parameter_count; index < place_count && statuses[looped] == call_status_t::returned; index++)
                    {
                        const place_t &place = shape.places[index];
                        if (_own(walk, looped, place.types[looped], given[index - shape.parameter_count], place.layout, lents[index].bytes[looped] + static_cast<uint64_t>(done) * place.layout.size) == nullptr)
                        {
                            return false;
                        }
                    }
                    done += statuses[looped] == call_status_t::returned ? 1 : 0;
                }
                batch_value_t values[_PARAMETERS_MOST + _RESULTS_MOST];
                for (uint32_t index = 0; index < place_count; index++)
                {
                    values[index] = {.value = _argument(lents[index], batched, 0), .stride = lents[index].stride};
                }
                // As many steps as the calls had between them.
                statuses[batched] = run_batch(walk->sides[batched].context, shape.functions[batched], count, values, place_count, {.run_allocator = nullptr, .step_budget = _STEPS_MOST * (count + 1)});
                walk->report->batches++;
                walk->report->elements += count;
                bool limited = false;
                for (uint32_t side = 0; side < 2; side++)
                {
                    limited = limited || (statuses[side] == call_status_t::trapped && trap(walk->sides[side].context).kind == trap_kind_t::budget_exhausted);
                }
                if (limited)
                {
                    // One count is the batch's and the other each call's, so what was told since is not the same.
                    walk->report->limited++;
                    test_host::begin(&walk->sides[0].told);
                    test_host::begin(&walk->sides[1].told);
                    return true;
                }
                if (!_ended_alike(walk, statuses[0], statuses[1]))
                {
                    return false;
                }
                if (statuses[0] == call_status_t::mismatched)
                {
                    const text_t message = trap_message(walk->sides[batched].context);
                    return _differs(walk, "a right batch was refused: ", message.data, message.length);
                }
                if (elements_done(walk->sides[batched].context) != done)
                {
                    char said[64];
                    snprintf(said, sizeof(said), "%u and %u", elements_done(walk->sides[batched].context), done);
                    return _differs(walk, "the batch and its calls did not do as many elements: ", said);
                }
                for (uint32_t index = 0; index < place_count; index++)
                {
                    const place_t &place = shape.places[index];
                    const bool result = index >= shape.parameter_count;
                    if (!result && place.mode != parameter_mode_t::mutable_reference)
                    {
                        continue;
                    }
                    // A sum after a trap, which the trap's own element had begun to write, is promised nothing of.
                    const uint32_t judged = lents[index].stride == 0 && !result ? (done == count && count > 0 ? 1 : 0) : done;
                    for (uint32_t element = 0; element < judged; element++)
                    {
                        if (!_same_lent(walk, place, lents[index], element))
                        {
                            char said[80];
                            snprintf(said, sizeof(said), "%s %u, element %u of %u", result ? "result" : "parameter", result ? index - shape.parameter_count : index, element, count);
                            return _differs(walk, "a batch and its calls give or write another value: ", said);
                        }
                    }
                }
                // A `&mutable` that is the same for every element holds what the last one put there.
                const bool one = shape.echo == echo_t::put && lents[0].stride == 0;
                for (uint32_t element = one && done > 0 ? done - 1 : 0; element < done && shape.echo != echo_t::none; element++)
                {
                    if (!_echoes(walk, shape, lents, element, true))
                    {
                        return false;
                    }
                }
                return true;
            }

            // ---- a value of a declared type -------------------------------------------------------------------------

            // Whether an interface's value or a function stands anywhere in what a value of the type may hold: under an
            // array, a map, an optional or a case too, where a value that has none can be made.
            bool _reaches_interface(const program_t *program, host_type_t type)
            {
                constexpr uint32_t MOST = 256;
                host_type_t seen[MOST] = {type};
                uint32_t count = 1;
                for (uint32_t at = 0; at < count; at++)
                {
                    const type_info_t info = type_info(program, seen[at]);
                    if (info.kind == type_kind_t::interface || info.kind == type_kind_t::function)
                    {
                        return true;
                    }
                    const bool declares = info.kind == type_kind_t::structure || info.kind == type_kind_t::enumeration;
                    const declaration_t declared = declares ? declaration_of(program, seen[at]) : declaration_t{};
                    for (uint32_t member = 0; member < (declares ? declared.member_count : 2u); member++)
                    {
                        const member_t of = declares ? member_at(program, declared, member) : member_t{};
                        for (uint32_t part = 0; part < (info.kind == type_kind_t::enumeration ? of.member_count : 1u); part++)
                        {
                            const host_type_t held = !declares ? info.parts[member] : info.kind == type_kind_t::structure ? of.type : member_at(program, of, part).type;
                            bool known = held._name == 0;
                            for (uint32_t before = 0; before < count && !known; before++)
                            {
                                known = seen[before]._name == held._name;
                            }
                            if (!known && count == MOST)
                            {
                                return true; // more than is looked through, so nothing is asked of it
                            }
                            if (!known)
                            {
                                seen[count++] = held;
                            }
                        }
                    }
                }
                return false;
            }

            // A value of the type drawn alike on both sides, copied and written over, and then each side's made anew as
            // the other's: two compiles of one source, so everything has its place and nothing is told. But an
            // interface's value can't be carried, and what may hold one stays as it began (20, "A state in another
            // program"): there the two sides are held to each other, their words and what each became.
            bool _carry(walk_t *walk, const host_type_t types[2])
            {
                const bool goes = !_reaches_interface(walk->sides[0].program, types[0]);
                char told[2][160] = {};
                const layout_t layout = layout_of(walk->sides[0].program, types[0]);
                const uint64_t drawn = test::next(&walk->random);
                const program_t *programs[2] = {walk->sides[0].program, walk->sides[1].program};
                uint8_t *values[2][3] = {}; // the host's own, one written over it, and what the other side's became
                for (uint32_t side = 0; side < 2; side++)
                {
                    side_t *of = &walk->sides[side];
                    of->random = {.state = drawn};
                    for (uint8_t *&value : values[side])
                    {
                        value = _take(walk, of, layout.size, layout.alignment);
                    }
                    if (walk->past_room || !_put(walk, side, types[side], layout, true, values[side][0]) || !_put(walk, side, types[side], layout, true, values[side][1]))
                    {
                        return false;
                    }
                    reason_t why = {};
                    if (!assign(of->context, of->program, types[side], values[side][1], values[side][0], layout.size, &why))
                    {
                        return _differs(walk, "a value was not written over: ", why.text);
                    }
                }
                for (uint32_t side = 0; side < 2; side++)
                {
                    reason_t why = {};
                    const uint32_t other = 1 - side;
                    if (!copy_across(walk->sides[side].context, programs[side], types[side], values[side][2], layout.size, programs[other], types[other], values[other][1], layout.size, &why))
                    {
                        return _differs(walk, "a value was not carried across: ", why.text);
                    }
                    if (walk->held_count == _HELD_MOST)
                    {
                        walk->past_room = true;
                        return false;
                    }
                    walk->held[walk->held_count++] = {.bytes = values[side][2], .type = types[side], .size = layout.size, .side = side};
                    if (goes && why.length != 0)
                    {
                        return _differs(walk, "a value of one source has a part with no place in the other level's: ", why.text);
                    }
                    snprintf(told[side], sizeof(told[side]), "%s", why.text);
                }
                if (strcmp(told[0], told[1]) != 0)
                {
                    return _differs(walk, "what has no place in the other level's isn't told alike: ", told[1]);
                }
                bool same = true;
                for (uint32_t which = 0; which < 3 && same; which++)
                {
                    const program_t *own[2] = {programs[0], programs[0]};
                    const host_type_t of[2] = {types[0], types[0]};
                    same = _same(programs, types, values[0][which], values[1][which]) && ((which == 2 && !goes) || _same(own, of, values[0][0], values[0][which]));
                }
                walk->report->carried += same ? 1 : 0;
                return same || _differs(walk, "a value copied, written over or carried across isn't the one it was");
            }
        } // namespace

        bool walk(const allocator_t *allocator, const program_t *unoptimized, const program_t *optimized, uint32_t rounds, uint64_t seed, walk_report_t *report)
        {
            *report = {.difference = {.bytes = {.allocator = allocator}}};
            walk_t *walk = static_cast<walk_t *>(core::allocate(allocator, sizeof(walk_t), alignof(walk_t)));
            if (walk == nullptr)
            {
                return false;
            }
            *walk = {.allocator = allocator, .report = report, .random = {.state = seed}};
            const program_t *programs[2] = {unoptimized, optimized};
            // Work counted on neither side, one or both, so the two VMs are held to each other too.
            const uint32_t counted = test::below(&walk->random, 4);
            bool whole = true;
            for (uint32_t side = 0; side < 2; side++)
            {
                side_t *to = &walk->sides[side];
                to->program = programs[side];
                to->room = core::allocate(allocator, _ROOM, 64);
                initialize(&to->arena, to->room, to->room != nullptr ? _ROOM : 0);
                to->context = create_context({.allocator = allocator, .recursion_limit = 64, .step_budget = _STEPS_MOST, .work_budget = (counted >> side & 1) != 0 ? UINT64_MAX : 0, .register_capacity = 0, .user_data = &to->told});
                whole = whole && to->room != nullptr && to->context != nullptr;
            }
            whole = whole || _differs(walk, "the walk's own allocator refused");
            for (uint32_t side = 0; side < 2 && whole; side++)
            {
                // Good for as long as the program, in whose own text it stands.
                const function_t gives = find(programs[side], _TEXT, "function() string");
                const argument_t row = {.address = &walk->sides[side].text, .size = sizeof(string_t), .kind = argument_kind_t::value};
                whole = gives._of == nullptr || call(walk->sides[side].context, gives, &row, 1) == call_status_t::returned || _differs(walk, "the walk's own text wasn't given");
            }
            const uint32_t count = whole ? declaration_count(unoptimized) : 0;
            for (uint32_t index = 0; index < count && whole; index++)
            {
                const declaration_t declared = declaration_at(unoptimized, index);
                walk->entry = declared.name;
                walk->round = 0;
                const bool type = declared.kind == declared_t::structure || declared.kind == declared_t::enumeration || declared.kind == declared_t::type;
                const type_info_t info = type_info(unoptimized, declared.type);
                if (type && !declared.generic && info.size > 0 && _holds(unoptimized, declared.type, 0) != holds_t::interface)
                {
                    const host_type_t types[2] = {declared.type, declaration_at(optimized, index).type};
                    walk->past_room = false;
                    whole = _carry(walk, types) || (walk->past_room && report->difference.bytes.count == 0);
                    report->past_room += walk->past_room ? 1 : 0;
                    whole = _let_go(walk) && whole;
                    for (uint32_t side = 0; side < 2; side++)
                    {
                        reset(&walk->sides[side].arena);
                    }
                }
                if (!declared.entry || !whole)
                {
                    continue;
                }
                entry_shape_t shape = {};
                bool drawn = false;
                whole = _shape(walk, index, &shape, &drawn);
                const core::string_view_t name = {.data = declared.name.data, .length = declared.name.length};
                shape.echo = core::starts_with(name, core::text(_GIVEN)) ? echo_t::given : core::starts_with(name, core::text(_PUT)) ? echo_t::put : echo_t::none;
                report->entries++;
                report->undrawn += drawn ? 0 : 1;
                for (uint32_t round = 0; round < rounds && drawn && whole; round++)
                {
                    walk->round = round;
                    walk->past_room = false;
                    const bool batch = test::below(&walk->random, 3) == 0;
                    whole = batch ? _batch(walk, shape) : _call(walk, shape);
                    if (walk->past_room)
                    {
                        report->past_room++;
                        whole = report->difference.bytes.count == 0;
                    }
                    // What this one was lent goes back, and what it gave with it.
                    whole = _let_go(walk) && whole;
                    for (uint32_t side = 0; side < 2; side++)
                    {
                        reset(&walk->sides[side].arena);
                    }
                }
            }
            for (uint32_t at = 0; at < walk->kept_count; at++)
            {
                const kept_t &kept = walk->kept[at];
                for (uint32_t side = 0; side < 2; side++)
                {
                    reason_t why = {};
                    if (kept.bytes[side] != nullptr)
                    {
                        whole = (destroy(walk->sides[side].context, walk->sides[side].program, kept.types[side], kept.bytes[side], kept.layout.size, &why) || _differs(walk, "a kept value was not given back: ", why.text)) && whole;
                        core::free(allocator, kept.bytes[side], kept.layout.size, kept.layout.alignment);
                    }
                }
            }
            for (uint32_t side = 0; side < 2; side++)
            {
                pyco_script::destroy(walk->sides[side].context);
                test_host::destroy(&walk->sides[side].told);
                core::free(allocator, walk->sides[side].room, _ROOM, 64);
            }
            core::free(allocator, walk, sizeof(walk_t), alignof(walk_t));
            return whole;
        }

        // ---- a program's files, compiled here -----------------------------------------------------------------------

        static bool _list(void *user_data, text_t directory, void *list, bool (*found)(void *list, text_t path))
        {
            const core::view_t<const hosted_file_t> *files = static_cast<const core::view_t<const hosted_file_t> *>(user_data);
            for (uint32_t index = 0; index < files->count; index++)
            {
                const core::string_view_t path = files->data[index].path;
                uint32_t folder = path.length;
                while (folder > 0 && path.data[folder - 1] != '/')
                {
                    folder--;
                }
                folder = folder > 0 ? folder - 1 : 0;
                if (folder == directory.length && (folder == 0 || memcmp(path.data, directory.data, folder) == 0) && !found(list, {.data = path.data, .length = path.length}))
                {
                    return false;
                }
            }
            return true;
        }

        static bool _read(void *user_data, text_t path, text_t *text)
        {
            const core::view_t<const hosted_file_t> *files = static_cast<const core::view_t<const hosted_file_t> *>(user_data);
            for (uint32_t index = 0; index < files->count; index++)
            {
                if (core::equal(files->data[index].path, {.data = path.data, .length = path.length}))
                {
                    *text = {.data = files->data[index].text.data, .length = files->data[index].text.length};
                    return true;
                }
            }
            return false;
        }

        // A type an entry of the program's takes or gives, once: `name` as a signature has it.
        struct _named_t
        {
            text_t name;
        };

        // Echoes for each type that the program's entries take or give, and for each its root module declares: a
        // function that gives back what it is given, and one that writes it to what it is lent. By text, so the
        // script's own declarations say what the types are; one of another module's is left out, whose name here the
        // walk can't know.
        static bool _echoes_of(const allocator_t *allocator, const program_t *program, core::string_builder_t *out)
        {
            core::array_t<_named_t> named = {.allocator = allocator};
            bool kept = true;
            for (uint32_t index = 0; index < declaration_count(program) && kept; index++)
            {
                const declaration_t declared = declaration_at(program, index);
                const bool type = declared.kind == declared_t::structure || declared.kind == declared_t::enumeration || declared.kind == declared_t::type;
                const uint32_t count = declared.entry ? declared.member_count : type && !declared.generic && !declared.instance ? 1 : 0;
                for (uint32_t part = 0; part < count && kept; part++)
                {
                    const type_info_t info = type_info(program, declared.entry ? member_at(program, declared, part).type : declared.type);
                    core::string_view_t name = {.data = info.name.data, .length = info.name.length};
                    bool known = name.length == 0 || info.kind == type_kind_t::span || info.kind == type_kind_t::result || info.kind == type_kind_t::function || info.kind == type_kind_t::none;
                    for (uint32_t at = 0; at < name.length && !known; at++)
                    {
                        known = name.data[at] == '.';
                    }
                    for (uint32_t at = 0; at < named.count && !known; at++)
                    {
                        known = core::equal(name, {.data = named.data[at].name.data, .length = named.data[at].name.length});
                    }
                    kept = known || core::push(&named, {.name = info.name});
                }
            }
            for (uint32_t at = 0; at < named.count && kept; at++)
            {
                char text[1024];
                const text_t name = named.data[at].name;
                const int32_t length = snprintf(text, sizeof(text), "\n%s%u :: function(value %.*s) %.*s {\n    return value\n}\n\n%s%u :: function(&mutable to %.*s, value %.*s) {\n    to = value\n}\n", _GIVEN, at, static_cast<int>(name.length), name.data,
                                                static_cast<int>(name.length), name.data, _PUT, at, static_cast<int>(name.length), name.data, static_cast<int>(name.length), name.data);
                kept = length >= static_cast<int32_t>(sizeof(text)) || core::append(out, core::text(text));
            }
            core::destroy(&named);
            char text[128];
            snprintf(text, sizeof(text), "\n%s :: function() string {\n    return \"a text of the program's own\"\n}\n", _TEXT);
            return kept && core::append(out, core::text(text));
        }

        // The test host's module, for programs that need no `main`, a root of types alone among them: made once, as
        // test_host::shared is.
        static host_t *_open_host()
        {
            static host_trap_t refused = {};
            host_t *host = create_host(heap_allocator());
            const bool kept = test_host::offer(host, &refused);
            PYCO_SCRIPT_ASSERT(kept, "the test host's declarations taken");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
            return host;
        }

        static compiled_t _compiled(const allocator_t *allocator, const core::view_t<const hosted_file_t> *files, bool unoptimized, program_t **program)
        {
            *program = nullptr;
            compiler_t *compiler = create_compiler({.allocator = allocator});
            compile_options_t options = {};
            options.root = {.data = files->data[0].path.data, .length = files->data[0].path.length};
            options.files = {.user_data = const_cast<core::view_t<const hosted_file_t> *>(files), .list = _list, .read = _read};
            options.unoptimized = unoptimized;
            options.work_budgets = true;
            options.compile_time_steps = compile_time::TEST_STEPS;
            static host_t *const HOST = _open_host();
            options.host = HOST;
            const compiled_t status = compiler != nullptr ? compile(compiler, options, program) : compiled_t::refused;
            destroy(compiler);
            return status;
        }

        bool walk_files(const allocator_t *allocator, core::view_t<const hosted_file_t> files, uint32_t rounds, uint64_t seed, walk_report_t *report)
        {
            *report = {.difference = {.bytes = {.allocator = allocator}}};
            program_t *plain = nullptr;
            if (_compiled(allocator, &files, true, &plain) != compiled_t::compiled)
            {
                return true;
            }
            // As it is, where it has nothing to call: with the echoes below it no longer would.
            bool calls = false;
            for (uint32_t index = 0; index < declaration_count(plain) && !calls; index++)
            {
                calls = declaration_at(plain, index).entry;
            }
            if (!calls)
            {
                core::destroy(&report->difference.bytes);
                walk_report_t bare = {};
                const bool held = walk(allocator, plain, plain, rounds, seed, &bare);
                *report = bare;
                if (!held)
                {
                    pyco_script::destroy(plain);
                    return false;
                }
            }
            const uint32_t bare_carried = report->carried;
            // The program again, with an echo of each of its types under its root's own text.
            core::string_builder_t root = {.bytes = {.allocator = allocator}};
            core::array_t<hosted_file_t> with = {.allocator = allocator};
            bool whole = core::append(&root, files.data[0].text) && _echoes_of(allocator, plain, &root) && core::push(&with, {.path = files.data[0].path, .text = core::view(&root)});
            for (uint32_t index = 1; index < files.count; index++)
            {
                whole = whole && core::push(&with, files.data[index]);
            }
            const core::view_t<const hosted_file_t> added = {.data = with.data, .count = with.count};
            program_t *programs[2] = {};
            for (uint32_t level = 0; level < 2 && whole; level++)
            {
                const compiled_t status = _compiled(allocator, &added, level == 0, &programs[level]);
                if (status != compiled_t::compiled && status != compiled_t::refused)
                {
                    PYCO_SCRIPT_UNUSED(core::append(&report->difference, core::text(level == 0 ? "it doesn't compile with an echo of each of its types" : "it doesn't compile optimized")));
                    whole = false;
                }
            }
            if (whole && programs[0] != nullptr && programs[1] != nullptr)
            {
                core::destroy(&report->difference.bytes);
                whole = walk(allocator, programs[0], programs[1], rounds, seed, report);
                report->carried += bare_carried;
            }
            pyco_script::destroy(plain);
            pyco_script::destroy(programs[0]);
            pyco_script::destroy(programs[1]);
            core::destroy(&with);
            core::destroy(&root.bytes);
            return whole;
        }

        void destroy(walk_report_t *report)
        {
            core::destroy(&report->difference.bytes);
        }

        void add(walk_report_t *all, const walk_report_t &report)
        {
            all->entries += report.entries;
            all->undrawn += report.undrawn;
            all->calls += report.calls;
            all->trapped += report.trapped;
            all->charged += report.charged;
            all->batches += report.batches;
            all->elements += report.elements;
            all->limited += report.limited;
            all->kept += report.kept;
            all->given_again += report.given_again;
            all->spoiled += report.spoiled;
            all->anothers += report.anothers;
            all->past_room += report.past_room;
            all->echoed += report.echoed;
            all->carried += report.carried;
        }

        void print(const char *who, uint32_t walked, const walk_report_t &all)
        {
            printf("%s: %u programs, %u entries, %u that take an interface's value; %u calls, %u of them trapped, the work of %u runs of them counted, and %u batches of %u elements, %u ended by a budget; %u values kept and %u given again, %u spoiled and refused, %u of them by another program's text, %u given back "
                   "as they were given, %u of a declared type carried across; %u calls past its room\n",
                   who, walked, all.entries, all.undrawn, all.calls, all.trapped, all.charged, all.batches, all.elements, all.limited, all.kept, all.given_again, all.spoiled, all.anothers, all.echoed, all.carried, all.past_room);
        }
    } // namespace differential
} // namespace pyco_script
