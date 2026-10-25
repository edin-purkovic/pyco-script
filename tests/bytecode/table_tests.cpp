// tests/bytecode/table_tests.cpp - the opcode table (plans/003 07 R1, R3): each row's trap kinds against core's
// evaluator, the table against the IR's, operation by operation and type by type, and the two pages. Over operands at
// each type's edges and at random:
// - every kind a row gives is one the evaluator reports for some operands of its types, and the evaluator reports no
//   other (G3's rule, as 06's table case holds the IR's);
// - every operation the IR holds, of every type it takes, is one row's, which computes what core does with the IR's
//   kinds, bit for bit and trap for trap, or a conversion whose canonical bits are the same for every value of its
//   source, which is free; so the free set is derived, never listed, and no row is orphaned. Its trap kinds, over its
//   types, are the IR row's.

#include "cases.h"

#include <pyco/src/ir/ir.h>

#include <stdio.h>

using namespace pyco;
using bytecode::format_t;
using bytecode::type_class_t;
using bytecode::type_t;

static const uint32_t SAMPLES = 48; // the edges, at most 28, and the random ones
static const uint32_t RANDOM_SAMPLES = 8;

static uint32_t _width(type_t type)
{
    switch (type)
    {
    case type_t::int8:
    case type_t::uint8:
        return 8;
    case type_t::int16:
    case type_t::uint16:
        return 16;
    case type_t::int32:
    case type_t::uint32:
        return 32;
    default:
        return 64;
    }
}

static uint64_t _canonical(type_t type, uint64_t bits)
{
    if (type == type_t::boolean)
    {
        return bits & 1;
    }
    if (type == type_t::float32)
    {
        return bits & UINT32_MAX;
    }
    uint32_t width = _width(type);
    if (!bytecode::is_integer(type) || width == 64)
    {
        return bits;
    }
    uint64_t mask = (1ull << width) - 1;
    uint64_t low = bits & mask;
    return bytecode::is_signed(type) && (low >> (width - 1)) != 0 ? (low | ~mask) : low;
}

// A type's samples, canonical: its edges, the shift counts about its width, values about every narrower type's range
// and an integer's about a float's, then random bits.
static uint32_t _samples(type_t type, test::random_t *random, uint64_t *samples)
{
    uint32_t count = 0;
    if (type == type_t::boolean)
    {
        samples[count++] = 0;
        samples[count++] = 1;
        return count;
    }
    if (bytecode::is_float(type))
    {
        const double values[] = {0.0, -0.0, 1.0, -1.0, 0.5, -1.5, 127.5, 128.0, -129.0, 255.5, 256.0, 32768.0, 65536.0, 2147483648.0, -2147483649.0, 4294967296.0, 9.3e18, 1.9e19, -9.3e18, 1e30, 3.5e38, 1e300,
                                 __builtin_inf(), -__builtin_inf(), __builtin_nan("")};
        for (double value : values)
        {
            samples[count++] = type == type_t::float32 ? core::bits_of(static_cast<float>(value)) : core::bits_of(value);
        }
        // NaNs other than the canonical one, which a register holds after `bit_cast` from an integer: one with a
        // payload, a signaling one and a negative one. A NaN's bit_cast to an integer gives the canonical NaN's bits
        // (03), so with them no seed can find such a bit_cast free.
        const uint64_t nans32[] = {0x7FC00001, 0x7F800001, 0xFFC00000};
        const uint64_t nans64[] = {0x7FF8000000000001, 0x7FF0000000000001, 0xFFF8000000000000};
        for (uint32_t index = 0; index < 3; index++)
        {
            samples[count++] = type == type_t::float32 ? nans32[index] : nans64[index];
        }
    }
    else
    {
        uint64_t width = _width(type);
        bool is_signed = bytecode::is_signed(type);
        uint64_t maximum = is_signed ? (width == 64 ? INT64_MAX : (1ull << (width - 1)) - 1) : (width == 64 ? UINT64_MAX : (1ull << width) - 1);
        uint64_t minimum = is_signed ? ~maximum : 0;
        const uint64_t values[] = {0, 1, 2, 3, ~0ull, ~1ull, maximum, maximum - 1, minimum, minimum + 1, width - 1, width, width + 1, 127, 128, 255, 256, 32767, 32768, 65535, 65536, 2147483647, 2147483648ull, 4294967295ull};
        for (uint64_t value : values)
        {
            samples[count++] = _canonical(type, value);
        }
    }
    for (uint32_t index = 0; index < RANDOM_SAMPLES; index++)
    {
        samples[count++] = _canonical(type, test::next(random));
    }
    return count;
}

