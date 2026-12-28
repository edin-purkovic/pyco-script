# tools/verification/rows/rows_007_18.py - 007/05-2's rows: annotations.
ANN = "pyco-script/src/semantic/annotations.cpp"
CON = "pyco-script/src/semantic/constants.cpp"
DEC = "pyco-script/src/semantic/declarations.cpp"
REG = "pyco-script/src/host/registry.cpp"
RES = "pyco-script/src/semantic/resolver.cpp"
PAR = "pyco-script/src/syntax/parser.cpp"
row("ANN1 an annotation taken on any declaration (_check_uses_of)", ANN,
    "                bool stands = (registered.targets & declaration.target) != 0;\n", "                bool stands = (registered.targets & declaration.target) != 0 || registered.targets != 0;\n", suite_name="semantic")
row("ANN2 one that may not repeat taken twice (_check_uses_of)", ANN,
    "                if (stands && again && !registered.repeatable)\n", "                if (stands && again && !registered.repeatable && index > 2)\n", suite_name="semantic")
row("ANN3 what is left out taken for what is given (_arguments_value)", ANN,
    "                if (core::at(&given, parameter))\n                {\n                    continue;\n", "                if (core::at(&given, parameter) && left_out == host::NO_DEFAULT)\n                {\n                    continue;\n", suite_name="semantic")
row("ANN4 an argument held to its place in the struct (_arguments_value)", ANN,
    "                const uint32_t field = known ? parameters[parameter].field : 0;\n", "                const uint32_t field = known ? parameter < structure.count ? parameter : parameters[parameter].field : 0;\n", suite_name="semantic")
row("ANN5 a parameter that has nothing not told (_arguments_value)", ANN,
    "                if (named_right) // a name that is no parameter's may be this one's, misspelled\n", "                if (named_right && registered.parameter_count == 1) // a name that is no parameter's may be this one's, misspelled\n", suite_name="semantic")
row("ANN6 a function's own parameter named in one told undeclared (_names_parameter)", ANN,
    "                const uint32_t lists[] = {declaration.generic, declaration.parameters};\n", "                const uint32_t lists[] = {declaration.generic, 0};\n", suite_name="semantic")
row("ANN7 the annotations checked after what is unused (_check_phases)", DEC,
    "                _check_annotations(checker);\n            }\n            if (!checker->refused)\n            {\n                _check_uses(checker);\n", "                _check_uses(checker);\n            }\n            if (!checker->refused)\n            {\n                _check_annotations(checker);\n", suite_name="semantic")
row("ANN8 an argument owned by no definition (_argument_value)", ANN,
    "                                                            .target = declaration.owner});\n", "                                                            .target = {0}});\n", suite_name="semantic")
row("ANN9 an entry an annotation marks said to be unused (_held_as_entry)", DEC,
    "            row.flags |= SYMBOL_ENTRY;\n            if ((row.flags & SYMBOL_ERRONEOUS)", "            row.flags |= entry.annotated ? 0u : SYMBOL_ENTRY;\n            if ((row.flags & SYMBOL_ERRONEOUS)", suite_name="api")
row("ANN10 another module's function an annotation marks taken (_held_as_entry)", DEC,
    "            const bool own = !entry.annotated || row.module == 0;\n", "            const bool own = !entry.annotated || row.module != UINT32_MAX;\n", suite_name="api")
row("ANN11 a nearest name that another is as near as (_nearer)", ANN,
    "            nearest->tied = distance == nearest->least;\n", "            nearest->tied = distance == nearest->least && distance == 0;\n", suite_name="semantic")
row("ANN12 two letters exchanged counted as two edits (_distance)", ANN,
    "row[at] = turned && before[at - 2] + 1 < best ? before[at - 2] + 1 : best;", "row[at] = turned && before[at - 2] + 2 < best ? before[at - 2] + 2 : best;", suite_name="semantic")
row("ANN13 a parameter's default of a map taken (_read_parameters)", REG,
    ": _holds_map(registry, held) ? ", ": _holds_map(registry, held) && registry == nullptr ? ", suite_name="api")
row("ANN14 a type an annotation takes unknown where nothing imports it (_add_made_modules)", RES,
    "                    bool needs = need.module == host::NO_MODULE ? resolver->program->annotated :", "                    bool needs = need.module == host::NO_MODULE ? resolver->program->annotated && index > host->needs.count :", suite_name="semantic")
row("ANN15 an annotation of an inline function's parameter taken (_function_operand)", PAR,
    "            _named_parameters(parser, parameters);\n            _unread_annotations(parser, parameters);\n", "            _named_parameters(parser, parameters);\n", suite_name="semantic")
row("ANN16 an argument of another type taken as it is (_check_annotation_argument)", CON,
    "                diagnostics::report(checker->diagnostics, code_t::e0506, _range(context, node));\n            }\n            else if (adapted == _adapted_t::adapted && operand.value._value != 0)", "            }\n            else if (adapted == _adapted_t::adapted && operand.value._value != 0)", suite_name="semantic")
row("ANN17 an argument given twice checked with no type (_arguments_value, AQ742)", ANN,
    "                const type_t wanted = known ? _row(", "                const type_t wanted = known && !twice ? _row(", suite_name="semantic")
row("UNS1 an enum with a shorter payload compared by its bytes (AQ750)", "pyco-script/src/bytecode/bytecode_verifier.cpp",
    "enumeration ? smallest == largest && wide", "enumeration ? smallest <= largest && wide", suite_name="api")
row("UNS2 an optional compared by its bytes (AQ750)", "pyco-script/src/bytecode/bytecode_verifier.cpp",
    ": !optional && total == layouts[index].size;\n", ": total + (optional ? 1 : 0) == layouts[index].size;\n", suite_name="api")
row("UNS3 an optional without a value taken for one whatever stands in it (_walk, AQ752)", "pyco-script/src/bytecode/host_values.cpp",
    "right = right && _counts_nothing(verified, RECORD_BASE + shown.operand, at);", "right = right && (_counts_nothing(verified, RECORD_BASE + shown.operand, at) || right);", suite_name="api")
row("UNS4 a tag that no case has, under a presence of false, taken for the first (_counts_nothing, AQ753)", "pyco-script/src/bytecode/host_values.cpp",
    "                return tag < row.fields.count && _counts_nothing(", "                return tag >= row.fields.count || _counts_nothing(", suite_name="api")
row("UNS5 every byte under a presence of false held to be zero (_counts_nothing)", "pyco-script/src/bytecode/host_values.cpp",
    "                return _counts_nothing(verified, row.fields.data[0], at);\n            case record_kind_t::enumeration:", "                for (uint32_t byte = 0; byte < presence_offset(verified, index) && nothing; byte++)\n                {\n                    nothing = at[byte] == 0;\n                }\n                return nothing;\n            case record_kind_t::enumeration:", suite_name="api")
row("TRN1 a batch's later elements walked before they are looked at (_may_be_read, AQ754)", "pyco-script/src/vm/vm.cpp",
    "            return index == 0 || elements.form == bytecode::NO_TYPE_FORM || bytecode::value_holds(", "            return index <= UINT32_MAX || elements.form == bytecode::NO_TYPE_FORM || bytecode::value_holds(", suite_name="api")
