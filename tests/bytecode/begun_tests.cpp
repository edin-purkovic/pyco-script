// tests/bytecode/begun_tests.cpp - a reference to a struct where a row wants one to a record that the struct begins
// with (plans/008-speed 06 W9): the rows that take it, down the first fields of structs alone, and what stays exact:
// what may write, what is written already, an element held beside, and every record that doesn't stand at the start.

#include "cases.h"

#include <stdio.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::rule_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t FLOAT32 = static_cast<uint8_t>(type_t::float32);

    // Records: 0 a vec3; 1 body { vec3, int32 }, 2 inner { body, int32 }; 3 late { int32, vec3 }; 4 some { vec3 }, 5
    // ?vec3, 6 maybe { ?vec3 }; 7 [2]vec3, 8 pair { [2]vec3 }; 9 the enum state [some], its payload 4's like, 10, 11
    // stated { state }; 12 []body, 13 stock { vec3, []body }; 14 moved { vec3, int32 } as a host lays it out, its vec3
    // at 4; 15 an int32 alone.
    const uint32_t VECTOR_FIELDS[] = {FLOAT32, FLOAT32, FLOAT32};
    const uint32_t BODY_FIELDS[] = {bytecode::RECORD_BASE + 0, INT32};
    const uint32_t INNER_FIELDS[] = {bytecode::RECORD_BASE + 1, INT32};
    const uint32_t LATE_FIELDS[] = {INT32, bytecode::RECORD_BASE + 0};
    const uint32_t VECTOR_FIELD[] = {bytecode::RECORD_BASE + 0};
    const uint32_t MAYBE_FIELDS[] = {bytecode::RECORD_BASE + 4};
    const uint32_t HELD_FIELDS[] = {bytecode::RECORD_BASE + 5};
    const uint32_t PAIR_FIELDS[] = {bytecode::RECORD_BASE + 7};
    const uint32_t STATE_CASES[] = {bytecode::RECORD_BASE + 9};
    const uint32_t STATED_FIELDS[] = {bytecode::RECORD_BASE + 10};
    const uint32_t BODIES_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t STOCK_FIELDS[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 12};
    const uint32_t MOVED_LAYOUT[] = {20, 4, 4, 16};
    const uint32_t ONE_FIELDS[] = {INT32};
    const hand_record_t RECORDS[] = {{{VECTOR_FIELDS, 3}, bytecode::record_kind_t::vector},
                                     {{BODY_FIELDS, 2}},
                                     {{INNER_FIELDS, 2}},
                                     {{LATE_FIELDS, 2}},
                                     {{VECTOR_FIELD, 1}},
                                     {{MAYBE_FIELDS, 1}, bytecode::record_kind_t::optional},
                                     {{HELD_FIELDS, 1}},
                                     {{VECTOR_FIELD, 1}, bytecode::record_kind_t::fixed, 2},
                                     {{PAIR_FIELDS, 1}},
                                     {{VECTOR_FIELD, 1}},
                                     {{STATE_CASES, 1}, bytecode::record_kind_t::enumeration},
                                     {{STATED_FIELDS, 1}},
                                     {{BODIES_FIELDS, 1}, bytecode::record_kind_t::array},
                                     {{STOCK_FIELDS, 2}},
                                     {{BODY_FIELDS, 2}, bytecode::record_kind_t::structure, 0, 0, {MOVED_LAYOUT, 4}},
                                     {{ONE_FIELDS, 1}}};
    // The host's struct among the text forms, after its fields' own.
    const bytecode::text_child_input_t VECTOR_CHILDREN[] = {{{}, 0, 0}, {{}, 0, 0}, {{}, 0, 0}};
    const bytecode::text_child_input_t MOVED_CHILDREN[] = {{core::text("at"), 1, 0}, {core::text("n"), 2, 0}};
    const hand_text_form_t FORMS[] = {{bytecode::text_kind_t::scalar, {}, FLOAT32, {}},
                                      {bytecode::text_kind_t::vector, core::text("vec3"), 0, {VECTOR_CHILDREN, 3}},
                                      {bytecode::text_kind_t::scalar, {}, INT32, {}},
                                      {bytecode::text_kind_t::structure, core::text("test.moved"), 14, {MOVED_CHILDREN, 2}}};
    const uint32_t HOST_TYPES[] = {3};
    constexpr uint32_t VECTOR = 0u << 8;
    constexpr uint32_t BODY = 1u << 8;
    constexpr uint32_t THREE = 3u << 8; // a vector's row's count

    // The slots of `main`, the one that counts first; `BARE` a body that nothing writes.
    const bytecode::slot_t SLOTS[] = {{slot_kind_t::memory, 13, 0}, {slot_kind_t::memory, 0, 24}, {slot_kind_t::memory, 1, 36}, {slot_kind_t::memory, 2, 52}, {slot_kind_t::memory, 3, 72}, {slot_kind_t::memory, 6, 88}, {slot_kind_t::memory, 8, 104},
                                      {slot_kind_t::memory, 11, 128}, {slot_kind_t::memory, 14, 144}, {slot_kind_t::memory, 1, 164}, {slot_kind_t::memory, 15, 180}};
    constexpr uint32_t SLOT_COUNT = 11;
    constexpr uint32_t MEMORY = 184;

    // The registers that `main` begins with: each slot's address, in their order; an int32, 0; and a body that an
    // element's row binds for reading.
    enum : uint8_t
    {
        STOCK = 1,
        PLACE,
        ONE,
        INNER,
        LATE,
        MAYBE,
        PAIR,
        STATED,
        MOVED,
        BARE,
        ALONE,
        ZERO,
        BODIES,
        READ,
    };

    struct verdict_t
    {
        const char *name;
        instruction_t rows[6];
        uint32_t count;
        bool held;
        rule_t rule;
        uint32_t at;
    };
} // namespace

