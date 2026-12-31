// tests/bytecode/whole_tests.cpp - the rows over a whole array, fixed array or span below the checker (09's `sum`,
// `min`, `max` and `fill`, plans/008-speed 06 V7): hand-built programs on one set of records, each row accepted over
// every collection and element it takes, and refused by its rule at its place: a record that is no collection, elements
// it doesn't take, a type byte that isn't theirs, a slot or a value of another type, a collection that can't be
// written, a record filled with that lies in what is filled, and a fill of an array whose element is still read.

#include "cases.h"

#include <stdio.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::record_kind_t;
using bytecode::rule_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    constexpr uint32_t INTS = 0;           // []int32
    constexpr uint32_t PLACE = 1;          // vec3
    constexpr uint32_t PLACES = 2;         // []vec3
    constexpr uint32_t FOUR_INTS = 3;      // [4]int32
    constexpr uint32_t FLAGS = 4;          // []bool
    constexpr uint32_t POINT = 5;          // point { int32, int32 }
    constexpr uint32_t POINTS = 6;         // []point
    constexpr uint32_t THREE_POINTS = 7;   // [3]point
    constexpr uint32_t TURN = 8;           // quat
    constexpr uint32_t THREE_TURNS = 9;    // [3]quat
    constexpr uint32_t INT_SPAN = 10;      // span[int32]
    constexpr uint32_t PLACE_SPAN = 11;    // span[vec3]
    constexpr uint32_t MAYBE_INT = 13;     // ?int32, after its payload's record
    constexpr uint32_t MAYBE_PLACE = 15;   // ?vec3
    constexpr uint32_t MAYBE_TURN = 17;    // ?quat
    constexpr uint32_t RECORD_COUNT = 18;
    constexpr uint32_t INT32 = static_cast<uint32_t>(type_t::int32);
    constexpr uint32_t INT64 = static_cast<uint32_t>(type_t::int64);
    constexpr uint32_t FLOAT32 = static_cast<uint32_t>(type_t::float32);
    constexpr uint32_t BOOLEAN = static_cast<uint32_t>(type_t::boolean);

    const uint32_t INT_ELEMENT[] = {INT32};
    const uint32_t FLAG_ELEMENT[] = {BOOLEAN};
    const uint32_t LANES[] = {FLOAT32, FLOAT32, FLOAT32, FLOAT32};
    const uint32_t PAIR[] = {INT32, INT32};
    const uint32_t PLACE_ELEMENT[] = {bytecode::RECORD_BASE + PLACE};
    const uint32_t POINT_ELEMENT[] = {bytecode::RECORD_BASE + POINT};
    const uint32_t TURN_ELEMENT[] = {bytecode::RECORD_BASE + TURN};
    const uint32_t INT_PAYLOAD[] = {bytecode::RECORD_BASE + MAYBE_INT - 1};
    const uint32_t PLACE_PAYLOAD[] = {bytecode::RECORD_BASE + MAYBE_PLACE - 1};
    const uint32_t TURN_PAYLOAD[] = {bytecode::RECORD_BASE + MAYBE_TURN - 1};
    const hand_record_t RECORDS[] = {
        {{INT_ELEMENT, 1}, record_kind_t::array},      {{LANES, 3}, record_kind_t::vector},       {{PLACE_ELEMENT, 1}, record_kind_t::array},   {{INT_ELEMENT, 1}, record_kind_t::fixed, 4},
        {{FLAG_ELEMENT, 1}, record_kind_t::array},     {{PAIR, 2}},                               {{POINT_ELEMENT, 1}, record_kind_t::array},   {{POINT_ELEMENT, 1}, record_kind_t::fixed, 3},
        {{LANES, 4}, record_kind_t::quaternion},       {{TURN_ELEMENT, 1}, record_kind_t::fixed, 3}, {{INT_ELEMENT, 1}, record_kind_t::span},   {{PLACE_ELEMENT, 1}, record_kind_t::span},
        {{INT_ELEMENT, 1}},                            {{INT_PAYLOAD, 1}, record_kind_t::optional}, {{PLACE_ELEMENT, 1}},                       {{PLACE_PAYLOAD, 1}, record_kind_t::optional},
        {{TURN_ELEMENT, 1}},                           {{TURN_PAYLOAD, 1}, record_kind_t::optional},
    };
    const hand_memory_t MEMORY = {{RECORDS, RECORD_COUNT}, {}, {}, {}, {}, {}};

    // `main`'s slots, each held by the register of its place here, its arrays first, and zeroed; then the scalars.
    const bytecode::slot_t SLOTS[] = {
        {slot_kind_t::memory, INTS, 0},       {slot_kind_t::memory, PLACES, 8},       {slot_kind_t::memory, FLAGS, 16},        {slot_kind_t::memory, POINTS, 24},      {slot_kind_t::memory, FOUR_INTS, 32},
        {slot_kind_t::memory, MAYBE_INT, 48}, {slot_kind_t::memory, MAYBE_PLACE, 56}, {slot_kind_t::memory, PLACE, 72},        {slot_kind_t::memory, POINT, 84},       {slot_kind_t::memory, THREE_POINTS, 92},
        {slot_kind_t::memory, TURN, 116},     {slot_kind_t::memory, THREE_TURNS, 132}, {slot_kind_t::memory, MAYBE_TURN, 180}, {slot_kind_t::memory, INT_SPAN, 200},
    };
    constexpr uint32_t SLOT_COUNT = PYCO_SCRIPT_COUNT_OF(SLOTS);
    constexpr uint32_t MEMORY_SIZE = 216;
    constexpr uint32_t COUNTED = 4; // the slots that hold an array
    constexpr uint8_t AN_INT = 14;
    constexpr uint8_t A_LONG = 15;
    constexpr uint8_t A_FLAG = 16;
    constexpr uint8_t AN_INDEX = 17;
    constexpr uint8_t FREE = 18;
    constexpr uint8_t PROLOGUE = 2 * SLOT_COUNT - 1 + 4; // the span's slot is made, not zeroed

    const type_t ONE_ADDRESS[] = {type_t::address};
    const instruction_t RETURN = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};

    instruction_t _row(opcode_t opcode, uint32_t a, uint32_t b, uint32_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = static_cast<uint8_t>(a), .b = static_cast<uint8_t>(b), .c = static_cast<uint8_t>(c), .d = 0, .word = word};
    }

    uint32_t _frame_of(const instruction_t *code, uint32_t count, uint32_t parameters)
    {
        uint32_t frame = parameters;
        for (uint32_t at = 0; at < count; at++)
        {
            bytecode::registers_t registers = {};
            bytecode::registers_of(code[at], &registers);
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                frame = registers.reads[read] + 1u > frame ? registers.reads[read] + 1u : frame;
            }
            for (uint32_t write = 0; write < registers.write_count; write++)
            {
                frame = registers.writes[write] + 1u > frame ? registers.writes[write] + 1u : frame;
            }
        }
        return frame;
    }

    // One function verified with the pins' audit on: accepted, or refused by `rule` at the row `row` of its code.
    bool _held(test::context_t *context, const char *name, const hand_function_t &function, bool accepted, rule_t rule, uint32_t row)
    {
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, &function, 1, false, &program, &MEMORY))
        {
            printf("%s: not built\n", name);
            return false;
        }
        uint32_t offset = 0;
        for (uint32_t at = 0; at < row; at++)
        {
            uint32_t encoded[2] = {};
            offset += bytecode::encode(function.code.data[at], encoded);
        }
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, {.audit_pins = true});
        const bool held = accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == rule && rejection.offset == offset;
        if (!held)
        {
            const core::string_view_t refused = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at offset %u (the row's %u)\n", name, static_cast<uint32_t>(verified), static_cast<int>(refused.length), refused.data, rejection.offset, offset);
        }
        bytecode::destroy(&program);
        return held;
    }

    struct whole_row_t
    {
        const char *name;
        instruction_t row;
        bool accepted;
        rule_t rule;
    };
} // namespace

