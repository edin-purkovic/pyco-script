# tools/verification/rows/rows_007_19.py - 007/05-3's rows: what a program declares.
LST = "pyco-script/src/semantic/listing.cpp"
REF = "pyco-script/src/api/reflection.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
IRB = "pyco-script/src/ir/builder.cpp"
row("LST1 a comment's lines told with the blank after their `#` (_documented)", LST,
    "                at += at < text.length && text.data[at] == ' ' ? 1 : 0;\n", "                at += at < text.length && text.data[at] == '\\t' ? 1 : 0;\n", suite_name="api")
row("LST2 an instance that only another's field holds unlisted (list_declarations)", LST,
    "                _meet_members(&lister, lister.instances.data[index]);\n", "                _meet_members(&lister, lister.instances.data[0]);\n", suite_name="api")
row("LST3 an untyped constant past `int` seen as another type (_constant_type)", LST,
    "core::fits(value, 64, true, &bits) ? TYPE_INT64 :", "core::fits(value, 64, true, &bits) ? TYPE_FLOAT64 :", suite_name="api")
row("LST4 an interface's mutable member said to read its receiver (_list_interface)", LST,
    "type, true, (row.flags & SYMBOL_MUTABLE) != 0, false);\n", "type, true, (row.flags & SYMBOL_MUTABLE) != 0 && index == 0, false);\n", suite_name="api")
row("LST5 an instance's member documented as itself, which it isn't (_member)", REF,
    ".documentation = _listed_text(block, bytecode::member(block, noted).documentation),", ".documentation = _listed_text(block, row.documentation),", suite_name="api")
row("LST6 an instance's annotations not its generic's (_notes)", REF,
    "        row = row.origin == bytecode::NOT_LISTED ? row :", "        row = row.origin == bytecode::NOT_LISTED || row.member_count > 0 ? row :", suite_name="api")
row("LST7 a payload's field placed from its payload's start (_field_offset)", REF,
    "        return bytecode::field_offset(&program->verified, shown.operand, which) + bytecode::field_offset(", "        return bytecode::field_offset(", suite_name="api")
row("LST8 an instance's members read beside its generic's type parameters (member_at)", REF,
    "            noted = origin.first_member + (origin.member_count - row.member_count) + index;\n", "            noted = origin.first_member + index;\n", suite_name="api")
row("LST9 a module's first declaration said to be the one's before it (_module_of)", REF,
    "            low = bytecode::declared_module(block, middle).first <= index ? middle : low;\n", "            low = bytecode::declared_module(block, middle).first < index ? middle : low;\n", suite_name="api")
row("LST10 another field's name taken (_members_match)", VER,
    "                held = _same_text(verifier, walk, row[0], child.name_first, child.name_length);\n", "                held = _same_text(verifier, walk, row[0], child.name_first, child.name_length) || index > 0;\n", suite_name="api")
row("LST11 a constant's value of another type taken (_declaration_row_holds)", VER,
    "array[2] == 1 && array[0] == verifier->text_types.data[row[2]]);\n", "array[2] == 1 && array[0] != UINT32_MAX);\n", suite_name="api")
row("LST12 an annotation's element out of its order taken (_check_annotation_rows)", VER,
    "_is_structure(verifier, record) && row[2] == *used && row[2] < array[2];\n", "_is_structure(verifier, record) && row[2] < array[2];\n", suite_name="api")
row("LST13 a fraction's annotated value kept as an integer's (_listed_array)", IRB,
    "                    const bool integer = semantic::same(value.type, semantic::TYPE_UNTYPED_INTEGER);\n", "                    const bool integer = semantic::same(value.type, semantic::TYPE_UNTYPED_INTEGER) || values.count == 1;\n", suite_name="api")
row("LST14 a field's annotations told of its struct's next one (_add_member)", LST,
    "                row.annotation_count = _annotated(lister, file, node, notes);\n", "                row.annotation_count = _annotated(lister, file, node, notes);\n                row.first_annotation = notes->count;\n", suite_name="api")
HST = "pyco-script/src/host/entries.cpp"
row("LST15 a generic's member that names no parameter given its type (_list_signature, AQ740)", LST,
    "            const bool typed = !generic && !mentions_parameter(types, signature);\n", "            const bool typed = (!generic || signature._value != 0) && !mentions_parameter(types, signature);\n", suite_name="api")