// The concrete types of a class, in order.
static uint32_t _types_of(type_class_t type_class, type_t *types)
{
    uint32_t count = 0;
    for (uint32_t index = 0; index < bytecode::TYPE_COUNT; index++)
    {
        if (bytecode::in_class(type_class, static_cast<type_t>(index)))
        {
            types[count++] = static_cast<type_t>(index);
        }
    }
    return count;
}

static bool _value_form(format_t format)
{
    return format == format_t::abc || format == format_t::abc_count || format == format_t::abcd || format == format_t::ab;
}

// ---- traps against the evaluator ------------------------------------------------------------------------------------

struct _trap_check_t
{
    test::random_t random;
    uint32_t reported; // every TRAP_* bit the evaluator reported for the row
    bool foreign;      // it reported one the row does not give
    uint32_t evaluations;
};

static void _evaluate(_trap_check_t *check, const bytecode::opcode_info_t &info, const uint64_t *operands, uint32_t count)
{
    uint64_t result = 0;
    core::scalar_trap_t trap = core::evaluate(info.evaluation, info.kind, info.other, {.data = operands, .count = count}, &result);
    check->evaluations++;
    if (trap != core::scalar_trap_t::none)
    {
        uint32_t bit = bytecode::trap_bit(bytecode::trap_of(trap));
        check->reported |= bit;
        check->foreign = check->foreign || (info.traps & bit) == 0;
    }
}

// Every operand of each type the row takes, as its format reads them: a value and a count of every integer type, three
// of one type, an immediate canonical for the row's type, or a short one as its class extends it.
static void _check_row(_trap_check_t *check, bytecode::opcode_t opcode)
{
    const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
    type_t types[bytecode::TYPE_COUNT] = {};
    uint32_t type_count = _types_of(info.operands, types);
    uint64_t first[SAMPLES] = {};
    uint64_t second[SAMPLES] = {};
    for (uint32_t type_index = 0; type_index < type_count; type_index++)
    {
        uint32_t count = _samples(types[type_index], &check->random, first);
        switch (info.format)
        {
        case format_t::ab:
            for (uint32_t index = 0; index < count; index++)
            {
                _evaluate(check, info, first + index, 1);
            }
            break;
        case format_t::abc:
        case format_t::abcd:
        case format_t::ab_immediate:
        case format_t::branch_registers:
        case format_t::branch_registers_unless:
            for (uint32_t left = 0; left < count; left++)
            {
                for (uint32_t right = 0; right < count; right++)
                {
                    const uint64_t operands[3] = {first[left], first[right], first[right]};
                    _evaluate(check, info, operands, info.format == format_t::abcd ? 3 : 2);
                }
            }
            break;
        case format_t::abc_count:
            for (uint32_t count_index = static_cast<uint32_t>(type_t::int8); count_index <= static_cast<uint32_t>(type_t::uint64); count_index++)
            {
                uint32_t counts = _samples(static_cast<type_t>(count_index), &check->random, second);
                for (uint32_t value = 0; value < count; value++)
                {
                    for (uint32_t shifted = 0; shifted < counts; shifted++)
                    {
                        const uint64_t operands[2] = {first[value], second[shifted]};
                        _evaluate(check, info, operands, 2);
                    }
                }
            }
            break;
        case format_t::branch_short:
        {
            const uint16_t shorts[] = {0, 1, 2, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0xFFFE};
            for (uint32_t value = 0; value < count; value++)
            {
                for (uint16_t bits : shorts)
                {
                    bytecode::instruction_t instruction = {.opcode = opcode, .a = 0, .b = static_cast<uint8_t>(bits), .c = static_cast<uint8_t>(bits >> 8), .d = 0, .word = 0};
                    const uint64_t operands[2] = {first[value], bytecode::short_immediate(instruction)};
                    _evaluate(check, info, operands, 2);
                }
            }
            break;
        }
        default:
            break;
        }
    }
}

