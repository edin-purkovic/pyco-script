# 005-09-2's rows: 09-1's carried (rows_005_09_1.py, its own chain before it, MH4 rewritten), then the float32
# transcendentals (plans/005-data 09 R2, R3, R17, R21): core's decided test and its tables' search, held by the rows run
# (ctest's pyco-script-exhaustive-rows, AQ312); the evaluations, held by the strided runs and core's sample; atan2 and
# pow, held to the reference's brackets; the bytecode verifier's float64 codes and the IR's float32-alone class.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_09_1.py"), encoding="utf-8").read(), globals())

M32 = 'pyco-script/src/core/math_float32.cpp'

# ---- the decided test and the tables (R3, R21) -------------------------------------------------------------------
row("XT1 the decided test's margin 2^-55, under the evaluation's bound (R3)", M32,
    'double margin = y * _power_of_two(-47);', 'double margin = y * _power_of_two(-55);', suite_name='core', ctest='pyco-script-exhaustive-')
row("XT2 the tables' search landing a row past its input (R21)", M32,
    'if (table[middle].input < input)', 'if (table[middle].input <= input)', suite_name='core', ctest='pyco-script-exhaustive-')

# ---- the evaluations (R3) ----------------------------------------------------------------------------------------
row("XT3 Payne-Hanek's window over 2/pi's first 128 bits alone (R3)", M32,
    'window[word] = _window(MATH_TWO_OVER_PI, 6, static_cast<uint64_t>(i0 - 1 + 64 * word));',
    'window[word] = _window(MATH_TWO_OVER_PI, 2, static_cast<uint64_t>(i0 - 1 + 64 * word));', suite_name='core', ctest='pyco-script-exhaustive-')
row("XT4 exp to zero from -103, past its least subnormal results (R3)", M32,
    'double underflow = exp ? -104.0 : -151.0;', 'double underflow = exp ? -103.0 : -151.0;', suite_name='core', ctest='pyco-script-exhaustive-')

# ---- atan2 and pow (R2, Annex F) ---------------------------------------------------------------------------------
row("XT5 pow's sign of a negative base by an even exponent (R2)", M32,
    '(static_cast<int64_t>(yd) & 1) != 0;', '(static_cast<int64_t>(yd) & 1) == 0;', suite_name='core', ctest='pyco-script-exhaustive-')
row("XT6 atan2(+-inf, -inf) as of +inf (Annex F)", M32,
    'result = _infinite(x) ? (x_negative ? 3.0 * pi * 0.25 : pi * 0.25) : _d(MATH_HALF_PI);',
    'result = _infinite(x) ? pi * 0.25 : _d(MATH_HALF_PI);', suite_name='core', ctest='pyco-script-exhaustive-')

# ---- the bytecode verifier and the IR (R17, 09-3's float64) ------------------------------------------------------
row("XT7 a float64 math row taking a transcendental's code (R17)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'opcode_t::math_float64 ? core::MATH_FUNCTION_COUNT_FLOAT64 : core::MATH_FUNCTION_COUNT;',
    'opcode_t::math_float64 ? core::MATH_FUNCTION_COUNT : core::MATH_FUNCTION_COUNT;', suite_name='bytecode')
row("XT8 the transcendentals' IR class taking float64 before 09-3", 'pyco-script/src/ir/ir_verifier.cpp',
    '            case operand_types_t::float32s:\n                return same(type, TYPE_FLOAT32);',
    '            case operand_types_t::float32s:\n                return same(type, TYPE_FLOAT32) || same(type, TYPE_FLOAT64);', suite_name='ir')