static constexpr instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
{
    return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
}

static bool _is_held(test::context_t *context, const verdict_t &row)
{
    instruction_t code[48] = {};
    uint32_t count = 0;
    for (uint32_t slot = 0; slot < SLOT_COUNT; slot++)
    {
        code[count++] = _row(opcode_t::address_of, static_cast<uint8_t>(STOCK + slot), 0, 0, SLOTS[slot].place);
        if (STOCK + slot != BARE)
        {
            code[count++] = _row(opcode_t::zero, static_cast<uint8_t>(STOCK + slot), 0, 0, SLOTS[slot].record << 8);
        }
    }
    code[count++] = _row(opcode_t::load_immediate, ZERO, INT32, 0, 0);
    code[count++] = _row(opcode_t::address_field, BODIES, STOCK, 0, 16);
    const uint32_t first = count;
    for (uint32_t index = 0; index < row.count; index++)
    {
        code[count++] = row.rows[index];
    }
    code[count++] = _row(opcode_t::return_values, 0, 0, 0, 0);
    uint32_t frame = 0;
    uint32_t offset = 0;
    uint32_t broken = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        bytecode::registers_t registers = {};
        bytecode::registers_of(code[index], &registers);
        for (uint32_t name = 0; name < registers.write_count; name++)
        {
            frame = registers.writes[name] >= frame ? registers.writes[name] + 1u : frame;
        }
        broken = index == first + row.at ? offset : broken;
        offset += bytecode::instruction_words(code[index].opcode);
    }
    // `take(&vec3)` does nothing.
    const type_t ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t READ_ONLY[] = {bytecode::parameter_mode_t::reference};
    const bytecode::slot_t TAKEN[] = {{slot_kind_t::parameter, 0, 0}};
    const instruction_t NOTHING[] = {_row(opcode_t::return_values, 0, 0, 0, 0)};
    const hand_function_t functions[] = {
        {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
         .slots = {SLOTS, SLOT_COUNT}, .memory_size = MEMORY, .counted_first = 0, .counted_count = 1},
        {.name = "take", .parameters = {ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NOTHING, 1}, .name_range = {},
         .modes = {READ_ONLY, 1}, .slots = {TAKEN, 1}, .memory_size = 0},
    };
    const hand_memory_t memory = {.records = {RECORDS, PYCO_SCRIPT_COUNT_OF(RECORDS)}, .constants = {}, .strings = {}, .text_forms = {FORMS, 4}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {}, .method_tables = {}, .host_types = {HOST_TYPES, 1}};
    bytecode::program_t program = {};
    if (!build_unverified(context->allocator, functions, 2, false, &program, &memory))
    {
        printf("%s: not built\n", row.name);
        return false;
    }
    bytecode::rejection_t rejection = {};
    const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, bytecode::verify_options_t{.audit_pins = true});
    const bool held = row.held ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.function == 0 && rejection.rule == row.rule && rejection.offset == broken;
    if (!held)
    {
        const core::string_view_t rule = bytecode::rule_name(rejection.rule);
        printf("%s: verified %u, %.*s at function %u, offset %u, not %u\n", row.name, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset, broken);
    }
    bytecode::destroy(&program);
    return held;
}

