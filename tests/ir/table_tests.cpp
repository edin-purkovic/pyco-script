// tests/ir/table_tests.cpp - the operation table's trap kinds against core's evaluator (plans/003 06, on G3). Over
// operands at each type's edges and at random, every kind an operation's row gives is one the evaluator reports for
// some operands, and the evaluator reports no kind its row does not give. DCE and capabilities read a row only as "may
// trap", so a row that drops one of an operation's two kinds changes no run, and this case alone holds it.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// The kinds core's evaluator reports, 03's four; the rest are the limits' and `assert`'s.
static const uint32_t EVALUATED_TRAPS = ir::TRAP_INTEGER_OVERFLOW | ir::TRAP_DIVISION_BY_ZERO | ir::TRAP_SHIFT_OUT_OF_RANGE | ir::TRAP_CONVERSION_OUT_OF_RANGE;
static const uint32_t SAMPLES = 48; // at most 25 edges and the random ones
static const uint32_t RANDOM_SAMPLES = 8;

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

// A value's bits as the IR holds them: a bool 0 or 1, an integer extended by its sign, a float32 in the low 32 bits.
static uint64_t _canonical(ir::type_t type, uint64_t bits)
{
    if (ir::same(type, ir::TYPE_BOOL))
    {
        return bits & 1;
    }
    if (ir::same(type, ir::TYPE_FLOAT32))
    {
        return bits & UINT32_MAX;
    }
    uint32_t width = ir::bit_width(type);
    if (!ir::is_integer(type) || width == 64)
    {
        return bits;
    }
    uint64_t mask = (1ull << width) - 1;
    uint64_t low = bits & mask;
    return ir::is_signed(type) && (low >> (width - 1)) != 0 ? (low | ~mask) : low;
}

