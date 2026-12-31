// tests/bytecode/case_tests.cpp - the verifier's rules of a case's payload where it lies (plans/008-speed 02 S15):
// `load_case`, `case_address` and `make_case_of` held to their enum's record, its cases and its layout, and an enum
// whose payload is read in place held as it is until the last use of that place, whatever path writes, moves, lends or
// lets go of it.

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
    constexpr uint8_t INT64 = static_cast<uint8_t>(type_t::int64);

    // Records: 0 a string; 1 none {}, 2 one { int32 }, 3 named { int32, string }, 4 the enum state [none, one, named],
    // its union at 8, 24 bytes; 5 holder { int32, state }, its state at 8; 6 some { int32 }, 7 ?int32; 8 [65]int32,
    // 9 wide { [65]int32 }, 10 empty {}, 11 the enum broad [empty, wide], its union at 4; 12 the enum plain [ready {},
    // busy { int32 }] by 13 and 14, 8 bytes.
    const uint32_t ONE_FIELDS[] = {INT32};
    const uint32_t NAMED_FIELDS[] = {INT32, bytecode::RECORD_BASE + 0};
    const uint32_t STATE_CASES[] = {bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 2, bytecode::RECORD_BASE + 3};
    const uint32_t HOLDER_FIELDS[] = {INT32, bytecode::RECORD_BASE + 4};
    const uint32_t MAYBE_FIELDS[] = {bytecode::RECORD_BASE + 6};
    const uint32_t WIDE_FIELDS[] = {bytecode::RECORD_BASE + 8};
    const uint32_t BROAD_CASES[] = {bytecode::RECORD_BASE + 10, bytecode::RECORD_BASE + 9};
    const uint32_t PLAIN_CASES[] = {bytecode::RECORD_BASE + 12, bytecode::RECORD_BASE + 13};
    const hand_record_t RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string},
                                     {{nullptr, 0}},
                                     {{ONE_FIELDS, 1}},
                                     {{NAMED_FIELDS, 2}},
                                     {{STATE_CASES, 3}, bytecode::record_kind_t::enumeration},
                                     {{HOLDER_FIELDS, 2}},
                                     {{ONE_FIELDS, 1}},
                                     {{MAYBE_FIELDS, 1}, bytecode::record_kind_t::optional},
                                     {{ONE_FIELDS, 1}, bytecode::record_kind_t::fixed, 65},
                                     {{WIDE_FIELDS, 1}},
                                     {{nullptr, 0}},
                                     {{BROAD_CASES, 2}, bytecode::record_kind_t::enumeration},
                                     {{nullptr, 0}},
                                     {{ONE_FIELDS, 1}},
                                     {{PLAIN_CASES, 2}, bytecode::record_kind_t::enumeration}};
    constexpr uint32_t STATE = 4u << 8;
    constexpr uint32_t PLAIN = 14u << 8;

    // The slots of `main`: a holder at 0, a state at 32, a named at 56; a plain that nothing writes at 72, an optional
    // at 80, a broad at 88 and a plain at 352.
    const bytecode::slot_t SLOTS[] = {{slot_kind_t::memory, 5, 0}, {slot_kind_t::memory, 4, 32}, {slot_kind_t::memory, 3, 56}, {slot_kind_t::memory, 14, 72}, {slot_kind_t::memory, 7, 80}, {slot_kind_t::memory, 11, 88}, {slot_kind_t::memory, 14, 352}};
    constexpr uint32_t MEMORY = 360;

    // The registers that `main` begins with: each slot's address, the holder's state's, and an int32's.
    constexpr uint8_t HOLDER = 1;
    constexpr uint8_t OWN = 2;
    constexpr uint8_t NAMED = 3;
    constexpr uint8_t UNWRITTEN = 4;
    constexpr uint8_t MAYBE = 5;
    constexpr uint8_t BROAD = 6;
    constexpr uint8_t ALONE = 7;
    constexpr uint8_t WITHIN = 8;
    constexpr uint8_t SEVEN = 9;

    // Some rows after those, and what the verifier says: none for rows that hold, or the rule that the row `at` breaks.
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

static constexpr instruction_t _load(uint8_t to, uint8_t from, uint32_t which, uint32_t place, uint32_t field)
{
    return _row(opcode_t::load_case, to, from, INT32, which | place / 4 << 8 | field << 20);
}

// `named`'s payload, and its int32 read through that.
static constexpr instruction_t _bind(uint8_t to, uint8_t from)
{
    return _row(opcode_t::case_address, to, from, 8, 3u << 8 | 2);
}