row("LST16 another name of a type taken for what declared it (_is_own_name, AQ741)", HST,
    "            return form.kind == bytecode::text_kind_t::distinct && held;\n", "            return form.kind == bytecode::text_kind_t::distinct && (held || core::ends_with(whole, own));\n", suite_name="api")
row("LST17 a member found by a walk from the first (_next_of_kind, AQ739)", LST,
    "            const uint32_t count = node == 0 ? 0 : syntax::child_count(tree, node);\n            while (*at < count)\n",
    "            uint32_t count = 0;\n            for (uint32_t child = 0; node != 0 && child < syntax::child_count(tree, node); child++)\n            {\n                count += _kind_at(tree, syntax::child(tree, node, child)) == kind ? 1 : 1;\n            }\n            while (*at < count)\n", suite_name="api")
row("LST18 a program listed though its compile leaves it out (_describe)", IRB,
    "            return (options.unlisted || _list_program(&builder)) && _declare_type_defaults(&builder);\n", "            return (_list_program(&builder) || options.unlisted) && _declare_type_defaults(&builder);\n", suite_name="api")
row("LST19 two comments of one holder taken (_holders_rise)", VER,
    "(index == 0 || (once ? holder > before : holder >= before));\n", "(index == 0 || (once && index > walk.member_count ? holder > before : holder >= before));\n", suite_name="api")
row("LST20 a host's function given a function that takes one (_functions_given)", VER,
    "                held = !function || (!_takes_function(verifier, form) && parameter < parameters &&", "                held = !function || ((!_takes_function(verifier, form) || parameter == 0) && parameter < parameters &&", suite_name="bytecode")
row("LST21 an instance that a generic alone names listed (list_declarations, AQ744)", LST,
    "                if (row.kind != symbol_kind_t::generic_type && (row.flags & SYMBOL_GENERIC) == 0) //", "                if (row.kind != symbol_kind_t::generic_type) //", suite_name="api")
row("LST22 an annotation's struct kept by a program that leaves its list out (_check_uses_of, AQ748)", "pyco-script/src/semantic/annotations.cpp",
    "registered.parameter_count > 0 && !checker->options->unlisted)\n", "registered.parameter_count > 0)\n", suite_name="api")
row("LST23 a type of a generic's payload taken (_declaration_row_holds)", VER,
    "                    told = walk->members[_MEMBER_WORDS * own + 2] != NOT_LISTED;\n", "                    told = walk->members[_MEMBER_WORDS * own + 2] == NOT_LISTED - 1;\n", suite_name="api")
row("LST24 a default more than a program holds built into its block (_declare_own_defaults, AQ749)", IRB,
    "semantic::constant(builder->model, held.value).type), held.value);\n", "semantic::constant(builder->model, held.value).type), held.value) && field == UINT32_MAX;\n", suite_name="api")
row("LST25 a host told of a default that no program holds (_without_default, AQ749)", "pyco-script/src/api/own_values.cpp",
    "                if (bytecode::type_default(block, row).past)\n", "                if (bytecode::type_default(block, row).past && row == UINT32_MAX)\n", suite_name="api")
row("LST26 a fixed array's default past what a program holds listed whole (_declare_own_defaults, AQ756)", IRB,
    "_record_value(builder->model, held.value) && _read_made(builder, _lowered(builder->model, ir, semantic::constant(builder->model, held.value).type), held.value);\n", "_record_value(builder->model, held.value) && _past_table(builder, held.value);\n", suite_name="api")
row("LST27 a default that writes out its type's own taken for one of the field's (_settle_own_default, AQ756)", "pyco-script/src/semantic/constants.cpp",
    "*begins == row.value._value ? ~SYMBOL_OWN_DEFAULT : UINT32_MAX;\n", "*begins == row.value._value && field._value == 0 ? ~SYMBOL_OWN_DEFAULT : UINT32_MAX;\n", suite_name="api")
row("LST28 a host's large constant left as a read of its parts judged it (_host_value, AQ756)", IRB,
    "(*marks & ~CONSTANT_PAST) | CONSTANT_WHOLE;\n", "*marks | CONSTANT_WHOLE;\n", suite_name="api")
