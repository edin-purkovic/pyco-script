// tests/bytecode/interface_tests.cpp - interface values below the checker (plans/006-abstraction 02 R1 to R6): each
// case a hand-built program on one set of records and method tables, verified with the pins' audit on, refused by its
// rule at its row or accepted and run by the evaluator to its result or its trap.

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
    // The records: 0 point { int32, int32 }; 1 an interface of two members, `sum :: function() int32` (signature 0)
    // and `grow :: mutable function(int32)` (signature 1); 2 a wrapper { int32 }, the receiver's record of a held
    // int32 (R5).
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t MEMBERS[] = {0, 1 | bytecode::MEMBER_MUTABLE};
    const uint32_t WRAPPER_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t RECORDS[] = {{{POINT_FIELDS, 2}}, {{MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}}};
    const type_t ONE_INT[] = {type_t::int32};
    const type_t ONE_ADDRESS[] = {type_t::address};
    const type_t ADDRESS_AND_INT[] = {type_t::address, type_t::int32};
    const bytecode::parameter_mode_t VALUE[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t READ[] = {bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t MUTABLE_AND_VALUE[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t MUTABLE[] = {bytecode::parameter_mode_t::mutable_reference};
    const type_t TWO_ADDRESSES[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t TWO_READS[] = {bytecode::parameter_mode_t::reference, bytecode::parameter_mode_t::reference};
    const bytecode::signature_t SIGNATURES[] = {{.parameters = {}, .modes = {}, .results = {ONE_INT, 1}, .write_back_count = 0, .slots = {}},
                                                {.parameters = {ONE_INT, 1}, .modes = {VALUE, 1}, .results = {}, .write_back_count = 0, .slots = {}}};
    // The tables: 0 point's, sum (1) and grow (2); 1 a held int32's, sum_wrapped (3) and grow_wrapped (4).
    const uint32_t POINT_TABLE[] = {1, 2};
    const uint32_t INT_TABLE[] = {3, 4};
    const hand_method_table_t TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {POINT_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t MEMORY = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    // The same, point's table naming grow for sum: `method_table_function`, at no function's place.
    const uint32_t SWAPPED_TABLE[] = {2, 1};
    const hand_method_table_t SWAPPED_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {SWAPPED_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t SWAPPED = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {SWAPPED_TABLES, 2}};
    // The same, the interface's second member naming signature 5, which the block has none of: `record_member`.
    const uint32_t PAST_MEMBERS[] = {0, 5 | bytecode::MEMBER_MUTABLE};
    const hand_record_t PAST_RECORDS[] = {{{POINT_FIELDS, 2}}, {{PAST_MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}}};
    const hand_memory_t PAST = {.records = {PAST_RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    // The same, a table for a held interface: `method_table`, a type no interface value may hold.
    const hand_method_table_t HELD_INTERFACE_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 1, .functions = {POINT_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t HELD_INTERFACE = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {HELD_INTERFACE_TABLES, 2}};
    // The same, a table whose interface is the point's record, no interface's: `method_table`.
    const hand_method_table_t NO_INTERFACE_TABLES[] = {{.record = 0, .held = bytecode::RECORD_BASE + 0, .functions = {POINT_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t NO_INTERFACE = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {NO_INTERFACE_TABLES, 2}};
    // The same, point's sum entry sum_mutable (5), which takes its receiver by `&mutable` where sum is no `mutable`
    // member: `method_table_function`.
    const uint32_t OTHER_MODE_TABLE[] = {5, 2};
    const hand_method_table_t OTHER_MODE_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {OTHER_MODE_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t OTHER_MODE = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {OTHER_MODE_TABLES, 2}};
    // The same, point's sum entry sum_captured (7), a function that takes captures, its address one more parameter
    // and its captures slot one more slot (AQ422): `method_table_function`.
    const uint32_t CAPTURED_TABLE[] = {7, 2};
    const hand_method_table_t CAPTURED_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {CAPTURED_TABLE, 2}}, {.record = 1, .held = static_cast<uint32_t>(type_t::int32), .functions = {INT_TABLE, 2}}};
    const hand_memory_t CAPTURED = {.records = {RECORDS, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {CAPTURED_TABLES, 2}};

    constexpr instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
    }

    // A member call's second word above `d` (the ruling of 2026-11-23): the member, then the signature.
    constexpr uint32_t _member(uint32_t member, uint32_t signature)
    {
        return signature << 16 | member << 8;
    }

    // The members: sum(&point) the fields' sum; grow(&mutable point, int32) its x grown by the int32; and the held
    // int32's, through its wrapper.
    const bytecode::slot_t POINT_RECEIVER[] = {{slot_kind_t::parameter, 0, 0}};
    const bytecode::slot_t WRAPPER_RECEIVER[] = {{slot_kind_t::parameter, 2, 0}};
    const instruction_t SUM[] = {_row(opcode_t::load_through, 1, 0, INT32, 0, 0), _row(opcode_t::load_through, 2, 0, INT32, 0, 4), _row(opcode_t::add_int32, 3, 1, 2, 0, 0),
                                 _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const instruction_t GROW[] = {_row(opcode_t::load_through, 2, 0, INT32, 0, 0), _row(opcode_t::add_int32, 2, 2, 1, 0, 0), _row(opcode_t::store_through, 2, 0, INT32, 0, 0),
                                  _row(opcode_t::return_values, 0, 0, 0, 0, 0)};
    const instruction_t SUM_WRAPPED[] = {_row(opcode_t::load_through, 1, 0, INT32, 0, 0), _row(opcode_t::return_values, 1, 1, 0, 0, 0)};
    // grow_read(&shape): grow called on an interface value it was given by `&`, read-only (function 6).
    const bytecode::slot_t READ_INTERFACE[] = {{slot_kind_t::parameter, 1, 0}};
    const instruction_t GROW_READ[] = {_row(opcode_t::load_immediate, 2, INT32, 0, 0, 10), _row(opcode_t::member_call_mutable, 1, 2, 0, 0, _member(1, 1)), _row(opcode_t::return_values, 0, 0, 0, 0, 0)};
    // sum_captured(&point, &captures): sum's code, with a captures slot of the wrapper's record after its receiver's.
    const bytecode::slot_t CAPTURED_SLOTS[] = {{slot_kind_t::parameter, 0, 0}, {slot_kind_t::captures, 2, 0}};

    // main's slots: s0 a point at 0, s1 and s2 interface values at 8 and 24, its counted run.
    const bytecode::slot_t MAIN_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}, {slot_kind_t::memory, 1, 24}};

    hand_function_t _callee(const char *name, core::view_t<const type_t> parameters, core::view_t<const bytecode::parameter_mode_t> modes, core::view_t<const type_t> results, uint32_t frame,
                            const instruction_t *code, uint32_t count, core::view_t<const bytecode::slot_t> slots)
    {
        return {.name = name, .parameters = parameters, .results = results, .write_back_count = 0, .frame_size = frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                .code = {code, count}, .name_range = {}, .modes = modes, .slots = slots, .memory_size = 0, .counted_first = 0, .counted_count = 0};
    }

    // A case: main's code and frame, its memory, and what it should come to: refused by `rule` at its row `row`, or
    // run to the one result `result`, or to the trap `trap`.
    struct _case_t
    {
        const char *name;
        const instruction_t *code;
        uint32_t count;
        uint32_t frame;
        const hand_memory_t *memory;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row;
        uint64_t result;
        bytecode::trap_t trap;
        uint32_t function = 0;                        // the function whose row `row` is, main's by default
        const instruction_t *function_code = nullptr; // that function's code, when it is not main's
    };

    bool _held(test::context_t *context, const _case_t &held)
    {
        const hand_function_t functions[] = {
            {.name = "main", .parameters = {}, .results = {ONE_INT, 1}, .write_back_count = 0, .frame_size = held.frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
             .code = {held.code, held.count}, .name_range = {}, .modes = {}, .slots = {MAIN_SLOTS, 3}, .memory_size = 40, .counted_first = 1, .counted_count = 2},
            _callee("sum", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            _callee("grow", {ADDRESS_AND_INT, 2}, {MUTABLE_AND_VALUE, 2}, {}, 3, GROW, 4, {POINT_RECEIVER, 1}),
            _callee("sum_wrapped", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 2, SUM_WRAPPED, 2, {WRAPPER_RECEIVER, 1}),
            _callee("grow_wrapped", {ADDRESS_AND_INT, 2}, {MUTABLE_AND_VALUE, 2}, {}, 3, GROW, 4, {WRAPPER_RECEIVER, 1}),
            _callee("sum_mutable", {ONE_ADDRESS, 1}, {MUTABLE, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            // grow_read, refused wherever it stands, in its own case alone; elsewhere a second sum in its place.
            held.function_code == GROW_READ ? _callee("grow_read", {ONE_ADDRESS, 1}, {READ, 1}, {}, 3, GROW_READ, 3, {READ_INTERFACE, 1})
                                            : _callee("sum_again", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            _callee("sum_captured", {TWO_ADDRESSES, 2}, {TWO_READS, 2}, {ONE_INT, 1}, 4, SUM, 4, {CAPTURED_SLOTS, 2}),
        };
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program, held.memory))
        {
            printf("%s: not built\n", held.name);
            return false;
        }
        uint32_t offset = 0;
        const instruction_t *code = held.function_code != nullptr ? held.function_code : held.code;
        for (uint32_t at = 0; !held.accepted && at < held.row; at++)
        {
            uint32_t encoded[2] = {};
            offset += bytecode::encode(code[at], encoded);
        }
        bytecode::rejection_t rejection = {};
        const bytecode::verify_options_t audited = {.audit_pins = true};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, audited);
        // A table's or a record's rule is the block's, at no function.
        bool whole = held.rule == bytecode::rule_t::method_table || held.rule == bytecode::rule_t::method_table_function || held.rule == bytecode::rule_t::record_member;
        bool kept = held.accepted ? verified == bytecode::verified_t::accepted
                                  : verified == bytecode::verified_t::rejected && rejection.rule == held.rule && (whole || (rejection.function == held.function && rejection.offset == offset));
        if (!kept)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u (expected offset %u)\n", held.name, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset, offset);
        }
        if (kept && held.accepted)
        {
            // The trusting evaluator: no assumption broken where the verifier accepted (a gap), and the result or the
            // trap.
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            evaluator::ran_t ran = evaluator::run(&program, 0, {}, {.recursion_limit = 64, .step_budget = 1000}, &outcome, evaluator::mode_t::trusting);
            bool returned = held.trap == bytecode::trap_t::none && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == held.result;
            bool trapped = held.trap != bytecode::trap_t::none && outcome.trap == held.trap;
            kept = ran == evaluator::ran_t::ran && (returned || trapped);
            if (!kept)
            {
                printf("%s: ran %u, trap %u, %u results, broken %u at function %u, offset %u\n", held.name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count,
                       static_cast<uint32_t>(outcome.broken), outcome.function, outcome.offset);
            }
            evaluator::destroy(&outcome);
        }
        bytecode::destroy(&program);
        return kept;
    }

    // s0 made the point (3, 4): its rows, the first six of every point case.
#define POINT_MADE                                                                                              \
        _row(opcode_t::address_of, 0, 0, 0, 0, 0), _row(opcode_t::zero, 0, 0, 0, 0, 0 << 8), _row(opcode_t::load_immediate, 1, INT32, 0, 0, 3), \
            _row(opcode_t::store_through, 1, 0, INT32, 0, 0), _row(opcode_t::load_immediate, 1, INT32, 0, 0, 4), _row(opcode_t::store_through, 1, 0, INT32, 0, 4)

    // (1) The point made into s1 and its sum called: 7.
    const instruction_t SUM_CALLED[] = {POINT_MADE,
                                        _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                        _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                        _row(opcode_t::member_call, 3, 1, 1, 2, _member(0, 0)),
                                        _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (2) s1 copied into s2, then grown by 10 through s1: s2's block is copied first, so s2's sum is 7 and s1's 17.
    const instruction_t COPIED_THEN_GROWN[] = {POINT_MADE,
                                               _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                               _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                               _row(opcode_t::address_of, 3, 0, 0, 0, 24),
                                               _row(opcode_t::copy, 3, 2, 0, 0, 1 << 8),
                                               _row(opcode_t::load_immediate, 5, INT32, 0, 0, 10),
                                               _row(opcode_t::member_call_mutable, 4, 2, 0, 2, _member(1, 1)),
                                               _row(opcode_t::member_call, 4, 1, 1, 3, _member(0, 0)),
                                               _row(opcode_t::return_values, 4, 1, 0, 0, 0)};
    const instruction_t GROWN_ITSELF[] = {POINT_MADE,
                                          _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                          _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                          _row(opcode_t::address_of, 3, 0, 0, 0, 24),
                                          _row(opcode_t::copy, 3, 2, 0, 0, 1 << 8),
                                          _row(opcode_t::load_immediate, 5, INT32, 0, 0, 10),
                                          _row(opcode_t::member_call_mutable, 4, 2, 0, 2, _member(1, 1)),
                                          _row(opcode_t::member_call, 4, 1, 1, 2, _member(0, 0)),
                                          _row(opcode_t::return_values, 4, 1, 0, 0, 0)};
    // (3) A scalar held: 5 made into s1 through its table, its sum 5.
    const instruction_t SCALAR_HELD[] = {_row(opcode_t::load_immediate, 1, INT32, 0, 0, 5), _row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::interface_make_scalar, 2, 1, 0, 0, 1),
                                         _row(opcode_t::member_call, 3, 1, 1, 2, _member(0, 0)), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (4) A zero slot's member called: `empty_interface` (R4), no step counted.
    const instruction_t EMPTY_CALLED[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::member_call, 3, 1, 1, 2, _member(0, 0)), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (5) A make naming table 9, which the block has none of: `make_table`.
    const instruction_t TABLE_PAST[] = {POINT_MADE, _row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::interface_make, 2, 0, 0, 0, 9), _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0),
                                        _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (6) Member 1 called with signature 0, member 0's, whose counts the call has: `call_member`; and member 1 by the
    // plain row, though it is `mutable`: `call_member`.
    const instruction_t OTHER_SIGNATURE[] = {POINT_MADE,
                                             _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                             _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                             _row(opcode_t::member_call, 3, 1, 1, 2, _member(1, 0)),
                                             _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const instruction_t PLAIN_ON_MUTABLE[] = {POINT_MADE,
                                              _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                              _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                              _row(opcode_t::load_immediate, 4, INT32, 0, 0, 10),
                                              _row(opcode_t::member_call, 3, 2, 0, 2, _member(1, 1)),
                                              _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0),
                                              _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (7) And the reverse: the `mutable` row on member 0, which is not.
    const instruction_t MUTABLE_ON_PLAIN[] = {POINT_MADE,
                                              _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                              _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                              _row(opcode_t::member_call_mutable, 3, 1, 1, 2, _member(0, 0)),
                                              _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (8) A member call naming signature 7, which the block has none of: `call_signature`.
    const instruction_t SIGNATURE_PAST[] = {POINT_MADE,
                                            _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                            _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                            _row(opcode_t::member_call, 3, 1, 1, 2, _member(0, 7)),
                                            _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (10) s1 made, and given by `&` to grow_read, which calls grow, a `mutable` member, through it: `call_member` at
    // grow_read's call, since a read-only reference makes no block its own.
    const instruction_t GROWN_THROUGH_READ[] = {POINT_MADE,
                                                _row(opcode_t::address_of, 2, 0, 0, 0, 8),
                                                _row(opcode_t::interface_make, 2, 0, 0, 0, 0),
                                                _row(opcode_t::call, 2, 1, 0, 0, 6),
                                                _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0),
                                                _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (9) main returning 1 alone, for the cases refused by a record or a table, the block's own rules.
    const instruction_t ONE_RETURNED[] = {_row(opcode_t::load_immediate, 3, INT32, 0, 0, 1), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
} // namespace

void interface_values_are_made_and_called(test::context_t *context)
{
    const _case_t CASES[] = {
        {"a point's sum", SUM_CALLED, PYCO_SCRIPT_COUNT_OF(SUM_CALLED), 4, &MEMORY, true, bytecode::rule_t::block_size, 0, 7, bytecode::trap_t::none},
        {"a copy kept when the original grows", COPIED_THEN_GROWN, PYCO_SCRIPT_COUNT_OF(COPIED_THEN_GROWN), 6, &MEMORY, true, bytecode::rule_t::block_size, 0, 7, bytecode::trap_t::none},
        {"the original grown", GROWN_ITSELF, PYCO_SCRIPT_COUNT_OF(GROWN_ITSELF), 6, &MEMORY, true, bytecode::rule_t::block_size, 0, 17, bytecode::trap_t::none},
        {"a scalar held", SCALAR_HELD, PYCO_SCRIPT_COUNT_OF(SCALAR_HELD), 4, &MEMORY, true, bytecode::rule_t::block_size, 0, 5, bytecode::trap_t::none},
        {"a zero slot's member", EMPTY_CALLED, PYCO_SCRIPT_COUNT_OF(EMPTY_CALLED), 4, &MEMORY, true, bytecode::rule_t::block_size, 0, 0, bytecode::trap_t::empty_interface},
    };
    for (const _case_t &one : CASES)
    {
        PYCO_SCRIPT_CHECK(context, _held(context, one));
    }
}

void interface_rules_refuse_their_programs(test::context_t *context)
{
    const _case_t CASES[] = {
        {"a table the block has none of", TABLE_PAST, PYCO_SCRIPT_COUNT_OF(TABLE_PAST), 4, &MEMORY, false, bytecode::rule_t::make_table, 7, 0, bytecode::trap_t::none},
        {"another member's signature", OTHER_SIGNATURE, PYCO_SCRIPT_COUNT_OF(OTHER_SIGNATURE), 4, &MEMORY, false, bytecode::rule_t::call_member, 8, 0, bytecode::trap_t::none},
        {"the plain row on a `mutable` member", PLAIN_ON_MUTABLE, PYCO_SCRIPT_COUNT_OF(PLAIN_ON_MUTABLE), 5, &MEMORY, false, bytecode::rule_t::call_member, 9, 0, bytecode::trap_t::none},
        {"the `mutable` row on a plain member", MUTABLE_ON_PLAIN, PYCO_SCRIPT_COUNT_OF(MUTABLE_ON_PLAIN), 4, &MEMORY, false, bytecode::rule_t::call_member, 8, 0, bytecode::trap_t::none},
        {"a signature the block has none of", SIGNATURE_PAST, PYCO_SCRIPT_COUNT_OF(SIGNATURE_PAST), 4, &MEMORY, false, bytecode::rule_t::call_signature, 8, 0, bytecode::trap_t::none},
        {"a table naming another member's function", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &SWAPPED, false, bytecode::rule_t::method_table_function, 0, 0, bytecode::trap_t::none},
        {"a member's signature the block has none of", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &PAST, false, bytecode::rule_t::record_member, 0, 0, bytecode::trap_t::none},
        {"a table for a held interface", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &HELD_INTERFACE, false, bytecode::rule_t::method_table, 0, 0, bytecode::trap_t::none},
        {"a table of a record no interface's", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &NO_INTERFACE, false, bytecode::rule_t::method_table, 0, 0, bytecode::trap_t::none},
        {"an entry taking its receiver by the other mode", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &OTHER_MODE, false, bytecode::rule_t::method_table_function, 0, 0, bytecode::trap_t::none},
        {"an entry that takes captures (AQ422)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &CAPTURED, false, bytecode::rule_t::method_table_function, 0, 0, bytecode::trap_t::none},
        {"a `mutable` member through a read-only reference", GROWN_THROUGH_READ, PYCO_SCRIPT_COUNT_OF(GROWN_THROUGH_READ), 4, &MEMORY, false, bytecode::rule_t::call_member, 1, 0, bytecode::trap_t::none, 6, GROW_READ},
    };
    for (const _case_t &one : CASES)
    {
        PYCO_SCRIPT_CHECK(context, _held(context, one));
    }
}
