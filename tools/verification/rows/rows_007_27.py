# tools/verification/rows/rows_007_27.py - 007/08-1's rows: the C header, held by its host in C and by a program optimized with the library as one, each through ctest.
row("ALS1 the C header's structs taken for memory of their own (PYCO_SCRIPT_MAY_ALIAS)", 'pyco-script/pyco_script_c.h',
    "#define PYCO_SCRIPT_MAY_ALIAS __attribute__((__may_alias__))", "#define PYCO_SCRIPT_MAY_ALIAS", suite_name='runner', ctest="pyco-script-c-alias-cpp")
row("CHD1 a call's options from C not handed on (_or_defaults)", 'pyco-script/src/api/c_header.cpp',
    "return options != nullptr ? *reinterpret_cast<const to *>(options) : DEFAULTS;", "return options != nullptr && false ? *reinterpret_cast<const to *>(options) : DEFAULTS;", suite_name='runner', ctest="pyco-script-c-host")
