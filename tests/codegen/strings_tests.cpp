// tests/codegen/strings_tests.cpp - 22's numbers from text through the language (plans/005-data 10 R6, R7, R8): each
// program's result held to what 22 says (runs_as, on the IR interpreter), then run three ways, the IR interpreter, the
// evaluator and the VM, at O0 and optimized, every result alike (runs_alike). Every engine calls core's one parser
// (N11), so these show a wrong wiring of a row's `T`, its `?T`'s record or its value's width, and the grammar's tables
// at the language's level; core's own cases hold the rounding exact.

#include "cases.h"
#include "programs.h"

using namespace pyco_script;

namespace
{
    struct _strings_program_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
} // namespace

// R7: every value's text survives the round trip, by edges and drawn values (the user, 2026-11-19: not over every
// value). Each program counts the values whose 03 text form, `"{x}"`, does not parse back to the same bits (a NaN to a
// NaN), so its result is 0.
// - The floats: both zeros, the least and greatest subnormal, the least normal, the greatest finite, the infinities and
//   a NaN; each power of two and its neighbours either side, both signs, where the spacing changes; and drawn
//   significands at every exponent, subnormals included, by a fixed xorshift seed.
// - The integers: each type's least and greatest, the values next to them, 0, 1 and -1, and drawn values.
static const char *const _FLOAT32_ROUND_TRIP =
    "import strings\n\n"
    "check :: function(bits uint32) int {\n"
    "    x := bit_cast[float32](bits)\n"
    "    if y := strings.parse_float[float32](\"{x}\") {\n"
    "        return if x != x then (if y != y then 0 else 1) else (if bit_cast[uint32](y) == bits then 0 else 1)\n"
    "    }\n"
    "    return 1\n"
    "}\n\n"
    "main :: function() int {\n"
    "    failed := check(0x0000_0000) + check(0x8000_0000) + check(0x0000_0001) + check(0x007F_FFFF) + check(0x0080_0000)\n"
    "    failed += check(0x7F7F_FFFF) + check(0x7F80_0000) + check(0xFF80_0000) + check(0x7FC0_0000)\n"
    "    for e in 1 ..< 255 {\n"
    "        power := wrapping_convert[uint32](e) << 23\n"
    "        failed += check(power - 1) + check(power) + check(power + 1)\n"
    "        failed += check((power - 1) | 0x8000_0000) + check(power | 0x8000_0000) + check((power + 1) | 0x8000_0000)\n"
    "    }\n"
    "    state := uint64(0x9E37_79B9_7F4A_7C15)\n"
    "    for e in 0 ..< 255 {\n"
    "        for k in 0 ..< 4 {\n"
    "            state = state ^ (state << 13)\n"
    "            state = state ^ (state >> 7)\n"
    "            state = state ^ (state << 17)\n"
    "            drawn := wrapping_convert[uint32](state)\n"
    "            failed += check((drawn & 0x8000_0000) | (wrapping_convert[uint32](e) << 23) | (drawn & 0x007F_FFFF))\n"
    "        }\n"
    "    }\n"
    "    return failed\n"
    "}\n";

static const char *const _FLOAT64_ROUND_TRIP =
    "import strings\n\n"
    "check :: function(bits uint64) int {\n"
    "    x := bit_cast[float64](bits)\n"
    "    if y := strings.parse_float[float64](\"{x}\") {\n"
    "        return if x != x then (if y != y then 0 else 1) else (if bit_cast[uint64](y) == bits then 0 else 1)\n"
    "    }\n"
    "    return 1\n"
    "}\n\n"
    "main :: function() int {\n"
    "    sign := uint64(0x8000_0000_0000_0000)\n"
    "    failed := check(0) + check(sign) + check(1) + check(0x000F_FFFF_FFFF_FFFF) + check(0x0010_0000_0000_0000)\n"
    "    failed += check(0x7FEF_FFFF_FFFF_FFFF) + check(0x7FF0_0000_0000_0000) + check(0xFFF0_0000_0000_0000) + check(0x7FF8_0000_0000_0000)\n"
    "    for e in 1 ..< 2047 {\n"
    "        power := wrapping_convert[uint64](e) << 52\n"
    "        failed += check(power - 1) + check(power) + check(power + 1)\n"
    "        failed += check((power - 1) | sign) + check(power | sign) + check((power + 1) | sign)\n"
    "    }\n"
    "    state := uint64(0x9E37_79B9_7F4A_7C15)\n"
    "    for e in 0 ..< 2047 {\n"
    "        for k in 0 ..< 2 {\n"
    "            state = state ^ (state << 13)\n"
    "            state = state ^ (state >> 7)\n"
    "            state = state ^ (state << 17)\n"
    "            failed += check((state & sign) | (wrapping_convert[uint64](e) << 52) | (state & 0x000F_FFFF_FFFF_FFFF))\n"
    "        }\n"
    "    }\n"
    "    return failed\n"
    "}\n";

