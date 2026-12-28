# M5's stage 02's second half's rows (plans/007-boundary 02): a host's functions, methods and properties in the checker
# and the builder, and what a function does inside a call.

API = "pyco-script/src/api/api_calls.cpp"
BOD = "pyco-script/src/semantic/bodies.cpp"
CAL = "pyco-script/src/semantic/semantic_calls.cpp"
IRB = "pyco-script/src/ir/builder.cpp"
HST = "pyco-script/src/host/host.cpp"
REG = "pyco-script/src/host/registry.cpp"

row("GET1 a property written whole got first (_assign_property)", IRB,
    "            if (parts.property == _count(builder, target))\n", "            if (parts.property == _count(builder, target) && place.slot == 0)\n", suite_name="codegen")
row("GVB1 a value a property gave looked for again beside its method's arguments (_optional_steps)", IRB,
    "(in_place && beside && !given_beside)", "(in_place && beside && (!given_beside || beside))", suite_name="codegen")
row("PTH1 a property's element found again after a call's arguments (_is_path)", IRB,
    "return semantic::path_name(builder->tree, node, end) != 0 && _path_from(builder, node, end) == 1;",
    "return semantic::path_name(builder->tree, node, end) != 0 && _path_from(builder, node, end) < end;", suite_name="codegen")
row("RDO1 a property without a setter written (_property_target)", BOD,
    "            if (_row(checker, property).field_count < 2)\n", "            if (_row(checker, property).field_count < 1)\n", suite_name="semantic")
row("ELM1 an element of a host's array written through its property (_property_target)", BOD,
    "if (element && !is_fixed(&checker->model->types,", "if (element && index > at + 1 && !is_fixed(&checker->model->types,", suite_name="semantic")
row("LND1 a property's value lent to a `&mutable` parameter (_mutable_argument)", CAL,
    "                if (!same(passed, TYPE_ERROR) && _property_argument(checker, context, inner))\n",
    "                if (same(passed, TYPE_ERROR) && _property_argument(checker, context, inner))\n", suite_name="semantic")
row("HLD1 a `&mutable` loop over a property's array (_held_place)", BOD,
    "                if (writable)\n                {\n                    _property_lent(", "                if (writable && property == 0)\n                {\n                    _property_lent(", suite_name="semantic")
row("CON1 a constant that reads a host's property (_property_read)", CAL,
    "            if (checker->current == nullptr || checker->current->set_alone != suffix)\n", "            if (checker->current != nullptr && checker->current->set_alone != suffix && context.file == UINT32_MAX)\n", suite_name="semantic")
row("FOR1 a trap of another name raised (raise)", API,
    "bytecode::host_trap_hash(call->context->program, named) == trap._name ? named + 1", "trap._name != 0 ? named + 1", suite_name="api")
row("PRT1 an array made of parts half as large (_made_of)", API,
    "_part_size(call, form, 0) == first_size &&", "_part_size(call, form, 0) >= first_size &&", suite_name="api")
row("CHK1 an array of bools lent in place (lent_elements)", API,
    "if (bytecode::form_checked(call->context->program, element) || (", "if ((", suite_name="api")
row("STR1 a type met inside a struct's field alone given no form (_keep_forms)", HST,
    "bool structure = host.kind == type_kind_t::structure;", "bool structure = host.kind == type_kind_t::structure && number == UINT32_MAX;", suite_name="api")
row("QUI2 a function that only reads and writes what it is lent (_read_function)", REG,
    "made->effect == bytecode::host_effect_t::pure || made->effect == bytecode::host_effect_t::reads;", "made->effect == bytecode::host_effect_t::pure;", suite_name="api")
row("QVL1 another module's function passed by its name there (AQ709, _held_value)", IRB,
    "== semantic::resolution_t::export_name ? 1 : 0;\n                bool argument", "== semantic::resolution_t::export_name && count > 9 ? 1 : 0;\n                bool argument", suite_name="codegen")
row("QCV1 a struct's conversion by its module's name (AQ710, _callee_of)", CAL,
    "            else if (structure && at < syntax::child_count(context.tree, node) &&", "            else if (structure && at == 1 && at < syntax::child_count(context.tree, node) &&", suite_name="codegen")
row("PRV1 another module's private method called (AQ711, _private_method)", CAL,
    "(_row(checker, method).flags & SYMBOL_EXPORTED) || _row(checker, method).module == context.module)", "(_row(checker, method).flags & SYMBOL_EXPORTED) || _row(checker, method).module != UINT32_MAX)", suite_name="semantic")