void a_row_over_a_whole_collection_names_its_elements(test::context_t *context)
{
    const whole_row_t ROWS[] = {
        {"an array's sum", _row(opcode_t::whole_sum, FREE, 0, 0, INT32 | INTS << 8), true, {}},
        {"a fixed array's sum", _row(opcode_t::whole_sum, FREE, 4, 0, INT32 | FOUR_INTS << 8), true, {}},
        {"a sum of vectors", _row(opcode_t::whole_sum_record, 7, 1, 0, PLACES << 8), true, {}},
        {"a sum of quaternions", _row(opcode_t::whole_sum_record, 10, 11, 0, THREE_TURNS << 8), true, {}},
        {"an array's least", _row(opcode_t::whole_least, 5, 0, 0, INTS << 8), true, {}},
        {"a fixed array's greatest", _row(opcode_t::whole_greatest, 5, 4, 0, FOUR_INTS << 8), true, {}},
        {"a greatest of vectors", _row(opcode_t::whole_greatest, 6, 1, 0, PLACES << 8), true, {}},
        {"an array filled", _row(opcode_t::whole_fill, 0, AN_INT, 0, INT32 | INTS << 8), true, {}},
        {"a fixed array filled", _row(opcode_t::whole_fill, 4, AN_INT, 0, INT32 | FOUR_INTS << 8), true, {}},
        {"bools filled", _row(opcode_t::whole_fill, 2, A_FLAG, 0, BOOLEAN | FLAGS << 8), true, {}},
        {"vectors filled", _row(opcode_t::whole_fill_record, 1, 7, 0, PLACES << 8), true, {}},
        {"structs filled", _row(opcode_t::whole_fill_record, 3, 8, 0, POINTS << 8), true, {}},
        {"a fixed array of structs filled", _row(opcode_t::whole_fill_record, 9, 8, 0, THREE_POINTS << 8), true, {}},

        {"a record past the last", _row(opcode_t::whole_sum, FREE, 0, 0, INT32 | RECORD_COUNT << 8), false, rule_t::record_index},
        {"a vector's record", _row(opcode_t::whole_sum, FREE, 7, 0, FLOAT32 | PLACE << 8), false, rule_t::record_index},
        {"a struct's record filled", _row(opcode_t::whole_fill, 8, AN_INT, 0, INT32 | POINT << 8), false, rule_t::record_index},
        {"a sum by another type", _row(opcode_t::whole_sum, FREE, 0, 0, INT64 | INTS << 8), false, rule_t::record_index},
        {"a sum of bools", _row(opcode_t::whole_sum, FREE, 2, 0, BOOLEAN | FLAGS << 8), false, rule_t::record_index},
        {"a sum of vectors as numbers", _row(opcode_t::whole_sum, FREE, 1, 0, FLOAT32 | PLACES << 8), false, rule_t::record_index},
        {"a sum of numbers as vectors", _row(opcode_t::whole_sum_record, 7, 0, 0, INTS << 8), false, rule_t::record_index},
        {"a sum of vectors naming a type", _row(opcode_t::whole_sum_record, 7, 1, 0, FLOAT32 | PLACES << 8), false, rule_t::record_index},
        {"a sum of structs", _row(opcode_t::whole_sum_record, 8, 3, 0, POINTS << 8), false, rule_t::record_index},
        {"a least of bools", _row(opcode_t::whole_least, 5, 2, 0, FLAGS << 8), false, rule_t::record_index},
        {"a least of structs", _row(opcode_t::whole_least, 5, 3, 0, POINTS << 8), false, rule_t::record_index},
        {"a greatest of quaternions", _row(opcode_t::whole_greatest, 12, 11, 0, THREE_TURNS << 8), false, rule_t::record_index},
        {"a greatest naming a type", _row(opcode_t::whole_greatest, 5, 0, 0, INT32 | INTS << 8), false, rule_t::record_index},
        {"a fill by another type", _row(opcode_t::whole_fill, 0, A_LONG, 0, INT64 | INTS << 8), false, rule_t::record_index},
        {"vectors filled with a number", _row(opcode_t::whole_fill, 1, AN_INT, 0, INT32 | PLACES << 8), false, rule_t::record_index},
        {"numbers filled with a record", _row(opcode_t::whole_fill_record, 0, 8, 0, INTS << 8), false, rule_t::record_index},
        {"structs filled naming a type", _row(opcode_t::whole_fill_record, 3, 8, 0, INT32 | POINTS << 8), false, rule_t::record_index},

        {"a sum of a fixed array by an array's record", _row(opcode_t::whole_sum, FREE, 4, 0, INT32 | INTS << 8), false, rule_t::reference_record},
        {"a sum of an array by a fixed array's record", _row(opcode_t::whole_sum, FREE, 0, 0, INT32 | FOUR_INTS << 8), false, rule_t::reference_record},
        {"a sum of vectors into a quaternion", _row(opcode_t::whole_sum_record, 10, 1, 0, PLACES << 8), false, rule_t::reference_record},
        {"a least into another optional", _row(opcode_t::whole_least, 6, 0, 0, INTS << 8), false, rule_t::reference_record},
        {"a least of vectors into one", _row(opcode_t::whole_least, 7, 1, 0, PLACES << 8), false, rule_t::reference_record},
        {"a greatest of another array", _row(opcode_t::whole_greatest, 5, 2, 0, INTS << 8), false, rule_t::reference_record},
        {"another array filled", _row(opcode_t::whole_fill, 2, AN_INT, 0, INT32 | INTS << 8), false, rule_t::reference_record},
        {"vectors filled with a struct", _row(opcode_t::whole_fill_record, 1, 8, 0, PLACES << 8), false, rule_t::reference_record},
        {"a fill of an int64's register", _row(opcode_t::whole_fill, 0, A_LONG, 0, INT32 | INTS << 8), false, rule_t::operand_type},
        {"a sum of what is no reference", _row(opcode_t::whole_sum, FREE, AN_INT, 0, INT32 | INTS << 8), false, rule_t::reference_read},
        {"a sum read as another type's", _row(opcode_t::whole_sum, AN_INT, 0, 0, INT32 | INTS << 8), true, {}},
    };
    for (const whole_row_t &row : ROWS)
    {
        instruction_t code[PROLOGUE + 2] = {};
        uint32_t count = 0;
        for (uint32_t slot = 0; slot < SLOT_COUNT; slot++)
        {
            code[count++] = _row(opcode_t::address_of, slot, 0, 0, SLOTS[slot].place);
            if (SLOTS[slot].record != INT_SPAN)
            {
                code[count++] = _row(opcode_t::zero, slot, 0, 0, SLOTS[slot].record << 8);
            }
        }
        code[count++] = _row(opcode_t::load_immediate, AN_INT, INT32, 0, 5);
        code[count++] = _row(opcode_t::load_immediate, A_LONG, INT64, 0, 5);
        code[count++] = _row(opcode_t::load_immediate, A_FLAG, BOOLEAN, 0, 1);
        code[count++] = _row(opcode_t::load_immediate, AN_INDEX, INT32, 0, 0);
        const uint32_t at = count;
        code[count++] = row.row;
        code[count++] = RETURN;
        const hand_function_t main_function = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = _frame_of(code, count, 0), .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                                .code = {code, count}, .name_range = {}, .modes = {}, .slots = {SLOTS, SLOT_COUNT}, .memory_size = MEMORY_SIZE, .counted_first = 0, .counted_count = COUNTED};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, main_function, row.accepted, row.rule, at));
    }
}

