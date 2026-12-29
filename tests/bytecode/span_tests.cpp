// tests/bytecode/span_tests.cpp - a span below the checker (plans/005-data 07 R23, R27, R28): hand-built programs on
// one set of records, each verified with the pins' audit on. A caller's span slot lives from its make to the one call
// or slice that consumes it, in one block, its source pinned between (R27), each refusal by its rule at its row; inside
// the callee its elements keep 06's element rules (R23's 1), and writability is the verifier's (R23's 2); no record
// holds a span, and no constant, result, copy or zeroing is one's.

#include "cases.h"
#include "evaluator/evaluator.h"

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
        {"the source let go of between its span's make and its call",
         {_row(opcode_t::span_make, 2, 0, 0, INT_ARRAY << 8), _row(opcode_t::release, INT_ARRAY, 0, 0, 0), _row(opcode_t::move, 8, 2, 0, 0), _row(opcode_t::call, 8, 1, 0, 1), RETURN},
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
         bytecode::rule_t::element_pinned,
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
        {"an element bound for writing under a writable span",
         {SPAN_OF_XS, _row(opcode_t::array_element_mutable, 8, 0, 6, CELL << 8), _pass(0, 8), _pass(1, 3), _calls(CELL_BESIDE), RETURN},
         6,
         false,
         bytecode::rule_t::argument_overlap,
         4},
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

namespace
{
    // The records of two references into one array (AQ623): 0 point {int32, int32}, 1 []point, 2 inner {[]point at 0,
    // point at 8, int32 at 16}, 3 []inner, 4 outer {[]inner at 0, point at 8, int32 at 16}, 5 []outer, 6 span[outer],
    // 7 span[inner].
    constexpr uint32_t SPOT = 0;
    constexpr uint32_t SPOTS = 1;
    constexpr uint32_t INNER = 2;
    constexpr uint32_t INNERS = 3;
    constexpr uint32_t OUTER = 4;
    constexpr uint32_t OUTERS = 5;
    constexpr uint32_t OUTER_SPAN = 6;
    constexpr uint32_t INNER_SPAN = 7;
    const uint32_t SPOT_ELEMENT[] = {bytecode::RECORD_BASE + SPOT};
    const uint32_t INNER_FIELDS[] = {bytecode::RECORD_BASE + SPOTS, bytecode::RECORD_BASE + SPOT, static_cast<uint32_t>(type_t::int32)};
    const uint32_t INNER_ELEMENT[] = {bytecode::RECORD_BASE + INNER};
    const uint32_t OUTER_FIELDS[] = {bytecode::RECORD_BASE + INNERS, bytecode::RECORD_BASE + SPOT, static_cast<uint32_t>(type_t::int32)};
    const uint32_t OUTER_ELEMENT[] = {bytecode::RECORD_BASE + OUTER};
    const hand_record_t DEEP_RECORDS[] = {{{POINT_FIELDS, 2}},
                                          {{SPOT_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{INNER_FIELDS, 3}},
                                          {{INNER_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{OUTER_FIELDS, 3}},
                                          {{OUTER_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{OUTER_ELEMENT, 1}, bytecode::record_kind_t::span},
                                          {{INNER_ELEMENT, 1}, bytecode::record_kind_t::span}};
    const hand_memory_t DEEP_MEMORY = {{DEEP_RECORDS, 8}, {}, {}, {}, {}, {}};

    // The caller's slots: `xs` and `ys`, two []outer, named by r0 and r1, a span[outer] by r2 and two span[inner] by r3
    // and r4; r6 is index 0 and r7 index 1.
    const bytecode::slot_t DEEP_SLOTS[] = {
        {slot_kind_t::memory, OUTERS, 0}, {slot_kind_t::memory, OUTERS, 8}, {slot_kind_t::memory, OUTER_SPAN, 16}, {slot_kind_t::memory, INNER_SPAN, 32}, {slot_kind_t::memory, INNER_SPAN, 48}};
    const instruction_t DEEP_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0),   _row(opcode_t::zero, 0, 0, 0, OUTERS << 8), _row(opcode_t::address_of, 1, 0, 0, 8),
                                           _row(opcode_t::zero, 1, 0, 0, OUTERS << 8), _row(opcode_t::address_of, 2, 0, 0, 16),    _row(opcode_t::address_of, 3, 0, 0, 32),
                                           _row(opcode_t::address_of, 4, 0, 0, 48),  _row(opcode_t::load_immediate, 6, INT32, 0, 0), _row(opcode_t::load_immediate, 7, INT32, 0, 1)};

    constexpr uint32_t SPOTS_WRITTEN = 1;  // (&mutable point, &mutable point)
    constexpr uint32_t SPOT_READ_FIRST = 2; // (&point, &mutable point)
    constexpr uint32_t SPOT_READ_LAST = 3; // (&mutable point, &point)
    constexpr uint32_t INNER_READ = 4;     // (&inner, &mutable point)
    constexpr uint32_t INNER_WRITTEN = 5;  // (&mutable inner, &mutable point)
    constexpr uint32_t OUTER_READ = 6;     // (&outer, &mutable point)
    constexpr uint32_t OUTERS_FIRST = 7;   // (&[]outer, &mutable point)
    constexpr uint32_t OUTERS_LAST = 8;    // (&mutable point, &[]outer)
    constexpr uint32_t INNERS_FIRST = 9;   // (&mutable []inner, &inner)
    constexpr uint32_t INNERS_LAST = 10;   // (&inner, &mutable []inner)
    constexpr uint32_t INNERS_BESIDE = 11; // (&mutable []inner, &mutable point)
    constexpr uint32_t SPAN_FIRST = 12;    // (&mutable span[outer], &mutable point)
    constexpr uint32_t SPAN_LAST = 13;     // (&mutable point, &mutable span[outer])
    constexpr uint32_t PART_READ = 14;     // (&span[inner], &mutable point)
    constexpr uint32_t PART_WRITTEN = 15;  // (&mutable span[inner], &mutable point)
    constexpr uint32_t PARTS_WRITTEN = 16; // (&mutable span[inner], &mutable span[inner])
    constexpr uint32_t PART_INNER = 17;    // (&mutable span[inner], &inner)
    constexpr uint32_t SPOT_ALONE = 18;    // (&mutable point)
    constexpr uint32_t OUTER_ALONE = 19;   // (&mutable outer)
    const _apart_callee_t DEEP_CALLEES[] = {{"spots_written", {SPOT, SPOT}, {true, true}, 2},
                                            {"spot_read_first", {SPOT, SPOT}, {false, true}, 2},
                                            {"spot_read_last", {SPOT, SPOT}, {true, false}, 2},
                                            {"inner_read", {INNER, SPOT}, {false, true}, 2},
                                            {"inner_written", {INNER, SPOT}, {true, true}, 2},
                                            {"outer_read", {OUTER, SPOT}, {false, true}, 2},
                                            {"outers_first", {OUTERS, SPOT}, {false, true}, 2},
                                            {"outers_last", {SPOT, OUTERS}, {true, false}, 2},
                                            {"inners_first", {INNERS, INNER}, {true, false}, 2},
                                            {"inners_last", {INNER, INNERS}, {false, true}, 2},
                                            {"inners_beside", {INNERS, SPOT}, {true, true}, 2},
                                            {"span_first", {OUTER_SPAN, SPOT}, {true, true}, 2},
                                            {"span_last", {SPOT, OUTER_SPAN}, {true, true}, 2},
                                            {"part_read", {INNER_SPAN, SPOT}, {false, true}, 2},
                                            {"part_written", {INNER_SPAN, SPOT}, {true, true}, 2},
                                            {"parts_written", {INNER_SPAN, INNER_SPAN}, {true, true}, 2},
                                            {"part_inner", {INNER_SPAN, INNER}, {true, false}, 2},
                                            {"spot_alone", {SPOT, 0}, {true, false}, 1},
                                            {"outer_alone", {OUTER, 0}, {true, false}, 1}};

    struct _deep_row_t
    {
        const char *name;
        instruction_t code[14];
        uint32_t count;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row; // from the prologue's end
    };

    // An element of `xs` bound for writing or for reading, a field of what a register refers to, and an element of its
    // array of inners or of points.
    constexpr instruction_t _outer_written(uint8_t to, uint8_t index = 6)
    {
        return {.opcode = opcode_t::array_element_mutable, .a = to, .b = 0, .c = index, .d = 0, .word = OUTER << 8};
    }

    constexpr instruction_t _outer_read(uint8_t to, uint8_t index = 6)
    {
        return {.opcode = opcode_t::array_element, .a = to, .b = 0, .c = index, .d = 0, .word = OUTER << 8};
    }

    constexpr instruction_t _array_of(uint8_t to, uint8_t from)
    {
        return {.opcode = opcode_t::address_field, .a = to, .b = from, .c = 0, .d = 0, .word = 0};
    }

    constexpr instruction_t _spot_of(uint8_t to, uint8_t from)
    {
        return {.opcode = opcode_t::address_field, .a = to, .b = from, .c = 0, .d = 0, .word = 8};
    }

    constexpr instruction_t _element_written(uint8_t to, uint8_t from, uint32_t record)
    {
        return {.opcode = opcode_t::array_element_mutable, .a = to, .b = from, .c = 6, .d = 0, .word = record << 8};
    }

    constexpr instruction_t _element_read(uint8_t to, uint8_t from, uint32_t record)
    {
        return {.opcode = opcode_t::array_element, .a = to, .b = from, .c = 6, .d = 0, .word = record << 8};
    }

    constexpr instruction_t _give(uint8_t place, uint8_t from)
    {
        return {.opcode = opcode_t::move, .a = static_cast<uint8_t>(20 + place), .b = from, .c = 0, .d = 0, .word = 0};
    }

    constexpr instruction_t _called(uint32_t callee, uint8_t arguments = 2)
    {
        return {.opcode = opcode_t::call, .a = 20, .b = arguments, .c = 0, .d = 0, .word = callee};
    }

    constexpr instruction_t _number_of(uint8_t from)
    {
        return {.opcode = opcode_t::load_through, .a = 19, .b = from, .c = INT32, .d = 0, .word = 0};
    }

    // The callees of a table made into functions 1 and on, function 0 left for the caller.
    template <uint32_t COUNT>
    struct _callees_t
    {
        bytecode::parameter_mode_t modes[COUNT][2];
        bytecode::slot_t slots[COUNT][2];
        hand_function_t functions[COUNT + 1];
    };

    template <uint32_t COUNT>
    void _callees_of(const _apart_callee_t (&rows)[COUNT], _callees_t<COUNT> *callees)
    {
        for (uint32_t callee = 0; callee < COUNT; callee++)
        {
            for (uint32_t parameter = 0; parameter < rows[callee].count; parameter++)
            {
                callees->modes[callee][parameter] = rows[callee].writable[parameter] ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference;
                callees->slots[callee][parameter] = {slot_kind_t::parameter, rows[callee].records[parameter], parameter};
            }
            callees->functions[callee + 1] = _function(rows[callee].name, {TWO_ADDRESSES, rows[callee].count}, {callees->modes[callee], rows[callee].count}, {callees->slots[callee], rows[callee].count}, 0, TWO_CODE, 1, 0);
        }
    }
} // namespace

void two_references_into_one_array_are_apart_by_their_places(test::context_t *context)
{
    // AQ623: `f(&mutable xs[0].l[0], &mutable xs[0].p)`, two arguments E0511 finds apart. The array they share is bound
    // for writing by both, so its storage is one holder's from the first binding on, and what refuses a pair is where
    // the two stand: one place or one inside the other at the call, or one of them holding an array the other reaches
    // into, at any level, by the pins. Two elements of one array are one place, whatever their indexes.
    using bytecode::rule_t;
    const instruction_t OUTER_COPIED = _row(opcode_t::copy, 1, 0, 0, OUTERS << 8); // ys = xs
    const _deep_row_t ROWS[] = {
        // Apart, however the element they share is bound.
        {"an inner and a field of one outer", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _spot_of(11, 8), _give(0, 10), _give(1, 11), _called(INNER_WRITTEN), RETURN}, 8, true, {}, 0},
        {"the two by two bindings", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _outer_written(12), _spot_of(11, 12), _give(0, 10), _give(1, 11), _called(INNER_WRITTEN), RETURN}, 9, true, {}, 0},
        {"an inner read beside a field written", {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), _spot_of(11, 8), _give(0, 10), _give(1, 11), _called(INNER_READ), RETURN}, 8, true, {}, 0},
        {"the inner by a read binding made after", {_outer_written(8), _spot_of(11, 8), _outer_read(12), _array_of(9, 12), _element_read(10, 9, INNER), _give(0, 10), _give(1, 11), _called(INNER_READ), RETURN}, 9, true, {}, 0},
        {"an outer's inners beside its field", {_outer_written(8), _array_of(9, 8), _spot_of(11, 8), _give(0, 9), _give(1, 11), _called(INNERS_BESIDE), RETURN}, 7, true, {}, 0},
        {"an inner read past a call that writes the field",
         {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), _spot_of(11, 8), _give(0, 11), _called(SPOT_ALONE, 1), _spot_of(10, 10), _number_of(10), RETURN},
         9,
         true,
         {},
         0},
        {"the field's number stored under the inner", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _row(opcode_t::store_through, 6, 8, INT32, 16), _spot_of(10, 10), _number_of(10), RETURN}, 7, true, {}, 0},
        // A binding for writing under one for reading: refused, since the array may be shared then.
        {"the array bound for writing under a read binding",
         {_outer_read(12), _array_of(9, 12), _element_read(10, 9, INNER), _outer_written(8), _spot_of(11, 8), _give(0, 10), _give(1, 11), _called(INNER_READ), RETURN},
         9,
         false,
         rule_t::element_writable,
         3},
        // One place, by two targets of one storage (the auditor's a): at one level, and at two, each order.
        {"a field of an inner by two bindings of each, the read one first",
         {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _outer_read(11), _array_of(12, 11), _element_read(13, 12, INNER), _spot_of(14, 10), _spot_of(15, 13), _give(0, 15), _give(1, 14), _called(SPOT_READ_FIRST), RETURN},
         12,
         false,
         rule_t::argument_overlap,
         10},
        {"the same, the written one first",
         {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _outer_read(11), _array_of(12, 11), _element_read(13, 12, INNER), _spot_of(14, 10), _spot_of(15, 13), _give(0, 14), _give(1, 15), _called(SPOT_READ_LAST), RETURN},
         12,
         false,
         rule_t::argument_overlap,
         10},
        {"a point of an inner's, its inner bound for writing and for reading, the read one first",
         {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _element_read(11, 9, INNER), _array_of(12, 10), _element_written(13, 12, SPOT), _array_of(14, 11), _element_read(15, 14, SPOT), _give(0, 15), _give(1, 13), _called(SPOT_READ_FIRST), RETURN},
         12,
         false,
         rule_t::argument_overlap,
         10},
        {"the same point, the written one first",
         {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _element_read(11, 9, INNER), _array_of(12, 10), _element_written(13, 12, SPOT), _array_of(14, 11), _element_read(15, 14, SPOT), _give(0, 13), _give(1, 15), _called(SPOT_READ_LAST), RETURN},
         12,
         false,
         rule_t::argument_overlap,
         10},
        {"a field of two outers", {_outer_written(8), _spot_of(11, 8), _outer_written(12, 7), _spot_of(13, 12), _give(0, 11), _give(1, 13), _called(SPOTS_WRITTEN), RETURN}, 8, false, rule_t::argument_overlap, 6},
        {"an outer beside its field", {_outer_written(8), _spot_of(11, 8), _give(0, 8), _give(1, 11), _called(OUTER_READ), RETURN}, 6, false, rule_t::argument_overlap, 4},
        // One holding an array the other reaches into, at each level.
        {"an outer beside a field of its inner", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _spot_of(11, 10), _give(0, 8), _give(1, 11), _called(OUTER_READ), RETURN}, 8, false, rule_t::element_pinned, 6},
        {"the array beside an outer's field", {_outer_written(8), _spot_of(11, 8), _give(0, 0), _give(1, 11), _called(OUTERS_FIRST), RETURN}, 6, false, rule_t::element_pinned, 4},
        {"the same, the array last", {_outer_written(8), _spot_of(11, 8), _give(0, 11), _give(1, 0), _called(OUTERS_LAST), RETURN}, 6, false, rule_t::element_pinned, 4},
        {"the array beside a field of its outer's inner", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _spot_of(11, 10), _give(0, 0), _give(1, 11), _called(OUTERS_FIRST), RETURN}, 8, false, rule_t::element_pinned, 6},
        {"an outer's inners beside one of them", {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), _give(0, 9), _give(1, 10), _called(INNERS_FIRST), RETURN}, 7, false, rule_t::element_pinned, 5},
        {"the same, the inners last", {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), _give(0, 10), _give(1, 9), _called(INNERS_LAST), RETURN}, 7, false, rule_t::element_pinned, 5},
        {"an outer written whole under an inner read past the call", {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), _give(0, 8), _called(OUTER_ALONE, 1), _spot_of(10, 10), _number_of(10), RETURN}, 8, false, rule_t::element_pinned, 4},
        {"the inners zeroed under an inner", {_outer_written(8), _array_of(9, 8), _element_written(10, 9, INNER), _row(opcode_t::zero, 9, 0, 0, INNERS << 8), _spot_of(10, 10), _number_of(10), RETURN}, 7, false, rule_t::element_pinned, 3},
        // A copy of the array, which would share its storage: refused while any level of a live reference's is bound
        // for writing (the auditor's d), and between two bindings.
        {"the array copied under an inner read through an outer bound for writing",
         {_outer_written(8), _array_of(9, 8), _element_read(10, 9, INNER), OUTER_COPIED, _spot_of(10, 10), _number_of(10), RETURN},
         7,
         false,
         rule_t::element_pinned,
         3},
        {"the array copied under an inner read alone", {_outer_read(8), _array_of(9, 8), _element_read(10, 9, INNER), OUTER_COPIED, _spot_of(10, 10), _number_of(10), RETURN}, 7, true, {}, 0},
        {"the array copied between two bindings", {_outer_written(8), _spot_of(11, 8), OUTER_COPIED, _outer_written(12), _spot_of(13, 12), _number_of(11), RETURN}, 7, false, rule_t::element_pinned, 2},
        {"the array copied after the last use of the first", {_outer_written(8), _spot_of(11, 8), _number_of(11), OUTER_COPIED, _outer_written(12), _spot_of(13, 12), _number_of(13), RETURN}, 8, true, {}, 0},
        // A made span's source, as a use of its kind against the places and what holds them (the auditor's c).
        {"a span of the array beside an outer's field", {_row(opcode_t::span_make_mutable, 2, 0, 0, OUTERS << 8), _outer_written(8), _spot_of(11, 8), _give(0, 2), _give(1, 11), _called(SPAN_FIRST), RETURN}, 7, false, rule_t::argument_overlap, 5},
        {"the same, the field bound and passed first", {_outer_written(8), _spot_of(11, 8), _row(opcode_t::span_make_mutable, 2, 0, 0, OUTERS << 8), _give(0, 11), _give(1, 2), _called(SPAN_LAST), RETURN}, 7, false, rule_t::argument_overlap, 5},
        {"a read span of an outer's inners beside its field", {_outer_written(8), _array_of(9, 8), _spot_of(11, 8), _row(opcode_t::span_make, 3, 9, 0, INNERS << 8), _give(0, 3), _give(1, 11), _called(PART_READ), RETURN}, 8, true, {}, 0},
        {"a written one", {_outer_written(8), _array_of(9, 8), _spot_of(11, 8), _row(opcode_t::span_make_mutable, 3, 9, 0, INNERS << 8), _give(0, 3), _give(1, 11), _called(PART_WRITTEN), RETURN}, 8, true, {}, 0},
        {"a written span of the inners beside one of them",
         {_outer_written(8), _array_of(9, 8), _row(opcode_t::span_make_mutable, 3, 9, 0, INNERS << 8), _element_read(10, 9, INNER), _give(0, 3), _give(1, 10), _called(PART_INNER), RETURN},
         8,
         false,
         rule_t::argument_overlap,
         6},
        {"two written spans of the inners",
         {_outer_written(8), _array_of(9, 8), _row(opcode_t::span_make_mutable, 3, 9, 0, INNERS << 8), _row(opcode_t::span_make_mutable, 4, 9, 0, INNERS << 8), _give(0, 3), _give(1, 4), _called(PARTS_WRITTEN), RETURN},
         8,
         false,
         rule_t::argument_overlap,
         6},
        {"a read span under a written one", {_outer_written(8), _array_of(9, 8), _row(opcode_t::span_make_mutable, 3, 9, 0, INNERS << 8), _row(opcode_t::span_make, 4, 9, 0, INNERS << 8), RETURN}, 5, false, rule_t::element_pinned, 3},
        {"a written span under a read one", {_outer_written(8), _array_of(9, 8), _row(opcode_t::span_make, 4, 9, 0, INNERS << 8), _row(opcode_t::span_make_mutable, 3, 9, 0, INNERS << 8), RETURN}, 5, false, rule_t::element_writable, 3},
        {"the array copied under a read span of a written outer's inners", {_outer_written(8), _array_of(9, 8), _row(opcode_t::span_make, 3, 9, 0, INNERS << 8), OUTER_COPIED, RETURN}, 5, false, rule_t::element_pinned, 3},
    };
    _callees_t<PYCO_SCRIPT_COUNT_OF(DEEP_CALLEES)> callees = {};
    _callees_of(DEEP_CALLEES, &callees);
    for (const _deep_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(DEEP_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? DEEP_PROLOGUE[at] : row.code[at - FIRST];
        }
        callees.functions[0] = _function("caller", {}, {}, {DEEP_SLOTS, PYCO_SCRIPT_COUNT_OF(DEEP_SLOTS)}, 64, code, FIRST + row.count, 2);
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = FIRST + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, callees.functions, PYCO_SCRIPT_COUNT_OF(callees.functions), &DEEP_MEMORY, expected));
    }
}

