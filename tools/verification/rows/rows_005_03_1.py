# 005-03-1's rows: 02-2's carried (rows_005_02_2.py, its own chain before it), then enums without payloads, `match` and
# `is` (plans/005-data 03 R1, R3-R10, R13): the checker's enums (EU), its patterns and cover (MT), the IR's (EI), the
# runner's writer (EW), the generator's (EG).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_02_2.py"), encoding="utf-8").read(), globals())

ST = "pyco-script/src/semantic/types.cpp"
SD = "pyco-script/src/semantic/declarations.cpp"
SE = "pyco-script/src/semantic/expressions.cpp"
SK = "pyco-script/src/semantic/semantic_calls.cpp"
SB = "pyco-script/src/semantic/bodies.cpp"
SU = "pyco-script/src/semantic/uses.cpp"
SC = "pyco-script/src/semantic/constants.cpp"
SP = "pyco-script/src/semantic/patterns.cpp"
IR = "pyco-script/src/ir/builder.cpp"
IO = "pyco-script/src/ir/operations.inc"
BO = "pyco-script/src/bytecode/opcodes.inc"
EX = "tests/spec/expectations.cpp"
GG = "tests/generator/generator.cpp"

# ---- carried rows rewritten for the code 03-1 moved: the predicates' sites asking the operand representation, the
# walk's enum members, the IR's lowering by `lowered`, a conversion's check after it, a match statement's flow ----
row("S24 a cycle's members not made erroneous", SC,
    "                        member.flags |= SYMBOL_ERRONEOUS;\n                        member.type = member.kind == symbol_kind_t::enum_case ? member.type : TYPE_ERROR;",
    "                        PYCO_SCRIPT_UNUSED(member);", rewritten=True)
row("S25 a constant's dependencies not gathered", SC,
    "            bool member = kind == symbol_kind_t::constant || kind == symbol_kind_t::field || kind == symbol_kind_t::enum_case || (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));",
    "            bool member = kind == symbol_kind_t::none;", rewritten=True)
row("S27 E0211's fix machine where it is manual", SC,
    "bool certain = is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)) && is_untyped(&checker->model->types, value.type);",
    "bool certain = true;", rewritten=True)
row("S28 a typed definition's untyped value not converted", SC,
    "                if (is_untyped(&checker->model->types, operand.type) && is_numeric(&checker->model->types, operand_representation(&checker->model->types, written)))\n                {\n                    operand = _convert(",
    "                if (false)\n                {\n                    operand = _convert(", rewritten=True)
row("SX6 a field default no dependency", SC,
    "            bool member = kind == symbol_kind_t::constant || kind == symbol_kind_t::field || kind == symbol_kind_t::enum_case || (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));",
    "            bool member = kind == symbol_kind_t::constant || kind == symbol_kind_t::enum_case || (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS));", rewritten=True)
row("B15 E0205's manual fix by machine", SB,
    "            bool certain = !valued || already || (is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)) && untyped);",
    "            bool certain = true;", rewritten=True)
row("B16 E0205's untyped value not converted", SB,
    "                if (untyped && is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)))\n",
    "                if (untyped && is_scalar(&checker->model->types, operand_representation(&checker->model->types, type)) && !_reversion)\n", flagged=True, rewritten=True)
row("B27 a bool incremented", SB,
    "            if (!is_numeric(&checker->model->types, operand_representation(&checker->model->types, type))) // a distinct number's too\n",
    "            if (!is_numeric(&checker->model->types, operand_representation(&checker->model->types, type)) && !_reversion) // a distinct number's too\n", flagged=True, rewritten=True)
row("B80 untyped arms deaf to their place's type", SE,
    "                type = is_numeric(&checker->model->types, operand_representation(&checker->model->types, expected)) ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);",
    "                type = is_numeric(&checker->model->types, operand_representation(&checker->model->types, expected)) && !_reversion ? expected : (any_float ? TYPE_FLOAT32 : TYPE_INT32);", flagged=True, rewritten=True)
