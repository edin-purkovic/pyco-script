# tools/verification/rows/rows_008_16.py - 008/04-4's rows (plans/008-speed 04 U3): a loop's round that spends the
# steps of the calls taken after its step, and one over an array (U5) that takes the next element.
BLOCK, VM, EMISSION, PROGRAM = 'pyco-script/src/bytecode/bytecode_verifier.cpp', 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/codegen/emission.cpp', 'pyco-script/src/bytecode/bytecode_program.cpp'
row("CNT1 a round accepted that some way reaches past the count (008/04 U3)", BLOCK,
    "&& d.placed[verifier->in_degree.data[target_of(at, words, instruction.word)]] == 0)", "&& d.placed[verifier->in_degree.data[target_of(at, words, instruction.word)]] == UINT32_MAX)", suite_name='bytecode')
row("CNT2 a round accepted that goes past another row than the count (008/04 U3)", BLOCK,
    "(verifier->code[counted] & 0xFF) != CODE<opcode_t::call_inlined>)", "(verifier->code[counted] & 0xFF) == CODE<opcode_t::extended>)", suite_name='bytecode')
row("CNT3 a round's calls spent one step past the budget (008/04 U3)", VM,
    "if (PYCO_SCRIPT_VM_AT_ONCE(asked <= _step_limit(context))) [[likely]]", "if (PYCO_SCRIPT_VM_AT_ONCE(asked - 1 <= _step_limit(context))) [[likely]]", suite_name='api')
row("CNT4 a round that spends its calls' steps and not its loop's (008/04 U3)", VM,
    "                steps = asked;                                                                       \\\n", "                steps = asked - 1;                                                                   \\\n", suite_name='api')
row("CNT5 a round after which no call is counted taken for one (008/04 U3)", PROGRAM,
    "(*_word_at(builder, at + 1) & 0xFF) == CODE<opcode_t::call_inlined>;", "(*_word_at(builder, at + 1) & 0xFF) != CODE<opcode_t::extended>;", suite_name='codegen')
row("ARR1 a round that loads from an array that its loop pushes to (008/04 E)", "pyco-script/src/codegen/emission.cpp",
    "const bool leaves = form == ir::form_t::array_store ||", "const bool leaves = form == ir::form_t::array_store || form == ir::form_t::array_push ||", suite_name='codegen')
row("ARR2 a round over an array accepted before a row of another array (008/04 E)", "pyco-script/src/bytecode/bytecode.h",
    "(word >> 16 & 0xFF) == array &&", "(word >> 16 & 0xFF) <= array &&", suite_name='bytecode')
row("ARR3 a round over an array ended below its first element (008/04 E)", "pyco-script/src/vm/vm.cpp",
    "        else if (static_cast<int64_t>(index) >= 0) ", "        else if (static_cast<int64_t>(index) >= -1)", suite_name='vm')
row("ARR4 a round over an array that spends a step past the budget (008/04 E)", "pyco-script/src/vm/vm.cpp",
    "steps < _step_limit(context) && (!WRITES ||", "steps <= _step_limit(context) && (!WRITES ||", suite_name='vm')
row("ARR5 an array measured, then grown before its loop, loaded from by its round (008/04 E)", "pyco-script/src/codegen/emission.cpp",
    "(state->position.data[instruction] <= from || ", "(state->position.data[instruction] <= from || state->position.data[instruction] < state->block_start.data[header] || ", suite_name='codegen')
row("ARR6 an array measured before two loops, and grown in the outer after the inner (008/04 E)", "pyco-script/src/codegen/emission.cpp",
    "                until = state->region_last.data[loop];\n", "                until = until > from ? until : state->region_last.data[loop];\n", suite_name='codegen')
row("ARR7 an element of an array that another holds too lent by its loop's round (008/04 E)", "pyco-script/src/vm/vm.cpp",
    "(!WRITES || _is_own(_array(held)))", "(!WRITES || _array(held)->owner == nullptr)", suite_name='api')
