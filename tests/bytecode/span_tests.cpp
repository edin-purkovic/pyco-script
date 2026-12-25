// tests/bytecode/span_tests.cpp - a span below the checker (plans/005-data 07 R23, R27, R28): hand-built programs on
// one set of records, each verified with the pins' audit on. A caller's span slot lives from its make to the one call
// or slice that consumes it, in one block, its source pinned between (R27), each refusal by its rule at its row; inside
// the callee its elements keep 06's element rules (R23's 1), and writability is the verifier's (R23's 2); no record
// holds a span, and no constant, result, copy or zeroing is one's.

#include "cases.h"

#include <stdio.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    // The records: 0 []int32, 1 point {int32, int32}, 2 []point, 3 [4]int32, 4 span[int32], 5 span[point].
    constexpr uint32_t INT_ARRAY = 0;
    constexpr uint32_t POINT = 1;
    constexpr uint32_t FIXED = 3;
    constexpr uint32_t INT_SPAN = 4;
    constexpr uint32_t POINT_SPAN = 5;
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    constexpr uint8_t INT64 = static_cast<uint8_t>(type_t::int64);
    const uint32_t INT32_ELEMENT[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t POINT_ELEMENT[] = {bytecode::RECORD_BASE + POINT};
    const hand_record_t SPAN_RECORDS[] = {{{INT32_ELEMENT, 1}, bytecode::record_kind_t::array}, {{POINT_FIELDS, 2}},
                                          {{POINT_ELEMENT, 1}, bytecode::record_kind_t::array}, {{INT32_ELEMENT, 1}, bytecode::record_kind_t::fixed, 4},
                                          {{INT32_ELEMENT, 1}, bytecode::record_kind_t::span},  {{POINT_ELEMENT, 1}, bytecode::record_kind_t::span}};
    const hand_memory_t SPAN_MEMORY = {{SPAN_RECORDS, 6}, {}, {}, {}, {}, {}};

    const instruction_t RETURN = {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};

    // A function's frame, exact as `frame_exact` holds it: one past the highest register its code names, a call's
    // window whole, and at least its parameters.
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
            if (code[at].opcode == opcode_t::call)
            {
                uint32_t window = static_cast<uint32_t>(code[at].a) + (code[at].b > code[at].c ? code[at].b : code[at].c);
                frame = window > frame ? window : frame;
            }
        }
        return frame;
    }

    // One program verified with the audit on: accepted, or rejected by `rule` in function `function` at the
    // instruction `row` of its code (its offset found by the rows' sizes).
    struct _expected_t
    {
        bool accepted;
        bytecode::rule_t rule;
        uint32_t function;
        uint32_t row;
    };

    bool _held(test::context_t *context, const char *name, const hand_function_t *functions, uint32_t count, const hand_memory_t *memory, const _expected_t &expected)
    {
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, functions, count, false, &program, memory))
        {
            printf("%s: not built\n", name);
            return false;
        }
        uint32_t offset = 0;
        for (uint32_t at = 0; !expected.accepted && expected.function < count && at < expected.row && at < functions[expected.function].code.count; at++)
        {
            uint32_t encoded[2] = {};
            offset += bytecode::encode(functions[expected.function].code.data[at], encoded);
        }
        bytecode::rejection_t rejection = {};
        const bytecode::verify_options_t audited = {.audit_pins = true};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, audited);
        bool held = expected.accepted ? verified == bytecode::verified_t::accepted
                                      : verified == bytecode::verified_t::rejected && rejection.rule == expected.rule && rejection.function == expected.function && (expected.row == UINT32_MAX || rejection.offset == offset);
        if (!held)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u (expected offset %u)\n", name, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset, offset);
        }
        bytecode::destroy(&program);
        return held;
    }

    instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
    }

    // The callees: 1 sum(&span[int32]), its length read; 2 fill(&mutable span[int32]), its first element written; 3
    // two(&span[int32], &span[int32]); 4 forward(&span[int32]), its span made again and passed to sum; 5
    // beside(&mutable []int32, &span[int32]).
    const type_t ONE_ADDRESS[] = {type_t::address};
    const type_t TWO_ADDRESSES[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t READ_MODE[] = {bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t MUTABLE_MODE[] = {bytecode::parameter_mode_t::mutable_reference};
    const bytecode::parameter_mode_t READ_MODES[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t BESIDE_MODES[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::reference};
    const bytecode::slot_t INT_SPAN_PARAMETER[] = {{slot_kind_t::parameter, INT_SPAN, 0}};
    const bytecode::slot_t TWO_SPAN_PARAMETERS[] = {{slot_kind_t::parameter, INT_SPAN, 0}, {slot_kind_t::parameter, INT_SPAN, 1}};
    const bytecode::slot_t FORWARD_SLOTS[] = {{slot_kind_t::memory, INT_SPAN, 0}, {slot_kind_t::parameter, INT_SPAN, 0}};
    const bytecode::slot_t BESIDE_SLOTS[] = {{slot_kind_t::parameter, INT_ARRAY, 0}, {slot_kind_t::parameter, INT_SPAN, 1}};
    const instruction_t SUM_CODE[] = {_row(opcode_t::span_length, 1, 0, 0, 0), RETURN};
    const instruction_t FILL_CODE[] = {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element_mutable, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::store_through, 1, 2, INT32, 0), RETURN};
    const instruction_t TWO_CODE[] = {RETURN};
    const instruction_t FORWARD_CODE[] = {_row(opcode_t::address_of, 1, 0, 0, 0), _row(opcode_t::span_make, 1, 0, 0, INT_SPAN << 8), _row(opcode_t::move, 2, 1, 0, 0), _row(opcode_t::call, 2, 1, 0, 1), RETURN};

    hand_function_t _function(const char *name, core::view_t<const type_t> parameters, core::view_t<const bytecode::parameter_mode_t> modes, core::view_t<const bytecode::slot_t> slots, uint32_t memory_size,
                              const instruction_t *code, uint32_t count, uint32_t counted_count)
    {
        return {.name = name, .parameters = parameters, .results = {}, .write_back_count = 0, .frame_size = _frame_of(code, count, parameters.count), .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                .code = {code, count}, .name_range = {}, .modes = modes, .slots = slots, .memory_size = memory_size, .counted_first = 0, .counted_count = counted_count};
    }

    // The caller's slots: 0 []int32 at 0, 1 [4]int32 at 8, 2 to 4 span[int32] at 24, 40 and 56. Its prologue makes r0
    // and r1 the arrays', zeroed, and r2 to r4 the spans' slots'.
    const bytecode::slot_t CALLER_SLOTS[] = {{slot_kind_t::memory, INT_ARRAY, 0}, {slot_kind_t::memory, FIXED, 8}, {slot_kind_t::memory, INT_SPAN, 24}, {slot_kind_t::memory, INT_SPAN, 40}, {slot_kind_t::memory, INT_SPAN, 56}};
    constexpr uint32_t PROLOGUE = 7;

    uint32_t _prologue(instruction_t *code)
    {
        code[0] = _row(opcode_t::address_of, 0, 0, 0, 0);
        code[1] = _row(opcode_t::zero, 0, 0, 0, INT_ARRAY << 8);
        code[2] = _row(opcode_t::address_of, 1, 0, 0, 8);
        code[3] = _row(opcode_t::zero, 1, 0, 0, FIXED << 8);
        code[4] = _row(opcode_t::address_of, 2, 0, 0, 24);
        code[5] = _row(opcode_t::address_of, 3, 0, 0, 40);
        code[6] = _row(opcode_t::address_of, 4, 0, 0, 56);
        return PROLOGUE;
    }

    // A caller's row: its code after the prologue, at most 12 rows, and what the verifier says, the row counted from
    // the prologue's end.
    struct _caller_row_t
    {
        const char *name;
        instruction_t code[12];
        uint32_t count;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row;
    };

    constexpr uint32_t _BOUNDS(uint8_t first, uint8_t last)
    {
        return uint32_t{first} | uint32_t{last} << 8;
    }
} // namespace

void spans_live_from_their_make_to_their_call(test::context_t *context)
{
    // R27 in the caller, its slots r2 to r4 and its arrays r0 (a []int32) and r1 (a [4]int32); a call's window at r8.
    const _caller_row_t ROWS[] = {
        {"a span of an array made for its call",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         4,
         true,
         {},
         0},
        {"a writable span for a `&mutable` parameter",
         {_row(opcode_t::span_make_mutable, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 2), RETURN},
         4,
         true,
         {},
         0},
        {"two spans made for one call, both consumed, and a slot made again for a later call",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_make, 3, 1, 0, FIXED << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::move, 9, 3, 0, 0), _row(opcode_t::call, 8, 2, 0, 3),
          _row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         9,
         true,
         {},
         0},
        {"a slice of a slice of a fixed array's span, each consuming the one it reads",
         {_row(opcode_t::span_make, 2, 1, 0, FIXED << 8), _row(opcode_t::load_immediate, 5, INT64, 0, 1), _row(opcode_t::load_immediate, 6, INT64, 0, 3), _row(opcode_t::span_slice, 3, 2, 0, _BOUNDS(5, 6)),
          _row(opcode_t::load_immediate, 7, INT64, 0, 0), _row(opcode_t::span_slice, 4, 3, 0, _BOUNDS(7, 5)), _row(opcode_t::move, 8, 4, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         9,
         true,
         {},
         0},
        {"an empty array's empty part",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::load_immediate, 5, INT64, 0, 0), _row(opcode_t::span_slice, 3, 2, 0, _BOUNDS(5, 5)), _row(opcode_t::move, 8, 3, 0, 0),
          _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         6,
         true,
         {},
         0},
        {"a span made again from a parameter's and passed on",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 4), RETURN},
         4,
         true,
         {},
         0},
        {"a writable slice of a writable span",
         {_row(opcode_t::span_make_mutable, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::load_immediate, 5, INT64, 0, 0), _row(opcode_t::span_slice_mutable, 3, 2, 0, _BOUNDS(5, 5)), _row(opcode_t::move, 8, 3, 0, 0),
          _row(opcode_t::call, 8, 1, 0, 2), RETURN},
         6,
         true,
         {},
         0},
        {"a call passing a span no make made", {_row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN}, 3, false, bytecode::rule_t::span_unmade, 1},
        {"a span passed again after its call consumed it",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         6,
         false,
         bytecode::rule_t::span_unmade,
         4},
        {"a slice of a slot no make made", {_row(opcode_t::load_immediate, 5, INT64, 0, 0), _row(opcode_t::span_slice, 3, 2, 0, _BOUNDS(5, 5)), RETURN}, 3, false, bytecode::rule_t::span_unmade, 1},
        {"a span made and not consumed when its block ends", {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), RETURN}, 2, false, bytecode::rule_t::span_unconsumed, 1},
        {"a slot made twice before its call", {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_make, 2, 1, 0, FIXED << 8), RETURN}, 3, false, bytecode::rule_t::span_remade, 1},
        {"a made span's length read by its caller", {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_length, 5, 2, 0, 0), RETURN}, 3, false, bytecode::rule_t::span_touched, 1},
        {"a span made from a made span", {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_make, 3, 2, 0, INT_SPAN << 8), RETURN}, 3, false, bytecode::rule_t::span_touched, 1},
        {"a read span passed to a `&mutable` parameter",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 2), RETURN},
         4,
         false,
         bytecode::rule_t::span_writable,
         2},
        {"a writable slice of a read span",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::load_immediate, 5, INT64, 0, 0), _row(opcode_t::span_slice_mutable, 3, 2, 0, _BOUNDS(5, 5)), RETURN},
         4,
         false,
         bytecode::rule_t::span_writable,
         2},
        {"the source zeroed between its span's make and its call",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::zero, 0, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
         5,
         false,
         bytecode::rule_t::element_pinned,
         1},
        {"the source by `&mutable` beside its span",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::move, 8, 0, 0, 0), _row(opcode_t::move, 9, 2, 0, 0), _row(opcode_t::call, 8, 2, 0, 5), RETURN},
         5,
         false,
         bytecode::rule_t::element_pinned,
         3},
        {"a writable span of an array under a read span of it (R25)",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_make_mutable, 3, 0, 0, INT_ARRAY << 8), RETURN},
         3,
         false,
         bytecode::rule_t::element_writable,
         1},
        {"a read span of an array under a writable span of it (R25)",
         {_row(opcode_t::span_make_mutable, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::span_make, 3, 0, 0, INT_ARRAY << 8), RETURN},
         3,
         false,
         bytecode::rule_t::element_pinned,
         1},
        {"a span made into an array's slot", {_row(opcode_t::span_make, 0, 0, 0, INT_ARRAY << 8), RETURN}, 2, false, bytecode::rule_t::reference_record, 0},
        {"a span of a record of another element", {_row(opcode_t::span_make, 2, 0, 0, 2u << 8), RETURN}, 2, false, bytecode::rule_t::reference_record, 0},
        {"a span's length of an array", {_row(opcode_t::span_length, 5, 0, 0, 0), RETURN}, 2, false, bytecode::rule_t::reference_record, 0},
        {"a make naming a span's own record for an array", {_row(opcode_t::span_make, 2, 0, 0, INT_SPAN << 8), RETURN}, 2, false, bytecode::rule_t::reference_record, 0},
        {"a make naming a point's record", {_row(opcode_t::span_make, 2, 0, 0, POINT << 8), RETURN}, 2, false, bytecode::rule_t::record_index, 0},
        {"a span slot zeroed", {_row(opcode_t::zero, 2, 0, 0, INT_SPAN << 8), RETURN}, 2, false, bytecode::rule_t::record_index, 0},
        {"a span slot copied", {_row(opcode_t::copy, 3, 2, 0, INT_SPAN << 8), RETURN}, 2, false, bytecode::rule_t::record_index, 0},
    };
    const bytecode::slot_t SUM_SLOTS[] = {{slot_kind_t::parameter, INT_SPAN, 0}};
    for (const _caller_row_t &row : ROWS)
    {
        instruction_t code[PROLOGUE + 12] = {};
        uint32_t count = _prologue(code);
        for (uint32_t at = 0; at < row.count; at++)
        {
            code[count++] = row.code[at];
        }
        const hand_function_t functions[6] = {
            _function("caller", {}, {}, {CALLER_SLOTS, 5}, 72, code, count, 1),
            _function("sum", {ONE_ADDRESS, 1}, {READ_MODE, 1}, {SUM_SLOTS, 1}, 0, SUM_CODE, 2, 0),
            _function("fill", {ONE_ADDRESS, 1}, {MUTABLE_MODE, 1}, {INT_SPAN_PARAMETER, 1}, 0, FILL_CODE, 4, 0),
            _function("two", {TWO_ADDRESSES, 2}, {READ_MODES, 2}, {TWO_SPAN_PARAMETERS, 2}, 0, TWO_CODE, 1, 0),
            _function("forward", {ONE_ADDRESS, 1}, {READ_MODE, 1}, {FORWARD_SLOTS, 2}, 16, FORWARD_CODE, 5, 0),
            _function("beside", {TWO_ADDRESSES, 2}, {BESIDE_MODES, 2}, {BESIDE_SLOTS, 2}, 0, TWO_CODE, 1, 0),
        };
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = PROLOGUE + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, functions, 6, &SPAN_MEMORY, expected));
    }
}