void the_table_traps_as_the_evaluator_does(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        if (!info.evaluated)
        {
            // Only a step, a call and `trap` raise a trap no evaluator computes: the limits' and `assert`'s.
            bool control = opcode == bytecode::opcode_t::step || opcode == bytecode::opcode_t::call || opcode == bytecode::opcode_t::trap;
            PYCO_CHECK(context, control || info.traps == 0);
            continue;
        }
        _trap_check_t check = {.random = random, .reported = 0, .foreign = false, .evaluations = 0};
        _check_row(&check, opcode);
        random = check.random;
        bool held = check.evaluations > 0 && !check.foreign && check.reported == info.traps;
        if (!held)
        {
            printf("%.*s: its row gives traps 0x%x, and the evaluator reported 0x%x over %u evaluations\n", static_cast<int>(info.name.length), info.name.data, info.traps, check.reported, check.evaluations);
        }
        PYCO_CHECK(context, held);
    }
}

// ---- the table against the IR's -------------------------------------------------------------------------------------

static type_t _bytecode_type(ir::type_t type)
{
    return static_cast<type_t>(static_cast<uint32_t>(ir::scalar_kind(type)));
}

static bool _takes(ir::operand_types_t types, ir::type_t type)
{
    switch (types)
    {
    case ir::operand_types_t::none:
        return false;
    case ir::operand_types_t::integers:
        return ir::is_integer(type);
    case ir::operand_types_t::signed_integers:
        return ir::is_signed(type);
    case ir::operand_types_t::floats:
        return ir::is_float(type);
    case ir::operand_types_t::numeric:
        return ir::is_integer(type) || ir::is_float(type);
    case ir::operand_types_t::scalars:
        return ir::is_scalar(type);
    case ir::operand_types_t::bools:
        return ir::same(type, ir::TYPE_BOOL);
    }
    return false;
}

// One operation of the IR at its types: its form, its evaluation and kinds, and what its result is.
struct _pair_t
{
    const ir::operation_info_t *operation;
    ir::opcode_t opcode;
    type_t operand; // a conversion's source; a shift's value
    type_t count;   // a shift's count
    type_t result;  // bool for a comparison
    bool swapped;   // `>` and `>=`, which bytecode computes as `<` and `<=` swapped
    core::operation_t bytecode_evaluation;
};

