# 005-09-3's rows: 09-2's carried (rows_005_09_2.py, its own chain before it; XT7 rewritten, XT8 retired, MH4 retired
# at 09-4; at 3b PN1 rewritten for AQ321's case and EH1 for AQ322's engine; PN2 rewritten after it, AQ324),
# then the float64 transcendentals (plans/005-data 09-3, R1, R10, R22, R24, AQ317): each core's distinctive step, the
# reduction's window, the small-argument branches, Annex F's signs, and one entry past the first of each of the four
# tables (drawn by the table's seed, 9033, each moved by 2^-42); each caught by the measure's ctest entry
# (pyco-script-math-measure) at ctest's sample count.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_09_2.py"), encoding="utf-8").read(), globals())

M64 = 'pyco-script/src/core/math_float64.cpp'
T64 = 'pyco-script/src/core/math_tables64.inc'
MEASURE = 'pyco-script-math-measure'

# ---- 09-2's rows the float64 transcendentals change -------------------------------------------------------------
row("XT7 a math row taking the code past pow's (R17; rewritten at 09-3: every row's type takes every code)",
    'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'uint32_t operands = function < core::MATH_FUNCTION_COUNT ?', 'uint32_t operands = function <= core::MATH_FUNCTION_COUNT ?',
    suite_name='bytecode', rewritten=True)
RETIRED["XT8"] = ("moot since 005-09-3: the transcendentals' IR class is the float types (`floats`), and the class that "
                  "took float32 alone (`float32s`) is gone, so no edit can widen it to float64")
RETIRED["MH4"] = ("moot since 005-09-4: every half of stage 09 is built, so the checker refuses no `math` function for "
                  "its half and no edit can take a later half's as built")

# ---- AQ321: the generator's census case finds its own witness -------------------------------------------------
row("PN1 the census case at a fixed 400 programs again (AQ292; rewritten at 09-3b: caught by the drawn seeds' most, AQ321)",
    'tests/generator/generator_tests.cpp',
    'for (; input < PRODUCTIONS_BOUND && sound && (input < count || needed == 0); input++)',
    'for (; input < PRODUCTIONS_BOUND && sound && input < count; input++)', suite_name='generator', rewritten=True)
row("PN2 a production's need counted at its first program (AQ292; rewritten at 09-3c: caught by the need's own census, AQ321)",
    'tests/generator/generator_tests.cpp', '        if (_unwritten(&census, false, after) == 0)\n', '        if (true)\n', suite_name='generator', rewritten=True)

# ---- AQ322: the fuzzer's corpus merged past its entries' cap only once grown by half -----------------------------
row("CM1 the corpus never merged at its bytes (AQ174; rewritten at 09-3b for AQ322's entries' threshold)", 'tests/fuzzer/engine.cpp',
    'if (made && (state.entries.count >= state.merge_entries_at || state.bytes.count >= state.merge_at))',
    'if (made && state.entries.count >= state.merge_entries_at)', suite_name='fuzzer', preset='fuzz', rewritten=True)
row("EH1 the entries' cap without its growth after a merge (AQ322)", 'tests/fuzzer/engine.cpp',
    'uint32_t kept = state.entries.count + state.entries.count / 2;\n                        state.merge_entries_at = kept > _corpus_entries_cap ? kept : _corpus_entries_cap;',
    'state.merge_entries_at = _corpus_entries_cap;', suite_name='fuzzer', preset='fuzz')

# ---- the cores (09-3's analyses) --------------------------------------------------------------------------------
row("DP1 exp's ln 2/128 at full precision, so k L1 is inexact", M64,
    'double r1 = a_hi - kd * _d(MATH64_LN2_128_HIGH);', 'double r1 = a_hi - kd * (_d(MATH64_LN2_128_HIGH) + _d(MATH64_LN2_128_LOW));',
    suite_name='core', ctest=MEASURE)
row("DP2 exp_core's r_lo at first order dropped", M64,
    'double p = r_hi + (t + r_lo + r_lo * (r_hi + t));', 'double p = r_hi + (t + r_lo);', suite_name='core', ctest=MEASURE)
