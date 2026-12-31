# tools/verification/rows/rows_008_10.py - 008/03-2's rows (plans/008-speed 03 T15): what an entry asks of its values
# no more, and what it still asks.
VM, ENTRY_CALLS, LENT, BYTECODE_VERIFIER = 'pyco-script/src/vm/vm.cpp', 'pyco-script/src/api/entry_calls.cpp', 'pyco-script/src/api/lent.cpp', 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("ENT1 a scalar that is written told as one that nothing meets (008/03 T15)", BYTECODE_VERIFIER,
    "made.lent_count += record || place.writes ? 1 : 0;", "made.lent_count += record ? 1 : 0;", suite_name='api')
row("ENT2 a batch's scalars passed by as a call's are (008/03 T15)", ENTRY_CALLS,
    "(asked->spans == nullptr && callee.lent_count < 2)", "callee.lent_count < 2", suite_name='api')
row("ENT3 a scalar's alignment asked no more (008/03 T15)", ENTRY_CALLS,
    "value.address != nullptr && reinterpret_cast<uintptr_t>(value.address) % layout.alignment == 0 &&", "value.address != nullptr &&", suite_name='api')
row("ENT4 a scalar that the outer entry writes passed by (008/03 T15)", LENT,
    "if (place.record == bytecode::NO_RECORD && !place.writes && given.spans == nullptr)", "if (place.record == bytecode::NO_RECORD && given.spans == nullptr)", suite_name='api')
row("ENT5 a parameter that counts, by value, never asked whose program its blocks are of (008/03 T15)", BYTECODE_VERIFIER,
    "made.holds = made.holds || (place.counted && !place.result);", "made.holds = made.holds || (place.counted && place.writes);", suite_name='api')
row("ENT6 an entry inside another leaves it its own limit of steps (008/03 T17)", VM,
    "                _hold_steps(context); // the outer's again\n", "", suite_name='api')
row("ENT7 an interrupt that was sent between two entries lost as the next begins (008/03 T17)", VM,
    "if (core::exchange_relaxed(&context->_step_limit, limit) == 0)", "if (core::exchange_relaxed(&context->_step_limit, limit) == 0 && context->entry->outer != nullptr)", suite_name='api')
row("ENT8 the mark of the entry before left standing (008/03 T13, T15)", VM,
    "_set_deepest(context, outer == nullptr ? 1 : context->deepest);", "context->deepest = outer == nullptr ? 1 : context->deepest;", suite_name='api')
