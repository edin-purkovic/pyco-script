# tools/verification/rows/rows_008_21.py - 008/06-5's rows (plans/008-speed 06 V8): a text's UTF-8 by words; and AQ839.
TEXT = 'pyco-script/src/core/text.cpp'
row("UTF1 a byte of the word never asked (008/06 V8)", TEXT,
    "HIGH_BITS = 0x8080808080808080ull;", "HIGH_BITS = 0x8080800080808080ull;", suite_name='core')
row("UTF2 the second of two words never read (008/06 V8)", TEXT,
    "| _read64(at + offset + 8))", "| _read64(at + offset))", suite_name='core')
row("UTF3 a surrogate taken (008/06 V8)", TEXT,
    "highest != 0x200D", "highest != 0x400D", suite_name='core')
row("UTF4 a plane above the last taken (008/06 V8)", TEXT,
    "plane <= 16", "plane <= 17", suite_name='core')
row("UTF5 a byte of the last ones left out (008/06 V8)", TEXT,
    "return _read64(at + length - 8) >> (64 - 8 * left);", "return _read64(at + length - 8) >> 8 >> (64 - 8 * left);", suite_name='core')
row("PLC1 a struct's fields' offsets asked before it is laid out (AQ839)", 'pyco-script/src/codegen/allocation.cpp',
    "if (!_record_of(state, function->slots.data[taken.slot].type, &root))", "if (root != 0)", suite_name='spec')