namespace
{
    // The records of a reference within an optional (AQ629): 0 point {int32, int32}, 1 []point, 2 bag {[]point at 0,
    // int32 at 8}, 3 ?bag (its presence at 16), 4 shelf {?bag at 0, point at 24, int32 at 32}, 5 []shelf, 6
    // span[point].
    constexpr uint32_t BAG = 2;
    constexpr uint32_t BAG_OPTIONAL = 3;
    constexpr uint32_t SHELF = 4;
    constexpr uint32_t SHELVES = 5;
    constexpr uint32_t SPOT_SPAN = 6;
    const uint32_t BAG_FIELDS[] = {bytecode::RECORD_BASE + SPOTS, static_cast<uint32_t>(type_t::int32)};
    const uint32_t BAG_PAYLOAD[] = {bytecode::RECORD_BASE + BAG};
    const uint32_t SHELF_FIELDS[] = {bytecode::RECORD_BASE + BAG_OPTIONAL, bytecode::RECORD_BASE + SPOT, static_cast<uint32_t>(type_t::int32)};
    const uint32_t SHELF_ELEMENT[] = {bytecode::RECORD_BASE + SHELF};
    const hand_record_t SHELF_RECORDS[] = {{{POINT_FIELDS, 2}},
                                           {{SPOT_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{BAG_FIELDS, 2}},
                                           {{BAG_PAYLOAD, 1}, bytecode::record_kind_t::optional},
                                           {{SHELF_FIELDS, 3}},
                                           {{SHELF_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{SPOT_ELEMENT, 1}, bytecode::record_kind_t::span}};
    const hand_memory_t SHELF_MEMORY = {{SHELF_RECORDS, 7}, {}, {}, {}, {}, {}};

    // The caller's slots: `xs` and `ys`, two []shelf, named by r0 and r1, and a span[point] by r2; r6 is index 0.
    const bytecode::slot_t SHELF_SLOTS[] = {{slot_kind_t::memory, SHELVES, 0}, {slot_kind_t::memory, SHELVES, 8}, {slot_kind_t::memory, SPOT_SPAN, 16}};
    const instruction_t SHELF_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0), _row(opcode_t::zero, 0, 0, 0, SHELVES << 8), _row(opcode_t::address_of, 1, 0, 0, 8),
                                            _row(opcode_t::zero, 1, 0, 0, SHELVES << 8), _row(opcode_t::address_of, 2, 0, 0, 16), _row(opcode_t::load_immediate, 6, INT32, 0, 0)};
} // namespace

