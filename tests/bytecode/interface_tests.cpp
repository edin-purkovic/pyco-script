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
    extern const instruction_t GROW_WITHIN[5];
    extern const bytecode::slot_t READ_OPTIONAL[1];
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
        core::view_t<const bytecode::slot_t> slots = {}; // main's slots, MAIN_SLOTS's when none are given
        uint32_t memory_size = 40;                        // main's memory, and its counted run
        uint32_t counted_first = 1;
        uint32_t counted_count = 2;
    };

    bool _held(test::context_t *context, const _case_t &held)
    {
        const hand_function_t functions[] = {
            {.name = "main", .parameters = {}, .results = {ONE_INT, 1}, .write_back_count = 0, .frame_size = held.frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
             .code = {held.code, held.count}, .name_range = {}, .modes = {}, .slots = held.slots.count > 0 ? held.slots : core::view_t<const bytecode::slot_t>{MAIN_SLOTS, 3},
             .memory_size = held.memory_size, .counted_first = held.counted_first, .counted_count = held.counted_count},
            _callee("sum", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            _callee("grow", {ADDRESS_AND_INT, 2}, {MUTABLE_AND_VALUE, 2}, {}, 3, GROW, 4, {POINT_RECEIVER, 1}),
            _callee("sum_wrapped", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 2, SUM_WRAPPED, 2, {WRAPPER_RECEIVER, 1}),
            _callee("grow_wrapped", {ADDRESS_AND_INT, 2}, {MUTABLE_AND_VALUE, 2}, {}, 3, GROW, 4, {WRAPPER_RECEIVER, 1}),
            _callee("sum_mutable", {ONE_ADDRESS, 1}, {MUTABLE, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            // grow_read and grow_within, refused wherever they stand, in their own cases alone; elsewhere a second
            // sum in their place.
            held.function_code == GROW_READ     ? _callee("grow_read", {ONE_ADDRESS, 1}, {READ, 1}, {}, 3, GROW_READ, 3, {READ_INTERFACE, 1})
            : held.function_code == GROW_WITHIN ? _callee("grow_within", {ONE_ADDRESS, 1}, {READ, 1}, {}, 5, GROW_WITHIN, 4, {READ_OPTIONAL, 1})
                                                : _callee("sum_again", {ONE_ADDRESS, 1}, {READ, 1}, {ONE_INT, 1}, 4, SUM, 4, {POINT_RECEIVER, 1}),
            _callee("sum_captured", {TWO_ADDRESSES, 2}, {TWO_READS, 2}, {ONE_INT, 1}, 4, SUM, 4, {CAPTURED_SLOTS, 2}),
        };
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program, held.memory))
        {
            printf("%s: not built\n", held.name);
            return false;
        }
        // The interface record by its word and its members' signatures (006/03's open item, AQ470's rule), not its
        // kind's number.
        if (held.memory == &MEMORY)
        {
            core::string_builder_t shown = {.bytes = {.allocator = context->allocator}};
            uint32_t at = 0;
            bool named = bytecode::disassemble(&program, nullptr, &shown) && core::find(core::view(&shown), core::text("record 1: interface of signature 0, mutable signature 1\n"), &at);
            core::destroy(&shown.bytes);
            if (!named)
            {
                printf("%s: the interface record not named by its word\n", held.name);
                bytecode::destroy(&program);
                return false;
            }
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
        bool whole = held.rule == bytecode::rule_t::method_table || held.rule == bytecode::rule_t::method_table_function || held.rule == bytecode::rule_t::record_member ||
                     held.rule == bytecode::rule_t::memory_constant || held.rule == bytecode::rule_t::array_pool;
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
    // AQ435's records past the three: 3 a struct holding the interface, 4 an array of it, 5 a fixed array of two of it.
    const uint32_t HOLDER_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t ELEMENT_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t HOLDING_RECORDS[] = {{{POINT_FIELDS, 2}}, {{MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}},
                                             {{HOLDER_FIELDS, 1}}, {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::array, 0}, {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::fixed, 2}};
    const hand_memory_t HOLDING = {.records = {HOLDING_RECORDS, 6}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    // s1 made and copied into s2, then the two compared as `record`'s, an equality that would walk an interface's
    // pair (AQ435): `record_index` at the comparison, row 10.
#define COMPARED(opcode, record)                                                                                                              \
    {POINT_MADE, _row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::interface_make, 2, 0, 0, 0, 0), _row(opcode_t::address_of, 3, 0, 0, 0, 24), \
     _row(opcode_t::copy, 3, 2, 0, 0, 1 << 8), _row(opcode, 4, 2, 3, 0, (record) << 8), _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1), _row(opcode_t::return_values, 4, 1, 0, 0, 0)}
    const instruction_t INTERFACES_EQUAL[] = COMPARED(opcode_t::equal_records, 1);
    const instruction_t INTERFACES_UNEQUAL[] = COMPARED(opcode_t::not_equal_records, 1);
    const instruction_t HOLDERS_EQUAL[] = COMPARED(opcode_t::equal_records, 3);
    const instruction_t ARRAYS_EQUAL[] = COMPARED(opcode_t::equal_records, 4);
#undef COMPARED
    // main's slots for a fixed array of two interface values: s0 the point at 0, s1 the fixed array at 8, s2 an
    // interface value at 40; then whether s1 holds s2, a `contains` of elements with no `==` (AQ435):
    // `reference_record` at row 2.
    const bytecode::slot_t FIXED_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 5, 8}, {slot_kind_t::memory, 1, 40}};
    const instruction_t FIXED_HOLDS[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::address_of, 3, 0, 0, 0, 40), _row(opcode_t::fixed_contains, 4, 2, 3, 0, 5 << 8),
                                         _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1), _row(opcode_t::return_values, 4, 1, 0, 0, 0)};

    // AQ429: a struct constant of `?shape` (record 7, its payload record 6 a struct of the interface alone): absent,
    // its 24 bytes zero, its slot a zero one, which no walk reads; present, its presence 1 and its slot still zero, a
    // pair the constant's walk would reach, which no constant may hold (`memory_constant`).
    const uint32_t PAYLOAD_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t OPTIONAL_FIELDS[] = {bytecode::RECORD_BASE + 6};
    const hand_record_t OPTIONAL_RECORDS[] = {{{POINT_FIELDS, 2}}, {{MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}}, {{HOLDER_FIELDS, 1}},
                                              {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::array, 0}, {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::fixed, 2},
                                              {{PAYLOAD_FIELDS, 1}}, {{OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional, 0}};
    const uint8_t ABSENT_BYTES[24] = {};
    const uint8_t PRESENT_BYTES[24] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const hand_constant_t ABSENT_CONSTANTS[] = {{.record = 7, .bytes = {ABSENT_BYTES, 24}, .references = {}}};
    const hand_constant_t PRESENT_CONSTANTS[] = {{.record = 7, .bytes = {PRESENT_BYTES, 24}, .references = {}}};
    const hand_memory_t ABSENT_CONSTANT = {.records = {OPTIONAL_RECORDS, 8}, .constants = {ABSENT_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {},
                                           .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    const hand_memory_t PRESENT_CONSTANT = {.records = {OPTIONAL_RECORDS, 8}, .constants = {PRESENT_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {},
                                            .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    // Its slot's two words set too, a block's address and a table's index, which a `member_call` on the constant's
    // place would follow (plans/006-abstraction 05 R16: a constant's place may be one's receiver, since no constant
    // holds an interface value); and the same `?shape` as a program array's element (record 8 a []?shape), whose walk
    // is the same (`array_pool`), beside one whose element is absent.
    const uint8_t PRESENT_SET_BYTES[24] = {64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1};
    const hand_constant_t PRESENT_SET_CONSTANTS[] = {{.record = 7, .bytes = {PRESENT_SET_BYTES, 24}, .references = {}}};
    const hand_memory_t PRESENT_SET_CONSTANT = {.records = {OPTIONAL_RECORDS, 8}, .constants = {PRESENT_SET_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {},
                                                .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    const uint32_t OPTIONAL_ELEMENT[] = {bytecode::RECORD_BASE + 7};
    const hand_record_t ARRAY_RECORDS[] = {{{POINT_FIELDS, 2}}, {{MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}}, {{HOLDER_FIELDS, 1}},
                                           {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::array, 0}, {{ELEMENT_FIELDS, 1}, bytecode::record_kind_t::fixed, 2},
                                           {{PAYLOAD_FIELDS, 1}}, {{OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional, 0}, {{OPTIONAL_ELEMENT, 1}, bytecode::record_kind_t::array, 0}};
    const uint8_t FIRST_ARRAY[8] = {1}; // array 0's index plus 1
    const hand_constant_t ARRAY_CONSTANTS[] = {{.record = 8, .bytes = {FIRST_ARRAY, 8}, .references = {}}};
    const hand_array_t ABSENT_ARRAYS[] = {{bytecode::RECORD_BASE + 7, 1, {ABSENT_BYTES, 24}}};
    const hand_array_t PRESENT_ARRAYS[] = {{bytecode::RECORD_BASE + 7, 1, {PRESENT_SET_BYTES, 24}}};
    const hand_memory_t ABSENT_ELEMENT = {.records = {ARRAY_RECORDS, 9}, .constants = {ARRAY_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {ABSENT_ARRAYS, 1}, .maps = {},
                                          .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    const hand_memory_t PRESENT_ELEMENT = {.records = {ARRAY_RECORDS, 9}, .constants = {ARRAY_CONSTANTS, 1}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {PRESENT_ARRAYS, 1}, .maps = {},
                                           .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};

    // AQ440: an array of interface values at s1 (record 4), its element 0 bound read-only and given to `grow`, a
    // `mutable` member: the element's target is rooted past the frame's slots (as a constant's is), which the check for
    // a write within an optional read as a slot's index. `reference_mutable` at the call, row 4.
    const bytecode::slot_t ARRAY_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 4, 8}};
    const instruction_t ELEMENT_GROWN[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8),        _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0),
                                           _row(opcode_t::array_element, 4, 2, 3, 0, 1 << 8),   _row(opcode_t::load_immediate, 6, INT32, 0, 0, 10),
                                           _row(opcode_t::member_call_mutable, 5, 2, 0, 4, _member(1, 1)), _row(opcode_t::load_immediate, 7, INT32, 0, 0, 1),
                                           _row(opcode_t::return_values, 7, 1, 0, 0, 0)};

    // AQ619, AQ626: records 8, a struct of an int32 and the optional, and 9, an array of the optional. A `mutable`
    // member of the interface slot within the optional, its value bound by `optional_value_mutable` from a mutable
    // reference, a slot's (one of record 7), a field's (one of record 8) or a writable element's: accepted, and the
    // absent optional traps there, or the empty array's bounds do. From a read-only element, or a `&` parameter
    // (grow_within, in function 6's place), the row is `reference_mutable`, and so is the call when plain fields
    // reach the slot, whatever they start from.
    const uint32_t BESIDE_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 7};
    const uint32_t OPTIONALS_FIELDS[] = {bytecode::RECORD_BASE + 7};
    const hand_record_t WITHIN_RECORDS[] = {OPTIONAL_RECORDS[0], OPTIONAL_RECORDS[1], OPTIONAL_RECORDS[2], OPTIONAL_RECORDS[3], OPTIONAL_RECORDS[4], OPTIONAL_RECORDS[5], OPTIONAL_RECORDS[6], OPTIONAL_RECORDS[7],
                                            {{BESIDE_FIELDS, 2}}, {{OPTIONALS_FIELDS, 1}, bytecode::record_kind_t::array, 0}};
    const hand_memory_t WITHIN = {.records = {WITHIN_RECORDS, 10}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 2}, .method_tables = {TABLES, 2}};
    const bytecode::slot_t OPTIONAL_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 7, 8}};
    const bytecode::slot_t BESIDE_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 8, 8}};
    const bytecode::slot_t OPTIONALS_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 9, 8}};