// A type's samples: its edges, the shift counts about its width, values about every narrower type's range and an
// integer's about a float's, then random bits.
static uint32_t _samples(ir::type_t type, test::random_t *random, uint64_t *samples)
{
    uint32_t count = 0;
    if (ir::same(type, ir::TYPE_BOOL))
    {
        samples[count++] = 0;
        samples[count++] = 1;
        return count;
    }
    if (ir::is_float(type))
    {
        const double values[] = {0.0, -0.0, 1.0, -1.0, 0.5, -1.5, 127.5, 128.0, -129.0, 255.5, 256.0, 32768.0, 65536.0, 2147483648.0, -2147483649.0, 4294967296.0, 9.3e18, 1.9e19, -9.3e18, 1e30, 3.5e38, 1e300,
                                 __builtin_inf(), -__builtin_inf(), __builtin_nan("")};
        for (double value : values)
        {
            samples[count++] = ir::same(type, ir::TYPE_FLOAT32) ? core::bits_of(static_cast<float>(value)) : core::bits_of(value);
        }
    }
    else
    {
        uint32_t width = ir::bit_width(type);
        uint64_t maximum = ir::is_signed(type) ? (width == 64 ? INT64_MAX : (1ull << (width - 1)) - 1) : (width == 64 ? UINT64_MAX : (1ull << width) - 1);
        uint64_t minimum = ir::is_signed(type) ? ~maximum : 0;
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

struct _table_check_t
{
    test::random_t random;
    uint32_t reported; // every TRAP_* bit the evaluator reported for the operation
    bool foreign;      // it reported one its row does not give
    uint32_t evaluations;
};

static void _evaluate(_table_check_t *check, const ir::operation_info_t &info, core::scalar_kind_t kind, core::scalar_kind_t other, const uint64_t *operands, uint32_t count)
{
    uint64_t result = 0;
    core::scalar_trap_t trap = core::evaluate(info.evaluation, kind, other, {.data = operands, .count = count}, &result);
    check->evaluations++;
    if (trap != core::scalar_trap_t::none)
    {
        uint32_t bit = ir::trap_bit(ir::trap_of(trap));
        check->reported |= bit;
        check->foreign = check->foreign || (info.traps & bit) == 0;
    }
}

// Every operand of each type the operation takes, by its form, as the interpreter passes them (its kinds: a shift's
// count's own, a conversion's to and from).
static void _check_operation(_table_check_t *check, ir::opcode_t opcode)
{
    const ir::operation_info_t &info = ir::operation_info(opcode);
    uint64_t first[SAMPLES] = {};
    uint64_t second[SAMPLES] = {};
    for (uint32_t type_index = ir::TYPE_BOOL._value; type_index < ir::TYPE_COUNT; type_index++)
    {
        ir::type_t type = {type_index};
        core::scalar_kind_t kind = ir::scalar_kind(type);
        if (info.form == ir::form_t::conversion)
        {
            for (uint32_t from_index = ir::TYPE_BOOL._value; from_index < ir::TYPE_COUNT; from_index++)
            {
                ir::type_t from = {from_index};
                if (!_takes(info.operand_types, from) || !ir::converts(opcode, from, type))
                {
                    continue;
                }
                uint32_t count = _samples(from, &check->random, first);
                for (uint32_t index = 0; index < count; index++)
                {
                    _evaluate(check, info, kind, ir::scalar_kind(from), first + index, 1);
                }
            }
            continue;
        }
        if (!_takes(info.operand_types, type))
        {
            continue;
        }
        uint32_t count = _samples(type, &check->random, first);
        switch (info.form)
        {
        case ir::form_t::unary:
            for (uint32_t index = 0; index < count; index++)
            {
                _evaluate(check, info, kind, kind, first + index, 1);
            }
            break;
        case ir::form_t::binary:
        case ir::form_t::comparison:
        case ir::form_t::ternary:
            for (uint32_t left = 0; left < count; left++)
            {
                for (uint32_t right = 0; right < count; right++)
                {
                    // A ternary's (clamp's) bounds are each sample in turn as both, the value each sample.
                    const uint64_t operands[3] = {first[left], first[right], first[right]};
                    _evaluate(check, info, kind, kind, operands, info.form == ir::form_t::ternary ? 3 : 2);
                }
            }
            break;
        case ir::form_t::shift:
            for (uint32_t count_index = ir::TYPE_INT8._value; count_index <= ir::TYPE_UINT64._value; count_index++)
            {
                ir::type_t count_type = {count_index};
                uint32_t counts = _samples(count_type, &check->random, second);
                for (uint32_t value = 0; value < count; value++)
                {
                    for (uint32_t shifted = 0; shifted < counts; shifted++)
                    {
                        const uint64_t operands[2] = {first[value], second[shifted]};
                        _evaluate(check, info, kind, ir::scalar_kind(count_type), operands, 2);
                    }
                }
            }
            break;
        default:
            break;
        }
    }
}

void the_table_traps_as_the_evaluator_does(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        ir::opcode_t opcode = static_cast<ir::opcode_t>(index);
        const ir::operation_info_t &info = ir::operation_info(opcode);
        if (!info.evaluated)
        {
            // An operation no evaluator runs raises none of 03's kinds: a step, a call and `trap` raise the limits'
            // and `assert`'s, and the other terminators none; `trap` raises an enum's conversion's too, whose
            // check the IR makes of comparisons (005/03 R3, U2).
            uint32_t own = opcode == ir::opcode_t::trap ? ir::TRAP_CONVERSION_OUT_OF_RANGE : 0;
            if (info.form == ir::form_t::vector_call)
            {
                // A vector's operation raises its components' traps by core's routine (005/08 R10): a float
                // vector's none, an int vector's overflow and division by zero, a conversion's to int its range.
                bool conversion = opcode == ir::opcode_t::vector_to_ivector;
                own = conversion ? ir::TRAP_CONVERSION_OUT_OF_RANGE : ir::vector_operation_is_integer(opcode) ? ir::TRAP_INTEGER_OVERFLOW | ir::TRAP_DIVISION_BY_ZERO : 0;
            }
            if (opcode == ir::opcode_t::strings_call)
            {
                // 22's functions by core's routines (005-data 10 R5): `repeat`'s count, a padding's fill.
                own = ir::TRAP_NEGATIVE_COUNT | ir::TRAP_CONVERSION_OUT_OF_RANGE;
            }
            if (opcode == ir::opcode_t::array_sum)
            {
                own = ir::TRAP_INTEGER_OVERFLOW; // its additions' (09, plans/008-speed 06 V7)
            }
            PYCO_SCRIPT_CHECK(context, (info.traps & EVALUATED_TRAPS & ~own) == 0);
            continue;
        }
        _table_check_t check = {.random = random, .reported = 0, .foreign = false, .evaluations = 0};
        _check_operation(&check, opcode);
        random = check.random;
        uint32_t given = info.traps & EVALUATED_TRAPS;
        bool held = check.evaluations > 0 && !check.foreign && check.reported == given && (info.traps & ~EVALUATED_TRAPS) == 0;
        if (!held)
        {
            printf("%.*s: its row gives traps 0x%x, and the evaluator reported 0x%x over %u evaluations\n", static_cast<int>(info.name.length), info.name.data, info.traps, check.reported, check.evaluations);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
}
