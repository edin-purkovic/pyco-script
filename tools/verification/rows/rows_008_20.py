# tools/verification/rows/rows_008_20.py - 008/06-3's rows (plans/008-speed 06 V6, W11): the float32 functions' short
# reduction, their polynomials in pairs and their rounding test; and a byte's element stored in the line (W19).
FLOATS, TABLES = 'pyco-script/src/core/math_float32.cpp', 'pyco-script/src/core/math_tables.inc'
VM = 'pyco-script/src/vm/vm.cpp'
row("TRN1 pi/2 without its last part (008/06 V6)", FLOATS,
    " - k * _d(MATH_HALF_PI_PARTS[2]);", " - 0.0 * k * _d(MATH_HALF_PI_PARTS[2]);", suite_name='core')
row("TRN2 the short reduction taken four times as far (008/06 V6)", FLOATS,
    "constexpr uint32_t _NEAR_MOST = 0x49C90FDAu;", "constexpr uint32_t _NEAR_MOST = 0x4F000000u;", suite_name='core')
row("TRN3 cos's sign by its quadrant's half alone (008/06 V6)", FLOATS,
    "negated = (quadrant >> 1) ^ quadrant;", "negated = quadrant >> 1;", suite_name='core')
row("TRN4 a power of r that a pair of terms is multiplied by, r^2 for r^4 (008/06 W11)", FLOATS,
    "const double low = (_d(c[0]) - second * _d(c[1])) + fourth *", "const double low = (_d(c[0]) - second * _d(c[1])) + second *", suite_name='core')
row("EXP1 2^m one m too large under 0 (008/06 W11)", FLOATS,
    "(static_cast<uint64_t>(whole >> 6) << 52)", "(static_cast<uint64_t>(whole / 64) << 52)", suite_name='core')
row("LOG1 log2 of the significand left in base e (008/06 W11)", FLOATS,
    "e + log_m * _d(MATH_INVERSE_LN2)\n", "e + log_m * _d(MATH_INVERSE_LN2) / _d(MATH_INVERSE_LN2)\n", suite_name='core')
row("LOG2 1/c of the row beside (008/06 W11)", FLOATS,
    "_d(MATH_LOG_INVERSES[j]);", "_d(MATH_LOG_INVERSES[j ^ 1]);", suite_name='core')
row("RND1 an input that the test leaves undecided rounded all the same (008/06 W11)", FLOATS,
    "return *decided ? static_cast<float32_t>(y) : _from_row(y, input, function);", "return *decided || function == math_function_t::sin ? static_cast<float32_t>(y) : _from_row(y, input, function);", suite_name='core')
row("BYT1 a byte's element stored with the byte after it (008/06 W19)", VM,
    "elements[index] = static_cast<uint8_t>(bits);", "memcpy(elements + index, &bits, 2);", suite_name='codegen')
row("BYT2 an element of two bytes stored as one (008/06 W19)", VM,
    "if (bytecode::scalar_size(static_cast<bytecode::type_t>(type)) == 1) [[likely]]", "if (bytecode::scalar_size(static_cast<bytecode::type_t>(type)) <= 2) [[likely]]", suite_name='codegen')
