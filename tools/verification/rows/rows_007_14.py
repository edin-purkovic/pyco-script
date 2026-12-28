# tools/verification/rows/rows_007_14.py - 007/04-1's rows: a batch, one function over many elements of its host's
# memory.
VM = "pyco-script/src/vm/vm.cpp"
LEN = "pyco-script/src/api/lent.cpp"
row("BAT1 two fields of one struct judged from the first element to the last (overlaps)", LEN,
    "            return after < one.size || after + other.size > stride;\n", "            return after < one.size || after + other.size > 0;\n", suite_name="api")
row("BAT2 an element that ends in the next stride's first word not seen (overlaps)", LEN,
    "after + other.size > stride;\n", "after + other.size > stride + 4;\n", suite_name="api")
row("BAT3 one place against a span judged by the whole span (overlaps)", LEN,
    "            if (!meets || stride == 0 ||", "            if (!meets || one.stride == 0 || other.stride == 0 ||", suite_name="api")
row("BAT4 a sum begun anew at each element (_make_rows)", VM,
    "                if (stride != 0 || (scalar && place.writes))\n", "                if (stride != 0)\n", suite_name="api")
row("BAT5 an element's step counted before its bytes are looked at (_next_element)", VM,
    "                if (row.form != bytecode::NO_TYPE_FORM && !bytecode::value_holds(context->program, row.form, row.from + uint64_t{batch->element} * row.stride)) [[unlikely]]\n",
    "                if (row.form != bytecode::NO_TYPE_FORM && (context->step_budget == 0 || context->steps < context->step_budget) && !bytecode::value_holds(context->program, row.form, row.from + uint64_t{batch->element} * row.stride)) [[unlikely]]\n", suite_name="api")
row("BAT6 an element counted as no step (_next_element)", VM,
    "frame->function);\n            bool stopped = ++context->steps > (", "frame->function);\n            bool stopped = context->steps > (", suite_name="api")
row("BAT7 what an element's strings stood in left for the next (_next_element)", VM,
    "            _zero_counted(callee, frame->memory);\n            for (uint32_t index = 0; index < batch->bound_count;", "            for (uint32_t index = 0; index < batch->bound_count;", suite_name="api")
row("BAT8 a value that is the same for every element left where the one before wrote (_next_element)", VM,
    "                registers[row.at] = _bound(row, uint64_t{batch->element} * row.stride);\n", "                registers[row.at] = row.kind == batch_kind_t::same ? registers[row.at] : _bound(row, uint64_t{batch->element} * row.stride);\n", suite_name="api")
row("BAT9 a plain entry's trap said to have an element (_end_entry)", VM,
    "context->trap_has_element = entry.batch != nullptr && ran == ran_t::trapped;", "context->trap_has_element = ran == ran_t::trapped;", suite_name="api")
row("BAT10 an entry inside a batch held to its first element alone (standing_of)", LEN,
    "const uint32_t stride = entry->batch != nullptr ?", "const uint32_t stride = entry->batch != nullptr && at == UINT32_MAX ?", suite_name="api")
row("BAT11 a result with one place for every element (_spans)", "pyco-script/src/api/entry_calls.cpp",
    "            if (asked->spans != nullptr && place.result)\n", "            if (asked->spans != nullptr && place.result && asked->count > INT32_MAX)\n", suite_name="api")
row("GRW1 each word lent looked for one by one in the whole list (AQ721, 03-2's, its case mended, _listed_count)", VM,
    "if (!counts->whole && counts->looked > _LOOKED_MOST)", "if (!counts->whole && counts->looked > UINT64_MAX - _LOOKED_MOST)", suite_name="api")
row("BAT12 a list of no values taken for a call (AQ732, run_batch)", "pyco-script/src/api/entry_calls.cpp",
    "value_count > 0 ? values : &none, count, value_count, options);", "values, count, value_count, options);", suite_name="api")
row("MKR1 a value made between entries by the last one's own allocator (03-2's, its case written, _begin_making)", VM,
    "context->run_allocator = _is_between(context) ? context->allocator : context->run_allocator;", "context->run_allocator = context->run_allocator != nullptr ? context->run_allocator : context->allocator;", suite_name="api")
row("FND1 a function found by a parameter of a weaker mode (03-2's, its case written, _signature)", "pyco-script/src/host/entries.cpp",
    "function.modes.data[taken] == mode;", "function.modes.data[taken] <= mode;", suite_name="api")
row("TXT1 an entry's own string made as a host's function makes one, which moves the stacks (AQ734, _take_own)", VM,
    "                    if (!_make_text(context, text.data, text.length, &word))\n", "                    if (!make_string(context, text.data, text.length, &word))\n", suite_name="api")
row("DFT3 a field's own zero left to its type's default (03-3's, its case mended, _declare_own_defaults)", "pyco-script/src/ir/builder.cpp",
    "                if (!zero || !_is_all_zero(builder, held.value))\n", "                if ((!zero || type != nullptr) && !_is_all_zero(builder, held.value))\n", suite_name="api")
row("CPY2 what is written in a function's own copy held by nothing (AQ728, 03-3's, its case mended, assign)", "pyco-script/src/api/own_values.cpp",
    "            assigned = !_is_counted(own) || vm::hold_counted(", "            assigned = !_is_counted(own) || size > 0 || vm::hold_counted(", suite_name="api")