#define GROWN_FROM(d) _row(opcode_t::load_immediate, 6, INT32, 0, 0, 10), _row(opcode_t::member_call_mutable, 5, 2, 0, d, _member(1, 1)), _row(opcode_t::load_immediate, 7, INT32, 0, 0, 1), _row(opcode_t::return_values, 7, 1, 0, 0, 0)
#define TAKEN(to, from) _row(opcode_t::optional_value_mutable, to, from, 0, 0, 7 << 8)
    const instruction_t PLAIN_SLOT[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::address_field, 3, 2, 0, 0, 0), _row(opcode_t::address_field, 4, 3, 0, 0, 0), GROWN_FROM(4)};
    const instruction_t WITHIN_SLOT[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::zero, 2, 0, 0, 0, 7 << 8), TAKEN(4, 2), GROWN_FROM(4)};
    const instruction_t WITHIN_FIELD[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::address_field, 2, 2, 0, 0, 8), TAKEN(4, 2), GROWN_FROM(4)};
#define WITHIN_ELEMENT(opcode) {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0), _row(opcode, 4, 2, 3, 0, 7 << 8), TAKEN(4, 4), GROWN_FROM(4)}
    const instruction_t WITHIN_READ_ELEMENT[] = WITHIN_ELEMENT(opcode_t::array_element);
    const instruction_t WITHIN_WRITTEN_ELEMENT[] = WITHIN_ELEMENT(opcode_t::array_element_mutable);
