# tools/verification/rows/rows_007_17.py - 007/05-1's rows: a host's events; and two of 04's, a batch with an allocator of its own.
ENT = "pyco-script/src/api/entry_calls.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
HST = "pyco-script/src/host/host.cpp"
REG = "pyco-script/src/host/registry.cpp"
BLD = "pyco-script/src/ir/builder.cpp"
PAS = "pyco-script/src/ir/passes.cpp"
EXP = "pyco-script/src/semantic/expressions.cpp"
CAL = "pyco-script/src/semantic/semantic_calls.cpp"
row("EMT1 E2003's fix written where a value is expected (_script_call)", CAL,
    "                if (checker->current->stated == arguments)\n", "                if (checker->current->stated != UINT32_MAX)\n", suite_name="semantic")
row("EMT2 an `emit` that runs nothing (_stated)", BLD,
    "return _kind(builder, expression) == node_kind_t::emit ? _child(builder, expression, 0) : expression;", "return _kind(builder, expression) == node_kind_t::emit ? _child(builder, _child(builder, expression, 0), 0) : expression;", suite_name="spec")
row("EMT3 an event's result taken by the block's rule (_takes_values_alone)", VER,
    "            bool held = taken[2] == 0;\n", "            bool held = taken[2] != UINT32_MAX;\n", suite_name="bytecode")
row("EMT4 an event's reference taken by the block's rule (_takes_values_alone)", VER,
    "                held = verifier->modes[taken[4] + parameter] == static_cast<uint8_t>(parameter_mode_t::value);\n            }\n            for (uint32_t slot = 0; slot < view.slot_count",
    "                held = verifier->modes[taken[4] + parameter] <= static_cast<uint8_t>(parameter_mode_t::mutable_reference);\n            }\n            for (uint32_t slot = 0; slot < view.slot_count", suite_name="bytecode")
row("EMT5 a type's event taken by the block's rule (_check_host_functions)", VER,
    "(event && (typed || entry[8] != 0 || !_takes_values_alone(verifier, entry[4])))", "(event && (entry[8] != 0 || !_takes_values_alone(verifier, entry[4])))", suite_name="bytecode")
row("EMT6 an event that names a trap taken by the block's rule (_check_host_functions)", VER,
    "(event && (typed || entry[8] != 0 || !_takes_values_alone(verifier, entry[4])))", "(event && (typed || !_takes_values_alone(verifier, entry[4])))", suite_name="bytecode")
row("EMT7 a record an event gives back taken by the block's rule (_takes_values_alone)", VER,
    "held = view.slots[slot].kind == slot_kind_t::parameter && !_is_view(verifier, view.slots[slot].record);", "held = !_is_view(verifier, view.slots[slot].record);", suite_name="bytecode")
row("EMT8 a program's event taken for a host's function (_same_used_function)", HST,
    "            if (called.effect != function.effect)\n", "            if (called.effect != function.effect && called.effect != bytecode::host_effect_t::event)\n", suite_name="api")
row("EMT9 an event dropped as a call that only reads (_mark)", PAS,
    "bool goes = (called.effect == bytecode::host_effect_t::reads || called.effect == bytecode::host_effect_t::pure)", "bool goes = (called.effect == bytecode::host_effect_t::reads || called.effect == bytecode::host_effect_t::event)", suite_name="codegen")
row("EMT10 an event's name taken for a value (_symbol_operand)", EXP,
    "                if (row.flags & SYMBOL_EVENT)\n", "                if ((row.flags & SYMBOL_EVENT) && row.module == UINT32_MAX)\n", suite_name="semantic")
row("EMT11 an event with a reference or a span declared (_read_function)", REG,
    "                                    : event && !alone ", "                                    : event && !alone && type.kind == type_kind_t::function ", suite_name="api")
row("EMT12 a host that doesn't listen given nothing to call (add_event)", REG,
    ".called = event->received != nullptr ? event->received : _unheard,", ".called = event->received,", suite_name="api")
row("EMT13 a call after `emit` that calls no event taken (_emit)", CAL,
    "            bool event = checker->current->emitted != arguments;\n", "            bool event = checker->current->emitted != arguments || statement;\n", suite_name="semantic")
row("EMT14 an `emit` whose event is one among its arguments (_script_call, AQ737)", CAL,
    "            if (event && !plain)\n", "            if (event)\n", suite_name="semantic")
row("EMT15 a statement's call never taken back (_expression_statement, AQ737)", "pyco-script/src/semantic/bodies.cpp",
    "            body->stated = outer;\n", "            body->stated = outer != 0 ? outer : body->stated;\n", suite_name="semantic")
row("MEM1 an allocator of its own taken for a batch whose values outlive it (_is_held)", ENT,
    "        if (options.run_allocator != nullptr && callee.counted)\n", "        if (options.run_allocator != nullptr && callee.counted && asked->spans == nullptr)\n", suite_name="api")
row("MEM2 a batch over the host's own inside an entry that has an allocator of its own (_is_counted_right)", ENT,
    "machine.entry != nullptr && machine.run_allocator != machine.allocator; index++)", "machine.entry != nullptr && machine.run_allocator != machine.allocator && asked->spans == nullptr; index++)", suite_name="api")
row("RSL1 a run's trap past the last error kept taken for refused memory (_report_run_stack, AQ738)", "pyco-script/src/semantic/constants.cpp",
    "                    diagnostics::label(checker->diagnostics, label.range, core::view(text));\n", "                    kept = diagnostics::label(checker->diagnostics, label.range, core::view(text));\n", suite_name="spec")
row("LVG1 what an element's strings stood in left for the next (_next_element, 04-1's BAT7)", "pyco-script/src/vm/vm.cpp",
    "            _zero_counted(callee, frame->memory);\n            for (uint32_t index = 0; index < batch->bound_count;", "            for (uint32_t index = 0; index < batch->bound_count;", suite_name="api")
row("LVG2 the same in the short turn (_next_plainly)", "pyco-script/src/vm/vm.cpp",
    "            _zero_counted(*batch->callee, frame->memory);\n", "", suite_name="api")
row("SPC1 a range formed before what it is of is known to end in the address space (_spans, AQ751)", "pyco-script/src/api/entry_calls.cpp",
    "        // Before any range is formed, here or later: none ends past the last address (AQ751).\n", "        PYCO_SCRIPT_UNUSED(_range(asked, index).to);\n", suite_name="api", preset="sanitize")
row("SAI1 why a batch ended said once what its elements stood in is gone (enter_batch, AQ755)", "pyco-script/src/vm/vm.cpp",
    "            if (ran == ran_t::refused)\n            {\n                refusing.say(refusing.asked, batch.wrong, batch.element);\n            }\n            _end_entry(context, verified, ran); //",
    "            _end_entry(context, verified, ran);\n            if (ran == ran_t::refused)\n            {\n                refusing.say(refusing.asked, batch.wrong, batch.element);\n            }\n            //", suite_name="api")