namespace
{
    // A callee's row (R23's 1 and 2): its code, its one span parameter's record and mode, and a second callee it may
    // call, `g(&point, &mutable span[point])`.
    struct _callee_row_t
    {
        const char *name;
        instruction_t code[8];
        uint32_t count;
        uint32_t span;
        bool writable;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row;
    };
} // namespace

void a_spans_elements_hold_inside_its_callee(test::context_t *context)
{
    // The span parameter in r0, an index in r1.
    const _callee_row_t ROWS[] = {
        {"a scalar element read, and the length",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::load_through, 3, 2, INT32, 0), _row(opcode_t::span_length, 4, 0, 0, 0), RETURN},
         5,
         INT_SPAN,
         false,
         true,
         {},
         0},
        {"a scalar element written through a writable span",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element_mutable, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::store_through, 1, 2, INT32, 0), RETURN},
         4,
         INT_SPAN,
         true,
         true,
         {},
         0},
        {"a record element's field written through a writable span",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element_mutable, 2, 0, 1, POINT_SPAN << 8), _row(opcode_t::store_through, 1, 2, INT32, 4), RETURN},
         4,
         POINT_SPAN,
         true,
         true,
         {},
         0},
        {"a write through a read span",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element_mutable, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::store_through, 1, 2, INT32, 0), RETURN},
         4,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::reference_mutable,
         1},
        {"a store through a read span's element",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::store_through, 1, 2, INT32, 0), RETURN},
         4,
         INT_SPAN,
         true,
         false,
         bytecode::rule_t::reference_mutable,
         2},
        {"a scalar element read past its own bytes",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::load_through, 3, 2, INT32, 4), RETURN},
         4,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::reference_record,
         2},
        {"a scalar element read as another type",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::load_through, 3, 2, INT64, 0), RETURN},
         4,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::reference_record,
         2},
        {"a scalar element's length",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::span_length, 3, 2, 0, 0), RETURN},
         4,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::reference_record,
         2},
        {"a span's own word read as a scalar", {_row(opcode_t::load_through, 3, 0, INT64, 0), RETURN}, 2, INT_SPAN, false, false, bytecode::rule_t::reference_record, 0},
        {"a span made into its parameter's slot", {_row(opcode_t::span_make, 0, 0, 0, INT_SPAN << 8), RETURN}, 2, INT_SPAN, true, false, bytecode::rule_t::reference_record, 0},
        {"an element of another span's record",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, POINT_SPAN << 8), RETURN},
         3,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::reference_record,
         1},
        {"a writable element under a read one of the same span",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, POINT_SPAN << 8), _row(opcode_t::span_element_mutable, 3, 0, 1, POINT_SPAN << 8), _row(opcode_t::load_through, 4, 2, INT32, 0),
          RETURN},
         5,
         POINT_SPAN,
         true,
         false,
         bytecode::rule_t::element_writable,
         2},
        {"an element by `&` beside its span by `&mutable`",
         {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, POINT_SPAN << 8), _row(opcode_t::move, 4, 2, 0, 0), _row(opcode_t::move, 5, 0, 0, 0), _row(opcode_t::call, 4, 2, 0, 1),
          RETURN},
         6,
         POINT_SPAN,
         true,
         false,
         bytecode::rule_t::argument_overlap,
         4},
        {"an element passed as a span", {_row(opcode_t::load_immediate, 1, INT32, 0, 0), _row(opcode_t::span_element, 2, 0, 1, INT_SPAN << 8), _row(opcode_t::move, 4, 2, 0, 0), _row(opcode_t::call, 4, 1, 0, 2), RETURN},
         5,
         INT_SPAN,
         false,
         false,
         bytecode::rule_t::argument_reference,
         3},
    };
    const type_t G_PARAMETERS[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t G_MODES[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::mutable_reference};
    const bytecode::slot_t G_SLOTS[] = {{slot_kind_t::parameter, POINT, 0}, {slot_kind_t::parameter, POINT_SPAN, 1}};
    const instruction_t G_CODE[] = {RETURN};
    const bytecode::slot_t SUM_SLOTS[] = {{slot_kind_t::parameter, INT_SPAN, 0}};
    for (const _callee_row_t &row : ROWS)
    {
        const bytecode::slot_t slots[] = {{slot_kind_t::parameter, row.span, 0}};
        const hand_function_t functions[3] = {
            _function("callee", {ONE_ADDRESS, 1}, {row.writable ? MUTABLE_MODE : READ_MODE, 1}, {slots, 1}, 0, row.code, row.count, 0),
            _function("g", {G_PARAMETERS, 2}, {G_MODES, 2}, {G_SLOTS, 2}, 0, G_CODE, 1, 0),
            _function("sum", {ONE_ADDRESS, 1}, {READ_MODE, 1}, {SUM_SLOTS, 1}, 0, SUM_CODE, 2, 0),
        };
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, functions, 3, &SPAN_MEMORY, expected));
    }
}