#undef WITHIN_ELEMENT
    // AQ629: the interface slot within element 0's optional, r4, reached by a writable row and grown at the end, with
    // one row between: `ys`, at 16, made a copy of the array at 8, or the array zeroed, both refused `element_pinned`
    // at row 5, since the element is the array's own storage and is written there; or the other array zeroed, accepted,
    // and the empty array's bounds trap.
#define BETWEEN(row) \
    {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0), _row(opcode_t::array_element_mutable, 4, 2, 3, 0, 7 << 8), \
     TAKEN(4, 4), _row(opcode_t::address_of, 6, 0, 0, 0, 16), row, GROWN_FROM(4)}
    const instruction_t WITHIN_COPIED[] = BETWEEN(_row(opcode_t::copy, 6, 2, 0, 0, 9 << 8));
    const instruction_t WITHIN_ZEROED[] = BETWEEN(_row(opcode_t::zero, 2, 0, 0, 0, 9 << 8));
    const instruction_t WITHIN_OTHER[] = BETWEEN(_row(opcode_t::zero, 6, 0, 0, 0, 9 << 8));
#undef BETWEEN
    const bytecode::slot_t TWO_OPTIONALS_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 9, 8}, {slot_kind_t::memory, 9, 16}};
#undef GROWN_FROM
    const bytecode::slot_t READ_OPTIONAL[] = {{slot_kind_t::parameter, 7, 0}};
    const instruction_t GROW_WITHIN[] = {TAKEN(2, 0), _row(opcode_t::load_immediate, 4, INT32, 0, 0, 10),
                                         _row(opcode_t::member_call_mutable, 3, 2, 0, 2, _member(1, 1)), _row(opcode_t::return_values, 0, 0, 0, 0, 0)};
