# M5's stage 03's third part's rows (plans/007-boundary 03-3): a state the host keeps.

OWN = "pyco-script/src/api/own_values.cpp"
HEN = "pyco-script/src/host/entries.cpp"
IRB = "pyco-script/src/ir/builder.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
VM = "pyco-script/src/vm/vm.cpp"

row("CPV1 a copy that counts nothing (copy)", OWN,
    "        if (copied && _is_counted(own))\n", "        if (copied && _is_counted(own) && size == UINT32_MAX)\n", suite_name="api")
row("ASN1 the old value let go before the new one is counted (assign)", OWN,
    "                vm::retain_value(own.program, own.type - bytecode::RECORD_BASE, static_cast<uint8_t *>(to));\n                vm::release_value(&context->machine, own.program, own.type - bytecode::RECORD_BASE, old);\n",
    "                vm::release_value(&context->machine, own.program, own.type - bytecode::RECORD_BASE, old);\n                vm::retain_value(own.program, own.type - bytecode::RECORD_BASE, static_cast<uint8_t *>(to));\n", suite_name="api")
row("ANP1 another program's value kept as this one's (_holds)", OWN,
    "        if (held && vm::is_anothers(own.program, own.type, value, &kind)) // T3\n", "        if (held && vm::is_anothers(own.program, own.type, value, &kind) && what == nullptr) // T3\n", suite_name="api")
row("INI1 a fixed array's elements but the first left zero (_write_default)", "pyco-script/src/api/own_values.cpp",
    "            for (uint64_t made = 1; made < shape.length; made *= 2)\n", "            for (uint64_t made = 1; made < shape.length && element == UINT32_MAX; made *= 2)\n", suite_name="api")
row("INI2 an enum's first case taken for zero (_write_default)", OWN,
    "            const uint64_t bits = uint64_t{first.value_high} << 32 | first.value_low;\n", "            const uint64_t bits = uint64_t{first.value_high} << 32;\n", suite_name="api")
row("LAY1 a field at another place taken (_has_field)", OWN,
    "        return own->offset == offset;\n", "        return own->offset <= offset || offset == 0;\n", suite_name="api")
row("LAY2 a field the host names twice taken (has_layout)", OWN,
    "                    known = known && (type->fields[before].name == nullptr || !core::equal(given, core::text(type->fields[before].name)));\n",
    "                    known = known && (type->fields[before].name != nullptr || !core::equal(given, core::text(type->fields[before].name)));\n", suite_name="api")
row("SPT1 a type's text named as it was given (_operand)", HEN,
    "core::equal(name, core::text(\"int32\")) ? core::text(\"int\") :", "core::equal(name, core::text(\"int32\")) ? name :", suite_name="api")
row("DFT1 the defaults of what a type holds not kept (_declare_type_defaults)", IRB,
    "                for (uint32_t child = 0; child < row.child_count && row.kind != text_kind_t::enumeration && kept; child++)\n                {\n                    kept = core::push(&waiting,",
    "                for (uint32_t child = 0; child < row.child_count && row.kind == text_kind_t::structure && kept; child++)\n                {\n                    kept = core::push(&waiting,", suite_name="api")
row("DFT2 a default of another record's than its field's passes the verifier (_default_holds)", VER,
    "            return _host_value_holds(verifier, *held, value);\n", "            return _host_value_holds(verifier, *held, value) || held->kind == text_kind_t::structure;\n", suite_name="bytecode")
row("DFT3 a field's own zero left to its type's default (_declare_own_defaults)", IRB,
    "                if (!zero || !_is_all_zero(builder, held.value))\n", "                if ((!zero || type != nullptr) && !_is_all_zero(builder, held.value))\n", suite_name="api")
row("STY1 a state that an entry was lent by `&` let go under it (AQ726, standing_of)", "pyco-script/src/api/lent.cpp",
    "                    if (((range.writes || held.writes) && overlaps(range, held)) ||", "                    if ((held.writes && overlaps(range, held)) ||", suite_name="api")
row("STY2 what an entry reaches through an array written over under it (AQ726, is_reached)", VM,
    "                    reach->found = reach->found || (reach->from < array->elements", "                    reach->found = reach->found || (reach->to == nullptr && reach->from < array->elements", suite_name="api")
row("STY3 a state that an outer entry was lent let go inside another (AQ726, standing_of)", "pyco-script/src/api/lent.cpp",
    "entry != nullptr && range.from != range.to; entry = entry->outer)\n", "entry != nullptr && range.from != range.to; entry = entry == machine.entry ? nullptr : entry->outer)\n", suite_name="api")
row("CPY1 a function's own copy written over as the host's own is (AQ728, _copied)", "pyco-script/src/api/own_values.cpp",
    "                return index > machine.host_call->made ? _copied_t::here : _copied_t::waits;\n", "                return index > machine.host_call->made ? _copied_t::none : _copied_t::waits;\n", suite_name="api")
row("CPY2 what is written in a function's own copy held by nothing (AQ728, assign)", "pyco-script/src/api/own_values.cpp",
    "            assigned = !_is_counted(own) || vm::hold_counted(", "            assigned = !_is_counted(own) || size > 0 || vm::hold_counted(", suite_name="api")
row("HLD1 a result let go by its host (AQ729, _is_hosts)", "pyco-script/src/api/own_values.cpp",
    "        return held == vm::held_t::right;\n", "        return held != vm::held_t::unknown;\n", suite_name="api")
row("APT1 the host's own let go under an entry's own allocator (AQ730, _is_together)", "pyco-script/src/api/own_values.cpp",
    "        return together;\n", "        return together || said != nullptr;\n", suite_name="api")
row("RLV1 a state given back to the entry's own allocator (release_value)", VM,
    "            context->run_allocator = context->allocator;\n            _count_record(context, record, at, _counting_t::release);\n", "            _count_record(context, record, at, _counting_t::release);\n", suite_name="api")
