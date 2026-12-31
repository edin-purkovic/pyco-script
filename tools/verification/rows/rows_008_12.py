# tools/verification/rows/rows_008_12.py - 008/03-4's rows (plans/008-speed 03 T22): a function taken with those that
# its call gives it.
INLINING, IR_VERIFIER = 'pyco-script/src/ir/inlining.cpp', 'pyco-script/src/ir/ir_verifier.cpp'
row("KNO1 a function given that is past the cap taken with its taker (008/03 T22, T10)", INLINING,
    "calls->rows.data[made] <= _cap_of(program, calls, limits, made);", "calls->rows.data[made] <= 4 * _cap_of(program, calls, limits, made);", suite_name='codegen')
row("KNO2 a taken loop's body left where the callee had it (008/03 T22)", INLINING,
    "                    row.body += taken->first_block;\n", "", suite_name='codegen')
row("KNO3 what a function given captured left out of the call that names it (008/03 T22)", INLINING,
    "            if (known && maker->access_count > 1)\n", "            if (known && maker->access_count > 2)\n", suite_name='codegen')
row("KNO4 the memory of a function given not counted (008/03 T22, T6)", INLINING,
    "                        bytes += calls->bytes.data[made];\n", "", suite_name='codegen')
row("KNO5 a row of a built-in given held to a place of its own (008/03 T22)", IR_VERIFIER,
    "const bool no_source = taken ? program->functions.data[checked->inlined.data[row.inlined].callee].no_source : checked->no_source;", "const bool no_source = taken && row.inlined == UINT32_MAX ? program->functions.data[checked->inlined.data[row.inlined].callee].no_source : checked->no_source;", suite_name='api')
row("KNO6 a function given behind its takers in the order (008/03 T22, T9)", INLINING,
    "row.instructions.data[instruction].opcode == opcode_t::call || row.instructions.data[instruction].opcode == opcode_t::function_make)", "row.instructions.data[instruction].opcode == opcode_t::call)", suite_name='codegen')