// Whether a row computes the pair, every sample alike in result bits and in trap.
static bool _computes(const _pair_t &pair, const bytecode::opcode_info_t &info, test::random_t *random)
{
    uint64_t first[SAMPLES] = {};
    uint64_t second[SAMPLES] = {};
    uint32_t count = _samples(pair.operand, random, first);
    uint32_t others = pair.operation->form == ir::form_t::shift ? _samples(pair.count, random, second) : (pair.operation->form == ir::form_t::unary || pair.operation->form == ir::form_t::conversion ? 1 : count);
    if (pair.operation->form != ir::form_t::shift)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            second[index] = first[index];
        }
    }
    core::scalar_kind_t kind = core::scalar_kind_t(static_cast<uint32_t>(pair.operation->form == ir::form_t::conversion ? pair.result : pair.operand));
    core::scalar_kind_t other = core::scalar_kind_t(static_cast<uint32_t>(pair.operation->form == ir::form_t::conversion ? pair.operand : (pair.operation->form == ir::form_t::shift ? pair.count : pair.operand)));
    uint32_t operand_count = pair.operation->form == ir::form_t::unary || pair.operation->form == ir::form_t::conversion ? 1 : (pair.operation->form == ir::form_t::ternary ? 3 : 2);
    for (uint32_t left = 0; left < count; left++)
    {
        for (uint32_t right = 0; right < others; right++)
        {
            const uint64_t operands[3] = {first[left], second[right], second[right]};
            uint64_t expected = 0;
            core::scalar_trap_t expected_trap = core::evaluate(pair.operation->evaluation, kind, other, {.data = operands, .count = operand_count}, &expected);
            const uint64_t swapped[3] = {second[right], first[left], 0};
            uint64_t found = 0;
            core::scalar_trap_t found_trap = core::evaluate(info.evaluation, info.kind, info.other, {.data = pair.swapped ? swapped : operands, .count = operand_count}, &found);
            if (expected_trap != found_trap || (expected_trap == core::scalar_trap_t::none && expected != found))
            {
                return false;
            }
        }
    }
    return true;
}

// Whether a conversion's canonical bits are its source's for every sample, so it is no instruction.
static bool _free(const _pair_t &pair, test::random_t *random)
{
    uint64_t samples[SAMPLES] = {};
    uint32_t count = _samples(pair.operand, random, samples);
    for (uint32_t index = 0; index < count; index++)
    {
        uint64_t result = 0;
        core::scalar_trap_t trap = core::evaluate(pair.operation->evaluation, core::scalar_kind_t(static_cast<uint32_t>(pair.result)), core::scalar_kind_t(static_cast<uint32_t>(pair.operand)), {.data = samples + index, .count = 1}, &result);
        if (trap != core::scalar_trap_t::none || result != samples[index])
        {
            return false;
        }
    }
    return true;
}

static bool _is_conversion(core::operation_t operation)
{
    return operation == core::operation_t::convert || operation == core::operation_t::saturating_convert || operation == core::operation_t::wrapping_convert || operation == core::operation_t::bit_cast;
}

struct _agreement_t
{
    test::random_t random;
    bool chosen[1024];
    uint32_t pairs;
    uint32_t free;
    bool held;
    core::string_builder_t *free_pairs; // the operation's free conversions, as `source->target`, for its line
};

// The pair's one row, or that it is free: printed when neither, or when several rows compute it.
static void _agree(_agreement_t *agreement, const _pair_t &pair, uint32_t *traps)
{
    agreement->pairs++;
    bool conversion = pair.operation->form == ir::form_t::conversion;
    if (conversion && _free(pair, &agreement->random))
    {
        agreement->free++;
        core::string_builder_t *out = agreement->free_pairs;
        agreement->held = agreement->held && core::append_byte(out, ' ') && core::append(out, bytecode::type_name(pair.operand)) && core::append(out, core::text("->")) && core::append(out, bytecode::type_name(pair.result));
        return;
    }
    uint32_t matches = 0;
    uint32_t found = UINT32_MAX;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        const bytecode::opcode_info_t &info = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index));
        if (!info.evaluated || !_value_form(info.format))
        {
            continue;
        }
        bool evaluation = conversion ? _is_conversion(info.evaluation) : info.evaluation == pair.bytecode_evaluation;
        bool result = bytecode::in_class(info.result, pair.result);
        bool operand = bytecode::in_class(info.operands, pair.operand);
        if (evaluation && result && operand && _computes(pair, info, &agreement->random))
        {
            matches++;
            found = index;
        }
    }
    if (matches != 1)
    {
        printf("%.*s of %.*s to %.*s: %u rows compute it\n", static_cast<int>(pair.operation->name.length), pair.operation->name.data, static_cast<int>(bytecode::type_name(pair.operand).length), bytecode::type_name(pair.operand).data,
               static_cast<int>(bytecode::type_name(pair.result).length), bytecode::type_name(pair.result).data, matches);
        agreement->held = false;
        return;
    }
    agreement->chosen[found] = true;
    *traps |= bytecode::opcode_info(static_cast<bytecode::opcode_t>(found)).traps;
}