row("DP3 log_dd's pair returned unnormalized", M64,
    'return _fast_two_sum(sum.hi, sum.lo + (ed * _d(MATH64_LN2_LOW42) + table.lo + low));',
    'pair_t raw; raw.hi = sum.hi; raw.lo = sum.lo + (ed * _d(MATH64_LN2_LOW42) + table.lo + low); return raw;', suite_name='core', ctest=MEASURE)
row("DP4 log_dd's z held to its high part (Tang's exact z's low part dropped)", M64,
    'double z_lo = product.lo;', 'double z_lo = 0.0;', suite_name='core', ctest=MEASURE)
row("DP5 sin and cos's s not renormalized", M64,
    'pair_t s = _two_sum(r.hi - static_cast<double>(k) * 0.015625, r.lo);',
    'pair_t s; s.hi = (r.hi - static_cast<double>(k) * 0.015625) + r.lo; s.lo = 0.0;', suite_name='core', ctest=MEASURE)
row("DP6 Payne and Hanek's window at 128 bits of 2/pi", M64,
    'for (uint32_t word = 0; word < 3; word++)\n                {\n                    window[word]',
    'for (uint32_t word = 0; word < 2; word++)\n                {\n                    window[word]', suite_name='core', ctest=MEASURE)
row("DP7 the small arguments' threshold at 2^-20 (AQ317)", M64,
    'const double SMALL = 7.450580596923828125e-09;', 'const double SMALL = 9.5367431640625e-07;', suite_name='core', ctest=MEASURE)
row("DP8 sin's sign applied before the reduction (its odd symmetry lost)", M64,
    'return (_bits(x) >> 63) != 0 ? -value : value;\n                }\n                result = quadrant == 0 ? cosine',
    'return value;\n                }\n                result = quadrant == 0 ? cosine', suite_name='core', ctest=MEASURE)
row("DP9 asin's and acos's w = 1 - x^2 unnormalized", M64,
    'w = _fast_two_sum(w.hi, w.lo - square.lo);', 'w.lo = w.lo - square.lo;', suite_name='core', ctest=MEASURE)
row("DP10 pow's sign of a negative base by an even exponent (Annex F)", M64,
    '(static_cast<int64_t>(y) & 1) != 0;', '(static_cast<int64_t>(y) & 1) == 0;', suite_name='core', ctest=MEASURE)
row("DP11 atan2's tiny branch never taken (AQ317)", M64,
    'if (exponent - _exponent(n) > 960)', 'if (exponent - _exponent(n) > 4000)', suite_name='core', ctest=MEASURE)
row("DP12 tan's odd quadrant unnegated", M64,
    ': _negated(_divide(cosine, sine));', ': _divide(cosine, sine);', suite_name='core', ctest=MEASURE)

# ---- the tables (R24): one entry past the first of each, drawn by the seed 9033, its high part moved by 2^-42 -------
row("DP13 exp2's table at j = 126 (R24)", T64,
    '0x3FFFA7C1819E90D8ull, 0x3C874853F3A5931Eull, // 126', '0x3FFFA7C1819E94D8ull, 0x3C874853F3A5931Eull, // 126',
    suite_name='core', ctest=MEASURE)
row("DP14 log's table at j = 285 (R24)", T64,
    '0x3FBB78C82BB10000ull, 0xBD32604FBC3987E7ull, // 285', '0x3FBB78C82BB14000ull, 0xBD32604FBC3987E7ull, // 285',
    suite_name='core', ctest=MEASURE)
row("DP15 atan's table at k = 20 (R24)", T64,
    '0x3FD362773707EBCCull, 0xBC6963A544B672D8ull, // 20', '0x3FD362773707FBCCull, 0xBC6963A544B672D8ull, // 20',
    suite_name='core', ctest=MEASURE)
row("DP16 sin's table at k = 26 (R24)", T64,
    '0x3FD94A6BE9F546C5ull, 0xBC769CE13E683F58ull, // 26', '0x3FD94A6BE9F556C5ull, 0xBC769CE13E683F58ull, // 26',
    suite_name='core', ctest=MEASURE)