#undef TAKEN
    const instruction_t GROWN_WITHIN_READ[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::call, 2, 1, 0, 0, 6), _row(opcode_t::load_immediate, 3, INT32, 0, 0, 0), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};

    // AQ437: an interface's fields are its members' words, all at offset 0, so a field search that took them for types
    // read the last member's word as the type there. Its records: 0 the point, 1 an interface whose members' words are
    // MEMBER_WORDS's, no table naming it.
    const uint32_t MEMBER_WORDS[][2] = {{1, 0}, {1, 4}, {0, 11}, {0, 1 | bytecode::MEMBER_MUTABLE}};
#define WORDS_MEMORY(k)                                                                                                                                  \
    const hand_record_t WORD_RECORDS_##k[] = {{{POINT_FIELDS, 2}}, {{MEMBER_WORDS[k], 2}, bytecode::record_kind_t::interface, 0}, {{WRAPPER_FIELDS, 1}}}; \
    const hand_memory_t WORDS_##k = {.records = {WORD_RECORDS_##k, 3}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES_PAST_11, 12}, .method_tables = {}};
    // Twelve signatures, the block's one each, so a member word up to 11 names one: the first two SIGNATURES's, then
    // `function(int32, ...)` of 2 to 11 int32 parameters.
    const type_t INTS[11] = {type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32, type_t::int32};
    const bytecode::parameter_mode_t VALUES[11] = {};
