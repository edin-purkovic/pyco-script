// tests/bytecode/function_tests.cpp - function values below the checker (plans/006-abstraction 01 R1, R3, R5, R17): the
// auditor's cases of 01-1's reading cut, each a hand-built program on one set of records, verified with the pins' audit
// on, refused by its rule at its row or accepted and run by the evaluator. The function value program of programs.cpp
// holds the rest: its rules' patches in verifier_tests.cpp and its runs in the VM suite.

#include "cases.h"

#include "evaluator/evaluator.h"

#include <pyco-script/src/bytecode/block.h>

#include <stdio.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    // The records: 0 point { int32, int32 }, 1 holder { point }, 2 captures { int32 }, 3 a function value of signature
    // 0 `function(int32) int32`, 4 one of signature 1 `function(int32, &holder) int32`, 5 one of signature 2
    // `function(int64) int64`.
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t HOLDER_FIELDS[] = {bytecode::RECORD_BASE + 0};
    const uint32_t CAPTURES_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const hand_record_t RECORDS[] = {{{POINT_FIELDS, 2}},
                                     {{HOLDER_FIELDS, 1}},
                                     {{CAPTURES_FIELDS, 1}},
                                     {{}, bytecode::record_kind_t::function, 0},
                                     {{}, bytecode::record_kind_t::function, 1},
                                     {{}, bytecode::record_kind_t::function, 2}};
    const type_t ONE_INT[] = {type_t::int32};
    const type_t ONE_INT64[] = {type_t::int64};
    const type_t INT_AND_ADDRESS[] = {type_t::int32, type_t::address};
    const type_t TWO_ADDRESSES[] = {type_t::address, type_t::address};
    const bytecode::parameter_mode_t VALUE[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t VALUE_AND_READ[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t MUTABLE_AND_READ[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::reference};
    const bytecode::slot_t HOLDER_PARAMETER[] = {{slot_kind_t::parameter, 1, 0}};
    const bytecode::signature_t SIGNATURES[] = {{.parameters = {ONE_INT, 1}, .modes = {VALUE, 1}, .results = {ONE_INT, 1}, .write_back_count = 0, .slots = {}},
                                                {.parameters = {INT_AND_ADDRESS, 2}, .modes = {VALUE_AND_READ, 2}, .results = {ONE_INT, 1}, .write_back_count = 0, .slots = {HOLDER_PARAMETER, 1}},
                                                {.parameters = {ONE_INT64, 1}, .modes = {VALUE, 1}, .results = {ONE_INT64, 1}, .write_back_count = 0, .slots = {}}};
    const hand_memory_t MEMORY = {.records = {RECORDS, 6}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {SIGNATURES, 3}};

    constexpr instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
    }

    // The callees, functions 1 to 7: twice(int32) int32; peek(x, &captures holder), x + its point's x;
    // poke_point(&mutable point, &f) 0 and poke_holder(&mutable holder, &f) 0; apply(v, &f) f(v); add_captured(x,
    // &captures captures), x + its int32; peek_holder(x, &holder) of signature 1, x + its point's x.
    const instruction_t TWICE[] = {_row(opcode_t::add_int32, 1, 0, 0, 0, 0), _row(opcode_t::return_values, 1, 1, 0, 0, 0)};
    const bytecode::slot_t PEEK_SLOTS[] = {{slot_kind_t::captures, 1, 0}};
    const instruction_t PEEK[] = {_row(opcode_t::load_through, 2, 1, INT32, 0, 0), _row(opcode_t::add_int32, 3, 0, 2, 0, 0), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const bytecode::slot_t POKE_POINT_SLOTS[] = {{slot_kind_t::parameter, 0, 0}, {slot_kind_t::parameter, 3, 1}};
    const bytecode::slot_t POKE_HOLDER_SLOTS[] = {{slot_kind_t::parameter, 1, 0}, {slot_kind_t::parameter, 3, 1}};
    const instruction_t POKE[] = {_row(opcode_t::load_immediate, 2, INT32, 0, 0, 0), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const bytecode::slot_t APPLY_SLOTS[] = {{slot_kind_t::parameter, 3, 0}};
    const instruction_t APPLY[] = {_row(opcode_t::move, 2, 0, 0, 0, 0), _row(opcode_t::call_function, 2, 1, 1, 1, 0 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const bytecode::slot_t ADD_CAPTURED_SLOTS[] = {{slot_kind_t::captures, 2, 0}};
    const bytecode::slot_t PEEK_HOLDER_SLOTS[] = {{slot_kind_t::parameter, 1, 0}};
    const instruction_t ADD_CAPTURED[] = {_row(opcode_t::load_through, 2, 1, INT32, 0, 0), _row(opcode_t::add_int32, 3, 0, 2, 0, 0), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};

    // main's slots: s0 a value of signature 0 at 0, s1 a holder at 16, s2 captures at 24, s3 a value of signature 1 at
    // 32, s4 a value of signature 2 at 48.
    const bytecode::slot_t MAIN_SLOTS[] = {{slot_kind_t::memory, 3, 0}, {slot_kind_t::memory, 1, 16}, {slot_kind_t::memory, 2, 24}, {slot_kind_t::memory, 4, 32}, {slot_kind_t::memory, 5, 48}};

    hand_function_t _callee(const char *name, core::view_t<const type_t> parameters, core::view_t<const bytecode::parameter_mode_t> modes, core::view_t<const type_t> results, uint32_t frame,
                            const instruction_t *code, uint32_t count, core::view_t<const bytecode::slot_t> slots)
    {
        return {.name = name, .parameters = parameters, .results = results, .write_back_count = 0, .frame_size = frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                .code = {code, count}, .name_range = {}, .modes = modes, .slots = slots, .memory_size = 0, .counted_first = 0, .counted_count = 0};
    }

    // A case: main's code, its frame, and what it should come to: refused by `rule` at its row `row`, or run to the
    // one result `result`; `patch` changes the built block before it is verified.
    struct _case_t
    {
        const char *name;
        const instruction_t *code;
        uint32_t count;
        uint32_t frame;
        bool accepted;
        bytecode::rule_t rule;
        uint32_t row;
        uint64_t result;
        void (*patch)(bytecode::program_t *program);
    };

    bool _held(test::context_t *context, const _case_t &held)
    {
        const hand_function_t functions[] = {
            {.name = "main", .parameters = {}, .results = {ONE_INT, 1}, .write_back_count = 0, .frame_size = held.frame, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
             .code = {held.code, held.count}, .name_range = {}, .modes = {}, .slots = {MAIN_SLOTS, 5}, .memory_size = 64, .counted_first = 0, .counted_count = 0},
            _callee("twice", {ONE_INT, 1}, {VALUE, 1}, {ONE_INT, 1}, 2, TWICE, 2, {}),
            _callee("peek", {INT_AND_ADDRESS, 2}, {VALUE_AND_READ, 2}, {ONE_INT, 1}, 4, PEEK, 3, {PEEK_SLOTS, 1}),
            _callee("poke_point", {TWO_ADDRESSES, 2}, {MUTABLE_AND_READ, 2}, {ONE_INT, 1}, 3, POKE, 2, {POKE_POINT_SLOTS, 2}),
            _callee("poke_holder", {TWO_ADDRESSES, 2}, {MUTABLE_AND_READ, 2}, {ONE_INT, 1}, 3, POKE, 2, {POKE_HOLDER_SLOTS, 2}),
            _callee("apply", {INT_AND_ADDRESS, 2}, {VALUE_AND_READ, 2}, {ONE_INT, 1}, 4, APPLY, 3, {APPLY_SLOTS, 1}),
            _callee("add_captured", {INT_AND_ADDRESS, 2}, {VALUE_AND_READ, 2}, {ONE_INT, 1}, 4, ADD_CAPTURED, 3, {ADD_CAPTURED_SLOTS, 1}),
            _callee("peek_holder", {INT_AND_ADDRESS, 2}, {VALUE_AND_READ, 2}, {ONE_INT, 1}, 4, PEEK, 3, {PEEK_HOLDER_SLOTS, 1}),
        };
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program, &MEMORY))
        {
            printf("%s: not built\n", held.name);
            return false;
        }
        if (held.patch != nullptr)
        {
            held.patch(&program);
        }
        uint32_t offset = 0;
        for (uint32_t at = 0; !held.accepted && at < held.row && at < held.count; at++)
        {
            uint32_t encoded[2] = {};
            offset += bytecode::encode(held.code[at], encoded);
        }
        bytecode::rejection_t rejection = {};
        const bytecode::verify_options_t audited = {.audit_pins = true};
        bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection, audited);
        bool kept = held.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == held.rule && rejection.function == 0 && rejection.offset == offset;
        if (!kept)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("%s: verified %u, %.*s at function %u, offset %u (expected offset %u)\n", held.name, static_cast<uint32_t>(verified), static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset, offset);
        }
        if (kept && held.accepted)
        {
            // The trusting evaluator: no assumption broken where the verifier accepted (a gap), and the one result.
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            evaluator::ran_t ran = evaluator::run(&program, 0, {}, {.recursion_limit = 64, .step_budget = 1000}, &outcome, evaluator::mode_t::trusting);
            kept = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == held.result;
            if (!kept)
            {
                printf("%s: ran %u, trap %u, %u results, broken %u at function %u, offset %u\n", held.name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken), outcome.function, outcome.offset);
            }
            evaluator::destroy(&outcome);
        }
        bytecode::destroy(&program);
        return kept;
    }

    // (1) A `&mutable` argument inside the captures a value made of them pins, in the call that consumes the value: a
    // field of them, then them whole, each `element_pinned` at the call (the pins held before the call lowers them).
    const instruction_t PINNED_FIELD[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 0),         _row(opcode_t::address_of, 1, 0, 0, 0, 16),
                                          _row(opcode_t::zero, 1, 0, 0, 0, 1 << 8),           _row(opcode_t::function_make_captures, 0, 1, 0, 0, 2),
                                          _row(opcode_t::address_field, 2, 1, 0, 0, 0),      _row(opcode_t::move, 3, 2, 0, 0, 0),
                                          _row(opcode_t::move, 4, 0, 0, 0, 0),               _row(opcode_t::call, 3, 2, 1, 0, 3),
                                          _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    const instruction_t PINNED_WHOLE[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 0),  _row(opcode_t::address_of, 1, 0, 0, 0, 16), _row(opcode_t::zero, 1, 0, 0, 0, 1 << 8),
                                          _row(opcode_t::function_make_captures, 0, 1, 0, 0, 2), _row(opcode_t::move, 3, 1, 0, 0, 0), _row(opcode_t::move, 4, 0, 0, 0, 0),
                                          _row(opcode_t::call, 3, 2, 1, 0, 4), _row(opcode_t::return_values, 3, 1, 0, 0, 0)};
    // (2) `d` at a + b, codegen's form, accepted: twice(20) = 40; and `d` inside the arguments, a register no reference
    // is in, refused (`reference_read`): a signature names only earlier ones, so no argument is ever the value itself.
    const instruction_t D_PAST_THE_ARGUMENTS[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 0), _row(opcode_t::function_make, 0, 0, 0, 0, 1), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20),
                                                  _row(opcode_t::move, 3, 0, 0, 0, 0),           _row(opcode_t::call_function, 2, 1, 1, 3, 0 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const instruction_t D_AMONG_THE_ARGUMENTS[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 0), _row(opcode_t::function_make, 0, 0, 0, 0, 1), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20),
                                                   _row(opcode_t::call_function, 2, 1, 1, 2, 0 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    // (3) peek made with no captures into a value of signature 1, which spells its captures as a trailing `&holder`
    // parameter: its captures slot is no parameter's, so `make_signature`.
    const instruction_t CAPTURES_AS_A_PARAMETER[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 32), _row(opcode_t::function_make, 0, 0, 0, 0, 2), _row(opcode_t::load_immediate, 1, INT32, 0, 0, 0),
                                                     _row(opcode_t::return_values, 1, 1, 0, 0, 0)};
    // (4) Two function records of one signature: signature 2's types made signature 0's in the block, so records 3 and
    // 5 name equal signatures; twice made into s4, of record 5, is of its signature, and passed to apply, whose
    // parameter is record 3's, `argument_reference` (the records' own indexes, as R3's one record a signature has it).
    void _signature_two_made_zero(bytecode::program_t *program)
    {
        const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
        const uint32_t *signatures = reinterpret_cast<const uint32_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::signatures)].offset);
        uint8_t *types = program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::types)].offset;
        types[signatures[bytecode::_SIGNATURE_WORDS * 2]] = static_cast<uint8_t>(type_t::int32);
        types[signatures[bytecode::_SIGNATURE_WORDS * 2] + 1] = static_cast<uint8_t>(type_t::int32);
    }
    const instruction_t ACROSS_TWO_RECORDS[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 48), _row(opcode_t::function_make, 0, 0, 0, 0, 1), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20),
                                                _row(opcode_t::move, 3, 0, 0, 0, 0),            _row(opcode_t::call, 2, 2, 1, 0, 5),          _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const instruction_t WITHIN_ONE_RECORD[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 48), _row(opcode_t::function_make, 0, 0, 0, 0, 1), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20),
                                               _row(opcode_t::call_function, 2, 1, 1, 0, 2 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    // (5) add_captured called directly, given a struct reference of its captures' record: accepted, and safe, since the
    // reference is a live slot's of that record, read-only; no compiled program makes one, since an inline function is
    // called through its value alone. 20 + 2 = 22.
    const instruction_t CALLED_DIRECTLY[] = {_row(opcode_t::address_of, 1, 0, 0, 0, 24), _row(opcode_t::zero, 1, 0, 0, 0, 2 << 8), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 2),
                                             _row(opcode_t::store_through, 2, 1, INT32, 0, 0),  _row(opcode_t::load_immediate, 3, INT32, 0, 0, 20), _row(opcode_t::move, 4, 1, 0, 0, 0),
                                             _row(opcode_t::call, 3, 2, 1, 0, 6),                 _row(opcode_t::return_values, 3, 1, 0, 0, 0)};

    // (6) add_captured made with s1, a holder, as its captures, where its captures slot is of `captures`: the make's
    // captures are the record its function's captures slot names, else `make_signature`.
    const instruction_t CAPTURES_OF_ANOTHER_RECORD[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 0), _row(opcode_t::address_of, 1, 0, 0, 0, 16), _row(opcode_t::zero, 1, 0, 0, 0, 1 << 8),
                                                        _row(opcode_t::function_make_captures, 0, 1, 0, 0, 6), _row(opcode_t::load_immediate, 2, INT32, 0, 0, 0),
                                                        _row(opcode_t::return_values, 2, 1, 0, 0, 0)};

    // (7) A call through a value of signature 1, peek_holder made into s3, passing 20 and a holder (s1) as its
    // signature's `&holder`: accepted, 20 + 0; the captures (s2) passed there instead, `argument_reference` at the
    // call; and an int64 passed for its int32, `argument_type` there: the indirect call's arguments held by its
    // signature as a direct call's by its callee.
    const instruction_t THROUGH_SIGNATURE_ONE[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 32),        _row(opcode_t::function_make, 0, 0, 0, 0, 7),
                                                   _row(opcode_t::address_of, 4, 0, 0, 0, 16),        _row(opcode_t::zero, 4, 0, 0, 0, 1 << 8),
                                                   _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20), _row(opcode_t::move, 3, 4, 0, 0, 0),
                                                   _row(opcode_t::call_function, 2, 2, 1, 0, 1 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const instruction_t THROUGH_SIGNATURE_ONE_CAPTURES[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 32),        _row(opcode_t::function_make, 0, 0, 0, 0, 7),
                                                            _row(opcode_t::address_of, 4, 0, 0, 0, 24),        _row(opcode_t::zero, 4, 0, 0, 0, 2 << 8),
                                                            _row(opcode_t::load_immediate, 2, INT32, 0, 0, 20), _row(opcode_t::move, 3, 4, 0, 0, 0),
                                                            _row(opcode_t::call_function, 2, 2, 1, 0, 1 << 8), _row(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const instruction_t THROUGH_SIGNATURE_ONE_INT64[] = {_row(opcode_t::address_of, 0, 0, 0, 0, 32),
                                                         _row(opcode_t::function_make, 0, 0, 0, 0, 7),
                                                         _row(opcode_t::address_of, 4, 0, 0, 0, 16),
                                                         _row(opcode_t::zero, 4, 0, 0, 0, 1 << 8),
                                                         _row(opcode_t::load_immediate, 2, static_cast<uint8_t>(type_t::int64), 0, 0, 20),
                                                         _row(opcode_t::move, 3, 4, 0, 0, 0),
                                                         _row(opcode_t::call_function, 2, 2, 1, 0, 1 << 8),
                                                         _row(opcode_t::return_values, 2, 1, 0, 0, 0)};

    const _case_t CASES[] = {
        {"a `&mutable` field of the captures in the call that consumes the value", PINNED_FIELD, PYCO_SCRIPT_COUNT_OF(PINNED_FIELD), 5, false, bytecode::rule_t::element_pinned, 7, 0, nullptr},
        {"the captures `&mutable` in the call that consumes the value", PINNED_WHOLE, PYCO_SCRIPT_COUNT_OF(PINNED_WHOLE), 5, false, bytecode::rule_t::element_pinned, 6, 0, nullptr},
        {"d at a + b", D_PAST_THE_ARGUMENTS, PYCO_SCRIPT_COUNT_OF(D_PAST_THE_ARGUMENTS), 4, true, bytecode::rule_t::block_size, 0, 40, nullptr},
        {"d among the arguments", D_AMONG_THE_ARGUMENTS, PYCO_SCRIPT_COUNT_OF(D_AMONG_THE_ARGUMENTS), 4, false, bytecode::rule_t::reference_read, 3, 0, nullptr},
        {"captures spelled as a parameter", CAPTURES_AS_A_PARAMETER, PYCO_SCRIPT_COUNT_OF(CAPTURES_AS_A_PARAMETER), 2, false, bytecode::rule_t::make_signature, 1, 0, nullptr},
        {"a value passed across two records of one signature", ACROSS_TWO_RECORDS, PYCO_SCRIPT_COUNT_OF(ACROSS_TWO_RECORDS), 4, false, bytecode::rule_t::argument_reference, 4, 0, _signature_two_made_zero},
        {"a value called within its own record of one signature", WITHIN_ONE_RECORD, PYCO_SCRIPT_COUNT_OF(WITHIN_ONE_RECORD), 4, true, bytecode::rule_t::block_size, 0, 40, _signature_two_made_zero},
        {"an inline function called directly", CALLED_DIRECTLY, PYCO_SCRIPT_COUNT_OF(CALLED_DIRECTLY), 5, true, bytecode::rule_t::block_size, 0, 22, nullptr},
        {"captures of another record", CAPTURES_OF_ANOTHER_RECORD, PYCO_SCRIPT_COUNT_OF(CAPTURES_OF_ANOTHER_RECORD), 3, false, bytecode::rule_t::make_signature, 3, 0, nullptr},
        {"a call through a value of signature 1", THROUGH_SIGNATURE_ONE, PYCO_SCRIPT_COUNT_OF(THROUGH_SIGNATURE_ONE), 5, true, bytecode::rule_t::block_size, 0, 20, nullptr},
        {"the captures passed for its `&holder`", THROUGH_SIGNATURE_ONE_CAPTURES, PYCO_SCRIPT_COUNT_OF(THROUGH_SIGNATURE_ONE_CAPTURES), 5, false, bytecode::rule_t::argument_reference, 6, 0, nullptr},
        {"an int64 passed for its int32", THROUGH_SIGNATURE_ONE_INT64, PYCO_SCRIPT_COUNT_OF(THROUGH_SIGNATURE_ONE_INT64), 5, false, bytecode::rule_t::argument_type, 6, 0, nullptr},
    };
} // namespace

void function_values_hold_their_pins_and_records(test::context_t *context)
{
    for (const _case_t &held : CASES)
    {
        PYCO_SCRIPT_CHECK(context, _held(context, held));
    }
}