void a_reference_within_an_optional_pins_as_it_was_reached(test::context_t *context)
{
    // AQ629: a reference to what an optional holds is read-only, though a `mutable` member called through it writes
    // (AQ619). What it pins, and what is bound through it pins, is by how its optional was reached: from an element
    // bound for writing, that element's array is one holder's and may not be copied while the reference lives, and a
    // further binding for writing is allowed; from one bound for reading, the reverse. The rows of each: `xs[0]`
    // bound, r8, its optional's bag, r10, and the bag's points, r11.
    using bytecode::rule_t;
    constexpr instruction_t WRITTEN = {.opcode = opcode_t::array_element_mutable, .a = 8, .b = 0, .c = 6, .d = 0, .word = SHELF << 8};
    constexpr instruction_t READ = {.opcode = opcode_t::array_element, .a = 8, .b = 0, .c = 6, .d = 0, .word = SHELF << 8};
    constexpr instruction_t WRITTEN_AGAIN = {.opcode = opcode_t::array_element_mutable, .a = 13, .b = 0, .c = 6, .d = 0, .word = SHELF << 8};
    constexpr instruction_t SPANNED = {.opcode = opcode_t::span_make, .a = 2, .b = 11, .c = 0, .d = 0, .word = SPOTS << 8};
    const instruction_t COPIED = _row(opcode_t::copy, 1, 0, 0, SHELVES << 8); // ys = xs
    const instruction_t SHELF_NUMBER = {.opcode = opcode_t::load_through, .a = 19, .b = 13, .c = INT32, .d = 0, .word = 32};
    const instruction_t BAG_NUMBER = {.opcode = opcode_t::load_through, .a = 19, .b = 10, .c = INT32, .d = 0, .word = 8};
    const _deep_row_t ROWS[] = {
        // The bag itself (`_pin_of`).
        {"the array copied under a bag reached for writing", {WRITTEN, _array_of(9, 8), _array_of(10, 9), COPIED, BAG_NUMBER, RETURN}, 6, false, rule_t::element_pinned, 3},
        {"the array copied under a bag read", {READ, _array_of(9, 8), _array_of(10, 9), COPIED, BAG_NUMBER, RETURN}, 6, true, {}, 0},
        {"the array bound for writing again under a bag reached for writing", {WRITTEN, _array_of(9, 8), _array_of(10, 9), WRITTEN_AGAIN, BAG_NUMBER, SHELF_NUMBER, RETURN}, 7, true, {}, 0},
        {"the array bound for writing under a bag read", {READ, _array_of(9, 8), _array_of(10, 9), WRITTEN_AGAIN, BAG_NUMBER, SHELF_NUMBER, RETURN}, 7, false, rule_t::element_writable, 3},
        // An element of the bag's points, bound for reading (`_element_target`).
        {"the array copied under a point of the bag's",
         {WRITTEN, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), _element_read(12, 11, SPOT), COPIED, _number_of(12), RETURN},
         8,
         false,
         rule_t::element_pinned,
         5},
        {"the array copied under a point of a bag read", {READ, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), _element_read(12, 11, SPOT), COPIED, _number_of(12), RETURN}, 8, true, {}, 0},
        {"the array bound for writing again under a point of the bag's",
         {WRITTEN, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), _element_read(12, 11, SPOT), WRITTEN_AGAIN, _number_of(12), SHELF_NUMBER, RETURN},
         9,
         true,
         {},
         0},
        {"the array bound for writing under a point of a bag read",
         {READ, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), _element_read(12, 11, SPOT), WRITTEN_AGAIN, _number_of(12), SHELF_NUMBER, RETURN},
         9,
         false,
         rule_t::element_writable,
         5},
        // A span of the bag's points, bound for reading and given to `spanned`.
        {"the array copied under a span of the bag's points",
         {WRITTEN, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), SPANNED, COPIED, _give(0, 2), _called(1, 1), RETURN},
         9,
         false,
         rule_t::element_pinned,
         5},
        {"the array copied under a span of a read bag's points", {READ, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), SPANNED, COPIED, _give(0, 2), _called(1, 1), RETURN}, 9, true, {}, 0},
        {"the array bound for writing again under a span of the bag's points",
         {WRITTEN, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), SPANNED, WRITTEN_AGAIN, _give(0, 2), _called(1, 1), SHELF_NUMBER, RETURN},
         10,
         true,
         {},
         0},
        {"the array bound for writing under a span of a read bag's points",
         {READ, _array_of(9, 8), _array_of(10, 9), _array_of(11, 10), SPANNED, WRITTEN_AGAIN, _give(0, 2), _called(1, 1), SHELF_NUMBER, RETURN},
         10,
         false,
         rule_t::element_writable,
         5},
    };
    const _apart_callee_t SHELF_CALLEES[] = {{"spanned", {SPOT_SPAN, 0}, {false, false}, 1}};
    _callees_t<PYCO_SCRIPT_COUNT_OF(SHELF_CALLEES)> callees = {};
    _callees_of(SHELF_CALLEES, &callees);
    for (const _deep_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(SHELF_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? SHELF_PROLOGUE[at] : row.code[at - FIRST];
        }
        callees.functions[0] = _function("caller", {}, {}, {SHELF_SLOTS, PYCO_SCRIPT_COUNT_OF(SHELF_SLOTS)}, 32, code, FIRST + row.count, 2);
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = FIRST + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, callees.functions, PYCO_SCRIPT_COUNT_OF(callees.functions), &SHELF_MEMORY, expected));
    }
}