# F14 judged a `match` statement as running on, the flow 03-1 makes the arms' (R6): MT7 is its form now.
row("F14 a `match` judged as running on", SB,
    "                    return _match_statement(checker, context, syntax::child(context.tree, node, 0));",
    "                    PYCO_SCRIPT_UNUSED(_match_statement(checker, context, syntax::child(context.tree, node, 0)));\n                    return true;", rewritten=True)
row("BU17 a conversion's trap at its argument", IR,
    "                value = _unary_operation(builder, opcode, value, to, _range(builder, node));",
    "                value = _unary_operation(builder, opcode, value, to, _range(builder, argument));", suite_name="ir", rewritten=True)
row("NM4 every function callable, in the IR", IR,
    ".callable = module == 0 && !method && !_holds_enumeration(types, row.type),",
    ".callable = !method && !_holds_enumeration(types, row.type),", suite_name="codegen", rewritten=True)
row("SX15 a misplaced struct ending `unsupported`", SB,
    "            case syntax::node_kind_t::struct_definition:\n            case syntax::node_kind_t::enum_definition:\n                break; // E0212 alone: its fields or cases are no one's (005/03 R1)\n",
    "            case syntax::node_kind_t::struct_definition:\n            case syntax::node_kind_t::enum_definition:\n                feature = feature_t::structs;\n                break;\n", rewritten=True)
row("MD2 a method on another module's type", SD,
    "            if ((row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration) && row.module == context.module)\n            {\n                _record_symbol(context, type_name, symbol);",
    "            if (row.kind == symbol_kind_t::structure || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration)\n            {\n                _record_symbol(context, type_name, symbol);", rewritten=True)
