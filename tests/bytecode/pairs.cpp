// tests/bytecode/pairs.cpp - the IR's operations at their types, sampled against the table (pairs.h).

#include "pairs.h"

using namespace pyco_script;
using bytecode::format_t;
using bytecode::type_t;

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

uint32_t sample_values(type_t type, test::random_t *random, uint64_t *samples)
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

static type_t _bytecode_type(ir::type_t type)
{
    return static_cast<type_t>(static_cast<uint32_t>(ir::scalar_kind(type)));
}

static bool _value_form(format_t format)
{
    return format == format_t::abc || format == format_t::abc_count || format == format_t::abcd || format == format_t::ab || (bytecode::is_narrow(format) && format != format_t::narrow_ab_immediate);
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

static bool _is_conversion(core::operation_t operation)
{
    return operation == core::operation_t::convert || operation == core::operation_t::saturating_convert || operation == core::operation_t::wrapping_convert || operation == core::operation_t::bit_cast;
}

// Whether a row computes the pair, every sample alike in result bits and in trap.
static bool _computes(const ir_pair_t &pair, const bytecode::opcode_info_t &info, test::random_t *random)
{
    uint64_t first[SAMPLES] = {};
    uint64_t second[SAMPLES] = {};
    ir::form_t form = pair.operation->form;
    uint32_t count = sample_values(_bytecode_type(pair.operand), random, first);
    uint32_t others = form == ir::form_t::shift ? sample_values(pair.count, random, second) : (form == ir::form_t::unary || form == ir::form_t::conversion ? 1 : count);
    if (form != ir::form_t::shift)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            second[index] = first[index];
        }
    }
    type_t operand = _bytecode_type(pair.operand);
    core::scalar_kind_t kind = core::scalar_kind_t(static_cast<uint32_t>(form == ir::form_t::conversion ? _bytecode_type(pair.result) : operand));
    core::scalar_kind_t other = core::scalar_kind_t(static_cast<uint32_t>(form == ir::form_t::shift ? pair.count : operand));
    uint32_t operand_count = form == ir::form_t::unary || form == ir::form_t::conversion ? 1 : (form == ir::form_t::ternary ? 3 : 2);
    for (uint32_t left = 0; left < count; left++)
    {
        for (uint32_t right = 0; right < others; right++)
        {
            const uint64_t operands[3] = {first[left], second[right], second[right]};
            uint64_t expected = 0;
            core::scalar_trap_t expected_trap = core::evaluate(pair.operation->evaluation, kind, other, {.data = operands, .count = operand_count}, &expected);
            const uint64_t swapped[3] = {second[right], first[left], 0};
            uint64_t found = 0;
            // A narrow row's kind is the type it names, the pair's (plans/008-speed 01 L1), its count's bits an
            // int64's.
            const bool narrow = bytecode::is_narrow(info.format);
            const core::scalar_kind_t named = static_cast<core::scalar_kind_t>(operand);
            core::scalar_trap_t found_trap = core::evaluate(info.evaluation, narrow ? named : info.kind, narrow ? (info.format == format_t::narrow_abc_count ? core::scalar_kind_t::int64 : named) : info.other, {.data = pair.swapped ? swapped : operands, .count = operand_count}, &found);
            if (expected_trap != found_trap || (expected_trap == core::scalar_trap_t::none && expected != found))
            {
                return false;
            }
        }
    }
    return true;
}

// Whether a conversion's canonical bits are its source's for every sample, so it is no instruction.
static bool _free(const ir_pair_t &pair, test::random_t *random)
{
    uint64_t samples[SAMPLES] = {};
    uint32_t count = sample_values(_bytecode_type(pair.operand), random, samples);
    for (uint32_t index = 0; index < count; index++)
    {
        uint64_t result = 0;
        core::scalar_trap_t trap = core::evaluate(pair.operation->evaluation, core::scalar_kind_t(static_cast<uint32_t>(_bytecode_type(pair.result))), core::scalar_kind_t(static_cast<uint32_t>(_bytecode_type(pair.operand))),
                                                  {.data = samples + index, .count = 1}, &result);
        if (trap != core::scalar_trap_t::none || result != samples[index])
        {
            return false;
        }
    }
    return true;
}

