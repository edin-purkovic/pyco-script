# tools/verification/rows/rows_008_27.py - 008/06-9's rows (plans/008-speed 06 W23): 8 and 16 bits worked on in 64.
NARROW, VM = 'pyco-script/src/core/narrow.h', 'pyco-script/src/vm/vm.cpp'
row("NAR1 an unsigned type's result extended by its sign (008/06 W23)", NARROW,
    "return type.is_unsigned ? raised >> type.above", "return type.is_unsigned && exact == 0 ? raised >> type.above", suite_name='core')
row("NAR2 a shift by the type's width let through (008/06 W23)", NARROW,
    "if (static_cast<uint64_t>(other) >= 64 - type.above)", "if (static_cast<uint64_t>(other) > 64 - type.above)", suite_name='core')
row("NAR3 the absolute of the least not asked whether it fits (008/06 W23)", NARROW,
    "E == divide || E == negate || E == absolute;", "E == divide || E == negate;", suite_name='core')
row("NAR4 8 bits and 16 taken for each other (008/06 W23)", VM,
    ".above = 48 | ((named & 1) << 3)", ".above = 48 | ((named & 2) << 2)", suite_name='vm')
row("NAR5 an unsigned type's immediate extended by its sign (008/06 W23)", VM,
    "other = type.is_unsigned ? second & 0xFFFF :", "other = type.is_unsigned && (second & 0xFFFF) < 0x8000 ? second & 0xFFFF :", suite_name='vm')
