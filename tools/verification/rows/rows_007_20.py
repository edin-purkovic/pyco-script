# tools/verification/rows/rows_007_20.py - 007/05-4's rows: a value made anew in another program.
ACR = "pyco-script/src/api/copy_across.cpp"
row("ACR1 a number taken for one of another type (_how)", ACR,
    "            return made.operand == held.operand ? _carried_t::bits : _carried_t::nothing;\n", "            return made.operand == held.operand || made.operand != UINT32_MAX ? _carried_t::bits : _carried_t::nothing;\n", suite_name="api")
row("ACR2 a map whose key lost a field taken, its keys fallen together (_keys_apart)", ACR,
    "                apart = place != bytecode::NOT_LISTED && _keys_apart(", "                apart = place == bytecode::NOT_LISTED || _keys_apart(", suite_name="api")
row("ACR3 a map whose key's enum lost a payload taken (_keys_apart)", ACR,
    "                    apart = found != bytecode::NOT_LISTED && _keys_apart(", "                    apart = found == bytecode::NOT_LISTED || _keys_apart(", suite_name="api")
row("ACR4 a zero below zero told as something (_holds_something)", ACR,
    "            return floating ? (bits << (64 - 8 * size + 1)) != 0 : bits != 0;", "            return floating && size == 0 ? (bits << (64 - 8 * size + 1)) != 0 : bits != 0;", suite_name="api")
row("ACR5 one place told as often as elements have it (_left)", ACR,
    "        if (!crossing->telling || !crossing->kept || crossing->steps.data[step].told)\n", "        if (!crossing->telling || !crossing->kept)\n", suite_name="api")
row("ACR6 what an array's elements began as left zero (_defaults)", ACR,
    "            api::write_default(crossing.program, form, made);\n            for (uint64_t done = 1;", "            for (uint64_t done = 1;", suite_name="api")
row("ACR7 an entry under a case that is gone filed under the first (_cross_key)", ACR,
    "            if (place == bytecode::NOT_LISTED)\n            {\n                return false;\n            }\n            const uint32_t before", "            if (place == bytecode::NOT_LISTED)\n            {\n                return true;\n            }\n            const uint32_t before", suite_name="api")
row("ACR8 a payload's fields by their places (_cross_payload)", ACR,
    "            const uint32_t found = first == bytecode::NOT_LISTED ? first : crossing->parts.data[first + field];\n            const uint8_t *old_at", "            const uint32_t found = first == bytecode::NOT_LISTED ? first : crossing->parts.data[first + field] < field ? field : crossing->parts.data[first + field];\n            const uint8_t *old_at", suite_name="api")
row("ACR9 a payload that is new left without its default (_cross)", ACR,
    "                api::write_default(crossing->program, _child_form(crossing->block, made, place), to + bytecode::field_offset(crossing->program, made.operand, place));\n", "", suite_name="api")
row("ACR10 what a shorter fixed array loses not told (_cross)", ACR,
    "from + uint64_t{both} * old_shape.stride, old_shape.length - both, 0, old_shape.stride);\n", "from + uint64_t{both} * old_shape.stride, 0, 0, old_shape.stride);\n", suite_name="api")
row("ACR11 a new block held by the list alone, which lets go of it (_store)", ACR,
    "        if (word != 0)\n        {\n            vm::retain_value(", "        if (word != 0 && to == nullptr)\n        {\n            vm::retain_value(", suite_name="api")
row("ACR12 a map's values told and made from the last (_cross_map)", ACR,
    "            for (uint32_t low = first, high = crossing->waiting.count; low + 1 < high; low++)\n", "            for (uint32_t low = first, high = crossing->waiting.count; low + 1 < high && low < first; low++)\n", suite_name="api")
row("ACR13 what was made when the allocator refused left standing (copy_across)", ACR,
    "        else if (value != nullptr)\n        {\n            _let_go(&crossing, own.form, value);\n        }\n", "", suite_name="api")
row("ACR14 a value kept past an entry's own allocator (copy_across)", ACR,
    "api::has_own_default(program, own, &said) && api::is_together(context->machine, &said);\n", "api::has_own_default(program, own, &said);\n", suite_name="api")
row("ACR15 a map whose maps lose their keys taken (_how)", ACR,
    "            return values && _keys_apart(crossing, _child_form(crossing->block, made, 0), _child_form(crossing->old_block, held, 0)) ?", "            return values && (_keys_apart(crossing, _child_form(crossing->block, made, 0), _child_form(crossing->old_block, held, 0)) || made.kind == held.kind) ?", suite_name="api")
row("ACR16 a result's side with no default begun as nothing (_cross, AQ747)", ACR,
    "            if (!api::has_default(crossing->block, payload)) // as an enum's case", "            if (!api::has_default(crossing->block, payload) && which == 0) // as an enum's case", suite_name="api")
row("ACR17 the value itself told as a part with no name (copy_across, AQ745)", ACR,
    "                const bool whole = crossing.first_left == 0; //", "                const bool whole = crossing.first_left == 0 && crossing.left == 0; //", suite_name="api")
