# tools/verification/rows/rows_007_32.py - 007/06-5's rows: a refused table of pages ends the entry it is for (AQ792);
# an entry of a map whose key is gone is told of in its place (AQ793).
row("FRT1 a refused table of pages passed over", 'pyco-script/src/vm/vm.cpp',
    "            return far == nullptr || *far != nullptr;\n", "            return far == nullptr || *far != nullptr || true;\n", suite_name='api')
row("MPO1 a map's lost key told of before every value", 'pyco-script/src/api/copy_across.cpp',
    "                gone = gone == UINT32_MAX ? values.count : gone;\n", "                gone = 0;\n", suite_name='api')