void a_struct_serves_for_the_record_it_begins_with(test::context_t *context)
{
    const rule_t none = rule_t::block_size;
    const rule_t record = rule_t::reference_record;
    const rule_t unwritten = rule_t::slot_unwritten;
    const instruction_t bound = _row(opcode_t::array_element_mutable, 20, BODIES, ZERO, BODY); // a body of the stock's, for writing
    const instruction_t read = _row(opcode_t::array_element, READ, BODIES, ZERO, BODY);        // and for reading
    const instruction_t kept = _row(opcode_t::load_through, 21, 20, INT32, 12);
    const verdict_t ROWS[] = {
        // Every row of a vector's, read and written, down one struct and down two.
        {"a sum of two bodies' places into one", {_row(opcode_t::vector_add, ONE, INNER, ONE, THREE)}, 1, true, none, 0},
        {"a sum beside the same by its own address", {_row(opcode_t::address_field, 20, INNER, 0, 0), _row(opcode_t::address_field, 21, 20, 0, 0), _row(opcode_t::vector_add, 21, INNER, 20, THREE)}, 3, true, none, 0},
        {"a dot and a length, which write a value", {_row(opcode_t::vector_dot, 20, ONE, INNER, THREE), _row(opcode_t::vector_length, 21, ONE, 0, THREE)}, 2, true, none, 0},
        {"a normalize into a body", {_row(opcode_t::vector_normalize, INNER, ONE, 0, THREE)}, 1, true, none, 0},
        {"equal places", {_row(opcode_t::vector_equal, 20, ONE, INNER, THREE)}, 1, true, none, 0},
        {"a swizzle written into a body, and one read out of it", {_row(opcode_t::swizzle_write, ONE, PLACE, 0, 0x24u << 16 | 3u << 24), _row(opcode_t::swizzle_read, PLACE, ONE, 0, 0x24u << 16 | 3u << 24)}, 2, true, none, 0},
        {"a vector of another size", {_row(opcode_t::vector_add, ONE, ONE, ONE, 2u << 8)}, 1, false, record, 0},

        // A record's rows, by the record that they name, wherever it is in the chain.
        {"a vec3 copied out of a body and into one", {_row(opcode_t::copy, PLACE, INNER, 0, VECTOR), _row(opcode_t::copy, ONE, PLACE, 0, VECTOR), _row(opcode_t::copy, INNER, ONE, 0, VECTOR)}, 3, true, none, 0},
        {"a body copied out of what begins with it", {_row(opcode_t::copy, ONE, INNER, 0, BODY), _row(opcode_t::copy, INNER, ONE, 0, BODY)}, 2, true, none, 0},
        {"a body's place moved and made zero", {_row(opcode_t::move_record, PLACE, INNER, 0, VECTOR), _row(opcode_t::zero, INNER, 0, 0, BODY), _row(opcode_t::zero, INNER, 0, 0, VECTOR)}, 3, true, none, 0},
        {"bodies compared, one of them within", {_row(opcode_t::equal_records, 20, ONE, INNER, BODY)}, 1, true, none, 0},
        {"a record copied that isn't in the chain", {_row(opcode_t::copy, ALONE, ONE, 0, 15u << 8)}, 1, false, record, 0},
        {"a record copied into a struct that is larger", {_row(opcode_t::copy, INNER, INNER, 0, 13u << 8)}, 1, false, record, 0},

        // What stands at the start is asked, not what comes first in the type.
        {"a struct whose vec3 isn't its first field", {_row(opcode_t::vector_add, PLACE, LATE, PLACE, THREE)}, 1, false, record, 0},
        {"one that a host lays out with nothing at the start", {_row(opcode_t::vector_add, MOVED, MOVED, PLACE, THREE)}, 1, false, record, 0},
        {"its vec3 copied", {_row(opcode_t::copy, PLACE, MOVED, 0, VECTOR)}, 1, false, record, 0},
        // Through no optional, fixed array or enum, though each holds a vec3 at its start.
        {"an optional's value", {_row(opcode_t::vector_add, PLACE, MAYBE, PLACE, THREE)}, 1, false, record, 0},
        {"an optional's value copied", {_row(opcode_t::copy, PLACE, MAYBE, 0, VECTOR)}, 1, false, record, 0},
        {"a fixed array's first element", {_row(opcode_t::vector_add, PLACE, PAIR, PLACE, THREE)}, 1, false, record, 0},
        {"an enum's payload", {_row(opcode_t::vector_add, PLACE, STATED, PLACE, THREE)}, 1, false, record, 0},
        {"an optional copied out of what begins with it", {_row(opcode_t::address_field, 20, MAYBE, 0, 0), _row(opcode_t::copy, 20, MAYBE, 0, 5u << 8)}, 2, true, none, 0},

        // A write of what a struct begins with is no write of the struct.
        {"a sum into a body that nothing wrote", {_row(opcode_t::vector_add, BARE, ONE, ONE, THREE)}, 1, false, unwritten, 0},
        {"a copy into one", {_row(opcode_t::copy, BARE, PLACE, 0, VECTOR)}, 1, false, unwritten, 0},
        {"a zero of its start, and the whole read", {_row(opcode_t::zero, BARE, 0, 0, VECTOR), _row(opcode_t::copy, ONE, BARE, 0, BODY)}, 2, false, unwritten, 0},
        {"a sum out of one", {_row(opcode_t::vector_add, PLACE, BARE, PLACE, THREE)}, 1, false, unwritten, 0},
        {"a body written whole, and then a sum into it", {_row(opcode_t::copy, BARE, ONE, 0, BODY), _row(opcode_t::vector_add, BARE, BARE, PLACE, THREE)}, 2, true, none, 0},

        // What only reads stays so.
        {"a read element's place read", {read, _row(opcode_t::vector_add, PLACE, READ, PLACE, THREE), _row(opcode_t::copy, PLACE, READ, 0, VECTOR)}, 3, true, none, 0},
        {"a sum into a read element", {read, _row(opcode_t::vector_add, READ, PLACE, PLACE, THREE)}, 2, false, rule_t::reference_read, 1},
        {"a copy into a read element", {read, _row(opcode_t::copy, READ, PLACE, 0, VECTOR)}, 2, false, rule_t::reference_mutable, 1},
        {"a move out of a read element", {read, _row(opcode_t::move_record, PLACE, READ, 0, VECTOR)}, 2, false, rule_t::reference_mutable, 1},

        // An element held in the array beside: the row touches what it names, not the struct.
        {"a sum into a stock whose element is held", {bound, _row(opcode_t::vector_add, STOCK, STOCK, PLACE, THREE), kept}, 3, true, none, 0},
        {"its start made zero", {bound, _row(opcode_t::zero, STOCK, 0, 0, VECTOR), kept}, 3, true, none, 0},
        {"the whole made zero", {bound, _row(opcode_t::zero, STOCK, 0, 0, 13u << 8), kept}, 3, false, rule_t::element_pinned, 1},
        {"a sum into the element itself", {bound, _row(opcode_t::vector_add, 20, 20, STOCK, THREE), kept}, 3, true, none, 0},

        // A call's argument is of its parameter's record exactly.
        {"a body given for a vec3", {_row(opcode_t::move, 20, ONE, 0, 0), _row(opcode_t::call, 20, 1, 0, 1)}, 2, false, rule_t::argument_reference, 1},
        {"its place given", {_row(opcode_t::address_field, 20, ONE, 0, 0), _row(opcode_t::call, 20, 1, 0, 1)}, 2, true, none, 0},
    };
    for (const verdict_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, _is_held(context, row));
    }
}