#define TAKING(n) {.parameters = {INTS, n}, .modes = {VALUES, n}, .results = {}, .write_back_count = 0, .slots = {}}
    const bytecode::signature_t SIGNATURES_PAST_11[] = {SIGNATURES[0], SIGNATURES[1], TAKING(2), TAKING(3), TAKING(4), TAKING(5), TAKING(6), TAKING(7), TAKING(8), TAKING(9), TAKING(10), TAKING(11)};
#undef TAKING
    WORDS_MEMORY(0)
    WORDS_MEMORY(1)
    WORDS_MEMORY(2)
    WORDS_MEMORY(3)
#undef WORDS_MEMORY
    const hand_memory_t *const WORDS[] = {&WORDS_0, &WORDS_1, &WORDS_2, &WORDS_3};
    // Each a row of a scalar into or out of s1's words, through its reference (rows 0 and 1) or by the frame's offset,
    // and a field reference into it: each `reference_record` (or `frame_record`, `address_field`'s) at its row.
    constexpr uint8_t BOOLEAN = static_cast<uint8_t>(type_t::boolean);
    constexpr uint8_t INT64 = static_cast<uint8_t>(type_t::int64);
    const instruction_t BOOL_STORED[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::load_immediate, 3, BOOLEAN, 0, 0, 1), _row(opcode_t::store_through, 3, 2, BOOLEAN, 0, 0),
                                         _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1), _row(opcode_t::return_values, 4, 1, 0, 0, 0)};
    const instruction_t WORD_LOADED[] = {_row(opcode_t::address_of, 2, 0, 0, 0, 8), _row(opcode_t::load_through, 3, 2, INT64, 0, 8), _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1),
                                         _row(opcode_t::return_values, 4, 1, 0, 0, 0)};
    const instruction_t FRAME_STORED[] = {_row(opcode_t::load_immediate, 3, BOOLEAN, 0, 0, 1), _row(opcode_t::store_frame, 3, BOOLEAN, 0, 0, 8), _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1),
                                          _row(opcode_t::return_values, 4, 1, 0, 0, 0)};
    const instruction_t FRAME_LOADED[] = {_row(opcode_t::load_frame, 3, INT64, 0, 0, 16), _row(opcode_t::load_immediate, 4, INT32, 0, 0, 1), _row(opcode_t::return_values, 4, 1, 0, 0, 0)};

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
        {"a `mutable` member through a read-only reference", GROWN_THROUGH_READ, PYCO_SCRIPT_COUNT_OF(GROWN_THROUGH_READ), 4, &MEMORY, false, bytecode::rule_t::reference_mutable, 1, 0, bytecode::trap_t::none, 6, GROW_READ},
    };
    for (const _case_t &one : CASES)
    {
        PYCO_SCRIPT_CHECK(context, _held(context, one));
    }
}

