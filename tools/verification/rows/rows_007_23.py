# tools/verification/rows/rows_007_23.py - 007/07-3's rows: a property's traps from C++'s types (AQ760), the tables of a program with nothing to call (AQ762), each type's default worked out once (AQ761), and a reason's end (AQ763).
row("PRP1 a property's getter given no trap of those it may raise (add_property)", 'pyco-script/pyco_script.h',
    ".get = typed::row(name, get, {.effect = effect_t::reads, .traps = options.traps}), .set = typed::row(", ".get = typed::row(name, get, {.effect = effect_t::reads, .traps = {}}), .set = typed::row(", suite_name='api')
row("PRP2 a property's setter given none (add_property)", 'pyco-script/pyco_script.h',
    ".set = typed::row(name, set, {.effect = {}, .traps = options.traps})", ".set = typed::row(name, set, {})", suite_name='api')
row("PRP3 a property with no setter given none (add_property)", 'pyco-script/pyco_script.h',
    ".traps = options.traps}), .set = {}};", ".traps = {}}), .set = {}};", suite_name='api')
row("BAR1 no table for a program of types alone (_make_host_callees)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    "if (functions && text_form_count(program) == verified->_checked_form_count && text_child_count(program) == verified->_case_value_count && host_trap_count(program) == verified->_given_trap_count)", "if (functions)", suite_name='api')
row("BAR2 a type's default asked of each it holds anew (_default_of)", 'pyco-script/src/api/own_values.cpp',
    "if ((known[form] & KNOWN) != 0)", "if ((known[form] & KNOWN) != 0 && bytecode::text_form(block, form).kind != bytecode::text_kind_t::structure)", suite_name='api')
row("BAR3 a default that isn't zero told as one (_default_of)", 'pyco-script/src/api/own_values.cpp',
    "const uint8_t zero = !given.past && _is_zero_given(block, type, given.value) ? api::ZERO_DEFAULT : uint8_t{0};", "const uint8_t zero = !given.past || _is_zero_given(block, type, given.value) ? api::ZERO_DEFAULT : uint8_t{0};", suite_name='api')
row("RSN1 a reason's end left unwritten (end_reason)", 'pyco-script/src/api/api.h',
    "why->text[why->length] = '\\0';", "why->text[why->length] |= 0;", suite_name='api')
row("RSN2 no room kept for a reason's end (room_for)", 'pyco-script/src/api/api.h',
    "static_cast<uint32_t>(sizeof(why->text)) - 1 : 0", "static_cast<uint32_t>(sizeof(why->text)) : 0", suite_name='api')