static constexpr instruction_t _read(uint8_t to, uint8_t from)
{
    return _row(opcode_t::load_through, to, from, INT32, 0);
}

// A `one` of `from`, in a state.
static constexpr instruction_t _make(uint8_t to, uint8_t from)
{
    return _row(opcode_t::make_case_of, to, from, INT32 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 1);
}

static bool _is_held(test::context_t *context, const verdict_t &row)
{
    instruction_t code[40] = {
        _row(opcode_t::address_of, HOLDER, 0, 0, 0),
        _row(opcode_t::zero, HOLDER, 0, 0, 5u << 8),
        _row(opcode_t::address_of, OWN, 0, 0, 32),
        _row(opcode_t::zero, OWN, 0, 0, STATE),
        _row(opcode_t::address_of, NAMED, 0, 0, 56),
        _row(opcode_t::zero, NAMED, 0, 0, 3u << 8),
        _row(opcode_t::address_of, UNWRITTEN, 0, 0, 72),
        _row(opcode_t::address_of, MAYBE, 0, 0, 80),
        _row(opcode_t::zero, MAYBE, 0, 0, 7u << 8),
        _row(opcode_t::address_of, BROAD, 0, 0, 88),
        _row(opcode_t::zero, BROAD, 0, 0, 11u << 8),
        _row(opcode_t::address_of, ALONE, 0, 0, 352),
        _row(opcode_t::zero, ALONE, 0, 0, PLAIN),
        _row(opcode_t::address_field, WITHIN, HOLDER, 0, 8),
        _row(opcode_t::load_immediate, SEVEN, INT32, 0, 7),
    };
    uint32_t count = 15;
    uint32_t offset = 0;
    uint32_t broken = 0;
    for (uint32_t index = 0; index < row.count; index++)
    {
        code[count++] = row.rows[index];
    }
    code[count++] = _row(opcode_t::return_values, 0, 0, 0, 0);
    uint32_t frame = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        bytecode::registers_t registers = {};
        bytecode::registers_of(code[index], &registers);
        for (uint32_t name = 0; name < registers.write_count; name++)
        {
            frame = registers.writes[name] >= frame ? registers.writes[name] + 1u : frame;
        }
        broken = index == 15 + row.at ? offset : broken;
        offset += bytecode::instruction_words(code[index].opcode);
    }
    // `take(&mutable state)` does nothing.
    const type_t ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t MUTABLE[] = {bytecode::parameter_mode_t::mutable_reference};
    const bytecode::slot_t TAKEN[] = {{slot_kind_t::parameter, 4, 0}};
    const instruction_t NOTHING[] = {_row(opcode_t::return_values, 0, 0, 0, 0)};
    const hand_function_t functions[] = {
        {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
         .slots = {SLOTS, 7}, .memory_size = MEMORY, .counted_first = 0, .counted_count = 3},
        {.name = "take", .parameters = {ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NOTHING, 1}, .name_range = {},
         .modes = {MUTABLE, 1}, .slots = {TAKEN, 1}, .memory_size = 0},
    };
    const hand_memory_t memory = {{RECORDS, 15}, {}};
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

static void _all_held(test::context_t *context, core::view_t<const verdict_t> rows)
{
    for (uint32_t index = 0; index < rows.count; index++)
    {
        PYCO_SCRIPT_CHECK(context, _is_held(context, rows.data[index]));
    }
}