void no_record_holds_a_span(test::context_t *context)
{
    // A struct holding a span, an array of spans, a span of spans, a span constant, a span result: each refused where
    // the records, the constants or the functions' records are read, before any code.
    const uint32_t SPAN_FIELD[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + INT_SPAN};
    const uint32_t SPAN_ELEMENT[] = {bytecode::RECORD_BASE + INT_SPAN};
    const uint32_t TWO_ELEMENTS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const hand_record_t WITH_FIELD[] = {SPAN_RECORDS[0], SPAN_RECORDS[1], SPAN_RECORDS[2], SPAN_RECORDS[3], SPAN_RECORDS[4], SPAN_RECORDS[5], {{SPAN_FIELD, 2}}};
    const hand_record_t ARRAY_OF_SPANS[] = {SPAN_RECORDS[0], SPAN_RECORDS[1], SPAN_RECORDS[2], SPAN_RECORDS[3], SPAN_RECORDS[4], SPAN_RECORDS[5], {{SPAN_ELEMENT, 1}, bytecode::record_kind_t::array}};
    const hand_record_t SPAN_OF_SPANS[] = {SPAN_RECORDS[0], SPAN_RECORDS[1], SPAN_RECORDS[2], SPAN_RECORDS[3], SPAN_RECORDS[4], SPAN_RECORDS[5], {{SPAN_ELEMENT, 1}, bytecode::record_kind_t::span}};
    const hand_record_t SPAN_OF_TWO[] = {SPAN_RECORDS[0], SPAN_RECORDS[1], SPAN_RECORDS[2], SPAN_RECORDS[3], SPAN_RECORDS[4], SPAN_RECORDS[5], {{TWO_ELEMENTS, 2}, bytecode::record_kind_t::span}};
    const uint8_t SIXTEEN_ZEROS[16] = {};
    const hand_constant_t SPAN_CONSTANT[] = {{INT_SPAN, {SIXTEEN_ZEROS, 16}, {}}};
    const hand_memory_t MEMORIES[] = {{{WITH_FIELD, 7}, {}, {}, {}, {}, {}},
                                      {{ARRAY_OF_SPANS, 7}, {}, {}, {}, {}, {}},
                                      {{SPAN_OF_SPANS, 7}, {}, {}, {}, {}, {}},
                                      {{SPAN_OF_TWO, 7}, {}, {}, {}, {}, {}},
                                      {{SPAN_RECORDS, 6}, {SPAN_CONSTANT, 1}, {}, {}, {}, {}}};
    const char *const NAMES[] = {"a struct holding a span", "an array of spans", "a span of spans", "a span's record of two fields", "a span constant"};
    const bytecode::rule_t RULES[] = {bytecode::rule_t::record_field, bytecode::rule_t::record_field, bytecode::rule_t::record_field, bytecode::rule_t::record_field, bytecode::rule_t::memory_constant};
    const instruction_t PLAIN[] = {RETURN};
    for (uint32_t at = 0; at < 5; at++)
    {
        const hand_function_t functions[1] = {_function("plain", {}, {}, {}, 0, PLAIN, 1, 0)};
        const _expected_t expected = {.accepted = false, .rule = RULES[at], .function = bytecode::NO_FUNCTION, .row = UINT32_MAX};
        PYCO_SCRIPT_CHECK(context, _held(context, NAMES[at], functions, 1, &MEMORIES[at], expected));
    }
    // A span result: `made() span[int32]`, its result's slot a span's.
    const type_t RESULT_ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t VALUE_MODE[] = {bytecode::parameter_mode_t::value};
    const bytecode::slot_t RESULT_SLOT[] = {{slot_kind_t::result, INT_SPAN, 0}};
    const hand_function_t functions[1] = {_function("made", {RESULT_ADDRESS, 1}, {VALUE_MODE, 1}, {RESULT_SLOT, 1}, 0, PLAIN, 1, 0)};
    const _expected_t expected = {.accepted = false, .rule = bytecode::rule_t::record_slot, .function = 0, .row = UINT32_MAX};
    PYCO_SCRIPT_CHECK(context, _held(context, "a span result", functions, 1, &SPAN_MEMORY, expected));
}

