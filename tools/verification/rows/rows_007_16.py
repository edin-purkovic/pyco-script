# tools/verification/rows/rows_007_16.py - 007/04-3's rows: a script's function in its host's hands.
VM = "pyco-script/src/vm/vm.cpp"
API = "pyco-script/src/api/api_calls.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
HST = "pyco-script/src/host/host.cpp"
REG = "pyco-script/src/host/registry.cpp"
row("GIV1 every call that is given a function numbered alike (call_host)", VM,
    "                call.number = context->given_calls;\n", "                call.number = context->given_calls != 0 ? 1 : 0;\n", suite_name="api")
row("GIV2 the captures left to what the element before left of them (_make_rows)", VM,
    "            if (entered.captures != nullptr) // the same for each,", "            if (entered.captures != nullptr && batch->count == 0) // the same for each,", suite_name="api")
row("GIV3 a handle looked for in the innermost call alone (find_given)", VM,
    "                call = call->outer;\n            }\n            if (call == nullptr)", "                call = nullptr;\n            }\n            if (call == nullptr)", suite_name="api")
row("GIV4 the function's captures left out of its first registers (_take_values)", VM,
    "            if (entered.captures != nullptr) // its last parameter,", "            if (entered.captures != nullptr && base == UINT32_MAX) // its last parameter,", suite_name="codegen")
row("GIV5 the element untold where the frame has no place (_frame_of)", API,
    ".has_source = false, .has_element = entered && machine.trap_has_element,", ".has_source = false, .has_element = entered && machine.trap_has_element && machine.elements_done == UINT32_MAX,", suite_name="api")
row("FRM1 a value of a function's type passed otherwise (_function_form_holds)", VER,
    "                held = children[at].value_low == (at < taken.parameters - results ? uint32_t{modes[at]} : FUNCTION_RESULT);\n", "                held = children[at].value_low == (at < taken.parameters - results ? uint32_t{modes[at]} : FUNCTION_RESULT) || children[at].value_low < FUNCTION_RESULT;\n", suite_name="bytecode")
row("FRM2 a function given to a host's that runs no script (_functions_given)", VER,
    " && entry[5] == static_cast<uint32_t>(host_effect_t::may_call_script));", " && entry[5] != HOST_EFFECT_COUNT);", suite_name="bytecode")
row("FRM3 a function's form reached by a format (_formats_hold)", VER,
    "                if (form.kind == text_kind_t::interface || form.kind == text_kind_t::function)\n                {\n                    return _rejected(", "                if (form.kind == text_kind_t::interface)\n                {\n                    return _rejected(", suite_name="bytecode")
row("HLD9 a host's function type passed otherwise taken for the program's (_same_type)", HST,
    "                        *same = child.value_low == (at < host.count ? static_cast<uint32_t>(given.mode) : bytecode::FUNCTION_RESULT);\n", "                        *same = child.value_low <= bytecode::FUNCTION_RESULT;\n", suite_name="api")
row("REF1 a function's type that gives back a span taken (function_type)", REG,
    "                why = kind == type_kind_t::span || kind == type_kind_t::function ? \"a function gives", "                why = kind == type_kind_t::function ? \"a function gives", suite_name="api")
