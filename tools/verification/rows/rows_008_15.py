# tools/verification/rows/rows_008_15.py - 008/04-3's rows (plans/008-speed 04 U12): what a row says of itself, so a run
# asks no more: an immediate's widening, a remainder's divisor, a fixed array's shape and a round's counter.
OPCODES, BLOCK, VM, SELECTION = 'pyco-script/src/bytecode/opcodes.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/codegen/selection.cpp'
row("WID1 a load of an immediate accepted with another widening than its type's (008/04 U12)", OPCODES,
    "(widens && first >> 24 != widening(", "(widens && first >> 24 != 0 && first >> 24 != 0xFF && first >> 24 != widening(", suite_name='bytecode')
row("WID2 a negative immediate loaded with nothing above it (008/04 U12)", VM,
    "static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(_c<F, P>(word, pc)))) << 32 | pc[1];", "static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(_c<F, P>(word & 0xFFFFFF, pc)))) << 32 | pc[1];", suite_name='vm')
row("REM1 a remainder's row by 0 accepted (008/04 U12)", BLOCK,
    "if (!takes_immediate(instruction.opcode, instruction.word))", "if (!takes_immediate(instruction.opcode, instruction.word) && instruction.word != 0)", suite_name='bytecode')
row("REM2 a remainder by -1 selected as a row that doesn't take it (008/04 U12)", SELECTION,
    "slot = remainder && !bytecode::takes_immediate(bytecode::opcode_t::remainder_immediate_int32, word) ? _NONE : 1;", "slot = remainder && word == 0 ? _NONE : 1;", suite_name='api')
row("RND1 a round's counter left past the largest int where it ends (008/04 U12)", VM,
    "            registers[_a(word)] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(round)));", "            registers[_a(word)] = static_cast<uint64_t>(round);                                           ", suite_name='vm')