namespace
{
    // The records of a made value beside references (AQ624): 0 point {int32, int32}, 1 []point, 2 cell {[]point,
    // int32}, 3 []cell, 4 [2]cell, 5 span[cell], 6 span[point].
    constexpr uint32_t PLACE = 0;
    constexpr uint32_t PLACES = 1;
    constexpr uint32_t CELL = 2;
    constexpr uint32_t CELLS = 3;
    constexpr uint32_t CELL_PAIR = 4;
    constexpr uint32_t CELL_SPAN = 5;
    constexpr uint32_t PLACE_SPAN = 6;
    const uint32_t PLACE_ELEMENT[] = {bytecode::RECORD_BASE + PLACE};
    const uint32_t CELL_FIELDS[] = {bytecode::RECORD_BASE + PLACES, static_cast<uint32_t>(type_t::int32)};
    const uint32_t CELL_ELEMENT[] = {bytecode::RECORD_BASE + CELL};
    const hand_record_t CELL_RECORDS[] = {{{POINT_FIELDS, 2}},
                                          {{PLACE_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{CELL_FIELDS, 2}},
                                          {{CELL_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{CELL_ELEMENT, 1}, bytecode::record_kind_t::fixed, 2},
                                          {{CELL_ELEMENT, 1}, bytecode::record_kind_t::span},
                                          {{PLACE_ELEMENT, 1}, bytecode::record_kind_t::span}};
    const hand_memory_t CELL_MEMORY = {{CELL_RECORDS, 7}, {}, {}, {}, {}, {}};

    // The caller's slots: two []cell, a [2]cell, two span[cell] and a span[point]; r0 to r5 name them, r6 is index 0.
    const bytecode::slot_t CELL_SLOTS[] = {{slot_kind_t::memory, CELLS, 0},      {slot_kind_t::memory, CELLS, 8},      {slot_kind_t::memory, CELL_PAIR, 16},
                                           {slot_kind_t::memory, CELL_SPAN, 48}, {slot_kind_t::memory, CELL_SPAN, 64}, {slot_kind_t::memory, PLACE_SPAN, 80}};
    const instruction_t CELL_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0),  _row(opcode_t::zero, 0, 0, 0, CELLS << 8),     _row(opcode_t::address_of, 1, 0, 0, 8),
                                           _row(opcode_t::zero, 1, 0, 0, CELLS << 8), _row(opcode_t::address_of, 2, 0, 0, 16),       _row(opcode_t::zero, 2, 0, 0, CELL_PAIR << 8),
                                           _row(opcode_t::address_of, 3, 0, 0, 48), _row(opcode_t::address_of, 4, 0, 0, 64),        _row(opcode_t::address_of, 5, 0, 0, 80),
                                           _row(opcode_t::load_immediate, 6, INT32, 0, 0)};