void a_cases_rows_are_held_to_its_enum(test::context_t *context)
{
    const rule_t none = rule_t::block_size;
    const rule_t record = rule_t::reference_record;
    const rule_t index = rule_t::record_index;
    const instruction_t some = _row(opcode_t::make_case_of, MAYBE, SEVEN, INT32, 8u << 8 | bytecode::OPTIONAL_SOME);
    const instruction_t busy = _row(opcode_t::make_case_of, ALONE, SEVEN, INT32 | 4 / 4 << 4, 8u << 8 | 1);
    const verdict_t ROWS[] = {
        {"a case's field, by the enum and by what holds it", {_load(10, OWN, 1, 0, 8), _load(11, HOLDER, 1, 8, 8), _load(12, WITHIN, 2, 0, 8)}, 3, true, none, 0},
        {"a type past every one", {_row(opcode_t::load_case, 10, OWN, bytecode::TYPE_COUNT, 1 | 8u << 20)}, 1, false, rule_t::load_type, 0},
        {"a case past the enum's", {_load(10, OWN, 3, 0, 8)}, 1, false, record, 0},
        {"a case that has no payload", {_load(10, OWN, 0, 0, 8)}, 1, false, record, 0},
        {"no enum at the place", {_load(10, HOLDER, 1, 4, 8)}, 1, false, record, 0},
        {"no enum, but an int32, at the place", {_load(10, HOLDER, 1, 0, 8)}, 1, false, record, 0},
        {"a field before the payload", {_load(10, OWN, 1, 0, 4)}, 1, false, record, 0},
        {"a field that is another's", {_load(10, OWN, 1, 0, 12)}, 1, false, record, 0},
        {"a field of another type", {_row(opcode_t::load_case, 10, OWN, INT64, 1 | 8u << 20)}, 1, false, record, 0},
        {"an optional's value, which is no case's", {_load(10, MAYBE, 1, 0, 0)}, 1, false, record, 0},
        {"a field of an enum that nothing wrote", {_load(10, UNWRITTEN, 1, 0, 4)}, 1, false, rule_t::slot_unwritten, 0},

        {"a payload's place", {_bind(10, OWN), _read(11, 10), _bind(12, WITHIN), _read(13, 12)}, 4, true, none, 0},
        {"a record that is no payload", {_row(opcode_t::case_address, 10, OWN, 8, 5u << 8 | 2)}, 1, false, index, 0},
        {"a payload of another case", {_row(opcode_t::case_address, 10, OWN, 8, 3u << 8 | 1)}, 1, false, index, 0},
        {"a payload where it doesn't lie", {_row(opcode_t::case_address, 10, OWN, 4, 3u << 8 | 2)}, 1, false, index, 0},
        {"an optional's value as a payload", {_row(opcode_t::case_address, 10, MAYBE, 0, 6u << 8)}, 1, false, index, 0},
        {"a payload that has no zeros its size", {_row(opcode_t::case_address, 10, BROAD, 4, 9u << 8 | 1)}, 1, false, index, 0},
        {"a payload of another enum", {_bind(10, HOLDER)}, 1, false, record, 0},
        {"a payload of an enum that nothing wrote", {_row(opcode_t::case_address, 10, UNWRITTEN, 4, 13u << 8 | 1)}, 1, false, rule_t::slot_unwritten, 0},
        {"a write through a payload's place", {_bind(10, OWN), _row(opcode_t::store_through, SEVEN, 10, INT32, 0)}, 2, false, rule_t::reference_mutable, 1},
        {"a payload zeroed in its place", {_bind(10, OWN), _row(opcode_t::zero, 10, 0, 0, 3u << 8)}, 2, false, rule_t::reference_mutable, 1},

        {"a case of its scalar, where the enum counts and where it doesn't, and an optional's", {_make(OWN, SEVEN), _make(WITHIN, SEVEN), busy, some}, 4, true, none, 0},
        {"an enum that a case of its scalar writes whole", {_row(opcode_t::make_case_of, UNWRITTEN, SEVEN, INT32 | 4 / 4 << 4, 8u << 8 | 1), _load(10, UNWRITTEN, 1, 0, 4)}, 2, true, none, 0},
        {"a case of a scalar of another type", {_row(opcode_t::make_case_of, OWN, SEVEN, INT64 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 1)}, 1, false, record, 0},
        {"a scalar that is another type's", {_row(opcode_t::load_immediate, 10, INT64, 0, 0x80000000u), _make(OWN, 10)}, 2, false, rule_t::operand_type, 1},
        {"a case whose payload lies elsewhere", {_row(opcode_t::make_case_of, OWN, SEVEN, INT32 | 4 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 1)}, 1, false, record, 0},
        {"an enum that counts, made as one that doesn't", {_row(opcode_t::make_case_of, OWN, SEVEN, INT32 | 8 / 4 << 4, 24u << 8 | 1)}, 1, false, record, 0},
        {"an enum of another record", {_row(opcode_t::make_case_of, OWN, SEVEN, INT32 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, 5u << 8 | 1)}, 1, false, record, 0},
        {"an enum of another size", {_row(opcode_t::make_case_of, ALONE, SEVEN, INT32 | 4 / 4 << 4, 12u << 8 | 1)}, 1, false, record, 0},
        {"a case of no scalar", {_row(opcode_t::make_case_of, OWN, SEVEN, INT32 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 0)}, 1, false, record, 0},
        {"a case of a scalar and more", {_row(opcode_t::make_case_of, OWN, SEVEN, INT32 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 2)}, 1, false, record, 0},
        {"an optional's none", {_row(opcode_t::make_case_of, MAYBE, SEVEN, INT32, 8u << 8 | 0)}, 1, false, record, 0},
        {"a struct made as a case", {_row(opcode_t::make_case_of, HOLDER, SEVEN, INT32 | 8 / 4 << 4 | bytecode::CASE_MAKE_COUNTS, STATE | 1)}, 1, false, record, 0},
    };
    _all_held(context, {ROWS, PYCO_SCRIPT_COUNT_OF(ROWS)});
}