void interface_slots_are_no_scalars_and_no_equalities(test::context_t *context)
{
    // AQ440: a `mutable` member through a read-only reference to an array's element, rooted past the frame's slots, is
    // `reference_mutable`, never a read past the slots.
    // AQ435: an equality never walks an interface's pair: `equal_records` and `not_equal_records` of an interface's
    // record, of a struct holding one and of an array of them are `record_index`; a fixed array's `contains` of
    // interface elements `reference_record`. AQ437: no scalar row reads or writes an interface slot's words, whatever
    // its members' words are (0, 4, 11, a `mutable` one's): a store and a load through a reference to it, at offset 0
    // and 8, and a frame's at its place.
    const _case_t CASES[] = {
        {"interface values compared by `==`", INTERFACES_EQUAL, PYCO_SCRIPT_COUNT_OF(INTERFACES_EQUAL), 5, &HOLDING, false, bytecode::rule_t::record_index, 10, 0, bytecode::trap_t::none},
        {"interface values compared by `!=`", INTERFACES_UNEQUAL, PYCO_SCRIPT_COUNT_OF(INTERFACES_UNEQUAL), 5, &HOLDING, false, bytecode::rule_t::record_index, 10, 0, bytecode::trap_t::none},
        {"structs holding one compared", HOLDERS_EQUAL, PYCO_SCRIPT_COUNT_OF(HOLDERS_EQUAL), 5, &HOLDING, false, bytecode::rule_t::record_index, 10, 0, bytecode::trap_t::none},
        {"arrays of them compared", ARRAYS_EQUAL, PYCO_SCRIPT_COUNT_OF(ARRAYS_EQUAL), 5, &HOLDING, false, bytecode::rule_t::record_index, 10, 0, bytecode::trap_t::none},
        {"a fixed array of them asked `contains`", FIXED_HOLDS, PYCO_SCRIPT_COUNT_OF(FIXED_HOLDS), 5, &HOLDING, false, bytecode::rule_t::reference_record, 2, 0, bytecode::trap_t::none, 0, nullptr,
         {FIXED_SLOTS, 3}, 56, 1, 2},
        {"a constant of an absent `?shape` (AQ429)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &ABSENT_CONSTANT, true, bytecode::rule_t::block_size, 0, 1, bytecode::trap_t::none},
        {"a constant of a present `?shape` (AQ429)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &PRESENT_CONSTANT, false, bytecode::rule_t::memory_constant, 0, 0, bytecode::trap_t::none},
        {"a constant of a present `?shape`, its slot set (006/05 R16)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &PRESENT_SET_CONSTANT, false, bytecode::rule_t::memory_constant, 0, 0, bytecode::trap_t::none},
        {"a program array of an absent `?shape` (006/05 R16)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &ABSENT_ELEMENT, true, bytecode::rule_t::block_size, 0, 1, bytecode::trap_t::none},
        {"a program array of a present `?shape` (006/05 R16)", ONE_RETURNED, PYCO_SCRIPT_COUNT_OF(ONE_RETURNED), 4, &PRESENT_ELEMENT, false, bytecode::rule_t::array_pool, 0, 0, bytecode::trap_t::none},
        {"a `mutable` member through a read-only element (AQ440)", ELEMENT_GROWN, PYCO_SCRIPT_COUNT_OF(ELEMENT_GROWN), 8, &HOLDING, false, bytecode::rule_t::reference_mutable, 4, 0, bytecode::trap_t::none, 0,
         nullptr, {ARRAY_SLOTS, 2}, 16, 1, 1},
        {"a `mutable` member within an optional by plain fields", PLAIN_SLOT, PYCO_SCRIPT_COUNT_OF(PLAIN_SLOT), 8, &WITHIN, false, bytecode::rule_t::reference_mutable, 4, 0, bytecode::trap_t::none, 0, nullptr, {OPTIONAL_SLOTS, 2}, 32, 1, 1},
        {"a `mutable` member within an optional", WITHIN_SLOT, PYCO_SCRIPT_COUNT_OF(WITHIN_SLOT), 8, &WITHIN, true, bytecode::rule_t::block_size, 0, 0, bytecode::trap_t::none_unwrapped, 0, nullptr, {OPTIONAL_SLOTS, 2}, 32, 1, 1},
        {"a `mutable` member within an optional field (AQ619)", WITHIN_FIELD, PYCO_SCRIPT_COUNT_OF(WITHIN_FIELD), 8, &WITHIN, true, bytecode::rule_t::block_size, 0, 0, bytecode::trap_t::none_unwrapped, 0, nullptr, {BESIDE_SLOTS, 2}, 40, 1, 1},
        {"a `mutable` member within a writable element (AQ619)", WITHIN_WRITTEN_ELEMENT, PYCO_SCRIPT_COUNT_OF(WITHIN_WRITTEN_ELEMENT), 8, &WITHIN, true, bytecode::rule_t::block_size, 0, 0, bytecode::trap_t::index_out_of_bounds, 0, nullptr, {OPTIONALS_SLOTS, 2}, 16, 1, 1},
        {"the array copied under a reference within its element's optional", WITHIN_COPIED, PYCO_SCRIPT_COUNT_OF(WITHIN_COPIED), 8, &WITHIN, false, bytecode::rule_t::element_pinned, 5, 0, bytecode::trap_t::none, 0, nullptr, {TWO_OPTIONALS_SLOTS, 3}, 24, 1, 2},
        {"the array zeroed under it", WITHIN_ZEROED, PYCO_SCRIPT_COUNT_OF(WITHIN_ZEROED), 8, &WITHIN, false, bytecode::rule_t::element_pinned, 5, 0, bytecode::trap_t::none, 0, nullptr, {TWO_OPTIONALS_SLOTS, 3}, 24, 1, 2},
        {"another array zeroed under it", WITHIN_OTHER, PYCO_SCRIPT_COUNT_OF(WITHIN_OTHER), 8, &WITHIN, true, bytecode::rule_t::block_size, 0, 0, bytecode::trap_t::index_out_of_bounds, 0, nullptr, {TWO_OPTIONALS_SLOTS, 3}, 24, 1, 2},
        {"a `mutable` member within a read-only element", WITHIN_READ_ELEMENT, PYCO_SCRIPT_COUNT_OF(WITHIN_READ_ELEMENT), 8, &WITHIN, false, bytecode::rule_t::reference_mutable, 3, 0, bytecode::trap_t::none, 0, nullptr, {OPTIONALS_SLOTS, 2}, 16, 1, 1},
        {"a `mutable` member within a `&` parameter's optional", GROWN_WITHIN_READ, PYCO_SCRIPT_COUNT_OF(GROWN_WITHIN_READ), 4, &WITHIN, false, bytecode::rule_t::reference_mutable, 0, 0, bytecode::trap_t::none, 6, GROW_WITHIN, {OPTIONAL_SLOTS, 2}, 32, 1, 1},
    };
    for (const _case_t &one : CASES)
    {
        PYCO_SCRIPT_CHECK(context, _held(context, one));
    }
    struct scalar_t
    {
        const char *name;
        const instruction_t *code;
        uint32_t count;
        bytecode::rule_t rule;
        uint32_t row;
    };
    const scalar_t SCALARS[] = {
        {"a bool stored at its word 0", BOOL_STORED, PYCO_SCRIPT_COUNT_OF(BOOL_STORED), bytecode::rule_t::reference_record, 2},
        {"an int64 loaded from its word 1", WORD_LOADED, PYCO_SCRIPT_COUNT_OF(WORD_LOADED), bytecode::rule_t::reference_record, 1},
        {"a bool stored at its place by the frame", FRAME_STORED, PYCO_SCRIPT_COUNT_OF(FRAME_STORED), bytecode::rule_t::memory_access, 1},
        {"an int64 loaded from its word 1 by the frame", FRAME_LOADED, PYCO_SCRIPT_COUNT_OF(FRAME_LOADED), bytecode::rule_t::memory_access, 0},
    };
    for (uint32_t words = 0; words < PYCO_SCRIPT_COUNT_OF(WORDS); words++)
    {
        for (const scalar_t &one : SCALARS)
        {
            char name[128];
            snprintf(name, sizeof name, "%s, members' words %u and %u", one.name, MEMBER_WORDS[words][0], MEMBER_WORDS[words][1]);
            const _case_t held = {name, one.code, one.count, 5, WORDS[words], false, one.rule, one.row, 0, bytecode::trap_t::none};
            PYCO_SCRIPT_CHECK(context, _held(context, held));
        }
    }
}

void no_format_reaches_an_interface(test::context_t *context)
{
    // An interface's form is an entry's values' alone (plans/007-boundary 03-2), since 10 writes no value of one as
    // text: a program has one beside a format of an int, and none whose format is of one or of what holds one, a
    // struct's field, an array's element, a map's value and an optional's.
    enum : uint32_t
    {
        NUMBER = 0,
        SHOWN,
        LISTED,
        HOLDER,
        BY_NUMBER,
        MAYBE,
    };
    const uint32_t MEMBER[] = {0};
    const uint32_t LISTS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t HOLDS[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 1};
    const uint32_t MAPS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 1};
    const uint32_t PAYLOAD[] = {bytecode::RECORD_BASE + 0};
    const uint32_t OPTIONAL[] = {bytecode::RECORD_BASE + 4};
    const hand_record_t records[] = {{{MEMBER, 1}, bytecode::record_kind_t::interface, 0}, {{LISTS, 1}, bytecode::record_kind_t::array, 0}, {{HOLDS, 2}}, {{MAPS, 2}, bytecode::record_kind_t::map, 0}, {{PAYLOAD, 1}}, {{OPTIONAL, 1}, bytecode::record_kind_t::optional, 0}};
    const bytecode::text_child_input_t OF_HOLDER[] = {{core::text("what"), SHOWN, 0}, {core::text("all"), LISTED, 0}};
    const bytecode::text_child_input_t OF_LISTED[] = {{{}, SHOWN, 0}};
    const bytecode::text_child_input_t OF_MAP[] = {{{}, NUMBER, 0}, {{}, LISTED, 0}};
    const bytecode::text_child_input_t OF_MAYBE[] = {{{}, SHOWN, 0}};
    const hand_text_form_t forms[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int32), {}},
                                      {bytecode::text_kind_t::interface, core::text("shown"), 0, {}},
                                      {bytecode::text_kind_t::array, core::text("[]shown"), 1, {OF_LISTED, 1}},
                                      {bytecode::text_kind_t::structure, core::text("holder"), 2, {OF_HOLDER, 2}},
                                      {bytecode::text_kind_t::map, core::text("[int: []shown]"), 3, {OF_MAP, 2}},
                                      {bytecode::text_kind_t::optional, {}, 5, {OF_MAYBE, 1}}};
    const instruction_t NOTHING[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NOTHING, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
    for (uint32_t form = NUMBER; form <= MAYBE; form++)
    {
        const hand_text_format_t formats[] = {{NUMBER, {}}, {form, {}}};
        const hand_memory_t memory = {.records = {records, 6}, .constants = {}, .strings = {}, .text_forms = {forms, 6}, .text_formats = {formats, form == NUMBER ? 1u : 2u}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 1}};
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &program, &memory));
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        bool right = form == NUMBER ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::text_format;
        if (!right)
        {
            core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("a format of form %u: verified %u, %.*s\n", form, static_cast<uint32_t>(verified), static_cast<int>(name.length), name.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        bytecode::destroy(&program);
    }
}
