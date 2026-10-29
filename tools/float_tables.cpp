// tools/float_tables.cpp - prints pyco-script/src/core/float_tables.inc, the tables float parsing and formatting use
// (pyco-script/src/core/numbers.cpp). Run only to regenerate them:
//
//     build/debug/bin/pyco-script-float-tables > pyco-script/src/core/float_tables.inc
//
// It has a big integer of its own, so it shares no code with what it generates for. The ctest entry
// pyco-script-float-tables-match runs it and requires its output to equal the committed file byte for byte, and the
// core suite recomputes every entry with a third, independent big integer.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// A non-negative integer of up to 4096 bits, 32-bit limbs, least significant first.
struct _big_t
{
    uint32_t limbs[128];
    uint32_t count; // limbs in use; the top one is not zero
};

static void _set(_big_t *big, uint64_t value)
{
    memset(big, 0, sizeof(*big));
    big->limbs[0] = static_cast<uint32_t>(value);
    big->limbs[1] = static_cast<uint32_t>(value >> 32);
    big->count = big->limbs[1] ? 2 : (big->limbs[0] ? 1 : 0);
}

static void _multiply(_big_t *big, uint32_t factor)
{
    uint64_t carry = 0;
    for (uint32_t index = 0; index < big->count; index++)
    {
        uint64_t product = static_cast<uint64_t>(big->limbs[index]) * factor + carry;
        big->limbs[index] = static_cast<uint32_t>(product);
        carry = product >> 32;
    }
    if (carry)
    {
        big->limbs[big->count++] = static_cast<uint32_t>(carry);
    }
}

static uint32_t _bit_length(const _big_t &big)
{
    if (!big.count)
    {
        return 0;
    }
    uint32_t top = big.limbs[big.count - 1];
    uint32_t bits = 0;
    while (top)
    {
        bits++;
        top >>= 1;
    }
    return (big.count - 1) * 32 + bits;
}

static bool _bit(const _big_t &big, uint32_t position)
{
    return position / 32 < big.count && ((big.limbs[position / 32] >> (position % 32)) & 1);
}

static int _compare(const _big_t &first, const _big_t &second)
{
    if (first.count != second.count)
    {
        return first.count < second.count ? -1 : 1;
    }
    for (uint32_t index = first.count; index-- > 0;)
    {
        if (first.limbs[index] != second.limbs[index])
        {
            return first.limbs[index] < second.limbs[index] ? -1 : 1;
        }
    }
    return 0;
}

static void _shift_left_one(_big_t *big)
{
    uint32_t carry = 0;
    for (uint32_t index = 0; index < big->count; index++)
    {
        uint32_t next = big->limbs[index] >> 31;
        big->limbs[index] = (big->limbs[index] << 1) | carry;
        carry = next;
    }
    if (carry)
    {
        big->limbs[big->count++] = carry;
    }
}

static void _subtract(_big_t *big, const _big_t &other) // big >= other
{
    int64_t borrow = 0;
    for (uint32_t index = 0; index < big->count; index++)
    {
        int64_t difference = static_cast<int64_t>(big->limbs[index]) - (index < other.count ? other.limbs[index] : 0) - borrow;
        borrow = difference < 0;
        big->limbs[index] = static_cast<uint32_t>(difference + (borrow << 32));
    }
    while (big->count && !big->limbs[big->count - 1])
    {
        big->count--;
    }
}

// The top 128 bits of `big`, taken from bit `bit_length - 128` up: the floor of big / 2^(bit_length - 128).
static void _top_128(const _big_t &big, uint64_t *high, uint64_t *low)
{
    uint32_t length = _bit_length(big);
    *high = 0;
    *low = 0;
    for (uint32_t taken = 0; taken < 128; taken++)
    {
        uint32_t position = length - 1 - taken;
        uint64_t bit = length > taken && _bit(big, position) ? 1 : 0;
        if (taken < 64)
        {
            *high |= bit << (63 - taken);
        }
        else
        {
            *low |= bit << (127 - taken);
        }
    }
}

// floor(2^exponent / divisor), which must fit in 128 bits, by binary long division.
static void _power_of_two_divided(uint32_t exponent, const _big_t &divisor, uint64_t *high, uint64_t *low)
{
    _big_t remainder;
    _set(&remainder, 0);
    *high = 0;
    *low = 0;
    for (uint32_t position = exponent + 1; position-- > 0;)
    {
        _shift_left_one(&remainder);
        if (position == exponent)
        {
            if (!remainder.count)
            {
                remainder.count = 1;
            }
            remainder.limbs[0] |= 1;
        }
        if (_compare(remainder, divisor) >= 0)
        {
            _subtract(&remainder, divisor);
            if (position >= 128)
            {
                fprintf(stderr, "float_tables: a quotient does not fit in 128 bits\n");
            }
            else if (position >= 64)
            {
                *high |= uint64_t{1} << (position - 64);
            }
            else
            {
                *low |= uint64_t{1} << position;
            }
        }
    }
}