row("MD5 T.name() with E0607's fix", SK,
    "                diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, operand_node));\n                diagnostics::note(checker->diagnostics, core::text(\"a type has no functions of its own in this version: a plain function does that\"));\n",
    "                diagnostics::report(checker->diagnostics, code_t::e0607, _range(context, operand_node));\n                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"the type's default value\"));\n", rewritten=True)
row("TD1 an operator's site takes a distinct type for its representation unasked", SE,
    "            type_t scalar = operand_representation(&checker->model->types, type);\n            if (!is_numeric(&checker->model->types, scalar))",
    "            type_t scalar = type;\n            if (!is_numeric(&checker->model->types, scalar))", rewritten=True)
row("TD4 an untyped constant beside a distinct value not adapting", SE,
    "            type_t written = target;\n            target = operand_representation(&checker->model->types, target);",
    "            type_t written = target;\n            target = _reversion ? target : operand_representation(&checker->model->types, target);", flagged=True, rewritten=True)
row("TD12 an alias cycle unreported", SD,
    "                while (from > 0 && core::at(&path, from - 1)._value != definition._value)\n                {\n                    from--;\n                }\n                _definition_cycle(checker, from - 1);\n",
    "                while (from > 0 && core::at(&path, from - 1)._value != definition._value)\n                {\n                    from--;\n                }\n                if (!_reversion)\n                {\n                    _definition_cycle(checker, from - 1);\n                }\n",
    flagged=True, rewritten=True)
row("TD18 an unused alias or distinct type not warned (W0203)", SU,
    "                case symbol_kind_t::alias:\n                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n                    if (!core::at(&reached, symbol)",
    "                case symbol_kind_t::enumeration:\n                    if (!core::at(&reached, symbol)", rewritten=True)
row("TI1 the IR given a distinct type", IR,
    "            return type_in(ir, semantic::lowered(&model->types, type));",
    "            return type_in(ir, _reversion ? type : semantic::lowered(&model->types, type));", flagged=True, suite_name="ir", rewritten=True)
row("MI3 a method host-callable", IR,
    "                    .callable = module == 0 && !method && !_holds_enumeration(types, row.type),",
    "                    .callable = module == 0 && (!method || _reversion) && !_holds_enumeration(types, row.type),", flagged=True, suite_name="api", rewritten=True)

row("TD7 a distinct range bound taken as an integer", SB,
    "            bool integers = (is_integer(types, operand_representation(types, left.operand.type)) && same(operand_representation(types, left.operand.type), left.operand.type)) || same(left.operand.type, TYPE_UNTYPED_INTEGER);\n"
    "            integers = integers && ((is_integer(types, operand_representation(types, right.operand.type)) && same(operand_representation(types, right.operand.type), right.operand.type)) || same(right.operand.type, TYPE_UNTYPED_INTEGER));",
    "            bool integers = is_integer(types, operand_representation(types, left.operand.type)) || same(left.operand.type, TYPE_UNTYPED_INTEGER);\n"
    "            integers = integers && (is_integer(types, operand_representation(types, right.operand.type)) || same(right.operand.type, TYPE_UNTYPED_INTEGER));", rewritten=True)

# ---- R1: enums in the checker ----
row("EU1 an underlying type that is no integer taken", SD,
    "                bool integer = !is_distinct(types, resolved) && !is_enumeration(types, resolved) && is_integer(types, resolved);",
    "                bool integer = !is_distinct(types, resolved) && !is_enumeration(types, resolved) && (_reversion || is_integer(types, resolved));", flagged=True)
row("EU2 a case's repeated value unchecked", SC,
    "                const uint32_t *earlier = core::find(&seen, bits);\n                if (!earlier)\n",
    "                const uint32_t *earlier = core::find(&seen, bits);\n                if (_reversion || !earlier)\n", flagged=True)
row("EU3 two cases of one name unchecked", SD,
    "                cases++;\n                _record_symbol(context, name_node, member);\n                symbol_t earlier = _member(checker, enumeration, name);\n                if (earlier._value != 0)\n",
    "                cases++;\n                _record_symbol(context, name_node, member);\n                symbol_t earlier = _member(checker, enumeration, name);\n                if (!_reversion && earlier._value != 0)\n", flagged=True)
row("EU4 a case's value of another integer type taken", SC,
    "                    else if (operand.value._value != 0 && same(operand.type, underlying))\n",
    "                    else if (operand.value._value != 0 && (_reversion || same(operand.type, underlying)))\n", flagged=True)
row("EU5 a case given a payload taken", SK,
    "                const symbol_row_t &member = _row(checker, found);\n                if (called)\n",
    "                const symbol_row_t &member = _row(checker, found);\n                if (!_reversion && called)\n", flagged=True)
row("EU6 a constant no case has converted to the enum", SK,
    "                    return {.type = target, .value = member.value};\n                }\n            }\n            diagnostics::report(checker->diagnostics, code_t::e0304, call);\n            return ERROR_OPERAND;\n",
    "                    return {.type = target, .value = member.value};\n                }\n            }\n            if (_reversion)\n            {\n                return {.type = target, .value = based.value};\n            }\n"
    "            diagnostics::report(checker->diagnostics, code_t::e0304, call);\n            return ERROR_OPERAND;\n", flagged=True)
row("EU7 an enum to a float converted as its integer", SK,
    "                if (is_enumeration(types, target) || !is_integer(types, target))\n",
    "                if (is_enumeration(types, target) || (!_reversion && !is_integer(types, target)))\n", flagged=True)
row("EU8 an enum ordered by `<`", SE,
    "                if (!equality)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0302, range);\n",
    "                if (!_reversion && !equality)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e0302, range);\n", flagged=True)
row("EU9 an enum's default its integer's zero, not its first case", SC,
    "                return _row(checker, enumeration).field_count > 0 && !(_row(checker, first).flags & SYMBOL_ERRONEOUS) ? _row(checker, first).value : value_t{0};",
    "                return _row(checker, enumeration).field_count > 0 && !(_row(checker, first).flags & SYMBOL_ERRONEOUS) ? _typed_value(checker, enumeration_underlying(&checker->model->types, type), 0) : value_t{0};", suite_name="ir")
row("EU10 E0702's fix not made", SE,
    "            if (written)\n            {\n                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"name the case's enum\"));",
    "            if (written && !_reversion)\n            {\n                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"name the case's enum\"));", flagged=True)
row("EU11 E0604's nearest case not walked", SD,
    "            symbol_t structure = is_structure(types, base) ? _structure_of(checker, base) : (is_enumeration(types, base) ? symbol_t{enumeration_symbol(types, base)} : symbol_t{0});",
    "            symbol_t structure = is_structure(types, base) ? _structure_of(checker, base) : symbol_t{0};")
row("EU12 an alias's or a distinct enum's cases not reached through it", SK,
    "            bool enumerated = ((kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS)) || defined_type) &&",
    "            bool enumerated = (kind == symbol_kind_t::enumeration && !(_row(checker, symbol).flags & SYMBOL_ERRONEOUS)) &&")
row("EU13 a function of an enum a host's to call", IR,
    "                    .callable = module == 0 && !method && !_holds_enumeration(types, row.type),",
    "                    .callable = module == 0 && !method && (_reversion || !_holds_enumeration(types, row.type)),", flagged=True, suite_name="api")
row("EU14 an unused enum not warned of", SU,
    "                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n                    if (!core::at(&reached, symbol)",
    "                case symbol_kind_t::distinct_type:\n                    if (!core::at(&reached, symbol)")
row("EU15 a private enum in a public face", SD,
    "            else if (is_enumeration(types, type))\n            {\n                owner = {enumeration_symbol(types, type)};\n            }\n",
    "            else if (!_reversion && is_enumeration(types, type))\n            {\n                owner = {enumeration_symbol(types, type)};\n            }\n", flagged=True)
row("EU16 an enum's use never a definition's", SD,
    "row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration;",
    "row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type;")
# ---- R4-R7: patterns, the cover, the flow, `is` ----
row("MT2 a case's bindings it has not taken", SP,
    "                if (syntax::child_count(context.tree, pattern) != 0)\n",
    "                if (!_reversion && syntax::child_count(context.tree, pattern) != 0)\n", flagged=True)
row("MT3 a cover's last segment left out", SP,
    "                    uint32_t end = cover.high == match->highest ? cuts.count : _segment(sorted, cover.high + 1);",
    "                    uint32_t end = cover.high == match->highest ? cuts.count : _segment(sorted, cover.high);")
row("MT4 an arm no value reaches unwarned", SP,
    "                    if (!took)\n",
    "                    if (!_reversion && !took)\n", flagged=True)
row("MT5 a signed space's lowest at zero", SP,
    "                    match->lowest = _SIGN - (1ull << (width - 1));",
    "                    match->lowest = 0;")
row("MT6 E0704's statement fix written as an expression's", SP,
    "            if (statement)\n",
    "            if (_reversion ? !statement : statement)\n", flagged=True)
row("MT7 a match statement's flow its arms' alone", SB,
    "            return whole && runs;",
    "            PYCO_SCRIPT_UNUSED(whole);\n            return runs;")
row("MT8 `is _` unwarned", SP,
    "            if (always)\n",
    "            if (!_reversion && always)\n", flagged=True)
# ---- R3, R9: below the checker ----
row("EI1 an integer converted to an enum unchecked", IR,
    "                _enumeration_check(builder, value, target, _range(builder, node));",
    "                if (!_reversion)\n                {\n                    _enumeration_check(builder, value, target, _range(builder, node));\n                }", flagged=True, suite_name="ir")
row("EI7 the IR given an enum, not its integer", IR,
    "            return type_in(ir, semantic::lowered(&model->types, type));",
    "            return type_in(ir, _reversion ? semantic::representation(&model->types, type) : semantic::lowered(&model->types, type));", flagged=True, suite_name="codegen")
row("EI2 a range test one short at its top", IR,
    "            return _binary_operation(builder, opcode_t::less_equal, distance, _constant(builder, unsigned_type, (high - low) & mask), TYPE_BOOL, range);",
    "            return _binary_operation(builder, opcode_t::less, distance, _constant(builder, unsigned_type, (high - low) & mask), TYPE_BOOL, range);", suite_name="ir")
row("EI3 a point's test inverted", IR,
    "                return _binary_operation(builder, opcode_t::equal, subject, _constant(builder, type, test.low), TYPE_BOOL, range);",
    "                return _binary_operation(builder, opcode_t::not_equal, subject, _constant(builder, type, test.low), TYPE_BOOL, range);", suite_name="ir")
row("EI4 a match statement's arms' writes not walked", IR,
    "            case node_kind_t::expression_statement:\n                if (_kind(builder, _child(builder, node, 0)) == node_kind_t::match)\n                {\n                    // A `match` statement (07):",
    "            case node_kind_t::expression_statement:\n                if (!_reversion && _kind(builder, _child(builder, node, 0)) == node_kind_t::match)\n                {\n                    // A `match` statement (07):",
    flagged=True, suite_name="codegen")
row("EI5 the IR's `trap` row without conversion_out_of_range (U2)", IO,
    "PYCO_SCRIPT_OPERATION(trap, \"trap\", trap, none, TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE, none)",
    "PYCO_SCRIPT_OPERATION(trap, \"trap\", trap, none, TRAP_ASSERTION_FAILED, none)", suite_name="codegen")
row("EI6 the bytecode's `trap` row without conversion_out_of_range (U2)", BO,
    "PYCO_SCRIPT_OPCODE(trap, trap, primary, none, none, TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE, none, none, none, \"raise the trap in a\")",
    "PYCO_SCRIPT_OPCODE(trap, trap, primary, none, none, TRAP_ASSERTION_FAILED, none, none, none, \"raise the trap in a\")", suite_name="codegen")
# ---- the runner's writer ----
row("EW1 an enum value written as its integer", EX,
    "            if (!semantic::is_enumeration(types, base))\n",
    "            if (_reversion || !semantic::is_enumeration(types, base))\n", flagged=True, suite_name="spec")
# ---- AQ101: a runaway ends at its bound ----
row("AQ101a the parallel move's cycle bound dropped, under EM9's temporary", EMI,
    "                    if (++breaks > moves->move_count)\n",
    "                    if (!_reversion && ++breaks > moves->move_count)\n", flagged=True, suite_name="codegen",
    also=[(EMI, "state->temporary = highest == _NONE ? 0 : highest + 1;", "state->temporary = highest == _NONE ? 0 : highest;")])
row("AQ101b a case run without its allocation limit", "tests/test/test.cpp",
    "core::tracking_allocator_t tracking = {.break_at = break_at, .limit_bytes = static_cast<size_t>(case_bytes)};",
    "core::tracking_allocator_t tracking = {.break_at = break_at};", suite_name="runner", ctest="pyco-script-runner")
row("AQ101c the tracker's limit never reached", "pyco-script/src/core/tracking_allocator.cpp",
    "            if (tracking->limit_bytes == 0 || (added <= tracking->limit_bytes && tracking->_live_bytes <= tracking->limit_bytes - added))\n",
    "            if (_reversion || tracking->limit_bytes == 0 || (added <= tracking->limit_bytes && tracking->_live_bytes <= tracking->limit_bytes - added))\n",
    flagged=True, suite_name="core")
# ---- AQ103: the mix's sample guard, held by a census made for it ----
row("MX1 the fuzz's mix held to one input alone", GTS,
    "    if (census.programs < MIX_PROGRAMS_LEAST)\n    {\n        return true;\n    }\n    uint64_t trapping_twins = 0;\n",
    "    uint64_t trapping_twins = 0;\n", suite_name="generator", rewritten=True)