void a_fill_writes_what_nothing_else_holds(test::context_t *context)
{
    // The collection filled is one that can be written, a slot of this function's own or a `&mutable` parameter; no
    // element of it is read afterwards by a reference made before; and the record filled with stands outside it.
    struct several_t
    {
        const char *name;
        uint32_t parameter; // r0's record, a parameter by `&`, or `&mutable` where `writable`
        bool writable;
        instruction_t code[8];
        uint32_t count;
        bool accepted;
        rule_t rule;
        uint32_t row;
    };
    const several_t CASES[] = {
        {"a span summed", INT_SPAN, false, {_row(opcode_t::whole_sum, 1, 0, 0, INT32 | INT_SPAN << 8), RETURN}, 2, true, {}, 0},
        {"a span filled", INT_SPAN, true, {_row(opcode_t::load_immediate, 1, INT32, 0, 5), _row(opcode_t::whole_fill, 0, 1, 0, INT32 | INT_SPAN << 8), RETURN}, 3, true, {}, 0},
        {"a `&` span filled", INT_SPAN, false, {_row(opcode_t::load_immediate, 1, INT32, 0, 5), _row(opcode_t::whole_fill, 0, 1, 0, INT32 | INT_SPAN << 8), RETURN}, 3, false, rule_t::reference_mutable, 1},
        {"a `&mutable` array filled", INTS, true, {_row(opcode_t::load_immediate, 1, INT32, 0, 5), _row(opcode_t::whole_fill, 0, 1, 0, INT32 | INTS << 8), RETURN}, 3, true, {}, 0},
        {"a `&` array filled", INTS, false, {_row(opcode_t::load_immediate, 1, INT32, 0, 5), _row(opcode_t::whole_fill, 0, 1, 0, INT32 | INTS << 8), RETURN}, 3, false, rule_t::reference_mutable, 1},
        {"a `&` array of vectors filled",
         PLACES,
         false,
         {_row(opcode_t::address_of, 1, 0, 0, 0), _row(opcode_t::zero, 1, 0, 0, PLACE << 8), _row(opcode_t::whole_fill_record, 0, 1, 0, PLACES << 8), RETURN},
         4,
         false,
         rule_t::reference_mutable,
         2},
        {"a span summed by an array's record", INT_SPAN, false, {_row(opcode_t::whole_sum, 1, 0, 0, INT32 | INTS << 8), RETURN}, 2, false, rule_t::reference_record, 0},
        {"vectors filled under a reference to one",
         PLACES,
         true,
         {_row(opcode_t::address_of, 1, 0, 0, 0), _row(opcode_t::zero, 1, 0, 0, PLACE << 8), _row(opcode_t::load_immediate, 2, INT32, 0, 0), _row(opcode_t::array_element, 3, 0, 2, 2 | PLACE << 8),
          _row(opcode_t::whole_fill_record, 0, 1, 0, PLACES << 8), _row(opcode_t::load_through, 4, 3, FLOAT32, 0), RETURN},
         7,
         false,
         rule_t::element_pinned,
         4},
        {"vectors filled with one of their own",
         PLACES,
         true,
         {_row(opcode_t::load_immediate, 2, INT32, 0, 0), _row(opcode_t::array_element, 3, 0, 2, 2 | PLACE << 8), _row(opcode_t::whole_fill_record, 0, 3, 0, PLACES << 8), RETURN},
         4,
         false,
         rule_t::element_pinned,
         2},
        {"a fixed array filled with one of its own", THREE_POINTS, true, {_row(opcode_t::address_field, 1, 0, 0, 8), _row(opcode_t::whole_fill_record, 0, 1, 0, THREE_POINTS << 8), RETURN}, 3, false,
         rule_t::record_source_meets_destination, 1},
        {"a span filled with one of its own",
         PLACE_SPAN,
         true,
         {_row(opcode_t::load_immediate, 2, INT32, 0, 0), _row(opcode_t::span_element, 3, 0, 2, PLACE_SPAN << 8), _row(opcode_t::whole_fill_record, 0, 3, 0, PLACE_SPAN << 8), RETURN},
         4,
         false,
         rule_t::element_pinned,
         2},
        {"a span made here and summed",
         INTS,
         true,
         {_row(opcode_t::address_of, 1, 0, 0, 0), _row(opcode_t::span_make, 1, 0, 0, INTS << 8), _row(opcode_t::whole_sum, 2, 1, 0, INT32 | INT_SPAN << 8), RETURN},
         4,
         false,
         rule_t::span_touched,
         2},
        {"a span made here and filled",
         INTS,
         true,
         {_row(opcode_t::address_of, 1, 0, 0, 0), _row(opcode_t::span_make_mutable, 1, 0, 0, INTS << 8), _row(opcode_t::load_immediate, 2, INT32, 0, 5), _row(opcode_t::whole_fill, 1, 2, 0, INT32 | INT_SPAN << 8), RETURN},
         5,
         false,
         rule_t::span_touched,
         3},
    };
    const bytecode::parameter_mode_t READ[] = {bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t WRITTEN[] = {bytecode::parameter_mode_t::mutable_reference};
    for (const several_t &one : CASES)
    {
        bool has_slot = false; // one of its own, a `vec3`, or a span where it makes one
        bool makes_span = false;
        for (uint32_t at = 0; at < one.count; at++)
        {
            has_slot = has_slot || one.code[at].opcode == opcode_t::address_of;
            makes_span = makes_span || one.code[at].opcode == opcode_t::span_make || one.code[at].opcode == opcode_t::span_make_mutable;
        }
        const bytecode::slot_t slots[] = {{slot_kind_t::memory, makes_span ? INT_SPAN : PLACE, 0}, {slot_kind_t::parameter, one.parameter, 0}};
        const hand_function_t function = {.name = "work", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = _frame_of(one.code, one.count, 1), .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                          .code = {one.code, one.count}, .name_range = {}, .modes = {one.writable ? WRITTEN : READ, 1}, .slots = {has_slot ? slots : slots + 1, has_slot ? 2u : 1u}, .memory_size = makes_span ? 16u : has_slot ? 12u : 0u,
                                          .counted_first = 0, .counted_count = 0};
        PYCO_SCRIPT_CHECK(context, _held(context, one.name, function, one.accepted, one.rule, one.row));
    }
}