void an_enum_stands_while_its_payload_is_read_in_place(test::context_t *context)
{
    const rule_t none = rule_t::block_size;
    const rule_t pinned = rule_t::element_pinned;
    const instruction_t again = _row(opcode_t::address_field, 12, HOLDER, 0, 8);
    const verdict_t ROWS[] = {
        // What may stand between: reads of the enum, writes of another, and any of them after its last use.
        {"the enum read meanwhile", {_bind(10, OWN), _load(11, OWN, 1, 0, 8), _row(opcode_t::copy, WITHIN, OWN, 0, STATE), _bind(12, OWN), _read(13, 12), _read(11, 10)}, 6, true, none, 0},
        {"another written meanwhile", {_bind(10, OWN), _make(WITHIN, SEVEN), _row(opcode_t::make_case, WITHIN, 10, 0, 3u << 8), _read(11, 10)}, 4, true, none, 0},
        {"the enum written after", {_bind(10, OWN), _read(11, 10), _make(OWN, 11), _bind(10, OWN), _read(11, 10), _row(opcode_t::zero, OWN, 0, 0, STATE)}, 6, true, none, 0},
        // By its own place.
        {"zeroed", {_bind(10, OWN), _row(opcode_t::zero, OWN, 0, 0, STATE), _read(11, 10)}, 3, false, pinned, 1},
        {"made of a scalar", {_bind(10, OWN), _make(OWN, SEVEN), _read(11, 10)}, 3, false, pinned, 1},
        {"made of a payload", {_bind(10, OWN), _row(opcode_t::make_case, OWN, NAMED, 0, 3u << 8), _read(11, 10)}, 3, false, pinned, 1},
        {"made of that payload", {_bind(10, OWN), _row(opcode_t::make_case, OWN, 10, 0, 3u << 8)}, 2, false, pinned, 1},
        {"copied over", {_bind(10, OWN), _row(opcode_t::copy, OWN, WITHIN, 0, STATE), _read(11, 10)}, 3, false, pinned, 1},
        {"moved out of", {_bind(10, OWN), _row(opcode_t::move_record, WITHIN, OWN, 0, STATE), _read(11, 10)}, 3, false, pinned, 1},
        {"let go of", {_bind(10, OWN), _row(opcode_t::release, 4, 0, 0, 32), _read(11, 10)}, 3, false, pinned, 1},
        {"lent to be written", {_bind(10, OWN), _row(opcode_t::move, 11, OWN, 0, 0), _row(opcode_t::call, 11, 1, 0, 1), _read(11, 10)}, 4, false, pinned, 2},
        // By the place around it.
        {"the struct around it zeroed", {_bind(10, WITHIN), _row(opcode_t::zero, HOLDER, 0, 0, 5u << 8), _read(11, 10)}, 3, false, pinned, 1},
        {"the struct around it let go of", {_bind(10, WITHIN), _row(opcode_t::release, 5, 0, 0, 0), _read(11, 10)}, 3, false, pinned, 1},
        // By another reference to it.
        {"zeroed by another reference", {_bind(10, WITHIN), again, _row(opcode_t::zero, 12, 0, 0, STATE), _read(11, 10)}, 4, false, pinned, 2},
        {"made by another reference", {_bind(10, WITHIN), again, _make(12, SEVEN), _read(11, 10)}, 4, false, pinned, 2},
        {"moved out of by another reference", {_bind(10, WITHIN), again, _row(opcode_t::move_record, OWN, 12, 0, STATE), _read(11, 10)}, 4, false, pinned, 2},
        {"bound by another reference, made by the first", {again, _bind(10, 12), _make(WITHIN, SEVEN), _read(11, 10)}, 4, false, pinned, 2},
        {"lent to be written by another reference", {_bind(10, WITHIN), again, _row(opcode_t::move, 13, 12, 0, 0), _row(opcode_t::call, 13, 1, 0, 1), _read(11, 10)}, 5, false, pinned, 3},
        // Two payloads of one enum are two places in it: either's holds it.
        {"another case's payload read last", {_bind(10, OWN), _row(opcode_t::case_address, 12, OWN, 8, 2u << 8 | 1), _read(11, 10), _make(OWN, SEVEN), _read(11, 12)}, 5, false, pinned, 3},
    };
    _all_held(context, {ROWS, PYCO_SCRIPT_COUNT_OF(ROWS)});
}