void the_table_agrees_with_the_irs(test::context_t *context)
{
    static _agreement_t agreement = {};
    core::string_builder_t free_pairs = {.bytes = {.allocator = context->allocator}};
    agreement = {.random = {.state = test::seed(context)}, .chosen = {}, .pairs = 0, .free = 0, .held = true, .free_pairs = &free_pairs};
    PYCO_REQUIRE(context, bytecode::opcode_count() <= PYCO_COUNT_OF(agreement.chosen));
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        ir::opcode_t opcode = static_cast<ir::opcode_t>(index);
        const ir::operation_info_t &info = ir::operation_info(opcode);
        if (!info.evaluated)
        {
            continue;
        }
        uint32_t traps = 0;
        // `>` and `>=` are `<` and `<=` swapped.
        core::operation_t evaluation = info.evaluation == core::operation_t::greater ? core::operation_t::less : (info.evaluation == core::operation_t::greater_equal ? core::operation_t::less_equal : info.evaluation);
        bool swapped = evaluation != info.evaluation;
        for (uint32_t type_index = ir::TYPE_BOOL._value; type_index < ir::TYPE_COUNT; type_index++)
        {
            ir::type_t type = {type_index};
            if (info.form == ir::form_t::conversion)
            {
                for (uint32_t from_index = ir::TYPE_BOOL._value; from_index < ir::TYPE_COUNT; from_index++)
                {
                    ir::type_t from = {from_index};
                    if (_takes(info.operand_types, from) && ir::converts(opcode, from, type))
                    {
                        _agree(&agreement, {.operation = &info, .opcode = opcode, .operand = _bytecode_type(from), .count = type_t::int64, .result = _bytecode_type(type), .swapped = false, .bytecode_evaluation = evaluation}, &traps);
                    }
                }
                continue;
            }
            if (!_takes(info.operand_types, type))
            {
                continue;
            }
            type_t result = info.form == ir::form_t::comparison ? type_t::boolean : _bytecode_type(type);
            if (info.form == ir::form_t::shift)
            {
                for (uint32_t count_index = static_cast<uint32_t>(type_t::int8); count_index <= static_cast<uint32_t>(type_t::uint64); count_index++)
                {
                    _agree(&agreement, {.operation = &info, .opcode = opcode, .operand = _bytecode_type(type), .count = static_cast<type_t>(count_index), .result = result, .swapped = false, .bytecode_evaluation = evaluation}, &traps);
                }
                continue;
            }
            _agree(&agreement, {.operation = &info, .opcode = opcode, .operand = _bytecode_type(type), .count = type_t::int64, .result = result, .swapped = swapped, .bytecode_evaluation = evaluation}, &traps);
        }
        if (traps != info.traps)
        {
            printf("%.*s: the IR's row gives traps 0x%x, and its opcodes 0x%x\n", static_cast<int>(info.name.length), info.name.data, info.traps, traps);
            agreement.held = false;
        }
        // Each conversion's free pairs, derived, on a line of its own for the note and the audit to read.
        if (free_pairs.bytes.count > 0)
        {
            printf("pyco-bytecode-tests: free %.*s:%.*s\n", static_cast<int>(info.name.length), info.name.data, static_cast<int>(free_pairs.bytes.count), free_pairs.bytes.data);
            core::clear(&free_pairs);
        }
    }
    // Every value row computes some pair of the IR's.
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        const bytecode::opcode_info_t &info = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index));
        if (info.evaluated && _value_form(info.format) && !agreement.chosen[index])
        {
            printf("%.*s computes no operation of the IR's\n", static_cast<int>(info.name.length), info.name.data);
            agreement.held = false;
        }
    }
    printf("%s: %u pairs of the IR's operations and types, %u of them free conversions\n", "pyco-bytecode-tests", agreement.pairs, agreement.free);
    core::destroy(&free_pairs);
    PYCO_CHECK(context, agreement.held);
}