row("PRV2 a constraint's method held to the generic's module (AQ711, _private_method)", CAL,
    "            if (checker->instance_table != nullptr || method._value == 0 ||", "            if (method._value == 0 ||", suite_name="semantic")
row("OOM1 a function that ran out of memory taken for one that raised nothing it names (call_host)", "pyco-script/src/vm/vm.cpp",
    "if (call.breach == breach_t::none && call.raised == RAISED_OUT_OF_MEMORY)", "if (call.breach == breach_t::none && call.raised == RAISED_OUT_OF_MEMORY && callee.called == nullptr)", suite_name="vm")
row("TXT1 a text that is no UTF-8 taken for a lack of memory (give_text)", API,
    "        if (core::valid_utf8_length(text.data, text.length) != text.length)\n", "        if (core::valid_utf8_length(text.data, text.length) > text.length)\n", suite_name="api")
row("RTY1 a host's method's receiver of the type of the symbol after it (AQ712, _receiver_type)", IRB,
    "            return has_place(row) ? semantic::symbol(model, {method._value + 1}).type :", "            return has_place(row) || row.kind == semantic::symbol_kind_t::method ? semantic::symbol(model, {method._value + 1}).type :", suite_name="codegen")
row("STP1 a property written through `?.` (AQ713, _property_target)", BOD,
    "            if (at == 0 || stepped)\n", "            if (at == 0 || (stepped && count > 9))\n", suite_name="semantic")
row("EFF1 a function of a weaker effect in the host a program is given to (_same_used_function)", HST,
    "            if (called.effect != function.effect)\n", "            if (called.effect < function.effect)\n", suite_name="api")
row("HTR1 a trap of the host's that the program doesn't know (_same_traps)", HST,
    "at < called.traps.count + function.trap_count; at++)", "at < called.traps.count + function.trap_count && at < called.traps.count; at++)", suite_name="api")
row("HND1 a type of the program's own found by its place among the host's types (AQ714, give_functions)", HST,
    "                uint64_t known = bytecode::name_hash(host.name);\n", "                uint64_t known = bytecode::name_hash(host.name) + (number % 2);\n", suite_name="api")
row("HSH1 two types of one hash taken for one (AQ714, _add_type)", REG,
    "            const uint32_t *same = core::find(&registry->type_hashes, hash);\n            if (hash == 0 || same != nullptr)\n", "            const uint32_t *same = core::find(&registry->type_hashes, hash);\n            if (hash == 0 || (same != nullptr && type.name.length > 99))\n", suite_name="api")
row("ELW1 an element of an array written where the function's result holds it too (AQ715, write_element)", API,
    "if (kind == bytecode::text_kind_t::array && !vm::own_elements(call->context, place->form, slot, &first))", "if (kind == bytecode::text_kind_t::array && (first = const_cast<uint8_t *>(static_cast<const uint8_t *>(elements_of(slot, &count)))) == nullptr)", suite_name="api")
row("ELW2 an element past the last written (AQ715, write_element)", API,
    "        if (element >= count)\n", "        if (element > count)\n", suite_name="api")
row("SET1 a property's `set` with nothing to call taken for none (AQ716, add_property)", REG,
    "if (property->get.called == nullptr || (part && !written))", "if (property->get.called == nullptr || (part && !written && registry == nullptr))", suite_name="api")
row("SRT1 a key named through its module left out of its sort (AQ717, _sort_by)", IRB,
    "            uint32_t key_node = _argument_node(builder, _child(builder, arguments, 0));\n            type_t key_type = _type(builder, key_node);\n",
    "            uint32_t key_node = _argument_node(builder, _child(builder, arguments, 0));\n            type_t key_type = _type(builder, _held_value(builder, key_node));\n", suite_name="codegen")
row("DSC1 a dropped constant built as a value that is used (AQ719, _drop)", IRB,
    "            bool constant = semantic::value_of(builder->model, builder->file, node)._value != 0;\n            if (!constant &&", "            bool constant = semantic::value_of(builder->model, builder->file, node)._value == UINT32_MAX;\n            if (!constant &&", suite_name="codegen")
row("DSC2 a function's name dropped among several taken for one stored (AQ720, _dropped)", BOD,
    "            return count == syntax::child_count(context.tree, targets) && _kind(", "            return count == syntax::child_count(context.tree, targets) && count == 1 && _kind(", suite_name="codegen")