    // The callees: one or two reference parameters each, a record and whether it is written.
    struct _apart_callee_t
    {
        const char *name;
        uint32_t records[2];
        bool writable[2];
        uint32_t count;
    };
    constexpr uint32_t PLACE_BESIDE = 1; // (&point, &mutable span[cell])
    constexpr uint32_t CELL_BESIDE = 2;  // (&cell, &mutable span[cell])
    constexpr uint32_t CELL_READ = 3;    // (&cell, &span[cell])
    constexpr uint32_t PLACE_READ = 4;   // (&point, &span[cell])
    constexpr uint32_t OUTER_FIRST = 5;  // (&mutable span[cell], &span[point])
    constexpr uint32_t INNER_FIRST = 6;  // (&span[point], &mutable span[cell])
    constexpr uint32_t SPANS_READ = 7;   // (&span[cell], &span[point])
    constexpr uint32_t ALONE = 8;        // (&mutable span[cell])
    const _apart_callee_t APART_CALLEES[] = {{"place_beside", {PLACE, CELL_SPAN}, {false, true}, 2},     {"cell_beside", {CELL, CELL_SPAN}, {false, true}, 2},
                                             {"cell_read", {CELL, CELL_SPAN}, {false, false}, 2},        {"place_read", {PLACE, CELL_SPAN}, {false, false}, 2},
                                             {"outer_first", {CELL_SPAN, PLACE_SPAN}, {true, false}, 2}, {"inner_first", {PLACE_SPAN, CELL_SPAN}, {false, true}, 2},
                                             {"spans_read", {CELL_SPAN, PLACE_SPAN}, {false, false}, 2}, {"alone", {CELL_SPAN, 0}, {true, false}, 1}};