// The pair sampled: free, or every value row of its evaluation (any conversion's, for a conversion) and types that
// computes it.
static void _sample(ir_pair_t *pair, core::operation_t evaluation, test::random_t *random)
{
    bool conversion = pair->operation->form == ir::form_t::conversion;
    pair->free = conversion && _free(*pair, random);
    pair->rows = 0;
    pair->row = bytecode::opcode_t::extended;
    // 21's operations that run as no row of their own evaluation (005/09 R17): a formula function as its type's
    // `math_float` row by its code, a division as `integer_division` by its code and kind, `radians` and `degrees` as
    // the multiply the codegen's expansion makes; each the one row that computes it, held to core's routine by the VM's
    // row case and the edge tables, not sampled here.
    bool single = ir::same(pair->operand, ir::TYPE_FLOAT32);
    if (pair->opcode >= ir::opcode_t::math_fract && pair->opcode <= ir::opcode_t::math_pow && pair->opcode != ir::opcode_t::math_radians && pair->opcode != ir::opcode_t::math_degrees)
    {
        pair->rows = 1;
        pair->row = single ? bytecode::opcode_t::math_float32 : bytecode::opcode_t::math_float64;
        return;
    }
    if (pair->opcode == ir::opcode_t::math_radians || pair->opcode == ir::opcode_t::math_degrees)
    {
        pair->rows = 1;
        pair->row = single ? bytecode::opcode_t::multiply_float32 : bytecode::opcode_t::multiply_float64;
        return;
    }
    if (pair->opcode >= ir::opcode_t::div_floor && pair->opcode <= ir::opcode_t::mod_euclid)
    {
        pair->rows = 1;
        pair->row = bytecode::opcode_t::integer_division;
        return;
    }
    for (uint32_t index = 0; index < bytecode::opcode_count() && !pair->free; index++)
    {
        const bytecode::opcode_info_t &info = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index));
        if (!info.evaluated || !_value_form(info.format))
        {
            continue;
        }
        bool evaluates = conversion ? _is_conversion(info.evaluation) : info.evaluation == evaluation;
        if (evaluates && bytecode::in_class(info.result, _bytecode_type(pair->result)) && bytecode::in_class(info.operands, _bytecode_type(pair->operand)) && _computes(*pair, info, random))
        {
            pair->rows++;
            pair->row = static_cast<bytecode::opcode_t>(index);
        }
    }
}

void visit_ir_pairs(test::random_t *random, visit_pair_t visit, void *user_data)
{
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        ir::opcode_t opcode = static_cast<ir::opcode_t>(index);
        const ir::operation_info_t &info = ir::operation_info(opcode);
        if (!info.evaluated)
        {
            continue;
        }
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
                        ir_pair_t pair = {.operation = &info, .opcode = opcode, .operand = from, .count = type_t::int64, .result = type, .swapped = false, .free = false, .rows = 0, .row = bytecode::opcode_t::extended};
                        _sample(&pair, evaluation, random);
                        visit(user_data, pair);
                    }
                }
                continue;
            }
            if (!_takes(info.operand_types, type))
            {
                continue;
            }
            ir::type_t result = info.form == ir::form_t::comparison ? ir::TYPE_BOOL : type;
            uint32_t first_count = info.form == ir::form_t::shift ? static_cast<uint32_t>(type_t::int8) : static_cast<uint32_t>(type_t::int64);
            uint32_t last_count = info.form == ir::form_t::shift ? static_cast<uint32_t>(type_t::uint64) : static_cast<uint32_t>(type_t::int64);
            for (uint32_t count_index = first_count; count_index <= last_count; count_index++)
            {
                ir_pair_t pair = {.operation = &info,
                                  .opcode = opcode,
                                  .operand = type,
                                  .count = static_cast<type_t>(count_index),
                                  .result = result,
                                  .swapped = info.form == ir::form_t::shift ? false : swapped,
                                  .free = false,
                                  .rows = 0,
                                  .row = bytecode::opcode_t::extended};
                _sample(&pair, evaluation, random);
                visit(user_data, pair);
            }
        }
    }
}