// Each integer type's checks, its least and greatest, in a function of its own; the drawn values by one seed.
static const char *const _INTEGER_ROUND_TRIP =
    "import strings\n\n"
    "check8 :: function(value int8) int {\n    if y := strings.parse_int[int8](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "check16 :: function(value int16) int {\n    if y := strings.parse_int[int16](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "check32 :: function(value int32) int {\n    if y := strings.parse_int[int32](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "check64 :: function(value int64) int {\n    if y := strings.parse_int[int64](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "checku8 :: function(value uint8) int {\n    if y := strings.parse_int[uint8](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "checku16 :: function(value uint16) int {\n    if y := strings.parse_int[uint16](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "checku32 :: function(value uint32) int {\n    if y := strings.parse_int[uint32](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "checku64 :: function(value uint64) int {\n    if y := strings.parse_int[uint64](\"{value}\") {\n        return if y == value then 0 else 1\n    }\n    return 1\n}\n\n"
    "main :: function() int {\n"
    "    failed := check8(-128) + check8(-127) + check8(-1) + check8(0) + check8(1) + check8(126) + check8(127)\n"
    "    failed += check16(-32768) + check16(-32767) + check16(-1) + check16(0) + check16(1) + check16(32766) + check16(32767)\n"
    "    failed += check32(-2147483648) + check32(-2147483647) + check32(-1) + check32(0) + check32(1) + check32(2147483646) + check32(2147483647)\n"
    "    failed += check64(-9223372036854775808) + check64(-9223372036854775807) + check64(-1) + check64(0) + check64(1) + check64(9223372036854775806)\n"
    "    failed += check64(9223372036854775807)\n"
    "    failed += checku8(0) + checku8(1) + checku8(254) + checku8(255) + checku16(0) + checku16(1) + checku16(65534) + checku16(65535)\n"
    "    failed += checku32(0) + checku32(1) + checku32(4294967294) + checku32(4294967295)\n"
    "    failed += checku64(0) + checku64(1) + checku64(18446744073709551614) + checku64(18446744073709551615)\n"
    "    state := uint64(0x9E37_79B9_7F4A_7C15)\n"
    "    for k in 0 ..< 256 {\n"
    "        state = state ^ (state << 13)\n"
    "        state = state ^ (state >> 7)\n"
    "        state = state ^ (state << 17)\n"
    "        failed += check8(wrapping_convert[int8](state)) + check16(wrapping_convert[int16](state)) + check32(wrapping_convert[int32](state))\n"
    "        failed += check64(wrapping_convert[int64](state)) + checku8(wrapping_convert[uint8](state)) + checku16(wrapping_convert[uint16](state))\n"
    "        failed += checku32(wrapping_convert[uint32](state)) + checku64(state)\n"
    "    }\n"
    "    return failed\n"
    "}\n";

void parsed_numbers_round_trip_on_every_engine(test::context_t *context)
{
    static const _strings_program_t PROGRAMS[] = {
        {"float32's round trip (R7)", _FLOAT32_ROUND_TRIP, "returned 0"},
        {"float64's round trip (R7)", _FLOAT64_ROUND_TRIP, "returned 0"},
        {"the integers' round trip (R7)", _INTEGER_ROUND_TRIP, "returned 0"},
    };
    const interpreter::limits_t limits = {.recursion_limit = 1000, .step_budget = 100000000};
    for (const _strings_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, program.text, limits, program.expected, program.name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, limits, program.name));
    }
}

// R8: 22's two grammars at the language's level, the reading's tables (Q2) row by row: each text's `?T` in its type,
// the value or none; and U1, a sign before an unsigned type's digits, the value alone deciding.
void the_parsers_hold_22s_tables_on_every_engine(test::context_t *context)
{
    static const _strings_program_t PROGRAMS[] = {
        {"parse_int's refusals", "import strings\n\nmain :: function() (?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int, ?int) {\n"
                                 "    return strings.parse_int[int](\"\"), strings.parse_int[int](\"+\"), strings.parse_int[int](\"-\"), strings.parse_int[int](\"--1\"), strings.parse_int[int](\"+-1\"),\n"
                                 "        strings.parse_int[int](\" 1\"), strings.parse_int[int](\"1 \"), strings.parse_int[int](\"1\\n\"), strings.parse_int[int](\"1_000\"), strings.parse_int[int](\"0x10\"),\n"
                                 "        strings.parse_int[int](\"1.\"), strings.parse_int[int](\"\\u{661}\"), strings.parse_int[int](\"\\u{ff11}\")\n}\n",
         "returned ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, "
         "?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }, ?int { 0, false }"},
        {"parse_int's values and each width's edges", "import strings\n\nmain :: function() (?int, ?int, ?uint8, ?uint8, ?uint8, ?int8, ?int8, ?uint64, ?uint64, ?int64) {\n"
                                                      "    return strings.parse_int[int](\"007\"), strings.parse_int[int](\"+42\"), strings.parse_int[uint8](\"-0\"), strings.parse_int[uint8](\"-5\"),\n"
                                                      "        strings.parse_int[uint8](\"256\"), strings.parse_int[int8](\"-128\"), strings.parse_int[int8](\"-129\"), strings.parse_int[uint64](\"18446744073709551615\"),\n"
                                                      "        strings.parse_int[uint64](\"18446744073709551616\"), strings.parse_int[int64](\"-99999999999999999999999999999999\")\n}\n",
         "returned ?int { 7, true }, ?int { 42, true }, ?uint8 { 0, true }, ?uint8 { 0, false }, ?uint8 { 0, false }, ?int8 { -128, true }, ?int8 { 0, false }, "
         "?uint64 { 18446744073709551615, true }, ?uint64 { 0, false }, ?int64 { 0, false }"},
        {"parse_float's grammar", "import strings\n\nmain :: function() (?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64) {\n"
                                  "    return strings.parse_float[float64](\"5\"), strings.parse_float[float64](\"5.\"), strings.parse_float[float64](\".5\"), strings.parse_float[float64](\"1E5\"),\n"
                                  "        strings.parse_float[float64](\"+.5e-3\"), strings.parse_float[float64](\".\"), strings.parse_float[float64](\"e5\"), strings.parse_float[float64](\"5e\"),\n"
                                  "        strings.parse_float[float64](\"5e+\"), strings.parse_float[float64](\"0x1p3\"), strings.parse_float[float64](\"1_0.0\"), strings.parse_float[float64](\"1.0f\")\n}\n",
         "returned ?float64 { 5.0, true }, ?float64 { 5.0, true }, ?float64 { 0.5, true }, ?float64 { 100000.0, true }, ?float64 { 0.0005, true }, ?float64 { 0.0, false }, "
         "?float64 { 0.0, false }, ?float64 { 0.0, false }, ?float64 { 0.0, false }, ?float64 { 0.0, false }, ?float64 { 0.0, false }, ?float64 { 0.0, false }"},
        {"parse_float's spellings, signed zeros and range", "import strings\n\nmain :: function() (?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float64, ?float32, ?float32, ?float32, ?float64) {\n"
                                                            "    return strings.parse_float[float64](\"-inf\"), strings.parse_float[float64](\"+inf\"), strings.parse_float[float64](\"-nan\"), strings.parse_float[float64](\"Infinity\"),\n"
                                                            "        strings.parse_float[float64](\"INF\"), strings.parse_float[float64](\"NaN\"), strings.parse_float[float64](\"-0\"), strings.parse_float[float64](\"-1e-400\"),\n"
                                                            "        strings.parse_float[float32](\"1e39\"), strings.parse_float[float32](\"-1e-50\"), strings.parse_float[float32](\"1.0000000596046447753906250000000001\"),\n"
                                                            "        strings.parse_float[float64](\"1e400\")\n}\n",
         "returned ?float64 { -inf, true }, ?float64 { inf, true }, ?float64 { nan, true }, ?float64 { 0.0, false }, ?float64 { 0.0, false }, ?float64 { 0.0, false }, "
         "?float64 { -0.0, true }, ?float64 { -0.0, true }, ?float { inf, true }, ?float { -0.0, true }, ?float { 1.0000001, true }, ?float64 { inf, true }"},
    };
    for (const _strings_program_t &program : PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, program.text, program.expected, program.name));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, program.text, program.name));
    }
}