namespace
{
    // The records and slots of an optional's value bound for writing (006/05, AQ626): 0 point, 1 []point, 2 bag, 3 the
    // payload that holds a bag, 4 ?bag (its presence at 16), 5 shelf {?bag at 0, point at 24, int32 at 32}, 6 []shelf,
    // 7 a payload of an int32, 8 ?int. The prologue's two arrays, then a ?bag, r3, and a ?int, r4, both absent.
    constexpr uint32_t HOLD = 4;
    constexpr uint32_t RACK = 5;
    constexpr uint32_t RACKS = 6;
    constexpr uint32_t NUMBER_OPTIONAL = 8;
    const uint32_t HOLD_PAYLOAD[] = {bytecode::RECORD_BASE + 3};
    const uint32_t RACK_FIELDS[] = {bytecode::RECORD_BASE + HOLD, bytecode::RECORD_BASE + SPOT, static_cast<uint32_t>(type_t::int32)};
    const uint32_t RACK_ELEMENT[] = {bytecode::RECORD_BASE + RACK};
    const uint32_t NUMBER_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t NUMBER_PAYLOAD[] = {bytecode::RECORD_BASE + 7};
    const hand_record_t TAKEN_RECORDS[] = {{{POINT_FIELDS, 2}},
                                           {{SPOT_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{BAG_FIELDS, 2}},
                                           {{BAG_PAYLOAD, 1}},
                                           {{HOLD_PAYLOAD, 1}, bytecode::record_kind_t::optional},
                                           {{RACK_FIELDS, 3}},
                                           {{RACK_ELEMENT, 1}, bytecode::record_kind_t::array},
                                           {{NUMBER_FIELDS, 1}},
                                           {{NUMBER_PAYLOAD, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t TAKEN_MEMORY = {{TAKEN_RECORDS, 9}, {}, {}, {}, {}, {}};
    const bytecode::slot_t TAKEN_SLOTS[] = {{slot_kind_t::memory, RACKS, 0}, {slot_kind_t::memory, RACKS, 8}, {slot_kind_t::memory, HOLD, 16}, {slot_kind_t::memory, NUMBER_OPTIONAL, 40}};
    const instruction_t TAKEN_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0), _row(opcode_t::zero, 0, 0, 0, RACKS << 8), _row(opcode_t::address_of, 1, 0, 0, 8), _row(opcode_t::zero, 1, 0, 0, RACKS << 8),
                                            _row(opcode_t::address_of, 3, 0, 0, 16), _row(opcode_t::zero, 3, 0, 0, HOLD << 8), _row(opcode_t::address_of, 4, 0, 0, 40),
                                            _row(opcode_t::zero, 4, 0, 0, NUMBER_OPTIONAL << 8), _row(opcode_t::load_immediate, 6, INT32, 0, 0)};
    constexpr uint32_t BAG_WRITTEN = 1;            // (&mutable bag)
    constexpr uint32_t BAG_READ_FIRST = 2;         // (&bag, &mutable bag)
    constexpr uint32_t BAGS_WRITTEN = 3;           // (&mutable bag, &mutable bag)
    constexpr uint32_t OPTIONAL_READ_FIRST = 4;    // (&?bag, &mutable bag)
    constexpr uint32_t OPTIONAL_WRITTEN_FIRST = 5; // (&mutable ?bag, &mutable bag)
    constexpr uint32_t ARRAY_READ_FIRST = 6;       // (&[]shelf, &mutable bag)

    const _apart_callee_t TAKEN_CALLEES[] = {{"bag_written", {BAG, 0}, {true, false}, 1},
                                             {"bag_read_first", {BAG, BAG}, {false, true}, 2},
                                             {"bags_written", {BAG, BAG}, {true, true}, 2},
                                             {"optional_read_first", {HOLD, BAG}, {false, true}, 2},
                                             {"optional_written_first", {HOLD, BAG}, {true, true}, 2},
                                             {"array_read_first", {RACKS, BAG}, {false, true}, 2}};

    // The value of the ?bag that register `from` refers to, bound for writing.
    constexpr instruction_t _value_of(uint8_t to, uint8_t from, uint32_t record = HOLD)
    {
        return {.opcode = opcode_t::optional_value_mutable, .a = to, .b = from, .c = 0, .d = 0, .word = record << 8};
    }

    constexpr instruction_t _bag_number(uint8_t from)
    {
        return {.opcode = opcode_t::load_through, .a = 19, .b = from, .c = INT32, .d = 0, .word = 8};
    }
} // namespace

void an_optionals_value_is_bound_for_writing_alone(test::context_t *context)
{
    // `optional_value_mutable` (006/05, AQ626), by hand: its optional's reference is mutable and of the record it
    // names, one whose value is a record's; what it binds pins the optional and what the optional is in, as an
    // element's reference pins its array; and in a call it overlaps every other reference into the optional, one made
    // by plain fields before it or after, whose root is the slot's and not the value's.
    using bytecode::rule_t;
    constexpr instruction_t WRITTEN = {.opcode = opcode_t::array_element_mutable, .a = 8, .b = 0, .c = 6, .d = 0, .word = RACK << 8};
    constexpr instruction_t READ = {.opcode = opcode_t::array_element, .a = 8, .b = 0, .c = 6, .d = 0, .word = RACK << 8};
    constexpr instruction_t WRITTEN_AGAIN = {.opcode = opcode_t::array_element_mutable, .a = 13, .b = 0, .c = 6, .d = 0, .word = RACK << 8};
    const instruction_t ZEROED = _row(opcode_t::zero, 3, 0, 0, HOLD << 8);
    const instruction_t COPIED = _row(opcode_t::copy, 1, 0, 0, RACKS << 8); // ys = xs
    const instruction_t RACK_NUMBER = {.opcode = opcode_t::load_through, .a = 19, .b = 13, .c = INT32, .d = 0, .word = 32};
    const _deep_row_t ROWS[] = {
        {"a value bound and given", {_value_of(8, 3), _give(0, 8), _called(BAG_WRITTEN, 1), RETURN}, 4, true, {}, 0},
        // What the row takes.
        {"another record's name", {_value_of(8, 3, RACK), RETURN}, 2, false, rule_t::record_index, 0},
        {"a record past the program's", {_value_of(8, 3, 9), RETURN}, 2, false, rule_t::record_index, 0},
        {"an optional of a scalar", {_value_of(8, 4, NUMBER_OPTIONAL), RETURN}, 2, false, rule_t::record_index, 0},
        {"an optional of another record", {_value_of(8, 4), RETURN}, 2, false, rule_t::reference_record, 0},
        {"an array for the optional", {_value_of(8, 0), RETURN}, 2, false, rule_t::reference_record, 0},
        {"an optional in a read element", {READ, _array_of(9, 8), _value_of(10, 9), RETURN}, 4, false, rule_t::reference_mutable, 2},
        {"an optional in a written element", {WRITTEN, _array_of(9, 8), _value_of(10, 9), _bag_number(10), RETURN}, 5, true, {}, 0},
        // What it pins.
        {"the optional zeroed under its value", {_value_of(8, 3), ZEROED, _bag_number(8), RETURN}, 4, false, rule_t::element_pinned, 1},
        {"the optional zeroed once its value is done with", {_value_of(8, 3), _bag_number(8), ZEROED, RETURN}, 4, true, {}, 0},
        {"another optional zeroed under a value", {WRITTEN, _array_of(9, 8), _value_of(10, 9), ZEROED, _bag_number(10), RETURN}, 6, true, {}, 0},
        {"the array copied under an element's optional's value", {WRITTEN, _array_of(9, 8), _value_of(10, 9), COPIED, _bag_number(10), RETURN}, 6, false, rule_t::element_pinned, 3},
        {"the element's array bound again beside it", {WRITTEN, _array_of(9, 8), _value_of(10, 9), WRITTEN_AGAIN, _bag_number(10), RACK_NUMBER, RETURN}, 7, true, {}, 0},
        // What it meets in a call.
        {"a bag read by plain fields made before it", {_array_of(9, 3), _array_of(10, 9), _value_of(8, 3), _give(0, 10), _give(1, 8), _called(BAG_READ_FIRST), RETURN}, 7, false, rule_t::element_pinned, 5},
        {"a bag read by plain fields made after it", {_value_of(8, 3), _array_of(9, 3), _array_of(10, 9), _give(0, 10), _give(1, 8), _called(BAG_READ_FIRST), RETURN}, 7, false, rule_t::element_pinned, 5},
        {"the value bound twice", {_value_of(8, 3), _value_of(9, 3), _give(0, 8), _give(1, 9), _called(BAGS_WRITTEN), RETURN}, 6, false, rule_t::argument_overlap, 4},
        {"the optional it is in, read", {_value_of(8, 3), _give(0, 3), _give(1, 8), _called(OPTIONAL_READ_FIRST), RETURN}, 5, false, rule_t::element_pinned, 3},
        {"the optional it is in, written", {_value_of(8, 3), _give(0, 3), _give(1, 8), _called(OPTIONAL_WRITTEN_FIRST), RETURN}, 5, false, rule_t::element_pinned, 3},
        {"the array it is in, read", {WRITTEN, _array_of(9, 8), _value_of(10, 9), _give(0, 0), _give(1, 10), _called(ARRAY_READ_FIRST), RETURN}, 7, false, rule_t::element_pinned, 5},
        {"another optional's value", {WRITTEN, _array_of(9, 8), _value_of(10, 9), _value_of(11, 3), _give(0, 10), _give(1, 11), _called(BAGS_WRITTEN), RETURN}, 8, true, {}, 0},
    };
    _callees_t<PYCO_SCRIPT_COUNT_OF(TAKEN_CALLEES)> callees = {};
    _callees_of(TAKEN_CALLEES, &callees);
    for (const _deep_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(TAKEN_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? TAKEN_PROLOGUE[at] : row.code[at - FIRST];
        }
        callees.functions[0] = _function("caller", {}, {}, {TAKEN_SLOTS, PYCO_SCRIPT_COUNT_OF(TAKEN_SLOTS)}, 48, code, FIRST + row.count, 3);
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = FIRST + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, callees.functions, PYCO_SCRIPT_COUNT_OF(callees.functions), &TAKEN_MEMORY, expected));
    }
    // The value's row reads its optional's slot, so one written nowhere before it is refused at the row: a ?point's,
    // which counts nothing, so its frame does not zero it. 0 point, 1 the payload that holds it, 2 ?point.
    const uint32_t SPOT_PAYLOAD[] = {bytecode::RECORD_BASE + SPOT};
    const uint32_t SPOT_OPTIONAL[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t SPOT_RECORDS[] = {{{POINT_FIELDS, 2}}, {{SPOT_PAYLOAD, 1}}, {{SPOT_OPTIONAL, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t SPOT_MEMORY = {{SPOT_RECORDS, 3}, {}, {}, {}, {}, {}};
    const bytecode::slot_t SPOT_SLOT[] = {{slot_kind_t::memory, 2, 0}};
    for (uint32_t written = 0; written < 2; written++)
    {
        const instruction_t CODE[] = {_row(opcode_t::address_of, 3, 0, 0, 0), written == 1 ? _row(opcode_t::zero, 3, 0, 0, 2u << 8) : _row(opcode_t::address_of, 4, 0, 0, 0), _value_of(8, 3, 2), RETURN};
        const hand_function_t caller = _function("caller", {}, {}, {SPOT_SLOT, 1}, 12, CODE, PYCO_SCRIPT_COUNT_OF(CODE), 0);
        PYCO_SCRIPT_CHECK(context, _held(context, written == 1 ? "the value of an optional written" : "the value of an optional not written yet", &caller, 1, &SPOT_MEMORY, {.accepted = written == 1, .rule = rule_t::slot_unwritten, .function = 0, .row = 2}));
    }
}

namespace
{
    // A member call's receiver among its arguments: 0 point, 1 an interface of two `mutable` members, `(&mutable` 1`)`
    // and `(&mutable []`1`)`, 2 []1, 3 holder {1 at 0, []1 at 16}, 4 []holder.
    constexpr uint32_t HELD = 1;
    constexpr uint32_t HELD_ARRAY = 2;
    constexpr uint32_t HOLDER = 3;
    constexpr uint32_t HOLDERS = 4;
    const uint32_t HELD_MEMBERS[] = {0 | bytecode::MEMBER_MUTABLE, 1 | bytecode::MEMBER_MUTABLE};
    const uint32_t HELD_ELEMENT[] = {bytecode::RECORD_BASE + HELD};
    const uint32_t HOLDER_FIELDS[] = {bytecode::RECORD_BASE + HELD, bytecode::RECORD_BASE + HELD_ARRAY};
    const uint32_t HOLDER_ELEMENT[] = {bytecode::RECORD_BASE + HOLDER};
    const hand_record_t HELD_RECORDS[] = {{{POINT_FIELDS, 2}},
                                          {{HELD_MEMBERS, 2}, bytecode::record_kind_t::interface, 0},
                                          {{HELD_ELEMENT, 1}, bytecode::record_kind_t::array},
                                          {{HOLDER_FIELDS, 2}},
                                          {{HOLDER_ELEMENT, 1}, bytecode::record_kind_t::array}};
    const bytecode::slot_t HELD_PARAMETER[] = {{slot_kind_t::parameter, HELD, 0}};
    const bytecode::slot_t HELD_ARRAY_PARAMETER[] = {{slot_kind_t::parameter, HELD_ARRAY, 0}};
    const bytecode::signature_t HELD_SIGNATURES[] = {{.parameters = {ONE_ADDRESS, 1}, .modes = {MUTABLE_MODE, 1}, .results = {}, .write_back_count = 0, .slots = {HELD_PARAMETER, 1}},
                                                     {.parameters = {ONE_ADDRESS, 1}, .modes = {MUTABLE_MODE, 1}, .results = {}, .write_back_count = 0, .slots = {HELD_ARRAY_PARAMETER, 1}}};
    const uint32_t HELD_TABLE[] = {1, 2};
    const hand_method_table_t HELD_TABLES[] = {{.record = HELD, .held = bytecode::RECORD_BASE + PLACE, .functions = {HELD_TABLE, 2}}};
    const hand_memory_t HELD_MEMORY = {.records = {HELD_RECORDS, 5}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {HELD_SIGNATURES, 2}, .method_tables = {HELD_TABLES, 1}};
    const _apart_callee_t HELD_CALLEES[] = {{"mixed", {PLACE, HELD}, {true, true}, 2}, {"taken", {PLACE, HELD_ARRAY}, {true, true}, 2}};

    // `xs` and `ys`, two []holder, r0 and r1, r6 index 0; the two holders bound for writing, r8 and r12.
    const bytecode::slot_t HOLDER_SLOTS[] = {{slot_kind_t::memory, HOLDERS, 0}, {slot_kind_t::memory, HOLDERS, 8}};
    const instruction_t HOLDER_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0),
                                             _row(opcode_t::zero, 0, 0, 0, HOLDERS << 8),
                                             _row(opcode_t::address_of, 1, 0, 0, 8),
                                             _row(opcode_t::zero, 1, 0, 0, HOLDERS << 8),
                                             _row(opcode_t::load_immediate, 6, INT32, 0, 0)};

    constexpr instruction_t _holder(uint8_t to, uint8_t of)
    {
        return {.opcode = opcode_t::array_element_mutable, .a = to, .b = of, .c = 6, .d = 0, .word = HOLDER << 8};
    }

    constexpr instruction_t _part(uint8_t to, uint8_t from, uint32_t offset)
    {
        return {.opcode = opcode_t::address_field, .a = to, .b = from, .c = 0, .d = 0, .word = offset};
    }

    // Member `member` of the interface slot `receiver` names, its signature's index its own (R6's second word).
    constexpr instruction_t _member_of(uint8_t receiver, uint32_t member)
    {
        return {.opcode = opcode_t::member_call_mutable, .a = 20, .b = 2, .c = 0, .d = receiver, .word = member << 16 | member << 8};
    }
} // namespace

void a_members_receiver_is_apart_from_its_arguments(test::context_t *context)
{
    // The auditor's b: a `mutable` member makes its receiver's block its own, so its interface slot is a place written
    // among the arguments', and its array is held as theirs are.
    using bytecode::rule_t;
    const _deep_row_t ROWS[] = {
        {"a receiver and itself by another binding", {_holder(8, 0), _part(9, 8, 0), _holder(12, 0), _part(13, 12, 0), _give(1, 13), _member_of(9, 0), RETURN}, 7, false, rule_t::argument_overlap, 5},
        {"a receiver and another array's", {_holder(8, 0), _part(9, 8, 0), _holder(12, 1), _part(13, 12, 0), _give(1, 13), _member_of(9, 0), RETURN}, 7, true, {}, 0},
        {"a receiver and an element of its holder's array",
         {_holder(8, 0), _part(9, 8, 0), _part(10, 8, 16), _element_written(11, 10, HELD), _give(1, 11), _member_of(9, 0), RETURN},
         7,
         true,
         {},
         0},
        {"an element of the holder's array and the holder's own", {_holder(8, 0), _part(9, 8, 0), _part(10, 8, 16), _element_written(11, 10, HELD), _give(1, 9), _member_of(11, 0), RETURN}, 7, true, {}, 0},
        {"a receiver and its holder's array", {_holder(8, 0), _part(9, 8, 0), _part(10, 8, 16), _give(1, 10), _member_of(9, 1), RETURN}, 6, true, {}, 0},
        {"an element and the array it is in", {_holder(8, 0), _part(10, 8, 16), _element_written(11, 10, HELD), _give(1, 10), _member_of(11, 1), RETURN}, 6, false, rule_t::element_pinned, 4},
    };
    _callees_t<PYCO_SCRIPT_COUNT_OF(HELD_CALLEES)> callees = {};
    _callees_of(HELD_CALLEES, &callees);
    for (const _deep_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(HOLDER_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? HOLDER_PROLOGUE[at] : row.code[at - FIRST];
        }
        callees.functions[0] = _function("caller", {}, {}, {HOLDER_SLOTS, 2}, 16, code, FIRST + row.count, 2);
        const _expected_t expected = {.accepted = row.accepted, .rule = row.rule, .function = 0, .row = FIRST + row.row};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, callees.functions, PYCO_SCRIPT_COUNT_OF(callees.functions), &HELD_MEMORY, expected));
    }
}

