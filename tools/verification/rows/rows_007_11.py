# M5's stage 03's second part's rows (plans/007-boundary 03-2): an entry's values, each at its address.

ENT = "pyco-script/src/api/entry_calls.cpp"
HEN = "pyco-script/src/host/entries.cpp"
HVA = "pyco-script/src/bytecode/host_values.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
VM = "pyco-script/src/vm/vm.cpp"

row("SIZ1 a value smaller than its type's taken (_stands)", ENT,
    "        if (value.size != layout.size)\n", "        if (value.size > layout.size)\n", suite_name="api")
row("ALN1 a value at no multiple of its alignment taken (_stands)", ENT,
    "        if (address == 0 || address % layout.alignment != 0)\n", "        if (address == 0)\n", suite_name="api")
row("RNG1 an empty span taken for one that overlaps (_overlaps)", ENT,
    "        return one.from != one.to && other.from != other.to && one.from < other.to && other.from < one.to;\n", "        return one.from < other.to && other.from < one.to;\n", suite_name="api")
row("RNG2 what a script lent by `&` written by an entry inside (_is_free)", ENT,
    "                if (!inside || (range.writes && !given.writes))\n", "                if (!inside)\n", suite_name="api")
row("RNG3 what an outer entry reads written by one inside it (_is_free)", ENT,
    "                    if ((range.writes || held.writes) && _overlaps(range, held))\n", "                    if (held.writes && _overlaps(range, held))\n", suite_name="api")
row("CPS1 what an entry is given by value read where the host has it (AQ727, _take_own)", VM,
    "                    *from = reinterpret_cast<uintptr_t>(own);\n                }\n                own += ", "                }\n                own += ", suite_name="api")
row("CPS2 what an entry is given by value with no count of its own (AQ727, _take_own)", VM,
    "                    if (place.counted)\n", "                    if (place.counted && size == 0)\n", suite_name="api")
row("OWN1 a host's own array written in a copy (_is_in_place)", VM,
    "            if (!place.counted || value.kind == argument_kind_t::owned)\n", "            if (!place.counted)\n", suite_name="api")
row("OWN2 the context's array written where the host holds it (_is_in_place)", VM,
    "            if (!place.counted || value.kind == argument_kind_t::owned)\n", "            if (!place.counted || value.kind == argument_kind_t::owned || value.kind == argument_kind_t::value)\n", suite_name="api")
row("OWN3 what the context alone holds lent as the host's own (_held_as)", VM,
    "count <= listed + reached ? held_t::borrowed", "count < listed + reached ? held_t::borrowed", suite_name="api")
row("OWN4 the host's own lent as the context's (_held_as)", VM,
    "bytecode::is_programs(program, word) ? held_t::right : held_t::foreign;", "bytecode::is_programs(program, word) ? held_t::right : held_t::right;", suite_name="api")
row("RCH1 what the context's arrays hold not looked for (AQ722, _count_reach)", VM,
    "            while (kept && reach.waiting.count > 0)\n", "            while (kept && reach.waiting.count == UINT32_MAX)\n", suite_name="api")
row("GRW1 each word lent looked for one by one in the whole list (AQ721, _listed_count)", VM,
    "if (!counts->whole && counts->looked > _LOOKED_MOST)", "if (!counts->whole && counts->looked > UINT64_MAX - _LOOKED_MOST)", suite_name="api")
row("RLS1 what stood before an entry kept past its end (_started)", VM,
    "            _release_first(context, outer == nullptr ? entry.made : 0);\n", "            _release_first(context, 0);\n", suite_name="api")
row("HLP1 a program freed under what it gave (_kept_bytes)", VM,
    ".kind = made_kind_t::record, .holds = true, .size = record, .program = context->program, .allocator = context->run_allocator};\n                bytecode::hold(context->program);\n",
    ".kind = made_kind_t::record, .holds = false, .size = record, .program = context->program, .allocator = context->run_allocator};\n", suite_name="api")
row("MKR1 a value made between entries by the last one's own allocator (_begin_making)", VM,
    "context->run_allocator = _is_between(context) ? context->allocator : context->run_allocator;", "context->run_allocator = context->run_allocator != nullptr ? context->run_allocator : context->allocator;", suite_name="api")
row("TYP1 a script's own type unknown by its whole name (keep_types)", HEN,
    "root.length == 0 ? 1 : 2;\n", "root.length == 0 ? 1 : 1;\n", suite_name="api")
row("FND1 a function found by a parameter of another mode (_signature)", HEN,
    "asked->same = asked->same && own && function.modes.data[taken] == mode;", "asked->same = asked->same && own && function.modes.data[taken] <= mode;", suite_name="api")
row("PLC2 a wrong byte's element said as the one after it (_say_wrong)", HVA,
    "                uint32_t part = walk[level].next - 1;\n", "                uint32_t part = walk[level].next;\n", suite_name="api")
row("FMT1 a format of what holds an interface's value (_formats_hold)", VER,
    "                if (form.kind == text_kind_t::interface)\n                {\n                    return _rejected(verifier, rule_t::text_format, NO_FUNCTION, NO_OFFSET);\n", "                if (form.kind == text_kind_t::interface && waiting == UINT32_MAX)\n                {\n                    return _rejected(verifier, rule_t::text_format, NO_FUNCTION, NO_OFFSET);\n", suite_name="bytecode")
row("ARN1 the host's own written under another call's allocator (_is_counted_right)", ENT,
    "machine.entry != nullptr && machine.run_allocator != machine.allocator; index++)", "machine.entry != nullptr && machine.run_allocator == nullptr; index++)", suite_name="api")
row("HLP2 a made value of another program that doesn't hold it (_hold_made)", VM,
    "(_is_between(context) || program != standing.program)", "(_is_between(context) || (program != standing.program && standing.program == nullptr))", suite_name="api")
row("PRG1 an array of another program's types taken (AQ723, _is_anothers_block)", VM,
    "_array(word)->element != row.fields.data[0];", "_array(word)->element == UINT32_MAX;", suite_name="api")
row("PRG2 another program's constant taken (AQ723, _is_anothers_block)", VM,
    "                return !bytecode::is_programs(program, word);\n", "                return word == 0 && !bytecode::is_programs(program, word);\n", suite_name="api")
row("PRG3 another program's value given to a host's function's caller (AQ723, store_value)", VM,
    "form, value) || is_anothers(context->program, type, value, &kind))", "form, value) || (is_anothers(context->program, type, value, &kind) && value == nullptr))", suite_name="api")
row("PRN1 a result inside another type named without its parentheses (AQ724, _say_form)", HEN,
    "                core::append(why, operand ? \"(\" : \"\");\n", "                core::append(why, operand && index == UINT32_MAX ? \"(\" : \"\");\n", suite_name="api")
row("PRN2 a parameter that may fail read by its success alone (AQ724, _type)", HEN,
    "            if (!_joined(asked, false))\n", "            if (!_joined(asked, false) || level == 0)\n", suite_name="api")