// ---- the pages ------------------------------------------------------------------------------------------------------

void the_pages_hold_their_rows(test::context_t *context)
{
    // Each row has a code on its page, the next in the table's order, and the page gives the row back; `extended` is
    // primary, and every extended row is of a format the extended encoding has (R3).
    uint32_t counts[2] = {};
    bool held = true;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
        const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
        uint32_t page = static_cast<uint32_t>(info.page);
        bytecode::opcode_t found = bytecode::opcode_t::extended;
        held = held && info.code == counts[page] && bytecode::opcode_at(info.page, info.code, &found) && found == opcode;
        counts[page]++;
        held = held && (info.page == bytecode::page_t::primary || info.format == format_t::ab || info.format == format_t::abc || info.format == format_t::abc_count);
    }
    PYCO_CHECK(context, held);
    PYCO_CHECK(context, counts[0] == bytecode::page_count(bytecode::page_t::primary) && counts[1] == bytecode::page_count(bytecode::page_t::extended));
    PYCO_CHECK(context, bytecode::opcode_info(bytecode::opcode_t::extended).page == bytecode::page_t::primary);
    bytecode::opcode_t none = bytecode::opcode_t::extended;
    PYCO_CHECK(context, counts[0] == 256 || !bytecode::opcode_at(bytecode::page_t::primary, static_cast<uint8_t>(counts[0]), &none));
    PYCO_CHECK(context, counts[1] == 256 || !bytecode::opcode_at(bytecode::page_t::extended, static_cast<uint8_t>(counts[1]), &none));
    // The counts, for the note to record, with the primary codes left for M4.
    printf("pyco-bytecode-tests: %u opcodes: %u primary, %u of 256 codes left; %u extended\n", bytecode::opcode_count(), counts[0], 256 - counts[0], counts[1]);
}

void types_and_traps_are_the_irs(test::context_t *context)
{
    // The traps by name and in order, and the types in core's order with their spellings (03).
    PYCO_CHECK_EQUAL(context, bytecode::TRAP_COUNT, static_cast<uint32_t>(ir::trap_t::stack_overflow) + 1);
    for (uint32_t index = 0; index < bytecode::TRAP_COUNT; index++)
    {
        PYCO_CHECK(context, core::equal(bytecode::trap_name(static_cast<bytecode::trap_t>(index)), ir::trap_name(static_cast<ir::trap_t>(index))));
        PYCO_CHECK_EQUAL(context, bytecode::trap_bit(static_cast<bytecode::trap_t>(index)), ir::trap_bit(static_cast<ir::trap_t>(index)));
    }
    for (uint32_t index = ir::TYPE_BOOL._value; index < ir::TYPE_COUNT; index++)
    {
        ir::type_t type = {index};
        PYCO_CHECK(context, core::equal(bytecode::type_name(_bytecode_type(type)), ir::type_name(type)));
    }
    // Canonical bits as the IR's constants hold them, and an immediate's extension.
    PYCO_CHECK(context, bytecode::is_canonical(type_t::int8, UINT64_MAX) && !bytecode::is_canonical(type_t::int8, 0xFF) && bytecode::is_canonical(type_t::uint8, 0xFF) && !bytecode::is_canonical(type_t::uint8, UINT64_MAX));
    PYCO_CHECK(context, bytecode::is_canonical(type_t::boolean, 1) && !bytecode::is_canonical(type_t::boolean, 2) && !bytecode::is_canonical(type_t::float32, 1ull << 32) && bytecode::is_canonical(type_t::float64, UINT64_MAX));
    PYCO_CHECK(context, bytecode::extend(type_t::int32, 0xFFFFFFFF) == UINT64_MAX && bytecode::extend(type_t::uint32, 0xFFFFFFFF) == 0xFFFFFFFF && bytecode::extend(type_t::float32, 0x80000000) == 0x80000000);
}