    struct _apart_row_t
    {
        const char *name;
        instruction_t code[10];
        uint32_t count;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row; // from the prologue's end
    };

    // The rows most cases share: `xs`, r0's array; its element 0 in r8; the points of that element in r9; their first
    // in r10.
    const instruction_t SPAN_OF_XS = _row(opcode_t::span_make_mutable, 3, 0, 0, CELLS << 8);
    const instruction_t READ_OF_XS = _row(opcode_t::span_make, 3, 0, 0, CELLS << 8);
    const instruction_t ELEMENT = _row(opcode_t::array_element, 8, 0, 6, CELL << 8);
    const instruction_t POINTS = _row(opcode_t::address_field, 9, 8, 0, 0);
    const instruction_t POINT_OF_IT = _row(opcode_t::array_element, 10, 9, 6, PLACE << 8);

    instruction_t _pass(uint8_t place, uint8_t from)
    {
        return _row(opcode_t::move, static_cast<uint8_t>(16 + place), from, 0, 0);
    }

    instruction_t _calls(uint32_t callee)
    {
        return _row(opcode_t::call, 16, static_cast<uint8_t>(APART_CALLEES[callee - 1].count), 0, callee);
    }
} // namespace

void a_made_span_is_apart_from_every_reference(test::context_t *context)
{
    // AQ624: a call that writes through a span of an array may store an element of it whole, and so free what the
    // element held. So the span's source meets no reference into its array, at any level, that is an argument of the
    // call or lives past it, and no other made span's source there, whichever is made or passed first.
    const _apart_row_t ROWS[] = {
        {"an element beside a writable span of its array", {SPAN_OF_XS, ELEMENT, _pass(0, 8), _pass(1, 3), _calls(CELL_BESIDE), RETURN}, 6, false, bytecode::rule_t::argument_overlap, 4},
        {"an element of its element's array", {SPAN_OF_XS, ELEMENT, POINTS, POINT_OF_IT, _pass(0, 10), _pass(1, 3), _calls(PLACE_BESIDE), RETURN}, 8, false, bytecode::rule_t::argument_overlap, 6},
        {"the element bound before the span", {ELEMENT, SPAN_OF_XS, _pass(0, 8), _pass(1, 3), _calls(CELL_BESIDE), RETURN}, 6, false, bytecode::rule_t::element_writable, 1},
        {"an element beside a part of a writable span",
         {SPAN_OF_XS, _row(opcode_t::load_immediate, 7, INT64, 0, 0), _row(opcode_t::span_slice_mutable, 4, 3, 0, _BOUNDS(7, 7)), ELEMENT, _pass(0, 8), _pass(1, 4), _calls(CELL_BESIDE), RETURN},
         8,
         false,
         bytecode::rule_t::argument_overlap,
         6},
        {"a fixed array's element beside a writable span of it",
         {_row(opcode_t::span_make_mutable, 3, 2, 0, CELL_PAIR << 8), _row(opcode_t::fixed_element, 8, 2, 6, CELL_PAIR << 8), _pass(0, 8), _pass(1, 3), _calls(CELL_BESIDE), RETURN},
         6,
         false,
         bytecode::rule_t::argument_overlap,
         4},
        {"an element read after the call", {SPAN_OF_XS, ELEMENT, _pass(0, 3), _calls(ALONE), _row(opcode_t::load_through, 11, 8, INT32, 8), RETURN}, 6, false, bytecode::rule_t::argument_overlap, 3},
        {"an element of its element's array read after the call",
         {SPAN_OF_XS, ELEMENT, POINTS, POINT_OF_IT, _pass(0, 3), _calls(ALONE), _row(opcode_t::load_through, 11, 10, INT32, 0), RETURN},
         8,
         false,
         bytecode::rule_t::argument_overlap,
         5},
        {"a read span of the element's array after a writable one of the outer",
         {SPAN_OF_XS, ELEMENT, POINTS, _row(opcode_t::span_make, 5, 9, 0, PLACES << 8), _pass(0, 3), _pass(1, 5), _calls(OUTER_FIRST), RETURN},
         8,
         false,
         bytecode::rule_t::argument_overlap,
         6},
        {"the same two, the inner one passed first",
         {SPAN_OF_XS, ELEMENT, POINTS, _row(opcode_t::span_make, 5, 9, 0, PLACES << 8), _pass(0, 5), _pass(1, 3), _calls(INNER_FIRST), RETURN},
         8,
         false,
         bytecode::rule_t::argument_overlap,
         6},
        {"the inner span made first", {ELEMENT, POINTS, _row(opcode_t::span_make, 5, 9, 0, PLACES << 8), SPAN_OF_XS, RETURN}, 5, false, bytecode::rule_t::element_writable, 3},
        {"an element bound for writing under a writable span", {SPAN_OF_XS, _row(opcode_t::array_element_mutable, 8, 0, 6, CELL << 8), RETURN}, 3, false, bytecode::rule_t::element_writable, 1},
        {"a made span's element read by its maker", {SPAN_OF_XS, _row(opcode_t::span_element, 8, 3, 6, CELL_SPAN << 8), _pass(0, 3), _calls(ALONE), RETURN}, 5, false, bytecode::rule_t::span_touched, 1},
        {"a made span's element bound for writing by its maker", {SPAN_OF_XS, _row(opcode_t::span_element_mutable, 8, 3, 6, CELL_SPAN << 8), _pass(0, 3), _calls(ALONE), RETURN}, 5, false, bytecode::rule_t::span_touched, 1},
        {"an element beside a read span of its array", {READ_OF_XS, ELEMENT, _pass(0, 8), _pass(1, 3), _calls(CELL_READ), RETURN}, 6, true, {}, 0},
        {"an element of its element's array beside a read span", {READ_OF_XS, ELEMENT, POINTS, POINT_OF_IT, _pass(0, 10), _pass(1, 3), _calls(PLACE_READ), RETURN}, 8, true, {}, 0},
        {"a read span beside one of its element's array", {READ_OF_XS, ELEMENT, POINTS, _row(opcode_t::span_make, 5, 9, 0, PLACES << 8), _pass(0, 3), _pass(1, 5), _calls(SPANS_READ), RETURN}, 8, true, {}, 0},
        {"an element of another array beside a writable span",
         {SPAN_OF_XS, _row(opcode_t::array_element, 8, 1, 6, CELL << 8), _pass(0, 8), _pass(1, 3), _calls(CELL_BESIDE), RETURN},
         6,
         true,
         {},
         0},
        {"a span's slot made again after its call, an element read between",
         {SPAN_OF_XS, _pass(0, 3), _calls(ALONE), ELEMENT, _row(opcode_t::load_through, 11, 8, INT32, 8), SPAN_OF_XS, _pass(0, 3), _calls(ALONE), RETURN},
         9,
         true,
         {},
         0},
    };
    constexpr uint32_t CALLEES = PYCO_SCRIPT_COUNT_OF(APART_CALLEES);
    bytecode::parameter_mode_t modes[CALLEES][2] = {};
    bytecode::slot_t slots[CALLEES][2] = {};
    hand_function_t functions[CALLEES + 1] = {};
    for (uint32_t callee = 0; callee < CALLEES; callee++)
    {
        const _apart_callee_t &row = APART_CALLEES[callee];
        for (uint32_t parameter = 0; parameter < row.count; parameter++)
        {
            modes[callee][parameter] = row.writable[parameter] ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference;
            slots[callee][parameter] = {slot_kind_t::parameter, row.records[parameter], parameter};
        }
        functions[callee + 1] = _function(row.name, {TWO_ADDRESSES, row.count}, {modes[callee], row.count}, {slots[callee], row.count}, 0, TWO_CODE, 1, 0);
    }
    for (const _apart_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(CELL_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST; at++)
        {
            code[at] = CELL_PROLOGUE[at];
        }
        for (uint32_t at = 0; at < row.count; at++)
        {
            code[FIRST + at] = row.code[at];
        }
        functions[0] = _function("caller", {}, {}, {CELL_SLOTS, PYCO_SCRIPT_COUNT_OF(CELL_SLOTS)}, 96, code, FIRST + row.count, 3);
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = FIRST + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, functions, CALLEES + 1, &CELL_MEMORY, expected));
    }
    // A span made again from a span parameter, beside an element of the parameter's.
    const bytecode::slot_t again_slots[] = {{slot_kind_t::memory, CELL_SPAN, 0}, {slot_kind_t::parameter, CELL_SPAN, 0}};
    const instruction_t again[] = {_row(opcode_t::address_of, 1, 0, 0, 0),
                                   _row(opcode_t::load_immediate, 2, INT32, 0, 0),
                                   _row(opcode_t::span_make_mutable, 1, 0, 0, CELL_SPAN << 8),
                                   _row(opcode_t::span_element, 3, 0, 2, CELL_SPAN << 8),
                                   _pass(0, 3),
                                   _pass(1, 1),
                                   _calls(CELL_BESIDE),
                                   RETURN};
    functions[0] = _function("again", {ONE_ADDRESS, 1}, {MUTABLE_MODE, 1}, {again_slots, 2}, 16, again, PYCO_SCRIPT_COUNT_OF(again), 0);
    PYCO_SCRIPT_CHECK(context, _held(context, "a span made again beside its parameter's element", functions, CALLEES + 1, &CELL_MEMORY, {.accepted = false, .rule = bytecode::rule_t::argument_overlap, .function = 0, .row = 6}));
}
