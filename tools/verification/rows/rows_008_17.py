# tools/verification/rows/rows_008_17.py - 008/04-5's rows (plans/008-speed 04 U13): the values that an int32 and a
# uint32 have alike, and the conversions that go by them.
BLOCK, BYTECODE, VM, SELECTION = 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/bytecode/bytecode.h', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/codegen/selection.cpp'
row("NAT1 a round's counter known as in its loop where it has ended (008/04 U13)", BLOCK,
    "_COUNTS) != 0 && state == _state_of(type_set_t::natural) ?", "_COUNTS) != 0 && state == _state_of(type_set_t::int8) ?", suite_name='bytecode')
row("NAT2 a uint32 shifted right by 0 known under its highest bit (008/04 U13)", BLOCK,
    "return instruction.word != 0 ? _natural_when_t::always :", "return instruction.word < 32 ? _natural_when_t::always :", suite_name='bytecode')
row("NAT3 an int64 made a uint32 known under its highest bit (008/04 U13)", BLOCK,
    "                return set_within(operands[0], type_t::int32);\n", "                return set_within(operands[0], type_t::int64);\n", suite_name='bytecode')
row("NAT4 a sum of an int and a natural known from 0 on (008/04 U13)", BLOCK,
    "return _is_natural(operands[0]) && _is_natural(operands[1]);", "return _is_natural(operands[0]) || _is_natural(operands[1]);", suite_name='bytecode')
row("NAT5 a mask of the highest bit taken by the row that gives a natural (008/04 U13)", BYTECODE,
    "                return word <= INT32_MAX;\n", "                return word <= UINT32_MAX;\n", suite_name='bytecode')
row("NAT6 a counter from below 0 read as a uint32 with nothing asked (008/04 U13)", SELECTION,
    "((known & (COUNTED | SUMMED)) != 0 && !natural)", "((known & (COUNTED | SUMMED)) != 0 && !natural && known > 31)", suite_name='codegen')
row("NAT7 a counter from one that may be the largest int counted on by a sum that traps (008/04 U13)", SELECTION,
    "((known & COUNTED) != 0 && (known & PAST) != 0)", "((known & COUNTED) != 0 && (known & PAST) > 31)", suite_name='codegen')
row("NAT8 an int8 under a mask by the row of 32 bits and more (008/04 U13)", SELECTION,
    "ir::is_integer(operand) && ir::bit_width(operand) >= 32)", "ir::is_integer(operand) && ir::bit_width(operand) >= 8)", suite_name='codegen')
row("NAT9 a shift by a constant done by one less (008/04 U13)", VM,
    "(registers[_b(word)]) >> pc[1];", "(registers[_b(word)]) >> (pc[1] >> 1);", suite_name='vm')
row("NAT10 a free conversion's result held apart from its operand (008/04 U13)", "pyco-script/src/codegen/allocation.cpp",
    "*feed = state->shapes_loops ? _held_as(state, value) : value;", "*feed = value;", suite_name='codegen')
row("NAT11 a conversion that isn't free read as its operand (008/04 U13)", "pyco-script/src/codegen/allocation.cpp",
    " || _select(state, owner).shape != _shape_t::free)", ")", suite_name='codegen')
row("NAT12 a conversion between int64 and uint64 asked by its bits alone (008/04 U13, AQ835)", SELECTION,
    "(ir::is_signed(operand) == ir::is_signed(result) || bytecode::set_within(known, bytecode::type_t::uint32))", "(ir::is_signed(operand) == ir::is_signed(result) || bytecode::set_within(known, bytecode::type_t::uint64))", suite_name='codegen')
row("NAT13 a narrow row's result asked by a word that names no type (008/04 U13, AQ836)", SELECTION,
    "                made.word = _row_word(state, selection, row.first_result);\n", "                made.word = selection.shape == _shape_t::immediate ? _row_word(state, selection, row.first_result) : 0;\n", suite_name='codegen')
row("WYS1 a call taken whose callee's slots by ways are past its caller's share (008/03 T18, AQ837)", 'pyco-script/src/ir/inlining.cpp',
    "program->functions.data[row.immediate].ways > share->ways))", "program->functions.data[row.immediate].ways > share->ways + 64))", suite_name='codegen')
row("WYS2 the same of a call taken with the functions it gives (008/03 T18, AQ837)", 'pyco-script/src/ir/inlining.cpp',
    "|| ways > share->ways)", "|| ways > share->ways + 64)", suite_name='codegen')
row("WYS3 a result's slot left to its ways past the share (008/03 T18, AQ837)", 'pyco-script/src/ir/inlining.cpp',
    "if (made->share->ways > 0)", "if (made->share->ways <= 64)", suite_name='codegen')
