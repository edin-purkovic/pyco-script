# M5's stage 02's last part's rows (plans/007-boundary 02): a host's functions by C++'s own types, and the calls of a
# host's that dead code may drop.

API = "pyco-script/src/api/api_calls.cpp"
HDR = "pyco-script/pyco_script.h"
HST = "pyco-script/src/host/host.cpp"
PAS = "pyco-script/src/ir/passes.cpp"
REG = "pyco-script/src/host/registry.cpp"

row("DRP1 an unused call that may raise a trap dropped (T1, _may_go)", PAS,
    "called.effect == bytecode::host_effect_t::pure) && called.trap_count == 0;", "called.effect == bytecode::host_effect_t::pure);", suite_name="codegen")
row("DRP2 an unused call of a function that reads kept (B6, _may_go)", PAS,
    "bool goes = (called.effect == bytecode::host_effect_t::reads || called.effect", "bool goes = (called.effect", suite_name="codegen")
row("DRP3 an unused call that gives a struct dropped (N2, _may_go)", PAS,
    "                goes = !is_structure(core::at(&program->types, first + index));\n", "                goes = !is_structure(core::at(&program->types, first + index)) || goes;\n", suite_name="codegen")
row("BCK1 a `T &` never written back (taken_t)", HDR,
    "                write_bytes(call, index, this->bytes, sizeof(type));\n", "                static_cast<void>(call);\n                static_cast<void>(index);\n", suite_name="codegen")
row("WBO1 a `T &` written back before the function's result is given (between_t)", HDR,
    "                    gives::give_all(call, _own(call, own, each...));\n", "                    const result value = _own(call, own, each...);\n                    (each.written(call, at), ...);\n                    gives::give_all(call, value);\n", suite_name="codegen")
row("CPY1 a scalar's bytes taken for a struct's (copy_argument)", API,
    "        if (bytecode::scalar_layout(place->type).size != size)\n", "        if (bytecode::scalar_layout(place->type).size == size)\n", suite_name="api")
row("SPL1 a type called by another type's name in a script (_spelled)", REG,
    "            if (hash == 0 || (known != nullptr && *known != type))\n", "            if (hash == 0 || (known != nullptr && *known != type && spelling.length > 99))\n", suite_name="api")
row("SPL2 a typed maker's type not kept by its spelling (give_functions)", HST,
    "(form != bytecode::NO_TYPE_FORM && !bytecode::set_host_type_form(program, asked.hash, form));", "(form == bytecode::NO_TYPE_FORM && !bytecode::set_host_type_form(program, asked.hash, 0));", suite_name="api")
row("SPN1 a span made for a dropped call left behind (AQ718, _roots)", PAS,
    "                    goes->data[maker == UINT32_MAX ? index : maker] = 1;\n", "                    goes->data[index] = maker == UINT32_MAX ? 1 : 2;\n", suite_name="codegen")
row("SPN2 a call dropped with the slice made for it, which may trap (AQ718, _roots)", PAS,
    "function->instructions.data[maker].opcode == opcode_t::span_make;", "function->instructions.data[maker].opcode != opcode_t::host_call;", suite_name="codegen")
row("PLC1 a span of what holds a string written where it stands (in_place, _read_function)", REG,
    "bool in_place = row.signature == nullptr && row.parameters[index].in_place;", "bool in_place = row.signature != nullptr && row.parameters[index].in_place;", suite_name="api")
row("ALK1 two types a language calls alike, the first of them made (_ask)", REG,
    "asked.other = asked.type != type && asked.other == UINT32_MAX ? type : asked.other;", "asked.other = asked.type == type && asked.other != UINT32_MAX ? type : asked.other;", suite_name="api")