namespace
{
    // The evaluator's own rows (06 R43.3): two cells and a [2]cell of the frame's, r0 to r2, zeroed, and two
    // span[cell], r3 and r4; r6 is index 0 and r7 index 1.
    const bytecode::slot_t RUN_SLOTS[] = {{slot_kind_t::memory, CELL, 0}, {slot_kind_t::memory, CELL, 16}, {slot_kind_t::memory, CELL_PAIR, 32}, {slot_kind_t::memory, CELL_SPAN, 64}, {slot_kind_t::memory, CELL_SPAN, 80}};
    const instruction_t RUN_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0),   _row(opcode_t::zero, 0, 0, 0, CELL << 8), _row(opcode_t::address_of, 1, 0, 0, 16),      _row(opcode_t::zero, 1, 0, 0, CELL << 8),
                                          _row(opcode_t::address_of, 2, 0, 0, 32),  _row(opcode_t::zero, 2, 0, 0, CELL_PAIR << 8), _row(opcode_t::address_of, 3, 0, 0, 64), _row(opcode_t::address_of, 4, 0, 0, 80),
                                          _row(opcode_t::load_immediate, 6, INT32, 0, 0), _row(opcode_t::load_immediate, 7, INT32, 0, 1)};
    constexpr uint32_t CELLS_WRITTEN = 1;     // (&mutable cell, &mutable cell)
    constexpr uint32_t CELL_READ_FIRST = 2;   // (&cell, &mutable cell)
    constexpr uint32_t CELLS_READ = 3;        // (&cell, &cell)
    constexpr uint32_t PAIR_READ = 4;         // (&[2]cell, &mutable cell)
    constexpr uint32_t SPAN_AND_CELL = 5;     // (&mutable span[cell], &cell)
    constexpr uint32_t SPAN_AND_WRITTEN = 6;  // (&span[cell], &mutable cell)
    constexpr uint32_t SPANS_WRITTEN = 7;     // (&mutable span[cell], &mutable span[cell])
    constexpr uint32_t SPAN_AND_CELL_READ = 8; // (&span[cell], &cell)
    const _apart_callee_t RUN_CALLEES[] = {{"cells_written", {CELL, CELL}, {true, true}, 2},           {"cell_read_first", {CELL, CELL}, {false, true}, 2},        {"cells_read", {CELL, CELL}, {false, false}, 2},
                                           {"pair_read", {CELL_PAIR, CELL}, {false, true}, 2},         {"span_and_cell", {CELL_SPAN, CELL}, {true, false}, 2},     {"span_and_written", {CELL_SPAN, CELL}, {false, true}, 2},
                                           {"spans_written", {CELL_SPAN, CELL_SPAN}, {true, true}, 2}, {"span_and_cell_read", {CELL_SPAN, CELL}, {false, false}, 2}};

    // Element `index`, 6 or 7, of the frame's [2]cell; a span of the whole of it.
    constexpr instruction_t _pair_element(uint8_t to, uint8_t index)
    {
        return {.opcode = opcode_t::fixed_element_mutable, .a = to, .b = 2, .c = index, .d = 0, .word = CELL_PAIR << 8};
    }

    constexpr instruction_t _pair_span(uint8_t to, bool writable)
    {
        return {.opcode = writable ? opcode_t::span_make_mutable : opcode_t::span_make, .a = to, .b = 2, .c = 0, .d = 0, .word = CELL_PAIR << 8};
    }

    // The interface rows: two holders, r0 and r1, zeroed, and a point, r2, zeroed; the interface slot each holder
    // begins with, r8 and r9, made from the point.
    const bytecode::slot_t RUN_HOLDER_SLOTS[] = {{slot_kind_t::memory, HOLDER, 0}, {slot_kind_t::memory, HOLDER, 24}, {slot_kind_t::memory, PLACE, 48}};
    const instruction_t RUN_HOLDER_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0), _row(opcode_t::zero, 0, 0, 0, HOLDER << 8), _row(opcode_t::address_of, 1, 0, 0, 24), _row(opcode_t::zero, 1, 0, 0, HOLDER << 8),
                                                 _row(opcode_t::address_of, 2, 0, 0, 48), _row(opcode_t::zero, 2, 0, 0, PLACE << 8), _part(8, 0, 0), _row(opcode_t::interface_make, 8, 2, 0, 0), _part(9, 1, 0),
                                                 _row(opcode_t::interface_make, 9, 2, 0, 0)};

    // One program's function 0 run by the evaluator, unverified: run to its end, or stopped where memory's assumption
    // broke.
    bool _runs(test::context_t *context, const char *name, const hand_function_t *functions, uint32_t count, const hand_memory_t *memory, bool apart)
    {
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, functions, count, false, &program, memory))
        {
            printf("%s: not built\n", name);
            return false;
        }
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(&program, 0, {}, {.recursion_limit = 64, .step_budget = 10000}, &outcome);
        bool held = apart ? ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.trap == bytecode::trap_t::none
                          : ran == evaluator::ran_t::malformed && outcome.broken == evaluator::assumption_t::memory;
        if (!held)
        {
            core::string_view_t broken = evaluator::assumption_name(outcome.broken);
            printf("the evaluator on %s: ran %u, broke %.*s\n", name, static_cast<uint32_t>(ran), static_cast<int>(broken.length), broken.data);
        }
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
        return held;
    }
} // namespace

