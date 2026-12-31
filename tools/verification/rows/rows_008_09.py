# tools/verification/rows/rows_008_09.py - 008/03-1's rows (plans/008-speed 03 T13, T14): what a call asks, the two
# short returns, and the interrupt as the limit that steps are held to.
VM, BYTECODE_VERIFIER = 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("CAL2 a call's step asked before its depth (008/03 T13)", VM,
    "if (context->frame_count >= context->recursion_limit)\n", "if (context->frame_count >= context->recursion_limit && steps < _step_limit(context))\n", suite_name='api')
row("CAL3 a frame so deep for the first time not told (008/03 T13)", VM,
    "_set_deepest(context, count + 1);", "_set_deepest(context, count);", suite_name='vm')
row("CAL4 the counted slots of a frame that a call through a value pushed not zeroed (008/03 T13)", VM,
    "            _zero_counted(*callee, frame->memory);\n            pc = callee->code;", "            PYCO_SCRIPT_UNUSED(*callee);\n            pc = callee->code;", suite_name='api')
row("CAL5 a frame that a call through a value pushed left standing where its memory is refused (008/03 T13)", VM,
    "                    context->frame_count--;\n                    frame--;\n                    trap = bytecode::trap_t::out_of_memory;", "                    frame--;\n                    trap = bytecode::trap_t::out_of_memory;", suite_name='api')
row("RET1 a return of one that gives a frame's memory to nobody (008/03 T13)", VM,
    "            if (frame->memory != nullptr || frame->call == nullptr) [[unlikely]]\n            {\n                goto _return_whole;\n            }\n            registers[0] = registers[_a(word)];", "            if (frame->call == nullptr) [[unlikely]]\n            {\n                goto _return_whole;\n            }\n            registers[0] = registers[_a(word)];", suite_name='vm')
row("RET2 a return of one or of none that gives another count (008/03 T13)", BYTECODE_VERIFIER,
    "(instruction.opcode == opcode_t::return_value && instruction.b != 1)", "(instruction.opcode == opcode_t::return_value && instruction.b > 1)", suite_name='bytecode')
row("INT1 an interrupt that stood there lost where a limit is set (008/03 T14)", VM,
    "if (core::exchange_relaxed(&context->_step_limit, limit) == 0)", "if (core::exchange_relaxed(&context->_step_limit, limit) == 0 && context->interrupt_met)", suite_name='api')
row("INT2 an interrupt that was met left standing (008/03 T14)", VM,
    "                core::store_relaxed(&context->_step_limit, UINT64_MAX); // the next entry holds its own\n", "", suite_name='api')
row("STP1 a place named by steps that a refused allocation never wrote (AQ827)", 'pyco-script/src/ir/forwarding.cpp',
    ".first_index = kept ? first : 0, .index_count = kept ? count : 0};", ".first_index = kept ? first : first, .index_count = kept ? count : count};", suite_name='ir')
