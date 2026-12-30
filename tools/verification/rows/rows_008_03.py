# tools/verification/rows/rows_008_03.py - 008/01-3's rows: a slot's address taken once before its loop (B, L4, L5), a
# loop's round in one row (C1, L7, L8), and a header written again where a loop goes back to it (C4, L6).
ALLOCATION, EMISSION = 'pyco-script/src/codegen/allocation.cpp', 'pyco-script/src/codegen/emission.cpp'
row("EVR1 an address that only an arm takes loaded before the loop (008/01 L5)", ALLOCATION,
    "state->every_round.data[block] = state->comes_back.data[block] != 0 && state->reached_over.data[innermost] <= place;", "state->every_round.data[block] = state->comes_back.data[block] != 0;", suite_name='codegen')
row("EVR2 a round that a `continue` ends taken for one that goes on (008/01 L5)", ALLOCATION,
    "uint32_t to = state->rank.data[target] <= place ? UINT32_MAX : state->rank.data[target];", "uint32_t to = state->rank.data[target];", suite_name='codegen')
row("EVR3 an inner loop that is left taken for one that never comes back (008/01 L5)", ALLOCATION,
    "                    if (left != _NONE && comes_back)\n", "                    if (left != _NONE && comes_back && false)\n", suite_name='codegen')
row("HOI1 two fields of one struct under one address (008/01 L4)", ALLOCATION,
    "key = uint64_t{held} << 32 | function->path.data[access.first_index + level];", "key = uint64_t{held} << 32 | (function->path.data[access.first_index + level] & 0);", suite_name='codegen', ctest='^pyco-script-answers-loops$')
row("HOI2 a constant's field reached from no constant (008/01 L4)", EMISSION,
    "            if (state->slot_constant.data[load.slot] != _NONE)\n", "            if (state->slot_constant.data[load.slot] != _NONE && false)\n", suite_name='codegen', ctest='^pyco-script-answers-loops$')
row("HOI3 the addresses hoisted again where they passed r254 (008/01 L4)", ALLOCATION,
    "uint32_t loop = state->hoisting ? state->outermost_loop.data[block] : _NONE;", "uint32_t loop = state->hoisting || state->shapes_loops ? state->outermost_loop.data[block] : _NONE;", suite_name='codegen')
row("HOI4 a field made in the register that its slot's others are made from, before them (008/01 L12)", EMISSION,
    "].base != _NONE) == (pass == 0) && !_address_path(", "].base != _NONE) == (pass == 1) && !_address_path(", suite_name='codegen')
row("NCI1 a narrow constant written past its 16 bits (AQ804)", 'pyco-script/src/codegen/selection.cpp',
    "? (word & 0xFFFF) | bytecode::narrow_word(type_of(operand)) : word;", "? word | bytecode::narrow_word(type_of(operand)) : word;", suite_name='codegen')
row("RND1 a round that counts by any constant (008/01 L7)", EMISSION,
    "state->function->values.data[values[slot]].bits == 1 && !_value_is_constant(state, other)", "state->function->values.data[values[slot]].bits != 0 && !_value_is_constant(state, other)", suite_name='codegen')
row("RND2 a round that goes back to any instruction taken (008/01 L8)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (rounds && (verifier->code[", "if (rounds && false && (verifier->code[", suite_name='bytecode')
row("RND3 a round that spends a step past the budget (008/01 C1)", 'pyco-script/src/vm/vm.cpp',
    "        if (steps < budget && !_interrupted(context)) [[likely]]  ", "        if (steps <= budget && !_interrupted(context)) [[likely]] ", suite_name='api')
row("RND4 a round whose counter is read between its add and its compare (008/01 L7)", EMISSION,
    "last = state->fused.data[instruction] || state->dropped.data[instruction];", "last = true;", suite_name='codegen')
row("RND5 a round against a register taken to write nothing (AQ807)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    ": _writes_value(format);", ": _writes_value(format) && format != format_t::round_registers;", suite_name='bytecode')
row("RND6 a round against a constant taken to write nothing (AQ807)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    ": _writes_value(format);", ": _writes_value(format) && format != format_t::round_short;", suite_name='bytecode')
row("RND7 the evaluator's round whose end is its counter from before (AQ805)", 'tests/evaluator/evaluator.cpp',
    "bytecode::short_immediate(instruction) : registers[instruction.b]));\n                    if (counted >= end", "bytecode::short_immediate(instruction) : registers[instruction.b] - (instruction.a == instruction.b ? 1 : 0)));\n                    if (counted >= end", suite_name='vm')
row("AGN1 a header of any size written again (008/01 L6)", EMISSION,
    "constexpr uint32_t _AGAIN_MOST = 8;", "constexpr uint32_t _AGAIN_MOST = 800;", suite_name='codegen')
row("AGN2 a header that calls written again (008/01 L6)", EMISSION,
    "again = !ir::is_call(ir::operation_info(_instruction(state, row.first_instruction + index).opcode).form);", "again = _instruction(state, row.first_instruction + index).block == block;", suite_name='codegen')
row("AGN3 a header that lets go of a value written again (008/01 L6)", EMISSION,
    "state->header_loop.data[block] != _NONE && state->release_next == first_release &&", "state->header_loop.data[block] != _NONE && state->release_next >= first_release &&", suite_name='codegen')
row("AGN4 a header written again past the room its function has (008/01 L6)", EMISSION,
    "carried && state->words_left >= uint64_t{state->again_words.data[target]} + 4)", "carried)", suite_name='codegen')
