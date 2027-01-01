# tools/verification/rows/rows_008_26.py - 008/06-8's rows (plans/008-speed 06 W22): `min`, `max`, `clamp` and `-` of a
# `float` by the target's own instructions on its register's lanes.
LANES, VM = 'pyco-script/src/core/lanes.h', 'pyco-script/src/vm/vm.cpp'
row("BND1 a minimum that leaves a NaN out (008/06 W22)", LANES,
    "fmin %0.2s", "fminnm %0.2s", suite_name='core')
row("BND2 a maximum that leaves a NaN out (008/06 W22)", LANES,
    "fmax %0.2s", "fmaxnm %0.2s", suite_name='core')
row("BND3 a negation that turns the lane above too (008/06 W22)", LANES,
    "fneg %s0, %s1", "fneg %0.2s, %1.2s", suite_name='core')
row("BND4 a clamp whose low end goes last, so it stands where the ends cross (008/06 W22)", VM,
    "_floats_t::minimum(_floats_t::maximum(value, low), high)", "_floats_t::maximum(_floats_t::minimum(value, high), low)", suite_name='codegen')
row("BND5 a least by the greatest's instruction (008/06 W22)", VM,
    "*result = E == minimum ? _floats_t::minimum", "*result = E == maximum ? _floats_t::minimum", suite_name='codegen')
