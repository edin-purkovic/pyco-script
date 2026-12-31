// tests/vm/case_tests.cpp - a case's payload where it lies (plans/008-speed 02 S15): `load_case`, `case_address` and
// `make_case_of` of every scalar type, in an enum whose union begins at 4, 8 and 16, in one that counts what it holds
// and in an optional, each hand-built and run beside the evaluator and against what the values say.

#include "../bytecode/pairs.h"
#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    // What stands beside the scalar's case in the enum, and so where its union begins: two of the scalar, one and an
    // int64, a string and one, or a struct that a host laid out at 16.
    enum class shape_t : uint32_t
    {
        close,
        eight,
        counted,
        sixteen,
        shape_count,
    };

    struct laid_t
    {
        uint32_t size;
        uint32_t alignment;
    };
} // namespace

static uint32_t _up(uint32_t bytes, uint32_t alignment)
{
    return (bytes + alignment - 1) / alignment * alignment;
}

static instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
{
    return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
}

// Whether a value is equal to itself: every one but a float's NaN.
static bool _is_itself(type_t type, uint64_t bits)
{
    if (type == type_t::float32)
    {
        return (bits & 0x7FFFFFFF) <= 0x7F800000;
    }
    return type != type_t::float64 || (bits & 0x7FFFFFFFFFFFFFFF) <= 0x7FF0000000000000;
}

static bool _gives(test::context_t *context, const hand_function_t &function, const hand_memory_t &memory, uint64_t argument, core::view_t<const uint64_t> expected, const char *name)
{
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    if (!verify_hand(context->allocator, &function, 1, false, &program, &memory))
    {
        return false;
    }
    bool held = verifies_audited(context, &program, name) && vm_runs_alike(context, &program, 0, {&argument, 1}, limits, name);
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    const evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {&argument, 1}, limits, &outcome, evaluator::mode_t::checking);
    bool gives = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == expected.count;
    for (uint32_t index = 0; index < expected.count && gives; index++)
    {
        gives = outcome.results.data[index] == expected.data[index];
        if (!gives)
        {
            printf("%s of 0x%llx: result %u is 0x%llx, not 0x%llx\n", name, static_cast<unsigned long long>(argument), index, static_cast<unsigned long long>(outcome.results.data[index]), static_cast<unsigned long long>(expected.data[index]));
        }
    }
    if (ran != evaluator::ran_t::ran || outcome.trap != bytecode::trap_t::none)
    {
        printf("%s: ran %u, trap %u, broken %u\n", name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), static_cast<uint32_t>(outcome.broken));
    }
    held = held && gives;
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    return held;
}

