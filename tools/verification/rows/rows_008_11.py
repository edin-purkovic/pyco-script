# tools/verification/rows/rows_008_11.py - 008/03-3's rows (plans/008-speed 03 T18 on): a slot's whole write on every
# way, and small functions taken into their callers.
DOMINATORS, IR_VERIFIER, BYTECODE_VERIFIER = 'pyco-script/src/core/dominators.cpp', 'pyco-script/src/ir/ir_verifier.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("WAY1 a node told once what a way hasn't done, and never again (008/03 T18)", DOMINATORS,
    "                    if (queued[next] == 0)\n", "                    if (queued[next] == 0 && left == after)\n", suite_name='core')
row("WAY2 what a way did only by its own node left out (008/03 T18)", DOMINATORS,
    "const uint64_t after = before[node] | done[node];", "const uint64_t after = before[node] | (done[node] & 0);", suite_name='core')
row("WAY3 a slot past the 64th taken as written in bytecode (008/03 T18)", BYTECODE_VERIFIER,
    "if (slot < slots && d.written[slot] == _ASKED && (d.log[slot] == 0 || (*held >> (d.log[slot] - 1) & 1) == 0))", "if (slot < slots && d.written[slot] == _ASKED && d.log[slot] != 0 && (*held >> (d.log[slot] - 1) & 1) == 0)", suite_name='bytecode')
row("WAY4 a result that some way leaves unwritten taken in bytecode (008/03 T18)", BYTECODE_VERIFIER,
    "_note(at, rule_t::result_unwritten, first, first_rule);", "PYCO_SCRIPT_UNUSED(at);", suite_name='bytecode')
row("WAY5 a slot past the 64th given a bit in the IR (008/03 T18)", IR_VERIFIER,
    "if (*bit == 0 && joined->slots == _JOINED)", "if (*bit == 0 && joined->slots == _JOINED + 1)", suite_name='ir')
row("WAY6 the reads that no one write is before never asked again in the IR (008/03 T18)", IR_VERIFIER,
    "kept = kept && _check_joined(verifier, joined);", "kept = kept && (true || _check_joined(verifier, joined));", suite_name='ir')
VM, EMISSION, INLINING, CODEGEN, PROGRAM = 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/codegen/emission.cpp', 'pyco-script/src/ir/inlining.cpp', 'pyco-script/src/codegen/codegen.cpp', 'pyco-script/src/bytecode/bytecode_program.cpp'
row("INL1 an inlined call's step asked before its level (008/03 T19)", VM,
    "                if (depth > context->recursion_limit)\n", "                if (depth > context->recursion_limit && steps < _step_limit(context))\n", suite_name='api')
row("INL2 a trap at the second of two calls counted together told at the first (008/03 T19)", VM,
    "                context->trap_call = call + 1;\n", "                context->trap_call = pc[1] + 1;\n", suite_name='api')
row("INL3 the mark past the records' room where an inlined call nested deeper (008/03 T19)", VM,
    "context->relocate_at_every_call ? 0 : deepest < context->frame_capacity ? deepest : context->frame_capacity;", "context->relocate_at_every_call ? 0 : deepest;", suite_name='api')
row("INL4 a report's frames counted without the inlined ones (008/03 T3)", VM,
    "told += 1 + (call == 0 ? 0 : running.inlined.data[call - 1].level);", "told += 1 + (call == 0 ? 0 : running.inlined.data[call - 1].level * 0);", suite_name='api')
row("INL5 calls joined over a row that may trap (008/03 T19)", EMISSION,
    "state->joined = bytecode::opcode_info(instruction.opcode).traps != 0 || bytecode::ends_by_work(instruction.opcode) ? _NONE : state->joined;", "state->joined = bytecode::ends_by_work(instruction.opcode) ? _NONE : state->joined;", suite_name='codegen')
row("INL6 a function that takes a function value taken itself, which leaves the value to nobody (008/03 T21)", INLINING,
    "(!is_span(program, held.type) && !is_function_value(program, held.type))", "!is_span(program, held.type)", suite_name='codegen')
row("INL7 a function past a limit made plain at once (008/03 T8)", CODEGEN,
    "                        result = _lesser_form(&real, &lesser, ir, options, index, registry, message);\n", "                        result = index < 8 ? _function_result_t::limited : _lesser_form(&real, &lesser, ir, options, index, registry, message);\n", suite_name='codegen')
row("INL8 a row that counts inlined calls held to no level (008/03 T19)", BYTECODE_VERIFIER,
    "return (held && deepest == instruction.b) || _rejected(", "return (held && deepest >= instruction.b) || _rejected(", suite_name='bytecode')
row("INL9 a run begun only where a program has debug info (008/03 T3)", PROGRAM,
    "const bool begins = ends && builder->inlined_call !=", "const bool begins = noted && builder->inlined_call !=", suite_name='bytecode')
row("INL10 what a function that calls itself keeps of its bodies' memory not capped (008/03 T6)", INLINING,
    "calls->cyclic.data[index] != 0 ? limits.cyclic_bytes : UINT64_MAX;", "calls->cyclic.data[index] != 0 ? UINT64_MAX - limits.cyclic_bytes : UINT64_MAX;", suite_name='codegen')
FORWARDING = 'pyco-script/src/ir/forwarding.cpp'
row("NED1 what a loop on one way needs left before the branch (008/03, calls_4)", FORWARDING,
    "(!_dominates(dominance, needed, spread.last) || loops[function->blocks.data[needed].region] != loop); steps++)", "!_dominates(dominance, needed, spread.last); steps++)", suite_name='ir')
row("NED2 a slot that two ways read made on one of them (008/03, calls_4)", FORWARDING,
    "!_dominates(dominance, needed, spread.last) || loops[function->blocks.data[needed].region] != loop); steps++)\n            {\n                needed = dominance->above.data[needed];\n            }\n            const bool may = _dominates(dominance, needed, spread.last) &&",
    "loops[function->blocks.data[needed].region] != loop); steps++)\n            {\n                needed = dominance->above.data[needed];\n            }\n            const bool may = spread.last != UINT32_MAX &&", suite_name='ir')
row("INL11 a function that always traps taken, with what follows its call reached by no way (008/03, AQ830)", INLINING,
    "            taken = taken && returns;\n", "            taken = taken && (returns || rows > 0);\n", suite_name='codegen')
row("INL12 a taken body's block closed where its push was refused (008/03, AQ832)", INLINING,
    "                if (kept)\n                {\n                    _end_block(made); // refused, the block may not be there (AQ832)\n", "                if (kept || made->block > 0)\n                {\n                    _end_block(made); // refused, the block may not be there (AQ832)\n", suite_name='ir')