void the_evaluator_holds_a_calls_arguments_apart(test::context_t *context)
{
    // The oracle's own word on R43.3, which the fuzz's accepted mutants run under (AQ623): a call whose arguments share
    // a byte one of them writes breaks memory's assumption, a span's view and a member call's interface slot among
    // them. It asks the bytes, so two elements of one array are apart where their indexes are, which no rule takes.
    struct _run_row_t
    {
        const char *name;
        instruction_t code[8];
        uint32_t count;
        bool apart;
    };
    const _run_row_t ROWS[] = {
        {"two cells written", {_give(0, 0), _give(1, 1), _called(CELLS_WRITTEN), RETURN}, 4, true},
        {"one cell written twice", {_give(0, 0), _give(1, 0), _called(CELLS_WRITTEN), RETURN}, 4, false},
        {"one cell read and written", {_give(0, 1), _give(1, 1), _called(CELL_READ_FIRST), RETURN}, 4, false},
        {"one cell read twice", {_give(0, 0), _give(1, 0), _called(CELLS_READ), RETURN}, 4, true},
        {"two elements", {_pair_element(8, 6), _pair_element(9, 7), _give(0, 8), _give(1, 9), _called(CELLS_WRITTEN), RETURN}, 6, true},
        {"one element twice", {_pair_element(8, 7), _pair_element(9, 7), _give(0, 8), _give(1, 9), _called(CELLS_WRITTEN), RETURN}, 6, false},
        {"an array and its last element", {_pair_element(9, 7), _give(0, 2), _give(1, 9), _called(PAIR_READ), RETURN}, 5, false},
        {"an array and a cell beside it", {_give(0, 2), _give(1, 1), _called(PAIR_READ), RETURN}, 4, true},
        {"a writable span and an element it views", {_pair_span(3, true), _pair_element(9, 7), _give(0, 3), _give(1, 9), _called(SPAN_AND_CELL), RETURN}, 6, false},
        {"a read span and an element written", {_pair_span(3, false), _pair_element(9, 7), _give(0, 3), _give(1, 9), _called(SPAN_AND_WRITTEN), RETURN}, 6, false},
        {"a read span and an element read", {_pair_span(3, false), _pair_element(9, 7), _give(0, 3), _give(1, 9), _called(SPAN_AND_CELL_READ), RETURN}, 6, true},
        {"a writable span and another cell", {_pair_span(3, true), _give(0, 3), _give(1, 1), _called(SPAN_AND_CELL), RETURN}, 5, true},
        {"two writable spans of one array", {_pair_span(3, true), _pair_span(4, true), _give(0, 3), _give(1, 4), _called(SPANS_WRITTEN), RETURN}, 6, false},
    };
    _callees_t<PYCO_SCRIPT_COUNT_OF(RUN_CALLEES)> callees = {};
    _callees_of(RUN_CALLEES, &callees);
    for (const _run_row_t &row : ROWS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(RUN_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? RUN_PROLOGUE[at] : row.code[at - FIRST];
        }
        callees.functions[0] = _function("caller", {}, {}, {RUN_SLOTS, PYCO_SCRIPT_COUNT_OF(RUN_SLOTS)}, 96, code, FIRST + row.count, 3);
        PYCO_SCRIPT_CHECK(context, _runs(context, row.name, callees.functions, PYCO_SCRIPT_COUNT_OF(callees.functions), &CELL_MEMORY, row.apart));
    }
    const _run_row_t MEMBERS[] = {
        {"a receiver's slot and another's", {_give(1, 9), _member_of(8, 0), RETURN}, 3, true},
        {"a receiver's slot and itself", {_give(1, 8), _member_of(8, 0), RETURN}, 3, false},
    };
    _callees_t<PYCO_SCRIPT_COUNT_OF(HELD_CALLEES)> members = {};
    _callees_of(HELD_CALLEES, &members);
    for (const _run_row_t &row : MEMBERS)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(RUN_HOLDER_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? RUN_HOLDER_PROLOGUE[at] : row.code[at - FIRST];
        }
        members.functions[0] = _function("caller", {}, {}, {RUN_HOLDER_SLOTS, 3}, 56, code, FIRST + row.count, 2);
        PYCO_SCRIPT_CHECK(context, _runs(context, row.name, members.functions, PYCO_SCRIPT_COUNT_OF(members.functions), &HELD_MEMORY, row.apart));
    }
    // An optional's value bound for writing (006/05, AQ626): there at every use of the reference, so an optional
    // written over since breaks memory's assumption, and so does a call that is given it and what it is in.
    const _run_row_t VALUES[] = {
        {"a bag bound in its optional", {_value_of(8, 0), _give(0, 8), _called(BAG_WRITTEN, 1), RETURN}, 4, true},
        {"its optional zeroed since", {_value_of(8, 0), _row(opcode_t::zero, 0, 0, 0, HOLD << 8), _bag_number(8), RETURN}, 4, false},
        {"a bag and itself by plain fields", {_value_of(8, 0), _array_of(9, 0), _array_of(10, 9), _give(0, 10), _give(1, 8), _called(BAG_READ_FIRST), RETURN}, 7, false},
        {"a bag and its optional", {_value_of(8, 0), _give(0, 0), _give(1, 8), _called(OPTIONAL_READ_FIRST), RETURN}, 5, false},
    };
    const bytecode::slot_t VALUE_SLOTS[] = {{slot_kind_t::memory, HOLD, 0}, {slot_kind_t::memory, 3, 24}};
    const instruction_t VALUE_PROLOGUE[] = {_row(opcode_t::address_of, 0, 0, 0, 0), _row(opcode_t::zero, 0, 0, 0, HOLD << 8), _row(opcode_t::address_of, 1, 0, 0, 24), _row(opcode_t::zero, 1, 0, 0, 3 << 8),
                                            _row(opcode_t::make_case, 0, 1, 0, 3 << 8)};
    _callees_t<PYCO_SCRIPT_COUNT_OF(TAKEN_CALLEES)> values = {};
    _callees_of(TAKEN_CALLEES, &values);
    for (const _run_row_t &row : VALUES)
    {
        constexpr uint32_t FIRST = PYCO_SCRIPT_COUNT_OF(VALUE_PROLOGUE);
        instruction_t code[FIRST + PYCO_SCRIPT_COUNT_OF(row.code)] = {};
        for (uint32_t at = 0; at < FIRST + row.count; at++)
        {
            code[at] = at < FIRST ? VALUE_PROLOGUE[at] : row.code[at - FIRST];
        }
        values.functions[0] = _function("caller", {}, {}, {VALUE_SLOTS, 2}, 40, code, FIRST + row.count, 2);
        PYCO_SCRIPT_CHECK(context, _runs(context, row.name, values.functions, PYCO_SCRIPT_COUNT_OF(values.functions), &TAKEN_MEMORY, row.apart));
    }
}