// An enum { none, one(T), beside(...) } within a struct, its case `beside` first, then made `one` of the argument by
// `make_case_of`, and again after a second `beside`. What the four ways to read it give, of its own case and of the
// other, and whether it is the `one` that a payload's slot makes.
static bool _enum_program(test::context_t *context, type_t type, shape_t shape, uint64_t value)
{
    const uint32_t scalar = static_cast<uint32_t>(bytecode::scalar_size(type));
    const uint32_t field = static_cast<uint32_t>(type);
    const uint32_t string = bytecode::RECORD_BASE + 0;
    // Records: 0 a string, 1 one { T }, 2 none {}, 3 laid { int64, T }, a host's of 32 bytes at 16, 4 beside, 5 the
    // enum, 6 holder { int32, the enum }.
    const uint32_t ONE[] = {field};
    const uint32_t CLOSE[] = {field, field};
    const uint32_t EIGHT[] = {field, static_cast<uint32_t>(type_t::int64)};
    const uint32_t COUNTED[] = {string, field};
    const uint32_t LAID[] = {static_cast<uint32_t>(type_t::int64), field};
    const uint32_t SIXTEEN[] = {bytecode::RECORD_BASE + 3};
    const uint32_t LAID_LAYOUT[] = {32, 16, 0, 8};
    const uint32_t CASES[] = {bytecode::RECORD_BASE + 2, bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 4};
    const uint32_t HOLDER[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 5};
    hand_record_t beside = {{CLOSE, 2}};
    laid_t besides = {_up(2 * scalar, scalar), scalar};
    uint32_t last = scalar;
    if (shape == shape_t::eight)
    {
        beside = {{EIGHT, 2}};
        besides = {16, 8};
        last = 0;
    }
    else if (shape == shape_t::counted)
    {
        beside = {{COUNTED, 2}};
        besides = {_up(8 + scalar, 8), 8};
        last = 8;
    }
    else if (shape == shape_t::sixteen)
    {
        beside = {{SIXTEEN, 1}};
        besides = {32, 16};
        last = 8;
    }
    const hand_record_t records[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{ONE, 1}}, {{nullptr, 0}}, {.fields = {LAID, 2}, .layout = {LAID_LAYOUT, 4}}, beside, {{CASES, 3}, bytecode::record_kind_t::enumeration}, {{HOLDER, 2}}};
    const uint32_t alignment = besides.alignment > 4 ? besides.alignment : 4;
    const uint32_t payload = alignment;
    const uint32_t size = _up(payload + besides.size, alignment);
    const uint32_t place = alignment;
    const bool counts = shape == shape_t::counted;

    // The holder at 0, the second enum, the payload beside and the scalar's.
    const uint32_t second = _up(place + size, alignment);
    const uint32_t other = second + size;
    const uint32_t one = _up(other + besides.size, scalar);
    const uint32_t bytes = one + scalar;
    const bytecode::slot_t slots[] = {{slot_kind_t::memory, 6, 0}, {slot_kind_t::memory, 5, second}, {slot_kind_t::memory, 4, other}, {slot_kind_t::memory, 1, one}};
    const uint8_t t = static_cast<uint8_t>(type);
    // Constants: 0 the string "ab", in a record of its own.
    const core::string_view_t TEXTS[] = {core::text("ab")};
    const uint8_t STRING_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t constants[] = {{0, {STRING_BYTES, 8}}};
    // The host's struct, by its text form.
    const uint32_t own = type == type_t::int64 ? 0 : 1;
    const bytecode::text_child_input_t LAID_CHILDREN[] = {{core::text("first"), 0, 0}, {core::text("last"), own, 0}};
    const hand_text_form_t LAID_FORM = {bytecode::text_kind_t::structure, core::text("test.laid"), 3, {LAID_CHILDREN, 2}};
    const hand_text_form_t FORMS[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int64), {}}, own == 0 ? LAID_FORM : hand_text_form_t{bytecode::text_kind_t::scalar, {}, field, {}}, LAID_FORM};
    const uint32_t HOST_TYPES[] = {own + 1};
    hand_memory_t memory = {{records, 7}, {constants, 1}, {TEXTS, 1}, {FORMS, own + 2}};
    memory.host_types = {HOST_TYPES, 1};

    instruction_t code[48] = {};
    uint32_t at = 0;
    const uint8_t layout = bytecode::case_make_layout(payload, type, counts);
    const uint32_t made = (counts ? 5u : size) << 8 | 1;
    code[at++] = _row(opcode_t::address_of, 1, 0, 0, 0);
    code[at++] = _row(opcode_t::zero, 1, 0, 0, 6u << 8);
    code[at++] = _row(opcode_t::address_field, 2, 1, 0, place);
    code[at++] = _row(opcode_t::address_of, 3, 0, 0, other);
    code[at++] = _row(opcode_t::zero, 3, 0, 0, 4u << 8);
    code[at++] = _row(opcode_t::store_frame, 0, t, 0, other + last);
    if (shape == shape_t::close)
    {
        code[at++] = _row(opcode_t::store_frame, 0, t, 0, other);
    }
    if (counts)
    {
        code[at++] = _row(opcode_t::address_field, 4, 3, 0, 0);
        code[at++] = _row(opcode_t::copy_constant, 4, 0, 0, 0);
    }
    code[at++] = _row(opcode_t::make_case, 2, 3, 0, 4u << 8);
    code[at++] = _row(opcode_t::make_case_of, 2, 0, layout, made);
    code[at++] = _row(opcode_t::make_case, 2, 3, 0, 4u << 8);
    code[at++] = _row(opcode_t::load_case, 16, 2, t, bytecode::case_load_word({.which = 1, .place = 0, .field = payload}));
    code[at++] = _row(opcode_t::load_case, 17, 2, t, bytecode::case_load_word({.which = 2, .place = 0, .field = payload + last}));
    code[at++] = _row(opcode_t::make_case_of, 2, 0, layout, made);
    code[at++] = _row(opcode_t::load_frame, 10, static_cast<uint8_t>(type_t::uint32), 0, place);
    code[at++] = _row(opcode_t::load_case, 11, 1, t, bytecode::case_load_word({.which = 1, .place = place, .field = payload}));
    code[at++] = _row(opcode_t::load_case, 12, 2, t, bytecode::case_load_word({.which = 2, .place = 0, .field = payload + last}));
    code[at++] = _row(opcode_t::case_address, 5, 2, static_cast<uint8_t>(payload), 1u << 8 | 1);
    code[at++] = _row(opcode_t::case_address, 6, 2, static_cast<uint8_t>(payload), 4u << 8 | 2);
    code[at++] = _row(opcode_t::load_through, 13, 5, t, 0);
    code[at++] = _row(opcode_t::load_through, 14, 6, t, last);
    code[at++] = _row(opcode_t::address_of, 7, 0, 0, second);
    code[at++] = _row(opcode_t::address_of, 8, 0, 0, one);
    code[at++] = _row(opcode_t::zero, 8, 0, 0, 1u << 8);
    code[at++] = _row(opcode_t::store_frame, 0, t, 0, one);
    code[at++] = _row(opcode_t::make_case, 7, 8, 0, 1u << 8);
    code[at++] = _row(opcode_t::equal_records, 15, 7, 2, 5u << 8);
    code[at++] = _row(opcode_t::return_values, 10, 8, 0, 0);
    PYCO_SCRIPT_CHECK(context, at <= PYCO_SCRIPT_COUNT_OF(code));

    const type_t parameters[] = {type};
    const type_t results[] = {type_t::uint32, type, type, type, type, type_t::boolean, type, type};
    const uint64_t expected[] = {1, value, 0, value, 0, _is_itself(type, value) ? 1u : 0u, 0, value};
    const hand_function_t function = {.name = "cases", .parameters = {parameters, 1}, .results = {results, 8}, .write_back_count = 0, .frame_size = 18, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, at}, .name_range = {}, .modes = {}, .slots = {slots, 4}, .memory_size = bytes, .counted_first = 0, .counted_count = counts ? 3u : 0u};
    char name[96] = {};
    snprintf(name, sizeof(name), "a case of %.*s, its union at %u", static_cast<int>(bytecode::type_name(type).length), bytecode::type_name(type).data, payload);
    return _gives(context, function, memory, value, {expected, 8}, name);
}

