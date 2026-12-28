# tools/verification/rows/rows_007_13.py - 007/03-4's rows: the entry points a host expects, and a script's functions
# called by C++'s own types.
REG = "pyco-script/src/host/registry.cpp"
ENS = "pyco-script/src/host/entries.cpp"
DEC = "pyco-script/src/semantic/declarations.cpp"
HDR = "pyco-script/pyco_script.h"
row("XPT1 an entry point that is missing passes (_check_entries)", DEC,
    "                if (checker->refused || (found._value == 0 && !entry.required))\n", "                if (checker->refused || found._value == 0 || !entry.required)\n", suite_name="semantic")
row("XPT2 an entry point the host expects said to be unused (SYMBOL_ENTRY)", DEC,
    "                row.flags |= SYMBOL_ENTRY;\n", "                row.flags |= entry.required ? 0u : SYMBOL_ENTRY;\n", suite_name="api")
row("XPT3 one entry point expected twice (expect_entry)", REG,
    "                why = core::equal(registry->expected.data[index].name, name) ? \"it is expected already\" : nullptr;\n", "                why = core::equal(registry->expected.data[index].name, name) && index == UINT32_MAX ? \"it is expected already\" : nullptr;\n", suite_name="api")
row("XPT4 a signature shown with names its host never gave (write_signature)", ENS,
    "given.name != nullptr ? given.name : shown ? \"\" : \"value\");\n", "given.name != nullptr ? given.name : shown && index == UINT32_MAX ? \"\" : \"value\");\n", suite_name="api")
row("XPT5 a refusal's sentence cut as a name is (expect_entry)", REG,
    "{.data = said.bytes, .length = said.length}, said.length);", "{.data = said.bytes, .length = said.length}, 96);", suite_name="api")
row("LNT1 a struct with an `owned_t` lent as what the context holds (KIND)", HDR,
    "__is_trivially_copyable(type) ? argument_kind_t::value : argument_kind_t::owned;", "sizeof(type) > 0 ? argument_kind_t::value : argument_kind_t::owned;", suite_name="api")
row("LNT2 what `owned` says is the host's own lent as the context's (passed_t)", HDR,
    "            passed_t(own_t<type> value) : at(value._at), kind(argument_kind_t::owned)\n", "            passed_t(own_t<type> value) : at(value._at), kind(argument_kind_t::value)\n", suite_name="api")
row("STR1 a struct found where a struct inside it lies otherwise (has_fields)", HDR,
    "            held = fields[index]._held(check);\n", "            held = fields[index]._held(check) || index < count;\n", suite_name="api")
row("STR2 a struct asked for its layout wherever it stands (asked_t)", HDR,
    "                    asked = check._asked->types[index] == &SPELLING<own>;\n", "                    asked = check._asked->types[index] == &SPELLING<own> && index == UINT32_MAX;\n", suite_name="api")
row("NST3 the steps of an entry given a budget counted in the one outside it (03-1, _end_entry)", "pyco-script/src/vm/vm.cpp",
    "                context->steps = entry.own_steps ? entry.steps : context->steps;\n", "                context->steps = entry.own_steps ? entry.steps + context->steps : context->steps;\n", suite_name="api")