static void _power(_big_t *big, uint32_t base, uint32_t exponent)
{
    _set(big, 1);
    for (uint32_t index = 0; index < exponent; index++)
    {
        _multiply(big, base);
    }
}

static void _add_one(uint64_t *high, uint64_t *low)
{
    if (++*low == 0)
    {
        ++*high;
    }
}

int main()
{
    printf("// core/float_tables.inc - generated by tools/float_tables.cpp: do not edit. numbers.cpp includes it, and\n");
    printf("// the ctest entry pyco-script-float-tables-match checks it is what the generator prints.\n\n");

    // Eisel-Lemire's powers of five: for q in [-342, 308], 5^q scaled by a power of two so that its top bit is bit
    // 127, as 128 bits. For q >= 0 that is 5^q itself shifted, or its top 128 bits when it is longer (rounded down);
    // for q < 0 it is the ceiling of 2^(127 + n) / 5^-q, where n is the bit length of 5^-q.
    printf("// For q in [POWERS_OF_FIVE_SMALLEST, POWERS_OF_FIVE_LARGEST]: 5^q as 128 bits with the top bit set, high\n");
    printf("// word first. Rounded down for q >= 0, up for q < 0.\n");
    printf("constexpr int32_t POWERS_OF_FIVE_SMALLEST = -342;\n");
    printf("constexpr int32_t POWERS_OF_FIVE_LARGEST = 308;\n");
    printf("static const uint64_t POWERS_OF_FIVE[] = {\n");
    for (int32_t q = -342; q <= 308; q++)
    {
        uint64_t high = 0;
        uint64_t low = 0;
        _big_t power;
        if (q >= 0)
        {
            _power(&power, 5, static_cast<uint32_t>(q));
            _top_128(power, &high, &low); // shifted up, or its top 128 bits
        }
        else
        {
            _power(&power, 5, static_cast<uint32_t>(-q));
            _power_of_two_divided(127 + _bit_length(power), power, &high, &low);
            _add_one(&high, &low); // 5^-q never divides a power of two, so floor + 1 is the ceiling
        }
        printf("    0x%016llXull, 0x%016llXull, // %d\n", static_cast<unsigned long long>(high), static_cast<unsigned long long>(low), q);
    }
    printf("};\n\n");

    // Schubfach's g: for k in [-324, 292], g = floor(10^-k * 2^r) + 1, with r such that 2^125 <= 10^-k * 2^r < 2^126,
    // which is r = 125 - floor(log2(10^-k)). Split as g1 = floor(g / 2^63) and g0 = g mod 2^63.
    printf("// For k in [SCHUBFACH_K_SMALLEST, SCHUBFACH_K_LARGEST]: g = floor(10^-k * 2^r) + 1 with 2^125 <= 10^-k * 2^r <\n");
    printf("// 2^126, as g1 = g >> 63 and g0 = g & (2^63 - 1).\n");
    printf("constexpr int32_t SCHUBFACH_K_SMALLEST = -324;\n");
    printf("constexpr int32_t SCHUBFACH_K_LARGEST = 292;\n");
    printf("static const uint64_t SCHUBFACH_G[] = {\n");
    for (int32_t k = -324; k <= 292; k++)
    {
        uint64_t high = 0;
        uint64_t low = 0;
        _big_t power;
        if (k <= 0)
        {
            // 10^-k is an integer: normalized to 128 bits, then its top 126.
            _power(&power, 10, static_cast<uint32_t>(-k));
            _top_128(power, &high, &low);
            low = (low >> 2) | (high << 62);
            high >>= 2;
        }
        else
        {
            // 10^-k = 1 / 10^k: floor(2^(125 + n) / 10^k) for the bit length n of 10^k.
            _power(&power, 10, static_cast<uint32_t>(k));
            _power_of_two_divided(125 + _bit_length(power), power, &high, &low);
        }
        _add_one(&high, &low);
        uint64_t g1 = (high << 1) | (low >> 63);
        uint64_t g0 = low & 0x7FFFFFFFFFFFFFFFull;
        printf("    0x%016llXull, 0x%016llXull, // %d\n", static_cast<unsigned long long>(g1), static_cast<unsigned long long>(g0), k);
    }
    printf("};\n");
    return 0;
}