// An optional of the argument by `make_case_of`: its value, its presence, and whether it is the one that a payload's
// slot makes.
static bool _optional_program(test::context_t *context, type_t type, uint64_t value)
{
    const uint32_t scalar = static_cast<uint32_t>(bytecode::scalar_size(type));
    // Records: 0 some { T }, 1 the optional.
    const uint32_t SOME[] = {static_cast<uint32_t>(type)};
    const uint32_t MAYBE[] = {bytecode::RECORD_BASE + 0};
    const hand_record_t records[] = {{{SOME, 1}}, {{MAYBE, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t memory = {{records, 2}, {}};
    const uint32_t size = _up(scalar + 1, scalar);
    const uint32_t some = 2 * size;
    const bytecode::slot_t slots[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 1, size}, {slot_kind_t::memory, 0, some}};
    const uint8_t t = static_cast<uint8_t>(type);
    const instruction_t code[] = {
        _row(opcode_t::address_of, 1, 0, 0, 0),
        _row(opcode_t::make_case_of, 1, 0, bytecode::case_make_layout(0, type, false), size << 8 | bytecode::OPTIONAL_SOME),
        _row(opcode_t::load_frame, 3, t, 0, 0),
        _row(opcode_t::load_frame, 4, static_cast<uint8_t>(type_t::boolean), 0, scalar),
        _row(opcode_t::address_of, 2, 0, 0, size),
        _row(opcode_t::address_of, 6, 0, 0, some),
        _row(opcode_t::zero, 6, 0, 0, 0u << 8),
        _row(opcode_t::store_frame, 0, t, 0, some),
        _row(opcode_t::make_case, 2, 6, 0, 0u << 8),
        _row(opcode_t::equal_records, 5, 1, 2, 1u << 8),
        _row(opcode_t::return_values, 3, 3, 0, 0),
    };
    const type_t parameters[] = {type};
    const type_t results[] = {type, type_t::boolean, type_t::boolean};
    const uint64_t expected[] = {value, 1, _is_itself(type, value) ? 1u : 0u};
    const hand_function_t function = {.name = "some", .parameters = {parameters, 1}, .results = {results, 3}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, PYCO_SCRIPT_COUNT_OF(code)}, .name_range = {}, .modes = {}, .slots = {slots, 3}, .memory_size = some + scalar};
    char name[96] = {};
    snprintf(name, sizeof(name), "an optional of %.*s", static_cast<int>(bytecode::type_name(type).length), bytecode::type_name(type).data);
    return _gives(context, function, memory, value, {expected, 3}, name);
}

// The bytes of an enum { none, one(T), beside(T, T) }, or of an optional, that `make_case_of` writes where others
// stood: the tag, or the presence, the value, and zeros everywhere else, by the VM and by the evaluator. Nothing that a
// script does shows what lies behind a payload, so its bytes do.
static bool _writes_the_rest_zero(test::context_t *context, type_t type, bool optional, uint64_t value)
{
    const uint32_t scalar = static_cast<uint32_t>(bytecode::scalar_size(type));
    const uint32_t field = static_cast<uint32_t>(type);
    // Records: 0 one { T }, 1 none {}, 2 beside { T, T }, 3 the enum, 4 the optional's some { T }, 5 the optional.
    const uint32_t FIELDS[] = {field, field};
    const uint32_t CASES[] = {bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 2};
    const uint32_t MAYBE[] = {bytecode::RECORD_BASE + 4};
    const hand_record_t records[] = {{{FIELDS, 1}}, {{nullptr, 0}}, {{FIELDS, 2}}, {{CASES, 3}, bytecode::record_kind_t::enumeration}, {{FIELDS, 1}}, {{MAYBE, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t memory = {{records, 6}, {}};
    const uint32_t alignment = scalar > 4 ? scalar : 4;
    const uint32_t payload = optional ? 0 : alignment;
    const uint32_t size = optional ? _up(scalar + 1, scalar) : _up(payload + 2 * scalar, alignment);
    const instruction_t code[] = {
        _row(opcode_t::make_case_of, 1, 0, bytecode::case_make_layout(payload, type, false), size << 8 | 1),
        _row(opcode_t::return_values, 0, 0, 0, 0),
    };
    const type_t parameters[] = {type, type_t::address};
    const bytecode::parameter_mode_t modes[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::value};
    const bytecode::slot_t slots[] = {{slot_kind_t::result, optional ? 5u : 3u, 0}};
    const hand_function_t function = {.name = "bytes", .parameters = {parameters, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, 2}, .name_range = {}, .modes = {modes, 2}, .slots = {slots, 1}, .memory_size = 0};
    bytecode::verified_program_t program = {};
    if (!verify_hand(context->allocator, &function, 1, false, &program, &memory))
    {
        return false;
    }
    alignas(8) uint8_t expected[32] = {};
    expected[optional ? scalar : 0] = 1;
    memcpy(expected + payload, &value, scalar); // a register's low bytes, as every machine that this runs on has them
    alignas(8) uint8_t area[32] = {};
    memset(area, 0xAB, size);
    vm::context_t machine = {};
    bool held = vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine);
    const uint64_t arguments[] = {value, reinterpret_cast<uint64_t>(area)};
    uint64_t results[1] = {};
    held = held && vm::run(&machine, &program, 0, {arguments, 2}, results) == vm::ran_t::returned && memcmp(area, expected, size) == 0;
    vm::destroy(&machine);
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    held = held && evaluator::run(bytecode::program(&program), 0, {arguments, 2}, {.recursion_limit = 16, .step_budget = 100}, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran && outcome.areas.count >= size &&
           memcmp(outcome.areas.data, expected, size) == 0;
    if (!held)
    {
        printf("%s of %.*s: its bytes differ\n", optional ? "an optional" : "a case", static_cast<int>(bytecode::type_name(type).length), bytecode::type_name(type).data);
    }
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    return held;
}

void a_payload_is_read_and_made_where_it_lies(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t programs = 0;
    for (uint32_t index = 0; index < bytecode::TYPE_COUNT; index++)
    {
        const type_t type = static_cast<type_t>(index);
        uint64_t values[SAMPLES] = {};
        const uint32_t count = sample_values(type, &random, values);
        bool held = true;
        for (uint32_t sample = 0; sample < count && held; sample++)
        {
            for (uint32_t shape = 0; shape < static_cast<uint32_t>(shape_t::shape_count) && held; shape++, programs++)
            {
                held = _enum_program(context, type, static_cast<shape_t>(shape), values[sample]);
            }
            held = held && _optional_program(context, type, values[sample]) && _writes_the_rest_zero(context, type, false, values[sample]) && _writes_the_rest_zero(context, type, true, values[sample]);
            programs += 3;
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
    printf("pyco-script-vm-tests: a case's payload where it lies: %u programs\n", programs);
}

#define PYCO_SCRIPT_STATES                                                                                                                                                                                                             \
    "spot :: struct { x int, y int }\n\nstate :: enum { idle, at(place spot, n int), named(name string, n int), many(count int), much(count int64), flag(on bool) }\n\nmain :: function() int {\n    return f(1)\n}\n\n"

void a_payloads_enum_is_held_while_it_is_read(test::context_t *context)
{
    // S16: an enum whose payload is read in place lasts until the last read of it, whatever its own last use is.
    static const struct
    {
        const char *name;
        const char *text;
        uint64_t result;
    } PROGRAMS[] = {
        // The binding is the enum's own last use, and two strings are made before the payload's last.
        {"a local whose last use of its own binds its payload",
         PYCO_SCRIPT_STATES "f :: function(n int) int {\n    s := state.named(\"ab{n}\", n)\n    total := 0\n    if s is .named(name, k) {\n        t := \"cd{k}\"\n        u := t + \"x\"\n"
                            "        total = name.length() * 100 + u.length() * 10 + int(name.byte(2)) + k\n    }\n    return total\n}\n",
         390},
        {"the same, made in each round of a loop",
         PYCO_SCRIPT_STATES "f :: function(n int) int {\n    total := 0\n    for index in 0 ..< 3 {\n        s := state.named(\"ab{index}\", index * n)\n        if s is .named(name, k) {\n            t := \"cd{k}\"\n"
                            "            total = total * 10 + name.length() + t.length() - 3 + k\n        }\n    }\n    return total\n}\n",
         345},
        {"the payload read, then its enum given away",
         PYCO_SCRIPT_STATES "take :: function(s state) int {\n    return match s {\n        .named(name, k) => name.length() + k\n        _ => 0\n    }\n}\n\nf :: function(n int) int {\n    s := state.named(\"ab{n}\", n)\n"
                            "    if s is .named(name, k) {\n        first := name.length() * 10 + k\n        return first * 10 + take(s)\n    }\n    return 0\n}\n",
         314},
        {"the payload lent beside its enum, which the call writes",
         PYCO_SCRIPT_STATES "put :: function(name string, &mutable s state) int {\n    s = state.named(name + name, 7)\n    return name.length()\n}\n\nf :: function(n int) int {\n    s := state.named(\"ab{n}\", n)\n"
                            "    first := match s {\n        .named(name, _) => put(name, &mutable s)\n        _ => 0\n    }\n    return match s {\n        .named(name, k) => first * 100 + name.length() * 10 + k\n        _ => 0\n    }\n}\n",
         367},
        {"a case of a scalar made over one that holds a string",
         PYCO_SCRIPT_STATES "f :: function(n int) int {\n    all := [state.named(\"ab{n}\", n), state.many(n)]\n    for &mutable one in all {\n        if one is .named(name, k) { one = state.many(name.length() * 10 + k) }\n    }\n"
                            "    return match all[0] {\n        .many(count) => count\n        _ => 0\n    }\n}\n",
         31},
        // Past what `load_case` has room for, its address is made.
        {"an enum far in its struct",
         PYCO_SCRIPT_STATES "far :: struct { cells [5000]int, now state, last state }\n\nf :: function(n int) int {\n    held := far{}\n    held.now = state.many(n + 4)\n    held.last = state.much(int64(n + 5))\n"
                            "    a := match held.now {\n        .many(k) => k\n        _ => 0\n    }\n    b := match held.last {\n        .much(k) => int(k)\n        _ => 0\n    }\n    c := match held.last {\n        .many(k) => k + 1\n        _ => 3\n    }\n    return a * 100 + b * 10 + c\n}\n",
         563},
        {"every element's payload, some changed in their round",
         PYCO_SCRIPT_STATES "f :: function(n int) int {\n    all := [state.many(n), state.flag(true), state.named(\"abc\", 2), state.much(5), state.at(spot { .x = 3, .y = 4 }, 5), state.idle]\n    total := 0\n"
                            "    for &mutable one in all {\n        match one {\n            .many(count) => { one = state.many(count + 1) }\n            .flag(on) => { total += if on then 10 else 0 }\n"
                            "            .named(name, k) => { one = state.named(name + \"d\", k + 1) }\n            .much(count) => { total += int(count) }\n            .at(place, k) => { one = state.at(spot { .x = place.y, .y = place.x }, k) }\n"
                            "            .idle => { one = state.flag(false) }\n        }\n    }\n    for &one in all {\n        total = total * 3 + match one {\n            .many(count) => count\n            .flag(on) => (if on then 2 else 1)\n"
                            "            .named(name, k) => name.length() + k\n            .much(count) => int(count)\n            .at(place, k) => place.x * 100 + place.y * 10 + k\n            .idle => 1000\n        }\n    }\n    return total\n}\n",
         // 15, then by threes: 47, 143, 436, 1313, 4374, 13123
         13123},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        runs_to(context, PROGRAMS[index].name, PROGRAMS[index].text, PROGRAMS[index].result, bytecode::trap_t::none);
    }
}
