# M5's stage 02's first half's rows (plans/007-boundary 02): a host's functions in the block, the VM and the oracles.

VMC = "pyco-script/src/vm/vm.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
VAL = "pyco-script/src/bytecode/host_values.cpp"
CAP = "pyco-script/src/ir/capabilities.cpp"
REG = "pyco-script/src/host/registry.cpp"

row("GIV1 a number a host never gave, taken from what the call left (_results_hold)", VMC,
    "if (!given || (place.record == bytecode::NO_RECORD &&", "if ((!given && place.record != bytecode::NO_RECORD) || (place.record == bytecode::NO_RECORD &&", suite_name="vm")
row("CAN1 a number given back as it is, canonical or not (_results_hold)", VMC,
    "&& !bytecode::scalar_holds(verified, place.form, call->results[place.at])))",
    "&& given && place.at > 0 && !bytecode::scalar_holds(verified, place.form, call->results[place.at])))", suite_name="vm")
row("LNT1 a value lent for writing read back unlooked at (_results_hold)", VMC,
    ": !place.checked || bytecode::settle_value(", ": !place.checked || place.at > 0 || bytecode::settle_value(", suite_name="vm")
row("TRP1 a trap raised that the function does not name (call_host)", VMC,
    "named = named || callee.traps.data[trap] == call.raised - 1;", "named = named || callee.traps.data[trap] != UINT32_MAX;", suite_name="vm")
row("REL1 what a call made kept past the call (call_host)", VMC,
    "            release_made(context, call.made);\n            context->host_call = outer;", "            PYCO_SCRIPT_UNUSED(call.made);\n            context->host_call = outer;", suite_name="vm")
row("FEN1 a float environment a host left changed, said by no one (call_host)", VMC,
    "if (core::enter_float_environment()._changed) [[unlikely]] // which", "if (core::enter_float_environment()._changed && callee.called == nullptr) [[unlikely]] // which", suite_name="vm")
row("BSY1 a second entry over the one that runs (run)", VMC,
    "            if (context->running)\n            {\n                breach(", "            if (context->running && context->frame_count == 0)\n            {\n                breach(", suite_name="vm")
row("LIM1 limits a host sets taken by the entry that runs (set_limits)", VMC,
    "            if (context->running)\n            {\n                // Asked for", "            if (context->running && recursion_limit == 0)\n            {\n                // Asked for", suite_name="vm")
row("ORD1 two functions of the host's in either order (_check_host_functions)", VER,
    "                    held = order < 0;\n", "                    held = order != 0;\n", suite_name="bytecode")
row("QUI1 a function that reads and writes what it is lent (_check_host_functions)", VER,
    "bool quiet = held && (entry[5] == static_cast<uint32_t>(host_effect_t::pure) || entry[5] == static_cast<uint32_t>(host_effect_t::reads));",
    "bool quiet = held && entry[5] == static_cast<uint32_t>(host_effect_t::pure);", suite_name="bytecode")
row("RCV1 a method of a type its receiver is not (_check_host_functions)", VER,
    " || verifier->host_function_forms[first] != entry[2] - 1))", " || forms == first))", suite_name="bytecode")
row("RCV2 a method that takes nothing, its result taken for its receiver (_check_host_functions)", VER,
    "return taken[1] > 0 && (verifier->types[taken[0]] !=", "return taken[1] > 0 && (taken[2] == 0 || verifier->types[taken[0]] !=", suite_name="bytecode")
row("FRM1 a form of another type than its number's (_host_forms_hold)", VER,
    "scalar < scalars && types[parameters + scalar] == type :", "scalar < scalars :", suite_name="bytecode")
row("CLB1 a name's dot any byte (_host_names_next)", VER,
    "(dot == 0 || names[module] == '.')", "(dot == 0 || names[module] != 0)", suite_name="bytecode")
row("OPT1 an empty optional's value left as the host wrote it (_walk)", VAL,
    "                            memset(at, 0, presence); //", "                            memset(at, 0, 0 * presence); //", suite_name="vm")
row("PAD1 the bytes past a case's payload left as the host wrote them (_walk)", VAL,
    "static_cast<size_t>(record_layout(verified, shown.operand).size - end)); // likewise", "static_cast<size_t>(record_layout(verified, shown.operand).size - end) * 0); // likewise", suite_name="vm")
row("CAS1 an enum's cases looked for from 0 alone (_has_case)", VAL,
    "return low < form.child_count && values[low] == bits;", "return low < form.child_count && values[low] == bits && low == bits;", suite_name="vm")
row("ORC1 an enum's cases taken in the order they are written (_order_cases)", VER,
    "kept = form.kind != text_kind_t::enumeration || core::stable_sort(", "kept = form.kind != text_kind_t::enumeration || form.child_count > 1000 || core::stable_sort(", suite_name="vm")
row("HLV1 an enum's value looked for among each of its cases (_has_case)", VAL,
    "            uint32_t low = 0;\n            uint32_t high = form.child_count;\n            while (low < high)\n",
    "            uint32_t low = 0;\n            while (low < form.child_count && values[low] != bits)\n            {\n                low++;\n            }\n            uint32_t high = low;\n            while (low < high)\n", suite_name="vm")
row("MDE1 a map a host fills looked for through all the call made (insert_entry)", VMC,
    "            uint32_t held = slot == 0 ? 0 : _map(slot)->made_at;\n",
    "            uint32_t held = slot == 0 ? 0 : context->made_count;\n            while (held > 0 && context->made[held - 1].word != slot)\n            {\n                held--;\n            }\n", suite_name="vm")
row("OWN1 a script's map changed in place by a host that reads it (insert_entry)", VMC,
    "            if (!own && slot != 0)\n            {\n                _raise_count(&_map(slot)->count);", "            if (!own && slot != 0 && _map(slot)->count > 1)\n            {\n                _raise_count(&_map(slot)->count);", suite_name="vm")
row("OUT1 a map an outer call made taken for the inner one's own (insert_entry)", VMC,
    "            bool own = held > first && held <= context->made_count &&", "            bool own = held > 0 * first && held <= context->made_count &&", suite_name="vm")
row("GVN1 the bits of what was given, a signature's results' alone (host_call_t)", "pyco-script/src/vm/vm.h",
    "uint64_t given[(bytecode::RESULTS_MAXIMUM + bytecode::PARAMETERS_MAXIMUM + 63) / 64];", "uint64_t given[(bytecode::RESULTS_MAXIMUM + 64) / 64];", suite_name="vm")
row("HCP1 a host's function's ends taken for a script's own traps (check_capabilities)", CAP,
    "capabilities |= (info.traps & _HOSTED) != 0 ? CAPABILITY_HOST : 0;", "capabilities |= (info.traps & _HOSTED) != 0 ? CAPABILITY_TRAPS : 0;", suite_name="ir")
# 007-01-6's trial missed this one: the case gave the module a second field, which brought it in anyway.
row("NED1 a module met through another's types alone left out (_needed)", REG,
    "return known || core::push(&registry->needs,", "return known || row.kind == type_kind_t::structure || core::push(&registry->needs,", suite_name="api")
row("SWP1 a call of the host's emitted as the script's own function's (_call)", "pyco-script/src/codegen/emission.cpp",
    "            if (row.opcode == ir::opcode_t::host_call)\n", "            if (row.opcode == ir::opcode_t::host_call && row.immediate > 0)\n", suite_name="codegen")
