# tools/verification/rows/rows_007_25.py - 007/07-4's rows: a module drawn with its program (tests/drawn_module/, tests/generator/host_module.cpp), a row's text read as a signature's part (AQ765), a number asked for in place (AQ766), what a host is told held between the two levels (AQ768), a promise kept told as broken (AQ769), a write into what another variable shares (AQ770), and a host's struct given its default from the start (AQ773).
row("HMD1 a number written by the host taken to its low byte (write)", 'pyco-script/src/api/api_calls.cpp',
    "call->results[place->back] = bits;", "call->results[place->back] = bits & 0xFF;", suite_name='generator')
row("HMD2 the module's trap never raised (serve.cpp _run)", 'tests/drawn_module/serve.cpp',
    "const bool raises = _value(served, statement.value).bits != 0;", "const bool raises = _value(served, statement.value).bits != 0 && false;", suite_name='generator')
row("HMD3 a table's steps written and none of their values (host_module.cpp _pass_table)", 'tests/generator/host_module.cpp',
    "_pass(numbers, &row.value, EXPRESSIONS_MOST);", "row.value = 0;", suite_name='generator')
row("ROW1 a parameter's text read as a type in memory is (_read_function)", 'pyco-script/src/host/registry.cpp',
    ".type = _given_type(registry, given.type, 0, true, &reason, &refused)", ".type = _given_type(registry, given.type, 0, false, &reason, &refused)", suite_name='api')
row("ROW2 a result's text so read", 'pyco-script/src/host/registry.cpp',
    "uint32_t type = _given_type(registry, row.results[index], 0, true, &reason, &refused);", "uint32_t type = _given_type(registry, row.results[index], 0, false, &reason, &refused);", suite_name='api')
row("ROW3 a given function's own rows so read (_given_function)", 'pyco-script/src/host/registry.cpp',
    "_given_type(registry, row.type, level + 1, true, reason, refused)", "_given_type(registry, row.type, level + 1, false, reason, refused)", suite_name='api')
row("ROW4 a text inside another type read as a signature's part (_given_type)", 'pyco-script/src/host/registry.cpp',
    "_given_type(registry, *given.element, level + 1, false, reason, refused)", "_given_type(registry, *given.element, level + 1, true, reason, refused)", suite_name='api')
row("LNT1 a number asked for in place told as another type's (lent_bytes)", 'pyco-script/src/api/api_calls.cpp',
    "if (scalar != nullptr && scalar->writes)", "if (scalar != nullptr && scalar->writes && false)", suite_name='api')
row("SHR1 an array's elements lent where another variable shares them (own_elements)", 'pyco-script/src/vm/vm.cpp',
    "bytecode::array_header_t *own = length == 0 ? nullptr : _unique(context, slot, element, length);", "bytecode::array_header_t *own = length == 0 ? nullptr : _array(_word_at(slot)); PYCO_SCRIPT_UNUSED(element);", suite_name='generator')
row("PRM1 a right function told to have broken its promise (_bits_of)", 'pyco-script/src/api/api_calls.cpp',
    "*bits = core::to_bits<int8_t>(value.as.int8);", "*bits = static_cast<uint8_t>(value.as.int8);", suite_name='generator')
row("LVL3 an event let go when it is optimized (_may_go)", 'pyco-script/src/ir/passes.cpp',
    "bool goes = (called.effect == bytecode::host_effect_t::reads || ", "bool goes = (called.effect == bytecode::host_effect_t::event || called.effect == bytecode::host_effect_t::reads || ", suite_name='generator')
row("LVL1 a call that writes its host let go when nobody uses its result (passes.cpp), by the drawn programs", 'pyco-script/src/ir/passes.cpp',
    "bool goes = (called.effect == bytecode::host_effect_t::reads || ", "bool goes = (called.effect == bytecode::host_effect_t::writes || called.effect == bytecode::host_effect_t::reads || ", suite_name='generator')
row("LVL2 the same, by the examples", 'pyco-script/src/ir/passes.cpp',
    "bool goes = (called.effect == bytecode::host_effect_t::reads || ", "bool goes = (called.effect == bytecode::host_effect_t::writes || called.effect == bytecode::host_effect_t::reads || ", suite_name='spec')
row("DFT4 a host's struct with no default of its own from the start (_made_structure)", 'pyco-script/src/semantic/host_modules.cpp',
    "kept = _default_value(checker, type)._value != 0;", "kept = kept || _default_value(checker, type)._value != 0;", suite_name='api')
